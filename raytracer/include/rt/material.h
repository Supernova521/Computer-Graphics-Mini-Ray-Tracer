// ============================================================================
//  rt/material.h  —— 材质描述与预设（步骤 2–9、13–16）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. Material 结构：类型 + 基色 + 自发光 + 粗糙度 + IOR + sigmaA + 贴图下标；
//  2. 预设：铜/黄铜/金、石材、镜面、玻璃（含颜色吸收）、灯芯；
//  3. 与 homework2/src/app/state.h 的 Gold/Copper 预设对应：
//        Gold   F0 ≈ (1.000, 0.766, 0.336)
//        Copper F0 ≈ (0.955, 0.638, 0.538)
//     这些值来自金属的实测 F0（线性空间），可直接用于 GGX 的 F0。
//
//  材质类型的行为（在 integrator/brdf 中实现）
//  ---------------------------------------------------------------------------
//  Lambert    —— 漫反射：albedo/π；可被点光/面光照亮，投射硬/软阴影；
//  Mirror     —— 理想镜面：只沿反射方向递归，可带轻微吸收色；
//  Dielectric —— 实心玻璃：Snell 折射 + 无偏振 Fresnel 混合反射/透射，
//                体内按 Beer–Lambert 吸收；
//  Metal      —— GGX 金属：F0=albedo，D·G·F/(4 N·V N·L) 直接光；
//  Emissive   —— 自发光：直接返回 emission，不再递归。
// ============================================================================

#pragma once

#include "rt/core.h"

#include <string>

namespace rt {

// ---------------------------------------------------------------------------
//  材质类型
// ---------------------------------------------------------------------------
enum class MaterialType : int {
  Lambert = 0,
  Mirror = 1,
  Dielectric = 2,
  Metal = 3,
  Emissive = 4,
};

// ---------------------------------------------------------------------------
//  Material
// ---------------------------------------------------------------------------
struct Material {
  std::string name = "material";
  MaterialType type = MaterialType::Lambert;

  // 漫反射基色 / 金属 F0 / 镜面反射的染色。线性 RGB。
  glm::vec3 albedo{0.8f, 0.8f, 0.8f};

  // 自发光辐亮度（线性 RGB）。Emissive 类型直接使用。
  glm::vec3 emission{0.0f};

  // GGX 粗糙度，范围 [0.02, 1]；步骤 9 铜环对照取 0.12/0.35/0.65。
  // 步骤 15 星图室的四类黄铜按部件分别取 0.12 / 0.30 / 0.55。
  // 理想镜面忽略该值。
  float roughness = 0.5f;

  // 金属度：1=纯金属（无漫反射），0=保留漫反射的“伪金属”。
  // 星图室四类黄铜、步骤 9/11 的金属测试物均为 1；
  // 只有步骤 15 的 --brass-legacy 旧参数对照使用 0。
  float metallic = 0.0f;

  // 镜面强度缩放（默认 1）。旧黄铜对照使用 0.12；
  // 校准后的纯金属和步骤 9/11 的 GGX 验证均使用 1。
  float specularScale = 1.0f;

  // 介质折射率（玻璃 1.5、空气 1.0、水 1.33）。
  float ior = 1.5f;

  // 玻璃内部吸收系数 sigmaA（Beer–Lambert），单位：1 / 场景长度。
  // 逐通道计算 T = exp(-sigmaA · d)，d 是光线在介质内实际走过的距离。
  // 0 表示无吸收；分量越大，该颜色被吸收得越强。
  glm::vec3 sigmaA{0.0f};

  // 纹理下标：-1 表示不使用纹理；否则索引 Scene::textures。
  int albedoTexture = -1;

