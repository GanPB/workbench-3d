#pragma once

#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "infer/board.h"
#include "infer/infer.h"
#include "kernel/joint_pattern.h"
#include "model/document.h"
#include "units/units.h"

namespace wb {

/// A tool's status-bar prompt. The tools are Qt-free, so the sentence stays in
/// English here and the viewport translates it: `text` is the key for that
/// table, and the arguments are already formatted, so a tool never needs to
/// know the interface language.
struct Prompt {
    /// The sentence, with `%1`, `%2` and `%3` for `name`, `first` and `second`
    /// in that order. A language may move them, so the sentence is translated
    /// whole rather than assembled from pieces.
    const char* text = "";
    /// The tool's own name where the sentence opens with it ("Circle"), so the
    /// name translates as a word instead of being glued into the sentence.
    const char* name = nullptr;
    /// Arguments, already formatted: a length with its unit, a count, a phrase.
    std::string first{};
    std::string second{};
    /// The count the sentence is about, for `%n`; -1 when it has none.
    int count = -1;
    /// A clause that only applies in some states (a Shift lock), translated on
    /// its own and shown after the sentence.
    const char* suffix = nullptr;
    /// True when the sentence reports a refusal: the action did not happen and
    /// the shell should say so loudly rather than in the ordinary grey prompt.
    bool alert = false;
};

/// In-plane frame for drawing shapes on a face (or the ground): u x v = normal,
/// so a counter-clockwise rectangle in (u, v) has the face's outward winding.
struct ShapePlane {
    Vec3 origin{0.0};
    Vec3 normal{0.0, 0.0, 1.0};
    Vec3 u{1.0, 0.0, 0.0};
    Vec3 v{0.0, 1.0, 0.0};
    bool valid = false;
};

/// Shared behaviour of a drawing tool: it owns a small state machine, never
/// touches Qt or GL, and reports what it would draw so the viewport can render
/// the preview. That keeps the tools testable without a window.
class LineTool {
public:
    explicit LineTool(Document& document) : document_(document) {}

    void activate();
    void cancel();

    bool hasAnchor() const { return hasAnchor_; }
    const Vec3& anchor() const { return anchor_; }
    double distance() const { return hasAnchor_ && snap_.valid ? glm::length(snap_.point - anchor_) : 0.0; }

    /// Updates the point under the cursor and the rubber-band preview.
    void hover(const InferQuery& query);

    /// Commits a point. Returns true when the model changed. The tool keeps
    /// drawing from the new point, as SketchUp's line tool does.
    bool click(const InferQuery& query);

    /// Leaves a point where the line was started when the action is abandoned
    /// without drawing a segment. Called when the user finishes with the tool
    /// (Escape, a right click, or another tool); returns true when a point was
    /// added. A click that became a segment leaves nothing behind.
    bool commitPendingPoint();

    /// Commits a segment of exactly `length` along the current direction.
    bool applyLength(double length);
    /// Shows a segment of exactly `length` without committing it, so the
    /// preview follows what is being typed.
    bool previewLength(double length);

    /// Shift: hold the direction the line is already following. The direction is
    /// captured when the key goes down and the endpoint stays on that ray until
    /// it is released, so a straight run can be drawn without fighting inference.
    void setDirectionLock(bool locked);
    bool directionLocked() const { return lockRequested_ && lockValid_; }

    const SnapHit& snap() const { return snap_; }
    const std::vector<Vec3>& previewLines() const { return preview_; }
    /// Reconstruction lines through inferred points: the extension of the edge
    /// a midpoint or on-edge point sits on, perpendicular to it in the face's
    /// plane. Pairs of endpoints, drawn dashed by the viewport; they reveal the
    /// opposite midpoint and where two alignments cross.
    const std::vector<Vec3>& referenceLines() const { return reference_; }
    /// The status line: the sentence with the live length in `unit` as an
    /// argument while a segment is pending.
    Prompt prompt(Unit unit) const;

    /// Whether a picked endpoint's length is rounded to a whole millimetre.
    /// Off unless Preferences asks for it: geometry picked by eye otherwise
    /// stays exactly where the cursor put it. Turned on, two segments
    /// eyeballed to the same length come out identical.
    void setLengthRounding(bool on) { roundLength_ = on; }
    bool lengthRounding() const { return roundLength_; }

    /// Whether a dragged or typed line length rounds up to the next standard
    /// lumber or sheet length. Off unless Preferences asks for it.
    void setStockLengthSnap(bool on) { stockLengthSnap_ = on; }
    bool stockLengthSnap() const { return stockLengthSnap_; }

private:
    /// Direction the preview currently points: the arrow-key axis, else the
    /// Shift-locked one, else the direction the cursor established.
    Vec3 currentDirection() const;
    /// Captures the preview's direction for a Shift lock. No-op until the anchor
    /// and a non-zero preview exist.
    void captureLockedDirection();
    /// The endpoint the cursor has picked. With length rounding on, and the
    /// point left free by inference (ground, face, axis, a parallel
    /// direction), its distance from the anchor lands on a whole millimetre. A
    /// point snapped to geometry is always returned untouched.
    Vec3 pickedEndpoint() const;
    /// Rebuilds the dotted reference lines from the anchor and the snap point.
    void updateReferences();
    /// The perpendicular references implied by one inferred point, as point
    /// pairs, long enough to cross the edge's face. Empty unless the point sits
    /// on an edge.
    std::vector<Vec3> referencesFor(const SnapHit& hit) const;

    Document& document_;
    SnapHit snap_;
    /// References for the anchor, computed when the anchor was placed. Stored as
    /// geometry rather than a half-edge index because committing a line can
    /// renumber the mesh.
    std::vector<Vec3> anchorReferences_;
    Vec3 anchor_{0.0};
    ShapePlane placementPlane_;
    bool hasAnchor_ = false;
    /// True while the anchor came from a click that has drawn nothing yet, so
    /// abandoning the line leaves a point there.
    bool pendingPoint_ = false;
    bool roundLength_ = false;
    bool stockLengthSnap_ = false;
    std::vector<Vec3> reference_;
    bool lockRequested_ = false;
    bool lockValid_ = false;
    Vec3 lockDirection_{0.0};
    /// Axis requested with the arrow keys (0 = X, 1 = Y, 2 = Z, -1 = free).
    /// Mirrored from the query so typed lengths follow the same axis.
    int lockedAxis_ = -1;
    std::vector<Vec3> preview_;
};

/// Click-click rectangle, on the plane of the face under the first click (the
/// ground when there is no face).
class RectangleTool {
public:
    explicit RectangleTool(Document& document) : document_(document) {}

    void activate();
    void cancel();

    bool hasCorner() const { return hasCorner_; }
    const Vec3& corner() const { return corner_; }

    void hover(const InferQuery& query);
    bool click(const InferQuery& query);

    /// Commits a rectangle of exactly `width` by `depth`, in the direction the
    /// cursor currently points. When no corner is pending, applies to the
    /// rectangle that was just committed, provided the user has not started
    /// another shape since.
    bool applySize(double width, double depth);
    /// The same, then pushed `height` along the face normal as one undo step:
    /// the typed `width,depth,height` that makes a box. Only while a corner is
    /// pending, because the box is how the shape is finished rather than a
    /// correction of one already committed. False, with the model untouched,
    /// when the push is refused; `prompt()` carries the reason.
    bool applySize(double width, double depth, double height);
    /// Previews the same rectangle without committing it.
    bool previewSize(double width, double depth);
    /// The same outline plus the four walls and the top a typed height would
    /// stand up, so the box is visible while the third number is still being
    /// typed. It works while a corner is pending and on the rectangle just
    /// committed, which is the order most people type in.
    bool previewSize(double width, double depth, double height);
    /// The filled part of that preview: the four walls and the top, three corner
    /// points per triangle. Empty unless a height is being typed.
    const std::vector<Vec3>& previewFaces() const { return previewFaces_; }
    /// True while the last committed rectangle can still be resized by typing.
    bool hasLastSize() const { return hasLast_ && !hasCorner_; }

    const SnapHit& snap() const { return snap_; }
    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;
    /// True when the last click could not add the face. The prompt says so
    /// instead of the rectangle disappearing without a trace.
    bool refused() const { return refused_; }

    /// Size of the pending rectangle, zero when nothing is pending.
    double width() const { return hasCorner_ ? std::abs(planeU(cursor_) - planeU(corner_)) : 0.0; }
    double depth() const { return hasCorner_ ? std::abs(planeV(cursor_) - planeV(corner_)) : 0.0; }

private:
    double planeU(const Vec3& point) const;
    double planeV(const Vec3& point) const;
    /// Points the rectangle's axes at the geometry under the cursor: the edge or
    /// drawn line being hovered, latched so the axes stay once the cursor moves
    /// off it (otherwise a line could only ever give a zero-width rectangle).
    /// With nothing under the cursor, a face keeps its own directions.
    void alignToHoveredGeometry(const InferQuery& query);
    /// Turns the rectangle towards the surface under the cursor when that
    /// surface is not parallel to the one it started in, so a shape begun on a
    /// wall can be finished horizontally. The plane keeps passing through the
    /// first click, which never moves.
    void retargetPlane(const InferQuery& query);
    /// Drops the part of a latched axis direction that no longer lies in the
    /// plane, and forgets the direction when nothing of it is left.
    void flattenLatchedAxis();
    /// Turns the plane so that it holds `point` as well as the first corner,
    /// keeping the side the normal had. False when no such plane exists.
    bool tiltToContain(const Vec3& point);
    /// Inference for the opposite corner: a point the cursor snaps to is taken
    /// as it is and the rectangle tilts to hold it, instead of the point being
    /// thrown away and replaced by its projection onto the rectangle's plane.
    SnapHit secondCornerSnap(const InferQuery& query);
    void updatePreview();
    /// The four corners of a width x depth rectangle leaving `corner_` towards
    /// the cursor, always wound counter-clockwise seen from above.
    std::vector<Vec3> corners(double width, double depth) const;
    bool place(double width, double depth);
    bool resizeLast(double width, double depth);

