// ============================================================================
//  tests/rt_selftest.cpp  —— 数值/逻辑单元测试（步骤 1–16 共用）
// ============================================================================
//  运行方式：
//      build\rt_selftest.exe
//  返回码为失败用例数（0 表示全部通过）。
//
//  覆盖范围：
//  1. 相机：中心射线对准目标、旋转后方向改变、横竖画幅下球体像素半径一致；
//  2. 球：球心射线命中距离 = 半径、球外未命中、有效区间筛选、法线朝外；
//  3. 三角形：正面/背面命中、重心 UV 插值、共享边命中、退化三角形拒绝；
//  4. AABB：普通相交、平行轴、零厚度、起点在盒内、区间裁剪；
//  5. 采样：同种子可复现、不同维度/像素流独立、均匀性均值、半球 z≥0；
//  6. 阴影：点光平方反比、遮挡球在灯前/灯后；
//  7. 反射/折射：镜面公式、Snell、全反射、Fresnel F0、入/出球交点；
//  8. 递归终止：相对镜面、玻璃球内斜射的结果有限且非负；
//  9. 步骤 13–16：透射阴影、Beer–Lambert 吸收、黄铜 GGX 与灯光预设。
// ============================================================================

#include "rt/camera.h"
#include "rt/core.h"
#include "rt/geometry.h"
#include "rt/integrator.h"
#include "rt/night_scene.h"
#include "rt/progressive.h"
#include "rt/sampling.h"
#include "rt/scene.h"
#include "rt/scenes.h"

#include <cmath>
#include <cstdio>
#include <string>

namespace {

int g_failures = 0;
int g_checks = 0;

// 简单的检查宏：失败时打印文件/行号与表达式。
#define CHECK(cond)                                                      \
  do {                                                                   \
    ++g_checks;                                                          \
    if (!(cond)) {                                                       \
      ++g_failures;                                                      \
      std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);        \
    }                                                                    \
  } while (0)

// 浮点近似比较。
bool approx(float a, float b, float eps = 1e-5f) {
  return std::fabs(a - b) <= eps;
}

bool approxVec(const glm::vec3 &a, const glm::vec3 &b, float eps = 1e-4f) {
  return approx(a.x, b.x, eps) && approx(a.y, b.y, eps) &&
         approx(a.z, b.z, eps);
}

// ---------------------------------------------------------------------------
//  1. 相机测试
// ---------------------------------------------------------------------------
void testCamera() {
  // 中心像素的射线应沿 forward（相机位置指向目标）。
  rt::Camera cam = rt::Camera::lookAt(glm::vec3(0.0f, 1.0f, 4.0f),
                                      glm::vec3(0.0f, 0.0f, 0.0f), 50.0f);
  cam.setViewport(800, 450);
  rt::Ray center = cam.generateRay(399.5f, 224.5f, 0.5f, 0.5f);
  const glm::vec3 forward = rt::safeNormalize(cam.target - cam.position);
  CHECK(glm::dot(center.dir, forward) > 0.99999f);

  // 绕目标旋转后，中心方向应明显不同。
  rt::Camera rotated = rt::Camera::orbit(cam.target, 4.12f, 35.0f, 10.0f, 50.0f);
  rotated.setViewport(800, 450);
  rt::Ray center2 = rotated.generateRay(399.5f, 224.5f, 0.5f, 0.5f);
  CHECK(glm::dot(center.dir, center2.dir) < 0.99f);

  // 横竖两种画幅下，同一个球的像素半径应一致（不能因为 aspect 拉伸）。
  // 做法：在过图像中心的水平/竖直扫描线上寻找球体轮廓，比较像素半径。
  const float sphereRadius = 1.0f;
  const glm::vec3 sphereCenter(0.0f);
  const int resolutions[2][2] = {{800, 450}, {450, 800}};
  for (const auto &res : resolutions) {
    const int w = res[0];
    const int h = res[1];
    rt::Camera c = rt::Camera::lookAt(glm::vec3(0.0f, 0.0f, 6.0f),
                                      glm::vec3(0.0f), 50.0f);
    c.setViewport(w, h);

    // 水平扫描：固定 y=中心，找命中的最小/最大 x。
    int minX = w, maxX = -1;
    for (int x = 0; x < w; ++x) {
      const rt::Ray r = c.generateRay(static_cast<float>(x), h * 0.5f - 0.5f);
      rt::Hit hit;
      if (rt::intersectSphere(rt::SphereShape{sphereCenter, sphereRadius}, r,
                              0.0f, rt::kInfinity, hit)) {
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
      }
    }
    // 竖直扫描：固定 x=中心，找命中的最小/最大 y。
    int minY = h, maxY = -1;
    for (int y = 0; y < h; ++y) {
      const rt::Ray r = c.generateRay(w * 0.5f - 0.5f, static_cast<float>(y));
      rt::Hit hit;
      if (rt::intersectSphere(rt::SphereShape{sphereCenter, sphereRadius}, r,
                              0.0f, rt::kInfinity, hit)) {
        minY = std::min(minY, y);
        maxY = std::max(maxY, y);
      }
    }

    const float radiusX = 0.5f * static_cast<float>(maxX - minX);
    const float radiusY = 0.5f * static_cast<float>(maxY - minY);
    // 像素离散化允许 ±1 像素误差。
    CHECK(std::fabs(radiusX - radiusY) <= 1.0f);
    CHECK(radiusX > 10.0f);  // 防止扫描逻辑本身失败却“通过”
  }
}

// ---------------------------------------------------------------------------
//  2. 球体求交测试
// ---------------------------------------------------------------------------
void testSphere() {
  const rt::SphereShape sphere{glm::vec3(0.0f), 1.0f};

  rt::Hit invalidHit;
  CHECK(!rt::intersectSphere(sphere, rt::Ray(glm::vec3(0), glm::vec3(0)),
                             0.0f, rt::kInfinity, invalidHit));

  // 从球心向 +X 发射：命中距离应恰好等于半径。
  {
    const rt::Ray ray(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    rt::Hit hit;
    CHECK(rt::intersectSphere(sphere, ray, 0.0f, rt::kInfinity, hit));
    CHECK(hit.hit);
    CHECK(approx(hit.t, 1.0f, 1e-6f));
    CHECK(approx(hit.position.x, 1.0f, 1e-6f));
    // 从内部射出，法线朝外，射线方向与法线同向 → 背面。
    CHECK(!hit.frontFace);
    CHECK(approx(hit.geometricNormal.x, 1.0f, 1e-5f));
  }

  // 从球外射向球面：最近根 = 2（相机 (0,0,3)，半径 1）。
  {
    const rt::Ray ray(glm::vec3(0.0f, 0.0f, 3.0f),
                      glm::vec3(0.0f, 0.0f, -1.0f));
    rt::Hit hit;
    CHECK(rt::intersectSphere(sphere, ray, 0.0f, rt::kInfinity, hit));
    CHECK(approx(hit.t, 2.0f, 1e-5f));
    CHECK(hit.frontFace);
    CHECK(glm::dot(hit.geometricNormal, glm::vec3(0.0f, 0.0f, 1.0f)) > 0.999f);
  }

  // 从球旁射过：未命中。
  {
    const rt::Ray ray(glm::vec3(2.0f, 0.0f, 3.0f),
                      glm::vec3(0.0f, 0.0f, -1.0f));
    rt::Hit hit;
    CHECK(!rt::intersectSphere(sphere, ray, 0.0f, rt::kInfinity, hit));
  }

  // 有效区间：tMax 截断在球前，tMin 截断在球后，都应未命中。
  // 注意球有前后两个交点：从 z=3 向 -Z 看，近根 t=2、远根 t=4。
  // tMin=2.5 仍能命中远根（从球内看向球面），所以这里取 4.5 才是完全错过。
  {
    const rt::Ray ray(glm::vec3(0.0f, 0.0f, 3.0f),
                      glm::vec3(0.0f, 0.0f, -1.0f));
    rt::Hit hit;
    CHECK(!rt::intersectSphere(sphere, ray, 0.0f, 1.5f, hit));
    CHECK(!rt::intersectSphere(sphere, ray, 4.5f, rt::kInfinity, hit));
    CHECK(rt::intersectSphere(sphere, ray, 2.5f, rt::kInfinity, hit));
    CHECK(approx(hit.t, 4.0f, 1e-5f));
    CHECK(rt::intersectSphere(sphere, ray, 0.0f, 2.0f, hit));
  }
}

// ---------------------------------------------------------------------------
//  3. 三角形求交测试
// ---------------------------------------------------------------------------
void testTriangle() {
  // 直角三角形，顶点顺序 (0,0,0),(1,0,0),(0,1,0)，法线 +Z。
  const rt::TriangleShape tri{
      glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(1.0f, 0.0f, 0.0f),
      glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f),
      glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, 0.0f, 1.0f),
      glm::vec2(0.0f, 0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 1.0f),
      true};

  // 正面命中：重心 (0.25,0.25)，UV 应与之一致。
  {
    const rt::Ray ray(glm::vec3(0.25f, 0.25f, 1.0f),
                      glm::vec3(0.0f, 0.0f, -1.0f));
    rt::Hit hit;
    CHECK(rt::intersectTriangle(tri, ray, 0.0f, rt::kInfinity, hit));
    CHECK(approx(hit.t, 1.0f, 1e-5f));
    CHECK(approx(hit.uv.x, 0.25f, 1e-5f));
    CHECK(approx(hit.uv.y, 0.25f, 1e-5f));
    CHECK(hit.frontFace);
    CHECK(approx(hit.normal.z, 1.0f, 1e-5f));
  }

  // 背面命中：从 -Z 方向射入，仍然命中，frontFace=false。
  {
    const rt::Ray ray(glm::vec3(0.25f, 0.25f, -1.0f),
                      glm::vec3(0.0f, 0.0f, 1.0f));
    rt::Hit hit;
    CHECK(rt::intersectTriangle(tri, ray, 0.0f, rt::kInfinity, hit));
    CHECK(!hit.frontFace);
  }

  // 共享边：两个三角形共享 x+y=1 的对角线，边上一点应至少命中一个。
  {
    const rt::TriangleShape tri2{
        glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(1.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f),
        glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, 0.0f, 1.0f),
        glm::vec2(1.0f, 0.0f), glm::vec2(1.0f, 1.0f), glm::vec2(0.0f, 1.0f),
        true};
    const rt::Ray ray(glm::vec3(0.5f, 0.5f, 1.0f),
                      glm::vec3(0.0f, 0.0f, -1.0f));
    rt::Hit h1, h2;
    const bool a = rt::intersectTriangle(tri, ray, 0.0f, rt::kInfinity, h1);
    const bool b = rt::intersectTriangle(tri2, ray, 0.0f, rt::kInfinity, h2);
    CHECK(a || b);
  }

  // 三角形外：未命中。
  {
    const rt::Ray ray(glm::vec3(0.75f, 0.75f, 1.0f),
                      glm::vec3(0.0f, 0.0f, -1.0f));
    rt::Hit hit;
    CHECK(!rt::intersectTriangle(tri, ray, 0.0f, rt::kInfinity, hit));
  }

  // 平行射线：未命中。
  {
    const rt::Ray ray(glm::vec3(0.25f, 0.25f, 1.0f),
                      glm::vec3(1.0f, 0.0f, 0.0f));
    rt::Hit hit;
    CHECK(!rt::intersectTriangle(tri, ray, 0.0f, rt::kInfinity, hit));
  }
}

