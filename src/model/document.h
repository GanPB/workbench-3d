#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "camera.h"
#include "kernel/mesh.h"

namespace wb {

/// What the user has picked. It lives in the document so undo can put it back:
/// after an undo the mesh is restored exactly as it was when the selection was
/// made, so the indices it holds still refer to the same entities.
struct Selection {
    std::vector<int> faces;
    std::vector<int> edges;
    std::vector<int> vertices;
    std::vector<int> points;
    /// Lines drawn outside any face, by index into `Document::looseEdges()`.
    /// A line drawn on a face without reaching its boundary stays loose, so
    /// this is how the user can still pick it back up and delete it.
    std::vector<int> segments;
    /// Labels, by index into `Document::texts()`. A label has no geometry of its
    /// own, so this is the only way to pick one and delete it.
    std::vector<int> texts;
    /// Tape-measure and protractor guides, by index into `Document::guides()`. A
    /// guide is reference geometry, but it is still a line the user put on the
    /// canvas, so
    /// it can be picked and deleted like a drawn line.
    std::vector<int> guides;
    /// Measured dimensions, by index into `Document::dimensions()`. Like a
    /// label, a dimension has no pickable geometry of its own in the mesh, so
    /// this is how one is selected and deleted.
    std::vector<int> dimensions;
    /// Linked component placements, by stable component-instance id. Selecting
    /// a placement selects the copy itself, not the definition's faces, so
    /// moving or deleting it leaves the definition and other copies alone.
    std::vector<int> instances;

    bool empty() const
    {
        return faces.empty() && edges.empty() && vertices.empty() && points.empty() &&
               segments.empty() && texts.empty() && guides.empty() && dimensions.empty() &&
               instances.empty();
    }
    void clear()
    {
        faces.clear();
        edges.clear();
        vertices.clear();
        points.clear();
        segments.clear();
        texts.clear();
        guides.clear();
        dimensions.clear();
        instances.clear();
    }
};

/// The edges of the curve that `halfEdge` belongs to, as half-edge indices.
///
/// Circles and arcs are stored as plain runs of short edges. A run counts as
/// one curve when the hard edges join end to end through vertices that carry
/// exactly those two hard edges, every join turns the same way, and each turn
/// is gentle but not straight. Soft edges are ignored, so a cylinder wall's
/// vertical seams do not cut the circle around its cap. Another edge meeting a
/// vertex (a crossing line, or a split) stops the run there: a split circle is
/// one run per arc. A run shorter than a handful of segments is an ordinary
/// edge chain, and returns `{halfEdge}`.
std::vector<int> curveEdgeRun(const Mesh& mesh, int halfEdge);

/// The curve edges reached from `seeds` that are not already in `seeds`. It
/// builds the curve lookup once for the whole list, so box selection on a
/// many-edged cut board does not rebuild it for every edge.
std::vector<int> curveEdgeRunParts(const Mesh& mesh, const std::vector<int>& seeds);

/// True when the boundary loop of `face` is one closed curve: at least six
/// hard edges, every join gentle and turning the same way. It reads the face's
/// own loop, so another edge touching a rim vertex (a drawn line left outside
/// the circle) does not split the loop. A half circle, whose loop includes the
/// straight diameter, is not a closed curve.
bool faceBoundaryIsClosedCurve(const Mesh& mesh, int face);

/// A screen-facing text label. `position` is where the text sits; `anchor` is the
/// point in the model it describes, joined to the text by a leader line when
/// `hasLeader` is set — which is what a label placed at the end of a drag has.
struct TextLabel {
    Vec3 position{0.0};
    std::string text;
    Vec3 anchor{0.0};
    bool hasLeader = false;
    AnnotationOwner owner;

    /// Where the leader starts: the point being described, or the text itself
    /// for a label that sits on its point and has no line.
    const Vec3& leaderStart() const { return hasLeader ? anchor : position; }
};

/// A named camera view saved with the document. Restoring a scene only moves
/// the camera, which is not undoable; adding, renaming and removing scenes are
/// document edits and each is one undo step.
struct Scene {
    int id = -1;
    std::string name;
    CameraView view;
    /// Hidden component placements (stable instance ids) at the moment the
    /// scene was saved, so restoring the scene also restores what was hidden.
    std::vector<int> hiddenInstances;
};

/// A flat group: a named set of faces that select, move, rotate and scale as
/// one. Faces stay in the shared mesh (so sticky geometry still works across
/// group boundaries); membership is held by stable face id, not index.
struct Group {
    int id = -1;
    std::string name;
    std::vector<int> faceIds;
    /// How the wood grain runs through the collection, as a world-space
    /// direction. Zero means "work it out from the shape", which is what the
    /// renderer does with no stored direction; set, it wins. A joined frame is
    /// one connected solid with no single long axis, so this is how it gets the
    /// grain of the boards it was made from.
    Vec3 grain{0.0};
    /// Set when Add Board made the group, so a board keeps being recognised
    /// after a joint or router cut gives it more than six faces.
    bool isBoard = false;
    /// Full pitch of the last repeated joint pattern cut on this board, zero
    /// when none. Used to seat two cut ends at the matching half-pitch position.
    double jointPitch = 0.0;
};

/// A component definition: one named face set in the shared mesh, which is the
/// definition's own geometry. Extra placements are `ComponentInstance` entries
/// below; they render and export through the definition, so editing any face of
/// the definition updates every placement.
using Component = Group;

/// A rigid/affine placement of a component definition. The 3x4 matrix is
/// row-major: three rows of (linear part x, y, z, translation). Keeping doubles
/// here means the same transform can feed the renderer, picking and the saved
/// file without a float round trip in the model.
struct InstanceTransform {
    std::array<double, 12> matrix{1.0, 0.0, 0.0, 0.0,
                                  0.0, 1.0, 0.0, 0.0,
                                  0.0, 0.0, 1.0, 0.0};

    static InstanceTransform identity() { return {}; }
    static InstanceTransform translated(const Vec3& offset);
    /// Compose two placements: `outer` is applied in world space after `inner`,
    /// so the result maps a local point through inner and then outer.
    static InstanceTransform compose(const InstanceTransform& outer,
                                     const InstanceTransform& inner);

