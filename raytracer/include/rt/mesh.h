// ============================================================================
//  rt/mesh.h  —— 自有二进制三角网格与 Hand-1 网格接入（步骤 3、7）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. TriangleMesh：CPU 端的顶点位置/法线/UV/索引容器；
//  2. loadRtMesh：读取 tools/export_hand_mesh.cpp 生成的自有格式；
//  3. addMeshToScene：把网格按模型矩阵变换后逐三角形加入 Scene。
//
//  为什么不在运行期直接读 FBX
//  ---------------------------------------------------------------------------
//  * FBX 需要 assimp；Hand-1 提供的 assimp.lib 是 MSVC 导入库，MinGW 直接
//    链接 DLL 虽然可行，但会让最终程序依赖 assimp.dll 及其一堆运行时；
//  * 本工程的性能实验只需要**静态几何**，不需要骨骼/动画；
//  * 因此用 assimp 的 C API 在开发期导出一次 `assets/hand_static.mesh`，
//    运行期只读自有二进制，零第三方依赖、加载稳定、便于逐字节验证。
//
//  文件格式（小端）
//  ---------------------------------------------------------------------------
//      char[8]  magic = "RTMESH1\0"
//      uint32   vertexCount
//      uint32   triangleCount
//      float    positions[3 * vertexCount]
//      float    normals[3 * vertexCount]     （可选，全 0 表示无顶点法线）
//      float    uvs[2 * vertexCount]         （可选，全 0 表示无 UV）
//      uint32   indices[3 * triangleCount]
//  所有数组连续存放，无对齐填充；读取时一次性读入再校验大小。
// ============================================================================

#pragma once

#include "rt/core.h"
#include "rt/geometry.h"
#include "rt/scene.h"

// glm::translate / glm::scale 在 gtc 扩展里；0.9.8.5 需要显式包含。
#include <glm/gtc/matrix_transform.hpp>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace rt {

// ---------------------------------------------------------------------------
//  TriangleMesh
// ---------------------------------------------------------------------------
struct TriangleMesh {
  std::vector<glm::vec3> positions;
  std::vector<glm::vec3> normals;  // 可为空
  std::vector<glm::vec2> uvs;      // 可为空
  std::vector<uint32_t> indices;   // 3 * triangleCount

  size_t triangleCount() const { return indices.size() / 3; }

  AABB bounds() const {
    AABB b;
    for (const glm::vec3 &p : positions) {
      b.expand(p);
    }
    return b;
  }
};

// ---------------------------------------------------------------------------
//  读取自有网格
// ---------------------------------------------------------------------------
//  返回 false 并写入 error 字符串；所有尺寸都做上限检查，避免损坏文件
//  造成超大内存分配。
// ---------------------------------------------------------------------------
inline bool loadRtMesh(const std::string &path, TriangleMesh &mesh,
                       std::string &error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    error = "cannot open mesh file: " + path;
    return false;
  }

  char magic[8] = {};
  in.read(magic, 8);
  if (!in || std::memcmp(magic, "RTMESH1", 7) != 0) {
    error = "bad mesh magic (expect RTMESH1): " + path;
    return false;
  }

  uint32_t vertexCount = 0;
  uint32_t triangleCount = 0;
  in.read(reinterpret_cast<char *>(&vertexCount), sizeof(vertexCount));
  in.read(reinterpret_cast<char *>(&triangleCount), sizeof(triangleCount));
  if (!in) {
    error = "truncated mesh header: " + path;
    return false;
  }

  // 合理性检查：单文件最多 2000 万顶点 / 2000 万三角形。
  if (vertexCount == 0 || vertexCount > 20000000u ||
      triangleCount > 20000000u) {
    error = "unreasonable mesh size";
    return false;
  }

  mesh.positions.resize(vertexCount);
  mesh.normals.resize(vertexCount);
  mesh.uvs.resize(vertexCount);
  mesh.indices.resize(static_cast<size_t>(triangleCount) * 3);

  in.read(reinterpret_cast<char *>(mesh.positions.data()),
          static_cast<std::streamsize>(sizeof(glm::vec3) * vertexCount));
  in.read(reinterpret_cast<char *>(mesh.normals.data()),
          static_cast<std::streamsize>(sizeof(glm::vec3) * vertexCount));
  in.read(reinterpret_cast<char *>(mesh.uvs.data()),
          static_cast<std::streamsize>(sizeof(glm::vec2) * vertexCount));
  in.read(reinterpret_cast<char *>(mesh.indices.data()),
          static_cast<std::streamsize>(sizeof(uint32_t) * 3 * triangleCount));
  if (!in) {
    error = "truncated mesh payload: " + path;
    return false;
  }

  // 索引越界检查：坏数据会在求交时访问越界，必须在加载期拦住。
  const uint32_t vmax = vertexCount;
  for (uint32_t idx : mesh.indices) {
    if (idx >= vmax) {
      error = "mesh index out of range";
      return false;
    }
  }

  // 若法线数组全为零，视为“无顶点法线”，在接入场景时用面法线。
  bool anyNormal = false;
  for (const glm::vec3 &n : mesh.normals) {
    if (glm::dot(n, n) > 1e-12f) {
      anyNormal = true;
      break;
    }
  }
  if (!anyNormal) {
    mesh.normals.clear();
  }

  return true;
}

