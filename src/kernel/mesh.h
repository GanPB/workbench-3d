#pragma once

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "types.h"

namespace wb {

/// Why `filletEdge` refused, so a tool can say something instead of doing
/// nothing. `None` means the call was accepted.
///
/// `RoundedCorner` is the case where the edge ends at a corner that is already
/// rounded and the faces around that end do not line up with the ones a flat end
/// cap would replace. It is a deliberate refusal, not a failure of the edit.
enum class FilletRefusal {
    None,
    InvalidEdge,
    BorderEdge,
    CoplanarFaces,
    ConcaveEdge,
    RadiusTooLarge,
    OpeningBoundary,
    RoundedCorner,
    RebuildFailed
};

/// The router-bit shapes the Router tool offers. A round-over bit cuts a
/// quarter-circle profile, a chamfer bit a sloped face, and a rabbeting or
/// flush-trim bit a straight step guided by a bearing.
enum class RouterBitKind {
    RoundOver,
    Chamfer,
    Rabbet,
    Dovetail,
    RoundNose,
    VGroove,
    Cove,
    Straight,
    RomanOgee,
    DoubleRoman,
    Mortise
};

inline constexpr int kRouterBitKindCount = 11;

/// One router bit and the depth it is set to cut, in metres. `size` is the
/// round-over radius, the chamfer's leg along the reference face, or the
/// rabbet width. `depth` is how far the cutter enters the material from the
/// reference face. `angleDegrees` is the chamfer angle from the reference
/// face. `bearing` marks a bearing-guided bit, whose bearing face is the
/// second face along the edge.
struct RouterBit {
    RouterBitKind kind = RouterBitKind::RoundOver;
    double size = 0.006;
    double depth = 0.006;
    double angleDegrees = 45.0;
    bool bearing = true;
    /// How far the bit runs in from the edge, across the reference face. Zero
    /// pins the profile to the edge; a larger value cuts a groove that sits in
    /// the face, away from the edge. Only a bit whose profile starts and ends
    /// on the reference face (Round nose, 120 V-groove) can be set in.
    double inset = 0.0;
};

/// Why `routerEdge` refused. `CurvedEdge` is a softened polyline segment,
/// which is not a straight edge a bit can ride along; `RadiusTooLarge` also
/// covers a bit or depth that does not fit the faces beside the edge.
enum class RouterRefusal {
    None,
    InvalidEdge,
    BorderEdge,
    CoplanarFaces,
    ConcaveEdge,
    CurvedEdge,
    TooShort,
    RadiusTooLarge,
    OpeningBoundary,
    RoundedCorner,
    RebuildFailed
};

/// The bit's shaped height along the bearing face. For a round-over that is
/// its radius, for a chamfer the straight leg reached by the chamfer, and for
/// a rabbet its width. Depth beyond this height leaves a straight land.
double routerShapedHeight(const RouterBit& bit);

/// The cross-section of the cut the bit makes, from the point on the reference
/// face (first point, with the second coordinate zero) to the point on the
/// bearing face (last point, with the first coordinate zero). Coordinates are
/// metres along the two faces' inward tangents from the edge. Empty when the
/// bit settings are unusable.
std::vector<glm::dvec2> routerProfile(const RouterBit& bit);

/// What a face is finished with, beside its flat colour. The four woods are
/// procedural planks whose figure is a function of world position, so the faces
/// of one solid share a board and its grain runs unbroken across their shared
/// edges; the species differ in tone and in how tight the grain runs. `Brick`
/// and `Concrete` are procedural too, drawn the same way. Stored by stable face
/// id, like the colour, so it survives splits. The value is also the code packed
/// into `RenderMesh::triangleFinishes`, so `Plain` has to stay zero and the
/// order is what the shader branches on.
enum class FaceFinish {
    Plain,
    Oak,
    Walnut,
    Pine,
    Mahogany,
    Brick,
    Concrete,
    Checker,
    Stripes,
    Herringbone,
};

/// Why `extrudeFace` refused. A push/pull that the step rule cannot build is a
/// deliberate answer, not a failure, and the tool reports it instead of the
/// face simply not moving.
enum class PushPullRefusal {
    None,
    InvalidFace,
    NoDistance,
    /// A neighbour would have to turn over: the push reaches the height of the
    /// geometry standing beside the face, so its walls would fold through it.
    NeighbourWouldFold,
    /// A wall the push would build lies in the plane of a neighbouring face.
    SweepsIntoNeighbour,
    /// The push would pass through a different solid: the bar driven into a
    /// block would leave both bodies overlapping, with faces buried inside
    /// each other and volume counted twice. Landing on another part is legal;
    /// passing through it is not.
    SweepsThroughAnotherSolid,
    /// The new cap would land on a face that is already there.
    LandsOnFace,
    /// A recess that would pass out of the solid, leaving it without a floor.
    RecessNeedsFloor,
    /// A ring face, or a face whose step cannot be closed.
    FaceHasOpening,
    /// One facet of a curved or smoothed surface: joined to its neighbours by
    /// softened edges, so it cannot be pushed or pulled on its own.
    CurvedSurface,
    RebuildFailed
};

/// A vertex on the surface. `halfEdge` is any outgoing half-edge, used to walk
/// the one-ring around this vertex.
struct Vertex {
    Vec3 position{0.0};
    int halfEdge = -1;
    /// Stable identity. Unlike the array index, it survives rebuilds, splits and
    /// merges of unrelated geometry, so selections and groups can refer to it.
    int id = -1;
    /// Number of half-edges leaving this vertex. The ring that starts at
    /// `halfEdge` covers one fan only, so a walk that needs every edge at the
    /// vertex compares its count with this.
    int incidentHalfEdges = 0;
};

/// A directed edge. Every undirected edge has two half-edges once both of its
/// faces exist. `twin` is -1 on an open boundary, and also on the extra
/// half-edges of an edge where a third face meets the first two; use
/// `Mesh::edgeFaceCount` to tell those apart.
struct HalfEdge {
    int origin = -1;  // vertex this half-edge leaves from
    int twin = -1;
    int next = -1;
    int prev = -1;
    int face = -1;
    /// Identity of the undirected edge. Both half-edges of an edge share it.
    int edgeId = -1;
};

/// A planar polygon. `normal` is derived from the outer loop's winding
/// (right-hand rule), so CCW when seen from the outside. `holes` holds the
/// first half-edge of each inner boundary cycle; those cycles wind the other way
/// and are not part of the outer loop.
struct Face {
    int halfEdge = -1;
    std::vector<int> holes;
    Vec3 normal{0.0, 0.0, 1.0};
    /// Stable identity; see Vertex::id.
    int id = -1;
};

/// Half-edge mesh. This is the "sticky geometry" store: faces share edges and
/// vertices rather than owning private copies, so drawing against an existing
/// edge automatically stitches onto it.
class Mesh {
public:
    /// A router cut this mesh already carries. A cut end that meets one of
    /// comparable size skips the profile-fit test there. The endpoints are the
    /// stable ids of the cut edge's original ends, so the record follows the
    /// geometry when it moves and is ignored once an end vertex is gone.
    struct RouterCutRecord {
        int aVertex = -1;
        int bVertex = -1;
        /// Positions at cut time, used when the cut removed one of the original
        /// edge endpoint vertices (a corner rounded away by the cut itself).
        Vec3 aPosition{0.0};
        Vec3 bPosition{0.0};
        double reach = 0.0;
        /// The cut's reference and bearing face ids and its 2D profile, kept so
        /// a later corner cut can clip its strips against this cut's swept void.
        int referenceFaceId = -1;
        int bearingFaceId = -1;
        std::vector<glm::dvec2> profile;
        /// True for a cut set in from the edge, whose void is a closed groove
        /// in one face rather than a fan from the shared corner.
        bool pocket = false;
    };
    const std::vector<RouterCutRecord>& routerCuts() const { return routerCuts_; }

