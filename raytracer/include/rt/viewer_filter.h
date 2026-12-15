#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace rt {
// 只处理显示用 RGBA8，保留线性累积。第一遍压低孤立近白峰值，第二遍双边滤波。
inline void filterDisplay(std::vector<unsigned char> &image, int w, int h,
                          int spp, std::vector<unsigned char> &scratch) {
  const int row = 4 * w;
  const int neighbors[] = {-row-4, -row, -row+4, -4, 4, row-4, row, row+4};
  scratch = image;
  for (int y = 1; y < h - 1; ++y) {
    for (int x = 1; x < w - 1; ++x) {
      const int i = y * row + x * 4;
      const auto *p = image.data() + i;
      if (std::min({p[0], p[1], p[2]}) < 185) continue;
      int peak = 0;
      for (int offset : neighbors) {
        const auto *q = p + offset;
        peak = std::max(peak, q[0] + q[1] + q[2]);
      }
      const int excess = (p[0] + p[1] + p[2] - peak) / 3;
      if (excess > 40) {
        for (int c = 0; c < 3; ++c)
          scratch[i+c] = static_cast<unsigned char>(std::max(0, p[c] - excess + 24));
      }
    }
  }
  // 随采样增加收窄颜色带宽，避免跨高反差轮廓平均。
  const float radius = std::clamp(110.f / std::sqrt(float(std::max(1, spp))), 12.f, 90.f);
  const float invRange = 1.f / (3.f * radius * radius);
  for (int y = 1; y < h - 1; ++y) {
    for (int x = 1; x < w - 1; ++x) {
      const int i = y * row + x * 4;
      const auto *p = scratch.data() + i;
      float sum[3] = {2.f*p[0], 2.f*p[1], 2.f*p[2]};
      float total = 2.f;
      for (int offset : neighbors) {
        const auto *q = p + offset;
        const int r = p[0]-q[0], g = p[1]-q[1], b = p[2]-q[2];
        const float weight = 1.f - (r*r + g*g + b*b) * invRange;
        if (weight <= 0.f) continue;
        for (int c = 0; c < 3; ++c) sum[c] += weight * q[c];
        total += weight;
      }
      for (int c = 0; c < 3; ++c)
        image[i+c] = static_cast<unsigned char>(sum[c] / total + 0.5f);
    }
  }
}
}  // namespace rt
