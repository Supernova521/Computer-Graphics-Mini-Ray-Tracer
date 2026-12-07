// ============================================================================
//  rt/geometry.h  —— 球体 / 三角形求交与图元描述（步骤 2、3）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. Primitive：把“球”和“三角形”统一成一个可遍历的图元
//     （材质编号 + 形状数据 + 包围盒 + 质心）；
//  2. intersectSphere：解析法 ray–sphere，按从近到远选有效根；
//  3. intersectTriangle：双面 Möller–Trumbore，重心坐标插值 UV 与着色法线；
//  4. 把求交结果完整写入 Hit（距离、位置、几何法线、平滑法线、正反面、UV）。
//
//  与作业的衔接
//  ---------------------------------------------------------------------------
//  * 球：方案步骤 2 要求“定义 Ray/Hit、有效距离区间，按从近到远选根”；
//  * 三角形：方案步骤 3 要求“双面 Möller–Trumbore、重心坐标插值 UV 与法线”；
//  * Hand-1 的网格最终会被拆成这种三角形 Primitive，交给同一个遍历器。
//
//  几何法线 vs 着色法线
//  ---------------------------------------------------------------------------
//  * geometricNormal：由绕序 cross(v1-v0, v2-v0) 归一化得到，永远朝外，
//    用于判断正反面、阴影偏移、折射界面；
//  * normal：若三角形带顶点法线，则用重心坐标插值；否则等于几何法线。
//    若插值法线与几何法线方向相反（法线数据错误/背面），翻转插值法线，
//    保证它与几何法线同侧，避免光照出现黑洞。
// ============================================================================

#pragma once

#include "rt/core.h"

#include <vector>

namespace rt {

// ---------------------------------------------------------------------------
//  1. 形状数据
// ---------------------------------------------------------------------------

// 球：中心 + 半径。
struct SphereShape {
  glm::vec3 center{0.0f};
  float radius = 1.0f;
};

// 三角形：三个顶点、三个顶点法线（可为零向量表示平面着色）、三个 UV。
// 显式保存 `hasVertexNormals`，避免用零向量判定（合法的零法线也可能出现）。
struct TriangleShape {
  glm::vec3 v0{0.0f};
  glm::vec3 v1{0.0f};
  glm::vec3 v2{0.0f};
  glm::vec3 n0{0.0f, 1.0f, 0.0f};
  glm::vec3 n1{0.0f, 1.0f, 0.0f};
  glm::vec3 n2{0.0f, 1.0f, 0.0f};
  glm::vec2 uv0{0.0f};
  glm::vec2 uv1{0.0f};
  glm::vec2 uv2{0.0f};
  bool hasVertexNormals = false;
};

// 图元类型。
enum class ShapeType : int {
  Sphere = 0,
  Triangle = 1,
};

// ---------------------------------------------------------------------------
//  2. Primitive：统一图元
// ---------------------------------------------------------------------------
//  注意：为了代码清晰，球字段和三角形字段同时存在（不做 union）。
//  本工程最大规模约 28 万三角形，每个 Primitive 约一百多字节，内存可接受；
//  若进一步优化可换成 SoA 或 union，但会影响可读性，这里不采用。
struct Primitive {
  ShapeType type = ShapeType::Sphere;
  int material = 0;

  SphereShape sphere;        // type==Sphere 时有效
  TriangleShape triangle;    // type==Triangle 时有效

