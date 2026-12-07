// ============================================================================
//  rt/core.h  —— 光线追踪器的最底层公共定义
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. 定义整个工程都会用到的数学常量（π、无穷远、epsilon）；
//  2. 定义 Ray（射线）、Hit（命中记录）、AABB（轴对齐包围盒）三个核心结构；
//  3. 提供少量不依赖具体几何体的工具函数：反射、折射、法线朝前、颜色裁剪、
//     二次方程求根、AABB 求交。
//
//  数据流
//  ---------------------------------------------------------------------------
//  Camera 产生 Ray → Scene/BVH 用 Ray 求交 → 得到 Hit → Integrator 用 Hit
//  计算颜色。AABB 同时被 Scene（暴力求交的粗判）与 BVH（层次包围盒）使用。
//
//  设计说明
//  ---------------------------------------------------------------------------
//  * 光线方向约定为**单位向量**，t 就是世界空间距离，便于做距离衰减与
//    阴影射线长度限制；相机与几何代码必须保证 dir 已归一化。
//  * Hit 同时保存“几何法线 geometricNormal”和“着色法线 normal”：
//      - 几何法线由球心方向 / 三角形绕序决定，永远朝外，用于判断正反面、
//        偏移阴影射线起点、Snell 折射的界面法线；
//      - 着色法线可以是插值后的平滑法线，用于光照；两者在平面/低模上相同。
//  * t 的有效区间统一用 [tMin, tMax)，由调用者写入 Ray；这样同一套求交函数
//    既能做最近命中（tMax 初始为无穷），也能做阴影/遮挡查询（tMax=光源距离）。
// ============================================================================

#pragma once