// ---------------------------------------------------------------------------
//  4. AABB 测试
// ---------------------------------------------------------------------------
void testAABB() {
  const rt::AABB box(glm::vec3(-1.0f), glm::vec3(1.0f));

  // 普通命中：从 +Z 射向原点。
  {
    const rt::Ray ray(glm::vec3(0.0f, 0.0f, 3.0f),
                      glm::vec3(0.0f, 0.0f, -1.0f));
    CHECK(rt::intersectAABB(box, ray, 0.0f, rt::kInfinity));
  }

  // 平行轴：沿 X 方向，y=0/z=0 命中；y=2 未命中。
  {
    const rt::Ray inside(glm::vec3(-3.0f, 0.0f, 0.0f),
                         glm::vec3(1.0f, 0.0f, 0.0f));
    CHECK(rt::intersectAABB(box, inside, 0.0f, rt::kInfinity));
    const rt::Ray outside(glm::vec3(-3.0f, 2.0f, 0.0f),
                          glm::vec3(1.0f, 0.0f, 0.0f));
    CHECK(!rt::intersectAABB(box, outside, 0.0f, rt::kInfinity));
  }

  // 零厚度盒（一个平面）：射线垂直穿过应命中；平行且偏移应未命中。
  {
    const rt::AABB plane(glm::vec3(-1.0f, -1.0f, 0.0f),
                         glm::vec3(1.0f, 1.0f, 0.0f));
    const rt::Ray hitRay(glm::vec3(0.0f, 0.0f, 2.0f),
                         glm::vec3(0.0f, 0.0f, -1.0f));
    CHECK(rt::intersectAABB(plane, hitRay, 0.0f, rt::kInfinity));

    // 平行于零厚度平面、且在平面外（z=0.5）：应未命中。
    const rt::Ray parallelRay(glm::vec3(-2.0f, 0.0f, 0.5f),
                              glm::vec3(1.0f, 0.0f, 0.0f));
    CHECK(!rt::intersectAABB(plane, parallelRay, 0.0f, rt::kInfinity));

    // 平行于零厚度平面、且正好落在平面内（z=0）：应命中。
    const rt::Ray parallelInside(glm::vec3(0.0f, 0.0f, 0.0f),
                                 glm::vec3(1.0f, 0.0f, 0.0f));
    CHECK(rt::intersectAABB(plane, parallelInside, 0.0f, rt::kInfinity));
  }

  // 起点在盒内：应命中（tNear 被裁剪到 tMin）。
  {
    const rt::Ray ray(glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    CHECK(rt::intersectAABB(box, ray, 0.0f, rt::kInfinity));
  }

  // 区间裁剪：tMax 在进入盒之前，应未命中。
  {
    const rt::Ray ray(glm::vec3(0.0f, 0.0f, 3.0f),
                      glm::vec3(0.0f, 0.0f, -1.0f));
    CHECK(!rt::intersectAABB(box, ray, 0.0f, 1.0f));
    CHECK(rt::intersectAABB(box, ray, 0.0f, 2.5f));
  }
}

// ---------------------------------------------------------------------------
//  5. 采样测试
// ---------------------------------------------------------------------------
void testSampling() {
  // 同种子序列完全一致。
  {
    rt::Rng a(12345), b(12345);
    bool same = true;
    for (int i = 0; i < 1000; ++i) {
      if (a.nextUint() != b.nextUint()) {
        same = false;
        break;
      }
    }
    CHECK(same);
  }

  // 不同像素/维度应得到不同流。
  {
    rt::Rng a = rt::Rng::forPixelSample(7, 0, 0, 0);
    rt::Rng b = rt::Rng::forPixelSample(7, 1, 0, 0);
    rt::Rng c = rt::Rng::forPixelSample(7, 0, 0, 1);
    CHECK(a.nextUint() != b.nextUint());
    CHECK(a.nextUint() != c.nextUint());
  }

  // 均匀性：10000 个 [0,1) 浮点数的均值应接近 0.5。
  {
    rt::Rng rng(2024);
    double sum = 0.0;
    const int n = 10000;
    for (int i = 0; i < n; ++i) {
      sum += rng.nextFloat();
    }
    const double mean = sum / n;
    CHECK(std::fabs(mean - 0.5) < 0.02);
  }

  // 余弦半球采样：z 分量必须在 [0,1]。
  {
    rt::Rng rng(99);
    for (int i = 0; i < 1000; ++i) {
      const glm::vec3 s = rt::cosineSampleHemisphere(rng.nextFloat(),
                                                     rng.nextFloat());
      CHECK(s.z >= -1e-6f && s.z <= 1.0f + 1e-6f);
      CHECK(std::fabs(glm::length(s) - 1.0f) < 1e-4f);
    }
  }

  // Hammersley 的前几个点应落在 [0,1]²。
  {
    for (int i = 0; i < 16; ++i) {
      const glm::vec2 p = rt::hammersley2D(i, 16);
      CHECK(p.x >= 0.0f && p.x <= 1.0f);
      CHECK(p.y >= 0.0f && p.y <= 1.0f);
    }
  }
}

// ---------------------------------------------------------------------------
//  6. 步骤 4：点光源、距离衰减与硬阴影
// ---------------------------------------------------------------------------
void testShadows() {
  rt::Scene scene;
  const int mat = scene.addMaterial(
      rt::makeLambert(glm::vec3(0.5f), "test-lambert"));

  // 地面 y=0（两个三角形）。
  scene.addQuad(glm::vec3(-5.0f, 0.0f, -5.0f), glm::vec3(-5.0f, 0.0f, 5.0f),
                glm::vec3(5.0f, 0.0f, 5.0f), glm::vec3(5.0f, 0.0f, -5.0f),
                mat);

  // 遮挡球：先在接收点与灯之间。
  scene.addSphere(glm::vec3(0.0f, 1.0f, 0.0f), 0.5f, mat);

  rt::PointLight light;
  light.position = glm::vec3(0.0f, 5.0f, 0.0f);
  light.intensity = glm::vec3(10.0f);
  scene.pointLights.push_back(light);

  // 接收点在地面原点，法线 +Y。
  const glm::vec3 p(0.0f, 0.0f, 0.0f);
  const glm::vec3 N(0.0f, 1.0f, 0.0f);
  const glm::vec3 toLight = light.position - p;
  const float dist = glm::length(toLight);
  const glm::vec3 L = toLight / dist;

  // 球在灯与接收点之间：应被遮挡。
  {
    const rt::Ray shadow(p + N * rt::kRayOffset, L, rt::kRayOffset,
                         dist - 2.0f * rt::kRayOffset);
    CHECK(scene.occluded(shadow, shadow.tMax));
  }

  // 把球移到灯的后方（y=6 > 灯 y=5）：阴影射线在灯前结束，不应遮挡。
  {
    rt::Primitive &ball = scene.primitives[2];
    ball.sphere.center = glm::vec3(0.0f, 6.0f, 0.0f);
    ball.bounds = rt::AABB(ball.sphere.center - glm::vec3(ball.sphere.radius),
                           ball.sphere.center + glm::vec3(ball.sphere.radius));
    ball.centroid = ball.sphere.center;

    const rt::Ray shadow(p + N * rt::kRayOffset, L, rt::kRayOffset,
                         dist - 2.0f * rt::kRayOffset);
    CHECK(!scene.occluded(shadow, shadow.tMax));
  }

  // 点光源平方反比：在 (0,4,0) 处 r=1，辐亮度应为 10。
  CHECK(approx(scene.pointLights[0].radianceAt(glm::vec3(0.0f, 4.0f, 0.0f)).x,
               10.0f, 1e-3f));
  // 在 (0,3,0) 处 r=2，辐亮度应为 2.5。
  CHECK(approx(scene.pointLights[0].radianceAt(glm::vec3(0.0f, 3.0f, 0.0f)).x,
               2.5f, 1e-3f));
}

// ---------------------------------------------------------------------------
//  7. 步骤 5/6：反射、Snell 折射、全反射、Fresnel、入/出球交点
// ---------------------------------------------------------------------------
void testReflectionRefraction() {
  // 理想镜面：45° 入射到 +Z 平面，反射方向 z 分量翻转。
  {
    const glm::vec3 D = rt::safeNormalize(glm::vec3(0.0f, 0.0f, -1.0f));
    const glm::vec3 N(0.0f, 0.0f, 1.0f);
    const glm::vec3 R = rt::reflect(D, N);
    CHECK(approx(R.x, 0.0f, 1e-6f));
    CHECK(approx(R.z, 1.0f, 1e-6f));

    const glm::vec3 D2 = rt::safeNormalize(glm::vec3(1.0f, 0.0f, -1.0f));
    const glm::vec3 R2 = rt::reflect(D2, N);
    CHECK(approx(R2.x, D2.x, 1e-6f));
    CHECK(approx(R2.z, -D2.z, 1e-6f));
  }

  // Snell：空气→玻璃 (eta=1/1.5)，入射 30°，折射角约 19.47°。
  {
    const glm::vec3 I(std::sin(glm::radians(30.0f)), 0.0f,
                      -std::cos(glm::radians(30.0f)));
    const glm::vec3 N(0.0f, 0.0f, 1.0f);
    glm::vec3 T;
    CHECK(rt::refractDirection(I, N, 1.0f / 1.5f, T));
    // 水平分量应缩小为 eta 倍：0.5/1.5 = 1/3。
    CHECK(approx(T.x, 1.0f / 3.0f, 1e-5f));
    CHECK(approx(T.z, -std::sqrt(1.0f - 1.0f / 9.0f), 1e-5f));
    CHECK(approx(glm::length(T), 1.0f, 1e-5f));
    // Snell 定律：n1 sinθ1 = n2 sinθ2。
    const float sinT = std::sqrt(T.x * T.x + T.y * T.y);
    CHECK(approx(1.0f * std::sin(glm::radians(30.0f)), 1.5f * sinT, 1e-5f));
  }

  // 全反射：玻璃→空气，入射 60° > 临界角 41.8°，应返回 false。
  {
    const glm::vec3 I(std::sin(glm::radians(60.0f)), 0.0f,
                      -std::cos(glm::radians(60.0f)));
    const glm::vec3 N(0.0f, 0.0f, 1.0f);
    glm::vec3 T;
    CHECK(!rt::refractDirection(I, N, 1.5f, T));
  }

  // 两侧折射率相同：T 与 I 相同。
  {
    const glm::vec3 I = rt::safeNormalize(glm::vec3(0.3f, 0.1f, -1.0f));
    const glm::vec3 N(0.0f, 0.0f, 1.0f);
    glm::vec3 T;
    CHECK(rt::refractDirection(I, N, 1.0f, T));
    CHECK(approx(T.x, I.x, 1e-6f));
    CHECK(approx(T.z, I.z, 1e-6f));
  }

  // Fresnel F0：空气/玻璃约 0.04。
  CHECK(approx(rt::fresnelF0FromIor(1.5f), 0.04f, 1e-4f));
  CHECK(approx(rt::fresnelF0FromIor(1.0f), 0.0f, 1e-6f));

  // 玻璃球的入球/出球交点：从 z=3 看向原点，入球 t=2、出球 t=4。
  {
    const rt::SphereShape glassSphere{glm::vec3(0.0f), 1.0f};
    const rt::Ray ray(glm::vec3(0.0f, 0.0f, 3.0f),
                      glm::vec3(0.0f, 0.0f, -1.0f));
    rt::Hit enter;
    CHECK(rt::intersectSphere(glassSphere, ray, 0.0f, rt::kInfinity, enter));
    CHECK(approx(enter.t, 2.0f, 1e-5f));
    CHECK(approx(enter.position.z, 1.0f, 1e-5f));
    CHECK(enter.frontFace);

    // 从入射点继续向球内：第二个交点 t=2（相对新起点），位置 z=-1。
    const rt::Ray insideRay(enter.position, glm::vec3(0.0f, 0.0f, -1.0f),
                            1e-4f, rt::kInfinity);
    rt::Hit exit;
    CHECK(rt::intersectSphere(glassSphere, insideRay, 1e-4f, rt::kInfinity,
                              exit));
    CHECK(approx(exit.t, 2.0f, 1e-5f));
    CHECK(approx(exit.position.z, -1.0f, 1e-5f));
    CHECK(!exit.frontFace);
  }
}

// ---------------------------------------------------------------------------
//  8. 步骤 5/6：递归终止与有限颜色
// ---------------------------------------------------------------------------
void testRecursionFinite() {
  // 两个相对镜面：相机射线在中间来回反射，maxDepth 后应返回有限值。
  {
    rt::Scene scene;
    const int mirror = scene.addMaterial(rt::makeMirror(glm::vec3(1.0f)));
    // z=-1 的镜子，法线 +Z。
    scene.addQuad(glm::vec3(-2.0f, -2.0f, -1.0f),
                  glm::vec3(2.0f, -2.0f, -1.0f),
                  glm::vec3(2.0f, 2.0f, -1.0f),
                  glm::vec3(-2.0f, 2.0f, -1.0f), mirror);
    // z=+1 的镜子，绕序反转使法线 -Z。
    scene.addQuad(glm::vec3(-2.0f, -2.0f, 1.0f),
                  glm::vec3(-2.0f, 2.0f, 1.0f),
                  glm::vec3(2.0f, 2.0f, 1.0f),
                  glm::vec3(2.0f, -2.0f, 1.0f), mirror);

    rt::RenderSettings settings;
    settings.maxDepth = 4;
    rt::Rng rng(1);
    rt::TraceStats stats;
    const rt::Ray ray(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
    const glm::vec3 c = rt::traceRay(scene, ray, 0, settings, rng, &stats);
    CHECK(std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z));
    CHECK(c.x >= 0.0f && c.y >= 0.0f && c.z >= 0.0f);
    CHECK(stats.reflectionRays >= 3);
  }

  // 玻璃球内一条斜射射线：可能全反射或折射，但结果必须有限。
  {
    rt::SceneSetup setup = rt::makeGlassScene(1.5f);
    rt::RenderSettings settings;
    settings.maxDepth = 8;
    rt::Rng rng(7);
    rt::TraceStats stats;

    // 球心 (0.2,1.4,0)、半径 1；从球内偏上位置向 +X/+Z 斜射。
    const glm::vec3 origin(0.2f, 1.4f, 0.8f);
    const glm::vec3 dir = rt::safeNormalize(glm::vec3(0.8f, 0.0f, 0.6f));
    const glm::vec3 c = rt::traceRay(setup.scene, rt::Ray(origin, dir), 0,
                                     settings, rng, &stats);
    CHECK(std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z));
    CHECK(c.x >= 0.0f && c.y >= 0.0f && c.z >= 0.0f);
    CHECK(stats.refractionRays + stats.reflectionRays > 0);
  }
}

