# Workbench 3D — Project Guide

Everything decided about this project, why it was decided, and what it implies. Read this before
making structural changes. If you are about to reverse one of the decisions in **§7**, know what
it costs first.

---

## 1. What Workbench 3D is

**The name.** The product is **Workbench 3D**. The internal identifiers keep the old spelling on
purpose: the executable `workbench`, the `.wb` extension, the `Workbench.Document` registry key,
the settings directory (`~/.config/Workbench`, `HKEY_CURRENT_USER\Software\Workbench`), the CMake
project and the release artefact names. Renaming those would move every user's preferences, break
the `.wb` association and orphan the downloads already on the Releases page.

A native desktop 3D sketching tool. You draw flat shapes on the ground or on existing faces,
push/pull faces into solids, measure, and move things. The bar is SketchUp's *core loop*:
draw → extrude → assemble, with enough inference assistance that a beginner can make a box
without knowing any coordinates.

**The target feeling:** geometry behaves like clay. Draw a line across a face and the face splits;
push a face and the side walls follow; erase an edge and two coplanar faces heal into one.

## 2. Scope

### In scope (v1)

| Group | Tools |
|---|---|
| Navigation | orbit, pan, zoom-to-cursor, perspective ⇄ parallel, display styles (sketchy edges, sun and shadows) |
| Draw | Line, Rectangle, Circle, Polygon, Arc |
| Modify | Push/Pull (extrude a planar face), Joint (preset rabbet, groove, dado, half lap, dovetail; repeated dovetail and box joints with mate cuts), Board (quick stock-size solid), Router (round-over, chamfer, rabbeting bit profiles with reference/bearing face cues), Erase, Move/Copy, Array, Rotate, Scale, Offset, Fillet |
| Annotate | Tape Measure (distance, guide line, and a saved dimension), Protractor (angle between two edges), Text (screen-facing leader) |
| Core | Inference/snapping, numeric entry (VCB), selection, undo/redo |
| Document | Groups, named components with linked and nested placements, saved scenes (named camera views), save/load own format, flat colours and procedural finishes, SketchUp `.skp` import/export |

### Deliberately out of scope for now

Scene visibility/layer state, copy editing through a placement, follow-me, plugins, 3D extruded
text, web/cloud, collaboration.

Most of these are not hard to *add* later if the architecture is right; the point is not to pay
for them now.

### Woodworking direction (incremental)

The project is growing toward woodworking work: quick boards in standard stock sizes, richer joints
(multi-tail dovetails and box/finger joints), router bits with depth and reference-face previews,
board snapping, and eventually an optional load-check estimate. These are additions to the same
clay-like sketching core, not a second parametric CAD system: a board is an ordinary grouped
solid, a router cut or joint is ordinary geometry after it lands, and nothing requires a feature
tree or hidden constraint solver. The queued work and its verification live in `docs/ROADMAP.md`.
The structural load check is explicitly an exploratory idea, not part of the committed core.

### Explicitly not a goal

- **Not** a SketchUp clone. No Ruby extension API, no 3D Warehouse, no "SketchUp compatibility".
- **Not** a parametric CAD system. No feature history, no NURBS, no constraints, no assemblies.
- **Not** an organic modeler. Faces are planar; that is a feature, not a limitation.

## 3. Why this is harder than it looks

The renderer is the easy part; a naive one works in a weekend. The project's difficulty is in
three systems:

1. **The topology kernel.** Sticky geometry (auto-split, auto-merge, healing) is what people
   recognize as "feeling like SketchUp" and it is the majority of the engineering.
2. **The inference engine.** Snapping that always does what the user meant, at every zoom level.
3. **The interaction state machine.** ~15 tools that must all behave identically with respect to
   point acquisition, previews, numeric entry, escape, and undo.

Everything else is decoration.

## 4. Stack

| Layer | Choice | Why |
|---|---|---|
| Language | C++20 | Chosen by the user. Good fit: kernel performance, mature tooling |
| UI toolkit | Qt 6 Widgets | Native menus, dock panels, dialogs, `QLineEdit` for numeric entry. Matches the desktop feel SketchUp has |
| Windowing | `QOpenGLWidget` | Zero extra dependencies; integrated with Qt's widget layout |
| Graphics | OpenGL 3.3 core via `QOpenGLFunctions_3_3_Core` | No GLEW/glad needed; 3.3 core is the portable floor (macOS caps at 4.1 core) |
| Math | `glm` | Header-only, has `dvec3`/`dmat4` for kernel-grade precision |
| Build | CMake ≥ 3.21 + Ninja | Standard, works on all three platforms |
| Kernel 2D booleans (later) | `i_overlay` (or `geo`) | Coplanar face splits are 2D problems |
| Triangulation (later) | `earcutr` or `mapbox/earcut.hpp` | Planar polygons with holes → GPU triangles |
| Robust predicates (later) | Shewchuk orient2d/orient3d | Stops hairline cracks from floating point |
| Tests | CTest + a headless GL harness; `Catch2`/`doctest` when unit tests land | |

### Rejected alternatives

- **QML/Qt Quick** — a second language and a different mental model for toolbars and panels, for
  no benefit. Widgets give native menus and dock widgets out of the box.
- **Electron / Tauri / anything web** — the user wants a real program.
- **Bevy / Godot / a game engine** — brings an ECS, an asset pipeline, and its own UI; you spend
  your time fighting the engine instead of modeling geometry.
- **OpenCascade / any B-rep kernel** — true CAD kernels fight the sticky-geometry behavior that
  defines this product. SketchUp is a polyhedral surface modeler; so is Workbench 3D.
- **Vulkan directly** — no benefit at this scale, much more code.
- **ImGui** — fine for debug overlays, poor for a native document app's panels and menus.

## 5. Conventions

### World and units

- **Right-handed, Z-up.** Ground plane is `XY`, "up" is `+Z`. This matches SketchUp and lets
  people think in plan/floor terms.
- **Axes:** `+X` red, `+Y` green, `+Z` blue. Negative halves are drawn dimmer (later).
- **1 unit = 1 meter** in the interface. Internally units are dimensionless; formatting happens at
  the UI edge.