    int addVertex(const Vec3& position);

    /// Returns an existing vertex within `kWeldTolerance`, or adds a new one.
    /// This is what makes geometry stick together when the user draws on it.
    int addVertexWelded(const Vec3& position);
    /// Index of the vertex nearest `position` within `tolerance`, or -1.
    /// Answered by the spatial grid instead of a scan of the vertex table;
    /// `tolerance` should stay within the grid cell size (the weld distance).
    int vertexNear(const Vec3& position, double tolerance = kWeldTolerance) const;

    /// Adds a planar face from vertex indices, linking shared edges. `holes` are
    /// inner boundary loops in the same plane; their winding is normalised to
    /// run opposite to the outer loop. Returns -1 when a loop is degenerate, when
    /// it would put a third face on an edge (non-manifold), or when it reuses an
    /// edge in the same direction. Internal rebuilds may allow a third face on
    /// an edge after a drawn shape crosses a solid's edge.
    int addFace(const std::vector<int>& loop,
                const std::vector<std::vector<int>>& holes = {});

    /// Welds the polygon's corners (and each hole's corners) to existing
    /// vertices, then adds the face. With `allowNonManifold`, an edge that
    /// already has two faces takes the extra half-edge instead of refusing:
    /// a drawn flap closing a loop along a solid's edge.
    int addFaceWelded(const std::vector<Vec3>& polygon,
                      const std::vector<std::vector<Vec3>>& holes = {},
                      bool allowNonManifold = false);

    /// Merges adjacent coplanar faces, removing the edges between them: the
    /// heal step after an edit. Returns the number of merges performed.
    int mergeCoplanarFaces();

    /// The same, but only among `faces`: faces outside the list keep their
    /// boundaries. Used when a drawn shape spans a seam between coplanar
    /// faces, so the shape is built as one face instead of one piece per face.
    int mergeCoplanarFaces(const std::vector<int>& faces);

    /// Draws a smaller polygon entirely inside `face`, in the same plane. The
    /// outer face gains an inner boundary (a hole) and the polygon becomes a
    /// new face filling that hole, so the plane stays covered exactly once and
    /// repeated shapes give a face with several loops. Returns the inner face
    /// index, or -1 when the polygon is not strictly inside the face.
    int splitFaceByInnerLoop(int face, const std::vector<Vec3>& innerLoop);

    /// Draws `polygon` on `face`'s plane when it crosses the face boundary.
    /// Builds the planar arrangement of the face and the polygon, then replaces
    /// the face with every arrangement cell inside the face or the polygon.
    /// The result is their union, covered exactly once, so no coplanar faces
    /// stack. Returns a new face index, or -1 when the polygon is not on the
    /// face's plane or the arrangement fails.
    /// `allowTemporaryFreeEdges` lets a caller that fills the cut boundary
    /// later (the router sweep, which adds the profile faces after trimming)
    /// split a face that already has a temporary open edge.
    int splitFaceByPolygon(int face, const std::vector<Vec3>& polygon,
                           bool allowTemporaryFreeEdges = false);

    /// Draws `polygon` on `face`'s plane when it lies strictly inside the
    /// face's outer boundary and encloses one or more of its openings. The
    /// enclosed openings move to a new ring face whose outer boundary is the
    /// polygon; `face` keeps the openings that stay outside it. This is a
    /// bigger circle drawn around a smaller circle already on a face. Returns
    /// the new ring face index, or -1 when the polygon does not fit that case
    /// or the rebuild fails.
    int splitFaceByEnclosingLoop(int face, const std::vector<Vec3>& polygon);

