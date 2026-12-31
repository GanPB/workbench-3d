// Line, rectangle, circle, polygon and arc drawing tests, plus inference.
#include "tools_test_support.h"

namespace {

void rectangleWithTypedSize()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::RectangleTool tool(document);
    tool.activate();

    const wb::InferQuery start = queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0));
    check(!tool.click(start), "the first rectangle click only places the corner");
    check(tool.hasCorner(), "the rectangle tool remembers the first corner");

    check(tool.applySize(4.0, 3.0), "typed size commits the rectangle");
    check(!tool.hasCorner(), "the tool resets after committing");

    const wb::Mesh& mesh = document.mesh();
    check(mesh.faceCount() == 1, "typed rectangle is one face, got " +
                                     std::to_string(mesh.faceCount()));
    check(mesh.vertexCount() == 4, "typed rectangle has four corners, got " +
                                       std::to_string(mesh.vertexCount()));
    check(near(area(document), 12.0, 1e-6), "rectangle area is 4 x 3 = 12");
    check(mesh.faces()[0].normal.z > 0.99, "rectangle normal points up");
    check(mesh.faceLoop(0).size() == 4, "rectangle loop has four vertices");
    checkValid(document, "after a typed rectangle");
    check(document.revision() > 1, "committing bumps the revision");
}

void rectangleByClicks()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::RectangleTool tool(document);
    tool.activate();

    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "first click places the corner");
    check(tool.click(queryAt(camera, document, wb::Vec3(3.0, 2.0, 0.0))),
          "second click commits the rectangle");

    const wb::Mesh& mesh = document.mesh();
    check(mesh.faceCount() == 1, "clicked rectangle is one face");
    // Clicked corners come back through a float projection matrix, so a click
    // lands within a fraction of a millimetre of the aimed point.
    check(near(area(document), 6.0, 1e-3),
          "clicked rectangle area is 6, got " + std::to_string(area(document)));
    checkValid(document, "after a clicked rectangle");
}

void inferenceHits()
{
    wb::Document document;
    Camera camera = testCamera();

    // A 4 x 3 rectangle at the origin: corners (0,0) (4,0) (4,3) (0,3).
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)});

    const wb::SnapHit endpoint = wb::infer(queryAt(camera, document, wb::Vec3(4.0, 0.0, 0.0)));
    check(endpoint.valid, "an endpoint is inferred");
    check(endpoint.kind == wb::SnapKind::Endpoint, "corner snaps as an endpoint, got " +
                                                       std::string(wb::snapLabel(endpoint.kind)));
    check(glm::distance(endpoint.point, wb::Vec3(4.0, 0.0, 0.0)) < 1e-9,
          "endpoint is at the corner");

    const wb::SnapHit midpoint = wb::infer(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0)));
    check(midpoint.kind == wb::SnapKind::Midpoint, "edge centre snaps as a midpoint, got " +
                                                       std::string(wb::snapLabel(midpoint.kind)));
    check(glm::distance(midpoint.point, wb::Vec3(2.0, 0.0, 0.0)) < 1e-9,
          "midpoint is at the edge centre");

    // A tight tolerance: the midpoint of this 3 m edge is only a few pixels
    // away, and midpoints outrank on-edge points.
    const wb::SnapHit onEdge =
        wb::infer(queryAt(camera, document, wb::Vec3(0.0, 1.0, 0.0), 1.5));
    check(onEdge.kind == wb::SnapKind::OnEdge, "a point along an edge snaps on edge, got " +
                                                   std::string(wb::snapLabel(onEdge.kind)));
    check(glm::distance(onEdge.point, wb::Vec3(0.0, 1.0, 0.0)) < 1e-9,
          "perspective edge snapping keeps the point under the cursor");

    // Starting away from the midpoint, the cursor can approach the opposite
    // boundary from inside the face and still land on that boundary.
    wb::InferQuery across = queryAt(camera, document, wb::Vec3(3.5, 1.0, 0.0));
    const wb::Vec3 edgeAnchor(0.0, 1.0, 0.0);
    across.anchor = &edgeAnchor;
    across.allowOppositeEdge = true;
    const wb::SnapHit opposite = wb::infer(across);
    check(opposite.kind == wb::SnapKind::OnEdge,
          "an off-centre cross-face line finds the opposite edge, got " +
              std::string(wb::snapLabel(opposite.kind)));
    check(glm::distance(opposite.point, wb::Vec3(4.0, 1.0, 0.0)) < 1e-6,
          "the opposite-edge inference lands at the boundary");

    // When the cursor is actually over the parallel edge, the straight-across
    // point must win over the generic nearest point on that edge.
    wb::InferQuery aligned = queryAt(camera, document, wb::Vec3(4.0, 1.02, 0.0));
    aligned.anchor = &edgeAnchor;
    aligned.allowOppositeEdge = true;
    const wb::SnapHit straight = wb::infer(aligned);
    check(straight.kind == wb::SnapKind::Parallel,
          "a near-opposite-edge hover reports the straight inference");
    check(glm::distance(straight.point, wb::Vec3(4.0, 1.0, 0.0)) < 1e-6,
          "the straight inference lands at the aligned boundary point");

    // Along the X axis from the corner, with no geometry out there: axis lock.
    wb::InferQuery axisQuery = queryAt(camera, document, wb::Vec3(6.0, 0.0, 0.0));
    const wb::Vec3 anchor(0.0, 0.0, 0.0);
    axisQuery.anchor = &anchor;
    const wb::SnapHit axis = wb::infer(axisQuery);
    check(axis.kind == wb::SnapKind::Axis, "the cursor locks to the X axis, got " +
                                               std::string(wb::snapLabel(axis.kind)));
    check(std::abs(axis.axis.x) > 0.5, "the locked axis is X");
    check(std::abs(axis.point.y) < 1e-9 && std::abs(axis.point.z) < 1e-9,
          "axis inference stays on the axis line");
}

/// Line drawing infers directions parallel and perpendicular to an existing
/// edge, not just the world axes.
void directionInference()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addEdge(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 1.0, 0.0));

    const wb::Vec3 anchor(0.0, 2.0, 0.0);

    wb::InferQuery parallelQuery = queryAt(camera, document, wb::Vec3(1.0, 3.0, 0.0));
    parallelQuery.anchor = &anchor;
    parallelQuery.allowDirections = true;
    const wb::SnapHit parallel = wb::infer(parallelQuery);
    check(parallel.kind == wb::SnapKind::Parallel, "a diagonal edge offers a parallel direction, got " +
                                                       std::string(wb::snapLabel(parallel.kind)));
    check(glm::distance(parallel.point, wb::Vec3(1.0, 3.0, 0.0)) < 1e-6,
          "the parallel point lies on the inferred line");

    wb::InferQuery perpendicularQuery = queryAt(camera, document, wb::Vec3(-1.0, 3.0, 0.0));
    perpendicularQuery.anchor = &anchor;
    perpendicularQuery.allowDirections = true;
    const wb::SnapHit perpendicular = wb::infer(perpendicularQuery);
    check(perpendicular.kind == wb::SnapKind::Perpendicular,
          "the same edge offers a perpendicular direction, got " +
              std::string(wb::snapLabel(perpendicular.kind)));
    check(glm::distance(perpendicular.point, wb::Vec3(-1.0, 3.0, 0.0)) < 1e-6,
          "the perpendicular point lies on the inferred line");

    // The path is opt-in: other tools do not acquire the direction snap.
    wb::InferQuery plain = parallelQuery;
    plain.allowDirections = false;
    const wb::SnapHit withoutDirections = wb::infer(plain);
    check(withoutDirections.kind != wb::SnapKind::Parallel,
          "direction inference is off unless a drawing tool asks for it");
}

/// The world axes double as guides: an empty document lets a point land on the
/// red, green or blue axis line, the arrow-key lock holds a point on a chosen
/// axis, and geometry under the cursor still outranks an axis guide.
void axisGuidesAndLock()
{
    Camera camera = testCamera();
    wb::Document empty;

    // Two pixels off the projected red axis is inside the snap tolerance, so the
    // point comes back exactly on the axis instead of on the ground below it.
    wb::InferQuery nearAxis = queryAt(camera, empty, wb::Vec3(3.0, 0.0, 0.0));
    nearAxis.screen += glm::dvec2(0.0, 2.0);
    const wb::SnapHit guide = wb::infer(nearAxis);
    check(guide.kind == wb::SnapKind::Axis,
          "an empty document snaps to the red axis, got " +
              std::string(wb::snapLabel(guide.kind)));
    check(std::abs(guide.axis.x) > 0.5, "the guide is the X axis");
    check(std::abs(guide.point.y) < 1e-9 && std::abs(guide.point.z) < 1e-9,
          "the guided point lies exactly on the red axis");
    check(guide.point.x > 1.0 && guide.point.x < 5.0,
          "the guided point stays near the cursor");

    // The explicit lock holds the point on the requested axis even when the
    // cursor is far from the projected line.
    wb::InferQuery locked = queryAt(camera, empty, wb::Vec3(2.0, 0.0, 3.0));
    locked.lockedAxis = 2;
    const wb::SnapHit vertical = wb::infer(locked);
    check(vertical.kind == wb::SnapKind::Axis,
          "the arrow-key lock reports an axis snap, got " +
              std::string(wb::snapLabel(vertical.kind)));
    check(std::abs(vertical.axis.z) > 0.9, "the lock holds the blue axis");
    check(std::abs(vertical.point.x) < 1e-9 && std::abs(vertical.point.y) < 1e-9,
          "the locked point stays on the blue axis");
    // Perspective means the cursor's screen height maps to a slightly nearer
    // point on the axis; it only has to be at the cursor, up in the air.
    check(vertical.point.z > 1.0 && vertical.point.z < 4.0,
          "the locked point follows the cursor up the axis, got " +
              std::to_string(vertical.point.z));

    // A line locked to the blue axis, with the length typed: the axis has to
    // drive the segment, not only the inferred preview point.
    wb::Document document;
    wb::LineTool tool(document);
    tool.activate();
    const wb::InferQuery start = queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0));
    check(!tool.click(start), "the first line click only sets the anchor");

    wb::InferQuery lockedLine = queryAt(camera, document, wb::Vec3(2.0, 0.0, 3.0));
    lockedLine.lockedAxis = 2;
    tool.hover(lockedLine);
    check(tool.snap().kind == wb::SnapKind::Axis && std::abs(tool.snap().axis.z) > 0.9,
          "the line tool previews on the locked blue axis");
    check(tool.applyLength(2.0), "a typed length commits on the locked axis");

    const std::vector<wb::Segment>& edges = document.looseEdges();
    check(edges.size() == 1, "the locked line left one loose edge, got " +
                                 std::to_string(edges.size()));
    if (edges.size() == 1) {
        check(near(edges[0].a.x, 0.0) && near(edges[0].a.y, 0.0) &&
                  near(edges[0].b.x, 0.0) && near(edges[0].b.y, 0.0),
              "the committed segment runs up the blue axis");
        check(near(edges[0].b.z, 2.0, 1e-9), "the segment takes the typed length");
    }

    // Geometry under the cursor wins over an axis guide: clicking a face near an
    // axis must not jump onto a point of the axis far from the surface.
    wb::Document faced;
    faced.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                   wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
    const wb::SnapHit onFace = wb::infer(queryAt(camera, faced, wb::Vec3(2.0, 0.04, 0.0)));
    check(onFace.kind != wb::SnapKind::Axis,
          "a face near the axis still wins over the axis guide, got " +
              std::string(wb::snapLabel(onFace.kind)));
}

void lineSplitsFace()
{
    wb::Document document;
    Camera camera = testCamera();

    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)});
    const double originalArea = area(document);

    wb::LineTool tool(document);
    tool.activate();

    const wb::InferQuery start = queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0));
    check(!tool.click(start), "the first line click only sets the anchor");
    check(tool.hasAnchor(), "the line tool holds an anchor");

    const wb::InferQuery end = queryAt(camera, document, wb::Vec3(2.0, 3.0, 0.0));
    check(tool.click(end), "the second line click cuts the face");

    const wb::Mesh& mesh = document.mesh();
    check(mesh.faceCount() == 2, "the face is split in two, got " +
                                     std::to_string(mesh.faceCount()));
    check(mesh.vertexCount() == 6, "both cut points became vertices, got " +
                                       std::to_string(mesh.vertexCount()));
    check(mesh.edgeCount() == 7, "the shared edge is real, got " +
                                     std::to_string(mesh.edgeCount()) + " edges");
    check(near(area(document), originalArea, 1e-6), "splitting preserves total area");
    checkValid(document, "after splitting a face");

    for (int face = 0; face < mesh.faceCount(); ++face) {
        check(mesh.faces()[face].normal.z > 0.99, "both halves keep the up normal");
        check(mesh.faceLoop(face).size() == 4, "each half is a quad");
    }

    // The halves share the cut: it must have a twin on both sides.
    int shared = 0;
    for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = mesh.halfEdges()[h];
        if (edge.twin < 0) continue;
        const wb::Vec3 a = mesh.vertices()[edge.origin].position;
        const wb::Vec3 b = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
        if (std::abs(a.x - 2.0) < 1e-9 && std::abs(b.x - 2.0) < 1e-9) ++shared;
    }
    check(shared == 2, "the cut edge is shared by both halves, found " +
                           std::to_string(shared) + " half-edges");
}

void triangleClosesIntoFace()
{
    wb::Document document;
    Camera camera = testCamera();
    // Off the symmetric default view: in the isometric default, a point that
    // moves (+x, -y) projects onto the same screen column as its anchor, and the
    // Z-axis inference legitimately captures the cursor there.
    camera.orbit(53.0, -17.0);

    wb::LineTool tool(document);
    tool.activate();

    const wb::Vec3 a(0.0, 0.0, 0.0);
    const wb::Vec3 b(2.0, 0.0, 0.0);
    const wb::Vec3 c(0.0, 2.0, 0.0);

    check(!tool.click(queryAt(camera, document, a)), "the first click only sets the anchor");
    check(tool.click(queryAt(camera, document, b)), "the second click draws the first edge");
    check(document.looseEdges().size() == 1, "one loose edge exists so far");

    // A loose edge is not in the mesh, but its midpoint must still snap, or
    // chaining would feel broken.
    const wb::SnapHit looseMidpoint = wb::infer(queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.0)));
    check(looseMidpoint.kind == wb::SnapKind::Midpoint,
          "a drawn line's midpoint snaps as a midpoint, got " +
              std::string(wb::snapLabel(looseMidpoint.kind)));

    check(tool.click(queryAt(camera, document, c)), "the third click draws the second edge");
    check(document.looseEdges().size() == 2, "two loose edges exist so far");

    // The closing click has to land on the very first point.
    check(tool.click(queryAt(camera, document, a)), "the closing click commits");
    check(tool.snap().kind == wb::SnapKind::Endpoint,
          "the closing point snaps to an endpoint, got " +
              std::string(wb::snapLabel(tool.snap().kind)));
    check(glm::distance(tool.snap().point, a) < 1e-9, "the closing point is the first point");

    check(document.mesh().faceCount() == 1, "a closed loop becomes one face, got " +
                                                std::to_string(document.mesh().faceCount()));
    check(document.looseEdges().empty(), "the loose edges are consumed by the face");
    check(document.mesh().vertexCount() == 3, "the triangle has three vertices");
    check(near(area(document), 2.0, 1e-6), "triangle area is 2, got " +
                                               std::to_string(area(document)));
    check(document.mesh().faces()[0].normal.z > 0.99, "the triangle normal points up");
    checkValid(document, "after closing a triangle");
}

/// Clicking two opposite corners of a tilted rectangular opening (such as a
/// bevelled corner left by removing a wedge from a cube) aligns the rectangle
/// to the existing border edges and fills the missing tilted face.
void rectangleFillsATiltedOpening()
{
    wb::Document document;
    Camera camera = testCamera();

    check(document.addFace({{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 1.0, 0.0}}),
          "cube base is built");
    check(document.extrudeFace(0, 1.0) >= 0, "cube is extruded");

    // Split the top face along x = 0.5 and draw diagonals down both sides to
    // the bottom-right corner, then delete the wedge faces to leave a tilted
    // rectangular opening.
    check(document.addEdge({0.5, 0.0, 1.0}, {0.5, 1.0, 1.0}), "top face is split");
    check(document.addEdge({0.5, 0.0, 1.0}, {1.0, 0.0, 0.0}), "front diagonal is drawn");
    check(document.addEdge({0.5, 1.0, 1.0}, {1.0, 1.0, 0.0}), "back diagonal is drawn");

    std::vector<int> wedgeFaces;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 c = document.mesh().faceCenter(face);
        const wb::Vec3 n = document.mesh().faceNormal(face);
        const bool rightTop = n.z > 0.9 && c.x > 0.6;
        const bool rightWall = n.x > 0.9;
        const bool frontTri = n.y < -0.9 && c.x + 0.5 * c.z > 1.05;
        const bool backTri = n.y > 0.9 && c.x + 0.5 * c.z > 1.05;
        if (rightTop || rightWall || frontTri || backTri)
            wedgeFaces.push_back(document.mesh().faceId(face));
    }
    check(wedgeFaces.size() == 4,
          "four wedge faces are identified, got " + std::to_string(wedgeFaces.size()));
    for (int faceId : wedgeFaces) {
        const int face = document.mesh().faceIndexById(faceId);
        check(face >= 0 && document.mesh().removeFace(face), "wedge face is removed");
    }

    const int facesBefore = document.mesh().faceCount();
    wb::RectangleTool rectangle(document);
    rectangle.activate();
    check(!rectangle.click(queryAt(camera, document, wb::Vec3(0.5, 0.0, 1.0), 10.0)),
          "first corner on the tilted opening anchors");
    check(rectangle.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0), 10.0)),
          "second corner fills the tilted rectangular opening");
    check(document.mesh().faceCount() == facesBefore + 1,
          "one tilted face is added, got " +
              std::to_string(document.mesh().faceCount() - facesBefore));

    bool foundTilted = false;
    const wb::Vec3 expectedNormal = glm::normalize(wb::Vec3(1.0, 0.0, 0.5));
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 c = document.mesh().faceCenter(face);
        const wb::Vec3 n = document.mesh().faceNormal(face);
        if (glm::distance(c, wb::Vec3(0.75, 0.5, 0.5)) < 1e-4 &&
            std::abs(glm::dot(n, expectedNormal)) > 0.999) {
            foundTilted = true;
            break;
        }
    }
    check(foundTilted, "the added face sits in the tilted opening with the right normal");
    checkValid(document, "after filling a tilted opening with the rectangle tool");
}

/// An opening can fold: erasing two adjacent faces of a solid leaves one rim
/// that bends along the line where they met. No rectangle covers a folded rim —
/// it is built on one plane and misses the rest, or is refused — so two clicks on
/// the rim close the rim itself, one face per planar part.
void rectangleClosesAFoldedRim()
{
    wb::Document document;
    const wb::Vec3 a(-1.0, -1.0, -1.0), b(1.0, -1.0, -1.0), c(1.0, 1.0, -1.0),
        d(-1.0, 1.0, -1.0);
    const wb::Vec3 e(-1.0, -1.0, 1.0), f(1.0, -1.0, 1.0), g(1.0, 1.0, 1.0), h(-1.0, 1.0, 1.0);
    check(document.addFace({a, d, c, b}), "the cube's bottom is built");
    check(document.addFace({e, f, g, h}), "the cube's top is built");
    check(document.addFace({a, b, f, e}), "the cube's front is built");
    check(document.addFace({d, h, g, c}), "the cube's back is built");
    check(document.addFace({a, e, h, d}), "the cube's left side is built");
    check(document.addFace({b, c, g, f}), "the cube's right side is built");
    check(document.mesh().faceCount() == 6, "the cube is closed");

    int topId = -1;
    int rightId = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 normal = document.mesh().faceNormal(face);
        if (normal.z > 0.9) topId = document.mesh().faceId(face);
        if (normal.x > 0.9) rightId = document.mesh().faceId(face);
    }
    check(topId >= 0 && document.eraseFace(document.mesh().faceIndexById(topId)),
          "the top is erased");
    check(rightId >= 0 && document.eraseFace(document.mesh().faceIndexById(rightId)),
          "the right side is erased");
    check(document.mesh().faceCount() == 4, "the cube is open along two faces");
    check(freeEdges(document) == 6,
          "the hole is one folded rim of six edges, got " +
              std::to_string(freeEdges(document)));

    Camera camera = testCamera();
    wb::RectangleTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, b)), "the first corner is on the folded rim");
    check(tool.hasCorner(), "the first corner is placed");
    tool.hover(queryAt(camera, document, g));
    check(tool.click(queryAt(camera, document, g)), "the second corner closes the opening");
    check(!tool.refused(), "closing the folded rim is not refused");
    check(document.mesh().faceCount() == 6,
          "both missing faces are back, got " + std::to_string(document.mesh().faceCount()) +
              " faces");
    check(freeEdges(document) == 0,
          "the solid is closed again, got " + std::to_string(freeEdges(document)) +
              " free edges");
    bool topBack = false;
    bool sideBack = false;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 normal = document.mesh().faceNormal(face);
        const wb::Vec3 center = document.mesh().faceCenter(face);
        if (normal.z > 0.9 && glm::distance(center, wb::Vec3(0.0, 0.0, 1.0)) < 1e-6) topBack = true;
        if (normal.x > 0.9 && glm::distance(center, wb::Vec3(1.0, 0.0, 0.0)) < 1e-6) sideBack = true;
    }
    check(topBack, "the top is back in its own plane");
    check(sideBack, "the side is back in its own plane");
    checkValid(document, "after closing a folded rim with the rectangle tool");

    // Both parts of the fill are one edit: one undo takes the whole opening back.
    check(document.undo(), "the rim fill is one undo step");
    check(document.mesh().faceCount() == 4 && freeEdges(document) == 6,
          "undo reopens the folded rim");
    check(document.redo(), "the rim fill redoes in one step");
    check(document.mesh().faceCount() == 6 && freeEdges(document) == 0,
          "redo closes the folded rim again");
}

/// Drawing along an edge or axis snaps to a point directly aligned along a
/// world axis with an existing vertex (such as a 50 mm mark on the edge below)
/// and records that vertex as the reference for the dotted alignment line.
void edgeSnapAlignsWithVertexBelow()
{
    wb::Document document;
    Camera camera = testCamera();
    camera.setViewport(1280, 800);
    camera.setTarget(wb::Vec3(0.2, 0.2, 0.2));
    camera.setDistance(1.2);

    check(document.addFace({{0.0, 0.0, 0.0}, {0.4, 0.0, 0.0}, {0.4, 0.4, 0.0}, {0.0, 0.4, 0.0}}),
          "400 mm base is built");
    check(document.extrudeFace(0, 0.4) >= 0, "400 mm cube is extruded");

    // Draw a 50 mm line along the bottom front edge, leaving a vertex at x = 0.05.
    check(document.addEdge({0.0, 0.0, 0.0}, {0.05, 0.0, 0.0}),
          "50 mm segment is drawn on the bottom edge");

    // Start drawing along the parallel top front edge from (0, 0, 0.4).
    const wb::Vec3 anchor(0.0, 0.0, 0.4);
    wb::LineTool line(document);
    line.activate();
    check(!line.click(queryAt(camera, document, anchor, 10.0)),
          "top corner anchors the line tool");

    // Hover slightly past 50 mm on the top edge (within snap tolerance of x = 0.05).
    const wb::InferQuery near50 = queryAt(camera, document, wb::Vec3(0.052, 0.0, 0.4), 10.0);
    line.hover(near50);
    check(line.snap().valid, "hovering near 50 mm produces a snap");
    check(line.snap().kind == wb::SnapKind::Intersection,
          "the snap refines to an Intersection with the vertex below");
    check(glm::distance(line.snap().point, wb::Vec3(0.05, 0.0, 0.4)) < 1e-6,
          "the snap lands at exactly 50 mm on the top edge");
    check(line.snap().hasReference &&
              glm::distance(line.snap().referencePoint, wb::Vec3(0.05, 0.0, 0.0)) < 1e-6,
          "the snap carries the 50 mm vertex below as its dotted-line reference");
}

