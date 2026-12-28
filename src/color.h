#pragma once

#include <algorithm>
#include <cmath>

// Each channel goes from 0 (none) to 1 (full).
// Lighting is worked out in linear light, where adding and multiplying brightness is correct.
// Screens and Roblox colours use a curved scale (gamma), so colours are converted on the way in and out.
struct Color {
    float r = 0, g = 0, b = 0;
};

inline Color operator+(Color a, Color b) { return {a.r + b.r, a.g + b.g, a.b + b.b}; }
inline Color operator*(Color a, Color b) { return {a.r * b.r, a.g * b.g, a.b * b.b}; }
inline Color operator*(Color a, float s) { return {a.r * s, a.g * s, a.b * s}; }

inline Color mix(Color a, Color b, float amount) { return a * (1 - amount) + b * amount; }

inline Color screenToLinear(Color c) {
    return {std::pow(c.r, 2.2f), std::pow(c.g, 2.2f), std::pow(c.b, 2.2f)};
}

inline Color linearToScreen(Color c) {
    const auto channel = [](float v) { return std::pow(std::clamp(v, 0.0f, 1.0f), 1 / 2.2f); };
    return {channel(c.r), channel(c.g), channel(c.b)};
}
