// ============================================================================
//  rt/envmap.h  —— HDR 经纬环境贴图（步骤 8）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. 用 stb_image 的 stbi_loadf 读取 Radiance HDR（RGBE）为线性浮点 RGB；
//  2. 把方向向量映射到经纬 UV：
//        u = atan2(dir.z, dir.x) / (2π) + 0.5
//        v = acos(clamp(dir.y,-1,1)) / π
//     v=0 对应 +Y（图像顶部），v=1 对应 −Y（底部）；
//  3. 纹理采样：U 方向水平循环（repeat），V 方向垂直夹紧（clamp）；
//     双线性插值，像素中心对齐；
//  4. 支持绕 Y 轴旋转环境图（用于“旋转环境，镜球亮区跟着转”的验收）。
//
//  与 homework2 的衔接
//  ---------------------------------------------------------------------------
//  homework2/src/gl/resources.h 47–146 用 stbi_loadf 后上传 OpenGL，随即
//  stbi_image_free 释放 CPU 像素；光追必须保留 CPU 浮点像素，因此这里自己
//  拷贝一份 vector<vec3>，不依赖 OpenGL。
//
//  方向约定
//  ---------------------------------------------------------------------------
//  * +Y 是天顶；+X 是 u=0.5 的经线；u 增加方向对应 atan2(z,x) 增加。
//  * 旋转角 rotationRad 直接加到 u 上：u' = u + rotation/(2π)。
// ============================================================================

#pragma once

#include "rt/core.h"

#include <cmath>
#include <string>
#include <vector>

// 只包含 stb_image 的声明；实现放在 src/stb_image_impl.cpp，避免每个
// 包含本头文件的 TU 都编译一遍 28 万行的解码器。
#include "stb_image.h"

namespace rt {

struct EnvironmentMap {
  int width = 0;
  int height = 0;
  std::vector<glm::vec3> pixels;  // 行 0 = 图像顶部 = +Y 天顶
  bool loaded = false;

  // -------------------------------------------------------------------------
  //  load：读取 HDR / LDR 图像
  // -------------------------------------------------------------------------
  //  stbi_loadf 会自动识别 .hdr（RGBE）与普通图片；这里统一转成 3 通道
  //  浮点线性值。若文件是普通 sRGB 图片，严格来说应先做 sRGB 解码，但本
  //  工程的输入是 Radiance HDR，已是线性值，无需再解码。
  //  失败时 error 写入原因（文件打不开/解码失败/尺寸异常）。
  // -------------------------------------------------------------------------
  bool load(const std::string &path, std::string &error) {
    int w = 0;
    int h = 0;
    int channels = 0;

    // HDR 的行序是“第一行 = 图像顶部”；不要翻转，否则 v=0 会对到底部。
    stbi_set_flip_vertically_on_load(false);
    float *data = stbi_loadf(path.c_str(), &w, &h, &channels, 3);
    if (data == nullptr) {
      error = "stbi_loadf failed: " + path + " (" + stbi_failure_reason() + ")";
      return false;
    }
    if (w <= 0 || h <= 0 || w > 32768 || h > 32768) {
      stbi_image_free(data);
      error = "invalid HDR dimensions";
      return false;
    }

    width = w;
    height = h;
    pixels.resize(static_cast<size_t>(width) * height);
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) {
        const size_t idx = (static_cast<size_t>(y) * width + x) * 3;
        pixels[static_cast<size_t>(y) * width + x] =
            glm::vec3(data[idx + 0], data[idx + 1], data[idx + 2]);
      }
    }

    stbi_image_free(data);
    loaded = true;
    return true;
  }

  // -------------------------------------------------------------------------
  //  samplePixel：按像素坐标双线性采样
  // -------------------------------------------------------------------------
  //  x/y 可以是浮点；x 自动循环，y 夹紧。用于 sample() 内部。
  // -------------------------------------------------------------------------
  glm::vec3 samplePixel(float x, float y) const {
    if (!loaded || width <= 0 || height <= 0 || pixels.empty()) {
      return glm::vec3(0.0f);
    }

    // 像素中心对齐：像素 i 的中心在 i+0.5。
    float fx = x - 0.5f;
    float fy = y - 0.5f;

    int x0 = static_cast<int>(std::floor(fx));
    int y0 = static_cast<int>(std::floor(fy));
    const float tx = fx - static_cast<float>(x0);
    const float ty = fy - static_cast<float>(y0);

    // U 循环：把 x0 折回 [0,width)。
    auto wrapX = [this](int v) {
      int r = v % width;
      return (r < 0) ? r + width : r;
    };
    // V 夹紧。
    auto clampY = [this](int v) {
      return std::min(height - 1, std::max(0, v));
    };

    const int x1 = wrapX(x0 + 1);
    const int y1 = clampY(y0 + 1);
    x0 = wrapX(x0);
    y0 = clampY(y0);

    const glm::vec3 c00 = pixels[static_cast<size_t>(y0) * width + x0];
    const glm::vec3 c10 = pixels[static_cast<size_t>(y0) * width + x1];
    const glm::vec3 c01 = pixels[static_cast<size_t>(y1) * width + x0];
    const glm::vec3 c11 = pixels[static_cast<size_t>(y1) * width + x1];

    const glm::vec3 bottom = c00 * (1.0f - tx) + c10 * tx;
    const glm::vec3 top = c01 * (1.0f - tx) + c11 * tx;
    return bottom * (1.0f - ty) + top * ty;
  }

  // -------------------------------------------------------------------------
  //  sample：方向 → 颜色
  // -------------------------------------------------------------------------
  //  rotationRad 绕 Y 轴旋转环境；正值让 u 增加。
  // -------------------------------------------------------------------------
  glm::vec3 sample(const glm::vec3 &dir, float rotationRad = 0.0f) const {
    if (!loaded) {
      return glm::vec3(0.0f);
    }

    const glm::vec3 d = safeNormalize(dir);
    float u = std::atan2(d.z, d.x) * (0.5f * kInvPi) + 0.5f;
    u += rotationRad * (0.5f * kInvPi);  // rotation/(2π)
    u -= std::floor(u);                  // 水平循环到 [0,1)

    const float v =
        std::acos(glm::clamp(d.y, -1.0f, 1.0f)) * kInvPi;  // [0,1]

    return samplePixel(u * static_cast<float>(width),
                       v * static_cast<float>(height));
  }

  // 调试/测试：直接按 UV 采样（u,v ∈ [0,1]）。
  glm::vec3 sampleUV(float u, float v) const {
    if (!loaded) {
      return glm::vec3(0.0f);
    }
    const float uu = u - std::floor(u);
    const float vv = glm::clamp(v, 0.0f, 1.0f);
    return samplePixel(uu * static_cast<float>(width),
                       vv * static_cast<float>(height));
  }
};

}  // namespace rt
