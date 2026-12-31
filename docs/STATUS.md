# Workbench — Status

Workbench 3D is a native desktop 3D sketching tool for woodworking (Qt 6 Widgets + OpenGL 3.3,
C++20). `docs/PROJECT_GUIDE.md` has the vision, rules and architecture; `docs/ROADMAP.md` has
the plan; `docs/PROJECT_ANALYSIS.md` has the current review findings.

## Current state

- **Branch:** `dev`. Sessions 576–578 (H3, H1) are pushed as `0b937ee`. Session 579
  (roadmap item 34, linear stock inventory and mixed-board optimization) is committed on
  `dev` and **pending for review**.
- **Version:** 0.2.0. Published releases: `v0.1.0`, `v0.2.0`.
- **Build and tests:** Debug build is up to date; `ctest` passes 14/14 (last full run:
  session 579).
- **Broken:** nothing known.
- **Next:** roadmap item 28 (SVG and DXF outline export), then item 12 (component
  instancing). Items 33 and 34 are closed.
- **History:** sessions 550–579 are below. Sessions 2–549 are in `docs/STATUS_ARCHIVE.md`,
  an internal file like this one.

## Session 579 — Linear stock inventory and mixed-board optimization (item 34) — pending for review

- **Model (`src/model/cutting.{h,cpp}`).** Added `StockOption` (name, length, width,
  thickness, on-hand count), `CutBoard` (per-board option, name, dimensions, in-stock flag)
  and `StockPurchase` (boards to buy grouped by option). `CutPlan` now keeps `boards`, and
  gains `boardLength/boardWidth/boardThickness/boardStockName`, `purchases()`; `waste()`, `boardOffcut()`, `boardInStock()`, `inStockCount()` and `extraCount()` work from
  each board's own option. Added `packStockOptions(items, options, kerf)`; `packStock` is a
  one-option wrapper that reproduces the old packing exactly.
- **Planner rules.** Existing lanes and free cross-section areas are still preferred, so
  single-option placement is unchanged. A new board takes an on-hand option that fits the
  piece before any purchased option, choosing the smallest material (length then section).
  Pieces that fit no option are listed as unplaced; purchases are grouped per option.
- **UI (`src/ui/StockLayoutWindow.{h,cpp}`).** Added a stock option table (Name, Length,
  Width, Thickness, On hand) with Add stock / Remove stock. The existing stock controls edit
  the selected row. Board picker titles, canvas drawings, need-to-buy notes and summaries use
  each board's own option; new public helpers `addStockOption`, `clearStockOptions`,
  `stockOptionCount`. Settings store the option list (legacy single-stock keys still read).
- **Exports.** CSV adds a stock options table, a boards table, a Stock column in the
  placement header, and purchase recommendations. PDF adds each board's stock option and
  section in its details and a summary page with stock options, purchase recommendations and
  not-fitting pieces.
- **Tests.** `cutting_test` adds six option-planner cases: two board lengths, mixed sections,
  finite inventory before purchase, on-hand stock before buying, shortage with purchases and
  unplaced pieces, kerf/rotation/bounds across board types, and single-option parity. `ui_test`
  covers the option table, add/remove, mixed plan, summary, picker, need-to-buy, and CSV/PDF
  exports, and checks the model is unchanged.
- **Verified:** `cmake --build build` clean; `cd build && ctest --output-on-failure` 14/14
  passed, including `language_test` with the new Spanish entries.
- **Still open:** **pending for review.** The item 34 changes wait for the user's review
  before they are accepted as done.

## Session 578 — Fix both causes of the Windows CI test failure (H1)

- **Read the failing log** through `gh run view 53028136171 --log-failed`. The failure began at
  run 176 (`d91fd32`), not at the docs-only `19f987d` as the roadmap said. Two checks failed on
  Windows only:
  - `tools_test` `near notch: a pointer a few pixels beside the floor still offers the notch
    match` (`tests/tools_test_board.cpp:2337`).
  - `ui_test`: the 3D sheet view `rendered` check, and the parts PDF export checks
    (`OpenGL 3.3 is unavailable for the document images.`).
- **Near-notch bug (`src/infer/board.cpp`).** `cursorOnNotchFloor` returns true when the floor
  centre is within 12 px of the pointer, but that fallback did not write `cursorPoint`. The
  caller then projected an uninitialized `Vec3`, so the snap depended on stack contents: it
  passed on Linux and failed on MSVC. The fallback now sets `cursorPoint` to the floor centre,
  and the caller initializes `notchCursor`.
- **GL-dependent ui_test checks (`tests/ui_test.cpp`).** Added `openGlAvailable()`, which tries
  to create a GL 3.3 core offscreen context. The 3D sheet view `rendered` check and the parts
  PDF export, progress and cancel checks run only when it succeeds; the Windows runner's raster
  offscreen plugin has no GL 3.3. The parts summary and kerf checks still run everywhere.
- **Verified:** `cmake --build build` clean (existing warnings only); `cd build &&
  ctest --output-on-failure` 14/14 passed. Also ran `ui_test` with the GL flag forced off to
  exercise the skip path on Linux; all checks passed. The Windows runner itself was not run.
- **Still open:** the Windows job must pass on GitHub after a push to `dev`.

## Session 577 — Close H3: the viewport can no longer get a writable document

- **Removed the non-const `Viewport::document()` overload** from `src/render/Viewport.h`; the
  viewport keeps only the `const` accessor. It cannot call a document mutator through its own
  header any more, matching the const tool accessors from session 576 and rule 9.
