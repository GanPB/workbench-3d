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
| 10 | Sign the Windows builds (deferred) | distribution | S–M |
| 12 | Component instancing (adopted; next milestone) | planned feature | L |
| 13 | Export scenes and hidden visibility to SketchUp | `.skp` symmetry | S–M |
| 14 | Nested annotations inside components and groups | `.skp` symmetry | M |
| 15 | Loose lines and vertices in selection | selection consistency | S–M |
| 16 | Hide rest of model while editing a component | editing UX | S–M |
| 17 | Autosave and crash recovery | durability | M |

---

## 10. Sign the Windows builds — deferred until there is a user base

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

**Decision (December 2026): deferred.** There is no user base yet, and SmartScreen reputation only
matters once downloads exist. Paying for a certificate and setting up release signing is
premature; unsigned releases stay as they are and a certificate can be bought later without
changing the app. Revisit this item when release downloads or Windows user feedback justify the
cost, or when an unattended signing flow becomes necessary.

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

## 12. Component instancing — adopted, next milestone

**Why.** Reusable instancing is the single biggest productivity jump available: repeated objects,
edited once. The first slice landed in session 345: a component definition can carry linked
transformed placements, rendered/exported everywhere and saved in `.wb` v16; repeated top-level
SketchUp definitions now import as linked placements and `.skp` export writes them back. The
placements are first-class in the viewport tools and covered by the bounded performance check;
nested definitions and face-less assemblies landed in session 355 with `.wb` v18 and nested
SketchUp import/export. The fixture sweep against OpenSKP's 131 files was re-run against the
nested importer (session 356): 130 exact expanded face-count matches, 0 load failures, 0 invalid
meshes (only the known 2-face loss in `coedge_orientation_regression.skp`). **Session 369:** Make
Unique now handles definitions with nested children and face-less assemblies, nested placements
clone into their parent's frame, and both tracked real sample models round-trip through `.skp`
export/import with identical face, definition, placement, softened-edge and render counts. What
remains is real SketchUp smoke tests in the application.

**Decision (December 2026): adopted.** Workbench 3D will support reusable component instancing.
The first bounded step is **linked copies of groups**: one shared face set with multiple
placements/transforms, edited through any copy and updating all of them. That proves the definition,
instance, transform and edit-through model without committing to nested definitions or component
browsers in the first pass. Full milestones after that, in order:

1. Definition + placements (one face set, several world transforms), edit-through, undo/redo and
   `.wb` save/load — **landed (sessions 345–347)**: `InstanceTransform` + `ComponentInstance`,
   `renderDocument` expands copies for viewport/export/thumbnails, format v16/v17 round-trips, bounds
   cover copies, the Groups & Components panel adds a linked copy, and linked placements are picked,
   hover-highlighted per copy, moved/rotated/scaled and deleted as one object from the viewport
   tools (one undo step each; definition geometry untouched). Placement scale handles and eraser
   support landed in session 350: the Scale tool shows the six world-axis handles around a
   selected placement's transformed box, and the Eraser hovers, marks and deletes a placement as
   one object without touching the definition (one undo step per stroke). **Landed (session 353):**
   selected placements duplicate via the Move tool's Alt-copy gesture or Copy/Paste (sharing the
   definition, keeping the placement name, one undo step; a pasted placement whose definition was
   removed is skipped). **Landed (session 355):** nested placements (`parentId`,
   `baseOccurrence`, relative transforms), face-less assembly definitions (`createEmptyComponent`,
   pruning while children remain), recursive rendering/picking/bounds/explode/copy/paste/erase,
   base-occurrence protection, `.wb` v18 round-trip, and nested SketchUp import/export.
2. Components panel/list showing definition name and instance count; create/rename/explode; list
   and remove individual placements; SketchUp's component edit through a copy — **landed (session
   348)**: components show total placement counts, each linked placement has an indented row with
   select/remove, viewport selection mirrors to the placement row, and right-clicking a placement
   offers Edit Component on the shared definition. **Landed (session 352):** placement rows can
   be renamed (`.wb` v17 per-placement name, also SketchUp instance names) and exploded into
   independent geometry at the copy's world transform in one undo step, leaving the definition
   and other copies alone.
3. `.skp` importer keeps OpenSKP definitions and instances instead of flattening them — **landed
(session 355)**: top-level and nested definitions become Workbench component definitions and
linked/nested placements, with base geometry baked at the first occurrence and other occurrences
keeping relative transforms; **session 368** added nested SketchUp group trees and repeated groups
through the same definition/placement path; `.skp` export writes the same nested definition graph
children-first and includes empty assembly definitions with children.
4. Nested definitions — **landed (session 355)** as above; there is no separate flat-only
   contract any more. **Session 369:** Make Unique clones nested definitions and face-less
   assemblies, including nested placements in their parent's coordinate frame.
5. **Remaining:** real SketchUp smoke tests — open exports from SketchUp 2017–2026 and import real
   sample models on target platforms. The tracked sample round-trip (Pallet and Perforated Screen)
   is clean locally; covering application exports and target platforms is still open. The session 370
coplanar-triangle merge lowers the raw imported face counts (Pallet 540 → 186, Perforated Screen
4,532 → 2,246) while the exported/re-imported counts stay identical.

**What to expect.** This was a multi-session kernel/document change, not a casual feature: it
touches mesh ownership, transforms, picking, selection remapping, undo deltas, groups UI and the
`.wb` format. The definition/instance model is now in place; new code and tests must keep that
door open (do not bake a second notion of component membership into unrelated tools).

