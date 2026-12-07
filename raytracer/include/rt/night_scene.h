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
//  makeNightScene
// ---------------------------------------------------------------------------
inline SceneSetup makeNightScene(float ior = 1.5f,
                                 float ringRoughness = 0.30f) {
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
  const int brassMat =
      scene.addMaterial(makeMetal(kBrassF0, 0.30f, "brass"));
  const int brassPolished =
      scene.addMaterial(makeMetal(kBrassF0, 0.18f, "brass-polished"));
  const int darkMetal =
      scene.addMaterial(makeMetal(glm::vec3(0.10f, 0.09f, 0.08f), 0.42f,
                                 "dark-metal"));
  const int ringMat =
      scene.addMaterial(makeMetal(kBrassF0, ringRoughness, "ring-brass"));
  // 黄铜环：保留金色漫反射本体，镜面高光缩小为边缘亮边。
  // （第 9/11 步的纯 GGX 金属验证仍用 metallic=1、specularScale=1。）
  scene.materials[static_cast<size_t>(ringMat)].metallic = 0.0f;
  scene.materials[static_cast<size_t>(ringMat)].specularScale = 0.12f;

  // -------------------------------------------------------------------------
  //  石台 + 前缘黄铜镶边
  // -------------------------------------------------------------------------
  scene.addBox(glm::vec3(-3.2f, -0.12f, -1.5f),
               glm::vec3(3.2f, 0.0f, 1.6f), stoneMat);
  scene.addBox(glm::vec3(-3.2f, -0.12f, 1.56f),
               glm::vec3(3.2f, -0.025f, 1.62f), brassMat);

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
  // 面法线 −Z，面积光从前方照亮它；相机朝 −Z 看，不会直接看到这面墙。
  scene.addQuad(glm::vec3(5.0f, -1.0f, 6.5f),
                glm::vec3(-5.0f, -1.0f, 6.5f),
                glm::vec3(-5.0f, 5.0f, 6.5f),
                glm::vec3(5.0f, 5.0f, 6.5f), wallMat);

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
               brassPolished);
  scene.addBox(glm::vec3(chartLeft - 0.06f, chartTop, frameDepth0),
               glm::vec3(chartRight + 0.06f, chartTop + 0.06f, frameDepth1),
               brassPolished);
  scene.addBox(glm::vec3(chartLeft - 0.06f, chartBottom, frameDepth0),
               glm::vec3(chartLeft, chartTop, frameDepth1), brassPolished);
  scene.addBox(glm::vec3(chartRight, chartBottom, frameDepth0),
               glm::vec3(chartRight + 0.06f, chartTop, frameDepth1),
               brassPolished);

  // -------------------------------------------------------------------------
  //  玻璃球 + 底座
  // -------------------------------------------------------------------------
  const glm::vec3 sphereCenter(0.62f, 1.22f, 0.10f);
  const float sphereRadius = 0.78f;
  const int glassMat =
      scene.addMaterial(makeDielectric(ior, "glass-sphere"));
  scene.addSphere(sphereCenter, sphereRadius, glassMat);

  const TriangleMesh baseCylinder = makeCylinderMesh(0.26f, 0.10f, 64);
  const TriangleMesh stemCylinder = makeCylinderMesh(0.16f, 0.34f, 64);
  const TriangleMesh cupCylinder = makeCylinderMesh(0.22f, 0.045f, 64);
  const TriangleMesh baseTorus = makeTorusMesh(0.26f, 0.022f, 96, 24);

  addMeshToScene(scene, baseCylinder,
                       glm::translate(glm::mat4(1.0f),
                                      glm::vec3(sphereCenter.x, 0.0f,
                                                sphereCenter.z)),
                       brassMat, true);
  addMeshToScene(scene, stemCylinder,
                       glm::translate(glm::mat4(1.0f),
                                      glm::vec3(sphereCenter.x, 0.10f,
                                                sphereCenter.z)),
                       brassMat, true);
  addMeshToScene(scene, cupCylinder,
                       glm::translate(glm::mat4(1.0f),
                                      glm::vec3(sphereCenter.x, 0.44f,
                                                sphereCenter.z)),
                       brassPolished, true);
  addMeshToScene(
      scene, baseTorus,
      glm::translate(glm::mat4(1.0f),
                     glm::vec3(sphereCenter.x, 0.40f, sphereCenter.z)),
      brassMat, true);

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
  addMeshToScene(scene, ringA, ringAModel, ringMat, true);

  glm::mat4 ringBModel = glm::translate(glm::mat4(1.0f), sphereCenter);
  ringBModel = glm::rotate(ringBModel, glm::radians(68.0f),
                           glm::vec3(1.0f, 0.0f, 0.0f));
  ringBModel = glm::rotate(ringBModel, glm::radians(24.0f),
                           glm::vec3(0.0f, 1.0f, 0.0f));
  ringBModel = glm::rotate(ringBModel, glm::radians(-14.0f),
                           glm::vec3(0.0f, 0.0f, 1.0f));
  addMeshToScene(scene, ringB, ringBModel, ringMat, true);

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
                 brassPolished, true);

  // 支架：从桌面到镜子最低点。
  const glm::vec3 mirrorUp = glm::vec3(mirrorBasis[1]);
  const float mirrorBottomY =
      mirrorCenter.y - mirrorUp.y * mirrorRadius;
  scene.addBox(glm::vec3(mirrorCenter.x - 0.045f, 0.0f, mirrorCenter.z - 0.045f),
               glm::vec3(mirrorCenter.x + 0.045f,
                         std::max(0.1f, mirrorBottomY),
                         mirrorCenter.z + 0.045f),
               brassMat);
  const TriangleMesh mirrorBase = makeCylinderMesh(0.22f, 0.07f, 64);
  addMeshToScene(
      scene, mirrorBase,
      glm::translate(glm::mat4(1.0f),
                     glm::vec3(mirrorCenter.x, 0.0f, mirrorCenter.z)),
      brassMat, true);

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
  // 暖色主灯：矩形面光源，法线朝下，覆盖仪器与星图。
  const glm::vec3 mainLightCenter(-2.7f, 4.5f, 3.0f);
  scene.areaLight.edgeU = glm::vec3(2.2f, 0.0f, 0.0f);
  scene.areaLight.edgeV = glm::vec3(0.0f, 0.0f, 1.6f);
  scene.areaLight.corner =
      mainLightCenter - 0.5f * (scene.areaLight.edgeU + scene.areaLight.edgeV);
  scene.areaLightColor = glm::vec3(1.0f, 0.86f, 0.70f);
  scene.areaLightPower = 1100.0f;
  scene.areaLight.enabled = true;
  scene.areaLight.setTotalPower(scene.areaLightPower, scene.areaLightColor);
  scene.useAreaLight = true;

  // 同位置点光源：默认关闭；--area 0 时 main 会启用它，作为第 4 步的对照。
  PointLight mainPoint;
  mainPoint.position = mainLightCenter;
  mainPoint.intensity = scene.areaLightColor * scene.areaLightPower;
  mainPoint.enabled = false;
  scene.pointLights.push_back(mainPoint);
  scene.mainPointLightIndex =
      static_cast<int>(scene.pointLights.size()) - 1;

  // 冷色弱补光：右上方勾出轮廓。
  PointLight fill;
  fill.position = glm::vec3(2.7f, 3.8f, 3.7f);
  fill.intensity = glm::vec3(2.0f, 3.0f, 5.0f);
  scene.pointLights.push_back(fill);

  // 航标灯附近的小暖光：照亮笼架与镜框，让镜中灯具有细节。
  PointLight beaconFill;
  beaconFill.position = beaconPos;
  beaconFill.intensity = glm::vec3(0.8f, 0.4f, 0.10f);
  scene.pointLights.push_back(beaconFill);

  // 相机身后的冷色弱光：给镜面反射提供深蓝房间背景。
  PointLight backFill;
  backFill.position = glm::vec3(1.6f, 3.0f, 5.95f);
  backFill.intensity = glm::vec3(0.5f, 1.0f, 2.0f);
  scene.pointLights.push_back(backFill);

  scene.ambientEnabled = true;
  scene.ambientColor = glm::vec3(0.035f, 0.026f, 0.014f);

  // -------------------------------------------------------------------------
  //  机位（方案指定，全部对照图共用）
  // -------------------------------------------------------------------------
  setup.camera =
      Camera::lookAt(cameraPos, cameraTarget, 31.0f);
  return setup;
}

}  // namespace rt
