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

**Next up (December 2026).** Fix item 33 (Windows CI failure) so `dev` is green everywhere.
Then finish item 34 (stronger packer and layout PDF), followed by item 27 (fractional inches)
as input for the CNC/DXF work in item 28.

| # | Task | Kind | Effort |
|---|---|---|---|
| 10 | Sign the Windows builds (deferred) | distribution | S–M |
| 12 | Component instancing (adopted; next milestone) | planned feature | L |
| 22 | Structural load check (exploratory, not committed) | research | L–XL |
| 26 | Cut list reports: kerf and sheet-goods nesting | planned feature | M–L |
| 27 | Standard-size snapping and fractional inches | planned feature | S |
| 28 | 2D outline export to SVG and DXF | planned feature | S–M |
| 29 | Exploded views and assembly steps | planned feature | M–L |
| 30 | Material model, wood movement and hardware list | research | M–L |
| 31 | Improve the parts PDF export | planned feature | M–L |
| 32 | Joint details in the parts document (idea) | planned feature | S–M |
| 33 | Fix the Windows CI failure | correctness | S–M |
| 34 | Finish the sheet layout window: stronger packer and layout PDF | planned feature | M |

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

## 22. Structural load check — exploratory, not committed

**Why.** A woodworker wants to know whether a shelf, bench or TV stand will sag or fail under a
load before building it. This is recorded as a research idea, not a queued feature; nothing in the
roadmap before it is blocked on it.

**What is realistic later.** Not general-purpose continuum FEA and not a certification tool. A
useful first version would be a **board-frame estimate**: boards become 1D beam elements (using
thickness/width/grain, an elastic modulus and density), joints become semi-rigid rotational/axial
springs with simple capacity limits, supports are user-placed constraints, and point or distributed
loads are solved linearly. Results would be deflection and utilisation per member, shown as an
overlay and a table ("estimated sag at this load"), compared with textbook beam cases and simple
shelf/bench fixtures. Boards, joint patterns and board snapping are now in place; this remains a
later optional analysis module outside the core geometry kernel so sketches stay fast and
unchanged, and needs a material model first.

**What is not realistic now.** Predicting real failure precisely (fastener pull-out, glue lines,
grain defects, local crushing), nonlinear buckling/racking, arbitrary mesh or mixed-material
structures, or using the result as engineering certification. A full 3D FEA solver is a separate
product and should not be built into this codebase. If pursued, start with a short research spike
and validate deflection against known beam formulas before exposing any pass/fail claim; treat the
result as an estimate with clear limits.

**Where (if pursued).** A separate analysis module and optional UI panel, reading board/joint
metadata from the document without adding solver state to `src/kernel/`; tests against analytical
beam cases.

**Verify (if pursued).** A simply supported shelf and a cantilever beam match analytical
deflection within tolerance, load placement and supports change the result, a clear "estimate only"
boundary is shown, and the check leaves geometry/undo untouched.

---

## 26. Cut list reports: kerf and sheet-goods nesting

**Why.** Comes directly after the cut list. Kerf only matters once a list exists; nesting matters
for plywood and sheet goods, which the stock presets do not cover yet.

**What.** Add plywood and sheet presets (sizes and thicknesses) to the stock library. Let a part
carry a kerf allowance per saw or blade. Add a simple sheet packer for flat parts: place rectangles
on a sheet size, show the sheets needed, the waste, and any part that does not fit. Keep it a
report and an export step beside the cut list, not a new modelling tool.

**Landed slice 1 (Session 527).** Plywood sheet presets (`Plywood 12/18/25`, 1220 × 2440 mm) in
the Board tool and its card. A shelf packer in `src/model/nesting.{h,cpp}` with rotation and a
kerf gap; `sheetItemsFromParts` takes only board parts. File → **Export Sheet Report…** opens a
window for sheet width, sheet length and kerf (defaults 1220 × 2440 mm, 3.2 mm; remembered in
settings), shows sheets needed, waste and parts that do not fit, and writes a CSV with the sheet
size, kerf, totals, one row per placed piece and a **Not fitting** table. The report is read-only
over the model. Session 538 gave the report the same kerf list and decimal-millimetre rule as
the Sheet Layout window, and made the CSV print a fractional kerf such as `3.2 mm`.