    Document& document_;
    SnapHit snap_;
    ShapePlane plane_;
    /// Stable id of the face last hovered before the first click. A corner is
    /// shared by several faces, and this is the surface the pointer was on.
    int hoverFaceId_ = -1;
    Vec3 corner_{0.0};
    /// The first click itself. `corner_` equals it: the first point is the fixed
    /// reference the user placed, and changing the plane turns the rectangle
    /// around that point rather than moving it.
    Vec3 anchor_{0.0};
    Vec3 cursor_{0.0};
    /// The point the first click snapped to, kept apart from `corner_` because
    /// the corner is moved onto the rectangle's plane while this one stays on the
    /// geometry under the click. Two clicks on one open rim close that rim.
    Vec3 firstSnap_{0.0};
    bool hasFirstSnap_ = false;
    bool hasCorner_ = false;
    /// The last click was turned down: the corner is still pending so the
    /// second point can be moved somewhere the face can be made.
    bool refused_ = false;
    /// Why the typed height could not be pushed, when a box was refused.
    PushPullRefusal sizeRefusal_ = PushPullRefusal::None;
    /// Direction the cursor last hovered an edge or drawn line in. Latched: a
    /// rectangle that stayed aligned to a line only while the cursor was on it
    /// could never be pulled off that line to give it width.
    Vec3 axisDirection_{0.0};
    bool hasAxisDirection_ = false;
    /// The just-finished rectangle, kept until the next click or tool change, so
    /// typed dimensions retarget the shape they followed. Moving the cursor
    /// does not clear it.
    bool hasLast_ = false;
    ShapePlane lastPlane_;
    Vec3 lastCorner_{0.0};
    Vec3 lastCursor_{0.0};
    /// Revision right after the commit, so a resize never undoes some other
    /// edit that happened in between.
    std::uint64_t lastRevision_ = 0;
    std::vector<Vec3> preview_;
    /// The walls and top a typed height would stand up, as a triangle list.
    std::vector<Vec3> previewFaces_;
};

/// Circle and polygon: a centre, then a radius (clicked or typed), committed as
/// one N-sided face on the plane under the first click. A circle is just a
/// polygon with many segments, so both tools are this class with a different
/// segment count.
class CircleTool {
public:
    CircleTool(Document& document, int segments, const char* label)
        : document_(document), segments_(segments), label_(label)
    {
    }

    void activate();
    void cancel();

    bool hasCentre() const { return hasCentre_; }
    const Vec3& centre() const { return centre_; }
    int segments() const { return segments_; }
    /// Side count, SketchUp's `24s` entry. Kept between shapes; a pending
    /// centre immediately previews with the new count.
    void setSegments(int segments);
    double radius() const { return radius_; }

    void hover(const InferQuery& query);
    bool click(const InferQuery& query);
    /// Commits the pending circle, or resizes the circle that was just
    /// committed when no centre is pending.
    bool applyRadius(double radius);
    /// Shows a radius of `radius` without committing the face.
    bool previewRadius(double radius);
    /// True while the last committed circle can still be resized by typing.
    bool hasLastRadius() const { return hasLast_ && !hasCentre_; }

    const SnapHit& snap() const { return snap_; }
    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;

private:
    bool commit(double radius);
    bool resizeLast(double radius);
    void updatePreview();

    Document& document_;
    int segments_;
    const char* label_;
    SnapHit snap_;
    ShapePlane plane_;
    Vec3 centre_{0.0};
    double radius_ = 0.0;
    bool hasCentre_ = false;
    /// The just-finished face, kept until the next click or tool change. Moving
    /// the cursor does not clear it.
    bool hasLast_ = false;
    ShapePlane lastPlane_;
    Vec3 lastCentre_{0.0};
    double lastRadius_ = 0.0;
    int lastSegments_ = 0;
    /// Revision right after the commit, so a resize never undoes some other
    /// edit that happened in between.
    std::uint64_t lastRevision_ = 0;
    std::vector<Vec3> preview_;
};

/// Three-point arc: click the start, click the end, then move the bulge and
/// click. Curves are polylines in this modeler, so the arc is sampled into
/// straight segments and drawn as one undoable chain.
class ArcTool {
public:
    explicit ArcTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    bool hasStart() const { return hasStart_; }
    bool hasEnd() const { return hasEnd_; }
    const Vec3& start() const { return start_; }
    const Vec3& end() const { return end_; }
    /// The point the bulge is being pulled through, once there is a chord to
    /// measure it from. The viewport shows it as a handle while the arc is drawn.
    bool hasBulgeCursor() const { return hasStart_ && hasEnd_; }
    const Vec3& bulgeCursor() const { return cursor_; }

    void hover(const InferQuery& query);
    bool click(const InferQuery& query);
    /// Sets the bulge distance from the chord and commits the arc, so the same
    /// value can be typed after the start and end clicks.
    bool applyBulge(double bulge);
    /// Shows the arc with that bulge without committing it.
    bool previewBulge(double bulge);

    const SnapHit& snap() const { return snap_; }
    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;

private:
    void updatePreview();
    bool commit(const Vec3& bulge);
    /// Third point `bulge` metres off the chord, on the side the cursor is on.
    Vec3 bulgePoint(double bulge) const;

    Document& document_;
    SnapHit snap_;
    ShapePlane plane_;
    Vec3 start_{0.0};
    Vec3 end_{0.0};
    Vec3 cursor_{0.0};
    bool hasStart_ = false;
    bool hasEnd_ = false;
    std::vector<Vec3> preview_;
};

enum class SelectionKind { None, Face, Edge, Vertex, Point, Segment, Guide, Instance };

/// The linked component placement nearest the cursor, or -1 when no placement
/// is nearer than `baseFace` (or the base mesh). Used by the viewport to tell
/// whether a click while editing a component should leave the edit.
int pickLinkedInstanceAt(const Document& document, const Mesh& mesh, const Camera& camera,
                         const glm::dvec2& screen, int baseFace = -1);

/// Selection: click a face, edge, or vertex; drag a box to select faces;
/// Shift adds or removes an entity.
class SelectTool {
public:
    explicit SelectTool(Document& document) : document_(document) {}

    /// Clears the hover but keeps the selection: switching tools must not lose
    /// what the user picked.
    void activate();
    void cancel() { activate(); }
    // The selection lives in the document, so undo restores it along with the
    // geometry it referred to.
    void clearSelection() { document_.selection().clear(); }
    void setSelection(const std::vector<int>& faces)
    {
        document_.selection() = Selection{faces, {}, {}, {}, {}, {}, {}, {}, {}};
    }
    void setSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                      const std::vector<int>& vertices, const std::vector<int>& points = {},
                      const std::vector<int>& segments = {})
    {
        document_.selection() = Selection{faces, edges, vertices, points, segments, {}, {}, {}, {}};
    }

    const std::vector<int>& selection() const { return document_.selection().faces; }
    const std::vector<int>& edgeSelection() const { return document_.selection().edges; }
    const std::vector<int>& vertexSelection() const { return document_.selection().vertices; }
    const std::vector<int>& pointSelection() const { return document_.selection().points; }
    const std::vector<int>& segmentSelection() const { return document_.selection().segments; }
    const std::vector<int>& guideSelection() const { return document_.selection().guides; }
    const std::vector<int>& instanceSelection() const { return document_.selection().instances; }
    const std::vector<int>& textSelection() const { return document_.selection().texts; }
    const std::vector<int>& dimensionSelection() const
    {
        return document_.selection().dimensions;
    }
    /// Selects the label with this index, or clears the label selection for -1.
    /// Labels are picked in the viewport, which is the only place that knows
    /// where their screen boxes and leader lines are.
    bool selectText(int index, bool additive);
    /// The same for a measured dimension: it is picked where it is drawn, which
    /// only the viewport can decide.
    bool selectDimension(int index, bool additive);
    bool selectGuide(int index, bool additive);
    int hoveredFace() const { return hoveredFace_; }
    int hoveredEdge() const { return hoveredEdge_; }
    int hoveredVertex() const { return hoveredVertex_; }
    int hoveredPoint() const { return hoveredPoint_; }
    int hoveredSegment() const { return hoveredSegment_; }
    int hoveredGuide() const { return hoveredGuide_; }
    int hoveredInstance() const { return hoveredInstance_; }
    SelectionKind hoveredKind() const { return hoveredKind_; }
    bool isSelected(int face) const;
    bool isSelected(SelectionKind kind, int index) const;

    /// Component edit mode: restrict picking to these faces. A click then takes
    /// the face on its own instead of its whole component, because editing a
    /// component means working on the pieces inside it. An empty list lifts the
    /// restriction.
    void setFaceScope(const std::vector<int>& faces) { scope_ = faces; }
    const std::vector<int>& faceScope() const { return scope_; }
    bool scoped() const { return !scope_.empty(); }
    bool inScope(int face) const;

