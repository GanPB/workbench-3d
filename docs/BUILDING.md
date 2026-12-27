# Build Workbench 3D from source

## Requirements

- CMake 3.21 or newer and Ninja
- A C++20 compiler (GCC 10+ or Clang 12+)
- Qt 6.4 or newer with Widgets, OpenGL, and OpenGLWidgets
- GLM
- OpenGL 3.3-capable graphics at runtime

## Install dependencies

Arch Linux:

```bash
sudo pacman -S --needed base-devel cmake ninja qt6-base glm mesa
```

Debian / Ubuntu:

```bash
sudo apt update
sudo apt install build-essential cmake ninja-build qt6-base-dev libglm-dev libgl-dev libgl1-mesa-dri
```

Fedora:

```bash
sudo dnf install gcc-c++ cmake ninja-build qt6-qtbase-devel glm-devel mesa-libGL-devel mesa-dri-drivers
```

## Configure and build

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./build/workbench
```

Run the tests with:

```bash
ctest --test-dir build --output-on-failure
```

## Profiling with Tracy

Debug builds include the Tracy client by default (`-DWORKBENCH_TRACY=ON`). The first configure
downloads the pinned Tracy source from GitHub. Normal and Release builds compile the profiling
macros out unless `WORKBENCH_TRACY` is set explicitly.

Start Workbench, then connect the Tracy profiler GUI to it. Capture is on demand, so the app does
no recording until the GUI connects. The viewport frame, document edits, kernel rebuilds, picking
and tool clicks have named zones. To build without Tracy, configure with:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DWORKBENCH_TRACY=OFF
```

The render smoke test needs an offscreen OpenGL context. On a headless Linux machine, run the tests
under Xvfb:

```bash
xvfb-run -a ctest --test-dir build --output-on-failure
```

For Windows builds and installer packaging, see the [Windows guide](WINDOWS.md).