/// A circle drawn in the middle of a table top splits the top into a ring and
/// a disc; the disc is its own face, selectable and pushable.
void circleOnAFaceIsItsOwnFace()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({{0.0, 0.0, 0.0}, {4.0, 0.0, 0.0}, {4.0, 4.0, 0.0}, {0.0, 4.0, 0.0}});
    document.extrudeFace(0, 2.0);

    wb::CircleTool circle(document, 24, "Circle");
    circle.activate();
    circle.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0)));
    check(circle.applyRadius(0.6), "the circle commits on the table top");
    check(document.mesh().faceCount() == 7, "the top is a ring plus the disc");

    glm::dvec2 centre;
    check(camera.project(wb::Vec3(2.0, 2.0, 2.0), centre), "the disc centre projects");
    const int disc = wb::pickFace(document.mesh(), camera, centre);
    check(disc >= 0, "the disc is its own face");

    wb::SelectTool select(document);
    select.activate();
    select.hover(queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0), 10.0));
    check(select.hoveredKind() == wb::SelectionKind::Face && select.hoveredFace() == disc,
          "the select tool takes the disc, not the ring around it");
    select.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0), 10.0), false);
    check(document.selection().faces.size() == 1 && document.selection().faces.front() == disc,
          "clicking selects exactly the disc");

    wb::PushPullTool push(document);
    push.activate();
    push.hover(queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0)));
    check(push.hoveredFace() == disc, "push/pull takes the disc");
    push.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0)));
    check(push.applyDistance(0.4), "the disc can be push/pulled on its own");
    checkValid(document, "after pushing a circle inside a face");
}

void circleAndPolygon()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::CircleTool circle(document, 24, "Circle");
    circle.activate();
    check(!circle.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the first circle click only sets the centre");
    check(circle.hasCentre(), "the circle has a centre");
    check(circle.applyRadius(1.0), "a typed radius commits the circle");

    check(document.mesh().faceCount() == 1, "a circle is one face");
    check(document.mesh().vertexCount() == 24, "24 segments give 24 vertices, got " +
                                                   std::to_string(document.mesh().vertexCount()));
    check(std::abs(area(document) - 3.1068) < 0.02, "24-gon area is close to pi, got " +
                                                       std::to_string(area(document)));
    check(document.mesh().faces()[0].normal.z > 0.99, "the circle faces up");
    checkValid(document, "after a circle");

    wb::CircleTool polygon(document, 6, "Polygon");
    polygon.activate();
    check(!polygon.click(queryAt(camera, document, wb::Vec3(5.0, 5.0, 0.0))),
          "the first polygon click sets the centre");
    check(polygon.click(queryAt(camera, document, wb::Vec3(7.0, 5.0, 0.0))),
          "the second click commits the polygon");

    check(document.mesh().faceCount() == 2, "two faces now, got " +
                                                std::to_string(document.mesh().faceCount()));
    check(document.mesh().vertexCount() == 30, "24 + 6 vertices, got " +
                                                  std::to_string(document.mesh().vertexCount()));
    check(near(area(document) - 3.1068, 10.3923, 0.02), "hexagon area is 3*sqrt(3)/2 * r^2");
    checkValid(document, "after a polygon");

    // Both are single undo steps.
    check(document.undo(), "the polygon can be undone");
    check(document.mesh().faceCount() == 1, "the circle is the only face again");
    check(document.undo(), "the circle can be undone too");
    check(document.empty(), "nothing is left");
}

/// A drawn circle, polygon or arc keeps hard edges so its outline is drawn on
/// the face it sits on. Softening them at creation hid the circle completely
/// against the coplanar face, so a hole could not be placed.
void curvesStayVisibleWhenDrawn()
{
    {
        wb::Document document;
        Camera camera = testCamera();

        wb::CircleTool circle(document, 24, "Circle");
        circle.activate();
        check(!circle.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
              "the first circle click only sets the centre");
        check(circle.applyRadius(1.0), "the circle is committed");

        check(document.mesh().faceCount() == 1, "the circle is one face");
        check(document.mesh().smoothEdgeCount() == 0,
              "a flat circle keeps its hard outline, got " +
                  std::to_string(document.mesh().smoothEdgeCount()) + " soft edges");
        const wb::RenderMesh drawn = wb::triangulate(document.mesh());
        check(drawn.linePositions.size() / 6 == 24,
              "the circle outline is drawn as 24 segments, got " +
                  std::to_string(drawn.linePositions.size() / 6));
        checkValid(document, "after a circle with a visible outline");

        wb::CircleTool polygon(document, 6, "Polygon");
        polygon.activate();
        check(!polygon.click(queryAt(camera, document, wb::Vec3(5.0, 0.0, 0.0))),
              "the first polygon click sets the centre");
        check(polygon.applyRadius(1.0), "the polygon is committed");
        check(document.mesh().smoothEdgeCount() == 0,
              "a flat polygon keeps its six hard sides, got " +
                  std::to_string(document.mesh().smoothEdgeCount()) + " soft edges");

        check(document.undo(), "the polygon is one undo step");
        check(document.mesh().faceCount() == 1, "the circle is the only face again");
        check(document.undo(), "the circle can be undone too");
        check(document.empty(), "nothing is left");
    }

    {
        // A circle drawn inside a face splits it into a ring around the disk.
        // The circle's outline has to stay visible between the two coplanar
        // faces, not be softened away.
        wb::Document document;
        Camera camera = testCamera();
        check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                                wb::Vec3(6.0, 6.0, 0.0), wb::Vec3(0.0, 6.0, 0.0)}),
              "the face the circle is drawn on is added");

        wb::CircleTool circle(document, 12, "Circle");
        circle.activate();
        check(!circle.click(queryAt(camera, document, wb::Vec3(3.0, 3.0, 0.0))),
              "the first click sets the centre inside the face");
        check(circle.applyRadius(1.0), "the circle is committed on the face");
        check(document.mesh().faceCount() == 2, "the disk and the ring around it");
        check(document.mesh().smoothEdgeCount() == 0,
              "the circle on the face has no soft edges, got " +
                  std::to_string(document.mesh().smoothEdgeCount()));
        const wb::RenderMesh drawn = wb::triangulate(document.mesh());
        check(drawn.linePositions.size() / 6 == 16,
              "the circle and the face border are all drawn, got " +
                  std::to_string(drawn.linePositions.size() / 6) + " segments");
        checkValid(document, "after a visible circle drawn on a face");
    }

    {
        // An arc drawn across a face cuts it into two faces and its segments
        // stay drawn, so the curve itself is visible.
        wb::Document document;
        Camera camera = testCamera();
        check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                                wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
              "the face the arc is drawn on is added");

        wb::ArcTool arc(document);
        arc.activate();
        check(!arc.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
              "the arc start is a point, not an edit");
        check(!arc.click(queryAt(camera, document, wb::Vec3(4.0, 0.0, 0.0))),
              "the arc end is a point, not an edit");
        check(arc.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0))),
              "the bulge commits the arc");

        check(document.mesh().faceCount() == 2, "the arc cut the face in two");
        check(document.mesh().smoothEdgeCount() == 0,
              "the arc segments stay hard, got " +
                  std::to_string(document.mesh().smoothEdgeCount()) + " soft edges");
        checkValid(document, "after a visible arc drawn on a face");

        check(document.undo(), "the arc is one undo step");
        check(document.mesh().faceCount() == 1, "the face is whole again");
    }
}

/// Lines drawn between faces of a solid close faces with the solid's own
/// edges, instead of staying as bare lines. After such a loop, drawing a circle
/// on a face still works.
void linesBetweenFacesCloseTheLoop()
{
    wb::Document document;
    check(document.addFace({{0.0, 0.0, 0.0}, {0.04, 0.0, 0.0}, {0.04, 0.04, 0.0}, {0.0, 0.04, 0.0}}),
          "40x40 base is built");
    check(document.extrudeFace(0, 0.1) >= 0, "100 mm pillar is extruded");
    check(document.addEdge({0.0, 0.0, 0.06}, {0.04, 0.0, 0.06}),
          "front face is split 40 mm down from the top");
    int upper = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).y < -0.99 &&
            document.mesh().faceCenter(face).z > 0.07) {
            upper = face;
            break;
        }
    }
    check(upper >= 0, "the upper 40x40 side face is found");
    if (upper < 0) return;
    check(document.extrudeFace(upper, 0.04, false) >= 0, "the L shape is built");
    check(document.mesh().faceCount() == 8, "the L shape has eight faces");

    // Two lines join the extrusion's end face to the first 40x40 face.
    const wb::Vec3 e00(0.0, -0.04, 0.06);
    const wb::Vec3 e10(0.04, -0.04, 0.06);
    const wb::Vec3 b00(0.0, 0.0, 0.0);
    const wb::Vec3 b10(0.04, 0.0, 0.0);
    check(document.addEdge(b00, e00), "the first connecting line is drawn");
    check(document.addEdge(b10, e10), "the second connecting line is drawn");
    check(document.looseEdges().empty(),
          "the connecting lines became edges of the faces they closed, got " +
              std::to_string(document.looseEdges().size()) + " loose");
    check(document.mesh().faceCount() > 8,
          "the lines closed faces with the solid's edges, got " +
              std::to_string(document.mesh().faceCount()) + " faces");
    checkValid(document, "after closing loops with connecting lines");

    // A line drawn across the first 40x40 face still splits it, even when its
    // edge is shared with a flap, so the circle can be placed relative to it.
    const int beforeSplit = document.mesh().faceCount();
    check(document.addEdge({0.02, 0.04, 0.0}, {0.02, 0.0, 0.0}),
          "the line across the base face is drawn");
    check(document.looseEdges().empty(), "the line across the base became a face edge");
    check(document.mesh().faceCount() == beforeSplit + 1,
          "the line across the base splits the face in two, got " +
              std::to_string(document.mesh().faceCount() - beforeSplit) + " new faces");
    checkValid(document, "after a line across the base face");

    // The first 40x40 face still takes a circle once the loops are closed.
    std::vector<wb::Vec3> circle;
    for (int i = 0; i < 24; ++i) {
        const double angle = 6.283185307179586 * i / 24.0;
        circle.push_back(wb::Vec3(0.02 + 0.008 * std::cos(angle),
                                  0.02 + 0.008 * std::sin(angle), 0.0));
    }
    check(document.addFace(circle, false), "a circle draws on the base face after the lines");
    checkValid(document, "after a circle drawn on the base face");
}

/// A brace drawn between two 40x40 patches of one L solid (the two patches
/// are real faces) must join the solid as a proper bulge: the four new faces
/// replace the two patches, the shared edges stitch, and no non-manifold edge
/// or loose line is left.
void connectingLinesJoinABraceAsASolid()
{
    const wb::Vec3 origin(0.044338, -0.471455, 0.000000);
    const std::vector<wb::Vec3> points = {
        {0.0000, 0.0000, 0.0000},
        {0.0400, 0.0000, 0.0000},
        {0.0400, -0.0400, 0.0000},
        {0.0000, -0.0400, 0.0000},
        {0.0400, -0.0400, 0.0500},
        {0.0400, -0.0400, 0.0900},
        {0.0400, -0.0400, 0.3100},
        {0.0400, -0.0400, 0.3500},
        {0.0400, -0.0400, 0.4000},
        {0.0000, -0.0400, 0.4000},
        {0.0400, 0.0000, 0.0500},
        {0.0400, 0.0000, 0.0900},
        {0.0000, 0.0000, 0.4000},
        {0.0400, 0.0000, 0.4000},
        {0.0400, 0.0000, 0.3500},
        {0.0400, 0.0000, 0.3100},
        {0.0400, -0.0400, 0.3500},
        {0.0400, -0.0400, 0.3100},
        {0.2000, -0.0400, 0.3100},
        {0.2400, -0.0400, 0.3100},
        {0.3400, -0.0400, 0.3100},
        {0.3400, -0.0400, 0.3500},
        {0.2000, 0.0000, 0.3100},
        {0.2400, 0.0000, 0.3100},
        {0.0400, 0.0000, 0.3100},
        {0.0400, 0.0000, 0.3500},
        {0.3400, 0.0000, 0.3500},
        {0.3400, 0.0000, 0.3100},
    };
    const std::vector<std::vector<int>> loops = {
        {0, 1, 2, 3},
        {3, 2, 4, 5, 6, 7, 8, 9},
        {10, 11, 5, 4},
        {1, 0, 12, 13, 14, 15, 11, 10},
        {0, 3, 9, 12},
        {9, 8, 13, 12},
        {14, 13, 8, 7},
        {7, 6, 15, 14},
        {16, 17, 18, 19, 20, 21},
        {22, 23, 19, 18},
        {24, 25, 26, 27, 23, 22},
        {25, 16, 21, 26},
        {21, 20, 27, 26},
        {11, 15, 6, 5},
        {4, 2, 1, 10},
        {23, 27, 20, 19},
        {18, 17, 24, 22},
    };
    wb::Document document;
    wb::Mesh& mesh = document.mesh();
    std::vector<int> ids;
    for (const wb::Vec3& point : points) ids.push_back(mesh.addVertex(origin + point));
    for (const std::vector<int>& loop : loops) {
        std::vector<int> face = loop;
        for (int& index : face) index = ids[static_cast<std::size_t>(index)];
        check(mesh.addFace(face, {}) >= 0, "the L faces are built");
    }
    auto openEdges = [&document]() {
        int open = 0;
        const wb::Mesh& m = document.mesh();
        for (int h = 0; h < m.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = m.halfEdges()[h];
            if (edge.next >= 0 && edge.twin < 0) ++open;
        }
        return open;
    };
    const int facesBefore = document.mesh().faceCount();
    const int openBefore = openEdges();
    check(facesBefore == 17, "the L has its 17 faces, got " + std::to_string(facesBefore));
    // Side patch corners: relative points 10, 11 (y = 0) and 4, 5 (y = 0.04).
    // Underside patch corners: relative points 23, 22 (y = 0) and 19, 18.
    const auto at = [&](int index) { return origin + points[static_cast<std::size_t>(index)]; };
    check(document.addEdge(at(10), at(23)) && document.addEdge(at(4), at(19)) &&
              document.addEdge(at(11), at(22)) && document.addEdge(at(5), at(18)),
          "the four connecting lines are drawn");
    check(document.looseEdges().empty(), "the connecting lines became face edges");
    check(document.mesh().faceCount() == 19,
          "the two patches are replaced by four faces, got " +
              std::to_string(document.mesh().faceCount()));
    bool nonManifold = false;
    for (int h = 0; h < document.mesh().halfEdgeCount(); ++h)
        if (document.mesh().isNonManifoldEdge(h)) nonManifold = true;
    check(!nonManifold, "the brace leaves no non-manifold edge");
    check(openEdges() == openBefore,
          "the brace closes the patches without new open edges, got " + std::to_string(openEdges()));
    checkValid(document, "after drawing the brace");
    check(document.undo() && document.undo() && document.undo() && document.undo(),
          "the four lines undo as four steps");
    checkValid(document, "after undoing the brace");
}

/// A line drawn across a face stays when a circle is centred on it: the line
/// splits both the circle and the ring around it, and erasing its three pieces
/// restores the plain circle and ring.
void lineThroughACircleStaysAndSplitsIt()
{
    wb::Document document;
    check(document.addFace({{0.0, 0.0, 0.0}, {0.04, 0.0, 0.0}, {0.04, 0.04, 0.0}, {0.0, 0.04, 0.0}}),
          "40x40 base is built");
    check(document.extrudeFace(0, 0.04) >= 0, "40x40x40 box is built");
    check(document.addEdge({0.02, 0.04, 0.04}, {0.02, 0.0, 0.04}), "the top is split by a line");

    const wb::Vec3 centre(0.02, 0.02, 0.04);
    std::vector<wb::Vec3> circle;
    for (int i = 0; i < 24; ++i) {
        const double angle = 6.283185307179586 * i / 24.0;
        circle.push_back(centre + wb::Vec3(0.005 * std::cos(angle), 0.005 * std::sin(angle), 0.0));
    }
    check(document.addFace(circle, false), "the circle is drawn centred on the line");
    int topFaces = 0;
    int halfDisks = 0;
    int ringHalves = 0;
    for (int f = 0; f < document.mesh().faceCount(); ++f) {
        if (document.mesh().faceNormal(f).z < 0.99 ||
            std::abs(document.mesh().faceCenter(f).z - 0.04) > 1e-6)
            continue;
        ++topFaces;
        const std::size_t sides = document.mesh().faceLoop(f).size();
        if (sides == 13) ++halfDisks;
        if (sides == 17) ++ringHalves;
    }
    check(topFaces == 4 && halfDisks == 2 && ringHalves == 2,
          "the line splits the circle and ring into four pieces, got " +
              std::to_string(topFaces) + " top faces");
    check(document.mesh().faceCount() == 9, "the top went from two faces to four");
    checkValid(document, "after drawing a circle centred on a line");

    int erased = 0;
    for (int pass = 0; pass < 6; ++pass) {
        int lineEdge = -1;
        for (int h = 0; h < document.mesh().halfEdgeCount(); ++h) {
            const wb::HalfEdge& e = document.mesh().halfEdges()[static_cast<std::size_t>(h)];
            if (e.next < 0 || e.twin < 0 || e.twin < h) continue;
            const wb::Vec3 p = document.mesh().vertices()[static_cast<std::size_t>(e.origin)].position;
            const wb::Vec3 q = document.mesh()
                                   .vertices()[static_cast<std::size_t>(
                                       document.mesh().halfEdges()[static_cast<std::size_t>(e.next)].origin)]
                                   .position;
            if (std::abs(p.x - 0.02) < 1e-6 && std::abs(q.x - 0.02) < 1e-6 &&
                std::abs(p.z - 0.04) < 1e-6 && std::abs(q.z - 0.04) < 1e-6) {
                lineEdge = h;
                break;
            }
        }
        if (lineEdge < 0) break;
        check(document.eraseEdge(lineEdge), "each line piece can be erased");
        ++erased;
    }
    check(erased == 3, "all three line pieces were erased, got " + std::to_string(erased));
    check(document.mesh().faceCount() == 7, "the top is the plain ring and disk again");
    bool ring = false;
    bool disk = false;
    for (int f = 0; f < document.mesh().faceCount(); ++f) {
        if (document.mesh().faceNormal(f).z < 0.99 ||
            std::abs(document.mesh().faceCenter(f).z - 0.04) > 1e-6)
            continue;
        if (document.mesh().faceHasHoles(f)) ring = true;
        if (!document.mesh().faceHasHoles(f) && document.mesh().faceLoop(f).size() == 24) disk = true;
    }
    check(ring && disk, "the circle and its ring are whole again");
    checkValid(document, "after erasing the line through the circle");
}

/// A line crossing a circle must behave the same in both drawing orders: the
/// piece inside the circle splits its disk, the pieces outside stay as drawn
/// lines, and clicking the rim selects one half arc instead of the whole circle.
void linesAcrossACircleCutBothWays()
{
    const wb::Vec3 centre(2.0, 2.0, 2.0);
    const double radius = 0.8;
    const auto circle = [&]() {
        std::vector<wb::Vec3> points;
        for (int i = 0; i < 24; ++i) {
            const double angle = 6.283185307179586 * i / 24.0;
            points.push_back(centre + wb::Vec3(radius * std::cos(angle), radius * std::sin(angle), 0.0));
        }
        return points;
    };
    const auto makeBox = [](wb::Document& document) {
        check(document.addFace({{0.0, 0.0, 0.0}, {4.0, 0.0, 0.0}, {4.0, 4.0, 0.0}, {0.0, 4.0, 0.0}}),
              "4x4 base is built");
        check(document.extrudeFace(0, 2.0) >= 0, "4x4x2 box is built");
    };
    const auto hasLoose = [](const wb::Document& document, const wb::Vec3& a, const wb::Vec3& b) {
        for (const wb::Segment& s : document.looseEdges()) {
            const bool same = glm::distance(s.a, a) <= 1e-6 && glm::distance(s.b, b) <= 1e-6;
            const bool reversed = glm::distance(s.a, b) <= 1e-6 && glm::distance(s.b, a) <= 1e-6;
            if (same || reversed) return true;
        }
        return false;
    };
    const auto hasChord = [](const wb::Document& document) {
        const wb::Mesh& mesh = document.mesh();
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = mesh.halfEdges()[static_cast<std::size_t>(h)];
            if (edge.next < 0 || (edge.twin >= 0 && edge.twin < h)) continue;
            const wb::Vec3 p = mesh.vertices()[static_cast<std::size_t>(edge.origin)].position;
            const wb::Vec3 q = mesh
                                   .vertices()[static_cast<std::size_t>(
                                       mesh.halfEdges()[static_cast<std::size_t>(edge.next)].origin)]
                                   .position;
            if (std::abs(p.z - 2.0) > 1e-6 || std::abs(q.z - 2.0) > 1e-6) continue;
            const wb::Vec3 a(1.2, 2.0, 2.0);
            const wb::Vec3 b(2.8, 2.0, 2.0);
            if ((glm::distance(p, a) <= 1e-6 && glm::distance(q, b) <= 1e-6) ||
                (glm::distance(p, b) <= 1e-6 && glm::distance(q, a) <= 1e-6))
                return true;
        }
        return false;
    };
    const auto checkSplitCircle = [&](wb::Document& document, const char* order) {
        int topFaces = 0;
        int halfDisks = 0;
        int rings = 0;
        for (int f = 0; f < document.mesh().faceCount(); ++f) {
            if (document.mesh().faceNormal(f).z < 0.99 ||
                std::abs(document.mesh().faceCenter(f).z - 2.0) > 1e-6)
                continue;
            ++topFaces;
            if (document.mesh().faceLoop(f).size() == 13) ++halfDisks;
            if (document.mesh().faceHasHoles(f)) ++rings;
        }
        check(topFaces == 3 && halfDisks == 2 && rings == 1,
              std::string(order) + ": the circle is two half disks inside one ring, got " +
                  std::to_string(topFaces) + " top faces");
        check(document.mesh().faceCount() == 8,
              std::string(order) + ": the box gains the ring and two half disks");
        check(hasChord(document), std::string(order) + ": the chord inside the circle is a mesh edge");
        check(document.looseEdges().size() == 2,
              std::string(order) + ": the line outside the circle is two drawn pieces, got " +
                  std::to_string(document.looseEdges().size()));
        check(hasLoose(document, {1.0, 2.0, 2.0}, {1.2, 2.0, 2.0}) &&
                  hasLoose(document, {2.8, 2.0, 2.0}, {3.0, 2.0, 2.0}),
              std::string(order) + ": both outside pieces run from the line ends to the rim");

        wb::SelectTool select(document);
        select.activate();
        Camera camera = testCamera();
        const double deg = 3.141592653589793 / 180.0;
        const double halfSegment = 3.141592653589793 / 24.0;
        const wb::Vec3 rimMid(centre.x + radius * std::cos(halfSegment) * std::cos(82.5 * deg),
                              centre.y + radius * std::cos(halfSegment) * std::sin(82.5 * deg),
                              centre.z);
        check(select.click(queryAt(camera, document, rimMid), false),
              std::string(order) + ": clicking the rim selects");
        check(document.selection().edges.size() == 12,
              std::string(order) + ": clicking the rim selects one half arc of 12 edges, got " +
                  std::to_string(document.selection().edges.size()));
        checkValid(document, order);
    };

    // Line first inside the face, then a circle centred on its middle.
    {
        wb::Document document;
        makeBox(document);
        check(document.addEdge({1.0, 2.0, 2.0}, {3.0, 2.0, 2.0}),
              "a line inside the top face is drawn");
        check(document.looseEdges().size() == 1 && document.mesh().faceCount() == 6,
              "a line whose ends are not on an edge stays a drawn line");
        check(document.addFace(circle(), false), "the circle is drawn on the middle of the line");
        checkSplitCircle(document, "line then circle");
        check(document.undo(), "undoing the circle is allowed");
        check(document.mesh().faceCount() == 6 && document.looseEdges().size() == 1 &&
                  hasLoose(document, {1.0, 2.0, 2.0}, {3.0, 2.0, 2.0}),
              "undoing the circle restores the box and the whole drawn line");
        checkValid(document, "after undoing the circle over a loose line");
    }

    // Circle first, then a line across it whose ends are not on a face edge.
    {
        wb::Document document;
        makeBox(document);
        check(document.addFace(circle(), false), "the circle is drawn on the top face");
        check(document.addEdge({1.0, 2.0, 2.0}, {3.0, 2.0, 2.0}),
              "a line across the circle is drawn");
        checkSplitCircle(document, "circle then line");
    }
}