    /// Splits a holed face beside one of its openings: the drawn polygon lies
    /// in the face region and along the rim of one or more openings, so the
    /// opening becomes the union outline of itself and the shape while the
    /// shape becomes its own face. Returns the new face, -2 when the case does
    /// not apply, or -1 when it applies but cannot be built.
    int splitFaceBesideOpening(int face, const std::vector<Vec3>& polygon);

    /// Adds a face for a rebuild, permitting an edge that already carries two
    /// faces to carry this one too (a non-manifold edge). Twin links still form
    /// for the first two faces; the extra half-edge keeps its own cycle and
    /// simply has no twin. `edgeFaceCount` reports how many faces meet there.
    int addFaceImpl(const std::vector<int>& loop, const std::vector<std::vector<int>>& holes,
                    bool allowNonManifold);

    /// How many face half-edges run along the undirected edge this half-edge
    /// belongs to: 1 on an open sheet's border, 2 on an ordinary manifold edge,
    /// and 3 or more where a drawn shape overhangs a solid's edge.
    int edgeFaceCount(int halfEdge) const;

    /// True when more than two faces meet along this half-edge's edge.
    bool isNonManifoldEdge(int halfEdge) const;

    /// True when any edge of the mesh carries more than two faces.
    bool hasNonManifoldEdges() const;

    /// True when any edge of this face's outer or inner boundary carries more
    /// than two faces. A push on such a face stays refused; a face away from
    /// the flaps can still be pushed normally.
    bool faceTouchesNonManifoldEdge(int face) const;

    /// Closes the `hole`-th opening of `face` (0-based, as in `faceLoops`
    /// without its outer loop) by turning that boundary into a face. The opening
    /// stops being one of the face's openings, so the rim has the old face on
    /// one side and the new face on the other: a third face cannot simply be
    /// welded onto a rim that already carries the geometry behind the opening.
    /// Returns the new face index, or -1 when there is no such opening.
    int fillOpening(int face, int hole);

    /// Closes a free boundary rim: an opening that no face stands behind, such as
    /// the hole a deleted face leaves. `rim` is the boundary's vertices in order,
    /// so the face uses those vertices instead of welding new corners onto them;
    /// a model can hold several vertices at one position, and a position lookup
    /// would have to guess which. A rim that lies in one plane becomes one face.
    /// A rim that folds, which is what an extruded profile's step leaves, is split
    /// at the chord that makes both halves as flat as possible, and each half
    /// becomes a face of its own: a single face through the fold would be bent,
    /// and the surfaces there are not. Every piece has to be added or none is, so
    /// a refused rim leaves the mesh untouched. Returns the number of faces
    /// added, or -1 when the rim cannot be closed.
    int fillRim(const std::vector<int>& rim);

    /// True when `point` lies on `face`'s plane, inside its outer loop or on
    /// its boundary, and outside every opening. Unlike `pointIsInsideFace` it
    /// accepts the boundary, because a cap that shares an edge with a face still
    /// covers the same patch. Tools use it to check a footprint before cutting.
    bool pointWithinFace(int face, const Vec3& point) const;

    /// The first face the segment from `from` to `to` crosses, with the fraction
    /// `t` along the segment. Both sides of a face count, so a probe can start
    /// inside a solid and still meet its walls. Hits closer than `tolerance`
    /// (in world units) to `from` are ignored, so a probe leaving a surface does
    /// not immediately meet that same surface again. Used by Walk for collision.
    bool firstFaceAlongSegment(const Vec3& from, const Vec3& to, double* t = nullptr,
                               int* face = nullptr, double tolerance = kWeldTolerance) const;

    /// The highest point of the mesh directly below `point`, or false when no
    /// face lies under it. `support` receives the hit position. The probe starts
    /// a hair above `point`, so a face the eye rests on is still found. Walk uses
    /// this to keep the eye at a constant height above the surface it crosses.
    bool supportBelow(const Vec3& point, Vec3* support = nullptr) const;

    /// Flat per-face colour. An unset face uses the renderer's default. The
    /// colour is keyed by the face's stable id, so it survives splits and
    /// rebuilds the same way a selection does.
    void setFaceColor(int face, const Vec3& color);
    void clearFaceColor(int face);
    bool hasFaceColor(int face) const;
    /// The face's colour, or black when it has none. Check `hasFaceColor`.
    Vec3 faceColor(int face) const;

    /// Per-face finish, stored on the face's stable id like the colour. Setting
    /// `Plain` is the same as clearing it.
    void setFaceFinish(int face, FaceFinish finish);
    FaceFinish faceFinish(int face) const;

    /// Soften/smooth. A softened edge is not drawn and the shading is averaged
    /// across it, so the facets of a curve read as one surface rather than as
    /// many separate planes. The flag is kept on the edge's stable id, which is
    /// what lets it survive the rebuilds an edit makes; an edge that is split
    /// loses it, because the two halves are new edges.
    void setEdgeSmooth(int halfEdge, bool smooth);
    bool isEdgeSmooth(int halfEdge) const;
    /// The same, for the edge running between two vertices: the file reader
    /// knows the pair and not the half-edge. False when no such edge exists.
    bool setEdgeSmoothBetween(int vertexA, int vertexB, bool smooth);
    /// How many edges carry the flag, so a caller can skip the smoothing pass
    /// when no face asks for it.
    std::size_t smoothEdgeCount() const { return smoothEdges_.size(); }
    /// Every face in the connected surface through `face`, crossing only edges
    /// that are softened. A curved wall made of many facets is one surface for
    /// selection and hover; a hard edge, such as a cylinder rim, stops the walk.
    std::vector<int> smoothSurfaceFaces(int face) const;

    /// Inserts a vertex on the edge starting at `halfEdge`, at the point on that
    /// segment closest to `position`. The vertex is inserted into both adjacent
    /// face loops, so no T-junction is left behind. Returns the vertex index
    /// (the existing endpoint when `position` snaps to one), or -1 on failure.
    int splitEdge(int halfEdge, const Vec3& position);

