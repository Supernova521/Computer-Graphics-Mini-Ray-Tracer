// ============================================================================
//  src/viewer_main.cpp  —— 夜航星图室 · OpenGL 3.3 + ImGui 交互展台（步骤 12）
// ============================================================================
//  功能
//  ---------------------------------------------------------------------------
//  1. 把 CPU 光追的颜色缓冲作为 2D 纹理显示在窗口左侧；
//  2. 右侧 ImGui 面板提供：镜面开关、IOR、铜环粗糙度、环境旋转、
//     矩形灯尺寸、像素 spp、灯面样本数、BVH 开关、分辨率缩放、曝光；
//  3. 渐进式采样：后台逐 pass 渲染，UI 线程负责事件和显示；
//  4. 鼠标拖拽旋转、滚轮缩放；拖动时低分辨率快速预览，松开后恢复全分辨率；
//  5. 改变相机、材质、灯光、几何参数时清空旧累计（避免混入过期样本）。
//
//  与离线渲染的关系
//  ---------------------------------------------------------------------------
//  它调用与 CLI 完全相同的 Scene / Camera / renderImage，只是把 Film 的
//  线性结果转成 RGBA8 纹理显示；因此窗口版与离线版画面一致。
//
//  构建（见 scripts/build.ps1 -Viewer）
//      g++ -std=c++17 -O2 -fno-tree-vectorize -Iinclude -Ithird_party
//          -Ithird_party/imgui -Ithird_party/imgui/backends
//          src/viewer_main.cpp src/stb_image_impl.cpp src/stb_image_write_impl.cpp
//          third_party/imgui/imgui.cpp ...
//          third_party/lib/glfw3.dll third_party/lib/glew32.dll
//          -lopengl32 -lgdi32 -o build/viewer.exe
// ============================================================================

#include "rt/film.h"
#include "rt/integrator.h"
#include "rt/night_scene.h"
#include "rt/viewer_filter.h"
#include "rt/progressive.h"
#include <memory>

#include <GL/glew.h>
#include <GLFW/glfw3.h>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "stb_image_write.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <future>
#include <string>
#include <vector>

namespace {

// ---------------------------------------------------------------------------
//  程序参数
// ---------------------------------------------------------------------------
struct Options {
  bool smoke = false;         // 自动跑若干帧后退出（用于无显示器验证）
  bool asyncSmoke = false;    // smoke 模式下验证后台渲染路径
  bool dragSmoke = false;
  bool resetSmoke = false;    // 在后台 pass 未完成时触发 Reset camera
  bool timing = false;        // 打印每轮分段计时（步骤 19）
  bool hidden = false;        // 隐藏窗口
  int frames = 8;             // smoke 模式帧数
  std::string screenshot;     // 截图路径（同 stem 同时输出 PPM 和 PNG）
};

Options g_options;

rt::RenderSchedule renderScheduleFromIndex(int index) {
  if (index == 1) {
    return rt::RenderSchedule::Tiles16x16;
  }
  if (index == 2) {
    return rt::RenderSchedule::Tiles32x16;
  }
  return rt::RenderSchedule::Rows;
}

rt::BvhSplitMode bvhSplitModeFromIndex(int index) {
  return index == 1 ? rt::BvhSplitMode::Sah : rt::BvhSplitMode::Median;
}

// 把命令行参数解析成 Options。
Options parseOptions(int argc, char **argv) {
  Options o;
  for (int i = 1; i < argc; ++i) {
    if (std::strcmp(argv[i], "--smoke") == 0) {
      o.smoke = true;
    } else if (std::strcmp(argv[i], "--drag-smoke") == 0) {
      o.smoke = o.asyncSmoke = o.dragSmoke = true;
    } else if (std::strcmp(argv[i], "--async-smoke") == 0) {
      o.smoke = true;
      o.asyncSmoke = true;
    } else if (std::strcmp(argv[i], "--reset-smoke") == 0) {
      o.smoke = o.asyncSmoke = o.resetSmoke = true;
    } else if (std::strcmp(argv[i], "--timing") == 0) {
      o.timing = true;
    } else if (std::strcmp(argv[i], "--hidden") == 0) {
      o.hidden = true;
    } else if (std::strcmp(argv[i], "--frames") == 0 && i + 1 < argc) {
      o.frames = std::max(1, std::atoi(argv[++i]));
    } else if (std::strcmp(argv[i], "--screenshot") == 0 && i + 1 < argc) {
      o.screenshot = argv[++i];
    }
  }
  return o;
}

// 两种格式共用已编码的、从上到下排列的 8 位 RGB，避免重复做色调映射。
std::string screenshotExtension(const std::filesystem::path &path) {
  std::string extension = path.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return extension;
}

bool writeScreenshotImage(const std::filesystem::path &path, int width, int height,
                          const std::vector<unsigned char> &rgb) {
  const std::string extension = screenshotExtension(path);
  const std::string filename = path.u8string();
  std::ofstream out(path, std::ios::binary);
  bool encoded = false;
  if (out) {
    if (extension == ".ppm") {
      out << "P6\n" << width << ' ' << height << "\n255\n";
      out.write(reinterpret_cast<const char *>(rgb.data()),
                static_cast<std::streamsize>(rgb.size()));
      encoded = true;
    } else if (extension == ".png") {
      // 回调使用同一条文件流，编码后仍可检查写入和 close 是否成功。
      encoded = stbi_write_png_to_func(
          [](void *context, void *data, int size) {
            static_cast<std::ofstream *>(context)->write(
                static_cast<const char *>(data), size);
          },
          &out, width, height, 3, rgb.data(), static_cast<ptrdiff_t>(width) * 3) != 0;
    }
    out.close();
  }
  if (!encoded || !out) {
    std::fprintf(stderr, "failed to save screenshot: %s\n", filename.c_str());
    return false;
  }
  std::printf("saved %s (%dx%d)\n", filename.c_str(), width, height);
  return true;
}

bool writeScreenshotPair(const std::filesystem::path &requested, int width, int height,
                         const std::vector<unsigned char> &rgb) {
  const std::string extension = screenshotExtension(requested);
  if (extension != ".ppm" && extension != ".png") {
    std::fprintf(stderr, "screenshot path must end with .ppm or .png: %s\n",
                 requested.u8string().c_str());
    return false;
  }
  if (width <= 0 || height <= 0 ||
      rgb.size() != static_cast<size_t>(width) * height * 3) {
    std::fprintf(stderr, "invalid screenshot pixels (%dx%d)\n", width, height);
    return false;
  }
  auto companion = requested;
  companion.replace_extension(extension == ".ppm" ? ".png" : ".ppm");
  const bool first = writeScreenshotImage(requested, width, height, rgb);
  const bool second = writeScreenshotImage(companion, width, height, rgb);
  return first && second;
}

std::filesystem::path timestampedScreenshotPath(std::time_t now) {
  const std::tm local = *std::localtime(&now);
  char timestamp[32];
  std::strftime(timestamp, sizeof(timestamp), "%Y%m%d_%H%M%S", &local);
  const std::string stem = std::string("viewer_screenshot_") + timestamp;
  for (unsigned suffix = 1;; ++suffix) {
    const std::string name = stem + (suffix == 1 ? "" : "_" + std::to_string(suffix));
    auto ppm = std::filesystem::path("../renders") / (name + ".ppm");
    auto png = ppm;
    png.replace_extension(".png");
    // 任一格式已存在就换下一个编号，保护不完整的旧文件对。
    if (!std::filesystem::exists(ppm) && !std::filesystem::exists(png)) return ppm;
  }
}

// ---------------------------------------------------------------------------
//  Viewer：窗口、场景、渐进缓冲与 ImGui 状态
// ---------------------------------------------------------------------------
class Viewer {
 public:
  Viewer() = default;