    void hover(const InferQuery& query);

    /// Selects the entity under the cursor. Without `additive` the previous
    /// selection is replaced; clicking empty space clears it either way.
    bool click(const InferQuery& query, bool additive);

    /// Selects every face whose centre falls inside the screen-space box from
    /// `query.screen` to `other`. Additive appends instead of replacing.
    bool boxSelect(const InferQuery& query, const glm::dvec2& other, bool additive);

    Prompt prompt() const;

private:
    bool sameSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                       const std::vector<int>& vertices, const std::vector<int>& points,
                       const std::vector<int>& segments = {},
                       const std::vector<int>& guides = {},
                       const std::vector<int>& instances = {}) const;
    void setHovered(SelectionKind kind, int index);
    /// Whether an edge or vertex is part of the geometry being edited. Uses the
    /// faces it belongs to, so a component boundary edge stays pickable.
    bool edgeInScope(int halfEdge) const;
    bool vertexInScope(int vertex) const;

    Document& document_;
    std::vector<int> scope_;
    int hoveredFace_ = -1;
    int hoveredEdge_ = -1;
    int hoveredVertex_ = -1;
        int hoveredPoint_ = -1;
    int hoveredSegment_ = -1;
    int hoveredGuide_ = -1;
    int hoveredInstance_ = -1;
    SelectionKind hoveredKind_ = SelectionKind::None;
};




/// Move: click a base point, then a target (or type a distance). Moves selected
/// faces, edges, or vertices, otherwise selecting the entity under the cursor.
/// A move is free in all three axes: the selection follows the cursor in the
/// plane facing the camera, so a sideways drag slides it across at its height
/// while a drag up or down raises or lowers it. Ctrl lets it go under the grid;
/// the blue axis lock (Up arrow) holds it to the vertical.
class MoveTool {
public:
    explicit MoveTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    void setSelection(const std::vector<int>& faces) { setSelection(faces, {}, {}); }
    void setSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                      const std::vector<int>& vertices, const std::vector<int>& points = {},
                      const std::vector<int>& segments = {},
                      const std::vector<int>& instances = {});
    const std::vector<int>& faces() const { return faces_; }
    const std::vector<int>& edges() const { return edges_; }
    const std::vector<int>& vertices() const { return vertexIndices_; }
    const std::vector<int>& points() const { return pointIndices_; }
    const std::vector<int>& segments() const { return segmentIndices_; }
    const std::vector<int>& instances() const { return instanceIds_; }

    bool hasBase() const { return hasBase_; }
    const Vec3& base() const { return base_; }
    /// Ctrl: the move may go below the ground plane. Without it the drag
    /// follows the cursor in plan and in height, but stops with the selection's
    /// lowest point on the ground. The tool has no Qt, so the viewport sets it.
    void setAllowBelowGround(bool on) { allowBelowGround_ = on; }
    bool allowBelowGround() const { return allowBelowGround_; }
    /// Whether a board dragged near another board snaps to it. On unless the
    /// user turns it off in Preferences.
    void setBoardSnapping(bool on) { boardSnapping_ = on; }
    bool boardSnapping() const { return boardSnapping_; }
    /// Shift while dragging suspends board snapping for as long as it is held,
    /// so a board can be set down over a snap target without being grabbed.
    /// The ordinary geometry snaps are unaffected: this is only the board to
    /// board override.
    void setSuspendBoardSnap(bool on) { suspendBoardSnap_ = on; }
    bool suspendBoardSnap() const { return suspendBoardSnap_; }
    /// Alt leaves the source geometry in place and moves a duplicate, which is
    /// the gesture the other modelers use for copy-and-place. The tool has no
    /// Qt, so the viewport hands the modifier state over. Switching mid-drag
    /// swaps the grip on the model: a move drags the real geometry, a copy
    /// leaves it behind and shows a ghost where the duplicate will land.
    void setCopyModifier(bool on);
    /// True while the gesture would leave a copy behind. Faces, edges, drawn
    /// lines, vertices, points and linked placements can all be copied.
    bool copying() const
    {
        return copyModifier_ && (!faces_.empty() || !instanceIds_.empty() || !edges_.empty() ||
                                 !vertexIndices_.empty() || !segmentIndices_.empty() ||
                                 !pointIndices_.empty());
    }
    /// True right after a copy was committed, while typing `*N` can repeat that
    /// copy as an evenly spaced linear array.
    bool canArray() const { return arrayAvailable_; }
    static constexpr int kMaxArrayCount = 1000;
    /// Repeats the last copy into `totalCount` evenly spaced copies (including
    /// it) as one undo step. Returns false if no copy is pending or the count is
    /// outside 2..kMaxArrayCount.
    bool applyArray(int totalCount);
    /// Shows (or with a count below 2 clears) ghost outlines for the pending
    /// array while the measurements box is being typed.
    bool previewArray(int totalCount);
    void clearArrayPreview();
    /// The point the selection would land on, following the cursor in plan
    /// and in height.
    const SnapHit& snap() const { return snap_; }
    /// Board-to-board snap active during a drag, or an invalid candidate.
    const BoardSnapCandidate& boardSnap() const { return boardSnap_; }
    const std::vector<Vec3>& boardSnapPreview() const { return boardSnapPreview_; }
    int hoveredFace() const { return hoveredFace_; }
    int hoveredEdge() const { return hoveredEdge_; }
    int hoveredVertex() const { return hoveredVertex_; }
    int hoveredPoint() const { return hoveredPoint_; }
    int hoveredSegment() const { return hoveredSegment_; }
    int hoveredInstance() const { return hoveredInstance_; }
    SelectionKind hoveredKind() const { return hoveredKind_; }
    double distance() const { return glm::length(target_ - base_); }
    /// How far the selection's lowest point would sit from the ground at the
    /// current target: negative once Ctrl has taken it under the grid. This is
    /// the number the floor rule already uses, so the status bar can say the
    /// height before the click instead of after it. Only meaningful while a move
    /// is running.
    double landingLowestZ() const { return selectionLowestZ_ + (target_ - base_).z; }

    void hover(const InferQuery& query);
    bool click(const InferQuery& query);
    bool applyDistance(double distance);
    bool previewDistance(double distance);

    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;

private:
    void updatePreview();
    /// True when the snap sits on geometry the drag is about to move. The
    /// selection's own corners and edges must not be targets, or the object
    /// sticks to itself instead of following the pointer.
    bool hitIsMovingGeometry(const SnapHit& snap) const;
    /// Moves whatever the selection holds by `delta`, as one gesture.
    bool commit(const Vec3& delta);
    /// Takes hold of the selection: the geometry starts following the cursor and
    /// the model as it stands is kept for inference to read.
    void beginDrag();
    void clearArrayState();
    void updateMovingBoard();

    Document& document_;
    std::vector<int> faces_;
    std::vector<int> edges_;
    std::vector<int> vertexIndices_;
    std::vector<int> pointIndices_;
    std::vector<int> segmentIndices_;
    std::vector<int> instanceIds_;
    std::vector<int> movingVertexIndices_;
    /// The model as it stood when the drag began. Inference reads this while the
    /// drag runs, so the object travelling with the cursor neither hides the
    /// geometry under it nor takes away the plane it slides along.
    Mesh preDrag_;
    bool preDragValid_ = false;
    std::vector<Vec3> boundary_;
    Vec3 base_{0.0};
    Vec3 target_{0.0};
    SnapHit snap_;
    bool hasBase_ = false;
    bool allowBelowGround_ = false;
    bool copyModifier_ = false;
    bool suspendBoardSnap_ = false;
    bool arrayAvailable_ = false;
    int arrayPreviewCount_ = 0;
    std::vector<int> arrayFaces_;
    std::vector<int> arrayInstances_;
    std::vector<int> arraySegments_;
    std::vector<int> arrayPoints_;
    Vec3 arrayDelta_{0.0};
    int hoveredFace_ = -1;
    int hoveredEdge_ = -1;
    int hoveredVertex_ = -1;
    int hoveredPoint_ = -1;
    int hoveredSegment_ = -1;
    int hoveredInstance_ = -1;
    SelectionKind hoveredKind_ = SelectionKind::None;
    /// Lowest point of the selection as it stands, so a plain lift stops at the
    /// ground instead of sinking the object through it.
    double selectionLowestZ_ = 0.0;
    bool boardSnapping_ = true;
    BoardShape movingBoard_;
    BoardSnapPrep boardSnapPrep_;
    int movingBoardGroup_ = -1;
    BoardSnapCandidate boardSnap_;
    std::vector<Vec3> boardSnapPreview_;
    std::vector<Vec3> preview_;
};

/// Mate: lays a board flat on another board's face. Click a face on the board
/// to move, then the point on the face it should lie on. The board slides so
/// one of its faces rests flat on the clicked target face on the side that
/// faces the viewer, and the clicked point of the board sits over the clicked
/// point of the target face. The board only slides, it does not turn: the
/// target face must be parallel to one of the board's faces.
class MateTool {
public:
    explicit MateTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    bool hasSource() const { return sourceFace_ >= 0; }
    const Vec3& sourcePoint() const { return sourcePoint_; }
    const SnapHit& snap() const { return snap_; }
    int hoveredFace() const { return hoveredFace_; }
    /// Faces to tint as hover: the picked source face and the face under the cursor.
    const std::vector<int>& highlightFaces() const { return highlight_; }
    /// Where the moving board would land, as paired edge endpoints.
    const std::vector<Vec3>& previewLines() const { return preview_; }

