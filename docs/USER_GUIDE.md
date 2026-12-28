# Workbench 3D User Guide

Workbench 3D is a native desktop tool for sketching and editing planar 3D models. Draw a shape,
refine its faces, then build volume with Push/Pull:

```
Draw -> Split -> Push/Pull -> Assemble
```

Geometry is stored in metres. The project unit controls typed values and readouts; new documents
default to millimetres, and the unit chosen in the bottom bar is remembered for the next start.
Changing it never moves geometry, it only changes the numbers you type and read.

## Starting the application

### Build and launch

Build and launch from the repository root:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./build/workbench
```

The application requires a display server and an OpenGL 3.3-capable context. Automated render
checks use a separate offscreen harness.

### The start window

Launching Workbench 3D opens a start window before the model canvas. It lists up to eight **recent
projects**, newest first, each as a card with a preview of the model inside it and the folder and
date it was last changed. Double-click a card to open that project.

- **New project** asks for a name and a folder, checks that the name is not already taken
there, and creates the `.wb` file before opening it. The name becomes the file name; a missing
`.wb` suffix is added and characters a file name cannot contain become dashes.
- **Open project...** picks an existing `.wb` file.
- Each recent card has a check box in the top-left corner of its preview, shown when you hover the
card like the delete control. Check one or more cards to show the bulk options beneath **Open
project...**: use **Select all** to check every card, then **Remove from List** (keeps the files on
disk) or **Delete Files...** (removes them from disk). Both ask for confirmation first. A checked
card keeps its box visible with a tick and a lightly veiled preview, not a blue fill. While any
card is checked, clicking a card toggles its check; pressing Escape clears the checks.
Double-clicking a card opens it when nothing is checked.
- Closing the start window quits Workbench 3D.

A project that has never been saved from this version has no preview yet; Workbench 3D draws one from
its geometry when the start window opens. If the file is damaged, or has nothing drawn in it, the
card shows a plain cube placeholder instead. The list forgets projects whose files have been moved
or deleted. Cards are large and stay one or two to a row (three on a very wide window), and the
window sizes itself to the rows it holds, so a short history does not leave the lower half empty.

Passing a `.wb` file on the command line (`./build/workbench path/to/model.wb`) skips the start
window and opens that project directly.

## Navigation

| Action | Input |
|---|---|
| Orbit | Drag with the middle mouse button |
| Pan | Shift + middle-drag |
| Zoom | Mouse wheel; zooms toward the face or ground under the cursor |
| Fine zoom | Shift + wheel (quarter steps, for millimetre work) |
| Frame a face | Double-click it (View or Select tool) |
| Perspective/parallel | View menu |
| Position Camera | Command bar's camera button (Ctrl+Shift+C), then click a point |
| Look Around | Command bar's eye button (Ctrl+Shift+L), then drag; stays armed between drags until Esc, right-click or another tool |
| Orbit tool | Command bar's orbit button (Ctrl+Shift+O), then left-drag; stays armed until Esc, right-click or another tool (for mice without a usable middle button) |
| Walk | Command bar's walking button (Ctrl+Shift+W), then drag; Ctrl runs, Shift changes height, Alt ignores collision |
| Frame model | View -> Zoom Extents |
| X-ray on/off | Command bar's glasses button, Preferences -> Display, or Ctrl+Shift+X |
| Show or hide the side panels | Ctrl+Shift+P; pressing it again reopens the card that was open |
| Preferences (camera speed, display) | Settings -> Preferences..., or Ctrl+, |
| Context menu | Right-click an object or empty ground |
| Cancel the current tool action | Esc, or choose Cancel Current Tool from the context menu |
| Leave a component being edited | Esc (once nothing is in progress), or Finish Component Edit |

X-ray draws faces as glass, so the edges and corners on the far side of a solid show through it,
and the grid and axes stay visible behind the model. While it is off, a face hides the geometry
behind it for the pointer as well: clicking a cube's front selects the face, never an edge or
corner of the back that happens to project under the cursor. Turning X-ray on lets the pointer reach
what is drawn through the surfaces, so the far edges and corners become selectable and erasable.

**Settings -> Sketchy Edges** draws every edge as two slightly hand-wobbled strokes instead of
a straight line; **Settings -> Sun and Shadows** shades the model from a directional sun and casts
its shadows across faces. Both are display styles only — they never change geometry, picking or
the saved document — and both are remembered for the next session.

**Settings -> Hide Rest of Model** keeps only the open component on screen while you edit it: its
own faces and edges stay, while outer geometry, other components, linked copies, loose edges and
guides are hidden. Clicking empty space cannot reach the hidden geometry, so the edit stays open
until you press Escape (or Finish). It is a display cue only — the model, visibility and undo
history are unchanged — and it is remembered for the next session.

**Preferences -> Camera -> Direction** can invert orbit, pan and zoom independently. Each switch
only reverses the sense of its gesture; the speed set above it is unchanged. All three are off by
default, so the view behaves as it always has.

### Position Camera, Look Around and Walk

The three navigation buttons sit together on the command bar and show a pressed state while their
mode is armed; pressing the same button again puts the mode away. While a camera mode is armed the
tool palette shows no drawing tool selected and the permanent status readout names the mode, so it
is clear that the next drag walks or turns rather than drawing. Leaving the mode restores the tool
that was selected. The tools themselves are untouched: the active drawing tool is still the one
that resumes when the mode ends. **Position Camera** is one-shot: it lasts for the click it was
chosen for, then the drawing tool is ready again. **Look Around**, **Orbit** and **Walk** stay
armed between drags so they can be used for a whole tour or series of turns. None of
them changes the document, the selection or the active tool, and none is an undo step, because a
camera move never is. Escape or a right-click leaves any of them without moving the camera.

**Position Camera** (the camera button, Ctrl+Shift+C) turns the next click into a camera placement.
The eye moves to the point under the cursor — a corner, midpoint, edge, face or the ground, with the
usual snap marker — and the orbit centre stays where it was, so the view stands there looking back
at the same place. A point on or within a few millimetres of that centre cannot be stood on, and
neither can a point almost straight above or below it, where the turntable could not keep the eye on
the point; the status line asks for another point instead.

**Look Around** (the eye button, Ctrl+Shift+L) turns the view from where the eye already is: the eye
stays fixed and the direction swings, while the distance to the orbit centre — and with it the view
height — is unchanged. The drag uses the same rate as orbit and follows the **Camera -> Direction**
inversion setting. Releasing the button leaves the mode armed for the next drag; press the button
again, press Escape or right-click to leave it. This is the tool for looking around from a placed
camera; it does not move the camera through the model.

**Walk** (the walking button, Ctrl+Shift+W) moves the eye through the model at the height it starts
with above the surface under it. Drag up to walk forward, down to walk back, and left or right to
turn; the eye follows a shallow step or a slope up and down as it goes. **Ctrl** runs, covering about
three times the distance for the same drag; **Shift** with an up/down drag raises or lowers the eye
and keeps that new height for later steps; **Alt** ignores collision, so the walk can pass through a
wall. Without Alt, walls and rises taller than about 35 cm stop the walk rather than being crossed.
The walker has a body about 36 cm wide, so a thin post beside the path stops it even when the centre
line would pass, and a beam less than about 15 cm above the eye stops it as well. Orbiting or
zooming while Walk is armed moves the eye; the next step keeps the height the eye has there instead
of returning to the one Walk started with. The mode stays armed after the button comes up: press
once and drag as many times as needed. Escape, clicking the button again, or choosing another tool
leaves it.

### Section plane

**View -> Section Plane** cuts the model open: choose **From X**, **From Y** or **From Z** and the half
of the model on that side is not drawn, so the inside of a solid shows. A **Section:** slider appears
at the left of the bottom bar, spanning the model on that axis; drag it to move the cut through the
model, and the length beside it reads the plane's position in the project unit. **Off** puts the
model back exactly as it was.

The plane is a way of looking, not part of the model: it is not saved with the document, it is not
an undo step, and picking still uses the whole model, including the half that is not drawn. The grid
and the tape-measure guides stay visible, since they are reference, and the tool previews are drawn
as usual. Opening or starting another document turns the plane off, because its position belonged to
the old model.

### Scenes

**View -> Scenes** (or the Scenes card on the right rail) saves named camera views with the
document. Open the card, set up the view you want, and press **Add scene**: the current camera —
orbit, target, zoom and perspective/parallel projection — is stored as `Scene 1`, `Scene 2`, and
so on. Click a scene row to put the camera back exactly where it was; double-click a row to
rename it, and use the row's × to remove it. Adding, renaming and removing scenes are undoable;
restoring a scene only moves the camera, so it is not an undo step and does not mark the document
modified. Scenes are saved in the `.wb` file (format version 19) and travel with the document.
This first version of scenes stores the camera only: hidden geometry, styles and section planes
are not captured.

Zoom pivots on the geometry under the cursor. With the pointer over a face, that face grows in
place and the camera stops before reaching it, so the view does not pass through the object being
inspected. In empty space the pivot is the ground plane. Over the canvas the cursor also drives the
snap marker, so the same point you see highlighted is the point the view closes in on.

The closest zoom keeps roughly 5 mm of world height visible. This is intentional: at that scale a
1 mm edit is large and precise on screen, while the camera still has enough depth and picking range
to draw and push/pull thin geometry reliably. Shift + wheel remains useful for approaching that
limit in smaller steps.

How fast the view moves is adjustable in **Settings -> Preferences** (Ctrl+,), which is split into
four pages: **General**, **Camera**, **Display** and **Key bindings**. Each camera control names the gesture it
govers: **Orbit (middle-drag)** is given in degrees of turn per pixel of drag, and **Pan (Shift +
middle-drag)** and **Zoom (wheel)** are multipliers on their natural behaviour, so the Shift +
middle-drag pan is tuned with the same Pan setting. The **Key bindings** tab lists every tool with
the key that selects it; click a key and press a new one to rebind the tool, or clear it to leave
that tool to the bar. Everything is saved for the next session; Restore Defaults in the dialog
brings back the shipped values, including the original keys. The defaults are calm, about a quarter of a degree per pixel, and the mouse distance is
measured in screen pixels, so an orbit turns at the same rate on a scaled display as on an ordinary
one.

On a laptop with no middle button, **Camera -> Pointer** can be set to **Touchpad**, which reveals
the **Two-finger swipe mapped to** choice: **Orbit** (the default), **Pan** or **Zoom**. This row is
hidden while **Mouse (wheel)** is chosen. The choice is the rule: a mouse always zooms, including a
wheel whose driver reports fine deltas or only pixels instead of whole notches, while a touchpad's
scroll is the gesture above. A whole wheel notch still zooms under Touchpad, so a laptop with a
mouse plugged in keeps its wheel.

Shift and Ctrl + swipe take the other two motions, so all three stay one gesture apart:

| Swipe does | Shift + swipe | Ctrl + swipe |
|---|---|---|
| Orbit | Pan | Zoom |
| Pan | Orbit | Zoom |
| Zoom | Orbit | Pan |

The Shift and Ctrl wheel shortcuts of a tool need a whole wheel notch. A touchpad's Shift + swipe
still pans the view while the pointer rests over a board or a joint preview; it is never taken as
a joint width change. On a touchpad the Joint tool takes **Alt** (**Option**) instead: over a joint
face, **Alt + swipe** changes the width or the socket count and **Alt + Ctrl + swipe** the depth, in
the same 1 mm steps as the wheel. On a Mac, the Control key or the Command key both count as Ctrl
for this shortcut. While the Joint tool hovers a face on a touchpad, the status bar names the
gesture.

**General -> Interface language** switches the program's own words between English and Spanish: menus,
panels, dialogs, the measurements box and the drawing tools' hints in the status bar. The language is
saved with the other settings and applied the next time Workbench 3D starts, because each of those
widgets is worded once, when it is built; the dialog says so instead of pretending to switch live.
Only the interface is translated — the document, its geometry and the project files are the same in
either language, and a project can be opened, drawn and saved in both.

**Display -> Interface -> Bar translucency** sets how much of what lies behind the command bar and
the side cards shows through them, as a percentage. At 0 they are solid; the shipped value is 20%,
which lets a little of what is underneath show without the icons losing contrast. The bar sits on
the window's own background, so the effect there is slight; the cards float over the drawing, where
the grid is what comes through.

**Display -> Interface -> Interface theme** picks the brightness: **Light**, **Dark**, or **Follow
the system** to use the operating system's own light or dark setting. The **Palette** list beside
it picks the colours: **Classic**, **Graphite**, **Studio**, **Teal**, **Forest**, **Plum**,
**Amber** or **Rose**. Every palette works with every brightness, including Follow the system. It
covers the window, the menus and the bar, the panels and the dialogs; the drawing keeps its own
backdrop, grid and model colours, so a dark interface does not change what the model looks like.
Unlike the interface language, a theme is applied as soon as it is chosen, and a window that
follows the system changes with the system while it is open.

### Hiding placements

Right-click a linked placement and choose **Hide** to remove it from the view without deleting
it. Hidden placements are not drawn or picked. **View -> Unhide All** (also in the viewport
context menu) brings them all back. Hiding and unhiding are undoable, and a scene saved while
placements are hidden restores that visibility when you click it.

## The command bar

Directly under the menu bar sits a row of icons for the commands used most often: Save and Save
As, then Undo and Redo, then Zoom Extents and X-ray, then Position Camera, Look Around, Orbit,
Walk and View, and finally Joint, Board, Router and Paint. New and Open are left to the File menu. The icons are from
[Lucide](https://lucide.dev) and are drawn by the program itself, so there are no image files to go
missing. Commands that also have a menu entry carry the same action, shortcut, tooltip and enabled
state there; the camera and Joint/Board/Router/Paint entries live only on the bar. Undo and Redo are greyed out
until there is something to undo. A camera mode, Joint, Board, Router or Paint stays pressed while it is running,
with the same selected shade and accent ring the floating palette uses, so the bar always shows what
has the canvas.

## Tools

The tools live on a rounded panel that floats over the canvas on the left, centred vertically. Eight
everyday tools stay in the column, followed by a slot that shows the active tool when it is outside
that set. The down arrow opens a neighboring panel with the remaining tools, each shown with an icon
and name; the list scrolls when the window is short. Joint and Paint stay on the command bar. Hover a
tool to see its shortcut. The following shortcuts also select tools:

| Tool | Shortcut | Use |
|---|---:|---|
| Select | Space | Select faces, edges, vertices, or points; drag a box for faces |
| Eraser | E | Remove a face, an edge, a drawn line, a point, or a label |
| Line | L | Draw connected segments; a closed loop becomes a face |
| Rectangle | R | Draw a rectangle on the ground, a face, or an opening |
| Circle | C | Draw a 24-segment polygonal circle |
| Arc | A | Draw a three-point arc: start, end, then the bulge |
| Polygon | G | Draw a six-sided polygon |
| Push/Pull | P | Extrude a planar face or move a connected face |
| Move | M | Move selected faces, edges, vertices, or points |
| Rotate | Q | Turn the selection around the vertical axis through a pivot |
| Scale | S | Scale the selection uniformly about a pivot |
| Tape Measure | T | Measure between two points and leave a guide line; Ctrl on the second point keeps the measurement as a dimension |
| Protractor | D | Read the angle between two edges |
| Joint | J | Cut a preset rabbet, groove, through dado or half-lap notch |
| Board | K | Place a quick board in a standard stock size and length |
| Router | U | Cut a round-over, chamfer or rabbet profile along a convex edge |
| Offset | F | Shrink or grow a face's boundary, keeping the plane covered |
| Fillet | I | Round an edge with a radius between the two faces it joins |
| Text | X | Place a screen-facing text label |
| Paint | B | Fill faces with the material chosen in the Materials panel |

**View** (V) is on the command bar beside the camera modes and has a hand icon. It is the view-only
mode the program opens in: clicking, hovering and dragging a box do not select, draw or pick
geometry, while orbit, pan, zoom and the view commands keep working. Choose any other tool to start
editing, and press the View button or V to return to it. The cursor is the ordinary arrow in View
and Select.

Right-clicking an empty part of the canvas opens a row of the main tools as icons — Select, Line,
Rectangle, Circle, Push/Pull, Move, Tape Measure and Eraser — plus Paste when the clipboard holds a
copy. The row sits above the commands the menu has always offered there: **Zoom Extents**, **Reset
View** and **Groups & Components…**. Clicking a tool arms it exactly as its palette button would.
Right-clicking geometry keeps the menu for what is under the pointer, and right-clicking while a
tool or a camera mode is running still only cancels it.

Most tools use the same interaction pattern: click points, watch the preview, type a measurement
if needed, then click or press Enter to commit. Tool shortcuts are scoped to the viewport, so
letters typed into the Measurements box do not change tools.

**Every tool's extra controls, in one place.** Hold a modifier, press a key, or type into the
Measurements box while the listed tool is active:

| Tool | Extra controls while it is active |
|---|---|
| Select | **Shift-click** adds or removes an entity · drag a box to take everything it touches · **Delete** removes · **M** moves · turn X-ray on to pick through faces |
| Move | **Alt** leaves a copy behind · **Shift** suspends the board-to-board snaps · **Ctrl** lets the move go below the ground · arrow keys lock an axis (**Up** is blue) · type a distance · **Esc** cancels |
| Rotate | **Alt** leaves a rotated copy, then `*N` makes a polar array · type degrees · angles snap to quarter turns near 90° steps |
| Scale | type a factor (`2`) or per-axis factors (`2,1,1`) · with a handle grabbed, type an absolute size (`900mm`) or a factor (`1.5x`) · drag the coloured box handles to scale one axis |
| Push/Pull | **Ctrl** builds a separate volume instead of moving the face · type a distance (negative pushes in) · the drag snaps to parallel face planes |
| Eraser | hold and drag to erase everything the stroke crosses; it takes no modifier keys |
| Line | **Shift** locks the direction · arrow keys lock an axis · type a length · ending without a second point leaves a point |
| Rectangle | click-drag or two clicks · type `width,depth`, or `width,depth,height` to draw it as a box |
| Circle, Polygon | type a side count with `s` before drawing (`12s`) · type a radius · click-drag from the centre |
| Arc | drag from the start to the end, then click the bulge |
| Offset | type a distance (negative moves the boundary inward) |
| Fillet | type a radius · **Esc** abandons the edge |
| Tape Measure | **Ctrl** on the second point keeps the measurement as a dimension |
| Protractor | clicks only; it takes no typed input |
| Joint | **[** **]** cycle presets · **M** arms Mate cut · **←** **→** turn the reference edge · **Shift+wheel** width (or socket count with Fit evenly) · **Ctrl+wheel** depth · touchpad: **Alt + swipe** width, **Alt + Ctrl + swipe** depth · type `width,depth`, then **Enter** cuts |
| Board | **[** **]** cycle the stock sizes · type a length |
| Router | **[** **]** cycle the bits · **Tab** swaps the reference face · type a depth |
| Text | type the label and press **Enter** · **Esc** closes the box |
| Paint | click a swatch in Materials, then click faces or a component to fill them |

Drawing tools use a small crosshair cursor with an open centre: the arms stop short of the hotspot
so the snap or anchor marker under the cursor stays visible while you aim. The Eraser and Push/Pull
tools carry a small badge in the cursor's lower-right corner so they are recognisable at a glance;
**Preferences -> Display** can add a tiny dot at
the hotspot for very precise aiming — it is smaller than a snap marker, so the marker still shows.

A point where a line ends, or where a click lands part-way along an edge, stays in the model as a
real vertex even if the line itself adds nothing: the edge is split there. Selecting that point
selects the vertex, and deleting it joins the edge back up without touching the faces around it, so
a point left behind by an abandoned line can be removed on its own instead of taking the edge — and
whatever meets along it — with it.

A circle or polygon can be drawn either with two clicks (centre, then a point on the rim) or with a
press, drag and release from the centre; the release commits the face. While it waits for the
second click, the radius is shown at the cursor in the project unit, the same way a rectangle
shows its sides and a line its length. The arc likewise takes a drag from its start to its end
before the bulge click.

A circle drawn around an existing smaller circle on the same plane is accepted: the face gains the
bigger circle as its opening and a ring face fills the space between the two circles. This works
when the smaller circle sits inside a larger face (for example on a box top), when the circles
stand alone on the ground, and on the end cap of an extruded circle, even after a line across the
cap marks its middle.

To turn a ring and its middle face into one bigger circle, delete the middle face: select it and
press Delete, or click it with the Eraser. The ring closes over the middle and becomes one clean
bigger face with no hole, ready to push or pull. If the circle was grown on the top of an extruded
circle, the cylinder walls stay in place. Selecting the inner circle edge with the Select tool
picks the whole circle, even where the rim carries both the cap ring and the walls, and deleting
that selected circle does the same merge.

A rectangle or circle that was just drawn can still be corrected: type new dimensions and the shape
is resized in place. The same goes for a finished push/pull: type a distance and the extrusion or
new volume is rebuilt at that depth. Moving the mouse keeps that window open; clicking to start the
next shape, pressing Esc, or switching tools ends it, so the next typed size starts a new shape as
usual.

Shapes are not limited to the ground. A rectangle, circle, polygon, or arc takes its plane from
where the cursor is when you click: a side wall draws on that wall, a tilted face on its plane.
A line drawn on a face stays visible when a circle is drawn centred on it: the line splits the
circle and the ring around it into halves, and the Eraser removes the line pieces to heal the
circle back together without removing the circle.
Pointing into an **opening** — the gap left by a deleted face, or the open top of a box — draws in
the plane of the face that is missing there, whether the cursor is on the rim or in the middle of
the hole. Click two opposite corners of the opening and the new face fills it and stitches to the
walls around it; click anywhere else inside it for a smaller figure on that plane. Pointing at a
face still draws on that face, because a surface between the eye and the opening is what you are
looking at.

Pushing a face whose neighbours can follow — the top of a box, where the walls simply get taller —
moves the face and stretches them. When a neighbour cannot follow without being bent, for example
one half of a top that has been divided by a line, the face rises into the top of a **step**: walls
stand where the face was, so the figure stays one solid and the rest of it keeps its shape. The
other half of a divided top stays flat, and a wall beside the raised part is left as it is. Pushing
a wall of that step grows the step the same way, again without creating anything new.

A face pushed **into** a solid carves a **recess**: the face becomes the floor, walls drop from the
boundary it had, and the faces around it keep their shape. A shape cut into a larger face does the
same. The recess stops at the far side of the solid — a push deep enough to pass through is refused.

To cut a hole right **through** the solid, right-click a full circular face drawn inside a larger
face and choose **Drill**. The material directly behind the circle is removed all the way out the
far side, leaving a round tunnel with smooth walls and an opening on both faces. Drill is one undo
step. Drill also works from the floor of a recess: push the circle in a little, then right-click
its circular floor and choose **Drill** to open the rest of the way through. If an extruded shape
is later deleted, right-click the face around the open rim, or the rim itself, and choose
**Fill Opening** to put the missing face back. The face and its opening stay one closed surface
again.

When the shape reaches the **edge** of the solid, the cut opens out instead: the faces it runs into
are trimmed rather than the push being refused. Draw the footprint on the board first, flush with
the edge it should open through, and push it in — that is a **rabbet** when the footprint runs along
an edge, a **through dado** when it crosses the whole face, and a **half-lap notch** when it takes
half of an end face. A groove that stays inside the face is still the closed recess above. All of
these are ordinary push/pull on a drawn face: no special joint tool is needed, and the cut is one
undo step like any other push.

Press **Ctrl** to ask for a **separate volume** instead: four side walls and a cap standing on the
face, leaving the face and the existing geometry untouched, so it can be selected and moved on its
own. The choice latches when the face is picked, so Ctrl can be released during the drag and the
pull still builds the volume; Ctrl does not carry over to the next pull.

A push that can do neither — move the face, or build a step out of it — is refused, and nothing is
added to the model: the same goes for a push through the far side of a solid. Hold **Ctrl** for
those if a new volume is what you want. A refused pull keeps the face grabbed: the status bar says why
nothing happened, in red rather than the usual grey, and you can drag back to a distance that fits
(or type one) without starting again.

A face with an opening — the ring left around a shape cut into a solid — pulls up into a collar:
walls rise on both the outside boundary and around the opening, and the new top keeps the opening.
When that ring lies in a side of a solid, so a collar's outer wall would lie in the neighbours'
planes, the push moves the ring instead and stretches those neighbours while keeping the opening.

A pull that ends exactly on another face leaves **one** face there, not two: the face it lands on is
the end of the new volume. That is what lets a bar be pulled until it meets another part; the two
surfaces meet without a second, hidden copy of the same face. A pull that lands on the **edge** of
another part, rather than on a face, is built the same way: the new surface ends on that line and
the two parts read as joined instead of the push being refused. A face pushed up to the top of a step
beside it meets that step the same way: the wall between them collapses onto its own far edge, the
corners weld together, and the two tops become one face instead of the push being refused. Going
*past* that height is not refused either: the wall is cut where the step ends, the pushed half
stands above the step, and a new wall fills the height between them. This runs one wall past at a
time; a push past two neighbours at once — the floor between two walls, raised above both — is
still refused.

A face with openings is a ring, and every boundary gets its own wall: pulling it up builds a hollow
ring-shaped solid whose cap has the same opening. A ring cut into a solid — the border left around a
shape cut into a box top — becomes a collar instead: walls rise on the outside boundary and around
the opening, the neighbours keep their shape, and the new top keeps the opening.

While a push/pull is in progress the distance is shown at the cursor, in the same box the line tool
uses for a length. A negative distance is a push and keeps its sign, so the readout also says which
way the face is going. Orbiting, panning or zooming mid-drag leaves the distance where it is. A
middle-button pan or orbit drag moves the pointer too, but that motion belongs to the camera and
does not change the pull; a pan during a live pull is anchored on the preview point, so the preview
stays with the pointer while the view slides, regardless of the pan speed or Invert Pan setting. An
orbit re-bases the drag at the pointer without changing the distance, and the next movement carries
on from there at the new view's scale, so the preview stays with the pointer after a wheel notch,
a touchpad swipe or an orbit. Moving the pointer sideways without pulling does not leave the
preview beside the cursor either.

While a push/pull is in progress, the drag snaps onto the plane of any parallel face when it comes
within a few pixels of it, and that face is tinted. This is how one half of a split face is pulled
to exactly the height of the half beside it. Pointing at a parallel face also snaps to its plane
("push/pull to here"); tilted or perpendicular faces do not capture the drag. The free cursor
distance keeps following the pointer while a snap holds the preview, so moving away, or typing a
distance, restores the measurement under the pointer without drifting. A solid cannot
be collapsed onto its own opposite wall this way: the degenerate side faces are refused. The same
guard stops a push from turning a solid inside out: pushing a box top past its bottom is refused and
the box is unchanged. A refused push/pull says why in the status line: the faces beside it would
fold over, a wall would land in the plane of a face beside it, the far face would land on one that
is already there, the push would pass through another part, the face is part of a curved or smoothed
surface, the new faces could not be joined to the ones already there, or a recess would pass through
the solid and leave no floor.

A push is stopped at a **separate solid** standing in its way: the walls and cap would end up inside
the other body, with faces buried in each other and the volume counted twice. Ending flush against
that solid's face is still allowed, so a bar can be pushed along until it meets a block; pushing into
it is refused and the model is left untouched.

### Points

A point is its own object. Click once with the Line tool and then finish the action — press Escape,
right-click, or pick another tool — and the start point stays behind as a **point**: a click that
marked a spot is not lost with the abandoned line. Clicking the same spot twice does the same, so a
zero-length line is a point rather than an edge. The dot appears only while the cursor is over it
(and stays visible in blue while it is selected), so a model with many points does not become
speckled; the amber colour keeps it distinct from the green endpoint and blue midpoint markers that
appear while drawing.
Select it with the pointer (the Properties panel shows its coordinates), move it with the Move
tool, and remove it with the Eraser or Delete. While drawing, inference snaps to a point exactly as
it does to a vertex, so a line or shape can start or end on one; the snap marker is amber, like the
point itself. A point is not part of the mesh: moving or erasing one leaves the faces and edges
around it exactly as they were.

### Eraser

Click a face to remove it, or a text label to remove the annotation. Hold the button and drag to
mark everything the stroke crosses — faces, edges, drawn lines, points, guides and labels — then
release to remove it all as one undo step.

Hover an edge first: the edge under the cursor is highlighted, and clicking it removes the edge.
Two coplanar faces that share that edge heal back into one face, so the line that split a face can
be erased again. A hard edge, such as the corner of a box, takes its two faces with it; a border
edge takes the single face behind it. Drawing that hard edge back with the Line tool restores both
faces: each one's remaining boundary is a closed loop still in the mesh, and the new segment closes
it again. A face removed on its own leaves its border behind as drawn lines, so the outline stays
visible and can be drawn on again; the redrawn face takes those lines back instead of leaving a
second copy. A tape-measure guide is drawn over the model, so the eraser takes a guide before the
face it crosses, and clicking it removes the guide only. A linked component placement is removed as
one object: hover highlights that whole copy and erasing it deletes only the placement, leaving the
shared definition and the other copies in place; inside Edit Component a placement is not an eraser
target. Every erase is one undo step.

### Softened edges

Select one or more edges and right-click: **Soften Edges** hides the line and averages the shading
across it, so the two faces it joins read as one surface instead of two planes meeting at a seam.
**Harden Edges** puts the line and the flat shading back. Both act on the whole edge selection as
one undo step, and a softened edge is saved with the model.

The commands work on whatever edges the selection holds, not only on the edge under the pointer. A
box drawn around a solid takes its faces and their edges together, so right-clicking any of its
faces offers both commands and applies them to the whole figure. Edges already in the asked-for
state are skipped: softening a figure that has one edge softened softens the other edges and leaves
that one alone, and a selection with nothing to change is not an undo step.

A circle, polygon or arc is created with hard edges, so its outline stays visible on the face it
was drawn on and can be selected like any other edge. A circle or arc is one curve, not a
handful of separate edges: clicking or hovering any segment takes the whole unbroken circle, and
Move, Rotate, Scale and a selection box do the same. A circle split by another edge — a line
across it, for example — gives one curve per piece, so each half can be selected on its own. A
polygon's corners are too sharp to count as a curve, so a polygon edge stays one segment, and
the Eraser, Offset, Fillet and Router still act on the segment under the pointer. When a circle is extruded into a cylinder or
pushed in to make a round hole, the upright seams between its wall segments are softened
automatically, so the wall shades as one smooth round surface; the rim around each flat end stays
hard. A smooth surface like this also behaves as one face: hovering over it highlights the whole
wall, and clicking it selects all of its facets together. Push/Pull hovers the whole wall too and
refuses it on the click: it does not pick a facet out of the curve or draw a pull preview; the flat
ends across the hard rim still push and pull normally. Select other curve edges and use **Soften
Edges** to soften them yourself.

Softening is a display and picking property: the geometry and the volume are unchanged, while a
softened edge is not hovered, picked or used as a snap target, and a surface bounded by softened
edges picks as one face. It survives later edits as long as the edge is still there; an edge that
is split into two loses it, because the halves are new edges.

### Fillets on faces with openings

Edges between a face with an opening and a neighbouring face can be filleted as usual, provided the
chosen edge is on the face's outer boundary. The opening is preserved through the rounding. An edge
that is itself part of an opening's boundary is still refused.

## Selection and Move

- Click a face, edge, vertex, or drawn line to replace the selection. Inside a face the corners and edges
  only take the click near the boundary — a few pixels in, and a smaller share on a thin face — so
  a small or narrow face is picked by its middle instead of being swallowed by its own edges. Out
  in open space their reach is the full snap budget.
- The two states look different. A selected face is filled with the palette's cyan; a face the
  cursor is over — what a click would select, push, offset or erase — keeps its own shading and is
  stippled with the palette's muted teal instead, so what is already held never looks like what is
  merely under the pointer. Preferences → Display → **Face highlight** can swap the pair, filling a
  selected face with the muted teal instead: that is the most contrast the palette can make
  against the model, but the edges drawn over a selected face then read faintly.
- Only what you can see is pickable: a face in front of an edge or a corner hides it, so clicking a
  solid's front face cannot take an edge of its back. Turn X-ray on to pick through surfaces.
- Shift-click adds or removes an entity.
- Dragging a selection box takes every face, edge, vertex, point and drawn line it touches, as
  soon as any part of it falls inside the box.
- The Properties panel on the right has two halves. **Selection** names what you hold — how many
  faces, edges, vertices and points — and measures it: area and perimeter for a face (with its
  side count, any openings, its normal and the group or component it belongs to), length and both
  endpoints for an edge, a position for a vertex or a point, plus the total area, total edge
  length, extent and how far below the ground anything sits when several things are selected.
  **Model** reports what the document holds — faces, edges, vertices, drawn lines, guides, points,
  labels, groups and components — with the model's overall size, the project unit, and the
  component being edited. It can be minimized with its header button and restored from
  View -> Properties.
- Right-clicking a face, edge, vertex, or empty ground opens actions for the current context,
  including Properties, Delete, Move, Push/Pull and Drill on a circular face inside a larger face,
  Fill Opening on a face or rim with an open hole, Colour and finishes on a face, Soften Edges and
  Harden Edges when the selection holds edges, Clear Selection, Zoom Extents, and Reset View.
- Right-clicking any member of the current selection keeps the whole selection, so Delete, Move,
  Colour, Wood Finish and the group actions apply to everything selected. The menu header reports how many
  faces, edges or vertices are selected. Right-clicking unselected geometry replaces the selection
  with it, as before.
- Press Delete to remove the selected faces, edges or vertices as one undo step. Deleting the
  endpoint of a line drawn across a face dissolves that line: the two faces heal back into one and
  the boundary closes up. A vertex with no line through it is a corner, and deleting it takes the
  faces around it with it.
- Select first, then press M to move the selection.
- With nothing selected, Move selects the entity under the first click. Clicking a face, edge or
  vertex of an ungrouped closed box-like solid — such as a drawn or cut board — picks the whole
  board, so it moves, rotates or scales as one piece; a face, edge or vertex you already selected
  stays a single-entity edit.
- The object itself follows the pointer, with no old-position outline left behind while moving.
  **Escape** abandons the gesture and puts everything back exactly where it was, and one drag is one
  undo step however far it travelled. Alt-copy still ghosts the copy where it will land.
- A move is free in all three axes. The selection travels in the plane that faces the camera
  through the base point, so it stays under the cursor: dragging sideways slides it across at the
  height it started with, and dragging up or down raises or lowers it in the same gesture. There is
  no key to hold for that.
- The ground is the limit. The drag stops with the selection's lowest point on the grid and keeps
  following the pointer at that height. Hold **Ctrl** to take it below the ground, which is the only
  thing Ctrl does for a move now. Either way the status bar reports the height the selection will
  land at — *lands 20 cm above the ground*, or below it once Ctrl allows the drop — so the height is
  readable before the click, not after it.
- Board-to-board snaps can be suspended for a single drag: hold **Shift** while moving and the
  board goes exactly where the pointer puts it, even over a snap target. Releasing Shift brings
  the snaps back without ending the drag, and the Preferences switch is left alone. The status
  line says the snaps are off while Shift is held.
- Real geometry still wins: a vertex, midpoint, edge, face, point or guide on another object within
  reach under the cursor is the landing point, at its own height, so a selection can be set down
  exactly on another object or on a shelf without typing a distance.
- The selection never snaps to the geometry it is moving: only the rest of the model is a snap
  target. Inference also reads the model as it stood when the drag began, so the object travelling
  under the pointer neither hides the face it is being put onto nor loses the plane it slides along.
- The red and green axis lines running through the base point do **not** capture the move, so a piece
  can be set down between the axes; the arrow-key lock is the deliberate way to hold a move to one
  axis.
- Below the horizon the cursor ray still meets the plane facing the camera, so a move never stops
  where it was; it keeps following the pointer to the edge of the window.
- **Up** locks the blue axis explicitly, for a vertical move that does not start with an upward
  drag, and typing a distance then applies to it; Up-arrow again releases the lock.
- Move preserves planar faces. A move that would bend a connected face is refused and leaves the
  document unchanged.

The selection is stored with the document, so undo restores the selection that was current when the
undone edit happened, along with the geometry it referred to. Choosing a selection is not itself an
undo step. Entities carry stable ids, so a selection follows its geometry when another edit
renumbers the mesh (for example erasing an earlier face).

### Copy and paste

Select faces or a linked or nested component placement and press Ctrl+C, or choose **Copy** from the
context menu. Face copies go to an internal clipboard as geometry, not as a reference: editing or
undoing something after the copy does not change what will be pasted. A copied placement stays a
linked placement of the same shared component definition and keeps its placement name (and, when
nested, its containing definition); if that definition or parent is removed before the paste, the
placement is skipped.

Ctrl+V, or **Paste** in the context menu, adds the faces and/or placements back in one undo step and
selects the copies. A paste lands under the cursor on the ground, keeping the copy's height, so the
mouse chooses where it goes; with the cursor off the ground, or sitting exactly where the copy came
from, it goes one face-width beside the original instead. The clipboard lasts as long as the document
is open.

A move can also leave a copy behind: hold **Alt** while placing the object and the source stays where
it was while the duplicate follows the pointer, snapped against existing geometry by the same
inference. This works for faces, selected linked placements, edges (copied as loose lines), drawn
lines, vertices (copied as point markers) and point markers. Alt works mid-drag too: pressing
it puts the source back where it started and hands the gesture over to the ghost, so the choice can
wait until you see where the object would land. The status line changes its verb from Move to Copy as
soon as Alt goes down, so the click that follows does what the line says. This is the gesture to
reach for when the copy has to land against something in the model; Copy and Paste is the one for
putting an object somewhere else without touching the source.

Right after placing an Alt-drag copy, type `*N` in the measurements box and press Enter to turn it
into a linear array: `*5` repeats the copy at twice, three times and four times the copy distance,
for five copies in total including the first. The first copy sets both the direction and the
spacing, and the array works for faces, linked placements, edges, drawn lines, vertices and point
markers alike. While you type `*N`, the
viewport draws ghost outlines of the copies that will be added; editing or clearing the box clears
the preview. Undo steps back over the array in one step, leaving the first copy where it was; an
array takes between 2 and 1000 copies.

Rotate works the same way for a **polar array**. Hold **Alt** while rotating to leave a rotated
copy (the status line says Rotate copy), then type `*N` and press Enter: `*6` places six copies in
total around the pivot, evenly spaced by the rotation you set. The pivot and axis chosen for the
first rotation set the center of the ring. Rotate copies faces, linked placements, edges and drawn
lines; copied edges and lines become loose lines.

Ctrl+C and Ctrl+V act on geometry while the canvas has the keyboard. Inside the measurements box
they do what they do everywhere else: copy and paste the text being typed.

### Groups and components

Select one or more faces and choose Edit -> Make Group (Ctrl+G). A grouped face behaves like one
object for selection: clicking any member — face, edge or vertex — selects the whole group,
Shift-clicking toggles the whole group, and Move, Rotate and Scale act on all of its faces. Box
selection that catches one member takes the group too. Delete on any member — face, edge or
vertex — deletes the whole group or component as one undo step; inside a component being edited a
piece is still deleted on its own. Move, Rotate and Scale can pick a component up without selecting
it first: pressing it (face, edge or vertex) starts the action and makes it the selection, and
pressing another component while one is held switches to the one under the cursor, so a row of them
can be placed, turned or scaled without returning to the pointer tool.
Edit -> Ungroup (Ctrl+Shift+G) removes the grouping without touching the geometry.

Groups are flat: the grouped faces are still part of the same mesh, so push/pull can still affect
neighbouring faces across a group boundary. Membership is tracked by stable face id, so it survives
undo, erasing one member, and saving/opening the document.

The Groups & Components panel lists every group and component with its face count, and lets you
select its faces, rename it, or remove it. Selecting a whole group or component in the viewport
highlights its row in the panel, and clearing the selection clears the highlight. Open it from the
icon rail on the right, from
View -> Groups & Components, or from Edit -> Groups & Components; it stays open beside the
Properties panel and each can be minimized back to its icon. Renaming and membership changes are
undoable. A component's row also has a linked-copy button: it adds another placement of the same
definition beside the original. Linked copies share their faces, so editing the definition (or
moving/rotating/scaling it in the viewport) updates every copy, while each placement can be
removed or undone on its own. Click a linked copy in the viewport to select that placement by
itself (hovering highlights only that copy); Move, Rotate and Scale then transform the selected
placement about the pivot or drag without changing the definition, Scale shows the same coloured
axis handles around the copy's box, and Delete or the Eraser removes just that placement. Alt while
moving a selected placement leaves the source and places another linked copy at the target, and
Copy/Paste also duplicates a placement. The definition's own faces at the original position remain
the base placement.

A component row shows its total placement count when it has linked copies, and each explicit
linked copy is listed beneath it as its own indented row. Clicking a placement row selects that
copy in the viewport, double-clicking it renames that placement (clearing the field returns it to
its Linked copy label), its ✦ button explodes it into independent geometry at its position while
the definition and other copies stay, and its ✕ button removes that placement alone. Selecting a
placement in the viewport highlights its row. Right-clicking a linked placement offers Edit
Component through the shared definition. Exploding and renaming are undoable. Groups remain flat
named sets of faces and cannot be instanced.

A component can contain another component. Both definitions have their own rows; a nested
placement is listed beneath its child definition as an explicit copy while the structural base
occurrence that places the shared base geometry is hidden, because it cannot be moved, removed or
exploded on its own. Nested placements can be clicked, moved, rotated, scaled, erased, copied or
exploded individually, changing their placement inside the containing definition, while a
top-level placement of the whole assembly is selected and moved as one object including everything
inside it. A definition with no faces of its own stays in the panel as long as it contains another
component, and disappears once its last nested placement is removed. SketchUp export and import
preserve these nested component definitions.

Right-clicking a linked placement offers **Make Unique**: the copy gets its own component
definition cloned at its position (`<name> copy`), so later edits to it leave the original
definition and its other copies alone. Nested definitions work too: a copied assembly keeps
its nested children at the same place, and a nested placement's copy stays inside its parent.
Nested child definitions remain shared with the original (make a child unique too to isolate
it). It is one undo step.

The right-click menu offers Make Group and Make Component… when faces are selected. Making a
component asks for its name. Right-clicking a face that already belongs to a component offers
**Edit Component “name”** instead.

#### Editing a component

Edit Component opens that component: the camera frames it, a dotted frame with a light tint is
drawn around it on the canvas, a banner names it, and picking is limited to its own faces. Inside the component a click selects the face itself rather than the
whole component, so its pieces can be worked on one at a time; the rest of the model stays visible
for reference and still snaps, but cannot be selected.

Anything created while the component is open joins it: a face drawn on one of its faces (which
splits it), a push/pull, an offset, a fillet, or a shape drawn away from it. Closing the edit
therefore leaves the component whole, with the geometry you added inside it. Deleting a face still
removes it from the component.

Press Escape, or right-click and choose Finish Component Edit, to return to the ordinary view.
Escape unwinds one layer at a time: if a line, rectangle, move, or any other tool is half finished,
the first Escape only abandons that action and leaves you in the component with the tool still
selected; the next one closes the component. Component editing is only a working context: it
changes nothing in the document by itself, and it is not an undo step.

If the component loses its last face while it is open, the mode closes by itself. Opening,
undoing to before its creation, and New/Open also leave the mode.

### Rotate and Scale

Select faces, edges, or vertices, then press Q or S. Both tools take their target from the current
selection; with nothing selected, the first click picks the entity under the cursor, as Move does.

- **Rotate**: click the pivot, then click a point whose direction from the pivot sets the angle.
  The pivot click also chooses the axis: on an edge, the rotation turns about that edge; on a face,
  about the face's normal; in empty space, about the vertical axis. The live angle is drawn at the
  cursor as you turn, as well as in the status bar, and it snaps to a quarter turn — 90°, 180°,
  270° — while the pointer is within 4° of one; every other angle turns as freely as the pointer
  moves. Typing a number enters degrees directly, exactly as typed,
  and previews the turn before Enter commits it.
- **Scale**: click the pivot, then a reference point that represents the original size, then a
  point at the new distance. Typing one number enters a uniform factor (for example `2`) once the
  pivot is set; typing three, such as `2,1,1`, scales X, Y and Z separately. With something
  selected the tool also draws six handles on the bounding box — red for X, green for Y and blue
  for Z — at both ends of each axis: drag one to scale along that axis only, with the opposite side
  of the box held still. A dashed stem and small pivot marker show the side that stays anchored,
  and the dragged handle and its live position are highlighted. Dragging an end past the opposite
  side mirrors the selection. The click-pivot flow above stays for uniform scaling.
  Both the pivot/reference clicks and handle drags snap to inferred vertices, edges, faces and the
  grid step, with the usual snap marker; the live resulting size (with the axis, such as `X:
  900 mm`) is shown at the cursor and in the status bar. While a handle is active, typing a bare
  number (in the project unit) or a number with a unit suffix, such as `900mm` or `900`, sets the
  absolute target size along that axis and previews it before Enter; a number with a trailing `x`,
  such as `1.5x`, is still a factor, and `2,3`-style per-axis factors remain for the click flow.
  A refusal — including a scale that would bend a face out of its plane — explains itself in the
  measurements box instead of changing anything.

Both tools keep connected faces planar; an edit that would bend one is refused and changes
nothing. Each committed rotation or scale is one undo step.

### Offset

Click a face, then move the cursor in or out and click again, or type a distance. Positive distances
move the boundary outward, negative inward (for example `-10`). The face is retiled: the smaller
boundary stays one face and a ring face fills the space out to the original or new boundary, with
the smaller boundary as the ring's opening, so the ring has no seams between its corners. Offsetting
a circle therefore gives two clean circles, not a fan of spokes. A face that is part of a box keeps
the solid closed. Every boundary of a face with openings offsets together: growing the face moves
the outer boundary out and shrinks its openings, and shrinking it moves the outer boundary in and
grows the openings. A circle that sits inside a larger face (for example on a box top) grows into
that face when offset outward, the same as drawing the bigger circle around it. The top face of
an extruded circle offsets outward too: the cap stays and a clean larger ring grows around it,
like a flange on top of the cylinder. An opening that
another face fills - a shape drawn inside a larger face leaves a ring around it - is not an outline
of that surface, so it stays where it is and only the outer boundary moves: offsetting a plate with
a rectangle drawn in it grows or shrinks the plate and leaves the rectangle alone. An offset that
would collapse the face, turn it inside out, or make the boundary cross itself is refused and
changes nothing.

### Fillet

Press **I** (or choose **Fillet** on the command bar) to round a straight edge between two faces.
Hover an edge: the rounded strip the fillet would build is previewed along it, and the status line
shows the radius. Drag away from the edge to grow the radius and back to shrink it, or type a radius
in the project's units; clicking commits the fillet. It is one undo step and the rounded strip is
ordinary face geometry afterwards, so it can be painted, measured or filleted again.

The radius has to fit the edge: a radius larger than the shorter of the two faces can take, a
curved or concave edge, an edge shared with an opening, and a fillet that would bend a neighbouring
face are refused with the reason in the status line, and the model is left unchanged. Two fillets
that meet at a corner share a face there rather than blending into a rounded one; the second goes
through while its radius fits the first one's arc segments, and a larger radius is refused. Finish
the edge with **Esc**, or switch tools.

### Tape Measure

Click a start point and an end point. The status bar shows the live distance, and the committed
measurement leaves a guide line between the two points. Guides read as infinite lines across the
view but store only the measured segment. They are reference geometry: never part of the mesh, so
they do not cut or push/pull. Points along a guide do snap (`On Guide`), which is what lets a
guide line up the next line or rectangle. The measured length is shown in a small label aligned
with the guide, and remains visible after the second point is committed.

Hold **Ctrl** when you click the second point to keep the measurement as a **dimension**. Move
the cursor off the line: a dimension line is previewed, parallel to what you measured and lifted
by however far you move, with extension lines back to the two points. Click to place it. The
dimension stays with the model, redraws its length in the project unit when the unit changes, is
saved in the file, and can be picked with Select or removed with the Eraser without touching the
geometry it measures. Under Select the dimension lights up as the pointer reaches it, and both the
line and the boxed value are targets: click either to select it, Shift-click to add it, and press
Delete to remove it. The value follows a shallow line and stays level on a steep one, so a vertical
dimension reads left to right. A click back on the measured line starts the next measurement
instead; Escape after the second click keeps the guide and drops the pending dimension.

Without Ctrl the second click is the ordinary two-click measurement: it leaves the guide and the
reading and nothing pending, so the next click starts a new measurement as it always did.

A selected dimension can be adjusted. Three small square handles appear: one at each measured end
and one in the middle of the dimension line. Drag the middle handle — or anywhere along the
line — to move it in or out: the ends stay where they are and the line stays parallel, with its
length unchanged. Drag an end handle onto another point to measure to that instead; the end snaps
to geometry the way the drawing tools do, and the line keeps the clearance and the side it had
across the new span. The whole drag is one undo step, and Esc abandons it without changing the
model.

A guide is something you put on the canvas, so it can be taken off again. Click it anywhere along
its drawn length with **Select** to pick it up: the whole line takes the selection colour and the
Properties panel reads out its length and both endpoints. Press **Delete** to remove it, Shift-click to add it to a selection alongside
other things, or click it with the Eraser. Either way the removal is one undo step, and undo brings
the measurement back.

### Protractor

Click the corner of the angle, then a point along the first edge. As the cursor moves,
an arc is drawn between the two edges and the angle follows the pointer in the status
bar and in a small label at the cursor. Click a point along the second edge to finish:
the reading stays in the status bar and the second edge is left as a dashed guide
through the corner. The guide is reference geometry like a tape guide: points along the
whole line it is drawn as snap (`On Guide`), so the next line or rectangle can follow
the angle well past the short measured span, and it can be selected and deleted, with
the usual undo. It never cuts or push/pulls, and
it is saved with the file.

The angle is measured in the plane of the face under the corner, or the ground when
there is no face there, so a mitre on a tilted board reads its true angle in that
board's surface. Both points snap through the usual inference, and a point snapped to
geometry off that plane is projected into it. The protractor adds no mesh geometry and
takes no typed input; the angle guide is its one edit, and that is one undo step.

### Joint

Press **J** to cut a standard joint into a board. Hover a face: the nearest face edge gives the
joint its direction and its open side, the point under the cursor sets where along the face it sits,
and the footprint is previewed before anything changes. Click to cut; the whole thing is one undo
step.

Seven presets cycle with **[** and **]**:

| Preset | Shape | Default |
|---|---|---|
| Rabbet | runs along the edge, flush with it | 12 mm wide, 12 mm deep |
| Groove | runs parallel to the edge, stopped 10 mm short of each end | 6 mm wide, 6 mm deep |
| Dado | crosses the face from that edge to the far side | 12 mm wide, 8 mm deep |
| Half lap | takes half of the face from the edge, then cuts into the end | half the face wide, 25 mm deep |
| Dovetail | a flared socket across the end face, narrow at the mouth | 12 mm mouth (16 mm inside), 25 mm deep |
| Mortise | a stopped rectangular pocket where the pointer is | 12 mm cutter, 4 widths long, 25 mm deep |
| Tenon | a centered tongue left on the face, matching the mortise footprint | 12 mm cutter, 4 widths long, 25 mm long |

The **Joints** card in the right rail lists the same presets with their width and depth in the
project's units. The unit stands beside each field rather than inside it, so the whole field takes a
click straight into the number. Choosing a preset there arms the Joint tool, so the presets can be
found without knowing the bracket keys. The **Tenon** preset matches the **Mortise**: set the same Width to get a tongue four widths
long and one width thick, centered on the end face. Its **Depth** is the tongue length: the
face is cut back by that much around the tongue. A tenon must leave a shoulder all around, so
it is refused when the tongue would touch a face edge.

The single dovetail preset is a stopped socket with a floor: a socket that runs right through
the board is refused there.

The card also switches from one joint to a repeated **Dovetails** or **Box joint** family. Choose the
family, then set the socket count, widths, depth and (for dovetails) the flare angle. **Fit evenly**
spaces the fingers or tails automatically across the face; while it is checked, the tail/finger
width and pin/gap width fields are disabled because the spacing comes from the count and flare
angle. Turn **Fit evenly** off to use the explicit tail/finger and pin/gap widths; the row then
follows the pointer along the reference edge, and clamps so the whole row stays on the face (a
dovetail leaves room for its flared corners). A dovetail row that would exactly fill the face and
leave zero-width pins at both edges is refused; use a lower count, narrower widths or a lower
angle. With the pointer at the middle of that edge the row
sits centred. Custom tails can also be cut one at a time on the same end face (count 1, clicking
each position): they add up to one primary pattern, and **Mate cut** complements all of them
together. A pattern cut on an end face that an earlier joint already split (a dado across it, for
example) still measures the whole board face, so its mate matches the other board. A pattern must
stay clear of any opening already in the face; one that would cross the opening is refused before
preview. With **Fit evenly** on, the row is fixed across the face and the pointer only chooses
the reference edge (and ←/→ turns it). The preview shows every socket before you commit, changing the count or angle
recomputes it, and one click cuts the whole pattern as a single undo step. A pattern that is too dense
or too wide for the face is refused with the reason in the status line and leaves the board alone.
After the first pattern is cut, the grayed-out **Cut matching pins** button (or **M**) unlocks.
Click it to arm the mate cut: the button turns solid accent, a green banner names the mode, and the
preview on the mating board changes from amber to green while you cut the matching pins
(fingers for a box joint). Clicking the card's Mate button also switches from another active tool
back to the Joint tool, so the next click on the new board cuts instead of drawing. Leave it unchecked to cut another primary pattern. Switching the family
away from the one that was cut leaves the button disabled until that family has its own primary cut,
and undoing the primary cut forgets it so the button waits for a fresh cut. Reopening a saved
project recovers a primary pattern already cut in its geometry, selecting that family and leaving
the button ready for its second board. Hover
the mating board: the tool prefers the face under the pointer when it already matches, and otherwise
finds the nearest parallel face with the same width and height as the first board, keeping the first
cut's orientation. Hovering the end face, or any face near that end, finds the matching end; the
preview jumps to it before you click. Click to cut the matching fingers or gaps. Mating cuts need the
same face size on a separate board. At a corner the mating end face is perpendicular to the first
test face; the mate still finds it as long as the two faces share the pattern's width axis, and lays
the complement out in that face's own frame, keeping any custom row offset from the first cut. Set the pattern depth to the mating board's thickness
so the fingers reach through each other, then seat the boards with the **Corner joint** board snap.
For a **Dovetails** corner mate, the tool finds the perpendicular board's broad face parallel to
the first end face and lays the complement out in the band at the end edge nearest the pointer,
then cuts it right through that board's thickness so the tails can pass through. Hover either end
of that broad face to choose which end of the board takes the corner. The mate also works while
the boards are already seated against each other in the corner: only the board under the pointer
is cut, and the primary board is left alone. Set the primary dovetail depth to the mating board's thickness so the two halves meet; the through mate ignores the depth. A
**Box joint** corner mate stays a stopped cut, so set its depth to the mating board's thickness.
Switching back to **One joint** restores the seven single presets and the dimensions each one
was last left at.

The joint takes its direction from the face edge nearest the cursor, which on a square face can
flip between two axes as you move around. While hovering, **←** and **→** turn the reference edge by
one loop step, so a groove on a square board can be run the way you want; the choice holds while
the cursor stays on that face and resets on the next one.

While a face is under the cursor, **Shift+wheel** changes the joint's width and **Ctrl+wheel** its
depth, in 1 mm steps, without going to the Joints card. The preview, the placement readouts and
the card's fields all update as the wheel turns; a plain wheel still zooms. A half lap's width
starts at **Half** (half the face): scrolling up gives a real 1 mm width, and scrolling back below
1 mm returns to Half. The other presets stop at 1 mm rather than dropping to zero. On a repeated
**Dovetails** or **Box joint** pattern, **Shift+wheel** changes the socket count while **Fit
Evenly** is on, or the finger and gap widths when **Fit Evenly** is off; **Ctrl+wheel** still sets
the pattern depth, and the readout shows the socket count beside the depth. On a touchpad, where
Shift and Ctrl belong to the camera gestures, hold **Alt** (**Option**) over the joint face
instead: **Alt + swipe** changes the width or, on a repeated pattern, the socket count or the
finger and gap widths, and **Alt + Ctrl + swipe** changes the depth, in the same 1 mm steps. On a
Mac, the Control key or the Command key both count as Ctrl.

Each preset keeps the width and depth it was last given, so stepping through the presets with
**[** and **]** comes back to the size already chosen instead of the shipped default.

The preview shows the cut's depth as well as its mouth: the footprint is outlined in amber (green
for a mate cut), and its corners drop into the board to a floor as bright dashed lines. The hidden
walls and floor are also shaded with a dark translucent wash, so the cavity reads as a volume on
any wood finish and the joint's depth can be compared with the board's thickness before the click. A cut leaves the tool armed — the preset, its size and a turned direction all survive — so a
run of joints is one hover and one click each. A stopped groove leaves the board face with an
opening, and that face still takes further joints: the next groove goes beside the first as long as
its footprint stays in the board and does not cross the opening. A joint butted against an existing
pocket's wall widens that pocket instead of being refused, provided the two are the same depth.

On a concave face — an L-shaped side, a stepped end — every preset is limited by the arm it
actually sits on rather than by the face's bounding box, so a groove or rabbet near a missing
corner stays on the board instead of being refused.

Near the middle of a face the placement snaps to the face's **centre** — within 5% of the face's
smaller span, capped at 5 mm and floored at 0.5 mm — so a dado or groove can be centred without
measuring. The status line says `centred on the face` while it holds; move off the zone to place a
joint anywhere else. The edge-flush joints (rabbet and half lap) do not use the centre, because
they span the whole edge.

While the footprint is previewed, the clear space between it and each face edge is drawn beside it
in the project's units, so the placement can be read before the cut: a through dado shows the gap
to each end, a stopped groove all four gaps, and a rabbet the remaining width of the face. Each
readout sits just outside the face edge it measures, with a dotted leader back to the gap, and a
box that would land on another steps further out along its own gap — so on a small piece the boxes
stay clear of the joint preview instead of covering it.

Choosing the Joint tool opens the Joints card, Board opens Board stock, Router opens Router bit and
Paint opens Materials. Closing a card while the tool is active does not change the tool, and
choosing the tool again brings its card back.

Type `width,depth` (for example `12,8` in millimetres) while hovering to replace the preset's
dimensions; one number changes the width and keeps the depth, and **Enter** cuts at the hovered
point, so the keyboard alone is enough. A joint that does not fit on the face, or one the kernel
cannot cut without passing through the board, is refused with the reason in the status line and
leaves the model alone. The last cut can be undone in one step, and the footprint's edges snap like
any drawn geometry, so a joint can be measured or used as a reference afterwards.

### Board

Press **K** (or choose **Board** on the command bar) to place a quick board instead of drawing and
extruding one. A wireframe preview follows the pointer on the ground or a face: the near end is
centered on the snapped point, the length runs along +X, the width across Y and the thickness up
+Z. Click to place it; type a length and press Enter (or click) to use an exact size. `[` and `]`
cycle the stock presets, which start from dressed sizes in millimetres:

| Preset | Dressed thickness × width |
|---|---|
| 1x2 | 19 × 38 mm |
| 1x3 | 19 × 64 mm |
| 1x4 | 19 × 89 mm |
| 1x6 | 19 × 140 mm |
| 2x2 | 38 × 38 mm |
| 2x3 | 38 × 64 mm |
| 2x4 | 38 × 89 mm |
| 2x6 | 38 × 140 mm |
| 4x4 | 89 × 89 mm |

The default is 2x4 at 1.2 m long. Choosing **Board** opens the **Board stock** card in the right rail,
where all nine sizes are visible buttons with their dressed thickness and width in the project's
units, plus an editable length field. Clicking a stock size or editing the length updates the live
preview; the card stays in step with `[` and `]` or a typed length. Each placed board is a closed
solid grouped under its stock name (for example `Board 2x4`), so clicking any face selects the whole
board and Move, Rotate, Scale and Delete work on it like any other group. Creating a board is one
undo step, and the tool stays armed with the last preset and length for laying out several pieces in
a row.

Moving a board near another board with **Move** (M) offers board-to-board snaps. The board is
recognised from its box shape (closed grouped boxes, including equal cubes, rotated or not), from
its Add Board tag after joints and router cuts have added faces, or as an ungrouped closed
box-like solid (a drawn box or cube counts too). A drawn and grouped box that takes a joint cut is
remembered as a board too, and ungrouped cut boards keep their box-like shape, so both grouped and
ungrouped cut boards offer board snaps. Drag the selected board and point near the centre of a
face of another board: the snap triggers when the cursor is close to that face's centre on screen,
and the board lands with the snap named at the cursor and its move offset, while a dashed outline
shows where it will land. Aiming at an edge or corner keeps the ordinary exact edge and corner
snaps. Board snapping is on by default; **Preferences → Camera → Drawing → Snap boards to other
boards while moving** turns it off for free placement. While a drag is running, hold
**Shift** to suspend board snaps for that drag only: the board goes exactly where the pointer
puts it, even over a snap target, and releasing Shift brings the snaps back. Ctrl still only
lets the move go below the ground, and Alt still leaves a copy behind.

- **End to end** — the facing end meets the other board's end, centred on width and thickness.
  When both ends carry matching joint cuts, the snap overlaps the board boxes by the recess depth
  so the pins fill the sockets instead of stopping at the outer end planes and leaving gaps.
- **Face to face** — the board stacks on the top or bottom face, centred across the other board.
  Point near the centre of that face to stack it, for example dropping one 40 mm box onto
  another.
- **Flush side** — the boards sit side by side and touch along their width, with their bottom
  faces flush and their length centres lined up.
- **Joint seat** — offered only when both boards carry real matching joint cuts: the cut depths
  agree, the end cross-sections match, and the material faces on the two end planes fit together
  as exact complements inside the cross-section. The snap lines the pattern up across the width
  and overlaps the ends by the recess depth so the fingers fill the sockets. Boards with a matching
  pitch in their metadata but no complementary cuts do not offer it.
- **Corner joint** — a board turned upright around the shared width axis snaps to the other
  board's end with each end face flush against the other board's outer broad face and the widths
  aligned, so cut ends can meet at a right angle. A plain pair (no cuts on the meeting faces)
  centres on the width; a cut pair is offered only when the target's end cut reaches through the
  moving board's thickness and the two cut patterns truly complement each other in the corner
  cube. Point near the target's corner edge, or over its cut end face to seat a fitted cut pair.
  Boards with equal length and width (a square end) use the same corner snap, which triggers
  anywhere along the target's corner edge. Either board of a matched cut pair can be dragged
  onto the other: the socket board and the broad-face mate board both find the fitted corner
  pose.

Each snapped move is still one undo step and only the selected board moves; dragging away from
other boards stays completely free. Ungrouped non-board solids, grouped non-board solids and open
geometry do not offer board snaps. A placed board's Add Board tag is saved with the project so
cut boards remain recognised, and complementary cuts on saved boards still offer **Joint seat**
and **Corner joint** after reopening the file.

### Router

Press **U** (or choose **Router** on the command bar) to cut a router-bit profile along a straight
convex edge. Choosing the tool opens the **Router bit** card: choose **Round-over**, **Chamfer** or
**Rabbeting**, **Dovetail**, **Round nose**, **120 V-groove**, **Cove**, **Straight**,
**Roman ogee**, **Double Roman** or **Mortising**, set the size, depth and (where the bit uses
one) the angle in the project's units, and
turn the **Bearing face cue** switch on or off. `[` and `]` cycle the bits; typing a depth in the
Measurements box updates the preview.

Hover a straight convex edge to see the profile sweep along it, with a translucent outline of
the router base and its bit at the pointer: the base shows where the tool would sit on the
material, and moving along the edge moves it. Bits that carry a bearing (**Round-over**,
**Chamfer**, **Rabbeting**, **Roman ogee** and **Double Roman**) show the bearing face tinted
as the guide; the fence-guided bits (**Dovetail**, **Round nose**, **120 V-groove**, **Cove**,
**Straight** and **Mortising**) have no bearing face, so the switch is disabled for them. The face the
router base rides on is tinted and labelled **Reference face**, and with the cue on the face across
the edge is tinted separately and labelled **Bearing face**. The switch only shows or hides that cue
and its wording in the status line: the cut itself depends on the bit kind, size, depth and angle,
so the same result can be set up in the shop without a bearing by using a fence or a depth stop.
**Inset** moves the cut in from the edge, across the reference face, so the bit leaves a groove
in that face instead of a profile on the edge. It applies to **Round nose** and
**120 V-groove**, whose profile starts and ends on the reference face; at 0 the cut sits on the
edge. **Tab** (or clicking the other face away from the edge) swaps which face is the reference. The preview follows the bit and depth:
a shallow round-over leaves a land at the cut depth, a full-depth round-over reaches the bearing
face, a chamfer clips at its leg, and a rabbet cuts a straight rectangular step. Click the edge to
cut; the profiled strips and end caps are one undoable command and ordinary geometry afterwards.
Adjacent edges can be routed in turn: each new cut trims the earlier strips and meets them
at the shared corner, including the curved bits at a single two-edge corner. On a box this works
around every edge for round-over, chamfer, rabbeting, straight, dovetail, round nose, 120
V-groove and Roman ogee; the full twelve-edge sequence can refuse a corner for Cove, Roman ogee,
Double Roman and Mortising when an earlier cut opening makes the next subtraction fail. In that
case the cut is refused without changing the model.

A bit or depth that does not fit the two faces, or an open, concave, coplanar, curved or too-short
edge, is refused with the reason in the status line and leaves the model unchanged.

### Woodworking walkthrough: box joint and round-over

The demo project `resources/samples/box_joint_router_demo.wb` holds three oak 1x4 boards with labels:
two boards end to end across a gap (`Box joint A` and `Box joint B`) and a separate board below
them (`Round-over board`). Open it with **Open project...** or from a terminal:

```bash
./build/workbench resources/samples/box_joint_router_demo.wb
```

**Cut the box joint.** Press **J** (or choose **Joint** on the command bar) and open the **Joints**
card. Switch the family to **Box joint**, keep **Fit evenly** on, set the socket count to **4** and
the depth to **28 mm**, then hover the *bottom long edge* of board A's right-hand end face, the one
facing the gap across from board B. The four sockets preview across the end grain; click to cut
board A. Now click **Cut matching fingers** (or press **M**) and hover board B's facing end, or a side face near
that end if the end is hard to reach: the preview finds the nearest matching end face and shows the
complementary fingers. Click to cut board B. Undo twice if you want to start the joint again.

**Round the edge.** Press **U** (or choose **Router**) and open the **Router bit** card. Choose
**Round-over**, set both size and depth to **6 mm**, and leave the **Bearing face cue** switch on. Hover
the round-over board's front long top edge (the edge where its top meets its front face). The top
and front faces tint blue and amber as **Reference face** and **Bearing face**; **Tab** swaps them
if the base should ride on the other one. Click the edge to cut the profile. The result is ordinary
face geometry, so it can be measured, painted or undone like any other edit.

### Text

Click the point being labelled, then click again where the label should sit: the line between the
two clicks stays with the label as its leader, so the text can stand clear of the geometry it names.
While you move between the clicks the line follows the cursor as a dotted guide, aiming the second
click; when it lands, a box opens there — type the label and press Enter, or Escape, and it appears,
joined to the point by that line. Clicking the same point twice leaves the label on it with no line,
and typing into the Measurements box
places it on the point as well. A label can be picked with the Select tool — its box or its dotted
leader — and Delete removes it. Double-click one, or choose Edit Label from its right-click menu, to
rewrite it in place: the field opens over the label carrying its text, and Enter puts the new text
there. Labels are screen-facing, so they stay readable at any orbit or zoom.
The single-letter tool shortcuts work as usual with the Text tool selected — they stand down only
while the label's box is open, so the label can contain any letter. Switching tools with a box open
puts what you typed, then leaves the box behind.

### Circle side count

Before drawing a circle or polygon, type a side count with an `s` suffix: `12s` makes the next
circle a 12-sided polygon. Counts from 3 to 96 are accepted. The radius can then be typed or clicked
as usual.

## Cancelling an action

Escape unwinds one layer at a time. While a tool is part-way through an action (a line anchor, a
rectangle corner, a circle centre, an arc start, a move, rotate or scale base point, a tape start,
or a placed text anchor) the first Escape abandons only that action: the tool stays selected, the
selection stays selected, and nothing in the document changes. The next Escape clears the
selection, and inside a component being edited it leaves the component.

## Files

File -> New starts an empty document, Open and Save use Workbench 3D's own `.wb` text format, and Save
As picks a new path. A project started with New project in the start window already has its name and
folder chosen. Saving and opening a project add it to the start window's recent list, and the
preview there is refreshed from the viewport when the project is saved and when the window closes
without unsaved changes. The file stores faces, loose edges, guide lines, text labels, groups,
components, linked and nested component placements, face-less assembly definitions, and which group
or component owns each guide, point, dimension and label (`.wb` format version 21); undo history
is not saved. Opening a malformed file leaves the current document
untouched.

**File -> Open also accepts SketchUp `.skp` files.** A SketchUp model opens as an unsaved Workbench
document, converted from SketchUp's inches to metres; Save then asks for a `.wb` name and the
original `.skp` is never overwritten. Faces, holes, flat material colours, soft/smooth edges,
transforms, groups, component definitions, top-level and nested component placements, saved
scenes, loose edges and guides, points, dimensions and labels — including those owned by a group
or component definition — come across.
Repeated instances of one definition become one Workbench component with linked placements: the
first occurrence's geometry becomes the definition's base, one nested first
occurrence is the structural base placement, and later nested and top-level occurrences store
their relative transforms. A single top-level group with no nested parts imports as one Workbench
group; groups with nested parts or repeated placements import as component definitions and nested
placements, preserving their hierarchy and transforms. Component definitions that contain only
other components import as face-less assemblies. A textured face takes the texture's recorded
average colour as a flat fallback instead of the material tint. Planar SketchUp faces stored as
triangles joined by soft/smooth diagonals of the same colour import as one polygon face, so
hovering and selecting a visible square covers the whole square; hard or differently coloured
diagonals stay separate faces. Saved SketchUp scenes become
Workbench scenes with their camera and perspective/parallel projection, and a scene's hidden
placements are restored; hidden SketchUp placements are imported hidden as well. Workbench ignores
SketchUp's up vector (world Z stays up), so a rolled camera cannot be reproduced exactly. Texture
images and UVs, back-face materials, tags, layers, styles, section planes, unbounded construction
lines, dotted-guide styling and hidden flags on faces, edges or a base occurrence are not imported.
Guides, points, dimensions and labels owned by a group or component are exported into that
definition in SketchUp, so other placements of the same component show them too.
A malformed or unsupported `.skp` is refused with a message and leaves the open document alone.

The title bar shows the file name and a `*` while the model has unsaved changes. New, Open and
closing the window ask whether to save, discard, or cancel first.

Every save is confirmed over the canvas: a small toast with the file name appears at the top right
for a few seconds after Save or Save As, and the same toast says "Auto-saved a recovery copy" for a
background write. The auto-save toast can be turned off in Preferences; the one for a manual save
always shows, because the user asked for that write.

A document that has unsaved changes is also written to a recovery snapshot on a timer:
**Preferences -> General -> Saving -> Auto-save the document** turns it on and off, and **Every**
picks one, three, five or ten minutes (five by default); the interval is only shown while auto-save
is on. The snapshot is a separate `.wb` copy kept in Workbench 3D's per-user recovery folder, not
the user's own file: Save is the only thing that replaces the project file, and an untitled
document still gets a snapshot. A new snapshot is written, and the auto-save toast shown, only when
the document has changed since the last recovery copy, so an idle window stays quiet. A crash or
power cut therefore costs at most one interval of work.
Saving, Save As, New, Open and closing the window normally remove the document's snapshot. If a
snapshot is still there next time Workbench 3D starts, it offers to **Restore** it (as an unsaved
document still attached to the original path, marked with `*`) or **Discard** it; closing that
prompt without choosing keeps the snapshot for the next launch. A save writes the new document
beside the old one and replaces it only once the whole file is there, so an interrupted save (a
full disk, a closed lid) leaves the previous version intact rather than a half-written file.

**File -> Export…** writes the model out for another program: binary STL (`model.stl`), Wavefront
OBJ (`model.obj`), or a SketchUp model (`model.skp`). STL and OBJ write every face as triangles, in
metres and Z-up as the model is stored; the name's suffix picks the format, and a name without one
takes the format selected in the dialog. STL and OBJ carry surfaces only, so drawn lines, guides,
labels, dimensions, stored grain and procedural finishes stay in Workbench. SketchUp export
writes faces with holes, flat face colours as materials, groups, component definitions,
top-level and nested component placements, softened edges, loose edges, bounded guides, points,
dimensions, labels, saved scenes as pages, hidden placements and per-scene hidden sets, and
Workbench face-finish/grain attributes (as custom attributes SketchUp keeps), converted to inches
so SketchUp opens it at the right size. A dotted guide is written as an ordinary bounded guide
because SketchUp's dashed guide styling is not reproduced. The `.wb` project remains the document.

A `.wb` file opens by double-clicking it where the system is told the type belongs to Workbench 3D:
the Linux install lays down the desktop entry and MIME definition, and the Windows installer
registers the extension with its own icon.

## Help and about

The bottom bar's right edge shows the redraw rate in **FPS** while the view is repainting, averaged
over about a second of continuous redraws, so you can compare how smoothly different tools and views
draw. It reads `— FPS` when nothing has been redrawn for a moment; in View mode merely moving the
pointer over the model does not redraw, while Select does redraw to move its hover cue.

**Help -> Tool Guide…** (F1) opens a window with a search field and a grid of tool icons. Type
a tool's name to narrow the icons, then click one to see its card: a short animated demonstration
of the tool's gesture on the left, and how to use it on the right. The card shows the tool's
current shortcut, so a key changed in **Preferences -> Key bindings** appears in the guide too.
The four camera modes — Position Camera, Look Around, Orbit and Walk — have icons beside the
drawing and editing tools.

**Help -> About Workbench 3D** shows the mark, the version and a one-line description, and the
project's repository address, <https://github.com/GanPB/workbench-3d>, which opens in the browser.

## Inference and snap labels

Every inference is drawn the same way: a dot in its own colour inside a thin dark ring, which
keeps it readable on the pale grid and on a dark finished surface alike. The shape is the same
for all of them, so the colour is what names the snap.

A length picked by eye can be made exact. **Preferences -> Camera -> Drawing -> Round picked line
lengths to whole millimetres** makes two segments eyedropped to the same length come out
identical, instead of differing by a fraction of a millimetre. It only moves a point inference
left free — one snapped to a vertex, midpoint, edge, crossing or guide keeps its exact position
either way, and a typed length is never rounded. It is off until chosen, so drawing by feel
behaves as it always has.

The status bar and the viewport label the active inference:

| Label | Meaning | Marker |
|---|---|---|
| Endpoint | A mesh or loose-line endpoint | Green dot |
| Midpoint | The centre of an edge or loose line | Blue dot |
| On Edge | A point along an edge | Red dot |
| Intersection | A line being drawn crosses an edge, or a corner's axis, exactly | Yellow dot |
| Parallel | The line follows an existing edge's direction | Magenta dot |
| Perpendicular | The line is at right angles to an existing edge | Magenta dot |
| On Guide | A point along a tape measure guide | Purple dot |
| On Axis | The cursor is aligned to, or locked to, the X, Y, or Z axis | Axis-coloured dot |
| On Face | The cursor is on a face interior | Blue dot |
| Ground Plane | The fallback XY drawing plane | Neutral dot |

Snap tolerance is measured in screen pixels, so inference remains usable while zooming. The
inference under the cursor is recomputed as the view changes, so the marker stays on the point
nearest the cursor instead of drifting with the old zoom level. Endpoint and midpoint snaps have
priority over an ordinary point along the same edge. Snap names appear only after the cursor rests
briefly on an endpoint, midpoint, or edge; ground-plane and face labels are not shown as cursor
popups. With the Select tool, resting on an edge shows `On Edge` and, below it, that edge's length
in the project unit. The length appears only for an actual edge hit, not for endpoints, midpoints,
faces or other snaps.

Once a drawing tool has created a point, that point remains marked with a green dot while the
tool waits for the next point. This makes the current line anchor, rectangle corner, or circle
centre easy to find while moving the cursor.

For the Line tool, after the first point is placed the cursor label becomes the live distance from
the anchor to the current endpoint. The distance updates while the cursor moves and remains visible
until the next point is committed.

### Drawing across a face

When a line starts on a face boundary, follow the desired X, Y, or Z axis toward the opposite
boundary. As the cursor reaches that boundary, Workbench 3D extends the axis direction to the edge and
reports `On Edge`. This works for off-centre lines as well as midpoint-to-midpoint lines; the cursor
does not need to hit the exact middle.

The extension reaches across seams: if earlier edges have split the face you started on, the line
still extends to the boundary you are pointing at, not to the nearest seam it crosses. Adjacent
coplanar faces count as one drawing surface here, however many seams they have between them.

The extension is enabled for the Line tool only. Other tools retain ordinary cursor inference so
they do not unexpectedly magnetize interior points to a boundary.

The Line tool also infers directions parallel and perpendicular to existing edges once it has an
anchor. Perpendicular is measured in the ground plane. These snaps are magenta and rank below
endpoint, midpoint, and on-edge snaps, but above the world axes.

While a line has an anchor, an edge hit is refined to the exact point where the line crosses that
edge, reported as `Intersection`. When the cursor is following a world axis in the face, the axis
direction is used, so a horizontal line on a side face meets a vertical side line at the height it
started from and the two share a vertex. This is what keeps the side-face grid built from the
top-face lines square: click near a vertical and the line lands on it exactly rather than at the
cursor's nearest point along it. The refined hit ranks with `On Edge`, so which edge wins does not
change, and both mesh edges and loose lines take part.

While the line has an anchor, the vertical or horizontal axis through an existing corner counts as a
guide too. A horizontal line on a side face can therefore stop where the next side line would be
drawn, before that line exists, so the two meet at a right angle.

A chain of drawn lines that hangs from a face boundary closes the face it encloses: two side lines
and a horizontal joining them make a rectangle with the boundary above, even though the lower
corners are in the middle of the face and none of the three lines is on the boundary. The rectangle
becomes its own face and the rest of the face stays around it. The chain has to lie in one face and
touch that face's outer boundary only at its two ends.

### Snapping to the axes

The red, green and blue axes work as guides of their own. When nothing else is under the cursor,
a point within the snap tolerance of one of the world axes lands exactly on that axis, whatever the
document contains — including an empty one, where the axes run through the origin. While a point
is on an axis, a dotted line in that axis's colour is drawn through it so the guide is visible rather
than implied. A face under the cursor still wins, so clicking geometry never jumps onto a distant
point of an axis.

Arrow keys constrain the next point to one axis, as in SketchUp:

| Key | Axis |
|---|---|
| Right arrow | Red (X) |
| Left arrow | Green (Y) |
| Up arrow | Blue (Z) |
| Down arrow | Release the lock |

The lock is latched rather than held: press once, draw or type as many points as needed, then press
the same arrow again (or Down, or Esc) to release it. It works for Line, Rectangle, Circle, Polygon,
Arc, Move, Tape Measure and Text, and it survives typed lengths, so `2m` Enter draws exactly two
metres up the locked axis. The status bar names the locked axis. Switching tools releases the lock.

### Locking the line direction

Hold **Shift** while drawing to hold the direction the line is already following. The direction is
captured when Shift goes down, and the endpoint then slides along that straight path however the
cursor moves; the status line says the direction is locked. Release Shift to steer freely again.
This is the way to make a deliberately straight run: point the preview the way you want it, press
Shift, and draw without fighting inference.

### Reference lines

Dotted alignment lines can be switched on in **Preferences -> Display -> Reference lines**. They are off by
default because they are a reading aid and can pull attention away from the drawing. While a line
is being drawn, an inferred midpoint or point on an edge gets a dotted line through it, perpendicular
to that edge in the face's plane. The line is long enough to cross its face, so the one from an edge
midpoint passes through the opposite midpoint and the middle of the face; when both the anchor and
the point under the cursor contribute one, their crossing shows where the alignments meet. Reference
lines are always muted violet and are guides only: nothing is created by them.

### Axis colours

A line that follows a world axis is drawn in that axis's colour — red for X, green for Y, blue for
Z — whether the axis came from inference, a Shift lock, or a typed length. Any other direction
stays in the normal ink colour.

## Filling faces with materials

The **Materials** panel — the right-hand rail's third icon, or **View ▸ Materials** — holds the
fill choices in four categories. **Colors** is a flat palette; **Wood** has four boards (**Oak**,
**Walnut**, **Pine** and **Mahogany**); **Surfaces** offers **Plain**, **Brick** and **Concrete**;
**Patterns** adds **Checker**, **Stripes** and **Herringbone**.
Click a swatch to fill the whole selection in one undo step. That click also switches to the
**Paint** tool (B), so the next face clicked is filled with the same material — a colour or texture
can be painted face by face without choosing it again. A click on a component fills every face of
that component in one undo step, and all linked placements follow. While editing inside a
component, a click fills only the face under the cursor.

A colour and a texture are alternatives: filling a face with one clears the other, so the material
shown as checked is exactly what the face is drawn with. **Plain** clears both and returns the face
to the model's own grey. The line under the swatches says what the selection carries, or "Mixed
materials" when its faces disagree.

The textures are drawn procedurally from the model's own coordinates rather than from pictures. That
is what makes one object read as one piece: the grain, brick courses or concrete grain are single
fields in space, so they run continuously across the faces of a solid instead of starting again on
each face. The woods are boards cut off-centre from a shared log, so the growth rings arrive as
cathedral arcs, with a slow wander, the occasional knot, and fine pores stretched along the board;
a face cut across the log shows end grain instead, its rings closing around the pith. The grain
direction is guessed from the solid's longest axis, and only a piece with a clear long axis is
allowed a cut end: on a cube, a short block or a near-square panel, two arbitrary sides used to read
as tree rings, so those pieces now draw long grain on every face instead. End grain is also limited
to faces close to square across that axis, so a chamfer or a slanted face stays long grain. Each
species sets its own tone, ring spacing and figure — walnut tight and dark, pine broad and pale, oak
mid-brown, mahogany deep red — so two boxes in different places look like two different boards.
Brick keeps its courses level and offset on walls and floors alike, and the checker, stripe and
herringbone patterns are laid out on the face's own plane, so they stay square rather than stretching
along one world axis. Nothing is stored as an image — the file records only which material each face
carries, so it is a few bytes per face and comes back identical.

Only one of **Properties**, **Groups & Components** and **Materials** is open at a time: opening
one minimizes the other, so the right-hand column always shows the card just asked for.

**Grain** under the swatches says which way the grain runs. Its scope row chooses where the choice
applies: **Object** stores the direction on the selected group or component, while **This face**
stores an override on the selected faces alone and leaves their neighbours on the object's
direction. **Auto** leaves the direction to the shape (for an object) or clears the face's override
so it follows its object again; **Along X**, **Along Y** and **Along Z** store that axis. A face
across the chosen direction then shows end grain while the rest show long grain. This is what a
solid made by joining boards needs: a frame is one connected piece to the renderer, so on its own
it can only guess one axis, and the rail whose grain should run along its length had no way to say
so.

The object direction needs the selected faces to belong to a group or component; group the faces
(or make them a component) first, or switch the scope to **This face** to give a face a direction
of its own. Both directions are saved with the document. A diagonal direction written by another
tool shows as **Auto** and picking any of the axes replaces it.

The older **Wood Finish** and **Plain Finish** commands are still in the face right-click menu, and
the face-colour commands beside them.

## Measurements and units

The Measurements box accepts bare numbers in the active project unit:

```text
20       20 mm by default
2m       two metres
3in      three inches
20,30    rectangle width and depth
40,20,100  the same rectangle, drawn up as a box
```

Three numbers on a rectangle draw it as a **box**: width, depth and height, the height being along
the normal of the face the rectangle lies on. Type them while the rectangle is being dragged, or straight
after its second click: the committed rectangle is redrawn as a box, so either way the whole box is
one undo step. The box appears in the viewport while the height is still being typed — footprint,
walls and top, shaded so the volume reads as solid and the face it stands on still shows through the
fill — and only Enter makes it geometry. A negative height boxes the other side of that face. The box is an ordinary face and push: a height that would fold a neighbour over,
land on a face already there, or drive through another part is refused and nothing is added.

Press Escape while the Measurements box has the keyboard to clear what is typed, drop the live
preview and return to the canvas. The active tool stays selected, and tool keys work again without
clicking outside the box first.

The default millimetre workflow uses whole millimetres: `0`, `1`, `2`, and so on. Bare
millimetre values such as `20.5` are rejected, and millimetre readouts are rounded to the nearest
whole millimetre. Explicit non-mm suffixes remain available when importing or entering dimensions
in another scale, for example `2.5cm`.

The unit selector is in the bottom bar. Changing it never changes existing geometry. Explicit
suffixes override the active unit; supported suffixes include `mm`, `cm`, `m`, `in`, `"`, `ft`, and
`'`. Negative lengths are accepted for Push/Pull so a face can be pushed inward.