  bool initialize();
  void shutdown();
  int run();

 private:
  // ---- 窗口 / OpenGL ----
  GLFWwindow *window_ = nullptr;
  GLuint texture_ = 0;
  int windowWidth_ = 1400;
  int windowHeight_ = 820;

  // ---- 场景 ----
  rt::SceneSetup setup_;
  rt::RenderSettings settings_;
  rt::EnvironmentMap env_;
  bool envLoaded_ = false;
  std::string envPath_ = "assets/studio_small_01_1k.hdr";

  // 面光源基准（用于尺寸缩放时保持总功率）。
  glm::vec3 areaBaseU_{1.0f};
  glm::vec3 areaBaseV_{1.0f};
  glm::vec3 areaCenter_{0.0f};
  float areaPower_ = 1000.0f;
  glm::vec3 areaColor_{1.0f};

  // ---- 相机轨道 ----
  glm::vec3 target_{0.0f, 1.14f, -0.05f};
  float yaw_ = 0.0f;
  float pitch_ = 0.0f;
  float distance_ = 6.36f;
  float baseYaw_ = 0.0f;
  float basePitch_ = 0.0f;
  float baseDistance_ = 6.36f;
  glm::vec3 baseTarget_{0.0f, 1.14f, -0.05f};

  // ---- 渐进采样 ----
  rt::Film accum_;             // 线性累加
  int samples_ = 0;
  int targetSpp_ = 12;
  int baseWidth_ = 992;
  int baseHeight_ = 558;
  int resolutionPercent_ = 100;
  rt::Film protectedAccum_;
  std::shared_ptr<rt::Progressive> progress_;
  bool adaptive_ = true;
  float averageSpp_ = 0;
  int areaSamples_ = 4;
  float exposure_ = 1.15f;
  double lastPassMs_ = 0.0;
  double lastUploadMs_ = 0.0;
  rt::Progressive::PassTiming lastTiming_;
  bool viewDirty_ = false;

  struct BackgroundPass {
    rt::Film film;
    rt::Film display;
    double milliseconds = 0.0;
    uint64_t generation = 0;
    rt::Progressive::PassTiming timing;
  };
  std::future<BackgroundPass> backgroundPass_;
  bool backgroundPassPending_ = false;
  bool sceneDirty_ = false;
  bool previewPending_ = false;
  std::atomic<bool> cancel_{false};
  int previewUpdates_ = 0;
  uint64_t accumulationGeneration_ = 0;
  long long staleResultsDropped_ = 0;

  // ---- 开关 / 参数 ----
  bool useMirror_ = true;
  bool useBvh_ = true;
  bool useArea_ = true;
  float ior_ = 1.5f;
  // 四类黄铜部件分别使用自己的粗糙度（步骤 15）。
  float ringRoughness_ = 0.30f;
  float innerRingRoughness_ = 0.12f;
  float baseRoughness_ = 0.55f;
  float mirrorFrameRoughness_ = 0.30f;
  float envRotation_ = 0.0f;
  float lightScale_ = 1.0f;
  float lightPowerScale_ = 1.0f;
  // 与离线 CLI 共用 nightLightingPreset() 的灯光组合。
  int lightPresetIndex_ = 0;
  bool useGlassShadow_ = true;
  int glassTintIndex_ = 0;

