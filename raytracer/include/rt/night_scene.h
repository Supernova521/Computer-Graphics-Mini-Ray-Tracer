// ============================================================================
//  rt/night_scene.h  —— 夜航星图室主场景（步骤 12）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  把前面所有模块拼成一个完整场景：
//    * 深灰石台 + 前缘黄铜镶边；
//    * 深蓝背墙 + 竖向壁板；
//    * 星图背板（程序化纹理 + 黄铜画框）；
//    * 解析玻璃球 + 两圈黄铜环（三角网格）+ 底座；
//    * 左侧圆形立镜（法线按相机/航标灯平分）+ 支架；
//    * 画外航标灯（自发光灯芯 + 深色栏杆 + 灯柱）；
//    * 暖色矩形主灯 + 冷色弱补光；HDR 环境由 main 加载。
//
//  坐标依据方案：
//    相机 (0.1,2.0,6.25) → 目标 (0,1.14,−0.05)，垂直视场 31°；
//    玻璃球 (0.62,1.22,0.10)、半径 0.78；
//    星图 z=−2.60、宽 3.86、高 2.62；
//    立镜 M=(−1.55,1.12,−0.02)、半径 0.67；
//    航标灯 B=(−3.55,1.66,2.56)；
//    主灯约 (−2.7,4.5,3.0)。
// ============================================================================

#pragma once

#include "rt/camera.h"
#include "rt/core.h"
#include "rt/light.h"
#include "rt/mesh.h"
#include "rt/scene.h"
#include "rt/scenes.h"
#include "rt/starchart.h"
#include "rt/texture.h"

#include <glm/gtc/matrix_transform.hpp>

#include <string>
#include <vector>

namespace rt {

// 由“镜面法线要同时平分 C 与 B”求朝向矩阵：
// 本地 +Z → n，本地 +Y → 尽量接近世界 +Y，本地 +X = right。
inline glm::mat4 basisFromNormal(const glm::vec3 &position,
                                 const glm::vec3 &normal) {
  const glm::vec3 n = safeNormalize(normal);
  glm::vec3 upRef(0.0f, 1.0f, 0.0f);
  if (std::fabs(glm::dot(n, upRef)) > 0.999f) {
    upRef = glm::vec3(0.0f, 0.0f, 1.0f);
  }
  const glm::vec3 right = safeNormalize(glm::cross(upRef, n));
  const glm::vec3 up = safeNormalize(glm::cross(n, right));

  glm::mat4 model(1.0f);
  model[0] = glm::vec4(right, 0.0f);
  model[1] = glm::vec4(up, 0.0f);
  model[2] = glm::vec4(n, 0.0f);
  model[3] = glm::vec4(position, 1.0f);
  return model;
}

// ---------------------------------------------------------------------------
//  步骤 15：黄铜部件粗糙度（外环 / 内环 / 底座 / 镜框）
// ---------------------------------------------------------------------------
//  各部件共享 kBrassF0，但按可见部位分别设定粗糙度：
//    * 内环靠近球体，保持略光滑以保留清晰亮边；
//    * 外环取中间值，高光有宽度但不糊成一片；
//    * 底座接触桌面，使用最粗糙的一档，减少大片镜面高光；
//    * 镜框较细，取中等偏光滑，保持轮廓。
struct NightBrassRoughness {
  float outerRing = 0.30f;
  float innerRing = 0.12f;
  float base = 0.55f;
  float mirrorFrame = 0.30f;
};

// ---------------------------------------------------------------------------
//  步骤 16：星图室灯光组合预设
// ---------------------------------------------------------------------------
//  位置、尺寸、主灯强度、补光强度和环境强度只在这里定义一次；离线 CLI 和
//  展台都从这里取最终灯光参数。灯光组合名称：
//    final       —— 主灯 + 冷色补光 + 航标辅助光 + 相机背后冷光（最终）
//    main        —— 仅主灯（主灯可用 --area 切为面光或点光）
//    main-fill   —— 主灯 + 冷色补光
//    fill        —— 仅冷色补光
//    beacon      —— 仅航标灯辅助点光（放在灯罩外部，不被灯芯自遮挡）
//    back        —— 仅相机背后的冷色补光
struct NightLightingPreset {
  std::string name = "final";
  bool mainEnabled = true;
  bool fillEnabled = true;
  bool beaconFillEnabled = true;
  bool backFillEnabled = true;

