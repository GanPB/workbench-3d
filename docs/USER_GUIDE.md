# Workbench 3D User Guide

Workbench 3D is a desktop tool for sketching and editing planar 3D models. Draw a shape, push or
pull its faces, then assemble the parts.

Geometry is stored in metres. The project unit (bottom bar, millimetres by default) changes only
what you type and what you read, never the geometry. The chosen unit is remembered for the next
start.

**Quick start:** press **R** and draw a rectangle, then **P** and drag the face up to make a box.
**Space** selects, **M** moves, **E** erases. **Ctrl+G** groups faces.

## Starting

- The start window lists up to eight recent projects with a preview. Double-click a card to open
  it.
- **New project** asks for a name and folder and creates the `.wb` file. **Open project…** opens
  an existing `.wb` or SketchUp `.skp` file.
- Hover a card to show its check box. Check one or more cards, then **Remove from List** (keeps
  the files) or **Delete Files…**. **Select all** checks every card; **Esc** clears the checks.
- Close the start window to quit. Passing a `.wb` path on the command line
  (`./build/workbench model.wb`) opens that project directly.

To build and run from source:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./build/workbench
```

## Mouse and navigation

| Action | Input |
|---|---|
| Orbit | Middle-drag, or the Orbit button (Ctrl+Shift+O) then left-drag |
| Pan | Shift + middle-drag |
| Zoom | Mouse wheel, toward the geometry or ground under the cursor |
| Fine zoom | Shift + wheel (quarter steps) |
| Frame a face | Double-click it (View or Select tool) |
| Frame model | View -> Zoom Extents |
| Perspective / parallel | View menu |
| Position Camera | Camera button (Ctrl+Shift+C), then click a point |
| Look Around | Eye button (Ctrl+Shift+L), then drag |
| Walk | Walking button (Ctrl+Shift+W), then drag |
| X-ray on/off | Command bar glasses, Preferences -> Display, or Ctrl+Shift+X |
| Side panels | Ctrl+Shift+P (opens the last card again) |
| Preferences | Settings -> Preferences… or Ctrl+, |
| Context menu | Right-click an object or empty ground |
| Cancel tool action | Esc, or Cancel Current Tool in the context menu |
| Leave component edit | Esc (when nothing is in progress), or Finish Component Edit |

- Zoom keeps the point under the cursor fixed. The closest zoom shows about 5 mm of world height.
- **X-ray** draws faces as glass: edges and corners behind a solid stay visible and selectable.
  When X-ray is off, a front face hides what is behind it from the pointer.
- **Settings -> Sketchy Edges** and **Settings -> Sun and Shadows** are display styles only. They
  do not change geometry, picking or the file, and are remembered for the next start.
- **Settings -> Hide Rest of Model** shows only the component you are editing. It is a display
  cue only; leave component edit with Esc or Finish.
- **Preferences -> Camera -> Direction** can invert orbit, pan and zoom separately.
- On a touchpad, set **Camera -> Pointer** to **Touchpad**. The two-finger swipe does the chosen
  motion; Shift and Ctrl + swipe give the other two:

| Swipe does | Shift + swipe | Ctrl + swipe |
|---|---|---|
| Orbit | Pan | Zoom |
| Pan | Orbit | Zoom |
| Zoom | Orbit | Pan |

A whole wheel notch still zooms with Touchpad chosen, so a plugged-in mouse keeps its wheel. Tool
wheel shortcuts need a whole notch; on a touchpad the Joint tool uses **Alt** instead (see Joint).

### Camera modes

The camera buttons sit on the command bar and stay pressed while armed. Press the button again,
press Esc or right-click to leave. A camera mode puts no drawing tool in the palette; leaving it
restores the tool you had.

- **Position Camera** (Ctrl+Shift+C) moves the eye to the point you click, looking back at the old
  orbit centre. It lasts for one click. Points on or very close to the centre, or almost straight
  above or below it, are refused.
- **Look Around** (Ctrl+Shift+L) turns the view from the current eye position, keeping the eye and
  the distance to the centre. It stays armed for more drags.
- **Orbit** (Ctrl+Shift+O) does the same as middle-drag with the left button. It stays armed.
- **Walk** (Ctrl+Shift+W) walks the eye at the height it starts with above the surface. Drag up to
  go forward, down to go back, left or right to turn. **Ctrl** runs (about three times faster);
  **Shift** + up/down raises or lowers the eye and keeps that height; **Alt** ignores collision.
  Without Alt, walls or rises over about 35 cm, posts beside the 36 cm body, and beams under about
  15 cm above the eye stop the walk. It stays armed for more drags.

None of these moves is an undo step or changes the document, selection or active tool.

### Section plane

**View -> Section Plane -> From X / From Y / From Z** cuts the model open from that side. A
**Section:** slider appears at the left of the bottom bar; drag it to move the cut. **Off** puts
the model back. The plane is a view only: it is not saved, not an undo step, and picking still
uses the whole model. Opening another document turns it off.

### Scenes

**View -> Scenes** (or the Scenes card in the right rail) saves named camera views. Press **Add
scene** to store the current camera as `Scene 1`, `Scene 2`, and so on. Click a row to restore its
camera; double-click to rename; the row's × removes it. Adding, renaming and removing are
undoable. Restoring a scene moves only the camera. A scene stores the camera and which linked
placements are hidden; styles and section planes are not captured. Scenes are saved in the `.wb`
file.

## The command bar

The icon row under the menu bar holds Save, Save As, Undo, Redo, Zoom Extents, X-ray, Position
Camera, Look Around, Orbit, Walk, View, Joint, Board, Router and Paint. New and Open stay in the
File menu. Undo and Redo are grey when there is nothing to undo. A running camera mode or tool
stays pressed so the bar shows what has the canvas. The icons come from
[Lucide](https://lucide.dev) and are drawn by the program.

## Tools

The palette floats on the left of the canvas. Eight everyday tools are in the column; the down
arrow opens the remaining tools. Hover a tool to see its shortcut. **Joint** and **Paint** stay on
the command bar.

| Tool | Key | What it does |
|---|---:|---|
| Select | Space | Select faces, edges, vertices, points and labels; drag a box |
| Eraser | E | Remove an entity by click or by dragging over it |
| Line | L | Draw connected segments; a closed loop becomes a face |
| Rectangle | R | Draw a rectangle on the ground, a face or an opening |
| Circle | C | Draw a 24-segment polygonal circle |
| Arc | A | Draw a three-point arc: start, end, then the bulge |
| Polygon | G | Draw a six-sided polygon |
| Push/Pull | P | Extrude a planar face or move a connected face |
| Move | M | Move the selection |
| Rotate | Q | Turn the selection about a pivot and axis |
| Scale | S | Scale the selection about a pivot |
| Tape Measure | T | Measure and leave a guide line; Ctrl makes a dimension |
| Protractor | D | Read the angle between two edges and leave a guide |
| Joint | J | Cut a preset joint or a repeated dovetail or box joint |
| Board | K | Place a board in a stock size |
| Router | U | Cut a router-bit profile along a convex edge |
| Offset | F | Shrink or grow a face boundary in its plane |
| Fillet | I | Round a straight edge |
| Text | X | Place a screen-facing text label |
| Paint | B | Fill faces with the material picked in Materials |
| View | V | View-only mode: orbit, pan and zoom, no picking or editing |

**View** is the mode the program opens in. Orbit, pan and zoom work; clicking and dragging do not
pick or draw. Choose any other tool to edit.

Right-clicking empty canvas opens a quick row of tools (Select, Line, Rectangle, Circle,
Push/Pull, Move, Tape Measure, Eraser, plus Paste when the clipboard has something) above **Zoom
Extents**, **Reset View** and **Groups & Components…**. Right-clicking geometry keeps its own
menu. Right-clicking while a tool or camera mode runs cancels it.

### Extra controls while a tool is active

| Tool | Keys, gestures and typed input |
|---|---|
| Select | **Shift-click** adds or removes · box drag takes everything it touches · **Delete** removes · **M** moves · X-ray picks through faces |
| Move | **Alt** leaves a copy · **Shift** suspends board snaps for this drag · **Ctrl** allows going below the ground · **arrow keys** lock an axis (**Up** is blue) · type a distance · **Esc** cancels |
| Rotate | **Alt** leaves a rotated copy, then `*N` makes a polar array · type degrees · snaps to quarter turns near 90° steps |
| Scale | type a factor (`2`) or per-axis factors (`2,1,1`) · with a handle grabbed, type an absolute size (`900mm`) or a factor (`1.5x`) · drag the coloured box handles for one axis |
| Push/Pull | **Ctrl** builds a separate volume · type a distance (negative pushes in) · snaps to parallel face planes |
| Eraser | click, or hold and drag to erase everything the stroke crosses · no modifier keys |
| Line | **Shift** locks the direction · **arrow keys** lock an axis · type a length |
| Rectangle | click-drag or two clicks · type `width,depth`, or `width,depth,height` to make a box |
| Circle, Polygon | type a side count with `s` first (`12s`, 3 to 96), then the radius · click-drag from the centre or two clicks |
| Arc | drag from start to end, then click the bulge |
| Offset | type a distance (negative moves inward) |
| Fillet | type a radius · **Esc** abandons the edge |
| Tape Measure | **Ctrl** on the second point keeps the measurement as a dimension |
| Protractor | clicks only; no typed input |
| Joint | **[** **]** cycle presets · **M** arms Mate cut · **←** **→** turn the reference edge · **Shift+wheel** width (or socket count with Fit evenly) · **Ctrl+wheel** depth · touchpad: **Alt + swipe** width, **Alt + Ctrl + swipe** depth · type `width,depth` then **Enter** cuts |
| Board | **[** **]** cycle stock sizes · type a length |
| Router | **[** **]** cycle bits · **Tab** swaps the reference face · type a depth |
| Text | type the label and press **Enter** · **Esc** closes the box |
| Paint | click a swatch in Materials, then click faces or a component |

### Drawing tools: shapes, lines and points

Applies to Line, Rectangle, Circle, Arc and Polygon unless noted.

- A shape draws on the plane under the first click: ground, a face, or an opening. Pointing into
  an **opening** (deleted face, open box top) draws in the missing face's plane; draw across it to
  fill it.
- Tool shortcuts are scoped to the viewport, so letters typed in the Measurements box do not
  switch tools.
- **Arrow keys** lock the next point to an axis: **Right** = X (red), **Left** = Y (green),
  **Up** = Z (blue), **Down** = release. The lock stays until you press the key again, press Down
  or press Esc. It works in Line, Rectangle, Circle, Polygon, Arc, Move, Tape Measure and Text.
- **Shift** while drawing locks the current line direction; release Shift to steer again.
- A **circle or polygon** can be made by two clicks (centre, then rim) or by dragging from the
  centre. Type a side count as `12s` before drawing. Type a radius to set the size.
- A circle drawn around a smaller circle on the same plane makes a ring face. Delete the inner
  face (or select the inner circle edge and Delete) to merge the ring into one bigger face.
- A **rectangle** can be turned while drawing: point at another surface to take its direction while
  the first corner stays.
- Right after drawing a rectangle or circle, or after a Push/Pull, type a new size to resize it
  in place. Moving the mouse keeps that window open; clicking, Esc or another tool ends it.
- A **line** that ends part-way along an edge splits the edge at that point. A line started and
  then abandoned leaves a **point** behind; clicking the same spot twice also makes a point. Points
  can be snapped to, selected, moved and erased like other objects; moving or erasing a point
  leaves the mesh around it unchanged.
- Lines drawn from a face boundary along an axis extend across the face to the far edge (Line
  tool only), including across coplanar seams. A chain of lines touching a face boundary at both
  ends closes the enclosed part as a face.

### Eraser

- Click an entity to remove it, or hold and drag to erase everything the stroke crosses. All of
  one stroke is one undo step. It takes no modifier keys.
- Erasing the shared edge of two coplanar faces heals them into one face. Erasing a hard edge
  (for example a box corner) removes the faces it joins; draw the edge back with Line to restore
  them.
- A face removed on its own leaves its boundary as loose lines. A guide is erased before the face
  under it.
- A linked component placement is removed alone; the shared definition and other copies stay.

### Push/Pull

- Click-drag a face, or click once and type a distance. Negative pushes in. Ctrl builds a
  **separate volume** standing on the face; the choice latches when the face is picked and does
  not carry over to the next pull.
- The drag snaps to parallel face planes; pointing at a parallel face snaps to its plane.
- Pushing a face whose neighbours can follow stretches them. A split top rises as a **step**; a
  face pushed into a solid makes a **recess**; a ring face pulls up into a **collar**. A push
  past a solid's far side, or one that would bend or bury faces, is refused and the status line
  says why; the face stays grabbed so you can drag or type a new distance.
- Pushing a shape that touches the edge of a solid opens it out: flush along the edge is a
  **rabbet**, across the face is a **through dado**, half an end face is a **half-lap notch**.
- Right-click a full circular face inside a larger face and choose **Drill** to cut through the
  solid (one undo step). Right-click an open rim and choose **Fill Opening** to put the missing
  face back.
- A pull that lands exactly on another face, or on the edge of another part, joins with it as
  one surface. Pushing into a separate solid is refused unless it ends flush against its face.
- **Ctrl** on a face that could not otherwise be pushed (or on any face) builds the separate
  volume described above.
- While a push runs, panning or orbiting keeps the pull distance; type a distance at any time.

### Move, Copy, Paste and arrays

- Move drags the selection in the plane facing the camera through the base point. With nothing
  selected, the first click picks the entity. Clicking one face, edge or vertex of an ungrouped
  closed box-like solid picks the whole solid.
- **Ctrl** lets the move go below the ground. Without Ctrl the lowest point stops on the grid.
  The status bar reports the height before you click.
- **Shift** suspends board-to-board snaps for the current drag.
- **Alt** leaves a copy behind while the original stays. Alt works mid-drag too; the status line
  changes from Move to Copy. After placing an Alt copy (or right after an Alt-drag), type `*N`
  and press Enter (2 to 1000) to make a **linear array** from that first copy.
- **Ctrl+C / Ctrl+V** (or Copy and Paste in the context menu) copy faces, or a linked or nested
  placement, to an internal clipboard. Paste lands under the cursor on the ground, keeping the
  copy's height. Placing a copy near another object snaps it like a move.
- The selection never snaps to the geometry being moved. A vertex, midpoint, edge, face, point or
  guide on another object wins as the landing point.
- **Esc** cancels a move and puts everything back.

### Rotate and Scale

- **Rotate:** click a pivot, then a point whose direction from the pivot sets the angle. The pivot
  click chooses the axis: an edge turns about that edge, a face about its normal, empty space
  about the vertical axis. Angles snap to quarter turns within 4° of 90°, 180° or 270°; type
  degrees for an exact turn. **Alt** leaves a rotated copy; then type `*N` and Enter for a
  **polar array** of N copies evenly spaced around the pivot.
- **Scale:** click a pivot, a reference point, then a new point, or type a uniform factor (`2`) or
  per-axis factors (`2,1,1`). With a selection, six coloured box handles appear (red X, green Y,
  blue Z); drag one to scale only that axis, with the opposite side held still. While a handle is
  active, typing `900` or `900mm` sets an absolute size; `1.5x` is a factor.
- Rotate and Scale keep faces planar. A scale that would bend a face is refused with the reason
  in the Measurements box.

### Offset and Fillet

- **Offset:** click a face, move in or out, then click, or type a distance. Positive grows the
  boundary, negative shrinks it. All boundaries of a face with openings move together. A circle
  offsets into clean circles. A filled shape inside a face stays put while the outer boundary
  moves.
- **Fillet (I):** hover a straight edge between two faces, drag or type a radius, then click.
  Esc abandons the edge. Limits (too large a radius, curved, concave or opening edges, bending a
  neighbour) are refused with the reason in the status line. Two fillets at a corner share a
  face instead of blending.

### Tape Measure and Protractor

- **Tape Measure:** click two points; the distance shows live and the committed measurement
  leaves a guide line. Hold **Ctrl** on the second point to keep it as a **dimension**: move the
  cursor away to preview the dimension line and click to place it. Dimensions redraw in the
  current unit and are saved.
- A selected dimension shows three handles: drag the middle to move the line in or out; drag an
  end handle onto another point to re-measure to it. Esc abandons the drag.
- **Protractor:** click the corner, a point along the first edge, then a point along the second
  edge. It leaves a dashed angle guide and measures in the plane under the corner (or the
  ground). It takes no typed input and adds no mesh geometry.
- Guides are reference lines only. Select them and press Delete, or click with the Eraser, to
  remove them. Points along a guide snap (`On Guide`).

### Text

Click the anchor point, then click where the label should sit. The line between the clicks stays
as the label's leader. Clicking the same point twice (or typing in the Measurements box) puts the
label on the point with no leader. Type the label and press Enter, or Esc. Click a label or its
leader with Select and press Delete to remove it. Double-click a label, or choose Edit Label from
its menu, to rewrite it. Single-letter shortcuts stand down while the label box is open.

## Joint

Press **J** to cut a standard joint into a board. Hover a face: the nearest edge gives the
direction and open side, the cursor sets the position, and the footprint and depth preview before
anything changes. Click to cut; it is one undo step and the tool stays armed.

| Preset | Shape | Default |
|---|---|---|
| Rabbet | runs along the edge, flush with it | 12 mm wide, 12 mm deep |
| Groove | parallel to the edge, stopped 10 mm short of each end | 6 mm wide, 6 mm deep |
| Dado | crosses the face from that edge to the far side | 12 mm wide, 8 mm deep |
| Half lap | takes half the face from the edge, then cuts into the end | half the face wide, 25 mm deep |
| Dovetail | flared socket across the end face, narrow at the mouth | 12 mm mouth (16 mm inside), 25 mm deep |
| Mortise | stopped rectangular pocket where the pointer is | 12 mm cutter, 4 widths long, 25 mm deep |
| Tenon | centred tongue left on the face, matching the mortise | 12 mm cutter, 4 widths long, 25 mm long |

- **One joint family:** **[** and **]** cycle the seven presets. **←** and **→** turn the
  reference edge by one loop step while hovering a face. Each preset keeps its last width and
  depth. A half lap starts at **Half**; wheel below 1 mm returns to Half. A tenon must leave a
  shoulder all round, and a single dovetail is stopped, not through.
- **Sizes and position:** **Shift+wheel** changes width (socket count when Fit evenly is on, or
  finger and gap widths when off); **Ctrl+wheel** changes depth, in 1 mm steps. On a touchpad use
  **Alt + swipe** and **Alt + Ctrl + swipe** (Ctrl or Command on a Mac both count as Ctrl). Type
  `width,depth` then Enter to cut; one number changes the width only. Near the middle of a face
  the joint snaps to the face centre (within 5% of the smaller span, capped at 5 mm). Clear space
  to each edge is drawn beside the preview.
- **Joints card:** choosing Joint opens the Joints card with **One joint**, **Dovetails** and
  **Box joint** families. A repeated family sets socket count, widths, depth and (for dovetails)
  flare angle. **Fit evenly** spaces the sockets from the count and angle. Clicking a preset in
  the card also arms the tool. Closing a card does not change the active tool; choosing the tool
  again reopens it.
- **Mate cut:** after the first primary pattern, **Cut matching pins** (or **M**) unlocks. Press
  it to cut the matching fingers or gaps on a second board; the preview turns green. The mate
  finds the matching face (same size, same width axis) on a separate board, including a
  perpendicular board at a corner. A **Dovetails** corner mate cuts through the mating board's
  thickness; a **Box joint** corner mate stays stopped, so set the depth to that board's
  thickness. Set the primary dovetail depth to the mating board's thickness so the halves meet.
  Reopening a saved project recovers a primary pattern still waiting for its mate; a joint already cut on both boards stays locked.

## Board

Press **K** (or the command bar Board button) to place a quick board. A preview follows the
pointer on the ground or a face: the near end is centred on the snapped point, length along +X,
width across Y, thickness up +Z. Click to place, or type a length and press Enter. Each board is a
closed solid grouped under its stock name (for example `Board 2x4`), so one click selects the
whole board. Creating it is one undo step and the tool stays armed with the last size and length.

`[` and `]` cycle stock presets, or use the **Board stock** card that opens with the tool. Default
is 2x4 at 1.2 m.

| Preset | Thickness × width | Preset | Thickness × width | Preset | Thickness × width |
|---|---|---|---|---|---|
| 1x2 | 19 × 38 mm | 1x6 | 19 × 140 mm | 2x4 | 38 × 89 mm |
| 1x3 | 19 × 64 mm | 2x2 | 38 × 38 mm | 2x6 | 38 × 140 mm |
| 1x4 | 19 × 89 mm | 2x3 | 38 × 64 mm | 4x4 | 89 × 89 mm |

The **Sheet goods** buttons under the lumber presets place a plywood sheet
1220 × 2440 mm: **Plywood 12**, **Plywood 18** and **Plywood 25** (thickness in mm).
A sheet preset starts with its length at 2440 mm; choosing a lumber preset again
returns the length to the 1.2 m default.

Moving a board with **Move** offers board-to-board snaps. The board is recognised by its box
shape, its Add Board tag (kept after joints and router cuts), or as an ungrouped closed box-like
solid. **Shift** suspends the snaps for the drag; the setting is **Preferences -> Camera ->
Drawing -> Snap boards to other boards while moving**. **Ctrl** still goes below the ground and
**Alt** still leaves a copy.

| Snap | Result |
|---|---|
| End to end | Facing end meets the other board's end, centred. Matching joint cuts overlap by the recess depth |
| Face to face | Stacks on a top or bottom face, centred across the other board |
| Flush side | Side by side, touching along width, bottoms flush, length centres lined up |
| Joint seat | Both boards have matching complementary cuts; fingers fill the sockets |
| Corner joint | A board turned upright around the shared width axis seats at a right angle, ends flush, widths aligned. A fitted corner needs cuts that reach through and truly complement each other |

## Router

Press **U** (or the command bar Router button) to cut a profile along a straight convex edge.
Hover the edge to preview the profile sweep, then click to cut. The result is ordinary geometry and
one undo step.

- Bits: **Round-over**, **Chamfer**, **Rabbeting**, **Dovetail**, **Round nose**, **120
  V-groove**, **Cove**, **Straight**, **Roman ogee**, **Double Roman**, **Mortising**. **[** and
  **]** cycle them. The **Router bit** card opens with the tool and sets size, depth, angle and the
  bearing cue.
- **Tab**, or clicking the other face away from the edge, swaps the reference face. The base face
  is tinted as **Reference face**; with **Bearing face cue** on, the face across the edge is tinted
  as **Bearing face** for bearing bits (Round-over, Chamfer, Rabbeting, Roman ogee, Double Roman).
  Fence-guided bits (Dovetail, Round nose, 120 V-groove, Cove, Straight, Mortising) have no bearing
  face and disable the switch.
- **Inset** moves the cut in from the edge across the reference face; it applies to Round nose and
  120 V-groove (0 sits on the edge).
- Type a depth in the Measurements box. Adjacent edges can be routed in turn; each new cut trims
  the earlier strip and meets it at the corner. Some full twelve-edge sequences refuse a corner
  for Cove, Roman ogee, Double Roman and Mortising; the cut is refused without changing the model.
  Edges that are open, concave, coplanar, curved or too short, or bits that do not fit, are
  refused with the reason in the status line.

## Materials and finishes

Open **Materials** (right rail, or View -> Materials). Swatches are grouped as **Colors**,
**Wood** (Oak, Walnut, Pine, Mahogany), **Surfaces** (Plain, Brick, Concrete) and **Patterns**
(Checker, Stripes, Herringbone).

- Click a swatch to fill the selection in one undo step and arm **Paint (B)** with that material.
  Click faces to paint them. Clicking a component fills all its faces and all linked copies
  follow; inside component edit only the clicked face is filled.
- A colour and a texture replace each other. **Plain** clears both and returns the face to grey.
- Textures are drawn from the model's coordinates, not stored as images. Wood grain follows the
  solid's longest axis and shows end grain on faces cut across it.
- **Grain**: the scope row chooses **Object** (stored on the selected group or component) or
  **This face** (override on the selected faces). **Auto** lets the shape choose; **Along X**,
  **Along Y**, **Along Z** fix the direction. Both are saved. A diagonal direction from another
  tool shows as **Auto**.
- The face context menu still has **Wood Finish** and **Plain Finish** and the colour commands.
- Only one of Properties, Groups & Components and Materials is open at a time.

## Groups and components

- **Ctrl+G** makes a group, **Ctrl+Shift+G** ungroups. Clicking any member selects the whole
  group; Shift-click toggles it; Delete removes the whole group. Groups are flat named sets of
  faces in the same mesh, so push/pull can still cross a group boundary. Rename, select or remove
  groups and components in the **Groups & Components** panel (right rail or View menu). The
  panel's **Parts** switch shows the cut list: each row has the part name, finished size, quantity,
  material, grain direction and total length (length × quantity). A part that is not a box shows
  its bounding box and no total. **Export cut list…** writes that list as a CSV file
  (`Part, Quantity, Finished size, Material, Grain, Total length`, then a Total row).
- **Make Component…** asks for a name. A component row has a linked-copy button that adds another
  placement of the same definition: linked copies share faces, so editing the definition updates
  every copy, while each placement can be selected, moved, rotated, scaled, copied or removed on
  its own (**Alt** while moving leaves a linked copy; Copy/Paste also duplicates one).
- Placement rows have ✦ to explode the placement into independent geometry and ✕ to remove it.
  Right-click a linked placement for **Make Unique** (clones its own definition), Hide, and **Edit
  Component “name”**. Components can contain other components; nested placements are listed under
  their child definition and can be moved, edited or exploded individually.
- **Hide** on a linked placement hides it from view and picking; **View -> Unhide All** brings it
  back. Hiding and unhiding are undoable and saved with scenes.
- **Edit Component** frames the component, shows a tinted dotted frame and limits picking to its
  faces. Anything created while it is open joins it. **Esc** unwinds one layer at a time: first
  abandons a half-done tool action, then closes the component (or use Finish Component Edit).
  Component edit itself is not an undo step.

## Snapping and drawing aids

The status bar and cursor show the active inference with a coloured dot:

| Label | Meaning | Marker |
|---|---|---|
| Endpoint | Mesh or loose-line endpoint | Green |
| Midpoint | Centre of an edge or loose line | Blue |
| On Edge | Point along an edge | Red |
| Intersection | Line crosses an edge or a corner's axis exactly | Yellow |
| Parallel | Follows an existing edge's direction | Magenta |
| Perpendicular | Right angle to an existing edge | Magenta |
| On Guide | Point along a guide | Purple |
| On Axis | Aligned or locked to X, Y or Z | Axis colour |
| On Face | Face interior | Blue |
| Ground Plane | XY drawing plane fallback | Neutral |

- Snap tolerance is in screen pixels. Endpoint and midpoint snaps win over a point along the same
  edge. With Select, resting on an edge shows `On Edge` and its length.
- When nothing else is under the cursor, a point near the red, green or blue axis snaps to that
  axis. Axis-coloured lines are drawn in their axis colour.
- The first point of a tool stays marked with a green dot. The Line tool shows the live distance
  from its anchor.
- **Preferences -> Camera -> Drawing -> Round picked line lengths to whole millimetres** makes
  eyedropped lengths exact; typed lengths and snapped points are never rounded.
- **Preferences -> Camera -> Drawing -> Inch fractions** chooses how inch readouts are shown
  and how typed inch lengths round: Decimal (0.001 in), 1/2, 1/4, 1/8, 1/16 (default) or 1/32 in.
  Millimetres, centimetres and metres do not change.
- **Preferences -> Camera -> Drawing -> Snap line and board lengths to standard stock sizes**
  (off by default) rounds a dragged or typed line or board length of 300 mm or more up to the
  next standard lumber or sheet length, for example 1.0 m to 1.2 m. Shorter lengths stay as they
  are.
- **Preferences -> Display -> Reference lines** (off by default) shows dotted alignment lines
  through inferred midpoints and edge points, perpendicular to the edge. They are guides only.
- **Preferences -> Display** also has **Face highlight** (swaps the selected and hover colours) and
  a cursor centre dot for precise aiming. The cursor for drawing tools is a crosshair with an open
  centre; Eraser and Push/Pull show a badge.
- **Preferences -> Display -> Interface theme** picks Light, Dark or Follow the system, plus a
  palette (Classic, Graphite, Studio, Teal, Forest, Plum, Amber, Rose). **Bar translucency** sets
  how much shows through the command bar and side cards (0–100%, default 20%).
- **Preferences -> General -> Interface language** switches the interface between English and
  Spanish. It is applied at the next start. The document and model are the same in both.
- **Preferences -> Key bindings** rebinds any tool key. **Restore Defaults** brings back the
  shipped values.

## Measurements and units

Type in the Measurements box while a tool is running:

```text
20         20 mm by default
2m         two metres
3in        three inches
5 1/2"     five and a half inches
20,30      rectangle width and depth
40,20,100  rectangle width, depth and height (drawn as a box)
12s        side count for the next circle or polygon
*5         repeat the last copy or rotation as an array of 5
```

- Bare numbers use the project unit. Whole millimetres are the default: `20.5` is rejected in mm
  and mm readouts round to whole millimetres. Explicit suffixes work anywhere: `mm`, `cm`, `m`,
  `in`, `"`, `ft`, `'`.