// ---------------------------------------------------------------------------
//  9. 步骤 8：环境贴图的上下方向、地平线混合与旋转
// ---------------------------------------------------------------------------
void testEnvironment() {
  // 4×4 图像：每一行一个颜色，行 0 是天顶（+Y），行 3 是底部（−Y）。
  rt::EnvironmentMap env;
  env.width = 4;
  env.height = 4;
  env.loaded = true;
  env.pixels.resize(16);

  const glm::vec3 rowColors[4] = {
      glm::vec3(1.0f, 0.0f, 0.0f),  // 顶：红
      glm::vec3(0.0f, 1.0f, 0.0f),  // 上中：绿
      glm::vec3(0.0f, 0.0f, 1.0f),  // 下中：蓝
      glm::vec3(1.0f, 1.0f, 0.0f),  // 底：黄
  };
  for (int y = 0; y < 4; ++y) {
    for (int x = 0; x < 4; ++x) {
      env.pixels[static_cast<size_t>(y) * 4 + x] = rowColors[y];
    }
  }

  // 行中心对应的方向：v=(row+0.5)/4，dir.y=cos(πv)。
  // 注意方向必须是单位向量：补一个水平的 x 分量 sqrt(1-y²)，
  // 否则 safeNormalize 会把 (0,y,0) 归一成 (0,±1,0)，丢掉纬度信息。
  for (int row = 0; row < 4; ++row) {
    const float v = (static_cast<float>(row) + 0.5f) / 4.0f;
    const float dirY = std::cos(rt::kPi * v);
    const float dirX = std::sqrt(std::max(0.0f, 1.0f - dirY * dirY));
    const glm::vec3 c = env.sample(glm::vec3(dirX, dirY, 0.0f));
    // 方向经过 float acos 再还原 v，会有 1e-7 量级的误差；双线性插值
    // 在行边界附近会混入极少量相邻行颜色，因此容差取 2e-3。
    CHECK(approx(c.x, rowColors[row].x, 2e-3f));
    CHECK(approx(c.y, rowColors[row].y, 2e-3f));
    CHECK(approx(c.z, rowColors[row].z, 2e-3f));
  }

  // 天顶/底部：+Y 必须对应行 0，−Y 对应行 3。
  {
    const glm::vec3 top = env.sample(glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::vec3 bottom = env.sample(glm::vec3(0.0f, -1.0f, 0.0f));
    CHECK(approx(top.x, 1.0f) && approx(top.y, 0.0f));
    CHECK(approx(bottom.x, 1.0f) && approx(bottom.y, 1.0f));
  }

  // 地平线 v=0.5：应混合行 1（绿）与行 2（蓝）。
  {
    const glm::vec3 c = env.sample(glm::vec3(0.0f, 0.0f, -1.0f));
    CHECK(approx(c.x, 0.0f, 1e-5f));
    CHECK(approx(c.y, 0.5f, 1e-5f));
    CHECK(approx(c.z, 0.5f, 1e-5f));
  }

  // 旋转测试：4×1 水平渐变，u=0.125 是第 0 列中心，旋转 90° 后到第 1 列。
  {
    rt::EnvironmentMap grad;
    grad.width = 4;
    grad.height = 1;
    grad.loaded = true;
    grad.pixels = {glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f),
                   glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(1.0f, 1.0f, 0.0f)};

    // u=0.125 => atan2(z,x) = -0.75π => dir=(-0.7071,0,-0.7071)。
    const glm::vec3 dir = rt::safeNormalize(glm::vec3(-1.0f, 0.0f, -1.0f));
    const glm::vec3 c0 = grad.sample(dir, 0.0f);
    const glm::vec3 c90 = grad.sample(dir, rt::kPi * 0.5f);
    CHECK(approx(c0.x, 1.0f) && approx(c0.y, 0.0f));
    CHECK(approx(c90.x, 0.0f) && approx(c90.y, 1.0f));
  }
}