- Angles in radians inside the code, degrees only in the UI.

### Code layout

```
src/
  main.cpp              entry point; GL surface format must be set before QApplication
  kernel/               half-edge mesh, weld, split, coplanar merge, joint patterns, triangulation
  model/                document, undo, parts, sheet nesting, linear cutting, camera maths (no Qt, no GL)
  infer/                inference: pure function, snapping, board snapping
  units/                Unit enum, length parsing and formatting (no Qt)
  tools/                draw, modify, joint and measure tools (no Qt, no GL)
  render/               Viewport, grid, mesh renderer, overlays, router cues
  ui/                   MainWindow, panels, Layouts window, reports, preferences
  io/                   .wb save/load, STL/OBJ/SVG/DXF export, .skp import/export; third_party/ holds OpenSKP and miniz
tests/
  render_smoke.cpp      headless GL verification
  camera_test.cpp       camera maths
  kernel_test.cpp       mesh topology and operations
  tools_test.cpp        inference, tools, face splitting, typed dimensions (main); the
                        tests are split by tool family into tools_test_*.cpp files
                        with tools_test_support.h (check macro and shared helpers)
  io_test.cpp           document save/load and exports
  parts_test.cpp        parts, sheet nesting
  cutting_test.cpp      linear stock cutting plan
  language_test.cpp     interface translation table
  units_test.cpp        length parsing/formatting, display round trips
  perf_test.cpp         loose performance ceilings
  fuzz_test.cpp         seeded randomized modelling sequences
  ui_test.cpp           main window wiring and exports
  screenshot_check.cpp  window renders for comparison
```

Naming: `PascalCase` types, `camelCase` methods and locals, trailing underscore on private
members, `kConstant` for constants. 4-space indent, 100-column soft limit.

## 6. Architecture

Four layers, each only knowing about the one below:

```
ui/  ──────────►  tools/  ──────────►  model/  ──────────►  kernel/
 │                                                             ▲
 └────────────────────►  render/  ──────────────────────────────┘
```

- `kernel` knows nothing about Qt, GL, or the document.
- `model` owns entity identity, groups/transforms, and dirty flags.
- `tools` translate input into commands; they never touch GL. `DocumentController` owns the
  document and the tool state machines for one window and runs undo, redo, delete and clipboard
  edits.
- `render` consumes the model's triangle/line buffers. It does not own the document; the shell
  hands the controller to `Viewport`. Tool option state, hover/click/drag/release dispatch, key
  actions, selection and clipboard work all live in the controller. `Viewport` holds only the
  controller reference and reads tool preview state through it to draw the overlay and status.
- `ui` wires Qt widgets to tools and cameras; `MainWindow` owns the controller.

### Invariants

1. **Kernel is UI-free and GPU-free.** If `kernel/` includes `<Q...>` or `<GL...>`, the design has
   gone wrong. This is what makes it testable.
2. **`f64` in the kernel, `f32` at the GPU boundary.** Vertex buffers are packed on the way out.
3. **Structure-of-arrays for mesh data**, not one object per vertex, so large models stay fast and
   GPU uploads are memcpy-shaped.
4. **All mutations are commands** (`do`/`undo`, grouped in transactions). Selections are undoable;
   camera moves are not.
5. **One point-acquisition path.** Every tool gets its points from the inference engine plus the
   VCB (the measurements box). Tools never read raw mouse coordinates.

## 7. Decisions with consequences

These are the choices that are expensive to undo. Changing one is a project-level decision.

### 7.1 Sticky geometry is the product

Edges and faces are shared, not per-object. Drawing a line across a face must split that face;
erasing an interior edge must merge the two faces back. Deleting a hard edge takes both faces, so
drawing it again must rebuild them from the loops their remaining boundaries still form — an erase
is recoverable by drawing, not only by undo. This means the kernel owns topology and every mutation
ends with a heal pass (`split at intersections` → `weld` → `merge coplanar` →
`drop orphaned edges`). Expect this to be where most bugs live.

Vertices are shared, so a new vertex placed in the middle of an edge has to be inserted into **every**
face that uses that edge. A split that only rebuilds the faces in its own plane leaves the wall
across the boundary spanning the old, longer edge — a T-junction that `validate` cannot see but that
stops the solid being watertight. The same rule applies to a pushed face: a neighbour is touched
through *any* of its loops, holes included, not just through its outer boundary.

### 7.2 Push/pull without CSG

Extruding a planar face is: offset the boundary loop along its normal, emit side quads, stitch to
adjacent faces, heal. No boolean library, no CSG, no manifold reconstruction. CSG only becomes
necessary when an extrusion must cut through *other* solids, which is out of scope for v1.

Implemented in M4 (`Mesh::extrudeFace`) with two cases:

- **Completely free face:** the face stays as the low cap, a wall is built on every boundary edge,
  and a new cap is added at the offset — a pulled rectangle becomes a **closed box**, because
  SketchUp copies the source face rather than moving it.
- **Any face touching a neighbour:** its vertices move instead, so neighbours stretch with it and
  free edges travel along. Pushing a box's top makes it taller; pushing a wall slides that wall and
  stretches the faces around it. A planarity check rolls the move back rather than bending a face.
- **A neighbour that cannot follow** (half of a divided top would be pulled into a ramp, or a face
  with a border edge would leave the floor it stands on): the face becomes the top of a **step**.
  The face leaves the surface, walls stand on the boundary it had, and the cap takes over its face
  id, so the figure stays one closed solid and nothing new appears in the model. Ctrl (`asNew`)
  asks for the other answer: a separate volume whose boundary is a copy, standing on the face and
  leaving it untouched. The same construction with a negative distance carves a **recess** into a
  stitched face; its depth is bounded by `Mesh::clearanceAlong`, so it cannot leave the solid.
