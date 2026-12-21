// ============================================================================
//  rt/brdf.h  —— Lambert 与 Cook-Torrance / GGX BRDF（步骤 4、6、9）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. 把 homework2 着色器里的 DistributionGGX / GeometrySmith / FresnelSchlick
//     逐项移植成 C++，供 CPU 直接光照使用；
//  2. 提供介质 Fresnel（由 IOR 推 F0）与 Snell 折射方向求解；
//  3. evalDirectBRDF 返回“单位入射辐亮度下”的 BRDF 值 f_r（不含余弦、不含
//     可见性、不含光源强度），由 integrator 乘上 L_i·cosθ·V。
//
//  公式与约定
//  ---------------------------------------------------------------------------
//  * 所有方向均为单位向量；
//  * N 朝向观察者一侧（integrator 用 faceForward 处理双面）；
//  * V 指向观察者（= -ray.dir），L 指向光源；
//  * NdotV/NdotL 为负时直接返回 0（背面不接收直接光）。
//
//  GGX（Trowbridge-Reitz）法线分布：
//      a  = roughness²
//      D  = a² / (π ((N·H)²(a²-1)+1)²)
//  Smith-Schlick 几何项（直接光常用 k=(r+1)²/8）：
//      Gv = NdotV / (NdotV(1-k)+k)
//      Gl = NdotL / (NdotL(1-k)+k)
//      G  = Gv·Gl
//  Fresnel-Schlick：
//      F  = F0 + (1-F0)(1-V·H)^5
//  Cook-Torrance 镜面项：
//      f_spec = D·G·F / (4·NdotV·NdotL)
//  漫反射：
//      f_diff = kD · albedo / π
//  金属度工作流：
//      F0 = mix(0.04, albedo, metallic)；本工程的 Metal 直接取 F0=albedo，
//      且 kD=0（金属没有漫反射）。
// ============================================================================

#pragma once

#include "rt/core.h"
#include "rt/material.h"