  // ---- 加速结构与任务调度（步骤 18/19）----
  int bvhStrategy_ = 0;      // 0 = median, 1 = SAH
  int schedule_ = 0;         // 0 = rows, 1 = 16x16, 2 = 32x16
  bool bvhNeedsRebuild_ = false;

  // ---- 交互 ----
  bool rotating_ = false;
  bool previewMode_ = false;
  double nextPreviewTime_ = 0.0;
  std::vector<unsigned char> rgba_;
  std::vector<unsigned char> filterScratch_;
  bool denoise_ = true;

  // 当前渲染分辨率。
  int renderWidth() const {
    return std::max(160, baseWidth_ * resolutionPercent_ / 100);
  }
  int renderHeight() const {
    return std::max(90, baseHeight_ * resolutionPercent_ / 100);
  }

  void initCamera();
  void applyCamera();
  void resetCamera();

  void applySceneParameters();
  void applyLightSize();
  void buildBvh(bool enable);

  void resetAccumulation();
  void renderOnePass();
  void renderInteractiveFrame(double now);
  void launchBackgroundPass();
  void collectBackgroundPass(bool wait = false);
  void updateTexture();
  void saveScreenshot(const std::string &path);
  void logPassTiming(const char *phase);

  void drawUI();
  void updateCameraDrag();
};

// ---------------------------------------------------------------------------
//  初始化
// ---------------------------------------------------------------------------
bool Viewer::initialize() {
  glfwSetErrorCallback([](int code, const char *desc) {
    std::fprintf(stderr, "GLFW error %d: %s\n", code, desc);
  });
  if (!glfwInit()) {
    std::fprintf(stderr, "GLFW init failed\n");
    return false;
  }

  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
  if (g_options.hidden || g_options.smoke) {
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
  }

  window_ = glfwCreateWindow(windowWidth_, windowHeight_,
                             "Night Chart Room - Mini Ray Tracer", nullptr,
                             nullptr);
  if (!window_) {
    std::fprintf(stderr, "GLFW window creation failed\n");
    glfwTerminate();
    return false;
  }
  glfwMakeContextCurrent(window_);
  // Hidden benchmarks do not present to a monitor. Avoid driver throttling on swap.
  glfwSwapInterval(g_options.smoke ? 0 : 1);

  glewExperimental = GL_TRUE;
  const GLenum glewStatus = glewInit();
  if (glewStatus != GLEW_OK) {
    std::fprintf(stderr, "GLEW init failed: %s\n",
                 reinterpret_cast<const char *>(
                     glewGetErrorString(glewStatus)));
    glfwDestroyWindow(window_);
    glfwTerminate();
    return false;
  }
  while (glGetError() != GL_NO_ERROR) {
  }

  std::printf("OpenGL: %s\n",
              reinterpret_cast<const char *>(glGetString(GL_VERSION)));

  // ImGui。
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO &io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
  ImGui::StyleColorsDark();
  ImGui::GetStyle().WindowRounding = 0.0f;
  ImGui_ImplGlfw_InitForOpenGL(window_, true);
  ImGui_ImplOpenGL3_Init("#version 330");

  // 纹理。
  glGenTextures(1, &texture_);
  glBindTexture(GL_TEXTURE_2D, texture_);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  const unsigned char placeholder[4] = {0, 0, 0, 255};
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA,
               GL_UNSIGNED_BYTE, placeholder);

  // 场景：材质粗糙度与灯光都来自共享预设；默认 final 灯光。
  rt::NightBrassRoughness brass;
  brass.outerRing = ringRoughness_;
  brass.innerRing = innerRingRoughness_;
  brass.base = baseRoughness_;
  brass.mirrorFrame = mirrorFrameRoughness_;
  setup_ = rt::makeNightScene(1.5f, brass,
                              rt::nightLightingPreset("final"),
                              rt::glassTintSigmaA(rt::GlassTint::Clear));
  exposure_ = setup_.recommendedExposure;

  // 环境。
  std::string envError;
  if (env_.load(envPath_, envError)) {
    envLoaded_ = true;
    setup_.scene.environment = env_;
    setup_.scene.hasEnvironment = true;
    // 强度由 NightLightingPreset 提供，离线与展台共用。
    std::printf("environment loaded: %dx%d intensity=%.2f\n", env_.width,
                env_.height, setup_.scene.environmentIntensity);
  } else {
    std::fprintf(stderr, "warning: %s\n", envError.c_str());
  }

  // 面光源基准。
  areaBaseU_ = setup_.scene.areaLight.edgeU;
  areaBaseV_ = setup_.scene.areaLight.edgeV;
  areaCenter_ = setup_.scene.areaLight.center();
  areaPower_ = setup_.scene.areaLightPower;
  areaColor_ = setup_.scene.areaLightColor;
  lightPowerScale_ = 1.0f;

  // 灯光/材质/BVH。
  applySceneParameters();
  buildBvh(true);

  // 相机。
  initCamera();
  resetAccumulation();

  std::printf("scene primitives: %zu, BVH nodes: %zu (%.2f ms)\n",
              setup_.scene.primitives.size(), setup_.scene.bvh.nodeCount(),
              setup_.scene.bvhBuildMs);
  return true;
}

// ---------------------------------------------------------------------------
//  相机
// ---------------------------------------------------------------------------
void Viewer::initCamera() {
  target_ = setup_.camera.target;
  const glm::vec3 off = setup_.camera.position - target_;
  distance_ = glm::length(off);
  yaw_ = std::atan2(off.x, off.z);
  pitch_ = std::asin(glm::clamp(off.y / std::max(distance_, 1e-4f),
                                -1.0f, 1.0f));
  baseYaw_ = yaw_;
  basePitch_ = pitch_;
  baseDistance_ = distance_;
  baseTarget_ = target_;
  applyCamera();
}