void typedLengthDrawsLooseEdge()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::LineTool tool(document);
    tool.activate();

    const wb::InferQuery start = queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0));
    tool.click(start);

    // Hovering down -Y while holding the anchor gives the direction.
    tool.hover(queryAt(camera, document, wb::Vec3(0.0, -5.0, 0.0)));
    check(tool.applyLength(2.5), "a typed length commits a segment");

    check(document.looseEdges().size() == 1, "the segment is kept as a loose edge");
    if (!document.looseEdges().empty()) {
        const wb::Segment& segment = document.looseEdges().front();
        check(glm::distance(segment.a, wb::Vec3(0.0, 0.0, 0.0)) < 1e-9, "segment starts at the anchor");
        check(near(glm::distance(segment.a, segment.b), 2.5, 1e-9), "segment is 2.5 long");
        check(std::abs(segment.b.x) < 1e-9 && segment.b.y < 0.0, "segment follows -Y");
    }
    check(document.mesh().faceCount() == 0, "a loose edge alone is not a face");
}

/// Typed dimensions update the preview before they are committed — the shape
/// follows the numbers as they are entered, as in SketchUp's value box.
void typedValuesPreviewFirst()
{
    // --- Rectangle: type 20,30, the preview is 20 x 30 towards the cursor ----
    {
        wb::Document document;
        Camera camera = testCamera();

        wb::RectangleTool tool(document);
        tool.activate();

        tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
        // Drag into the -X / -Y quadrant, so the typed rectangle must go there.
        tool.hover(queryAt(camera, document, wb::Vec3(-0.4, -0.3, 0.0)));

        check(tool.previewSize(0.02, 0.03), "a typed size previews a rectangle");
        check(document.mesh().faceCount() == 0, "previewing does not add geometry");
        check(tool.previewLines().size() == 8, "the preview is a closed rectangle outline");

        wb::Vec3 low(1e9);
        wb::Vec3 high(-1e9);
        for (const wb::Vec3& point : tool.previewLines()) {
            low = glm::min(low, point);
            high = glm::max(high, point);
        }
        check(near(low.x, -0.02) && near(low.y, -0.03) && near(high.x, 0.0) &&
                  near(high.y, 0.0),
              "the preview is 20 x 30 mm in the cursor quadrant");

        check(tool.applySize(0.02, 0.03), "the typed size commits the rectangle");
        check(document.mesh().faceCount() == 1, "one face after the typed rectangle");
        check(near(area(document), 0.02 * 0.03, 1e-9), "the face is 20 x 30 mm, got " +
                                                          std::to_string(area(document)));
        check(document.mesh().faces()[0].normal.z > 0.99,
              "a rectangle dragged towards -X/-Y still faces up");
        checkValid(document, "after a typed 20 x 30 mm rectangle");
    }

    // --- Line: a typed length is previewed, then committed -------------------
    {
        wb::Document document;
        Camera camera = testCamera();

        wb::LineTool tool(document);
        tool.activate();
        tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
        tool.hover(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.0)));

        check(tool.previewLength(0.25), "a typed length previews a segment");
        check(document.looseEdges().empty(), "previewing adds no edge");
        check(tool.previewLines().size() == 2, "the segment preview is one line");
        check(glm::distance(tool.previewLines()[1], wb::Vec3(0.25, 0.0, 0.0)) < 1e-9,
              "the preview ends exactly 250 mm out");

        check(tool.applyLength(0.25), "the typed length commits the segment");
        check(document.looseEdges().size() == 1, "the segment is committed once");
    }

    // --- Push/pull: a typed distance moves the preview, not the model --------
    {
        wb::Document document;
        Camera camera = testCamera();

        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                          wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});

        wb::PushPullTool tool(document);
        tool.activate();
        tool.hover(queryAt(camera, document, wb::Vec3(0.5, 0.5, 0.0)));
        tool.click(queryAt(camera, document, wb::Vec3(0.5, 0.5, 0.0)));
        check(tool.hasFace(), "a face is selected before typing");

        check(tool.previewDistance(0.5), "a typed distance previews the pull");
        check(document.mesh().faceCount() == 1, "previewing does not extrude");
        check(near(tool.offset(), 0.5), "the preview offset follows the typed distance");
        check(!tool.previewLines().empty(), "the pull preview has geometry to draw");

        check(tool.applyDistance(0.5), "the typed distance commits the pull");
        check(document.mesh().faceCount() == 6, "a 500 mm pull makes a closed box");
    }
}

/// Offsetting a circle face gives two clean circles, not a fan of spokes, and
/// drawing a bigger circle around a smaller one is accepted.
void circleOffsetAndEnclosingCircle()
{
    const auto circle = [](const wb::Vec3& centre, double radius, int segments = 24) {
        std::vector<wb::Vec3> points;
        points.reserve(static_cast<std::size_t>(segments));
        for (int i = 0; i < segments; ++i) {
            const double angle = 2.0 * std::acos(-1.0) * i / segments;
            points.push_back(
                centre + wb::Vec3(radius * std::cos(angle), radius * std::sin(angle), 0.0));
        }
        return points;
    };
    const auto ngonArea = [](double radius, int segments = 24) {
        return 0.5 * segments * radius * radius *
               std::sin(2.0 * std::acos(-1.0) / segments);
    };

    // Offset on a lone circle: one inner disk and one ring face with the small
    // circle as its opening; no radial spokes.
    {
        wb::Document document;
        check(document.addFace(circle(wb::Vec3(0.0), 1.0), false), "a circle is drawn");
        check(document.offsetFace(0, 0.5) >= 0, "the circle face offsets outward");
        check(document.mesh().faceCount() == 2, "offsetting a circle gives disk and ring, got " +
                                                    std::to_string(document.mesh().faceCount()));
        int ring = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (document.mesh().faceHasHoles(face)) ring = face;
        check(ring >= 0, "the ring face carries the old circle as its opening");
        const auto loops = document.mesh().faceLoops(ring);
        check(loops.size() == 2 && loops[0].size() == 24 && loops[1].size() == 24,
              "the ring is two clean 24-edge circles with no spokes");
        const double offsetRadius = 1.0 + 0.5 / std::cos(std::acos(-1.0) / 24.0);
        check(near(area(document), ngonArea(offsetRadius), 1e-9),
              "the circle offset covers the bigger 24-gon once, got " +
                  std::to_string(area(document)));
        checkValid(document, "after offsetting a circle");

        int seam = -1;
        const wb::Mesh& circleMesh = document.mesh();
        for (int h = 0; h < circleMesh.halfEdgeCount() && seam < 0; ++h) {
            const wb::HalfEdge& edge = circleMesh.halfEdges()[h];
            if (edge.next < 0) continue;
            const wb::Vec3 a = circleMesh.vertices()[edge.origin].position;
            const wb::Vec3 b =
                circleMesh.vertices()[circleMesh.halfEdges()[edge.next].origin].position;
            if (std::abs(glm::length(a) - 1.0) < 1e-6 &&
                std::abs(glm::length(b) - 1.0) < 1e-6)
                seam = h;
        }
        check(seam >= 0 && document.eraseEdge(seam), "the old circle edge can be erased");
        check(document.mesh().faceCount() == 1 && !document.mesh().faceHasHoles(0) &&
                  near(area(document), ngonArea(offsetRadius), 1e-9),
              "erasing the old circle edge merges the ring and disk into one bigger circle");
        checkValid(document, "after erasing the old circle edge");
        check(document.undo(), "erasing the old circle edge undoes");
        check(document.undo() && document.mesh().faceCount() == 1 &&
                  !document.mesh().faceHasHoles(0),
              "undo restores the single circle face");
    }

    // Offsetting a circle on a box top outward grows it into the surrounding
    // top face, just like drawing the bigger circle there; the top stays
    // covered once and the big circle is a clean rim.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                          wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
        check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
        check(document.addFace(circle(wb::Vec3(2.0, 2.0, 2.0), 0.5), false),
              "a small circle is drawn on the box top");
        int disk = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).z > 0.99 &&
                near(document.mesh().faceCenter(face).x, 2.0, 1e-9) &&
                near(document.mesh().faceCenter(face).y, 2.0, 1e-9) &&
                near(document.mesh().faceCenter(face).z, 2.0, 1e-9) &&
                document.mesh().faceLoop(face).size() == 24 &&
                !document.mesh().faceHasHoles(face))
                disk = face;
        }
        check(disk >= 0, "the circle face is found on the box top");
        check(document.offsetFace(disk, 0.5) >= 0, "the circle offsets outward on the box top");
        double topArea = 0.0;
        const wb::RenderMesh render = wb::triangulate(document.mesh());
        const auto& positions = render.trianglePositions;
        for (std::size_t i = 0; i + 8 < positions.size(); i += 9) {
            const wb::Vec3 a(positions[i], positions[i + 1], positions[i + 2]);
            const wb::Vec3 b(positions[i + 3], positions[i + 4], positions[i + 5]);
            const wb::Vec3 c(positions[i + 6], positions[i + 7], positions[i + 8]);
            if (!near(a.z, 2.0, 1e-9) || !near(b.z, 2.0, 1e-9) || !near(c.z, 2.0, 1e-9))
                continue;
            topArea += 0.5 * glm::length(glm::cross(b - a, c - a));
        }
        check(near(topArea, 16.0, 1e-9),
              "the box top stays covered once after offset, got " + std::to_string(topArea));
        checkValid(document, "after offsetting a circle on a box top");
    }

    // A bigger circle drawn around a smaller circle on the ground becomes a
    // ring face with the small circle as its opening.
    {
        wb::Document document;
        check(document.addFace(circle(wb::Vec3(0.0), 0.5), false), "the small circle is drawn");
        check(document.addFace(circle(wb::Vec3(0.0), 1.5), false),
              "a bigger circle around it is accepted");
        check(document.mesh().faceCount() == 2,
              "the bigger circle adds a ring face, got " +
                  std::to_string(document.mesh().faceCount()));
        check(near(area(document), ngonArea(1.5), 1e-9),
              "the two circles cover the bigger 24-gon once, got " +
                  std::to_string(area(document)));
        checkValid(document, "after drawing a bigger circle around a smaller one");
    }

    // The same on a box top: the top ring gains the big circle as its opening
    // and a new ring face fills the space down to the small circle.
    {
        wb::Document document;
        check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                                wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
              "the box base is drawn");
        check(document.extrudeFace(0, 2.0) >= 0, "the base is pulled into a box");
        const wb::Vec3 topCentre(2.0, 2.0, 2.0);
        check(document.addFace(circle(topCentre, 0.5), false),
              "the small circle is on the box top");
        const int before = document.mesh().faceCount();
        check(document.addFace(circle(topCentre, 1.5), false),
              "the bigger circle around it is accepted on the box top");
        check(document.mesh().faceCount() == before + 1,
              "the bigger circle adds one ring face on the box top, got " +
                  std::to_string(document.mesh().faceCount()));
        double topArea = 0.0;
        const wb::RenderMesh render = wb::triangulate(document.mesh());
        const auto& positions = render.trianglePositions;
        for (std::size_t i = 0; i + 8 < positions.size(); i += 9) {
            const wb::Vec3 a(positions[i], positions[i + 1], positions[i + 2]);
            const wb::Vec3 b(positions[i + 3], positions[i + 4], positions[i + 5]);
            const wb::Vec3 c(positions[i + 6], positions[i + 7], positions[i + 8]);
            if (!near(a.z, 2.0, 1e-9) || !near(b.z, 2.0, 1e-9) || !near(c.z, 2.0, 1e-9))
                continue;
            topArea += 0.5 * glm::length(glm::cross(b - a, c - a));
        }
        check(near(topArea, 16.0, 1e-9),
              "the box top stays covered once, got " + std::to_string(topArea));
        checkValid(document, "after drawing a bigger circle on the box top");
    }

    // The top face of an extruded circle (a cylinder cap) also offsets
    // outward: the cap stays and a clean ring grows around it.
    {
        wb::Document document;
        check(document.addFace(circle(wb::Vec3(0.0), 1.0), false),
              "the circle is drawn on the ground");
        check(document.extrudeFace(0, 2.0) >= 0, "the circle is extruded into a cylinder");
        int cap = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).z > 0.99 &&
                near(document.mesh().faceCenter(face).z, 2.0, 1e-9) &&
                document.mesh().faceLoop(face).size() == 24 &&
                !document.mesh().faceHasHoles(face))
                cap = face;
        }
        check(cap >= 0, "the cylinder top cap is found");
        check(document.offsetFace(cap, 0.5) >= 0,
              "the extruded circle face offsets outward");
        const double offsetRadius = 1.0 + 0.5 / std::cos(std::acos(-1.0) / 24.0);
        double topArea = 0.0;
        const wb::RenderMesh render = wb::triangulate(document.mesh());
        const auto& positions = render.trianglePositions;
        for (std::size_t i = 0; i + 8 < positions.size(); i += 9) {
            const wb::Vec3 a(positions[i], positions[i + 1], positions[i + 2]);
            const wb::Vec3 b(positions[i + 3], positions[i + 4], positions[i + 5]);
            const wb::Vec3 c(positions[i + 6], positions[i + 7], positions[i + 8]);
            if (!near(a.z, 2.0, 1e-9) || !near(b.z, 2.0, 1e-9) || !near(c.z, 2.0, 1e-9))
                continue;
            topArea += 0.5 * glm::length(glm::cross(b - a, c - a));
        }
        check(near(topArea, ngonArea(offsetRadius), 1e-9),
              "the cylinder top covers the bigger 24-gon once, got " +
                  std::to_string(topArea));
        checkValid(document, "after offsetting an extruded circle top");

        // The flange rim carries three faces (cap, ring, wall), but selecting
        // it still picks the whole circle, not one tiny segment.
        int rimEdge = -1;
        for (int h = 0; h < document.mesh().halfEdgeCount() && rimEdge < 0; ++h) {
            const wb::HalfEdge& edge = document.mesh().halfEdges()[h];
            if (edge.next < 0) continue;
            const wb::Vec3 p = document.mesh().vertices()[edge.origin].position;
            const wb::Vec3 q =
                document.mesh().vertices()[document.mesh().halfEdges()[edge.next].origin].position;
            if (near(p.z, 2.0, 1e-6) && near(q.z, 2.0, 1e-6) &&
                near(std::hypot(p.x, p.y), 1.0, 1e-6) &&
                near(std::hypot(q.x, q.y), 1.0, 1e-6))
                rimEdge = h;
        }
        check(rimEdge >= 0, "the flange rim has an edge");
        const std::vector<int> rimRun = wb::curveEdgeRun(document.mesh(), rimEdge);
        check(rimRun.size() == 24,
              "the whole inner circle is selected, got " + std::to_string(rimRun.size()));

        // Deleting the middle cap face grows the ring into one bigger face and
        // leaves the cylinder walls in place.
        const int beforeDelete = document.mesh().faceCount();
        check(document.eraseFace(cap), "the middle cap face is deleted");
        check(document.mesh().faceCount() == beforeDelete - 1,
              "the middle cap merges into the bigger circle");
        int bigTop = -1;
        int wallFaces = 0;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            const wb::Vec3 normal = document.mesh().faceNormal(face);
            if (std::abs(normal.z) < 0.1 &&
                near(document.mesh().faceCenter(face).z, 1.0, 1e-6))
                ++wallFaces;
            if (normal.z > 0.99 && near(document.mesh().faceCenter(face).z, 2.0, 1e-6) &&
                document.mesh().faceLoop(face).size() == 24 &&
                !document.mesh().faceHasHoles(face)) {
                const wb::Vec3 point =
                    document.mesh().vertices()[document.mesh().faceLoop(face).front()].position;
                if (near(std::hypot(point.x, point.y), offsetRadius, 1e-6)) bigTop = face;
            }
        }
        check(bigTop >= 0, "the bigger circle is one face with no hole");
        check(wallFaces == 24,
              "all 24 wall faces of the tube stay, got " + std::to_string(wallFaces));
        check(document.looseEdges().empty(), "deleting the middle face leaves no loose circle");
        checkValid(document, "after deleting the middle cap of an offset extruded circle");
        check(document.extrudeFace(bigTop, 1.0) >= 0,
              "the bigger circle extrudes as one face without a hole");
        checkValid(document, "after extruding the bigger circle from the flange");
    }

    // Deleting the middle face works the same on a circle offset in a flat
    // surface: the ring and cap become one bigger circle.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                          wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
        check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
        check(document.addFace(circle(wb::Vec3(2.0, 2.0, 2.0), 0.5), false),
              "the small circle is drawn on the box top");
        int disk = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).z > 0.99 &&
                near(document.mesh().faceCenter(face).x, 2.0, 1e-9) &&
                near(document.mesh().faceCenter(face).y, 2.0, 1e-9) &&
                near(document.mesh().faceCenter(face).z, 2.0, 1e-9) &&
                document.mesh().faceLoop(face).size() == 24 &&
                !document.mesh().faceHasHoles(face))
                disk = face;
        }
        check(disk >= 0, "the small circle face is found");
        check(document.offsetFace(disk, 0.5) >= 0, "the circle offsets outward on the box top");
        int middle = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).z > 0.99 &&
                near(document.mesh().faceCenter(face).x, 2.0, 1e-9) &&
                near(document.mesh().faceCenter(face).y, 2.0, 1e-9) &&
                near(document.mesh().faceCenter(face).z, 2.0, 1e-9) &&
                document.mesh().faceLoop(face).size() == 24 &&
                !document.mesh().faceHasHoles(face)) {
                const wb::Vec3 point =
                    document.mesh().vertices()[document.mesh().faceLoop(face).front()].position;
                if (near(point.x, 2.5, 1e-6)) middle = face;
            }
        }
        check(middle >= 0, "the middle cap face is found");
        check(document.eraseFace(middle), "deleting the middle face merges the circles");
        const double offsetRadius = 0.5 + 0.5 / std::cos(std::acos(-1.0) / 24.0);
        int bigCircle = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).z > 0.99 &&
                near(document.mesh().faceCenter(face).z, 2.0, 1e-9) &&
                document.mesh().faceLoop(face).size() == 24 &&
                !document.mesh().faceHasHoles(face)) {
                const wb::Vec3 point =
                    document.mesh().vertices()[document.mesh().faceLoop(face).front()].position;
                if (near(std::hypot(point.x - 2.0, point.y - 2.0), offsetRadius, 1e-6))
                    bigCircle = face;
            }
        }
        check(bigCircle >= 0, "the bigger circle is one face on the box top");
        check(document.looseEdges().empty(), "no old circle is left as loose lines");
        checkValid(document, "after deleting the middle face of an offset circle on a box top");
        wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
        check(document.extrudeFace(bigCircle, 0.5, false, &refusal) >= 0,
              "the bigger circle on the box top extrudes, refusal " +
                  std::to_string(static_cast<int>(refusal)) + " smooth " +
                  std::to_string(document.mesh().smoothEdgeCount()));
        checkValid(document, "after extruding the bigger circle on the box top");
    }

    // Deleting the whole selected rim circle on a flange merges ring and cap and
    // keeps every wall.
    {
        wb::Document document;
        check(document.addFace(circle(wb::Vec3(0.0), 1.0), false),
              "the circle is drawn on the ground");
        check(document.extrudeFace(0, 2.0) >= 0, "the circle is extruded into a cylinder");
        int cap = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (document.mesh().faceNormal(face).z > 0.99 &&
                near(document.mesh().faceCenter(face).z, 2.0, 1e-9) &&
                document.mesh().faceLoop(face).size() == 24 &&
                !document.mesh().faceHasHoles(face))
                cap = face;
        check(cap >= 0 && document.offsetFace(cap, 0.5) >= 0,
              "the extruded circle offsets outward");
        int rimEdge = -1;
        for (int h = 0; h < document.mesh().halfEdgeCount() && rimEdge < 0; ++h) {
            const wb::HalfEdge& edge = document.mesh().halfEdges()[h];
            if (edge.next < 0) continue;
            const wb::Vec3 p = document.mesh().vertices()[edge.origin].position;
            const wb::Vec3 q =
                document.mesh().vertices()[document.mesh().halfEdges()[edge.next].origin].position;
            if (near(p.z, 2.0, 1e-6) && near(q.z, 2.0, 1e-6) &&
                near(std::hypot(p.x, p.y), 1.0, 1e-6) &&
                near(std::hypot(q.x, q.y), 1.0, 1e-6))
                rimEdge = h;
        }
        check(rimEdge >= 0, "the flange rim edge is found");
        document.selection().edges = wb::curveEdgeRun(document.mesh(), rimEdge);
        check(document.selection().edges.size() == 24, "the whole inner circle is selected");
        check(document.deleteSelection(), "deleting the selected rim circle works");
        check(document.selection().edges.empty(),
              "the merged rim circle is no longer selected");
        check(!document.deleteSelection(), "pressing Delete again does nothing");
        int wallFaces = 0;
        bool holedTop = false;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (std::abs(document.mesh().faceNormal(face).z) < 0.1)
                ++wallFaces;
            if (document.mesh().faceNormal(face).z > 0.99 &&
                near(document.mesh().faceCenter(face).z, 2.0, 1e-6) &&
                document.mesh().faceHasHoles(face))
                holedTop = true;
        }
        check(!holedTop, "the bigger top face has no hole");
        check(wallFaces == 24,
              "deleting the rim circle keeps all 24 walls, got " + std::to_string(wallFaces));
        checkValid(document, "after deleting the selected flange rim circle");
        // The old inner rim on the wall side is softened, not drawn over the
        // merged face.
        bool rimStillHard = false;
        for (int h = 0; h < document.mesh().halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = document.mesh().halfEdges()[h];
            if (edge.next < 0) continue;
            const wb::Vec3 p = document.mesh().vertices()[edge.origin].position;
            const wb::Vec3 q = document.mesh()
                                   .vertices()[document.mesh().halfEdges()[edge.next].origin]
                                   .position;
            if (near(p.z, 2.0, 1e-6) && near(q.z, 2.0, 1e-6) &&
                near(std::hypot(p.x, p.y), 1.0, 1e-6) &&
                near(std::hypot(q.x, q.y), 1.0, 1e-6) &&
                !document.mesh().isEdgeSmooth(h))
                rimStillHard = true;
        }
        check(!rimStillHard, "the old inner rim is not drawn across the merged face");
    }

    // Drawing a bigger circle from the middle of an extruded circle works too,
    // even after a line across the cap splits it to mark the midpoint.
    {
        wb::Document document;
        check(document.addFace(circle(wb::Vec3(0.0), 1.0), false),
              "the circle is drawn on the ground");
        check(document.extrudeFace(0, 2.0) >= 0, "the circle is extruded into a cylinder");
        check(document.addEdge(wb::Vec3(-1.0, 0.0, 2.0), wb::Vec3(1.0, 0.0, 2.0)),
              "a line across the cap splits it to mark the middle");
        check(document.addFace(circle(wb::Vec3(0.0, 0.0, 2.0), 1.5), false),
              "a bigger circle around the extruded circle is accepted");
        double topArea = 0.0;
        const wb::RenderMesh render = wb::triangulate(document.mesh());
        const auto& positions = render.trianglePositions;
        for (std::size_t i = 0; i + 8 < positions.size(); i += 9) {
            const wb::Vec3 a(positions[i], positions[i + 1], positions[i + 2]);
            const wb::Vec3 b(positions[i + 3], positions[i + 4], positions[i + 5]);
            const wb::Vec3 c(positions[i + 6], positions[i + 7], positions[i + 8]);
            if (!near(a.z, 2.0, 1e-9) || !near(b.z, 2.0, 1e-9) || !near(c.z, 2.0, 1e-9))
                continue;
            topArea += 0.5 * glm::length(glm::cross(b - a, c - a));
        }
        check(near(topArea, ngonArea(1.5), 1e-9),
              "the bigger circle covers the cylinder top once, got " +
                  std::to_string(topArea));
        checkValid(document, "after drawing a bigger circle on an extruded circle");
    }
}

