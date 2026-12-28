cmake_minimum_required(VERSION 3.21)
project(StudioRayTracer LANGUAGES CXX)

add_executable(raytracer src/main.cpp)
target_compile_features(raytracer PRIVATE cxx_std_20)
set_target_properties(raytracer PROPERTIES CXX_EXTENSIONS OFF)

if(MSVC)
  target_compile_options(raytracer PRIVATE /W4)
else()
  target_compile_options(raytracer PRIVATE -Wall -Wextra)
endif()

if(MINGW)
  # Put the C++ runtime inside the .exe, so it runs without extra DLL files.
  target_link_options(raytracer PRIVATE -static)
endif()
