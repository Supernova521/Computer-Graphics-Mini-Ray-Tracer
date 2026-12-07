// ============================================================================
//  rt/texture.h  —— 程序化棋格与图像纹理（步骤 3 的棋格、步骤 12 的星图背板）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. 统一的 Texture 结构：纯色 / 棋格 / 图像三种来源；
//  2. sample(uv) 返回线性 RGB 颜色；
//  3. 图像纹理用双线性插值，UV 原点在左下角（row 0 对应 v=0），
//     与 OpenGL 的常见习惯一致；星图生成器按此约定写入像素。
//
//  为什么不用虚函数
//  ---------------------------------------------------------------------------
//  光追的着色循环非常热；用 enum + switch 可以让编译器内联，避免每个着色点
//  一次虚调用。纹理种类不多，switch 的分支预测也很稳定。
// ============================================================================

#pragma once

#include "rt/core.h"

#include <cmath>
#include <vector>

namespace rt {

// ---------------------------------------------------------------------------
//  纹理种类
// ---------------------------------------------------------------------------
enum class TextureKind : int {
  Solid = 0,    // 单色
  Checker = 1,  // 二维棋格（解析式）
  Image = 2,    // 内存图像（双线性）
};

// ---------------------------------------------------------------------------
//  Texture
// ---------------------------------------------------------------------------
struct Texture {
  TextureKind kind = TextureKind::Solid;

  // ---- Solid / Checker 使用 ----
  glm::vec3 colorA{1.0f};  // 主色 / 棋格 A
  glm::vec3 colorB{0.0f};  // 棋格 B
  // 每单位 UV 的格子数（x/y 分开，便于让世界空间格子保持正方形）。
  glm::vec2 checkerScale{8.0f, 8.0f};

  // ---- Image 使用 ----
  int width = 0;
  int height = 0;
  std::vector<glm::vec3> texels;  // 行 0 = v=0（图像底部）
  bool repeatU = false;           // U 方向是否循环（星图不循环）
  bool repeatV = false;           // V 方向是否循环

  // 取二维坐标在 [0,1] 之外的包裹值。
  static float wrap(float x, bool repeat) {
    if (!repeat) {
      return glm::clamp(x, 0.0f, 1.0f);
    }
    float f = x - std::floor(x);  // [0,1)
    return f;
  }

  // 双线性采样图像纹理。
  //  * u/v 先按 repeatU/repeatV 处理；
  //  * 再把 [0,1] 映射到像素中心坐标 [0, w-1] / [0, h-1]；
  //  * 四个邻点按小数部分加权。
  glm::vec3 sampleImage(glm::vec2 uv) const {
    if (width <= 0 || height <= 0 || texels.empty()) {
      return colorA;
    }
    const float u = wrap(uv.x, repeatU);
    const float v = wrap(uv.y, repeatV);

    const float fx = u * static_cast<float>(width - 1);
    const float fy = v * static_cast<float>(height - 1);
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const int x1 = std::min(width - 1, x0 + 1);
    const int y1 = std::min(height - 1, y0 + 1);
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);

    const auto fetch = [&](int x, int y) -> glm::vec3 {
      const int cx = glm::clamp(x, 0, width - 1);
      const int cy = glm::clamp(y, 0, height - 1);
      return texels[static_cast<size_t>(cy) * width + cx];
    };

    const glm::vec3 c00 = fetch(x0, y0);
    const glm::vec3 c10 = fetch(x1, y0);
    const glm::vec3 c01 = fetch(x0, y1);
    const glm::vec3 c11 = fetch(x1, y1);

    const glm::vec3 bottom = c00 * (1.0f - tx) + c10 * tx;
    const glm::vec3 top = c01 * (1.0f - tx) + c11 * tx;
    return bottom * (1.0f - ty) + top * ty;
  }

  // 统一采样入口。
  glm::vec3 sample(glm::vec2 uv) const {
    switch (kind) {
      case TextureKind::Solid:
        return colorA;

      case TextureKind::Checker: {
        // 棋格：按 scale 把 UV 放大后取整，奇偶决定颜色。
        // floor 对负数也正确（-0.2 → -1），保证 UV 为负时图案仍连续。
        const int ix =
            static_cast<int>(std::floor(uv.x * checkerScale.x));
        const int iy =
            static_cast<int>(std::floor(uv.y * checkerScale.y));
        const int parity = ((ix % 2) + (iy % 2) + 2) % 2;
        return (parity == 0) ? colorA : colorB;
      }

      case TextureKind::Image:
      default:
        return sampleImage(uv);
    }
  }
};

// ---------------------------------------------------------------------------
//  工厂函数
// ---------------------------------------------------------------------------

// 纯色纹理。
inline Texture makeSolidTexture(const glm::vec3 &color) {
  Texture t;
  t.kind = TextureKind::Solid;
  t.colorA = color;
  return t;
}

// 棋格纹理：colorA/colorB 交替，每单位 UV 有 scale 个格子。
inline Texture makeCheckerTexture(const glm::vec3 &colorA,
                                  const glm::vec3 &colorB,
                                  const glm::vec2 &scale) {
  Texture t;
  t.kind = TextureKind::Checker;
  t.colorA = colorA;
  t.colorB = colorB;
  t.checkerScale = scale;
  return t;
}

// 单值 scale 的便捷重载（x、y 使用同一个格数）。
inline Texture makeCheckerTexture(const glm::vec3 &colorA,
                                  const glm::vec3 &colorB, float scale) {
  return makeCheckerTexture(colorA, colorB, glm::vec2(scale, scale));
}

// 图像纹理：texels 按行存储，row 0 = v=0。
inline Texture makeImageTexture(int width, int height,
                                std::vector<glm::vec3> texels, bool repeatU,
                                bool repeatV) {
  Texture t;
  t.kind = TextureKind::Image;
  t.width = width;
  t.height = height;
  t.texels = std::move(texels);
  t.repeatU = repeatU;
  t.repeatV = repeatV;
  return t;
}

}  // namespace rt