- **Added `MainWindow::document()`** (mutable and const) in `src/ui/MainWindow.h`, because the
  shell owns the controller. Updated the `tests/ui_test.cpp` calls that used
  `viewport->document()` / `canvas->document()` to use it.
- **Updated the `Viewport` class comment** to say that it forwards input to the controller and
  reads state for drawing.
- **Verified:** `cmake --build build` with no warnings; `cd build && ctest --output-on-failure`
  14/14 passed.
- **Still open:** H1 (Windows CI). H3 is now fully closed.

## Session 576 — Make the controller's tool accessors read-only

- **Follow-up to the session 575 review.** `DocumentController` now exposes only `const` tool
  references. `Viewport` can read preview, hover, prompt and snap state for drawing, status and
  the measurements box, but it cannot call a tool mutator through them; the compiler enforces
  this now.
- **Moved the remaining mutating calls into controller methods:** typed measurement preview and
  apply operations (arrays, bulge, angle, scale factors and handles, line, rectangle, circle,
  polygon, move, offset, fillet, joint, board, router, push/pull, text and side count), the
  joint wheel sizing reads, the dimension hover, the select face scope and the text label set.
- **Verified:** `cmake --build build` with no warnings; `cd build && ctest --output-on-failure`
  14/14 passed.
- **Still open:** H1 (Windows CI). Read-only overlay and status queries still go through the
  const tool accessors; measurement and wheel edits all go through controller methods.

## Session 575 — Finish H3: Viewport has no model or tool objects of its own

- **Removed the remaining tool and document reference members** from `Viewport`
  (`document_` and all 23 tool references). `Viewport` now holds only
  `wb::DocumentController& controller_`; every document and tool read or call goes through the
  controller (`controller_.document()`, `controller_.lineTool()`, and the action methods).
- **Moved the remaining input actions** to `DocumentController`: selection box, scale handle
  begin/preview, eraser stroke begin/extend, dimension edit begin, selection clicks and text,
  dimension and guide picks, select hover for the context menu, tool preparation and pending
  action / axis-lock queries, and the joint and scale query helpers.
- **Verified:** `cmake --build build` with no warnings; `cd build && ctest --output-on-failure`
  14/14 passed.
- **Remaining note:** `Viewport` still reads tool preview/prompt state through controller
  accessors to draw the overlay and status line, and typed measurement/wheel handling uses
  those accessors; no model edits bypass the controller. H1 is still open.

## Session 574 — Move drag, release, key and text dispatch into the controller (H3, further step)

- **`DocumentController` now handles** live drag modifiers (`dragModifiers`), press-drag-release
  shape commits (`finishDragDrawnTool`), scale handle and eraser stroke commits, dimension
  edit commit, and the text label helpers (`textLabelPosition`, `setTextLabel`,
  `clearTextPending`).
- **Tool key actions moved.** `ToolKey` in `src/tools/tool_kind.h` maps the viewport's keys to
  semantic actions; `keyPressTool` / `keyReleaseTool` handle Alt copy mode, Tab router face,
  M/Left/Right joint actions, bracket preset cycling and Line Shift direction lock, and return
  what signals and hover refresh the viewport needs.
- **`Viewport`** maps Qt keys to `ToolKey`, calls the controller, emits the result signals and
  refreshes the view.
- **Verified:** `cmake --build build` with no warnings; `cd build && ctest --output-on-failure`
  14/14 passed.
- **Still open:** H3 remains partial — typed measurement preview/submit, mouse-move previews
  (scale handle, eraser stroke, selection box) and tool-driven overlay reads still call tools
  directly from `Viewport`. H1 is still open.

## Session 573 — Move tool state and hover/click dispatch into the controller (H3, further step)

- **`ToolKind` moved** to `src/tools/tool_kind.h` so the UI-free controller can use it;
  `Viewport` keeps `Viewport::ToolKind` as an alias.
- **Tool option state moved** from `Viewport` to `DocumentController`: length rounding, stock
  length snap, board snapping, paint material, and the joint/router/board preset and
  dimension getters and setters. `Viewport` methods keep their signatures, delegate, and do
  the view refresh and signal emit.
- **Gesture dispatch moved for hover and click.** `DocumentController::hoverTool` runs the
  active tool's hover switch (Scale still gets the grid step). `DocumentController::clickTool`
  applies the modifier flags (Ctrl/Alt/Shift for Push/Pull, Tape Measure, Move, Rotate, Line)
  and returns a `ToolClickOutcome` with `changed` and `textNeedsEditor`. `Viewport` keeps the
  Move label drag, selection box, eraser stroke and scale handle around the call.
- **Verified:** `cmake --build build` with no warnings; `cd build && ctest --output-on-failure`
  14/14 passed.
- **Still open:** H3 remains partial — mouse drag and release, typed measurement/submit,
  text tool and key handling still call tools directly from `Viewport`. H1 is still open.

## Session 572 — Controller owns the document and tools (analysis H3, first step)

- **New `wb::DocumentController`** in `src/tools/document_controller.{h,cpp}` (UI-free,
  GPU-free): owns the `Document` and all 23 tool objects, and runs `resetTools`, `undo`,
  `redo`, `deleteSelection`, `copySelection`, `pasteClipboard`, selection replacement, text
  edits, smoothing, hide/unhide, drill/fill and unique-component edits.
- **`MainWindow` owns the controller** (`controller_`) and passes it to `Viewport`; all
  `viewport_->document()` calls in `MainWindow.cpp` now use `controller_->document()`.