// ---------------------------------------------------------------------------
//  把网格加入场景
// ---------------------------------------------------------------------------
//  参数：
//    scene    —— 目标场景
//    mesh     —— CPU 网格
//    model    —— 模型矩阵（位置/旋转/缩放）
//    material —— 材质下标
//    smooth   —— 是否使用网格自带顶点法线；false 时用面法线
//
//  法线变换：
//    顶点的法线不能用模型矩阵直接变换（非等比缩放会错），
//    正确做法是逆转置矩阵：N' = normalize(transpose(inverse(mat3(model)))·N)。
//
//  UV：
//    若非空则直接使用；否则写 0。棋盘/星图这类解析图案不依赖网格 UV。
// ---------------------------------------------------------------------------
inline void addMeshToScene(Scene &scene, const TriangleMesh &mesh,
                           const glm::mat4 &model, int material,
                           bool smooth = true) {
  const glm::mat3 normalMatrix =
      glm::transpose(glm::inverse(glm::mat3(model)));

  const bool hasUV = mesh.uvs.size() == mesh.positions.size();
  const bool hasNormals = smooth && !mesh.normals.empty();

  for (size_t t = 0; t < mesh.triangleCount(); ++t) {
    const uint32_t i0 = mesh.indices[t * 3 + 0];
    const uint32_t i1 = mesh.indices[t * 3 + 1];
    const uint32_t i2 = mesh.indices[t * 3 + 2];

    const glm::vec3 v0 = glm::vec3(model * glm::vec4(mesh.positions[i0], 1.0f));
    const glm::vec3 v1 = glm::vec3(model * glm::vec4(mesh.positions[i1], 1.0f));
    const glm::vec3 v2 = glm::vec3(model * glm::vec4(mesh.positions[i2], 1.0f));

    glm::vec3 n0, n1, n2;
    if (hasNormals) {
      n0 = safeNormalize(normalMatrix * mesh.normals[i0]);
      n1 = safeNormalize(normalMatrix * mesh.normals[i1]);
      n2 = safeNormalize(normalMatrix * mesh.normals[i2]);
    } else {
      // 面法线；之后用同一个值填三个顶点，但标记 hasVertexNormals=false。
      n0 = n1 = n2 = safeNormalize(glm::cross(v1 - v0, v2 - v0));
    }

    const glm::vec2 uv0 = hasUV ? mesh.uvs[i0] : glm::vec2(0.0f);
    const glm::vec2 uv1 = hasUV ? mesh.uvs[i1] : glm::vec2(0.0f);
    const glm::vec2 uv2 = hasUV ? mesh.uvs[i2] : glm::vec2(0.0f);

    scene.primitives.push_back(makeTrianglePrimitive(
        v0, v1, v2, n0, n1, n2, uv0, uv1, uv2, material, hasNormals));
  }
}