    Vec3 applyPoint(const Vec3& point) const;
    Vec3 applyDirection(const Vec3& direction) const;
    bool operator==(const InstanceTransform& other) const { return matrix == other.matrix; }
    bool operator!=(const InstanceTransform& other) const { return !(*this == other); }
};

/// One extra placement of a component definition. The definition's own faces
/// in the mesh are the base placement at identity; entries here are the linked
/// copies (id is stable and never reused, so undo can restore one exactly).
struct ComponentInstance {
    int id = -1;
    int componentId = -1;
    /// Component definition that contains this placement in its body, or -1
    /// for a top-level placement. A nested placement's transform maps the child
    /// definition's base face coordinates into the parent definition's base
    /// coordinates; a top-level placement's transform maps them into the world.
    int parentId = -1;
    /// True when this nested placement is the occurrence represented by the
    /// child definition's base faces in the shared mesh. Its geometry is
    /// already rendered at identity, so only explicit parent placements add a
    /// transformed copy of it; the occurrence itself still travels with the
    /// parent and is written to `.wb` and `.skp`.
    bool baseOccurrence = false;
    InstanceTransform transform;
    /// Optional name for this placement, shown instead of the panel's default
    /// "Linked copy N" label. The component definition keeps its own name.
    std::string name;
};

/// What the paint tool puts on a face: a flat colour, one of the procedural
/// finishes, or nothing at all. A face carries one of them, never both, so the
/// palette's checked swatch always names what the face is drawn with.
struct Material {
    enum class Kind { None, Color, Finish };

    Kind kind = Kind::None;
    Vec3 color{1.0};
    FaceFinish finish = FaceFinish::Plain;

    static Material none() { return {}; }
    static Material colorOf(const Vec3& value)
    {
        Material material;
        material.kind = Kind::Color;
        material.color = value;
        return material;
    }
    static Material finishOf(FaceFinish value)
    {
        Material material;
        material.kind = Kind::Finish;
        material.finish = value;
        return material;
    }

    bool operator==(const Material& other) const
    {
        if (kind != other.kind) return false;
        if (kind == Kind::Color) return color == other.color;
        if (kind == Kind::Finish) return finish == other.finish;
        return true;
    }
    bool operator!=(const Material& other) const { return !(*this == other); }
};

/// Stable ids of the entities an edit is about. Faces and mesh edges are held
/// by their stable ids because an edit can renumber the arrays; points, drawn
/// lines, labels and guides are held by index, because nothing before them is
/// removed during the edit. Used to remap the selection after a topology
/// change, and by the eraser's drag to collect everything it has marked into a
/// single undo step.
struct SelectionIds {
    std::vector<int> faces;
    std::vector<int> edges;
    std::vector<int> vertices;
    std::vector<int> points;
    std::vector<int> segments;
    std::vector<int> texts;
    std::vector<int> guides;
    std::vector<int> dimensions;
    std::vector<int> instances;

    bool empty() const
    {
        return faces.empty() && edges.empty() && vertices.empty() && points.empty() &&
               segments.empty() && texts.empty() && guides.empty() && dimensions.empty() &&
               instances.empty();
    }
};

/// The model: owns the mesh and records every change with a revision number so
/// the viewport can rebuild its buffers only when something actually moved.
class Document {
public:
    Mesh& mesh() { return mesh_; }
    const Mesh& mesh() const { return mesh_; }

    std::uint64_t revision() const { return revision_; }

    /// Adds a closed planar polygon as one face. Returns false when degenerate.
    /// A polygon drawn entirely inside an existing coplanar face splits that
    /// face into a ring around the new face instead of stacking two faces.
    /// `softenLoop` softens the edges between consecutive corners of the
    /// polygon as part of the same undo step: a circle or polygon is created
    /// with its own segments already reading as one curve, and the edges that
    /// close it against the face it was drawn on are left hard.
    bool addFace(const std::vector<Vec3>& polygon, bool softenLoop = false);

    /// Draws `polygon` and pushes it `height` along its plane normal as one undo
    /// step: the typed `width,depth,height` rectangle. A refused push puts the
    /// model back, so a box is either wholly there or not there at all, and
    /// `refusal` says why. False when the shape added no area or the push was
    /// refused.
    bool addFaceAndExtrude(const std::vector<Vec3>& polygon, double height,
                           PushPullRefusal* refusal = nullptr);

    /// Adds a quick axis-aligned board as a grouped solid in one undo step.
    /// `origin` is the near bottom corner; `length` runs along +X, `width` along
    /// +Y and `thickness` up +Z. Returns the new group id, or -1 on failure.
    int addBoard(const Vec3& origin, double length, double thickness, double width,
                 const std::string& name = {});

    /// One board for `addBoards`: the same box as `addBoard`.
    struct BoardSpec {
        Vec3 origin{0.0};
        double length = 0.0;
        double thickness = 0.0;
        double width = 0.0;
        std::string name;
    };

    /// Adds several axis-aligned boards as one undo step. Each entry follows
    /// `addBoard`; an invalid-size board is skipped. If a board still fails to
    /// build partway through, the whole batch is dropped so no partial geometry
    /// stays. Returns the new group ids, in order.
    std::vector<int> addBoards(const std::vector<BoardSpec>& boards);

    /// Closes an open rim of the mesh as one undo step: an opening that no face
    /// stands behind, such as the hole a deleted face leaves. `rim` is the
    /// boundary's vertices in order, as `openBoundaryCycles` returns them. A rim
    /// that folds is split into its planar pieces (see `Mesh::fillRim`). Returns
    /// false with the document untouched when the rim cannot be closed.
    bool fillRim(const std::vector<int>& rim);

    /// Adds a polygon with explicit inner boundaries, without the automatic
    /// containment split. Used when restoring a saved file, where the hole
    /// loops are already part of the face definition.
    bool addFaceWithHoles(const std::vector<Vec3>& polygon,
                          const std::vector<std::vector<Vec3>>& holes);

