# Workbench 3D — Roadmap

The queue of work that is worth doing next, and why. `docs/STATUS.md` records what was done and
what it cost; this file records what is planned, in what order, and how each item will be verified.

**How to use it.** Take the first unchecked item. Move it to `docs/STATUS.md` when it lands and
delete it here; if it changes shape, edit it here first so the next session inherits the reasoning,
not just the title. A landed item is deleted rather than renumbered, so the numbers left below keep
the meaning they had in `docs/STATUS.md`.

**The ordering rule.** Correctness and the feedback loop come before content. Anything that puts
more of a user's work into our own files (the save format, export) needs the durability to match
before it ships.

| # | Task | Kind | Effort |
|---|---|---|---|
| 5 | A rectangle that crosses its face's edge is refused | kernel | L |
| 8 | Dimensions as model entities | product | M |
| 10 | Sign the Windows builds | distribution | S–M |
| 12 | Component instancing | product decision | L |
| 13 | Undo deltas and picking acceleration | performance | L |

---

## 5. A rectangle that crosses its face's edge is refused — P1

**Why.** Session 213 made the refusal honest and session 236 widened the test for it, but the shape
is still not created. Drawing a rectangle past the edge of the face it started on is an ordinary
modelling move: today `addFace` says so and leaves the model alone.

**Also refused, same machinery.** A shape that only *touches* geometry is refused too, and session
245's probes show it is the same missing piece: a rectangle drawn beside a face, beside a recess
mouth, or a recess whose mouth's rim is split between two coplanar faces (a seam crossing the drawn
shape leaves each face owning part of the rim as a notch). In each case a seam already carries two
faces, and there is no step that gives the new face its own side by dissolving the coplanar pieces
around it.

**What (measured, session 249).** The crossing case already reaches `splitFaceByPolygon`, and its
arrangement does build the union — but the cell policy throws the overhang away: a cell that hangs
off an edge which already carries two faces is dropped (`liesOnAFullEdge`), because a third face on
that edge cannot be stored. So the wall is split where the shape crossed it, the part outside the
solid is lost, and `addFace` still reports success because the mesh did change. A probe over the
box from `addFaceReportsOnlyWhatItAdds` shows it: six faces become seven, the wall is two faces
covering only its old area, and the drawn rectangle's outside part is simply absent.

Creating the shape is therefore a decision before it is code. Either the new face is a **flap**: it
meets the solid along that line with its own copies of the boundary vertices, which is the pinch
push/pull has accepted since session 248 and which saves and reloads unchanged; or the half-edge
structure learns edges with more than two faces, which is a much larger change. The flap is the
smaller one and matches what the kernel already allows, but it means revisiting
`testShapeOverASolidEdgeIsCutAtTheEdge`, `testShapeTouchingAFaceBoundaryStaysWatertight` and the
`USER_GUIDE` sentence that promises the cut.

For the touching cases the face's opening first has to absorb the shape: the ring's hole becomes the
union outline of opening and shape, and the shape becomes a face of its own. `splitFaceByPolygon`
cannot do that today because the opening's loop is a disconnected component of its planar graph,
which is why it refuses the case outright.

**Where.** `src/kernel/mesh.cpp`, `src/model/document.cpp`, `src/tools/tools.cpp`
(`RectangleTool`).

**Verify.** `tools_test`'s `addFaceReportsOnlyWhatItAdds` already feeds the crossing shape and checks
that refusal is reported as refusal; the new case asserts the call succeeds, the two coplanar faces'
areas add up, and `validate` stays clean. For the touching cases: two adjacent rectangles on one
wall, a rectangle beside a recess mouth, and a recess mouth on a seam each assert success, exactly
one added face, and `validate` clean.

---

## 8. Dimensions as model entities — P1

**Why.** The tape measure leaves a guide line, but nothing persistent and editable. A tool that sells
measuring should keep the measurement: an annotation that stays with the model, follows the project
unit, and can be selected and deleted. SketchUp needs a plugin for this; here it is mostly a render
change plus one new entity.

**What.** A `Dimension` entity: two anchors, an offset, a displayed length. Created from the tape
measure or a new tool; drawn like the tape's label today; saved in the document (which means a
format version bump — `kFormatVersion` and a `version < N` guard in the loader, as the loader already
does for every entry type).

**Where.** `src/model/document.h/.cpp`, `src/io/document_io.cpp`, `src/render/Viewport.cpp`
(`paintGL` labels), `src/tools/tools.cpp`.

**Verify.** `io_test` round-trips a dimension; `tools_test` checks the displayed length follows a
unit change without moving the geometry.

---

## 10. Sign the Windows builds — P1

**Why.** Every download shows a SmartScreen warning, which costs more first-time users than any
feature on this list wins back. `docs/RELEASING.md` already lists this as a known gap.

**What the situation actually is (checked November 2026).**

- **EV no longer bypasses SmartScreen.** Microsoft's Trusted Root Program removed the EV-specific
  OID in 2024; reputation now accrues from the file hash *and* the publisher identity on the
  certificate. No certificate type grants instant trust, so paying EV prices for a desktop app is no
  longer justified.
