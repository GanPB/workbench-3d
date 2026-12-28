#pragma once

#include <glm/glm.hpp>

#include <vector>

#include "kernel/mesh.h"
#include "model/camera.h"

namespace wb {

/// What the cursor snapped to. Order matters: it is the drawing-tool
/// precedence, from most to least specific.
enum class SnapKind {
    None,
    Endpoint,
    Point,
    Midpoint,
    OnEdge,
    /// A line being drawn crosses an existing edge exactly. It is an On Edge
    /// hit refined to the crossing, so it ranks with OnEdge.
    Intersection,
    Parallel,
    Perpendicular,
    Axis,
    OnFace,
    OnGuide
};

struct SnapHit {
    bool valid = false;
    SnapKind kind = SnapKind::None;
    Vec3 point{0.0};
    int vertex = -1;
    int edge = -1;
    int segment = -1;
    int face = -1;
    /// Index into InferQuery::points when this is a stand-alone point snap.
    int marker = -1;
    Vec3 axis{0.0};
    /// When set, the snap aligned along a world axis with this reference point
    /// (for example, a vertex directly above or below), so the overlay draws a
    /// dotted alignment line between them.
    bool hasReference = false;
    Vec3 referencePoint{0.0};
    double pixelDistance = 0.0;
};

/// Human-readable name, used in the status bar.
const char* snapLabel(SnapKind kind);

/// Index of the world axis a direction follows (0 = X, 1 = Y, 2 = Z), or -1
/// when the direction is not aligned with one. The direction need not be unit
/// length. Used to colour inference and reference lines by the axis they hold.
int worldAxisOfDirection(const Vec3& direction);

/// Scratch shared by one cursor query: the camera projection of every mesh
/// vertex and the face under the cursor. `infer` and the tools it feeds use the
/// same cache, so a single hover projects the mesh once instead of three times
/// and casts the face-selecting ray once instead of twice. Call `clear()` when
/// the camera, mesh or cursor moves; the cache only skips work within one query.
struct PickCache {
    const Mesh* mesh = nullptr;
    const Camera* camera = nullptr;
    unsigned long long cameraRevision = 0;
    std::vector<glm::dvec2> screen;
    std::vector<unsigned char> visible;

    const Mesh* faceMesh = nullptr;
    const Camera* faceCamera = nullptr;
    unsigned long long faceCameraRevision = 0;
    int faceCount = -1;
    glm::dvec2 faceScreen{0.0};
    int face = -1;
    bool hasFace = false;

    /// The edges whose projection passes within the cursor's snap budget, so
    /// inference and the select tool share one scan of the mesh per query.
    const Mesh* edgeMesh = nullptr;
    const Camera* edgeCamera = nullptr;
    unsigned long long edgeCameraRevision = 0;
    int edgeVertexCount = -1;
    int edgeHalfEdgeCount = -1;
    glm::dvec2 edgeScreen{0.0};
    /// The tolerance the list was built with. A caller asking for a smaller
    /// budget reads the same list and filters by `nearbyEdgeDistances`.
    double edgeTolerance = -1.0;
    std::vector<int> nearbyEdges;
    std::vector<double> nearbyEdgeDistances;