- Inches accept fractions and mixed numbers: `1/2"`, `5-1/2 in`, `5 1/2"`. Typed inch lengths
  round to the chosen **Inch fractions** setting, and inch readouts show fractions such as
  `5 1/2 in`. Only input and readouts change; geometry stays in metres.
- Three numbers on a rectangle draw it as a box; a negative height builds the other side of the
  face. The box previews live and becomes geometry on Enter.
- **Esc** clears the Measurements box, drops the preview and returns to the canvas without
  changing the tool.
- Changing the unit in the bottom bar never moves geometry. All lengths the program prints use
  the project unit.
- The grid is a visual aid only: whole-millimetre cells normally, subdividing below about 20 mm.

## Cancelling

Escape unwinds one layer at a time. A half-finished tool action (anchor, corner, centre, move,
rotate, scale, tape start, text anchor) is abandoned first, leaving the tool and selection as they
were. The next Esc clears the selection, and inside a component it leaves the component.

## Files

- **File -> New / Open… / Save / Save As…** use the `.wb` text format. Title bar shows the file
  name and `*` while there are unsaved changes. New, Open and closing ask to save, discard or
  cancel first. A malformed file leaves the current document untouched. Undo history is not saved.
- Every save shows a small toast with the file name; **Auto-saved a recovery copy** appears for a
  background save. The auto-save toast can be turned off in Preferences.
