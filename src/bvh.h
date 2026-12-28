#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "scene.h"

// A box around some of the parts. If `count` is 0 it holds two smaller boxes, at nodes[first] and
// nodes[first + 1]. Otherwise it holds the parts from parts[first] up to parts[first + count - 1].
// The layout (32 bytes) is the same one the graphics card shader reads.
struct BvhNode {
    Vec3 low;
    std::int32_t first = 0;
    Vec3 high;
    std::int32_t count = 0;
};
static_assert(sizeof(BvhNode) == 32);

struct PartHit {
    Hit hit;
    const Part* part = nullptr;
};

// Bounding volume hierarchy: a tree of boxes. If a ray misses a box, it skips everything inside,
// so it tests a handful of parts instead of all of them.
class Bvh {
public:
    explicit Bvh(std::vector<Part> parts);

    // The nearest part the ray hits.
    std::optional<PartHit> closest(const Ray& ray) const;

    // Whether the ray hits anything at all. Quicker, because it can stop at the first hit.
    bool blocked(const Ray& ray) const;

    const std::vector<BvhNode>& nodes() const { return nodes_; }
    const std::vector<Part>& parts() const { return parts_; }

private:
    void split(std::size_t node, int first, int count);

    std::vector<Part> parts_;  // reordered, so that each box's parts sit next to each other
    std::vector<BvhNode> nodes_;
};