namespace rt {

// ---------------------------------------------------------------------------
//  1. GGX 法线分布函数
// ---------------------------------------------------------------------------
//  参数 NdotH = max(0, N·H)，roughness 为感知粗糙度（0..1）。
//  注意：roughness 先平方得到 a，再平方得到 a²；这与旧着色器一致。
//  denom 用 max(..., 1e-6) 防止除零；高光核心会变得非常尖。
// ---------------------------------------------------------------------------
inline float distributionGGX(float NdotH, float roughness) {
  roughness = glm::clamp(roughness, 0.03f, 1.0f);
  const float a = roughness * roughness;
  const float a2 = a * a;
  const float nh = glm::clamp(NdotH, 0.0f, 1.0f);
  const float nh2 = nh * nh;
  // 两项均非负。H 与 N 重合时分母内为 a2，保留光滑金属的窄峰。
  const float denom = (1.0f - nh2) + nh2 * a2;
  return a2 / (kPi * denom * denom);
}

// ---------------------------------------------------------------------------
//  2. Smith-Schlick 几何项（单方向）
// ---------------------------------------------------------------------------
//  k = (roughness+1)²/8 是直接光照的常用形式（IBL 会用 k=a/2）。
// ---------------------------------------------------------------------------
inline float geometrySchlickGGX(float NdotV, float roughness) {
  const float r = roughness + 1.0f;
  const float k = (r * r) * 0.125f;
  const float nv = std::max(NdotV, 0.0f);
  // 掠射时分母趋近 k；k 最小约 0.125，仍显式设下限防止调用者传入异常值。
  return nv / std::max(nv * (1.0f - k) + k, 1e-6f);
}

// 完整的 Smith 遮蔽项：视线方向与光源方向各算一次，再相乘。
inline float geometrySmith(float NdotV, float NdotL, float roughness) {
  return geometrySchlickGGX(NdotV, roughness) *
         geometrySchlickGGX(NdotL, roughness);
}

// ---------------------------------------------------------------------------
//  3. Fresnel-Schlick
// ---------------------------------------------------------------------------
//  cosTheta 是 V·H（或介质界面的 cosθ）。
//  F0 为垂直入射反射率：金属取基色，电介质约 0.04。
// ---------------------------------------------------------------------------
inline glm::vec3 fresnelSchlick(float cosTheta, const glm::vec3 &F0) {
  const float c = glm::clamp(1.0f - cosTheta, 0.0f, 1.0f);
  const float c5 = c * c * c * c * c;
  return F0 + (glm::vec3(1.0f) - F0) * c5;
}

// 粗糙度修正版（IBL 预滤波环境图常用）：把“最大反射率”从 1 降到 1-roughness。
inline glm::vec3 fresnelSchlickRoughness(float cosTheta,
                                         const glm::vec3 &F0,
                                         float roughness) {
  const glm::vec3 maxRefl =
      glm::max(glm::vec3(1.0f - roughness), F0);
  const float c = glm::clamp(1.0f - cosTheta, 0.0f, 1.0f);
  const float c5 = c * c * c * c * c;
  return F0 + (maxRefl - F0) * c5;
}

// ---------------------------------------------------------------------------
//  4. 介质 Fresnel 与 Snell 折射
// ---------------------------------------------------------------------------

// 由相对折射率 η = n_incident / n_transmitted 求垂直入射反射率
//   F0 = ((η-1)/(η+1))²
//  空气→玻璃 η=1/1.5 或 1.5→1 时，F0 相同（0.04）。
inline float fresnelF0FromIor(float etaRelative) {
  const float f = (etaRelative - 1.0f) / (etaRelative + 1.0f);
  return f * f;
}

// 无偏振电介质 Fresnel 反射率（步骤 13/14）。
// 输入 cosI = 入射角余弦，etaRelative = n_incident / n_transmitted。
// 返回 [0,1]；超过临界角（全反射）时返回 1。
// 与 Schlick 近似不同，这里在掠射角也保持能量守恒，阴影透射与相机路径共用。
inline float fresnelDielectric(float cosI, float etaRelative) {
  const float ci = glm::clamp(cosI, 0.0f, 1.0f);
  const float eta = std::max(etaRelative, 1e-6f);
  const float sin2T = eta * eta * std::max(0.0f, 1.0f - ci * ci);
  if (sin2T >= 1.0f) {
    return 1.0f;
  }
  const float ct = std::sqrt(std::max(0.0f, 1.0f - sin2T));
  const float rs = (eta * ci - ct) / std::max(eta * ci + ct, 1e-6f);
  const float rp = (ci - eta * ct) / std::max(ci + eta * ct, 1e-6f);
  return glm::clamp(0.5f * (rs * rs + rp * rp), 0.0f, 1.0f);
}

// 由入射方向 I、界面法线 N（朝向入射侧，即 dot(I,N)<0）、相对折射率 η
// 求折射方向 T。若发生全反射返回 false。
//
//  推导：
//      cosI = -I·N
//      sin²θt = η² (1 - cos²θi)
//      若 sin²θt > 1 → 全反射
//      cosT = sqrt(1 - sin²θt)
//      T = η I + (η cosI - cosT) N
//
//  注意：η 是 n_i / n_t，不是 n_t / n_i。空气进入玻璃时 η=1/1.5≈0.667。
// ---------------------------------------------------------------------------
inline bool refractDirection(const glm::vec3 &I, const glm::vec3 &N, float eta,
                             glm::vec3 &T) {
  const float cosI = glm::clamp(-glm::dot(N, I), 0.0f, 1.0f);
  const float sin2I = std::max(0.0f, 1.0f - cosI * cosI);
  const float sin2T = eta * eta * sin2I;
  if (sin2T > 1.0f) {
    return false;  // 超过临界角，全反射
  }
  const float cosT = std::sqrt(std::max(0.0f, 1.0f - sin2T));
  T = eta * I + (eta * cosI - cosT) * N;
  return true;
}

// ---------------------------------------------------------------------------
//  5. 直接光照 BRDF
// ---------------------------------------------------------------------------
//  返回 f_r（单位：1/sr），不含 cosθ、不含入射辐亮度、不含可见性。
//
//  参数：
//    material —— 材质
//    albedo   —— 已解析贴图后的基色（金属时作为 F0）
//    N        —— 朝向观察者的单位法线
//    V        —— 指向观察者的单位方向
//    L        —— 指向光源的单位方向
//
//  仅 Lambert 与 Metal 参与直接光：
//    * Mirror/Dielectric 的直接高光难以用解析点光表达，交给递归反射/折射；
//    * Emissive 不接收光照。
// ---------------------------------------------------------------------------
inline glm::vec3 evalDirectBRDF(const Material &material, const glm::vec3 &albedo,
                                const glm::vec3 &N, const glm::vec3 &V,
                                const glm::vec3 &L) {
  const float NdotL = glm::dot(N, L);
  const float NdotV = glm::dot(N, V);
  if (NdotL <= 0.0f || NdotV <= 0.0f) {
    return glm::vec3(0.0f);
  }

  if (material.type == MaterialType::Lambert) {
    // 漫反射：albedo / π。kD 默认为 1（非金属）。
    return albedo * kInvPi;
  }

  if (material.type == MaterialType::Metal) {
    // 金属：H = normalize(V+L)，F0 = albedo，kD=0。
    const glm::vec3 H = safeNormalize(V + L);
    const float NdotH = std::max(0.0f, glm::dot(N, H));
    const float VdotH = std::max(0.0f, glm::dot(V, H));

    // 粗糙度下界：避免 D 在 roughness→0 时退化为 delta 函数导致数值爆炸。
    const float roughness = glm::clamp(material.roughness, 0.03f, 1.0f);

    const float D = distributionGGX(NdotH, roughness);
    const float G = geometrySmith(NdotV, NdotL, roughness);
    const glm::vec3 F = fresnelSchlick(VdotH, albedo);

    const float denom = std::max(4.0f * NdotV * NdotL, 1e-6f);
    const glm::vec3 specular =
        (D * G) * F / denom * std::max(0.0f, material.specularScale);

    // 简化的金属度工作流：漫反射按 albedo·(1−metallic)/π 衰减。
    // 注意不要乘 (1−F)：金属 F0=albedo 时 (1−F) 偏青，会把金色漫反射
    // 拉成蓝绿色；纯金属 metallic=1 时漫反射仍为 0，不影响第 9 步验证。
    const float metallic = glm::clamp(material.metallic, 0.0f, 1.0f);
    const glm::vec3 diffuse = albedo * (kInvPi * (1.0f - metallic));
    return diffuse + specular;
  }

  // Mirror / Dielectric / Emissive 的直接光贡献为 0。
  return glm::vec3(0.0f);
}

}  // namespace rt