- **Signing still matters**, because a consistent publisher identity lets reputation carry from one
  release to the next. Unsigned files rebuild it from zero for every new hash.

| Option | Cost | Notes |
|---|---|---|
| **SignPath Foundation** | free | **Declined** (applied 8 December 2026, answered later that month). Publisher would have shown as "SignPath Foundation", with manual approval per release. |
| **Certum open-source certificate** | ~€49–69/yr | Publisher shows as "Open Source Developer". No official unattended signing path (card or SimplySign). |
| **Azure Artifact Signing** (formerly Trusted Signing) | ~$9.99/mo | No hardware token, OIDC from GitHub Actions, publisher is the maintainer's legal name. **Geography:** organisations in the US, Canada, EU and UK; individuals in the US and Canada only — so not available to an individual maintainer in Argentina. |
| **SSL.com OV + eSigner** | ~$309 in year one | Unattended signing, but needs a long-lived secret (and a TOTP seed) in CI secrets. |
| **Microsoft Store (MSIX)** | free | Store re-signs; no warnings for Store installs. Needs a listing and MSIX packaging, and does nothing for the `.exe` downloaded from GitHub. |

**Recommended order (revised after the decline).** SignPath was first and is gone; the next step is
**Certum's open-source certificate**, which is the only option left that suits an individual
maintainer: about €49–69 a year, the publisher reads "Open Source Developer", and it needs a card or
SimplySign per release rather than a CI secret. Azure Artifact Signing stays out of reach for an
individual in Argentina, and SSL.com's OV offering costs more than the certificate is worth here.
Choose between Certum and living with the warning on the evidence of whether a release ever needs to
be signed unattended.

**Where.** `.github/workflows/ci.yml` (`installer` job), `docs/RELEASING.md`. The policy statement
the application asks for is already written: `docs/CODE_SIGNING.md`.

**State.** The SignPath application was declined, so the workflow stays inert for good unless a
different provider is chosen: every signing step is conditional on `vars.SIGNPATH_ORGANIZATION_ID`,
which will not be set. The steps and the policy statement are kept in `docs/CODE_SIGNING.md`, marked
as not current. What remains is the decision above, a certificate, and — if the flow allows it — a
rewiring of the `installer` job to the new provider.

**Verify.** `signtool verify /pa /v` on the built installer in the job, and a download that no longer
shows the warning — the second half can only be checked by hand over the following releases, since
reputation builds slowly.

---

## 12. Component instancing — decision, not a task

**Why.** `Component` is currently an alias for `Group` (`src/model/document.h`), and
`docs/PROJECT_GUIDE.md` puts reusable instancing out of scope for v1. It is nonetheless the single biggest
productivity jump available: repeated objects, edited once. The model already keeps component
membership separate from groups, so the door was left open on purpose.

**Decision needed.** Whether Workbench 3D wants repeated geometry at all, or stays a sketch tool. If it
does, this is a multi-session kernel and document change (definition, instances, transforms,
selection through instances, save format) and should be planned as its own milestone rather than
slipped into a session.

---

## 13. Undo deltas and picking acceleration — performance debt

**Why.** Already recorded in `docs/STATUS.md` as the deferred fix: undo keeps one deep copy of the whole
model per edit, and picking scans every face. Both are fine at today's model sizes and both will
bite once a model has a few thousand faces.

**What.** Per-command undo deltas (the command already knows what it changed), and a picking
acceleration structure (uniform grid or BVH over faces).

**Verify.** The ceilings from task 3, tightened once the work lands. `perf_test` now measures the
four costs on a 1,020-face model (session 235), so there is a baseline to tighten against.

---

## 14. A push through another solid is not noticed — P1

**Why.** Pushing a face of one solid into a *different* solid moves the face and its walls straight
through it: nothing merges, nothing refuses, nothing is recorded. Measured in session 249: a bar's
end face pushed 0.5 m through a separate block was accepted, the face count did not change, and the
cap ended up past the block. The model then holds two bodies overlapping in space, with faces
buried inside each other and volume counted twice, and later edits and picking have no way to know.

