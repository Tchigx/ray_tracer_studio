// Fly around a Roblox place, ray traced in real time on the graphics card.
// Save the place again in Studio and the view updates by itself.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>

#include <GL/gl.h>
#include <GL/glext.h>
#include <GL/wglext.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "bvh.h"
#include "image.h"
#include "place_file.h"
#include "viewer_shader.h"

// Asks laptops with two graphics cards to use the fast one.
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

namespace {

// Windows only provides OpenGL 1.1 directly. Newer functions have to be looked up while the program runs.
#define GL_FUNCTIONS(X)                                                                                          \
    X(PFNGLCREATESHADERPROC, glCreateShader) X(PFNGLSHADERSOURCEPROC, glShaderSource)                            \
    X(PFNGLCOMPILESHADERPROC, glCompileShader) X(PFNGLGETSHADERIVPROC, glGetShaderiv)                            \
    X(PFNGLGETSHADERINFOLOGPROC, glGetShaderInfoLog) X(PFNGLCREATEPROGRAMPROC, glCreateProgram)                  \
    X(PFNGLATTACHSHADERPROC, glAttachShader) X(PFNGLLINKPROGRAMPROC, glLinkProgram)                              \
    X(PFNGLGETPROGRAMIVPROC, glGetProgramiv) X(PFNGLGETPROGRAMINFOLOGPROC, glGetProgramInfoLog)                  \
    X(PFNGLUSEPROGRAMPROC, glUseProgram) X(PFNGLGETUNIFORMLOCATIONPROC, glGetUniformLocation)                    \
    X(PFNGLUNIFORM1IPROC, glUniform1i) X(PFNGLUNIFORM2FPROC, glUniform2f) X(PFNGLUNIFORM3FPROC, glUniform3f)     \
    X(PFNGLGENBUFFERSPROC, glGenBuffers) X(PFNGLBINDBUFFERBASEPROC, glBindBufferBase)                            \
    X(PFNGLBUFFERDATAPROC, glBufferData) X(PFNGLGENVERTEXARRAYSPROC, glGenVertexArrays)                          \
    X(PFNGLBINDVERTEXARRAYPROC, glBindVertexArray) X(PFNGLGENFRAMEBUFFERSPROC, glGenFramebuffers)                \
    X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) X(PFNGLFRAMEBUFFERTEXTURE2DPROC, glFramebufferTexture2D)      \
    X(PFNGLCHECKFRAMEBUFFERSTATUSPROC, glCheckFramebufferStatus) X(PFNGLGENQUERIESPROC, glGenQueries)            \
    X(PFNGLBEGINQUERYPROC, glBeginQuery) X(PFNGLENDQUERYPROC, glEndQuery)                                        \
    X(PFNGLGETQUERYOBJECTUI64VPROC, glGetQueryObjectui64v)
#define DECLARE(type, name) type name = nullptr;
GL_FUNCTIONS(DECLARE)
#undef DECLARE

template <typename Function>
Function lookUp(const char* name) {
    // Going through void* avoids a warning about converting between function types.
    const auto found = reinterpret_cast<Function>(reinterpret_cast<void*>(wglGetProcAddress(name)));
    if (!found) throw std::runtime_error(std::string("This graphics driver is missing ") + name + ". OpenGL 4.3 is needed");
    return found;
}

struct Input {
    int width = 1280, height = 720;
    int mouseX = 0, mouseY = 0;
    float turnX = 0, turnY = 0;  // mouse movement since the last frame
    bool dragging = false;
    bool closed = false;
} input;

LRESULT CALLBACK onMessage(HWND window, UINT message, WPARAM w, LPARAM l) {
    const int x = GET_X_LPARAM(l), y = GET_Y_LPARAM(l);
    switch (message) {
        case WM_SIZE:
            input.width = std::max<int>(LOWORD(l), 1);
            input.height = std::max<int>(HIWORD(l), 1);
            return 0;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
            SetCapture(window);
            input.dragging = true;
            input.mouseX = x;
            input.mouseY = y;
            return 0;
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
            ReleaseCapture();
            input.dragging = false;
            return 0;
        case WM_MOUSEMOVE:
            if (input.dragging) {
                input.turnX += static_cast<float>(x - input.mouseX);
                input.turnY += static_cast<float>(y - input.mouseY);
                input.mouseX = x;
                input.mouseY = y;
            }
            return 0;
        case WM_KEYDOWN:
            if (w == VK_ESCAPE) input.closed = true;
            return 0;
        case WM_CLOSE:
            input.closed = true;
            return 0;
        default:
            return DefWindowProcW(window, message, w, l);
    }
}

struct Window {
    HWND handle = nullptr;
    HDC device = nullptr;