void Viewer::applyCamera() {
  setup_.camera = rt::Camera::orbit(target_, distance_, glm::degrees(yaw_),
                                    glm::degrees(pitch_), 31.0f);
  setup_.camera.setViewport(renderWidth(), renderHeight());
}

void Viewer::resetCamera() {
  target_ = baseTarget_;
  yaw_ = baseYaw_;
  pitch_ = basePitch_;
  distance_ = baseDistance_;
  applyCamera();
  resetAccumulation();
}

// ---------------------------------------------------------------------------
//  参数应用
// ---------------------------------------------------------------------------
void Viewer::applySceneParameters() {
  // 材质按名字查找：避免每次滑条变化都重建 4 万图元。
  for (rt::Material &m : setup_.scene.materials) {
    if (m.name == "glass-sphere") {
      m.ior = ior_;
      m.sigmaA = rt::glassTintSigmaA(static_cast<rt::GlassTint>(glassTintIndex_));
    } else if (m.name == "outer-ring-brass") {
      m.roughness = ringRoughness_;
    } else if (m.name == "inner-ring-brass") {
      m.roughness = innerRingRoughness_;
    } else if (m.name == "base-brass") {
      m.roughness = baseRoughness_;
    } else if (m.name == "mirror-frame-brass") {
      m.roughness = mirrorFrameRoughness_;
    }
  }

  settings_.enableMirror = useMirror_;
  settings_.enableGlass = true;
  settings_.enableAreaLight = useArea_;
  settings_.areaLightSamples = std::max(1, areaSamples_);
  settings_.enablePointLights = true;
  settings_.enableEnvironment = envLoaded_;
  settings_.envRotationDeg = envRotation_;
  settings_.maxDepth = 6;
  settings_.shadowMode = useGlassShadow_ ? rt::ShadowMode::Transmissive
                                         : rt::ShadowMode::Binary;
  const unsigned cores = std::thread::hardware_concurrency();
  settings_.threads = cores == 0 ? 4 : static_cast<int>(cores);
  settings_.seed = 2026;
  settings_.stratifyLight = true;
  settings_.progressiveJitter = true;

  // 灯光组合预设决定哪些补光组参与；主灯始终只启用面光或点光之一。
  const std::vector<std::string> names = rt::nightLightingPresetNames();
  if (lightPresetIndex_ < 0 ||
      lightPresetIndex_ >= static_cast<int>(names.size())) {
    lightPresetIndex_ = 0;
  }
  const rt::NightLightingPreset preset =
      rt::nightLightingPreset(names[static_cast<size_t>(lightPresetIndex_)]);
  setup_.scene.mainLightPresent = preset.mainEnabled;
  setup_.scene.areaLight.enabled = preset.mainEnabled && useArea_;
  if (setup_.scene.mainPointLightIndex >= 0) {
    setup_.scene.pointLights[static_cast<size_t>(
                                 setup_.scene.mainPointLightIndex)]
        .enabled = preset.mainEnabled && !useArea_;
  }
  if (setup_.scene.fillPointLightIndex >= 0) {
    setup_.scene.pointLights[static_cast<size_t>(
                                 setup_.scene.fillPointLightIndex)]
        .enabled = preset.fillEnabled;
  }
  if (setup_.scene.beaconFillPointLightIndex >= 0) {
    setup_.scene.pointLights[static_cast<size_t>(
                                 setup_.scene.beaconFillPointLightIndex)]
        .enabled = preset.beaconFillEnabled;
  }
  if (setup_.scene.backFillPointLightIndex >= 0) {
    setup_.scene.pointLights[static_cast<size_t>(
                                 setup_.scene.backFillPointLightIndex)]
        .enabled = preset.backFillEnabled;
  }

  settings_.schedule = renderScheduleFromIndex(schedule_);
  if (bvhNeedsRebuild_) {
    setup_.scene.buildBvh(6, bvhSplitModeFromIndex(bvhStrategy_));
    bvhNeedsRebuild_ = false;
  }
  setup_.scene.useBvh = useBvh_ && setup_.scene.bvh.valid();
  applyLightSize();
}

void Viewer::applyLightSize() {
  rt::RectLight &light = setup_.scene.areaLight;
  light.edgeU = areaBaseU_ * lightScale_;
  light.edgeV = areaBaseV_ * lightScale_;
  light.corner = areaCenter_ - 0.5f * (light.edgeU + light.edgeV);
  const float power = areaPower_ * lightPowerScale_;
  light.setTotalPower(power, areaColor_);
  setup_.scene.areaLightPower = power;
  if (setup_.scene.mainPointLightIndex >= 0) {
    setup_.scene.pointLights[static_cast<size_t>(
                                 setup_.scene.mainPointLightIndex)]
        .intensity = areaColor_ * power;
  }
}

void Viewer::buildBvh(bool enable) {
  if (enable) {
    setup_.scene.buildBvh(6, bvhSplitModeFromIndex(bvhStrategy_));
    useBvh_ = true;
  } else {
    setup_.scene.useBvh = false;
    useBvh_ = false;
  }
}

// ---------------------------------------------------------------------------
//  渐进采样
// ---------------------------------------------------------------------------
void Viewer::resetAccumulation() {
  cancel_.store(true);
  ++accumulationGeneration_;
  const int w = previewMode_ ? std::min(96, renderWidth()) : renderWidth();
  const int h = previewMode_
                    ? std::max(1, renderHeight() * w / renderWidth())
                    : renderHeight();
  accum_.resize(w, h);
  progress_ = std::make_shared<rt::Progressive>();
  averageSpp_ = 0;
  samples_ = 0;
  settings_.width = w;
  settings_.height = h;
  setup_.camera.setViewport(w, h);
}