- **A cut that opens out of the solid:** when the footprint's boundary partly lies on the solid's
  surface — a rectangle drawn flush with a board's edge, a groove spanning the whole face, half of a
  divided end — the wall that would lie in the neighbour's plane would duplicate that face. An
  inward push instead trims the neighbours across those edges (`extrudeFaceOpen`): the footprint
  becomes the cut's floor, walls stand only on the edges that stay interior, and the mouth is open.
  `pointWithinFace` on every lowered corner keeps the cut from passing out of the face it trims, so
  the trimmed loop stays simple; the result is validated and rolled back like any other push. This
  is what makes rabbets, through dados and half-lap notches cuts rather than refusals. An *outward*
  push of the same footprint is still refused, because it would leave open, flap-like geometry.
- **A push that passes the cap beside it:** the wall that would turn over is cut at that cap. The
  face first meets the neighbouring cap (`extrudeFaceMeet`), the joined cap is split along the edge
  the two shared, and the pushed half steps up by the remainder (`extrudeFacePast`). One wall at a
  time; a push past two at once is refused.
- **A cap that lands exactly on another face:** the face already there covers the same patch, so the
  cap is not added. Two faces on one surface z-fight and are the same patch modelled twice, which is
  the "two faces that count as one" a saved file can carry. The existing face closes the volume
  instead. A free-standing face that is pushed onto a wall is removed for the same reason.

A push that would need more new geometry than the cases above — two walls passed at once, or a
corner driven through a face — is refused instead of half-done.

The **Joint** tool builds those footprints from a hovered face: the nearest boundary edge sets the
direction and the open side, and a preset (rabbet, stopped groove, through dado, half lap) supplies
the width and depth, which can be typed. `Document::cutJoint` draws the footprint and pushes it as
**one command**, so a joint is one undo step rather than a face followed by a cut; on any refusal
the snapshot is restored and no history is recorded. The dovetail preset is a trapezoid in the end
face: the flare lives in the footprint, because a straight push is what makes the undercut.The **Joints** side card is the discovery surface for the presets and dimensions, and the Joint
button in the main bar arms the same tool. Placement snaps to `Mesh::faceCenter` for the presets whose
position matters, and a tool that owns a card opens it on activation (`MainWindow::activateTool`),
so the bar, the tool and the card cannot drift apart. Repeated-pattern mate cuts accept any face that
contains the pattern's along axis and matches the first face's width and height, so a perpendicular
corner end face is found and the complement is laid out in that face's own frame; Move's **Corner
joint** board snap seats a board turned upright around the shared width axis at the target's end.
The **Dovetails** corner mate instead targets the perpendicular board's broad face parallel to the
first end face, matching its width and requiring it to be longer than the pattern height; the
complement is laid out from its end edge and cut with `Mesh::extrudeFaceThrough`, which opens the
far face and any side face the footprint runs out through, splitting them where a through slot
crosses them, while side faces the footprint does not open still get wall quads. The primary
dovetail cut remains a stopped push into the first board's end face, and its depth should match
the mating board's thickness.

Move reuses the same primitive: `Mesh::moveFaces(faces, delta)` translates the vertices of the moving
faces and lets neighbours stretch. Note the consequence of the planarity rule — a single face move
drags its neighbour's shared edge rigidly, so quad neighbours always stay planar; the refusal only
bites when a face has two moved, non-parallel edges (lifting two corner-sharing walls of a box).

### 7.3 Coplanar work happens in 2D

Face splitting, offsetting, and overlapping-face resolution are 2D problems in the face's plane.
Project into that plane with an orthonormal basis, run a 2D boolean, lift back. Doing this in 3D
is where floating-point crack bugs come from.

A shape drawn across a seam between coplanar faces merges the coplanar faces it covers into one
region before the split (`Mesh::mergeCoplanarFaces(subset)`), so it becomes a single face and the
seam inside it is dissolved instead of leaving one piece per face. A shape drawn across a solid's
edge keeps its overhang: the half-edge mesh permits an edge with more than two faces in that
rebuild path. The first two faces keep their twin pair; extra half-edges keep their own cycle with
`twin == -1`, and `Mesh::edgeFaceCount` / `isNonManifoldEdge` distinguish them from an open sheet's
border. The closed solid part stays watertight and the overhang is an open sheet joined along the
shared edge.

### 7.4 Circles and arcs are polylines

24 segments by default, shaded smooth so they look round. This removes curve-surface intersection,
curve offsetting, and curve splitting from the entire codebase. SketchUp does the same.

### 7.5 Camera: turntable with a pivot, zoom to cursor

Orbit about the target; zoom keeps the world point under the cursor fixed. `Camera` is
double-precision and owns both projections. Perspective ⇄ parallel must not move the view
center — only the projection changes.

The default framing is millimetre-scale (1.5 m visible height: distance 2.4 m in perspective,
`orthoHeight_` 1.5 m in parallel), because that is the scale the project unit makes people work at.
Tests that draw metre-scale geometry should frame their own camera rather than rely on this.

The camera has a deliberate close-up floor of about 5 mm visible height. It keeps 1 mm edits
comfortable while preventing extreme near-plane, depth-buffer, and pixel-picking failures. The
orthographic depth range scales with the view as well; a fixed kilometre-scale range would waste
precision and make thin faces flicker at close zoom.

### 7.6 The grid is procedural, not geometry

The ground grid is computed per fragment with `fwidth` antialiasing and a spacing that snaps to a
1-2-5 ladder based on the **visible world height** (`Camera::viewHeight()`), not the orbit
distance — the distance never changes in parallel projection, so using it left the grid metres
wide while the view shrank to centimetres. Fixed-spacing line geometry turns into moire and
aliasing at every zoom level; procedural is both shorter and resolution-independent. Axes stay real
geometry so they can carry per-vertex colors and be extended.

### 7.7 Inference is a pure function

`infer(sceneSnapshot, cursorPixels, camera, activeTool, anchor) → SnapHit`, with a **pixel-space**
snap tolerance. Pixel-space is what makes snapping feel identical at every zoom level. The scene
snapshot is the mesh **plus the loose edges plus the stand-alone points**, because a line drawn in
empty space is not in the mesh yet but must still offer endpoints and midpoints — without that, a
triangle can never be closed — and a point the user placed has to be a snap target like a vertex,
or it could not be used as a drawing reference. Keep it free of Qt widgets so it can be unit-tested.

