# Windows

Handoff for the Windows port. **Nothing here has been compiled or run on Windows.** Everything below
was read from the code on this Linux machine (GCC 16.2.1, CMake 4.5.1, Qt 6.12.1) and is a
prediction with a reason, not a result. The first Windows build will confirm or refute it; write down
what it says.

State: configured, not yet built. There is a `windows-2022` CI job that builds with MSVC and runs
the seven headless tests; its first run (session 133) stopped at configure because the Visual Studio
generator could not find a Visual Studio installation on the image, so the job now uses Ninja with
the compiler put on `PATH` by `ilammy/msvc-dev-cmd`. The two `M_PI` sites are fixed, the path fault
below is fixed, the sources now compile as UTF-8 (session 131), and the installer is configured —
but no MSVC compile has succeeded yet. `main` runs on Linux; the program has never been built
anywhere else.

## Why it is close

- 31k lines in `src/` and `tests/` with **no platform `#ifdef` at all** — no `_WIN32`, no
  `Q_OS_*`. There is no per-platform code to port.
- No POSIX: no `unistd.h`, no `sys/`, no `fork`/`popen`/`chmod`, no `getenv`.
- No GNU extensions: `-Wall -Wextra -Wpedantic -Wshadow` is clean, which rules out statement
  expressions, `typeof`, variable-length arrays and zero-length arrays.
- No `.qrc` and no resource files, so nothing to port for icons or strings.
- Every path, dialog, folder and setting goes through Qt: `QDir::homePath` (`StartWindow.cpp:204`),
  `QStandardPaths` (`StartWindow.cpp:454`, `ProjectLibrary.cpp:43`), `QFileDialog`
  (`MainWindow.cpp:1215`, `:1244`, `StartWindow.cpp:279`, `:568`), `QSettings`.
- `CMakeLists.txt` already has the MSVC branch of `workbench_warnings` (`/W4 /permissive-`, line 16),
  and nothing is built with `-Werror`, so warnings cannot fail the build.
- `PROJECT_GUIDE.md` §4 already calls CMake + Ninja "standard, works on all three platforms"; this
  document is that claim put to the test.

## Blockers, in the order they will be hit

### 1. `M_PI` does not compile on MSVC (fixed in session 129, not yet compiled on Windows)

`src/kernel/mesh.cpp:2294` and `src/tools/tools.cpp:2836`, both:

```cpp
const double alpha = M_PI - phi;
```

MSVC leaves `M_PI` undefined unless `_USE_MATH_DEFINES` is defined before `<cmath>`, and nothing in
the tree defines it (grep `_USE_MATH_DEFINES`: no matches). Expected error:

```text
error C2065: 'M_PI': undeclared identifier
```

Fixed: both sites use `std::numbers::pi` now, with `#include <numbers>`, the way
`src/render/Camera.cpp:11` already did. These two were the only uses of `M_PI` in the tree. The
kernel stays Qt-free and GPU-free. The change builds and passes on Linux; MSVC has not seen it.

Why it went unnoticed: glibc defines `M_PI` from `<cmath>` under its default feature macros, so GCC
and Clang build it happily. It is not standard C++ in any mode.

### 2. A document under a non-ASCII path fails to open (fixed in session 129, not yet run on Windows)

`src/io/document_io.cpp:378` and `:388` open the file through the narrow `std::string` they are
handed:

```cpp
std::ofstream out(path, std::ios::binary | std::ios::trunc);
std::ifstream in(path, std::ios::binary);
```

Every caller passes `QString::toStdString()`, which is UTF-8: `MainWindow.cpp:1169`, `:1195`, `:1228`,
`:1253` and `ProjectLibrary.cpp:80`. Linux and macOS read narrow paths as UTF-8, so it works there.
The Windows CRT reads a narrow path in the ANSI code page, so `C:\Users\José\Documents\box.wb` cannot
be opened, while the file dialog and the rest of the program handle it fine.