void Viewer::renderOnePass() {
  const int target = previewMode_ ? 4 : targetSpp_;
  if (samples_ >= target) {
    return;
  }

  settings_.width = accum_.width;
  settings_.height = accum_.height;
  settings_.spp = 1;
  settings_.sampleOffset = samples_;
  settings_.areaLightSamples = previewMode_ ? 1 : std::max(1, areaSamples_);

  cancel_.store(false);
  const auto t0 = std::chrono::high_resolution_clock::now();
  progress_->step(setup_.scene, setup_.camera, settings_, adaptive_ && !previewMode_,
                  accum_, protectedAccum_, cancel_, true, previewMode_);
  const auto t1 = std::chrono::high_resolution_clock::now();
  lastPassMs_ = std::chrono::duration<double, std::milli>(t1 - t0).count();
  lastTiming_ = progress_->lastTiming;

  averageSpp_ = float(progress_->samples) / accum_.pixels.size();
  ++samples_;
  updateTexture();
  logPassTiming("sync");
}

void Viewer::renderInteractiveFrame(double now) {
  // 连续拖动时先发布上一张完整预览，再提交最新机位，避免慢机器上一直丢帧。
  collectBackgroundPass();
  if (viewDirty_) {
    if (previewMode_ && ((backgroundPassPending_ && previewPending_) ||
                         now < nextPreviewTime_)) {
      return;
    }
    resetAccumulation();
    viewDirty_ = false;
  }
  if (backgroundPassPending_) return;
  // 仅在工作线程退出后更新共享场景。滑块连续变化只应用最新值。
  if (sceneDirty_) {
    applySceneParameters();
    sceneDirty_ = false;
  }
  const int target = previewMode_ ? 4 : targetSpp_;
  if (samples_ < target) {
    if (previewMode_ && samples_ == 0) nextPreviewTime_ = now + 0.033;
    launchBackgroundPass();
  }
}

void Viewer::launchBackgroundPass() {
  if (backgroundPassPending_ || accum_.width <= 0 || accum_.height <= 0) {
    return;
  }

  const rt::Scene *scene = &setup_.scene;
  const rt::Camera camera = setup_.camera;
  rt::RenderSettings settings = settings_;
  settings.width = accum_.width;
  settings.height = accum_.height;
  settings.spp = 1;
  settings.sampleOffset = samples_;
  settings.areaLightSamples =
      previewMode_ ? 2 : std::max(1, areaSamples_);
  settings.centerPixel = previewMode_ && samples_ == 0;
  settings.threads = std::max(1, settings.threads - 2);
  previewPending_ = previewMode_;
  cancel_.store(false);
  const uint64_t generation = accumulationGeneration_;
  backgroundPassPending_ = true;
  backgroundPass_ = std::async(
      std::launch::async,
      [scene, camera, settings, generation, this, state = progress_,
       adaptive = adaptive_, preview = previewMode_]() {
        BackgroundPass result;
        result.generation = generation;
        const auto start = std::chrono::high_resolution_clock::now();
        state->step(*scene, camera, settings, adaptive && !preview, result.film,
                    result.display, cancel_, true, preview);
        result.milliseconds = std::chrono::duration<double, std::milli>(
                                 std::chrono::high_resolution_clock::now() - start)
                                 .count();
        result.timing = state->lastTiming;
        return result;
      });
}

void Viewer::collectBackgroundPass(bool wait) {
  if (!backgroundPassPending_) {
    return;
  }
  if (!wait && backgroundPass_.wait_for(std::chrono::seconds(0)) !=
                   std::future_status::ready) {
    return;
  }

  BackgroundPass result = backgroundPass_.get();
  backgroundPassPending_ = false;
  if (cancel_.load() || previewPending_ != previewMode_ ||
      result.generation != accumulationGeneration_ ||
      result.film.width != accum_.width || result.film.height != accum_.height) {
    ++staleResultsDropped_;
    return;
  }

  accum_ = std::move(result.film);
  protectedAccum_ = std::move(result.display);
  averageSpp_ = float(progress_->samples) / accum_.pixels.size();
  ++samples_;
  if (previewPending_) ++previewUpdates_;
  lastPassMs_ = result.milliseconds;
  lastTiming_ = result.timing;
  updateTexture();
  logPassTiming("async");
}

void Viewer::logPassTiming(const char *phase) {
  if (!g_options.timing) {
    return;
  }
  std::printf("pass[%s] n=%d total=%.2f ms startup=%.2f trace=%.2f "
              "accumulate=%.2f denoise=%.2f upload=%.2f threads=%d size=%dx%d\n",
              phase, samples_, lastPassMs_, lastTiming_.startupMs,
              lastTiming_.traceMs, lastTiming_.accumulateMs,
              lastTiming_.denoiseMs, lastUploadMs_, lastTiming_.threads,
              accum_.width, accum_.height);
}