A closed loop of loose edges becomes a face (`Document::closeLoops`): three lines make a triangle.
Axis inference outranks plain ground placement, so a click that lines up with an axis through the
anchor lands on that axis and shows the axis colour — that is deliberate, and matches SketchUp.

### 7.8 One tool shape

`idle → collecting points → preview → commit → (chain for repeated tools)`. The tools follow
this loop by convention, not through a shared base class: each tool declares `activate`, `cancel`,
`hover`, `click`, `previewLines`, `prompt` and the apply/preview pair for typed values, takes its
points from `infer()`, and commits a document edit. Each tool has its own `.cpp` file in
`src/tools/` (for example `joint_tool.cpp` and `push_pull_tool.cpp`); `src/tools/tools.h` declares
the tool classes and `src/tools/tools_internal.h` holds the shared helpers in `wb::detail`.
`tools_common.cpp` holds the few helpers that are part of the public tool interface.

### 7.9 Units: metres inside, the project unit at the edges

Geometry is always stored in **metres**; `wb::Unit` (millimetre, metre, inch) is a display and input
setting only. `units/units.h` owns the conversions, the suffix parser and the formatter, and it is
Qt-free so it can be tested directly. Consequences:

- Changing the unit never moves geometry, and the kernel never learns about units.
- Bare typed numbers are read in the active unit; an explicit suffix (`mm`, `cm`, `m`, `in`, `"`,
  `ft`, `'`) always wins, so `2m` is two metres even in a millimetre project.
- Every readout goes through `formatLength(value, unit)` — prompts, the measurements box and the
  status bar must never print a raw metre value.
- The **default project unit is millimetres**, and the default camera framing (1.5 m of ground
  visible) matches that scale. Adding a new template/unit means revisiting the camera default.
- The default millimetre workflow uses whole numbers: bare millimetre input and explicit `mm`
  input must resolve to an integer millimetre, and millimetre readouts are rounded to the nearest
  whole millimetre. Explicit non-mm suffixes remain available for interoperability.

### 7.10 SketchUp `.skp` import and export through vendored OpenSKP

The format is proprietary, but OpenSKP 1.10.0 (MIT, C++17) is a maintained reader/writer built by
reverse engineering both the classic MFC and modern VFF containers, with no Trimble SDK and no
runtime licence. It is vendored under `src/io/third_party/openskp/` with its licence, together
with the pinned miniz sources it uses for modern compressed containers under
`src/io/third_party/miniz/` (also with its licence). The build is offline: no FetchContent and no
network access at configure or build time. The glTF and Fragments parts are compiled out
(`OPENSKP_ENABLE_GLTF=0`, `OPENSKP_ENABLE_FRAGMENTS=0`); the static `OpenSkp` target is linked into
the app and the model-bearing checks. `src/kernel` still knows nothing about SketchUp or Qt.

