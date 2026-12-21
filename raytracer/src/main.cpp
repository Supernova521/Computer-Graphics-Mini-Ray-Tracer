// ============================================================================
//  src/main.cpp  —— 离线光追命令行入口（步骤 1–12 共用）
// ============================================================================
//  模块职责
//  ---------------------------------------------------------------------------
//  1. 解析命令行参数（分辨率、spp、场景、调试模式、输出路径等）；
//  2. 构建对应测试场景（第 1 部分先有 direction / sphere / checker / hand）；
//  3. 调用 renderImage，写出 PPM（可选 PFM）；
//  4. 打印耗时、射线数、图元测试数等统计，便于每步验收。
//
//  当前阶段（第 1 部分）
//  ---------------------------------------------------------------------------
//  支持步骤 1–3 的四个场景；步骤 4 起会继续加入 shadow/mirror/glass 等场景，
//  步骤 12 再加入夜航星图室与六组对照。
//
//  示例
//  ---------------------------------------------------------------------------
//    raytracer.exe render --scene direction --debug dir --width 320 --height 180
//        --out ../renders/step1_direction.ppm
//    raytracer.exe render --scene sphere --debug normal --width 800 --height 450
//        --out ../renders/step2_sphere_normals.ppm --pfm ../renders/step2.pfm
//    raytracer.exe render --scene checker --width 800 --height 450 --spp 4
//        --out ../renders/step3_checker.ppm
// ============================================================================

#include "rt/camera.h"
#include "rt/film.h"
#include "rt/integrator.h"
#include "rt/scenes.h"
#include "rt/night_scene.h"
#include "rt/bench.h"
#include "rt/progressive.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#endif

namespace {

// 打印用法。
void printUsage() {
  std::printf(
      "mini ray tracer (night chart room)\n"
      "usage:\n"
      "  raytracer render [options]\n"
      "  raytracer bench  [--mode phase3|occlusion|compare] [options]\n"
      "  raytracer bvhcheck [--leaf 6] [--csv path]\n"
      "  raytracer schedulebench [--preview 0|1] [--schedule rows|16x16|32x16]\n"
      "                            [--threads N] [--passes N] [--csv path]\n"
      "  raytracer envprobe --env <hdr>\n"
      "  raytracer envdump  --env <hdr> --out <ppm>\n"
      "options:\n"
      "  --scene <direction|sphere|checker|hand|shadow|mirror|glass|glassshadow|metal|area|envsphere|handarray|night>\n"
      "                                             scene (default: sphere)\n"
      "  --out <file.ppm>                          output PPM\n"
      "  --pfm <file.pfm>                          optional linear PFM\n"
      "  --width <int> --height <int>              resolution\n"
      "  --spp <int>                               samples per pixel\n"
      "  --seed <uint64>                           random seed\n"
      "  --threads <int>                           worker threads (0=auto)\n"
      "  --debug <none|dir|normal|depth|id>        debug view\n"
      "  --exposure <float>                        linear exposure\n"
      "  --shadows <0|1>                           enable shadow rays\n"
      "  --shadow-mode <binary|transmissive>       glass shadow: binary or straight-line transmission\n"
      "  --glass-tint <clear|blue|amber>           dielectric absorption preset (glassshadow/night)\n"
      "  --no-sphere                               really omit the glass sphere (glassshadow control)\n"
      "  --mirror <0|1> --glass <0|1>              enable mirror / glass recursion\n"
      "  --bvh <0|1>                               use BVH backend\n"
      "  --leaf <int>                              BVH leaf size (default 6)\n"
      "  --bvh-strategy <median|sah>               BVH build strategy (default median)\n"
      "  --schedule <rows|16x16|32x16>             render task scheduler (steps 19)\n"
      "  --depth <int>                             max recursion depth\n"
      "  --ior <float>                             glass IOR (glass/glassshadow/night)\n"
      "  --roughness <float>                       metal roughness / night outer-ring roughness\n"
      "  --inner-roughness <float>                 night inner-ring brass roughness\n"
      "  --base-roughness <float>                  night base brass roughness\n"
      "  --frame-roughness <float>                 night mirror-frame brass roughness\n"
      "  --brass-legacy <0|1>                      old brass params in metal scene\n"
      "  --area <0|1>                              enable rectangular area light\n"
      "  --area-samples <int>                      light samples per shading point\n"
      "  --light-size <float>                      scale area light (same total power)\n"
      "  --power <float>                           scale main light total power\n"
      "  --light-preset <final|main|main-fill|fill|beacon|back>\n"
      "                                             shared night lighting preset\n"
      "  --point <0|1>                             enable/disable point lights\n"
      "  --light-x <float>                         point light x (shadow scene)\n"
      "  --lamp-x <float> --lamp-y <float> --lamp-z <float>\n"
      "                                             beacon position (mirror scene)\n"
      "  --reverse                                 reverse primitive order (test)\n"
      "  --yaw <deg> --pitch <deg> --distance <f>  orbit camera around target\n"
      "  --fov <deg>                               override vertical fov\n"
      "  --mesh <path>                             hand mesh path\n"
      "  --hands <int>                             hand count for handarray\n"
      "  --env <path>                              HDR environment map\n"
      "  --env-rotation <deg> --env-intensity <f>  environment controls\n"
      "\n"
      "bench options:\n"
      "  --mode <phase3|occlusion|compare>         benchmark suite (default phase3)\n"
      "  --hands <1,4,16>                          hand array sizes\n"
      "  --rays <int> --reps <int>                 rays per backend / repetitions\n"
      "  --csv <path>                              output CSV\n"
      "  --rays-csv <path> --closest-csv <path>    occlusion per-ray / closest CSV\n"
      "  --closest-rays <int>                      camera rays for closest-hit timing\n"
      "  --include-night <0|1>                     compare mode: include night scene\n"
      "  --raw-csv <path> --image-dir <dir>        compare mode: raw times / frame images\n"
      "  --frame-reps <int>                        compare mode: frame repetitions (alias --reps)\n");
}

// 读取 "选项 值" 形式的参数；找不到返回 fallback。
std::string getArg(int argc, char **argv, const char *name,
                   const std::string &fallback = "") {
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::strcmp(argv[i], name) == 0) {
      return argv[i + 1];
    }
  }
  return fallback;
}

// 是否存在布尔开关（例如 --reverse）。
bool hasFlag(int argc, char **argv, const char *name) {
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], name) == 0) {
      return true;
    }
  }
  return false;
}

float getFloat(int argc, char **argv, const char *name, float fallback) {
  const std::string s = getArg(argc, argv, name);
  return s.empty() ? fallback : static_cast<float>(std::atof(s.c_str()));
}

int getInt(int argc, char **argv, const char *name, int fallback) {
  const std::string s = getArg(argc, argv, name);
  return s.empty() ? fallback : std::atoi(s.c_str());
}

// 解析玻璃颜色预设。
rt::GlassTint parseGlassTint(const std::string &s) {
  if (s == "blue" || s == "light-blue" || s == "lightblue") {
    return rt::GlassTint::LightBlue;
  }
  if (s == "amber") {
    return rt::GlassTint::Amber;
  }
  return rt::GlassTint::Clear;
}