**Still open.** The kerf is one value per report, not stored per part or per saw/blade preset,
and other sheet sizes (4 × 8 ft, MDF, etc.). The drawn sheet layout with hand-entered pieces and
its own CSV export are item 34.

**Where.** Stock presets in the board tool and `.wb` data; report code in `src/ui/` beside the
cut list (`PartsDocument.h/.cpp`).

**Verify.** Two 300 × 200 mm parts on a 1220 × 2440 mm sheet give one sheet; a part larger than the
sheet is reported as not fitting; changing the kerf changes the packed result; the model is
unchanged after a report. (All four are covered by `parts_test` and `ui_test` after session 527.)

---

## 27. Standard-size snapping and fractional inches

**Why.** The cheapest gain after the cut list. Today typed millimetres must be whole numbers, and
inch input has no 1/16" or 1/32" rounding or fractional display.

**What.** Let inch input accept and show fractions (1/2, 1/4, 1/16, 1/32; e.g. `5 1/2"`), round
typed inch lengths to a chosen fraction, and show inch readouts as fractions. Add an optional snap
to standard lumber and sheet sizes so a dragged or typed length can land on the next stock size.
Units still only affect input and readouts; geometry stays in metres.

**Where.** `src/units/units.{h,cpp}` (`parseLength`, `formatLength`), the Measurements box, and
board snapping if a stock-size snap is added.

**Verify.** `units_test` covers fraction parsing and formatting, rounding to 1/16 and 1/32, and
round trips; metre and millimetre behaviour is unchanged.

---

## 28. 2D outline export to SVG and DXF

**Why.** A woodworker with a CNC router or a laser wants a flat outline of a part or a face. Only
STL, OBJ and SKP export exist. This is a bounded export over ordinary geometry and fits next to
the existing exporters; G-code is much later.

**What.** Export a selected face or a flat part's outline (outer loop and holes) as SVG and DXF
2D outlines in the project unit. Keep it a dump of the face loops, like the other exporters.

**Where.** `src/io/` beside `export_mesh`; menu entry under File → Export.

**Verify.** `io_test` exports a rectangle with a hole, checks the loop coordinates and units, and
checks that a mesh exported from the same model is unchanged.

---

## 29. Exploded views and assembly steps

**Why.** Scenes and hidden placements already give the base: a step sequence can be built by hand
with Hide. An explode command would complete it.

**What.** An Explode command that moves the selected parts apart along a direction or from a
centre by a factor, as one undo step (or as a non-destructive scene state if scenes can carry it),
so scenes can store "exploded" and "assembled" views.

**Where.** A new command in `src/tools/` or `src/model/document`; scene state in `src/ui`.

**Verify.** Explode and undo restore the parts; two scenes show assembled and exploded states.

**Note (Session 511).** The parts PDF export already draws an exploded page of the model using
render-only offsets in `renderDocument`; an in-app Explode command and scene state are still open.

---

## 30. Material model, wood movement and hardware list — research

**Why.** Finish is only visual today (colour, texture). Density, cost, expansion and hardness need
a physical material model. Structural load check (item 22) needs the same data.

**What, in order of cost.** (1) A physical material tag on a group or component (species, sheet
goods, density, cost) beside the visual finish. (2) A hardware/BOM list: screws, hinges, slides per
part as metadata beside the cut list. (3) A grain-conflict warning when a joint or glue line
crosses grain. (4) A wood movement calculator (width change from moisture change) using
species expansion data. Each is optional and read-only over the model; do them one at a time.

**Where.** `src/model/` for the material tag and its save format; reports in `src/ui/` beside
item 25.

**Verify.** A tagged part shows its density and cost in the cut list; the movement calculator
matches the published expansion numbers for a known species; a save and reload keeps the tag.

---