`src/io/import_skp.{h,cpp}` is the Workbench boundary: it parses into a temporary `Document`
first, then replaces the target, so a malformed `.skp` leaves the open model untouched. File >
Open accepts `.skp` and opens it as an unsaved `.wb` document (Save asks for a Workbench name; the
original file is never overwritten). Supported: faces with holes, local welding within each
placement, a single top-level leaf group (as one Workbench group), nested group trees and
repeated groups (as component definitions and placements, preserving hierarchy and transforms),
component definitions and placements at the root and nested inside other components, transforms,
front/back material colours as flat face colours, textured materials as their recorded average
colour when the file stores one, saved scenes as Workbench scenes, and inch-to-metre conversion.
Repeated component definitions become one Workbench component with linked placements: the first
occurrence's own geometry is baked as the definition's base, a nested first occurrence becomes the structural base
placement at identity, other nested placements keep transforms relative to their parent
definition, empty assembly definitions survive when they have children, and repeated root
occurrences store their transform relative to the chosen base. A loop that revisits a vertex (two
coplanar faces sharing an edge, stored by SketchUp as one loop) is split into its simple cycles;
cycles wound against the dominant one are reversed slivers from the tangle and are dropped.
Root-level bounded construction lines become guides, construction points become points, dimensions
become measured dimensions, labels become text labels, and edges that no face uses become loose
edges. SketchUp's soft and smooth edge flags both map to Workbench's softened-edge flag (one flag
does both: no edge line and averaged shading), so curves and rounded parts import smoothed. Because
SketchUp can store a planar polygon as triangles joined by soft/smooth diagonals, simple
coplanar faces sharing only such an edge and carrying the same colour, finish and grain are
merged into one Workbench face; a hard diagonal or differently painted halves stay separate. The
samples consequently import as Pallet 186 faces (180 quads and six 32-gons) and Perforated Screen
2,246 faces (2,236 quads and ten octagons) instead of their raw triangle counts.
Each SketchUp page with a camera becomes a Workbench scene: eye and target become target,
distance, yaw and pitch; parallel scenes carry their visible height. SketchUp's up vector is
ignored because Workbench is a fixed Z-up turntable, and a straight-down view is clamped to the
camera's 89-degree pitch limit. Workbench-only data is written under a `Workbench` attribute
dictionary: a face finish, a per-face grain override, and group/component grain survive the round
trip; the dictionary is ignored when absent. Hidden placements and a page's hidden-instance set
are restored when the instance has a persistent id the page references; hidden flags on faces,
edges or a base occurrence with no separate placement, and hidden flags in pre-2017 files with no
persistent ids, still have no Workbench counterpart. Deliberately dropped for now: texture images
and UVs (only a texture's average colour is used as a flat fallback), tags/layers, styles, section
planes, unbounded construction lines and dotted-guide styling. Guides, points, dimensions and
labels owned by a group or component definition are read from the definition, transformed by its
base occurrence into Workbench's world frame and tagged with an `AnnotationOwner`; that ownership
survives the `.wb` format (since v21) and is written back into the definition's builder on export.

`src/io/export_outline.{h,cpp}` writes the selected face, or selected coplanar faces of a flat
part, as a 2D outline: R12 ASCII DXF with `$INSUNITS`, or SVG with a Y flip. It is a direct dump
of the face loops (outer boundary and holes) shifted to their lower-left corner in the project
unit, with fixed outer CCW / hole CW winding and no kerf or tool-path offset.

`src/io/export_skp.{h,cpp}` is the export boundary and writes a classic SketchUp v17 file through
OpenSKP's `SkpBuilder`: File > Export accepts `.skp` beside STL and OBJ. Faces, holes, quantised
flat face colours as SketchUp materials, groups, component definitions and every top-level and
nested placement (linear part plus inch translation) are written; metres become inches. Nested
definitions are emitted children-first so OpenSKP sees a valid definition graph, structural base
occurrences become identity instances inside their parent definition, and the root gets implicit
base instances plus top-level placements. Root loose edges are written as polylines, guides as
bounded construction lines (dotted guides lose their dashed styling), points as construction
points, dimensions as linear dimensions, and labels as leader texts. Face finishes, per-face grain
overrides and group/component grain are written into a `Workbench` attribute dictionary so
SketchUp keeps them as custom attributes and the importer restores them. Workbench softened edges
are predeclared as two-point polylines with SketchUp's soft and smooth flags before the faces are
written, so the faces reuse those edges and the flags survive the round trip without a Curve
entity. Saved Workbench scenes are written as SketchUp pages (camera, projection and parallel
visible height, world Z up); hidden placements are written as hidden SketchUp instances, and each
scene's hidden-instance set is written into the page's hidden-entity list. For that the vendored
OpenSKP builder returns instance handles from `add_instance`/`add_group_instance` and accepts
them in `SceneOptions::hidden_instances`; hidden entity refs are stored as archive object slots.
Textures, tags and unbounded construction lines have no mapping in this direction; guides, points,
dimensions and labels owned by a group or component are written into that definition's builder
alongside its faces. The export is tested by writing models with holes, colours, groups, flat/nested
component placements, softened edges, scenes, hidden placements and the extra entities and
reading them back through `loadSkpFile`.

**Rollout and fallback.** This is a larger integration than a normal feature, so it stays on
`dev` and the current GitHub release remains the stable fallback until real SketchUp files have
been exercised. Do not merge to `main` or cut a release until the import checks pass on the target
platforms and a real-file smoke test has been done. Keep the vendored version pinned; a version
update is its own reviewable change (update both licence files, rerun `io_test` and the full
`ctest` suite).

**Validation.** The importer is swept against OpenSKP's own 131-file C++ fixture set in
`build/openskp-src/packages/cpp/tests/fixtures` by a local probe (not shipped): it checks load
success, `Mesh::validate`, and that the expanded rendered face count (mesh face count plus every
occurrence visited by `forEachRenderedComponentOccurrence`) matches OpenSKP's flattened geometry.
The sweep covers classic v3–2020 and modern VFF 2021+ files, nested components and real sample
models; all 131 matched exactly before the session 370 coplanar-smooth-face merge and all validate.
After that merge, a file whose planar polygons were stored as soft-diagonal triangles has fewer
Workbench faces than OpenSKP's raw face count, while the rendered geometry is unchanged.
`coedge_orientation_regression.skp` used to lose
two faces out of 127,444: one loop stored two coplanar faces sharing an edge, the kernel refused
the tangled loop, and the importer now splits it. The fixture `vff_doubling_chain.skp` expands to
4,194,304 faces and is refused cleanly by the one-million-face ceiling rather than hanging. The
latest sweep (session 356) ran after nested definitions and face-less assemblies landed, so
nested models now import one mesh face set per definition plus placements and the expanded count
accounts for that. Importer construction writes vertices, faces and colours straight into the
temporary mesh (history is suspended) so models in the 40k-face range import in under a second;
never go back to per-face `Document::setFaceColors`/`addFaceFromVertices` calls there, whose
reverse-id lookups are linear scans.

**Next steps.** 1) test against real exports from current SketchUp (2021+ and classic) beyond the
written fixtures; 2) exercise the extra-data, scene-camera, hidden-visibility and textured-average
mapping against more real SketchUp files and decide whether dotted guides, tags or scene hidden
geometry need a representation too. Nested annotations, component-edit hiding and autosave recovery
have landed; the imported model remains a normal `.wb` file, so the project format stays the single
source of truth. `ROADMAP.md` item 12 tracks the remaining SketchUp smoke tests.

### 7.11 The saved file carries the mesh's vertex table

The `.wb` format (version 18) writes every referenced vertex once and each face lists vertex indices,
instead of writing face corners as bare coordinates. Loading therefore restores the topology the
model actually has; nothing is welded by position. That matters because coincident-but-separate
corners are deliberate geometry: a Ctrl push stands a volume on the face it was pulled from, and the
volume's own boundary sits exactly on that face's corners. Welding them on load would put three
faces on an edge and the reader would refuse the whole file. Older files still load through the
positional welding path; they just cannot express such a distinction.

Version 5 adds `point x y z` lines for the points drawn on their own. A point has no topology — no
vertex, edge or face refers to it — so it is stored as a bare position and rebuilt through
`Document::addPoint`, which refuses a duplicate at the same place.