    /// The inverse of `splitEdge`: removes a vertex that sits in the middle of a
    /// straight edge and joins the two halves back into one. The vertex must be
    /// the shared end of exactly two collinear edges that have the same two
    /// faces on either side; anything else is refused, so deleting a real corner
    /// cannot silently reshape the solid. Returns false when the mesh is
    /// untouched.
    bool eraseSplitVertex(int vertex);

    /// Cuts `face` along the chord a-b, where both vertices are on that face's
    /// outer loop and are not adjacent. The two resulting faces keep the
    /// original winding, and the chord is shared between them. Openings stay
    /// with the half that contains them; a chord through an opening is refused.
    /// The first new face reuses `face`'s slot; the second is appended. Returns
    /// false on failure (the mesh is untouched).
    bool splitFace(int face, int vertexA, int vertexB);

    /// Cuts `face` along a polyline from `vertexA` to `vertexB`, both on the
    /// outer loop, with `path` the interior points in order (excluding the
    /// ends). This is how a U of drawn lines hanging from a face boundary
    /// closes into a face. An empty path is a plain chord. Refused when the face
    /// has openings, when a path point is on the boundary, or when the result
    /// would be degenerate. Returns false with the mesh untouched.
    bool splitFaceByPath(int face, int vertexA, int vertexB,
                         const std::vector<Vec3>& path);

    /// Removes a face. Edges that belonged only to it disappear with it; edges it
    /// shared with neighbours stay, so the surface is left open.
    bool removeFace(int face);

    /// Removes several faces in one rebuild, so a cut that clears a handful of
    /// cells does not rebuild the whole mesh once per cell.
    bool removeFaces(const std::vector<int>& faces);

    /// Removes a face that exactly fills an opening of another face and closes
    /// that opening with it, so the surrounding face stays one clean surface
    /// (erasing the middle circle of an offset circle gives one bigger circle
    /// back). The rim stays with any walls on a non-manifold edge. Returns
    /// false when the face does not fill an opening or the rebuild fails.
    bool removeFaceMergingOpening(int face);

    /// Returns the face whose opening this face exactly fills in the same
    /// plane, or -1.
    int faceFillsOpeningOf(int face) const;

    /// Eraser on an edge. Coplanar neighbours heal into one face; a hard edge
    /// (the edge of a box, where the two faces meet at an angle) takes both
    /// faces with it, and a border edge takes the single face that used it.
    /// Openings are preserved across an outer merge, and erasing the seam
    /// between a ring and an exact fill face dissolves that opening. Seams
    /// between two openings, or a partially filled opening, are refused.
    /// Returns false when the mesh could not be rebuilt.
    bool eraseEdge(int halfEdge);

    /// Offset: replaces `face` with an inner face plus a ring face between the
    /// old and new boundary, all in the face plane. The ring is one face whose
    /// opening is the inner boundary, so there are no seams between the corners
    /// (offsetting a circle gives two clean circles, not a fan of quads).
    /// Positive moves the boundary outward, negative inward. Every loop of a
    /// face with openings is offset together, so growing the face shrinks its
    /// openings and shrinking it grows them. An opening that another coplanar
    /// face fills (a plate with a shape drawn inside it) stays where it is: the
    /// plane there is already covered, so only the outer boundary moves. The
    /// inner face keeps the original face's id. Returns the inner face index, or
    /// -1 when the offset is degenerate or self-intersecting.
    int offsetFace(int face, double distance);

    /// Rounds the edge at `halfEdge` by replacing it with a strip of `segments`
    /// quad faces approximating a circular arc of `radius`. Both adjacent faces
    /// shrink to meet the fillet's tangent lines, and any end cap faces meeting
    /// the edge at its endpoints have their corners rounded.
    /// Refuses non-manifold edges, border edges (no twin), coplanar faces, concave
    /// edges, or a radius too large for the adjacent faces. An edge that ends at
    /// an already-rounded corner can be refused as well, when the faces at that
    /// end are the previous fillet's strip rather than a two-sided cap.
    /// `refusal`, when given, says which of these it was.
    /// Returns the face index of the first fillet face, or -1 on failure.
    int filletEdge(int halfEdge, double radius, int segments = 4,
                   FilletRefusal* refusal = nullptr);

    /// Router: replaces the straight convex edge at `halfEdge` with the
    /// profile `bit` cuts, in the same strip-and-cap construction as a fillet
    /// but with the bit's own shape and depth. `halfEdge`'s face is the
    /// reference face the router base rides on; its twin's face is the bearing
    /// face when the bit has a bearing. Refuses open, concave, coplanar,
    /// softened (curved) or too-short edges, and a profile larger than the
    /// faces beside the edge. Returns the first new strip face, or -1.
    int routerEdge(int halfEdge, const RouterBit& bit, RouterRefusal* refusal = nullptr);

    /// Checks whether `routerEdge` would accept this edge and bit without
    /// changing the mesh, so a tool can preview the cut or explain a refusal.
    RouterRefusal routerEdgeRefusal(int halfEdge, const RouterBit& bit) const;

    /// The offset polygon for a planar closed loop, in its own plane. Empty when
    /// the loop is degenerate, the offset collapses, or the result would cross
    /// itself. Positive moves outward. Shared by offsetFace and the tool preview.
    static std::vector<Vec3> offsetLoop(const std::vector<Vec3>& loop, double distance);