    void hover(const InferQuery& query);
    /// Commits a click: picks the moving board, then lays it on the face under
    /// the cursor. Returns true when the board moved.
    bool click(const InferQuery& query);

    Prompt prompt() const;

private:
    enum class Refusal { None, NotBoard, NotParallel };

    void clearPick();
    void pickSource(int face, const Vec3& point, const std::vector<int>& board);
    bool movingFace(int face) const;

    Document& document_;
    std::vector<int> movingFaces_;
    std::vector<int> movingVertices_;
    std::vector<Vec3> boundary_;
    BoardShape movingShape_;
    int sourceFace_ = -1;
    Vec3 sourcePoint_{0.0};
    int hoveredFace_ = -1;
    Vec3 hoverPoint_{0.0};
    bool hoverOnFace_ = false;
    bool ready_ = false;
    Vec3 delta_{0.0};
    Refusal refusal_ = Refusal::None;
    SnapHit snap_;
    std::vector<int> highlight_;
    std::vector<Vec3> preview_;
};

/// Offset: click a face, then drag its boundary in or out. The result is an
/// inner face plus a ring of quads between the two boundaries, all in the same
/// plane. Positive distances move the boundary outward.
class OffsetTool {
public:
    explicit OffsetTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    bool hasFace() const { return activeFace_ >= 0; }
    /// True while the offset just committed can still be corrected by typing.
    bool hasLastDistance() const { return hasLast_ && activeFace_ < 0; }
    int highlightFace() const { return activeFace_ >= 0 ? activeFace_ : hoveredFace_; }
    int hoveredFace() const { return hoveredFace_; }
    double distance() const { return distance_; }

    void hover(const InferQuery& query);
    bool click(const InferQuery& query);
    bool applyDistance(double distance);
    bool previewDistance(double distance);

    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;

private:
    void selectFace(const InferQuery& query);
    void measure(const InferQuery& query);
    void updatePreview();
    bool resizeLast(double distance);

    Document& document_;
    int hoveredFace_ = -1;
    int activeFace_ = -1;
    std::vector<Vec3> boundary_;
    Vec3 origin_{0.0};
    Vec3 outward_{0.0};
    double distance_ = 0.0;
    /// The offset just committed, kept until the next face pick or tool change
    /// so a typed distance can correct it.
    bool hasLast_ = false;
    int lastFace_ = -1;
    double lastDistance_ = 0.0;
    std::vector<Vec3> lastBoundary_;
    std::uint64_t lastRevision_ = 0;
    /// Hover refreshes also run on camera motion; measuring only after the
    /// pointer reaches a new screen point keeps a live offset from jumping.
    bool hasScreen_ = false;
    glm::dvec2 lastScreen_{0.0};
    std::vector<Vec3> preview_;
};

/// Fillet: click an edge, then move the mouse or type a radius to round the edge.
class FilletTool {
public:
    explicit FilletTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    bool hasEdge() const { return activeEdge_ >= 0; }
    int hoveredEdge() const { return hoveredEdge_; }
    int activeEdge() const { return activeEdge_; }
    double radius() const { return radius_; }

    void hover(const InferQuery& query);
    bool click(const InferQuery& query);
    bool applyRadius(double radius);
    bool previewRadius(double radius);

    const std::vector<Vec3>& previewLines() const { return preview_; }
    /// After a refused commit this is the sentence that says why, so the status
    /// line can explain a fillet that did not happen.
    Prompt prompt(Unit unit) const;

private:
    void selectEdge(const InferQuery& query);
    void measure(const InferQuery& query);
    void updatePreview();
    /// Fills `preview_` with the rounded strip the fillet at `edge` would build
    /// for `radius`. Shared by the live drag and the hover preview, so hovering
    /// can show the shape before the edge is even clicked.
    void buildPreview(int edge, double radius);

    Document& document_;
    int hoveredEdge_ = -1;
    int activeEdge_ = -1;
    Vec3 edgeStart_{0.0};
    Vec3 edgeEnd_{0.0};
    Vec3 TA_{0.0};
    double radius_ = 0.0;
    FilletRefusal refusal_ = FilletRefusal::None;
    /// Hover refreshes also run on camera motion; measuring only after the
    /// pointer reaches a new screen point keeps a live radius from jumping.
    bool hasScreen_ = false;
    glm::dvec2 lastScreen_{0.0};
    std::vector<Vec3> preview_;
};

/// Router bit names and starting settings for the bit catalog.
const char* routerBitName(RouterBitKind kind);
RouterBit defaultRouterBit(RouterBitKind kind);
/// True for the bearing-guided bits. The other bits ride a fence, so the
/// bearing-face cue has nothing to show and the switch is disabled.
bool routerBitHasBearing(RouterBitKind kind);
/// True for the bits whose cut can be set in from the edge: their profile
/// starts and ends on the reference face, so the same profile makes a groove
/// in that face when it is moved away from the edge.
bool routerBitCanInset(RouterBitKind kind);

/// Router: hover or click a straight convex edge and cut a router-bit profile
/// along it. The face the base rides on is the reference face; a bearing bit
/// also shows its bearing face. Tab (or a click on the adjacent face) swaps the
/// reference, [ and ] cycle bits, and the preview changes with the bit and its
/// depth before the cut is committed.
class RouterTool {
public:
    explicit RouterTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    const RouterBit& bit() const { return bit_; }
    void setBitKind(RouterBitKind kind);
    void cycleBitKind(int step);
    void setBearing(bool bearing);
    /// How far the cut sits in from the edge, across the reference face. Zero
    /// cuts at the edge; a larger value leaves a groove in the face.
    void setInset(double inset);
    bool previewDimensions(double size, double depth, double angleDegrees);

    /// The hovered edge and the two faces beside it. `referenceFace` is the
    /// face the router base rides on; `bearingFace` is the opposite face when
    /// the bit has a bearing, otherwise -1.
    bool hasEdge() const { return hoveredEdge_ >= 0; }
    int hoveredEdge() const { return hoveredEdge_; }
    int referenceFace() const { return referenceFace_; }
    int bearingFace() const { return bit_.bearing ? otherFace_ : -1; }
    int otherFace() const { return otherFace_; }
    const RouterRefusal& refusal() const { return refusal_; }

    void toggleReferenceFace();
    void hover(const InferQuery& query);
    bool click(const InferQuery& query);

    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;

private:
    void pick(const InferQuery& query);
    void updatePreview();
    bool canPreview() const;
    void clearHover();

    Document& document_;
    RouterBit bit_ = defaultRouterBit(RouterBitKind::RoundOver);
    int hoveredEdge_ = -1;
    int referenceFace_ = -1;
    int otherFace_ = -1;
    RouterRefusal refusal_ = RouterRefusal::None;
    bool hasScreen_ = false;
    glm::dvec2 lastScreen_{0.0};
    /// Where the router base sits along the hovered edge, under the cursor.
    Vec3 baseAnchor_{0.0};
    bool hasBaseAnchor_ = false;
    std::vector<Vec3> preview_;
};

/// The standard joints the Joint tool can cut. Groove is stopped inside the
/// face; the others are open along an edge, which is the kernel's open cut.
enum class JointPreset { Groove, Rabbet, Dado, HalfLap, Dovetail, Mortise, Tenon };

/// How many presets there are, for the tables indexed by `JointPreset`.
inline constexpr int kJointPresetCount = 7;

/// One gap between the joint's footprint and the face's edge, from the point on
/// the footprint's side to the point on the face's edge. The distance is drawn
/// where the gap is, so the placement can be aimed before the cut.
struct JointGap {
    Vec3 from{0.0};
    Vec3 to{0.0};
    double distance = 0.0;
};

/// The preset's English name, for prompts and the joints card.
const char* jointPresetName(JointPreset preset);

/// The dimensions a preset starts with, in metres. A half lap's width is 0,
/// meaning half the face it is cut into.
double jointDefaultWidth(JointPreset preset);
double jointDefaultDepth(JointPreset preset);

/// Single cuts are the existing presets; the repeated families lay out a whole
/// row across the board end and can cut the matching board's complement.
enum class JointFamily { Single, ThroughDovetail, BoxJoint };
inline constexpr int kJointFamilyCount = 3;

const char* jointFamilyName(JointFamily family);

/// Joint: hover a board face and click to cut a preset joint. The nearest face
/// edge gives the joint its direction and its open side; the hovered point says
/// where along the face it sits. Width and depth are remembered per preset and
/// can be typed as `width,depth`. The footprint and the cut's depth are
/// previewed before the cut, so the placement is visible first, and the tool
/// stays armed afterwards for the next joint on the board.
class JointTool {
public:
    explicit JointTool(Document& document);

    void activate();
    void cancel() { activate(); }

    JointPreset preset() const { return preset_; }
    /// Switches preset and restores the dimensions that preset was last left
    /// at, falling back to its default the first time.
    void setPreset(JointPreset preset);
    /// Steps through the presets in order, wrapping at either end.
    void cyclePreset(int step);