Later versions add optional per-face data, all written by name so an unknown one is refused rather
than silently dropped: version 6 puts the leader line's start on a text entry, version 7 adds a
per-face finish (`facefinish <face> oak`), version 8 the brick and concrete surfaces, version 9 the
wood species, version 10 the pattern finishes (checker, stripes, herringbone), version 11 the
softened edges (`smooth <a> <b>`, by file vertex pair; a hard edge is absent), version 12 the
dotted angle guide (`guide-dotted <a> <b>`, which a file older than version 12 cannot contain), and
version 13 the stored grain direction (`grain <x> <y> <z>` on the line after the group or component
it belongs to, so the entry means "the object just written" and the name stays free-form), version
14 the measured dimension (`dimension <ax> <ay> <az> <bx> <by> <bz> <ox> <oy> <oz>`: the two anchors
and the vector that lifts the dimension line clear of them), and version 15 the per-face grain
override (`facegrain <face> <x> <y> <z>`, written by face ordinal beside `facefinish` and winning
over the object's stored direction on that face), version 16 the linked component placements
(`instance <componentOrdinal> <12 matrix values>`, a row-major 3x4 transform on the line after the
components; the ordinal names the component in file order because component ids are reassigned on
load), version 17 an optional placement name after those twelve values (ignored by older readers as
absent; a version 16 instance line has no name and gets the panel's default label), and version 18
nested placements and empty assembly definitions. A version 18 instance line is
`instance <componentOrdinal> <parentOrdinal|-1> <base 0|1> <12 matrix values> [name...]`, where
`parentOrdinal` names the containing definition or `-1` for a top-level placement and `base` marks
the structural base occurrence; a face-less assembly definition is written as
`component - <name>`. Version 16/17 instance lines load as top-level non-base placements, and an
empty face-less group is refused. A file without a line simply has a plain face, a hard edge, a
solid guide, a shape-guessed grain, no dimension, no face override or no linked placement there,
so every older version still loads. Version 19 adds saved scenes, written as
`scene <x> <y> <z> <distance> <yaw> <pitch> <orthoHeight> <ortho 0|1> <name>`; a file older than
19 has no scenes, and a scene line in such a file is refused like any other new entry.

### 7.12 Linear and polar arrays are repeated copies

After Alt-copying faces, linked placements, mesh edges, drawn lines, vertices or point markers with
Move, typing `*N` in the measurements box repeats that first copy at 2×, 3×, … its delta up to N
copies in total (`*5` gives five copies including the one already placed). After Alt-rotating a
copy with Rotate (faces, placements, edges or drawn lines), the same `*N` makes a polar array
around the pivot and axis at multiples of the rotation step. Copied mesh edges and drawn lines
become loose line segments; copied vertices become standalone point markers. Both are document
commands (`arrayFaces`/`arrayComponentInstances`, `arraySegments`/`arraySegmentsRotated`,
`arrayPoints` and their `copy`/`copy*Rotated` counterparts), not a separate
entity: every arrayed copy is ordinary independent geometry or a linked placement of the same
definition, and the whole repeat is one undo step. Spacing comes from the first copy's delta,
rotation for polar arrays; the count is bounded at 1000 to catch typos. While `*N` is typed, the
active tool draws ghost outlines of the copies the array would add; clearing or changing the text
removes them. The tool keeps the copy delta or rotation only until the next gesture or selection
change.

### 7.14 Sketchy edges, sun shadows and hide rest are display styles

Three display-only toggles live in Settings. **Sketchy Edges** splits every drawn edge at a
deterministic kinked midpoint in `MeshRenderer::setMesh`, scaled with the edge length, so lines
read as hand-drawn; geometry, picking and the saved file are unaffected. **Sun and Shadows**
renders a depth map from a fixed directional sun (`MeshRenderer::draw`) in reference-relative
space and samples it in the solid fragment shader, darkening shaded faces; it is a display mode,
not stored in the document. **Hide Rest of Model** applies while a component edit is open:
`renderDocument(document, onlyComponent)` keeps only the open definition's own base faces and
edges, dropping outer geometry, loose edges, guides and every placement, and
`Viewport::selectTargetOutsideComponent` ignores outside clicks while it is on so the edit is
left with Escape or Finish. All three are remembered in QSettings (`display/sketchyEdges`,
`display/sunShadows`, `display/hideRestOfModel`) and default to off. `render_smoke` asserts the
first two at pixel level: the midpoint kink moves the edge ink off the straight projected line,
and a wall's shadow darkens the lee-side ground probe while the lit side stays unchanged,
restoring exactly when toggled off. `tools_test` checks the hide-rest render filter and
`ui_test` covers the action and the edit-scoped filter state.

### 7.15 Make Unique clones a placement's definition

`Document::makeComponentInstanceUnique(instanceId)` clones the definition's own faces at the
placement's transform into a new component (name suffixed “ copy”), keeps colour/finish and
transformed grain, rewires the definition's nested child placements into the new base frame
(placing the placement transform in front of each child's local transform), drops the original
placement and selects the new faces, all inside one `ScopedEdit`. Nested child definitions stay
shared with the original. A nested placement clones into its parent's base coordinate frame and
becomes that parent's structural base occurrence, never into world space; a top-level unique
definition needs no explicit placement because its cloned base body sits in the shared mesh at
the placed position. A face-less assembly still gets its own definition and cloned child
placements, selecting those cloned placements since it has no own faces. Refused during a
component edit and for a base occurrence; the original definition and its other placements stay
untouched. The viewport context menu offers it on a linked placement.

### 7.13 Scenes save the camera, not the document

A scene is a named `CameraView` snapshot — target, distance, yaw, pitch, orthographic height and
projection — stored as `Scene` entries in `Document::scenes()` and saved in `.wb` v19. Restoring one
only moves the camera: like every other camera change it is not undoable and does not mark the
document modified. Adding, renaming and removing scenes are document commands, each one undo step;
an empty name gets the next free `Scene N` label and a duplicate takes the usual ` 2` suffix. The
first slice deliberately saves the camera only: visibility, hidden geometry, styles and section
planes are not captured. `Camera::setView` refuses non-finite views and clamps angle, distance and
height into the same turntable limits the mouse gestures use, so a damaged file cannot put the
camera at a NaN pose. The Scenes card on the right rail (View -> Scenes) captures the current
view, restores a clicked row, renames on double-click and removes with ×.

### 7.16 Hidden placements and scene visibility

Component placements can be hidden from the viewport context menu (**Hide**) and shown again
with **View -> Unhide All** or the viewport context menu. Hiding is a document edit in the
`EditHidden` mask (one undo step), clears hidden placements from the selection, and is stored as
a list of stable instance ids. Hidden placements are skipped when building render visits and
when picking, so they are neither drawn nor selectable; hiding a top-level placement hides its
nested tree with it.

A scene captures the document's hidden placement set alongside its camera view, and restoring a
scene restores both. `.wb` format version 20 writes `scenehidden <instance line>` after a scene
and `hidden <instance line>` for the document's own set, using the 0-based index of the written
`instance` line so ids need not be stable across saves. Older files load with nothing hidden; a
hidden line in a pre-20 file or one naming a missing placement is refused. Face-level
visibility and layers/tags remain out of scope.

### 7.17 Woodworking tools produce ordinary geometry

Boards, joint arrays and router-bit cuts must stay inside the existing invariants: the kernel
generates and heals geometry UI-free and GPU-free, document mutations are commands, and the result
is editable like any other faces. Do not introduce a parametric feature history, a constraint
solver, or persistent board/joint dependencies into the kernel to support them. Any optional
metadata (such as a board's nominal stock size, the Add Board tag that keeps a cut board
recognisable, or a repeated joint pattern's pitch) is a convenience for tools and snapping; the
board tag and joint pitch are saved on the group in `.wb` v22, and deleting the metadata or
opening an older file must leave ordinary geometry untouched. Board snapping in
`src/infer/board.{h,cpp}` is a pure read-only helper over board shapes; it never stores a
constraint or parametric relationship, and a grouped closed six-face box is recognised without
any tag. Router
profiles are edge-local operations, not CSG, and their reference/bearing faces are preview and
overlay state, not hidden constraints. A future structural estimate belongs in a separate optional
analysis layer and must not gate ordinary editing or undo.

## 8. Rendering plan

Passes, in order:

1. **Ground grid** — procedural plane, no depth write.
2. **Axes** — colored lines.
3. **Solid** — lit faces with per-face normals, back-face culling, MSAA.
4. **Edges** — line geometry drawn with a depth bias (or slope-scaled polygon offset) so edges sit
   cleanly on faces without z-fighting. This single trick is most of "looking like SketchUp".
5. **Overlay** — inference dots/lines, selection highlight, previews. No depth write.

Requirements already established:

- Request `QSurfaceFormat` **before** `QApplication` is constructed (3.3 core, 24-bit depth, 4×
  MSAA).
- Grid never writes depth; it is a reference surface.
- Later: adaptive near/far planes so depth precision holds across scales.

## 9. Input model

| Action | Binding |
|---|---|
| Orbit | middle-drag; Orbit tool (Ctrl+Shift+O), then left-drag |
| Pan | Shift + middle-drag |
| Zoom (cursor-anchored) | wheel |
| Activate tool | toolbar / shortcut (Space selects) |
| Select a face | click (Shift to add/remove), drag a box |
| Move | M, click a base point, click the target or type a distance |
| Commit a point | left click |
| Numeric entry | type anywhere over the canvas, Enter (in the active unit; no need to click the box) |
| Cancel | Esc |
| Undo / Redo | Ctrl+Z / Ctrl+Shift+Z |

SketchUp semantics to preserve: the measurement box is always live while a tool is mid-draw —
keystrokes over the canvas are forwarded into it — and typed values are interpreted in the active
tool's frame (length, dimensions, count, angle). The model must **preview** the typed values before
Enter commits them (`previewMeasurement` → `previewSize` / `previewLength` / `previewRadius` /
`previewDistance`), and a tool action boundary resets the box so values never leak between actions.

## 10. Data model

Implemented now:

- `Document` owns one `Mesh`, a list of **loose edges** (drawn outside any face), and a
  `revision()` counter. The viewport re-uploads buffers when the revision moves; that is the dirty
  tracking, at whole-model granularity.
- `Mesh` is the half-edge store. Splitting inserts a vertex into both loops that use the edge, so no
  T-junction survives, and rebuilds the face structure through a scratch mesh so a failed edit
  leaves the model untouched.
- Tools never touch the mesh directly: they go through `Document::addFace` / `addEdge`.

Identity and grouping:

- `Vertex`, `Face` and every undirected edge carry a **stable id** that is never reused, so a
  selection, a group's membership or a face's colour and finish follow their geometry through the
  topology rebuilds a split or a merge performs (`faceIndexById`, `halfEdgeByEdgeId`).
- `Group` is a flat named set of face ids. `Component` is the definition: the named face set stays
  in the shared mesh, so sticky geometry still works across a group boundary. Linked and nested
  placements live in `Document::componentInstances_` as `{id, componentId, parentId,
  baseOccurrence, InstanceTransform, name}` (row-major 3x4 doubles plus an optional per-placement
  name). `parentId == -1` is a top-level placement; otherwise the placement belongs to the body of
  that containing definition. A nested transform maps the child's base coordinates into its
  parent's base coordinates, and `baseOccurrence` marks the single structural occurrence already
  represented by the child's base faces in the shared mesh, always at identity and protected from
  move/remove/explode/transform. A component with no faces of its own can be an assembly when it
  has nested children (`createEmptyComponent`); `pruneEmptyComponents` keeps it while children
  remain, drops orphaned placements recursively, and `addNestedComponentInstance` refuses self-
  and cyclic nesting. The definition's own faces are the base placement; extra placements render,
  export and count in bounds through `src/model/component_geometry.{h,cpp}` and
  `src/model/document_render.cpp` (`renderDocument`), which all consumers (viewport, thumbnail,
  STL/OBJ export) call instead of `triangulate` directly. `renderDocument` pre-indexes each
  definition's triangles and deduplicated drawn edges once per call, so a large placement count
  walks only its own geometry per copy, and reserves the output buffers up front. Triangles of a
  copy keep their definition face index, and a parallel `triangleInstances` array lets
  selection/hover cues target an individual placement (`RenderMesh::triangleInstances`; 0 is base
  geometry) rather than lighting every copy. Editing the definition (including component edit
  mode) therefore updates every copy without any synchronisation code. A linked placement is picked
  as one object: `Selection::instances` holds stable placement ids (the selection and delete paths
  treat them separately from faces), the viewport/screen pick compares transformed occurrences
  with the base face depth and reports a nested tree under its owning placement, and box select,
  outlines and Scale axis handles walk the same recursive occurrences. Move/Rotate/Scale transform
  only the selected placements through `Document::beginMove`/`transformComponentInstances` (one
  undo step each). Placements duplicate through `Document::copyComponentInstances` (the Move
  tool's Alt-copy gesture) and through the internal clipboard alongside faces
  (`copySelectionToClipboard`/`pasteClipboard` copy the definition id, parent id, transform and
  optional placement name; base occurrences are skipped and a pasted placement whose definition or
  parent was removed is skipped). Scale's axis handles are boxed from the transformed definition
  boundary (instances have no moving mesh vertices), and the eraser treats a placement as one
  object: `Document::deleteEntities` drops marked placement ids in the same undo step, leaving the
  definition and other copies alone, and marks that copy crimson through
  `MeshRenderer::setFaceMarks`'s danger-instance list. The Groups & Components panel shows a
  component's total placement count, lists each explicit linked or nested placement as an
  indented row (hiding structural base occurrences), mirrors a selected placement to its row, and
  offers select, rename (`renameComponentInstance`, per-placement name, also written to `.wb` v18
  and SketchUp instance names), explode and remove actions, plus Edit Component through a copy
  from the viewport context menu. Exploding (`explodeComponentInstance`, one undo step, refused
  during a component edit) materialises the placement's whole nested tree into the mesh as
  independent loose geometry, keeping holes, colour/finish, grain and softened edges, and removes
  only that placement. `perf_test` builds 400 linked box placements and guards the build,
  `renderDocument` expansion, 100 linked-placement picks, a face edit beside the copies, and one
  placement move/delete plus undo. Repeated SketchUp definitions at the root and nested inside
  other definitions import and export as linked/nested Workbench components, and `.wb` v18 stores
  the full nested graph and empty assemblies. Real SketchUp smoke tests remain.
- Undo is a **per-command delta**, not a whole-model snapshot. Each mutation runs inside a
  `ScopedEdit` that declares an `EditMask` of the fields it touches; the entry records a
  `Mesh::Delta` (new, removed and modified vertices, half-edges and faces, plus face colour,
  finish and smooth-edge changes, toggled in place on undo/redo) and a snapshot of only the
  non-mesh fields the mask names (loose edges, guides, dimensions, texts, points, groups,
  components and their instances, selection, face grain). The history keeps at most `kMaxUndo`
  steps (100) and is trimmed oldest-first to keep the total under `kMaxUndoBytes` (256 MB), always
  keeping the latest step; `commitEdit` sums `entryBytes` after each command to enforce the cap.

## 11. Verification strategy

- **Headless GL harness** (`tests/render_smoke.cpp`): creates an offscreen context, renders with
  the *real* `Camera` and `Grid`, projects known world points and samples those pixels. Extend it
  with every new rendering feature. Runs without a display server, but not without an X
  connection: Qt's offscreen plugin creates the context through GLX on a desktop build, so CI runs
  the suite under `xvfb-run`.
- **Kernel unit tests** (M2): every topology operation gets a test; `split` then `heal` must be an
  identity on a closed box. `tests/fuzz_test.cpp` drives deterministic seeded sequences of draw,
  split, push/pull, erase, heal and undo/redo through `Document`, validating both the half-edge
  mesh and `renderDocument` at every step.
- **Manual**: the app needs a display server; visual polish (feel of orbit/zoom, inference
  responsiveness) is judged by hand.

**Environment note:** this development machine has a Wayland session with Xwayland (`DISPLAY=:1`),
so the app's window can be launched and inspected; the offscreen harness remains the check for CI
and for sessions without a display, with CI supplying the X connection it needs through
`xvfb-run`. `QOpenGLWidget` still gets no surface under Qt's `offscreen` platform, so tests must
keep away from a live widget context. See `docs/STATUS.md`.

## 12. Milestones

| # | Milestone | Done when |
|---|---|---|
| M1 | Shell **— done** | Window, viewport, camera (orbit/pan/zoom-to-cursor/persp⇄parallel), adaptive grid, axes, menus, measurements box, status bar |
| M2 | Kernel v1 **— done** | Half-edge mesh; welded face creation, coplanar merge (heal), triangulation; solids render with depth-biased edges. `splitFaceByLine` landed with M3, where drawing first needed it |
| M3 | Draw **— done** | Inference (endpoint/midpoint/on-edge/axis/on-face/ground, mesh and loose edges), Line + Rectangle, face splitting on draw, loop closing into faces, typed dimensions over the canvas |
| M4 | Push/Pull **— done** | Face picking + highlight, `extrudeFace` (free faces get walls, connected faces move), drag or typed distance (negative pushes), undo/redo, Circle, Polygon, Eraser, millimetre-first units (mm / m / in selector, typed `20,20`) |
| M5 | Move **— done** | Selection (click, Shift toggle, box drag, edges, vertices and drawn lines), Move (base point, target, typed distance), Rotate, Scale, Tape Measure, Text, Offset; selection is stored with the document and restored by undo |
| M6 | Document **— done** | Save/load (mesh, loose edges, guides, labels, groups, components, colours), flat per-face colours, Zoom Extents on real bounds |

M2 is the gate: if the box renders and push/pull works on a self-drawn rectangle at M4, the
architecture is proven.

## 13. Known risks

- **Numerical robustness** — cracks, T-junctions, faces that refuse to merge. Mitigations: `f64`,
  robust predicates, epsilon welding via spatial hash, 2D-in-plane booleans.
- **Sticky geometry complexity** — the largest single chunk of work; budget for it.
- **Inference ambiguity** — too many candidates makes snapping feel random; ranking matters as
  much as candidate generation.
- **Performance** — fine at sketch scale; large models need typed arrays, frustum culling, and
  worker-thread triangulation. Design the buffer layout for that now.
- **Feel** — the difference between "works" and "pleasant" is zoom anchoring, orbit pivot choice,
  and preview latency. These are tuning problems, but they are what users notice.
