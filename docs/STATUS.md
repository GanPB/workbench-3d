# Workbench — Status

Workbench 3D is a native desktop 3D sketching tool for woodworking (Qt 6 Widgets + OpenGL 3.3,
C++20). `docs/PROJECT_GUIDE.md` has the vision, rules and architecture; `docs/ROADMAP.md` has
the plan; `docs/PROJECT_ANALYSIS.md` has the current review findings.

## Current state

- **Branch:** `dev`. Sessions 576–578 (H3, H1) are pushed as `0b937ee`. Session 579
  (roadmap item 34, linear stock inventory and mixed-board optimization) is `3f3b4e2`.
  Sessions 580–588 (linear stock options editor, board display, per-project stock options,
  exact-section planning, automatic stock names, multi-lane layout fixes, sample projects,
  layout project switching and Escape to close layouts) are committed as `64d9a06` and
  pushed to `origin/dev`. The sample projects and PDFs in `projects/linear_stock_samples/`
  are kept untracked. Session 589 (2D SVG/DXF outline export and the SketchUp export filter
  fix) and session 590 (linear stock preset chooser) are committed on `dev`. Sessions 591–600
  (Linear stock Add stock window, read-only preset rows, its visual polish, the
  custom_board_layout review, the guillotine planner and layered drawing, the **Cut**
  strategy selector, and the compatible-offcut fallback) are committed on `dev`. The twelve
  trial projects under `projects/custom_stock_samples/` from session 595 were deleted in
  session 601 (with their saved options and recent entry); `projects/custom_board_layout.wb`
  and `projects/linear_stock_samples/` remain.
- **Needs a decision:** how linear stock options are stored. They currently auto-save per
  project path in settings; the recommendation is to move them into the `.wb` project document.
- **Needs review:** the Linear stock **Add stock** window and read-only preset rows
  (sessions 591–592), and the guillotine layout with the **Cut** strategy selector (sessions
  596–600). The **Preset** chooser from session 590 was removed.
- **Version:** 0.2.0. Published releases: `v0.1.0`, `v0.2.0`.
- **Build and tests:** Debug build is up to date; `ctest` passes 14/14 (last full run:
  session 602 before commit).
- **Broken:** nothing known.
- **Next:** item 12 (component instancing) needs only the SketchUp smoke tests on the user's
  side; the next implementable feature is item 26 (remaining cut-list and sheet-goods work).
  Items 28, 33 and 34 are closed.
- **History:** sessions 561–601 are below. Sessions 2–560 are in `docs/STATUS_ARCHIVE.md`,
  an internal file like this one.

## Session 601 — Remove trial custom stock projects

