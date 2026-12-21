// ============================================================================
//  rt/scene.h  —— 场景容器与两种查询（步骤 3、4 基础）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. Scene 持有材质、纹理、图元、点光源、矩形灯与背景色；
//  2. closestHit：遍历全部图元，返回最近命中（步骤 3 的暴力基线）；
//  3. occluded：任意命中即返回 true，用于硬/软阴影（步骤 4、11）；
//  4. 维护 TraceStats，记录图元测试次数，供 BVH 对照（步骤 7）。
//
//  与 BVH 的关系
//  ---------------------------------------------------------------------------
//  本文件先实现暴力遍历；第 3 部分会加入 Bvh 成员与 useBvh 开关，但两种
//  查询的**语义完全一致**（相同的 t 区间、相同的材质/图元编号），从而保证
//  “同一批射线、两种后端结果一致”的验收条件。
//
//  并列规则
//  ---------------------------------------------------------------------------
//  当两个图元的命中距离几乎相等（共享边、零厚度面）时，需要一个与存储顺序
//  无关的稳定规则，否则暴力遍历与 BVH 可能给出不同的图元编号。
//  本工程采用：
//      1) 距离更小者优先；
//      2) 距离差 ≤ 1e-5 时，材质编号更小者优先；
//      3) 再相同则包围盒 min 字典序更小者优先；
//      4) 再相同则图元类型更小者优先。
//  该规则只影响“并列”，对视觉颜色几乎没有影响，但能让验证脚本逐像素比较。
// ============================================================================

#pragma once

#include "rt/core.h"
#include "rt/bvh.h"
#include "rt/envmap.h"
#include "rt/geometry.h"
#include "rt/light.h"
#include "rt/material.h"
#include "rt/texture.h"

#include <chrono>
#include <string>
#include <utility>
#include <vector>

namespace rt {

// ---------------------------------------------------------------------------
//  Scene
// ---------------------------------------------------------------------------
struct Scene {
  std::string name = "scene";

  // 材质与纹理用下标引用，避免在每个 Primitive 里复制大结构。
  std::vector<Material> materials;
  std::vector<Texture> textures;

  // 图元数组。顺序可被打乱用于测试“顺序无关性”。
  std::vector<Primitive> primitives;

  // 光源。
  std::vector<PointLight> pointLights;
  RectLight areaLight;      // 主场景的矩形主灯
  bool useAreaLight = false;
  // 面光源的总功率与颜色比例：改变灯面尺寸时用它们重算 Le，
  // 保证点光/面光对照时“灯具总功率”一致。
  float areaLightPower = 500.0f;
  glm::vec3 areaLightColor{1.0f, 0.88f, 0.72f};
  // 某些场景（夜航星图室）需要与面光源同位置的点光做对照：
  // 记录该点光在 pointLights 中的下标，-1 表示没有。
  int mainPointLightIndex = -1;
  // 夜航星图室的灯光分组下标（步骤 16），供展台和 CLI 单独开关/实验。
  int fillPointLightIndex = -1;
  int beaconFillPointLightIndex = -1;
  int backFillPointLightIndex = -1;
  // 当前灯光组合是否允许主灯参与；fill/beacon/back 预设为 false。
  bool mainLightPresent = true;

  // 射线离开场景时的背景颜色（未启用 HDR 环境时使用）。
  glm::vec3 background{0.01f, 0.015f, 0.03f};

  // HDR 环境贴图（步骤 8）。由 main/viewer 加载后设置 hasEnvironment。
  EnvironmentMap environment;
  bool hasEnvironment = false;
  float environmentIntensity = 1.0f;

  // 环境光遮蔽/环境光（可选）。第 3 部分加入 HDR 后由 integrator 使用。
  bool ambientEnabled = false;
  glm::vec3 ambientColor{0.0f};

  // -------------------------------------------------------------------------
  //  BVH 状态（步骤 7）
  // -------------------------------------------------------------------------
  Bvh bvh;                  // 层次包围盒（buildBvh 后有效）
  bool useBvh = false;      // 查询后端开关；false 时走暴力遍历
  int bvhLeafSize = 6;      // 叶子图元数
  BvhSplitMode bvhSplitMode = BvhSplitMode::Median;  // 步骤 18
  double bvhBuildMs = 0.0;  // 建树耗时（毫秒）
  // 步骤 17：遮挡查询是否按入口距离优先访问近子树。false 为旧固定顺序。
  bool bvhNearFirstOcclusion = true;

