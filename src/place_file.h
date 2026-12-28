#pragma once

#include <string>

#include "scene.h"

struct PlaceFile {
    Scene scene;
    int skipped = 0;  // visible parts of a kind this program can't draw, such as meshes and unions
};

// Reads a place or model saved from Roblox Studio as XML (.rbxlx or .rbxmx).
// Throws std::runtime_error with a readable message if it can't.
PlaceFile loadPlaceFile(const std::string& path);

// The same, from text that is already in memory.
PlaceFile parsePlaceFile(const std::string& text);
