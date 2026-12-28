#pragma once

// The same ray tracer as renderer.cpp, scene.cpp and bvh.cpp, written in GLSL so that the graphics card
// runs it for every pixel at once. Shaders have no recursion or pointers, so the BVH walk uses a small array.
inline const char* const vertexShader = R"(#version 430 core
void main() {
    // One triangle big enough to cover the whole window.
    vec2 corner = vec2(gl_VertexID == 1 ? 3 : -1, gl_VertexID == 2 ? 3 : -1);
    gl_Position = vec4(corner, 0, 1);
}
)";

inline const char* const fragmentShader = R"(#version 430 core
struct Part {
    vec4 center;  // w: shape (0 ball, 1 block, 2 cylinder, 3 wedge)
    vec4 size;    // half of the size, w: reflectance
    vec4 right;
    vec4 up;
    vec4 back;
    vec4 color;
};
struct Node { vec3 low; int first; vec3 high; int count; };

layout(std430, binding = 0) readonly buffer Parts { Part parts[]; };
layout(std430, binding = 1) readonly buffer Nodes { Node nodes[]; };

uniform vec2 resolution;
uniform vec3 eye, cameraRight, cameraUp, cameraBack;  // right and up are already scaled by the field of view
uniform vec3 sun;
uniform int grid;
uniform int bounces;

out vec4 result;

const float FAR = 1e30;

// The stretch of the ray that is inside every surface tested so far.
float enter, leave;
vec3 enterNormal;

void cut(float from, float to, vec3 normal) {
    if (from > enter) { enter = from; enterNormal = normal; }
    leave = min(leave, to);
}

void cutPlane(vec3 o, vec3 d, vec3 n, float offset) {
    float speed = dot(n, d), gap = offset - dot(n, o);
    if (speed < 0) cut(gap / speed, FAR, n);
    else if (speed > 0) cut(-FAR, gap / speed, n);
    else if (gap < 0) leave = -FAR;
}

void cutRound(vec3 o, vec3 d, float radius) {
    float a = dot(d, d), b = dot(o, d), c = dot(o, o) - radius * radius;
    if (a == 0) { if (c > 0) leave = -FAR; return; }
    float inside = b * b - a * c;
    if (inside < 0) { leave = -FAR; return; }
    float root = sqrt(inside), from = (-b - root) / a;
    cut(from, (-b + root) / a, (o + d * from) / radius);
}

// Distance to the part, or FAR. Leaves the surface direction in `normal`.
float hitPart(int i, vec3 origin, vec3 direction, out vec3 normal) {
    mat3 toWorld = mat3(parts[i].right.xyz, parts[i].up.xyz, parts[i].back.xyz);
    vec3 o = (origin - parts[i].center.xyz) * toWorld, d = direction * toWorld, h = parts[i].size.xyz;
    int shape = int(parts[i].center.w);
    enter = -FAR; leave = FAR; enterNormal = vec3(0);
    if (shape == 0) {
        cutRound(o, d, min(h.x, min(h.y, h.z)));
    } else {
        cutPlane(o, d, vec3(1, 0, 0), h.x);
        cutPlane(o, d, vec3(-1, 0, 0), h.x);
        if (shape == 2) {
            cutRound(vec3(0, o.yz), vec3(0, d.yz), min(h.y, h.z));
        } else {
            cutPlane(o, d, vec3(0, -1, 0), h.y);
            cutPlane(o, d, vec3(0, 0, 1), h.z);
            if (shape == 3) {
                cutPlane(o, d, normalize(vec3(0, h.z, -h.y)), 0);
            } else {
                cutPlane(o, d, vec3(0, 1, 0), h.y);
                cutPlane(o, d, vec3(0, 0, -1), h.z);
            }
        }
    }
    normal = toWorld * enterNormal;
    return enter > 0 && enter < leave ? enter : FAR;
}