    JointFamily family() const { return family_; }
    void setFamily(JointFamily family);
    /// Multi-cut pattern settings. Count is the number of sockets on the
    /// primary board; widths are at the reference face; angle is the dovetail
    /// taper from the face normal; fitEvenly divides the face automatically.
    int patternCount() const { return count_; }
    double tailWidth() const { return tailWidth_; }
    double pinWidth() const { return pinWidth_; }
    double angleDegrees() const { return angleDegrees_; }
    bool fitEvenly() const { return fitEvenly_; }
    bool patternMode() const { return family_ != JointFamily::Single; }
    void setPatternCount(int count);
    void setFitEvenly(bool fitEvenly);
    bool previewPattern(int count, double tailWidth, double pinWidth, double angleDegrees,
                        double depth, bool fitEvenly);
    /// Mating-board mode: the next multi-family cut is the complementary half
    /// of the last pattern cut, at the same width, height and settings.
    bool mateMode() const { return mateMode_; }
    bool hasPrimaryCut() const { return hasPrimaryCut_; }
    /// The remembered primary pattern's settings. Mate mode uses these instead
    /// of the live fields, so the card can show what the mate will actually cut.
    int primaryPatternCount() const { return primaryCount_; }
    double primaryPatternTailWidth() const { return primaryTailWidth_; }
    double primaryPatternPinWidth() const { return primaryPinWidth_; }
    double primaryPatternAngleDegrees() const { return primaryAngle_; }
    bool primaryPatternFitEvenly() const { return primaryFitEvenly_; }
    /// True when mate mode can do something: a primary pattern cut exists in
    /// the current family. The card uses this to enable its Mate cut box.
    bool mateAvailable() const { return hasPrimaryCut_ && family_ == primaryFamily_; }
    /// Forgets the remembered primary pattern, e.g. after undo/redo or loading
    /// another document, so mate mode goes back to waiting for a fresh cut.
    void forgetPrimaryCut();
    /// Looks through the document for a repeated pattern cut already in the
    /// geometry (for instance in a saved project reopened in a new session) and
    /// restores the primary cut state from it, so its mate can still be cut.
    bool detectPrimaryCut();
    void setMateMode(bool on);
    void toggleMateMode() { setMateMode(!mateMode_); }
    /// The current pattern polygons in world space, empty for single cuts.
    const std::vector<std::vector<Vec3>>& patternPolygons() const { return patternPolygons_; }
    /// The face the current pattern is laid on. In mate mode this can differ
    /// from the hovered face: the tool finds the nearest matching face.
    int patternFace() const { return patternFace_; }
    /// True when the current pattern is cut all the way through its face's
    /// board (the perpendicular dovetail corner mate) instead of stopped.
    bool patternThrough() const { return patternThrough_; }

    double width() const { return width_; }
    double depth() const { return depth_; }
    bool hasFace() const { return face_ >= 0; }
    int face() const { return face_; }
    /// True when the placement snapped to the middle of the face, which is what
    /// a dado or groove usually wants.
    bool centered() const { return centered_; }

    /// Turns the reference edge by `step` around the face loop. The reference
    /// edge is the one a groove runs parallel to and a rabbet sits flush with,
    /// so on a square face turning it chooses the joint's direction. The choice
    /// holds while the cursor stays on that face.
    void turnReference(int step);

    void hover(const InferQuery& query);
    /// Cuts the joint at the hovered point. True when the model changed.
    bool click(const InferQuery& query);

    /// Sets the dimensions for the preview without cutting. `width` may be 0
    /// for a half lap, which asks for half the face's width.
    bool previewDimensions(double width, double depth);
    /// Cuts at the hovered point with the current dimensions.
    bool applyDimensions();

    const SnapHit& snap() const { return snap_; }
    const std::vector<Vec3>& previewLines() const { return preview_; }
    /// The cut's walls and floor: pairs of points from each footprint corner
    /// down by the joint's depth, then the floor outline, so how deep the cut
    /// goes is visible before it is committed.
    const std::vector<Vec3>& depthPreviewLines() const { return depthPreview_; }
    /// The cut's walls and floor as triangles, for the translucent preview
    /// fill that makes the hidden cavity read as a volume inside the board.
    const std::vector<Vec3>& depthPreviewFaces() const { return depthPreviewFaces_; }
    /// The gaps beside the previewed footprint, one for each side of the face
    /// the joint leaves free. Empty when there is no footprint.
    const std::vector<JointGap>& gaps() const { return gaps_; }
    Prompt prompt(Unit unit) const;

private:
    /// Builds the footprint on `face` for the current preset. Empty when the
    /// face has an opening or the footprint does not fit on it. Fills `gaps`
    /// with the clear space on each side of the footprint when it is not null.
    std::vector<Vec3> footprint(int face, const Vec3& point,
                                std::vector<JointGap>* gaps = nullptr) const;
    bool cut(const Vec3& point);
    /// Builds the pattern polygons for a multi-family cut on `face`, using the
    /// face's nearest or turned reference edge. Empty on refusal.
    std::vector<std::vector<Vec3>> patternAt(int face, const Vec3& point);
    bool cutPattern(const Vec3& point);
    void updatePreview();
    /// Files the current width and depth under the current preset.
    void rememberDimensions();

    Document& document_;
    JointPreset preset_ = JointPreset::Rabbet;
    JointFamily family_ = JointFamily::Single;
    double width_ = 0.012;
    double depth_ = 0.012;
    int count_ = 4;
    double tailWidth_ = 0.012;
    double pinWidth_ = 0.012;
    double angleDegrees_ = 10.0;
    bool fitEvenly_ = true;
    bool mateMode_ = false;
    bool hasPrimaryCut_ = false;
    JointFamily primaryFamily_ = JointFamily::ThroughDovetail;
    double primaryWidth_ = 0.0;
    double primaryHeight_ = 0.0;
    int primaryCount_ = 4;
    double primaryTailWidth_ = 0.012;
    double primaryPinWidth_ = 0.012;
    double primaryAngle_ = 10.0;
    bool primaryFitEvenly_ = true;
    double primaryStart_ = 0.0;
    /// The primary sockets as laid out in the face frame, so the complement can
    /// be built even when the primary cut was recovered from saved geometry
    /// rather than remembered from this session's cut.
    std::vector<JointPatternPiece> primaryPieces_;
    /// The pieces of the pattern generated by the last patternAt call.
    std::vector<JointPatternPiece> patternPieces_;
    /// The primary cut's world frame, face and group, used to find and orient a
    /// matching mating face automatically.
    Vec3 primaryAlong3_{0.0};
    Vec3 primaryInward3_{0.0};
    Vec3 primaryNormal3_{0.0};
    Vec3 primaryAnchor3_{0.0};
    int primaryFaceId_ = -1;
    int primaryGroup_ = -1;
    /// The face and world frame the current preview pattern used.
    int patternFace_ = -1;
    int patternFaceId_ = -1;
    Vec3 patternAlong3_{0.0};
    Vec3 patternInward3_{0.0};
    Vec3 patternNormal3_{0.0};
    Vec3 patternAnchor3_{0.0};
    std::vector<std::vector<Vec3>> patternPolygons_;
    JointPatternRefusal patternRefusal_ = JointPatternRefusal::None;
    bool patternMismatch_ = false;
    bool patternThrough_ = false;
    /// True when the last patternAt call laid its pieces out in the existing
    /// primary's board frame, so the cut adds to that primary pattern rather
    /// than replacing it (custom tails cut one by one on the same end face).
    bool patternExtendsPrimary_ = false;
    /// Face spans and row start recorded by the last patternAt call, for
    /// remembering the primary board and matching a mate to it.
    mutable double patternWidth_ = 0.0;
    mutable double patternHeight_ = 0.0;
    double patternStart_ = 0.0;
    /// The width and depth each preset was last left at, indexed by preset, so
    /// switching preset and back keeps a typed size instead of the default.
    std::array<double, kJointPresetCount> presetWidth_{};
    std::array<double, kJointPresetCount> presetDepth_{};
    int face_ = -1;
    Vec3 point_{0.0};
    SnapHit snap_;
    PushPullRefusal refusal_ = PushPullRefusal::None;
    /// The footprint itself did not fit, rather than the kernel refusing it.
    bool tooBig_ = false;
    bool centered_ = false;
    /// A joint direction chosen with the arrow keys: the edge's along and
    /// inward directions, and the face they were chosen on by stable id. Kept
    /// as directions rather than an edge index, because a cut this tool makes
    /// rebuilds the loop that index would have pointed into.
    bool hasReference_ = false;
    Vec3 referenceAlong_{0.0};
    Vec3 referenceInward_{0.0};
    int referenceFaceId_ = -1;
    /// The edge the last footprint used, so another turn steps from the one on
    /// screen even when it was picked as the nearest.
    mutable int resolvedEdge_ = -1;
    std::vector<Vec3> preview_;
    std::vector<Vec3> depthPreview_;
    std::vector<Vec3> depthPreviewFaces_;
    std::vector<JointGap> gaps_;
};

/// The stock sizes the quick Add Board tool offers: lumber named by its nominal
/// size at dressed dimensions in metres, then plywood sheets at 1220 x 2440 mm.
enum class BoardPreset {
    OneByTwo,
    OneByThree,
    OneByFour,
    OneBySix,
    TwoByTwo,
    TwoByThree,
    TwoByFour,
    TwoBySix,
    FourByFour,
    Plywood12,
    Plywood18,
    Plywood25
};