    /// Restores geometry from a file's own vertex table: `addVertex` keeps a
    /// corner exactly where it is put (no welding by position), and
    /// `addFaceFromVertices` builds a face from indices already in the mesh.
    /// Coincident corners that are deliberately separate therefore stay
    /// separate, which is what a volume standing on a face needs.
    int addVertex(const Vec3& position);
    bool addFaceFromVertices(const std::vector<int>& loop,
                             const std::vector<std::vector<int>>& holes = {});

    /// Adds a chain of edges as one undo step. Used by the arc tool, where a
    /// curve is a polyline of straight segments. `softenSegments` softens the
    /// edges between consecutive points in the same step, so a drawn arc reads
    /// as one curve; the chord that later closes it stays hard.
    bool addPolyline(const std::vector<Vec3>& points, bool softenSegments = false);

    /// Flat per-face colour, as one undo step. The colour is stored on the
    /// face's stable id.
    bool setFaceColors(const std::vector<int>& faces, const Vec3& color);
    bool clearFaceColors(const std::vector<int>& faces);

    /// Per-face finish, as one undo step. A finished face is a procedural
    /// surface drawn from its world position, so the faces of one solid read as
    /// one piece however they were selected. `FaceFinish::Plain` clears it.
    bool setFaceFinishes(const std::vector<int>& faces, FaceFinish finish);

    /// Soften or harden mesh edges as one undo step. `edges` are half-edge
    /// indices, the ones a selection holds. A softened edge stops being drawn
    /// and the shading is averaged across it, which is what lets a drawn curve
    /// read as one surface; the flag lives on the edge's stable id, so it
    /// survives later edits that rebuild the topology.
    bool setEdgeSmoothing(const std::vector<int>& edges, bool smooth);

    /// Applies one material to the given faces as a single undo step: the paint
    /// tool's fill, and what a click on a palette swatch does to the selection.
    /// A colour clears any finish and a finish clears any colour, so a face shows
    /// exactly what the palette says. `Material::none()` clears both.
    bool applyMaterial(const std::vector<int>& faces, const Material& material);

    /// Push/pull: extrudes `face` along its normal. Returns the new face index,
    /// or -1 when nothing changed. When the face is stitched to neighbours they
    /// move with it; if they cannot (only part of a shared edge travels) the
    /// face rises into the top of a step, with the figure left as one solid.
    /// `asNew` asks for a separate volume standing on the face instead.
    int extrudeFace(int face, double distance, bool asNew = false,
                    PushPullRefusal* refusal = nullptr);

    /// Cut a joint: draws `footprint` on `face` and pushes it `depth` into the
    /// solid, as one undo step. The footprint must already be in the face's
    /// plane and inside it; the kernel still refuses a cut that cannot leave a
    /// floor. Returns the cut's floor face, or -1 with `refusal` explaining why.
    int cutJoint(int face, const std::vector<Vec3>& footprint, double depth,
                 PushPullRefusal* refusal = nullptr);

    /// Cuts a tenon on `face`: the board face is pushed in by `depth` around
    /// the centred `footprint`, and that footprint is pushed back out by the
    /// same distance, leaving a raised tongue. The footprint must be in the
    /// face's plane and strictly inside it. Returns the tenon's end face, or -1
    /// with `refusal` explaining why. One undo step.
    int cutTenon(int face, const std::vector<Vec3>& footprint, double depth,
                 PushPullRefusal* refusal = nullptr);

    /// Cuts several sockets on `face` as one command and one undo step. All
    /// footprints are in the face's plane; if any one cannot be cut the whole
    /// edit is abandoned, so a pattern is never half cut. Returns the floor
    /// face of each cut in order, or an empty list on refusal. When
    /// `isolateVertices` is given, those vertices (another board's solid) are
    /// moved by `isolateDelta` for the cut and put back inside the same edit,
    /// so they cannot block or weld into the cut; `isolateDelta` must move them
    /// clear along +X.
    std::vector<int> cutJoints(int face, const std::vector<std::vector<Vec3>>& footprints,
                               double depth, PushPullRefusal* refusal = nullptr,
                               bool through = false,
                               const std::vector<int>& isolateVertices = {},
                               const Vec3& isolateDelta = Vec3(0.0));

    /// Drill: cuts the material directly behind `face` all the way out the far
    /// side, leaving a through hole with walls and no cap (a tunnel). Intended
    /// for a circular face drawn on a solid. Returns the first wall face, or -1
    /// with `refusal` saying why. One undo step.
    int drillFace(int face, PushPullRefusal* refusal = nullptr);

    /// True when `face` has an opening whose rim is free (no geometry stands
    /// behind it), such as the circular rim left when an extruded cylinder is
    /// deleted. Filled openings and recess rims with walls behind them are not
    /// free.
    bool faceHasFreeOpening(int face) const;

    /// Fills every free opening of `face` with a new face, as one undo step.
    /// Returns the last cap face, or -1 when there is no free opening or the
    /// rebuild fails.
    int fillOpenings(int face);

    /// Offset: replaces `face` with an inner face and a ring face between the
    /// old and new boundary, as one undo step.
    int offsetFace(int face, double distance);

    /// Rounds the edge at `halfEdge` by replacing it with a strip of `segments`
    /// quad faces approximating a circular arc of `radius`, as one undo step.
    /// `refusal`, when given, says why the kernel said no.
    int filletEdge(int halfEdge, double radius, int segments = 4,
                   FilletRefusal* refusal = nullptr);

    /// Router: sweeps `bit`'s profile along the edge at `halfEdge`, where the
    /// half-edge's face is the reference face, as one undo step. `refusal`
    /// says why a cut was refused.
    int routerEdge(int halfEdge, const RouterBit& bit, RouterRefusal* refusal = nullptr);

    /// Move: translates the given faces by `delta` as one undo step. False when
    /// the kernel refuses it (a neighbour would be left non-planar).
    bool moveFaces(const std::vector<int>& faces, const Vec3& delta);

    /// Move: translates the given mesh vertices and drawn lines by `delta` as
    /// one undo step. Connected faces are kept planar or the edit is refused.
    bool moveVertices(const std::vector<int>& vertices, const Vec3& delta,
                      const std::vector<int>& segments = {});

