#pragma once
#include "rt/integrator.h"

namespace rt {

// One instance per camera/scene generation. Only the render worker mutates it.
struct Progressive {
  struct Pixel {
    glm::vec3 normal{0}, albedo{0};
    int material = -1;
    float depth = 0, mean = 0, m2 = 0;
    int count = 0;
    bool diffuse = false;
    float varianceOfMean() const {
      return count < 2 ? 0.f : std::max(0.f, m2 / (count * (count - 1)));
    }
  };
  Film sum, compressed;
  std::vector<Pixel> pixels;
  std::vector<Hit> hits;
  std::vector<unsigned char> active;
  int rounds = 0;
  uint64_t samples = 0;
  TraceStats trace;

  static float luminance(glm::vec3 c) {
    return glm::dot(c, glm::vec3(.2126f, .7152f, .0722f));
  }

  // A pixel crossing a material boundary must keep its subpixel coverage.
  bool step(const Scene &scene, const Camera &camera, RenderSettings settings,
            bool adaptive, Film &raw, Film &display, const std::atomic<bool> &cancel,
            bool filter = true, bool preview = false) {
    const int w = settings.width, h = settings.height;
    const size_t size = size_t(w) * h;
    if (!rounds) {
      sum.resize(w,h);
      compressed.resize(w,h);
      pixels.resize(size);
      active.assign(size, 1);
      if (!preview && (adaptive || filter)) hits.resize(size);
    }
    settings.sampleOffset = rounds;
    settings.spp = 1;
    raw.resize(w,h);
    RenderStats stats;
    renderImageRows(scene, camera, settings, raw, 0, h, stats, &cancel,
                    active.data(), hits.empty() ? nullptr : hits.data());
    if (cancel.load()) return false;
    trace.merge(stats.trace);
    samples += stats.cameraRays;
    display.resize(w,h);
    for (size_t i = 0; i < size; ++i) {
      Pixel &p = pixels[i];
      if (!hits.empty() && !rounds && hits[i].hit) {
        const Hit &hit = hits[i];
        const auto &mat = scene.materials[hit.material];
        p.material = hit.material;
        p.normal = hit.normal;
        p.depth = hit.t;
        p.albedo = scene.resolveAlbedo(mat, hit.uv);
        p.diffuse = mat.type == MaterialType::Lambert && mat.albedoTexture < 0;
      }
      if (active[i]) {
        if (!hits.empty() && hits[i].material != p.material) p.diffuse = false;
        const auto c = raw.pixels[i];
        sum.pixels[i] += c;
        const float peak = std::max({c.r,c.g,c.b});
        const float scale = peak <= 1 ? 1 : (2 - 1 / peak) / peak;
        compressed.pixels[i] += c * scale;
        const float y = luminance(c), delta = y - p.mean;
        p.mean += delta / ++p.count;
        p.m2 += delta * (y - p.mean);
        // R2 samples are correlated. This is a stopping heuristic, not a CI.
        if (adaptive && p.diffuse && p.count >= 6 && p.count % 2 == 0) {
          const float tolerance = .003f + .045f * p.mean;
          if (p.varianceOfMean() < tolerance * tolerance) active[i] = 0;
        }
      }
      raw.pixels[i] = sum.pixels[i] / float(p.count);
      display.pixels[i] = compressed.pixels[i] / float(p.count);
    }
    ++rounds;
    if (filter && !preview) atrous(display, settings.threads, cancel);
    return !cancel.load();
  }

  // Two separations of a 5x5 B-spline kernel, with immutable input per level.
  void atrous(Film &film, int threads, const std::atomic<bool> &cancel) const {
    const int w = film.width, h = film.height;
    Film out(w,h);
    constexpr float k[] = {1,4,6,4,1};
    for (int stride : {1,2}) {
      std::atomic<int> row{0};
      std::vector<std::thread> workers;
      auto work = [&]() {
        for (int y = row++; y < h && !cancel.load(); y = row++) {
          for (int x = 0; x < w; ++x) {
            const int i = y*w+x;
            const auto &p = pixels[i];
            const auto c = film.pixels[i];
            out.pixels[i] = c;
            if (!p.diffuse) continue;
            const float base = .006f + .025f * p.mean;
            const float variance = p.count == 1 ? .01f : p.varianceOfMean();
            glm::vec3 rgb(0);
            float total = 0;
            for (int dy = -2; dy <= 2; ++dy) {
              const int yy = y + stride*dy;
              if (yy < 0 || yy >= h) continue;
              for (int dx = -2; dx <= 2; ++dx) {
                const int xx = x + stride*dx;
                if (xx < 0 || xx >= w) continue;
                const int j = yy*w+xx;
                const auto &q = pixels[j];
                if (!q.diffuse || p.material != q.material) continue;
                const float n = glm::dot(p.normal,q.normal);
                if (n < .9f) continue;
                const auto da = p.albedo - q.albedo;
                const float dz = (p.depth-q.depth) / (.01f*p.depth*stride + 1e-6f);
                const float dl = luminance(c-film.pixels[j]);
                const float range = dl*dl / (base*base + 3*std::min(.003f,variance+q.varianceOfMean()));
                const float weight = k[dx+2]*k[dy+2] /
                    (1 + dz*dz + 32*(1-n) + 64*glm::dot(da,da) + range*range);
                rgb += weight * film.pixels[j];
                total += weight;
              }
            }
            if (total > 0) out.pixels[i] = rgb / total;
          }
        }
      };
      for (int t = 1; t < std::min(h,threads); ++t) workers.emplace_back(work);
      work();
      for (auto &worker : workers) worker.join();
      if (cancel.load()) return;
      film.pixels.swap(out.pixels);
    }
  }
};
} // namespace rt
