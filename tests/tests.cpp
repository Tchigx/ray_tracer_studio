// Small checks with no test library. Run with: ctest --preset debug

#include <cmath>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

#include "bvh.h"
#include "place_file.h"
#include "renderer.h"

namespace {

int failures = 0;

void check(bool ok, const std::string& what) {
    if (!ok) {
        failures++;
        std::cerr << "FAILED: " << what << "\n";
    }
}

bool close(float a, float b, float slack = 1e-3f) { return std::abs(a - b) <= slack; }
bool close(Vec3 a, Vec3 b, float slack = 1e-3f) { return close(a.x, b.x, slack) && close(a.y, b.y, slack) && close(a.z, b.z, slack); }

void checkHit(const Part& part, Ray ray, float distance, Vec3 normal, const std::string& what) {
    const auto hit = hitPart(part, ray);
    check(hit.has_value(), what + ": should hit");
    if (!hit) return;
    check(close(hit->distance, distance), what + ": distance is " + std::to_string(hit->distance));
    check(close(hit->normal, normal), what + ": surface direction");
}

void testShapes() {
    Part ball;
    ball.shape = Shape::Ball;
    ball.center = {0, 0, -3};
    ball.half = {1, 1, 1};
    checkHit(ball, {{0, 0, 0}, {0, 0, -1}}, 2, {0, 0, 1}, "ball");
    check(!hitPart(ball, {{0, 1.01f, 0}, {0, 0, -1}}), "ball: just over the top should miss");
    check(!hitPart(ball, {{0, 0, 0}, {0, 0, 1}}), "ball: behind the ray should miss");
    check(!hitPart(ball, {{0, 0, -3}, {0, 0, 1}}), "ball: starting inside should not count");

    Part block;
    block.half = {2, 1, 3};
    checkHit(block, {{10, 0, 0}, {-1, 0, 0}}, 8, {1, 0, 0}, "block side");
    checkHit(block, {{0, 10, 0}, {0, -1, 0}}, 9, {0, 1, 0}, "block top");
    check(!hitPart(block, {{10, 1.01f, 0}, {-1, 0, 0}}), "block: just over the top should miss");

    // Turned 45 degrees around y, a 2 x 2 block shows a corner, which sticks out by the square root of 2.
    Part turned;
    turned.half = {1, 1, 1};
    const float s = std::sqrt(0.5f);
    turned.right = {s, 0, -s};
    turned.back = {s, 0, s};
    const auto corner = hitPart(turned, {{0.001f, 0, 10}, {0, 0, -1}});
    check(corner && close(corner->distance, 10 - std::sqrt(2.0f), 0.01f), "turned block corner");

    // Roblox cylinders lie along x.
    Part cylinder;
    cylinder.shape = Shape::Cylinder;
    cylinder.half = {3, 1, 1};
    checkHit(cylinder, {{0, 5, 0}, {0, -1, 0}}, 4, {0, 1, 0}, "cylinder side");
    checkHit(cylinder, {{10, 0.5f, 0}, {-1, 0, 0}}, 7, {1, 0, 0}, "cylinder end");
    check(!hitPart(cylinder, {{10, 0.8f, 0.8f}, {-1, 0, 0}}), "cylinder: past the round edge should miss");

    // The slope rises from the front (-z) to the back (+z), so it is halfway up in the middle.
    Part wedge;
    wedge.shape = Shape::Wedge;
    wedge.half = {1, 1, 1};
    checkHit(wedge, {{0, 5, 0}, {0, -1, 0}}, 5, {0, s, -s}, "wedge slope");
    checkHit(wedge, {{0, 0.5f, 5}, {0, 0, -1}}, 4, {0, 0, 1}, "wedge back");
    check(!hitPart(wedge, {{-5, 0.5f, -0.5f}, {1, 0, 0}}), "wedge: above the slope should miss");
    check(hitPart(wedge, {{-5, -0.5f, 0.5f}, {1, 0, 0}}).has_value(), "wedge: below the slope should hit");
}

// The BVH is only a shortcut, so it must always agree with testing every part.
void testBvh() {
    std::mt19937 random(1);
    std::uniform_real_distribution<float> any(-1, 1);
    std::vector<Part> parts;
    for (int i = 0; i < 400; i++) {
        Part p;
        p.shape = static_cast<Shape>(i % 4);
        p.center = {any(random) * 40, any(random) * 40, any(random) * 40};
        p.half = {1.2f + any(random), 1.2f + any(random), 1.2f + any(random)};
        p.back = normalize({any(random), any(random), any(random)});
        p.right = normalize(cross({0, 1, 0}, p.back));
        p.up = cross(p.back, p.right);
        parts.push_back(p);
    }
    const Bvh bvh(parts);
    check(bvh.parts().size() == parts.size(), "BVH keeps every part");

    int hits = 0, wrong = 0, wrongShadow = 0;
    for (int i = 0; i < 20000; i++) {
        const Ray ray{{any(random) * 60, any(random) * 60, any(random) * 60}, normalize({any(random), any(random), any(random)})};
        float nearest = INFINITY;
        for (const Part& p : parts) {
            if (const auto hit = hitPart(p, ray)) nearest = std::min(nearest, hit->distance);
        }
        const auto found = bvh.closest(ray);
        if (found.has_value() != std::isfinite(nearest) || (found && found->hit.distance != nearest)) wrong++;
        if (bvh.blocked(ray) != std::isfinite(nearest)) wrongShadow++;
        hits += found.has_value();
    }
    check(hits > 1000, "BVH test has plenty of hits");
    check(wrong == 0, "BVH finds the same nearest part (" + std::to_string(wrong) + " wrong)");
    check(wrongShadow == 0, "BVH gives the same shadow answer (" + std::to_string(wrongShadow) + " wrong)");
    check(!Bvh({}).closest({{0, 0, 0}, {0, 0, -1}}), "an empty scene has nothing to hit");
}

void testPlaceFile(const std::string& demoPath) {
    const std::string cframe = "<CoordinateFrame name=\"CFrame\"><X>1</X><Y>2</Y><Z>3</Z><R00>0</R00><R01>0</R01><R02>1</R02>"
                               "<R10>0</R10><R11>1</R11><R12>0</R12><R20>-1</R20><R21>0</R21><R22>0</R22></CoordinateFrame>";
    const std::string part = "<Item class=\"Part\"><Properties>" + cframe +
                             "<Color3uint8 name=\"Color3uint8\">4294901760</Color3uint8><float name=\"Reflectance\">0.25</float>"
                             "<token name=\"shape\">2</token><Vector3 name=\"size\"><X>4</X><Y>6</Y><Z>8</Z></Vector3></Properties></Item>";
    const auto place = [](const std::string& inside) {
        return "<roblox version=\"4\"><!-- note --><Meta name=\"a\">b</Meta><Item class=\"Workspace\"><Properties/>" + inside + "</Item></roblox>";
    };

    const PlaceFile one = parsePlaceFile(place(part));
    check(one.scene.parts.size() == 1, "reads one part");
    const Part& p = one.scene.parts.at(0);
    check(p.shape == Shape::Cylinder, "shape");
    check(close(p.center, {1, 2, 3}), "position");
    check(close(p.half, {2, 3, 4}), "size");
    check(close(p.right, {0, 0, -1}) && close(p.back, {1, 0, 0}), "rotation");
    check(close(p.color.r, 1) && close(p.color.g, 0) && close(p.color.b, 0), "colour");
    check(close(p.reflectance, 0.25f), "reflectance");

    const std::string hidden = "<Item class=\"Part\"><Properties><float name=\"Transparency\">1</float></Properties></Item>";
    const PlaceFile mixed = parsePlaceFile(place(part + hidden + "<Item class=\"Model\">" + part + "</Item><Item class=\"MeshPart\"></Item>"));
    check(mixed.scene.parts.size() == 2, "finds parts inside models and leaves out invisible ones");
    check(mixed.skipped == 1, "counts parts it can't draw");

    const PlaceFile stored = parsePlaceFile("<roblox><Item class=\"Workspace\">" + part + "</Item><Item class=\"ReplicatedStorage\">" + part + "</Item></roblox>");
    check(stored.scene.parts.size() == 1, "ignores parts outside Workspace");

    for (const std::string& bad : {std::string(), std::string("hello"), std::string("<roblox!binary"), std::string("<roblox>"), place(""),
                                   std::string("<roblox></Item></roblox>"), std::string("<roblox a"), place(part).substr(0, 200)}) {
        bool threw = false;
        try {
            parsePlaceFile(bad);
        } catch (const std::runtime_error&) {
            threw = true;
        }
        check(threw, "a broken file gives an error: " + bad.substr(0, 30));
    }

    const PlaceFile demo = loadPlaceFile(demoPath);
    check(demo.scene.parts.size() > 40 && demo.skipped == 0, "demo place loads completely");
}

void testRenderer() {
    const Scene city = makeCity(200);
    const Bvh bvh(city.parts);
    RenderSettings settings;
    settings.width = 96;
    settings.height = 54;
    settings.grid = 1;
    const Image fast = render(bvh, city.camera, city.sun, settings);
    settings.useBvh = false;
    settings.threads = 1;
    const Image slow = render(bvh, city.camera, city.sun, settings);
    int different = 0;
    for (int y = 0; y < fast.height(); y++) {
        for (int x = 0; x < fast.width(); x++) {
            const Color a = fast.at(x, y), b = slow.at(x, y);
            if (a.r != b.r || a.g != b.g || a.b != b.b) different++;
        }
    }
    check(different == 0, "threads and the BVH do not change the picture (" + std::to_string(different) + " pixels differ)");
}

}  // namespace

int main(int argc, char** argv) {
    testShapes();
    testBvh();
    testPlaceFile(argc > 1 ? argv[1] : "scenes/demo.rbxlx");
    testRenderer();
    if (failures == 0) std::cout << "All tests passed\n";
    return failures == 0 ? 0 : 1;
}