    /// A move the user is still dragging. The geometry itself follows the
    /// cursor — `updateMove` takes the total distance from where the drag
    /// started — but nothing is recorded until `endMove`, so one drag is one
    /// undo step; `cancelMove` puts every vertex back where it was.
    bool beginMove(const std::vector<int>& vertices, const std::vector<int>& segments = {},
                   const std::vector<int>& points = {},
                   const std::vector<int>& instances = {});
    bool updateMove(const Vec3& totalDelta);
    bool endMove();
    void cancelMove();
    bool moveInProgress() const { return moveInProgress_; }

    /// Eraser. A face takes its private edges with it; a loose edge is dropped
    /// on its own.
    bool eraseFace(int face);
    bool eraseLooseEdge(int index);

    /// Eraser on a mesh edge. Coplanar faces on both sides heal into one; a
    /// hard edge (a box corner) takes its two faces with it.
    bool eraseEdge(int halfEdge);

    /// Draws an edge. When it lies inside a face it cuts that face in two;
    /// otherwise it stays a loose edge, and a loop that closes becomes a face.
    /// Returns true when the model changed.
    bool addEdge(const Vec3& a, const Vec3& b);

    /// Rotate: turns the given vertices and drawn lines around the line through
    /// `pivot` along `axis` by `angle` radians, as one undo step.
    bool rotateVertices(const std::vector<int>& vertices, const Vec3& pivot, const Vec3& axis,
                        double angle, const std::vector<int>& segments = {});

    /// Scale: scales the given vertices uniformly about `pivot`, as one step.
    bool scaleVertices(const std::vector<int>& vertices, const Vec3& pivot, double factor);
    /// Scale along the world axes (X, Y, Z multipliers), as one step. Drawn
    /// lines scale with the mesh vertices when they are given.
    bool scaleVertices(const std::vector<int>& vertices, const Vec3& pivot,
                       const Vec3& factors, const std::vector<int>& segments = {});

    /// Eraser on the current selection, as one undo step. Deleting the endpoint
    /// of a line drawn across a face dissolves that line and heals the faces; a
    /// vertex with no seam through it is a corner, and takes its faces with it.
    bool deleteSelection();

    /// Eraser on a set of entities, as one undo step. The drag eraser collects
    /// everything its stroke crosses and removes it at once, so the whole drag
    /// is a single undo. With `keepBorders` a removed face leaves the border it
    /// used on its own as a drawn edge, so a wireframe is still there to draw on
    /// again; the eraser passes false, because what it takes it takes whole
    /// rather than leaving the outline of an erased object behind.
    bool deleteEntities(const SelectionIds& ids, bool keepBorders = true);

    /// Copies selected faces by `delta` in one undoable edit. The copies are
    /// independent topology and become the new selection.
    bool copyFaces(const std::vector<int>& faces, const Vec3& delta);

    /// Copies the named linked placements by `delta`, as one undo step. Each
    /// copy refers to the same component definition and keeps the source's
    /// optional placement name; the copies become the selection.
    bool copyComponentInstances(const std::vector<int>& instanceIds, const Vec3& delta);

    /// Repeats the already-placed first copy of `faces` at 2*delta, 3*delta,
    /// ... up to `totalCount` copies in one undoable edit. The source faces and
    /// the new copies together become the selection.
    bool arrayFaces(const std::vector<int>& faces, const Vec3& delta, int totalCount);

    /// Repeats already-placed linked placements at multiples of `delta` up to
    /// `totalCount` copies in one undo step, sharing the definition and name
    /// like copyComponentInstances. The sources and copies become the selection.
    bool arrayComponentInstances(const std::vector<int>& instanceIds, const Vec3& delta,
                                 int totalCount);

    /// Polar counterparts: repeats the already-placed first copy by rotating it
    /// around `pivot`/`axis` at multiples of `step` radians up to `totalCount`
    /// copies in one undoable edit.
    bool arrayFacesRotated(const std::vector<int>& faces, const Vec3& pivot, const Vec3& axis,
                           double step, int totalCount);
    bool arrayComponentInstancesRotated(const std::vector<int>& instanceIds, const Vec3& pivot,
                                        const Vec3& axis, double step, int totalCount);

    /// Rotated copy of the selected faces or placements by `radians` about
    /// `pivot`/`axis`, one undo step; the copies become the selection.
    bool copyFacesRotated(const std::vector<int>& faces, const Vec3& pivot, const Vec3& axis,
                          double radians);
    bool copyComponentInstancesRotated(const std::vector<int>& instanceIds, const Vec3& pivot,
                                       const Vec3& axis, double radians);

    /// Copy and linear array for drawn lines given as world segments: the copies
    /// are added to `looseEdges()` at the offset (or rotated about pivot/axis)
    /// and become the selected segments, one undo step.
    bool copySegments(const std::vector<Segment>& segments, const Vec3& delta);
    bool arraySegments(const std::vector<int>& segments, const Vec3& delta, int totalCount);
    bool copySegmentsRotated(const std::vector<Segment>& segments, const Vec3& pivot,
                             const Vec3& axis, double radians);
    bool arraySegmentsRotated(const std::vector<int>& segments, const Vec3& pivot,
                              const Vec3& axis, double step, int totalCount);

    /// Copy and linear array for vertices given as world positions: the copies
    /// become standalone point markers and the selection, one undo step.
    bool copyPoints(const std::vector<Vec3>& positions, const Vec3& delta);
    bool arrayPoints(const std::vector<int>& points, const Vec3& delta, int totalCount);

    /// One face held on the clipboard: its boundary loops as world positions,
    /// plus the colour and finish a pasted copy should keep. Positions rather
    /// than vertex indices, so a copy survives edits and undo between the copy
    /// and the paste.
    struct ClipboardFace {
        std::vector<Vec3> outer;
        std::vector<int> outerVertices;
        std::vector<std::vector<Vec3>> holes;
        std::vector<std::vector<int>> holeVertices;
        bool hasColor = false;
        Vec3 color{1.0};
        FaceFinish finish = FaceFinish::Plain;
        Vec3 grain{0.0};
    };

