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
#include "rt/integrator.h"
#include "rt/mesh.h"
#include "rt/night_scene.h"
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

// ============================================================================
//  Step 17: occlusion traversal benchmark
// ============================================================================
//  Fires fixed surface-to-light rays from the table, the instrument base and
//  the back wall. Brute force, the old fixed-order BVH stack, and near-first
//  BVH occlusion must return the same booleans; visit counts and timings show
//  the effect of near-first traversal.
// ============================================================================
struct OcclusionRayBench {
  std::string surface;
  bool bruteOccluded = false;
  bool fixedOccluded = false;
  bool nearOccluded = false;
  uint64_t brutePrim = 0;
  uint64_t fixedAabb = 0;
  uint64_t fixedPrim = 0;
  uint64_t nearAabb = 0;
  uint64_t nearPrim = 0;
};

struct OcclusionGroupBench {
  std::string surface;
  int rays = 0;
  double bruteMs = 0.0;
  double fixedMs = 0.0;
  double nearMs = 0.0;
  double brutePrimPerRay = 0.0;
  double fixedAabbPerRay = 0.0;
  double fixedPrimPerRay = 0.0;
  double nearAabbPerRay = 0.0;
  double nearPrimPerRay = 0.0;
  int fixedMismatchesVsBrute = 0;
  int nearMismatchesVsBrute = 0;
  int fixedVsNearMismatches = 0;
};

struct ClosestQueryBench {
  int rays = 0;
  int reps = 0;
  double bruteMs = 0.0;
  double bvhMs = 0.0;
  double speedup = 0.0;
  double brutePrimPerRay = 0.0;
  double bvhPrimPerRay = 0.0;
  double bvhAabbPerRay = 0.0;
  int mismatches = 0;
};

struct OcclusionBenchmark {
  int raysPerGroup = 0;
  int reps = 0;
  std::vector<OcclusionRayBench> rays;
  std::vector<OcclusionGroupBench> groups;
  ClosestQueryBench closest;
};