  // 构建 BVH。可在图元全部加入（以及 --reverse 等操作）之后调用。
  void buildBvh(int leafSize = 6,
                BvhSplitMode splitMode = BvhSplitMode::Median) {
    bvhLeafSize = std::max(1, leafSize);
    bvhSplitMode = splitMode;
    const auto start = std::chrono::high_resolution_clock::now();
    bvh.build(primitives, bvhLeafSize, splitMode);
    const auto end = std::chrono::high_resolution_clock::now();
    bvhBuildMs =
        std::chrono::duration<double, std::milli>(end - start).count();
    useBvh = true;
  }

  // -------------------------------------------------------------------------
  //  资源添加
  // -------------------------------------------------------------------------
  int addMaterial(const Material &m) {
    materials.push_back(m);
    return static_cast<int>(materials.size()) - 1;
  }

  int addTexture(const Texture &t) {
    textures.push_back(t);
    return static_cast<int>(textures.size()) - 1;
  }

  void addSphere(const glm::vec3 &center, float radius, int material) {
    primitives.push_back(makeSpherePrimitive(center, radius, material));
  }

  void addTriangle(const glm::vec3 &v0, const glm::vec3 &v1,
                   const glm::vec3 &v2, int material) {
    // 默认法线由绕序决定；UV 设为 0，供不需要纹理的调用者使用。
    primitives.push_back(makeTrianglePrimitive(
        v0, v1, v2, glm::vec3(0.0f), glm::vec3(0.0f), glm::vec3(0.0f),
        glm::vec2(0.0f), glm::vec2(0.0f), glm::vec2(0.0f), material, false));
  }

  // 添加一个平行四边形（两个三角形）。
  // 顶点顺序 v0→v1→v2→v3 必须绕成同一方向；UV 依次为
  // (0,0),(1,0),(1,1),(0,1)，便于棋格/星图按整块面展开。
  void addQuad(const glm::vec3 &v0, const glm::vec3 &v1, const glm::vec3 &v2,
               const glm::vec3 &v3, int material) {
    const glm::vec3 n = safeNormalize(glm::cross(v1 - v0, v2 - v0));
    primitives.push_back(makeTrianglePrimitive(
        v0, v1, v2, n, n, n, glm::vec2(0.0f, 0.0f), glm::vec2(1.0f, 0.0f),
        glm::vec2(1.0f, 1.0f), material, false));
    primitives.push_back(makeTrianglePrimitive(
        v0, v2, v3, n, n, n, glm::vec2(0.0f, 0.0f), glm::vec2(1.0f, 1.0f),
        glm::vec2(0.0f, 1.0f), material, false));
  }

  // 添加轴对齐长方体（台座、支架、镜框等）。六个面各自两个三角形，
  // 绕序保证法线朝外；UV 为每个面 0..1，便于后续贴图。
  void addBox(const glm::vec3 &lo, const glm::vec3 &hi, int material) {
    const float x0 = lo.x, y0 = lo.y, z0 = lo.z;
    const float x1 = hi.x, y1 = hi.y, z1 = hi.z;

    // +X
    addQuad(glm::vec3(x1, y0, z0), glm::vec3(x1, y1, z0),
            glm::vec3(x1, y1, z1), glm::vec3(x1, y0, z1), material);
    // -X
    addQuad(glm::vec3(x0, y0, z1), glm::vec3(x0, y1, z1),
            glm::vec3(x0, y1, z0), glm::vec3(x0, y0, z0), material);
    // +Y
    addQuad(glm::vec3(x0, y1, z0), glm::vec3(x0, y1, z1),
            glm::vec3(x1, y1, z1), glm::vec3(x1, y1, z0), material);
    // -Y
    addQuad(glm::vec3(x0, y0, z1), glm::vec3(x0, y0, z0),
            glm::vec3(x1, y0, z0), glm::vec3(x1, y0, z1), material);
    // +Z
    addQuad(glm::vec3(x0, y0, z1), glm::vec3(x1, y0, z1),
            glm::vec3(x1, y1, z1), glm::vec3(x0, y1, z1), material);
    // -Z
    addQuad(glm::vec3(x1, y0, z0), glm::vec3(x0, y0, z0),
            glm::vec3(x0, y1, z0), glm::vec3(x1, y1, z0), material);
  }

