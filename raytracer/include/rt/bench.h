// ============================================================================
//  rt/bench.h  —— 暴力 vs BVH 的射线级基准（步骤 7）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. 用固定种子预生成一批相机射线（默认 4,096 条），暴力与 BVH 使用
//     **完全相同**的射线；
//  2. 对每条射线比较：命中/未命中、最近距离 t、材质编号、图元编号；
//     对每个命中点再发一条固定方向的遮挡射线，比较 occluded 结果；
//  3. 记录 BVH 建树时间、暴力/追踪时间、图元测试数、AABB 测试数、
//     加速比，并写出 CSV；
//  4. 计时策略：先预热 1 次，再测 reps 次（默认 5），取中位数。
//
//  为什么用射线级基准
//  ---------------------------------------------------------------------------
//  1/4/16 只手的规模到 279,168 个三角形，暴力整帧渲染太慢；而固定 4,096
//  条射线既能覆盖画面（分层采样），又能在可接受时间内重复 5 次。整帧性能
//  另由 render 命令记录（BVH 在 1 只手上约 40ms）。
// ============================================================================

#pragma once

#include "rt/camera.h"
#include "rt/core.h"
#include "rt/mesh.h"
#include "rt/sampling.h"
#include "rt/scene.h"
#include "rt/scenes.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

namespace rt {

// ---------------------------------------------------------------------------
//  单条射线的比较结果
// ---------------------------------------------------------------------------
struct BenchRayResult {
  bool hit = false;
  float t = kInfinity;
  int material = -1;
  int primitive = -1;
  bool occluded = false;
};

// ---------------------------------------------------------------------------
//  一组规模的结果
// ---------------------------------------------------------------------------
struct BenchRow {
  int hands = 0;
  int triangles = 0;
  int rays = 0;
  int repetitions = 0;

  double buildMs = 0.0;
  double bruteMs = 0.0;   // 中位数
  double bvhMs = 0.0;     // 中位数
  double speedup = 0.0;

  double brutePrimPerRay = 0.0;
  double bvhPrimPerRay = 0.0;
  double bruteAabbPerRay = 0.0;
  double bvhAabbPerRay = 0.0;