void Viewer::updateTexture() {
  if (samples_ <= 0) {
    return;
  }
  const auto uploadStart = std::chrono::steady_clock::now();
  const int w = accum_.width;
  const int h = accum_.height;
  rgba_.resize(static_cast<size_t>(w) * h * 4);

  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      glm::vec3 c = (denoise_ ? protectedAccum_ : accum_).at(x, y);
      c = rt::sanitizeColor(c) * exposure_;
      c = rt::toneMapACES(c);
      c = rt::linearToSRGB(c);
      const size_t idx = (static_cast<size_t>(y) * w + x) * 4;
      rgba_[idx + 0] = rt::toByte(c.r);
      rgba_[idx + 1] = rt::toByte(c.g);
      rgba_[idx + 2] = rt::toByte(c.b);
      rgba_[idx + 3] = 255;
    }
  }

  if (denoise_ && previewMode_) rt::filterDisplay(rgba_, w, h, samples_, filterScratch_);
  glBindTexture(GL_TEXTURE_2D, texture_);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA,
               GL_UNSIGNED_BYTE, rgba_.data());
  lastUploadMs_ = std::chrono::duration<double, std::milli>(
                      std::chrono::steady_clock::now() - uploadStart)
                      .count();
}

void Viewer::saveScreenshot(const std::string &path) {
  if (samples_ <= 0) {
    return;
  }
  std::vector<unsigned char> rgb(rgba_.size() / 4 * 3);
  for (size_t i = 0; i < rgba_.size() / 4; ++i)
    std::copy_n(rgba_.data() + 4*i, 3, rgb.data() + 3*i);
  writeScreenshotPair(path, accum_.width, accum_.height, rgb);
}

// ---------------------------------------------------------------------------
//  相机拖拽 / 滚轮
// ---------------------------------------------------------------------------
void Viewer::updateCameraDrag() {
  ImGuiIO &io = ImGui::GetIO();
  if (!ImGui::IsItemHovered()) {
    return;
  }
  // 滚轮缩放。
  if (std::fabs(io.MouseWheel) > 0.01f) {
    distance_ = glm::clamp(distance_ * std::pow(1.12f, -io.MouseWheel), 3.0f,
                           14.0f);
    applyCamera();
    viewDirty_ = true;
  }
}