- **`Viewport` references the controller's document and tools** instead of owning them. Its
  undo/redo/delete/copy/paste/selection and context-menu actions delegate to the controller,
  then rebuild the view. Remaining direct model edits in `Viewport.cpp` are only in the tool
  gesture handlers. Also fixed one sign-compare warning in the Drill context-menu check.
- **Verified:** `cmake --build build` with no warnings; `cd build && ctest --output-on-failure`
  14/14 passed.
- **Still open:** H3 is partial — `Viewport` still dispatches mouse and keyboard gestures into
  the tool state machines; that interaction layer is the next increment. H1 is still open.

## Session 571 — Split the tools into one file per tool (analysis H2)

- **`src/tools/tools.cpp` (10,479 lines) is gone.** Its 21 tool sections became one `.cpp` file
  each: `line_tool.cpp`, `rectangle_tool.cpp`, `select_tool.cpp`, `move_tool.cpp`,
  `mate_tool.cpp`, `eraser_tool.cpp`, `paint_tool.cpp`, `circle_tool.cpp`, `arc_tool.cpp`,
  `push_pull_tool.cpp`, `offset_tool.cpp`, `fillet_tool.cpp`, `router_tool.cpp`,
  `rotate_tool.cpp`, `scale_tool.cpp`, `tape_measure_tool.cpp`, `dimension_edit_tool.cpp`,
  `protractor_tool.cpp`, `text_tool.cpp`, `joint_tool.cpp` and `board_tool.cpp`.
- **Shared helpers.** The file-level helpers moved to `src/tools/tools_internal.h` in
  `wb::detail` as `inline` functions and constants; each tool file pulls them in with
  `using namespace detail;`. `tools_common.cpp` holds `pickLinkedInstanceAt`. Two helpers that
  other tools used were moved to the shared header: `kTwoPi` (from the circle section) and
  `pushPullRefusalText` (from the fillet section), with its two forward declarations removed.
- **Build and docs.** `CMakeLists.txt` lists the new source files. `docs/PROJECT_GUIDE.md`
  §7.8 now describes the per-file layout and the convention-based tool shape (still no base
  class). `docs/ROUTER_CORNERS.md` names `router_tool.cpp`.
- **Verified:** `cmake --build build` with no warnings; `cd build && ctest --output-on-failure`
  14/14 passed.
- **Broken:** nothing new. H1 and H3 are still open.

## Session 570 — Close the analysis low items, refuse bent fillet corners, trim per-add cost

- **Review of sessions 568–569.** Re-read the analysis fixes in `e481246` and the test split in
  `d7f462b`; full `ctest` passes 14/14 and no regressions were found. The two known open
  points were fixed here: the bent second fillet corner and the remaining per-add cost in M8.
- **L1 tolerances.** Added named constants in `src/kernel/types.h` (`kPlaneTolerance`,
  `kOrientationEpsilon`, `kParallelTolerance`) and replaced the raw `1e-7`, `1e-12`, `1e-9`
  and normal-parallel/plane `1e-6` literals across `src/kernel/*.cpp` with them (scratch
  plane checks now use `kRimPlanarTolerance`).
- **L13 push/pull guard.** `wallSweepsIntoNeighbour` in `src/kernel/mesh.cpp` now clips the
  swept segment against every boundary loop and tests the interval midpoints and endpoints
  instead of sampling four fixed fractions, so a thin neighbour cannot sit between samples.
- **L7/L8 cleanup.** Removed the 62 stray root `render_*.png` files, the probe `.cpp`/`.log`
  files in `build/`, and the extra `build-*` directories (about 6.4 GB down to the one `build`
  directory). Untracked `projects/*`, `screenshots/` were left alone.
- **L12 shared layout helpers.** Added `src/ui/LayoutShared.h` (colour mixing, piece colour,
  label ink, length parsing, editable/kerf combos, export path dialog) and `ReportPage` in
  `src/ui/PdfReportStyle.h`; `SheetLayoutWindow` and `StockLayoutWindow` now use them instead
  of repeated copies.
- **L14 Tracy default.** `WORKBENCH_TRACY` is now off by default in `CMakeLists.txt`; the
  profiler is opted into with `-DWORKBENCH_TRACY=ON` as documented in `docs/BUILDING.md`.
- **Bent fillet corner.** `Mesh::filletEdge` refuses a second fillet whose end-cap face is not
  perpendicular to the fillet edge (`FilletRefusal::RoundedCorner`), instead of leaving a
  non-planar corner. Re-enabled the planarity check in `Mesh::validate` with
  `kPlaneTolerance`; `kernel_test` covers the refusal.
- **M8 remaining per-add cost.** `Mesh::facesInBox` now scans cached per-face boxes (built on
  demand and invalidated with the face BVH) instead of rebuilding the BVH per query, and
  `Document` tracks undo stack bytes incrementally in `commitEdit`. `perf_test`: 600 faces
  added 271 ms (was ~470), 1,020 faces built 637 ms (was ~1,254), one face added to 1,020
  is 1.0 ms. Ceilings tightened to 1,200 ms and 2,500 ms.
- **Verified:** `cmake --build build`; `cd build && ctest --output-on-failure` 14/14 passed;
  `perf_test` above.
- **Broken:** H1 Windows CI is still blocked on the runner logs; no new breakage known.

## Session 569 — Finish M7: split the tool tests, cancel tests, fuzz coverage