  bool identical = false;
  int mismatches = 0;
};

// ---------------------------------------------------------------------------
//  生成基准射线
// ---------------------------------------------------------------------------
//  分层采样：把画面切成 cols×rows 个格子，每格随机取一点，
//  保证 4,096 条射线覆盖整个相机视锥，而不是聚在中心。
// ---------------------------------------------------------------------------
inline std::vector<Ray> makeBenchRays(const Camera &camera, int rayCount,
                                      uint64_t seed) {
  std::vector<Ray> rays;
  rays.reserve(static_cast<size_t>(rayCount));

  const float aspect = static_cast<float>(camera.width) /
                       static_cast<float>(camera.height);
  const int cols = std::max(
      1, static_cast<int>(std::sqrt(static_cast<float>(rayCount) * aspect)));
  const int rows = std::max(1, (rayCount + cols - 1) / cols);

  Rng rng(seed, 0x9E3779B9ULL);
  for (int i = 0; i < rayCount; ++i) {
    const int cx = i % cols;
    const int cy = (i / cols) % rows;
    const float x =
        (static_cast<float>(cx) + rng.nextFloat()) / cols * camera.width;
    const float y =
        (static_cast<float>(cy) + rng.nextFloat()) / rows * camera.height;
    rays.push_back(camera.generateRay(x, y, 0.0f, 0.0f));
  }
  return rays;
}

// ---------------------------------------------------------------------------
//  对一条主射线做“最近命中 + 一条遮挡查询”
// ---------------------------------------------------------------------------
//  遮挡射线方向固定为左上后方；长度 100，足够覆盖测试场景。
//  这样两种后端都要同时执行 closestHit 与 occluded，比较口径一致。
// ---------------------------------------------------------------------------
inline BenchRayResult evaluateRay(const Scene &scene, const Ray &ray,
                                  TraceStats &stats) {
  BenchRayResult result;
  Hit hit;
  result.hit = scene.closestHit(ray, hit, &stats);
  if (result.hit) {
    result.t = hit.t;
    result.material = hit.material;
    result.primitive = hit.primitive;

    // 朝向观察者一侧的几何法线，避免阴影射线从表面内部出发。
    const glm::vec3 N = hit.frontFace ? hit.geometricNormal
                                      : -hit.geometricNormal;
    const glm::vec3 L = safeNormalize(glm::vec3(-0.4f, 1.0f, 0.3f));
    const Ray shadow(hit.position + N * kRayOffset, L, kRayOffset, 100.0f);
    stats.shadowRays += 1;
    result.occluded = scene.occluded(shadow, shadow.tMax, &stats);
  }
  return result;
}

// 比较两条结果是否一致。
inline bool sameBenchResult(const BenchRayResult &a, const BenchRayResult &b) {
  if (a.hit != b.hit) {
    return false;
  }
  if (!a.hit) {
    return a.occluded == b.occluded;
  }
  if (std::fabs(a.t - b.t) > 1e-4f) {
    return false;
  }
  if (a.material != b.material) {
    return false;
  }
  // 两种后端使用相同的精确距离与并列规则，同一射线应选到同一图元。
  if (a.primitive != b.primitive) {
    return false;
  }
  return a.occluded == b.occluded;
}

// 运行一次查询，返回耗时（毫秒）与统计。
inline double runBenchPass(Scene &scene, bool useBvh,
                           const std::vector<Ray> &rays,
                           std::vector<BenchRayResult> *results,
                           TraceStats &stats) {
  scene.useBvh = useBvh;
  const auto t0 = std::chrono::high_resolution_clock::now();
  for (size_t i = 0; i < rays.size(); ++i) {
    const BenchRayResult r = evaluateRay(scene, rays[i], stats);
    if (results) {
      (*results)[i] = r;
    }
  }
  const auto t1 = std::chrono::high_resolution_clock::now();
  return std::chrono::duration<double, std::milli>(t1 - t0).count();
}

// 中位数（会复制并排序，输入规模很小）。
inline double median(std::vector<double> v) {
  if (v.empty()) {
    return 0.0;
  }
  std::sort(v.begin(), v.end());
  const size_t n = v.size();
  return (n % 2 == 1) ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

// ---------------------------------------------------------------------------
//  benchmarkHandArray：对 1/4/16 只手做基准
// ---------------------------------------------------------------------------
//  options：
//    rayCount     —— 每条后端的射线数（默认 4096）
//    repetitions  —— 计时重复次数（默认 5）
//    width/height —— 相机视口（默认 800×450）
//    seed         —— 固定随机种子
// ---------------------------------------------------------------------------
inline std::vector<BenchRow> benchmarkHandArray(
    const TriangleMesh &mesh, const std::vector<int> &handCounts, int rayCount,
    int repetitions, int width, int height, uint64_t seed) {
  std::vector<BenchRow> rows;
  rows.reserve(handCounts.size());

  for (int hands : handCounts) {
    SceneSetup setup = makeHandArrayScene(mesh, hands);
    Scene &scene = setup.scene;

    Camera camera = setup.camera;
    camera.setViewport(width, height);

    const std::vector<Ray> rays = makeBenchRays(camera, rayCount, seed);

    // 建树时间只测一次；此时场景还没有 BVH。
    scene.buildBvh(6);
    const double buildMs = scene.bvhBuildMs;

    // ---------------------------------------------------------------------
    //  正确性：各跑一次并保存全部结果
    // ---------------------------------------------------------------------
    std::vector<BenchRayResult> bruteResults(rays.size());
    std::vector<BenchRayResult> bvhResults(rays.size());
    TraceStats bruteStats;
    TraceStats bvhStats;

    runBenchPass(scene, false, rays, &bruteResults, bruteStats);
    runBenchPass(scene, true, rays, &bvhResults, bvhStats);

    int mismatches = 0;
    for (size_t i = 0; i < rays.size(); ++i) {
      if (!sameBenchResult(bruteResults[i], bvhResults[i])) {
        ++mismatches;
      }
    }

    // ---------------------------------------------------------------------
    //  计时：先预热一次 BVH，再重复 reps 次，取中位数。
    //  暴力与 BVH 使用同样的 repetitions。
    // ---------------------------------------------------------------------
    TraceStats warmStats;
    runBenchPass(scene, true, rays, nullptr, warmStats);

    std::vector<double> bruteTimes;
    std::vector<double> bvhTimes;
    bruteTimes.reserve(static_cast<size_t>(repetitions));
    bvhTimes.reserve(static_cast<size_t>(repetitions));

    for (int rep = 0; rep < repetitions; ++rep) {
      TraceStats s;
      bruteTimes.push_back(runBenchPass(scene, false, rays, nullptr, s));
      TraceStats s2;
      bvhTimes.push_back(runBenchPass(scene, true, rays, nullptr, s2));
    }

    const double bruteMs = median(bruteTimes);
    const double bvhMs = median(bvhTimes);

    BenchRow row;
    row.hands = hands;
    row.triangles = static_cast<int>(scene.primitives.size());
    row.rays = rayCount;
    row.repetitions = repetitions;
    row.buildMs = buildMs;
    row.bruteMs = bruteMs;
    row.bvhMs = bvhMs;
    row.speedup = (bvhMs > 1e-9) ? (bruteMs / bvhMs) : 0.0;
    row.brutePrimPerRay =
        static_cast<double>(bruteStats.primitiveTests) / rays.size();
    row.bvhPrimPerRay =
        static_cast<double>(bvhStats.primitiveTests) / rays.size();
    row.bruteAabbPerRay =
        static_cast<double>(bruteStats.aabbTests) / rays.size();
    row.bvhAabbPerRay =
        static_cast<double>(bvhStats.aabbTests) / rays.size();
    row.mismatches = mismatches;
    row.identical = (mismatches == 0);

    rows.push_back(row);

    std::cout << "hands=" << hands << " triangles=" << row.triangles
              << " build=" << std::fixed << std::setprecision(2)
              << row.buildMs << "ms brute=" << row.bruteMs
              << "ms bvh=" << row.bvhMs << "ms speedup=" << row.speedup
              << "x mismatches=" << row.mismatches << "\n";
  }

  return rows;
}

// ---------------------------------------------------------------------------
//  写 CSV
// ---------------------------------------------------------------------------
inline bool writeBenchCsv(const std::string &path,
                          const std::vector<BenchRow> &rows,
                          std::string &error) {
  std::ofstream out(path);
  if (!out) {
    error = "cannot open " + path;
    return false;
  }

  out << "hands,triangles,rays,repetitions,"
         "build_ms,brute_ms,bvh_ms,speedup,"
         "brute_prim_tests_per_ray,bvh_prim_tests_per_ray,"
         "brute_aabb_tests_per_ray,bvh_aabb_tests_per_ray,"
         "identical,mismatches\n";
  out << std::fixed << std::setprecision(3);
  for (const BenchRow &r : rows) {
    out << r.hands << ',' << r.triangles << ',' << r.rays << ','
        << r.repetitions << ',' << r.buildMs << ',' << r.bruteMs << ','
        << r.bvhMs << ',' << r.speedup << ',' << r.brutePrimPerRay << ','
        << r.bvhPrimPerRay << ',' << r.bruteAabbPerRay << ','
        << r.bvhAabbPerRay << ',' << (r.identical ? 1 : 0) << ','
        << r.mismatches << '\n';
  }
  return static_cast<bool>(out);
}

}  // namespace rt
