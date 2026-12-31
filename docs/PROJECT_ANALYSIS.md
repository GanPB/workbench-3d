# Workbench 3D — Project Analysis

**Date:** 2026-12-31
**Analysed:** commit `135afb2` on `dev` (in sync with `origin/dev`)
**Method:** reading the code and docs, building, running the full test suite, querying the public
GitHub API, and compiling one standalone probe against the built libraries. No application code
was changed.

Each finding says how it was established: *measured* (built, run or counted by script), *read*
(confirmed by reading the cited code), or *review* (reported by a code review pass and not
re-checked line by line).

---

## 1. Verdict

The project is in good working order: the build is current, all 14 checks pass locally in 27 s, the
layering rules hold, and the kernel and undo design are careful work.

The real risks are around the geometry, not in it:

1. **Releases are blocked.** The Windows CI job fails on every push, and the release job waits for
   it, so tagging a release would publish nothing.
2. **Two files have grown past the point where they are easy to change.** `tools.cpp` is 10,479
   lines holding all 21 tools; `Viewport.cpp` is 5,646 lines and owns the document rather than just
   drawing it.
3. **The feedback loop is getting expensive.** `docs/STATUS.md` is 18,065 lines (1.2 MB), the main
   test file is 17,722 lines, and about 13% of interface strings have no Spanish translation.

---

## 2. What the project is

A native desktop 3D sketching tool in the spirit of SketchUp's core loop (draw → split → push/pull →
assemble), written in C++20 with Qt 6 Widgets and OpenGL 3.3. It is not a SketchUp clone and not
parametric CAD: faces are planar, and geometry is edited directly with "sticky" behaviour (a line
drawn across a face splits it; erasing an interior edge merges faces back).

It is growing toward woodworking: stock boards, joints (rabbet, groove, dado, half lap, dovetail,
box joint, mortise and tenon), router-bit profiles, and cut-list reports with sheet nesting and
linear stock planning.

| Path | Role | Size |
|---|---|---|
| `src/kernel/` | Half-edge mesh: split, extrude, heal, validate | ~11.1k lines |
| `src/model/` | Document, undo, groups/components, parts, nesting, cutting | ~10.9k lines |
| `src/tools/` | 21 tools (draw, modify, joints, measure) | ~12.3k lines |
| `src/infer/` | Snapping engine and board snapping | ~3.9k lines |
| `src/render/` | Viewport, mesh renderer, grid, overlays | ~8.9k lines |
| `src/ui/` | Main window, panels, layouts window, reports | ~17k lines |
| `src/io/` | `.wb` format, STL/OBJ export, `.skp` import/export | ~3.4k lines |
| `src/io/third_party/` | Vendored OpenSKP and miniz | ~34k lines |
| `tests/` | 14 checks | ~33.8k lines |

Own application code, excluding third-party code: **71,512 lines**.

---

## 3. Verified status

| Area | State | How established |
|---|---|---|
| Branch | `dev`, no uncommitted tracked changes, in sync with `origin/dev` | `git status` |
| Untracked files | 7 files in `projects/` (`01.wb`–`06.wb`, one PDF) | `git status` |
| Build | Up to date (Debug, with the Tracy profiler) | `cmake --build build`: "no work to do" |
| Tests | **14 of 14 pass**, 27 s total | `ctest` |
| GitHub CI | **Red.** The last 12 runs on `dev` all failed | GitHub API, runs 185–198 |
| Which CI job fails | Only `windows`, at its `Test` step; `linux`, `linux-release` and `sanitizers` pass | GitHub API, jobs of runs 196–198 |
| Releases published | `v0.1.0` (15 Dec) and `v0.2.0` (28 Dec), each with Linux and Windows packages and checksums | GitHub API |
| Project version | `0.2.0` in `CMakeLists.txt` | read |
| `main` vs `dev` | `dev` is 36 commits ahead; `main` has 6 commits of its own (merges and two direct edits) | `git rev-list` |

Test times: `perf_test` 11.4 s, `render_smoke` 3.4 s, `ui_test` 2.8 s, everything else under 2 s.