float boxDistance(int i, vec3 origin, vec3 inverse, float limit) {
    vec3 a = (nodes[i].low - origin) * inverse, b = (nodes[i].high - origin) * inverse;
    vec3 near = min(a, b), far = max(a, b);
    float from = max(max(near.x, near.y), max(near.z, 0)), to = min(min(far.x, far.y), min(far.z, limit));
    return from <= to ? from : FAR;
}

// Dividing by exactly 0 is not dependable in GLSL.
vec3 invert(vec3 d) { return 1 / mix(d, vec3(1e-12), equal(d, vec3(0))); }

float closest(vec3 origin, vec3 direction, out vec3 normal, out int part) {
    vec3 inverse = invert(direction), n;
    float best = FAR;
    part = -1;
    int stack[32]; float distances[32]; int size = 0;
    stack[0] = 0; distances[0] = boxDistance(0, origin, inverse, FAR); size = 1;
    while (size > 0) {
        size--;
        if (distances[size] >= best) continue;
        int first = nodes[stack[size]].first, count = nodes[stack[size]].count;
        if (count > 0) {
            for (int i = first; i < first + count; i++) {
                float t = hitPart(i, origin, direction, n);
                if (t < best) { best = t; normal = n; part = i; }
            }
            continue;
        }
        int near = first, far = first + 1;
        float nearAt = boxDistance(near, origin, inverse, best), farAt = boxDistance(far, origin, inverse, best);
        if (farAt < nearAt) { near = first + 1; far = first; float t = nearAt; nearAt = farAt; farAt = t; }
        if (farAt < FAR) { stack[size] = far; distances[size++] = farAt; }
        if (nearAt < FAR) { stack[size] = near; distances[size++] = nearAt; }
    }
    return best;
}

bool blocked(vec3 origin, vec3 direction) {
    vec3 inverse = invert(direction), n;
    int stack[32]; int size = 1;
    stack[0] = 0;
    while (size > 0) {
        int node = stack[--size];
        if (boxDistance(node, origin, inverse, FAR) == FAR) continue;
        int first = nodes[node].first, count = nodes[node].count;
        if (count == 0) { stack[size++] = first; stack[size++] = first + 1; continue; }
        for (int i = first; i < first + count; i++) if (hitPart(i, origin, direction, n) < FAR) return true;
    }
    return false;
}

vec3 sky(vec3 direction) {
    float up = max(direction.y, 0);
    return mix(vec3(0.70, 0.85, 1.00), vec3(0.16, 0.40, 0.90), up * (2 - up));
}

vec3 lightAt(vec3 point, vec3 normal) {
    vec3 light = mix(vec3(0.20, 0.18, 0.15), vec3(0.34, 0.42, 0.55), 0.5 + 0.5 * normal.y);
    float facing = dot(normal, sun);
    if (facing > 0 && !blocked(point, sun)) light += vec3(1.00, 0.92, 0.78) * facing;
    return light;
}

vec3 trace(vec3 origin, vec3 direction) {
    vec3 total = vec3(0);
    float share = 1;
    for (int bounce = 0;; bounce++) {
        vec3 normal; int part;
        float t = closest(origin, direction, normal, part);
        if (part < 0) return total + sky(direction) * share;
        vec3 point = origin + direction * t + normal * 0.002;
        float mirror = bounce < bounces ? parts[part].size.w : 0;
        total += parts[part].color.rgb * lightAt(point, normal) * share * (1 - mirror);
        share *= mirror;
        if (share < 0.01) return total;
        origin = point;
        direction = reflect(direction, normal);
    }
}

void main() {
    vec3 sum = vec3(0);
    for (int i = 0; i < grid * grid; i++) {
        vec2 spot = gl_FragCoord.xy - 0.5 + (vec2(i % grid, i / grid) + 0.5) / grid;
        vec2 p = spot / resolution * 2 - 1;
        vec3 light = trace(eye, normalize(cameraRight * p.x + cameraUp * p.y - cameraBack));
        sum += pow(clamp(light, 0, 1), vec3(1 / 2.2));
    }
    result = vec4(sum / (grid * grid), 1);
}
)";