// ---------------------------------------------------------------------------
//  10. 步骤 7：BVH 与暴力遍历逐射线一致
// ---------------------------------------------------------------------------
void testBvhConsistency() {
  rt::Scene scene;
  const int mat = scene.addMaterial(
      rt::makeLambert(glm::vec3(0.6f), "bvh-test"));

  // 地面（2 个三角形）+ 8×8 球阵（64 个球），共 66 个图元。
  scene.addQuad(glm::vec3(-8.0f, 0.0f, -8.0f),
                glm::vec3(-8.0f, 0.0f, 8.0f),
                glm::vec3(8.0f, 0.0f, 8.0f),
                glm::vec3(8.0f, 0.0f, -8.0f), mat);
  for (int z = 0; z < 8; ++z) {
    for (int x = 0; x < 8; ++x) {
      scene.addSphere(glm::vec3(-5.25f + x * 1.5f, 0.55f,
                                -5.25f + z * 1.5f),
                      0.45f, mat);
    }
  }

  // 叶内 4 个图元，强制产生多层树。
  scene.buildBvh(4);
  CHECK(scene.bvh.valid());
  CHECK(scene.bvh.nodeCount() > 1);
  CHECK(scene.bvhBuildMs >= 0.0);

  rt::Camera camera = rt::Camera::lookAt(glm::vec3(0.0f, 4.0f, 12.0f),
                                         glm::vec3(0.0f, 0.5f, 0.0f), 45.0f);
  camera.setViewport(320, 180);

  rt::Rng rng(2026);
  int hits = 0;
  for (int i = 0; i < 300; ++i) {
    const float x = rng.nextFloat() * 320.0f;
    const float y = rng.nextFloat() * 180.0f;
    const rt::Ray ray = camera.generateRay(x, y);

    rt::Hit bruteHit;
    rt::Hit bvhHit;
    scene.useBvh = false;
    const bool brute = scene.closestHit(ray, bruteHit);
    scene.useBvh = true;
    const bool bvh = scene.closestHit(ray, bvhHit);

    CHECK(brute == bvh);
    if (!brute) {
      continue;
    }
    ++hits;
    CHECK(approx(bruteHit.t, bvhHit.t, 1e-4f));
    CHECK(bruteHit.material == bvhHit.material);
    CHECK(bruteHit.primitive == bvhHit.primitive);

    // 同一命中点的遮挡查询也应一致。
    const glm::vec3 N = bruteHit.frontFace ? bruteHit.geometricNormal
                                           : -bruteHit.geometricNormal;
    const glm::vec3 L = rt::safeNormalize(glm::vec3(0.3f, 1.0f, 0.2f));
    const rt::Ray shadow(bruteHit.position + N * rt::kRayOffset, L,
                         rt::kRayOffset, 50.0f);
    scene.useBvh = false;
    const bool occBrute = scene.occluded(shadow, shadow.tMax);
    scene.useBvh = true;
    const bool occBvh = scene.occluded(shadow, shadow.tMax);
    CHECK(occBrute == occBvh);
  }
  CHECK(hits > 50);  // 确认不是全部未命中导致“空对空”通过

  // 两个相距 5e-6 的面，较远面材质编号更小，仍应选离相机近的面。
  rt::Scene layers;
  layers.addTriangle({-1,-1,0}, {1,-1,0}, {0,1,0}, 0);
  layers.addTriangle({-1,-1,5e-6f}, {1,-1,5e-6f}, {0,1,5e-6f}, 1);
  layers.buildBvh(1);
  for (bool accelerated : {false, true}) {
    layers.useBvh = accelerated;
    rt::Hit nearHit;
    CHECK(layers.closestHit(rt::Ray({0,0,1}, {0,0,-1}), nearHit));
    CHECK(nearHit.material == 1);
  }

  // 退化情形：所有球心重合，质心跨度为 0；BVH 应把它当作叶子而不是无限递归。
  {
    rt::Scene degenerate;
    const int m = degenerate.addMaterial(
        rt::makeLambert(glm::vec3(0.4f), "degenerate"));
    for (int i = 0; i < 20; ++i) {
      degenerate.addSphere(glm::vec3(0.0f), 1.0f, m);
    }
    degenerate.buildBvh(4);
    CHECK(degenerate.bvh.valid());
    rt::Hit h;
    const rt::Ray ray(glm::vec3(0.0f, 0.0f, 3.0f),
                      glm::vec3(0.0f, 0.0f, -1.0f));
    CHECK(degenerate.closestHit(ray, h));
    CHECK(approx(h.t, 2.0f, 1e-4f));
  }
}

// ---------------------------------------------------------------------------
//  11. 步骤 9/11：GGX BRDF 与矩形面光源
// ---------------------------------------------------------------------------
void testCylinderCaps() {
  rt::Scene scene;
  const auto cylinder = rt::makeCylinderMesh(1.0f, 2.0f, 16);
  rt::addMeshToScene(scene, cylinder, glm::mat4(1.0f), 0);
  for (float direction : {-1.0f, 1.0f}) {
    const rt::Ray ray({0.23f, 1.0f + direction * 3.0f, 0.14f}, {0,-direction,0});
    rt::Hit hit;
    CHECK(scene.closestHit(ray, hit));
    CHECK(hit.frontFace);
    CHECK(approx(hit.geometricNormal.y, direction));
  }
}

void testGGXAndAreaLight() {
  // Lambert：f_r = albedo/π。
  {
    const rt::Material m = rt::makeLambert(glm::vec3(0.8f));
    const glm::vec3 f = rt::evalDirectBRDF(
        m, glm::vec3(0.8f), glm::vec3(0, 0, 1), glm::vec3(0, 0, 1),
        glm::vec3(0, 0, 1));
    CHECK(approx(f.x, 0.8f * rt::kInvPi, 1e-5f));
  }

  // GGX 在 H=N 处有解析峰值 1/(π roughness^4)，即使非常光滑也应成立。
  for (float rough : {0.03f, 0.12f, 0.35f}) {
    const float peak = rt::distributionGGX(1.0f, rough);
    CHECK(approx(peak * rt::kPi * rough * rough * rough * rough, 1.0f));
  }

  // Fresnel：cos=1 时 F=F0；cos=0 时 F=1。
  {
    const glm::vec3 F0(0.95f, 0.64f, 0.54f);
    const glm::vec3 f1 = rt::fresnelSchlick(1.0f, F0);
    const glm::vec3 f0 = rt::fresnelSchlick(0.0f, F0);
    CHECK(approx(f1.x, F0.x, 1e-6f) && approx(f1.y, F0.y, 1e-6f));
    CHECK(approx(f0.x, 1.0f, 1e-6f) && approx(f0.y, 1.0f, 1e-6f));
  }

  // GGX：粗糙度越大，偏离镜面方向的高光越宽（同一离轴方向上 f 更大）。
  {
    const glm::vec3 N(0, 0, 1);
    const glm::vec3 V(0, 0, 1);
    // 与 N 成约 25° 的光源方向。
    const glm::vec3 L = rt::safeNormalize(glm::vec3(0.42f, 0.0f, 0.91f));

    const rt::Material sharp = rt::makeMetal(rt::kBrassF0, 0.12f);
    const rt::Material broad = rt::makeMetal(rt::kBrassF0, 0.65f);
    const glm::vec3 fs = rt::evalDirectBRDF(sharp, rt::kBrassF0, N, V, L);
    const glm::vec3 fb = rt::evalDirectBRDF(broad, rt::kBrassF0, N, V, L);
    CHECK(fb.x > fs.x);

    // 正对镜面（H=N）时，低粗糙度的峰值应远高于高粗糙度。
    const glm::vec3 spec = rt::evalDirectBRDF(
        sharp, rt::kBrassF0, N, V, rt::safeNormalize(V + N));
    CHECK(spec.x > 0.0f);
    CHECK(std::isfinite(spec.x));
  }

  // 矩形面光源：面积、法线、采样点范围、总功率。
  {
    rt::RectLight light;
    light.corner = glm::vec3(-1.0f, 4.0f, -1.0f);
    light.edgeU = glm::vec3(2.0f, 0.0f, 0.0f);
    light.edgeV = glm::vec3(0.0f, 0.0f, 2.0f);
    light.enabled = true;

    CHECK(approx(light.area(), 4.0f, 1e-5f));
    CHECK(approx(light.normal().y, -1.0f, 1e-5f));

    rt::Rng rng(99);
    for (int i = 0; i < 1000; ++i) {
      const glm::vec2 uv = rng.next2D();
      const glm::vec3 p = light.samplePoint(uv.x, uv.y);
      CHECK(p.x >= -1.0f - 1e-5f && p.x <= 1.0f + 1e-5f);
      CHECK(p.z >= -1.0f - 1e-5f && p.z <= 1.0f + 1e-5f);
      CHECK(approx(p.y, 4.0f, 1e-6f));
    }

    // 总功率 = Le·A；改变灯面尺寸后保持总功率一致。
    light.setTotalPower(500.0f, glm::vec3(1.0f, 0.5f, 0.25f));
    CHECK(approx(light.totalPower().x, 500.0f, 1e-3f));
    const float leBefore = light.emission.x;
    light.edgeU *= 2.0f;
    light.edgeV *= 2.0f;
    light.corner = light.center() - 0.5f * (light.edgeU + light.edgeV);
    light.setTotalPower(500.0f, glm::vec3(1.0f, 0.5f, 0.25f));
    CHECK(approx(light.area(), 16.0f, 1e-4f));
    CHECK(approx(light.totalPower().x, 500.0f, 1e-3f));
    CHECK(light.emission.x < leBefore);  // 面积变大 → Le 变小
  }

  // 点光/面光总功率一致性：地面点的直接辐照度应接近（差 < 15%）。
  {
    rt::SceneSetup setup = rt::makeAreaScene(0.35f);
    const rt::RectLight &light = setup.scene.areaLight;
    const rt::PointLight &point = setup.scene.pointLights[0];

    // 选在灯正下方的地面点，有限面积与点光源的差异最小。
    const glm::vec3 p = glm::vec3(light.center().x, 0.0f, light.center().z);
    const glm::vec3 N(0, 1, 0);

    // 点光辐照度。
    const glm::vec3 toPoint = point.position - p;
    const float d2 = glm::dot(toPoint, toPoint);
    const float pointE = point.intensity.x / d2 * (toPoint.y / std::sqrt(d2));

    // 面光 MC 估计：Le·A·cosx·cosL/r² 的平均。
    rt::Rng rng(1234);
    double sum = 0.0;
    const int n = 20000;
    for (int i = 0; i < n; ++i) {
      const glm::vec2 uv = rng.next2D();
      const glm::vec3 y = light.samplePoint(uv.x, uv.y);
      const glm::vec3 toLight = y - p;
      const float r2 = glm::dot(toLight, toLight);
      const glm::vec3 L = toLight / std::sqrt(r2);
      const float cosx = glm::dot(N, L);
      const float cosL = glm::dot(light.normal(), -L);
      if (cosx > 0.0f && cosL > 0.0f) {
        sum += static_cast<double>(light.emission.x * light.area() * cosx *
                                   cosL / r2);
      }
    }
    const float areaE = static_cast<float>(sum / n);
    const float ratio = areaE / pointE;
    CHECK(ratio > 0.85f && ratio < 1.15f);
  }
}

