cmake_minimum_required(VERSION 3.21)
project(StudioRayTracer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  add_compile_options(/W4 /utf-8)
else()
  add_compile_options(-Wall -Wextra)
endif()
if(MINGW)
  # Put the C++ runtime inside each .exe, so they run without extra DLL files.
  add_link_options(-static)
endif()

find_package(Threads REQUIRED)

# Everything both programs and the tests share.
add_library(scene STATIC src/scene.cpp src/place_file.cpp src/bvh.cpp src/renderer.cpp)
target_include_directories(scene PUBLIC src)
target_link_libraries(scene PUBLIC Threads::Threads)

# Draws a picture on the CPU.
add_executable(raytracer src/main.cpp)
target_link_libraries(raytracer PRIVATE scene)

# Draws in real time on the graphics card. Uses the Windows API and OpenGL directly.
if(MINGW)
  add_executable(viewer src/viewer.cpp)
  target_link_libraries(viewer PRIVATE scene opengl32 gdi32 user32)
endif()

enable_testing()
add_executable(tests tests/tests.cpp)
target_link_libraries(tests PRIVATE scene)
add_test(NAME tests COMMAND tests "${CMAKE_SOURCE_DIR}/scenes/demo.rbxlx")