void lineSplitsTheTopOfABox()
{
    // The reported bug: drawing between the midpoints of two opposite edges of a
    // box top left it as one face, because the shared edge split only reached
    // the wall that also used it.
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    const int top = document.extrudeFace(0, 1.0);
    check(top >= 0 && document.mesh().faceCount() == 6, "the box is built");

    wb::LineTool line(document);
    line.activate();
    check(!line.click(queryAt(camera, document, wb::Vec3(1.0, 0.0, 1.0))),
          "the first click only sets the anchor");
    check(line.click(queryAt(camera, document, wb::Vec3(1.0, 2.0, 1.0))),
          "the line between the two edge midpoints cuts the top");

    check(document.mesh().faceCount() == 7, "the top is two faces now, got " +
                                                std::to_string(document.mesh().faceCount()));
    check(document.looseEdges().empty(), "the cut is real geometry, not a loose line");

    int halves = 0;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).z > 0.99) ++halves;
    }
    check(halves == 2, "two upward faces on top, got " + std::to_string(halves));
    checkValid(document, "after splitting the top of a box");
}

/// A shape drawn across the edge of a solid keeps its overhang. The box part
/// stays closed, the overhang is an open sheet with three free border edges,
/// and the edge under the join carries a third face. Undo/redo, pushing both
/// new faces, erasing the overhang's border edge and picking the overhang all
/// keep the mesh valid.
void shapeOverASolidEdgeKeepsTheOverhang()
{
    wb::Document document;
    const Camera camera = testCamera();
    document.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    document.extrudeFace(0, 2.0);
    const auto freeHalfEdges = [&]() {
        int count = 0;
        for (const wb::HalfEdge& edge : document.mesh().halfEdges())
            if (edge.twin < 0) ++count;
        return count;
    };
    check(freeHalfEdges() == 0, "the box starts closed");

    wb::RectangleTool rectangle(document);
    rectangle.activate();
    rectangle.click(queryAt(camera, document, {0.5, 0.5, 2}));
    check(rectangle.click(queryAt(camera, document, {1.5, 2.5, 2})),
          "a rectangle drawn over the edge commits");
    check(document.mesh().faceCount() == 8, "the top gains a patch and an overhang, got " +
                                               std::to_string(document.mesh().faceCount()));
    check(near(area(document), 24.5, 1e-6),
          "the surface is the box plus the overhang, got " + std::to_string(area(document)));

    int borderFree = 0;
    int extraFree = 0;
    int solidFree = 0;
    for (int h = 0; h < document.mesh().halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = document.mesh().halfEdges()[h];
        if (edge.twin >= 0) continue;
        const int faces = document.mesh().edgeFaceCount(h);
        if (document.mesh().faceCenter(edge.face).y <= 2.0 + 1e-9) ++solidFree;
        if (faces == 1) ++borderFree;
        else if (faces > 2) ++extraFree;
    }
    check(solidFree == 0, "the closed solid part has no free half-edges, got " +
                              std::to_string(solidFree));
    check(borderFree == 3, "the overhang has three open border edges, got " +
                               std::to_string(borderFree));
    check(extraFree == 1, "the join edge has one extra unpaired half-edge, got " +
                              std::to_string(extraFree));
    check(freeHalfEdges() == 4, "the box reports four free half-edges, got " +
                                    std::to_string(freeHalfEdges()));
    checkValid(document, "after a rectangle drawn over the box's edge");

    const auto faceWithCentre = [&](const wb::Vec3& centre) {
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (glm::distance(document.mesh().faceCenter(face), centre) < 1e-6) return face;
        return -1;
    };
    const int patch = faceWithCentre({1.0, 1.25, 2.0});
    const int flap = faceWithCentre({1.0, 2.25, 2.0});
    check(patch >= 0, "the drawn patch on the top is its own face");
    check(flap >= 0, "the overhang past the edge is its own face");

    Camera pickCamera = camera;
    glm::dvec2 screen{0.0};
    check(pickCamera.project({1.0, 2.25, 2.0}, screen), "the overhang projects on screen");
    check(wb::pickFace(document.mesh(), pickCamera, screen) == flap,
          "picking over the overhang finds its face");

    check(document.undo(), "the draw is one step");
    check(document.mesh().faceCount() == 6 && freeHalfEdges() == 0,
          "one undo puts the box back");
    check(document.redo(), "the draw can be redone");
    check(document.mesh().faceCount() == 8 && freeHalfEdges() == 4,
          "redo restores the overhang");
    checkValid(document, "after undo and redo of the overhang");

    const int patchAgain = faceWithCentre({1.0, 1.25, 2.0});
    const int flapAgain = faceWithCentre({1.0, 2.25, 2.0});
    check(patchAgain >= 0, "the patch face is found before pushing");
    check(flapAgain >= 0, "the overhang face is found before pushing");
    // A face beside a non-manifold edge can be pushed: the existing flap keeps
    // its place and the new walls stand on the pushed face's boundary.
    auto pushBesideFlap = [&](int face, int expectedFaces, const std::string& what) {
        wb::Document pushed = document;
        const int top = pushed.extrudeFace(face, 0.5);
        check(top >= 0, "pushing " + what + " beside a non-manifold edge works");
        check(pushed.mesh().faceCount() == expectedFaces,
              "pushing " + what + " adds its walls and cap, got " +
                  std::to_string(pushed.mesh().faceCount()) + " faces");
        int free = 0;
        for (const wb::HalfEdge& edge : pushed.mesh().halfEdges())
            if (edge.twin < 0) ++free;
        check(free == 4, "pushing " + what + " keeps the overhang's open edges, got " +
                             std::to_string(free));
        checkValid(pushed, "after pushing " + what + " beside a non-manifold edge");
    };
    if (patchAgain >= 0) pushBesideFlap(patchAgain, 11, "the patch");
    if (flapAgain >= 0) pushBesideFlap(flapAgain, 12, "the open overhang");

    int borderEdge = -1;
    for (int h = 0; h < document.mesh().halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = document.mesh().halfEdges()[h];
        if (edge.face == faceWithCentre({1.0, 2.25, 2.0}) &&
            document.mesh().edgeFaceCount(h) == 1) {
            borderEdge = h;
            break;
        }
    }
    check(borderEdge >= 0, "the overhang has a border edge to erase");
    if (borderEdge >= 0) {
        check(document.eraseEdge(borderEdge), "erasing the overhang's border edge removes it");
        check(document.mesh().faceCount() == 7,
              "the overhang face is gone, got " + std::to_string(document.mesh().faceCount()));
        check(freeHalfEdges() == 0, "the remaining solid is closed, got " +
                                        std::to_string(freeHalfEdges()) + " free half-edges");
        check(near(area(document), 24.0, 1e-6),
              "the box surface is whole again, got " + std::to_string(area(document)));
        checkValid(document, "after erasing the overhang's border edge");
    }
}

void lineShiftLocksDirection()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::LineTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "the first click places the anchor");

    // Start along the X axis, then press Shift and move off it.
    tool.hover(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0)));
    check(near(tool.snap().point.y, 0.0, 1e-6) && near(tool.snap().point.z, 0.0, 1e-6),
          "the free preview follows the X axis");

    tool.setDirectionLock(true);
    check(tool.directionLocked(), "Shift locks the direction being drawn");
    tool.hover(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0)));
    check(near(tool.snap().point.y, 0.0, 1e-6) && near(tool.snap().point.z, 0.0, 1e-6),
          "the locked preview stays on the X axis");
    check(near(tool.snap().point.x, 2.0, 0.05),
          "the locked endpoint follows the cursor's distance, got " +
              std::to_string(tool.snap().point.x));

    // The click commits on the locked line even though the cursor is off it.
    check(tool.click(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0))),
          "clicking commits the locked segment");
    check(document.looseEdges().size() == 1, "one loose segment exists");
    if (!document.looseEdges().empty()) {
        const wb::Segment& segment = document.looseEdges().front();
        check(near(segment.b.y, 0.0, 1e-6) && near(segment.b.z, 0.0, 1e-6),
              "the committed end point is on the locked axis");
    }

    // Releasing Shift frees the direction again from the new anchor.
    tool.setDirectionLock(false);
    check(!tool.directionLocked(), "releasing Shift frees the direction");
    tool.hover(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0)));
    check(glm::distance(tool.snap().point, wb::Vec3(2.0, 0.0, 0.0)) > 0.1,
          "the free preview leaves the old axis");
}

void lineReferenceLinesShowThePerpendicular()
{
    check(wb::worldAxisOfDirection(wb::Vec3(3.0, 0.0, 0.0)) == 0, "+X is axis 0");
    check(wb::worldAxisOfDirection(wb::Vec3(0.0, -2.0, 0.0)) == 1, "Y is axis 1");
    check(wb::worldAxisOfDirection(wb::Vec3(0.0, 0.0, 0.5)) == 2, "Z is axis 2");
    check(wb::worldAxisOfDirection(wb::Vec3(1.0, 1.0, 0.0)) == -1, "a diagonal follows no axis");

    // A square, as in the report: a line started at the midpoint of the bottom
    // edge gets a dotted perpendicular that reaches the opposite one.
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});

    wb::LineTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0))),
          "the anchor is placed on the edge midpoint");
    check(tool.snap().kind == wb::SnapKind::Midpoint, "the anchor snapped to a midpoint");

    tool.hover(queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0)));
    const std::vector<wb::Vec3>& references = tool.referenceLines();
    check(references.size() >= 2, "a reference line accompanies the anchor, got " +
                                      std::to_string(references.size()));
    if (references.size() >= 2) {
        const wb::Vec3 direction = glm::normalize(references[1] - references[0]);
        check(near(std::abs(direction.y), 1.0, 1e-6),
              "the reference is perpendicular to the edge");
        const wb::Vec3 anchor(2.0, 0.0, 0.0);
        const wb::Vec3 opposite(2.0, 4.0, 0.0);
        check(near(glm::length(glm::cross(anchor - references[0], direction)), 0.0, 1e-6),
              "the anchor sits on its reference line");
        check(near(glm::length(glm::cross(opposite - references[0], direction)), 0.0, 1e-6),
              "the line runs through the opposite midpoint");
        check(glm::dot(opposite - references[0], direction) <= glm::length(references[1] -
                                                                          references[0]),
              "the dotted line is long enough to reach it");
    }

    // Snapping the cursor to the opposite midpoint adds its own reference, so
    // the two alignments cross where they meet.
    tool.hover(queryAt(camera, document, wb::Vec3(2.0, 4.0, 0.0)));
    check(tool.snap().kind == wb::SnapKind::Midpoint, "the opposite midpoint snaps");
    check(tool.referenceLines().size() == 4, "the cursor midpoint adds a second reference, got " +
                                                 std::to_string(tool.referenceLines().size()));
}

void lineAlongAnEdgeDoesNotDuplicateIt()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    const std::uint64_t revision = document.revision();

    // Tracing an existing edge is already drawn; storing it again would put a
    // second line on top of the boundary.
    check(!document.addEdge(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0)),
          "a line along an existing edge is refused");
    check(document.revision() == revision, "tracing a whole edge changes nothing");
    check(document.mesh().vertexCount() == 4, "no duplicate vertices are inserted");

    // A piece of a boundary edge stores no line either, but its two ends are
    // points the user aimed at, so the edge is split under them: they become
    // vertices that can be selected, moved and deleted.
    check(document.addEdge(wb::Vec3(0.5, 0.0, 0.0), wb::Vec3(1.5, 0.0, 0.0)),
          "a piece of a boundary edge still leaves its two points");
    check(document.looseEdges().empty(), "no duplicate loose edge is stored");
    check(document.mesh().vertexCount() == 6, "the boundary edge is split at both ends");
    check(document.mesh().faceCount() == 1, "splitting does not cut the face");
    checkValid(document, "the split plate is valid");
    check(document.undo(), "the split can be undone");
    check(document.mesh().vertexCount() == 4, "undo removes the split points");

    check(document.addEdge(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 2.0, 0.0)),
          "a real line still cuts the face");
    check(document.mesh().faceCount() == 2, "the face is split in two");
}

/// A line drawn edge to edge still reaches the far edge when earlier edges have
/// split the face between them.
void lineSpansSeamsToTheFarEdge()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.addEdge(wb::Vec3(2.0, 0.0, 0.0), wb::Vec3(2.0, 2.0, 0.0));
    check(document.mesh().faceCount() == 2, "the plate is split by a seam");

    wb::LineTool line(document);
    line.activate();

    const wb::InferQuery anchor = queryAt(camera, document, wb::Vec3(0.0, 1.0, 0.0));
    check(!line.click(anchor), "the anchor is placed on the left edge");
    check(line.hasAnchor(), "the line has an anchor");

    // The cursor stops short of the right edge, as it does when the line is
    // aimed at an edge rather than clicked exactly on it.
    const wb::InferQuery aim = queryAt(camera, document, wb::Vec3(3.75, 1.0, 0.0));
    line.hover(aim);
    check(near(line.snap().point.x, 4.0, 1e-6),
          "the end reaches the far edge across the seam, got " +
              std::to_string(line.snap().point.x));
    check(near(line.snap().point.y, 1.0, 1e-6),
          "the end stays on the anchor's line, got " + std::to_string(line.snap().point.y));

    check(line.click(aim), "the line is drawn across the plate");
    check(document.mesh().faceCount() == 4, "both halves are cut, got " +
                                                std::to_string(document.mesh().faceCount()));

    // Several seams in a row are no different: the whole split plate is one
    // drawing surface.
    wb::Document chained;
    chained.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                     wb::Vec3(4.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    chained.addEdge(wb::Vec3(1.3, 0.0, 0.0), wb::Vec3(1.3, 2.0, 0.0));
    chained.addEdge(wb::Vec3(2.7, 0.0, 0.0), wb::Vec3(2.7, 2.0, 0.0));
    check(chained.mesh().faceCount() == 3, "the plate has two seams");

    wb::LineTool across(chained);
    across.activate();
    across.click(queryAt(camera, chained, wb::Vec3(0.0, 1.0, 0.0)));
    across.hover(queryAt(camera, chained, wb::Vec3(3.75, 1.0, 0.0)));
    check(near(across.snap().point.x, 4.0, 1e-6),
          "the end crosses both seams to the far edge, got " +
              std::to_string(across.snap().point.x));

    // The same gesture across a face that has no seam behaves the same way, so
    // splitting a face changes nothing about drawing over it.
    wb::Document whole;
    whole.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                   wb::Vec3(4.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    wb::LineTool straight(whole);
    straight.activate();
    straight.click(queryAt(camera, whole, wb::Vec3(0.0, 1.0, 0.0)));
    straight.hover(queryAt(camera, whole, wb::Vec3(3.75, 1.0, 0.0)));
    check(near(straight.snap().point.x, 4.0, 1e-6),
          "an unsplit face reaches its far edge, got " +
              std::to_string(straight.snap().point.x));
    check(straight.snap().kind == line.snap().kind,
          "the split face snaps the same way as the whole one");
}

/// A full-height line on the side of two stacked volumes crosses the seam in
/// the middle. The seam midpoint on the neighbouring wall can project within
/// snap distance of the top edge, and the bottom face's far corner can be the
/// first opposite-boundary candidate; neither may stop the line at the seam.
void lineAcrossAStackedSeamReachesTheTopEdge()
{
    const auto stackedCube = [](wb::Document& document) {
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        const int top = document.extrudeFace(0, 1.0);
        check(top >= 0, "the first volume is built");
        check(document.extrudeFace(top, 1.0, true) >= 0, "a second volume is stacked");
        check(document.mesh().faceCount() == 11,
              "two volumes share a seam, got " + std::to_string(document.mesh().faceCount()));
    };
    const auto frontWalls = [](const wb::Document& document) {
        int count = 0;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (document.mesh().faceNormal(face).y < -0.99) ++count;
        return count;
    };

    {
        wb::Document document;
        stackedCube(document);
        Camera camera;
        camera.setViewport(800, 600);
        camera.setTarget(wb::Vec3(1.0, 1.0, 1.0));
        camera.setDistance(20.0);

        wb::LineTool line(document);
        line.activate();
        check(!line.click(queryAt(camera, document, wb::Vec3(0.3, 0.0, 0.0), 10.0)),
              "the line starts on the bottom edge");
        check(line.snap().kind == wb::SnapKind::OnEdge,
              "the start is an edge point, got " +
                  std::string(wb::snapLabel(line.snap().kind)));

        line.hover(queryAt(camera, document, wb::Vec3(1.3, 0.0, 2.0), 10.0));
        check(near(line.snap().point.z, 2.0, 1e-6),
              "the end reaches the top edge, got z=" +
                  std::to_string(line.snap().point.z));
        check(near(line.snap().point.y, 0.0, 1e-6),
              "the end stays on the front wall, got y=" +
                  std::to_string(line.snap().point.y));
        check(line.snap().kind != wb::SnapKind::Midpoint,
              "the end is not a seam midpoint, got " +
                  std::string(wb::snapLabel(line.snap().kind)));
        check(near(line.snap().point.x, 1.3, 0.05),
              "the end follows the cursor along the top edge, got x=" +
                  std::to_string(line.snap().point.x));

        const int wallsBefore = frontWalls(document);
        check(line.click(queryAt(camera, document, wb::Vec3(1.3, 0.0, 2.0), 10.0)),
              "the full-height line is committed");
        check(document.mesh().faceCount() == 13,
              "both stacked wall faces are cut, got " +
                  std::to_string(document.mesh().faceCount()));
        check(frontWalls(document) == wallsBefore * 2,
              "the front wall is split above and below the seam, got " +
                  std::to_string(frontWalls(document)) + " faces");
        check(document.looseEdges().empty(), "the line becomes a mesh edge");
        checkValid(document, "after a full-height line across the seam");
    }

    {
        // From a wider view the bottom face's far corner is inside the
        // opposite-edge tolerance and used to answer before the front wall.
        wb::Document document;
        stackedCube(document);
        Camera camera;
        camera.setViewport(800, 600);
        camera.setTarget(wb::Vec3(1.0, 1.0, 1.0));
        camera.setDistance(30.0);

        wb::LineTool line(document);
        line.activate();
        line.click(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.0), 10.0));
        line.hover(queryAt(camera, document, wb::Vec3(1.3, 0.0, 2.0), 10.0));
        check(near(line.snap().point.z, 2.0, 1e-6),
              "a wider view still reaches the top edge, got z=" +
                  std::to_string(line.snap().point.z));
        check(near(line.snap().point.y, 0.0, 1e-6),
              "the end stays on the front wall, got y=" +
                  std::to_string(line.snap().point.y));
        check(line.snap().kind != wb::SnapKind::Midpoint,
              "the end is not a seam midpoint, got " +
                  std::string(wb::snapLabel(line.snap().kind)));
    }
}

/// In a perspective view the seam where two stacked volumes meet on the far
/// wall projects onto the near wall's top edge. That seam is hidden behind the
/// near wall, so it must not take the snap: the line used to end at the middle
/// edge instead of reaching the top, and nothing was cut.
void lineIgnoresAHiddenSeamOnTheFarWall()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    const int top = document.extrudeFace(0, 1.0);
    check(document.extrudeFace(top, 1.0, true) >= 0, "a second volume is stacked");
    check(document.mesh().faceCount() == 11, "two volumes share a seam");

    // Close enough that the far wall (x = 0) is seen through the near one, the
    // way the user was viewing the figure.
    Camera camera;
    camera.setViewport(800, 600);
    camera.setTarget(wb::Vec3(1.0, 1.0, 1.0));
    camera.setDistance(5.0);

    // Aim at the top edge of the near wall, four pixels inside it and a little
    // to the side.
    glm::dvec2 cursor{0.0};
    check(camera.project(wb::Vec3(1.6, 0.0, 2.0), cursor), "the top edge is in view");
    cursor.y += 5.0;

    // The far wall's seam projects inside the opposite-boundary tolerance of
    // the cursor and is hidden. This is what used to capture the snap.
    int seamEdge = -1;
    wb::Vec3 seamPoint{0.0};
    for (int halfEdge = 0; halfEdge < document.mesh().halfEdgeCount() && seamEdge < 0;
         ++halfEdge) {
        const wb::HalfEdge& edge = document.mesh().halfEdges()[halfEdge];
        if (edge.next < 0) continue;
        const wb::Vec3 a = document.mesh().vertices()[edge.origin].position;
        const wb::Vec3 b = document.mesh().vertices()[document.mesh().halfEdges()[edge.next].origin]
                               .position;
        if (std::abs(a.x) > 1e-9 || std::abs(b.x) > 1e-9) continue;  // the far wall
        if (std::abs(a.z - 1.0) > 1e-9 || std::abs(b.z - 1.0) > 1e-9) continue;  // the seam

        const wb::Vec3 nearest = wb::closestPointOnHalfEdge(document.mesh(), camera, halfEdge,
                                                            cursor);
        glm::dvec2 screen{0.0};
        if (!camera.project(nearest, screen)) continue;
        if (glm::distance(screen, cursor) > 28.0) continue;  // opposite-edge tolerance
        seamEdge = halfEdge;
        seamPoint = nearest;
    }
    check(seamEdge >= 0, "the far wall's seam is a cross-face candidate under the cursor");
    check(wb::hiddenBehindFaces(document.mesh(), camera, seamPoint),
          "the far wall's seam is hidden behind the near wall");

    wb::LineTool line(document);
    line.activate();
    line.click(queryAt(camera, document, wb::Vec3(1.5, 0.0, 0.0), 10.0));
    check(line.hasAnchor(), "the line starts on the bottom edge");

    line.hover(queryAtScreen(camera, document, cursor, 10.0));
    check(near(line.snap().point.z, 2.0, 1e-6),
          "the end reaches the top edge, got z=" + std::to_string(line.snap().point.z));
    check(near(line.snap().point.y, 0.0, 1e-6),
          "the end stays on the near wall, got y=" + std::to_string(line.snap().point.y));
    check(near(line.snap().point.x, 1.6, 0.05),
          "the end follows the cursor along the top edge, got x=" +
              std::to_string(line.snap().point.x));
    check(!wb::hiddenBehindFaces(document.mesh(), camera, line.snap().point),
          "the end is visible, not a hidden edge");

    check(line.click(queryAtScreen(camera, document, cursor, 10.0)),
          "the full-height line is committed");
    check(document.mesh().faceCount() == 13,
          "both stacked wall faces are cut, got " +
              std::to_string(document.mesh().faceCount()));
    check(document.looseEdges().empty(), "the line becomes a mesh edge");
    checkValid(document, "after a line that crosses the hidden seam");
}

