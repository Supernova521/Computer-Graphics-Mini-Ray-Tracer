// ============================================================================
//  rt/integrator.h  —— Whitted 光线追踪主循环（步骤 1–16 逐步扩展）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. RenderSettings：分辨率、spp、递归深度、随机种子、线程数、调试模式、
//     阴影模式/环境/面光源等开关；
//  2. traceRay：从一条射线出发，求最近命中，调用 shadeSurface；镜面/玻璃
//     递归追踪，并按介质吸收系数对每段计长；
//  3. shadeSurface：自发光 → 直接光（Lambert/GGX）+ 二值遮挡或玻璃透射率；
//  4. shadowTransmittance / lightTransmittance：步骤 13–14 的直线透射率；
//  5. renderImage：逐像素、逐样本发射相机射线，线性累加，多线程按行分块；
//  6. 统计每条射线的图元测试次数与耗时（步骤 7/10 的性能对照）。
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
//  阴影模式
// ---------------------------------------------------------------------------
//  Binary       —— 阴影射线碰到任何物体即遮挡（旧行为，保留作对照）。
//  Transmissive —— 沿直线累计电介质界面透过率与体内吸收（步骤 13/14）。
//                  这是直线估算，不改变方向，不产生焦散。
enum class ShadowMode : int {
  Binary = 0,
  Transmissive = 1,
};

// ---------------------------------------------------------------------------
//  任务调度方式（步骤 19）
// ---------------------------------------------------------------------------
//  Rows       —— 每个任务处理一整行；
//  Tiles16x16 —— 16×16 像素块；
//  Tiles32x16 —— 32×16 像素块。
//  三种方式只改变任务领取顺序，不改变像素/样本编号与结果。
enum class RenderSchedule : int {
  Rows = 0,
  Tiles16x16 = 1,
  Tiles32x16 = 2,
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
  ShadowMode shadowMode = ShadowMode::Transmissive;
  RenderSchedule schedule = RenderSchedule::Rows;
};

