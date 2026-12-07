// ============================================================================
//  rt/sampling.h  —— 可复现的随机数、低差异序列与半球采样（步骤 10 基础）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. PCG32：一个体积小、质量好、可固定种子的伪随机数发生器；
//  2. 把“像素编号 + 样本序号 + 采样维度”混进种子，保证：
//        - 同一 (seed, pixel, sample, dimension) 永远得到同一序列；
//        - 与线程数、像素遍历顺序无关（多线程也能复现）；
//        - 不同维度使用相互独立的流，避免像素抖动与灯面采样相关；
//  3. 提供 Hammersley 低差异二维序列（方案第 10 步要求作为固定预算对照）；
//  4. 提供余弦加权半球采样，供后续间接光/环境重要性采样使用。
//
//  与 homework2 的衔接
//  ---------------------------------------------------------------------------
//  homework2/src/shaders/sources.h 1056–1085 的 RadicalInverse_VdC 与
//  Hammersley 是 GLSL 版本；这里用 C++ 逐行对应实现，便于做固定样本对照。
// ============================================================================

#pragma once

#include "rt/core.h"

#include <cstdint>

namespace rt {

// ---------------------------------------------------------------------------
//  1. 哈希与 PCG32
// ---------------------------------------------------------------------------

// SplitMix64 的 64 位混合函数：把相邻的整数打散成看起来无关的种子。
// 用途：把 pixel/sample/dimension 这类规律性很强的整数变成好的 PCG 种子。
inline uint64_t splitMix64(uint64_t x) {
  x += 0x9E3779B97F4A7C15ULL;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
  return x ^ (x >> 31);
}

// 把两个 64 位整数组合成一个种子（类似 boost::hash_combine 的思路）。
inline uint64_t hashCombine(uint64_t a, uint64_t b) {
  return splitMix64(a ^ (splitMix64(b) + 0x9E3779B97F4A7C15ULL));
}

// PCG32（Permuted Congruential Generator，32 位输出）。
// 参考实现：https://www.pcg-random.org/
// 特点：状态 64 位、输出 32 位、周期 2^64；同一 seed/seq 完全可复现。
class Rng {
 public:
  Rng() : state_(0x853c49e6748fea9bULL), inc_(0xda3e39cb94b95bdbULL) {}

  // 构造：seed 决定序列内容，seq 决定序列在周期中的位置。
  // 这里对 seed/seq 先做 splitmix，避免用户传入 1,2,3 时相邻流过于相似。
  explicit Rng(uint64_t seed, uint64_t seq = 1) {
    const uint64_t s = splitMix64(seed);
    const uint64_t q = splitMix64(seq ^ 0x9E3779B97F4A7C15ULL);
    state_ = 0;
    inc_ = (q << 1u) | 1u;  // 必须是奇数
    nextUint();             // 丢弃第一个输出，完成初始化
    state_ += s;
    nextUint();
  }

  // 由 (全局种子, 像素编号, 样本序号, 维度) 构造独立随机流。
  // 这是“可复现采样”的关键：任何线程、任何遍历顺序都能重建同一序列。
  static Rng forPixelSample(uint64_t seed, uint64_t pixelIndex,
                            uint64_t sampleIndex, uint64_t dimension) {
    uint64_t s = hashCombine(seed, pixelIndex);
    s = hashCombine(s, sampleIndex);
    s = hashCombine(s, dimension);
    // seq 也参与混合，使不同维度的流位置不同。
    return Rng(s, dimension + 1);
  }

  // 生成下一个 32 位无符号整数。
  uint32_t nextUint() {
    const uint64_t oldState = state_;
    state_ = oldState * 6364136223846793005ULL + inc_;
    const uint32_t xorshifted =
        static_cast<uint32_t>(((oldState >> 18u) ^ oldState) >> 27u);
    const uint32_t rot = static_cast<uint32_t>(oldState >> 59u);
    return (xorshifted >> rot) | (xorshifted << ((~rot + 1u) & 31u));
  }

