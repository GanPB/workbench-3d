# Workbench — Status

## Session 435 — Multi-select recent projects on the start window

- **Selection (`src/ui/StartWindow.{h,cpp}`).** Each recent card now carries a
  check box in the top-left corner of its preview, shown on hover like the
  delete control and kept visible on a checked card. Checking one or more cards
  opens the bulk options in the right-hand column below **Open project…** with
  a balanced gap: checked count, **Select all** / **Clear selection**, **Remove
  from List** and **Delete Files…**. Clicking a check box toggles that card;
  while any card is checked, clicking a card body also toggles its check and
  double-clicking does not open the project. The list keeps its ordinary
  single-selection mode, and a checked card is drawn with its normal surface, a
  filled accent tick box and a light veil over the thumbnail only — no blue
  fill over the card or picture. Both bulk actions ask once for confirmation,
  act only on the checked cards, then clear the checks and rebuild the list.
  Escape clears the checks without closing the start window. Single-card delete
  actions share the same confirmation and file/list logic.
- **Text and docs (`src/ui/SpanishText.cpp`, `docs/USER_GUIDE.md`).** Added
  Spanish entries for the count, labels, confirmations and failure warning, and
  documented the check boxes and bulk options in the start window section.
- **Tests (`tests/ui_test.cpp`).** Extended the start-window check to cover the
  thumbnail check box appearing on hover and its accent tick pixels, the light
  thumbnail veil (not blue or heavily darkened), click toggling from both the
  check box and card body, several checked cards, double-click staying put,
  bulk options opening below Open project, Select all / Clear selection, Escape
  clearing the checks, and cancelling and confirming both bulk Remove from List
  (files stay on disk) and Delete Files (files removed), including the list and
  card refresh.
- **Verified.** Debug build clean; `language_test` passed; `ui_test` all checks
  passed. Not viewed in the desktop app.

## Session 434 — A click at the move's base point accepts the move

- **Move (`src/tools/tools.cpp`).** When the selection is already following
  the pointer and the second click lands back at the base point (within
  `kWeldTolerance`), the gesture now ends where it stands: a live drag is
  cancelled back to its start with no undo step, a copy gesture creates
  nothing, and the tool clears `hasBase_`, the pre-drag mesh flag, the board
  snap and the preview so the object is released.
- **Tests (`tests/tools_test.cpp`).** New `moveClickAtBaseAcceptsTheMove`
  checks the pick, the live drag, the second click releasing the object, the
  geometry staying put, no undo step, and the same release with Alt copy held.
- **Verified.** Debug build clean; `tools_test` passes the new checks and
  keeps only the same 33 pre-existing demo-board failures from the local
  `projects/box_joint_router_demo.wb` edit; `ui_test` all checks passed;
  `render_smoke` passed. Not viewed in the desktop app; check the second click
  by hand.

## Session 433 — Readable joint preview inside the board

- **Preview colours (`src/render/Overlay.h`, `src/render/Viewport.cpp`).**
  The joint preview's hidden walls and floor were a pale tan dashed line that
  nearly matched light oak. The non-mate mouth is now the same amber as the
  other creation previews; the hidden cavity gets a translucent dark orange
  fill (`alpha 0.42`) under bright orange dashed edges, with shorter gaps
  (`stride 1.4`) so the depth stays visible. A mate cut keeps emerald, with a
  brighter emerald line and darker emerald fill. The colours live in
  `wb::overlay` so the viewport and the render check share them.
- **Fill geometry (`src/tools/tools.{h,cpp}`).** `JointTool` now exposes
  `depthPreviewFaces()`: the walls and floor of every previewed footprint
  (single preset or repeated pattern) as triangles, cleared with the rest of
  the preview.
- **Docs (`docs/USER_GUIDE.md`).** The Joint section now says the mouth is
  amber, green for a mate, and describes the shaded hidden cavity with dashed
  depth lines.
- **Tests.** `tools_test` checks the fill triangle count and that its vertices
  stay between the face and the cut's depth, and that leaving the face clears
  it. `render_smoke` now uses the shared preview colours and checks that the
  cavity centre warms up when the fill is drawn; the dashed check samples exact
  pixels so tight dashes are still measured. `tools_test` still reports the 33
  pre-existing demo-board failures from the local `projects/box_joint_router_demo.wb`
  edit; no new failures. `render_smoke` passed and its frames were inspected.

## Session 432 — Alt + trackpad sizing works with the Mac Control key

- **User report.** With Touchpad selected and Fit evenly off, Shift + swipe
  and Ctrl + swipe did not change the dovetail values on the user's machine
  (Arch Linux). The user then noticed sizing had moved to Alt + swipe; Shift
  and Ctrl stay with the camera gestures by request, so no further change was
  made. The Mac Control/Command fix and the status hint stay for Mac users.
- **Ctrl is now Control or Meta (`src/render/Viewport.cpp`).** On macOS Qt
  reports the Control key as `MetaModifier` (and Command as
  `ControlModifier`), so **Alt + Ctrl + swipe** never reached the depth branch
  there. `ctrlDown` now accepts both, for the touchpad swipe and the mouse
  wheel. Alt + swipe still sizes the width and Alt + Ctrl + swipe the depth.
- **Transposed deltas.** With Shift held, Qt on macOS can report the scroll on
  the x axis. A whole notch now counts on either axis, and the joint sizing
  step falls back to x when y is zero (pixel or angle delta), so a Shift wheel
  or Alt + swipe still sizes the joint. This also stops a Shift-transposed
  wheel from being read as a fine swipe when Touchpad is selected.
- **On-canvas hint.** While the Joint tool hovers a face with Touchpad
  selected, the status bar appends "on a touchpad, Alt + swipe sizes it and
  Alt + Ctrl + swipe deepens it". Spanish entry added in
  `src/ui/SpanishText.cpp`; `docs/USER_GUIDE.md` notes the Mac Control/Command
  equivalence and the status hint.
- **Tests (`tests/ui_test.cpp`).** The joint wheel block now starts on Mouse
  (the earlier swipe tests left Touchpad on), and adds checks for Meta+wheel
  depth, a Shift x-axis wheel widening, and Alt + Meta + swipe deepening.
- **Verified.** Debug build clean; `ui_test` all checks passed;
  `language_test` passed. Still not tested by hand on the user's trackpad.

## Session 431 — Alt + swipe sizes a hovered joint on a touchpad

- **Sizing moved to Alt on a touchpad (`src/render/Viewport.cpp`).** Session 430
  gave Shift + swipe over a joint face back to the camera pan, which also took
  away the only way a touchpad sized a joint. Over a hovered joint face a
  touchpad now uses Alt (Option): **Alt + swipe** changes the width or, on a
  repeated pattern, the socket count or the finger and gap widths; **Alt + Ctrl +
  swipe** changes the depth. Shift + swipe stays a pan gesture over any board or
  joint preview. A wheel still uses Shift and Ctrl, so a mouse is unchanged.
  The swipe step is read from the pixel delta (40 px per millimetre, the same
  rate as before) and falls back to a fine angle delta when no pixel delta is
  reported.
- **Hints and docs.** The Joints card hint and the Joint tool guide name the
  touchpad gesture; `docs/USER_GUIDE.md` has it in the gesture rule, the tool
  table and the joint sizing paragraph. Spanish entries updated in
  `src/ui/SpanishText.cpp`.
- **Tests (`tests/ui_test.cpp`).** Added checks that Alt + a touchpad swipe
  widens a hovered joint, Alt + Ctrl + swipe deepens it, and neither moves the
  view. The earlier Shift + swipe pan check and the mouse wheel checks still
  pass.
- **Verified.** Debug build clean; `ui_test` all checks passed;
  `language_test` passed. Not tested by hand on a trackpad; confirm that the
  desktop delivers Alt + swipe to the canvas as a wheel event on your machine.

## Session 430 — Measurements box Escape and trackpad pan over joints

- **Committed the Mate cut/card work as `320f398`.** All Session 428 and 429
  files are in; the pre-existing local edits to
  `projects/box_joint_router_demo.wb` and the `mateCamera` hunk in
  `tests/tools_test.cpp` were left out of the commit.
- **Escape leaves the measurements box (`src/ui/MainWindow.cpp`).** The box is
  named `measurementsBox` and watched by the window's event filter. Escape
  clears the typed text (which also drops the live preview) and returns keyboard
  focus to the canvas, so tool keys work again without clicking outside.
- **Trackpad pan over a joint (`src/render/Viewport.cpp`).** The Shift/Ctrl
  wheel shortcut for sizing a hovered joint now runs only for wheel notches.
  A touchpad's Shift + swipe stays a pan gesture even while the cursor is over
  a joint face, where it used to be read as the joint width change. The
  touchpad/whole-notch classification was moved above that branch so both paths
  share it. Mouse Shift+wheel over a joint face still sizes the joint by
  design, and middle-drag pan is unchanged.
- **Docs (`docs/USER_GUIDE.md`).** Noted Escape in the Measurements box and
  that Shift + swipe still pans over a board or joint preview.
- **Tests (`tests/ui_test.cpp`).** Added checks that Shift + a touchpad swipe
  over a hovered joint face pans without resizing the joint, and that Escape
  clears the measurements box and hands the window's focus back to the canvas.
- **Verified.** Debug build clean; `ui_test` all checks passed;
  `language_test` passed. Not tested by hand on a trackpad; check the swipe
  gesture in the desktop app.

## Session 429 — Visible Mate cut button and clearer card sections

- **Mate cut is a button now (`src/ui/JointsPanel.{h,cpp}`).** The checkbox is
  gone. A full-width **Cut matching pins (M)** button (fingers for a box joint)
  sits on its own row after a divider. It is disabled with a dashed border until
  a primary pattern cut exists, then unlocks with an accent outline. Clicking it
  checks it solid accent, shows an accent banner saying **Mate cut is on: click
  the mating board to cut the pins**, and still works the same as before through
  `mateModeChanged` / `setJointMateMode`. Pressing **M** still toggles it.
- **Mate state on the canvas (`src/render/Viewport.cpp`, `src/tools/tools.cpp`).**
  While mate mode is armed, the joint preview and depth lines draw in emerald
  instead of the model ink, the canvas shows an emerald badge naming the mode
  and piece, and the status prompt says "Joint: mate cut - ... matching half".
- **Card layout (`src/ui/JointsPanel.cpp`, `RouterPanel.cpp`, `BoardsPanel.cpp`,
  `FinishPanel.cpp`).** Added small section captions (Joint type, Preset,
  Pattern, Bit, Stock) and hairline dividers between the choice grid and the
  fields below; the family buttons read as tabs with an accent label when
  chosen, the third family spans the row, disabled spin fields dim visibly, and
  the Materials card separates its categories with the same hairline.
- **Docs and translations (`docs/USER_GUIDE.md`, `src/ui/ToolGuideDialog.cpp`,
  `src/ui/SpanishText.cpp`).** Updated the Joints section, the guide cards and
  the Spanish table for the new labels, button, tooltips, banner and prompt.
- **Tests (`tests/ui_test.cpp`).** The card checks look for the `jointMate`
  button, its family-specific label, the unchecked-but-enabled unlock, the
  checked state after arming, and the banner showing and hiding with mate mode
  and undo.
- **Verified.** Debug build clean; `ui_test` all checks passed;
  `language_test` passed; `tools_test` keeps only the same 33 pre-existing
  demo-board failures from the locally modified
  `projects/box_joint_router_demo.wb` (left untouched). Not viewed in the
  desktop app; check the new card layout, button and badge by hand.

## Session 428 — Clearer Mate cut flow after a pattern cut

- **No auto-arm (`src/tools/tools.cpp`).** The first pass turned Mate cut on by
  itself after a primary pattern cut. The user rejected that: with Mate cut
  checked right away, a second set of tails would be read as a mate cut. The
  tool file is back to the committed cut logic, so Mate cut stays unchecked and
  the user can draw more primary tails whenever they want.
- **Unlock, not check (`src/ui/JointsPanel.cpp`, `src/ui/MainWindow.cpp`).**
  The Mate cut box stays locked (disabled) until a primary pattern cut exists in
  the current family, then unlocks unchecked. The user ticks it, or presses M,
  to cut the matching half. The checked box uses the accent colour and bold
  text; its tooltip explains the locked, unlocked and on states; the card hint
  says Mate cut unlocks after the first pattern cut. Spanish entries updated.
  `MainWindow::syncJointsPanel` sets availability before the checked state,
  because the availability call unchecks a box it would disable.
- **Docs and guide (`docs/USER_GUIDE.md`, `src/ui/ToolGuideDialog.cpp`).**
  Updated the Joints section and the Dovetails and Box joint guide cards.
- **Tests (`tests/tools_test.cpp`, `tests/ui_test.cpp`).** Checks that Mate cut
  unlocks after a primary cut and after the first custom tail while staying
  unchecked, that it stays on after the matching half is cut once checked, and
  that the card box is enabled and unchecked after the primary cut.
- **Verified.** Debug build clean; `ui_test` all checks passed;
  `language_test` passed; `tools_test` passes the new checks and keeps only the
  same 33 pre-existing demo-board failures from the locally modified
  `projects/box_joint_router_demo.wb` (left untouched). Not viewed in the
  desktop app; check the accent styling, the tooltips and the hint by hand.

## Session 427 — Tenon preset for the Mortise

- **Feature (`src/tools/tools.{h,cpp}`, `src/model/document.{h,cpp}`,
  `src/ui/JointsPanel.cpp`, `src/ui/SpanishText.cpp`).** Added a seventh single
  joint preset, **Tenon**, next to **Mortise**. It leaves a centered tongue on
  the clicked face with the mortise footprint: four Width units long and one
  Width thick, where Width matches the mortise's cutter width. Depth sets the
  tongue length; the face is cut back by that much around the tongue. The cut
  pushes the face in by Depth, splits it around the tongue footprint, then
  pushes the tongue back out, all inside one undo step.
  `Document::cutTenon` is the new command path. The Tenon prompt and Spanish
  entries are added.
- **Tests.** `tools_test` covers the preset cycle and a new
  `tenonJointLeavesACenteredTongue` check: the removed volume matches a 48 x
  12 mm tongue 25 mm long, the mesh stays valid, and one undo restores the
  board. `tools_test`, `ui_test`, `language_test` pass; `kernel_test` and
  `router_corner_probe` still pass from session 426.
- **Next session idea (from the user).** After the user draws the tails, unlock
  Mate cut automatically and let it stay on for the matching pins, so the user
  does not have to check and uncheck Mate cut by hand. Not implemented yet.

## Session 426 — Router corner seam cleanup

- **Fix (`src/kernel/mesh.cpp`).** Router cuts left the trimmed and prism-clipped
  surfaces split into many adjacent coplanar faces. Their shared edges drew as
  a crosshatch of extra lines in the corner. `routerEdge` now remembers the
  faces before the cut and merges coplanar faces only among those it created or
  changed, so pre-existing coplanar edges elsewhere are untouched. The corner
  now shows only the profile edges and the miter seam.
- **Tests.** `routerCornersStayClosed` checks that no coplanar seam remains
  after a two-edge corner cut for every bit. `kernel_test`, `tools_test` and
  `router_corner_probe` pass (`valid=1`, `free=0` for all eleven bits).
- **Verified.** Offscreen edge rendering of the two-edge Double Roman, Cove and
  Roman ogee corners shows the crosshatch gone; face merging did not change
  volumes or closure.

## Session 425 — Double Roman two-edge corner fix

- **Fix (`src/kernel/mesh.{h,cpp}`).** Router cut records now keep the edge
  endpoint positions as a fallback when the cut itself removes those corner
  vertices. The near-cut test uses those fallback positions and a weld
  tolerance, so a cut at a corner trimmed back exactly by the earlier cut's
  reach still finds the old void prism. Roman ogee and Double Roman now use
  the same prism-void clipping as Round nose, Cove and 120 V-groove. This
  removes the old closure fan and leaves the two curved strips trimmed to each
  other at the corner.
- **Tests.** `kernel_test` adds a Double Roman adjacent-corner check: the
  remaining solid volume equals the box minus both swept profiles plus their
  overlap. `kernel_test`, `tools_test`, `ui_test` and `language_test` pass;
  `router_corner_probe` reports every bit `valid=1`, `free=0` with both cuts
  succeeding.
- **Verified.** Ray-cast occupancy at 72^3 samples shows no mismatch at a
  two-edge corner for Double Roman, Cove and Roman ogee. A twelve-edge probe
  (20 mm size, 15 mm depth) cuts 8/12 for Cove, Roman ogee and Double Roman
  (the last four refuse with RebuildFailed) and 12/12 for Mortising; the
  earlier 20 mm Mortising probe refused two edges.

## Session 424 — Router profile review and Joint options review

- **Router profiles (`src/kernel/mesh.cpp`, `src/tools/tools.cpp`,
  `src/ui/RouterPanel.cpp`).** Dovetail treats `size` as the widest cutter
  diameter and narrows the mouth by the flare; a tiny inward nudge at the
  bottom corner keeps a square cutter (`size == depth`) from failing the
  adjacent miter. Round nose keeps radius = size/2 and clips a shallow pass to
  a flat floor. 120 V-groove uses the angle as the wall angle from the surface
  and clamps the apex to depth and half-size; default depth is 3 mm. Cove uses
  radius = size/2 and clips shallow passes; default depth is 6 mm. Roman ogee
  is an S-curve of two elliptical quarter arcs inside size x depth, and Double
  Roman is a monotone wavy S inside the same bounds. The Dovetail angle field
  caps at 45 degrees. Curved corner strips for Round nose, Cove and 120
  V-groove subtract the previous cut void built from its stored profile.
- **Joint options review (`src/tools/tools.{h,cpp}`, `src/render/Viewport.cpp`,
  `src/ui/JointsPanel.cpp`, `docs/USER_GUIDE.md`).** Mate mode now shows the
  primary pattern's count, widths, angle and fit setting instead of editable
  live values that the mate cut ignored; those controls are disabled while
  Mate cut is checked, and a mate cut uses the primary socket count for group
  pitch. Docs correct the single-preset count to six and list Mortise.
- **Verified.** `kernel_test`, `tools_test`, `language_test`, `ui_test` pass;
  `router_corner_probe` reports every bit valid=1, free=0 with both adjacent
  cuts succeeding. Ray-cast occupancy probes show exact two-edge corner
  occupancy for nine bits, 8/21,952 cells off for Cove, 57 off for Roman ogee
  and 28 off for Double Roman. All twelve edges route for eight bits; Cove and
  Double Roman refuse four edges and Mortising refuses two when the earlier
  cut opening makes subtracting the next prism fail. Curved bits also leave
  more faces than straight bits after twelve cuts.

## Session 421 — Review fixes: router records and corner closure

- **Records follow geometry (`src/kernel/mesh.{h,cpp}`).** `RouterCutRecord` now
  stores the stable ids of the cut edge's end vertices, not world positions. A
  record is resolved through `vertexIndexById`, so it survives a move, is
  ignored when an end vertex is deleted, and is dropped by `Mesh::clear()` (which
  used to leave stale records after a new document).
- **Fit relaxation matches its comment.** The corner fit test is skipped only
  when the new profile extent is no larger than the recorded cut reach (was
  twice the reach).
- **Rim closure stays on the cut.** Free loops that contain an edge the mesh
  already had before the cut are left alone, so an opening or open border near
  the cut is not capped. After the closure, any remaining new free half-edge
  refuses the cut with `RebuildFailed` instead of saving an open mesh.
- **Cleanup.** Removed the dead `CornerSeam` refusal and its English/Spanish
  text, the unused `centroid` and the always-true `addCap` return path.
- **120 V-groove.** Default angle is 30 degrees so the walls leave the surface
  at 30 degrees each and the included V is 120 degrees, as the name says. The
  profile clamps the angle to the panel's 5-85 range.
- **Tests and docs.** `routerCornersStayClosed` now calls `checkValid`, checks
  volume, verifies records clear with the mesh, and that an over-large bit is
  refused at a small corner cut. `docs/ROUTER_CORNERS.md` title and notes
  updated.

## Session 420 — Router corner seams fixed

- **Fix (`src/kernel/mesh.cpp`).** Router cuts now close their corner: after the strips and caps
  are built, free half-edges inside the cut's neighbourhood are collected into loops and closed with
  the missing face (reversed loop when planar, fanned to a centre vertex when the two curved
  profiles make the rim non-planar). A strip or cap that cannot be added is skipped and left to the
  closure instead of failing the cut.
- **Fit check.** An edge end that meets an earlier cut of comparable size (recorded in
  `Mesh::routerCuts`) skips the profile-fit test there, so Dovetail, Round nose and 120 V-groove
  reach the build. The size comparison keeps an over-large bit refused at a corner.
- **Double Roman** keeps its monotone profile from session 419; its single cut closed too.
- **Probe (`tools/router_corner_probe.cpp`).** Every bit now cuts both adjacent top edges with
  `valid=1` and `free=0` (Straight 8 faces, Dovetail 8, Round nose 15, V-groove 9, Cove 14, Roman
  12, Double Roman 11, the mitering bits unchanged). `tests/kernel_test.cpp`
  (`routerCornersStayClosed`) requires that for all eleven bits.
- **Docs.** `docs/ROUTER_CORNERS.md` now records the fixed state, the mechanism, the updated matrix
  and the superseded guard.
- **Known quirk.** Cut records survive undo, so a comparable-size cut at an end whose cut was undone
  can skip the fit test; the rim closure still closes the result, and records are not saved.
- **Test state.** `kernel_test`, `tools_test` and `ui_test` pass. `render_smoke` fails its own
  shadow/style checks in this environment; it does not use the router code (no `routerEdge` or
  `routerProfile` calls), so this is treated as environmental and was not changed.

## Session 419 — Router corners are safe: unsupported miter pairs refused

- **Guard shipped (`src/kernel/mesh.{h,cpp}`, `src/tools/tools.cpp`,
  `src/ui/SpanishText.cpp`).** `Mesh` records every successful router cut (edge endpoints and
  profile reach). `routerEdgeRefusal` and `routerEdge` recognise an edge end that meets an earlier
  cut and refuse the second cut with the new `RouterRefusal::CornerSeam` for the profiles that
  cannot miter yet: Straight, Cove, Roman ogee, Double Roman, Dovetail, Round nose and 120
  V-groove. The status line explains it and suggests round-over, chamfer or rabbeting there. The
  four bits that miter cleanly are unchanged.
- **Double Roman single cut fixed.** Its profile is monotone now, so a lone Cut leaves a closed
  solid (it used to leave 6 free half-edges).
- **Probe and test.** `router_corner_probe` shows every guard case refused with 0 free half-edges
  and every miter case clean. `tests/kernel_test.cpp` (`routerCornersStayClosed`) locks both.
- **Full miter still open.** `docs/ROUTER_CORNERS.md` keeps the results, the attempt log and steps
  2-5 (coplanar lands, curved strips clipped to the remaining material, fit check, prism union).
  The guard is the interim safety net, not the final miter.

**Verified.** Debug build clean; `kernel_test`, `tools_test`, `ui_test` pass; full
`ctest --output-on-failure -j 4` passes **12/12**.

## Session 418 — Router corner fix attempt: stop-short route reverted

- **Tried the step plan (`src/kernel/mesh.cpp`, reverted).** Added router-cut records so a second
  cut knows a corner already carries one, pulled the cut back one profile extent at that end,
  capped at the new end, split cap edges at existing vertices, and added a planar free-rim fill.
  Result with the probe: round-over, chamfer, rabbeting and mortising stayed clean; Straight,
  Dovetail, Cove and Roman ogee still left 6 free half-edges; Round nose 11, V-groove 5, Double
  Roman 15 (and Double Roman's **first** cut already leaves 6). Pulling back along the edge does
  not separate the cuts: the profile still reaches across the corner face, so the void still
  overlaps and the rings are a cap/strip welding mismatch, not just overlap.
- **Reverted.** Source is back at the last commit; `docs/ROUTER_CORNERS.md` and the
  `router_corner_probe` target remain as the brief and the acceptance check. Full
  `ctest --output-on-failure -j 4` passes **12/12**.
- **Next.** The profile strips and caps need to be rebuilt against the remaining material (or the
  union of both swept prisms) rather than half-spaces; the probe already measures the criterion
  (`free=0` for every bit). Do not repeat the stop-short route.

## Session 417 — Router corner bug documented, probe added, fix still open

- **Documentation (`docs/ROUTER_CORNERS.md`).** Full brief: the symptom, the reproduction, the code
  map for `routerEdge`/`routerEdgeRefusal`/`routerProfile`, the root cause (plane-based miter cannot
  express the union of two curved prisms), the measured matrix for all eleven bits, the four fix
  attempts and their results, a five-step safe plan, acceptance criteria and notes (undo, colour and
  finish propagation, probe in CI).
- **Probe (`tools/router_corner_probe.cpp`, `router_corner_probe` target).** Dev-only: routes two
  adjacent top edges of a 0.1 m box with every bit and prints cut result, refusal, mesh validity,
  free half-edges and volume. Committed-state results: round-over, chamfer, rabbeting and mortising
  are clean; Straight leaves 4 free half-edges; Cove 25, Roman ogee 21, Double Roman 33; Dovetail
  fails its rebuild and Round nose / V-groove are refused at the corner.
- **Attempts this session (all reverted; no source changed).** (1) Clip every strip to neighbour
  planes, including lands: Dovetail clean but Rabbeting regressed and the curved bits unchanged.
  (2) Relax the corner fit check: Round nose/V-groove then failed in the rebuild. (3) Outward-normal
  clipping plus dropping covered coplanar strips: the Rabbeting flap persisted and Dovetail still
  failed. The kind-based guard also misfired on the first cut and was rejected.
- **Still open.** The fix needs the steps in the brief: a reliable corner-cut detector for the
  safety guard, coplanar-land reconciliation, clipping curved strips to the remaining material
  (inside test), then the fit check and the full prism union. Tests pass because nothing shipped.

**Verified.** `router_corner_probe` builds and reports the matrix above; full
`ctest --output-on-failure -j 4` passes **12/12** after a full rebuild.

## Session 416 — Open: adjacent router cuts with the new bits leave corner seams

- **Report.** Routing two edges that meet at a corner with the new bits breaks the corner. A probe
  (0.1 m box, two top edges sharing a corner, one cut each) shows:
  `round-over`, `chamfer`, `rabbeting` and `mortising` are clean (0 free half-edges);
  `straight` leaves a 4-edge flap at the corner; `cove`, `roman ogee` and `double roman` leave 25,
  21 and 33 free half-edges; `dovetail`, `round nose` and `120 V-groove` have the second cut
  refused (`RadiusTooLarge` / the refusal after it).
- **Cause.** `Mesh::routerEdge` miters a new cut against an earlier one by clipping the new profile
  strips to the neighbouring cut faces' **planes**, and it deliberately skips strips that are
  coplanar with the reference face (the flat lands). For a one-strip profile (chamfer, round-over,
  rabbet) the plane clip gives a clean miter. For a profile with coplanar lands or several curved
  strips, the part of the new strip that lies inside the earlier cut's void is left as a floating
  flap, so the corner has open edges. The refusal for the three bits comes from the profile-fit
  check testing `pointWithinFace` at the edge ends after the earlier cut has trimmed the adjacent
  face.
- **Fix direction.** Trim coplanar strips against the neighbouring face's polygon in two dimensions
  (not just its plane) and treat an edge end that meets an earlier cut as covered for the fit
  check, or subtract the union of the two swept prisms at the shared corner. This is a kernel
  change and was not made this session; no source is modified.

## Session 415 — Full router bit catalogue, base cue, and a Mortise joint

- **Bits (`src/kernel/mesh.{h,cpp}`, `src/tools/tools.cpp`).** Added Dovetail, Round nose,
  120 V-groove, Cove, Straight, Roman ogee, Double Roman and Mortising to the catalogue, each with
  its own profile in `routerProfile` and a default size/depth/angle. `routerBitName`,
  `defaultRouterBit` and `cycleBitKind` cover all eleven bits. `routerBitHasBearing` fixes the
  bearing by kind: bearing bits are Round-over, Chamfer, Rabbeting, Roman ogee and Double Roman;
  the rest are fence-guided.
- **Panel (`src/ui/RouterPanel.{h,cpp}`).** The card lists all eleven bits, shows the correct size
  label per bit (Radius/Leg/Diameter/Width), shows the angle only where it is used, and disables
  and clears the bearing cue for fence-guided bits.
- **Base and bearing cues (`src/tools/tools.{h,cpp}`).** The hovered edge records where the base
  sits under the pointer; the preview draws the 110 x 90 mm base outline and the bit at that point,
  so the tool's position on the material is visible. The bearing face tint stays for bearing bits
  and is absent for fence-guided ones.
- **Mortise joint (`src/tools/tools.{h,cpp}`, `src/ui/JointsPanel.cpp`).** New `Mortise` preset: a
  stopped rectangular pocket four cutter widths along the face and one across, cut where the
  pointer is, 25 mm deep by default. It joins the five single presets on the Joints card and in the
  `[`/`]` cycle.
- **Tests (`tests/kernel_test.cpp`, `tests/tools_test.cpp`).** Every catalogued bit must cut a box
  edge and leave a valid solid; the mortise cuts a pocket; the preset cycle includes the mortise;
  a fence-guided bit cannot switch the bearing on. Spanish entries and the guide's router/joint
  text were updated.

**Verified.** Debug build clean; `kernel_test`, `tools_test` and `ui_test` pass; full
`ctest --output-on-failure -j 4` passes **12/12**. Not viewed in the desktop app.

## Session 414 — Single Dovetail is a real dovetail on any board size

- **Cause (`src/tools/tools.cpp`, `JointTool::footprint`).** The single Dovetail preset laid a
  trapezoid across the whole face and flared it by a fixed 2 mm per side. On a 400 mm face that is
  0.3 degrees of taper over 400 mm, so the cut read as a straight slot: a probe on a 400 mm cube
  showed a socket 400 mm long, 12 mm at the mouth and 16 mm at the far edge. The documented intent
  is 12 -> 16 mm inside.
- **Fix.** The socket now runs inward by the cut depth instead of across the whole face
  (`socketReach = min(maxInward, max(depth_, 2 * width))`), and the flare is 8% of that reach, so
  the sides taper at 4.6 degrees (the documented 12 -> 16 mm over 25 mm) whatever the board size.
  The probe then shows a 25 mm socket with walls at normals (1, 0.08, 0) and (0, -1, 0).
- **Regression (`tests/tools_test.cpp`, `singleDovetailIsBoundedOnALargeFace`).** A 400 mm cube
  takes the single Dovetail: the cut succeeds, the mesh stays valid, the removed volume is the
  14 mm average trapezoid x 25 mm x 25 mm, the socket stays within 26 mm of the reference edge, and
  the opening flares to 16 mm at its floor.

**Verified.** Debug build clean; `tools_test` and full `ctest --output-on-failure -j 4` pass
**12/12**. Not viewed in the desktop app; check the single Dovetail on a 400 mm cube and on a
100 mm board.

## Session 413 — Close-up multi-step demos, and a tighter, styled guide

- **Closer models (`tools/guide_capture.cpp`).** The demo cameras moved in: orthographic height
  drops from 0.20-0.34 m to 0.15-0.19 m, so a 240 mm board fills the 480 x 300 frame and each cut
  is readable instead of a speck. End-face demos frame the end; the board stays inside the frame.
- **More than one edit per demo.** Demos now carry a list of stages and the animation clicks
  through them: the rabbet cuts both long edges, the groove cuts two stopped grooves, the dado cuts
  two dados, the round-over cuts all four top edges, the chamfer and rabbeting cut both long edges.
  Board stock places three boards in turn, Materials paints oak and then walnut, and Groups groups
  two boards and then moves the group as one object. Each stage is rendered from the real document
  after the tool has run.
- **Compact, styled window (`src/ui/ToolGuideDialog.cpp`).** Tool buttons 46 -> 38 px with 21 px
  icons, window entries 30 px tall and 170 px wide, section bodies inset 10 px with 4 px spacing,
  section headers as rounded hover pills, and the scroll area capped at 320 px. Cards are tighter
  (320 x 200 media, 10 px margins) and carry a soft drop shadow. The dialog starts at 900 x 780
  with a 780 x 560 minimum. No behaviour changed.
- **Guide text and resources.** Card names, sections, GIF files and tests are unchanged; the
  regenerated GIFs are re-embedded by the normal build.

**Verified.** `guide_capture` reports every cut succeeded; captured frames inspected for the dado
and groove close-ups; Debug build clean; `ui_test` and `language_test` pass; full
`ctest --output-on-failure -j 4` passes **12/12**. Not replayed inside the running app.

## Session 412 — The window demos show the model receiving each edit

- **Model demos (`tools/guide_capture.cpp`).** The capture now renders the real document instead of
  the panel: `wb::renderDocument` is projected through a `Camera` and software-rasterised (painter
  sorted, flat-shaded, material finishes honoured, edges drawn), with the ground grid and axes, so
  each GIF shows the model the user works on. The window shots and the mock-up are gone.
- **Each demo applies its tool.** The five joint presets build a board, call `JointTool` with the
  preset and dimensions, hover the face and click, and show the board before and after the cut
  (rabbet, stopped groove, dado, half lap, dovetail). The repeated Dovetails and Box joint demos cut
  the pattern at the end face. Router demos call `Document::routerEdge` with each bit and show the
  profiled edge. Board stock shows a board placed beside the first; Materials shows the board after
  `setFaceFinishes(oak)`; Groups shows the board made a group, tinted where its faces are grouped.
  The capture returns non-zero if any tool refused, so a broken demo is noticed when regenerating.
- **Guide text and resources.** Card names, sections, GIF files and the test expectations are
  unchanged; only the demo content changed, and the rebuilt GIFs are re-embedded by the normal
  build.

**Verified.** `guide_capture` reports every cut succeeded; captured frames inspected for the dado
and the oak material; Debug build clean; `ui_test` and `language_test` pass; full
`ctest --output-on-failure -j 4` passes **12/12**. Not replayed inside the running app.

## Session 411 — The window demos are captured from the real panels

- **Capture pipeline (`tools/guide_capture.cpp`, `resources/guide/assemble_guide_gifs.py`).** A
  dev-only `guide_capture` target builds the real panels offscreen with `QWidget::render`, drives
  them through a before/after state per demo, and writes 24 frames per demo (480 x 300) with a
  caption and a pointer that moves to the control and clicks it. The Python script turns the frames
  into GIFs. The pipeline replaces the hand-drawn mock-ups; the five old window GIFs and their
  generator are gone.
- **One demo per choice.** The Joints section now has a card per joint: Rabbet, Groove, Dado, Half
  lap and Dovetail, plus the repeated Dovetails and Box joint families with **Mate cut**. The
  Router section has one per bit (round-over, chamfer, rabbeting); Board stock, Materials and
  Groups & Components keep one each. Each card's text says how to use that choice, and the GIF
  shows the real card changing state.
- **Guide (`src/ui/ToolGuideDialog.cpp`).** 36 cards: 23 tools and camera modes plus 13 window
  cards in sections titled Joints, Router bit, Board stock, Materials and Paint, and Groups and
  Components. Section behaviour, search and the card layout are unchanged.
- **Resources and tests (`CMakeLists.txt`, `tests/ui_test.cpp`, `src/ui/SpanishText.cpp`).** The 13
  GIFs are bundled; the guide test expects 36 cards and buttons, opens the Joints section by its
  new title, and shows the Rabbet joint card. Spanish entries were added for the section title and
  the new card names.
- **Regenerating.** From the repository root: `cmake --build build --target guide_capture`, then
  `./build/guide_capture`, then `python3 resources/guide/assemble_guide_gifs.py`; rebuild the app
  to re-embed the GIFs.

**Verified.** Debug build clean; `ui_test` and `language_test` pass; full
`ctest --output-on-failure -j 4` passes **12/12**. A captured frame was inspected (real Joints panel,
caption and pointer); the demos were not replayed inside the running app.

## Session 410 — The tool windows have animated guide demos

- **Five new demos (`resources/guide/*.gif`, `resources/guide/make_window_gifs.py`).** The window
  cards now carry an animated demonstration in the same style as the tool demos: a 240 x 150
  viewport with the model on the left, the window on the right, a pointer moving to the control
  that does the work, and the model reacting. Demos cover the **Joints** card (family, sockets,
  Mate cut, a dovetailed board), the **Router bit** card (chamfer, bearing cue, a profiled edge),
  the **Board stock** card (stock size grid and length, a placed board), **Materials** (wood choice,
  grain, the board taking the finish) and **Groups & Components** (a row selected, the group
  outlined). The Python script that draws them is committed beside them so they can be regenerated
  when a window changes; each GIF is 21 stored frames (identical runs merged by the encoder) at
  80 ms, looping.
- **Cards use them (`src/ui/ToolGuideDialog.cpp`).** The five window entries name their GIF in the
  same table as the tools, so they play and pause with the rest; a card whose demo is missing still
  falls back to the drawn mock-up. Window entries keep their text label beside the window icon,
  while tool entries stay icon-only.
- **Bundling (`CMakeLists.txt`).** The five GIFs join `WORKBENCH_GUIDE_RESOURCES`, so an installed
  program carries them like the tool demos.
- **Tests (`tests/ui_test.cpp`).** Every guide card, tools and windows alike, must now carry a
  playable animated demo; the earlier picture-only exception for window cards is gone.

**Verified.** Debug build clean; `ui_test` and `language_test` pass; full
`ctest --output-on-failure -j 4` passes **12/12**. Not viewed in the desktop app.

## Session 409 — Tool Guide gains sections, including the tool windows

- **Collapsible sections (`src/ui/ToolGuideDialog.{h,cpp}`).** The Help -> Tool Guide window is now
  a scrollable column of collapsible sections instead of one icon grid. **Tools** holds every tool
  and the four camera modes and opens by default, so the window still opens on the View card.
  Five more sections describe the windows the tools open: **Joints window**, **Router bit window**,
  **Board stock window**, **Materials and Paint** and **Groups and Components**. A section's header
  opens and closes its icons and turns its arrow; choosing an entry opens its section.
- **Window cards.** Each window section's entries use the same card layout as the tools: a picture
  on the left (a drawn mock-up of the card, since these windows have no gesture to animate) and a
  description on the right, with no shortcut chip. Tool cards keep their bundled animated demos.
- **Search across sections (`applyFilter`).** Typing in the search box opens every section with a
  match and hides the empty ones; clearing it restores each section's opening state. Choosing a
  match opens its section, and the first match is still selected automatically.
- **Spanish (`src/ui/SpanishText.cpp`).** Added the section titles, window card names and
  descriptions, and updated the intro, search placeholder and empty-search wording.
- **Tests (`tests/ui_test.cpp`).** The guide now has 28 cards and 28 icon buttons (23 tools and
  camera modes plus 5 window cards). New checks cover the six section headers, window sections
  starting collapsed, a header click opening one, a window entry showing its card, and every tool
  card still carrying a playable demo while window cards carry a picture.

**Verified.** Debug build clean; `ui_test` and `language_test` pass; full
`ctest --output-on-failure -j 4` passes **12/12**. Not viewed in the desktop app.

## Session 408 — Tool guide lists every tool's extra controls

- **Per-tool controls table (`docs/USER_GUIDE.md`, Tools intro).** Added a quick reference that
  names, for every tool, the modifiers, keys and typed input it accepts: Select's Shift-click and
  box drag, Move's Alt/Shift/Ctrl and arrow locks, Rotate's Alt and polar array, Scale's factors and
  handle sizes, Push/Pull's Ctrl volume, Line's Shift direction lock, Circle/Polygon side counts,
  Joint's brackets, M, arrows and wheels, Board's brackets, Router's Tab and brackets, and the rest.
- **Move's own section now names the Shift override**, not just the Board section: holding Shift
  during a drag suspends the board to board snaps for that drag, and the Preferences switch is left
  alone.
- **Added the missing Fillet section.** It describes hovering an edge for the preview, dragging or
  typing the radius, clicking to commit, one undo step, and the refusals (radius too large, curved
  or concave edge, an opening on the edge, a neighbouring face that would bend, a second fillet that
  does not fit the first one's arc).

**Verified.** Docs only; no source changed this session. `git diff --check` clean. Not viewed in the
desktop app.

## Session 407 — Shift suspends board snapping during a move

- **Free placement over a snap target (`src/tools/tools.{h,cpp}`, `src/render/Viewport.cpp`).** While a Move or Copy drag is running, holding **Shift** suspends the board to board snaps for as long as it is held, so the board goes exactly where the pointer puts it even over a face centre or a corner edge. Releasing Shift brings the snaps back without ending the drag. The ordinary geometry snaps (endpoint, edge, face, axis) are untouched. `MoveTool::setSuspendBoardSnap` is set from the Shift modifier on press and on every move, reset by `activate()`, and the prompt says the snaps are off while Shift is held. Ctrl still only lets the move go below the ground, and Alt still leaves a copy behind.
- **Tests and docs (`tests/tools_test.cpp`, `docs/USER_GUIDE.md`).** Added a check in `boardSnappingAssemblesBoards`: at the target end with Shift held there is no board snap, and releasing it offers End to end again. The Move section of the guide names the override next to the Preferences switch, and Spanish entries were added for both new prompts.

**Verified.** Debug build clean; `tools_test` and `language_test` pass; full `ctest --output-on-failure -j 4` passes **12/12**. Not viewed in the desktop app.

## Session 406 — Board recognition stopped scanning every normal pair

- **Cause of slow Move drags (`src/infer/board.cpp`, `boardShapeFromFaces`).** Board recognition searched every ordered pair of face normals for an orthogonal box frame. A jointed board repeats the same few directions on many small faces (socket walls, pin floors), so the search grew with the square of the face count. It runs once per group and once per closed component on every mouse move while a board snaps during a Move drag, so the drag cost followed face count squared: a 76-face dovetail pair measured 9.6 ms per recognition and 13 ms per hover (Debug), which is the lag seen in the app.
- **Fix.** The frame search now takes its pairs from the distinct normal directions only (near-parallel normals within 0.999 are folded together). The frames offered are the same, the aligned-area scoring still reads every face, and `BoardAxisVariant` moved to `board.h` so the helper struct is shared. Measured on the same 76-face cut pair: recognition 9.6 -> 0.35 ms, `findBoardSnap` 12.6 -> 3.4 ms, a move-drag hover 13 -> 3.8 ms.
- **Still open.** `findBoardSnap` still re-collects its targets (recognition over every group and closed solid) on every hover. Caching those targets for the duration of a drag in `MoveTool` is the next step if large models still lag; it was not done here.

## Session 405 — Flipped-direction dovetail mate fixed, corner snap from the cut end face

- **Flipped-direction dovetails now mate correctly (`src/tools/tools.cpp`).** In the through-dovetail broad-face mate, a band at the max end used `inwardDirection = -primaryInward3_` with the anchor on `cMaxInward`, so the complement's v = 0 (the primary mouth) landed on the primary far side and the flare came out mirrored. The max-end band now anchors at `cMaxInward - primaryHeight_` with `primaryInward3_` as the inward direction, keeping the band `[cMaxInward - height, cMaxInward]` with v = 0 on the mouth side. The primary direction and the chosen mate band end no longer cross the flare: all four combinations produce the exact complement.
- **Corner snap triggers from the target's cut end face (`src/infer/board.cpp`).** For a fitted cut pair (`CornerJointFit::Fitted`) `matchCornerJoint` now also passes a cursor point from `cursorOnFace` on the target's end face, the same face-directed trigger End to end and Joint seat use. The corner edge lies on that face's boundary, so on a narrow 10 mm end face at close zoom pointing at the face middle could be more than 24 px from the edge and offer no snap; now hovering the cut end face centre offers the corner snap. Plain pairs keep the corner-edge trigger.
- **Tests (`tests/tools_test.cpp`, `boardSnappingAssemblesBoards`).** Added both primary directions × both mate band ends with count 4, Fit evenly on and off on the 100 × 10 × 100 and 10 × 100 × 100 mm boards: the mate preview has the five complementary gaps, the cut is valid, the corner snap is offered and lands the second board fitted with one undo step. Added a zoomed-camera case where the pointer is more than 24 px from the corner edge and the snap still triggers from over the target end face.
- **Crash fix (`src/tools/tools.cpp`, `customRowStart`).** A custom dovetail row whose span plus both flares exactly filled the face made `maxStart < minStart` by a few rounding units (for example 100 mm wide, 10 mm thick, count 4, 45 degrees, 2 mm tail, 24 mm pin); the guard only rejected gaps larger than 1e-12, so `std::clamp(minStart, maxStart)` aborted with `Assertion '!(__hi < __lo)' failed`. The function now returns `minStart` when the range collapses. Because a row that reaches both face edges has no edge pin and the cut produced wrong geometry (removed volume was 3.48e-5 m3 instead of 4.8e-6 and the corner snap was not offered), `jointPattern2D` now refuses a dovetail row whose far corners touch both edges within `kWeldTolerance` with **DoesNotFit** ("does not fit across this face"), leaving the boards untouched. A row that touches only one edge still cuts.
- **Triangular complement sockets (`src/kernel/joint_pattern.cpp`, `jointComplementFromPieces`).** When one end gap of a custom row has zero width at the mouth or far side (one far corner touching a face edge), the complement now keeps the end gap as a three-corner triangle instead of refusing with **Overlap**. Such a pair now mates validly, the corner snap is offered, and the mate removes the expected volume.
- **Tests (`tests/tools_test.cpp`, `boardSnappingAssemblesBoards`).** Added the crash input (100 x 10 x 100 mm, count 4, 2 mm tail, 24 mm pin, 45 degrees, Fit evenly off): the preview is refused with a message and the process does not abort. Added a one-edge-touch custom row (100 x 10 x 100 + 10 x 100 x 100 mm boards, count 4, 8 mm tail, 5 mm pin, 10 degrees): the primary shows four sockets and cuts, the mate preview shows five gaps including the triangular end gap, and the pair cuts to a valid mesh. Extended the mate-pair loop and the edge-touch case with a fitted-seam check: after the corner snap lands the cut pair, `checkFittedJointSeam` samples the 100 x 10 mm joint plane at 240 x 48 points and checks that the two solids' faces on that plane cover every sample exactly once, so there is no gap and no overlap across the seam.
- **45-degree cut walls no longer mislead board recognition (`src/infer/board.cpp`, `boardShapeFromFaces`).** A board cut with dovetails at 45 degrees has slanted socket walls whose normals are orthogonal to each other. Recognition scored candidate box frames by counting aligned face normals, so the rotated frame fitted to the slanted walls (14 aligned normals) beat the true box frame (12), and the board was read as a 77.8 x 77.8 x 100 mm box tilted 45 degrees. Drawn one at a time (count 1, three sockets at 45 degrees, 8 mm tail, 10 mm thick board), the primary board got that wrong shape and the corner snap was not offered. Recognition now scores candidate frames by aligned face **area** (large box faces outweigh many small cut walls), keeping the aligned face count for the board-like check. The frame is unchanged for plain boards and for non-45-degree cuts.
- **Sequential dovetail test (`tests/tools_test.cpp`, `boardSnappingAssemblesBoards`).** Added three count-1 dovetail cuts at 45 degrees (2, 5 and 8 cm positions along the 100 mm width), Mate cut, then Move tool: the corner snap is offered, the board lands at the fitted corner bounds, the sampled seam shows no gap and no overlap, and the mesh is valid.
- **Verified.** Debug build clean; `tools_test` passes all new checks and keeps only the same 33 pre-existing demo-board failures (32 "finished in oak", 1 "closed solids") from the locally modified `projects/box_joint_router_demo.wb`, left untouched. Temporary probes (since removed) confirmed all 40 dovetail corner cases (counts 1, 2, 3, 5, 7/8, both directions, both mate ends, Fit evenly on/off) now complement, every successful custom mate offers the corner snap, the exact-fit crash input is refused cleanly, and the one-edge-touch pair cuts and mates. In the four cut-pair combinations (both primary directions x both mate ends, Fit evenly on/off), the edge-touch pair and the three single 45-degree dovetails, the corner snap is offered after both cuts, lands the second board at the fitted corner bounds, and the sampled seam has zero gap and zero overlap points. A temporary angle sweep of three count-1 dovetails (1 to 45 degrees that fit without overlap) all cut, mated and offered the corner snap; larger angles that overlap refuse the cut as expected. Not viewed in the desktop app; check both primary directions, both mate ends, Fit evenly on/off, the three single 45-degree dovetails, the fitted seam and the exact-fill refusal by hand.

## Session 404 — Dovetail direction and mate adaptation check (no code change)

- **Question checked.** Two boards, 100 x 10 x 100 mm (A) and 10 x 100 x 100 mm (B). Primary dovetails on A's 10 x 100 mm end face, depth 10 mm, angle 10 degrees, row across the 100 mm width, flare across the 10 mm thickness; then **Mate cut** on B's 100 x 100 mm broad face (through its 10 mm thickness). Ran with **Fit evenly** on (counts 1, 2, 3, 5, 8) and off with 8/5 mm custom widths (counts 1, 2, 3, 5, 7).
- **Direction choice works.** Hovering near either long edge of the end face puts the reference edge (the mouth) on that side; left/right arrows turn the reference edge around the face loop (two turns reach the opposite long edge). The two short 10 mm edges refuse this pattern because the flare does not fit.
- **Mate adapts only for matching sides.** The mate cut is the exact complement (no overlap, no gap, correct volume, valid mesh, one undo step) when the primary mouth is on the low side of the face and the mate is aimed near the low end of B's broad face, or the primary mouth is on the high side and the mate is aimed near the high end. In the two crossed combinations (primary mouth on one side, mate band at the other end of B) the mate cut is mirrored: the flare runs the same way as the primary instead of the opposite way. With 3 tails and Fit evenly that leaves 2.6% overlapping area and 2.6% uncovered area; the mismatch grows with tail count and flare. All counts and both Fit evenly and custom modes behave the same. The cut still succeeds and the mesh stays valid, so the pieces only fail to fit when assembled.
- **Cause (`src/tools/tools.cpp`, through-dovetail broad-face mate, around lines 8772-8793).** When `useMaxEnd` is chosen the mate band starts at `cMaxInward` with `inwardDirection = -primaryInward3_`. The complement polygons are laid out with v = 0 at the primary mouth, but here v = 0 is anchored on the `cMaxInward` edge, which is the far side of the primary. The anchor for `useMaxEnd` must put v = 0 on the primary reference side of the band (the band spans `cMaxInward - height` to `cMaxInward` in primary inward coordinates, so the anchor should use `endInward - height`), or the complement must be flipped.
- **Also noted.** A parallel end-face dovetail mate (two same-size 10 x 100 mm ends facing each other) is refused: the Dovetails mate only targets the perpendicular board's broad face, as documented.
- **Verified.** A temporary probe built the cases above against the current `dev` sources. No production source changed and no test was rerun.

## Needs review

These changes on `dev` need review before they go to `main` (most are committed on `dev`):

- **Session 420 — router corner seams fixed.** Review the rim closure in `Mesh::routerEdge` (a
  planar rim gets the missing face, a non-planar one is fanned), the fit-test relaxation keyed on
  `Mesh::routerCuts` (only a comparable-size recorded cut skips it), and the change that skips a
  strip or cap it cannot add. `tools/router_corner_probe.cpp` and `routerCornersStayClosed` cover
  it. `render_smoke` fails its shadow/style checks independently of this change (verified with the
  kernel at 1656e97).
- **Session 419 — router corner guard (superseded by 420).** Review `RouterCutRecord`, the
  `CornerSeam` refusal and its wording. The guard no longer triggers now that the rim is closed,
  but the enum and status text remain.
- **Session 419 — Double Roman profile.** Its profile was made monotone; check the shape looks
  right on a single routed edge.

- **Session 403 — joint snaps require truly matching cut ends.** Review the new 2D end-footprint matching in `src/infer/board.cpp` (`collectEndFootprint`, `matchCutEnds`, `matchCornerJoint`, `footprintsOverlap`, `footprintInteriorPoint`) that replaces the pitch-metadata `JointSeat` check and gates cut **Corner joint** poses; also review the **Joints card / keyboard** fixes (non-zero minimums for Depth, Tail width, Pin width and pattern Depth; bracket keys no longer pull a pattern family back to One joint).
- **Session 402 — bearing-face cue wording, groove preview near board ends, quiet idle auto-save.** Review the `edgeFitsGroove` filter in `JointTool::footprint`, the `autoSavedRevision_` guard in `MainWindow::autoSave`, and the renamed **Bearing face cue** checkbox and tooltip.
- **Session 401 — round-over on all edges of a box no longer refuses after the first face.** Review the new `allowTemporaryFreeEdges` flag on `splitFaceByPolygon` (used only by the router sweep's internal trimming) and the twelve-edge round-over regression test.
- **Session 400 — router cuts on adjacent box edges meet in clean miters.** Review the rewritten `Mesh::routerEdge`, which subtracts the profile as convex prisms, trims existing faces, and miters adjacent cut faces at shared corners; and the changed fit check that measures from the edge ends instead of loop neighbours.
- **Session 399 — board snapping is less sensitive and can be turned off.** Review the 40 px face-centre trigger radius for face-directed board snaps and the new **Preferences → Camera → Drawing → Snap boards to other boards while moving** switch (`input/boardSnapping`, on by default).
- **Session 398 — face-anchored board snaps and cubes as boards.** Review the face-directed snap rule (now bounded to near the face centre by session 399), ungrouped cubes as boards, the deterministic axis tie-break, and the removal of the Centered width snap.
- **Session 397 — hidden edges are not picked by Router, Fillet, Rotate or Scale.** Review the shared visible edge/vertex pick check and the single component scan for ungrouped boards.

## Session 403 — Joint snaps need real matching cuts, and Joints card fixes

- **Joint seat now matches geometry, not pitch metadata (`src/infer/board.cpp`).** The old gate only compared `halfPitch` stored on both boards. Now `endCutDepth` must be positive and equal on both ends, the board cross-sections must agree, and `matchCutEnds` projects each end's outward material faces into the target end plane, checks that the two areas add up to the cross-section rectangle, finds candidate lateral offsets from boundary vertices at the same height, and accepts only a placement inside the rectangle whose footprints do not overlap (`footprintsOverlap`). `footprintInteriorPoint` uses an ear triangle instead of the area centroid, because a clipped complement is non-convex and its centroid can fall outside it (this previously caused a false overlap on dovetails).
- **Corner joint gates cut pairs (`src/infer/board.cpp`).** Plain board pairs still offer the centred corner snap. For cut faces, `matchCornerJoint` requires the target end depth to equal the moving board thickness, a through cut on both moving broad faces, and complementary footprints in the corner cube clipped to the target end cross-section; non-matching cut pairs are refused. Live-drag inference now shifts the moving board shape by the mesh's current live move offset so footprints are read where the board sits during the drag.
- **Board snapping works after an area selection (`src/tools/tools.cpp`).** Box selection picks a board's faces together with its border edges and vertices, and `MoveTool::updateMovingBoard` rejected any selection that had edges or vertices, so a board selected with the Select tool's drag box did not board-snap. It now accepts edge and vertex picks that belong to the selected board's faces (and still refuses unrelated lines, points, placements or geometry), so an area-selected board offers **End to end**, **Joint seat** and the other board snaps. Added a regression in `boardSnappingAssemblesBoards` that selects a board with its faces, edges and vertices and drags it end to end.
- **Joints card and keyboard fixes (`src/ui/JointsPanel.cpp`, `src/tools/tools.cpp`).** Depth, Tail width, Pin width and pattern Depth now have a 1 mm-equivalent minimum in the project unit, so the card cannot show 0 while the tool silently rejects the edit. `JointTool::cyclePreset` now leaves Dovetails/Box joint alone, instead of `[`/`]` pulling the family back to One joint; removed a dead duplicate preset-dimension restore block in `setPreset`.
- **Tests (`tests/tools_test.cpp`, `tests/ui_test.cpp`).** Replaced the old metadata `JointSeat` checks with a metadata-only negative test (must not offer Joint seat) and a real matched box-joint pair (Joint seat lands interlocked, one undo step). Added a matched dovetail corner pair test (target end cut + upright broad-face mate cut, Corner snap lands fitted, mesh valid, one undo step). Earlier session work had left `tools_test` failing only the two obsolete metadata checks. Named the card's Width, Depth, Flare angle and pattern Depth spin boxes and added `ui_test` checks for their minimums, the Width/Depth fields reaching the tool, Half lap's "Half" zero width and override, and bracket keys leaving Box joint active.
- **Joint window audit and live test list.** The Joints card was reviewed option by option (families, presets, width/depth, count, tail/finger width, pin/gap width, flare angle, pattern depth, Fit evenly, Mate cut, collapse, brackets, M, arrows, Shift/Ctrl wheel, unit switching). Fixed the two issues above; notes and manual test steps are in the session report.

**Verified.** Debug build clean; `tools_test` all checks passed; full `ctest --output-on-failure -j 4` passed **12/12** after the changes. Not viewed in the desktop app; manual checks listed for the user.

## Session 402 — Bearing cue wording, groove preview near board ends, quiet idle auto-save

- **Router bearing switch (`src/ui/RouterPanel.cpp`, `src/ui/SpanishText.cpp`, `docs/USER_GUIDE.md`).** The switch is renamed **Bearing face cue** (Spanish "Indicador de cara de rodamiento") with the tooltip "Show the face a bearing would ride on. Use it to set up the same cut in the shop." The guide now says the switch only shows or hides the bearing-face tint and status wording; the cut depends on kind, size, depth and angle and does not change. No geometry change: `RouterBit::bearing` is still not read by the kernel.
- **Groove preview vanished near board ends (`src/tools/tools.cpp`).** A stopped groove leaves 10 mm at each end, so its reference edge's direction must span more than 20 mm. On a 20 mm thick board's side face that fails across the thickness. When the cursor came nearer a short end edge than the long edges, the nearest-edge rule picked the short edge, the footprint returned empty, and the preview disappeared. `JointTool::footprint` now skips edges too short for the groove when choosing the nearest edge (and in the open-face safe-edge fallback). Other presets (rabbet, dado, half lap, dovetail) were checked near the same end and keep their preview. Regression in `jointPresetsCutBoards` hovers a 200 x 100 x 20 mm board's side near its end and middle for all five presets, then cuts the end-side groove and checks 180 x 6 x 6 mm is removed.
- **Auto-save repeated while nothing changed (`src/ui/MainWindow.h`, `src/ui/MainWindow.cpp`).** `autoSave()` wrote the recovery snapshot and showed the "Auto-saved" toast on every timer tick while the document was modified, even when nothing had changed since the previous snapshot. Added `autoSavedRevision_`, set after a successful write and reset whenever a snapshot is cleared, restored, saved, opened, created or closed. A tick with the same revision returns before writing or notifying. `tests/ui_test.cpp` checks that an idle tick leaves the toast text alone and an edit followed by a tick shows the auto-save toast. The guide notes the copy and toast appear only when the document changed since the last copy.

**Verified.** Debug build clean; new checks fail with the groove filter removed and pass with it; `tools_test`, `ui_test` and `language_test` pass; full `ctest --output-on-failure -j 4` passes **12/12**. Not viewed in the desktop app.

## Session 401 — Round-over accepts all edges of a box

- **Cause.** With a small round-over bit, cutting the second edge that meets an earlier round-over shaves a thin sliver from the earlier strip. `Mesh::routerEdge` trims existing faces with planar polygon subtraction, and that subtraction removes a cut cell before the new profile faces are added, so the scratch mesh has a temporary open boundary along the cut. `splitFaceByPolygon` has a guard that refuses any split which increases a face's free-edge count (to keep push/pull from tearing a closed solid). On a small bit the split of a sliver tripped that guard and the whole cut refused with `RebuildFailed`. This started once the bottom edges were rounded, so the top face edges and then the side edges refused; chamfer did not hit it because its flat faces do not make the same near-tangent slivers.
- **Fix (`src/kernel/mesh.h`, `src/kernel/mesh.cpp`).** `splitFaceByPolygon` takes `bool allowTemporaryFreeEdges = false`. The router's internal `subtractFromPlane` passes `true`; push/pull and all other callers keep the guard. The temporary free edge is filled when the router adds the clipped profile strips, and the final mesh is still validated and tested for free half-edges.
- **Tests and docs.** `testRoutingAdjacentBoxEdges` now rounds all twelve edges of a 1 m box with a 10 mm round-over bit: every cut must succeed, stay valid, planar and closed, and the final volume must match the rounded-box volume 0.999743817 within 1e-5. The guide notes that all edges of a box can be rounded in turn.

**Verified.** Debug build clean; `kernel_test` passes; full `ctest --output-on-failure -j 4` passes **12/12**. Also checked a 0.1 m box with a 6 mm round-over bit: all twelve edges succeed, the mesh is closed and planar, and the volume matches the rounded-box formula within the 8-segment facet approximation. The corners were not viewed in the desktop app.

## Session 400 — Router cuts on adjacent edges meet in clean miters

- **Cause 1: earlier strips bent.** `Mesh::routerEdge` used the face beside the edge as an end cap and replaced its corner vertex with the new profile points. After one chamfer, the second edge's end cap was the first chamfer face. That face does not contain the new profile points, so its loop became a bent, non-planar polygon and the first chamfer rendered wrong. The third and fourth cuts did the same to the earlier strips.
- **Cause 2: overlapping corner faces.** The cut prism stopped at the edge ends. Where an earlier cut had shortened the edge, the new cut got a flat cap at the corner instead of intersecting the earlier cut surface, so a chamfer or round-over face overlapped its neighbour at the corner instead of meeting along a miter edge.
- **Fix (`src/kernel/mesh.cpp`).** `routerEdge` fans the profile from the original edge corner into convex triangular prisms and subtracts each prism from the model with planar polygon subtraction, the same trimming push/pull uses. Existing faces (including earlier chamfer, round-over and rabbet strips) keep their planar polygons and are trimmed along clean miters. When an earlier cut reaches past an edge end, the cut prism extends into it; the new profile strips are clipped to the neighbouring cut faces' planes and no flat end cap is added at that end, so adjacent chamfer, round-over and rabbet faces intersect cleanly. Flat caps are added only where an end has no neighbouring cut. Rabbit land strips parallel to the reference face keep their span; existing vertices that lie on a new face edge are inserted into the new loop to avoid T-junctions. The clip polygon cleanup drops collinear points and zero-width spikes. The operation works on a scratch copy and promotes the mesh delta fallback before swapping, so undo is one step. The profile-fit refusal (`RadiusTooLarge`) now measures from both ends of the edge with `pointWithinFace` instead of using the next loop vertex, which was short after an earlier cut shortened the edge.
- **Other router bits checked.** Round-over and Rabbeting use the same sweep and corner miter handling. The regression test covers four adjacent top chamfers and two adjacent top edges for round-over and rabbet: it checks valid topology, planar faces, closed solid, face counts (7, 8, 9, 10 for the chamfers) and expected chamfer volumes (0.995, 0.990333, 0.985667, 0.981333; the corner overlap is now fully removed). The previous single-cut router tests still pass, including `routerToolCutsEdgeProfiles` and its undo.
- **Docs.** The Router section of the guide notes that adjacent edges can all be routed in turn and meet in a clean miter.

**Verified.** Debug build clean; full `ctest --output-on-failure -j 4` passes **12/12** (kernel_test covers four adjacent chamfers and two adjacent round-over and rabbet cuts). Committed on `dev`.

## Session 399 — Board snapping is less sensitive and can be turned off

- **Face-directed snaps need the cursor near the face centre (`src/infer/board.cpp`).** Session 398 fired end-to-end, face-to-face and flush-side snaps from anywhere over the target face, so a board passing over a large face jumped into place from far away. `cursorOnFace` now also requires the ray's hit point to be within 40 px of the face centre on screen. The snap stays face-directed, but it only grabs near the centre like a deliberate target.
- **Board snapping on/off setting (`src/tools/tools.{h,cpp}`, `src/render/Viewport.h`, `src/ui/PreferencesDialog.{h,cpp}`, `src/ui/MainWindow.cpp`, `src/ui/SpanishText.cpp`).** Added `MoveTool::setBoardSnapping`, exposed through `Viewport::setBoardSnapping`, stored as `input/boardSnapping` and on by default. **Preferences → Camera → Drawing → Snap boards to other boards while moving** turns it off so a moved board never board-snaps; saved with the other preferences and reset by Restore Defaults. Spanish entries added.
- **Tests/docs (`tests/tools_test.cpp`, `tests/ui_test.cpp`, `docs/USER_GUIDE.md`).** `stackingBoxesIsStraightforward` now checks that a point far from the top-face centre does not snap, that snapping off leaves the move free, and that pointing near the centre still stacks centred on top. `ui_test` checks the Preferences checkbox starts on and unchecking it returns off. Updated the board snapping section of the guide.

## Session 398 — Boxes stack with one drag: face-anchored board snaps and cubes as boards

- **Ungrouped cubes count as boards (`src/infer/board.{h,cpp}`).** Removed the perfect-cube rejection from the ungrouped board recognition, so drawn or cut closed cubes (for example two 40 mm boxes) are picked whole by Move, Rotate and Scale and act as snap targets. Base axes now break equal-extent ties toward X, then Y, then Z, so the ordering is deterministic: a cube reads Z as its thickness (face to face) and X as its length (end to end).
- **Snaps trigger anywhere over the target face (`src/infer/board.cpp`).** The end-to-end, face-to-face and flush-side anchors used to be only the target face centre, so the cursor had to be within 24 px of that centre or the board had to be nearly at its landing spot (board proximity). Now, when the cursor ray lands strictly inside the target face and inference sees that face under the cursor, the snap measures the cursor from the ray's point on the face; pointing anywhere over the face triggers the snap. The boundary is excluded, so aiming at an edge or corner keeps the ordinary exact edge and corner snaps.
- **Face-to-face stacks along any parallel thickness axis pair**, so equal boxes can stack on any face; corner seating is skipped when either board is a cube (no distinct length and thickness), which stops the corner snap from hijacking exact corner moves between cubes.
- **Centered-width snap removed.** The face-directed snaps supersede it and it could no longer win (`BoardSnapKind::CenteredWidth`, its label, the Spanish entry and the guide bullet are gone).
- **Tests/docs (`tests/tools_test.cpp`, `docs/USER_GUIDE.md`).** New `stackingBoxesIsStraightforward` builds two ungrouped 40 mm cubes, picks the upper one whole, hovers off-centre over the lower box's top face with the moving box still far away on screen, gets a face-to-face snap and lands the upper cube centred on top in one undo step. Updated the flush-side part of `boardSnappingAssemblesBoards` to point at the visible side face and removed its centered-width block; updated the board snapping section of the guide.

**Verified.** Debug build clean; full `ctest --output-on-failure -j 4` passes **12/12**. Committed on `dev`; marked for review.

## Session 397 — Hidden edges are not picked by Router, Fillet, Rotate or Scale

- **Occlusion check for edge and corner picks (`src/tools/tools.cpp`).** `pickEdge` and `pickVertex` only test that a point projects on screen, so tools that call them directly picked edges and corners behind a face. Select, Move and Eraser already rejected them with `hiddenBehindFaces`; Router, Fillet, Rotate and Scale did not. Added `pickVisibleEdge` and `pickVisibleVertex` (same rule, skipped while `query.seeThrough` / X-ray is on) and used them in `RouterTool::pick` and `::click`, `FilletTool::selectEdge` and `::hover`, and the `RotateTool` and `ScaleTool` hover picks. Clicking a face-covered edge with Router now shows no preview and cuts nothing unless X-ray is on.
- **One component scan per ungrouped-board pick (`src/infer/board.{h,cpp}`, `src/tools/tools.cpp`).** `ungroupedBoardFacesAt` ran `closedSolidFacesAt` and then `boardShapeForSelection`, which rescanned the mesh for face components. Added `boardShapeForClosedSolid`, which recognises the board from faces already known to form a closed component; `boardShapeForSelection` now uses it too.
- **Tests (`tests/tools_test.cpp`).** Added `hiddenGeometryIsNotPickedByRouterFilletRotateAndScale`: a hidden back edge and corner of a box are ignored by Router (no preview, no cut), Fillet (cannot select), Rotate and Scale (face hovered instead), and each reaches the hidden edge again with `seeThrough` set.

**Verified.** Debug build clean; full `ctest --output-on-failure -j 4` passes **12/12**. Committed on `dev`; marked for review.

## Session 396 — Move picks whole ungrouped boards, and cut pieces seat with socket overlap

- **Ungrouped closed boards move as one piece (`src/infer/board.{h,cpp}`, `src/tools/tools.cpp`).**
  Added `closedSolidFacesAt`/`facesFormClosedSolid` and `BoardShape::faceIds`; ungrouped closed box-like solids (for example drawn or cut boards) are now recognised by `boardShapeForSelection`. Move, Rotate and Scale pick the whole ungrouped board from a face, edge or vertex click, while an explicit existing selection on part of that board stays a single-entity edit. Ungrouped cut boards also act as snap targets, and `findBoardSnap` now uses cursor-proximity first with a board-proximity fallback. Board axis variants cover equal-extent permutations and swapped long-axis orderings, ranking finite cross-section fit first, then a cut-end score, then natural order.
- **Cut ends seat with overlap (`src/infer/board.cpp`).** `endCutDepth` measures the recessed socket floor from the current mesh bounds, and `EndToEnd`/`JointSeat` overlap the board boxes by the smaller socket depth (`min(targetDepth, movingDepth)`). For the dovetail mate in the regression case the strip depth is the target board thickness (10 mm) while the primary socket depth is 12 mm, so the pieces seat with a 10 mm overlap. Plain ends still butt on their end planes.
- **Tests and docs (`tests/tools_test.cpp`, `docs/USER_GUIDE.md`).** Added `movingUngroupedBoardsAndFittingCutPieces` covering whole-board Move/Rotate/Scale picking, explicit face selection staying a face edit, and ungrouped cut dovetail pairs (square plan and short offcut) rotating and snapping end to end with block overlap, target immobility and one-step undo. Updated the Move and board-snap guide sections.

**Verified.** Debug build clean; full `ctest` passes 11 of 12 checks — `tools_test` alone fails with only the same 33 pre-existing failures from the locally modified `projects/box_joint_router_demo.wb` (left untouched); `git diff --check` clean.

## Session 395 — Joint patterns keep the full face on split board ends and respect openings

- **Pattern frame after a prior single-joint cut (`src/tools/tools.cpp`).** A dado or other single joint across an end face splits it into fragments. `JointTool::patternAt()` now measures every coplanar fragment on the same board (the group's faces when grouped, otherwise the connected component), so a following pattern still spans the board's real face width and height and its mate matches the other board. Repeated custom tails use the same board-face lookup to recognise the existing primary frame.
- **Face openings through split and pattern cuts (`src/kernel/mesh.cpp`, `src/tools/tools.cpp`).** `Mesh::splitFaceByPolygon` now leaves openings the shape stays clear of out of the planar arrangement graph and reattaches each opening to the cell that contains it, so a spanning cut preserves the hole and the mesh stays valid. `JointTool::patternAt()` refuses a pattern footprint that crosses or swallows an opening before previewing it, matching the single-joint footprint check.
- **Tests and docs (`tests/kernel_test.cpp`, `tests/tools_test.cpp`, `docs/USER_GUIDE.md`).** Added a kernel test splitting a holed sheet clear of its opening and keeping the hole, a tool test cutting a dado then a dovetail pattern and mate on the split end face, and a tool test refusing a pattern across an opening while cutting one beside it. Updated the Joint section of the guide.

**Verified.** Debug build clean; `kernel_test` passes; full `ctest` passes 11 of 12 checks — `tools_test` alone fails with only the same 33 pre-existing failures from the locally modified `projects/box_joint_router_demo.wb` (left untouched); `git diff --check` clean.

## Session 394 — Custom dovetails cut one by one keep the board frame and mate together

- **Repeated primary pattern cuts on one end face (`src/tools/tools.{h,cpp}`).** After the first socket is cut, the end face is split into fragments, so a later single-tail cut on a fragment used the fragment's width as the pattern width; `Mate cut` then refused with "the mating face must match the first board's width and height" because the mating board was still 100 mm wide. `JointTool::patternAt()` now detects a primary cut on the same coplanar face of the same board (same group, or connected component when ungrouped) and lays the new row out in the stored full-face frame. `cutPattern()` merges the new pieces into `primaryPieces_` when they do not overlap, so one-by-one custom tails mate as one pattern, matching what `detectPrimaryCut()` already recovers after reopening a saved file. The mate preview and cut use every accumulated piece.
- **Regression test (`tests/tools_test.cpp`).** Added a case cutting three custom `count = 1` dovetail tails one by one on the same end face, then checking the mate preview finds four gaps and the through mate cut succeeds and validates.
- **Docs (`docs/USER_GUIDE.md`).** Noted that with **Fit evenly** off, custom tails cut one at a time on the same end face add up to the same primary pattern for the mate.

**Verified.** Debug build clean. `tools_test` passes the new custom-tail check and still has only the same 33 pre-existing failures from the locally modified `projects/box_joint_router_demo.wb` (left untouched); probe on synthetic 100 x 10 x 100 mm boards showed mate hover returning four gaps and the cut removing 6.252e-6 m³ (valid mesh), both ungrouped and grouped.

## Session 393 — Reopened joint projects keep their mate, and detached board caps heal

- **Primary pattern recovery on reload (`src/tools/tools.{h,cpp}`, `src/kernel/joint_pattern.{h,cpp}`, `src/render/Viewport.cpp`).** `JointTool::detectPrimaryCut()` scans the reopened geometry for a board with coplanar four-corner socket floors offset inside a face, recovers the board frame, width, height, depth, tail/pin pieces, family and count, and restores the primary cut state (including its family) so the existing **Mate cut** works on a saved project. The complement preview now builds from the recovered/stored 2D pattern pieces via `jointComplementFromPieces`, so reloaded primaries keep the same complement layout without relying on in-memory tool state. `Viewport::reloadDocument()` calls the detection after forgetting the previous primary; undo/redo still forget the remembered primary.
- **Detached cap repair on load (`src/kernel/mesh.{h,cpp}`, `src/io/document_io.cpp`).** `Mesh::repairDetachedCaps()` finds a free-standing cap face whose boundary edges geometrically match the open rim of another shell (legacy Ctrl-push detached volume), welds the cap onto the rim with outward winding, and prunes the duplicate vertices. `loadDocument()` runs it after metadata is applied, so older projects with a split board open as a closed solid and accept through mate cuts.
- **Regression tests (`tests/kernel_test.cpp`, `tests/tools_test.cpp`).** Added a kernel test building an open box with an inward free cap, checking the repair closes it, flips the face outward, restores volume and validates. Added a `tools_test` case that cuts a stopped dovetail primary, corrupts the mating board with a detached inward cap, saves/reopens through `.wb`, verifies the repaired board, recovered primary family/mate state, complementary preview and through mate cut.
- **Docs (`docs/USER_GUIDE.md`).** Noted that reopening a saved project recovers its primary pattern cut and keeps **Mate cut** ready.

**Verified.** Debug build clean. `kernel_test`, `io_test`, `ui_test`, `language_test`, `units_test`, `camera_test` and `fuzz_test` pass; `tools_test` passes the new reopened-project checks and has only the same 33 pre-existing failures from the locally modified `projects/box_joint_router_demo.wb` (left untouched). Verified against the user's `projects/dovetail_test.wb`: the loaded board is repaired, the primary dovetail is detected, and the mate cut on board B succeeds and leaves a valid mesh (removing 4.205e-6 m³).

## Session 392 — Seated mate cuts, equal-extent corner snap, and quieter Move drags

- **Mate cuts on seated boards (`src/tools/tools.cpp`, `src/model/document.{h,cpp}`).**
  `Document::cutJoints` accepts the primary board's vertices and a clearance offset: it moves that
  solid aside inside the same edit, cuts the target board, and puts the primary board back before
  committing. This stops an adjacent or overlapping primary board from blocking, splitting, or
  welding into the mate cut on a board already seated in the corner. Because the move out and back
  is inside the cut edit, undo restores the primary board at its original place and the cut stays
  one undoable geometry change.
- **Drawn boards stay recognised after joint cuts (`src/model/document.cpp`).** A grouped six-face
  eight-vertex box is tagged as a board inside the same joint edit when it is cut, so drawn-and-
  grouped boards (not only Add Board stock) still offer board snaps after joints add faces and
  vertices. Undo/redo carries the tag with the edit.
- **Equal-extent corner snap (`src/infer/board.cpp`).** Corner candidates now try every axis
  ordering allowed by equal half extents (for a 10 x 100 x 100 board, the equal 100 mm length and
  width axes), so two upright boards turned a quarter turn around Z snap into the L corner. The
  corner anchor follows the cursor along the target's full corner edge, so tall upright boards snap
  anywhere down that edge rather than only near its midpoint.
- **Less Move drag clutter (`src/tools/tools.cpp`).** A normal move drag no longer leaves a
  wireframe of the starting position; the moving geometry itself is the feedback. Alt-copy and
  array previews still show their ghost copies.
- **Tests and docs (`tests/tools_test.cpp`, `docs/USER_GUIDE.md`).** Added checks for a dovetail
  mate on two drawn 10 x 100 x 100 boards seated in an L corner (and their tags/recognition), an
  equal-extent upright corner snap aimed partway up the tall corner edge, and the empty Move drag
  preview. Updated the Move, Joint and Board guide sections.

**Verified.** Debug build clean. New checks pass; `ui_test` and `language_test` pass; `tools_test`
has only the same 33 pre-existing demo-board failures caused by the locally modified
`projects/box_joint_router_demo.wb` (left untouched); `git diff --check` clean.

## Session 391 — Custom-width joint placement and Fit evenly width fields

- **Custom-width rows follow the pointer (`src/kernel/joint_pattern.{h,cpp}`,
  `src/tools/tools.{h,cpp}`).** `JointPatternSettings::start` carries the first mouth's inset
  from the face edge; a negative value keeps the old centred layout. With **Fit evenly** off,
  `JointTool::patternAt` centers the row on the pointer's projection along the reference edge and
  clamps it so the whole row stays on the face, including the dovetail's flared far corners. The
  primary cut remembers that offset and mate cuts reuse it so complementary rows stay aligned.
  Fit-evenly rows keep their fixed face-wide layout and ignore the pointer along the edge.
- **Fit evenly fields are visibly disabled (`src/ui/JointsPanel.cpp`, `src/ui/SpanishText.cpp`).**
  While **Fit evenly** is checked, the tail/finger width and pin/gap width fields (with their labels
  and unit labels) are disabled and tooltips explain that the widths are automatic; unchecking the
  box re-enables them. This matches the kernel, which ignores those widths in fit-evenly mode.
- **Tests and docs (`tests/tools_test.cpp`, `tests/ui_test.cpp`, `docs/USER_GUIDE.md`).** Added
  coverage for custom-width box-joint and dovetail placement across the face, edge clamping, a
  fit-evenly check that pointer motion does not move the row, mate offset propagation, and the
  card's width-field enable/disable behaviour. Updated the Joint section of the guide.

**Verified.** Debug build clean. New pattern placement/mate checks pass; `ui_test` passes;
`language_test` passes. `tools_test` has only the same 33 pre-existing demo-board failures caused by
the locally modified `projects/box_joint_router_demo.wb` (left untouched). `git diff --check` clean.

## Session 390 — Dovetail options audit (docs only)

- **Placement of a repeated Dovetails pattern.** The repeated family fills the whole face from
  its reference edge: `JointTool::patternAt` takes the cursor only for the nearest-edge choice and
  for a mate's end choice, then lays the pattern over the face's full `minAlong..maxAlong` and
  `minInward..maxInward` spans. With **Fit evenly** off, `jointPattern2D` computes
  `count * tailWidth + (count - 1) * pinWidth` and centres it with equal margins
  (`(width - span) * 0.5`). There is no offset/placement option, so the user cannot choose where
  along the face the dovetail row sits; only the single **Dovetail** preset follows the cursor
  along the edge.
- **Width fields are ignored with Fit evenly on.** `JointsPanel::updateVisibility` never disables
  `tailWidth_` or `pinWidth_`; both stay editable while **Fit evenly** is checked, but
  `jointPattern2D` ignores them for the fit-evenly layout (it derives pitch from count, uses a fixed
  35% far gap, and reduces the mouth by twice the flare). Count, depth and (for dovetails) flare
  angle do affect the result. The card also shows the stored manual widths, not the effective
  computed widths.
- **No code changed.** Documented the behavior in `docs/USER_GUIDE.md`. Possible follow-ups if this
  is not the desired UX: disable or dim the width fields while Fit evenly is on, or add an
  along-edge offset control for repeated patterns.

## Session 389 — Repeated joints make a real four-wall box

- **Box assembly check (`tests/tools_test.cpp`).** Added `repeatedJointBoxAssembly()`:
  builds four walls on a rack, cuts all four corner joints through `JointTool` (three sockets,
  fit evenly, depth equal to the mating board's thickness), moves the boards into box position,
  and checks each corner pair removes exactly the `T x T x H` corner block, the mesh stays valid
  after every cut and seat, and 216 sample points per corner are covered by exactly one board (no
  overlaps, no gaps). It runs twice: Dovetails (through mates on the perpendicular broad face) and
  Box joint (stopped end-face mates). Both work in the assembled box.
- **No production code changed.** Dovetails were found to make working corner joints when the
  primary reference edge is at the outer box face and the cut depth matches the mating board's
  thickness; the same four corners were also checked with the Box joint family.

**Verified.** Debug build clean; the new box checks pass for both families. `ui_test` and
`language_test` pass. `tools_test`'s only failures remain the pre-existing woodworking demo
assertions caused by the locally modified `projects/box_joint_router_demo.wb` (left untouched).
`git diff --check` clean.

## Session 388 — Joints card and joint behavior fixes

- **Card hint (`src/ui/JointsPanel.cpp`).** The hint label printed literal `\u2190` / `\u2192`
  escapes instead of the turn arrows; it now shows the arrows and mentions **M** arming **Mate
  cut** after a pattern cut.
- **Mate cut state follows the tool (`src/tools/tools.{h,cpp}`, `src/render/Viewport.{h,cpp}`,
  `src/ui/MainWindow.{h,cpp}`, `src/ui/JointsPanel.{h,cpp}`).** Added `JointTool::mateAvailable()`
  (a primary cut exists in the current family) and `JointTool::forgetPrimaryCut()`. Switching the
  family away from the primary's disables the card's **Mate cut** box and checking it is refused;
  switching back re-enables it. Undo, redo and document reload forget the remembered primary cut,
  emit `jointSettingsChanged()`, and the card's box is disabled and unchecked. The card sync now
  lives in `MainWindow::syncJointsPanel()` so tool changes, keyboard changes and cuts all go
  through one path; `setMateAvailable` also unchecks a box it disables.
- **Wheel and readout in pattern mode (`src/render/Viewport.cpp`).** Shift+wheel no longer edits
  the unused single-cut width while a pattern family is active: with **Fit evenly** it steps the
  socket count, and with custom widths it grows/shrinks the finger and gap widths together.
  Ctrl+wheel adjusts the pattern depth. The measurement readout shows socket count × depth in
  pattern mode instead of the stale single width.
- **Idle card state (`src/ui/JointsPanel.cpp`, `src/ui/MainWindow.cpp`).** Leaving the Joint tool
  now unchecks the family buttons and hides both field groups, matching the existing preset
  clearing; re-entering the tool restores the tool's family and pattern fields.
- **Tests (`tests/tools_test.cpp`, `tests/ui_test.cpp`).** Tool coverage checks mate availability
  across family switches and after `forgetPrimaryCut()`. UI coverage checks the hint arrows, the
  family clearing on tool change, and a viewport-level pattern cut followed by undo: the card
  enables **Mate cut** after the primary cut, arms it, and disables/unchecks it after undo.

**Verified.** Debug build clean; `ui_test` and `language_test` pass. `tools_test` passes the new
joint checks; its only failures are the pre-existing woodworking demo assertions because the
local `projects/box_joint_router_demo.wb` working copy has been saved with joints cut (not touched
by this session).

## Session 387 — Push/pull keeps its preview on the pointer through every camera gesture

- **Anchored pans ignore the preferences (`src/model/camera.{h,cpp}`, `tests/camera_test.cpp`).**
  An ordinary pan still follows the pan-speed slider and Invert Pan, but a pan anchored on a live
  extrusion moves that grabbed point one pixel per pixel. This was the remaining drift in the
  user's setup, where pan speed is 0.85 rather than the default.
- **Preview and measurement are anchored separately (`src/tools/tools.{h,cpp}`).** The measured
  distance still uses the clicked point's normal line, so crossing other geometry and returning
  stays path-independent. A second plane point follows the cursor's projection onto that line, and
  the preview/pan anchor is measured from it. Sideways pointer motion therefore no longer leaves
  the preview permanently beside the cursor.
- **Camera gestures re-base the drag (`src/tools/tools.{h,cpp}`, `src/render/Viewport.cpp`).**
  On an orbit, pan or touchpad swipe the cursor moves with the gesture but the distance does not.
  Push/pull now re-anchors its measurement line under the pointer at the held distance, so the
  next drag step continues from the pointer instead of carrying the camera's screen-space gap.
  Touchpad swipes use the same gesture flag, and a swipe pan during a live pull is anchored on the
  preview like a middle-drag pan.
- **Tests (`tests/tools_test.cpp`).** Added regressions for an orbit followed by a resumed drag and
  for sideways pointer motion followed by a normal step, both checking the preview stays under the
  pointer.

**Verified.** Debug build clean; full `ctest --output-on-failure -j 4` passes **12/12**. A headless
probe now reports zero preview/cursor error through orbit, pan at 0.5/0.85/1.5 pan speeds, inverted
pan, orthographic pan, multi-direction panning, sideways drags, and the drags that resume after
each.

## Session 386 — Camera pans do not drag the live extrusion off the pointer

- **Camera gestures no longer feed pointer motion into Push/Pull (`src/infer/infer.h`,
  `src/tools/tools.cpp`, `src/render/Viewport.{h,cpp}`).** A Shift+middle-drag pan or middle-drag
  orbit moves both the camera and the pointer across the screen. The viewport now marks those hover
  refreshes as camera gestures, and Push/Pull records the new pointer pixel as the baseline for the
  next drag without measuring the gesture as pull distance. Before this, panning up and down while
  extruding turned the vertical pan drag into push/pull motion and left the preview far from the
  pointer.
- **Panning stays anchored on the preview (`src/model/camera.{h,cpp}`, `src/render/Viewport.cpp`,
  `src/tools/tools.{h,cpp}`).** `Camera::pan` can take an optional world anchor and scale its pan
  by that point's depth, like zoom's surface anchor. During a live extrusion the viewport passes
  the current preview point, so a pan slides the preview with the pointer instead of leaving a
  depth-parallax gap; the pull distance itself does not change. Release refreshes after camera
  drags also sync the pointer without pulling.
- **Tests and docs (`tests/camera_test.cpp`, `tests/tools_test.cpp`, `docs/USER_GUIDE.md`).** Added
  a camera test that an anchored pan moves the anchor by the drag pixels at a nearer depth, and a
  Push/Pull test that a vertical pan keeps the distance fixed, keeps the preview under the pointer,
  and resumes tracking after the pan. Updated the Push/Pull section of the guide.

**Verified.** Debug build clean; full `ctest --output-on-failure -j 4` passes **12/12**; a headless
pan probe shows the preview under the pointer through a 60 px upward pan and the next drag.

## Session 385 — Push/pull tracks the pointer smoothly through snaps and perspective

- **Free and snapped distance kept apart (`src/tools/tools.h`, `src/tools/tools.cpp`).** The
  push/pull tool now keeps the pointer's free distance separate from the preview distance a
  target face or parallel plane snaps to. The free distance keeps measuring while a snap is
  active, so leaving a snap returns the preview to the pointer instead of continuing from the
  snapped plane, and dragging steadily out of a parallel snap releases it instead of re-snapping
  to the same plane every frame.
- **Perspective-accurate tracking (`src/tools/tools.cpp`).** Pointer steps are mapped onto the
  projected normal line through the current preview point, solving the projection at the current
  depth instead of integrating a fixed scale from the click point. The preview stays under the
  pointer through long perspective pulls and fast or coalesced mouse moves, while camera-only
  refreshes still keep the current offset and a zoom continues from where it left off.
- **Parallel-only snapping (`src/tools/tools.cpp`).** Target-face snapping now only accepts faces
  parallel to the moving face; tilted and perpendicular faces no longer capture the drag with a
  bogus intersection distance. The parallel-plane snap uses the local preview scale.
- **Tests and docs (`tests/tools_test.cpp`, `docs/USER_GUIDE.md`).** Added regression coverage for
  leaving a target face, ignoring a tilted face, perspective tracking along the normal, and
  releasing a parallel snap with one-pixel drag steps. Updated the Push/Pull section of the guide.

**Verified.** Debug build clean; full `ctest --output-on-failure -j 4` passes **12/12**; the
dovetail value-variation harness passes and `projects/dovetail_box.wb` loads.

## Session 384 — Dovetail corner mates can pick either end of the broad face

- **Dovetail mate end selection (`src/tools/tools.cpp`).** The corner-mate search for a Dovetails
  family always laid the complementary band at one fixed end edge of the perpendicular board's
  broad face, regardless of where the pointer was. It now checks both end edges and picks the one
  nearest the pointer, reversing the pattern's inward direction when the far end is chosen. Hovering
  near either end of that board now previews and cuts the mate there.
- **Tests and docs (`tests/tools_test.cpp`, `docs/USER_GUIDE.md`).** Extended the corner-dovetail
  test to hover the broad face near both ends and check the preview band lands at the low end and
  at the high end respectively before cutting. Documented the pointer-based end choice in the Joint
  section.

**Verified.** Debug build clean; full `ctest --output-on-failure -j 4` passes **12/12**; the
value-variation harness passes; box generator still validates and saves `projects/dovetail_box.wb`.

## Session 383 — Through-dovetail box sample and cut face/group fixes

- **Sample model (`projects/dovetail_box.wb`).** Built a 300 x 200 x 140 mm open box from four
  19 mm walnut walls (Front/Back 300 mm, Left/Right 200 mm) joined at all four corners with through
  dovetails cut by the Joint tool: four primary tails per end at 35 mm pitch and 10 degrees, with
  complementary through-gap mates. The boards were cut on a non-overlapping rack, moved into place
  with `moveVertices`, and an inset 6 mm pine bottom panel added. The saved project reloads with
  five groups (four tagged boards with 35 mm joint pitch plus the bottom panel), a valid mesh, and
  the expected cavity volume (0.002712504 m3; 158 faces, 296 vertices, 572 triangles).
- **Stable face IDs through through-cuts (`src/kernel/mesh.cpp`).** `splitFaceByPolygon` now keeps
  the original face ID on a surviving piece of the old face outside the drawn polygon (or another
  surviving in-face piece) instead of assigning it to an arbitrary first cell that a through cut
  could later remove. This keeps selections, groups and finishes attached to the surviving
  remainder. `kernel_test` checks the ID lands on the old remainder after a boundary-touching split.
- **Grouped boards keep cut geometry (`src/model/document.cpp`).** `cutJoint` and `cutJoints` adopt
  the faces a cut adds into the cut face's group before reconciling, so split fragments, walls and
  floors remain part of the board, move with it, and return to their group on undo/redo. Added
  `tools_test` coverage for grouped through-dovetail cuts, moving the cut board through its group
  vertices, and undo/redo restoring the group membership.

**Verified.** Debug build clean; `ctest --output-on-failure -j 4` passes **12/12** including the
extended `kernel_test` and `tools_test`; the generator checks mesh validity, exact removed volume
at every corner, assembly bounds, final volume, finishes, and save/reload of the box. Committed on
`dev`.

## Session 382 — Through cuts and dovetail corner mates

- **Through-cut kernel (`src/kernel/mesh.{h,cpp}`).** Added `Mesh::extrudeFaceThrough(face)`:
  pushes a face footprint along -normal all the way to the opposing far face, subtracting the exit
  polygon from the far surface in 2D (interior hole via `splitFaceByInnerLoop`, boundary-touching
  slot via `splitFaceByPolygon` and removing the inside cells) and subtracting the swept rectangle
  from every side face the footprint runs out through. Side faces the cut does not open still get
  wall quads. The mesh is validated on a scratch copy and untouched on refusal.
- **Document and tool wiring (`src/model/document.{h,cpp}`, `src/tools/tools.{h,cpp}`).**
  `cutJoints`/`cutJointFootprint` take an optional `through` flag. `JointTool` remembers whether the
  current pattern is through (`patternThrough()`). A mutually perpendicular dovetail mate now
  finds the mating board's broad face parallel to the primary end face (width match, longer along
  the primary's thickness axis than the pattern height, boundary edge at the low-inward end) and
  lays the complement out in the band from that end edge as a through cut. Parallel and
  perpendicular box-joint mates keep their previous stopped behaviour.
- **Tests (`tests/tools_test.cpp`).** New corner-dovetail block cuts the primary end-face tails,
  checks mate mode selects the perpendicular board's broad face with `patternThrough()`, cuts the
  four complementary gaps, validates the mesh, checks the combined removed volume equals the
  whole pattern face through the board, and undoes in one step.
- **Docs.** `USER_GUIDE.md` Joint section and `PROJECT_GUIDE.md` §7.2 describe the through dovetail
  corner mate and `extrudeFaceThrough`.

**Verified.** Debug build clean; full `ctest --output-on-failure -j 4` passes **12/12** including
`tools_test` with the new through-dovetail coverage; `git diff --check` clean. Committed and pushed
on `dev`.

## Session 381 — Perpendicular mate cuts and corner board snap

- **Mate cuts on any face orientation (`src/tools/tools.cpp`).** `JointTool::patternAt` no longer
  requires a parallel mating face. A candidate face qualifies when it contains the primary
  pattern's along axis and matches its width and height; the complement is laid out in the
  candidate's own face frame (parallel faces keep the previous world-frame mapping). This lets a
  perpendicular corner end face receive the complementary box-joint pattern; the depth still sets
  how far the fingers reach, so it should equal the mating board's thickness.
- **Corner joint board snap (`src/infer/board.{h,cpp}`, `src/ui/SpanishText.cpp`).** New
  `BoardSnapKind::Corner`. When a moving board is turned upright around the shared width axis
  (its length/thickness axes swapped with the target's thickness/length axes), Move offers a corner
  seat: the four target corner edges are candidates and the cursor picks the nearest; the board
  lands with each end face flush against the other board's outer broad face and the widths
  centred. Ordinary translation snaps are skipped for that pose, and JointSeat now requires aligned
  length and width axes.
- **Tests (`tests/tools_test.cpp`).** New perpendicular-mate block cuts a box-joint pattern on
  one end face and its complement on a perpendicular board end, checking the found face, removed
  volume, mesh validity and one-step undo. New corner-snap block rotates a board upright and
  checks the corner candidate, landing bounds, target unchanged, mesh validity and undo.
- **Docs.** `USER_GUIDE.md` Board snapping and Joint sections and `PROJECT_GUIDE.md` §7.2 record
  the corner mate and corner snap, and note that dovetails remain stopped sockets so a true
  through-dovetail corner still needs a through-cut kernel path.

**Verified.** Debug build clean; full `ctest --output-on-failure -j 4` passes **12/12** including
`tools_test` with the new perpendicular mate and corner-snap coverage; `git diff --check` clean.
Changes are uncommitted on `dev`. Next joint step: through-cut support in the kernel and the
broad-face mate socket for dovetail corners.

## Session 380 — CI portability fixes and failure reporting

- **What failed on GitHub.** Run 50711722471 on `9a70166` had `windows` fail at Build and
  `linux-release` fail at Test. The `linux-release` job has been red since it was introduced in
  `a7dab45`, while `linux` (Debug), `sanitizers` and the local Debug/Release builds pass.
- **Portability includes.** `src/kernel/joint_pattern.cpp` now includes `<numbers>` explicitly
  for `std::numbers::pi` (MSVC did not get it transitively), `src/render/Viewport.cpp` includes
  `<QCoreApplication>` (Ubuntu 24.04/Qt 6.4 did not get it transitively), and `RouterCues.h`
  forward-declares `Mesh` as `class` to match its definition.
- **CI diagnostics (`.github/workflows/ci.yml`).** The `linux-release` Test step tees ctest output
  to `ctest.log`, emits one `::error` annotation per failed test with its output, and still exits
  with ctest's own status. That exposed the two red checks: `kernel_test` (vertical post finish
  axis) and `render_smoke` (stored grain direction).
- **Linux Release finish-axis fix (`src/kernel/triangulate.cpp`).** FMA contraction leaves tiny
  off-diagonal terms in the covariance matrix; the Jacobi rotation mishandled the sign of a tiny
  `apq`, producing a huge angle and NaNs. The eigenvector ordering then collapsed to the per-face
  fallback: the vertical post got an X grain axis and stored grain did not reach the shader. The
  rotation now uses the standard stable `tau` formulation. Extended the vertical-post diagnostic
  in `tests/kernel_test.cpp` with the observed finish parameter values.

**Verified.** Debug and Release builds pass full `ctest --output-on-failure -j 4` **12/12**
locally; `-march=native` (FMA) reproduced the `kernel_test`/`render_smoke` failures before the fix
and passes both after it; workflow YAML parses. GitHub CI run 50730802932 on `1c6d83f` passed all
jobs (`linux`, `linux-release`, `windows`, `sanitizers`).

## Session 379 — Persist board metadata across save and reload

- **Board metadata persistence (`src/io/document_io.cpp`, `src/model/document.{h,cpp}`).**
  Bumped `.wb` to format **v22**. Group entries can now carry `board 1` (the Add Board tag that
  keeps cut boards recognisable) and `jointpitch <metres>` (the repeated joint pattern pitch used
  by **Joint seat**). Older files load as before; malformed v22 entries, metadata in a pre-v22
  file, negative/non-finite pitch and board metadata on components are refused without touching
  the open document. Added `Document::setGroupBoardTag` as an undoable group edit, used when
  restoring the saved tag.
- **Tests (`tests/io_test.cpp`).** Added `boardMetadataRoundTrips`: a board cut into extra faces
  keeps its tag and pitch through save/load, reloads with `BoardShape::halfPitch` intact, tag
  clearing undoes/redoes, and malformed board metadata streams are refused. Updated current-format
  assertions to v22.
- **Docs.** `USER_GUIDE.md` notes that the Add Board tag and joint pitch persist; `PROJECT_GUIDE.md`
  §7.17 records the v22 group metadata.

**Verified.** Debug build clean (existing unrelated missing-field-initializer warnings remain);
full `ctest --output-on-failure -j 4` passes **12/12**, including `io_test` with the new board
metadata coverage. Committed on `dev`.

## Session 378 — Board snapping and assembly movement (roadmap 20)

- **Board recognition (`src/infer/board.{h,cpp}`).** Added `BoardShape` (groupId, centre,
  sorted principal axes for length/width/thickness, half extents and half-pitch) and
  `boardShapeForGroup`/`boardShapeForMesh`/`boardShapeForSelection`. Closed six-face eight-corner
  grouped boxes are recognised from geometry; Add Board tags its group (`Group::isBoard`) so a
  board keeps being recognised after joint or router cuts add faces. Principal axes come from the
  face normals with the best-aligned, smallest-volume orthogonal triple, so rotated boards keep
  their length/width/thickness axes. Added `BoardShape::extentAlong`, `previewAt` and a board-snap
  candidate helper `findBoardSnap` covering end-to-end, face-to-face stacking, flush-side
  alignment, centered-width alignment and joint-seat placement.
- **Joint pitch metadata.** `Group::jointPitch` stores the repeated pattern pitch;
  `Document::setGroupJointPitch` records it when `JointTool::cutPattern` cuts a multi-socket
  pattern, and `BoardSnapKind::JointSeat` uses half the pitch along the width when seating two cut
  boards end to end.
- **Move and viewport.** `MoveTool` recognises a fully selected grouped board, computes board
  snap candidates against all other boards during a drag (skipping the moving group), lands the
  board at the snapped translation and exposes the candidate kind, target, anchor, offset and
  landing-box preview. Viewport draws the dashed landing outline and a cursor readout naming the
  snap kind and move offset, and adds the snap name to the status line. Free dragging elsewhere,
  Ctrl below-ground, Alt-copy, arrow-axis lock and one-step undo remain intact. Spanish entries
  added for the snap labels and readout format.
- **Tests (`tests/tools_test.cpp`).** New `boardSnappingAssemblesBoards` checks board recognition
  and rotated principal axes, end-to-end/flush-side/centered-width/face-to-face landing bounds,
  joint-seat half-pitch placement, candidate kind/preview/offset reporting, target board
  unchanged, undo restoring the moving board, free dragging away from boards, and that grouped
  non-board panels and open geometry do not board-snap.
- **Docs.** `USER_GUIDE.md` Board section covers board snapping; `PROJECT_GUIDE.md` §7.17 notes
  the optional board/joint hints; roadmap item 20 removed.

**Verified.** Debug build clean; full `ctest --output-on-failure -j 4` passes **12/12** (including
`tools_test` with the new board snapping coverage).

## Session 377 — Nested annotations, autosave recovery, Scale tool pass (roadmap 14, 17, 21)

- **Nested annotations (roadmap 14).** Added `AnnotationOwner` (`None`/`Group`/`Component`)
  to `src/kernel/types.h` and stored it on guides (`Segment`), points, dimensions and text
  labels; `Document::addGuide/addPoint/addDimension/addText` accept an optional owner,
  `setAnnotationOwner` sets one after the fact, and `.wb` format **v21** writes `owner` lines
  mapping annotations to the written group/component collections. The SketchUp exporter writes
  each owner's guides, points, dimensions and leader texts into that definition's builder, and
  the root gets only document-level annotations; the importer reads annotations from each
  definition's local records, transforms points and vectors by the base occurrence transform and
  tags them with the owning group or component. A single-placement group also picks up annotations
  collected at top-level. `io_test` round-trips a group and a nested component each holding a
  label, dimension, guide and point, checking transformed anchors, offsets and endpoints.
- **Autosave and crash recovery (roadmap 17).** Auto-save no longer overwrites the user's file
  or leaves `.bak` copies; it writes a serialized `.wb` recovery snapshot plus a `.path` metadata
  file into a per-user recovery directory (`WB_RECOVERY_DIR` overrides it for tests/portable
  runs) through `writeRecoverySnapshot`/`clearRecoverySnapshot`/`findRecoverySnapshots`/
  `loadRecoverySnapshot`/`removeRecoverySnapshot` in `src/io/document_io.{h,cpp}`. Untitled
  dirty documents get a snapshot too. Saving, Save As (old and new path), New, Open and normal
  window close clear the document's snapshot; on startup `MainWindow::offerRecovery()` prompts
  Restore or Discard for each snapshot (closing the prompt keeps it), and restoring loads the
  document modified with the original path attached and removes the snapshot. `io_test` covers
  snapshot round-trip, malformed metadata/removal and untitled slots; `ui_test` covers auto-save
  writing only the snapshot, cleanup after save, and restoring after a simulated crash.
- **Scale tool interaction pass (roadmap 21).** `ScaleTool` now exposes the reference snap,
  handle axis/span/mode, live resulting size and refusal reason; `parseHandleTyped` reads a bare
  number or unit-suffixed length as an absolute target size while keeping a trailing `x` as
  factor syntax. Handle drags carry axis and span so typed sizes preview and commit on that axis;
  `previewHandleLength`/`applyHandleLength` support imports and tests. Reference points and handle
  drags use inference snapping with grid-step fallback and expose the snap marker. The viewport
  adds a cursor readout of the live axis/size, status/hint size input, larger hovered/active
  handles, a pivot stem and anchor marker, live handle markers, and surfaces refusal explanations
  in the measurement box; the prompt names the active axis and size. Tests cover axis/span,
  absolute size in mm and project units, factor syntax, snap marker, prompt text, resulting
  extents, undo, identity refusal and planar-bend refusal. `SpanishText.cpp` covers the new prompts
  and refusal strings.
- **Docs.** `USER_GUIDE.md` updated for Scale interaction, autosave recovery and nested SketchUp
  annotations; `PROJECT_GUIDE.md` nested-annotation mapping notes updated; roadmap items 14, 17
  and 21 removed.

**Verified.** Debug build clean; full `ctest --output-on-failure -j 4` passes **12/12** (including
`io_test`, `tools_test`, `ui_test`, `language_test`, `render_smoke` and screenshot checks).
Changes are uncommitted on `dev`.

## Session 376 — Hide rest of model while editing a component (roadmap 16)

- **Render filter (`src/model/document_render.{h,cpp}`).** `renderDocument(document, onlyComponent)`
  now takes an optional component id. When set, the result keeps only that definition's own base
  faces and edges (deduplicated, skipping softened edges) and drops outer geometry, other
  components and every placement; an unknown id returns an empty mesh. The document itself is
  untouched, and `onlyComponent = -1` is the previous full render.
- **Viewport (`src/render/Viewport.{h,cpp}`).** New `hideRest_` state with `hideRestOfModel()`,
  `setHideRestOfModel(on)` and `hiddenRestComponent()` (the id the filter applies to, or -1).
  `rebuildModel` passes the open component id to `renderDocument` and skips loose edges and guides
  while filtering; entering and leaving a component edit rebuilds when the toggle is on. While the
  rest is hidden, `selectTargetOutsideComponent` returns false so a click cannot leave the edit
  by hitting geometry the user cannot see (Escape or Finish still leaves).
- **Settings (`src/ui/MainWindow.{h,cpp}`, `src/ui/SpanishText.cpp`).** New checkable
  **Settings -> Hide Rest of Model** action wired to the viewport, persisted as
  `display/hideRestOfModel` and restored on startup like the other display styles. Spanish
  entries added for the action, status tip and on/off messages.
- **Tests (`tests/tools_test.cpp`, `tests/ui_test.cpp`).** New
  `hideRestOfModelFiltersRenderToTheComponent` checks the filtered triangle count and edges, that
  outer face and linked placement geometry are absent, the unknown-id case and that the full
  render is unchanged. `ui_test` checks the action exists and toggles the viewport setting, that
  an open edit filters only while the rest is hidden, and that leaving the edit restores the
  view; it undoes its temporary face/component so later checks start clean.
- **Docs.** `PROJECT_GUIDE.md` §7.14, `USER_GUIDE.md` display styles, `ROADMAP.md` item 16
  removed.

**Verified.** Debug build clean; full `ctest --output-on-failure` on `DISPLAY=:1` passes
**12/12**; `git diff --check` clean. Changes committed and pushed on `dev`.

## Session 375 — Router cue render coverage, mate auto-find, woodworking demo walkthrough

- **Router cue shared painter (`src/render/RouterCues.{h,cpp}`, `src/render/Viewport.cpp`,
  `CMakeLists.txt`, `tests/render_smoke.cpp`).** Moved the reference/bearing face tint and label
  drawing out of `Viewport` into a QtGui-only helper so the headless render harness uses the same
  code. New `routerFaceCuesRenderOffscreen` in `render_smoke` paints onto a `QImage` and checks
  reference/bearing tint dominance, face swapping and the bearing-off case, writing
  `render_router_cues.png`.
- **Mate-cut auto-find (`src/tools/tools.{h,cpp}`, `tests/tools_test.cpp`).** Primary pattern cuts
  now record their world frame (along/inward/normal/anchor vectors, face id and group id); in mate
  mode `JointTool` prefers the hovered face when it matches, otherwise searches parallel faces for
  the same width/height with a boundary edge on the low-inward side, prefers the matching normal
  direction for ties and picks the nearest matching end to the pointer. Preview and cut both use
  the resolved face and its normal for polygon winding. New tool test hovers a side face of the
  second board and verifies the top face is found, the complementary volume is removed and undo is
  one step.
- **Demo model and walkthrough (`projects/box_joint_router_demo.wb`, `docs/USER_GUIDE.md`,
  `tests/tools_test.cpp`).** Added an oak three-board demo: two 1x4 boards end to end across a gap
  for the box joint and a separate 1x4 board for a round-over, with step labels. `USER_GUIDE.md`
  describes the mate auto-find and adds a step-by-step woodworking walkthrough. New
  `woodworkingDemoWalkthrough` test loads the shipped demo, cuts the primary and mate box joints,
  cuts a 6 mm round-over and validates the mesh at each stage; `tools_test` receives the source
  directory define to locate the demo.

**Verified.** Debug build clean; `tools_test` and `render_smoke` pass; full
`ctest --output-on-failure` on `DISPLAY=:1` passes **12/12**; `git diff --check` clean. Changes
from this session are committed on `dev`.

## Session 374 — Board stock picker, Router tool, and multi-tail joiner patterns

- **Board stock card (`src/ui/BoardsPanel.{h,cpp}`, `src/render/Viewport.{h,cpp}`,
  `src/ui/MainWindow.cpp`).** New right-side Board stock card lists all nine dressed stock sizes as
  visible buttons with formatted dimensions plus an editable length in project units. Choosing
  Board opens it automatically; clicking a size or editing length updates the live preview, and
  the card stays in sync with `[`/`]` cycling and typed lengths. The Board preset and length are
  remembered; `SpanishText.cpp` covers the card.
- **Router tool (`src/kernel/mesh.{h,cpp}`, `src/model/document.{h,cpp}`,
  `src/tools/tools.{h,cpp}`, `src/render/Viewport.{h,cpp}`, `src/ui/RouterPanel.{h,cpp}`,
  `src/ui/MainWindow.cpp`).** Added `RouterBitKind` (RoundOver, Chamfer, Rabbet), `RouterBit`,
  `routerProfile`, `RouterRefusal`, `Mesh::routerEdge`/`routerEdgeRefusal`, and an undoable
  `Document::routerEdge` wrapper. The kernel sweeps the 2-D profile along a straight convex edge
  into strip/cap faces with geometry-only results; shallow/deep round-over lands, chamfer clipping
  and rabbet steps are modelled. `RouterTool` previews the sweep on hover, keeps reference/bearing
  faces, swaps them with Tab or adjacent-face click, cycles bits with `[`/`]`, accepts typed
  depth/size/angle, and refuses invalid/open/concave/coplanar/curved/too-short/over-large edges
  with reasons. Viewport tints and labels reference/bearing faces and draws the profile preview;
  command bar gets Router (U) and the Router bit card offers all bits, dimensions, angle and
  bearing switch.
- **Repeated joints and mate cuts (`src/kernel/joint_pattern.{h,cpp}`,
  `src/model/document.{h,cpp}`, `src/tools/tools.{h,cpp}`, `src/ui/JointsPanel.{h,cpp}`).** Added
  2-D `jointPattern2D` for through-dovetail and box/finger families with fit-evenly or custom
  tail/finger and pin/gap widths, dovetail flare angle, and complementary mating patterns. Fixed
  the complement edge-gap case for fit-evenly box joints. `Document::cutJoints` cuts all pattern
  polygons as one undoable command with full rollback on failure; `JointTool` gained family mode,
  pattern settings/preview, mate mode and primary-board memory. The Joints card offers One joint,
  Dovetails and Box joint families with count/widths/angle/depth, Fit evenly and Mate cut (M)
  controls; single presets and their remembered dimensions are preserved.
- **Tests and docs.** Added kernel router-profile/sweep/volume/refusal tests, tool tests for
  Router preview/reference/bearing/cut/undo/refusal and box/dovetail patterns plus mate
  complement/undo, and UI tests for the Board stock card, Router bit card and Joint family
  controls. Updated `USER_GUIDE.md`, `PROJECT_GUIDE.md`, removed roadmap items 18 and 19, and
  added Spanish entries for the new cards/prompts. The Router reference/bearing face cues are drawn in
the viewport overlay but have no dedicated offscreen pixel test yet; UI tests cover the card and
state wiring only.

**Verified.** Debug build clean; `kernel_test`, `tools_test` and `ui_test` pass; full
`ctest --output-on-failure` on `DISPLAY=:1` passes **12/12**. Changes are uncommitted on `dev`.

## Session 373 — Woodworking direction; quick Add Board tool (roadmap prep)

- **Roadmap/PROJECT_GUIDE.** Documented the woodworking direction with concrete, verifiable
  roadmap items 18–22: Router tool with round-over/chamfer/bearing bits and reference/bearing-face
  preview; multi-tail dovetail and box/finger joints with matching mate cuts; board snapping and
  assembly movement; Scale tool interaction pass; and an explicitly exploratory structural load
  check with a realistic estimate-only scope (beam/frame model, not general FEA). Added
  PROJECT_GUIDE §2 woodworking direction and §7.17 invariant that boards/joints/router cuts are
  ordinary geometry, not parametric history, and that any load analysis stays optional/outside the
  kernel.
- **Add Board (`src/model/document.{h,cpp}`, `src/tools/tools.{h,cpp}`).** `Document::addBoard`
  creates an axis-aligned board (length +X, width +Y, thickness +Z) as a closed grouped solid in
  one undo step. `BoardTool` provides nine dressed nominal stock presets (1x2, 1x3, 1x4, 1x6,
  2x2, 2x3, 2x4, 2x6, 4x4; millimetre dimensions), default 2x4 at 1.2 m, live wireframe preview on
  the snapped ground/face point, typed length via measurements box, `[`/`]` preset cycling, and a
  prompt showing the selected stock and length. Boards are named `Board <preset>` as groups.
- **Shell wiring (`src/render/Viewport.{h,cpp}`, `src/ui/MainWindow.cpp`, `LucideIcons`,
  `SpanishText.cpp`).** New `ToolKind::Board` on the command bar with shortcut K and a board glyph;
  hover, preview, click, typed-length preview/commit, reset/cancel, hints and status all wired;
  Spanish strings added. Tool Guide card not added yet (guide test expects 23 playable cards).
- **Tests.** New `boardToolPlacesQuickStock` in `tests/tools_test.cpp` covers presets/dimensions,
  preview geometry, named grouping, placement bounds, typed length, single-step undo/redo and
  invalid input; `tests/ui_test.cpp` command-bar counts updated for the Board tool.
- **Docs.** `USER_GUIDE.md` command bar/tool table and new Board section added.

**Verified.** Debug build clean; `boardToolPlacesQuickStock`/`tools_test` passes; `ui_test` passes;
full `ctest --output-on-failure` on `DISPLAY=:1` passes **12/12**; `git diff --check` clean. Changes
from this session are committed on `dev`.

## Session 372 — Loose lines and vertices in selection (roadmap 15)

- **Vertex box selection (`src/tools/tools.cpp`).** `SelectTool::boxSelect` now gathers mesh
  vertices whose projected corner lies inside the drag box (within the active component scope),
  merges them additively like faces and edges, and keeps them in the non-additive selection. Loose
  lines were already hoverable, click-selectable, box-selectable, additive and wired into
  Move/Rotate/Scale/copy/delete; grouped vertices resolve through their owning group's faces on
  both click and box selection.
- **Test (`tests/tools_test.cpp`).** New `selectionBoxesLooseLinesAndVertices` covers clicking and
  Shift-clicking a loose line, selecting a corner vertex with a box, additive box selection with
  an existing face/vertex/segment set, moving a selected loose line through the Move tool, and
  whole-group resolution for a grouped vertex by click and box.
- **Docs.** `USER_GUIDE.md` selection and limitations sections updated; `ROADMAP.md` item 15
  removed.

**Verified.** Debug build clean; `tools_test` passes; full `ctest --output-on-failure` on
`DISPLAY=:1` passes **12/12**; `git diff --check` clean.

## Session 371 — Export scenes and hidden visibility to SketchUp (roadmap 13)

- **Scene/hidden export (`src/io/export_skp.cpp`).** Saved Workbench scenes are now written as
  SketchUp pages with target, distance, yaw, pitch, perspective/parallel projection and parallel
  visible height. Hidden placements are written with SketchUp's hidden instance flag; each scene's
  hidden-instance set is resolved to the exported placement handles and written as the page's
  hidden-entity list. Implicit base instances have no handle and are not hidden.
- **Vendored OpenSKP builder (`create.hpp`, `create.cpp`).** `SkpBuilder::add_instance`,
  `add_group_instance` and the nested `ComponentDefinitionBuilder` equivalents return an opaque
  instance handle (also returned for nested placements). `SceneOptions::hidden_instances` accepts
  those handles; `add_scene` validates them and the legacy CViewPage writer stores their archive
  slots in the hidden-entity list. `write_instance`/`write_group` now return the object slot.
- **Import (`src/io/import_skp.cpp`).** Hidden instance flags on placements and each page's
  hidden-entity persistent ids are mapped back to Workbench placement ids; scenes capture their
  own hidden sets and the document's model-level hidden set is restored after the scene loop.
- **Test (`tests/io_test.cpp`).** New `sketchUpExportRoundTripsScenesAndHidden` exports a model
  with two linked placements (one hidden), a perspective and a parallel scene with different
  hidden sets and checks the parsed SketchUp pages/hidden flags/ids, then re-imports and checks
  scene names, cameras, document hidden set and per-scene hidden sets.
- **Docs.** `PROJECT_GUIDE.md` §7.10, `USER_GUIDE.md` and `ROADMAP.md` updated (item 13 removed).

**Verified.** Debug build clean; `io_test` passes with the new round-trip test; full
`ctest --output-on-failure` on `DISPLAY=:1` passes **12/12**; `git diff --check` clean.

## Session 370 — Merge triangulated smooth faces on SketchUp import; roadmap follow-ups

- **Pallet hover bug (`src/io/import_skp.cpp`, `tests/io_test.cpp`).** Pallet’s source file stores
  its planar faces as triangles; 354 coplanar triangle pairs are joined by softened diagonals, so
  hovering a visually square face picked and highlighted only one triangle. The importer now groups
  simple coplanar faces sharing a soft/smooth edge with the same colour, finish and grain, computes
  the merged boundary/holes and adds one polygon before applying smooth edge flags. Hard diagonals
  and differently painted halves remain separate. New test `sketchUpImportMergesSmoothTriangles`
  checks all three cases and mesh validation.
- **Sample results.** Pallet now imports as 186 faces (180 quads, six 32-gons), 296 vertices, 2
  components, 1 nested placement, 72 remaining soft edges; Perforated Screen as 2,246 faces
  (2,236 quads, ten octagons) instead of 4,532; both validate and still export/re-import with
  identical face, component, placement, soft-edge, triangle and line counts (Pallet renders the
  same 540 triangles as before). The probe lives under `build/` and is not committed.
- **Roadmap.** Added items 13–17 from the follow-up list: export scenes and hidden visibility to
  SketchUp, nested annotations inside definitions, loose lines/vertices in selection, hide-rest
  component editing, and autosave/crash recovery. Updated `PROJECT_GUIDE.md` §7.10 and
  `USER_GUIDE.md` for the import merge.

**Verified.** Debug build clean; `io_test` passes with the new merging test; full
`ctest --output-on-failure` on `DISPLAY=:1` passes **12/12**; `git diff --check` clean. The earlier
session 369 work is committed as `3f5af97`.

## Session 369 — Make Unique for nested components and sample round-trip smoke check

- **Nested Make Unique (`src/model/document.cpp`, `src/model/document.h`).**
  `makeComponentInstanceUnique` now clones definitions that have nested children and face-less
  assemblies instead of refusing them. Cloned child placements compose the placement transform with
  their local transform so they stay at the same world position under the unique definition;
  nested child definitions remain shared with the original. A nested placement now clones into its
  parent's base frame and becomes the parent's structural base occurrence instead of being placed
  in world space. A top-level unique definition needs no explicit placement because its cloned base
  body sits in the shared mesh at the placed position; a face-less assembly selects its cloned child
  placements. Still one undo step and still refused during a component edit or for a base occurrence.
- **Tests (`tests/tools_test.cpp`).** New `nestedAssembliesCanBeMadeUnique` covers a top-level
  placement with a nested child base occurrence (including undo/redo), a nested non-base placement
  cloning in the parent frame, and a face-less assembly clone preserving its rendered triangle
  count and transform.
- **Real sample round-trip smoke check.** `projects/Pallet_250917.skp` and
  `projects/Perforated+Screen_251006.skp` were imported, exported to `.skp` and re-imported. Both
  kept identical face/vertex counts, component and nested placement counts, softened-edge counts,
  render triangle/line counts and valid meshes: Pallet 540 faces, 296 vertices, 2 components,
  1 nested base placement, 426 softened edges; Perforated Screen 4,532 faces, 4,716 vertices,
  651 components, 650 nested base placements, 2,574 softened edges. The probe lived under `build/`
  and is not committed.
- **Docs.** `PROJECT_GUIDE.md` §7.15, `USER_GUIDE.md` Make Unique paragraph, `ROADMAP.md` item 12
  and this status updated.

**Verified.** Debug build clean; `tools_test` passes; full
`ctest --output-on-failure` on `DISPLAY=:1` passes **12/12**; `git diff --check` clean. The earlier
session 368 work is committed as `bade794`.

## Session 368 — SketchUp scenes, texture average colour and softened-edge export

- **Scene cameras (`src/io/import_skp.cpp`, `tests/io_test.cpp`).** Every SketchUp page with a
  camera and the camera capture flag enabled becomes a Workbench scene. Eye/target map to target,
  distance, yaw and pitch; parallel scenes carry their visible height (inches to metres). SketchUp's
  up vector is ignored because Workbench is a fixed Z-up turntable, and straight-down views clamp to
  the camera's 89-degree pitch limit. New fixture test `sketchUpScenesAndTextureAverage` checks one
  perspective and one parallel scene plus their camera values.
- **Texture average colour (`src/io/import_skp.cpp`, vendored OpenSKP `model.hpp`/`model.cpp`).**
  OpenSKP now exposes the material texture's stored average colour; a textured face without a
  Workbench material uses that RGB as a flat fallback instead of the material tint. The same test
  builds a 1x1 texture material and checks the imported face colour.
- **Softened-edge export (`src/io/export_skp.cpp`, `tests/io_test.cpp`).** Workbench smoothed
  edges are predeclared as two-point polylines with soft+smooth flags before the faces are added,
  so the face builder reuses those edges and preserves per-edge smoothing (no Curve entity is written
  for a two-point polyline). New test `sketchUpExportKeepsSoftenedEdges` exports two adjacent faces
  with one smoothed shared edge, inspects the `.skp` for one soft+smooth edge, then reimports and
  checks `smoothEdgeCount() == 1` and mesh validation.
- **Compiler warning fix (`src/io/import_skp.cpp`).** Completed the `Importer` aggregate initializer
  for the added face-grain list.
- **Docs.** `PROJECT_GUIDE.md` §7.10, `USER_GUIDE.md` (SketchUp import/export limits) and this
  status updated.

**Verified.** Debug build clean; `io_test` passes with the two new tests; full
`ctest --output-on-failure` on `DISPLAY=:1` passes **12/12**; `git diff --check` clean. The earlier
session 367 work was committed as `ad8c2db`.

## Session 367 — SketchUp export/import for annotations, loose geometry and materials

- **Extra-data mapping (`src/io/export_skp.cpp`, `src/io/import_skp.cpp`).** Root loose edges are
  exported as SketchUp polylines, bounded guides as construction lines, points as construction
  points, dimensions as linear dimensions (anchors plus offset vector), and labels as leader or
  plain texts. On import those root entities are restored again instead of being dropped; an
  unbounded construction line and a dotted guide's dash styling have no Workbench counterpart and
  are documented gaps. The `Workbench` attribute dictionary carries face finishes, per-face grain
  overrides, and group/component grain through export and back on import; group attributes come
  from the instance attributes OpenSKP writes for groups. Face attributes are read per face while
  importing the mesh.
- **Loose-edge restore (`src/model/document.{h,cpp}`).** New `Document::addLooseSegments` appends
  loose segments without cutting, healing or merging existing faces, used when importing SketchUp
  loose edges into an already-built mesh.
- **Tests (`tests/io_test.cpp`).** New `sketchUpExtraDataRoundTrips` exports and re-imports a model
  with a finished/grain-overridden face, group and component grain, a guide, a dimension, a leader
  label, a plain label, a loose edge and a point, checking endpoints, offsets, leader state and
  mesh validation.
- **Soft/smooth edges (`src/io/import_skp.cpp`, `tests/io_test.cpp`).** Imported faces now mark
  every SketchUp soft or smooth edge between imported vertices as a Workbench softened edge, so
  curved parts stop drawing hard facet lines and shade smoothly. New fixture test
  `sketchUpImportKeepsSoftAndSmoothEdges` checks a soft quad gets four smooth edges while a hard
  quad gets none; the sample files import with 2,574 and 426 softened edges respectively.
- **Group hierarchy (`src/io/import_skp.cpp`, `tests/io_test.cpp`).** A single top-level SketchUp
  leaf group still imports as one Workbench group; a group with nested parts or a repeated group
  definition now imports through the component definition/placement path, preserving hierarchy
  and transforms instead of flattening. Nested groups inside components likewise become nested
  placements, and group instance grain attributes are read for those components. New fixture test
  `sketchUpGroupsKeepNesting` checks a nested group tree plus a separate leaf group. Sample files:
  Perforated Screen now imports as 651 component definitions / 650 nested placements (4,532 faces,
  valid), Pallet as 2 components / 1 nested placement (540 faces, valid).
- **Sample check.** `projects/Perforated+Screen_251006.skp` imports cleanly: 4,532 faces, 4,716
  vertices, valid mesh, bounds (-0.050, -0.500, 0.000) to (15.106, 0.000, 10.971).
  `projects/Pallet_250917.skp` imports with 540 faces and 426 softened edges; both files are
  tracked on `dev`.
- **Open dialog filter (`src/ui/MainWindow.cpp`, `src/ui/StartWindow.cpp`, `src/ui/SpanishText.cpp`).** The Open dialog now defaults to a combined `Workbench & SketchUp (*.wb *.skp)` filter so imported `.skp` models are visible without switching filters; the separate `.wb` and `.skp` filters remain available. Spanish translation added.
- **Docs.** `PROJECT_GUIDE.md` §7.10 updated for the mapping and remaining gaps.

**Verified.** Debug build clean; `io_test` passes with the new tests; full `ctest --output-on-failure` on `DISPLAY=:1` passes **12/12**; `git diff --check` clean. `projects/Pallet_250917.skp` also imports cleanly: 540 faces in one group, 296 vertices, valid mesh; both sample `.skp` models keep their soft/smooth edges (2,574 and 426 softened edges) and validate.

## Session 366 — SketchUp loops that revisit a vertex import as faces

- **Importer (`src/io/import_skp.{h,cpp}`).** New `wb::splitRevisitedLoop` decomposes a loop walk
  that revisits a vertex into simple cycles; a two-vertex out-and-back spur is dropped. When a
  hole-free face is refused by the kernel, the importer measures the cycles' area vectors in the
  loop's plane and adds the cycles wound with the dominant cycle, so a reversed near-zero-area fin
  from the tangle does not become a face. This came from
  `coedge_orientation_regression.skp`, which stores two coplanar faces sharing an edge as one
  loop; the kernel refused the whole loop and two faces were lost.
- **Tests (`tests/io_test.cpp`).** `revisitedLoopsSplitIntoSimpleCycles` checks the fixture's
  `A B C D E B C` walk (quad plus triangle), that a simple loop comes back unchanged, and that an
  out-and-back spur is dropped.
- **Docs.** `PROJECT_GUIDE.md` §7.10 records the split and the sweep result.

**Verified.** Debug build clean; full `ctest --output-on-failure` passes **12/12** on `DISPLAY=:1`;
local fixture sweep probe (not committed) imports all 131 OpenSKP fixtures, all validate, and every
expanded face count matches.

## Session 365 — pixel assertions for sketchy edges and sun shadows

- **Render smoke (`tests/render_smoke.cpp`).** New `maxEdgeDeviation` helper measures the
  perpendicular offset of the darkest ink from a projected straight edge. A close orthographic
  view of one face edge is rendered plain and sketchy: plain deviation is 1 px, sketchy 14 px,
  which fails if the kink is not applied. A ground plane and standing wall are rendered off and
  with sun shadows: the shadowed ground probe drops from luminance 200 to 116 while the lit probe
  stays 200, and turning the style off restores the exact plain frame.
- **Bug fix (`src/render/MeshRenderer.cpp`).** On the first frame with sun shadows on, the shadow
  FBO creation bound framebuffer 0 instead of restoring the caller's target; the rest of the frame
  then rendered offscreen into the default framebuffer. The caller's FBO and viewport are now
  saved before creating the shadow target and restored to that FBO.
- **Docs.** `PROJECT_GUIDE.md` §7.14 records the coverage.

**Verified.** Debug build clean; full `ctest --output-on-failure` passes **12/12** on `DISPLAY=:1`;
`git diff --check` clean.

## Session 364 — copy and array for edges, drawn lines and vertices

- **Model (`src/model/document.{h,cpp}`).** New `copySegments`, `arraySegments`,
  `copySegmentsRotated`, `arraySegmentsRotated`, `copyPoints`, `arrayPoints`: copied mesh
  edges/drawn lines are added to `looseEdges()` as loose segments, copied vertices as
  standalone `PointMarker`s, both selected and one undo step; linear and polar arrays repeat
  the first copy at the same spacing/step.
- **Tools (`src/tools/tools.{h,cpp}`).** `MoveTool::copying()` now accepts edge, vertex, point
  and drawn-line selections as well as faces and placements; Alt-copy converts them via the
  new model commands and arms the `*N` array. `RotateTool::copying()` accepts edges and drawn
  lines, with rotated copy and polar `*N` array. `SelectTool::prompt` offers `(Alt to copy)`
  for any selection Move can copy. Existing arrays preview ghosts come from `boundary_`,
  which already includes edges and drawn lines.
- **Tests (`tests/tools_test.cpp`).** New `copyingEdgesAndVerticesRepeatsThem` covers direct
  segment/point copy and arrays (linear and polar, undo), Move-tool Alt-copy of an edge then
  `*N`, Rotate-tool Alt-copy of a drawn line then polar `*N`, and box-selected face + border
  edges copied under Move and Rotate leaving no stray loose lines (edges on copied faces are
  skipped when building loose-line copies). The older
  `altCopiesWhileMoving` and `selectPromptNamesTheNextStep` assertions that edges
  could not be copied were updated for the new behaviour.
- **Docs.** `PROJECT_GUIDE.md` §7.12, `USER_GUIDE.md` copy/array section.

**Verified.** Debug build clean; full `ctest --output-on-failure` passes **12/12** on
`DISPLAY=:1`; `git diff --check` clean.

## Session 363 — Hidden placements and scene visibility

- **Model**: `Document::hideComponentInstances`, `unhideAll`, `setHiddenInstances`,
  `isInstanceHidden`, `hiddenComponentInstances`; hidden set stored as stable instance ids,
  undoable via `EditHidden` (one step), clears hidden placements from selection. `Scene` now
  captures `hiddenInstances` when added.
- **Render/pick**: `document_render.cpp` drops visits whose instance is hidden (covers nested
  trees); `tools.cpp` instance picking skips hidden placements.
- **UI**: viewport context menu **Hide** for placement selections and **Unhide All**; **View ->
  Unhide All** menu action; restoring a scene applies its hidden set and refreshes the model;
  Spanish entries added.
- **IO**: `.wb` format version **20** adds `scenehidden <instance line>` and `hidden <instance
  line>`; older versions load with nothing hidden; malformed/pre-20 hidden lines refused.
- **Tests**: `hidingPlacementsIsUndoableAndScenesCaptureIt` in `tools_test`; `scenesRoundTrip`
  and malformed cases extended in `io_test`; version assertions updated to 20.
- **Verified**: Debug build and 12/12 CTest passed; Release and ASan/UBSan run in this session
  before commit.

Living handoff file. **Update this at the end of every work session.**


## Session 362 — Make Unique for linked placements

**Asked.** Continue the open items from the candidate list (after session 361's display styles).

**What changed.**

- **Model (`src/model/document.{h,cpp}`).** New `Document::makeComponentInstanceUnique(instanceId)`:
  clones a simple (no nested children) definition's own faces at the placement's world transform
  into a new component definition named `<name> copy`, keeps colour/finish and transformed grain,
  removes the placement and selects the new faces, as one undo step. Refused during component
  edit, for base occurrences and for definitions with nested children.
- **UI (`src/render/Viewport.cpp`, `src/ui/SpanishText.cpp`).** Right-clicking a linked placement
  offers **Make Unique**; the action rebuilds the view and updates the overlay. Spanish entry added.
- **Tests (`tests/tools_test.cpp`).** New `makingAPlacementUniqueLeavesTheOriginalAlone`: checks
  the cloned face, new definition name, world placement, original placement count, undo and redo.
- **Docs.** `PROJECT_GUIDE.md` §7.15, `USER_GUIDE.md` placement paragraph.

**Verified.** Debug build clean and **12/12** CTest on `DISPLAY=:1`; Release and ASan/UBSan checks
run in the same commit command; `git diff --check` clean.

**Still open:** scene visibility (hide/unhide), the point 2 quality items (`.skp` 2-face edge case,
fixture-sweep probe, OpenSKP exporter audit, extra-data export mapping), the arrays edge/vertex
and non-gesture entry-point gaps, and a pixel-level render assertion for sketchy/sun styles.

## Session 361 — sketchy edges and sun/shadows display styles

**Asked.** Work through the candidate list (scene visibility, quality wins, copy editing through a
placement, styles / 3D text / follow-me / sun-shadows); after clarifying, point 4 was narrowed to
**Sketchy Edges** and **Sun and Shadows**. Point 2's sub-items were left unselected.

**What changed.**

- **Sketchy edges (`src/render/MeshRenderer.{h,cpp}`, `Viewport.h`).** `setSketchyEdges` splits
each drawn edge at a deterministic kinked midpoint in `setMesh` (offset scales with edge length,
capped in world units). Settings -> Sketchy Edges toggles it; persisted as
`display/sketchyEdges`.
- **Sun and shadows (`src/render/MeshRenderer.{h,cpp}`, `Viewport.h`).** A directional sun depth
map (2048² depth texture rendered from a fixed sun direction in reference-relative space) is
sampled in the solid fragment shader to darken shadowed faces. Toggled from Settings -> Sun and
Shadows; persisted as `display/sunShadows`; resources are deleted in `destroy`.
- **UI/tests/translations.** Settings actions plus Spanish entries; `ui_test` checks the two
actions toggle the viewport styles and back.
- **Docs.** `PROJECT_GUIDE.md` scope + §7.14; `ROADMAP.md` removes sun/shadows from the Not planned
list; `USER_GUIDE.md` display-style paragraph.

**Verified.** Debug, Release and ASan/UBSan (`ASAN_OPTIONS=detect_leaks=0`,
`UBSAN_OPTIONS=halt_on_error=1`) builds clean and pass **12/12** CTest each, including GL
and screenshot checks on `DISPLAY=:1`; `git diff --check` clean.

**Still open from this session's plan:** point 1 scene visibility, point 3 copy editing through a
placement (Make Unique), the array edge/vertex gap, and point 2's sub-items.

## Session 360 — Scenes: named camera views

**Asked.** Work on scenes (from the out-of-scope list, after arrays landed).

**What changed.**

- **Camera snapshot (`src/model/camera.{h,cpp}`).** New `CameraView` (target, distance, yaw,
  pitch, orthoHeight, orthographic) with `Camera::view()` and `Camera::setView()`. `setView`
  refuses non-finite values and clamps angle, distance and height into the existing turntable
  limits, leaving the camera untouched when refused.
- **Document scenes (`src/model/document.{h,cpp}`).** New `Scene` entries and
  `addScene`/`renameScene`/`removeScene`/`scene(id)`/`scenes()`. Adding, renaming and removing
  are one undo step each (`EditScenes` mask; scenes and the next id captured in `UndoEntry`).
  An empty name gets the next free `Scene N`, duplicates take the usual ` 2` suffix, and
  non-finite views are refused. `Document::clear()` clears scenes.
- **Format 19 (`src/io/document_io.cpp`).** Scenes are written as
  `scene <x> <y> <z> <distance> <yaw> <pitch> <orthoHeight> <ortho 0|1> <name>` after the
  instances. Files older than 19 load with no scenes; a scene line in an older file or a
  malformed scene line is refused.
- **Scenes card (`src/ui/ScenesPanel.{h,cpp}` + `MainWindow`).** New side card on the right
  rail and View -> Scenes: Add scene captures the current viewport camera, clicking a row
  restores the camera (and the perspective/parallel menu state), double-click renames and ×
  removes. The card joins the one-card-at-a-time side-panel set and the panel-key memory
  (slot 4). Spanish entries added for all new strings.
- **Tests.** `camera_test` (`testViewSnapshotRestoresTheCamera`), `tools_test`
  (`scenesAreSavedRenamedAndRemovedWithUndo`), `io_test` (`scenesRoundTrip`, plus the current
  format version checks updated to 19), `ui_test` (Scenes card/menu add and restore wiring).
- **Docs.** `PROJECT_GUIDE.md` scope, §7.11 and new §7.13; `USER_GUIDE.md` Scenes section.

**Verified.** Debug, Release and ASan/UBSan (`ASAN_OPTIONS=detect_leaks=0`,
`UBSAN_OPTIONS=halt_on_error=1`) builds clean and pass **12/12** CTest each, including GL and
screenshot checks on `DISPLAY=:1`; `git diff --check` clean.

**Scope note.** The first slice saves the camera only; visibility/hidden geometry, styles and
section planes in scenes remain out of scope.

## Session 359 — polar arrays and live *N preview

**Asked.** Continue roadmap-adjacent arrays work: polar/radial arrays and a live count preview.

**What changed.**

- **Model polar arrays (`src/model/document.{h,cpp}`).** New `copyFacesRotated`,
  `copyComponentInstancesRotated`, `arrayFacesRotated` and `arrayComponentInstancesRotated`.
  Rotated face copies keep colour/finish and rotate grain overrides; placement copies compose the
  rotation about the pivot/axis with the source transform, sharing definition/name/parent. Arrays
  repeat the first copy at multiples of the step in one `ScopedEdit` undo step; source plus copies
  become the selection.
- **Rotate tool copy and array (`src/tools/tools.{h,cpp}`).** `RotateTool` gained an Alt copy
  modifier (prompt says Rotate copy), arms the array gesture after a rotated copy, stores pivot,
  axis and step, and exposes `applyArray`, `previewArray` and `clearArrayPreview`. Its preview
  draws ghost outlines for the pending polar array. `MoveTool` gained matching
  `previewArray`/`clearArrayPreview` for linear ghosts.
- **Viewport/UI (`src/render/Viewport.cpp`, `src/ui/SpanishText.cpp`).** Alt is routed to Rotate
  on press/release/move; typing `*N` for Move or Rotate previews the array outlines live in
  `previewMeasurement`, and `submitMeasurement` applies the polar or linear array with the same
  2..1000 bound. Spanish entries added for the Rotate copy prompts and rotated array prompt.
- **Tests (`tests/tools_test.cpp`).** Extended `arraysRepeatFacesAndPlacements` with linear
  preview checks; new `rotatedArraysRepeatAroundPivot` covers direct rotated face arrays
  (colour/radius/undo/redo), rotated placement arrays (placement positions/names/undo/redo), and
  the Rotate-tool Alt-copy plus preview and `*N` array flow.
- **Docs.** `PROJECT_GUIDE.md` §7.12, `USER_GUIDE.md` copy/array section, this handoff.

**Verified.** Debug, Release and ASan/UBSan (`ASAN_OPTIONS=detect_leaks=0`) builds clean and
pass **12/12** CTest each, including GL and screenshot checks on `DISPLAY=:1`; no project-source
warnings; `git diff --check` clean.

## Session 358 — full project integrity pass

**Asked.** Verify the whole project is in good shape before further feature work, with nothing
waiting to bite later.

**What changed.**

- **Warning cleanup.** Renamed two shadowed locals in `tests/render_smoke.cpp` (`probes` and
  `query` to `boxProbes` and `jointQuery`), clearing the only warnings from project sources in a
  clean build. The remaining Release warning is inside vendored `stb_image.h` (OpenSKP third
  party, warnings marked SYSTEM/third-party).
- **Integrity verification.** Clean Debug rebuild, clean Release rebuild and full ASan/UBSan
  build all succeed. All **12/12** CTest checks pass in Debug, Release and, with leak detection
  off, under ASan/UBSan (including `render_smoke` and both screenshot checks on `DISPLAY=:1`).
  Confirmed `src/kernel`, `src/model`, `src/tools`, `src/infer` and `src/units` contain no Qt/GL
  includes; no TODO/FIXME markers remain in project sources or tests (only vendored
  miniz/OpenSKP/stb); `git diff --check` clean and no stray untracked project files.

**Verified.** Debug ctest 12/12, Release ctest 12/12, ASan/UBSan ctest 12/12. Reran
`render_smoke` after the warning rename. Project state is clean for continued feature work; the
only external caveats remain the deferred real-SketchUp smoke tests and Windows signing.

## Session 357 — Release/ASan verification and linear arrays

**Asked.** Verify the release-gate builds locally before starting arrays, then implement arrays.

**What changed.**

- **Release + sanitizers verified before the feature.** Release (`build-release`, tests enabled)
  built clean and passed **12/12** CTest including GL and screenshot checks on `DISPLAY=:1`. An
  ASan/UBSan Debug build (`build-asan`) passed `io_test`, `tools_test` and `fuzz_test`.
- **Model arrays (`src/model/document.{h,cpp}`).** New `arrayFaces(faces, delta, totalCount)` and
  `arrayComponentInstances(instanceIds, delta, totalCount)` repeat an already-placed first copy at
  2*delta .. (totalCount-1)*delta in one `ScopedEdit` undo step. Face copies keep independent
  topology, colour, finish and grain override; placement copies share the definition and keep
  parent/name. Sources plus new copies become the selection. Counts below 2 or in-place deltas are
  refused.
- **Move tool and VCB (`src/tools/tools.{h,cpp}`, `src/render/Viewport.cpp`,
  `src/ui/SpanishText.cpp`).** A completed Alt-drag copy arms the array gesture, keeps the copy
  delta, and shows an Array prompt. Typing `*N` in the measurements box calls
  `MoveTool::applyArray`, bounded to 2..1000 copies; any selection change, new gesture or tool
  reset clears the pending array. Spanish entries added for the prompt and error messages.
- **Tests (`tests/tools_test.cpp`).** New `arraysRepeatFacesAndPlacements` covers direct face arrays
  (count, selection, colour, one-step undo/redo, invalid inputs, mesh validation), placement arrays
  (count, even spacing, shared definition/name, undo/redo), and the Move-tool Alt-copy then
  `applyArray` flow (prompt, spacing, refusal outside bounds, two-step undo/redo).
- **Docs.** `PROJECT_GUIDE.md` scope table and new §7.12; `USER_GUIDE.md` copy/array instructions;
  this handoff.

**Verified.** Debug build clean and full `ctest --output-on-failure` passes **12/12**; Release
(`build-release`) rebuilds clean and passes **12/12** including GL/screenshots; ASan/UBSan
(`build-asan`) passes `io_test`, `tools_test` and `fuzz_test` with the new array test included;
`git diff --check` clean.

## Session 356 — fixture sweep revalidated against nested import; full local suite

**Asked.** Continue the remaining roadmap item 12 work that can be done without SketchUp on this
machine; item 10 (Windows signing) stays deferred; check whether the housekeeping checks can run
locally.

**What changed.**

- **OpenSKP fixture sweep re-run.** A local probe in `build/` (not committed) imported all 131
  fixtures from `build/openskp-src/packages/cpp/tests/fixtures` through `wb::loadSkpFile` and
  compared OpenSKP's flattened face count with the expanded rendered count (mesh face count plus
  every occurrence visited by `forEachRenderedComponentOccurrence`), validating each mesh.
  Result: **131 files, 130 exact matches, 0 load failures, 0 invalid meshes**; the only mismatch is
  the known 2-face skip in `coedge_orientation_regression.skp` (expected 127,444, mesh 58,787,
  expanded 127,442). `vff_doubling_chain.skp` remains excluded and refused by the face ceiling.
- **Review fixes (`src/model/document_render.cpp`, `src/io/import_skp.cpp`).**
  `appendTransformedTriangle` now reads the finish-point and finish-parameter source elements
  into locals before pushing, so it no longer passes a reference into the same vector being
  appended to (no reliance on reserve preventing reallocation). Nested SketchUp imports no longer
  fall back to the instance name for an unnamed child definition: the definition keeps its own
  name (or gets Workbench's default label) while the placement keeps the SketchUp instance name.
- **Docs.** `PROJECT_GUIDE.md` §7.10 validation paragraph now records the expanded-count method
  and the session-356 result; `ROADMAP.md` item 12 records the sweep result and keeps real
  SketchUp smoke tests as the remaining work.

**Verified.** Debug `cmake --build build -j 8` clean; full `ctest --output-on-failure` on this
machine passes **12/12**, including `render_smoke`, `screenshot_check` and `screenshot_check_2x`
(`DISPLAY=:1`, Liberation Sans installed; `xvfb-run` is not installed here but Xwayland is
available). `git diff --check` clean.

**Left for item 12.** Only real SketchUp smoke tests remain (import real `.skp` samples and open
`.skp` exports in SketchUp 2017–2026 on Linux/Windows); no SketchUp installation is available on
this machine, so that remains a manual/platform task. Item 10 stays deferred.

## Session 355 — nested component definitions and empty assemblies

**Asked.** Continue roadmap item 12: implement nested component definitions (the remaining flat
linked-placement limitation) and commit the work.

**What changed.**

- **Model (`src/model/document.h/.cpp`, `src/model/component_geometry.h/.cpp`).**
  `ComponentInstance` gained `parentId` (`-1` for top-level, otherwise the containing definition)
  and `baseOccurrence` (the single structural occurrence represented by a definition's base faces).
  New `addNestedComponentInstance` validates finite/singular transforms, direct self-nesting,
  cycles, duplicate base occurrences and identity-only base transforms; `createEmptyComponent` and
  `pruneEmptyComponents` keep face-less assembly definitions while nested children remain, drop
  orphaned placements recursively, and preserve undo/redo because whole components/instances are
  snapshotted. Base occurrences are rejected by move/transform/remove/explode/delete/copy/paste;
  nested copy/paste preserves `parentId`, recursive bounds/explode walk the full occurrence tree,
  and removing a parent drops its nested graph while keeping referenced child definitions.
  `forEachComponentOccurrence` and `forEachRenderedComponentOccurrence` provide cycle-guarded
  recursive walks for rendering, explosion, bounds, outlines and picking.
- **Rendering and tools (`src/model/document_render.cpp`, `src/tools/tools.cpp`,
  `src/render/Viewport.cpp`, `src/ui/CollectionsPanel.cpp`).** `renderDocument` draws every
  definition's own base faces once in the shared base mesh (id 0), expands each top-level
  placement's whole nested tree under the top-level placement id, and draws each definition's
  non-base nested children under their own ids while skipping structural base occurrences.
  Picking, box select, instance boundary/Scale outlines and eraser deletion use the recursive
  occurrence walk; `Viewport::selectInstances` and context-menu lookup ignore base occurrences.
  The Groups & Components panel hides structural base rows, keeps nested placement select/rename/
  explode/remove actions, and measures the recursive tree for linked-copy placement bounds so
  face-less assemblies copy clear of their children.
- **`.wb` format version 18 (`src/io/document_io.cpp`, `tests/io_test.cpp`).** Instance lines now
  write `instance <componentOrdinal> <parentOrdinal|-1> <base 0|1> <12 matrix values> [name...]`;
  face-less assembly definitions write `component - <name>`. v16/v17 files still load with the old
  top-level instance format. Loading creates face-bearing definitions before empty assemblies,
  links nested/top-level placements through the validating APIs, and refuses malformed base
  occurrences or unknown/cyclic ordinals without touching the open document.
- **SketchUp import/export (`src/io/import_skp.{h,cpp}`, `src/io/export_skp.cpp`).** The importer
  now preserves nested component definitions and placements instead of flattening them: groups
  still flatten into one face set, the first occurrence's own faces become a definition's baked
  base, the first nested occurrence becomes its identity base occurrence, later nested and
  top-level occurrences keep relative transforms and instance names, and face-less assemblies are
  created for definitions containing only children. The exporter emits definitions children-first,
  writes nested children inside parent definitions (structural base at identity), skips truly
  empty definitions, and emits root implicit base instances only when not already nested as a base
  occurrence, plus every top-level placement.
- **Tests.** `io_test` adds a v18 nested/empty-assembly round-trip, malformed-load refusal cases, a
  nested SketchUp fixture import preserving definitions/nesting/transforms/base geometry, and a
  nested SketchUp export round-trip. `tools_test` adds `nestedComponentTreeRendersAndPicks`,
  `nestedPlacementsCopyExplodeAndPrune` and `facelessAssemblyLifecycle` covering render ids and
  transforms, recursive bounds, picking/box select/outlines, base protection, nested move/erase/
  delete/copy/paste/clipboard/explode/undo, and assembly pruning. `ui_test` adds nested placement
  row/selection/remove/assembly-copy checks and viewport base-selection refusal checks.
- **Docs.** `PROJECT_GUIDE.md` scope, SketchUp I/O, `.wb` v18 and identity/grouping sections;
  `ROADMAP.md` item 12 marked nested definitions and assembly support landed; `USER_GUIDE.md`
  files/Import/Export/Groups & Components and limits sections; this handoff.

**Verified.** Debug `cmake --build build -j 8` clean; full `ctest --output-on-failure` passes
**12/12**; Release configure/build and full `ctest` in `/tmp/opencode/wb-release` pass **12/12**;
ASan/UBSan build of `fuzz_test`, `io_test` and `tools_test` passes; `git diff --check` clean.

**Left for item 12 / what is next.**

1. **Real SketchUp smoke tests** — open exports from SketchUp 2017–2026 and import real sample
   models on target platforms.
2. **Signing (roadmap item 10)** — deferred until there is a user base / Windows feedback.

## Session 354 — audit follow-up: build hygiene, render indexing, seeded fuzz

**Asked.** Work through the appropriate improvements from the external audit (stale docs, CMake
repeated compilation and Release test coverage, `renderDocument` scaling and normal guard, seeded
property tests, Camera layer inversion).

**What changed.**

- **Docs.** `PROJECT_GUIDE.md` §10 no longer says “(M3 state)” or that undo keeps whole-model
  snapshots; it describes the current `Mesh::Delta` + `EditMask` per-field undo. The code layout
  moves `Camera` to `model/` and lists `fuzz_test`. §11 notes the seeded randomized coverage.
  `AGENTS.md` now lists twelve checks including `fuzz_test`.
- **CMake (`CMakeLists.txt`).** The kernel and model are built once as `wb_kernel` and `wb_model`
  static libraries and linked into the app and every test, instead of each target compiling the
  same sources again. `wb_model` links `OpenSkp` privately; `io_test` links it directly because it
  includes the OpenSKP create headers. glm is attached publicly to `wb_kernel`.
- **Camera layer.** Moved `src/render/Camera.{h,cpp}` to `src/model/camera.{h,cpp}` and updated
  includes so `infer.h` and `tools` no longer depend on `render/`.
- **Release CI (`.github/workflows/ci.yml`).** New `linux-release` job builds and runs the whole
  suite with `-DCMAKE_BUILD_TYPE=Release` (the package jobs build Release but never test it).
- **`renderDocument` (`src/model/document_render.cpp`).** Pre-indexes each definition's triangles
  and deduplicated non-smooth drawn edges once per call, reserves output buffers from the expected
  copy count, and reads source triangles from the output buffer instead of copying the whole base
  `RenderMesh`. Normalization is guarded against zero-length cross products. `perf_test`'s 400-
  placement render measured ~5.2 ms (previously ~9 ms in this environment).
- **Seeded fuzz test (`tests/fuzz_test.cpp`, ctest `fuzz_test`).** Twelve deterministic seeds ×
  80 steps of draw (rectangle/triangle/solid), line split/heal, push/pull, erase face/edge and
  undo/redo, validating `Mesh::validate`, finite vertices/bounds, and `renderDocument` buffer
  consistency at every step; then undo and redo the whole history and compare topology entry by
  entry. The test immediately found a real rollback bug: `ScopedEdit`'s destructor only ended the
  delta journal (`cancelEdit`), so a mutator failing after partial mutation (e.g.
  `addFaceAndExtrude` adding the face and finding no shape centre) left unrecorded geometry and
  corrupt undo. `ScopedEdit` now aborts uncommitted edits through `abortEdit`, and `endMove`'s
  unchanged path uses `abortEdit`; `cancelEdit` is removed.
- **Tests (`tests/tools_test.cpp`).** Added `linkedPlacementsCopyAppearance` (colour, finish,
  finish sample points/params and rotated grain axis on a linked placement), plus checks that a
  zero-determinant placement transform is refused and a small valid scale renders finite normals.
- **Verification of the audit claims.** Item-12 scale/eraser/copy/rename/explode and the ASan/UBSan
  CI job were already present; audit notes about them were stale. Unused OpenSKP exporters were not
  removed in this session (vendored dependency check still to do if desired).

**Verified.** Debug `cmake --build build` clean; full `ctest --output-on-failure` passes **12/12**
(including new `fuzz_test`); Release configure/build and full `ctest` in a scratch build dir pass
**12/12**; ASan/UBSan build of `fuzz_test` passes; `git diff --check` clean.

## Session 353 — duplicate linked placements

**Asked.** Continue roadmap item 12: let linked placements be copied.

**What changed.**

- **Move-tool copy (`src/tools/tools.h/.cpp`).** `MoveTool::copying()` now allows a selection that
  holds linked placements as well as faces, and `MoveTool::commit` duplicating placements through
  `Document::copyComponentInstances` before selecting the copied faces/placements together. Alt on
  a selected placement leaves the source in place and places a new linked placement at the drag
  target, one undo step. The Select status line now offers `(Alt to copy)` for a placement selection
  as well as a face selection.
- **Document copy (`src/model/document.h/.cpp`).** New `Document::copyComponentInstances(ids,
  delta)` adds translated copies referencing the same definition and keeping the source placement
  name, skips duplicate/unknown ids, selects the new ids and commits one `EditComponents |
  EditSelection` step.
- **Clipboard (`src/model/document.h/.cpp`, `src/render/Viewport.cpp`, `src/ui/MainWindow.cpp`).**
  The internal clipboard now also holds linked placements (`ClipboardInstance{componentId,
  transform, name}`). `copySelectionToClipboard` takes selected faces and placements; `pasteClipboard`
  rebuilds both in one undo step under the cursor, selects all copies, and skips a placement whose
  definition was removed before the paste. `clipboardBounds` includes the transformed placement
  faces. The Copy action is enabled for a placement selection and the status strings now mention
  faces or placements (Spanish entries updated).
- **Tests (`tests/tools_test.cpp`).** New `placementsCanBeCopied` covers direct
  `copyComponentInstances` (rotation-preserving world translation, name/definition sharing, source
  untouched, duplicate-id guard, undo/redo), Alt-copy move on a placement with the copied selection,
  placement-only clipboard copy/bounds/paste/undo/redo, mixed face+placement clipboard paste in one
  undo step, and refusing to paste a placement whose definition was removed.
- **Docs.** `PROJECT_GUIDE.md` §10, `ROADMAP.md` item 12, `USER_GUIDE.md` copy/paste and Groups &
  Components sections, this handoff.

**Left for item 12 / what is next.**

1. **Nested SketchUp definitions** — only if users need them; current contract is flat linked
   copies and nested `.skp` definitions still flatten.
2. **Real SketchUp smoke tests** — open exports from SketchUp 2017–2026 and import real sample
   models on target platforms.
3. **Signing (roadmap item 10)** — deferred until there is a user base / Windows feedback.

**Verified.** `cmake --build build` clean; `./build/tools_test` and `./build/language_test` pass;
full `ctest --output-on-failure` passes **11/11**; `git diff --check` clean.

## Session 352 — placement rename and explode controls

**Asked.** Continue roadmap item 12: add the remaining optional placement panel controls
(rename/explode).

**What changed.**

- **Placement names (`src/model/document.h/.cpp`, `src/io/document_io.cpp`).**
  `ComponentInstance` gained an optional `name`, with `Document::renameComponentInstance` as one
  undo step (`EditComponents`); the component definition keeps its own name. `.wb` format moves to
  v17 and writes the optional name after the twelve transform values on `instance` lines; v16
  files without a name still load with the default panel label. SketchUp import keeps a repeated
  instance's name and `.skp` export writes named placements back as SketchUp instance names.
- **Explode (`src/model/document.h/.cpp`).** New `Document::explodeComponentInstance` materialises
  one placement's definition faces into the mesh as independent loose faces at the placement's
  world transform, then removes that placement in one edit/undo step. It preserves holes, face
  colour or finish, grain (rotated by the placement), softened edges and outward winding under
  mirroring; the shared definition and other copies stay. It selects the exploded faces and is
  refused while a component edit is open (new faces would otherwise join that component).
- **Panel (`src/ui/CollectionsPanel.cpp`, `src/ui/SpanishText.cpp`).** Placement rows now show a
  custom placement name when set, double-click opens `Rename Placement` (empty clears back to the
  default `Linked copy N`), and a ✦ `Explode placement` control explodes that copy and refreshes
  the list. Spanish entries added for the new strings.
- **Tests.** `tools_test` new `placementsCanBeRenamedAndExploded` covers rename undo/redo and
  clearing, explode position/selection/colour/grain/definition-untouched, mirrored winding, undo
  and redo, refusal during a component edit, and holed faces; `io_test` covers v17 named placement
  round-trip, legacy v16 placement loading, and SketchUp placement-name import/export; `ui_test`
  checks the panel displays a renamed placement and the explode control removes the row while
  leaving the definition and adding the loose face.
- **Docs.** `PROJECT_GUIDE.md` §7.11 and §10, `ROADMAP.md` item 12, `USER_GUIDE.md` panel and file
  format sections, this handoff.

**Left for item 12 / what is next.**

1. **Nested SketchUp definitions** — only if users need them; current contract is flat linked
   copies and nested `.skp` definitions still flatten.
2. **Real SketchUp smoke tests** — open exports from SketchUp 2017–2026 and import real sample
   models on target platforms.
3. **Signing (roadmap item 10)** — deferred until there is a user base / Windows feedback.

**Verified.** `cmake --build build` clean; full `ctest --output-on-failure` passes **11/11**;
`git diff --check` clean.

## Session 351 — perf coverage for many linked placements

**Asked.** Continue roadmap item 12: extend `perf_test` to many linked copies and bound edit, pick,
render and undo costs.

**What changed.**

- **`tests/perf_test.cpp`.** New block builds a 6-face box component, adds 400 linked placements in
  a 20×20 grid, and prints/guards (Debug ceilings, loose multiples of the measured figures): 400
  placements added (53 ms, ceiling 500), `renderDocument` expansion with 400 copies (9 ms, ceiling
  500, checks 12 × 401 triangles), 100 linked-placement picks with `pickLinkedInstanceAt` on a
  middle copy (413 ms, ceiling 2000), one face added beside the copies (0.3 ms, ceiling 100), one
  placement moved and undone (0.2 ms / 0.0 ms, ceiling 100 each), and one placement removed and
  undone (0.0 ms each, ceiling 100).
- **Docs.** `PROJECT_GUIDE.md` §10 and `ROADMAP.md` item 12 record the coverage; this handoff.

**Left for item 12 / what is next.**

1. **Nested SketchUp definitions** — only if users need them; current contract is flat linked
   copies and nested `.skp` definitions still flatten.
2. **Real SketchUp smoke tests** — open exports in SketchUp 2017–2026 and import real sample models
   on target platforms.
3. **Optional placement panel controls** — explode/rename placement controls if wanted.
4. **Signing (roadmap item 10)** — deferred until there is a user base / Windows feedback.

**Verified.** `cmake --build build` clean; `./build/perf_test` PASS with all new checks;
`ctest --output-on-failure` passes **11/11**; `git diff --check` clean.

## Session 350 — placement scale handles and eraser support

**Asked.** Continue roadmap item 12 with the next slice: scale handles and eraser support for
selected linked component placements.

**What changed.**

- **Scale handles (`src/tools/tools.h`, `src/render/Viewport.cpp`).** `ScaleTool` already
  transformed placement ids and built their outline, but the viewport computed its six axis
  handles only from moving mesh vertices and drawn lines, so a placement selection showed none.
  `ScaleTool::boundary()` now exposes the outline, and `Viewport::buildScaleHandles()` includes
  the transformed placement boundary in the selection box. Dragging a handle previews and commits
  a one-axis world-space scale of the placement about the opposite side of its box, one undo step,
  definition untouched.
- **Eraser (`src/tools/tools.h/.cpp`, `src/model/document.cpp`).** `EraserTool` now hovers a
  linked placement as one object (`hoveredInstance()`, `markedInstances()`) before mesh edges or
  faces, marks it during a stroke with its transformed outline as the crimson preview, and passes
  the marked placement ids into `Document::deleteEntities`, which removes those placements in the
  same edit/undo step as any other stroke marks and leaves the shared definition and other copies.
  Placements are not eraser targets while a component is open for editing.
- **Rendering (`src/render/MeshRenderer.*`, `src/render/Viewport.*`).** `setFaceMarks` gained an
  optional `dangerInstances` list (mark `3`, erase-marked crimson wins over hover/selection), and
  the viewport feeds it the eraser's marked placements and its hovered placement through the
  existing hover cue. `render_smoke` now renders an erase-marked linked placement and checks the
  copy is crimson while the base is not.
- **Tests (`tests/tools_test.cpp`).** New `linkedPlacementHandlesAndEraser` checks the placement
  outline box, a one-axis handle drag preview/commit/undo on a placement with the definition
  unchanged, eraser hover/begin-stroke mark/preview/no-early-delete/release/undo, the open
  component edit exclusion, and a drag across two adjacent placements removing both in one undo
  step with valid meshes.
- **Docs.** `PROJECT_GUIDE.md` §10, `ROADMAP.md` item 12, `USER_GUIDE.md` eraser and Groups &
  Components sections, this handoff.

**Left for item 12 / what is next.**

1. **Performance coverage with many placements** — extend `perf_test` to build a model with many
   linked copies and check edit/pick/render/undo costs stay bounded.
2. **Nested SketchUp definitions** — only if users need them; current contract is flat linked
   copies and nested `.skp` definitions still flatten.
3. **Real SketchUp smoke tests** — open exports from SketchUp 2017–2026 and import real sample
   models on target platforms.
4. **Signing (roadmap item 10)** — deferred until there is a user base / Windows feedback.
5. **Optional placement panel controls** — explode/rename placement controls if wanted.

**Verified.** `cmake --build build` clean; full `ctest --output-on-failure` passes **11/11**
(including `render_smoke` with the new erase-marked placement check and both screenshot checks);
`git diff --check` clean.

## Session 349 — local font check green; current item-12 state and next steps

**Asked.** Install Liberation Sans locally, document what is done, what is left and what is next,
and commit everything uncommitted.

**What changed.**

- Installed `ttf-liberation` on this Arch Linux machine (`fc-match 'Liberation Sans'` now resolves
  to `LiberationSans-Regular.ttf`). Full `ctest` now passes **11/11**, including both screenshot
  checks; the old local `joint-labels` drift was the missing font, not a source regression.
- Committed the untracked empty project `projects/Untitled.wb` left by manual testing.
- Added this handoff summary; no application source changed in this session.

**Done for component instancing (roadmap item 12).**

- Definitions and linked placements: `InstanceTransform`, `ComponentInstance`,
  `renderDocument`, `.wb` v16 round-trip, bounds over copies, edit-through definition updates.
- Viewport: picking/hovering a placement as one object, per-copy highlight, Move/Rotate/Scale
  transforms and Delete of a single placement as one undo step, placement context menu with Edit
  Component through a copy.
- Groups & Components panel: total placement count, indented `Linked copy N` rows, click to select
  a placement, ✕ to remove one placement, placement-row selection mirroring.
- SketchUp interoperability: `.skp` import with top-level linked definitions; `.skp` export writes
  definitions and placements.

**Left for item 12 / what is next.**

1. **Placement scale handles and eraser support** — selected linked placements currently scale via
   pivot/reference clicks and delete via Delete/context menu, but do not show bounding-box scale
   handles or erase from the Eraser tool.
2. **Performance coverage with many placements** — extend `perf_test` to build a model with many
   linked copies and check edit/pick/render/undo costs stay bounded.
3. **Nested SketchUp definitions** — only if users need them; current contract is flat linked copies
   and nested `.skp` definitions still flatten.
4. **Real SketchUp smoke tests** — open exports from SketchUp 2017–2026 and import real sample
   models on target platforms; `.skp` tests still rely on OpenSKP-written fixtures.
5. **Signing (roadmap item 10)** — deferred until there is a user base / Windows feedback.

**Verified.** `cmake --build build` clean; `ctest` 11/11 after installing `ttf-liberation`.
`git diff --check` clean.

## Session 348 — Groups & Components panel lists placements; edit through a copy

**Asked.** Continue roadmap item 12 with the next bounded slice.

**What changed.**

- **Panel (`src/ui/CollectionsPanel.*`).** Component rows now append the total placement count
  (`%n placement(s)`) when they have linked copies. Each linked placement is listed beneath its
  component as an indented `Linked copy N` row; clicking it emits `instancesSelected({id})`, its ✕
  removes only that placement and clears it from `Selection::instances`, and selection mirroring
  highlights the placement row when a single placement is selected. Placement rows do not rename
  on double-click (the definition row owns the name).
- **Shell/viewport (`src/ui/MainWindow.cpp`, `src/render/Viewport.*`).** Added
  `Viewport::selectInstances` and wired `CollectionsPanel::instancesSelected` to it, so panel rows
  select linked placements in the viewport. The context menu now treats a linked placement as a
  target: shows a placement-selection label, and offers Edit Component through the copy's shared
  definition via `componentHere`.
- **Translations (`src/ui/SpanishText.cpp`).** Spanish entries for placement counts, linked-copy
  rows, placement tooltips, selection labels and Remove %1.
- **Tests (`tests/ui_test.cpp`).** New panel block checks component placement count, indented
  rows, row click emitting the placement id, selection mirroring to the placement row, and removing
  one placement leaves the other copy and definition intact.
- **Docs.** `PROJECT_GUIDE.md` §10, `ROADMAP.md` item 12 step 2, `USER_GUIDE.md` groups/components,
  this handoff.

**Verified.** Debug build succeeds with no new warnings; full `ctest` passes 9/11 (`ui_test` with
new placement-panel checks, `language_test`, `tools_test`, `io_test`, `kernel_test`,
`camera_test`, `render_smoke`, `units_test`, `perf_test`). The two screenshot checks fail only on
the pre-existing local `joint-labels` font-golden drift. `git diff --check` clean.

## Session 347 — pick and transform linked placements in the viewport

**Asked.** Make the linked placements added in session 345 first-class in the viewport: picking,
highlighting, Move/Rotate/Scale and delete on a copy without touching the definition.

**What changed.**

- **Selection model (`src/model/document.h/.cpp`).** `Selection` and `SelectionIds` gained
  `instances` (stable component-instance ids). `Document::deleteSelection` removes selected
  placements in one `EditComponents` step and leaves the definition and other copies alone;
  `reconcileEntities` filters stale placement ids after orphan cleanup. `InstanceTransform::compose`
  multiplies world transforms; `transformComponentInstances(ids, worldTransform)` applies one
  world-space affine to the named placements as one undo step; `beginMove` accepts placement ids
  and drags their transforms live inside the existing move transaction (`updateMove`/`endMove`/
  `cancelMove`).
- **Picking (`src/tools/tools.cpp`, `src/tools/tools.h`).** `pickComponentInstance` projects a
  placement's transformed definition faces, tests point-in-polygon, intersects the cursor ray
  with the hit face and only wins when the placement is nearer than the base face. Select hovers
  and clicks a placement as `SelectionKind::Instance` (box-select catches projected corners too);
  Move/Rotate/Scale hover and directly pick a placement like components, and act on the selected
  placements with `rotationAbout`/`scalingAbout` world transforms, previewing through the
  placement's transformed boundary. Inside a component edit placements are not pick targets, and
  clicking one from `selectTargetOutsideComponent` leaves the edit.
- **Rendering (`src/kernel/triangulate.h`, `src/model/document_render.cpp`,
  `src/render/MeshRenderer.*`, `src/render/Viewport.*`).** `RenderMesh::triangleInstances` tags
  each triangle with its placement id (0 = base); `MeshRenderer::setFaceMarks` accepts selected and
  hovered instance ids, and Viewport passes the current selection and active-tool hovered
  placement, so only that copy gets the cue.
- **Tests (`tests/tools_test.cpp`).** New `linkedPlacementsPickAndTransform` checks tagged render
  triangles, hover/click selecting only the placement id, Move commit and undo/redo, Rotate and
  Scale about a pivot changing only the transform with clean undo, and Delete removing only the
  placement then undoing.
- **Docs.** `PROJECT_GUIDE.md` §10, `ROADMAP.md` item 12, `USER_GUIDE.md` groups/components, this
  handoff.

**Verified.** Debug build succeeds with no new warnings; full `ctest` passes 9/11 (`tools_test`
with `linkedPlacementsPickAndTransform`, `io_test`, `language_test`, `kernel_test`, `camera_test`,
`render_smoke`, `units_test`, `perf_test`, `ui_test`). The two screenshot checks fail only on the
pre-existing local `joint-labels` font-golden drift. `git diff --check` clean.

## Session 346 — SketchUp `.skp` export and linked-definition import

**Asked.** Add `.skp` export with round-trip tests, after the instancing baseline made linked
definitions representable.

**What changed.**

- **Exporter (`src/io/export_skp.{h,cpp}`).** Uses OpenSKP's `SkpBuilder` to write a classic
  SketchUp v17 file. Faces (including holes), quantised flat face colours as SketchUp materials,
  groups, top-level component definitions and every linked placement are written in inches
  (metres × 1/0.0254), with the definition's own mesh faces as the base identity instance. Each
  placement's row-major 3x3 linear part and inch translation map directly to OpenSKP's
  `matrix3x3`/`translation`. Empty models and writer failures return a clear error. Loose edges,
  guides, labels, dimensions, grain and procedural finishes are not exported.
- **UI (`src/ui/MainWindow.cpp`, `src/ui/SpanishText.cpp`).** File > Export now accepts
  `SketchUp model (*.skp)` beside STL and OBJ; the suffix or selected filter chooses the writer.
  Spanish filter translation added.
- **Importer (`src/io/import_skp.{h,cpp}`).** Repeated top-level instances of the same non-group
  definition now become one Workbench component with linked placements instead of independent flat
  components. The first instance builds the definition's mesh geometry at its world transform;
  later instances store `inverse(first) * instance` as an `InstanceTransform` (with translation
  converted to metres). Added affine inverse helper and converted OpenSKP's row-major 3x3 + inch
  translation layout into `InstanceTransform`. Nested instances are still flattened; groups stay
  independent per placement.
- **Tests (`tests/io_test.cpp`).** `sketchUpImport` now places the same Post definition twice and
  verifies one component owns its face, one linked placement exists, and its relative offset is
  30 in = 0.762 m. New `sketchUpExportRoundTrips` builds a model with a hole, red/blue face
  colours, a group and a linked component placement, exports it, imports it back, and checks face
  count, names, hole, colours, linked placement count/offset and mesh validation; also checks an
  empty export is refused with a message.
- **Docs.** `PROJECT_GUIDE.md` scope/§7.10/§10, `USER_GUIDE.md` Files and export limits,
  `ROADMAP.md` item 12 and Not planned, this handoff.

**Verified.** Debug build succeeded (CMake reconfigured for the new source files); full `ctest`
passes 9/11 (`io_test`, `language_test`, `tools_test`, `kernel_test`, `camera_test`,
`render_smoke`, `units_test`, `perf_test`, `ui_test`). `screenshot_check` and
`screenshot_check_2x` fail only on the existing local `joint-labels` font-golden drift (no
Liberation Sans installed). `git diff --check` clean.

**Notes / next.** The import fixture sweep documented in session 344 compared raw mesh face
counts; with top-level linked definitions a repeated root instance now shares one mesh face set,
so that probe's criterion needs to compare expanded `renderDocument` face count. Real SketchUp
files still need a manual smoke test on the target platforms, especially v17 export opening in
SketchUp 2017–2026.

## Session 345 — first component-instancing slice: linked placements

**Asked.** Start component instancing as promised in roadmap item 12, committing after each item.
The first bounded slice is one definition with extra transformed placements, rendered everywhere and
round-tripped in `.wb`; picking a copy in the viewport is the next slice.

**What changed.**

- **Model (`src/model/document.h/.cpp`).** Added `InstanceTransform` (row-major 3x4 affine, `f64`,
  identity/translation/point+direction helpers, singular/non-finite rejected) and
  `ComponentInstance {id, componentId, transform}` stored in `Document::componentInstances_`.
  API: `addComponentInstance(componentId, transform|offset)`, `setComponentInstanceTransform`,
  `removeComponentInstance`, `componentInstanceCount` (base definition + extras). Every mutator is
  one undo step; `EditComponents` snapshots placements too; undo/redo swaps them; `clear()` resets
  them; removing/emptying/regrouping a component drops its placements. `Document::bounds` includes
  transformed copy corners so Zoom Extents and Properties size cover every placement.
- **Render/export (`src/model/document_render.{h,cpp}`).** New `wb::renderDocument(document)` calls
  `triangulate` then appends transformed copies of component triangles and non-softened edges for
  each placement, keeping the definition face index for highlighting, rotating grain axes and
  keeping the same finish sample space. Wired into Viewport rebuild, STL/OBJ export and project
  thumbnails. Editing the definition (including component edit mode, Move/Rotate/Scale of the
  definition) automatically updates every copy because placements store only the transform.
- **Persistence (`src/io/document_io.cpp`).** Format version 16 writes
  `instance <componentOrdinal> <12 matrix values>` after component lines; loading rebuilds them
  against the created component ids and rejects bad ordinals/matrices. Older files still load.
- **UI (`src/ui/CollectionsPanel.cpp`, `src/ui/SpanishText.cpp`).** Each component row has a
  linked-copy button that adds a placement offset one component width + 25% gap along X (undone as
  one step); Spanish entry added. Panel still lists definitions (not individual placements yet).
- **Tests.** `tools_test::componentInstancesShareTheDefinition` covers count, render copy count,
  offset, bounds, undo/redo, definition move updating all copies, rotation/translation transform,
  transform undo, placement removal/undo, regroup/removal cleanup and mesh validity.
  `io_test::componentInstancesRoundTrip` covers save/load of the component and exact transform;
  format-version assertion updated to 16.
- **Docs.** `PROJECT_GUIDE.md` §7.11 and §10, `USER_GUIDE.md` groups/components and Files,
  `ROADMAP.md` item 12 status, this handoff.

**Verified.** Debug build succeeded; full `ctest` passes 9/11 (`tools_test`, `io_test`,
`language_test`, `kernel_test`, `camera_test`, `render_smoke`, `units_test`, `perf_test`,
`ui_test`). `screenshot_check` and `screenshot_check_2x` fail only on the existing local
`joint-labels` font-golden drift (no Liberation Sans installed); no rendering look changed apart
from linked-placement expansion verified by `tools_test`. `git diff --check` clean.

**Remaining for item 12.** Pick/select a linked copy in the viewport; move/rotate/scale/explode a
placement through the existing tools; list/delete individual placements and show instance count in
Groups & Components; then keep SketchUp definitions/instances in the `.skp` importer and export.

## Session 344 — validate `.skp` import against OpenSKP's fixture corpus

**Asked.** Validate the new `.skp` importer against real fixtures and fix any geometry issues
found before committing the import baseline.

**What changed.**

- **Importer performance fix.** `src/io/import_skp.cpp` now builds its temporary document directly
  through `Mesh` (`mesh.addVertex`, `mesh.addFace`/`addFaceImpl`, `mesh.setFaceColor`) instead of
  `Document::addVertex` / `addFaceFromVertices` / `setFaceColors`. The document path does linear
  `faceIndexById` scans for every face and colour, so `gondola_v20.skp` (39,352 faces) took over
  20 seconds; direct mesh construction imports it in 0.4 s and the fixture sweep in 34 s. History
  is suspended for the temporary document as before.
- **Flattening ceiling.** Added `kMaxImportedFaces = 1,000,000` and a memoised pre-count of the
  expanded definition tree (`flattenedFaceCount`) before building. A valid file whose reused
  components flatten past the ceiling is refused with a clear error instead of hanging or
  exhausting memory (OpenSKP's `vff_doubling_chain.skp` would expand to 4,194,304 faces).
- **Validation sweep (local probe in `build/`, not committed).** All 131 `.skp` fixtures from
  OpenSKP 1.10.0 `packages/cpp/tests/fixtures` were imported and checked for load success,
  `Mesh::validate` and face-count agreement with OpenSKP's parsed model (excluding the doubling
  chain, which the ceiling refuses by design): 130/131 match exactly, 0 load failures, 0 invalid
  meshes. The one count difference is 2 skipped faces out of 127,444 in
  `coedge_orientation_regression.skp` (likely duplicate/degenerate faces the kernel rejects); note
  it as a known minor import loss for that edge-case fixture. Sweep covers classic v3–2020,
  modern VFF 2021+, nesting, materials, textures (ignored), and real sample models.
- **Docs.** `PROJECT_GUIDE.md` §7.10 records the validation method/results, performance rule and
  ceiling; `STATUS.md` records this session.

**Verified.** Debug build succeeded; full `ctest` passes 9/11 (`io_test` including `sketchUpImport`,
`render_smoke`, `camera_test`, `kernel_test`, `tools_test`, `language_test`, `units_test`,
`perf_test`, `ui_test`). `screenshot_check` and `screenshot_check_2x` fail only on the existing
local `joint-labels` font-golden drift (no Liberation Sans installed); no rendering code changed.
Git diff check clean.

## Session 343 — SketchUp `.skp` import via vendored OpenSKP; roadmap decisions recorded

**Asked.** Work on all pending roadmap points: defer Windows signing, decide component instancing,
close the completed SketchUp navigation item, and make `.skp` import real because many future
users may come from SketchUp. Keep the GitHub release as a fallback while this larger integration
is worked on, and document the decision, changes, what to do next and what to expect.

**Decisions recorded.**

- **#10 Windows signing — deferred.** There is no user base yet, and SmartScreen reputation only
  matters once downloads exist. Unsigned releases stay; revisit when downloads or Windows user
  feedback justify the certificate cost (Certum is the recorded next option).
- **#12 Component instancing — adopted, next milestone.** Workbench will support reusable
  components. First bounded step: linked copies of groups (one shared face set, multiple
  placements/transforms, edit-through updates all copies), followed by definition `.wb` support,
  UI, then preserving OpenSKP definitions in the `.skp` importer. Until then Workbench components
  and imported `.skp` components remain independent named face sets; roadmap §12 now carries the
  milestone plan and verification targets.
- **#18 navigation/annotation tools — completed and removed from the roadmap** (Dimensions,
  Position Camera, Look Around and Walk had already landed).
- **`.skp` import — adopted using vendored OpenSKP 1.10.0 (MIT C++17), no Trimble SDK.** It reads both
  classic MFC and modern VFF `.skp` containers and runs offline with no configure/build network
  fetch. The repository keeps the last GitHub release as the stable fallback: this work stays on
  `dev`, does not touch `main`, and should not be released until real SketchUp files have been
  smoke-tested.

**What changed.**

- **Vendored libraries.** `src/io/third_party/openskp/` carries OpenSKP 1.10.0's C++ headers,
  reader/writer sources (glTF and Fragments export parts omitted), `third_party/stb` headers and
  its MIT licence. `src/io/third_party/miniz/` carries the upstream pinned miniz commit
  `77d0dce8627735138c51770d1799a1ef48f2117d` sources, `miniz_export.h` and its MIT licence.
  `CMakeLists.txt` now enables C and CXX, builds a static `OpenSkp` target with
  `OPENSKP_ENABLE_GLTF=0`, `OPENSKP_ENABLE_FRAGMENTS=0` and `OPENSKP_STATIC_DEFINE`, generates its
  export header, and marks the vendored headers `SYSTEM` so third-party warnings do not leak
  into Workbench targets. `OpenSkp` is linked into the app and every model-bearing test target.
- **New importer.** `src/io/import_skp.{h,cpp}` exposes `wb::loadSkpFile(Document&, path, error)`.
  It parses with OpenSKP into a temporary `Document` and replaces the target only on success, so
  a malformed `.skp` leaves the open document untouched. It maps inches to metres, applies nested
  instance transforms (including scale folding), imports faces with holes, imports top-level
  groups/components (nested placements flattened into their top-level collection), and applies
  front/back material colours as flat Workbench face colours. Deliberately not imported yet:
  textures, tags/layers, scenes/styles, section planes, guides, texts, dimensions, loose edges
  that bound no face, hidden flags, and linked reusable component definitions.
- **UI wiring.** File → Open accepts `SketchUp models (*.skp)` alongside `.wb`; a `.skp` opens as an
  unsaved Workbench document (Save asks for a `.wb` path; the original `.skp` is never overwritten
  and it is not added to the `.wb` recent list). The start window's Open project dialog accepts
  `.skp` too through the same `MainWindow::openProject` path. Spanish strings for the new filter,
  dialog title and status tip were added.
- **Test.** `tests/io_test.cpp::sketchUpImport` writes a classic-v17 `.skp` with OpenSKP's writer:
  a 200 in square wall with a hole and red material, plus a placed `Post` component at 50 in. It
  checks two imported faces, one named component owning one face, metre conversion (50 in = 1.27 m),
  the material colour, the wall opening, and that a corrupt `.skp` is refused while leaving an
  existing document unchanged.
- **Docs.** `PROJECT_GUIDE.md` §7.10 replaced “No `.skp` support” with the vendored OpenSKP
  decision, supported/dropped policy, offline-build rules, rollout/fallback and next steps;
  data-model notes keep components flat until item 12. `ROADMAP.md` records the #10 deferral,
  #12 adoption and milestone plan, removes completed #18 and moves `.skp` from “Not planned” to the
  active interop path (`.skp` export remains not planned). `USER_GUIDE.md` documents File → Open
  for `.skp`, its limits and the save-as-`.wb` behaviour.

**Verified.** Debug build succeeds cleanly. `ctest` passes 9/11: `render_smoke`, `camera_test`,
`kernel_test`, `tools_test`, `io_test` (including `sketchUpImport`), `language_test`, `units_test`,
`perf_test`, `ui_test`. `screenshot_check` and `screenshot_check_2x` fail only on the pre-existing
`joint-labels` golden drift (`mean difference 1.98, 2.30%` and `1.96, 2.31%`) because this machine
has no Liberation Sans installed; no source affecting it was changed. `git diff --check` clean.

**What to do next / what to expect.**

1. Smoke-test real `.skp` exports from SketchUp 2021+ and classic 2017–2020 on Linux and Windows;
   the current automated fixture is only an OpenSKP-written classic file. Check holes, non-planar
   SketchUp quads, mirrored/negative-scale instances, nested groups and metre-scale dimensions.
2. Decide whether `.skp` export/write-back is wanted; OpenSKP's writer is already compiled and
   tested by the fixture, but no UI/export path is exposed yet.
3. When roadmap #12 lands, preserve OpenSKP definitions and placements instead of flattening them;
   until then imported components are independent Workbench collections and never linked.
4. Keep this work on `dev` while the last GitHub release stays the fallback; do not merge to
   `main` or release until the real-file check above. Update the vendored OpenSKP/miniz pins only
   as a reviewed change, keeping both licences and rerunning the full `ctest` suite.

**Where.** `CMakeLists.txt`, `src/io/import_skp.{h,cpp}`, `src/io/third_party/{openskp,miniz}/`,
`src/ui/{MainWindow.cpp,MainWindow.h,StartWindow.cpp,SpanishText.cpp}`, `tests/io_test.cpp`,
`docs/{PROJECT_GUIDE,ROADMAP,USER_GUIDE,STATUS}.md`.

## Session 342 — roadmap item 5 finished: shapes across seams and solid edges

**Asked.** Continue the work in progress on roadmap item 5 from Session 341: seam-crossed recess
mouths, the non-manifold edge contract, replacing the stale tests, and docs/cleanup.

**What changed.**

- **Seam-crossed shapes are one face.** `Document::addFaceInternal` finds the coplanar faces the
drawn polygon's interior spans and dissolves them into one region through a new
`Mesh::mergeCoplanarFaces(faces)` subset overload before splitting. A recess mouth drawn across a
wall seam is now one four-cornered face; the seam inside it is dissolved, the push into a recess
and the refill stay closed, valid, with no free half-edges. The existing groove-across-a-seam test
now ends with seven faces (box plus one groove face).
- **Non-manifold edges keep the solid closed.** Stitch insertion in `splitFaceByPolygon` now passes
`allowNonManifold` to `insertVertexOnEdge`, so the wall gets the existing vertex instead of a
duplicate one. The box edge under an overhang therefore reaches three faces with the wall/top
joined and the overhang's extra half-edge unpaired (`twin == -1`, as before). New
`Mesh::edgeFaceCount` / `isNonManifoldEdge` distinguish a three-face edge from an open border; a
1-face edge is a sheet border, a 2-face edge is ordinary, an overhang's border has 3 such edges and
1 extra unpaired half-edge on the join edge. Loading a version-15 file with a third face on an edge
falls back to `addFaceImpl(..., allowNonManifold=true)` so overhang models round-trip.
- **Tests replaced/added.** `kernel_test`: `testPolygonTouchingAnOpeningRimSucceeds` (area preserved,
one added face, free rim unchanged); `testShapeOverASolidEdgeKeepsTheOverhang` (8 faces, 24.5 m²,
solid part free of unpaired edges, 3 border edges, 1 extra join half-edge). `tools_test`:
`shapeOverASolidEdgeKeepsTheOverhang` covers drawing across the edge, probing the join edge,
overhang picking, undo/redo, clean refusal of pushing the patch or open overhang, and erasing the
overhang border edge back to a closed 7-face box; `rectangleBesideARecessMouthAddsAFace` replaces
the old refusal test; `adjacentRectanglesOnAWallEachAddOneFace` and
`recessMouthAcrossASeamAddsOneFace` cover the roadmap cases. `io_test::overhangRoundTrips` checks a
saved and reloaded overhang keeps its faces, non-manifold join and free solid closure.
- **Docs.** User guide describes seam absorption, overhang sheets and the clean push refusal
beside a non-manifold edge; project guide notes the subset merge and non-manifold representation;
roadmap item 5 removed.

**Verified.** Debug build clean; `ctest` passes 9/11 (`render_smoke`, `camera_test`, `kernel_test`,
`tools_test`, `io_test`, `language_test`, `units_test`, `perf_test`, `ui_test`). `screenshot_check`
and `screenshot_check_2x` still fail only on the known `joint-labels` golden drift (`mean
difference 1.98, 2.30%` and `1.96, 2.31%`) because this machine has no Liberation Sans installed;
no application source changed for it. `git diff --check` clean.

**Where.** `src/kernel/mesh.{h,cpp}`, `src/model/document.cpp`, `tests/kernel_test.cpp`,
`tests/tools_test.cpp`, `tests/io_test.cpp`, `docs/{USER_GUIDE,PROJECT_GUIDE,ROADMAP,STATUS}.md`.

## Session 341 — roadmap item 5 in progress: non-manifold edges and opening unions

**Asked.** Implement the full roadmap item 5 (shapes crossing or touching a face/opening rim)
instead of leaving the refusal in place. Then document what is done and what remains.

**State.** Work in progress, not ready to commit; kernel/tools compile but existing tests that
encode the old cut-at-edge and refuse-beside-opening contracts now fail and have not yet been
updated or replaced with the item 5 assertions. No final full-suite verification yet.

**What is implemented so far.**

- **Third face on an edge (non-manifold edge support, first pass).** `Mesh::addFace` remains
  strict for public calls (the existing refused-third-face test still passes), while an internal
  `addFaceImpl`/`rebuildFromLoops(..., allowNonManifold)` path lets `splitFaceByPolygon` rebuild
  cells that put a third face on an edge. Extra half-edges keep their own loops and have no twin;
  `edgeSlots_` keeps a twinned representative when rebuilding derived indices.
- **No more clipping an overhang off a solid.** `splitFaceByPolygon` now keeps cells that lie
  inside the drawn polygon outside the original face even when the crossed edge already carries
  two faces. Crossing a box top now creates 8 faces and a surface area of 24.5 m² (the 24 m² box
  plus the 0.5 m² overhang) with `validate` clean; crossing a wall likewise creates the overhang.
  The extra open-boundary half-edges are currently reported as unpaired twins, so old watertight
  assertions need to be rewritten to distinguish the closed solid part from the new open sheet.
- **Shape beside an opening (single holed face).** New `Mesh::splitFaceBesideOpening`, called from
  `splitFaceByPolygon` for holed faces, merges the touched opening and the drawn shape into one
  union outline (directed-boundary cancellation after splitting collinear overlaps), replaces the
  old hole with that outline, and adds the shape as its own face. Probe checks pass for two
  adjacent rectangles on one wall (7 -> 8 faces, one added face, `validate` clean, no free edges)
  and for a rectangle beside a recess mouth (the Session 339 refusal test now reaches the success
  path instead of refusing).

**Known current test state.** `kernel_test` and `tools_test` build but fail only on stale
assertions: `testPolygonTouchingAnOpeningRimIsRefused` (the split now succeeds, area preserved at
12 m², 2 faces), `testShapeOverASolidEdgeIsCutAtTheEdge` / `shapeOverASolidEdgeKeepsTheSolidClosed`
(now 8 faces with an overhang and free half-edges), and
`rectangleBesideARecessMouthIsRefusedCleanly` (the rectangle now succeeds). The other failing
message in the top crossing test is the old box-only surface/volume expectation.

**Still to do for item 5.**

1. **Recess mouth split across a seam / multiple coplanar faces.** A probe splitting the front wall
   with a vertical seam, drawing the recess mouth across it, pushing the recess and filling it still
   gives stacked/non-manifold faces and free half-edges (14 faces, 6 free, `validate` clean but the
   geometry is wrong). The coplanar wall pieces around the split opening need to be dissolved or
   treated as one region so a shape covering/meeting the mouth across the seam adds exactly one
   face and keeps the opening rim coherent.
2. **Finish the non-manifold edge contract.** Decide and test how extra incident half-edges are
   represented/reported (currently `twin == -1`), and check undo/redo, save/load, erase, push/pull
   and picking on a model with an overhang. The split path already uses full undo fallback through
   `rebuildFromLoops`.
3. **Replace the stale tests with item 5 tests.** Update/add `tools_test` and `kernel_test` cases
   from the roadmap: crossing shape succeeds and coplanar face areas add up; two adjacent
   rectangles on one wall; rectangle beside a recess mouth; recess mouth on a seam — each asserts
   success, one added face and clean `validate`; keep the existing strict `addFace` third-face
   refusal test. Update `shapeOverASolidEdge...` watertight checks to mean the closed part stays
   closed plus the expected open overhang sheet.
4. **Docs and cleanup.** Update user/project guide wording for overhangs and edge behavior, remove
   roadmap item 5 when verified, run full `ctest --output-on-failure` with `DISPLAY=:1`, and commit
   everything together when done (user asked to commit at the end of all current work).

**Where (uncommitted so far).** `src/kernel/mesh.h`, `src/kernel/mesh.cpp`, `docs/STATUS.md`.

## Session 340 — per-face grain direction override (roadmap item 20)

**Asked.** Continue with the best contained next task after Session 339, and clarify how far item 5
(the rectangle/overhang kernel work) actually went.

**What changed.**

- **Document model.** `Document` stores optional grain axes by stable face id
  (`faceGrains_`). `setFaceGrain` / `setFaceGrains` normalise and store them, clear one with a zero
  vector, and do nothing when unchanged; `faceGrainOverride` reads a face's own axis while
  `grainForFace` remains the object's direction for readback. `faceGrainAxes` applies overrides last
  so they win over group and component axes. The override is part of undo/redo (new
  `EditFaceGrain` mask bit and map snapshot in `UndoEntry`), cleared with the document, and copied by
  `copyFaces` and clipboard paste.
- **Save format version 15.** `facegrain <face-ordinal> <x> <y> <z>` is written beside the face
  finishes and parsed/validated on load only for version 15 or newer.
- **Materials card.** The Grain row now has a scope combo (`Object` / `This face`) and reports a
  separate `faceGrainRequested` signal. MainWindow applies that to the selected faces in one undo
  step. Refresh keeps the chosen scope while the selection is unchanged and reads the face override
  back; a changed selection with an override opens on `This face`. Spanish strings added for the
  new choices and tooltips.
- **Docs.** User guide grain section and project guide format section updated; roadmap item 20
  removed.

**New tests.** `faceGrainRoundTrips` in `tests/io_test.cpp` (save/reload one overridden face beside
its un-overridden neighbour, and undo/redo); `testPerFaceGrainOverride` in `tests/kernel_test.cpp`
(render table axis on the overridden face vs its neighbour);
`faceGrainOverrideWinsOverCollectionGrain` in `tests/tools_test.cpp` (group fallback, batch override,
clear, undo, copyFaces); and the scope/readback path in `tests/ui_test.cpp`.

**Verified.** `kernel_test`, `io_test`, `tools_test`, `language_test` and `ui_test` pass; full
`ctest --output-on-failure` passes 11/11; `git diff --check` clean.

**Clarification for item 5.** Session 339 only made a torn recess-mouth split refuse cleanly and
removed stale refusal text; the full overhang / multi-face-edge creation item remains open in the
kernel.

**Where.** `src/model/document.{h,cpp}`, `src/io/document_io.cpp`, `src/ui/FinishPanel.{h,cpp}`,
`src/ui/MainWindow.cpp`, `src/ui/SpanishText.cpp`, tests, docs (`USER_GUIDE`, `PROJECT_GUIDE`,
`ROADMAP`, `STATUS`).

## Session 339 — rectangle edge cases: clean refusals and a torn wall fixed

**Asked.** Work on improving the program, starting with tools edge-case tests around rectangle/face
boundaries and fixing what they expose.

**Found and fixed.**

- **A rectangle beside a recess mouth tore the box open.** The wall is a ring face; drawing a
  rectangle that touched the opening's rim reached `splitFaceByPolygon`, which rebuilt the wall
  from its outer boundary alone, dropping the opening and stacking the new face over the wall.
  The box returned with four unpaired half-edges and 0.6 m² of double-counted wall. The polygon
  split now snapshots the mesh and rolls back when validation fails, when an existing face gains an
  unpaired edge, or when the kept cells overlap each other. `Document::addFace` also refuses a
  fallback welded face that shares interior area with a coplanar face. The rectangle is now refused
  with its corner kept, nothing changes, and a clear rectangle on the kept corner still works.
- **Stale refusal status in `RectangleTool`.** Moving after a refused click now clears the refusal
  sentence until the next click, and a flat typed rectangle placed on a corner kept after a refused
  typed box clears the old Push/Pull refusal. `resizeLast` clears it too, and `Document::abortEdit`
  restores the mesh without bumping the revision, so a refused typed box records nothing.

**New tests.** `rectangleRecoversFromARefusedClick`,
`typedBoxRefusalClearsWhenAFlatRectangleReplacesIt` and
`rectangleBesideARecessMouthIsRefusedCleanly` in `tests/tools_test.cpp`;
`testPolygonTouchingAnOpeningRimIsRefused` in `tests/kernel_test.cpp`.

**Verified.** `tools_test` and `kernel_test` pass; full `ctest --output-on-failure` passes 11/11;
`git diff --check` clean.

**Where.** `src/kernel/mesh.cpp`, `src/model/document.cpp`, `src/model/document.h`,
`src/tools/tools.cpp`, `tests/tools_test.cpp`, `tests/kernel_test.cpp`, `docs/STATUS.md`.

## Session 338 — joint-labels golden drift fixed

**Asked.** Start with the suggested fix for the pre-existing `joint-labels` screenshot
drift.

**Cause.** The golden was rendered with DejaVu Sans, which this machine does not have;
Qt fell back to Liberation Sans, whose 12 px metrics are narrower, so the four label
boxes differed even though the layout was unchanged (`mean difference 1.98, 2.30%`).

**What changed.** `tests/screenshot_check.cpp` now pins Liberation Sans first (then
DejaVu Sans, Arial, Segoe UI), and both Linux CI jobs install `fonts-liberation` so every
Linux run uses the same font metrics as the golden. `tests/screenshots/joint-labels-linux.png`
was regenerated with that font. No application source changed.

**Verified.** Full `ctest` passes 11/11, including `screenshot_check` and
`screenshot_check_2x`; `git diff --check` clean.

**Where.** `.github/workflows/ci.yml`, `tests/screenshot_check.cpp`,
`tests/screenshots/joint-labels-linux.png`, `docs/STATUS.md`.

## Session 337 — detailed Miku and Bocchi together on a shared stage

**Asked.** Re-draw Miku with far more detail and add Bocchi (Hitori Gotoh) from *Bocchi the
Rock!* in the same project, both together.

**What was made.** Saved `projects/hatsune_miku_bocchi.wb` (14,048 faces, 13,096 vertices, 16
groups): two stylised figures side by side on a shared layered rounded stage with two round
individually coloured plinths and front labels (`HATSUNE MIKU`, `HITORI GOTOH`).

- **Miku** was rebuilt with denser tessellation and extra detail: 40-side double-hem pleated skirt
  with waistband and teal buckle, 14-point twin tails with lighter highlight strands, eight
  layered bangs plus hair clips, longer side locks, eyelash lines and dual eye highlights, boot
  seams/ankle straps/teal soles, sleeve bands, extended hands with thumbs, teal collar edge, tie
  crease and red `01` arm marks. Groups are prefixed `Miku / ` (Base, Body, Outfit, Boots, Head
  and face, Hair, Twin tails, Headset).
- **Bocchi** stands to the right in her pink tracksuit: loose pink track pants with white outer
  stripes and white/grey/pink sneakers, pink track jacket with white zip, waistband, collar and
  cuffs, shoulder stripes and chest pocket, long pink back hair with pointed tips, layered pink
  bangs, side locks, blue eyes with highlights, pink brows and blush, blue and yellow cube hair
  clips, and a black Les Paul-style guitar across her front with white binding, wood neck,
  fretboard/frets, headstock with gold tuning pegs, pickups, bridge, four strings, strap and a
  cable to the stage. Groups are prefixed `Bocchi / ` (Base, Body, Outfit, Hair, Face, Guitar,
  Accessories).

**Visible stages.** Four stage files and matching renders are under `build/miku_stages/`:
`duo_stage1_blockout`, `duo_stage2_outfit_guitar`, `duo_stage3_hair` and
`hatsune_miku_bocchi` (`.wb` and `.png`). The generator is `build/make_duo.cpp` under the ignored
`build/` tree and was not added to the repository.

**Verified.** Every stage reloads through `loadDocumentFile` and passes `Mesh::validate` with
matching face/vertex/group counts; the final model was captured in the Workbench window through
`build/capture_furniture`. No application source changed.

**Where.** `projects/hatsune_miku_bocchi.wb`, `docs/STATUS.md`; stage models and previews under
ignored `build/miku_stages/`.

## Session 336 — a Hatsune Miku figure model, built in stages

**Asked.** Model a Hatsune Miku and make the process visible.

**What was made.** Saved `projects/hatsune_miku.wb` (5,323 faces, 4,916 vertices, 8 groups): a
stylised figure on a circular display base, with skin-tone mannequin geometry, a silver sleeveless
top with teal tie and trim, a black pleated skirt with teal hem, detached black sleeves with teal
cuffs, thigh-high black boots with teal bands, teal eyes/face details, teal hair cap with layered
bangs and side locks, long curved twin tails with black/teal hair ties, and a black headset with
teal ear accents and a microphone boom. A `Hatsune Miku` text label sits in front of the base.
Groups: Display base, Body, Outfit, Boots, Head and face, Hair, Twin tails, Headset. Built with a
throwaway C++ generator under `build/make_miku.cpp` linked against the kernel, document and I/O
sources; the generator was left under the ignored `build/` tree.

**Visible stages.** Rebuilt and saved four stages under `build/miku_stages/`, each captured with
`build/capture_furniture` to a matching PNG: `stage1_blockout.wb/png` (base, limbs, torso, head),
`stage2_outfit_face.wb/png` (outfit, skirt, boots trim, face), `stage3_hair.wb/png` (hair, twin
tails, headset), and `hatsune_miku.wb/png` (final with label). Organic forms were softened with
edge smoothing so their triangle tessellation does not read as wireframe.

**Verified.** Every generated stage reloads through `loadDocumentFile` and passes
`Mesh::validate` with matching face/vertex/group counts; the final model was also captured in the
Release `workbench` through the existing offscreen capture tool. No application source changed.

**Where.** `projects/hatsune_miku.wb`, `docs/STATUS.md`; stage files and previews under the
ignored `build/miku_stages/`.

## Session 335 — undo deltas and picking acceleration (roadmap item 13)

**Asked.** Finish roadmap item 13: per-command undo deltas and a picking acceleration
structure.

**What changed.**

- **Picking.** `Mesh` now keeps a lazy face BVH, invalidated whenever geometry changes and
  deliberately left empty/dirty on copies so snapshots never pay to copy or build it.
  `Mesh::raycastFaces` walks it, and `infer.cpp`'s `pickFace` and `hiddenBehindFaces` use it
  instead of scanning every face.
- **Undo.** `Mesh::Delta` records the mesh changes an edit actually makes (modified vertices,
  half-edges, faces, colours, finishes, smooth edges and tail additions, with a promoted
  full-array fallback for operations that rebuild or replace the mesh). `Document::UndoEntry`
  stores a mesh delta plus copies of only the document fields the edit touches, selected by an
  `EditMask`; `ScopedEdit` replaces the old whole-model snapshots at every mutator and
  `applyUndoEntry` toggles the delta in place on undo/redo. `cutJoint` now rolls back with
  `ScopedEdit::abort()`; newly captured component faces use the edit's first new face id
  instead of looking up every id in a snapshot.
- **Ceilings.** `perf_test` ceilings tightened to several times the measured Debug figures on
  the current tests, and stale comments about whole-model snapshots and full-face picking
  updated. Roadmap item 13 removed.

**Verified.** Full Debug build clean. `ctest` passes 9/11: `render_smoke`, `camera_test`,
`kernel_test`, `tools_test`, `io_test`, `language_test`, `units_test`, `perf_test` and
`ui_test` all pass. `screenshot_check` and `screenshot_check_2x` fail only on the pre-existing
`joint-labels` golden drift (`mean difference 1.98, 2.30%` and `1.95, 2.31%`). Current
`perf_test` measurements: 600 faces added 2,951 ms; 600 quads welded 26 ms; 200 picks over
4,000 faces 22 ms; 1,020 faces built 8,075 ms; one face added to 1,020 faces 12.7 ms; one
pick over 1,020 faces 0.2 ms; one push/pull 31.7 ms; one undo step 13.6 ms. A live window was
not exercised; changes are not committed.

**Where.** `src/kernel/mesh.{h,cpp}`, `src/model/document.{h,cpp}`, `src/infer/infer.cpp`,
`tests/perf_test.cpp`, `docs/{ROADMAP,STATUS}.md`.

## Session 334 — three new houses with front yards

**Asked.** Model more complex things to test the app further: three houses with their respective
front yards, now that the renderer runs smoothly.

**What was made.** Three new `.wb` projects under `projects/`, each a complete lot from street and
sidewalk through a detailed front yard to a house, built with a throwaway Python generator that
wrote the format-14 text directly; the generator and a temporary C++ validator were removed
afterwards. Every solid is convex, faces are outward-wound, and each solid has its own vertices so
touching parts do not weld.

- `projects/house_modern.wb` — 2,090 faces, 2,334 vertices, 20 groups, 1 component. A two-storey
  white block with a timber-slat screen, strip windows and a rooftop railing, next to a
  single-storey brick wing and concrete carport; front yard has floating concrete path slabs,
  concrete planters with shrubs, a rectangular pool, horizontal slat fences, three trees, a
  mailbox, a jointed driveway, and a blue car as a `Car` component.
- `projects/house_craftsman.wb` — 3,001 faces, 3,090 vertices, 18 groups, 1 component. Cream
  single-storey house with two-slope gable roofs (main, attached garage and gabled porch),
  shuttered windows, an attic window, panelled front door, brick chimney and wood garage door;
  yard has a white picket fence with gate posts, brick walkway, flower beds with dozens of
  blooms, a big shade tree, a second smaller tree, shrubs, lamp post, mailbox, concrete driveway
  and a red `Car` component.
- `projects/house_mediterranean.wb` — 2,750 faces, 2,973 vertices, 21 groups. Cream stucco villa
  with a terracotta hip roof and ridge tiles, a taller front corner tower with pyramid roof,
  balcony and iron rail, shuttered windows, an arched fanlight and stone arch ring over a
  panelled double door, stucco chimney; courtyard has a checker-tile walkway, an octagonal
  fountain with pedestal and bowl, a stucco boundary wall with pillars, iron gate leaves and
  lanterns, four cypresses, two olive trees, terracotta pots, lavender rows, and a timber pergola
  over a concrete patio with table and two chairs.

Each file also carries three dimensions (lot frontage, house width, house height), two text
labels (house name and `Front Yard`), street/sidewalk, and at least one extra annotation
(`house_modern` has a point marker, `house_craftsman` a dotted gate guide).

**Verified.** All three load through `loadDocumentFile` and pass `Mesh::validate` (checked with
a throwaway validator linked against the release objects: 20/18/21 groups, 1/1/0 components,
2 texts, 3 dimensions). Opened each in the Release `workbench` on the live X display and inspected
screenshots; renderer showed roofs, finishes, windows, yards and labels as intended. The first
Craftsman pass showed the gable roof's closed end cap hiding the cream gable wall and attic
window, so the roof was rebuilt as two slope slabs and re-verified. No application source changed;
working tree has the three new project files and this entry only.

**Neighborhood (after the commit).** Merged the three projects into `projects/neighborhood.wb` with
the lots abutting along one street: modern lot `x 0..19`, craftsman `19..36`, Mediterranean
`36..54.5`; their three street and sidewalk slabs were replaced by one continuous `Street` and
`Sidewalk`. All group and component names are prefixed with the lot name (`Modern House walls`,
`Craftsman Fence`, `Mediterranean Fountain`, `Modern Car` and `Craftsman Car` components), and
the three `Front Yard` labels are prefixed accordingly while house labels keep their names.
Result: 7,817 faces, 8,365 vertices, 55 groups, 2 components, 6 labels, 9 dimensions, 1 guide,
1 point. Validated through `loadDocumentFile`/`Mesh::validate` and opened in Release `workbench`.

**Where.** `projects/house_modern.wb`, `projects/house_craftsman.wb`,
`projects/house_mediterranean.wb`, `projects/neighborhood.wb`, `docs/STATUS.md`.

## Session 333 — early depth rejection restored for finished faces

**Asked.** Deep-check whether the app's rendering performance can realistically be improved
further, without changing how it looks.

**Found by profiling an offscreen 1920×1080 harness of the house (`build/bench_frame`).**
Frame cost was dominated by the procedural finish shader (wood alone ~11 ms of a 19.5 ms inside
frame; all finishes ~7.5 ms of a 10.4 ms frame from above). It was running on every *covered*
fragment, not just visible ones: the depth prepass was filling the depth buffer, but the solid
fragment shader's section-plane `discard` disabled early-Z on Mesa, so hidden fragments behind
nearer faces still paid the full material cost (several times over inside the house).

**Fix.** Section clipping moved from a per-fragment `discard` into hardware clip distance
(`gl_ClipDistance[0]` in the solid and depth vertex shaders, `glEnable(GL_CLIP_DISTANCE0)` while
the section is on); the solid and depth fragment shaders no longer contain any `discard`. The
depth prepass then rejects hidden fragments before the material shader runs. `GL_CLIP_DISTANCE0`
and `gl_ClipDistance` are core GL 3.3 / GLSL 330, so this does not rely on
`early_fragment_tests` (GLSL 4.20, absent on macOS). `render_smoke`'s section checks pass and
rendered frames are pixel-identical to the old discard path.

**Measured (offscreen, same shaders as the app, AMD Radeon Vega):**

| view | before | after |
|---|---|---|
| 1920×1080 from above, section cut | 10.4 ms (96 FPS) | 3.2 ms (316 FPS) |
| 1920×1080 inside, 3.3 m | 19.5 ms (51 FPS) | 3.7 ms (271 FPS) |
| 1920×1080 outside | 9.9 ms (101 FPS) | 2.5 ms (396 FPS) |
| 761×1046 from above | 5.7 ms (177 FPS) | 1.8 ms (566 FPS) |
| 761×1046 inside | 10.8 ms (93 FPS) | 2.7 ms (378 FPS) |

Skipping the depth prepass was also tried: it made inside views 3× slower (no prepass, no
early-Z guarantee), so the prepass stays. Shader LOD guards and fewer noise octaves were tried
too: only ~7–11% extra and they slightly change the finish pixels, so they were not kept.

**Verified.** `render_smoke`, `screenshot_check`, `screenshot_check_2x`, `tools_test`,
`perf_test`, `ui_test`, `language_test` pass; Release `workbench` rebuilt.

**Where.** `src/render/MeshRenderer.cpp`, `docs/STATUS.md`. Changes are not committed yet.

## Session 332 — Select hover skipped during camera drags

**Asked.** Whether Select was tested close to the house — right at the roof and inside it.

**Measured on the live Release window (761×1046, `house_detailed.wb`).** Identical camera paths
for the two tools, with the synthetic pointer paced at 100 events/s (so 99–100 FPS is the input
ceiling, meaning every event was painted):

- Near the house, right at the wall/roof edge (distance 3066 mm): Select hover 99 FPS, Select
  orbit 100 FPS, View orbit 99 FPS.
- Inside, at the living-room window/wall (distance 848 mm): Select hover 99 FPS, Select orbit
  100 FPS, View orbit 99 FPS.

The earlier 62-vs-149 comparison was not valid: the View capture had orbited to face a blank grey
wall. The earlier 50-FPS results were limited by the 50-per-second synthetic pointer pace.

**What changed.** During a middle-drag orbit/pan in Select, the viewport no longer re-runs full
hover inference on every drag step; it hides the hover cue while the camera moves and restores it
under the cursor when the button is released. `MeshRenderer` orphans the face-mark and overlay
buffers before writing and skips empty overlay uploads, so hover updates do not stall waiting for
the previous frame.

**Verified.** `render_smoke`, `screenshot_check`, `screenshot_check_2x`, `tools_test`, `ui_test`
and `language_test` pass; Release `workbench` rebuilt.

**Where.** `src/render/Viewport.cpp`, `src/render/MeshRenderer.cpp`, `docs/STATUS.md`.

## Session 331 — FPS readout clears when idle

**Reported.** After switching from Select to View the FPS readout stopped updating, and the user
asked whether Select is genuinely lagging.

**Checked on Xwayland with the Release binary.** A middle-drag orbit over `house_detailed.wb` at
761×1046 reported 111 FPS with Select active and 116 FPS with View active, so Select's hover work
adds only a few percent while orbiting. The difference the user saw is that View does not redraw on
plain mouse movement (so the readout keeps its last value and looks frozen), while Select redraws
the whole frame on every hover move to move its cue; the frame cost itself is the finish shader
measured in Session 330 (about 11.6 ms from above and 19.1 ms close inside at 1920×1080).

**What changed.** `MainWindow` now starts a 1.5 s single-shot timer whenever `frameRateChanged`
arrives; when it fires the bottom-bar label goes back to `— FPS`, so an idle View canvas shows
that nothing is being redrawn instead of a stale number. The User Guide explains this.

**Verified.** `ui_test` and `language_test` pass; `git diff --check` clean; Release `workbench`
rebuilt.

**Where.** `src/ui/MainWindow.{h,cpp}`, `docs/USER_GUIDE.md`, `docs/STATUS.md`.

## Session 330 — steadier FPS readout and lighter finish shader

**Reported.** The FPS readout jumped between very low values (3.9) and 60–120, and Select on the
roof-less detailed house from above averaged 20–30 FPS on the Release build.

**FPS readout.** The old half-second window counted a pause between mouse moves as a long frame.
`Viewport::paintGL` now accumulates only frame intervals of 250 ms or less, resets the window after
an idle gap, and reports the average over one second of active redraws, so brief pauses no longer
produce a low spike.

**Rendering.** An offscreen benchmark at 1920×1080 with `house_detailed.wb` measured the actual
frame cost as dominated by the procedural finish shader: 17.5 ms/frame from above (roof or section
interior) and 28.3 ms close inside, while hover and box select were ~1–6 ms. Replaced the heavy
five-octave noise calls and several secondary `fbm3` calls in the wood, brick, concrete, checker,
stripe and herringbone materials with `valueNoise` or a new two-octave `fbm2`. After: 11.6 ms from
above and 19.1 ms close inside (about a third faster), default outside 2.3 ms. Hover and selection
paths were not changed.

**Verified.** Release `workbench` rebuilt. `render_smoke` passes including every finish pixel
check, `ui_test`, `language_test` and `tools_test` pass; `git diff --check` clean. The live window
was exercised on Xwayland at 761×1046 with the Select tool and the new readout showed 66–69 FPS
for the default and tilted views; the 1920×1080 numbers come from the offscreen benchmark.

**Where.** `src/render/Viewport.{h,cpp}`, `src/render/MeshRenderer.cpp`, `docs/USER_GUIDE.md`,
`docs/STATUS.md`.

## Session 329 — FPS indicator in the bottom bar

**Asked.** Add an FPS indicator to compare tools and views while orbiting the detailed house.

**What changed.** `Viewport::paintGL` now measures the redraw rate in half-second windows and
emits `frameRateChanged(double)`; an idle gap starts a fresh window instead of reporting the
pause as a low rate. `MainWindow` shows the value as `N FPS` at the right of the bottom bar,
starting at `— FPS`, with a tooltip and Spanish strings. The User Guide notes the readout.

**Verified.** Release `workbench`, `ui_test`, `language_test` and `screenshot_check` build clean;
`ui_test` and `language_test` pass; `git diff --check` clean. The FPS label was not inspected on a
live window; the visible readout was not checked by hand.

**Where.** `src/render/Viewport.{h,cpp}`, `src/ui/MainWindow.{h,cpp}`, `src/ui/SpanishText.cpp`,
`docs/USER_GUIDE.md`, `docs/STATUS.md`.

## Session 328 — fast box selection on the detailed house

**Reported.** Select still felt laggy in `projects/house_detailed.wb` on the Release build.

**Measured.** Hovering was fine (about 1.0 ms per move: `infer` 0.94 ms, `SelectTool::hover`
0.08 ms), but `SelectTool::boxSelect` took about 3.25 s per drag step on the 5,434-face model.
`perf` showed 93% in `Mesh::faceIndexById`, called from `Document::groupFacesForFace` once per
hit face while expanding group members, each call rescanning the whole mesh. The edge expansion
and additive selection merges also used linear `std::find` loops over large vectors.

**What changed.** `SelectTool::boxSelect` now builds a face-id lookup and each face's group or
component membership once, uses flag arrays instead of linear duplicate searches, expands group
edges in one pass over the half-edges, and projects the vertices once for both the face and edge
passes. `polygonMeetsBox` rejects faces by screen bounds and takes faces with a corner inside the
box before any clipping.

**Verified (Release).** On `house_detailed.wb`, box selection over a quarter of the screen went
from about 3,250 ms to about 6.2 ms per drag step; hover stayed at about 1.0 ms. `tools_test`
passes; `tools_test` and the new `workbench` Release binary built clean; `git diff --check` clean.

**Where.** `src/tools/tools.cpp`, `docs/STATUS.md`.

## Session 327 — Tool Guide search and icon grid

**Asked.** Add a search bar to the Tool Guide and replace the scrolling list with a minimal grid of
tool icons that displays the chosen tool's card when clicked. The previous list version may be
asked for again if the new layout is not liked.

**What changed.** `ToolGuideDialog` now shows a search field above a grid of 23 icon-only tool
buttons (same Lucide glyphs and palette/command-bar mapping, accent when selected). The cards sit
in a `QStackedWidget`: clicking an icon selects it and shows its single card (GIF, title, current
shortcut, description); only the chosen card's GIF plays. Typing in the search field filters the
icons by English or translated tool name case-insensitively, selects the first match, and shows a
"No tools match your search." label when nothing matches. The dialog opens on View's card. The card's media box is 360 x 225 (the 240 x 150 GIFs scaled 1.5x) so the demo uses more of the window, and the default dialog size is 900 x 720. Intro,
placeholder and empty text added to the Spanish table; `docs/USER_GUIDE.md` updated.

**Verified.** Built `workbench`, `ui_test`, `language_test` and `screenshot_check`; `ui_test`
(including new icon-grid, search, click-to-show and no-match checks) and `language_test` pass;
`git diff --check` clean.

**Where.** `src/ui/ToolGuideDialog.{h,cpp}`, `src/ui/SpanishText.cpp`, `tests/ui_test.cpp`,
`docs/USER_GUIDE.md`, `docs/STATUS.md`.

## Session 326 — Tool Guide cards in Help

**Asked.** Add cards explaining each tool's usage: a Help menu option opening a window with a card
for every major tool, a GIF on the left and usage text on the right.

**What changed.** Added `ToolGuideDialog`, reachable from **Help -> Tool Guide…** (F1). It is a
scrollable window with 23 cards — the 19 palette tools in palette order, then Position Camera,
Look Around, Orbit and Walk. Each card has a 240 x 150 animated GIF on the left, the tool's name
and current shortcut (read from `MainWindow::currentToolShortcuts()`, so rebinding a tool in
Preferences updates the guide) on the right above a short usage text, in both themes via the usual
`themedStyleSheet` tokens. The GIFs are generated offline with a throwaway Qt tool and ffmpeg and
committed under `resources/guide/` (23 files, 392 KB), then bundled as the `workbench_guide` Qt
resource for the app and the shell checks. `docs/USER_GUIDE.md` describes the guide, and the new
strings are in the Spanish table.

**Verified.** Clean build of the affected targets (`workbench`, `ui_test`, `screenshot_check`).
`ui_test` checks the Help entry and F1 shortcut, the 23 cards, playable movies, complete text and
the Line shortcut on its card; `language_test` passes. `screenshot_check` writes
`tool-guide.png`; the only failure in the full suite is the pre-existing `joint-labels` golden
drift (`mean difference 1.98, 2.30%`). The rendered guide window was inspected: cards, GIF first
frames, text, shortcut pills and the Close button lay out cleanly.

**Where.** `src/ui/ToolGuideDialog.{h,cpp}`, `src/ui/MainWindow.{h,cpp}`,
`src/ui/SpanishText.cpp`, `resources/guide/*.gif`, `CMakeLists.txt`, `tests/ui_test.cpp`,
`tests/screenshot_check.cpp`, `docs/USER_GUIDE.md`, `docs/STATUS.md`.

## Session 325 — README screenshots of the furniture models

**Asked.** Update the README with screenshots of the models saved at the end of the last session
(`bed_frame.wb`, `chair.wb`, `dinner_table.wb`) to show what the software can do.

**What changed.** The Screenshots section of `README.md` now shows three renders of those models:
`docs/images/bed-frame.png`, `docs/images/chair.png` and `docs/images/dinner-table.png`, all
1280 x 800 at the default view. They were captured with the existing throwaway
`build/capture_furniture` tool against the current release binary; the dinner table was the only
one missing and the bed and chair captures were already current. The same three images were
copied into `site/images/` and `site/workbench/images/` and replace the lamp shots in the landing
page's Screenshots grid (now three columns), Open Graph image and JSON-LD screenshot; the site
notes were updated to name them. The old lamp screenshots (`docs/images/01.png`, `02.png` and
their `site/` copies) were left in place, unreferenced by the README and landing page.

**Verified.** All three images were inspected: the models load, frame fully on the grid, and show
their materials and edge lines with the command bar and panels intact. Every README and landing
page image reference resolves to a file; `git diff --check` clean. No code changed.

**Where.** `README.md`, `docs/images/{bed-frame,chair,dinner-table}.png`,
`site/workbench/index.html`, `site/README.md`, `site/{,workbench/}images/*.png`, `docs/STATUS.md`.

## Session 324 — Groups & Components follows editor selection

**Reported.** Selecting a group in the Groups & Components panel showed it in the editor, but
selecting the group's geometry directly in the editor did not highlight its row in the panel.
Also confirmed `house_detailed.wb` uses 14 groups and no components.

**What changed.** `CollectionsPanel::refresh()` now derives the current row from
`Document::selection().faces`: when the selected faces match one group or component's full face
set, that row becomes current and is scrolled into view; an empty, ungrouped, or mixed selection
clears the highlight. The previous "keep the row the user was on" fallback was removed.
`MainWindow::refreshProperties()` now checks `!collectionsPanel_->isHidden()` so selection sync
also runs when the window is not shown (as in `ui_test`). `ui_test` adds groups and a component,
opens the card, and checks editor selection highlights the right row and clearing/mixing the
selection removes it.

**Where.** `src/ui/CollectionsPanel.cpp`, `src/ui/MainWindow.cpp`, `tests/ui_test.cpp`,
`docs/USER_GUIDE.md`, `docs/STATUS.md`.

**Verified.** Release build clean; `ui_test` passes with the new selection-sync checks. Full
`ctest` still passes 9/11 with only the known pre-existing `joint-labels` screenshot golden drift
failing in `screenshot_check` and `screenshot_check_2x`.

## Session 323 — inside-the-house frame and hover cost trimmed

**Reported.** After the Release build the app was much more responsive, but it still felt laggy
inside `projects/house_detailed.wb`.

**Measured first.** On this machine's real GL context (Mesa Intel HD Graphics 620, 1366×768), the
house's mesh draw took 14.2 ms/frame from outside and 8.0 ms/frame from inside, while the same mesh
with finishes cleared took 2.8 ms and 2.4 ms. The ~850 faces with procedural brick/wood/tile/
concrete finishes (mostly walls, floors and furniture filling the view) were dominating frame time.
A separate hover benchmark measured 2.40 ms per Select mouse move: 1.17 ms in `infer` and 1.24 ms
in `SelectTool::hover`, with the mesh projected three times and faces scanned twice per move.

**Changes.**

- `MeshRenderer` now does a depth-only prepass before the shaded solid pass when X-ray is off. The
  prepass writes the nearest face depth with no material work; the shaded pass uses `GL_LEQUAL` and
  only runs on the visible surface instead of back faces and overlapping solids. Section clipping
  is included in the prepass, and X-ray keeps its previous no-depth-write path.
- Added `wb::PickCache` (`src/infer/infer.h`), shared through `InferQuery::cache` for one hover query.
  `infer`, `pickFace`, `pickVertex` and `pickEdge` reuse the same projected-vertex table and face
  hit; `Viewport::hoverTool` clears and attaches the cache, and tool callers pass `query.cache`.
- `MainWindow::showStatusMessage` skips redundant status-bar updates when a persistent prompt is
  already shown; `refreshStatus` only resets the mode label or undo/redo enabled state when they
  change; `Viewport::emitToolStatus` only emits a measurement-box placeholder when it changes.

**Results.**

- Offscreen house draw, Release: outside static 14.20 → 6.92 ms/frame; inside static 7.97 → 6.85
  ms/frame; inside moving 8.37 → 6.62 ms/frame. The finish-heavy outside view dropped about 2×;
  plain meshes pay ~0.5 ms for the extra prepass.
- Select hover on `house_detailed.wb`: 2.40 → ~1.63 ms/call (`infer` ~1.38, `select hover` ~0.25).

Also added an X-ray toggle to the command bar beside Zoom Extents, using a new Lucide `Glasses`
glyph in `LucideIcons.{h,cpp}`. It is the same `xrayAct_` action as the shortcut and Preferences
checkbox, so state stays in sync; the button is checkable and carries the existing X-ray tooltip.
`ui_test` now expects ten commands and eight checkable bar entries and verifies the button switches
the viewport and toggles back.

**Where.** `src/render/MeshRenderer.{h,cpp}`, `src/infer/infer.{h,cpp}`, `src/tools/tools.cpp`,
`src/render/Viewport.{h,cpp}`, `src/ui/MainWindow.{h,cpp}`, `src/ui/LucideIcons.{h,cpp}`,
`tests/ui_test.cpp`, `docs/USER_GUIDE.md`, `docs/STATUS.md`.

**Verified.** Clean Release build. `ctest` passes 9/11: every test except the two screenshot checks,
which still fail only on the pre-existing `joint-labels` golden drift (`mean difference 1.98,
2.30%` and `1.95, 2.31%`). `perf_test` passes. Measured numbers come from throwaway offscreen
benchmarks, which were removed afterward. The depth prepass did not change any other screenshot or
render-smoke output; the running app was not interacted with by hand.

## Session 322 — View on the command bar, Look Around stays armed

**Asked.** Move View from the floating palette to the command bar, give it an icon distinct from
Look Around, and make Look Around stay armed between drags like Orbit and Walk.

**What changed.** `ToolKind::None` is routed to the command bar in `createToolActions` and inserted
before the tool separator, so it sits with the camera modes and before Joint/Paint. Its icon is a
new Lucide `Hand` glyph (added to `LucideIcons.{h,cpp}`) instead of the eye shared with Look
Around. The palette is back to sixteen tools (eight visible, eight in More) and `ui_test` checks the
bar counts and View placement accordingly. Look Around no longer clears `lookingAround_` on left
release: releasing ends only the drag (`turningCamera_`), the hand cursor and pressed button stay
until Escape, right-click, the button again or a tool change. Status line now says “Esc ends” for
Look Around; Spanish table updated. Escape now leaves a camera mode before anything else, including
in View mode where no drawing tool is active (previously it only worked because a drawing tool was
selected and `cancelTool` reset the camera modes).

**Where.** `src/ui/MainWindow.cpp`, `src/ui/LucideIcons.{h,cpp}`, `src/render/Viewport.{h,cpp}`,
`src/ui/SpanishText.cpp`, `tests/ui_test.cpp`, `docs/USER_GUIDE.md`, `docs/STATUS.md`.

**Verified.** Build clean; `ui_test` (updated bar counts, View placement, Look Around persistence
and Escape) and `language_test` pass; `git diff --check` clean. `screenshot_check`/
`screenshot_check_2x` joint-label golden drift is the same pre-existing failure noted in Session
320.

## Session 321 — View mode as an explicit tool

**Asked.** The program opens in a non-laggy state where nothing is selected and the pointer does
not pick geometry, but the palette shows Select checked and there was no way back to that state
once a tool had been chosen.

**What changed.** `ToolKind::None` is now a first-class "View" tool entry in `kTools`, with shortcut
V, an eye icon, and Spanish text ("Vista"). The palette's startup check is synced from the
viewport's real tool (`None`) instead of being forced onto Select, so View is checked on launch.
Selecting any other tool leaves View; selecting View (button, V, or shortcut list) returns to the
no-tool state, where `hoverTool` returns immediately, clicks do not pick or draw, and the camera and
view commands still work. The status line names the mode: "View mode: middle-drag to orbit  ·  ...
·  pick a tool to edit".

**Where.** `src/ui/MainWindow.cpp` (`kTools`, `toolIcon`, `createToolActions`),
`src/render/Viewport.cpp` (no-tool status), `src/ui/SpanishText.cpp`, `tests/ui_test.cpp`,
`docs/USER_GUIDE.md`, `docs/STATUS.md`.

**Verified.** Build clean; `ui_test` (including new startup/toggle checks) and `language_test` pass;
`git diff --check` clean. `screenshot_check`/`screenshot_check_2x` joint-label golden drift is the
same pre-existing failure noted in Session 320.

## Session 320 — large-model load and hover stalls fixed

**Reported.** Opening `house_detailed.wb` took about a minute, the program felt very laggy while
inside it, and there was no way to see inside solids (a plain cube had the same problem).

**Load.** The file loader used the normal undo-recording mutators once per vertex/face/colour/
finish, and every call copied the whole growing mesh into a snapshot. `Document` now has
`setHistorySuspended(bool)` and a `capture()` helper that returns an empty snapshot while it is
set; `loadDocument` suspends history for the rebuild and clears it afterwards. Measured on
`projects/house_detailed.wb` (5,440 faces loaded, Debug build): 64,604 ms before, 565 ms after.

**Hover and walking.** A Debug-build benchmark inside the house showed 62 ms for `infer`, 28 ms
for `pickEdge`, 9 ms for `pickVertex` and 3 ms for `pickFace`, because `Camera::project`
recomputed sin/cos and the basis for every point and every edge endpoint was projected twice per
pass. The camera now caches its orbit basis while yaw/pitch are unchanged; inference and the pick
functions project every vertex once into a temporary screen-space table; the face-snap loop no
longer allocates a loop per face; and `Mesh::pointWithinFace` walks the half-edge rings in place.
After: `infer` 26.5 ms, `pickEdge` 6.3 ms, `pickVertex` 3.9 ms, `pickFace` 3.0 ms; walk probes
`supportBelow` 2.6 ms and `firstFaceAlongSegment` 1.5 ms per call in Debug.

**Viewing inside solids.** No code change: the existing **View → Section Plane → From X/Y/Z**
(axis cut with the slider in the bottom bar) and **View → X-Ray** (`Ctrl+Shift+X`) already cut or
see through closed solids; **Position Camera** (`Ctrl+Shift+C`) and **Walk** (`Ctrl+Shift+W`) let
the viewpoint go indoors. The model is a set of closed opaque solids, so nothing inside is drawn
from outside until a plane or X-ray opens it.

**Verified.** Full build clean. `camera_test`, `kernel_test`, `tools_test`, `io_test`,
`language_test`, `units_test`, `perf_test`, `render_smoke` and `ui_test` pass. `screenshot_check`
and `screenshot_check_2x` fail only the joint-label golden (`mean difference 1.98, 2.30% of
pixels moved`) identically with the camera change reverted, so that drift predates this session.
Temporary benchmark target and file removed; `CMakeLists.txt` restored; `git diff --check` clean.
The benchmark ran headless, not with a window open.

**Where.** `src/model/document.{h,cpp}`, `src/io/document_io.cpp`, `src/render/Camera.{h,cpp}`,
`src/infer/infer.cpp`, `src/kernel/mesh.cpp`, `docs/STATUS.md`.

## Session 318 — a basic house model in `projects/house.wb`

**Asked.** Model an entire house with the program, starting with a basic one.

**What was made.** Built a 10 x 7 m single-storey house with the `Document` API and saved it as
`projects/house.wb` (209 faces, 278 vertices, format 14). Each solid is its own closed box or prism
with its own vertices, so coincident walls do not weld into each other. The model has: a 120 mm
concrete floor slab with a 100 mm overhang; 250 mm brick walls 2.7 m high with real openings (a
1.0 x 2.1 m front door, two front windows and two back windows 1.2 x 1.1 m, one window in each
gable side wall); a recessed walnut door panel; thin light-blue window panes; a solid gable roof
with a 350 mm overhang and a ridge 1.8 m above the wall plate (overall 10.7 x 8.55 x 5.1 m
including the dimension line); a brick chimney; and a concrete front step. Seven groups name the
parts (Floor slab, Walls, Roof, Chimney, Front step, Door, Windows), and one dimension marks the
10 m front width.

**How.** A throwaway C++ generator under `build/` linked against the kernel, `Document` and
`document_io.cpp`, using `addVertex`/`addFaceFromVertices`, `applyMaterial`, `createGroup` and
`addDimension`. It was removed together with its temporary CMake target after saving; the model
reloads through `loadDocumentFile` and both the original and reloaded meshes pass
`Mesh::validate`.

**Roof fix.** The first save had only the two gable-end triangles: both were wound inward, so the
kernel refused the bottom and the two slopes that shared their edges. The prism was re-wound
outward and rebuilt; the roof group now has all 5 faces, each with an outward normal, and every
solid's signed volume is positive.

**Verified.** The generator checks every part was accepted, validates the mesh before saving and
after reloading, and `CMakeLists.txt` is restored with no changes. Nothing was rendered or opened
in a window.

**Where.** `projects/house.wb`, `docs/STATUS.md`.

## Session 319 — a detailed, furnished house in `projects/house_detailed.wb`

**Asked.** Model a more advanced house with interior decoration and much more detail.

**What was made.** Saved `projects/house_detailed.wb` (5,445 faces, 7,686 vertices, format 14,
16 groups, 6 room labels, 3 dimensions). A 14 x 9 m single-storey house with 250 mm brick
exterior walls, 120 mm interior partitions with four door openings and a wide archway, real
window/door openings, framed and mullioned glazing, open walnut interior door leaves, a closed
panelled front door, a gable roof with overhang, a capped brick chimney, a columned porch with
steps, lanterns, planters, shrubs and path stones, and a white interior ceiling.

Rooms and decoration: **Living room** (L-sofa with cushions, armchair, coffee table with books
and vase, rug, wall-mounted TV and console, bookshelf with books and ornaments, painting, floor
lamp, plant, curtains, ceiling lamp); **Kitchen & dining** (checker tile floor, sage cabinets,
stone counter with sink and faucet, cooktop with burners and hood, upper cabinets, fridge,
island with stools, fruit bowl, cutting board, two pendants, dining table with plates and
centerpiece, four chairs, rug, sideboard, dining pendant); **Bedroom 1** (oak floor, double bed
with pillows and blanket, nightstands and lamps, wardrobe, dresser, pouf, rug, curtains, ceiling
lamp); **Bedroom 2** (pine floor, single bed, desk with drawers and lamp, chair, bookshelf with
books, rug, curtains, ceiling lamp); **Bathroom** (checker floor, bathtub with rim, water and
faucet, toilet, vanity with vessel sink and faucet, framed mirror, towel rack and towels, bath
mat, ceiling lamp); **Office** (herringbone floor, teal accent wall, bookshelf, desk with
drawers, monitor, keyboard, mouse, lamp, five-star office chair, reading armchair, side table,
rug, ceiling lamp). The house also has 3 exterior dimensions and floating room-name labels.

**How.** Throwaway C++ generator under `build/` linked against the kernel and `Document` API,
using its own `addVertex`/`addFaceFromVertices`, `applyMaterial`, `createGroup`, `addDimension`
and `addText`. Every solid is a separate closed prism so overlapping or touching parts never weld.
The temporary CMake target and generator file were removed and `CMakeLists.txt` restored.

**Verified.** The generator checks every primitive and group was accepted before saving; the
mesh validates both before saving and after reloading; every group's signed volume is positive
and the roof has all 5 outward faces. `cmake --build build --target workbench` links the current
binary. Nothing was rendered or opened in a window.

**Where.** `projects/house_detailed.wb`, `docs/STATUS.md`.

## Session 317 — a save confirmation, level dimension values, and a dimension that lights up

**Asked.** Notify the user when a project is saved; make dimension labels readable; and fix a
report that a dimension made with the Tape Measure (Ctrl) could not be selected with the Select
tool to delete it.

**Save confirmation.** The auto-save toast is now the shell's one save toast (`saveToast`,
`showSaveToast(message)`): `saveDocument` and `saveDocumentAs` show `Saved <file>` (5 s) and the
background write still shows `Auto-saved <file>`, gated by the auto-save notification preference.
The manual save no longer relies on the 3-second status-bar line alone.

**Dimension labels.** `drawMeasurementLabel` no longer turns the value past 55°: a shallow line
keeps the value along it, a steep line draws it level, so a vertical dimension reads left to
right instead of bottom-to-top. The rotation rule and the box corners are shared helpers
(`dimensionLabelAngle`, `dimensionLabelQuad`) in `Viewport.cpp`.

**Picking dimensions.** `Viewport::dimensionAt` now tests the boxed value as a target before the
three drawn segments (the same box the painter draws), and the line reach went from 10 to 12 px.
Under Select the dimension under the pointer is tracked (`hoveredDimension_`) and drawn in the
hover blue, so an annotation reads as pickable the way a face or a guide does.

**Bug status.** The reported failure could not be reproduced on this tree: the headless checks
pass with a Tape-Measure-created dimension clicked on its line (selected, Delete removes it, undo
restores it). The value box and the hover cue are what changed; if the report persists, the next
clue needed is whether it is the number or the line that was clicked, and whether the hover
highlight appears.

**Verified.** Full rebuild clean with no new warnings. `ui_test` gained the Tape Measure flow
(Ctrl second click, lift, place) through the viewport's own mouse handling followed by a Select
click on the line, Delete, undo, and a click on a vertical dimension's value drawn level beside
the line; plus a manual save showing the `Saved <file>` toast. 11/11 ctest checks pass.

**Where.** `src/ui/MainWindow.{h,cpp}`, `src/render/Viewport.{h,cpp}`, `tests/ui_test.cpp`,
`docs/{USER_GUIDE,STATUS}.md`.

**Follow-up.** `docs/images/02.png` (and its `site/` copies) was re-shot with the level value, so
the README measurement shot no longer shows the old vertical label.

## Session 316 — fresh README screenshots from a lamp model

**Asked.** Delete the old screenshots in the repo, take new ones for the README, and build a lamp
model to show.

**What changed.** Removed the old `docs/images/0{1,2}.png` and their copies under `site/`
(`tests/screenshots/joint-labels-linux.png` is a ctest golden, not an app screenshot, so it stayed).
Built a wooden table lamp (walnut base, stem and holder, cream frustum shade, bulb) with the
`Document` API and saved it as `projects/lamp.wb` (324 faces, 240 x 240 x 470 mm). New shots:
`docs/images/01.png` (lamp on the grid, properties panel closed) and `docs/images/02.png` (lamp with
a 470 mm dimension and the properties panel open), copied to `site/images/` and
`site/workbench/images/`. README alt text updated to match.

**How they were taken.** Two throwaway targets (`capture_shots`, `make_lamp`) under `build/`,
removed again with the CMakeLists change reverted. The capture tool shows the real `MainWindow` in a
`Qt::X11BypassWindowManagerHint` window at 1280 x 800 with a project loaded, because the desktop
(Hyprland) tiles and overrides the size of ordinary windows, and the shoot reads the window back
from the X server with ImageMagick `import`: `QWidget::grab()` leaves out what `paintGL` draws with
`QPainter` (dimension lines and labels).

**Verified.** Full rebuild clean after the temporary targets were removed. Both screenshots inspected
rendered; `docs/images/0{1,2}.png` match their `site/` copies.

**Where.** `README.md`, `docs/images/0{1,2}.png`, `site/images/0{1,2}.png`,
`site/workbench/images/0{1,2}.png`, `projects/lamp.wb`, `docs/STATUS.md`.

## Session 315 — an Orbit tool for mice with no middle button

**Asked.** Add an Orbit tool because a test machine's middle mouse button did not work and the
view could not be moved.

**What changed.** The command bar has an **Orbit** button (`Ctrl+Shift+O`, Lucide `orbit` glyph)
that arms a persistent mode for the viewport: left-dragging orbits about the target at the same
rate and inversion as middle-drag, and the mode stays armed between drags until Escape, right-click,
another camera mode or a drawing tool. Cursor is an open hand when armed and a closed hand while
dragging. The status bar reads "Orbit" and the prompt says how to drag. Middle-drag still works
while the mode is armed. Spanish strings added; `USER_GUIDE`, `PROJECT_GUIDE` input table and
`ROADMAP` item 18 note it.

**Verified.** Full rebuild clean; 11/11 ctest checks pass under `DISPLAY=:1`, including the new
`ui_test` checks that the action sits on the bar, arms with its shortcut, left-drag turns the view
about the target at constant distance, release keeps it armed, and Escape leaves without moving the
camera.

**Where.** `src/render/Viewport.{h,cpp}`, `src/ui/MainWindow.{h,cpp}`, `src/ui/LucideIcons.{h,cpp}`,
`src/ui/SpanishText.cpp`, `tests/ui_test.cpp`, `docs/{USER_GUIDE,PROJECT_GUIDE,ROADMAP,STATUS}.md`.

## Session 314 — main publishes only user-facing files

**Asked.** Keep `main` clean on GitHub; `dev` stays the working branch with everything in it.

**What changed (on `main` only, `9ce245f`, pushed).** `projects/`, `AGENTS.md` and the internal guides
(`docs/BUILDING.md`, `CODE_SIGNING.md`, `PROJECT_GUIDE.md`, `RELEASING.md`, `ROADMAP.md`, `STATUS.md`,
`WINDOWS.md`) are no longer tracked there: `git rm --cached`, so every file is still in the local
checkout. `main` now carries `.github/`, `.gitignore`, `CMakeLists.txt`, `LICENSE`, `README.md`,
`docs/USER_GUIDE.md`, `docs/PRIVACY.md`, `docs/images/`, `resources/`, `site/`, `src/`, `tests/`.
`.gitignore` on `main` lists the removed paths so they stay untracked in the local tree. README's
links to BUILDING, WINDOWS, ROADMAP and CODE_SIGNING now point at the `dev` branch so they resolve
on `main`.

**Verified.** 11/11 ctest checks pass on that tree under `DISPLAY=:1`; the push was a plain
fast-forward (`a411587..9ce245f`).

**Limits.** The removed files still exist in `main`'s history. Any merge from `dev` puts them back
(STATUS.md changes every session, so it conflicts); after such a merge, run
`git rm -r --cached projects AGENTS.md docs/{BUILDING,CODE_SIGNING,PROJECT_GUIDE,RELEASING,ROADMAP,STATUS,WINDOWS}.md`
on `main` and commit it before pushing. Later in the session that rule, and the full list of what
`main` publishes, was written into `AGENTS.md` under "Keeping `main` clean", together with a rule
that all development happens on `dev` and `main` is only merged into, and committed on `dev` along
with this entry. Switching the checkout to `main` removes the untracked-on-`main` files from the
working tree; `git switch dev` restores them.

**Where.** `main`: `.gitignore`, `README.md`, deletions above. `dev`: `AGENTS.md`, `docs/STATUS.md`.

## Session 313 — 1.1.1 carries the Linux loader fix

**Asked.** Commit the session's work and publish the next version.

**What changed.** `project(Workbench VERSION 1.1.1)`; nothing else. The code is the tree of
`b087e8d`, which adds `-fPIC` to the GNU/Clang build so the Linux archive stops carrying copy
relocations (session 312), on top of the release that `v1.1.0` finally published (session 311).

**Why a new number rather than a re-tag.** A Release for `v1.1.0` exists, so moving that tag would
leave a release page whose artefacts came from a different commit. `1.1.1` is the same tree as
`0ac9393` plus this one build flag.

**Verified here.** The bumped tree rebuilt clean and 11/11 checks pass under `DISPLAY=:1`; the
archive the pipeline builds from it was reproduced in `ubuntu:26.04` with 0 copy relocations and
starts on this machine. The published assets are checked after the tag run.

**Where.** `CMakeLists.txt`, `docs/STATUS.md`; tag `v1.1.1`.

## Session 312 — the Linux archive died before main; it was built without PIC

**Reported.** The maintainer downloaded `Workbench-1.1.0-Linux.tar.gz` and ran
`bin/workbench` on Arch with Qt 6.12.1. It printed `warning: copy relocation against non-copyable
protected symbol '_ZN12QApplication16staticMetaObjectE' in /usr/lib/libQt6Widgets.so.6` and then
`error due to GNU_PROPERTY_1_NEEDED_INDIRECT_EXTERN_ACCESS`, and exited before `main`. Reproduced
here from the published asset.

**What the ELF says.** The shipped binary is a PIE (`DYN`) but carries 31 `R_X86_64_COPY`
relocations against Qt and libstdc++ data (`QApplication::staticMetaObject`, `QString::_empty`,
`QByteArray::_empty`, several `staticMetaObject` and vtable symbols). Arch's Qt is built with
`-fno-direct-access-external-data`: its `.note.gnu.property` carries `1_needed: indirect external
access` and those symbols are `PROTECTED`, so glibc aborts a program that copies one into itself.
A local build of the same commit has 0 copy relocations and runs.

**Why CI's build differed.** Ubuntu 26.04's Qt 6.10 does not put `-fPIC` on a consumer's compile
line, and its GCC 15.2.0, although configured `--enable-default-pie`, still compiles non-PIC and
links PIE — so external data access became direct and the linker emitted copy relocations. Qt
6.12's CMake does add `-mno-direct-extern-access`, which is why builds on this machine are clean.
Reproduced in `ubuntu:26.04` (GCC 15.2.0-16ubuntu1, Qt 6.10.2, exactly the `.comment` of the
shipped binary): 31 copy relocations, matching the archive.

**Not new.** The published `v1.0.2` Linux archive has 27 of them, so every Linux archive has been
affected; nobody had run one on a distro whose Qt carries the property.

**What changed.** `CMakeLists.txt` adds `add_compile_options(-fPIC)` for GNU and Clang. CMake's
`POSITION_INDEPENDENT_CODE ON` is *not* enough: it passes `-fPIE` for an executable, and a build
with it still had all 31 copy relocations. `-fPIC` and `-mno-direct-extern-access` each take them
to 0; `-fPIC` is the portable spelling.

**Verified here.** The patched tree rebuilt in `ubuntu:26.04` as Release, packaged with `cpack`,
and the extracted archive is 0 copy relocations and starts on this machine (Qt 6.12.1, the property
present) and stays up until killed — the loader error is gone. Locally: `build` reconfigured and
rebuilt clean with `-fPIC` in the flags, 0 copy relocations, and 11/11 checks pass under
`DISPLAY=:1`.

**Limits.** No window was looked at: the run above is `QT_QPA_PLATFORM=offscreen` under a timeout,
so it proves loading and startup, not drawing. Only x86_64 GNU/Clang is covered; nothing was built
on Windows or macOS. Separately, the shipped binary's notes ask for `x86-64-v2`/`x86-64-v3`, so it
also needs a Haswell-class CPU — the same tree built in the container asks only for baseline. That
was not changed.

**Open.** The `v1.1.0` Linux asset on the Releases page is still the broken one; publishing a
fixed archive needs a new release (`v1.1.1`, with the version bumped) rather than a re-tag, since a
Release for `v1.1.0` now exists. A check that fails on copy relocations in the built binary would
keep this from coming back.

**Where.** `CMakeLists.txt`, `docs/STATUS.md`.

## Session 311 — v1.1.0 is published; the tag was moved onto the green commit

**Reported.** The tag `v1.1.0` was pushed but no Release appeared on the Releases page.

**Why.** Pushing a tag does not create a Release here; the `release` job does, and it declares
`needs: [linux, windows, installer, linux-package]`. Both tag runs failed in `windows`
(`49144534281` at `5eb484e`, `49148304190` at `cba8d3b`, the old headless font hang) and `release`
was therefore **skipped**, not failed, in each. The other four jobs were green, which is why the
push looked clean. The tag itself was fine and present on the remote: annotated tag `c20b400` →
`cba8d3b`.

**What changed.** The Windows fix landed after the tag (`70263ab`, `a62bc7a`; run `49199412628` on
`0ac9393` is green including `windows`), so `v1.1.0` was force-moved from `cba8d3b` to `0ac9393`
(annotated tag `8c9ff15`) and pushed. `CMakeLists.txt` says `VERSION 1.1.0` at both commits, so the
release job's tag/version check passes. Move forward: a tag whose run fails before `release` is
still unpublished, and moving it is the cheap fix; once a Release exists, bump the version and tag
`v1.1.1` instead.

**Verified.** Run `49306066255` finished green with `windows` and `release` succeeded, and
`releases/tags/v1.1.0` now carries `Workbench-1.1.0-Linux.tar.gz` (0.98 MB),
`Workbench-1.1.0-win64.exe` (44.7 MB), `Workbench-1.1.0-win64.zip` (53.3 MB) and
`SHA256SUMS.txt`, with generated notes. The release was published from the tag's own run; nothing
was uploaded by hand.

**Limits.** Two `build` runs started for the same tag push (`49306066255` and `49307429260`); the
second was still running when the first had already created the Release, so its `release` job will
fail on `gh release create v1.1.0` because the release exists. That is noise from a duplicate run,
not a pipeline fault, but `release` is not idempotent and could guard on an existing release.
Separately, the local `v1.0.2` tag (`b6f739b` → `5bfc99e`) is not the published one (`e06f3df` →
`fa211be`), so `git fetch --tags` refuses to update it; that divergence predates this session and
was left alone. Pushes from this machine use the passphrase-free key
`~/.ssh/id_ed25519_workbench` (`SHA256:DlDfG8DTECUPPXHpqTSSTN0AEWGT2aHMiOE17xFojSs`), created
because the existing `~/.ssh/id_ed25519` is passphrase-protected and no agent runs here.

**Where.** `docs/STATUS.md`; the tag `v1.1.0` on the remote; `docs/RELEASING.md` (see the gap
below).

**Still open.** `docs/RELEASING.md` says the release job fails only on the version check. It should
say that a red `windows`, `linux`, `installer` or `linux-package` job leaves the tag unpublished
and how to recover (move the tag if no Release exists, else bump the version).

## Session 310 — the quick tools are a row above the old empty-canvas menu

**Asked.** Right-clicking empty ground must still offer the options it did before: the tool row is
an addition, not a replacement. It goes on top, and the rest of the menu sits below it.

**What changed.** The three commands every canvas menu ends with — **Zoom Extents**, **Reset View**
and **Groups & Components…** — moved out of `Viewport::contextMenuEvent` into
`Viewport::appendCanvasCommands(QMenu*)`, which both menus call. A menu over geometry ends with it as
before, and `MainWindow::createQuickToolsMenu` adds it after the tool row and the optional Paste, so
an empty patch shows the row first and those commands under it. The disabled **Clear Selection** the
old empty menu carried is not put back: with nothing selected it was greyed out and did nothing.

**Verified here.** Clean build; 11/11 pass in `build` (with `DISPLAY=:0` for `render_smoke`);
`git diff --check` clean. `ui_test` now also checks that the tool row is the menu's first entry and
that Zoom Extents, Reset View and Groups & Components… follow it.

**Limits.** The menu was not opened on a display: the checks build it and read its actions, they do
not look at how it paints. The row and the commands below it were not seen together.

**Where.** `src/render/Viewport.{h,cpp}`, `src/ui/MainWindow.cpp`, `tests/ui_test.cpp`,
`docs/USER_GUIDE.md`, `docs/STATUS.md`.

## Session 309 — the Windows failure is a headless run with no fonts

**Reported.** The Windows job is red again, run `49194573602` (commit `70263ab`), and the maintainer
pasted the Test step. The exit-code fix works: the log now names the failing check and prints
`ctest exited with 8`.

**What the log says.** Nine checks pass (`camera_test`, `kernel_test`, `tools_test`, `io_test`,
`language_test`, `units_test`, `perf_test`, `screenshot_check`, `screenshot_check_2x`) in 20.6 s, so
the old hang is gone for good. `ui_test` fails on one check only: `the placement readouts put ink
on the canvas, got 41` (it wants more than 200). Every other check in that test passes, and the two
checks after it pass too — the ink is there, but there is far too little and it is all outside the
footprint, as the leaders alone would be.

**Cause.** Qt's offscreen platform plugin on Windows uses `QFreeTypeFontDatabase`, which reads
fonts from `QT_QPA_FONTDIR` (or `<Qt>/lib/fonts`) and from nowhere else — it does not enumerate
`C:\Windows\Fonts`. Unset, the font database is empty: `QFontMetrics` is null, so
`JointLabels.cpp` measured every label as nothing and drew four 10 x 6 px pills with no text. The
leaders (14 px of dotted line each) are exactly the 41 dark pixels in the log. The small
`shell-screenshots-windows` artifact (401 KB for twenty images against 1.35 MB for the ten 1x ones
on Linux) points the same way: that headless render had no text anywhere. The application itself is
not affected — it runs on the `windows` plugin, with the real font database.

**What changed.** `.github/workflows/ci.yml`: the Windows `Test` step sets
`QT_QPA_FONTDIR: 'C:\Windows\Fonts'`, and its environment line now prints the variables from
`$env:` (the old line read the PowerShell variables, which are never set, and printed them empty).
`tests/ui_test.cpp` and `tests/screenshot_check.cpp` pin the joint-label font to a family list —
DejaVu Sans first, then Segoe UI, Arial, Liberation Sans — at 12 px, so the readouts have real
glyphs on both platforms and DejaVu Sans still wins on Linux.

**Verified here.** Clean build; 11/11 pass in `build` (with `DISPLAY=:0` for `render_smoke`);
`screenshot_check` compares `joint-labels` at mean difference 0.00, 0.00 % of pixels moved, so the
committed Linux golden is unchanged by the family list.

**Limits.** Nothing ran on Windows: the fix rests on the Qt source of the offscreen plugin
(`qoffscreenintegration.cpp` selects `QFreeTypeFontDatabase` on `Q_OS_WIN`) and on
`QPlatformFontDatabase::fontDir()`, plus the 41-pixel arithmetic above. If the next run still fails
on the ink count, the pinned family probably resolved to nothing, and the next step is to commit a
font beside the tests and register it with `QFontDatabase::addApplicationFont`. The step still
reports exit code 1 on a red run while printing `ctest exited with 8`; that is cosmetic and not
chased.

**Where.** `.github/workflows/ci.yml`, `tests/ui_test.cpp`, `tests/screenshot_check.cpp`,
`docs/WINDOWS.md`, `docs/STATUS.md`.

## Session 308 — the golden that only matched one machine, and the Windows exit code that lied

**Reported.** The Windows check was red, the last commit tried to fix it, and now several checks
fail: run `49176854428` (commit `dbde18e`) is red in `linux`, `sanitizers` and `windows`.

**What the runs say.** `linux` and `sanitizers` fail in `Test` with exit code 8 (ctest: some tests
failed). `windows` fails in `Test` with **exit code 1** after only 26 s — no timeout. Run `49171565743`
(`eb668c8`, before the joint-label change) was green on Linux and the sanitizers and red on Windows
with about 9 minutes in `Test` (three 180 s timeouts), so the joint block's hang is gone and what
remains is a normal failure. The step logs need repository admin, and the `windows-test-log` artifact
needs a login to download, so its failing check names could not be read.

**Reproduced here (Linux).** Configured and built both `build` and `build-asan` and ran ctest with the
session's Spanish locale and with `LC_ALL=C.UTF-8`. Three checks failed in both builds:
`ui_test` ("a camera speed field shows its decimals and unit"), `screenshot_check` and
`screenshot_check_2x` ("the render matches its golden", `joint-labels` mean difference 3.02,
3.22 % moved). The `.github` job exit 8 matches, so that is the Linux and sanitizer failure.

**Cause 1 — the committed golden was not a render of the default environment.** The
`joint-labels-linux.png` from `dbde18e` was drawn with a smaller font than any default render: in the
first label box its ink measured 57 x 30 px with 148 dark pixels, against 76 x 37 px with 347 dark
pixels in a default render, and the two images differed by 3.02 mean / 3.22 %. Regenerating from the
current tree was not enough by itself, because the image's font came from `QApplication`'s default,
which depends on the desktop session and the Qt version (this machine's offscreen default is 12 pt,
16 px, and a 12 px render fits the older goldens best), so the checked image was a picture of the
machine rather than of the layout.

**Cause 2 — the check's number was formatted in the C locale only.** `ui_test` compared the spin
box's text with `QString::arg(value, 0, 'f', 2)`, and a Spanish-locale system shows `0,23 deg/px`, so
the check failed for the language of the machine, not for the field. It now compares against
`speed->locale().toString(speed->value(), 'f', 2) + suffix`.

**Cause 3 (Windows) — the step threw away ctest's status.** The Windows `Test` step runs
`ctest ... 2>&1 | Tee-Object`. A PowerShell step runs with `$ErrorActionPreference = 'Stop'`, and
ctest writes its "Errors while running CTest" summary to stderr when any test fails; under `2>&1`
that summary is a terminating error, so the step aborted and reported exit code 1 instead of ctest's
8, and the failure list after it was lost. The run block now sets `$ErrorActionPreference = 'Continue'`
and echoes ctest's code when it is not zero, so the step's status is ctest's own and the log keeps the
failing check names.

**What changed.** `tests/screenshot_check.cpp` pins the joint-label image to DejaVu Sans at 12 px
before painting, because a golden must not depend on the desktop font or on the Qt version's default
size; `tests/screenshots/joint-labels-linux.png` is regenerated from that render; `tests/ui_test.cpp`
formats the expected field text in the field's own locale; `.github/workflows/ci.yml` sets
`$ErrorActionPreference = 'Continue'` in the Windows test step.

**Verified here.** Clean build; 11/11 pass in `build` with the Spanish locale and with
`LC_ALL=C.UTF-8`; 11/11 pass in the ASan/UBSan `build-asan` with `ASAN_OPTIONS=detect_leaks=0`; the
new golden compares at 0.00 mean / 0.00 % in the 1x run and 0.13 / 0.26 % in the 2x run; the written
image was opened (upright boxes, 320/330 mm, accented leaders); `git diff --check` clean.

**Limits.** No Windows run was available. The missing Windows log means the failing check there is
still unidentified: the exit-1 fix changes how the step reports, not what the tests do. If a test is
really failing on Windows the next run will now name it with exit code 8 instead of 1. The golden is
now reproducible for a fixed font, but it was regenerated on Qt 6.12.1 while CI runs the Ubuntu Qt
6.4; the layout comes from the font metrics, which should not move, but the glyph rasterisation is
unproved on 6.4. `docs/WINDOWS.md` was not updated for the exit-code change.

**Where.** `tests/screenshot_check.cpp`, `tests/screenshots/joint-labels-linux.png`,
`tests/ui_test.cpp`, `.github/workflows/ci.yml`, `docs/STATUS.md`.

**Next.** Read the next Windows `Test` step. If it still fails, use the check name it prints. If the
Linux golden mismatches on Qt 6.4, commit a golden rendered by that job's own artifact (or lower the
comparison to the layout by drawing the labels with a bundled font).

## Session 307 — the shell checks die in the joint readout block, not in the theme

**Reported.** The Windows job is still the only red check. The log for run
`49162979550` (commit `844a387`) shows all seven headless tests passing and then
`ui_test`, `screenshot_check` and `screenshot_check_2x` each hitting the 180 s
timeout after their last check: `ui_test` ends at "the status readout leaves the
walking mode behind"; both screenshot checks end at "preferences-camera written,
no windows golden yet". The next code in each test is the joint readout block,
the first place either test paints with a `QPainter` into a `QImage` rather than
a widget. The platform-theme hypothesis in Session 306 did not move the hang.

**What changed.** `src/render/JointLabels.cpp` no longer applies a rotated
painter transform when drawing each label box and its text; the labels are drawn
upright and the dotted leaders still point at their gaps. The rotated painter was
the only unusual operation in that block. The Linux golden
`tests/screenshots/joint-labels-linux.png` was regenerated for the upright labels
(the old render differed by 2.42% of pixels; the new comparison is 0.00).

**Verified here.** Clean build; all 11 ctest checks pass, including `ui_test`,
`screenshot_check` and `screenshot_check_2x`; `git diff --check` is clean. The
Windows run itself is the confirmation and is not available here; the next
Windows run must show the three shell checks finishing inside 180 s.

**Where.** `src/render/JointLabels.cpp`, `tests/screenshots/joint-labels-linux.png`,
`docs/STATUS.md`.

## Session 306 — the Windows check still hangs, and the platform theme behind it

**Reported.** The Windows job is still the only red check. Run `49162979550`
(commit `844a387`, the latest on `origin`) shows `windows` failed in 33m 23s. Its
Test step ran 21:01:45–21:31:51 — 1806 s, exactly three 600 s ctest timeouts — and
the three shell checks (`ui_test`, `screenshot_check`, `screenshot_check_2x`) are the
ones that hit them. The other jobs, including `installer` and `sanitizers`, are green.
Locally the same tree passes 11/11.

**What the metadata shows.** The job log itself needs repository admin to read; the
anonymous API gives the step list and a 7.22 KB `windows-test-log` artifact whose
contents need a login. The durations are enough to see the shape: three GUI checks,
each killed at the CMake `TIMEOUT` (600 at that commit), with the non-GUI tests
passing. The three GUI checks are exactly the ones that construct a `QApplication`
and run under `QT_QPA_PLATFORM=offscreen`.

**The likely cause.** The Windows offscreen plugin is raster-only, but QApplication
still creates Qt's Windows platform theme under it. That theme has hung headless
Qt 6.8 test runs before, and this job pins Qt 6.8.0. The shell checks need neither
a platform theme nor a real window. The fix suppresses the theme for the Windows
test step and keeps the per-test cap at 180 s; the `TIMEOUT` property outranks
`ctest --timeout`, which is why the cap lives in `CMakeLists.txt`.

**What changed.** `.github/workflows/ci.yml`: the Windows Test step now sets
`QT_QPA_PLATFORM=offscreen` and `QT_QPA_PLATFORMTHEME=none`. The 180 s cap is the
local `b04aecf` change (not yet on `origin`). `docs/WINDOWS.md` records the setting.

**Verified here.** A clean build and all 11 checks pass with
`QT_QPA_PLATFORMTHEME=none` on Qt 6.12.1 and on a separate Qt 6.8.0 build; the
workflow parses as YAML; `git diff --check` is clean. Nothing was run on Windows.

**Limits.** The Windows run is the confirmation and is not available here. If the
job still hangs, the trace's last `ui_test:`/`screenshot_check:` line names the
check and the 180 s cap keeps the job to about nine minutes instead of thirty.
The diagnosis rests on job metadata, the workflow, Qt's platform-theme behaviour,
and local runs — not on the unread log.

**Where.** `.github/workflows/ci.yml`, `docs/WINDOWS.md`, `docs/STATUS.md`.

## Session 305 — space out Camera speed rows

**Asked.** The Orbit, Pan and Zoom options in Preferences → Camera → Speed looked crowded.

**What changed.** Increased the form's vertical spacing to 10 px so each control has a clearer
gap from the next.

**Verified.** Build clean; both screenshot checks pass; `git diff --check` is clean.

**Where.** `src/ui/PreferencesDialog.cpp`.

## Session 304 — keep Camera speed values vertically readable

**Reported.** The number text in the three Preferences → Camera → Speed fields could be cut off
vertically, with the lower part of the digits missing on some platform style and DPI combinations.

**What changed.** `makeSpeedBox` now gives each speed field a minimum height based on its font
metrics and the style's frame width, leaving room below the text while keeping the native step
arrows. The UI regression check covers all three fields — orbit, pan and zoom — for sufficient
width, height and formatted text.

**Verified.** Build clean; `camera_test`, `kernel_test`, `tools_test`, `io_test`, `language_test`,
`units_test`, `perf_test`, `ui_test`, `screenshot_check` and `screenshot_check_2x` pass; the updated
Camera screenshot shows all three values and arrows intact; `git diff --check` is clean.

**Limit.** `render_smoke` could not create its GL context because this session has no display
server. The other ten checks do not require that display-backed GL context.

**Where.** `src/ui/PreferencesDialog.cpp`, `tests/ui_test.cpp`.

## Session 303 — a corrupt Ninja cache, and two stale binaries

**Reported.** The dark-theme mark and the Camera field fixes were not visible after building, and
Ninja rebuilt the tree on every invocation instead of reporting that there was nothing to do.

**The builds.** `build/.ninja_log` ended mid-line (`ninja: warning: premature end of file;
recovering`) and `.ninja_deps` had stale and missing records, so every target looked out of date —
`stored deps info out of date` for each autogen timestamp and object, and `deps … are missing` for
several targets. Both files are caches, not inputs: they were moved aside as `*.corrupt`, one full
rebuild ran (175 steps), and `ninja -n` now reports `no work to do`. A build that always rebuilds is
worth checking for this before believing a source change did nothing.

**The binaries.** Only `build/workbench` was current. `build-release/workbench` dated from 4 December
and `build-asan/workbench` from before this session's UI work; neither contained `themedLogoMark`
(`nm -C … | grep themedLogoMark`). `build-release` has been rebuilt and both now carry it. Nothing
named `workbench` is on `PATH` and no desktop entry is installed, so the only binaries a launch can
reach are the three in this tree.

**The logo decision.** The maintainer settled it: the logo is the light-theme drawing in both
themes. The in-app mark therefore keeps its own black ink and gains the light chip where it would
otherwise sit on a dark surface (start tile, About). The installed icon artwork was left alone —
`resources/linux/icons/hicolor/*/workbench.png` measured ink at (0,0,0) — because it is the same
drawing; on a dark dock it is faint for the same reason the app now needs a chip, and changing it is
a separate decision about the icon set, not about the theme.

**Verified.** Fresh build of `build` and `build-release`, both clean; all eleven checks pass on the
rebuilt tree.

## Session 302 — the mark in the dark theme, and the camera fields that were cut

**Reported.** The logo was broken on the dark theme — likely because its white background was
removed — and the value fields on Preferences → Camera were too small, with the numbers clipped.

**The mark.** Session 300 cut the artwork to ink coverage in the alpha channel, which is right, but
left the ink black; black line work on a dark surface is invisible. The first attempt recoloured it
with `uiColors().ink`, which makes it a different drawing in each theme and was rejected: the mark
now keeps the artwork's own ink everywhere, and the logo looks the same in both themes.
`wb::logoMark(pixels, ratio)` in `AppStyle` only scales the bundled art and sets the pixel ratio;
it does not touch a pixel. The two places that showed it against a dark surface carry the light
theme's chip again — `QLabel#startLogo` (fixed `#f7f9fc` surface, `#d7dfea` outline) and the About
window's mark (the same chip behind an 84 px copy) — so the drawing is identical in either theme and
still visible on a dark one. The window icon is the resource as drawn, after the theme, because it no
longer depends on it. `StartWindow` still keeps no copy of the artwork.

**The fields.** A Windows-style `QFormLayout` leaves each field at its own size hint, and a spin box
carrying two decimals and a ` deg/px` suffix spends much of that on the step arrows, so the number
was cut. The Camera page's form now uses `AllNonFixedFieldsGrow`, and `makeSpeedBox` gives every
speed box a minimum width measured from `00.00` plus its own suffix — measured, not guessed, so it
holds for the Spanish interface and larger UI fonts too.

**Checks.** `ui_test` now asserts that the dark theme's mark keeps the artwork's own black ink (read
off its most solid pixels) and that a camera speed field is at least wide enough for its own text. `screenshot_check` writes three new images —
`preferences-camera`, `start-window-dark` and `about-window-dark` — after every comparison, so a
dark render cannot disturb the `joint-labels` golden. The dark ones are built by constructing the
`MainWindow` *before* applying the dark theme: the window re-applies the theme from its stored
preferences when it is built, which silently undid a dark theme set before it (the first capture came
out light).

**Verified.** Build clean; all eleven checks pass. The images were looked at, not only measured:
`preferences-camera.png` shows `0.23 deg/px`, `1.00x` and `1.00x` whole with the arrows intact;
`start-window-dark.png` and `about-window-dark.png` show the same black chair on a light chip inside
the dark window, which is the light theme's drawing. Measured too: the dialog background is luminance
33.5 while the chip reads 248.7, and the darkest mark pixel is 0.0 — black line work on a light
surface, exactly as in the light theme. The `joint-labels` golden reports mean difference 1.49
(1.83% moved) — inside its tolerance, and identical on a binary built before these edits, so that
drift predates them.

**Limits.** The mark was judged from offscreen `QWidget::grab()` renders, not on a real dark desktop,
and the application/taskbar icon is drawn by the platform, so its colour is proven only through
`themedLogoMark` and not seen in any capture. The Camera fields were checked in English; the Spanish
labels are longer, which the measured floor should absorb but was not rendered. The Windows run of
commit `844a387` had not been read when this entry was written: the anonymous GitHub API hit its
rate limit, so the next session should read that job's `Test` step for the Windows diagnosis.

**Where.** `src/ui/AppStyle.{h,cpp}`, `src/ui/StartWindow.{h,cpp}`, `src/ui/MainWindow.cpp`,
`src/ui/PreferencesDialog.cpp`, `src/main.cpp`, `tests/ui_test.cpp`, `tests/screenshot_check.cpp`.

## Session 301 — the Windows check hangs, and the log that could not say where

**Reported.** The Windows job is the only red check, so no release can be published. Its Test step
reports `ui_test`, `screenshot_check` and `screenshot_check_2x` as `***Timeout 600.02 sec`; every
other check passes on the runner. Local Debug and sanitizer suites are 11/11.

**What the run history says.** The hang is not new and not the screenshot golden. Run 94
(`38e3aa3`, the first red Windows run) spent 75 minutes in that step — three 25-minute CTest
defaults, one per GUI check — before the per-test cap existed, so the three shell checks were already
hanging then. The golden comparison was a plausible red for `screenshot_check` alone and could not
explain `ui_test`, and goldens have been per-platform since `7da0fad`. Run 103 (`b4dbc76`) fails the
same way with the cap in place. The other jobs, including `sanitizers`, are green.

**Why the log said nothing.** Two faults in the harness, not in the shell:

- `ui_test` and `screenshot_check` print only their failures, so a check that hangs produces no
  output at all. CTest prints nothing from a test it has killed either, so even the checks that do
  print were invisible.
- The log the previous session added never reached an artifact: `ctest --test-dir build` is run from
  the workspace root, so `test.log` landed beside `build/`, while the upload step asked for
  `build/test.log` and only warned that it was missing.

**What changed.** The Windows Test step now runs `ctest -V`, so each check's output is streamed as
it runs; the same run is teed to `test.log` beside the step, which is the path the artifact uploads.
The per-test cap moved from 600 to 180 seconds in `CMakeLists.txt`, where the `TIMEOUT` property
outranks `ctest --timeout`: passing that flag while the property said 600 changed nothing, and the
first run of `844a387` still spent thirty minutes — twenty-two of them with two checks already
timed out — before that was noticed. `WB_TEST_TRACE=1`
(preferences are not needed for it) makes `ui_test` and `screenshot_check` print `ok - <what>` for
every check that completes, not only the failures. Both tests now set stdout unbuffered first thing,
so a process killed mid-check keeps the line that was already printed. Each test's last line is still
`all checks passed`, which distinguishes "stopped inside a check" from "finished and hung on the way
out".

**Verified here.** Build clean. All eleven checks pass under `DISPLAY=:1`, including both screenshot
runs. With `WB_TEST_TRACE=1` the two shell checks print their checks in order and end with
`all checks passed`; without it their output is unchanged (quiet on success). The workflow edit is
syntax-checked by reading it only.

**Limits.** Nothing here ran on Windows, and the cause of the hang is still unknown: this session
fixed the diagnostics, not the fault. The hang now points at `MainWindow` construction, one of the
checks in the middle of the shell tests, or Qt's teardown — the uploaded Windows screenshot set
(341 KB against 289 KB for the complete 1x set here) hints the renders finished, but that is an
inference from a compressed artifact size, not a measurement. Whether the two-fault theory above is
complete also depends on the next run: if `-V` shows the checks finishing, the fault is in teardown
and the next session should look there rather than at the window's construction.

## Session 300 — release polish, and the Windows check's screenshots

**Asked.** Six changes before a public release, and a Windows CI job that has been failing:
show Walk as selected like any other tool (and the same for anything outside the floating palette),
make the Joints card's width and depth easier to click, centre the icon in the About window, drop the
logo's white background everywhere the program uses it, show the repository address in About, and
offer a row of the main tools on a right-click in empty space.

**Why the bar looked unselected.** `AppStyle.cpp` styled `QToolBar QToolButton` for hover and
pressed but had no `:checked` rule, so the camera modes, Joint and Paint were checkable and correctly
checked while idle-looking: the only cue was the palette standing down. The bar now paints a checked
button with the palette's selected shade and accent ring.

**Joints fields.** The `mm` was the spin box's `suffix`, which lives inside the field's own line
edit, so a click on it did not put the caret in the number and it took width from the digits. The
unit is now a `QLabel` beside each field (`jointsUnit`), the fields take the spare column width, and
`updateFields` rewrites both labels with the project unit.

**About.** `QMessageBox::about` puts its icon at the left of the text. `MainWindow::about` is now a
small `QDialog`: the mark centred above the name and version, a one-line description, and
`https://github.com/GanPB/workbench-3d` as a clickable, selectable link. Spanish entries replace the
old single HTML sentence.

**The mark.** `docs/images/logo-mark.png` is cut from `logo.png`: alpha is the ink coverage
(`255 - luminance`, black ink), the figure is cropped with 12% margin, and it is 1024 square. The
window icon, the start-window tile and About use it, and the Linux hicolor set and
`resources/windows/workbench.ico` (16 to 256) were regenerated from it, so neither a title bar nor a
taskbar shows the white square any more. The site keeps the original artwork.

**Empty right-click.** `Viewport` emits `emptyContextMenuRequested` for a right-click with no
geometry, label, component edit or selection under it, and `MainWindow::showQuickToolsMenu` builds a
`QMenu` whose first entry is a `QWidgetAction` holding one row of eight icon buttons — Select, Line,
Rectangle, Circle, Push/Pull, Move, Tape Measure, Eraser — taken from the palette's own `QAction`s,
plus Paste when the clipboard holds a copy. The menu is `popup`ped, not `exec`ked, and deletes itself
on close. A right-click that cancels a tool or a camera mode sets `suppressContextMenu_`, so the
menu does not open over the canvas that cancel just cleared. Right-clicking geometry and a
right-click with a selection keep the existing menu.

**The Windows check.** The last green Windows run is `30f2d3c`. The next run, `38e3aa3`, failed in
its Test step, as has every run since; that push is the first to carry
`tests/screenshots/joint-labels.png` (`98c51ac`), which is the only golden and the only check whose
result depends on the exact font rasterisation — the window and start captures have no goldens. The
job logs need repository admin, so the failure could not be read directly. `screenshot_check` now
looks for `<name>-<platform>.png`: the Linux golden was renamed `joint-labels-linux.png`, which still
compares, and the Windows job writes its images and uploads them as `shell-screenshots-windows`
without a comparison, exactly as a first run does on a platform with no golden.

**The first tag run hung.** The v1.1.0 run built on Windows and then sat in its Test step for
25 minutes. `screenshot_check` opened the About window with `exec()` and closed it from a timer;
on the Windows runner the timer found no active modal window, returned, and nothing ever closed the
dialog. `MainWindow::about` and `showQuickToolsMenu` now sit on two builders that do not show what
they make, `createAboutDialog` and `createQuickToolsMenu`, and the checks render and drive those
instead of entering a modal loop or opening a popup. The tag was moved onto this fix, since no
release had been published from the hung run.

**Verified.** Build clean with no project warnings; all eleven checks pass under `DISPLAY=:1`;
`git diff --check` clean. `screenshot_check` reports `joint-labels mean difference 0.00, 0.00%`
against the renamed golden. `ui_test` builds the quick-tool row, finds its eight buttons, clicks
Line, and checks that the tool is armed and the button reads checked. `screenshot_check` now also
writes four more captures, and they were opened:
`main-window-walk.png` shows the Walk button on the bar in the selected shade with its accent ring,
with `Walking` in the status bar; `main-window-joints.png` shows `Width 12 mm` and `Depth 12 mm`
with the unit outside each field and the Joint button pressed; `about-window.png` shows the mark
centred over the version, the description and the GitHub link; `start-window.png` shows the mark
on its tile with no white square behind it.

**Limits.** The earlier Windows failures were not reproduced here: that diagnosis is from the run
history (first failure on the push that added the golden) and not from its log. The tag run then
hung in the same step for a reason the run did show — the modal About capture — so whether the
golden change alone would have passed that job is still unproven until a run gets past it. The renders above are offscreen `QWidget::grab`
captures, not a live window. The quick-tool row is covered only by `ui_test`, which checks its
buttons and behaviour, not how the popup paints: the popup itself is never opened by a check, and
`showQuickToolsMenu` is the one line that does so. The About window is rendered from its builder
and never shown. The mark is black line art on
transparency, so over a dark taskbar or dark title bar it is faint — that is the artwork with its
background taken away, not a tinted icon. The start tile keeps its own rounded surface behind the
mark, and the site keeps the original white-background artwork. Icon PNGs and the `.ico` were
regenerated with Pillow, outside the build.

## Session 299 — the palette and status readout show a camera mode

**Reported.** Walk worked, but the palette still showed a drawing tool selected, so the mode was not
obvious from the interface even though the Walk button was pressed.

**The palette.** `MainWindow::syncToolPaletteWithCameraMode` unchecks every palette tool while
Position Camera, Look Around or Walk is armed, and checks the current tool again when the mode ends.
It runs from `Viewport::cameraModeChanged`, which every start and end of a mode already emits, so
there is no second state to keep in step. The active tool itself is unchanged: it resumes when the
mode ends, and choosing a tool still ends the mode as before.

**The readout.** The permanent label at the right of the status bar now reads `Walking`, `Look
Around` or `Position Camera` while that mode is active, ahead of the component-edit and projection
modes it already named. It falls back to the previous text when the mode ends. `Walking` has a
Spanish entry (`Caminando`); the other two reuse their existing translations.

**Verified.** Build clean with no new warnings; all eleven checks pass under `DISPLAY=:1`;
`git diff --check` clean. `ui_test` starts from Select through the palette, enters Walk, checks that
Select is unchecked and the readout contains `Walking`, then leaves with Escape and checks that
Select is checked again and `Walking` is gone.

**Limits.** The overflow button still shows the icon of the last overflow tool while a camera mode is
armed; it is not a checked state, but it is the tool the list would open. Nothing was judged on a
display. The camera sequence (sessions 295–299) is committed together (session 300 came after).

## Session 298 — Walk stops at thin posts and low beams, and keeps its height

**Asked.** Take the followups left by the Walk session: give the walker a body that thin posts cannot
slip past, stop it under a low ceiling, and keep its height when orbit or zoom moves the eye.

**The body.** Each horizontal substep now sweeps a segment across the walk direction, 18 cm either
side of the centre at both the destination eye height and the waist probe height. A thin post or a
door jamb beside the path is caught by that sweep even when both forward probes miss it. The sweep
is a line, not a capsule: it finds a face whose plane the width crosses.

**The head.** A vertical probe runs from 2 cm above the destination eye to 15 cm above it. A beam
over the path is above both the forward eye ray and the waist probe, so without this probe the walk
passed under a ceiling that the eye would have hit. Alt skips it with the rest of the collision.

**The height.** `walkBy` now takes the walking height from the support under the eye at the start of
every horizontal step instead of trusting the value recorded when Walk was armed. An orbit or zoom
while Walk is armed therefore moves the eye and the next step keeps that new height; before, it
snapped back to the height Walk started with. Shift still sets a height explicitly and the next
step keeps it.

**Tooltips.** The three camera bar buttons now name their shortcut in their tooltip as well as in
the menu-style hover text the action already carried: `Position Camera (Ctrl+Shift+C)`, `Look
Around (Ctrl+Shift+L)` and `Walk (Ctrl+Shift+W)`, translated around the shortcut.

**Verified.** Build clean with no new warnings; all eleven checks pass under `DISPLAY=:1`;
`git diff --check` clean. `ui_test` adds a beam over the path (the walk stops at it), a thin post
beside the path (the body sweep stops at it), and an orbit before the next step (the eye height is
unchanged by the step). It also checks each camera button's tooltip contains its shortcut.

**Limits.** The body is one 36 cm line across the walk, so an obstacle resting exactly beyond that
line is outside the body, and there is still no lower-body collision below the waist probe. The
head probe covers 15 cm above the eye only; a beam just above that passes. There is no jump,
crouch, or slope steeper than the step limit still counts as a wall. Nothing was judged on a
display. The camera sequence (sessions 295–298) remains uncommitted.

## Session 297 — camera shortcuts, pressed buttons and Walk

**Asked.** Take the three followups from the command-bar camera work: shortcuts, an active pressed
state on the camera buttons, and the Walk tool with collision against the model.

**Shortcuts and state.** Position Camera, Look Around and Walk are now checkable actions with
**Ctrl+Shift+C**, **Ctrl+Shift+L** and **Ctrl+Shift+W**. Each button stays pressed while its mode is
armed and comes back up when the click, release, Escape, a right-click or another tool ends it.
Pressing the active button again puts its mode away. `Viewport::cameraModeChanged` is the single
signal behind that; `MainWindow` reads the three mode flags on it, so no button can drift out of
step. The shortcut keys are fixed rather than added to the rebindable tool-key list, because these
are view commands and not tools.

**Walk.** The third command-bar button is a persistent mode rather than a one-shot gesture.
`Camera::moveEyeTo` moves the eye and carries the target with it, so walking never changes the view
direction. `Viewport::beginWalk` records the eye's height above the support under it (the ground
when no face is there); `walkBy` turns first for a horizontal drag, then walks along the horizontal
view direction. Ctrl multiplies the distance by three, Shift moves the eye up or down and remembers
the new height, and Alt skips the collision probes. Forward movement is split into 12 cm substeps.
At each one the surface under the destination is sampled: a rise above 35 cm stops the walk, and the
eye is placed at the sampled support plus the walking height. Two probes guard the path at eye height
and at 40 cm above the destination support, so a wall above the eye and a waist-high wall are both
caught. The command-bar action uses Lucide's `PersonStanding` glyph.

**Kernel support.** `Mesh::firstFaceAlongSegment` returns the first face a segment crosses and the
fraction along it, with hits within a tolerance of the start ignored so a probe does not jam on the
surface it leaves. `Mesh::supportBelow` finds the highest face directly below a point, starting just
above it so a surface the eye rests on is included. Both use `pointWithinFace`, so openings are
handled and either side of a face counts.

**Verified.** Build clean with no new warnings; all eleven checks pass under `DISPLAY=:1`;
`git diff --check` clean. `kernel_test` covers a segment hitting a box wall midway, a segment above
or short of it missing, support below an elevated point and none beside the box, and the start
tolerance. `camera_test` checks that moving the eye keeps the view direction and distance. `ui_test`
checks the three shortcuts, the pressed state coming up on Escape and on a look-around release,
Walk staying armed after a drag, a 3 m walk into a wall stopping before it, Alt passing through the
same wall, Shift raising the eye with the next forward step keeping that height, and Ctrl covering
about three times the same drag. The command bar count is now ten entries, five of them checkable.

**Limits.** Nothing was judged on a display. Walk collision is a set of thin segment probes rather
than a body with width, so a thin post can slip between them; there is no head or ceiling probe, no
jump or crouch, and steep ground is treated as a wall when the rise is over the step limit. Orbit
or zoom during Walk leaves the stored eye height from the start, so a later step returns to it.
The whole camera sequence (sessions 295–297) remains uncommitted.

## Session 296 — the camera commands move to the command bar

**Asked.** Keep Position Camera and Look Around out of the View menu and put them on the top
command bar with Joint and Paint. Remove the duplicate Materials and Joints entries from View,
since the bar already carries those tools.

**The bar.** Both camera actions now follow Zoom Extents, before the Joint/Paint group, with their
own icons: Lucide's `Camera` and `Eye`, added to `LucideGlyph` beside the other command glyphs.
`MainWindow::refreshIcons` repaints them with the rest when the theme changes. They are still
one-shot view modes, so they are not checkable and do not join the tool group or the tool palette.

**The menu.** View no longer lists Position Camera, Look Around, Materials or Joints. The Materials
and Joints cards still open from the Paint and Joint tools on the bar and from the right-side rail,
and Properties and Groups & Components keep their View entries. `finishAct_` and `jointsAct_`
remain the panel actions; they are simply not repeated in the menu.

**Verified.** Build clean with no new warnings; all eleven checks pass under `DISPLAY=:1`;
`git diff --check` clean. `ui_test` now expects nine entries on the command bar, checks both camera
actions are among them, checks neither camera action nor the Materials/Joints actions appears in the
View menu, and still drives both camera modes through their bar actions. `language_test` passes
with the Spanish keys updated to the unmnemonic labels.

**Limits.** The two new glyphs were drawn by the icon code but not looked at on a display, and the
buttons still have no keyboard shortcuts. The camera work from session 295 remains uncommitted, now
with this placement change.

## Session 295 — Position Camera and Look Around (roadmap 18)

**Asked.** After the dimensions work, take the next navigation tools from roadmap item 18. Walk
was deferred: it needs a ground-following eye, a walk speed and collision against faces, none of
which exists yet.

**The camera.** `Camera::standAt(point)` puts the eye on a picked point and keeps the orbit target,
so the view stands there looking back at the same place. It refuses, leaving the camera untouched,
when the point is closer than the 8 mm distance floor, is not finite, or is within a degree of
straight above or below the target, where the pitch clamp and a `lookAt` with a parallel up vector
cannot hold the eye on the point. `Camera::lookAround(dx, dy)` turns the view with the eye fixed:
it captures the eye, changes yaw and pitch at the orbit rate (including the orbit inversion), then
puts the target back along the new direction at the same distance. The view height therefore does
not change during a turn.

**The modes.** Both are one-shot navigation modes in `Viewport`, not drawing tools. **View ->
Position Camera** arms a click that resolves the usual inference (with axis guides off) and calls
`standAt`; it ends on a successful placement, and a refused point keeps it armed with a prompt for
another. **View -> Look Around** arms a drag: the press starts a turn, the moves call
`lookAround`, and the release ends the mode and hands the cursor and keyboard back to the drawing
tool. Both set a camera cursor, show their prompt in the status line, use the existing snap marker,
and are cancelled by Escape or a right-click through the usual `resetToolActions` path. They do not
touch the document, the selection or the active tool, and they are not undo steps.

**Verified.** Build clean with no new warnings; all eleven checks pass under `DISPLAY=:1`;
`git diff --check` clean. `camera_test` adds `lookAroundTurnsFromTheEye` (the eye stays within 1e-9,
the distance is unchanged, the direction turns at the orbit rate, the inverted drag lands in the
same place, and a drag past the pole stays finite and still turns about the eye) and
`testPositionCameraStandsOnThePoint` (the eye lands exactly on the point, the target stays fixed,
the target remains centred, and the target itself or a point straight above it is refused without
moving the camera). `ui_test` finds the two View actions, checks Position Camera waits for its
click and Escape leaves the camera alone, drives a ground click and checks the target did not move,
and drives a look-around drag checking the eye stays put, the direction changes and release ends
the mode.

**Limits.** Walk is not built. Nothing was judged on a display and neither mode was driven by a
real mouse; the wiring is exercised only by `ui_test`'s synthetic events. Look Around is one drag
per menu choice rather than a persistent tool, Position Camera does not switch parallel views to
perspective, and a near-vertical placement is refused rather than supported. This work is
uncommitted.

## Session 294 — the tape measures again unless Ctrl asks for a dimension

**Reported.** The tape measure was confusing: a plain second click left the tool waiting to see
whether the next click placed a dimension, so measuring again from empty space created one.
Sessions 292 and 293 had made the dimension an automatic third state; that was the wrong entry
point, and the confusion was a design fault rather than a user error.

**Fix.** A plain second click now behaves exactly as it did before dimensions existed: it leaves
the guide and the reading and nothing pending, and the next click starts a new measurement. The
span is only held when **Ctrl** is down on that second click, so the intent is declared before the
extra click instead of being inferred from where the next one lands. From there the flow is
unchanged: move off the line for a preview, click to place the dimension, click back on the span
to measure again, Escape to keep just the guide. `TapeMeasureTool::setKeepDimension` is the
input; the viewport samples Ctrl on every tape press.

**Verified.** Build clean; all eleven checks pass under `DISPLAY=:1`; `git diff --check` clean.
`tools_test`'s `tapeMeasureLeavesAGuide` now also checks that a plain second click leaves no span
and returns to the "next start point" prompt; `tapeMeasurePlacesADimension` opts in with
`setKeepDimension(true)`, as does its level-view case. No new prompt strings were needed; both
dimension-placement prompts already exist in the Spanish table.

**Limits.** The Ctrl wiring lives in `Viewport::mousePressEvent` and was not driven by a real
mouse. A user who holds Ctrl for the first point but not the second gets no kept span, and the
status prompt does not mention Ctrl until the span is held.

## Session 293 — a placed dimension can be dragged

**Asked.** The dimensions feature left one gap: a mis-placed dimension had to be deleted and
measured again. This session added the edit pass the previous entry listed as a limit.

**The command.** `Document::setDimension(index, dimension)` replaces the anchors and lift as one
undo step. It refuses an unknown index, a span no longer than the weld tolerance, a non-finite
coordinate, and a dimension that would not change, so a drag that ends where it started leaves the
history alone.

**The drag.** `DimensionEditTool` (in `src/tools/tools.cpp`, Qt-free like every other tool) holds
which dimension and which part is being dragged — `Line`, `AnchorA` or `AnchorB` — and a
*candidate* dimension. It never writes the document while hovering: `hover` updates the candidate
and `commit` writes it once, on release, so the whole drag is one step and `cancel` leaves the
model untouched. A line drag reuses the tape measure's rule through two new shared helpers:
`dimensionCursor` resolves the cursor with inference, falling back to the camera-facing plane when
nothing is under it, and `liftAcrossSpan` takes only the part of the move across the span and
requires a few pixels of clearance, so the line cannot be dropped back onto what it measures. An
end drag only follows a real inference hit, so it cannot let go of the model; the lift is turned to
stay across the new span and scaled back to the clearance and side it had.

**In the window.** With Select active, a selected dimension draws three small square handles: at
both anchors and at the middle of its line. The anchors grab within 8 px and the whole dimension
line within 6 px, so the line can be pulled anywhere along its length. The press starts the drag
before box selection can, the move feeds the tool, and the release commits and restores the arrow
cursor. Escape or switching tools cancels through `resetToolActions`, and the drag counts as a
pending action so Escape abandons it before it touches the selection. While dragging, the paint
pass draws the candidate in place of the stored dimension, so the change is visible before it is
written.

**Verified.** Build clean with no new warnings; all eleven checks pass under `DISPLAY=:1`;
`git diff --check` clean. `tools_test`'s `dimensionsCanBeEdited` checks that the line grabs, a
move across the span changes the candidate to 2 m out while the anchors and span stay put, a hover
back on the span leaves the lift alone, the commit stores it and undo/redo each move it once; that
re-anchoring the far end grows the span, keeps the near end, leaves the lift perpendicular to the
new span at its old 2 m clearance, commits and undoes; that collapsing an end onto the other
changes nothing and does not commit; and that an unknown index or a missing part cannot be grabbed.

**Limits.** The handles and the 6–8 px grab budget are viewport code and were not driven by a real
mouse or judged on a display. Only a selected dimension can be dragged: the first click selects it,
the second drags. There is no typed offset, no snap of the dimension line itself to other geometry
(it is perpendicular by construction), and no multi-dimension drag. Dragging an end onto geometry
behind a face follows inference, which does not check occlusion for this pass.

## Session 292 — dimensions kept as model entities (roadmap 8)

**Asked.** Take roadmap item 8: the tape measure kept its reading only in the status line, so the
measurement disappeared as soon as the next action started.

**The entity.** `Dimension` lives in `src/kernel/types.h` beside `Segment` and `PointMarker`: two
anchors, `a` and `b`, plus an `offset` vector that is added to both. The dimension line runs from
`a + offset` to `b + offset`, with an extension line from each anchor to it; storing the lift as a
vector keeps the line parallel to the span in any plane without storing that plane. `Document`
keeps `dimensions_` beside guides, texts and points: `addDimension` refuses a span no longer than
the weld tolerance, `eraseDimension` is one undo step, the list is in the snapshot and in
`bounds`, and `Selection::dimensions` / `SelectionIds::dimensions` let one be picked and deleted
through the same paths labels and guides use.

**Creating one.** The tape measure holds the measured span after its second click. Moving the
cursor off the line lifts a preview of the dimension line; only the part of the move across the
span counts, so it stays parallel however far along the span the cursor is. Where nothing is under
the cursor (a level view with no ground) the lift is taken in the plane facing the camera, so a
dimension can still be placed. A click places the dimension when the lift is more than four screen
pixels, and a click back on the span starts the next measurement instead of being swallowed by the
pending one. Escape after the second click keeps the guide and drops the pending dimension. Both
prompts are translated, as is the changed typed-input message and the Select prompt that now
names dimensions.

**Drawing it.** The viewport's QPainter label pass draws the extension lines, the dimension line
with an oblique tick at each end, and the value in the same rounded box as a guide's length,
rotated to follow the line. The value is formatted at draw time with
`wb::formatLength(dimension.length(), unit)`, so changing the project unit reformats every
annotation and moves nothing. A selected dimension takes the selection blue; the eraser hovers and
marks one in crimson.

**Picking and deleting.** `wb::pickDimension` (in `infer`) measures the cursor against the three
drawn segments; the viewport tries it after a text label and before geometry, so a click on the
line or its value selects the annotation rather than the face behind it. Select plus Delete and
the Eraser both remove it as one step; the Properties panel names it in the selection summary and
reads out its length when it is selected alone.

**In the file.** Format **version 14**: `dimension <ax> <ay> <az> <bx> <by> <bz> <ox> <oy> <oz>`,
refused below version 14 like every other versioned entry. `PROJECT_GUIDE` 7.11 and `USER_GUIDE`'s
tape section describe it; roadmap item 8 is gone.

**Verified.** Build clean with no new warnings; all eleven checks pass under `DISPLAY=:1`.
`io_test`'s round trip carries a dimension and checks its anchors, lift and length.
`tools_test`'s `tapeMeasurePlacesADimension` checks the span is held, a cursor on the line places
nothing, the lift is perpendicular (and one metre at the test cursor), the click stores it with a
2 m length, the same length reads as "2000 mm" and differently in inches while the anchors stay
put, undo/redo, selection and Delete, the eraser, that a click on the span starts a new measurement, and
that a level view with no ground still gives the lift a plane.

**Limits.** A placed dimension cannot be moved, re-offset or re-anchored yet: there is no grip and
no command for it, so a wrong placement is deleted and remeasured. Its anchors are fixed world
points, so moving the geometry it measures does not stretch the dimension — that needs anchors on
stable entity ids and is a later item. Dimensions are drawn over the model rather than depth-tested
like guides, so one behind a solid is still visible. Box selection does not catch them, and nothing
was judged on a display; the checks are geometric and headless.

## Session 291 — the grain row checked, and the joint work committed

**Asked.** Commit the session, and check a report that the Materials card's Grain option stays on Auto.

**Checked.** The row is driven by `Document::grainForFace` for each selected grouped face, mapped back
to one of the four choices, and the shell writes the chosen axis to every group or component the
selection touches. `ui_test` now also checks that choosing Along Y still reads Along Y after the card
is refreshed from the document, and that Auto still clears it. The component path and a material change
in between were probed too. No path was found that resets the row to Auto while the selection stays on
a grouped face: the plain card, a visible card and a component all keep the chosen axis.

**Not reproduced.** A synthetic mouse click on the combo's popup list moves the list's current row but
does not commit the combo. The same synthetic click fails for an ordinary `QComboBox` with no
application code, so that probe does not evidence a UI fault. The real popup was not driven on a
display.

**Committed.** The session 290 joint fixes and their regression tests, plus the grain-row checks above.
Build clean; all eleven checks pass with `DISPLAY=:1`; `git diff --check` clean.

## Session 290 — joints on a Ctrl-extruded volume, including at its open rim

**Reported.** A 40 x 40 x 1000 mm board, a line splitting one side into a 40 x 40 mm square, that
square pushed out with Ctrl into an L foot; the dado preset on the new section was refused with
"Joint: refused - the new faces could not be joined to the board". The same sequence without Ctrl
worked.

**Cause.** A Ctrl push stands a separate volume on the face, built on a private copy of the face's
rim, so the volume's base edges lie exactly on the board's edges without being welded to them. The
foot's wall faces therefore carry an unwelded rim. At the middle of a 40 x 40 wall the nearest-edge
rule hit a four-way tie and picked that rim, so the through dado's footprint ran to it. Splitting
the face along that footprint first failed in `Mesh::splitFaceByPolygon`: rebuilding the kept cells
welded their boundary points by position, which handed the foot's rim the board's coincident
vertices, and a cell then claimed an edge the board's face already owned. `cutJoint` reported the
failure as `RebuildFailed`. The same rim stopped the presets that reach it: `Mesh::extrudeFaceOpen`
required every footprint boundary to have a neighbouring face, so a rabbet or half lap (which span
the whole reference edge), a dado hovered near the rim (whose width clamps against it) and a cut
covering the whole face were refused as well.

**Fix.** Three parts:

- `splitFaceByPolygon` now keeps the identity of the face's own boundary vertices through the split,
  reusing them for the rebuilt cells and welding only points that are new to the face. Splitting a
detached volume's wall no longer re-welds it to the face below.
- `JointTool::footprint` prefers a reference edge whose near and far boundaries both have a
  neighbouring face when the hovered face has an open edge. On the foot's wall this moves the dado
  off the unwelded rim and onto the two edges stitched to the foot's other walls. A closed face has
  no open edge, so the nearest-edge behaviour there is unchanged; a lone sheet with no stitched pair
  still falls back to the nearest edge as before.
- `Mesh::extrudeFaceOpen` now treats an edge with no neighbouring face as an open side of the cut:
  no wall stands on it and there is no neighbour face to trim. Its floor edge stays open, matching
  the volume's existing open base. The cut still needs at least one standing wall, so a joint that
  covers the whole face is refused instead of replacing the face with a shell.

**Verified.** Build clean, `git diff --check` clean. All eleven checks pass with `DISPLAY=:1`.
New `tools_test` cases:

- `jointCutsADadoOnACtrlExtrudedFoot` builds the reported sequence (twelve faces), then for each of
  the foot's four side faces rebuilds the scene, hovers the face middle, checks the dado previews,
  cuts it, validates the mesh and checks the removed volume is 40 x 12 x 8 mm.
- `jointsOnACtrlExtrudedFootOpenAtTheRim` covers a rabbet (40 x 12 x 12 mm), a half lap
  (40 x 20 x 25 mm), a dado hovered 2 mm from the rim (40 x 12 x 8 mm), a second volume stacked on
  the first, and full-width dado and rabbet requests that must refuse and leave the model
  untouched.

An audit of every preset on every wall and cap of a single and a stacked volume found these were
the remaining failures; before the changes the rabbet, half lap, near-rim dado and stacked cases
all refused.

**Limits.** A joint sized to cover the whole face is still refused ("the cut cannot open along that
edge"): with no wall left there is nothing to stitch, and moving the face is Push/Pull's job rather
than a joint. The far boundary for the reference-edge preference is found with a ray from the
edge's middle, exact for the rectangular walls here but a heuristic on a strongly concave face. A
reference edge turned deliberately onto the unwelded rim with the arrow keys is still obeyed and
can still refuse. A volume stacked on another has an open base, so its signed volume is not the
volume it encloses; the stacked checks cover the cut and mesh validity, not a removed-volume
figure. Nothing was judged on a display; the checks are geometric.

**Where.** `src/kernel/mesh.cpp` (`splitFaceByPolygon`, `extrudeFaceOpen`), `src/tools/tools.cpp`
(`JointTool::footprint`), `tests/tools_test.cpp`.

## Session 289 — the box preview shaded, three numbers after the commit, and a look at it

**Asked.** The three follow-ups from session 288: shade the box preview so it reads as a volume,
accept the three numbers on a rectangle that is already committed, and look at the preview on a real
window rather than only through the tool's own output.

**What landed.**

- **Shaded preview.** `RectangleTool::previewSize(w, d, h)` now also fills `previewFaces()` with the
  four walls and the top as ten triangles, and the viewport draws them through the overlay fill pass
  at 0.30 alpha, so the face the box is standing on shows through instead of being hidden. The
  overlay vertex format gained an alpha channel for this (`Overlay.h`, both VAOs in `MeshRenderer`,
  the viewport's own `appendLine`, and `render_smoke`): five places packed 6 floats, they now pack 7.
- **Three numbers after the commit.** `applySize(w, d, h)` no longer needs a pending corner. With a
  rectangle just committed it undoes that step, draws the box, and leaves one undo step in its
  place — the same trick `resizeLast` uses — and puts the rectangle back through `redo()` if the
  push is refused. The measurements box no longer refuses a third value without a corner, and the
  Spanish sentence that said so is gone.
- **Looked at.** `render_smoke` now renders the preview itself (the tool's own lines and facets,
  through the real overlay pass) over a plate, saves `build/render_box_preview.png`, and checks the
  result: 23,198 pixels changed, the plate under the fill goes 199/201/205 to 207/174/150 (red up,
  blue kept, so the fill is translucent) and the shaded top is warm. The frame was opened, not only
  sampled: the box stands on the plate as a translucent amber volume with the plate's grey visible
  through the walls and the twelve edges reading cleanly against the grid.

**Verified.** Build clean. All eleven checks pass with `DISPLAY=:1`. The box test also checks the
shaded triangles (30 points) and the late path end to end: a rectangle committed by its two clicks,
then `2,2,1` typed, gives six faces, volume 4, a valid mesh, and one undo that removes it.

**The live window was not captured.** The app was started on `:1` (Qt had picked the Wayland plugin
and mapped nothing; `QT_QPA_PLATFORM=xcb` fixed that), and its window really is there — `Workbench 3D`,
980x480 at 183,104, `IsViewable`. But every screen grab of that display is black, and `XGetImage` on
the window fails with `BadMatch`, so the drawable is not readable from outside: a real window on this
headless display, seen through neither `ffmpeg -f x11grab` nor X11. So the shading was judged from
the offscreen render above, which goes through the same code, and not from a photograph of the app.

**Where.** `src/tools/tools.{h,cpp}`, `src/render/Viewport.cpp`, `src/render/Overlay.h`,
`src/render/MeshRenderer.cpp`, `src/ui/SpanishText.cpp`, `tests/{tools_test,render_smoke}.cpp`,
`docs/USER_GUIDE.md`.

## Session 288 — a typed box, a push stopped at another solid, and the crossing measured

**Asked.** The typed three-number rectangle (roadmap 17) and the cases flagged in the previous
session's review: a rectangle drawn past a face's edge (item 5) and a push driven through a separate
solid (item 14).

**What landed.**

- **Typed box.** `40,20,100` on a rectangle being dragged draws the face and pushes it as one undo
  step (`Document::addFaceAndExtrude`, `RectangleTool::applySize(w, d, h)`). The third number is the
  height along the plane normal; negative goes the other side. The face is found by the polygon's
  middle among the faces the add created, so a rectangle drawn inside a face still picks its own
  face out of the ring around it. A refused push restores the snapshot and keeps the corner, so a
  box is never half-built and the prompt carries Push/Pull's own refusal sentence. The box is
  previewed while the third number is still being typed: `RectangleTool::previewSize(w, d, h)`
  returns the footprint, the lifted outline and the four corners joining them, and
  `Viewport::previewMeasurement` feeds it the same three values the commit path uses. A rectangle's
  third value may carry a sign in the measurements box (the first two may not), so `40,20,-100`
  previews and builds on the other side of the face.
- **Push through another solid.** `Mesh::sweepsThroughAnotherSolid` runs before every push. Faces are
  grouped into solids by shared edges; only a closed surface counts as a solid, so a lone face or an
  open sheet is not protected. Each wall edge is intersected with every face of another solid and a
  hit strictly between the ends is a crossing; contact at either end stays legal, which keeps
  session 248's landing behaviour. New `PushPullRefusal::SweepsThroughAnotherSolid` with its own
  status sentence, a joint sentence and Spanish entries.
- **Item 5 measured, not landed.** The flap was built: keep the overhang cell and give it unwelded
  vertices. It does create the overhang, but the drawn rectangle becomes two faces (the part on the
  solid and the flap) and the flap is an open sheet against the solid, so the box reports four free
  half-edges. That is worse than the honest refusal that is there now, so the change was reverted
  and `ROADMAP.md` item 5 records the measurement and the two trades it needs first.

**Verified.** Build clean, `git diff --check` clean. All eleven checks pass with `DISPLAY=:1`
(`xvfb-run` is not installed here). New checks: `tools_test` `typedRectangleMakesABox` (six faces,
volume 3, one undo, negative height, a box standing on a plate) and
`pushThroughAnotherSolidIsRefused` (refusal with the named reason, unchanged face count, a push into
the gap allowed). The box test also checks the live preview: 24 points, exactly twelve of them at
the typed height, and no geometry committed before Enter. The guard costs about 30 ms of the 1,020-face push in `perf_test` (was ~1 ms, the
new ceiling is 3000 ms), which is the price of the solid grouping on every push.

**Limits.** The height only applies while a corner is pending; two numbers still resize the last
rectangle and three cannot resize it into a box (that would be two undo steps). A box drawn on an
existing face leaves the plate open under it — the step rule's behaviour, unchanged. The guard
misses a solid wholly inside the swept volume (no edge crosses a wall), and it does not look at
truly concurrent geometry.

**Where.** `src/model/document.{h,cpp}`, `src/kernel/mesh.{h,cpp}`, `src/tools/tools.{h,cpp}`,
`src/render/Viewport.cpp`, `src/ui/SpanishText.cpp`, `tests/tools_test.cpp`, `docs/USER_GUIDE.md`,
`docs/ROADMAP.md`.

## Session 287 — a stored grain direction, and a look at the wood

**Asked.** The two follow-ups from session 286: build roadmap item 19 (a grain direction per object
instead of guessing from the shape) and look at the wood finishes rather than only measuring them.

**What landed.**

- `Group` (and so `Component`) carries `Vec3 grain`. Zero means "work it out from the shape".
  `Document::setGroupGrain` / `setComponentGrain` store a normalised direction as one undo step (the
  snapshot already held the collections), `grainForFace` reads it back, and `faceGrainAxes` gives
  the renderer one entry per face.
- `triangulate(mesh, faceGrain)` takes that table. A stored axis wins over the longest-axis guess
  and over the cube's per-face in-plane fallback, so the faces across it read as cut ends and the
  rest as long grain. Callers that have a document pass it: `Viewport::rebuildModel`, the STL/OBJ
  export and the project thumbnails.
- The Materials card has a **Grain** row: **Auto**, **Along X**, **Along Y**, **Along Z**. It is
  enabled only while the selected faces are in a group or component, and it writes to every
  collection the selection touches as one step. Spanish entries added.
- Format version **13**: `grain <x> <y> <z>` on the line after the `group`/`component` it belongs to,
  so the entry means "the object just written" and the free-form name needs no escaping. Older files
  have no such line and keep the shape-guessed grain.

**Verified.** Build clean. All eleven checks pass on this machine's display (`DISPLAY=:1`; `xvfb-run`
is not installed here, so `ctest` was run with that display, and every headless check passes
unchanged). New checks: `kernel_test` (a stored axis reaches every face and exactly the two faces
across it read as cut ends), `io_test` (round trip, normalisation, per-face table after load, undo),
`ui_test` (the row is disabled without a group, an axis choice stores the direction on the group,
Auto clears it) and `render_smoke` (the same cube with the grain turned across it moves 40,010 px
against the frame before it, so the direction really reaches the shader).

**Looked at.** The offscreen frames were opened, not only sampled: `build/render_wood_cube.png`
shows long grain on all three visible faces of the oak cube with no arbitrary rings, and
`build/render_plank.png` shows the grain running the plank's length with cathedral figure at the cut.
With a stored X axis (`build/render_wood_cube_turned.png`) the cube's right face becomes end grain
with rings closing on a pith while the other two keep long grain, which is the behaviour the row is
for.

**Limits.** The card offers the three world axes only; a diagonal direction in a hand-edited file
reads as Auto and Auto clears it. The direction lives on the collection, so faces that are not
grouped still use the guess. A per-face override is roadmap item 20. The wood was judged from
renders, not in a live window, and the panel's own layout was not seen on screen (only its existence
and behaviour are checked).

**Where.** `src/model/document.{h,cpp}`, `src/kernel/triangulate.{h,cpp}`, `src/io/document_io.cpp`,
`src/io/export_mesh.cpp`, `src/ui/FinishPanel.{h,cpp}`, `src/ui/MainWindow.cpp`,
`src/render/Viewport.cpp`, `src/ui/ProjectLibrary.cpp`, `src/ui/SpanishText.cpp`, the four tests
above, `docs/USER_GUIDE.md`, `docs/PROJECT_GUIDE.md`, `docs/ROADMAP.md`.

## Session 286 — wood grain stops guessing on pieces with no long axis

**Reported.** Painted wood showed tree rings on what looked like side faces; on some pieces a face
that should be long grain read as a cut end.

**Cause.** The shader has both branches already, but the grain axis is inferred from the connected
solid's longest axis (`finishSpaces`). End grain was any face within about 49 degrees of that axis.
On a cube or short block the chosen axis is arbitrary, so two side faces became cut ends, and a
chamfer could be sent to the end-grain branch as well.

**Fix.** A solid now needs a clear long axis (`maxSpan > 1.35 * midSpan`) before end grain is used.
On a cube, short block or near-square panel, each face gets a grain direction in its own plane
(chosen from the longer in-plane side of the solid), so every face reads as long grain and no face
is treated as a cut end. The shader's end-grain angle tightened from `0.65` to `0.85` (about 32
degrees), so slanted faces stay long grain rather than turning into rings.

**Ideas recorded.** Roadmap item 19 is the real fix for joined work: an explicit grain direction per
group/component (and later per face), stored in the document, rather than guessing from geometry.
The user guide now says what the guess does and where it stops.

**Where.** `src/kernel/triangulate.cpp` (`finishSpaces`), `src/render/MeshRenderer.cpp` (shader
threshold), `tests/kernel_test.cpp` (the cube case in `testFinishScaleFollowsTheObject`),
`docs/USER_GUIDE.md`, `docs/ROADMAP.md`.

**Verified.** Build clean. `kernel_test` passes, including the new cube check that every face's
finish axis lies in its own plane. `render_smoke` passes; the wood cube frame still has figure
(luminance 61..146) rather than a flat tone, and the plank checks still pass. The full suite was
rerun below.

**Limits.** Nothing was viewed on a display, so "looks like wood" is still measured, not judged.
Joined solids still share one grain axis, which is why item 19 exists. The new per-face fallback
trades exact ring continuity across a cube's edges for the absence of arbitrary end grain.

## Session 285 — side-panel key, fillet occlusion, units, edge lengths and inverted gestures

**Asked.** Five changes plus two ideas: a key for the right-hand panels; stop the fillet preview
drawing through a face with X-ray off; check the measurement units; show an edge's length under
`On Edge` in Select; independently invert orbit, pan and zoom (all off by default). The typed
`width,depth,height` rectangle and SketchUp's Dimensions / Position Camera / Look Around / Walk were
ideas to judge, not to build now.

**Side-panel key.** `View -> Side Panels` (**Ctrl+Shift+P**) hides whichever card is open and, pressed
again, reopens that same card. It remembers the last card hidden this way; with none open it opens
Properties. The individual cards and their rail buttons are unchanged. `ui_test` opens Materials,
hides it with the key, reopens it and checks the same card comes back.

**The fillet preview no longer draws through the model.** Tool previews normally skip depth testing
so a rubber band never hides; the fillet's strip lies on the surface it rounds, so with X-ray off it
was drawn straight through the neighbouring face. `MeshRenderer::setOverlayDepthTest` now lets one
overlay pass be depth-tested, and the viewport turns it on only for `ToolKind::Fillet` while X-ray is
off. Other previews and the fillet with X-ray on are unchanged.

**Units.** `units_test` still passes every parse, format, area and round-trip check. The one gap was
that the bottom-bar unit was not remembered: it reset to millimetres on every start even though
everything else in the bar is a preference. `MainWindow` now reads `ui/unit` at start, applies it
once the unit list exists, and writes it both when the combo changes and in `savePreferences`.
`onUnitsChanged` also guards the measurements box, which is built after the unit list. Geometry is
still metres; switching units still changes only input and readouts.

**Edge length under the snap name.** While Select rests on an edge, the `On Edge` cursor label now
has the edge's length in the project unit below it. It appears only for `SnapKind::OnEdge` over an
edge the select tool picked; endpoints, midpoints, faces and other snaps get no second line.

**Inverted gestures.** Preferences -> Camera -> Direction has three independent switches for orbit,
pan and zoom. `Camera` reverses the gesture inside `orbit`, `pan` and `zoom`, so every caller —
middle-drag, Shift-middle-drag, the wheel and touchpad swipes — follows one setting. All default
off. `camera_test` checks each inversion against the opposite un-inverted gesture, and `ui_test`
checks the switches exist, start off and are returned independently.

**Ideas recorded, not built.** `docs/ROADMAP.md` item 17 assesses `40,20,100` as a rectangle shortcut
that commits the existing face plus push/pull in one undo step, with the direction and the
no-CSG limits written down. Item 18 records SketchUp's Dimensions (already roadmap 8), Position
Camera, Look Around and Walk with their fit and order; Scenes stay out of scope.

**Where.** `src/render/MeshRenderer.{h,cpp}`, `src/render/Viewport.cpp`, `src/render/Camera.{h,cpp}`,
`src/ui/MainWindow.{h,cpp}`, `src/ui/PreferencesDialog.{h,cpp}`, `src/ui/SpanishText.cpp`,
`tests/camera_test.cpp`, `tests/ui_test.cpp`, `docs/USER_GUIDE.md`, `docs/ROADMAP.md`.

**Verified.** Build clean, no project warnings. Full suite under `xvfb-run` **11/11** (`render_smoke`,
`camera_test`, `kernel_test`, `tools_test`, `io_test`, `language_test`, `units_test`, `perf_test`,
`ui_test`, `screenshot_check`, `screenshot_check_2x`). The suite was rerun after the last source and
test edits.

**Limits.** The fillet preview's occlusion and the new edge-length label are QPainter/GL overlay
drawings that were not looked at on a display; their geometry is unchanged and the depth-test switch
is only compiled and run through the existing render checks. Unit *persistence* is exercised only
by construction and the preferences code, not by a test that restarts the shell. The invert switches
were not driven by a real mouse or touchpad. Nothing was committed.

## Session 283 — return to the fixed tool count

**Reported:** the responsive palette still showed only one tool in Hyprland, including fullscreen.

**Reverted the responsive sizing and resize-handling changes.** The palette is back to the committed
layout from `4a8d91b`: eight fixed tools, an active-tool slot for overflow tools, and the neighboring
scrollable panel with labeled buttons. This is the version the user said was good enough.

**Verified:** restored to the committed files; `git diff --check` clean. Tests not run.

## Session 284 — preserve the start window's fullscreen size

**Reported:** after fullscreening the small startup window, part of it remained clipped until a
project-list action caused it to lay out again.

**Deferred the recent-card reflow until resize events settle.** Entering fullscreen changes the
recent-list viewport more than once; the first event could use stale dimensions. The card grid now
reflows on the next event-loop turn and after a window-state change. Its content-based height fitting
also leaves maximized and fullscreen geometry alone.

**Where.** `src/ui/StartWindow.cpp`.

**Verified:** build clean; `ui_test` passes; `git diff --check` clean. Fullscreen behavior was not
visually checked on Hyprland.

## Session 281 — keep Joint and Paint on the command bar

**Asked:** undo the move of the floating tool palette to the top bar, with Joint and Paint remaining
on the bar.

**Restored the split layout.** The floating palette is back with the other sixteen tools, using its
previous grid layout, theme styling, translucency and resize positioning. Joint and Paint stay beside
the file and history commands. The Joint and Materials cards still clear their visible choices when
their tools stop running, and the UI check now asserts this placement.

**Where.** `src/ui/MainWindow.{h,cpp}`, `tests/ui_test.cpp`.

**Verified:** build clean; `ctest -E render_smoke` **10/10**; `git diff --check` clean. The full
suite's `render_smoke` could not create a GL context in this headless environment (`xvfb-run` is not
installed). The toolbar restoration was committed at the user's direction despite that limitation
(`9a7a151`).

## Session 282 — show overflow tools in a neighboring palette

**Asked:** keep a single column, browse the remaining tools from a down arrow, keep the active tool
visible even when it is outside the main set, and show names alongside icons in the expanded palette.

**Kept eight everyday tools in the main column.** Its ninth slot follows the active tool when it is
outside that set. The down arrow opens a neighboring rounded palette with icon-and-name buttons in a
scroll area. The palette now has a title, close control, clearer row spacing and a selected-tool state.
Selecting a tool closes it. Joint and Paint remain on the command bar. The user guide and UI check
describe and assert the layout.

**Where.** `src/ui/MainWindow.{h,cpp}`, `src/ui/SpanishText.cpp`, `tests/ui_test.cpp`,
`docs/USER_GUIDE.md`.

**Verified:** build clean; `git diff --check` clean; tests and screenshot review not run.

## Session 280 — groups and components share one set of names

**Asked:** the user should not be able to name a group or a component with a name already in use, which
was not certain to hold.

**It did not hold for groups.** Components already went through `uniqueComponentName`, but `createGroup`
and `renameGroup` stored the name as given, so two groups could read the same, and a group could carry a
component's name in the list where both are shown. `uniqueCollectionName` now checks both lists ignoring
case and per-entry ids, and all four of `createGroup`, `renameGroup`, `createComponent` and
`renameComponent` go through it. A duplicate takes the next free " 2", " 3" ... suffix, as components
already did.

**Where.** `src/model/document.{h,cpp}`, `tests/tools_test.cpp` (`groupNamesAreUnique`).

**Verified:** build clean, no project warnings; `ctest` **11/11**; `git diff --check` clean. The new test
makes a group "Walls" and a second group "walls", which gets "walls 2"; then a component "Walls", which
gets "Walls 3"; then renames the component to "frame" while a group is "Frame", which gets "frame 2".

**Limits:** the rename dialog still accepts whatever is typed and the stored name is the suffixed one, so
the user learns of the change only from the list row. Saved files from an older version are loaded through
the same calls, so a document that already held duplicates comes back suffixed.

## Session 279 — the tools move onto the bar, and the cards let go when their tool does

**Asked:** two changes to the window. The floating tool card should become part of the bar that holds
save, undo and zoom — the Joint and Paint icons included — and a side card whose tool is no longer
running must stop showing one of its options as chosen.

**One bar.** The floating card is gone. `createToolActions` adds every tool to the main bar after the
commands, with separators where the work changes (select and erase, draw, modify, measure, then the
tools with a card of their own), and the buttons keep `NoFocus` so the tool keys and the measurements
box still work after a click. `layoutToolPalette` and its geometry constants went with the card; the
viewport's resize filter, which the palette builder used to install for the side cards, moved to
`createToolActions`.

**Cards let go.** `JointsPanel::clearPreset` and `FinishPanel::clearActiveMaterial` uncheck their group
with exclusivity off, since an exclusive group will not uncheck its last button. `activateTool` calls
them for every tool that is not Joint or Paint, and re-checks the remembered choice when the tool comes
back, so a preset or swatch still arms the tool it did before.

**Where.** `src/ui/MainWindow.{h,cpp}`, `src/ui/JointsPanel.{h,cpp}`, `src/ui/FinishPanel.{h,cpp}`,
`tests/ui_test.cpp`, `docs/USER_GUIDE.md`, `docs/PROJECT_GUIDE.md`.

**Verified:** build clean, no project warnings; `ctest` **11/11**; `git diff --check` clean. `ui_test`
now counts the bar's entries (five commands, eighteen tools, each with an icon) and checks that the
Joints card shows exactly one preset while Joint runs and none after Select, the same for the Materials
card and Paint; a negative run with the two `clear` calls removed failed both of those checks. The main
window was looked at in `screenshot_check`'s render: one row of icons that fits the default 1280 px
window, with the side cards back at the right edge.

**Limits:** nothing ran on a display, so the bar's hover and pressed states are untested. A narrow
window folds the tail of the bar into its overflow menu rather than into a second row. The vertical
seam in the screenshot render is older than this change: the same split appears when the previous
commit is rendered.

## Session 278 — Move drags the object, and Escape puts it back

**Asked:** the change proposed at the end of the last session. Instead of a ghost outline at the target
with the object left in place, the Move tool carries the real geometry with the cursor, and Escape
returns it to where it started.

**The drag takes hold of the model.** `Document` grew a transient move — `beginMove`, `updateMove`,
`endMove`, `cancelMove`. The snapshot is taken once, when the drag starts; each update applies only the
step since the last one, so following the cursor costs the move itself and nothing else; `endMove`
records that one snapshot, so a whole drag is one undo step; `cancelMove` puts the state back. The
restore that `undo` and `redo` had inlined is now `applyState`, shared by all three.

**Move.** The base click takes hold (`MoveTool::beginDrag`); `updatePreview` moves the geometry and
leaves the wireframe at the starting position; `activate` — which Escape and a tool change both reach —
abandons the drag, so the geometry snaps back; the commit click closes the drag as one step. A typed
distance is measured from the base and lands the object exactly there, replacing whatever the cursor
showed. Alt mid-drag gives the model back where it started and swaps to the ghost copy.

**Inference reads the model as the drag began.** Travelling under the pointer, the object hid the face it
was being put onto and lost the plane it slid along. The first attempt — excluding the moving faces from
inference — broke a face dragged inside its own plane, so it was reverted: `MoveTool` keeps a copy of the
mesh from the base click and hands that to inference while the drag runs.

**Viewport.** Hovering can now change the model, so `Viewport::hoverTool` rebuilds the vertex buffers when
`document_.revision()` has moved since the last build (`renderedRevision_`).

**Where.** `src/model/document.{h,cpp}`, `src/tools/tools.{h,cpp}`, `src/render/Viewport.{h,cpp}`,
`tests/tools_test.cpp` (`aMoveDragsTheObjectWithTheCursor`; the two typed-distance checks re-measured
from the base, which is what the measurements box reports).

**Verified:** build clean, no project warnings; `ctest` **11/11**; `git diff --check` clean. The new test
drags a block's top face across three hovers and checks it travels, abandons the drag and checks the face
is back, commits and checks one undo returns the whole drag, then presses Alt mid-drag and checks the
source is back with a ghost left in its place.

**Limits:** nothing was checked on a display; the drag has no pixel check. A copy's ghost is still a
wireframe, not a translucent face. Each mouse move during a live drag rebuilds the whole model's vertex
buffers — fine at sketch scale, the cost to watch on a large model. Rotate and Scale still leave the
geometry in place while previewing.

## Session 277 — a joint beside a pocket widens it, and the preview seen on screen

**Asked:** the three follow-ups from session 276: roadmap 16, a golden for the placement labels, and a
look at the joint's drawing on a display.

**Roadmap 16 landed, as a widening rather than a new cut.** A joint butted against an existing
pocket's wall was refused because the footprint asks for a wall in that wall's own plane. The same
material comes away without pushing anything: when the joint is exactly as deep as the pocket it
touches, and that wall is a square drop off the joint's face, the wall's four corners are **moved**
inward by the footprint's width. Its floor grows with the bottom edge, the face above shrinks with the
 top edge, and the end faces stretch, so no face is rebuilt. `widenPocketAt` (a helper in
`document.cpp`) checks all of that itself — quad wall, matching top edge, equal drops of the joint's
depth, drop square to the face, move square to the wall — and works on a copy, so a shape it does not
recognise is left refused exactly as before. `Document::cutJoint` tries it after any failed push.

**The depth preview was wrong on screen.** Rendered and looked at (`build/render_joint_preview.png`),
the walls and floor were solid amber lines drawn through the board, which read as a cut that was
already there — a staircase of geometry on the board's side. They are now **dashed**, so the part
inside the material reads as a projection; the mouth on the face stays solid. `render_smoke` checks
the result in pixels: mouth coverage **1.00**, wall coverage **0.81**, and the wall must stay below
0.9 x the mouth so a solid wall fails.

**The labels have a golden.** `screenshot_check` now paints the four readouts on their own (the
viewport is never shown, so the window screenshots never contain them) and saves `joint-labels`;
`tests/screenshots/joint-labels.png` is the first golden committed, and a rerun compares it at a mean
difference of 0.00. The image was looked at: boxes upright-by-flip along their gap, dotted leaders,
readings in millimetres.

**Where.** `src/model/document.cpp` (`widenPocketAt`, `cutJoint`), `src/render/Viewport.cpp` (dashed
depth), `tests/tools_test.cpp` (`aRabbetBesideAnotherWidensThePocket`), `tests/render_smoke.cpp`,
`tests/screenshot_check.cpp`, `tests/screenshots/joint-labels.png`, `docs/USER_GUIDE.md`,
`docs/ROADMAP.md` (item 16 removed).

**Verified:** build clean, no project warnings; `ctest` **11/11**; `git diff --check` clean. The new
test cuts one rabbet (12 x 8 mm along the 2 m edge), then a second butted against its wall: the second
is accepted, removes the same volume, and `validate` stays clean. Two aims had to be corrected while
writing it — the nearest-edge rule put the second rabbet on a different edge twice, which is why the
test hovers 0.2 m from the pocket.

**Limits:** the widening only covers a joint of exactly the pocket's depth against a square wall along
one edge; a deeper or shallower joint beside a pocket is still refused, as is a butted joint that
does not span the wall. Nothing there was cut to check the mesh by hand beyond `validate` and the
volume. The dashed depth lines are still drawn through the solid rather than clipped by it.

## Session 276 — the placement readouts painted, and the crossing refusal tested

**Asked:** the two follow-ups left from session 275 (a test for a footprint crossing an opening, and
the joint's QPainter labels checked by rendering them), then a commit.

**Labels out of the viewport.** The placement readouts — a box per gap with a dotted leader, pushed
outside the footprint — moved from `Viewport::paintGL` into `src/render/JointLabels.{h,cpp}`. The
helper takes the camera, the footprint and a `PlacementGap` list, so `render/` still does not depend
on `tools/`; the viewport converts `JointGap` to `PlacementGap` at the call. Behaviour is unchanged.

**The labels, painted.** `ui_test` now paints four readouts onto a 360 x 260 image through the real
helper and counts ink: it must appear (more than 200 dark pixels), most of it must lie **outside the
footprint's screen box** (the promise session 266 made), and an empty gap list must leave the image
blank. That is the first check that executes the label drawing rather than compiling it.

**The crossing refusal.** `twoGroovesOnOneBoardFace` now aims a groove beside the first opening,
confirms it previews, turns the reference edge once so the strip runs across the opening, and checks
the preview disappears — the guard added in session 275 now has a test.

**Where.** New `src/render/JointLabels.{h,cpp}` (added to `WORKBENCH_SOURCES`), `src/render/Viewport.cpp`,
`tests/ui_test.cpp`, `tests/tools_test.cpp`.

**Verified:** build clean, no project warnings; `ctest` **11/11**; `git diff --check` clean. The
labels' appearance is not compared with a picture — the test holds ink and placement, not pixels of
the golden kind.

**Still open:** roadmap 16, a joint flush against an existing pocket wall, remains a kernel
construction and was not attempted.

## Session 275 — more joints on the same face, and the preview measured in pixels

**Asked:** the three follow-ups from session 274 — cut again on a face that already has an opening,
verify the joint preview by pixels, and make a second rabbet back to back with the first work.

**Opening faces take more joints.** `JointTool::footprint` no longer refuses a face with more than
one loop: it builds on the face's outer loop and refuses a footprint that would cross an opening
(every hole edge is tested against the footprint's outline) or enclose one (a hole vertex inside the
footprint). A probe first showed the kernel already accepts `Document::cutJoint` on a ring face, so
this was a tool-side guard, not a modelling limit. A board with one groove now takes the next beside
it. The same probe showed the crossing case refused, which is what the new guard is for.

**The preview, measured in pixels.** `render_smoke` gained a case that takes `previewLines()` and
`depthPreviewLines()` from a real `JointTool`, draws them with the viewport's two colours, and
samples along a mouth edge and along a wall: coverage **1.00** and **1.00**, written as
`build/render_joint_preview.png`. A preview that stopped at the mouth would fail the wall sample.
The QPainter labels are still outside this check — they are not part of the GL overlay.

**The adjacent rabbet was not made to work.** A second rabbet flush against the first pocket's wall
is still refused with `NeighbourWouldFold`, checked again after the direction-based reference was
written. The footprint asks for a new wall in the existing wall's own plane, `neighbourEffect`
reports a flip, and neither rescue applies: `extrudeFaceMeet` and `extrudeFacePast` are outward
constructions requiring `distance > 0`, while a joint is a cut. That needs a new open-cut
construction, so it is recorded as roadmap item 16 rather than half-built. Taking the same edge
wider in one joint is the supported way to remove more material.

**Where.** `src/tools/tools.cpp` (`footprint`), `tests/tools_test.cpp` (`twoGroovesOnOneBoardFace`),
`tests/render_smoke.cpp` (the joint preview case), `docs/USER_GUIDE.md` (Joint section).

**Verified:** build clean, no project warnings; `ctest` **11/11**, `git diff --check` clean.
`twoGroovesOnOneBoardFace` cuts a stopped groove, checks the board's face now carries an opening,
then previews and cuts a second groove beside it and validates the mesh; the first attempt aimed the
second groove across the first and the guard refused it, which is why the test aims at the board's
near edge instead. The render case prints and asserts the two coverage figures.

**Limits:** the crossing/enclosing refusal has no dedicated test of its own, since which edge a
groove runs along depends on the cut face's loop order. The preview and labels were still not
viewed on a display; only the overlay lines are measured, not the placement readouts.

## Session 274 — the joint feature's rough edges: sizes, depth, arming, boundaries

**Asked:** improve the joint feature overall, through three points raised in the review: remember
each preset's size and stay armed after a cut; show the cut's depth in the preview; make every
preset boundary-aware on a concave face rather than only the dado.

**Sizes are per preset.** `JointTool` keeps `presetWidth_`/`presetDepth_` indexed by `JointPreset`,
filled from the defaults on construction and updated by `rememberDimensions()` whenever a size is
given (typed, wheeled, or through the card). `setPreset` files the preset being left and restores
the one being entered, so `[`/`]` and the Joints card no longer throw a typed size away.

**The tool stays armed.** `cut()` no longer calls `activate()` after a successful cut: the preset,
its dimensions and the chosen direction survive, and only the hovered face and previews are
dropped, because the cut rebuilt the mesh. The chosen direction is now stored as **directions**
(`referenceAlong_`, `referenceInward_`, with the face's stable id) rather than as an edge index: a
cut replaces the loop that index pointed into, which the first draft of this session hit — a second
cut on the same face silently changed direction. `footprint` matches edges parallel to the stored
direction with the face still on the same side, and takes the nearest of them, so the turned joint
stays where it is on screen.

**Depth preview.** `JointTool::depthPreviewLines()` holds one wall line per footprint corner into
the board plus the floor outline; `Viewport::paintGL` draws it beside the footprint in a dimmer
amber. Nothing in the model changes, so it follows the card, the wheel and the typed path.

**Boundaries for every preset.** The reach machinery the dado gained in session 271 is now
`reachAlong(t, dir)` with `inwardReach`, `backReach` and `spanReach(a0, a1)`. A groove's placement
clamps against the arm's real depth, a rabbet or half lap caps its width by it, and both placement
readouts measure to the real boundary on either side. Previously only the dado did this, so a
groove on an L placed from a turned edge could be clamped into the missing corner and refused.

**Where.** `src/tools/tools.{h,cpp}` (`JointTool`), `src/render/Viewport.cpp` (depth preview),
`tests/tools_test.cpp` (`jointRemembersEachPresetsDimensions`, `jointPreviewShowsItsDepth`,
`jointStaysArmedAfterACut`, `aGrooveOnAConcaveFaceStaysOnIt`), `docs/USER_GUIDE.md` (Joint section).

**Verified:** build clean, no project warnings; `ctest` **11/11**. Two negative runs pin the new
checks: with the groove capped by the bounding span again (session 271's `maxInward`), `tools_test`
fails on "a groove from the bottom edge still fits"; with the projection measured to the bounding
span, it fails on "the dado's placement gap stays on the face" (session 273). The arming test cuts a
rabbet, checks the preset and size survive, checks the turned direction is unchanged on the next
hover of the same board, and cuts a second rabbet on another board with no re-selection.

**Limits, found while testing.** A stopped groove leaves its board face with an opening, and
`footprint` refuses a face with more than one loop, so a second groove on that same face is still
refused — the tool is armed, but the face is not cuttable. A second rabbet flush against the first
one's wall was also refused by the kernel; the test therefore cuts the second rabbet on a second
board. Only previews are asserted for the concave groove; nothing was cut there. The depth preview
and the joint overlays were not seen on a display.

## Session 273 — a concave dado's placement gap measures to a real edge

**Asked:** review the recent work, then what the joint feature still needs.

**Found.** Session 271 capped a dado's far side at the face's real boundary
(`inwardReach`) but left the placement readout measuring to `maxInward`, the bounding span. On the
L face those differ by 40 mm, so the box beside the dado claimed 40 mm of clear space on the side
where the footprint is already flush with the arm's far edge, with its leader running off the board
into the missing corner.

**Fix.** The gap beyond the footprint now ends at `min(maxInward, inwardReach(midAlong))`, the real
boundary where the footprint sits. On a convex face the two are the same, so nothing else moves; a
gap that closes to zero is dropped as before.

**Where.** `src/tools/tools.cpp` (`footprint`, the generic preset branch) and
`tests/tools_test.cpp` (`jointCutsADadoOnAnLShapedBoard`, which now checks every reported gap's two
endpoints lie on the face through `Mesh::pointWithinFace`).

**Verified:** build clean; `ctest` **11/11**. The new check was proved to catch the old behaviour:
with the fix temporarily backed out, `tools_test` fails with exactly one message, "the dado's
placement gap stays on the face, got 0.040000"; restored, it passes. The near-side gap is unchanged
and needed no fix — the negative run produced no second failure.

**Limits:** the readouts are QPainter only and were not seen on a display. Only the far-side gap is
boundary-aware; a groove's near-side gap still uses `minInward`, which is correct on every face
shape the suite builds but has no reach-based equivalent.

## Session 272 — a small-bug sweep

**Asked:** after the joint work, look for small bugs or small improvements across the program.

**Checked.** No TODO/FIXME/HACK markers or debug `printf`/`std::cout`/`qDebug` calls in `src/`.
Every `std::clamp` still has an ordered range (the joint's new reach does not use one; the existing
ranges are unchanged). The `.front()`/`.back()` uses in `src/render` and `src/tools` remain behind
emptiness or size checks from the previous pass, and the `faceLoop` guard added in session 266 is
still in place. The ASan+UBSan configuration from session 266 is still the last build of the
kernel/tools code before the joint changes; the normal suite covers the new paths.

**Fixed.** The three compiler warnings the build still printed were all in `tests/ui_test.cpp`, in
the rectangle-drag check: a local `document` shadowed another, and face counts were compared as
`int` against `std::size_t`. Renamed to `doc` and made the count an `int`; the build now prints no
warnings from the project.

**Known, not changed.** The joint's centre snap still uses `Mesh::faceCenter`, which on a concave
face like the L is a boundary point (session 271's limits). While the Joint tool hovers a face,
Shift+wheel sizes the joint instead of the usual quarter-step zoom; that is the documented trade.
`ninja` prints one "premature end of file; recovering" notice about this machine's `.ninja_log`;
it is a build-directory artifact, not a source warning.

**Verified:** build clean with no project warnings; `ctest` **11/11**.

## Session 271 — a through dado follows a concave face's real boundary

**Asked:** a 40 x 40 x 500 mm bar with a 40 mm cube pushed out of one side has L-shaped side
faces; a dado in the middle of one was refused with "the new faces could not be joined to the
board".

**Cause.** The through dado's inward span came from `maxInward`, the face's whole bounding span in
the inward direction. On the L's long arm that span is 80 mm (the bar plus the foot), so the
footprint crossed the missing corner and left the face. Its corners were outside the polygon, and
the split/cut that followed could not be stitched back together — hence the join refusal (and, at
points a little away from the foot, the ordinary "does not fit" message). Reproduced in
tools_test with the bar at 40 x 40 x 500: the tool refused at the long arm's middle while a
hand-built 40 x 12 mm footprint at the same place cut cleanly.

**Fix.** `JointTool::footprint` now has an `inwardReach(t)`: the distance from the reference edge
to the nearest boundary along the inward ray at `t`. A dado takes the smallest reach across its
own along span, checking the span's ends and every boundary vertex inside it (the reach is linear
between vertices). On a convex face this is the old `maxInward`; on the L's long arm it is 40 mm,
so the channel stops at the arm's far side. The interior side of the reference edge now comes from
the loop's winding rather than the vertex average, which on this face sits exactly on the boundary
and left the inward direction undecided.

**Where.** `src/tools/tools.cpp` (`footprint`), `tests/tools_test.cpp`
(`jointCutsADadoOnAnLShapedBoard`).

**Verified:** the new test builds the 40 x 40 x 500 bar and its 40 mm foot, hovers the long side
face's middle, checks the preview exists, cuts, checks `Mesh::validate`, and checks the removed
volume is a 40 x 12 x 8 mm channel. Build clean (no new warnings); `ctest` **11/11**.

**Limits:** only the through dado's span is boundary-aware. A rabbet, half lap or groove placed
against the L's inner step edge can still report that it does not fit, which is true of that edge;
arrows and the other edge are the way out. The centre snap still uses `Mesh::faceCenter`, which on
this concave face is a boundary point, so hovering within 5 mm of it can pick that edge.

## Session 270 — Half is the bottom of a half lap's wheel range

**Asked:** the half lap has a **Half** width; rolling the width below 1 mm should return to it
rather than stop at a tiny explicit width.

**Added.** In the joint wheel handling, a width that would fall below 1 mm becomes zero (Half) when
the preset is a half lap; the other presets still clamp at 1 mm. From Half, scrolling up gives an
explicit 1 mm width, and scrolling down keeps Half. The depth path is unchanged.

**Where.** `src/render/Viewport.cpp` (wheel branch), `tests/ui_test.cpp` (the joint wheel block),
`docs/USER_GUIDE.md` (Joint section).

**Verified:** the `ui_test` block now switches to HalfLap, checks the zero width, scrolls up to
1 mm, scrolls down to Half, scrolls down again and stays there, then switches to Groove and checks
20 scroll-downs stop at 1 mm. Build clean; `ctest` **11/11**.

## Session 269 — sizing a joint from the wheel while hovering

**Asked:** change a joint's width and depth without going to the Joints card — for example with
Shift plus the mouse wheel — and what Ctrl and Shift already do in the view.

**Added.** While the Joint tool has a face under the cursor, **Shift+wheel** changes the joint's
width and **Ctrl+wheel** its depth, at 1 mm per notch (a fine or pixel-only delta is read at the
same rate as a notch). Both go through `Viewport::setJointDimensions`, so the live preview, the four
placement readouts and the card's fields all follow, and the step clamps at 1 mm. Without a modifier
the wheel zooms exactly as before, and the joint's own wheel handling does not touch the camera.

**Where.** `src/render/Viewport.cpp` (`wheelEvent`), `src/ui/JointsPanel.cpp` and
`src/ui/SpanishText.cpp` (hint, both languages), `docs/USER_GUIDE.md` (Joint section), and the end
of `tests/ui_test.cpp`.

**Verified:** the new `ui_test` block draws a face, hovers it with the Joint tool, and sends wheel
events: Shift raises the width only, Ctrl raises the depth only, and the camera distance is
unchanged. Build clean; `ctest` **11/11**.

## Session 268 — the line tool follows a protractor guide along its whole line

**Asked:** the protractor leaves a reference line, but the Line tool would not snap to it when
following it, which made the reference hard to use.

**Cause:** inference treated a guide as the segment between its two stored points and clamped the
closest point to `[0, 1]`. A protractor's angle line is deliberately short (it is the pivot plus
one radius along the measured direction), so only that short stretch was snappable, while the guide
is drawn — and picked — as an infinite line through those points. A tape guide had the same limit
past its measured span.

**Fix:** `infer()` no longer clamps the parameter, so a guide snaps along the whole line it is
drawn as; the screen-distance tolerance still decides whether the cursor is near enough. This
matches `pickGuide` and the way guides are rendered.

**Where.** `src/infer/infer.cpp` (guide block), `tests/tools_test.cpp`
(`aLineFollowsAProtractorGuide`), `docs/USER_GUIDE.md` (Protractor section).

**Verified:** the new test adds a 20 mm dotted guide and aims the Line tool a metre out along it:
the snap is `On Guide` and lands on the line, and a query inside the span still snaps. Normal build
clean; `ctest` **11/11**.

## Session 267 — choosing a joint's direction with the arrow keys

**Asked:** on a 40 x 40 top face a groove flips between running one way and the other as the cursor
moves, since the reference edge is whichever boundary edge is nearest; there should be a way to
choose or switch it.

**Added.** `JointTool::turnReference(step)` steps the reference edge around the face loop; the
viewport sends **←** and **→** to it while the Joint tool is active. The chosen edge is remembered
per face (`referenceEdge_` + `referenceFace_`), so ordinary hovering no longer changes the
direction, and moving to another face starts from that face's nearest edge again. `footprint` uses
the chosen edge when it is valid and records the edge it used (`resolvedEdge_`), so a further turn
steps from the edge on screen. The Joints card hint and the user guide name the keys.

**Where.** `src/tools/tools.{h,cpp}`, `src/render/Viewport.cpp` (key handling),
`src/ui/JointsPanel.cpp` and `src/ui/SpanishText.cpp` (hint, both languages), `docs/USER_GUIDE.md`,
and `jointTurnsItsReferenceEdge` in `tests/tools_test.cpp`.

**Verified:** the test centres a stopped groove on a 2 x 2 m square face, reads the preview's long
axis, turns the reference once and checks the long axis swapped; moving the cursor on the same face
keeps the direction. Build clean; `ctest` **11/11**. The arrow keys themselves are the viewport's
wiring and were not driven by a test.

## Session 266 — joint readouts clear of the preview, with dotted leaders

**Asked:** the joint placement readouts wanted dotted lines tying each box to the measurement it
shows, and on a small piece the boxes covered the joint preview, so they needed more room.

**Labels moved outside the piece.** The four gap readouts are no longer drawn at the gap midpoint.
The overlay takes the screen centroid of the footprint, picks the gap endpoint farther from it as
the face edge (which end holds the edge differs by preset), and puts the box half a box plus 14 px
past that edge along the gap direction, with a dotted leader from the edge to the box. The gap
direction still sets the box's rotation, flipped when needed so the text is upright; a box that
would collide with one already placed steps further out along its own gap and its leader grows with
it. Gaps shorter than the old 14 px cutoff now get a readout too: when projection leaves no
direction, the box is drawn upright beside the edge.

**Crash pass.** `JointTool::hover` read `faceLoop(face_).front()` without checking the loop was
non-empty; `Mesh::faceLoop` returns an empty loop for a face whose half-edge is missing, so a face
picked while the mesh was mid-repair would dereference nothing. The face is now dropped if its loop
is empty. Also re-read the `.front()`/`.back()` uses in `src/render` and `src/tools`: the rest either
follow an emptiness check or a size check before indexing. The full ASan+UBSan build and suite
were rebuilt and rerun after both features: **11/11**, no sanitizer report.

**Where.** `src/render/Viewport.cpp` (joint overlay), `src/tools/tools.cpp` (hover guard),
`docs/USER_GUIDE.md` (Joint section) and this file.

**Limits:** the labels are still boxes without extension lines along the gap itself; the leader
starts at the face edge and points outward, so it shows which gap a box belongs to but not the
span's tick marks. Collision handling is distance-based, not rectangle-accurate, and rotates with
the leader. The drawing was not seen on a display; geometry and labels are QPainter only.

**Verified:** normal build clean; `ctest` **11/11**; ASan+UBSan **11/11**.

## Session 265 — a dotted frame around the component being edited

**Asked:** show the area around the component being edited, so it is clear which object the edit
applies to.

**What was added.** While a component is open, `Viewport::paintGL` now projects every vertex of the
component's faces, unions them into one screen rectangle, pads it by 10 px and draws it as a
rounded dotted frame (2 px on, 4 px off, accent blue) with a very light blue tint (alpha 14). It is
screen-aligned and follows the camera and any edit that moves or reshapes the component, since it
is recomputed on every repaint from the component's current faces. The banner naming the
component is unchanged and sits above it.

**Where.** `src/render/Viewport.cpp` (the `editComponent_ >= 0` overlay block) and
`docs/USER_GUIDE.md` (Editing a component section).

**Limits:** the frame is the component's whole projected bounding rectangle, not its silhouette,
so on a diagonal shape it includes some empty corner area; that is what "the area around the
component" was taken to mean. A component behind the camera has no projected points and simply
gets no frame. The drawing itself is not asserted by a test — it is QPainter overlay code, checked
by compiling and by the suite's screenshot run, which does not open a component edit.

**Verified:** build clean; `ctest` **11/11**.

## Session 264 — a component delete takes its edges with it

**Asked:** session 263 made Delete on any piece of a component remove the whole component, but a
right-click Delete on a component edge still removed the faces and the picked edge and left every
other edge of the figure behind.

**Cause:** `deleteSelection` called `deleteEntities(ids)` with its default argument,
`keepBorders = true` — the flag a plain face delete uses so the removed face's outline stays as
drawn lines to sketch on. Expanding the selection to the component's faces made every removed face
keep its border, so all its other edges survived as loose lines.

**Fix:** `deleteSelection` now tracks whether it expanded a pick to a whole group or component and
passes `keepBorders = !deletingWholeObject`. A whole object goes entire; a plain face still leaves
its outline; a piece deleted inside the open component keeps the old behaviour.

**Where.** `src/model/document.cpp` (`deleteSelection`), `tests/tools_test.cpp`
(`deletingAComponentMemberDeletesTheComponent` gained loose-line and edge/corner assertions), and
`tests/ui_test.cpp`, which now drives the reported case through the shell: a cube made a component,
its border clicked through `Viewport::mousePressEvent`, then `Viewport::deleteSelection` — the same
call the right-click menu makes.

**Verified:** normal build clean; `ctest` **11/11**. The delete tests check that a component edge
click removes all six faces, every edge and every corner, leaves no loose lines behind, and that
one undo restores the cube and its membership. The sanitizer build was not rerun after this small
change; it is a two-line argument change in code the previous ASan+UBSan run covered.

## Session 263 — component-wide delete, a crash pass, and joint placement readouts

**Asked:** Delete on any piece of a component should remove the whole component; look for anything
that could still crash the program, after the earlier `std::clamp` abort; and show the joint's
placement, with the distances on the sides of the preview.

**Delete takes the component.** `Document::deleteSelection` now expands its selection ids by the
object owning each selected face, edge or vertex: a selected face adds its group or component's
faces, an edge asks both of its faces, and a vertex asks every face around it. It goes through
`groupFacesForFace`, so groups and components behave the same, and the expansion is one
`deleteEntities` call, one undo step. Inside the open component the expansion is skipped, so a
piece can still be deleted on its own there, matching the pick rule.

**Crash pass.** Every `std::clamp` in `src/` was re-read for an ordered range: the joint's three,
the window layout's, the selection reach, camera limits, the start window and the grid all pass a
constant or guarded pair. The new helpers and the delete expansion were checked for index use
(they ask `Mesh` id lookups, which return -1 out of range). A second, full ASan+UBSan build
(`build-asan`, same flags as CI) ran the whole suite: **11/11**, no sanitizer report. It was rebuilt
and rerun after the joint changes below and stayed clean. That build is not committed; the normal
build was rerun too.

**Joint placement.** `JointTool::footprint` can now fill a list of `JointGap`s: for each side of the
footprint, the point on its side, the point on the face's edge and the distance between them. The
gaps are computed in the face's along/inward frame, so they follow the joint's own reference edge
and the project unit. `updatePreview` carries them and `Viewport::paintGL` draws each one with the
existing rotated dimension label at its midpoint, only for `ToolKind::Joint` with a face under the
cursor. Zero gaps are omitted: a through dado shows its two end gaps, a stopped groove all four, a
rabbet the free width of the face, and a dovetail its two mouth gaps.

**Where.** `src/model/document.cpp` (`deleteSelection`), `src/tools/tools.{h,cpp}`
(`JointGap`, `gaps_`, `footprint` out-parameter), `src/render/Viewport.cpp` (joint labels),
`docs/USER_GUIDE.md` (groups and joint sections), and two new `tools_test` cases:
`deletingAComponentMemberDeletesTheComponent` and `jointPreviewShowsItsPlacement`.

**Limits:** the placement labels are dimension boxes only, no extension lines, and they can crowd
a face whose gaps are only a few pixels wide. A gap whose measured distance is zero is not drawn,
so the labels do not repeat an edge the joint is flush with. The joint's preview and labels were
not seen on a display; the gap geometry and distances are tested, and the QPainter drawing is
compiled only.

**Verified:** normal build clean; `ctest` **11/11**; ASan+UBSan build **11/11**. The delete test
selects an edge, then a vertex, of a two-face component and checks the standalone face survives,
the component is gone, undo restores both faces and the membership, and a face deleted inside the
open component leaves its partner. It also reproduces the reported cube case: a six-face cube made
a component, one border picked with the pointer (which selects all six faces), then delete leaves
no face behind, and undo restores the cube and its membership. The report of an edge-only delete
came from a build made before this change was in the tree. The joint test centres a dado on a 2 x 1 m face and checks two
994 mm gaps whose drawn span matches, then a groove's four gaps (10 mm at the ends, 497 mm to each
long edge), and that leaving the face clears them.

## Session 262 — an edge of a component selects the component

**Asked:** a 40 x 10 x 100 mm figure made a component still selected a single edge when clicked,
instead of the whole object the way a face does; and moving a run of components seemed to need a
select-then-switch-tools step for each one.

**Cause.** Group membership was consulted only for a face pick. `SelectTool::click` built its
`groupFaces` from `Document::groupFacesForFace` on a hovered face and nothing else, so an edge or a
vertex was stored as itself. The direct grab in `MoveTool::click` had the same face-only rule for
its own pick (the face path already took the whole component from session 84's fix). On top of
that, `MoveTool` kept its old selection after a move, so pressing a different component began
moving the previous one.

**Change.** New helpers in `tools.cpp` resolve an edge or a vertex to the group or component it
belongs to (`groupFacesForEdge` asks both faces beside the edge; `groupFacesForVertex` asks any
face around the vertex), with `pickedGroupFacesForEdge`/`...ForVertex` returning nothing inside
the open component so an edit still works on the piece itself. `SelectTool` uses them for edge and
vertex clicks, so both produce the same whole-object selection a face click does, including the
Shift-click toggle. `MoveTool`, `RotateTool` and `ScaleTool` use the picked variants when they grab
an edge or vertex with no selection. All three compare a pressed component with the one they hold:
a component not already selected replaces the target, so a session can go from one component to
the next. Pressing the held object or empty space keeps the old behaviour.

**Selection follows the grab.** `MoveTool`, `RotateTool` and `ScaleTool`'s `setSelection` now
mirror their geometry into `Document::selection()` through a new `mirrorSelection` helper, leaving
selected labels and guides alone. An empty transform set changes nothing, so switching to Rotate
or Scale with only a point selected does not drop it. So a component picked up with Move is selected like one picked
with the pointer: the blue face tint, Properties and Delete all refer to it, and it stays selected
after the move. `Viewport::mousePressEvent` copies the selection before a tool press and emits
`selectionChanged` when it differs afterwards, because no Select click produced that change and
the panels only refresh on `selectionChanged`/`documentChanged`.

**Where.** `src/tools/tools.cpp` (helpers, `SelectTool::click`, `MoveTool::click`,
`RotateTool::click`, `ScaleTool::click`, the three `setSelection`s), `src/render/Viewport.cpp`
(`sameSelection`, `mousePressEvent`), `tests/tools_test.cpp`
(`componentEdgesPickTheWholeObject`), `docs/USER_GUIDE.md` (groups and components).

**Limits:** a box that catches only an edge of a component and no face still selects only edges.
An edge shared by a grouped and an ungrouped face resolves to the group named by the first face
asked. Mixing a transform pick with a selected label leaves the label selected, since labels are
not transform targets. The `selectionChanged` emission is not asserted by a test (`ui_test` drives
the viewport but does not watch its signals).

**Verified:** build clean; `ctest` **11/11**. `componentEdgesPickTheWholeObject` checks a Select
edge click takes both faces and a Shift-click clears them, a vertex click does the same, the edge
stays the target inside the open component, an unselected edge grab with Move takes the whole
component and drags it, that grab and the switched target both reach the document selection,
pressing the second component moves only that one, an edge pick by Rotate and Scale takes the whole
component and writes it to the document selection, and both tools switch to a pressed component.
A point selected on its own survives an empty transform `setSelection`. Not driven by a real mouse.

## Session 261 — a dado as wide as its face aborted the clamp

**Found in the tree.** Uncommitted work on `JointTool::footprint`: the width cap and the dado's
start were still taken from ranges that can invert. This session verified the change, corrected
its test, and recorded it; the code was not written here.

**Cause.** Every preset except dovetail capped `width` by the face's inward span, then the dado's
start was clamped between `minAlong` and `maxAlong - width`. When the requested width was at least
the edge's along span — 50 mm on a 40 mm edge, or exactly 40 mm on a 40 mm face saved 1 mm off the
origin, where the span comes back a hair under 0.04 — `maxAlong - width` fell below `minAlong`.
That is an inverted range, and libstdc++ aborts `std::clamp` (the same assertion as session 250,
at a different site).

**Change.** A dado's width is capped by the edge's along span rather than the inward span, its
start clamps against `max(minAlong, maxAlong - width)` and its end against `maxAlong`, refusing
when the slice collapses. The joints that start at the edge and run inward are bounded by
`max(0, maxInward)` instead of the full inward span. The groove's inward clamp and end gained the
same guard, and a face whose along span is zero refuses before any clamp runs.

**Where.** `src/tools/tools.cpp` (`JointTool::footprint`) and `tests/tools_test.cpp`
(`dadoOnANarrowPost`, registered in `main`).

**Limits:** not driven by a mouse. The offset-post case is the one that actually aborts before the
change; the post at the origin does not, because its default 12 mm width leaves the range ordered.
A dado keeps its documented meaning — it spans the face from the chosen edge to the far side — so
the clamp limits its width along the edge, not its length across the face.

**Verified:** build clean; `ctest` **11/11**. The first run of the new test failed one expectation,
not the geometry: the long-board volume was written as 40 x 40 x 8 mm, but that board is 1 m deep
so the channel removes 40 x 1000 x 8 mm (320,000 mm³). The check now expects that exact volume.
The four cases are a 40 mm post's end face at the preset width, a 40 mm face offset by 1 mm asked
for its full width (the abort), a 40 mm edge on a 1 m face asked for 50 mm (clamped), and a 50 mm
channel on a 40 mm square face (clamped), each followed by `validate`.

## Session 260 — centre snapping, and cards that follow their tool

**Asked:** the dado should detect when it is in the middle of a face (and most presets would
benefit), and selecting a tool that has a window should always switch to that window.

**Centre snap.** For the position-sensitive presets (groove, dado, dovetail), the hovered point
jumps to `Mesh::faceCenter` when it is within 5% of the face's smaller span, capped at 5 mm and
floored at 0.5 mm. The prompt gains ` - centred on the face`, so the reading says the placement is
locked to the middle. Rabbet and half lap deliberately do not snap: they span the whole edge, so a
position along it means nothing.

**Tool cards.** `MainWindow::activateTool` now opens the card a tool owns: Joint opens Joints, Paint
opens Materials. It runs on every activation, not only a change of tool, so minimizing a card while
its tool is active and clicking the tool again brings it back. The cards remain mutually exclusive,
and closing one does not change the active tool.

**Where.** `src/tools/tools.{h,cpp}` (`centered`, `centreSnapRadius`, prompt suffix),
`src/ui/MainWindow.cpp` (`activateTool`), `src/ui/SpanishText.cpp`, `docs/USER_GUIDE.md`,
`tests/tools_test.cpp` (the dado block) and `tests/ui_test.cpp` (action cards).

**Limits:** the snap is to the face's centre, not the solid's volume centre, and it uses a
model-space zone rather than screen pixels, so it feels the same at every zoom but is not a
click-distance snap. A concave face's centroid can lie outside the face; the footprint check then
refuses the cut. Select does not open Properties: Properties is a selection readout, not a window
owned by a tool. The feature was not clicked by hand; the actions are triggered in `ui_test`.

**Verified:** build clean; `ctest` **11/11**. `tools_test` hovers 2.5 mm off a 100 mm-wide face's
centre, checks `centered()` and the preview straddling 94–106 mm, then 50 mm away and checks it does
not snap, and still cuts the dado. `ui_test` triggers Joint, closes its card, triggers Joint again
and checks it reopens, then triggers Paint and checks Materials replaces it and the Joint card
closes.

## Session 259 — a joints card, and a dovetail socket

**Asked:** what about the dovetail, and should every joint thing live in one window now that the
tool palette is growing.

**What it does now.** A **Joints** card joins Properties, Groups and Materials in the right rail. It
lists the five presets, shows width and depth in the project's units (Half for a half lap), and
arms the Joint tool when a preset is picked. The palette's Joint button and the `[`/`]` keys still
work; the card and the tool stay in step through `Viewport::jointSettingsChanged`.

**Dovetail.** A fifth preset cuts a dovetail **socket**: a trapezoid on the end face, 12 mm at the
mouth and 16 mm toward the far side, 25 mm deep. The flare is part of the footprint — a straight
push on a flared outline is what gives the undercut — and the existing open-edge cut trims the two
long faces. It is a stopped socket; a through socket still hits the no-floor refusal, so that
remains a kernel job.

**Organization.** The card groups the joint family; it does not regroup the rest of the palette. The
palette is now 18 tools and reads as one flat list, so grouping it into Draw / Modify / Measure (or
splitting the Joint entry into the card alone) is the next organization step, not something this
pass pretended to solve.

**Where.** New `src/ui/JointsPanel.{h,cpp}` (CMake UI sources), `src/ui/MainWindow.{h,cpp}` (rail
button, card, view menu, mutual exclusion, unit sync), `src/render/Viewport.{h,cpp}` (preset and
dimension accessors, `jointSettingsChanged`), `src/tools/tools.{h,cpp}` (`Dovetail`, default
dimension helpers), Spanish strings, `docs/USER_GUIDE.md`, and the dovetail case in
`jointCutsOpenThroughTheEdge` plus the preset-order checks in `jointPresetsCutBoards`.

**Limits:** through dovetails (no floor) are still refused; the dovetail is a single socket, not a
row of pins, and the flare is fixed at 2 mm rather than tied to the joint's angle. The card shows
one joint at a time and does not preview it in the viewport until the tool is armed and the pointer
is over a face. A unit change while the card is open reformats its fields but does not re-cut
anything, as expected. The card is constructed with the main window, but it was
not clicked by hand; the new dovetail geometry is checked by volume.

**Verified:** build clean; `ctest` **11/11**. The dovetail socket removes 12–16 mm trapezoid area x 30
mm depth (8,400 mm³) on a 200 x 100 x 20 mm board with `validate` clean; the preset order now runs
Half lap → Dovetail → Groove and back. The joints card is constructed in `ui_test`'s main window via
the existing shell path with no display.

## Session 258 — joint presets in a Joint tool

**Asked:** presets for the joint work, so a rabbet, groove, dado or half lap does not have to be
drawn by hand first.

**What it does now.** **J** is the Joint tool. Hover a board face: the nearest face edge gives the
joint its direction and its open side, the point under the cursor sets the offset, and the footprint
is previewed on the face. Click to cut; **[** and **]** cycle the preset. Typing `width,depth` while
hovering replaces the preset's dimensions (one number changes the width), and
**Enter** cuts at the hovered point, so no dialog is needed. The measurements box shows the current
width x depth. A joint that does not fit, or that the kernel refuses, says why in the status line
and leaves the model alone.

**Presets.** Rabbet 12 x 12 mm, flush with the edge; Groove 6 x 6 mm, parallel to the edge and
stopped 10 mm short of each end; Dado 12 x 8 mm, crossing the face from that edge to the far side;
Half lap, half the face across and 25 mm deep, for an end face. They are ordinary footprints, so the
drawn-face path and the open-edge kernel from session 257 do the cutting.

**One undo step.** `Document::cutJoint` draws the footprint with the same internal path as
`addFace`, finds it after the split, pushes it, then records once. A refusal rolls the whole snapshot
back, so a failed joint cannot leave a stray face in the history.

**Where.** `src/tools/tools.{h,cpp}` (`JointTool`, `JointPreset`), `src/model/document.{h,cpp}`
(`cutJoint`), `src/render/Viewport.{h,cpp}` (tool wiring, `[`/`]`, typed path, preview), the palette
and a new board-with-rebate glyph (`src/ui/LucideIcons.*`, `MainWindow.cpp`), Spanish prompts, and
`tests/tools_test.cpp` (`jointPresetsCutBoards`).

**Limits:** placement is a heuristic — the nearest edge, not an explicitly chosen one — so a click in
the middle of a wide face picks whichever edge is closest; the preview is the guide. Groove is a
stopped groove only (through grooves need a dado), a half lap defaults to half the face but can be
typed smaller, and a through dovetail socket is still refused by the no-floor guard. There is still
no joint dialog and no face-to-face mate. The tool cuts one joint per click; it does not stay on the
face for a second cut.

**Verified:** build clean; `ctest` **11/11**. The new `jointPresetsCutBoards` checks the rabbet
footprint preview, the exact removed volume (200 x 12 x 12 mm) and one-step undo, a dado's 12 x 100 x
8 mm channel, a stopped groove with typed 8 x 4 mm dimensions, the half-lap defaults and preset
wrapping, with `validate` clean after each cut. Screenshot checks passed with the extra palette
button. The tool was not driven by a real mouse; its state is exercised through `queryAt` queries.

## Session 257 — a push that reaches the edge cuts a joint

**Asked:** woodworking joints — dovetails, half laps, grooves, rabbets, dados — and, later, a way
to join objects. The session started by measuring the kernel: a stopped groove worked, but a
footprint touching a face's boundary was accepted by `addFace` and then refused by push/pull
(`SweepsIntoNeighbour`), because the cut's wall would lie in the plane of the board's own side. The
first slice chosen was therefore **kernel open-edge cuts**, not a joint dialog.

**What it does now.** When an inward push would build a wall coplanar with a neighbouring face, the
push is no longer refused: those neighbours are **trimmed** back to the cut floor. The footprint
stays the mouth of the cut, the interior edges keep their walls, and the cut leaves a floor before
the far side of the solid. Drawn on a board's face and pushed in with Push/Pull, that is now:

- a **rabbet** — footprint flush with a long edge, three walls and one open side;
- a **through dado** — footprint spanning the face, open out of both long sides, floor left;
- a **half-lap notch** — footprint on an end face taking part of the thickness, open at the end and
  the two sides;
- and still a **stopped groove** when the footprint is inside the face (that path was already there).

**Behavior reversal.** Two old refusals are now valid cuts, because they are the same geometry:
half of a divided top pushed down cuts a step, and half of a split side pushed in cuts a notch open
at the top, bottom and that side. `kernel_test` changed from asserting the refusal to asserting the
cut's volume and validity. This is recorded in `PROJECT_GUIDE` 7.2 and `USER_GUIDE`'s push/pull
section, so the next session does not "restore" the refusal.

**How.** `extrudeFaceStep` collects the loop edges whose wall sweeps into a coplanar neighbour; a
single-loop inward push goes to the new `Mesh::extrudeFaceOpen`. It lowers the footprint to the
floor, removes the matching rectangle from each neighbour across an open edge (dropping a mouth
corner where the next edge is open too, so the trim stays a simple loop), keeps walls only on
interior edges, rebuilds, validates, and commits only on success. `pointWithinFace` checks every
lowered corner against the neighbour it trims, so a cut too deep to stay inside that face is still
refused with `RecessNeedsFloor`. A ring face and an outward push keep the old refusal.

**Limits:** no joint tool, dialog or library yet — these are ordinary drawn faces and Push/Pull,
which is the whole point of the slice, but the user has to know the footprint trick. A **through**
dovetail socket (one that runs end to end and leaves no floor) is still refused by the through-push
guard; a blind one with a floor can be cut. Joints are not recorded as relationships, and there is
still no face-to-face mate for positioning two boards; both are separate work. At a corner shared by
several faces, the footprint's plane is the face under the pointer, as for any drawing tool.

**Verified:** build clean; `ctest` **11/11**. `tools_test`'s new `jointCutsOpenThroughTheEdge` draws
each footprint with `Document::addFace`, pushes it inward, and checks the exact volume removed
against the nominal joint, plus `validate` on the document: through dado 80,000 mm³, rabbet
19,200 mm³, half-lap notch 36,000 mm³. `kernel_test` pins the two changed partial-face cuts at
their measured volumes (notch 0.5 m³ of a 4 m³ box; step 0.4 m³) and checks the trimmed faces remain.

## Session 256 — the protractor leaves its angle as a dotted guide

**Asked:** after reading an angle, the protractor should leave a dotted line so the angle can be
used as a reference for drawing.

**What it does now.** The third click still finishes the reading and keeps it in the status line,
and now also adds the measured second edge as a **guide through the corner**. It is a real guide, so
points along it snap (`On Guide`) for the next line or rectangle, it can be selected and erased, it
is one undo step, and it is saved with the file. It is drawn **dashed**, with dashes at a constant
screen size at every zoom, and extends like every other guide; the tape measure's guides stay solid.
No length label is drawn for it, since a direction has no length worth reading.

**How it is stored.** `Segment` gained a `dotted` flag (default false, so loose edges and tape
guides are untouched) and `Document::addGuide` takes it. The file format is now **version 12**: a
dotted guide is written `guide-dotted <a> <b>`, the loader refuses that entry below version 12, and
older files load with every guide solid. `PROJECT_GUIDE` 7.11 records the version. `USER_GUIDE`'s
protractor section and the tool's prompt (English and Spanish) say that finishing leaves a guide.

**Rendering.** Dotted guides are skipped by the model line buffer (which draws one solid colour for
every line) and drawn in the overlay. The dashed builder moved from a lambda in `Viewport` to
`wb::overlay::appendDashedLine` in `src/render/Overlay.h`, so the viewport and the render check
build the same pattern; it lays dashes out in world space at a fixed pixel length, clipped to about
a viewport either side. A picked or hovered dotted guide is still redrawn solid in the selection or
hover colour by the existing guide highlight.

**Limits:** only the second edge is left, not the arc or the first edge. The guide appears at the
third click, not while aiming. The stored length is the first edge's, so the Properties panel reports
that length for a line whose length is not meaningful. Undoing the guide does not bring back the
protractor's reading (undo is document state, the reading is tool state). The angle guide was not
looked at on a display: its geometry, flag and save/load are tested, but nobody has watched a dashed
line on screen.

**Verified:** build clean; `ctest` **11/11**. `tools_test` now checks the third click returns true,
leaves exactly one guide flagged `dotted` running from the corner along (0, 1) for the length of the
first edge, adds no mesh face, and undoes/redoes; the reading before the third click still leaves
`revision()` unchanged. `io_test` round-trips a solid and a dotted guide and checks both flags and
endpoints. The box-top projection case is unchanged and still reads 45 degrees. `render_smoke`
gained a case that draws the same dashed builder over the grid beside a solid line and samples the
guide-coloured pixels along both: solid coverage 1.00, dashed 0.81 (written as
`build/render_angle_guide.png`), which is what "dotted" is held to. A dashed line whose dashes
vanished would read 1.00 and fail.

## Session 255 — a protractor for checking angles

**Asked:** a protractor, since Workbench 3D is aimed at woodworking and there was no way to check an
angle while modelling.

**What it does.** `ProtractorTool` takes three clicks: the corner, a point along the first edge, then
a point along the second edge. It reads the angle between the two directions, 0 to 180 degrees. The
angle is measured in the plane of the face under the corner (the ground when there is none); an
inferred point off that plane is projected into it, so a mitre on a tilted board reads its true
angle in the board's surface. While the second edge is being aimed, the tool previews both rays and
the arc between them, and the live angle follows the cursor in a label and in the status line; the
third click keeps the reading in the status line and leaves the model untouched. It adds no
geometry, so it is not undoable and adds no format version.

**In the window.** A **Protractor** entry in the tool palette beside Tape Measure, shortcut **D**,
with `LucideGlyph::Protractor`. Lucide 0.469.0 has no protractor icon, so its path data is drawn in
`LucideIcons.cpp` in the same 24 x 24 stroked style (a half disc with a needle). Spanish covers the
tool name, all three prompts and the typed-input refusal. `USER_GUIDE` has the shortcut and a
section, and `PROJECT_GUIDE` lists it under Annotate.

**Limits:** measurement only. There is no persistent dimension entity (roadmap 8), no typed angle,
no guide line at the measured angle, and the angle is unsigned with no direction. At a corner shared
by several faces the plane is the face under the pointer, the same rule Rectangle uses; clicking an
edge between two walls therefore needs the face to be visible where the click lands. The plane is
fixed by the first click, so a measurement in another plane is a new gesture. Not looked at on a
display in use: the palette was seen in `screenshot_check`'s main window, but no protractor was
aimed with a mouse.

**Verified:** build clean; `ctest` **11/11**. New `tools_test` checks: 90 and 45 degrees on a ground
face, the plane normal reading +Z, the arc preview being drawn, the finished reading surviving the
third click, `revision()` unchanged and no face added, and a restart clearing the pending angle. On
a box top, a bottom corner snapped with x-ray on (whose raw 3D direction reads about 55 degrees)
reads 45 degrees after projection into the top face's plane.

## Session 254 — signing declined, the Select hint, and section planes

**Signing: declined.** The SignPath Foundation application submitted on 8 December 2026 was declined,
so the workflow's signing steps will never run (`vars.SIGNPATH_ORGANIZATION_ID` stays unset).
`docs/CODE_SIGNING.md` now says so at the top, marks its setup and acceptance steps as not current,
and keeps them for reference; `docs/ROADMAP.md` task 10 moves the recommendation to Certum's
open-source certificate and `docs/RELEASING.md` names the decline in its known gaps. No CI change:
the job was already inert.

**Select status hint.** A selection now reads "... Shift-click to add or remove, M to move (Alt to
copy)", or without the copy clause when no face is selected, so the next step is visible where the
user is looking. While doing it, found and fixed a related dead gesture: `MoveTool::copying()` is now
`copyModifier_ && !faces_.empty()`, because Alt over an edge or vertex selection used to make the
tool do nothing at all (`copyFaces` refuses an empty face list and the move branch was never
reached). The prompt no longer promises a copy there either.

**Section planes (roadmap 9, landed and deleted from the roadmap; also removed from
`PROJECT_GUIDE`'s out-of-scope list, which it no longer belonged to).** `MeshRenderer` carries a
section plane: the solid and edge fragment shaders discard fragments on its positive side, with the
plane expressed in reference-relative coordinates (`uClipPlane`, `uClipOn`). The edge pass is clipped
too, so a section shows the inside of a solid rather than its wireframe. The grid and the overlay
pass stay, being reference and interface. `Viewport::setSectionPlane(axis, position)` stores the
plane and hands it to the renderer each frame; **View -> Section Plane** offers Off / From X / From Y /
From Z, and a **Section:** slider joins the bottom bar only while a plane is on, spanning the
document's bounds on that axis with a 5% margin and reading the position through
`wb::formatLength`. New and Open turn it off, because the position belonged to the old model. It is
not saved, not undoable and does not affect picking.

**Limits:** the plane is axis-aligned only (no face-aligned or dragged plane), a single plane, and
the UI was built and compiled but not looked at on a display: `screenshot_check` renders the chrome
and the slider only appears after a menu action, so the golden does not exercise it. The clip itself
is checked through pixels in `render_smoke`.

**Verified:** build clean; `ctest` **11/11**. New `render_smoke` case: the box is fully drawn, a
plane at z = 0.5 removes 84 k of its 220 k pixels while the wall pixel below the cut is unchanged
(165 -> 165) and the top-centre pixel stops being the top face (200 -> 239); a plane below the box
draws nothing at all (0 px); turning the plane off restores the top pixel exactly. `tools_test` gained
`selectPromptNamesTheNextStep` and the non-face Alt checks. `language_test` passes with the new
Spanish strings.

## Session 253 — curves born soft, and the projects folder tidied

**Curves born soft (roadmap 15, now landed and deleted from the roadmap).** `Document::addFace`
takes `softenLoop` and `Document::addPolyline` takes `softenSegments`; both default to off, so every
other caller is untouched. When set, the creation command softens the edges between consecutive
points of its own loop *after* the face or chain exists and *before* it records the undo step, so
the shape and its seams are one edit. Edges are found by matching each consecutive pair of input
points against the mesh's edges by position (either direction), which is what lets a shape welded
onto existing geometry take the edges it actually got. `softenCurveEdges(points, closed)` includes
the wrap-around edge for a circle and excludes it for an arc.

`CircleTool::commit` and `CircleTool::resizeLast` pass it (so a polygon gets it too — it is the same
class with six segments), and `ArcTool::commit` passes it for its sampled chain. Edges that close a
curve against the face it was drawn on are not in the loop's consecutive pairs, so they stay hard:
a half-circle arc cut into a rectangle keeps its chord hard.

**Limits:** an arc drawn as a *loose* line (endpoints in the middle of a face, or in empty space)
still lives in `looseEdges_` as `Segment`s, which carry no smooth flag and no faces to shade, so it
is not born soft; its segments are softened only once they are mesh edges. Also, the roadmap asked
for `screenshot_check` on a softened circle, which this harness cannot show: it deliberately renders
the chrome, not the 3D scene (`tests/screenshot_check.cpp` says so), and `render_smoke` samples grid
and axes. The shading is asserted through `triangulate` instead (session 251's kernel test), so no
image of a softened cylinder exists yet.

**Verified:** build clean; `ctest` **11/11**. `tools_test::curvesAreBornSoft` covers: a circle on the
ground has exactly 24 soft edges, a hexagon adds 6, undo takes them back one shape at a time; a
circle drawn inside a face softens its 12 own edges and leaves that face's border hard; a semicircle
arc cut into a rectangle softens its 12 segments, leaves the 4 m chord hard, and undoes as one step.

**Tidy:** removed `projects/frame.wb.bak` (backup from the session-248 frame work, superseded by the
tracked `frame.wb`) and `projects/Untitled.wb.bak` (an identical copy of the save beside it).
`projects/Untitled.wb` was **kept**: it is untracked and holds 207 lines of real geometry saved
13:11 today, so it is not treated as scratch without the user's word.

## Session 252 — soften offered for a whole-figure selection

**The bug:** selecting a whole solid (a box or a whole-figure selection) and right-clicking a face
hid **Soften Edges** / **Harden Edges**, so the user could soften one edge but not the remaining
ones in the same gesture. The cause was not the already-softened edge — `Document::setEdgeSmoothing`
already skipped edges in the wanted state, and returns false (no undo step) when nothing changes.
It was the viewport's menu gate: the entries were offered only while the hovered entity was an edge,
but a box selection holds the solid's faces **and** their edges, so the hovered kind was Face.

**Fix:** the entries now appear whenever the selection holds any edges (`Viewport::contextMenu`),
independent of what is under the cursor. Soften then applies to the hard edges in the selection and
leaves soft ones alone; Harden does the reverse. USER_GUIDE's soften section and the right-click
summary say so.

**Verified:** build clean, `ctest` **11/11**. New check
`tools_test::softeningIgnoresEdgesAlreadySoftened`: a box with one softened edge, softened as a
whole 12-edge selection, ends with all 12 soft in one undo step; repeating it changes nothing; undo
leaves exactly the first edge soft and the mesh valid. Not checked on a display: the menu itself
was not clicked through, only the document behaviour behind it.

## Session 251 — softened edges, and Alt to copy instead of Copy with Move

**Soften/harden (the base of roadmap 15).** `Mesh` keeps a softened-edge flag in a map keyed by the
edge's **stable id**, not on the half-edge: every edit rebuilds the half-edges, and the id is what
lets the flag survive that. `triangulate` skips drawing a softened edge and, at the two vertices it
runs between, shades both faces from the averaged normal, so the facets of a curve read as one
surface; a face with openings stays flat because the bridged polygon no longer has the loop's corner
order. `Document::setEdgeSmoothing` softens or hardens a whole edge selection as one undo step, and
the context menu offers **Soften Edges** / **Harden Edges** when the selection is edges. The file
format is now version 11: `smooth <a> <b>` names the edge by the two file vertex indices, a hard edge
is absent (so older files load hard), and a record that names no rebuilt edge is a load error rather
than a dropped flag. USER_GUIDE and PROJECT_GUIDE 7.11 describe it.

**Limits:** an edge that is split loses the flag, because the halves are new edges; circles, arcs and
polygons are not born with their own seams softened yet — that is what remains of roadmap item 15.
The shading was checked through the packed triangle normals, not looked at on a display.

**Alt to copy.** The "Copy with Move" context entry is gone; `MoveTool`'s copy mode is now the Alt
modifier (`setCopyModifier` / `copying()`), read on the move itself and on Alt press/release so the
prompt's verb changes from Move to Copy exactly when the next click would copy. Prompts in English
and Spanish name the key, and USER_GUIDE's move section describes the gesture instead of the menu
entry.

**Verified:** build clean, no warnings; `ctest` **11/11** (`render_smoke` and both screenshot runs
included), with `git diff --check` clean. New checks: `kernel_test::testSoftenedEdgesShadeAsOneSurface`
(no geometry or volume change, line count drops by two, a corner is shaded away from its face normal,
the flag survives an unrelated split, harden restores both), `io_test::softenedEdgeRoundTrips`
(version 11 save/load, one edge flagged, still undrawn after reload) and
`tools_test::altCopiesWhileMoving` (Alt changes the verb, the copy is left beside the source, one undo
removes it).

## Session 250 — a short window took the process down inside std::clamp

**Reported:** an occasional crash at use, `/usr/include/c++/16/bits/stl_algo.h:3616: std::clamp ...
Assertion '!(__hi < __lo)' failed`, then `Aborted (core dumped)`.

**Cause.** `MainWindow::layoutSidePanels` clamps each side card's preferred height between the card's
own minimum and the column's `available` height, which is `max(160, viewport height - 44)`. The
Groups & Components card asks for 220 px while the viewport at its own 240 px minimum leaves the
column 196, so the lower bound was above the upper one and std::clamp aborts on an inverted range.
The Properties card (190) has the same gap once the viewport drops under 234. Any resize — or a
first show of a restored short window — with a card open could hit it; that is why it looked
intermittent.

**Change.** The floor is capped by the column (`std::min(card.minimum, available)`), so a short
window shrinks the open card instead of aborting, and the proportional pass already handles a column
that cannot hold every card at its minimum. The loop now asks `isHidden()` rather than `isVisible()`
when deciding whether a card is open, which is the predicate the rest of the shell uses
(`setPropertiesVisible`) and which does not depend on the window being on screen.

**Verified:** `ui_test` now opens Groups & Components in a 400 x 200 viewport. The previous code
aborts there with the same assertion and signal 134; the new code lays the card out at 196 px, inside
the viewport. Whole suite 11/11.

**Also this session:** roadmap item 15 records soften/smooth edges as the next rendering item, with
the design cost named (the flag has to survive `rebuildFromLoops`). Checked what **Copy with Move**
is: it is the only route into `MoveTool`'s copy mode, but Copy + Paste already places a copy under
the cursor, so the entry is redundant unless placing a copy with inference against existing geometry
is worth a menu line of its own.

## Session 249 — what the next two items actually need

**Asked:** pick up whatever the program needs next, with the roadmap as the queue.

**Roadmap 5, measured — no code change.** The crossing-rectangle case already reaches
`splitFaceByPolygon` and its arrangement does build the union, but the cell policy drops any cell
that hangs off an edge which already carries two faces (`liesOnAFullEdge`), so the overhang is
thrown away. A probe on the box from `addFaceReportsOnlyWhatItAdds` shows it: six faces become
seven, the wall becomes two faces covering only its old area, and the drawn rectangle's outside part
is absent — while `addFace` reports success, because the mesh did change. Creating the shape is a
decision before it is code: a flap that meets the solid along a line with its own boundary vertices
(the pinch push/pull has accepted since session 248), or edges with more than two faces. The first
is smaller and matches what the kernel already allows, but it reverses the documented "cut at the
edge" behaviour and the two tests that pin it. Written up in `docs/ROADMAP.md` item 5.

**Interpenetration, recorded as roadmap item 14.** Pushing a face into a different solid passes
through it silently (measured in session 248's probe). A guard needs a crossing test next to
`wallSweepsIntoNeighbour`; a real union is out of scope.

**Changed:** `RebuildFailed` no longer shares the generic "the face could not be moved" sentence.
It now says the new faces could not be joined to the ones already there, in English and Spanish, and
the `USER_GUIDE` list of reasons includes it. That generic sentence is what made the frame refusal
in session 248 read as an unexplained failure.

**Not changed, deliberately:** the auto-save timer keeps its fixed cadence. It writes only when the
document is modified (`revision() != savedRevision_`), so an idle document costs nothing, and
restarting the timer on every edit would mean a long editing session never writes at all — the
opposite of what a recovery copy is for.

**Verified:** build clean, `ctest` 11/11.

## Session 248 — a push that lands on the edge of another part

**Reported:** a frame with one side missing; the fourth side is completed by pulling a small face
across to the parallel side. One pass refuses with "Push/Pull: refused - the face could not be
moved"; Ctrl builds it, and pulling it in two halves works.

**Reproduced from the saved model.** `projects/frame.wb` (23 faces, 275 x 480 x 400 mm) has a
40 mm face at x = 40 mm whose pull of 195.218957 mm lands it exactly on the plane of the standing
side's inner face. One pass: `RebuildFailed`. Two halves: both accepted. The two routes save
byte-identical files, so the two-step result is the same geometry, not a different one.

**Cause.** The push takes the step path (`extrudeFaceStep`): the raised cap's corners are welded
onto geometry they land on (`addVertexWelded`), which is what stitches a step to what it reaches.
Here the cap's corner lands exactly on a vertex of the standing side's own corner edge — the line
where two of its faces already meet — so the wall standing on that corner would need a third face
on an edge that already carries two, and `rebuildFromLoops` refused the whole edit. Two halves
never hit it because the second half drags the first half's walls (`moveFaceAlongNormal`) instead
of rebuilding, and a drag does not weld.

**Change.** `extrudeFaceStep` builds the step as before; if the rebuild refuses, it raises the cap
again on its own vertices (`addVertex` instead of `addVertexWelded`) and rebuilds. The new surface
still ends on that line, no existing face is counted twice, and the two parts read as joined —
exactly what the two-step route already produced. If the second build is refused too, the mesh is
pruned back and the refusal stands.

**Verified:** a new `kernel_test::testStepLandingOnTheEdgeOfAnotherPart` builds a block and a bar
whose end face is pulled onto the block's corner edge. Against the previous `mesh.cpp` it fails
with four checks (refused, no cap, volume 0.0056 instead of 0.012); with the change it passes.
A probe over `projects/frame.wb` shows the single 195.218957 mm pull accepted, 24 faces, valid,
volume 0.003190803, and its saved file byte-identical to the two-halves file, which reloads with
24 faces. Full `ctest` **11/11**.

**Limits:** the two parts meet along a line, not across a face, so the model keeps coincident
vertices there; that is what the two-step route has always produced, and it saves and reloads
unchanged. Fusing two solids across a shared face is still out of scope (no CSG in the main path).

## Session 247 — a camera move no longer throws the pull off the cursor

**Reported:** with push/pull active, moving the camera made the extrusion preview stop following the
mouse, and aiming it became hard.

**Cause.** `PushPullTool::measure` took the cursor's whole displacement from `anchorScreen_` — the
pixel the face was clicked at — while the axis and the pixels-per-metre probe were rebuilt from the
current camera on every call. A zoom or an orbit changes those two in opposite directions, so the
next mouse move re-derived the entire distance from a pixel that no longer meant what it did: after
two notches of zoom, one more pixel of drag came back 19% shorter than the previous frame, and the
preview sat away from the cursor. The offset itself was correctly held while the camera moved alone
(the refresh at an unchanged pixel returns early), which is why the jump only appeared on the first
movement afterwards rather than during the camera move.

**Change.** `measure(query, from)` now adds the cursor's step since the previous hover, scaled by the
current view, instead of re-deriving the distance from the click pixel. `from` is still the click
pixel on the first move, which is what keeps a corner click from jumping the pull by the face radius,
and the offset is still held when the camera moves without moving the cursor, so the zoom behaviour
`pushPullExtrudesFace` already pinned is unchanged. `anchorScreen_` is gone; `lastScreen_` is the
single baseline the measurement starts from.

**Verified:** a new `tools_test::pushPullKeepsTrackingTheCursorAfterAZoom` drags 20 px, zooms two
notches at the cursor, and checks that the offset is unchanged by the zoom, that one further pixel
pulls outward, and that it moves by less than a quarter. Against the previous `tools.cpp` it fails
(`0.385` where the drag says `0.474`); with the change it passes. Full `ctest` **11/11**, including
the existing zoom, close-zoom, corner-click and pointer-rate checks.

**Not verified:** on a display. No wheel, orbit drag or touchpad swipe was watched; the tests call
the same `Camera::zoom` and the same hover path `Viewport` calls.

**A refused frame-side pull, investigated — no code change.** Reported: with three sides of a frame
already raised into one solid, the fourth side refuses as "Push/Pull: refused - the face could not
be moved", yet Ctrl builds that side, and pushing it in two halves works.

Ctrl is by design, not a workaround that happens to work: `asNew` takes `extrudeFaceDetached`, which
stands a volume on the face's own boundary and never moves the face, so no neighbour can be dragged
into a fold. Without Ctrl the face is part of a surface, so the push moves it and the faces beside
it have to stretch; when the raised side's new walls would land in the plane of the side already
standing there, or the rebuild would duplicate a patch or lose a neighbour's plane, the kernel
refuses instead of guessing which faces to merge (that is the reason behind `SweepsIntoNeighbour`,
`NeighbourWouldFold`, `LandsOnFace` and the generic `RebuildFailed`).

A probe (`build/probe_frame.cpp`, a mitered four-side frame pushed up 500 mm a side) shows the split
helps because of adjacency, not size: with the bottom side raised, the right side is refused whole,
and after splitting it the half nearest the raised side is still refused (`SweepsIntoNeighbour`)
while the far half goes up. The exact construction that reaches `RebuildFailed` was not reproduced
— this frame refuses on the second side, at `SweepsIntoNeighbour` — so the model is still needed to
say whether that specific refusal is a gap worth closing.

A second probe (a U plate: three sides welded into one outline and pushed up into a solid, then
every face pushed at a grid of distances) narrowed it further, and the saved model in Session 248
settled it. Closing the opening by pushing an
arm's inner face towards the parallel arm is accepted up to 100 mm short of it and refused at
exactly the width, `NeighbourWouldFold`, because the plate's top and bottom faces would collapse to
a slit: the form would lose its hole rather than close as a frame. Halves do not rescue that push —
the second half is refused the same way — so the two-step success the user sees is a different
construction. A bar's end face pushed into a *separate* solid is not refused at all: the cap and its
walls pass through the other body (face count unchanged, nothing merged), leaving two volumes
interpenetrating. Neither probe reaches `RebuildFailed`, so the user's model is still the missing
piece.

## Session 246 — closing a folded rim with the rectangle tool

**Asked:** whether opening `projects/tilt.wb` would let the rectangle tool create the faces that
were still missing, after the drag-release fix.

**Measured first.** The file has six open rims: three planar four-corner holes, and three that
fold — a seven-corner upper ramp, a six-corner lower ramp and the six-corner notch, each a profile
step (a short vertical strip plus the slant) left by erased faces. A rectangle lives on one plane,
so it cannot cover a folded rim: with two corner clicks the tool built its rectangle on whatever
plane inference found, which produced a bent quad that missed the hole, or was refused. Every one
of the six rims closes correctly when handed its own boundary, so this was the tool's gap, not the
kernel's.

**Changes.**

- `Mesh::fillRim(rim)` closes a free boundary given its vertex indices in order, so the new faces
  use those vertices instead of welding corners by position (a saved model can hold two vertices at
  one place, and a position lookup would have to guess). A rim that lies in a plane becomes one
  face; a rim that folds is split at the chord whose two halves are flattest, and each half becomes
  a face, so a profile step comes back as its two real surfaces instead of one bent face. Every
  piece or none: the build runs on a copy and is committed only when all pieces are accepted.
- `Document::fillRim(rim)` records the fill as one undo step.
- `RectangleTool::click` closes the rim when both clicks land on the boundary of the same open rim,
  before it tries the rectangle. The corner's raw snap point is kept apart from the rectangle's
  corner, because the corner is projected onto the rectangle's plane while the snap stays on the
  geometry. This path only runs for free rims (edges with one face), so recess mouths and every
  other opening keep their existing behaviour.

**Verified:** a new `tools_test::rectangleClosesAFoldedRim` builds a cube, erases its top and right
side (one folded six-edge rim), clicks two of its corners and checks the solid closes with the two
faces back in their own planes, free edges at zero, valid, and that one undo reopens it and one redo
closes it. A headless probe over `projects/tilt.wb` closes all six rims with the right face count
(45 → 46 for the planar holes, 45 → 47 for the three folded ones, mesh valid each time). Full
`ctest` **11/11**, including the existing rectangle-over-opening and tilted-opening tests, which
still add one face.

**Limits:** both clicks have to reach the rim. A click that lands on the wall behind the opening,
or a corner the current view hides, does not trigger the fill and falls back to the old rectangle;
the drag-release path is covered because the release is that second click. The splitter makes one
cut, so a rim that folds twice would come back as one flat face and one still-bent face. Nothing
was watched on a display.

## Session 245 — patching an opening cut by a plain push/pull, and tracing a face back

**Reported:** after modelling with objects extruded *without* Ctrl, the rectangle and line tools
sometimes did nothing when asked to fill missing faces; the same figures made with Ctrl worked.

**Reproduced headlessly.** The plain/Ctrl difference is the topology: Ctrl (`asNew`) stands a
separate volume on the face and leaves it whole, while a plain push of a shape drawn *on* a face
cuts a recess into it. The face becomes a ring around the opening, and that opening's rim already
carries the ring on one side and the recess walls on the other. Two consequences, both confirmed
with a probe before the fix:

- A rectangle drawn exactly over the opening returned false: `addFaceWelded` cannot put a third
  face on the rim, and nothing tried to close the opening itself.
- Retracing a missing face's rim with the line tool added nothing: `addEdgeInternal` returns early
  when the segment already exists, before the healing step that fills the loop it closes.

**Changes.**

- `Mesh::fillOpening(face, hole)` removes the opening from the face's hole list and makes the
  displaced loop a face of its own, so the rim ends with one face on each side. It is tried with
  both windings and refuses cleanly when the rim cannot be closed.
- `Document::addFaceInternal` looks for an exact opening match only after welding has failed (so
  ordinary edits pay nothing): `sameLoop` compares corners and their order either way round, and
  `openingForPolygon` finds the face and hole. A smaller shape inside an opening still adds its own
  face as before.
- `Document::addEdgeInternal`, on a segment that runs along an existing edge, still calls
  `healLoops`; a traced rim now fills the missing face. Tracing an edge that is already surrounded
  by faces changes nothing, because `healLoops` only fills an empty region.

**Verified:** build clean, no warnings; `ctest` **11/11**. The probe's failing case
(a 2 x 2 x 2 box, a 1 x 1 rectangle drawn on a wall and pushed in 0.5 m without Ctrl, then the
opening covered again) went from `addFace -> 0` to `addFace -> 1`; tracing one rim edge of a box
whose top was erased went from 5 faces to 6. New `tools_test::rectangleFillsARecessOpening` covers
the opening with and without the recess's back cap still in place, and
`tools_test::lineTracesAMissingFaceBack` checks the traced rim restores the face, leaves no drawn
line behind and validates. Neither was watched on a display.

**Follow-up — figures with more than four corners.** Re-ran the same paths on shapes a plain
push/pull meets in real work. One more refusal, same family: an opening whose rim has gained a
collinear vertex (any line drawn into the mouth splits it) did not match the drawn rectangle
because `sameLoop` compared corner counts. `sameRegion` now accepts a polygon that covers the
opening exactly with different corners: every corner and edge midpoint of each boundary must lie
on the other, and the areas must agree, so a partial or overshooting shape is still refused.
`tools_test::rectangleFillsARecessOpeningWithAnExtraRimVertex` covers it. L-shaped mouths (either
winding), a recess in a recess's floor, a back cap erased, and a recess strictly inside one half of
a wall already split by a seam all fill.

**Still refused, unchanged and not attempted:** shapes whose boundary runs along an existing edge
instead of being a hole of one face. Reproduced headlessly: a rectangle drawn beside a face, a
rectangle beside a recess mouth, and a recess whose mouth's rim is split between two coplanar faces
(a seam crossing the drawn shape leaves each face owning part of the rim as a notch). Filling those
mouths is refused for the same reason. `splitFaceByPolygon` rejects them as disconnected because
the opening's loop is its own component of the planar graph (`6 of 10 points disconnected` in the
trace). The answer is for the ring's hole to become the union outline of opening and shape, which is
roadmap item 5. A speculative pass that skipped the touching face and went on to the ring was
implemented and reverted: the trace showed the ring is still refused, so it only added a no-op
rebuild per attempt.

**Tilted faces, checked after a report that the rectangle tool would not create one on an extruded
figure with a missing face.** Eight extruded profiles were tried — slanted trapezoids, a slanting
parallelogram, an L, a triangle, a stepped profile, two of them rotated in the ground plane. For
each 4-corner face the fuzz removed the face (a free rim) and separately drew a half-size patch on
it, pushed that in 0.2 m (a mouth) and filled it, from nine camera angles: 810 attempts, 17
failures. Every failure is at a steep orbit where the clicked corner does not reach the snap
(`clicks=0/0`, no face added, mesh still valid); at the default and mild angles both the free rim
and the recess mouth on a tilted plane fill, through the tool and through `addFace`. For the
record, `projects/1.wb` is the repository's version 3 fixture the loader has always refused (line
24: its coincident faces weld into edges with 3–5 faces), so it is not a reproduction either. The
report needs the actual figure; a current `.wb` can be loaded with `loadDocumentFile` and driven
headlessly.

**The report itself — a drag, not a click.** The saved `projects/tilt.wb` (a current version 10
file) has two open ramps, and both fill through the tool when its corners are clicked, at every
camera distance and angle. The gesture was the problem: `Viewport::mouseReleaseEvent` committed a
press-drag-release for a circle, a polygon and an arc, but not for a rectangle, so dragging a
rectangle across the ramp left the preview on screen and never made the face. The release now
commits a rectangle too, using the same `hasCorner()` check the other drag tools use. New
`ui_test` coverage sends the real viewport a press, a move and a release over a box top and asserts
the face appears; it fails without the change and passes with it. All 11 checks pass.

**Correction after the labelled retest.** The earlier "both fill" claim counted an added face, not a
covered hole. Driving the real `RectangleTool` over every open rim in `projects/tilt.wb` (six rims,
three camera angles, two corner clicks) shows the ramps' and the notch's rims are **not planar
rectangles**: the upper ramp has a 7-corner rim and the lower ramp 6, each a profile step (a short
vertical strip plus the slant), and the third gap is a 40 x 40 hole in the x = 0.667 wall plus a
tilted strip, 6 corners, non-planar. Two clicks therefore build a rectangle on whatever plane
inference falls back to (the wall behind, because `rimPlaneAt` skips non-planar rims) and the
result is a twisted quad that does not cover the hole, or a refusal. The same run on the three
small square rims: one adds nothing (the rectangle lands on existing geometry), one adds a skewed
quad, one is refused. Given the exact boundary loop, `Document::addFace` fills every one of the
seven planar pieces (45 -> 46, mesh valid), so the geometry kernel is not the blocker; the tool's
opening path is. Session 246 fills an opening along its own rim instead of insisting on a
rectangle, which was roadmap item 5's remaining work.

**Limits:** a rectangle started or ended mid-edge of an opening still does not cover it; the
opening match only runs when the drawn corners lie on the rim. Tracing a rim with the line tool
still does not fill an opening whose rim is already two-sided; only the rectangle path closes that
shape. The `addFace` scan itself is the late whole-mesh pass that only runs on a refusal.

## Session 244 — the installer job's failure was a stale re-run

**Asked:** make the Windows installer job pass so an installer could be downloaded to test the
touchpad.

The job was failing at `Package`, and that is the commit before session 243's fix. The failing run
(`48219766125`) is a *re-run* of `e5354c5`, which reuses that commit; the run for `f168d2e` itself
(`48221441141`) skipped `installer` because it was a push to `dev`. So nothing new is broken — the
check was pointed at the old tree, and the escaping fix has never been exercised.

**Verified the fix produces a real installer.** Reproduced CPack's NSIS generation in a scratch
project under `build/` that copies the Windows CPack block verbatim from `CMakeLists.txt`:

- On `e5354c5` the block gives `cpack` the same failure as the job: `Syntax error in cmake code at
  .../CPackConfig.cmake:25 ... Invalid character escape '\W'`, then `CPack Error: CPack package
  project name not specified`.
- On the current block `CPackConfig.cmake` reads back cleanly, and the generated script has the
  intended commands verbatim (`CreateShortCut '$SMPROGRAMS\Workbench.lnk' ...`, the four `WriteRegStr
  HKCR` lines including `'"$INSTDIR\bin\workbench.exe" "%1"'`, and the two `DeleteRegKey` lines).
- `makensis` 3.11 compiled that script to completion and printed `Output: ...exe`, so the NSIS
  commands are syntactically sound; the earlier failure was in CPack's config, not the installer.

The runner image has CMake 4.1.2, and local CMake 4.5.1 writes `CPackConfig.cmake` values the same
way (raw, hence the need for those escapes), so the local reproduction matches the job.

**Not verified:** a Windows run of the fix. Trigger `build` with *Run workflow* on `dev` (or push to
`main`, or tag `v*`) rather than re-running the old run: re-running reuses its commit.

**Landing page images.** `site/workbench/index.html` referenced `images/icon.png`, `images/01.png`
and `images/02.png`, but no `images/` directory was ever committed, so publishing would have shipped
a missing favicon, logo and both screenshots. Copied the three from `docs/images/` (`logo.png` used
as `icon.png`); every local reference in `site/` now resolves.

The site is published from `GanPB/GanPB.github.io` (`main`, Pages "deploy from a branch", root).
Checked from here: `https://ganpb.github.io/` serves the redirect page, `https://ganpb.github.io/workbench/`
serves the landing page with its canonical URL, and the two screenshots, the icon, `sitemap.xml`
and `robots.txt` all return 200. Not done: Search Console / Bing submission, the app repo's
Website field, and a README link — all account actions. The favicon is still the 5000×5000
`logo.png` (265 KB).

## Session 243 — escape NSIS commands in CPack config

The Windows installer job reached CPack but `makensis` failed. Its log showed CPack's generated
`CPackConfig.cmake` had malformed `CPACK_NSIS_*` values: embedded quotes broke the `set()` arguments,
and Windows path separators such as `\Workbench` were parsed as invalid CMake escapes. Escaped
the backslashes and quotes in the four NSIS command settings before including CPack.

**Verification:** `git diff --check` passes. The Windows package job has not yet been rerun, so
successful NSIS packaging remains unconfirmed.

## Session 242 — component names, and the panels

**Asked:** components should have unique names; the collections card's Select, Rename and Remove
buttons should go (click selects, double-click renames, a row control removes); a crash when
creating a component; what Copy with Move is for; and whether groups should be removed now that
components exist.

**Names.** `Document::uniqueComponentName` suffixes a duplicate with " 2", " 3" ... and compares
case-insensitively. `createComponent` and `renameComponent` both go through it, so the rule holds
for the dialog, the save loader and any future caller.

**Card.** The three buttons are gone. A click on a row selects its faces, a double-click opens the
rename dialog with the current name, and a ✕ control at the right of each row removes that entry.
The row is a small widget (label plus control) rather than a second column, so the list stays one
list and the selection highlight still works.

**Crash.** Not reproduced headlessly: `ui_test` calls `Document::createComponent` directly and the
kernel path is covered. The one structural suspect was the context menu's Make Component action
opening a modal name dialog from inside `QMenu::exec`'s nested loop; that connection is now
`Qt::QueuedConnection`, so the menu finishes first. This needs a real report — which action, which
platform — before it can be called fixed.

**Not done:** removing groups. They are not identical to components: a group is only a named
selection set, while a component also carries an editing context (`beginComponentEdit`) and its own
section of the saved file. Components can replace groups everywhere, but deleting groups touches
the document, save format, selection, panel, menus, translations and tests, and is worth its own
session.

## Session 241 — two pointer devices again

**Asked:** why the pointer list had two mice, and to keep exactly two devices, mouse and touchpad.
It had a third, **Mouse (smooth scrolling)**, added in session 240 as an explicit way to say "this
wheel reports fine deltas, do not read it as a pad's stream". The user is right that it is clutter.

**What changed.** `SmoothMouse` is gone from the enum, the stored keys and the dialog. The device
choice is now the whole rule expressed in the code: **Mouse** zooms on anything — a whole notch, a
fine angle, or a pixel-only scroll at the one-notch-per-40-pixels rate — and **Touchpad** reads a
stream as the two-finger gesture. A whole notch still zooms under Touchpad so a laptop with a mouse
plugged in keeps its wheel. The delta-shape detection that used to override the setting (a fine
angle meant swipe even at Mouse) is gone with it: a saved `smoothMouse` value loads as a plain
mouse.

**The trade, stated plainly.** A Windows precision touchpad sending a stream of 1-unit angle deltas
is now read as a mouse unless Touchpad is selected, because the two cannot be told apart reliably.
Previously the heuristic covered that case at the cost of a smooth-scrolling mouse being read as a
pad; the two errors cannot both be avoided, and the user chose the simpler model. The Windows
touchpad user must pick Touchpad once; it is saved.

**Verified:** build clean, no warnings; `ctest` **11/11**. `ui_test` now holds the contract that a
mouse zooms on a notch, on a fine delta and on a pixel-only scroll, that a touchpad's fine and pixel
streams swipe, that a notch zooms even under Touchpad, and that the dialog offers exactly two
devices. The manual Windows-touchpad path is not re-tested on hardware here.

## Session 240 — copy and paste for geometry

**Asked:** the context menu offered Copy but no Paste. Copy there armed the Move tool in copy
mode, which duplicates only while you drag, so there was nothing a paste could use.

**What changed.** `Document` gained an internal clipboard of `ClipboardFace` records — boundary
loops as world positions plus colour and finish — filled by `copySelectionToClipboard()` and
replayed by `pasteClipboard(delta)`, which builds on a copy of the mesh and commits only when every
face is accepted, then records one undo step and selects the copies. Positions rather than vertex
indices mean a copy survives edits and undo made before the paste, and a zero-length offset is
refused so a paste cannot land on top of its source. `clipboardBounds` lets a paste be placed
around the copy's own size.

**In the window.** Edit → Copy (Ctrl+C) and Edit → Paste (Ctrl+V), enabled from the selection and
the clipboard and refreshed whenever the selection changes. Both shortcuts are `WidgetShortcut` on
the viewport, so Ctrl+C inside the measurements box still copies text rather than faces. The
context menu now offers Copy, Paste, and Copy with Move — the old copy-mode gesture, kept because
placing a duplicate against existing geometry with inference is what it is good at. Paste lands
under the cursor on the ground, keeping height; with no usable cursor it goes one width beside the
original. Spanish entries cover the new strings.

**Verified:** build clean, no warnings; `ctest` **11/11**. `tools_test`'s `copyAndPasteGeometry`
draws a square, copies it, edits the document in between, refuses a paste in place, pastes beside
it, checks the area doubled and the mesh validates, checks the clipboard bounds, undoes and redoes
the paste, and checks that copying nothing empties the clipboard. The cursor placement path in
`Viewport::pasteClipboard` was not exercised: it needs a window and a pointer, which `ui_test`
does not drive.

## Session 239 — canonical remote, green CI, and a landing page

**Remote.** The repository was renamed to `GanPB/workbench-3d`; `origin` now points there and
`git ls-remote` confirms `dev` at `80194ae`. The `GanPB/Workbench` links in README, PRIVACY and
CODE_SIGNING were updated to the canonical name.

**CI.** Run #81 (`15ae220`), #82 (`441db05`) and #83 (`fa213c5`, the rename) all completed
successfully, Linux, Windows and sanitizers jobs included. #84 (`80194ae`, the disclaimer) was still
running when this was written; check <https://github.com/GanPB/workbench-3d/actions> before assuming
it passed.

**Landing page.** `site/` holds a static page ready to publish as the root of a `GanPB.github.io`
user-site repository: `index.html` redirecting to `workbench/`, the page itself with title, meta
description, Open Graph tags, JSON-LD `SoftwareApplication`, screenshots, downloads, a modest
comparison table and a FAQ, plus `robots.txt`, `sitemap.xml`, `.nojekyll` and a `README.md` with the
publishing steps. A separate repository could not be created from here: there is no `gh` CLI and no
API token, and `GanPB.github.io` does not exist yet (`git ls-remote` returns *Repository not
found*). The page could not be rendered in a browser on this machine; it was checked by parsing the
HTML (balanced tags), validating the sitemap, and confirming every referenced local asset exists.

**Together.** The page claims Windows 10/11 and Linux x86_64, no macOS, no SketchUp/DWG import,
STL/OBJ export, MIT, and an early state — all true of the tree this session. It repeats the README
disclaimer and adds a trademark line (SketchUp is Trimble's, no affiliation), which the README does
not have.

## Session 238 — the product is called Workbench 3D

**Asked:** rename to *Workbench 3D*, after the search discussion: "Workbench" alone collides with
the GNOME Workbench, FreeCAD's workbenches and a pile of benchmark suites, so the product needs a
name it can be searched for.

**What changed (visible).** Window titles (start window and document, including the `— Workbench 3D`
suffix), the start window's heading, version line and logo's accessible name, the About box and its
menu entry, message-box titles, open/save dialog titles and the `.wb` filter, the language-change
notes, the About HTML, the Spanish table for every one of those strings, the Linux desktop entry's
`Name=`, the MIME comments, the NSIS Add/Remove Programs display name and the `.wb` type
description, the STL/OBJ export headers, the "not a Workbench 3D file" load error, and the README,
USER_GUIDE, BUILDING, WINDOWS, CODE_SIGNING, PRIVACY, PROJECT_GUIDE, ROADMAP, RELEASING and AGENTS
prose.

**What deliberately did not change.** The executable `workbench`, the `.wb` extension, the
`Workbench.Document` registry key, `applicationName`/`organizationName` (so the settings directory
`~/.config/Workbench` and `HKEY_CURRENT_USER\Software\Workbench` stay, and so does WM_CLASS — which
is why `StartupWMClass=Workbench` and the `.desktop` filename are untouched), the CMake project
name and `CPACK_PACKAGE_NAME` (so `Workbench-X.Y.Z-*` artefacts keep their names and an update
replaces an earlier install instead of sitting beside it), `CPACK_NSIS_PACKAGE_NAME`, the install
directory, and the internal `wb` namespace. This boundary is written into `PROJECT_GUIDE.md` §1 so
a later session does not "finish" the rename and break the association and saved preferences.

**Verified:** GCC build clean, no warnings; `ctest` **11/11**, `language_test` included (the
product name is still deliberately absent from the Spanish table, which now checks for
`Workbench 3D`). Nothing visual was inspected: no screenshot of the new titles was looked at, and
the NSIS display name has not been installed.

**Open:** the GitHub repository is still `GanPB/workbench`; renaming it is an account action, and
the remote URL and the `GanPB/Workbench` links in the docs follow it (GitHub redirects until then).
A landing page still does not exist.

## Session 237 — marker looks, and equal lengths on purpose

**Asked:** improve how the snap markers look, and do something about two lines eyeballed to the
same length not being exactly equal. The rectangle tool is explicitly to be left as it is, so it
was not touched.

**Markers.** Every inference now draws the same way: a disc in the snap's own colour inside a thin
dark ring, a little larger than before. The ring is what makes a marker read on both the pale grid
and a dark finished face; the colour alone either washed out or lost its edge. The old three-axis
cross for axis/face/parallel snaps is gone — it turned with the view and read as geometry, while a
camera-facing disc survives an orbit unchanged.

- The overlay primitives and the marker moved to `src/render/Overlay.h`, so the viewport and the
  render check build the same shape. `kSnapMarkerPixels` is 4.5 and the ring is 1.2 px.
- `render_smoke` now samples the marker it draws: amber centre `194,110,15` and ring `25,28,33`
  five pixels out. A marker without its ring fails the check rather than merely looking worse.

**Equal lengths.** `LineTool::pickedEndpoint` rounds the picked distance from the anchor to a whole
millimetre, which makes two segments eyeballed to the same length come out identical. It is
**opt-in**: **Preferences -> Camera -> Drawing -> Round picked line lengths to whole millimetres**,
stored as `input/lengthRounding` and off until chosen. It became a setting rather than a default
because the first version rounded everything and broke an existing expectation — a triangle drawn
by three clicks came out at area 1.9997 instead of 2 — so a silent rule was moving free-picked
geometry by up to half a millimetre. A point snapped to a vertex, midpoint, edge, crossing or guide
is never moved, and a typed length is never rounded; both are asserted.

**Verified:** GCC build clean, no warnings; `ctest` **11/11**, `render_smoke` and the two screenshot
runs included. `tools_test`'s `eyeballedLengthsLandOnWholeMillimetres` checks three things: with the
setting off a picked length is left as drawn (0.03097 m), with it on two segments eyedropped to
30.97 and 31.22 mm both measure exactly 0.031, and a line drawn to a placed point keeps its exact
length. `ui_test` checks the checkbox starts off and is what the dialog returns.

**A whole wheel notch always zooms.** Reported after the marker work: the wheel orbited or panned,
and only Ctrl + wheel zoomed. The cause was the swipe mapping swallowing the wheel whenever the
pointer device was set to Touchpad — which is where someone who uses a pad and a mouse leaves it —
so the wheel took the pad's gesture. `Viewport::wheelEvent` now checks a whole notch first: an
angle delta that is a whole number of 120s is a wheel, whatever device is selected and whatever
pixel delta comes with it, and it zooms. A pad's swipe never arrives as a whole notch, so its
gesture is unchanged; a stream still takes the swipe mapping, including on the Mouse setting, which
is what keeps a Windows road-warrior touchpad working.

`ui_test` now asserts the direction of a mouse notch (up decreases the distance, down increases
it) rather than only that the distance moved, and asserts that a notch still zooms with Touchpad
selected. The pointer preference's tooltip says so too.

**Mice with smooth scrolling.** A wheel whose driver sends fine or pixel-only deltas was still read
as a pad's stream, so it panned or orbited instead of zooming. Splitting the two by the size of the
delta was tried first and rejected: `ui_test` already holds the contract that a pixel-less fine
stream is a pad at the pixel rate, and Windows precision touchpads have no other signal, so any
threshold would regress the bug fixed in session 234. The device list now has a third entry,
**Mouse (smooth scrolling)**: every scroll from it zooms, at the notch rate for pixels, and it
never takes the swipe mapping. `smoothMouse` is the stored key; the swipe row stays hidden for it.
`ui_test` checks the fine-angle and pixel-only cases zoom, and that the dialog offers and returns
the third choice.

**Open, unexplained:** drawing a **31 mm** line from the origin to a point placed at
`(0.031234, 0, 0)` added no loose edge — the click snapped to the point (kind `Point`, the right
position) and the document stayed empty. The same test at 1.03 m passes, and 2 m already passed in
`lineSnapsToAStandalonePoint`, so it looks like a short-segment case rather than the rounding rule.
It was found by a test written for this change and not chased; the next session should reproduce
it with a plain line tool call, `Document::addEdge` returning false on a 31 mm segment in an
otherwise empty document.

**Limits:** the markers were judged from `render_smoke`'s pixels, not on a display with a real
model behind them, and the 100% / 200% scaling of the marker ring is only inferred from its
pixel-size construction. The rounding preference has not been used by hand on a drawing.

## Session 236 — addFace's contract, and the raster assets at any ratio

Follow-up to 235, taking the next two roadmap items and a cross-platform pass.

**4. `addFace` honesty — already true, now tested where it used to fail.** The roadmap's scenario
(records from sessions 214 and 216) is a rectangle in a wall's plane above a box: reported as added
while the face count and area stayed the same. `tools_test`'s `addFaceReportsOnlyWhatItAdds` already
exercised it and passes, so the code was fixed in one of those sessions and the roadmap entry was
stale. The test was widened to the three adjacencies the entry describes: above the box (add or
honest refusal), beside the wall sharing its vertical edge (the edge already carries two faces, so
the third is refused), and crossing the wall's top edge. All three assert `addFace`'s return equals
whether the model changed, and `validate` is clean after each. The crossing shape is still not
created — that is item 5, and it is now refused **honestly**, which is the difference this item was
about.

**14. Raster assets at the display's pixel ratio.** The startup tile built a 46 px pixmap and let Qt
upscale it, so the mark softened at 125%, 150% and 200%. `StartWindow` now keeps the cropped mark at
its original resolution and draws it at `devicePixelRatioF()`, and rebuilds it on
`ScreenChangeInternal` / `DevicePixelRatioChange` (`event()` override, with the second type guarded
for Qt 6.4). `Viewport` rebuilds the crosshair cursor on the same two events, since that is also a
bitmap built for a ratio. The window icon needed nothing: it comes from the 256 px artwork and Qt
scales an `QIcon` from the largest pixmap it has.

**Verification of the ratio work:** `screenshot_check` now finds the `startLogo` label and asserts
the pixmap is non-null and carries the window's ratio, and a second registered test,
`screenshot_check_2x`, runs the same binary under `QT_SCALE_FACTOR=2`, writing its images as
`*@2x.png` so the two runs never share a golden. The 2x start window was looked at: the mark is
sharp, where before it was an upscaled 46 px copy.

**Cross-platform pass.** The suite was built and run with Clang as a second compiler in
`build-clang` (11/11) as a stand-in for the MSVC job this machine cannot run; it flagged one unused
lambda capture in the touchpad test added in session 234, which is fixed. There is no MSVC, no MinGW
toolchain and no Windows SDK here, so the Windows-only paths — `MoveFileExW` in `saveDocumentFile`
and the NSIS registry keys for `.wb` — remain unexecuted and rest on documentation. Everything this
session added is plain C++20, `std::filesystem` and Qt, with no platform-conditional code except the
guards already listed.

**Verified:** GCC build clean, no warnings; `ctest` **11/11**; Clang build clean apart from two
pre-existing `-Wstring-concatenation` notes in `LucideIcons.cpp` (untouched by these sessions), with
`ctest` **11/11** as well. `git diff --check` clean.

**Limits:** the `@2x` images have no committed goldens yet, so the 2x run is an assertion-and-artifact
step for now. Nothing here was seen on Windows or on a physical scaled display: the 2x render is
offscreen at a forced `QT_SCALE_FACTOR`, which exercises the ratio arithmetic but not a real
monitor's switch.

## Session 235 — the roadmap's durability and feedback floor

**Asked:** work through `docs/ROADMAP.md`, as many items as fit. Six landed — 1, 2, 3, 6, 7 and
11 — and they are deleted from the roadmap rather than left ticked there. Items 4, 5, 8, 9, 12, 13
and 14 were not attempted; see *What is left* below.

**1. Atomic saves.** `saveDocumentFile` writes `<path>.tmp` and replaces the target with it only
once the whole document is there, so an interrupted save leaves the previous file whole. On Windows
the replace is `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)` because
`std::filesystem::rename` refuses to overwrite there; elsewhere it is `std::filesystem::rename`,
which replaces atomically on POSIX. A failure at any point removes the temporary file.
`io_test`'s `aFailedSaveKeepsTheOldFile` puts a directory at the temporary path, so the write fails
before a byte reaches the target: the call returns false, the old file still loads with its faces
and its labels, and a retry with the path free leaves the replacement on disk with no `.tmp` left.

**6. Export STL and OBJ.** New `src/io/export_mesh.{h,cpp}` (Qt-free, stream-based like the save
format): binary STL, little-endian written by hand rather than by copying a struct, and Wavefront
OBJ with one normal per triangle. Both carry the triangles `wb::triangulate` already produces, in
metres and Z-up; an empty model is refused rather than written as an empty file. `File > E&xport…`
asks for a name and takes the format from its suffix, falling back to the chosen filter when the name
has none. `io_test`'s `exportRoundTrips` exports the 2 x 3 quad, parses both files back and checks
two triangles of 50 bytes each, six OBJ corners, one normal per triangle, and the bounding box.

**7. The `.wb` file type.** `resources/linux/workbench.xml` defines `application/x-workbench` with a
`*.wb` glob, the desktop entry names it in `MimeType=` (next to the `%f` it already had), and CMake
installs the XML to `share/mime/packages`. On Windows the NSIS installer writes `.wb` →
`Workbench.Document`, the document's `DefaultIcon` from the executable, and the open command, and the
uninstaller deletes both keys.

**11. Checksums.** The `release` job writes `SHA256SUMS.txt` over exactly the downloaded artifacts
before `gh release create dist/*`, so the file is published beside them. The README says both how to
check it (`sha256sum`, `Get-FileHash`) and that the builds are unsigned.

**3. A large-model guard.** `perf_test` now builds a 1,020-face wall and puts a ceiling on each of
the four costs that follow the document rather than the screen. Debug figures from this session, the
baseline for item 13:

| Cost on 1,020 faces | Measured | Ceiling |
|---|---|---|
| build, one face at a time | 3,297 ms | 30,000 ms |
| add one face | 5.3 ms | 3,000 ms |
| pick one face | 0.4 ms | 200 ms |
| one push/pull | 13.2 ms | 3,000 ms |
| one undo step | 5.5 ms | 3,000 ms |

The add and the undo are both the per-edit whole-model snapshot, as the 600-face note already says.

**2. A screenshot check for the shell.** New `tests/screenshot_check.cpp` and target: it builds the
start window, the main window and the preferences dialog, grabs each hidden widget offscreen and
writes `start-window.png`, `main-window.png` and `preferences.png` into `build/screenshots`. CI
uploads that folder on every run, including a failing one. When a golden of the same name is
committed under `tests/screenshots`, the same run compares it (mean channel difference under 2 and
fewer than 2% of pixels moved by more than 16 levels each), so committing a looked-at image turns
the artifact into a check. **The first render found a real gap in the harness:** the start window's
logo comes from the resource system, which was attached only to the `workbench` target, so the check
showed a blank white tile. `WORKBENCH_IMAGE_RESOURCES` is now added to `ui_test` and
`screenshot_check` too, and the mark appears in the tile afterwards.

**Verified:** build clean, no warnings; `ctest` **10/10** including `render_smoke` and the new
`screenshot_check`. The golden path was A/B'd: an image of the wrong window seeded as
`tests/screenshots/main-window.png` fails the size check, and removing it passes again. `cmake
--install` into an empty prefix lays out the desktop entry and `share/mime/packages/workbench.xml`;
`desktop-file-validate` and `xmllint` are clean on both. The three screenshots were looked at; the
main window's canvas is empty in them because the viewport only makes a GL context when it is shown
and `QWidget::grab()` cannot show it.

**Limits:** the Windows half of items 1 and 7 was not executed — no Windows toolchain or machine
here, so `MoveFileExW`, the NSIS registry keys and the uninstall path rest on the platform
documentation. No goldens are committed yet, so the screenshot check is an artifact step today;
`QStandardPaths::setTestModeEnabled(true)` keeps the start window's recents empty for it. The perf
numbers are this machine's Debug build, and the instrumented job still reports without applying the
ceilings.

**What is left, and why:** 4 and 5 are kernel topology work (`addFace` honesty, a rectangle crossing
a face's edge) that needs its own careful session rather than a slice of this one; 8 and 9 are
content (dimensions, section planes); 12 is a product decision, not a task; 13 is the performance
debt the new baseline in item 3 now measures; 14 needs a screenshot at a device pixel ratio of 2.

## Session 234 — a pixel-less swipe read at the pixel rate

**Reported:** on Windows, the plain two-finger swipe is usable but Shift + swipe and Ctrl + swipe
barely move the view — they work, but need a lot of swiping. The same laptop on Linux is fine.

**Cause:** session 231 made a Windows touchpad (no `pixelDelta`, a stream of single-unit angle
deltas) take the swipe path, but read that stream at forty pixels to the notch, so one sample is a
third of a pixel of travel. Over a whole swipe that is a few pixels of pan and a fraction of a
notch of zoom, against an orbit base that still turns a visible degree or two — which is exactly
the reported shape: the base looks right, the modified motions crawl. The pixel path Linux takes
(`pixelDelta`) is one pixel to the pixel, so the two platforms were three times apart.

**Changes (`Viewport::wheelEvent`):**

- A stream that carries no pixels is now read at **one angle unit to the pixel**, the rate the
  pixel path already uses, so a Windows swipe moves the view as far as the same travel does on
  Linux. A stream of whole notches — a device that reports them, which the Touchpad preference
  covers — keeps the forty-pixels-to-the-notch rate.
- The zoom action turns both axes into camera pixels with `sx`/`sy` like the pan and the orbit
  already did, so a scaled display (a 125% or 150% Windows laptop) no longer zooms at a different
  rate from the way it slides.

**Verified:** build clean, no warnings; `ctest` **9/9**, `render_smoke` included (this session had a
display). Two new `ui_test` checks compare the same 30-event travel delivered as pixels and as a
pixel-less angle stream: a Shift swipe pans the same distance and a Ctrl swipe zooms to the same
distance. A/B against the forty-pixels-to-the-notch reading fails both.

**Limits:** not tried on Windows hardware — the diagnosis rests on the report and on Qt's Windows
plugin filling only `angleDelta` for a touchpad. One unit to the pixel assumes a Windows stream of
single-unit samples; a driver that reports 40-unit chunks will now read three times brisker than
before, and the camera speeds in Preferences scale every one of these motions. The orbit base is
correspondingly three times faster on Windows than it was in session 231, which is the rate Linux
has been using all along.

## Session 233 — align main with dev

Replaced the local `main` branch pointer with `dev`, so both branches now reference commit
`fa211be`. Preserved the former local `main` at `main-before-dev-20261208`; `origin/main` already
pointed at the same commit as `dev`, so no remote update was required.

**Verified:** the Debug build succeeds; 8/9 tests pass. `render_smoke` could not create a GL
context because this environment has no display and `xvfb-run` is unavailable.

## Session 232 — the roadmap, and the unsigned builds

**Asked:** a review of the program (what to improve, what to add) written down as tasks future
sessions can pick up, and specifically what can be done about the SmartScreen warning on the unsigned
Windows builds.

**Changes:** new `docs/ROADMAP.md` — fourteen numbered items with the order, why each one matters,
the files it lands in and how it is verified. It is required reading in `AGENTS.md` and linked from
the README. Its ordering rule is that correctness and the feedback loop come before content: atomic
saves, a shell screenshot check, a large-model performance guard, the `addFace` false positive
recorded in sessions 214 and 216, and the rectangle that crosses its face's edge, all ahead of
export, file association, dimensions, section planes and component instancing.

**Signing finding:** an EV certificate no longer bypasses SmartScreen. Microsoft's Trusted Root
Program dropped the EV-specific OID in 2024, so reputation now accrues from the file hash and a
consistent publisher identity instead of from the certificate class; unsigned files rebuild it for
every new hash. `docs/RELEASING.md` records this, and task 10 compares the options — SignPath
Foundation (free for OSS projects, their name on the signature, manual approval per release),
Certum's open-source certificate (~€49–69 a year), Azure Artifact Signing (~$9.99 a month, but
individuals only in the US and Canada), SSL.com OV with eSigner (~$309 in year one) and a Microsoft
Store listing (free, no warnings for Store installs only). The recommendation is SignPath Foundation
first, with Certum as the fallback if unattended signing becomes necessary.

`docs/CODE_SIGNING.md` was added afterwards: it is the policy statement the SignPath application asks
for (what is signed, who approves each request, how to verify a download, and the rules that keep a
key out of this repository). It states plainly that the builds are unsigned until the application is
accepted.

**Signing wiring:** the `installer` job now signs through SignPath Foundation — it uploads
`workbench.exe`, has it signed, copies the signed file back before CPack so both the installer and
the portable zip carry it, then signs the NSIS installer and fails the job when the signature is
missing or invalid. All six signing steps are conditional on `vars.SIGNPATH_ORGANIZATION_ID`, so the job
behaves exactly as before until the dashboard exists and the values listed in `docs/CODE_SIGNING.md`
are set. What cannot be done from a session: the application itself (real name, email, code of
conduct, MFA), the dashboard configuration, and the two approvals each signed release needs. The
workflow parses (checked with `js-yaml`); its steps were not run, since this machine has no Windows
runner and no SignPath account.

**Privacy statement:** `docs/PRIVACY.md` answers the privacy policy URL the same application asks
for. It says nothing leaves the machine and names the four things kept locally — project files and
their `.wb.bak` recovery copy, the recent list, the preferences, and the cached previews — with where
each lives and how to delete it. The claim holds because `src/` contains no socket, HTTP client,
`QUrl` or `QDesktopServices` call at all (searched).

**Branches:** `dev` was merged into `main` with `--no-ff` (`a449dba`), and `main` builds clean with 9/9
passing after the merge. Both branches are pushed.

**Next move:** the SignPath application was submitted on 8 December 2026, so the code side is waiting
on their review. When the acceptance email arrives, work through *After acceptance, in order* in
`docs/CODE_SIGNING.md`; every step there is a checkbox and the order matters, because adding
`SIGNPATH_ORGANIZATION_ID` before the dashboard exists makes pushes to `main` fail. Nothing else is
waiting on the code side.

**Verified by CI (the run on `db1202d`, reported by the maintainer):** the `linux`, `windows`,
`installer` and `sanitizers` jobs all passed. That closes the one change in this batch that had never
been executed anywhere: `rc.exe` compiled `resources/windows/workbench.rc`, so the icon resource
builds with the `INCLUDE_DIRECTORIES` fix, and the whole Windows path — Qt deploy, CPack, NSIS — runs
green. What is still unseen is the icon's appearance in Explorer, the taskbar and a Linux dock.

**Release glob fixed:** the two intermediate signing artifacts are named `signpath-*`, not
`workbench-*`. The `release` job publishes every artifact matching `workbench-*`, so the old names
would have put the unsigned installer and the unsigned `workbench.exe` on the release page beside the
signed ones, with an undecided winner on the colliding filename.

**Verified:** documentation only, no code changed and no build or test run this session. The signing
facts come from Microsoft's code-signing and distribution-status pages, SignPath's terms and
SignPath's GitHub integration documentation, all read on 8 December 2026.

## Session 231 — Windows touchpad swipes, and the program's own icon

**Reported:** on Windows the touchpad is far slower than on Linux and "barely moves"; Shift + swipe
and Ctrl + swipe do nothing there; and the supplied logo does not appear as the program's icon in
Windows.

**Cause (touchpad):** Qt's Windows plugin never fills `QWheelEvent::pixelDelta()`. It passes an empty
pixel delta and the raw `WM_MOUSEWHEEL` distance as `angleDelta` (in
`qwindowspointerhandler.cpp`, `translateMouseWheelEvent`). A Windows precision touchpad then reports
its scroll as a stream of single-unit angle deltas, with a notch being 120 — Microsoft documents
that stream as the default "ultra-high precision" behaviour. Session 227's smooth-gesture detection
keyed on `pixelDelta()` alone, so on Windows the touchpad never reached the swipe path: each event
zoomed by a 1/120th of a notch ("barely moves"), Shift quartered that to almost nothing, and the
wheel path below ignores Ctrl, so the modified swipes did nothing at all.

**Changes:**

- `Viewport::wheelEvent` also reads an angle delta that is not a whole number of notches as a smooth
gesture, so a Windows touchpad takes the swipe mapping (the base action from Preferences, Shift and
Ctrl for the other two) even when the device preference is left at Mouse. The rate is unchanged —
forty pixels of gesture travel to the notch — and is now named `kSwipePixelsPerNotch`.
- Windows icon: `resources/windows/workbench.ico` (16 to 256, built from `docs/images/logo.png`
with the mark cropped out of its white margins the way the startup tile crops it) and
`resources/windows/workbench.rc`, compiled into the executable for `WIN32` in `CMakeLists.txt`.
Windows takes a program's file, Start-menu and shortcut icon from the `.exe` resource and never from
`setWindowIcon()`, which only reaches the window and the running app's taskbar button. The `.rc`
names its icon by a bare file name, and since `windres` resolves that against the `.rc`'s own
directory while `rc.exe` resolves it against the working directory (the build tree), the build hands
the directory over explicitly rather than relying on either behaviour.
- The crop is centred on the mark's own bounds. The first pass took those at a nearly-white
threshold, which caught a faint line above the head and left the mark 52 px from the top against
21 px from the bottom at 256, so the bounds now come from real ink. Measured in the shipped file:
42/43 px left and right against 22/21 px top and bottom at 256, and 21/21 against 11/11 at 128.
- The startup tile had the same fault from the other side. `StartWindow` found the mark with
`qGray < 96`, which caught little more than the ear and the nose, so the light fur lines fell outside
the crop and the mark sat 3 px from the top against 1 px from the bottom of its 46 px tile, touching
the bottom edge. It now uses the same any-ink threshold as the icons. Measured on a rendered window:
the ink sits 7/7 px from the left and right and 4/4 px from the top and bottom, sharing the tile's
centre to the half pixel.
- Linux desktop integration, so the same mark reaches the application menu, the dock and a Wayland
session: `resources/linux/workbench.desktop` (`Icon=workbench`, `Categories=Graphics;3DGraphics;`,
`Exec=workbench %f`, `StartupWMClass=Workbench` — the WM_CLASS class Qt builds from the application
name) and `workbench.png` at 32, 48, 64, 128 and 256 in the hicolor theme, installed to
`share/applications` and `share/icons/hicolor/<size>/apps` for `UNIX AND NOT APPLE`. `main.cpp`
also sets `QGuiApplication::setDesktopFileName("workbench.desktop")` on Linux, the app id a
Wayland session and a KDE or GNOME dock use to find the entry and group the window under it.

**Verified:** build clean, no warnings; `ctest` **9/9**, `render_smoke` included (this session had an
X connection). `desktop-file-validate` is clean, and `cmake --install` into an empty prefix lays out
`bin/workbench`, `share/applications/workbench.desktop` and the five icon sizes.

Three new `ui_test` checks drive a single-unit angle stream while the device is set to Mouse: it
orbits instead of zooming, Shift + it pans, Ctrl + it zooms. A/B against the previous `wheelEvent`
fails the first two; the Ctrl check passes either way, because the wheel path zooms with any
modifier, so it guards the outcome rather than the cause. The icons were extracted from the shipped
files and looked at (the `.ico` at 256 and the hicolor PNGs at 256 and 32), but none were seen in
Windows, or in a Linux menu or dock. The startup tile was rendered through `ui_test`'s own window
(`QWidget::grab()` under the offscreen platform) and measured before and after the crop change.

**Limits:** nothing here was tried on Windows hardware or a real touchpad; the touchpad diagnosis
rests on Qt's Windows plugin source and Microsoft's precision-touchpad documentation. The new `.rc`
could not be compiled on this machine (no Windows toolchain); CI compiled it afterwards, so the
resource builds, but the icon has not been looked at in Explorer, the taskbar or a dock. Forty pixels to the notch is still a choice, not a measurement: Windows may now
be brisker or slower than Linux, and the camera speeds in Preferences scale it. The desktop entry
and icons were validated and installed into a temporary prefix, not into a session's data directory,
so no menu, dock or Wayland compositor has actually looked them up; whether a dock groups the window
under the entry rests on the desktop matching `StartupWMClass` or the app id. The startup tile was
judged offscreen at a device pixel ratio of one; on a scaled display the 46 px pixmap is upscaled by
Qt, which is pre-existing and was not looked at.

## Session 230 — commit check

Rebuilt the application successfully. `ctest --test-dir build --output-on-failure` passed 8/9 tests;
`render_smoke` could not create a GL context because this environment has no display server or
`xvfb-run`. The project requires this check and all other tests to pass before a commit, so no
commit was created. `git diff --check` passed.

## Session 229 — center the visible logo mark

The source logo is a large white square with the dark figure occupying only part of the canvas.
The startup window now finds the figure on a small thumbnail, crops the original image around its
visible bounds with breathing room, and scales that crop into the logo tile. This centers the mark
instead of the mostly empty source canvas. The first build caught a C++ temporary-expression
syntax error in the crop calculation; it was corrected. `cmake --build build -j2` now passes. The
startup window was not visually checked.

## Session 228 — startup logo

Added the bundled logo to the startup window header, to the left of the Workbench title. It sits in
a small rounded surface tile and scales smoothly while preserving the source image's aspect ratio.
No build or UI check was run in this session.

## Session 227 — smooth scroll detection and application logo

**Reported:** touchpad navigation feels less smooth on Windows than on Linux, and the application
needs the supplied `docs/images/logo.png` as its icon.

**Input finding:** `Viewport::wheelEvent()` only used its smooth gesture path when Preferences was
set to Touchpad. In the default Mouse setting, pixel-only wheel events were ignored. This can drop
Windows precision touchpad motion when Qt reports `pixelDelta()` without an angle delta.

**Changes:**

- Pixel-delta wheel events now use the smooth gesture path automatically. The Touchpad preference
  continues to enable that path for devices which report fine motion through `angleDelta()` only.
  Existing camera orbit, pan and zoom speeds still scale the corresponding actions.
- Bundled `docs/images/logo.png` as a Qt resource and set it as the application/window icon.

**Verified:** not run in this session. Windows hardware behavior remains to be confirmed on the
reported laptop.

## Session 226 — the wood shader fits inside an MSVC literal

**Reported:** the `windows` CI job failed with `MeshRenderer.cpp(452): error C2026: string too
big, trailing characters truncated`, while Linux and the sanitizer job were green.

**Cause:** MSVC caps one string literal at 16,380 single-byte characters; GCC and Clang do not.
`kSolidFragmentShader` in `src/render/MeshRenderer.cpp` had grown to 19,316 bytes during the
wood-and-finish rework and crossed that limit. A portability gap in one file, not a behaviour
bug.

**Fix (`src/render/MeshRenderer.cpp`):**

- The fragment shader is now three adjacent raw string literals of 9,799 / 4,499 / 5,018 bytes,
  split at GLSL function boundaries (`faceUv` | `brickColor`…`checkerColor` | `stripeColor` onward).
  The compiler joins them before parsing, so the shader source is byte-identical — checked by
  extracting the literal before and after and comparing the concatenation.
- Audited every other raw literal in the file in the same pass: `kSolidVertexShader` is 962 bytes
  and the edge, overlay and grid shaders are all smaller still, so none is near the ceiling.

**Verified:** Debug build from a clean configure, no warnings; `ctest` **9/9** (`render_smoke`
included, so the split shaders compile and link in a real GL context). The local `build/` cache
still pointed at the pre-rename `/home/gan/Workbench`, so it was regenerated from scratch.

**Limits:** the fix is aimed at MSVC's limit but was only built with GCC — there is no MSVC here,
so the `windows` job is the actual confirmation.

## Session 225 — the benchmark knows when it is instrumented

**Reported:** the repository had to pass every GitHub check before it could be released.

**Cause:** `perf_test` compares wall-clock times against fixed ceilings, and the CI `sanitizers` job
runs the whole suite under ASan/UBSan, which slows the same code four to five times over. The
check was 16.5 s against a 4 s ceiling there. The plain Linux job was nearly as bad for a different
reason: the first check measured 2.97 s locally against its 4 s ceiling, which is 1.3x on a fast
machine and far less than that on a shared two-core runner. So two of the three test jobs would go
red on a timing guard that says nothing about correctness under either condition.

**Fix (`tests/perf_test.cpp`):**

- The build detects its own instrumentation (`__has_feature(address_sanitizer)` /
  `undefined_behavior_sanitizer`, or `__SANITIZE_ADDRESS__` / `__SANITIZE_UNDEFINED__`) and, when it
  is instrumented, prints every measured value but does not compare it to a ceiling, with a line at
the top of the log saying so. The correctness checks in the file — all 600 quads added, 600 faces
held, 4000-face grid, every pick hits — still run and still fail the test.
- The two tight ceilings are now the "several times the measured Debug figures" the file has always
  claimed to use: 600 faces 2970 ms against 15000 ms (was 4000), and 200 picks 690 ms against
  6000 ms (was 3000). The welded-mesh check was already loose at 24 ms against 1000 ms and is
  unchanged. A return to scanning the whole model per call is orders of magnitude, not a few times,
  so the guard still catches what it exists for.

**Verified:** plain Debug build clean, no warnings; `ctest` **9/9**. ASan/UBSan build (the CI job's
flags) clean, no warnings; `ctest` **9/9** with no sanitizer or undefined-behaviour report, `perf_test`
now printing the instrumented note and passing at 16.5 s / 4.1 s / 0.12 s.

**Limits:** the `windows` job was not run — there is no Windows machine or MSVC here, so the raised
first ceiling (15 s) is the only thing standing between a slow `/Od` build and a red job, and that
margin is a guess. `xvfb-run` is not installed locally either; the sanitizer suite ran against the
existing X display rather than under a fresh virtual one. The `linux-package`, `installer` and
`release` jobs only run on tags or `main`, so they were not exercised; the release job requires the
tag to equal the project version, which is now **1.0.2**.

## Session 224 — the eraser takes the border with the face

**Reported:** drag-erasing did not remove everything it marked; sometimes a border was left.

**Cause:** `Document::deleteEntities` re-adds the border of every removed face as drawn lines when
no remaining face uses those segments (`keepFaceBorder`). That is deliberate for Delete on a
selection — the outline stays to draw on. The eraser used the same call, so erasing a free-standing
plate left its four edges and erasing a solid face by face left its twelve-edge wireframe.
Box-select + Delete never showed this because it also selects the border edges and passes their
segments as exclusions; the eraser skips edges whose face is marked (so a rim does not take the
wall behind it), so it excluded nothing.

**Fix:** `deleteEntities(ids, keepBorders = true)`; the eraser passes false and its faces take their
outline with them. Nothing else moves: a face of a solid shares each border with a neighbour, so
erasing one still leaves the solid standing, and Delete on a selection keeps its outline.

**Verified:** build clean, no warnings; `ctest` **9/9**. New
`tools_test::eraserDeletesTheBordersOfWhatItErases` (a plate erased by a click leaves no lines; a
cube erased face by face leaves no faces and no wireframe) fails against the previous sources with
"its border is gone with it, got 4 lines left" and "no wireframe of the box is left, got 12 lines
left". `eraserRemovesGeometry` asserted the old kept border and now expects none.

**Limits:** not seen on a display. Delete on a selection still leaves the outline of a lone erased
face, which is intentional but now differs from what the eraser does.

## Session 223 — visible eraser mark feedback during drag-erasing

- **Crimson danger mark on faces (`src/render/MeshRenderer.h`, `src/render/MeshRenderer.cpp`, `src/render/Viewport.cpp`):**
  `MeshRenderer::setFaceMarks` accepts an optional `dangerFaces` list (mark value `3`), rendered
  in the solid fragment shader with a crimson wash and stipple that overrides hover and selection.
  `Viewport` feeds `eraserTool_.markedFaces()` into `dangerFaces` while keeping `hoveredFace` as
  normal hover.
- **Crimson edges, points, text labels, drag trail, and cursor badge (`src/tools/tools.h`, `src/render/Viewport.h`, `src/render/Viewport.cpp`):**
  - `EraserTool` exposes `markedFaces()`, `markedPoints()`, `markedTexts()`, `markedGuides()`, and
    `markedCount()`.
  - `Viewport::updateOverlay` draws eraser `previewLines()` and all `markedPoints()` in crimson
    `(0.90, 0.16, 0.16)` instead of `kInk` (which previously blended into normal 1 px dark edges).
  - `Viewport::paintGL` draws thickened 2.6 px crimson lines over marked edges/loose lines/guides,
    highlights hovered or marked text labels with a crimson border and tint, renders a translucent
    crimson stroke trail along the drag path, and shows a `× <count>` cursor badge while dragging.

**Verified:** build clean, no warnings; `ctest -E render_smoke` **8/8** and `render_smoke` **PASS**
(with X display). Added `markedCount()` checks in `tools_test::eraserDragMarksAndDeletesItsWholePath`
and `dangerFaces` red-bias check in `render_smoke`.

**Limits:** the `QPainter` drag trail, thickened lines, text highlight, and cursor badge are not
exercised by `render_smoke` (which tests `MeshRenderer` directly, not `Viewport::paintGL`).

## Session 222 — selection is a stipple, not a fill; the stipple is redrawn

- **A selected face no longer fills solid.** The solid fragment shader had one path per cue:
  selection as `uSelectedColor * (0.65 + 0.35 * shade)` and hover as a stipple. Both now run the
  same `cueStipple` pattern, with the colour choosing the cue (`uSelectedColor` for selection,
  `uHoverColor` for hover), so selection is the hover look that persists instead of a different
  kind of mark. Selection still wins when a face is both selected and hovered, as before.
- **The pattern itself is new** (`cueStipple`, in logical pixels via `uDotScale` so HiDPI keeps
  the same apparent size): 6.5 px pitch, every second row offset by half a pitch so it reads as
  stipple rather than a dither screen, each dot's radius jittered 1.15-1.5 px so the lattice does
  not print as machine-regular, and a feathered edge (0.8 px) instead of a hard cutoff. The
  previous 8 px single-frequency grid and its 10% ink floor are gone. A coarser second scale was
  tried and removed — it read as pale mottling between the dots rather than as more pattern.
- **A whisper of tint under the dots:** 3.5% on a dark face rising to 5% on a light one (light
  faces need more, since cyan ink has the least contrast on light grey). It is not enough to read
  as a fill — measured, the skin between dots shifts from (189,194,198) when hovered to
  (189,200,205) when selected — but it is enough for the cue to register without resolving the
  dots.
- **Tests that assumed a fill were single-pixel samples**, which a stipple can dodge by landing
  between dots. `render_smoke` now scores a 21x21 window (`PatchStats`: darkest, lightest, ink
  pixel count, mean colour cast). The selected face must carry a blue cast over the unselected
  wall; the muted selection must contain both dark ink and plain skin, which is what distinguishes
  a stipple from a fill; the hover window must still be mostly plain with inked pixels; and the
  HiDPI case must still show the pattern. Thresholds measured, not guessed: bright selection mean
  cast 57 vs 6 on the wall, muted 115/441 inked with darkest 105 against a wall darkest of 178.

**Verified:** clean build, no warnings; `ctest` **9/9**, `render_smoke` included (it runs
offscreen in this environment, contrary to the note older entries carry). Rendered stills checked
by pixel analysis and by eye through the images: `render_pushpull.png` (bright selection),
`render_selection_ink.png` (muted), `render_hover.png` (hover), and the HiDPI variant.

**Limits:** not judged in a window — no display here. The pattern's look was assessed from rendered
pixels, which settles geometry and coverage but not how it feels at 1 m in a real window. The
pattern constants live in `cueStipple` (pitch, radius range) and the wash in the fragment shader's
mark block if the look needs tuning.

## Session 223 — realistic, coherent, size- and aspect-independent procedural finishes

- **Geometry-aligned grain axis & cross-grain scaling (`src/kernel/triangulate.h`, `src/kernel/triangulate.cpp`):**
  `RenderMesh` now carries `triangleFinishParams` (`vec4`: solid's principal grain axis `xyz` and
  cross-grain scale factor `w`). `finishSpaces` computes the connected solid's longest axis via
  3x3 covariance PCA (falling back to the AABB longest axis on cubic/symmetric solids) and
  derives `crossScale` from the solid's mid-to-longest aspect ratio (clamped to `[1, 12.5]`).
  Elongated planks, beams, posts, and thin strips now orient their grain along their length and
  keep proportional growth rings and patterns regardless of object size or aspect ratio.
- **Unified 3D wood shader & surface improvements (`src/render/MeshRenderer.cpp`):**
  - Replaced the separate end-grain / long-grain ring formulas with a single unified 3D cylindrical
    growth-ring field so every ring on a long-grain face meets its exact ring on the cut end-grain
    across shared edges.
  - Upgraded to quintic `valueNoise`, rotated-octave `fbm3` / `fbm5` with non-zero domain offsets
    (eliminating the centre symmetry / grid-crease artifacts visible on concrete), asymmetric
    earlywood-to-latewood ring profiles, anisotropic wood fibers, earlywood vessel pores, rare
    organic knots, and `fwidth(ringCoord)` ring antialiasing.
  - Refined brick (crisper mortar joints, recessed cavity shading, kiln variation), concrete
    (grid-free rotated FBM), checker, stripes, and herringbone parquet (organic along-board wood
    grain instead of uniform stripes), with aspect-preserving `sqrt(crossScale)` compensation on
    thin faces.

**Verified:** build clean, no warnings; `ctest -E render_smoke` **8/8** and `render_smoke` **PASS**
(with X display). Added `kernel_test::testFinishScaleFollowsTheObject` checks for horizontal
plank and vertical post `triangleFinishParams`, and `render_smoke` checks for 0.04 m vs 40.0 m
oak cubes and a 2.0 x 0.16 x 0.04 m elongated oak plank; visually inspected rendered PNGs.

**Limits:** not judged interactively in the live `workbench` window; `render_smoke` requires an X
connection (`xvfb-run -a`).
## Session 221 — point-axis alignment inference and unified L-shaped push/pull

- **Axis alignment with existing vertices/points:** `wb::infer` now checks when an `OnEdge` or
  `Axis` snap aligns along another world axis with any existing mesh vertex, stand-alone point,
  or loose-line endpoint (for example, a 50 mm vertex on a bottom edge directly below a parallel
  top edge). When within snap tolerance, it snaps to the exact intersection (`SnapKind::Intersection`
  for `OnEdge`, or refined `SnapKind::Axis`), and `SnapHit::hasReference` / `referencePoint` carry
  the aligned point so `Viewport::updateOverlay` draws the dotted axis-colored alignment line
  between them.
- **Unified push/pull steps without Ctrl:** `Mesh::extrudeFaceStep` now dissolves coplanar base
  seams where a newly extruded step wall extends flush with an existing face (via `eraseEdge` and
  `eraseSplitVertex`), so pushing out part of a split side face forms an undivided L-shaped solid
  (8 faces) while holding Ctrl (`asNew = true`) still keeps the dividing lines.
- **Select tool edge reach:** widened `kSelectOnEdgePixels` (4 -> 7 px) and
  `kSelectReachFloorPixels` (1 -> 2 px) in `src/tools/tools.cpp` so edges are easier to hover and
  click when over a face.

**Verified:** build clean, no warnings; `ctest -E render_smoke` **8/8** (`render_smoke` fails in
this headless environment without an X display). Added `tools_test::edgeSnapAlignsWithVertexBelow`
and `tools_test::pushPullSplitSideFormsUndividedL`; updated stepped-solid face-count expectations in
`kernel_test` and `tools_test` where coplanar seams now heal.

**Limits:** not judged on a display; `render_smoke` requires an X connection (`xvfb-run -a`).

## Session 220 — box-select border deletion and tilted rectangle openings

- **Box-selecting and deleting an object left its border:** Two gaps combined after Session 219's
  `keepFaceBorder`: `SelectTool::boxSelect` selected faces, points, and loose segments, leaving
  `edges` empty; and `Document::deleteEntities` removed `ids.faces` before `ids.edges`, so
  `keepFaceBorder` converted a face's border into loose edges before `ids.edges` could see them
  (by which time `halfEdgeByEdgeId` returned `-1`).
  `SelectTool::boxSelect` now also selects mesh edges inside or crossing the box (and group border
  edges when a group is caught outside scope). `Document::deleteEntities` records the segments of
  `ids.edges` before removing faces and passes them as exclusions to `Document::keepFaceBorder`,
  so explicitly selected border edges are not left behind as loose lines while single-face deletes
  without selected edges still keep their border.
- **Rectangle tool on tilted openings:** `RectangleTool::secondCornerSnap` fell back to
  `tiltToContain` when opposite corners had no coplanar face and did not share a world coordinate,
  which tilted the first face's normal instead of matching the opening's edges. Added
  `findRightAngleCorner` to detect when the two snapped corners are already joined by two
  perpendicular mesh or loose edges, aligning the rectangle plane and axes to those edges.
- **Creation preview colour:** `Viewport::updateOverlay` now draws creation-tool previews
  (`Line`, `Rectangle`, `Circle`, `Polygon`, `Arc`) in amber `(0.88, 0.44, 0.08)` instead of
  `kInk` (except when axis-locked), so the figure being drawn stands out against existing edges.

**Verified:** build clean, no warnings; `ctest -E render_smoke` **8/8** (`render_smoke` fails in
this headless environment without an X display). Added `tools_test::boxSelectDeletesObjectWithItsBorder`
and `tools_test::rectangleFillsATiltedOpening`.

**Limits:** not judged on a display; `render_smoke` requires an X connection (`xvfb-run -a`).

## Session 219 — notes from a user pass: circles, drag-erasing, fillet previews and guide picking

Six notes from a session of ordinary use, and what each turned out to be.

- **A circle drawn with a drag was only a preview.** The Circle and Polygon tools committed on the
  second press, so the natural press-drag-release left the sampled loop on screen and nothing in
  the model — it looked like a circle that could not be picked or used. `Viewport` now commits on
  release while a centre is pending; a release that never left the centre is still refused, so the
  two-click flow is unchanged. The arc's end point takes the same drag-release path. `ui_test`
  drives a real press, move and release through the viewport and requires the face to appear and
  vanish with one undo. The select/push-pull half of the report is covered by
  `tools_test::circleOnAFaceIsItsOwnFace`: a circle in the middle of a table top leaves a ring and
  a disc, the disc is what Select and Push/Pull take, and it can be pushed on its own.
- **The fillet preview.** Hovering an edge showed only that edge. `FilletTool` now previews the
  rounded strip while the edge is merely hovered, at twelve screen pixels' worth of radius capped
  at a fifth of the edge; the live drag still sizes it from the pointer. `buildPreview` is shared
  by both, so the hover cannot show a shape the commit would not build.
- **Drag-erasing.** The eraser now starts a stroke on press, marks every face, edge, drawn line,
  point, guide and label the path crosses (sampled every six pixels so a fast drag does not skip
  objects), and removes the whole mark set on release through the new
  `Document::deleteEntities`, which is one undo step. Marked faces are tinted with the existing
  hover pass; marked lines and guides are drawn in the preview colour. A border edge that adjoins
  a face already marked for removal is skipped, so dragging across a face and over its rim cannot
  take the wall beside it.
- **Deleting faces left no border.** A face erased on its own took its four edges with it, so there
  was nothing left to draw against. `Document::eraseFace` and `deleteEntities` now keep every border
  segment no remaining face uses, once each, as a drawn line; `keepFaceBorder` does the check and
  `consumeLooseEdgesUnderFaces` drops those lines when a face is drawn over them, so redrawing the
  face does not leave a duplicate wireframe. Tests cover erase, redraw, and a two-face delete whose
  shared edge is the only one left loose.
- **The tape-measure guide was only pickable between its measured points.** The guide is drawn as
  an infinite line (`guideReach` is 50 view heights), but selection and the eraser tested the finite
  stored segment. `wb::pickGuide` tests the projected infinite line, matching what is drawn, and
  both tools use it. `tools_test::guideIsSelectableAlongItsWholeLine` picks a guide five metres past
  its measured end.
- **Scale and arc.** Both already worked in the headless coverage (the handle drag, mirrored handle
  drag, click-pivot-reference flow, drawn-line scaling, typed arc bulge and the three-click arc on
  ground and wall); no defect was found and neither was changed apart from the arc release above.
  If the Scale tool misbehaves in a particular selection, a `.wb` file or the click sequence is
  still needed. Nothing here was judged on a display.

**Verified:** build clean, no warnings; `ctest` **9/9** in about 4 s, `render_smoke` included (it
runs offscreen here). New tests: `guideIsSelectableAlongItsWholeLine`,
`eraserDragMarksAndDeletesItsWholePath`, `erasingAFaceKeepsItsBorder`,
`circleOnAFaceIsItsOwnFace`, and the circle drag in `ui_test`. Existing expectations that a lone
face erase empties the document were updated: the face's four borders now remain.

**Limits:** not seen on a display. The fillet hover radius is a screen-sized hint, not a measured
preference. `consumeLooseEdgesUnderFaces` walks the loose list once per added face but returns
immediately when there is none, so `perf_test` is unchanged. Drag marks are sampled by screen path,
so a stroke that wraps around a thin object between samples can still miss it; the eraser also
still removes a face when a drag merely passes over it, which is its existing single-click rule.

## Session 218 — the swipe modifiers finish the set, and the row is hidden

Follow-up to 217. The mapping is now the three motions with the base taking one and Shift and Ctrl
taking the other two:

| Base swipe | Shift + swipe | Ctrl + swipe |
|---|---|---|
| Orbit | Pan | Zoom |
| Pan | Orbit | Zoom |
| Zoom | Orbit | Pan |

Session 217 had Shift orbit for every base, which left the orbit base with only two reachable
motions. `wheelEvent` now derives both modified actions from the base: Shift is orbit unless orbit
is the base, then pan; Ctrl is whichever of the three is left. Shift wins when Shift and Ctrl are
both held.

The **Two-finger swipe mapped to** row is now hidden rather than disabled while a mouse is chosen,
via `QFormLayout::setRowVisible` (the same call the auto-save interval already uses), so the
Camera page shows only the touchpad options when there is a touchpad.

**Verified:** build clean, no warnings; `ctest` **8/8** (`render_smoke` unverified: no `xvfb-run`
here). `ui_test` covers every cell of the table above — orbit base pans on Shift and zooms on Ctrl,
pan base orbits on Shift and zooms on Ctrl, zoom base orbits on Shift and pans on Ctrl — and checks
the row is hidden for a mouse, appears on Touchpad and hides again on Mouse. Against the session 217
code the orbit-base Shift case (which orbited instead of panning) and the Ctrl zoom case fail.

**Limits:** not seen on a display or a physical touchpad; the gesture still has to arrive as a
`QWheelEvent` (a Wayland native pan gesture would bypass it).

## Session 217 — what a touchpad's two-finger swipe does

Session 215 made a touchpad's smooth scroll zoom at forty pixels to the notch. That read the
gesture as a wheel, with no say in what it did. Preferences > Camera > Pointer now offers
**Two-finger swipe mapped to**: Orbit (default), Pan or Zoom.

- `Viewport::SwipeAction` and `setSwipeAction` carry the choice; stored as `input/swipeAction` and
  loaded at start. `MainWindow` keeps the string key in two small helpers that fall back to orbit.
- In `wheelEvent`, a touchpad's scroll is read as a swipe: pixels when present, otherwise the
  angle delta at forty pixels to the notch. The swipe moves the view as a middle-drag of the same
  length would (the y axis is turned round, because a scroll up is a drag up).
- Modifiers, as asked: **Shift + swipe always orbits**. **Ctrl + swipe** takes whichever of pan and
  zoom the base is not — orbit base pans, pan base zooms, zoom base pans. So the base choice never
  strands the other two motions.
- The mouse wheel is untouched: it still zooms a notch at a time and still ignores a pixel-only
  scroll, so an existing mouse user sees no change.

A dial is not a touchpad, so the old `wheelEvent` zoom path is unchanged for the mouse and no
pinch handling was added.

**Verified:** build clean, no warnings; `ctest` **8/8** (`render_smoke` could not run: no
`xvfb-run`, so the ninth check is unverified here). `ui_test` now checks the default orbit swipe
turns the view and leaves the distance alone, a pan swipe moves the target and leaves the distance,
a zoom swipe changes the distance, Shift orbits when zoom is the base, Ctrl pans with a zoom base and
zooms with a pan base, and that the dialog offers three actions, starts at orbit, is disabled for a
mouse, enabled for a touchpad, and returns the chosen one.

**Limits:** not judged on a display or a real touchpad. The gesture direction (a swipe driving the
same motion as a middle-drag) and forty pixels to the notch are choices, not measurements. A
mouse's own "touchpad mode" still goes through the pointer setting, so a trackpad on a desktop that
reports angle deltas rather than pixels is read as a swipe only when Touchpad is chosen.

## Session 216 — one face drawn in a gap brings back the faces beside it

**Reported:** with three faces missing in a row, drawing the middle one should restore all three —
the two beside it only lack their shared seams. Drawing two lines filled them, but drawing the
middle face did not.

**Cause:** `addFace` added exactly what was asked for and stopped. The regions either side of the
new face were closed loops of existing edges broken only by the two seams the new face brought
back; nothing went looking for them. A line, by contrast, ends in `healLoops`, which does.

- `Document::fillLoopsBeside(face)` runs after a face is welded in (either winding). It walks the
  new face's boundary and calls `healLoops` along each side, ignoring the face just added. The
  call is skipped without a search when the new face shares no vertex with anything else, so an
  ordinary face pays almost nothing.
- `healLoops` gained `ignoreFace` and now skips the edge pair it is healing across: a walk that
  steps along the chord finds the filled face instead of the empty region beyond it. This also
  stops a two-vertex loop being "filled".
- `Document::splitEdgeUnderPoint` was lifted out of `addEdgeInternal` and now runs on a face's
  corners too. A corner that lands mid-edge becomes a real vertex instead of a T-junction, which
  is what lets the neighbouring regions close through it.

**Verified:** build clean, no warnings; `ctest` **8/8** — `render_smoke` could not run in this
environment (no `xvfb-run`), so the ninth check is unverified here. New
`tools_test::drawingTheMiddleFaceBringsBackItsNeighbours` builds a 4 x 4 x 0.2 slab, splits the top
in three, erases all three strips, redraws the middle one and requires 8 faces, a face at each of
the three strip centres, and `validate` clean. Against the previous `document.cpp`/`.h` it fails
three assertions ("got 6", both outer strips missing). `perf_test` still passes at about 3.9 s.

**Limits:** not seen on a display. The search is a whole-mesh walk per side of the new face, so a
very large model pays for it on every face that touches geometry; `perf_test` does not build such a
case (it adds faces on a bare grid). Only the coplanar three-in-a-row shape is covered; a gap whose
neighbouring regions need more than the new face's own seams is still left open.

## Session 215 — leaving a component, and choosing the pointer device

**A click leaves a component edit when it lands on something outside it.** Three gaps closed in
`Viewport::selectTargetOutsideComponent`, which only knew faces and corners:

- Loose lines and dots were not targets at all, so clicking one selected it and left the edit open
  — a click that looked like it did nothing. Both now end the edit, picked in the select tool's own
  order and with the same `hiddenBehindFaces` test `SelectTool::hover` uses.
- Labels were handled in a branch that never reached the probe. Picking one now ends the edit
  first; labels belong to the model, never to a component.
- Corners and edges behind a face could end the edit when the pointer visibly landed on the
  component: they are now skipped when hidden, and mesh edges are checked at all (only corners
  were before).

**Pointer device.** Preferences > Camera gains a Pointer group with Mouse (wheel) and Touchpad,
stored as `input/pointerDevice`, applied on accept and loaded at start. A touchpad's smooth scroll
arrives as pixels, not notches, and reading it as notches made one gesture zoom dozens of steps:
its `pixelDelta` is now read at forty pixels to the notch. A mouse is unchanged — its wheel reports
notches and a pixel-only scroll is still ignored. Spanish strings added for every new control.

**Verified:** build clean, no warnings; `ctest` **9/9**. `ui_test` drives the viewport itself: a
click on a loose line ends the component edit and a click that landed on the component keeps it
open, and the wheel checks that a mouse ignores a pixel-only scroll while a touchpad zooms on it
and that the dialog returns "touchpad". A/B against the previous `Viewport.cpp`: the loose-line
and touchpad checks fail, everything else passes.

**Limits:** the hidden-target rule is the same one hover uses, but no test constructs an occlusion
case for it. Nothing was reviewed on a display, and the setting changes only how a scroll is read —
no pinch gesture or two-finger pan.

## Session 214 — the rectangle takes the face it is drawn across

**Reported:** in a C-shaped recess — bottom, back wall and top — a rectangle drawn corner to
opposite corner should take that face's shape. It did not: covering an existing face was refused,
and the missing wall was never found, so the shape collapsed onto the ground.

Reproduced headlessly with a 4 x 2 x 2 recess, both with each face present and with it erased:

- **A covered face was refused.** Drawing exactly over a face produced "no face could be added
there" and left the corner pending. `addFace` now recognises a shape that covers an existing face
(same corner count, same area, every corner on the face) as already satisfied: true, no edit, no
undo step. `RectangleTool` reads the unchanged revision and does not treat the shape as something
to resize, so a typed size cannot undo an unrelated step.
- **A missing wall had no plane.** With the back wall erased there is no face to take a normal
from, and `tiltToContain` cannot invent one — it keeps the old normal's side and slides the plane
sideways, which degraded to the ground fallback (`w=3.06 d=5.56` on the ground plane instead of
2 x 2 on the wall). When the two corners share a world coordinate, that world plane is the wall
that is missing: `secondCornerSnap` now takes it before tilting, wound so `u x v` is its normal.

**Verified:** build clean, no warnings; `ctest` **9/9**. New
`tools_test::rectangleFillsTheFacesOfACShapedRecess` covers all six cases (each of the three faces
present and erased). The "already covered" scan runs only after every way of adding the shape has
failed: attempting it first cost every edit a whole-mesh pass and pushed `perf_test` from 3.5 s to
4.2 s, over its ceiling; it is back to 865 ms. Against the previous sources eight assertions fail: all three covered faces
refused, and the erased back wall snapped off its plane.

**Limits:** the world-plane rule only helps a missing face that is axis aligned; an opening in a
tilted plane still has nothing to take a plane from. Nothing was reviewed on a display.

## Session 213 — the diagonal rectangle, and a face that was never added

**Reported:** after the corner fix, a rectangle drawn towards a diagonal point still sometimes
appeared as a diagonal line instead of a square.

A headless sweep of second-corner positions over a box's top face showed two causes:

- **The first click's plane can still be a wall.** Session 212 only rescued corners whose opposite
  point lay in another face's plane. Hovering an edge parallel to the wall latches an axis snap in
  that wall's plane, so width came back 0 or depth 0 and the shape was a line, refused on click.
  The face the pointer crossed before the click is the surface the user meant: `RectangleTool` now
  keeps its stable id (`hoverFaceId_`) while no corner is placed, and `planeAt` prefers that face
  whenever its plane holds the clicked point.
- **`addFace` reported shapes it never added.** A rectangle partly outside a face shares an edge
  with it, which the overlap test reads as an overlap; splitting that face changed nothing and the
  call still returned true. The tool then cleared its corner and the user saw nothing. `addFace`
  now counts a split as success only when the face or vertex count changed, and falls through to
  adding the shape on its own; if that fails the call returns false and the tool says it was
  refused.

**Verified:** build clean, no warnings; `ctest` **9/9**. Three new checks
(`rectangleFromASharedCornerStaysOnTheFace`, `rectangleStartedFromAHoveredFaceStaysOnIt`,
`addFaceReportsOnlyWhatItAdds`) fail eight assertions together against the previous sources — wall
plane snap, 5.16 x 1.12 size, preview off the face, no face added, and `addFace` claiming a change it
did not make.

**Still open:** a rectangle that reaches past the face it is drawn on is now refused honestly but
still not created; making it split the face and add the outside part is kernel work in
`Mesh::splitFaceByPolygon`. Nothing here was seen on a display.

## Session 212 — a rectangle started on a corner stays on its face

**Reported:** rectangles that used to work could no longer cover a face and make one: the shape
came out angled or as a line, and nothing appeared.

**Cause:** the first click on a shared corner. Three faces meet at that one pixel, `pickFace`
returns the wall, and its plane holds the clicked point, so `drawingFaceAt` accepted the wall. The
rectangle was then drawn in a vertical plane: the opposite corner snapped onto that wall's plane
far above the box (0, 0, 2 to 6.03, 0, 3.97), so the preview stood on end or collapsed, and the
commit added nothing. Reproduced headlessly on a 4 x 4 x 2 box: starting at the top corner and
hovering the opposite edge gave a 5.16 x 1.12 rectangle and `faces 6 -> 6`.

**Fix:** the opposite corner settles the plane. In `secondCornerSnap`, when the snapped point is off
the current plane, a face that meets the snapped point **and** whose plane also holds the first
corner wins, most facing the eye first; the plane takes that face's normal and edge directions.
The candidate scan moved into `facesMeetingHit`, shared with `drawingFaceAt`. A rectangle drawn
from a corner now runs 4 x 2 on the top face and adds its face.

**Verified:** build clean, no warnings; `ctest` **9/9**. New
`tools_test::rectangleFromASharedCornerStaysOnTheFace` checks the snap, the size, that the whole
preview is on the top face, and that committing adds a face. Against the previous `tools.cpp` it
fails all five (snap `Ground Plane`, size 5.16 x 1.12, preview off the face, faces 6).

**Still open:** `Document::addFace` can return true without adding anything. A rectangle lying in a
wall's plane above the box (`y = 0`, `z` 2 to 3.97) is reported as added, while the face count and
the total area stay the same; the split path accepts a face it only touches along an edge. That was
what hid the missing face from the tool, and it is worth its own fix.

**Limits:** not seen on a display; the reproduction is the headless tool, which is the same
geometry path the viewport drives.

## Session 211 — what a mouse/touchpad option would take (no code)

Asked how hard a SketchUp-style pointer-device choice would be. No code changed.

**What exists:** orbit and pan are middle-drag only (`Viewport::mousePressEvent`, middle = orbit,
Shift + middle = pan), so a machine without a middle button cannot navigate. Zoom is
`wheelEvent`'s `angleDelta().y() / 120` and nothing else: `pixelDelta()` is ignored and a wheel event
with no angle delta is dropped, which is exactly what a macOS trackpad sends. Preferences already
has a Navigation page with orbit, pan and zoom speeds (`camera/*` settings), so there is a home for
the choice and a pattern to follow for storing it.

**Cost:** the plumbing is small — one `input/pointer` key, a combo beside the camera speeds, Spanish
strings and a `language_test` entry. The work is in the input mapping: accept pixel deltas and
fractional wheel steps, decide what two-finger scroll does (pan, with the wheel's zoom on pinch or
Shift), add pinch through a `QNativeGestureEvent` handler, and give trackpad users an orbit that is
not the middle button. That is a focused session for a usable first version; gesture parity is a
second one. The open risk is verification, not code: none of it can be judged here, because there
is no trackpad, macOS or Windows in this environment.

**Recommended first slice:** a Pointer choice that scales wheel input (pixel and fractional deltas
included) and adds pinch-to-zoom, leaving the mouse mapping untouched.

## Session 210 — a rectangle's size no longer covers the snap name

**Reported:** while placing a rectangle, the size readout sat on top of the snap name
(Endpoint, Midpoint and so on) whenever the second corner snapped to a point.

Both are painted by the same `drawCursorLabel` at the same place: the snap label at the
projected snap point and the size at the cursor, 14 px right of it and vertically centred. When
the corner snapped, the two boxes landed on each other and the later one (the size) covered the
name. `drawCursorLabel` now keeps every label it has drawn in this frame and moves a new one that
would overlap below the one already there, four pixels apart, or above it when the cursor is near
the bottom edge. That also separates any future pair of cursor readouts that share a corner, such
as push/pull and a snap name.

**Verified:** build clean, no warnings; `ctest` **9/9**.

**Limits:** not seen on a display. The change is in `paintGL`, which no check samples: `ui_test`
builds the window without an active rectangle tool, so the stacking itself was reasoned from the
geometry of the two label boxes, not observed.

## Session 209 — a selection box takes what it touches

**Reported:** a drag had to cover most of a face before it selected. The box test asked whether
`faceCenter(face)` projected inside the rectangle, so a box over a corner, or one drawn entirely
inside a large face, caught nothing, and a thin or long face needed its centre covered. Drawn lines
were caught by their midpoint for the same reason.

`SelectTool::boxSelect` now decides by overlap. Each face's loop is projected and clipped to the box
(Sutherland-Hodgman against the four sides); anything left counts, so a corner touch, a box inside
the face, and a face inside the box all select. Loose lines use a segment-versus-box test (an end
inside, or a crossing of one of the four sides). A face or line whose ends fall behind the camera
keeps the old centre rule, since it cannot be projected whole. Points were already positional and
are unchanged; group and component propagation still runs through `addHit`.

**Verified:** build clean, no warnings; `ctest` **9/9**. New
`tools_test::boxSelectTakesWhatItTouches` covers a box over one corner, a box wholly inside the
face, a box over one end of a loose line, and a box in empty space (which clears). Against the
previous `boxSelect` the corner and line cases fail, both with nothing selected.

**Limits:** the test is screen-space only, so a box drawn over a face selects it whether or not a
nearer solid hides it — that was already true of the centre rule and was not changed here. Dragging
now projects every vertex of every face instead of one centre per face, which costs more per mouse
move on very large models; `perf_test` still passes. A face's openings are not subtracted, so a box
drawn inside a hole still takes the ring face — as it could before.

## Session 208 — the wheel works after a close-up, ported from main

Main's last commit held one fix `dev` never received: session 194's anchored-depth zoom. `dev`'s
`Camera::zoom` still measured the notch against the target and returned early when the clamped
target distance did not change, so after a close-up had pulled the target to the 8 mm floor the
wheel did nothing on anything further away. The body is ported unchanged: the fraction is measured
on the anchor's depth, the floor is the standoff from that surface, and a notch never reverses
direction. `Camera.h` is identical on both branches, so nothing else moved.

`camera_test::testZoomReachesPastACloseFloorTarget` came with it. Against `dev`'s previous
`Camera.cpp` it reports four failures (the eye does not move, the 0.3 m surface is never reached,
the standoff is not the floor, the target is not at the anchored depth); with the port it passes.

Also corrected the file-format documentation, which had drifted on both branches: `§7.11` said
version 6 and named 5 as the latest, while the writer has been at version 10 since the pattern
finishes. It now lists 6–10, and the comment above `kFormatVersion` matches.

Nothing else from main was taken: its loop filling, plane snapping and `addFace` split are
superseded here by sessions 198 and 201–205, and its component probe has the same occlusion and
loose-geometry gaps as `selectTargetOutsideComponent`, so porting it would trade one set of gaps
for another.

**Verified:** configure and build clean, no warnings; `ctest` **9/9** in 8.4 s, `perf_test` included.

## Session 207 — a thin face is picked by its middle too

Follow-up: the select tool still felt as if most of a face had to be covered before it selected.

- Session 206 gave the in-face reach a fixed 5 px, which is still most of a small face and **all**
  of a thin one: a 0.2 m strip on a 4 m board is about 5 px wide on screen, so every point inside
  it was within 5 px of its own edge and the strip could never be picked.
- The reach is now a share (`kSelectFaceReachShare = 0.4`) of the face's width **through the
  pointer**: the chord from the nearest boundary to the far side. The pointer's inset and the chord
  are both screen distances, so a strip is measured across itself however it lies on screen and
  foreshortening cancels out. The ordinary budget (4 px) stays the ceiling, with a 1 px floor so a
  line can still be caught inside a very narrow face.
- An earlier cut of this measured the face's screen bounding box and failed: a bounding box is not
  a width, and a long diagonal strip's is large, so the strip kept the full reach. It was replaced
  rather than tuned.

**Verified:** build clean; `ctest` 9/9. New case `aThinFaceIsPickedByItsMiddle`: a 4 x 4 m plate
split by two lines into a 0.2 m strip, the pointer at the strip's middle reports `Face`, the face
picked is the strip, and a click selects it. The same case fails when the reach does not shrink — it
was written against the bounding-box version, which answered `Edge` — and a temporary harness now
prints `Face` for the strip's middle where it printed `Edge` before.

**Still open:** not judged on a display. Forty percent of the width and the 1 px floor are choices,
not measurements.

## Session 206 — a small face can be selected by its middle

Reported: the select tool asks the pointer to cover too much before it selects.

- Selecting a face required the pointer to be inside it **and** more than a snap budget (10 px)
  from its boundary, because a corner or an edge always outranked the face. On a face smaller than
  about 20 px across that is impossible: every pixel inside it is within 10 px of its own boundary,
  so its edges took every click and the face could never be picked at all.
- `SelectTool::hover` now asks for the face under the pointer first. Inside a face the thin targets
  (corner, edge, drawn line) get `kSelectOnEdgePixels = 5.0` instead of the full snap budget;
  outside any face they keep it, so behaviour over open space is unchanged and edges and corners
  are still taken when the pointer is on them.
- A near-face fallback for clicks just outside a silhouette was written, then removed: a face's own
  boundary always answers first within the same budget, so the fallback could never fire. Just
  outside an outline the edge beside it is the right pick in any case.

**Verified:** build clean; `ctest` 9/9. New `tools_test` case `aSmallFaceIsPickedByItsMiddle`: a 4 x 4
plate with a 0.7 m square drawn on it (about 15 px across at the test framing), the pointer at the
square's middle with a 10 px budget. Run with the old reach (the same code with the constant set to
10) it fails with “the middle of the small face is the face, not one of its edges” and “the face
picked is the small one”; with 5 px it passes, and a pointer 1 cm from the square's edge still
reports `Edge`, so edges stay selectable.

**Still open:** the 5 px reach is a number chosen to keep edges pickable, not a measured preference,
and none of it was judged on a display.

## Session 205 — the rectangle takes the corner the pointer is on

Reported: while finishing a rectangle the second point was hard to hit — the tool struggled to
recognise the corner under the pointer, unlike every other tool.

- The cause was `planeSnap`: it accepts inference only within 1e-6 of the rectangle's plane and
  otherwise drops the hit and intersects the cursor ray with that plane. Any corner outside the
  plane — every corner of every other face — was therefore never taken, and the pointer looked as
  if it could not find what it was on.
- `RectangleTool::secondCornerSnap` replaces it for the opposite corner. Inference runs first: a hit
  already in the plane is returned as before, and a real point snap (endpoint, placed point,
  midpoint, on edge, intersection) outside the plane now **tilts the rectangle to contain it**
  (`tiltToContain`). Only the part of the normal perpendicular to the line between the two points
  survives, so the rectangle tilts as little as it can and keeps the side it was drawn from; u and v
  are projected into the new plane, and a latched axis direction is flattened with them.
- A point that would leave the rectangle a line — in line with an axis, so zero width or depth — is
  still projected, and the previous plane is restored rather than the shape collapsing. The first
  corner is never moved by any of this.

**Verified:** build clean; `ctest` 9/9. New `tools_test` case `rectangleTakesThePointUnderTheCursor`
(box 4 x 4 x 2, rectangle started on the x = 4 wall, pointer on the far top corner (0, 0, 2)) — the
corner snaps as `Endpoint`, the snap point is the corner itself, the preview reaches it, the first
corner stays at (4, 2, 1). A temporary harness hovering (4, 0, 2), (4, 4, 2), (0, 0, 2) and
(0, 4, 2) printed `Endpoint`, `at the point=1`, `preview reaches it=1` for all four, with the first
corner unchanged throughout.

**Still open:** a corner hidden behind a face still snaps to the face in front of it, as it does in
every tool. The tilt means the preview can swing out of the starting plane whenever the pointer is
on a corner of another face — that is the behaviour asked for, but it is livelier than a fixed
plane.

## Session 204 — a refused face is turned round, and a point is not hidden by its own plane

Reported: inside a hollow pillar with three inner walls missing only the first rectangle could be
drawn — the next was refused (“no face could be added there”) — while two lines filled the same
gap. And rectangles still sometimes did not recognise the vertex under the cursor.

- **A face wound against its neighbours was refused.** `Mesh::addFace` rejects a loop whose
  directed edge is already used that way round. A deleted face leaves a rim that hands the new face
  its edges the other way, so a rectangle drawn into the gap failed while the loop two drawn lines
  close ran the other way and filled it. `Document::addFaceInternal` now retries the reversed
  polygon before refusing: the face the user asked for is the same either way.
- **A face cannot hide a point that lies in its own plane.** `hiddenBehindFaces` counted a face as
  covering a point when its depth was ahead by more than `max(1e-6, depth * 1e-6)`. A rounded
  projection can put a face a hair in front of a corner that lies in that face's plane, and a hidden
  corner's snap is discarded unless the cursor is over nothing at all — so the pointer “did not
  find” a point that was right under it. Faces whose plane contains the point (within
  `kWeldTolerance`) are now skipped.

**Verified:** build clean; `ctest` 9/9. New `tools_test` case
`aFaceWoundAgainstItsNeighboursIsTurnedRound`: a hollow 4 x 4 x 4 pillar, its y = 1 inner wall
deleted, the gap filled by a rectangle wound against the walls it meets. A temporary harness showed
that winding refused before the change (`ok=0`, the opposite winding `ok=1`) and filling now, with
`validate` clean.

**Still open:** the reported geometry was a pillar with *three* inner walls missing; that harness
fills all three through the rectangle tool, so the exact shape was not reproduced. The snapping
change is a tolerance correction, not a reproduction of the specific miss the user still sees.

## Session 203 — a rectangle stopped losing the point it pointed at

Reported while drawing rectangles: most of the time the tool could not find the vertex under the
cursor. The corner was in fact inferred — `infer` returned the endpoint at 0 px — and then thrown
away: `planeSnap` only accepts inference that lies in the rectangle's plane, and `retargetPlane`
re-oriented that plane from *any* snap, a vertex included. One stray hover near other geometry tilted
the rectangle, after which none of the corners of the face being drawn on lay in its plane, so every
one of them came back as a bare ray-plane point (shown as “Ground Plane”).

- `retargetPlane` now turns the rectangle only when the cursor is over a **surface**: a face it is
  over, or the ground when it is over nothing at all. A vertex, edge, midpoint, intersection, guide
  or axis is a point, not a plane, and no longer re-orients the shape.
- The repro came first: `rectangleKeepsSnappingToItsOwnFace` (box 4 x 4 x 2, rectangle started on the
  x = 4 wall, the cursor straying over a corner of the top face, then onto the wall's own corner)
  failed on the session 202 code with “the wall's corner is snapped, got Ground Plane”, “the snap is
  the corner itself” and “the rectangle stays in the wall's plane”. It passes now.

**Verified:** build clean; `ctest` 9/9. A temporary harness aimed at every vertex and edge midpoint
of a box confirmed that with a rectangle under way the corners of the face it is drawn on now come
back as `Endpoint`/`Midpoint` at 0 px instead of being replaced by the plane projection.

**Still open:** pointing at another *surface* still turns the rectangle, so a rectangle begun on a
wall lies horizontally as soon as the cursor is over the ground or the box top, and that face's
corners stop snapping until the cursor is back on it. A snapped point that lies outside the
rectangle's plane is still projected onto it rather than honoured.

## Session 202 — the rectangle follows the surface, not just the axis

Reported: a rectangle started on a side face could not be finished on the ground. It stuck to
the first click's plane, so the only way to draw the other shape was to cancel and start over.

- `RectangleTool::retargetPlane` runs on every hover while a corner is pending. When the cursor's
  inferred point is more than 1e-6 off the current plane, and it belongs to a face (or the ground,
  when the cursor is over nothing at all), the rectangle moves onto that plane. A point on the
  edge where two faces meet is in both planes, so it never triggers a change and the plane cannot
  flicker along a shared edge.
- The plane keeps passing through the **first click**. That corner is the user's reference point
  and never moves: the surface under the cursor supplies only the plane's *orientation*, and the
  rectangle turns about the corner already placed (`anchor_`). An earlier cut of this dropped the
  corner onto each new surface, which moved the reference point out from under the pointer and
  made the shape impossible to aim.
- A click the shape cannot honour now says so. When the rectangle cannot be added — or the second
  corner is on the first, so it has no area — `RectangleTool` keeps the corner pending and
  `prompt()` returns an alert, “Rectangle: refused - no face could be added there”. It used to
  clear the corner and return quietly, which was indistinguishable from the tool not working.
- A latched axis direction was read off the old plane and is projected into the new one, or
  dropped when it has nothing left in that plane.
- Snaps that are not surfaces (guides, axes, point markers, loose segments with no face) do not
  turn the rectangle; the plane they would imply is arbitrary.

**Verified:** build clean; `ctest` 9/9. `rectangleMovesToTheSurfaceUnderTheCursor` (a 4 x 4 x 2 box,
rectangle started on the x = 4 wall at (4, 2, 1), hovered on the wall, then on the ground, then
back) was run against a detached worktree at the previous commit, where it fails with “pointing at
the ground turns the rectangle horizontal”, and passes here. A temporary harness also confirmed
that a rectangle still commits with a valid mesh in five sequences: on a box top, on a wall, a box
top with the second click over the ground, a wall with the second click over the ground, and a wall
rectangle swung to the ground and back.

**Still open:** not judged on a display. A rectangle swung from a wall to the ground now lies in a
horizontal plane through the first click, so it is parallel to the floor rather than on it: the
first corner cannot be both fixed and on the floor unless it was clicked there.

## Session 201 — the rectangle's axes follow the cursor

Follow-up to session 200: the rectangle followed the face it was drawn on, but its axes were
still frozen at the first click, so hovering an edge or a line inside the face did not turn it.
`RectangleTool` now re-reads the geometry under the cursor on every hover:

- A mesh edge or a drawn line (a loose segment) under the cursor sends u along it; v is in-plane
  perpendicular. That direction is **latched**, because a rectangle aligned to a line only while
the cursor was on the line could never be pulled off it to be given a width.
- With nothing latched, the face under the cursor supplies u from its first outer boundary edge,
  as in session 200. The ground, openings and deleted rims keep the world axes.
- The latch is cleared by `activate()`, by a successful commit, and by `place()`, so the next
  rectangle starts fresh.

- A **vertex** snap carries no edge, so every corner of a face used to fall back to the same face
  basis — which is why the axes looked stuck once a rectangle was under way. A hovered vertex now
  adopts the edge meeting it that best matches the direction from the first corner, so moving
  between two corners of a slanted shape turns the rectangle.

**Verified:** build clean; `ctest` 9/9. Three new `tools_test` cases, all run against a detached
worktree at the previous commit where they fail and pass here:
`rectangleAxisFollowsTheHoveredLine` (“hovering the line turns the rectangle onto it”, “the
direction stays after the cursor leaves the line”, on a 4 x 4 plate with a drawn diagonal line) and
`rectangleAxisFollowsTheHoveredVertex` (“hovering the corner turns the rectangle onto its edge”, on
a triangular plate whose far edge runs (5, 3)).

**Still open:** the axes were not judged on a display. When a vertex has several in-plane edges the
one nearest the drag direction wins, which is a guess rather than a user choice; there is no way to
cycle candidates.

## Session 200 — the reason a closed figure sometimes made no face

Reported again from woodworking use: closing a figure sometimes did not create the face, and
a rectangle did not follow the geometry it was drawn in. Both now reproduce as tests that
fail on the previous commit:

- **A face with an opening refused every later split.** `splitFaceByPath` returned early
  whenever `faceHasHoles(face)`, and `fillLoosePaths` skipped such faces outright. So the
  first groove was fine; the second one, drawn on the ring the first one left, left three
  loose lines and no face. The split now carries each opening to the half that contains it:
  holes wholly inside one side go there, a path that cuts a hole is still refused, and a
  hole straddling the new edge is still refused. Nothing is guessed.
- **A rectangle now follows the face's own directions.** `planeAt` built its basis from the
  world axes, so on a rotated or tilted face a rectangle ignored the edges it sat between.
  When the first click is on a face, u is now that face's first outer boundary edge and v is
  perpendicular to it in the plane. Openings, the ground and deleted-wall rims keep the world
  axes, because they have no face of their own to follow.

**Verified:** build clean; `ctest` 9/9. Two new `tools_test` cases, both checked against a
detached worktree at the previous commit: `secondGrooveOnAFaceWithAnOpeningCloses` failed with
"got 3 loose edges" before and passes now (area unchanged, `validate` clean), and
`rectangleFollowsTheFaceItIsDrawnOn` failed before and passes now on a face rotated 45 degrees.

**Still open:** a loop whose interior encloses an existing opening is still refused by
`splitFaceByPolygon`; a path split that would cut through an opening is refused by design. The
rectangles were not judged on a display, and only these two shapes are covered.

## Session 199 — the window opens inside the screen

## Session 199 — the window opens inside the screen

Reported: on Linux the program opened showing only the top half, and the window had to
be dragged around to see the rest. The cause was in the window size, not the renderer:
`main.cpp` opened the main window at a hard 1280 x 800 with no reference to the screen,
and `StartWindow` fixed itself at 980 x 620. On a 1366 x 768 laptop panel, or a 1080p
desktop at 150%, the available area is shorter, so the bottom of the window sat below
the screen edge.

- `MainWindow::firstWindowSize(available)` returns 1280 x 800 as a ceiling and the
  available screen when it is smaller; `main.cpp` sizes to it and centres the window in
  the available area. Unknown screen keeps the intended size.
- `StartWindow` clamps its opening size and `fitHeightToCards` clamps the fitted height to
  the available screen, so a card grid cannot grow past the bottom edge.

**Verified:** build clean; `ctest` 9/9. `ui_test` checks the size for a large screen
(1920 x 1040 -> 1280 x 800), a short one (1366 x 728 -> 1280 x 728) and an unknown one.

**Not verified:** the fix on a display under X11 or Wayland at a real scale factor. If the
symptom was a compositor repaint rather than an oversized window, this does not address
it; the window now fits, so a remaining half-drawn frame would be a different bug.

## Session 198 — a closed loop covers the plane once, and a shape starts where you clicked

## Session 198 — a closed loop covers the plane once, and a shape starts where you clicked

Reported from woodworking use: lines drawn inside a cube sometimes closed without
making a face; the rectangle could start in the wrong plane and move the corner off the
vertex that was clicked; and clicking another object while editing a component did not
leave the edit.

- **One construction for a closed loop.** `closeLoops` only tried `splitFaceByInnerLoop`
  and then `addFaceWelded`, skipping the union path `Document::addFace` uses for a shape
  that touches or crosses a face boundary. The construction moved to
  `Document::addFaceInternal` (no undo step of its own) and both callers use it. Measured
  on a groove straddling the seam of a divided top: area was 6.08 for a 6 m² box, now 6.00,
  and the seam is no longer covered twice.
- **A shape starts at the point you clicked.** `planeAt` took the plane of the face under
  the cursor pixel, which is a different question from the face the snapped point is on. At
  a silhouette, or beside an opening, that pushed the shape's corner onto another plane —
  the "it picked another endpoint" report. A face whose plane contains the point now wins,
  the pixel's face only when it actually contains it.
- **Clicking outside a component leaves it.** The select release path ends the component
  edit when the click targets a face or silhouette vertex outside its scope, then selects
  what was clicked instead of passing through it.

**Verified:** build clean; `ctest` 9/9. New `tools_test` case for the seam groove
(`closedLoopAcrossASeamCoversThePlaneOnce`). The existing rectangle plane cases (opening,
wall, plate edge) still pass.

**Not reproduced:** the "lines closed but no face was created" report. A harness of nine
shapes (inside a face, along an edge, across the top, at a corner, on a wall, diagonal,
after an existing opening, across a seam) creates the face in every case, before and
after this change, except the seam case above. The remaining refusal is a loop whose
interior encloses an existing opening, which `splitFaceByPolygon` still declines by design.
A `.wb` file or the exact click sequence from the report is needed to go further.

**Not verified:** the component exit has no automated check; it needs a real click on a
laid-out viewport. The rectangle plane change is covered only by the pre-existing plane
cases, not by a new silhouette case.

## Session 197 — audit, and picking stops allocating per face

An audit of the whole program, then its first items. Debug build clean; `ctest` **9/9** in 3.2 s
(a new `perf_test` is the ninth), and the same 9/9 under AddressSanitizer and UndefinedBehaviorSanitizer. The program is 1.0.2, about 21k lines under `src/` and 9.5k
under `tests/`, and does more than the guide's v1 scope.

### What changed

- **Picking no longer allocates per face.** `insidePolygon` (`src/infer`) walked `faceLoops()`, which
  built two vectors per face per call, and `pickFace`/`hiddenBehindFaces` each built a `faceLoop()`
  only to read the face's first vertex. All three now walk the half-edge store directly. Measured in
  Debug, A/B against a detached worktree at HEAD: 200 picks over a 4,000-face grid went from
  **756 ms to 290 ms** (2.6x). Inference is not timed directly; it makes the same calls.
- **Adding a face rejects most faces without allocating.** Both scans in `document.cpp` now test a
  face's projected bounding box (walked straight off the half-edge ring) against the shape's before
  building any loop or flat copy, and `containingFaceForPolygon` reads its face normal and origin
  from the cached face and half-edge instead of a `faceLoop()`. 600 coplanar quads drawn one at a
  time went from **1,548 ms to 378 ms** (4.1x). The same quads into a bare `Mesh` take 10 ms.
- **Undo snapshots skip the derived maps.** `Mesh::copyWithoutIndices()` copies the topology and
  leaves out `edgeSlots_` and the spatial hash; `rebuildDerivedIndices()` restores them on undo and
  redo. That alone took the 600-face run from 1,548 to 1,187 ms, and it is what makes each snapshot
  proportional to the model rather than to its lookup tables.
- **`perf_test`** is a new check with loose ceilings and printed measurements, so these costs leave
  a trace in CI instead of being measured once and forgotten.
- **A sanitizer job** in `ci.yml`: Debug with `-fsanitize=address,undefined` over the whole suite.
  Run locally, 9/9 pass under both sanitizers; leak reporting is off because Qt's harness leaves its
  own allocations behind at exit.
- **Randomized kernel test.** 40 seeded pushes on a box; every accepted edit is checked with
  `validate` and with `freeHalfEdges(mesh) == 0`. A refusal is allowed, a hole is not.
- **Docs.** The scope table now lists arc, rotate, scale, offset and fillet; §10 describes stable
  ids and groups as built rather than pending; the user guide's tool table gained Arc, Fillet and
  Paint rows; `AGENTS.md` names the ninth check.

### What the measurements corrected

`addFace` was recorded as quadratic on the coplanar-container search. The first attempt at cheap
rejections changed nothing (1,518 vs 1,541 ms) and was reverted, and the conclusion drawn at that
point — that 99% of the cost was the snapshot — was itself wrong: the first rejections had left
the *overlap* scan allocating a loop for every face, and it was never optimised. With a bounding
box test in both scans the cost fell to 378 ms; the snapshot work took it down separately. Neither
number was visible without an A/B; both are now pinned by `perf_test`.

The 378 ms that remain are mostly the per-edit whole-model copy, which is still the design.

### Still open

1. Per-command undo deltas. The copy is now proportional to topology, but it is still one deep copy
   of the whole model per edit; deltas are the change that removes it.
2. Picking still scans every face and every vertex/edge; the allocation removal is a constant
   factor, not an index. A bounding-volume or screen-space broad phase is the next step.
3. `Viewport.cpp` (2,953 lines) still owns picking, typed-value parsing and tool dispatch. This is a
   multi-session refactor and was not started rather than half-done.
4. No format or lint gate (`.clang-format`); CI now has a sanitizer job but no Release build.
5. Product gaps: flat-only shading, corner fillets that share a face, no component instancing.

Not judged on a display.

## Session 196 — recent project cards can be deleted

Hovering a recent project card now shows a small trash button at the top right of its preview.
Clicking it opens two choices, each confirmed before anything changes:

- **Delete File…** removes the `.wb` from disk ("This cannot be undone") and then drops the card.
- **Remove from Recent Projects** forgets the entry and leaves the file alone ("The file stays on disk").

`ProjectCardDelegate` paints the button, and `StartWindow`'s viewport event filter hit-tests the same
`deleteButtonRect()` helper, so the picture and the click target cannot drift apart. After either
action `populateRecents()` reflows the grid; if nothing is left the empty page returns.
`ProjectLibrary::forgetRecentProject` removes the path from `recentProjects` in `QSettings` and
deletes the cached preview, which is keyed to the entry rather than the file. The new strings have
Spanish entries.

**Verified:** build clean; `ctest` 8/8. `ui_test` writes a scratch project, checks it joins the
recent list, `forgetRecentProject` drops it while the file stays, and a file removed from disk is
pruned as the list is read. It also builds a `StartWindow` (with the preview taken from the cache,
so still no display), finds the card by its path, paints the window, and paints the card through
its delegate in both states, requiring the hovered pass to put ink in the preview's top right and
the quiet pass to put none there.

**Limits:** the control is painted, not a child widget, so it has no keyboard focus or accessible
role of its own. Deleting a file cannot be undone. The hover state and menu placement were not
judged on a display.

## Session 195 — the materials look like materials

Session 194 made finishes object-sized; this session refined what every finish draws, since the
procedural surfaces were smooth colour fields with one noise term.

- **Wood.** More rings per solid (oak 9, walnut 12, pine 7, mahogany 10 per unit), a per-species
  latewood hardness, an earlywood-to-latewood gradient and a crisp latewood line. Each year's ring
  carries its own tone; the tones drift slowly along the board. Knots bend the grain before their
  dark eye and halo are drawn. Fine parallel grain inside each ring, a fiber layer along the board
  and light ray flecks add tooth. End grain has irregular ring widths, fine growth lines, radial
  rays and a smaller pith.
- **Brick.** Courses sit slightly unevenly, edges are bitten by fine noise, each brick has its own
  clay tone and burn mottling, and the lime joint is lighter and recessed rather than a black gap.
- **Concrete.** Broad pour stains, the cement's own mottling, aggregate chips at two scales and air
  pits, plus a little colour temperature so it does not read as fog.
- **Checker, stripes, herringbone.** Checker is now set in shaded grout with per-tile tone; stripes
  have a wandering painted edge, per-band tone and a canvas tooth; herringbone boards have their
  own tone and grain along the board.
- **Distance filtering.** `fwidth` of the finish point fades fine rings, rays, streaks, aggregate
  and grain before one pixel covers enough of the surface to shimmer.

**Verified:** build clean; `ctest` 8/8. `render_smoke` gained a finished oak **cube** sample (the
only check that reaches end grain: 196 350 warm px, luminance 48..133) and samples for **stripes**
(75 962 teal px, 938 203 cream px) and **herringbone** (149 372 board px, 3 571 seam px), which had
no render coverage before. Existing wood (48..132), brick (44..139), concrete (99..230), walnut and
checker checks pass. The frames were inspected: the cube reads as long grain on top and tree rings
on the cut faces, the brick has varied clay and lighter joints, concrete has visible aggregate, and
the patterns keep their tones and seams.

**Limits:** detail fades by screen footprint, so a very large object at a distance loses fine grain
by design. Tones were judged on six rendered samples, not across all species on a display. The
materials are still single-sample albedo: there is no surface-normal or specular response, so they
remain somewhat flat under the flat-shaded lighting.

## Session 194 — procedural finishes scale with the object

Reported: a 40x40 cube with a wood finish looked bad. The procedural materials were sampled at a
fixed world scale (oak rings every 0.2 m, knots every 0.8 m, brick courses 7.5 cm), so a small
object sat inside a fraction of one ring and a large one got hundreds of rings: either a flat tone
or moiré. Nothing about the object's size entered the figure.

All finishes are now sampled in the **connected solid's own space**. `triangulate()` unions faces
joined by a shared edge, takes the solid's bounding box, and emits a per-vertex sample point centred
on the box and divided by its longest side. `RenderMesh::triangleFinishPoints` carries it (three
floats per vertex, and empty when no face has a finish, so plain models pay nothing); the solid
shader samples wood, brick, concrete, the patterns and herringbone from it instead of world
position. Grain stays continuous across the faces of one solid, because they share the same space.

**Verified:** build clean; `ctest` 8/8, including `render_smoke`'s existing wood (warm, varied),
walnut, brick, concrete and pattern samples. `kernel_test`'s `testFinishScaleFollowsTheObject`
triangulates a 40 mm and a 40 m box with oak on every face: both span exactly one finish unit and
are centred on the solid, and a model with no finish keeps the point buffer empty.

**Limits:** the scale is per connected component of the mesh, not per group/component. Disconnected
faces in one group therefore scale separately, and a solid that touches another by a shared edge
treats them as one object. The figures are still procedural; a non-uniform object (say 4 m x 0.1 m)
normalises by its longest side, so its thin face shows only a slice of the figure. Not judged on a
display.

## Session 193 — a line-drawn square on a face becomes a face

Reported: with a cube, drawing a square with the Line tool in the middle of a side face (the same
on the top face) left no usable face there. The four lines were stored as loose edges; the closing
one made `Document::closeLoops()` call `addFaceWelded`, which laid a second face on the same plane
on top of the containing face. The plane was covered twice, and picking found the big face behind
the square, so it could not be selected or pushed on its own.

`closeLoops` now asks `containingFaceForPolygon` first. A loop that closes strictly inside a
coplanar face goes through `Mesh::splitFaceByInnerLoop`, so the containing face becomes a ring
with the square as its opening and the square becomes a real face sharing those edges. A loop
anywhere else still uses `addFaceWelded` as before. The fix is in the model, so both the Line tool
and `Document::addEdge` get it, on any plane.

**Verified:** build clean; `ctest` 8/8. New `tools_test` case `closedLinesInsideAFaceSplitIt` draws
a square inside a box top and inside a vertical wall: total surface area stays equal to the
original (the old code reported 17 m² for a 16 m² box), the wall/top becomes a ring plus the inner
face, the ring carries a hole, and `validate` passes.

**Limits:** the loop must be strictly inside the face; one that touches or crosses its boundary
still takes the older path. A loop drawn around an existing face (enclosing it) is unchanged and
still stacks a coplanar face.

## Session 192 — prepare version 1.0.2

Bumped `project(Workbench VERSION ...)` to **1.0.2** for the next tagged release. Since 1.0.1 the
work is sessions 186–191: a Paint tool and materials card (colours, four wood species, surfaces and
patterns), wood grain that reads as boards, the tool palette showing the tool a swatch started, the
hover and undo performance work, and an accent ring and glyph on the chosen tool.

**Verification before tagging:** Debug build clean, `ctest` 8/8, and a Release `cpack` runs the
install rules and names the Linux archive `Workbench-1.0.2-Linux.tar.gz`.

The tag is `v1.0.2` on `main`; `main` is fast-forwarded to `origin/main` and then given the `dev`
merge before tagging, because the two histories had diverged while releases were merged by pull
request.

## Session 191 — the chosen tool is marked, not just shaded

The floating tool card marked the active tool with `@selected`, a fill a few RGB steps away from
its `@hoverStrong` hover shade. In the light theme the two were almost the same colour, so the
chosen tool was easy to miss once the pointer moved away.

A checked button now carries a **2 px accent ring** and its glyph is painted in the accent instead
of the ordinary icon ink. `toolIcon()` supplies two `QIcon` states — `Normal/Off` in `@icon` and
`Normal/On` in `@accent` — so `refreshIcons()` keeps both correct through a theme change and the
button needs no custom painting. The fill is still `@selected` (the tests pin its lightness between
`@pressed` and `@hoverStrong`), so the mark reads as a chosen tool rather than a pressed key.

**Verified:** build clean; `ctest` 8/8. `ui_test` now compares the Line action's Off and On pixmaps
and asserts the checked glyph's strongest pixel is at least 40 blue-biased steps above the idle one,
which proves the accent variant is real rather than a fallback copy.

**Not verified by eye:** the ring at 34 px and the accent glyph on the dark theme's slate fill; the
test checks the pixels exist, not that the result looks balanced. The side rail that opens the side
panels keeps its old hardcoded checked style.

## Session 190 — hover stops re-uploading the model, and history has a memory budget

The first two items from session 189's list are done.

- **Selection and hover marks own a buffer.** The renderer used to interleave a per-vertex cue
  mark into the solid vertex data, so any hover or selection change had to retriangulate the whole
  document, re-pack every buffer and upload the model again (5.5 MB at 20k faces, 13.7 MB at 50k).
  `MeshRenderer` now keeps the static attributes at 11 floats a vertex and puts the mark in a
  separate dynamic buffer; `setFaceMarks()` rewrites only that buffer, from the per-triangle face
  ids kept by the last `setMesh()`. `Viewport::updateHighlight()` calls it instead of
  `rebuildModel()`, borrowing the widget's context when the change arrives outside `paintGL`. A
  hover now touches a few hundred kilobytes to a couple of megabytes instead of the whole model.
  `render_smoke` exercises this route directly: it uploads the mesh with no marks and then selects
  `topFace` through `setFaceMarks`, and still requires the selection fill to read blue.
- **Undo is bounded by memory as well as steps.** `Mesh::memoryFootprint()` accounts for the vertex,
  half-edge and face arrays, each face's openings, and the edge-slot, material and spatial-hash
  maps. `Document::record()` sums that over the history after every edit and drops the oldest
  snapshots until the stack fits `kMaxUndoBytes` (256 MB), always keeping the newest so one edit
  can still be undone. The step cap stays at 100 for small documents.

**Measured** (Release `-O2`, headless, temporary benchmark removed afterwards): a 20k-face mesh is
**17.5 MB per snapshot**, so 100 steps would be 1.7 GB — close to the 1.9 GB RSS session 189 saw. A
real 5k-face document built through `Document::addFace` peaked at **460 MB RSS** instead of growing
without bound, and after 100 material edits it held **72 undo steps** in **440 MB**, at 11.2 ms per
edit. Undoing all 72 took 147 ms.

**Verified:** build clean; `ctest` 8/8, including the new `setFaceMarks` path in `render_smoke`.

**Still open:** `Document::addFace` is still quadratic (5,000 separate faces took 27.4 s to draw in
the benchmark), and picking still scans every face. The per-command undo deltas from session 189's
list would remove the remaining snapshot cost entirely.

## Session 189 — performance baseline at 1k–50k faces

Measured headless on one core, Release (`-O2`), with a temporary benchmark built from the kernel,
model and inference sources (not committed; the file and binary were removed afterwards). Faces
were a grid of separate quads built through `Mesh::addFaceWelded` to measure steady-state work:

| faces | triangulate | pickFace | one material edit (snapshot) | undo | save |
|---|---|---|---|---|---|
| 1,000 | 0.25 ms | 0.07 ms | 0.86 ms | 0.38 ms | 2.2 ms |
| 5,000 | 1.5 ms | 0.33 ms | 5.8 ms | 3.3 ms | 13 ms |
| 20,000 | 10.7 ms | 1.3 ms | 27.6 ms | 24.1 ms | 57 ms |
| 50,000 | 27.8 ms | 3.4 ms | 83.9 ms | 85.8 ms | 143 ms |

Undo history at 20,000 faces costs about **20 MB per step** (1.9 GB RSS for 100 edits), because each
edit snapshots the whole document. Drawing through `Document::addFace` is **quadratic** in the number
of faces: 1,000 separate faces took 0.59 s, 2,000 took 2.6 s — each add scans every existing face for
containment/overlap.

Also measured: a hover or selection change re-runs `triangulate` and re-packs/re-uploads every buffer
(5.5 MB of solid vertices at 20k, 13.7 MB at 50k). Verdict: fine at sketch scale (≤5k faces), but
20k+ needs work. First priorities, in order: per-command undo instead of whole-model snapshots (or a
byte-bounded history), cache the render mesh by revision and update only the per-vertex mark on
hover/selection, and index faces for `addFace`/picking instead of scanning them all.

## Session 188 — wood that reads as a board

The four wood finishes were flat colour fields with rings around a world axis. The shader now
models a slab cut off-centre from a log, so the rings reach the face as **cathedral arcs** whose
spacing wanders along the length, with **sparse knots** (dark eyes and halos on a 0.8 m cell grid),
**pores stretched along the board** instead of isotropic noise, and **end grain** on faces cut
across the log, where the rings close around the pith. Species still set the two tones; they also
set ring spacing and how strongly the figure wanders (pine broad and lively, mahogany tight and
calm). The panel's wood samples gained a third grain line and a knot so they match.

**Verification:** build clean; `ctest` 8/8, including `render_smoke`'s oak (warm, varied) and walnut
(darker) samples. `ui_test` and `io_test` are unchanged and still pass.

**Limits:** no display review, so the grain and knots are sampled, not judged by eye.

## Session 187 — pattern materials, and the palette shows the tool it started

- **A Patterns category** in the materials card: **Checker** (charcoal/bone tiles), **Stripes**
  (diagonal teal on cream) and **Herringbone** (diagonal parquet with dark seams). All three are
  procedural and laid out on the face's own plane via `faceUv`, like the brick, so a pattern stays
  square on walls and floors.
- `FaceFinish` gained `Checker`, `Stripes` and `Herringbone` at the end, so the earlier codes the
  shader branches on do not move. The file format is version 10 and writes them by name.
- **The floating palette now follows a programmatic tool change.** Selecting a swatch activates
  Paint, and `activateTool` now checks the matching palette action, so the bucket is shown as the
  running tool instead of only being the one receiving clicks.

**Verification:** build clean; `ctest` 8/8. `ui_test` clicks a pattern swatch, checks the face took
it and that Paint is both running and reflected in the palette; `io_test` round-trips a checker
finish; `render_smoke` renders a checker face and requires both its light and dark tones.

**Limits:** no display review, so the patterns have been sampled but not judged by eye.

## Session 186 — wood species, and a swatch picks up the bucket

- **The materials panel gained a Wood category** with four species: Oak, Walnut, Pine and
  Mahogany, each a procedural board with its own tone and grain spacing in the shader. Surfaces
  (Plain, Brick, Concrete) is its own category now, so the card reads Colors / Wood / Surfaces.
- **`FaceFinish::Wood` became `FaceFinish::Oak`**, with Walnut, Pine and Mahogany added. The file
  format is version 9 and writes the species by name; a version 7 or 8 file's `wood` reads as oak,
  so nothing is lost.
- **Choosing any swatch now activates the Paint tool**, so the next face clicked takes the material
  just chosen. The bucket also moved to the end of the floating palette, after Text, instead of
  sitting third after the eraser.

**Verification:** build clean with no warnings; `ctest` 8/8. `ui_test` checks the wood species and
that an oak click leaves the Paint tool running; `render_smoke` draws a walnut face and checks it
is warm but darker than the oak, alongside the existing oak, brick and concrete samples; `io_test`
round-trips a brick finish and tools_test still covers material replacement.

**Limits:** not judged on a display. The face right-click menu still offers a single **Wood
Finish**, which now means oak.

## Session 185 — a paint tool, a materials palette, and one side card at a time

The Fill texture work reached its next shape: instead of two choices (Plain/Wood), the card is now a
materials palette with categories, and a Paint tool applies the chosen swatch to faces.

- **`Material`** (`model/document.h`) is a flat colour, a procedural finish, or nothing. A face shows
  one or the other, so `Document::applyMaterial` sets the chosen one and clears the other in **one
  undo step**. Plain clears both. `FaceFinish` gained `Brick` and `Concrete`; their enum values are
  the codes packed into `triangleFinishes`, so `Plain` stays zero and the shader branches on the
  number.
- **The Paint tool** (bucket, default key B) clicks a face and fills it with the shell's active
  material. It follows the same point-acquisition/pick path as the eraser and is Qt-free.
- **The panel is now Materials**, with **Colors** (eight flat swatches) and **Textures** (Plain,
  Wood, Brick, Concrete) and painted samples. A swatch click fills the selection and arms the Paint
  tool; swatches stay enabled with nothing selected so a paint colour can be chosen up front. The
  status line reports the selection's material, or "Mixed materials".
- **One side card at a time**: opening Properties, Groups & Components or Materials closes whichever
  of the other two is open, using the explicit hidden state so it also holds before the window is
  shown.
- **Renderer**: brick courses (normal-projected axes, offset rows, mortar) and concrete (fbm body and
  pores) are procedural functions of world position like the wood. The file format is version 8 and
  writes each finish by name; older files still load.
- Spanish covers the new strings and the tool name (Pintar), and the guide's finish section is now
  "Filling faces with materials".

**Verification:** build clean with no warnings; `ctest` 8/8. `tools_test` checks that a colour and a
finish replace each other and that Plain clears both; `io_test` round-trips a brick finish; `ui_test`
checks the colour/texture swatches, brick application, and that opening Materials closes Properties;
`render_smoke` now draws brick and concrete faces and samples them (warm mortar courses; neutral,
varied concrete).

**Limits:** no display review this session, so the palette's layout and the new textures have not
been judged by eye — only sampled and compiled. The face right-click menu still uses the older
`setFaceColors`/`setFaceFinishes`, which can leave both a colour and a finish on one face; the panel
and Paint tool do not.

## Session 184 — the tool palette's glyphs follow the theme

The floating tool card's icons kept a fixed dark stroke (52, 58, 70) from before the themes, so on
the dark theme they were dark ink on the dark card and nearly disappeared. `toolIcon` now paints with
`uiColors().icon`, the same ink the command bar, side rail and side-panel buttons already use: dark
on the light card, light (219, 227, 240) on the dark one. `refreshIcons` already ran on a live theme
change, so the palette repaints with the rest of the chrome and no new wiring was needed.

**Verification:** build clean with no warnings; `ui_test` passes. Not checked on a display: the
contrast of the repainted glyphs against the translucent dark card.

## Session 183 — the finish gets a card of its own

The wood finish could only be reached from the face context menu, which is the wrong place for
something set on a whole object. This session gave it a panel in the side column, under Properties
and Groups & Components.

- **A new `FinishPanel`**, built like the other two cards: title, minimize button, two choices —
  **Plain** and **Wood**, each with a painted swatch — and a line under them saying what is selected
  and what it already carries. The checked choice is the selection's finish; a mixed selection leaves
  both unchecked and says "Mixed finishes"; with no faces held both are disabled.
- **One action for the whole selection.** A click emits the finish to the shell, which calls
  `Document::setFaceFinishes` on every selected face as one undo step. Selecting a solid's faces, or a
  collection through the Groups & Components panel, and clicking Wood finishes all of it at once.
- **Reached from the right rail**, which gained a third icon (a grained board, drawn in the theme's
  ink like the other two) and **View ▸ Finish**. The card is closed at start, like Groups &
  Components. `layoutSidePanels` now lays out any number of open cards: each at its own height until
  the column runs out, then all of them in proportion.
- The live theme switch restyles the card with the other two panels, and Spanish covers the new
  strings (`Finish` → "Acabado", `Plain` → "Liso", `Wood` → "Madera").

**Verification:** build clean with no warnings; `ctest` 8/8. `ui_test` now builds a face, selects it,
and clicks both choices through the panel: a fresh face reads as plain, both choices are disabled with
nothing selected, Wood sets the finish and checks the Wood button, Plain clears it again, and the
theme switch restyles the card.

**Limits:** the panel does not change the finish itself. The board direction is still the shader's
fixed axis, a finished face still has no colour of its own to choose, and the tone has not been judged
on a display.

## Session 182 — a wood finish, first slice

The next-steps list had a per-object wood finish on it (session 166). This session built the part
that makes an object read as one piece: a procedural plank whose grain is a field in world space, so
it does not restart on each face, assignable and undoable like a face colour, and saved in the file.

- **The model** has a `FaceFinish` beside the face colour (`Plain`, `Wood`), stored on the face's
stable id in `Mesh` exactly as colours are, so it follows a face through topology rebuilds, travels
with a duplicated face, and is cleared with the mesh. `Document::setFaceFinishes` applies it to the
selected faces as one undo step.
- **Triangulation** carries a per-vertex finish flag (`RenderMesh::triangleFinishes`), and the solid
pass packs it as a fifth attribute — the interleave went from 11 to 12 floats per vertex.
- **The shader draws it.** Value noise, three octaves, and rings measured as the distance from a log
axis: `radial = length(cross(world, axis))` with a noise wobble, so the figure is a set of cylinders
around one board direction. Because the figure is a function of **world position** — which the
vertex shader rebuilds from the packed position plus `uReference` — every face of a solid samples
the same board and the grain runs unbroken across shared edges. Wood replaces the flat face colour
and the default grey; selection and hover still draw over it, so a finished face stays pickable.
- **The file** format is version 7 with one `facefinish <face> wood` line per finished face; older
files load with every face plain, and an unknown finish name is refused rather than ignored.
- **The UI** puts **Wood Finish** and **Plain Finish** in the face context menu under the colour
commands, with Spanish strings; `docs/USER_GUIDE.md` has a short "Finishing a face" section.

**Verification:** build clean with no warnings; `ctest` 8/8. New checks: `kernel_test` (a finish is
remembered on the stable id and cleared by `Plain`), `tools_test` (applied, round-tripped through
the document, and undone), `io_test` (the finish comes back from the file, and an unmarked face comes
back plain), and `render_smoke`, which draws a finished 1.2 x 0.9 m face in orthographic view and
requires 40 000+ warm pixels (red well above blue) and a luminance spread of at least 25 between the
deepest and lightest warm pixel — a flat fill fails it. That run reports 153 423 warm px and a
luminance range of 89..132, so the grain is genuinely varying, and writes `render_wood.png`.

**Limits, and what the next slice owes this feature:**
- Assignment is per face. "Each object gets its own finish" is one step short: a group can be
  selected and finished face by face, but there is no single action that finishes a whole solid or
  collection, which is the convenience the brief asks for when a model has many objects.
- The board directions and ring spacing are fixed in the shader (about five rings per metre along a
  fixed axis). A per-object orientation, or a choice of a few woods, is not there yet.
- The finish wins over the face colour, by design, so a coloured face that is finished shows wood and
  gets its colour back when the finish is cleared — but `Properties` does not report which finish a
  face carries, so the only feedback is the picture.
- No frame was taken, so the tone is unjudged by eye: the lit face comes out around 89..132 luminance,
  which is on the dark side for oak and is the first thing to look at on a display.
- X-ray, selection and hover are covered only by the existing checks on unfinshed geometry.

## Session 181 — the tool card's hover is lighter

Hovering a tool used the quiet `hover` role, which is tuned for menu items and buttons on an opaque
surface; on the translucent card over the drawing it barely lifted, and on the dark card it was
darker than the chosen tool. A `hoverStrong` role now sits between the card and the chosen tool:
#e5edfa in the light theme and #42526f in the dark one, against the selected #dbe6f7 / #4c5d7e and
the quiet hover #dce6f5 / #33405a. Only the palette's `:hover` rule moved; menus, lists, buttons and
toolbar buttons keep `@hover`.

**Verification:** build clean with no warnings; `ctest` 8/8, with new assertions that on the dark
theme hover < hoverStrong < selected, and on the light theme hoverStrong is lighter than both the
quiet hover and the chosen tool, so the card's three states keep their order.

**Limits:** no frame was taken, so the step was chosen by number rather than by eye. Hovering a tool
that is already chosen is now the card's two brightest states together; they are about ten levels
apart in the dark theme, which the assertions allow but only a display can judge.

## Session 180 — a chosen tool's fill is lighter

The tool palette's checked button borrowed `@pressed`, so a selected tool and a button being pressed
were the same shade and the selection read as a dent in the card. It is a role of its own now:
`selected` is #dbe6f7 in the light theme (one step above the #cfdcef pressed shade) and #4c5d7e in
the dark one (one step above #3d4c6a). Only the palette's `:checked` rule changed; `@pressed` still
draws buttons and tool buttons that are being held down.

**Verification:** build clean with no warnings; `ctest` 8/8, with a new assertion in both themes that
`selected` is lighter than `pressed`, so the two cannot drift back together unnoticed.

**Limits:** no frame was taken — "a bit lighter" is a judgement by number (about 11 levels of
lightness in each theme), not by eye, and the exact step is easy to nudge if it is too little or too
much. The side rail's own checked tint is still the translucent accent it had before the interface
theme; it was left alone because it marks a panel being open rather than a tool being chosen.

## Session 179 — the tool palette keeps its own glyph ink

Session 178 moved every icon to the theme's ink. The floating tool palette should have kept the look
it had in the previous dark interface, so `toolIcon` is back on its one fixed dark stroke (#343a46)
while the command bar and the side rail keep `uiColors().icon`.

The code says why that is not simply an oversight: the tool card floats over the canvas, whose
colours the interface theme never changes, and the card is drawn at the translucency preference's
alpha. What shows through it is therefore the light drawing rather than the theme's surface, which
is not true of the opaque command bar the theme's ink is chosen for. `refreshIcons` still redraws the
tools; it paints the same pixels, and keeping one path costs nothing.

**Verification:** build clean with no warnings; `ctest` 8/8 (`ui_test` samples the Save action's
glyph, which is a command-bar icon and still follows the theme, so the two inks are covered as two
separate things).

**Limits:** no frame was taken. At the shipped 20% translucency the dark card composites over the
light canvas to roughly #515969, where the dark stroke is about 1.8:1 — legible as a shape rather
than as a crisp line. If those glyphs read too faint, the honest fix is an ink chosen for the
composited card instead of either of the two fixed colours, which needs the translucency at icon
draw time.

## Session 178 — icons are drawn in the theme's ink

The dark interface was readable except for its icons: every glyph in the command bar, the menus, the
tool palette and the side rail was painted with a fixed dark stroke (`QColor(52, 58, 70)`) at build
time, so on a dark bar they were nearly invisible.

- **A `icon` role** in `UiColors` (`src/ui/AppStyle`): #343a46 in the light theme — the exact colour
the glyphs had, so nothing shifts there — and #dbe3f0 in the dark one, deliberately a little softer
than the text ink because a 2 px stroke reads heavier than a letter.
- **The three glyph painters** (`toolIcon`, `panelIcon`, `commandIcon` in `src/ui/MainWindow.cpp`)
now take their ink from `uiColors()`, and the Save As icon's under-stroke behind the pencil is the
bar's own surface rather than `Qt::white`, so the crossing point erases to whatever the bar is.
- **`MainWindow::refreshIcons()`** redraws every icon — the five command actions, both side-panel
actions and each tool in `kTools` — because an icon is a pixmap that carries the colour it was
painted with and the palette cannot reach it. `applyInterfaceTheme()` calls it, so a theme chosen in
Preferences and a system scheme change both redraw the bars.
- **`MainWindow::setInterfaceTheme(ThemeChoice)`** is now the public way to change the theme: it
stores the choice and applies it, and `editPreferences` uses it. That closes session 177's limit:
`ui_test` drives the live switch through it instead of only applying the style directly.

**Verification:** build clean with no warnings; `ctest` 8/8. `ui_test` now switches the built window
to dark and back and samples the Save action's glyph: the brightest opaque pixel must be light
(> 150) on the dark theme and the darkest must be dark (< 100) on the light one, which fails if the
icon keeps the ink it was painted with; it also requires the live switch to restyle the properties
panel's own stylesheet.

**Limits:** no frame was taken, so the chosen ink was not judged by eye — a glyph at #dbe3f0 on the
#232b3a bar is a ratio of about 10:1, but whether it reads too bright beside the text is a judgement
for a display. Disabled icons are left to the style's own fading (`generatedIconPixmap`), which is
fed by the theme palette but not asserted here. The window's title-bar icons and the installer are
untouched.

## Session 177 — the theme follows the system and changes at once

Session 176 shipped Light and Dark with one cost: a chosen theme only landed at the next start,
because the panels write their own stylesheets when they are built. That is gone, and the theme can
now follow the operating system.

- **`ThemeChoice`** (`src/ui/AppStyle`) splits what the user picked from what is drawn: Light, Dark,
or **Follow the system**. `themeKey`/`themeChoiceFromKey` store "light"/"dark"/"system", and
`resolveTheme` asks `QStyleHints::colorScheme()` for the system answer (guarded by
`QT_VERSION >= 6.5`; before that, following the system is the light theme, and CMake still accepts
6.4). `applyAppStyle` takes the choice and resolves it, so everything downstream keeps reading one
resolved `Theme`.
- **The switch is live.** `MainWindow::applyInterfaceTheme` re-applies the application sheet and
palette, then asks every surface that styled itself to do it again: `PropertiesPanel::restyle`,
`CollectionsPanel::restyle`, the tool palette's button sheet (now a named helper, used by both the
builder and the switch), the status bar's refusal colour, and a repaint of the palette's own card.
Accepting Preferences with a different theme calls it before the "Preferences saved" message.
- **Following the system follows it while the window is open.** The shell connects
`QStyleHints::colorSchemeChanged` and re-applies when the choice is System. The palette keeper
re-resolves on every platform palette change too, instead of reusing the theme resolved at the last
apply, since under that choice a platform palette change is the signal that the scheme moved.
- **Dark table contrast pass.** Secondary and disabled ink were lifted (`muted` #bcc8d9, `hint`
#a1aec2, `faint` #8895aa) to clear the 4:1 the old values missed on the dark surfaces, and borders
were lightened (`border` #4b5871, `panelBorder` #46536b) so a field's outline and a card's edge are
visible rather than almost the fill. The refusal colour is a role now (`warning`), a light red on the
dark theme.

**Verification:** build clean with no warnings; `ctest` 8/8 (`render_smoke` runs against
`DISPLAY=:1`; `xvfb-run` is still not installed). `ui_test` now checks the three theme choices and
what the dialog returns for each, the shipped default, key round-tripping and the unknown-key
fallback, that following the system resolves to a real theme, the dark palette, the lifted disabled
ink and lightened warning, a combo popup following the theme (not just its closed field), and that a
`PropertiesPanel` built dark carries the dark panel colour and picks up the light one after
`restyle()`. `language_test` passes with the new Spanish strings for Follow the system and the
reworded tooltip, and with the stale restart sentence removed. A scratch-`XDG_CONFIG_HOME` start with
`display/theme=dark` printed nothing, so the tuned sheet still parses.

**Limits:** the live switch is covered at the style and panel level, not through the modal
Preferences dialog, because `MainWindow::applyInterfaceTheme` is private and the suite does not drive
the dialog; the wiring from the accepted dialog to it is the one line that no test executes. The
system-following path was exercised by resolving the choice, not by moving a real OS scheme. No frame
was taken, so the tuned dark table is still unjudged by eye. `docs/USER_GUIDE.md` describes the three
choices and that a theme applies at once.

## Session 176 — the interface has a light and a dark theme

The next-steps list had an interface theme on it (session 175). It is built: **Display -> Interface
-> Interface theme** offers **Light** and **Dark**, and the choice is stored as `display/theme`.
The editor is not part of it — the canvas keeps its backdrop, grid and model colours.

- **One colour table per theme** (`UiColors` in `src/ui/AppStyle`): 27 roles — window, panel,
surface, ink, muted, hint, faint, borders, hover, pressed, accent and its text, control, disabled
surface, text selection, scroll handles, tooltip, warning, shadow. `uiColors()` returns the active
theme's table, so nothing draws a colour it looked up anywhere else.
- **The stylesheet is a template.** `@ink`, `@surface`, `@accent` and the rest are replaced from that
table, by `themedStyleSheet` for the application sheet and for every widget that keeps its own
(properties panel, collections panel, both start-window surfaces, the preferences dialog's cards,
the tool palette's buttons, the combo popups). The command bar's translucent background is the
theme's own bar surface at the preference's alpha. One consequence worth knowing: the sheet no
longer has a `%1`, so the alpha is written into the token.
- **The palette follows the theme.** `appPalette(theme)` builds it from the same roles, and
`LightPaletteKeeper` became `PaletteKeeper`: it puts the *active theme's* palette back when the
platform replaces it, which keeps session 174's Windows fix without hard-coding light. A dark
theme therefore supplies its own dark palette rather than letting Windows' dark one show through.
- **The chrome that paints itself** moved onto the table too: the tool palette's card and its
buttons, the start window's project cards and the placeholder cube (delegate painting), and the
status bar's refusal colour, which needed a lighter red on a dark bar and is now a `warning` role.
- **The theme is applied at start, like the language.** `main()` reads it before the start window
exists, because a panel writes its stylesheet once when it is built. Choosing a theme in
Preferences stores it and says it changes next time; `MainWindow` keeps the stored value
(`theme_`) apart from the one the window was drawn in (`appliedTheme_`), so accepting Preferences
with a new theme cannot restyle the application sheet while the panels keep the old colours.

**Verification:** build clean with no warnings; `ctest` 8/8 with a real display available
(`render_smoke` included — `xvfb-run` is not installed here, plain `ctest` found `DISPLAY=:1`).
`ui_test` now checks that Display offers the theme, that choosing Dark is what the dialog returns,
that applying it darkens `QPalette::Base` and the colour table, that a spin box the stylesheet does
not draw takes the dark surface, that a theme key round-trips and an unknown one reads as light, and
that applying Light restores the light palette before the existing Windows-palette check runs.
`language_test` passes with the new Spanish entries. `QT_QPA_PLATFORM=offscreen ./build/workbench`
started against a scratch `XDG_CONFIG_HOME` holding `display/theme=dark` and printed nothing, so the
dark sheet parses and the dark start does not warn.

**Limits:** no frame was taken, so the dark table's contrast is unjudged by eye — the accent on the
panels, the disabled ink, and the combo popups under a dark Fusion style are the places to look. The
restart rule is the honest cost of panels styling themselves once; a live switch would mean a
`restyle()` on four widgets. The auto-save toast keeps its light-green surface in both themes. The
installer and the Windows look are unchanged and still unchecked on Windows.

## Session 175 — record an interface theme option as a next step

Asked how hard an interface theme option would be, with the editor left as it is, and to keep it
on the next-steps list. No code changed: the note was candidate item 7, and session 176 built it.

- **What already helps.** `src/ui/AppStyle` is one stylesheet and one palette built from one list
of colours, and `MainWindow::applyChromeTranslucency` already re-runs `applyAppStyle` while the
app is open, so a theme would ride the same path a preference change uses today.
- **What it would cost.** The colours become a small named set (a `Theme`), the choice goes in
`QSettings` as `display/theme`, Preferences gets a control on the Display page beside Bar
translucency, and `appLightPalette()`/`LightPaletteKeeper` become theme-aware. That is the whole
plumbing; the rest is Spanish strings, `language_test`, and a `ui_test` check.
- **Why it is not just plumbing.** The palette was made light on purpose in session 174 to stop
Windows' dark controls showing through, so a theme must keep that guarantee rather than hand the
palette back to the platform, and "follow the system theme" is the one option that fights it.
- **What stays put.** The canvas clear colour is hard-coded in `src/render/Viewport.cpp` and
`ProjectLibrary.cpp`, not taken from `AppStyle`, so the editor can keep its light backdrop however
the interface is themed.
- **Verification:** `git diff --check` passes. No build or tests were needed for this
documentation-only edit.

## Session 174 — one light palette for the whole interface

Windows in its dark theme gave the application a dark palette while Workbench's surfaces stayed
light. The stylesheet only reaches the parts it names, so the controls that draw themselves — a spin
box's field and arrows, a check box's indicator, a combo box's closed field — went dark inside the
light Preferences dialog, with dark ink on them; the Preferences options were the visible case.

- **A light QPalette** (`appLightPalette()` in `src/ui/AppStyle`) now carries the stylesheet's own
  colours for every role and group, and `applyAppStyle` installs it on the application beside the
  stylesheet, so controls built later inherit it too.
- **A theme change while the app runs replaces that palette.** A small application event filter
  (`LightPaletteKeeper`) handles `QEvent::ApplicationPaletteChange` and puts the light palette back,
  so the switch Windows makes at dusk cannot leave the interface half dark.
- **Fusion on Windows** (`src/main.cpp`, Windows builds only). The native Windows styles draw some
  parts from the system theme and, in the Windows 11 style, only honour palette roles that are set on
  the widget itself — the application-level palette reads as unset to that style. Fusion paints from
  the palette and the stylesheet alone, which is what the rest of the interface already assumes. The
  cost is that Windows native spin/combo arrows and check indicators are now drawn by Fusion.
- `styleComboBoxPopup` builds its palettes from the shared one instead of repeating the colours.

**Verification:** build clean with no warnings; `ctest` 8/8 including `ui_test`, which now sets a dark
application palette the way Windows does and requires the application palette to come back light and
the Preferences speed field, language list and auto-save check box to keep light surfaces and dark
ink. `QT_QPA_PLATFORM=offscreen ./build/workbench` starts without a stylesheet warning.

**Limits:** none of this was seen on Windows. Whether Fusion is the look the user wants in place of
the native Windows arrows is a judgement for a frame, and the `LightPaletteKeeper` path is exercised
by the test's palette change, not by a real OS theme switch.

## Session 173 — make combo-box options readable on Windows

- Assigned each combo box an explicit light closed-field palette and a dedicated popup list with
  dark option text and readable hover/selection colours, avoiding Windows' native combo palette.
- **Verification:** `cmake --build build` succeeds on Linux. The Windows popup still needs visual
  confirmation.

## Session 172 — simplify downloads and audit dialog contrast

- Replaced the long README build and Windows packaging walkthrough with a concise Windows/Linux
  Downloads section and moved source-build instructions to `docs/BUILDING.md`.
- Added two screenshots under `docs/images/` and embedded them in the README.
- Added a Linux release packaging job that publishes the CPack tarball alongside the Windows
  installer and ZIP. The Linux archive needs Qt 6 runtime libraries and OpenGL 3.3.
- The release publishing job waits for both platform test jobs and both package jobs to succeed.
- Audited app dialogs and native controls: QMessageBox, Preferences, StartWindow, and New Project
  now set readable foreground colours, and shared combo/spin controls explicitly use dark text.
  Native Windows file and colour dialogs use the OS appearance.
- Narrowed the install package to the license and user guide instead of shipping internal build,
  status, and release notes.
- **Verification:** Debug and Release builds succeed. Release `cpack` succeeds and its archive has
  `bin/workbench`, the license, and user guide. Tests were not run. Windows visuals still need
  confirmation.

## Session 171 — keep Preferences text readable on Windows

- Scoped explicit dark foreground and light surface colours to Preferences labels, checkboxes,
  value controls, and combo-box lists. This prevents Windows' native palette from making dialog
  text white on its light background.
- **Verification:** `cmake --build build` succeeds on Linux. The dialog still needs a visual check
  on Windows.

## Session 170 — prepare version 1.0.1

- Bumped the CMake project version to `1.0.1` so the next release tag can match the version check.
- Updated current package and tag examples in the README and Windows guide; clarified the CI
  comment to avoid a stale version-specific example.
- **Verification:** `cmake --build build` succeeds. Tests were not run; the version and documentation
  changes do not alter application behavior.

## Session 169 — launch Windows without a console window

- Set the `workbench` target's `WIN32_EXECUTABLE` property so Windows builds use the GUI subsystem
  and do not open a terminal alongside the app.
- **Verification:** `cmake --build build` succeeds on Linux. The Windows executable still needs to
  be rebuilt and launched on Windows to confirm the behavior.

## Session 168 — prepare a development branch

- Created local `dev` at the current `main` commit (`c257f54`). It has not been pushed.
- Recommended keeping `main` as the stable, buildable source branch, with tests and CI intact;
  GitHub Releases remain the user download surface. `projects/` and agent-only documents can be
  excluded from a user-facing installer without removing them from the source branch.
- No branch contents were removed or rewritten. Confirm the desired branch model before changing
  remote branches or curating `main`.

## Session 167 — clarify the Windows release path

- The release job is tag-triggered (`v*`); pushes to `main` run the installer job, which uploads a
  temporary Actions artifact, while the release job is correctly skipped. The release tag must
  match the CMake project version (`1.0.0`). No release tag is present in the local repository.
- Added a prominent README download section pointing Windows users to the latest GitHub release,
  noting the installer and portable ZIP and the unsigned SmartScreen warning.
- **Verification:** `git diff --check` passes. No build or tests were needed for this documentation change.

## Session 166 — capture the wood-finish feature brief

- Recorded the proposed per-object wood appearance in Candidate next steps: grain should read as
  one coherent piece across the object's faces, and objects should be assignable independently.
  The initial goal is one convincing object, not a full material library.
- No implementation or verification was done.

## Session 165 — simplify the README license note

- Removed the Lucide attribution from the README license section, leaving the MIT license link.
- **Verification:** `git diff --check` passes. No build or tests were needed for this documentation-only edit.

## Session 161 — auto-save notification has a preference switch

- General → Saving now has **Show auto-save notification**, enabled by default. The setting is
  stored with the auto-save options, restored by Restore Defaults, and controls the green toast
  without disabling automatic writes. Turning it off also hides a toast already on screen.
- Added its Spanish label and tooltip.
- **Verification:** `cmake --build build` succeeds. Tests were not run.

## Session 160 — automatic saves show a confirmation toast

- A successful auto-save now shows a green, five-second notification at the top-right of the
  editor, with the Lucide SaveCheck icon and the saved filename. Failed writes and unchanged or
  untitled documents still show no success notification.
- Added SaveCheck to the local Lucide path set. The toast follows viewport resizes and replaces the
  auto-save's former status-bar-only message. It does not intercept clicks on the canvas.
- **Verification:** `cmake --build build` succeeds. Tests were not run; the toast has not been
  visually checked on a display.

## Session 159 — ruler highlights and text label properties

- A selected tape-measure guide now highlights the measured endpoint-to-endpoint span in a bright,
  thick selection colour, in addition to its extended guide line. This keeps the selected segment
  visible next to its measurement label.
- Text labels now count as selected in the Properties summary. Selecting one label shows its text
  in an editable field; committing the field uses `Document::setText`, so edits are undoable and
  refresh the canvas and modified state. The new strings have Spanish entries.
- **Verification:** `cmake --build build` succeeds. Tests were not run.

## Session 158 — selecting annotations highlights their lines

- Selected text annotations now draw the leader in the selection blue as well as outlining the
  text box; the leader's anchor marker receives the same highlight.
- Tape-measure guides already had a selection overlay, but it projected long world-space endpoints
  directly and skipped the highlight if an endpoint was behind the camera. The overlay now clips
  that line to a safe positive camera depth and extends its screen-space projection across the view.
- **Verification:** `cmake --build build` succeeds. Tests were not run.

## Session 157 — anchored cursor fallbacks stay near their starting point

- Text placement now captures a camera-facing plane through the first point and uses the shared
  `planeSnap` path for the label position. This prevents the second click from falling to a distant
  ground-plane point when placing a label from a side view.
- The same ground fallback affected Line and Tape Measure after their first point. They now capture
  that point's support plane and use it only when ordinary inference falls back to the ground;
  geometry, axis and other explicit snaps remain available.
- Rotate and Scale had the same issue after choosing a pivot. Their empty-space cursor fallback now
  stays in a camera-facing plane through the pivot. Move already used that behavior. Rectangle,
  Circle and Arc already constrain cursor acquisition to their initial support plane.
- **Verification:** `cmake --build build` succeeds. Tests were not run.

## Session 156 — checked push/pull between raised faces

- The kernel has a test for raising two outer strips and then pushing the middle strip between
  them. That middle push is intentionally refused as `NeighbourWouldFold`: its corners meet the
  neighboring step walls at points, and the current step construction cannot preserve those walls.
- This confirms the refusal is expected for the raised-neighbor case. A fully coplanar set of faces
  is a different configuration and should not be inferred to have the same limitation.
- No code changed. This was checked by reading the existing kernel path and its test; no run was
  needed.

## Session 155 — rectangle dimensions and readable save prompt

- The rectangle tool now shows its live width and depth beside the cursor, formatted in the
  current project unit like the line and push/pull readouts. The measurements field also shows
  those live dimensions as its placeholder while the opposite corner is being positioned, keeping
  the field empty and ready for exact typed values. The canvas label is drawn last, above model
  annotations, and kept inside the viewport when the cursor is near an edge. As valid dimensions
  are typed, the same label switches to those values while the rectangle preview updates.
- The application stylesheet now gives dialog and `QMessageBox` labels explicit dark foreground
  colours on the light surface. This addresses the Windows exit prompt where platform palette
  text appeared white on white.
- **Verification:** `cmake --build build` succeeds. The final `ctest` run passed 7/8; only
  `render_smoke` failed because no GL context was available. `xvfb-run` is not installed here, so
  the documented headless GL route could not be used. The Windows exit prompt has not yet been
  checked on the machine where the contrast issue was reported.

Last updated: 2026-12-04 (session 196: recent project cards can be deleted)
Current milestone: **M1–M6 — done**, feature-complete against the v1 scope in PROJECT_GUIDE §2
The project is version **1.0.1** and has an install and packaging target. The Linux CI run is
green (confirmed by the user).

## Candidate next steps

Cheapest useful things first; nothing here is a commitment, and none of it needs a design session.

**Active thread: Windows.** `docs/WINDOWS.md` has the three certain faults (`M_PI` in the kernel and
in the tools, narrow document paths in `document_io`, and MSVC's code-page reading of the sources —
all three fixed), the build recipe, why the render check stays on Linux, and the list of what that
build should report. The user built and installed the Windows package and it works (session
148), so the MSVC build and the NSIS installer are proved; the rest of that document is still worth
reading before touching the Windows path. Session 162 addressed a Windows startup layout issue:
floating panels are laid out again after the main window is shown, when the viewport geometry and
child visibility are available. Session 163 refined the Preferences dialog with a larger surface,
navigation rail, and clearer content framing. Session 164 fixed the Rotate fallback to use its
axis plane (not a camera-facing plane), and updated the Text leader test for placement on the
anchor's view plane. The build and `tools_test` pass; seven of eight CTest checks pass here. The
remaining `render_smoke` needs a GL context, unavailable in this environment. Windows startup
behavior and the visual pass still need confirmation on Windows.

1. **A blend where two fillets meet.** The largest remaining modelling gap: a rounded corner shares
a face instead of being a rounded patch. Read in session 153: `filletEdge` builds its strip from
the two faces' offset boundaries and a cap at each end, and refuses with `RoundedCorner` when a
corner of the edge already carries a fillet, because the existing strip's walls stop at the first
arc's segments rather than running to the corner. A blend needs a patch between two arcs and the
two offsets, i.e. a new construction with its own corner cases — not a change to the refusal.
2. **Use it on a real display again.** The window was driven here in session 116, but the free
move, the meet-a-step push and now the push past a step and the scale handles are pinned only by
tests. Worth a pass over the move's feel, Ctrl under the grid, and the past-a-step result in a real
frame.
3. **A push where a step's own wall meets the floor's corner.** Session 150 dissolves any number of
walls that fold at the same height, so a recess floor rises above the walls around it. The floor
between two raised *steps* is still refused. Session 153 traced the refusal instead of guessing, in two experiments, and both are recorded here
because they decided the shape of the work. **(1)** With the guard in `collapseThroughWalls` turned
into a print, the collapse itself goes through — not one of its returns fails — and the push dies one
step later: the taller step's wall reaches `extrudeFacePastSingleWall`, whose meeting stage
(`extrudeFaceMeet`) returns `-1` on the surface the collapse has just produced. **(2)** Allowing the
one-corner face to follow, and letting a failed single-wall splice fall through to the collapse,
*does* build the push: 22 faces, closed, `validate` passes, cap at 2.0 m. But the volume comes out
7.23 where the push should add 1.2 m³ to 5.82 — and the extra 0.21 is visible in the face dump as
the left step's top bent into a ramp from 1.5 to 1.8, because the first collapse had welded the
strip's corners onto that step's top corners and the second rise then dragged them up with it.

So the guard is neither the obstacle nor the answer, and the face dump says what the answer is. After
the first wall folds, the strip's edge *is* the lower step's top edge — one shared vertex. The
second rise must therefore **re-create the wall it just consumed**: the strip has to extrude its own
side faces from that welded edge (1.5 → 2.0 at x = 0.7) instead of dragging the shared corner up,
which is a continuation the collapse does not have — it only knows how to move the whole loop. Two
constructions, in the order they have to happen:

1. A welded corner belongs to the still face. A later pass gives the moving face its own vertex
   there (splitting the corner, which means splitting the edges around it too, so the neighbouring
   loops each gain a vertex), then
2. extrudes the strip's side wall from the still edge rather than from the moved corner.

A third experiment (session 153) tested the shortest continuation on offer — meet the lower wall, then
`extrudeFaceStep` the rest — and it fails the same way from the other side: the meet is correct
(volume 6.42, cap at 1.5), and the step then lifts the lower step's top with it (7.72 instead of
7.02, the step's face centre at 2.0). So the chain cannot be built from the pieces that exist,
because the corner that has to stay and the corner that has to rise are the *same vertex*.

The construction the case wants, written down before the next attempt: the face's own side walls
have to be built from each neighbour's top edge up to the new height, and the perimeter faces the
corner sits on (the outer wall columns here) split at exactly those heights, so the pin stays put
and only what is above it moves. That split is the missing operation — everything else the kernel
already does. Whether the outer wall is split (top edge straight) or bent into a trapezoid is then a
consequence of where the split is put, not a separate design choice. All three experiments were
reverted; the kernel and `kernel_test` carry no diff from this session.
4. **A recess in a shape the ray guard misjudges.** The depth guard casts from the face centre, so a
strongly non-convex solid can refuse a recess that would fit (or, in principle, accept one that
would not). A per-corner check would be stricter.
5. **Small move polish.** A drag over the selection's own face lands within a few centimetres of a
distant aim instead of exactly on it (session 117 limits). The height readout went in at session
152, so what is left is that one precision case.
6. **Per-object wood finish.** Started in session 182: a procedural wood finish that is assigned per
   face, drawn from world position so a solid's faces share one board, saved in the file and
   undoable. Session 183 added the Finish panel under the side cards, which applies one finish to
   everything selected in one step. What is left is a per-object board direction (the axis and the
   ~5 rings/m spacing are fixed in the shader) and a look at the tone on a display. A material
   library is still not wanted.
7. ~~**An interface theme option.**~~ Built in session 176, and made live with a Follow the system
   choice in session 177. What is left is a visual pass on Windows and a judgement on the dark
   table's contrast, both recorded in those sessions' limits.

## Session 154 — a guide can be picked and deleted

A tape-measure guide was reference geometry with no way to select it. The Eraser could remove one
and undo could take the measurement back, but the line the user drew could not be picked up or
deleted with Delete like everything else on the canvas — and because a guide is drawn *over* the
model, it looked more selectable than the geometry behind it. That read as a missing feature rather
than a deliberate limit.

- **`Selection` carries guides**, by index into `Document::guides()`, so Select picks one,
  Shift-click adds or removes it, and one Delete removes every selected guide as a single undo step.
  `SelectionIds` and `reconcileEntities` carry the indices through an edit the way drawn lines are
  carried; `deleteSelection` erases them from the back and drops them from the survivor remap,
  because the list shifts as it shortens.
- **Picking** uses the reach a drawn line has (8 px) and runs before the face test, since a guide is
  drawn over the model. It is exempt from the component scope for the same reason the Eraser's guide
  picking is: a guide belongs to no component.
- **The viewport draws picked and hovered guides again** on the overlay in the selection colour,
  extended the way the guide itself is — the line buffer gives every edge one colour, so a highlight
  cannot reach a guide there.
- **The Properties panel** counts guides in a selection, and for a single guide reads out its length
  and both endpoints, the same way it reads a drawn line.
- **Spanish** has `guide`/`guides` and the two sentences that changed (the Select prompt and the
  panel's idle hint).
- `tools_test::selectingAGuideDeletesIt` drives the whole thing: hover, click, click away,
  Shift-click, Delete, undo.

### Verification

- Build clean, `ctest` 8/8, including `language_test` (the new Spanish entries and the changed keys)
  and `tools_test`.

### Limits

- A box drag still catches face centres only, so guides cannot be box-selected.
- Move does not carry guides: it moves faces, edges, vertices, points and drawn lines, and guides are
  not in that list yet.
- Not seen on a display. The highlight is an overlay line about 2.4 px wide drawn over the guide's own
  dark line, which is the part most worth a look.

## Session 153 — a recovery copy, and the release path

Two of the four open items, both on the release list rather than in the geometry.

- **The auto-save keeps the version it overwrites.** `MainWindow::keepPreviousVersion` copies the
document to `<name>.bak` before a background write replaces it: one file, replaced on each tick, so
the last write is never the only copy. Manual saves do not do this — a backup beside every Save is
not what Save means, and the user chose the save. `ui_test` asserts the copy exists after the
auto-save and still holds the document as it was before the write.
- **The release job checks the tag against the project version.** `project(Workbench VERSION ...)`
names the artefacts, so a `v1.1.0` tag on a tree still at 1.0.0 would have published
`Workbench-1.0.0-win64.exe` under the wrong name and nobody would see it until they downloaded it.
The `release` job now checks out and fails before publishing when the two disagree.
- **`docs/RELEASING.md`**: what a release is (one annotated tag on `main`), what to run first, the
local packaging dry run, what the two jobs do, and the four known gaps — unsigned binaries, no
macOS build, no checksums, and an installer no run has ever installed on a clean machine. It is in
the install rules, so it ships with the tarball and the installer.

### Verification

- Build clean, `ctest` 8/8, with the new backup assertions in `ui_test`.
- The tag check was run against this tree: `v1.0.0` passes, `v1.1.0` is refused.
- `cpack` dry run in the build tree wrote `Workbench-1.0.0-Linux.tar.gz` holding `bin/workbench` and
the documents, so the install rules and the version stamping are exercised. The Windows half of
the packaging (`windeployqt`, NSIS) cannot run here.

### Limits

- The backup is never read back automatically: there is no recovery prompt, so getting the file
  back is the user renaming it. A restore-on-start prompt would need its own design.
- The `.bak` file appears beside a document that the user never asked to have a backup of. It is
  written only while auto-save is on.
- The release job itself has still never run: that needs a tag push.

### Not done in this session

- The two geometry items (a fillet-fillet blend; the push where a step's own wall meets the floor's
  corner) were read and probed, and their candidate entries rewritten with what the code does, but
  neither was changed. For the push, two experiments (both above, under candidate item 3) show that
  the guard is not the obstacle, and that relaxing it builds a closed, valid — but 0.21 m³ wrong —
  solid: the fix is vertex splitting between a welded corner and the face that pinned it. Both
  experiments were reverted; kernel and `kernel_test` carry no diff, and nothing in this session
  added a refusal or changed a kernel path.

## Session 152 — a move says the height it will land at

While a move ran, the status bar already said the distance dragged and the prompt, and the only
height feedback was *selection is N below the ground* — which describes where the selection stands
now, not where it is about to land. With the pointer on the grid and the selection a metre up,
nothing said the drop would stop at the ground until it stopped.

- **`MoveTool::landingLowestZ()`** answers the selection's lowest point at the current target, which
  is the same number the tool already uses to stop a Ctrl-less drag at the floor. No new state: it
  reads `selectionLowestZ_` and the live `target_`.
- **The status line** uses it while a move has a base, and replaces the resting-selection sentence for
  the length of the gesture so the two never appear together: `lands 50 cm above the ground`, or
  `lands 20 cm below the ground` once Ctrl allows it under the grid.
- **Spanish** has both sentences.

### Verification

- Build clean, `ctest` 8/8.
- `tools_test::moveFollowsThePointerInHeight` now requires the readout to start at the plate's own
  height, to drop with the drag without ever going under the ground while Ctrl is off, to sit
  exactly on the ground where the floor rule clamps the drag, and to go negative once Ctrl takes the
  move under it.

### Limits

- Not seen on a display: the sentence is one more fragment on a line that already carries the prompt
  and the inference label, so its length at a narrow window is unjudged.
- The number is the selection's lowest point, not its base or centre, because that is the number the
  floor rule uses. A selection that already sits below the grid therefore starts the readout negative
  rather than at zero.

## Session 151 — auto-save can be turned off

Session 150 shipped the interval list with nothing to stop it running: the user's list of intervals
had no Off, and closing the window was the only way out. A switch is the honest place for that, so
the interval is no longer asked to double as one.

- **General -> Saving** now has **Auto-save the document** above the interval. The interval row is a
  `QFormLayout` of its own, hidden while the switch is off (`setRowVisible`), so an off setting does
  not leave a dead number on the page.
- **`document/autoSaveEnabled`** (default true) joins `document/autoSaveMinutes`; the shell stops the
  timer when it is off, and `autoSave()` returns before touching the file, so a timeout that lands
  after the switch went off cannot write.
- **Spanish** has the switch, its tooltip, the row's `Every:` label and the interval's tooltip; the
  two strings the old label used are gone from the table.

### Verification

- Build clean, `ctest` 8/8. `ui_test`'s auto-save check runs on the default, which is on.

### Limits

- The dialog grows and shrinks when the box is toggled, because the hidden row's space is taken by
  the layout; not seen on a display.
- Turning auto-save off leaves whatever was last written marked as saved. Changes after that stay
  unsaved until a manual save, which is what the `*` in the title bar says.
- No test covers the switch itself: `ui_test` builds the window, not the Preferences dialog.

## Session 150 — a push past several walls, and auto-save

Two pieces of work: the next modelling gap on the list, and a request that came in while it ran.

### A push past more than one wall

Session 128 could pass one wall: meet its far edge, split the merged cap and step the pushed half.
It required exactly one wall to be in the way, so a floor with walls on several sides — a recess
floor, for instance — was refused. The construction is now split in two:

- **`throughWalls`** collects *every* wall standing on the pushed face's boundary that the push runs
  through, each with the fraction of the distance at which it collapses. One that folds is still a
  quad with two of the face's corners and two still ones, each still corner lying on a moving
  corner's path at the same fraction.
- **Several walls at one height are dissolved together** by `collapseThroughWalls`: the walls are
  dropped, each moving corner welds onto the corner it lands on, the corners with no landing travel
  with the push, and the whole model is rebuilt from the remapped loops. Everything that is not the
  pushed face, a dissolved wall or a face travelling along a whole edge is a configuration the
  collapse does not build, so it refuses rather than dragging a wall into a trapezoid — that guard
  is what keeps the adjoining-step case an honest refusal.
- **The rest of the push** is then taken again: through the next wall when one still stands in the
  way (so two walls of different heights are passed one after the other), and as an ordinary step on
  the surface the face has reached when none does.
- **One wall keeps the old path.** `extrudeFacePastSingleWall` is session 128's construction, called
  when exactly one wall is in the way. Its cap splice also settles geometry the new collapse must
  refuse (a step's own wall shares a corner with the strip beside it), so replacing it wholesale was
  a regression the tests caught.

### Auto-save

A timer in the shell writes a modified document to its own file. `document/autoSaveMinutes` holds the
interval, read at start and changed on the **General** page under a new **Saving** group: a
`Auto-save every:` list of 1, 3, 5 and 10 minutes, five by default (the user asked for a list rather
than the free number the first cut had). A stored interval the list no longer offers, or an older 0
from that first cut, starts on the default. Accepting Preferences restarts the timer at once. The save is deliberately not `saveDocument`: that asks for a path and puts a dialog up when a
write fails, and a background save must not take the canvas away. It writes straight to the file,
moves the saved revision, and reports `Auto-saved <name>` in the status bar. A document with no path
is left alone — there is nothing to write it to — and an unmodified one costs nothing.

### Verification

- Build clean, `ctest` 8/8.
- `kernel_test::testPushPastTheWallsAroundARecess` carves a 1 x 1 recess half a metre into a 4 x 4 x 1
  slab and pushes the floor up a metre: it rises to 1.5 past the four half-metre walls, the slab is
  closed and valid, the volume grows by exactly 1.0 m3, four sides stand on the slab and its top is
  one face again.
- `kernel_test::testPushPastTwoWallsAtOnce` builds two steps either side of a strip and requires the
  push to be refused with `NeighbourWouldFold` and the volume unchanged — the guard's case.
- `testPushPastAStep` (session 128's) still passes unchanged, which is what showed the single-wall
  path had to stay.
- `ui_test` invokes the auto-save slot on a modified document and reads the file back: it carries the
  label that was on the canvas.

### Limits

- The floor between two raised steps is still refused (see the list above): its corners meet the
  steps' perpendicular walls at a point, and the collapse refuses rather than build a split there.
- Two walls passed at *different* heights go through the nearest, then the next, then a step. When
  the walls are at the same height they fold together; when their fractions differ by less than 1e-9
  they are treated as one group.
- Auto-save writes the open document, not a separate recovery copy, so it cannot offer an older
  version than the last one written. Undo history is not in the file, so a crash still costs the
  history since the last save even when the geometry survives.
- The auto-save timer is not covered by a test itself: `ui_test` calls the slot the timer fires. A
  test of the interval would have to wait or fake the clock.
- Nothing was seen on a display this session.

## Session 149 — the bar translucency is a preference

Session 148's two alphas were constants, so every user got the same amount. The user asked for it to
be settable, and for it to be tunable on the spot rather than by a rebuild.

- **One number for both bars.** `display/chromeTranslucency` in `QSettings`, a percentage of
  transparency between 0 (solid) and 100, shipped at 20 (session 148's command bar). `MainWindow::
  chromeTranslucency_` holds it and `applyChromeTranslucency()` hands it to both surfaces: the
  command bar, whose background is in the application stylesheet, and the tool palette, which paints
  its own card. `applyAppStyle` now takes the percentage and builds the `rgba()` itself, so there is
  no alpha written twice.
- **The control** is on the Display page under a new **Interface** group: *Bar translucency:* with a
  `%` suffix, 0-80 in steps of 5, a tooltip that says what it does, and Restore Defaults putting 20
  back. Accepting Preferences applies it immediately (the application stylesheet is re-set and the
  palette repainted) as well as saving it.
- **The tool palette** gained `setSurfaceTranslucency(int)`; its fill alpha is derived from the same
  formula as the bar's, so 0 is a solid card and 20 lets the grid show as session 148 did. Its 1 px
  border went back to an opaque pen: an outline that fades with the surface stops marking the edge it
  exists to mark.
- **Spanish**: *Interfaz*, *Transparencia de las barras:* and the tooltip are in the table;
  `docs/USER_GUIDE.md` describes the control.

### Verification

- Build clean, `ctest` 8/8 (`ui_test` constructs the window, so the preference load and the first
  `applyAppStyle` run in the suite rather than only at start).
- `QT_QPA_PLATFORM=offscreen ./build/workbench` starts silently, so the generated `rgba()` rule
  parses.

### Limits

- Not seen on a display: no frame was taken, and whether 0-80 is the right range is a judgement the
  slider's numbers cannot make.
- The translucency is applied to the toolbar by re-setting the whole application stylesheet, which
  repolishes every widget in the window. It happens once when Preferences is accepted, so the cost
  is not felt, but it is not a targeted restyle.
- The palette's look over the GL canvas is still untested in the suite: `ui_test` never shows the
  window, so Qt's compositing of a translucent child over `QOpenGLWidget` is unverified here.

## Session 148 — two bars are slightly translucent

Asked for the bar under the menu bar (save, save as, undo, redo, zoom extents) and the floating tool
palette to be "a bit translucid". Both were flat opaque white.

- **The command bar.** Its `QToolBar` rule in `AppStyle` is `rgba(255, 255, 255, 204)`, about four
  fifths opaque, so a little of the window's `#eef1f6` shows through. The menu bar, status bar,
  bottom strip and buttons keep their opaque backgrounds.
- **The tool palette.** `ToolPalette::paintEvent` filled its rounded card with `QColor(252, 253,
  255)`; that is now alpha 216, about 85%, with the 1 px border at alpha 170 so the edge does not
  read heavier than the surface it outlines. `WA_TranslucentBackground` was already set, so the
  card blends with the GL canvas behind it instead of being forced opaque.

### Verification

- Build clean, `ctest` 8/8.
- `QT_QPA_PLATFORM=offscreen ./build/workbench` starts and prints nothing: Qt would emit
  "Could not parse stylesheet" for a bad `rgba()` value, so the new rule is accepted.

### Limits

- **Not seen on a display** (the user checks the visuals). Whether 216 is the right amount of see-
  through is a judgement for a frame, not for the source.
- The command bar sits above the viewport over the window's uniform `#eef1f6`, so its translucency
  is only a few levels of tint rather than a view of anything; the palette is the one where the grid
  actually shows through.
- Nothing renders the palette: `ui_test` builds the window and never shows it, so the compositing of
  a translucent child over `QOpenGLWidget` is unverified here. If the card turns out solid or black
  on the user's machine, that composition is the place to look.
- The Windows package was built, installed and used successfully by the user (confirmed this
  session); these two alpha values were not re-checked there.

## Session 147 — a label is rewritten in place

Editing a label went through `QInputDialog::getText` — a modal window with its own fonts, over the
canvas, for one line of text. The field the label was typed into was already there and already
styled, so it now serves both: `beginTextEditor(int index = -1)` opens it for a new label as before,
and with an index it opens **over** the label, carrying its text and with the text selected, so a
double-click rewrites a label where it stands.

- **`editingText_`** holds the label being rewritten, or -1 for a new one. `commitTextEditor` then
  calls `Document::setText` instead of `TextTool::setText`, so the rewrite is one undo step and the
  label keeps its leader and its place; empty text leaves the label alone rather than deleting it.
- **Both ways in** use it: the double-click on the canvas, and *Edit Label…* in the right-click menu,
  which used the same dialog.
- **The keyboard.** The field already emits `textEntryChanged`, so the tool keys stand down while a
  label is being rewritten — the same rule as when it is typed.

### Verification

- Build clean, `ctest` 8/8.
- `ui_test` places a label, deletes it and undoes, then double-clicks it through the real viewport:
  the field is shown, carries the label's text, and Enter with new text rewrites the label and
  closes the field.

### Limits

- The field's box is centred on the label's model point, while the drawn label offsets its text to
  the right of that point, so the field sits slightly left of the text it is replacing.
- Editing from the right-click menu leaves the label unselected until it is clicked; nothing picks
  it as a side effect of the edit.
- No screenshots (the user's instruction), so the field's look over a label is unjudged.

## Session 146 — a label can be picked and deleted

A label had no selection at all. The eraser and the right-click menu could reach one, but the Select
tool could not, so Delete did nothing to a label and nothing showed which one was chosen.

- **Selection.** `Selection` gained `texts`, indices into `Document::texts()`, counted by `empty()`
  and `clear()`. `SelectTool::selectText(index, additive)` sets, replaces or toggles one, and the
  geometry click now only treats an identical pick as "no change" when no label is selected —
  otherwise clicking the same face as last time would leave the label selected and report nothing.
- **Picking.** The viewport hit-tests labels before the model. `textLabelAt` already found the text
  box and now also finds the leader within 6 px of the line, so either end of an annotation picks
  it; the Select click tries that first and falls through to geometry.
- **Deleting.** `Document::deleteSelection` erases selected labels from the back, like points and
  drawn lines, inside the same undo step as any geometry deleted with them, then clears the label
  selection because the ordinals shifted under it.
- **Feedback.** A selected label draws a blue rounded ring around its box. It has no shaded face to
  tint, so the box is the only thing that can say it is picked.

### Verification

- Build clean, `ctest` 8/8. The `Selection{…}` initialisers in `tools_test` and `tools.cpp` gained
  the empty `texts` argument, so the build stays free of `-Wmissing-field-initializers`.
- `tools_test::labelsSelectAndDelete` selects a label, re-selects it (no change), shift-toggles it
  off, deletes it and undoes the delete.
- `ui_test` places a label through the real viewport, switches to Select, clicks the label's leader
  end, checks the selection holds it, deletes through `Viewport::deleteSelection` and undoes it.

### Limits

- Only the click path prefers a label: a box drag still selects the faces behind labels.
- `textLabelAt` measures the text box with `QFont()` while the painter uses the widget's font, so on
  a display with another default font the clickable box can sit a few pixels off the drawn one. The
  leader test — the easier target — does not depend on fonts.
- No screenshots, so the selection ring's weight and colour are unjudged.

## Session 145 — the installer gets a permanent download

The user's Windows and Linux runs both passed, installer job included, and asked where the
installer was: "I do not see a installer to download". Nothing was broken — the artifact was on the
run's own page, and `if-no-files-found: error` means the job could not have passed without it. The
gap was placement: a run artifact expires and is not the Releases page anyone looks at.

- **The installer job now runs for tags.** Its `if` gained `startsWith(github.ref,
  'refs/tags/v')`, so a version tag builds the installer rather than failing on the missing
  artifact.
- **A new `release` job** (`needs: installer`, `contents: write`) downloads `workbench-windows` and
  runs `gh release create "$GITHUB_REF_NAME" dist/* --generate-notes`, publishing the installer and
  the portable ZIP under the tag's name. `gh` is on the runner already, so no publishing action was
  added.
- **Docs name both routes**: `docs/WINDOWS.md` says the artifact lives on the run's Summary tab
  under *Artifacts* and expires, and gives the `git tag` / `git push origin` pair for a release;
  the README points at Releases.

### Verification

- `.github/workflows/ci.yml` parses; its four jobs are `linux`, `windows`, `installer`, `release`,
  the installer's condition now carries the tag clause, and the release job has `contents: write`.
- `ctest` 8/8, unchanged — no C++ or CMake file was touched.

### Limits

- **The tag path has never run.** The first `v*` tag is the real test of the release job: whether
  `gh` accepts the tag name as a release name, and whether `download-artifact` finds the installer's
  upload in the same run.
- The tag and the packaged version are independent: `CMakeLists.txt` stays at 1.0.0 unless it is
  changed, so a mismatched tag publishes a file with the old version in its name.
- There is still no code signing, so SmartScreen warns on the downloaded installer.

## Session 144 — the Text tool stops holding the keyboard, and a dotted leader

### The tool keys

`MainWindow::activateTool` removed every single-key tool shortcut whenever the Text tool was
selected, on the reasoning that a label can contain any letter. The reasoning was right for the
label *box* and wrong for the tool: with Text running, no key switched tools, so it could only be
left with the mouse (the user hit this immediately).

- `Viewport` now emits `textEntryChanged(bool)` — true in `beginTextEditor`, false in
  `commitTextEditor`, which every close goes through (Enter, Escape, focus loss, a tool change).
- `MainWindow` connects it to a free function, `setToolShortcutsSuspended(actions, bool)`, which is
  the same take-and-give-back the old loop did, moved out of `activateTool`. `activateTool` now only
  restores the keys when switching away from Text.
- `Viewport::setTool` commits an open label box when the tool changes to something else, so the box
  cannot outlive its tool. Changing tools is not a cancel: what was typed is placed.

### The leader is dotted

The leader drawn after the label is placed used a solid pen. It is now `Qt::DotLine` with a 1.5/2.5
dash pattern, matching the guide the two clicks draw while placing — an annotation, not an edge.

### Verification

- Build clean, `ctest` 8/8.
- `ui_test` gains a check for the keyboard bug: it finds the palette's Text and Select actions,
  records Select's key, triggers Text, and requires Select's key to be unchanged. It also requires
  Select to have a key at all, so the check cannot pass by both being empty.
- `tools_test` is untouched by this; the label's leader and its two clicks are still covered.

### Limits

- The suspension is per action and restored from the `wbShortcut` property, so a key the user
  rebinds while a label box is open would be lost until the box closes; no UI does that mid-box.
- The dotted pen has not been seen on a display (the user's no-screenshot instruction stands); the
  dash pattern is chosen to match the dashed guide, not measured against it.

## Session 143 — text is placed with two clicks, not a drag

Session 142's leader worked, but the gesture around it was wrong: press, drag and release tied the
label to a single sweep, and a drag is a poor way to aim a second point. The user asked for two
clicks — one for the point being labelled, one for where the text sits — which is also what every
other two-point tool in the program does.

- **The tool.** `TextTool::click` now takes both clicks: the first sets the anchor, the second sets
  the line's far end and `hasLine`. A second click back on the anchor makes an ordinary label, the
  same as typing into the measurements box after one click. `dragTo` and `endDrag` are gone, so
  there is no half-set state a drag could leave behind.
- **The viewport.** `textDragging_` became `textAwaitingEditor_`: the press that completes the
  second click sets it, and the release opens the box — opening on the press would have put a
  focused `QLineEdit` under a button that was still down. The box still lands on the projected
  line end.
- **The preview.** Between the clicks the dashed line and its orange end marker follow the cursor
  through the snapped point, so the second click lands on a line already drawn; after it, they stay
  on the end that was chosen.
- **The prompt.** "Text: click where the label goes" replaces "drag to place the label", with its
  Spanish line.

### Verification

- Build clean, `ctest` 8/8.
- `tools_test::textTakesAPointAndALine` drives the two clicks through `TextTool` and still requires
  the leader, its start and a plain label for a repeated click.
- `ui_test` clicks twice at (400, 300) and (520, 340) through the real viewport, checks that the
  first click opens no box, and that the second opens one within 24 px of the second click and away
  from the first, which places the label and keeps its leader.

### Limits

- A text click still decides on release, so a press that is dragged before it comes up is a click at
  the release point; nothing distinguishes a wobbly click from a deliberate one.
- Nothing was checked on a real display (the user's instruction stands), so the preview line's
  feel between clicks is unverified.

## Session 142 — a label keeps its leader line

The text tool drew a line while the drag was in progress and threw it away on release: the label
stored one point, so the text always sat on the geometry, and the line the user drew was decoration
for the length of the gesture. A label dragged away from its point now keeps that line.

- **The model.** `TextLabel` keeps `anchor` (the point being described) beside `position` (where the
  text sits), with `hasLeader` set when the two differ. `leaderStart()` answers both cases, so the
  drawing code needs no branch of its own for "no line".
- **Placing.** `Document::addText(anchor, position, text)` is the new overload; `TextTool::setText`
  calls it when the drag drew a line and the old one-point call otherwise. Coincident points make an
  ordinary label, which is what a click without a drag already produced.
- **Drawing.** The label pass projects the anchor too and draws the leader under the box, with the
  dot at the anchor rather than at the text: the line now reads as an annotation pointing at a
  corner instead of a box floating near it. A label with no leader still draws the dot on itself.
- **Moving.** `moveText` sets the text's point and leaves the anchor alone, so dragging a label drags
  the text and stretches its line, which is the point of having one.
- **The file.** Format version 6 writes a text entry as the text's point, then the leader's start,
  then the text. A label with no leader repeats its own position, so there is no flag to keep in
  step and a label whose text begins with a number cannot be misread. Version 5 files still load
  through the old one-point path.

### Verification

- Build clean, `ctest` 8/8.
- `tools_test::textTakesAPointAndALine` now requires the leader and its start, and requires no leader
  for the click-without-drag label.
- `io_test` saves a second label with a leader and checks the line, its start and the text's own
  point all survive the round trip; `ui_test` checks the label driven through the viewport keeps its
  leader after Enter.

### Limits

- The leader is a screen-space line drawn in the label pass, so it is not depth-tested against the
  model: behind a solid face the text and its line still show, as labels always have.
- Only the text's point is a hit target for the eraser and the right-click menu; clicking the line
  itself does nothing.
- Nothing on a real display was checked, per the user's instruction not to take screenshots.

## Session 141 — the text gesture, driven rather than assumed

The text tool's flow — press to place the point, drag to draw the line, release to get the box at
its end — went in during session 139, but only `tools_test` covered it, and that never touches the
viewport's mouse handling. So whether the box actually appeared, and where, was unverified: it read
correct, and nothing checked it.

`ui_test` now drives the gesture through the real `Viewport`: it resizes the widget, selects the
Text tool, sends a press at (400, 300), a move to (520, 340), and a release there, then checks that
- a `QLineEdit` named `textEditor` was created and shown;
- its centre is within 24 px of the release point, which is where the projection of the line's end
  puts it, and more than 24 px from the press point;
- typing and pressing Enter places exactly one label, carrying that text, and hides the box.

### The bug it found

`commitTextEditor` guarded on `textEditor_->isVisible()`. Visibility needs the whole window mapped,
so in a hidden window — and, in the real app, in a minimised one — the text that had just been typed
was dropped on the floor: Enter hid nothing, placed nothing, and left the box open. The guard is now
`isHidden()`, which asks what it meant to ask: the box is open unless it was explicitly hidden.

### Verification

- Build clean, `./build/ui_test` all checks passed, `ctest` 8/8.
- The three line-position checks passed *before* the guard change, so the gesture itself was already
  wiring correctly; only the commit failed, which is what isolated the guard as the fault.

### Limits

- The window is never shown, so nothing here proves the box paints over the GL surface, or that it
  takes the keyboard on a real X or Windows session. That is the user's visual check.
- `ninja` printed "premature end of file; recovering" once while rebuilding, after an earlier build
  was interrupted; the build itself succeeded. If it recurs, `.ninja_log` is stale, not the sources.

## Session 140 — CI builds the Windows installer

`cpack` cannot be reasoned into producing a Windows installer from Linux: `windeployqt` refuses to
deploy when it is not on a Windows host (CMakeLists.txt passes `NO_UNSUPPORTED_PLATFORM_ERROR`, so a
cross-build configures and quietly skips deployment). So an installer needs a Windows machine with
Qt, MSVC and NSIS, and until now nothing in the workflow produced one — the `windows` job builds
Debug, tests, and uploads nothing.

`.github/workflows/ci.yml` gains an `installer` job that runs on `windows-2022`:

- the same setup as the test job — MSVC through `ilammy/msvc-dev-cmd`, Qt 6.8.0 `msvc2022_64`,
  GLM 1.0.1 cloned — but configured `-DCMAKE_BUILD_TYPE=Release` into `build-release`;
- NSIS through chocolatey, with `C:\Program Files (x86)\NSIS\Bin` appended to `GITHUB_PATH` so
  `makensis` is found;
- `cpack` run *inside* `build-release`, because CPack writes its packages beside itself rather than
  into the build directory it packages;
- `actions/upload-artifact@v4` with `if-no-files-found: error`.

The last point is the load-bearing one. Without a usable `makensis`, CPack does not fail: it skips
the NSIS generator, writes the ZIP alone, and exits zero. A job that only ran `cpack` would look
green while shipping no installer, so the upload is what makes the absence loud. The artifact is
named `workbench-windows` and holds both files — Actions zips every upload, so the download is a ZIP
containing the installer and the portable ZIP.

The job runs on a push to `main` and on `workflow_dispatch`; it is not a check, so pull requests and
side branches do not pay for a second Release build of the whole program.

### Verification

- The workflow file parses as YAML, and the new job's steps were read against the existing `windows`
  job for the same environment assumptions (Ninja after `msvc-dev-cmd`, Qt found through
  `install-qt-action`'s exported `CMAKE_PREFIX_PATH`, GLM passed as `-DGLM_INCLUDE_DIR`).
- Nothing else changed: no C++ or CMake edit, so the eight tests are unaffected.

### Limits

- **The job has never run.** Its first execution on `windows-2022` is the real test of the NSIS
  path, the `GITHUB_PATH` append and whether `cpack` finds the deployment script. Read the log of
  the `Package` step first if the artifact is missing.
- The installer itself remains unproved: the NSIS block, the shortcut syntax and the staged layout
  (plugins under `bin/`) were written from Qt's and CPack's documentation in session 129 and have
  still not been exercised on Windows.
- The executable is unsigned, so downloading it prompts SmartScreen.

## Session 139 — the arc's third point, and text that takes a line

### The arc shows what it is drawn through

The arc preview was a curve and nothing else. Now, once the start and end are in:

- the **third point** gets a handle of its own, in orange, sized like the other tool handles;
- the **chord** between the start and end is drawn as a dotted guide in the reference-line violet, so
  the bulge reads as a distance off that chord rather than as an arbitrary curve.

`ArcTool` gained `hasBulgeCursor()`/`bulgeCursor()`, which is the cursor point it already tracked for
the preview — no new state in the tool, only a way for the viewport to show it.

### Text takes a point and then a line

`TextTool` kept one point; it now keeps two, and the label is written at the end of the second.

- **The gesture**: the press places the point being labelled and starts the line; the drag draws it;
  the release ends the line and opens a `QLineEdit` over the viewport at the line's end, with the
  keyboard in it. Enter places the label, Escape does too (as asked), and losing focus places it;
  empty text places nothing.
- **The line**: drawn dotted while it is being made, with the anchor in the usual green and its end
  in orange. While the line is pending the status bar asks for the drag; once the box is up it asks
  for the text.
- **A click with no drag** keeps the old behaviour: the label sits on the point itself, so the
  measurements box still works for anyone who types the text instead of dragging.
- The label is stored at the line's end. The file format still carries a position and a string, so
  the line is a placement gesture, not a stored leader — the text renders screen-facing from that
  point as before.

`TextTool` gained `dragTo`, `endDrag`, `labelPosition` and `clearPending`; the viewport gained the
editor, an `eventFilter` for Escape and focus loss, and the drag handling in press/move/release.
New `tools_test::textTakesAPointAndALine` covers both the line and the click-without-drag case; the
Spanish table has the new prompt and the tooltip.

### Verification

```
cmake --build build        -> succeeds, no warnings
./build/tools_test         -> all checks passed
./build/ui_test            -> all checks passed
ctest --output-on-failure  -> 8/8 passed
```

### Limits

- Not seen on a screen: the handles, the dashed chord and the box's placement are pinned by code and
  by the tool test, not by a frame (the user checks the visuals).
- The text box is a plain `QLineEdit`: it says nothing about where the label will sit beyond being
  placed there, and it has no size or font preview.
- The label has no direction in the format, so a line drawn at an angle still yields screen-facing
  text; storing a leader or a rotation would be a format change.
- Escape placing the text is the user's choice of behaviour, not the usual cancel; `cancelTool`
  (right-click) still abandons the gesture.

## Session 138 — the tool palette takes Lucide too

The command bar was one icon family and the palette was another: fifteen glyphs
hand-drawn in `toolIcon` against Lucide on the bar. The palette now uses Lucide's outlines, so the two
bars match and the hand-drawn geometry is gone.

- **`ui/LucideIcons`** gained fifteen glyphs: `mouse-pointer-2`, `eraser`, `slash`, `square`,
  `circle`, `spline`, `hexagon`, `arrow-up-from-line`, `move`, `rotate-cw`, `scaling`, `ruler`,
  `copy`, `corner-down-right`, `type`. Four of those Lucide draws with SVG primitives rather than a
  path (a rect, a circle, a polyline and two lines), so their equivalent path data was written out
  from the same geometry and says so at the definition.
- **The mapping** is the part to argue with: Select is the pointer, Line is `slash`, Push/Pull is an
  arrow leaving a line (the extrusion idea), Offset is `copy` (a square offset from another), Fillet
  is `corner-down-right` (a rounded corner), Text is `type`. Everything else is the obvious icon.
- **`toolIcon`** is now a `ToolKind` → glyph switch and a single `drawPath`: the 140 lines of
  hand-built geometry and the now-unused `QFont` and `QPolygonF` includes are gone. Pen, size and
  the 2x pixmap are the same as the command bar's, so a stroke is a stroke on both bars.

### Verification

```
cmake --build build        -> succeeds, no warnings
./build/ui_test            -> all checks passed
ctest --output-on-failure  -> 8/8 passed
```

### Limits

- Not looked at: the user checks the visuals, so the mapping is judged from the icon names, not from
  a frame. `slash` for Line and `arrow-up-from-line` for Push/Pull are the two most likely to want a
  different glyph.
- The palette draws icons at 22 px, so Lucide's 2-unit stroke on a 24 grid lands at about 1.8 px
  there and 1.7 px in the command bar — slightly lighter than the hand-drawn 1.7 px strokes were on
  solid shapes.
- Nothing tests the icons; `ui_test` checks the command bar's only.

## Session 137 — a test that builds the window

Session 135's crash reached a user because nothing in the suite ever built `MainWindow`. There is
now a `ui_test`:

- **`tests/ui_test.cpp`** starts a `QApplication` under `QT_QPA_PLATFORM=offscreen`, points
  `QSettings` at a `QTemporaryDir` so the machine's real preferences are untouched, and constructs
  the window. Building it is the check: the preference load raises a status message, and that is the
  path that crashed.
- It then asserts the pieces: a viewport, a status bar, the `mainToolBar` with exactly five
  commands (save, save as, undo, redo, zoom extents), and an icon on each of them.
- Finally it writes an empty document with `wb::saveDocumentFile` and opens it through
  `MainWindow::openProject` — the path the crash was first reported against — and checks the
  document that arrives.
- **CMake**: the target is `WORKBENCH_SOURCES` minus `src/main.cpp`, so it links the real window,
  viewport, panels and tool palette rather than a stand-in. It carries the same warning flags, the
  version define and the Qt/GLM libraries as the program.

`ctest` is eight checks now; `AGENTS.md` and `docs/WINDOWS.md` say so, and the Windows job picks the
new test up automatically because it only excludes `render_smoke`.

### Verification

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -> configures
cmake --build build        -> succeeds, no warnings
./build/ui_test            -> all checks passed
ctest --output-on-failure  -> 8/8 passed
```

### Limits

- The window is built, never shown, so no GL context exists: nothing about rendering, hovering or
  the tool palette's layout is covered, and a fault that only appears once the window maps would
  still get through.
- It does not prove it would have caught session 135's crash — that would mean putting the fault
  back to watch it fail.
- `ui_test` has not run on Windows yet; the offscreen platform there is raster-only, which this test
  does not need, but the next CI run is the first evidence.

## Session 136 — the arc's typed apex was not a vertex

With the Windows job finally compiling (Ninja), one check failed there:

```
tools_test: FAIL - the typed bulge puts the arc peak one metre off the chord
```

### Cause

`sampleArc` spaced its points evenly over the sweep, `ceil(|sweep| / 2pi * 24)` of them. For half
a circle that value sits on 12.0, and which side of 12 the rounding lands on is compiler noise. At
13 samples there is no point at 90 degrees: the nearest are 14 degrees away, so the arc misses the
"one metre" apex by about 3 cm of height and 24 cm sideways. Reproduced on Linux by raising the
density to 25 — the same check fails with the same sentence.

### Fix

The bulge point is now inserted into the chain as a sample of its own: its angle becomes a fraction
of the sweep, that fraction is sorted in with the even ones and near-duplicates are dropped within
1e-9, so the arc passes through the exact point that was clicked or typed whatever the spacing does.

`bulgePoint` had the same fragility one layer up: it picks the side of the chord from the sign of
`dot(cursor - middle, perpendicular)`, which is zero when the cursor is on the chord, so a rounded
zero decided the direction. It now flips only when the cursor is more than `kWeldTolerance` to that
side.

New `tools_test::theArcPassesThroughItsBulgePoint` clicks an off-centre bulge (0.6, 0.7 off a chord
from -1 to 1, where no even sample count lands by luck) and requires a vertex exactly there.

### The Save As icon

Reported as looking a size smaller than Save. It was: the floppy was drawn at 0.78 to make room for
the pencil. It is now Save's own glyph at full size, nudged half a unit up and left, with the pencil
over the corner it has not covered.

### Verification

```
cmake --build build        -> succeeds, no warnings
ctest --output-on-failure  -> 7/7 passed
./build/tools_test         -> all checks passed
```

Then the Windows condition was forced on Linux: raising the sample density to 25 (13 samples for a
half circle) used to fail the apex check and now passes, with and without the new test.

### Limits

- The Windows failure was reproduced by forcing the odd sample count, not by running MSVC; the next
  Windows job is the proof. The message and the mechanism match, which is as close as this machine
  gets.
- The `bulgePoint` dead band is preventative: the reported failure is explained by the spacing
  alone.
- The icons were not looked at this session (the user checks visuals); the build is the only check.

## Session 135 — the window crashed on every start

Reported: the program crashes when opening a project, old or new. It was not the project: every
launch segfaulted (exit 139) before a file was read, with or without one on the command line.

### Cause

The status-bar refusals from session 134 are written into `alertLabel_`, which was created near the
**end** of the `MainWindow` constructor. `loadPreferences()` runs earlier and sets the X-ray,
reference-lines and cursor-dot actions; their `toggled` handlers report the new state through
`showStatusMessage`, which hid and showed that label. gdb:

```
QWidget::hide()
MainWindow::showStatusMessage (MainWindow.cpp:1503)  <- alertLabel_ null
MainWindow::createMenus()::<lambda(bool)> (MainWindow.cpp:602)
QAction::setChecked(bool)
MainWindow::loadPreferences (MainWindow.cpp:651)
MainWindow::MainWindow (MainWindow.cpp:360)
main (main.cpp:74)
```

Before session 134 the same handlers called `statusBar()->showMessage`, which creates the bar lazily
and needed nothing else, so the ordering had never mattered.

### Fix

The status bar, `modeLabel_` and `alertLabel_` are now built at the very start of the constructor,
before the actions and the preference load, so a message raised while the window is still being
built has somewhere to go. No null check in `showStatusMessage`: the label is part of the window's
fixed furniture, and moving it to where that is true is the fix rather than a guard that would hide
the same mistake next time.

### Verification

```
cmake --build build        -> succeeds, no warnings
ctest --output-on-failure  -> 7/7 passed
./build/workbench build/probe/live.wb  -> window up, project loaded (8 faces, 18 edges,
                                          12 vertices, 4000 x 4000 x 3000 mm)
./build/workbench projects/1.wb        -> no crash; the version 3 file is refused as before
```

### Limits

- The crash was reproduced and fixed on this machine only, at the startup path that calls
  `openProject`. Opening from the start window's cards or the File menu goes through the same
  function, but neither was clicked (pointer input still does not reach the window here).
- **No test builds the window.** `ctest` links the kernel, tools, io, units, language, camera and a
  `Viewport`, so a constructor ordering fault like this one reaches a user before it reaches CI. A
  headless `MainWindow` construction test would have caught it.
- A saved display toggle still announces itself ("X-ray on") for two seconds at startup, because
  loading the preferences sets the action. That is older than this fix and was left alone; it is
  the reason the handlers fire during construction at all.

## Session 134 — Lucide on the bar, and refusals that show

Two asked-for changes.

### The bar's icons are Lucide's

`ui/LucideIcons` holds the `d` data of five icons copied from lucide-static 0.469.0 — `save`,
`pencil`, `undo-2`, `redo-2`, `scan` — and a small reader (M/L/H/V/C/S/Q/T/A/Z, absolute and
relative) that turns each into a `QPainterPath` in Lucide's 24 x 24 space. Arcs are sampled as short
segments rather than fitted with cubics; at 20-24 logical px that is indistinguishable. Save As is
`save` at 0.78 with `pencil` at 0.55 in the corner it frees, drawn over a white stroke first so the
pencil stays legible where the two cross. `commandIcon` in `MainWindow` is now only pen and path:
2-wide, round caps, no fill. Zoom Extents uses `scan`, which is the same corner-bracket idea the
hand-drawn glyph had, so the bar is one icon family.

No Qt SVG module, no resource bundle: the data is in the source and the path reader is
dependency-free, so the install still needs nothing beside the binary. The ISC licence text that
Lucide requires is at the top of `LucideIcons.cpp` and linked from the user guide.

### A refusal is printed in red

Reported: a refused action says why at the bottom left, but in the same grey as every other
message, so it is easy to miss. Now:

- `wb::Prompt` carries `alert`, set by the push/pull and fillet refusal prompts (the two tools that
  report a refusal through their prompt).
- `Viewport::toolStatusChanged(status, alert)` carries it to the shell; typed-input failures
  (`submitMeasurement`) are alerts too, as are the shell's own "nothing to group/ungroup/delete"
  answers.
- `MainWindow::showStatusMessage(text, ms, alert)` writes ordinary messages as before and an alert
  into a `QLabel` of its own at the left of the status bar, in `#c62828` and 600 weight. It cannot
  go through `showMessage`: the bar paints that text in its own foreground colour, and recolouring
  the bar would recolour the face count beside it. A generation counter stops an older timeout from
  hiding a newer message.

A refusal now stays until the next ordinary status replaces it (a tool's reason persists while the
reason holds), and it no longer disappears on the old four-second timer.

### Verification

```
cmake --build build        -> succeeds, no warnings
ctest --output-on-failure  -> 7/7 passed
```

A throwaway target (added to `CMakeLists.txt`, run, then removed) built a `MainWindow`, typed into
the measurements box, fired `onMeasurementsEntered` and grabbed the window: the bar shows the five
Lucide glyphs at 4x, and *No drawing tool is active.* is red and bold at the bottom left while the
face count on the right stays grey. `docs/USER_GUIDE.md` says refusals are red and names Lucide.

### Limits

- Not clicked or typed through by hand: this box gives no focus to the Xwayland window (keystrokes
  sent with `xdotool` went to another window entirely), so the refusal was produced by calling the
  slot that a typed Enter calls, not by an Enter.
- `alert` is set only on the fillet and push/pull prompts. The other tools have no refusal state to
  report; if one grows a refusal, its prompt needs the flag as well.
- The red is one colour for every refusal; nothing distinguishes "cannot, ever" from "not like
  that, yet".
- No test covers the icons or the alert label: the path reader is exercised only by looking at the
  rendered bar, and `render_smoke` renders a `Viewport`, not the window.

## Session 133 — the Windows job stops asking CMake to find Visual Studio

The first Windows run failed at the Configure step, not in the code:

```
Run cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DGLM_INCLUDE_DIR=...
CMake Error at CMakeLists.txt:2 (project):
  Generator
    Visual Studio 17 2022
  could not find any instance of Visual Studio.
```

That is CMake's own VS instance discovery failing on the hosted image — the generator is the only
thing in the job that needs a VS installation to be found, and nothing in the project does. It also
is not the recipe `docs/WINDOWS.md` recommends first.

- **`runs-on: windows-2022`** instead of `windows-latest`, so the job is not carried onto a newer
  image mid-way.
- **`ilammy/msvc-dev-cmd@v1`** puts `cl`, `link` and the SDK on `PATH` the way a developer prompt
  does, and `-G Ninja` follows, so CMake never searches for Visual Studio. Build and test steps
  lost `--config Debug` / `-C Debug` because Ninja is single-config; `-DCMAKE_BUILD_TYPE=Debug`
  replaces them.

The test step is otherwise unchanged: `ctest -E render_smoke`, since a runner has no GL 3.3 context
(docs/WINDOWS.md item 5).

### Verification

```
python3 -c "yaml.safe_load(open('.github/workflows/ci.yml'))" -> parses
```

A local configure with Ninja and GCC still succeeds; `cmake --build build` and `ctest` were run at
the end of session 132 and nothing in `src/` changed here.

### Limits

- **Not run on Windows.** The fix is read from the error above and from the actions' documentation;
  the next push is the first Ninja build of this project on MSVC, and the first run of the UTF-8 and
  accented-path changes.
- `ilammy/msvc-dev-cmd` itself uses `vswhere` to find the installation. If the image genuinely has
  no VS instance, this step fails instead of the generator, with a clearer message and one place to
  look. The image is documented to carry VS 2022, which is the premise of the change.

## Session 132 — a command bar under the menu bar

Asked for another bar below the menu bar with the save, save-as, undo and redo icons on it.
`MainWindow::createMainToolBar` now adds a real `QToolBar` between the menu bar and the viewport:
Save, Save As | Undo, Redo | Zoom Extents, icons only. New and Open were on it first and were taken
off again at the user's request; they stay in the File menu, and their icon code went with them.

- **The menu actions are reused, not duplicated.** The bar adds `saveAct_`, `undoAct_` and the
  rest, so a shortcut, a tooltip, a status tip and the enabled state are one fact rather than two.
  Undo and Redo grey out through `refreshStatus` exactly as in the Edit menu.
- **Save As became an action of its own** (`saveAsAct_`, built in `createActions` with
  `QKeySequence::SaveAs`). It was a menu-only entry before, and an action that exists only as a
  return value of `addAction` cannot be put on a bar as well.
- **The icons are drawn in code** (`commandIcon`), the same way `toolIcon` and `panelIcon` are: 24
  logical pixels on a 2x pixmap, ink `#343a46`, no resource bundle. Save is a floppy, Save As that
  floppy with a pencil at its lower corner, Undo and Redo a curved arrow (the second mirrored), Zoom
  Extents four corner brackets.
- **Styling** in `AppStyle` follows the menus: white bar, a hairline under it, `#dce6f5` hover,
  `#cfdcef` pressed, and a 1 px separator with a 6 px margin.
- **Spanish**: two new strings, "Main" (the bar's title, which Qt shows in the toolbar context menu)
  and "Save the document under a new name."; "Save &As…" and the rest were already in the table.
  `docs/USER_GUIDE.md` gained a *The command bar* section before *Tools*.

### Verification

```
cmake --build build        -> succeeds, no warnings
ctest --output-on-failure  -> 7/7 passed
DISPLAY=:1 ./build/workbench build/probe/live.wb -> window grabbed with grim
```

The window at 761 x 520 was looked at (and the bar again at 3x): one row under the menu bar, Save
and Save As, a separator, Undo and Redo pale because there is no history, a separator, Zoom Extents.
The tool palette and the side panels were unchanged.

### Limits

- The bar was not clicked. No pointer was put on it this session, so the tooltips, the hover and
  pressed fills, and Undo turning dark after an edit are read from the shared `QAction` wiring, not
  seen. The menu entries do the same thing and were already there.
- Nothing tests the bar: it needs a `QApplication` and a GL viewport, so `render_smoke` (a Viewport
  check) cannot reach it.
- The bar's title and the Spanish tooltips were not seen: the running window was in Spanish and its
  menus read *Archivo*, *Editar*, *Ver*, but the icon-only bar shows no text to check.
- Save now has an icon, which the File menu shows beside it too; not seen, because the menu was not
  opened. New and Open are unchanged, with no icon anywhere.

## Session 131 — the sources compile as UTF-8 on MSVC

Picked up the tree as it was left: one uncommitted change, `/utf-8` added to the MSVC branch of
`workbench_warnings`, never built, tested or written down. Finished it.

The sources are UTF-8 without a byte-order mark and are full of characters that are not ASCII: the
Spanish table (151 lines), `…` and `—` in every menu item (`MainWindow.cpp:362`, `:420`), `·` in the
status bar (`Viewport.cpp:1563`), `°` after an angle (`tools.cpp:381`), `²` after a square metre
(`units.cpp:150`), `×` between the model's dimensions (`PropertiesPanel.cpp:95`), `“ ”` around a
component name (`Viewport.cpp:2382`), `−` on a collapsible header (`CollectionsPanel.cpp:54`), and
accents in the comments. Twenty files between `src/` and `tests/` carry some: fourteen in `src`, six
in `tests`.

MSVC reads a BOM-less source in the system code page unless told otherwise, and writes narrow
literals back out in it, so on a Western Windows install `tr("Save &As…")` would reach the window
mangled and every `QString::fromUtf8` over the Spanish table would decode the wrong bytes. The tests
would not catch it: `language_test` looks a source literal up in a table of source literals, so both
sides are mangled the same way and still match — only the window would show the fault. `/utf-8` sets
both the source and the execution character set, which is why it is the flag and not
`/source-charset:utf-8` alone. Every target goes through `workbench_warnings`, tests included, so the
whole build gets it.

Documented as item 3 in `docs/WINDOWS.md` (the following items renumbered), the state paragraph now
says the sources compile as UTF-8, and the "what to report back" list gained the menu-and-Spanish
check. The stale note there — that an accented document path is expected to fail until item 2 — was
corrected, since session 129 fixed it.

### Verification

```
file src/ui/SpanishText.cpp src/ui/MainWindow.cpp src/units/units.cpp -> UTF-8 text, no BOM
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -> configures, Windows branch not taken
cmake --build build        -> succeeds, no warnings
ctest --output-on-failure  -> 7/7 passed
```

### Limits

- **The MSVC branch has not been compiled.** There is no Windows toolchain here, so `/utf-8` is
  added, configure-checked and read against MSVC's documentation, not proved by `cl`. The gap it
  closes is invisible on GCC and Clang, which read UTF-8 whatever the flags are, so nothing on this
  machine can show the difference: the first Windows build or CI run is the evidence.
- The flag only governs how source text is read and how narrow literals are written. Text the user
types still arrives through Qt as UTF-16 and is unaffected; the Spanish decimal comma (session 125)
and `formatValue` are a separate, still-open question.
- Not seen on a display: no window was run this session, so the ellipses and the Spanish accents are
  verified as the bytes the compiler reads, not as glyphs on screen.

## Session 130 — the quit prompt's buttons carry no icons

Reported: quitting shows Save, Discard and Cancel with icons. `MainWindow::maybeSave` used
`QMessageBox::warning` with the standard buttons, and the platform style decorates those. The box is
now built explicitly and the three buttons are added by text with their roles — Accept, Destructive
and Reject — so no style can put an icon on them. The roles keep the platform's button order, the
default (Save) and Escape (Cancel); `clickedButton()` replaces the standard-button return value.

The labels still go through `tr()`; the Spanish table gained "Save" -> "Guardar" and
"Discard" -> "Descartar" ("Cancel" was already translated), so this prompt now follows the
interface language, which the standard-button text did not.

### Verification

```
cmake --build build        -> succeeds, no warnings
ctest --output-on-failure  -> 7/7 passed
```

A throwaway offscreen probe in `build/probe` built the same box: every button reports a null icon,
clicking the default answers Save, and clicking the Cancel pointer answers Cancel.

### Limits

- Not seen on the display that reported the icons (no display server here). The offscreen style did
  not draw icons on the standard buttons even before the change, so the probe shows that the new
  buttons have no icon to draw and that the roles work, not that the old ones looked as reported.
- Three plain buttons replace the platform's standard ones, so their metrics follow the app
  stylesheet rather than the native dialog; that is the same styling every other button gets.

## Session 129 — a Windows installer, configured

Asked for an installer for Windows. Added to `CMakeLists.txt`, inside `if (WIN32)`:

- **Qt deployment at install time.** `qt_generate_deploy_app_script` is called for `workbench` and
  its script is installed, so `cmake --install` runs `windeployqt` and the staged tree gets the Qt
  DLLs and the `platforms` plugin beside `bin/workbench.exe`. The argument is `FILENAME_VARIABLE`
  on Qt 6.4 and `OUTPUT_SCRIPT` on 6.5+, so the block branches on `Qt6_VERSION`; the project's
  stated minimum is 6.4. `NO_UNSUPPORTED_PLATFORM_ERROR` lets a Linux cross-configure skip it.
- **CPack NSIS.** On Windows the generators are `NSIS;ZIP`: `Workbench-1.0.0-win64.exe` installs to
  `C:\Program Files\Workbench`, registers in Add/Remove Programs, creates a Start-menu shortcut to
  `bin\workbench.exe` (named explicitly because the binary is not at the install root) and ships an
  uninstaller. `makensis` must be on `PATH`.
- **Linux unchanged.** The existing `TGZ` generator and tarball name are kept in the `else()`
  branch; nothing outside the Windows branch changed behaviour.

Documented in `docs/WINDOWS.md` (a new *Building the installer* section with the Release build and
`cpack` recipe, and how to smoke-test the staged tree) and in the README's install section.

### The two Windows follow-ups

- **UTF-8 document paths.** `saveDocumentFile`/`loadDocumentFile` handed the narrow `std::string`
  straight to `std::ofstream`, which the Windows CRT reads in the ANSI code page. They now build a
  `std::filesystem::path` from `char8_t`, which is UTF-8 everywhere, so an accented path works on
  Windows while the API and both callers (`MainWindow`, `ProjectLibrary`) stay as they were. The
  io layer still knows no Qt. New `io_test::accentedPathRoundTrips` saves and loads
  `workbench-café.wb` in the temp directory.
- **A Windows CI job.** `.github/workflows/ci.yml` gained a `windows-latest` job: install Qt 6.8
  (msvc2022_64) with `jurplel/install-qt-action`, clone GLM (headers only, not on the runner),
  configure with the Visual Studio 17 2022 generator (no developer prompt needed), build Debug,
  and run `ctest -E render_smoke` — the render check still needs a GL context a runner lacks.

The README gained a Windows section with the build commands, the test command and the installer, so
that Windows is visible without opening the handoff document.

### Verification

```
cmake -S . -B build (Linux)  -> configures, Windows branch not taken
cmake --build build           -> succeeds, no warnings
ctest --output-on-failure    -> 7/7 passed (io_test now includes the accented path)
./build/io_test               -> all checks passed
cpack --config build/CPackConfig.cmake -> Workbench-1.0.0-Linux.tar.gz still produced
ci.yml                        -> parsed as YAML; the windows job has not run
```

### Limits

- **The installer has not been built.** There is no Windows host, no `windeployqt` and no NSIS on
  this machine, so the NSIS block, the shortcut syntax and the deployment were written from Qt's
  and CPack's documentation, not run. The first Windows `cpack` is the proof.
- The two `M_PI` sites were fixed on the way (both now `std::numbers::pi`, with `<numbers>`), so
  the build should no longer stop there; that change was compiled and tested on Linux only. The
  non-ASCII path fault in `document_io` (docs/WINDOWS.md item 2) is still open.
- Whether windeployqt's staged layout matches what CPack NSIS expects (plugins under `bin/`) is the
  part most likely to need adjust on the first real run.
- A forced `-DWIN32=TRUE` configure on Linux did apply the CPack settings (the generated
  `CPackConfig.cmake` says `NSIS;ZIP`) but stopped in Qt's own Windows manifest helper before the
  deploy call, so the `qt_generate_deploy_app_script` branch is unexercised.
- The Windows CI job has never run. Its first push is the first MSVC build and the first run of the
  UTF-8 path test; anything MSVC alone objects to is still unknown, and the Qt version and action
  inputs are read from their documentation.
- The UTF-8 path fix is exercised on Linux only, where the old code already worked; whether the
  `char8_t` path conversion behaves under the MSVC CRT is what the CI job will show.

## Session 128 — the release surface, recesses, and pushes past a step

Worked items 3, 5, 6 and 7 of session 127's list. The user also confirmed the Linux CI run is green,
which closes session 126's open question.

### 3. Release surface

`CMakeLists.txt` is version **1.0.0** (the About box, the start window and the window title all read
`WORKBENCH_VERSION`, so they follow). It now has `install()` rules: the binary in `bin/`, and
`LICENSE`, `README.md` and the four guides in `share/doc/Workbench/`. CPack is included with the
package name, vendor, summary, homepage and licence, and a relocatable tarball generator; `cpack -G
DEB` is available where dpkg is. README gained an Install and package section.

Checked, not assumed: `DESTDIR=… cmake --install build` wrote the seven files under `/usr/local`,
and `cpack` produced `Workbench-1.0.0-Linux.tar.gz` containing `bin/workbench` and the documents.

### 6. A recess into a solid

A face of the solid pushed inwards was refused with `RecessNeedsFloor`; a square cut into a box top
and pushed down is the reported case. `extrudeFaceStep` already builds exactly the recess shape —
cap takes the face's identity, walls stand on the boundary it had, neighbours keep their shape — and
its wall winding comes out correct for a negative distance because the loop order reverses it. It
only refused negative distances. It now accepts them when the face is stitched all round, and
refuses with the same reason when the recess would reach or pass the far side. That check is
`Mesh::clearanceAlong`, a ray from the face centre to the nearest other face.

A 4 x 4 x 1 slab with a 1 x 1 inner face pushed down 0.5 m: 11 faces, 16 vertices, closed, valid,
volume 15.5. Pushed 2 m it is refused and the slab is unchanged.

### 5. A push past a neighbouring step

A divided top with one half raised, the other pushed higher, used to be refused: the wall beside
the step would turn over. Passing it is now built as two existing operations. `Mesh::extrudeFacePast`
finds the one wall the push runs past (a quad whose two far corners each lie on a moving corner's
path, at the same fraction of the push), pushes the face exactly to that fraction — the session 116
meeting, which merges the two caps — splits the merged cap along the edge the two shared, and steps
the half over the pushed face by the rest. The whole thing runs on a scratch mesh and is validated
and planarity-checked before it replaces the model, so a refusal changes nothing. The chord is found
by position, because the meeting can weld a moving corner onto a coincident vertex rather than the
index seen before it. The pushed face's stable id is moved onto the raised half before the step, so
a selection or a typed correction follows the face it belongs to.

2 x 2 x 1 box, top divided, left half raised 0.5, right half pushed +0.6: closed, valid, volume 6.2,
14 faces, one cap at 1.6 over the right half and the step's own top untouched at 1.5. +1.0 and +1.5
also work, with volumes 7.0 and 8.0. The exact-meeting distance (+0.5) still takes the session 116
path unchanged, and +0.4 still steps.

### 7. Per-axis scale handles were already there

The item's premise was stale: six box-face handles (red/green/blue, one per axis end, pivot at the
opposite side) have been in `Viewport::buildScaleHandles` since commit `7c0b82b` on 2026-11-25, with
drag, mirroring, HiDPI-free point markers and a tool-level test for the mirror case. What was wrong
was the documentation and the prompt. Both now say the handles exist, and a new
tools_test::scaleHandleScalesOneAxis drives a face selection through `ScaleTool::beginHandle`,
`previewHandleFactor(0, 2.0)` and `commitHandle`: a 2 x 2 x 2 box becomes 4 x 2 x 2, stays valid,
and undoes in one step. The Scale prompt without a pivot now offers the handle as well.

### Verification

```
cmake --build build                    -> succeeds, no warnings
ctest --output-on-failure              -> 7/7 passed
./build/kernel_test                    -> PASS (testRecessIntoASolid, testPushPastAStep added)
./build/tools_test                     -> all checks passed (pushPullPassesTheStep,
                                          scaleHandleScalesOneAxis added)
cmake --install build (DESTDIR=/tmp)    -> binary and documents installed
cpack --config build/CPackConfig.cmake  -> Workbench-1.0.0-Linux.tar.gz, contents checked
```

### Limits

- Not seen in a live window: this machine has no display server this session. The recess and the
  passed push are checked through the kernel and the tools, and the handles through `ScaleTool`.
- A push past two neighbours at once is still refused: `extrudeFacePast` requires exactly one wall
  that is passed. The floor between two walls, raised above both, is the case it does not build.
- `clearanceAlong` samples from the face centre, so a deeply non-convex solid can be judged wrongly
  in either direction; the guard is a floor, not a proof.
- The past-a-step path merges the neighbour's cap id into the pushed face's, as the meeting already
  did; a selection on the *other* cap loses it. This is the same trade session 116 made.
- Nothing was packaged or installed on Windows or macOS, and the tarball was not run from its
  install location (`workbench` still resolves Qt from the system).
- The Spanish table has the two new/changed sentences; the rest of the new documentation is English
  only, like every document.

## Session 127 — Windows, on paper

Asked how hard a Windows port would be, after the CI question. No code changed: the answer is
`docs/WINDOWS.md`, a handoff with the faults, the recipe and what the first Windows build should
report back, so the next session starts from facts instead of re-deriving them.

- The structure is already portable: no platform `#ifdef` anywhere in 31k lines, no POSIX include,
  no GNU extension (`-Wpedantic` is clean), no resource files, every path and setting through Qt, and
  an MSVC branch already present in the CMake warnings function.
- Two faults are certain from reading the code. `src/kernel/mesh.cpp:2294` and
  `src/tools/tools.cpp:2836` use `M_PI`, which MSVC does not define, so the build stops twice;
  `src/render/Camera.cpp:11` already shows the fix. `saveDocumentFile`/`loadDocumentFile` open a
  narrow path, so on Windows a document under a name with an accent does not open at all.
- The expensive part is the render check, not the program: Qt's offscreen plugin has no GL context
  factory on Windows (the fact behind session 126's `xvfb-run`), and a runner has no GL 3.3 either,
  so `render_smoke` stays a Linux check and Windows CI would run the six headless tests.
- Nothing was compiled on Windows; the document says that in its own Limits, and predicts the
  first error rather than confirming it.

### Verification

```
cmake --build build        -> no work to do (documentation only)
ctest --output-on-failure  -> 7/7 passed
```

Only documentation changed, so the Linux build and the test result are unchanged from session 126.

### Limits

- No Windows machine and no Windows toolchain, so the `M_PI` error, the accent-path failure and the
  GL fallback are read off the code and the CRT's behaviour, not observed.
- Whether `qt_add_executable` produces a GUI-subsystem executable with the `WinMain` entry point, or
  opens a console window, is unconfirmed; the first Windows run should check it.

## Session 126 — the CI failure is a missing display

Every push turned the `build` workflow red. The repository is private, `gh` is not installed here
and no token is stored, so the run's log could not be read: this is read from the workflow file
and from Qt, then reproduced on this machine, not quoted from a log.

- Configure and build hold up on a fresh checkout: a detached worktree of `HEAD` in /tmp
  configures, compiles and links every target with no warnings.
- The test step was the failure. Qt's offscreen plugin creates its GL context through GLX on a
  desktop build, which opens an X connection; a runner has no display, so `QOpenGLContext::create`
  returns false and `render_smoke` stops at "could not create a GL context".
- Reproduced here: with `DISPLAY=:1` the same test passes on the Intel GL driver, and with the
  display removed it prints exactly that message and exits 1. It was never the pixel checks; this
  machine only made them pass because there is a display for GLX to use.
- The workflow installs `xvfb` and runs `ctest` under
  `xvfb-run -a -s "-screen 0 1280x800x24"`. `QT_QPA_PLATFORM=offscreen` and the test property
  are unchanged, so still no window, no window manager, and no live widget context. Not one
  tolerance in the test was widened.
- Session 125's Spanish work is committed (`7b46967`) after this build and 7/7 tests passed again.

### Verification

```
cmake --build build                          -> succeeds, no compiler warnings
ctest --output-on-failure                    -> 7/7 passed
LIBGL_ALWAYS_SOFTWARE=1 QT_QPA_PLATFORM=offscreen ./build/render_smoke  -> PASS (llvmpipe)
QT_QPA_PLATFORM=offscreen ./build/render_smoke, DISPLAY unset           -> FAIL - could not create a GL context
fresh checkout of HEAD in /tmp               -> configures, builds, links
```

### Limits

- **Not verified against GitHub.** The run log needs a repository token, and the fix can only be
  proved by the next push; the diagnosis is inferred and reproduced locally, not seen in the run.
- `xvfb-run` is not installed here and `sudo` needs a password, so the wrapped command was not run
  on this machine. What is proved is that the test needs a display, which is what the wrapper
  supplies.
- If the red run is the *build* step after all, the difference left is the toolchain: GCC 13/14 and
  Qt 6.4 on ubuntu-24.04 against GCC 16 and Qt 6.12 here. Nothing in the code uses an API newer
  than Qt 6.4 or C++20, so the log is still what would settle that.

## Session 125 — the interface speaks Spanish

Asked whether a Spanish option was realistic and, if so, for it in Preferences. It was: every
user-visible string in the window already went through `tr()`. The work was the mechanism and the
text. **Inside the program only** — no document, README or guide text is translated.

- `ui/Language` holds the language enum, the "en"/"es" stored keys and a `QTranslator` subclass whose
  `translate()` looks the English up in `ui/SpanishText`. A missing entry returns an empty string,
  which makes Qt keep the English, so a partial table never blanks a label.
- No `.qm` file and no Qt Linguist tools are involved: this Qt has no `lrelease`/`lupdate` installed.
  When they are, the table can be exported to a `.ts` without touching a call site.
- `main()` installs the language before the first widget exists, because Qt asks for a string while
  the widget is built. A change therefore applies at the next start, and accepting a different
  language in Preferences says so instead of pretending to switch live.
- **Preferences -> General** (a new first page) holds **Interface language**, listing each language by
  its own name. The shell stores it as `ui/language`, beside the `display/*` keys.
- The tools stay Qt-free: `prompt()` now returns a `wb::Prompt` — the English sentence, a tool name,
  already-formatted arguments, the count for `%n`, and an optional trailing clause — and the viewport
  translates it. The kernel's `snapLabel` likewise feeds a viewport-side table now.
- The palette's tool names are translated for display but still key the settings and the action map by
  their English name, so a saved binding survives a change of language.
- The one genuine collision — "Parallel" is both the projection and a snap kind — is what the table's
  small context-specific set is for: the same English reads differently in the window and the viewport.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 7/7 passed (language_test added)
./build/language_test      -> PASS
./build/render_smoke       -> PASS
XDG_CONFIG_HOME=… ui/language=es, offscreen -> starts and waits on the start window
```

A throwaway harness in /tmp (not committed) asked `spanishText` for every `tr()` string the code
contains — 266 of them, `\u201c` escapes included — and 254 come back translated. The 12 that do not
are on purpose: the product name, the five `Ctrl+…` strings, the two format-only strings
(`%1 (%2)`, `%1 (1 m = %2)`), `%1%2 — Workbench`, `—`, and "General", the same word in both
languages.

### Limits

- **Not seen on screen.** The app was only started headless with a Spanish settings file. How the
  Spanish menus, panel labels, preferences pages and tool hints look — and whether a long one
  overflows the status bar or a table column — needs a real pass, as does the restart notice.
- The table is hand-written, so a string added to the code later stays English until it is added to
  the table. The extractor used here lives in /tmp, not in the repo.
- Decimal comma: `formatValue` still prints with a dot and `strtod` reads only a dot, so a Spanish
  user's `2,5` is refused for now. Left deliberately: it changes what every readout and typed length
  parses, and belongs with locale-aware number formatting.
- The Preferences combo has not been seen in a running dialog, as with the face cues.

## Session 124 — the cues take the brighter palette

Asked to replace the gold and dark slate with `0EB1D2`, `34E4EA` and `527A7A` for clearer cues.
Two of the three carry the pair; the third cannot carry a state:

- **Selected faces: `#0EB1D2` cyan, a solid fill.** The clearest selection the palettes have given
  so far: strong chroma against the grey model, and the black edges over it still read.
- **Hovered faces: `#527A7A` muted teal, a stipple at a 10% wash.** It is darker than the shaded
  grey at every angle, so the dots show, though they are softer than the near-black slate was.
- `#34E4EA` is unused: its luminance is the pale model's, so at dot size it disappears into the
  face and at fill size it reads as another grey.

Preferences → Display now offers "Cyan selection, teal hover" and "Teal selection, cyan hover";
the enum is `CuePalette::Bright`/`Muted` and the stored key is `display/mutedSelection`. The old
`display/darkSelection` key is simply not read again, so an existing settings file falls back to
the default pair rather than keeping a stale choice.

`render_smoke` measures the selection by blue bias again (187 against 6 for an unselected wall)
and the muted pair by darkness (104 against 178). Its stipple threshold dropped from 60 luminance
levels to 40 because the muted teal is not as far from the face as the slate was — 48 inked pixels
of 289 sampled, still a stipple rather than a fill.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed
./build/render_smoke       -> PASS
   "selected face blue bias 187, unselected 6"
   "dark selection 104, unselected 178"
   "hovered face ink dots 48 of 289 px"
   "hi-dpi stipple 45 dots, 117 px changed"
```

`render_pushpull.png`, `render_selection_ink.png` and `render_hover.png` were all looked at: the
cyan fill is the most legible selection so far, the muted fill keeps its edges, and the hover reads
as a fine teal dot field.

### Limits

- The hover stipple is softer than it was with the near-black slate: the palette's darkest colour
  is a mid-grey teal, so there is less luminance between the dots and the face.
- The Preferences combo is still only compiled and reviewed, not seen in a running dialog.

## Session 123 — the cue pair is a setting

Preferences → Display now has **Face highlight**, the pair of palette colours the two face cues
use:

- **Gold selection, dark hover** (default): the gold fill leaves the black edges on a selected
  face readable.
- **Dark selection, gold hover**: the dark fill is the strongest contrast the palette can make
  against the model, which is what makes a selection visible to someone who cannot separate the
  gold from the grey. The edges over a selected face then read faintly: in the frame the selected
  top's outline all but disappears into the fill.

Mechanically it is two `uniform vec3` values (`uSelectedColor`, `uHoverColor`) set in
`MeshRenderer::draw` from `MeshRenderer::CuePalette`, so the renderer still receives only
colours and changing the setting rebuilds nothing. `Viewport::darkSelection`/
`setDarkSelection` forwards it, and the shell stores it as `display/darkSelection` beside
`display/xray`. Like the three toggles next to it, the setting has no menu item: it lives on the
Display page only. No geometry code moved.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed
./build/render_smoke       -> PASS
   "selected face warmth 118, unselected -6"   (gold pair)
   "dark selection 61, unselected 178"         (inverted pair)
   "hovered face ink dots 48 of 289 px"
   "hi-dpi stipple 45 dots, 117 px changed"
```

`render_selection_ink.png` was looked at: the selected top is a dark plum face whose edges are
much fainter than under the gold fill, which is the trade this pair makes.

### Limits

- The combo row was compiled and reviewed, not seen in a running dialog: there is still no way
  to drive a pointer here (session 120 limits), so its layout and tooltip are unchecked visually.
- These two pairs are the whole palette's usable range; the three remaining colours sit too close
  in luminance to the model to read as a state at either dot or fill size.

## Session 122 — the project has a licence

Added `LICENSE`, the standard MIT text, copyright 2026 GanPB, and a one-line **License** section in
the README pointing at it. Nothing in the tree mentioned a licence before this, so the first half of
session 108's third gate was open: without one, nobody could legally redistribute a build.

Still open from that gate: no `install()`/CPack target, and `CMakeLists.txt` still declares version
0.1.0.

### Verification

```
ctest --output-on-failure  -> 6/6 passed (no code changed)
git status                 -> LICENSE added, README and this file modified
```

## Session 121 — the palette's colours for both cues

Asked for the two face cues to come from a given palette (`413C58`, `A3C4BC`, `AFCDA2`, `CBDC7F`,
`D7B65B`). Two of them carry a state; the other three are pastels that read as neither.

- **Selected faces: `#D7B65B` gold, a solid fill.** It is the only palette colour with enough
  chroma to separate from the model's grey across a whole face, and unlike the dark slate it
  leaves the black edges drawn over it readable (a dark fill swallows them).
- **Hovered faces: `#413C58` dark slate, a stipple at a 10% wash.** Dark ink reads as "a click
  would take this" at dot size, and the face keeps its shading and edges between the dots.

The pair differs in hue *and* in treatment (fill against stipple), so the two states tell apart
at a glance instead of by memory. `A3C4BC`, `AFCDA2` and `CBDC7F` are unused: at dot size and
at fill size they are too close in luminance to the shaded grey to read as a state.

The overlay's edge, vertex, point and drawn-line cues are unchanged (hover teal, selected blue).
Those are one-pixel lines on a near-white background, where gold disappears and the dark slate
would make a selected edge look hovered; a later pass could unify them once a dark selection ink
is chosen for lines.

`render_smoke` now measures the cues by what they are, not by the old colours: the selected face
must be warm (`red - blue` 118, against -6 on the unselected wall) and the hovered face must be a
stipple (inked and plain pixels across 60+ luminance levels — 48 dark of 289 sampled), at scale 1
and again at scale 2.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed
./build/render_smoke       -> PASS
   "selected face warmth 118, unselected -6"
   "hovered face ink dots 48 of 289 px"
   "hi-dpi stipple 45 dots, 117 px changed"
```

`render_pushpull.png` and `render_hover.png` were both looked at: the gold face keeps its black
edges, and the stippled one keeps its form and its edges between dots.

### Limits

- The colours were chosen from those offscreen frames; nothing has been seen on a display with
  these exact values (the live window still cannot have a pointer put on it — session 120 limits).
- A face with a flat colour of its own is overwritten by both cues, as before: neither respects
  a face's own colour.

## Session 120 — the hover cue tuned, HiDPI, and a real window

### Reported: a push on one face leaves another face selected

Asked whether a cube's top face staying selected after the near wall is pushed is expected. It
is: the selection is document state, not tool state, so a tool edits geometry and leaves the
selection alone, and `Document::extrudeFace` remaps it through stable face ids, so the edit cannot
leave it on whatever face the rebuilt mesh puts at that index. SketchUp keeps the selection through
a push/pull the same way.

Pinned by `tools_test::aPushLeavesTheSelectionOnItsOwnFace`: the top face is clicked with the
select tool, the near wall is picked and pushed 1 m out with `PushPullTool`, and the top is still
the only selected face — same stable id, normal still up, centre still at z = 1. If a later change
makes a push *clear* the selection, that is a policy change and this is the test to change with it.

### The dots follow the device pixel ratio

`MeshRenderer::setPixelScale` carries the widget's `devicePixelRatioF()` into the solid shader as
`uDotScale`. The stipple grid is 8 *logical* pixels, so the pitch and the dot radius are scaled by
the ratio and divided back out in cell space, and the dots keep their apparent size on a HiDPI
surface instead of halving. `Viewport::paintGL` sets it each frame. `render_smoke` renders the same
hovered face at scale 1 and scale 2 and requires a stipple in both plus a changed frame: 59 dots and
117 changed pixels in a 17 x 17 window.

### The cue compared against amber, and against a lighter wash

The same rendered frame was produced three ways by temporary shader edits (all reverted): teal under
a 20% wash, amber under the same wash, and teal under a 10% wash. Amber reads as a warning state
and duplicates the amber already used for point markers, so teal stayed — it is the colour edges and
vertices already use for hover. The 20% wash flattened the face into a cyan plate and hid its
shading, so the wash is now 10% and the dots carry the cue; the face keeps its form under them.

### Seen on the real display

The machine has a display server again, so the app was launched on it:
`DISPLAY=:1 QT_QPA_PLATFORM=xcb ./build/workbench /tmp/cube.wb` on the 1366 x 768 Hyprland output.
The window mapped at 679 x 380, the project loaded (status bar: `6 face(s)`, Perspective,
`distance 6185 mm`; Properties: model bounds `2000 x 2000 x 1000 mm`), and the canvas drew the
adaptive grid, the coloured axes, the shaded solid and the floating tool palette.

The project was written by hand (`/tmp/cube.wb`, format 5: eight `vertex` lines and six `face`
loops) because the repository's `projects/1.wb` is a version 3 file the loader refuses.

### Limits

- The pointer could not be put on the cube, so the hover stipple and the selection blue were not
  seen live. This Hyprland build dispatches through Lua — `hl.dsp.cursor.move({x=…, y=…})` answers
  `ok` — but the warp never reached the app: `hyprctl cursorpos` never reported the requested
  point, focus stayed on the terminal, and every screenshot was byte-identical. No X11 injection
  tool is installed (no `xdotool`, `xte`, `ydotool`, `libXtst`, `python-xlib`), so nothing else on
  this machine can move the pointer into an Xwayland window. The offscreen renders in
  `render_smoke` are what pin the two cues this session.
- The dot grid was checked at scale 1 and 2 through the uniform; the live window here is scale 1.
- `grim -g` on this compositor does not take layout coordinates (a region at the window's `at`
  grabbed another window), so screenshots were cropped from a full grab with `ffmpeg`.

### Verification

```
cmake --build build --clean-first  -> succeeds, no compiler warnings
ctest --output-on-failure          -> 6/6 passed
./build/render_smoke               -> PASS
   "highlighted face blue bias 121, unhighlighted 6"
   "hovered face teal dots 48 of 289 px"
   "hi-dpi stipple 59 dots, 117 px changed"
```

## Session 119 — hover and selection are different cues

Reported: hovering a face and selecting it looked the same, because both filled it pale blue, so the
only thing separating "a click would take this" from "this is held" was whether a click had already
happened. Edges and vertices already had the distinction (teal hover, blue selection); faces did
not.

`MeshRenderer::setMesh` now takes the two lists apart, `selectedFaces` and `hoveredFaces`, and marks
every face's vertices 0, 1 or 2; a face in both is drawn as selected. The solid shader renders a
mark of 2 as the old solid blue fill and a mark of 1 as a **dotted teal** fill: the face keeps its
own shading under a light 20% teal wash, and the dots are placed with `gl_FragCoord` on an 8 px grid
so they hold their size and spacing at every zoom instead of swimming with the surface. Teal is what
edges and vertices already use for hover, so the hover state now reads as one thing across all three
entity kinds, and the selection blue stays distinct.

Every tool that tinted the face under the cursor (select, move, rotate, scale, push/pull's highlight
and target face, offset, eraser) feeds the hover list, so they all show the same cue. `Viewport`
keeps `highlightedFaces_` (the selection) and `hoveredFaces_` (the active tool's hover) apart and
re-uploads when either list changes. The renderer's other callers — the start window's offscreen
preview renders — pass two empty lists.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed
./build/render_smoke       -> PASS
   "highlighted face blue bias 121, unhighlighted 6"
   "hovered face teal dots 48 of 289 px"
```

`render_smoke` grew a hover pass next to the selection one: the same extruded box with the top face
hovered, then a 17 x 17 pixel window over it counts pixels that are teal (green well above red,
blue close to green). It requires some but not all of them, which is what a stipple is — a solid
fill would fail. `render_pushpull.png` and `render_hover.png` were both looked at: the selected face
is solid blue, the hovered face a teal dot field, and the rest of the solid is unchanged.

### Limits

- The dot grid is in framebuffer pixels, so a HiDPI screen draws it finer relative to the widget
  than a 1x screen does; it is not scaled by the device pixel ratio.
- The dots are screen space, so they do not travel with the face while the camera orbits — the
  pattern stays put on the screen. That is the usual stipple behaviour, but it is a choice.
- Not driven in a live window this session: the frames above come from the offscreen render check,
  so the cue is verified as pixels, not through a real pointer on a real surface.

## Session 118 — the drawing tools snap through X-ray

Session 116 left one half of X-ray undone: picking already read the toggle (`InferQuery::seeThrough`
from session 65, used by selection, move and the eraser), but `infer` ignored it, so with X-ray on
the drawing tools still treated every face as opaque. The wireframe was drawn through the glass and
could not be aimed at.

`infer` now closes the hidden tier when `seeThrough` is set: no candidate is classified as covered,
so corners, midpoints and edges behind a face compete in the visible tier on the same rank and pixel
distance as the rest. The final "everything visible has won" block cannot fire, because nothing was
recorded as hidden. With X-ray off the rule is unchanged, and the viewport already sets the flag on
every hover, click and drag query, so no tool or UI code changed.

The trade is X-ray's own: an edge drawn through a face now wins a snap the face point used to take,
which is what seeing through means. Ordinary face drawing is unaffected while no hidden edge passes
within the snap budget of the cursor.

### Verification

```
cmake --build build --clean-first  -> succeeds, no compiler warnings
ctest --output-on-failure          -> 6/6 passed
./build/tools_test                 -> all checks passed
```

New `tools_test::xraySnapsThroughTheGlass` on a 2 x 2 x 1 box: the back bottom edge midpoint and the
back bottom corner are hidden behind the box, the same cursor snaps `OnFace` without X-ray, and with
`seeThrough` it snaps `Midpoint` and `Endpoint` at the exact world points. A `LineTool` started from
that corner on the X-ray query takes the anchor there.

### Limits

- Not driven in a live window: no display server was used this session, so the wireframe and the
  snap chips were not seen together. The behaviour is pinned by `tools_test`.
- Inference still does not know whether a *hidden* edge is drawn at the moment it snaps; the rule is
  the toggle alone, which is the state the mode is in whenever the wireframe is on screen.

## Session 117 — the move is free by default

The reported complaint: moving with **Ctrl** held felt right, moving without it did not. A plain
move was a ground-plane operation — the cursor picked the plan position and the selection kept the
height it started at, so it could never be taken up or down without a modifier or a typed distance.

`MoveTool` now always moves the way the Ctrl path did, and Ctrl has one meaning left: it lets a
move go under the grid.

- **Free target.** With no geometry under the cursor, the selection travels in the plane through the
  base point that faces the camera, so it stays under the pointer. A sideways drag keeps the height
  (the camera's right vector is level); a drag up or down raises or lowers it in the same gesture.
  This also replaces the special level-view path: the camera plane always exists, so a move never
  freezes when the view looks along the ground.
- **The ground stops a plain drag, along the ray.** The old clamp changed only the target's Z, which
  slid the point off the cursor once the camera plane put it below the floor. The clamp now takes the
  height on the cursor ray where the selection's lowest point meets the grid, so a box dragged down
  stops on the ground still under the pointer. With Ctrl held nothing is clamped, and an object
  already under the grid keeps its depth.
- **Real geometry still wins.** Endpoint, midpoint, on-edge, face, point and guide snaps are taken
  exactly as before, at their own height; the moving selection's own geometry is still ignored so it
  cannot stick to itself, and the world axis lines through the base still do not capture the drag.

The old lift machinery is gone: `lifting()`, `setFreeHeight()`, `setHeightStep()`, the vertical-drag
latch with its release margin, the unit rounding and the face-landing special case. Their two helper
functions went with them. The viewport now sets `setAllowBelowGround(Ctrl)` on press and move, and no
longer pushes the project unit into the tool.

A move is consequently a 3D translation: a click aimed at a ground point lands the selection under
the cursor at the height the pointer implies, not necessarily at the old plane height. Typed
distances follow the drag direction exactly (one metre means one metre along it), which is what the
tests now pin instead of an exact X offset.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed
./build/tools_test         -> all checks passed
```

New and rewritten tests: `moveFollowsThePointerInHeight` (a plate follows the cursor down and stops
on the ground; the Up lock still raises it; Ctrl takes it under the grid), `moveCommitsAtTheCursorsHeight`
(a plain drag commits at the cursor's height, one undo step, a typed metre travels exactly a metre),
`moveSnapsToAnotherCorner` and `aMoveLandsOnAFace` (unchanged snapping, without the lift checks).
`moveTranslatesFaces`, `movingAComponentFollowsThePointer`, `objectToolsTakeTheWholeComponent` and
the point move now assert the drag delta and that the target stays under the cursor, instead of a
fixed world offset.

`liftStopsAtTheGroundAndCtrlGoesBelow` was dropped: the ground/ Ctrl case is covered by
`moveFollowsThePointerInHeight`, and its other assertion (a downward drag must not push the
selection toward the viewer) described the lift-only mode rather than a move.

### Limits

- Not driven in a live window this session: the behaviour is pinned by `tools_test` and the move
  tests above, not by a pointer in a real viewport.
- With the pointer over the selection's own face, the target is the camera-facing plane, so a drag
  aimed at a point three metres away lands within a few centimetres of it rather than exactly on it.
  Snapping to real geometry is the exact way to place it.

## Session 116 — the side-face workflow actually holds

Picked up the tree as session 115 left it: uncommitted, and its own new test failing in five places.
`sideFaceLinesCloseTheRectangle` reported `Parallel` instead of the alignment, a horizontal at
`(1.96, 0)`, three remaining loose lines and no rectangle face.

Two inference defects, both older than session 115 and only exposed by that test:

- **A click in the middle of a visible face landed on a hidden edge behind it.** The Line tool's
  click at (1, 0, 1) took an `On Edge` hit at (0, 1.019, 0) — the left bottom edge, which projects
  onto the same pixel because it lies along the cursor ray. The visible face point only ranks
  `kRankOnFace`; `allowDirections` was on, so a `Parallel` hit replaced it with `kRankDirection`,
  and the hidden tier (which answers whenever `bestRank > kRankOnEdge`) was then allowed to adopt
  the edge. The anchor left the front face, so nothing downstream could find the face plane.
- **A direction taken from another wall left the face.** With `allowDirections`, a line starting on
  a face could follow an edge direction that is not in that face, putting the point behind the
  surface the user is drawing on.

`infer` now picks the face under the cursor once (when the query carries an anchor and wants
crossings or directions). While the anchor lies in that face, direction candidates that are not in
its plane are dropped, so the line stays on the surface. Separately, hidden geometry no longer
answers while a face is under the cursor at all: a guide may outrank the face point, but what the
face hides still cannot be clicked through it.

### A push that reaches a neighbouring face meets it

The other half of the "meet a neighbour" gap from session 105: raising the second half of a
divided top to the height of the step beside it was refused with `NeighbourWouldFold`, because the
wall between the halves would collapse to nothing. `Mesh::extrudeFaceMeet` now handles exactly that
shape. Every neighbour of the pushed face has to stay in its own plane, or be a quad whose two
moving corners land on the two corners it keeps; then the wall is dissolved, the moving corners
weld onto the corners they reach, and the pushed cap is spliced onto the coplanar face it lands on,
so the two become one face. Anything else — a push past the neighbour, a corner-only neighbour that
would hang, two walls landing on one face — keeps the refusal. The edit runs on a copy of the mesh,
so a refusal leaves the model untouched, and it is one undo step.

A 2 x 2 x 1 box with a divided top, the left half raised 0.5 m: pushing the right half +0.5 m now
leaves a flat 2 x 2 top 1.5 m up, one face with six corners, 9 faces and 14 vertices, valid.
+0.1 still shears the front wall as before, and +0.6 is still refused — that wall would pass the
step, which needs the split this does not build.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed
./build/tools_test         -> all checks passed
```

`sideFaceLinesCloseTheRectangle` now runs the whole reported sequence with the real tools: the
second side line starts at `(1, 0, 1)`, the horizontal snaps to `Intersection` at `(3, 0, 1)`, the
U creates no face while open, closing it consumes all three loose edges, the wall gains a
four-corner rectangle at x = 1..3, z = 1..3, and the mesh validates.

`pushPullMeetsTheStep` builds the divided-top box through the tools: left half raised 0.5 m, right
half pushed the same distance, then checks 9 faces, a single six-corner top at z = 1.5 with nothing
left flat at z = 1, the 2 x 2 x 1.5 extent, a valid mesh, and one undo step back to the step.

### In a real window

The machine's display server was available, so the pointer was used on a saved 4 x 4 x 3 box
(`DISPLAY=:1`, xcb backend, `xdotool` clicks, `import` window grabs).

- A click in the middle of the front face leaves the Line tool's anchor there: the cursor label
  reads `0 mm` and the prompt asks for the next point, rather than the anchor landing on an edge
  behind the face.
- Moving across the face draws a 2000 mm segment with the snap marker and the length in the status
  bar, and the status line reported `Point (inferred)`, `Endpoint (inferred)` and `On Axis
  (inferred)` at different cursor positions.
- The model counter read 9 face(s) after a drawn line split a face, and the mesh stayed valid.

### Limits

- The live window confirmed the face click and the line readout, not the alignment chip: aiming
  injected clicks at the projected corner in a tiled 761 x 345 window was not reliable, so the
  `Intersection` hit itself rests on `sideFaceLinesCloseTheRectangle`.
- Inference does not read the X-ray toggle and never did; the hidden tier and this face rule apply
  in both display modes. X-ray only lifts the hiding tests the tools do on their own picks.
- The face under the cursor is the front-most one along the ray, so a line cannot be started on a
  hidden face without orbiting to it.

## Session 115 — side-face lines close into faces

The reported workflow was a box with two lines across the top, two side-face lines from their
endpoints, and a horizontal joining those two. Two things were missing: the horizontal had no snap
to where the second side line would be, and the completed U never became a face because its lower
corners were loose and `closeLoops` only closes cycles made entirely of loose lines.

- **Face from a boundary-hung chain.** `Document::fillLoosePaths` looks at each connected chain of
  loose edges. When it is a simple path with exactly two ends on the outer boundary of the same
  face, lies in that face's plane, stays inside it, and only touches the boundary at its ends, the
  face is split along the chain. `Mesh::splitFaceByPath` builds the two loops from the boundary
  sub-path and the chain, keeps the original winding, and refuses a face with openings rather than
  assign a hole to the wrong side. The chain's loose edges are consumed, so all three sides become
  shared mesh edges. A U that is still open, or whose ends are on different faces, stays loose.
- **Alignment intersection.** `infer` now also intersects the line being drawn with the X, Y, and Z
  axes through existing mesh corners, loose-line ends and point markers on the same face plane.
  Drawn horizontally, from the first side line towards the second top-face endpoint, the line snaps
  at the exact square corner (3, 0, 1) before the second side line exists. It reports
  `Intersection`, ranks with OnEdge, and is rejected when the point is outside the face.

### Verification

```
cmake --build build           -> succeeds, no compiler warnings
ctest --output-on-failure     -> 6/6 passed only after session 116; at the end of this session
                                 tools_test failed five checks in the new case below
```

New `sideFaceLinesCloseTheRectangle` follows the whole reported sequence with the real tools: two
lines across the top, the first side line hanging to mid-face, a horizontal that snaps to the
vertical alignment at (3, 0, 1), then the second side line. It checks that the open U creates no
face, that closing it consumes all three loose edges, that the front wall gains a four-corner
rectangle at x = 1..3, z = 1..3, and that the mesh validates. The path split and alignment were not
driven in a live window this session.

## Session 114 — line intersections snap exactly

An on-edge hit is now refined to the exact crossing of the line being drawn with that edge, instead
of the cursor's nearest point along it. While the Line tool has an anchor and the cursor is riding a
world axis in the face plane, the axis direction is used, so a horizontal line on a side face meets
a vertical side line at the height it started from; both lines then share a vertex. This is the case
reported from drawing the side-face grid under lines that run across the top face.

- `infer` computes the refined candidate against mesh edges and loose lines on the face under the
  cursor. It is reported as `SnapKind::Intersection` (yellow dot, "Intersection") but keeps the
  OnEdge rank, so the nearest edge still wins and the opposite-boundary/parallel inference is not
  disturbed. The axis direction is chosen with the same test the straight-across guide uses; a
  diagonal line uses its own direction.
- `InferQuery::allowIntersections` is off by default and set only by `LineTool` while it has an
  anchor, so selection, move, the shape tools and snapping elsewhere keep ordinary on-edge
  behaviour. Typed lengths and the direction lock are untouched.

### Verification

```
cmake --build build           -> succeeds, no compiler warnings
ctest --output-on-failure     -> 6/6 passed
```

New `lineIntersectionLandsOnTheCrossing`: a 4 x 4 x 3 box with vertical side lines at x = 1 and
x = 3, two horizontal lines drawn with the Line tool, and checks that both snap as `Intersection`
at (1, 0, 2) and (3, 0, 2), that the crossings become vertices, that the lines stay mesh edges and
that the mesh validates. The test was not driven live in a window this session.

## Session 113 — a start window that remembers the work

Added the window shown before the canvas: recent projects as preview cards, with New project and
Open project..., and a quiet empty state when there is no history. This session had a display
server, so the window was launched and seen on screen rather than only compiled.

- `src/ui/StartWindow.{h,cpp}` — a dialog listing up to eight recent projects as cards. A card
  holds a 16:10 preview, the file name, its folder and the date it was last changed; double-click
  or Enter opens it. `ProjectCardDelegate` draws the rounded surface, the preview and the two text
  lines itself. Cards stay large: one per row in a narrow window, two normally and three only on a
  very wide one, never wider than 330 px; the count limits the columns too, so two projects are two
  cards rather than two cards and an empty column. `fitHeightToCards` sizes the window to its card
  rows (480–620 px, up to three rows before scrolling), which is what the first fill-the-width pass
  got wrong: small cards, and a tall empty half under them. Both columns start with a matching
  section heading, putting New on the same line as the first row of cards; the action side is a
  plain column rather than a tall bordered panel. A project without a preview gets a drawn cube
  placeholder on the same card.
- The same file's `NewProjectDialog` asks for the project's **name** and **folder** (with Browse…)
  before New project leaves the start window. The name is validated as a file name (separators and
  characters the platforms disagree about become dashes, `.wb` is added), the folder must exist and
  the target must not already be there, so a new project never overwrites an existing one. Cancel
  returns to the start window with nothing written.
- `src/ui/ProjectLibrary.{h,cpp}` — the memory the start window and the shell share.
  `recentProjects()` reads QSettings' `recentProjects`, dropping files that no longer exist and
  duplicates; `noteRecentProject()` moves a path to the front and caps the list at eight.
  Previews are cached in `QStandardPaths::CacheLocation/previews/<sha1 of path>.png`, so no
  sidecar file appears beside a user's document. A cached preview is reused while it is at least
  as new as the project; otherwise the project is loaded and rendered offscreen at 640x400 with
  the real `Camera`, `MeshRenderer` and background colour, so a project saved by an older version
  still gets a real picture. Renders that fail leave the placeholder and log the reason.
- `MainWindow::openProject(path)` is public and is now the one load path: Open..., the start window
  and a command-line file all use it. It offers to save, loads, records the project in the recent
  list and reloads the viewport. `MainWindow::createProject(path)` is its counterpart for a name
  chosen in the start window: it clears the document, writes the empty project at that path, and
  opens it, so the window has a real file name and a recent card from the first moment. `saveDocument`/`saveDocumentAs` record it as well and then call
  `capturePreview()`, which stores `Viewport::grabFramebuffer()` as the new preview; a clean close
  captures once more. A close that discards changes leaves the last saved preview alone, so the
  card cannot show geometry that is not on disk.
- `main.cpp` shows the start window when no file is given and skips it when one is. Only an
  existing file counts: Qt's option values (`-platform xcb`) are not prefixed with a dash and must
  not be mistaken for a project path.

### Verification

```
cmake --build build --clean-first  -> succeeds, no compiler warnings
ctest --output-on-failure          -> 6/6 passed (render_smoke included)
```

Checked on the session's display server, by screenshot:

- empty history -> the start window's dashed "No recent projects yet" state;
- the card grid re-flows with the window: one column at a narrow tile, two or three as space
  allows, the first card flush with the section heading and the New button on the same line;
- two recents -> the valid cube project rendered offscreen, cached and shown on its card, while
  the repository's `projects/1.wb` showed the placeholder;
- a `.wb` on the command line -> the main window opened it directly (Properties reported 6 faces,
  1000 x 1000 x 1000 mm) with no start window;
- New project -> the name/folder prompt, then Create with the defaults wrote `Untitled.wb` at the
  last project's folder (12 bytes, `workbench 5`), opened it with no faces, and put it at the top of
  the recent list;
- Ctrl+S in that window, sent with an XTEST helper against the xcb backend, replaced the 2.8 KB
  offscreen preview with an 80 KB viewport grab, and relaunching showed the new picture.

### Limits

- Previews are rendered synchronously while the start window is built, so eight large recent
  models delay that window by their render time (tens of milliseconds each here).
- A live capture is the centre 16:10 crop of the viewport: a very narrow or tall main window loses
  the sides of its view in the card. The offscreen render frames the whole model.
- A project removed from disk leaves the recent list, but its preview PNG stays in the cache
  directory until the cache is cleared.
- The repository's `projects/1.wb` is a version 3 file the loader refuses ("Line 24: a face could
  not be rebuilt"), so its card is the placeholder. That is the file's age, not this feature.

## Session 112 — the tool gaps closed

Session 111's audit left six gaps. All six are fixed:

- **Offset can be corrected after commit.** `OffsetTool` keeps the face, distance, boundary and
  revision of the offset it just made, the way push/pull does. Typing before the next face pick
  undoes that offset and re-applies the new distance; an unrelated edit in between closes the
  window instead of being undone. `previewDistance` draws the corrected loop.
- **A camera move no longer changes a live drag.** Offset, fillet, rotate and scale now remember
  the last pointer screen position and skip the measurement when a hover refresh was caused by
  orbit, pan or zoom. Push/pull already worked this way. The value stays with the pointer.
- **Drawn lines transform with the selection.** `Document::moveVertices`, `rotateVertices` and
  `scaleVertices` take the selected loose lines and transform them in the same undo step, so a
  mixed selection cannot come apart. The Move tool also picks a drawn line directly, and its
  prompt, preview, floor clamp and distance path include it. Rotate and Scale carry line
  selections through their pivot and reference flows; the scale handles are sized from the
  lines when they are the whole selection.
- **A scale handle crosses its pivot and mirrors.** The handle factor is allowed to go negative
  (with a small dead band at zero), and `Mesh::scaleVertices` accepts a negative determinant.
  The mirrored faces are rebuilt with reversed winding so their normals still point out, and
  `Document` remaps the selection through stable ids because the rebuild renumbers half-edges.
  The Scale tool also re-resolves its selected edges by id after the commit.
- **The circle's side count applies to a typed resize.** `12s` after committing a circle now
  rebuilds that circle with 12 sides when its radius is corrected, not the count it was drawn
  with.
- **The arc accepts a typed bulge.** After the start and end clicks, a typed length sets the
  distance from the chord, on the side the cursor is already on, and commits. It previews while
  typing and is one undo step.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed
```

New `tools_test` cases cover the offset correction and its revision guard, a camera orbit during a
live offset and rotation, line move/rotate/scale with one undo step each, a mirrored scale handle
with outward normals, a typed circle resize with a new side count, and a typed arc bulge.

### Limits

- Mirroring is a whole-face operation: the kernel refuses a negative scale when only part of a
  face's vertices are selected, because that would flip the face against its neighbours.
- The typed arc was checked on the live display (`500` after two clicks left an 18-segment arc);
  the typed offset retry is covered through `OffsetTool` but was not driven live.

## Session 111 — every tool audited, four defects fixed

Read every tool's state machine (`Line`, `Rectangle`, `Circle`/`Polygon`, `Arc`, `Move`, `Offset`,
`Fillet`, `Rotate`, `Scale`, `Tape Measure`, `Text`, `Eraser`, `Push/Pull`), the selection tool's
picking order, the viewport's hover and typed-input routing, and the tests that cover them, then
drove the suspicious paths on `DISPLAY=:1`.

Fixed:

- **The eraser took the face under a drawn line.** `findTarget` checked the face before the loose
  edges, so a line drawn on a plate could only ever erase the plate; the live run reproduced it.
  Loose edges are now picked before the face, with the same hidden-behind test mesh edges use, and
  the face tint is suppressed whenever a line, guide, label, point, or mesh edge is the target.
- **Arc typed input went to push/pull.** `submitMeasurement` had no `Arc` branch, so typing mid-arc
  fell through to the push/pull fallback and answered "Click a face first." It now says "Arc takes
  three clicks; there is nothing to type.", checked in the running window.
- **A fillet refusal stayed on the status line.** Hovering a different edge after a refused radius
  kept the old sentence until the next click. A hovered edge now starts a new attempt and clears it.
- **A refused typed push/pull correction lost its reason.** `resizeLast` discarded the kernel's
  refusal, so the status line fell back to "type a new distance". It now keeps the reason, like a
  refused drag does.
- **Escape during a scale-handle drag left the drag latched.** `resetToolActions` now clears
  `draggingScaleHandle_` along with the tools.

Found and left alone, in rough priority order:

- **Offset has no typed-correction window.** Rectangle, circle, line, and push/pull all let a typed
  value adjust the shape just committed; an offset ends at its click and needs a new face pick.
- **Camera motion re-measures a live drag in offset, fillet, rotate, and scale.** Push/pull guards
  against a hover refresh with an unchanged screen point; the others use the new projection against
  the old cursor position, so orbiting under a still pointer changes the value.
- **Move, rotate, and scale ignore drawn lines.** They carry faces, mesh edges, vertices, and (for
  move) points only; a line in the same selection stays where it is, even though the selection still
  lists it.
- **Scale handles cannot pass the pivot.** The drag factor is clamped to 0.01, so a handle can shrink
  but never mirror through the fixed side.
- **A typed circle radius after commit uses the old side count.** `12s` changes the next circle, not
  the size correction of the last one.
- **Arc has no typed bulge or radius.** Only clicks place the third point.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed
./build/tools_test         -> all checks passed, including two new cases
typing 500 with Arc active -> "Arc takes three clicks; there is nothing to type." in the status bar
```

### Limits

- The eraser and scale-handle fixes are covered by tests and review respectively; only the Arc
  message was exercised on the live display, and the scale-handle Escape fix has no test.
- This was a read-and-exercise audit of the tools, not an exhaustive matrix of every modifier and
  zoom level; the gaps above are what the read and the live pass found.

## Session 110 — the app seen and used on a real display

Session 108's first 1.0 gate — nobody had used it on a screen — was out of date. This machine
runs Hyprland on a 1920x1080 panel with Xwayland on `DISPLAY=:1` and an accelerated AMD Radeon
OpenGL 4.6 context (`glxinfo -B`: direct rendering, radeonsi). Nothing had to be installed or
started. `QT_QPA_PLATFORM=xcb ./build/workbench` opens a normal window there, and `grim`/`import`
can grab it.

Exercised with a real pointer and keyboard, not through tools or probes:

- The canvas draws: shaded solids, black edges, the world grid and the coloured axes, with the
  grid staying put while the camera orbits and zooms (middle-drag orbit, wheel zoom).
- The whole draw loop: Rectangle with a typed `2000,1500`, Push/Pull with the live `0 mm` cursor
  label and a typed `800`, a valid six-face solid, Select, Properties, Delete (6 → 5 faces) and
  Ctrl+Z back to six.
- Snap and hover feedback: face highlight under Push/Pull, "Midpoint" and "On Edge" inference
  chips, the green anchor dot, the blue selection highlight.
- Chrome and dialogs: File/Settings/Help menus, the unsaved-changes modal, and all three
  Preferences pages (camera speeds with working spin arrows, display toggles, the key table).

### Fixed: face area read a thousand times too large

The Properties panel showed `3000000000 mm²` for a 2000 x 1500 face, which is 3 m² = 3,000,000 mm².
`PropertiesPanel::area` divided by the square of the length scale and then handed that value to
`wb::formatNumber`, which divides by the *length* scale again — two conversions where one belongs.
New `wb::formatArea(squareMetres, unit)` owns the square conversion and the `²` suffix, and both
`formatNumber` and `formatArea` share one `formatValue` for rounding and zero-trimming. The panel
now calls it. Verified in the running window: the same face reads `3000000 mm²`, an inch project
reads `1550.003 in²` for one square metre, and `units_test` pins both.

### Verification

```
cmake --build build                          -> succeeds, no compiler warnings
ctest --output-on-failure                    -> 6/6 passed
DISPLAY=:1 QT_QPA_PLATFORM=xcb ./workbench   -> window maps, canvas draws, core loop works
grim -g "<window>" shots                      -> grid, axes, solid, labels, menus, Preferences
```

### Limits

- The window was tiled at 761x520 by the compositor, so the canvas was cramped and the Properties
  panel covered part of it. Every check above was still made against the live window; nothing was
  resized by hand because the Hyprland build's Lua dispatcher rejected the usual `dispatch`
  arguments.
- One pass, not a regression suite: arc, offset, fillet, rotate, scale, tape measure, text, groups,
  components, save/open and X-ray were not driven with the mouse. Their coverage remains the test
  binaries.
- The run used Xwayland (`QT_QPA_PLATFORM=xcb`); a native Wayland run also launched and drew, but
  was not scripted.
- `docs/STATUS.md`'s earlier note that the area conversion was fixed described the square-scale
  change without noticing the second division inside `formatNumber`; this session is the correction.

## Session 109 — a drawn line is an entity the selection can take

Picked up unfinished work found in the tree: `infer` had a `pickSegment`/`closestPointOnSegment`
and `Document::Selection` had a `segments` list wired into delete and undo, but nothing ever filled
it. A line drawn outside the mesh — on the ground, or on a face without reaching its boundary —
could only be removed with the eraser (and not at all when it lay on a face, because the eraser
checks the face first). It is now first-class geometry.

- `SelectionKind::Segment` and `SelectTool::hoveredSegment()`; `SelectTool` picks a drawn line
  after edges and **before the face**, so a line lying on a surface is reachable rather than always
  losing to the surface behind it. A component edit leaves drawn lines alone, like points.
- Click, Shift-click and box select take drawn lines (`Selection::segments` was already reconciled
  through undo and consumed by `Document::deleteSelection`). The hover and selection highlights
  draw the line in the overlay, in the same teal/blue as the other entities.
- The context menu reports "Drawn line selected" and treats the line like the other kinds for its
  Delete/Move entries. The Properties panel counts the lines in the Summary and measures a single
  one (length, start, end); its selection bounds and multi-selection total length include them.
- Fixed the aggregate initialisations this exposed: every `Selection{...}` now names all five
  lists, so the warning-free build holds.

New `tools_test::drawnLinesCanBeSelectedAndDeleted`: a line on the ground is hovered, selected,
and deleted, then restored by undo; a line drawn on a plate stays loose, is picked before the face,
and the plate survives its deletion; a face and a drawn line selected together are deleted in one
undoable step. Boundaries: a tool that only works from faces (push/pull, offset) still ignores a
selected line, and Move does not carry one — moving drawn lines would need `Document` support that
the interrupted feature did not start.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
./build/tools_test         -> all checks passed
```

### Limits

- No display server: the overlay highlight, context-menu labels and Properties rows are compiled
  and reviewed, not seen. Picking was checked through the tools with the camera these tests use.
- A drawn line is picked before the face behind it at any zoom; the 10 px pick tolerance is the
  same one mesh edges use, so a very short line still needs a precise click.

## Session 108 — is this 1.0? (review only, nothing changed)

Asked to check the project's state and judge readiness for 1.0. No code was touched. The v1 scope in
PROJECT_GUIDE §2 was read against `src/`, the suite was run, the binary was started, and the things
a release needs outside the code were looked for.

**Verdict: feature-complete for the declared v1 scope, not release-ready.** Four gates, in order:

1. **Nobody has used it on a screen.** Every session has run without a display server: the canvas
   under `QT_QPA_PLATFORM=offscreen` gets no `QOpenGLWidget` surface, and the window grabs (session
   96) show chrome with a blank canvas. Mouse feel, picking under a real context, cursor labels,
   dialogs and menus have only been exercised through tools, the camera and probes. This is the one
   gate that no amount of headless testing closes.
2. **Push/pull still refuses three ordinary shapes** (first three items under `Next up`): the second
   half of a divided top cannot reach a step's height, a push cannot sweep a wall through a cap, and
   a face of a solid cannot be pushed into it as a recess. The first is a core modelling move.
3. **There is no release surface.** `CMakeLists.txt` says version 0.1.0, there is no LICENSE, no
   `install()`/CPack target and no packaging; CI (`.github/workflows/ci.yml`) builds and tests Linux
   only, and `main` is 7 commits ahead of `origin/main`, so none of that CI has ever run on it.
4. **Two documented capability gaps** that a 1.0 buyer would notice: no scale handles (mouse scale is
   uniform; per-axis factors are typed only) and two fillets meeting at a corner share a face instead
   of blending.

What is solid: every tool in the v1 table exists plus arc, offset, fillet, rotate, scale and
components; 1,482 assertions across five test binaries (304 kernel, 1,044 tools, 53 camera, 55 io,
26 units) plus the render check; a warning-free build under `-Wall -Wextra -Wpedantic -Wshadow`;
and docs that keep up with the code.

### Verification

```
cmake --build build                     -> exit 0, no warnings
ctest --output-on-failure               -> 6/6 passed
QT_QPA_PLATFORM=offscreen ./workbench   -> runs, killed after 6 s (exit 124), no log output
git status -sb                           -> clean, main ahead of origin/main by 7
```

### Limits

- The offscreen launch proves the window builds and the event loop runs; it cannot prove the GL
  canvas draws, because the platform plugin gives the widget no surface.
- The assertion count is `grep`, not a coverage measurement; nothing here says which code paths the
  tests miss.

## Session 107 — a fuller Properties panel, and a vertical drag you can leave

### The Properties panel says more

`PropertiesPanel` was two labels: a count line, or the measurements of one selected entity. It now
has a Selection half and a Model half.

- **Selection** names what is held by kind ("2 faces, 1 edge") and measures it: total face area and
  total edge length for a multi-selection, the selection's extent, and how far below the ground it
  sits. A single face adds its side count, its openings, its normal and the group or component it
  belongs to; a single edge keeps its length and both endpoints and now says how many faces lie on
  it; a single vertex says how many faces meet there.
- **Model** lists faces, edges, vertices, drawn lines, guides, points, labels, groups and
  components, the model's overall size, the project unit as "mm (1 m = 1000 mm)", and the
  component being edited.
- The counts that used to sit under "Nothing selected" moved into the Model rows; an empty selection
  now shows a one-line hint instead. Rows are a two-column grid, so the numbers line up, and every
  value is selectable text.

### A vertical drag is a choice, not a latch

Session 106 gave the vertical axis both directions of pointer travel but latched it until the
button came up. Two changes:

- The height **rounds to the project unit** — 1 mm in a millimetre document, 1 m in a metre one —
  so a lift lands on a whole step rather than 0.8547 m. `Viewport` passes the step
  (`MoveTool::setHeightStep`, set when the tool is armed and when the unit changes); a geometry
  snap still wins, so landing on a corner stays exact.
- The axis is **released** when the drag turns clearly sideways over empty ground (sideways travel
  more than 12 px beyond the vertical travel), so the pointer can change its mind and go back to
  sliding at the height it started from. While a corner, midpoint, edge, point or guide is under the
  cursor the lift stays, because that is where those targets sit.

`tools_test`'s Move block now sets a 5 cm step, checks the rise is a whole multiple of it, drags
240 px sideways and checks the axis is released with the base's height. The first attempt released
on total sideways travel alone and broke `liftSnapsToAnotherCorner` — a corner off to the side is
exactly the case the lift exists for — which is why a geometry target holds the axis.

### Verification

```
cmake --build build        -> succeeds, no warnings
./build/tools_test         -> all checks passed
./build/kernel_test        -> PASS
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

### Limits

- No display server here: the panel's layout was compiled and reviewed, not seen. Its numbers come
  from the same document data the viewport reads.
- The height step is the project unit, not a view-relative grid, so a very large unit makes vertical
  moves coarse; a typed distance is always exact.
- Releasing needs sideways travel over empty ground. A lift aimed at geometry keeps the axis until
  it is dropped, which is deliberate but means the pointer can feel held while a snap is lit.


## Session 106 — a vertical drag moves the selection vertically, both directions

Reported again: moving the pointer vertically still took the object closer or further. Session 104
had fixed the upward half of it; measured, the downward half was still the ground plane.

A 2 x 2 x 2 box, grabbed on its top, pointer moved 40 px (`build/probe/move_probe.cpp`, not
committed; plan is the distance moved across the ground):

```
gesture                  before                            after
straight up, 40 px       lift, plan 0.000 m, +0.855 m      lift, plan 0.000 m, +0.855 m
straight down, 40 px     slide, plan 1.750 m               lift, plan 0.000 m, 0.000 m on the ground
down and right, 40/40 px slide, plan 1.854 m               lift, plan 0.000 m, 0.000 m
up and right, 40/40 px   lift                              lift
right, 40 px             slide, plan 0.799 m               slide, plan 0.799 m
```

The gate in `MoveTool::hover` compared only upward travel, so a downward drag fell through to the
ray-meets-ground path — which is exactly the "pointer down the screen = object toward the viewer"
behaviour. It now compares the absolute vertical travel: a drag taller than it is wide belongs to
the vertical axis through the base in either direction. The floor clamp below is what keeps a
selection that is already on the ground: the target stays at the base instead of sinking.

`tools_test`'s Move block now drives screen deltas rather than world points, so the gesture is
pinned: 40 px down reports `lifting()`, the target keeps the base's x and y, and a grounded
selection keeps its z; 60 px sideways still slides with its height held.

### The trade this makes

Vertical pointer travel always means height now, so dragging down the screen no longer pulls
something toward you. Moving along the ground in depth is a drag across the screen, an arrow-key
axis lock, or Ctrl (which stays the free move and the only way below the ground). That follows from
the report, but it is a behaviour change worth knowing: a user who dragged straight down to bring
an object nearer will find it stops instead.

### Verification

```
cmake --build build        -> succeeds, no warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

### Limits

- Not seen on a screen (no display server here): the gestures were measured through the tool and
  the camera in screen space, and the status line is compiled only.
- The latch is still 2 px and still latches for the rest of the drag, so a drag that starts
  vertically stays vertical even if it later moves sideways more. That is deliberate (unlatching
  mid-drag would make the object jump back to the ground plane) and is the same rule as before.
- A vertical drag on the ground measures nothing: the object is clamped, and the status line reads
  0. Ctrl or the Up lock is how to take it below.

## Session 105 — push/pull probed, two real defects fixed

Asked to go through push/pull across scenarios and make it hold up on faces and objects. A
scenario probe (`build/probe/push_scenarios.cpp`, not committed) drives the kernel directly: 154
checks over cube grows and shrinks, pushes onto the far face, sub-epsilon and millimetre
distances, twenty alternating pushes, a split top, a hole in a box top, a free plate with a hole,
L prisms, stacked Ctrl volumes, rotated boxes, triangles and 24-gons. Every scenario checks
`validate`, free half-edges, face counts, volume and surface area.

### Fixed: a ring cut into a solid was pushed into an open, duplicated shell

A 4 x 4 x 1 box with a 1 x 1 opening cut in its top, then the ring pulled up 0.5 m:

```
before:  V=28 E=40 F=16 free=8  volume 28.50  area 73.0
         (copied base rim free inside the solid, the old ring left under its own collar)
after:   V=20 E=32 F=15 free=0  volume 23.50  area 58.0
         (16 m3 box + a 15 m2 ring raised 0.5 m; the opening is kept through the cap)
```

Cause: a ring whose boundary edges are already stitched to a solid took `extrudeFaceDetached`,
which copies the whole boundary first. The copy left eight free half-edges, left the original ring
in place under the collar, and counted the ring's plane twice. A stitched ring now goes through
`extrudeFaceStep`, which was extended from one loop to all of them: walls stand on the outer
boundary *and* around the opening, the cap keeps the opening, and the source face leaves the
surface, so the neighbours keep their shape. New `kernel_test::testRingTopPushesIntoCollar` pins
the counts, the closed rim, the volume and a second push of the ring cap.

Fixed with it: `extrudeFaceStep` rebuilt every other face from its outer loop only, so a step
anywhere in a model silently filled every hole in it. It now carries each face's holes through
the rebuild.

### Fixed: a refused pull threw the gesture away

`PushPullTool::applyDistance` reset the tool on refusal, so a pull that was too deep put the user
back to "click a face" and they had to start the drag again from zero. The pull now stays live,
`prompt` says why ("the faces beside it would fold over at that distance"), and the next pointer
movement clears the sentence and resumes measuring. Passing a distance that fits commits the same
drag. New `tools_test::aRefusedPullKeepsTheDrag`: a 2 m box, the top pushed 2 m down (refused with
`NeighbourWouldFold`), the face still held, the document unchanged, then 0.5 m commits.

### Found, not fixed: the second half of a divided top cannot rise past a step

After one half of a top becomes a step, pushing the other half up is refused with
`NeighbourWouldFold` — at *any* distance that reaches or passes the step's height, not just when
it would fold. Measured on a 2 x 2 x 1 box split down the middle, left half raised 0.5 m:

```
right half +0.5 m -> refused (the dividing wall would collapse to nothing)
right half +0.1 m -> works (the wall shrinks)
```

The wall between the two halves has to collapse, or be split where it meets the step's cap, and
neither exists in the kernel. That is a real operation — "meet a neighbour" — not a guard to
loosen: moving the face alone would leave a zero-area quad or a wall sticking through the cap.
It is first in `Next up`, ahead of the blend surface.

### Behaviour confirmed, no change needed

- Pushing the top exactly onto the far face, or a wall onto the far wall, is refused and the mesh
  is unchanged (the collapse case above, in its simplest form).
- Sixty-digit distances are not "almost zero": lengths between `kGeometryEpsilon` and 1 mm work
  and leave a valid solid.
- Twenty alternating +0.1 / -0.1 pushes on one face keep six faces, a closed rim and the original
  volume.
- A rotated (30 degree) box, an L prism, a triangle and a 24-gon all push correctly — the prism
  and the polygon checks cover the unstitched path and the wall-per-edge counts.
- A *free* plate with a hole, pulled at one face, leaves an open shell by construction: it is a
  surface, not a solid. Only validity is meaningful there and it is valid.
- A Ctrl volume still stands on its face with four free half-edges at its base (session 75's
  limit). Growing its side wall builds a step on the volume and keeps that rim; closing it would
  mean putting two faces on the plane beneath, which the format cannot save.

### Verification

```
cmake --build build                     -> succeeds, no warnings
./build/kernel_test                     -> PASS (testRingTopPushesIntoCollar included)
./build/tools_test                      -> all checks passed (aRefusedPullKeepsTheDrag included)
ctest --output-on-failure               -> 6/6 passed
build/probe/push_scenarios              -> 154 checks, 5 known-limit failures (all listed above)
```

### Limits

- No display server here: the status-line sentence and the preview are compiled, not seen. The
  kernel results and the tool state are checked directly.
- The probe stays in `build/` and is not part of the repository; the two regression tests carry the
  findings that matter.
- Pushing a face *past* a neighbouring face (a wall through a cap, or a half through a step) is
  still refused rather than split. That is the one structural gap left in the tool.


## Session 104 — an angle you can see and hit, and a move that goes where the pointer goes

Requested: Rotate should read out its angle on the canvas like Line and Push/Pull, and snap to
quarter and half turns; Move should take the selection up and down when the pointer moves
vertically, instead of sending it further away.

### Rotate

- `RotateTool::hover` snaps the pointer's angle to a **quarter turn** when it is within 4° of one,
  so 90°, 180° and 270° are exact by hand and every angle in between turns freely. A first pass
  snapped to 15° steps as well; that was too many stops and made ordinary turning stutter, so the
  finer steps were removed. The preview rotates to the snapped angle, so the turn, the status line
  and the readout cannot disagree.
- `Viewport::paintGL` draws the angle at the cursor while the pivot is held, in the same label
  style as the line's length and push/pull's distance, trimming a trailing `.0` (`45°`, `47.5°`).
- Measured through the tool: a hover at 89.1° gives exactly 90°, one at 178.6° gives 180°, and
  hovers at 79.5° and 74° stay where they were, so the finer steps are gone. The new checks live in
  `tools_test::rotateAndScaleSelection`.

### Move

- The lift gate used to need a drag more than twice as vertical as sideways, so an ordinary upward
  drag stayed on the ground plane and the selection went deeper. It now engages once the upward
  travel is at least the sideways travel: the pointer's own vertical movement raises the selection
  along the blue axis through the base. A drag that comes toward the viewer still slides, at the
  height it started with.
- The closing check in `tools_test::moveIsNotCapturedByAWorldAxis` was rewritten to the new rule:
  a drag straight up reports `lifting()` and a target above the base, and a drag toward the viewer
  keeps the base's height.

### Behaviour worth knowing

- The lift takes the base's column, so a long diagonal drag that climbs more than it slides is a
  lift rather than a slide. Sliding is still a drag across the screen, and Ctrl remains the free
  move for anything that has to go sideways *and* up at once.
- Move's vertical travel is still taken from the vertical axis through the base, so the height per
  pixel depends on how far the axis is from the cursor ray: close to the axis it is fine, far down
  a long axis the same pixel moves further. Typing a distance remains the exact way.

### Verification

```
cmake --build build        -> succeeds, no warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

### Limits

- No display server here: the cursor label is Qt paint code, compiled but not seen. The snapping
  and the move rule are checked through the tools and the camera.
- Rotation snapping is measured in degrees, not screen pixels, so on a very short lever arm the
  4° window is a few pixels wide; with only quarter turns left, that is four stops per revolution.

## Session 103 — a display setting lives in Preferences only

Reported: the Settings menu repeats what Preferences already offers. It did — X-ray, Reference
Lines and Cursor Dot were checkable menu items *and* the Display page of the dialog.

### Changed

- The three menu items are gone; Settings now holds Preferences (Ctrl+,) and nothing else.
- Their `QAction`s stay alive but are no longer added to a menu: they are added to the window, so
  Ctrl+Shift+X still toggles X-ray, and they still carry the check state the dialog reads and the
  settings file stores. Nothing in the load/save/edit paths moved.
- The Preferences checkbox now names the shortcut ("X-ray: draw faces as glass (Ctrl+Shift+X)"),
  since the menu no longer advertises it, and the Display note says what OK does instead of
  claiming the two places stay in step.
- `docs/USER_GUIDE.md` points at Preferences -> Display for X-ray, reference lines and the cursor
  dot.

### Not added

Nothing important turned out to be missing from Preferences. The other menu entries are commands
(zoom extents, reset view, panels, perspective/parallel) rather than settings, and a toggle that
has no feature behind it yet would be new behaviour, not a moved setting — worth asking for
separately.

### Verification

```
cmake --build build        -> succeeds
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

### Limits

- No display server here, so the menus and the dialog were compiled, not seen. The removed items
  are the only three statements that added them, and the actions are referenced by the same
  load/save/edit code as before.

## Session 102 — four pending items closed

Asked to work through the pending list. Four items are done, one was already done and one was
settled by measurement.

### The eraser takes a guide before the face behind it

Guides were picked last, after faces, so a guide lying across a surface could never be removed —
the click always took the face. `EraserTool::findTarget` now checks guides where a label is checked,
before the face, with the same 8 px reach a drawn line gets. New
`tools_test::eraserErasesAGuideInFrontOfAFace`: a guide across a 4 x 4 face is picked, erased and
undone, and the face survives.

### A lift lands on a face

`MoveTool::hover` treated a face under the cursor as "no target" while lifting, so the selection
could only be set down on a corner, midpoint, edge, point or guide, or with a typed height. A face
is now a landing surface: the vertical line through the base is intersected with that face's plane
and the selection stops there, still directly above its base. The ground-plane height hold that
follows a move now skips a target that already has its own height (`geometryTarget`) — without that
it flattened the landing back to the base's height. New `tools_test::aLiftLandsOnAFace`: a plate on
the ground, a shelf 3 m up, a drag up the column to lock the lift, then a hover on the shelf; the
target is (2, 2, 3) and the commit puts the plate on it.

### A refused push/pull says why

New `wb::PushPullRefusal` (`None`, `InvalidFace`, `NoDistance`, `NeighbourWouldFold`,
`SweepsIntoNeighbour`, `LandsOnFace`, `RecessNeedsFloor`, `FaceHasOpening`, `RebuildFailed`).
`Mesh::extrudeFace`, `extrudeFaceStep` and `extrudeFaceDetached` take an optional out-parameter and
name the guard that said no; `Document::extrudeFace` forwards it; `PushPullTool` keeps the reason
after the tool resets, and `prompt()` returns a sentence in the same voice as the fillet reasons.
The typed path in `Viewport` no longer throws that sentence away. New
`tools_test::aRefusedPushSaysWhy`: pushing a box top through the box is refused, the status line
says "refused" and names the fold, and the box still has six faces.

### The below-ground note was already outside the prompts

Item 5 turned out to be done: `Viewport::updatePrompt` appends "selection is N below the ground"
outside the tool switch, so it is reported for the selection with no tool active. No change.

### The recess under a drawn shape already works

Item 3's premise no longer held: `build/probe/push_probe.cpp` pushes a 1 x 1 square drawn in a 4 x 4
face down by 0.5 m and gets 11 valid faces. What is still refused is a face **of the solid** pushed
into it, where its neighbours would fold; that stays as item 2 in Next up.

### Deferred

Item 1, a blend surface where two fillets meet, is real modelling work — carving a patch between two
rounded strips — and was not started here. It stays first in Next up.

### Verification

```
cmake --build build        -> succeeds, no warnings
tools_test                 -> all checks passed (three new cases)
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

### Limits

- Not seen on a screen (no display server here): the eraser and push/pull sentences are checked
  through the tools and the document, not in a live window.
- The lift's landing face is the one under the cursor; a face behind another follows the usual
  hidden-geometry rule and needs X-ray, like every other pick.
- A refused push/pull now names the reason but does nothing about it: the fold case still does not
  build a step.

## Session 101 — the grid is locked to the world again

Reported again: the grid still moves with every draw and every push/pull, after session 98's fix.
Reproduced by drawing the same frame with two different render references and counting the pixels
that change.

### The two remaining causes

Both came with the camera-relative renderer (session 93) and were masked while the plane sat at the
wrong height:

- **The pattern was anchored to the reference.** The fragment shader computed
  `fract(world / spacing)` from reference-relative coordinates and never added the reference's own
  phase inside a cell. At the world origin that phase is zero, so the grid looked world-locked;
  anywhere else the lines were pinned to the model's bounds centre, and every edit that moved that
  centre slid the whole pattern. A reference at (0.37, 0.23) moved **268,877 of 1,024,000 pixels**
  at a 4 m view.
- **The axes were a kilometre long.** Their world coordinates (±1000 m) were offset by the
  reference in the vertex shader's f32, and at a close view the pipeline had to clip them; the
  clipped end of a line that long lands on a different pixel when its far endpoints move. At 0.05 m
  from the origin a reference shift moved 1,599 pixels, every one of them in the two columns the
  blue axis occupies.

### Fixed

- `Grid::draw` computes the patch's corner and its phase inside a minor cell and inside a major cell
  in double, and the shader works with `(world - corner) / spacing + phase`. The pattern is locked
  to the world grid again, and the coordinate stays a few hundred cells wide, so f32 has the
  precision the antialiased edges need. The patch is still centred on the ground point under the
  view, which is what the fade measures from.
- The axes are now segments that follow the view (the patch's own reach) and are offset by the
  reference in double on the CPU; the vertex shader no longer subtracts a kilometre-scale origin.
  The colours and the "infinite" look are unchanged.

### Verification

New `render_smoke` case: one camera, seven references (zero, off the axes, at a box centre, each at
4 m and at 0.05 m, plus two frames with no axes in view), and no pixel may change by more than
30/765 with at most 1% of the frame differing.

```
before: 268877, 278164 px differ at 4 m; 4156, 1280 px at 0.05 m
after:  0, 1, 1, 23, 60, 93, 1 px differ, none of them a moved line
cmake --build build        -> succeeds
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

The first attempt at the corner change also moved the patch's centre away from the fade centre,
which blanked half the patch in three existing grid cases; the patch is centred on the focus again
and those cases report 0 blank rows.

### Limits

- Not seen in a live window (no display server here); every frame was checked through the FBO.
- The axes are finite now: they stop at twelve view heights from the ground point under the view.
  That is well outside the frame at every zoom, but they are no longer a kilometre long.
- A line lying exactly on a pixel boundary still lands on one of the two columns; that is
  rasterisation, not the grid moving. The test's close-up cameras are nudged off the origin so they
  do not sit on that boundary.

## Session 100 — why push/pull refuses a face between other geometry

Asked to check the report that faces "in between other objects" sometimes do not extrude.
Reproduced with the kernel driven directly (`build/probe/push_probe.cpp`, not committed) and traced
through a copied `mesh.cpp` that prints each branch and guard.

### What was found

- A 4 x 4 slab with two 1 m walls on top, the 4 x 2 floor between them stitched on all four sides
  (16 faces, valid). Pushing that floor up: +0.1, +0.5 and +0.9 m all succeed and move the face,
  stretching the inner walls; **exactly 1.0 m, 1.1 and 2.0 m are refused**. The trace names the
  guard: `neighbourEffect` becomes `Flip` at 1.0 m, and `Mesh::extrudeFace` returns -1 for a flip.
  Raising the floor lifts the inner walls' bottom edges, so at the walls' own height those quads
  would turn over. Refusing is correct; the surprise is where the boundary sits.
- Pushing that floor **down** by 0.3 m works (`NeighbourEffect::None`, the walls stretch downward).
- A plate with a box standing on its top face refuses every push of that top face: the cap would
  pass through the box. Correct, and a different guard.
- A square drawn inside a larger face pushes both ways (up makes a step, down a recess), so a face
  that only *shares a plane* with others is fine; the refusal is about shared **edges** whose
  neighbours cannot follow.
- Why it feels intermittent: the same gesture works at 0.9 m and fails at 1.0 m, and the tool snaps
  the distance onto parallel faces (`snapToParallelPlane`, `measureToFace`), so pulling "level with
  the walls" lands exactly on the refusing value.
- It is also silent: `PushPullTool::applyDistance` resets the tool on refusal and `prompt()` then
  returns the idle sentence, so nothing tells the user why the face did not move. The fillet tool
  got named refusals in session 94; push/pull has no equivalent.

### Verification

Nothing was changed. `cmake --build build` clean and `ctest --output-on-failure` 6/6 still hold;
the findings come from the probe above, run both against the current `mesh.cpp` and against a
patched copy that tightened `faceCoveringLoop` (which did **not** change the flush case, ruling that
guard out). Session 99's next-up item is now item 6.

### Limits

- Kernel-level only, no window: the dialogue's behaviour around these refusals (the prompt text the
  user sees) was read, not observed.
- The probe's first channel was hand-built from polygons with inconsistent winding, so it was not
  stitched and measured the free-face path instead; the numbers above come from the version rebuilt
  from a box with `splitEdge`/`splitFace`.

## Session 99 — the push/pull distance actually shows

Requested: the push/pull should read out its distance while extruding, like the line tool reads out a
length. Session 95 had already written that readout, and `docs/USER_GUIDE.md` documented it, but it
never appeared in the viewport.

### Cause

The label was drawn inside the block shared with the snap label, which runs only when
`snap.valid`. `Viewport::activeSnap()` deliberately returns an empty snap for push/pull ("push/pull,
rotate and scale have no snap marker"), so `showPushPullMeasurement` was true and the surrounding
`snap.valid` gate was false for every frame: the readout was unreachable code.

### Fixed

- `paintGL` now has one `drawCursorLabel` lambda for both readouts: the same dark box, coloured
  edge and cursor offset, so the line length and the push/pull distance cannot drift apart.
- The snap/length label keeps its `snap.valid` gate. The push/pull readout is drawn on its own
  condition — a live face — at `cursorPosition_`, in the overlay ink the push/pull preview uses.
  It follows the typed distance as well, because typed input goes through `previewDistance` and so
  through the same `offset()`.

### Verification

```
cmake --build build        -> succeeds
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

### Limits

- Not seen on a screen (no display server here, and `QOpenGLWidget` gets no surface under the
offscreen platform), so this path is compiled and read, not observed. The old gate is the proof it
could not have been showing: `activeSnap()` returns an empty snap for push/pull by design.
- The readout appears once a face is picked, which is when there is a distance to report; hovering a
  face with nothing picked still shows only the face highlight.

### Still open: the grid moves during an edit

Session 98's fix is measured and correct — the plane really was drawn at the reference's height —
but the report stood. Session 101 found and fixed the two remaining causes (the pattern's missing
cell phase and the kilometre-long axes), both of which are reference-dependent, which is why every
edit moved the grid.

## Session 98 — the grid stays on the ground

Reported: the grid visibly changes with every draw and every push/pull.

### Cause

Since session 93 the render path is camera-relative. `Grid::draw` built its patch around
`focus - reference` in XY, but emitted `z = 0` for the plane while the view matrix was built around
the reference too, so the ground was drawn at world `z = reference.z` instead of `z = 0`.
`Viewport::rebuildModel` sets that reference to the document's bounds centre, so the plane's height
followed the model's vertical centre: drawing flat on the ground left it near zero, and the first
push/pull that raised the bounds centre hoisted the whole grid with the model. Measured on the same
frame with the reference 1.5 m up (a 3 m solid), 182,883 of 1,024,000 pixels moved — 18% of the
view.

### Fixed

- The plane's vertex shader takes `uPlaneZ`, the ground's z in reference-relative space, and
  `Grid::draw` sets it to `-reference.z`. The patch is the world ground again whatever the
  reference's height is; the XY pattern and the fade were already reference-relative and are
  unchanged.
- New `render_smoke` case: the same camera drawn with the reference at zero and 1.5 m up must give
  the same frame (at most 1% differing pixels).

### Verification

```
cmake --build build        -> succeeds
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

The new case reports 182,883 differing pixels before the change and 2 after (rounding).

### Limits

- Not seen in a live window (no display server here); the frame was checked through the FBO.
- Shot through the widget's own paint path this would be one frame's difference; the fix is in the
  grid's vertex shader, so nothing in the model, picking or the camera changed.

## Session 97 — the local documentation commit joins upstream

`main` carried one commit of its own (session 82's note that the earlier history reconciliation was
clean and that the checks were re-run) while `origin/main` had gone on to session 96. Merging the
branch conflicted in this file only: both sides rewrite the header and add a section at the top, so
there is no line order that keeps both. Resolved by taking upstream's file, which is a superset of
everything else here, and recording the merge in this section instead of the older note; the
session 82 correction it carried still holds (the render check gets a GL context and the suite is
6/6, not the 5/6 recorded on the branch that could not open one). Nothing outside this file
conflicted, and no code was touched by the merge.

### Verification

```
cmake --build build        -> succeeds
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

## Next up (not started)

1. **A push that sweeps a wall through a cap is refused.** A wall that lands flat on a step now
   meets it (session 116), so the second half of a divided top rises to the step's height and the
   two caps become one face. A push *past* a neighbouring face still has no split: that wall has to
   be cut where it crosses the cap, which is the other half of "meet a neighbour". Measured in
   session 105 on a 2 x 2 x 1 box: +0.1 works, +0.5 now meets, and higher is refused.
2. **No blend surface where two fillets meet.** A second fillet on an edge that ends at a rounded
   corner goes through only while its radius fits the first fillet's arc segments, and the corner is
   then a shared face rather than a rounded patch. Larger radii are refused, and now say so.
   Sessions 87 and 94.
3. **A recess on a stitched face.** A face drawn inside another does push down (session 102 measured
   a 0.5 m recess as 11 valid faces), but a face of the solid itself pushed into it is still
   refused: its neighbours would fold, and only a forward step is built. A recess needs walls that
   drop into the solid and a floor that follows. Sessions 100 and 102.

## Session 96 — one look for the whole window

The side panels and the floating tool palette already had a palette of their own (#f7f9fc cards,
#273449 ink, #d7dfea borders, the tool blue #3a60a8), but the menus, the status bar, the strip
under the canvas, buttons, group boxes, lists and scroll bars were still platform defaults.

- New `src/ui/AppStyle.h/.cpp`: `applyAppStyle(QApplication&)` sets one application stylesheet
  built from those colours, called from `main.cpp`. The panels and palettes keep their local
  stylesheets, which still win where they apply; this is the floor under them.
- Menus and the menu bar: white with the panel ink and a blue-grey selection. The status bar and a
  new `#bottomBar` strip (units and measurements) are white with a hairline top border, so the
  strip reads as chrome instead of floating on the drawing.
- Buttons: soft blue-grey with 7 px corners and an accent border on the default button. Group
  boxes: white cards with a 10 px corner and the title in the margin, which is what the
  Preferences pages needed. Lists, tables, headers and scroll bars: white fields, hairline
  borders, slim rounded handles.
- Among inputs, only the plain text fields (`QLineEdit`, `QKeySequenceEdit`) are restyled. Styling
  a spin box or combo box field drops its sub-control arrows unless each arrow is supplied as an
  image; the first rendered check showed the camera speed boxes with no step buttons at all, so
  those two keep the platform's look.

Seen, not assumed: `build/probe/prefs_probe.cpp --styled` renders the Preferences pages, and
`build/probe/ui_probe.cpp` renders the whole window (it closes the viewport's "could not start"
box, which is what had been blocking the grab). Both were looked at. The first pass caught the
missing spin arrows; the second confirmed the bottom strip, menus and status bar.

Verified: `cmake --build build` clean, `ctest --output-on-failure` 6/6, and the application still
starts under `QT_QPA_PLATFORM=offscreen` and stays up.

Limits: the offscreen platform cannot give `QOpenGLWidget` a surface, so the canvas is blank in
the grabs and only the chrome was seen; no menu was opened, and no dialog was used with the mouse.
A panel can appear at the top left in the first frame of a window that was laid out before it had a
size (the probe showed this); resizing puts it back on the right, and the real window lays out on
show.

## Session 95 — push/pull readout, tabbed preferences, points on edges

Three requests, each with a defect behind it.

- **Push/pull reads out its distance.** The floating cursor label existed only for the line tool.
  It now also shows the live push/pull distance, signed, so a push reads negative; the label is the
  same box in the same place as the line length.
- **Preferences has tabs.** Camera, Display and Key bindings instead of one column. The key tab
  lists every implemented tool with a `QKeySequenceEdit`. Bindings live on the palette actions and
  are saved as `shortcuts/<tool name>` in `QSettings`; a tool with nothing saved keeps the built-in
  key. The tool list and its built-in keys are one table (`kTools`), so the dialog does not carry a
  second copy that can drift, and `MainWindow::applyToolShortcuts` keeps tooltips in step. The
  pages are a list down the left side (`QListWidget` plus a `QStackedWidget`) rather than a tab bar,
  so the names read horizontally and another page costs one row of a list that scrolls instead of a
  slice of the dialog's width. The page list is styled with the tool palette's blue for hover and
  selection; the dialog was rendered offscreen (`build/probe/prefs_probe.cpp` writes
  `prefs_page0..2.png`) and looked at, which removed a first-row highlight on the key table that
  read as a selection.
- **A point a line leaves on an edge is real geometry.** `Document::addEdgeInternal` now splits any
  mesh edge that a drawn endpoint lands on, even when the line itself adds nothing (a piece of an
  existing edge), and returns "changed" so the split records its own undo step. `Mesh::eraseSplitVertex`
  is the inverse: a vertex that is the shared end of exactly two collinear edges with the same two
  faces is removed and the halves join; anything else is refused. `Document::deleteSelection` uses it
  after dissolving the line through the point, and, when there is no line, in place of the old
  "remove the faces around the vertex" fallback.

Measured with `build/probe/onedge_probe.cpp` (not committed). Before: a line from (0,0,2) to
(2,1,2) left no vertex at the point, clicking there selected the whole edge, and erasing it took the
box from 6 faces to 4. After: the point is a vertex, selecting it selects that vertex, and deleting
it heals the box to 6 faces and 8 vertices. In the collinear case (a to a point on the edge a sits
on) only the split remains, and deleting it gives 6 faces / 8 vertices instead of 4 / 8.

The dialog was driven through `build/probe/prefs_probe.cpp` (not committed): it prints the tabs
(Camera, Display, Key bindings), the key table, and a read-back of the settings after rebinding a
tool to Ctrl+L.

New tests: `kernel_test::testErasingASplitVertex`, `tools_test::pointOnAnEdgeSurvivesAndDeletes`,
and the reworked `tools_test::lineAlongAnEdgeDoesNotDuplicateIt` (a whole edge still changes
nothing; a piece of a boundary now leaves its two points and is undoable).

Verified: `cmake --build build` clean, `ctest --output-on-failure` 6/6, and the application starts
under `QT_QPA_PLATFORM=offscreen` with no errors in its log.

Limits: no display server here, so the push/pull label and the tabbed dialog were not seen on a
screen; their logic was checked through the two probes. The eraser still cannot target a vertex, so
a point on an edge is deleted through selection (click, then Delete), not by clicking it with the
eraser.

## Session 94 — fillets say why they were refused

The last open item from session 92: a second fillet at a corner that is already rounded. Probing it
properly changed the finding, and the kernel now reports every refusal.

- The second fillet is **not** always refused. On a 1 m box, filleting the vertical edge at (1, 0)
  with radius 0.2 and then the top edge of the +X wall: radius 0.5 is refused, radius 0.05 goes
  through and leaves a closed, valid 14-face mesh, with the first fillet's strip quad serving as the
  end cap.
- The refusal recorded in session 92 was the radius check. A fillet's arc segments are short
  (`radius * pi / 2 / segments`, 0.0785 m at radius 0.2), and a second radius above that fails
  `d >= lenPrev...` before the corner topology is looked at. The topology refusal recorded in
  session 92 is the other end of the same case; both are real.
- `wb::FilletRefusal` (new) names the reason for every `-1` in `Mesh::filletEdge`: invalid edge,
  border edge, coplanar faces, concave edge, radius too large, opening boundary, rounded corner,
  rebuild failed. `Mesh::filletEdge` and `Document::filletEdge` take an optional out-parameter.
- `FilletTool` keeps the reason and its `prompt()` returns a sentence, so the status line says why a
  fillet did nothing instead of the tool appearing broken. A refused typed radius shows the same
  sentence in place of "Those dimensions were not usable."

New assertions: `kernel_test::testFilletingEdges` checks that the over-large refusal is named
`RadiusTooLarge`, and pins both outcomes at the rounded corner (0.5 refused with `RadiusTooLarge`,
0.05 applied, 14 faces, mesh valid). `tools_test::filletToolRoundsAnEdge` checks the status line
contains "refused" after a refused commit.

Verified: `cmake --build build` clean, `ctest --output-on-failure` 6/6.

Still not built: a real fillet-fillet blend. Where the small radius fits, the corner is a shared
face between the two strips: watertight, and flat-capped where a blend would be spherical. A
rolling-ball patch remains the open item, and unequal radii are no closer.

## Session 93 — the render path is camera-relative

The precision work scoped in session 92. The grid, the model and the overlay are packed around a
reference point and drawn with a view matrix built around that same point, so the GPU's f32 maths
never sees a coordinate far from the model.

- `wb::RenderMesh` keeps positions as `double`. They were rounded to `float` when `triangulate`
  packed them, before the renderer or the camera could help; normals and colours stay float.
- `MeshRenderer::setMesh` takes the reference and subtracts it while packing the triangle and edge
  buffers.
- `Grid::draw` takes the reference, builds its patch around `focus - reference` and shifts the world
  axes in the vertex shader (`uOrigin`), so a focus 5 km out draws the same pattern as one at the
  origin.
- `Camera::viewMatrixRelative` / `viewProjectionRelative` build the same lookAt in double around the
  reference.
- `Viewport` keeps `renderReference_` (the document bounds centre, or the camera target when the
  document is empty), packs the overlay through the same point and uses one relative
  view-projection for the grid, the model and the overlay.

Measured: the grid at 0, 10, 100, 500 and 5000 m from the origin now draws exactly the same number
of pixels for the same view (10178 at a 0.1 m distance, 12689 at 5 m), where it used to draw nothing
at all at 5 km. A 2 m box is rendered at the origin and at (5000, 5000, 0) through a 0.05 m view:
1024000 pixels each with the reference, and 0 pixels for the far box when the same frame is drawn
with the reference left at zero.

New `render_smoke` case "model at the origin / at 5 km" (DETAIL LOST, 0 against 1024000 pixels,
without the reference).

Verified: `cmake --build build` clean, `ctest --output-on-failure` 6/6.

Limits: the reference is the document's bounds centre, so it only moves when the model changes; a
camera kilometres away from its model is back in float territory, the normal trade-off for a
reference-point renderer. Picking and snapping needed no change: `Camera::project` and `rayThrough`
already work from the eye in double. Nothing was seen in a live window (no display server here).

## Session 92 — the grid fix committed, and two follow-ups scoped

The grid/zoom fix from session 91 was committed as `67a3d5b` (9 files, `ctest` 6/6). Two
follow-ups were then started and neither is finished; both are scoped below so the next session can
pick one up without re-deriving it.

### A second fillet at a filleted corner (defect 4 of session 87)

Reproduced on a 2 x 2 x 2 box with a temporary probe (`build/probe/fillet_probe.cpp`, not
committed). Filleting the vertical edge at (2, 2) with radius 0.1 and 4 segments leaves the corner
as the walls x = 2 and y = 2 stopping at y = 1.9 and x = 1.9, four vertical strip quads, and the top
face carrying the arc `(2,1.9) (1.992,1.938) (1.971,1.971) (1.938,1.992) (1.9,2)` in its loop.
Filleting the top edge of the +X wall (the edge from vertex 4 to vertex 7) then returns -1 before
any vertex is added. The refusal is the end-cap search in `Mesh::filletEdge`: at the rounded end the
face holding the edge's end vertex is a strip quad, whose neighbours there are arc vertices, not
the `prevB`/`nextB` pair the search accepts.

Relaxing that check is not the fix. The second fillet's end cross-section is a quarter arc in the
plane y = 1.9, and the first fillet's surface is a vertical cylinder that the plane only touches
along a line, so a flat end cap would leave the mesh open. A closed result needs the surface swept
between the two cylinders - a fillet-fillet blend, the corner patch a CAD kernel generates; the
planar-face kernel has nothing to build it from. The options, in increasing order of work: keep
refusing but say so in the tool prompt; build a rolling-ball corner for equal radii and blend it
into both strips; or add a corner patch as a triangle fan. Left unfixed rather than shipping an
open mesh.

**Correction (session 94).** The refusal above is the radius check, not only the end-cap search: on
a 1 m box, the same second fillet is applied when the radius is small enough for the first fillet's
arc segments (0.05 against 0.0785 m segments), producing a valid 14-face mesh whose end cap is the
first fillet's strip quad. The tool now reports every refusal by reason.

### Camera-relative rendering

Measured in session 91: with the view 5 km from the origin and 5 mm tall the grid draws nothing at
all, and the projection itself is already unusable. The precision is lost in four places:
`wb::RenderMesh` stores positions as `float` (rounded when `wb::triangulate` packs them),
`Viewport::updateOverlay` packs the overlay as `float`, the world axes are float vertices at
+-1000, and `Camera::viewProjection` converts a double `lookAt` into a float matrix. A correct fix
moves all four to a reference point: `RenderMesh` keeps `double` positions,
`MeshRenderer::setMesh` subtracts the reference while packing the GPU buffers, `Grid::draw` takes
the reference for the axes plus a reference-relative focus, and the viewport builds its matrices
with `Camera::viewMatrixRelative(reference)` for the grid, the model and the overlay. `Camera::
project`, `rayThrough` and the pickers also use the float matrix, so picking needs the same
treatment: this is a render-path change, not a local one. Not started.

## Session 91 — the grid follows the ground the view shows

Reported: zooming in and out repeatedly sometimes made the grid disappear from parts of the view,
or look broken. Driven headlessly through the real `Camera` and `Grid` (temporary probe under
`build/probe/`, not committed): repeated wheel notches are exactly reversible - 20 x (3 in, 3 out)
and 40 in then 40 out returned the target, eye and distance bit-for-bit, and five cycles of zooming
to the close-up floor and back moved the target by 3 cm once and then not at all. The camera is not
the cause, and `Camera::zoom` was not changed.

The cause was where the grid was built. `Viewport::paintGL` handed the grid `camera_.target()` and
`camera_.viewHeight()`: the patch and its fade disc were centred on the target's XY and sized from
the view height at the *target*. With the target on the ground that coincides with the visible
ground. Once the view was zoomed into geometry above the ground - a box top, a plate on a solid -
the visible ground sat metres from the target's XY and was metres across, while the patch was
centimetres wide, so the ground fell outside the fade and the grid vanished. Measured on an 800-row
frame: a target 0.5 m up at 0.1 m distance left 268 of the 534 lower rows without a single grid
line, and a target 2 m up left all 534.

New `Camera::groundFrame(focus, height)` returns the ground (z = 0) point under the centre of the
view and the view height projected onto the ground there, stretched by 1/sin(pitch), capped at 4x
so a near-level view keeps readable cells, and falling back to the target and the plain view height
when the view does not meet the ground ahead. `Viewport::paintGL` and the render harness pass both
to `Grid::draw`, so the cells still subdivide with zoom but are now sized by the ground the camera
actually sees.

Measured after: 0 blank rows in every case - target on the ground, 0.5 m up, 2 m up, at 0.1 m and
0.03 m distances. `render_smoke` gained `render_grid_ground.png`, `render_grid_elevated.png` and
`render_grid_elevated_2m.png` with a blank-row count, and `camera_test` gained
`testGroundFrameFollowsTheGround` (focus on the ground, the stretch, the parallel projection and
the level-view fallback). Against the previous `Viewport`/`Grid` the two elevated smoke cases report
268 and 534 blank rows.

Verified: `cmake --build build` clean, `ctest --output-on-failure` 6/6.

Limits: the default grid is now about twice as coarse at the default 30-degree pitch, because the
cells follow the visible ground rather than the view plane; the default frame and the 2 m elevated
frame were inspected and both show a continuous grid. The grid is still drawn in absolute world
coordinates, so 5 km from the origin with a 5 mm view it disappears completely (0 pixels) - the
projection matrix itself is f32, so fixing that needs camera-relative rendering, not just the
pattern. Nothing was seen in a live window (no display server here).

## Session 90 — offsetting a plate that has a shape drawn inside it

Session 87's defect 3, the first item on the old Next up list. A 10 x 10 plate with a 2 x 2
rectangle drawn inside it is a ring plus the fill face; selecting the ring and running
`OffsetTool::applyDistance(0.5)` did nothing, while the same ring with an open opening offset out
to 120 m² and back to 100.

Cause: `Mesh::offsetFace` offsets every loop of the face. An opening that another coplanar face
fills is not an outline of the surface - the plane there is already covered by the drawn face - so
moving that boundary inward dragged the ring's new edge underneath the fill, and the rebuild
refused the whole edit.

`offsetFace` now decides per loop whether it moves. A loop that `faceCoveringLoop` reports as
covered by another face stays put, gets no ring of quads, and the face keeps it as an opening, so a
plate grows to 11 x 11 (121 m², the drawn 2 x 2 square in place) or shrinks back to 100 m² with the
drawn face untouched. Shrinking moves the outer boundary toward an opening that is staying put, so
the edit is now tested: when an opening's vertices no longer lie strictly inside the new outer
boundary the offset is refused, a case the old code accepted and left overlapping.

Tests: `kernel_test::testOffsetWithAFilledOpening`, and a block in
`tools_test::offsetKeepsThePlaneTiled` that drives the real `OffsetTool` through the same plate.
Against the previous `mesh.cpp` they report 5 and 3 failures: the offset is refused, the plate
stays at 2 faces and 100 m², and the over-large inward offset is accepted.

Verified: `cmake --build build` clean, `ctest --output-on-failure` 6/6.

Limits: an opening covered only *partly* by coplanar faces is still offset as an open one and will
be refused by the rebuild rather than handled; the case the audit found, one fill face covering the
whole opening, is the one that works now. Not seen on screen (no display server here): the offset is
checked through the kernel, the document and the tool.

## Session 89 — the Shift + middle-drag pan is adjustable, and the dialog says so

Asked whether the camera movement from a Shift + middle-drag while the mouse moves is adjustable.
It already is, under the existing **Pan speed** setting: `Viewport::mousePressEvent` sets
`panning_ = shift` for the middle button, `mouseMoveEvent` hands the delta to `Camera::pan`, and
`Camera::pan` scales it by `worldPerPixel() * panSpeed_`. Nothing new had to be tracked, so no
second control was added; two knobs for one gesture would only drift apart.

What was missing was the signpost. The dialog called the controls "Orbit speed", "Pan speed" and
"Zoom speed", so a Shift + middle-drag could not be traced to any of them. The three rows now read
"Orbit (middle-drag)", "Pan (Shift + middle-drag)" and "Zoom (wheel)", and the pan tooltip gives
the rate per pixel of that drag. The Zoom tooltip also records that Shift + wheel is a quarter notch
that follows the same setting. `docs/USER_GUIDE.md` states the mapping in its Preferences paragraph.

Only the dialog's labels and tooltips changed; the values, ranges (orbit 0.05–1.5 deg/px, pan and
zoom 0.2x–3.0x), object names and QSettings keys are untouched, so saved preferences still load.
`camera_test::testCameraSpeedsScaleTheDrag` already pins that pan and zoom scale real drags and
that orbit turns the configured degrees per pixel.

Verified: `cmake --build build` clean, `ctest --output-on-failure` 6/6. Not seen on a display (none
here): the relabelled rows and tooltips are compiled only.

## Session 88 — hidden snaps, and shapes cut at a solid's edge

Fixed defect 1 of the session 87 audit. Inference kept two tiers, visible candidates and geometry
that a face covers, and let the hidden tier win whenever the best visible candidate was only a
face. Since a face ranks below an edge, a cursor resting on the middle of a box top could land on
the far vertical edge behind the box: its projection was about 4 px away (0.02 m per pixel), well
inside the 4 px snap budget, so a circle drawn at the centre of the top started on the corner and
its typed radius produced a different circle.

The handoff from the hidden tier to the visible one now also requires that no face is under the
cursor (`bestRank != kRankOnFace` in `src/infer/infer.cpp`). A face only reaches that rank when
the ray really hits it inside its boundary and the hit is within the snap budget, so a face that
merely sits near the cursor still lets hidden geometry through. Snapping to covered geometry over
empty space is unchanged, and direction and axis inference still give way to a hidden vertex.

New test `theFaceUnderTheCursorBeatsHiddenGeometry` (`tests/tools_test.cpp`): on a 2 x 2 x 2 box
the middle of the top face snaps `OnFace` at (1, 1, 2), the far vertical edge is confirmed hidden,
and a
circle started there is centred on the click and cuts the top into 7 faces.

### Shapes drawn over the edge of a solid are cut at the edge

Session 87 defect 2. When `splitFaceByPolygon` kept a cell lying outside the face but inside the
drawn shape, that cell was hung off the solid: on a 2 x 2 x 2 box a rectangle over the +Y edge
produced a face on the far side of the wall sharing the wall's top edge, so that edge had three
faces. The mesh holds one face per side of an edge, so the third half-edges stayed unpaired (the
audit saw 6 free half-edges, and erasing the flap left 4) and the stitch pass fell back to a
duplicate vertex at (0.5, 2, 2) rather than welding, because welding would have made the edge
three-way.

A cell outside the face is now kept only where it can attach to an edge with a free side: on a
sheet (a plate, the 10 x 10 sheet the crossing test uses) the border has one face, so an overhang
is still kept and the union is unchanged at 175 m². On a solid every edge already has two faces,
so the overhang cell is dropped and the drawn shape is cut at the edge: the box keeps its 7 faces,
its 24 m² surface and its 8 m³ volume, with no free half-edges. The clipped piece is still its own
face, so it can be pushed.

Tests: `testShapeOverASolidEdgeIsCutAtTheEdge` (`tests/kernel_test.cpp`) and
`shapeOverASolidEdgeKeepsTheSolidClosed` (`tests/tools_test.cpp`, through `RectangleTool`, one undo
restores the box).

Verified: `cmake --build build` clean, `ctest --output-on-failure` 6/6. The remaining three audit
defects are untouched and stay at the head of Next up.

## Session 87 — audit of the other tools (check only, nothing changed)

Asked to look for defects in the tools the last sessions did not touch. The real tool classes were
driven from a temporary harness under `build/probe/` (not committed): Line, Rectangle, Circle,
Polygon, Arc, Select, Eraser, Offset, Fillet, Rotate, Scale, Tape Measure, Text and Copy, on a
2 x 2 x 2 box and on plates, through ordinary modelling sessions. After every step: `Mesh::validate`,
free half-edges, face and vertex counts, area/volume, undo/redo, and one save/load round trip.
The camera is the app's default 3/4 view (`setDistance(20)`, 0.02 m per pixel).

Five defects. None is fixed here.

### 1. A hidden edge or vertex beats the visible face under the cursor

On the middle of a 2 x 2 box top, `infer()` returns `On Edge` at (0, 2, 1.352): a point on the far
vertical edge, hidden behind the box, whose projection is about 4 px from the top face's centre.
X-ray makes no difference. Cause is the hidden-candidate rule at the end of `infer.cpp`: a hidden
candidate wins whenever the best visible one is only a face (`bestRank > kRankOnEdge`), and a face
ranks below an edge.

Consequence, measured: a circle whose first click was the projected centre of the box top was
centred on the far corner at (0, 2, 2), so its second click half a metre to the right read a radius
of 1.8028 m and the circle ran off the face. The Move tool's base snapped to the same hidden edge
(`base z 1.352`) in session 85's own test, where it was read as ordinary snapping. Anything that
starts from a click is affected: shapes, move base, rotate pivot, scale pivot.

### 2. A shape drawn over a face edge leaves the solid open

A 2 x 2 x 2 box, a circle centred at (1, 0.5, 2) with a typed 0.8 m radius, so it crosses the
near top edge: 8 faces and 11 free half-edges; a rectangle from (0.5, 0.5, 2) to (1.5, 2.5, 2) over
the +Y edge gives 6. The overhang itself is an open flap, which is defensible, but erasing it
leaves **4** free half-edges: the box never closes again. Both splits do cut the wall (its loop
goes from 4 to 6 vertices), so the tear is in the top face's boundary rather than in the wall.

### 3. Offset refuses a face whose opening has a fill face

A 10 x 10 plate with a 2 x 2 rectangle drawn inside it (ring + fill, 2 faces): the offset tool
selects the ring, and `applyDistance(0.5)` is refused (`Mesh::offsetFace` returns -1). The same
10 x 10 ring with an *open* hole offsets outward to 120 m² (11 x 11 minus the shrunk 1 x 1 opening)
and inward back to 100. Every plate-with-a-hole made the normal way is the first case.

### 4. A second fillet at a filleted corner is refused

From a fresh box each of the 12 edges fillets at radius 0.1. Two opposite edges, two parallel
edges on one face, and edges on opposite faces all fillet in sequence. Two edges **meeting at a
corner** do not: the first rounds (volume 8 → 7.9953 m³), the second `applyRadius(0.1)` returns
false and the tool says nothing. The end cap of the second fillet would have to follow the first
one's rounded corner.

### 5. A guide in front of a face cannot be erased

`EraserTool::findTarget` picks mesh edges, text, then the face, and only then walks the loose
edges and guides. A guide lying over a plate is therefore unreachable: hovering it reports the
plate's edge instead. The same guide extended over empty space erases normally (hover (2, 5, 1)
with no face behind gives guide 1). Guides are usually laid over faces, so this is the common case.

### What behaves

- A rectangle across two coplanar halves of a box top: closed, volume 8, valid (the session 86
  stitch pass).
- A 24-gon disc drawn inside a box top and pushed 0.5 m: 11 faces, closed, volume 8.2485 (box plus
  a 0.497 m² disc prism), valid.
- A three-point arc: 13 loose segments, area unchanged, one undo removes the whole arc.
- Four lines closing a square: one face, area 4.
- Erasing a box's top face and drawing it back from the opening's rim: closed again.
- Offset of an open ring: 120 m² outward, 100 m² back inward, valid both times.
- Rotate 45° about the vertical axis and scale by 2: volume preserved and eightfold, valid, one
  undo each.
- Copy of a box top: 7 faces, the copy adds its own area, one undo.
- Tape and text: one guide, the measured length, a label that moves and erases.
- Box selection replacing and adding, and a typed resize on a face that keeps the box closed.
- Save and reload of a filleted box: same faces, vertices and volume.

### Verification

```
cmake --build build        -> succeeds (no work to do; nothing changed)
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

The probe is temporary and not part of the repository; the recipes above are enough to reproduce
each defect from `kernel_test` or `tools_test`.

### Limits

- Nothing was changed, so nothing is fixed; all five defects are still present.
- No display server here: every symptom was measured through the tools, the kernel and the camera,
  not seen on screen.
- The audit is a sample, not a proof: the scenarios above are the ordinary sessions I could think
  of, and a defect outside them would not have been found.
- Two early findings were probe mistakes and are not defects: a push whose volume I had computed
  against the wrong area, and a click outside the viewport at close zoom.

## Session 86 — the two modelling defects, and three follow-ups

Asked to fix the two defects session 82 found and then work through the recorded next steps.

### 1. A face drawn inside another face can be pushed

Cause confirmed: `neighbourEffect` walked `mesh.faceLoop(face)` — the neighbour's outer loop only.
The face surrounding a shape drawn inside it carries that shape as a **hole**, so none of its outer
vertices move; it was read as unaffected, the push took the "stretch" path, the hole boundary was
dragged out of the plane and the planarity guard refused the whole edit.

`neighbourEffect` now considers every loop of the neighbour, outer loop and holes alike, and adds
one test the old code lacked: a vertex that travels with the push must stay in the face's plane.
Leaving it means the face bends, which is a step (or a refusal), never a stretch. The per-loop
Newell comparison against each loop's own previous normal is kept, because a hole winds the other
way and only its own normal is a fair comparison.

Measured: a 2 x 2 x 2 box with a 1 x 1 square drawn strictly inside the top face (7 faces, the ring
carries the square as a hole) now accepts `extrudeFace(patch, +0.5)`, giving 11 faces, 0 free
half-edges, volume 8.5, valid. Against the previous `mesh.cpp` the new test reports four failures:
the push is refused, the figure stays at 7 faces, the volume stays 8.0, and the same path leaves
the square unpushable.

### 2. A shape touching a face boundary no longer tears the solid

Cause confirmed: `splitFaceByPolygon` builds its own vertex set in the plane and rebuilds only the
faces in that plane; the wall across a boundary edge kept its long segment wherever the drawn shape
put a corner (or crossed the boundary) on it. That is a T-junction: the two faces no longer meet
along the same edges, yet `Mesh::validate` still passes.

While the planar arrangement is being built, the split now records every cut point that falls
strictly inside a boundary edge which has a face on the other side. After the rebuild it inserts
these vertices into the neighbour with `insertVertexOnEdge`. The points are grouped per edge and
applied in order along it, splitting what is left each time, because a shape can share two corners
with one edge and after the first split the original segment no longer exists.

Measured: a 2 x 2 x 2 box with a 1 x 1 rectangle on the top whose two corners sit on the top face's
+X edge now gives 7 faces and 0 free half-edges, volume 8.0, valid. Against the previous `mesh.cpp`
the same test reports 4 free half-edges; a partial fix that inserted only one of the two shared
corners still left 3.

### 3. A lift snaps to geometry

While a lift is running, inference's result is now taken when it is a vertex, midpoint, on-edge,
point or guide hit, and that point's own height is kept instead of being flattened to the base
plane. The base's vertical axis remains the fallback when nothing is within the snap budget, so a
plain upward drag still lifts. The ground clamp still applies to the axis only: a snap is an aim at
real geometry. `MoveTool::lifting()` now means "this drag is a lift" rather than "the snap is the
vertical axis", so the prompt wording survives a geometry target.

New `tools_test::liftSnapsToAnotherCorner`: two 2 x 2 x 2 boxes, one lifted toward the other's top
corner; the snap is `Endpoint` at exactly that corner, the target keeps the corner's height, and
the grab point lands on the corner (the box rises by the corner minus the base). Against the
previous `tools.cpp` the test reports six failures: the snap is `On Axis`, the target is the base's
column, the height is the base's, and the click does not commit a move.

### 4. A selection below the ground is reported

New `Document::selectionLowestZ` measures the lowest point of the selection, faces, edges, vertices
and points alike. `Viewport::emitToolStatus` appends "selection is N below the ground" through
`formatLength` whenever that value is negative, so the unit rule still applies.

New `tools_test::selectionBelowTheGroundIsMeasured`: an empty selection reports nothing; a box on
the ground reports 0; after a Ctrl move down the same box reports below -0.5 m.

### 5. Push/pull feel: measured, no defect found

A probe drove `PushPullTool` through one-pixel drags, as session 83 did for the move tool, on a
2 x 2 x 2 box at camera distances of 4, 8, 20 and 60 m and five elevations, 120 frames each:

| drag | median step | largest step | frames that did not move |
|---|---|---|---|
| up the normal's screen direction, 20 m | 0.0217 m | 0.0217 m | 0 of 120 |
| the same at every other distance and angle | 0.004–0.26 m | = median | 0, except on a snap band |
| push in the opposite direction | 0.0217 m | 0.0217 m | 0, except on a snap band |
| across a taller neighbour | 0.0009 m | 0.886 m (onto its face) | 70, on that face |

The pull follows the pointer at a constant rate from the first pixel: there is no dead zone and no
per-pixel jump of the kind session 83 fixed. The only frozen frames are the designed snaps — the
8-pixel parallel-plane band (11 frames at 20 m, the step out of it is the band's width) and pointing
at a face, which by design sets the distance to that face's plane ("push/pull to here"). A first
run seemed to show a pull that never followed at close zoom; that was a probe clicking outside the
viewport, not a defect. Nothing in the tool was changed; the behaviour is now pinned by
`tools_test::pushPullFollowsThePointer` (first pixel moves the pull, no frozen frames, no backwards
step, largest step within 4x the median).

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

### Limits

- Not seen on a screen (no display server here): the status-bar sentence and the lift's overlay are
  Qt code, compiled only. The geometry, the snap and the lifted target are checked through the tools,
  the document and the camera.
- A face drawn inside another can now be raised, not recessed: the push into the solid is still
  refused, which is the first item in Next up.
- A lift treats a face as scenery, not as a landing surface, so going *onto* a face is still Ctrl or
  a typed distance.
- While a push/pull points at a face, the pointer's own distance is overridden on purpose, which is
  what freezes the offset for those frames; the reset when the cursor leaves is the same snap seen
  from the other side.
- The stitch pass in `splitFaceByPolygon` runs after the rebuild, one edge at a time, so a shape
  touching many boundary edges rebuilds the mesh once per cut point. That is fine at sketch size and
  not measured at a large one.

## Session 85 — the move tool lifts without a modifier

Requested: raising an object was only possible by holding Ctrl, and Ctrl also means going below the
ground. Moving up and down should always be available and the gesture should feel natural.

### Behaviour now

- A drag that leaves the grab point steeply upward runs along the **vertical axis through the base**:
  two pixels of travel, at least twice as vertical as sideways, and the selection lifts, then follows
  the same axis back down when the pointer returns. A sideways or diagonal drag still slides across
  the ground at the height it started at, exactly as before.
- Nothing had to be drawn for it: the overlay already shows a dotted guide whenever the snap is an
  axis hit, so the blue axis appears on its own while a lift is active, and the prompt reads
  `Move: 1.24 m up`. The snap marker sits on the axis point.
- A plain lift stops when the lowest point of the selection reaches the ground, measured from the
  selection as it was when it was picked up. Ctrl stays the free move and is the only way below the
  ground; an object already under it keeps the depth it has rather than being pushed back up.
- The lift is the same single move step for undo, and typed distances follow it, so an exact height
  is `Up` plus a number or simply `2,5` on the keyboard.

### Measured

A drag up the column, one pixel at a time, on a 2 x 2 x 2 box: plan for the first pixel, lift from
the second, then 0.0235 m of height per pixel with no further discontinuity. A 45 degree drag and a
20 degree drag both stay on the ground. The base point, undo and typed distances behave as before.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::moveLiftsAlongTheVerticalAxis`: a sideways drag keeps the height and does not lift;
a drag up the column lifts, stays on the base's vertical axis and goes up; coming back down lowers
it; the click commits the lift, undo restores it, and a typed distance while lifting moves exactly
one metre. New `tools_test::liftStopsAtTheGroundAndCtrlGoesBelow`: dragging far below the floor
clamps at the ground, while the same drag with Ctrl goes below it.

### Limits

- The switch to the axis at the second pixel moves the target by up to about 0.13 m when the grab is
  far from the view centre, because the first pixel ran on the ground plane. That is the same order
  as a snap jump and nothing moves afterwards, but it is a small visible step at the start of a lift.
- Once a drag has lifted it stays vertical until it is dropped: veering sideways does not return it
  to the ground plane, since that would jump the object vertically. Escape and start the move again.
- Geometry snaps are ignored while lifting, so landing a lifted object exactly on another corner
  needs a typed distance rather than aiming.
- In a view that looks straight along a ground direction, an upward drag could also have meant a
  ground move; it is read as a lift. The arrow keys and Ctrl remain the explicit ways around it.
- Not seen on a screen (no display server here): measured through the tool and the camera.

## Session 84 — camera feel, and a Preferences dialog

Requested: orbiting with the middle mouse button felt far too sensitive, and Settings should offer a
Preferences entry for that kind of general option.

### What was wrong

- Orbit was a fixed 0.006 rad per pixel (0.34 degrees), a brisk turntable, and nothing in the
  program could change it.
- The drag was measured in widget (logical) pixels while the camera works in its own pixel space
  (`camera_.viewportSize()`, device pixels on a scaled display). On a 2x display that turned an
  orbit twice as fast as on a 1x display, and slid a pan half as far.

### Changed

- `Camera` gained the three speeds: `setOrbitDegreesPerPixel` (default 0.23 degrees, down from
  0.34), `setPanSpeed` and `setZoomSpeed` (multipliers, default 1.0). `Camera::kDefault*` are the
  single source for the shipped values, so the dialog's Restore Defaults cannot drift from them.
- `Viewport::mouseMoveEvent` converts the middle-drag delta into camera pixels before orbiting or
  panning, so both feel the same at any display scale.
- New `PreferencesDialog` (Settings -> Preferences..., Ctrl+,): orbit speed in degrees per pixel,
  pan and zoom as multipliers, the three display toggles (X-ray, Reference Lines, Cursor Dot) and
  Restore Defaults. Accepting it sets the live camera, keeps the Settings menu check marks in step,
  and saves the values with QSettings; `MainWindow::loadPreferences` restores them at start.

### Verification

```
cmake --build build --clean-first  -> succeeds, no compiler warnings
ctest --output-on-failure          -> 6/6 passed (render_smoke included)
```

New `camera_test::testCameraSpeedsScaleTheDrag`: the defaults are in place, half the orbit speed
turns half as far and the full rate is exactly the configured degrees per pixel, half the pan speed
slides half as far, and doubling the zoom speed squares the one-notch factor. The dialog itself was
built in an offscreen Qt probe (throwaway, not committed): the three controls with the right ranges
and labels, its values round-trip unchanged, and the X-ray box reflects the state it was given.

### Limits

- Not seen on a graphical display (none here): the menu entry, the dialog's layout and a save and
  restore across a restart are compiled and constructed offscreen, not looked at.
- The display toggles now persist across restarts, which they did not before. The Settings menu and
  the dialog share the same actions, so the two cannot disagree.
- The ranges are fixed rather than free numbers: orbit 0.05 to 1.5 degrees per pixel, pan and zoom
  0.2x to 3.0x.

## Session 83 — moving follows the pointer

Requested: a smooth experience moving components and objects. A probe drove `MoveTool` through real
drag paths one pixel at a time, recording the target on every frame, and timed the hover.

### Two defects, both measured

- **The drag stuck to the object it was moving.** `infer()` offers every vertex, midpoint, edge and
  face under the cursor, including the selection's own geometry, and the model does not move until
  the click, so those targets sat exactly where the box started. Dragging a box across its own top
  froze for the first 5 px and then jumped: 0 to 0.223 m in one pixel, and later 1.47 m in a single
  pixel, against a median step of 0.0216 m.
- **The drag froze above the horizon.** `MoveTool::hover` returned as soon as inference had no hit,
  which is what happens when the cursor ray meets neither the ground nor a face. Dragging up the
  screen left the target where it was for 125 of 160 pixels, then jumped 2.68 m in one pixel.

### Fixed

- New `MoveTool::hitIsMovingGeometry`: a hit on the selection's own geometry (a vertex in the moving
  set, both endpoints of an edge, every vertex of a face, or a moving point marker) is downgraded to
  "no geometry". Neighbours that only stretch keep some of their corners and stay legitimate
  targets, so aligning a moved face to a corner of the same solid still works.
- `MoveTool::hover` no longer returns when there is no hit while a base is set: it takes the plane
  facing the camera through the base, the fallback session 75 used for a Ctrl move in a level view.
  The height hold below still keeps an ordinary move level.

### Measured after

| drag | before | after |
|---|---|---|
| right, across its own geometry | 5 px dead, 1.47 m per px, 22 frozen frames | 1 px dead, 0.0216 m per px, 0 frozen |
| up the screen past the horizon | 19 px dead, 2.68 m per px, 125/160 frozen | 1 px dead, 0.051 m per px, 0 frozen |

- `infer()` now drops a candidate outside the snap budget before its depth test. Such a candidate
  could not have won either tier, so behaviour is unchanged, but the saving is small at sketch size
  (1176 faces: 10.3 to 9.1 ms per hover). Most of the cost is the linear vertex, edge and face scan
  itself (at 1176 faces: `pickFace` 0.26 ms, `pickVertex` 0.53 ms, `pickEdge` 1.63 ms), so a model
  of many thousands of faces would need a spatial index. That is not attempted here.
- Component move end to end: two plates in a component, a base click, a 3 m drag. Both plates land
  together and one undo step puts both back.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::moveFollowsThePointerWithoutStickingToItself` (one pixel of drag moves the
selection, every pixel moves it, no step exceeds 8x the median, the height is held) and
`tools_test::moveKeepsFollowingAboveTheHorizon` (200 px up: real points, movement on at least 98 of
100 samples). Against the previous `tools.cpp` those fail four checks: 0.000 m after one pixel, a
frozen frame, a 0.964 m step against a 0.0216 m median, and 85 of 100 samples above the horizon.
New `tools_test::movingAComponentFollowsThePointer` covers the component drag and the single undo.

### Limits

- Not verified on screen (no display server here): the drag is checked through `MoveTool` and the
  camera projections, not by moving a mouse in the window. The viewport still rebuilds its overlay
  on every hover; that cost is Qt code and was not measured.
- The base point may still snap to geometry within the 10 px tolerance (grabbing a box by an edge,
  for example), so the object shifts by that offset when the drag starts. That is snapping, not
  sticking, and it is what makes grabbing by a corner possible.
- There is no geometry above the horizon to snap to: the move slides in the camera-facing plane
  there, so precise placement up there is still the arrow lock or Ctrl.

## Session 82 — what an ordinary modelling session hits (check only, nothing changed)

Asked to look for bugs a user would run into while modelling. Drove the real tool classes
(`RectangleTool`, `LineTool`, `CircleTool`, `PushPullTool`, `EraserTool`, `SelectTool`,
`FilletTool`) through eleven ordinary sessions in a temporary harness under `build/probe/` (not
committed), checking after every step: `Mesh::validate`, free half-edges, loose edges, signed
volume from `triangulate`, duplicate coplanar faces, undo/redo and a save/load round trip.

Two defects found. Neither is fixed here.

### 1. A face drawn inside another face cannot be pushed

Reproduced: a 2 x 2 x 2 box, a 1 x 1 square drawn with the rectangle tool strictly inside the top
face, (0.5, 0.5) to (1.5, 1.5). That gives 7 faces, closed, valid, with the top face carrying the
square as a hole. `Document::extrudeFace(patch, +0.5)` then returns -1: nothing happens.
`extrudeFaceStep(patch, 0.5)` on the same mesh returns the correct solid (11 faces, 16 vertices,
no free half-edges, volume 8.5), so the step builder is right and the **routing** refuses before
reaching it.

Cause: `neighbourEffect` (mesh.cpp:109) walks `mesh.faceLoop(face)` — the neighbour's outer loop
only. The face surrounding the patch carries it as a **hole**, so none of that face's outer
vertices move, `anyMoved` stays false and the neighbour is skipped. With every neighbour read as
unaffected the routing falls through to `moveFaceAlongNormal`; moving the patch drags the
surrounding face's hole boundary up, leaves it non-planar, and the planarity guard refuses the
whole edit. The control case in the notes (half of a divided top) works precisely because there the
neighbour shares the moved vertices through its *outer* loop, which reports `Tilt` and routes to
the step.

In the app this is the everyday "draw a rectangle on a box top, press P, pull it up": the preview
follows the cursor and the click changes nothing, silently. The same holds for a circle. Ctrl is no
substitute: `extrudeFace(..., asNew)` builds a detached volume with 4 free half-edges (the limit
session 75 recorded), not a closed one. `extrudeFace(patch, -0.5)` is refused too, which is the
recess limit session 68 recorded.

### 2. A shape whose corners land on a face boundary tears the solid

Reproduced by drawing a 1 x 1 rectangle on the top of the box in four positions, all strictly
inside the face:

| placement | faces | free half-edges |
|---|---|---|
| interior, touching no edge | 7 | 0 |
| touching one edge (two corners on it) | 7 | 6 |
| touching two edges | 7 | 5 |
| flush into the corner | 7 | 6 |

The free half-edges are T-junctions: the top face gains vertices on its boundary, but the face
across that boundary keeps the long unsplit edge. `splitFaceByPolygon` (mesh.cpp:1073) builds its
own vertex set in the plane and rebuilds only that plane's faces; it never calls
`insertVertexOnEdge`, which is the path `cutFace` uses and the reason every line case stays closed
(corner-to-corner, midpoint-to-midpoint, midpoint-to-corner all give 0 free half-edges).

Consequence: the solid stops being watertight — a wall and the top no longer share their edges —
while `Mesh::validate` still reports it valid, so no existing test can catch it. An erase
afterwards inherits the tear. Undo of the rectangle restores the closed box in one step, so the
damage is confined to the edit.

### What does behave

- Box from a rectangle plus a push, then a second push on the top: 6 faces, closed, volume 12,
  identical after save and reload.
- A line across a face in every corner/midpoint combination: split, closed, no loose edge.
- A circle drawn inside a face: ring with a hole plus the disc, 7 faces, closed.
- Move, rotate 30 degrees, non-uniform scale, offset: valid, volume as expected.
- Undo to empty and redo to the modelled state: identical counts and volume.
- Group membership survives a push of a member face.
- Filleting four edges of a box: valid and closed. The loop stopped at 4 of 12 edges, which is
  untested territory rather than a recorded limit.

### Verification

```
cmake --build build        -> succeeds (no work to do)
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

The probing harness was temporary and is not part of the repository; the recipes above are enough
to reproduce both defects from `kernel_test` or `tools_test`.

### Limits

- Nothing was changed, so nothing was fixed; both defects are still present.
- No display server here: the symptoms were measured through the tools and the kernel, not seen on
  screen.

## Session 81 — deleting a line endpoint dissolves the line

Reported: a line drawn from the bottom edge to the top edge of a square splits it in two. Selecting
one endpoint and pressing Delete removed the whole edge and both faces; it should remove only the
endpoint and, with it, the line, leaving one square again.

### Cause

Those endpoints are mesh vertices created by the cut, not stand-alone points.
`Document::deleteSelection` handled every selected vertex the same way: it collected the faces
that use the vertex and removed all of them. Across a face those are both halves, so the square
disappeared.

### Fixed

- Vertex deletion now looks for a **coplanar seam** through the vertex (an edge with a face on each
  side and the same plane on both) and erases it with `Mesh::eraseEdge`. That removes the drawn
  line, heals the two halves into one face, drops the now-unused endpoint and joins the two
  boundary edges it had split — exactly the shape the user had before drawing. A vertex that has
  more than one such seam (a crossing) dissolves them one by one, always re-finding the next edge
  by vertex because every erase rebuilds the mesh.
- A vertex with no coplanar seam through it is a corner of the surface, not a line endpoint; it
  keeps the previous behaviour of taking the faces around it. That keeps cube-corner deletion as
  it was.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::deletingACutEndpointDissolvesTheLine`: a 4 x 2 square, a line at x = 2 through it
(2 faces, 6 vertices, 7 edges). Select the bottom endpoint, Delete: 1 face, 4 vertices, 4 edges,
area 8, valid mesh; undo restores the line; the top endpoint does the same. A box corner in the
same test still removes its three faces. Measured against the previous `deleteSelection` (stashed
for the run), the test fails five checks: the square becomes 0 faces, 0 vertices and 0 edges — the
reported disappearance.

### Limits

- Not verified on screen (no display server here): the fix is in the document, checked through
  `SelectTool` + Delete only.
- A line that ends on an edge shared with a wall has its seam dissolved, but the endpoint stays as
  a boundary vertex of that wall; it is not removed along with the wall's geometry.
- Only coplanar seams are dissolved. A crease through the vertex is left to the old corner rule.

## Session 80 — a point on an edge deletes cleanly

Requested: a point made with the line tool on an edge could be selected but not deleted; trying
to delete it removed the edge instead.

### Cause

Selection and the eraser used different tolerances for the same dot. `SelectTool::hover` picked a
point within `query.tolerancePixels` (10 px by default), while `EraserTool::findTarget` used a
hard-coded 8 px for points, then fell through to mesh edges at 6 px (and a hard edge takes the
faces it holds). A click 8–10 px from a point lying on an edge therefore *selected* the point but
*erased* the edge under it. The Delete key worked, because it acts on the selection; the eraser did
not.

### Fixed

- The eraser now picks points with the same `query.tolerancePixels` as selection: a dot the pointer
  can select is the dot the eraser removes.
- `Viewport::contextMenuEvent` now asks the selection tool for its pick and prefers a **selected**
  point under the cursor over a selected vertex, edge or face. Before this, right-clicking a
  selected point that lay on an edge (which is common) could resolve the target to the edge and its
  Delete action removed the edge. The rest of the preference chain (selected vertex, edge, face,
  then the pointer's pick) is unchanged.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::pointsOnAnEdgeCanBeDeleted`, inside session 79's test block: a plate, a point left
by the line tool on its bottom edge; Select hover and click take the point (no edge in the
selection); Delete removes the point and leaves the plate, edge and vertices untouched (undo brings
it back); the eraser at the dot removes the point, not the edge; and a cursor **9 px along the edge
from the dot** still selects the point and the eraser still finds the point and removes it without
touching the edge. Measured with the eraser's old 8 px point tolerance and everything else
unchanged, the 9 px block fails four checks: selection still takes the point, but the eraser does
not find it, falls through to the face under it, leaves the point in place and erases the plate
(0 edges left) — the reported behaviour.

### Limits

- Not verified on screen (no display server here): the context-menu path is Qt code, compiled only.
  The tolerance and Delete paths are checked through the tools and the document.
- A point beyond the tolerance is still treated as the geometry under it, which is the normal
  picking rule; the fix only makes the eraser agree with selection about "near enough".

## Session 79 — a point is a snap target

Requested by continuing after session 78: the limit both point sessions recorded — a line could not
be drawn exactly to a stand-alone point, because inference did not consider points at all.

### Inference

- `PointMarker` moved from `model/document.h` to `kernel/types.h`, next to `Segment`. Inference can
  then name the type without the pure function depending on the document, and the kernel still owns
  the plain geometric types.
- New `SnapKind::Point` and `SnapHit::marker` (the point's index); `InferQuery` gained
  `const std::vector<PointMarker>* points`. A point projects to the cursor, is ranked with endpoints
  (`kRankEndpoint`) and reports the point's exact stored position, so the drawn geometry lands on it
  rather than on a projected approximation.
- Mesh vertices are considered before points, so where a point sits on a corner the geometry wins a
  tie; a point nearer the cursor still wins on distance. Points go through `considerSnap`, so the
  "a face hides what is behind it" rule applies: a visible point beats a hidden one, and a hidden
  point is used when nothing visible is in reach (the same rule as vertices and edges).
- `Viewport::inferQueryAt` passes `document_.points()`; the snap marker for `Point` uses the point's
  amber `(0.76, 0.43, 0.06)` and a filled disc, and the status/label name is `Point`.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::lineSnapsToAStandalonePoint`: a point at (2, 1), a line anchored on the ground, a
cursor 0.1 m short of the point at a 10 px tolerance. The snap is `Point` at exactly (2, 1), reports
marker index 0, the click draws one loose edge whose end is exactly the point, and no extra point
is added. The test helpers `queryAt`/`queryAtScreen` now carry `document.points()` like the viewport
does. With `InferQuery::points` left unset the snap is no longer `Point` and the test fails.

### Limits

- Not verified on screen (no display server here): the amber snap disc and label are compiled only.
- A point offers one snap: itself. There is no midpoint or on-edge behaviour to add.
- Rotate and Scale still ignore points (only Move carries them); snapping does not change that.
- A point behind a face follows the usual hidden-geometry rule: it needs X-ray or a turned view to
  be snapped to, like a vertex behind a surface.

## Session 78 — a deleted edge comes back with its two faces

Requested: deleting one edge of a cube deletes the two faces that met there; drawing that edge
again with the line tool should bring those faces back (it did not). Also clarified from session 77:
a point is meant to be visible only while it is hovered, not all the time.

### The faces

- The working tree already carried `Document::healLoops`, called by `addEdgeInternal` before a
  drawn segment is kept as a loose edge, but it had no test and no documentation, and session 77's
  notes did not mention it. It handles the case as follows: a hard edge takes both faces, yet each
  face's other boundary edges are still in the mesh, so each lost face is a closed loop of existing
  edges that the new segment completes. For every edge leaving the segment's start point the code
  takes the plane that edge shares with the new segment, walks the shortest in-plane path from the
  other endpoint back, and adds the face if the region inside is empty. Both windings are tried,
  because the neighbours already own one direction on every boundary edge. One undo step covers the
  draw, and the drawn segment is not kept as a separate loose edge once a face uses it.
- Verified over every edge of the solid, both click directions, and through both removal routes
  (the Eraser's `Document::eraseEdge` and Select + Delete's `deleteSelection`). A corner hidden
  behind a face is not a snap target, which is the established picking rule, so those edges were
  redrawn through `Document::addEdge` in the test; edges with both corners visible go through
  `LineTool`.
- `docs/USER_GUIDE.md` (Eraser) and `docs/PROJECT_GUIDE.md` (§7.1) now state the rule.

### Points visible only when hovered

Session 77 left the overlay drawing points only on hover, but its STATUS text described every point
drawn at rest, and a resumed pass followed the text. The requirement is the opposite: a point gets
its amber dot only while the cursor is over it, and stays blue while selected. The overlay is back
to that; the `-Wshadow` warning from the confused pass is still fixed (the point and tool-anchor
colours have distinct names), so the build is warning-free again.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::redrawingADeletedEdgeRestoresBothFaces`: for all twelve edges of a 2 x 2 x 2 cube,
erase the edge (4 faces left), draw it back (6 faces, no loose edge, valid mesh, closed volume 8),
with at least two of them going through `LineTool`; then the same through Select + Delete and the
line tool. The last commit has no `healLoops`, so there the drawn segment was kept as a loose edge
and the cube stayed at 4 faces — the reported behaviour.

### Limits

- Not verified on screen (no display server here): the click flow is checked through the tools and
  the document, not through the viewport.
- `healLoops` only rebuilds flat faces whose remaining boundary is edges already in the mesh. A
  partially deleted face, or an opening in the middle, is not reconstructed; those still need the
  drawing or push/pull route.
- A removed edge can only be redrawn from corners the current view can snap to. Picking rules hide
  geometry behind a face, so an edge on the far side needs the view turned first (or X-ray on for
  drawing).

## Session 77 — points drawn on their own

Requested: a point created with the line tool should stay in the model, be visible and be
selectable, in a colour of its own rather than the endpoint or midpoint snap colours. Asked what a
point was, the user chose a single point entity that can be selected, moved and erased.

### The model

- New `wb::PointMarker { Vec3 position; }` and `Document::points()`. A point is not part of the
  mesh: no vertex, edge or face refers to it, so it never splits, cuts or pushes anything.
- `Document::addPoint` (one undo step, refuses a duplicate within the weld tolerance),
  `movePoints`, `erasePoint`. `Selection` gained a `points` list; points are selected by index,
  because their index is their identity — nothing renumbers them the way a mesh edit renumbers
  faces and edges. `SelectionIds`, `reconcileEntities`, `deleteSelection`, undo/redo snapshots and
  `clear()` carry them, and `bounds()` includes them so Zoom Extents sees a lone point.
- Creating one: a click with the Line tool that never becomes a segment leaves a point. The tool
  holds that click as pending (nothing is added while the line is still possible), and
  `LineTool::commitPendingPoint` turns it into a point when the action ends: `Viewport::setTool`
  (Escape, a tool key, the toolbar) and `Viewport::cancelTool` (right click) call it before resetting
  the tools. Finishing after a real segment leaves nothing extra, because committing the segment
  clears the pending flag; `undo`, `redo`, `reloadDocument` and `deleteSelection` reset the tools
  directly and never leave a point. Clicking the line's own anchor again also leaves one (a
  zero-length line is a point, not an edge), and the prompt says so while the cursor is on it.

### Seeing and picking

- The viewport draws every point as a small camera-facing amber disc (`0.76, 0.43, 0.06`) in the
  overlay pass, so it is distinct from the green endpoint, blue midpoint and red on-edge snap
  markers. Selected points take the selection blue and a hovered point the hover teal.
- New private `pickPointMarker` in `tools.cpp`: nearest point dot within the cursor tolerance.
  `SelectTool` picks points before vertices, edges and faces (they are small dots in front of
  whatever is behind them); `SelectTool`'s box drag catches points whose dot is inside it;
  `MoveTool` picks a point when nothing is selected, and moves selected points through the new
  `MoveTool::commit`; `EraserTool` erases a point. Points are out of reach while a component is
  open, like the rest of the model.
- Context menu, Properties panel and Select/Move prompts name points. Delete works through
  `deleteSelection`.

### Saving

- `.wb` is version 5; points are written as `point x y z` lines. Older versions still load; a
  version 4 or earlier file with a `point` line is refused as before.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

### After the machine restart

The overlay draws a point only while the cursor is over it (amber) or while it is selected (blue);
that is the intended behaviour, clarified in session 78. The resumed pass had briefly drawn every
point at rest because an older note described it that way; that was reverted. The shadowed
`pointColor` locals were renamed, so the build is warning-free again.

New `tools_test::pointsFromTheLineToolAreTheirOwnEntity`: a double click at (1, 1) leaves one point
and a third click adds nothing; Select takes it; Move picks it up by itself and moves it to x = 2.5
(undo puts it back); the Eraser hovers and removes it; Delete removes it when selected; every step
is undone; a lone click adds nothing until `commitPendingPoint`, which leaves one point and only
once; a completed segment leaves no point behind. `io_test::makeDocument` now carries a point and `roundTrip` checks it comes back at its
position. `render_smoke` draws the amber marker disc into the FBO and checks the pixel at the point
(rgb 194, 110, 15).

### Limits

- Not verified on screen (no display server here): the disc, the colours, the hover behaviour and
  the context menu are compiled and checked geometrically or through the FBO only.
- Points are not snappable yet: inference does not consider them, so a line cannot be drawn exactly
  to a point. That was the obvious next step and is done in session 79.
- Moving points and mesh vertices in the same gesture records two undo steps, one per entity kind.
  Points alone, or faces/edges/vertices alone, are one step.
- Points are not part of groups or components, and Rotate/Scale ignore them.

## Session 76 — Move, Rotate and Scale take the whole component

Reported: with a component (a square), clicking one of its faces with the Move tool selected and
moved only that face, while the selection tool takes the whole component.

### Cause

`MoveTool::click` built its own selection from the face under the cursor when nothing was selected
(`setSelection({hoveredFace_}, {}, {})`). `SelectTool` instead asks
`Document::groupFacesForFace`, which returns a group's or a component's member faces. The move never
looked at the collections, so a component face was moved on its own. `RotateTool::click` and
`ScaleTool::click` had the same code and the same bug.

### Fixed

- New private `pickedFaces(document, face)` in `tools.cpp`, next to the shared `collectSelection`:
  it returns the group's or component's faces, or the face alone when it belongs to no collection.
  All three object tools use it in the pick that starts their gesture, so the whole component moves,
  rotates or scales as one.
- Inside an open component the pick stays on the single face, matching the selection tool's scope
  rule (session 62), so the pieces of a component can still be worked on one by one.
- The move preview follows automatically: it is built from the picked faces' boundary in
  `setSelection`, so it now outlines the whole object instead of one face.

### The canvas starts with the keyboard

Also reported: on launch, a tool key did nothing until the canvas had been clicked once. The tool
shortcuts are `QAction`s with `Qt::WidgetWithChildrenShortcut` context added to the viewport, and
nothing held the keyboard focus when the window first appeared, so the first click into the
viewport was what made them live. `MainWindow::showEvent` now calls `viewport_->setFocus()` the
first time the window is shown (a `canvasFocused_` flag keeps later shows from moving the focus
back).

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::objectToolsTakeTheWholeComponent`: two plates in a component plus one ungrouped
plate; a Move pick on a component face holds 2 faces, both plates shift one metre in X (centres 2
and 6), the mesh stays valid; the ungrouped plate still picks on its own; and with the component
open the same pick holds one face. Against the previous `tools.cpp` it reports 2 failures (1 face
picked, the second plate left at x = 5).

### Limits

- Not verified on screen (no display server here): the pick, the faces moved and the preview
  outline are checked geometrically; the startup focus is Qt code, compiled only.
- The document selection is still owned by the selection tool, so the tinted selection stays as it
  was; Move, Rotate and Scale keep their picked faces internally, as before. Pressing the tool key
  with a selection already makes that selection the object, unchanged.

## Session 75 — free movement, and what push/pull does at an opening

Two requests: objects should move freely instead of sticking to the axes, and a frame should be
fillable in its centre with plain push/pull, not only with Ctrl.

### Move: no axis capture, and a free move in a level view

- `MoveTool::hover` now sets `allowAxis = false` on its inference query. With the anchor set,
  inference offered the red, green and blue axis lines through the base point at rank
  `kRankAxis`, above a face hit, so any drag passing within the 10 px snap budget of one of those
  lines jumped onto it and the selection could not be put down between the axes. That was the
  "stuck in the axis" feel. Axis inference is for drawing straight lines; a move is free.
- What still constrains a move, deliberately: geometry snaps (vertex, midpoint, edge, face) and the
  arrow-key lock (`lockedAxis`), which returns before the inference body and is unaffected. The
  ground-plane height hold from session 60 is unchanged.
- Ctrl's free move no longer had a plan position to fall back on in a level view: the cursor ray
  never meets the ground there, so `hit` was invalid and the old code substituted the blue axis
  alone, which moves the selection vertically only. It now intersects the cursor ray with the
  plane facing the camera through the base, so a free move travels sideways and up together. In a
  top-down view the old ground-plus-height rule still applies, unchanged.

### Push/pull at an opening: what was measured, not changed

Reproduced with a 10 x 10 x 2 frame (a ring face with a 2 x 2 opening, pushed up) and with four
plates touching at the ground. The kernel was driven directly, no window:

- Plain push moves a stitched wall and drags its neighbours while the push stays shorter than the
  opening (a 1.0 m push on the hole's inner wall gives 10 faces, valid, volume 196). At exactly the
  distance that would close the opening the edit is refused and the mesh is untouched
  (`extrudeFace` returns -1). The tool snaps the distance onto the far wall's plane
  (`measureToFace`), so pushing "all the way" lands on the refused distance: the preview shows the
  extent and the click changes nothing. That is the reported disappearance.
- Ctrl on the same wall is refused too, and for a real reason: the detached volume's side walls
  would sweep into the plane of the frame's top and bottom caps, which `wallSweepsIntoNeighbour`
  catches.
- Ctrl's detached volume is closed on screen but not in the half-edge structure. A Ctrl push on a
  box top leaves 4 free half-edges: the new volume keeps private base vertices on the source face's
  boundary instead of sharing its edges, because sharing them would put a third face on edges that
  already hold two. Splitting, cutting and reloading that volume can therefore still misbehave,
  which is the same structural limit sessions 67–72 recorded. Its signed volume is not the box plus
  the new block for the same reason.

Filling an opening by pushing a wall into it is a coplanar merge of two solids, not a move: the four
inner walls become interior and both caps lose their opening. That is CSG-shaped work and was not
attempted here. The supported way to fill an opening today is session 73's rule: draw a rectangle
(better: a shape matching the opening) in the opening's plane and push it to depth.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::moveIsNotCapturedByAWorldAxis`: a plate a metre up, base at (2, 2, 1), cursor
aimed 0.15 m off the red axis through the base and inside the snap budget. The move must land at
y > 2.05 (2.15 target) rather than on the axis at y = 2, keep its height, and commit off-axis.
Against the previous `tools.cpp` it reports y = 2.000, which is the reported behaviour.

New `tools_test::ctrlMoveWorksInALevelView`: the camera tilted up to -10 degrees so the cursor ray
misses the ground, then a Ctrl hover above and to the right of the base must give a valid target
with x > 2.3 and z > 1.3, and the commit must move the face up and sideways. Before the change the
hover was vertical-only, so z stayed at the base height.

### Documentation corrected in the same session

- `docs/PROJECT_GUIDE.md` still had M5 as "in progress" with Rotate, Scale, Tape Measure and Text
  listed as missing, M6 without a done mark, and M2 "done except splitting". All four are done, so
  the milestone table now says so.
- `docs/USER_GUIDE.md`'s limits still claimed a line across two coplanar faces stays loose. Sessions
  71 and 72 made those lines cut every band; the bullet now records that and keeps the part that is
  still true (a line that stops short of a face stays loose).

### Limits

- Not verified on screen: the pointer, the axis guides and the Ctrl gesture are Qt/overlay code,
  checked geometrically only (no display server here).
- A move no longer snaps its base point to the world axes either. That is deliberate — the same
  inference flag serves both clicks — and an arrow lock covers the case where an axis is wanted.
- Plain Move still holds the selection's height; vertical and free placement stay on Ctrl and the
  Up-arrow lock. Making every move triplanar would reverse session 60's requested behaviour.
- The push/pull findings above are diagnostic. Nothing in the kernel was changed for them.

## Session 74 — documentation polish

- Refined the README introduction and added C++20, Qt Widgets, and OpenGL badges.
- Tightened the User Guide introduction and launch requirements: one sentence on the workflow, the
  unit rule stated once, a build-and-launch heading, and a shorter note on the render checks.
- Written on a branch that diverged from the tool work below, so the two histories are joined by a
  merge commit. That branch could not create a GL context and left its checks at five of six; here
  `ctest --output-on-failure` passes 6/6 after the merge.

## Session 73 — a rectangle can fill an opening

Requested: the drawing tools should not be limited to one axis — with a cube whose side face has
been deleted, the rectangle tool should be able to make that face again.

### What was missing

`planeAt` took its plane from the face under the cursor and fell back to a horizontal plane through
the click. An opening has no face, and at the rim's corner the face that pixel happens to show is
one of the neighbouring walls, whose plane is perpendicular to the missing one (or the ground). So
the rectangle was drawn across the figure or on the ground and the hole stayed open.

### Added

- `openBoundaryCycles` collects the mesh's free half-edges (no twin) into closed loops: the rims of
  openings such as a deleted face, the open top of a box, or the base of a volume standing on
  another. A vertex with two free edges pinches, so that shape is skipped rather than guessed at.
- `rimPlaneAt` fits a normal to the rim the click landed on and refuses a non-planar one. The
  outward normal is the negated rim normal, because the face that closes the opening runs the rim
  in the opposite direction to the faces around it; that is what makes the new face stitch to them
  instead of stacking same-facing edges. A rim that lies in the picked face's own plane is left to
  the face path, so starting on a plate's edge still draws on the plate.
- `planeAt` asks the rim whenever the snap is an endpoint, midpoint or on-edge hit on one. The
  rectangle, circle, polygon and arc tools all start their shape through `planeAt`, so all four
  gain the behaviour.
- The cursor chooses the plane, not just the rim. `insideRim` tests whether the cursor ray meets
  the opening's polygon (boundary included), and the rim is taken when that hit is nearer than the
  face the pixel shows. Pointing into the middle of a deleted wall therefore draws on that wall,
  while pointing at a wall in front of the opening still draws on the wall. The tools now start
  from `planeAt`'s origin rather than the raw snap point, so a corner taken from the opening's
  plane really is on that plane.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::rectangleFillsAnOpening`: a 2 x 2 x 2 box with its +X wall erased (5 faces, a
4-edge rim), a rectangle from one rim corner to the other is previewed on x = 2 at 2 x 2, and the
click restores 6 faces, an outward +X wall, no free edges and a valid mesh. The same test caps a
box whose top was erased (preview on z = 2, closed again), checks that pointing into the middle of
the opening draws on the opening's plane while a cursor on the front wall draws on the wall, and
checks that a rectangle started on a plate's edge still draws on the plate. Built against the
previous `tools.cpp` the test reports 12 failing checks; built against a rim-only variant (the
cursor rule removed) it reports 9, so both halves are pinned.

### Limits

- Only planar rims are used; a non-planar opening keeps the old behaviour.
- The opening wins whenever the cursor points into it and no face is nearer. That is the requested
behaviour, but it means the floor inside an open box cannot be drawn on while looking into the
box: the opening's plane is taken instead.
- Not verified on screen: plane choice and the committed face are checked geometrically
  (no display server here).

## Session 72 — a line reaches the top edge across a seam

Reported twice. First: a cube with its top face extruded gives two volumes sharing a seam at mid
height; a line drawn on a side wall from the bottom edge to the top edge stops at that seam, or
starts from it, so the figure never gets the whole-height line. It worked only for
midpoint-to-midpoint. Then, with **three** volumes stacked (two Ctrl pushes), the lines landed but
only the bottom and top walls were cut — the line went missing in the middle band — or only the
middle band was cut. The two halves had different causes.

### What was wrong — the snap

Inference ranked geometry that is hidden behind a face exactly like geometry that is visible
under the cursor. In a close perspective view the far wall's seam (x = 0, hidden behind the near
wall) projects about 12 px from the near wall's top edge, which is inside the opposite-boundary
budget, and it took the snap. The line then ended at the middle edge and `addEdge` cut nothing —
the second segment became a loose edge. The same loops place the first click, which is how a line
could start at the seam instead of the bottom edge.

### What was wrong — the cut, on three stacked volumes

Each Ctrl-pulled volume keeps a private copy of its base rim lying exactly on the face below it
(sessions 67–70). Drawing a full-height line splits every wall band, and `insertVertexOnEdge`
split the middle band's rim at a point where that private rim coincides with the edge beneath.
`addVertexWelded` returned the vertex already there, which put the middle wall's new edge on top
of an edge that already held two faces (the volume below's wall and its cap). `rebuildFromLoops`
refused that third face on one edge, `insertVertexOnEdge` returned -1, and `cutFace` gave up — the
middle band was left uncut and the segment was dropped, because `addEdge` returns as soon as any
cut succeeded. Which bands failed depended on where the new corner landed: a split that lines up
with an edge below is refused, one that falls inside a segment below is fine. That is why some
lines were cut everywhere, some in the middle only, and some only above and below.

### Fixed

- `infer()` keeps two candidate tiers. `considerSnap` asks `hiddenBehindFaces` and sends a covered
  candidate to `considerHidden`; a hidden candidate is used only when nothing visible won at
  `kRankOnEdge` or better. Hidden geometry still snaps when the cursor is over empty space, which
  is what makes snapping through a surface useful (session 65 left inference alone for that
  reason); it just never outranks what is under the cursor. The vertex, edge, midpoint and
  cross-face candidates all use it.
- `oppositeBoundaryHit` now keeps the candidate nearest the cursor across every coplanar face in
  the region instead of returning the first face's answer, and records the face on the snap. A
  midpoint that is off the plane of the face being drawn on no longer outranks the boundary hit.
- `Mesh::insertVertexOnEdge` retries the split with a private vertex (`addVertex`, no welding)
  when the welded one is refused. Welding still happens wherever it is valid, so a shared edge is
  still stitched; the retry only keeps two coincident surfaces apart, which is the convention
  Ctrl-pulled volumes already follow. The stray vertex from the refused attempt is pruned by the
  rebuilding mesh.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::lineIgnoresAHiddenSeamOnTheFarWall`: two stacked volumes seen from a close
perspective, the far wall's seam confirmed hidden and within the cross-face tolerance of the
cursor, then a line from the bottom edge must reach the top edge (visible point, z = 2), and the
click must cut both wall faces (13 faces, no loose edge, mesh valid). The same test file's
`lineAcrossAStackedSeamReachesTheTopEdge` covers the wider views. Built against the previous
`infer.cpp` the two together report 16 failing checks, so the tests pin the reported behaviour.

New `tools_test::linesCutEveryStackedWallBand`: three stacked volumes, four full-height lines
through the LineTool at x = 0.3, 0.7, 1.3 and 1.7. Each line must cut all three wall bands (3, 6,
9, 12, 15 front-wall faces), leave no loose edge, and keep the mesh valid. On the previous
`mesh.cpp` that test fails on lines 2–4 (8, 11 and 13 faces), which is exactly the reported
"line missing in the middle". Vertex counts stay bounded: 24 before the lines, 28/34/38/44 after,
because a refused weld adds one private vertex per coincident rim rather than accumulating. Saving
the same model through `saveDocument`/`loadDocument` was checked by hand: 28 faces and 44
vertices reopen as 28 faces and 44 vertices, valid, so the extra coincident rim vertices do not
bring back the session-70 reload failure.

### Limits

- Not verified on screen: the snapping and the commit are checked geometrically, but the
  interactive result was compiled only (no display server here).
- At a very wide zoom the visible seam on the near wall can be as close to the cursor as the top
  edge; a tie there still goes to the seam. That is the tolerance, not the hidden-geometry bug.
- A Ctrl-pulled volume still keeps a private base rim, so the coincident faces it stands on
  z-fight and the saved document carries duplicate vertices along that rim. This session only
  stops those duplicates from blocking a cut; sharing one surface needs geometry in its own
  context (groups/components owning a mesh), which is the next milestone.
- The remaining WIP notes session 71 recorded (a line stopping at an intermediate edge while
  drawing) are covered by the same test; nothing else in that session was reopened.

## Session 71 — context menu, snapping, and move refinements

- Removed Properties and Cancel Current Tool from the viewport's right-click menu. Added Copy for
  face selections; it enters copy-placement mode, and the Move tool creates an independent copy
  when the target point is chosen. The source faces remain in place.
- Opposite-edge inference now searches all faces in the same plane, including disconnected coplanar
  faces. This lets a line continue across the coincident side walls made by Ctrl push/pull.
- A straight-across target can now replace a nearby midpoint snap when it is closer to the cursor.
  The seam midpoint still wins when the cursor is aimed at it, while a cursor closer to the far edge
  reaches that edge instead of ending the line at the seam.
- Normal Move previews now intersect the cursor ray with the horizontal plane through the base
  point when the cursor is over a face or empty space. Explicit edge, vertex, and axis snaps remain
  available; this avoids sideways jumps caused by clamping a hit on another face to the base height.
- The across-face line still does not behave as expected at the intermediate edge: the user reports
  it often stops at the seam or starts there, even though the snap itself is correct. This remains
  unresolved.
- `cmake --build build` succeeds. `ctest --test-dir build --output-on-failure` passes 6/6 when run
  outside the sandbox with host graphics access. The current tests do not cover the remaining line
  interaction issue.

## Session 70 — a saved volume standing on a face reopens

Fixed the limit session 69 left open: a document containing a Ctrl-built volume could fail to reopen.

### What was wrong

The writer stored every face as bare corner coordinates, so the reader could only rebuild topology
by welding coincident vertices. A Ctrl push stands a volume on the face it was pulled from, and that
volume owns a private copy of its base boundary sitting exactly on the face's corners. On load those
welded into the face's vertices, every boundary edge then held the surface face, its neighbour and
the volume wall — three faces on an edge — and the reader refused the file.

### Fixed

- `.wb` is now version 4: the file carries the mesh's vertex table (`vertex x y z` lines) and each
  face lists indices into it. Loading restores the exact topology and never welds by position, so
  deliberately separate corners stay separate. Only vertices used by a face are written, so edit
  leftovers do not accumulate in the file.
- `Document::addVertex` and `Document::addFaceFromVertices` are the reader's restore path: no
  welding, no containment split. Version 1–3 files keep loading through the old positional path.
- The guide records the format decision (§7.11) and the push section no longer claims coincident
  caps make a file unopenable.

This is the file-format half of session 69's "sharing the floor" note. The Ctrl volume still has a
coincident underside and the face it stands on, which z-fights in the viewport; truly sharing one
surface needs geometry in its own context (groups/components owning a mesh), which is the next
milestone. Saving and reopening no longer depends on that.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `io_test::volumeStandingOnAFaceRoundTrips`: a 2 x 2 x 1 box, a Ctrl push of its top by 0.5 m
(11 faces, 16 vertices, 4 of them coincident with the top face's corners), save and load. The file
reopens with 11 faces and 16 vertices and validates; welding would have merged the coincident four
and refused the file. New `io_test::olderFilesStillLoad` pins version 3 compatibility: two faces
sharing an edge by coordinates load as 2 faces and 6 welded vertices.

## Session 69 — a push that lands on a face leaves one face, not two

Looked at `projects/1.wb`, which carries the note "two faces that count as one" next to the lower
rail of a small table frame.

### What the file shows

- 83 faces, 1 loose edge, 1 label. Loading it with the current reader **fails**: `Line 24: a face
  could not be rebuilt`. The saved polygons share vertices by position, so on load faces that were
  separate copies weld together: 18 edges end up with 3–5 faces each (5 on the upper-ring corner at
  `(0.23, -1.214)`), and the reader rightly refuses that.
- There are three coincident face pairs: the lower rail's end caps against the leg walls (faces 38
  and 81, 45 and 76, partially overlapping), and a fully doubled patch on the upper ring (56 and
  57). Those are the "two faces that count as one": the same patch modelled twice, one facing each
  way. They z-fight in the viewport and are what makes the saved file unreadable after welding.
- The loose edge at `z = 0.0299` on the `y = -1.214` wall lies inside face 37 without cutting it.
  A simple line across a solid wall does split (rechecked), so this is not the session-30 failure;
  it does not explain the tag and is left as it is.

### Fixed

- `Mesh::extrudeFace` and `Mesh::extrudeFaceDetached` no longer add a cap when an existing face
  already covers the whole patch: that face closes the volume instead. A free-standing source face
  that is pushed onto a wall is dropped for the same reason. `Mesh::extrudeFaceStep` refuses a push
  whose top would land on another face, since a step there has nowhere to stand.
- New private `Mesh::pointWithinFace` (on the plane, inside or on the boundary, outside openings)
  and `Mesh::faceCoveringLoop` (the covering face, or -1). The check is conservative: only a cap
  whose every corner is covered is left to the existing face.
- The tool is unaffected: `PushPullTool` stores the source face, not the returned index, so typed
  corrections still retarget the same pull.

### Limits

- The checked-in file is not repaired. Its duplicates are already in the saved polygons, and the
  reader cannot reconstruct which one to drop; a fresh model built with this fix has none.
- A Ctrl volume still owns a private copy of its base boundary, so its base rim welds onto the
  surface it stands on and a document containing one can still fail to reopen for that reason.
  Sharing the floor, as session 67 noted, is the real fix and is not done here.
- A cap that only *partly* overlaps an existing face is still added as its own face.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `kernel_test::testPushLandingOnAFaceLeavesOneFace`: a free-standing 1 x 1 square pushed 4 m
onto a 2 x 2 box wall, and a Ctrl push of a wall whose cap lands on a far box's wall. Both keep one
face on the patch, add four walls and no cap, and validate. On the previous kernel the same test
fails four times (12 and 17 faces, the patch counted twice).

## Session 68 — a plain push builds a step; only Ctrl stands a volume

Follow-up to the session 67 check: the user expects new geometry only with Ctrl. A push without Ctrl
now never creates a figure of its own.

- New `Mesh::extrudeFaceStep(face, distance)`. The face leaves the surface and becomes the top of a
  **step**: walls stand on the boundary it had, and the cap takes over its stable face id, so its
  colour, its selection and its component membership travel with it. The neighbours keep their own
  shape, so the figure stays one closed solid.
- `Mesh::pointIsInsideFace` and `Mesh::wallSweepsIntoNeighbour` were lifted out of
  `extrudeFaceDetached` into private helpers, and both volume paths now share the coplanar-sweep
  guard. The step refuses a push whose walls would land on another face.
- Routing in `extrudeFace` for a face with stitched edges: `asNew` (Ctrl) still builds the detached
  volume; a border edge (a side of such a volume) and `NeighbourEffect::Tilt` build a step; a flip is
  refused; anything else moves the face and stretches the neighbours. There is no automatic detached
  fallback any more, so a push that cannot become a step is **refused** instead of quietly standing
  a volume — including a push into the figure, which would have hidden a volume inside it.
- Measured: a 2 x 2 x 1 box with its top split in two, one half pushed by 0.2, gives 11 faces (the
  half is replaced by four walls and a cap), the other half stays flat at z = 1, the raised top is at
  z = 1.2 with the half's old face id, and the signed volume is the box plus the raised half (4.4).
  Pushing a wall of the step grows the step the same way. Pushing a side of a Ctrl-built volume now
  grows that volume instead of adding a second one beside it.

### Limits

- Only forward pushes make a step. A push into the figure (a recess) needs the surrounding faces
  split differently and is refused for now.
- A stitched face with an opening (a ring) still stands a detached volume without Ctrl; the step
  path handles a single outer loop only.
- A Ctrl volume still has no floor of its own, so a push that would sweep a wall onto a coplanar
  neighbour is refused.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

Tests updated for the new answer: `kernel_test::testPushOnHalfADividedTopBecomesAStep` (11 faces,
face id preserved, volume 4.4, a wall of the step can be pushed), new
`testPushIntoADividedTopIsRefused` (nothing added or left behind), and
`testExtrudeChainStandsVolumesApart` now checks that the plain side push grows the Ctrl volume
instead of making a third figure. `tools_test::pushPullOnHalfADividedTop` expects the step (11 faces,
one flat half, undo back to 7). `testSplitSidePushDoesNotOverlapBottom` expects 11 faces for the
outward split-side push.

Not verified on screen: the step is checked geometrically and by signed volume; the shaded result
was not seen (no display server).

## Session 67 — what Ctrl push/pull actually creates

Asked: a cube, its top split, then a face extruded — is that a new object, and does extruding a
side face of that new object create yet another one? Expected only with Ctrl.

Checked with the kernel directly (no behaviour changed):

- Ctrl on one half of the split top gives 12 faces and 8 new vertices, none shared with the half it
  stands on. Moving the new cap leaves the face underneath exactly where it was, so the volume is
  independent geometry, not part of the same surface.
- Extruding a side face of that volume adds another five faces on 8 more fresh vertices. This
  happens **without** Ctrl as well: the side has a border edge along its private base, so the push
  cannot move the face without lifting that base off the floor the volume stands on. `border > 0`
  sends every such push to `extrudeFaceDetached` (session 34), with or without Ctrl.
- A plain push on half of a divided top also builds a detached volume, because the neighbouring
  half would have to be bent into a ramp (`NeighbourEffect::Tilt`, session 31).
- Neither result is a group or component. The Collections panel lists nothing new and clicking one
  face selects only that face; the volumes are separate geometry inside the same shared mesh.

So "a new object per Ctrl push" holds for the geometry but not for object identity, and the plain
push creates new volumes too. Both are the documented fallbacks in `docs/USER_GUIDE.md`, not
accidents; changing either is real work:

- plain push that stays on the same solid needs the neighbouring faces split along the seam (a
  vertical step) instead of being left untouched;
- a Ctrl volume that can be pushed on its sides needs to own its floor, which means sharing the
  face it stands on rather than copying its boundary.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `kernel_test::testExtrudeChainStandsVolumesApart` pins the measured behaviour: counts, fresh
vertices for both new volumes, and the floor staying put when the cap moves.

## Session 66 — Escape unwinds one layer at a time

Reported: while editing a component, pressing Escape to stop drawing a line also closed the
component. Escape checked the open component before it looked at the tool.

- New `Viewport::toolHasPendingAction()`: line anchor, rectangle corner, circle or polygon centre,
  arc start, move base, rotate pivot, scale pivot, tape start, text anchor. Selection, push/pull,
  offset, fillet and eraser act on a click, so they have nothing pending.
- Escape now handles that first by restarting the active tool (`setTool(tool_)`), which drops the
  half-finished action while keeping the tool selected, the selection, and the open component.
  Only when nothing is pending does Escape close a component, and only with no component does it
  cancel the tool and clear the selection as before.
- Every tool was checked for the same problem: the single check above covers them, and each tool's
  `activate()` (which `setTool` calls) is what clears the pending state.
- One behaviour change worth knowing: abandoning an action no longer clears the selection as a side
  effect. Outside a component, Escape with a move or rotate base point now keeps the selection; the
  next Escape clears it.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::toolsAbandonAHalfFinishedAction`: for line, rectangle, circle, arc, move, tape and
text, the first click leaves the tool with a pending action, `activate()` clears it, and the document
is untouched.

Not verified on screen: the key handling and the restart path are Qt code, compiled here but not
seen on a display (none available).

## Session 65 — a face hides the geometry behind it

Reported: clicking a component (a cube) selected an edge of its far side instead of the front face,
because the edge that projects under the cursor was picked first even though a face covered it. The
user's point: that is what X-ray is for, and X-ray is off.

- New `wb::hiddenBehindFaces(mesh, camera, point)`: shoots the ray back through the point's own
  pixel and reports whether any face is hit closer to the eye (with a depth-relative epsilon, so a
  shared corner or boundary edge is not reported as hidden). `wb::closestPointOnHalfEdge` gives the
  edge candidate's depth-test point.
- `InferQuery::seeThrough` carries the x-ray state; the viewport sets it from `xray_` in
  `inferQueryAt`, so no tool has to know about the renderer.
- `SelectTool::hover` and `MoveTool`'s entity picker drop a vertex or edge hit when it is hidden and
  fall through to the face. The eraser does the same for the mesh edges it would erase. The context
  menu's own vertex/edge picks are filtered the same way, since they bypass the selection tool.
- X-ray keeps the old behaviour everywhere, which is exactly what it is for.

Inference for drawing tools is deliberately untouched: snapping a line to geometry behind a surface
is useful (and the cross-face extension is defined in terms of faces), so only picking changed.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::hiddenGeometryIsNotPicked` builds a 2 x 2 x 1 box and hovers the projection of a
back bottom edge and of a back bottom corner. Both are confirmed hidden by the body; the raw
`pickEdge` is confirmed to return that hidden edge (the reported misfire); the selection tool
reports `Face` and clicking selects a face with no edges in the selection. With `seeThrough` set the
same two cursors report `Edge` and `Vertex` again.

Not verified on screen: the hover highlight follows the corrected pick, but the interactive result
was compiled only (no display available here).

## Session 64 — a line reaches the far edge across seams

Reported: drawing a line from one edge to another works on an unsplit face, but once edges in
between have split it, the line no longer snaps to the far edge and does not end up straight.

Diagnosis: `oppositeBoundaryHit` (the Line tool's cross-face extension) walked only the half-edges
of the face the anchor sits on. With a seam between the anchor edge and the edge being aimed at,
the only boundary it could see was the seam, and the ray fallback then chose the *nearest* crossing
along the ray — the seam — and dropped the candidate once it was more than 28 px from the cursor.
The result was an `On Face` hit at the cursor, so the line stopped in the middle of the plate and
`Document::addEdge` had nothing to cut there.

- The boundary set is now built from the coplanar faces connected to the anchor face (flood fill
  through shared edges, comparing face normals), so a split face behaves like the single face its
  pieces came from, whatever number of seams lies between.
- The ray fallback now picks the crossing whose projected point is nearest the cursor rather than
  the nearest one along the ray. The cursor names the boundary; with no seam the two rules agree.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::lineSpansSeamsToTheFarEdge`: a 4 x 2 plate split by one seam, a line anchored on
the left edge and aimed just short of the right one snaps to x = 4 at the anchor's y, and
drawing it cuts both halves (4 faces). The same plate with two seams does the same, and an unsplit
plate produces the identical snap kind.

The test failed before the change (end at x = 3.75, only 3 faces after the cut), which is the
reported behaviour.

## Session 63 — geometry drawn in a component joins the component

Reported: after opening a component, adding a face, and leaving, the new face was not part of the
component — the edit context had no effect on membership.

- `Document::setActiveComponent` / `activeComponent` hold the open component. It is a working
  context, not document state: it is not in the undo snapshot, and `clear()` resets it.
- `Document::record` now calls `captureIntoActiveComponent(before)` first. Any face whose stable id
  did not exist in the pre-edit snapshot is appended to the open component's `faceIds`. Because
  every mutation records exactly one snapshot, this covers drawing (including a shape that splits a
  component face into a ring plus an inner face), push/pull, offset, fillet and line loops, without
  each tool needing to know about components.
- The viewport sets the active component in `beginComponentEdit` and clears it in
  `endComponentEdit`, `reloadDocument` and when the mode closes itself.
- Undo is unaffected: the snapshot taken before the edit holds the old membership, so undoing the
  face also removes it from the component again.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::editingAComponentCapturesNewFaces`: a one-face component, a face drawn inside it
(the outer face splits, both pieces end up in the component), a face drawn away from it (also
captured), a face drawn after `setActiveComponent(-1)` (not captured), undo of both captured faces
restoring membership, and erasing a member keeping the other one.

## Session 62 — a component opens for editing

Requested: right-clicking a face that already belongs to a component should offer "Edit component"
(not another Make Component), and that action should enter a view that shows the user is editing
just that component, with Escape returning to the normal view.

- `Document::componentFaces`, `componentIdForFace` and `componentName` resolve a component's faces
  from its stable face ids, so a scope built from them survives edits and undo renumbering.
- `SelectTool::setFaceScope` restricts picking to a set of faces. Out-of-scope faces, and the edges
  and vertices only they use, are not hover targets and cannot be selected; a click inside the
  scope takes the face on its own instead of its whole component, and a box selection stays inside
  the component. Lowering the scope restores the old whole-component behaviour.
- `Viewport::beginComponentEdit` / `endComponentEdit` hold the mode (`editComponent_`). Opening one
  frames the component with the camera, switches to the pointer tool, scopes the selection and
  draws a banner over the canvas ("Editing component “X” / Esc returns to the whole model"); the
  status bar shows `Editing X` instead of the projection mode. Escape ends the mode, as does
  right-click -> Finish Component Edit.
- `rebuildModel` re-resolves the scope from the component's ids on every rebuild and closes the
  mode when the component has no faces left; `reloadDocument` (New, Open) closes it too.
- Context menu: a face in a component shows "Edit Component “name”" where Make Group /
  Make Component… used to appear. Faces outside components are unchanged.

The rest of the model stays visible and still snaps while a component is open: this is a working
context, not an isolated document. That is deliberate — aligning against other geometry is the
main reason to be in edit mode — and it is recorded in the user guide.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::componentEditScopesSelection`: a component of two plates plus one ungrouped plate
confirms the lookups (`componentIdForFace`, `componentName`, `componentFaces`), that a plain click
takes both component faces, that with the scope set the same click takes only the clicked face, that
the ungrouped plate is neither a hover target nor clickable, that a box selection catches only the
two component faces, that lifting the scope restores whole-component picks, and that erasing a
member leaves the other one in the component.

Not verified: the banner, the status label and the Escape/menu wiring are Qt code — compiled here
but not seen on a display (none available). `MoveTool` still picks its own face when nothing is
selected, so a click outside an open component can move outside geometry; use the pointer tool to
select inside the component.

## Session 61 — Ctrl frees a move from the ground

Requested: keep the ground-plane move as it is, but make it possible to take an object below the
ground when the user holds Ctrl.

- `MoveTool::setFreeHeight` (Ctrl, set by the viewport on mouse press and mouse move, the same way
  push/pull gets Ctrl) drops the height clamp. `activate` clears it.
- A free move does not simply stop clamping, because inference almost always finds the ground plane
  and would still pin the selection at z = 0. When the hit is the empty-ground fallback
  (`SnapKind::None`), the height is taken from the blue axis through the base instead, so the
  cursor's vertical position chooses the elevation and the selection can go below the ground. Any
  real snap (face, edge, vertex, axis) still wins, so a Ctrl move can also land exactly on geometry
  at another height.
- The prompt reports the two modes: "… along the ground - click the target, type a distance, press
  Up to move up, or hold Ctrl to move freely", and "… freely - click the target point, or type a
  distance" while Ctrl is down.
- User guide updated in Selection and Move.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

`tools_test::moveStaysInTheGroundPlane` gained a Ctrl block: a plate at z = 2 with Ctrl held and the
cursor below the ground ends below z = 0 with its 16 m² area intact and the mesh valid, and a plain
move of the same face afterwards holds the selection's height again. The Ctrl gesture itself (the
modifier reaching the tool) is Qt input code, compiled but not seen on a display (none here).

## Session 60 — a move stays in the ground plane

Requested: moving an object should slide it along the ground instead of dropping it below, and
moving anything below the ground should be deliberate.

- `MoveTool::hover` now holds the inference point's height at the base point's height, so the
  cursor picks the destination in plan and the selection keeps its elevation. Dragging a box whose
  base sits on the floor no longer pushes it through the floor when the cursor leaves the top.
- The blue axis lock (Up arrow) is the deliberate way to move vertically: with `lockedAxis == 2`
  the height is left to the axis snap, so a move can still be lifted or pushed down. No other code
  path moves geometry vertically except push/pull, which was already the tool for going below the
  ground.
- Move now stores its own `SnapHit` and exposes `snap()`. The viewport used to infer a separate
  marker point without the move's base, so the marker and status described a different point from
  the one the object would land on; `activeSnap` reads `moveTool_.snap()` instead, which also puts
  an axis guide on the right axis line while moving. The useless Move branch in `hoverTool` is gone.
- The Move prompt reads "… along the ground - click the target, type a distance, or press Up to
  move up", and the user guide records the behaviour in Selection and Move.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::moveStaysInTheGroundPlane`: a plate one metre up, dragged with the cursor over the
ground, keeps every vertex at z = 1, keeps its 16 m² area and stays valid; the same document with
Up held lifts the face above the ground. The preview text and marker are Qt/overlay code, compiled
but not seen on a display (none here).

## Session 59 — the world axes work as guides

Requested first: drawing or creating anything should be able to use the red, green and blue axes as
a guide.

- **Axis-line inference.** New `closestOnAxisLine` in `infer` solves the closest point between the
  cursor ray and an infinite world axis, and `infer` now considers the three axes through the origin
  whenever `allowAxis` is on. Previously only an axis through an existing anchor could be snapped,
  so a first point in an empty document never landed on one. The new candidate has its own rank
  (`kRankAxisLine`, below `OnFace`), so clicking geometry never jumps onto a distant point of an
  axis; it replaces only the ground-plane fallback. `kRankNone` moved from 6 to 7 to make room.
- **Arrow-key axis lock.** `InferQuery::lockedAxis` (0 = X, 1 = Y, 2 = Z, -1 = free) outranks every
  inference and keeps the point on that axis through the anchor, or through the origin before the
  first click. `Viewport` owns the lock: Right locks red, Left green, Up blue, and the same arrow,
  Down, Esc or a tool change releases it. It is latched, not held, so typed dimensions follow the
  axis; `LineTool::currentDirection` now returns the locked axis for typed lengths and resets it in
  `activate`. `toolTakesAxisLock` limits it to Line, Rectangle, Circle, Polygon, Arc, Move, Tape
  Measure and Text. The status bar names the locked axis.
- **Visible guide.** While a point is on an axis, `Viewport::updateOverlay` draws a dotted line in
  the axis's own colour through the point, about a viewport either side, so the constraint shows
  rather than being implied by the status bar. This applies to both the guide and the anchored
  axis snap.
- **Move's marker follows its own point.** `hoverSnap_` for Move was inferred without the base point,
  so its marker and status described the origin axis rather than the point being moved. It now uses
  `MoveTool::base()`, which also puts an axis guide on the right line while moving. Select keeps
  `allowAxis = false` for its marker, so it never advertises a snap it cannot use.

### Verification

```
cmake --build build        -> succeeds, no compiler warnings
ctest --output-on-failure  -> 6/6 passed (render_smoke included)
```

New `tools_test::axisGuidesAndLock`: a cursor two pixels off the projected red axis snaps onto it in
an empty document and stays near the cursor; a Z lock holds the point on the blue axis with the
cursor far from the projected line; a locked line with a typed length commits `(0,0,0)` to `(0,0,2)`;
and a face under the cursor still outranks the axis guide. The arrow keys, the dotted guide and the
status text are Qt/overlay code, so they were compiled but not seen on a display (none here).

## Session 58 — concise README

Rewrote `README.md` for the repository landing page: a one-line description, the draw/split/extrude/
assemble loop, four feature bullets, requirements, and the install/build/test commands.

- Every command now sits in its own `bash` fence so GitHub shows a copy button, and the blocks
  contain only the command — the per-distro comments moved out to labels above the blocks, and the
  Debian two-liner became one `&&` line.
- The test command is now `ctest --test-dir build --output-on-failure`, so it no longer needs a
  preceding `cd build`; verified from the repository root.
- Dropped the Architecture section and the closing scope paragraph; the Project Guide and User
  Guide links are unchanged.

### Verification

```
ctest --test-dir build --output-on-failure -> 6/6 passed
```

## Session 57 — documented build dependencies and added CI

Checked whether a fresh Linux machine can build the project. A `git archive` export to `/tmp`
configured, built and passed all 6 tests with no files outside the repository, so the tree is
self-contained; the only external inputs are the toolchain, Qt 6, OpenGL and GLM.

- `README.md` now gives package-manager commands for Arch, Debian/Ubuntu and Fedora, and states the
  C++20 compiler, Qt module, GLM and runtime GL requirements explicitly. The Debian/Ubuntu package
  names (`qt6-base-dev`, `libglm-dev`, `libgl-dev`, `libgl1-mesa-dri`, `libegl1-mesa-dev`) were
  checked against the noble package index.
- The test section explains that `render_smoke` needs an offscreen GL context, that Mesa's llvmpipe
  is enough, and that `LIBGL_ALWAYS_SOFTWARE=1` helps on GPU-less machines.
- New `.github/workflows/ci.yml` installs those dependencies on `ubuntu-latest`, configures with
  Ninja, builds, and runs `ctest` with software GL. It has not run yet (no remote/CI here).

### Verification

```
git archive HEAD -> clean tree
cmake -S ... -B build -G Ninja -> configures
cmake --build build            -> succeeds, no compiler warnings
ctest --output-on-failure      -> 6/6 passed
```

## Session 56 — floating Groups & Components panel

The modal `showGroups` dialog is replaced by a non-modal side panel that sits in the viewport next
to the Properties panel.

- New `CollectionsPanel` (`src/ui/CollectionsPanel.{h,cpp}`) lists every group and component with
  its face count and offers Select, Rename… and Remove. It works against the shell's live
  `Document`, emits `documentEdited` for renames/removals and `facesSelected` with mesh face
  indices for Select. It is styled like the Properties panel and collapses through
  `collapseRequested`.
- `MainWindow` gained a right-hand icon rail (`sidePalette_`) with Properties and Groups &
  Components buttons; the panels open and close from it. `layoutSidePanels` places the rail and
  stacks the open panels, scaling them to share the viewport height so they never overlap.
  `View -> Properties` and `View -> Groups & Components` are the checkable equivalents, and the
  Edit menu now uses the same Groups & Components action instead of the old dialog entry.
- `refreshProperties` also refreshes the collections list when it is open, so the panel follows
  document and selection changes. Renaming or removing from the panel refreshes the viewport,
  properties, status and title.
- Removed the old `MainWindow::showGroups` body and its now-unused Qt includes; the previous
  revision did not compile because the declaration had already been dropped.

### Verification

```
cmake --build build            -> succeeds, no compiler warnings
ctest --output-on-failure      -> 6/6 passed (render_smoke included)
```

The panel is Qt Widgets code, so it was compiled but not clicked on a display (none here). The
document mutations it calls (rename/remove group and component, select by face id) are already
covered by the existing IO/tools tests.

## Session 55 — right-click keeps the multi-selection

Reported: with several faces selected, right-clicking one of them collapsed the selection to that
face, so the menu lost the actions for the rest.

- Cause: `Viewport::mousePressEvent` treated any right press with a tool running as "cancel the
tool", and `cancelTool()` clears the selection. With the Select tool active that wiped the
selection before `contextMenuEvent` ran; the menu then selected the face under the pointer.
- Fix: the right-press cancel now skips `ToolKind::Select`, whose job is building the selection and
  which the context menu handles itself. Drawing tools still cancel (and clear) as before.
- The menu header now reports the size of the selection ("6 faces selected") instead of "Face
  selected", so it is obvious the whole selection is in play.

### Verification

```
cmake --build build            -> succeeds, no compiler warnings
ctest --output-on-failure      -> 6/6 passed
```

This is Qt event handling, so it is compiled but not exercised on a display (none here). The
selection-preserving branch itself (`contains(current.faces, faceHit)`) was already in place and is
unchanged; the fix is that it is now reached with the selection intact.

## Session 54 — height snapping, cursor polish, hole-aware fillets and merge

### Push/pull matches a neighbouring height

- `PushPullTool::snapToParallelPlane` runs after the free cursor measurement. It compares the drag
  offset with the plane distance of every parallel face and, within 6 screen pixels of one, snaps
  the offset onto that plane and marks the face as `targetFace_`, so the same tint as "push/pull to
  here" shows what it matched. The threshold uses the projected normal length, the same scale
  `measure()` uses, so it feels the same at every zoom. The face's own plane and non-parallel faces
  are skipped; pointing at a face still takes precedence.
- Prompt now says "aligned with a face" because the target can come from either snap.

### Cursor polish

- The drawing crosshair is smaller (26 px logical, 5 px open centre) and gained an optional centre
  dot (`Viewport::setCursorDot`, **Settings -> Cursor Dot**, off by default). The dot is 2 px, far
  smaller than the 7-8 px snap markers, so it does not hide them.
- The Eraser and Push/Pull tools get a small badge in the crosshair's lower-right quadrant (a
  tilted eraser block and a vertical double arrow). The hotspot stays clear for all tools.

### Hole-aware kernel work

- `Mesh::filletEdge` no longer refuses faces with openings. It rewrites each adjacent face's outer
  boundary and `rebuildFromLoops` carries the faces' other loops through by stable face id, so an
  opening survives. A directed-edge pre-check runs before any vertex is added: an edge that lies on
  an opening boundary is refused transactionally rather than half-applied.
- `Mesh::mergeCoplanarFaces` no longer refuses holed faces. `boundaryLoopOf` became
  `boundaryCyclesOf`, which returns every boundary cycle of a coplanar group (outer boundary plus
  openings) and refuses a group that pinches at a vertex. The largest-area cycle becomes the merged
  face's outer loop and the others become its holes; a filled opening's fill face is part of the
  group, so its edges are interior and the opening correctly disappears.

### Verification

```
cmake --build build            -> succeeds, no compiler warnings
ctest --output-on-failure      -> 6/6 passed
```

New `kernel_test::testFilletingAHoledFace` (a hollow 2x2x1 box filleted on a cap edge keeps its
1x1 opening, keeps the cap id, stays valid, and loses only the rounded corner of its 3 m3 volume)
and `testMergingCoplanarFacesWithHoles` (a plain and a holed half become one 7.75 m2 face with one
opening; a ring plus its fill merge into a solid 8 m2 face). New
`tools_test::pushPullSnapsToAParallelPlane` drives the cursor to 0.19 m and checks the offset snaps
to 0.20 m with a target face, and stays free at 0.60 m. The cursor changes are Qt GUI code, built
but not seen on a display (none here).

## Session 53 — open-centre drawing cursor

Requested: the system crosshair hid the coloured point markers under it, so replace it for the
drawing tools.

- `makeCrosshairCursor` in `Viewport.cpp` draws a 30 px crosshair whose arms stop 6 px from the
  hotspot, leaving a transparent centre about 12 px across so the endpoint/midpoint/anchor markers
  show through. A 3 px white halo under a 1.2 px dark ink line keeps it readable on the pale grid
  and on dark geometry.
- The bitmap is built in device pixels with the painter scaled by `devicePixelRatioF()`, and the
  hotspot is the bitmap centre, so it stays centred on every display scale.
- `Viewport::setTool` uses it for every tool except Select and None, which keep the arrow. This
  covers line, rectangle, circle, polygon, arc, tape measure, push/pull, offset, fillet, move,
  rotate, scale, text and eraser.

### Verification

```
cmake --build build            -> succeeds, no compiler warnings
ctest --output-on-failure      -> 6/6 passed
```

The cursor is a Qt GUI resource and needs a display; it was compiled but not seen here (none). If
its arms still compete with the markers, the two constants to tune are `kGap` and `kSize` in
`makeCrosshairCursor`.

## Session 52 — reference lines are opt-in and stay local

Session 51's dotted reference lines interfered with ordinary drawing, so they are now off by
default and quieter when enabled.

- **Settings -> Reference Lines** (checkable, off at startup, like X-Ray not persisted) calls the new
  `Viewport::setReferenceLines`; `updateOverlay` only draws them when it is on. The tool still
  computes `referenceLines()` either way, so the geometry layer is unchanged.
- **Dropped their axis colouring.** They are always muted violet now, so a red or green dotted
  line can no longer be mistaken for axis inference. The drawing line keeps its axis colour.
- **Local instead of model-wide.** `referencesFor` sizes each reference to its own face: the
  farthest face vertex from the inferred point, or 1.5 edge lengths for a loose edge. The model
  bounding diagonal is no longer used, so a reference no longer paints across the whole scene.

### Verification

```
cmake --build build            -> succeeds, no compiler warnings
ctest --output-on-failure      -> 6/6 passed
```

The existing `lineReferenceLinesShowThePerpendicular` test still passes with the local span (the
reference from a 4 m square's midpoint reaches the opposite midpoint at 4 m with a 4.47 m radius).
The menu item itself was compiled but not clicked on a display (none here).

## Session 51 — line reference lines and axis-coloured previews

Two requests about reading a line while drawing it.

- **Dotted reference lines.** `LineTool::referencesFor` turns a midpoint or on-edge inference into
  a line through that point, perpendicular to its edge in the edge's face plane (the ground plane
  for loose edges). The span is the model's bounding diagonal, so the perpendicular from an edge
  midpoint reaches the opposite midpoint and the middle of the face; `updateReferences` draws it for
  the anchor and for the point under the cursor, and two of them cross where alignments meet. The
  anchor's reference is stored as finished geometry when the anchor is placed, not as a half-edge
  index, because committing a line can renumber the mesh. `referenceLines()` is the new accessor.
- **Axis colours.** New `wb::worldAxisOfDirection` (in `infer`, UI-free and unit-tested) classifies
  a direction as X, Y, Z or none. `Viewport` colours the line preview by the direction it actually
  follows, so a Shift-locked or typed line keeps its axis colour without relying on the snap kind;
  the old kind-based rule still applies to the other tools. Reference lines use the same colours,
  violet when not on an axis. Dashes are generated in world space at a constant ~6 px so the line
  stays dotted at every zoom, clipped to about a viewport either side of the inferred point so a
  model-wide reference at close zoom cannot produce hundreds of thousands of segments. The overlay
  is refreshed on camera changes as before.

### Verification

```
cmake --build build            -> succeeds, no compiler warnings
ctest --output-on-failure      -> 6/6 passed
```

New `tools_test::lineReferenceLinesShowThePerpendicular`: the axis classifier returns 0/1/2/-1 for
X, Y, Z and a diagonal; a line anchored on the bottom-edge midpoint of a square has a reference
perpendicular to that edge, collinear with the anchor and the opposite midpoint and long enough to
reach it; snapping the cursor to the opposite midpoint adds a second reference. The dashed overlay
and the axis colours are in `Viewport` and were built but not seen on a display (none here).

Known limitation found while testing: `infer` skips an edge when either of its endpoints projects
behind the camera, so a midpoint on a partly off-screen edge gets no reference line. That is
pre-existing inference behaviour, not changed here.

## Session 50 — Shift locks the line's direction

Requested: while drawing a line, holding Shift should hold the current direction until it is
released.

- `LineTool::setDirectionLock(bool)` records the request and captures the direction **at key-down**
  from the preview currently on screen, so the movement that presses Shift cannot re-aim it. If
  there is no anchor or the preview has no length yet, `hover` retries the capture once there is.
- While locked, `hover` projects the cursor's inferred point onto the locked ray: the direction
  stays fixed and the cursor only decides how far along the line the endpoint sits. The snap kind is
  cleared so a stale "On Axis" label does not contradict the lock, and the prompt appends "direction
  locked, release Shift to change it". Typed lengths use the locked direction through the new
  `currentDirection()` helper, even if the cursor is still on the anchor.
- `Viewport` hands the Shift state to the tool on mouse press and move, and now also implements
  `keyPressEvent`/`keyReleaseEvent` for `Qt::Key_Shift` so the preview changes the moment the key is
  pressed or released, without waiting for mouse movement. Releasing Shift, clicking the next anchor,
  Esc, or switching tools all free the direction.

### Verification

```
cmake --build build            -> succeeds, no compiler warnings
ctest --output-on-failure      -> 6/6 passed
```

New `tools_test::lineShiftLocksDirection`: a line aimed along +X locks, an off-axis cursor still
previews on the X axis at the cursor's distance, the click commits a segment whose far end stays on
the axis, and releasing Shift lets the next preview leave the old axis. The Qt key handlers were
built but not exercised on a display (none here).

## Session 49 — Ctrl latches for the pull, and typed push/pull corrections

Two push/pull behaviours reported as unnatural.

- **Ctrl no longer has to be held for the whole drag.** `PushPullTool::setCreateNew` latches the
  new-volume mode when a face is picked: `Viewport` hands it the modifier state on press and move,
  but once `activeFace_ >= 0` a `false` no longer turns it off. Pressing Ctrl mid-pull still turns
  it on, and `activate()` clears it after the pull, so the mode does not leak into the next one.
- **A finished push/pull can be retyped.** `applyDistance` with no selected face falls through to
  `resizeLast`, which mirrors the rectangle/circle correction: undo the pull's own step and redo it
  with the typed distance on the same face and with the same `asNew` flag, keeping one undo step.
  A revision guard refuses the resize after any unrelated edit, and a refused re-extrude redoes the
  original pull. `hasLastDistance()` gates the Viewport error path, and `previewDistance` shows the
  moved boundary from the stored pre-pull outline while the distance is typed. The prompt reports
  the pull's distance while the window is open.

### Verification

```
cmake --build build            -> succeeds, no compiler warnings
ctest --output-on-failure      -> 6/6 passed
```

New `tools_test::ctrlLatchesAndTypedPullsRetarget`: Ctrl held at the face pick still builds the
11-face new volume after `setCreateNew(false)` is called mid-pull, and the next pull starts plain;
a 4x3 plate is pulled 2 m, previewed and retyped to 3 m and 1 m (cap height and face count checked
each time), and one undo removes the whole extrusion.

## Session 48 — typed dimensions resize the shape just drawn

Finished the in-progress change in `src/tools/tools.h`: after a rectangle, circle or polygon is
committed, the Measurements box retargets that shape instead of requiring a new one.

- `RectangleTool` and `CircleTool` keep the last commit's plane, anchor, cursor direction, radius
  or size, and the document revision. `applySize`/`applyRadius` fall through to
  `resizeLast` when no corner or centre is pending; `previewSize`/`previewRadius` show the corrected
  outline before Enter. Repeated typed sizes keep resizing the same shape.
- `resizeLast` undoes the shape's own step and re-adds it at the typed size, so the change remains
  one undo step and the face is replaced rather than stacked. A revision guard refuses the resize
  if any other edit happened in between, and a refused re-add redoes the original shape. The vertex
  and face counts are unchanged for a same-segment resize.
- Only a click (starting the next shape), Esc, or a tool change ends the correction window. Moving
  the cursor deliberately keeps it open, since that is a natural movement after finishing a shape;
  the prompt says so while it is open. `Viewport::submitMeasurement` now accepts typed input when
  `hasLastSize()`/`hasLastRadius()` is true instead of asking for the first click.

### Verification

```
cmake --build build            -> succeeds, no warnings
ctest --output-on-failure      -> 6/6 passed
```

Also renamed a shadowed `probes` local in `tests/render_smoke.cpp` (a `-Wshadow` warning the
previous session left behind), so the build is warning-free again.

New `tools_test::typedSizeResizesTheLastShape`: a clicked 4x3 rectangle is retyped to 2x2 and 1x1,
keeping one face and four vertices with exact areas, and one undo removes it; moving the cursor then
retyping still resizes the just-drawn 3x3, while starting the next corner closes the window; a
circle is retyped from radius 1 to 2 while the vertex count stays 24 + 4, and a resize is refused
after an unrelated edit.

Agent-generated screenshots were removed from the tree and `build/`; the `render_smoke` test still
writes its own image into `build/` and that is expected.

## Session 47 — hole-aware push/pull, offset, crossing shapes, and edge edits

Closed the three limits from session 46.

### Offset and push/pull on faces with openings

- `offsetFace` now offsets every loop of a holed face. Positive distance grows the face (outer
  boundary out, openings shrink); negative distance shrinks it (outer boundary in, openings grow).
  The rings around all boundaries use the face's normal for winding, so the plane stays covered once.
  Degenerate offsets, collapsing openings, and welds onto old boundaries are refused.
- `extrudeFace` builds a ring solid when the face has openings and no stitched edges: source face
  as one cap, walls on every loop, and a far cap with the same openings. A stitched ring uses
  `extrudeFaceDetached`, which now also builds walls for every loop and a holed cap, so neighbouring
  faces are not dragged into a fold.

### Shapes crossing a face boundary

- New `Mesh::splitFaceByPolygon` builds the planar arrangement of the face and the drawn polygon,
  then replaces the face with every arrangement cell inside either region. The union is covered
  exactly once, with the shape's edges as real mesh edges. It refuses a disconnected arrangement
  (polygon wholly inside or wholly outside), leaving that case to `splitFaceByInnerLoop` or a new
  face. `Document::addFace` tries the containing split first, then repeats the crossing split for
  coplanar faces still overlapping the shape.
- A cell outside the target face but inside another coplanar face is skipped, so drawing across
  adjacent coplanar faces does not duplicate the covered area.

### Hole-aware edge edits

- `splitFace` supports a holed face when the chord does not touch or cross any opening, assigning
  each opening to the half that contains it. A chord through an opening is refused.
- `eraseEdge` handles openings: a border opening edge removes its face as before; a coplanar seam
  between an opening and an exact fill face dissolves the opening and removes the fill; outer-outer
  merges carry both faces' openings. Partial fills, two-opening seams, and other unsupported hole
  cases are still refused untouched.

### Verification

```
cmake --build build            -> succeeds, no warnings
ctest --output-on-failure      -> 6/6 passed
```

New `kernel_test` coverage: outward/inward offset of a ring with exact areas (120 m² and 96 m²),
ring push/pull volume (192 m³), a crossing rectangle producing three cells and 175 m² of union, a
chord splitting a holed face while keeping 100 m², and erasing a ring/fill seam dissolving the
opening. `tools_test` checks the same crossing split through `Document` and that undo restores the
single face. `docs/USER_GUIDE.md` records the new behaviour and the remaining hole limits.

Still refused or limited: fillet and coplanar merge on faces with openings; a chord that runs
through an opening; erasing a seam between a partially filled opening and its ring. The crossing
split requires the face and shape boundaries to form one connected arrangement.

## Session 46 — drawing on faces, depth-ordered snaps, and true holes

Worked through the three items listed as next steps: face-aware drawing, OnFace inference ordering,
and multi-loop holes.

### Face-aware shape tools

- `RectangleTool`, `CircleTool` (also Polygon), and `ArcTool` now take their drawing plane from the
  face under the first click. A new `ShapePlane` frame keeps `u x v` equal to the face normal, so
  rectangles keep the face's winding and circles/polygons lie exactly in its plane. With no face
  under the cursor the plane is horizontal through the hit point, preserving the old ground-plane
  behaviour. Inference points off the chosen plane are ignored and the cursor ray is intersected
  with the plane instead, so a shape cannot jump to a nearby wall or the ground mid-draw.
- Rectangle width/depth are now measured in the plane's own axes; typed sizes still point into the
  cursor's quadrant. Circle radius is the in-plane distance. Arcs were already 3D polylines; only
  their point acquisition changed.

### Inference depth ordering

The OnFace candidate now keeps the nearest ray/plane hit instead of calling `consider` per face.
Overlapping parallel faces no longer tie on pixel distance and depend on mesh order; `pickFace`
and the face snap use the same nearest-`t` rule.

### True multi-loop holes

- `Face` now stores a list of hole half-edge starts in addition to its outer loop. `addFace` accepts
  inner loops, normalises their winding relative to the outer boundary, and links all cycles into
  the same half-edge graph (hole edges share twins with the fill face when one exists).
  `faceLoops(face)`, `faceHoles(face)` and `faceHasHoles(face)` are the new accessors.
- `splitFaceByInnerLoop` no longer builds two bridged ring pieces. It gives the outer face a true
  inner boundary and adds the drawn polygon as a separate fill face, so a face can gain any number
  of openings. Repeated shapes on a holed ring add further holes. Erasing a fill face leaves the
  ring with a real opening.
- Triangulation projects every loop into the face plane, bridges holes into one simple polygon, and
  ear-clips it; the bridge's duplicated endpoints are ignored by the ear test. Picking, OnFace
  inference, selection, face area/perimeter, face movement and planarity checks all walk every
  loop. The renderer's existing edge pass draws hole boundaries for free.
- The `.wb` format is version 3. A face line uses `|` between its outer loop and each opening; older
  files still load with one loop. `Document::addFaceWithHoles` restores faces without re-running
  containment splitting.
- Operations that do not yet have a hole-aware plan refuse a holed face cleanly rather than
  corrupting it: push/pull, offset, fillet, `splitFace`, erasing a boundary edge, and merging
  coplanar regions. This is deliberate and recorded below.

### Verification

```
cmake --build build            -> succeeds, no warnings
ctest --output-on-failure      -> 6/6 passed
```

New coverage: `kernel_test` builds a sheet with two openings, checks three loops and exact
render-mesh area, then erases one fill and checks the remaining area. `tools_test` draws a
rectangle, polygon and arc on a vertical face (all corners stay on `y = 0`), checks that the nearer
of two parallel faces wins an OnFace snap, and picks a ring around an erased fill (the opening
returns no face). `io_test` round-trips a holed face and verifies its opening survives. `render_smoke`
now renders a blue ring with an opening and samples both the ring and the hole; `build/render_hole.png`
was inspected and shows the grid through the opening.

Remaining limits: a shape that crosses its face's boundary still stacks a coplanar face (the
containment split only handles a shape strictly inside); push/pull, offset and fillet of a holed face
are refused; and edge erase/split/coplanar merge are refused while a face has openings.

## Session 45 — white background, vanishing grid, and close-up push/pull

**Reported:** zooming toward a corner or endpoint made the background and ground turn white and the
grid disappear; zooming out had the same effect. Push/pull at that zoom then appeared to break the
viewport completely. Reproduced headlessly by rendering grid-like frames at the camera's zoom floor
(8 mm) and ceiling (50 km) and counting near-white pixels.

### Root causes and fixes

- **The translucent ground pass was lowering the framebuffer alpha.** Every normal render pass used
  `glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA)`. Where the grid's alpha covered the viewport,
  destination alpha fell below 1. QOpenGLWidget and `QImage` read the back buffer as premultiplied
  RGBA, so unpremultiplying a 0.85-alpha grey clipped to pure white and made the grid vanish. The
  viewport, grid, mesh and overlay passes now use `glBlendFuncSeparate` and keep destination alpha
  at 1, matching what the X-ray pass already did. `render_smoke` now asserts that every normal-view
  frame is fully opaque, in addition to its existing grid-coverage checks.
- **Push/pull measured a fixed one-metre normal.** `PushPullTool::measure` projected
  `origin + normal`. At 8 mm from a face that endpoint is behind the eye, `project()` returns
  false, and the tool silently kept offset 0. It now probes 16 screen pixels' worth of the normal
  via `worldPerPixelAt`, so both endpoints stay in front of the camera at every zoom level.
  Offset and Fillet used the same fixed-length probe and were fixed the same way.
- **Push/pull measured from the face centroid, not the click.** Clicking near a corner and moving
  the mouse jumped the extrusion by the centroid-to-click distance - metres on a large face, and
  enough at close zoom to enclose the camera. Selection now records the clicked point (ray/face
  intersection) and the click's cursor position; the drag is measured locally from there. At the
  8 mm zoom floor a 40-pixel drag now moves the face about 0.29 mm instead of metres.

### Verification

Offscreen 1280x800 frames with MSAA across 60 wheel notches to the zoom floor, zoom-out to 50 km,
and orthographic close-ups contain **zero pure-white pixels**; the grid remains present in the empty
corners. A close-up push/pull (0.20 m and -0.05 m) renders the extruded solid with the grid still
visible and a valid mesh. A corner-anchored probe selects the face at (0.5, 0.5) mm from the corner,
-20/-40/-80 pixel drags give 0.14/0.29/0.58 mm offsets, and the commit leaves the mesh valid with
the camera outside it.

```
cmake --build build            -> succeeds, no warnings
ctest --output-on-failure      -> 6/6 passed (render_smoke included)
```

Regression tests: `pushPullWorksAtCloseZoom` pulls a face from an 8 mm camera and checks a corner
selection starts at zero and tracks locally; `render_smoke` checks destination alpha after the grid,
the solid mesh and the X-ray mesh passes. The Qt widget
itself was still not exercised on a display (none here), and a typed push large enough to enclose the
camera will still show the solid's interior - expected, but worth remembering when testing by hand.

## Session 44 — audit, UI refresh fixes, and millimetre-scale framing

Read through the kernel, document, inference, tools, viewport, UI and IO layers. All six tests
pass here, including `render_smoke` (this run did have a usable offscreen GL context). The defects
below were confirmed with throwaway probes before being fixed.

### Fixed

- **No-op transforms recorded undo steps.** `Mesh::applyVertexTargets` applied an identity scale
  (factor 1, or 1,1,1) as an edit, so `Document::scaleVertices` recorded an undo snapshot and bumped
  the revision. A scale handle clicked without dragging therefore marked a saved document modified.
  The shared transform path now refuses an edit whose targets equal the current positions.
- **A refused face left stray vertices.** `Mesh::addFaceWelded` welded the polygon's vertices before
  `addFace` validated the loop. A non-manifold third face (for example, reusing an edge already
  used in that direction) returned -1 but kept the newly welded vertices, inflating the vertex
  count and leaving a stale spatial-hash entry. Welding is now transactional: a refusal truncates
  the appended vertices and rebuilds the hash.
- **Zoom Extents could not frame small models.** `Viewport::zoomExtents` used `Camera::frame`, which
  has a deliberate half-metre minimum radius. With the default millimetre project scale, framing a
  20 mm box left it a speck in a metre-wide view. Zoom Extents now uses `Camera::focus`, which keeps
  the same framing and margins without the floor (the close-up safety limits still apply).
- **Properties panel areas were wrong.** Face area used a fan of absolute triangle areas, which
  over-counts concave faces (inner-loop ring remainders, concave offsets), and square units were
  converted with the length factor (`m² / 0.001` read as `1000 mm²` instead of `1,000,000 mm²`).
  Area now uses a signed shoelace sum projected onto the dominant plane and divides by the square
  of the unit scale.
- **Negative offset previews were dead.** The measurements preview parsed typed lengths with
  `allowNegative` only for Push/Pull, while the commit path also allowed Offset negatives. Typing
  `-5` for an inward offset showed no preview; both paths now share the same signed rule.
- **Label edits did not refresh the shell.** Editing or deleting a label from the context menu
  changed the document without emitting `documentChanged`, so the title's modified marker and the
  Undo action stayed stale. Both paths now rebuild the model (which emits the change) and
  double-clicking a label opens the same editor, matching the claim in session 42.
- **Ungroup ignored components** and left the title stale. `Ctrl+Shift+G` now removes the groups
  *and* components that contain the selection and refreshes the title and properties.

### Tests

`kernel_test` covers an identity scale being refused, geometry being untouched, and a refused
non-manifold face leaving the face and vertex counts unchanged. `tools_test` covers the document
revision staying put after identity scales. Build is clean (no warnings).

```
cmake --build build            -> succeeds
ctest --output-on-failure      -> 6/6 passed (render_smoke included this run)
```

### Found but not fixed

- Rectangle, Circle, Polygon and Arc still work only on the ground plane (`groundSnap` discards
  non-zero-height inference hits), while the guide describes drawing on existing faces.
- `infer`'s OnFace candidate is not depth-ordered: overlapping parallel faces tie on pixel distance
  and iteration order decides. `pickFace` correctly takes the nearest hit; the face snap should
  use the same nearest-`t` rule.
- `Mesh::splitFace` does not check that the chord stays inside a concave face; a cut between two
  non-adjacent corners of a concave loop can produce overlapping faces.
- `offsetFace`, `splitFaceByInnerLoop`, `filletEdge` and the extrusion paths still add vertices
  before a rebuild that can fail; only `addFaceWelded` was made transactional.
- No true multi-loop holes, and the UI has still not been exercised on a display (no X server).

## Session 43 — edge fillet operation and fillet tool

Added edge filleting: rounding sharp edges between two faces with a faceted circular arc strip.

The kernel's `Mesh::filletEdge(halfEdge, radius, segments)` computes the dihedral angle between the two
faces meeting at the edge, verifies convexity and clearance against neighbouring edges, and replaces the
original edge with a strip of `segments` planar quads (default 4). Both adjacent faces shrink to meet the
tangent lines along the fillet, and any planar end-cap faces meeting the edge at its endpoints (e.g. the
top and bottom caps of a box or prism) have their corners rounded by replacing the corner vertex with
the arc profile. Non-manifold edges, border edges without twins, coplanar faces, concave corners, and
over-large radii are refused without touching the mesh. Rebuild preserves face IDs and face colours.

The document layer wraps this in `Document::filletEdge` with full undo/redo and entity reconciliation.

The new `FilletTool` is available via toolbar icon or the **I** shortcut. Hover highlights the candidate
manifold edge, the first click selects the edge, moving the cursor or typing a radius previews the wireframe
fillet cage (tangent boundaries, arc profiles, and longitudinal ribs), and the second click or Enter commits
the fillet. Typed numbers in the measurements box support standard units (e.g. `20mm`).

Tests in `tests/kernel_test.cpp` verify that filleting a 1m cube edge produces 10 faces, preserves the
Euler characteristic (V-E+F=2), calculates the expected reduced volume (~0.9914 m³), and refuses over-large
radii and border edges. `tests/tools_test.cpp` verifies edge picking, wireframe preview, revision advancement,
mesh validation, and undo/redo round-tripping. Build and all 5 headless unit test suites pass cleanly.

## Session 42 — inner loops, spanning cuts, arcs, colours, label editing

Drawing a closed shape entirely inside an existing coplanar face now splits that face into a ring
around the new shape instead of stacking a second face on the same plane. The kernel's
`splitFaceByInnerLoop` projects both loops into the face plane, validates strict containment, finds
a pair of non-crossing bridges, and rebuilds the plane as two simple ring faces plus the inner face.
A touching inner polygon is refused rather than producing a non-manifold result.

The line tool now cuts every coplanar face a segment passes through, not just the first face that
contains both endpoints. Each face is cut independently and the loop restarts after every success
because cuts renumber faces.

Arcs are now a toolbar tool (**A**): click the start, click the end, then move the bulge and click.
The arc is sampled as a 24-segment-per-circle polyline and added as one undoable chain through
`Document::addPolyline`, so it can cut faces just like a line.

Faces can carry a flat colour, chosen from the right-click menu. Colour is stored on the face's
stable id, survives topology rebuilds and undo, and round-trips through the file format (now version
2, with `facecolor` lines). The solid shader reads a per-vertex colour attribute and falls back to
the default grey when a face has none. Text labels can be edited or deleted from the right-click
menu, and double-click editing is available through the same hit test.

The scale tool now draws six axis handles on the selection's bounding box; dragging a handle scales
along that axis with the opposite side fixed. The existing click-pivot/reference flow still works.

Tests cover the inner-loop split, refusal of touching loops, spanning cuts across two coplanar
faces, per-face colour undo and IO round-trip, arc sampling, label editing/moving, and face colour
persistence. Build and all six tests pass.

## Session 41 — prevent zooming through close geometry

Zooming no longer abandons a valid face anchor merely because the remaining distance is below
0.1 mm. That fallback could switch to the ground plane and move the camera through the object;
very close positive anchors now remain active until the zoom floor is reached. Face picking treats
face boundaries as inclusive, and zoom anchoring can also use active snap points or nearby vertices
when the cursor is on a corner or loose edge.

Camera coverage includes the very-close-anchor case, and tools coverage verifies that a face corner
is still picked for zoom anchoring. Build, camera, tools, and kernel tests pass; the known offscreen
`render_smoke` limitation remains.

## Session 40 — close-up clipping and marker scale

Close perspective views no longer reduce the far plane to a few tenths of a metre just because
the near plane is small enough for thin-face work. A 10 m minimum far range keeps ordinary squares
and cubes visible while preserving the close-up depth range. Camera coverage now checks that one
metre of geometry remains inside the projection at the zoom floor.

Point markers now size themselves from the represented point's perspective depth instead of always
using the orbit target depth, keeping endpoint, midpoint, and anchor dots visually stable while
zooming. Build, camera, tools, and kernel tests pass; the known offscreen `render_smoke` limitation
is recorded below.

## Session 39 — bounded close-up zoom and millimetre push/pull coverage

The camera now stops at approximately 5 mm of visible world height in both perspective and
parallel projection. This keeps 1 mm edits precise without allowing the extreme close-up state
that caused unreliable drawing and picking. Perspective near/far planes and the orthographic depth
range now scale with the close-up view, preserving depth precision for thin faces.

The kernel test suite now exercises repeated push/pull on a 1 mm solid, including a top push followed
by a side push. The mesh remains valid, keeps its caps, preserves the expected volume, and does not
collapse any edges. Build, camera, kernel, tools, IO, and units tests pass; `render_smoke` remains
unavailable here because Qt's offscreen platform cannot create a GL context without a display.

## Session 38 — floating properties, measurement labels, and collections

The Properties panel now floats over the right side of the viewport like the tool palette, with a
rounded surface, shadow, collapse button, and View-menu restore action. Tape Measure guides now
keep a small screen label aligned with their measured segment after the second point is committed;
the in-progress measurement shows the same label while the cursor moves.

Right-clicking a member of an existing multi-selection now keeps the full selection, including when
the pointer is close to a selected edge's vertex. The context menu can make a Group or Component and
open the combined Groups & Components window. Components are named face collections with group-like
selection behavior and `.wb` persistence; reusable copies are still outside the current scope.

The IO test covers group/component round trips. The build succeeds; camera, kernel, tools, IO, and
units tests pass, while `render_smoke` remains unavailable here because Qt's offscreen platform
cannot create a GL context without a display.

## Session 37 — properties panel and context actions

Added a persistent, collapsible properties panel on the right side of the main window. It
updates from the document selection and reports selected edge lengths, endpoints, adjacent-face
count, face area/perimeter/normal, vertex positions, and document counts when nothing is selected.
The existing selection tool's edge and vertex support is now surfaced through these readouts.

Right-clicking the viewport now opens a context menu for faces, edges, vertices, and empty ground.
It can show properties, delete or clear the selection, start Move or Push/Pull for applicable
selection types, cancel the current tool, zoom extents, and reset the view. The View menu can
reopen the panel after it is minimized.

Build succeeds. Camera, kernel, tools, IO, and units tests pass; `render_smoke` remains unavailable
in this environment because Qt's offscreen platform cannot create a GL context without a display.

## Session 36 — push/pull follows cursor movement only

Push/pull now remembers the last cursor screen position after a face is selected. Hover refreshes
caused by wheel zoom, orbit, or pan leave the current extrusion offset and preview unchanged; moving
the cursor to a new position still measures the distance along the face normal. This prevents the
perspective from changing the extrusion while the user is only navigating the view.

`tools_test` covers a selected face whose camera is zoomed without cursor movement. Build and the
tools test pass; the known full-suite limitation remains that `render_smoke` cannot create a GL
context on this display-less environment.

## Session 35 — clearer point snaps and millimetre-scale inference

Snap point markers are now filled discs with an outline instead of thin rings. They remain centered
on the exact endpoint, midpoint, or edge point they represent, and anchor markers use the same
filled treatment. The renderer has a separate triangle overlay pass for these discs.

Line inference now detects the perpendicular from a boundary anchor to a nearby parallel boundary.
It reports a `Parallel` snap, prefers the aligned boundary point over a generic nearest on-edge
point, and displays it as a point marker. This keeps rectangle edge-to-edge lines straight while
still allowing ordinary cross-face endpoint inference farther from the alignment.

Camera picking projection now stays in double precision instead of reusing the float OpenGL matrix.
That preserves small perspective movements at large coordinates and fixes the observed 1 mm cursor
jumps. Edge inference now converts the nearest screen-space edge parameter back to the correct
perspective 3D parameter, keeping the rendered snap point under the cursor while traversing edges.
`camera_test` covers fine perspective spacing, and `tools_test` covers both perspective edge
alignment and the aligned opposite edge. Build, camera and tools tests pass; the full suite remains
5/6 here because `render_smoke` cannot create a GL context without a display server.

---

## Environment

| | |
|---|---|
| OS | Arch Linux, no X server / no Xvfb |
| Compiler | GCC 16.2.1, Clang 22 available |
| Qt | 6.11.2 (Widgets, OpenGL, OpenGLWidgets); plugins at `/usr/lib/qt6/plugins` |
| GL | Mesa 26.2.2 → reports **4.6 Compatibility** on AMD Radeon (radeonsi) |
| Build | CMake 4.4.3, Ninja 1.13.2 |
| glm | Installed with CMake config (`glm::glm`) |

`QOpenGLWidget` **cannot** create a context under `QT_QPA_PLATFORM=offscreen` on this machine: the
platform plugin has no GL integration, so `paintGL` used to run with null 3.3-core function
pointers and segfaulted. `QOpenGLContext` + `QOffscreenSurface` **do** work. That is why
verification goes through `tests/render_smoke.cpp` rather than running the app.

`render_smoke` needs a GL context. In session 18 it could create one, and the full suite passed
6/6. In sessions where the platform plugin has no GL integration the run is 5/6; that is an
environment failure, not a geometry or rendering assertion failure.

## Session 33 — harden the X-ray render pass

The X-ray changes from session 32 remain in the working tree and now explicitly restore the
standard depth-test, depth-write, polygon-offset and alpha-blend state when `MeshRenderer::draw`
finishes. This keeps later overlay passes independent of whether X-ray was enabled. The render
smoke check also toggles X-ray back off and compares the restored face shading and hidden-edge
depth test with the original solid frame.

`cmake --build build` passes. `ctest --output-on-failure` passes 5/6 here: `render_smoke` cannot
create a GL context because this machine has no display server and Qt's offscreen platform has no
GL integration; camera, kernel, tools, IO and units tests pass.

## Session 34 — diagnose disappearing bottom faces after a split-side push

A focused mesh probe reproduced the report with a box whose front wall is split vertically, then
one half pushed inward. The original bottom face was still present and triangulated normally; the
mesh grew from 7 to 12 faces. The push was classified as `NeighbourEffect::Tilt`, so
`Mesh::extrudeFace` called `extrudeFaceDetached`. That created fresh wall vertices on every edge
of the half. The wall along the half's bottom edge was horizontal and coplanar with the existing
bottom face; on an inward push it overlapped the bottom face. The two independent coplanar faces
then z-fought in the renderer, making the bottom appear to disappear. This was a geometry/topology
overlap, not face deletion or a triangulation failure.

The fix checks each detached wall's swept midpoint against the coplanar face across its source
edge. If the push enters that neighbour, the edit is refused before adding any vertices, leaving
the original solid intact. It also treats a face with both stitched and border edges as part of a
detached volume: pushing a side of a previously detached figure creates another volume instead of
pulling its private base edge away from the floor. `kernel_test` covers both the split-side inward
refusal and the square → split top → first extrusion → side extrusion sequence. Build,
`kernel_test` and `tools_test` pass; the full suite remains 5/6 here because `render_smoke` cannot
create a GL context without a display server.

## Session 32 — X-ray view

New **Settings** menu in the menu bar (File, Edit, View, **Settings**, Help) with a checkable
**X-Ray** item, `Ctrl+Shift+X`. It is a draw mode only: `Viewport::setXray` flips
`MeshRenderer::setXray`, no mesh, selection or tool state is touched, and turning it off restores
the solid view exactly.

In X-ray, `MeshRenderer::draw`:

- draws faces with `uAlpha` 0.25, blending but **not** writing depth, so nothing occludes what is
  behind it and every edge can be drawn;
- puts the edge pass in a lighter grey and disables the depth test, so the far corners and the
  hidden back edges come through (a solid view hides them);
- keeps the overlay pass (snap markers, selection outlines, vertex dots) depth-free as before, so
  corners stay visible.

The alpha blend uses `glBlendFuncSeparate(..., GL_ONE, GL_ONE_MINUS_SRC_ALPHA)` to keep the
destination alpha at 1. Without that the glassy alpha was written into the framebuffer, and reading
that premultiplied RGBA back turned every covered pixel **white** — the first version of the check
caught it (x-ray face 255 against a 200 solid face; all 12 edge layers summed to pure white).

Verified in `render_smoke`: on the same box and camera, the top face measures 230 in x-ray against
200 solid, and the far vertical edge goes from 200 (hidden behind the front faces) to 83 (drawn).
The check now looks in a 3-pixel window, because the edge is one pixel wide and the probe is a
rounded projection. Build clean with no warnings, 6/6 tests. The menu itself was compiled and
reviewed but not clicked — no display server here.

Known limits: x-ray is not remembered between sessions, and it does not affect the grid or the
axes (they are always see-through).

## Session 31 — push/pull on part of a divided face

Reported: after splitting a box top, push/pull should extrude one half into another square (Ctrl for
"create a new square from this face"); instead nothing useful happened.

With the split fixed, the half did move — but by dragging the *other* half with it into a ramp,
because a tilted quad is still planar and the planarity guard accepted it. That is not what the user
asked for.

Rule now in `Mesh::extrudeFace`: for a stitched face, `neighbourEffect` compares each partly moved
neighbour's normal before and after the push. A neighbour that only stretches (a wall getting
taller) keeps its plane and the face moves as before; a neighbour that would tilt (the other half of
a divided top) means the push becomes new geometry; a neighbour that would turn over means the push
is trying to pass through the solid and stays refused.

`Mesh::extrudeFaceDetached` builds four walls and a cap on fresh vertices that sit exactly on the
face's boundary, so the source face and everything around it are untouched and the new volume has
its own edges (sharing them would put a third face on each edge of the surface). The existing face
closes the new volume's floor. `PushPullTool::setCreateNew` (wired to Ctrl in `Viewport`'s mouse
handlers) forces this path even when the neighbours could have followed, and the prompt names the
mode.

Measured on a 2x2x1 box whose top is split in half, pushing one half by 0.5: 7 faces become 12 (four
walls plus a cap), the other half is still flat at z = 1, the new cap sits at z = 1.5, and `validate`
is clean. A second push on the cap stretches the new walls (12 faces), and each push is one undo
step. Ctrl on an unsplit top gives 11 faces (walls + cap over the old top).

### Limits

The new volume's floor is the face it was built on, so the shell itself is open at the bottom —
SketchUp would share the face as a proper solid boundary. Pushing the cap back down through the
floor is refused (the walls would flip), and the ramps SketchUp avoids by splitting the neighbouring
faces are still not split: the push simply does not touch them.

## Session 30 — splitting a face along a shared edge (reported bug)

Reported: draw a line between the midpoints of two opposite edges of a box top, then push/pull — the
top is still a single face.

Cause: `Mesh::insertVertexOnEdge` inserted the placeholder into the **first** loop that used the edge
and returned there. On a solid every boundary edge is shared, and the side wall sits earlier in face
order than the cap, so the vertex landed in the wall and not in the top face. `Document::cutFace`
then called `splitFace` with a vertex that was not in the top loop, `splitFace` refused, and
`addEdge` fell through to storing a loose edge — a line that draws but splits nothing. A lone ground
face worked because each of its edges is used by one loop, which is what the existing tests covered.

Fix: insert the placeholder into every loop that uses the edge, so both faces on a solid edge get
the new corner and the later `splitFace` finds it. Verified on a box: the top goes from 1 face to 2
(7 faces, 10 vertices, 15 edges, `validate` clean), a second cut across one half gives 8 faces, and
erasing the seam heals the two halves back to 7.

Regression tests: `kernel_test::testSplittingASharedEdge` checks that both faces on the edge receive
the vertex, and `tools_test::lineSplitsTheTopOfABox` drives the Line tool over a box top and expects
two upward faces and no loose edge.

Still open: splitting a line that spans two coplanar faces (each is cut only if both of its endpoints
are inside it), lines with both endpoints in a face interior (they stay loose), and pushing half of a
split top (the neighbouring wall would have to split too — not implemented).

## Session 29 — guides are snap targets

A tape measure guide was decorative: the inference engine never saw it. `InferQuery` now carries
`guides`, and `infer` adds a `SnapKind::OnGuide` candidate at the on-edge rank. The point is found
by solving the closest approach between the cursor ray and the guide segment in 3D, then projecting
it; interpolating in screen space is visibly off under perspective (and was off by ~3e-8 here even
across a short segment, so the test tolerance is 1e-5 rather than 1e-9). `Viewport::inferQueryAt`
passes `document_.guides()`, the snap marker and status label are purple ("On Guide"), and
`tools_test::queryAt` does the same so the tools test the query the app really builds.

### Verification

```
cmake --build build           -> succeeds without warnings
ctest --output-on-failure     -> 6/6 passed
tools_test   a query aimed at the middle of a guide returns On Guide at (2, 0, 0) within 1e-5;
             a query 2 m off the guide does not snap to it
```

Limits: only the stored segment snaps, not the visual extension; a guide parallel to the view ray
is skipped, and the guide cannot be used as a direction source (parallel/perpendicular inference
still looks at mesh edges and loose lines only).

## Session 28 — Delete key and removable labels

`Document::deleteSelection` removes every selected face, edge and vertex as one undo step. Vertices
have no existence of their own, so deleting one removes the faces around it (SketchUp's behaviour);
faces and edges are looked up again by stable id after each removal, because every erase renumbers
the mesh. `Viewport::deleteSelection` abandons any half-finished tool action first, and Edit ->
Delete (the `Del` key, viewport-scoped) calls it.

Text labels could previously only be removed by undoing the placement. `Document::eraseText` and a
label hit test in `EraserTool::findTarget` (14 px around the projected anchor, checked before the
face behind the label) make them erasable, with undo. The eraser's hover preview also covers loose
edges and guides now, not just mesh edges.

### Verification

```
cmake --build build           -> succeeds without warnings
ctest --output-on-failure     -> 6/6 passed
tools_test   deleting two selected faces clears the mesh in one undo step and undo restores both;
             the eraser picks a label over its face and removes it, undo restores it
```

Still open from the audit: a shape drawn inside another face stacks a second face (coplanar split),
a line spanning two coplanar faces stays loose, labels cannot be edited, guides do not snap, no
flat colours or leader lines, no holes, no arcs.

## Session 27 — audit of the current build, and fixes

Read-through plus throwaway probes against `Document` (scratch programs, not committed). The whole
suite passes, including under ASan/UBSan in a separate build (`-fsanitize=address,undefined`):
no memory or UB reports from `kernel_test`, `tools_test`, `io_test`, `units_test`, `camera_test` or
`render_smoke`. The findings below are behaviour, not crashes.

Verified defects, most serious first:

1. **Unsaved work is discarded silently.** `MainWindow` has no `closeEvent` and no modified flag:
   File -> New, File -> Open and closing the window replace the document without asking, and the
   title never shows a modified marker.
2. **A stitched face can be pushed through its neighbours.** A 1 m box whose top is pushed by
   `-3.0` ends with bounds `z = [-2, 0]` and 12 walls turned inside out instead of being refused.
3. **Coplanar faces overlap instead of splitting.** Adding a 1x1 square on top of a 2x2 square
   gives two faces, seven vertices and no split of the outer face; a reversed-winding duplicate is
   accepted as a second face on the same four edges.
4. **The eraser cannot erase mesh edges.** `EraserTool` handles faces, loose edges and guides only,
   so a line that split a face cannot be removed again; `Mesh::mergeCoplanarFaces` exists but is
   called only from `kernel_test`, never by `Document`. That is the opposite of the "erase an edge
   and two coplanar faces heal" promise in the project guide.
5. **A line along an existing edge is mishandled.** `addEdge` from corner to corner of a square
   adds a duplicate loose edge on top of the boundary (`looseEdges = 1`, face untouched); a short
   segment along one edge inserts two collinear vertices (six-corner face) plus the same duplicate.
6. **A line spanning two coplanar faces becomes a floating loose edge.** It does not cut either
   face.
7. **Text labels are write-once.** There is no API and no tool path to delete or edit a label;
   only undo removes one.
8. **No Delete key** for the current selection; the Eraser tool is the only way to remove geometry.
9. **One face can belong to two groups.** `createGroup` never removes a face from its previous
   group, so `groupFacesForFace` sees only the first and ungrouping one leaves the other.
10. **Erased faces leave orphan vertices** in the mesh (bounds and Zoom Extents still see them).
11. **Guides do not snap.** The inference engine has no guide candidate, so a tape measure guide is
    decorative rather than a drafting aid.
12. `saveDocumentAs` sets `currentPath_` and the window title before the write succeeds.

Still missing against the guide's v1 scope: flat per-face colours (the renderer has one base colour
uniform), a leader line from a text label to its anchor, holes (blocks offsetting inner loops and
cleanly collapsing an extrusion), arcs/fillets, scale handles, nesting for groups.

### Fixed in the same session

Items 1, 2, 3 (partly), 4, 5, 9 and 10 above are done:

- **Unsaved changes.** `MainWindow` keeps `savedRevision_` (the document revision at the last save)
  and compares it with `Document::revision()`, so "modified" cannot drift out of sync. The title
  shows `name *`; File -> New, File -> Open and closing the window go through `maybeSave()`, which
  offers Save / Discard / Cancel. `saveDocument`/`saveDocumentAs` return whether the write worked,
  and Save As only records the new path once the file is really on disk (item 12).
- **Erasing edges and healing.** `Mesh::eraseEdge` rebuilds from loops: coplanar neighbours with the
  same normal splice into one boundary (and the seam vertices are dropped unless another face
  still uses them); a hard edge such as a box corner removes both faces; a border edge removes the
  face it holds. `Document::eraseEdge` makes it one undo step, and `EraserTool` now picks mesh
  edges before faces within 6 px, previewing the edge under the cursor. This is the first caller of
  the coplanar merge that the kernel always had.
- **Inside-out pushes.** `Mesh::applyVertexTargets` records every face normal before the move and
  refuses the edit when a partially moved face ends up facing backwards or collapses. A box top
  pushed `-3` through the bottom now returns -1 and changes nothing, while a legal `-0.4` still
  works. Faces that are wholly inside the moved set are exempt, so rotating or moving a whole
  object still works.
- **Line along an existing edge.** `Document::addEdge` refuses a segment whose two ends both lie on
  one mesh edge. Tracing a boundary no longer stores a duplicate loose edge or inserts collinear
  vertices; a diagonal still cuts.
- **Groups.** `Document::createGroup` removes the faces from any group that already held them (and
  drops a group that empties), so a face is never in two groups.
- **Orphan vertices.** `Mesh::rebuildFromLoops` prunes vertices no face uses, and `Document::bounds`
  ignores any that remain, so Zoom Extents no longer frames erased geometry.

Not fixed yet: coplanar overlap (drawing a face inside another face still stacks two faces), lines
that span two coplanar faces, editing text labels, guide snapping, flat colours, leader lines,
holes, arcs. Deleting labels and a Delete key followed in session 28.

### Verification for the fixes

```
cmake --build build           -> succeeds without warnings
ctest --output-on-failure     -> 6/6 passed
kernel_test  erasing a seam heals two halves into one 4-corner face and drops the seam vertices;
             erasing a box corner removes both faces; erasing a border edge removes its face; a
             push through the bottom is refused with the volume unchanged, -0.4 shrinks the box
tools_test   a line along a boundary (whole or partial) changes nothing and leaves no loose edge;
             the eraser picks the split line, heals the face in one undo step; regrouping moves a
             face out of its old group and undo restores it
ASan/UBSan    kernel, tools, io and units tests are clean
```

## Session 26 — floating tool palette

The left tool bar is no longer a dock column. It is now a card that floats over the scene: a
`QFrame` child of `Viewport` with a rounded background, a 1 px border and a drop shadow, sized to
its content and centred vertically with a 48 px minimum gap under the menu bar
(`MainWindow::layoutToolPalette`). It sits 22 px from the left edge. Because it is a child of the
viewport rather than a dock area, the canvas now uses the full window width and the tools hover
over it, and an event filter repositions the card whenever the viewport resizes.

The container surface is painted by a small `ToolPalette : QFrame` in `MainWindow.cpp` rather than
by a style-sheet background: an opaque near-white rounded rect plus a grey-blue border, drawn in
`paintEvent` (`WA_TranslucentBackground` keeps everything outside the rounded path transparent so
the scene shows at the corners). The first attempt used a translucent style-sheet fill, which was
nearly the same value as the viewport's grey and read as no container at all. Padding is 8 px at
the sides and 12 px top and bottom, with 4 px between buttons.

The tools themselves are `QToolButton`s with `Qt::NoFocus`, so clicking one does not pull keyboard
focus out of the viewport and the single-key shortcuts plus measurements typing keep working. Each
button wraps the same `QAction` as before, so shortcuts, the exclusive check group and the disabled
"planned" entries are unchanged.

The buttons sit in a `QGridLayout` that reflows with the window. `layoutToolPalette` works out how
many 38 px rows fit in the viewport (minus the 22 px edge gaps); when there are fewer rows than
tools, it folds the tools into two or more side-by-side columns, so a small, non-maximised window
shows every tool instead of clipping the bottom ones off the card. 13 tools at 800/600 px of
viewport height stay in one column, 500 px gives two columns of 7 and 6, and 300 px gives three
columns of 5. The reflow only rebuilds the grid when the column or row count actually changes, so
ordinary resizes do not churn the layout.

### Verification

```
cmake --build build           -> succeeds without warnings
ctest --output-on-failure     -> 6/6 passed
QT_QPA_PLATFORM=offscreen timeout 4 ./workbench -> stays up until killed (exit 124), no warnings
```

Not seen on a display: the card surface, its drop shadow and the corner cut-outs over the GL scene
are unverified visually — there is no X server or Xvfb on this machine. If alpha compositing over
the GL widget misbehaves, the fallback is a plain rectangular card with no rounded corners and no
graphics effect.

## Session 25 — left icon tool bar

The tools moved from a horizontal text bar at the top to a vertical bar on the left (`Qt::LeftToolBarArea`).
Buttons are icon-only (`Qt::ToolButtonIconOnly`, 24 px); hovering shows the tool name and its shortcut
(`Line (L)`, `Select (Space)`). A disabled entry still shows its planned milestone.

The icons are drawn with QPainter at 48 px with a 2x device-pixel ratio, not loaded from a resource
bundle: an arrow for Select, a tilted rubber for Eraser, a segment for Line, a rectangle, circle and
hexagon for the shape tools, a box with an arrow for Push/Pull, four-way arrows for Move, an arc for
Rotate, nested squares for Scale and Offset, a ruler for Tape Measure, and an "A" for Text. Keeping
them code-drawn means no missing-icon fallback on other systems. Shortcuts, tool grouping and the
text in menus are unchanged.

### Verification

```
cmake --build build           -> succeeds without warnings
ctest --output-on-failure     -> 6/6 passed
QT_QPA_PLATFORM=offscreen timeout 3 ./workbench -> stays up until killed (exit 124), no crash
```

Not seen on a display: icon legibility at different themes/sizes is unverified; the geometry is a
plain dark ink colour rather than a theme-aware palette.

## Session 24 — group inspector

`Document::renameGroup` renames a group as one undo step (renaming to the same name records
nothing). Edit -> Groups… opens a small dialog listing each group with its face count; Select
replaces the selection with the group's faces through the new `Viewport::selectFaces`, Rename edits
the name, and Ungroup removes the grouping. The dialog rebuilds its list after each action, so it
never holds a stale group pointer between operations.

### Verification

```
cmake --build build           -> succeeds without warnings
ctest --output-on-failure     -> 6/6 passed
tools_test  rename a group, same-name rename is a no-op, undo restores the old name
```

The dialog itself compiles and is reviewed but has not been opened on a display (none here).

## Session 23 — push/pull to a face

When a push/pull has an active face, `PushPullTool::hover` now also picks the face under the cursor.
If it is a different face whose plane is not parallel to the movement, the offset snaps to the
distance that brings the moving face onto that plane (`measureToFace`); the target face is tinted in
the viewport and the prompt changes. Moving away from the target or typing a distance restores the
cursor-driven offset, so typed push/pull is unchanged.

One limitation is structural rather than incidental: pushing a wall all the way onto the opposite
wall of the same box makes the side faces degenerate, and the planarity guard refuses it. The
feature is therefore most useful for pushing onto a separate face or a staggered plane, not for
collapsing a solid to zero thickness; that needs the heal/merge work.

### Verification

```
cmake --build build           -> succeeds without warnings
ctest --output-on-failure     -> 6/6 passed
tools_test  box 2x2x2 plus a reference face at y = -1: selecting the near wall then hovering the
            reference face reports offset 1; clicking moves that wall to y = -1 with no new faces
            and a valid mesh; undo restores it
```

### Limits

- Snapping is to the first face the cursor ray hits; there is no cycling through stacked faces.
- Parallel target planes are allowed, but collapsing a solid onto the opposite wall is refused by
  the planarity guard (degenerate side faces).
- The target is not marked with an inference label, only tinted.

## Session 22 — per-axis scaling

Scale stays uniform when driven by the mouse (one factor from the reference distance), but typed
input now accepts three factors: `2,1,1` scales X by 2 and leaves Y and Z alone. `Viewport` parses
those as plain numbers before the unit-aware length path, because a scale factor is not a project
length (0.5 is legitimate even though fractional millimetres are not); Rotate's typed degrees moved
to the same path. `Mesh::scaleVertices` gained a `Vec3 factors` overload; the single-factor version
delegates to it.

An affine map takes planes to planes, so a non-uniform world-axis scale cannot leave a face
non-planar; the shared planarity guard therefore never refuses one. Zero, negative and non-finite
factors are refused before touching the mesh. This is worth remembering for any future
shear/skew transform: those *can* bend faces, and the guard will catch them.

### Verification

```
cmake --build build           -> succeeds without warnings
ctest --output-on-failure     -> 6/6 passed
tools_test  2x2 face scaled 2,1,1: area 8, one face, valid; a face tilted about X then scaled
            2,1,1 stays valid; a zero factor is refused and records no revision
```

### Limits

- Per-axis scaling is typed only; the mouse path remains uniform, and there are no scale handles.
- The three factors are along the world axes, not the selection's own axes.

## Session 21 — Offset

### Kernel

`Mesh::offsetLoop(loop, distance)` projects the loop into its own plane (Newell normal plus a
`u`/`v` basis), offsets each edge line outward by `distance`, and miters consecutive lines into a
new loop. Positive is outward. It refuses a loop that is degenerate, whose offset collapses or
inverts (every offset edge must still point the same way as its source), or whose result crosses
itself (O(n²) segment test), which is what an over-large inward offset on a concave boundary would
do.

`Mesh::offsetFace` turns that into geometry without needing holes: the face becomes the *smaller*
boundary (original loop when offsetting outward, new loop when inward) and a ring of quads tiles
the space between it and the outer loop. The plane therefore stays covered exactly once, the solid
stays closed when the face is stitched to walls, and the face keeps its stable id. Ring quads get
new ids. The operation is one undo step through `Document::offsetFace`; a refusal records nothing.

### Tool

`OffsetTool` picks the face under the first click, measures along the outward normal of the
boundary edge nearest that click (the edge you would have grabbed), previews the offset outline,
and commits on the second click or a typed distance. Typed distances accept negatives, like
push/pull. **F** selects it; the toolbar entry is no longer disabled.

### Verification

```
cmake --build build           -> succeeds without warnings
ctest --output-on-failure     -> 6/6 passed
tools_test  2x2 face offset outward 0.5: 5 faces, 8 vertices, total area 9, inner face keeps the
            original id, preview adds nothing; inward 0.5: 5 faces, area still 4, inner face
            1x1; inward 1.5: refused, face count and revision unchanged; top of a closed box
            offset inward 0.25: 10 faces, surface area unchanged at 16, top faces tile 2x2,
            mesh valid
```

### Limits

- The offset is a single loop offset with miter joins; there is no arc/fillet option and no
  offset of an inner loop with holes (holes are still unsupported in the kernel).
- A self-intersecting result is refused rather than repaired.
- Offset works on one face at a time; it does not apply to every face of a group at once.

## Session 20 — polish: axis-aware Rotate, infinite guides, direction inference

### Rotate picks its axis from the pivot click

`RotateTool` no longer assumes the vertical axis. On the pivot click it takes the axis from the
entity under the cursor: an edge gives that edge's direction, a face gives its normal, and empty
space gives +Z. The angle is measured in the plane perpendicular to the axis (a `u`/`v` basis built
from the axis), and both preview and commit use Rodrigues' formula — the kernel's
`rotateVertices` already accepted any axis. A face can now be folded out of the ground plane about
one of its own edges.

### Guides read as infinite lines and can be erased

`Viewport::rebuildModel` extends each guide by `max(50 x viewHeight, 1 m)` in both directions, so it
stays a line across the visible area instead of a short tick. The extension is view-only: the
document keeps the measured segment. `Document::eraseGuide` and the eraser's guide picking
(screen-distance, after faces and loose edges) let a guide be removed with undo.

### Parallel and perpendicular inference

`InferQuery::allowDirections` (enabled by `LineTool` once it has an anchor) adds direction
candidates from every undirected mesh edge and loose segment: the edge direction (Parallel) and its
in-plane perpendicular (Perpendicular). Each candidate line through the anchor is intersected with
the cursor ray exactly like axis lock, ranked below endpoint/midpoint/on-edge but above the world
axes. The snap kinds are labelled `Parallel` and `Perpendicular` and drawn magenta. Other tools
leave the flag off, so Move and Rotate do not become magnetic.

### Verification

```
cmake --build build           -> succeeds without warnings
ctest --output-on-failure     -> 6/6 passed
tools_test  a 45-degree loose edge from (0,0) offers a Parallel direction through (0,2) at (1,3)
            and a Perpendicular one at (-1,3); the same query without allowDirections does not
            take either; rotating a ground face 90 degrees about its own X-running edge lifts
            the far side to z = 1 with the area unchanged; a guide under the cursor is picked and
            erased by the eraser
```

### Limits

- Perpendicular is inferred in the ground plane only; a vertical edge offers Parallel but not a
  meaningful Perpendicular.
- Direction inference considers every edge in the model, not only nearby ones, so two directions
  that project near the cursor compete by screen distance.
- The Offset tool, a group inspector, and push/pull to another face are still open.

## Session 19 — stable entity ids and flat groups

### Stable ids

`Vertex`, `HalfEdge` and `Face` gained an `id` field, assigned from monotonic counters in the
`Mesh`. The id is part of the entity, so it survives copies and undo snapshots. `rebuildFromLoops`
takes a parallel `faceIds` vector: `splitFace` keeps the original id on the first half and mints one
for the second, `removeFace` drops only the erased face's id, `extrudeFace` keeps the source face's
id on the low cap, and `mergeCoplanarFaces` gives the merged region the first member's id. Edge ids
are preserved across a rebuild by matching the same undirected vertex pair, so splitting one edge
does not renumber the rest. Reverse lookups (`faceIndexById`, `vertexIndexById`,
`halfEdgeByEdgeId`) are on the mesh.

The selected entities' ids are captured before every topology-changing edit and mapped back to
indices afterwards (`Document::reconcileEntities`), dropping entities that no longer exist. That is
what lets the selection follow a face when an earlier face is erased and it shifts from index 1 to
0. Position-only edits do not remap anything.

### Groups

`Group { id, name, faceIds }` is a named set of faces, stored by stable face id. It is deliberately
*flat*: grouped faces stay in the shared mesh, so sticky geometry still splits and heals across
group boundaries; a group is a selection and transform unit, not an isolated geometry context
(unlike SketchUp, which copies grouped geometry out of the active context).

- `Document::createGroup` / `removeGroup`, both one undo step; membership is pruned to surviving
  faces after topology edits and empty groups disappear.
- `SelectTool` expands a click or a box hit on a grouped face to the whole group; Shift-click
  toggles the whole group.
- Edit -> Make Group (Ctrl+G) and Ungroup (Ctrl+Shift+G).
- The `.wb` format writes groups as a comma-separated list of the face ordinals in the file plus a
  free-form name, then attaches them to the rebuilt faces on load.

### Verification

```
cmake --build build           -> succeeds without warnings
ctest --output-on-failure     -> 6/6 passed
tools_test  erase face 0 while face 1 is selected: selection becomes index 0 and keeps its id;
            grouping two faces makes one click select both; Shift-click toggles both off;
            erasing one member leaves the group with one face; undo restores both members
io_test     a group named "Walls 2" and its member come back after a round trip; groups that
            refer to a missing face, malformed membership, or an empty name are refused
```

### Limits

- Groups do not isolate geometry: a grouped face is still part of the same mesh, so pushing one
  grouped face stretches the faces it shares edges with, grouped or not.
- A group has one name and membership only; there is no nested group, no group-level transform
  stored separately, and the UI has no list or rename dialog.
- Edge and vertex ids exist in the kernel, but groups only hold faces.
- A face split in two keeps its id on one half; a group containing it therefore follows that half.

## Session 18 — the rest of M5, undoable selection, file I/O

### M5 tools

- **RotateTool**: click a pivot, then a point whose direction from the pivot sets the angle. The
  angle is measured around +Z with 0 along +X; typed input is in degrees and previews before Enter.
  `Mesh::rotateVertices` uses Rodrigues' formula, so the kernel supports any axis, and the existing
  planarity guard rolls the edit back if a neighbouring face would bend.
- **ScaleTool**: pivot, reference point (original size), then a target point or a typed factor.
  Scaling is uniform; `Mesh::scaleVertices` shares `applyVertexTargets` with move and rotate, so the
  planarity refusal and one-step undo behave identically across all three.
- **TapeMeasureTool**: two clicks measure and call `Document::addGuide`. Guides are stored apart
  from the mesh and drawn with the edges, so they never snap, cut, or extrude. Undo removes a guide.
- **TextTool**: click an anchor, then type the label into the measurements box. Labels are
  `TextLabel{position, text}` in the document and are painted screen-facing in `paintGL` with a
  QPainter pass, so they stay readable at any zoom. Tool shortcuts are temporarily cleared while
  the Text tool is active, otherwise a letter in the label would switch tools.
- **Circle side count**: `CircleTool::setSegments` (clamped 3–96), driven by SketchUp's `24s` entry
  in `Viewport::submitMeasurement`.

### Selection is now document state

`Selection` moved from `SelectTool` into `Document`, and every snapshot carries it. Undo/redo
restore the mesh, guides, labels and the selection together; the viewport no longer clears the
selection after undo. Choosing a selection is deliberately not an undo step, matching SketchUp.

This also closes the practical half of the stable-id gap: indices remain valid across undo because
the snapshot restores the exact mesh the selection referred to. Index-based identity between
topology-changing edits (a split renumbering faces) is still open and is the reason groups have not
been started.

### File I/O

New `src/io/document_io.{h,cpp}` (Qt-free) writes and reads a small line-oriented `.wb` format:
`workbench 1`, then `face`, `edge`, `guide` and `text` lines with 17-digit doubles. Loading parses
into a scratch document, so a malformed file leaves the open document untouched, rejects
non-planar/degenerate faces and zero-length lines, and clears the undo history. File -> New/Open/
Save/Save As are enabled in `MainWindow`; Save As appends `.wb` when no suffix is given.

### Verification

```
cmake --build build              -> succeeds without warnings
ctest --output-on-failure        -> 6/6 passed (io_test added)
tools_test  rotate: pivot click then 90 deg puts (2,0) at (0,2), area preserved, one undo step;
            scale: pivot + reference + 2x turns a 2x2 face into area 16, undo restores;
            tape: 3-4-5 gives distance 5 and one guide, undo removes it;
            text: empty refused, "Door" placed at the anchor, undo removes it;
            12s circle has 12 vertices and clamps at 96; undo restores the selection
io_test     face, loose edge, guide and a label with spaces round-trip; empty, wrong magic,
            wrong version, collinear face, short edge, empty text and unknown entries are
            refused without touching the open document
```

### Limits

- Rotate is around the vertical axis only, and Scale is always uniform.
- Guides do not extend to infinity and cannot be erased individually yet.
- Text is screen-facing Qt-painted text; no 3D text geometry and no editing after placement.
- Groups are not implemented (see next milestone).
- The UI paths (dialog wiring, label painting, shortcut suspension) compile and are reviewed but
  have not been seen on a display.

## Session 17 — zoom precision and snap-marker sizing

### Reported

Placing a point 1 mm away from an endpoint of a 600 mm square was awkward: zooming felt coarse and
sometimes overshot the object, and the snap/anchor circles grew on screen as you zoomed in until
they covered the very detail being placed.

### Marker growth was a stale-overlay bug

Snap markers and anchor dots are sized in world units as `pixels * camera.worldPerPixel()`, so
they stay a constant size on screen. That size is only correct for the camera state they were
built with, but `updateOverlay()` ran only on mouse moves and tool actions. `wheelEvent()` zoomed
without rebuilding the overlay, so the circles kept their pre-zoom world radius and therefore grew
on screen as the view magnified. Orbiting had the same problem in the other direction: the
camera-facing circles kept the old view direction and went edge-on.

The overlay is now rebuilt after every camera change: wheel zoom, orbit and pan, Zoom Extents,
resize, projection switch and Reset View (`Viewport::refreshView()` for the last two, which are
driven from `MainWindow`).

### Perspective zoom now dollies along the cursor ray

Zoom used to translate the target so that the point where the cursor ray met the target plane
stayed fixed. Geometry closer or farther than that plane still slid across the screen while
zooming, which is what made it easy to zoom past the object. Perspective zoom now moves the eye
along the cursor ray itself (`newEye = anchor + (eye - anchor) * scale`), so every point on that
ray keeps its pixel at any depth. Parallel zoom keeps the translation method, which is exact there.

Shift + wheel gives quarter-step zoom for fine placement. The status bar and other camera
behaviour are unchanged.

### Zoom floors and the close-range grid

Session 16 floored the grid at a 1 mm cell, and the first fix here raised the zoom floors to match
it (`0.018` m and `0.012` m) so ten cells stayed visible. That gave up depth, which double-click
framing and surface-pivoted zoom both need, so the grid now continues down the 1-2-5 ladder below
a millimetre when the view itself is close: 0.5, 0.2, 0.1 mm cells. `Grid::spacingFor()` is unchanged
above roughly a 20 mm view, so ordinary work still shows whole-millimetre cells. The floors are
back down to `kMinDistance = 0.001` m (~0.6 mm visible height) and `kMinOrthoHeight = 0.001` m.

This only changes what the grid draws; typed input and readouts still use whole millimetres, and
geometry stays double precision. `render_smoke` now renders a 2 mm view and requires 10-60 cells and
a non-blank frame, and its spacing sweep starts below a millimetre instead of demanding the 1 mm
floor.

### Follow-up after user testing — stale snap and marker size

Zooming still left the snap marker away from the cursor: the snap point is stored in world space,
and zooming magnifies its pixel offset from the cursor, so a point inferred at the old scale drifts
away while the mouse is still. `wheelEvent()` now re-runs inference at the cursor position after
zooming, and the same refresh happens after orbiting, panning, Zoom Extents, projection switch and
Reset View. The marker therefore lands on the point nearest the cursor at the current scale.

The markers were also smaller than they needed to be large: snap dots dropped from a 5 px to a
2.5 px radius, anchor dots from 6 px to 3.5 px, and the vertex cross from 6 px to 4 px. At those
sizes the rings read as small dots and stop covering the millimetre detail being placed.

### Zoom pivots on the surface under the cursor

The zoom ray was anchored where the cursor ray met the view plane through the target, which is
invisible and usually behind the face the cursor is on. Zooming over a nearby face dollied the eye
toward that plane, straight through the face and into the object.

`Viewport::zoomAnchorAt()` now picks the visible face under the cursor with `pickFace` and
intersects the cursor ray with its plane; over empty space it uses the ground plane. That point is
passed to `Camera::zoom(steps, cursor, surfaceAnchor)`, which dollies the eye a fraction of the way
toward it, so the surface point keeps its pixel while the camera never reaches or crosses it. The
orbit target also moves toward that point, so the next orbit pivots where the user zoomed. The
camera keeps the old view-plane behaviour when no geometry or ground is under the cursor, and
orthographic zoom is unchanged because its translation is already exact at every depth.

### Double-click zooms to a face

With no tool or the Select tool active, double-clicking a face frames it without changing the orbit
direction (`Camera::focus(centre, radius)`). The camera centres on the face loop and sets the view
height to 2.6x its radius, leaving yaw and pitch alone. `focus()` deliberately has no half-metre
minimum radius, unlike `frame()` which frames the whole model, so a 20 mm face fills the view.
Drawing tools keep their own mouse handling and are not intercepted.

### Verification

```
cmake --build build              -> succeeds without warnings
camera_test                      -> PASS (new: nearby off-plane geometry stays under the cursor;
                                    zoom pivots on a surface point and never passes it; focus
                                    keeps the orbit direction and fills the view with a small
                                    face; both projections reach a ~1 cm view height)
render_smoke                     -> close-up 2 mm view: 20.8 cells, non-blank; all previous
                                    grid and zoom cases pass
ctest --output-on-failure        -> 5/5 passed, including render_smoke
```

### Limits

- Markers remain a fixed size in *screen* pixels by design (2.5–4 px); they no longer grow in world
  terms as you zoom in.
- The overlay is rebuilt on camera and tool events, not every frame. Fine while the camera only
  moves in response to input.
- Maximum zoom is now a ~0.6 mm perspective view and a 1 mm parallel view; the grid subdivides to
  stay readable there.
- Double-click framing is limited to the Select tool and the no-tool state, so it cannot disturb a
  half-finished drawing.
- The cursor itself is the system crosshair; the app does not draw its own cursor dot.

## Session 16 — whole-millimetre units

### What is now in

Millimetre readouts now use whole numbers, rounded to the nearest millimetre. Bare millimetre
inputs and explicit `mm` inputs must resolve to a whole millimetre, so fractional values such as
`20.5` are rejected in the default project unit. Explicit non-mm suffixes remain supported for
interoperability; for example, `2.5cm` is accepted and resolves to 25 mm.

The adaptive grid no longer descends below a one-millimetre cell size, keeping the visible working
scale consistent with the default unit precision while retaining double-precision geometry.
(Superseded in session 17: the grid subdivides below a millimetre at close range so it stays
readable when zoomed onto a face. Typed input still uses whole millimetres.)

### Verification

```
cmake --build build                         -> succeeds without warnings
camera_test, kernel_test, tools_test,
units_test                                  -> passed
ctest --output-on-failure                   -> 4/5 passed; render_smoke could not create a GL
                                               context in this headless session
```

## Session 15 — snap feedback refinement

### What is now in

Snap-name popups are delayed until the cursor rests for 350 ms and are limited to meaningful edge
inferences: `Endpoint`, `Midpoint`, and `On Edge`. Ground-plane and face labels no longer appear as
cursor popups. The status bar still reports the active inference.

The latest created point remains visible as a green camera-facing circle while a drawing tool waits
for the next point. Line, rectangle, and circle/polygon anchors are marked.

After the Line tool has an anchor, its cursor popup shows the live formatted distance to the current
endpoint instead of repeatedly showing `On Edge`. The status prompt follows the same distance-first
behavior.

Opposite-boundary inference now uses the exact world-axis direction when the cursor is following an
axis in the face plane. When the cursor reaches the opposite boundary, the endpoint snaps there as
an `On Edge` result, including for off-centre cross-face lines.

### Verification

```
cmake --build build                         -> succeeds without warnings
camera_test, kernel_test, tools_test,
units_test                                  -> passed
tools_test                                  -> opposite-boundary and axis-guided inference passed
render_smoke                                -> not runnable here; no headless GL context
```

## Session 14 — inference feedback and user documentation

### What is now in

Snap feedback is now explicit in the viewport as well as the status bar. Endpoint, midpoint, and
on-edge snaps use a camera-facing circle; endpoints are green, midpoints blue, and points elsewhere
along an edge red. Axis and face snaps retain a cross. Every active snap also gets a nearby label:
`Endpoint`, `Midpoint`, `On Edge`, `On Axis`, `On Face`, or `Ground Plane`.

The Line tool has a guarded opposite-boundary inference. When its anchor is on a face boundary and
the cursor approaches the opposite boundary, the inferred point extends to that boundary even when
the cursor is still slightly inside the face. This makes off-centre cross-face lines as easy to draw
as midpoint-to-midpoint lines. The behavior is limited to Line so Move and other tools do not become
overly magnetic.

Added [docs/USER_GUIDE.md](USER_GUIDE.md), covering navigation, tools, selection, inference labels,
units, typed measurements, drawing across faces, and current limitations.

### Verification

```
cmake --build build                         -> succeeds without warnings
camera_test, kernel_test, tools_test,
units_test                                  -> passed
tools_test                                  -> opposite-boundary inference and all previous checks
                                               passed
ctest --output-on-failure                   -> 4/5 passed; render_smoke could not create a GL
                                               context in this headless session
```

## Session 13 — edge and vertex selection

### What is now in

`SelectTool` can now pick and select vertices and mesh edges as well as faces. Plain clicks replace
the selection, Shift-click toggles an entity, and the existing face box selection remains intact.
The viewport draws selected and hovered edges/vertices as overlay cues.

`MoveTool` now accepts face, edge, and vertex selections. The model and kernel gained a shared
vertex-translation path, so moving an edge translates both endpoints and moving a vertex translates
only that vertex. The existing whole-face planarity guard and one-step undo behavior apply to all
three selection types. Move now infers targets on existing geometry as well as the ground plane.

### Verification

```
cmake --build build                         -> succeeds without warnings
camera_test, kernel_test, tools_test,
units_test                                  -> passed
tools_test                                  -> edge selection, vertex selection, edge Move,
                                               vertex Move, undo, and mesh validity passed
render_smoke                                -> could not create a GL context in this headless
                                               session; no render assertion was reached
```

### Limits

- Box selection still selects faces only; edge and vertex selection is click-based.
- Loose edges are still not part of the selectable mesh-edge set and do not move with mesh edges.
- Selection remains index-based; undo/redo clear it, while stable IDs and reconciliation after
  topology-changing edits are still needed.

## How to build and verify

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
(cd build && ctest --output-on-failure)
```

## Session 11 — Move

### Kernel

`Mesh::moveFaces(faces, delta)` translates **every vertex used by the given faces** and lets the
neighbours stretch with them. `extrudeFace`'s stitched-face branch now delegates to it, so push/pull
and move share one implementation and one safety rule: after the move every face is re-checked for
planarity, and the whole thing is rolled back if any face would be left bent.

That rule fires less often than expected, and that is worth knowing: translating a *whole* face drags
its neighbour's shared edge as a rigid line, and a quad whose opposite edges stay parallel remains
planar. So moving one face never bends a neighbour. The refusal needs a neighbour with **two**
moved edges that are not parallel — e.g. lifting two walls of a box that meet at one corner of the
top face. `kernel_test` asserts exactly that pair, plus a refused move leaving positions, faces and
volume untouched.

### Tool

`MoveTool`: the first click sets a **base point** (inference and axis locks apply, so moves lock to
X/Y/Z like SketchUp), the second click moves the selection by the difference. A typed distance moves
along the direction the cursor established. With nothing selected, the first click picks the face to
move. The preview draws the moving faces' outline at the offset. `Document::moveFaces` records one
undo step.

Selection now **survives a tool switch** (`SelectTool::activate` only clears the hover); Esc, undo and
redo clear it, because face indices may no longer mean the same thing after those.

### A latent bug this exposed

Tool shortcuts were window-wide, so pressing `c` while typing `250cm` in the measurements box could
switch to the Circle tool (`m` for metres would hit Move the same way). Every tool action's shortcut
is now `WidgetWithChildrenShortcut` on the viewport, so letters typed into the box are safe and the
keys still work over the canvas.

### Verification

```
ctest --output-on-failure   -> 5/5 passed, zero warnings
kernel_test a box's top face slides 0.5 m sideways: 6 faces, volume unchanged, every face planar,
            valid; a wall slides 0.25 m along its plane; lifting two corner-sharing walls is
            refused and changes nothing; a free face moves 1 m up; out-of-range and zero moves
            are refused
tools_test  select a face, Move: first click sets the base (no change), the preview follows the
            cursor without moving geometry, the second click moves the face 1 m in X with no new
            faces, undo restores it; a typed 0.5 m moves it along the cursor direction; with
            nothing selected the first click picks the face to move
```

### Limits

- **Edges and vertices still cannot be selected or moved** — faces only.
- Moving a face into another face does not split or intersect anything; the geometry simply overlaps
  until a later heal pass exists.
- Loose edges do not move with a face, because they are not part of the mesh.
- Rotate and Scale are not implemented; the selection machinery they need now exists.

## Session 10 — selection

### What is in

`SelectTool` (Qt-free, in `tools/`):

- **Click** a face selects it, replacing the previous selection. Clicking empty space clears.
- **Shift-click** toggles a face in or out of the selection.
- **Drag a box** selects every face whose centre projects inside it. A drag shorter than 4 px is
  treated as a click, so clicking still works after a tiny hand movement.
- **Esc** (or switching tools) clears the selection. Selecting never mutates the document.

`Viewport` gained `ToolKind::Select`, a press/drag/release path that defers the decision until
release, and a selection box drawn on the view plane through the camera target — so it reads as a
screen-space rectangle in both projections without a second shader path.

`MeshRenderer::setMesh` now takes a **list** of highlighted faces rather than one index; the solid
shader already had a per-vertex highlight attribute, so multi-selection needed no new shader. The
viewport re-uploads only when the highlight set actually changes.

**Space** selects the tool. The shortcut is scoped to the viewport (`WidgetWithChildrenShortcut`)
so it does not swallow spaces typed into the measurements box.

### Verification

```
ctest --output-on-failure   -> 5/5 passed, zero warnings
tools_test  two faces 3 m apart: first click selects face 0; clicking it again reports no change;
            Shift-click adds face 1 (2 selected, isSelected true for both); Shift-click again
            removes it; a plain click replaces; a screen box round both faces selects 2; a box
            round one selects 1; an additive box keeps 2; clicking empty space clears; the
            document revision is unchanged throughout
```

### Not done, deliberately

- **Edges and vertices are not selectable.** Faces are what push/pull and move need first; edge
  picking is the same screen-distance code the eraser already uses, and belongs with Move.
- **No enclosing vs crossing distinction** (SketchUp selects only fully enclosed entities when you
  drag left-to-right). Every face whose centre is inside the box is taken, including faces hidden
  behind others.
- **Selection is not undoable yet**, although `docs/PROJECT_GUIDE.md` says it should be; it lives in
  the tool, not the document, and undo clears it.
- No move/copy yet — that is the next step, and the reason selection exists.

## Session 9 — millimetres, units, typed rectangle

### What the user asked for

1. A unit option: metres, millimetres, inches — with **millimetres as the working unit** for now.
2. After clicking the first corner of a rectangle, typing `20,20` should build a 20 x 20 rectangle.

### Typed dimensions already worked; they just meant metres

`RectangleTool::applySize(width, depth)` and the measurements box were already wired. What was
missing was the unit: a bare `20` was 20 **metres**, so `20,20` produced a 400 m slab. The entry
splitting that used to live inside `Viewport` moved to `units/` as `splitMeasurement` /
`splitLengths`, so the exact "20,20" path is covered by `units_test` instead of being untestable Qt
code.

New module `src/units/{units.h,units.cpp}` (Qt-free, tested by `tests/units_test.cpp`):

- `enum class Unit { Millimeter, Meter, Inch }` with `unitInMeters`, `unitSuffix` (`mm`/`m`/`in`),
  `unitName`.
- `formatNumber` / `formatLength` turn metres into a trimmed, readable value in a unit.
- `parseLength(text, current, allowNegative, &metres)` — bare numbers are read in the **current**
  unit; an explicit suffix always wins: `mm`, `cm`, `m`, `in`, `"` (inch), `ft`, `'` (foot). Zero and
  (unless allowed) negative values are refused, as are trailing junk and overflow.
- **Geometry stays in metres.** The unit is a display/input setting only; switching it never moves
  anything, and no kernel code knows about units.

So with the default unit, `20,20` is 20 mm x 20 mm, `2m` is two metres, `50` is 50 mm.

### The unit is visible and switchable

- `Viewport::unit()` / `setUnit()`; the viewport feeds it to every tool prompt and to typed input.
- A **Units** combo box in the bottom bar (Millimeters / Meters / Inches), default Millimeters. It
  hands focus back to the viewport so typing keeps working.
- The status bar distance and the live tool readouts use the active unit: rectangle shows
  `Rectangle: 20 mm x 30 mm - click the opposite corner, or type width,depth`; line, circle and
  push/pull show their live length/radius/offset the same way.

### Typing over the canvas (reported)

The measurements box only worked if you clicked it first. SketchUp's value control box is live while
you draw, and that is what the user asked for: start a rectangle, type `20,20`, watch it become 20
by 20 mm.

- `Viewport` now forwards printable keystrokes, Backspace and Enter to the shell
  (`measurementKeyPressed` / `measurementBackspacePressed` / `measurementEnterPressed`). The
  measurements box receives the text and takes focus, so the rest of the entry lands there.
- **The shape follows the numbers before Enter.** `Viewport::previewMeasurement(text)` parses what is
  in the box and asks the active tool to update only its preview: `RectangleTool::previewSize`,
  `LineTool::previewLength`, `CircleTool::previewRadius`, `PushPullTool::previewDistance`. Partial or
  invalid text is ignored silently, because half-typed values are normal.
- Enter commits through the existing `submitMeasurement` path, which still reports a reason when a
  value is refused.
- Typed sizes are **axis-aligned towards the cursor**, exactly like clicking two corners: the
  quadrant comes from the mouse, the dimensions from the text, and the winding is always
  counter-clockwise so the normal faces up. A single number for a rectangle is a square.
- `measurementReset` fires on any tool action boundary (click, cancel, tool change, undo/redo) so a
  stale value never gets appended to the next one.

Tool shortcuts still win over typing (Qt actions run first), so `L`, `R`, `C`, `G`, `E`, `P` switch
tools rather than entering letters; every character a dimension needs (`0-9 . , - / m c i n f t " x`)
reaches the box.

### The default view is now millimetre-scale

The camera used to open with ~69 m of ground visible, so a 20 mm rectangle was a speck and clicking
its first corner at that scale was guesswork. `Camera` now defaults to a **1.5 m visible height**
(distance 2.4 m perspective, `orthoHeight_` 1.5 m parallel), which is where millimetre sketching
lives. `Reset View` uses the same framing.

`tools_test` draws 3-4 m test shapes, so it now frames its own cameras (`testCamera()`, 20 m) rather
than relying on the app default. That is a test-fixture change, not a weakened assertion.

### The grid already fits millimetres

The 1-2-5 ladder in metres yields 1 / 2 / 5 / 10 / 20 / 50 / 100 mm cells at millimetre zoom, so no
grid change was needed. It is **not** imperial-aligned yet: in inches the cells read as awkward
millimetre values.

### Verification

```
ctest --output-on-failure   -> 5/5 passed, zero warnings (new: units_test)
units_test  20 (mm) -> 0.02 m; 20 (m) -> 20 m; 2 (in) -> 0.0508 m; 20mm -> 0.02 m;
            2.5cm -> 0.025; 3in / 3" -> 0.0762; 1ft -> 0.3048; rejects "", "abc",
            "20mmx", "0", "-5", "1e999"; "-5" accepted for push/pull; display
            round-trips ("20 mm", "0.02 m", "1 in") through the parser
render_smoke  axis probes moved to 500/500/300 mm for the new default view: all ok
tools_test    all previous behaviour unchanged (framing set explicitly); typed values preview
              without committing: 20x30 mm rectangle previews in the -X/-Y quadrant, area
              0.0006 with an up normal; a 250 mm line preview draws one 250 mm segment and
              no edge until committed; a 500 mm push/pull preview shows offset 0.5 and
              extrudes to 6 faces only on applyDistance
```

### Known limits

- Imperial input accepts decimals (`3.5in`) but **not fractions** (`3 1/2"`).
- The unit applies to typing and readouts only: the grid, snap tolerances and Z-up world are
  unchanged, and there is no inch-aligned grid yet.
- Typed dimensions still need the first click (SketchUp is the same); there is no floating VCB that
  follows the cursor.

## Session 8 — side faces, Circle, Polygon, Eraser

### Pushing a side face (reported)

Pushing the top of a pulled box worked; the side walls did not move. Same root cause as the previous
session's bug, one case further on: a wall of an open box has a **mixture** of stitched and free
edges, and the kernel still refused anything that was not fully stitched.

The rule is now simply: **if the face touches any neighbour, it is part of a surface and moves**
(vertices translate, neighbours stretch, free edges travel with it). Only a completely free face
extrudes new walls — otherwise a rectangle could not become a box. The planarity check still rolls
the move back if a neighbour would be left bent.

`kernel_test` pushes the front wall of an open box outward: no new faces, the wall's plane moves
1 m, every face stays planar. `tools_test` does it through `PushPullTool` after two top pushes.

### The pulled rectangle was open at the bottom (reported)

Pulling a rectangle up left a shell: no base. In SketchUp a free face is **copied** to the offset,
not moved — the source face stays where it was and the walls connect the two caps, so the result is
a closed box. Our extrusion reused the source face as the first wall.

`Mesh::extrudeFace` now emits **two caps plus walls**:

- the source face stays as the cap at the low end, **reversed** so it faces away from the new volume;
- a new cap is added at the offset with the original winding;
- each wall runs from the low cap to the high cap, outward-facing.

For a negative distance the two caps swap roles, so a downward pull is closed at the top instead.

Consequences: a pulled rectangle is 1 + 4 + 1 = 6 faces with `volume = area x height` (kernel test:
volume 2 for a 1x1 pulled 2 m), and pushing its base moves the whole base like any other connected
face.

### Circle and Polygon

`CircleTool(document, segments, label)` — centre, then a radius (clicked or typed), committed as one
N-sided face on the ground plane. A circle is a polygon with 24 segments; the polygon tool uses 6.
The hover snaps to the ground plane through the same helper the rectangle uses, and the radius is
projected onto the plane so the preview tracks the cursor. **C** and **G** select them.

### Eraser

`EraserTool` + `Mesh::removeFace` + `Document::eraseFace` / `eraseLooseEdge`. A face takes the edges
only it used; edges shared with neighbours stay, leaving the surface open. Loose lines erase
independently. **E** selects it. Undo covers both.

### Verification

```
ctest --output-on-failure   → 4/4 passed, zero warnings
kernel_test pulled 1x1 quad 2 m → 6 faces (two caps, four walls), 8 verts, 12 edges,
            area 10, signed volume 2, all faces outward, valid
tools_test  the bottom face exists (normal -Z); side face of the box moves 1 m outward,
            faces stay 6; circle r=1 with 24 segments → one face, 24 vertices, area
            3.1068 (~pi); hexagon r=2 → area 10.3923; both undo in one step; eraser
            removes a face and a loose edge, undo restores each
```

## Session 7 — undo / redo

`Document` now records the state **before** every successful mutation and keeps a bounded stack
(100 steps); Edit ▸ Undo/Redo (Ctrl+Z, Ctrl+Shift+Z) are live and enabled only when there is
something to do.

Design notes:

- **Whole-model snapshots, not command deltas.** At sketch scale a snapshot is a few kB, and it is
the one representation that cannot drift out of sync with the mesh. Command deltas need an inverse
- for every operation, including splits and coplanar merges; snapshots need none.
- **Recorded only after the edit succeeds**, so a refused push, a duplicate edge or a degenerate
  face never leaves a phantom undo step.
- **Every mutation is one step**: a face, an edge, a push. Redo is cleared by a new edit (no
  branching history).
- **Undo resets the tool state first.** Tools hold face indices and anchors, and after undo those
  may point at geometry that no longer exists — `Viewport::undo()` cancels every tool action before
  rebuilding the buffers.

### Verification

```
ctest --output-on-failure   → 4/4 passed, zero warnings
tools_test  add → undo → redo; push → undo restores the flat face; undo the creation;
            exhausted history returns false; a new edit clears redo; a refused edit
            records nothing
```

### Still open

- Undo does not restore a selection (there is no selection state yet — only the hover cue).
- 100 snapshots of a huge model would be heavy; revisit when performance matters.

## Session 6 — M4 (Push/Pull)

### What is now possible

Draw a rectangle, press **P**, click the face, move the mouse up and click again — or type
`2.5` and press Enter. The face moves along its normal and gets a wall on every boundary edge.
Negative distances push the other way. The face under the cursor is tinted blue while the tool is
active, so it is obvious what a click will grab.

**`Mesh::extrudeFace(face, distance)`** — the operation everything rests on, with two paths:

- **No stitched edges** (a loose rectangle): offset-copy the loop, replace the original face with
  side quads, append the moved face. The face keeps its normal, so the result is a consistently
  oriented open surface — a moved SketchUp face plus its walls, not a "solid with a cap".
- **Every edge stitched** (the top of a box): move the face's vertices along the normal. Neighbouring
  faces share those vertices and stretch with it, which is exactly what SketchUp does when a box
  gets taller. The move is rolled back if any face would stop being planar.
- **Mixed boundary** (the wall of an open box) is refused: walls would put a third face on the
  stitched edges. That needs the neighbours' loops rebuilt (see next up).

### Fix after user testing — "the second time it didn't work"

First pull worked; the second did nothing. Cause: after the first pull the new top face is stitched
to the walls it just gained, and `extrudeFace` refused every face with a neighbour — so the tool
died for that body after one use.

The "every edge stitched" path above is the fix: pushing that face now moves it and stretches the
walls. `kernel_test` pushes a box's top face twice and then a side face, checking volume 1 → 2 → 3 →
6 with six faces throughout; `tools_test` repeats the reported sequence through `PushPullTool`
(rectangle → pull 2 m → pick the top → push another 1 m, five faces, top at 3 m, mesh valid).

**`pickFace(mesh, camera, screen)`** in `src/infer` — nearest face whose plane the ray meets inside
its boundary. Shared by push/pull and, later, selection.

**`PushPullTool`** — hover → select → move → commit. The drag distance comes from the **screen
length of the normal at the face centre**: projecting the cursor offset onto it works in both
projections and does not collapse when the camera looks straight down the normal (which is the
common case for a ground face, and where a ray/line closest-point solution is singular).

The preview draws the offset outline plus vertical connectors, so the drag reads before the commit.

**Rendering** — `RenderMesh` carries a face index per triangle; `MeshRenderer::setMesh` takes a
`highlightedFace` and the solid shader tints it. `Viewport::updateHighlight()` re-uploads only when
the hovered/selected face changes.

### Verification

```
ctest --output-on-failure   → 4/4 passed, zero warnings
kernel_test  extrude a 1x1 quad by 2 → 5 faces, 8 verts, 12 edges, area 9, valid;
             walls face outward; a box face with neighbours is refused and nothing changes
tools_test   pick the face under the cursor, typed distance extrudes to 5 faces / 8 verts /
             12 edges, top 2 m up, area 40, valid; clicking empty space selects nothing
             and leaves the revision untouched
render_smoke extruded box with the top face highlighted: blue bias 96 vs 6 on a wall
```

`render_pushpull.png` was inspected: open-bottomed box with correct shading, crisp edges, blue top
face, grid and axes behind.

### Deliberate limits

- **No undo yet.** Push/pull is the first destructive tool, so undo is now the most valuable next
  piece of work, not a nicety.
- **Faces with a mixed boundary are refused** (the walls of an open box). Pushing those needs the
  adjacent faces rebuilt rather than stretched; that is the next kernel job after undo.
- Pushing a face through the opposite side of a body is allowed and leaves inverted walls; there is
  no intersection test yet.
- An extrusion was an open surface until session 8; it is now a closed box (two caps plus walls).
  The old text is kept here because it explains why the base went missing when you tested it.
- The drag distance uses the projected normal, so it is approximate in strong perspective; typed
  distances are exact.
- There is no "push/pull to here" inference onto other geometry yet.

## Session 5 — fixes from user testing

**Reported:** (1) drawing a triangle, the last edge does not seem to snap to the first point — is
that the expected workflow? (2) zooming in does not make the grid finer, and it looks blank when
zoomed in far.

Both were real defects, and (1) was two defects.

### 1. Loose edges were invisible to inference — fixed

The expected workflow *is* to click the first point again to close the triangle (SketchUp closes
the loop and makes a face). It failed because drawn lines live in `Document::looseEdges_` until
geometry encloses them, and `infer()` only looked at the **mesh**. So a triangle's own edges offered
no snap points at all — no endpoint, no midpoint, no on-edge.

- `Segment` moved to `kernel/types.h` (it is geometry, not document state).
- `InferQuery` gained `const std::vector<Segment>* segments`, and `infer()` now produces endpoint,
  midpoint and on-edge candidates from loose edges at the same ranks as mesh edges.
- `Viewport::inferQueryAt()` passes `document_.looseEdges()`.

### 2. A closed loop now becomes a face — new

`Document::closeLoops()` welds loose-edge endpoints into graph nodes, BFS-searches for a path
between the new edge's endpoints, checks the resulting polygon is planar, and adds it as a face,
consuming the segments. It runs after every loose edge is added, so three lines make a triangle and
four make a square, exactly as in SketchUp. On failure nothing is consumed.

Ground faces are flipped to point up. Duplicate loose edges are refused.

### 3. Grid spacing was tied to the orbit distance — fixed

`Grid::spacingFor()` took the camera **distance**, which never changes in parallel projection (only
`orthoHeight_` does). Zoom in there and the cells stayed metres wide while the view shrank to
centimetres: the ground looked blank. It also measured the patch and the fade from the distance.

- `Camera::viewHeight()` = visible world height at the target (perspective: `2·d·tan(fov/2)`,
  parallel: `orthoHeight_`).
- `Grid::draw(..., viewHeight)` and `Grid::spacingFor(viewHeight)` now work from that, so cells
  subdivide in **both** projections, and the patch stays `12 × viewHeight` across.

### Verification

```
ctest --output-on-failure   → 4/4 passed, zero warnings
tools_test    triangle drawn click-by-click: loose midpoint snaps, closing click snaps to the
              first point, loop becomes one face, loose edges consumed, area 2, normal up
render_smoke  new camera-zoom cases using the app's own wheel path:
              perspective 60 notches → view 0.032 m, 32 cells, 376k px: ok
              parallel   40 notches → view 0.421 m, 21 cells, 208k px: ok
              (the parallel case drew a blank ground before the fix)
```

`render_ortho_zoom.png` was inspected: a full, correctly subdivided grid at 0.42 m across.

### Deliberate behaviour, not a bug

Axis inference can capture the cursor when the axis line through the anchor projects onto it. The
default isometric view makes any move of `(+x, −y)` screen-vertical, so a click "behind" the
anchor along the view's up direction can land on the Z axis instead of the ground — the preview
turns blue when it does. SketchUp behaves the same way. `triangleClosesIntoFace` therefore orbits
off the symmetric default before clicking; do not "fix" the test by relaxing the assertions.

## Session 4 — M3 (Draw)

### What is now possible

Open the app, press **L** or **R**, and draw. The rectangle tool makes a face; the line tool cuts
it. Everything below is implemented and covered by `tests/tools_test.cpp`, which runs with no
window and no GL.

**`src/model/document.{h,cpp}`** — owns the mesh, a `revision()` counter that advances on every
change, and the loose edges drawn outside any face. `addEdge()` is the interesting entry point: if
both endpoints lie inside an existing face, it cuts that face with the new edge; otherwise the edge
is kept as a loose edge until geometry encloses it.

**`src/infer/infer.{h,cpp}`** — a pure function from (camera, mesh, cursor pixel, optional anchor)
to a `SnapHit`, with this precedence: endpoint → midpoint → on edge → axis lock → on face, falling
back to the ground plane when nothing is near. Tolerance is in **pixels**, so snap strength does not
depend on zoom. Axis lock finds the point on the X/Y/Z line through the anchor closest to the
cursor ray, which is what paints the preview red, green or blue.

**`src/tools/tools.{h,cpp}`** — `LineTool` and `RectangleTool` state machines. Neither touches Qt
or GL: they consume an `InferQuery`, mutate the `Document`, and expose `previewLines()` plus a
`prompt()`. The line tool chains (after committing, the new point becomes the next anchor), keeps
working on right-click/Escape reset, and accepts a typed length. The rectangle tool is
ground-plane-only and accepts `width,depth`.

**Kernel additions** — `Mesh::splitEdge(halfEdge, point)` and `Mesh::splitFace(face, a, b)`.
Splitting inserts the new vertex into **both** adjacent loops (no T-junction), and the chord is
added as a real shared edge with mutual twins. Both operations rebuild the face structure into a
scratch mesh, so a failure cannot leave the mesh corrupt and vertex indices stay stable.

**Rendering** — `MeshRenderer` gained an overlay pass (per-vertex colour, depth test off) for the
rubber band and the snap marker. The viewport rebuilds buffers only when the document revision
changes, appends loose edges to the line buffer, and draws the overlay last.

**UI** — Line and Rectangle are enabled in the tool bar with **L**/**R** shortcuts and are
mutually exclusive; every other tool stays visible but disabled with its milestone. The status bar
shows the tool prompt and the current snap kind; the measurements box parses metres, or numbers
with `m`/`cm`/`mm` suffixes.

### Verification actually run

```
ctest --output-on-failure    → 4/4 passed, zero warnings
  render_smoke    grid/axes at 6 zoom+pan cases, box shading, and a drawn frame:
                  rectangle cut by the line tool + rubber band + midpoint marker
  camera_test     camera maths invariants
  kernel_test     topology, orientation, volume, stitching, merge
  tools_test      typed rectangle, clicked rectangle, endpoint/midpoint/on-edge/axis
                  inference, line splits a face, typed length makes a loose edge
```

`render_draw.png` was inspected: the rectangle is shaded, the cut runs between the two midpoints
as a crisp dark edge, the rubber band continues from the cut point to the right edge midpoint, and
the midpoint marker sits on that edge. Face count went 1 → 2, vertices 4 → 6, edges 4 → 7, total
area unchanged at 12 m².

### Not verified / known gaps

- **Still no window here**, so the interactive feel is unproven: single-letter shortcuts, the
  crosshair cursor, right-click cancelling a chain, and whether the snap marker reads well while
the mouse moves. All of that needs one run on your desktop.
- **No stable entity ids yet.** `Document` tracks a revision, not ids. Face indices change when a
  face is split, which is fine while nothing references them; ids belong with selection (M3's
  step 4), and they are the reason `splitFace` deliberately keeps the first half in the old slot.
- **No undo.** Undo must land with the first destructive tool (M4), and it will want the revision
  counter turned into stored snapshots.
- **Rectangle is ground-plane only.** The plane of the clicked face comes with push/pull.
- **A line ending inside a face** stays a loose edge instead of splitting it; a chord must run
  boundary to boundary. A chord across two coplanar faces cuts only the first.
- Loose edges now feed inference and close into faces (session 5), but overlapping loose edges are
  only deduplicated when they are identical end to end.
- Snap ranking is by category only; there is no "closest wins across categories" blend, and no
  parallel/perpendicular inference yet.

## Session 3 — essentials pass, then M2

### Essentials added before moving on

- **Compiler warnings enabled** (`-Wall -Wextra -Wpedantic -Wshadow`, `/W4` on MSVC) for every
target via a `workbench_warnings()` helper. The tree builds warning-free.
- **`tests/camera_test.cpp`** — the camera maths was completely untested and is the most intricate
  code in the project. No Qt, no GL, no window. Covers: eye at exactly the orbit distance, centre
  ray aimed at the target, orbit preserving target/distance and clamping at the pole, **pan moving
  the view by exactly the drag distance in pixels**, **zoom-to-cursor anchoring in both projections
  including 40 consecutive wheel steps**, zoom clamps staying finite, projection switch keeping the
  centre, and `frame()` fitting the bounding sphere.
- **GL failure is now visible.** `Viewport` emits `initializationFailed()` and `MainWindow` shows a
  message box (deferred out of `initializeGL`), instead of the app silently showing an empty window.

### M2 — geometry kernel (`src/kernel/`, no Qt, no GL)

| File | Contents |
|---|---|
| `types.h` | `Vec3` (double), `kGeometryEpsilon`, `kWeldTolerance` (1e-6) |
| `mesh.h/.cpp` | Half-edge mesh: vertices, half-edges with mutual twins, faces, edge slots, spatial-hash vertex welding, `mergeCoplanarFaces()` |
| `triangulate.h/.cpp` | Per-face planar ear clipping into flat `f32` buffers + unique edge line pairs |
| `shapes.h/.cpp` | `makeBox(min, max)` with outward CCW winding |

Key behaviours:

- **Sticky geometry** works at face-creation time: `addVertexWelded()` snaps corners to existing
  vertices within 1 µm, and `addFace()` stitches twins when a neighbour already owns the opposite
  direction of an edge. Drawing against existing geometry therefore merges automatically.
- **Non-manifold input is refused**, not silently corrupted: a third face on an edge, a repeated
  directed edge, or a degenerate loop returns -1 with no state change (validated before mutation).
- **`mergeCoplanarFaces()`** is the heal step: union-find over adjacent faces with matching normals,
  boundary-loop extraction for the merged region, then a rebuild **into a scratch mesh** so a
  failure cannot leave the real mesh corrupt. Groups with holes are refused for now.
- **`validate()`** checks twin symmetry, next/prev agreement, per-face loop closure and foreign
  half-edges. Every test calls it after every mutation.

Deliberately deferred: **mesh-wide `weld()`** and **`splitFaceByLine()`**. Both are only needed once
editing introduces near-coincident vertices and drawn lines that cross existing faces, i.e. in M3.
Creation-time welding is what M2 actually needs.

### M2 — solid rendering (`src/render/MeshRenderer`)

- Flat-shaded solid pass with two-sided lighting (`gl_FrontFacing` flips the normal), so an open
  face still looks solid from behind, as SketchUp behaves.
- **Faces are drawn with `glPolygonOffset(1, 1)`** so the edge pass wins the depth test cleanly at
  any zoom level. This is the trick that makes it read as a model instead of a blob.
- `Viewport` now builds a temporary 1 m cube on the ground, frames the camera on it at startup, and
  `View → Zoom Extents` frames real scene bounds (`Viewport::zoomExtents()`), so that placeholder is
  gone.

### Verification

```
cd build && ctest --output-on-failure
1/3 render_smoke  Passed
2/3 camera_test   Passed
3/3 kernel_test   Passed
```

`kernel_test` asserts: box is 8 vertices / 12 edges / 6 faces / 24 half-edges with Euler = 2;
every half-edge is twinned; all normals point outward; 12 triangles; surface area and signed volume
match analytically; two welded quads give 6 vertices / 7 edges / 2 faces with a mutual twin on each
side of the shared edge; coplanar merge reduces two quads to one 6-gon with the interior edge gone
and the area preserved; merging a box is a no-op; degenerate and duplicate faces are rejected
without corrupting state.

`render_smoke` renders the box (`build/render_box.png`) and asserts the top face is shaded
(luminance 200 vs background 239) and that edges are darker than faces (45 vs 200) at their
projected pixels. Frame inspected: correct occlusion, clean 1px edges, grid and axes behind.

### Not verified

- The app window with the box has still not been seen (no display server). `timeout 3 ./workbench`
  under the offscreen platform runs without crashing.
- Face picking, selection, and any tool interaction do not exist yet.
- Triangles are unindexed (3 vertices each) — fine at this scale, revisit for large models.
- `kWeldTolerance` is a fixed 1 µm; for very large or very small models it should become relative.

## File map

| Path | Role |
|---|---|
| `CMakeLists.txt` | `workbench` (app) plus `render_smoke`, `camera_test`, `kernel_test`, `tools_test` |
| `src/main.cpp` | Entry point. Sets `QSurfaceFormat` **before** `QApplication` |
| `src/ui/MainWindow.{h,cpp}` | Menus, tool bar (Line/Rectangle live, rest planned), measurements box, status bar |
| `src/render/Viewport.{h,cpp}` | `QOpenGLWidget`: GL init, draw, camera input, tool input, overlay |
| `src/render/Camera.{h,cpp}` | Turntable camera, `f64`, perspective/ortho, `rayThrough()`, `project()` |
| `src/render/Grid.{h,cpp}` | Procedural antialiased ground grid + axis lines |
| `src/render/MeshRenderer.{h,cpp}` | Flat-shaded solid pass, depth-biased edges, coloured overlay pass |
| `src/model/document.{h,cpp}` | Owns the mesh, loose edges, guides, text labels, groups, selection, revision counter, history |
| `src/infer/infer.{h,cpp}` | Screen-space snapping: endpoint, midpoint, edge, axis, face, ground |
| `src/tools/tools.{h,cpp}` | `LineTool`, `RectangleTool`, `CircleTool`, `EraserTool`, `PushPullTool`, `SelectTool`, `MoveTool`, `RotateTool`, `ScaleTool`, `TapeMeasureTool`, `TextTool` (no Qt, no GL) |
| `src/io/document_io.{h,cpp}` | Save/load the `.wb` text format (no Qt) |
| `src/kernel/types.h` | `Vec3`, tolerances |
| `src/kernel/mesh.{h,cpp}` | Half-edge mesh, stable entity ids, welding, face stitching, coplanar merge, transforms, validation |
| `src/kernel/triangulate.{h,cpp}` | Planar ear clipping → flat render buffers |
| `src/kernel/shapes.{h,cpp}` | `makeBox()` |
| `tests/render_smoke.cpp` | Offscreen FBO render + pixel assertions, including a drawn frame |
| `tests/camera_test.cpp` | Camera maths invariants, no GL needed |
| `tests/kernel_test.cpp` | Topology, orientation, volume, stitching, merge |
| `tests/tools_test.cpp` | Inference, drawing and editing tools, selection, typed dimensions |
| `tests/io_test.cpp` | Document save/load round-trip and malformed input |
| `AGENTS.md` | Entry point for AI sessions; rules |
| `docs/PROJECT_GUIDE.md` | Vision, stack, architecture, decisions |
| `docs/USER_GUIDE.md` | User-facing workflow, tools, snapping, units, and limitations |

Not yet present (by design): `src/io/` (M6). Selection and push/pull are the next milestones.
`CMakeLists.txt` builds the app plus six test executables.

## What was done — session 2026-11-24

Started from an empty repo and completed M1.

### Decisions made this session

1. **Qt 6 Widgets + `QOpenGLWidget`, OpenGL 3.3 core via `QOpenGLFunctions_3_3_Core`.** No
   GLEW/glad dependency; 3.3 core is the portable floor.
2. **Z-up world, 1 unit = 1 m, `+X` red / `+Y` green / `+Z` blue.**
3. **Camera is double precision**, turntable about a pivot, with cursor-anchored zoom that works
   identically for perspective and parallel projection (measure world point under cursor → change
   zoom → translate target by the difference).
4. **Default view**: yaw −45°, pitch +30°, distance 110, ortho height 70.
5. **The grid is procedural, not line geometry.** Per-fragment `fwidth` antialiasing with spacing
   snapped to a 1-2-5 ladder from camera distance. Fixed 1-unit lines produced severe moire at
   this zoom. `Grid::spacingFor()` is exposed and testable.
6. **The viewport fails safe**: `initializeGL` checks `initializeOpenGLFunctions()`; `paintGL`
   returns immediately when not ready, so a platform without GL cannot crash the app.
7. **Verification lives in a headless harness**, not in the app. A `--smoke` flag in `main.cpp`
   was written and then removed: `QWidget::grab()` cannot capture `QOpenGLWidget` content (it
   produced a false pass), and `grabFramebuffer()` crashed without a widget context.

### Verification actually run

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug   → ok
cmake --build build                                     → clean, no warnings
cd build && ctest --output-on-failure                   → 1/1 passed
```

`render_smoke` output:

```
GL 4.6 (Compatibility Profile) Mesa 26.2.2 | AMD Radeon Graphics (radeonsi, renoir, ACO, DRM 3.64)
X axis at (30,0,0) -> pixel (933,546): ok
Y axis at (0,45,0) -> pixel (933,253): ok
Z axis at (0,0,8)  -> pixel (640,317): ok
390554 non-background pixels
PASS
```

`QT_QPA_PLATFORM=offscreen timeout 3 ./workbench` → exit 124 (still running when killed, i.e. no
crash). The rendered frame was also inspected visually (`build/render_smoke.png`): clean
antialiased grid, three axes crossing at the origin, correct colors.

## Session 2 — zoom fixes (from user testing)

**Reported:** on a real desktop the window opens, the viewport and camera work, but zooming in
far makes the view "blurry/buggy" and the zoom range feels limited.

**Diagnosis — two real defects in the M1 renderer:**

1. **The grid was anchored to the world origin.** Its patch size and fade radius were derived from
   `spacing ≃ 0.0315 × distance`, so the radius was only ~1.1–4.2 × distance around **(0,0)**.
   Zoom in near the origin and the grid shrank to a small disc; pan away from the origin and it
   vanished completely, leaving bare background while the axis lines kept crossing the screen.
   That is almost certainly the "buggy" part.
2. **Near/far planes were badly scaled.** `near = max(0.02, 0.002 × distance)` while
   `far = 200 × distance + 1000`. As the view closed in, the near plane stopped shrinking but the
   far plane stayed ~1000 units away, so the depth ratio grew without bound and precision
   collapsed — the usual cause of shimmer and z-fighting in a close-up view. That is the likely
   "blurry" part.

**Fixes:**

- The ground patch is now a unit quad expanded in the vertex shader to `±8 × distance` and centred
  on `uFocus` (the camera target projected to z = 0), with the fade measured from the focus. The
  pattern still uses absolute world coordinates, so lines never slide while panning. This also
  keeps fragment coordinates small, which removes a latent f32 precision problem at deep zoom.
- `near = max(5e-4, 1e-3 × distance)`, `far = 4 × 10^4 × near` — a ratio of 40 000 at *every* zoom
  level instead of a ratio that explodes as you close in.
- Zoom floor lowered from 0.05 to 0.01 world units (1 cm), so zooming no longer feels like it hits
  a wall.
- `Camera` gained `setTarget()` / `setDistance()` (used by the tests, and needed by Zoom Extents).

**Verification:** `ctest` passes. `render_smoke` now renders five cases and asserts each has grid
coverage: default view, distances 10 / 1 / 0.1 / 0.01, and a view panned to (500, 500). It also
checks that the axis colours land on their projected pixels, and that `Grid::spacingFor()` keeps
the visible cell count between 15 and 60 across distances from 0.05 to 20 000. Generated frames
(`build/render_zoom_*.png`, `build/render_panned.png`) were inspected: the grid stays crisp and
constant-width at every zoom level, and is present when panned off the origin.

**Still open:** the "blurry" complaint was diagnosed by reading the code, not reproduced, because
this machine has no display server. If close-up views still look soft after this change, the next
suspects are HiDPI scaling (view would be rendered at logical rather than device resolution) and
MSAA interaction with 1px lines — both need a machine with a display to confirm.

### Not verified / known gaps

- **The application window has never been seen.** Rosetta: no display server here. The Qt widget
  wiring, menus, tool bar and measurements box are compiled and constructed but not visually
  confirmed. First thing to do on a machine with a display: `./build/workbench` and check that the
  grid, axes and camera feel right.
- Zoom behaviour at the *floor* (0.01) and the *ceiling* has only been checked by rendering stills,
  not by hand while orbiting. (Superseded for the maths by `camera_test`, added in session 3; the
  feel still needs a display.)
- The measurements box accepts text and only prints a status hint; it is wired to the tool system
  in M3.
- Tool bar entries are present but disabled (they document the scope).
- `File ▸ New/Open/Save` are present but disabled until M6.

## Next up — the remaining scope

In order:

1. Scale handles for non-uniform scaling with the mouse, and a stored group-level transform.
2. Arcs/fillets and hole support, which would also let an extrusion collapse a solid cleanly and
   give Offset a fillet option.
3. Undo stack as command deltas if snapshot size ever becomes a problem.

Known gaps worth remembering: erasing one face of a closed body leaves the rest open (correct for
the model, but SketchUp would also clear the orphan edges' faces), and the grid is not
inch-aligned when the unit is inches.

Acceptance for finishing M4: draw a rectangle, pull it into a box, push one of the *box's* side
faces in, erase an edge, all with undo.

## Open questions

- Units are settled for now (session 9): the project unit is **millimetres** by default, selectable
  from the bottom bar (mm / m / in); bare typed numbers use the active unit and explicit suffixes
  always win. Still open: fractional inches (`3 1/2"`) and an inch-aligned grid.
- Should the grid be toggleable (SketchUp shows no grid by default)?
- Selection palette and hover highlight colour.
- Whether pushing a face into itself should clamp at the opposite face or refuse.
- Text tool scope: screen-facing labels only, or true 3D text geometry?
