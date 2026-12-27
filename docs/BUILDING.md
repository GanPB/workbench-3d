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

Start Workbench, then connect a Tracy client to it. Capture is on demand, so the app does no
recording until a client connects. The viewport frame, render passes, document edits, kernel
rebuilds, inference and picking, and tool clicks have named zones. To build without Tracy,
configure with:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DWORKBENCH_TRACY=OFF
```

### Profiling through the MCP server

The Tracy MCP server runs as the user service `tracy-mcp.service` on
`http://127.0.0.1:47380/mcp`. Freebuff reads it from `~/.agents/mcp.json`. It drives Tracy without a
display, so an AI session can connect to the running app, query the captured zones and save a
trace.

1. Start `./build/workbench` on a display (Debug build, Tracy on).
2. Ask the session to connect. It calls `discover_instances`, then `live_connect` on port 8086.
   Capture starts when the connection is made.
3. Do the action in the app (orbit, hover, push/pull, undo) while the session is connected.
4. Save the capture with `save_trace` to a name under `/home/gan/wb-traces`
   (`TRACY_CAPTURES_DIR`), then query it with `eval` (`ctx` is the Tracy Worker).

Useful queries: total and mean time per zone, the slowest frame and its zones, a comparison of
`Viewport::rebuildModel` against the kernel zones for one edit, and the same action on a small vs a
large model.

Current zones include: `Viewport::paintGL` (with a frame mark), `Grid::draw`,
`MeshRenderer::draw` (`shadowPass`, `faces`, `edges`, `drawOverlay`), `Viewport::rebuildModel`
(`setMesh`, `bounds`, `looseAndGuides`), `wb::triangulate` (`finishSpaces`, `face`, `edges`),
`Viewport::updateHighlight`, `Viewport::updateOverlay`, the viewport mouse and wheel handlers,
`renderDocument`, `wb::infer` (`projection`, `vertices`, `edges`), `pickFace`, `pickEdge`, the
`Document` edit and undo/redo wrappers,
the `Mesh` operations (`addFaceImpl`, `mergeCoplanarFaces`, `rebuildFromLoops`, `splitFace`,
`splitFaceByPolygon`, `removeFaces`, `insertVertexOnEdge`, `eraseEdge`, `offsetFace`,
`filletEdge`, `routerEdge`, `extrudeFace`, `extrudeFaceThrough`) and the main tool clicks.

To start the server after a reboot or logout, run `systemctl --user start tracy-mcp.service`.
`sudo loginctl enable-linger gan` keeps it running without a login session.

The render smoke test needs an offscreen OpenGL context. On a headless Linux machine, run the tests
under Xvfb:

```bash
xvfb-run -a ctest --test-dir build --output-on-failure
```

For Windows builds and installer packaging, see the [Windows guide](WINDOWS.md).