/// Three volumes stacked with Ctrl pushes share two seams. A full-height line on
/// one side has to cut the wall of every volume: the middle band's base rim lies
/// on the face below it, and welding the split there used to be refused, which
/// left the line missing in the middle (or only drawn in one band).
void linesCutEveryStackedWallBand()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    const int first = document.extrudeFace(0, 1.0);
    const int second = document.extrudeFace(first, 1.0, true);
    check(second >= 0, "a second volume is stacked");
    check(document.extrudeFace(second, 1.0, true) >= 0, "a third volume is stacked");
    check(document.mesh().faceCount() == 16,
          "three volumes, got " + std::to_string(document.mesh().faceCount()));

    const auto frontWalls = [](const wb::Document& doc) {
        int count = 0;
        for (int face = 0; face < doc.mesh().faceCount(); ++face)
            if (doc.mesh().faceNormal(face).y < -0.99) ++count;
        return count;
    };
    check(frontWalls(document) == 3, "one front wall per volume");

    Camera camera;
    camera.setViewport(800, 600);
    camera.setTarget(wb::Vec3(1.0, 1.0, 1.5));
    camera.setDistance(8.0);

    int drawn = 0;
    for (const double x : {0.3, 0.7, 1.3, 1.7}) {
        wb::LineTool line(document);
        line.activate();
        line.click(queryAt(camera, document, wb::Vec3(x, 0.0, 0.0), 10.0));
        check(near(line.anchor().z, 0.0, 1e-6), "the line starts on the bottom edge");
        line.click(queryAt(camera, document, wb::Vec3(x, 0.0, 3.0), 10.0));
        check(near(line.snap().point.z, 3.0, 1e-6),
              "the line ends on the top edge, got z=" + std::to_string(line.snap().point.z));
        ++drawn;
        check(frontWalls(document) == 3 * (drawn + 1),
              "line " + std::to_string(drawn) + " cuts all three walls, got " +
                  std::to_string(frontWalls(document)) + " faces");
        check(document.looseEdges().empty(),
              "line " + std::to_string(drawn) + " becomes mesh edges, not loose segments");
        checkValid(document, "after a full-height line on stacked volumes");
    }
}

/// Drawing is not tied to the ground or to the face a pixel happens to look
/// through: a shape started on the rim of an opening lies in the plane of the
/// face that is missing there, so a deleted wall can be drawn back.
void rectangleFillsAnOpening()
{
    Camera camera;
    camera.setViewport(800, 600);
    camera.setTarget(wb::Vec3(1.0, 1.0, 1.0));
    camera.setDistance(10.0);

    // A box with one side wall deleted.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        document.extrudeFace(0, 2.0);

        int side = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (document.mesh().faceNormal(face).x > 0.9) side = face;
        check(side >= 0, "the box has a +X wall");
        check(document.eraseFace(side), "the wall is deleted");
        check(document.mesh().faceCount() == 5, "the box is open");
        check(freeEdges(document) == 4,
              "the opening has a rim, got " + std::to_string(freeEdges(document)));

        wb::RectangleTool rectangle(document);
        rectangle.activate();
        check(!rectangle.click(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0))),
              "the rectangle starts on the opening's rim");
        check(rectangle.hasCorner(), "the first corner is placed");

        rectangle.hover(queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0)));
        check(near(rectangle.width(), 2.0, 1e-6) && near(rectangle.depth(), 2.0, 1e-6),
              "the pending rectangle is the size of the opening, got " +
                  std::to_string(rectangle.width()) + " x " + std::to_string(rectangle.depth()));
        for (const wb::Vec3& point : rectangle.previewLines()) {
            check(near(point.x, 2.0, 1e-6),
                  "the rectangle is drawn on the missing wall's plane, got x=" +
                      std::to_string(point.x));
        }

        check(rectangle.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0))),
              "the rectangle is committed");
        check(document.mesh().faceCount() == 6,
              "the wall is back, got " + std::to_string(document.mesh().faceCount()) +
                  " faces");
        check(freeEdges(document) == 0,
              "the solid is closed again, got " + std::to_string(freeEdges(document)) +
                  " free edges");
        bool outward = false;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (document.mesh().faceNormal(face).x > 0.99) outward = true;
        check(outward, "the new wall faces outward");
        checkValid(document, "after drawing a deleted wall back");
    }

    // The same gesture caps a box that has no top.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        document.extrudeFace(0, 2.0);
        int top = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (document.mesh().faceNormal(face).z > 0.9) top = face;
        check(document.eraseFace(top), "the top is deleted");

        wb::RectangleTool rectangle(document);
        rectangle.activate();
        rectangle.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 2.0)));
        rectangle.hover(queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0)));
        for (const wb::Vec3& point : rectangle.previewLines())
            check(near(point.z, 2.0, 1e-6), "the cap is drawn on the rim's plane, got z=" +
                                                 std::to_string(point.z));
        check(rectangle.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0))),
              "the cap is committed");
        check(freeEdges(document) == 0, "the box is closed again");
        checkValid(document, "after capping an open box");
    }

    // The cursor decides the plane: pointing into the middle of the opening
    // draws on the opening's plane, while pointing at a wall draws on the wall.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        document.extrudeFace(0, 2.0);
        int side = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (document.mesh().faceNormal(face).x > 0.9) side = face;
        check(document.eraseFace(side), "the wall is deleted");

        // Into the opening, away from its rim: the far wall is what the pixel
        // shows, but the cursor is over the hole.
        wb::RectangleTool into(document);
        into.activate();
        into.click(queryAt(camera, document, wb::Vec3(2.0, 1.0, 1.0)));
        check(near(into.corner().x, 2.0, 1e-6),
              "the corner lands on the opening's plane, got x=" +
                  std::to_string(into.corner().x));
        into.hover(queryAt(camera, document, wb::Vec3(2.0, 1.8, 1.8)));
        for (const wb::Vec3& point : into.previewLines())
            check(near(point.x, 2.0, 1e-6),
                  "pointing into the opening draws on its plane, got x=" +
                      std::to_string(point.x));

        // On the front wall, the wall wins, because it is nearer than the hole.
        wb::RectangleTool wall(document);
        wall.activate();
        wall.click(queryAt(camera, document, wb::Vec3(1.0, 0.0, 1.0)));
        wall.hover(queryAt(camera, document, wb::Vec3(1.5, 0.0, 1.5)));
        for (const wb::Vec3& point : wall.previewLines())
            check(near(point.y, 0.0, 1e-6),
                  "a cursor on the front wall draws on the wall, got y=" +
                      std::to_string(point.y));
    }

    // A rim that is simply a face's own boundary changes nothing: starting on a
    // plate's edge still draws on the plate.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                          wb::Vec3(4.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

        wb::RectangleTool rectangle(document);
        rectangle.activate();
        rectangle.click(queryAt(camera, document, wb::Vec3(0.0, 1.0, 0.0)));
        rectangle.hover(queryAt(camera, document, wb::Vec3(-1.5, 1.5, 0.0)));
        for (const wb::Vec3& point : rectangle.previewLines())
            check(near(point.z, 0.0, 1e-6),
                  "a rectangle started on the plate's edge stays on the plate, got z=" +
                      std::to_string(point.z));
        check(rectangle.click(queryAt(camera, document, wb::Vec3(-1.5, 1.5, 0.0))),
              "the rectangle is committed");
        checkValid(document, "after a rectangle off a plate edge");
    }
}

void circleSideCountCanBeSet()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::CircleTool circle(document, 24, "Circle");
    circle.activate();
    circle.setSegments(12);
    check(circle.segments() == 12, "the side count changes");
    circle.setSegments(500);
    check(circle.segments() == 96, "the side count is clamped at 96");
    circle.setSegments(12);

    check(!circle.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "the circle centre is placed");
    check(circle.applyRadius(1.0), "the circle with a custom side count commits");
    check(document.mesh().vertexCount() == 12, "12 sides give 12 vertices, got " +
                                                   std::to_string(document.mesh().vertexCount()));
    checkValid(document, "after a 12-sided circle");

    // The side count typed after the commit applies to the typed resize too.
    circle.setSegments(8);
    check(circle.hasLastRadius(), "the committed circle still accepts a typed radius");
    check(circle.applyRadius(1.5), "the typed radius rebuilds the circle");
    check(document.mesh().vertexCount() == 8,
          "the resized circle uses the new side count, got " +
              std::to_string(document.mesh().vertexCount()));
    checkValid(document, "after a typed resize with a new side count");
}

/// A shape drawn inside a coplanar face splits it instead of stacking a second
/// face, and a line may cut several coplanar faces in one go.
void coplanarOverlapAndSpanningLine()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                            wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}),
          "the outer square is drawn");
    check(document.addFace({wb::Vec3(0.5, 0.5, 0.0), wb::Vec3(1.5, 0.5, 0.0),
                            wb::Vec3(1.5, 1.5, 0.0), wb::Vec3(0.5, 1.5, 0.0)}),
          "the inner square is drawn");
    check(document.mesh().faceCount() == 2,
          "the inner square leaves a holed ring plus the inner face");
    check(document.mesh().faceHasHoles(0), "the ring carries an inner boundary");
    check(near(area(document), 4.0, 1e-9), "the plane is still covered once");
    checkValid(document, "after splitting around an inner shape");

    check(document.undo(), "the split is one undo step");
    check(document.mesh().faceCount() == 1, "undo restores the single outer face");
    check(document.redo(), "the split redoes");
    check(document.mesh().faceCount() == 2, "redo restores the ring and inner face");

    wb::Document spanned;
    check(spanned.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                           wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the left square is drawn");
    check(spanned.addFace({wb::Vec3(1.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                           wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(1.0, 1.0, 0.0)}),
          "the right square is drawn");
    check(spanned.mesh().faceCount() == 2, "two coplanar faces are separate");

    check(spanned.addEdge(wb::Vec3(0.5, 0.0, 0.0), wb::Vec3(1.5, 1.0, 0.0)),
          "a line spanning both faces cuts them");
    check(spanned.mesh().faceCount() == 4, "both faces are split, got " +
                                               std::to_string(spanned.mesh().faceCount()));
    check(near(area(spanned), 2.0, 1e-9), "the cut faces keep the same total area");
    checkValid(spanned, "after cutting two coplanar faces");

    const wb::Vec3 green(0.2, 0.7, 0.3);
    check(spanned.setFaceColors({0}, green), "a face colour is applied");
    check(spanned.mesh().hasFaceColor(0) && spanned.mesh().faceColor(0) == green,
          "the face colour round-trips");
    check(spanned.undo(), "the colour change is undoable");
    check(!spanned.mesh().hasFaceColor(0), "undo clears the colour");

    check(spanned.setFaceFinishes({0}, wb::FaceFinish::Oak), "a wood finish is applied");
    check(spanned.mesh().faceFinish(0) == wb::FaceFinish::Oak,
          "the finish round-trips through the document");
    check(spanned.undo(), "the finish change is undoable");
    check(spanned.mesh().faceFinish(0) == wb::FaceFinish::Plain, "undo clears the finish");

    // The paint tool's material: a finish and a colour are alternatives, so
    // applying one clears the other, and Plain clears both.
    check(spanned.applyMaterial({0}, wb::Material::finishOf(wb::FaceFinish::Brick)),
          "a brick finish is applied through the paint material");
    check(spanned.mesh().faceFinish(0) == wb::FaceFinish::Brick,
          "the brick finish is on the face");
    check(spanned.undo(), "the paint step is undoable");
    check(spanned.mesh().faceFinish(0) == wb::FaceFinish::Plain,
          "undo clears the painted finish");

    const wb::Vec3 red(0.8, 0.2, 0.2);
    check(spanned.applyMaterial({0}, wb::Material::colorOf(red)),
          "a colour is applied through the paint material");
    check(spanned.mesh().hasFaceColor(0) && spanned.mesh().faceColor(0) == red,
          "the painted colour is on the face");
    check(spanned.mesh().faceFinish(0) == wb::FaceFinish::Plain,
          "a colour leaves no finish behind");
    check(spanned.applyMaterial({0}, wb::Material::finishOf(wb::FaceFinish::Oak)),
          "a finish can replace the colour");
    check(!spanned.mesh().hasFaceColor(0) &&
              spanned.mesh().faceFinish(0) == wb::FaceFinish::Oak,
          "a finish clears the colour");
    check(spanned.applyMaterial({0}, wb::Material::none()), "Plain clears the material");
    check(!spanned.mesh().hasFaceColor(0) &&
              spanned.mesh().faceFinish(0) == wb::FaceFinish::Plain,
          "Plain leaves a bare face");
    check(spanned.undo(), "undo restores the finish");
    check(spanned.mesh().faceFinish(0) == wb::FaceFinish::Oak &&
              !spanned.mesh().hasFaceColor(0),
          "undo puts the previous material back");
}

/// The arc tool samples a three-point arc into a polyline, and labels can be
/// edited and moved as single undo steps.
void arcAndEditableLabels()
{
    wb::Document document;
    Camera camera = testCamera();
    wb::ArcTool arc(document);
    arc.activate();

    check(!arc.click(queryAt(camera, document, wb::Vec3(-1.0, 0.0, 0.0))),
          "the first arc click only sets the start");
    check(arc.hasStart() && !arc.hasEnd(), "the start is remembered");
    check(!arc.click(queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.0))),
          "the second arc click only sets the end");
    check(arc.hasEnd(), "the end is remembered");
    check(arc.click(queryAt(camera, document, wb::Vec3(0.0, 1.0, 0.0))),
          "the third click commits the arc");
    check(!document.looseEdges().empty(), "the arc leaves a sampled chain");
    check(document.mesh().faceCount() == 0, "an open arc does not close a face");

    bool onCircle = true;
    for (const wb::Segment& edge : document.looseEdges()) {
        const double radius = glm::length(glm::dvec2(edge.a.x, edge.a.y));
        if (std::abs(radius - 1.0) > 1e-6) onCircle = false;
    }
    check(onCircle, "every sampled arc point is on the circle through the three clicks");

    check(document.addText(wb::Vec3(0.0, 0.0, 0.0), "before"), "a label is placed");
    check(document.setText(0, "after"), "the label text can be edited");
    check(document.texts()[0].text == "after", "the edited text is stored");
    check(document.moveText(0, wb::Vec3(1.0, 2.0, 0.0)), "the label can be moved");
    check(near(document.texts()[0].position.x, 1.0), "the label anchor moved");
    check(document.undo(), "the move is undone");
    check(near(document.texts()[0].position.x, 0.0), "undo restores the anchor");
    check(document.undo(), "the text edit is undone");
    check(document.texts()[0].text == "before", "undo restores the text");
}

/// A transform with no effect must not be recorded as an undo step or bump the
/// revision, or a saved document would show as modified after a no-op scale.
void shapesDrawOnFaces()
{
    // A vertical face in the XZ plane, facing -Y, seen from the default camera.
    const std::vector<wb::Vec3> wall = {wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                                        wb::Vec3(1.0, 0.0, 1.0), wb::Vec3(0.0, 0.0, 1.0)};

    const auto wallCamera = [] {
        Camera camera;
        camera.setViewport(800, 600);
        camera.setTarget(wb::Vec3(0.5, 0.0, 0.5));
        camera.setDistance(2.0);
        return camera;
    };

    {
        wb::Document document;
        check(document.addFace(wall), "the vertical wall is built");
        Camera camera = wallCamera();

        wb::RectangleTool tool(document);
        tool.activate();
        check(!tool.click(queryAt(camera, document, wb::Vec3(0.2, 0.0, 0.2))),
              "the first wall corner only places the rectangle");
        check(tool.click(queryAt(camera, document, wb::Vec3(0.7, 0.0, 0.7))),
              "the rectangle commits on the wall");

        check(document.mesh().faceCount() == 2, "the wall is split around the rectangle");
        check(document.mesh().faceHasHoles(0), "the wall keeps the rectangle as an opening");
        check(document.mesh().faceNormal(1).y < -0.99,
              "the inner rectangle keeps the wall's normal");
        for (int vertex : document.mesh().faceLoop(1))
            check(std::abs(document.mesh().vertices()[vertex].position.y) < 1e-9,
                  "a rectangle corner lies on the wall plane");
        checkValid(document, "after a rectangle on a vertical face");
    }

    {
        wb::Document document;
        check(document.addFace(wall), "the vertical wall is built");
        Camera camera = wallCamera();

        wb::CircleTool tool(document, 6, "Polygon");
        tool.activate();
        check(!tool.click(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.5))),
              "the polygon centre is placed on the wall");
        check(tool.click(queryAt(camera, document, wb::Vec3(0.7, 0.0, 0.5))),
              "the polygon commits on the wall");

        check(document.mesh().faceCount() == 2, "the wall is split around the polygon");
        check(document.mesh().faceHasHoles(0), "the polygon becomes an opening in the wall");
        check(document.mesh().faceNormal(1).y < -0.99,
              "the polygon keeps the wall's normal");
        for (int vertex : document.mesh().faceLoop(1))
            check(std::abs(document.mesh().vertices()[vertex].position.y) < 1e-9,
                  "a polygon corner lies on the wall plane");
        checkValid(document, "after a polygon on a vertical face");
    }

    {
        wb::Document document;
        check(document.addFace(wall), "the vertical wall is built");
        Camera camera = wallCamera();

        wb::ArcTool tool(document);
        tool.activate();
        check(!tool.click(queryAt(camera, document, wb::Vec3(0.2, 0.0, 0.3))),
              "the arc start is placed on the wall");
        check(!tool.click(queryAt(camera, document, wb::Vec3(0.8, 0.0, 0.3))),
              "the arc end is placed on the wall");
        check(tool.click(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.6))),
              "the arc commits on the wall");

        check(!document.looseEdges().empty(), "the arc becomes loose segments");
        for (const wb::Segment& segment : document.looseEdges()) {
            check(std::abs(segment.a.y) < 1e-9 && std::abs(segment.b.y) < 1e-9,
                  "every arc point lies on the wall plane");
        }
    }
}

/// A shape crossing a face boundary is stamped into the face as one undo step,
/// and undo puts the original single face back.
void crossingShapeSplitsTheFace()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(10.0, 0.0, 0.0),
                            wb::Vec3(10.0, 10.0, 0.0), wb::Vec3(0.0, 10.0, 0.0)}),
          "the sheet is built");

    check(document.addFace({wb::Vec3(5.0, -5.0, 0.0), wb::Vec3(15.0, -5.0, 0.0),
                            wb::Vec3(15.0, 5.0, 0.0), wb::Vec3(5.0, 5.0, 0.0)}),
          "a shape crossing the boundary is drawn");
    check(document.mesh().faceCount() == 3, "the crossing shape splits the face, got " +
                                                 std::to_string(document.mesh().faceCount()));
    check(near(area(document), 175.0, 1e-9),
          "the split covers the union once, got " + std::to_string(area(document)));
    checkValid(document, "after drawing across a boundary");

    check(document.undo(), "the crossing split is one undo step");
    check(document.mesh().faceCount() == 1, "undo restores the single face");
    check(near(area(document), 100.0, 1e-9), "undo restores its area");
    checkValid(document, "after undoing the crossing split");
}

void typedSizeResizesTheLastShape()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::RectangleTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "first click places the rectangle corner");
    check(tool.click(queryAt(camera, document, wb::Vec3(4.0, 3.0, 0.0))),
          "second click commits the rectangle");
    check(document.mesh().faceCount() == 1, "one rectangle face before typing");
    check(tool.hasLastSize(), "the committed rectangle accepts a typed size");

    check(tool.applySize(2.0, 2.0), "a typed size resizes the just-drawn rectangle");
    check(document.mesh().faceCount() == 1,
          "resizing replaces the face instead of stacking, got " +
              std::to_string(document.mesh().faceCount()));
    check(document.mesh().vertexCount() == 4,
          "resizing leaves four corners, got " +
              std::to_string(document.mesh().vertexCount()));
    check(near(area(document), 4.0, 1e-6), "resized area is 2 x 2, got " +
                                              std::to_string(area(document)));
    checkValid(document, "after a typed resize");

    check(tool.applySize(1.0, 1.0), "a second typed size resizes it again");
    check(near(area(document), 1.0, 1e-6), "second resize area is 1");

    check(document.undo(), "the typed resize is one undo step");
    check(document.mesh().faceCount() == 0, "undo removes the resized rectangle");

    // Moving the cursor after finishing a shape keeps the correction window
    // open; only starting the next shape closes it.
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "first click places a new corner");
    check(tool.click(queryAt(camera, document, wb::Vec3(3.0, 3.0, 0.0))),
          "second click commits the new rectangle");
    tool.hover(queryAt(camera, document, wb::Vec3(3.2, 3.1, 0.0)));
    check(tool.hasLastSize(), "moving the cursor keeps the resize window open");
    check(tool.applySize(2.0, 2.0), "a typed size after moving still resizes it");
    check(near(area(document), 4.0, 1e-6), "the moved-then-retyped rectangle is 2 x 2");

    check(!tool.click(queryAt(camera, document, wb::Vec3(10.0, 0.0, 0.0))),
          "a new first click places a corner");
    check(!tool.hasLastSize(), "starting the next shape ends the resize window");

    wb::CircleTool circle(document, 24, "Circle");
    circle.activate();
    check(!circle.click(queryAt(camera, document, wb::Vec3(8.0, 8.0, 0.0))),
          "first click sets the circle centre");
    check(circle.click(queryAt(camera, document, wb::Vec3(9.0, 8.0, 0.0))),
          "second click commits the circle");
    check(circle.hasLastRadius(), "the committed circle accepts a typed radius");
    check(circle.applyRadius(2.0), "a typed radius resizes the just-drawn circle");
    check(document.mesh().vertexCount() == 28,
          "resizing replaces the 24-gon in place, got " +
              std::to_string(document.mesh().vertexCount()));
    check(document.mesh().faceCount() == 2, "one rectangle and one circle remain");
    checkValid(document, "after a typed circle resize");

    // A different edit in between must not be undone to move the old shape.
    document.addEdge(wb::Vec3(20.0, 0.0, 0.0), wb::Vec3(21.0, 0.0, 0.0));
    check(!circle.applyRadius(3.0), "a resize is refused once another edit intervened");
    check(document.looseEdges().size() == 1, "the intervening edit survives");
}

/// A point is not just a marker: inference snaps to it like a vertex, so a line
/// can be drawn exactly to the location it holds.
void lineSnapsToAStandalonePoint()
{
    wb::Document document;
    document.addPoint({2.0, 1.0, 0.0});
    Camera camera = testCamera();

    wb::LineTool line(document);
    line.activate();
    check(!line.click(queryAt(camera, document, wb::Vec3(0.0, 1.0, 0.0))),
          "the line anchors on the ground");

    // Aimed near the point rather than exactly on it, the cursor still snaps.
    const wb::InferQuery aim = queryAt(camera, document, wb::Vec3(1.9, 1.0, 0.0), 10.0);
    line.hover(aim);
    check(line.snap().kind == wb::SnapKind::Point,
          std::string("the cursor snaps to the point, got ") +
              wb::snapLabel(line.snap().kind));
    check(near(line.snap().point.x, 2.0) && near(line.snap().point.y, 1.0),
          "the snap sits exactly on the point");
    check(line.snap().marker == 0, "the snap names the point's index");

    check(line.click(aim), "the line is drawn to the point");
    check(document.looseEdges().size() == 1, "the line is a loose edge");
    const wb::Segment& drawn = document.looseEdges().front();
    check(near(drawn.b.x, 2.0) && near(drawn.b.y, 1.0),
          "the edge ends exactly on the point, got (" + std::to_string(drawn.b.x) + ", " +
              std::to_string(drawn.b.y) + ")");
    check(document.points().size() == 1, "drawing to a point does not add another");
}