inline constexpr int kBoardPresetCount = 12;

const char* boardPresetName(BoardPreset preset);
/// Dressed thickness (the first number) and width (the second), in metres.
double boardPresetThickness(BoardPreset preset);
double boardPresetWidth(BoardPreset preset);
/// Sheet presets (plywood) also have a fixed length; 0 for lumber, whose
/// length is typed or previewed as usual.
double boardPresetLength(BoardPreset preset);

/// Add Board: hover the ground or a face for a live box preview, click to place
/// a grouped board there, type a length to resize it, and use [ ] to cycle the
/// stock size. The board runs along +X from the clicked near end, centered on
/// the click across its width, and sits on the snapped point.
class BoardTool {
public:
    explicit BoardTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    BoardPreset preset() const { return preset_; }
    void setPreset(BoardPreset preset);
    void cyclePreset(int step);
    double thickness() const;
    double width() const;
    double length() const { return length_; }

    bool hasPoint() const { return hasPoint_; }
    const Vec3& point() const { return point_; }
    const SnapHit& snap() const { return snap_; }

    void setStockLengthSnap(bool on) { stockLengthSnap_ = on; }
    bool stockLengthSnap() const { return stockLengthSnap_; }

    void hover(const InferQuery& query);
    bool click(const InferQuery& query);
    bool previewLength(double length);
    /// Resizes the preview and places the board at the current hover point.
    bool applyLength(double length);

    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;

private:
    void updatePreview();
    bool place();

    Document& document_;
    BoardPreset preset_ = BoardPreset::TwoByFour;
    double length_ = 1.2;
    bool stockLengthSnap_ = false;
    bool hasPoint_ = false;
    Vec3 point_{0.0};
    SnapHit snap_;
    std::vector<Vec3> preview_;
};

/// Rotate: pivot point, then an angle around the vertical axis (typed in
/// degrees), applied to the selected faces, edges, or vertices.
class RotateTool {
public:
    explicit RotateTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    void setSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                      const std::vector<int>& vertices,
                      const std::vector<int>& segments = {},
                      const std::vector<int>& instances = {});
    const std::vector<int>& faces() const { return faces_; }
    const std::vector<int>& edges() const { return edges_; }
    const std::vector<int>& vertices() const { return vertexIndices_; }
    const std::vector<int>& segments() const { return segmentIndices_; }
    const std::vector<int>& instances() const { return instanceIds_; }

    bool hasPivot() const { return hasPivot_; }
    const Vec3& pivot() const { return pivot_; }
    /// Rotation axis, chosen from the edge or face under the pivot click; the
    /// vertical axis when the click lands in empty space.
    const Vec3& axis() const { return axis_; }
    double angle() const { return angle_; }
    int hoveredFace() const { return hoveredFace_; }
    int hoveredEdge() const { return hoveredEdge_; }
    int hoveredVertex() const { return hoveredVertex_; }
    int hoveredSegment() const { return hoveredSegment_; }
    int hoveredInstance() const { return hoveredInstance_; }
    SelectionKind hoveredKind() const { return hoveredKind_; }

    void hover(const InferQuery& query);
    bool click(const InferQuery& query);
    /// Rotates by `radians` around the vertical axis through the pivot.
    bool applyAngle(double radians);
    bool previewAngle(double radians);

    /// Alt leaves the source where it is and places a rotated copy. The tool
    /// has no Qt, so the viewport hands the modifier state over.
    void setCopyModifier(bool on) { copyModifier_ = on; }
    bool copying() const
    {
        return copyModifier_ && (!faces_.empty() || !instanceIds_.empty() || !edges_.empty() ||
                                 !segmentIndices_.empty());
    }
    /// True right after a rotated copy was committed, while typing `*N` can
    /// repeat it into a polar array around the same pivot and axis.
    bool canArray() const { return arrayAvailable_; }
    static constexpr int kMaxArrayCount = 1000;
    /// Repeats the last rotated copy into `totalCount` evenly spaced copies
    /// (including it) as one undo step.
    bool applyArray(int totalCount);
    /// Shows (or with a count below 2 clears) ghost outlines for the pending
    /// array while the measurements box is being typed.
    bool previewArray(int totalCount);
    void clearArrayPreview();

    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;

private:
    void updatePreview();
    void clearArrayState();

    Document& document_;
    std::vector<int> faces_;
    std::vector<int> edges_;
    std::vector<int> vertexIndices_;
    std::vector<int> segmentIndices_;
    std::vector<int> instanceIds_;
    std::vector<int> movingVertexIndices_;
    std::vector<Vec3> boundary_;
    Vec3 pivot_{0.0};
    Vec3 cursor_{0.0};
    Vec3 axis_{0.0, 0.0, 1.0};
    bool hasPivot_ = false;
    double angle_ = 0.0;
    int hoveredFace_ = -1;
    int hoveredEdge_ = -1;
    int hoveredVertex_ = -1;
    int hoveredSegment_ = -1;
    int hoveredInstance_ = -1;
    SelectionKind hoveredKind_ = SelectionKind::None;
    /// Hover refreshes also run on camera motion; measuring only after the
    /// pointer reaches a new screen point keeps a live angle from jumping.
    bool hasScreen_ = false;
    glm::dvec2 lastScreen_{0.0};
    bool copyModifier_ = false;
    bool arrayAvailable_ = false;
    int arrayPreviewCount_ = 0;
    std::vector<int> arrayFaces_;
    std::vector<int> arrayInstances_;
    std::vector<int> arraySegments_;
    Vec3 arrayPivot_{0.0};
    Vec3 arrayAxis_{0.0, 0.0, 1.0};
    double arrayStep_ = 0.0;
    std::vector<Vec3> preview_;
};

/// Why the last scale attempt was refused, for the prompt's explanation.
enum class ScaleRefusal { None, NoSelection, InvalidFactor, NoChange, NonPlanar, NoAxis };

/// Scale: a pivot, then a reference point that defines the original size, then
/// a target point (or a typed factor) that defines the new size. Uniform, so a
/// face stays planar and a solid stays similar.
class ScaleTool {
public:
    explicit ScaleTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    void setSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                      const std::vector<int>& vertices,
                      const std::vector<int>& segments = {},
                      const std::vector<int>& instances = {});
    const std::vector<int>& faces() const { return faces_; }
    const std::vector<int>& edges() const { return edges_; }
    const std::vector<int>& vertices() const { return vertexIndices_; }
    const std::vector<int>& segments() const { return segmentIndices_; }
    const std::vector<int>& instances() const { return instanceIds_; }

    bool hasPivot() const { return hasPivot_; }
    bool hasReference() const { return hasReference_; }
    const std::vector<int>& movingVertices() const { return movingVertexIndices_; }
    /// The selection outline as paired endpoints, including transformed copies
    /// of linked placements. Used to place the scale handles around it.
    const std::vector<Vec3>& boundary() const { return boundary_; }
    const Vec3& pivot() const { return pivot_; }
    /// X multiplier; the mouse path scales uniformly, typed input can set all
    /// three axes.
    double factor() const { return factors_.x; }
    const Vec3& factors() const { return factors_; }
    int hoveredFace() const { return hoveredFace_; }
    int hoveredEdge() const { return hoveredEdge_; }
    int hoveredVertex() const { return hoveredVertex_; }
    int hoveredSegment() const { return hoveredSegment_; }
    int hoveredInstance() const { return hoveredInstance_; }
    SelectionKind hoveredKind() const { return hoveredKind_; }
    /// The snap the pivot/reference point landed on, for the on-canvas marker.
    const SnapHit& snap() const { return snap_; }
    /// True while a handle drag is active (handle axis and span are known).
    bool handleMode() const { return handleActive_; }
    int handleAxis() const { return handleAxis_; }
    double handleSpan() const { return handleSpan_; }
    /// The resulting size along the active axis (handle mode) or of the
    /// reference span (click flow); zero when no size is established yet.
    double currentSize() const;
    ScaleRefusal refusal() const { return refusal_; }
    /// Grid step used as the last-resort snap for unsnapped points.
    void setGridStep(double step) { gridStep_ = step; }

    /// Parses typed input in handle mode. A single number with a trailing `x`
    /// (for example `1.5x`) is a factor; anything else is an absolute target
    /// size in the project unit, with or without a unit suffix (`900` or
    /// `900mm`). Returns false when the text is neither.
    static bool parseHandleTyped(const std::string& text, Unit unit, bool* isLength,
                                 double* value);

    void hover(const InferQuery& query);
    bool click(const InferQuery& query);
    bool applyFactor(double factor);
    bool previewFactor(double factor);
    /// Scales by separate X, Y and Z multipliers.
    bool applyFactors(const Vec3& factors);
    bool previewFactors(const Vec3& factors);

    /// Handle drag: fix the pivot at the opposite side of the bounding box and
    /// preview/commit a one-axis factor. `axis` and `span` name the full box
    /// extent in that axis (the handle and its opposite pivot), so a typed
    /// absolute size can turn into a factor.
    bool beginHandle(const Vec3& pivot, int axis = -1, double span = 0.0);
    bool previewHandleFactor(int axis, double factor);
    /// Previews an absolute target size along the active handle axis.
    bool previewHandleLength(double targetLength);
    bool commitHandle();
    /// Previews and commits an absolute target size along the active handle axis.
    bool applyHandleLength(double targetLength);

    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;