inline OcclusionBenchmark benchmarkOcclusions(
    Scene &scene, const Camera &camera, int raysPerGroup, int closestRayCount,
    int repetitions, uint64_t seed) {
  OcclusionBenchmark result;
  result.raysPerGroup = raysPerGroup;
  result.reps = repetitions;

  if (!scene.bvh.valid()) {
    scene.buildBvh(6);
  }
  const bool oldUseBvh = scene.useBvh;
  const bool oldNearFirst = scene.bvhNearFirstOcclusion;

  std::vector<Ray> shadowRays;
  std::vector<std::string> surfaces;
  // Group ranges are contiguous in shadowRays/result.rays.
  struct Range {
    std::string surface;
    int first;
    int count;
  };
  std::vector<Range> ranges;

  Rng rng(seed, 0xC2B2AE3DULL);
  auto lightTarget = [&]() {
    if (scene.areaLight.area() > 1e-9f) {
      return scene.areaLight.samplePoint(rng.nextFloat(), rng.nextFloat());
    }
    if (scene.mainPointLightIndex >= 0 &&
        scene.mainPointLightIndex < static_cast<int>(scene.pointLights.size())) {
      return scene.pointLights[static_cast<size_t>(scene.mainPointLightIndex)]
          .position;
    }
    if (!scene.pointLights.empty()) {
      return scene.pointLights[0].position;
    }
    return scene.areaLight.center();
  };
  auto addShadowRay = [&](const std::string &surface, const glm::vec3 &point,
                          const glm::vec3 &normal) {
    const glm::vec3 origin = point + safeNormalize(normal) * kRayOffset;
    const glm::vec3 target = lightTarget();
    const glm::vec3 delta = target - origin;
    const float distance = glm::length(delta);
    if (distance <= 2.0f * kRayOffset) {
      return;
    }
    OcclusionRayBench record;
    record.surface = surface;
    result.rays.push_back(record);
    shadowRays.emplace_back(origin, delta / distance, kRayOffset,
                            distance - kRayOffset);
    surfaces.push_back(surface);
  };

  // Table: top surface y=0, foreground strip to keep origins out of props.
  {
    const int first = static_cast<int>(shadowRays.size());
    for (int i = 0; i < raysPerGroup; ++i) {
      const float x = -3.0f + 6.0f * rng.nextFloat();
      const float z = 0.30f + 1.20f * rng.nextFloat();
      addShadowRay("table", glm::vec3(x, 0.0f, z), glm::vec3(0.0f, 1.0f, 0.0f));
    }
    ranges.push_back({"table", first,
                      static_cast<int>(shadowRays.size()) - first});
  }
  // Instrument base: side wall of the lower brass cylinder.
  {
    const int first = static_cast<int>(shadowRays.size());
    for (int i = 0; i < raysPerGroup; ++i) {
      const float angle = kTwoPi * rng.nextFloat();
      const float y = 0.005f + 0.09f * rng.nextFloat();
      const glm::vec3 normal(std::cos(angle), 0.0f, std::sin(angle));
      const glm::vec3 point(0.62f + 0.26f * normal.x, y,
                            0.10f + 0.26f * normal.z);
      addShadowRay("base", point, normal);
    }
    ranges.push_back({"base", first,
                      static_cast<int>(shadowRays.size()) - first});
  }
  // Back wall: front face z=-2.72, normal +Z.
  {
    const int first = static_cast<int>(shadowRays.size());
    for (int i = 0; i < raysPerGroup; ++i) {
      const float x = -4.5f + 9.0f * rng.nextFloat();
      const float y = 0.2f + 4.3f * rng.nextFloat();
      addShadowRay("wall", glm::vec3(x, y, -2.72f), glm::vec3(0.0f, 0.0f, 1.0f));
    }
    ranges.push_back({"wall", first,
                      static_cast<int>(shadowRays.size()) - first});
  }

  const size_t n = shadowRays.size();
  auto runOcclusion = [&](bool useBvh, bool nearFirst,
                          std::vector<unsigned char> &occluded,
                          std::vector<uint64_t> &aabbTests,
                          std::vector<uint64_t> &primitiveTests) {
    scene.useBvh = useBvh;
    scene.bvhNearFirstOcclusion = nearFirst;
    occluded.assign(n, 0);
    aabbTests.assign(n, 0);
    primitiveTests.assign(n, 0);
    for (size_t i = 0; i < n; ++i) {
      TraceStats stats;
      occluded[i] = scene.occluded(shadowRays[i], shadowRays[i].tMax, &stats)
                        ? 1
                        : 0;
      aabbTests[i] = stats.aabbTests;
      primitiveTests[i] = stats.primitiveTests;
    }
  };

  std::vector<unsigned char> bruteOcc, fixedOcc, nearOcc;
  std::vector<uint64_t> bruteAabb, fixedAabb, nearAabb;
  std::vector<uint64_t> brutePrim, fixedPrim, nearPrim;
  runOcclusion(false, true, bruteOcc, bruteAabb, brutePrim);
  runOcclusion(true, false, fixedOcc, fixedAabb, fixedPrim);
  runOcclusion(true, true, nearOcc, nearAabb, nearPrim);

  auto timedGroup = [&](bool useBvh, bool nearFirst, const Range &range) {
    scene.useBvh = useBvh;
    scene.bvhNearFirstOcclusion = nearFirst;
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = range.first; i < range.first + range.count; ++i) {
      TraceStats stats;
      (void)scene.occluded(shadowRays[static_cast<size_t>(i)],
                           shadowRays[static_cast<size_t>(i)].tMax, &stats);
    }
    const auto t1 = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
  };

  // Warm up all three query shapes once before timing.
  for (const Range &range : ranges) {
    (void)timedGroup(false, true, range);
    (void)timedGroup(true, false, range);
    (void)timedGroup(true, true, range);
  }
  std::vector<std::vector<double>> bruteTimes(ranges.size());
  std::vector<std::vector<double>> fixedTimes(ranges.size());
  std::vector<std::vector<double>> nearTimes(ranges.size());
  for (int rep = 0; rep < repetitions; ++rep) {
    for (size_t g = 0; g < ranges.size(); ++g) {
      bruteTimes[g].push_back(timedGroup(false, true, ranges[g]));
      fixedTimes[g].push_back(timedGroup(true, false, ranges[g]));
      nearTimes[g].push_back(timedGroup(true, true, ranges[g]));
    }
  }

  for (size_t g = 0; g < ranges.size(); ++g) {
    const Range &range = ranges[g];
    OcclusionGroupBench group;
    group.surface = range.surface;
    group.rays = range.count;
    group.bruteMs = median(bruteTimes[g]);
    group.fixedMs = median(fixedTimes[g]);
    group.nearMs = median(nearTimes[g]);
    uint64_t brutePrimSum = 0;
    uint64_t fixedAabbSum = 0;
    uint64_t fixedPrimSum = 0;
    uint64_t nearAabbSum = 0;
    uint64_t nearPrimSum = 0;
    for (int i = range.first; i < range.first + range.count; ++i) {
      const size_t index = static_cast<size_t>(i);
      OcclusionRayBench &record = result.rays[index];
      record.bruteOccluded = bruteOcc[index] != 0;
      record.fixedOccluded = fixedOcc[index] != 0;
      record.nearOccluded = nearOcc[index] != 0;
      record.brutePrim = brutePrim[index];
      record.fixedAabb = fixedAabb[index];
      record.fixedPrim = fixedPrim[index];
      record.nearAabb = nearAabb[index];
      record.nearPrim = nearPrim[index];

      brutePrimSum += brutePrim[index];
      fixedAabbSum += fixedAabb[index];
      fixedPrimSum += fixedPrim[index];
      nearAabbSum += nearAabb[index];
      nearPrimSum += nearPrim[index];
      if (fixedOcc[index] != bruteOcc[index]) {
        ++group.fixedMismatchesVsBrute;
      }
      if (nearOcc[index] != bruteOcc[index]) {
        ++group.nearMismatchesVsBrute;
      }
      if (fixedOcc[index] != nearOcc[index]) {
        ++group.fixedVsNearMismatches;
      }
    }
    const double invRays =
        range.count > 0 ? 1.0 / static_cast<double>(range.count) : 0.0;
    group.brutePrimPerRay = static_cast<double>(brutePrimSum) * invRays;
    group.fixedAabbPerRay = static_cast<double>(fixedAabbSum) * invRays;
    group.fixedPrimPerRay = static_cast<double>(fixedPrimSum) * invRays;
    group.nearAabbPerRay = static_cast<double>(nearAabbSum) * invRays;
    group.nearPrimPerRay = static_cast<double>(nearPrimSum) * invRays;
    result.groups.push_back(group);
  }

  // Separate closest-hit timing (same traversal policy for fixed/near variants;
  // closestHit itself has always used near-first ordering).
  if (closestRayCount > 0) {
    const std::vector<Ray> cameraRays =
        makeBenchRays(camera, closestRayCount, seed ^ 0x9E3779B97F4A7C15ULL);
    auto runClosest = [&](bool useBvh, std::vector<BenchRayResult> *out,
                          TraceStats &stats) {
      scene.useBvh = useBvh;
      stats.reset();
      if (out) {
        out->assign(cameraRays.size(), BenchRayResult());
      }
      for (size_t i = 0; i < cameraRays.size(); ++i) {
        Hit hit;
        BenchRayResult r;
        r.hit = scene.closestHit(cameraRays[i], hit, &stats);
        if (r.hit) {
          r.t = hit.t;
          r.material = hit.material;
          r.primitive = hit.primitive;
        }
        if (out) {
          (*out)[i] = r;
        }
      }
    };
    std::vector<BenchRayResult> bruteResults, bvhResults;
    TraceStats bruteStats, bvhStats;
    scene.useBvh = false;
    runClosest(false, &bruteResults, bruteStats);
    runClosest(true, &bvhResults, bvhStats);
    int mismatches = 0;
    for (size_t i = 0; i < bruteResults.size(); ++i) {
      if (!sameBenchResult(bruteResults[i], bvhResults[i])) {
        ++mismatches;
      }
    }
    TraceStats warm;
    runClosest(false, nullptr, warm);
    runClosest(true, nullptr, warm);
    std::vector<double> bruteTimesClosest, bvhTimesClosest;
    for (int rep = 0; rep < repetitions; ++rep) {
      const auto t0 = std::chrono::steady_clock::now();
      runClosest(false, nullptr, warm);
      const auto t1 = std::chrono::steady_clock::now();
      bruteTimesClosest.push_back(
          std::chrono::duration<double, std::milli>(t1 - t0).count());
      const auto t2 = std::chrono::steady_clock::now();
      runClosest(true, nullptr, warm);
      const auto t3 = std::chrono::steady_clock::now();
      bvhTimesClosest.push_back(
          std::chrono::duration<double, std::milli>(t3 - t2).count());
    }
    ClosestQueryBench closest;
    closest.rays = closestRayCount;
    closest.reps = repetitions;
    closest.bruteMs = median(bruteTimesClosest);
    closest.bvhMs = median(bvhTimesClosest);
    closest.speedup =
        closest.bvhMs > 1e-9 ? closest.bruteMs / closest.bvhMs : 0.0;
    closest.mismatches = mismatches;
    const double invRays = 1.0 / static_cast<double>(closestRayCount);
    closest.brutePrimPerRay =
        static_cast<double>(bruteStats.primitiveTests) * invRays;
    closest.bvhPrimPerRay =
        static_cast<double>(bvhStats.primitiveTests) * invRays;
    closest.bvhAabbPerRay =
        static_cast<double>(bvhStats.aabbTests) * invRays;
    result.closest = closest;
  }

  scene.useBvh = oldUseBvh;
  scene.bvhNearFirstOcclusion = oldNearFirst;
  return result;
}