    Window(int width, int height, bool visible) {
        SetProcessDPIAware();
        WNDCLASSW type{};
        type.style = CS_OWNDC;
        type.lpfnWndProc = onMessage;
        type.hInstance = GetModuleHandleW(nullptr);
        type.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
        type.lpszClassName = L"StudioRayTracer";
        RegisterClassW(&type);

        RECT area{0, 0, width, height};
        AdjustWindowRect(&area, WS_OVERLAPPEDWINDOW, FALSE);
        handle = CreateWindowW(type.lpszClassName, L"Studio Ray Tracer", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                               area.right - area.left, area.bottom - area.top, nullptr, nullptr, type.hInstance, nullptr);
        if (!handle) throw std::runtime_error("Could not open a window");
        device = GetDC(handle);

        PIXELFORMATDESCRIPTOR format{};
        format.nSize = sizeof(format);
        format.nVersion = 1;
        format.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
        format.cColorBits = 24;
        SetPixelFormat(device, ChoosePixelFormat(device, &format), &format);

        // An old-style context is needed first, only to look up the function that makes a modern one.
        const HGLRC basic = wglCreateContext(device);
        if (!basic || !wglMakeCurrent(device, basic)) throw std::runtime_error("Could not start OpenGL");
        const auto create = lookUp<PFNWGLCREATECONTEXTATTRIBSARBPROC>("wglCreateContextAttribsARB");
        const int wanted[] = {WGL_CONTEXT_MAJOR_VERSION_ARB, 4, WGL_CONTEXT_MINOR_VERSION_ARB, 3,
                              WGL_CONTEXT_PROFILE_MASK_ARB, WGL_CONTEXT_CORE_PROFILE_BIT_ARB, 0};
        const HGLRC modern = create(device, nullptr, wanted);
        if (!modern || !wglMakeCurrent(device, modern)) throw std::runtime_error("This graphics card does not support OpenGL 4.3");
        wglDeleteContext(basic);
#define LOOK_UP(type, name) name = lookUp<type>(#name);
        GL_FUNCTIONS(LOOK_UP)
#undef LOOK_UP
        // Do not wait for the screen between frames. On laptops where one graphics card draws and another
        // runs the screen, that wait can take over 100 ms.
        lookUp<PFNWGLSWAPINTERVALEXTPROC>("wglSwapIntervalEXT")(0);
        if (visible) ShowWindow(handle, SW_SHOW);
    }
};

// Matches `struct Part` in the shader, where everything comes in groups of four floats.
struct GpuPart {
    float center[4], size[4], right[4], up[4], back[4], color[4];
};
static_assert(sizeof(GpuPart) == 96);

class GpuRenderer {
public:
    GpuRenderer() {
        program_ = glCreateProgram();
        addShader(GL_VERTEX_SHADER, vertexShader);
        addShader(GL_FRAGMENT_SHADER, fragmentShader);
        glLinkProgram(program_);
        GLint ok = 0;
        glGetProgramiv(program_, GL_LINK_STATUS, &ok);
        if (!ok) {
            char log[2048] = "";
            glGetProgramInfoLog(program_, sizeof(log), nullptr, log);
            throw std::runtime_error(std::string("Shader linking failed:\n") + log);
        }
        glUseProgram(program_);
        GLuint vertexArray = 0;
        glGenVertexArrays(1, &vertexArray);  // empty, but OpenGL insists on having one
        glBindVertexArray(vertexArray);
        glGenBuffers(2, buffers_);
    }

    void upload(const Bvh& bvh, Vec3 sun) {
        std::vector<GpuPart> parts;
        parts.reserve(bvh.parts().size());
        for (const Part& p : bvh.parts()) {
            parts.push_back({{p.center.x, p.center.y, p.center.z, static_cast<float>(p.shape)},
                             {p.half.x, p.half.y, p.half.z, p.reflectance},
                             {p.right.x, p.right.y, p.right.z, 0},
                             {p.up.x, p.up.y, p.up.z, 0},
                             {p.back.x, p.back.y, p.back.z, 0},
                             {p.color.r, p.color.g, p.color.b, 0}});
        }
        fill(0, parts.data(), parts.size() * sizeof(GpuPart));
        fill(1, bvh.nodes().data(), bvh.nodes().size() * sizeof(BvhNode));
        set("sun", sun);
    }