/// The arc accepts a typed bulge distance after its start and end clicks.
void typedArcBulge()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::ArcTool arc(document);
    arc.activate();
    check(!arc.click(queryAt(camera, document, wb::Vec3(-1.0, 0.0, 0.0))),
          "the arc start is placed");
    check(!arc.click(queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.0))),
          "the arc end is placed");
    check(!arc.applyBulge(0.0), "a zero bulge is refused");
    check(arc.applyBulge(1.0), "a typed bulge commits the arc");
    check(!document.looseEdges().empty(), "the arc leaves a sampled chain");

    bool peak = false;
    for (const wb::Segment& segment : document.looseEdges()) {
        for (const wb::Vec3& point : {segment.a, segment.b}) {
            if (near(point.x, 0.0, 1e-6) && near(point.y, 1.0, 1e-6)) peak = true;
        }
    }
    check(peak, "the typed bulge puts the arc peak one metre off the chord");
    check(document.undo(), "the typed arc is undoable");
    check(document.looseEdges().empty(), "undo removes the arc");
}

/// The point the bulge was clicked or typed at is a vertex of the chain, not
/// merely near one. Half a circle rounded to an odd number of segments misses
/// its apex, and the same arc was sampled differently on GCC and MSVC.
void theArcPassesThroughItsBulgePoint()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::ArcTool arc(document);
    arc.activate();
    check(!arc.click(queryAt(camera, document, wb::Vec3(-1.0, 0.0, 0.0))),
          "the arc start is placed");
    check(!arc.click(queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.0))),
          "the arc end is placed");
    // Deliberately off the chord's midpoint: no round number of evenly spaced
    // samples lands here by luck.
    check(arc.click(queryAt(camera, document, wb::Vec3(0.6, 0.7, 0.0))),
          "the third click commits the arc through the bulge point");

    bool atBulgePoint = false;
    for (const wb::Segment& segment : document.looseEdges()) {
        for (const wb::Vec3& point : {segment.a, segment.b}) {
            if (near(point.x, 0.6, 1e-6) && near(point.y, 0.7, 1e-6)) atBulgePoint = true;
        }
    }
    check(atBulgePoint, "the arc passes through the bulge point that was clicked");
}

/// Horizontal lines on a side face meet the vertical side lines exactly at the
/// crossing, at the height the line started from, so the two lines share a
/// vertex instead of missing each other by a few pixels.
void lineIntersectionLandsOnTheCrossing()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
    check(document.extrudeFace(0, 3.0) >= 0, "the plate becomes a box");
    check(document.addEdge(wb::Vec3(1.0, 0.0, 3.0), wb::Vec3(1.0, 0.0, 0.0)),
          "the first vertical side line is drawn");
    check(document.addEdge(wb::Vec3(3.0, 0.0, 3.0), wb::Vec3(3.0, 0.0, 0.0)),
          "the second vertical side line is drawn");

    Camera camera;
    camera.setViewport(800, 600);
    camera.setTarget(wb::Vec3(2.0, 0.0, 1.5));
    camera.setDistance(20.0);

    wb::LineTool line(document);
    line.activate();
    check(!line.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 2.0), 8.0)),
          "the horizontal line starts on the left edge");

    // The cursor is a little above and past the vertical line. On Edge alone
    // would take the cursor's own height; the crossing keeps the line level.
    line.hover(queryAt(camera, document, wb::Vec3(1.03, 0.0, 2.05), 8.0));
    check(line.snap().kind == wb::SnapKind::Intersection,
          "the vertical side line offers an intersection, got " +
              std::string(wb::snapLabel(line.snap().kind)));
    check(near(line.snap().point.x, 1.0, 1e-9),
          "the endpoint sits on the vertical, got x=" +
              std::to_string(line.snap().point.x));
    check(near(line.snap().point.z, 2.0, 1e-6),
          "the endpoint keeps the line's height, got z=" +
              std::to_string(line.snap().point.z));

    check(line.click(queryAt(camera, document, wb::Vec3(1.03, 0.0, 2.05), 8.0)),
          "the first horizontal line commits");

    line.hover(queryAt(camera, document, wb::Vec3(3.03, 0.0, 2.02), 8.0));
    check(line.snap().kind == wb::SnapKind::Intersection,
          "the second vertical offers an intersection, got " +
              std::string(wb::snapLabel(line.snap().kind)));
    check(near(line.snap().point.x, 3.0, 1e-9) && near(line.snap().point.z, 2.0, 1e-6),
          "the second crossing is exact, got (" +
              std::to_string(line.snap().point.x) + ", " +
              std::to_string(line.snap().point.z) + ")");
    check(line.click(queryAt(camera, document, wb::Vec3(3.03, 0.0, 2.02), 8.0)),
          "the second horizontal line commits");

    bool firstCrossing = false;
    bool secondCrossing = false;
    for (const wb::Vertex& vertex : document.mesh().vertices()) {
        if (!near(vertex.position.y, 0.0, 1e-9)) continue;
        if (near(vertex.position.x, 1.0, 1e-6) && near(vertex.position.z, 2.0, 1e-6))
            firstCrossing = true;
        if (near(vertex.position.x, 3.0, 1e-6) && near(vertex.position.z, 2.0, 1e-6))
            secondCrossing = true;
    }
    check(firstCrossing && secondCrossing, "both crossings became vertices");
    check(document.looseEdges().empty(), "both horizontal lines are mesh edges");
    checkValid(document, "after two horizontal lines on the side face");
}

/// The reported side-face workflow: two lines across the top, their side-face
/// continuations, and a horizontal joining them. The horizontal has to land
/// under the second line before that line exists, and the completed U has to
/// close into a rectangle even though its lower corners are loose.
void sideFaceLinesCloseTheRectangle()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
    check(document.extrudeFace(0, 3.0) >= 0, "the plate becomes a box");
    check(document.addEdge(wb::Vec3(1.0, 0.0, 3.0), wb::Vec3(1.0, 4.0, 3.0)),
          "the first top-face line is drawn");
    check(document.addEdge(wb::Vec3(3.0, 0.0, 3.0), wb::Vec3(3.0, 4.0, 3.0)),
          "the second top-face line is drawn");
    check(document.mesh().faceCount() == 8,
          "the top is three strips, got " + std::to_string(document.mesh().faceCount()));

    Camera camera;
    camera.setViewport(800, 600);
    camera.setTarget(wb::Vec3(2.0, 0.0, 1.5));
    camera.setDistance(20.0);

    wb::LineTool line(document);
    line.activate();
    check(!line.click(queryAt(camera, document, wb::Vec3(1.0, 0.0, 3.0), 8.0)),
          "the first side line starts at its top-face endpoint");
    check(line.click(queryAt(camera, document, wb::Vec3(1.0, 0.0, 1.0), 8.0)),
          "the first side line hangs from the top edge");
    check(document.looseEdges().size() == 1,
          "the first side line stays loose until a face closes, got " +
              std::to_string(document.looseEdges().size()));

    // The second side line does not exist yet. The horizontal has to stop on
    // the vertical alignment through the second top-face endpoint.
    line.hover(queryAt(camera, document, wb::Vec3(2.97, 0.0, 1.02), 8.0));
    check(line.snap().kind == wb::SnapKind::Intersection,
          "the horizontal finds the next side line's alignment, got " +
              std::string(wb::snapLabel(line.snap().kind)));
    check(near(line.snap().point.x, 3.0, 1e-9) && near(line.snap().point.z, 1.0, 1e-6),
          "the alignment is square, got (" + std::to_string(line.snap().point.x) +
              ", " + std::to_string(line.snap().point.z) + ")");
    check(line.click(queryAt(camera, document, wb::Vec3(2.97, 0.0, 1.02), 8.0)),
          "the horizontal is committed");

    check(document.mesh().faceCount() == 8,
          "the open U has not created a face yet, got " +
              std::to_string(document.mesh().faceCount()));
    check(line.click(queryAt(camera, document, wb::Vec3(3.0, 0.0, 3.0), 8.0)),
          "the second side line closes the rectangle");

    check(document.looseEdges().empty(),
          "all three sides became mesh edges, got " +
              std::to_string(document.looseEdges().size()) + " loose");
    check(document.mesh().faceCount() == 9,
          "the wall is split by the new rectangle, got " +
              std::to_string(document.mesh().faceCount()));

    int rectangle = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).y > -0.99) continue;
        const std::vector<int> loop = document.mesh().faceLoop(face);
        if (loop.size() != 4) continue;
        bool topLeft = false;
        bool bottomLeft = false;
        bool bottomRight = false;
        bool topRight = false;
        for (int vertex : loop) {
            const wb::Vec3& point = document.mesh().vertices()[vertex].position;
            if (near(point.x, 1.0, 1e-6) && near(point.z, 3.0, 1e-6)) topLeft = true;
            if (near(point.x, 1.0, 1e-6) && near(point.z, 1.0, 1e-6)) bottomLeft = true;
            if (near(point.x, 3.0, 1e-6) && near(point.z, 1.0, 1e-6)) bottomRight = true;
            if (near(point.x, 3.0, 1e-6) && near(point.z, 3.0, 1e-6)) topRight = true;
        }
        if (topLeft && bottomLeft && bottomRight && topRight) rectangle = face;
    }
    check(rectangle >= 0, "the side-face rectangle is its own face");
    checkValid(document, "after closing a side-face rectangle from loose lines");
}

/// A closed square drawn with the Line tool in the middle of an existing face
/// must split that face into a ring plus an inner face. Closing the loop used to
/// add a second face on the same plane, so the square could not be picked or
/// pushed on its own.
/// The rectangle's axes follow the geometry under the cursor. Hovering a line
/// drawn across the face turns the rectangle to run along that line, and the
/// direction stays latched once the cursor moves off it, which is the only way
/// to pull a rectangle off a line and give it width.
void rectangleAxisFollowsTheHoveredLine()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                            wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
          "the plate is built");
    // Neither end reaches the boundary, so the line stays a drawn line.
    check(document.addEdge({1.0, 1.0, 0.0}, {3.0, 3.0, 0.0}),
          "the diagonal line is drawn");
    check(document.looseEdges().size() == 1, "the diagonal is a drawn line");

    Camera camera = testCamera();
    wb::RectangleTool tool(document);
    tool.activate();
    tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));

    const auto edgesRunAlong = [&tool](const wb::Vec3& direction) {
        for (std::size_t i = 0; i + 1 < tool.previewLines().size(); i += 2) {
            const wb::Vec3 edge = tool.previewLines()[i + 1] - tool.previewLines()[i];
            const double length = glm::length(edge);
            if (length <= 1e-9) continue;
            const double scale = length * glm::length(direction);
            const double across = glm::length(glm::cross(edge, direction)) / scale;
            const double perpendicular =
                glm::length(glm::cross(edge, wb::Vec3(-direction.y, direction.x, direction.z))) /
                scale;
            if (across > 1e-6 && perpendicular > 1e-6) return false;
        }
        return true;
    };

    // Pointing at the line turns the rectangle onto it.
    tool.hover(queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0)));
    check(tool.previewLines().size() == 8, "the preview is a rectangle outline");
    check(edgesRunAlong(wb::Vec3(1.0, 1.0, 0.0)),
          "hovering the line turns the rectangle onto it");

    // Moving away from the line keeps the direction, so the rectangle can be
    // given a width without losing the alignment.
    tool.hover(queryAt(camera, document, wb::Vec3(1.0, 3.0, 0.0)));
    check(edgesRunAlong(wb::Vec3(1.0, 1.0, 0.0)),
          "the direction stays after the cursor leaves the line");
}

/// Hovering a vertex turns the rectangle onto the edge that leads to it. An
/// endpoint snap has no edge of its own, so before this every corner of a face
/// gave the same face basis and the axes never changed as the cursor moved.
void rectangleAxisFollowsTheHoveredVertex()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                            wb::Vec3(5.0, 3.0, 0.0)}),
          "the triangular plate is built");

    Camera camera = testCamera();
    wb::RectangleTool tool(document);
    tool.activate();
    tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
    // The far corner is reached along (5, 3), the face's slanted edge.
    tool.hover(queryAt(camera, document, wb::Vec3(5.0, 3.0, 0.0)));
    check(tool.previewLines().size() == 8, "the preview is a rectangle outline");

    bool alongSlant = tool.previewLines().size() == 8;
    for (std::size_t i = 0; i + 1 < tool.previewLines().size(); i += 2) {
        const wb::Vec3 edge = tool.previewLines()[i + 1] - tool.previewLines()[i];
        const double length = glm::length(edge);
        if (length <= 1e-9) continue;
        const double along =
            glm::length(glm::cross(edge, wb::Vec3(5.0, 3.0, 0.0))) / (length * 5.8309519);
        const double across =
            glm::length(glm::cross(edge, wb::Vec3(-3.0, 5.0, 0.0))) / (length * 5.8309519);
        if (along > 1e-6 && across > 1e-6) alongSlant = false;
    }
    check(alongSlant, "hovering the corner turns the rectangle onto its edge");
}

/// A rectangle started on a wall and then pointed at the ground finishes there.
/// The plane used to be fixed by the first click, so the shape stayed in the
/// wall's plane however far the cursor moved; a wall rectangle could never be
/// turned into a ground one without cancelling it.
void rectangleMovesToTheSurfaceUnderTheCursor()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                            wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
          "the plate is built");
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");

    Camera camera = testCamera();
    wb::RectangleTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(4.0, 2.0, 1.0))),
          "the first corner is placed on the wall");
    check(tool.hasCorner(), "the rectangle is under way");

    // Every preview point on one plane: `axis` is constant at `value`.
    const auto inPlane = [&tool](int axis, double value) {
        const std::vector<wb::Vec3>& lines = tool.previewLines();
        if (lines.size() != 8) return false;
        for (const wb::Vec3& point : lines)
            if (std::abs(point[axis] - value) > 1e-6) return false;
        return true;
    };
    // The first click is the user's reference point: it must not move.
    const auto cornerIsWhereItWasClicked = [&tool]() {
        return near(tool.corner().x, 4.0) && near(tool.corner().y, 2.0) &&
               near(tool.corner().z, 1.0);
    };

    // Still on the wall: the rectangle stays in the wall's plane, x = 4.
    tool.hover(queryAt(camera, document, wb::Vec3(4.0, 3.0, 1.0)));
    check(inPlane(0, 4.0), "the rectangle stays in the wall's plane");
    check(cornerIsWhereItWasClicked(), "the first corner stays where it was clicked");

    // Clear of the box on the ground: the rectangle turns horizontal. It turns
    // about the corner that was clicked, which is what makes it drawable: a
    // corner dropped onto the ground moved out from under the pointer.
    const wb::InferQuery ground = queryAt(camera, document, wb::Vec3(6.0, -3.0, 0.0));
    tool.hover(ground);
    check(inPlane(2, 1.0), "pointing at the ground turns the rectangle horizontal");
    check(cornerIsWhereItWasClicked(), "turning the rectangle does not move the first corner");
    // The cursor is the ray through that pixel met by the horizontal plane
    // through the first corner, so the size is measured from the corner in that
    // plane, not across the floor.
    const Ray ray = camera.rayThrough(ground.screen);
    const wb::Vec3 onPlane = ray.origin + ray.dir * ((1.0 - ray.origin.z) / ray.dir.z);
    check(near(tool.width(), std::abs(onPlane.x - 4.0), 1e-6) &&
              near(tool.depth(), std::abs(onPlane.y - 2.0), 1e-6),
          "the horizontal rectangle measures from the first corner, got " +
              std::to_string(tool.width()) + " x " + std::to_string(tool.depth()));

    // Back onto the wall it is the wall rectangle again: 1 m along, 0.5 m up.
    tool.hover(queryAt(camera, document, wb::Vec3(4.0, 3.0, 1.5)));
    check(inPlane(0, 4.0), "pointing back at the wall brings the rectangle back");
    check(near(tool.width(), 1.0, 1e-6) && near(tool.depth(), 0.5, 1e-6),
          "the wall rectangle measures 1 x 0.5 from the first corner");

    // Turning the rectangle must not cost the face: the second click commits.
    check(tool.click(queryAt(camera, document, wb::Vec3(4.0, 3.0, 1.5))),
          "the rectangle commits after being turned");
    check(document.mesh().faceCount() == 7,
          "the wall is split by the rectangle, got " +
              std::to_string(document.mesh().faceCount()) + " faces");
    checkValid(document, "after a rectangle that turned while being drawn");
}

/// A rectangle keeps recognising the corners of the face it is drawn on after
/// the cursor has strayed over other geometry. A vertex snap used to re-orient
/// the rectangle's plane, and every corner of the face it was drawing on then
/// lay outside that plane, so the pointer stopped snapping to the very points
/// the user was aiming at.
void rectangleKeepsSnappingToItsOwnFace()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                            wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
          "the plate is built");
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");

    Camera camera = testCamera();
    wb::RectangleTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(4.0, 2.0, 1.0))),
          "the first corner is placed on the wall");

    // On the way to the target the cursor passes over a corner of another face.
    tool.hover(queryAt(camera, document, wb::Vec3(0.0, 0.0, 2.0)));

    tool.hover(queryAt(camera, document, wb::Vec3(4.0, 0.0, 2.0)));
    check(tool.snap().kind == wb::SnapKind::Endpoint,
          std::string("the wall's corner is snapped, got ") + wb::snapLabel(tool.snap().kind));
    check(glm::distance(tool.snap().point, wb::Vec3(4.0, 0.0, 2.0)) < 1e-9,
          "the snap is the corner itself");

    bool onTheWall = tool.previewLines().size() == 8;
    for (const wb::Vec3& point : tool.previewLines())
        if (!near(point.x, 4.0)) onTheWall = false;
    check(onTheWall, "the rectangle stays in the wall's plane");

    check(tool.click(queryAt(camera, document, wb::Vec3(4.0, 0.0, 2.0))),
          "the rectangle commits to the snapped corner");
    checkValid(document, "after a rectangle snapped to a wall corner");
}

/// The rectangle takes the point the cursor is on, even when it lies outside the
/// plane the shape started in, by tilting to hold it. Every other tool snaps to
/// whatever is under the pointer; the rectangle used to drop the hit and put a
/// ray-plane point near it, which is what made the pointer look as if it could
/// not find the corner it was on.
void rectangleTakesThePointUnderTheCursor()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                            wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
          "the plate is built");
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");

    Camera camera = testCamera();
    wb::RectangleTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(4.0, 2.0, 1.0))),
          "the first corner is placed on the wall");

    // A corner of the top face: in front of the eye, outside the wall's plane.
    tool.hover(queryAt(camera, document, wb::Vec3(0.0, 0.0, 2.0)));
    check(tool.snap().kind == wb::SnapKind::Endpoint,
          std::string("the corner is snapped even though it is off the plane, got ") +
              wb::snapLabel(tool.snap().kind));
    check(glm::distance(tool.snap().point, wb::Vec3(0.0, 0.0, 2.0)) < 1e-9,
          "the snap is the corner itself");

    bool reachesTheCorner = false;
    for (const wb::Vec3& point : tool.previewLines())
        if (glm::distance(point, wb::Vec3(0.0, 0.0, 2.0)) < 1e-6) reachesTheCorner = true;
    check(tool.previewLines().size() == 8, "the preview is still a rectangle outline");
    check(reachesTheCorner, "the rectangle reaches the corner it snapped to");
    check(glm::distance(tool.corner(), wb::Vec3(4.0, 2.0, 1.0)) < 1e-9,
          "the first corner stays where it was clicked");
}

/// A C-shaped recess: bottom, back wall and top, 4 m deep. A rectangle drawn
/// corner to opposite corner on any of them has to take that face's plane —
/// including the missing wall, where the two corners are all there is to go on.
/// Covering a face that is already there is accepted and changes nothing.
void rectangleFillsTheFacesOfACShapedRecess()
{
    struct Case {
        const char* name;
        wb::Vec3 first;
        wb::Vec3 second;
        wb::Vec3 centre;
        wb::Vec3 normal;
    };
    const Case cases[] = {
        {"bottom", {0.0, 0.0, 0.0}, {4.0, 2.0, 0.0}, {2.0, 1.0, 0.0}, {0.0, 0.0, 1.0}},
        {"side", {0.0, 0.0, 0.0}, {0.0, 2.0, 2.0}, {0.0, 1.0, 1.0}, {1.0, 0.0, 0.0}},
        {"top", {0.0, 0.0, 2.0}, {4.0, 2.0, 2.0}, {2.0, 1.0, 2.0}, {0.0, 0.0, 1.0}},
    };

    for (const Case& c : cases) {
        for (int erased = 0; erased < 2; ++erased) {
            wb::Document document;
            check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                                    wb::Vec3(4.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}),
                  "the recess bottom is built");
            check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.0, 0.0, 2.0),
                                    wb::Vec3(0.0, 2.0, 2.0), wb::Vec3(0.0, 2.0, 0.0)}),
                  "the recess back wall is built");
            check(document.addFace({wb::Vec3(0.0, 0.0, 2.0), wb::Vec3(0.0, 2.0, 2.0),
                                    wb::Vec3(4.0, 2.0, 2.0), wb::Vec3(4.0, 0.0, 2.0)}),
                  "the recess top is built");

            const std::string label = std::string(c.name) + (erased ? " opening" : " covered");
            if (erased) {
                int target = -1;
                for (int face = 0; face < document.mesh().faceCount(); ++face)
                    if (glm::distance(document.mesh().faceCenter(face), c.centre) < 0.01)
                        target = face;
                check(target >= 0, label + ": the face to remove is found");
                check(document.eraseFace(target), label + ": the face is removed");
            }

            Camera camera = testCamera();
            wb::RectangleTool tool(document);
            tool.activate();
            const std::size_t before = document.mesh().faceCount();

            check(!tool.click(queryAt(camera, document, c.first)),
                  label + ": the first corner is placed");
            tool.hover(queryAt(camera, document, c.second));
            check(std::abs(glm::dot(tool.snap().point - c.centre, glm::normalize(c.normal))) <
                      1e-6,
                  label + ": the opposite corner is snapped on that face's plane");
            check(tool.click(queryAt(camera, document, c.second)), label + ": the rectangle lands");
            check(!tool.refused(), label + ": it is not refused");

            if (erased) {
                check(static_cast<std::size_t>(document.mesh().faceCount()) == before + 1,
                      label + ": the missing face is created, got " +
                          std::to_string(document.mesh().faceCount()));
                bool onPlane = false;
                const wb::Vec3 normal = glm::normalize(c.normal);
                for (int face = 0; face < document.mesh().faceCount(); ++face)
                    if (glm::distance(document.mesh().faceCenter(face), c.centre) < 1e-6 &&
                        std::abs(glm::dot(document.mesh().faceNormal(face), normal)) > 0.99)
                        onPlane = true;
                check(onPlane, label + ": the new face has the recess face's plane and place");
            } else {
                check(static_cast<std::size_t>(document.mesh().faceCount()) == before,
                      label + ": covering the face that is already there adds nothing, got " +
                          std::to_string(document.mesh().faceCount()));
            }
            checkValid(document, (label + ": after the rectangle").c_str());
        }
    }
}