    /// Push/pull: moves `face` along its normal by `distance` (negative pushes
    /// in). Two cases, because they are different operations:
    ///
    /// - no stitched edges: the face stays in place as the low cap, a wall is
    ///   built on every boundary edge, and a new cap is added at the offset. A
    ///   rectangle pulled off the ground therefore becomes a closed box, not an
    ///   open shell. A face with openings becomes a ring solid: every loop gets
    ///   a wall and the far cap keeps the same openings.
    /// - any edge stitched to a neighbour: the face is part of a surface, so its
    ///   vertices move and the neighbours stretch with it — pushing the top of a
    ///   box makes it taller, pushing a wall slides that wall and stretches the
    ///   faces around it. If that would leave any face non-planar (half of a split
    ///   face, for example), the face becomes the top of a **step**: walls stand
    ///   where it was and the figure stays one solid. A neighbour that would fold
    ///   over is refused, unless its wall collapses exactly onto the edge it
    ///   already reaches — then the two meet and become one surface. A face with a border edge
    ///   (a side of a detached volume, which has no floor of its own) grows that
    ///   volume the same way instead of pulling its base off the floor. `asNew`
    ///   asks for a separate volume standing on the face instead of a step.
    ///
    /// Returns the moved face index, or -1. `refusal`, when given, says which
    /// guard said no.
    int extrudeFace(int face, double distance, bool asNew = false,
                    PushPullRefusal* refusal = nullptr);

    /// Builds a new volume standing on `face` without disturbing the face or
    /// its neighbours. The source face stays where it is and becomes the floor
    /// of the new volume, which is what Ctrl asks for. The volume's boundary is
    /// a copy, so it is a separate figure, not a step. Returns -1 when a swept
    /// wall would overlap a coplanar neighbouring face.
    int extrudeFaceDetached(int face, double distance, PushPullRefusal* refusal = nullptr);

    /// Raises `face` into the top of a step on the figure it belongs to: the
    /// face is replaced by walls standing on its own boundary and a cap, so the
    /// neighbours keep their shape and the result stays one closed solid. Only
    /// forward pushes; a push into the solid keeps the old behaviour. Returns
    /// the cap face index, or -1 when the walls cannot be placed.
    int extrudeFaceStep(int face, double distance, PushPullRefusal* refusal = nullptr);

    /// Pushes `face` into the solid where part of its boundary lies on the
    /// solid's surface, so the cut opens out of the side instead of building a
    /// wall in the neighbour's plane. `openEdges` are the loop edges whose wall
    /// would sweep into a coplanar neighbour (the edges `extrudeFaceStep` used
    /// to refuse); the neighbours across them are trimmed back to the cut floor.
    /// Only inward pushes, on a simple face with at least one interior edge and
    /// no opening. Returns the floor face, or -1 without touching the mesh.
    int extrudeFaceOpen(int face, double distance, const std::vector<int>& openEdges,
                        PushPullRefusal* refusal = nullptr);

    /// Cuts `face`'s footprint through the solid along -normal, opening the far
    /// face and any side face the footprint runs out through instead of leaving
    /// a floor. The solid must be a closed shell with a single opposing far face
    /// on the push line. Returns a face of the cut or -1 with `refusal` set; a
    /// refusal leaves the mesh untouched.
    int extrudeFaceThrough(int face, PushPullRefusal* refusal = nullptr);

    /// Translates the given vertices by `delta`. Connected faces are dragged
    /// with them and the move is refused (and rolled back) when any face would
    /// become non-planar.
    bool moveVertices(const std::vector<int>& vertices, const Vec3& delta);

    /// Rotates the given vertices around the line through `pivot` along `axis`
    /// by `angle` radians. Connected faces are dragged with them and the edit is
    /// refused (and rolled back) when any face would become non-planar.
    bool rotateVertices(const std::vector<int>& vertices, const Vec3& pivot, const Vec3& axis,
                        double angle);

    /// Scales the given vertices uniformly about `pivot` by `factor`.
    bool scaleVertices(const std::vector<int>& vertices, const Vec3& pivot, double factor);

    /// Scales along the world axes: `factors` holds the X, Y and Z multipliers.
    /// The planarity guard refuses a scale that would bend a face.
    bool scaleVertices(const std::vector<int>& vertices, const Vec3& pivot,
                       const Vec3& factors);

    /// Translates every vertex used by `faces` by `delta`, dragging the
    /// neighbours that share them. Refused (and rolled back) when a face would
    /// be left non-planar, because that would need new geometry rather than a
    /// move.
    bool moveFaces(const std::vector<int>& faces, const Vec3& delta);

    void clear();

    int vertexCount() const { return static_cast<int>(vertices_.size()); }
    int edgeCount() const { return static_cast<int>(edgeSlots_.size()); }
    int faceCount() const { return static_cast<int>(faces_.size()); }
    int halfEdgeCount() const { return static_cast<int>(halfEdges_.size()); }

    int nextFaceId() const { return nextFaceId_; }

    struct Delta {
        template <typename T>
        struct MapChange {
            int id = -1;
            bool hadValue = false;
            T value{};
        };

        bool fullFallback = false;
        std::vector<Vertex> altVertices;
        std::vector<HalfEdge> altHalfEdges;
        std::vector<Face> altFaces;
        std::unordered_map<int, Vec3> altColors;
        std::unordered_map<int, FaceFinish> altFinishes;
        std::unordered_map<int, bool> altSmoothEdges;

        std::size_t altVertexCount = 0;
        std::vector<std::pair<int, Vertex>> modifiedVertices;
        std::vector<Vertex> tailVertices;

        std::size_t altHalfEdgeCount = 0;
        std::vector<std::pair<int, HalfEdge>> modifiedHalfEdges;
        std::vector<HalfEdge> tailHalfEdges;

        std::size_t altFaceCount = 0;
        std::vector<std::pair<int, Face>> modifiedFaces;
        std::vector<Face> tailFaces;

        std::vector<MapChange<Vec3>> modifiedColors;
        std::vector<MapChange<FaceFinish>> modifiedFinishes;
        std::vector<MapChange<bool>> modifiedSmoothEdges;

        int altNextVertexId = 0;
        int altNextEdgeId = 0;
        int altNextFaceId = 0;

        bool empty() const;
        std::size_t memoryFootprint() const;
    };

