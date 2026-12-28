#include "renderer.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

namespace {

// The shader in viewer_shader.h uses the same numbers, so both programs draw the same picture.
constexpr Color skyTop{0.16f, 0.40f, 0.90f};
constexpr Color skyHorizon{0.70f, 0.85f, 1.00f};
constexpr Color skyLight{0.34f, 0.42f, 0.55f};     // soft light from above
constexpr Color groundLight{0.20f, 0.18f, 0.15f};  // soft light from below
constexpr Color sunLight{1.00f, 0.92f, 0.78f};
constexpr float surfaceGap = 0.002f;  // starts new rays just off the surface, so they don't hit it again

class Tracer {
public:
    Tracer(const Bvh& bvh, Vec3 sun, const RenderSettings& settings)
        : bvh_(bvh), sun_(sun), bounces_(settings.bounces), useBvh_(settings.useBvh) {}

    // The colour seen along a ray. Each mirror-like surface adds its own share, then passes the rest on.
    Color trace(Ray ray) {
        Color total;
        float share = 1;
        for (int bounce = 0;; bounce++) {
            const auto found = closest(ray);
            if (!found) return total + sky(ray.direction) * share;

            const Part& part = *found->part;
            const Vec3 normal = found->hit.normal;
            const Vec3 point = ray.origin + ray.direction * found->hit.distance + normal * surfaceGap;
            const float mirror = bounce < bounces_ ? part.reflectance : 0;
            total = total + part.color * lightAt(point, normal) * (share * (1 - mirror));

            share *= mirror;
            if (share < 0.01f) return total;
            ray = {point, reflect(ray.direction, normal)};
        }
    }

    std::uint64_t rays() const { return rays_; }

private:
    static Color sky(Vec3 direction) {
        const float up = std::max(direction.y, 0.0f);
        return mix(skyHorizon, skyTop, up * (2 - up));
    }

    Color lightAt(Vec3 point, Vec3 normal) {
        Color light = mix(groundLight, skyLight, 0.5f + 0.5f * normal.y);
        const float facing = dot(normal, sun_);
        if (facing > 0 && !blocked({point, sun_})) light = light + sunLight * facing;
        return light;
    }

    std::optional<PartHit> closest(const Ray& ray) {
        rays_++;
        if (useBvh_) return bvh_.closest(ray);
        std::optional<PartHit> best;
        for (const Part& part : bvh_.parts()) {
            const auto hit = hitPart(part, ray);
            if (hit && (!best || hit->distance < best->hit.distance)) best = PartHit{*hit, &part};
        }
        return best;
    }

    bool blocked(const Ray& ray) {
        rays_++;
        if (useBvh_) return bvh_.blocked(ray);
        return std::any_of(bvh_.parts().begin(), bvh_.parts().end(),
                           [&ray](const Part& part) { return hitPart(part, ray).has_value(); });
    }

    const Bvh& bvh_;
    Vec3 sun_;
    int bounces_;
    bool useBvh_;
    std::uint64_t rays_ = 0;
};

}  // namespace

Image render(const Bvh& bvh, const Camera& camera, Vec3 sun, const RenderSettings& settings, RenderStats* stats) {
    const auto start = std::chrono::steady_clock::now();
    const int width = settings.width, height = settings.height, grid = settings.grid;
    const float tall = std::tan(camera.fieldOfView * 3.14159265f / 360);
    const float wide = tall * static_cast<float>(width) / static_cast<float>(height);

    Image image(width, height);
    std::atomic<int> nextRow = 0;
    std::atomic<std::uint64_t> rays = 0;

    // Each thread keeps taking the next undrawn row. Rows of plain sky are quick and rows of reflections
    // are slow, so this shares the work better than giving each thread a fixed block.
    const auto work = [&] {
        Tracer tracer(bvh, sun, settings);
        for (int y = nextRow++; y < height; y = nextRow++) {
            for (int x = 0; x < width; x++) {
                Color sum;
                for (int i = 0; i < grid * grid; i++) {
                    const float px = (x + (i % grid + 0.5f) / grid) / width * 2 - 1;
                    const float py = 1 - (y + (i / grid + 0.5f) / grid) / height * 2;
                    const Vec3 direction = camera.right * (px * wide) + camera.up * (py * tall) - camera.back;
                    sum = sum + linearToScreen(tracer.trace({camera.position, normalize(direction)}));
                }
                image.set(x, y, sum * (1.0f / (grid * grid)));
            }
        }
        rays += tracer.rays();
    };

    int count = settings.threads > 0 ? settings.threads : static_cast<int>(std::thread::hardware_concurrency());
    count = std::max(count, 1);
    std::vector<std::thread> threads;
    for (int i = 1; i < count; i++) threads.emplace_back(work);
    work();
    for (std::thread& thread : threads) thread.join();

    if (stats) *stats = {std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), rays};
    return image;
}
