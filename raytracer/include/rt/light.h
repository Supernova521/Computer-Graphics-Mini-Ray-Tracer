// ============================================================================
//  rt/light.h  —— 点光源与矩形面光源（步骤 4、9、11）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. PointLight：位置 + 辐射强度；距离平方衰减，供步骤 4/5/9 的直接光；
//  2. RectLight：一个角点 + 两条边定义的单面均匀发光矩形，供步骤 11 的软阴影；
//  3. 提供矩形灯的面积、法线、均匀采样点，以及“保持总功率不变时缩放辐亮度”
//     的工具函数。
//
//  单位约定
//  ---------------------------------------------------------------------------
//  * 点光源强度 I（candela 的简化）：某点的入射辐亮度 L_i = I / r²。
//  * 矩形灯辐亮度 Le（nit 的简化，RGB）：单面均匀发光。
//    一个灯面样本对表面点的贡献为
//        f_r · Le · V · max(0,n_x·ω) · max(0,n_L·(-ω)) / (r² · pA)
//    其中 pA = 1/A 是面积概率密度，所以等价于乘上面积 A。
//  * 总功率一致：保持 Le · A 不变。灯面变大时 Le 按面积反比缩小。
// ============================================================================

#pragma once

#include "rt/core.h"

namespace rt {

// ---------------------------------------------------------------------------
//  1. 点光源
// ---------------------------------------------------------------------------
struct PointLight {
  glm::vec3 position{0.0f};
  glm::vec3 intensity{1.0f};  // 线性 RGB，已含灯的功率/颜色
  bool enabled = true;

  // 某点到光源的入射辐亮度（不含可见性、不含 BRDF、不含余弦）。
  // r² 做下限保护，避免灯正好位于表面时数值爆炸。
  glm::vec3 radianceAt(const glm::vec3 &p) const {
    const glm::vec3 d = position - p;
    const float r2 = std::max(glm::dot(d, d), 1e-6f);
    return intensity / r2;
  }
};

// ---------------------------------------------------------------------------
//  2. 矩形面光源
// ---------------------------------------------------------------------------
//  用角点 C 和两条边 U、V 张成平行四边形：
//      P(u,v) = C + u·U + v·V,  u,v ∈ [0,1]
//  法线 n = normalize(U × V)，发光方向为 +n 一侧（单面）。
//  矩形面积 A = |U × V|。
// ---------------------------------------------------------------------------
struct RectLight {
  glm::vec3 corner{0.0f};
  glm::vec3 edgeU{1.0f, 0.0f, 0.0f};
  glm::vec3 edgeV{0.0f, 0.0f, 1.0f};
  glm::vec3 emission{0.0f};  // 辐亮度 Le（线性 RGB）
  bool enabled = false;

  // 未归一化的法线（长度 = 面积）。
  glm::vec3 crossUV() const { return glm::cross(edgeU, edgeV); }

  // 面积。退化灯返回 0。
  float area() const { return glm::length(crossUV()); }

  // 单位法线；退化时返回 +Y，避免零向量。
  glm::vec3 normal() const {
    const glm::vec3 c = crossUV();
    const float len = glm::length(c);
    if (len <= 1e-12f) {
      return glm::vec3(0.0f, 1.0f, 0.0f);
    }
    return c / len;
  }

  // 均匀采样灯面：u,v ∈ [0,1)，返回世界坐标点。面积概率密度 pA = 1/A。
  glm::vec3 samplePoint(float u, float v) const {
    return corner + edgeU * u + edgeV * v;
  }

  // 灯面中心（用于调试显示/瞄准）。
  glm::vec3 center() const { return corner + 0.5f * (edgeU + edgeV); }

  // -------------------------------------------------------------------------
  //  保持总功率一致地设置灯面尺寸
  // -------------------------------------------------------------------------
  //  总功率 ∝ Le · A。若希望改变 U/V 长度而维持 sameTotalPower，则
  //      Le_new = Le_old · (A_old / A_new)
  //  这里直接按给定的目标总功率和颜色比例重算 Le：
  //      Le = colorRatio · totalPower / A
  //  面灯保持 Le·A 表示的正向强度，点灯对照使用同一强度标尺。
  // -------------------------------------------------------------------------
  void setTotalPower(float totalPower, const glm::vec3 &colorRatio) {
    const float a = std::max(area(), 1e-8f);
    emission = colorRatio * (totalPower / a);
  }

  // 线性 RGB 的 Le·A，用于验证面积改变时正向强度恒定。
  glm::vec3 totalPower() const { return emission * area(); }
};

}  // namespace rt