    void clear()
    {
        mesh = nullptr;
        camera = nullptr;
        cameraRevision = 0;
        faceMesh = nullptr;
        faceCamera = nullptr;
        faceCameraRevision = 0;
        faceCount = -1;
        hasFace = false;
        face = -1;
        edgeMesh = nullptr;
        edgeCamera = nullptr;
        edgeCameraRevision = 0;
        edgeVertexCount = -1;
        edgeHalfEdgeCount = -1;
        edgeTolerance = -1.0;
        nearbyEdges.clear();
        nearbyEdgeDistances.clear();
    }
};

struct InferQuery {
    const Mesh* mesh = nullptr;
    /// Edges drawn outside any face. Without these, closing a triangle would not
    /// snap to the point it started from.
    const std::vector<Segment>* segments = nullptr;
    /// Tape measure guides: reference lines, not geometry, but points along them
    /// have to be snappable or a guide cannot be used to line anything up.
    const std::vector<Segment>* guides = nullptr;
    /// Stand-alone points: markers the user placed, snappable like endpoints so
    /// a line can be drawn exactly to one.
    const std::vector<PointMarker>* points = nullptr;
    const Camera* camera = nullptr;
    /// Optional scratch shared across one tool query; null builds locally.
    PickCache* cache = nullptr;
    glm::dvec2 screen{0.0};  // cursor, pixels from the top-left corner
    const Vec3* anchor = nullptr;
    double tolerancePixels = 10.0;
    bool allowAxis = true;
    /// Arrow-key axis lock: 0 = X, 1 = Y, 2 = Z, -1 = free inference. When set,
    /// the point stays on that world axis through the anchor (or the origin)
    /// however far the cursor is from the projected axis, because the user has
    /// explicitly asked to draw along it.
    int lockedAxis = -1;
    /// Line drawing may extend an edge-bound anchor to the opposite face
    /// boundary; other tools keep ordinary cursor inference.
    bool allowOppositeEdge = false;
    /// Line drawing also infers directions parallel or perpendicular to existing
    /// edges. Other tools leave this off so they do not become magnetic.
    bool allowDirections = false;
    /// While a line is being drawn, an on-edge hit lands on the exact point where
    /// the line crosses that edge, at the height the line is held at, instead of
    /// at the cursor's nearest point along the edge.
    bool allowIntersections = false;
    /// X-ray: the user is looking through the surfaces on purpose, so both
    /// picks and snaps may take geometry a face would otherwise hide. Without
    /// it a face covers everything behind it.
    bool seeThrough = false;
    /// A camera gesture (pan or orbit drag) moved both the view and the
    /// pointer. Tools that track a live drag by pointer steps must update
    /// their pointer baseline without treating the gesture as drag input.
    bool cameraGesture = false;
};

/// Finds the most specific piece of geometry under the cursor, falling back to
/// the ground plane. Pure: no Qt, no GL, no document ownership, so snapping can
/// be tested without a window.
SnapHit infer(const InferQuery& query);

/// Nearest face under the cursor, or -1. Used by selection and push/pull: the
/// face you see is the one whose plane the ray meets first inside its boundary.
int pickFace(const Mesh& mesh, const Camera& camera, const glm::dvec2& screen,
             PickCache* cache = nullptr);

/// Picks the nearest visible vertex within `tolerancePixels`, or -1. The
/// returned index is the mesh vertex index.
int pickVertex(const Mesh& mesh, const Camera& camera, const glm::dvec2& screen,
               double tolerancePixels = 10.0, PickCache* cache = nullptr);

/// Picks the nearest visible undirected mesh edge within `tolerancePixels`, or
/// -1. The returned index is one representative half-edge for that edge.
int pickEdge(const Mesh& mesh, const Camera& camera, const glm::dvec2& screen,
             double tolerancePixels = 10.0, PickCache* cache = nullptr);

/// Picks the nearest line drawn outside any face (`Document::looseEdges()`) within
/// `tolerancePixels`, or -1. Those lines are real geometry the user drew, so
/// they are picked, selected and erased like mesh edges.
int pickSegment(const std::vector<Segment>& segments, const Camera& camera,
                const glm::dvec2& screen, double tolerancePixels = 10.0);

/// Picks the nearest tape-measure guide within `tolerancePixels`, or -1. A
/// guide is drawn as an infinite line through its two measured points, so it is
/// picked along that whole line rather than only between the points; otherwise
/// the long line on screen was only selectable in its middle.
int pickGuide(const std::vector<Segment>& guides, const Camera& camera,
              const glm::dvec2& screen, double tolerancePixels = 10.0);

/// Picks the nearest dimension within `tolerancePixels`, or -1. A dimension is
/// drawn as a line lifted clear of the measured span plus the two extension
/// lines joining it back to the anchors, and all three are pickable, so clicking
/// either the value or the line selects it.
int pickDimension(const std::vector<Dimension>& dimensions, const Camera& camera,
                  const glm::dvec2& screen, double tolerancePixels = 10.0);

/// True when a face lies between the eye and `point`, so the point is hidden
/// from this view. Picking uses it to ignore geometry behind surfaces; x-ray
/// drawing turns it off, because then looking through them is the point.
bool hiddenBehindFaces(const Mesh& mesh, const Camera& camera, const Vec3& point);

/// Point on the edge `halfEdge` nearest to the cursor, by picking the nearest
/// point of its projected segment. Used to depth-test an edge candidate.
Vec3 closestPointOnHalfEdge(const Mesh& mesh, const Camera& camera, int halfEdge,
                            const glm::dvec2& screen);

/// The same for a drawn line.
Vec3 closestPointOnSegment(const Segment& segment, const Camera& camera,
                           const glm::dvec2& screen);

}  // namespace wb