    /// One linked placement held on the clipboard. It names the shared
    /// definition by id, because the definition stays in the document; the
    /// transform and optional placement name are copied as they stood.
    struct ClipboardInstance {
        int componentId = -1;
        int parentId = -1;
        InstanceTransform transform;
        std::string name;
    };

    /// Copies the selected faces and linked placements into an internal
    /// clipboard (not the system clipboard) and returns how many it took. Not
    /// an undo step: nothing in the model changes.
    int copySelectionToClipboard();
    bool clipboardEmpty() const { return clipboard_.empty() && clipboardInstances_.empty(); }
    int clipboardFaceCount() const { return static_cast<int>(clipboard_.size()); }
    int clipboardInstanceCount() const
    {
        return static_cast<int>(clipboardInstances_.size());
    }
    /// The clipboard's bounds in world space, so a paste can be placed beside
    /// the original. False when it is empty.
    bool clipboardBounds(Vec3& low, Vec3& high) const;
    /// Pastes the clipboard offset by `delta` as one undo step; the copies
    /// become the selection. Refuses an empty clipboard, and an offset no
    /// larger than the weld tolerance, which would paste a copy on top of the
    /// geometry it came from. A placement whose component was removed before
    /// the paste is skipped.
    bool pasteClipboard(const Vec3& delta);

    /// Tape Measure and Protractor: a guide line. Guides are reference geometry
    /// only: they are drawn but are not part of the mesh, so they never cut or
    /// push/pull; points along them do snap (`On Guide`). Picking one puts it in
    /// the selection, and Delete removes it in one step.
    /// `dotted` draws the guide dashed: a protractor's angle line is reference
    /// geometry like any other guide, but it should not read as an edge.
    /// Adds loose segments straight into `looseEdges()` without splitting,
    /// cutting, healing or merging existing geometry. Used when restoring a
    /// file whose loose edges are already known not to bound a face.
    bool addLooseSegments(const std::vector<Segment>& segments);

    bool addGuide(const Vec3& a, const Vec3& b, bool dotted = false,
                  const AnnotationOwner& owner = {});
    bool eraseGuide(int index);
    const std::vector<Segment>& guides() const { return guides_; }

    /// A measured dimension between two points, lifted clear of the span by
    /// `offset`. Reference geometry like a guide: it never cuts or pushes, and
    /// it is drawn at the labels' pass with its length in the project unit.
    /// Returns false for a span no longer than the weld tolerance.
    bool addDimension(const Vec3& a, const Vec3& b, const Vec3& offset,
                      const AnnotationOwner& owner = {});
    bool eraseDimension(int index);
    /// Replaces a dimension's anchors and lift as one undo step. Returns false
    /// for an unknown index, a span no longer than the weld tolerance, or a
    /// dimension that would not change.
    bool setDimension(int index, const Dimension& dimension);
    const std::vector<Dimension>& dimensions() const { return dimensions_; }

    /// A point on its own, as one undo step. Returns its index, or -1 when a
    /// point is already at that position (within the weld tolerance) or when
    /// the position is not finite.
    int addPoint(const Vec3& position, const AnnotationOwner& owner = {});
    /// Moves the given points by `delta`, as one undo step.
    bool movePoints(const std::vector<int>& points, const Vec3& delta);
    bool erasePoint(int index);
    const std::vector<PointMarker>& points() const { return points_; }

    /// Text: a screen-facing label anchored at a model point.
    bool addText(const Vec3& position, const std::string& text,
                 const AnnotationOwner& owner = {});
    /// A label whose text sits at `position` and is joined to `anchor` by a
    /// leader line, so it can stand clear of the geometry it names. Coincident
    /// points make an ordinary label with no line.
    bool addText(const Vec3& anchor, const Vec3& position, const std::string& text,
                 const AnnotationOwner& owner = {});
    bool eraseText(int index);
    /// Rewrites a label's text or moves its anchor, as one undo step.
    bool setText(int index, const std::string& text);
    bool moveText(int index, const Vec3& position);
    const std::vector<TextLabel>& texts() const { return texts_; }

    /// Attaches an annotation to its owning group or component definition.
    /// Restoring a saved file uses this after the collections exist; interactive
    /// annotations are created with the owner already set.
    bool setAnnotationOwner(AnnotationKind kind, int index, const AnnotationOwner& owner);

    /// Groups. `createGroup` takes face indices and records one undo step;
    /// `removeGroup` ungroups without touching the faces themselves.
    int createGroup(const std::vector<int>& faces, const std::string& name);
    bool renameGroup(int id, const std::string& name);
    bool removeGroup(int id);
    const std::vector<Group>& groups() const { return groups_; }
    /// Every face of the group or component containing `face`, as current
    /// indices. Empty when the face is not in a named collection.
    std::vector<int> groupFacesForFace(int face) const;
    bool faceIsGrouped(int face) const;
    /// Id of the group containing `face`, or -1 when the face is not in one.
    int groupIdForFace(int face) const;

    /// The direction the wood grain runs through a group or component, as one
    /// undo step. A zero vector clears it and goes back to guessing from the
    /// shape. The direction is normalised and its sign does not matter: a face
    /// across it shows end grain either way. Returns false when the collection
    /// is unknown or already carries that direction.
    bool setGroupGrain(int id, const Vec3& direction);
    bool setComponentGrain(int id, const Vec3& direction);
    /// Records the repeated joint pattern pitch on a group after a multi-socket
    /// cut. Zero clears it. One undo step with the cut when called inside it.
    bool setGroupJointPitch(int id, double pitch);
    /// Marks a group as a board, keeping it recognisable after joints or router
    /// cuts add faces. One undo step.
    bool setGroupBoardTag(int id, bool isBoard);

    /// The grain direction the face's group or component carries, zero when it
    /// has none or the face is in no collection. A face override is separate;
    /// use `faceGrainOverride` to read that. This is what the materials card
    /// reads back for the object scope.
    Vec3 grainForFace(int face) const;

    /// An optional grain direction stored on this face's stable id, overriding
    /// its group's or component's direction. Zero means no override, so the
    /// object's direction and then the shape still decide. `direction` is
    /// normalised; a zero vector clears the override. Returns false for an
    /// unknown face, a non-finite direction, or when nothing changed.
    bool setFaceGrain(int face, const Vec3& direction);
    /// Applies one face override to several selected faces in one undo step; a
    /// zero direction clears each face's override.
    bool setFaceGrains(const std::vector<int>& faces, const Vec3& direction);
    /// The face's own override, zero when it has none.
    Vec3 faceGrainOverride(int face) const;

