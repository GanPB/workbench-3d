# Router corner seams

Status: **fixed for the two-edge corner (sessions 420-426), with known
multi-edge limits.** Session 473 closed the corner for cuts set in from the edge:
the void clip skipped `RouterCutRecord::pocket` records, so the strips of an
inset cut were never trimmed against an earlier inset cut's void and the rim
closure fanned the leftover (two fans at 41 faces for the default 12 mm Round
nose, 4 mm and 20 mm inset; 33 faces and no fan after the fix, which builds a
pocket's clip fan from its first profile point). Two inset 0 flutes that both
reach the edge still meet in a knife-thin wedge where they are tangent to their
walls. Ray-parity occupancy (0.4 mm grid, 0.5 mm band, all four reference-face
choices) matches the analytic union of the two flutes, so the solid is right and
the wedge is the union's boundary, not a clipping mistake. Removing it needs a
union rebuild or a miter face. `kernel_test` now covers the inset cut itself in
`routerInsetMovesTheCut`. Session 426 merges the coplanar face fragments the prism
clipping leaves, removing the crosshatch of internal lines in the corner; the
merge is limited to the faces the cut created or changed. Session 424 rewrote the curved profiles to match their
names and added prism-void clipping for Round nose, Cove and 120 V-groove.
Session 425 made that clipping work when the earlier cut removes the shared
corner vertex: cut records keep endpoint positions as a fallback, the near
check uses them plus weld tolerance, and Roman ogee and Double Roman use the
same void clipping. Two-edge cuts close for every bit (probe: valid=1,
free=0), and ray-cast occupancy at 72^3 samples finds no corner mismatch for
Cove, Roman ogee or Double Roman. Remaining limits: over all twelve box edges
Cove, Roman ogee and Double Roman refuse the last 4 edges (RebuildFailed when
subtracting the next prism from a face already carrying a cut opening), and
curved bits leave many more faces than straight bits (647/325/443 faces after
eight cuts in the session 425 20 mm size, 15 mm depth probe). A 15 mm Mortising
probe cut 12/12; the session 424 20 mm probe refused 2 edges. After the cut is built, any free
rim inside the cut's neighbourhood is closed: a planar rim gets the missing
face, a non-planar one (two curved profiles meeting) is fanned to a centre
vertex. The profile-fit test is skipped at an end that meets a cut of
comparable size, which lets the previously refused bits reach the build; an
over-large bit is still refused there.

## What fixed it (session 420)

- `Mesh` records every successful cut (edge ends + profile reach); a cut end
  that meets one of comparable size skips the fit test there.
- After the strips and caps, free half-edges inside the cut's neighbourhood are
  collected into loops and closed: the loop is reversed (the free edges run
  with the surrounding faces) and added as a face when planar, or fanned to a
  centre vertex when not.
- A strip or cap that cannot be added is skipped instead of failing the whole
  cut; the rim closure then fills what is left. A free rim that the mesh already
  had before the cut is left alone, and any new free edge still open after the
  closure refuses the cut instead of saving an open solid.
- Cut records store stable vertex ids, not world positions, so they follow the
  geometry when it moves, are dropped when `Mesh::clear()` runs, and are ignored
  when an end vertex is gone. The fit test is skipped only when the new profile
  is no larger than the cut it meets.
- `tests/kernel_test.cpp` (`routerCornersStayClosed`) requires every bit to cut
  both edges, leave a valid mesh and `free=0`, and checks that records clear
  with the mesh and that an over-large bit is refused at a small corner cut.

## What shipped before (session 419, superseded)

- `Mesh` keeps a `RouterCutRecord` list (edge endpoints + profile reach) filled
  by every successful router cut, cleared with the mesh and not saved.
- `routerEdgeRefusal` and `routerEdge` use it to recognise that an edge end
  meets an earlier cut. For Straight, Cove, Roman ogee, Double Roman, Dovetail,
  Round nose and V-groove the second cut is refused with the new
  `RouterRefusal::CornerSeam` and a status line that says why.
- The Double Roman profile is now monotone, which also closed its **single**
  cut (it used to leave 6 free half-edges on its own).
- `tests/kernel_test.cpp` (`routerCornersStayClosed`) locks both halves: the
  four mitering bits close the corner, the seven others are refused and leave a
  closed solid.

## Symptom

Routing two edges that share a corner with a bit other than round-over, chamfer,
rabbeting or the square mortising step leaves the corner "bugged": holes,
floating flaps, or a refusal. The chamfer/round-over corner was fixed in session
400; the new bit catalogue (session 415) exposed the same class of failure for
profiles with a flat land or curved strips.

## Reproduction

A dev-only target builds a 0.1 m box, finds two top edges that share a corner,
cuts one and then the other with the same bit, and reports the return value,
refusal code, mesh validity, free half-edges and volume:

```bash
cmake --build build --target router_corner_probe
./build/router_corner_probe
```

Committed-state results (`A` / `B`: cut face count, refusal in brackets):

| Bit | A | B | Valid | Free half-edges | Note |
|---|---|---|---|---|---|
| Round-over | 6 | 14 | yes | 0 | clean miter |
| Chamfer | 6 | 7 | yes | 0 | clean miter |
| Rabbeting | 6 | 8 | yes | 0 | clean miter |
| Mortising | 6 | 8 | yes | 0 | clean step |
| Straight | 6 | 8 | yes | 0 | corner closed |
| Cove | 6 | 14 | yes | 0 | corner closed |
| Roman ogee | 6 | 12 | yes | 0 | corner closed |
| Double Roman | 6 | 11 | yes | 0 | corner closed |
| Dovetail | 6 | 8 | yes | 0 | corner closed |
| Round nose | 6 | 15 | yes | 0 | corner closed |
| 120 V-groove | 6 | 9 | yes | 0 | corner closed |

The pre-guard measurements (4/25/21/33 free edges and the refusals) are in the
attempt log below.

`Free half-edges` counts half-edges with no twin. A closed solid must report 0;
`Mesh::validate` cannot see them, so the probe checks both.

## Code map

- `src/kernel/mesh.cpp`
  - `routerProfile(bit)` — the 2D cross-section of the cut, in (across the
    reference face, down the bearing face) coordinates from the edge corner.
  - `routerEdgeRefusal(halfEdge, bit)` — validity and profile-fit checks. The
    fit check tests `pointWithinFace` at both edge ends; after an earlier cut
    trims the adjacent face, the second cut can be refused here.
  - `Mesh::routerEdge(halfEdge, bit, refusal)` — the cut itself:
    1. collects `neighborFaces` near the edge ends (`collectNeighbors`) and
       measures how far they reach past the end (`extA`/`extB`);
    2. trims existing faces that the new prism passes through
       (`clipToPrism`, `subtractFromPlane`);
    3. builds the new profile strips over the extended span (`startA`/`startB`)
       and clips each strip to neighbouring cut faces' **planes**;
    4. splits existing edges at new points, adds the strips, and adds an end
       cap (`addCap`) only where no neighbour cut was found.
- `src/tools/router_tool.cpp` — `RouterTool` (preview, base outline, refusal text);
  `Document::routerEdge` wraps the kernel call in one undo step.
- `src/render/RouterCues.*` — reference/bearing face tint.

## Root cause

The corner miter is plane-based. For a strip parallel to a neighbour cut face it
is either skipped ("the land meets the earlier cut by trimming that cut") or
clipped by a half-space chosen from a reference point. A curved or multi-strip
profile removes a **non-convex** void whose boundary is not a set of half-spaces.
The new surface is therefore only partly trimmed: the part inside the earlier
cut's void remains as a flap (the 4/25/21/33 free edges), and the coplanar land
case leaves the new land overlapping the earlier land.

The refusals are a separate symptom: the profile-fit check looks for the profile
extent inside both faces at each edge end. An earlier cut at the corner has
already trimmed that face, so the extent test fails even though the strip would
be clipped into the corner (`RadiusTooLarge`). In the Dovetail case the fit
passes but the rebuild fails because the mismatched strips leave an open mesh
(`RebuildFailed`).

## What has been tried (all reverted; nothing shipped)

1. **Clip every strip to the neighbour planes, including coplanar lands.**
   Dovetail began cutting and was clean, but Rabbeting regressed from 0 to 4
   free edges, Cove/Ogee/Double Roman were unchanged, and Round nose/V-groove
   failed in the rebuild.
2. **Relax the profile-fit check at a corner when a neighbour cut exists.**
   Round nose and V-groove then reached the rebuild and failed there
   (`RebuildFailed`); Dovetail also failed.
3. **Outward-normal half-space clipping plus dropping coplanar strips that are
   already covered by a neighbour face.** Rabbeting still left the 4-edge flap:
   the earlier land has a hole cut by the new prism before the strips are added,
   so the new land piece is not a duplicate but the hole's boundary does not
   match its edges. Dovetail still failed the rebuild.
4. **A kind-based guard** refusing corners for Straight/Cove/Roman/Double.
   The detector (a nearby face not parallel to either edge face) also matched
   the box's own side faces, so it refused the **first** cut too. A guard must
   use a reliable "this end already has a router cut" test, or record the cuts.

Conclusion: plane clipping cannot express the union of two curved prisms. The
fix needs the material-remaining test (or an explicit union) at the strip stage.

## Safe, incremental plan

Do these in order; each step is independently testable and keeps the tool usable.

**Step 1 — safety net, no geometry change. Shipped in session 419.**
Refuse a corner cut when the profile cannot be trimmed yet, but only with a
reliable corner-cut detector. Options: (a) keep a short-lived list of router cut
prisms on the `Mesh`/`Document` for the current session, stamped with the edge
endpoints; (b) mark the faces a router cut creates (a face flag) and look for
one at the edge end. Do **not** repeat the kind-only/nearness guard. Test: every
bit cuts the first edge; the second adjacent edge is refused with a clear
refusal and the mesh stays closed, for the bits in the table that break today.
This step removes broken corners immediately.

**Step 2 — coplanar lands (Straight, Rabbeting).**
When an earlier cut trims a face on the strip's plane, the hole boundary comes
from the new prism's cross-section. Build the new land strip from that same
boundary (or split it at the hole) so the edges twin. Test with the probe:
Straight 0 free, Rabbeting stays 0, and the session-400 tests still pass.

**Step 3 — curved strips (Cove, Roman ogee, Double Roman).**
Clip each new strip to the material that remains, not to half-spaces. Ray-cast
"inside the pre-cut solid" for the strip's vertices (with an on-boundary
tolerance), split the polygon at the crossings, and keep the inside part. Test:
Cove/Roman/Double 0 free, volumes monotone.