- **Cleanup.** Deleted untracked `projects/custom_stock_samples/` (12 `.wb` projects and
  README) and removed their saved stock-option groups and recent-project entry from
  Workbench settings. Kept `projects/custom_board_layout.wb` (user's project),
  `projects/linear_stock_samples/` and the other existing sample files. No code changed.

## Session 600 — Use compatible stock offcuts before buying

- **Cause (`01_mixed_stock_options.wb`).** With the added `Custom 46 × 46` board the plan
  still asked to buy one more because the tightest-section rule kept every apron on
  `Custom 112 × 31`; its single board holds only 4 × 690 mm, and the 5th apron was assigned a
  second board to buy even though the `Custom 173 × 47` board with two top slats had over
  1.8 m of full-width offcut that fits an apron.
- **Planner (`src/model/cutting.cpp`).** Existing tight-section free blocks are tried first.
  When no tight option has stock left on hand, the planner now checks compatible free blocks
  on existing wider boards, then another fitting option on hand for a new board, before
  buying another tight-shelf board. The updated project now plans 5 boards, 5 on hand and
  **0 to buy**, waste 21.4%; the 5th apron sits beside the second top slat on its board.
- **Tests and docs.** `cutting_test` updates the project-01 expectations (4 boards with 0 to
  buy without the extra stock, and the leg row check) and adds a wider-on-hand-before-buy
  case. `cutting.h` and USER_GUIDE describe the fallback. Full `ctest` passes 14/14.
- **State.** Uncommitted on `dev` with sessions 591–599.

## Session 599 — Cut strategy selector: Free blocks and Long strips

- **Model (`src/model/cutting.{h,cpp}`).** Added `CutStrategy { FreeBlocks, LongStrips }`
  and an optional strategy argument to `packStockOptions`/`packStock` (default
  `FreeBlocks`). Free blocks keeps the crosscut-first X→Y→Z split; Long strips splits
  Y→Z→X, ripping full-length strips before crosscutting pieces from them. Both keep kerf
  between pieces and residual blocks and share option selection, tightest-section and
  on-hand rules.
- **UI (`src/ui/StockLayoutWindow.{h,cpp}`).** Added a **Cut:** combo (`stockStrategy`)
  beside Kerf with **Free blocks** and **Long strips**, plus `cutStrategy()` /
  `setCutStrategy()`; the choice is stored as `layout/stock/strategy`, defaults to Free
  blocks, drives the plan/diagram/exports and is recorded as `Strategy` in the CSV report.
- **Tests and docs.** `cutting_test` checks both strategies place the same pieces, keep
  kerf and differ in strip-vs-row arrangement; `ui_test` checks the selector, plan
  switching and settings restore. Spanish entries added; USER_GUIDE describes the picker.
  Full `ctest` passes 14/14; `git diff --check` is clean.
- **State.** Uncommitted on `dev` with sessions 591–596.

## Session 598 — Layout selector discussion

- **No code changed.** Recommended keeping any selector small: free-block/crosscut-first
  (current, likely default) and a rip-first long-strip mode are the two most useful shop
  choices; a third split order (resaw/slab first) only if thick-stock samples justify it.
  Wait for the user's review of the sample projects before adding the selector.

## Session 597 — Layout model options (discussion)

- **No code changed.** Compared the current greedy 3D guillotine free-block planner with
  other cutting-layout families: shelf/strip packing, non-guillotine rectangle/nesting
  packing, cutting-stock pattern/MILP formulations, slab-first resaw plus 2D nesting, and
  operation-cost-aware guillotine search (fewer rips/setups, no thin slivers). Current
  direction stays in the guillotine family; a likely enhancement is trying multiple split
  orders or scoring candidate layouts by cut difficulty as well as board count and waste.

## Session 596 — Shop-practical guillotine layout

- **Planner (`src/model/cutting.cpp`).** Replaced persistent full-length lanes with 3D
  guillotine free-block packing. Every piece takes the near corner of the smallest free block
  it fits; the block is split X-first (crosscut a whole-width blank), then across width (rip
  strips), then across thickness (resaw layers), subtracting kerf on every split. Option
  choice, tightest-section rule, on-hand preference and unplaced reporting are unchanged.
- **Why (`custom_board_layout`/sample 01 board 3).** The old plan put three 520 mm legs end
  to end inside a 170 mm slat lane, leaving side waste and buying a sixth board. Now a 520 mm
  whole-width blank holds three legs side by side across the width and the fourth sits in the
  next row, using the two on-hand 173×47 boards and leaving five boards with one to buy.
  Across the 12 review samples, board counts improved on 01 (6→5), 03 (3→2), 07 (4→3) and
  11 (5→4); the others keep their board counts with less or equal waste.
- **Drawing (`src/ui/StockLayoutWindow.{h,cpp}`).** Boards are drawn as layered top-view
  guillotine diagrams: pieces are real length-by-width rectangles, uncovered area is hatched,
  and each thickness start is a separate strip labelled `Layer %1` (Spanish `Capa %1`). Canvas
  row heights follow each board's layers and length rows. The same drawing serves the PDF.
- **Tests and docs.** `cutting_test` adds kerf-gap checks across all three axes, updates the
  mixed-width/custom-board tests, and checks the project-01 leg pattern (three legs side by side
  in one blank, four legs on two boards). USER_GUIDE, cutting.h and StockLayoutWindow.h
  describe the guillotine layout. Full `ctest` passes 14/14; `git diff --check` is clean.
- **State.** Uncommitted on `dev` with sessions 591–595.

## Session 595 — Custom stock review projects

- **Review set (`projects/custom_stock_samples/`, untracked).** Created 12 `.wb` projects
  with non-standard custom stock sections and lengths, each with its stock options saved
  under its own project path in settings: `01_mixed_stock_options`, `02_kerf_tight_fit`,
  `03_rotated_section`, `04_grid_of_blocks`, `05_wide_thin_slats`, `06_mixed_thickness_resaw`,
  `07_long_narrow_mouldings`, `08_tiny_pins_and_dowels`, `09_almost_full_lanes`,
  `10_shortage_and_unplaced`, `11_no_stock_on_hand` and `12_exact_full_section`. Added a
  `README.md` with the stock, parts and review focus of each.
- **Verified.** Reloaded every `.wb`, read its settings options back with QSettings and ran
  `packStockOptions` with a 3.2 mm kerf. The plans use 1–6 boards, 0–5 boards to buy, 0–4
  unplaced pieces (only project 10) and 0.3–55.1% volume waste. No code changed.
- **State.** Untracked sample files for user review.

## Session 594 — Cut-friendly lane balancing for linear stock

- **Planner (`src/model/cutting.cpp`).** Exact-fit lanes are still reused, but when at least
  two more copies of the same section remain and the free cross-section still has room for a
  pure lane for every future distinct section, the planner opens one parallel lane of that
  section and balances the pieces over the two lanes. The lane tie-break now prefers the
  less-full lane. No third matching lane is opened proactively, every lane stays one
  full-section strip, and two copies still share one lane without adding a rip.
- **Result on custom_board_layout.** The 400×40 × 23.231 m board now balances the six tabletop
  slats 3+3 over two 105 mm lanes beside the 80 mm leg and 68 mm apron lanes (367.6 mm width),
  with the longest lane at 3.610 m and offcut 19.621 m (was 6.616 m / 16.615 m). The six bench
  slats remain unplaced because 55×55 does not fit 40 mm stock; one board and 88.3% volume
  waste are unchanged, the latter dominated by the long board. All cuts are straight rips and
  crosscuts with pure-section lanes.
- **Tests and docs.** `cutting_test` adds the custom_board_layout cut list (3+3 slat lanes,
  pure sections, offcut, unplaced bench slats) and a check that two identical pieces still
  share one lane. `cutting.h` and USER_GUIDE describe the practical balancing. Full `ctest`
  passes 14/14; `git diff --check` is clean.
- **State.** Uncommitted on `dev` with sessions 591–592; pending review.

## Session 593 — Review custom_board_layout linear stock plan

- **Reviewed `projects/custom_board_layout.wb`** (untracked): 4 parts / 20 pieces — 4 Table
  legs 750×80×30 mm, 4 Table aprons 900×68×35 mm, 6 Tabletop slats 1100×105×40 mm and 6
  Bench slats 1150×55×55 mm. Its saved stock option is `Custom 400 × 40`, 23.231 m, 1 on hand.
- **Findings.** The 6 bench slats are correctly unplaced: a 55×55 mm section does not fit a
  400×40 mm board. The other 14 pieces fit on the one board with valid kerf and lanes, but
  the packing is not fully optimized: all six tabletop slats chain end-to-end in one 105 mm
  lane (6.616 m) instead of two lanes of three beside the leg and apron lanes. A balanced
  layout uses 367.6 mm of the 400 mm width (2×105 + 80 + 68 + three 3.2 mm kerfs, leaving
  32.4 mm) and lowers the longest lane from 6.616 m to the apron lane's 3.610 m, raising the
  offcut from 16.615 m to 19.621 m. The cause is exact-fit lane reuse winning over opening a
  parallel lane in `packStockOptions`. Volume waste stays 88.3% either way because the
  23.231 m board (371.7 L) is large against the 43.5 L of placed parts.
- **State.** Analysis addressed in session 594 (cut-friendly balancing); the stock for the
  bench slats still needs a section at least 55 mm thick (or a second stock option).

## Session 592 — Polish the Add stock window

- **Look and feel (`src/ui/StockLayoutWindow.cpp`, `src/ui/SpanishText.cpp`).** Added an
  in-dialog title, a wider padded layout, white surface fields with focus borders, disabled
  field styling and a primary accent **Add** button. Preset-locked Width and Thickness fields
  hide their spin buttons and show a quiet disabled face; the hint under the fields switches
  between "Width and thickness are fixed by the preset." and "Enter the nominal width and
  thickness of your board." Number fields are right-aligned and On hand is compact. Spanish
  entries added for the two hint strings.
- **Tests and docs.** Offscreen renders of the preset and Custom states checked; no test
  expectations changed. `language_test` and full `ctest` pass 14/14.
- **State.** Uncommitted on `dev` with session 591; pending review.

## Session 591 — Linear stock Add stock window and locked preset rows

- **Add stock window (`src/ui/StockLayoutWindow.{h,cpp}`).** **Add stock** now opens a modal
  window with **Stock** (lumber presets `1×2` through `4×4` plus `Custom…`), **Name**,
  **Length**, **Width**, **Thickness** and **On hand**. Choosing a preset fills and locks
  Width and Thickness and follows the preset name while the name is automatic; choosing
  `Custom…` unlocks Width and Thickness and builds `Custom <width> × <thickness>`. The window
  starts from the selected stock (preset or custom), or from a 2×2, 3200 mm, one-on-hand stock
  when the list is empty. A custom board needs a positive width and thickness, and **Add** is
  disabled otherwise. The **Preset:** chooser beside the table and its helpers are removed.
- **Table editing.** Preset rows are read-only in the options table (Name, Length, Width,
  Thickness, On hand and computed columns); custom rows stay editable in place except **Used**
  and **To buy**. The preset/custom kind is stored per option (`custom` in settings, reading the
  older `customPreset` key and inferring from the section for older files) so custom rows
  reopen editable. Automatic names on custom rows follow their dimensions; typed names stay
  put.
- **Tests and docs.** `ui_test` checks the removed Preset chooser, the default read-only preset
  row, preset/custom Add stock window fields and locked/unlocked Width and Thickness, generated
  and typed names, Cancel, added row values and kinds, inline custom edits and restoring across
  projects; `language_test` covers the updated Spanish table. USER_GUIDE updated. Full `ctest`
  passes 14/14; `git diff --check` is clean.
- **State.** Uncommitted on `dev`; pending review.

## Session 590 — Linear stock preset chooser (trial)

- **Needs a decision — stock options persistence.** Stock options are saved per project path
  in application settings right away, not in the `.wb` file, so changing them does not mark the
  model dirty or prompt on close. Recommendation recorded: move stock options into the project
  document (or make the auto-save explicit) rather than the current per-path settings; not
  implemented yet. The inverse idea of typing a preset name in the Name cell to change the
  section was replaced with a dedicated chooser so the Name cell stays a free label.
- **Preset chooser (`src/ui/StockLayoutWindow.{h,cpp}`).** Added a **Preset:** combo beside
  **Add stock** / **Remove stock**, listing `Custom` and the lumber presets `1×2` through `4×4`.
  It reflects the selected row's section as the cells change (including turned sections); choosing
  a preset sets that row's Width and Thickness, lets an automatic name follow, and leaves a
  manually typed name alone. Choosing `Custom` switches the row to custom mode while keeping its
  Width and Thickness (an automatic name becomes `Custom <width> × <thickness>`, a manual name
  stays); the custom flag is saved per option so it survives reopening. Width/Thickness remain
  editable directly; typing a preset name in Name does not modify dimensions.
- **Fix after review.** The first chooser version snapped back to the preset when Custom was
  chosen because programmatic item-data writes fired `cellChanged` and cleared the automatic-name
  flag. `setOptionNameAuto` / `setOptionPresetCustom` now block the table signals while writing
  item data, and Custom stays selected until dimensions change away from preset values or a
  preset is chosen again.
- **Needs review — preset chooser.** The chooser and its Custom mode are a trial awaiting the
  user's verdict; they can be reverted if the UX is not liked.
- **Tests and docs.** `ui_test` covers the default 2×2 display, custom sections showing Custom,
  choosing 2×4 setting 89 × 38 mm, choosing Custom keeping 89 × 38 mm with a custom label,
  returning to 2×4, preset changes on manually named rows, Custom on a manually named row and
  typing a preset name not changing dimensions. USER_GUIDE and Spanish tooltip entries updated.
  Full `ctest` run passes 14/14.
- **State.** Committed on `dev` and pushed; may be reverted if the UX is not liked.

## Session 589 — SVG/DXF 2D outline export (item 28); SketchUp export filter fix

- **Outline exporter (`src/io/export_outline.{h,cpp}`).** Added `exportOutline` and
  `exportOutlineFile` for `OutlineFormat::Svg` and `OutlineFormat::Dxf`. It reads the selected
  face, or selected coplanar faces of a flat part, from the document selection, refuses
  non-coplanar surfaces, and writes each outer loop and hole as a closed path. Coordinates are
  shifted to the outline's lower-left corner at (0,0), in the project unit; outer loops are
  counter-clockwise and holes clockwise. SVG flips Y for upright viewing and carries physical
  width/height; DXF is R12 ASCII with `$INSUNITS` (mm/cm/m/in). File export uses the atomic
  temp-file pattern. It is a face-loop dump only, with no kerf/tool offset or G-code.
- **UI and translations (`src/ui/MainWindow.{h,cpp}`, `src/ui/SpanishText.cpp`).** File →
  **Export 2D Outline…** checks for a face selection, offers SVG and DXF filters, picks the
  format from the typed suffix or filter, and reports exporter errors. Spanish entries added.
- **SketchUp export bug.** `MainWindow::exportGeometry` checked the selected filter for the
  literal `"SKP"` while the filter text reads `SketchUp model (*.skp)`, so an extensionless
  SketchUp export fell through to STL. Extracted `MainWindow::exportModelFormat` to choose the
  extension from the typed suffix or case-insensitive filter wildcards; `.skp`, `.obj` and
  `.stl` now resolve correctly.
- **Tests and docs.** `io_test` covers a rectangle with a hole in SVG and DXF: loop coordinates,
  Y flip, winding, bounds, units in mm and cm, flat multiple faces, tilted/no-selection
  refusals, file export, and an unchanged STL export. `ui_test` checks the menu action and
  format resolution for English/Spanish SketchUp filters and typed suffixes. Docs updated;
  roadmap item 28 removed and next item noted. Full `ctest` run passes 14/14. Not tested with a
  real CNC/laser application, by design.
- **Review pass.** Added the `exportOutlineFormat` helper and tests for SVG/DXF filter
  resolution (English/Spanish, typed suffix), metre-unit SVG/DXF checks and a vertical-face
  projection check; updated README, PROJECT_GUIDE and USER_GUIDE. Verified the sample SVG with
  `rsvg-convert`; the user opened `flat_bracket.svg` in a browser and confirmed the two holes
  match the project.
- **Sample for review (untracked).** `projects/linear_stock_samples/flat_bracket.{wb,svg,dxf}`: a
  160 × 90 mm bracket with two 20 mm holes exported as SVG and DXF; its `.wb` is the flat
  project with the ring face ready to select.
- **SketchUp smoke test (user).** The detailed house `.skp` export opened in SketchUp Web with
  geometry/definitions present; textures differ and some faces are white, matching the known
  dropped textures/UVs limitation. Desktop SketchUp 2017–2026 remain open for item 12.
- **Still open:** pending for review.

## Session 588 — Escape closes the Layouts window

- **Layouts window (`src/ui/LayoutWindow.{h,cpp}`).** Added `keyPressEvent` handling
  `Qt::Key_Escape` by closing the window; other keys pass through as before.
- **Tests.** `ui_test` shows the combined Layout window, sends Escape and checks it closes.
- **State.** Full `ctest` run passes 14/14.

## Session 587 — Reload layout pieces on project switch; lane dimensions above and below

- **Layout pieces follow the open project.** `SheetLayoutWindow::clearPieces()` and
  `StockLayoutWindow::clearPieces()` empty their tables; `LayoutWindow::reloadProjectPieces()`
  clears both tabs and fills them from the current project with `useProjectParts()`. The main
  window calls it after opening, creating, clearing and recovering a project, next to
  `setProjectPath`, so rows from the previous project no longer remain in the layout window.
- **Lane dimensions.** With two or more cross-section lanes, the top lane's piece lengths are
  drawn above the board and the remaining lanes' rows below it, with the overall stock length
  under those; a single lane keeps its dimensions below. The header reserves room for the top
  row, and the canvas row-height rule accounts for top and bottom rows.
- **Tests and samples.** `ui_test` checks project switching reloads both piece lists and clears
  them for an empty project. Regenerated the four sample PDFs with the new dimension layout;
  full `ctest` run passes 14/14.

## Session 586 — Complex custom-stock sample project and PDF header

- **Complex sample (`projects/linear_stock_samples/dining_set.wb`).** Twenty boards across
  four part groups: Table leg 750 × 80 × 30 ×4, Table apron 900 × 68 × 35 ×4, Tabletop slat
  1100 × 105 × 40 ×6 and Bench slat 1150 × 55 × 55 ×6. Four custom stock options saved for the
  project path: Custom 80 × 30 (3600, on hand 1), Custom 140 × 35 (3000, on hand 1),
  Custom 220 × 40 (2600, on hand 2) and Custom 180 × 55 (2400, on hand 0). Planned result:
  5 boards, 4 in stock, 1 to buy, 30.7 % waste; two-lane boards for aprons and tabletop slats,
  a three-lane board for bench slats, and one board per custom stock option.
- **PDF (`dining_set_stock.pdf`).** Exported beside the project (7 pages) and checked with
  `pdftoppm`. The linear stock PDF header now prints `Stock: %1 stock options` with the kerf
  when more than two options would overflow the single header line; the summary page lists all
  options. Added the Spanish entry for the new header text.
- **State.** Sample project, its settings and PDF created; full `ctest` run passes 14/14.

## Session 585 — Sample linear stock projects and PDFs

- **Sample projects (`projects/linear_stock_samples/`).** Created `bookshelf.wb` (7 boards:
  2 sides, 3 shelves, 2 rails; 2×4 stock, 2440 mm, 2 on hand → 3 boards, 1 to buy),
  `workbench_frame.wb` (9 boards: legs/stretchers in 2×2 and aprons/cross rail in 2×4; 3
  boards with 1 to buy) and `multi_lane_rack.wb` (the 150 × 51 mixed-width two-lane case;
  one board on hand). Stock options were saved per project path in the Workbench settings.
- **PDFs.** Exported `bookshelf_stock.pdf`, `workbench_frame_stock.pdf` and
  `multi_lane_rack_stock.pdf` beside each project through the Linear Stock PDF export; checked
  the pages with `pdftoppm`, including the multi-lane board page.
- **State.** Sample files and PDFs created for review; no source or test code changed in this
  session. Working tree also holds sessions 580–584.

## Session 584 — Fix multi-lane linear stock packing and drawing

- **Lane selection (`src/model/cutting.cpp`).** A piece now compares an existing wider lane
  with opening a new lane in the free cross-section. An exact existing lane still wins, but a
  piece that fits a tight new lane opens it instead of sharing a wider lane. On the
  `linear_layout_test` plan the three 700 × 40 pieces now all take the 40 mm lane, and the
  80/70 mm pieces share the 80 mm lane; identical pieces are no longer split.
- **Cross-section kerf.** The first free-section split on a new board reserves the piece
  width/height plus the kerf when material remains, matching the later splits; the 40 mm lane
  starts at 83.2 mm beside the 80 mm lane.
- **Board drawing (`src/ui/StockLayoutWindow.cpp`).** Lane bands show the cross-section each
  run occupies, narrower pieces get their side waste hatched inside the lane, and the end-on
  profile draws lane footprints instead of overlapping piece rectangles. Length dimensions get
  one row per lane with short ticks, and the canvas gives plans with four or more lanes taller
  boards so all rows fit. The header's Used length is now the longest lane's consumption, so
  Used + Offcut equals the stock length (2106 + 1094 mm for the test project).
- **Part naming (`src/model/cutting.cpp`).** When several different board sizes share a generic
  role such as `Group`, `cutItemsFromParts` appends the section to the name (`Group 700 × 40 ×
  40`), while uniquely named parts are unchanged.
- **Tests and docs.** `cutting_test` adds the 150 × 51 mixed-width lane case (lane placement,
  kerf gap, offcut, no overlap) and duplicate generic-group naming. The Linear stock section of
  `docs/USER_GUIDE.md` describes lane selection, lane kerf, per-lane dimensions and the header
  used length. Re-rendered `projects/linear_layout_test.wb` offscreen to check the corrected
  layout. Full `ctest` run: 14/14 passed.
- **Still open:** pending review with sessions 580–583.

## Session 583 — Diagnose the linear_layout_test linear stock layout

- **Project read (`projects/linear_layout_test.wb`).** Seven untagged box groups are recognised
  as boards and grouped into three parts, all named `Group` because the digit suffix is
  stripped: 700 × 40 × 40 (×3), 400 × 70 × 40 (×2) and 600 × 80 × 40 (×2). The project's saved
  stock option is one 3200 × 150 × 51 board on hand. The plan places all seven pieces on that
  one board (4100 mm of cuts across parallel lanes, 61.4 % waste by volume).
- **Why it looks off.**
  - Lane selection: the 600 × 80 pieces open an 80 mm-wide lane; the first 700 × 40 piece is
    then placed into that wider lane because there is length left, leaving 40 mm of width
    unused for 700 mm. The other two 700 × 40 pieces open a 40 mm lane. Identical pieces are
    split between rows. All three 700 × 40 pieces would fit the 40 mm lane (2106 mm with kerf),
    leaving the 80 mm lane for the 80/70 pieces (2010 mm), still on one board.
  - Kerf across lanes: the first free-section split on a new board reserves the piece width
    without a kerf, so the 40 mm lane starts at 80 mm instead of 83.2 mm.
  - Drawing: each piece's height follows its own width and its vertical position its width
    offset, so pieces in one lane have different heights (80/70/40 mm) with white gaps; the
    40 mm piece inside the 80 mm lane and the same pieces in the 40 mm lane look unrelated.
  - Dimensions: every lane draws its piece dimensions on one line under the board, so labels
    and ticks overlap.
  - Header: `Used 4100 mm · Offcut 487 mm` adds all lanes' piece lengths (4100) while the
    offcut comes from the longest lane end (2713 mm), so the two exceed the 3200 mm board.
  - End-on profile: piece footprints are drawn instead of lanes and overlap in the 38 px
    preview, reading as a small coloured jumble.
- **State.** Diagnosis only; no code changed and the layout is not fixed yet.

## Session 582 — Automatic stock names from the section

- **Automatic names (`src/ui/StockLayoutWindow.{h,cpp}`).** The Name cell of a stock option
  row now follows the Width and Thickness cells while the name has not been typed by the user:
  a section matching a lumber preset (1×2 through 4×4, either orientation, allowing for unit
  rounding) takes that preset's name, and any other section takes a custom label with its
  dimensions in the project unit (`Custom 45 × 38`). An incomplete or zero section shows
  `Custom`. Changing the project unit refreshes automatic custom names. Each row remembers
  whether its name is automatic (`autoName` in the project's saved options).
- **Manual names stay.** Editing the Name cell marks that row as user-named, so later Width or
  Thickness edits do not replace it; automatic names still update after a reopen when their
  rows are restored as automatic. Programmatic helpers (`setStockSection`, `setStockName`,
  `setUnit`) follow the same rule.
- **Spanish and guide.** Added `Custom` and `Custom %1 × %2` entries and updated the options
  table tooltip; `docs/USER_GUIDE.md` describes the automatic names and manual override.
- **Verified.** Build clean; `ctest --output-on-failure` 14/14 passed, including new `ui_test`
  checks for preset naming, turned sections, custom labels, unit changes, save/restore and
  keeping typed names.
- **Still open:** pending review with sessions 580–581.

## Session 581 — Per-project linear stock options and exact-section planning

- **Per-project stock options (`src/ui/StockLayoutWindow.{h,cpp}`, `src/ui/LayoutWindow.{h,cpp}`,
  `src/ui/MainWindow.cpp`).** Stock options are now stored in QSettings under a key derived from
  the project's path, not in one global list. An untitled project starts from the default 2×2
  stock and is not stored; each project loads and saves its own list. `setProjectPath` is called
  when the layout window opens and whenever a project is opened, created, cleared, recovered or
  saved as; `adoptProjectPath` keeps the current options across Save As. The old global
  single-stock preference keys are no longer read or written; the kerf remains a shared setting.
  Stock from one project never appears in another.
- **Empty stock list.** `Remove stock` can now delete the last row, leaving an empty list. With
  no stock options the plan draws a prompt ("Add a stock option to see the cuts.") and the
  summary asks for a stock option; `Add stock` starts a default 2×2, 3200 mm row. An explicitly
  emptied list is remembered for its project. Exporting an empty option list reports that a
  stock option with a positive length is needed.
- **Planner section families (`src/model/cutting.cpp`).** A piece with a cross-section now
  stays within the stock options whose cross-section fits it most tightly (least spare area),
  instead of jumping into an already-open wider board. Pieces without a section remain free to
  use any fitting stock. `40 × 40` pieces therefore use `3200 × 40 × 40` stock while `70 × 40`
  pieces use `70 × 40` stock, matching how the stock is laid out. Narrower pieces in a lane
  start flush at the lane corner instead of being centred, so the drawing no longer shows waste
  on both sides.
- **Tests and docs.** `cutting_test` adds the reported 40×40 / 70×40 scenario with offcuts,
  flush offsets and board assignment. `ui_test` covers removing every stock option, starting
  again from empty, per-project settings isolation and the mixed-section project plan; the
  Linear stock section of `docs/USER_GUIDE.md` now describes the options table, per-project
  storage, different-section planning and the grouped board display. Spanish entries added for
  the empty-list messages. Verified with the full `ctest` run (14/14) and an offscreen grab of
  the reported project layout.
- **Still open:** pending review; the user will try it before further changes.

## Session 580 — Linear stock options editor and board display refinement

- **Options editor (`src/ui/StockLayoutWindow.{h,cpp}`).** The separate per-option form is gone
  (stock preset combo, length/section/on-hand fields, Custom handling and the hidden board
  picker); the "Stock options" table is now the single place to edit stock, with editable Name,
  Length, Width, Thickness and On hand cells and computed Used and To buy columns that update
  from the plan (To buy highlighted when positive; the table fits up to four rows). Kerf moved
  beside the plan summary. Add stock duplicates the selected row, or uses the 2×2 defaults when
  empty; Remove stock keeps one row. The programmatic setters edit the selected row, and the
  legacy single-stock settings keys still read and write.
- **Board display.** The stacked canvas groups boards by stock option, each group headed by the
  option's name, length, section and used/in-stock/to-buy counts. Every board header has two
  lines: "Board i of N" with its stock status, then the option/section with used length,
  offcut and yield % always visible. The clipped offcut label inside the hatch is removed, and
  the header is constrained to the board width so it no longer overlaps the section dimension
  and end profile.
- **Tests and docs.** `ui_test` covers inline option editing, the read-only computed columns,
  per-option usage, settings restore and the removed picker; Spanish entries added for the new
  strings. Verified: build clean; `ctest --output-on-failure` 14/14 passed; offscreen grabs of
  the single- and multi-option windows checked.
- **Still open:** **pending for review.** The user will try it before further changes.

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
