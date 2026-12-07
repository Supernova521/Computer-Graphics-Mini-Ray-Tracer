// ============================================================================
//  rt/camera.h  —— 轨道相机与像素射线生成（对应方案第 1 步）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. 保存相机的位置、观察目标、上方向、垂直视场角和视口宽高；
//  2. 由这三个参数构造一组正交基：forward / right / trueUp；
//  3. generateRay(px, py, jx, jy) 从“像素内部某点”发射一条归一化射线；
//  4. 提供 orbit() 工厂函数，便于生成围绕同一目标的对照机位。
//
//  与作业的衔接
//  ---------------------------------------------------------------------------
//  homework2/src/app/main.inc 625–651 使用球坐标的轨道相机：
//      cameraPosition = (r·sin(yaw)·cosPitch, r·sin(pitch), r·cos(yaw)·cosPitch)
//      view = lookAt(cameraPosition, (0,0,0), (0,1,0))
//      projection = perspective(45°, aspect, 0.1, 100)
//  本工程把它拆成两步：
//      (a) 用 orbit() 生成一个明确的 position/target；
//      (b) 用 lookAt 正交基 + 垂直视场角生成逐像素射线。
//  这样既能沿用原来的交互习惯，又能精确控制“中心视线对准目标”。
//
//  数学约定
//  ---------------------------------------------------------------------------
//  * 屏幕坐标：x 向右、y 向下（图像行号增长方向），px ∈ [0,w)，py ∈ [0,h)；
//  * 像素中心采样时传入 jx=jy=0.5；抗锯齿时传入 [0,1) 的抖动值；
//  * 垂直视场角 vfov 固定，水平视场角由 aspect = width/height 推出：
//        halfH = tan(vfov/2)
//        halfW = halfH * aspect
//    这保证不同窗口比例下同一个球在像素空间仍是圆（见第 1 部分测试）。
//  * 相机基向量：
//        forward = normalize(target - position)
//        right   = normalize(cross(forward, worldUp))
//        trueUp  = cross(right, forward)
//    注意 right 用 cross(forward, up) 而不是 cross(up, forward)，保证 x 向右。
// ============================================================================

#pragma once

#include "rt/core.h"

namespace rt {

// ---------------------------------------------------------------------------
//  Camera：一个可以缓存正交基的透视相机
// ---------------------------------------------------------------------------
struct Camera {
  // 相机位置（世界空间）。默认值来自方案主场景：
  // “相机约 (0.1, 2.0, 6.25)，看向 (0, 1.14, −0.05)，垂直视场 31°”。
  glm::vec3 position{0.1f, 2.0f, 6.25f};
  glm::vec3 target{0.0f, 1.14f, -0.05f};
  glm::vec3 worldUp{0.0f, 1.0f, 0.0f};

  // 垂直视场角（角度制，便于和方案/ImGui 面板对应）。
  float vfovDeg = 31.0f;

  // 视口尺寸与宽高比。setViewport 会同步更新 aspect 与 halfW/halfH。
  int width = 1280;
  int height = 720;
  float aspect = 16.0f / 9.0f;

  // ---- 以下为缓存量：setViewport / updateBasis 时计算一次 ----
  glm::vec3 forward{0.0f, 0.0f, -1.0f};
  glm::vec3 right{1.0f, 0.0f, 0.0f};
  glm::vec3 trueUp{0.0f, 1.0f, 0.0f};
  float halfWidth = 0.0f;   // tan(vfov/2) * aspect
  float halfHeight = 0.0f;  // tan(vfov/2)

  // 重新计算正交基。任何相机参数变化后都必须调用它。
  // 若 forward 与 worldUp 平行，则换一个参考轴，避免叉积退化。
  void updateBasis() {
    forward = safeNormalize(target - position);
    if (glm::dot(forward, forward) <= 0.0f) {
      // position == target 是非法机位，退回默认朝向，保证不产生 NaN。
      forward = glm::vec3(0.0f, 0.0f, -1.0f);
    }

    glm::vec3 upRef = worldUp;
    if (std::fabs(glm::dot(forward, safeNormalize(upRef))) > 0.999f) {
      upRef = glm::vec3(0.0f, 0.0f, 1.0f);
    }

    right = safeNormalize(glm::cross(forward, upRef));
    trueUp = safeNormalize(glm::cross(right, forward));

    const float tanHalf = std::tan(glm::radians(vfovDeg) * 0.5f);
    halfHeight = tanHalf;
    halfWidth = tanHalf * aspect;
  }

  // 设置视口尺寸，更新 aspect 与半宽/半高。
  // 注意：本工程只依赖垂直视场角；横向内容随 aspect 增减，
  // 因此 16:9 和 9:16 下球的像素半径都按高度计算，保持圆形。
  void setViewport(int w, int h) {
    width = std::max(1, w);
    height = std::max(1, h);
    aspect = static_cast<float>(width) / static_cast<float>(height);
    updateBasis();
  }

  // -------------------------------------------------------------------------
  //  generateRay：由像素坐标生成一条世界空间射线
  // -------------------------------------------------------------------------
  //  参数：
  //    px, py   —— 像素坐标（可以是浮点，用于子像素抖动）
  //    jitterX/Y—— 像素内部偏移，∈[0,1)。(0.5,0.5) 即像素中心
  //  返回：
  //    Ray{position, normalize(forward + sx·halfW·right + sy·halfH·trueUp)}
  //
  //  NDC 映射：
  //    sx = ((px + jx) / width) * 2 - 1      ∈ [-1,1]，右为正
  //    sy = 1 - ((py + jy) / height) * 2     ∈ [-1,1]，上为正
  //  图像第 0 行是最上方；因此 sy 需要翻转。
  // -------------------------------------------------------------------------
  Ray generateRay(float px, float py, float jitterX = 0.5f,
                  float jitterY = 0.5f) const {
    const float sx = ((px + jitterX) / static_cast<float>(width)) * 2.0f - 1.0f;
    const float sy =
        1.0f - ((py + jitterY) / static_cast<float>(height)) * 2.0f;

    const glm::vec3 dir = safeNormalize(forward + right * (sx * halfWidth) +
                                        trueUp * (sy * halfHeight));
    return Ray(position, dir);
  }

  // -------------------------------------------------------------------------
  //  orbit：围绕目标点生成轨道机位（复用原作业的球坐标习惯）
  // -------------------------------------------------------------------------
  //  yaw 绕 Y 轴，pitch 为仰角（度）；distance 是相机到目标的距离。
  //  这里采用和 homework2 相同的参数化，再把 position 设成球坐标结果。
  // -------------------------------------------------------------------------
  static Camera orbit(const glm::vec3 &target, float distance, float yawDeg,
                      float pitchDeg, float vfovDeg = 45.0f) {
    const float yaw = glm::radians(yawDeg);
    const float pitch = glm::radians(pitchDeg);
    const float cosPitch = std::cos(pitch);

    Camera cam;
    cam.target = target;
    cam.position =
        target + glm::vec3(distance * std::sin(yaw) * cosPitch,
                           distance * std::sin(pitch),
                           distance * std::cos(yaw) * cosPitch);
    cam.vfovDeg = vfovDeg;
    cam.updateBasis();
    return cam;
  }

  // 直接由 position/target 构造，并立即更新基向量。
  static Camera lookAt(const glm::vec3 &position, const glm::vec3 &target,
                       float vfovDeg = 31.0f) {
    Camera cam;
    cam.position = position;
    cam.target = target;
    cam.vfovDeg = vfovDeg;
    cam.updateBasis();
    return cam;
  }
};

}  // namespace rt
