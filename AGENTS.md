# Workbench 3D — agent notes

Read this first. It is the entry point for any AI session working on this repo.

**Workbench 3D** is a native desktop 3D sketching tool in the spirit of SketchUp's core: draw
lines/rectangles/circles/polygons, push-pull faces into solids, measure, move. It is *not* a
SketchUp clone (no styles, scenes, plugins, 3D Warehouse) and *not* a parametric CAD system.

## Required reading

| File | What it is |
|---|---|
| `docs/PROJECT_GUIDE.md` | Vision, scope, stack, architecture, and the design decisions that must not be casually reversed |
| `docs/STATUS.md` | What exists right now, what was just done, what is next |
| `docs/ROADMAP.md` | The queue: what is worth doing next, why, and how each item is verified |

**Update `docs/STATUS.md` at the end of every work session**, before your final message. It is how
the next session picks up context. Keep it factual: what changed, what you verified, what is broken.
Keep `docs/STATUS.md` short: a "Current state" block at the top and the recent sessions below it.
When the session log passes about 30 entries, move the oldest ones to `docs/STATUS_ARCHIVE.md`.

## Build, run, verify

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./build/workbench                       # needs a display server
cd build && ctest --output-on-failure   # headless render check
```

`ctest` runs fourteen checks: `render_smoke` (real GL context on an offscreen surface, draws the grid
and axes into an FBO and samples the projected pixels), `camera_test`, `kernel_test`, `tools_test`,
`io_test`, `parts_test` (groups and components grouped into parts with size and material),
`cutting_test` (the linear stock cutting plan: best fit, kerf, cross-section fit and on-hand
boards), `language_test`, `units_test`, `perf_test` (loose ceilings on the cost of adding a face
and picking one, and on a 1,020-face model's edit, pick, push/pull and undo, printed so a trend
shows), `fuzz_test` (seeded randomized draw/push/pull/erase/heal/undo sequences validating the mesh
and render output at every step), `ui_test` (builds the main window, opens a document and exports
a parts PDF; needs no display, but it is the only check that runs the shell's own wiring),
`screenshot_check` (renders the
start window, the main window and a preferences page offscreen into `build/screenshots`, and
compares them with a golden when one is committed under `tests/screenshots`) and
`screenshot_check_2x` (the same render at a device pixel ratio of 2, writing `*@2x.png`). Everything
works with no display server except `render_smoke`: Qt's offscreen plugin creates its GL context
through GLX on a desktop build, so it needs an X connection, which CI supplies with `xvfb-run -a`.
Extend `render_smoke` whenever you add rendering. `language_test` holds the interface's Spanish
table to the things it must keep: a missing entry falls back to English, counts inflect, and
placeholders survive.

## Rules that keep this project coherent

1. **The geometry kernel is UI-free and GPU-free.** `src/kernel/` must not include Qt or GL
   headers. Everything in it must be testable without a window.
2. **Kernel math is `f64`; convert to `f32` only when packing vertex buffers.**
3. **Coplanar operations happen in 2D.** Project into the face's plane, do the boolean, project
   back. Never do 3D coplanar booleans.
4. **No CSG in the modeler's main path.** Push/pull is loop extrusion + stitch + heal. A CSG
   library is only for the later "extrude through other solids" case.
5. **Circles and arcs are polylines** (24 segments by default). Curves never enter the kernel.
6. **Every mutation is a command** with `do`/`undo`. Camera is not undoable; selection is.
7. **All tools share one point-acquisition path** (inference engine → VCB → command). Do not
   hand-roll mouse handling per tool.
8. **Do not add a web stack.** No Electron, no Tauri, no QML. Qt Widgets only.
9. Keep `src/render` a dumb consumer: it renders whatever the kernel/model gives it.
10. **Geometry is stored in metres; the project unit only affects input and readouts.** Never print
    a raw metre value: everything the user reads goes through `wb::formatLength(value, unit)`.
    Typed lengths go through `wb::parseLength(text, unit, allowNegative, &metres)`. The default
    project unit is millimetres.

## Branches — work on `dev`

All development happens on `dev`: features, bug fixes, refactors, tests, docs, build and
configuration changes. Do not edit, commit to, or push `main` directly. `main` only receives `dev`
when it is merged there on purpose, and it must be kept clean before it is pushed (see the next
section).

## Committing — required procedure

The user's standing rule: when they say "commit", do exactly this.

1. **Only commit the work from the current session.** Stage nothing else, never unrelated or
   pre-existing edits, never build output.
2. **Only commit when explicitly asked.** Never commit proactively, never push unless asked.
3. **Commit only if it builds and the tests pass.**
4. **Write the message as plain prose — no AI text of any kind.** No "Generated with ..." line, no
   `Co-Authored-By` trailer, no emoji, no "🤖", no tool/model names, no meta commentary about the
   session. The message stands on its own as ordinary human commit history.
5. **Format:** imperative subject line, ≤ 72 characters, no trailing period, no "update" or "fix"
   without context. Add a body only when the *why* is not obvious from the subject, and keep it to
   one or two sentences of plain text.

Example of an acceptable message for the M1 shell:

```
Add the application shell: Qt viewport, camera, and ground grid

Sets up the CMake build, an OpenGL 3.3 viewport with an adaptive procedural grid,
a double-precision turntable camera with cursor-anchored zoom, and a headless
render check.
```

## Keeping `main` clean

`dev` is the working branch and tracks everything, including local tooling and sample files. `main`
is the public branch and publishes only user-facing files: `src/`, `tests/`, `resources/`,
`docs/USER_GUIDE.md`, `docs/PRIVACY.md`, `docs/images/`, `.github/`, `.gitignore`, `CMakeLists.txt`,
`LICENSE`, `README.md`.

These paths are tracked on `dev` but untracked on `main` (listed in its `.gitignore`): `projects/`,
`AGENTS.md`, and the internal docs (`docs/BUILDING.md`, `CODE_SIGNING.md`, `PROJECT_ANALYSIS.md`,
`PROJECT_GUIDE.md`, `RELEASING.md`, `ROADMAP.md`, `STATUS.md`, `STATUS_ARCHIVE.md`, `WINDOWS.md`).
They remain on disk on `dev`, but switching the checkout to `main` removes them from the working
tree; `git switch dev` brings them back.

When merging `dev` into `main`, resolve `docs/STATUS.md` by keeping the deletion, then untrack the
internal paths again before pushing:

```bash
git rm -r --cached projects AGENTS.md docs/{BUILDING,CODE_SIGNING,PROJECT_ANALYSIS,PROJECT_GUIDE,RELEASING,ROADMAP,STATUS,STATUS_ARCHIVE,WINDOWS}.md
```

Commit that with the merge so `main` never pushes the internal files back.
