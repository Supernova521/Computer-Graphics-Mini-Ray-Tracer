// ============================================================================
//  rt/film.h  —— 线性颜色缓冲、色调映射与 PPM/PFM 输出（对应步骤 1/10）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. Film 保存**线性 RGB** 缓冲：每个像素是多次采样后的平均值；
//  2. 输出阶段统一做一次曝光 + 色调映射 + sRGB 编码（方案第 10 步要求）；
//  3. 同时提供 PPM（8bit，给人看/交作业）与 PFM（32bit 浮点，给验证脚本）；
//  4. 调试视图（方向/法线）本身已在 [0,1]，用 ToneMapMode::None 输出。
//
//  为什么保留线性缓冲
//  ---------------------------------------------------------------------------
//  * 抗锯齿/软阴影/蒙特卡洛都需要在线性空间累加，否则亮度会偏；
//  * 暴力/BVH 对照、不同 spp 的 RMSE 必须在同一线性空间比较；
//  * 色调映射只做一次，避免“每步都 gamma”造成颜色漂移。
//
//  输出约定
//  ---------------------------------------------------------------------------
//  * PPM：P6，宽度高度，maxval=255，行序自上而下；8bit sRGB；
//  * PFM：PF，宽度高度，scale=-1.0（小端），行序自下而上（PFM 规范），
//    每像素 3 个 float（RGB），保持线性；
//  * 内部 Film 第 0 行对应图像最上方。
// ============================================================================

#pragma once

#include "rt/core.h"

#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace rt {

// ---------------------------------------------------------------------------
//  色调映射模式
// ---------------------------------------------------------------------------
enum class ToneMapMode {
  None = 0,      // 直接裁剪到 [0,1]：用于方向图、法线图等调试输出
  Reinhard = 1,  // x / (1+x)：简单、保色相，适合快速预览
  ACES = 2       // Narkowicz 2015 ACES 拟合：高光过渡更自然，作为默认
};

// ACES 近似曲线（Narkowicz 2015）：
//   f(x) = x(2.51x + 0.03) / (x(2.43x + 0.59) + 0.14)
// 输入输出都在线性空间；它对高光的肩部处理比 Reinhard 更接近电影感。
inline glm::vec3 toneMapACES(const glm::vec3 &x) {
  const glm::vec3 a = x * (2.51f * x + 0.03f);
  const glm::vec3 b = x * (2.43f * x + 0.59f) + 0.14f;
  // 逐分量除法，b 恒大于 0.14，不会除零。
  return glm::clamp(a / b, glm::vec3(0.0f), glm::vec3(1.0f));
}

// Reinhard 色调映射：x / (1 + x)。
inline glm::vec3 toneMapReinhard(const glm::vec3 &x) {
  return x / (glm::vec3(1.0f) + x);
}

// 线性 RGB → sRGB 编码（IEC 61966-2-1 分段函数）。
// 仅用于最终 8bit 输出；内部计算始终使用线性值。
inline glm::vec3 linearToSRGB(const glm::vec3 &c) {
  glm::vec3 out;
  for (int i = 0; i < 3; ++i) {
    const float v = std::max(0.0f, c[i]);
    out[i] = (v <= 0.0031308f) ? 12.92f * v
                               : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
  }
  return out;
}

// 浮点颜色 → [0,255] 字节，四舍五入而非截断。
inline unsigned char toByte(float v) {
  v = std::min(1.0f, std::max(0.0f, v));
  return static_cast<unsigned char>(v * 255.0f + 0.5f);
}

// ---------------------------------------------------------------------------
//  Film：一张线性 RGB 图像
// ---------------------------------------------------------------------------
struct Film {
  int width = 0;
  int height = 0;
  // pixels.size() == width * height；索引 = y * width + x，y=0 为最上方行。
  std::vector<glm::vec3> pixels;

  Film() = default;
  Film(int w, int h) { resize(w, h); }

  void resize(int w, int h) {
    width = std::max(1, w);
    height = std::max(1, h);
    pixels.assign(static_cast<size_t>(width) * height, glm::vec3(0.0f));
  }

  // 清空为黑色，保留尺寸。
  void clear() { std::fill(pixels.begin(), pixels.end(), glm::vec3(0.0f)); }