    void draw(const Camera& camera, int width, int height, int grid, int bounces) {
        const float tall = std::tan(camera.fieldOfView * 3.14159265f / 360);
        const float wide = tall * static_cast<float>(width) / static_cast<float>(height);
        glViewport(0, 0, width, height);
        glUniform2f(place("resolution"), static_cast<float>(width), static_cast<float>(height));
        set("eye", camera.position);
        set("cameraRight", camera.right * wide);
        set("cameraUp", camera.up * tall);
        set("cameraBack", camera.back);
        glUniform1i(place("grid"), grid);
        glUniform1i(place("bounces"), bounces);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }

private:
    void addShader(GLenum type, const char* source) {
        const GLuint shader = glCreateShader(type);
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        GLint ok = 0;
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[2048] = "";
            glGetShaderInfoLog(shader, sizeof(log), nullptr, log);
            throw std::runtime_error(std::string("Shader error:\n") + log);
        }
        glAttachShader(program_, shader);
    }

    void fill(GLuint slot, const void* data, std::size_t bytes) {
        glBindBufferBase(GL_SHADER_STORAGE_BUFFER, slot, buffers_[slot]);
        glBufferData(GL_SHADER_STORAGE_BUFFER, static_cast<GLsizeiptr>(bytes), data, GL_STATIC_DRAW);
    }

    GLint place(const char* name) const { return glGetUniformLocation(program_, name); }
    void set(const char* name, Vec3 v) const { glUniform3f(place(name), v.x, v.y, v.z); }

    GLuint program_ = 0;
    GLuint buffers_[2] = {};
};

// A camera you steer with the keyboard and mouse. Yaw turns left and right, pitch tilts up and down.
class FlyCamera {
public:
    explicit FlyCamera(const Camera& start) : camera_(start) {
        yaw_ = std::atan2(start.back.x, start.back.z);
        pitch_ = -std::asin(std::clamp(start.back.y, -1.0f, 1.0f));
        aim();
    }

    void update(float seconds) {
        yaw_ -= input.turnX * 0.004f;
        pitch_ = std::clamp(pitch_ - input.turnY * 0.004f, -1.5f, 1.5f);
        input.turnX = input.turnY = 0;
        aim();

        const auto axis = [](int plus, int minus) {
            const auto down = [](int key) { return (GetAsyncKeyState(key) & 0x8000) != 0 ? 1.0f : 0.0f; };
            return down(plus) - down(minus);
        };
        const Vec3 move = camera_.right * axis('D', 'A') + Vec3{0, 1, 0} * axis('E', 'Q') + camera_.back * axis('S', 'W');
        const bool fast = (GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0;
        camera_.position = camera_.position + normalize(move) * (seconds * (fast ? 90.0f : 25.0f));
    }

    const Camera& camera() const { return camera_; }

private:
    void aim() {
        camera_.back = {std::sin(yaw_) * std::cos(pitch_), -std::sin(pitch_), std::cos(yaw_) * std::cos(pitch_)};
        camera_.right = {std::cos(yaw_), 0, -std::sin(yaw_)};
        camera_.up = cross(camera_.back, camera_.right);
    }

    Camera camera_;
    float yaw_ = 0, pitch_ = 0;
};

// Draws into memory instead of the window, for screenshots and timing.
void bindOffscreen(int width, int height) {
    GLuint texture = 0, target = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glGenFramebuffers(1, &target);
    glBindFramebuffer(GL_FRAMEBUFFER, target);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) throw std::runtime_error("Could not draw off screen");
}

void saveScreenshot(const std::string& path, int width, int height) {
    std::vector<unsigned char> bytes(static_cast<std::size_t>(width) * height * 4);
    glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, bytes.data());
    Image image(width, height);
    for (int y = 0; y < height; y++) {
        for (int x = 0; x < width; x++) {  // OpenGL counts rows from the bottom
            const unsigned char* p = &bytes[(static_cast<std::size_t>(height - 1 - y) * width + x) * 4];
            image.set(x, y, {p[0] / 255.0f, p[1] / 255.0f, p[2] / 255.0f});
        }
    }
    if (!image.save(path)) throw std::runtime_error("Could not write " + path);
}

// Asks the graphics card itself how long each frame took, in milliseconds. Returns the middle value.
double timeFrames(GpuRenderer& renderer, const Camera& camera, int width, int height, int grid, int bounces) {
    GLuint query = 0;
    glGenQueries(1, &query);
    std::vector<double> times;
    for (int i = 0; i < 120; i++) {
        glBeginQuery(GL_TIME_ELAPSED, query);
        renderer.draw(camera, width, height, grid, bounces);
        glEndQuery(GL_TIME_ELAPSED);
        GLuint64 nanoseconds = 0;
        glGetQueryObjectui64v(query, GL_QUERY_RESULT, &nanoseconds);
        if (i >= 20) times.push_back(static_cast<double>(nanoseconds) / 1e6);  // skip the warm-up
    }
    std::sort(times.begin(), times.end());
    return times[times.size() / 2];
}