    void beginDelta(Delta& target);
    void endDelta();
    void toggleDelta(Delta& delta);

    /// Bytes of heap this mesh is holding, near enough to decide whether an undo
    /// snapshot is worth keeping. Counts the vertex, half-edge and face arrays,
    /// each face's openings, and the edge-slot and material maps.
    std::size_t memoryFootprint() const;

    /// A copy that leaves out the derived lookup maps (the edge slots and the
    /// spatial hash). Undo snapshots use it: they only need the topology, and
    /// those maps are rebuilt from it on restore, which is cheaper than copying
    /// them on every edit. The result must go through `rebuildDerivedIndices`
    /// before anything reads it.
    Mesh copyWithoutIndices() const;

    /// Rebuilds the edge slots and the spatial hash from the half-edge and
    /// vertex arrays. The inverse of `copyWithoutIndices`.
    void rebuildDerivedIndices();

    const std::vector<Vertex>& vertices() const { return vertices_; }
    const std::vector<HalfEdge>& halfEdges() const { return halfEdges_; }
    const std::vector<Face>& faces() const { return faces_; }

    /// Stable identities of the current entities, in index order.
    int faceId(int face) const;
    int vertexId(int vertex) const;
    /// Identity of the undirected edge that `halfEdge` belongs to.
    int edgeId(int halfEdge) const;

    /// Reverse lookups: index of the entity with that stable id, or -1 when it
    /// no longer exists. For edges the returned index is any half-edge of the
    /// edge, preferring the one whose twin index is larger (the representative
    /// the pickers return).
    int faceIndexById(int id) const;
    int vertexIndexById(int id) const;
    int halfEdgeByEdgeId(int id) const;

    /// Outer vertex loop of a face, in winding order.
    std::vector<int> faceLoop(int face) const;
    /// Every loop of a face: the outer loop first, then each hole.
    std::vector<std::vector<int>> faceLoops(int face) const;
    const std::vector<int>& faceHoles(int face) const;
    bool faceHasHoles(int face) const;
    Vec3 faceCenter(int face) const;
    Vec3 faceNormal(int face) const;

    void bounds(Vec3& min, Vec3& max) const;

    /// Visits faces whose bounding boxes intersect the ray `rayOrigin + t * rayDir`
    /// for `0 < t <= maxT`. `visitor(face, maxT)` may tighten `maxT` as closer
    /// hits are found; setting `maxT <= 0` stops traversal.
    template <typename Visitor>
    void raycastFaces(const Vec3& rayOrigin, const Vec3& rayDir, double& maxT,
                      Visitor&& visitor) const
    {
        if (faces_.empty() || !(maxT > 0.0)) return;
        ensureFaceBvh();
        if (faceBvh_.nodes.empty()) return;

        const auto intersectBox = [&rayOrigin, &rayDir](const Vec3& boxMin, const Vec3& boxMax,
                                                        double limit, double& tNear) -> bool {
            double tMin = 0.0;
            double tMax = limit;
            for (int axis = 0; axis < 3; ++axis) {
                const double dir = rayDir[axis];
                if (dir == 0.0) {
                    if (rayOrigin[axis] < boxMin[axis] || rayOrigin[axis] > boxMax[axis])
                        return false;
                    continue;
                }
                const double inv = 1.0 / dir;
                double t0 = (boxMin[axis] - rayOrigin[axis]) * inv;
                double t1 = (boxMax[axis] - rayOrigin[axis]) * inv;
                if (t0 > t1) std::swap(t0, t1);
                if (t0 > tMin) tMin = t0;
                if (t1 < tMax) tMax = t1;
                if (tMin > tMax) return false;
            }
            tNear = tMin;
            return true;
        };

        double rootNear = 0.0;
        if (!intersectBox(faceBvh_.nodes[0].min, faceBvh_.nodes[0].max, maxT, rootNear)) return;

        std::array<int, 64> stack{};
        int sp = 0;
        stack[sp++] = 0;

        while (sp > 0) {
            const FaceBvhNode& node = faceBvh_.nodes[stack[--sp]];
            if (node.count > 0) {
                for (int i = 0; i < node.count; ++i) {
                    visitor(faceBvh_.faceIndices[static_cast<std::size_t>(node.left + i)], maxT);
                    if (!(maxT > 0.0)) return;
                }
                continue;
            }

            double leftNear = 0.0;
            double rightNear = 0.0;
            const bool hitLeft = node.left >= 0 && intersectBox(faceBvh_.nodes[node.left].min,
                                                                faceBvh_.nodes[node.left].max,
                                                                maxT, leftNear);
            const bool hitRight = node.right >= 0 && intersectBox(faceBvh_.nodes[node.right].min,
                                                                  faceBvh_.nodes[node.right].max,
                                                                  maxT, rightNear);
            if (hitLeft && hitRight) {
                // Push the farther child first so the closer child is popped first.
                if (leftNear < rightNear) {
                    if (sp < static_cast<int>(stack.size())) stack[sp++] = node.right;
                    if (sp < static_cast<int>(stack.size())) stack[sp++] = node.left;
                } else {
                    if (sp < static_cast<int>(stack.size())) stack[sp++] = node.left;
                    if (sp < static_cast<int>(stack.size())) stack[sp++] = node.right;
                }
            } else if (hitLeft) {
                if (sp < static_cast<int>(stack.size())) stack[sp++] = node.left;
            } else if (hitRight) {
                if (sp < static_cast<int>(stack.size())) stack[sp++] = node.right;
            }
        }
    }