inline bool writeOcclusionSummaryCsv(const std::string &path,
                                     const OcclusionBenchmark &benchmark,
                                     std::string &error) {
  std::ofstream out(path);
  if (!out) {
    error = "cannot open " + path;
    return false;
  }
  out << "surface,rays,reps,brute_ms,fixed_ms,near_ms,"
         "fixed_speedup_vs_brute,near_speedup_vs_brute,"
         "brute_prim_per_ray,fixed_aabb_per_ray,fixed_prim_per_ray,"
         "near_aabb_per_ray,near_prim_per_ray,"
         "fixed_mismatches_vs_brute,near_mismatches_vs_brute,"
         "fixed_vs_near_mismatches\n";
  out << std::fixed << std::setprecision(4);
  for (const OcclusionGroupBench &g : benchmark.groups) {
    const double fixedSpeedup = g.fixedMs > 1e-9 ? g.bruteMs / g.fixedMs : 0.0;
    const double nearSpeedup = g.nearMs > 1e-9 ? g.bruteMs / g.nearMs : 0.0;
    out << g.surface << ',' << g.rays << ',' << benchmark.reps << ','
        << g.bruteMs << ',' << g.fixedMs << ',' << g.nearMs << ','
        << fixedSpeedup << ',' << nearSpeedup << ','
        << g.brutePrimPerRay << ',' << g.fixedAabbPerRay << ','
        << g.fixedPrimPerRay << ',' << g.nearAabbPerRay << ','
        << g.nearPrimPerRay << ',' << g.fixedMismatchesVsBrute << ','
        << g.nearMismatchesVsBrute << ',' << g.fixedVsNearMismatches << '\n';
  }
  return static_cast<bool>(out);
}