// 解析阴影模式；未知值保持默认透射模式。
rt::ShadowMode parseShadowMode(const std::string &s) {
  if (s == "binary" || s == "hard" || s == "0") {
    return rt::ShadowMode::Binary;
  }
  return rt::ShadowMode::Transmissive;
}

// 解析 BVH 构建策略（步骤 18）。
rt::BvhSplitMode parseBvhSplitMode(const std::string &s) {
  if (s == "sah" || s == "SAH" || s == "1") {
    return rt::BvhSplitMode::Sah;
  }
  return rt::BvhSplitMode::Median;
}

const char *bvhSplitModeName(rt::BvhSplitMode mode) {
  return mode == rt::BvhSplitMode::Sah ? "sah" : "median";
}

// 解析渲染任务调度方式（步骤 19）。
rt::RenderSchedule parseSchedule(const std::string &s) {
  if (s == "16x16" || s == "tiles16" || s == "tile16") {
    return rt::RenderSchedule::Tiles16x16;
  }
  if (s == "32x16" || s == "tiles32" || s == "tile32") {
    return rt::RenderSchedule::Tiles32x16;
  }
  return rt::RenderSchedule::Rows;
}

const char *scheduleName(rt::RenderSchedule schedule) {
  switch (schedule) {
    case rt::RenderSchedule::Tiles16x16:
      return "16x16";
    case rt::RenderSchedule::Tiles32x16:
      return "32x16";
    case rt::RenderSchedule::Rows:
    default:
      return "rows";
  }
}

double peakWorkingSetMB() {
#if defined(_WIN32)
  PROCESS_MEMORY_COUNTERS counters{};
  if (GetProcessMemoryInfo(GetCurrentProcess(), &counters,
                           sizeof(counters))) {
    return static_cast<double>(counters.PeakWorkingSetSize) /
           (1024.0 * 1024.0);
  }
#endif
  return 0.0;
}

// FNV-1a over the exact float bit patterns of a Film. Used to prove that
// thread count and task schedule do not change the rendered result.
uint64_t hashFilm(const rt::Film &film) {
  uint64_t hash = 1469598103934665603ULL;
  for (const glm::vec3 &pixel : film.pixels) {
    for (int channel = 0; channel < 3; ++channel) {
      const float value = pixel[channel];
      uint32_t bits = 0;
      std::memcpy(&bits, &value, sizeof(bits));
      for (int byte = 0; byte < 4; ++byte) {
        hash ^= static_cast<uint64_t>((bits >> (8 * byte)) & 0xFFu);
        hash *= 1099511628211ULL;
      }
    }
  }
  return hash;
}

// 把字符串调试模式转成枚举。
rt::DebugMode parseDebug(const std::string &s) {
  if (s == "dir" || s == "direction") return rt::DebugMode::Direction;
  if (s == "normal" || s == "n") return rt::DebugMode::Normal;
  if (s == "depth" || s == "d") return rt::DebugMode::Depth;
  if (s == "id" || s == "primitive") return rt::DebugMode::PrimitiveId;
  return rt::DebugMode::None;
}

// 确保输出目录存在（例如 ../renders/）。
void ensureParentDirectory(const std::string &path) {
  const std::filesystem::path p(path);
  if (p.has_parent_path()) {
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
  }
}

// 解析 "1,4,16" 形式的整数列表。
std::vector<int> parseIntList(const std::string &s) {
  std::vector<int> out;
  size_t pos = 0;
  while (pos <= s.size()) {
    const size_t comma = s.find(',', pos);
    const std::string token =
        s.substr(pos, (comma == std::string::npos) ? std::string::npos
                                                   : comma - pos);
    if (!token.empty()) {
      out.push_back(std::atoi(token.c_str()));
    }
    if (comma == std::string::npos) {
      break;
    }
    pos = comma + 1;
  }
  if (out.empty()) {
    out.push_back(1);
  }
  return out;
}

// ---------------------------------------------------------------------------
//  bench --mode occlusion：步骤 17 的遮挡遍历对照
// ---------------------------------------------------------------------------
int runOcclusionBench(int argc, char **argv) {
  const int rays = std::max(1, getInt(argc, argv, "--rays", 512));
  const int reps = std::max(1, getInt(argc, argv, "--reps", 5));
  const int closestRays =
      std::max(0, getInt(argc, argv, "--closest-rays", 1024));
  const uint64_t seed = static_cast<uint64_t>(
      std::strtoull(getArg(argc, argv, "--seed", "2026").c_str(), nullptr, 10));
  const int width = std::max(1, getInt(argc, argv, "--width", 320));
  const int height = std::max(1, getInt(argc, argv, "--height", 180));
  const std::string summaryPath =
      getArg(argc, argv, "--csv",
             "../renders/extension/step17/occlusion_summary.csv");
  const std::string raysPath =
      getArg(argc, argv, "--rays-csv",
             "../renders/extension/step17/occlusion_rays.csv");
  const std::string closestPath =
      getArg(argc, argv, "--closest-csv",
             "../renders/extension/step17/closest_queries.csv");

  rt::SceneSetup setup = rt::makeNightScene(
      1.5f, rt::NightBrassRoughness(), rt::nightLightingPreset("final"),
      glm::vec3(0.0f));
  setup.scene.buildBvh(6, rt::BvhSplitMode::Median);
  setup.camera.setViewport(width, height);

  std::printf("occlusion benchmark: rays/group=%d reps=%d closest_rays=%d "
              "bvh=median leaf=6\n",
              rays, reps, closestRays);
  const rt::OcclusionBenchmark benchmark = rt::benchmarkOcclusions(
      setup.scene, setup.camera, rays, closestRays, reps, seed);
  std::printf("\nsurface rays brute_ms fixed_ms near_ms brute_prim/ray "
              "fixed_aabb/ray fixed_prim/ray near_aabb/ray near_prim/ray "
              "mismatches(fixed/near/fixed-near)\n");
  bool allMatch = true;
  for (const rt::OcclusionGroupBench &g : benchmark.groups) {
    std::printf("%-6s %4d %8.3f %8.3f %8.3f %14.2f %14.2f %14.2f %13.2f "
                "%13.2f %d/%d/%d\n",
                g.surface.c_str(), g.rays, g.bruteMs, g.fixedMs, g.nearMs,
                g.brutePrimPerRay, g.fixedAabbPerRay, g.fixedPrimPerRay,
                g.nearAabbPerRay, g.nearPrimPerRay,
                g.fixedMismatchesVsBrute, g.nearMismatchesVsBrute,
                g.fixedVsNearMismatches);
    allMatch = allMatch &&
               g.fixedMismatchesVsBrute == 0 &&
               g.nearMismatchesVsBrute == 0 &&
               g.fixedVsNearMismatches == 0;
  }
  const rt::ClosestQueryBench &closest = benchmark.closest;
  std::printf("closestHit: rays=%d brute=%.3f ms bvh=%.3f ms speedup=%.2fx "
              "mismatches=%d\n",
              closest.rays, closest.bruteMs, closest.bvhMs, closest.speedup,
              closest.mismatches);
  allMatch = allMatch && closest.mismatches == 0;

  ensureParentDirectory(summaryPath);
  ensureParentDirectory(raysPath);
  ensureParentDirectory(closestPath);
  std::string error;
  if (!rt::writeOcclusionSummaryCsv(summaryPath, benchmark, error) ||
      !rt::writeOcclusionRaysCsv(raysPath, benchmark, error) ||
      !rt::writeClosestQueryCsv(closestPath, closest, error)) {
    std::fprintf(stderr, "failed to write occlusion CSV: %s\n", error.c_str());
    return 5;
  }
  std::printf("wrote %s\nwrote %s\nwrote %s\n", summaryPath.c_str(),
              raysPath.c_str(), closestPath.c_str());
  return allMatch ? 0 : 6;
}