  // 场景是否含电介质。阴影查询据此决定：不含玻璃时保持快速二值遮挡；
  // 含玻璃且开启透射模式时才沿直线逐界面求最近命中。
  bool hasDielectric() const {
    for (const Material &m : materials) {
      if (m.type == MaterialType::Dielectric) {
        return true;
      }
    }
    return false;
  }

  // 解析材质基色（应用贴图）。uv 由 Hit 提供。
  glm::vec3 resolveAlbedo(const Material &m, const glm::vec2 &uv) const {
    if (m.albedoTexture >= 0 &&
        m.albedoTexture < static_cast<int>(textures.size())) {
      return textures[static_cast<size_t>(m.albedoTexture)].sample(uv);
    }
    return m.albedo;
  }

  // 射线离开场景时的颜色：优先 HDR 环境，否则背景色。
  glm::vec3 environmentColor(const glm::vec3 &dir, float rotationRad) const {
    if (hasEnvironment && environment.loaded) {
      return environment.sample(dir, rotationRad) * environmentIntensity;
    }
    return background;
  }

  // -------------------------------------------------------------------------
  //  并列规则：返回 a 是否应优先于 b（仅在距离几乎相等时调用）
  // -------------------------------------------------------------------------
  bool primitiveLess(const Hit &a, const Hit &b) const {
    return hitPrecedes(a, b, primitives);
  }

  // -------------------------------------------------------------------------
  //  closestHit（暴力基线）
  // -------------------------------------------------------------------------
  //  遍历所有图元，维护当前最近距离 bestT，并把区间收紧为 [tMin, bestT]。
  //  这样后续图元只可能替换更近的命中。
  //  返回 true 表示至少命中一个图元；hit 被完整填写。
  // -------------------------------------------------------------------------
  bool closestHit(const Ray &ray, Hit &hit,
                  TraceStats *stats = nullptr) const {
    // BVH 后端与暴力遍历的语义完全一致（相同 t 区间、相同并列规则），
    // 只是查询路径不同；验证脚本会逐射线比较两者结果。
    if (useBvh && bvh.valid()) {
      return bvh.closestHit(primitives, ray, hit, stats);
    }

    Hit best;
    bool found = false;
    float bestT = ray.tMax;

    for (size_t i = 0; i < primitives.size(); ++i) {
      if (stats) {
        stats->primitiveTests += 1;
      }
      Hit candidate;
      if (!intersectPrimitive(primitives[i], ray, ray.tMin, bestT,
                              candidate)) {
        continue;
      }
      candidate.primitive = static_cast<int>(i);

      if (!found || primitiveLess(candidate, best)) {
        best = candidate;
        bestT = best.t;
        found = true;
      }
    }

    if (found) {
      hit = best;
      if (stats) {
        stats->hits += 1;
      }
    }
    return found;
  }

  // -------------------------------------------------------------------------
  //  occluded（任意命中）
  // -------------------------------------------------------------------------
  //  用于“从表面点出发、到光源/采样点之前是否有遮挡物”。
  //  tMax 由调用者设为“到光源的距离 - eps”，实现有限长度遮挡。
  //  找到任意一个命中立即返回 true（BVH 版本会利用这一点提前退出）。
  // -------------------------------------------------------------------------
  bool occluded(const Ray &ray, float tMax,
                TraceStats *stats = nullptr) const {
    if (useBvh && bvh.valid()) {
      return bvh.occluded(primitives, ray, tMax, stats,
                          bvhNearFirstOcclusion);
    }

    for (size_t i = 0; i < primitives.size(); ++i) {
      if (stats) {
        stats->primitiveTests += 1;
      }
      Hit candidate;
      if (intersectPrimitive(primitives[i], ray, ray.tMin, tMax, candidate)) {
        return true;
      }
    }
    return false;
  }

  // 场景包围盒：所有图元的并集，用于调试/自动构图。
  AABB bounds() const {
    AABB b;
    for (const Primitive &p : primitives) {
      b.expand(p.bounds);
    }
    return b;
  }
};

}  // namespace rt
