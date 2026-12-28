#include "place_file.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace {

// ---------- just enough XML to read Studio's files ----------

struct XmlNode {
    std::string tag;
    std::string name;       // the name="..." attribute
    std::string className;  // the class="..." attribute
    std::string text;
    std::vector<XmlNode> children;

    const XmlNode* child(std::string_view wanted) const {
        for (const XmlNode& c : children) {
            if (c.tag == wanted) return &c;
        }
        return nullptr;
    }
};

[[noreturn]] void fail(const std::string& why) { throw std::runtime_error("Not a readable .rbxlx or .rbxmx file: " + why); }

XmlNode parseXml(std::string_view s) {
    XmlNode root;
    std::vector<XmlNode*> open{&root};  // the tags we are inside, outermost first
    std::size_t at = 0;
    const auto skipPast = [&](std::string_view end) {
        const std::size_t found = s.find(end, at);
        if (found == std::string_view::npos) fail("it ends too early");
        at = found + end.size();
    };

    while (true) {
        const std::size_t tag = s.find('<', at);
        if (tag == std::string_view::npos) break;
        open.back()->text += s.substr(at, tag - at);
        at = tag;

        if (s.substr(at, 9) == "<![CDATA[") {
            const std::size_t start = at + 9;
            skipPast("]]>");
            open.back()->text += s.substr(start, at - 3 - start);
        } else if (s.substr(at, 4) == "<!--") {
            skipPast("-->");
        } else if (s.substr(at, 2) == "<?" || s.substr(at, 2) == "<!") {
            skipPast(">");
        } else if (s.substr(at, 2) == "</") {
            const std::size_t start = at + 2;
            skipPast(">");
            std::string_view closing = s.substr(start, at - 1 - start);
            closing = closing.substr(0, closing.find_first_of(" \t\r\n"));
            if (open.size() < 2 || open.back()->tag != closing) fail("</" + std::string(closing) + "> is in the wrong place");
            open.pop_back();
        } else {
            at++;
            const auto word = [&](std::string_view stops) {
                const std::size_t end = s.find_first_of(stops, at);
                if (end == std::string_view::npos) fail("it ends too early");
                const std::string_view found = s.substr(at, end - at);
                at = end;
                return found;
            };
            XmlNode node;
            node.tag = word(" \t\r\n/>");
            while (true) {
                at = s.find_first_not_of(" \t\r\n/", at);
                if (at == std::string_view::npos) fail("it ends too early");
                if (s[at] == '>') break;
                const std::string_view key = word("= \t\r\n>");
                at = s.find_first_of("\"'>", at);
                if (at == std::string_view::npos || s[at] == '>') fail("a tag has a broken attribute");
                const char quote = s[at++];
                const std::string_view value = word(std::string_view(&quote, 1));
                at++;
                if (key == "name") node.name = value;
                if (key == "class") node.className = value;
            }
            const bool selfClosing = s[at - 1] == '/';
            at++;
            // Only the innermost open tag gains children, so the other pointers in `open` stay valid.
            open.back()->children.push_back(std::move(node));
            if (!selfClosing) open.push_back(&open.back()->children.back());
        }
    }
    if (open.size() != 1) fail("it ends inside <" + open.back()->tag + ">");
    return root;
}

// ---------- reading properties ----------

bool sameLetters(std::string_view a, std::string_view b) {
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [&](char x, char y) { return lower(x) == lower(y); });
}

// Studio writes some names in lower case ("size", "shape"), so capitals are ignored.
const XmlNode* property(const XmlNode& item, std::string_view name) {
    const XmlNode* properties = item.child("Properties");
    if (!properties) return nullptr;
    for (const XmlNode& p : properties->children) {
        if (sameLetters(p.name, name)) return &p;
    }
    return nullptr;
}

template <typename Number>
Number number(const XmlNode* node, Number fallback) {
    if (!node) return fallback;
    const std::size_t start = node->text.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return fallback;
    Number value{};
    const auto result = std::from_chars(node->text.data() + start, node->text.data() + node->text.size(), value);
    return result.ec == std::errc() ? value : fallback;
}

Vec3 readVector(const XmlNode* node, const char* x, const char* y, const char* z, Vec3 fallback) {
    if (!node) return fallback;
    return {number(node->child(x), fallback.x), number(node->child(y), fallback.y), number(node->child(z), fallback.z)};
}

// Fills in a part's or camera's place and rotation. The file stores the rotation in rows (R00 R01 R02 is
// the first row), and the columns are the directions of the object's right, top and back.
template <typename Placed>
void readCFrame(const XmlNode* node, Placed& placed, Vec3& position) {
    position = readVector(node, "X", "Y", "Z", position);
    placed.right = readVector(node, "R00", "R10", "R20", placed.right);
    placed.up = readVector(node, "R01", "R11", "R21", placed.up);
    placed.back = readVector(node, "R02", "R12", "R22", placed.back);
}