// ---------------------------------------------------------------------------
//  渲染统计
// ---------------------------------------------------------------------------
struct RenderStats {
  double milliseconds = 0.0;
  // 步骤 19 的粗粒度分段：startupMs 为从调用开始到最后一个工作线程进入
  // 的时间；traceMs 为最早进入的工作线程到最后退出的并行工作窗口。
  // 细化到累积/降噪/上传的阶段计时见 Progressive::PassTiming 与展台。
  double startupMs = 0.0;
  double traceMs = 0.0;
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

// 点光和面光共用的二值几何可见性查询。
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
//  透射率查询（步骤 13）
// ---------------------------------------------------------------------------
//  沿一条有限直线段（origin → origin + tMax·dir）求出射光还剩多少能量。
//  返回 RGB 透过率，范围为 [0,1]：
//    * 不透明物体（Lambert / Metal / Mirror / Emissive）→ 立即返回黑色；
//    * 透明界面 → 逐次乘 (1 − F)，F 由无偏振 Fresnel 公式得到；
//    * 介质内部 → 乘 exp(−sigmaA · 段长)（步骤 14）；
//    * 折射率相同（|ior−1|<1e-4）的界面不产生界面损耗，直接通过。
//
//  重要限制：这里只沿着原直线查询，不按 Snell 改变方向，也不产生焦散。
//  先支持空气中的单个实心玻璃球；对多球相交、嵌套介质尚未做完整介质栈。
//  每次遇到界面后前移 kRayOffset 并缩短剩余长度，最多处理
//  kMaxShadowInterfaces 个交点，避免自相交与死循环。
// ---------------------------------------------------------------------------
constexpr int kMaxShadowInterfaces = 16;

inline glm::vec3 shadowTransmittance(const Scene &scene, const Ray &ray,
                                     float tMax,
                                     TraceStats *stats = nullptr) {
  glm::vec3 transmittance(1.0f);
  if (!(tMax > 0.0f)) {
    return transmittance;
  }

  const glm::vec3 dir = safeNormalize(ray.dir);
  glm::vec3 origin = ray.origin;
  float remaining = tMax;
  const Material *medium = nullptr;  // 当前直线段所在的介质；空气为 nullptr

  for (int interfaceCount = 0;
       interfaceCount < kMaxShadowInterfaces && remaining > kRayOffset;
       ++interfaceCount) {
    Ray segment(origin, dir, 0.0f, remaining);
    Hit hit;
    if (!scene.closestHit(segment, hit, stats)) {
      break;
    }

    // 从上一个界面走到当前界面的这段距离处于哪种介质中。
    if (medium) {
      transmittance *= beerLambertTransmittance(medium->sigmaA, hit.t);
    }

    const Material &material =
        scene.materials[static_cast<size_t>(hit.material)];
    if (material.type != MaterialType::Dielectric) {
      return glm::vec3(0.0f);  // 不透明遮挡：影子为全黑
    }

    const float ior = (material.ior > 1e-4f) ? material.ior : 1.5f;
    // 两侧折射率相同：界面不产生反射损耗。
    if (std::fabs(ior - 1.0f) > 1e-4f) {
      // 法线朝向入射侧，保证 cosI ≥ 0。
      const glm::vec3 N =
          hit.frontFace ? hit.geometricNormal : -hit.geometricNormal;
      const float cosI = glm::clamp(-glm::dot(N, dir), 0.0f, 1.0f);
      const float eta = hit.frontFace ? (1.0f / ior) : ior;
      const float F = fresnelDielectric(cosI, eta);
      transmittance *= (1.0f - F);
    }

    // 空气中的单个实心球：进入后位于该介质，离开后回到空气。
    medium = hit.frontFace ? &material : nullptr;

    // 越过交点，向前偏移，缩短剩余线段。
    const float advance = hit.t + kRayOffset;
    if (advance >= remaining) {
      remaining = 0.0f;
      break;
    }
    origin = hit.position + dir * kRayOffset;
    remaining -= advance;
  }

  // 如果灯位于介质内部（或达到交点上限时仍在介质中），最后一段也要吸收。
  if (medium) {
    transmittance *= beerLambertTransmittance(medium->sigmaA, remaining);
  }
  return glm::clamp(transmittance, glm::vec3(0.0f), glm::vec3(1.0f));
}

// 统一的可见性/透射率入口：二值模式保持旧的快速 occluded 查询，
// 透射模式只在场景确实含电介质时才做逐界面最近命中。
inline glm::vec3 lightTransmittance(const Scene &scene,
                                    const glm::vec3 &position,
                                    const glm::vec3 &geometricNormal,
                                    const glm::vec3 &target,
                                    const RenderSettings &settings,
                                    TraceStats *stats) {
  const glm::vec3 origin = position + geometricNormal * kRayOffset;
  const glm::vec3 delta = target - origin;
  const float distance = glm::length(delta);
  if (distance <= 2.0f * kRayOffset || !settings.enableShadows) {
    return glm::vec3(1.0f);
  }
  if (stats) {
    ++stats->shadowRays;
  }
  const float tMax = distance - kRayOffset;
  const Ray shadow(origin, delta / distance, kRayOffset, tMax);
  if (settings.shadowMode == ShadowMode::Transmissive &&
      scene.hasDielectric()) {
    return shadowTransmittance(scene, shadow, tMax, stats);
  }
  return scene.occluded(shadow, tMax, stats) ? glm::vec3(0.0f)
                                             : glm::vec3(1.0f);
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
  // 金属度工作流下，纯金属没有漫反射，因此环境常数项也按 (1−metallic)
  // 衰减；否则纯金属会出现额外的“金色漫反射”，与 GGX 金属定义矛盾。
  if (scene.ambientEnabled) {
    const float ambientDiffuse =
        (mat.type == MaterialType::Metal)
            ? (1.0f - glm::clamp(mat.metallic, 0.0f, 1.0f))
            : 1.0f;
    color += mul(albedo * ambientDiffuse, scene.ambientColor);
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

      // 每个采样点的直接光都乘上可见性/透射率 RGB；二值模式为 0/1。
      const glm::vec3 visibility =
          lightTransmittance(scene, hit.position, Ng, light.position, settings,
                             stats);

      const glm::vec3 f = evalDirectBRDF(mat, albedo, N, V, L);
      const glm::vec3 Li = light.intensity / dist2;  // 平方反比
      color += mul(f, mul(Li, visibility)) * NdotL;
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

        // 面光源每个采样点也乘上透射率，保留原有软阴影。
        const glm::vec3 visibility =
            lightTransmittance(scene, hit.position, Ng, y, settings, stats);

        const glm::vec3 f = evalDirectBRDF(mat, albedo, N, V, L);
        // f · Le · cosx · cosLight · A / r²
        const float weight = NdotL * lightCos * area / dist2;
        sum += mul(f, mul(light.emission, visibility) * weight);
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
// mediumSigmaA 是当前射线段所在介质的吸收系数（空气为 0）。调用者进入/离开
// 玻璃时由 traceDielectric 传入；traceRay 会在命中前先乘上该段的
// Beer–Lambert 透过率。primary 只由相机主射线传入。
inline glm::vec3 traceRay(const Scene &scene, const Ray &ray, int depth,
                          const RenderSettings &settings, Rng &rng,
                          TraceStats *stats, Hit *primary = nullptr,
                          const glm::vec3 &mediumSigmaA = glm::vec3(0.0f));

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
//  4. 否则用无偏振 Fresnel 公式计算 F（与阴影透射查询共用）：
//     颜色 = F·反射 + (1−F)·折射。
//  5. 偏移：
//       反射射线起点 p + N·ε（反射在入射侧）；
//       折射射线起点 p + T·ε（T 指向另一侧）。
//  6. 吸收（步骤 14）：traceRay 携带当前介质吸收系数，自动对射线在介质内
//     走过的每一段乘 exp(−sigmaA·d)。进入/离开界面时分清介质，反射留在
//     介质内的新段也计长，界面反射损耗与体内吸收分开计算。
//
//  当前只支持空气中的单个实心介质球；假设 frontFace=true 表示从空气进入，
//  frontFace=false 表示从该介质离开。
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
  // 射线在玻璃内部的吸收系数（正反界面之间的段都由 traceRay 计长）。
  const glm::vec3 insideSigmaA = mat.sigmaA;
  const glm::vec3 airSigmaA(0.0f);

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
    // 折射率相同但 sigmaA 非零时仍要按介质计长；从空气进入玻璃后是内部介质。
    const glm::vec3 nextSigmaA = hit.frontFace ? insideSigmaA : airSigmaA;
    return traceRay(scene, transmitted, depth + 1, settings, rng, stats,
                    nullptr, nextSigmaA);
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
    // 全反射只可能发生在介质内部，反射后的新段继续留在玻璃中并计吸收。
    return traceRay(scene, Ray(hit.position + N * kRayOffset, R), depth + 1,
                    settings, rng, stats, nullptr,
                    hit.frontFace ? airSigmaA : insideSigmaA);
  }

  // -----------------------------------------------------------------------
  //  反射 + 折射，无偏振 Fresnel 加权
  // -----------------------------------------------------------------------
  const float fresnel = fresnelDielectric(cosI, eta);

  const glm::vec3 R = reflect(ray.dir, N);
  const Ray reflectionRay(hit.position + N * kRayOffset, R);
  const Ray refractionRay(hit.position - N * kRayOffset, T);

  if (stats) {
    stats->reflectionRays += 1;
    stats->refractionRays += 1;
  }

  // 进入玻璃（frontFace=true）：反射留在空气，折射进入玻璃；
  // 离开玻璃（frontFace=false）：反射留在玻璃，折射回到空气。
  const glm::vec3 reflectionSigmaA =
      hit.frontFace ? airSigmaA : insideSigmaA;
  const glm::vec3 refractionSigmaA =
      hit.frontFace ? insideSigmaA : airSigmaA;

  const glm::vec3 reflected =
      traceRay(scene, reflectionRay, depth + 1, settings, rng, stats, nullptr,
               reflectionSigmaA);
  const glm::vec3 refracted =
      traceRay(scene, refractionRay, depth + 1, settings, rng, stats, nullptr,
               refractionSigmaA);

  return reflected * fresnel + refracted * (1.0f - fresnel);
}

// ---------------------------------------------------------------------------
//  traceRay：分派到自发光 / 镜面 / 介质 / 普通直接光
// ---------------------------------------------------------------------------
inline glm::vec3 traceRay(const Scene &scene, const Ray &ray, int depth,
                          const RenderSettings &settings, Rng &rng,
                          TraceStats *stats, Hit *primary,
                          const glm::vec3 &mediumSigmaA) {
  Hit hit;
  if (!scene.closestHit(ray, hit, stats)) {
    if (primary) *primary = Hit();
    // 射线在介质内没有再碰到边界时，可以认为在介质中走了无限远：
    // 只要存在吸收，最终透过率就是 0。相机主射线从空气出发不受影响。
    if (mediumSigmaA.x > 0.0f || mediumSigmaA.y > 0.0f ||
        mediumSigmaA.z > 0.0f) {
      return glm::vec3(0.0f);
    }
    // 射线离开场景：查询 HDR 环境（步骤 8）；未启用时退回背景色。
    if (settings.enableEnvironment && scene.hasEnvironment) {
      return scene.environmentColor(ray.dir,
                                    glm::radians(settings.envRotationDeg));
    }
    return scene.background;
  }

  const Material &mat = scene.materials[static_cast<size_t>(hit.material)];

  if (primary) *primary = hit;

  // 当前线段在介质内走过的距离：在分支之前统一吸收，界面损耗与体内吸收
  // 互不重复。hit.t 已经是表面间的实际射线长度（归一化方向）。
  // 空气中（sigmaA=0）跳过指数函数，避免给所有普通光线增加三次 exp。
  glm::vec3 segmentTransmittance(1.0f);
  if (mediumSigmaA.x > 0.0f || mediumSigmaA.y > 0.0f ||
      mediumSigmaA.z > 0.0f) {
    segmentTransmittance = beerLambertTransmittance(mediumSigmaA, hit.t);
  }

  glm::vec3 result(0.0f);
  switch (mat.type) {
    case MaterialType::Emissive:
      // 自发光表面：直接返回 emission；不参与阴影/递归。
      result = mat.emission;
      break;

    case MaterialType::Mirror:
      // 关闭镜面时给一个很暗的占位色，方便做“开/关”对照图。
      if (!settings.enableMirror) {
        result = mat.albedo * 0.02f;
      } else {
        result = traceMirror(scene, hit, ray, depth, settings, rng, stats);
      }
      break;

    case MaterialType::Dielectric:
      // 关闭玻璃时用背景色占位，直通对照使用 IOR=1。
      if (!settings.enableGlass) {
        result = scene.background;
      } else {
        result = traceDielectric(scene, hit, ray, depth, settings, rng, stats);
      }
      break;

    case MaterialType::Lambert:
    case MaterialType::Metal:
    default:
      result = shadeSurface(scene, hit, ray, settings, rng, stats);
      break;
  }

  return mul(segmentTransmittance, result);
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
  using Clock = std::chrono::steady_clock;
  const auto startTime = Clock::now();

  yBegin = std::max(0, yBegin);
  yEnd = std::min(settings.height, std::max(yBegin, yEnd));
  const int rows = yEnd - yBegin;

  // 步骤 19：把一次调用拆成动态领取的任务。Rows 等价于整行一个任务；
  // 16x16 / 32x16 为像素块。任务只决定执行顺序，不改变 RNG 或像素值。
  int tileWidth = settings.width;
  int tileHeight = 1;
  if (settings.schedule == RenderSchedule::Tiles16x16) {
    tileWidth = 16;
    tileHeight = 16;
  } else if (settings.schedule == RenderSchedule::Tiles32x16) {
    tileWidth = 32;
    tileHeight = 16;
  }
  tileWidth = std::max(1, std::min(tileWidth, settings.width));
  tileHeight = std::max(1, std::min(tileHeight, std::max(1, rows)));
  const int tilesX = (settings.width + tileWidth - 1) / tileWidth;
  const int tilesY =
      rows > 0 ? (rows + tileHeight - 1) / tileHeight : 0;
  const int taskCount = tilesX * tilesY;

  int threadCount = settings.threads;
  if (threadCount <= 0) {
    threadCount = static_cast<int>(std::thread::hardware_concurrency());
    if (threadCount <= 0) {
      threadCount = 1;
    }
  }
  // 任务数少于线程数时没有意义，裁剪一下。
  threadCount = std::min(threadCount, std::max(1, taskCount));
  threadCount = std::max(threadCount, 1);

  std::vector<TraceStats> threadStats(static_cast<size_t>(threadCount));
  std::vector<std::thread> workers;
  workers.reserve(static_cast<size_t>(threadCount));
  std::vector<Clock::time_point> workerStart(
      static_cast<size_t>(threadCount));
  std::vector<Clock::time_point> workerEnd(static_cast<size_t>(threadCount));

  // 各任务活跃像素数差异大，动态领取下一个任务。
  std::atomic<int> nextTask{0};

  for (int t = 0; t < threadCount && taskCount > 0; ++t) {
    workers.emplace_back([&, t]() {
      workerStart[static_cast<size_t>(t)] = Clock::now();
      // 无论正常结束还是取消提前退出，都记录该线程的结束时间。
      struct EndStamp {
        Clock::time_point &target;
        ~EndStamp() { target = Clock::now(); }
      } endStamp{workerEnd[static_cast<size_t>(t)]};
      TraceStats &localStats = threadStats[static_cast<size_t>(t)];

      for (int task = nextTask++; task < taskCount; task = nextTask++) {
        if (cancel && cancel->load(std::memory_order_relaxed)) {
          return;
        }
        const int tx = task % tilesX;
        const int ty = task / tilesX;
        const int x0 = tx * tileWidth;
        const int x1 = std::min(settings.width, x0 + tileWidth);
        const int y0 = yBegin + ty * tileHeight;
        const int y1 = std::min(yEnd, y0 + tileHeight);

        for (int y = y0; y < y1; ++y) {
          for (int x = x0; x < x1; ++x) {
            if (cancel && ((x & 15) == 0) &&
                cancel->load(std::memory_order_relaxed)) {
              return;
            }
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

  // 启动：调用开始到最后一个工作线程进入；并行工作窗口：最早进入的线程
  // 到最后退出的线程。总耗时仍由 endTime - startTime 给出。
  statsOut.startupMs = 0.0;
  statsOut.traceMs = 0.0;
  if (!workerStart.empty()) {
    Clock::time_point minStart = workerStart[0];
    Clock::time_point maxStart = workerStart[0];
    Clock::time_point maxEnd = workerEnd[0];
    for (size_t i = 1; i < workerStart.size(); ++i) {
      minStart = std::min(minStart, workerStart[i]);
      maxStart = std::max(maxStart, workerStart[i]);
      maxEnd = std::max(maxEnd, workerEnd[i]);
    }
    statsOut.startupMs =
        std::chrono::duration<double, std::milli>(maxStart - startTime).count();
    statsOut.traceMs =
        std::chrono::duration<double, std::milli>(maxEnd - minStart).count();
  }

  const auto endTime = Clock::now();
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