// ---------------------------------------------------------------------------
//  bench --mode compare：步骤 20 的暴力 / 中位数 BVH / SAH 对照
// ---------------------------------------------------------------------------
int runCompareBench(int argc, char **argv) {
  const std::string meshPath =
      getArg(argc, argv, "--mesh", "assets/hand_static.mesh");
  rt::TriangleMesh mesh;
  std::string error;
  if (!rt::loadRtMesh(meshPath, mesh, error)) {
    std::fprintf(stderr, "cannot load hand mesh: %s\n", error.c_str());
    return 4;
  }
  const std::vector<int> hands =
      parseIntList(getArg(argc, argv, "--hands", "1,4,16"));
  const bool includeNight = getInt(argc, argv, "--include-night", 1) != 0;
  const int rays = std::max(1, getInt(argc, argv, "--rays", 4096));
  const int reps = std::max(
      1, getInt(argc, argv, "--frame-reps", getInt(argc, argv, "--reps", 5)));
  const int width = std::max(1, getInt(argc, argv, "--width", 160));
  const int height = std::max(1, getInt(argc, argv, "--height", 90));
  const int threads = getInt(argc, argv, "--threads", 4);
  const int spp = std::max(1, getInt(argc, argv, "--spp", 1));
  const int leaf = std::max(1, getInt(argc, argv, "--leaf", 6));
  const uint64_t seed = static_cast<uint64_t>(
      std::strtoull(getArg(argc, argv, "--seed", "2026").c_str(), nullptr, 10));
  const std::string csvPath =
      getArg(argc, argv, "--csv",
             "../renders/extension/step20/bvh_compare.csv");
  const std::string rawCsvPath =
      getArg(argc, argv, "--raw-csv",
             "../renders/extension/step20/bvh_compare_raw.csv");
  const std::string raysCsvPath =
      getArg(argc, argv, "--rays-csv",
             "../renders/extension/step20/bvh_rays.csv");
  const std::string imageDir =
      getArg(argc, argv, "--image-dir",
             "../renders/extension/step20/images");

  std::printf("compare benchmark: hands=%zu night=%d rays=%d frame_reps=%d "
              "viewport=%dx%d threads=%d spp=%d leaf=%d\n",
              hands.size(), includeNight ? 1 : 0, rays, reps, width, height,
              threads, spp, leaf);
  std::printf("frame settings: area light off, HDR off, binary shadows, "
              "main point light for night\n");

  const rt::BvhCompareBenchmark benchmark = rt::benchmarkBvhCompare(
      mesh, hands, includeNight, rays, reps, width, height, threads, spp, leaf,
      seed);

  ensureParentDirectory(csvPath);
  ensureParentDirectory(rawCsvPath);
  ensureParentDirectory(raysCsvPath);
  if (!rt::writeBvhCompareSummaryCsv(csvPath, benchmark, error) ||
      !rt::writeBvhCompareRawCsv(rawCsvPath, benchmark, error) ||
      !rt::writeBvhCompareRaysCsv(raysCsvPath, benchmark, error)) {
    std::fprintf(stderr, "failed to write compare CSV: %s\n", error.c_str());
    return 5;
  }

  if (!imageDir.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(imageDir, ec);
    for (const rt::BvhCompareImage &image : benchmark.images) {
      const std::string stem = imageDir + "/" + "compare_" +
          benchmark.groups[static_cast<size_t>(image.group)].name + "_" +
          rt::bvhCompareBackendName(image.backend);
      image.film.savePPM(stem + ".ppm", 1.0f, rt::ToneMapMode::ACES);
      image.film.savePFM(stem + ".pfm");
    }
  }

  bool allMatch = true;
  std::printf("\ngroup primitives brute_ms median_ms sah_ms "
              "median_x sah_x ray_mismatches(m/s/s-m) "
              "frame_diff_pixels(m/s/s-m)\n");
  for (const rt::BvhCompareGroupRow &g : benchmark.groups) {
    const double medianSpeedup =
        g.medianFrameMs > 1e-9 ? g.bruteFrameMs / g.medianFrameMs : 0.0;
    const double sahSpeedup =
        g.sahFrameMs > 1e-9 ? g.bruteFrameMs / g.sahFrameMs : 0.0;
    std::printf("%-6s %10d %9.3f %9.3f %9.3f %8.2fx %7.2fx "
                "%d/%d/%d %d/%d/%d\n",
                g.name.c_str(), g.primitives, g.bruteFrameMs, g.medianFrameMs,
                g.sahFrameMs, medianSpeedup, sahSpeedup,
                g.medianRayMismatches, g.sahRayMismatches,
                g.sahMedianRayMismatches, g.medianFrameDiffPixels,
                g.sahFrameDiffPixels, g.sahMedianFrameDiffPixels);
    if (!g.medianTreeValid || !g.sahTreeValid ||
        g.medianRayMismatches != 0 || g.sahRayMismatches != 0 ||
        g.sahMedianRayMismatches != 0 || g.medianFrameDiffPixels != 0 ||
        g.sahFrameDiffPixels != 0 || g.sahMedianFrameDiffPixels != 0) {
      allMatch = false;
    }
  }
  std::printf("wrote %s\nwrote %s\nwrote %s\nwrote %s\n", csvPath.c_str(),
              rawCsvPath.c_str(), raysCsvPath.c_str(), imageDir.c_str());
  return allMatch ? 0 : 6;
}

