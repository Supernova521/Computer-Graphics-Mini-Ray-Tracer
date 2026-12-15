// ============================================================================
//  rt/integrator.h  —— Whitted 光线追踪主循环（步骤 1–5 逐步扩展）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. RenderSettings：分辨率、spp、递归深度、随机种子、线程数、调试模式、
//     阴影/环境/面光源等开关；
//  2. traceRay：从一条射线出发，求最近命中，调用 shadeSurface；镜面/玻璃
//     会在后续部分加入递归；
//  3. shadeSurface：自发光 → 直接光（Lambert/GGX）+ 阴影；
//  4. renderImage：逐像素、逐样本发射相机射线，线性累加，多线程按行分块；
//  5. 统计每条射线的图元测试次数与耗时（步骤 7/10 的性能对照）。
//
//  采样与可复现性
//  ---------------------------------------------------------------------------
//  每个像素样本使用两条独立随机流：
//      dimension 0 —— 像素内部抖动 (jx, jy)；
//      dimension 1 —— 路径内部的采样（当前用于面光源，后续用于间接光）。
//  随机流由 (settings.seed, pixelIndex, sampleIndex, dimension) 唯一决定，
//  因此改变线程数、改变像素遍历顺序，输出都逐位一致（步骤 10 验收）。
//
//  光线偏移
//  ---------------------------------------------------------------------------
//  阴影射线从 p + N·ε 出发，而不是从 p 出发，避免浮点误差立刻命中自己。
//  N 取朝向观察者的一侧（faceForward），而 NdotL>0 保证灯在同一侧。
//  阴影射线的 tMax 设为“到灯的距离 − 2ε”，因此不会把灯面本身算作遮挡。
// ============================================================================

#pragma once

#include "rt/brdf.h"
#include "rt/camera.h"
#include "rt/core.h"
#include "rt/film.h"
#include "rt/sampling.h"
#include "rt/scene.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>
#include <vector>

namespace rt {

// ---------------------------------------------------------------------------
//  调试视图
// ---------------------------------------------------------------------------
enum class DebugMode : int {
  None = 0,
  Direction = 1,    // RGB = 0.5·(dir+1)
  Normal = 2,       // RGB = 0.5·(N+1)
  Depth = 3,        // 灰度 = t/(t+1)
  PrimitiveId = 4,  // 用图元编号生成色相
};

// ---------------------------------------------------------------------------
//  渲染设置
// ---------------------------------------------------------------------------
struct RenderSettings {
  int width = 640;
  int height = 360;
  int spp = 1;          // 每像素样本数
  int sampleOffset = 0; // 渐进式渲染时，本次从第几个样本开始编号
  int maxDepth = 6;     // 递归深度上限（镜面/玻璃）
  uint64_t seed = 1;    // 全局随机种子
  int threads = 1;      // <=0 表示使用 hardware_concurrency
  float exposure = 1.0f;
  ToneMapMode toneMap = ToneMapMode::ACES;

  DebugMode debug = DebugMode::None;