- **`tools_test` split by tool family.** `tests/tools_test.cpp` (17,721 lines, 227 tests,
  one file) now holds only `main()`. The tests moved without changes into
  `tests/tools_test_draw.cpp`, `_pushpull.cpp`, `_eraser.cpp`, `_select.cpp`, `_move.cpp`,
  `_measure.cpp`, `_components.cpp`, `_joint.cpp`, `_board.cpp` and `_misc.cpp`, each with a
  `run...Tests()` entry point. `tests/tools_test_support.h` has the includes, the `check`
  macro (printing `file:line`) and the shared helpers; `g_failures` is one inline variable so
  all files count into the same total. `CMakeLists.txt` adds the new sources to the same
  `tools_test` executable, so the number of ctest checks stays at 14.
- **One cancel test per tool.** New `tests/tools_test_cancel.cpp` with 21 tests, one for
  every tool class: each starts a half-finished action, calls `cancel()`, and checks that the
  pending state is gone, the document revision did not move and nothing was added or changed.
  `MateTool` gained `void cancel() { activate(); }`; it was the only tool without one.
- **Fuzz coverage.** `tests/fuzz_test.cpp` has a second seeded loop
  (`runFractionalSeed`, 12 seeds x 80 steps) on fractional coordinates with tiny tolerance
  nudges, so corners land near edges and each other. It adds `offsetFace`, `filletEdge` and
  `routerEdge`, which had no randomized coverage. Mesh validity, render output and the full
  undo/redo topology round trip are checked at every step, as in the integer-grid loop.
- **Docs.** `docs/PROJECT_GUIDE.md` §5 lists the split tool-test files and the support
  header.
- **Verified.** `cmake --build build` clean; `tools_test` passes, `fuzz_test` passes in
  4.3 s with the new seeds, and full `ctest` passes 14/14. No UI was viewed.
- **State.** Committed on `dev` in the session 569 commit.

## Session 568 — Remaining small analysis items and M8 face-build scaling

- **Input validation (M9).** `document.cpp` has `finitePoint` and `hasVisibleText` helpers:
  `moveFaces`/`moveVertices` refuse a non-finite delta, `addText` refuses non-finite points
  and whitespace-only text, `setText` refuses blank text. `saveDocument` in
  `document_io.cpp` validates every vertex, loose edge, guide, dimension, point, text, group
  and component grain, instance transform and scene view for finite values, and refuses
  blank labels. `io_test::unloadableValuesAreRefused` covers it.
- **Undo documentation (M11).** `document.h` notes the six full-mesh-copy undo paths.
- **Rebuild rollback (L2).** `splitFaceByInnerLoop` and `extrudeFaceDetached` roll back the
  vertices and `nextFaceId_` they added when `rebuildFromLoops` fails (which itself leaves
  the mesh untouched before the delta is promoted to a full fallback).
- **Mesh validation (L3).** `Mesh::validate` now checks vertex half-edge back pointers and
  edge-slot consistency (`-1` slots skipped). Planarity is not checked: the second fillet
  corner cap is a real non-planar 8-gon face (deviation 0.024548 m), recorded in a comment.
- **Test output (M7 partial).** Every test file's `check` prints `(file:line)` through
  `checkFailed`. Splitting `tools_test`, per-tool cancel tests and extra fuzz coverage are
  still open.
- **Repo and CI hygiene.** `.gitignore` ignores only `/render_*.png` at the root (the docs
  image stays tracked). `Viewport` records `resourcesCreated_` and its destructor checks
  that instead of `ready_`. CI uses `actions/checkout@v7`, `actions/upload-artifact@v7` and
  `actions/download-artifact@v8`; `ilammy/msvc-dev-cmd@v1` stays because its latest release
  still uses the older runtime. Local orphan tags `v1.0.1` and `v1.0.2` were deleted.
  `docs/RELEASING.md` has a "Version scheme" section.
