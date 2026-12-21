// ============================================================================
//  rt/scenes.h  —— 第 1 部分（步骤 1–3）的测试场景
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. 提供“空场景 + 方向调试”的步骤 1 机位；
//  2. 提供解析球 + 法线调试的步骤 2 场景；
//  3. 提供棋格背板 + 球 + 点光源的步骤 3 场景（用于遮挡/顺序无关测试）；
//  4. 提供 Hand-1 网格场景（读取 assets/hand_static.mesh）。
//
//  每个场景返回 SceneSetup{ Scene, Camera }，由 main.cpp 按分辨率设置
//  视口后再渲染；这样同一场景可以用不同宽高比测试球是否保持圆形。
// ============================================================================

#pragma once

#include "rt/camera.h"
#include "rt/core.h"
#include "rt/light.h"
#include "rt/mesh.h"
#include "rt/scene.h"
#include "rt/texture.h"

#include <string>

namespace rt {

// 场景 + 机位。相机只设置 position/target/vfov，视口由调用者设置。
struct SceneSetup {
  Scene scene;
  Camera camera;
  // 该场景推荐的阴影开关。玻璃场景默认关闭阴影，避免“实心球把背板
  // 整片挡黑”干扰对折射图案的观察；命令行 --shadows 可覆盖。
  bool enableShadows = true;
  // 场景建议的线性曝光。命令行显式 --exposure 或展台滑块可覆盖；
  // 未指定时默认 1.0，星图室与灯光预设共用同一个值。
  float recommendedExposure = 1.0f;
};

// ---------------------------------------------------------------------------
//  步骤 1：空场景（方向图不需要几何）
// ---------------------------------------------------------------------------
inline SceneSetup makeDirectionScene() {
  SceneSetup setup;
  setup.scene.name = "step1-direction";
  setup.scene.background = glm::vec3(0.02f, 0.02f, 0.02f);
  setup.camera = Camera::lookAt(glm::vec3(0.0f, 0.0f, 3.0f),
                                glm::vec3(0.0f, 0.0f, 0.0f), 40.0f);
  return setup;
}

// ---------------------------------------------------------------------------
//  步骤 2：一个解析球（法线着色）
// ---------------------------------------------------------------------------
//  球心在原点、半径 1；相机在 +Z 方向距离 4。
//  这个场景也用于“球心射线命中距离 = 半径”“横竖比例下球保持圆形”的测试。
// ---------------------------------------------------------------------------
inline SceneSetup makeSphereScene() {
  SceneSetup setup;
  setup.scene.name = "step2-sphere";
  setup.scene.background = glm::vec3(0.02f, 0.025f, 0.04f);

  const int mat = setup.scene.addMaterial(
      makeLambert(glm::vec3(0.75f, 0.35f, 0.30f), "sphere-red"));
  setup.scene.addSphere(glm::vec3(0.0f), 1.0f, mat);

  setup.camera = Camera::lookAt(glm::vec3(0.0f, 0.0f, 6.0f),
                                glm::vec3(0.0f, 0.0f, 0.0f), 50.0f);
  return setup;
}

// ---------------------------------------------------------------------------
//  步骤 3：棋格背板 + 球 + 点光源
// ---------------------------------------------------------------------------
//  背板：z = -3 的平行四边形，宽 10、高 4.5，UV 覆盖 [0,1]²；
//        棋格 scale = (10, 4.5)，使世界空间格子约为 1×1。
//  球：  原点、半径 1，位于背板前方，和背板互相遮挡。
//  灯：  左上前方的点光源，产生硬阴影（步骤 4 会单独验收）。
//  相机：略高于球心，能同时看到球、背板和球的投影。
// ---------------------------------------------------------------------------
inline SceneSetup makeCheckerScene() {
  SceneSetup setup;
  Scene &scene = setup.scene;
  scene.name = "step3-checker";
  scene.background = glm::vec3(0.015f, 0.02f, 0.03f);

  // 棋格纹理：浅灰白 / 深青灰，和参考图的冷暖对比接近。
  const glm::vec3 checkerA(0.82f, 0.84f, 0.80f);
  const glm::vec3 checkerB(0.075f, 0.13f, 0.16f);
  const int checkerTex = scene.addTexture(
      makeCheckerTexture(checkerA, checkerB, glm::vec2(14.0f, 8.0f)));

  Material checkerMat = makeLambert(glm::vec3(1.0f), "checker");
  checkerMat.albedoTexture = checkerTex;
  const int checkerId = scene.addMaterial(checkerMat);

  const float z = -3.0f;
  const float halfW = 7.0f;
  const float halfH = 4.0f;
  // 逆时针（从 +Z 看）：左下 → 右下 → 右上 → 左上。
  scene.addQuad(glm::vec3(-halfW, -halfH, z), glm::vec3(halfW, -halfH, z),
                glm::vec3(halfW, halfH, z), glm::vec3(-halfW, halfH, z),
                checkerId);

  // 主球：偏青的漫反射材质。
  const int sphereMat = scene.addMaterial(
      makeLambert(glm::vec3(0.20f, 0.55f, 0.60f), "sphere-teal"));
  scene.addSphere(glm::vec3(0.0f, 0.0f, 0.0f), 1.0f, sphereMat);

  // 一个小球，制造更复杂的遮挡关系。
  const int smallMat = scene.addMaterial(
      makeLambert(glm::vec3(0.75f, 0.45f, 0.18f), "sphere-orange"));
  scene.addSphere(glm::vec3(1.6f, -0.45f, 0.9f), 0.55f, smallMat);

  // 点光源：左上前方。
  PointLight light;
  light.position = glm::vec3(-3.5f, 4.2f, 4.0f);
  light.intensity = glm::vec3(55.0f);
  scene.pointLights.push_back(light);

  // 一点环境光，避免背板暗部纯黑（第 8 步会换成 HDR 环境）。
  scene.ambientEnabled = true;
  scene.ambientColor = glm::vec3(0.03f);

  setup.camera = Camera::lookAt(glm::vec3(0.0f, 0.35f, 7.5f),
                                glm::vec3(0.0f, 0.0f, -0.8f), 40.0f);
  return setup;
}

// ---------------------------------------------------------------------------
//  步骤 3：Hand-1 网格场景
// ---------------------------------------------------------------------------
//  meshPath 指向 assets/hand_static.mesh（由 tools/export_hand_mesh 生成）。
//  网格先按 AABB 归一化到目标尺寸 2.4，放到原点，便于用固定机位观察。
//  材质用浅灰 Lambert，方便看清三角面与法线。
//  error 非空时写入加载错误（main 会打印）。
// ---------------------------------------------------------------------------
inline SceneSetup makeHandScene(const std::string &meshPath,
                                std::string *error = nullptr) {
  SceneSetup setup;
  Scene &scene = setup.scene;
  scene.name = "step3-hand";
  scene.background = glm::vec3(0.012f, 0.016f, 0.025f);

  TriangleMesh mesh;
  std::string err;
  if (!loadRtMesh(meshPath, mesh, err)) {
    if (error) {
      *error = err;
    }
    // 加载失败时放一个球占位，保证程序仍能出图，错误由 main 打印。
    const int fallback = scene.addMaterial(
        makeLambert(glm::vec3(0.7f, 0.55f, 0.3f), "fallback"));
    scene.addSphere(glm::vec3(0.0f), 1.0f, fallback);
  } else {
    const int handMat = scene.addMaterial(
        makeLambert(glm::vec3(0.62f, 0.66f, 0.70f), "hand-clay"));
    const glm::mat4 model =
        makeFitTransform(mesh, glm::vec3(0.0f), 2.4f);
    addMeshToScene(scene, mesh, model, handMat, true);
  }

  PointLight light;
  light.position = glm::vec3(-3.0f, 4.0f, 5.0f);
  light.intensity = glm::vec3(60.0f);
  scene.pointLights.push_back(light);

  scene.ambientEnabled = true;
  scene.ambientColor = glm::vec3(0.04f);

  setup.camera = Camera::lookAt(glm::vec3(0.0f, 0.0f, 5.5f),
                                glm::vec3(0.0f, 0.0f, 0.0f), 40.0f);
  return setup;
}

// ---------------------------------------------------------------------------
//  步骤 4：点光源 + 硬阴影
// ---------------------------------------------------------------------------
//  构图（沿用 homework2/shadow.h 的“球 + 地面”思路，但改成解析球与两块
//  三角形地面）：
//    * 地面 y=0，20×20，漫反射深灰；
//    * 球心 (0,1.1,0)、半径 1.1，暖色漫反射；
//    * 点光源默认在 (-3.5, 5, 3)，可用 lightX 参数左右移动；
//    * 相机 (0,2.6,7) 看向 (0,0.9,0)，能同时看到球和地面投影。
//  验收：
//    * 移动 lightX，地面阴影随之左右移动；
//    * 把遮挡球移到光源后方，地面点恢复受光（由单元测试直接查询）。
// ---------------------------------------------------------------------------
inline SceneSetup makeShadowScene(float lightX = -3.5f) {
  SceneSetup setup;
  Scene &scene = setup.scene;
  scene.name = "step4-shadow";
  scene.background = glm::vec3(0.012f, 0.016f, 0.025f);

  // 地面：两个三角形，法线 +Y。
  const int groundMat = scene.addMaterial(
      makeLambert(glm::vec3(0.42f, 0.44f, 0.46f), "ground"));
  const float g = 10.0f;
  scene.addQuad(glm::vec3(-g, 0.0f, -g), glm::vec3(-g, 0.0f, g),
                glm::vec3(g, 0.0f, g), glm::vec3(g, 0.0f, -g), groundMat);

  // 球：略高于地面，半径 1.1，底部刚好接触地面。
  const int sphereMat = scene.addMaterial(
      makeLambert(glm::vec3(0.68f, 0.32f, 0.22f), "clay-ball"));
  scene.addSphere(glm::vec3(0.0f, 1.1f, 0.0f), 1.1f, sphereMat);

  // 点光源。
  PointLight light;
  light.position = glm::vec3(lightX, 5.0f, 3.0f);
  light.intensity = glm::vec3(120.0f);
  scene.pointLights.push_back(light);

  scene.ambientEnabled = true;
  scene.ambientColor = glm::vec3(0.01f);

  setup.camera = Camera::lookAt(glm::vec3(0.0f, 2.6f, 7.0f),
                                glm::vec3(0.0f, 0.9f, 0.0f), 40.0f);
  return setup;
}

// ---------------------------------------------------------------------------
//  步骤 5：镜面反射 + 画外自发光灯块
// ---------------------------------------------------------------------------
//  构图：
//    * 镜面在 z=0.5，朝 +Z，尺寸 4.4×3.6，中心 (0,1.6,0.5)；
//    * 相机 (0,1.6,5.2) 正对镜面，垂直视场 40°；
//    * 自发光航标灯在 (lampX,1.6,lampZ)，默认 (-2.5,1.6,3.5)：
//        - 它在相机画面的水平视场之外（相机在 z=5.2，灯在 z=3.5，
//          横向半宽约 1.1，而灯 x=-2.5），所以直视画面找不到它；
//        - 它正好落在镜面反射光路上，所以镜中能看到。
//    * 灯旁放一个点光源，给镜框/周围一点照明；灯本身是 Emissive。
//
//  移动 lampX：镜中亮斑会向相反方向移动（平面镜成像规律）。
//  关闭 settings.enableMirror 时镜面变成暗面，用于对照“镜中才有灯”。
// ---------------------------------------------------------------------------
inline SceneSetup makeMirrorScene(float lampX = -3.4f, float lampZ = 3.5f,
                                  float lampY = 1.6f) {
  SceneSetup setup;
  Scene &scene = setup.scene;
  scene.name = "step5-mirror";
  scene.background = glm::vec3(0.010f, 0.014f, 0.022f);

  // 后墙：给镜框外一点深蓝色环境，避免画面四周纯黑。
  const int wallMat = scene.addMaterial(
      makeLambert(glm::vec3(0.045f, 0.075f, 0.13f), "back-wall"));
  scene.addQuad(glm::vec3(-12.0f, -1.0f, -1.2f),
                glm::vec3(12.0f, -1.0f, -1.2f),
                glm::vec3(12.0f, 9.0f, -1.2f),
                glm::vec3(-12.0f, 9.0f, -1.2f), wallMat);

  // 镜面：法线 +Z 的竖直四边形。
  const glm::vec3 mirrorCenter(0.0f, 1.6f, 0.5f);
  const float halfW = 2.6f;
  const float halfH = 1.7f;
  const int mirrorMat = scene.addMaterial(
      makeMirror(glm::vec3(0.94f, 0.97f, 1.0f), "plane-mirror"));
  scene.addQuad(
      mirrorCenter + glm::vec3(-halfW, -halfH, 0.0f),
      mirrorCenter + glm::vec3(halfW, -halfH, 0.0f),
      mirrorCenter + glm::vec3(halfW, halfH, 0.0f),
      mirrorCenter + glm::vec3(-halfW, halfH, 0.0f), mirrorMat);

  // 镜框：四根暗金色细条（用四个薄平行四边形近似），突出镜面边界。
  const int frameMat = scene.addMaterial(
      makeLambert(glm::vec3(0.42f, 0.30f, 0.12f), "mirror-frame"));
  const float t = 0.07f;
  const float zf = 0.52f;
  // 下、上、左、右四条。
  scene.addQuad(glm::vec3(-halfW - t, 1.6f - halfH - t, zf),
                glm::vec3(halfW + t, 1.6f - halfH - t, zf),
                glm::vec3(halfW + t, 1.6f - halfH, zf),
                glm::vec3(-halfW - t, 1.6f - halfH, zf), frameMat);
  scene.addQuad(glm::vec3(-halfW - t, 1.6f + halfH, zf),
                glm::vec3(halfW + t, 1.6f + halfH, zf),
                glm::vec3(halfW + t, 1.6f + halfH + t, zf),
                glm::vec3(-halfW - t, 1.6f + halfH + t, zf), frameMat);
  scene.addQuad(glm::vec3(-halfW - t, 1.6f - halfH, zf),
                glm::vec3(-halfW, 1.6f - halfH, zf),
                glm::vec3(-halfW, 1.6f + halfH, zf),
                glm::vec3(-halfW - t, 1.6f + halfH, zf), frameMat);
  scene.addQuad(glm::vec3(halfW, 1.6f - halfH, zf),
                glm::vec3(halfW + t, 1.6f - halfH, zf),
                glm::vec3(halfW + t, 1.6f + halfH, zf),
                glm::vec3(halfW, 1.6f + halfH, zf), frameMat);

  // 画外航标灯：自发光球 + 深色灯芯支架（支架放在灯下方）。
  const int lampMat = scene.addMaterial(
      makeEmissive(glm::vec3(6.0f, 3.0f, 0.9f), "beacon-lamp"));
  scene.addSphere(glm::vec3(lampX, lampY, lampZ), 0.20f, lampMat);

  const int standMat = scene.addMaterial(
      makeLambert(glm::vec3(0.06f, 0.07f, 0.09f), "lamp-stand"));
  scene.addQuad(glm::vec3(lampX - 0.04f, 0.0f, lampZ),
                glm::vec3(lampX + 0.04f, 0.0f, lampZ),
                glm::vec3(lampX + 0.04f, lampY, lampZ),
                glm::vec3(lampX - 0.04f, lampY, lampZ), standMat);

  // 灯旁补光：让镜框/后墙有可见的暖色高光，但不至于盖过灯本身。
  PointLight light;
  light.position = glm::vec3(lampX, lampY + 1.2f, lampZ);
  light.intensity = glm::vec3(18.0f);
  scene.pointLights.push_back(light);

  scene.ambientEnabled = true;
  scene.ambientColor = glm::vec3(0.01f);

  setup.camera = Camera::lookAt(glm::vec3(0.0f, 1.6f, 8.0f),
                                glm::vec3(0.0f, 1.6f, 0.5f), 40.0f);
  return setup;
}

// ---------------------------------------------------------------------------
//  步骤 6：实心玻璃折射
// ---------------------------------------------------------------------------
//  构图：
//    * 背板 z=-2.5，10×6，棋格（青色/深蓝），格子世界尺寸 1×1；
//    * 玻璃球心 (0.2,1.4,0)、半径 1.0，材质 Dielectric(ior)；
//    * 相机 (0.2,1.5,4.5) 看向球心，垂直视场 45°；
//    * 点光源 (-3,4,3) 照亮背板；环境 0.1 保证阴影区也能看到图案。
//  ior=1.0：两侧相同 → 直透，球几乎不可见；
//  ior=1.5：背板棋格在球内明显弯曲。
// ---------------------------------------------------------------------------
inline SceneSetup makeGlassScene(float ior = 1.5f) {
  SceneSetup setup;
  Scene &scene = setup.scene;
  scene.name = "step6-glass";
  scene.background = glm::vec3(0.01f, 0.015f, 0.028f);

  // 背板棋格。格子密度高于第 3 步，折射弯曲在球内更容易辨认。
  const int checkerTex = scene.addTexture(makeCheckerTexture(
      glm::vec3(0.62f, 0.86f, 0.90f), glm::vec3(0.025f, 0.07f, 0.17f),
      glm::vec2(40.0f, 24.0f)));
  Material backdropMat = makeLambert(glm::vec3(1.0f), "star-grid");
  backdropMat.albedoTexture = checkerTex;
  const int backdropId = scene.addMaterial(backdropMat);

  const float z = -2.5f;
  scene.addQuad(glm::vec3(-5.0f, -3.0f, z), glm::vec3(5.0f, -3.0f, z),
                glm::vec3(5.0f, 3.0f, z), glm::vec3(-5.0f, 3.0f, z),
                backdropId);

  // 背板上的金色“星线”标记：竖、横、斜三条细自发光条 + 一个星形。
  // 它们位于球的正后方，透过玻璃球时会被明显弯折；IOR=1.0 时则直通。
  const int lineMat = scene.addMaterial(
      makeEmissive(glm::vec3(3.0f, 2.1f, 0.45f), "marker-lines"));
  const float zLine = z + 0.03f;  // 略靠前，避免与背板共面 z-fighting
  const float lineHalf = 0.018f;

  // 竖直条：x=0.2，y∈[0.1,2.7]。
  scene.addQuad(glm::vec3(0.2f - lineHalf, 0.1f, zLine),
                glm::vec3(0.2f + lineHalf, 0.1f, zLine),
                glm::vec3(0.2f + lineHalf, 2.7f, zLine),
                glm::vec3(0.2f - lineHalf, 2.7f, zLine), lineMat);
  // 水平条：y=1.4，x∈[-1.6,2.0]。
  scene.addQuad(glm::vec3(-1.6f, 1.4f - lineHalf, zLine),
                glm::vec3(2.0f, 1.4f - lineHalf, zLine),
                glm::vec3(2.0f, 1.4f + lineHalf, zLine),
                glm::vec3(-1.6f, 1.4f + lineHalf, zLine), lineMat);
  // 斜条：(0.2,1.4) → (1.4,2.6)。
  {
    const glm::vec2 a(0.2f, 1.4f);
    const glm::vec2 b(1.4f, 2.6f);
    glm::vec2 d = b - a;
    d = d / glm::length(d);
    const glm::vec2 p(-d.y * lineHalf, d.x * lineHalf);
    const glm::vec2 p0 = a - p;
    const glm::vec2 p1 = b - p;
    const glm::vec2 p2 = b + p;
    const glm::vec2 p3 = a + p;
    scene.addQuad(glm::vec3(p0.x, p0.y, zLine), glm::vec3(p1.x, p1.y, zLine),
                  glm::vec3(p2.x, p2.y, zLine), glm::vec3(p3.x, p3.y, zLine),
                  lineMat);
  }
  // 四角星：两个细长三角形交叉（用两个薄四边形近似）。
  for (int i = 0; i < 2; ++i) {
    const float ang = (i == 0) ? 0.0f : kPi * 0.5f;
    const glm::vec2 dir(std::cos(ang), std::sin(ang));
    const glm::vec2 perp(-dir.y, dir.x);
    const glm::vec2 c(1.0f, 2.2f);
    const glm::vec2 q0 = c - dir * 0.22f;
    const glm::vec2 q1 = c + dir * 0.22f;
    const glm::vec2 w = perp * 0.025f;
    scene.addQuad(glm::vec3(q0.x - w.x, q0.y - w.y, zLine),
                  glm::vec3(q1.x - w.x, q1.y - w.y, zLine),
                  glm::vec3(q1.x + w.x, q1.y + w.y, zLine),
                  glm::vec3(q0.x + w.x, q0.y + w.y, zLine), lineMat);
  }

  // 玻璃球。
  const int glassId =
      scene.addMaterial(makeDielectric(ior, "glass-sphere"));
  scene.addSphere(glm::vec3(0.2f, 1.4f, 0.0f), 1.0f, glassId);

  // 点光 + 环境。
  PointLight light;
  light.position = glm::vec3(-3.0f, 4.0f, 3.0f);
  light.intensity = glm::vec3(60.0f);
  scene.pointLights.push_back(light);

  scene.ambientEnabled = true;
  scene.ambientColor = glm::vec3(0.12f);

  // 玻璃球以二值遮挡会投下一大片硬阴影，干扰“球内星线弯折”的观察；
  // 本场景默认关闭阴影，只保留直接光/环境。命令行 --shadows 1 可覆盖。
  setup.enableShadows = false;

  setup.camera = Camera::lookAt(glm::vec3(0.2f, 1.5f, 4.5f),
                                glm::vec3(0.2f, 1.4f, 0.0f), 45.0f);
  return setup;
}

// ---------------------------------------------------------------------------
//  步骤 13/14：透射阴影隔离实验
// ---------------------------------------------------------------------------
//  构图：
//    * 白色漫反射平面 y=0（4×4 格大小），承接球的透射影；
//    * 无色/有色实心玻璃球心 (0,1.05,0)、半径 0.75；
//    * 一盏点光源 (2.4,3.4,2.2)，开启阴影；
//    * 相机 (0.4,2.45,4.7) 看向球心，垂直视场 36°。
//  includeSphere=false 时真正不把球加入 Scene，用作“移除几何体”的对照；
//  不能只关 enableGlass。ior=1 且 sigmaA=0 时，阴影透射率恒为 1。
// ---------------------------------------------------------------------------
inline SceneSetup makeTransmissionShadowScene(
    float ior = 1.5f, bool includeSphere = true,
    const glm::vec3 &sigmaA = glm::vec3(0.0f)) {
  SceneSetup setup;
  Scene &scene = setup.scene;
  scene.name = includeSphere ? "step13-transmission-shadow"
                             : "step13-transmission-shadow-no-sphere";
  scene.background = glm::vec3(0.004f, 0.006f, 0.010f);

  // 白色平面：法线 +Y（绕序与步骤 4 地面一致）。
  const int planeMat = scene.addMaterial(
      makeLambert(glm::vec3(0.84f, 0.84f, 0.82f), "white-table"));
  const float half = 4.2f;
  scene.addQuad(glm::vec3(-half, 0.0f, -half),
                glm::vec3(-half, 0.0f, half),
                glm::vec3(half, 0.0f, half),
                glm::vec3(half, 0.0f, -half), planeMat);

  // 玻璃球：真正按 includeSphere 决定是否加入图元数组。
  if (includeSphere) {
    const int glassMat = scene.addMaterial(
        makeDielectric(ior, "glass-sphere", sigmaA));
    scene.addSphere(glm::vec3(0.0f, 1.05f, 0.0f), 0.75f, glassMat);
  }

  // 点光：把球影投到左后方，便于同时看到球和影子。
  PointLight light;
  light.position = glm::vec3(2.4f, 3.4f, 2.2f);
  light.intensity = glm::vec3(70.0f);
  scene.pointLights.push_back(light);

  // 不加环境光，阴影里只留下透射的直射光，便于数值比较。
  scene.ambientEnabled = false;
  setup.enableShadows = true;

  setup.camera = Camera::lookAt(glm::vec3(0.4f, 2.45f, 4.7f),
                                glm::vec3(0.0f, 1.05f, 0.0f), 36.0f);
  return setup;
}

// ---------------------------------------------------------------------------
//  步骤 9：GGX 金属铜环
// ---------------------------------------------------------------------------
//  黄铜圆环（三角网格）放在深色背板前，点光源从左上前方照来。
//  同一机位改变 roughness：
//      0.12 —— 高光窄而集中；
//      0.35 —— 中等；
//      0.65 —— 宽而柔。
//  材质使用 makeMetal(kBrassF0, roughness)，直接光由 evalDirectBRDF 的
//  D·G·F/(4NdotV·NdotL) 计算。
// ---------------------------------------------------------------------------
inline SceneSetup makeMetalScene(float roughness, bool legacyBrass = false) {
  SceneSetup setup;
  Scene &scene = setup.scene;
  scene.name = legacyBrass ? "step15-metal-legacy" : "step9-metal";
  scene.background = glm::vec3(0.008f, 0.012f, 0.022f);

  // 背板：低亮度深蓝，突出铜环高光。
  const int backdropMat = scene.addMaterial(
      makeLambert(glm::vec3(0.035f, 0.055f, 0.095f), "metal-backdrop"));
  scene.addQuad(glm::vec3(-6.0f, -2.0f, -2.8f),
                glm::vec3(6.0f, -2.0f, -2.8f),
                glm::vec3(6.0f, 5.0f, -2.8f),
                glm::vec3(-6.0f, 5.0f, -2.8f), backdropMat);

  // 黄铜圆环：R=1.0、r=0.18，绕 X 轴倾斜 -18°，让高光落在正面可见的位置。
  const TriangleMesh torus = makeTorusMesh(1.0f, 0.18f, 160, 56);
  Material brass = makeMetal(kBrassF0, roughness, "brass-ring");
  if (legacyBrass) {
    // 步骤 15 的旧参数对照：步骤 12 星图室曾用 metallic=0、
    // specularScale=0.12 的黄铜环。保留它用于同色同灯比较。
    brass.metallic = 0.0f;
    brass.specularScale = 0.12f;
  }
  const int brassMat = scene.addMaterial(brass);
  glm::mat4 model(1.0f);
  model = glm::translate(model, glm::vec3(0.0f, 1.35f, 0.0f));
  model = glm::rotate(model, glm::radians(-18.0f), glm::vec3(1.0f, 0.0f, 0.0f));
  addMeshToScene(scene, torus, model, brassMat, true);

  // 主光：暖色点光源，强度较高以便看到清晰的 GGX 高光。
  PointLight light;
  light.position = glm::vec3(-2.5f, 3.6f, 4.2f);
  light.intensity = glm::vec3(220.0f, 195.0f, 160.0f);
  scene.pointLights.push_back(light);

  scene.ambientEnabled = true;
  scene.ambientColor = glm::vec3(0.008f);

  // 本步只观察 GGX 直接光；关闭阴影，避免背板上巨大的圆环投影干扰高光比较。
  setup.enableShadows = false;

  setup.camera = Camera::lookAt(glm::vec3(0.0f, 1.35f, 5.3f),
                                glm::vec3(0.0f, 1.35f, 0.0f), 40.0f);
  return setup;
}

// ---------------------------------------------------------------------------
//  步骤 11：矩形面光源 + 软阴影
// ---------------------------------------------------------------------------
//  场景：
//    * 地面 y=0（14×14）、背墙 z=-4；
//    * 黄铜圆环（R=1.0、r=0.16）立在支架上，中心 (0,1.45,0)；
//    * 支架：小底座 + 细立柱，接触处用于观察“接触处仍较锐”；
//    * 矩形主灯：中心 (-2.7,4.5,2.5)，初始 2.5×2.5，法线朝下；
//    * 同位置点光源供第 4 步对照，强度与面灯总功率一致（500）。
//
//  总功率：
//      Le = color · power / A。改变灯面尺寸时调用 setTotalPower 保持
//      Le·A 不变，因此“把灯面变宽”只改变半影，不改变总亮度。
// ---------------------------------------------------------------------------
inline SceneSetup makeAreaScene(float roughness = 0.35f) {
  SceneSetup setup;
  Scene &scene = setup.scene;
  scene.name = "step11-area";
  scene.background = glm::vec3(0.008f, 0.012f, 0.022f);

  // 地面。
  const int floorMat = scene.addMaterial(
      makeLambert(glm::vec3(0.34f, 0.36f, 0.39f), "area-floor"));
  scene.addQuad(glm::vec3(-7.0f, 0.0f, -7.0f), glm::vec3(-7.0f, 0.0f, 7.0f),
                glm::vec3(7.0f, 0.0f, 7.0f), glm::vec3(7.0f, 0.0f, -7.0f),
                floorMat);

  // 背墙。
  const int wallMat = scene.addMaterial(
      makeLambert(glm::vec3(0.030f, 0.050f, 0.090f), "area-wall"));
  scene.addQuad(glm::vec3(-7.0f, 0.0f, -4.0f), glm::vec3(7.0f, 0.0f, -4.0f),
                glm::vec3(7.0f, 7.0f, -4.0f), glm::vec3(-7.0f, 7.0f, -4.0f),
                wallMat);

  // 黄铜环。
  const TriangleMesh torus = makeTorusMesh(1.0f, 0.16f, 160, 56);
  const int brassMat =
      scene.addMaterial(makeMetal(kBrassF0, roughness, "area-brass"));
  glm::mat4 model(1.0f);
  model = glm::translate(model, glm::vec3(0.0f, 1.45f, 0.0f));
  model = glm::rotate(model, glm::radians(-18.0f), glm::vec3(1.0f, 0.0f, 0.0f));
  addMeshToScene(scene, torus, model, brassMat, true);

  // 支架：深色金属底座 + 细立柱（顶到圆环外缘底部）。
  const int standMat = scene.addMaterial(
      makeMetal(glm::vec3(0.32f, 0.24f, 0.12f), 0.42f, "area-stand"));
  scene.addBox(glm::vec3(-0.35f, 0.0f, -0.35f),
               glm::vec3(0.35f, 0.07f, 0.35f), standMat);
  scene.addBox(glm::vec3(-0.045f, 0.07f, -0.045f),
               glm::vec3(0.045f, 0.31f, 0.045f), standMat);

  // 矩形主灯：中心 (-2.7,4.5,2.5)，2.5×2.5，法线 -Y。
  const glm::vec3 lightCenter(-2.7f, 4.5f, 2.5f);
  scene.areaLight.corner =
      lightCenter - 0.5f * (glm::vec3(2.5f, 0.0f, 0.0f) +
                            glm::vec3(0.0f, 0.0f, 2.5f));
  scene.areaLight.edgeU = glm::vec3(2.5f, 0.0f, 0.0f);
  scene.areaLight.edgeV = glm::vec3(0.0f, 0.0f, 2.5f);
  scene.areaLightColor = glm::vec3(1.0f, 0.88f, 0.72f);
  scene.areaLightPower = 500.0f;
  scene.areaLight.enabled = true;
  scene.areaLight.setTotalPower(scene.areaLightPower, scene.areaLightColor);
  scene.useAreaLight = true;

  // 同位置点光源，用于步骤 4 的对照。
  PointLight point;
  point.position = lightCenter;
  point.intensity = scene.areaLightColor * scene.areaLightPower;
  scene.pointLights.push_back(point);
  scene.mainPointLightIndex =
      static_cast<int>(scene.pointLights.size()) - 1;

  scene.ambientEnabled = true;
  scene.ambientColor = glm::vec3(0.01f);

  setup.camera = Camera::lookAt(glm::vec3(0.0f, 2.6f, 7.5f),
                                glm::vec3(0.0f, 1.0f, 0.0f), 40.0f);
  return setup;
}

// ---------------------------------------------------------------------------
//  步骤 8：HDR 环境反射球
// ---------------------------------------------------------------------------
//  一个镜面球（半径 1.5）悬在空场景中，没有真实光源；所有颜色来自
//  镜面反射查询到的 HDR 环境 + 未命中射线的背景环境。旋转环境图时，
//  球面上的亮区会跟着转，而真实灯具的倒影仍由几何决定（第 12 步场景）。
//  main 通过 --env 加载 HDR，并设置 scene.hasEnvironment=true。
// ---------------------------------------------------------------------------
inline SceneSetup makeEnvSphereScene() {
  SceneSetup setup;
  Scene &scene = setup.scene;
  scene.name = "step8-env-sphere";
  scene.background = glm::vec3(0.0f);

  const int mirrorMat = scene.addMaterial(
      makeMirror(glm::vec3(1.0f), "env-mirror-sphere"));
  scene.addSphere(glm::vec3(0.0f), 1.5f, mirrorMat);

  setup.camera = Camera::lookAt(glm::vec3(0.0f, 0.0f, 5.0f),
                                glm::vec3(0.0f, 0.0f, 0.0f), 45.0f);
  return setup;
}

// ---------------------------------------------------------------------------
//  步骤 7：Hand-1 手的规则阵列（1 / 4 / 16 只）
// ---------------------------------------------------------------------------
//  用途：BVH 规模实验。同一份 17,448 三角形的静态手，复制到 2×2 / 4×4
//  网格中，分别得到 17,448 / 69,792 / 279,168 个三角形。
//  * 1 只：尺寸 2.4，相机距离 5.5；
//  * 4 只：2×2，间距 2.2，尺寸 1.8，相机距离 8；
//  * 16 只：4×4，间距 1.1，尺寸 1.0，相机距离 9。
//  所有副本共用同一份 CPU 网格，只是模型矩阵不同；这保证暴力与 BVH
//  面对的是完全相同的几何。
// ---------------------------------------------------------------------------
inline SceneSetup makeHandArrayScene(const TriangleMesh &mesh, int hands) {
  SceneSetup setup;
  Scene &scene = setup.scene;

  const int count = (hands >= 16) ? 16 : ((hands >= 4) ? 4 : 1);
  scene.name = "handarray-" + std::to_string(count);
  scene.background = glm::vec3(0.012f, 0.016f, 0.025f);

  const int handMat = scene.addMaterial(
      makeLambert(glm::vec3(0.62f, 0.66f, 0.70f), "hand-array"));

  if (count == 1) {
    const glm::vec3 c(0.0f, 1.2f, 0.0f);
    addMeshToScene(scene, mesh, makeFitTransform(mesh, c, 2.4f), handMat,
                   true);
    setup.camera = Camera::lookAt(glm::vec3(0.0f, 1.2f, 5.5f),
                                  glm::vec3(0.0f, 1.2f, 0.0f), 45.0f);
  } else if (count == 4) {
    const float offsets[2] = {-1.1f, 1.1f};
    for (float dx : offsets) {
      for (float dy : offsets) {
        const glm::vec3 c(dx, 1.6f + dy, 0.0f);
        addMeshToScene(scene, mesh, makeFitTransform(mesh, c, 1.8f), handMat,
                       true);
      }
    }
    setup.camera = Camera::lookAt(glm::vec3(0.0f, 1.6f, 8.0f),
                                  glm::vec3(0.0f, 1.6f, 0.0f), 45.0f);
  } else {
    const float offsets[4] = {-1.65f, -0.55f, 0.55f, 1.65f};
    for (float dx : offsets) {
      for (float dy : offsets) {
        const glm::vec3 c(dx, 2.0f + dy, 0.0f);
        addMeshToScene(scene, mesh, makeFitTransform(mesh, c, 1.0f), handMat,
                       true);
      }
    }
    setup.camera = Camera::lookAt(glm::vec3(0.0f, 2.0f, 9.0f),
                                  glm::vec3(0.0f, 2.0f, 0.0f), 50.0f);
  }

  PointLight light;
  light.position = glm::vec3(4.0f, 6.0f, 6.0f);
  light.intensity = glm::vec3(300.0f);
  scene.pointLights.push_back(light);

  scene.ambientEnabled = true;
  scene.ambientColor = glm::vec3(0.05f);
  return setup;
}

}  // namespace rt
