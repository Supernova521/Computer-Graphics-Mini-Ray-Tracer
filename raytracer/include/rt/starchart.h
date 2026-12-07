// ============================================================================
//  rt/starchart.h  —— 程序化星图背板纹理（步骤 12）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  生成一张深蓝底、青色折线、金色星标与向北箭头的经纬图，供星图背板
//  （z=-2.60 的四边形）作为 Lambert 反照率贴图使用。
//
//  为什么程序化生成
//  ---------------------------------------------------------------------------
//  * 不需要外部图片资源，纹理内容与 UV/分辨率完全可控；
//  * 可以按 1024×696 生成并双线性采样，细线在远处也不会糊成一团；
//  * 方便步骤 12 的“六组对照”重复生成同一张图，结果可复现。
//
//  坐标约定
//  ---------------------------------------------------------------------------
//  * 画布 row 0 = 图像底部 = 背板 v=0；row h-1 = 顶部 = v=1；
//  * 所有绘制在“底部为 y=0”的坐标系里完成，最后按行写入 texels；
//  * 颜色为线性 RGB。
//
//  绘制方法
//  ---------------------------------------------------------------------------
//  用一个极简 Canvas：逐像素计算到线段/圆/三角形的距离，按覆盖率混合颜色，
//  即得到 1–2 像素宽的抗锯齿线条。分辨率 1024×696 时生成耗时约几十毫秒。
// ============================================================================

#pragma once

#include "rt/core.h"
#include "rt/sampling.h"
#include "rt/texture.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace rt {

// ---------------------------------------------------------------------------
//  极简画布
// ---------------------------------------------------------------------------
struct StarChartCanvas {
  int width = 0;
  int height = 0;
  std::vector<glm::vec3> pixels;  // row 0 = 底部

  StarChartCanvas(int w, int h) : width(w), height(h) {
    pixels.assign(static_cast<size_t>(w) * h, glm::vec3(0.0f));
  }

  // 按覆盖率 alpha 混合一个像素。
  void blend(int x, int y, const glm::vec3 &color, float alpha) {
    if (x < 0 || y < 0 || x >= width || y >= height || alpha <= 0.0f) {
      return;
    }
    alpha = std::min(1.0f, alpha);
    glm::vec3 &dst = pixels[static_cast<size_t>(y) * width + x];
    dst = dst * (1.0f - alpha) + color * alpha;
  }

  // 线段：到线段的距离 < 半宽 + 0.5 时按覆盖率混合。
  void drawLine(float x0, float y0, float x1, float y1, const glm::vec3 &color,
                float thickness = 2.0f) {
    const float half = thickness * 0.5f;
    const int minX = std::max(0, static_cast<int>(std::floor(std::min(x0, x1) - half - 1.0f)));
    const int maxX = std::min(width - 1, static_cast<int>(std::ceil(std::max(x0, x1) + half + 1.0f)));
    const int minY = std::max(0, static_cast<int>(std::floor(std::min(y0, y1) - half - 1.0f)));
    const int maxY = std::min(height - 1, static_cast<int>(std::ceil(std::max(y0, y1) + half + 1.0f)));

    const glm::vec2 a(x0, y0);
    const glm::vec2 b(x1, y1);
    const glm::vec2 ab = b - a;
    const float len2 = std::max(glm::dot(ab, ab), 1e-9f);

    for (int y = minY; y <= maxY; ++y) {
      for (int x = minX; x <= maxX; ++x) {
        const glm::vec2 p(static_cast<float>(x) + 0.5f,
                          static_cast<float>(y) + 0.5f);
        const float t = glm::clamp(glm::dot(p - a, ab) / len2, 0.0f, 1.0f);
        const glm::vec2 closest = a + ab * t;
        const float dist = glm::length(p - closest);
        const float coverage = glm::clamp(half + 0.5f - dist, 0.0f, 1.0f);
        blend(x, y, color, coverage);
      }
    }
  }