- **M8 face-build scaling.** Tracy on a probe (outside the repo) showed
  `Document::addFaceInternal` taking 13.1 s of 13.4 s for 1,494 adds, and after the first
  change `splitEdgeUnderPoint` was 2.65 s of 3.55 s (it scanned every vertex and every
  half-edge for each of the shape's four corners). Fixes:
  - `Mesh::vertexNear(point, tolerance)` uses the vertex spatial grid instead of a scan;
    `splitEdgeUnderPoint` uses it and rejects far edges by an expanded axis-aligned box
    before the exact segment distance.
  - `Mesh::facesInBox(boxMin, boxMax, visitor)` walks the face BVH for a box;
    `candidateFacesForPolygon` in `document.cpp` collects the faces whose box meets the
    polygon's box (in ascending face order). `containingFaceForPolygon`,
    `overlappingFaceForPolygon`, the `spanned` overlap loop, the enclosing-hole loop and
    `addFaceEnclosingCoplanarFaces` iterate those candidates instead of all faces.
  - `WB_PROFILE_SCOPE` zones added to `candidateFacesForPolygon`, `splitEdgeUnderPoint`,
    `fillLoopsBeside` and `commitEdit`.
  - `perf_test` ceilings tightened: 600 adds 10000 → 2500 ms, 1020 build 25000 → 6500 ms,
    one face added to 1020 500 → 50 ms. Measured: 600 adds 2723 → ~470 ms (5.8× faster),
    1020 build 7724 → ~1254 ms (6× faster). The remaining per-add cost is mostly the BVH
    rebuild after each mesh change (candidate lookup) and `commitEdit`.
  - `kernel_test::testVertexNearAndFacesInBox` checks the grid lookup, the split vertex,
    the box query and the early stop.
- **Verified.** `cmake --build build` clean; full `ctest` passes 14/14 in 19 s (the probe
  was run with Tracy and the instance was unloaded after). The UI was not viewed.
- **State.** Uncommitted on `dev`; probe files are in `/tmp`, not in the repo.

## Session 567 — Status cleanup and small analysis fixes

- **`docs/STATUS.md` split.** The session log grew past 18,000 lines, so sessions 2–536
  moved to `docs/STATUS_ARCHIVE.md` (internal, not published). `STATUS.md` now has a
  "Current state" block at the top plus sessions 537–567 (about 560 lines). `AGENTS.md`
  says to keep it short and archive old entries, and lists `STATUS_ARCHIVE.md` and
  `PROJECT_ANALYSIS.md` among the internal docs to untrack on `main`.
- **Stale docs (L4, L5, L6).** README no longer links to internal docs that do not exist
  on `main` (it has short build steps instead). `AGENTS.md` says fourteen checks and lists
  `cutting_test`. `docs/PROJECT_GUIDE.md` §5 has the current code layout and test list, and
  §7.8 describes the real tool convention (no `PointTool` base class yet).
- **Spanish coverage test (M4).** `language_test` now scans every `tr()` and
  `translate(context, …)` literal in `src/` (joining multi-line literals, skipping
  third-party code) and fails on a missing Spanish entry or a key that appears twice. It
  keeps a short allowlist for the product name, keyboard shortcuts, symbols and number-only
  templates. The test was checked by removing one entry (it failed) and restoring it.
- **Spanish table (`src/ui/SpanishText.cpp`).** Added 28 missing entries and removed the
  seven earlier duplicate keys (the later translation was the one in use). The three joint
  card names now say `Unión:` like the tool itself. The analysis's "99 of 754" was high:
  it counted fragments of strings split over several lines. With literals joined, 49 were
  missing: 28 needed a translation, 21 are on the allowlist.
- **Kernel casts (M1).** `triangulate.cpp` no longer casts edge line positions to `float`.
  `kernel_test` checks a box 1,000 km from the origin keeps exact double line coordinates.
- **Router-cut restore (M2).** `Mesh::copyWithoutIndices()` keeps `routerCuts_`, so a
  refused split's restore no longer empties them. `kernel_test` checks the copy keeps the
  records after a router cut.
- **Undo bookkeeping (M3).** `Document::commitEdit()` bumps the revision itself, and the 85
  `touch()` calls that followed `edit.commit()` were removed (an edit now moves the revision
  once, as `tools_test` expects). `addVertex` and the drag-move path keep their `touch()`.
  `widenPocketAt` now calls `mesh.clear()` before replacing the mesh, like its six siblings.
- **Atomic exports (M10).** New `src/io/atomic_file.h` holds the one-step `replaceFile`
  helper (moved from `document_io.cpp`). `exportDocumentFile` and `exportSkpFile` write to
  `<path>.tmp` and replace the target only when whole. `io_test` blocks the temp path for
  both and checks the old file stays in place.
- **Verified.** `cmake --build build` clean (existing warnings only); full `ctest` passes
  **14/14** in 28 s. The Spanish app was not viewed on screen.
- **State.** Uncommitted on `dev`; the untracked sample projects were left untouched.

## Session 566 — Whole-project analysis

- **Analysis document (`docs/PROJECT_ANALYSIS.md`).** Reviewed the whole project and recorded the
  findings, priorities and a suggested order of work there. It covers a code review of the kernel,
  tools and inference, the document model and file I/O, and the UI and rendering, plus the test
  setup, CI, documentation and repository hygiene.
- **Verified.** `cmake --build build` is up to date and `ctest` passes 14/14 in 27 s. Through the
  public GitHub API: the last 12 runs on `dev` failed, all at the `windows` job's `Test` step, and
  the `release` job waits on that job. The failing check could not be read without a GitHub
  login. A standalone probe kept outside the repository confirmed that undo restores the model
  after a rabbet that goes through `widenPocketAt`.
- **Found.** 99 of 754 interface strings have no Spanish entry and 7 keys carry two different
  translations. `docs/STATUS.md` is 18,065 lines and its file map, environment, open questions and
  remaining-scope sections are out of date. Edge line positions are cast to `float` in
  `triangulate.cpp`. A refused `splitFaceByPolygon` restores a mesh without its router-cut records.
- **Docs.** This status entry is the only other change. `docs/PROJECT_ANALYSIS.md` is internal and
  should be added to the untrack list used when merging `dev` into `main`.
- **No application code changed.**
- **State.** Uncommitted on `dev`; the untracked sample projects were left untouched.

## Session 565 — Plan multi-option linear stock

- **Roadmap (`docs/ROADMAP.md`).** Added item 34 and set it as the next implementation session:
  multiple named linear stock options with finite on-hand quantities, mixed-board planning,
  purchase recommendations, and board-level stock source/status in CSV and PDF exports.
- **Planner direction.** Prefer full placement, consume available inventory before recommending
  purchases, then reduce purchased material and unusable waste. Preserve per-board dimensions,
  material identity, kerf, rotations, and useful offcuts. Cost-based planning is deferred; the
  current single-stock flow remains the default one-option case.
- **Verification plan.** Roadmap item 34 lists planner, UI, export, inventory, and compatibility
  acceptance cases. No application code changed in this session.
- **State.** Documentation changes are uncommitted on `dev`.

## Session 564 — Redesign layout PDFs

- **Sheet Layout and Linear Stock PDFs** (`src/ui/SheetLayoutWindow.cpp`,
  `src/ui/StockLayoutWindow.cpp`). Added a shared report style with a Workbench header, consistent
  metadata, page numbering, summary metric cards, clearer table headers and alternating rows.
  Sheet and board diagrams now have more room below the report header. Long project titles are
  elided to stay within the page.
- **Scope.** Parts document PDF export was left out.
- **Verified.** `cmake --build build` passed. `git diff --check` passed. The `ui_test` PDF checks
  for sheet and linear stock completed without PDF failures, but the test exits nonzero on existing
  OpenGL 3.3 dependent 3D and Parts document export checks, which cannot run in this environment.
- **State.** PDF code committed as `9edc928`; this status entry is part of the current uncommitted
  documentation changes.

## Session 563 — Compare sheet nesting layouts

- **Sheet nesting (`src/model/nesting.{h,cpp}`).** The planner now compares five piece orderings
  and four placement scores for typical lists, with a smaller search for larger lists. It chooses
  the candidate using the fewest sheets, then the most placements, then the greatest sum of each
  used sheet's largest free rectangle. This improves reusable offcuts; gross area waste is still
  determined by sheet count and fixed piece area. Search effort scales down above 50 and 200
  copies.
- **Sheet summary and reports (`src/ui/SheetLayoutWindow.cpp`, `src/ui/PartsDocument.cpp`,
  `src/ui/SpanishText.cpp`).** The window, PDF and CSV report the total reusable offcut area,
  formatted in the project area unit.
- **Tests (`tests/parts_test.cpp`).** Added a four-square known optimum with kerf, plus in-bounds,
  non-overlap, and reusable-remnant checks.
- **Verified.** `cmake --build build`, `parts_test` and `language_test` passed. `ui_test` was
  attempted; its GL-dependent checks fail here because OpenGL 3.3 is unavailable. Its sheet
  report checks pass before the unrelated GL failures.
- **State.** Uncommitted on `dev`; pre-existing local files were left untouched.

## Session 562 — Pack linear cuts across the stock section

- **Linear stock planner (`src/model/cutting.{h,cpp}`).** The planner now packs rectangles into the
  stock cross-section as well as along stock length. Pieces with overlapping lengths can occupy
  separate section lanes; pieces that fit an existing lane can reuse it sequentially. A best-fit
  heuristic uses both stock width and thickness, allows a 90-degree cross-section rotation, and
  accounts for kerf along all cut directions. It can reduce the number of stock boards and reports
  waste by occupied stock volume when section dimensions are known.
- **Linear stock view and CSV (`src/ui/StockLayoutWindow.cpp`).** The drawing uses the planner's
  lane offsets. Beside the length view, an end-on cross-section shows the planned section cuts.
  CSV rows include each piece's width and thickness offsets and dimensions.
- **Docs.** Explained sequential and parallel cross-section lanes in the Linear stock guide.
- **Verified.** `cmake --build build` and `ctest --test-dir build -R '^cutting_test$'` passed.
  The overlap and known-optimum cases pass. `ui_test` was attempted but its GL-dependent checks
  fail here because OpenGL 3.3 is unavailable; `git diff --check` is clean.
- **State.** Uncommitted on `dev`; pre-existing local files were left untouched.

## Session 561 — Show unused stock width in the cut layout

- **Linear stock drawing (`src/ui/StockLayoutWindow.cpp`).** Placed pieces now occupy a
  proportional height in the stock strip based on their oriented width and the stock width.
  The unused cross-section remains visible around narrower pieces. Existing length placement,
  kerf and offcut display remain unchanged; the same drawing is used in the PDF.
- **Why.** The previous strip filled the full stock width for every piece, so a 40 × 40 mm part
  on 89 × 89 mm stock looked as wide as the stock even though it left material unused.
- **Docs.** Updated the Linear stock guide to describe the proportional width view.
- **Verified.** `git diff --check` is clean. Build and UI tests were not run.
- **State.** Uncommitted on `dev`; pre-existing local files were left untouched.

## Session 560 — Keep piece dimensions independent of linear stock

- **Linear stock (`src/ui/StockLayoutWindow.{h,cpp}`).** Selecting a lumber preset, choosing
  **Custom…**, editing the nominal width or thickness, or calling `setStockSection()` now changes
  only the stock section and fit calculation. Existing piece widths and thicknesses stay exactly
  as entered or imported from project parts. **Add piece** still starts with the current nominal
  stock section.
- **Why.** A stock preset describes material available for cutting; it must not rewrite the
  dimensions of parts in the cut list. For example, selecting 2×3 must preserve a 40 × 40 mm
  piece and report it as not fitting if the stock is too small.
- **Tests (`tests/ui_test.cpp`).** Updated the preset and Custom section checks to require piece
  dimensions to stay unchanged while stock fit results respond to the section.
- **Docs.** The linear stock guide now says that stock changes do not edit existing piece rows.
- **Verified.** `git diff --check` is clean. Build and UI tests were not run.
- **State.** Uncommitted on `dev`; pre-existing local files were left untouched.

## Session 559 — Piece rows follow a Custom stock section

- **Stock section tracking (`src/ui/StockLayoutWindow.{h,cpp}`).** The window now keeps the last
  nominal stock section in metres (`stockSectionWidth_`, `stockSectionThickness_`). When the
  user changes the nominal width or thickness in **Custom** mode, `applyStockSectionChange()`
  moves every piece row that carried the old stock section to the new one (the same way
  picking a preset does), then recomputes. Preset picks, `setStockSection()`, `setUnit()` and
  `loadSettings()` keep the stored section in sync.
- **Why.** After picking 4×4 the piece rows held 89 × 89 mm. Picking Custom and typing a smaller
  section left those rows at 89 × 89, so pieces that matched the stock section stopped fitting.
- **Tests (`tests/ui_test.cpp`).** Checks that a Custom width and thickness move the matching
  piece rows and the pieces still fit.
- **Verified.** Build clean; `ui_test` passes. A probe confirmed 4×4 → Custom → 100 × 100 mm
  and 90 × 90 mm keeps all 10 pieces placed. The window was not viewed on a display.
- **State.** Uncommitted on `dev` with the earlier layout changes.

## Session 558 — Linear stock list is read-only and Custom keeps its place

- **Stock list (`src/ui/StockLayoutWindow.{h,cpp}`).** The **Stock** combo box is no longer
  editable: the user picks a lumber preset or **Custom…** and cannot type into it. Picking
  **Custom…** keeps the nominal width and thickness (the combo shows `Custom…` instead of going
  blank) and the plan packs pieces with the typed section. Changing width or thickness on a
  preset still switches the stock to **Custom…**. `stockMaterial()` returns the preset name only,
  so the Custom entry has no preset name beside the stock length. Saved settings store an empty
  name for Custom and a new window restores the Custom entry; an old typed name falls back to
  Custom.
- **Tooltip, Spanish and guide.** Updated the stock tooltip, its Spanish entry and the Linear
  stock paragraph in `docs/USER_GUIDE.md` to match the read-only list.
- **Tests (`tests/ui_test.cpp`).** Checks the combo is read-only, `setEditText` is refused,
  Custom stays `Custom…` with its section, a Custom stock with a typed section still packs the
  pieces, and the saved Custom state restores.
- **Verified.** Build clean; `ui_test` passes and `language_test` passes. The window was not
  viewed on a display.
- **State.** Uncommitted on `dev` with the earlier layout changes.

## Session 557 — Layout stock switches to Custom and layout settings persist

- **Linear stock preset becomes Custom (`src/ui/StockLayoutWindow.{h,cpp}`).** When a preset stock
  is selected and the user changes the nominal width or thickness (or `setStockSection()` changes
  them), the stock name switches to `Custom…`. Programmatic preset picks do not trigger this.
- **Saved layout settings.** Both tabs now store their fields in QSettings under `layout/stock/`
  (name, length, on hand, width, thickness, kerf) and `layout/sheet/` (width, length, thickness,
  kerf), in metres, and load them when the window is built. This keeps the setup between sessions.
- **Verified.** Build clean; `ui_test` passes, including new checks for the Custom switch and for
  a new window restoring saved stock settings.

## Session 556 — Bigger cut list table in layout PDFs

- **Both layout PDFs (`writeStockPlanPdf`, `writeSheetLayoutPdf`).** The cut list table now uses
  its own 12 px font, 26 px header row and 28 px body rows (was 9 px text, 20 px header, 18 px
  rows). The colour swatch is 14 px. A table page holds at most 15 rows, so the list stays short
  per page and reads more easily.
- **Verified.** Build clean; `ui_test` and `cutting_test` pass. The generated PDF pages were not
  inspected by hand.

## Session 555 — Cut list table in layout PDFs

- **Linear stock PDF (`writeStockPlanPdf`, `src/ui/StockLayoutWindow.cpp`).** Added a cut list
  page (more pages if the list runs long) before the board pages. Columns: colour swatch and ID,
  Piece, Length, Width, Thickness, Qty, Boards. A piece with no placed copy shows **Not fitting**
  in warning colour. The page header repeats stock, section, kerf, boards needed, in stock, to
  buy and waste. Piece labels on the board drawing now carry the same `#ID` prefix.
- **Sheet layout PDF (`writeSheetLayoutPdf`, `src/ui/SheetLayoutWindow.cpp`).** Added the same cut
  list page with ID, Piece, Length, Width, Qty and Sheets, plus sheet size, kerf, sheets needed
  and waste in the header. Piece labels on the sheet drawing also carry `#ID`.
- **Spanish (`src/ui/SpanishText.cpp`).** Added entries for the cut list heading, `Stock: %1`,
  `Boards needed: %1`, `Sheets`, `Sheet: %1 × %2  ·  Kerf %3` and `Not fitting`.
- **Verified.** Build clean; `language_test`, `parts_test`, `cutting_test` and `ui_test` pass. The
  generated PDF pages were not inspected by hand.
- **State.** Committed on `dev` together with the layout field/unit changes from Sessions 552–554.

## Session 554 — Layout fields: unit label outside the field

- **Sheet layout (`src/ui/SheetLayoutWindow.cpp`).** Removed the ` mm` suffix from the Width and
  Length spin boxes and from the Thickness and Kerf combo boxes. The unit now sits in a small
  label beside each field and follows the project unit.
- **Linear stock (`src/ui/StockLayoutWindow.cpp`).** Removed the suffix from Stock length,
  Nominal width and Nominal thickness spin boxes and from the Kerf combo; unit labels sit beside
  them and update with the unit.
- **Kerf combo (`src/ui/Kerf.{h,cpp}`).** `fillKerfCombo()` gained a `withUnit` flag (default
  true); both layout tabs pass false so the values are numbers only while reports and the
  sheet-report dialog keep the unit text.
- **Field spacing.** Each label, field and unit now sits in its own small group (4 px between
  field and unit) and groups are 14 px apart, so a unit label no longer crowds the next field's
  label (for example `mm` before `On hand:`). The thickness and kerf combos in both tabs are
  narrower (64 px minimum instead of 96), and **On hand** is 48 to 60 px wide.
- **Tests.** `ui_test` expectations for the layout thickness and kerf texts now read `18`, `3.2`
  and `4.4`. Build clean; `language_test`, `parts_test`, `cutting_test` and `ui_test` pass. The
  fields were not viewed on a display.
- **State.** Uncommitted on `dev`.

## Session 553 — Sheet layout: parts thicker than the sheet do not fit

- **Model (`src/model/nesting.{h,cpp}`).** `SheetItem` gained a `thickness` field (metres,
  zero means unconstrained) and `sheetItemsFromParts()` fills it from the part. `packSheets()`
  took an optional `sheetThickness` (default 0, so old callers keep their behavior); when it is
  positive, a piece with a known thickness thicker than the sheet goes to `unplaced`.
- **Sheet layout (`src/ui/SheetLayoutWindow.cpp`).** `packedLayout()`, `recompute()`, the CSV
  report and the PDF layout now pass the window's **Thickness** field (default 18 mm), so a
  40 mm part on an 18 mm sheet appears under **Not fitting** instead of being packed. Changing
  the sheet thickness makes it fit again.
- **Reports (`src/ui/PartsDocument.{h,cpp}`).** `SheetReportSettings` gained `sheetThickness`
  (default 0) and the report passes it to `packSheets()`.
- **From project (`SheetLayoutWindow::useProjectParts`).** Parts thicker than the current
  sheet thickness are now skipped, so they do not enter the sheet piece list at all. When no
  project part fits, the status says `No board parts fit the sheet thickness.` The linear
  stock tab still receives them.
- **Verified.** Build clean; `parts_test`, `language_test`, `cutting_test` and `ui_test` pass.
  `ui_test` covers a 40 mm part kept out of an 18 mm sheet list.
- **State.** Uncommitted on `dev`; the earlier linear stock changes and the pre-existing local
  files are left as they were.

## Session 552 — Linear stock: stacked boards, clearer extras and waste indicator

- **Piece labels (`drawStockPlan`, `src/ui/StockLayoutWindow.cpp`).** Each piece on the strip now
  shows only its name inside; the length is shown once, on the dimension line below. Applies to
  the 2D canvas and the PDF layout.
- **All boards visible (`StockCanvas`).** Boards no longer need the hidden picker: the canvas
  draws every board stacked top to bottom, one band per board, inside a scroll area with 160 px
  minimum height per board. The picker widget stays in code (hidden) so existing wiring holds.
- **More stock needed (`recompute`).** The warning now starts with a count line,
  `Need N more board(s): <material>`, followed by the existing per-board piece lines.
- **Waste indicator.** Offcuts are drawn with a hatched warning fill and labelled
  `Offcut: <length> · Waste <percent> %`. A thin `WasteBar` under the summary shows the used
  share of the stock against the waste share overall.
- **Spanish.** Added entries for the new offcut/waste label, need-more-board count and waste-bar
  tooltip in `SpanishText.cpp`.
- **Verified.** Build clean; `language_test`, `cutting_test` and `ui_test` pass. The new stacked
  layout and waste bar were not inspected by hand on a display (covered by offscreen render).
- **State.** Uncommitted on `dev`; the pre-existing `.gitignore` edit and local sample projects
  were left alone.

## Session 551 — Subtler positive confirmation button

- **Recent-project confirmation (`src/ui/StartWindow.cpp`).** The **Yes** button is now a quiet
  outlined green action on the normal control surface (green text and border, ordinary hover and
  pressed fills) instead of a filled green button, matching the negative **Cancel** treatment.
- **Theme roles (`src/ui/AppStyle.{h,cpp}`).** Removed the unused `successHover` and
  `successPressed` roles and tokens; `success` remains the single positive colour.
- **Verified.** Build clean; full `ctest` passes **14/14**. Re-rendered the dialog on the display
  in light and dark themes.
- **State.** Committed and pushed to `origin/dev` with the recent-project confirmation change.

## Session 550 — Text-only positive/negative recent-project confirmations

- **Confirmation dialog (`src/ui/StartWindow.cpp`).** Removing a recent project or deleting
  recent file(s) now uses one confirmation helper instead of `QMessageBox::question`'s standard
  buttons. The platform theme's Yes/Cancel icons are cleared, and the buttons carry semantic
  colour instead: **Yes** is the filled green positive action and **Cancel** is the red outlined
  negative action. Applies to single and bulk remove/delete confirmations; labels still translate.
- **Theme roles (`src/ui/AppStyle.{h,cpp}`).** Added `success`, `successHover` and
  `successPressed` to `UiColors`, the named palettes and the `@success*` stylesheet tokens so the
  positive action has light- and dark-theme greens.
- **Spanish.** Added `Yes` → `Sí` to `SpanishText.cpp` for the new confirmation label.
- **Tests.** `ui_test` checks that the recent confirmation buttons are Yes and Cancel, carry no
  icons, and have the positive/negative object names. Build clean; full `ctest` passes
  **14/14**. Rendered the dialog on the display in light, dark and forest themes to confirm the
  iconless green Yes and red Cancel.
- **State.** Uncommitted on `dev`; the pre-existing local sample projects and `.gitignore` edit
  were left alone.