  AABB bounds;               // 世界空间包围盒（球/三角形各自精确计算）
  glm::vec3 centroid{0.0f};  // 用于 BVH 中位数分割的质心
};

// ---------------------------------------------------------------------------
//  3. 求交函数前置声明
// ---------------------------------------------------------------------------
bool intersectSphere(const SphereShape &sphere, const Ray &ray, float tMin,
                     float tMax, Hit &hit);

bool intersectTriangle(const TriangleShape &tri, const Ray &ray, float tMin,
                       float tMax, Hit &hit);

// 对单个图元求交：根据 type 分派，并写入 material/primitive 编号。
// 说明：Hit::primitive 由 Scene 在遍历时填写（因为 Scene 才知道图元下标），
//       这里只填写几何与材质编号。
inline bool intersectPrimitive(const Primitive &prim, const Ray &ray,
                               float tMin, float tMax, Hit &hit) {
  bool ok = false;
  if (prim.type == ShapeType::Sphere) {
    ok = intersectSphere(prim.sphere, ray, tMin, tMax, hit);
  } else {
    ok = intersectTriangle(prim.triangle, ray, tMin, tMax, hit);
  }
  if (ok) {
    hit.material = prim.material;
  }
  return ok;
}

// ---------------------------------------------------------------------------
//  4. 球体求交
// ---------------------------------------------------------------------------
//  将射线 p(t) = o + t·d 代入球面方程 |p - c|² = r²：
//      (d·d)t² + 2(o-c)·d t + (o-c)·(o-c) - r² = 0
//  令 a=d·d（本工程 d 已归一化，a=1）、b=(o-c)·d、c=|o-c|²-r²，
//  判别式 disc = b²-a·c。
//
//  选根顺序：
//      先 t0 = (-b-√disc)/a（近根），若不在 [tMin,tMax] 再试 t1（远根）。
//      这样从球内发射的射线也能命中球面（t0 为负，t1 为正）。
//
//  返回值与写入字段：
//      t、position、geometricNormal=normalize(p-c)（朝外）、
//      frontFace = dot(d, geometricNormal) < 0、uv（经纬）、material 先置 -1。
// ---------------------------------------------------------------------------
inline bool intersectSphere(const SphereShape &sphere, const Ray &ray,
                            float tMin, float tMax, Hit &hit) {
  const glm::vec3 oc = ray.origin - sphere.center;
  const float a = glm::dot(ray.dir, ray.dir);
  if (a == 0.0f || sphere.radius <= 0.0f) {
    return false;
  }
  const float b = glm::dot(oc, ray.dir);
  const float c = glm::dot(oc, oc) - sphere.radius * sphere.radius;

  const float disc = b * b - a * c;
  if (disc < 0.0f) {
    return false;  // 射线与球面不相交
  }

  const float sqrtDisc = std::sqrt(disc);
  const float t0 = (-b - sqrtDisc) / a;
  const float t1 = (-b + sqrtDisc) / a;

  float t = t0;
  if (t < tMin || t > tMax) {
    t = t1;
    if (t < tMin || t > tMax) {
      return false;  // 两个根都不在有效区间
    }
  }

  const glm::vec3 p = ray.at(t);
  const glm::vec3 outward = safeNormalize(p - sphere.center);

  hit.hit = true;
  hit.t = t;
  hit.position = p;
  hit.geometricNormal = outward;
  hit.normal = outward;
  hit.frontFace = glm::dot(ray.dir, outward) < 0.0f;
  hit.material = -1;

  // 球面 UV：经度 atan2(z,x) 映射到 [0,1]，纬度 acos(y) 映射到 [0,1]。
  // 本工程主场景的球不使用贴图，该 UV 供后续扩展（如环境球、棋盘球）。
  hit.uv = glm::vec2(
      std::atan2(outward.z, outward.x) * (0.5f * kInvPi) + 0.5f,
      std::acos(glm::clamp(outward.y, -1.0f, 1.0f)) * kInvPi);
  return true;
}

// ---------------------------------------------------------------------------
//  5. 三角形求交（Möller–Trumbore，双面）
// ---------------------------------------------------------------------------
//  令 e1=v1-v0、e2=v2-v0、pvec=d×e2，则 det=e1·pvec。
//  det 接近 0 表示射线与三角形平面平行。
//  tvec=o-v0，u=(tvec·pvec)/det，qvec=tvec×e1，v=(d·qvec)/det，
//  t=(e2·qvec)/det。
//
//  双面：不对 det 取绝对值后强制同号，而是保留符号；
//  u、v 的公式在 det<0 时仍然给出正确的重心坐标，从而允许从背面命中。
//
//  边界容差：
//      书上的写法是 u<0 || u>1；由于浮点误差，贴着边的射线可能被判掉，
//      造成共享边上的裂缝。这里用 1e-6 的容差，并在最后 clamp 重心坐标。
// ---------------------------------------------------------------------------
inline bool intersectTriangle(const TriangleShape &tri, const Ray &ray,
                              float tMin, float tMax, Hit &hit) {
  const glm::vec3 e1 = tri.v1 - tri.v0;
  const glm::vec3 e2 = tri.v2 - tri.v0;

  const glm::vec3 pvec = glm::cross(ray.dir, e2);
  const float det = glm::dot(e1, pvec);

  // 平行测试。双面求交，因此只判断 |det| 是否过小。
  if (std::fabs(det) < 1e-8f) {
    return false;
  }

  const float invDet = 1.0f / det;
  const glm::vec3 tvec = ray.origin - tri.v0;

  float u = glm::dot(tvec, pvec) * invDet;
  if (u < -1e-6f || u > 1.0f + 1e-6f) {
    return false;
  }

  const glm::vec3 qvec = glm::cross(tvec, e1);
  float v = glm::dot(ray.dir, qvec) * invDet;
  if (v < -1e-6f || u + v > 1.0f + 1e-6f) {
    return false;
  }

  const float t = glm::dot(e2, qvec) * invDet;
  if (t < tMin || t > tMax) {
    return false;
  }

  // 把可能越界百万分之一的重心坐标夹回有效范围，保证插值结果稳定。
  u = glm::clamp(u, 0.0f, 1.0f);
  v = glm::clamp(v, 0.0f, 1.0f);
  if (u + v > 1.0f) {
    const float scale = 1.0f / (u + v);
    u *= scale;
    v *= scale;
  }
  const float w = 1.0f - u - v;

  // 几何法线由绕序决定，永远朝外（对于封闭网格即指向外部）。
  glm::vec3 geoN = safeNormalize(glm::cross(e1, e2));
  if (glm::dot(geoN, geoN) <= 0.0f) {
    return false;  // 退化三角形（面积为零）
  }

  hit.hit = true;
  hit.t = t;
  hit.position = ray.at(t);
  hit.geometricNormal = geoN;

  // 重心插值着色法线 / UV。UV 使用同一组权重 (w,u,v)。
  glm::vec3 shadingN = geoN;
  if (tri.hasVertexNormals) {
    shadingN = safeNormalize(w * tri.n0 + u * tri.n1 + v * tri.n2);
  }
  if (glm::dot(shadingN, shadingN) <= 0.0f) {
    shadingN = geoN;
  }
  // 若插值法线与几何法线反向（法线数据错误或背面三角形），翻转它，
  // 保证“法线朝向与绕序一致”，避免直接光照出现整片黑色。
  if (glm::dot(shadingN, geoN) < 0.0f) {
    shadingN = -shadingN;
  }
  hit.normal = shadingN;
  hit.frontFace = glm::dot(ray.dir, geoN) < 0.0f;
  hit.uv = w * tri.uv0 + u * tri.uv1 + v * tri.uv2;
  hit.material = -1;
  return true;
}

// ---------------------------------------------------------------------------
//  6. 图元构造工具
// ---------------------------------------------------------------------------

// 构造球图元。
//  * 包围盒：中心 ± 半径（紧致）；
//  * 质心：球心（BVH 分割用）。
inline Primitive makeSpherePrimitive(const glm::vec3 &center, float radius,
                                     int material) {
  Primitive p;
  p.type = ShapeType::Sphere;
  p.material = material;
  p.sphere.center = center;
  p.sphere.radius = radius;
  p.bounds = AABB(center - glm::vec3(radius), center + glm::vec3(radius));
  p.centroid = center;
  return p;
}

// 构造三角形图元（带顶点法线 + UV）。
//  * 包围盒：三个顶点逐分量 min/max；退化时某一轴可能零厚度，AABB 仍然 valid；
//  * 质心：三顶点平均。
inline Primitive makeTrianglePrimitive(const glm::vec3 &v0, const glm::vec3 &v1,
                                       const glm::vec3 &v2, const glm::vec3 &n0,
                                       const glm::vec3 &n1, const glm::vec3 &n2,
                                       const glm::vec2 &uv0,
                                       const glm::vec2 &uv1,
                                       const glm::vec2 &uv2, int material,
                                       bool hasVertexNormals = true) {
  Primitive p;
  p.type = ShapeType::Triangle;
  p.material = material;
  p.triangle.v0 = v0;
  p.triangle.v1 = v1;
  p.triangle.v2 = v2;
  p.triangle.n0 = n0;
  p.triangle.n1 = n1;
  p.triangle.n2 = n2;
  p.triangle.uv0 = uv0;
  p.triangle.uv1 = uv1;
  p.triangle.uv2 = uv2;
  p.triangle.hasVertexNormals = hasVertexNormals;

  p.bounds = AABB();
  p.bounds.expand(v0);
  p.bounds.expand(v1);
  p.bounds.expand(v2);

  p.centroid = (v0 + v1 + v2) * (1.0f / 3.0f);
  return p;
}

// ---------------------------------------------------------------------------
//  7. 命中优先规则（暴力遍历与 BVH 共用）
// ---------------------------------------------------------------------------
//  BVH 的访问顺序与暴力遍历不同；如果两个图元的命中距离几乎相等（共享边、
//  零厚度面），仅靠“先到先得”会让两种后端给出不同的图元编号。这里定义
//  一个与访问顺序无关的稳定规则：
//      1) 先选可表示的最近 t，与遍历中的闭区间上界 bestT 一致；
//      2) t 完全相同时，材质编号更小者优先；
//      3) 再相同则包围盒 min 字典序更小者优先；
//      4) 再按形状类型、同一场景内的图元编号排序。
//  该规则只影响“并列命中”，对最终颜色几乎没有影响，但能让验证脚本做
//  严格的逐射线比较。
// ---------------------------------------------------------------------------
inline bool hitPrecedes(const Hit &a, const Hit &b,
                        const std::vector<Primitive> &primitives) {
  if (a.t != b.t) {
    return a.t < b.t;
  }

  // 并列：需要两个合法的图元下标才能比较包围盒。
  if (a.primitive < 0 || b.primitive < 0 ||
      a.primitive >= static_cast<int>(primitives.size()) ||
      b.primitive >= static_cast<int>(primitives.size())) {
    return a.primitive < b.primitive;
  }

  const Primitive &pa = primitives[static_cast<size_t>(a.primitive)];
  const Primitive &pb = primitives[static_cast<size_t>(b.primitive)];

  if (pa.material != pb.material) {
    return pa.material < pb.material;
  }
  if (pa.bounds.min.x != pb.bounds.min.x) {
    return pa.bounds.min.x < pb.bounds.min.x;
  }
  if (pa.bounds.min.y != pb.bounds.min.y) {
    return pa.bounds.min.y < pb.bounds.min.y;
  }
  if (pa.bounds.min.z != pb.bounds.min.z) {
    return pa.bounds.min.z < pb.bounds.min.z;
  }
  if (pa.type != pb.type) {
    return static_cast<int>(pa.type) < static_cast<int>(pb.type);
  }
  return a.primitive < b.primitive;
}

}  // namespace rt