  // 圆环（只画轮廓）。
  void drawCircle(float cx, float cy, float radius, const glm::vec3 &color,
                  float thickness = 2.0f) {
    const float half = thickness * 0.5f;
    const int minX = std::max(0, static_cast<int>(std::floor(cx - radius - half - 1.0f)));
    const int maxX = std::min(width - 1, static_cast<int>(std::ceil(cx + radius + half + 1.0f)));
    const int minY = std::max(0, static_cast<int>(std::floor(cy - radius - half - 1.0f)));
    const int maxY = std::min(height - 1, static_cast<int>(std::ceil(cy + radius + half + 1.0f)));

    for (int y = minY; y <= maxY; ++y) {
      for (int x = minX; x <= maxX; ++x) {
        const float dx = static_cast<float>(x) + 0.5f - cx;
        const float dy = static_cast<float>(y) + 0.5f - cy;
        const float dist = std::fabs(std::sqrt(dx * dx + dy * dy) - radius);
        const float coverage = glm::clamp(half + 0.5f - dist, 0.0f, 1.0f);
        blend(x, y, color, coverage);
      }
    }
  }

  // 实心圆（星点核心）。
  void fillCircle(float cx, float cy, float radius, const glm::vec3 &color) {
    const int minX = std::max(0, static_cast<int>(std::floor(cx - radius - 1.0f)));
    const int maxX = std::min(width - 1, static_cast<int>(std::ceil(cx + radius + 1.0f)));
    const int minY = std::max(0, static_cast<int>(std::floor(cy - radius - 1.0f)));
    const int maxY = std::min(height - 1, static_cast<int>(std::ceil(cy + radius + 1.0f)));

    for (int y = minY; y <= maxY; ++y) {
      for (int x = minX; x <= maxX; ++x) {
        const float dx = static_cast<float>(x) + 0.5f - cx;
        const float dy = static_cast<float>(y) + 0.5f - cy;
        const float dist = std::sqrt(dx * dx + dy * dy);
        const float coverage = glm::clamp(radius + 0.5f - dist, 0.0f, 1.0f);
        blend(x, y, color, coverage);
      }
    }
  }

  // 实心三角形（箭头头部）。
  void fillTriangle(const glm::vec2 &a, const glm::vec2 &b, const glm::vec2 &c,
                    const glm::vec3 &color) {
    const int minX = std::max(0, static_cast<int>(std::floor(std::min({a.x, b.x, c.x}))));
    const int maxX = std::min(width - 1, static_cast<int>(std::ceil(std::max({a.x, b.x, c.x}))));
    const int minY = std::max(0, static_cast<int>(std::floor(std::min({a.y, b.y, c.y}))));
    const int maxY = std::min(height - 1, static_cast<int>(std::ceil(std::max({a.y, b.y, c.y}))));

    auto edge = [](const glm::vec2 &p0, const glm::vec2 &p1,
                   const glm::vec2 &p) {
      return (p1.x - p0.x) * (p.y - p0.y) - (p1.y - p0.y) * (p.x - p0.x);
    };

    const float area = edge(a, b, c);
    if (std::fabs(area) < 1e-9f) {
      return;
    }

    for (int y = minY; y <= maxY; ++y) {
      for (int x = minX; x <= maxX; ++x) {
        const glm::vec2 p(static_cast<float>(x) + 0.5f,
                          static_cast<float>(y) + 0.5f);
        const float w0 = edge(b, c, p) / area;
        const float w1 = edge(c, a, p) / area;
        const float w2 = edge(a, b, p) / area;
        if (w0 >= 0.0f && w1 >= 0.0f && w2 >= 0.0f) {
          blend(x, y, color, 1.0f);
        }
      }
    }
  }
};