/// A rectangle started on a shared corner stays on the surface it is drawn on.
/// All three faces meet at that one pixel, and the wall can be the face pointing
/// at the camera hardest, which used to put the shape up the wall: the opposite
/// corner then stood far off the face and the face never appeared.
void rectangleFromASharedCornerStaysOnTheFace()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                            wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
          "the plate is built");
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");

    Camera camera = testCamera();
    wb::RectangleTool tool(document);
    tool.activate();

    // The top corner, shared by the top face and two walls.
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 2.0))),
          "the first corner is placed on the shared corner");
    tool.hover(queryAt(camera, document, wb::Vec3(4.0, 2.0, 2.0)));

    check(tool.snap().kind == wb::SnapKind::Midpoint,
          std::string("the opposite edge point is snapped, got ") +
              wb::snapLabel(tool.snap().kind));
    check(std::abs(tool.snap().point.z - 2.0) < 1e-9,
          "the snap stays on the top face, not on a wall or the ground");

    // The face's own edge supplies one direction, so the two numbers can come
    // back either way round; what matters is that they are the face's 4 and 2
    // and not a wall-plane 6 x 2.
    const bool sized = (near(tool.width(), 4.0, 1e-6) && near(tool.depth(), 2.0, 1e-6)) ||
                       (near(tool.width(), 2.0, 1e-6) && near(tool.depth(), 4.0, 1e-6));
    check(sized, "the rectangle runs 4 by 2 on the top face, got " +
                     std::to_string(tool.width()) + " by " + std::to_string(tool.depth()));
    bool previewOnTop = true;
    for (const wb::Vec3& point : tool.previewLines())
        if (std::abs(point.z - 2.0) > 1e-6) previewOnTop = false;
    check(previewOnTop, "the preview lies on the top face");

    const std::size_t facesBefore = document.mesh().faceCount();
    check(tool.click(queryAt(camera, document, wb::Vec3(4.0, 2.0, 2.0))),
          "the rectangle is committed");
    check(static_cast<std::size_t>(document.mesh().faceCount()) == facesBefore + 1,
          "the rectangle adds a face on the top, got " +
              std::to_string(document.mesh().faceCount()));
    checkValid(document, "after a rectangle from a shared corner");
}

/// The pointer is moved across a face before its corner is clicked, which is how
/// a rectangle is started in the editor. The face under the pointer decides the
/// plane, even though the click itself lands on the shared corner.
void rectangleStartedFromAHoveredFaceStaysOnIt()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                            wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
          "the plate is built");
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");

    Camera camera = testCamera();
    wb::RectangleTool tool(document);
    tool.activate();

    tool.hover(queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0)));
    check(tool.snap().kind == wb::SnapKind::OnFace,
          std::string("the pointer is on the top face, got ") +
              wb::snapLabel(tool.snap().kind));

    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 2.0))),
          "the corner is placed where the faces meet");
    tool.hover(queryAt(camera, document, wb::Vec3(4.0, 2.0, 2.0)));
    check(std::abs(tool.snap().point.z - 2.0) < 1e-9,
          "the opposite corner stays on the face that was hovered");

    const std::size_t facesBefore = document.mesh().faceCount();
    check(tool.click(queryAt(camera, document, wb::Vec3(4.0, 2.0, 2.0))),
          "the rectangle is committed on that face");
    check(static_cast<std::size_t>(document.mesh().faceCount()) == facesBefore + 1,
          "the rectangle adds a face, got " +
              std::to_string(document.mesh().faceCount()));
    checkValid(document, "after a rectangle started from a hovered face");
}

/// The third number turns the rectangle being dragged into a box: the face and
/// its push are one undo step, a negative height goes the other way, and a
/// refused push leaves neither the face nor a half-built box behind.
void typedRectangleMakesABox()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::RectangleTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "the box starts from a corner");
    // The third number is previewed, not committed, while it is typed.
    check(tool.previewSize(2.0, 1.5, 1.0), "typing a height previews the box before Enter");
    std::size_t atTop = 0;
    for (const wb::Vec3& point : tool.previewLines())
        if (near(point.z, 1.0, 1e-9)) ++atTop;
    check(tool.previewLines().size() == 24 && atTop == 12,
          "the preview is the footprint, the lifted outline and four corners, got " +
              std::to_string(tool.previewLines().size()) + " points, " +
              std::to_string(atTop) + " of them at the top");
    check(tool.previewFaces().size() == 30,
          "the preview shades four walls and a top, ten triangles, got " +
              std::to_string(tool.previewFaces().size()) + " points");
    check(document.mesh().faceCount() == 0, "the preview commits nothing");

    check(tool.applySize(2.0, 1.5, 1.0), "a typed height turns the rectangle into a box");
    check(document.mesh().faceCount() == 6,
          "the box has six faces, got " + std::to_string(document.mesh().faceCount()));
    check(near(volume(document), 3.0, 1e-6),
          "the box holds 2 x 1.5 x 1, got " + std::to_string(volume(document)));
    check(!tool.hasLastSize(), "a finished box is not left open to a resize");
    checkValid(document, "after a typed box");

    check(document.undo(), "the box is one undo step");
    check(document.mesh().faceCount() == 0,
          "one undo takes the whole box away, got " +
              std::to_string(document.mesh().faceCount()) + " faces");

    // A negative height is the other side of the face, as Push/Pull allows.
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))), "a new corner");
    check(tool.applySize(1.0, 1.0, -2.0), "a negative height boxes the other way");
    check(near(volume(document), 2.0, 1e-6),
          "the box still holds 1 x 1 x 2, got " + std::to_string(volume(document)));
    document.undo();

    // A box standing on a face that is already there splits that face and pushes
    // the new rectangle: the plate underneath keeps its area and the box adds
    // its own, with no third face stacked on the plate.
    wb::Document plate;
    check(plate.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                         wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
          "the plate is drawn");
    wb::RectangleTool onPlate(plate);
    onPlate.activate();
    onPlate.click(queryAt(camera, plate, wb::Vec3(1.0, 1.0, 0.0)));
    check(onPlate.applySize(2.0, 2.0, 1.0), "a box can stand on a face");
    check(plate.mesh().faceCount() == 6,
          "the plate's ring, four walls and a cap, got " +
              std::to_string(plate.mesh().faceCount()) + " faces");
    // 12 of plate around the opening, four 2 x 1 walls and the 2 x 2 cap. The
    // step rule leaves the plate open under the box, exactly as pushing the same
    // rectangle with Push/Pull does; the typed box adds no new rule of its own.
    check(near(area(plate), 24.0, 1e-6),
          "the box adds its walls and cap to the plate around it, got " +
              std::to_string(area(plate)));
    checkValid(plate, "after a typed box standing on a face");

    // The other order works too: rectangle committed by its second click, then
    // the height typed. It is still one undo step, because the commit is undone
    // and redrawn as a box rather than left as a second command.
    wb::Document later;
    wb::RectangleTool committed(later);
    committed.activate();
    committed.click(queryAt(camera, later, wb::Vec3(0.0, 0.0, 0.0)));
    check(committed.click(queryAt(camera, later, wb::Vec3(2.0, 2.0, 0.0))),
          "the rectangle is committed by its second click");
    check(committed.hasLastSize(), "the committed rectangle still takes a typed size");
    check(committed.previewSize(2.0, 2.0, 1.0),
          "the height previews on the rectangle already committed");
    check(committed.applySize(2.0, 2.0, 1.0),
          "a height typed after the commit still makes a box");
    check(later.mesh().faceCount() == 6,
          "the late box has six faces, got " + std::to_string(later.mesh().faceCount()));
    check(near(volume(later), 4.0, 1e-6),
          "the late box holds 2 x 2 x 1, got " + std::to_string(volume(later)));
    checkValid(later, "after a box typed on the committed rectangle");
    check(later.undo() && later.mesh().faceCount() == 0,
          "one undo removes a box typed on the committed rectangle");
}

/// A shape that shares an edge with a face used to be reported as added while
/// nothing changed: the split path accepted the face without adding anything, so
/// the tool believed the rectangle existed and the user saw nothing.
void addFaceReportsOnlyWhatItAdds()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                            wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
          "the plate is built");
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");

    // A shape drawn in the plane of a face it merely touches makes the split
    // path run over geometry it cannot change. The contract is the same one the
    // rectangle tool reads: success means the model changed (or the shape was
    // already a face), never that a shape was quietly left out.
    const auto reportsWhatItChanged = [&document](const std::vector<wb::Vec3>& polygon,
                                                 const char* what) {
        const std::size_t facesBefore = document.mesh().faceCount();
        const double areaBefore = area(document);
        const bool added = document.addFace(polygon);
        const bool changed =
            static_cast<std::size_t>(document.mesh().faceCount()) != facesBefore ||
            std::abs(area(document) - areaBefore) > 1e-9;
        check(added == changed, std::string(what) + " reports exactly what it changed");
        return changed;
    };

    // In the wall's plane and above the box: it shares the box's top edge with
    // the wall but covers none of it.
    reportsWhatItChanged({wb::Vec3(0.0, 0.0, 2.0), wb::Vec3(6.0, 0.0, 2.0),
                          wb::Vec3(6.0, 0.0, 4.0), wb::Vec3(0.0, 0.0, 4.0)},
                         "a shape above the box");
    checkValid(document, "after adding a shape beside a face");

    // Beside the wall, sharing one of its vertical edges and none of its area.
    // That edge already carries the wall and the box's side, so a third face on
    // it cannot be added; the refusal has to be reported as one.
    reportsWhatItChanged({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                          wb::Vec3(6.0, 0.0, 2.0), wb::Vec3(4.0, 0.0, 2.0)},
                         "a shape sharing an edge with the wall");
    checkValid(document, "after adding a shape on the wall's edge");

    // Crossing the wall's top edge. Creating that shape is roadmap item 5;
    // reporting which of the two happened is this item, and it must hold here.
    reportsWhatItChanged({wb::Vec3(0.0, 0.0, 1.0), wb::Vec3(6.0, 0.0, 1.0),
                          wb::Vec3(6.0, 0.0, 3.0), wb::Vec3(0.0, 0.0, 3.0)},
                         "a shape crossing the wall's edge");
    checkValid(document, "after a shape crossing a face's edge");
}

/// A refused second click keeps the first corner so the user can simply move
/// and click again, and moving on clears the refusal sentence instead of
/// leaving it up while the cursor goes somewhere valid.
void rectangleRecoversFromARefusedClick()
{
    wb::Document document;
    const Camera camera = testCamera();
    wb::RectangleTool tool(document);
    tool.activate();

    const wb::InferQuery corner = queryAt(camera, document, wb::Vec3(0.0));
    check(!tool.click(corner), "the first click places the corner");
    check(!tool.click(corner), "a second click on the same corner adds nothing");
    check(tool.refused(), "the same-corner click is reported as refused");
    check(tool.hasCorner(), "the refused click keeps the first corner");
    const wb::Prompt refused = tool.prompt(wb::Unit::Meter);
    check(refused.alert && std::string(refused.text).find("refused") != std::string::npos,
          "the status line explains the refusal, got: " + std::string(refused.text));
    check(document.mesh().faceCount() == 0, "the refused click adds no face");

    const wb::InferQuery opposite = queryAt(camera, document, wb::Vec3(3.0, 2.0, 0.0));
    tool.hover(opposite);
    check(!tool.refused(), "moving the cursor clears the refusal");
    const wb::Prompt moved = tool.prompt(wb::Unit::Meter);
    check(!moved.alert && std::string(moved.text).find("refused") == std::string::npos,
          "the status line goes back to the rectangle size, got: " + std::string(moved.text));
    check(tool.click(opposite), "the rectangle commits on the next valid click");
    check(document.mesh().faceCount() == 1, "the recovered rectangle has one face");
    check(near(area(document), 6.0, 1e-6), "the recovered rectangle is 3 x 2");
    checkValid(document, "after recovering from a refused click");
    check(document.undo() && document.mesh().faceCount() == 0,
          "one undo removes the recovered rectangle");
}

/// A typed height that is refused leaves the corner in place so the user can
/// fall back to a flat rectangle. The old Push/Pull refusal must not remain in
/// the status line once the flat rectangle has committed.
void typedBoxRefusalClearsWhenAFlatRectangleReplacesIt()
{
    wb::Document document;
    const Camera camera = testCamera();
    wb::RectangleTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0))), "the corner is placed");
    check(tool.hasCorner(), "the first corner is held");

    // A separate slab above the ground, wide enough to sit in the footprint's
    // path whichever way the rectangle's plane is turned.
    check(document.addFace({wb::Vec3(-5.0, -5.0, 1.0), wb::Vec3(5.0, -5.0, 1.0),
                            wb::Vec3(5.0, 5.0, 1.0), wb::Vec3(-5.0, 5.0, 1.0)}),
          "the floating slab footprint is drawn");
    check(document.extrudeFace(0, 1.0) >= 0, "the floating slab is one metre thick");
    check(document.mesh().faceCount() == 6, "the floating slab has six faces");

    const std::uint64_t revision = document.revision();
    check(!tool.applySize(1.0, 1.0, 3.0),
          "a box tall enough to pass through the block is refused");
    check(tool.hasCorner(), "the refused box keeps the corner");
    check(document.revision() == revision, "the refused box records nothing");
    check(document.mesh().faceCount() == 6, "the refused box adds no faces");
    const wb::Prompt refused = tool.prompt(wb::Unit::Meter);
    check(refused.alert && std::string(refused.text).find("refused") != std::string::npos,
          "the refused box says why: " + std::string(refused.text));

    check(tool.applySize(1.0, 1.0), "a flat rectangle takes the kept corner");
    check(!tool.hasCorner(), "the flat rectangle finishes the gesture");
    check(document.mesh().faceCount() == 7, "the flat rectangle adds one face");
    const wb::Prompt placed = tool.prompt(wb::Unit::Meter);
    check(!placed.alert && std::string(placed.text).find("refused") == std::string::npos,
          "the old box refusal is cleared, got: " + std::string(placed.text));
    checkValid(document, "after replacing a refused box with a flat rectangle");
    check(document.undo() && document.mesh().faceCount() == 6,
          "one undo removes the flat rectangle and leaves the block");
}

/// A rectangle drawn on a wall beside a recess mouth touches the rim. The wall
/// ring's opening absorbs the shape into its union outline and the rectangle
/// becomes a face of its own, so the wall still covers its area once and the
/// box stays closed.
void rectangleBesideARecessMouthAddsAFace()
{
    wb::Document document;
    const Camera camera = testCamera();
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                            wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}),
          "the plate is built");
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
    check(document.addFace({wb::Vec3(0.5, 0.0, 0.5), wb::Vec3(1.5, 0.0, 0.5),
                            wb::Vec3(1.5, 0.0, 1.5), wb::Vec3(0.5, 0.0, 1.5)}),
          "the recess outline is drawn on the wall");
    int inner = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).y > -0.9) continue;
        if (glm::distance(document.mesh().faceCenter(face), wb::Vec3(1.0, 0.0, 1.0)) <
            1e-6)
            inner = face;
    }
    check(inner >= 0, "the drawn face is on the wall");
    check(document.extrudeFace(inner, -0.5) >= 0, "the recess is pushed in");

    const std::size_t facesBefore = static_cast<std::size_t>(document.mesh().faceCount());
    const double areaBefore = area(document);
    const std::uint64_t revision = document.revision();
    wb::RectangleTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(1.5, 0.0, 0.25))),
          "the first corner is placed on the wall beside the mouth");
    check(tool.click(queryAt(camera, document, wb::Vec3(1.9, 0.0, 1.75))),
          "a rectangle touching the recess rim commits");
    check(!tool.refused(), "the rectangle beside the rim is not refused");
    check(static_cast<std::size_t>(document.mesh().faceCount()) == facesBefore + 1,
          "the rectangle adds one face, got " +
              std::to_string(document.mesh().faceCount() - facesBefore));
    check(near(area(document), areaBefore, 1e-6),
          "the wall still covers the same area, got " + std::to_string(area(document)));
    check(document.revision() != revision, "the rectangle records a revision");
    int freeHalfEdges = 0;
    for (const wb::HalfEdge& edge : document.mesh().halfEdges())
        if (edge.twin < 0) ++freeHalfEdges;
    check(freeHalfEdges == 0, "the rectangle leaves the box closed, got " +
                                  std::to_string(freeHalfEdges) + " free half-edges");
    checkValid(document, "after a rectangle beside a recess mouth");

    check(document.undo() &&
              static_cast<std::size_t>(document.mesh().faceCount()) == facesBefore,
          "one undo removes the rectangle and restores the wall");
    check(near(area(document), areaBefore, 1e-9), "the undo restores the wall's area");
    checkValid(document, "after undoing the rectangle beside the recess");
}

/// Two rectangles drawn side by side on one wall: the second shares an edge
/// with the first, so the wall ring's opening grows to their union while the
/// second rectangle becomes one face of its own.
void adjacentRectanglesOnAWallEachAddOneFace()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                            wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}),
          "the plate is built");
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
    const double boxArea = area(document);

    check(document.addFace({wb::Vec3(0.5, 0.0, 0.5), wb::Vec3(1.0, 0.0, 0.5),
                            wb::Vec3(1.0, 0.0, 1.5), wb::Vec3(0.5, 0.0, 1.5)}),
          "the first rectangle on the wall is drawn");
    check(document.mesh().faceCount() == 7, "the first rectangle adds one face, got " +
                                               std::to_string(document.mesh().faceCount()));
    const std::size_t before = static_cast<std::size_t>(document.mesh().faceCount());
    check(document.addFace({wb::Vec3(1.0, 0.0, 0.5), wb::Vec3(1.5, 0.0, 0.5),
                            wb::Vec3(1.5, 0.0, 1.5), wb::Vec3(1.0, 0.0, 1.5)}),
          "the second rectangle beside the first is drawn");
    check(static_cast<std::size_t>(document.mesh().faceCount()) == before + 1,
          "the second rectangle adds one face, got " +
              std::to_string(document.mesh().faceCount() - before));
    check(near(area(document), boxArea, 1e-6),
          "the wall is still covered once, got " + std::to_string(area(document)));
    checkValid(document, "after two adjacent rectangles on one wall");
    check(document.undo() &&
              static_cast<std::size_t>(document.mesh().faceCount()) == before,
          "one undo removes the second rectangle");
    check(near(area(document), boxArea, 1e-6), "the undo keeps the wall's area");
    checkValid(document, "after undoing the second rectangle");
}

/// A recess mouth drawn across a seam between two coplanar wall faces becomes
/// one face: the seam inside the shape is dissolved into the wall region, the
/// wall keeps its seam vertices on its boundary, and pushing the mouth into a
/// recess and filling it again keeps the opening rim coherent and the solid
/// closed.
void recessMouthAcrossASeamAddsOneFace()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                            wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}),
          "the plate is built");
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
    check(document.addEdge({1.0, 0.0, 0.0}, {1.0, 0.0, 2.0}),
          "a vertical seam splits the front wall");
    check(document.mesh().faceCount() == 7, "the wall seam adds a face");

    const wb::Vec3 corners[4] = {{0.5, 0.0, 0.5}, {1.5, 0.0, 0.5}, {1.5, 0.0, 1.5},
                                 {0.5, 0.0, 1.5}};
    check(document.addFace({corners[0], corners[1], corners[2], corners[3]}),
          "the recess mouth across the seam is drawn");
    int mouth = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).y > -0.9) continue;
        if (document.mesh().faceLoop(face).size() != 4 || document.mesh().faceHasHoles(face))
            continue;
        if (glm::distance(document.mesh().faceCenter(face), wb::Vec3(1.0, 0.0, 1.0)) < 1e-6)
            mouth = face;
    }
    check(mouth >= 0, "the mouth is one four-cornered face, not one per wall piece");
    check(document.mesh().faceCount() == 7,
          "the seam inside the mouth is dissolved and the mouth replaces it, got " +
              std::to_string(document.mesh().faceCount()) + " faces");
    check(near(area(document), 24.0, 1e-6),
          "the box still covers its surface once, got " + std::to_string(area(document)));
    checkValid(document, "after drawing a recess mouth across a seam");

    if (mouth >= 0) {
        check(document.extrudeFace(mouth, -0.5) >= 0, "the mouth pushes in as a recess");
        int freeHalfEdges = 0;
        for (const wb::HalfEdge& edge : document.mesh().halfEdges())
            if (edge.twin < 0) ++freeHalfEdges;
        check(freeHalfEdges == 0, "the recess stays closed, got " +
                                      std::to_string(freeHalfEdges) + " free half-edges");
        checkValid(document, "after pushing the seam mouth into a recess");

        const std::size_t before = static_cast<std::size_t>(document.mesh().faceCount());
        check(document.addFace({corners[0], corners[1], corners[2], corners[3]}),
              "the mouth is filled again");
        check(static_cast<std::size_t>(document.mesh().faceCount()) == before + 1,
              "filling the opening adds one face, got " +
                  std::to_string(document.mesh().faceCount() - before));
        freeHalfEdges = 0;
        for (const wb::HalfEdge& edge : document.mesh().halfEdges())
            if (edge.twin < 0) ++freeHalfEdges;
        check(freeHalfEdges == 0, "the filled box is closed, got " +
                                      std::to_string(freeHalfEdges) + " free half-edges");
        checkValid(document, "after filling the recess mouth across the seam");
    }
}

/// Optional stock snapping rounds dragged and typed line and board lengths up
/// to the next standard lumber or sheet length. Short lengths stay as they are.
void stockLengthsSnapToStandardSizes()
{
    wb::Document document;
    wb::BoardTool board(document);
    board.setStockLengthSnap(true);
    check(board.previewLength(1.0) && near(board.length(), 1.2),
          "a typed 1.0 m board length snaps up to the 1.2 m stock");
    check(board.previewLength(0.2) && near(board.length(), 0.2),
          "a short board length below 300 mm stays as typed");
    board.setStockLengthSnap(false);
    check(board.previewLength(1.0) && near(board.length(), 1.0),
          "with stock snapping off the board keeps its typed length");

    Camera camera = testCamera();
    wb::Document lineDocument;
    wb::LineTool line(lineDocument);
    line.setStockLengthSnap(true);
    line.activate();
    line.click(queryAt(camera, lineDocument, wb::Vec3(0.0, 0.0, 0.0), 4.0));
    line.hover(queryAt(camera, lineDocument, wb::Vec3(1.0, 0.0, 0.0), 4.0));
    check(line.applyLength(1.0), "the line tool accepts a typed length");
    check(!lineDocument.looseEdges().empty(),
          "the snapped line is committed as a loose edge");
    if (!lineDocument.looseEdges().empty()) {
        const wb::Segment& segment = lineDocument.looseEdges().front();
        check(near(glm::length(segment.b - segment.a), 1.2, 1e-9),
              "a typed 1.0 m line snaps up to the 1.2 m stock");
    }
}

/// Two segments eyedropped to the same length come out exactly equal. A picked
/// endpoint that inference left free lands on a whole millimetre of the
/// project's drawing unit, so a run of equal walls does not drift by a hair per
/// segment; a point snapped to real geometry is never moved, and a typed length
/// is never rounded either.
void eyeballedLengthsLandOnWholeMillimetres()
{
    // Lines drawn on open ground are loose edges, not mesh geometry, so their
    // lengths are read where they live.
    const auto segmentLengths = [](const wb::Document& document) {
        std::vector<double> lengths;
        for (const wb::Segment& segment : document.looseEdges())
            lengths.push_back(glm::length(segment.b - segment.a));
        return lengths;
    };

    wb::Document document;
    Camera camera = testCamera();
    const auto commitLine = [&](bool rounds, const wb::Vec3& from, const wb::Vec3& to) {
        wb::LineTool line(document);
        line.setLengthRounding(rounds);
        line.activate();
        line.click(queryAt(camera, document, from, 4.0));
        line.click(queryAt(camera, document, to, 4.0));
    };

    // Off, which is how the tool starts: the endpoint stays exactly where the
    // cursor put it, so drawing by feel is unchanged.
    commitLine(false, wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.03097, 0.0, 0.0));
    const std::vector<double> untrimmed = segmentLengths(document);
    check(untrimmed.size() == 1 && near(untrimmed.front(), 0.03097, 1e-6),
          "with rounding off the picked length is left as drawn, got " +
              std::to_string(untrimmed.empty() ? 0.0 : untrimmed.front()));

    // On: two segments eyedropped to the same length come out identical.
    commitLine(true, wb::Vec3(0.2, 0.0, 0.0), wb::Vec3(0.23122, 0.0, 0.0));
    commitLine(true, wb::Vec3(0.4, 0.0, 0.0), wb::Vec3(0.43097, 0.0, 0.0));
    int atThirtyOne = 0;
    for (double length : segmentLengths(document))
        if (near(length, 0.031, 1e-9)) ++atThirtyOne;
    check(atThirtyOne == 2, "both eyeballed segments are exactly 31 mm, got " +
                                std::to_string(atThirtyOne));
    checkValid(document, "after three drawn segments");

    // A line drawn to a point the user placed keeps the point's exact position:
    // rounding may never move geometry that is already there.
    wb::Document placed;
    check(placed.addPoint(wb::Vec3(1.031234, 0.0, 0.0)) >= 0, "the point is placed");
    wb::LineTool toPoint(placed);
    toPoint.setLengthRounding(true);
    toPoint.activate();
    toPoint.click(queryAt(camera, placed, wb::Vec3(0.0, 0.0, 0.0), 4.0));
    toPoint.click(queryAt(camera, placed, wb::Vec3(1.031234, 0.0, 0.0), 6.0));

    const std::vector<double> snapped = segmentLengths(placed);
    check(snapped.size() == 1 && near(snapped.front(), 1.031234, 1e-9),
          "a line to a placed point keeps its exact length, got " +
              std::to_string(snapped.empty() ? 0.0 : snapped.front()));
    checkValid(placed, "after a line to a placed point");
}