  // 生成 [0,1) 的浮点数：取 24 位尾数，保证包含 0、不包含 1。
  float nextFloat() {
    return static_cast<float>(nextUint() >> 8) * (1.0f / 16777216.0f);
  }

  // 一次取两个 [0,1) 数，作为二维样本 (u1,u2)。
  glm::vec2 next2D() { return glm::vec2(nextFloat(), nextFloat()); }

 private:
  uint64_t state_;
  uint64_t inc_;
};

// ---------------------------------------------------------------------------
//  2. 低差异序列：Hammersley
// ---------------------------------------------------------------------------
//  Hammersley 点集：第 i 个点 = (i/N, radicalInverse_2(i))。
//  在固定样本数时比纯随机更均匀，适合作为“固定预算对照”.
// ---------------------------------------------------------------------------

// 以 2 为基的 radical inverse（Van der Corput 序列）。
// 例如 i=1 (0b1) → 0.1b = 0.5；i=3 (0b11) → 0.11b = 0.75。
inline float radicalInverseVdC(uint32_t bits) {
  bits = (bits << 16u) | (bits >> 16u);
  bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
  bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
  bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
  bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
  return static_cast<float>(bits) * 2.3283064365386963e-10f;  // /2^32
}

// 第 i 个（共 count 个）Hammersley 二维点。
inline glm::vec2 hammersley2D(uint32_t i, uint32_t count) {
  return glm::vec2(static_cast<float>(i) / static_cast<float>(count),
                   radicalInverseVdC(i));
}

// ---------------------------------------------------------------------------
//  3. 半球采样
// ---------------------------------------------------------------------------
//  余弦加权采样：pdf(ω) = cosθ / π。
//  样本构造（局部坐标 z 向上）：
//      u1,u2 ∈ [0,1)
//      r = sqrt(u1), phi = 2π u2
//      x = r cosφ, y = r sinφ, z = sqrt(1-u1)
//  该分布在半球上积分等于 1，且能直接用于漫反射路径追踪的权重
//  （f·cos/pdf = albedo）。
// ---------------------------------------------------------------------------
inline glm::vec3 cosineSampleHemisphere(float u1, float u2) {
  const float r = std::sqrt(u1);
  const float phi = kTwoPi * u2;
  return glm::vec3(r * std::cos(phi), r * std::sin(phi),
                   std::sqrt(std::max(0.0f, 1.0f - u1)));
}

// 把局部坐标 (x,y,z) 从其 z 轴转换到以 n 为 z 轴的世界坐标。
// 这里用 Duff 等人给出的无分支正交基构造，避免叉积退化：
//   sign = copysign(1, n.z)
//   a = -1/(sign + n.z)
//   b = n.x*n.y*a
//   t1 = (1 + sign*n.x*n.x*a, sign*b, -sign*n.x)
//   t2 = (b, sign + n.y*n.y*a, -n.y)
inline void buildOrthonormalBasis(const glm::vec3 &n, glm::vec3 &t1,
                                  glm::vec3 &t2) {
  const float sign = (n.z >= 0.0f) ? 1.0f : -1.0f;
  const float a = -1.0f / (sign + n.z);
  const float b = n.x * n.y * a;
  t1 = glm::vec3(1.0f + sign * n.x * n.x * a, sign * b, -sign * n.x);
  t2 = glm::vec3(b, sign + n.y * n.y * a, -n.y);
}

// 把局部样本方向变换到法线 n 周围的世界空间。
inline glm::vec3 localToWorld(const glm::vec3 &local, const glm::vec3 &n) {
  glm::vec3 t1, t2;
  buildOrthonormalBasis(n, t1, t2);
  return local.x * t1 + local.y * t2 + local.z * n;
}

// 便捷函数：在法线 n 周围做一次余弦加权采样。
inline glm::vec3 sampleCosineHemisphere(const glm::vec3 &n, float u1,
                                        float u2) {
  return localToWorld(cosineSampleHemisphere(u1, u2), n);
}

}  // namespace rt