- **Auto-save:** **Preferences -> General -> Saving** turns it on and sets the interval (1, 3, 5
  or 10 minutes; default 5). Recovery copies are separate `.wb` files in Workbench's recovery
  folder and never replace your project file. On the next start, if a snapshot is still there,
  Workbench offers **Restore** or **Discard**. Saving writes beside the old file and replaces it
  only when the whole file is written.
- **File -> Export…** writes binary STL, Wavefront OBJ or SketchUp `.skp`. STL and OBJ write
  surfaces as triangles in metres, Z-up; names without a suffix use the format chosen in the
  dialog. Drawn lines, guides, labels, dimensions, grain and finishes stay in Workbench. SketchUp
  export carries faces with holes, flat colours, groups, components and placements, softened
  edges, loose edges, bounded guides, points, dimensions, labels, scenes as pages, hidden
  placements and finish/grain attributes, converted to inches.
- **File -> Export 2D Outline…** writes the selected face, or selected coplanar faces of a flat
  part, as an SVG or DXF 2D outline in the project unit. Choose SVG or DXF in the dialog; a typed
  `.dxf` or `.svg` suffix also selects the format. Each outer loop and hole becomes one closed
  path, with coordinates starting at the outline's lower-left corner (0, 0), outer boundaries
  counter-clockwise and holes clockwise. SVG flips Y so the shape is upright and writes the
  physical width/height; DXF is R12 ASCII with `$INSUNITS` set to mm, cm, m or in. This is a
  plain vector dump of the face loops: it includes no kerf or tool-radius offset, tabs, toolpaths
  or G-code. Tilted or non-coplanar selected faces are refused; select one face or coplanar faces.