### Performance figures (`perf_test`, Debug build)

| Measurement | Time | Ceiling |
|---|---|---|
| 600 faces added one at a time through the document | 2,723 ms | 10,000 ms |
| The same 600 quads welded with no document | 8 ms | 500 ms |
| 1,020 faces built one at a time | 7,724 ms | 25,000 ms |
| One face added to a 1,020-face model | 5.7 ms | 500 ms |
| One pick over 1,020 faces | 0.1 ms | 25 ms |
| One push/pull on 1,020 faces | 7.6 ms | 800 ms |
| One undo step on 1,020 faces | 2.5 ms | 400 ms |
| 100 linked-placement picks among 400 copies | 518 ms | 2,000 ms |

The two bulk rows matter. Adding 1.7 times as many faces took 2.8 times as long, so per-face
document adds grow faster than linearly. The test's own output says where the time goes: "the
document run spends 100% of its time beyond the bare mesh (overlap search and edit bookkeeping)".
Individual operations on a 1,000-face model are fast, so this only affects building large models
one face at a time. See M8.

### Milestones

M1 (shell), M2 (kernel), M3 (draw), M4 (push/pull), M5 (move), M6 (document) are all marked done in
`docs/PROJECT_GUIDE.md`. Work since then has been woodworking features, layout reports and polish.

---

## 4. What is good

**The architecture rules hold.** There is no Qt or GL include anywhere in `src/kernel`, `src/model`,
`src/tools`, `src/infer` or `src/units` (measured by grep). `src/tools` and `src/infer` contain no
`snprintf`, `to_string` or `%f` on lengths; every readout goes through `wb::formatLength` and every
typed length through `wb::parseLength` (review).

**The kernel is carefully built.** Faces, edges and vertices carry stable ids that survive splits
and merges, so selection and material follow the geometry. Rebuilds happen in a scratch mesh that
is swapped in only on success, so a failed edit leaves the model untouched. Every refusal returns
a typed reason (`PushPullRefusal`, `FilletRefusal`, `RouterRefusal`, `JointPatternRefusal`) that
the tools turn into a status-bar message instead of a silent failure. Loop walks are bounded.
Comments explain the bug each guard prevents (review).

**Undo is a real per-command delta.** Simple moves record only the entities they touch; large
rebuilds fall back to a whole-mesh snapshot. `ScopedEdit` rolls back automatically on an early
return (review).

**Saving is safe.** The file is written to `<name>.tmp`, the stream is checked, and only then is it
renamed over the target (`src/io/document_io.cpp:949`). A failed save cannot truncate the existing
file, and a test covers a blocked temp path.

**The file format is documented and backward compatible.** `src/io/document_io.cpp:25-50` records
every version from 1 to 22 and what each added. Unknown entries are refused rather than dropped,
and every numeric field is checked for truncation (review).

**The inference engine is genuinely stateless.** It has no static or global mutable state, works
in pixel space with a single precedence ladder, and the caller sets only a handful of behaviour
flags (review).

**Tests are broad and include the right kinds.** `kernel_test` has 589 checks including
watertightness and volume; `tools_test` has 3,951 checks across 227 test functions. There is a
seeded random-sequence fuzz test that validates the mesh after every step, and CI runs the whole
suite under the address and undefined-behaviour sanitizers (measured, read).

**The code is tidy.** There are no `TODO`, `FIXME` or `HACK` markers in the project's own code, no
`#if 0` blocks, no `using namespace` in headers, and no raw `new[]` (measured).

**CI is well designed apart from the failure.** Four jobs (Debug, Release, sanitizers, Windows),
a 180 s timeout on every check, screenshots kept as artifacts, and a release check that the tag
matches the project version (read).

**The documentation is unusually thorough.** `AGENTS.md` states the rules, and the project guide
records each decision and its cost.

---

## 5. What needs fixing

### High

**H1. The Windows CI job fails on every push, and it blocks releases.**

- *Measured:* runs 185–198 on `dev` all concluded `failure`. In runs 196–198 the `windows` job
  fails at its `Test` step and the other three test jobs pass.
