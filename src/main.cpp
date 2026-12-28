// Draws a picture of a Roblox place on the CPU.

#include <cstdio>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

#include "place_file.h"
#include "renderer.h"

namespace {

const char* const help = R"(Usage: raytracer [place.rbxlx] [options]

  --out FILE      where to save the picture (default picture.bmp)
  --size WxH      picture size (default 1280x720)
  --grid N        N x N rays per pixel, for smoother edges (default 3)
  --bounces N     how many reflections to follow (default 4)
  --threads N     CPU threads to use (default all)
  --city N        draw a made-up city of about N parts instead of a place
  --bench         time each speed-up instead of saving a picture
)";

struct Options {
    std::string place = "scenes/demo.rbxlx";
    std::string out = "picture.bmp";
    RenderSettings render;
    int city = 0;
    bool bench = false;
    bool help = false;
};

int wholeNumber(const std::string& option, const std::string& text, int low, int high) {
    std::size_t used = 0;
    int value = 0;
    try {
        value = std::stoi(text, &used);
    } catch (const std::exception&) {
        used = 0;
    }
    if (used == 0 || used != text.size() || value < low || value > high) {
        throw std::runtime_error(option + " needs a whole number from " + std::to_string(low) + " to " + std::to_string(high));
    }
    return value;
}

Options readOptions(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; i++) {
        const std::string name = argv[i];
        const auto value = [&]() -> std::string {
            if (i + 1 >= argc) throw std::runtime_error(name + " needs a value after it");
            return argv[++i];
        };
        if (name == "--help" || name == "-h") options.help = true;
        else if (name == "--bench") options.bench = true;
        else if (name == "--out") options.out = value();
        else if (name == "--grid") options.render.grid = wholeNumber(name, value(), 1, 16);
        else if (name == "--bounces") options.render.bounces = wholeNumber(name, value(), 0, 32);
        else if (name == "--threads") options.render.threads = wholeNumber(name, value(), 1, 256);
        else if (name == "--city") options.city = wholeNumber(name, value(), 1, 1000000);
        else if (name == "--size") {
            const std::string size = value();
            const std::size_t x = size.find('x');
            if (x == std::string::npos) throw std::runtime_error("--size needs a value like 1280x720");
            options.render.width = wholeNumber(name, size.substr(0, x), 1, 16384);
            options.render.height = wholeNumber(name, size.substr(x + 1), 1, 16384);
        } else if (name.rfind("--", 0) == 0) throw std::runtime_error("Unknown option " + name + ". Try --help");
        else options.place = name;
    }
    return options;
}

void benchmark(const Bvh& bvh, const Scene& scene, RenderSettings settings) {
    const int all = static_cast<int>(std::thread::hardware_concurrency());
    const struct { const char* label; bool bvh; int threads; } runs[] = {
        {"every part, 1 thread", false, 1}, {"BVH, 1 thread", true, 1}, {"BVH, all threads", true, all}};
    std::printf("%zu parts, %dx%d, %d ray(s) per pixel, %d CPU threads\n", bvh.parts().size(), settings.width,
                settings.height, settings.grid * settings.grid, all);
    double first = 0;
    for (const auto& run : runs) {
        settings.useBvh = run.bvh;
        settings.threads = run.threads;
        RenderStats stats;
        render(bvh, scene.camera, scene.sun, settings, &stats);
        if (first == 0) first = stats.seconds;
        std::printf("  %-22s %9.1f ms  %7.2f million rays/s  %7.1fx\n", run.label, stats.seconds * 1000,
                    static_cast<double>(stats.rays) / stats.seconds / 1e6, first / stats.seconds);
        std::fflush(stdout);
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const Options options = readOptions(argc, argv);
        if (options.help) {
            std::cout << help;
            return 0;
        }
        const PlaceFile place = options.city > 0 ? PlaceFile{makeCity(options.city), 0} : loadPlaceFile(options.place);
        if (place.skipped > 0) std::cout << "Skipped " << place.skipped << " parts of a kind this can't draw yet\n";
        const Bvh bvh(place.scene.parts);

        if (options.bench) {
            benchmark(bvh, place.scene, options.render);
            return 0;
        }
        RenderStats stats;
        const Image image = render(bvh, place.scene.camera, place.scene.sun, options.render, &stats);
        if (!image.save(options.out)) throw std::runtime_error("Could not write " + options.out);
        std::cout << "Drew " << bvh.parts().size() << " parts in " << static_cast<int>(stats.seconds * 1000)
                  << " ms and saved " << options.out << "\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
}
