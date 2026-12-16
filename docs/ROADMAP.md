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
| 10 | Sign the Windows builds | distribution | S–M |
| 12 | Component instancing | product decision | L |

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

## 18. SketchUp's navigation and annotation tools — future palette

**Why.** The user reviewed SketchUp Web's tool set. These are useful additions to the drawing loop
and none of them changes the model's geometry, so they are cheaper than they look. They are recorded
here so the descriptions and the order are not rediscovered later; none is planned for the current
queue.

| Tool | SketchUp behaviour | Fit in Workbench 3D |
|---|---|---|
| **Dimensions** | Select an edge, curve or two points to dimension, or drag one to move | Landed: Ctrl on the tape's second point keeps the span as a `Dimension` with two anchors, a lift and a length that follows the project unit; a selected dimension drags by its line to move it, or by an end to re-anchor it. |
| **Position Camera** | Select the camera position | Landed: the command bar's Position Camera button arms one click that puts the eye on the picked point and keeps the orbit target. The mode ends on the click and Escape cancels it. |
| **Look Around** | Drag in a direction to turn the camera | Landed: the command bar's Look Around button arms one drag that turns about the eye, at the orbit rate and with its inversion. Releasing ends the mode. |
| **Walk** | Click and drag to walk; Ctrl runs, Shift moves vertically/sideways, Alt disables collision | Landed: the command bar's Walk button is a persistent mode. The eye keeps its height above the support under it, Ctrl runs, Shift changes that height, and Alt ignores collision. Walls and rises over the step limit stop the walk, a sweep across the body's width catches thin posts, and a head probe stops it under a low beam. Orbiting or zooming while armed keeps the height the eye has then. The kernel exposes the segment and support probes it uses. |

**Deliberately left out.** SketchUp's **Scenes** are outside v1 by `PROJECT_GUIDE` §2: the project has
no named views, styles or animation, and adding them would be a document-format feature, not a
navigation tool.

**Order if taken up.** All four have landed: Dimensions, Position Camera, Look Around and Walk.
Nothing in this section remains queued. An **Orbit** command-bar mode (Ctrl+Shift+O) was added later
for machines without a usable middle mouse button: it is persistent like Walk, and left-dragging
orbits at the middle-drag rate and inversion.

**Verify.** Position Camera and Look Around are covered by `camera_test` (the eye lands on the
picked point and the target stays fixed; a look-around drag keeps the eye and distance) and by
`ui_test` (the command-bar entries arm, place or turn, and Escape cancels). `kernel_test` covers the
segment and support probes, and `ui_test` walks into a wall and checks that the eye stops, that Alt
passes through, that Shift changes the height and Ctrl increases the distance, that an orbit does
not reset it, and that a low beam and a thin post beside the path both block the walk.

---

## Not planned

Kept here so the same ground is not re-argued: textures and a material library, sun and shadows,
follow-me, constraints and parametric history, `.skp` import, a plugin API, multi-document tabs,
cloud storage and collaboration, an organic/NURBS modeller. Each is either a second engine or a
distraction from the draw → extrude → assemble loop that `docs/PROJECT_GUIDE.md` §1 defines.