- The roadmap (item 33) says the failure began with `19f987d` on 29 December, a docs-only commit
  whose parent passed.
- *Read:* `.github/workflows/ci.yml:413` has `needs: [linux, windows, installer, linux-package]`
  on the `release` job. While `windows` is red, pushing a tag builds nothing and publishes nothing.
- The failing check's name is unknown. The job log returns HTTP 403 without a GitHub login.
- Because a docs-only commit flipped the result, the cause is more likely the runner environment
  (image, Qt or PowerShell update, or timing) than a code regression. That is a hypothesis.
- **Fix:** run `gh run view 53007724607 --log-failed` with a logged-in `gh`, find the failing
  check, and fix the cause. Do not skip the check to get green.

**H2. `src/tools/tools.cpp` is one 10,479-line file holding all 21 tools, with no shared base class.**

- *Read:* there is no `PointTool` class in the source, and no `onPoint`, `onPreview` or `onCommit`
  method. `docs/PROJECT_GUIDE.md` §7.8 describes exactly that base class as the design.
- *Review:* the file holds about 1,000 lines of file-local helpers, then the tools. `JointTool`
  alone is about 2,580 lines (roughly lines 7713–10292) with about 60 member variables. Its
  `patternAt` is about 694 lines and `detectPrimaryCut` about 497.
- Each tool repeats the same interface by convention: `activate`, `cancel`, `hover`, `click`,
  `previewLines`, `prompt`, and an apply/preview pair for typed values. The drag-baseline pair
  (`hasScreen_`, `lastScreen_`) is declared in six tools.
- The behaviour is correct: every tool takes an `InferQuery` and calls `infer()`, so the
  single point-acquisition rule is met in practice. The structure the docs describe does not exist.
- **Fix:** split into one file per tool with the helpers in a shared internal header. Start with
  `JointTool`. Then either introduce the base class or correct §7.8 to describe what the code does.

**H3. `Viewport` is not a dumb renderer.**

- *Read:* `src/render/Viewport.h:516` declares `wb::Document document_;`, so the viewport owns the
  model. `Viewport.cpp` calls mutating document methods at 13 places, including
  `document_.undo()` (line 2333), `document_.redo()` (2433), `document_.deleteSelection()` (2368)
  and `document_.pasteClipboard()` (2413).