## 31. Improve the parts PDF export

**Why.** Session 511 shipped the first test version of File > Export Parts PDF (general view,
parts list, exploded view, one page per part). The user reviewed it and accepted it as a first
test version, but said it needs heavy improvement before it is a finished feature.

**What is still weak.**
- The exploded diagram uses a generic offset from the assembly centre (X/Y by 1.4, Z by 2.4).
  Pieces can still overlap or read in a confusing order. It needs a clear direction per piece or
  per joint, and a settled look that works for tables, boxes and frames, not just the test table.
- The layout was tuned on one dining table. Long parts lists, small parts, pictures of very
  thin boards and many pages need a firmer layout and clearer part views (thin parts still draw
  as strips).
- The PDF text is English only, the title is the file base name and there is no way to set or
  edit the document title, notes or page set.
- Only grouped or component geometry counts as a part. Ungrouped solids need at least a hint.
- The export dialog flow (unit, path, error messages) was not tried live in a running window.
- No cut list, kerf, nesting or material totals yet (items 25 and 26).

**Where.** `src/ui/PartsDocument.h/.cpp`, `src/model/parts.h/.cpp`, and the export action in
`src/ui/MainWindow.cpp`.

**Verify.** A table, a box and a frame each export a clear exploded page with no overlapping
badges; the layout holds with ten or more parts; the document follows the interface language or
has its own text settings; a live click-through of the dialog passes; the PDF stays offline and
read-only over the model.

**Landed (Session 513).** A summary window before the export now lists the project, pieces,
unique parts and page count, warns over 40 pages, and keeps the unit choice. A cancelable
progress window shows the stage (general view, part i of N, exploded view, writing page i of N)
and removes the part-written file when cancelled. The remaining weak points above still stand:
the count and progress only make a large export (652 pages on the Perforated Screen import)
possible to stop, not useful. Session 514 merged the pre-export window and the save window into
one desktop-style export dialog (file name, location with Browse, format, unit, summary, overwrite
prompt, remembered folder) and released the offscreen GL context after each render so the viewport
no longer goes black when an export ends.

---

## 32. Joint details in the parts document (idea)

**Why.** After a dovetail box test the user asked for an option to export the settings and
measurements of the joints, and how each joint works. A parts PDF says what to cut; a joint
note says how the boards meet.

**What (not designed yet).** For each joint group or joint type in the model (dovetail, box or
finger joint, rabbet, groove, dado, half lap, mortise and tenon, router cut), print a block or
page with: the joint type, the two boards it joins, its settings (tail count or pitch, socket
width, depth, angle), and a short how-it-works note with a small diagram. Read from the joint
metadata saved on the group (`.wb` v22) and the ordinary geometry, the same way the parts list
is read; no kernel change. It may fit as an optional page in the parts PDF or as its own export.
The parts list prints finished size only; cut size (with a tenon or dovetail allowance) waits on
this joint metadata.

**Where.** `src/model/` for reading joint metadata into a list beside `parts.h`; layout in
`src/ui/PartsDocument.cpp` or a sibling module; the export action in `src/ui/MainWindow.cpp`.

**Verify.** A dovetail box exports one joint block with the right tail count and dimensions; a
box with two joint types shows both; a model with no joints adds nothing; a save and reload
keeps the joint data.

**State (Session 516).** The user asked about exporting joint measurements and chose to keep it
as an idea for now. What the model holds today: only `isBoard` and `jointPitch` on a group; the
Joint tool knows the preset, width, depth, pattern count, tail/pin widths, angle, fit-evenly and
mate state at cut time, but none of that is saved. First step when picked up: record a joint
entry per cut group (preset, width, depth, socket count, pitch, angle, fit-evenly, mate flag),
bump `.wb` to v23, read it beside `parts.h`, then add the Joints option and page to the PDF.

---

## 33. Fix the Windows CI failure