The grid is a visual scale aid, not an input unit. It normally shows whole-millimetre cells, and
when the view gets closer than about 20 mm it subdivides (0.5, 0.2, 0.1 mm cells) so the lines stay
readable during close-up work. Typed values and readouts still use whole millimetres. The ground is
built around the part of it under the centre of the view rather than around the point you are
orbiting, so zooming into a box top or another raised face keeps the grid across the visible
ground instead of letting it drop out around the model.

## Current limits

- Rectangles, circles, polygons, and arcs draw on the plane they start on: the face under the
  first click, the plane of an opening the cursor points into (or whose rim it touches), and the
  ground when there is neither. A face between the eye and the opening wins, since that is the
  surface being looked at. A rectangle can also be **turned while it is being drawn**: pointing at
  another surface gives it that surface's direction while the corner already clicked stays where it
  is, so only the opposite corner moves. A vertex, edge, midpoint or guide is a point rather than a
  surface and does not turn it, so the corners of the face being drawn on keep snapping. A shape drawn entirely inside a face becomes an inner face with a real
  opening around it. A shape that crosses the face boundary is cut into the face, so the plane is
  covered by the union instead of two stacked coplanar faces. Drawn across a seam between coplanar
  faces, the shape absorbs the seam into the wall region and becomes one face. Drawn past the edge
  of a solid, it keeps the overhang as its own open face joined along that edge: the closed solid
  stays closed, and the join edge carries three faces.