  // 带边界检查的像素访问；越界时返回一个静态零向量，方便调试阶段定位问题。
  glm::vec3 &at(int x, int y) {
    static glm::vec3 dummy(0.0f);
    if (x < 0 || y < 0 || x >= width || y >= height) {
      dummy = glm::vec3(0.0f);
      return dummy;
    }
    return pixels[static_cast<size_t>(y) * width + x];
  }

  const glm::vec3 &at(int x, int y) const {
    static const glm::vec3 dummy(0.0f);
    if (x < 0 || y < 0 || x >= width || y >= height) {
      return dummy;
    }
    return pixels[static_cast<size_t>(y) * width + x];
  }

  // 累加一次采样值（线性空间）。
  void add(int x, int y, const glm::vec3 &c) {
    if (x < 0 || y < 0 || x >= width || y >= height) {
      return;
    }
    pixels[static_cast<size_t>(y) * width + x] += c;
  }

  // 除以样本数，得到每像素平均值。渲染循环结束时调用一次。
  void divideBy(int samples) {
    if (samples <= 1) {
      return;
    }
    const float inv = 1.0f / static_cast<float>(samples);
    for (glm::vec3 &p : pixels) {
      p *= inv;
    }
  }

  // 把线性值按指定曝光/曲线映射到 [0,1]。
  glm::vec3 mapped(int x, int y, float exposure,
                   ToneMapMode mode) const {
    glm::vec3 c = at(x, y) * exposure;
    // 先裁掉负值/NaN，避免 ACES 曲线出现奇怪颜色。
    c = sanitizeColor(c);
    switch (mode) {
      case ToneMapMode::None:
        return glm::clamp(c, glm::vec3(0.0f), glm::vec3(1.0f));
      case ToneMapMode::Reinhard:
        return glm::clamp(toneMapReinhard(c), glm::vec3(0.0f),
                          glm::vec3(1.0f));
      case ToneMapMode::ACES:
      default:
        return toneMapACES(c);
    }
  }

  // -------------------------------------------------------------------------
  //  写 PPM（P6 二进制，8bit sRGB）
  // -------------------------------------------------------------------------
  //  参数 exposure 是线性曝光倍数，mode 是色调映射曲线。
  //  返回 false 表示文件打不开。
  // -------------------------------------------------------------------------
  bool savePPM(const std::string &path, float exposure = 1.0f,
               ToneMapMode mode = ToneMapMode::ACES) const {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
      return false;
    }
    out << "P6\n" << width << " " << height << "\n255\n";

    // 逐行组装字节，减少 write 调用次数。
    std::vector<unsigned char> row(static_cast<size_t>(width) * 3);
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        const glm::vec3 srgb = linearToSRGB(mapped(x, y, exposure, mode));
        row[static_cast<size_t>(x) * 3 + 0] = toByte(srgb.r);
        row[static_cast<size_t>(x) * 3 + 1] = toByte(srgb.g);
        row[static_cast<size_t>(x) * 3 + 2] = toByte(srgb.b);
      }
      out.write(reinterpret_cast<const char *>(row.data()),
                static_cast<std::streamsize>(row.size()));
    }
    return static_cast<bool>(out);
  }

  // -------------------------------------------------------------------------
  //  写 PFM（32bit 浮点，线性 RGB）
  // -------------------------------------------------------------------------
  //  格式：
  //    PF\n
  //    <width> <height>\n
  //    -1.0\n            （负号表示小端序）
  //    RGB float 数据，行序从下到上
  //  PFM 的 RGB（不是 BGR）；我们的验证脚本按 RGB 读取。
  // -------------------------------------------------------------------------
  bool savePFM(const std::string &path) const {
    std::ofstream out(path, std::ios::binary);
    if (!out) {
      return false;
    }
    out << "PF\n" << width << " " << height << "\n-1.0\n";
    for (int y = height - 1; y >= 0; --y) {
      for (int x = 0; x < width; ++x) {
        const glm::vec3 c = at(x, y);
        const float rgb[3] = {c.r, c.g, c.b};
        out.write(reinterpret_cast<const char *>(rgb), sizeof(rgb));
      }
    }
    return static_cast<bool>(out);
  }
};

}  // namespace rt