**Verify.** `kernel_test`/`tools_test` cover edit-through updating every instance, picking and
transforms under rotation/scale, placement scale handles, eraser deletion, rename, explode,
duplication and clipboard copy/paste, undo/redo of definition edits and placement moves, independent
placement deletion, nested rendering/picking/bounds/explode/copy/prune/base protection, and `.wb`
round-trip; `io_test` covers v16/v17/v18 round-trips, malformed nested data and nested SketchUp
import/export round-trips; `perf_test` guards edit/pick costs with many instances.

---

## 13. Export scenes and hidden visibility to SketchUp

**Why.** SketchUp saved pages import as Workbench scenes and hidden placements import as hidden
placements, but `.skp` export currently drops both. Exporting a model and opening it in SketchUp
loses its saved views and visibility state, so the round trip is one-way for scene setup.

**What.** Write each `Scene` as a SketchUp page with its camera (target, distance, yaw, pitch,
perspective/parallel and visible height); Workbench's fixed Z-up means SketchUp's up vector is
written as world Z. Carry the document's hidden placements and each scene's hidden instance set
through the export (extending the vendored OpenSKP builder if it does not expose page or hidden
controls yet). Scene renames and removals remain ordinary Workbench edits.

**Where.** `src/io/export_skp.cpp`, `src/io/import_skp.cpp`, `tests/io_test.cpp`, and the vendored
OpenSKP builder sources if needed.

**Verify.** A round-trip fixture with perspective and parallel scenes, a hidden placement and a
scene-specific hidden set: export to `.skp`, inspect the parsed file for the pages/hidden flags,
then re-import and compare scene names, camera values, projection, ortho height and hidden set.

---

## 14. Nested annotations inside components and groups

**Why.** Root-level guides, points, dimensions and labeled text map to SketchUp entities, but
annotations owned by a component or group definition are still dropped on import and export.
**What.** First decide how Workbench represents annotation ownership (a definition-owned
annotation list or a link from root annotations to the owning definition). Then write definition
annotations inside that definition's builder in definition-local coordinates and import them back
with the definition transform, preserving leader text, dimension anchors/offset vectors and guide
endpoints. Root-level annotations stay on the root builder.

**Where.** `src/model/document.{h,cpp}` (if ownership is added), `src/io/import_skp.cpp`,
`src/io/export_skp.cpp`, `tests/io_test.cpp`.

**Verify.** A fixture with a group and a nested component each holding a label, dimension and
bounded guide: round-trip export/import and check transformed anchors, text, dimension vectors
and guide endpoints, plus existing root annotation coverage.

---

## 15. Loose lines and vertices in selection

**Why.** Loose lines are inferable and can be moved, copied, rotated and erased, but they are not
part of edge/vertex selection, and box selection catches faces and edges but not vertices. That
makes the selection rules inconsistent between tools.

**What.** Let a click or box select loose line segments as segment selections and vertices as
vertex selections, with the same whole-group resolution, hover cue and additive toggling faces
and edges use. Keep copy/paste and Move/Rotate/Scale on the existing paths.

**Where.** `src/tools/tools.cpp` (`SelectTool::hover`, `click`, `boxSelect`), `src/render/Viewport.cpp`
if new hover cues are needed, `tests/tools_test.cpp`.

**Verify.** Tools tests that click and box-select loose lines and vertices, toggle them
additively, move/copy/delete them, and check that grouped geometry still selects as a whole.

---

## 16. Hide rest of model while editing a component

**Why.** Edit Component keeps the rest of the model visible for snapping, but on dense imported
assemblies it gets in the way. A display toggle like SketchUp's "Hide Rest of Model" makes editing
one definition much easier without changing the document.

**What.** Add a persisted Settings toggle that, while a component edit is open, hides or dims
faces and edges not belonging to the active definition (outer geometry and other placements),
while keeping snapping/inference available if dimmed. It changes only rendering/picking cues, not
model visibility or undo history. Leave the edit immediately and the model returns to normal.

**Where.** `src/render/Viewport.{h,cpp}`, `src/model/document_render.{h,cpp}` if the render mesh
needs a filter, `src/ui/MainWindow.cpp`/`SpanishText.cpp`, `tests/ui_test.cpp`, render smoke as
needed.

**Verify.** UI test toggles the action during a component edit and checks the render/render
filter hides non-active geometry, that leaving edit restores it, and that inference still works
when dimmed; persisted setting round-trips.

---

## 17. Autosave and crash recovery

**Why.** Workbench owns the user's model in `.wb`; an unexpected close currently loses every
change since the last manual Save. The roadmap's ordering rule puts file durability before new
content.

**What.** While a document has unsaved changes, write a recovery snapshot on an interval (to a
per-document recovery path, distinct from the user's file) and clean it up after a successful
Save or normal close. On the next launch, detect a stale recovery snapshot and offer to restore
it as an unsaved document bearing the original path/name. The snapshot is the existing `.wb`
serialization; undo history need not survive.

**Where.** `src/io/document_io.{h,cpp}`, `src/ui/MainWindow.{h,cpp}`, `tests/io_test.cpp` and a
small recovery-selection helper testable without a window.

**Verify.** IO tests round-trip a snapshot, refuse/keep malformed recovery files safely, and check
stale-vs-clean cleanup logic; a UI test simulates a dirty document, writes a snapshot and offers
restore without touching the original project file.

---

## Not planned

Kept here so the same ground is not re-argued: textures and a material library, follow-me,
constraints and parametric history, a plugin API, multi-document tabs, cloud storage and
collaboration, an organic/NURBS modeller. Each is either a second engine or a distraction from
the draw → extrude → assemble loop that `docs/PROJECT_GUIDE.md` §1 defines.