// ---------------------------------------------------------------------------
//  makeTorusMesh：程序化圆环（步骤 9 的铜环、步骤 12 的两圈黄铜环）
// ---------------------------------------------------------------------------
//  参数：
//    majorRadius —— 圆环中心线半径 R
//    minorRadius —— 管截面半径 r
//    majorSegments / minorSegments —— 两个方向的细分
//
//  参数方程（圆环位于 XY 平面，轴为 +Z）：
//      P(u,v) = ((R + r cos v) cos u,
//                (R + r cos v) sin u,
//                r sin v)
//      N(u,v) = (cos v cos u, cos v sin u, sin v)
//  三角形绕序：(i,j) → (i+1,j) → (i+1,j+1)，cross(P_u,P_v) 朝外。
//
//  顶点按 (majorSegments+1)×(minorSegments+1) 复制（含接缝），这样 UV 连续、
//  法线不会在接缝处平均错；代价是少量重复顶点，对 10 万级规模可接受。
// ---------------------------------------------------------------------------
inline TriangleMesh makeTorusMesh(float majorRadius, float minorRadius,
                                  int majorSegments = 128,
                                  int minorSegments = 48) {
  TriangleMesh mesh;
  majorSegments = std::max(3, majorSegments);
  minorSegments = std::max(3, minorSegments);

  const int cols = minorSegments + 1;
  const size_t vertexCount =
      static_cast<size_t>(majorSegments + 1) * cols;

  mesh.positions.reserve(vertexCount);
  mesh.normals.reserve(vertexCount);
  mesh.uvs.reserve(vertexCount);
  mesh.indices.reserve(static_cast<size_t>(majorSegments) * minorSegments * 6);

  for (int i = 0; i <= majorSegments; ++i) {
    const float u = kTwoPi * static_cast<float>(i) / majorSegments;
    const float cu = std::cos(u);
    const float su = std::sin(u);

    for (int j = 0; j <= minorSegments; ++j) {
      const float v = kTwoPi * static_cast<float>(j) / minorSegments;
      const float cv = std::cos(v);
      const float sv = std::sin(v);

      const float ring = majorRadius + minorRadius * cv;
      mesh.positions.emplace_back(ring * cu, ring * su, minorRadius * sv);
      mesh.normals.emplace_back(cv * cu, cv * su, sv);
      mesh.uvs.emplace_back(static_cast<float>(i) / majorSegments,
                            static_cast<float>(j) / minorSegments);
    }
  }

  for (int i = 0; i < majorSegments; ++i) {
    for (int j = 0; j < minorSegments; ++j) {
      const uint32_t a = static_cast<uint32_t>(i * cols + j);
      const uint32_t b = static_cast<uint32_t>((i + 1) * cols + j);
      const uint32_t c = static_cast<uint32_t>((i + 1) * cols + j + 1);
      const uint32_t d = static_cast<uint32_t>(i * cols + j + 1);

      mesh.indices.push_back(a);
      mesh.indices.push_back(b);
      mesh.indices.push_back(c);

      mesh.indices.push_back(a);
      mesh.indices.push_back(c);
      mesh.indices.push_back(d);
    }
  }

  return mesh;
}

// ---------------------------------------------------------------------------
//  makeDiskMesh：圆盘（镜面、灯面等）
// ---------------------------------------------------------------------------
//  圆盘位于 XY 平面，法线 +Z；中心一个顶点 + 外圈 segments 个顶点，
//  三角形扇形绕序 (center, i, i+1) 保证从 +Z 看是逆时针、法线朝外。
// ---------------------------------------------------------------------------
inline TriangleMesh makeDiskMesh(float radius, int segments = 96) {
  TriangleMesh mesh;
  segments = std::max(3, segments);

  mesh.positions.push_back(glm::vec3(0.0f));
  mesh.normals.push_back(glm::vec3(0.0f, 0.0f, 1.0f));
  mesh.uvs.push_back(glm::vec2(0.5f, 0.5f));

  for (int i = 0; i < segments; ++i) {
    const float a = kTwoPi * static_cast<float>(i) / segments;
    const float c = std::cos(a);
    const float s = std::sin(a);
    mesh.positions.emplace_back(radius * c, radius * s, 0.0f);
    mesh.normals.emplace_back(0.0f, 0.0f, 1.0f);
    mesh.uvs.emplace_back(0.5f + 0.5f * c, 0.5f + 0.5f * s);
  }

  for (int i = 0; i < segments; ++i) {
    const uint32_t a = static_cast<uint32_t>(i + 1);
    const uint32_t b = static_cast<uint32_t>((i + 1) % segments + 1);
    mesh.indices.push_back(0);
    mesh.indices.push_back(a);
    mesh.indices.push_back(b);
  }
  return mesh;
}