Symptom: the dialog accepts the path, then the wrapper's own message appears — `Could not open
<path> for writing.` (`document_io.cpp:381`) — and nothing is saved. Loading fails the same way.

Fixed inside the io layer, so the kernel and the model keep their no-Qt rule: the two wrappers keep
taking a UTF-8 `std::string` and build the `std::filesystem::path` from `char8_t`, which is UTF-8 on
every platform. `saveDocument`/`loadDocument` are untouched. New `io_test::accentedPathRoundTrips`
saves and loads `workbench-café.wb` in the temp directory, so the fault is pinned on every platform;
on Linux it would have passed either way, on Windows it is the regression test.

### 3. MSVC reads the sources in the system code page (fixed in session 131, not yet compiled on Windows)

The sources are UTF-8 without a byte-order mark, and they are full of non-ASCII characters: the
Spanish table, `…` and `—` in every menu item, `·` in the status bar, `°` after an angle, `×` between
the model's dimensions, `²` after a square metre, `“ ”` around a component name, and accents in the
comments. MSVC assumes the system code page for a BOM-less file and writes narrow string literals
back out in it, so on a Western Windows install `tr("Save &As…")` would reach the window with the
ellipsis mangled, and every Spanish label built by `QString::fromUtf8` would decode the wrong bytes.
`workbench_warnings` now passes `/utf-8` alongside `/W4 /permissive-`, which sets both the source and
the execution character set to UTF-8. Every target goes through that function, tests included.

This is a display fault, not a build error, so unlike items 1 and 2 it would not have stopped the
first Windows build, and the tests would not have caught it either: `language_test` asks for a
source string and gets it back from a table of source strings, so both sides are the same literal
mangled the same way and still match. Only a look at the window shows it.

### 4. OpenGL 3.3 needs a real driver, and 4x MSAA is only a request

`src/main.cpp:17-32` asks for OpenGL 3.3 core, a 24-bit depth buffer, an 8-bit stencil and
`setSamples(4)`. On a machine with a vendor driver this is ordinary. In a VM or an RDP session,
Windows falls back to GDI's OpenGL 1.1, so `QOpenGLWidget` never gets a context and the canvas stays
blank (the rest of the window still works). `setSamples(4)` is a request: a driver that refuses a
multisampled core context fails the creation outright rather than returning a single-sampled one. A
retry without samples when the first creation fails would be the fallback; it does not exist yet.

`render_smoke` prints the context it actually got (`render_smoke: GL <version> | <renderer>`); the
app prints nothing, so on a suspect machine the check is whether the grid and axes appear at all.

### 5. The render check cannot run on Windows as written

`tests/render_smoke.cpp` creates a `QOffscreenSurface` and a `QOpenGLContext` under
`QT_QPA_PLATFORM=offscreen` (the ctest `ENVIRONMENT` property, `CMakeLists.txt:129`). Qt's offscreen
plugin only has a GL context factory on its X11 build — this is the same fact that made the Linux CI
need `xvfb-run` (session 126). On Windows that plugin is raster-only, so context creation fails and
the test stops at `render_smoke: FAIL - could not create a GL context`.

A hidden `QWindow` under the normal `windows` platform would give it a context, but a
`windows-2022` runner has GDI's OpenGL 1.1, so a real 3.3 context still would not exist there. The
usual workaround is dropping Mesa's `opengl32.dll` (mesa-dist-win) beside the binary — workable but
fragile, and a build artefact that must be fetched.

Recommendation: the Windows CI job builds and runs the seven headless tests, and leaves `render_smoke`
to Linux. That still verifies the kernel, tools, inference, units, the language table, the camera maths
and the file format on Windows. Add the hidden-window path only if a render check on Windows is
wanted for its own sake.

The shell checks themselves (`ui_test`, `screenshot_check`,
`screenshot_check_2x`) run under the same offscreen platform. The Windows test
job also sets `QT_QPA_PLATFORMTHEME=none`: QApplication still creates Qt's
Windows platform theme under offscreen, and that theme has hung headless runs.
The shell checks need no theme. If a local Windows `ctest` hangs, export the
same variable before running.

**The offscreen plugin on Windows has no fonts unless it is told where they
are.** It draws with `QFreeTypeFontDatabase`, which reads `QT_QPA_FONTDIR` or
`<Qt>/lib/fonts` and does not enumerate `C:\Windows\Fonts`. Unset, every
`QFontMetrics` is null: the shell checks still built their windows, but no text
was painted anywhere (`ui_test` measured 41 dark pixels where it wants more than
200, session 309). The Windows `Test` step sets `QT_QPA_FONTDIR: 'C:\Windows\Fonts'`.
If a local Windows `ctest` shows a check failing on text or ink, export the same
variable first. The application does not need it: it runs on the `windows`
platform plugin, with its own font database.

**Do not pipe ctest's stderr under `$ErrorActionPreference = 'Stop'`.** A
PowerShell step sets that preference, and ctest writes its "Errors while running
CTest" summary to stderr when a check fails. Under `2>&1` that becomes a
terminating error, so the step stops before it can exit with ctest's status and
reports exit code 1, and the summary that names the failing checks is lost. The
Windows test step sets `$ErrorActionPreference = 'Continue'` before the run and
then exits with `$LASTEXITCODE`, so a red test run reports ctest's 8 and keeps
its log.

**Shell screenshots are compared per platform.** `screenshot_check` looks for
`tests/screenshots/<name>-<platform>.png`, because a golden is a raster of the fonts the render used:
glyph shapes, hinting and widths differ between Windows and Linux, so a cross-platform comparison
measures the font, not the interface. Only Linux goldens are committed; the Windows job writes its
images and keeps them as the `shell-screenshots-windows` artifact. To pin the Windows render, download
that artifact, look at the images and commit the ones worth keeping under their `-windows` names.

### 6. Dependencies and packaging

- Qt 6.4 or newer, MSVC 2022 (desktop C++ workload), CMake 3.21 or newer, Ninja, GLM.
  `CMakeLists.txt:11` refuses older Qt at configure time.
- GLM: `find_package(glm QUIET)` (`CMakeLists.txt:13`) with a `find_path(GLM_INCLUDE_DIR
  glm/glm.hpp REQUIRED)` fallback. If GLM is only headers in a folder, pass
  `-DGLM_INCLUDE_DIR=<dir>`; vcpkg or the official Qt installer do not bring it.
- `install()` and CPack now exist (sessions 128 and 129). On a Windows build, `install()` runs
  Qt's deployment script (`windeployqt` at install time) so the staged tree has the Qt DLLs and
  the `platforms` plugin beside the binary, and CPack builds an NSIS installer plus a ZIP. NSIS
  (`makensis`) must be on `PATH` — `choco install nsis` — or CPack skips the installer and only
  writes the ZIP.

## Building it on Windows

In an "x64 Native Tools Command Prompt for VS 2022", so Ninja finds `cl`:

```bat
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH=C:\Qt\6.8.0\msvc2022_64
cmake --build build
build\workbench.exe
```

On a machine with Visual Studio 2022 installed, `-G "Visual Studio 17 2022" -A x64` also works and
needs no developer prompt. Do not use it in CI: the hosted image refused it (session 133), and the
workflow sets up MSVC and configures with Ninja instead, the same as the recipe above.

The two `M_PI` errors from item 1 are fixed, so the build should get past them; item 2 is a
run-time path problem, not a compile error, and the next compile error (if any) should be reported.

Tests, with the render check left out:

```bat
cd build
ctest --output-on-failure -E render_smoke
```

The seven that remain — `camera_test`, `kernel_test`, `tools_test`, `io_test`, `language_test`,
`units_test` and `ui_test` (which builds the window but never shows it, so it needs no GL context) —
should run on a plain runner.

## Building the installer

From the same prompt, with the program built in Release (a Debug executable is not what an
installer should ship):

```bat
cmake -S . -B build-release -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=C:\Qt\6.8.0\msvc2022_64
cmake --build build-release
cd build-release
cpack
```

CPack stages `cmake --install`, whose install script calls `windeployqt` (through
`qt_generate_deploy_app_script`, CMakeLists.txt), then NSIS wraps the result:

- `Workbench-1.0.1-win64.exe` — installer with a Start-menu entry, an Add/Remove Programs entry and
  an uninstaller; installs to `C:\Program Files\Workbench`;
- `Workbench-1.0.1-win64.zip` — the same staged tree, for a machine that will not run an installer.

Without a Windows machine of your own the installer comes from CI. The `installer` job in
`.github/workflows/ci.yml` runs the same `cpack` on `windows-2022` on every push to `main` (and on
demand — Actions tab, *build*, *Run workflow*) and uploads the two files as the `workbench-windows`
artifact **on that run's page**, under *Artifacts* at the bottom of the Summary tab. The artifact is
a ZIP because Actions always zips what it uploads; inside are the installer and the portable ZIP.
It belongs to the run, not the repository, and expires after 90 days.

For a download that stays put, push a version tag. The `installer` job runs for tags that start
with `v`, and the `release` job then takes its artifact and attaches both files to a GitHub release
named after the tag:

```bat
git tag v1.0.1
git push origin v1.0.1
```

The tag and the file name are kept in step by hand: the tag must match the CPack version from
`CMakeLists.txt`, or the release job refuses to publish.

A test of the staged tree without installing it: find the `Workbench-1.0.1-win64` folder under
`build-release\_CPack_Packages\...\NSIS\` and run its `bin\workbench.exe` with no Qt on `PATH`. If
it starts, the deployment is complete; if it complains about a missing `Qt6Core.dll` or the
`windows` platform plugin, `windeployqt` did not copy it.

`windeployqt` is only used when the build is on a Windows host; cross-building the Windows
executable on Linux is not supported by that command (CMakeLists.txt passes
`NO_UNSUPPORTED_PLATFORM_ERROR`, so a cross-build configures but skips deployment).

## What to report back

So the next session works from facts, not a guess:

- the first error the build stops on (the `M_PI`, path and encoding faults are fixed);
- whether the menu items show `…` and `—` and the Spanish interface shows its accents, which is
  what `/utf-8` is there for;
- which of the eight tests ran, and their output;
- from a real GPU machine, the `render_smoke: GL … | …` line, or that it fails with `could not
  create a GL context`;
- whether saving and loading a document whose path has an accent works, which is what item 2's
  `io_test::accentedPathRoundTrips` is for;
- whether the window draws the grid and axes, and whether the 4x MSAA request was granted;
- anything the window shows that the Linux build does not: menu metrics, fonts, the tool palette
  width, the status bar.

## Order to work in

1. `M_PI` -> fixed in session 129, not yet compiled on Windows.
2. `document_io` on UTF-8 paths -> fixed in session 129; the sources compile as UTF-8 on MSVC
   (`/utf-8`) since session 131.
3. A Windows CI job that configures, builds and runs `ctest -E render_smoke` -> added in session
   129, moved to `windows-2022` and Ninja in session 133; its next run is what proves items 1 to 3
   on MSVC.
4. Optional: a hidden-window render check, with Mesa's `opengl32.dll` on the runner.
5. Packaging: configured (session 129) and now run by the `installer` CI job (session 140), which
   uploads the NSIS installer and the ZIP together. Unproved until that job first passes.
6. Cosmetic: native style, fonts and metrics on a real machine — `AppStyle` applies a stylesheet on
   top of the platform's own style, so nothing should look foreign, but that has not been seen.

## Limits of this document

- No Windows toolchain or machine was available, so none of this was compiled; the `document_io`
  path is read off the code and the CRT's documented behaviour. The `M_PI` fix is compiled on Linux
  only.
- The GL 1.1 on a runner/VM is Microsoft's documented fallback, not something tested here.
- `qt_add_executable` is expected to produce a GUI-subsystem executable on Windows and to supply the
  `WinMain` entry point; whether a console window appears by default should be checked on the first
  run rather than assumed.
- The Windows installer configuration (session 129) has never been run: no Windows host, no NSIS and
  no `windeployqt` here. The Qt argument spelling is branched for 6.4 and 6.5+, which is read from
  Qt's 6.4 documentation, not tested against a 6.4 install.