  glm::vec3 mainCenter{-2.7f, 4.5f, 3.0f};
  glm::vec2 mainSize{2.2f, 1.6f};
  float mainPower = 600.0f;
  glm::vec3 mainColor{1.0f, 0.86f, 0.70f};

  // 冷色补光：右上方勾轮廓。
  glm::vec3 fillPosition{2.7f, 3.8f, 3.7f};
  glm::vec3 fillIntensity{6.5f, 11.0f, 18.0f};

  // 航标灯辅助光：放在灯罩/灯芯外部，避免阴影射线先打到自己。
  glm::vec3 beaconFillPosition{-3.10f, 1.80f, 2.95f};
  glm::vec3 beaconFillIntensity{2.2f, 1.0f, 0.28f};

  // 相机背后的冷色补光：照亮镜中航标灯杆背后的墙面。
  glm::vec3 backFillPosition{-6.2f, 3.0f, 5.0f};
  glm::vec3 backFillIntensity{4.0f, 8.0f, 14.0f};

  glm::vec3 ambientColor{0.018f, 0.014f, 0.008f};
  float environmentIntensity = 0.75f;
  float exposure = 1.0f;
};

inline std::vector<std::string> nightLightingPresetNames() {
  return {"final", "main", "main-fill", "fill", "beacon", "back"};
}

inline NightLightingPreset nightLightingPreset(const std::string &name) {
  NightLightingPreset p;
  p.name = name;
  if (name == "main") {
    p.fillEnabled = false;
    p.beaconFillEnabled = false;
    p.backFillEnabled = false;
  } else if (name == "main-fill") {
    p.beaconFillEnabled = false;
    p.backFillEnabled = false;
  } else if (name == "fill") {
    p.mainEnabled = false;
    p.beaconFillEnabled = false;
    p.backFillEnabled = false;
  } else if (name == "beacon") {
    p.mainEnabled = false;
    p.fillEnabled = false;
    p.backFillEnabled = false;
  } else if (name == "back") {
    p.mainEnabled = false;
    p.fillEnabled = false;
    p.beaconFillEnabled = false;
  } else {
    p.name = "final";
  }
  return p;
}

// ---------------------------------------------------------------------------
//  makeNightScene
// ---------------------------------------------------------------------------
inline SceneSetup makeNightScene(
    float ior = 1.5f, const NightBrassRoughness &brass = NightBrassRoughness(),
    const NightLightingPreset &lighting = NightLightingPreset(),
    const glm::vec3 &glassSigmaA = glm::vec3(0.0f)) {
  SceneSetup setup;
  Scene &scene = setup.scene;
  scene.name = "night-chart-room";
  scene.background = glm::vec3(0.005f, 0.008f, 0.016f);

  // -------------------------------------------------------------------------
  //  材质
  // -------------------------------------------------------------------------
  const int stoneMat = scene.addMaterial(
      makeLambert(glm::vec3(0.045f, 0.070f, 0.075f), "table-stone"));
  const int wallMat = scene.addMaterial(
      makeLambert(glm::vec3(0.035f, 0.060f, 0.095f), "back-wall"));
  const int slatMat = scene.addMaterial(
      makeLambert(glm::vec3(0.050f, 0.082f, 0.125f), "wall-slat"));
  // 相机背后的墙单独使用略亮的冷色材质，与主背墙区分，便于镜中背景读出。
  const int rearWallMat = scene.addMaterial(
      makeLambert(glm::vec3(0.055f, 0.085f, 0.145f), "camera-back-wall"));
  // 四类黄铜部件均使用纯金属 GGX（metallic=1, specularScale=1），
  // 不再用“伪漫反射 + 缩小镜面项”的旧参数。粗糙度分别从参数取。
  const int outerRingMat = scene.addMaterial(
      makeMetal(kBrassF0, brass.outerRing, "outer-ring-brass"));
  const int innerRingMat = scene.addMaterial(
      makeMetal(kBrassF0, brass.innerRing, "inner-ring-brass"));
  const int baseBrassMat = scene.addMaterial(
      makeMetal(kBrassF0, brass.base, "base-brass"));
  const int mirrorFrameMat = scene.addMaterial(
      makeMetal(kBrassF0, brass.mirrorFrame, "mirror-frame-brass"));
  const int darkMetal =
      scene.addMaterial(makeMetal(glm::vec3(0.10f, 0.09f, 0.08f), 0.42f,
                                 "dark-metal"));

  // -------------------------------------------------------------------------
  //  石台 + 前缘黄铜镶边
  // -------------------------------------------------------------------------
  scene.addBox(glm::vec3(-3.2f, -0.12f, -1.5f),
               glm::vec3(3.2f, 0.0f, 1.6f), stoneMat);
  scene.addBox(glm::vec3(-3.2f, -0.12f, 1.56f),
               glm::vec3(3.2f, -0.025f, 1.62f), baseBrassMat);

  // -------------------------------------------------------------------------
  //  背墙 + 竖向壁板
  // -------------------------------------------------------------------------
  scene.addQuad(glm::vec3(-5.0f, -0.15f, -2.72f),
                glm::vec3(5.0f, -0.15f, -2.72f),
                glm::vec3(5.0f, 4.8f, -2.72f),
                glm::vec3(-5.0f, 4.8f, -2.72f), wallMat);
  for (int i = 0; i < 11; ++i) {
    const float x = -4.0f + 0.8f * static_cast<float>(i);
    scene.addBox(glm::vec3(x - 0.035f, -0.1f, -2.705f),
                 glm::vec3(x + 0.035f, 4.4f, -2.685f), slatMat);
  }

  // 相机身后的暗蓝墙：镜面反射时提供“房间”背景，而不是纯黑。
  // 面法线 −Z，主灯和背后的冷色补光从前方照亮它；相机朝 −Z 看，不会直接
  // 看到这面墙。几何宽度扩到 x∈[−9,9]：镜面看到的是相机背后很靠左的墙段，
  // 原先 10 单位宽的墙只覆盖其中一小条，导致镜中背景大面积纯黑。
  scene.addQuad(glm::vec3(9.0f, -1.0f, 6.5f),
                glm::vec3(-9.0f, -1.0f, 6.5f),
                glm::vec3(-9.0f, 7.0f, 6.5f),
                glm::vec3(9.0f, 7.0f, 6.5f), rearWallMat);

  // -------------------------------------------------------------------------
  //  星图背板
  // -------------------------------------------------------------------------
  const int chartTex = scene.addTexture(makeStarChartTexture(1024, 696));
  Material chartMat = makeLambert(glm::vec3(1.0f), "star-chart");
  chartMat.albedoTexture = chartTex;
  const int chartMatId = scene.addMaterial(chartMat);

  const float chartLeft = -1.08f;
  const float chartRight = 2.78f;
  const float chartBottom = 0.59f;
  const float chartTop = 3.21f;
  const float chartZ = -2.60f;

  scene.addQuad(glm::vec3(chartLeft, chartBottom, chartZ),
                glm::vec3(chartRight, chartBottom, chartZ),
                glm::vec3(chartRight, chartTop, chartZ),
                glm::vec3(chartLeft, chartTop, chartZ), chartMatId);

  // 黄铜画框：四条盒子。
  const float frameDepth0 = chartZ - 0.035f;
  const float frameDepth1 = chartZ + 0.035f;
  scene.addBox(glm::vec3(chartLeft - 0.06f, chartBottom - 0.06f, frameDepth0),
               glm::vec3(chartRight + 0.06f, chartBottom, frameDepth1),
               mirrorFrameMat);
  scene.addBox(glm::vec3(chartLeft - 0.06f, chartTop, frameDepth0),
               glm::vec3(chartRight + 0.06f, chartTop + 0.06f, frameDepth1),
               mirrorFrameMat);
  scene.addBox(glm::vec3(chartLeft - 0.06f, chartBottom, frameDepth0),
               glm::vec3(chartLeft, chartTop, frameDepth1), mirrorFrameMat);
  scene.addBox(glm::vec3(chartRight, chartBottom, frameDepth0),
               glm::vec3(chartRight + 0.06f, chartTop, frameDepth1),
               mirrorFrameMat);

  // -------------------------------------------------------------------------
  //  玻璃球 + 底座
  // -------------------------------------------------------------------------
  const glm::vec3 sphereCenter(0.62f, 1.22f, 0.10f);
  const float sphereRadius = 0.78f;
  const int glassMat = scene.addMaterial(
      makeDielectric(ior, "glass-sphere", glassSigmaA));
  scene.addSphere(sphereCenter, sphereRadius, glassMat);

  const TriangleMesh baseCylinder = makeCylinderMesh(0.26f, 0.10f, 64);
  const TriangleMesh stemCylinder = makeCylinderMesh(0.16f, 0.34f, 64);
  const TriangleMesh cupCylinder = makeCylinderMesh(0.22f, 0.045f, 64);
  const TriangleMesh baseTorus = makeTorusMesh(0.26f, 0.022f, 96, 24);

  addMeshToScene(scene, baseCylinder,
                       glm::translate(glm::mat4(1.0f),
                                      glm::vec3(sphereCenter.x, 0.0f,
                                                sphereCenter.z)),
                       baseBrassMat, true);
  addMeshToScene(scene, stemCylinder,
                       glm::translate(glm::mat4(1.0f),
                                      glm::vec3(sphereCenter.x, 0.10f,
                                                sphereCenter.z)),
                       baseBrassMat, true);
  addMeshToScene(scene, cupCylinder,
                       glm::translate(glm::mat4(1.0f),
                                      glm::vec3(sphereCenter.x, 0.44f,
                                                sphereCenter.z)),
                       baseBrassMat, true);
  addMeshToScene(
      scene, baseTorus,
      glm::translate(glm::mat4(1.0f),
                     glm::vec3(sphereCenter.x, 0.40f, sphereCenter.z)),
      baseBrassMat, true);

  // -------------------------------------------------------------------------
  //  两圈黄铜环
  // -------------------------------------------------------------------------
  const TriangleMesh ringA = makeTorusMesh(1.03f, 0.035f, 192, 28);
  const TriangleMesh ringB = makeTorusMesh(0.87f, 0.030f, 192, 28);

  glm::mat4 ringAModel = glm::translate(glm::mat4(1.0f), sphereCenter);
  ringAModel = glm::rotate(ringAModel, glm::radians(-12.0f),
                           glm::vec3(1.0f, 0.0f, 0.0f));
  ringAModel = glm::rotate(ringAModel, glm::radians(8.0f),
                           glm::vec3(0.0f, 1.0f, 0.0f));
  addMeshToScene(scene, ringA, ringAModel, outerRingMat, true);

  glm::mat4 ringBModel = glm::translate(glm::mat4(1.0f), sphereCenter);
  ringBModel = glm::rotate(ringBModel, glm::radians(68.0f),
                           glm::vec3(1.0f, 0.0f, 0.0f));
  ringBModel = glm::rotate(ringBModel, glm::radians(24.0f),
                           glm::vec3(0.0f, 1.0f, 0.0f));
  ringBModel = glm::rotate(ringBModel, glm::radians(-14.0f),
                           glm::vec3(0.0f, 0.0f, 1.0f));
  addMeshToScene(scene, ringB, ringBModel, innerRingMat, true);

  // -------------------------------------------------------------------------
  //  立镜：圆盘 + 黄铜框 + 支架
  // -------------------------------------------------------------------------
  const glm::vec3 cameraPos(0.1f, 2.0f, 6.25f);
  const glm::vec3 cameraTarget(0.0f, 1.14f, -0.05f);
  const glm::vec3 mirrorCenter(-1.55f, 1.12f, -0.02f);
  const float mirrorRadius = 0.67f;
  const glm::vec3 beaconPos(-3.55f, 1.66f, 2.56f);

  // 方案要求：镜面法线取 normalize(normalize(C−M) + normalize(B−M))，
  // 这样镜面中央对准画外航标灯。
  const glm::vec3 mirrorNormal =
      safeNormalize(safeNormalize(cameraPos - mirrorCenter) +
                    safeNormalize(beaconPos - mirrorCenter));

  const glm::mat4 mirrorBasis =
      basisFromNormal(mirrorCenter + mirrorNormal * 0.012f, mirrorNormal);

  const TriangleMesh mirrorDisk = makeDiskMesh(mirrorRadius, 128);
  const TriangleMesh mirrorFrame =
      makeTorusMesh(mirrorRadius + 0.025f, 0.035f, 160, 24);
  const int mirrorMat = scene.addMaterial(makeMirror(glm::vec3(1.0f)));

  addMeshToScene(scene, mirrorDisk, mirrorBasis, mirrorMat, true);
  addMeshToScene(scene, mirrorFrame,
                 glm::translate(glm::mat4(1.0f), mirrorNormal * 0.02f) *
                     mirrorBasis,
                 mirrorFrameMat, true);

  // 支架：从桌面到镜子最低点。
  const glm::vec3 mirrorUp = glm::vec3(mirrorBasis[1]);
  const float mirrorBottomY =
      mirrorCenter.y - mirrorUp.y * mirrorRadius;
  scene.addBox(glm::vec3(mirrorCenter.x - 0.045f, 0.0f, mirrorCenter.z - 0.045f),
               glm::vec3(mirrorCenter.x + 0.045f,
                         std::max(0.1f, mirrorBottomY),
                         mirrorCenter.z + 0.045f),
               baseBrassMat);
  const TriangleMesh mirrorBase = makeCylinderMesh(0.22f, 0.07f, 64);
  addMeshToScene(
      scene, mirrorBase,
      glm::translate(glm::mat4(1.0f),
                     glm::vec3(mirrorCenter.x, 0.0f, mirrorCenter.z)),
      baseBrassMat, true);

  // -------------------------------------------------------------------------
  //  画外航标灯
  // -------------------------------------------------------------------------
  const float lampBaseY = beaconPos.y - 0.30f;

  // 灯柱。
  scene.addBox(glm::vec3(beaconPos.x - 0.035f, 0.0f, beaconPos.z - 0.035f),
               glm::vec3(beaconPos.x + 0.035f, lampBaseY,
                         beaconPos.z + 0.035f),
               darkMetal);

  const TriangleMesh lampCore = makeCylinderMesh(0.160f, 0.52f, 48);
  const TriangleMesh lampBase = makeCylinderMesh(0.220f, 0.050f, 48);
  const TriangleMesh lampCap = makeCylinderMesh(0.220f, 0.040f, 48);
  const TriangleMesh lampRing = makeTorusMesh(0.200f, 0.014f, 64, 16);

  const int lampMat = scene.addMaterial(
      makeEmissive(glm::vec3(3.0f, 1.2f, 0.2f), "beacon-core"));

  addMeshToScene(
      scene, lampCore,
      glm::translate(glm::mat4(1.0f),
                     glm::vec3(beaconPos.x, beaconPos.y - 0.26f,
                               beaconPos.z)),
      lampMat, true);
  addMeshToScene(
      scene, lampBase,
      glm::translate(glm::mat4(1.0f),
                     glm::vec3(beaconPos.x, lampBaseY - 0.02f,
                               beaconPos.z)),
      darkMetal, true);
  addMeshToScene(
      scene, lampCap,
      glm::translate(glm::mat4(1.0f),
                     glm::vec3(beaconPos.x, beaconPos.y + 0.26f,
                               beaconPos.z)),
      darkMetal, true);

  // 上下两圈栏杆。
  glm::mat4 lampRingMat = glm::translate(
      glm::mat4(1.0f), glm::vec3(beaconPos.x, beaconPos.y + 0.27f,
                                 beaconPos.z));
  lampRingMat = glm::rotate(lampRingMat, glm::radians(90.0f),
                            glm::vec3(1, 0, 0));
  addMeshToScene(scene, lampRing, lampRingMat, darkMetal, true);
  lampRingMat = glm::translate(
      glm::mat4(1.0f), glm::vec3(beaconPos.x, beaconPos.y - 0.27f,
                                 beaconPos.z));
  lampRingMat = glm::rotate(lampRingMat, glm::radians(90.0f),
                            glm::vec3(1, 0, 0));
  addMeshToScene(scene, lampRing, lampRingMat, darkMetal, true);

  // 四根竖向栏杆（每 90° 一根）。
  for (int i = 0; i < 4; ++i) {
    const float a = kPi * 0.5f * static_cast<float>(i);
    const float bx = beaconPos.x + 0.200f * std::cos(a);
    const float bz = beaconPos.z + 0.200f * std::sin(a);
    scene.addBox(glm::vec3(bx - 0.012f, lampBaseY, bz - 0.012f),
                 glm::vec3(bx + 0.012f, beaconPos.y + 0.28f, bz + 0.012f),
                 darkMetal);
  }

  // -------------------------------------------------------------------------
  //  灯光
  // -------------------------------------------------------------------------
  // 主灯：默认矩形面光，位置/尺寸/强度来自共享预设。
  scene.areaLight.edgeU = glm::vec3(lighting.mainSize.x, 0.0f, 0.0f);
  scene.areaLight.edgeV = glm::vec3(0.0f, 0.0f, lighting.mainSize.y);
  scene.areaLight.corner = lighting.mainCenter -
                           0.5f * (scene.areaLight.edgeU + scene.areaLight.edgeV);
  scene.areaLightColor = lighting.mainColor;
  scene.areaLightPower = lighting.mainPower;
  // 只启用一种主灯：面光本体由调用者按 --area / 展台开关决定；此处先按
  // 预设记录“主灯是否参与”。--light-preset fill/beacon/back 关闭主灯。
  scene.areaLight.enabled = lighting.mainEnabled;
  scene.areaLight.setTotalPower(scene.areaLightPower, scene.areaLightColor);
  scene.useAreaLight = lighting.mainEnabled;
  scene.mainLightPresent = lighting.mainEnabled;

  // 同位置点光源：默认关闭；--area 0 时命令行/展台启用它，并关闭面光。
  PointLight mainPoint;
  mainPoint.position = lighting.mainCenter;
  mainPoint.intensity = scene.areaLightColor * scene.areaLightPower;
  mainPoint.enabled = false;
  scene.pointLights.push_back(mainPoint);
  scene.mainPointLightIndex =
      static_cast<int>(scene.pointLights.size()) - 1;

  // 冷色补光：右上方勾出轮廓。
  PointLight fill;
  fill.position = lighting.fillPosition;
  fill.intensity = lighting.fillIntensity;
  fill.enabled = lighting.fillEnabled;
  scene.pointLights.push_back(fill);
  scene.fillPointLightIndex = static_cast<int>(scene.pointLights.size()) - 1;

  // 航标灯辅助点光：移到灯罩/灯芯外部，仍按真实几何做遮挡查询。
  PointLight beaconFill;
  beaconFill.position = lighting.beaconFillPosition;
  beaconFill.intensity = lighting.beaconFillIntensity;
  beaconFill.enabled = lighting.beaconFillEnabled;
  scene.pointLights.push_back(beaconFill);
  scene.beaconFillPointLightIndex =
      static_cast<int>(scene.pointLights.size()) - 1;

  // 相机背后的冷色补光：专门照亮镜中灯杆背后的墙面。
  PointLight backFill;
  backFill.position = lighting.backFillPosition;
  backFill.intensity = lighting.backFillIntensity;
  backFill.enabled = lighting.backFillEnabled;
  scene.pointLights.push_back(backFill);
  scene.backFillPointLightIndex =
      static_cast<int>(scene.pointLights.size()) - 1;

  scene.ambientEnabled = true;
  scene.ambientColor = lighting.ambientColor;
  scene.environmentIntensity = lighting.environmentIntensity;
  setup.recommendedExposure = lighting.exposure;

  // -------------------------------------------------------------------------
  //  机位（方案指定，全部对照图共用）
  // -------------------------------------------------------------------------
  setup.camera =
      Camera::lookAt(cameraPos, cameraTarget, 31.0f);
  return setup;
}

}  // namespace rt