**Why.** The `windows` job fails on every `dev` push since `19f987d` (29 December 2026, a
`docs/`-only commit); its parent `d91fd32` and `6a593b7` passed. `linux`, `linux-release` and
`sanitizers` pass, so the dev branch is red because of this job. The `Test` step fails
(`ctest -E render_smoke`), the build succeeds. The `windows` job is not covered by the old item 24
(the `linux-release` job), which now passes.

**What.** Read the `windows-test-log` artifact (or `gh run view --log-failed`) from the run for
`aa09903` (run `52660102113`); the artifact API needs a GitHub login, so it was not read on the
machine without one. Then fix the cause in the code or the test. Do not skip a test to get green.

**Where.** `.github/workflows/ci.yml` (`windows` job), test code — cause not known yet.

**Verify.** The `windows` job passes on GitHub after a push to `dev`.

---

## 34. Finish the sheet layout window: stronger packer and layout PDF

**Why.** The user's idea (session 529): a sheet report that is only a CSV means you must open a
spreadsheet to see the layout. A window should show the whole sheet and the cut pieces drawn to
scale, and let the user type the pieces they need without first drawing them in the model. It
should also read the board parts already in the project. The pieces typed in the window should
be addable to the editor, so a plan can become real geometry when the user wants it.

**What.** One window opened from the File menu (or the right rail), read-only over the project
unless the user asks to add pieces to it.
- **Sheet:** a sheet size (the 1220 × 2440 mm preset, other common sheet sizes to be chosen) and
the kerf.
- **Piece list:** rows of name, length, width and quantity; add and remove rows. A button adds
the project's board parts into the list with their quantities (the same `sheetItemsFromParts`
reading the CSV report uses), keeps typed pieces, and refreshes a matching row to the project's
current quantity.
- **Picture:** the sheet drawn to scale with every piece as a labelled rectangle at its place,
rotated when needed; waste shaded; sheets shown as tabs or side by side when more than one is
needed; pieces that fit no sheet listed as not fitting.
- **Better packing:** for a real "best way" view the shelf packer should gain a stronger
rectangle packer (guillotine or maximal rectangles) behind the same `packSheets` output, so the
window, the CSV report and any PDF page all show the same layout.
- **Add to the editor:** pieces from the list can be placed into the open document as board
groups, named from the piece name and clear of existing geometry, as one undo step. The user
chooses which pieces to add (for example the ones placed on the sheet); viewing the layout
never changes the model.
- **Export:** Sheet Layout exports its current pieces, sheet size and kerf as CSV; a PDF page or
print view of the drawn layout is a possible later addition.

**Where.** `src/model/nesting.{h,cpp}` for the packer and its tests; a new window in
`src/ui/` (beside `PartsDocument.{h,cpp}`); the action in `src/ui/MainWindow.cpp`; adding boards
through `Document` (a batch add as one undoable command). No kernel change.

**Verify.** Two 300 × 200 mm pieces typed in the window show on one sheet inside the kerf
border; a piece larger than the sheet is listed as not fitting; the project-parts button adds
missing board parts and refreshes quantities; changing the kerf changes the layout; Add to the
editor creates the pieces as grouped boards in one undo step and a save and reload keeps them;
viewing or exporting the layout leaves the model unchanged; Export report writes the current
pieces, sheet size and kerf and remembers the folder.

**Plan (Session 530).** The user wants a 3D layout too, but agreed to start with a 2D view to
see how it behaves. **Slice 1** is the 2D window: resizable, non-modal, opened while modelling;
sheet size (width, length, thickness) and kerf; piece list typed in; Use project parts button;
scaled 2D drawing of the sheet with labelled pieces and waste; Add to editor as one undo step.
Slice 1 uses the existing shelf packer. **Slice 2** adds a 2D/3D switch: 3D draws the chosen sheet
as a thin board with each piece as a flat box at its packed place, reusing the camera and mesh
renderer; it shows one sheet at a time (a sheet picker) and takes the piece thickness from the
sheet thickness field. A stronger packer stays a separate later step.