// ---------------------------------------------------------------------------
//  bench 子命令：1/4/16 只手阵列的暴力 vs BVH 射线级基准
// ---------------------------------------------------------------------------
int runBench(int argc, char **argv) {
  const std::string mode = getArg(argc, argv, "--mode", "phase3");
  if (mode == "occlusion") {
    return runOcclusionBench(argc, argv);
  }
  if (mode == "compare") {
    return runCompareBench(argc, argv);
  }

  const std::string meshPath =
      getArg(argc, argv, "--mesh", "assets/hand_static.mesh");
  rt::TriangleMesh mesh;
  std::string error;
  if (!rt::loadRtMesh(meshPath, mesh, error)) {
    std::fprintf(stderr, "cannot load hand mesh: %s\n", error.c_str());
    return 4;
  }

  const std::vector<int> hands =
      parseIntList(getArg(argc, argv, "--hands", "1,4,16"));
  const int rays = std::max(1, getInt(argc, argv, "--rays", 4096));
  const int reps = std::max(1, getInt(argc, argv, "--reps", 5));
  const int width = std::max(1, getInt(argc, argv, "--width", 800));
  const int height = std::max(1, getInt(argc, argv, "--height", 450));
  const uint64_t seed = static_cast<uint64_t>(
      std::strtoull(getArg(argc, argv, "--seed", "2026").c_str(), nullptr, 10));
  const std::string csvPath =
      getArg(argc, argv, "--csv", "../renders/bench_bvh.csv");

  std::printf("benchmark: groups=%zu rays=%d reps=%d viewport=%dx%d\n",
              hands.size(), rays, reps, width, height);

  const std::vector<rt::BenchRow> rows = rt::benchmarkHandArray(
      mesh, hands, rays, reps, width, height, seed);

  ensureParentDirectory(csvPath);
  std::string csvError;
  if (!rt::writeBenchCsv(csvPath, rows, csvError)) {
    std::fprintf(stderr, "failed to write CSV: %s\n", csvError.c_str());
    return 5;
  }
  std::printf("wrote %s\n", csvPath.c_str());

  // 汇总表。
  std::printf(
      "\nhands triangles rays build_ms brute_ms bvh_ms speedup "
      "brute_prim/ray bvh_prim/ray brute_aabb/ray bvh_aabb/ray match\n");
  for (const rt::BenchRow &r : rows) {
    std::printf("%5d %9d %4d %8.2f %9.2f %7.2f %7.1fx %13.1f %12.1f "
                "%13.1f %12.1f %s\n",
                r.hands, r.triangles, r.rays, r.buildMs, r.bruteMs, r.bvhMs,
                r.speedup, r.brutePrimPerRay, r.bvhPrimPerRay,
                r.bruteAabbPerRay, r.bvhAabbPerRay,
                r.identical ? "yes" : "NO");
  }
  const bool allMatch = std::all_of(rows.begin(), rows.end(),
                                    [](const rt::BenchRow &row) { return row.identical; });
  return !rows.empty() && allMatch ? 0 : 6;
}

// ---------------------------------------------------------------------------
//  bvhcheck：步骤 18 的建树统计与结构验证
// ---------------------------------------------------------------------------
struct BvhCheckRow {
  std::string caseName;
  std::string strategy;
  int primitives = 0;
  int nodes = 0;
  int leaves = 0;
  int maxDepth = 0;
  double averageLeafSize = 0.0;
  int maxLeafPrimitives = 0;
  int leafSize = 6;
  double buildMs = 0.0;
  bool sahUsed = false;
  bool valid = false;
  int stackCapacity = 0;
  std::string error;
};

int runBvhCheck(int argc, char **argv) {
  const int leafSize = std::max(1, getInt(argc, argv, "--leaf", 6));
  const std::string meshPath =
      getArg(argc, argv, "--mesh", "assets/hand_static.mesh");
  const std::string csvPath =
      getArg(argc, argv, "--csv",
             "../renders/extension/step18/bvh_tree_stats.csv");

  struct Case {
    std::string name;
    rt::Scene scene;
  };
  std::vector<Case> cases;
  cases.reserve(8);

  {
    Case c;
    c.name = "single_primitive";
    const int mat = c.scene.addMaterial(
        rt::makeLambert(glm::vec3(0.6f), "single"));
    c.scene.addSphere(glm::vec3(0.0f), 1.0f, mat);
    cases.push_back(std::move(c));
  }
  {
    Case c;
    c.name = "coincident_centroids";
    const int mat = c.scene.addMaterial(
        rt::makeLambert(glm::vec3(0.6f), "coincident"));
    for (int i = 0; i < 32; ++i) {
      c.scene.addSphere(glm::vec3(0.0f), 0.5f, mat);
    }
    cases.push_back(std::move(c));
  }
  {
    Case c;
    c.name = "elongated_triangles";
    const int mat = c.scene.addMaterial(
        rt::makeLambert(glm::vec3(0.6f), "elongated"));
    for (int i = 0; i < 192; ++i) {
      const float x = -20.0f + 0.21f * static_cast<float>(i);
      const float y = 0.013f * static_cast<float>(i % 17);
      const float z = 0.013f * static_cast<float>((i / 17) % 13);
      c.scene.addTriangle(glm::vec3(x, y, z),
                          glm::vec3(x + 8.0f, y + 0.001f, z),
                          glm::vec3(x + 0.02f, y + 0.003f, z + 0.001f),
                          mat);
    }
    cases.push_back(std::move(c));
  }
  {
    // All primitives lie on a line: bounds.surfaceArea() == 0. SAH must
    // fall back to the median splitter without dividing by zero.
    Case c;
    c.name = "collinear_degenerate";
    const int mat = c.scene.addMaterial(
        rt::makeLambert(glm::vec3(0.6f), "collinear"));
    for (int i = 0; i < 64; ++i) {
      const float x = 0.5f * static_cast<float>(i);
      c.scene.addTriangle(glm::vec3(x, 0.0f, 0.0f),
                          glm::vec3(x + 0.3f, 0.0f, 0.0f),
                          glm::vec3(x + 0.6f, 0.0f, 0.0f), mat);
    }
    cases.push_back(std::move(c));
  }

  {
    rt::TriangleMesh mesh;
    std::string meshError;
    if (rt::loadRtMesh(meshPath, mesh, meshError)) {
      rt::SceneSetup setup = rt::makeHandArrayScene(mesh, 1);
      Case c;
      c.name = "hand1";
      c.scene = std::move(setup.scene);
      cases.push_back(std::move(c));
    } else {
      std::fprintf(stderr, "warning: cannot load hand mesh: %s\n",
                   meshError.c_str());
    }
  }
  {
    rt::SceneSetup setup = rt::makeNightScene();
    Case c;
    c.name = "night";
    c.scene = std::move(setup.scene);
    cases.push_back(std::move(c));
  }

  std::vector<BvhCheckRow> rows;
  rows.reserve(cases.size() * 2);
  bool allValid = true;
  for (Case &c : cases) {
    for (rt::BvhSplitMode mode :
         {rt::BvhSplitMode::Median, rt::BvhSplitMode::Sah}) {
      c.scene.buildBvh(leafSize, mode);
      BvhCheckRow row;
      row.caseName = c.name;
      row.strategy = bvhSplitModeName(mode);
      row.primitives = static_cast<int>(c.scene.primitives.size());
      row.nodes = static_cast<int>(c.scene.bvh.nodeCount());
      row.leaves = c.scene.bvh.leafCount();
      row.maxDepth = c.scene.bvh.maxTreeDepth();
      row.averageLeafSize = c.scene.bvh.averageLeafSize();
      row.maxLeafPrimitives = c.scene.bvh.info.maxLeafPrimitives;
      row.leafSize = leafSize;
      row.buildMs = c.scene.bvhBuildMs;
      row.sahUsed = c.scene.bvh.info.sahUsed;
      row.stackCapacity = c.scene.bvh.traversalStackCapacity();
      std::string error;
      row.valid = c.scene.bvh.validate(c.scene.primitives, &error);
      row.error = error;
      allValid = allValid && row.valid;
      rows.push_back(row);
    }
  }

  std::printf("case strategy primitives nodes leaves max_depth avg_leaf "
              "max_leaf build_ms sah_used valid\n");
  for (const BvhCheckRow &r : rows) {
    std::printf("%-20s %-6s %10d %6d %6d %9d %8.2f %8d %9.3f %8d %5s\n",
                r.caseName.c_str(), r.strategy.c_str(), r.primitives,
                r.nodes, r.leaves, r.maxDepth, r.averageLeafSize,
                r.maxLeafPrimitives, r.buildMs, r.sahUsed ? 1 : 0,
                r.valid ? "yes" : "NO");
    if (!r.valid) {
      std::printf("  validation error: %s\n", r.error.c_str());
    }
  }

  ensureParentDirectory(csvPath);
  std::FILE *file = std::fopen(csvPath.c_str(), "wb");
  if (!file) {
    std::fprintf(stderr, "cannot write %s\n", csvPath.c_str());
    return 5;
  }
  std::fprintf(file,
               "case,strategy,primitives,nodes,leaves,max_depth,"
               "avg_leaf_size,max_leaf_primitives,leaf_size,build_ms,"
               "sah_used,valid,stack_capacity,error\n");
  for (const BvhCheckRow &r : rows) {
    std::fprintf(file, "%s,%s,%d,%d,%d,%d,%.4f,%d,%d,%.4f,%d,%d,%d,%s\n",
                 r.caseName.c_str(), r.strategy.c_str(), r.primitives,
                 r.nodes, r.leaves, r.maxDepth, r.averageLeafSize,
                 r.maxLeafPrimitives, r.leafSize, r.buildMs,
                 r.sahUsed ? 1 : 0, r.valid ? 1 : 0, r.stackCapacity,
                 r.error.c_str());
  }
  std::fclose(file);
  std::printf("wrote %s\n", csvPath.c_str());
  return allValid ? 0 : 6;
}

