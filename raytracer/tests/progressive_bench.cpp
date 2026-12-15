#include "rt/night_scene.h"
#include "rt/progressive.h"
#include <cstdio>

// Hold the viewer's highlight curve fixed across all four arms and the reference.
int main() {
  auto setup = rt::makeNightScene();
  auto &scene = setup.scene;
  scene.buildBvh();
  std::string error;
  if (!scene.environment.load("assets/studio_small_01_1k.hdr", error)) {
    std::fprintf(stderr, "%s\n", error.c_str());
    return 1;
  }
  scene.hasEnvironment = true;
  scene.environmentIntensity = .75f;
  rt::RenderSettings settings;
  settings.width = 320;
  settings.height = 180;
  settings.threads = std::max(1, int(std::thread::hardware_concurrency()) - 2);
  settings.enableEnvironment = settings.enableAreaLight = true;
  settings.stratifyLight = settings.progressiveJitter = true;
  setup.camera.setViewport(settings.width, settings.height);
  std::atomic<bool> cancel{false};
  rt::Film reference, uniform, adaptiveRaw;
  std::printf("threads=%d\n", settings.threads);
  // Rotate order after the first run. Keep the same samples for timing repeats.
  for (int run = -1; run < 16; ++run) {
    const int mode = run < 0 ? -1 : (run + run / 4) % 4;
    const bool adaptive = mode >= 2, filter = mode >= 0 && (mode & 1);
    const int passes = mode < 0 ? 64 : 12;
    settings.seed = mode < 0 ? 947 : 2026;
    rt::Progressive state;
    rt::Film raw, display;
    const auto start = std::chrono::steady_clock::now();
    for (int n = 0; n < passes; ++n)
      state.step(scene, setup.camera, settings, adaptive, raw, display, cancel, filter);
    const double ms = std::chrono::duration<double,std::milli>(
        std::chrono::steady_clock::now() - start).count();
    if (mode < 0) reference = display;
    const std::string name = std::string("build/") +
        (mode < 0 ? "reference" : adaptive ? "adaptive" : "uniform") + (filter ? "_atrous" : "");
    if (run < 4 && (!display.savePPM(name + ".ppm", 1.15f) ||
                    !display.savePFM(name + ".pfm"))) return 2;
    if (mode < 0) continue;
    auto &control = adaptive ? adaptiveRaw : uniform;
    if (!filter && run < 4) control = raw;
    double squared = 0;
    uint64_t counts = 0;
    for (size_t i = 0; i < state.pixels.size(); ++i) {
      const auto &p = state.pixels[i];
      counts += p.count;
      if (p.count < 6 || ((!adaptive || !p.diffuse) && p.count != passes) ||
          raw.pixels[i] != control.pixels[i] ||
          (p.count == passes && raw.pixels[i] != uniform.pixels[i])) return 3;
      const auto d = display.pixels[i] - reference.pixels[i];
      squared += glm::dot(d,d);
    }
    const auto &t = state.trace;
    if (counts != t.primaryRays || (adaptive && counts >= state.pixels.size()*passes) ||
        !std::isfinite(squared)) return 4;
    std::printf("%s %.1f ms avg_spp=%.3f rays=%llu RMSE=%.6f\n", name.c_str(), ms,
        double(counts)/state.pixels.size(), (unsigned long long)(counts + t.shadowRays +
        t.reflectionRays + t.refractionRays), std::sqrt(squared/(3*state.pixels.size())));
  }
}