// ---------------------------------------------------------------------------
//  12. 步骤 13：玻璃透射阴影
// ---------------------------------------------------------------------------
void testShadowTransmission() {
  // 正入射穿过一个半径 0.5 的玻璃球：两个界面的透过率各为 1−0.04。
  rt::Scene glassScene;
  const int glass = glassScene.addMaterial(
      rt::makeDielectric(1.5f, "shadow-glass"));
  glassScene.addSphere(glm::vec3(0.0f), 0.5f, glass);
  const rt::Ray through(glm::vec3(-2.0f, 0.0f, 0.0f),
                        glm::vec3(1.0f, 0.0f, 0.0f), 0.0f, 4.0f);
  const glm::vec3 T150 = rt::shadowTransmittance(glassScene, through, 4.0f);
  CHECK(approxVec(T150, glm::vec3(0.9216f), 2e-4f));

  // IOR=1、无吸收：界面没有反射损耗，直线透过率为 1。
  rt::Scene iorOneScene;
  const int iorOneGlass = iorOneScene.addMaterial(
      rt::makeDielectric(1.0f, "ior-one-glass"));
  iorOneScene.addSphere(glm::vec3(0.0f), 0.5f, iorOneGlass);
  const glm::vec3 T100 =
      rt::shadowTransmittance(iorOneScene, through, 4.0f);
  CHECK(approxVec(T100, glm::vec3(1.0f), 1e-6f));

  // 不透明板在球后、灯前：全遮挡，返回黑色。
  {
    rt::Scene blocked = glassScene;
    const int opaque = blocked.addMaterial(
        rt::makeLambert(glm::vec3(0.5f), "opaque-board"));
    blocked.addQuad(glm::vec3(0.9f, -1.0f, -1.0f),
                    glm::vec3(0.9f, 1.0f, -1.0f),
                    glm::vec3(0.9f, 1.0f, 1.0f),
                    glm::vec3(0.9f, -1.0f, 1.0f), opaque);
    const glm::vec3 T =
        rt::shadowTransmittance(blocked, through, 4.0f);
    CHECK(approxVec(T, glm::vec3(0.0f), 1e-6f));
  }

  // 同一块板移到灯后（线段终点之外）：不影响透射。
  {
    rt::Scene beyond = glassScene;
    const int opaque = beyond.addMaterial(
        rt::makeLambert(glm::vec3(0.5f), "opaque-board"));
    beyond.addQuad(glm::vec3(3.0f, -1.0f, -1.0f),
                   glm::vec3(3.0f, 1.0f, -1.0f),
                   glm::vec3(3.0f, 1.0f, 1.0f),
                   glm::vec3(3.0f, -1.0f, 1.0f), opaque);
    const glm::vec3 T = rt::shadowTransmittance(beyond, through, 4.0f);
    CHECK(approxVec(T, glm::vec3(0.9216f), 2e-4f));
  }

  // 二值模式仍把玻璃当遮挡；透射模式返回 RGB。
  {
    rt::RenderSettings settings;
    settings.enableShadows = true;
    settings.shadowMode = rt::ShadowMode::Binary;
    const glm::vec3 blocked = rt::lightTransmittance(
        glassScene, glm::vec3(-2.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(2.0f, 0.0f, 0.0f), settings, nullptr);
    CHECK(approxVec(blocked, glm::vec3(0.0f), 1e-6f));
    settings.shadowMode = rt::ShadowMode::Transmissive;
    const glm::vec3 transmitted = rt::lightTransmittance(
        glassScene, glm::vec3(-2.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(2.0f, 0.0f, 0.0f), settings, nullptr);
    CHECK(approxVec(transmitted, glm::vec3(0.9216f), 2e-3f));
  }

  // 平面直射亮度：无球、IOR=1（透射阴影）、IOR=1.5 和旧二值模式。
  auto planeRadiance = [](bool includeSphere, float ior,
                          rt::ShadowMode mode) {
    rt::Scene scene;
    const int planeMat = scene.addMaterial(
        rt::makeLambert(glm::vec3(0.8f, 0.8f, 0.8f), "receiver"));
    if (includeSphere) {
      const int sphereMat =
          scene.addMaterial(rt::makeDielectric(ior, "shadow-glass"));
      scene.addSphere(glm::vec3(0.0f, 2.0f, 0.0f), 0.5f, sphereMat);
    }
    rt::PointLight light;
    light.position = glm::vec3(0.0f, 4.0f, 0.0f);
    light.intensity = glm::vec3(10.0f);
    scene.pointLights.push_back(light);
    scene.ambientEnabled = false;

    rt::RenderSettings settings;
    settings.enableShadows = true;
    settings.shadowMode = mode;
    settings.enablePointLights = true;
    settings.enableAreaLight = false;
    settings.enableEnvironment = false;
    rt::Hit hit;
    hit.hit = true;
    hit.position = glm::vec3(0.0f);
    hit.geometricNormal = glm::vec3(0.0f, 1.0f, 0.0f);
    hit.normal = hit.geometricNormal;
    hit.frontFace = true;
    hit.material = planeMat;
    const rt::Ray viewRay(glm::vec3(0.0f), glm::vec3(0.0f, -1.0f, 0.0f));
    rt::Rng rng(123);
    return rt::shadeSurface(scene, hit, viewRay, settings, rng, nullptr);
  };
  const glm::vec3 cNoSphere =
      planeRadiance(false, 1.0f, rt::ShadowMode::Transmissive);
  const glm::vec3 cIor100 =
      planeRadiance(true, 1.0f, rt::ShadowMode::Transmissive);
  const glm::vec3 cIor150 =
      planeRadiance(true, 1.5f, rt::ShadowMode::Transmissive);
  const glm::vec3 cBinary =
      planeRadiance(true, 1.5f, rt::ShadowMode::Binary);
  CHECK(cNoSphere.x > 0.0f);
  CHECK(approxVec(cIor100, cNoSphere, 1e-5f));
  CHECK(approx(cIor150.x / cNoSphere.x, 0.9216f, 1e-3f));
  CHECK(approxVec(cBinary, glm::vec3(0.0f), 1e-6f));

  // 真正的“移除球体”对照组：图元数量确实减少一个。
  const rt::SceneSetup withSphere =
      rt::makeTransmissionShadowScene(1.5f, true);
  const rt::SceneSetup noSphere =
      rt::makeTransmissionShadowScene(1.5f, false);
  CHECK(withSphere.scene.primitives.size() == 3);
  CHECK(noSphere.scene.primitives.size() == 2);
  CHECK(withSphere.enableShadows);
}

// ---------------------------------------------------------------------------
//  13. 步骤 14：玻璃厚度与 Beer–Lambert 吸收
// ---------------------------------------------------------------------------
void testGlassAbsorption() {
  const float ln2 = std::log(2.0f);
  const glm::vec3 sigma(ln2, 0.0f, 0.0f);

  // 单通道 sigmaA=ln2：距离 0/1/2 → 1 / 0.5 / 0.25。
  CHECK(approxVec(rt::beerLambertTransmittance(sigma, 0.0f),
                  glm::vec3(1.0f), 1e-6f));
  CHECK(approxVec(rt::beerLambertTransmittance(sigma, 1.0f),
                  glm::vec3(0.5f, 1.0f, 1.0f), 1e-5f));
  CHECK(approxVec(rt::beerLambertTransmittance(sigma, 2.0f),
                  glm::vec3(0.25f, 1.0f, 1.0f), 1e-5f));
  // 负距离按 0，负吸收系数被夹到 0。
  CHECK(approxVec(rt::beerLambertTransmittance(sigma, -1.0f),
                  glm::vec3(1.0f), 1e-6f));
  CHECK(approxVec(rt::beerLambertTransmittance(glm::vec3(-5.0f), 2.0f),
                  glm::vec3(1.0f), 1e-6f));

  // 三个预设：蓝玻璃红吸收更强，琥珀蓝吸收更强。
  const glm::vec3 blue = rt::glassTintSigmaA(rt::GlassTint::LightBlue);
  const glm::vec3 amber = rt::glassTintSigmaA(rt::GlassTint::Amber);
  const glm::vec3 clear = rt::glassTintSigmaA(rt::GlassTint::Clear);
  CHECK(blue.x > blue.y && blue.y > blue.z);
  CHECK(amber.z > amber.y && amber.y > amber.x);
  CHECK(approxVec(clear, glm::vec3(0.0f), 1e-6f));
  const rt::Material clamped =
      rt::makeDielectric(1.5f, "clamped", glm::vec3(-1.0f, 0.2f, 0.0f));
  CHECK(clamped.sigmaA.x == 0.0f && approx(clamped.sigmaA.y, 0.2f));

  // 相机光路：球心入射走过直径 2R；斜射走过较短但可计算的弦长。
  auto traceThroughGlass = [](float impact, float ior,
                              const glm::vec3 &glassSigma) {
    rt::Scene scene;
    scene.background = glm::vec3(1.0f);
    const int mat = scene.addMaterial(
        rt::makeDielectric(ior, "absorbing-sphere", glassSigma));
    scene.addSphere(glm::vec3(0.0f), 1.0f, mat);
    rt::RenderSettings settings;
    settings.enableShadows = false;
    rt::Rng rng(7);
    rt::TraceStats stats;
    const rt::Ray ray(glm::vec3(impact, 0.0f, 3.0f),
                      glm::vec3(0.0f, 0.0f, -1.0f));
    return rt::traceRay(scene, ray, 0, settings, rng, &stats);
  };
  // IOR 取 1+1e-5：走“折射率相同直通”分支，隔离吸收项，不混入界面损耗。
  const float transparentIor = 1.00001f;
  const glm::vec3 centerT =
      traceThroughGlass(0.0f, transparentIor, sigma);
  CHECK(approx(centerT.x, 0.25f, 2e-3f));
  CHECK(approx(centerT.y, 1.0f, 1e-3f));
  CHECK(approx(centerT.z, 1.0f, 1e-3f));
  // 偏移 0.6 的平行射线：弦长 = 2√(1−0.6²) = 1.6，T = 2^(−1.6)。
  const glm::vec3 offAxisT =
      traceThroughGlass(0.6f, transparentIor, sigma);
  const float chord = 2.0f * std::sqrt(1.0f - 0.6f * 0.6f);
  CHECK(approx(offAxisT.x, std::pow(2.0f, -chord), 2e-3f));

  // 阴影光路与相机光路共用吸收函数：正入射 IOR=1.5、直径 1 的球。
  rt::Scene shadowScene;
  const int shadowMat = shadowScene.addMaterial(rt::makeDielectric(
      1.5f, "absorbing-shadow-glass", glm::vec3(ln2, 0.0f, 0.0f)));
  shadowScene.addSphere(glm::vec3(0.0f), 0.5f, shadowMat);
  const rt::Ray ray(glm::vec3(-2.0f, 0.0f, 0.0f),
                    glm::vec3(1.0f, 0.0f, 0.0f), 0.0f, 4.0f);
  const glm::vec3 shadowT =
      rt::shadowTransmittance(shadowScene, ray, 4.0f);
  // 0.96² × exp(−ln2 × 1) = 0.4608。
  CHECK(approx(shadowT.x, 0.4608f, 1e-3f));
  CHECK(approx(shadowT.y, 0.9216f, 1e-3f));
  CHECK(approx(shadowT.z, 0.9216f, 1e-3f));
}

// ---------------------------------------------------------------------------
//  14. 步骤 15：黄铜与 GGX 参数
// ---------------------------------------------------------------------------
void testBrassAndGGX() {
  // 纯金属：ambient 常数项不产生漫反射；部分金属度按 (1−metallic) 衰减。
  auto ambientMetal = [](float metallic) {
    rt::Scene scene;
    rt::Material mat = rt::makeMetal(rt::kBrassF0, 0.30f, "metal-test");
    mat.metallic = metallic;
    const int id = scene.addMaterial(mat);
    scene.ambientEnabled = true;
    scene.ambientColor = glm::vec3(0.5f);
    rt::RenderSettings settings;
    settings.enablePointLights = false;
    settings.enableAreaLight = false;
    settings.enableEnvironment = false;
    settings.enableShadows = false;
    rt::Hit hit;
    hit.hit = true;
    hit.position = glm::vec3(0.0f);
    hit.geometricNormal = glm::vec3(0.0f, 0.0f, 1.0f);
    hit.normal = hit.geometricNormal;
    hit.frontFace = true;
    hit.material = id;
    const rt::Ray viewRay(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, -1.0f));
    rt::Rng rng(5);
    return rt::shadeSurface(scene, hit, viewRay, settings, rng, nullptr);
  };
  const glm::vec3 pureAmbient = ambientMetal(1.0f);
  const glm::vec3 halfAmbient = ambientMetal(0.5f);
  const glm::vec3 dielectricAmbient = ambientMetal(0.0f);
  CHECK(approxVec(pureAmbient, glm::vec3(0.0f), 1e-6f));
  CHECK(approxVec(halfAmbient, rt::kBrassF0 * 0.25f, 1e-5f));
  CHECK(approxVec(dielectricAmbient, rt::kBrassF0 * 0.5f, 1e-5f));

  // 粗糙度 0.12 → 0.30 → 0.55 时，离轴位置的高光展宽（f 增大）。
  {
    const glm::vec3 N(0.0f, 0.0f, 1.0f);
    const glm::vec3 V(0.0f, 0.0f, 1.0f);
    const float angle = glm::radians(25.0f);
    const glm::vec3 L(std::sin(angle), 0.0f, std::cos(angle));
    const glm::vec3 f012 = rt::evalDirectBRDF(
        rt::makeMetal(rt::kBrassF0, 0.12f), rt::kBrassF0, N, V, L);
    const glm::vec3 f030 = rt::evalDirectBRDF(
        rt::makeMetal(rt::kBrassF0, 0.30f), rt::kBrassF0, N, V, L);
    const glm::vec3 f055 = rt::evalDirectBRDF(
        rt::makeMetal(rt::kBrassF0, 0.55f), rt::kBrassF0, N, V, L);
    CHECK(f012.x < f030.x && f030.x < f055.x);
  }

  // 掠射附近：分母下限防止除零/NaN。
  {
    const rt::Material mat = rt::makeMetal(rt::kBrassF0, 0.55f);
    const glm::vec3 N(0.0f, 0.0f, 1.0f);
    const glm::vec3 grazing =
        rt::safeNormalize(glm::vec3(1.0f, 0.0f, 1e-6f));
    const glm::vec3 f = rt::evalDirectBRDF(mat, rt::kBrassF0, N, grazing,
                                           grazing);
    CHECK(std::isfinite(f.x) && std::isfinite(f.y) && std::isfinite(f.z));
    CHECK(f.x >= 0.0f && f.y >= 0.0f && f.z >= 0.0f);
  }

  // 黄铜旧参数只保留在 metal 场景的对照开关里；默认是纯金属。
  auto findMaterial = [](rt::Scene &scene, const std::string &name)
      -> rt::Material * {
    for (rt::Material &m : scene.materials) {
      if (m.name == name) {
        return &m;
      }
    }
    return nullptr;
  };
  {
    rt::SceneSetup pure =
        rt::makeMetalScene(0.30f, false);
    rt::Material *m = findMaterial(pure.scene, "brass-ring");
    CHECK(m != nullptr);
    if (m) {
      CHECK(approx(m->roughness, 0.30f));
      CHECK(approx(m->metallic, 1.0f));
      CHECK(approx(m->specularScale, 1.0f));
    }
    rt::SceneSetup legacy =
        rt::makeMetalScene(0.30f, true);
    rt::Material *old = findMaterial(legacy.scene, "brass-ring");
    CHECK(old != nullptr);
    if (old) {
      CHECK(approx(old->roughness, 0.30f));
      CHECK(approx(old->metallic, 0.0f));
      CHECK(approx(old->specularScale, 0.12f));
    }
  }

  // 星图室四个黄铜部件分别设置粗糙度，且全部为纯金属。
  {
    const rt::NightBrassRoughness brass;
    rt::SceneSetup setup = rt::makeNightScene(1.5f, brass);
    const struct {
      const char *name;
      float roughness;
    } expected[] = {
        {"outer-ring-brass", brass.outerRing},
        {"inner-ring-brass", brass.innerRing},
        {"base-brass", brass.base},
        {"mirror-frame-brass", brass.mirrorFrame},
    };
    for (const auto &item : expected) {
      rt::Material *m = findMaterial(setup.scene, item.name);
      CHECK(m != nullptr);
      if (m) {
        CHECK(approx(m->roughness, item.roughness));
        CHECK(approx(m->metallic, 1.0f));
        CHECK(approx(m->specularScale, 1.0f));
      }
    }
    CHECK(approx(brass.outerRing, 0.30f));
    CHECK(approx(brass.innerRing, 0.12f));
    CHECK(approx(brass.base, 0.55f));
    CHECK(approx(brass.mirrorFrame, 0.30f));
  }
}

// ---------------------------------------------------------------------------
//  15. 步骤 16：灯光组合、主灯唯一性与航标辅助光位置
// ---------------------------------------------------------------------------
void testNightLighting() {
  const rt::NightLightingPreset finalPreset =
      rt::nightLightingPreset("final");
  CHECK(finalPreset.mainEnabled && finalPreset.fillEnabled &&
        finalPreset.beaconFillEnabled && finalPreset.backFillEnabled);
  const rt::SceneSetup setup =
      rt::makeNightScene(1.5f, rt::NightBrassRoughness(), finalPreset);
  const rt::Scene &scene = setup.scene;

  CHECK(scene.mainLightPresent);
  CHECK(scene.useAreaLight);
  CHECK(scene.areaLight.enabled);
  CHECK(approx(scene.areaLightPower, finalPreset.mainPower));
  CHECK(approx(scene.areaLight.area(),
               finalPreset.mainSize.x * finalPreset.mainSize.y, 1e-4f));
  CHECK(approxVec(scene.areaLight.center(), finalPreset.mainCenter, 1e-4f));
  CHECK(approxVec(scene.areaLight.totalPower(),
                  finalPreset.mainColor * finalPreset.mainPower, 1e-2f));
  CHECK(approx(setup.recommendedExposure, finalPreset.exposure));
  CHECK(approx(scene.environmentIntensity,
               finalPreset.environmentIntensity));

  CHECK(scene.mainPointLightIndex >= 0);
  CHECK(scene.fillPointLightIndex >= 0);
  CHECK(scene.beaconFillPointLightIndex >= 0);
  CHECK(scene.backFillPointLightIndex >= 0);
  if (scene.mainPointLightIndex >= 0) {
    const rt::PointLight &mainPoint = scene.pointLights[
        static_cast<size_t>(scene.mainPointLightIndex)];
    // 主灯只启用一种：默认面光开启时，同位置主点光必须关闭。
    CHECK(!mainPoint.enabled);
    CHECK(approxVec(mainPoint.position, finalPreset.mainCenter, 1e-5f));
    CHECK(approxVec(mainPoint.intensity,
                    finalPreset.mainColor * finalPreset.mainPower, 1e-2f));
  }
  if (scene.fillPointLightIndex >= 0) {
    CHECK(scene.pointLights[static_cast<size_t>(scene.fillPointLightIndex)]
              .enabled);
  }
  if (scene.beaconFillPointLightIndex >= 0) {
    const rt::PointLight &beaconFill = scene.pointLights[
        static_cast<size_t>(scene.beaconFillPointLightIndex)];
    CHECK(beaconFill.enabled);
    // 辅助光位于灯芯/灯罩外部，而不是旧的灯芯中心。
    const glm::vec3 beaconPos(-3.55f, 1.66f, 2.56f);
    CHECK(glm::length(beaconFill.position - beaconPos) > 0.4f);
    // 它仍在灯柱/灯罩 AABB 之外：用相关材质图元统计灯具包围盒。
    rt::AABB lantern;
    for (const rt::Primitive &p : scene.primitives) {
      const rt::Material &m =
          scene.materials[static_cast<size_t>(p.material)];
      if (m.name == "beacon-core" || m.name == "dark-metal") {
        lantern.expand(p.bounds);
      }
    }
    CHECK(lantern.valid());
    CHECK(beaconFill.position.x > lantern.max.x ||
          beaconFill.position.z > lantern.max.z);
    CHECK(beaconPos.x >= lantern.min.x && beaconPos.x <= lantern.max.x &&
          beaconPos.z >= lantern.min.z && beaconPos.z <= lantern.max.z);

    // 从灯罩侧面看：新位置可见，旧位置被灯芯自身遮挡。
    const glm::vec3 outward =
        rt::safeNormalize(glm::vec3(beaconFill.position.x - beaconPos.x,
                                    0.0f, beaconFill.position.z - beaconPos.z));
    const glm::vec3 sample = beaconPos + outward * 0.25f +
                             glm::vec3(0.0f, 0.05f, 0.0f);
    auto visibleFromSample = [&scene, &sample](const glm::vec3 &target) {
      const glm::vec3 delta = target - sample;
      const float dist = glm::length(delta);
      const rt::Ray ray(sample, delta / dist, 0.0f, dist - 1e-4f);
      return !scene.occluded(ray, ray.tMax);
    };
    CHECK(visibleFromSample(beaconFill.position));
    CHECK(!visibleFromSample(beaconPos));
  }
  if (scene.backFillPointLightIndex >= 0) {
    CHECK(scene.pointLights[static_cast<size_t>(scene.backFillPointLightIndex)]
              .enabled);
  }

  // 预设组合：main 只留主灯，fill 只留冷色补光。
  {
    const rt::SceneSetup mainOnly = rt::makeNightScene(
        1.5f, rt::NightBrassRoughness(), rt::nightLightingPreset("main"));
    CHECK(mainOnly.scene.mainLightPresent);
    CHECK(mainOnly.scene.areaLight.enabled);
    if (mainOnly.scene.fillPointLightIndex >= 0) {
      CHECK(!mainOnly.scene.pointLights[static_cast<size_t>(
                mainOnly.scene.fillPointLightIndex)].enabled);
      CHECK(!mainOnly.scene.pointLights[static_cast<size_t>(
                mainOnly.scene.beaconFillPointLightIndex)].enabled);
      CHECK(!mainOnly.scene.pointLights[static_cast<size_t>(
                mainOnly.scene.backFillPointLightIndex)].enabled);
    }
    const rt::SceneSetup fillOnly = rt::makeNightScene(
        1.5f, rt::NightBrassRoughness(), rt::nightLightingPreset("fill"));
    CHECK(!fillOnly.scene.mainLightPresent);
    CHECK(!fillOnly.scene.areaLight.enabled);
    CHECK(!fillOnly.scene.useAreaLight);
    CHECK(fillOnly.scene.fillPointLightIndex >= 0);
    if (fillOnly.scene.mainPointLightIndex >= 0) {
      CHECK(!fillOnly.scene.pointLights[static_cast<size_t>(
                fillOnly.scene.mainPointLightIndex)].enabled);
    }
    if (fillOnly.scene.fillPointLightIndex >= 0) {
      CHECK(fillOnly.scene.pointLights[static_cast<size_t>(
                fillOnly.scene.fillPointLightIndex)].enabled);
      CHECK(!fillOnly.scene.pointLights[static_cast<size_t>(
                fillOnly.scene.beaconFillPointLightIndex)].enabled);
      CHECK(!fillOnly.scene.pointLights[static_cast<size_t>(
                fillOnly.scene.backFillPointLightIndex)].enabled);
    }
  }
}

// ---------------------------------------------------------------------------
//  16. 步骤 17–20：阴影遍历顺序、SAH 与三后端一致性
// ---------------------------------------------------------------------------
void testBvhExtensions() {
  using rt::Bvh;
  using rt::BvhSplitMode;
  using rt::Scene;

  auto checkTree = [](Scene &scene, int leafSize, bool expectSahUsed,
                      const char *label) {
    Bvh median;
    Bvh sah;
    median.build(scene.primitives, leafSize, BvhSplitMode::Median);
    sah.build(scene.primitives, leafSize, BvhSplitMode::Sah);
    CHECK(median.validate(scene.primitives));
    std::string error;
    const bool valid = sah.validate(scene.primitives, &error);
    CHECK(valid);
    if (!valid) {
      std::printf("  SAH validation failed (%s): %s\n", label, error.c_str());
    }
    CHECK(sah.info.splitMode == BvhSplitMode::Sah);
    CHECK(sah.info.sahUsed == expectSahUsed);
    CHECK(sah.maxTreeDepth() < sah.traversalStackCapacity());
    return std::make_pair(std::move(median), std::move(sah));
  };

  // Single primitive.
  {
    Scene scene;
    const int mat = scene.addMaterial(rt::makeLambert(glm::vec3(0.6f)));
    scene.addSphere(glm::vec3(0.0f), 1.0f, mat);
    auto trees = checkTree(scene, 4, false, "single");
    CHECK(trees.first.nodeCount() == 1);
    CHECK(trees.second.nodeCount() == 1);
  }
  // Coincident centroids: no legal centroid split, direct leaf allowed.
  {
    Scene scene;
    const int mat = scene.addMaterial(rt::makeLambert(glm::vec3(0.6f)));
    for (int i = 0; i < 24; ++i) {
      scene.addSphere(glm::vec3(0.0f), 0.5f, mat);
    }
    auto trees = checkTree(scene, 4, false, "coincident");
    CHECK(trees.first.nodeCount() == 1);
    CHECK(trees.second.nodeCount() == 1);
    CHECK(trees.first.info.maxLeafPrimitives == 24);
    CHECK(trees.second.info.maxLeafPrimitives == 24);
  }
  // Elongated triangles: SAH must actually split and use multiple axes.
  {
    Scene scene;
    const int mat = scene.addMaterial(rt::makeLambert(glm::vec3(0.6f)));
    for (int i = 0; i < 192; ++i) {
      const float x = -20.0f + 0.21f * static_cast<float>(i);
      const float y = 0.013f * static_cast<float>(i % 17);
      const float z = 0.013f * static_cast<float>((i / 17) % 13);
      scene.addTriangle(glm::vec3(x, y, z),
                        glm::vec3(x + 8.0f, y + 0.001f, z),
                        glm::vec3(x + 0.02f, y + 0.003f, z + 0.001f), mat);
    }
    auto trees = checkTree(scene, 4, true, "elongated");
    CHECK(trees.first.nodeCount() > 1);
    CHECK(trees.second.nodeCount() > 1);
    CHECK(trees.second.info.maxLeafPrimitives <= 4 * 4);
  }
  // All primitives lie on a line: parent surface area is zero, so SAH must
  // fall back to the median splitter without dividing by zero.
  {
    Scene scene;
    const int mat = scene.addMaterial(rt::makeLambert(glm::vec3(0.6f)));
    for (int i = 0; i < 64; ++i) {
      const float x = 0.5f * static_cast<float>(i);
      scene.addTriangle(glm::vec3(x, 0.0f, 0.0f),
                        glm::vec3(x + 0.3f, 0.0f, 0.0f),
                        glm::vec3(x + 0.6f, 0.0f, 0.0f), mat);
    }
    auto trees = checkTree(scene, 4, false, "collinear");
    CHECK(trees.first.nodeCount() > 1);
    CHECK(trees.second.nodeCount() > 1);
  }

  // A 3D grid of spheres: compare brute, median and SAH closestHit, and
  // fixed-order vs near-first occlusion. These are the three backends used
  // by Step 20; the per-ray values must agree.
  Scene scene;
  const int sphereMat =
      scene.addMaterial(rt::makeLambert(glm::vec3(0.7f, 0.5f, 0.3f)));
  for (int ix = 0; ix < 4; ++ix) {
    for (int iy = 0; iy < 4; ++iy) {
      for (int iz = 0; iz < 4; ++iz) {
        scene.addSphere(
            glm::vec3(-1.35f + 0.90f * static_cast<float>(ix),
                      0.4f + 0.80f * static_cast<float>(iy),
                      -1.35f + 0.90f * static_cast<float>(iz)),
            0.33f, sphereMat);
      }
    }
  }
  Bvh medianTree;
  Bvh sahTree;
  medianTree.build(scene.primitives, 4, BvhSplitMode::Median);
  sahTree.build(scene.primitives, 4, BvhSplitMode::Sah);
  CHECK(medianTree.validate(scene.primitives));
  CHECK(sahTree.validate(scene.primitives));

  struct HitRec {
    bool hit = false;
    float t = rt::kInfinity;
    int material = -1;
    int primitive = -1;
  };
  auto castAll = [&](bool useBvh, const Bvh *tree,
                     const std::vector<rt::Ray> &rays) {
    scene.useBvh = useBvh;
    if (tree) {
      scene.bvh = *tree;
    }
    std::vector<HitRec> out;
    out.reserve(rays.size());
    for (const rt::Ray &ray : rays) {
      HitRec rec;
      rt::Hit hit;
      if (scene.closestHit(ray, hit, nullptr)) {
        rec.hit = true;
        rec.t = hit.t;
        rec.material = hit.material;
        rec.primitive = hit.primitive;
      }
      out.push_back(rec);
    }
    return out;
  };
  auto sameHit = [](const HitRec &a, const HitRec &b) {
    if (a.hit != b.hit) return false;
    if (!a.hit) return true;
    return a.material == b.material && a.primitive == b.primitive &&
           std::fabs(a.t - b.t) <= 1e-5f;
  };

  rt::Rng rng(2026, 0xB5297A4DULL);
  std::vector<rt::Ray> cameraRays;
  for (int i = 0; i < 192; ++i) {
    const glm::vec3 origin(
        (rng.nextFloat() * 2.0f - 1.0f) * 2.5f,
        1.5f + (rng.nextFloat() * 2.0f - 1.0f) * 1.6f,
        4.5f + rng.nextFloat() * 0.5f);
    const glm::vec3 target(
        (rng.nextFloat() * 2.0f - 1.0f) * 1.6f,
        1.5f + (rng.nextFloat() * 2.0f - 1.0f) * 1.2f,
        (rng.nextFloat() * 2.0f - 1.0f) * 1.6f);
    cameraRays.emplace_back(origin, rt::safeNormalize(target - origin),
                            1e-4f, 100.0f);
  }
  const std::vector<HitRec> bruteHits = castAll(false, nullptr, cameraRays);
  const std::vector<HitRec> medianHits =
      castAll(true, &medianTree, cameraRays);
  const std::vector<HitRec> sahHits = castAll(true, &sahTree, cameraRays);
  int medianHitMismatch = 0;
  int sahHitMismatch = 0;
  int sahMedianHitMismatch = 0;
  for (size_t i = 0; i < cameraRays.size(); ++i) {
    if (!sameHit(bruteHits[i], medianHits[i])) ++medianHitMismatch;
    if (!sameHit(bruteHits[i], sahHits[i])) ++sahHitMismatch;
    if (!sameHit(medianHits[i], sahHits[i])) ++sahMedianHitMismatch;
  }
  CHECK(medianHitMismatch == 0);
  CHECK(sahHitMismatch == 0);
  CHECK(sahMedianHitMismatch == 0);

  // Fixed order vs near-first ordering on the same median tree.
  std::vector<rt::Ray> shadowRays;
  for (int i = 0; i < 256; ++i) {
    const glm::vec3 origin(
        (rng.nextFloat() * 2.0f - 1.0f) * 2.0f,
        0.2f + rng.nextFloat() * 2.5f,
        (rng.nextFloat() * 2.0f - 1.0f) * 2.0f);
    const glm::vec3 target(
        (rng.nextFloat() * 2.0f - 1.0f) * 2.5f,
        5.0f + rng.nextFloat() * 2.0f,
        2.0f + (rng.nextFloat() * 2.0f - 1.0f) * 2.0f);
    const glm::vec3 delta = target - origin;
    const float distance = glm::length(delta);
    shadowRays.emplace_back(origin, delta / distance, 1e-4f,
                            distance - 1e-4f);
  }
  scene.useBvh = false;
  std::vector<unsigned char> bruteOccluded(shadowRays.size(), 0);
  for (size_t i = 0; i < shadowRays.size(); ++i) {
    bruteOccluded[i] =
        scene.occluded(shadowRays[i], shadowRays[i].tMax, nullptr) ? 1 : 0;
  }
  scene.useBvh = true;
  scene.bvh = medianTree;
  std::vector<unsigned char> fixedOccluded(shadowRays.size(), 0);
  std::vector<unsigned char> nearOccluded(shadowRays.size(), 0);
  scene.bvhNearFirstOcclusion = false;
  for (size_t i = 0; i < shadowRays.size(); ++i) {
    fixedOccluded[i] =
        scene.occluded(shadowRays[i], shadowRays[i].tMax, nullptr) ? 1 : 0;
  }
  scene.bvhNearFirstOcclusion = true;
  for (size_t i = 0; i < shadowRays.size(); ++i) {
    nearOccluded[i] =
        scene.occluded(shadowRays[i], shadowRays[i].tMax, nullptr) ? 1 : 0;
  }
  int fixedMismatch = 0;
  int nearMismatch = 0;
  int fixedNearMismatch = 0;
  int occludedCount = 0;
  for (size_t i = 0; i < shadowRays.size(); ++i) {
    if (fixedOccluded[i] != bruteOccluded[i]) ++fixedMismatch;
    if (nearOccluded[i] != bruteOccluded[i]) ++nearMismatch;
    if (fixedOccluded[i] != nearOccluded[i]) ++fixedNearMismatch;
    if (bruteOccluded[i]) ++occludedCount;
  }
  CHECK(fixedMismatch == 0);
  CHECK(nearMismatch == 0);
  CHECK(fixedNearMismatch == 0);
  CHECK(occludedCount > 0);
}

// ---------------------------------------------------------------------------
//  17. 步骤 19：行/分块调度与线程数不改变结果
// ---------------------------------------------------------------------------
void testScheduling() {
  using rt::RenderSchedule;
  rt::SceneSetup setup =
      rt::makeTransmissionShadowScene(1.5f, true, glm::vec3(0.0f));
  setup.scene.buildBvh(4, rt::BvhSplitMode::Median);
  const int width = 96;
  const int height = 54;
  setup.camera.setViewport(width, height);

  rt::RenderSettings base;
  base.width = width;
  base.height = height;
  base.spp = 2;
  base.threads = 1;
  base.seed = 91;
  base.enableShadows = true;
  base.enableMirror = true;
  base.enableGlass = true;
  base.enablePointLights = true;
  base.enableAreaLight = false;
  base.enableEnvironment = false;
  base.shadowMode = rt::ShadowMode::Transmissive;
  base.maxDepth = 6;
  base.schedule = RenderSchedule::Rows;

  rt::Film reference;
  rt::RenderStats referenceStats;
  rt::renderImage(setup.scene, setup.camera, base, reference, referenceStats);
  CHECK(referenceStats.cameraRays ==
        static_cast<uint64_t>(width) * height * base.spp);

  auto equalFilms = [](const rt::Film &a, const rt::Film &b) {
    if (a.width != b.width || a.height != b.height ||
        a.pixels.size() != b.pixels.size()) {
      return false;
    }
    for (size_t i = 0; i < a.pixels.size(); ++i) {
      if (a.pixels[i].x != b.pixels[i].x ||
          a.pixels[i].y != b.pixels[i].y ||
          a.pixels[i].z != b.pixels[i].z) {
        return false;
      }
    }
    return true;
  };

  const RenderSchedule schedules[] = {
      RenderSchedule::Rows, RenderSchedule::Tiles16x16,
      RenderSchedule::Tiles32x16};
  const int threadCounts[] = {1, 4, 0};
  int equalConfigs = 0;
  for (RenderSchedule schedule : schedules) {
    for (int threads : threadCounts) {
      rt::RenderSettings settings = base;
      settings.schedule = schedule;
      settings.threads = threads;
      rt::Film film;
      rt::RenderStats stats;
      rt::renderImage(setup.scene, setup.camera, settings, film, stats);
      CHECK(equalFilms(reference, film));
      CHECK(stats.cameraRays == referenceStats.cameraRays);
      if (equalFilms(reference, film)) {
        ++equalConfigs;
      }
    }
  }
  CHECK(equalConfigs == 9);

  // Progressive reuse with the tiled schedule must equal a direct 2-spp
  // render; all passes use deterministic pixel/sample streams.
  rt::Progressive progressive;
  rt::Film raw;
  rt::Film display;
  std::atomic<bool> cancel{false};
  rt::RenderSettings progressiveSettings = base;
  progressiveSettings.threads = 4;
  progressiveSettings.schedule = RenderSchedule::Tiles16x16;
  for (int pass = 0; pass < 2; ++pass) {
    progressive.step(setup.scene, setup.camera, progressiveSettings, false,
                     raw, display, cancel, false, false);
  }
  CHECK(equalFilms(reference, raw));
  CHECK(progressive.samples ==
        static_cast<uint64_t>(width) * height * base.spp);
  CHECK(progressive.lastTiming.totalMs > 0.0);
  CHECK(progressive.lastTiming.renderMs > 0.0);
  CHECK(progressive.lastTiming.traceMs > 0.0);
  CHECK(progressive.lastTiming.threads >= 1);
}

}  // namespace

int main() {
  std::printf("== rt_selftest (steps 1-20) ==\n");
  testCamera();
  testSphere();
  testTriangle();
  testAABB();
  testSampling();
  testShadows();
  testReflectionRefraction();
  testRecursionFinite();
  testEnvironment();
  testBvhConsistency();
  testGGXAndAreaLight();
  testCylinderCaps();
  testShadowTransmission();
  testGlassAbsorption();
  testBrassAndGGX();
  testNightLighting();
  testBvhExtensions();
  testScheduling();

  std::printf("checks: %d, failures: %d\n", g_checks, g_failures);
  if (g_failures == 0) {
    std::printf("ALL PASS\n");
  }
  return g_failures;
}