inline bool writeOcclusionRaysCsv(const std::string &path,
                                  const OcclusionBenchmark &benchmark,
                                  std::string &error) {
  std::ofstream out(path);
  if (!out) {
    error = "cannot open " + path;
    return false;
  }
  out << "ray,surface,brute_occluded,fixed_occluded,near_occluded,"
         "brute_prim_tests,fixed_aabb_tests,fixed_prim_tests,"
         "near_aabb_tests,near_prim_tests\n";
  for (size_t i = 0; i < benchmark.rays.size(); ++i) {
    const OcclusionRayBench &r = benchmark.rays[i];
    out << i << ',' << r.surface << ','
        << (r.bruteOccluded ? 1 : 0) << ',' << (r.fixedOccluded ? 1 : 0)
        << ',' << (r.nearOccluded ? 1 : 0) << ',' << r.brutePrim << ','
        << r.fixedAabb << ',' << r.fixedPrim << ',' << r.nearAabb << ','
        << r.nearPrim << '\n';
  }
  return static_cast<bool>(out);
}

inline bool writeClosestQueryCsv(const std::string &path,
                                 const ClosestQueryBench &closest,
                                 std::string &error) {
  std::ofstream out(path);
  if (!out) {
    error = "cannot open " + path;
    return false;
  }
  out << "rays,reps,brute_ms,bvh_ms,speedup,mismatches,"
         "brute_prim_per_ray,bvh_prim_per_ray,bvh_aabb_per_ray\n";
  out << std::fixed << std::setprecision(4) << closest.rays << ','
      << closest.reps << ',' << closest.bruteMs << ',' << closest.bvhMs << ','
      << closest.speedup << ',' << closest.mismatches << ','
      << closest.brutePrimPerRay << ',' << closest.bvhPrimPerRay << ','
      << closest.bvhAabbPerRay << '\n';
  return static_cast<bool>(out);
}

