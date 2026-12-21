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

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

namespace {

// 打印用法。
void printUsage() {
  std::printf(
      "mini ray tracer (night chart room)\n"
      "usage:\n"
      "  raytracer render [options]\n"
      "  raytracer bench  [options]\n"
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
      "  --hands <1,4,16>                          hand array sizes\n"
      "  --rays <int> --reps <int>                 rays per backend / repetitions\n"
      "  --csv <path>                              output CSV\n");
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
//  bench 子命令：1/4/16 只手阵列的暴力 vs BVH 射线级基准
// ---------------------------------------------------------------------------
int runBench(int argc, char **argv) {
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
    setup.scene.buildBvh(getInt(argc, argv, "--leaf", 6));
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
      "backend=%s  bvh_nodes=%zu  bvh_build_ms=%.2f\n",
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
      setup.scene.bvh.nodeCount(), setup.scene.bvhBuildMs);

  return 0;
}