  // 功能开关（便于逐步演示与对照）。
  bool enableShadows = true;
  bool enableMirror = true;
  bool enableGlass = true;
  bool enableAreaLight = false;
  bool enablePointLights = true;
  bool enableEnvironment = false;
  bool useBvh = false;  // 第 3 部分接入 BVH 后生效
  float envRotationDeg = 0.0f;  // 第 3 部分接入 HDR 后生效
  int areaLightSamples = 4;     // 每个着色点的灯面样本数 M
  bool stratifyLight = false;
  bool centerPixel = false;
  bool progressiveJitter = false;
};

// ---------------------------------------------------------------------------
//  渲染统计
// ---------------------------------------------------------------------------
struct RenderStats {
  double milliseconds = 0.0;
  TraceStats trace;
  uint64_t cameraRays = 0;
  int threads = 1;
};

// ---------------------------------------------------------------------------
//  调试颜色
// ---------------------------------------------------------------------------
inline glm::vec3 debugColor(const Hit &hit, const Ray &ray, DebugMode mode) {
  switch (mode) {
    case DebugMode::Direction:
      // 方向在 [-1,1]，映射到 [0,1] 便于显示。
      return glm::vec3(0.5f) + 0.5f * ray.dir;

    case DebugMode::Normal: {
      // 用朝向观察者的法线，背面的法线不会显示成黑色。
      const glm::vec3 n = faceForward(hit.normal, -ray.dir);
      return glm::vec3(0.5f) + 0.5f * n;
    }

    case DebugMode::Depth: {
      // t/(t+1)：近处暗、远处亮，且始终落在 [0,1)。
      const float v = hit.t / (hit.t + 1.0f);
      return glm::vec3(v);
    }

    case DebugMode::PrimitiveId: {
      // 用整数哈希生成稳定的伪彩色，便于观察遮挡关系。
      uint32_t x = static_cast<uint32_t>(hit.primitive) * 2654435761u;
      const float r = static_cast<float>((x >> 0) & 255) / 255.0f;
      const float g = static_cast<float>((x >> 8) & 255) / 255.0f;
      const float b = static_cast<float>((x >> 16) & 255) / 255.0f;
      return glm::vec3(r, g, b);
    }

    default:
      return glm::vec3(0.0f);
  }
}

// 点光和面光共用这段有限的几何可见性查询。
inline bool lightVisible(const Scene &scene, const glm::vec3 &position,
                         const glm::vec3 &geometricNormal, const glm::vec3 &target,
                         TraceStats *stats) {
  const glm::vec3 origin = position + geometricNormal * kRayOffset;
  const glm::vec3 delta = target - origin;
  const float distance = glm::length(delta);
  if (distance <= 2.0f * kRayOffset) {
    return true;
  }
  if (stats) {
    ++stats->shadowRays;
  }
  const Ray shadow(origin, delta / distance, kRayOffset, distance - kRayOffset);
  return !scene.occluded(shadow, shadow.tMax, stats);
}

// ---------------------------------------------------------------------------
//  直接光着色
// ---------------------------------------------------------------------------
//  参数：
//    scene      —— 场景（点光源、材质、遮挡查询）
//    hit        —— 表面命中
//    ray        —— 当前射线（用于求 V = -ray.dir）
//    settings   —— 阴影开关
//    stats      —— 可空统计
//  返回：线性 RGB 辐亮度（不含色调映射）。
//
//  公式：
//      L_o = Σ_light f_r(N,V,L) · L_i · max(0,N·L) · V_shadow
//  其中 L_i = I / r²（点光源）。
// ---------------------------------------------------------------------------
inline glm::vec3 shadeSurface(const Scene &scene, const Hit &hit,
                              const Ray &ray, const RenderSettings &settings,
                              Rng &rng, TraceStats *stats) {
  const Material &mat = scene.materials[static_cast<size_t>(hit.material)];

  // 自发光：直接返回 emission，不参与直接光/阴影。
  if (mat.type == MaterialType::Emissive) {
    return mat.emission;
  }

  // 镜面/玻璃由递归分支处理（第 2 部分加入），这里不贡献直接光。
  if (mat.type == MaterialType::Mirror ||
      mat.type == MaterialType::Dielectric) {
    return glm::vec3(0.0f);
  }

  // 解析基色（贴图/纯色）。
  const glm::vec3 albedo = scene.resolveAlbedo(mat, hit.uv);

  // 朝向观察者的法线。
  const glm::vec3 N = faceForward(hit.normal, -ray.dir);
  const glm::vec3 Ng = hit.frontFace ? hit.geometricNormal : -hit.geometricNormal;
  const glm::vec3 V = -ray.dir;

  glm::vec3 color(0.0f);

  // 环境光/环境项：首版只做常数环境，HDR 在步骤 8 接入。
  if (scene.ambientEnabled) {
    color += mul(albedo, scene.ambientColor);
  }

  // 逐点光源累加（可用 --point 0 关闭，做面光源对照）。
  if (settings.enablePointLights) {
    for (const PointLight &light : scene.pointLights) {
      if (!light.enabled) {
        continue;
      }

      const glm::vec3 toLight = light.position - hit.position;
      const float dist2 = glm::dot(toLight, toLight);
      if (dist2 <= 1e-10f) {
        continue;
      }
      const float dist = std::sqrt(dist2);
      const glm::vec3 L = toLight / dist;

      const float NdotL = glm::dot(N, L);
      if (NdotL <= 0.0f || glm::dot(Ng, L) <= 0.0f) {
        continue;
      }

      if (settings.enableShadows &&
          !lightVisible(scene, hit.position, Ng, light.position, stats)) {
        continue;
      }

      const glm::vec3 f = evalDirectBRDF(mat, albedo, N, V, L);
      const glm::vec3 Li = light.intensity / dist2;  // 平方反比
      color += mul(f, Li * NdotL);
    }
  }

  // 金属的环境镜面项（近似 IBL）：沿反射方向查询 HDR，乘 Fresnel。
  // 这里不做预滤波 mip，只用 FresnelSchlickRoughness 限制反射强度；
  // 对最终场景的“金色本体 + 高光”已经足够，且保持实现简单。
  if (mat.type == MaterialType::Metal && settings.enableEnvironment &&
      scene.hasEnvironment) {
    const glm::vec3 R = reflect(ray.dir, N);
    const glm::vec3 envColor =
        scene.environmentColor(R, glm::radians(settings.envRotationDeg));
    const float NdotV = glm::max(glm::dot(N, V), 0.0f);
    const glm::vec3 F = fresnelSchlickRoughness(
        NdotV, albedo, glm::clamp(mat.roughness, 0.03f, 1.0f));
    color += mul(F, envColor) * std::max(0.0f, mat.specularScale);
  }

  // -------------------------------------------------------------------------
  //  矩形面光源（步骤 11）
  // -------------------------------------------------------------------------
  //  单面均匀发光矩形，面积 A，面积概率密度 pA = 1/A。
  //  在灯面均匀抽 M 个点 y，每个样本贡献：
  //      f_r(N,V,ω) · Le · V_shadow
  //        · max(0, n_x·ω) · max(0, n_light·(−ω)) / (r² · pA)
  //  其中 ω 从 x 指向 y，r=|y−x|；除以 pA 等价于乘 A。
  //  对 M 个样本求平均；被遮挡/背向的样本贡献 0（仍然除以 M，保持无偏）。
  // -------------------------------------------------------------------------
  if (settings.enableAreaLight && scene.useAreaLight &&
      scene.areaLight.enabled) {
    const RectLight &light = scene.areaLight;
    const float area = light.area();
    const int sampleCount = std::max(1, settings.areaLightSamples);

    if (area > 1e-9f) {
      const glm::vec3 nLight = light.normal();
      glm::vec3 sum(0.0f);

      // 等面积分层，每格独立抖动。非矩形预算退化为条带。
      int cols = 1;
      if (settings.stratifyLight) {
        cols = static_cast<int>(std::sqrt(sampleCount));
        while (sampleCount % cols != 0) --cols;
      }
      const int rows = sampleCount / cols;
      for (int m = 0; m < sampleCount; ++m) {
        glm::vec2 uv = rng.next2D();
        if (settings.stratifyLight) {
          uv.x = (m % cols + uv.x) / cols;
          uv.y = (m / cols + uv.y) / rows;
        }
        const glm::vec3 y = light.samplePoint(uv.x, uv.y);

        const glm::vec3 toLight = y - hit.position;
        const float dist2 = glm::dot(toLight, toLight);
        if (dist2 <= 1e-10f) {
          continue;
        }
        const float dist = std::sqrt(dist2);
        const glm::vec3 L = toLight / dist;

        const float NdotL = glm::dot(N, L);
        const float lightCos = glm::dot(nLight, -L);
        if (NdotL <= 0.0f || lightCos <= 0.0f || glm::dot(Ng, L) <= 0.0f) {
          continue;
        }

        if (settings.enableShadows &&
            !lightVisible(scene, hit.position, Ng, y, stats)) {
          continue;
        }

        const glm::vec3 f = evalDirectBRDF(mat, albedo, N, V, L);
        // f · Le · cosx · cosLight · A / r²
        const float weight = NdotL * lightCos * area / dist2;
        sum += mul(f, light.emission * weight);
      }

      color += sum / static_cast<float>(sampleCount);
    }
  }

  return color;
}

// ---------------------------------------------------------------------------
//  traceRay：Whitted 递归追踪（步骤 4 直接光 + 步骤 5 镜面 + 步骤 6 玻璃）
// ---------------------------------------------------------------------------
//  递归规则：
//    * 相机射线 depth=0；
//    * 镜面：沿反射方向追踪 depth+1，颜色乘以镜面染色；
//    * 玻璃：折射/反射两支都追踪 depth+1，用 Fresnel 权重混合；
//    * 达到 maxDepth 时返回黑色（有限值），保证相对镜面/玻璃不会无限递归；
//    * 未命中返回场景背景色（第 3 部分换成 HDR 环境）。
// ---------------------------------------------------------------------------

// 前置声明：traceDielectric 内部会递归调用 traceRay。
inline glm::vec3 traceRay(const Scene &scene, const Ray &ray, int depth,
                          const RenderSettings &settings, Rng &rng,
                          TraceStats *stats, Hit *primary = nullptr);

// ---------------------------------------------------------------------------
//  镜面反射
// ---------------------------------------------------------------------------
//  理想镜面：R = D − 2(D·N)N。
//  N 取“朝向入射侧”的几何法线：
//    * 正面命中时 N=geometricNormal；
//    * 背面命中时 N=−geometricNormal。
//  反射射线起点沿 N 偏移 ε，避免立刻再次命中同一表面。
//  镜面颜色 = 材质 albedo（tint）× 递归颜色；纯银镜 albedo=(1,1,1)。
// ---------------------------------------------------------------------------
inline glm::vec3 traceMirror(const Scene &scene, const Hit &hit,
                             const Ray &ray, int depth,
                             const RenderSettings &settings, Rng &rng,
                             TraceStats *stats) {
  if (depth >= settings.maxDepth) {
    return glm::vec3(0.0f);  // 递归上限：返回有限值（黑），而不是继续栈增长
  }

  const Material &mat = scene.materials[static_cast<size_t>(hit.material)];
  const glm::vec3 N = hit.frontFace ? hit.geometricNormal
                                    : -hit.geometricNormal;
  const glm::vec3 R = reflect(ray.dir, N);
  const glm::vec3 origin = hit.position + N * kRayOffset;

  if (stats) {
    stats->reflectionRays += 1;
  }
  const glm::vec3 reflected = traceRay(scene, Ray(origin, R), depth + 1,
                                      settings, rng, stats);
  return mul(mat.albedo, reflected);
}

// ---------------------------------------------------------------------------
//  实心介质（玻璃球）
// ---------------------------------------------------------------------------
//  1. 用 frontFace 判断进入/离开界面：
//       frontFace=true  —— 从空气进入玻璃，eta = 1 / ior；
//       frontFace=false —— 从玻璃射向空气，eta = ior / 1。
//     N 取朝向入射侧的法线，保证 cosI = −D·N ≥ 0。
//  2. 相对折射率相同（|eta−1| < 1e-4）：直透，不产生反射分量
//     （方案第 6 步明确要求“两侧折射率相同则直透、反射权重为零”）。
//  3. Snell：sin²θt = eta²(1−cos²θi)。若 >1 为全反射，只追踪反射。
//  4. 否则用 Schlick 近似：
//        F0 = ((eta−1)/(eta+1))²
//        F  = F0 + (1−F0)(1−cosI)^5
//     颜色 = F·反射 + (1−F)·折射。
//  5. 偏移：
//       反射射线起点 p + N·ε（反射在入射侧）；
//       折射射线起点 p + T·ε（T 指向另一侧）。
//
//  注意：这里不做 Beer–Lambert 吸收（材料 absorption 字段保留给扩展）；
//  首版玻璃为无色透明，避免引入额外的路径长度估计。
// ---------------------------------------------------------------------------
inline glm::vec3 traceDielectric(const Scene &scene, const Hit &hit,
                                 const Ray &ray, int depth,
                                 const RenderSettings &settings, Rng &rng,
                                 TraceStats *stats) {
  if (depth >= settings.maxDepth) {
    return glm::vec3(0.0f);
  }

  const Material &mat = scene.materials[static_cast<size_t>(hit.material)];
  const float ior = (mat.ior > 1e-4f) ? mat.ior : 1.5f;

  // N 永远指向入射侧。
  const glm::vec3 N = hit.frontFace ? hit.geometricNormal
                                    : -hit.geometricNormal;

  // 相对折射率 eta = n_incident / n_transmitted。
  const float eta = hit.frontFace ? (1.0f / ior) : ior;

  const float cosI = glm::clamp(-glm::dot(N, ray.dir), 0.0f, 1.0f);

  // -----------------------------------------------------------------------
  //  两侧折射率相同：直透
  // -----------------------------------------------------------------------
  if (std::fabs(eta - 1.0f) < 1e-4f) {
    if (stats) {
      stats->refractionRays += 1;
    }
    // 方向不变，起点挪到界面的另一侧（p − N·ε）。
    const Ray transmitted(hit.position - N * kRayOffset, ray.dir);
    return traceRay(scene, transmitted, depth + 1, settings, rng, stats);
  }

  glm::vec3 T(0.0f);
  const bool canRefract = refractDirection(ray.dir, N, eta, T);

  // -----------------------------------------------------------------------
  //  全反射：只追踪反射
  // -----------------------------------------------------------------------
  if (!canRefract) {
    const glm::vec3 R = reflect(ray.dir, N);
    if (stats) {
      stats->reflectionRays += 1;
    }
    return traceRay(scene, Ray(hit.position + N * kRayOffset, R), depth + 1,
                    settings, rng, stats);
  }

  // -----------------------------------------------------------------------
  //  反射 + 折射，Schlick Fresnel 加权
  // -----------------------------------------------------------------------
  const float f0 = fresnelF0FromIor(eta);
  const float c = 1.0f - cosI;
  const float c5 = c * c * c * c * c;
  const float fresnel = glm::clamp(f0 + (1.0f - f0) * c5, 0.0f, 1.0f);

  const glm::vec3 R = reflect(ray.dir, N);
  const Ray reflectionRay(hit.position + N * kRayOffset, R);
  const Ray refractionRay(hit.position - N * kRayOffset, T);

  if (stats) {
    stats->reflectionRays += 1;
    stats->refractionRays += 1;
  }

  const glm::vec3 reflected =
      traceRay(scene, reflectionRay, depth + 1, settings, rng, stats);
  const glm::vec3 refracted =
      traceRay(scene, refractionRay, depth + 1, settings, rng, stats);

  return reflected * fresnel + refracted * (1.0f - fresnel);
}

// ---------------------------------------------------------------------------
//  traceRay：分派到自发光 / 镜面 / 介质 / 普通直接光
// ---------------------------------------------------------------------------
inline glm::vec3 traceRay(const Scene &scene, const Ray &ray, int depth,
                          const RenderSettings &settings, Rng &rng,
                          TraceStats *stats, Hit *primary) {
  Hit hit;
  if (!scene.closestHit(ray, hit, stats)) {
    if (primary) *primary = Hit();
    // 射线离开场景：查询 HDR 环境（步骤 8）；未启用时退回背景色。
    if (settings.enableEnvironment && scene.hasEnvironment) {
      return scene.environmentColor(ray.dir,
                                    glm::radians(settings.envRotationDeg));
    }
    return scene.background;
  }

  const Material &mat = scene.materials[static_cast<size_t>(hit.material)];

  if (primary) *primary = hit;
  switch (mat.type) {
    case MaterialType::Emissive:
      // 自发光表面：直接返回 emission；不参与阴影/递归。
      return mat.emission;

    case MaterialType::Mirror:
      // 关闭镜面时给一个很暗的占位色，方便做“开/关”对照图。
      if (!settings.enableMirror) {
        return mat.albedo * 0.02f;
      }
      return traceMirror(scene, hit, ray, depth, settings, rng, stats);

    case MaterialType::Dielectric:
      // 关闭玻璃时用背景色占位，直通对照使用 IOR=1。
      if (!settings.enableGlass) {
        return scene.background;
      }
      return traceDielectric(scene, hit, ray, depth, settings, rng, stats);

    case MaterialType::Lambert:
    case MaterialType::Metal:
    default:
      return shadeSurface(scene, hit, ray, settings, rng, stats);
  }
}

// ---------------------------------------------------------------------------
//  renderImageRows：渲染 [yBegin, yEnd) 这几行
// ---------------------------------------------------------------------------
//  展台每轮 1 spp，可跳过已收敛像素，并取回主射线交点。
//  多线程按行分块，每个线程写自己的行。随机流由像素/样本/维度决定，
//  所以分几次调用和一次画完的结果相同。film 必须已经是整张图的尺寸。
// ---------------------------------------------------------------------------
inline void renderImageRows(const Scene &scene, const Camera &camera,
                            const RenderSettings &settings, Film &film,
                            int yBegin, int yEnd, RenderStats &statsOut,
                            const std::atomic<bool> *cancel = nullptr,
                            const unsigned char *active = nullptr, Hit *hits = nullptr) {
  const auto startTime = std::chrono::high_resolution_clock::now();

  yBegin = std::max(0, yBegin);
  yEnd = std::min(settings.height, std::max(yBegin, yEnd));
  const int rows = yEnd - yBegin;

  int threadCount = settings.threads;
  if (threadCount <= 0) {
    threadCount = static_cast<int>(std::thread::hardware_concurrency());
    if (threadCount <= 0) {
      threadCount = 1;
    }
  }
  // 行数少于线程数时没有意义，裁剪一下。
  threadCount = std::min(threadCount, std::max(1, rows));
  threadCount = std::max(threadCount, 1);

  std::vector<TraceStats> threadStats(static_cast<size_t>(threadCount));
  std::vector<std::thread> workers;
  workers.reserve(static_cast<size_t>(threadCount));

  // 各行活跃像素数差异大，动态领取整行。
  std::atomic<int> nextRow{yBegin};

  for (int t = 0; t < threadCount && rows > 0; ++t) {
    workers.emplace_back([&, t]() {
      TraceStats &localStats = threadStats[static_cast<size_t>(t)];

      for (int y = nextRow++; y < yEnd; y = nextRow++) {
        for (int x = 0; x < settings.width; ++x) {
          if (cancel && (x % 4 == 0) && cancel->load(std::memory_order_relaxed)) return;
          const uint64_t pixelIndex =
              static_cast<uint64_t>(y) * settings.width + x;
          if (active && !active[pixelIndex]) continue;

          glm::vec3 sum(0.0f);

          for (int s = 0; s < settings.spp; ++s) {
            // 维度 0：像素抖动；维度 1：路径采样（面光源/后续间接光）。
            // sampleOffset 让渐进式渲染的第 p 次 pass 使用第 p 个样本，
            // 从而与一次性 spp=N 的渲染逐位一致。
            const uint64_t sampleIndex =
                static_cast<uint64_t>(s + settings.sampleOffset);
            Rng jitterRng = Rng::forPixelSample(settings.seed, pixelIndex,
                                                sampleIndex, 0);
            Rng pathRng = Rng::forPixelSample(settings.seed, pixelIndex,
                                              sampleIndex, 1);

            glm::vec2 jitter;
            if (settings.centerPixel) {
              jitter = glm::vec2(0.5f);
            } else if (settings.progressiveJitter) {
              // R2 序列按像素随机平移，跨 pass 均匀覆盖像素内部。
              auto shift = Rng::forPixelSample(settings.seed, pixelIndex, 0, 0);
              jitter = glm::fract(shift.next2D() + static_cast<float>(sampleIndex) *
                                  glm::vec2(0.754877666f, 0.569840296f));
            } else {
              jitter = jitterRng.next2D();
            }
            const Ray ray = camera.generateRay(static_cast<float>(x),
                                               static_cast<float>(y),
                                               jitter.x, jitter.y);
            localStats.primaryRays += 1;

            if (settings.debug != DebugMode::None) {
              // 方向图与几何无关：即使未命中也要显示射线方向。
              if (settings.debug == DebugMode::Direction) {
                sum += debugColor(Hit(), ray, DebugMode::Direction);
                continue;
              }
              // 其余调试模式需要一次最近命中。
              Hit hit;
              if (!scene.closestHit(ray, hit, &localStats)) {
                sum += scene.background;
              } else {
                sum += debugColor(hit, ray, settings.debug);
              }
              continue;
            }

            sum += traceRay(scene, ray, 0, settings, pathRng, &localStats,
                            hits ? hits + pixelIndex : nullptr);
          }

          film.at(x, y) = sum / static_cast<float>(std::max(1, settings.spp));
        }
      }
    });
  }

  for (std::thread &w : workers) {
    w.join();
  }

  // 合并线程统计。
  statsOut.trace.reset();
  for (const TraceStats &s : threadStats) {
    statsOut.trace.merge(s);
  }
  statsOut.cameraRays = statsOut.trace.primaryRays;
  statsOut.threads = threadCount;

  const auto endTime = std::chrono::high_resolution_clock::now();
  statsOut.milliseconds =
      std::chrono::duration<double, std::milli>(endTime - startTime).count();
}

// ---------------------------------------------------------------------------
//  renderImage：逐像素/逐样本渲染整张图
// ---------------------------------------------------------------------------
inline void renderImage(const Scene &scene, const Camera &camera,
                        const RenderSettings &settings, Film &film,
                        RenderStats &statsOut) {
  film.resize(settings.width, settings.height);
  renderImageRows(scene, camera, settings, film, 0, settings.height, statsOut);
}

}  // namespace rt