struct Options {
    std::string place = "scenes/demo.rbxlx";
    std::string screenshot;
    int city = 0, grid = 2, bounces = 4, width = 1280, height = 720;
    bool bench = false;
};

Options readOptions(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; i++) {
        const std::string name = argv[i];
        const auto value = [&]() -> std::string {
            if (i + 1 >= argc) throw std::runtime_error(name + " needs a value after it");
            return argv[++i];
        };
        const auto count = [&](int low, int high) {
            const int n = std::atoi(value().c_str());
            if (n < low || n > high) throw std::runtime_error(name + " needs a number from " + std::to_string(low) + " to " + std::to_string(high));
            return n;
        };
        if (name == "--bench") options.bench = true;
        else if (name == "--screenshot") options.screenshot = value();
        else if (name == "--city") options.city = count(1, 1000000);
        else if (name == "--grid") options.grid = count(1, 8);
        else if (name == "--bounces") options.bounces = count(0, 32);
        else if (name == "--size") {
            if (std::sscanf(value().c_str(), "%dx%d", &options.width, &options.height) != 2 || options.width < 1 ||
                options.height < 1 || options.width > 8192 || options.height > 8192) {
                throw std::runtime_error("--size needs a value like 1280x720");
            }
        } else if (name.rfind("--", 0) == 0) {
            throw std::runtime_error("Usage: viewer [place.rbxlx] [--city N] [--grid N] [--bounces N] [--size WxH] [--screenshot FILE] [--bench]");
        } else options.place = name;
    }
    return options;
}

void run(const Options& options) {
    const PlaceFile place = options.city > 0 ? PlaceFile{makeCity(options.city), 0} : loadPlaceFile(options.place);
    if (place.skipped > 0) std::cout << "Skipped " << place.skipped << " parts of a kind this can't draw yet\n";
    Scene scene = place.scene;
    const bool visible = !options.bench && options.screenshot.empty();
    const Window window(options.width, options.height, visible);
    GpuRenderer renderer;
    renderer.upload(Bvh(scene.parts), scene.sun);

    if (!visible) {
        bindOffscreen(options.width, options.height);
        if (options.bench) {
            const double ms = timeFrames(renderer, scene.camera, options.width, options.height, options.grid, options.bounces);
            std::printf("%s\n%zu parts, %dx%d, %d ray(s) per pixel: %.2f ms per frame (%.0f frames per second)\n",
                        reinterpret_cast<const char*>(glGetString(GL_RENDERER)), scene.parts.size(), options.width,
                        options.height, options.grid * options.grid, ms, 1000 / ms);
        }
        if (!options.screenshot.empty()) {
            renderer.draw(scene.camera, options.width, options.height, options.grid, options.bounces);
            saveScreenshot(options.screenshot, options.width, options.height);
        }
        return;
    }

    std::cout << "Drag to look, W A S D to move, Q and E for down and up, Shift to go faster, Esc to quit\n";
    FlyCamera fly(scene.camera);
    using Clock = std::chrono::steady_clock;
    auto lastFrame = Clock::now(), lastSecond = lastFrame;
    int frames = 0;
    std::error_code ignored;
    auto savedAt = std::filesystem::last_write_time(options.place, ignored);

    while (!input.closed) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        const auto now = Clock::now();
        const float seconds = std::min(std::chrono::duration<float>(now - lastFrame).count(), 0.1f);
        lastFrame = now;
        if (GetForegroundWindow() == window.handle) {
            fly.update(seconds);
        } else {
            Sleep(30);  // go easy on the graphics card while another window is in use
        }
        if (IsIconic(window.handle)) {
            Sleep(50);
            continue;
        }
        renderer.draw(fly.camera(), input.width, input.height, options.grid, options.bounces);
        SwapBuffers(window.device);
        frames++;

        const double since = std::chrono::duration<double>(now - lastSecond).count();
        if (since < 0.5) continue;
        SetWindowTextA(window.handle, ("Studio Ray Tracer - " + std::to_string(scene.parts.size()) + " parts - " +
                                       std::to_string(static_cast<int>(frames / since + 0.5)) + " FPS").c_str());
        frames = 0;
        lastSecond = now;

        const auto changed = std::filesystem::last_write_time(options.place, ignored);
        if (options.city == 0 && !ignored && changed != savedAt) {
            try {
                const Scene fresh = loadPlaceFile(options.place).scene;
                renderer.upload(Bvh(fresh.parts), fresh.sun);
                scene = fresh;
                savedAt = changed;
                std::cout << "Reloaded " << scene.parts.size() << " parts\n";
            } catch (const std::exception&) {
                // Studio is probably still writing the file. Try again in half a second.
            }
        }
    }
}

}  // namespace

int main(int argc, char** argv) {
    try {
        run(readOptions(argc, argv));
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
}