  // 材质是否参与镜面/玻璃递归（供统计与调试）。
  bool isReflective() const {
    return type == MaterialType::Mirror || type == MaterialType::Dielectric;
  }
};

// ---------------------------------------------------------------------------
//  材质预设
// ---------------------------------------------------------------------------

// 漫反射材质。
inline Material makeLambert(const glm::vec3 &albedo,
                            const std::string &name = "lambert") {
  Material m;
  m.type = MaterialType::Lambert;
  m.albedo = albedo;
  m.name = name;
  return m;
}

// 理想镜面。tint 用于轻微染色（1,1,1 为纯银镜）。
inline Material makeMirror(const glm::vec3 &tint = glm::vec3(1.0f),
                           const std::string &name = "mirror") {
  Material m;
  m.type = MaterialType::Mirror;
  m.albedo = tint;
  m.roughness = 0.0f;
  m.name = name;
  return m;
}

// 实心玻璃。ior 为相对空气的折射率，sigmaA 为逐通道吸收系数。
// sigmaA 会被夹到非负值，避免负吸收（会放大能量）造成数值不稳定。
inline Material makeDielectric(float ior = 1.5f,
                               const std::string &name = "glass",
                               const glm::vec3 &sigmaA = glm::vec3(0.0f)) {
  Material m;
  m.type = MaterialType::Dielectric;
  m.albedo = glm::vec3(1.0f);
  m.ior = ior;
  m.sigmaA = glm::max(sigmaA, glm::vec3(0.0f));
  m.roughness = 0.0f;
  m.name = name;
  return m;
}

// ---------------------------------------------------------------------------
//  玻璃颜色预设与 Beer–Lambert 吸收（步骤 14）
// ---------------------------------------------------------------------------
enum class GlassTint : int {
  Clear = 0,      // 无色
  LightBlue = 1,  // 淡蓝：吸收红光最多、蓝光最少
  Amber = 2,      // 琥珀：吸收蓝光最多、红光最少
};

inline const char *glassTintName(GlassTint tint) {
  switch (tint) {
    case GlassTint::LightBlue:
      return "blue";
    case GlassTint::Amber:
      return "amber";
    case GlassTint::Clear:
    default:
      return "clear";
  }
}

// 场景长度约等于米，球直径约 1.5–2 米时这些系数能产生可见但不过分的染色。
inline glm::vec3 glassTintSigmaA(GlassTint tint) {
  switch (tint) {
    case GlassTint::LightBlue:
      return glm::vec3(0.38f, 0.11f, 0.045f);
    case GlassTint::Amber:
      return glm::vec3(0.045f, 0.12f, 0.40f);
    case GlassTint::Clear:
    default:
      return glm::vec3(0.0f);
  }
}

// 把吸收系数夹到非负，并计算 Beer–Lambert 透过率：
//      T = exp(-sigmaA · d)
// distance 小于 0 时按 0 处理（刚进入介质时 d=0，T=1）。
inline glm::vec3 beerLambertTransmittance(const glm::vec3 &sigmaA,
                                          float distance) {
  const glm::vec3 s = glm::max(sigmaA, glm::vec3(0.0f));
  const float d = std::max(0.0f, distance);
  return glm::vec3(std::exp(-s.x * d), std::exp(-s.y * d),
                   std::exp(-s.z * d));
}

// GGX 金属。albedo 同时作为 F0。
inline Material makeMetal(const glm::vec3 &f0, float roughness,
                          const std::string &name = "metal") {
  Material m;
  m.type = MaterialType::Metal;
  m.albedo = f0;
  m.roughness = roughness;
  m.metallic = 1.0f;
  m.name = name;
  return m;
}

// 自发光材质。
inline Material makeEmissive(const glm::vec3 &emission,
                             const std::string &name = "emissive") {
  Material m;
  m.type = MaterialType::Emissive;
  m.emission = emission;
  m.albedo = glm::vec3(0.0f);
  m.name = name;
  return m;
}

// ---- 常用金属 F0（线性空间，参考 homework2 的预设）----
inline const glm::vec3 kGoldF0(1.000f, 0.766f, 0.336f);
inline const glm::vec3 kCopperF0(0.955f, 0.638f, 0.538f);
// 黄铜比纯铜略亮、略偏黄，用于星仪铜环。
inline const glm::vec3 kBrassF0(0.910f, 0.720f, 0.390f);
inline const glm::vec3 kIronF0(0.560f, 0.570f, 0.580f);

}  // namespace rt