**Landed slice 1 (Session 530).** `SheetLayoutWindow` (`src/ui/SheetLayoutWindow.{h,cpp}`), opened
from File -> Sheet &Layout… as a non-modal window over the live document. It has the sheet
width, length, thickness and kerf fields (prefilled with 1220 x 2440 x 18 mm, kerf 3 mm), the
piece table (Name, Length, Width, Qty) with Add piece and Remove, the From project button
(`sheetItemsFromParts`), the scaled 2D sheet drawing with labelled pieces, waste shade and
not-fitting list, the sheet picker when more than one sheet is needed, the sheet count and
waste percent readout, and Add to editor, which adds every listed piece copy as a named board
(`Document::addBoards`, one undo step) clear of the model bounds. The window starts from the
project's board parts when there are any. Verified by `ui_test` (layout, not fitting, narrow
sheet, add to editor, one-step undo/redo, grab) and by an offscreen render checked by eye.

**Landed slice 2 (Session 531).** The 2D/3D switch: two checkable buttons (2D, 3D) on the
window's top row swap the right side between the flat drawing and a 3D view of the chosen
sheet. The 3D view builds the sheet as a thin board and each piece placed on it as a flat box
(piece and sheet thickness from the Thickness field) in a scratch document, takes the
`renderDocument` mesh, colours the sheet like the waste area and the pieces like the flat
drawing from the active theme, and renders it offscreen with `MeshRenderer` through a
turntable `Camera`. The sheet picker selects which sheet is shown; drag orbits, the wheel
zooms, a double-click returns to the three-quarter view. If OpenGL is unavailable the view
shows a message and the flat view still works. Verified by `ui_test` (switch, stack page,
grab, rendered property) and by an offscreen 3D render checked by eye.

**Follow-up (Session 532).** From the user's trial of the window: each piece row now has its own
colour (golden-ratio hue, shown as a swatch in the table and used for the same row in the 2D and
3D views); the sheet and piece colours were lifted for the dark theme so both read clearly; the
thickness and kerf fields became editable lists of the common sizes (thickness 3–30 mm, kerf
0–5 mm); Add to editor now adds only the selected rows (all copies of each), and the main window
zooms to fit right after the add so the new boards are visible at once. Verified by `ui_test` and
by offscreen renders of both themes in 2D and 3D.

**Follow-up (Session 533).** The kerf list now uses realistic values (1.2, 1.6, 2.2, 2.3, 2.9,
3.2, 3.4, 3.5, 3.6, 4.4 mm; default 3.2 mm) and keeps fractional millimetres through a new
optional `decimals` argument on `wb::formatLength`/`wb::formatNumber` plus a kerf-specific typed
parser. The colour square was replaced by a soft row tint across the table, keeping the same
piece colours in the 2D and 3D views. The main window now rebuilds the viewport mesh before
zooming after Add to editor, because the cached mesh was not refreshed until a tool change.

**Follow-up (Session 540).** Sheet Layout gained **Export report…**, which writes the current
piece list, sheet size and kerf through the shared CSV writer, with the project name as the
default file name. The File -> Export Sheet Report menu entry still reads only project board
parts. Session 541 added `defaultReportFileName()` and `exportReportTo()` so the button flow
adds `.csv`, remembers `export/sheetFolder`, shows the exported note, and keeps the project
base name current when the project path changes. Verified by `ui_test`: the window report
includes typed pieces, not-fitting pieces, the window's sheet size and its fractional kerf,
and follows changes to those settings; the button, default names, folder, status note and
empty-list refusal are covered.

**Still open:** the stronger rectangle packer behind `packSheets`, and the optional print or
PDF page of the drawn layout.

---

## Not planned

Kept here so the same ground is not re-argued: textures and a material library, follow-me,
constraints and parametric history, a plugin API, multi-document tabs, cloud storage and
collaboration, an organic/NURBS modeller, non-destructive joinery modifiers, a "build a cabinet"
wizard or parametric cabinet templates, AR preview, sharing, and a template marketplace. Each is
either a second engine or a distraction from the draw → extrude → assemble loop that
`docs/PROJECT_GUIDE.md` §1 defines.