**What.** A guard on the push: if the swept wall would cross another solid's face, refuse with its
own status-line reason. Landing *on* another part's face or edge stays legal — that is the case
session 248 fixed — so the test is crossing, not contact. A real union is out of scope
(`PROJECT_GUIDE` rule 4, no CSG in the modeler's main path).

**Where.** `src/kernel/mesh.cpp` (`extrudeFace`, next to `wallSweepsIntoNeighbour`),
`PushPullRefusal`, `src/tools/tools.cpp` (the refusal text), `src/ui/SpanishText.cpp`.

**Verify.** A kernel test pushing one box's face into another asserts the refusal, the named reason,
and an unchanged model; the existing landing cases must keep passing; `perf_test`'s ceilings on a
1,020-face model say whether the extra test is affordable.

---

## 17. A typed rectangle can become a box — decision

**Why.** The Rectangle tool already accepts `40` for a square and `40,20` for a rectangle. Typing a
third number (`40,20,100`) could make the face and push it 100 mm along the face normal in one step.
It is the draw → extrude loop, just written in one line.

**It is coherent if it stays a shortcut, not a new primitive.** The implementation is the existing
`addFace` followed by the existing push/pull, recorded as one command so one undo removes the whole
box. Things to decide before building:

- **Direction.** The third number pushes along the plane normal on the side the drawn face points
  to. A negative third number pushes the other way, as Push/Pull already allows. The user cannot
  see the normal before the box exists, so this has to be documented rather than inferred.
- **Meaning of two numbers.** One stays a square and two stay a rectangle; only three make a solid.
  There is no fourth number and no per-corner height.
- **No CSG.** The box is a plain extrusion of its own face. It must not merge with, or cut through,
  anything else; a push that would do that keeps Push/Pull's existing refusal.

**Recommendation.** Worth building as a convenience after the current modelling queue, not as a
replacement for Push/Pull. It shortens a common beginner path without adding a second way to model.

**Where.** `src/tools/tools.cpp` (`RectangleTool`), `src/render/Viewport.cpp` (typed-input path and
prompt), `docs/USER_GUIDE.md`, `src/ui/SpanishText.cpp`.

**Verify.** `tools_test` types three dimensions on a fresh rectangle, checks the resulting solid's
face count and volume, checks one undo removes it, and checks a refused push is reported rather
than half-applied. A negative third number is checked in the opposite direction.

---

## 18. SketchUp's navigation and annotation tools — future palette

**Why.** The user reviewed SketchUp Web's tool set. These are useful additions to the drawing loop
and none of them changes the model's geometry, so they are cheaper than they look. They are recorded
here so the descriptions and the order are not rediscovered later; none is planned for the current
queue.

| Tool | SketchUp behaviour | Fit in Workbench 3D |
|---|---|---|
| **Dimensions** | Select an edge, curve or two points to dimension, or drag one to move | Already roadmap item 8: a persistent `Dimension` entity with two anchors, offset and a length that follows the project unit. |
| **Position Camera** | Select the camera position | Click a point and the view stands there looking at the orbit target; a natural use for the existing camera and picking code. |
| **Look Around** | Drag in a direction to turn the camera | A drag mode that orbits from the eye instead of around the target. No new scene state. |
| **Walk** | Click and drag to walk; Ctrl runs, Shift moves vertically/sideways, Alt disables collision | The largest of the four: it needs a ground-following eye, a walk speed and collision against faces. Worth doing only after a camera-state model exists. |

**Deliberately left out.** SketchUp's **Scenes** are outside v1 by `PROJECT_GUIDE` §2: the project has
no named views, styles or animation, and adding them would be a document-format feature, not a
navigation tool.

**Order if taken up.** Dimensions first (item 8 already describes it), then Position Camera and Look
Around together, then Walk. The first three are camera and annotation work; Walk is the only one
that needs new collision queries against the kernel.

**Verify.** Camera moves are already covered headlessly by `camera_test`; a position/look-around
mode adds checks that the eye lands on the picked point and the target stays fixed, and a UI check
that the mode switches and cancels like the other tools. Walk needs a kernel test for the collision
distance to a face before it can be judged.

---

## 19. Grain direction per object — product decision

**Why.** The wood shader can draw long grain and end grain, but the renderer has no idea which way
a board was sawn. It guesses from the connected solid's longest axis. That works for a single plank
or post, but fails where it matters: a frame, a table or any solid made by joining boards is one
connected component with one axis, so each rail's cut ends and long faces cannot all be right. A
near-square block has no axis to guess from at all.

**What.** Store a grain direction per group/component, and optionally per face, instead of deriving
it from geometry:

- A direction vector or a simple axis choice (X, Y, Z, or "pick an edge") on the object.
- The face's finish sample uses that axis; a face close to perpendicular to it shows end grain, the
  rest long grain.
- A UI: a line in the Materials card or the face context menu, applied to the selection or to the
  group/component. A default is filled from the longest axis when the object is first painted.
- Saved in the document, which is a format bump (`kFormatVersion` and a loader guard, as every
  previous entry type did). A face-level override can be added later; the object-level one covers
  most of the value.

**Recommendation.** Do this before adding more species or finishes. Better tones on a wrong grain do
not read as wood; a plain board with the right grain does.

**Where.** `src/model/document.{h,cpp}` (grain on groups/components), `src/kernel/triangulate.cpp`
(`FinishSpace`), `src/render/MeshRenderer.cpp` (shader branch and threshold),
`src/ui/FinishPanel.{h,cpp}`, `src/io/document_io.cpp`.

**Verify.** `io_test` round-trips the direction; `kernel_test` checks that a component's faces get
the stored axis and that only the perpendicular faces request end grain; `render_smoke` renders one
board with the grain along its length and one turned across it and checks the two frames differ.

---

## Not planned

Kept here so the same ground is not re-argued: textures and a material library, sun and shadows,
follow-me, constraints and parametric history, `.skp` import, a plugin API, multi-document tabs,
cloud storage and collaboration, an organic/NURBS modeller. Each is either a second engine or a
distraction from the draw → extrude → assemble loop that `docs/PROJECT_GUIDE.md` §1 defines.
