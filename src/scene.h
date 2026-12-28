#pragma once

#include <optional>
#include <vector>

#include "color.h"
#include "vec3.h"

// The numbers match Roblox's Enum.PartType, because place files store the number.
enum class Shape { Ball = 0, Block = 1, Cylinder = 2, Wedge = 3 };

struct Part {
    Shape shape = Shape::Block;
    Vec3 center;
    Vec3 half{0.5f, 0.5f, 0.5f};                      // half of the part's Size
    Vec3 right{1, 0, 0}, up{0, 1, 0}, back{0, 0, 1};  // the rotation part of its CFrame
    Color color{0.5f, 0.5f, 0.5f};                    // linear light
    float reflectance = 0;                            // 0 is matt, 1 is a perfect mirror
};

struct Camera {
    Vec3 position{0, 10, 30};
    Vec3 right{1, 0, 0}, up{0, 1, 0}, back{0, 0, 1};
    float fieldOfView = 70;  // top to bottom, in degrees
};

struct Scene {
    std::vector<Part> parts;
    Camera camera;
    Vec3 sun = normalize({-1, 1.5f, 1});  // points towards the sun
};

struct Hit {
    float distance = 0;
    Vec3 normal;  // points straight out of the surface
};

// Where the ray first enters the part, or nothing if it misses.
// A part that the ray starts inside does not count as a hit.
std::optional<Hit> hitPart(const Part& part, const Ray& ray);

// A camera at `position` that looks at `target`.
Camera lookAt(Vec3 position, Vec3 target, float fieldOfView);

// A made-up city with about `partCount` parts, for speed tests.
Scene makeCity(int partCount);