// ---------------------------------------------------------------------------
//  schedulebench：步骤 19 的线程/调度/阶段计时
// ---------------------------------------------------------------------------
int runScheduleBench(int argc, char **argv) {
  const bool preview = getInt(argc, argv, "--preview", 0) != 0;
  const int width = std::max(
      1, getInt(argc, argv, "--width", preview ? 96 : 320));
  const int height = std::max(
      1, getInt(argc, argv, "--height", preview ? 54 : 180));
  const rt::RenderSchedule schedule =
      parseSchedule(getArg(argc, argv, "--schedule", "rows"));
  const rt::BvhSplitMode splitMode =
      parseBvhSplitMode(getArg(argc, argv, "--bvh-strategy", "median"));
  const int threadsRequested = getInt(argc, argv, "--threads", 4);
  const int passes = std::max(1, getInt(argc, argv, "--passes", 4));
  const int areaSamples =
      std::max(1, getInt(argc, argv, "--area-samples", preview ? 2 : 4));
  const uint64_t seed = static_cast<uint64_t>(
      std::strtoull(getArg(argc, argv, "--seed", "2026").c_str(), nullptr, 10));
  const bool adaptive = getInt(argc, argv, "--adaptive", 0) != 0;
  const bool denoise = getInt(argc, argv, "--denoise", preview ? 0 : 1) != 0;
  const bool envOn = getInt(argc, argv, "--env", 1) != 0;
  const std::string label = getArg(
      argc, argv, "--label", preview ? "preview" : "static");
  const std::string csvPath = getArg(
      argc, argv, "--csv",
      preview ? "../renders/extension/step19/schedule_preview.csv"
              : "../renders/extension/step19/schedule_static.csv");

  rt::SceneSetup setup = rt::makeNightScene(
      1.5f, rt::NightBrassRoughness(), rt::nightLightingPreset("final"),
      glm::vec3(0.0f));
  rt::Scene &scene = setup.scene;
  bool envLoaded = false;
  if (envOn) {
    std::string envError;
    if (scene.environment.load("assets/studio_small_01_1k.hdr", envError)) {
      scene.hasEnvironment = true;
      envLoaded = true;
    } else {
      std::fprintf(stderr, "warning: cannot load environment: %s\n",
                   envError.c_str());
    }
  }
  scene.buildBvh(6, splitMode);
  setup.camera.setViewport(width, height);

  rt::RenderSettings settings;
  settings.width = width;
  settings.height = height;
  settings.seed = seed;
  settings.threads = threadsRequested;
  settings.spp = 1;
  settings.enableAreaLight = true;
  settings.areaLightSamples = areaSamples;
  settings.enablePointLights = true;
  settings.enableEnvironment = envLoaded;
  settings.envRotationDeg = 0.0f;
  settings.enableMirror = true;
  settings.enableGlass = true;
  settings.enableShadows = true;
  settings.maxDepth = 6;
  settings.stratifyLight = true;
  settings.progressiveJitter = true;
  settings.shadowMode = rt::ShadowMode::Transmissive;
  settings.schedule = schedule;
  settings.exposure = setup.recommendedExposure;

  rt::Progressive state;
  rt::Film raw, display;
  std::atomic<bool> cancel{false};
  std::vector<rt::Progressive::PassTiming> timings;
  timings.reserve(static_cast<size_t>(passes));
  for (int pass = 0; pass < passes; ++pass) {
    rt::RenderSettings passSettings = settings;
    passSettings.sampleOffset = pass;
    passSettings.spp = 1;
    passSettings.centerPixel = preview && pass == 0;
    state.step(scene, setup.camera, passSettings, adaptive && !preview, raw,
               display, cancel, denoise && !preview, preview);
    timings.push_back(state.lastTiming);
  }

  const rt::Progressive::PassTiming &first = timings.front();
  auto steadyField = [&](double rt::Progressive::PassTiming::*member) {
    std::vector<double> values;
    for (size_t i = 1; i < timings.size(); ++i) {
      values.push_back(timings[i].*member);
    }
    return values.empty() ? 0.0 : rt::median(values);
  };
  const int threadsActual = timings.back().threads;
  const uint64_t rawHash = hashFilm(raw);
  const uint64_t displayHash = hashFilm(display);
  const double peakMb = peakWorkingSetMB();

  ensureParentDirectory(csvPath);
  std::FILE *file = std::fopen(csvPath.c_str(), "wb");
  if (!file) {
    std::fprintf(stderr, "cannot write %s\n", csvPath.c_str());
    return 5;
  }
  std::fprintf(
      file,
      "label,scene,role,width,height,schedule,bvh_strategy,passes,seed,"
      "threads_requested,threads_actual,area_samples,adaptive,denoise,env,"
      "first_total_ms,first_setup_ms,first_render_ms,first_startup_ms,"
      "first_trace_ms,first_accumulate_ms,first_denoise_ms,"
      "steady_total_ms,steady_setup_ms,steady_render_ms,steady_startup_ms,"
      "steady_trace_ms,steady_accumulate_ms,steady_denoise_ms,"
      "peak_working_set_mb,raw_hash,display_hash\n");
  std::fprintf(
      file,
      "%s,night,%s,%d,%d,%s,%s,%d,%llu,%d,%d,%d,%d,%d,%d,"
      "%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,"
      "%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,"
      "%.3f,0x%016llx,0x%016llx\n",
      label.c_str(), preview ? "preview" : "static", width, height,
      scheduleName(schedule), bvhSplitModeName(splitMode), passes,
      static_cast<unsigned long long>(seed), threadsRequested, threadsActual,
      areaSamples, adaptive ? 1 : 0, (denoise && !preview) ? 1 : 0,
      envLoaded ? 1 : 0, first.totalMs, first.setupMs, first.renderMs,
      first.startupMs, first.traceMs, first.accumulateMs, first.denoiseMs,
      steadyField(&rt::Progressive::PassTiming::totalMs),
      steadyField(&rt::Progressive::PassTiming::setupMs),
      steadyField(&rt::Progressive::PassTiming::renderMs),
      steadyField(&rt::Progressive::PassTiming::startupMs),
      steadyField(&rt::Progressive::PassTiming::traceMs),
      steadyField(&rt::Progressive::PassTiming::accumulateMs),
      steadyField(&rt::Progressive::PassTiming::denoiseMs), peakMb,
      static_cast<unsigned long long>(rawHash),
      static_cast<unsigned long long>(displayHash));
  std::fclose(file);

  std::printf(
      "schedulebench: role=%s schedule=%s threads=%d(actual %d) "
      "size=%dx%d passes=%d M=%d\n"
      "first: total=%.3f ms setup=%.3f render=%.3f startup=%.3f "
      "trace=%.3f accumulate=%.3f denoise=%.3f\n"
      "steady: total=%.3f ms setup=%.3f render=%.3f startup=%.3f "
      "trace=%.3f accumulate=%.3f denoise=%.3f\n"
      "peak_working_set=%.2f MB raw_hash=0x%016llx display_hash=0x%016llx\n"
      "wrote %s\n",
      label.c_str(), scheduleName(schedule), threadsRequested, threadsActual,
      width, height, passes, areaSamples, first.totalMs, first.setupMs,
      first.renderMs, first.startupMs, first.traceMs, first.accumulateMs,
      first.denoiseMs,
      steadyField(&rt::Progressive::PassTiming::totalMs),
      steadyField(&rt::Progressive::PassTiming::setupMs),
      steadyField(&rt::Progressive::PassTiming::renderMs),
      steadyField(&rt::Progressive::PassTiming::startupMs),
      steadyField(&rt::Progressive::PassTiming::traceMs),
      steadyField(&rt::Progressive::PassTiming::accumulateMs),
      steadyField(&rt::Progressive::PassTiming::denoiseMs), peakMb,
      static_cast<unsigned long long>(rawHash),
      static_cast<unsigned long long>(displayHash), csvPath.c_str());
  return 0;
}