// ============================================================================
//  Steps 18/20: median vs SAH vs brute-force comparison
// ============================================================================
//  Three backends share the same fixed ray set and the same frame settings.
//  Each group checks every ray's hit/t/primitive/material/occlusion, then
//  times frames with one warm-up and at least 5 rounds in rotating order.
//  Frame images are retained for numeric and visual difference checks.
// ============================================================================
enum class BvhCompareBackend : int {
  Brute = 0,
  Median = 1,
  Sah = 2,
};

inline const char *bvhCompareBackendName(BvhCompareBackend backend) {
  switch (backend) {
    case BvhCompareBackend::Median:
      return "median";
    case BvhCompareBackend::Sah:
      return "sah";
    case BvhCompareBackend::Brute:
    default:
      return "brute";
  }
}

struct BvhCompareRayRow {
  int group = 0;
  int ray = 0;
  BvhCompareBackend backend = BvhCompareBackend::Brute;
  bool hit = false;
  float t = kInfinity;
  int material = -1;
  int primitive = -1;
  bool occluded = false;
  uint64_t aabbTests = 0;
  uint64_t primitiveTests = 0;
};

struct BvhCompareRawRow {
  int group = 0;
  int repetition = 0;
  BvhCompareBackend backend = BvhCompareBackend::Brute;
  double frameMs = 0.0;
};

struct BvhCompareImage {
  int group = 0;
  BvhCompareBackend backend = BvhCompareBackend::Brute;
  Film film;
};

struct BvhCompareGroupRow {
  int group = 0;
  std::string name;
  int primitives = 0;
  int rays = 0;
  int frameReps = 0;
  int width = 0;
  int height = 0;
  int threads = 0;
  int spp = 1;
  int leafSize = 6;
  uint64_t seed = 1;

  bool medianTreeValid = false;
  bool sahTreeValid = false;
  double medianBuildMs = 0.0;
  double sahBuildMs = 0.0;

  int medianRayMismatches = 0;
  int sahRayMismatches = 0;
  int sahMedianRayMismatches = 0;
  double bruteRayCheckMs = 0.0;
  double medianRayCheckMs = 0.0;
  double sahRayCheckMs = 0.0;

  double bruteFrameMs = 0.0;
  double medianFrameMs = 0.0;
  double sahFrameMs = 0.0;

  double medianFrameMaxAbsDiff = 0.0;
  double sahFrameMaxAbsDiff = 0.0;
  double sahMedianFrameMaxAbsDiff = 0.0;
  int medianFrameDiffPixels = 0;
  int sahFrameDiffPixels = 0;
  int sahMedianFrameDiffPixels = 0;
};

struct BvhCompareBenchmark {
  int width = 0;
  int height = 0;
  int threads = 0;
  int spp = 1;
  int leafSize = 6;
  uint64_t seed = 1;
  int areaSamples = 1;
  std::vector<BvhCompareGroupRow> groups;
  std::vector<BvhCompareRayRow> rays;
  std::vector<BvhCompareRawRow> rawFrames;
  std::vector<BvhCompareImage> images;
};

inline void filmDifference(const Film &a, const Film &b, double &maxAbsDiff,
                           int &diffPixels) {
  maxAbsDiff = 0.0;
  diffPixels = 0;
  if (a.width != b.width || a.height != b.height ||
      a.pixels.size() != b.pixels.size()) {
    maxAbsDiff = std::numeric_limits<double>::infinity();
    diffPixels = static_cast<int>(std::max(a.pixels.size(), b.pixels.size()));
    return;
  }
  for (size_t i = 0; i < a.pixels.size(); ++i) {
    const glm::vec3 d = a.pixels[i] - b.pixels[i];
    const float m = std::max(std::fabs(d.x),
                             std::max(std::fabs(d.y), std::fabs(d.z)));
    maxAbsDiff = std::max(maxAbsDiff, static_cast<double>(m));
    if (m > 1e-6f) {
      ++diffPixels;
    }
  }
}

