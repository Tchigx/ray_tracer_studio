#pragma once

#include <cmath>

struct Vec3 {
    float x = 0, y = 0, z = 0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }

inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// The same direction, but with length 1.
inline Vec3 normalize(Vec3 a) {
    const float length = std::sqrt(dot(a, a));
    if (length == 0) {
        return {0, 0, 0};
    }
    return a * (1.0f / length);
}

// The direction a ray leaves in after bouncing off a surface that faces along `normal`.
inline Vec3 reflect(Vec3 direction, Vec3 normal) {
    return direction - normal * (2 * dot(direction, normal));
}

struct Ray {
    Vec3 origin;
    Vec3 direction;  // length 1, so distances along the ray are in studs
};