    /// Visits faces whose bounding boxes intersect the axis-aligned box
    /// `[boxMin, boxMax]`. The visitor gets each face index; returning false
    /// stops the walk. A coplanar search over a small shape uses this to look
    /// at the few faces near it instead of every face in the model.
    template <typename Visitor>
    void facesInBox(const Vec3& boxMin, const Vec3& boxMax, Visitor&& visitor) const
    {
        if (faces_.empty()) return;
        ensureFaceBvh();
        if (faceBvh_.nodes.empty()) return;

        const auto intersects = [&boxMin, &boxMax](const Vec3& nodeMin, const Vec3& nodeMax) {
            for (int axis = 0; axis < 3; ++axis) {
                if (nodeMax[axis] < boxMin[axis] || nodeMin[axis] > boxMax[axis]) return false;
            }
            return true;
        };

        if (!intersects(faceBvh_.nodes[0].min, faceBvh_.nodes[0].max)) return;
        std::array<int, 64> stack{};
        int sp = 0;
        stack[sp++] = 0;
        while (sp > 0) {
            const FaceBvhNode& node = faceBvh_.nodes[stack[--sp]];
            if (node.count > 0) {
                for (int i = 0; i < node.count; ++i) {
                    const int face = faceBvh_.faceIndices[static_cast<std::size_t>(node.left + i)];
                    if (!visitor(face)) return;
                }
                continue;
            }
            if (node.left >= 0 && intersects(faceBvh_.nodes[node.left].min,
                                             faceBvh_.nodes[node.left].max)) {
                if (sp < static_cast<int>(stack.size())) stack[sp++] = node.left;
            }
            if (node.right >= 0 && intersects(faceBvh_.nodes[node.right].min,
                                              faceBvh_.nodes[node.right].max)) {
                if (sp < static_cast<int>(stack.size())) stack[sp++] = node.right;
            }
        }
    }

    /// Checks the structural invariants. Returns false and fills `error` when
    /// the mesh is corrupt. Used by the tests after every operation.
    /// Weld a free-standing cap face onto the open rim it covers and orient it
    /// outward. A saved file can hold a face copied by an old detached push
    /// whose vertices no longer match the shell behind it; closing that seam
    /// restores the solid. Returns true when a cap was repaired.
    bool repairDetachedCaps();

    bool validate(std::string* error = nullptr) const;

private:
    /// Softens the upright seams between the wall faces built by an extrusion
    /// when the base boundary turns gently there (a circle or arc). Each pair is
    /// one base loop and its matching raised loop; the rim stays hard.
    void softenExtrudedSeams(const std::vector<std::vector<int>>& baseLoops,
                             const std::vector<std::vector<int>>& topLoops);
    struct CellKey {
        long long x = 0;
        long long y = 0;
        long long z = 0;
        bool operator==(const CellKey& other) const
        {
            return x == other.x && y == other.y && z == other.z;
        }
    };

    struct EdgeKeyHash {
        std::size_t operator()(const std::pair<int, int>& key) const
        {
            return std::hash<long long>{}(static_cast<long long>(key.first) << 32 |
                                          static_cast<unsigned int>(key.second));
        }
    };

    struct CellKeyHash {
        std::size_t operator()(const CellKey& key) const
        {
            const auto h1 = std::hash<long long>{}(key.x);
            const auto h2 = std::hash<long long>{}(key.y);
            const auto h3 = std::hash<long long>{}(key.z);
            return h1 ^ (h2 << 1) ^ (h3 << 2);
        }
    };

    CellKey cellOf(const Vec3& position) const;
    void indexVertex(int index);

    std::vector<std::vector<int>> allLoops() const;
    /// Rebuilds faces, half-edges and edge slots from `loops`, keeping vertex
    /// indices stable and assigning each new face the id in `faceIds`. Edges that
    /// still run between the same two vertices keep their id. Builds into a
    /// scratch mesh, so a failure changes nothing.
    /// `holes`, when given, is parallel to `loops`; otherwise holes are carried
    /// over from the old face with the same id. This keeps splits and erases
    /// from silently filling existing openings.
    bool rebuildFromLoops(const std::vector<std::vector<int>>& loops,
                          const std::vector<int>& faceIds,
                          const std::vector<std::vector<std::vector<int>>>* holes = nullptr,
                          bool allowNonManifold = false);
    /// Inserts `position` between two connected vertices in every loop that uses
    /// that edge, and returns the new vertex. `allowNonManifold` lets the weld
    /// split an edge that already carries a third face, as a shape overhanging a
    /// solid's edge does; without it a fresh duplicate vertex is made instead.
    int insertVertexOnEdge(int from, int to, const Vec3& position,
                           bool allowNonManifold = false);

    /// Moves a fully stitched face's vertices along its normal, dragging the
    /// neighbours with it. Rolls back if any face would stop being planar.
    bool moveFaceAlongNormal(int face, double distance);

    /// True when `point` lies on the face's plane and strictly inside its outer
    /// loop. Used to spot a wall swept across a coplanar neighbour.
    bool pointIsInsideFace(int face, const Vec3& point) const;

    /// True when the wall a push sweeps from the edge `from`-`to` would land on
    /// top of the coplanar face across that edge. Two independent faces in one
    /// plane z-fight, so such a push has to be refused or built a different way.
    bool wallSweepsIntoNeighbour(int face, int from, int to, const Vec3& delta) const;

    /// True when the walls `face` would sweep along `delta` pass through a face
    /// of another solid. Contacts at either end of the sweep are contact, not
    /// crossing: a push that lands on another part is allowed.
    bool sweepsThroughAnotherSolid(int face, const Vec3& delta) const;

    /// Index of an existing face that already covers the whole patch `loop`
    /// (a cap about to be built), or -1. Such a cap would be a second face on
    /// one surface: two faces on the same plane, counted as one.
    int faceCoveringLoop(const std::vector<int>& loop, int skip) const;

    /// How far the solid extends from `face`'s centre along `direction` before
    /// another face is met, or infinity when nothing is. A recess must be
    /// shorter than this or it would leave the solid through the far side.
    double clearanceAlong(int face, const Vec3& direction) const;