- **File -> Export Parts PDF…** writes a parts document for grouped or component geometry:
  - The window shows the project, pieces, unique parts and page count, a warning over 40 pages,
    and the units (mm, cm, m, in). Set **File name** (default `<project>_parts.pdf`), **Location**
    (with Browse…), check the file name and replace prompt, then Export.
  - Pages: general view with dimension lines and the parts list (each part shows its size,
    material, grain direction and total length, with the total board length below); exploded
    view with numbered badges matching the list (pieces are drawn see-through so all stay
    visible); one page per unique part with a render, TOP and SIDE views, and L, W, T dimensions.
  - A progress window shows the current step; **Cancel** stops the export and removes the
    part-written file. A model with no grouped parts shows a message instead. The PDF text is
    English only.
- **File -> Layouts…** opens one non-modal window with two tabs: **Sheet layout** and
  **Linear stock**. Both tabs share the project, the active unit, the theme and the default
  export name; viewing either tab never changes the model.
  - **Sheet layout** lays pieces out on a sheet, drawn to scale. Set the sheet **Width**,
    **Length**, **Thickness** and **Kerf** (default 1220 × 2440 × 18 mm, kerf 3.2 mm, in the
    project unit); **Thickness** and **Kerf** are lists of common sizes (realistic kerfs from
    1.2 mm to 4.4 mm) and you can type another value, including a decimal millimetre such as
    2.3 mm. Type pieces in the table (**Name**, **Length**, **Width**, **Qty**) with **Add
    piece** and **Remove**, or press **From project** to add the project's board parts with
    their quantities. Existing pieces stay in the list; a project part that is already listed
    is not added twice, and its row takes the project's current quantity. Each piece row has
    its own colour, used as a soft tint on the row and for the pieces in both views. The
    drawing shows the sheet, the placed pieces with their names, the waste, the width above
    the top edge and the length along the right side; the line below gives the sheets needed,
    waste percent and reusable offcut area, and lists pieces that fit no sheet in a highlighted
    **Not fitting** warning box. The planner compares several piece orders and placement rules,
    choosing the plan with the fewest sheets and the greatest total area in each sheet's largest
    rectangular offcut. Pieces may sit flush with sheet edges; kerf is kept between pieces, and
    short pieces fill gaps beside taller ones. When more than one sheet is needed a
    **Sheet** picker shows one sheet at a time. **Add to editor** adds the selected piece rows
    (quantity of copies each) to the model as named boards, placed clear of the existing
    geometry, in one undo step, and the view zooms to show them at once. **Export report…**
    writes the current piece list, sheet size and kerf to a CSV sheet report. **Export PDF…**
    writes one PDF page per drawn sheet, with the same layout, sheet size, kerf and a list of
    pieces that do not fit. The **2D** and **3D** buttons switch the drawing: 2D shows the
    sheet flat to scale, 3D shows the chosen sheet as a thin board with the pieces as flat
    boxes (thickness from the **Thickness** field). In 3D, drag to orbit, use the wheel to
    zoom, and double-click to go back to the default three-quarter view.
  - **Linear stock** plans cuts along long stock, such as a 2×2 board of 3.2 m. The
    **Stock options** table lists the stock you have. **Add stock** opens a window where you
    choose a lumber preset (1×2 through 4×4) or **Custom…**, then set **Name** (leave it blank
    for the automatic label), **Length** and **On hand**; choosing Custom also unlocks
    **Width** and **Thickness** for the nominal section you type. A preset fills and locks its
    Width and Thickness, and preset rows are read-only in the table: remove one and add it
    again to change its values. Custom rows can be edited in place by double-clicking
    **Name**, **Length**, **Width**, **Thickness** or **On hand**. A custom row's automatic
    name follows its dimensions (`Custom 45 × 70`), and a name you type is kept when the
    dimensions change. The **Used** and **To buy** columns are read-only and show how the
    current plan spends each stock; **To buy** is highlighted when that stock is short.
    **Add stock** starts its window from the selected stock, or from the default 2×2,
    3200 mm stock with one on hand when the list is empty. **Remove stock** deletes the
    selected row, so the list can be emptied completely and started again. Options belong to
    the open project: an untitled project starts from the default 2×2 stock, another project
    keeps its own options, and stock from a previous project never appears. The **Cut**
    picker beside the plan summary chooses the guillotine strategy: **Free blocks**
    (default) crosscuts whole-width blanks first and then rips their strips, while **Long
    strips** rips full-length strips first and crosscuts pieces from them. The **Kerf** field
    beside the plan summary applies to every board. Type pieces into the table (**Name**,
    **Length**, **Width**, **Thickness**, **Qty**) with **Add piece** and **Remove**; **Add
    piece** starts a piece with the selected stock's nominal width and thickness. Editing a
    custom stock row changes only that row and the fit calculation; it never changes existing
    piece rows. Press **From project** to add the
    project's board parts with their quantities and cross-sections (existing pieces stay and a
    matching row takes the project's current quantity and section). A piece with a section
    wider or thicker than every stock (after allowing a 90-degree turn) does not fit and is
    listed in the highlighted **Not fitting** box along with pieces longer than every stock; a
    2×2 stock therefore rejects a 100 mm-wide board part that a 2×6 stock accepts.
    The drawing stacks every board to scale, grouped under a heading for its stock option with
    the board count, how many are on hand and how many must be bought. Each board header gives
    its stock option, section and status, then its used length, offcut and yield percent.
    Pieces are labelled with their name and drawn as their real length-by-width rectangles in
    the row's colour; unused material is hatched. The planner lays each board out with straight
    guillotine cuts: crosscut a length from the full board first, then rip its strips across
    the width, and split thickness layers when a thick board yields thinner pieces. That puts
    short repeated pieces side by side across one blank instead of only in one long strip, so
    the recommended cuts stay practical at the table saw. Pieces at the same thickness start
    share a layer; each layer is drawn as its own strip under a **Layer** label. Size
    indicators show each piece's length in rows below its layer, the overall stock length at
    the bottom, and the nominal section on the right with an end-on view of the footprints.
    The board header's used length is the furthest cut consumed along the board, so used
    length plus offcut equals the stock length. A piece with a cross-section prefers the
    tightest-fitting stock option, so 40 × 40 pieces use 40 × 40 stock instead of filling a
    70 × 40 board that is already open; once those boards are used up, a compatible offcut on
    a wider board and then another fitting option on hand are used before recommending a
    purchase. Pieces sit at the stock corner and the kerf is kept
    between pieces and cut blocks; on-hand stock is used before boards are bought, and each
    board is filled tightly so spare boards keep the longest usable offcut. The line below gives the boards needed, how many are in stock, how many must be
    bought and the waste percent. Boards beyond an option's **On hand** count are marked
    **Need to buy**, and a warning names each extra board with the pieces assigned to it (for
    example `Need another 2×2 · 3200 mm — board 2: 1 × 280 mm (Stretcher)`).
    **Export report…** writes the stock options, boards, placements, purchases and kerf as a
    CSV cutting report; **Export PDF…** writes a cut-list page, a summary page and one PDF
    page per board, with the same cuts, offcut, section and list of pieces that do not fit.