    /// The grain direction every face uses, one entry per face: the face's own
    /// override when it has one, otherwise its group or component direction,
    /// zero where neither is stored. This is what the renderer hands to
    /// `triangulate`, so stored directions reach the finish shader.
    std::vector<Vec3> faceGrainAxes() const;

    int createComponent(const std::vector<int>& faces, const std::string& name);
    /// Creates a component definition with no faces of its own, for an assembly
    /// that only contains nested component placements.
    int createEmptyComponent(const std::string& name);
    bool renameComponent(int id, const std::string& name);
    bool removeComponent(int id);
    const std::vector<Component>& components() const { return components_; }

    /// Linked copies: an extra transformed placement of a component definition.
    /// The definition's own faces remain the base placement; an instance only
    /// stores the transform, so edits to the definition appear in every copy and
    /// deleting a placement leaves the definition and its other copies alone.
    /// Returns the new instance id, or -1 for an unknown component or a
    /// non-finite or singular transform.
    int addComponentInstance(int componentId, const InstanceTransform& transform);
    int addComponentInstance(int componentId, const Vec3& offset);
    /// Adds a placement of `componentId` inside the body of `parentId`'s
    /// definition. Its transform maps the child's base geometry into the
    /// parent's base coordinates. Returns -1 for unknown components, a
    /// non-finite or singular transform, a direct self-reference, or a nesting
    /// that would make the definition graph cyclic. `baseOccurrence` marks the
    /// placement already represented by the child's base faces in the mesh.
    int addNestedComponentInstance(int parentId, int componentId,
                                   const InstanceTransform& transform,
                                   bool baseOccurrence = false);
    /// True when any component placement is nested inside another definition.
    bool hasNestedComponentInstances() const;
    bool setComponentInstanceTransform(int instanceId, const InstanceTransform& transform);
    /// Renames one placement (SketchUp's instance name); the definition keeps
    /// its own name. An empty name clears it back to the panel's default label.
    bool renameComponentInstance(int instanceId, const std::string& name);
    /// Applies `worldTransform` in world space to each named placement
    /// (new = worldTransform composed with the placement's transform), as one
    /// undo step. Used by Rotate and Scale to turn or resize linked copies
    /// about a world-space pivot without touching the definition.
    bool transformComponentInstances(const std::vector<int>& instanceIds,
                                     const InstanceTransform& worldTransform);
    bool removeComponentInstance(int instanceId);
    /// Makes one placement independent: clones its definition's own faces at the
    /// placement's transform into a new component definition ("<name> copy"),
    /// rewires its nested child placements into that definition's frame, removes
    /// the original placement and selects the new geometry, as one undo step.
    /// Nested child definitions stay shared with the original. A nested placement
    /// clones into its parent's frame rather than world space; a face-less
    /// assembly still gets its own definition and cloned children. Refused during
    /// a component edit and for a base occurrence.
    bool makeComponentInstanceUnique(int instanceId);
    /// Explodes one placement: materialises the transformed definition faces
    /// as independent ungrouped geometry in the mesh (keeping holes, colour or
    /// finish, grain and softened edges) and removes the placement, as one undo
    /// step. The definition and its other placements stay. Refused while a
    /// component edit is open, since the new faces would join that component.
    bool explodeComponentInstance(int instanceId);
    const std::vector<ComponentInstance>& componentInstances() const
    {
        return componentInstances_;
    }
    /// The placement with this stable id, or nullptr when it no longer exists.
    const ComponentInstance* componentInstance(int instanceId) const;
    /// Total placements of a component, including its base definition geometry:
    /// 1 when it has no linked copies, 0 for an unknown component.
    int componentInstanceCount(int componentId) const;
    /// Faces of the component with this id, as current indices. Empty when it no
    /// longer exists (for example after undo removed it).
    std::vector<int> componentFaces(int id) const;
    /// Id of the component containing `face`, or -1 when the face is not in one.
    int componentIdForFace(int face) const;
    /// Display name of the component with this id, empty when there is none.
    std::string componentName(int id) const;

    /// Saved camera views, in the order they were added.
    const std::vector<Scene>& scenes() const { return scenes_; }
    /// Saves `view` as a scene and returns its id, or -1 when the view is
    /// unusable (non-finite) or could not be added. An empty name gets the next
    /// free "Scene N" label; a duplicate is made unique like group names.
    int addScene(const std::string& name, const CameraView& view);
    bool renameScene(int id, const std::string& name);
    bool removeScene(int id);
    /// The scene with this stable id, or nullptr when it no longer exists.
    const Scene* scene(int id) const;

    /// Hidden component placements. Hiding is a document edit (one undo step);
    /// hidden placements are neither drawn nor picked, and scenes capture the
    /// hidden set so restoring one brings its visibility back.
    bool hideComponentInstances(const std::vector<int>& instanceIds);
    bool unhideAll();
    bool setHiddenInstances(const std::vector<int>& instanceIds);
    bool isInstanceHidden(int instanceId) const;
    std::vector<int> hiddenComponentInstances() const;

    /// The component whose insides are being edited, or -1. While one is open,
    /// every face created by an edit joins it: that is what editing a component
    /// means. It is a working context, not part of the document history, so it
    /// is not captured by undo.
    void setActiveComponent(int id) { activeComponent_ = id; }
    int activeComponent() const { return activeComponent_; }

    /// The current selection. Changing it is not itself an undo step; it is
    /// captured by the snapshot so undo/redo restore what was selected when the
    /// change being undone happened.
    Selection& selection() { return selection_; }
    const Selection& selection() const { return selection_; }

    /// Lowest Z of the current selection, faces, edges, vertices and points
    /// alike. False when nothing is selected. The world is Z-up and the ground
    /// is zero, so a negative value means the selection is under the floor.
    bool selectionLowestZ(double* lowest) const;