// ---------------------------------------------------------------------------
//  makeCylinderMesh：沿 +Y 的圆柱（支架、灯芯、底座）
// ---------------------------------------------------------------------------
//  底面 y=0、顶面 y=height；侧面法线径向，上下盖法线 ±Y。
//  侧面绕序 (b_i, t_i, t_{i+1})、(b_i, t_{i+1}, b_{i+1})，从外部看逆时针。
// ---------------------------------------------------------------------------
inline TriangleMesh makeCylinderMesh(float radius, float height,
                                     int segments = 64) {
  TriangleMesh mesh;
  segments = std::max(3, segments);

  // 侧面顶点（下环 + 上环）。
  for (int i = 0; i < segments; ++i) {
    const float a = kTwoPi * static_cast<float>(i) / segments;
    const float c = std::cos(a);
    const float s = std::sin(a);
    const glm::vec3 n = safeNormalize(glm::vec3(c, 0.0f, s));
    mesh.positions.emplace_back(radius * c, 0.0f, radius * s);
    mesh.normals.push_back(n);
    mesh.uvs.emplace_back(static_cast<float>(i) / segments, 0.0f);

    mesh.positions.emplace_back(radius * c, height, radius * s);
    mesh.normals.push_back(n);
    mesh.uvs.emplace_back(static_cast<float>(i) / segments, 1.0f);
  }

  for (int i = 0; i < segments; ++i) {
    const uint32_t b0 = static_cast<uint32_t>(i * 2);
    const uint32_t t0 = static_cast<uint32_t>(i * 2 + 1);
    const uint32_t b1 = static_cast<uint32_t>(((i + 1) % segments) * 2);
    const uint32_t t1 = static_cast<uint32_t>(((i + 1) % segments) * 2 + 1);

    mesh.indices.push_back(b0);
    mesh.indices.push_back(t0);
    mesh.indices.push_back(t1);

    mesh.indices.push_back(b0);
    mesh.indices.push_back(t1);
    mesh.indices.push_back(b1);
  }

  // 上下盖：单独的中心顶点。
  const uint32_t bottomCenter = static_cast<uint32_t>(mesh.positions.size());
  mesh.positions.emplace_back(0.0f, 0.0f, 0.0f);
  mesh.normals.emplace_back(0.0f, -1.0f, 0.0f);
  mesh.uvs.emplace_back(0.5f, 0.5f);

  const uint32_t topCenter = static_cast<uint32_t>(mesh.positions.size());
  mesh.positions.emplace_back(0.0f, height, 0.0f);
  mesh.normals.emplace_back(0.0f, 1.0f, 0.0f);
  mesh.uvs.emplace_back(0.5f, 0.5f);

  const uint32_t bottomRing = static_cast<uint32_t>(mesh.positions.size());
  for (int i = 0; i < segments; ++i) {
    const float a = kTwoPi * static_cast<float>(i) / segments;
    mesh.positions.emplace_back(radius * std::cos(a), 0.0f,
                                radius * std::sin(a));
    mesh.normals.emplace_back(0.0f, -1.0f, 0.0f);
    mesh.uvs.emplace_back(0.5f + 0.5f * std::cos(a),
                          0.5f + 0.5f * std::sin(a));
  }
  const uint32_t topRing = static_cast<uint32_t>(mesh.positions.size());
  for (int i = 0; i < segments; ++i) {
    const float a = kTwoPi * static_cast<float>(i) / segments;
    mesh.positions.emplace_back(radius * std::cos(a), height,
                                radius * std::sin(a));
    mesh.normals.emplace_back(0.0f, 1.0f, 0.0f);
    mesh.uvs.emplace_back(0.5f + 0.5f * std::cos(a),
                          0.5f + 0.5f * std::sin(a));
  }

  for (int i = 0; i < segments; ++i) {
    const uint32_t i0 = static_cast<uint32_t>(i);
    const uint32_t i1 = static_cast<uint32_t>((i + 1) % segments);

    // 从 +Y 看，沿参数角递增的圆周为顺时针，底盖沿此顺序得到 -Y。
    mesh.indices.push_back(bottomCenter);
    mesh.indices.push_back(bottomRing + i0);
    mesh.indices.push_back(bottomRing + i1);

    // 顶盖反向绕序，得到 +Y。
    mesh.indices.push_back(topCenter);
    mesh.indices.push_back(topRing + i1);
    mesh.indices.push_back(topRing + i0);
  }

  return mesh;
}

// ---------------------------------------------------------------------------
//  makeFitTransform：把网格缩放并平移到指定中心，最大边长 = targetSize
// ---------------------------------------------------------------------------
//  用途：FBX 的世界单位未知（可能以厘米建模），直接放进以米为单位的场景会
//  过大或过小。这里按网格 AABB 自动归一化：
//      scale = targetSize / max(extent.x, extent.y, extent.z)
//      model = translate(center) * scale * translate(-boundsCenter)
//  返回的矩阵可同时用于渲染和性能实验的“1/4/16 只手”摆放。
// ---------------------------------------------------------------------------
inline glm::mat4 makeFitTransform(const TriangleMesh &mesh,
                                  const glm::vec3 &center,
                                  float targetSize) {
  const AABB b = mesh.bounds();
  const glm::vec3 extent = b.extent();
  const float maxExtent =
      std::max(extent.x, std::max(extent.y, extent.z));
  const float scale = (maxExtent > 1e-9f) ? targetSize / maxExtent : 1.0f;

  glm::mat4 model(1.0f);
  model = glm::translate(model, center);
  model = glm::scale(model, glm::vec3(scale));
  model = glm::translate(model, -b.center());
  return model;
}

}  // namespace rt