inline BvhCompareBenchmark benchmarkBvhCompare(
    const TriangleMesh &mesh, const std::vector<int> &handCounts,
    bool includeNight, int rayCount, int frameReps, int width, int height,
    int threads, int spp, int leafSize, uint64_t seed) {
  BvhCompareBenchmark result;
  result.width = width;
  result.height = height;
  result.threads = threads;
  result.spp = spp;
  result.leafSize = leafSize;
  result.seed = seed;

  const int groupCount = static_cast<int>(handCounts.size()) +
                         (includeNight ? 1 : 0);
  for (int groupIndex = 0; groupIndex < groupCount; ++groupIndex) {
    const bool isNight = groupIndex >= static_cast<int>(handCounts.size());
    std::string groupName;
    rt::SceneSetup setup;
    if (isNight) {
      groupName = "night";
      const NightLightingPreset preset = nightLightingPreset("main");
      setup = makeNightScene(1.5f, NightBrassRoughness(), preset,
                             glm::vec3(0.0f));
      setup.scene.areaLight.enabled = false;
      setup.scene.useAreaLight = false;
      if (setup.scene.mainPointLightIndex >= 0) {
        setup.scene.pointLights[static_cast<size_t>(
                                    setup.scene.mainPointLightIndex)]
            .enabled = true;
      }
    } else {
      const int hands = handCounts[static_cast<size_t>(groupIndex)];
      groupName = "hand" + std::to_string(hands);
      setup = makeHandArrayScene(mesh, hands);
    }
    Scene &scene = setup.scene;
    Camera camera = setup.camera;
    camera.setViewport(width, height);

    BvhCompareGroupRow group;
    group.group = groupIndex;
    group.name = groupName;
    group.primitives = static_cast<int>(scene.primitives.size());
    group.rays = rayCount;
    group.frameReps = frameReps;
    group.width = width;
    group.height = height;
    group.threads = threads;
    group.spp = spp;
    group.leafSize = leafSize;
    group.seed = seed;

    // Build both trees from the same primitives.
    Bvh medianTree;
    Bvh sahTree;
    {
      const auto t0 = std::chrono::steady_clock::now();
      medianTree.build(scene.primitives, leafSize, BvhSplitMode::Median);
      const auto t1 = std::chrono::steady_clock::now();
      group.medianBuildMs =
          std::chrono::duration<double, std::milli>(t1 - t0).count();
    }
    {
      const auto t0 = std::chrono::steady_clock::now();
      sahTree.build(scene.primitives, leafSize, BvhSplitMode::Sah);
      const auto t1 = std::chrono::steady_clock::now();
      group.sahBuildMs =
          std::chrono::duration<double, std::milli>(t1 - t0).count();
    }
    std::string validationError;
    group.medianTreeValid = medianTree.validate(scene.primitives, &validationError);
    std::string sahValidationError;
    group.sahTreeValid = sahTree.validate(scene.primitives, &sahValidationError);

    auto selectBackend = [&](BvhCompareBackend backend) {
      switch (backend) {
        case BvhCompareBackend::Median:
          scene.useBvh = true;
          scene.bvh = medianTree;
          break;
        case BvhCompareBackend::Sah:
          scene.useBvh = true;
          scene.bvh = sahTree;
          break;
        case BvhCompareBackend::Brute:
        default:
          scene.useBvh = false;
          break;
      }
    };

    // 4096-ray-level correctness check: hit flag, t, material, primitive and
    // the occlusion boolean for the fixed shadow direction.
    const std::vector<Ray> rays = makeBenchRays(camera, rayCount, seed);
    std::vector<std::vector<BenchRayResult>> rayResults(3);
    for (int backendIndex = 0; backendIndex < 3; ++backendIndex) {
      const BvhCompareBackend backend =
          static_cast<BvhCompareBackend>(backendIndex);
      selectBackend(backend);
      std::vector<BenchRayResult> &results =
          rayResults[static_cast<size_t>(backendIndex)];
      results.resize(rays.size());
      const auto t0 = std::chrono::steady_clock::now();
      for (size_t i = 0; i < rays.size(); ++i) {
        TraceStats stats;
        const BenchRayResult r = evaluateRay(scene, rays[i], stats);
        results[i] = r;
        BvhCompareRayRow row;
        row.group = groupIndex;
        row.ray = static_cast<int>(i);
        row.backend = backend;
        row.hit = r.hit;
        row.t = r.t;
        row.material = r.material;
        row.primitive = r.primitive;
        row.occluded = r.occluded;
        row.aabbTests = stats.aabbTests;
        row.primitiveTests = stats.primitiveTests;
        result.rays.push_back(row);
      }
      const auto t1 = std::chrono::steady_clock::now();
      const double ms =
          std::chrono::duration<double, std::milli>(t1 - t0).count();
      switch (backend) {
        case BvhCompareBackend::Brute:
          group.bruteRayCheckMs = ms;
          break;
        case BvhCompareBackend::Median:
          group.medianRayCheckMs = ms;
          break;
        case BvhCompareBackend::Sah:
          group.sahRayCheckMs = ms;
          break;
      }
    }
    for (size_t i = 0; i < rays.size(); ++i) {
      if (!sameBenchResult(rayResults[0][i], rayResults[1][i])) {
        ++group.medianRayMismatches;
      }
      if (!sameBenchResult(rayResults[0][i], rayResults[2][i])) {
        ++group.sahRayMismatches;
      }
      if (!sameBenchResult(rayResults[1][i], rayResults[2][i])) {
        ++group.sahMedianRayMismatches;
      }
    }

    // Frame timing. Use the same fixed settings for all three backends.
    RenderSettings settings;
    settings.width = width;
    settings.height = height;
    settings.spp = spp;
    settings.threads = threads;
    settings.seed = seed;
    settings.maxDepth = 6;
    settings.enableShadows = true;
    settings.enableMirror = true;
    settings.enableGlass = true;
    settings.enableAreaLight = false;
    settings.enablePointLights = true;
    settings.enableEnvironment = false;
    settings.shadowMode = ShadowMode::Binary;
    settings.schedule = RenderSchedule::Rows;
    settings.areaLightSamples = 1;
    settings.stratifyLight = false;
    settings.progressiveJitter = false;
    settings.exposure = setup.recommendedExposure;

    std::array<Film, 3> films;
    for (Film &film : films) {
      film.resize(width, height);
    }
    auto renderBackend = [&](BvhCompareBackend backend, Film &film,
                             double &frameMs) {
      selectBackend(backend);
      RenderStats stats;
      const auto t0 = std::chrono::steady_clock::now();
      renderImage(scene, camera, settings, film, stats);
      const auto t1 = std::chrono::steady_clock::now();
      frameMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    };

    // Warm up each backend once before the measured rounds.
    for (int backendIndex = 0; backendIndex < 3; ++backendIndex) {
      double warmMs = 0.0;
      renderBackend(static_cast<BvhCompareBackend>(backendIndex),
                    films[static_cast<size_t>(backendIndex)], warmMs);
    }
    std::vector<std::vector<double>> frameTimes(3);
    for (int rep = 0; rep < frameReps; ++rep) {
      for (int offset = 0; offset < 3; ++offset) {
        const int backendIndex = (rep + offset) % 3;
        const BvhCompareBackend backend =
            static_cast<BvhCompareBackend>(backendIndex);
        double frameMs = 0.0;
        renderBackend(backend, films[static_cast<size_t>(backendIndex)],
                      frameMs);
        frameTimes[static_cast<size_t>(backendIndex)].push_back(frameMs);
        BvhCompareRawRow raw;
        raw.group = groupIndex;
        raw.repetition = rep;
        raw.backend = backend;
        raw.frameMs = frameMs;
        result.rawFrames.push_back(raw);
      }
    }

    group.bruteFrameMs = median(frameTimes[0]);
    group.medianFrameMs = median(frameTimes[1]);
    group.sahFrameMs = median(frameTimes[2]);

    for (int backendIndex = 0; backendIndex < 3; ++backendIndex) {
      BvhCompareImage image;
      image.group = groupIndex;
      image.backend = static_cast<BvhCompareBackend>(backendIndex);
      image.film = films[static_cast<size_t>(backendIndex)];
      result.images.push_back(std::move(image));
    }
    filmDifference(films[0], films[1], group.medianFrameMaxAbsDiff,
                   group.medianFrameDiffPixels);
    filmDifference(films[0], films[2], group.sahFrameMaxAbsDiff,
                   group.sahFrameDiffPixels);
    filmDifference(films[1], films[2], group.sahMedianFrameMaxAbsDiff,
                   group.sahMedianFrameDiffPixels);

    result.groups.push_back(group);
    std::cout << "compare " << group.name << " primitives="
              << group.primitives << " brute=" << std::fixed
              << std::setprecision(2) << group.bruteFrameMs << "ms median="
              << group.medianFrameMs << "ms sah=" << group.sahFrameMs
              << "ms ray_mismatch=" << group.medianRayMismatches << "/"
              << group.sahRayMismatches << " frame_diff_pixels="
              << group.medianFrameDiffPixels << "/"
              << group.sahFrameDiffPixels << "\n";
  }
  return result;
}

