# Workbench 3D

[![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus&logoColor=white)](https://en.cppreference.com/w/cpp/20)
[![Qt Widgets](https://img.shields.io/badge/Qt-Widgets-41CD52?logo=qt&logoColor=white)](https://doc.qt.io/qt-6/qtwidgets-index.html)
[![OpenGL](https://img.shields.io/badge/OpenGL-3.3-5586A4?logo=opengl&logoColor=white)](https://www.khronos.org/opengl/)

**This project is in an early state, expect some bugs. I mainly made it to use it for my woodworking
journey. This is inspired on how SketchUp works, if you find any issue, please let me know.**

**A native desktop tool for quick, hands-on 3D sketching.** Draw planar shapes, edit faces,
and build forms with a focused workflow:

```text
Draw → Split → Push/Pull → Assemble
```

- Draw lines, rectangles, circles, polygons, and arcs with inference and snapping.
- Push/pull faces into connected solids; move, rotate, scale, offset, and fillet geometry.
- Place stock boards, cut rabbets, grooves, dados, half laps, dovetails, mortises and tenons, and
  rout edge profiles with a bit catalogue.
- Measure, add labels, group geometry, paint faces with colours and materials, and save projects in
  the `.wb` format. Open SketchUp `.skp` files and export STL, OBJ or SketchUp models, plus
  selected faces as SVG or DXF 2D outlines.

## Screenshots

<p align="center">
  <img src="docs/images/bed-frame.png" alt="Workbench 3D modelling a wooden bed frame with pillows and duvet" width="720">
</p>

<p align="center">
  <img src="docs/images/chair.png" alt="Workbench 3D modelling a wooden dining chair" width="720">
</p>

<p align="center">
  <img src="docs/images/dinner-table.png" alt="Workbench 3D modelling a wooden dining table with a table runner and candlesticks" width="720">
</p>

<p align="center">
  <img src="docs/images/dovetail-box.png" alt="Workbench 3D modelling a wooden box with dovetail joints at all four corners" width="720">
</p>

<p align="center">
  <img src="docs/images/finger-joint-box.png" alt="Workbench 3D modelling a wooden box with finger joints at all four corners" width="720">
</p>

<p align="center">
  <img src="docs/images/router-bit-samples.png" alt="Workbench 3D showing ten labelled boards, one routed with each router bit" width="720">
</p>

## Download

Get the latest packages from the [Workbench 3D Releases page](https://github.com/GanPB/workbench-3d/releases/latest):

- **Windows 10/11 (64-bit):** installer (`.exe`) or portable `.zip`. Windows may show a SmartScreen
  warning because the downloads are unsigned.
- **Linux x86_64:** `.tar.gz` archive. It requires the Qt 6 runtime and an OpenGL 3.3-capable driver.
  Extract it and run `bin/workbench`.
- **macOS:** not built yet.
- **Checksums:** every release publishes a `SHA256SUMS.txt` beside the downloads. Compare a file
  with `sha256sum <file>` on Linux, or `Get-FileHash <file> -Algorithm SHA256` in PowerShell on
  Windows.

## Build from source

Requirements: CMake 3.21 or newer, Ninja, a C++20 compiler (GCC 10+ or Clang 12+), Qt 6.4 or
newer with Widgets, OpenGL and OpenGLWidgets, GLM, and an OpenGL 3.3-capable driver at runtime.

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/workbench
ctest --test-dir build --output-on-failure
```

The tests need no display server, except `render_smoke`, which needs an X connection on a headless
Linux machine (for example `xvfb-run -a ctest --test-dir build --output-on-failure`).

## Documentation

- [User Guide](docs/USER_GUIDE.md)
- [Privacy](docs/PRIVACY.md)

## License

MIT — see [LICENSE](LICENSE).