    const std::vector<Segment>& looseEdges() const { return looseEdges_; }

    void clear();
    bool empty() const { return mesh_.faceCount() == 0 && looseEdges_.empty(); }
    void bounds(Vec3& min, Vec3& max) const;

    /// Undo/redo. Every mutation records the state before it, so a delete or a
    /// push is one step; the stack is bounded (see `kMaxUndo`).
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    bool undo();
    bool redo();
    void clearHistory();

    /// Suspends undo recording while a file is rebuilt or a bulk import runs.
    /// Capturing is skipped entirely, so a large document does not copy its
    /// growing mesh once per face; the caller clears the history afterwards.
    void setHistorySuspended(bool suspended) { historySuspended_ = suspended; }
    bool historySuspended() const { return historySuspended_; }

private:
    enum EditMask : unsigned {
        EditMesh = 1u << 0,
        EditLooseEdges = 1u << 1,
        EditGuides = 1u << 2,
        EditDimensions = 1u << 3,
        EditTexts = 1u << 4,
        EditPoints = 1u << 5,
        EditGroups = 1u << 6,
        EditComponents = 1u << 7,
        EditSelection = 1u << 8,
        EditFaceGrain = 1u << 9,
        EditScenes = 1u << 10,
        EditHidden = 1u << 11,
        EditAll = 0xfffu,
    };

    /// Per-command undo delta: records only the mesh changes and document fields
    /// that an edit actually touched, and toggles in place on undo/redo.
    struct UndoEntry {
        bool hasMeshDelta = false;
        Mesh::Delta meshDelta;
        int firstNewFaceId = 0;

        bool looseEdgesChanged = false;
        std::vector<Segment> looseEdges;
        bool guidesChanged = false;
        std::vector<Segment> guides;
        bool dimensionsChanged = false;
        std::vector<Dimension> dimensions;
        bool textsChanged = false;
        std::vector<TextLabel> texts;
        bool pointsChanged = false;
        std::vector<PointMarker> points;
        bool groupsChanged = false;
        std::vector<Group> groups;
        int nextGroupId = 1;
        bool componentsChanged = false;
        std::vector<Component> components;
        int nextComponentId = 1;
        bool instancesChanged = false;
        std::vector<ComponentInstance> instances;
        int nextInstanceId = 1;
        bool selectionChanged = false;
        Selection selection;
        bool faceGrainChanged = false;
        std::map<int, Vec3> faceGrain;
        bool scenesChanged = false;
        std::vector<Scene> scenes;
        int nextSceneId = 1;
        bool hiddenChanged = false;
        std::vector<int> hiddenInstances;
    };

    struct ScopedEdit {
        Document& doc;
        UndoEntry entry;
        bool finished = false;

        ScopedEdit(Document& document, unsigned mask) : doc(document)
        {
            doc.beginEdit(entry, mask);
        }
        ~ScopedEdit()
        {
            if (!finished) doc.abortEdit(entry);
        }
        void commit()
        {
            doc.commitEdit(entry);
            finished = true;
        }
        void abort()
        {
            doc.abortEdit(entry);
            finished = true;
        }
    };

    /// History is bounded by steps and by memory.
    static constexpr std::size_t kMaxUndo = 100;
    static constexpr std::size_t kMaxUndoBytes = 256u * 1024u * 1024u;

    /// Heap the delta holds, near enough to decide what to drop.
    static std::size_t entryBytes(const UndoEntry& entry);

    SelectionIds selectionIds() const;
    /// Stores `direction` on the collection with `id`, normalised, or clears it
    /// for a zero vector. Groups and components are the same shape, so the one
    /// implementation serves both.
    bool setCollectionGrain(std::vector<Group>& collections, int id, const Vec3& direction);
    /// Builds one board's geometry and group without opening an undo step, so
    /// `addBoard` and `addBoards` share the same construction. Returns the new
    /// group id, or -1 when the size is refused or the box cannot be built.
    int addBoardGeometry(const Vec3& origin, double length, double thickness, double width,
                         const std::string& name);
    /// Rewrites the selection and group membership through stable ids, dropping
    /// entities that no longer exist (for example the wall a push/pull removed).
    void reconcileEntities(const SelectionIds& ids);

    /// Adds the faces the edit just created to the open component, if any.
    void captureIntoActiveComponent(int firstNewFaceId);
    /// Drops placements whose component or parent definition no longer exists.
    void dropOrphanComponentInstances();
    /// Removes component definitions left with no faces and no nested child
    /// placements, repeating until stable, and drops placements whose parent or
    /// component disappeared. An assembly that only contains child placements
    /// survives with no faces of its own.
    void pruneEmptyComponents();
    /// True when another component's nested placement references `componentId`
    /// as its parent definition.
    bool componentHasChildren(int componentId) const;

    void touch() { ++revision_; }
    /// Softens the mesh edges that run between consecutive points of a just
    /// drawn curve. Matching by position is what lets a shape that was welded
    /// onto existing geometry take the edges it actually got, wherever its
    /// corners landed. `closed` includes the edge from the last point back to
    /// the first, which a circle has and an arc does not.
    void softenCurveEdges(const std::vector<Vec3>& points, bool closed);

    void beginEdit(UndoEntry& entry, unsigned mask);
    void commitEdit(UndoEntry& entry);
    void abortEdit(UndoEntry& entry);
    void applyUndoEntry(UndoEntry& entry, bool touchRevision = true);

    /// The drag in progress, if any: the delta since it began, what it moves,
    /// and how far it has moved so far.
    UndoEntry moveEntry_;
    std::vector<int> moveVertices_;
    std::vector<int> moveSegments_;
    std::vector<int> movePoints_;
    std::vector<int> moveInstances_;
    Vec3 moveApplied_{0.0};
    bool moveInProgress_ = false;
    bool moveChanged_ = false;

    /// The point snapped onto the nearest existing vertex, or `point` itself.
    Vec3 snap(const Vec3& point) const;