// ---------------------------------------------------------------------------
//  makeStarChartTexture：生成星图纹理
// ---------------------------------------------------------------------------
//  width/height 建议保持 3.86:2.62 ≈ 1.473 的比例（默认 1024×696）。
// ---------------------------------------------------------------------------
inline Texture makeStarChartTexture(int width = 1024, int height = 696) {
  width = std::max(64, width);
  height = std::max(64, height);

  StarChartCanvas canvas(width, height);
  const float w = static_cast<float>(width);
  const float h = static_cast<float>(height);

  // -----------------------------------------------------------------------
  //  1. 底色：竖直渐变 + 中央微亮，模拟深蓝丝绒。
  // -----------------------------------------------------------------------
  for (int y = 0; y < height; ++y) {
    const float t = static_cast<float>(y) / static_cast<float>(height - 1);
    const glm::vec3 bottom(0.006f, 0.020f, 0.058f);
    const glm::vec3 top(0.016f, 0.060f, 0.145f);
    glm::vec3 base = bottom * (1.0f - t) + top * t;

    for (int x = 0; x < width; ++x) {
      const float dx = (static_cast<float>(x) + 0.5f - 0.55f * w) / (0.55f * w);
      const float dy = (static_cast<float>(y) + 0.5f - 0.55f * h) / (0.65f * h);
      const float glow = std::exp(-3.0f * (dx * dx + dy * dy));
      canvas.pixels[static_cast<size_t>(y) * width + x] =
          base + glm::vec3(0.010f, 0.030f, 0.050f) * glow;
    }
  }

  const glm::vec3 cyan(0.10f, 0.58f, 0.70f);
  const glm::vec3 brightCyan(0.30f, 0.88f, 0.95f);
  const glm::vec3 faintCyan(0.05f, 0.22f, 0.30f);
  const glm::vec3 gold(0.92f, 0.60f, 0.14f);
  const glm::vec3 paleGold(1.00f, 0.82f, 0.38f);

  // -----------------------------------------------------------------------
  //  2. 外边框：青色细线 + 金色内线。
  // -----------------------------------------------------------------------
  const float margin = 0.022f * w;
  canvas.drawLine(margin, margin, w - margin, margin, cyan, 3.0f);
  canvas.drawLine(w - margin, margin, w - margin, h - margin, cyan, 3.0f);
  canvas.drawLine(w - margin, h - margin, margin, h - margin, cyan, 3.0f);
  canvas.drawLine(margin, h - margin, margin, margin, cyan, 3.0f);

  const float inner = margin + 0.012f * w;
  canvas.drawLine(inner, inner, w - inner, inner, gold, 1.5f);
  canvas.drawLine(w - inner, inner, w - inner, h - inner, gold, 1.5f);
  canvas.drawLine(w - inner, h - inner, inner, h - inner, gold, 1.5f);
  canvas.drawLine(inner, h - inner, inner, inner, gold, 1.5f);

  // -----------------------------------------------------------------------
  //  3. 大圆与刻度：星图仪器的主体。
  // -----------------------------------------------------------------------
  const float cx = 0.53f * w;
  const float cy = 0.53f * h;
  const float radius = 0.35f * h;

  canvas.drawCircle(cx, cy, radius, cyan, 2.5f);
  canvas.drawCircle(cx, cy, radius * 0.86f, faintCyan, 1.5f);
  canvas.drawCircle(cx, cy, radius * 0.62f, faintCyan, 1.0f);

  // 每 5° 一个短刻度，每 30° 一个长刻度。
  for (int deg = 0; deg < 360; deg += 5) {
    const float a = glm::radians(static_cast<float>(deg));
    const float dirX = std::cos(a);
    const float dirY = std::sin(a);
    const float longTick = (deg % 30 == 0) ? 0.055f * h : 0.025f * h;
    const float r0 = radius - 0.015f * h;
    const float r1 = r0 - longTick;
    canvas.drawLine(cx + dirX * r0, cy + dirY * r0, cx + dirX * r1,
                    cy + dirY * r1,
                    (deg % 30 == 0) ? brightCyan : faintCyan,
                    (deg % 30 == 0) ? 2.2f : 1.2f);
  }

  // 圆内十字准线（很淡）。
  canvas.drawLine(cx - radius * 0.86f, cy, cx + radius * 0.86f, cy,
                  faintCyan, 1.0f);
  canvas.drawLine(cx, cy - radius * 0.86f, cx, cy + radius * 0.86f,
                  faintCyan, 1.0f);

  // -----------------------------------------------------------------------
  //  4. 星座折线（青色）与节点。
  // -----------------------------------------------------------------------
  struct P2 {
    float x, y;
  };
  const P2 constellation[] = {
      {0.24f, 0.33f}, {0.31f, 0.47f}, {0.41f, 0.44f}, {0.46f, 0.58f},
      {0.58f, 0.62f}, {0.66f, 0.52f}, {0.62f, 0.38f}, {0.50f, 0.32f},
      {0.38f, 0.27f}, {0.46f, 0.58f}, {0.36f, 0.70f}, {0.28f, 0.78f},
  };
  const int constellationCount =
      static_cast<int>(sizeof(constellation) / sizeof(constellation[0]));
  for (int i = 0; i + 1 < constellationCount; ++i) {
    canvas.drawLine(constellation[i].x * w, constellation[i].y * h,
                    constellation[i + 1].x * w, constellation[i + 1].y * h,
                    cyan, 2.4f);
  }
  for (int i = 0; i < constellationCount; ++i) {
    canvas.fillCircle(constellation[i].x * w, constellation[i].y * h,
                      3.2f, brightCyan);
  }

  // -----------------------------------------------------------------------
  //  5. 偏心金色星标（方案要求）：八道尖芒 + 中心圆。
  // -----------------------------------------------------------------------
  const float starX = 0.63f * w;
  const float starY = 0.60f * h;
  const float longSpike = 0.085f * h;
  const float shortSpike = 0.045f * h;
  for (int k = 0; k < 8; ++k) {
    const float a = glm::radians(45.0f * static_cast<float>(k));
    const float len = (k % 2 == 0) ? longSpike : shortSpike;
    canvas.drawLine(starX - std::cos(a) * len, starY - std::sin(a) * len,
                    starX + std::cos(a) * len, starY + std::sin(a) * len,
                    (k % 2 == 0) ? paleGold : gold,
                    (k % 2 == 0) ? 3.0f : 1.8f);
  }
  canvas.fillCircle(starX, starY, 0.016f * h, paleGold);
  canvas.drawCircle(starX, starY, 0.035f * h, gold, 1.5f);

  // -----------------------------------------------------------------------
  //  6. 向北箭头 + 字母 N（用线段近似）。
  // -----------------------------------------------------------------------
  const float arrowX = 0.82f * w;
  const float arrowBottom = 0.72f * h;
  const float arrowTop = 0.88f * h;
  canvas.drawLine(arrowX, arrowBottom, arrowX, arrowTop, paleGold, 3.0f);
  canvas.fillTriangle(glm::vec2(arrowX, arrowTop + 0.035f * h),
                      glm::vec2(arrowX - 0.020f * w, arrowTop),
                      glm::vec2(arrowX + 0.020f * w, arrowTop), paleGold);
  // 字母 N：左竖、斜线、右竖。
  const float nx = arrowX - 0.055f * w;
  const float ny = 0.795f * h;
  const float nw = 0.035f * w;
  const float nh = 0.045f * h;
  canvas.drawLine(nx, ny, nx, ny + nh, cyan, 2.0f);
  canvas.drawLine(nx, ny + nh, nx + nw, ny, cyan, 2.0f);
  canvas.drawLine(nx + nw, ny, nx + nw, ny + nh, cyan, 2.0f);

  // -----------------------------------------------------------------------
  //  7. 随机星点：固定种子，亮度/大小有层次。
  // -----------------------------------------------------------------------
  Rng rng(0x5EED1234ULL, 7);
  for (int i = 0; i < 320; ++i) {
    const float x = 0.03f * w + rng.nextFloat() * 0.94f * w;
    const float y = 0.03f * h + rng.nextFloat() * 0.94f * h;
    const float brightness = 0.25f + 0.65f * rng.nextFloat();
    const float size = 0.8f + 1.7f * rng.nextFloat();
    const glm::vec3 c = glm::mix(cyan, paleGold, rng.nextFloat() * 0.35f) *
                        brightness;
    canvas.fillCircle(x, y, size, c);
  }

  // -----------------------------------------------------------------------
  //  8. 细网格线（淡色），增加“仪器刻度”的层次。
  // -----------------------------------------------------------------------
  for (int i = 1; i < 8; ++i) {
    const float x = w * static_cast<float>(i) / 8.0f;
    canvas.drawLine(x, margin * 2.0f, x, h - margin * 2.0f, faintCyan, 0.8f);
  }
  for (int i = 1; i < 6; ++i) {
    const float y = h * static_cast<float>(i) / 6.0f;
    canvas.drawLine(margin * 2.0f, y, w - margin * 2.0f, y, faintCyan, 0.8f);
  }

  // 写成 Texture：texels 行 0 = 底部 = v=0。
  return makeImageTexture(width, height, std::move(canvas.pixels), false,
                          false);
}

}  // namespace rt