// ---------------------------------------------------------------------------
//  envprobe 子命令：打印 HDR 在几个关键方向上的颜色，核对上下方向
// ---------------------------------------------------------------------------
int runEnvProbe(int argc, char **argv) {
  const std::string path = getArg(argc, argv, "--env", "");
  if (path.empty()) {
    std::fprintf(stderr, "envprobe requires --env <hdr>\n");
    return 1;
  }

  rt::EnvironmentMap env;
  std::string error;
  if (!env.load(path, error)) {
    std::fprintf(stderr, "cannot load environment: %s\n", error.c_str());
    return 2;
  }

  struct DirName {
    const char *name;
    glm::vec3 dir;
  };
  const DirName dirs[] = {
      {"top (+Y)", glm::vec3(0.0f, 1.0f, 0.0f)},
      {"bottom (-Y)", glm::vec3(0.0f, -1.0f, 0.0f)},
      {"+X", glm::vec3(1.0f, 0.0f, 0.0f)},
      {"-X", glm::vec3(-1.0f, 0.0f, 0.0f)},
      {"+Z", glm::vec3(0.0f, 0.0f, 1.0f)},
      {"-Z (forward)", glm::vec3(0.0f, 0.0f, -1.0f)},
  };

  std::printf("environment: %s (%dx%d)\n", path.c_str(), env.width, env.height);
  for (const DirName &d : dirs) {
    const glm::vec3 c = env.sample(d.dir);
    const float lum = 0.2126f * c.x + 0.7152f * c.y + 0.0722f * c.z;
    std::printf("%-14s rgb=(%.5f %.5f %.5f) luminance=%.5f\n", d.name, c.x,
                c.y, c.z, lum);
  }
  return 0;
}

// ---------------------------------------------------------------------------
//  envdump 子命令：把 HDR 经纬图导出为 PPM，便于核对方向与内容
// ---------------------------------------------------------------------------
int runEnvDump(int argc, char **argv) {
  const std::string path = getArg(argc, argv, "--env", "");
  const std::string out = getArg(argc, argv, "--out", "../renders/env_equirect.ppm");
  if (path.empty()) {
    std::fprintf(stderr, "envdump requires --env <hdr>\n");
    return 1;
  }

  rt::EnvironmentMap env;
  std::string error;
  if (!env.load(path, error)) {
    std::fprintf(stderr, "cannot load environment: %s\n", error.c_str());
    return 2;
  }

  rt::Film film(env.width, env.height);
  film.pixels = env.pixels;  // 行 0 = 图像顶部
  ensureParentDirectory(out);
  if (!film.savePPM(out, getFloat(argc, argv, "--exposure", 1.0f),
                    rt::ToneMapMode::ACES)) {
    std::fprintf(stderr, "cannot write %s\n", out.c_str());
    return 3;
  }
  std::printf("wrote %s (%dx%d)\n", out.c_str(), env.width, env.height);
  return 0;
}

}  // namespace

