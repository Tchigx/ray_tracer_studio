# Studio Ray Tracer

A C++20 ray tracer that draws places built in Roblox Studio. It reads the `.rbxlx` file Studio saves, and draws it
either as a picture on the CPU or in real time on the graphics card.

![A garden scene with a house, trees, a pond and a mirror ball](docs/demo.png)

- **Reads Roblox files directly.** Parts, wedges, balls and cylinders, with their CFrame, size, colour and reflectance,
  plus the camera and the time of day.
- **Two renderers, one picture.** A multithreaded CPU version and a GLSL version that runs in an OpenGL window.
- **Live link to Studio.** Leave the viewer open, save the place in Studio, and the view updates by itself.
- **No libraries.** The file reader, the maths, the BVH and the OpenGL setup are all in this repository.

## Speed

Measured on a laptop with a Ryzen 5 5600H (6 cores, 12 threads) and a GTX 1650.

**CPU:** a generated city of 1,453 parts at 640x360 with one ray per pixel (`raytracer --city 1500 --size 640x360 --grid 1 --bench`)

| Version | Time | Speed-up |
|---|---:|---:|
| Test every part, 1 thread | 10,505 ms | 1x |
| BVH, 1 thread | 177 ms | 59x |
| BVH, all 12 threads | 25 ms | 422x |

**Graphics card:** 1280x720 (`viewer --bench`)

| Scene | Rays per pixel | Time per frame | Frames per second |
|---|---:|---:|---:|
| Demo place, 84 parts | 4 | 7.1 ms | 142 |
| City, 2,884 parts | 1 | 6.0 ms | 167 |
| City, 99,373 parts | 1 | 15.3 ms | 66 |

![A generated city of 2,884 parts](docs/city.png)

## Build

Needs Windows, CMake and a C++20 GCC. [WinLibs](https://winlibs.com) has all of it:
`winget install BrechtSanders.WinLibs.POSIX.UCRT`

```
cmake --preset release
cmake --build --preset release
ctest --preset release
```

The programs end up in `%LOCALAPPDATA%\StudioRayTracer\release`. In VS Code, press F5.

## Use

In Studio, choose **File > Save to File As** and pick **Roblox XML Place File (.rbxlx)**. Then:

```
raytracer MyPlace.rbxlx --out picture.bmp
viewer MyPlace.rbxlx
```

In the viewer, drag to look around, move with W A S D, go down and up with Q and E, and hold Shift to go faster.
Both programs open the demo place if you don't name one.

## How it works

1. **Read the place.** `place_file.cpp` parses the XML and collects the visible parts in Workspace.
2. **Build a BVH.** `bvh.cpp` sorts the parts into a tree of boxes. A ray that misses a box skips everything in it.
3. **Fire a ray through each pixel.** `scene.cpp` finds where a ray enters a part. Every shape is convex, so it starts
   with the whole ray and cuts it down with each surface in turn. What is left is the stretch inside the part.
4. **Light the point.** `renderer.cpp` fires a second ray towards the sun. If something is in the way, the point is in
   shadow. Reflective parts bounce the ray on and mix in what it finds.
5. **Do it for every pixel at once.** `viewer_shader.h` is the same algorithm in GLSL. The CPU's BVH is copied to the
   graphics card as it is, because both sides use the same 32-byte node layout.

The tests check each shape against answers worked out by hand, compare the BVH with testing every part on 20,000 random
rays, and feed the file reader broken files.

## Limits

- Meshes, unions, terrain, textures and corner wedges are not drawn. The program says how many parts it skipped.
- See-through parts are drawn solid, unless they are invisible.
- The sun follows the time of day roughly, not with Roblox's exact formula.
- The viewer is Windows only.