private:
    void updatePreview();
    double handleSpanFromBoundary(int axis) const;
    void resetTransformState();

    Document& document_;
    std::vector<int> faces_;
    std::vector<int> edges_;
    std::vector<int> vertexIndices_;
    std::vector<int> segmentIndices_;
    std::vector<int> instanceIds_;
    std::vector<int> movingVertexIndices_;
    std::vector<Vec3> boundary_;
    Vec3 pivot_{0.0};
    Vec3 cursor_{0.0};
    bool hasPivot_ = false;
    bool hasReference_ = false;
    double referenceDistance_ = 0.0;
    Vec3 factors_{1.0, 1.0, 1.0};
    int hoveredFace_ = -1;
    int hoveredEdge_ = -1;
    int hoveredVertex_ = -1;
    int hoveredSegment_ = -1;
    int hoveredInstance_ = -1;
    SelectionKind hoveredKind_ = SelectionKind::None;
    /// Hover refreshes also run on camera motion; measuring only after the
    /// pointer reaches a new screen point keeps a live factor from jumping.
    bool hasScreen_ = false;
    glm::dvec2 lastScreen_{0.0};
    SnapHit snap_;
    bool handleActive_ = false;
    int handleAxis_ = -1;
    double handleSpan_ = 0.0;
    double gridStep_ = 0.0;
    ScaleRefusal refusal_ = ScaleRefusal::None;
    std::vector<Vec3> preview_;
};

/// Tape Measure: click two points to read the distance and leave a guide line
/// between them. Holding Ctrl on the second click keeps the span, so moving the
/// cursor off the line and clicking again stores the measurement as a dimension;
/// Escape then keeps the guide and drops the pending dimension. A plain second
/// click is exactly the old two-click measurement, with nothing left pending.
class TapeMeasureTool {
public:
    explicit TapeMeasureTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    bool hasStart() const { return hasStart_; }
    const Vec3& start() const { return start_; }
    double distance() const { return hasStart_ && snap_.valid
                                        ? glm::length(snap_.point - start_)
                                        : 0.0; }
    double measured() const { return measured_; }

    /// Whether the next completed measurement keeps its span so a dimension can
    /// be pulled out of it. The shell sets this from Ctrl when the tape clicks;
    /// left false, the tool measures and resets like it always did.
    void setKeepDimension(bool on) { keepDimension_ = on; }

    /// True between a Ctrl second click and the click that places the dimension.
    bool hasSpan() const { return hasSpan_; }
    /// The pending dimension's lift off the measured segment, zero until the
    /// cursor leaves the line.
    const Vec3& dimensionOffset() const { return dimensionOffset_; }
    /// Whether the cursor is far enough off the line for the dimension to be
    /// placed. A click on the span itself only re-measures from there.
    bool dimensionPlaceable() const { return dimensionPlaceable_; }

    void hover(const InferQuery& query);
    bool click(const InferQuery& query);

    const SnapHit& snap() const { return snap_; }
    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;

private:
    Document& document_;
    SnapHit snap_;
    Vec3 start_{0.0};
    ShapePlane placementPlane_;
    bool hasStart_ = false;
    bool keepDimension_ = false;
    bool hasSpan_ = false;
    Vec3 spanStart_{0.0};
    Vec3 spanEnd_{0.0};
    Vec3 dimensionOffset_{0.0};
    bool dimensionPlaceable_ = false;
    double measured_ = 0.0;
    std::vector<Vec3> preview_;
};

/// Dragging a placed dimension. The line itself changes the lift, keeping the
/// dimension parallel to its span; an end is re-anchored where the cursor snaps,
/// and its lift is turned to stay across the new span. Nothing is written to the
/// document until `commit`, so the whole drag is one undo step and `cancel`
/// leaves the model exactly as it was.
class DimensionEditTool {
public:
    enum class Part { None, Line, AnchorA, AnchorB };

    explicit DimensionEditTool(Document& document) : document_(document) {}

    /// Grabs dimension `index` by `part`. False when the index or the part does
    /// not name an editable dimension.
    bool begin(int index, Part part);
    bool active() const { return active_; }
    int index() const { return index_; }
    Part part() const { return part_; }

    /// Follows the cursor and updates the candidate. False when the candidate did
    /// not change: the line stays put when the cursor is on the span, and an end
    /// only moves onto a real snap, so it cannot let go of the model.
    bool hover(const InferQuery& query);

    /// The dimension as the drag would leave it.
    const Dimension& candidate() const { return candidate_; }

    /// Writes the candidate as one undo step. False when nothing changed or the
    /// candidate is degenerate.
    bool commit();
    void cancel();

private:
    Document& document_;
    int index_ = -1;
    Part part_ = Part::None;
    bool active_ = false;
    Dimension candidate_{};
};

/// Protractor: click the corner of the angle, click a point along the first
/// edge, then move to read the angle to the second edge. The angle is measured
/// in the plane of the face under the corner (the ground when there is none),
/// so a mitre on a tilted board reads its true angle. A third click finishes
/// the reading, which the status line keeps like the tape measure keeps its
/// length, and leaves the second edge as a dashed guide through the corner:
/// reference geometry that snaps for the next drawing and never cuts the model.
class ProtractorTool {
public:
    explicit ProtractorTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    bool hasPivot() const { return hasPivot_; }
    bool hasBase() const { return hasBase_; }
    const Vec3& pivot() const { return pivot_; }
    const Vec3& basePoint() const { return basePoint_; }
    /// Normal of the plane the angle is measured in: the face under the first
    /// click, or the ground.
    const Vec3& normal() const { return plane_.normal; }
    /// Angle between the first edge and the cursor's edge, 0 to pi. Zero until
    /// both directions exist in the plane.
    double angle() const;
    /// The angle the last finished measurement left.
    double measured() const { return measured_; }

    void hover(const InferQuery& query);
    /// First click the corner, the second a point on the first edge, the third
    /// finishes the reading and leaves its angle as a dashed guide. Returns true
    /// only from that third click, when the guide was added.
    bool click(const InferQuery& query);

    const SnapHit& snap() const { return snap_; }
    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;

private:
    /// Direction from the pivot to `point`, flattened into the measuring plane.
    bool directionTo(const Vec3& point, Vec3* direction) const;
    void updatePreview();

    Document& document_;
    SnapHit snap_;
    ShapePlane plane_;
    Vec3 pivot_{0.0};
    Vec3 basePoint_{0.0};
    Vec3 baseDirection_{0.0};
    Vec3 cursorDirection_{0.0};
    double baseRadius_ = 0.0;
    bool hasPivot_ = false;
    bool hasBase_ = false;
    bool directionValid_ = false;
    double measured_ = 0.0;
    std::vector<Vec3> preview_;
};

/// Text: the first click places the point being labelled and the second places
/// the far end of the line, which is where the text goes. That line is kept as
/// the label's leader, so the text can stand clear of the geometry it names. A
/// second click on the point itself, or typing into the measurements box after
/// one click, places a plain label on the point. Labels are screen-facing.
class TextTool {
public:
    explicit TextTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    bool hasAnchor() const { return hasAnchor_; }
    bool hasLine() const { return hasLine_; }
    const Vec3& anchor() const { return anchor_; }
    const Vec3& lineEnd() const { return lineEnd_; }
    /// Where the label is written: the end of the line, or the point itself when
    /// the drag had no length.
    const Vec3& labelPosition() const { return hasLine_ ? lineEnd_ : anchor_; }

    void hover(const InferQuery& query);
    /// The first click places the anchor, the second the line's far end — which
    /// is where the text will be typed. Always returns false: the document is
    /// edited when the text is set, not when the point is chosen.
    bool click(const InferQuery& query);
    /// Places the label at `labelPosition()`. Empty text is refused.
    bool setText(const std::string& text);
    /// Forgets the point and the line without placing anything.
    void clearPending();

    const SnapHit& snap() const { return snap_; }
    Prompt prompt() const;

private:
    Document& document_;
    SnapHit snap_;
    Vec3 anchor_{0.0};
    Vec3 lineEnd_{0.0};
    bool hasAnchor_ = false;
    bool hasLine_ = false;
};

/// Eraser: click a face or a line drawn in empty space to remove it. Faces lose
/// the edges only they used, so a surface is left open rather than corrupted.
/// A linked placement is one object and is removed as a placement, leaving its
/// shared definition and other copies alone.
class EraserTool {
public:
    explicit EraserTool(Document& document) : document_(document) {}

    void activate();
    void cancel();

    void hover(const InferQuery& query);
    bool click(const InferQuery& query);

    /// A press starts a stroke and a release finishes it. Everything the stroke
    /// passes over is marked and stays marked until the release removes it all
    /// as one undo step, so a click is a stroke of one sample.
    void beginStroke(const InferQuery& query);
    void strokeTo(const InferQuery& query);
    bool endStroke();
    void cancelStroke();
    bool stroking() const { return stroking_; }

