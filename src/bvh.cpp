#include "bvh.h"

#include <algorithm>
#include <limits>

namespace {

constexpr int maxPartsPerLeaf = 2;
constexpr float miss = std::numeric_limits<float>::infinity();

float axisOf(Vec3 v, int axis) { return axis == 0 ? v.x : axis == 1 ? v.y : v.z; }

Vec3 smallest(Vec3 a, Vec3 b) { return {std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}; }
Vec3 largest(Vec3 a, Vec3 b) { return {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)}; }

// How far a rotated part reaches from its centre along each world axis.
Vec3 reach(const Part& p) {
    const auto along = [&p](int axis) {
        return std::abs(axisOf(p.right, axis)) * p.half.x + std::abs(axisOf(p.up, axis)) * p.half.y +
               std::abs(axisOf(p.back, axis)) * p.half.z;
    };
    return {along(0), along(1), along(2)};
}

// How far along the ray the box starts (0 if the ray starts inside it), or `miss`.
float boxDistance(const BvhNode& box, const Ray& ray, Vec3 inverse, float limit) {
    float enter = 0, leave = limit;
    for (int axis = 0; axis < 3; axis++) {
        const float a = (axisOf(box.low, axis) - axisOf(ray.origin, axis)) * axisOf(inverse, axis);
        const float b = (axisOf(box.high, axis) - axisOf(ray.origin, axis)) * axisOf(inverse, axis);
        enter = std::max(enter, std::min(a, b));
        leave = std::min(leave, std::max(a, b));
    }
    return enter <= leave ? enter : miss;
}

}  // namespace

Bvh::Bvh(std::vector<Part> parts) : parts_(std::move(parts)) {
    if (parts_.empty()) return;
    nodes_.reserve(parts_.size() * 2);
    nodes_.emplace_back();
    split(0, 0, static_cast<int>(parts_.size()));
}

void Bvh::split(std::size_t node, int first, int count) {
    Vec3 low{miss, miss, miss}, high = low * -1, centerLow = low, centerHigh = high;
    for (int i = first; i < first + count; i++) {
        const Vec3 center = parts_[i].center, r = reach(parts_[i]);
        low = smallest(low, center - r);
        high = largest(high, center + r);
        centerLow = smallest(centerLow, center);
        centerHigh = largest(centerHigh, center);
    }
    nodes_[node].low = low;
    nodes_[node].high = high;

    if (count <= maxPartsPerLeaf) {
        nodes_[node].first = first;
        nodes_[node].count = count;
        return;
    }

    // Halve the parts along the axis where they are most spread out.
    const Vec3 spread = centerHigh - centerLow;
    const int axis = spread.x >= spread.y && spread.x >= spread.z ? 0 : spread.y >= spread.z ? 1 : 2;
    const int half = count / 2;
    std::nth_element(parts_.begin() + first, parts_.begin() + first + half, parts_.begin() + first + count,
                     [axis](const Part& a, const Part& b) { return axisOf(a.center, axis) < axisOf(b.center, axis); });

    const std::size_t children = nodes_.size();
    nodes_[node].first = static_cast<std::int32_t>(children);
    nodes_[node].count = 0;
    nodes_.emplace_back();
    nodes_.emplace_back();
    split(children, first, half);
    split(children + 1, first + half, count - half);
}

std::optional<PartHit> Bvh::closest(const Ray& ray) const {
    if (nodes_.empty()) return std::nullopt;
    const Vec3 inverse{1 / ray.direction.x, 1 / ray.direction.y, 1 / ray.direction.z};
    PartHit best;
    best.hit.distance = miss;

    struct Entry { int node; float distance; };
    Entry stack[64];  // the tree halves at every level, so 64 is far deeper than it can get
    int size = 0;
    stack[size++] = {0, boxDistance(nodes_[0], ray, inverse, miss)};
    while (size > 0) {
        const Entry entry = stack[--size];
        if (entry.distance >= best.hit.distance) continue;  // something nearer was found since
        const BvhNode& node = nodes_[entry.node];
        if (node.count > 0) {
            for (int i = node.first; i < node.first + node.count; i++) {
                const auto hit = hitPart(parts_[i], ray);
                if (hit && hit->distance < best.hit.distance) best = {*hit, &parts_[i]};
            }
            continue;
        }
        Entry near{node.first, boxDistance(nodes_[node.first], ray, inverse, best.hit.distance)};
        Entry far{node.first + 1, boxDistance(nodes_[node.first + 1], ray, inverse, best.hit.distance)};
        if (far.distance < near.distance) std::swap(near, far);
        if (far.distance != miss) stack[size++] = far;  // visited second
        if (near.distance != miss) stack[size++] = near;
    }
    if (!best.part) return std::nullopt;
    return best;
}

bool Bvh::blocked(const Ray& ray) const {
    if (nodes_.empty()) return false;
    const Vec3 inverse{1 / ray.direction.x, 1 / ray.direction.y, 1 / ray.direction.z};
    int stack[64];
    int size = 0;
    stack[size++] = 0;
    while (size > 0) {
        const BvhNode& node = nodes_[stack[--size]];
        if (boxDistance(node, ray, inverse, miss) == miss) continue;
        if (node.count == 0) {
            stack[size++] = node.first;
            stack[size++] = node.first + 1;
            continue;
        }
        for (int i = node.first; i < node.first + node.count; i++) {
            if (hitPart(parts_[i], ray)) return true;
        }
    }
    return false;
}