// ---------------------------------------------------------------------------
//  UI
// ---------------------------------------------------------------------------
void Viewer::drawUI() {
  ImGuiIO &io = ImGui::GetIO();
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(ImVec2(static_cast<float>(windowWidth_),
                                   static_cast<float>(windowHeight_)));
  ImGui::Begin("Night Chart Room", nullptr,
               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                   ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                   ImGuiWindowFlags_NoBringToFrontOnFocus);

  const float panelWidth = 360.0f;
  const float available = ImGui::GetContentRegionAvail().x;
  const float imageWidth = std::max(320.0f, available - panelWidth - 12.0f);
  const float imageHeight = ImGui::GetContentRegionAvail().y;

  // ---------------- 左：图像 ----------------
  ImGui::BeginChild("image", ImVec2(imageWidth, imageHeight), false,
                    ImGuiWindowFlags_NoScrollbar);
  {
    const float aspect = static_cast<float>(accum_.width) /
                         static_cast<float>(std::max(1, accum_.height));
    float drawW = ImGui::GetContentRegionAvail().x;
    float drawH = drawW / aspect;
    const float maxH = ImGui::GetContentRegionAvail().y - 8.0f;
    if (drawH > maxH) {
      drawH = maxH;
      drawW = drawH * aspect;
    }
    ImGui::SetCursorPosX((ImGui::GetContentRegionAvail().x - drawW) * 0.5f);
    ImGui::Image((ImTextureID)(intptr_t)texture_, ImVec2(drawW, drawH));
    updateCameraDrag();

    // 鼠标在图像上拖拽旋转。
    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(0)) {
      rotating_ = true;
      previewMode_ = true;
      nextPreviewTime_ = 0.0;
      viewDirty_ = true;
    }
    if (rotating_) {
      if (ImGui::IsMouseDown(0)) {
        const ImVec2 delta = io.MouseDelta;
        if (std::fabs(delta.x) > 0.0f || std::fabs(delta.y) > 0.0f) {
          yaw_ -= delta.x * 0.005f;
          pitch_ = glm::clamp(pitch_ + delta.y * 0.004f, -0.45f, 1.25f);
          applyCamera();
          viewDirty_ = true;
        }
      } else {
        rotating_ = false;
        previewMode_ = false;
        viewDirty_ = true;
      }
    }

    // 自适应采样下每个像素的样本数不同，进度按完成的轮次计算。
    const int target = previewMode_ ? 4 : targetSpp_;
    ImGui::SetCursorPosY(ImGui::GetContentRegionMax().y - 32.0f);
    ImGui::Text("passes %d/%d   %.2f avg spp   %dx%d   pass %.1f ms   prims %zu",
                samples_, target, averageSpp_, accum_.width,
                accum_.height, lastPassMs_, setup_.scene.primitives.size());
    ImGui::ProgressBar(static_cast<float>(samples_) / target, ImVec2(-1.0f, 5.0f), "");
  }
  ImGui::EndChild();

  ImGui::SameLine();

  // ---------------- 右：控制面板 ----------------
  ImGui::BeginChild("controls", ImVec2(panelWidth, imageHeight), true);
  {
    ImGui::TextUnformatted("Night Chart Room");
    ImGui::Separator();
    ImGui::TextWrapped(
        "Drag image to orbit; wheel to zoom. Changes reset accumulation.");

    ImGui::Spacing();
    ImGui::TextUnformatted("Optics");
    bool changed = false;
    changed |= ImGui::Checkbox("Mirror", &useMirror_);
    changed |= ImGui::SliderFloat("IOR", &ior_, 1.0f, 2.0f, "%.2f");
    {
      const char *tintNames[] = {"Glass: clear", "Glass: blue", "Glass: amber"};
      if (ImGui::Combo("Glass tint", &glassTintIndex_, tintNames, 3)) {
        changed = true;
      }
    }
    changed |= ImGui::Checkbox("Transmissive shadow", &useGlassShadow_);

    // 黄铜四部件分别调粗糙度（0.12 / 0.30 / 0.55 为已校准档位）。
    changed |= ImGui::SliderFloat("Outer ring", &ringRoughness_, 0.05f,
                                  0.80f, "%.2f");
    changed |= ImGui::SliderFloat("Inner ring", &innerRingRoughness_,
                                  0.05f, 0.80f, "%.2f");
    changed |= ImGui::SliderFloat("Base rough", &baseRoughness_, 0.05f, 0.80f,
                                  "%.2f");
    changed |= ImGui::SliderFloat("Frame rough", &mirrorFrameRoughness_,
                                  0.05f, 0.80f, "%.2f");

    ImGui::Spacing();
    ImGui::TextUnformatted("Lighting");
    {
      // 灯光组合与离线 --light-preset 共用同一组预设。
      const std::vector<std::string> presetNames =
          rt::nightLightingPresetNames();
      if (lightPresetIndex_ < 0 ||
          lightPresetIndex_ >= static_cast<int>(presetNames.size())) {
        lightPresetIndex_ = 0;
      }
      if (ImGui::BeginCombo("Light preset",
                            presetNames[static_cast<size_t>(lightPresetIndex_)]
                                .c_str())) {
        for (int i = 0; i < static_cast<int>(presetNames.size()); ++i) {
          const bool selected = (i == lightPresetIndex_);
          if (ImGui::Selectable(presetNames[static_cast<size_t>(i)].c_str(),
                                selected)) {
            lightPresetIndex_ = i;
            changed = true;
          }
          if (selected) {
            ImGui::SetItemDefaultFocus();
          }
        }
        ImGui::EndCombo();
      }
    }
    changed |= ImGui::Checkbox("Main as area light", &useArea_);
    changed |= ImGui::SliderFloat("Light size", &lightScale_, 0.4f, 2.5f,
                                  "%.2f x");
    changed |= ImGui::SliderFloat("Light power", &lightPowerScale_, 0.25f,
                                  2.0f, "%.2f x");
    changed |= ImGui::SliderInt("Light samples M", &areaSamples_, 1, 32);
    changed |= ImGui::SliderFloat("Env rotation", &envRotation_, -180.0f,
                                  180.0f, "%.0f deg");

    ImGui::Spacing();
    ImGui::TextUnformatted("Sampling");
    if (ImGui::Button("Fast")) {
      targetSpp_ = 4;
      areaSamples_ = 2;
      resolutionPercent_ = 40;
      changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Balanced")) {
      targetSpp_ = 12;
      areaSamples_ = 4;
      resolutionPercent_ = 100;
      changed = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Clean")) {
      targetSpp_ = 32;
      areaSamples_ = 8;
      resolutionPercent_ = 100;
      changed = true;
    }
    changed |= ImGui::SliderInt("Pixel spp", &targetSpp_, 1, 64);
    changed |= ImGui::SliderInt("Resolution %", &resolutionPercent_, 25, 100);
    changed |= ImGui::Checkbox("BVH", &useBvh_);
    {
      const char *splitNames[] = {"Median split", "SAH 16 buckets"};
      int splitIndex = bvhStrategy_;
      if (ImGui::Combo("BVH split", &splitIndex, splitNames, 2)) {
        bvhStrategy_ = splitIndex;
        bvhNeedsRebuild_ = true;
        changed = true;
      }
    }
    {
      const char *scheduleNames[] = {"Rows", "16x16 tiles", "32x16 tiles"};
      int scheduleIndex = schedule_;
      if (ImGui::Combo("Task schedule", &scheduleIndex, scheduleNames, 3)) {
        schedule_ = scheduleIndex;
        changed = true;
      }
    }
    if (ImGui::Checkbox("Denoise", &denoise_)) updateTexture();
    ImGui::SameLine();
    changed |= ImGui::Checkbox("Adaptive", &adaptive_);
    if (ImGui::SliderFloat("Exposure", &exposure_, 0.3f, 3.0f, "%.2f")) {
      updateTexture();
    }

    if (changed) {
      sceneDirty_ = true;
      applyCamera();
      resetAccumulation();
    }

    ImGui::Spacing();
    ImGui::Separator();
    if (ImGui::Button("Reset camera")) {
      resetCamera();
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset accumulation")) {
      resetAccumulation();
    }
    if (ImGui::Button("Save screenshot")) {
      saveScreenshot(timestampedScreenshotPath(std::time(nullptr)).string());
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Text("BVH nodes: %zu", setup_.scene.bvh.nodeCount());
    ImGui::Text("BVH build: %.2f ms", setup_.scene.bvhBuildMs);
    ImGui::Text("Environment: %s", envLoaded_ ? "HDR" : "off");
    ImGui::Text("UI FPS: %.1f", io.Framerate);
    ImGui::Text("Render: %s", backgroundPassPending_ ? "working" : "ready");
    ImGui::Text("Backend: %s (%s)", useBvh_ ? "BVH" : "brute force",
                bvhStrategy_ == 1 ? "SAH" : "median");
    ImGui::Text("Shadow: %s", useGlassShadow_ ? "transmissive" : "binary");
    ImGui::Text("Schedule: %s",
                schedule_ == 1 ? "16x16" : (schedule_ == 2 ? "32x16" : "rows"));
    ImGui::Text("Pass %.1f ms  startup %.1f  trace %.1f",
                lastPassMs_, lastTiming_.startupMs, lastTiming_.traceMs);
    ImGui::Text("accum %.1f  denoise %.1f  upload %.1f",
                lastTiming_.accumulateMs, lastTiming_.denoiseMs,
                lastUploadMs_);
    ImGui::Text("stale dropped: %lld", staleResultsDropped_);
    {
      const std::vector<std::string> names = rt::nightLightingPresetNames();
      if (lightPresetIndex_ >= 0 &&
          lightPresetIndex_ < static_cast<int>(names.size())) {
        ImGui::Text("Light preset: %s",
                    names[static_cast<size_t>(lightPresetIndex_)].c_str());
      }
    }
  }
  ImGui::EndChild();

  ImGui::End();
}