inline bool writeBvhCompareSummaryCsv(const std::string &path,
                                      const BvhCompareBenchmark &benchmark,
                                      std::string &error) {
  std::ofstream out(path);
  if (!out) {
    error = "cannot open " + path;
    return false;
  }
  out << "group,primitives,rays,frame_reps,width,height,threads,spp,"
         "leaf_size,seed,median_build_ms,sah_build_ms,median_tree_valid,"
         "sah_tree_valid,median_ray_mismatches,sah_ray_mismatches,"
         "sah_vs_median_ray_mismatches,brute_ray_check_ms,"
         "median_ray_check_ms,sah_ray_check_ms,brute_frame_ms,"
         "median_frame_ms,sah_frame_ms,median_speedup_vs_brute,sah_speedup_vs_brute,"
         "sah_vs_median_frame_ratio,brute_total_ms,median_total_ms,"
         "sah_total_ms,median_frame_max_abs_diff,sah_frame_max_abs_diff,"
         "sah_vs_median_frame_max_abs_diff,median_frame_diff_pixels,"
         "sah_frame_diff_pixels,sah_vs_median_frame_diff_pixels\n";
  out << std::fixed << std::setprecision(4);
  for (const BvhCompareGroupRow &g : benchmark.groups) {
    const double medianSpeedup =
        g.medianFrameMs > 1e-9 ? g.bruteFrameMs / g.medianFrameMs : 0.0;
    const double sahSpeedup =
        g.sahFrameMs > 1e-9 ? g.bruteFrameMs / g.sahFrameMs : 0.0;
    const double sahVsMedian =
        g.sahFrameMs > 1e-9 ? g.medianFrameMs / g.sahFrameMs : 0.0;
    out << g.name << ',' << g.primitives << ',' << g.rays << ','
        << g.frameReps << ',' << g.width << ',' << g.height << ','
        << g.threads << ',' << g.spp << ',' << g.leafSize << ',' << g.seed
        << ',' << g.medianBuildMs << ',' << g.sahBuildMs << ','
        << (g.medianTreeValid ? 1 : 0) << ',' << (g.sahTreeValid ? 1 : 0)
        << ',' << g.medianRayMismatches << ',' << g.sahRayMismatches << ','
        << g.sahMedianRayMismatches << ',' << g.bruteRayCheckMs << ','
        << g.medianRayCheckMs << ',' << g.sahRayCheckMs << ','
        << g.bruteFrameMs << ',' << g.medianFrameMs << ',' << g.sahFrameMs
        << ',' << medianSpeedup << ',' << sahSpeedup << ',' << sahVsMedian
        << ',' << g.bruteFrameMs << ','
        << (g.medianBuildMs + g.medianFrameMs) << ','
        << (g.sahBuildMs + g.sahFrameMs) << ','
        << g.medianFrameMaxAbsDiff << ',' << g.sahFrameMaxAbsDiff << ','
        << g.sahMedianFrameMaxAbsDiff << ',' << g.medianFrameDiffPixels
        << ',' << g.sahFrameDiffPixels << ','
        << g.sahMedianFrameDiffPixels << '\n';
  }
  return static_cast<bool>(out);
}