- **File -> Export Sheet Report…** writes a sheet-goods nesting report as CSV for the project's
  board parts. To export the pieces typed in Sheet Layout, use **Export report…** in that
  window instead. The window takes the sheet width, sheet length and kerf (default 1220 × 2440 mm,
  3.2 mm kerf); the kerf list is the same as Sheet Layout, and you can type a decimal
  millimetre such as 2.3 mm or 0 mm. It shows the sheets needed, waste and parts that do not
  fit before the export.
  The CSV lists the sheet size, kerf, sheets, waste, then one row per placed piece (sheet,
  part, X, Y, length, width, rotated) and a **Not fitting** table for parts larger than a sheet.
  A model with no board parts shows a message instead. The report does not change the model.
- **SketchUp `.skp` import:** File -> Open accepts `.skp` and converts inches to metres into an
  unsaved Workbench document. It brings faces, holes, flat material colours, soft/smooth edges,
  transforms, groups, component definitions, nested placements, saved scenes, loose edges, guides,
  points, dimensions and labels. Repeated instances become linked placements; a textured face gets
  its average colour as a flat fallback. SketchUp's up vector is ignored. Texture images and UVs,
  back-face materials, tags, layers, styles, section planes, unbounded construction lines and
  dotted-guide styling are not imported. A malformed file is refused without changing the current
  document.