- A line across the seam between two coplanar walls cuts every wall it crosses, including the
  bands of stacked Ctrl-pulled volumes; a line that stops short of a face stays a loose line.
- Rotate turns about an edge, a face normal, or the vertical axis, and snaps to quarter turns. The
  click-pivot scale is uniform; the coloured box handles scale one axis at a time, and typed
  per-axis factors follow the world axes.
- Offset works on one face at a time and uses straight miters; there are no arcs or fillets.
- Groups are flat and have no nesting, and clicking a group does not move an independent
group-level transform.
- Grouped geometry is not isolated from its neighbours during push/pull.
- Faces can have several openings, and offset, push/pull, and cutting a face with a chord that
  stays clear of its openings all handle them. Erasing an edge between a ring and an exact fill
  dissolves that opening. Fillet, coplanar merging, and cuts that run through an opening still
  refuse rather than guess at new topology.
- Two fillets that meet at a corner share a face there instead of blending into a rounded one. The
  second fillet goes through while its radius fits the first fillet's arc segments; a larger radius
  is refused. When a fillet is refused, the status line says which limit it hit.
- STL and OBJ export writes surfaces only: drawn lines, guides, labels, dimensions, stored grain
  and procedural finishes stay in Workbench, and STL/OBJ cannot be imported back. SketchUp export
  also carries loose edges, bounded guides, points, dimensions, labels, softened edges and
  finish/grain attributes. SketchUp import/export is available through File -> Open and File ->
  Export, with the scope
  and limits described under Files: texture images, tags and styles are not imported (a textured
  face gets a flat average-colour fallback where the file records one), while saved scenes and
  nested group and component definitions are preserved; back-face materials are not.
- A shape drawn past the edge of a solid keeps its overhang as an open sheet joined along that
  edge. Pushing a face beside such a non-manifold edge (the patch on the solid or the overhang
  itself) is refused cleanly and leaves the model unchanged.
- There is no parametric history, material library, or web stack.

For architecture and design constraints, see [PROJECT_GUIDE.md](PROJECT_GUIDE.md). For the current
implementation handoff, see [STATUS.md](STATUS.md).