// ---------------------------------------------------------------------------
//  主循环
// ---------------------------------------------------------------------------
int Viewer::run() {
  // Steps 19 smoke test: use a quick configuration so the pending pass can be
  // cancelled and the new pass reaches convergence promptly.
  if (g_options.resetSmoke) {
    targetSpp_ = 4;
    resolutionPercent_ = 50;
    areaSamples_ = 2;
    adaptive_ = false;
    resetAccumulation();
    std::printf("reset-smoke: screen=%dx%d target_spp=%d\n", accum_.width,
                accum_.height, targetSpp_);
  }
  int frame = 0;
  const double started = glfwGetTime();
  double released = 0.0;
  bool resetTriggered = false;
  while (!glfwWindowShouldClose(window_)) {
    glfwPollEvents();

    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();

    const bool finishedAtFrameStart = samples_ >= targetSpp_ && !previewMode_;
    drawUI();

    if (g_options.resetSmoke && !resetTriggered && backgroundPassPending_) {
      std::printf("reset-smoke: calling Reset camera while pass is pending\n");
      resetCamera();
      resetTriggered = true;
    }

    if (g_options.dragSmoke && !released) {
      const double elapsed = glfwGetTime() - started;
      previewMode_ = elapsed < 2.0;
      yaw_ = previewMode_ ? baseYaw_ + 0.35f * std::sin(rt::kPi * elapsed) : baseYaw_;
      applyCamera();
      viewDirty_ = true;
      if (!previewMode_) {
        released = glfwGetTime();
        std::printf("drag: %d previews in %.3f s\n", previewUpdates_, elapsed);
      }
    }
    // 同步 smoke 固定轮数，异步 smoke 走正常调度。
    if (g_options.smoke && !g_options.asyncSmoke) {
      if (viewDirty_) {
        resetAccumulation();
        viewDirty_ = false;
      }
      if ((!previewMode_ && samples_ < targetSpp_) ||
          (previewMode_ && samples_ < 4)) {
        renderOnePass();
      }
    } else {
      renderInteractiveFrame(glfwGetTime());
      if (released > 0.0 && samples_ == 1) {
        std::printf("restored %dx%d in %.3f s\n", accum_.width, accum_.height,
                    glfwGetTime() - released);
        released = -1.0;
      }
    }

    ImGui::Render();

    int fbW = 0;
    int fbH = 0;
    glfwGetFramebufferSize(window_, &fbW, &fbH);
    glViewport(0, 0, fbW, fbH);
    glClearColor(0.02f, 0.025f, 0.035f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

    ++frame;
    if (g_options.smoke) {
      if ((!g_options.dragSmoke || released != 0.0) && frame >= g_options.frames &&
          (!g_options.asyncSmoke ||
           (finishedAtFrameStart && samples_ >= targetSpp_ && !backgroundPassPending_))) {
        // 从默认帧缓冲读取 RGBA，翻成自上而下的 RGB，供两个编码器共用。
        std::vector<unsigned char> pixels(
            static_cast<size_t>(fbW) * fbH * 3);
        std::vector<unsigned char> raw(static_cast<size_t>(fbW) * fbH * 4);
        glReadPixels(0, 0, fbW, fbH, GL_RGBA, GL_UNSIGNED_BYTE, raw.data());
        for (int y = 0; y < fbH; ++y) {
          for (int x = 0; x < fbW; ++x) {
            const size_t src =
                (static_cast<size_t>(fbH - 1 - y) * fbW + x) * 4;
            const size_t dst = (static_cast<size_t>(y) * fbW + x) * 3;
            pixels[dst + 0] = raw[src + 0];
            pixels[dst + 1] = raw[src + 1];
            pixels[dst + 2] = raw[src + 2];
          }
        }
        if (g_options.timing || g_options.resetSmoke || g_options.dragSmoke) {
          std::printf("viewer_summary: samples=%d target=%d size=%dx%d "
                      "stale_results_dropped=%lld\n",
                      samples_, targetSpp_, accum_.width, accum_.height,
                      staleResultsDropped_);
        }
        const std::string path = g_options.screenshot.empty()
                                     ? "../renders/viewer_smoke.ppm"
                                     : g_options.screenshot;
        return writeScreenshotPair(path, fbW, fbH, pixels) ? 0 : 1;
      }
    }
    if (g_options.smoke) {
      glfwWaitEventsTimeout(0.004);
    } else {
      glfwSwapBuffers(window_);
    }
  }
  return 0;
}

void Viewer::shutdown() {
  cancel_.store(true);
  collectBackgroundPass(true);
  if (texture_) {
    glDeleteTextures(1, &texture_);
    texture_ = 0;
  }
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImGui::DestroyContext();
  if (window_) {
    glfwDestroyWindow(window_);
    window_ = nullptr;
  }
  glfwTerminate();
}

}  // namespace

int main(int argc, char **argv) {
  g_options = parseOptions(argc, argv);

  Viewer viewer;
  if (!viewer.initialize()) {
    return 1;
  }
  const int result = viewer.run();
  viewer.shutdown();
  return result;
}
