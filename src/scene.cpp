#include "scene.h"

#include <algorithm>
#include <limits>
#include <random>

namespace {

// Every shape here is convex, so a ray is inside it for one unbroken stretch. Start with the whole ray,
// cut it down with each surface in turn, and whatever is left is the stretch inside the shape.
struct Stretch {
    float enter = -std::numeric_limits<float>::infinity();
    float leave = std::numeric_limits<float>::infinity();
    Vec3 normal;  // of the surface the ray enters through

    void cut(float from, float to, Vec3 fromNormal) {
        if (from > enter) {
            enter = from;
            normal = fromNormal;
        }
        leave = std::min(leave, to);
    }

    // Keep what is behind a flat surface: every point p where dot(n, p) <= offset.
    void cutPlane(const Ray& ray, Vec3 n, float offset) {
        const float infinity = std::numeric_limits<float>::infinity();
        const float speed = dot(n, ray.direction);
        const float gap = offset - dot(n, ray.origin);
        if (speed < 0) {
            cut(gap / speed, infinity, n);
        } else if (speed > 0) {
            cut(-infinity, gap / speed, n);
        } else if (gap < 0) {
            leave = -infinity;  // runs alongside the surface, on the outside
        }
    }

    // Keep what is inside a ball. With the x parts of the ray set to 0, it is an endless tube along x instead.
    void cutRound(const Ray& ray, float radius) {
        const float a = dot(ray.direction, ray.direction);
        const float b = dot(ray.origin, ray.direction);
        const float c = dot(ray.origin, ray.origin) - radius * radius;
        if (a == 0) {  // runs straight down the tube
            if (c > 0) leave = -std::numeric_limits<float>::infinity();
            return;
        }
        const float inside = b * b - a * c;
        if (inside < 0) {
            leave = -std::numeric_limits<float>::infinity();
            return;
        }
        const float root = std::sqrt(inside);
        const float from = (-b - root) / a;
        cut(from, (-b + root) / a, (ray.origin + ray.direction * from) * (1 / radius));
    }
};

}  // namespace

std::optional<Hit> hitPart(const Part& part, const Ray& ray) {
    // Turn the ray into the part's own space, where the part sits unrotated at the origin.
    const auto toLocal = [&part](Vec3 v) { return Vec3{dot(v, part.right), dot(v, part.up), dot(v, part.back)}; };
    const Ray local{toLocal(ray.origin - part.center), toLocal(ray.direction)};
    const Vec3 half = part.half;

    Stretch inside;
    if (part.shape == Shape::Ball) {
        inside.cutRound(local, std::min({half.x, half.y, half.z}));
    } else {
        inside.cutPlane(local, {1, 0, 0}, half.x);
        inside.cutPlane(local, {-1, 0, 0}, half.x);
        if (part.shape == Shape::Cylinder) {
            const Ray flat{{0, local.origin.y, local.origin.z}, {0, local.direction.y, local.direction.z}};
            inside.cutRound(flat, std::min(half.y, half.z));
        } else {
            inside.cutPlane(local, {0, -1, 0}, half.y);
            inside.cutPlane(local, {0, 0, 1}, half.z);
            if (part.shape == Shape::Wedge) {
                // The slope climbs from the bottom front edge to the top back edge.
                inside.cutPlane(local, normalize({0, half.z, -half.y}), 0);
            } else {
                inside.cutPlane(local, {0, 1, 0}, half.y);
                inside.cutPlane(local, {0, 0, -1}, half.z);
            }
        }
    }

    if (inside.enter <= 0 || inside.enter >= inside.leave) return std::nullopt;
    const Vec3 n = inside.normal;
    return Hit{inside.enter, part.right * n.x + part.up * n.y + part.back * n.z};
}

Camera lookAt(Vec3 position, Vec3 target, float fieldOfView) {
    Camera camera;
    camera.position = position;
    camera.back = normalize(position - target);
    camera.right = normalize(cross({0, 1, 0}, camera.back));
    camera.up = cross(camera.back, camera.right);
    camera.fieldOfView = fieldOfView;
    return camera;
}

Scene makeCity(int partCount) {
    std::mt19937 random(7);  // fixed seed, so every run draws the same city
    std::uniform_real_distribution<float> any(0, 1);
    const int side = std::max(1, static_cast<int>(std::sqrt(static_cast<float>(partCount) / 3)));
    const float spacing = 10, reach = side * spacing / 2;

    Scene scene;
    Part ground;
    ground.half = {reach + 20, 0.5f, reach + 20};
    ground.center = {0, -0.5f, 0};
    ground.color = screenToLinear({0.42f, 0.45f, 0.48f});
    scene.parts.push_back(ground);

    const Color paints[] = {{0.89f, 0.22f, 0.17f}, {0.12f, 0.37f, 0.88f}, {1.0f, 0.78f, 0.16f}, {0.95f, 0.94f, 0.9f}};
    for (int i = 0; i < side * side; i++) {
        const float x = (i % side + 0.5f) * spacing - reach, z = (i / side + 0.5f) * spacing - reach;
        const float height = 3 + 22 * any(random) * any(random);
        const float turn = any(random) * 0.5f;

        Part tower;
        tower.half = {2 + any(random), height / 2, 2 + any(random)};
        tower.center = {x, height / 2, z};
        tower.right = {std::cos(turn), 0, -std::sin(turn)};
        tower.back = {std::sin(turn), 0, std::cos(turn)};
        tower.color = screenToLinear(paints[random() % 4]);
        tower.reflectance = random() % 4 == 0 ? 0.35f : 0.0f;

        Part roof = tower;
        roof.shape = Shape::Wedge;
        roof.half.y = 1;
        roof.center.y = height + 1;
        roof.color = screenToLinear({0.25f, 0.26f, 0.3f});
        roof.reflectance = 0;

        Part ball;
        ball.shape = Shape::Ball;
        ball.half = {1, 1, 1};
        ball.center = {x + spacing / 2, 1, z};
        ball.color = screenToLinear(paints[random() % 4]);
        ball.reflectance = 0.2f;

        scene.parts.insert(scene.parts.end(), {tower, roof, ball});
    }
    scene.camera = lookAt({reach * 0.55f, 26 + reach * 0.25f, reach + 14}, {0, 0, reach * 0.2f}, 60);
    return scene;
}