    /// Applies absolute positions to the given vertices, then checks that every
    /// face is still planar and rolls the whole edit back if not. The shared
    /// path behind move, rotate and scale.
    bool applyVertexTargets(const std::vector<int>& vertices, const std::vector<Vec3>& targets);

    /// The push that would fold a neighbour flat instead lands on it. A wall
    /// standing on the face's boundary collapses when its moving corners reach
    /// the corners of its own far edge: the wall is dissolved, those corners
    /// weld together, and the pushed cap joins the coplanar face it lands on.
    /// Returns the resulting face index, or -1 when the push does not land on
    /// existing corners, in which case the caller keeps its refusal.
    int extrudeFaceMeet(int face, double distance);
    /// The walls standing on `face`'s boundary that a push of `distance` runs
    /// through, each with the fraction of the push at which it collapses: a
    /// quad with two of the face's corners and two still ones, each still
    /// corner lying on a moving corner's path at that same fraction.
    std::vector<std::pair<int, double>> throughWalls(int face, double distance) const;
    /// Dissolves `walls`, lands the face on their far corners and stretches the
    /// neighbours in between, leaving the face at the height the walls reached.
    /// Only safe on a scratch mesh: a refusal can come after vertices have moved.
    bool collapseThroughWalls(int face, double distance, const std::vector<int>& walls);
    /// A push that passes the far edge of a wall it would fold. One wall takes
    /// the original construction: the face meets the cap beside it and the merged
    /// cap is cut along the edge the wall stood on. Several walls folding at once
    /// is what that cannot take, so they are dissolved together and the rest of
    /// the push is taken again, through the next wall or as an ordinary step.
    /// Returns the raised face, or -1.
    int extrudeFacePast(int face, double distance);
    /// The one-wall half of the above, kept apart because its cap splice is the
    /// only place that shape is built.
    int extrudeFacePastSingleWall(int face, double distance);
    void rebuildSpatialHash();
    /// Drops vertices no face uses any more, which an erase leaves behind.
    void pruneUnusedVertices();

    /// Slot 0 holds the half-edge running low -> high, slot 1 high -> low.
    std::array<int, 2>& slotFor(int from, int to);

    /// Boundary loop of a group of faces that are being merged.
    std::vector<std::vector<int>> boundaryCyclesOf(const std::vector<int>& members) const;

    /// Largest recorded cut reach at a vertex id resolved near `point`, or zero
    /// when no still-existing cut end lies within `reach` of it.
    double routerCutReachNear(const Vec3& point, double reach) const;

    /// Cuts this mesh has already taken, for corner handling. Cleared with the
    /// mesh and not saved, so a reopened file starts without records.
    std::vector<RouterCutRecord> routerCuts_;
    std::vector<Vertex> vertices_;
    std::vector<HalfEdge> halfEdges_;
    std::vector<Face> faces_;

    int nextVertexId_ = 0;
    int nextEdgeId_ = 0;
    int nextFaceId_ = 0;

    std::unordered_map<std::pair<int, int>, std::array<int, 2>, EdgeKeyHash> edgeSlots_;
    std::unordered_map<CellKey, std::vector<int>, CellKeyHash> spatialHash_;
    /// Keyed by stable face id so a colour follows its face through rebuilds.
    std::unordered_map<int, Vec3> faceColors_;
    /// The same, for the finish. Plain faces are absent rather than stored.
    std::unordered_map<int, FaceFinish> faceFinishes_;
    /// Softened edges, by stable edge id. Hard edges are absent.
    std::unordered_map<int, bool> smoothEdges_;

    struct FaceBvhNode {
        Vec3 min{0.0};
        Vec3 max{0.0};
        int left = -1;
        int right = -1;
        int count = 0;
    };

    /// Derived acceleration structure for ray-face picking. Copies leave it
    /// dirty so undo snapshots and scratch meshes never pay to copy or build it.
    struct FaceBvhCache {
        std::vector<FaceBvhNode> nodes;
        std::vector<int> faceIndices;
        bool dirty = true;

        FaceBvhCache() = default;
        FaceBvhCache(const FaceBvhCache&) {}
        FaceBvhCache& operator=(const FaceBvhCache&)
        {
            nodes.clear();
            faceIndices.clear();
            dirty = true;
            return *this;
        }
        FaceBvhCache(FaceBvhCache&&) noexcept = default;
        FaceBvhCache& operator=(FaceBvhCache&&) noexcept = default;
    };

    void ensureFaceBvh() const;
    void invalidateFaceBvh() { faceBvh_.dirty = true; }

    void recordVertexBefore(int index);
    void recordHalfEdgeBefore(int index);
    void recordFaceBefore(int index);
    void recordColorBefore(int faceId);
    void recordFinishBefore(int faceId);
    void recordSmoothBefore(int edgeId);
    void promoteDeltaToFullFallback();

    struct DeltaJournal {
        Delta* target = nullptr;
        std::vector<int> seenVertices;
        std::vector<int> seenHalfEdges;
        std::vector<int> seenFaces;
        std::vector<int> seenColors;
        std::vector<int> seenFinishes;
        std::vector<int> seenSmoothEdges;

        DeltaJournal() = default;
        DeltaJournal(const DeltaJournal&) {}
        DeltaJournal& operator=(const DeltaJournal&)
        {
            clear();
            return *this;
        }
        DeltaJournal(DeltaJournal&&) noexcept = default;
        DeltaJournal& operator=(DeltaJournal&&) noexcept = default;

        void clear()
        {
            target = nullptr;
            seenVertices.clear();
            seenHalfEdges.clear();
            seenFaces.clear();
            seenColors.clear();
            seenFinishes.clear();
            seenSmoothEdges.clear();
        }
    };

    mutable FaceBvhCache faceBvh_;
    DeltaJournal deltaJournal_;
};

}  // namespace wb