- A `.wb` file opens by double-click where the system associates the type with Workbench 3D.

## Help

- **Help -> Tool Guide… (F1)** opens a searchable window with a card for each tool (including the
  camera modes) showing a short animation and how to use it, with the tool's current shortcut.
- **Help -> About Workbench 3D** shows the version and the repository address,
  <https://github.com/GanPB/workbench-3d>.
- The bottom bar's right edge shows the redraw rate in **FPS** while the view repaints, and
  `— FPS` when idle.

## Current limits

- Shapes draw on the plane they start on; a rectangle can turn to another surface while drawing.
  A shape inside a face makes an opening; one crossing a boundary is cut into the face or kept as
  an open overhang joined along the edge. Pushing a face beside such an overhang is refused.
- Rotate turns about an edge, face normal or the vertical axis, with quarter-turn snapping. Scale
  uses one pivot for uniform scale, coloured handles for one axis at a time, and typed per-axis
  factors on the world axes.
- Offset works on one face at a time with straight miters. Openings filled by another face are not
  offset.
- Groups are flat and have no nesting. Grouped geometry is not isolated from neighbours during
  push/pull.
- Faces can have several openings; erasing an edge between a ring and an exact fill dissolves the
  opening. Fillet, coplanar merging and cuts through an opening are refused rather than guessed.
- Two fillets meeting at a corner share a face; the second must fit within the first's arc
  segments.
- STL and OBJ export surfaces only and cannot be imported back. SketchUp import/export limits are
  listed under Files.
- SVG and DXF outline export writes the selected face loops only; it is not a CAM toolpath and
  does not apply kerf or tool-radius compensation.
- There is no parametric history, material library or web stack.