Color readColor(const XmlNode& item) {
    if (const XmlNode* packed = property(item, "Color3uint8")) {  // one number: 0xAARRGGBB
        const auto value = number<std::uint32_t>(packed, 0xFFA3A2A5);
        const auto channel = [value](int shift) { return static_cast<float>(value >> shift & 255) / 255; };
        return screenToLinear({channel(16), channel(8), channel(0)});
    }
    const Vec3 grey{0.639f, 0.635f, 0.647f};  // Roblox's default, medium stone grey
    const Vec3 c = readVector(property(item, "Color"), "R", "G", "B", grey);
    return screenToLinear({c.x, c.y, c.z});
}

// Roughly where Roblox's sun is: up in the +X direction, overhead at noon and down in the -X direction.
// It leans towards the front (+Z), so that shadows are never straight down.
void readSun(const XmlNode& lighting, Scene& scene) {
    const XmlNode* time = property(lighting, "TimeOfDay");  // "14:30:00"
    if (!time) return;
    float hours = number(time, 14.0f);
    if (const std::size_t colon = time->text.find(':'); colon != std::string::npos) {
        XmlNode minutes;
        minutes.text = time->text.substr(colon + 1);
        hours += number(&minutes, 0.0f) / 60;
    }
    const float angle = (hours - 6) / 12 * 3.14159265f;
    const Vec3 sun = normalize({std::cos(angle), std::sin(angle), 0.45f});
    if (sun.y > 0.1f) scene.sun = sun;  // at night, keep the default sun so the picture isn't black
}

struct Collector {
    PlaceFile place;
    bool hasCamera = false;

    void visit(const XmlNode& item) {
        const std::string& kind = item.className;
        if (kind == "Camera" && !hasCamera) {
            hasCamera = true;
            readCFrame(property(item, "CFrame"), place.scene.camera, place.scene.camera.position);
            place.scene.camera.fieldOfView = std::clamp(number(property(item, "FieldOfView"), 70.0f), 1.0f, 120.0f);
        }
        const bool simple = kind == "Part" || kind == "SpawnLocation" || kind == "Seat" || kind == "VehicleSeat";
        const bool wedge = kind == "WedgePart";
        const bool unsupported = kind == "MeshPart" || kind == "UnionOperation" || kind == "CornerWedgePart" || kind == "TrussPart";
        if ((simple || wedge || unsupported) && number(property(item, "Transparency"), 0.0f) < 0.95f) {
            const int shape = wedge ? static_cast<int>(Shape::Wedge) : number(property(item, "shape"), static_cast<int>(Shape::Block));
            if (unsupported || shape < 0 || shape > static_cast<int>(Shape::Wedge)) {
                place.skipped++;
            } else {
                addPart(item, static_cast<Shape>(shape));
            }
        }
        for (const XmlNode& child : item.children) {
            if (child.tag == "Item") visit(child);
        }
    }

    void addPart(const XmlNode& item, Shape shape) {
        Part part;
        part.shape = shape;
        readCFrame(property(item, "CFrame"), part, part.center);
        part.half = readVector(property(item, "size"), "X", "Y", "Z", {4, 1.2f, 2}) * 0.5f;
        part.color = readColor(item);
        part.reflectance = std::clamp(number(property(item, "Reflectance"), 0.0f), 0.0f, 1.0f);
        place.scene.parts.push_back(part);
    }
};

// Models have no camera of their own, so step back far enough to see everything.
Camera frameParts(const std::vector<Part>& parts) {
    const float big = std::numeric_limits<float>::max();
    Vec3 low{big, big, big}, high = low * -1;
    for (const Part& p : parts) {
        const float r = std::sqrt(dot(p.half, p.half));
        low = {std::min(low.x, p.center.x - r), std::min(low.y, p.center.y - r), std::min(low.z, p.center.z - r)};
        high = {std::max(high.x, p.center.x + r), std::max(high.y, p.center.y + r), std::max(high.z, p.center.z + r)};
    }
    const Vec3 middle = (low + high) * 0.5f, size = high - low;
    return lookAt(middle + normalize({0.5f, 0.35f, -1}) * (std::sqrt(dot(size, size)) * 1.1f), middle, 50);
}

}  // namespace

PlaceFile parsePlaceFile(const std::string& text) {
    if (text.rfind("<roblox!", 0) == 0) fail("it is in Roblox's binary format. In Studio, save it as .rbxlx or .rbxmx instead");
    const XmlNode root = parseXml(text);
    const XmlNode* file = root.child("roblox");
    if (!file) fail("there is no <roblox> tag");

    Collector collector;
    const auto isWorkspace = [](const XmlNode& n) { return n.className == "Workspace"; };
    const bool isPlace = std::any_of(file->children.begin(), file->children.end(), isWorkspace);
    for (const XmlNode& item : file->children) {
        // In a place, only Workspace is on show. Things kept in ReplicatedStorage and so on are not.
        if (item.tag == "Item" && (!isPlace || isWorkspace(item))) collector.visit(item);
        if (item.className == "Lighting") readSun(item, collector.place.scene);
    }
    if (collector.place.scene.parts.empty()) throw std::runtime_error("There are no parts to draw in this file.");
    if (!collector.hasCamera) collector.place.scene.camera = frameParts(collector.place.scene.parts);
    if (!isPlace) collector.place.scene.sun = normalize({1, 1.5f, -1});  // light models from the front
    return collector.place;
}

PlaceFile loadPlaceFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("Could not open " + path);
    return parsePlaceFile({std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()});
}
