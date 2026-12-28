#pragma once

#include <cstdint>

#include "bvh.h"
#include "image.h"

struct RenderSettings {
    int width = 1280;
    int height = 720;
    int grid = 3;     // grid x grid rays per pixel, to smooth the edges
    int bounces = 4;  // how many reflections to follow
    int threads = 0;  // 0 means one per CPU thread
    bool useBvh = true;
};

struct RenderStats {
    double seconds = 0;
    std::uint64_t rays = 0;
};

// Draws the parts in `bvh` as seen by `camera`.
Image render(const Bvh& bvh, const Camera& camera, Vec3 sun, const RenderSettings& settings,
             RenderStats* stats = nullptr);