    /// The outer and opening boundaries of `face`, as world-space segments,
    /// captured before the face is removed so its border can be kept.
    std::vector<Segment> faceBorderSegments(int face) const;
    /// Appends every border segment that no face uses any more to the drawn
    /// lines, once each. This is what leaves the outline of an erased face
    /// behind on the canvas.
    void keepFaceBorder(const std::vector<Segment>& border,
                        const std::vector<Segment>& excluded = {});
    /// Drops drawn lines that are now edges of a face, so a face redrawn over
    /// its own kept border does not draw every edge twice.
    void consumeLooseEdgesUnderFaces();

    /// The boundary vertex of `face` at `point`, splitting the containing edge
    /// first when the point sits inside one. Returns -1 when `point` is not on
    /// the boundary.
    int boundaryVertexAt(int face, const Vec3& point);

    bool pointInFace(int face, const Vec3& point) const;

    /// Adds a closed planar polygon to the mesh using the one construction the
    /// model has: strictly inside a coplanar face it splits that face around
    /// the loop, crossing one it carves the union, and otherwise it is welded in
    /// as a face. Records no undo step, so an enclosing edit (a line whose loop
    /// just closed) keeps its own single step.
    bool addFaceInternal(const std::vector<Vec3>& polygon);

    /// Cuts one footprint within an edit already open by the caller. Does not
    /// consume loose edges, reconcile entities or record history.
    int cutJointFootprint(const std::vector<Vec3>& footprint, double depth,
                          const Vec3& faceNormal, PushPullRefusal* refusal, bool through = false);

    /// Cuts `face` with an edge between two points already on its boundary.
    bool cutFace(int face, const Vec3& a, const Vec3& b);
    /// Cuts every coplanar face along the part of segment a-b inside it, one at
    /// a time. Returns the parameter ranges [t0, t1] along a-b that became real
    /// mesh edges.
    std::vector<std::pair<double, double>> cutFacesAlongSegment(const Vec3& start,
                                                                const Vec3& end);
    /// Adds the parts of segment a-b not covered by `cutIntervals` as drawn
    /// lines, so a line across a circle still shows the pieces outside it.
    void addLooseRemainders(const Vec3& start, const Vec3& end,
                            const std::vector<std::pair<double, double>>& cutIntervals);
    /// Cuts existing drawn lines where they cross a face that was just added
    /// (a circle drawn over a loose line): the part inside becomes a mesh edge
    /// and the parts outside stay drawn lines.
    void cutLooseEdgesAcrossFaces();
    bool addEdgeInternal(const Vec3& a, const Vec3& b);

    /// Turns the loose edges into faces wherever they now form a closed loop.
    /// SketchUp's behaviour: three lines make a triangle, four make a square.
    /// Returns the number of faces created.
    int closeLoops();

    /// Fills a face split by a loose chain whose two ends lie on that face's
    /// boundary: a U of drawn lines hanging from an edge closes into a face
    /// even when its lower corners are loose. Consumes the chain's loose edges.
    /// Returns the number of faces created.
    int fillLoosePaths();

    /// Gives back the faces an erased hard edge took with it. A new segment
    /// closes a flat loop with existing edges wherever a face is missing; each
    /// empty loop it closes is filled. Returns the number of faces created.
    /// Splits the edge that `point` lies on, so a corner that lands mid-edge
    /// becomes a real vertex instead of a T-junction. False when the point is
    /// already a vertex or touches no edge.
    bool splitEdgeUnderPoint(const Vec3& point);

    /// Fills the empty region a segment closes, in every plane through its
    /// start point. `ignoreFace` keeps the walk from going round a face that is
    /// already there, which is how a face added over a gap finds the regions
    /// beyond its own edges.
    int healLoops(const Vec3& a, const Vec3& b, int ignoreFace = -1);
    /// Fills the empty regions a just-added face closes the boundary of: the
    /// seams it brought back are the last edge of the regions beside it.
    void fillLoopsBeside(int face);

    /// `wanted`, or the same name with " 2", " 3" ... appended until no other
    /// component uses it. Two components with the same name cannot be told
    /// apart in the list, so the document makes the names unique rather than
    /// trusting the caller to.
    /// The name a group or component would actually get: a duplicate, in either
    /// list and regardless of case, takes the next free " 2", " 3" ... suffix.
    std::string uniqueCollectionName(const std::string& wanted, int ignoreGroupId,
                                     int ignoreComponentId) const;

    Mesh mesh_;
    std::vector<Segment> looseEdges_;
    std::vector<Segment> guides_;
    std::vector<Dimension> dimensions_;
    std::vector<TextLabel> texts_;
    std::vector<PointMarker> points_;
    std::vector<Group> groups_;
    std::vector<Component> components_;
    std::vector<ComponentInstance> componentInstances_;
    std::vector<Scene> scenes_;
    std::vector<int> hiddenInstances_;
    /// Per-face grain overrides by stable face id. A zero direction is never
    /// stored; absent means the face inherits its object's direction.
    std::map<int, Vec3> faceGrains_;
    Selection selection_;
    /// Copied geometry, in world positions, and copied placements. Not part of
    /// the document, the undo history or the saved file: it is a place to paste
    /// from.
    std::vector<ClipboardFace> clipboard_;
    std::vector<ClipboardInstance> clipboardInstances_;
    int nextGroupId_ = 1;
    int nextComponentId_ = 1;
    int nextInstanceId_ = 1;
    int nextSceneId_ = 1;
    int activeComponent_ = -1;
    std::uint64_t revision_ = 1;
    /// History is a per-command delta, not a full snapshot, with one deliberate
    /// exception: the six edit paths that copy the whole mesh
    /// (`makeComponentInstanceUnique`, `copyFaces`, `arrayFaces`,
    /// `arrayFacesRotated`, `copyFacesRotated` and `pasteClipboard`) clear the mesh
    /// first and then assign the copy, which promotes their undo step to a full
    /// snapshot. The copy path holds a second mesh anyway, and threading a delta
    /// through it is not worth the complexity for these infrequent edits.
    std::vector<UndoEntry> undo_;
    std::vector<UndoEntry> redo_;
    /// Sum of `entryBytes` over `undo_`, kept current as entries are pushed,
    /// evicted, undone and redone so a commit does not walk the whole stack.
    std::size_t undoBytes_ = 0;
    bool historySuspended_ = false;
};

}  // namespace wb