    /// The face is only tinted when nothing drawn over it is under the cursor:
    /// erasing an edge, a drawn line, a guide, or a label does not remove the
    /// face behind it. During a stroke every marked face is tinted.
    int highlightFace() const {
        return hoveredMeshEdge_ >= 0 || hoveredLooseEdge_ >= 0 || hoveredGuide_ >= 0 ||
                       hoveredText_ >= 0 || hoveredDimension_ >= 0 || hoveredPoint_ >= 0 ||
                       hoveredInstance_ >= 0
                   ? -1
                   : hoveredFace_;
    }
    /// Every face the eraser has marked, plus the one under the pointer, for the
    /// highlight pass.
    std::vector<int> highlightFaces() const;
    int hoveredMeshEdge() const { return hoveredMeshEdge_; }
    int hoveredLooseEdge() const { return hoveredLooseEdge_; }
    int hoveredGuide() const { return hoveredGuide_; }
    int hoveredText() const { return hoveredText_; }
    int hoveredDimension() const { return hoveredDimension_; }
    int hoveredPoint() const { return hoveredPoint_; }
    int hoveredInstance() const { return hoveredInstance_; }
    bool faceMarked(int face) const;
    bool meshEdgeMarked(int edge) const;
    bool guideMarked(int guide) const;
    bool instanceMarked(int instance) const;
    const std::vector<int>& markedFaces() const { return markedFaces_; }
    const std::vector<int>& markedPoints() const { return markedPoints_; }
    const std::vector<int>& markedTexts() const { return markedTexts_; }
    const std::vector<int>& markedGuides() const { return markedGuides_; }
    const std::vector<int>& markedDimensions() const { return markedDimensions_; }
    const std::vector<int>& markedInstances() const { return markedInstances_; }
    int markedCount() const {
        return static_cast<int>(markedFaces_.size() + markedMeshEdges_.size() +
                                markedLooseEdges_.size() + markedGuides_.size() +
                                markedTexts_.size() + markedDimensions_.size() +
                                markedPoints_.size() + markedInstances_.size());
    }
    /// The edges, lines and guides the eraser has marked, drawn like a tool
    /// preview so the user can see what is about to go before letting go.
    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;

private:
    void findTarget(const InferQuery& query);
    /// Adds the currently hovered target to the stroke's marks.
    void markCurrent();
    /// Rebuilds the preview from the marks plus the current hover.
    void syncPreview();
    void clearMarks();

    Document& document_;
    int hoveredFace_ = -1;
    int hoveredMeshEdge_ = -1;
    int hoveredLooseEdge_ = -1;
    int hoveredGuide_ = -1;
    int hoveredText_ = -1;
    int hoveredDimension_ = -1;
    int hoveredPoint_ = -1;
    int hoveredInstance_ = -1;
    bool stroking_ = false;
    bool hasStrokeScreen_ = false;
    glm::dvec2 lastStrokeScreen_{0.0};
    std::vector<int> markedFaces_;
    std::vector<int> markedMeshEdges_;
    std::vector<int> markedLooseEdges_;
    std::vector<int> markedGuides_;
    std::vector<int> markedTexts_;
    std::vector<int> markedDimensions_;
    std::vector<int> markedPoints_;
    std::vector<int> markedInstances_;
    std::vector<Vec3> markedPreview_;
    std::vector<Vec3> hoverPreview_;
    std::vector<Vec3> preview_;
};

/// Paint: the fill tool. Click a face to give it the palette's active material;
/// a colour clears any finish and a finish clears any colour, so the face shows
/// exactly the swatch that was chosen. Outside a component edit, a click on a
/// component fills every face of its definition; inside the edit it fills only
/// the face clicked. The material is set by the shell from the materials panel,
/// not by the tool, so the tool stays Qt-free.
class PaintTool {
public:
    explicit PaintTool(Document& document) : document_(document) {}

    void activate();
    void cancel() { activate(); }

    void setMaterial(const Material& material) { material_ = material; }
    const Material& material() const { return material_; }

    void hover(const InferQuery& query);
    /// Fills the face or component under the cursor. Returns true when the
    /// model changed.
    bool click(const InferQuery& query);

    /// The face the tool would fill: the one under the cursor.
    int highlightFace() const { return hoveredFace_; }
    Prompt prompt() const;

private:
    void findFace(const InferQuery& query);

    Document& document_;
    Material material_;
    int hoveredFace_ = -1;
};

/// Push/pull: click a face, move along its normal, then click again or type a
/// distance. The face keeps its outward normal, so the result is an open box:
/// the moved face plus a side wall on every boundary edge.
class PushPullTool {
public:
    explicit PushPullTool(Document& document) : document_(document) {}

    void activate();
    void cancel();

    bool hasFace() const { return activeFace_ >= 0; }
    /// Face to tint: the one being pulled, or the one under the cursor.
    int highlightFace() const { return activeFace_ >= 0 ? activeFace_ : hoveredFace_; }
    int hoveredFace() const { return hoveredFace_; }

    /// Ctrl held: build a new volume standing on the face instead of moving the
    /// face and dragging its neighbours along. The choice latches when a face is
    /// selected, so the key can be released during the drag; pressing Ctrl again
    /// mid-pull still turns it on.
    void setCreateNew(bool createNew);
    bool createNew() const { return createNew_; }

    void hover(const InferQuery& query);
    bool click(const InferQuery& query);
    /// Commits the pending push/pull, or rebuilds the one just finished at
    /// `distance` when no face is selected.
    bool applyDistance(double distance);
    /// Moves the preview by `distance` without committing the push/pull.
    bool previewDistance(double distance);
    /// True while the last committed push/pull can still be retyped.
    bool hasLastDistance() const { return hasLast_ && activeFace_ < 0; }

    double offset() const { return offset_; }
    /// The world point on the moving face plane that the drag is measured
    /// against at the current preview offset. A camera pan can anchor on it so
    /// the preview stays with the pointer while the view slides. Returns false
    /// when no face is being pulled.
    bool previewPoint(Vec3* point) const;
    /// Why the last attempt did nothing, for the status line.
    PushPullRefusal refusal() const { return refusal_; }
    /// Face whose plane the push/pull is currently snapping to, or -1.
    int targetFace() const { return targetFace_; }
    const std::vector<Vec3>& previewLines() const { return preview_; }
    Prompt prompt(Unit unit) const;

private:
    void selectFace(const InferQuery& query);
    /// Moves the free cursor offset to the cursor's projection onto the
    /// normal's screen line, or by the cursor's step from `from` when a typed
    /// distance is still holding the drag, at this view's scale and depth.
    void measure(const InferQuery& query, const glm::dvec2& from, bool absolute);
    /// Screen pixels per metre of the face normal at `offset`, from the current
    /// camera. The direction is the normal's projected direction; the length
    /// carries the perspective depth of the preview point.
    bool screenDerivative(const InferQuery& query, double offset,
                          glm::dvec2* derivative) const;
    /// Writes the point on the face's original plane whose offset copy sits
    /// under the cursor ray at `offset`. The preview geometry is the boundary
    /// translated by `offset` and does not move; this only keeps the drag
    /// reference with the pointer through camera moves and sideways pointer
    /// motion instead of leaving a permanent screen-space gap.
    bool anchorOriginAtCursor(const InferQuery& query, double offset, Vec3* origin) const;
    /// If the cursor is over another face parallel to the moving face, returns
    /// the distance that brings the moving face onto that face's plane.
    bool measureToFace(const InferQuery& query, double* distance);
    /// Snaps the free cursor offset onto the plane of a parallel face when the
    /// drag comes within a few pixels of it, so an extrusion can be matched to
    /// the height of a neighbouring one without pointing at it.
    void snapToParallelPlane(const InferQuery& query);
    void updatePreview();
    bool resizeLast(double distance);

    Document& document_;
    int hoveredFace_ = -1;
    int activeFace_ = -1;
    int targetFace_ = -1;
    std::vector<Vec3> boundary_;
    /// Measurement origin on the face's original plane. It stays on the
    /// clicked point's normal line while the pointer drags, so the pull's distance
    /// is path-independent; a camera gesture re-bases it under the pointer so
    /// the drag resumes on the new view's normal line.
    Vec3 origin_{0.0};
    /// The same plane point under the cursor, whose offset copy is the point the
    /// preview and any camera pan are anchored on. This follows sideways pointer
    /// motion without moving the measured distance or the preview boundary.
    Vec3 cursorOrigin_{0.0};
    Vec3 normal_{0.0, 0.0, 1.0};
    /// The distance the cursor asks for before any snapping. Keeping it apart
    /// from the snapped `offset_` lets the preview leave a snap without drifting:
    /// the free measurement keeps following the pointer while the snap holds it.
    double cursorOffset_ = 0.0;
    /// The distance shown in the preview and committed on click: the free
    /// measurement unless a target face or parallel plane is snapping it.
    double offset_ = 0.0;
    bool createNew_ = false;
    bool hasScreen_ = false;
    /// The cursor position measuring starts from: the click that selected the
    /// face, then wherever the last hover left it.
    glm::dvec2 lastScreen_{0.0};
    /// A typed distance is a chosen pull, not a cursor position; until the pull
    /// commits, pointer motion carries on from that distance by its step.
    bool typedDistance_ = false;
    /// The just-finished push/pull, kept until the next click or tool change, so
    /// typed distances can retarget it. Undoing its own step and re-extruding
    /// the same face keeps the result one undo step.
    bool hasLast_ = false;
    int lastFace_ = -1;
    double lastDistance_ = 0.0;
    bool lastAsNew_ = false;
    PushPullRefusal refusal_ = PushPullRefusal::None;
    std::vector<Vec3> lastBoundary_;
    Vec3 lastNormal_{0.0, 0.0, 1.0};
    std::uint64_t lastRevision_ = 0;
    std::vector<Vec3> preview_;
};

}  // namespace wb