inline bool writeBvhCompareRawCsv(const std::string &path,
                                  const BvhCompareBenchmark &benchmark,
                                  std::string &error) {
  std::ofstream out(path);
  if (!out) {
    error = "cannot open " + path;
    return false;
  }
  out << "group,repetition,backend,frame_ms\n";
  out << std::fixed << std::setprecision(4);
  for (const BvhCompareRawRow &r : benchmark.rawFrames) {
    out << benchmark.groups[static_cast<size_t>(r.group)].name << ','
        << r.repetition << ','
        << bvhCompareBackendName(r.backend) << ',' << r.frameMs << '\n';
  }
  return static_cast<bool>(out);
}

inline bool writeBvhCompareRaysCsv(const std::string &path,
                                   const BvhCompareBenchmark &benchmark,
                                   std::string &error) {
  std::ofstream out(path);
  if (!out) {
    error = "cannot open " + path;
    return false;
  }
  out << "group,ray,backend,hit,primitive,material,t,occluded,"
         "aabb_tests,primitive_tests\n";
  out << std::fixed << std::setprecision(6);
  for (const BvhCompareRayRow &r : benchmark.rays) {
    out << benchmark.groups[static_cast<size_t>(r.group)].name << ','
        << r.ray << ',' << bvhCompareBackendName(r.backend) << ','
        << (r.hit ? 1 : 0) << ',' << r.primitive << ',' << r.material << ','
        << r.t << ',' << (r.occluded ? 1 : 0) << ',' << r.aabbTests << ','
        << r.primitiveTests << '\n';
  }
  return static_cast<bool>(out);
}

}  // namespace rt