int main(int argc, char **argv) {
  if (argc < 2 || hasFlag(argc, argv, "--help") || hasFlag(argc, argv, "-h")) {
    printUsage();
    return 0;
  }

  const std::string command = argv[1];
  if (command == "bench") {
    return runBench(argc, argv);
  }
  if (command == "bvhcheck") {
    return runBvhCheck(argc, argv);
  }
  if (command == "schedulebench") {
    return runScheduleBench(argc, argv);
  }
  if (command == "envprobe") {
    return runEnvProbe(argc, argv);
  }
  if (command == "envdump") {
    return runEnvDump(argc, argv);
  }
  if (command != "render") {
    std::fprintf(stderr, "unknown command: %s\n", command.c_str());
    printUsage();
    return 1;
  }

  // -------------------------------------------------------------------------
  //  1. 解析渲染设置
  // -------------------------------------------------------------------------
  rt::RenderSettings settings;
  settings.width = getInt(argc, argv, "--width", 640);
  settings.height = getInt(argc, argv, "--height", 360);
  if (settings.width <= 0 || settings.height <= 0) {
    std::fprintf(stderr, "width and height must be positive\n");
    return 1;
  }
  settings.spp = std::max(1, getInt(argc, argv, "--spp", 1));
  settings.seed = static_cast<uint64_t>(
      std::strtoull(getArg(argc, argv, "--seed", "1").c_str(), nullptr, 10));
  settings.threads = getInt(argc, argv, "--threads", 1);
  const bool exposureSpecified = !getArg(argc, argv, "--exposure").empty();
  settings.exposure = getFloat(argc, argv, "--exposure", 1.0f);
  // -1 表示命令行没有显式指定，稍后采用场景推荐值（例如玻璃场景关阴影）。
  const int shadowsArg = getInt(argc, argv, "--shadows", -1);
  settings.maxDepth = std::max(0, getInt(argc, argv, "--depth", 6));
  settings.enableMirror = getInt(argc, argv, "--mirror", 1) != 0;
  settings.enableGlass = getInt(argc, argv, "--glass", 1) != 0;
  settings.shadowMode =
      parseShadowMode(getArg(argc, argv, "--shadow-mode", "transmissive"));
  settings.schedule =
      parseSchedule(getArg(argc, argv, "--schedule", "rows"));
  const std::string tintArg = getArg(argc, argv, "--glass-tint", "");
  const bool tintSpecified = !tintArg.empty();
  const rt::GlassTint tint = parseGlassTint(tintArg);
  settings.enableAreaLight = getInt(argc, argv, "--area", 0) != 0;
  settings.areaLightSamples = std::max(1, getInt(argc, argv, "--area-samples", 4));
  const int pointArg = getInt(argc, argv, "--point", -1);
  settings.debug = parseDebug(getArg(argc, argv, "--debug", ""));

  const std::string sceneName = getArg(argc, argv, "--scene", "sphere");
  const std::string outPath =
      getArg(argc, argv, "--out", "../renders/render.ppm");
  const std::string pfmPath = getArg(argc, argv, "--pfm", "");

  // -------------------------------------------------------------------------
  //  2. 构建场景
  // -------------------------------------------------------------------------
  rt::SceneSetup setup;
  std::string meshError;

  if (sceneName == "direction") {
    setup = rt::makeDirectionScene();
    // 方向图默认调试模式。
    if (settings.debug == rt::DebugMode::None) {
      settings.debug = rt::DebugMode::Direction;
    }
  } else if (sceneName == "sphere") {
    setup = rt::makeSphereScene();
    if (settings.debug == rt::DebugMode::None) {
      settings.debug = rt::DebugMode::Normal;
    }
  } else if (sceneName == "checker") {
    setup = rt::makeCheckerScene();
  } else if (sceneName == "shadow") {
    setup = rt::makeShadowScene(getFloat(argc, argv, "--light-x", -3.5f));
  } else if (sceneName == "mirror") {
    setup = rt::makeMirrorScene(getFloat(argc, argv, "--lamp-x", -3.4f),
                                getFloat(argc, argv, "--lamp-z", 3.5f),
                                getFloat(argc, argv, "--lamp-y", 1.6f));
  } else if (sceneName == "glass") {
    setup = rt::makeGlassScene(getFloat(argc, argv, "--ior", 1.5f));
  } else if (sceneName == "glassshadow") {
    // 真正移除球体的对照组：--no-sphere 不向 Scene 加入任何玻璃图元。
    const bool includeSphere = !hasFlag(argc, argv, "--no-sphere");
    const glm::vec3 sigmaA =
        tintSpecified ? rt::glassTintSigmaA(tint) : glm::vec3(0.0f);
    setup = rt::makeTransmissionShadowScene(
        getFloat(argc, argv, "--ior", 1.5f), includeSphere, sigmaA);
  } else if (sceneName == "metal") {
    setup = rt::makeMetalScene(getFloat(argc, argv, "--roughness", 0.35f),
                               getInt(argc, argv, "--brass-legacy", 0) != 0);
  } else if (sceneName == "area") {
    setup = rt::makeAreaScene(getFloat(argc, argv, "--roughness", 0.35f));
  } else if (sceneName == "hand") {
    std::string meshPath = getArg(argc, argv, "--mesh", "assets/hand_static.mesh");
    setup = rt::makeHandScene(meshPath, &meshError);
    if (!meshError.empty()) {
      std::fprintf(stderr, "warning: %s\n", meshError.c_str());
    }
  } else if (sceneName == "envsphere") {
    setup = rt::makeEnvSphereScene();
  } else if (sceneName == "handarray") {
    std::string meshPath =
        getArg(argc, argv, "--mesh", "assets/hand_static.mesh");
    rt::TriangleMesh mesh;
    if (!rt::loadRtMesh(meshPath, mesh, meshError)) {
      std::fprintf(stderr, "cannot load hand mesh: %s\n", meshError.c_str());
      return 4;
    }
    const int hands = getInt(argc, argv, "--hands", 1);
    setup = rt::makeHandArrayScene(mesh, hands);
  } else if (sceneName == "night") {
    rt::NightBrassRoughness brass;
    // 保留旧参数 --roughness 作为外环粗糙度；其余部件有各自默认值。
    brass.outerRing = getFloat(argc, argv, "--roughness", brass.outerRing);
    brass.innerRing =
        getFloat(argc, argv, "--inner-roughness", brass.innerRing);
    brass.base = getFloat(argc, argv, "--base-roughness", brass.base);
    brass.mirrorFrame =
        getFloat(argc, argv, "--frame-roughness", brass.mirrorFrame);
    const rt::NightLightingPreset lighting =
        rt::nightLightingPreset(getArg(argc, argv, "--light-preset", "final"));
    const glm::vec3 sigmaA =
        tintSpecified ? rt::glassTintSigmaA(tint) : glm::vec3(0.0f);
    setup = rt::makeNightScene(getFloat(argc, argv, "--ior", 1.5f), brass,
                               lighting, sigmaA);
  } else {
    std::fprintf(stderr, "unknown scene: %s\n", sceneName.c_str());
    return 2;
  }

  // 可选：加载 HDR 环境贴图。未指定 --env 时保持背景色。
  const std::string envPath = getArg(argc, argv, "--env", "");
  if (!envPath.empty()) {
    std::string envError;
    if (setup.scene.environment.load(envPath, envError)) {
      setup.scene.hasEnvironment = true;
      // 夜景场景把环境强度放进灯光预设；其他场景默认 1.0。
      setup.scene.environmentIntensity =
          getFloat(argc, argv, "--env-intensity",
                   setup.scene.environmentIntensity);
      settings.enableEnvironment = true;
      settings.envRotationDeg = getFloat(argc, argv, "--env-rotation", 0.0f);
      std::printf("environment: %s (%dx%d)\n", envPath.c_str(),
                  setup.scene.environment.width,
                  setup.scene.environment.height);
    } else {
      std::fprintf(stderr, "warning: cannot load environment: %s\n",
                   envError.c_str());
    }
  }

  // 场景推荐的曝光只在命令行未显式指定时采用（与展台共用预设）。
  if (!exposureSpecified) {
    settings.exposure = setup.recommendedExposure;
  }

  // 主灯总功率缩放（调试曝光/金色高光用）。
  const float powerScale = getFloat(argc, argv, "--power", 1.0f);
  if (setup.scene.mainLightPresent && setup.scene.useAreaLight &&
      std::fabs(powerScale - 1.0f) > 1e-6f) {
    setup.scene.areaLightPower *= powerScale;
    setup.scene.areaLight.setTotalPower(setup.scene.areaLightPower,
                                        setup.scene.areaLightColor);
    if (setup.scene.mainPointLightIndex >= 0) {
      setup.scene.pointLights[static_cast<size_t>(
                                 setup.scene.mainPointLightIndex)]
          .intensity = setup.scene.areaLightColor *
                       setup.scene.areaLightPower;
    }
  }

  // 面光源尺寸缩放：保持总功率不变，Le 随面积反比调整。
  const float lightScale = getFloat(argc, argv, "--light-size", 1.0f);
  if (setup.scene.mainLightPresent && setup.scene.useAreaLight &&
      std::fabs(lightScale - 1.0f) > 1e-6f) {
    rt::RectLight &L = setup.scene.areaLight;
    const glm::vec3 c = L.center();
    L.edgeU *= lightScale;
    L.edgeV *= lightScale;
    L.corner = c - 0.5f * (L.edgeU + L.edgeV);
    L.setTotalPower(setup.scene.areaLightPower, setup.scene.areaLightColor);
    std::printf("area light scaled x%.3f: area=%.3f Le=(%.2f %.2f %.2f) "
                "Le*A=(%.2f %.2f %.2f)\n",
                lightScale, L.area(), L.emission.x, L.emission.y, L.emission.z,
                L.totalPower().x, L.totalPower().y, L.totalPower().z);
  }

  // 点光开关：显式 --point 优先；否则默认保留所有点光。
  // 面光源模式下只关闭“同位置主点光”（通过 mainPointLightIndex），
  // 保留补光/灯旁小光，保证面光与点光对照的只是主灯本身。
  if (pointArg >= 0) {
    settings.enablePointLights = (pointArg != 0);
  } else {
    settings.enablePointLights = true;
  }

  // 只启用一种主灯：预设允许主灯时，--area 1 开面光、关主点光；
  // --area 0 则关面光、按 --point 决定是否开同位置主点光。
  // fill/beacon/back 预设中 mainLightPresent=false，两种主灯都不启用。
  setup.scene.areaLight.enabled =
      setup.scene.mainLightPresent && settings.enableAreaLight;
  if (setup.scene.mainPointLightIndex >= 0) {
    const size_t idx = static_cast<size_t>(setup.scene.mainPointLightIndex);
    setup.scene.pointLights[idx].enabled =
        setup.scene.mainLightPresent && !settings.enableAreaLight &&
        settings.enablePointLights;
  }

  if (setup.scene.useAreaLight) {
    const rt::RectLight &L = setup.scene.areaLight;
    std::printf("main_light=%s power=%.2f area=%.4f Le=(%.3f %.3f %.3f) "
                "Le*A=(%.3f %.3f %.3f) exposure=%.3f\n",
                settings.enableAreaLight ? "area" : "point",
                setup.scene.areaLightPower, L.area(), L.emission.x,
                L.emission.y, L.emission.z, L.totalPower().x,
                L.totalPower().y, L.totalPower().z, settings.exposure);
  }

  // 调试视图（方向/法线/深度/图元号）本身已经是 [0,1] 的显示值，
  // 不能再做 ACES 等 HDR 色调映射，否则 0.5 会被压成 0.616，颜色对不上。
  if (settings.debug != rt::DebugMode::None) {
    settings.toneMap = rt::ToneMapMode::None;
  }

  // 可选：把图元顺序反转，用于验证“最近命中与存储顺序无关”。
  if (hasFlag(argc, argv, "--reverse")) {
    std::reverse(setup.scene.primitives.begin(), setup.scene.primitives.end());
  }

  // 阴影开关：命令行显式指定则优先，否则用场景推荐值。
  settings.enableShadows =
      (shadowsArg >= 0) ? (shadowsArg != 0) : setup.enableShadows;

  // BVH：必须在图元全部加入（以及 --reverse 重排）之后构建。
  const int bvhArg = getInt(argc, argv, "--bvh", 0);
  if (bvhArg != 0) {
    setup.scene.buildBvh(
        getInt(argc, argv, "--leaf", 6),
        parseBvhSplitMode(getArg(argc, argv, "--bvh-strategy", "median")));
    settings.useBvh = true;
  }

  // 可选：覆盖相机 fov，以及围绕目标点做轨道旋转（方向图/球体圆度测试）。
  const float fov = getFloat(argc, argv, "--fov", 0.0f);
  if (fov > 1.0f) {
    setup.camera.vfovDeg = fov;
  }
  const float orbitDistance = getFloat(argc, argv, "--distance", 0.0f);
  if (orbitDistance > 0.0f) {
    const float yaw = getFloat(argc, argv, "--yaw", 0.0f);
    const float pitch = getFloat(argc, argv, "--pitch", 0.0f);
    setup.camera =
        rt::Camera::orbit(setup.camera.target, orbitDistance, yaw, pitch,
                          setup.camera.vfovDeg);
  }
  setup.camera.setViewport(settings.width, settings.height);

  // -------------------------------------------------------------------------
  //  3. 渲染
  // -------------------------------------------------------------------------
  rt::Film film;
  rt::RenderStats stats;
  rt::renderImage(setup.scene, setup.camera, settings, film, stats);

  // -------------------------------------------------------------------------
  //  4. 输出
  // -------------------------------------------------------------------------
  ensureParentDirectory(outPath);
  if (!film.savePPM(outPath, settings.exposure, settings.toneMap)) {
    std::fprintf(stderr, "failed to write %s\n", outPath.c_str());
    return 3;
  }
  if (!pfmPath.empty()) {
    ensureParentDirectory(pfmPath);
    if (!film.savePFM(pfmPath)) {
      std::fprintf(stderr, "failed to write %s\n", pfmPath.c_str());
      return 3;
    }
  }

  // -------------------------------------------------------------------------
  //  5. 统计
  // -------------------------------------------------------------------------
  std::printf(
      "scene=%s size=%dx%d spp=%d scene_prims=%zu threads=%d\n"
      "time=%.1f ms  camera_rays=%llu  shadow_rays=%llu\n"
      "reflect_rays=%llu  refract_rays=%llu\n"
      "primitive_tests=%llu  aabb_tests=%llu  hits=%llu\n"
      "backend=%s  bvh_nodes=%zu  bvh_build_ms=%.2f  "
      "bvh_strategy=%s  bvh_max_depth=%d  bvh_avg_leaf=%.2f  schedule=%s\n",
      setup.scene.name.c_str(), settings.width, settings.height, settings.spp,
      setup.scene.primitives.size(), stats.threads, stats.milliseconds,
      static_cast<unsigned long long>(stats.cameraRays),
      static_cast<unsigned long long>(stats.trace.shadowRays),
      static_cast<unsigned long long>(stats.trace.reflectionRays),
      static_cast<unsigned long long>(stats.trace.refractionRays),
      static_cast<unsigned long long>(stats.trace.primitiveTests),
      static_cast<unsigned long long>(stats.trace.aabbTests),
      static_cast<unsigned long long>(stats.trace.hits),
      setup.scene.useBvh ? "bvh" : "brute-force",
      setup.scene.bvh.nodeCount(), setup.scene.bvhBuildMs,
      bvhSplitModeName(setup.scene.bvhSplitMode),
      setup.scene.bvh.maxTreeDepth(), setup.scene.bvh.averageLeafSize(),
      scheduleName(settings.schedule));

  return 0;
}