- This contradicts `AGENTS.md` rule 9 ("Keep `src/render` a dumb consumer … it never mutates the
  model") and the layering diagram in the project guide.
- *Measured:* `Viewport.h` declares about 93 data members (the review counted about 113),
  including 22 tool objects. `Viewport::paintGL` runs about 745 lines (412–1157) and
  `updateOverlay` about 409 lines.
- *Review:* `hoverTool` rebuilds the model when the revision has moved, with the comment "A tool can
  move the model while hovering".
- **Fix:** move the document, the tool objects and the undo/clipboard actions into a controller
  owned by `MainWindow`, and leave `Viewport` with the camera, the renderer and input forwarding.
  This can be done incrementally, one group of methods at a time.

### Medium

**M1. Edge line positions are narrowed to `float` inside the kernel.**

- *Read:* `src/kernel/triangulate.cpp:650-652` inserts edge endpoints as
  `static_cast<float>(from.x)` into `RenderMesh::linePositions`, which is a `std::vector<double>`.
  Triangle positions in the same function stay `double` (lines 603–605).
- `MeshRenderer.cpp:835-840` then subtracts a reference point from those values in `double`, which
  the cast has already defeated.
- This breaks rule 2 ("kernel math is `f64`"). The visible effect is tiny for furniture-scale models
  and grows with distance from the reference point.
- **Fix:** remove the four casts. One-line change; add a check to `kernel_test` with coordinates far
  from the origin.

**M2. A refused split drops the router-cut records.**

- *Read:* `Mesh::copyWithoutIndices()` (`src/kernel/mesh.cpp:241-254`) copies vertices, half-edges,
  faces, id counters, colours, finishes and smoothed edges, but not `routerCuts_`.
- `splitFaceByPolygon` saves a backup with that function (line 2532) and `restore()` does
  `*this = std::move(backup)`. `rebuildDerivedIndices()` does not rebuild `routerCuts_`.
- The restore runs when the rebuilt mesh fails `validate()` (2648), would add free edges (2660),
  or produces overlapping faces (2714).
- After any such refused split, `routerCuts()` is empty. The router uses those records for corner
  handling (`mesh.cpp:4050`, `4372`), so later router cuts near earlier ones lose their context.
- This is certain if the restore path runs. I did not construct an input that triggers it.
- **Fix:** add `copy.routerCuts_ = routerCuts_;` to `copyWithoutIndices`, and add a kernel test that
  makes a router cut, forces a refused split, and checks the record count.

**M3. Undo correctness depends on hand-maintained bookkeeping.**

- *Read:* `Document::commitEdit` (`document.cpp:6488`) does not increment the document revision.
  Instead there are 88 hand-written `touch()` calls across 87 edit scopes.
- *Review:* tools decide whether the last command is "their own" by comparing
  `document_.revision()` with a saved `lastRevision_` before calling `document_.undo()`
  (`tools.cpp` lines 1912, 5306, 5533). A new document method that forgets `touch()` would let a
  tool undo a different command.
- One whole-mesh replacement site differs from the other six. `widenPocketAt`
  (`document.cpp:3023-3026`) does `Mesh scratch = mesh; … mesh = std::move(scratch);` without the
  `mesh_.clear()` that the six other sites call first (`document.cpp` lines 1404, 4425, 4529, 4671,
  4794, 5184). `Mesh::clear()` is what promotes the delta to a full snapshot.
- I tested that path. A standalone probe (kept outside the repository, in `/tmp/opencode`) drew a
  board, cut a first rabbet, cut a second rabbet that butts against the first (the path that
  reaches `widenPocketAt`), then undid. Every vertex position, the volume and the face count were
  restored exactly, and the mesh validated. **Undo works on that path.** The site is still
  inconsistent with its six siblings and depends on an earlier step having promoted the delta.
- **Fix:** bump the revision inside `commitEdit` so `touch()` cannot be forgotten, and add
  `mesh_.clear()` at the `widenPocketAt` site to match the others.

**M4. The Spanish translation has gaps and conflicts, and nothing checks it.**

- *Measured by script:* the table in `src/ui/SpanishText.cpp` has 889 entries. The source passes 754
  distinct literal strings through `tr()` or `translate()`. **99 of them (13.1%) have no Spanish
  entry**, so they show in English. Some are symbols that need no translation (`2D`, `3D`,
  `Ctrl+0`), but most are sentences.
- Examples: `Viewport.cpp:3650` `tr("Move over a board face first.")`,
  `MainWindow.cpp:748` `tr("Write the model out as STL or OBJ.")`, `MainWindow.cpp:3449`
  `tr("Export Model")`. Missing entries are concentrated in `MainWindow.cpp` (27),
  `PreferencesDialog.cpp` (24), `SheetLayoutWindow.cpp` (10) and `StockLayoutWindow.cpp` (9).
- *Measured:* 7 keys appear twice with **different** Spanish translations. `QHash::insert` keeps
  the last one, so the earlier is dead:
  `Joints` → "Ensambles" (`SpanishText.cpp:555`) and "Uniones" (`:1495`);
  `Board stock` → "Tablas" (`:557`) and "Medidas de tabla" (`:1593`); also `Half lap`, `Move`,
  `Orbit`, `Router bit`, `Select`.
- *Review:* `language_test` checks a handful of fixed strings only, so missing and duplicate
  entries accumulate silently. PDF headings and all CSV report text are English literals that
  bypass the table (`PartsDocument.cpp:881`, `:941`, `:1011`, `:1056`).
- **Fix:** add a test that extracts every `tr()` literal from the source and fails on a missing or
  duplicate entry (a Python or CMake step can generate the list). Then fill the 99 gaps and resolve
  the 7 duplicates.

**M5. `docs/STATUS.md` no longer works as a status document.**

- *Measured:* 18,065 lines, 1,235,877 bytes, 561 session entries. It is the second largest tracked
  file after a sample `.skp`.
- `AGENTS.md` calls it the way "the next session picks up context". At this size it cannot be read
  in one pass; the first 700 lines reach back only to session 510.
- Sections meant to be current sit at the bottom under about 16,000 lines of newer entries, and
  they contradict the present state (*read*):
  - **File map** (line 17909) says the toolbar has "Line/Rectangle live, rest planned", that
    `src/io/` is "not yet present", and that the build has "six test executables". There are 14
    checks, and `src/io/` has existed since M6.
  - **Environment** (line 16472) says the machine has "no X server / no Xvfb" and that
    `render_smoke` cannot run. It passes here.
  - **Open questions** (line 18057) lists fractional inches as open. They landed in session 543.
  - **Next up — the remaining scope** (line 18041) lists M4-era work.
- **Fix:** keep a short "Current state" section at the top (at most a page: branch state, last
  release, what is broken, what is next). Move the session log to a separate archive file, or keep
  only the last 30 sessions in `STATUS.md`. Delete or rewrite the four stale sections.

**M6. Version numbers went backwards.**

- *Measured:* tags in date order are `v1.0.0`, `v1.0.1`, `v1.0.2` (3–4 Dec), `v1.1.0`, `v1.1.1`
  (14 Dec), then `v0.1.0` (15 Dec) and `v0.2.0` (28 Dec). The project version is `0.2.0`.
- Only `v0.1.0` and `v0.2.0` have published releases. `v1.0.1` and `v1.0.2` point at merge commits
  that are on neither `dev` nor `main`.
- `docs/RELEASING.md` requires the tag to match the project version, and CI enforces it. Anyone who
  installed a 1.x build would see 0.2.0 as a downgrade.
- **Fix:** decide the scheme and record it in `docs/RELEASING.md`. If 0.x is the honest state, delete
  the orphan `v1.0.1` and `v1.0.2` tags and note the renumbering in the release notes.

**M7. The test code is hard to work with.**

- *Measured:* `tests/tools_test.cpp` is 17,722 lines in one file with 3,951 checks and no test
  framework. `ui_test.cpp` is 5,016 lines.
- *Read:* every test file has its own `check(bool, const std::string& what)` helper. It prints the
  message only. No test file uses `__FILE__` or `__LINE__`, so a failure in a 17,000-line file gives
  a sentence but no location.
- *Review:* only 4 `cancel()` calls exist across 227 test functions, covering `LineTool` and
  `PushPullTool`. The other 19 tools have no cancel test.
- *Review:* the fuzz test draws on an integer grid, so it does not exercise floating-point edge
  cases, and it does not cover fillet, router or offset.
- **Fix:** in the short term, make `check` a macro that records file and line, and split
  `tools_test.cpp` by tool. In the longer term, adopt `doctest` or `Catch2` (the project guide
  already anticipates this). Add one cancel test per tool.

**M8. Building a model face by face scales worse than linearly.**

- *Measured:* see the table in section 3. 600 faces take 2.7 s; 1,020 faces take 7.7 s.
- *Review:* likely causes in `src/kernel/mesh.cpp`: `insertVertexOnEdge` (line 1034) rebuilds the
  whole mesh to add one vertex, and `splitFaceByPolygon` calls it once per stitch (2638–2644).
  `inOtherCoplanarFace` (2413) scans every face, with allocations, for every cell probe.
- **Fix:** profile a 1,000-face build with Tracy (already built in) and fix the first hot spot.
  Then tighten the ceilings in `perf_test`, which are currently three to nine times the measured
  figures.

**M9. Two ways to save a file that cannot be reopened.**

- *Read:* the `.wb` writer checks only the stream state (`document_io.cpp:386`). It does not check
  that the numbers it writes are finite. A non-finite coordinate would be written as `nan`, and
  `parsePoint` (line 84) refuses it on load. The save reports success and replaces the good file
  with an unreadable one.
- *Review:* `Document::moveFaces` and `moveVertices` (`document.cpp:3534-3547`) accept a NaN
  offset. No interface path that produces one was found.
- *Read:* `Document::addText` (`document.cpp:3939`) rejects only an empty string. The reader trims
  the text and then rejects it if empty (`document_io.cpp:550-551`). A whitespace-only label
  therefore saves a file that fails to load.
- *Read:* the `.skp` importer passes label text through without trimming
  (`import_skp.cpp:996-1008`). Group, component and scene names have the same mismatch.
- **Fix:* reject non-finite values and whitespace-only text when they enter the document, and have
  the writer refuse to write them. Add a round-trip test for each case.

**M10. Exports are written in place.**

- *Read:* `exportDocumentFile` (`src/io/export_mesh.cpp:122`) opens the target with
  `std::ios::trunc`. If the export fails halfway, a partial file replaces whatever was there.
- *Review:* `exportSkpFile` (`export_skp.cpp:443`) does the same through OpenSKP's `save`.
- The `.wb` save already does this right. **Fix:** give exports the same write-to-temp-then-rename
  path.

**M11. Six undo steps each store a full copy of the mesh.**

- *Read:* `makeComponentInstanceUnique`, `copyFaces`, `arrayFaces`, `arrayFacesRotated`,
  `copyFacesRotated` and `pasteClipboard` copy the whole mesh and then clear it, which forces the
  full-snapshot undo entry (`document.cpp` lines 1363–1405, 4386–4842, 5128–5185).
- This is correct, but it works against the delta design, and the 256 MB history cap then drops
  older steps sooner on large models.
- *Review:* the cap's size estimate also ignores the heap memory behind names, group membership and
  the selection lists.
- **Fix:** lower priority. Record these copies in a comment as a deliberate trade, or extend the
  journal to cover them.

### Low

| # | Finding | Evidence |
|---|---|---|
| L1 | Tolerances are hard-coded and inconsistent across the kernel: planarity uses `1e-7`, `1e-5`, `1e-6` and `kWeldTolerance` in different places; some area values are compared against `1e-12`. Fine at millimetre scale, fragile much smaller. | review |
| L2 | A failed operation can leave orphan vertices. `splitFaceByInnerLoop` rolls back on its own guard paths but not when `rebuildFromLoops` fails (`mesh.cpp:1618`); `extrudeFaceDetached` has the same gap (`6467`). Orphans affect `bounds()` until the next rebuild prunes them. | review |
| L3 | `Mesh::validate` checks half-edge indices, links, twins and loop closure, but not vertex back-pointers, the edge-slot index, or face planarity. | review |
| L4 | The public README links to `docs/BUILDING.md`, `docs/WINDOWS.md`, `docs/ROADMAP.md` and `docs/CODE_SIGNING.md`. None of these are tracked on `main`, so all four links are dead on GitHub. | measured |
| L5 | `AGENTS.md` says `ctest` "runs thirteen checks" and omits `cutting_test`. There are 14. | measured |
| L6 | The code layout in `docs/PROJECT_GUIDE.md` §5 is out of date: it omits `src/model/parts`, `nesting`, `cutting`, the `.skp` importer and exporter, `third_party` and `src/profile`, and it lists six test files where there are 14. The older file map at the bottom of `docs/STATUS.md` (line 17909) also names `src/render/Camera`, which now lives at `src/model/camera`. | read |
| L7 | Eight build directories take about 6.4 GB in total (`build` 2.9 GB, `build-asan` 2.3 GB). `build/` also holds roughly 40 hand-written probe `.cpp` files and logs that are not tracked anywhere. | measured |
| L8 | 62 stray `render_*.png` files sit in the repository root. They are ignored, so they are invisible to `git status` and never cleaned. | measured |
| L9 | `.gitignore` ignores `*.png` globally and then re-allows three paths. Any new image in a new folder is silently ignored until someone adds an exception. | read |
| L10 | The CI actions `actions/checkout@v4`, `actions/upload-artifact@v4` and `ilammy/msvc-dev-cmd@v1` draw a Node 20 deprecation warning on every run. | measured (API annotations) |
| L11 | If the grid initialises but the mesh renderer does not, `ready_` stays false and `~Viewport` returns before freeing the grid's buffers (`Viewport.cpp:362-369`). A one-time leak at shutdown. | read |
| L12 | `SheetLayoutWindow` and `StockLayoutWindow` duplicate helpers instead of sharing them: `mixColor`, `pieceColor`, `textOn`, `parseMetres`, the kerf combo setup and the export file-dialog functions are copied. The PDF page scaffolding (header, fonts, pagination constants) is also repeated. | review |
| L13 | Push/pull guards sample a few points. `wallSweepsIntoNeighbour` (`mesh.cpp:5316`) tests four fractions along one line (the edge midpoint). A thin neighbour between samples can be missed. | read |
| L14 | The default Debug configure downloads Tracy from GitHub unless `-DWORKBENCH_TRACY=OFF` is given. This is documented in `docs/BUILDING.md` but is inconsistent with the offline rule applied to OpenSKP. | read |

---

## 6. Product-level gaps (from the roadmap)

These are recorded in `docs/ROADMAP.md` and were not re-investigated:

- The parts PDF export is a first version: the exploded view uses a fixed offset, long part lists
  and very thin parts lay out poorly, and the text is English only (item 31).
- There is no macOS build, and the Windows downloads are unsigned, so SmartScreen warns on every
  download (item 10, deferred until there are users).
- The SketchUp importer has not been tested against real exports from current SketchUp versions
  (item 12).
- Joint settings are not saved with the model, so a parts document cannot print joint details
  (item 32).
- There is no SVG or DXF outline export for CNC or laser work (item 28).

---

## 7. Suggested order of work

1. **Fix the Windows CI job (H1).** It is small if the cause is environmental, and it unblocks
   every future release.
2. **Add the translation coverage test and fill the gaps (M4).** Small, and it stops the Spanish
   interface from drifting further.
3. **Restructure `STATUS.md` (M5) and fix the stale docs (L4, L5, L6).** Cheap, and it lowers the
   cost of every later session.
4. **Fix the two small kernel defects (M1, M2) and the undo bookkeeping (M3).** Each is a few
   lines plus a test.
5. **Split `tools.cpp` (H2).** Mechanical but large. Do it before the next feature that touches
   `JointTool`, not alongside one.
6. **Make exports atomic (M10) and reject unloadable content at the source (M9).**
7. **Profile and fix the per-face build cost (M8).**
8. **Move the document out of `Viewport` (H3).** The largest refactor. Plan it as its own milestone.
9. **Tidy the repository (L7, L8, L9).**

---

## 8. Not verified

- **The name of the failing Windows check.** The job log needs a GitHub login.
- **Anything that needs a display.** Orbit and zoom feel, inference responsiveness, live dialogs
  and the Layouts window were not viewed on screen.
- **Release and installer CI jobs.** They only run on `main` or a tag and have not run on `dev`.
- **Review findings marked "review"** were reported by a code review pass. They cite file and line
  so they can be checked, but they were not each re-checked by hand.
- **M2 in practice.** No input was constructed that triggers the restore path. The loss of
  router-cut records is certain if that path runs.
- **Performance in Release.** All figures are from the Debug build.

---

## 9. How this analysis was produced

- Read `AGENTS.md`, `docs/PROJECT_GUIDE.md`, `docs/ROADMAP.md`, the recent part of
  `docs/STATUS.md`, `CMakeLists.txt` and `.github/workflows/ci.yml`.
- Ran `cmake --build build` and `ctest --test-dir build --output-on-failure`.
- Ran `perf_test` verbosely for the figures in section 3.
- Queried `api.github.com/repos/GanPB/workbench-3d` for workflow runs, jobs and releases.
- Ran four read-only code reviews: kernel; tools and inference; document model and file I/O; UI and
  rendering. Their main claims were then checked against the source.
- Compiled and ran one probe, `wb_probe_widen.cpp`, kept in `/tmp/opencode` and not added to the
  repository.
- Counted translation coverage with a script over `tr()` and `translate()` literals.

This document is internal, like the other files listed in `AGENTS.md`. When merging `dev` into
`main`, add `docs/PROJECT_ANALYSIS.md` to the `git rm --cached` list so it is not published.
