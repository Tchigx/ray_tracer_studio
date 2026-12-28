#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include "color.h"

// A grid of colours that can be saved as a .bmp file. (0, 0) is the top left pixel.
class Image {
public:
    Image(int width, int height)
        : width_(width), height_(height), pixels_(static_cast<std::size_t>(width) * height) {}

    void set(int x, int y, const Color& color) { pixels_[index(x, y)] = color; }

    const Color& at(int x, int y) const { return pixels_[index(x, y)]; }
    int width() const { return width_; }
    int height() const { return height_; }

    // Returns false if the file could not be written.
    bool save(const std::string& path) const {
        const int rowBytes = (width_ * 3 + 3) / 4 * 4;  // BMP rows are padded to a multiple of 4
        const auto dataBytes = static_cast<std::uint32_t>(rowBytes * height_);

        std::array<std::uint8_t, 54> header{};
        const auto put32 = [&header](std::size_t at, std::uint32_t value) {
            for (std::size_t i = 0; i < 4; i++) header[at + i] = static_cast<std::uint8_t>(value >> (8 * i));
        };
        header[0] = 'B';
        header[1] = 'M';
        put32(2, 54 + dataBytes);  // file size
        put32(10, 54);             // where the pixels start
        put32(14, 40);             // size of the second header
        put32(18, static_cast<std::uint32_t>(width_));
        put32(22, static_cast<std::uint32_t>(height_));
        header[26] = 1;   // always 1
        header[28] = 24;  // bits per pixel
        put32(34, dataBytes);

        std::ofstream file(path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(header.data()), static_cast<std::streamsize>(header.size()));

        std::vector<std::uint8_t> row(static_cast<std::size_t>(rowBytes));
        for (int y = height_ - 1; y >= 0; y--) {  // BMP stores the bottom row first
            for (int x = 0; x < width_; x++) {
                const Color& c = pixels_[index(x, y)];
                const std::size_t at = static_cast<std::size_t>(x) * 3;
                row[at] = toByte(c.b);
                row[at + 1] = toByte(c.g);
                row[at + 2] = toByte(c.r);
            }
            file.write(reinterpret_cast<const char*>(row.data()), rowBytes);
        }
        file.close();
        return !file.fail();
    }

private:
    std::size_t index(int x, int y) const { return static_cast<std::size_t>(y) * width_ + x; }

    static std::uint8_t toByte(float value) {
        return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
    }

    int width_, height_;
    std::vector<Color> pixels_;
};
