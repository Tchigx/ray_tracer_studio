#include <iostream>
#include <cmath>
#include "vec3.h"
#include "image.h"
#include <algorithm>
// Returns how far along the ray the ball is, or -1 for a miss.
float hitBall(Vec3 origin, Vec3 direction, Vec3 center, float radius) {
    Vec3 oc = origin - center;
    float a = dot(direction, direction);
    float b = 2.0f * dot(oc, direction);
    float c = dot(oc, oc) - radius * radius;
    float discriminant = b * b - 4 * a * c;
    if (discriminant < 0) {
        return -1.0f;
    }
    return (-b - std::sqrt(discriminant)) / (2.0f * a);
}
int main() {
    const int width = 640;
    const int height = 360;
    Image image(width, height);

    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {
            // For now every pixel is sky, going from blue at the top to white at the bottom.
            // Next: send a ray through this pixel and use the colour of whatever it hits.
            const float down = static_cast<float>(y) / (height - 1);
            const Color sky{0.35f + 0.65f * down, 0.6f + 0.4f * down, 1.0f};
            const Color red{1.0f, 0.0f, 0.0f};
            const Vec3 eye{0, 0, 0};
            const Vec3 center{0, 0, -3};   // in front of the camera; -Z is forward, like in Roblox
const float radius = 0.5;
            const float px = (x - width / 2) / (height / 2.0f);
            const float py = (height / 2 - y) / (height / 2.0f);
            const Vec3 direction{px, py, -2};
            const float t = hitBall(eye, direction, center, radius);
            const Vec3 sun = normalize(Vec3{-1, 1.5f, 1});           // points towards the sun
            const float floorT = (-1 - eye.y) / direction.y;         // where the ray reaches y = -1
            if (t>0){
               const Vec3 n = eye + direction * t - center;   // which way the surface faces
              float facing = dot(normalize(n), sun);
              facing = std::max(facing, 0.0f);
              const float light = 0.2f + 0.8f * facing;
              image.set(x, y, Color{red.r * light, red.g * light, red.b * light});
            } else if (floorT > 0) {
                const Vec3 point = eye + direction * floorT;   // the spot on the floor
                float light = 1.0f;
                if (hitBall(point, sun, center, radius) > 0) {      // is the ball between here and the sun?
                    light = 0.3f;
                }
                const Color green{0.35f, 0.75f, 0.3f};
                image.set(x, y, Color{green.r * light, green.g * light, green.b * light});
            } else {
                image.set(x,y,sky);
            }
        }
    }

    if (!image.save("picture.bmp")) {
        std::cerr << "Could not write picture.bmp\n";
        return 1;
    }
    std::cout << "Saved picture.bmp\n";
    return 0;
}