// GLM 是本次复用的第三方数学库（third_party/glm，版本 0.9.8.5）。
// 关闭 GLM 的实验性提示，避免旧版本在新编译器下产生大量警告。
#define GLM_FORCE_RADIANS
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace rt {

// ---------------------------------------------------------------------------
//  1. 数学常量
// ---------------------------------------------------------------------------

// π 使用 GLM 提供的常量，避免自己写近似值造成精度不一致。
constexpr float kPi = glm::pi<float>();
constexpr float kTwoPi = 2.0f * kPi;
constexpr float kInvPi = 1.0f / kPi;

// 浮点比较的通用 epsilon。几何求交里用更宽松的阈值，避免自相交。
constexpr float kEpsilon = 1e-6f;

// 光线起点沿法线偏移的距离。阴影射线、反射/折射递归射线都必须偏移，
// 否则会立刻命中发出该射线的同一个表面（shadow acne）。
constexpr float kRayOffset = 1e-4f;

// 平行轴的判定阈值：|dir[axis]| 小于它时认为射线与该轴垂直。
// 此时不能做除法，只能用“起点是否落在 slab 内”判断。
constexpr float kAxisEpsilon = 1e-8f;

// 无穷远：Ray::tMax 的默认值，也是 Hit 未命中时的初始距离。
constexpr float kInfinity = std::numeric_limits<float>::infinity();

// ---------------------------------------------------------------------------
//  2. 工具函数
// ---------------------------------------------------------------------------

// 安全归一化：长度为 0 时返回零向量，避免 NaN 污染整条光线。
inline glm::vec3 safeNormalize(const glm::vec3 &v) {
  const float len2 = glm::dot(v, v);
  if (len2 <= 1e-20f) {
    return glm::vec3(0.0f);
  }
  return v * (1.0f / std::sqrt(len2));
}

// 把法线翻到与给定方向同侧（通常传 -ray.dir，即“朝向观察者”）。
// 用于双面表面的着色：无论从正面还是背面看，N 都朝向来光/视线一侧。
inline glm::vec3 faceForward(const glm::vec3 &n, const glm::vec3 &toward) {
  return (glm::dot(n, toward) < 0.0f) ? -n : n;
}

// 理想镜面反射：R = D - 2(D·N)N。
// D 为入射方向（指向表面），N 为单位法线，返回单位反射方向。
inline glm::vec3 reflect(const glm::vec3 &d, const glm::vec3 &n) {
  return d - 2.0f * glm::dot(d, n) * n;
}

// 颜色/辐射亮度裁剪：负值对渲染没有物理意义，且会在色调映射时产生
// NaN；NaN 也在这里被替换为 0。上限由调用者按需另行限制。
inline glm::vec3 sanitizeColor(const glm::vec3 &c) {
  glm::vec3 out;
  for (int i = 0; i < 3; ++i) {
    const float v = c[i];
    out[i] = std::isfinite(v) ? std::max(0.0f, v) : 0.0f;
  }
  return out;
}

// 逐分量乘法，写起来比 glm::compMul 更直观。
inline glm::vec3 mul(const glm::vec3 &a, const glm::vec3 &b) {
  return glm::vec3(a.x * b.x, a.y * b.y, a.z * b.z);
}

// 求实系数二次方程 a t² + b t + c = 0 的两个根。
// 返回根的个数（0/1/2），根按从小到大写入 t0、t1。
// 该函数供球体求交使用；判别式接近 0 时按单根处理，减少数值抖动。
inline int solveQuadratic(float a, float b, float c, float &t0, float &t1) {
  const float disc = b * b - 4.0f * a * c;
  if (disc < 0.0f) {
    return 0;
  }
  if (disc < kEpsilon) {
    t0 = t1 = -0.5f * b / a;
    return 1;
  }
  const float sqrtDisc = std::sqrt(disc);
  const float q = -0.5f * (b + (b >= 0.0f ? sqrtDisc : -sqrtDisc));
  t0 = q / a;
  t1 = c / q;
  if (t0 > t1) {
    std::swap(t0, t1);
  }
  return 2;
}

// ---------------------------------------------------------------------------
//  3. Ray：一条带有效区间的射线
// ---------------------------------------------------------------------------
//  origin + t * dir,  t ∈ [tMin, tMax)
//  * dir 必须是单位向量；
//  * tMin 一般取 0（或一个很小的正数，避免起点自相交）；
//  * 阴影查询把 tMax 设为“到光源的距离 - eps”，实现有限长度遮挡测试。
struct Ray {
  glm::vec3 origin{0.0f};
  glm::vec3 dir{0.0f, 0.0f, -1.0f};
  float tMin = 0.0f;
  float tMax = kInfinity;

  Ray() = default;

  Ray(const glm::vec3 &o, const glm::vec3 &d, float t0 = 0.0f,
      float t1 = kInfinity)
      : origin(o), dir(d), tMin(t0), tMax(t1) {}

  // 取射线上参数 t 处的点。调用者需保证 t 在有效区间内。
  glm::vec3 at(float t) const { return origin + t * dir; }
};

// ---------------------------------------------------------------------------
//  4. Hit：一次成功求交的全部信息
// ---------------------------------------------------------------------------
//  约定：
//  * t           —— 沿射线的命中距离（世界单位）；
//  * position    —— 命中点 = ray.at(t)；
//  * geometricNormal —— 朝外的几何法线（球：p-center；三角形：按绕序叉积）；
//  * normal      —— 着色法线（可为插值平滑法线），已翻到与几何法线同侧；
//  * frontFace   —— 射线是否从正面击中（dot(ray.dir, geometricNormal) < 0）；
//  * uv          —— 纹理坐标（球为经纬，三角形为重心插值）；
//  * material    —— Material 在 Scene::materials 中的下标；
//  * primitive   —— Primitive 在 Scene::primitives 中的下标（调试/并列规则用）。
struct Hit {
  bool hit = false;
  float t = kInfinity;
  glm::vec3 position{0.0f};
  glm::vec3 geometricNormal{0.0f, 1.0f, 0.0f};
  glm::vec3 normal{0.0f, 1.0f, 0.0f};
  bool frontFace = true;
  glm::vec2 uv{0.0f};
  int material = -1;
  int primitive = -1;
};

// ---------------------------------------------------------------------------
//  4.5 TraceStats：求交统计
// ---------------------------------------------------------------------------
//  放在 core.h 而不是 scene.h，是为了让 BVH（bvh.h）与 Scene 都能使用，
//  同时避免 scene.h ↔ bvh.h 的循环包含。
//  所有查询函数都接受一个可空的 TraceStats*；为空时不做统计，避免在
//  交互预览等不需要计数的路径上增加开销。
// ---------------------------------------------------------------------------
struct TraceStats {
  uint64_t primaryRays = 0;    // 相机主射线数
  uint64_t shadowRays = 0;     // 阴影/遮挡射线数
  uint64_t reflectionRays = 0; // 镜面递归射线数（步骤 5）
  uint64_t refractionRays = 0; // 折射递归射线数（步骤 6）
  uint64_t primitiveTests = 0; // 精确图元求交次数
  uint64_t aabbTests = 0;      // AABB 测试次数（BVH 用）
  uint64_t bvhNodeTests = 0;   // BVH 内部节点测试次数
  uint64_t hits = 0;           // 成功命中的主射线/递归射线数

  void reset() { *this = TraceStats(); }

  // 把另一个线程的统计合并进来（多线程渲染时用）。
  void merge(const TraceStats &other) {
    primaryRays += other.primaryRays;
    shadowRays += other.shadowRays;
    reflectionRays += other.reflectionRays;
    refractionRays += other.refractionRays;
    primitiveTests += other.primitiveTests;
    aabbTests += other.aabbTests;
    bvhNodeTests += other.bvhNodeTests;
    hits += other.hits;
  }
};

// ---------------------------------------------------------------------------
//  5. AABB：轴对齐包围盒
// ---------------------------------------------------------------------------
//  用 min/max 两个角点表示。默认构造为“空盒”（min=+∞, max=-∞），
//  expand(point) 可以逐步把点包进来；这对逐图元构建包围盒非常方便。
struct AABB {
  glm::vec3 min{kInfinity};
  glm::vec3 max{-kInfinity};

  AABB() = default;
  AABB(const glm::vec3 &mn, const glm::vec3 &mx) : min(mn), max(mx) {}

  // 盒是否包含至少一个有效点。
  bool valid() const {
    return min.x <= max.x && min.y <= max.y && min.z <= max.z;
  }

  // 把一个点纳入包围盒。
  void expand(const glm::vec3 &p) {
    min = glm::min(min, p);
    max = glm::max(max, p);
  }

  // 把另一个包围盒纳入当前盒（BVH 自底向上合并时使用）。
  void expand(const AABB &b) {
    if (!b.valid()) {
      return;
    }
    min = glm::min(min, b.min);
    max = glm::max(max, b.max);
  }

  // 三个轴的长度。
  glm::vec3 extent() const { return max - min; }

  // 表面积，用于（可选的）SAH 代价估计；本工程主 BVH 用中位数分割，
  // 但仍保留该函数供调试统计与后续扩展。
  float surfaceArea() const {
    const glm::vec3 e = glm::max(extent(), glm::vec3(0.0f));
    return 2.0f * (e.x * e.y + e.y * e.z + e.z * e.x);
  }

  // 盒中心。
  glm::vec3 center() const { return 0.5f * (min + max); }
};

// ---------------------------------------------------------------------------
//  6. 射线与 AABB 求交（三轴 slab 法）
// ---------------------------------------------------------------------------
//  原理：对每个轴计算射线进入/离开该轴 slab 的参数区间，
//       三个区间的交集非空则与盒相交。
//
//  必须覆盖的边界情况（方案第 7 步明确要求）：
//  1. 射线方向某个分量为 0（平行于某个 slab 面）：
//     不能除以 0；改为判断 origin 是否落在 [min,max] 内。
//  2. 零厚度盒（如单个平面三角形的包围盒在某一轴上 min==max）：
//     只要射线穿过该平面且另外两轴在范围内，仍然算相交。
//  3. 射线起点在盒内：tNear 会被裁剪到 tMin，返回 true。
//  4. tMax 有限：用于阴影射线，超过光源距离的盒直接拒绝。
//
//  参数：
//    box   —— 待测包围盒
//    ray   —— 射线（dir 不必归一化，但本工程保证归一化）
//    tMin/tMax —— 有效区间，通常传 ray.tMin/ray.tMax
//    tEnter —— 可选输出：射线进入盒子的参数 t（起点在盒内时为 tMin）
//  返回：是否相交（BVH 用 tEnter 做“近子树优先”排序）
// ---------------------------------------------------------------------------
inline bool intersectAABB(const AABB &box, const Ray &ray, float tMin,
                          float tMax, float *tEnter = nullptr) {
  if (!box.valid()) {
    return false;
  }
  float t0 = tMin;
  float t1 = tMax;

  for (int axis = 0; axis < 3; ++axis) {
    const float o = ray.origin[axis];
    const float d = ray.dir[axis];

    if (std::fabs(d) < kAxisEpsilon) {
      // 平行轴：射线的该坐标必须落在 slab 内部，否则永远无法进入盒子。
      if (o < box.min[axis] || o > box.max[axis]) {
        return false;
      }
      continue;
    }

    const float invD = 1.0f / d;
    float tn = (box.min[axis] - o) * invD;
    float tf = (box.max[axis] - o) * invD;
    if (tn > tf) {
      std::swap(tn, tf);
    }

    // 与已有区间求交集。
    t0 = std::max(t0, tn);
    t1 = std::min(t1, tf);
    if (t0 > t1) {
      return false;
    }
  }

  if (tEnter) {
    *tEnter = t0;
  }
  return true;
}

}  // namespace rt