/// A face wound against the geometry it meets is turned round instead of being
/// refused. The rim of a deleted face hands the new face its edges the other
/// way, so a rectangle drawn into a gap in a hollow pillar was refused while the
/// same figure traced with two lines filled it: the loop the lines close runs
/// the other way round.
void aFaceWoundAgainstItsNeighboursIsTurnedRound()
{
    wb::Document document;
    check(document.addFaceWithHoles({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                                     wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)},
                                    {{{wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(3.0, 1.0, 0.0),
                                       wb::Vec3(3.0, 3.0, 0.0), wb::Vec3(1.0, 3.0, 0.0)}}}),
          "the ring plate is built");
    check(document.extrudeFace(0, 4.0) >= 0, "the hollow pillar is extruded");

    // The inner wall on y = 1: its centre is (2, 1, 2) and it faces into the tube.
    int innerWall = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 normal = document.mesh().faceNormal(face);
        const std::vector<int> loop = document.mesh().faceLoop(face);
        if (loop.empty()) continue;
        wb::Vec3 centre(0.0);
        for (int vertex : loop) centre += document.mesh().vertices()[vertex].position;
        centre /= static_cast<double>(loop.size());
        if (glm::distance(normal, wb::Vec3(0.0, 1.0, 0.0)) < 0.01 &&
            glm::distance(centre, wb::Vec3(2.0, 1.0, 2.0)) < 0.01) {
            innerWall = face;
            break;
        }
    }
    check(innerWall >= 0, "the inner wall is found");
    check(document.eraseFace(innerWall), "the inner wall is deleted, leaving its rim");
    const std::size_t were = document.mesh().faceCount();

    // Wound the other way from the walls this face meets.
    check(document.addFace({wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(3.0, 1.0, 0.0),
                            wb::Vec3(3.0, 1.0, 4.0), wb::Vec3(1.0, 1.0, 4.0)}),
          "the gap is filled whatever the winding");
    check(static_cast<std::size_t>(document.mesh().faceCount()) == were + 1,
          "the gap becomes one face, got " +
              std::to_string(document.mesh().faceCount()) + " faces");
    checkValid(document, "after filling a rim that asked for the other winding");
}

/// A groove drawn after the face already has an opening. The face is a ring by
/// then, and the path split used to refuse every face with an opening, so the
/// second groove stayed as loose lines: "sometimes the face is not created".
void secondGrooveOnAFaceWithAnOpeningCloses()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    check(document.extrudeFace(0, 1.0) >= 0, "the box is built");
    const double before = area(document);

    // First groove: inside the top, which leaves a ring around the opening.
    check(document.addEdge({0.1, 0.1, 1.0}, {0.3, 0.1, 1.0}), "groove one, side 1");
    check(document.addEdge({0.3, 0.1, 1.0}, {0.3, 0.3, 1.0}), "groove one, side 2");
    check(document.addEdge({0.3, 0.3, 1.0}, {0.1, 0.3, 1.0}), "groove one, side 3");
    check(document.addEdge({0.1, 0.3, 1.0}, {0.1, 0.1, 1.0}), "groove one closes");
    check(document.looseEdges().empty(), "the first groove is real geometry");
    bool ring = false;
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        ring = ring || document.mesh().faceHasHoles(face);
    check(ring, "the top face is a ring now");

    // Second groove, hanging off the top's outer boundary.
    check(document.addEdge({0.6, 0.0, 1.0}, {0.6, 0.3, 1.0}), "groove two, side 1");
    check(document.addEdge({0.6, 0.3, 1.0}, {0.9, 0.3, 1.0}), "groove two, side 2");
    check(document.addEdge({0.9, 0.3, 1.0}, {0.9, 0.0, 1.0}), "groove two, side 3");

    check(document.looseEdges().empty(),
          "the second groove is real geometry, got " +
              std::to_string(document.looseEdges().size()) + " loose edges");
    check(near(area(document), before, 1e-6),
          "the top is still covered once, got " + std::to_string(area(document)));
    checkValid(document, "after a groove on a face that already had an opening");
}

/// A rectangle drawn on a face follows that face's own edges, not the world
/// axes: on a rotated or tilted part the two are different, and a world-aligned
/// rectangle ignored the geometry it was drawn in.
void rectangleFollowsTheFaceItIsDrawnOn()
{
    wb::Document document;
    // A square rotated 45 degrees in the ground plane.
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 1.0, 0.0),
                            wb::Vec3(0.0, 2.0, 0.0), wb::Vec3(-1.0, 1.0, 0.0)}),
          "the rotated face is built");
    Camera camera = testCamera();

    wb::RectangleTool tool(document);
    tool.activate();
    tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
    check(tool.hasCorner(), "the first corner is placed on the rotated face");
    tool.hover(queryAt(camera, document, wb::Vec3(0.2, 0.4, 0.0)));
    check(tool.previewLines().size() == 8, "the preview is a rectangle outline");

    // Each preview edge has to run along one of the face's own edge
    // directions, (1,1,0) or (-1,1,0).
    bool alongFace = true;
    for (std::size_t i = 0; i + 1 < tool.previewLines().size(); i += 2) {
        const wb::Vec3 direction = tool.previewLines()[i + 1] - tool.previewLines()[i];
        const double length = glm::length(direction);
        if (length <= 1e-9) continue;
        const double crossFirst =
            glm::length(glm::cross(direction, wb::Vec3(1.0, 1.0, 0.0))) / (length * 1.41421356);
        const double crossSecond =
            glm::length(glm::cross(direction, wb::Vec3(-1.0, 1.0, 0.0))) / (length * 1.41421356);
        if (crossFirst > 1e-6 && crossSecond > 1e-6) alongFace = false;
    }
    check(alongFace, "the rectangle runs along the face's edges");
}

/// A groove that spans a seam between two coplanar faces. The closing loop used
/// to be added as a separate coplanar face whenever it was not strictly inside
/// one face, which covered the seam region twice: the drawn area grew while the
/// model looked unchanged. It now takes the same construction as a drawn shape.
void closedLoopAcrossASeamCoversThePlaneOnce()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    check(document.extrudeFace(0, 1.0) >= 0, "the box is built");
    const double before = area(document);

    // Divide the top into two coplanar faces, then draw a groove straddling the
    // seam: no single face strictly contains the loop.
    check(document.addEdge(wb::Vec3(0.5, 0.0, 1.0), wb::Vec3(0.5, 1.0, 1.0)),
          "the top is divided");
    check(document.addEdge(wb::Vec3(0.4, 0.3, 1.0), wb::Vec3(0.6, 0.3, 1.0)),
          "the first groove side is drawn");
    check(document.addEdge(wb::Vec3(0.6, 0.3, 1.0), wb::Vec3(0.6, 0.7, 1.0)),
          "the second groove side is drawn");
    check(document.addEdge(wb::Vec3(0.6, 0.7, 1.0), wb::Vec3(0.4, 0.7, 1.0)),
          "the third groove side is drawn");
    check(document.addEdge(wb::Vec3(0.4, 0.7, 1.0), wb::Vec3(0.4, 0.3, 1.0)),
          "the fourth side closes the groove");

    check(document.looseEdges().empty(),
          "the closed groove is real geometry, got " +
              std::to_string(document.looseEdges().size()) + " loose edges");
    check(near(area(document), before, 1e-6),
          "the top is still covered once, got " + std::to_string(area(document)));
    check(document.mesh().faceCount() == 7,
          "the seam is dissolved and the groove adds one face, got " +
              std::to_string(document.mesh().faceCount()) + " faces");
    checkValid(document, "after closing a groove across a seam");
}

void closedLinesInsideAFaceSplitIt()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    check(document.extrudeFace(0, 1.0) >= 0, "the box is built");
    const double before = area(document);

    const wb::Vec3 a(0.5, 0.5, 1.0);
    const wb::Vec3 b(1.5, 0.5, 1.0);
    const wb::Vec3 c(1.5, 1.5, 1.0);
    const wb::Vec3 d(0.5, 1.5, 1.0);
    check(document.addEdge(a, b), "the first side is drawn");
    check(document.addEdge(b, c), "the second side is drawn");
    check(document.addEdge(c, d), "the third side is drawn");
    check(document.addEdge(d, a), "the fourth side closes the square");

    check(document.looseEdges().empty(), "the closed square is real geometry, got " +
                                             std::to_string(document.looseEdges().size()) +
                                             " loose edges");
    check(document.mesh().faceCount() == 7,
          "the top becomes a ring plus the inner face, got " +
              std::to_string(document.mesh().faceCount()) + " faces");
    check(near(area(document), before, 1e-6),
          "the plane stays covered once, got " + std::to_string(area(document)));

    int inner = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).z < 0.99) continue;
        if (document.mesh().faceLoop(face).size() != 4) continue;
        bool square = true;
        for (int vertex : document.mesh().faceLoop(face)) {
            const wb::Vec3& point = document.mesh().vertices()[vertex].position;
            if (!near(point.z, 1.0, 1e-6)) square = false;
            if (!((near(point.x, 0.5, 1e-6) || near(point.x, 1.5, 1e-6)) &&
                  (near(point.y, 0.5, 1e-6) || near(point.y, 1.5, 1e-6))))
                square = false;
        }
        if (square) inner = face;
    }
    check(inner >= 0, "the drawn square is a face of its own");
    bool ring = false;
    for (int face = 0; face < document.mesh().faceCount() && !ring; ++face)
        ring = document.mesh().faceHasHoles(face);
    check(ring, "the surrounding top face carries the square as an opening");
    checkValid(document, "after closing a square inside a face");

    // The same on a vertical face: nothing about the fix may depend on which
    // plane the closed loop lies in.
    wb::Document wall;
    check(wall.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                        wb::Vec3(2.0, 0.0, 2.0), wb::Vec3(0.0, 0.0, 2.0)}),
          "the wall is drawn");
    const double wallBefore = area(wall);
    check(wall.addEdge(wb::Vec3(0.5, 0.0, 0.5), wb::Vec3(1.5, 0.0, 0.5)),
          "the first wall line is drawn");
    check(wall.addEdge(wb::Vec3(1.5, 0.0, 0.5), wb::Vec3(1.5, 0.0, 1.5)),
          "the second wall line is drawn");
    check(wall.addEdge(wb::Vec3(1.5, 0.0, 1.5), wb::Vec3(0.5, 0.0, 1.5)),
          "the third wall line is drawn");
    check(wall.addEdge(wb::Vec3(0.5, 0.0, 1.5), wb::Vec3(0.5, 0.0, 0.5)),
          "the fourth wall line closes the square");
    check(wall.looseEdges().empty(), "the wall square is real geometry");
    check(wall.mesh().faceCount() == 2,
          "the wall becomes a ring plus the inner face, got " +
              std::to_string(wall.mesh().faceCount()) + " faces");
    check(near(area(wall), wallBefore, 1e-6), "the wall is still covered once");
    checkValid(wall, "after closing a square inside a vertical face");
}

/// Without Ctrl, a push on a shape drawn on a face cuts a recess into that
/// face: the face becomes a ring and the opening's rim carries the ring on one
/// side and the recess walls on the other. Drawing the opening's own rectangle
/// back has to close the opening itself, because no third face can be welded
/// onto that rim. With Ctrl the push stands a separate volume instead and the
/// face is never cut, which is why the same figure worked there.
void rectangleFillsARecessOpening()
{
    for (int erased = 0; erased < 2; ++erased) {
        const std::string label = erased ? "with the recess cap erased" : "through the recess";
        wb::Document document;
        check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                                wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}),
              "the plate is built");
        check(document.extrudeFace(0, 2.0) >= 0, "the box is built without Ctrl");
        check(document.addFace({wb::Vec3(0.5, 0.0, 0.5), wb::Vec3(1.5, 0.0, 0.5),
                                wb::Vec3(1.5, 0.0, 1.5), wb::Vec3(0.5, 0.0, 1.5)}),
              label + ": the recess outline is drawn on the wall");

        int inner = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).y > -0.9) continue;
            if (glm::distance(document.mesh().faceCenter(face), wb::Vec3(1.0, 0.0, 1.0)) <
                1e-6)
                inner = face;
        }
        check(inner >= 0, label + ": the drawn face is on the wall");
        check(document.extrudeFace(inner, -0.5) >= 0, label + ": the recess is pushed in");
        bool ring = false;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (document.mesh().faceHasHoles(face) &&
                std::abs(document.mesh().faceNormal(face).y) > 0.99)
                ring = true;
        check(ring, label + ": the wall is a ring around the opening");

        if (erased) {
            int cap = -1;
            for (int face = 0; face < document.mesh().faceCount(); ++face)
                if (glm::distance(document.mesh().faceCenter(face), wb::Vec3(1.0, 0.5, 1.0)) <
                    1e-6)
                    cap = face;
            check(cap >= 0 && document.eraseFace(cap), label + ": the recess cap is erased");
        }

        Camera camera = testCamera();
        wb::RectangleTool tool(document);
        tool.activate();
        const std::size_t before = document.mesh().faceCount();
        check(!tool.click(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.5))),
              label + ": the first corner is placed on the opening");
        tool.hover(queryAt(camera, document, wb::Vec3(1.5, 0.0, 1.5)));
        check(tool.click(queryAt(camera, document, wb::Vec3(1.5, 0.0, 1.5))),
              label + ": the rectangle over the opening is committed");
        check(!tool.refused(), label + ": it is not refused");
        check(static_cast<std::size_t>(document.mesh().faceCount()) == before + 1,
              label + ": the opening is closed with one face, got " +
                  std::to_string(document.mesh().faceCount() - before));
        bool covered = false;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (glm::distance(document.mesh().faceCenter(face), wb::Vec3(1.0, 0.0, 1.0)) <
                    1e-6 &&
                std::abs(document.mesh().faceNormal(face).y) > 0.99)
                covered = true;
        check(covered, label + ": the new face fills the opening's place");
        checkValid(document, (label + ": after filling the opening").c_str());
    }
}

/// An opening picks up a corner of its own whenever a line is drawn into its
/// rim, so the shape drawn back over it no longer has the same corner count.
/// The region is still the same, and the rectangle over it still closes it.
void rectangleFillsARecessOpeningWithAnExtraRimVertex()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                            wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}),
          "the plate is built");
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built without Ctrl");
    check(document.addFace({wb::Vec3(0.5, 0.0, 0.5), wb::Vec3(1.5, 0.0, 0.5),
                            wb::Vec3(1.5, 0.0, 1.5), wb::Vec3(0.5, 0.0, 1.5)}),
          "the recess outline is drawn on the wall");

    int inner = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).y > -0.9) continue;
        if (glm::distance(document.mesh().faceCenter(face), wb::Vec3(1.0, 0.0, 1.0)) < 1e-6)
            inner = face;
    }
    check(inner >= 0, "the drawn face is on the wall");
    check(document.extrudeFace(inner, -0.5) >= 0, "the recess is pushed in");

    // A line along the mouth's bottom edge splits it, so the opening has five
    // corners while the rectangle drawn over it still has four.
    check(document.addEdge(wb::Vec3(0.5, 0.0, 0.5), wb::Vec3(1.0, 0.0, 0.5)),
          "a line along the mouth edge splits it");

    const std::size_t before = document.mesh().faceCount();
    check(document.addFace({wb::Vec3(0.5, 0.0, 0.5), wb::Vec3(1.5, 0.0, 0.5),
                            wb::Vec3(1.5, 0.0, 1.5), wb::Vec3(0.5, 0.0, 1.5)}),
          "the rectangle over the five-cornered opening is added");
    check(static_cast<std::size_t>(document.mesh().faceCount()) == before + 1,
          "the opening is closed with one face, got " +
              std::to_string(document.mesh().faceCount() - before));
    bool stillOpen = false;
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        if (document.mesh().faceHasHoles(face) &&
            std::abs(document.mesh().faceNormal(face).y) > 0.99)
            stillOpen = true;
    check(!stillOpen, "the wall is no longer a ring around the opening");
    checkValid(document, "after filling an opening that gained a rim vertex");
}

/// The line tool closes a face that is missing when it traces the rim. Drawing
/// along an edge that is already there adds no segment, but the loop it
/// completes can be a face that is not there; before this it did nothing at all.
void lineTracesAMissingFaceBack()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                            wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}),
          "the plate is built");
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");

    int top = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        if (document.mesh().faceNormal(face).z > 0.9) top = face;
    check(top >= 0 && document.eraseFace(top), "the top is erased");
    check(document.mesh().faceCount() == 5, "the box is open along the top");

    Camera camera = testCamera();
    wb::LineTool line(document);
    line.activate();
    line.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 2.0)));
    check(line.click(queryAt(camera, document, wb::Vec3(2.0, 0.0, 2.0))),
          "tracing one rim edge closes the missing top");
    check(document.mesh().faceCount() == 6,
          "the top is back, got " + std::to_string(document.mesh().faceCount()) + " faces");
    check(document.looseEdges().empty(), "the traced edge did not become a drawn line");
    checkValid(document, "after tracing a missing face back");
}

/// Three faces in a row are erased from the top of a slab. The seams between
/// them go with the faces, but the outer edges stay, because the sides of the
/// slab use them. Drawing the middle face again puts its two seams back, and the
/// two regions beside it are closed loops of existing edges that only waited for
/// that: all three faces come back, not just the one that was drawn.
void drawingTheMiddleFaceBringsBackItsNeighbours()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                            wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
          "the board is drawn");
    check(document.extrudeFace(0, 0.2) >= 0, "the board is pulled into a slab");

    const double firstSeam = 4.0 / 3.0;
    const double secondSeam = 8.0 / 3.0;
    check(document.addEdge({firstSeam, 0.0, 0.2}, {firstSeam, 4.0, 0.2}),
          "the first seam is drawn across the top");
    check(document.addEdge({secondSeam, 0.0, 0.2}, {secondSeam, 4.0, 0.2}),
          "the second seam is drawn across the top");
    check(document.mesh().faceCount() == 8, "the top is three faces");

    // Erase the three strips of the top, leaving the slab's top border edges.
    int erased = 0;
    for (int face = document.mesh().faceCount() - 1; face >= 0; --face) {
        if (std::abs(document.mesh().faceCenter(face).z - 0.2) > 1e-6) continue;
        if (document.eraseFace(face)) ++erased;
    }
    check(erased == 3, "the three strips of the top are erased");
    check(document.mesh().faceCount() == 5, "the slab is open along the top");

    check(document.addFace({wb::Vec3(firstSeam, 0.0, 0.2), wb::Vec3(secondSeam, 0.0, 0.2),
                            wb::Vec3(secondSeam, 4.0, 0.2), wb::Vec3(firstSeam, 4.0, 0.2)}),
          "the middle face is drawn again");
    check(document.mesh().faceCount() == 8,
          "the two faces beside it come back with it, got " +
              std::to_string(document.mesh().faceCount()));

    const double centres[] = {firstSeam / 2.0, 2.0, (secondSeam + 4.0) / 2.0};
    for (const double x : centres) {
        bool found = false;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (glm::distance(document.mesh().faceCenter(face), wb::Vec3(x, 2.0, 0.2)) < 1e-6)
                found = true;
        check(found, "the strip at x = " + std::to_string(x) + " has a face");
    }
    checkValid(document, "after the middle face");
}

}  // namespace

void runDrawToolTests()
{
    rectangleWithTypedSize();
    rectangleByClicks();
    inferenceHits();
    directionInference();
    axisGuidesAndLock();
    lineSplitsFace();
    triangleClosesIntoFace();
    rectangleFillsATiltedOpening();
    rectangleClosesAFoldedRim();
    edgeSnapAlignsWithVertexBelow();
    circleOnAFaceIsItsOwnFace();
    circleAndPolygon();
    curvesStayVisibleWhenDrawn();
    linesBetweenFacesCloseTheLoop();
    connectingLinesJoinABraceAsASolid();
    lineThroughACircleStaysAndSplitsIt();
    linesAcrossACircleCutBothWays();
    typedLengthDrawsLooseEdge();
    typedValuesPreviewFirst();
    circleOffsetAndEnclosingCircle();
    lineSplitsTheTopOfABox();
    shapeOverASolidEdgeKeepsTheOverhang();
    lineShiftLocksDirection();
    lineReferenceLinesShowThePerpendicular();
    lineAlongAnEdgeDoesNotDuplicateIt();
    lineSpansSeamsToTheFarEdge();
    lineAcrossAStackedSeamReachesTheTopEdge();
    lineIgnoresAHiddenSeamOnTheFarWall();
    linesCutEveryStackedWallBand();
    rectangleFillsAnOpening();
    circleSideCountCanBeSet();
    coplanarOverlapAndSpanningLine();
    arcAndEditableLabels();
    shapesDrawOnFaces();
    crossingShapeSplitsTheFace();
    typedSizeResizesTheLastShape();
    lineSnapsToAStandalonePoint();
    typedArcBulge();
    theArcPassesThroughItsBulgePoint();
    lineIntersectionLandsOnTheCrossing();
    sideFaceLinesCloseTheRectangle();
    rectangleAxisFollowsTheHoveredLine();
    rectangleAxisFollowsTheHoveredVertex();
    rectangleMovesToTheSurfaceUnderTheCursor();
    rectangleKeepsSnappingToItsOwnFace();
    rectangleTakesThePointUnderTheCursor();
    rectangleFillsTheFacesOfACShapedRecess();
    rectangleFromASharedCornerStaysOnTheFace();
    rectangleStartedFromAHoveredFaceStaysOnIt();
    typedRectangleMakesABox();
    addFaceReportsOnlyWhatItAdds();
    rectangleRecoversFromARefusedClick();
    typedBoxRefusalClearsWhenAFlatRectangleReplacesIt();
    rectangleBesideARecessMouthAddsAFace();
    adjacentRectanglesOnAWallEachAddOneFace();
    recessMouthAcrossASeamAddsOneFace();
    stockLengthsSnapToStandardSizes();
    eyeballedLengthsLandOnWholeMillimetres();
    aFaceWoundAgainstItsNeighboursIsTurnedRound();
    secondGrooveOnAFaceWithAnOpeningCloses();
    rectangleFollowsTheFaceItIsDrawnOn();
    closedLoopAcrossASeamCoversThePlaneOnce();
    closedLinesInsideAFaceSplitIt();
    rectangleFillsARecessOpening();
    rectangleFillsARecessOpeningWithAnExtraRimVertex();
    lineTracesAMissingFaceBack();
    drawingTheMiddleFaceBringsBackItsNeighbours();
}