**Step 4 — fit check at a corner.**
Once the strips are trimmed correctly, allow the profile extent test to use the
trimmed region at an end that meets a cut. Test: Dovetail, Round nose and
V-groove cut and the probe reports 0 free.

**Step 5 — full union (optional but simplest long term).**
Subtract the union of the two swept prisms at the shared corner instead of
mitering strip by strip, then delete the Step 1 guard. Test: all eleven bits,
0 free half-edges, valid mesh, sensible volumes.

## Acceptance

- `./build/router_corner_probe`: every bit reports `valid=1`, `free=0`, a
  volume below the plain box and above zero; no `RebuildFailed`.
- `kernel_test`: the session-400 adjacent chamfer/round-over and the catalogue
  cut loops pass.
- `tools_test` and full `ctest -j 4` pass.
- Look at a few corners in the app with Chamfer, Cove, Roman ogee and Dovetail,
  from both above and from the side.

## Notes

- The probe is a dev target, not a check, so it does not run in CI by default.
  Add it to the kernel test once it can assert the acceptance line.
- Undo is one step per router cut; a corner fix must stay inside
  `routerEdge`'s scratch mesh and keep the same single-delta promotion.
- Face colour and finish are copied to new faces at the end of `routerEdge`;
  new corner faces must join `newFaceIds` so they inherit them too.
- All measurements above are from a 0.1 m box with 20 mm bits; the failure also
  reproduces at 400 mm with the same relative sizes.
