// Drawing-tool tests. No Qt, no GL, no window: the tools are state machines
// over the document, and inference is a pure function of camera + mesh + cursor.
//
// What is checked, in the order the milestone's acceptance criteria need:
//   * a rectangle drawn with typed dimensions becomes one face with an up normal;
//   * a rectangle drawn by clicking corners does the same;
//   * endpoints, midpoints and on-edge points are inferred under the cursor;
//   * the line tool locks onto a world axis from its anchor;
//   * a line drawn across a face cuts it in two, sharing the new edge;
//   * a typed length commits a segment that is not on any face (a loose edge).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <sstream>
#include <string>
#include <vector>

#include "infer/infer.h"
#include "io/document_io.h"
#include "kernel/triangulate.h"
#include "model/document.h"
#include "model/document_render.h"
#include "model/camera.h"
#include "tools/tools.h"
#include "units/units.h"

namespace {

int g_failures = 0;

void checkFailed(const std::string& what, const char* file, int line)
{
    std::printf("tools_test: FAIL - %s (%s:%d)\n", what.c_str(), file, line);
    ++g_failures;
}
#define check(condition, what) do { if (!(condition)) checkFailed((what), __FILE__, __LINE__); } while (0)

bool near(double a, double b, double epsilon = 1e-9) { return std::abs(a - b) <= epsilon; }

bool pointInPolygon2D(const std::vector<glm::dvec2>& polygon, const glm::dvec2& point)
{
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const glm::dvec2& a = polygon[i];
        const glm::dvec2& b = polygon[j];
        if (((a.y > point.y) != (b.y > point.y)) &&
            point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

// Samples the joint plane x = planeX inside the board's end rectangle and
// checks that the two solids cover every sample point exactly once: no gap
// and no overlap across the fitted seam.
void checkFittedJointSeam(const wb::Document& document, int targetFace, int movingFace,
                          double planeX, double y0, double y1, double z0, double z1,
                          const std::string& what)
{
    const std::vector<int> targetFaces = wb::closedSolidFacesAt(document.mesh(), targetFace);
    const std::vector<int> movingFaces = wb::closedSolidFacesAt(document.mesh(), movingFace);
    const auto loopsOnPlane = [&](const std::vector<int>& faces) {
        std::vector<std::vector<glm::dvec2>> loops;
        for (int face : faces) {
            if (document.mesh().faceNormal(face).x < 0.999) continue;
            const std::vector<int> loop = document.mesh().faceLoop(face);
            if (loop.empty()) continue;
            bool onPlane = true;
            std::vector<glm::dvec2> polygon;
            for (int vertex : loop) {
                const wb::Vec3& point = document.mesh().vertices()[vertex].position;
                if (std::abs(point.x - planeX) > 1e-7) {
                    onPlane = false;
                    break;
                }
                polygon.emplace_back(point.z, point.y);
            }
            if (onPlane) loops.push_back(std::move(polygon));
        }
        return loops;
    };
    const auto targetLoops = loopsOnPlane(targetFaces);
    const auto movingLoops = loopsOnPlane(movingFaces);
    check(!targetLoops.empty() && !movingLoops.empty(),
          "both solids have faces on the fitted joint plane " + what);
    int gaps = 0;
    int overlaps = 0;
    const int columns = 240;
    const int rows = 48;
    for (int column = 0; column < columns; ++column) {
        const double z = z0 + (column + 0.37) * (z1 - z0) / columns;
        for (int row = 0; row < rows; ++row) {
            const double y = y0 + (row + 0.41) * (y1 - y0) / rows;
            const glm::dvec2 point(z, y);
            int cover = 0;
            for (const auto& polygon : targetLoops)
                if (pointInPolygon2D(polygon, point)) ++cover;
            for (const auto& polygon : movingLoops)
                if (pointInPolygon2D(polygon, point)) ++cover;
            if (cover == 0)
                ++gaps;
            else if (cover > 1)
                ++overlaps;
        }
    }
    check(gaps == 0 && overlaps == 0,
          "the snapped pair covers the joint face with no gap and no overlap " + what);
}

void checkValid(const wb::Document& document, const std::string& when)
{
    std::string error;
    if (!document.mesh().validate(&error))
        check(false, std::string("mesh is invalid ") + when + ": " + error);
}

double area(const wb::Document& document)
{
    const wb::RenderMesh render = wb::triangulate(document.mesh());
    const auto& p = render.trianglePositions;
    double total = 0.0;
    for (std::size_t i = 0; i + 8 < p.size(); i += 9) {
        const wb::Vec3 a(p[i + 0], p[i + 1], p[i + 2]);
        const wb::Vec3 b(p[i + 3], p[i + 4], p[i + 5]);
        const wb::Vec3 c(p[i + 6], p[i + 7], p[i + 8]);
        total += 0.5 * glm::length(glm::cross(b - a, c - a));
    }
    return total;
}

/// Signed volume of a closed model, from its outward-wound triangles.
double volume(const wb::Document& document)
{
    const wb::RenderMesh render = wb::triangulate(document.mesh());
    const auto& p = render.trianglePositions;
    double total = 0.0;
    for (std::size_t i = 0; i + 8 < p.size(); i += 9) {
        const wb::Vec3 a(p[i + 0], p[i + 1], p[i + 2]);
        const wb::Vec3 b(p[i + 3], p[i + 4], p[i + 5]);
        const wb::Vec3 c(p[i + 6], p[i + 7], p[i + 8]);
        total += glm::dot(a, glm::cross(b, c)) / 6.0;
    }
    return total;
}

/// A camera framed for the metre-scale geometry these tests draw. The app now
/// opens at a millimetre-scale view, which would leave 3-4 m shapes (and their
/// far corners) behind the camera, so each test states its own framing.
Camera testCamera()
{
    Camera camera;
    camera.setViewport(800, 600);
    camera.setDistance(20.0);
    return camera;
}

/// A cursor query aimed at a world point, the way the viewport builds it.
wb::InferQuery queryAt(const Camera& camera, const wb::Document& document, const wb::Vec3& world,
                       double tolerance = 4.0)
{
    wb::InferQuery query;
    query.mesh = &document.mesh();
    query.segments = &document.looseEdges();
    query.guides = &document.guides();
    query.points = &document.points();
    query.camera = &camera;
    query.tolerancePixels = tolerance;

    glm::dvec2 screen{0.0};
    const bool visible = camera.project(world, screen);
    check(visible, "world point projects in front of the camera");
    query.screen = screen;
    return query;
}

/// The same query aimed at a screen point, the way a mouse move builds it, so a
/// test can aim a few pixels off a projected point.
wb::InferQuery queryAtScreen(const Camera& camera, const wb::Document& document,
                             const glm::dvec2& screen, double tolerance = 10.0)
{
    wb::InferQuery query;
    query.mesh = &document.mesh();
    query.segments = &document.looseEdges();
    query.guides = &document.guides();
    query.points = &document.points();
    query.camera = &camera;
    query.tolerancePixels = tolerance;
    query.screen = screen;
    return query;
}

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

void facePickingIncludesItsBoundary()
{
    Camera camera = testCamera();
    wb::Mesh mesh;
    check(mesh.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                              wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}) >= 0,
          "the boundary-pick test face is built");

    glm::dvec2 screen;
    check(camera.project(wb::Vec3(0.0, 0.0, 0.0), screen),
          "the boundary vertex projects in front of the camera");
    check(wb::pickFace(mesh, camera, screen) == 0,
          "a cursor on a face corner still finds the face for zoom anchoring");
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

/// A pull the kernel refuses keeps the gesture. It used to drop the face and go
/// back to "click a face", so a pull that was too deep made the user start the
/// whole thing again from zero.
void aRefusedPullKeepsTheDrag()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");

    wb::PushPullTool tool(document);
    tool.activate();
    const wb::InferQuery top = queryAt(camera, document, wb::Vec3(1.0, 1.0, 2.0));
    tool.hover(top);
    check(tool.hoveredFace() >= 0, "the top of the box is picked");
    check(!tool.click(top), "the first click selects the top");
    check(tool.hasFace(), "the top is armed for pulling");

    const std::uint64_t revision = document.revision();
    check(!tool.applyDistance(-2.0), "a push through the box is refused");
    check(tool.hasFace(), "the refused pull keeps its face");
    check(tool.refusal() != wb::PushPullRefusal::None, "the refusal is recorded for the status line");
    check(std::string(tool.prompt(wb::Unit::Meter).text).find("fold") != std::string::npos,
          "the status line says why, got: " + std::string(tool.prompt(wb::Unit::Meter).text));
    check(document.revision() == revision, "a refused pull changes nothing");
    checkValid(document, "after a refused pull");

    // The same drag can be finished at a distance that fits, with no re-click.
    check(tool.applyDistance(0.5), "the kept pull commits at a distance that fits");
    check(!tool.hasFace(), "the tool resets after committing");
    check(tool.refusal() == wb::PushPullRefusal::None, "the refusal is cleared by a commit");
    checkValid(document, "after finishing the kept pull");
}

void pushPullExtrudesFace()
{
    wb::Document document;
    Camera camera = testCamera();

    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)});

    wb::PushPullTool tool(document);
    tool.activate();

    // Hovering the middle of the face highlights it; the click selects it.
    check(tool.highlightFace() == -1, "nothing is highlighted before hovering");
    tool.hover(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
    check(tool.hoveredFace() == 0, "the face under the cursor is picked, got " +
                                       std::to_string(tool.hoveredFace()));
    check(!tool.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the first click only selects");
    check(tool.hasFace(), "a face is selected for pulling");

    // A camera zoom refreshes the hover query at the same cursor position, but
    // must not change the distance established by the cursor.
    wb::InferQuery pullQuery = queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0));
    pullQuery.screen.y -= 20.0;
    tool.hover(pullQuery);
    const double beforeZoom = tool.offset();
    camera.zoom(1.0, pullQuery.screen);
    tool.hover(pullQuery);
    check(near(tool.offset(), beforeZoom, 1e-12),
          "zooming without cursor movement does not change push/pull distance");

    check(tool.applyDistance(2.0), "a typed distance extrudes the face");
    check(!tool.hasFace(), "the tool resets after committing");

    const wb::Mesh& mesh = document.mesh();
    check(mesh.faceCount() == 6, "a rectangle becomes a closed box, got " +
                                     std::to_string(mesh.faceCount()));
    check(mesh.vertexCount() == 8, "eight corners, got " + std::to_string(mesh.vertexCount()));
    check(mesh.edgeCount() == 12, "twelve edges, got " + std::to_string(mesh.edgeCount()));
    checkValid(document, "after push/pull");

    double highest = -1e9;
    int top = -1;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        const double z = mesh.faceCenter(face).z;
        if (z > highest) {
            highest = z;
            top = face;
        }
    }
    check(near(highest, 2.0), "the face ended up 2 m above the ground, at " +
                                 std::to_string(highest));
    check(top >= 0 && mesh.faces()[top].normal.z > 0.99, "the moved face keeps its normal");
    check(near(area(document), 2.0 * 12.0 + 2.0 * (4.0 + 3.0) * 2.0, 1e-6),
          "surface area is both caps plus the walls, got " +
              std::to_string(area(document)));

    // The base must still be there: a pulled rectangle is a solid, not a shell.
    int base = -1;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (mesh.faceNormal(face).z < -0.99) base = face;
    }
    check(base >= 0, "the bottom face exists and faces down");

    // The reported bug: the second push did nothing. The top face is now
    // stitched to its walls, so it moves instead of extruding again.
    wb::PushPullTool again(document);
    again.activate();
    const wb::Vec3 topCentre(2.0, 1.5, 2.0);
    again.hover(queryAt(camera, document, topCentre));
    check(again.hoveredFace() == top, "the top face is picked for a second push, got " +
                                          std::to_string(again.hoveredFace()));
    check(!again.click(queryAt(camera, document, topCentre)), "the second click selects it");
    check(again.applyDistance(1.0), "the same face can be pushed again");
    check(document.mesh().faceCount() == 6, "the second push adds no geometry, got " +
                                                std::to_string(document.mesh().faceCount()));

    highest = -1e9;
    for (int face = 0; face < mesh.faceCount(); ++face)
        highest = std::max(highest, mesh.faceCenter(face).z);
    check(near(highest, 3.0), "the box is now 3 m tall, got " + std::to_string(highest));
    checkValid(document, "after the second push");

    // The reported follow-up: the side faces did not move. The y = 0 wall is
    // part of the surface, so pushing it slides it and stretches its neighbours.
    wb::PushPullTool wallTool(document);
    wallTool.activate();
    const wb::Vec3 wallCentre(2.0, 0.0, 1.5);
    wallTool.hover(queryAt(camera, document, wallCentre));
    check(wallTool.hoveredFace() >= 0, "a side face is picked, got " +
                                           std::to_string(wallTool.hoveredFace()));
    check(!wallTool.click(queryAt(camera, document, wallCentre)), "the click selects the wall");
    check(wallTool.applyDistance(1.0), "the side face moves when pushed");
    check(mesh.faceCount() == 6, "pushing a wall adds no faces, got " +
                                     std::to_string(mesh.faceCount()));

    double lowestY = 1e9;
    for (const wb::Vertex& vertex : mesh.vertices()) lowestY = std::min(lowestY, vertex.position.y);
    check(near(lowestY, -1.0, 1e-9), "the wall slid 1 m outward, lowest y " +
                                         std::to_string(lowestY));
    checkValid(document, "after pushing a side face");

    // Clicking empty space selects nothing, and changes nothing.
    const std::uint64_t revision = document.revision();
    wb::PushPullTool idle(document);
    idle.activate();
    check(!idle.click(queryAt(camera, document, wb::Vec3(50.0, 50.0, 0.0))),
          "clicking empty space does nothing");
    check(!idle.hasFace(), "no face is selected");
    check(document.revision() == revision, "nothing was modified");
}

void pushPullKeepsTrackingTheCursorAfterAZoom()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)});

    wb::PushPullTool tool(document);
    tool.activate();
    const wb::InferQuery click = queryAt(camera, document, wb::Vec3(2.0, 1.5, 0.0));
    tool.hover(click);
    check(!tool.click(click), "the first click selects the face");
    check(tool.hasFace(), "a face is active for pulling");

    wb::InferQuery pull = click;
    pull.screen.y -= 20.0;
    tool.hover(pull);
    const double setByDrag = tool.offset();
    check(setByDrag > 1e-3,
          "twenty pixels of drag pull the face, at " + std::to_string(setByDrag));

    // The wheel moves the camera without moving the cursor: the distance the
    // user chose stays exactly where it was.
    camera.zoom(2.0, pull.screen);
    tool.hover(pull);
    check(near(tool.offset(), setByDrag, 1e-12),
          "zooming without cursor movement keeps the pull, at " + std::to_string(tool.offset()));

    // One more pixel the way the drag was going has to continue the gesture. The
    // distance used to be re-derived from the click pixel at the new scale, which
    // dropped the pull by the square of the zoom and left the preview off the
    // cursor, so this is the frame that made a pull impossible to aim after the
    // view had been moved.
    pull.screen.y -= 1.0;
    tool.hover(pull);
    check(tool.offset() > setByDrag,
          "a pixel after the zoom still pulls outward, at " + std::to_string(tool.offset()) +
              " against " + std::to_string(setByDrag));
    check(tool.offset() < setByDrag * 1.25,
          "one pixel after a zoom does not jump the pull, at " +
              std::to_string(tool.offset()) + " against " + std::to_string(setByDrag));

    check(tool.applyDistance(tool.offset()), "the continued pull commits");
    checkValid(document, "after pulling on a moved camera");
}

void pushPullWorksAtCloseZoom()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});

    // The viewport can sit a few millimetres from a face. Measuring the pull
    // with a full-unit normal used to project its far end behind the eye, so
    // the offset silently stayed at zero and the face never moved.
    Camera camera = testCamera();
    camera.setTarget(wb::Vec3(0.5, 0.5, 0.0));
    camera.setDistance(0.008);

    wb::PushPullTool tool(document);
    tool.activate();

    wb::InferQuery query = queryAt(camera, document, wb::Vec3(0.5, 0.5, 0.0));
    tool.hover(query);
    check(tool.hoveredFace() == 0, "a face is picked from a close-up camera");
    check(!tool.click(query), "the close-up click only selects the face");
    check(tool.hasFace(), "the face is armed for pulling");

    query.screen.y -= 20.0;
    tool.hover(query);
    const double offset = tool.offset();
    check(std::isfinite(offset) && offset > 1e-5,
          "moving the cursor at close zoom produces a real pull distance, got " +
              std::to_string(offset));

    check(tool.applyDistance(offset), "the close-up pull commits");
    wb::Vec3 minimum;
    wb::Vec3 maximum;
    document.bounds(minimum, maximum);
    check(maximum.z > 1e-5, "the close-up pull raises the face, highest z " +
                                std::to_string(maximum.z));
    checkValid(document, "after a close-up push/pull");

    // Selecting near a corner must not jump the pull by the distance to the
    // face centroid. The measurement starts where the click landed.
    wb::Document cornerDocument;
    cornerDocument.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                            wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    Camera cornerCamera = testCamera();
    cornerCamera.setTarget(wb::Vec3(0.0, 0.0, 0.0));
    cornerCamera.setDistance(0.008);

    wb::PushPullTool cornerTool(cornerDocument);
    cornerTool.activate();
    wb::InferQuery cornerQuery =
        queryAt(cornerCamera, cornerDocument, wb::Vec3(0.0005, 0.0005, 0.0));
    cornerTool.hover(cornerQuery);
    check(cornerTool.hoveredFace() == 0, "a corner click picks the face");
    check(!cornerTool.click(cornerQuery), "the corner click only selects");
    check(near(cornerTool.offset(), 0.0), "selecting a face starts with no pull");

    cornerQuery.screen.y -= 20.0;
    cornerTool.hover(cornerQuery);
    const double cornerOffset = cornerTool.offset();
    check(std::isfinite(cornerOffset) && std::abs(cornerOffset) < 1e-3,
          "a corner drag tracks locally instead of jumping by the face radius, got " +
              std::to_string(cornerOffset));
}

void eraserRemovesGeometry()
{
    wb::Document document;
    Camera camera = testCamera();

    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)});

    wb::EraserTool eraser(document);
    eraser.activate();

    eraser.hover(queryAt(camera, document, wb::Vec3(2.0, 1.5, 0.0)));
    check(eraser.highlightFace() == 0, "the face under the cursor is highlighted");
    check(eraser.click(queryAt(camera, document, wb::Vec3(2.0, 1.5, 0.0))),
          "clicking erases the face");
    check(document.mesh().faceCount() == 0, "the face is gone");
    // The eraser takes the surface and the border it had to itself, so no
    // outline of the erased face is left behind as drawn lines.
    check(document.looseEdges().empty(), "its border is gone with it, got " +
                                             std::to_string(document.looseEdges().size()) +
                                             " lines left");

    check(document.undo(), "the erase is undoable");
    check(document.mesh().faceCount() == 1 && document.looseEdges().empty(),
          "undo brings the face back");

    // A line drawn in empty space can be erased too.
    document.addEdge(wb::Vec3(9.0, 0.0, 0.0), wb::Vec3(11.0, 0.0, 0.0));
    check(document.looseEdges().size() == 1, "a loose edge exists");

    eraser.activate();
    eraser.hover(queryAt(camera, document, wb::Vec3(10.0, 0.0, 0.0)));
    check(eraser.click(queryAt(camera, document, wb::Vec3(10.0, 0.0, 0.0))),
          "clicking a drawn line erases it");
    check(document.looseEdges().empty(), "the loose edge is gone");
    check(document.undo(), "the edge erase is undoable");
    check(document.looseEdges().size() == 1, "undo brings the line back");

    // Clicking empty space erases nothing.
    const std::uint64_t revision = document.revision();
    eraser.activate();
    check(!eraser.click(queryAt(camera, document, wb::Vec3(-30.0, -30.0, 0.0))),
          "clicking empty space does nothing");
    check(document.revision() == revision, "and changes nothing");
}

/// A tape-measure guide is drawn as an infinite line, so it must be selectable
/// along that whole line, not only between the two measured points.
void guideIsSelectableAlongItsWholeLine()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addGuide(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0));

    // Well past the measured end; only the drawn extension reaches here.
    const wb::InferQuery query = queryAt(camera, document, wb::Vec3(5.0, 0.0, 0.0), 8.0);
    wb::SelectTool select(document);
    select.activate();
    select.hover(query);
    check(select.hoveredKind() == wb::SelectionKind::Guide,
          "the extension of a guide is selectable too");
    check(select.hoveredGuide() == 0, "the guide itself is what was picked");

    wb::EraserTool eraser(document);
    eraser.activate();
    eraser.hover(query);
    check(eraser.hoveredGuide() == 0, "the eraser also reaches the drawn extension");
}

/// A drag with the eraser marks everything it crosses and removes it on
/// release as one undo step.
void eraserDragMarksAndDeletesItsWholePath()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addEdge(wb::Vec3(9.0, 0.0, 0.0), wb::Vec3(11.0, 0.0, 0.0));
    document.addEdge(wb::Vec3(9.0, 2.0, 0.0), wb::Vec3(11.0, 2.0, 0.0));

    wb::EraserTool eraser(document);
    eraser.activate();
    eraser.beginStroke(queryAt(camera, document, wb::Vec3(10.0, 0.0, 0.0), 8.0));
    check(eraser.stroking(), "the press starts a stroke");
    check(eraser.previewLines().size() == 2, "the first crossed line is marked");
    check(eraser.markedCount() == 1, "one entity is marked");
    eraser.strokeTo(queryAt(camera, document, wb::Vec3(10.0, 2.0, 0.0), 8.0));
    check(eraser.previewLines().size() == 4, "both crossed lines are marked");
    check(eraser.markedCount() == 2, "two entities are marked");
    check(document.looseEdges().size() == 2, "nothing is removed before the release");

    check(eraser.endStroke(), "the release removes everything marked");
    check(eraser.markedCount() == 0, "marks clear after release");
    check(document.looseEdges().empty(), "both lines are gone");
    check(document.undo(), "the whole drag is one undo step");
    check(document.looseEdges().size() == 2, "undo brings both lines back");
    checkValid(document, "after a drag erase and its undo");
}

/// Deleting a face leaves the border it used on its own, and drawing that face
/// back consumes the border rather than stacking a second copy on it.
void erasingAFaceKeepsItsBorder()
{
    wb::Document document;
    const std::vector<wb::Vec3> square = {wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                                          wb::Vec3(4.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)};
    check(document.addFace(square), "the face is built");

    check(document.eraseFace(0), "the face is erased");
    check(document.mesh().faceCount() == 0, "the surface is gone");
    check(document.looseEdges().size() == 4, "its four borders stay, got " +
                                                 std::to_string(document.looseEdges().size()));

    check(document.addFace(square), "the face is drawn again");
    check(document.mesh().faceCount() == 1, "the face is back");
    check(document.looseEdges().empty(),
          "the drawn face took its border, got " +
              std::to_string(document.looseEdges().size()) + " spare lines");
    checkValid(document, "after a face is erased and redrawn");

    // Two faces of a cube taken together: every border either belongs to a
    // remaining face or is the one edge the two deleted faces shared, which is
    // kept as a drawn line.
    wb::Document box;
    check(box.addFace(square), "the cube's base is built");
    check(box.extrudeFace(0, 2.0) >= 0, "the base becomes a cube");
    const auto findFace = [&box](const wb::Vec3& normal, double height) {
        for (int face = 0; face < box.mesh().faceCount(); ++face) {
            if (glm::dot(box.mesh().faceNormal(face), normal) > 0.9 &&
                std::abs(box.mesh().faceCenter(face).z - height) < 1e-9)
                return face;
        }
        return -1;
    };
    const int top = findFace({0.0, 0.0, 1.0}, 2.0);
    check(top >= 0 && box.eraseFace(top), "the top face is erased");
    const int front = findFace({0.0, -1.0, 0.0}, 1.0);
    check(front >= 0 && box.eraseFace(front), "the front face is erased");
    check(box.mesh().faceCount() == 4, "the other four faces remain");
    check(box.looseEdges().size() == 1,
          "only the edge the two deleted faces shared is left loose, got " +
              std::to_string(box.looseEdges().size()));
    checkValid(box, "after two faces of a cube are erased");
}

/// What the eraser takes, it takes whole. Erasing a face with the eraser has to
/// remove the border that face had to itself, instead of leaving its outline as
/// drawn lines the way a Delete on a selection does.
void eraserDeletesTheBordersOfWhatItErases()
{
    wb::Document plate;
    Camera camera = testCamera();
    const std::vector<wb::Vec3> square = {wb::Vec3(9.0, 0.0, 0.0), wb::Vec3(11.0, 0.0, 0.0),
                                          wb::Vec3(11.0, 2.0, 0.0), wb::Vec3(9.0, 2.0, 0.0)};
    check(plate.addFace(square), "the plate is built");

    wb::EraserTool eraser(plate);
    eraser.activate();
    check(eraser.click(queryAt(camera, plate, wb::Vec3(10.0, 1.0, 0.0), 8.0)),
          "the eraser takes the plate's face");
    check(plate.mesh().faceCount() == 0, "the face is gone");
    check(plate.looseEdges().empty(),
          "its border is gone with it, got " +
              std::to_string(plate.looseEdges().size()) + " lines left");
    checkValid(plate, "after the eraser takes a plate");

    // A face of a solid shares every border with a neighbour, so erasing one
    // still leaves the rest of the solid standing.
    wb::Document box;
    check(box.addFace({{0.0, 0.0, 0.0}, {4.0, 0.0, 0.0}, {4.0, 4.0, 0.0}, {0.0, 4.0, 0.0}}),
          "the cube's base is built");
    check(box.extrudeFace(0, 2.0) >= 0, "the base becomes a cube");

    wb::EraserTool boxEraser(box);
    boxEraser.activate();
    int erased = 0;
    for (int guard = 0; guard < 24 && box.mesh().faceCount() > 0; ++guard) {
        // The face nearest the eye is the one on the outside of the solid, so a
        // click at its centre is a click the viewport could make.
        int nearest = 0;
        double depth = std::numeric_limits<double>::max();
        for (int face = 0; face < box.mesh().faceCount(); ++face) {
            const double here = glm::distance(camera.eye(), box.mesh().faceCenter(face));
            if (here < depth) {
                depth = here;
                nearest = face;
            }
        }
        if (!boxEraser.click(queryAt(camera, box, box.mesh().faceCenter(nearest), 8.0))) break;
        ++erased;
    }
    check(box.mesh().faceCount() == 0,
          "every face of the box can be erased, " + std::to_string(erased) + " taken");
    check(box.looseEdges().empty(),
          "no wireframe of the box is left, got " +
              std::to_string(box.looseEdges().size()) + " lines left");
    checkValid(box, "after erasing a solid with the eraser");
}

/// Selecting an object with a drag box selects its faces and border edges, and
/// deleting the selection removes the whole object without leaving its border.
void boxSelectDeletesObjectWithItsBorder()
{
    wb::Document document;
    Camera camera = testCamera();
    const std::vector<wb::Vec3> square = {wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)};
    check(document.addFace(square), "the face is built");
    check(document.extrudeFace(0, 1.5) >= 0, "the face becomes a box");

    glm::dvec2 low(std::numeric_limits<double>::max());
    glm::dvec2 high(-std::numeric_limits<double>::max());
    for (const wb::Vertex& vertex : document.mesh().vertices()) {
        glm::dvec2 screen{0.0};
        check(camera.project(vertex.position, screen), "each corner projects");
        low = glm::min(low, screen);
        high = glm::max(high, screen);
    }

    wb::InferQuery query;
    query.mesh = &document.mesh();
    query.camera = &camera;
    query.segments = &document.looseEdges();
    query.tolerancePixels = 4.0;
    query.screen = low - glm::dvec2(4.0);

    wb::SelectTool select(document);
    select.activate();
    check(select.boxSelect(query, high + glm::dvec2(4.0), false),
          "the box selects the object");
    check(document.selection().faces.size() == 6, "all six faces are selected");
    check(document.selection().edges.size() == 12,
          "all twelve border edges are selected too, got " +
              std::to_string(document.selection().edges.size()));

    check(document.deleteSelection(), "Delete removes the selected object");
    check(document.mesh().faceCount() == 0, "no faces remain");
    check(document.looseEdges().empty(),
          "no border edges are left behind, got " +
              std::to_string(document.looseEdges().size()));
    check(document.undo(), "one undo restores the box");
    check(document.mesh().faceCount() == 6 && document.looseEdges().empty(),
          "undo restores all faces without loose edges");
    checkValid(document, "after deleting a box-selected solid and undoing");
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

int freeEdges(const wb::Document& document);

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

/// Extruding a 40x40 face split off the side of a 40x40x100 mm pillar merges
/// the coplanar seams into one undivided L-shaped solid (8 faces), while
/// extruding with Ctrl (asNew = true) keeps it divided.
void pushPullSplitSideFormsUndividedL()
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

    check(document.extrudeFace(upper, 0.04, false) >= 0,
          "ordinary push/pull extrudes the upper 40x40 face");
    check(document.mesh().faceCount() == 8,
          "the L-shaped solid has eight undivided faces, got " +
              std::to_string(document.mesh().faceCount()));
    checkValid(document, "after ordinary push/pull into an L-shaped solid");

    check(document.undo(), "undo restores the split pillar");
    int upperAgain = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).y < -0.99 &&
            document.mesh().faceCenter(face).z > 0.07) {
            upperAgain = face;
            break;
        }
    }
    check(upperAgain >= 0 && document.extrudeFace(upperAgain, 0.04, true) >= 0,
          "Ctrl push/pull (asNew) extrudes as a separate divided piece");
    check(document.mesh().faceCount() > 8,
          "Ctrl push/pull keeps the dividing lines, got " +
              std::to_string(document.mesh().faceCount()));
    checkValid(document, "after Ctrl push/pull on the split side face");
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

/// A model made with connecting-line flaps has non-manifold edges. Faces away
/// from the flaps must still push and pull, and a new box created by typing
/// width, depth and height must still build.
void pushPullAndNewBoxWorkWithFlaps()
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

    const wb::Vec3 e00(0.0, -0.04, 0.06);
    const wb::Vec3 e10(0.04, -0.04, 0.06);
    const wb::Vec3 e11(0.04, -0.04, 0.1);
    const wb::Vec3 e01(0.0, -0.04, 0.1);
    const wb::Vec3 b00(0.0, 0.0, 0.0);
    const wb::Vec3 b10(0.04, 0.0, 0.0);
    const wb::Vec3 b11(0.04, 0.04, 0.0);
    const wb::Vec3 b01(0.0, 0.04, 0.0);
    check(document.addEdge(b00, e00) && document.addEdge(b10, e10) &&
              document.addEdge(b11, e11) && document.addEdge(b01, e01),
          "the four connecting lines are drawn");
    check(document.looseEdges().empty(), "the connecting lines became face edges");

    bool nonManifold = false;
    for (int halfEdge = 0; halfEdge < document.mesh().halfEdgeCount(); ++halfEdge)
        if (document.mesh().isNonManifoldEdge(halfEdge)) nonManifold = true;
    check(nonManifold, "the connecting lines left a non-manifold edge on the model");

    // A circle on the base face pushes in to make a hole.
    const wb::Vec3 centre(0.02, 0.02, 0.0);
    std::vector<wb::Vec3> circle;
    for (int i = 0; i < 24; ++i) {
        const double angle = 6.283185307179586 * i / 24.0;
        circle.push_back(centre + wb::Vec3(0.005 * std::cos(angle),
                                           0.005 * std::sin(angle), 0.0));
    }
    check(document.addFace(circle, false), "the circle draws on the base face");
    int disk = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (!document.mesh().faceHasHoles(face) && document.mesh().faceLoop(face).size() == 24 &&
            glm::distance(document.mesh().faceCenter(face), centre) < 1e-6) {
            disk = face;
            break;
        }
    }
    check(disk >= 0, "the circle disk is its own face");
    if (disk < 0) return;
    wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
    const int holeFloor = document.extrudeFace(disk, -0.01, false, &refusal);
    check(holeFloor >= 0 && refusal == wb::PushPullRefusal::None,
          "the circle pushes in to make a hole on the model with flaps");
    checkValid(document, "after pushing a circle in on a model with flaps");

    // Typing three values for a new box still builds it away from the figures.
    wb::PushPullRefusal boxRefusal = wb::PushPullRefusal::None;
    check(document.addFaceAndExtrude({{0.05, 0.0, 0.0}, {0.08, 0.0, 0.0},
                                      {0.08, 0.03, 0.0}, {0.05, 0.03, 0.0}},
                                     0.02, &boxRefusal),
          "a new 3-value box builds on the model with flaps");
    check(boxRefusal == wb::PushPullRefusal::None, "the new box is not refused");
    checkValid(document, "after adding a new box beside a model with flaps");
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

/// Editing tools away from the flaps of the L shape must still build: offset,
/// fillet, router, eraser, a split-then-erased seam, and a mirror scale.
void editsWorkOnAModelWithFlaps()
{
    const auto makeModel = []() {
        wb::Document d;
        d.addFace({{0.0, 0.0, 0.0}, {0.04, 0.0, 0.0}, {0.04, 0.04, 0.0}, {0.0, 0.04, 0.0}});
        d.extrudeFace(0, 0.1);
        d.addEdge({0.0, 0.0, 0.06}, {0.04, 0.0, 0.06});
        int upper = -1;
        for (int f = 0; f < d.mesh().faceCount(); ++f)
            if (d.mesh().faceNormal(f).y < -0.99 && d.mesh().faceCenter(f).z > 0.07) upper = f;
        if (upper >= 0) d.extrudeFace(upper, 0.04, false);
        d.addEdge({0.0, -0.04, 0.06}, {0.0, 0.0, 0.0});
        d.addEdge({0.04, -0.04, 0.06}, {0.04, 0.0, 0.0});
        d.addEdge({0.04, -0.04, 0.1}, {0.04, 0.04, 0.0});
        d.addEdge({0.0, -0.04, 0.1}, {0.0, 0.04, 0.0});
        d.addFaceAndExtrude({{0.1, 0.0, 0.0}, {0.14, 0.0, 0.0}, {0.14, 0.04, 0.0},
                             {0.1, 0.04, 0.0}}, 0.04);
        return d;
    };
    const auto topFace = [](wb::Document& d) {
        for (int f = 0; f < d.mesh().faceCount(); ++f)
            if (d.mesh().faceNormal(f).z > 0.99 &&
                glm::distance(d.mesh().faceCenter(f), wb::Vec3(0.12, 0.02, 0.04)) < 1e-6)
                return f;
        return -1;
    };
    const auto topFrontEdge = [](wb::Document& d, int face) {
        const wb::Vec3 a(0.1, 0.0, 0.04), b(0.14, 0.0, 0.04);
        for (int h = 0; h < d.mesh().halfEdgeCount(); ++h) {
            const wb::HalfEdge& e = d.mesh().halfEdges()[static_cast<std::size_t>(h)];
            if (e.face != face || e.next < 0 || e.twin < 0) continue;
            const wb::Vec3 p = d.mesh().vertices()[static_cast<std::size_t>(e.origin)].position;
            const wb::Vec3 q = d.mesh()
                                   .vertices()[static_cast<std::size_t>(
                                       d.mesh().halfEdges()[static_cast<std::size_t>(e.next)].origin)]
                                   .position;
            if ((glm::distance(p, a) < 1e-6 && glm::distance(q, b) < 1e-6) ||
                (glm::distance(p, b) < 1e-6 && glm::distance(q, a) < 1e-6))
                return h;
        }
        return -1;
    };
    {
        wb::Document d = makeModel();
        const int top = topFace(d);
        check(top >= 0 && d.offsetFace(top, -0.005) >= 0,
              "offset works on the box beside the flaps");
        checkValid(d, "after offsetting on a model with flaps");
    }
    {
        wb::Document d = makeModel();
        const int top = topFace(d);
        const int edge = topFrontEdge(d, top);
        wb::FilletRefusal refusal = wb::FilletRefusal::None;
        check(edge >= 0 && d.filletEdge(edge, 0.005, 4, &refusal) >= 0 &&
                  refusal == wb::FilletRefusal::None,
              "fillet works on the box beside the flaps");
        checkValid(d, "after filleting on a model with flaps");
    }
    {
        wb::Document d = makeModel();
        const int top = topFace(d);
        const int edge = topFrontEdge(d, top);
        wb::RouterBit bit;
        bit.kind = wb::RouterBitKind::RoundOver;
        bit.size = 0.005;
        bit.depth = 0.005;
        wb::RouterRefusal refusal = wb::RouterRefusal::None;
        check(edge >= 0 && d.routerEdge(edge, bit, &refusal) >= 0 &&
                  refusal == wb::RouterRefusal::None,
              "router works on the box beside the flaps");
        checkValid(d, "after routing on a model with flaps");
    }
    {
        wb::Document d = makeModel();
        const int top = topFace(d);
        check(top >= 0 && d.eraseFace(top), "erasing a face works on a model with flaps");
        checkValid(d, "after erasing a face on a model with flaps");
    }
    {
        wb::Document d = makeModel();
        d.selection().faces = {topFace(d)};
        check(d.deleteSelection(), "deleting the selected face works on a model with flaps");
        checkValid(d, "after deleting a selected face on a model with flaps");
    }
    {
        wb::Document d = makeModel();
        const int top = topFace(d);
        const int edge = topFrontEdge(d, top);
        check(edge >= 0 && d.eraseEdge(edge), "erasing a hard edge works on a model with flaps");
        checkValid(d, "after erasing an edge on a model with flaps");
    }
    {
        wb::Document d = makeModel();
        check(d.addEdge({0.12, 0.0, 0.04}, {0.12, 0.04, 0.04}),
              "the added box top is split by a line");
        int seam = -1;
        for (int h = 0; h < d.mesh().halfEdgeCount(); ++h) {
            const wb::HalfEdge& e = d.mesh().halfEdges()[static_cast<std::size_t>(h)];
            if (e.next < 0 || e.twin < 0 || e.twin < h) continue;
            const wb::Vec3 p = d.mesh().vertices()[static_cast<std::size_t>(e.origin)].position;
            const wb::Vec3 q = d.mesh()
                                   .vertices()[static_cast<std::size_t>(
                                       d.mesh().halfEdges()[static_cast<std::size_t>(e.next)].origin)]
                                   .position;
            if (std::abs(p.x - 0.12) < 1e-6 && std::abs(q.x - 0.12) < 1e-6 &&
                std::abs(p.z - 0.04) < 1e-6 && std::abs(q.z - 0.04) < 1e-6) {
                seam = h;
                break;
            }
        }
        check(seam >= 0 && d.eraseEdge(seam),
              "erasing the coplanar seam works on a model with flaps");
        checkValid(d, "after erasing a coplanar seam on a model with flaps");
    }
    {
        wb::Document d = makeModel();
        std::vector<int> vertices;
        for (int v = 0; v < d.mesh().vertexCount(); ++v) {
            const wb::Vec3 p = d.mesh().vertices()[static_cast<std::size_t>(v)].position;
            if (p.x >= 0.1 - 1e-6 && p.x <= 0.14 + 1e-6 && p.y >= -1e-6 && p.y <= 0.04 + 1e-6 &&
                p.z >= -1e-6 && p.z <= 0.04 + 1e-6)
                vertices.push_back(v);
        }
        check(d.scaleVertices(vertices, wb::Vec3(0.12, 0.02, 0.02), -1.0),
              "mirror scale works on the box beside the flaps");
        checkValid(d, "after mirror scaling on a model with flaps");
    }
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

/// Erasing the pieces of two lines that lie inside a circle must not crash.
/// A line from the middle of another line leaves a slit in a face; removing
/// the pieces inside the circle hit the slit split with an edge at the end of
/// the loop and read past the loop vector.
void erasingLinesInsideACircleKeepsTheMeshValid()
{
    wb::Document document;
    document.addFace({{0.0, 0.0, 0.0}, {0.04, 0.0, 0.0}, {0.04, 0.04, 0.0}, {0.0, 0.04, 0.0}});
    document.extrudeFace(0, 0.04);
    const wb::Vec3 centre(0.02, 0.02, 0.04);
    check(document.addEdge({0.0, 0.02, 0.04}, {0.04, 0.02, 0.04}),
          "the top is split by the first line");
    check(document.addEdge(centre, {0.02, 0.04, 0.04}),
          "a second line starts in the middle of the first");

    const double radius = 0.005;
    std::vector<wb::Vec3> circle;
    for (int i = 0; i < 24; ++i) {
        const double angle = 6.283185307179586 * i / 24.0;
        circle.push_back(centre + wb::Vec3(radius * std::cos(angle), radius * std::sin(angle), 0.0));
    }
    check(document.addFace(circle, false), "the circle is drawn centred on the middle");
    checkValid(document, "after drawing the circle over both lines");

    wb::SelectionIds ids;
    const wb::Mesh& mesh = document.mesh();
    for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = mesh.halfEdges()[static_cast<std::size_t>(h)];
        if (edge.next < 0 || (edge.twin >= 0 && edge.twin < h)) continue;
        const wb::Vec3 p = mesh.vertices()[static_cast<std::size_t>(edge.origin)].position;
        const wb::Vec3 q = mesh
                               .vertices()[static_cast<std::size_t>(
                                   mesh.halfEdges()[static_cast<std::size_t>(edge.next)].origin)]
                               .position;
        if (std::abs(p.z - 0.04) > 1e-6 || std::abs(q.z - 0.04) > 1e-6) continue;
        // Only the line pieces: one endpoint strictly inside the circle and
        // both within reach of it, so the circle's own ring is left out.
        const double pd = std::hypot(p.x - centre.x, p.y - centre.y);
        const double qd = std::hypot(q.x - centre.x, q.y - centre.y);
        if (pd > radius + 1e-6 || qd > radius + 1e-6) continue;
        if (pd >= radius - 1e-6 && qd >= radius - 1e-6) continue;
        ids.edges.push_back(mesh.edgeId(h));
    }
    check(ids.edges.size() == 3, "three line pieces lie inside the circle, got " +
                                     std::to_string(ids.edges.size()));
    check(document.deleteEntities(ids, true), "the pieces inside the circle are deleted");
    check(document.mesh().validate(), "the mesh stays valid after the delete");
    const wb::RenderMesh render = wb::triangulate(document.mesh());
    check(render.triangleCount() > 0, "the model still triangulates after the delete");
    checkValid(document, "after erasing both lines inside the circle");
}

/// Circles and arcs are stored as polylines. Selecting a member edge of an
/// unbroken curve takes the whole curve; a curve split by another edge takes
/// each arc on its own, and a polygon's straight corners stay single edges.
void curveSelectionTakesWholeCircle()
{
    const double deg = 3.141592653589793 / 180.0;
    const double radius = 2.0;
    const auto circle = [](const wb::Vec3& centre, double r, int segments = 24) {
        std::vector<wb::Vec3> points;
        for (int i = 0; i < segments; ++i) {
            const double angle = 6.283185307179586 * i / segments;
            points.push_back(centre + wb::Vec3(r * std::cos(angle), r * std::sin(angle), 0.0));
        }
        return points;
    };
    // Midpoint of the chord whose segment is centred on `angle`.
    const auto chordMid = [](const wb::Vec3& centre, double r, double angle, double halfSegment) {
        return centre + wb::Vec3(r * std::cos(halfSegment) * std::cos(angle),
                                 r * std::cos(halfSegment) * std::sin(angle), 0.0);
    };
    const double halfSegment = 3.141592653589793 / 24.0;
    const wb::Vec3 firstMid = chordMid({0.0, 0.0, 0.0}, radius, 7.5 * deg, halfSegment);
    Camera camera = testCamera();

    // A full circle on the ground selects as one edge.
    wb::Document ground;
    ground.addFace(circle({0.0, 0.0, 0.0}, radius), false);
    wb::SelectTool select(ground);
    select.activate();
    check(select.click(queryAt(camera, ground, firstMid), false),
          "clicking a full circle selects it");
    check(ground.selection().edges.size() == 24,
          "clicking a full circle selects all 24 of its edges, got " +
              std::to_string(ground.selection().edges.size()));
    check(select.click(queryAt(camera, ground, firstMid), true) &&
              ground.selection().edges.empty(),
          "an additive click toggles the whole curve off");
    check(select.click(queryAt(camera, ground, firstMid), false) &&
              ground.selection().edges.size() == 24,
          "the circle can be selected again after toggling it off");

    // A box touching one segment takes the whole circle.
    wb::Document boxed;
    boxed.addFace(circle({0.0, 0.0, 0.0}, radius), false);
    wb::SelectTool boxTool(boxed);
    boxTool.activate();
    glm::dvec2 projected{0.0};
    check(camera.project(firstMid, projected), "the circle's edge projects");
    check(boxTool.boxSelect(queryAtScreen(camera, boxed, projected - glm::dvec2(3.0)),
                            projected + glm::dvec2(3.0), false),
          "a box over one segment selects");
    check(boxed.selection().edges.size() == 24,
          "a box touching one segment takes the whole circle, got " +
              std::to_string(boxed.selection().edges.size()));

    // A circle drawn on a face is one curve there too, even though its edges
    // bound both the disc and the ring of the face around it.
    wb::Document onFace;
    onFace.addFace({{0.0, 0.0, 0.0}, {4.0, 0.0, 0.0}, {4.0, 4.0, 0.0}, {0.0, 4.0, 0.0}});
    onFace.extrudeFace(0, 1.0);
    const double faceRadius = 1.5;
    const wb::Vec3 faceCentre(2.0, 2.0, 1.0);
    onFace.addFace(circle(faceCentre, faceRadius), false);
    wb::SelectTool faceSelect(onFace);
    faceSelect.activate();
    const wb::Vec3 faceMid = chordMid(faceCentre, faceRadius, 7.5 * deg, halfSegment);
    faceSelect.click(queryAt(camera, onFace, faceMid), false);
    check(onFace.selection().edges.size() == 24,
          "a circle drawn on a face selects all 24 edges, got " +
              std::to_string(onFace.selection().edges.size()));

    // Move, Rotate and Scale pick the whole circle the same way.
    {
        wb::Document moved;
        moved.addFace(circle({0.0, 0.0, 0.0}, radius), false);
        wb::MoveTool move(moved);
        move.activate();
        move.click(queryAt(camera, moved, firstMid));
        check(move.edges().size() == 24,
              "Move picks up the whole circle, got " +
                  std::to_string(move.edges().size()));
    }
    {
        wb::Document turned;
        turned.addFace(circle({0.0, 0.0, 0.0}, radius), false);
        wb::RotateTool rotate(turned);
        rotate.activate();
        rotate.click(queryAt(camera, turned, firstMid));
        check(rotate.edges().size() == 24,
              "Rotate picks up the whole circle, got " +
                  std::to_string(rotate.edges().size()));
    }
    {
        wb::Document scaled;
        scaled.addFace(circle({0.0, 0.0, 0.0}, radius), false);
        wb::ScaleTool scale(scaled);
        scale.activate();
        scale.click(queryAt(camera, scaled, firstMid));
        check(scale.edges().size() == 24,
              "Scale picks up the whole circle, got " +
                  std::to_string(scale.edges().size()));
    }

    // A circle cut in half is two arcs, each selected on its own.
    wb::Document split;
    split.addFace(circle({0.0, 0.0, 0.0}, radius), false);
    check(split.addEdge({-2.4, 0.0, 0.0}, {2.4, 0.0, 0.0}),
          "a line crosses the circle");
    wb::SelectTool splitSelect(split);
    splitSelect.activate();
    const wb::Vec3 upper = chordMid({0.0, 0.0, 0.0}, radius, 82.5 * deg, halfSegment);
    const wb::Vec3 lower = chordMid({0.0, 0.0, 0.0}, radius, 262.5 * deg, halfSegment);
    splitSelect.click(queryAt(camera, split, upper), false);
    const std::vector<int> upperEdges = split.selection().edges;
    check(upperEdges.size() == 12,
          "one half of a split circle selects 12 edges, got " +
              std::to_string(upperEdges.size()));
    splitSelect.click(queryAt(camera, split, lower), false);
    const std::vector<int> lowerEdges = split.selection().edges;
    check(lowerEdges.size() == 12,
          "the other half selects its own 12 edges, got " +
              std::to_string(lowerEdges.size()));
    bool disjoint = true;
    for (int edge : upperEdges)
        if (std::find(lowerEdges.begin(), lowerEdges.end(), edge) != lowerEdges.end())
            disjoint = false;
    check(disjoint, "the two halves of a split circle are separate selections");

    // A polygon's corners are too sharp to be a curve.
    wb::Document hexagon;
    hexagon.addFace(circle({0.0, 0.0, 0.0}, radius, 6), false);
    wb::SelectTool hexSelect(hexagon);
    hexSelect.activate();
    hexSelect.click(queryAt(camera, hexagon,
                            chordMid({0.0, 0.0, 0.0}, radius, 30.0 * deg,
                                     3.141592653589793 / 6.0)),
                    false);
    check(hexagon.selection().edges.size() == 1,
          "a hexagon edge stays one edge, got " +
              std::to_string(hexagon.selection().edges.size()));

    // A cylinder's cap rim is one curve even though the wall seams are soft.
    wb::Document cylinder;
    cylinder.addFace(circle({0.0, 0.0, 0.0}, radius), false);
    cylinder.extrudeFace(0, 1.0);
    const wb::Mesh& solid = cylinder.mesh();
    int rim = -1;
    for (int h = 0; h < solid.halfEdgeCount() && rim < 0; ++h) {
        const wb::HalfEdge& edge = solid.halfEdges()[h];
        if (edge.next < 0 || (edge.twin >= 0 && edge.twin < h)) continue;
        const wb::Vec3 p = solid.vertices()[edge.origin].position;
        const wb::Vec3 q = solid.vertices()[solid.halfEdges()[edge.next].origin].position;
        if (std::abs(p.z - 1.0) < 1e-6 && std::abs(q.z - 1.0) < 1e-6 &&
            std::abs(std::hypot(p.x, p.y) - radius) < 1e-6 &&
            std::abs(std::hypot(q.x, q.y) - radius) < 1e-6)
            rim = h;
    }
    check(rim >= 0, "the cylinder has a cap rim edge");
    check(wb::curveEdgeRun(solid, rim).size() == 24,
          "the cap rim is one curve past the soft wall seams, got " +
              std::to_string(wb::curveEdgeRun(solid, rim).size()));
    check(solid.validate(), "the cylinder stays valid");
}

/// Extruding a circle softens the upright seams between its wall faces so the
/// side reads as one round surface; the rim edges on the caps stay hard.
void extrudedCircleWallsSoften()
{
    const auto circle = [](wb::Vec3 centre, double radius) {
        std::vector<wb::Vec3> points;
        for (int i = 0; i < 24; ++i) {
            const double angle = 6.283185307179586 * i / 24.0;
            points.push_back(centre + wb::Vec3(radius * std::cos(angle), radius * std::sin(angle), 0.0));
        }
        return points;
    };
    const auto countSmoothVertical = [](const wb::Document& d, double z0, double z1) {
        int smooth = 0;
        const wb::Mesh& mesh = d.mesh();
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const wb::HalfEdge& e = mesh.halfEdges()[static_cast<std::size_t>(h)];
            if (e.next < 0 || (e.twin >= 0 && e.twin < h)) continue;
            const wb::Vec3 p = mesh.vertices()[static_cast<std::size_t>(e.origin)].position;
            const wb::Vec3 q = mesh
                                   .vertices()[static_cast<std::size_t>(
                                       mesh.halfEdges()[static_cast<std::size_t>(e.next)].origin)]
                                   .position;
            const bool onRim = std::abs(p.z - z0) < 1e-6 && std::abs(q.z - z0) < 1e-6;
            const bool onTop = std::abs(p.z - z1) < 1e-6 && std::abs(q.z - z1) < 1e-6;
            if (onRim || onTop) continue;  // cap rims stay hard
            if (std::abs(p.x - q.x) < 1e-6 && std::abs(p.y - q.y) < 1e-6 &&
                std::abs(std::abs(q.z - p.z) - (z1 - z0)) < 1e-6 && mesh.isEdgeSmooth(h))
                ++smooth;
        }
        return smooth;
    };

    {
        wb::Document d;
        check(d.addFace(circle({0.0, 0.0, 0.0}, 0.01), false), "a circle draws on the ground");
        check(d.extrudeFace(0, 0.04) >= 0, "the circle is extruded into a cylinder");
        check(d.mesh().smoothEdgeCount() == 24,
              "the 24 upright cylinder seams are soft, got " +
                  std::to_string(d.mesh().smoothEdgeCount()));
        check(countSmoothVertical(d, 0.0, 0.04) == 24, "all 24 soft edges are the wall seams");
        checkValid(d, "after extruding a circle from the ground");
    }
    {
        wb::Document d;
        d.addFace({{0.0, 0.0, 0.0}, {0.04, 0.0, 0.0}, {0.04, 0.04, 0.0}, {0.0, 0.04, 0.0}});
        d.extrudeFace(0, 0.04);
        const wb::Vec3 centre(0.02, 0.02, 0.04);
        check(d.addFace(circle(centre, 0.005), false), "a circle draws on the box top");
        int disk = -1;
        for (int f = 0; f < d.mesh().faceCount(); ++f)
            if (!d.mesh().faceHasHoles(f) && d.mesh().faceLoop(f).size() == 24 &&
                glm::distance(d.mesh().faceCenter(f), centre) < 1e-6)
                disk = f;
        check(disk >= 0 && d.extrudeFace(disk, -0.01) >= 0, "the circle pushes in into a hole");
        check(d.mesh().smoothEdgeCount() == 24,
              "the 24 wall seams of the hole are soft, got " +
                  std::to_string(d.mesh().smoothEdgeCount()));
        check(countSmoothVertical(d, 0.03, 0.04) == 24, "all 24 soft edges are the hole seams");
        checkValid(d, "after pushing a circle in");
    }
    {
        wb::Document d;
        d.addFace({{0.0, 0.0, 0.0}, {0.04, 0.0, 0.0}, {0.04, 0.04, 0.0}, {0.0, 0.04, 0.0}});
        d.extrudeFace(0, 0.04);
        check(d.mesh().smoothEdgeCount() == 0, "a rectangle extrusion keeps every edge hard");
        checkValid(d, "after extruding a rectangle");
    }
    {
        // The same softening in the other direction: a circle pushed down (or
        // any face pushed backwards) must read as one round wall too.
        wb::Document d;
        check(d.addFace(circle({0.0, 0.0, 0.0}, 0.01), false), "a circle draws on the ground");
        check(d.extrudeFace(0, -0.04) >= 0, "the circle is extruded down into a cylinder");
        check(d.mesh().smoothEdgeCount() == 24,
              "the 24 upright cylinder seams are soft when pushed down, got " +
                  std::to_string(d.mesh().smoothEdgeCount()));
        check(countSmoothVertical(d, -0.04, 0.0) == 24,
              "all 24 soft edges are the wall seams when pushed down");
        checkValid(d, "after extruding a circle downward");
    }
}

void smoothCircleSurfaceIsOneFace()
{
    wb::Document document;
    std::vector<wb::Vec3> circle;
    for (int i = 0; i < 24; ++i) {
        const double angle = 6.283185307179586 * i / 24.0;
        circle.push_back(wb::Vec3(std::cos(angle), std::sin(angle), 0.0));
    }
    check(document.addFace(circle, false), "a circle draws on the ground");
    const int top = document.extrudeFace(0, 2.0);
    check(top >= 0, "the circle is extruded into a cylinder");
    const wb::Mesh& mesh = document.mesh();

    int wall = -1;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (std::abs(mesh.faceNormal(face).z) < 1e-6) {
            wall = face;
            break;
        }
    }
    check(wall >= 0, "a cylinder wall facet is found");
    if (wall < 0) return;
    check(mesh.smoothSurfaceFaces(wall).size() == 24,
          "the 24 wall facets form one smooth surface, got " +
              std::to_string(mesh.smoothSurfaceFaces(wall).size()));
    check(mesh.smoothSurfaceFaces(top).size() == 1,
          "the top cap stays its own surface across the hard rim");

    Camera camera = testCamera();
    const wb::Vec3 centre = mesh.faceCenter(wall);
    int facing = wall;
    double best = -2.0;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (std::abs(mesh.faceNormal(face).z) > 1e-6) continue;
        const wb::Vec3 toEye = glm::normalize(camera.eye() - mesh.faceCenter(face));
        const double facingEye = glm::dot(mesh.faceNormal(face), toEye);
        if (facingEye > best) {
            best = facingEye;
            facing = face;
        }
    }
    const wb::InferQuery query = queryAt(camera, document, mesh.faceCenter(facing));
    wb::SelectTool select(document);
    select.activate();
    select.hover(query);
    check(select.hoveredKind() == wb::SelectionKind::Face, "the wall face is hovered");
    check(select.click(query, false), "clicking the wall selects the smooth surface");
    check(document.selection().faces.size() == 24,
          "the whole cylinder wall is selected as one face, got " +
              std::to_string(document.selection().faces.size()));
    checkValid(document, "after selecting the smooth cylinder wall");

    // A softened seam is not visible geometry: it cannot be picked or hovered.
    int seam = -1;
    wb::Vec3 seamMid{0.0};
    for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
        if (!mesh.isEdgeSmooth(h)) continue;
        const wb::HalfEdge& edge = mesh.halfEdges()[static_cast<std::size_t>(h)];
        if (edge.face != facing || edge.next < 0) continue;
        const wb::Vec3 a = mesh.vertices()[static_cast<std::size_t>(edge.origin)].position;
        const wb::Vec3 b =
            mesh.vertices()[static_cast<std::size_t>(mesh.halfEdges()[static_cast<std::size_t>(edge.next)].origin)]
                .position;
        seam = h;
        seamMid = 0.5 * (a + b);
        break;
    }
    check(seam >= 0, "the facing facet has a softened seam");
    if (seam >= 0) {
        const wb::InferQuery seamQuery = queryAt(camera, document, seamMid, 3.0);
        check(wb::pickEdge(mesh, camera, seamQuery.screen, 3.0) < 0,
              "pickEdge ignores a softened seam");
        wb::SelectTool seamSelect(document);
        seamSelect.activate();
        seamSelect.hover(seamQuery);
        check(seamSelect.hoveredKind() == wb::SelectionKind::Face,
              "hovering a softened seam picks the face, not the seam");
    }
}

void pushPullRefusesCurvedSurface()
{
    wb::Document document;
    std::vector<wb::Vec3> circle;
    for (int i = 0; i < 24; ++i) {
        const double angle = 6.283185307179586 * i / 24.0;
        circle.push_back(wb::Vec3(std::cos(angle), std::sin(angle), 0.0));
    }
    check(document.addFace(circle, false), "a circle draws on the ground");
    const int top = document.extrudeFace(0, 2.0);
    check(top >= 0, "the circle is extruded into a cylinder");
    const wb::Mesh& mesh = document.mesh();

    int wall = -1;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (std::abs(mesh.faceNormal(face).z) < 1e-6) {
            wall = face;
            break;
        }
    }
    check(wall >= 0, "a cylinder wall facet is found");
    if (wall < 0) return;

    const std::uint64_t revision = document.revision();
    wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
    check(document.extrudeFace(wall, 0.5, false, &refusal) < 0,
          "a smoothed wall facet cannot be pushed on its own");
    check(refusal == wb::PushPullRefusal::CurvedSurface,
          "the kernel reports a curved surface");
    check(document.revision() == revision, "the refused push changes nothing");
    checkValid(document, "after refusing a push on the curved wall");

    refusal = wb::PushPullRefusal::None;
    check(document.extrudeFace(wall, 0.5, true, &refusal) < 0 &&
              refusal == wb::PushPullRefusal::CurvedSurface,
          "Ctrl does not build a new volume on a curved surface either");

    Camera camera = testCamera();
    int facing = wall;
    double best = -2.0;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (std::abs(mesh.faceNormal(face).z) > 1e-6) continue;
        const wb::Vec3 toEye = glm::normalize(camera.eye() - mesh.faceCenter(face));
        const double facingEye = glm::dot(mesh.faceNormal(face), toEye);
        if (facingEye > best) {
            best = facingEye;
            facing = face;
        }
    }
    const wb::InferQuery query = queryAt(camera, document, mesh.faceCenter(facing));
    wb::PushPullTool tool(document);
    tool.activate();
    tool.hover(query);
    check(tool.hoveredFace() == facing, "push/pull hovers the curved wall");
    check(!tool.click(query), "clicking the curved wall does not pick a facet to pull");
    check(!tool.hasFace(), "no facet of the curved wall is selected for extrusion");
    check(tool.refusal() == wb::PushPullRefusal::CurvedSurface,
          "the tool refuses the curved surface on the click");
    check(tool.previewLines().empty(), "no pull preview is drawn for the curved surface");
    check(document.revision() == revision, "the refused click changes nothing");
    const std::string prompt = tool.prompt(wb::Unit::Millimeter).text;
    check(prompt.find("refused") != std::string::npos,
          "the status line says the push was refused: " + prompt);
    check(prompt.find("curved") != std::string::npos && prompt.find("smoothed") != std::string::npos,
          "and names the curved or smoothed surface: " + prompt);
    tool.cancel();

    // The flat cap across the hard rim is still a face push/pull can take.
    const wb::InferQuery cap = queryAt(camera, document, mesh.faceCenter(top));
    tool.hover(cap);
    check(tool.hoveredFace() == top, "the flat cap still hovers for push/pull");
    check(!tool.click(cap), "the first click on the flat cap only selects it");
    check(tool.hasFace(), "the flat cap is selected for extrusion");
    tool.cancel();
    checkValid(document, "after a refused tool push on the curved wall");

    refusal = wb::PushPullRefusal::None;
    check(document.extrudeFace(top, 1.0, false, &refusal) >= 0 &&
              refusal == wb::PushPullRefusal::None,
          "the flat cap across the hard rim still pushes");
    checkValid(document, "after pushing the cylinder cap");
}

void undoAndRedo()
{
    wb::Document document;
    check(!document.canUndo(), "a fresh document has no history");
    check(!document.undo(), "undo on an empty history is a no-op");

    const std::vector<wb::Vec3> quad = {wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                                        wb::Vec3(4.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)};
    check(document.addFace(quad), "the rectangle is added");
    check(document.mesh().faceCount() == 1, "one face exists");
    check(document.canUndo(), "adding a face is undoable");
    check(!document.canRedo(), "there is nothing to redo yet");

    check(document.undo(), "undo removes the rectangle");
    check(document.empty(), "the document is empty again");
    check(!document.canUndo(), "the history is exhausted");
    check(document.canRedo(), "the removal can be redone");

    check(document.redo(), "redo restores the rectangle");
    check(document.mesh().faceCount() == 1, "the rectangle is back");
    check(!document.canRedo(), "redo is consumed");

    // A push is one step, and undoing it must restore the flat face.
    check(document.extrudeFace(0, 2.0) >= 0, "the face is pushed");
    check(document.mesh().faceCount() == 6, "the push created a closed box");
    check(document.undo(), "undo reverses the push");
    check(document.mesh().faceCount() == 1, "back to the flat face");
    check(document.undo(), "undo reverses the creation too");
    check(document.empty(), "nothing is left");
    check(!document.undo(), "history is exhausted again");

    // A new edit drops the redo branch rather than branching history.
    check(document.redo(), "redo still replays the creation");
    check(document.undo(), "and can be undone again");
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                            wb::Vec3(0.0, 1.0, 0.0)}),
          "a new triangle is added");
    check(!document.canRedo(), "a new edit clears the redo branch");

    // A refused edit must not leave a phantom undo step.
    document.clearHistory();
    check(!document.addEdge(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.0, 0.0, 0.0)),
          "a zero-length edge is refused");
    check(!document.canUndo(), "a refused edit records nothing");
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

/// Selection: click replaces, Shift toggles, a box takes everything inside.
void selectionPicksAndBoxes()
{
    wb::Document document;
    Camera camera = testCamera();

    // Two separate 1 x 1 faces, 3 m apart on X.
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    document.addFace({wb::Vec3(3.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 1.0, 0.0), wb::Vec3(3.0, 1.0, 0.0)});
    const double revisionBefore = document.revision();

    wb::SelectTool tool(document);
    tool.activate();
    check(tool.selection().empty(), "nothing is selected at first");

    check(tool.click(queryAt(camera, document, wb::Vec3(0.5, 0.5, 0.0)), false),
          "clicking a face selects it");
    check(tool.selection().size() == 1 && tool.selection()[0] == 0,
          "the clicked face is the selected one");
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.5, 0.5, 0.0)), false),
          "clicking the selected face again changes nothing");

    check(tool.click(queryAt(camera, document, wb::Vec3(3.5, 0.5, 0.0)), true),
          "Shift-click adds a face");
    check(tool.selection().size() == 2, "two faces are selected");
    check(tool.isSelected(0) && tool.isSelected(1), "both faces report as selected");

    check(tool.click(queryAt(camera, document, wb::Vec3(3.5, 0.5, 0.0)), true),
          "Shift-clicking a selected face removes it");
    check(tool.selection().size() == 1 && tool.isSelected(0),
          "the other face stays selected");

    // A plain click elsewhere replaces the selection instead of adding.
    tool.click(queryAt(camera, document, wb::Vec3(3.5, 0.5, 0.0)), false);
    check(tool.selection().size() == 1 && tool.isSelected(1), "a plain click replaces it");

    // Screen-space box around both faces.
    const auto screenBox = [&camera](const wb::Vec3& lowWorld, const wb::Vec3& highWorld) {
        glm::dvec2 low(1e9);
        glm::dvec2 high(-1e9);
        const wb::Vec3 corners[] = {
            lowWorld,
            {lowWorld.x, highWorld.y, lowWorld.z},
            highWorld,
            {highWorld.x, lowWorld.y, highWorld.z},
        };
        for (const wb::Vec3& corner : corners) {
            glm::dvec2 screen{0.0};
            camera.project(corner, screen);
            low = glm::min(low, screen);
            high = glm::max(high, screen);
        }
        return std::pair<glm::dvec2, glm::dvec2>(low, high);
    };

    wb::InferQuery query;
    query.mesh = &document.mesh();
    query.camera = &camera;
    query.tolerancePixels = 4.0;

    auto [allLow, allHigh] = screenBox({-0.5, -0.5, 0.0}, {4.5, 1.5, 0.0});
    query.screen = allLow;
    check(tool.boxSelect(query, allHigh, false), "a box selects the faces inside it");
    check(tool.selection().size() == 2, "the box caught both faces, got " +
                                            std::to_string(tool.selection().size()));

    auto [oneLow, oneHigh] = screenBox({2.9, -0.1, 0.0}, {4.1, 1.1, 0.0});
    query.screen = oneLow;
    check(tool.boxSelect(query, oneHigh, false), "a smaller box selects fewer faces");
    check(tool.selection().size() == 1 && tool.isSelected(1),
          "only the face inside the smaller box is selected");

    // An additive box keeps what was already selected.
    query.screen = allLow;
    tool.boxSelect(query, allHigh, true);
    check(tool.selection().size() == 2, "an additive box keeps the old selection");

    // Clicking empty space clears.
    check(tool.click(queryAt(camera, document, wb::Vec3(-3.0, -3.0, 0.0)), false),
          "clicking empty space clears the selection");
    check(tool.selection().empty(), "nothing is selected again");

    check(document.revision() == revisionBefore,
          "selecting never changes the document");
    checkValid(document, "after selecting");
}

/// A drag that covers only part of a face or a line takes it. The old box test
/// asked whether the object's centre was inside, so a box over a corner
/// selected nothing and the drag had to cover the whole thing first.
void boxSelectTakesWhatItTouches()
{
    wb::Document document;
    Camera camera = testCamera();

    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                      wb::Vec3(6.0, 2.0, 0.0), wb::Vec3(4.0, 2.0, 0.0)});
    document.addEdge(wb::Vec3(0.0, 3.0, 0.0), wb::Vec3(4.0, 3.0, 0.0));

    wb::InferQuery query;
    query.mesh = &document.mesh();
    query.camera = &camera;
    query.segments = &document.looseEdges();
    query.tolerancePixels = 4.0;

    glm::dvec2 nearCorner{0.0};
    glm::dvec2 farCorner{0.0};
    check(camera.project(wb::Vec3(0.0, 0.0, 0.0), nearCorner), "the near corner projects");
    check(camera.project(wb::Vec3(2.0, 2.0, 0.0), farCorner), "the far corner projects");
    const glm::dvec2 step = farCorner - nearCorner;

    wb::SelectTool tool(document);
    tool.activate();

    // A box over one corner only, well clear of the face's centre.
    const glm::dvec2 touchA = nearCorner - step * 0.02;
    const glm::dvec2 touchB = nearCorner + step * 0.1;
    query.screen = glm::min(touchA, touchB);
    check(tool.boxSelect(query, glm::max(touchA, touchB), false),
          "a box touching a face's corner selects it");
    check(tool.selection().size() == 1 && tool.selection().front() == 0,
          "the touched face is the one selected, got " +
              std::to_string(tool.selection().size()));

    // A box wholly inside the face counts as well; none of the face's corners
    // is in the box in that case.
    const glm::dvec2 centre = nearCorner + step * 0.5;
    tool.clearSelection();
    query.screen = centre - glm::dvec2(4.0);
    check(tool.boxSelect(query, centre + glm::dvec2(4.0), false),
          "a box inside a face selects it");

    // A box over one end of a loose line takes the line, not just a box over
    // its middle.
    glm::dvec2 lineStart{0.0};
    glm::dvec2 lineEnd{0.0};
    check(camera.project(wb::Vec3(0.0, 3.0, 0.0), lineStart), "the line's start projects");
    check(camera.project(wb::Vec3(4.0, 3.0, 0.0), lineEnd), "the line's end projects");
    const glm::dvec2 along = lineEnd - lineStart;
    const glm::dvec2 endA = lineStart - along * 0.02;
    const glm::dvec2 endB = lineStart + along * 0.1;
    query.screen = glm::min(endA, endB);
    tool.clearSelection();
    check(tool.boxSelect(query, glm::max(endA, endB), false),
          "a box over one end of a line selects it");
    check(document.selection().segments.size() == 1 &&
              document.selection().segments.front() == 0,
          "the touched line is the one selected, got " +
              std::to_string(document.selection().segments.size()));

    // A box in empty space still clears rather than selecting something.
    query.screen = glm::dvec2(-500.0, -500.0);
    check(tool.boxSelect(query, glm::dvec2(-400.0, -400.0), false),
          "a box in empty space clears the selection");
    check(tool.selection().empty(), "nothing is selected after an empty box");
}

/// Edges and vertices can be selected independently and moved through the same
/// kernel planarity guard as face moves.
void selectionPicksEdgesAndVertices()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});

    wb::SelectTool select(document);
    select.activate();

    check(select.click(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.0)), false),
          "clicking an edge selects it");
    check(select.edgeSelection().size() == 1 && select.vertexSelection().empty() &&
              select.selection().empty(),
          "the edge selection is separate from face selection");
    check(select.isSelected(wb::SelectionKind::Edge, select.edgeSelection().front()),
          "the selected edge is reported");

    check(select.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)), true),
          "Shift-click adds a vertex");
    check(select.vertexSelection().size() == 1 && select.edgeSelection().size() == 1,
          "edge and vertex can be selected together");

    const int vertex = select.vertexSelection().front();
    check(select.click(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.0)), true),
          "Shift-click removes the edge");
    check(select.edgeSelection().empty() && select.vertexSelection().size() == 1,
          "removing an edge keeps the vertex");

    // Move the bottom edge upward in the face plane.
    wb::SelectTool edgeSelect(document);
    edgeSelect.activate();
    edgeSelect.click(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.0)), false);
    wb::MoveTool edgeMove(document);
    edgeMove.activate();
    edgeMove.setSelection(edgeSelect.selection(), edgeSelect.edgeSelection(),
                          edgeSelect.vertexSelection());
    check(edgeMove.edges().size() == 1 && edgeMove.vertices().empty(),
          "Move receives the selected edge");
    check(!edgeMove.click(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.0))),
          "an edge move first click sets its base");
    check(edgeMove.click(queryAt(camera, document, wb::Vec3(0.5, 0.25, 0.0))),
          "the selected edge moves");
    check(near(document.mesh().vertices()[0].position.y, 0.25, 1e-6) &&
              near(document.mesh().vertices()[1].position.y, 0.25, 1e-6),
          "moving an edge translates both endpoints");
    checkValid(document, "after moving an edge");

    check(document.undo(), "an edge move is one undo step");
    check(near(document.mesh().vertices()[0].position.y, 0.0, 1e-6),
          "undo restores the edge");

    // A single vertex move stays valid when it remains in the face plane.
    wb::SelectTool vertexSelect(document);
    vertexSelect.activate();
    vertexSelect.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)), false);
    wb::MoveTool vertexMove(document);
    vertexMove.activate();
    vertexMove.setSelection(vertexSelect.selection(), vertexSelect.edgeSelection(),
                            vertexSelect.vertexSelection());
    check(vertexMove.vertices().size() == 1 && vertexMove.edges().empty(),
          "Move receives the selected vertex");
    check(!vertexMove.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "a vertex move first click sets its base");
    check(vertexMove.click(queryAt(camera, document, wb::Vec3(0.25, 0.0, 0.0))),
          "the selected vertex moves");
    check(document.mesh().vertices()[vertex].position.x > 0.2 &&
              document.mesh().vertices()[vertex].position.x < 0.3 &&
              near(document.mesh().vertices()[1].position.x, 1.0, 1e-6),
          "moving a vertex translates only that vertex");
    checkValid(document, "after moving a vertex");
}

/// Box selection takes drawn lines and vertices as well, Shift-click toggles
/// them like faces and edges, and grouped geometry still resolves as a whole.
void selectionBoxesLooseLinesAndVertices()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    check(document.addEdge(wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0)),
          "a loose line is drawn next to the face");
    document.clearHistory();

    wb::SelectTool select(document);
    select.activate();
    check(select.click(queryAt(camera, document, wb::Vec3(5.0, 0.0, 0.0)), false),
          "clicking the loose line selects it");
    check(document.selection().segments == std::vector<int>{0} &&
              document.selection().faces.empty(),
          "the loose line is a segment selection");
    check(select.click(queryAt(camera, document, wb::Vec3(5.0, 0.0, 0.0)), true),
          "Shift-clicking the loose line deselects it");
    check(select.selection().empty() && document.selection().segments.empty(),
          "the loose line is toggled off");

    check(select.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)), false),
          "the face is selected first");
    check(select.click(queryAt(camera, document, wb::Vec3(5.0, 0.0, 0.0)), true),
          "Shift-clicking adds the loose line to the face");
    check(document.selection().faces.size() == 1 && document.selection().segments.size() == 1,
          "the face and the loose line are selected together");

    // A small box over one corner catches the vertex as well as the face and
    // its edges.
    const wb::Vec3 corner(0.0, 0.0, 0.0);
    glm::dvec2 cornerScreen{0.0};
    check(camera.project(corner, cornerScreen), "the corner projects");
    wb::InferQuery boxQuery = queryAtScreen(camera, document, cornerScreen);
    boxQuery.screen = cornerScreen - glm::dvec2(6.0);
    select.clearSelection();
    check(select.boxSelect(boxQuery, cornerScreen + glm::dvec2(6.0), false),
          "a box over a corner selects something");
    check(!document.selection().vertices.empty() &&
              select.vertexSelection() == document.selection().vertices,
          "the box catches the corner vertex and reports it in the selection");
    check(document.selection().faces.size() == 1, "the face owning the corner is also caught");

    // An additive box over the line keeps the vertex/face selection and adds
    // the segment.
    glm::dvec2 lineEndScreen{0.0};
    check(camera.project(wb::Vec3(4.0, 0.0, 0.0), lineEndScreen), "the line end projects");
    boxQuery.screen = lineEndScreen - glm::dvec2(6.0);
    const std::vector<int> keptVertices = document.selection().vertices;
    const std::vector<int> keptFaces = document.selection().faces;
    check(select.boxSelect(boxQuery, lineEndScreen + glm::dvec2(6.0), true),
          "an additive box over the loose line adds it");
    check(document.selection().segments == std::vector<int>{0} &&
              document.selection().vertices == keptVertices &&
              document.selection().faces == keptFaces,
          "the additive box keeps the earlier face and vertex selection");

    // The selected loose line moves through the same Move path as mesh lines.
    wb::SelectTool lineSelect(document);
    lineSelect.activate();
    lineSelect.click(queryAt(camera, document, wb::Vec3(5.0, 0.0, 0.0)), false);
    wb::MoveTool move(document);
    move.activate();
    move.setSelection(lineSelect.selection(), lineSelect.edgeSelection(),
                      lineSelect.vertexSelection(), lineSelect.pointSelection(),
                      lineSelect.segmentSelection());
    check(move.segments().size() == 1, "Move receives the selected loose line");
    check(!move.click(queryAt(camera, document, wb::Vec3(4.0, 0.0, 0.0))),
          "the first click sets the loose line's base");
    move.hover(queryAt(camera, document, wb::Vec3(5.0, 0.0, 0.0)));
    check(move.applyDistance(1.0), "a typed move carries the loose line");
    check(document.looseEdges().size() == 1 &&
              near(document.looseEdges()[0].a.x, 5.0, 1e-6) &&
              near(document.looseEdges()[0].b.x, 7.0, 1e-6),
          "both ends of the loose line moved one metre");
    check(document.undo(), "the loose line move is one undo step");
    check(near(document.looseEdges()[0].a.x, 4.0, 1e-6),
          "undo restores the loose line");

    // Clicking or boxing a grouped vertex takes the whole group.
    wb::Document grouped;
    grouped.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                     wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    grouped.addFace({wb::Vec3(3.0, 0.0, 0.0), wb::Vec3(5.0, 0.0, 0.0),
                     wb::Vec3(5.0, 2.0, 0.0), wb::Vec3(3.0, 2.0, 0.0)});
    check(grouped.createGroup({0, 1}, "Pair") > 0, "two faces are grouped");
    wb::SelectTool groupSelect(grouped);
    groupSelect.activate();
    check(groupSelect.click(queryAt(camera, grouped, wb::Vec3(0.0, 0.0, 0.0)), false),
          "clicking a grouped vertex selects its object");
    check(grouped.selection().faces.size() == 2,
          "clicking a grouped vertex selects the whole group");
    groupSelect.clearSelection();
    wb::InferQuery groupBox = queryAtScreen(camera, grouped, cornerScreen);
    groupBox.screen = cornerScreen - glm::dvec2(6.0);
    check(groupSelect.boxSelect(groupBox, cornerScreen + glm::dvec2(6.0), false),
          "a box over a grouped vertex selects its object");
    check(grouped.selection().faces.size() == 2,
          "boxing a grouped vertex selects the whole group");
    checkValid(document, "after selecting loose lines and vertices");
}

/// Alt during a move leaves the source where it was and moves a duplicate: the
/// duplicate-then-place gesture, on a key instead of a context entry.
void altCopiesWhileMoving()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

    wb::MoveTool move(document);
    move.activate();
    move.setSelection({0});
    check(!move.copying(), "a move does not copy before the key is held");
    check(!move.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the first click only sets a base point");

    move.setCopyModifier(true);
    check(move.copying(), "holding Alt turns the gesture into a copy");
    check(std::string(move.prompt(wb::Unit::Millimeter).text).rfind("Copy", 0) == 0,
          "the prompt names the copy, got " +
              std::string(move.prompt(wb::Unit::Millimeter).text));
    move.hover(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0)));
    move.setCopyModifier(false);
    check(!move.copying(), "letting Alt go goes back to a move");

    move.setCopyModifier(true);
    check(move.click(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0))),
          "the second click places the copy");
    check(document.mesh().faceCount() == 2,
          "the source is left in place, got " +
              std::to_string(document.mesh().faceCount()));

    bool sourceKept = false;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (near(document.mesh().faceCenter(face).x, 1.0, 1e-9) &&
            near(document.mesh().faceCenter(face).y, 1.0, 1e-9))
            sourceKept = true;
    }
    check(sourceKept, "the original face is still where it was");
    checkValid(document, "after a copying move");
    check(document.undo(), "a copying move is one undo step");
    check(document.mesh().faceCount() == 1, "undo takes the copy away");

    // Edges can be copied too: Alt over an edge selection leaves the edge in
    // place and duplicates it as a loose line, and the prompt says Copy.
    int edge = -1;
    for (int h = 0; h < document.mesh().halfEdgeCount(); ++h) {
        if (document.mesh().halfEdges()[static_cast<std::size_t>(h)].next >= 0) {
            edge = h;
            break;
        }
    }
    check(edge >= 0, "the face has an edge to move");
    wb::MoveTool edgeMove(document);
    edgeMove.activate();
    edgeMove.setSelection({}, {edge}, {}, {}, {});
    edgeMove.setCopyModifier(true);
    check(edgeMove.copying(), "an edge selection can be copied");
    const std::string edgePrompt = edgeMove.prompt(wb::Unit::Millimeter).text;
    check(edgePrompt.rfind("Copy", 0) == 0, "the prompt names the copy verb, got " + edgePrompt);
}

/// The Select status line names the way forward from a selection: M moves, and
/// a selection Move can copy mentions the Alt copy.
void selectPromptNamesTheNextStep()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

    wb::SelectTool select(document);
    select.activate();
    select.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)), false);
    const std::string facePrompt = select.prompt().text;
    check(facePrompt.find("M to move") != std::string::npos,
          "the prompt names the move key, got " + facePrompt);
    check(facePrompt.find("Alt to copy") != std::string::npos,
          "a face selection mentions the Alt copy, got " + facePrompt);

    select.click(queryAt(camera, document, wb::Vec3(0.0, 1.0, 0.0)), false);
    const std::string edgePrompt = select.prompt().text;
    check(edgePrompt.find("M to move") != std::string::npos,
          "an edge selection still names the move key, got " + edgePrompt);
    check(edgePrompt.find("Alt to copy") != std::string::npos,
          "an edge selection offers a copy, got " + edgePrompt);
}

/// Softening a whole figure when one edge of it is already soft: the rest take
/// the flag, the soft one is left as it is, and the selection is still one undo
/// step. This is what the context menu does with a box selection, which holds a
/// solid's faces and their edges together.
void softeningIgnoresEdgesAlreadySoftened()
{
    const wb::Vec3 v[8] = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 1.0, 0.0},
                           {0.0, 0.0, 1.0}, {1.0, 0.0, 1.0}, {1.0, 1.0, 1.0}, {0.0, 1.0, 1.0}};
    wb::Document document;
    document.addFace({v[0], v[3], v[2], v[1]});
    document.addFace({v[4], v[5], v[6], v[7]});
    document.addFace({v[0], v[1], v[5], v[4]});
    document.addFace({v[1], v[2], v[6], v[5]});
    document.addFace({v[2], v[3], v[7], v[6]});
    document.addFace({v[3], v[0], v[4], v[7]});
    document.clearHistory();

    // One canonical half-edge per mesh edge, as a box selection holds them.
    std::vector<int> allEdges;
    for (int h = 0; h < document.mesh().halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = document.mesh().halfEdges()[static_cast<std::size_t>(h)];
        if (edge.twin >= 0 && edge.twin < h) continue;
        allEdges.push_back(h);
    }
    check(allEdges.size() == 12, "the box has twelve edges, got " +
                                     std::to_string(allEdges.size()));

    check(document.setEdgeSmoothing({allEdges[0]}, true), "one edge is softened first");
    check(document.mesh().smoothEdgeCount() == 1, "only that edge is soft so far");

    check(document.setEdgeSmoothing(allEdges, true),
          "softening the whole figure softens the edges that are still hard");
    check(document.mesh().smoothEdgeCount() == 12,
          "every edge carries the flag, got " +
              std::to_string(document.mesh().smoothEdgeCount()));
    check(!document.setEdgeSmoothing(allEdges, true),
          "softening edges that are all soft changes nothing");

    check(document.undo(), "the whole selection is one undo step");
    check(document.mesh().smoothEdgeCount() == 1,
          "undo leaves the one edge that was soft before, got " +
              std::to_string(document.mesh().smoothEdgeCount()));
    check(document.mesh().isEdgeSmooth(allEdges[0]), "that edge is the one that was soft");
    checkValid(document, "after softening a partly soft selection");
}

/// Move: base point, then target point or typed distance, on the selection.
void moveTranslatesFaces()
{
    wb::Document document;
    Camera camera = testCamera();

    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

    wb::SelectTool select(document);
    select.activate();
    select.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)), false);
    check(select.selection().size() == 1, "the face is selected before moving");

    wb::MoveTool move(document);
    move.activate();
    move.setSelection(select.selection());
    check(move.faces().size() == 1, "the selection reaches the move tool");

    check(!move.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the first move click only sets a base point");
    check(move.hasBase(), "the base point is held");

    move.hover(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0)));
    check(move.previewLines().empty(),
          "the moved geometry leaves no old-position outline behind");
    const wb::Vec3 drag = move.snap().point - move.base();
    check(near(document.mesh().faceCenter(0).x, 1.0 + drag.x, 1e-6),
          "the face follows the cursor while the drag runs, at " +
              std::to_string(document.mesh().faceCenter(0).x));

    check(move.click(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0))),
          "the second click moves the face");
    check(!move.hasBase(), "the tool is ready for the next move");
    check(near(document.mesh().faceCenter(0).x, 1.0 + drag.x, 1e-6),
          "the face moved by the drag in X, at " +
              std::to_string(document.mesh().faceCenter(0).x));
    check(drag.x > 0.5, "the drag took the face to the right, got " +
                            std::to_string(drag.x));
    check(document.mesh().faceCount() == 1, "moving adds no geometry");
    checkValid(document, "after a move");

    check(document.undo(), "a move is one undo step");
    check(near(document.mesh().faceCenter(0).x, 1.0, 1e-6), "undo puts the face back");

    // Typed distance, along the direction the cursor established.
    wb::MoveTool typed(document);
    typed.activate();
    typed.setSelection({0});
    typed.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
    const wb::Vec3 before = document.mesh().faceCenter(0);
    typed.hover(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0)));

    // The typed distance is measured from the base, where the drag began.
    check(typed.applyDistance(0.5), "a typed distance moves the selection");
    const wb::Vec3 after = document.mesh().faceCenter(0);
    check(near(glm::length(after - before), 0.5, 1e-6),
          "the typed distance moves half a metre, got " +
              std::to_string(glm::length(after - before)));
    check(after.x > before.x, "the typed move goes the way the drag did, x " +
                                  std::to_string(after.x));
    checkValid(document, "after a typed move");

    // With nothing selected, the first click picks the face to move.
    wb::MoveTool picker(document);
    picker.activate();
    check(!picker.click(queryAt(camera, document, wb::Vec3(1.5, 1.0, 0.0))),
          "with nothing selected, the first click picks the face");
    check(picker.faces().size() == 1, "the picked face becomes the moving set");
}

/// Move drags the real geometry: the object travels with the cursor, one drag is
/// one undo step, Escape puts everything back, and Alt mid-drag swaps the grip
/// for a copy that leaves the source where it is.
void aMoveDragsTheObjectWithTheCursor()
{
    wb::Document document;
    Camera camera = testCamera();
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                            wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the board is drawn");
    check(document.extrudeFace(0, 0.2) >= 0, "the board is 200 mm thick");

    int top = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        if (document.mesh().faceNormal(face).z > 0.9) top = face;
    check(top >= 0, "the block has a top face");

    // The top face is what travels; the bottom stays planted.
    const auto topX = [&document, top]() { return document.mesh().faceCenter(top).x; };
    check(near(topX(), 0.5), "the top face starts over the middle of the block");

    const wb::InferQuery base = queryAt(camera, document, wb::Vec3(0.5, 0.5, 0.2));
    wb::MoveTool move(document);
    move.activate();
    move.setSelection({top});
    move.hover(base);
    check(!move.click(base), "the first click only sets the base");
    check(document.moveInProgress(), "the drag has taken hold of the model");

    // Three mouse moves: the block itself travels, not an outline of it.
    move.hover(queryAt(camera, document, wb::Vec3(0.6, 0.5, 0.2)));
    move.hover(queryAt(camera, document, wb::Vec3(0.8, 0.5, 0.2)));
    move.hover(queryAt(camera, document, wb::Vec3(1.0, 0.5, 0.2)));
    check(topX() > 0.6, "the block follows the cursor, x " + std::to_string(topX()));

    // Escape: the viewport restarts the tool, which abandons the drag.
    move.activate();
    check(!document.moveInProgress(), "no drag is left open");
    check(near(topX(), 0.5, 1e-9),
          "an abandoned drag puts the block back, x " + std::to_string(topX()));

    // The same drag, committed: the click keeps what the cursor showed, and the
    // whole gesture is a single step in the history.
    wb::MoveTool committed(document);
    committed.activate();
    committed.setSelection({top});
    committed.hover(base);
    check(!committed.click(base), "the base is set again");
    committed.hover(queryAt(camera, document, wb::Vec3(0.8, 0.5, 0.2)));
    committed.hover(queryAt(camera, document, wb::Vec3(1.0, 0.5, 0.2)));
    const double carried = topX();
    check(carried > 0.6, "the block is carried, x " + std::to_string(carried));
    check(committed.click(queryAt(camera, document, wb::Vec3(1.0, 0.5, 0.2))),
          "the click commits the drag");
    check(!document.moveInProgress(), "the drag closed");
    check(near(topX(), carried, 1e-9), "the click keeps the block where the cursor left it");
    check(document.undo(), "one drag is one undo step");
    check(near(topX(), 0.5, 1e-9),
          "undo returns the whole drag at once, x " + std::to_string(topX()));

    // Alt mid-drag: the source goes back and a ghost shows where the copy lands.
    wb::MoveTool copying(document);
    copying.activate();
    copying.setSelection({top});
    copying.hover(base);
    check(!copying.click(base), "the copy gesture takes a base");
    copying.hover(queryAt(camera, document, wb::Vec3(0.8, 0.5, 0.2)));
    check(topX() > 0.55, "the block is carried before Alt is pressed");
    copying.setCopyModifier(true);
    check(near(topX(), 0.5, 1e-9), "Alt puts the source back where it was");
    check(!copying.previewLines().empty(), "the copy previews where it will land");
    copying.activate();
}

/// A move follows the pointer in all three axes: the cursor chooses where the
/// selection lands, height included, so a drag toward the ground brings it down
/// with the pointer. The blue axis lock still holds a move on one axis, and
/// Ctrl is the way under the grid.
void moveFollowsThePointerInHeight()
{
    Camera camera = testCamera();

    // A plate one metre up: a cursor on the ground brings it down to sit on it.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 1.0), wb::Vec3(4.0, 0.0, 1.0),
                          wb::Vec3(4.0, 4.0, 1.0), wb::Vec3(0.0, 4.0, 1.0)});

        wb::MoveTool tool(document);
        tool.activate();
        tool.setSelection({0});

        check(!tool.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 1.0))),
              "the first move click only sets the base point");
        check(tool.hasBase(), "the ground-plane move holds its base point");
        check(near(tool.landingLowestZ(), 1.0, 1e-9),
              "the height readout starts at the plate's own height, got " +
                  std::to_string(tool.landingLowestZ()));

        const wb::InferQuery below = queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0));
        tool.hover(below);
        check(tool.snap().point.z < 0.5,
              "the plate follows the cursor down, got z " +
                  std::to_string(tool.snap().point.z));
        check(tool.landingLowestZ() >= -1e-9 && tool.landingLowestZ() < 1.0,
              "the readout drops with the drag and stays on the ground, got " +
                  std::to_string(tool.landingLowestZ()));

        check(tool.click(below), "the free move commits");
        double lowest = 10.0;
        for (const wb::Vertex& vertex : document.mesh().vertices())
            lowest = std::min(lowest, vertex.position.z);
        check(lowest < 0.5 && lowest >= -1e-9,
              "the plate came down and stayed on or above the ground, lowest z " +
                  std::to_string(lowest));
        check(near(area(document), 16.0, 1e-6), "the moved face keeps its area");
        checkValid(document, "after a move that follows the cursor down");
    }

    // Up arrow (the blue axis lock) is the deliberate way to move vertically.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                          wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});

        wb::MoveTool tool(document);
        tool.activate();
        tool.setSelection({0});

        check(!tool.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0))),
              "the vertical move places its base point");

        wb::InferQuery up = queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0));
        up.lockedAxis = 2;
        tool.hover(up);
        check(tool.snap().point.z > 0.5,
              "the blue lock lifts the move off the ground, got " +
                  std::to_string(tool.snap().point.z));
        check(tool.click(up), "the vertical move commits");

        double highest = 0.0;
        for (const wb::Vertex& vertex : document.mesh().vertices())
            highest = std::max(highest, vertex.position.z);
        check(highest > 0.5, "the face ended up above the ground");
        checkValid(document, "after a vertical move");
    }

    // Ctrl is the way under the grid.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 2.0), wb::Vec3(4.0, 0.0, 2.0),
                          wb::Vec3(4.0, 4.0, 2.0), wb::Vec3(0.0, 4.0, 2.0)});

        wb::MoveTool tool(document);
        tool.activate();
        tool.setSelection({0});

        check(!tool.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0))),
              "the free move places its base point");

        // Without Ctrl the ground is the limit: the plate is two metres up, so
        // the drag stops with its lowest point on the ground.
        const wb::InferQuery down = queryAt(camera, document, wb::Vec3(2.0, 2.0, -1.0));
        tool.hover(down);
        check(near(tool.snap().point.z, 0.0, 1e-9),
              "without Ctrl the ground stops the plate, got z " +
                  std::to_string(tool.snap().point.z));
        check(near(tool.landingLowestZ(), 0.0, 1e-9),
              "the readout says it lands on the ground, got " +
                  std::to_string(tool.landingLowestZ()));

        tool.setAllowBelowGround(true);
        tool.hover(down);
        check(tool.snap().point.z < 0.5,
              "Ctrl takes the move under the grid, got z " +
                  std::to_string(tool.snap().point.z));
        check(tool.landingLowestZ() < 0.0,
              "the readout goes below the ground with Ctrl, got " +
                  std::to_string(tool.landingLowestZ()));
        check(tool.click(down), "the move under the grid commits");

        double highest = -10.0;
        for (const wb::Vertex& vertex : document.mesh().vertices())
            highest = std::max(highest, vertex.position.z);
        check(highest < 0.5, "the plate ended up below the ground, at " +
                                 std::to_string(highest));
        check(near(area(document), 16.0, 1e-6), "the move keeps the face's area");
        checkValid(document, "after a move below the ground");
    }
}

/// A move is not a drawing operation: the red and green axis lines through the
/// base point must not capture the selection, or an object cannot be put down
/// between them. The explicit Up-arrow lock and geometry snaps stay.
void moveIsNotCapturedByAWorldAxis()
{
    Camera camera = testCamera();

    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 1.0), wb::Vec3(4.0, 0.0, 1.0),
                      wb::Vec3(4.0, 4.0, 1.0), wb::Vec3(0.0, 4.0, 1.0)});

    wb::MoveTool tool(document);
    tool.activate();
    tool.setSelection({0});
    check(!tool.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 1.0))),
          "the free-plane move places its base point");

    // The red axis through the base runs along x at y = 2. Aim 0.15 m off it,
    // which is inside the 10 px inference budget at this zoom, so an axis snap
    // would pull the selection back onto y = 2.
    glm::dvec2 screen{0.0};
    const bool visible = camera.project(wb::Vec3(2.9, 2.15, 1.0), screen);
    check(visible, "the off-axis point projects in front of the camera");

    tool.hover(queryAtScreen(camera, document, screen));
    check(tool.snap().point.y > 2.05,
          "the move follows the cursor off the world axis, landed at y = " +
              std::to_string(tool.snap().point.y));
    check(tool.snap().point.y < 2.8,
          "the move stays near the cursor, landed at y = " +
              std::to_string(tool.snap().point.y));

    check(tool.click(queryAtScreen(camera, document, screen)), "the free-plane move commits");
    double lowest = 10.0;
    for (const wb::Vertex& vertex : document.mesh().vertices())
        lowest = std::min(lowest, vertex.position.y);
    check(lowest > 0.1, "the committed face sits off the axis, at y = " +
                            std::to_string(lowest));
    checkValid(document, "after a move beside a world axis");
}

/// A level view hides the ground from the cursor ray. A move must still travel
/// sideways, not just up and down, so the object can be fitted into a gap at
/// eye height.
void moveWorksInALevelView()
{
    Camera camera = testCamera();
    // Tilt the view up to -10 degrees. The eye stays above the ground and the
    // view direction points up, so the cursor ray never meets the ground plane.
    camera.orbit(0.0, -116.35528346628864);
    camera.setTarget(wb::Vec3(0.0, 0.0, 1.0));

    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 1.0), wb::Vec3(4.0, 0.0, 1.0),
                      wb::Vec3(4.0, 4.0, 1.0), wb::Vec3(0.0, 4.0, 1.0)});

    wb::MoveTool tool(document);
    tool.activate();
    tool.setSelection({0});

    check(!tool.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 1.0))),
          "the level-view free move places its base point");

    // Up and to the right of the base, at eye height: no face there, and no
    // ground for the ray to hit.
    const wb::InferQuery toTheRight = queryAt(camera, document, wb::Vec3(3.5, 2.0, 2.2));
    tool.hover(toTheRight);
    check(tool.snap().valid, "a level view still gives the free move a target");
    check(tool.snap().point.x > 2.3,
          "the free move travels sideways in a level view, x = " +
              std::to_string(tool.snap().point.x));
    check(tool.snap().point.z > 1.3,
          "the free move rises in a level view, z = " + std::to_string(tool.snap().point.z));

    check(tool.click(toTheRight), "the level-view free move commits");
    double lowest = 10.0;
    double farthest = -10.0;
    for (const wb::Vertex& vertex : document.mesh().vertices()) {
        lowest = std::min(lowest, vertex.position.z);
        farthest = std::max(farthest, vertex.position.x);
    }
    check(lowest > 1.2, "the committed face moved up, lowest z = " + std::to_string(lowest));
    check(farthest > 4.4, "the committed face moved sideways too, farthest x = " +
                              std::to_string(farthest));
    checkValid(document, "after a free move in a level view");
}

/// Clicking back at the base point accepts the move where it stands: the
/// gesture ends and the geometry stays put instead of staying on the pointer.
void moveClickAtBaseAcceptsTheMove()
{
    Camera camera = testCamera();
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 1.0), wb::Vec3(4.0, 0.0, 1.0),
                      wb::Vec3(4.0, 4.0, 1.0), wb::Vec3(0.0, 4.0, 1.0)});
    document.clearHistory();
    const std::size_t startVertices = document.mesh().vertexCount();
    const wb::Vec3 startCentre = document.mesh().faceCenter(0);
    const wb::InferQuery pick = queryAt(camera, document, wb::Vec3(2.0, 2.0, 1.0));

    wb::MoveTool tool(document);
    tool.activate();
    tool.setSelection({0});
    check(!tool.click(pick), "the move click takes the base point");
    check(tool.hasBase() && document.moveInProgress(),
          "the object follows the pointer before the second click");
    check(!tool.click(pick), "a click at the same point accepts the move");
    check(!tool.hasBase(), "the accepted move lets go of the object");
    check(!document.moveInProgress(), "the drag is over after the second click");
    check(glm::distance(document.mesh().faceCenter(0), startCentre) < 1e-12 &&
              document.mesh().vertexCount() == startVertices,
          "the accepted move leaves the object where it was");
    check(!document.undo(), "an accepted move at the base point adds no undo step");

    // With Alt (copy) held, a click at the base point also lets go and leaves
    // no copy behind.
    tool.activate();
    tool.setSelection({0});
    tool.setCopyModifier(true);
    check(!tool.click(pick), "the copy gesture takes its base point");
    check(!tool.click(pick), "a copy click at the same point accepts the gesture");
    check(!tool.hasBase() && document.mesh().vertexCount() == startVertices,
          "the accepted copy at the base point adds nothing");
}

/// Offset replaces a face with an inner face plus a ring, in the same plane.
void offsetKeepsThePlaneTiled()
{
    {
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        const int originalId = document.mesh().faceId(0);

        wb::OffsetTool offset(document);
        offset.activate();
        offset.hover(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
        check(offset.hoveredFace() == 0, "the face under the cursor is picked");
        check(!offset.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
              "the first offset click only selects the face");
        check(offset.hasFace(), "the face is ready to offset");

        check(offset.previewDistance(0.5), "a typed distance previews the offset");
        check(document.mesh().faceCount() == 1, "previewing adds no geometry");
        check(offset.previewLines().size() == 8, "the preview is the offset outline");

        check(offset.applyDistance(0.5), "a 0.5 outward offset commits");
        check(document.mesh().faceCount() == 2, "inner face plus one ring face, got " +
                                                    std::to_string(document.mesh().faceCount()));
        check(document.mesh().vertexCount() == 8, "four new corners, got " +
                                                      std::to_string(document.mesh().vertexCount()));
        check(near(area(document), 9.0, 1e-9), "the outer 3x3 region is 9, got " +
                                                    std::to_string(area(document)));
        check(document.mesh().faceId(0) == originalId, "the inner face keeps the original id");
        check(near(document.mesh().faceCenter(0).x, 1.0, 1e-9) &&
                  near(document.mesh().faceCenter(0).y, 1.0, 1e-9),
              "the inner face is centred");
        check(document.mesh().faceLoop(0).size() == 4, "the inner face is still a quad");
        checkValid(document, "after an outward offset");

        check(document.undo(), "an offset is one undo step");
        check(document.mesh().faceCount() == 1 && near(area(document), 4.0, 1e-9),
              "undo restores the single face");
    }

    // A plate with a rectangle drawn inside it is a ring plus the fill face.
    // That opening is covered, so it is not an outline of the surface: the
    // offset grows the plate and leaves the drawn face where it is.
    {
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(10.0, 0.0, 0.0),
                          wb::Vec3(10.0, 10.0, 0.0), wb::Vec3(0.0, 10.0, 0.0)});
        check(document.addFace({wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(6.0, 4.0, 0.0),
                                wb::Vec3(6.0, 6.0, 0.0), wb::Vec3(4.0, 6.0, 0.0)}),
              "a rectangle is drawn inside the plate");
        check(document.mesh().faceCount() == 2 && document.mesh().faceHasHoles(0),
              "the plate is a ring with the drawn fill");

        wb::OffsetTool offset(document);
        offset.activate();
        offset.hover(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
        check(offset.hoveredFace() == 0, "the ring is the face under the cursor");
        offset.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
        check(offset.applyDistance(0.5), "a plate with a filled opening offsets outward");
        check(document.mesh().faceCount() == 3, "one ring face is added, got " +
                                                    std::to_string(document.mesh().faceCount()));
        check(near(area(document), 121.0, 1e-9),
              "the plate covers 11x11 with the drawn square in place, got " +
                  std::to_string(area(document)));
        checkValid(document, "after offsetting a plate with a filled opening");
    }

    {
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

        wb::OffsetTool offset(document);
        offset.activate();
        offset.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
        check(offset.applyDistance(-0.5), "a negative offset moves inward");
        check(document.mesh().faceCount() == 2, "an inward offset also makes a ring");
        check(near(area(document), 4.0, 1e-9),
              "the ring and inner face still tile the original square, got " +
                  std::to_string(area(document)));

        bool oneByOne = false;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            const double side = glm::length(
                document.mesh().vertices()[document.mesh().faceLoop(face).front()].position -
                document.mesh().vertices()[document.mesh().faceLoop(face)[1]].position);
            if (document.mesh().faceLoop(face).size() == 4 && near(side, 1.0, 1e-9) &&
                near(document.mesh().faceCenter(face).x, 1.0, 1e-9))
                oneByOne = true;
        }
        check(oneByOne, "the inner face is 1 x 1");
        checkValid(document, "after an inward offset");
    }

    {
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

        const std::uint64_t revision = document.revision();
        wb::OffsetTool offset(document);
        offset.activate();
        offset.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
        check(!offset.applyDistance(-1.5), "an offset larger than the face is refused");
        check(document.mesh().faceCount() == 1, "a refused offset changes nothing");
        check(document.revision() == revision, "a refused offset records no revision");
    }

    // A face that is stitched to walls can be offset too: the ring shares the
    // old boundary with the walls, so the solid stays closed.
    {
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        check(document.extrudeFace(0, 1.0) >= 0, "the square is pulled into a box");

        wb::OffsetTool offset(document);
        offset.activate();
        offset.hover(queryAt(camera, document, wb::Vec3(1.0, 1.0, 1.0)));
        check(offset.hoveredFace() >= 0, "the box top is picked");
        offset.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 1.0)));
        check(offset.applyDistance(-0.25), "the box top offsets inward");
        check(document.mesh().faceCount() == 7, "six faces become seven, got " +
                                                     std::to_string(document.mesh().faceCount()));
        check(near(area(document), 16.0, 1e-9),
              "the top plane is retiled, not added to, got " +
                  std::to_string(area(document)));

        // The inner face plus the ring must tile the original 2 x 2 top exactly.
        // The ring is one face with an opening, so its triangles are what cover
        // the top plane.
        double topArea = 0.0;
        const wb::RenderMesh topRender = wb::triangulate(document.mesh());
        const auto& topPositions = topRender.trianglePositions;
        for (std::size_t i = 0; i + 8 < topPositions.size(); i += 9) {
            const wb::Vec3 a(topPositions[i], topPositions[i + 1], topPositions[i + 2]);
            const wb::Vec3 b(topPositions[i + 3], topPositions[i + 4], topPositions[i + 5]);
            const wb::Vec3 c(topPositions[i + 6], topPositions[i + 7], topPositions[i + 8]);
            if (!near(a.z, 1.0, 1e-9) || !near(b.z, 1.0, 1e-9) || !near(c.z, 1.0, 1e-9))
                continue;
            topArea += 0.5 * glm::length(glm::cross(b - a, c - a));
        }
        check(near(topArea, 4.0, 1e-9), "the top faces tile the original top, got " +
                                             std::to_string(topArea));
        checkValid(document, "after offsetting the top of a box");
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

/// Drill cuts a circular face through the whole solid; Fill Opening puts back
/// the circular face left behind when an extrusion is deleted.
void drillAndFillOpening()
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
    const auto topDisk = [](const wb::Document& document, const wb::Vec3& centre) {
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).z > 0.99 &&
                near(document.mesh().faceCenter(face).x, centre.x, 1e-9) &&
                near(document.mesh().faceCenter(face).y, centre.y, 1e-9) &&
                near(document.mesh().faceCenter(face).z, centre.z, 1e-9) &&
                document.mesh().faceLoop(face).size() == 24 &&
                !document.mesh().faceHasHoles(face))
                return face;
        }
        return -1;
    };

    // Drill through a box from a circle on its top.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                          wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
        check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
        check(document.addFace(circle(wb::Vec3(2.0, 2.0, 2.0), 0.8), false),
              "the circle is drawn on the box top");
        const int disk = topDisk(document, wb::Vec3(2.0, 2.0, 2.0));
        check(disk >= 0, "the circular face is found on the box top");
        wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
        check(document.drillFace(disk, &refusal) >= 0, "Drill cuts the circular face through");
        check(refusal == wb::PushPullRefusal::None, "Drill accepts the face");
        checkValid(document, "after drilling through a box");
        int holed = 0;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            const auto loops = document.mesh().faceLoops(face);
            if (loops.size() == 2) {
                ++holed;
                check(loops[1].size() == 24, "the drilled opening keeps the 24-segment circle");
            }
        }
        check(holed == 2, "the hole opens on both the top and bottom faces, got " +
                              std::to_string(holed));
        check(near(volume(document), 32.0 - 2.0 * ngonArea(0.8), 1e-9),
              "the drilled box loses the cylinder volume, got " +
                  std::to_string(volume(document)));
        check(document.undo(), "a drill is one undo step");
        checkValid(document, "after undoing Drill");
    }

    // Drill also works from the floor of a recess: push the circle in a
    // little, then Drill opens the rest of the way through.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                          wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
        check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
        check(document.addFace(circle(wb::Vec3(2.0, 2.0, 2.0), 0.8), false),
              "the circle is drawn on the box top");
        const int disk = topDisk(document, wb::Vec3(2.0, 2.0, 2.0));
        check(disk >= 0, "the circular face is found");
        check(document.extrudeFace(disk, -0.5) >= 0, "the circle is pushed in to make a recess");
        int floor = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).z > 0.99 &&
                near(document.mesh().faceCenter(face).x, 2.0, 1e-9) &&
                near(document.mesh().faceCenter(face).y, 2.0, 1e-9) &&
                near(document.mesh().faceCenter(face).z, 1.5, 1e-9) &&
                document.mesh().faceLoop(face).size() == 24 &&
                !document.mesh().faceHasHoles(face))
                floor = face;
        }
        check(floor >= 0, "the recess floor is the circular face at depth");
        wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
        check(document.drillFace(floor, &refusal) >= 0,
              "Drill cuts through from the recess floor");
        checkValid(document, "after drilling through from a recess floor");
        check(near(volume(document), 32.0 - 2.0 * ngonArea(0.8), 1e-9),
              "the recess plus drill makes one through tunnel, got " +
                  std::to_string(volume(document)));
        check(document.undo(), "drilling a recess floor is one undo step");
        checkValid(document, "after undoing the recess-floor drill");
    }

    // A line drawn across the face to find its midpoint, then a circle centred
    // on the line, then the line piece inside the circle deleted: the leftover
    // line outside touches the circle rim at two vertices, and Drill must still
    // be offered and cut through.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                          wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
        check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
        check(document.addEdge(wb::Vec3(0.0, 2.0, 2.0), wb::Vec3(4.0, 2.0, 2.0)),
              "the line across the top is drawn");
        check(document.addFace(circle(wb::Vec3(2.0, 2.0, 2.0), 0.8), false),
              "the circle is drawn on the line midpoint");
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceLoop(face).size() != 13) continue;
            check(!wb::faceBoundaryIsClosedCurve(document.mesh(), face),
                  "a half disk is not a closed curve");
        }
        wb::SelectionIds inside;
        for (int h = 0; h < document.mesh().halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = document.mesh().halfEdges()[static_cast<std::size_t>(h)];
            if (edge.next < 0 || (edge.twin >= 0 && edge.twin < h)) continue;
            const wb::Vec3 p =
                document.mesh().vertices()[static_cast<std::size_t>(edge.origin)].position;
            const wb::Vec3 q = document.mesh()
                                   .vertices()[static_cast<std::size_t>(
                                       document.mesh()
                                           .halfEdges()[static_cast<std::size_t>(edge.next)]
                                           .origin)]
                                   .position;
            if (std::abs(p.y - 2.0) > 1e-6 || std::abs(q.y - 2.0) > 1e-6) continue;
            if (std::abs(p.z - 2.0) > 1e-6 || std::abs(q.z - 2.0) > 1e-6) continue;
            if (std::abs(p.x - 2.0) > 0.8 + 1e-6 || std::abs(q.x - 2.0) > 0.8 + 1e-6) continue;
            inside.edges.push_back(document.mesh().edgeId(h));
        }
        check(inside.edges.size() == 1, "one line piece lies inside the circle, got " +
                                            std::to_string(inside.edges.size()));
        check(document.deleteEntities(inside, true), "the line inside the circle is deleted");
        const int disk = topDisk(document, wb::Vec3(2.0, 2.0, 2.0));
        check(disk >= 0, "the circular face is one full face again");
        check(wb::faceBoundaryIsClosedCurve(document.mesh(), disk),
              "the circle face with a line touching its rim is still a closed curve");
        wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
        check(document.drillFace(disk, &refusal) >= 0,
              "Drill cuts the circle with leftover lines on its rim");
        check(refusal == wb::PushPullRefusal::None, "Drill accepts the face with rim lines");
        checkValid(document, "after drilling the circle with leftover lines on its rim");
        check(near(volume(document), 32.0 - 2.0 * ngonArea(0.8), 1e-9),
              "the rim-line drill loses the cylinder volume, got " +
                  std::to_string(volume(document)));
        check(document.undo(), "the rim-line drill is one undo step");
        checkValid(document, "after undoing the rim-line drill");

        const int again = topDisk(document, wb::Vec3(2.0, 2.0, 2.0));
        check(again >= 0 && document.extrudeFace(again, -0.5) >= 0,
              "the touched circle is pushed in to make a recess");
        int floor = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).z > 0.99 &&
                near(document.mesh().faceCenter(face).x, 2.0, 1e-9) &&
                near(document.mesh().faceCenter(face).y, 2.0, 1e-9) &&
                near(document.mesh().faceCenter(face).z, 1.5, 1e-9) &&
                document.mesh().faceLoop(face).size() == 24 &&
                !document.mesh().faceHasHoles(face))
                floor = face;
        }
        check(floor >= 0, "the recess floor is the circular face at depth");
        check(wb::faceBoundaryIsClosedCurve(document.mesh(), floor),
              "the recess floor is still a closed curve");
        check(document.drillFace(floor, &refusal) >= 0,
              "Drill cuts through from the floor under a rim-touching line");
        checkValid(document, "after drilling the rim-touching recess floor");
        check(near(volume(document), 32.0 - 2.0 * ngonArea(0.8), 1e-9),
              "the rim-touching recess plus drill makes one through tunnel, got " +
                  std::to_string(volume(document)));
        check(document.undo(), "the rim-touching recess-floor drill is one undo step");
        checkValid(document, "after undoing the rim-touching recess-floor drill");
    }

    // Delete an extrusion, then fill the opening with Fill Opening.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                          wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
        check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
        check(document.addFace(circle(wb::Vec3(2.0, 2.0, 2.0), 0.8), false),
              "the circle is drawn on the box top");
        const int disk = topDisk(document, wb::Vec3(2.0, 2.0, 2.0));
        check(disk >= 0, "the circular face is found");
        check(document.extrudeFace(disk, 1.0) >= 0, "the circle is extruded upward");

        // The circle that was drawn is now covered by its fill face, so the
        // opening is not free and Fill Opening is not offered for it.
        int coveredRing = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceHasHoles(face) &&
                near(document.mesh().faceCenter(face).z, 2.0, 1e-9))
                coveredRing = face;
        }
        check(coveredRing >= 0 && !document.faceHasFreeOpening(coveredRing),
              "a filled opening is not free");

        // Remove the walls and cap of the extrusion together.
        wb::SelectionIds extrusion;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceCenter(face).z > 2.0 + 1e-6)
                extrusion.faces.push_back(document.mesh().faceId(face));
        }
        check(!extrusion.faces.empty(), "the extrusion has faces to delete");
        check(document.deleteEntities(extrusion, false), "the extrusion is deleted");
        int opening = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.faceHasFreeOpening(face)) opening = face;
        }
        check(opening >= 0, "the deleted extrusion leaves a free circular opening");
        check(document.fillOpenings(opening) >= 0, "Fill Opening closes the circular opening");
        check(document.mesh().faceCount() == 7,
              "the box has its top again, got " +
                  std::to_string(document.mesh().faceCount()));
        check(near(area(document), 64.0, 1e-6),
              "the box surface is closed again, got " + std::to_string(area(document)));
        checkValid(document, "after filling the opening");
        check(document.undo(), "Fill Opening is one undo step");
        bool stillOpen = false;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (document.faceHasFreeOpening(face)) stillOpen = true;
        check(stillOpen, "undo removes the restored face and leaves the opening");
    }

    // Drill still rebuilds a solid that has a non-manifold edge from another
    // piece touching it; the rebuild must not refuse because the whole mesh
    // carries a non-manifold edge elsewhere.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.04, 0.0, 0.0),
                          wb::Vec3(0.04, 0.04, 0.0), wb::Vec3(0.0, 0.04, 0.0)});
        check(document.extrudeFace(0, 0.1) >= 0, "the lower box is built");
        check(document.addEdge(wb::Vec3(0.0, 0.0, 0.06), wb::Vec3(0.04, 0.0, 0.06)),
              "the split line is drawn on the front face");
        int upper = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).y < -0.99 &&
                document.mesh().faceCenter(face).z > 0.07) {
                upper = face;
                break;
            }
        }
        check(upper >= 0 && document.extrudeFace(upper, 0.04, false) >= 0,
              "the overhang is built");
        check(document.addEdge(wb::Vec3(0.0, -0.04, 0.06), wb::Vec3(0.0, 0.0, 0.0)) &&
                  document.addEdge(wb::Vec3(0.04, -0.04, 0.06), wb::Vec3(0.04, 0.0, 0.0)) &&
                  document.addEdge(wb::Vec3(0.04, -0.04, 0.1), wb::Vec3(0.04, 0.04, 0.0)) &&
                  document.addEdge(wb::Vec3(0.0, -0.04, 0.1), wb::Vec3(0.0, 0.04, 0.0)),
              "the connecting lines leave non-manifold edges");
        bool nonManifold = false;
        for (int h = 0; h < document.mesh().halfEdgeCount(); ++h)
            if (document.mesh().isNonManifoldEdge(h)) nonManifold = true;
        check(nonManifold, "the model carries a non-manifold edge");
        check(document.addFace(circle(wb::Vec3(0.02, 0.02, 0.1), 0.005), false),
              "the circle is drawn on the lower box top");
        const int disk = topDisk(document, wb::Vec3(0.02, 0.02, 0.1));
        check(disk >= 0, "the circular face is found on the lower box top");
        wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
        check(document.drillFace(disk, &refusal) >= 0,
              "Drill cuts through a solid with a non-manifold edge elsewhere");
        check(refusal == wb::PushPullRefusal::None, "Drill accepts the non-manifold solid");
        checkValid(document, "after drilling a solid with a non-manifold edge");
        check(document.undo(), "the non-manifold drill is one undo step");
        checkValid(document, "after undoing the non-manifold drill");
    }

    // A router bit must refuse the rim of a circle: the wall beside it is a
    // curved surface, so the circular rim cannot take a straight profile.
    {
        wb::Document document;
        check(document.addFace(circle(wb::Vec3(0.0, 0.0, 0.0), 0.5), true),
              "the circle is drawn");
        check(document.extrudeFace(0, 2.0) >= 0, "the circle is pulled into a cylinder");
        int rim = -1;
        for (int h = 0; h < document.mesh().halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge =
                document.mesh().halfEdges()[static_cast<std::size_t>(h)];
            if (edge.face < 0 || edge.next < 0 || edge.twin < 0) continue;
            const int face = edge.face;
            if (document.mesh().faceNormal(face).z > 0.99 &&
                near(document.mesh().faceCenter(face).z, 2.0, 1e-9) &&
                document.mesh().faceLoop(face).size() == 24 &&
                !document.mesh().faceHasHoles(face)) {
                rim = h;
                break;
            }
        }
        check(rim >= 0, "a top rim edge of the cylinder is found");
        const wb::RouterBit cove{wb::RouterBitKind::Cove, 0.012, 0.006, 45.0, false};
        wb::RouterRefusal refusal = wb::RouterRefusal::None;
        check(document.mesh().routerEdge(rim, cove, &refusal) == -1,
              "the router refuses the circular rim");
        check(refusal == wb::RouterRefusal::CurvedEdge,
              "the circle rim refusal names the curved face");
        checkValid(document, "after refusing the circle rim router cut");
    }
}

/// Push/pull snaps its distance onto the plane of the face under the cursor.
void pushPullToFace()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    check(document.extrudeFace(0, 2.0) >= 0, "the rectangle is pulled into a box");

    // A small reference face one metre outside the y = 0 wall, off to the side so
    // it does not block the wall when the wall is selected.
    check(document.addFace({wb::Vec3(2.5, -1.0, 1.0), wb::Vec3(3.0, -1.0, 1.0),
                            wb::Vec3(3.0, -1.0, 1.5), wb::Vec3(2.5, -1.0, 1.5)}),
          "a reference face exists at y = -1");

    wb::PushPullTool tool(document);
    tool.activate();
    tool.hover(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.5)));
    check(tool.hoveredFace() >= 0, "the near wall is picked");
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.5))),
          "the first click selects the wall");
    check(tool.hasFace(), "a face is active for pushing");

    const wb::InferQuery target = queryAt(camera, document, wb::Vec3(2.75, -1.0, 1.25));
    tool.hover(target);
    check(tool.targetFace() >= 0, "the reference face is under the cursor");
    check(near(tool.offset(), 1.0, 1e-6),
          "the distance reaches the reference plane, got " + std::to_string(tool.offset()));

    // Pointing away from the target must restore the free cursor distance,
    // not continue from the target plane and leave the preview off the pointer.
    const wb::InferQuery away = queryAtScreen(camera, document, glm::dvec2(40.0, 40.0));
    wb::PushPullTool freeTool(document);
    freeTool.activate();
    freeTool.hover(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.5)));
    check(!freeTool.click(queryAt(camera, document, wb::Vec3(0.5, 0.0, 0.5))),
          "the free reference drag selects the wall");
    freeTool.hover(away);
    check(freeTool.targetFace() < 0, "the away cursor is not over a face");
    const double freeAway = freeTool.offset();
    tool.hover(away);
    check(tool.targetFace() < 0, "moving away clears the target face");
    check(near(tool.offset(), freeAway, 1e-4),
          "leaving a target returns to the cursor distance, got " +
              std::to_string(tool.offset()) + " against " + std::to_string(freeAway));
    tool.hover(target);
    check(tool.targetFace() >= 0 && near(tool.offset(), 1.0, 1e-6),
          "returning to the target snaps to its plane again");

    check(tool.click(target), "clicking pushes the wall onto that plane");

    // The box wall (a Y-facing quad centred at x = 1, z = 1) is the one that
    // moved; the reference face is elsewhere and must be ignored.
    const auto wallY = [&document]() {
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (std::abs(document.mesh().faceNormal(face).y) < 0.99) continue;
            const wb::Vec3 centre = document.mesh().faceCenter(face);
            if (near(centre.x, 1.0, 1e-6) && near(centre.z, 1.0, 1e-6)) return centre.y;
        }
        return 1e9;
    };

    check(near(wallY(), -1.0, 1e-6),
          "the wall moved one metre outward, at y " + std::to_string(wallY()));
    check(document.mesh().faceCount() == 7, "pushing to a face adds no geometry, got " +
                                                std::to_string(document.mesh().faceCount()));
    checkValid(document, "after push/pull to a face");

    check(document.undo(), "push/pull to a face is one undo step");
    check(near(wallY(), 0.0, 1e-9), "undo puts the wall back");
}

/// A tilted face is not a landing plane for a push/pull, and crossing it must
/// not move the preview away from the pointer.
void pushPullIgnoresNonParallelFaces()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
    check(document.addFace({wb::Vec3(4.0, 0.0, 0.5), wb::Vec3(5.0, 0.0, 0.8),
                            wb::Vec3(5.0, 1.0, 1.4), wb::Vec3(4.0, 1.0, 1.1)}),
          "a tilted reference face exists");

    int top = -1;
    int tilted = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 normal = document.mesh().faceNormal(face);
        if (normal.z > 0.99 && document.mesh().faceCenter(face).z > 1.9) top = face;
        if (normal.z > 0.3 && normal.z < 0.95) tilted = face;
    }
    check(top >= 0 && tilted >= 0, "the box top and tilted face are found");

    const wb::Vec3 centre = document.mesh().faceCenter(top);
    const wb::Vec3 normal = document.mesh().faceNormal(top);
    glm::dvec2 start{0.0};
    glm::dvec2 lifted{0.0};
    check(camera.project(centre, start), "the box top projects");
    check(camera.project(centre + normal, lifted), "the normal projects");
    glm::dvec2 axis = lifted - start;
    axis /= glm::length(axis);

    wb::PushPullTool tool(document);
    tool.activate();
    tool.hover(queryAtScreen(camera, document, start));
    check(!tool.click(queryAtScreen(camera, document, start)), "the top is selected");
    for (int px = 1; px <= 60; ++px)
        tool.hover(queryAtScreen(camera, document, start + axis * static_cast<double>(px)));
    const double freeAt60 = tool.offset();

    glm::dvec2 tiltScreen{0.0};
    check(camera.project(document.mesh().faceCenter(tilted), tiltScreen),
          "the tilted face projects");
    tool.hover(queryAtScreen(camera, document, tiltScreen));
    check(tool.targetFace() < 0, "a tilted face is not a push/pull target");
    tool.hover(queryAtScreen(camera, document, start + axis * 60.0));
    check(tool.targetFace() < 0, "the normal drag has no target");
    check(near(tool.offset(), freeAt60, 1e-4),
          "crossing a tilted face leaves the free distance alone, got " +
              std::to_string(tool.offset()) + " against " + std::to_string(freeAt60));
}

/// The pull tracks the pointer through perspective: moving the cursor along the
/// normal's projected line keeps the preview point under the cursor instead of
/// running ahead or lagging as the moving face changes depth.
void pushPullTracksThePointerInPerspective()
{
    wb::Document document;
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
    Camera camera = testCamera();
    camera.setDistance(6.0);

    int top = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).z > 0.99) top = face;
    }
    check(top >= 0, "the box has a top face");
    const wb::Vec3 centre = document.mesh().faceCenter(top);
    const wb::Vec3 normal = document.mesh().faceNormal(top);
    glm::dvec2 start{0.0};
    glm::dvec2 lifted{0.0};
    check(camera.project(centre, start), "the face centre projects");
    check(camera.project(centre + normal, lifted), "the normal projects");
    glm::dvec2 axis = lifted - start;
    axis /= glm::length(axis);

    wb::PushPullTool tool(document);
    tool.activate();
    tool.hover(queryAtScreen(camera, document, start));
    check(!tool.click(queryAtScreen(camera, document, start)), "the top is selected");

    double worst = 0.0;
    for (int px = 1; px <= 160; ++px) {
        const glm::dvec2 cursor = start + axis * static_cast<double>(px);
        tool.hover(queryAtScreen(camera, document, cursor));
        const wb::Vec3 preview = centre + normal * tool.offset();
        glm::dvec2 projected{0.0};
        check(camera.project(preview, projected), "the preview point projects");
        worst = std::max(worst, glm::distance(projected, cursor));
    }
    check(worst < 0.25, "the preview stays under the pointer, worst error " +
                           std::to_string(worst) + " px");
}

/// A pan drag moves the pointer across the view as well as moving the camera.
/// The camera gesture must not be measured as push/pull input, and anchoring
/// the pan on the preview keeps the face under the pointer so the next drag is
/// still precise.
void pushPullIgnoresCameraPanDrag()
{
    wb::Document document;
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
    Camera camera = testCamera();
    camera.setViewport(1000, 800);
    camera.setTarget(wb::Vec3(1.0, 1.0, 1.0));
    camera.setDistance(6.0);
    // Preferences can slow or invert ordinary panning; the live pull still
    // follows the pointer one-to-one while a pan is anchored on its preview.
    camera.setPanSpeed(0.85);
    camera.setInvertPan(true);

    int top = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).z > 0.99) top = face;
    }
    check(top >= 0, "the box has a top face");
    const wb::Vec3 centre = document.mesh().faceCenter(top);
    const wb::Vec3 normal = document.mesh().faceNormal(top);
    glm::dvec2 start{0.0};
    glm::dvec2 lifted{0.0};
    check(camera.project(centre, start), "the face centre projects");
    check(camera.project(centre + normal, lifted), "the normal projects");
    const glm::dvec2 axis = glm::normalize(lifted - start);

    wb::PushPullTool tool(document);
    tool.activate();
    tool.hover(queryAtScreen(camera, document, start));
    check(!tool.click(queryAtScreen(camera, document, start)), "the top is selected");
    glm::dvec2 cursor = start;
    for (int px = 1; px <= 80; ++px) {
        cursor += axis;
        tool.hover(queryAtScreen(camera, document, cursor));
    }
    const double beforePan = tool.offset();
    wb::Vec3 preview;
    check(tool.previewPoint(&preview), "the live pull exposes its preview point");
    glm::dvec2 projected{0.0};
    check(camera.project(preview, projected), "the preview point projects");
    check(glm::distance(projected, cursor) < 0.1, "the preview starts under the pointer");

    // Shift+middle drag upward: the camera pans and the pointer moves four
    // pixels per step. The pull distance must stay put and the preview must
    // stay with the pointer.
    for (int step = 0; step < 15; ++step) {
        const double dx = 0.0;
        const double dy = -4.0;
        wb::Vec3 anchor;
        check(tool.previewPoint(&anchor), "the pan has a preview anchor");
        camera.pan(dx, dy, &anchor);
        cursor += glm::dvec2(dx, dy);
        wb::InferQuery panQuery = queryAtScreen(camera, document, cursor);
        panQuery.cameraGesture = true;
        tool.hover(panQuery);
        check(near(tool.offset(), beforePan, 1e-12),
              "panning the camera leaves the pull distance alone, got " +
                  std::to_string(tool.offset()) + " against " + std::to_string(beforePan));
        check(tool.previewPoint(&preview), "the preview point survives the pan");
        check(camera.project(preview, projected), "the pan preview projects");
        check(glm::distance(projected, cursor) < 0.1,
              "anchoring the pan keeps the preview under the pointer, error " +
                  std::to_string(glm::distance(projected, cursor)) + " px");
    }

    // The first ordinary pointer move after the pan resumes from the new
    // pointer position and stays under it.
    check(camera.project(preview, start), "the preview projects for the resumed axis");
    check(camera.project(preview + normal * 0.02, lifted), "a small normal step projects");
    const glm::dvec2 resumedAxis = glm::normalize(lifted - start);
    for (int px = 1; px <= 20; ++px) {
        cursor += resumedAxis;
        tool.hover(queryAtScreen(camera, document, cursor));
    }
    check(tool.offset() > beforePan + 1e-4,
          "dragging resumes outward after the pan, got " + std::to_string(tool.offset()));
    check(tool.previewPoint(&preview), "the resumed pull exposes its preview point");
    check(camera.project(preview, projected), "the resumed preview projects");
    check(glm::distance(projected, cursor) < 0.1,
          "the resumed pull tracks the pointer again, error " +
              std::to_string(glm::distance(projected, cursor)) + " px");
}

/// An orbit drag turns the camera and moves the pointer at the same time. The
/// pull keeps its distance, the preview follows the pointer at the new view, and
/// the next drag step carries on from there rather than from an old screen axis.
void pushPullTracksThePointerAfterAnOrbit()
{
    wb::Document document;
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
    Camera camera = testCamera();
    camera.setViewport(1000, 800);
    camera.setTarget(wb::Vec3(1.0, 1.0, 1.0));
    camera.setDistance(6.0);

    int top = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        if (document.mesh().faceNormal(face).z > 0.99) top = face;
    check(top >= 0, "the box has a top face");
    const wb::Vec3 centre = document.mesh().faceCenter(top);
    const wb::Vec3 normal = document.mesh().faceNormal(top);
    glm::dvec2 start{0.0};
    glm::dvec2 lifted{0.0};
    check(camera.project(centre, start), "the face centre projects");
    check(camera.project(centre + normal, lifted), "the normal projects");
    const glm::dvec2 axis = glm::normalize(lifted - start);

    wb::PushPullTool tool(document);
    tool.activate();
    tool.hover(queryAtScreen(camera, document, start));
    check(!tool.click(queryAtScreen(camera, document, start)), "the top is selected");
    glm::dvec2 cursor = start;
    for (int px = 1; px <= 80; ++px) {
        cursor += axis;
        tool.hover(queryAtScreen(camera, document, cursor));
    }
    const double beforeOrbit = tool.offset();

    // Middle-drag orbit: the camera turns and the pointer moves by the drag.
    const glm::dvec2 orbitDelta(30.0, -20.0);
    camera.orbit(orbitDelta.x, orbitDelta.y);
    cursor += orbitDelta;
    wb::InferQuery orbitQuery = queryAtScreen(camera, document, cursor);
    orbitQuery.cameraGesture = true;
    tool.hover(orbitQuery);
    check(near(tool.offset(), beforeOrbit, 1e-12),
          "the orbit leaves the pull distance alone, got " +
              std::to_string(tool.offset()) + " against " + std::to_string(beforeOrbit));
    wb::Vec3 preview;
    check(tool.previewPoint(&preview), "the pull survives the orbit");
    glm::dvec2 projected{0.0};
    check(camera.project(preview, projected), "the preview projects after the orbit");
    check(glm::distance(projected, cursor) < 0.1,
          "the orbit keeps the preview under the pointer, error " +
              std::to_string(glm::distance(projected, cursor)) + " px");

    // The next ordinary step uses the new view's normal direction and stays on
    // the pointer, with no leftover gap from the camera gesture.
    glm::dvec2 resumedStart{0.0};
    glm::dvec2 resumedLift{0.0};
    check(camera.project(preview, resumedStart), "the preview projects for the new axis");
    check(camera.project(preview + normal * 0.02, resumedLift), "a new normal step projects");
    const glm::dvec2 resumedAxis = glm::normalize(resumedLift - resumedStart);
    for (int px = 1; px <= 20; ++px) {
        cursor += resumedAxis;
        tool.hover(queryAtScreen(camera, document, cursor));
    }
    check(tool.offset() > beforeOrbit + 1e-4,
          "dragging resumes outward after the orbit, got " + std::to_string(tool.offset()));
    check(tool.previewPoint(&preview), "the resumed pull exposes its preview point");
    check(camera.project(preview, projected), "the resumed preview projects");
    check(glm::distance(projected, cursor) < 0.1,
          "the resumed pull tracks the pointer again, error " +
              std::to_string(glm::distance(projected, cursor)) + " px");
}

/// A pointer step across the normal's screen line asks for the same distance,
/// but the preview still follows the pointer there instead of being left beside
/// it. The measurement line itself stays path-independent.
void pushPullFollowsSidewaysPointerMotion()
{
    wb::Document document;
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
    Camera camera = testCamera();
    camera.setDistance(6.0);

    int top = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        if (document.mesh().faceNormal(face).z > 0.99) top = face;
    check(top >= 0, "the box has a top face");
    const wb::Vec3 centre = document.mesh().faceCenter(top);
    const wb::Vec3 normal = document.mesh().faceNormal(top);
    glm::dvec2 start{0.0};
    glm::dvec2 lifted{0.0};
    check(camera.project(centre, start), "the face centre projects");
    check(camera.project(centre + normal, lifted), "the normal projects");
    const glm::dvec2 axis = glm::normalize(lifted - start);
    const glm::dvec2 sideways(-axis.y, axis.x);

    wb::PushPullTool tool(document);
    tool.activate();
    tool.hover(queryAtScreen(camera, document, start));
    check(!tool.click(queryAtScreen(camera, document, start)), "the top is selected");
    glm::dvec2 cursor = start;
    for (int px = 1; px <= 60; ++px) {
        cursor += axis;
        tool.hover(queryAtScreen(camera, document, cursor));
    }
    const double pulled = tool.offset();
    for (int px = 1; px <= 40; ++px) {
        cursor += sideways;
        tool.hover(queryAtScreen(camera, document, cursor));
    }
    check(near(tool.offset(), pulled, 1e-12),
          "sideways pointer motion asks for the same distance, at " +
              std::to_string(tool.offset()) + " against " + std::to_string(pulled));
    wb::Vec3 preview;
    check(tool.previewPoint(&preview), "the sideways pull exposes its preview point");
    glm::dvec2 projected{0.0};
    check(camera.project(preview, projected), "the sideways preview projects");
    check(glm::distance(projected, cursor) < 0.1,
          "the preview follows the pointer sideways, error " +
              std::to_string(glm::distance(projected, cursor)) + " px");

    for (int px = 1; px <= 20; ++px) {
        cursor += axis;
        tool.hover(queryAtScreen(camera, document, cursor));
    }
    check(tool.offset() > pulled + 1e-4,
          "a normal step after sideway motion still pulls, got " + std::to_string(tool.offset()));
    check(tool.previewPoint(&preview), "the continued pull exposes its preview point");
    check(camera.project(preview, projected), "the continued preview projects");
    check(glm::distance(projected, cursor) < 0.1,
          "the continued pull stays on the pointer, error " +
              std::to_string(glm::distance(projected, cursor)) + " px");
}

/// Non-uniform scale works on an axis-aligned face and is refused when world-axis
/// scaling would bend a tilted face.
void nonUniformScale()
{
    const double pi = 3.14159265358979323846;

    {
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

        wb::ScaleTool scale(document);
        scale.activate();
        scale.setSelection({0}, {}, {});
        scale.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
        check(scale.applyFactors(wb::Vec3(2.0, 1.0, 1.0)), "x-only scaling commits");
        check(near(area(document), 8.0, 1e-9), "doubling x doubles the area, got " +
                                                    std::to_string(area(document)));
        checkValid(document, "after an x-only scale");
    }

    {
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

        // Tilt the face out of the ground plane, then scale along two axes: an
        // affine map keeps every planar face planar, so this is allowed and the
        // mesh must stay valid.
        check(document.rotateVertices({0, 1, 2, 3}, wb::Vec3(0.0), wb::Vec3(1.0, 0.0, 0.0),
                                      pi / 4.0),
              "the face is tilted about X");

        wb::ScaleTool scale(document);
        scale.activate();
        scale.setSelection({0}, {}, {});
        scale.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
        check(scale.applyFactors(wb::Vec3(2.0, 1.0, 1.0)),
              "per-axis scaling of a tilted face commits");
        check(document.mesh().faceCount() == 1, "scaling adds no geometry");
        checkValid(document, "after a per-axis scale of a tilted face");

        const std::uint64_t revision = document.revision();
        check(!document.scaleVertices({0, 1, 2, 3}, wb::Vec3(0.0), wb::Vec3(1.0, 0.0, 1.0)),
              "a zero factor is refused");
        check(document.revision() == revision, "a refused scale records nothing");
    }
}

/// Rotate and Scale work on the same selection machinery as Move, keep faces
/// planar, and each edit is one undo step.
void rotateAndScaleSelection()
{
    const double pi = 3.14159265358979323846;

    {
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});

        wb::RotateTool rotate(document);
        rotate.activate();
        rotate.setSelection({0}, {}, {});
        check(rotate.faces().size() == 1, "Rotate receives the selected face");

        check(!rotate.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
              "the first rotate click only sets the pivot");
        check(rotate.hasPivot(), "the pivot is held");

        // The angle snaps to a quarter turn while the pointer is near one, and
        // turns freely everywhere in between, so ordinary turning stays smooth.
        rotate.hover(queryAt(camera, document, wb::Vec3(0.03, 2.0, 0.0)));
        check(near(rotate.angle(), pi / 2.0, 1e-9),
              "an angle just short of a quarter turn snaps to it, got " +
                  std::to_string(rotate.angle() * 180.0 / pi) + " degrees");
        rotate.hover(queryAt(camera, document, wb::Vec3(-2.0, 0.05, 0.0)));
        check(near(std::abs(rotate.angle()), pi, 1e-9),
              "an angle just short of a half turn snaps to it, got " +
                  std::to_string(rotate.angle() * 180.0 / pi) + " degrees");
        rotate.hover(queryAt(camera, document, wb::Vec3(0.37, 2.0, 0.0)));
        check(!near(rotate.angle(), pi / 2.0, 1e-9),
              "an angle below a quarter turn is left alone, got " +
                  std::to_string(rotate.angle() * 180.0 / pi) + " degrees");
        rotate.hover(queryAt(camera, document, wb::Vec3(0.55, 1.92, 0.0)));
        check(!near(rotate.angle(), 75.0 * pi / 180.0, 1e-9) &&
                  !near(rotate.angle(), pi / 2.0, 1e-9),
              "a step the tool no longer takes is left free, got " +
                  std::to_string(rotate.angle() * 180.0 / pi) + " degrees");

        check(rotate.applyAngle(pi / 2.0), "a quarter turn rotates the face");

        // (2,0) turns to (0,2) about the origin, and the face stays a face.
        bool found = false;
        for (const wb::Vertex& vertex : document.mesh().vertices()) {
            if (near(vertex.position.x, 0.0, 1e-9) && near(vertex.position.y, 2.0, 1e-9))
                found = true;
        }
        check(found, "the rotated corner ended up on +Y");
        check(document.mesh().faceCount() == 1, "rotating adds no geometry");
        check(near(area(document), 2.0, 1e-9), "rotating preserves the area");
        checkValid(document, "after a rotation");

        check(document.undo(), "a rotation is one undo step");
        check(near(area(document), 2.0, 1e-9) &&
                  near(document.mesh().vertices()[1].position.x, 2.0, 1e-9),
              "undo puts the face back");
    }

    // The edge under the pivot sets the axis, so a face can be turned out of
    // the ground plane.
    {
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});

        wb::RotateTool rotate(document);
        rotate.activate();
        rotate.setSelection({0}, {}, {});
        // Pivot on the X-running bottom edge: the axis is that edge's direction.
        check(!rotate.click(queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.0))),
              "the pivot click on an edge only sets the pivot");
        check(near(rotate.axis().x, 1.0, 1e-9), "the edge sets the rotation axis");
        check(rotate.applyAngle(pi / 2.0), "the face turns about the edge");

        bool lifted = false;
        for (const wb::Vertex& vertex : document.mesh().vertices()) {
            if (near(vertex.position.y, 0.0, 1e-9) && near(vertex.position.z, 1.0, 1e-6))
                lifted = true;
        }
        check(lifted, "a quarter turn about X lifts the far edge vertically");
        check(document.mesh().faceCount() == 1, "rotating about an edge adds no geometry");
        check(near(area(document), 2.0, 1e-9), "the area is unchanged");
        checkValid(document, "after rotating about an edge");
    }

    {
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

        wb::ScaleTool scale(document);
        scale.activate();
        scale.setSelection({0}, {}, {});
        check(!scale.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
              "the first scale click sets the pivot");
        check(!scale.click(queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.0))),
              "the second scale click sets the reference distance");
        check(scale.hasReference(), "the reference size is held");
        check(scale.applyFactor(2.0), "a typed factor scales the face");

        check(near(area(document), 16.0, 1e-9), "doubling both sides quadruples the area, got " +
                                                     std::to_string(area(document)));
        check(document.mesh().faceCount() == 1, "scaling adds no geometry");
        checkValid(document, "after a scale");

        check(document.undo(), "a scale is one undo step");
        check(near(area(document), 4.0, 1e-9), "undo restores the original size");
    }
}

void tapeMeasureLeavesAGuide()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::TapeMeasureTool tape(document);
    tape.activate();
    check(!tape.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "the first tape click only sets the start");
    check(tape.hasStart(), "the start point is held");

    tape.hover(queryAt(camera, document, wb::Vec3(3.0, 4.0, 0.0)));
    check(near(tape.distance(), 5.0, 1e-6), "the live distance is 3-4-5, got " +
                                                std::to_string(tape.distance()));

    check(tape.click(queryAt(camera, document, wb::Vec3(3.0, 4.0, 0.0))),
          "the second click leaves a guide");
    check(document.guides().size() == 1, "one guide exists");
    check(near(tape.measured(), 5.0, 1e-3), "the measurement is kept, got " +
                                                std::to_string(tape.measured()));
    check(document.mesh().faceCount() == 0, "a guide is not mesh geometry");
    check(!tape.hasSpan(), "a plain second click leaves nothing pending");
    check(std::string(tape.prompt(wb::Unit::Millimeter).text).find("next start point") !=
              std::string::npos,
          "a plain measurement asks for the next start point");

    check(document.undo(), "the guide is undoable");
    check(document.guides().empty(), "undo removes the guide");

    // Guides are not mesh edges, but the eraser still removes them.
    check(document.redo(), "redo brings the guide back");
    wb::EraserTool eraser(document);
    eraser.activate();
    eraser.hover(queryAt(camera, document, wb::Vec3(1.5, 2.0, 0.0)));
    check(eraser.hoveredGuide() == 0, "the guide under the cursor is picked");
    check(eraser.click(queryAt(camera, document, wb::Vec3(1.5, 2.0, 0.0))),
          "clicking erases the guide");
    check(document.guides().empty(), "the guide is gone");
}

void tapeMeasurePlacesADimension()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::TapeMeasureTool tape(document);
    tape.activate();
    tape.setKeepDimension(true);
    tape.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
    tape.hover(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0)));
    check(tape.click(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0))),
          "the second tape click leaves a guide");
    check(tape.hasSpan(), "Ctrl holds the measured span for a dimension");

    // On the span there is no clearance for a dimension line, so a click there
    // must not stack a second annotation on the guide.
    tape.hover(queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.0)));
    check(!tape.dimensionPlaceable(), "a cursor on the span places nothing");

    tape.hover(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
    check(tape.dimensionPlaceable(), "a cursor off the span lifts a dimension");
    const wb::Vec3 offset = tape.dimensionOffset();
    check(std::abs(glm::dot(offset, wb::Vec3(2.0, 0.0, 0.0))) < 1e-6,
          "the lift is perpendicular to the span");
    check(near(glm::length(offset), 1.0, 1e-6), "the lift follows the cursor, got " +
                                                     std::to_string(glm::length(offset)));

    check(tape.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the click places the dimension");
    check(!tape.hasSpan(), "the pending span is done");
    check(document.dimensions().size() == 1, "one dimension exists");
    check(document.guides().size() == 1, "the guide the measurement came from is still there");

    if (document.dimensions().size() == 1) {
        const wb::Dimension& dimension = document.dimensions().front();
        check(near(dimension.length(), 2.0, 1e-6), "the dimension measures the span, got " +
                                                        std::to_string(dimension.length()));
        // The value is formatted when it is drawn, not stored: the annotation is
        // the same geometry in either unit and only the readout changes.
        check(wb::formatLength(dimension.length(), wb::Unit::Millimeter) == "2000 mm",
              "the dimension reads in millimetres");
        check(wb::formatLength(dimension.length(), wb::Unit::Inch) !=
                  wb::formatLength(dimension.length(), wb::Unit::Millimeter),
              "changing the unit changes the readout");
        check(near(dimension.a.x, 0.0) && near(dimension.a.z, 0.0) &&
                  near(dimension.b.x, 2.0) && near(dimension.b.z, 0.0),
              "the unit change does not move the anchors");
    }

    check(document.undo(), "placing the dimension is one undo step");
    check(document.dimensions().empty(), "undo removes the dimension");
    check(document.guides().size() == 1, "undo leaves the guide");
    check(document.redo(), "redo brings the dimension back");

    wb::SelectTool select(document);
    select.activate();
    check(select.selectDimension(0, false), "a dimension can be selected");
    check(document.selection().dimensions.size() == 1 &&
              document.selection().dimensions.front() == 0,
          "the dimension is the selection");
    check(!select.selectDimension(0, false), "selecting it again changes nothing");
    check(document.deleteSelection(), "Delete removes the selected dimension");
    check(document.dimensions().empty(), "the dimension is gone");
    check(document.undo(), "the delete is one undo step");
    check(document.dimensions().size() == 1, "undo brings the dimension back");

    // The eraser takes the annotation and leaves the geometry it measured.
    wb::EraserTool eraser(document);
    eraser.activate();
    eraser.hover(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
    check(eraser.hoveredDimension() == 0, "the dimension under the cursor is picked");
    check(eraser.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "clicking erases the dimension");
    check(document.dimensions().empty(), "the erased dimension is gone");
    check(document.guides().size() == 1, "erasing a dimension leaves its guide");

    // A click back on the span starts the next measurement rather than being
    // swallowed by the pending dimension.
    tape.activate();
    tape.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
    tape.hover(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0)));
    check(tape.click(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0))),
          "a second guide is measured");
    tape.hover(queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.0)));
    check(!tape.dimensionPlaceable(), "on the line there is no dimension to place");
    check(!tape.click(queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.0))),
          "a click on the span starts a new measurement");
    check(tape.hasStart() && !tape.hasSpan(), "the click holds the new start point");

    // A level view has no ground under the cursor; the lift is taken in the
    // plane facing the camera, so a dimension can still be placed there.
    {
        wb::Document empty;
        Camera level = testCamera();
        level.orbit(0.0, -116.35528346628864);
        level.setTarget(wb::Vec3(0.0, 0.0, 1.0));

        wb::TapeMeasureTool side(empty);
        side.activate();
        side.setKeepDimension(true);
        side.click(queryAt(level, empty, wb::Vec3(0.0, 0.0, 1.0)));
        side.hover(queryAt(level, empty, wb::Vec3(2.0, 0.0, 1.0)));
        check(side.click(queryAt(level, empty, wb::Vec3(2.0, 0.0, 1.0))),
              "a level view measures a span");
        side.hover(queryAt(level, empty, wb::Vec3(1.0, 2.0, 2.0)));
        check(side.dimensionPlaceable(),
              "a level view with no ground still gives the lift a plane");
        check(std::abs(glm::dot(side.dimensionOffset(), wb::Vec3(2.0, 0.0, 0.0))) < 1e-6,
              "the level view's lift is still perpendicular to the span");
    }
}

void dimensionsCanBeEdited()
{
    wb::Document document;
    Camera camera = testCamera();
    check(document.addDimension(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                               wb::Vec3(0.0, 1.0, 0.0)),
          "a dimension is placed");

    wb::DimensionEditTool edit(document);
    check(edit.begin(0, wb::DimensionEditTool::Part::Line), "the line can be grabbed");
    check(edit.active() && edit.index() == 0, "the drag is active on the dimension");

    // Pulled 2 m off the span; the anchors do not move.
    check(edit.hover(queryAt(camera, document, wb::Vec3(1.0, 2.0, 0.0))),
          "moving across the span changes the candidate");
    check(near(edit.candidate().offset.y, 2.0, 1e-6), "the candidate is 2 m out, got " +
                                                          std::to_string(edit.candidate().offset.y));
    check(near(edit.candidate().a.x, 0.0) && near(edit.candidate().b.x, 2.0),
          "the anchors stay put");
    check(near(edit.candidate().length(), 2.0), "the span is unchanged");

    // On the span there is nothing to lift: the line keeps the lift it had.
    const wb::Vec3 held = edit.candidate().offset;
    edit.hover(queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.0)));
    check(near(edit.candidate().offset.y, held.y, 1e-9),
          "the line cannot be laid back on the span");

    check(edit.commit(), "the drag commits");
    check(!edit.active(), "the drag is over");
    check(near(document.dimensions()[0].offset.y, 2.0, 1e-6), "the lift is stored");
    check(document.undo(), "moving the line is one undo step");
    check(near(document.dimensions()[0].offset.y, 1.0, 1e-6), "undo restores the old lift");
    check(document.redo(), "redo moves it again");

    // Re-anchor the far end: the span grows and the line stays across it with
    // the clearance it had.
    check(edit.begin(0, wb::DimensionEditTool::Part::AnchorB), "the far end can be grabbed");
    check(edit.hover(queryAt(camera, document, wb::Vec3(3.0, 0.0, 0.0))),
          "the end follows a point on the ground");
    check(near(edit.candidate().b.x, 3.0, 1e-6), "the far anchor moved, got " +
                                                    std::to_string(edit.candidate().b.x));
    check(near(edit.candidate().a.x, 0.0), "the near anchor stayed");
    const wb::Vec3 span = edit.candidate().b - edit.candidate().a;
    check(std::abs(glm::dot(edit.candidate().offset, span)) < 1e-6,
          "the lift is still across the new span");
    check(near(glm::length(edit.candidate().offset), 2.0, 1e-6),
          "the line keeps its clearance from the span");
    check(edit.commit(), "the re-anchor commits");
    check(near(document.dimensions()[0].b.x, 3.0, 1e-6), "the new end is stored");
    check(document.undo(), "a re-anchor is one undo step");
    check(near(document.dimensions()[0].b.x, 2.0, 1e-6), "undo restores the old end");

    // An end cannot be collapsed onto the other one.
    check(edit.begin(0, wb::DimensionEditTool::Part::AnchorB), "the end can be grabbed again");
    check(!edit.hover(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "dropping the end on the other one changes nothing");
    check(!edit.commit(), "a degenerate re-anchor does not commit");
    check(near(document.dimensions()[0].b.x, 2.0, 1e-6), "the dimension is untouched");

    check(!edit.begin(4, wb::DimensionEditTool::Part::Line),
          "an unknown dimension cannot be grabbed");
    check(!edit.begin(0, wb::DimensionEditTool::Part::None), "a grab needs a part");
}

void protractorReadsAnglesInThePlane()
{
    constexpr double kPi = 3.14159265358979323846;
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

    wb::ProtractorTool protractor(document);
    protractor.activate();
    const auto revision = document.revision();

    check(!protractor.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "the first protractor click only sets the corner");
    check(protractor.hasPivot(), "the corner is held");
    check(near(protractor.normal().z, 1.0, 1e-9),
          "the angle is measured in the face's own plane");

    check(!protractor.click(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0))),
          "the second protractor click sets the first edge");
    check(protractor.hasBase(), "the first edge is held");

    protractor.hover(queryAt(camera, document, wb::Vec3(0.0, 2.0, 0.0)));
    check(near(protractor.angle(), kPi / 2.0, 1e-6),
          "a right angle reads ninety degrees, got " +
              std::to_string(protractor.angle() * 180.0 / kPi));
    check(!protractor.previewLines().empty(), "the arc is previewed while measuring");
    check(document.revision() == revision, "reading an angle does not edit the document");

    check(protractor.click(queryAt(camera, document, wb::Vec3(0.0, 2.0, 0.0))),
          "the third click finishes the reading and leaves a guide");
    check(!protractor.hasPivot() && !protractor.hasBase(),
          "finishing drops the pending angle");
    check(near(protractor.measured(), kPi / 2.0, 1e-6), "the finished reading is kept");
    check(protractor.prompt(wb::Unit::Millimeter).first.find("90") != std::string::npos,
          "the status line keeps the reading in degrees");

    check(document.guides().size() == 1, "one angle guide is left");
    if (document.guides().size() == 1) {
        const wb::Segment& guide = document.guides()[0];
        check(guide.dotted, "the angle guide is drawn dotted");
        check(near(glm::distance(guide.a, guide.b), 2.0, 1e-9),
              "the guide runs the length of the first edge");
        check(near(guide.b.x, 0.0, 1e-9) && near(guide.b.y, 2.0, 1e-9),
              "the guide follows the measured direction");
    }
    check(document.mesh().faceCount() == 1, "measuring adds no mesh geometry");

    check(document.undo(), "the angle guide is undoable");
    check(document.guides().empty(), "undo removes the angle guide");
    check(document.redo(), "redo brings the angle guide back");

    check(!protractor.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "the next corner starts another reading");
    check(!protractor.click(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0))),
          "the next first edge is held");
    protractor.hover(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
    check(near(protractor.angle(), kPi / 4.0, 1e-6), "a diagonal reads forty-five degrees");

    protractor.activate();
    check(!protractor.hasPivot() && !protractor.hasBase(), "restarting drops the angle");
}

void protractorProjectsIntoTheMeasuringPlane()
{
    constexpr double kPi = 3.14159265358979323846;
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    const int top = document.extrudeFace(0, 1.0);
    check(top >= 0 && document.mesh().faceCount() == 6, "the box is built");

    wb::ProtractorTool protractor(document);
    protractor.activate();
    check(!protractor.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 1.0))),
          "the corner is on the box top");
    check(near(protractor.normal().z, 1.0, 1e-9), "the top face sets the measuring plane");
    check(!protractor.click(queryAt(camera, document, wb::Vec3(2.0, 1.0, 1.0))),
          "the first edge runs along the top");

    // A corner at the bottom of the box is snapped through the surface with
    // x-ray on. Its raw 3D direction reads about 55 degrees from the first
    // edge, but its direction in the top face's plane is 45, which is what a
    // protractor reads.
    wb::InferQuery through = queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0));
    through.seeThrough = true;
    protractor.hover(through);
    check(near(protractor.angle(), kPi / 4.0, 1e-6),
          "a point below the plane reads its in-plane angle, got " +
              std::to_string(protractor.angle() * 180.0 / kPi));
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

/// A face hides the geometry behind it: clicking a cube's front face must not
/// take an edge or corner of its back because that is what projects there. X-ray
/// looks through, so it turns the rule off.
void hiddenGeometryIsNotPicked()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.extrudeFace(0, 1.0);
    check(document.mesh().faceCount() == 6, "the box is built");

    const wb::Vec3 hiddenEdgeMid =
        0.5 * (wb::Vec3(0.0, 2.0, 0.0) + wb::Vec3(2.0, 2.0, 0.0));
    const wb::Vec3 hiddenCorner(0.0, 2.0, 0.0);
    check(wb::hiddenBehindFaces(document.mesh(), camera, hiddenEdgeMid),
          "the box body hides its back bottom edge");
    check(wb::hiddenBehindFaces(document.mesh(), camera, hiddenCorner),
          "the box body hides its back bottom corner");

    wb::SelectTool select(document);
    select.activate();

    // The edge that projects under the cursor is behind a face, so the face wins.
    const wb::InferQuery onEdge = queryAt(camera, document, hiddenEdgeMid);
    const int rawEdge = wb::pickEdge(document.mesh(), camera, onEdge.screen,
                                     onEdge.tolerancePixels);
    check(rawEdge >= 0 &&
              wb::hiddenBehindFaces(document.mesh(), camera,
                                    wb::closestPointOnHalfEdge(document.mesh(), camera, rawEdge,
                                                               onEdge.screen)),
          "a plain edge pick finds the hidden edge under the cursor");
    select.hover(onEdge);
    check(select.hoveredKind() == wb::SelectionKind::Face,
          "a hidden edge is not picked through the face");
    check(select.hoveredFace() >= 0, "the face in front of the edge is the target");
    check(select.click(onEdge, false), "clicking selects the face");
    check(select.selection().size() == 1 && select.edgeSelection().empty(),
          "the selection is the face, not the edge behind it");

    // Same for a corner: vertices rank above faces, but not through one.
    const wb::InferQuery onCorner = queryAt(camera, document, hiddenCorner);
    select.hover(onCorner);
    check(select.hoveredKind() == wb::SelectionKind::Face,
          "a hidden vertex is not picked through the face either");

    // X-ray shows the wireframe, so there the edge is the thing under the cursor.
    wb::SelectTool through(document);
    through.activate();
    wb::InferQuery xray = onEdge;
    xray.seeThrough = true;
    through.hover(xray);
    check(through.hoveredKind() == wb::SelectionKind::Edge,
          "x-ray picks the edge the face hides");

    wb::InferQuery xrayCorner = onCorner;
    xrayCorner.seeThrough = true;
    through.hover(xrayCorner);
    check(through.hoveredKind() == wb::SelectionKind::Vertex,
          "x-ray picks the corner the face hides");
}

/// The same hidden-geometry rule applies to the tools that pick edges and
/// corners directly: Router and Fillet skip an edge behind a face unless X-ray
/// is on, and Rotate and Scale hover the face instead of a hidden edge or corner.
void hiddenGeometryIsNotPickedByRouterFilletRotateAndScale()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.extrudeFace(0, 1.0);
    check(document.mesh().faceCount() == 6, "the box is built");

    const wb::Vec3 hiddenEdgeMid =
        0.5 * (wb::Vec3(0.0, 2.0, 0.0) + wb::Vec3(2.0, 2.0, 0.0));
    const wb::Vec3 hiddenCorner(0.0, 2.0, 0.0);
    check(wb::hiddenBehindFaces(document.mesh(), camera, hiddenEdgeMid),
          "the box body hides its back bottom edge");
    check(wb::hiddenBehindFaces(document.mesh(), camera, hiddenCorner),
          "the box body hides its back bottom corner");

    const wb::InferQuery onEdge = queryAt(camera, document, hiddenEdgeMid, 8.0);
    const wb::InferQuery onCorner = queryAt(camera, document, hiddenCorner, 8.0);
    const int rawEdge = wb::pickEdge(document.mesh(), camera, onEdge.screen, 8.0);
    check(rawEdge >= 0, "a plain edge pick still finds the hidden edge");
    wb::InferQuery xray = onEdge;
    xray.seeThrough = true;

    // Router: no edge under the cursor while the face covers it, so no preview
    // and no cut; X-ray reaches the hidden edge.
    {
        wb::RouterTool router(document);
        router.activate();
        router.hover(onEdge);
        check(!router.hasEdge(), "the router ignores an edge behind a face");
        check(!router.click(onEdge), "clicking the hidden edge does not cut");
        check(document.mesh().faceCount() == 6, "a hidden router pick changes nothing");
        router.hover(xray);
        check(router.hasEdge(), "x-ray lets the router pick the hidden edge");
    }

    // Fillet: the same rule.
    {
        wb::FilletTool fillet(document);
        fillet.activate();
        fillet.hover(onEdge);
        check(fillet.hoveredEdge() < 0, "the fillet ignores an edge behind a face");
        check(!fillet.click(onEdge) && !fillet.hasEdge(),
              "the hidden edge cannot be selected for filleting");
        fillet.hover(xray);
        check(fillet.hoveredEdge() >= 0, "x-ray lets the fillet hover the hidden edge");
    }

    // Rotate and Scale: the hidden edge and corner are not hover targets.
    {
        wb::RotateTool rotate(document);
        rotate.activate();
        rotate.hover(onEdge);
        check(rotate.hoveredKind() != wb::SelectionKind::Edge,
              "rotate does not hover an edge behind a face");
        check(rotate.hoveredFace() >= 0, "rotate hovers the face in front");
        rotate.hover(onCorner);
        check(rotate.hoveredKind() != wb::SelectionKind::Vertex,
              "rotate does not hover a corner behind a face");
        rotate.hover(xray);
        check(rotate.hoveredKind() == wb::SelectionKind::Edge,
              "x-ray lets rotate hover the hidden edge");
    }
    {
        wb::ScaleTool scale(document);
        scale.activate();
        scale.hover(onEdge);
        check(scale.hoveredKind() != wb::SelectionKind::Edge,
              "scale does not hover an edge behind a face");
        scale.hover(onCorner);
        check(scale.hoveredKind() != wb::SelectionKind::Vertex,
              "scale does not hover a corner behind a face");
        scale.hover(xray);
        check(scale.hoveredKind() == wb::SelectionKind::Edge,
              "x-ray lets scale hover the hidden edge");
    }
}

/// X-ray draws the faces as glass and shows the wireframe through them, so the
/// drawing tools have to snap to what that reveals. Picking already honoured
/// `seeThrough`; inference was the last place still treating a face as opaque.
void xraySnapsThroughTheGlass()
{
    wb::Document document;
    const Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.extrudeFace(0, 1.0);
    check(document.mesh().faceCount() == 6, "the box is built");

    const wb::Vec3 hiddenEdgeMid =
        0.5 * (wb::Vec3(0.0, 2.0, 0.0) + wb::Vec3(2.0, 2.0, 0.0));
    const wb::Vec3 hiddenCorner(0.0, 2.0, 0.0);

    // Solid: the face in front of the cursor is the snap, not the edge it hides.
    const wb::SnapHit solid = wb::infer(queryAt(camera, document, hiddenEdgeMid));
    check(solid.valid && solid.kind == wb::SnapKind::OnFace,
          "a solid box snaps to the face in front of the hidden edge");

    // X-ray: the same cursor reaches the edge the glass shows.
    wb::InferQuery through = queryAt(camera, document, hiddenEdgeMid);
    through.seeThrough = true;
    const wb::SnapHit edge = wb::infer(through);
    check(edge.valid && edge.kind == wb::SnapKind::Midpoint,
          "x-ray snaps to the midpoint behind the glass");
    check(glm::distance(edge.point, hiddenEdgeMid) < 1e-6,
          "the x-ray snap is the hidden edge's own midpoint");

    wb::InferQuery throughCorner = queryAt(camera, document, hiddenCorner);
    throughCorner.seeThrough = true;
    const wb::SnapHit corner = wb::infer(throughCorner);
    check(corner.valid && corner.kind == wb::SnapKind::Endpoint,
          "x-ray snaps to the hidden corner");
    check(glm::distance(corner.point, hiddenCorner) < 1e-6,
          "the x-ray snap is the corner itself");

    // The drawing tools take the viewport's query, so a line can start there.
    wb::LineTool line(document);
    line.activate();
    check(!line.click(throughCorner), "the first click only places the anchor");
    check(line.hasAnchor() && glm::distance(line.anchor(), hiddenCorner) < 1e-6,
          "a line starts on the corner the glass reveals");
}

/// A cursor in the middle of a visible face used to snap to an edge or corner
/// behind it: the hidden tier outranked the face, so a circle started on the
/// far corner of the box instead of where the click was.
void theFaceUnderTheCursorBeatsHiddenGeometry()
{
    wb::Document document;
    const Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0), wb::Vec3(2.0, 2.0, 0.0),
                      wb::Vec3(0.0, 2.0, 0.0)});
    document.extrudeFace(0, 2.0);

    const wb::Vec3 topCentre(1.0, 1.0, 2.0);
    const wb::InferQuery query = queryAt(camera, document, topCentre);
    const wb::SnapHit hit = wb::infer(query);
    check(hit.valid && hit.kind == wb::SnapKind::OnFace,
          "the face under the cursor wins over the edges behind it");
    check(glm::distance(hit.point, topCentre) < 1e-6, "the snap is the point under the cursor");

    // The far vertical edge projects within the snap budget of the top centre
    // and the box body hides it, which is why it used to take the click.
    const wb::Vec3 farEdge(0.0, 2.0, 1.0);
    check(wb::hiddenBehindFaces(document.mesh(), camera, farEdge),
          "the far vertical edge is hidden behind the box");

    wb::CircleTool circle(document, 24, "Circle");
    circle.activate();
    circle.click(query);  // the first click places the centre and returns false
    check(circle.hasCentre(), "the first click places the centre");
    check(glm::distance(circle.centre(), topCentre) < 1e-6,
          "the circle is centred under the cursor, not on the hidden corner");
    check(circle.applyRadius(0.4), "a typed radius commits the circle");
    check(document.mesh().faceCount() == 7, "the circle cuts the top face in two");
    checkValid(document, "after a circle drawn at the middle of a face");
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

void pushPullOnHalfADividedTop()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.extrudeFace(0, 1.0);
    document.addEdge(wb::Vec3(1.0, 0.0, 1.0), wb::Vec3(1.0, 2.0, 1.0));
    check(document.mesh().faceCount() == 7, "the top is divided first");

    int half = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).z > 0.99 &&
            document.mesh().faceCenter(face).x < 0.99)
            half = face;
    }
    check(half >= 0, "one half of the top is found");
    if (half < 0) return;

    wb::PushPullTool tool(document);
    tool.activate();
    const wb::Vec3 centre = document.mesh().faceCenter(half);
    check(!tool.click(queryAt(camera, document, centre)), "the first click selects the half");
    check(tool.hasFace(), "the half is the pull target");

    // The neighbouring half cannot follow without being bent, so the half rises
    // into the top of a step: the figure stays one solid and no new object is
    // created.
    check(tool.applyDistance(0.5), "the half extrudes into a step");
    check(document.mesh().faceCount() == 8,
          "coplanar seams heal into an eight-face step, got " +
              std::to_string(document.mesh().faceCount()));

    int flatTop = 0;
    double highest = 0.0;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 normal = document.mesh().faceNormal(face);
        const double z = document.mesh().faceCenter(face).z;
        highest = std::max(highest, z);
        if (normal.z > 0.99 && near(z, 1.0, 1e-9)) ++flatTop;
    }
    check(flatTop == 1, "the untouched half is still flat at the old height");
    check(near(highest, 1.5, 1e-9), "the step's top sits half a metre higher");
    checkValid(document, "after a push on half a divided top");

    check(document.undo(), "the push is one undo step");
    check(document.mesh().faceCount() == 7, "undo puts the half back");
}

/// A push that goes past the step beside it is no longer refused: the wall is
/// cut where the step's cap ends, so the pushed half stands above the step with
/// a new wall over the part of the step it passed.
void pushPullPassesTheStep()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.extrudeFace(0, 1.0);
    document.addEdge(wb::Vec3(1.0, 0.0, 1.0), wb::Vec3(1.0, 2.0, 1.0));

    int left = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).z > 0.99 &&
            document.mesh().faceCenter(face).x < 0.99)
            left = face;
    }
    check(left >= 0, "the left half is found");
    if (left < 0) return;
    check(document.extrudeFace(left, 0.5) >= 0, "the left half becomes a step");

    int right = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).z > 0.99 &&
            document.mesh().faceCenter(face).x > 1.01)
            right = face;
    }
    check(right >= 0, "the right half is found");
    if (right < 0) return;

    wb::PushPullTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, document.mesh().faceCenter(right))),
          "the right half is picked");
    check(tool.applyDistance(0.6), "the right half pushes past the step");
    checkValid(document, "after a push that passes the step");

    int raised = 0;
    int kept = 0;
    double highest = 0.0;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).z <= 0.99) continue;
        const double z = document.mesh().faceCenter(face).z;
        highest = std::max(highest, z);
        if (near(z, 1.6, 1e-9) && document.mesh().faceCenter(face).x > 1.01) ++raised;
        if (near(z, 1.5, 1e-9) && document.mesh().faceCenter(face).x < 0.99) ++kept;
    }
    check(raised == 1, "one raised cap sits half a metre above the step");
    check(kept == 1, "the step's own top is still there");
    check(near(highest, 1.6, 1e-9), "nothing rises higher than the pushed cap");

    check(document.undo(), "the passed push is one undo step");
    check(document.mesh().faceCount() == 8, "undo puts the step back, got " +
                                                std::to_string(document.mesh().faceCount()));
}

/// Pushing the other half of a divided top to the height of an existing step
/// meets it instead of refusing: the wall between the halves collapses onto its
/// own far edge, its corners weld to the step's, and the two coplanar caps join
/// into one face.
void pushPullMeetsTheStep()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.extrudeFace(0, 1.0);
    document.addEdge(wb::Vec3(1.0, 0.0, 1.0), wb::Vec3(1.0, 2.0, 1.0));

    int left = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).z > 0.99 &&
            document.mesh().faceCenter(face).x < 0.99)
            left = face;
    }
    check(left >= 0, "the left half is found");
    if (left < 0) return;
    check(document.extrudeFace(left, 0.5) >= 0, "the left half becomes a step");
    check(document.mesh().faceCount() == 8,
          "coplanar seams heal into an eight-face step, got " +
              std::to_string(document.mesh().faceCount()));

    int right = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).z > 0.99 &&
            document.mesh().faceCenter(face).x > 1.01)
            right = face;
    }
    check(right >= 0, "the right half is found");
    if (right < 0) return;

    wb::PushPullTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, document.mesh().faceCenter(right))),
          "the right half is picked");
    check(tool.applyDistance(0.5), "the right half pushes up to the step's height");
    checkValid(document, "after a push that meets the step");

    check(document.mesh().faceCount() == 6,
          "the dividing wall is gone and the box is whole again, got " +
              std::to_string(document.mesh().faceCount()));

    int tops = 0;
    int joined = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 normal = document.mesh().faceNormal(face);
        const double z = document.mesh().faceCenter(face).z;
        check(!(normal.z > 0.99 && near(z, 1.0, 1e-9)),
              "nothing is left flat at the old height");
        if (normal.z > 0.99 && near(z, 1.5, 1e-9)) {
            ++tops;
            joined = face;
        }
    }
    check(tops == 1, "the two caps are one face, got " + std::to_string(tops));
    check(joined >= 0 && document.mesh().faceLoop(joined).size() == 6,
          "the joined top keeps the corners where the halves met");
    if (joined >= 0) {
        const wb::Vec3 centre = document.mesh().faceCenter(joined);
        check(near(centre.x, 1.0, 1e-6) && near(centre.y, 1.0, 1e-6),
              "the joined top covers both halves");
    }

    // The side walls followed the push: the box is 2 x 2 x 1.5.
    double highest = 0.0;
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        for (int vertex : document.mesh().faceLoop(face))
            highest = std::max(highest,
                               document.mesh().vertices()[vertex].position.z);
    check(near(highest, 1.5, 1e-9), "the solid is half a metre taller everywhere");

    check(document.undo(), "the meeting push is one undo step");
    check(document.mesh().faceCount() == 8, "undo puts the step back");
}

void ctrlPushBuildsANewVolume()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    const int top = document.extrudeFace(0, 1.0);
    check(top >= 0 && document.mesh().faceCount() == 6, "the box is built");

    // Ctrl asks for a new volume even where the walls could have followed.
    wb::PushPullTool tool(document);
    tool.activate();
    tool.setCreateNew(true);
    const wb::Vec3 centre = document.mesh().faceCenter(top);
    check(!tool.click(queryAt(camera, document, centre)), "the top is selected");
    check(tool.applyDistance(1.0), "the top extrudes as a new volume");
    check(document.mesh().faceCount() == 11, "four walls and a cap were added, got " +
                                                std::to_string(document.mesh().faceCount()));
    checkValid(document, "after a Ctrl push");

    // Without Ctrl the same push still stretches the walls instead.
    wb::Document plain;
    plain.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                   wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    const int top2 = plain.extrudeFace(0, 1.0);
    check(plain.extrudeFace(top2, 1.0) >= 0, "a plain push still works");
    check(plain.mesh().faceCount() == 6, "and it only stretches the walls");
}

void ctrlLatchesAndTypedPullsRetarget()
{
    // Ctrl can be released once the face is picked: the mode belongs to the
    // pull, not to the key being held during the whole drag.
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    const int top = document.extrudeFace(0, 1.0);
    check(top >= 0 && document.mesh().faceCount() == 6, "the box is built");

    wb::PushPullTool tool(document);
    tool.activate();
    const wb::Vec3 centre = document.mesh().faceCenter(top);

    tool.setCreateNew(true);
    check(!tool.click(queryAt(camera, document, centre)), "the top is selected with Ctrl down");
    check(tool.createNew(), "Ctrl is on when the face is selected");
    tool.setCreateNew(false);
    check(tool.createNew(), "releasing Ctrl keeps the new-volume mode for this pull");
    check(tool.applyDistance(1.0), "the latched pull still builds a new volume");
    check(document.mesh().faceCount() == 11, "four walls and a cap were added, got " +
                                                std::to_string(document.mesh().faceCount()));
    checkValid(document, "after a latched Ctrl push");

    // The latch does not leak into the next pull.
    const wb::Vec3 capCentre(1.0, 1.0, 2.0);
    check(!tool.click(queryAt(camera, document, capCentre)), "the new cap is selected");
    check(!tool.createNew(), "the next pull is back to the plain mode");

    // A finished push/pull can be retyped, like a freshly drawn shape.
    wb::Document plate;
    plate.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                   wb::Vec3(4.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)});

    wb::PushPullTool pull(plate);
    pull.activate();
    check(!pull.click(queryAt(camera, plate, wb::Vec3(2.0, 1.5, 0.0))),
          "the plate face is selected");
    check(pull.applyDistance(2.0), "a typed distance extrudes the face");
    check(pull.hasLastDistance(), "the committed pull can be retyped");
    check(pull.previewDistance(3.0), "a retype previews the taller pull");
    check(pull.previewLines().size() >= 8, "the retype preview has lines");

    check(pull.applyDistance(3.0), "a typed distance adjusts the pull just finished");
    check(plate.mesh().faceCount() == 6, "the retyped pull is still a closed box, got " +
                                             std::to_string(plate.mesh().faceCount()));
    double highest = -1e9;
    for (int face = 0; face < plate.mesh().faceCount(); ++face)
        highest = std::max(highest, plate.mesh().faceCenter(face).z);
    check(near(highest, 3.0), "the cap ended up 3 m up, at " + std::to_string(highest));
    checkValid(plate, "after a retyped pull");

    check(pull.applyDistance(1.0), "a second retype adjusts it again");
    highest = -1e9;
    for (int face = 0; face < plate.mesh().faceCount(); ++face)
        highest = std::max(highest, plate.mesh().faceCenter(face).z);
    check(near(highest, 1.0), "the cap is back at 1 m, at " + std::to_string(highest));

    check(plate.undo(), "the retyped pull is one undo step");
    check(plate.mesh().faceCount() == 1, "undo removes the whole extrusion, got " +
                                             std::to_string(plate.mesh().faceCount()));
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

void pushPullSnapsToAParallelPlane()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    // A second horizontal face 200 mm up and off to the side: its plane is the
    // height a neighbouring extrusion would have. It is far enough away that the
    // cursor cannot be pointing at it.
    document.addFace({wb::Vec3(10.0, 0.0, 0.2), wb::Vec3(11.0, 0.0, 0.2),
                      wb::Vec3(11.0, 1.0, 0.2), wb::Vec3(10.0, 1.0, 0.2)});

    wb::PushPullTool tool(document);
    tool.activate();
    const wb::Vec3 target(1.0, 1.0, 0.0);
    const wb::InferQuery click = queryAt(camera, document, target);
    check(!tool.click(click), "the face is selected for pulling");

    // One metre of the normal, in screen pixels, is the drag scale.
    glm::dvec2 originScreen{};
    glm::dvec2 liftedScreen{};
    check(camera.project(target, originScreen), "the face centre projects");
    check(camera.project(target + wb::Vec3(0.0, 0.0, 1.0), liftedScreen),
          "one metre up projects");
    const glm::dvec2 axis = liftedScreen - originScreen;

    wb::InferQuery probe = click;
    probe.screen = originScreen + axis * 0.19;
    tool.hover(probe);
    check(near(tool.offset(), 0.2, 1e-6),
          "a pull within a few pixels of the plane snaps onto it, at " +
              std::to_string(tool.offset()));
    check(tool.targetFace() >= 0, "the matched face is highlighted");

    // Away from any parallel plane the drag keeps the cursor's own distance.
    probe.screen = originScreen + axis * 0.6;
    tool.hover(probe);
    check(std::abs(tool.offset() - 0.6) < 0.05,
          "away from the plane the drag is free, at " + std::to_string(tool.offset()));
    check(tool.targetFace() < 0, "no face is highlighted away from the plane");

    // A snap must not hold the drag forever while the pointer keeps moving in
    // small steps. The free distance keeps following the pointer under the snap,
    // so dragging steadily away releases it once the pointer leaves the snap
    // band instead of re-snapping to the same plane on every frame.
    tool.hover(probe);
    probe.screen = originScreen + axis * 0.19;
    tool.hover(probe);
    check(near(tool.offset(), 0.2, 1e-6), "returning near the plane snaps again");
    const double pixelsPerMetre = glm::length(axis);
    const glm::dvec2 pixelAxis = axis / pixelsPerMetre;
    int releasedAfter = -1;
    for (int px = 1; px <= 24; ++px) {
        probe.screen += pixelAxis;
        tool.hover(probe);
        if (tool.targetFace() < 0) {
            releasedAfter = px;
            break;
        }
    }
    check(releasedAfter > 0 && releasedAfter <= 20,
          "small steady steps leave the parallel snap, released after " +
              std::to_string(releasedAfter) + " px");
    if (releasedAfter > 0) {
        wb::PushPullTool freeTool(document);
        freeTool.activate();
        freeTool.hover(click);
        check(!freeTool.click(click), "a free reference drag selects the face");
        freeTool.hover(probe);
        check(freeTool.targetFace() < 0, "the released cursor is away from the plane");
        check(near(tool.offset(), freeTool.offset(), 1e-3),
              "leaving the parallel snap lands at the cursor distance, got " +
                  std::to_string(tool.offset()) + " against " +
                  std::to_string(freeTool.offset()));
    }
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

/// A point a line leaves on an edge is a vertex of the mesh, so it survives the
/// tool and can be picked and deleted on its own.
void pointOnAnEdgeSurvivesAndDeletes()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    document.extrudeFace(0, 2.0);
    check(document.mesh().vertexCount() == 8, "the box starts with 8 vertices");

    wb::LineTool line(document);
    line.activate();
    line.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 2.0)));
    check(line.click(queryAt(camera, document, wb::Vec3(2.0, 1.0, 2.0))),
          "a line from a corner to a point on an edge is drawn");
    line.cancel();
    check(document.mesh().vertexCount() == 9, "the point on the edge is a vertex");
    check(document.mesh().faceCount() == 7, "the line cuts the face it lies in");
    checkValid(document, "the cut box is valid");

    wb::SelectTool select(document);
    select.activate();
    select.click(queryAt(camera, document, wb::Vec3(2.0, 1.0, 2.0)), false);
    check(select.vertexSelection().size() == 1, "the point on the edge can be selected");

    check(document.deleteSelection(), "the point can be deleted");
    check(document.mesh().vertexCount() == 8, "deleting the point removes the split vertex");
    check(document.mesh().faceCount() == 6, "the faces heal back together");
    checkValid(document, "the healed box is valid");

    // A point on an edge with no line through it: the split is the only thing
    // there, and deleting it must leave every face alone.
    wb::Document edgeOnly;
    edgeOnly.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    edgeOnly.extrudeFace(0, 2.0);
    wb::LineTool line2(edgeOnly);
    line2.activate();
    line2.click(queryAt(camera, edgeOnly, wb::Vec3(0.0, 0.0, 2.0)));
    line2.click(queryAt(camera, edgeOnly, wb::Vec3(1.0, 0.0, 2.0)));
    line2.cancel();
    check(edgeOnly.mesh().vertexCount() == 9, "the collinear click still leaves the point");
    check(edgeOnly.mesh().faceCount() == 6, "it draws no second line along the edge");

    wb::SelectTool select2(edgeOnly);
    select2.activate();
    select2.click(queryAt(camera, edgeOnly, wb::Vec3(1.0, 0.0, 2.0)), false);
    check(select2.vertexSelection().size() == 1, "the split point can be selected");
    check(edgeOnly.deleteSelection(), "the split point can be deleted");
    check(edgeOnly.mesh().vertexCount() == 8, "the edge joins back up");
    check(edgeOnly.mesh().faceCount() == 6, "no face is lost with the point");
    checkValid(edgeOnly, "the rejoined box is valid");
}

void eraserErasesMeshEdges()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.addEdge(wb::Vec3(1.0, 0.0, 0.0), wb::Vec3(1.0, 2.0, 0.0));
    check(document.mesh().faceCount() == 2, "the face is split first");

    wb::EraserTool eraser(document);
    eraser.activate();

    const wb::InferQuery seam = queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0));
    eraser.hover(seam);
    check(eraser.hoveredMeshEdge() >= 0, "the split line is picked as a mesh edge");
    check(eraser.previewLines().size() == 2, "the edge under the eraser is shown");

    check(eraser.click(seam), "clicking the split line erases it");
    check(document.mesh().faceCount() == 1, "the two halves heal into one face");
    check(document.mesh().vertexCount() == 4, "the seam vertices are dropped");

    check(document.undo(), "erasing an edge is one undo step");
    check(document.mesh().faceCount() == 2, "undo splits the face again");
}

void groupingMovesFacesBetweenGroups()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    document.addFace({wb::Vec3(3.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 1.0, 0.0), wb::Vec3(3.0, 1.0, 0.0)});

    check(document.createGroup({0}, "left") > 0, "the first group is made");
    check(document.createGroup({0, 1}, "both") > 0, "the faces are regrouped");
    check(document.groups().size() == 1, "a face is only in one group");
    if (!document.groups().empty()) {
        check(document.groups().front().name == "both", "the new group is the one that kept it");
        check(document.groups().front().faceIds.size() == 2, "both faces are grouped");
    }

    check(document.undo(), "regrouping is one undo step");
    check(document.groups().size() == 1, "undo leaves the original group only");
    if (!document.groups().empty())
        check(document.groups().front().name == "left", "the original group is back");
}

/// Editing a component limits picking to its own faces, and a click there takes
/// the face on its own instead of the whole component.
void componentEditScopesSelection()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                      wb::Vec3(6.0, 2.0, 0.0), wb::Vec3(4.0, 2.0, 0.0)});
    document.addFace({wb::Vec3(0.0, 4.0, 0.0), wb::Vec3(2.0, 4.0, 0.0),
                      wb::Vec3(2.0, 6.0, 0.0), wb::Vec3(0.0, 6.0, 0.0)});

    const int component = document.createComponent({0, 1}, "Frame");
    check(component > 0, "the two faces form a component");
    check(document.componentIdForFace(1) == component, "a member face reports its component");
    check(document.componentIdForFace(2) < 0, "an untouched face reports no component");
    check(document.componentName(component) == "Frame", "the component keeps its name");
    check(document.componentFaces(component).size() == 2, "the component lists its faces");

    wb::SelectTool select(document);
    select.activate();
    select.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)), false);
    check(select.selection().size() == 2, "normally a click takes the whole component");

    // Open it: the same click now stays on the face, and the rest of the model
    // is out of reach.
    select.setFaceScope(document.componentFaces(component));
    select.clearSelection();
    check(select.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)), false),
          "a face inside the open component is selectable");
    check(select.selection().size() == 1 && select.selection().front() == 0,
          "only the clicked face is selected, got " +
              std::to_string(select.selection().size()));

    const wb::InferQuery outside = queryAt(camera, document, wb::Vec3(1.0, 5.0, 0.0));
    select.hover(outside);
    check(select.hoveredKind() == wb::SelectionKind::None,
          "geometry outside the component is not a hover target");
    check(select.click(outside, false), "clicking outside the component clears the selection");
    check(select.selection().empty(), "the outside face cannot be selected");

    // A box across the open component takes only its own faces.
    check(select.boxSelect(queryAt(camera, document, wb::Vec3(-1.0, -1.0, 0.0)),
                           glm::dvec2(1e4, 1e4), false),
          "a box over the component selects its faces");
    check(select.selection().size() == 2, "the box catches the component's faces only, got " +
                                              std::to_string(select.selection().size()));

    // Lifting the scope puts the whole component back on the click.
    select.setFaceScope({});
    select.clearSelection();
    select.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)), false);
    check(select.selection().size() == 2, "closing the component restores whole-component picks");

    // The scope resolves through stable ids, so it survives an edit that
    // renumbers the mesh.
    check(document.eraseFace(0), "a member face is erased");
    const std::vector<int> remaining = document.componentFaces(component);
    check(remaining.size() == 1, "the component keeps its other face, got " +
                                     std::to_string(remaining.size()));
}

/// Hide Rest of Model filters the render mesh to the open component's own base
/// geometry: outer faces and linked placements are dropped while the document
/// and the full render stay unchanged.
void hideRestOfModelFiltersRenderToTheComponent()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.addFace({wb::Vec3(0.0, 5.0, 0.0), wb::Vec3(2.0, 5.0, 0.0),
                      wb::Vec3(2.0, 7.0, 0.0), wb::Vec3(0.0, 7.0, 0.0)});
    document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                      wb::Vec3(6.0, 2.0, 0.0), wb::Vec3(4.0, 2.0, 0.0)});
    const int component = document.createComponent({0, 1}, "Frame");
    check(component > 0, "the two faces form a component");
    const int copy = document.addComponentInstance(component, wb::Vec3(10.0, 0.0, 0.0));
    check(copy > 0, "a linked placement is added");

    const wb::RenderMesh all = wb::renderDocument(document);
    check(all.triangleCount() == 10,
          "the full render draws the component, its copy and the outer face, got " +
              std::to_string(all.triangleCount()));

    const wb::RenderMesh filtered = wb::renderDocument(document, component);
    check(filtered.triangleCount() == 4,
          "hiding the rest keeps only the component's own faces, got " +
              std::to_string(filtered.triangleCount()));
    check(filtered.lineVertexCount() == 16,
          "the component's own edges are kept without duplicates, got " +
              std::to_string(filtered.lineVertexCount()));
    bool onlyComponentSpan = !filtered.trianglePositions.empty();
    for (std::size_t i = 0; i + 2 < filtered.trianglePositions.size(); i += 3) {
        if (filtered.trianglePositions[i] < -1e-9 || filtered.trianglePositions[i] > 2.0 + 1e-9)
            onlyComponentSpan = false;
    }
    check(onlyComponentSpan, "the outer face and the linked copy are not drawn");
    check(filtered.triangleInstances.empty(),
          "no placement triangles are drawn while the rest is hidden");

    const wb::RenderMesh missing = wb::renderDocument(document, 9999);
    check(missing.triangleCount() == 0 && missing.linePositions.empty(),
          "an unknown component id renders nothing");
    check(wb::renderDocument(document).triangleCount() == all.triangleCount(),
          "the filtered render leaves the document untouched");
}

/// Extra component placements are linked to one definition: the renderer draws
/// every placement, moving the definition updates all of them, and removing a
/// placement or the definition leaves the rest alone with clean undo steps.
void componentInstancesShareTheDefinition()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    const int component = document.createComponent({0}, "Panel");
    check(component > 0, "the panel is a component");
    check(document.componentInstanceCount(component) == 1,
          "a fresh component has one placement (its definition geometry)");

    const wb::RenderMesh base = wb::renderDocument(document);
    check(base.triangleCount() == 2, "one quad triangulates to two triangles");

    const int copy = document.addComponentInstance(component, wb::Vec3(3.0, 0.0, 0.0));
    check(copy > 0, "a linked placement is added");
    check(document.componentInstances().size() == 1, "the placement is recorded");
    check(document.componentInstanceCount(component) == 2,
          "the component reports its base plus the linked copy");

    const wb::RenderMesh withCopy = wb::renderDocument(document);
    check(withCopy.triangleCount() == base.triangleCount() * 2,
          "the linked copy is rendered beside the definition");
    bool copyShifted = false;
    for (std::size_t i = 0; i + 2 < withCopy.trianglePositions.size(); i += 3) {
        if (withCopy.trianglePositions[i] > 2.9 && withCopy.trianglePositions[i] < 5.1)
            copyShifted = true;
    }
    check(copyShifted, "the linked copy sits at its placement offset");
    wb::Vec3 low(0.0);
    wb::Vec3 high(0.0);
    document.bounds(low, high);
    check(near(low.x, 0.0) && near(high.x, 5.0),
          "the document's bounds cover the linked copy");

    check(document.undo() && document.componentInstances().empty(),
          "undo removes the linked placement");
    check(document.redo() && document.componentInstances().size() == 1,
          "redo puts the linked placement back");
    check(document.componentInstances().front().id == copy, "the placement keeps its id");

    // Editing the definition moves every placement: one shared face set.
    check(document.moveFaces({0}, wb::Vec3(0.0, 1.0, 0.0)), "the definition face moves");
    const wb::RenderMesh moved = wb::renderDocument(document);
    check(moved.triangleCount() == withCopy.triangleCount(),
          "moving the definition keeps the copy count");
    double lowestY = 1e9;
    double highestY = -1e9;
    for (std::size_t i = 1; i < moved.trianglePositions.size(); i += 3) {
        lowestY = std::min(lowestY, moved.trianglePositions[i]);
        highestY = std::max(highestY, moved.trianglePositions[i]);
    }
    check(near(lowestY, 1.0) && near(highestY, 2.0),
          "every placement follows the definition edit");

    // Rotation and scale live in the placement, not in the definition.
    wb::InstanceTransform rotated;
    rotated.matrix = {0.0, -1.0, 0.0, 10.0,
                      1.0, 0.0, 0.0, 20.0,
                      0.0, 0.0, 1.0, 30.0};
    check(document.setComponentInstanceTransform(copy, rotated),
          "the placement transform can be set");
    const wb::Vec3 origin = rotated.applyPoint(wb::Vec3(0.0, 0.0, 0.0));
    const wb::Vec3 xAxis = rotated.applyPoint(wb::Vec3(1.0, 0.0, 0.0));
    check(near(origin.x, 10.0) && near(origin.y, 20.0) && near(origin.z, 30.0),
          "the transform translation applies to a point");
    check(near(xAxis.x, 10.0) && near(xAxis.y, 21.0),
          "the transform rotation applies to a point");
    check(document.undo() && document.componentInstances().front().transform != rotated,
          "undo restores the previous placement transform");

    // A zero-scale placement is not invertible, so the document refuses it; the
    // renderer's zero-normal guard is defensive. A small but valid scale still
    // renders finite normals.
    wb::InstanceTransform collapsed;
    collapsed.matrix = {0.0, 0.0, 0.0, 0.0,
                        0.0, 0.0, 0.0, 0.0,
                        0.0, 0.0, 0.0, 0.0};
    check(!document.setComponentInstanceTransform(copy, collapsed),
          "a zero-scale placement transform is refused");
    wb::InstanceTransform small;
    small.matrix = {0.01, 0.0, 0.0, 0.0,
                    0.0, 0.01, 0.0, 0.0,
                    0.0, 0.0, 0.01, 0.0};
    check(document.setComponentInstanceTransform(copy, small),
          "a small but valid placement transform is accepted");
    const wb::RenderMesh smallRender = wb::renderDocument(document);
    bool finiteNormals = true;
    for (float value : smallRender.triangleNormals) {
        if (!std::isfinite(value)) finiteNormals = false;
    }
    check(finiteNormals, "a small placement still renders finite normals");
    check(document.undo(), "undo restores the placement after the small scale");

    check(document.removeComponentInstance(copy), "a single placement can be removed");
    check(document.componentInstanceCount(component) == 1,
          "removing a copy leaves the definition and other placements");
    check(document.undo() && document.componentInstanceCount(component) == 2,
          "undo restores the removed placement");

    check(document.createComponent({0}, "Other") > 0, "the face moves to another component");
    check(document.componentInstances().empty(),
          "placements of a component emptied by regrouping are dropped");
    check(document.removeComponent(document.components().front().id) ||
              document.components().size() == 1,
          "the remaining component can be removed");
    check(document.componentInstances().empty(), "removing a component drops its placements");
    checkValid(document, "after linked placements are added and removed");
}

/// A linked placement is a pickable object of its own: Select, Move, Rotate and
/// Scale act on that placement without changing the definition or its other
/// copies, and Delete removes only the selected placement.
void linkedPlacementsPickAndTransform()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    const int component = document.createComponent({0}, "Panel");
    const int copy = document.addComponentInstance(component, wb::Vec3(3.0, 0.0, 0.0));
    check(component > 0 && copy > 0, "a component and its linked placement exist");

    const wb::RenderMesh render = wb::renderDocument(document);
    int baseTriangles = 0;
    int copyTriangles = 0;
    for (std::size_t i = 0; i < render.triangleInstances.size(); ++i) {
        if (render.triangleInstances[i] == 0) ++baseTriangles;
        if (render.triangleInstances[i] == copy) ++copyTriangles;
    }
    check(baseTriangles == 2 && copyTriangles == 2,
          "the renderer tags base and linked triangles separately");

    wb::SelectTool select(document);
    select.activate();
    const wb::InferQuery copyQuery = queryAt(camera, document, wb::Vec3(4.0, 0.5, 0.0));
    select.hover(copyQuery);
    check(select.hoveredKind() == wb::SelectionKind::Instance,
          "the pointer hovers a linked placement as one object");
    check(select.hoveredInstance() == copy, "the hovered placement is the linked copy");
    check(select.click(copyQuery, false), "clicking the placement selects it");
    check(document.selection().instances.size() == 1 &&
              document.selection().instances.front() == copy,
          "the selection holds the placement id");
    check(document.selection().faces.empty(),
          "picking a placement does not select its definition faces");

    // Move the placement by dragging its surface to another point on the ground.
    wb::MoveTool move(document);
    move.setSelection({}, {}, {}, {}, {}, {copy});
    const wb::InferQuery moveBase = queryAt(camera, document, wb::Vec3(4.0, 0.5, 0.0));
    check(!move.click(moveBase), "the first move click takes a base point");
    const wb::InferQuery moveTarget = queryAt(camera, document, wb::Vec3(6.0, 0.5, 0.0));
    check(move.click(moveTarget), "the second move click commits the placement move");
    check(document.componentInstance(copy) != nullptr &&
              near(document.componentInstance(copy)->transform.matrix[3], 5.0, 1e-4),
          "moving the placement changes its transform, not the definition");
    check(near(document.mesh().vertices()[0].position.x, 0.0),
          "the definition geometry stays where it was");
    check(document.undo(), "a placement move is one undo step");
    check(near(document.componentInstance(copy)->transform.matrix[3], 3.0),
          "undo restores the placement transform");
    check(document.redo(), "redo reapplies the placement move");

    // Rotate the placement about a world pivot on its surface; only its
    // transform changes, and the definition stays put.
    wb::RotateTool rotate(document);
    rotate.setSelection({}, {}, {}, {}, {copy});
    const wb::InferQuery pivotQuery = queryAt(camera, document, wb::Vec3(5.0, 0.5, 0.0));
    check(!rotate.click(pivotQuery), "the rotate pivot click arms the tool");
    check(rotate.hasPivot(), "rotate has the clicked pivot");
    check(rotate.applyAngle(3.14159265358979323846 / 2.0),
          "a typed rotation commits on the placement");
    const wb::InstanceTransform afterRotate = document.componentInstance(copy)->transform;
    check(!near(afterRotate.matrix[3], 5.0) || !near(afterRotate.matrix[7], 0.0),
          "rotating the placement changes its transform");
    check(document.undo(), "a placement rotation is one undo step");
    check(near(document.componentInstance(copy)->transform.matrix[3], 5.0),
          "undo restores the pre-rotation placement");

    // Scale the placement about its own surface point.
    wb::ScaleTool scale(document);
    scale.setSelection({}, {}, {}, {}, {copy});
    check(!scale.click(queryAt(camera, document, wb::Vec3(5.0, 0.5, 0.0))),
          "the scale pivot click arms the tool");
    check(scale.applyFactor(2.0), "a typed scale commits on the placement");
    const wb::InstanceTransform afterScale = document.componentInstance(copy)->transform;
    check(near(afterScale.matrix[0], 2.0, 1e-6) && near(afterScale.matrix[5], 2.0, 1e-6),
          "scaling the placement scales its transform");
    check(document.undo(), "a placement scale is one undo step");

    // Delete removes only the linked placement; the definition and its base
    // face stay and the whole placement is one undo step.
    document.selection().instances = {copy};
    check(document.deleteSelection(), "the selected placement is deleted");
    check(document.componentInstances().empty(), "the linked placement is gone");
    check(document.components().size() == 1 && document.mesh().faceCount() == 1,
          "deleting a placement leaves the definition and its face");
    check(document.undo() && document.componentInstances().size() == 1,
          "undo restores the deleted placement");
    checkValid(document, "after picking and transforming a linked placement");
}

/// Linked placements scale from the same axis handles as ordinary geometry, with
/// the opposite side of their world box as the pivot, and the eraser removes a
/// placement as one whole object without touching the shared definition.
void linkedPlacementHandlesAndEraser()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    const int component = document.createComponent({0}, "Panel");
    const int copy = document.addComponentInstance(component, wb::Vec3(3.0, 0.0, 0.0));
    check(component > 0 && copy > 0, "a component and its linked placement exist");

    // The handle box comes from the transformed definition outline.
    wb::ScaleTool scale(document);
    scale.activate();
    scale.setSelection({}, {}, {}, {}, {copy});
    check(scale.boundary().size() == 8,
          "the placement outline has four edge pairs, got " +
              std::to_string(scale.boundary().size()));
    check(scale.beginHandle(wb::Vec3(3.0, 0.0, 0.0)),
          "a scale handle drag starts on the linked placement");
    check(scale.previewHandleFactor(0, 2.0), "dragging the X handle previews the placement");
    check(scale.commitHandle(), "the one-axis placement handle scale commits");
    const wb::InstanceTransform afterScale = document.componentInstance(copy)->transform;
    check(near(afterScale.matrix[0], 2.0, 1e-6) && near(afterScale.matrix[5], 1.0, 1e-6) &&
              near(afterScale.matrix[10], 1.0, 1e-6),
          "the handle scales the placement along one world axis");
    check(near(afterScale.matrix[3], 3.0, 1e-6),
          "the opposite side of the placement box stays fixed");
    check(near(document.mesh().vertices()[0].position.x, 0.0),
          "scaling the placement leaves the definition alone");
    check(document.undo(), "a placement handle drag is one undo step");
    check(near(document.componentInstance(copy)->transform.matrix[0], 1.0),
          "undo restores the placement scale");
    checkValid(document, "after a placement handle drag");

    // A hover marks nothing; the press marks and the release deletes, the same
    // stroke contract as faces and edges.
    wb::EraserTool eraser(document);
    eraser.activate();
    const wb::InferQuery over = queryAt(camera, document, wb::Vec3(4.0, 0.5, 0.0));
    eraser.hover(over);
    check(eraser.hoveredInstance() == copy,
          "the eraser hovers the linked placement as one object, got " +
              std::to_string(eraser.hoveredInstance()));
    check(eraser.highlightFace() < 0, "a hovered placement is not a face target");
    check(eraser.markedCount() == 0, "hovering a placement marks nothing");
    eraser.beginStroke(over);
    check(eraser.markedInstances().size() == 1 && eraser.markedInstances().front() == copy,
          "the eraser stroke marks the placement");
    check(eraser.markedCount() == 1, "the placement counts as one marked object");
    check(!eraser.previewLines().empty(), "the marked placement has an outline preview");
    check(document.componentInstances().size() == 1,
          "the placement is not removed until the stroke ends");
    check(eraser.endStroke(), "releasing the eraser removes the placement");
    check(document.componentInstances().empty(), "the linked placement is gone");
    check(document.components().size() == 1 && document.mesh().faceCount() == 1,
          "the shared definition and its base face stay");
    checkValid(document, "after erasing a linked placement");
    check(document.undo() && document.componentInstances().size() == 1,
          "erasing a placement is one undo step");

    // While a component is open for editing a placement is not a target, the
    // same rule picking and the transform tools follow there.
    document.setActiveComponent(component);
    eraser.activate();
    eraser.hover(over);
    check(eraser.hoveredInstance() < 0,
          "a placement is not an eraser target inside a component edit");
    document.setActiveComponent(-1);

    // One drag across two adjacent placements removes both in one undo step and
    // still leaves the shared definition.
    check(document.addComponentInstance(component, wb::Vec3(5.0, 0.0, 0.0)) > 0,
          "a second linked placement is added");
    eraser.activate();
    eraser.beginStroke(queryAt(camera, document, wb::Vec3(4.0, 0.5, 0.0)));
    eraser.strokeTo(queryAt(camera, document, wb::Vec3(6.0, 0.5, 0.0)));
    check(eraser.markedInstances().size() == 2, "one drag marks both linked placements");
    check(eraser.endStroke(), "the drag removes both placements");
    check(document.componentInstances().empty(), "both linked placements are gone");
    check(document.components().size() == 1 && document.mesh().faceCount() == 1,
          "the shared definition survives the drag");
    check(document.undo() && document.componentInstances().size() == 2,
          "undo restores both placements in one step");
    checkValid(document, "after a drag across linked placements");
}

/// Linked copies carry the definition's colour, finish and grain, with the
/// grain axis rotated by the placement transform.
void linkedPlacementsCopyAppearance()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    check(document.setFaceColors({0}, wb::Vec3(0.2, 0.4, 0.6)),
          "the definition face gets a colour");
    check(document.setFaceFinishes({0}, wb::FaceFinish::Oak),
          "the definition face gets a finish");
    check(document.setFaceGrain(0, wb::Vec3(1.0, 0.0, 0.0)),
          "the definition face gets a grain axis");
    const int component = document.createComponent({0}, "Panel");

    wb::InstanceTransform rotated;
    rotated.matrix = {0.0, -1.0, 0.0, 5.0,
                      1.0, 0.0, 0.0, 0.0,
                      0.0, 0.0, 1.0, 0.0};
    const int copy = document.addComponentInstance(component, rotated);
    check(component > 0 && copy > 0, "the component and its rotated placement exist");

    const wb::RenderMesh render = wb::renderDocument(document);
    const std::size_t triangles = static_cast<std::size_t>(render.triangleCount());
    check(triangles == 4, "the base and its placement each render two triangles");
    check(render.triangleColors.size() == triangles * 12,
          "every rendered triangle carries its colours");
    check(render.triangleFinishes.size() == triangles * 3,
          "every rendered triangle carries its finish");
    check(render.triangleFinishPoints.size() == triangles * 9,
          "every rendered triangle carries its finish sample points");
    check(render.triangleFinishParams.size() == triangles * 12,
          "every rendered triangle carries its grain axis");

    bool coloursMatch = true;
    bool finishesMatch = true;
    bool baseGrain = true;
    bool copyGrain = true;
    for (std::size_t triangle = 0; triangle < triangles; ++triangle) {
        const std::size_t vertexStart = triangle * 3;
        for (int corner = 0; corner < 3; ++corner) {
            const std::size_t c = (vertexStart + static_cast<std::size_t>(corner)) * 4;
            if (std::abs(render.triangleColors[c + 0] - 0.2f) > 1e-5f ||
                std::abs(render.triangleColors[c + 1] - 0.4f) > 1e-5f ||
                std::abs(render.triangleColors[c + 2] - 0.6f) > 1e-5f)
                coloursMatch = false;
            if (render.triangleFinishes[vertexStart + static_cast<std::size_t>(corner)] !=
                static_cast<float>(static_cast<int>(wb::FaceFinish::Oak)))
                finishesMatch = false;
        }
        const std::size_t p = vertexStart * 4;
        const float ax = render.triangleFinishParams[p + 0];
        const float ay = render.triangleFinishParams[p + 1];
        const float az = render.triangleFinishParams[p + 2];
        const int instance = render.triangleInstances[triangle];
        if (instance == 0) {
            if (std::abs(ax - 1.0f) > 1e-5f || std::abs(ay) > 1e-5f || std::abs(az) > 1e-5f)
                baseGrain = false;
        } else if (instance == copy) {
            if (std::abs(ax) > 1e-5f || std::abs(ay - 1.0f) > 1e-5f || std::abs(az) > 1e-5f)
                copyGrain = false;
        } else {
            baseGrain = copyGrain = false;
        }
    }
    check(coloursMatch, "linked copies keep the definition colour");
    check(finishesMatch, "linked copies keep the definition finish");
    check(baseGrain, "the base keeps the definition grain axis");
    check(copyGrain, "the placement rotates the definition grain axis");
}

/// A placement can be renamed on its own (the definition keeps its name) and
/// exploded into independent geometry at its world transform, leaving the
/// definition and any other copies alone, all in single undo steps.
void placementsCanBeRenamedAndExploded()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    check(document.setFaceColors({0}, wb::Vec3(1.0, 0.0, 0.0)), "the definition face is red");
    const int component = document.createComponent({0}, "Panel");
    check(document.setComponentGrain(component, wb::Vec3(1.0, 0.0, 0.0)),
          "the definition carries a grain axis");
    wb::InstanceTransform rotated;
    rotated.matrix = {0.0, -1.0, 0.0, 3.0,
                      1.0, 0.0, 0.0, 0.0,
                      0.0, 0.0, 1.0, 0.0};
    const int copy = document.addComponentInstance(component, rotated);
    check(copy > 0, "a rotated linked placement exists");

    check(document.renameComponentInstance(copy, "Right panel"),
          "a placement can be renamed without renaming the definition");
    check(document.componentInstance(copy) != nullptr &&
              document.componentInstance(copy)->name == "Right panel" &&
              document.components().front().name == "Panel",
          "the placement name belongs to the copy while the definition keeps its name");
    check(!document.renameComponentInstance(copy, "Right panel"),
          "renaming a placement to its current name is not an edit");
    check(document.undo() && document.componentInstance(copy) != nullptr &&
              document.componentInstance(copy)->name.empty(),
          "a placement rename is one undo step");
    check(document.redo() && document.componentInstance(copy) != nullptr &&
              document.componentInstance(copy)->name == "Right panel",
          "redo restores the placement name");
    check(document.renameComponentInstance(copy, "") &&
              document.componentInstance(copy)->name.empty(),
          "an empty name clears the placement's custom label back to the default");

    document.selection().instances = {copy};
    check(document.explodeComponentInstance(copy), "the linked placement explodes");
    check(document.componentInstances().empty(), "exploding removes only that placement");
    check(document.components().size() == 1 && document.componentFaces(component).size() == 1,
          "the shared definition stays after a placement explodes");
    check(document.mesh().faceCount() == 2, "the exploded copy is now a loose face");
    const int loose = document.mesh().faceCount() - 1;
    check(document.selection().faces.size() == 1 && document.selection().faces.front() == loose &&
              document.selection().instances.empty(),
          "the exploded face becomes the selection");
    double minX = 1e9;
    double maxX = -1e9;
    double minY = 1e9;
    double maxY = -1e9;
    for (int vertex : document.mesh().faceLoop(loose)) {
        const wb::Vec3& point = document.mesh().vertices()[vertex].position;
        minX = std::min(minX, point.x);
        maxX = std::max(maxX, point.x);
        minY = std::min(minY, point.y);
        maxY = std::max(maxY, point.y);
    }
    check(near(minX, 2.0) && near(maxX, 3.0) && near(minY, 0.0) && near(maxY, 2.0),
          "the exploded face sits at the placement's rotated, translated position");
    check(document.mesh().hasFaceColor(loose) &&
              near(document.mesh().faceColor(loose).x, 1.0) &&
              near(document.mesh().faceColor(loose).y, 0.0),
          "the exploded face keeps the definition colour");
    const wb::Vec3 explodedGrain = document.faceGrainOverride(loose);
    check(near(explodedGrain.x, 0.0) && near(explodedGrain.y, 1.0),
          "the exploded face grain follows the placement rotation");
    check(document.grainForFace(0).x > 0.99,
          "the definition grain direction is untouched");
    check(document.mesh().vertices()[0].position.x == 0.0 &&
              document.mesh().vertices()[1].position.x == 2.0,
          "the definition geometry stays where it was");
    check(document.undo(), "exploding a placement is one undo step");
    check(document.mesh().faceCount() == 1 && document.componentInstances().size() == 1 &&
              document.componentInstance(copy) != nullptr,
          "undo restores the placement and removes the loose face");
    check(document.selection().instances.size() == 1 &&
              document.selection().instances.front() == copy,
          "undo restores the placement selection");
    check(document.redo() && document.mesh().faceCount() == 2 &&
              document.componentInstances().empty(),
          "redo explodes the placement again");

    check(document.undo(), "undo returns to the linked placement for the mirror check");
    wb::InstanceTransform mirrored;
    mirrored.matrix = {-1.0, 0.0, 0.0, 5.0,
                       0.0, 1.0, 0.0, 0.0,
                       0.0, 0.0, 1.0, 0.0};
    check(document.setComponentInstanceTransform(copy, mirrored),
          "the placement is mirrored");
    check(document.explodeComponentInstance(copy), "a mirrored placement explodes");
    const int mirroredFace = document.mesh().faceCount() - 1;
    check(document.mesh().faceNormal(mirroredFace).z > 0.99,
          "mirrored explosion reverses the loop to keep the face normal outward");
    checkValid(document, "after exploding a mirrored placement");

    check(document.undo(), "undo restores the mirrored placement");
    document.setActiveComponent(component);
    check(!document.explodeComponentInstance(copy),
          "exploding is refused while a component edit is open");
    check(document.componentInstances().size() == 1,
          "the refused explosion leaves the placement alone");
    document.setActiveComponent(-1);

    // Openings survive the copy into loose geometry.
    wb::Document holed;
    holed.addFaceWithHoles({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                            wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)},
                           {{{wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(2.0, 1.0, 0.0),
                              wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(1.0, 2.0, 0.0)}}});
    const int frame = holed.createComponent({0}, "Frame");
    const int placedFrame = holed.addComponentInstance(frame, wb::Vec3(5.0, 0.0, 0.0));
    check(holed.explodeComponentInstance(placedFrame),
          "a placement carrying a holed face explodes");
    check(holed.mesh().faceCount() == 2 && holed.mesh().faceHasHoles(1),
          "the exploded face keeps its opening");
    checkValid(holed, "after exploding a holed placement");
}

/// A linked placement can be duplicated by Alt during a move, by the document's
/// copy call, or through the clipboard; every copy shares the definition, keeps
/// the placement name and is one undo step.
void placementsCanBeCopied()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    const int component = document.createComponent({0}, "Panel");
    wb::InstanceTransform rotated;
    rotated.matrix = {0.0, -1.0, 0.0, 3.0,
                      1.0, 0.0, 0.0, 0.0,
                      0.0, 0.0, 1.0, 0.0};
    const int copy = document.addComponentInstance(component, rotated);
    check(copy > 0, "the rotated placement exists");
    check(document.renameComponentInstance(copy, "Right panel"),
          "the placement has a custom name");
    document.clearHistory();

    check(!document.copyComponentInstances({}, wb::Vec3(1.0, 0.0, 0.0)),
          "copying no placement is refused");
    check(!document.copyComponentInstances({copy}, wb::Vec3(0.0)),
          "copying a placement in place is refused");
    check(document.copyComponentInstances({copy, copy}, wb::Vec3(0.0, 2.0, 0.0)),
          "a placement can be copied by a world delta");
    check(document.componentInstances().size() == 2,
          "the repeated source id adds only one copy");
    check(document.selection().instances.size() == 1 &&
              document.selection().instances.front() != copy,
          "the new placement becomes the selection");
    const int second = document.selection().instances.front();
    const wb::ComponentInstance* source = document.componentInstance(copy);
    const wb::ComponentInstance* copied = document.componentInstance(second);
    check(source != nullptr && copied != nullptr, "both placements are present");
    if (source && copied) {
        check(copied->componentId == component, "the copy shares the definition");
        check(copied->name == "Right panel", "the copy keeps the placement name");
        check(near(copied->transform.matrix[3], 3.0) && near(copied->transform.matrix[7], 2.0) &&
                  near(copied->transform.matrix[0], 0.0) && near(copied->transform.matrix[1], -1.0),
              "the copy is translated in world space with its rotation unchanged");
        check(near(source->transform.matrix[3], 3.0) && near(source->transform.matrix[7], 0.0),
              "the source placement stays where it was");
    }
    check(document.mesh().faceCount() == 1, "copying a placement adds no loose geometry");
    check(document.components().size() == 1 && document.componentFaces(component).size() == 1,
          "copying a placement leaves the definition untouched");
    check(document.undo() && document.componentInstances().size() == 1,
          "copying a placement is one undo step");
    check(document.redo() && document.componentInstances().size() == 2,
          "redo brings the copied placement back");

    // Alt during a Move on a placement duplicates it at the drag's target.
    wb::Document moving;
    Camera camera = testCamera();
    moving.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                    wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    const int plate = moving.createComponent({0}, "Plate");
    const int placed = moving.addComponentInstance(plate, wb::Vec3(3.0, 0.0, 0.0));
    check(moving.renameComponentInstance(placed, "Plate copy"), "the plate placement is named");
    moving.clearHistory();

    wb::SelectTool select(moving);
    select.activate();
    const wb::InferQuery selectQuery = queryAt(camera, moving, wb::Vec3(4.0, 0.5, 0.0));
    select.hover(selectQuery);
    check(select.click(selectQuery, false), "the placement is selected before copying");
    const std::string placementPrompt = select.prompt().text;
    check(placementPrompt.find("Alt to copy") != std::string::npos,
          "a placement selection mentions the Alt copy, got " + placementPrompt);

    wb::MoveTool move(moving);
    move.activate();
    move.setSelection({}, {}, {}, {}, {}, {placed});
    check(!move.click(queryAt(camera, moving, wb::Vec3(4.0, 0.5, 0.0))),
          "the placement copy first click sets its base");
    move.setCopyModifier(true);
    check(move.copying(), "Alt turns a placement move into a copy");
    check(move.click(queryAt(camera, moving, wb::Vec3(6.0, 0.5, 0.0))),
          "the second click places the copied placement");
    check(moving.componentInstances().size() == 2,
          "the source placement stays and a copy is added");
    check(moving.selection().instances.size() == 1 &&
              moving.selection().instances.front() != placed,
          "the copied placement becomes the selection");
    if (moving.selection().instances.size() == 1) {
        const int placedCopy = moving.selection().instances.front();
        check(near(moving.componentInstance(placed)->transform.matrix[3], 3.0, 1e-4) &&
                  near(moving.componentInstance(placedCopy)->transform.matrix[3], 5.0, 1e-4),
              "the source stays at 3 m and the copy lands at 5 m");
        check(moving.componentInstance(placedCopy)->componentId == plate &&
                  moving.componentInstance(placedCopy)->name == "Plate copy",
              "the copied placement shares the definition and keeps its name");
    }
    check(moving.mesh().faceCount() == 1 && moving.components().size() == 1,
          "copying a placement leaves the definition and mesh untouched");
    check(moving.undo() && moving.componentInstances().size() == 1,
          "a copying placement move is one undo step");
    check(moving.redo() && moving.componentInstances().size() == 2,
          "redo brings the copied placement back");
    checkValid(moving, "after a copying placement move");

    // Clipboard copy/paste works on placements alone and beside loose faces.
    wb::Document clip;
    clip.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                  wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    const int panel = clip.createComponent({0}, "Panel");
    const int placedPanel = clip.addComponentInstance(panel, wb::Vec3(3.0, 0.0, 0.0));
    check(clip.renameComponentInstance(placedPanel, "Side panel"),
          "the clipboard source placement is named");
    clip.clearHistory();

    clip.selection().clear();
    clip.selection().instances = {placedPanel};
    check(clip.copySelectionToClipboard() == 1, "copy takes the selected placement");
    check(clip.clipboardFaceCount() == 0 && clip.clipboardInstanceCount() == 1,
          "the clipboard holds the placement and no loose faces");
    wb::Vec3 low(0.0), high(0.0);
    check(clip.clipboardBounds(low, high), "the placement clipboard reports bounds");
    check(near(low.x, 3.0) && near(high.x, 5.0) && near(low.y, 0.0) && near(high.y, 2.0),
          "the clipboard bounds cover the placement's transformed faces");
    check(!clip.pasteClipboard(wb::Vec3(0.0)), "pasting a placement in place is refused");
    check(clip.pasteClipboard(wb::Vec3(0.0, 3.0, 0.0)), "the placement pastes beside it");
    check(clip.componentInstances().size() == 2, "paste adds one placement");
    check(clip.selection().instances.size() == 1 && clip.selection().faces.empty(),
          "the pasted placement is selected without selecting loose faces");
    if (clip.selection().instances.size() == 1) {
        const int pastedPanel = clip.selection().instances.front();
        check(pastedPanel != placedPanel, "the paste is a new placement");
        check(clip.componentInstance(pastedPanel)->componentId == panel &&
                  clip.componentInstance(pastedPanel)->name == "Side panel" &&
                  near(clip.componentInstance(pastedPanel)->transform.matrix[7], 3.0),
              "the pasted placement shares the definition, keeps its name and is offset");
    }
    check(clip.mesh().faceCount() == 1, "pasting a placement adds no loose geometry");
    check(clip.undo() && clip.componentInstances().size() == 1,
          "pasting a placement is one undo step");
    check(clip.redo() && clip.componentInstances().size() == 2,
          "redo brings the pasted placement back");

    clip.selection().clear();
    clip.selection().faces = {0};
    clip.selection().instances = {placedPanel};
    check(clip.copySelectionToClipboard() == 2, "copy takes a face and a placement together");
    check(clip.pasteClipboard(wb::Vec3(0.0, -4.0, 0.0)),
          "a mixed clipboard pastes both parts");
    check(clip.mesh().faceCount() == 2 && clip.componentInstances().size() == 3,
          "the paste adds the loose face and the placement");
    check(clip.selection().faces.size() == 1 && clip.selection().instances.size() == 1,
          "both pasted parts are selected");
    check(clip.undo() && clip.mesh().faceCount() == 1 && clip.componentInstances().size() == 2,
          "a mixed paste undoes as one step");

    clip.selection().clear();
    clip.selection().instances = {placedPanel};
    check(clip.copySelectionToClipboard() == 1, "a placement is copied before its definition goes");
    check(clip.removeComponent(panel), "the component definition is removed");
    check(clip.componentInstances().empty(), "removing the definition drops its placements");
    check(!clip.pasteClipboard(wb::Vec3(0.0, 1.0, 0.0)),
          "pasting a placement whose definition is gone is refused");
}

/// Nested component definitions render and pick through the root placement:
/// the definition's own base geometry stays in the shared mesh, its base
/// occurrence is structural, and extra nested placements can be picked, box
/// selected, outlined and moved on their own.
void nestedComponentTreeRendersAndPicks()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(5.0, 0.0, 0.0),
                      wb::Vec3(5.0, 1.0, 0.0), wb::Vec3(4.0, 1.0, 0.0)});
    const int bolt = document.createComponent({0}, "Bolt");
    const int bracket = document.createComponent({1}, "Bracket");
    check(bolt > 0 && bracket > 0, "the nested component definitions exist");
    const int baseOccurrence = document.addNestedComponentInstance(
        bracket, bolt, wb::InstanceTransform::identity(), true);
    const int extraOccurrence = document.addNestedComponentInstance(
        bracket, bolt, wb::InstanceTransform::translated(wb::Vec3(2.0, 0.0, 0.0)));
    const int topPlacement = document.addComponentInstance(
        bracket, wb::InstanceTransform::translated(wb::Vec3(10.0, 0.0, 0.0)));
    check(baseOccurrence > 0 && extraOccurrence > 0 && topPlacement > 0,
          "the nested tree and its top-level placement are built");

    // Structural base occurrences and cycles are refused by the model.
    check(document.addNestedComponentInstance(
              bracket, bolt, wb::InstanceTransform::identity(), true) < 0,
          "a definition gets at most one base occurrence");
    check(document.addNestedComponentInstance(
              bracket, bolt, wb::InstanceTransform::translated(wb::Vec3(1.0, 0.0, 0.0)),
              true) < 0,
          "a base occurrence must sit at identity");
    check(document.addNestedComponentInstance(
              bolt, bolt, wb::InstanceTransform::identity()) < 0,
          "a definition cannot nest itself");
    check(document.addNestedComponentInstance(
              bolt, bracket, wb::InstanceTransform::identity()) < 0,
          "a nesting cycle is refused");
    check(!document.setComponentInstanceTransform(
              baseOccurrence, wb::InstanceTransform::translated(wb::Vec3(1.0, 0.0, 0.0))),
          "the base occurrence transform is immutable");
    check(!document.transformComponentInstances(
              {baseOccurrence}, wb::InstanceTransform::translated(wb::Vec3(1.0, 0.0, 0.0))),
          "the base occurrence cannot be moved");
    check(!document.removeComponentInstance(baseOccurrence),
          "the base occurrence cannot be removed");
    check(!document.explodeComponentInstance(baseOccurrence),
          "the base occurrence cannot be exploded");

    // Two base quads are four base triangles; the top placement expands the
    // whole tree under its id; the extra nested placement renders once under
    // its own id in the base body, and the base occurrence adds nothing there.
    const wb::RenderMesh render = wb::renderDocument(document);
    int baseTriangles = 0;
    int topTriangles = 0;
    int extraTriangles = 0;
    int baseOccurrenceTriangles = 0;
    for (int id : render.triangleInstances) {
        if (id == 0) ++baseTriangles;
        if (id == topPlacement) ++topTriangles;
        if (id == extraOccurrence) ++extraTriangles;
        if (id == baseOccurrence) ++baseOccurrenceTriangles;
    }
    check(baseTriangles == 4, "the base mesh draws both definitions once, got " +
                                  std::to_string(baseTriangles));
    check(topTriangles == 6,
          "the top-level placement draws its own face and both nested bolts, got " +
              std::to_string(topTriangles));
    check(extraTriangles == 2,
          "the extra nested placement draws its own copy in the base body, got " +
              std::to_string(extraTriangles));
    check(baseOccurrenceTriangles == 0,
          "the base occurrence is represented by the shared base mesh, not drawn twice");
    double minX = 1e9, maxX = -1e9;
    for (std::size_t i = 0; i + 2 < render.trianglePositions.size(); i += 3) {
        minX = std::min(minX, static_cast<double>(render.trianglePositions[i]));
        maxX = std::max(maxX, static_cast<double>(render.trianglePositions[i]));
    }
    check(near(minX, 0.0) && near(maxX, 15.0),
          "rendered nested geometry spans the base and the placed assembly");
    wb::Vec3 low(0.0), high(0.0);
    document.bounds(low, high);
    check(near(low.x, 0.0) && near(high.x, 15.0) && near(low.y, 0.0) && near(high.y, 1.0),
          "document bounds cover the nested root placement");

    // Picking the placed assembly returns the top-level placement, whether the
    // cursor is on its own face or on a nested child.
    wb::SelectTool select(document);
    select.activate();
    const wb::InferQuery topOwn = queryAt(camera, document, wb::Vec3(14.5, 0.5, 0.0));
    select.hover(topOwn);
    check(select.hoveredKind() == wb::SelectionKind::Instance &&
              select.hoveredInstance() == topPlacement,
          "hovering the placed parent selects the top-level placement");
    check(select.click(topOwn, false), "clicking the top-level placement selects it");
    check(document.selection().instances.size() == 1 &&
              document.selection().instances.front() == topPlacement,
          "the selection holds the top-level placement id");
    const wb::InferQuery topChild = queryAt(camera, document, wb::Vec3(10.5, 0.5, 0.0));
    select.hover(topChild);
    check(select.hoveredKind() == wb::SelectionKind::Instance &&
              select.hoveredInstance() == topPlacement,
          "hovering a nested child in the placed assembly selects its top-level owner");
    const wb::InferQuery nestedExtra = queryAt(camera, document, wb::Vec3(2.5, 0.5, 0.0));
    select.hover(nestedExtra);
    check(select.hoveredKind() == wb::SelectionKind::Instance &&
              select.hoveredInstance() == extraOccurrence,
          "an extra nested placement in the base body is pickable on its own");
    check(select.click(nestedExtra, false), "clicking the nested placement selects it");
    check(document.selection().instances.size() == 1 &&
              document.selection().instances.front() == extraOccurrence,
          "the selection holds the nested placement id");
    const wb::InferQuery baseBody = queryAt(camera, document, wb::Vec3(0.5, 0.5, 0.0));
    select.hover(baseBody);
    check(select.hoveredInstance() != baseOccurrence,
          "the structural base occurrence is not pickable as a placement");
    select.click(baseBody, false);
    check(document.selection().instances.empty(),
          "clicking base component geometry does not select a placement instance");

    // Box select over the placed assembly picks its top-level placement, not
    // the base body or the nested placement id.
    const wb::InferQuery boxStart = queryAt(camera, document, wb::Vec3(9.5, -0.5, 0.0));
    const wb::InferQuery boxEnd = queryAt(camera, document, wb::Vec3(15.5, 1.5, 0.0));
    const glm::dvec2 highScreen(std::max(boxStart.screen.x, boxEnd.screen.x),
                                std::max(boxStart.screen.y, boxEnd.screen.y));
    const glm::dvec2 lowScreen(std::min(boxStart.screen.x, boxEnd.screen.x),
                               std::min(boxStart.screen.y, boxEnd.screen.y));
    wb::InferQuery boxQuery = queryAtScreen(camera, document, lowScreen);
    check(select.boxSelect(boxQuery, highScreen, false),
          "a box around the placed assembly selects it");
    const auto& boxed = document.selection().instances;
    check(std::find(boxed.begin(), boxed.end(), topPlacement) != boxed.end(),
          "the box selection catches the top-level placement");
    check(std::find(boxed.begin(), boxed.end(), baseOccurrence) == boxed.end() &&
              std::find(boxed.begin(), boxed.end(), extraOccurrence) == boxed.end(),
          "the box does not select nested base or child placements directly");

    // The outline of the placed assembly includes its nested children.
    wb::ScaleTool scale(document);
    scale.activate();
    scale.setSelection({}, {}, {}, {}, {topPlacement});
    check(scale.boundary().size() == 24,
          "the placed assembly outline includes all three quads, got " +
              std::to_string(scale.boundary().size() / 2) + " edges");
    double boundMinX = 1e9, boundMaxX = -1e9;
    for (const wb::Vec3& point : scale.boundary()) {
        boundMinX = std::min(boundMinX, point.x);
        boundMaxX = std::max(boundMaxX, point.x);
    }
    check(near(boundMinX, 10.0) && near(boundMaxX, 15.0),
          "the outline spans the parent and its nested children");
    scale.setSelection({}, {}, {}, {}, {extraOccurrence});
    check(scale.boundary().size() == 8,
          "a nested placement outline covers its own face");

    // Moving the nested placement changes its relative transform, not the top
    // placement or the shared definition.
    wb::MoveTool move(document);
    move.setSelection({}, {}, {}, {}, {}, {extraOccurrence});
    check(!move.click(nestedExtra), "the nested move first click takes a base point");
    const wb::InferQuery nestedTarget = queryAt(camera, document, wb::Vec3(4.5, 0.5, 0.0));
    check(move.click(nestedTarget), "the nested move second click commits");
    check(document.componentInstance(extraOccurrence) != nullptr &&
              near(document.componentInstance(extraOccurrence)->transform.matrix[3], 4.0, 1e-4),
          "moving a nested placement changes its relative transform");
    check(near(document.componentInstance(topPlacement)->transform.matrix[3], 10.0),
          "the top-level placement is unchanged by a nested edit");
    check(document.componentInstance(baseOccurrence)->transform ==
              wb::InstanceTransform::identity(),
          "the base occurrence stays at identity after a nested move");
    check(document.undo(), "a nested placement move is one undo step");
    check(near(document.componentInstance(extraOccurrence)->transform.matrix[3], 2.0),
          "undo restores the nested relative transform");

    // Erasing a nested placement leaves the parent, child base and root copy.
    wb::EraserTool eraser(document);
    eraser.activate();
    eraser.hover(nestedExtra);
    check(eraser.hoveredInstance() == extraOccurrence,
          "the eraser hovers the nested placement as one object");
    eraser.beginStroke(nestedExtra);
    check(eraser.markedInstances().size() == 1 &&
              eraser.markedInstances().front() == extraOccurrence,
          "the eraser marks the nested placement");
    check(eraser.endStroke(), "the eraser removes the nested placement");
    check(document.componentInstance(extraOccurrence) == nullptr &&
              document.componentInstance(baseOccurrence) != nullptr &&
              document.componentInstance(topPlacement) != nullptr,
          "erasing the nested placement leaves the base and top-level placements");
    check(document.components().size() == 2 && document.mesh().faceCount() == 2,
          "erasing the nested placement leaves both definitions and base faces");
    check(document.undo() && document.componentInstance(extraOccurrence) != nullptr,
          "undo restores the nested placement");
    checkValid(document, "after picking and moving a nested placement");
}

/// Copying, pasting, exploding and deleting nested placements keeps their
/// parent definition and base-occurrence protection.
void nestedPlacementsCopyExplodeAndPrune()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(5.0, 0.0, 0.0),
                      wb::Vec3(5.0, 1.0, 0.0), wb::Vec3(4.0, 1.0, 0.0)});
    const int bolt = document.createComponent({0}, "Bolt");
    const int bracket = document.createComponent({1}, "Bracket");
    const int baseOccurrence = document.addNestedComponentInstance(
        bracket, bolt, wb::InstanceTransform::identity(), true);
    const int extraOccurrence = document.addNestedComponentInstance(
        bracket, bolt, wb::InstanceTransform::translated(wb::Vec3(2.0, 0.0, 0.0)));
    const int topPlacement = document.addComponentInstance(
        bracket, wb::InstanceTransform::translated(wb::Vec3(10.0, 0.0, 0.0)));
    check(bolt > 0 && bracket > 0 && baseOccurrence > 0 && extraOccurrence > 0 &&
              topPlacement > 0,
          "the nested test model is built");
    document.clearHistory();

    check(!document.copyComponentInstances(
              {baseOccurrence}, wb::Vec3(0.0, 2.0, 0.0)),
          "a base occurrence cannot be copied as a placement");
    check(!document.copyComponentInstances({extraOccurrence}, wb::Vec3(0.0)),
          "copying a nested placement in place is refused");
    check(document.copyComponentInstances(
              {extraOccurrence}, wb::Vec3(0.0, 2.0, 0.0)),
          "a nested placement can be copied by a delta");
    check(document.componentInstances().size() == 4,
          "copying adds one nested placement");
    if (document.selection().instances.size() == 1) {
        const int copiedId = document.selection().instances.front();
        const wb::ComponentInstance* copied = document.componentInstance(copiedId);
        check(copied != nullptr && copied->parentId == bracket &&
                  copied->componentId == bolt && !copied->baseOccurrence &&
                  near(copied->transform.matrix[3], 2.0) &&
                  near(copied->transform.matrix[7], 2.0),
              "the copied nested placement keeps its parent and gains the delta");
    }
    check(document.undo() && document.componentInstances().size() == 3,
          "copying a nested placement is one undo step");

    document.selection().clear();
    document.selection().instances = {baseOccurrence};
    check(document.copySelectionToClipboard() == 0,
          "the clipboard skips a base occurrence");
    document.selection().instances = {extraOccurrence};
    check(document.copySelectionToClipboard() == 1,
          "the clipboard takes a nested placement");
    wb::Vec3 low(0.0), high(0.0);
    check(document.clipboardBounds(low, high), "the nested clipboard reports bounds");
    check(near(low.x, 2.0) && near(high.x, 3.0) && near(low.y, 0.0) && near(high.y, 1.0),
          "the clipboard bounds cover the nested placement's transformed face");
    check(document.pasteClipboard(wb::Vec3(0.0, 4.0, 0.0)),
          "the nested placement pastes beside itself");
    check(document.componentInstances().size() == 4,
          "pasting adds one nested placement");
    if (document.selection().instances.size() == 1) {
        const wb::ComponentInstance* pasted =
            document.componentInstance(document.selection().instances.front());
        check(pasted != nullptr && pasted->parentId == bracket && !pasted->baseOccurrence &&
                  near(pasted->transform.matrix[3], 2.0) &&
                  near(pasted->transform.matrix[7], 4.0),
              "the pasted nested placement keeps its parent and gains the paste delta");
    }
    check(document.undo() && document.componentInstances().size() == 3,
          "pasting a nested placement is one undo step");

    document.selection().clear();
    document.selection().instances = {baseOccurrence};
    check(!document.deleteSelection(), "deleting only a base occurrence is refused");
    check(document.componentInstances().size() == 3,
          "the refused base deletion leaves every placement alone");

    document.selection().clear();
    document.selection().instances = {extraOccurrence};
    check(document.deleteSelection(), "the nested extra placement can be deleted");
    check(document.componentInstances().size() == 2 &&
              document.componentInstance(baseOccurrence) != nullptr &&
              document.componentInstance(topPlacement) != nullptr,
          "deleting the nested placement leaves the base and root copy");
    check(document.components().size() == 2,
          "the parent definition survives with its base child");
    check(document.undo() && document.componentInstances().size() == 3,
          "undo restores the deleted nested placement");

    // Exploding the root placement materializes the whole nested tree.
    check(document.explodeComponentInstance(topPlacement),
          "the nested root placement explodes");
    check(document.componentInstances().size() == 2 &&
              document.componentInstance(topPlacement) == nullptr,
          "exploding the root placement removes only that placement");
    check(document.mesh().faceCount() == 5,
          "exploding materializes the parent and both nested occurrences, got " +
              std::to_string(document.mesh().faceCount()));
    check(document.selection().faces.size() == 3,
          "the three exploded faces become the selection");
    double looseMinX = 1e9, looseMaxX = -1e9;
    for (int face : document.selection().faces) {
        for (int vertex : document.mesh().faceLoop(face)) {
            const wb::Vec3& point = document.mesh().vertices()[vertex].position;
            looseMinX = std::min(looseMinX, point.x);
            looseMaxX = std::max(looseMaxX, point.x);
        }
    }
    check(near(looseMinX, 10.0) && near(looseMaxX, 15.0),
          "the exploded nested tree lands at the root placement transform");
    check(document.undo() && document.mesh().faceCount() == 2 &&
              document.componentInstances().size() == 3,
          "undo restores the root placement and removes the loose faces");

    // Exploding one nested placement materializes just that occurrence.
    check(document.explodeComponentInstance(extraOccurrence),
          "the nested extra placement explodes");
    check(document.mesh().faceCount() == 3 && document.componentInstances().size() == 2,
          "exploding one nested placement adds one loose face");
    const int explodedLoose = document.mesh().faceCount() - 1;
    double nestedMinX = 1e9, nestedMaxX = -1e9;
    for (int vertex : document.mesh().faceLoop(explodedLoose)) {
        const wb::Vec3& point = document.mesh().vertices()[vertex].position;
        nestedMinX = std::min(nestedMinX, point.x);
        nestedMaxX = std::max(nestedMaxX, point.x);
    }
    check(near(nestedMinX, 2.0) && near(nestedMaxX, 3.0),
          "the exploded nested face sits at its relative transform");
    check(document.undo() && document.mesh().faceCount() == 2 &&
              document.componentInstances().size() == 3,
          "undo restores the exploded nested placement");

    // Removing the parent definition drops its nested graph and top-level
    // placement, while the face-bearing child definition remains.
    check(document.removeComponent(bracket), "the parent definition is removed");
    check(document.components().size() == 1 && document.components().front().id == bolt,
          "the nested child definition survives its parent's removal");
    check(document.componentInstances().empty(),
          "removing the parent drops its nested and top-level placements");
    check(document.undo() && document.componentInstances().size() == 3 &&
              document.components().size() == 2,
          "undo restores the removed nested definition graph");
    checkValid(document, "after nested copy, paste, delete and explode");
}

/// An assembly definition with no faces of its own survives while it has child
/// placements, renders through them, and is pruned once its last child goes.
void facelessAssemblyLifecycle()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    const int part = document.createComponent({0}, "Part");
    const int assembly = document.createEmptyComponent("Assembly");
    check(part > 0 && assembly > 0, "the part and empty assembly exist");
    const int nestedPart = document.addNestedComponentInstance(
        assembly, part, wb::InstanceTransform::translated(wb::Vec3(0.0, 2.0, 0.0)));
    const int topAssembly = document.addComponentInstance(
        assembly, wb::InstanceTransform::translated(wb::Vec3(3.0, 0.0, 0.0)));
    check(nestedPart > 0 && topAssembly > 0, "the assembly nests a part and is placed");

    const wb::RenderMesh render = wb::renderDocument(document);
    int baseTriangles = 0;
    int topTriangles = 0;
    int nestedTriangles = 0;
    for (int id : render.triangleInstances) {
        if (id == 0) ++baseTriangles;
        if (id == topAssembly) ++topTriangles;
        if (id == nestedPart) ++nestedTriangles;
    }
    check(baseTriangles == 2 && topTriangles == 2 && nestedTriangles == 2,
          "the face-less assembly draws its child through the base and root placements");
    wb::Vec3 low(0.0), high(0.0);
    document.bounds(low, high);
    check(near(low.x, 0.0) && near(high.x, 4.0) && near(low.y, 0.0) && near(high.y, 3.0),
          "bounds cover the nested part through the face-less assembly");

    check(document.removeComponentInstance(nestedPart),
          "the assembly's only nested placement is removed");
    check(document.components().size() == 1 && document.components().front().id == part,
          "the empty assembly is pruned when it has no children left");
    check(document.componentInstances().empty(),
          "the pruned assembly's top-level placement is dropped too");
    check(document.undo() && document.components().size() == 2 &&
              document.componentInstances().size() == 2,
          "undo brings the pruned assembly and its placements back");
    checkValid(document, "after pruning an empty assembly");
}

/// Geometry drawn while a component is open joins that component, so leaving the
/// edit leaves the component whole.
void editingAComponentCapturesNewFaces()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
    const int component = document.createComponent({0}, "Plate");
    check(component > 0, "the plate is a component");
    check(document.componentFaces(component).size() == 1, "the component starts with one face");

    document.setActiveComponent(component);

    // A face drawn inside the component's face splits it: the new piece is part
    // of the component as well.
    check(document.addFace({wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(3.0, 1.0, 0.0),
                            wb::Vec3(3.0, 3.0, 0.0), wb::Vec3(1.0, 3.0, 0.0)}),
          "a face is drawn inside the open component");
    check(document.mesh().faceCount() == 2, "the component's face is split in two");
    check(document.componentFaces(component).size() == 2,
          "the new face joins the component, got " +
              std::to_string(document.componentFaces(component).size()));
    bool coversAll = true;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const std::vector<int> members = document.componentFaces(component);
        coversAll = coversAll && std::find(members.begin(), members.end(), face) != members.end();
    }
    check(coversAll, "every face of the model is in the component");

    // A face drawn away from the component while it is open belongs to it too:
    // everything created in the context is the context's.
    check(document.addFace({wb::Vec3(8.0, 0.0, 0.0), wb::Vec3(9.0, 0.0, 0.0),
                            wb::Vec3(9.0, 1.0, 0.0), wb::Vec3(8.0, 1.0, 0.0)}),
          "a face is drawn away from the component");
    check(document.componentFaces(component).size() == 3, "it joins the component as well, got " +
                                                              std::to_string(
                                                                  document.componentFaces(component)
                                                                      .size()));

    // Leaving the edit stops the capture.
    document.setActiveComponent(-1);
    check(document.addFace({wb::Vec3(0.0, 8.0, 0.0), wb::Vec3(1.0, 8.0, 0.0),
                            wb::Vec3(1.0, 9.0, 0.0), wb::Vec3(0.0, 9.0, 0.0)}),
          "a face is drawn after the component was closed");
    check(document.componentFaces(component).size() == 3,
          "geometry outside the edit does not join the component");

    check(document.undo(), "the last face is undone");
    check(document.componentFaces(component).size() == 3, "undo leaves the component as it was");
    check(document.undo(), "the face drawn in the component is undone");
    check(document.componentFaces(component).size() == 2,
          "undo restores the component membership of the captured face");

    // Erasing a member keeps the rest together.
    check(document.eraseFace(0), "a member face is erased");
    check(document.componentFaces(component).size() == 1, "the component keeps its other face");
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

int freeEdges(const wb::Document& document)
{
    int count = 0;
    for (int halfEdge = 0; halfEdge < document.mesh().halfEdgeCount(); ++halfEdge)
        if (document.mesh().halfEdges()[halfEdge].twin < 0) ++count;
    return count;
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

/// Escape abandons the action the tool is part-way through, not the tool: every
/// multi-step tool reports its pending state and clears it when it is restarted.
void toolsAbandonAHalfFinishedAction()
{
    Camera camera = testCamera();

    const auto plate = [](wb::Document& document) {
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                          wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
    };

    {
        wb::Document document;
        plate(document);
        wb::LineTool tool(document);
        tool.activate();
        tool.click(queryAt(camera, document, wb::Vec3(0.0, 2.0, 0.0)));
        check(tool.hasAnchor(), "a line anchor is a pending action");
        tool.activate();
        check(!tool.hasAnchor(), "restarting the line drops the anchor");
        check(document.mesh().faceCount() == 1, "abandoning the line changes nothing");
    }

    {
        wb::Document document;
        plate(document);
        wb::RectangleTool tool(document);
        tool.activate();
        tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
        check(tool.hasCorner(), "a rectangle corner is a pending action");
        tool.activate();
        check(!tool.hasCorner(), "restarting the rectangle drops the corner");
    }

    {
        wb::Document document;
        plate(document);
        wb::CircleTool tool(document, 24, "Circle");
        tool.activate();
        tool.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0)));
        check(tool.hasCentre(), "a circle centre is a pending action");
        tool.activate();
        check(!tool.hasCentre(), "restarting the circle drops the centre");
    }

    {
        wb::Document document;
        plate(document);
        wb::ArcTool tool(document);
        tool.activate();
        tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
        check(tool.hasStart(), "an arc start is a pending action");
        tool.activate();
        check(!tool.hasStart(), "restarting the arc drops the start");
    }

    {
        wb::Document document;
        plate(document);
        wb::MoveTool tool(document);
        tool.activate();
        tool.setSelection({0});
        tool.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0)));
        check(tool.hasBase(), "a move base point is a pending action");
        tool.activate();
        check(!tool.hasBase(), "restarting the move drops the base point");
    }

    {
        wb::Document document;
        plate(document);
        wb::TapeMeasureTool tool(document);
        tool.activate();
        tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
        check(tool.hasStart(), "a tape start is a pending action");
        tool.activate();
        check(!tool.hasStart(), "restarting the tape drops the start");
    }

    {
        wb::Document document;
        plate(document);
        wb::TextTool tool(document);
        tool.activate();
        tool.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
        check(tool.hasAnchor(), "a text anchor is a pending action");
        tool.activate();
        check(!tool.hasAnchor(), "restarting the text tool drops the anchor");
    }
}

void guidesSnapPoints()
{
    wb::Document document;
    Camera camera = testCamera();
    check(document.addGuide(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0)),
          "a guide is placed");

    const wb::InferQuery query = queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0));
    const wb::SnapHit hit = wb::infer(query);
    check(hit.valid && hit.kind == wb::SnapKind::OnGuide, "a point on a guide snaps to it");
    // The point comes from a ray/line intersection, so it is good to a few
    // nanometres rather than to the last bit.
    check(near(hit.point.x, 2.0, 1e-5) && near(hit.point.y, 0.0, 1e-5),
          "the snapped point lies on the guide");

    // Away from the guide, ordinary inference is unaffected.
    const wb::InferQuery offGuide = queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0));
    check(wb::infer(offGuide).kind != wb::SnapKind::OnGuide, "a guide does not magnetise the area");
}

/// A guide is reference geometry, but it is still a line the user put on the
/// canvas: the Select tool picks it, Delete removes it in one step, and undo puts
/// it back.
void selectingAGuideDeletesIt()
{
    wb::Document document;
    Camera camera = testCamera();
    check(document.addGuide(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0)),
          "a guide is placed to be picked");

    wb::SelectTool tool(document);
    tool.activate();
    const wb::InferQuery query = queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0));
    tool.hover(query);
    check(tool.hoveredKind() == wb::SelectionKind::Guide && tool.hoveredGuide() == 0,
          "the pointer over a guide hovers it");
    check(tool.click(query, false), "clicking a guide selects it");
    check(document.selection().guides.size() == 1 && document.selection().guides.front() == 0,
          "the guide is in the selection");

    // Away from the guide the click clears it, the same as it clears anything.
    check(tool.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0)), false),
          "clicking empty space clears the guide");
    check(document.selection().guides.empty(), "the guide left the selection");

    // Shift-click adds it back, so a guide can be picked up alongside geometry.
    tool.click(query, true);
    check(document.selection().guides.size() == 1, "Shift-click adds a guide");

    check(document.deleteSelection(), "Delete removes the selected guide");
    check(document.guides().empty(), "the guide is gone");
    check(document.undo(), "removing the guide is one undo step");
    check(document.guides().size() == 1, "undo brings the guide back");
}

/// Deleting the endpoint of a line drawn across a face must dissolve that line
/// and heal the two halves back into the square — not remove the faces.
void deletingACutEndpointDissolvesTheLine()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    check(document.addEdge(wb::Vec3(2.0, 0.0, 0.0), wb::Vec3(2.0, 2.0, 0.0)),
          "the line splits the square");
    check(document.mesh().faceCount() == 2 && document.mesh().vertexCount() == 6 &&
              document.mesh().edgeCount() == 7,
          "two halves, six corners and seven edges");

    Camera camera = testCamera();
    wb::SelectTool select(document);
    select.activate();
    const wb::InferQuery end = queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0), 10.0);
    select.hover(end);
    check(select.hoveredKind() == wb::SelectionKind::Vertex, "the endpoint is a vertex");
    check(select.click(end, false), "clicking selects the endpoint");
    check(document.selection().vertices.size() == 1, "one endpoint is selected");

    check(document.deleteSelection(), "Delete removes the endpoint");
    check(document.mesh().faceCount() == 1, "the two halves heal into one, got " +
                                               std::to_string(document.mesh().faceCount()));
    check(document.mesh().vertexCount() == 4, "the endpoint is gone, got " +
                                                 std::to_string(document.mesh().vertexCount()) +
                                                 " vertices");
    check(document.mesh().edgeCount() == 4, "the line is gone, got " +
                                               std::to_string(document.mesh().edgeCount()) +
                                               " edges");
    check(near(area(document), 8.0, 1e-6), "the square keeps its area");
    checkValid(document, "after deleting a cut endpoint");

    check(document.undo(), "the delete is one undo step");
    check(document.mesh().faceCount() == 2 && document.mesh().vertexCount() == 6,
          "undo puts the line and the endpoint back");

    // The other endpoint behaves the same way.
    const wb::InferQuery top = queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0), 10.0);
    select.hover(top);
    check(select.hoveredKind() == wb::SelectionKind::Vertex, "the top endpoint is a vertex");
    check(select.click(top, false), "the top endpoint is selected");
    check(document.deleteSelection(), "Delete removes the top endpoint");
    check(document.mesh().faceCount() == 1 && document.mesh().vertexCount() == 4,
          "the square returns from the top too");
    checkValid(document, "after deleting the top endpoint");

    // A corner with no seam through it is not a line endpoint: it keeps the old
    // behaviour of taking the faces around it.
    {
        wb::Document box;
        box.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                     wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        check(box.extrudeFace(0, 2.0) >= 0, "the box is built");
        wb::SelectTool cornerSelect(box);
        cornerSelect.activate();
        const wb::InferQuery corner =
            queryAt(camera, box, wb::Vec3(0.0, 0.0, 2.0), 10.0);
        cornerSelect.hover(corner);
        check(cornerSelect.hoveredKind() == wb::SelectionKind::Vertex,
              "the box corner is a vertex");
        cornerSelect.click(corner, false);
        check(box.deleteSelection(), "Delete removes the box corner");
        check(box.mesh().faceCount() == 3,
              "its three faces go with it, got " +
                  std::to_string(box.mesh().faceCount()));
        checkValid(box, "after deleting a box corner");
    }
}

/// Delete on a face, edge or vertex of a component deletes the whole component,
/// as one undo step. Inside the open component the piece itself is still what
/// goes, because that is what editing a component is for.
void deletingAComponentMemberDeletesTheComponent()
{
    const auto build = [](wb::Document& document) {
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                          wb::Vec3(6.0, 2.0, 0.0), wb::Vec3(4.0, 2.0, 0.0)});
        document.addFace({wb::Vec3(0.0, 4.0, 0.0), wb::Vec3(2.0, 4.0, 0.0),
                          wb::Vec3(2.0, 6.0, 0.0), wb::Vec3(0.0, 6.0, 0.0)});
        return document.createComponent({0, 1}, "Frame");
    };
    const auto edgeBetween = [](const wb::Document& document, const wb::Vec3& a,
                                const wb::Vec3& b) {
        const wb::Mesh& mesh = document.mesh();
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = mesh.halfEdges()[h];
            if (edge.next < 0) continue;
            const wb::Vec3& p = mesh.vertices()[edge.origin].position;
            const wb::Vec3& q = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
            const bool forward = near(p.x, a.x) && near(p.y, a.y) && near(p.z, a.z) &&
                                 near(q.x, b.x) && near(q.y, b.y) && near(q.z, b.z);
            const bool backward = near(p.x, b.x) && near(p.y, b.y) && near(p.z, b.z) &&
                                  near(q.x, a.x) && near(q.y, a.y) && near(q.z, a.z);
            if (forward || backward) return h;
        }
        return -1;
    };

    {
        wb::Document document;
        const int component = build(document);
        check(component > 0, "the component is made");
        const int edge = edgeBetween(document, wb::Vec3(0.0, 0.0, 0.0),
                                    wb::Vec3(2.0, 0.0, 0.0));
        check(edge >= 0, "the component's edge is found");
        document.selection() = wb::Selection{{}, {edge}, {}, {}, {}, {}, {}, {}, {}};
        check(document.deleteSelection(), "deleting an edge deletes the component");
        check(document.mesh().faceCount() == 1,
              "only the face outside the component is left, got " +
                  std::to_string(document.mesh().faceCount()));
        check(document.componentFaces(component).empty(), "the component is gone");
        check(document.looseEdges().empty(),
              "the component's edges are not left behind as drawn lines, got " +
                  std::to_string(document.looseEdges().size()));

        check(document.undo(), "the component delete is one undo step");
        check(document.mesh().faceCount() == 3, "undo restores both faces, got " +
                                                    std::to_string(document.mesh().faceCount()));
        check(document.componentFaces(component).size() == 2,
              "undo restores the component's membership");
    }

    {
        wb::Document document;
        const int component = build(document);
        check(component > 0, "the second component is made");
        int vertex = -1;
        for (int v = 0; v < document.mesh().vertexCount(); ++v) {
            const wb::Vec3& p = document.mesh().vertices()[v].position;
            if (near(p.x, 0.0) && near(p.y, 0.0) && near(p.z, 0.0)) vertex = v;
        }
        check(vertex >= 0, "the component's corner is found");
        document.selection() = wb::Selection{{}, {}, {vertex}, {}, {}, {}, {}, {}, {}};
        check(document.deleteSelection(), "deleting a vertex deletes the component");
        check(document.mesh().faceCount() == 1,
              "only the face outside the component is left after a vertex delete, got " +
                  std::to_string(document.mesh().faceCount()));
        check(document.componentFaces(component).empty(), "the component is gone after a vertex delete");
    }

    {
        // The reported case: a cube made a component, one border picked with
        // the pointer, then Delete.
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        check(document.extrudeFace(0, 2.0) >= 0, "the cube is built");
        std::vector<int> allFaces;
        for (int face = 0; face < document.mesh().faceCount(); ++face) allFaces.push_back(face);
        const int cube = document.createComponent(allFaces, "Cube");
        check(cube > 0 && document.componentFaces(cube).size() == 6,
              "the cube is a six-face component");

        wb::SelectTool select(document);
        select.activate();
        check(select.click(queryAt(camera, document, wb::Vec3(1.0, 0.0, 2.0)), false),
              "a click on the cube's top edge selects something");
        check(select.hoveredKind() == wb::SelectionKind::Edge,
              "the edge is under the pointer");
        check(select.selection().size() == 6,
              "the edge click selects all six faces, got " +
                  std::to_string(select.selection().size()));
        check(document.deleteSelection(), "Delete removes the whole cube");
        check(document.mesh().faceCount() == 0,
              "no face of the cube is left, got " +
                  std::to_string(document.mesh().faceCount()));
        check(document.mesh().halfEdgeCount() == 0 && document.mesh().vertexCount() == 0,
              "no edge or corner of the cube is left, got " +
                  std::to_string(document.mesh().halfEdgeCount()) + " edges and " +
                  std::to_string(document.mesh().vertexCount()) + " vertices");
        check(document.looseEdges().empty(),
              "the cube's edges are not left behind as drawn lines, got " +
                  std::to_string(document.looseEdges().size()));
        check(document.componentFaces(cube).empty(), "the cube component is gone");
        check(document.undo(), "the cube delete is one undo step");
        check(document.mesh().faceCount() == 6 && document.componentFaces(cube).size() == 6,
              "undo restores the cube and its membership");
    }

    {
        wb::Document document;
        const int component = build(document);
        check(component > 0, "the third component is made");
        document.setActiveComponent(component);
        document.selection().faces = {0};
        check(document.deleteSelection(), "a face inside the open component deletes");
        check(document.mesh().faceCount() == 2,
              "only the selected face goes while its component is open, got " +
                  std::to_string(document.mesh().faceCount()));
        check(document.componentFaces(component).size() == 1,
              "the open component keeps its other face");
        document.setActiveComponent(-1);
    }
}

void deleteRemovesTheSelection()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                      wb::Vec3(6.0, 2.0, 0.0), wb::Vec3(4.0, 2.0, 0.0)});
    check(document.mesh().faceCount() == 2, "two faces exist");

    document.selection().faces = {0, 1};
    check(document.deleteSelection(), "the selection deletes");
    check(document.mesh().faceCount() == 0, "both selected faces are gone");
    check(document.deleteSelection() == false, "an empty mesh deletes nothing twice");

    check(document.undo(), "deleting the selection is one undo step");
    check(document.mesh().faceCount() == 2, "undo brings both faces back");
}

void eraserRemovesTextLabels()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(3.0, 0.0, 0.0),
                      wb::Vec3(3.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)});
    check(document.addText(wb::Vec3(1.0, 1.0, 0.0), "Door"), "a label is placed");

    wb::EraserTool eraser(document);
    eraser.activate();
    const wb::InferQuery label = queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0));
    eraser.hover(label);
    check(eraser.hoveredText() == 0, "the label under the cursor is picked");
    check(eraser.click(label), "clicking the label erases it");
    check(document.texts().empty(), "the label is gone");

    check(document.undo(), "erasing a label is undoable");
    check(document.texts().size() == 1, "undo brings the label back");
}

void textToolPlacesALabel()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::TextTool text(document);
    text.activate();
    check(!text.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the text click only sets the anchor");
    check(text.hasAnchor(), "the label anchor is held");
    check(!text.setText(""), "an empty label is refused");

    check(text.setText("Door"), "typing a label places it");
    check(document.texts().size() == 1, "one label exists");
    if (!document.texts().empty()) {
        check(document.texts().front().text == "Door", "the label text is kept");
        check(glm::distance(document.texts().front().position, wb::Vec3(1.0, 1.0, 0.0)) < 1e-6,
              "the label sits at the clicked point");
    }

    check(document.undo(), "a label is undoable");
    check(document.texts().empty(), "undo removes the label");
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

/// Stable ids carry a selection across an edit that renumbers faces, and group
/// membership is held by id so it survives an edit that removes a member.
void stableIdsKeepSelectionAndGroups()
{
    {
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                          wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
        document.addFace({wb::Vec3(3.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                          wb::Vec3(4.0, 1.0, 0.0), wb::Vec3(3.0, 1.0, 0.0)});

        wb::SelectTool select(document);
        select.activate();
        check(select.click(queryAt(camera, document, wb::Vec3(3.5, 0.5, 0.0)), false),
              "the second face is selected");
        const int selectedId = document.mesh().faceId(select.selection().front());

        // Erasing the first face shifts the second face from index 1 to 0.
        check(document.eraseFace(0), "the first face is erased");
        check(select.selection().size() == 1 && select.selection().front() == 0,
              "the selection follows the face to its new index");
        check(document.mesh().faceId(select.selection().front()) == selectedId,
              "the face kept its stable id");
        check(document.mesh().faceIndexById(selectedId) == 0,
              "the id resolves to the same face");
    }

    {
        wb::Document document;
        Camera camera = testCamera();
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                          wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
        document.addFace({wb::Vec3(2.0, 0.0, 0.0), wb::Vec3(3.0, 0.0, 0.0),
                          wb::Vec3(3.0, 1.0, 0.0), wb::Vec3(2.0, 1.0, 0.0)});

        const int group = document.createGroup({0, 1}, "Pair");
        check(group > 0, "the selected faces form a group");
        check(document.faceIsGrouped(0) && document.faceIsGrouped(1),
              "both faces report as grouped");

        wb::SelectTool select(document);
        select.activate();
        check(select.click(queryAt(camera, document, wb::Vec3(0.5, 0.5, 0.0)), false),
              "clicking one grouped face selects something");
        check(select.selection().size() == 2, "the whole group is selected, got " +
                                                   std::to_string(select.selection().size()));

        check(select.click(queryAt(camera, document, wb::Vec3(0.5, 0.5, 0.0)), true),
              "Shift-clicking a grouped face toggles the group");
        check(select.selection().empty(), "the whole group is deselected");

        // Removing a member prunes it from the group rather than leaving a
        // dangling id behind.
        check(document.eraseFace(0), "one grouped face is erased");
        check(document.groups().size() == 1, "the group survives with its other member");
        if (!document.groups().empty()) {
            check(document.groups().front().faceIds.size() == 1,
                  "the erased member is dropped from the group");
            check(document.groupFacesForFace(0).size() == 1,
                  "the remaining face still resolves as grouped");
        }

        check(document.undo(), "the erase is undoable");
        check(document.groups().size() == 1 && document.groups().front().faceIds.size() == 2,
              "undo restores the group membership too");
    }

    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                          wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
        const int group = document.createGroup({0}, "Old name");
        check(document.renameGroup(group, "New name"), "a group can be renamed");
        check(document.groups().front().name == "New name", "the new name is stored");
        check(!document.renameGroup(group, "New name"),
              "renaming to the same name records nothing");
        check(document.undo(), "a rename is undoable");
        check(document.groups().front().name == "Old name", "undo restores the old name");
    }
}

/// Undo restores the selection that was current when the undone edit happened.
void selectionSurvivesUndo()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

    wb::SelectTool select(document);
    select.activate();
    select.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)), false);
    check(select.selection().size() == 1, "the face is selected");

    wb::MoveTool move(document);
    move.activate();
    move.setSelection(select.selection());
    move.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
    check(move.click(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0))),
          "the selected face moves");

    check(document.undo(), "the move is undone");
    check(select.selection().size() == 1 && select.selection()[0] == 0,
          "undo restores the selection with the geometry");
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

void filletToolRoundsAnEdge()
{
    Camera camera = testCamera();
    camera.orbit(-0.4, 0.4);

    wb::Document document;
    document.addFace({{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 1.0, 0.0}});
    document.extrudeFace(0, 1.0);
    check(document.mesh().faceCount() == 6, "1m box created with 6 faces");

    wb::FilletTool tool(document);
    tool.activate();
    check(!tool.hasEdge(), "fillet tool starts idle");

    const wb::Vec3 edgeMid(1.0, 0.0, 0.5);
    wb::InferQuery query = queryAt(camera, document, edgeMid, 8.0);
    tool.hover(query);
    check(tool.hoveredEdge() >= 0, "the vertical corner edge is hovered");
    check(tool.previewLines().size() > 2,
          "hovering shows the rounded fillet, not just the edge");

    check(!tool.click(query), "first click selects edge without modifying the model");
    check(tool.hasEdge(), "edge is selected for filleting");

    check(tool.previewRadius(0.2), "previewing a 0.2m radius succeeds");
    check(tool.previewLines().size() > 4, "fillet preview lines are generated");

    const std::uint64_t revBefore = document.revision();
    check(tool.applyRadius(0.2), "applying 0.2m fillet succeeds");
    check(document.revision() > revBefore, "document revision advanced after fillet");
    check(document.mesh().faceCount() == 10, "filleted box has 10 faces");
    checkValid(document, "filleted mesh validates");

    check(document.undo(), "fillet can be undone");
    check(document.mesh().faceCount() == 6, "undo restores 6-face box");
    checkValid(document, "undone mesh validates");

    check(document.redo(), "fillet can be redone");
    check(document.mesh().faceCount() == 10, "redo restores 10-face filleted box");
    checkValid(document, "redone mesh validates");

    // A refused commit explains itself, so the tool does not look broken.
    tool.activate();
    tool.hover(query);
    tool.click(query);
    check(tool.hasEdge(), "an edge is selected again");
    check(!tool.applyRadius(5.0), "an over-large radius is refused");
    const std::string refused = tool.prompt(wb::Unit::Millimeter).text;
    check(refused.find("refused") != std::string::npos,
          "the status line explains the refusal, got: " + refused);
    checkValid(document, "a refused fillet leaves the mesh valid");

    // Hovering an edge starts a new attempt, so the old refusal must not stay on
    // the status line until the next click.
    tool.hover(query);
    check(tool.hoveredEdge() >= 0, "an edge is hovered after the refusal");
    const std::string retry = tool.prompt(wb::Unit::Millimeter).text;
    check(retry.find("refused") == std::string::npos,
          "hovering a new edge clears the last refusal, got: " + retry);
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

void faceInferenceIsDepthOrdered()
{
    wb::Mesh mesh;
    check(mesh.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                              wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}) >= 0,
          "the lower face is built");
    // Large enough that the perspective ray through the lower face also meets
    // the upper one.
    check(mesh.addFaceWelded({wb::Vec3(-5.0, -5.0, 2.0), wb::Vec3(5.0, -5.0, 2.0),
                              wb::Vec3(5.0, 5.0, 2.0), wb::Vec3(-5.0, 5.0, 2.0)}) >= 0,
          "the upper face is built");

    Camera camera = testCamera();
    glm::dvec2 screen;
    check(camera.project(wb::Vec3(0.5, 0.5, 0.0), screen), "the face centre projects");
    wb::InferQuery query;
    query.mesh = &mesh;
    query.camera = &camera;
    query.tolerancePixels = 6.0;
    query.screen = screen;
    const wb::SnapHit hit = wb::infer(query);
    check(hit.valid && hit.kind == wb::SnapKind::OnFace,
          "the cursor snaps to a face, got " + std::string(wb::snapLabel(hit.kind)));
    check(near(hit.point.z, 2.0, 1e-9),
          "the nearer parallel face wins, got z " + std::to_string(hit.point.z));
}

void picksFacesWithOpenings()
{
    wb::Mesh mesh;
    check(mesh.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                              wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}) >= 0,
          "the ring sheet is built");
    const int inner = mesh.splitFaceByInnerLoop(
        0, {wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(3.0, 1.0, 0.0), wb::Vec3(3.0, 3.0, 0.0),
            wb::Vec3(1.0, 3.0, 0.0)});
    check(inner == 1, "the opening has a removable fill face");
    check(mesh.removeFace(inner), "the fill face is erased");

    Camera camera;
    camera.setViewport(800, 600);
    camera.setTarget(wb::Vec3(2.0, 2.0, 0.0));
    camera.setDistance(10.0);

    glm::dvec2 centre;
    check(camera.project(wb::Vec3(2.0, 2.0, 0.0), centre),
          "the opening centre projects");
    check(wb::pickFace(mesh, camera, centre) == -1,
          "picking through the opening finds no face");

    glm::dvec2 ringPoint;
    check(camera.project(wb::Vec3(0.5, 0.5, 0.0), ringPoint),
          "a ring point projects");
    check(wb::pickFace(mesh, camera, ringPoint) == 0, "the ring itself is still pickable");

    wb::InferQuery query;
    query.mesh = &mesh;
    query.camera = &camera;
    query.tolerancePixels = 6.0;
    query.screen = centre;
    const wb::SnapHit hit = wb::infer(query);
    check(hit.kind != wb::SnapKind::OnFace,
          "the opening is not offered as a face snap, got " +
              std::string(wb::snapLabel(hit.kind)));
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

void identityTransformRecordsNothing()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

    const std::uint64_t revision = document.revision();
    check(!document.scaleVertices({0, 1, 2, 3}, wb::Vec3(0.0), 1.0),
          "an identity scale is refused by the document");
    check(document.revision() == revision, "a refused identity scale records no revision");
    check(!document.scaleVertices({0, 1, 2, 3}, wb::Vec3(0.0), wb::Vec3(1.0, 1.0, 1.0)),
          "an identity per-axis scale is refused by the document");
    check(document.revision() == revision,
          "a refused identity per-axis scale records no revision");
    checkValid(document, "after identity scales");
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

/// Move, Rotate and Scale pick like the selection tool: a click on a component
/// face takes the whole component, so the object is moved as one; a face that
/// belongs to no collection is still taken on its own.
void objectToolsTakeTheWholeComponent()
{
    wb::Document document;
    Camera camera = testCamera();
    for (int i = 0; i < 2; ++i) {
        const double x = i * 4.0;
        document.addFace({wb::Vec3(x, 0.0, 0.0), wb::Vec3(x + 2.0, 0.0, 0.0),
                          wb::Vec3(x + 2.0, 2.0, 0.0), wb::Vec3(x, 2.0, 0.0)});
    }
    document.addFace({wb::Vec3(0.0, 4.0, 0.0), wb::Vec3(2.0, 4.0, 0.0),
                      wb::Vec3(2.0, 6.0, 0.0), wb::Vec3(0.0, 6.0, 0.0)});
    const int component = document.createComponent({0, 1}, "Frame");
    check(component > 0, "the two plates form a component");

    wb::MoveTool move(document);
    move.activate();
    check(!move.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the first click sets the base point");
    check(move.faces().size() == 2, "the move picks the whole component, got " +
                                       std::to_string(move.faces().size()));
    const wb::Vec3 grab = move.base();
    move.hover(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0)));
    const wb::Vec3 drag = move.snap().point - grab;
    check(move.click(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0))),
          "the second click moves the selection");
    check(near(document.mesh().faceCenter(0).x, 1.0 + drag.x, 1e-6),
          "the clicked face moved by the drag, at " +
              std::to_string(document.mesh().faceCenter(0).x));
    check(near(document.mesh().faceCenter(1).x, 5.0 + drag.x, 1e-6),
          "the component's other face moved with it, at " +
              std::to_string(document.mesh().faceCenter(1).x));
    check(drag.x > 0.3, "the drag took the component to the right, got " +
                            std::to_string(drag.x));
    checkValid(document, "after moving a component");

    wb::MoveTool plain(document);
    plain.activate();
    plain.click(queryAt(camera, document, wb::Vec3(1.0, 5.0, 0.0)));
    check(plain.faces().size() == 1, "a face outside any collection is picked on its own, got " +
                                         std::to_string(plain.faces().size()));

    // While a component is open the click stays on the face, as with Select.
    document.setActiveComponent(component);
    wb::MoveTool editing(document);
    editing.activate();
    editing.click(queryAt(camera, document, wb::Vec3(2.5, 1.0, 0.0)));
    check(editing.faces().size() == 1,
          "inside the open component the move takes one face, got " +
              std::to_string(editing.faces().size()));
}

/// An edge or a vertex is as much part of a component as a face is: picking one
/// selects the whole object, both in Select and in the direct grab of Move,
/// Rotate and Scale. Move also moves on to a component pressed while another is
/// selected, so a row of them can be placed without returning to the pointer.
void componentEdgesPickTheWholeObject()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                      wb::Vec3(6.0, 2.0, 0.0), wb::Vec3(4.0, 2.0, 0.0)});
    document.addFace({wb::Vec3(0.0, 4.0, 0.0), wb::Vec3(2.0, 4.0, 0.0),
                      wb::Vec3(2.0, 6.0, 0.0), wb::Vec3(0.0, 6.0, 0.0)});
    const int frame = document.createComponent({0, 1}, "Frame");
    const int plate = document.createComponent({2}, "Plate");
    check(frame > 0 && plate > 0, "the two components are made");

    const wb::Vec3 edgePoint(4.0, 1.0, 0.0);  // middle of the second face's left edge
    const wb::Vec3 vertexPoint(2.0, 2.0, 0.0);

    // Select: an edge or a vertex of a component takes both of its faces, and a
    // Shift-click on the same edge toggles the whole object off.
    {
        wb::SelectTool select(document);
        select.activate();
        check(select.click(queryAt(camera, document, edgePoint), false),
              "an edge click selects something");
        check(select.hoveredKind() == wb::SelectionKind::Edge,
              "the edge itself is under the cursor");
        check(select.selection().size() == 2,
              "an edge click takes the whole component, got " +
                  std::to_string(select.selection().size()));
        check(select.click(queryAt(camera, document, edgePoint), true),
              "Shift-clicking the edge toggles the object");
        check(select.selection().empty(), "the whole component is deselected");

        check(select.click(queryAt(camera, document, vertexPoint), false),
              "a vertex click selects something");
        check(select.hoveredKind() == wb::SelectionKind::Vertex,
              "the vertex itself is under the cursor");
        check(select.selection().size() == 2,
              "a vertex click takes the whole component, got " +
                  std::to_string(select.selection().size()));
        check(select.edgeSelection().empty(), "no stray edge is selected beside it");

        // While the component is open the edge stays the target, as with faces.
        select.setFaceScope(document.componentFaces(frame));
        check(select.click(queryAt(camera, document, edgePoint), false),
              "an edge inside the open component is selectable");
        check(select.selection().empty() && select.edgeSelection().size() == 1,
              "inside the edit only the edge is selected, got " +
                  std::to_string(select.selection().size()) + " faces and " +
                  std::to_string(select.edgeSelection().size()) + " edges");
        select.setFaceScope({});
    }

    // Move: with nothing selected, an edge grab takes the whole component; then
    // pressing the other component switches the target instead of dragging the
    // first one again.
    {
        wb::MoveTool move(document);
        move.activate();
        check(!move.click(queryAt(camera, document, edgePoint)),
              "the edge press sets a base point");
        check(move.faces().size() == 2,
              "an unselected edge grab takes the whole component, got " +
                  std::to_string(move.faces().size()));
        check(document.selection().faces.size() == 2,
              "the grab is written to the document selection too, got " +
                  std::to_string(document.selection().faces.size()) + " faces");
        const wb::Vec3 grab = move.base();
        move.hover(queryAt(camera, document, wb::Vec3(5.0, 1.0, 0.0)));
        const wb::Vec3 drag = move.snap().point - grab;
        check(move.click(queryAt(camera, document, wb::Vec3(5.0, 1.0, 0.0))),
              "the edge grab moves the component");
        check(drag.x > 0.3, "the drag took the component to the right, got " +
                                std::to_string(drag.x));
        check(near(document.mesh().faceCenter(1).x, 5.0 + drag.x, 1e-6),
              "the second face moved with the edge, at " +
                  std::to_string(document.mesh().faceCenter(1).x));

        const double frameX = document.mesh().faceCenter(0).x;
        check(!move.click(queryAt(camera, document, wb::Vec3(1.0, 5.0, 0.0))),
              "pressing the other component sets a base point");
        check(move.faces().size() == 1 && move.faces().front() == 2,
              "the pressed component becomes the target, got " +
                  std::to_string(move.faces().size()) + " faces");
        check(document.selection().faces.size() == 1 &&
                  document.selection().faces.front() == 2,
              "the switched target is the document selection too");
        const wb::Vec3 grabPlate = move.base();
        move.hover(queryAt(camera, document, wb::Vec3(2.0, 5.0, 0.0)));
        const wb::Vec3 plateDrag = move.snap().point - grabPlate;
        check(move.click(queryAt(camera, document, wb::Vec3(2.0, 5.0, 0.0))),
              "the second component moves");
        check(near(document.mesh().faceCenter(2).x, 1.0 + plateDrag.x, 1e-6),
              "the plate moved by its own drag, at " +
                  std::to_string(document.mesh().faceCenter(2).x));
        check(near(document.mesh().faceCenter(0).x, frameX, 1e-9),
              "the frame stayed where it was, at " +
                  std::to_string(document.mesh().faceCenter(0).x));
        checkValid(document, "after moving two components in one Move session");
    }

    // Rotate and Scale follow the same rule when they pick an edge themselves.
    {
        wb::Document other;
        other.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                       wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        other.addFace({wb::Vec3(0.0, 2.0, 0.0), wb::Vec3(2.0, 2.0, 0.0),
                       wb::Vec3(2.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
        other.addFace({wb::Vec3(0.0, 6.0, 0.0), wb::Vec3(2.0, 6.0, 0.0),
                       wb::Vec3(2.0, 8.0, 0.0), wb::Vec3(0.0, 8.0, 0.0)});
        check(other.createComponent({0, 1}, "Board") > 0, "the board is a component");
        const int smallPlate = other.createComponent({2}, "Plate");
        check(smallPlate > 0, "the plate is a component");

        wb::RotateTool rotate(other);
        rotate.activate();
        rotate.click(queryAt(camera, other, wb::Vec3(1.0, 0.0, 0.0)));
        check(rotate.faces().size() == 2,
              "an edge rotated the whole component, got " +
                  std::to_string(rotate.faces().size()));
        check(other.selection().faces.size() == 2,
              "rotate writes its pick to the document selection too");

        wb::ScaleTool scale(other);
        scale.activate();
        scale.click(queryAt(camera, other, wb::Vec3(1.0, 0.0, 0.0)));
        check(scale.faces().size() == 2,
              "an edge scaled the whole component, got " +
                  std::to_string(scale.faces().size()));
        check(other.selection().faces.size() == 2,
              "scale writes its pick to the document selection too");

        // Both transform tools move on to a pressed component, like Move.
        wb::RotateTool rotateSwitch(other);
        rotateSwitch.activate();
        rotateSwitch.setSelection({0, 1}, {}, {});
        rotateSwitch.click(queryAt(camera, other, wb::Vec3(1.0, 7.0, 0.0)));
        check(rotateSwitch.faces().size() == 1 && rotateSwitch.faces().front() == 2,
              "rotate switches to the pressed component, got " +
                  std::to_string(rotateSwitch.faces().size()) + " faces");
        check(other.selection().faces.size() == 1 &&
                  other.selection().faces.front() == 2,
              "the rotate switch reaches the document selection");

        wb::ScaleTool scaleSwitch(other);
        scaleSwitch.activate();
        scaleSwitch.setSelection({0, 1}, {}, {});
        scaleSwitch.click(queryAt(camera, other, wb::Vec3(1.0, 7.0, 0.0)));
        check(scaleSwitch.faces().size() == 1 && scaleSwitch.faces().front() == 2,
              "scale switches to the pressed component, got " +
                  std::to_string(scaleSwitch.faces().size()) + " faces");
        check(other.selection().faces.size() == 1 &&
                  other.selection().faces.front() == 2,
              "the scale switch reaches the document selection");

        // A point selected with the pointer survives a switch to a transform
        // tool, which has no point target to mirror.
        const int point = other.addPoint(wb::Vec3(3.0, 3.0, 0.0));
        check(point >= 0, "a point is placed");
        other.selection().points = {point};
        wb::RotateTool emptyRotate(other);
        emptyRotate.setSelection({}, {}, {});
        check(other.selection().points.size() == 1,
              "an empty transform selection leaves the selected point alone");
    }
}

/// A point left with the line tool is an entity of its own: drawn, selectable,
/// movable and erasable, unlike a point along an edge or a snap marker.
void pointsFromTheLineToolAreTheirOwnEntity()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::LineTool line(document);
    line.activate();
    check(!line.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the first line click only anchors");
    check(document.points().empty(), "an anchor alone leaves no point behind");
    check(line.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "clicking the anchor again leaves a point");
    check(document.points().size() == 1, "one point exists, got " +
                                             std::to_string(document.points().size()));
    if (!document.points().empty()) {
        check(near(document.points().front().position.x, 1.0, 1e-9) &&
                  near(document.points().front().position.y, 1.0, 1e-9),
              "the point sits where it was clicked");
    }
    check(!line.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the same point is not left twice");
    check(document.points().size() == 1, "still one point");

    wb::SelectTool select(document);
    select.activate();
    check(select.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)), false),
          "the point is clickable");
    check(select.pointSelection().size() == 1 && select.selection().empty(),
          "the click selects the point, not a face");

    // The move picks the point up on its own when nothing is selected.
    wb::MoveTool move(document);
    move.activate();
    check(!move.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the move takes the point as its base");
    check(move.points().size() == 1, "the move picked the point, got " +
                                         std::to_string(move.points().size()));
    const wb::Vec3 pointGrab = move.base();
    move.hover(queryAt(camera, document, wb::Vec3(2.5, 1.0, 0.0)));
    const wb::Vec3 pointDrag = move.snap().point - pointGrab;
    check(move.click(queryAt(camera, document, wb::Vec3(2.5, 1.0, 0.0))),
          "the point moves");
    check(near(document.points().front().position.x, 1.0 + pointDrag.x, 1e-6),
          "the point landed by the drag, at " +
              std::to_string(document.points().front().position.x));
    check(pointDrag.x > 1.0, "the drag took the point to the right, got " +
                                 std::to_string(pointDrag.x));

    check(document.undo(), "the move can be undone");
    check(near(document.points().front().position.x, 1.0, 1e-6), "undo puts the point back");

    wb::EraserTool eraser(document);
    eraser.activate();
    eraser.hover(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
    check(eraser.hoveredPoint() == 0, "the eraser sees the point, got " +
                                          std::to_string(eraser.hoveredPoint()));
    check(eraser.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the eraser removes the point");
    check(document.points().empty(), "the point is gone");
    check(document.undo(), "the erase can be undone");
    check(document.points().size() == 1, "undo brings the point back");

    // Delete works with a selected point as well.
    select.activate();
    select.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)), false);
    check(document.deleteSelection(), "Delete removes a selected point");
    check(document.points().empty(), "the selected point is gone");
    check(document.undo(), "the delete can be undone");
    check(document.points().size() == 1, "undo brings the deleted point back");

    // A single click that never becomes a segment leaves a point when the
    // action ends: the user marked a spot with the line tool and stopped there.
    wb::LineTool lone(document);
    lone.activate();
    check(!lone.click(queryAt(camera, document, wb::Vec3(4.0, 1.0, 0.0))),
          "the line anchors without drawing");
    check(document.points().size() == 1, "a pending click adds nothing yet");
    check(lone.commitPendingPoint(), "finishing after one click leaves a point");
    check(document.points().size() == 2, "the point is there, got " +
                                             std::to_string(document.points().size()));
    check(!lone.commitPendingPoint(), "the point is only left once");

    // A click that became a segment leaves nothing extra behind.
    lone.activate();
    check(!lone.click(queryAt(camera, document, wb::Vec3(6.0, 1.0, 0.0))),
          "the next line anchors");
    check(lone.click(queryAt(camera, document, wb::Vec3(7.0, 1.0, 0.0))),
          "the second click draws the segment");
    check(!lone.commitPendingPoint(), "a drawn segment leaves no point");
    check(document.points().size() == 2, "still two points, got " +
                                             std::to_string(document.points().size()));
}

/// A line drawn outside the mesh is an entity of its own: the selection tool
/// takes it, the status shows what it measures, and Delete removes it. A line
/// drawn across a face stays above that face for picking, because otherwise the
/// surface behind it would always take the click.
void drawnLinesCanBeSelectedAndDeleted()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::LineTool line(document);
    line.activate();
    check(!line.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the line anchors on the ground");
    check(line.click(queryAt(camera, document, wb::Vec3(4.0, 1.0, 0.0))),
          "the line is drawn");
    check(document.looseEdges().size() == 1, "the line is a loose edge");

    wb::SelectTool select(document);
    select.activate();
    select.hover(queryAt(camera, document, wb::Vec3(2.5, 1.0, 0.0)));
    check(select.hoveredKind() == wb::SelectionKind::Segment,
          "hovering the drawn line reports a segment");
    check(select.hoveredSegment() == 0, "the hover names the line, got " +
                                             std::to_string(select.hoveredSegment()));
    check(select.click(queryAt(camera, document, wb::Vec3(2.5, 1.0, 0.0)), false),
          "clicking selects the drawn line");
    check(document.selection().segments.size() == 1 && select.selection().empty(),
          "the selection holds the line, not a face");

    check(document.deleteSelection(), "Delete removes a selected drawn line");
    check(document.looseEdges().empty(), "the drawn line is gone");
    check(document.undo(), "the delete can be undone");
    check(document.looseEdges().size() == 1, "undo brings the drawn line back");

    // A line drawn on a face without reaching its boundary does not cut it, so
    // it stays loose and lies on the surface. The selection still has to take
    // the line rather than the face behind it.
    wb::Document plate;
    plate.addFace({wb::Vec3(0.0, 0.0, 2.0), wb::Vec3(4.0, 0.0, 2.0),
                   wb::Vec3(4.0, 4.0, 2.0), wb::Vec3(0.0, 4.0, 2.0)});
    wb::LineTool onFace(plate);
    onFace.activate();
    check(!onFace.click(queryAt(camera, plate, wb::Vec3(1.0, 1.0, 2.0))),
          "the line anchors on the plate");
    check(onFace.click(queryAt(camera, plate, wb::Vec3(3.0, 1.0, 2.0))),
          "the line is drawn on the plate");
    check(plate.looseEdges().size() == 1, "the line stays loose on the face, got " +
                                               std::to_string(plate.looseEdges().size()));
    const int faces = plate.mesh().faceCount();

    wb::SelectTool plateSelect(plate);
    plateSelect.activate();
    plateSelect.hover(queryAt(camera, plate, wb::Vec3(2.0, 1.0, 2.0)));
    check(plateSelect.hoveredKind() == wb::SelectionKind::Segment,
          "the line drawn on a face is picked before the face");
    check(plateSelect.click(queryAt(camera, plate, wb::Vec3(2.0, 1.0, 2.0)), false),
          "clicking takes the line");
    check(plate.selection().segments.size() == 1 && plate.selection().faces.empty(),
          "the face behind the line is not selected");
    check(plate.deleteSelection(), "Delete removes the line drawn on a face");
    check(plate.looseEdges().empty(), "the drawn line is gone");
    check(plate.mesh().faceCount() == faces, "the plate is untouched");

    // Shift-click adds a drawn line to a face selection and takes it away again.
    wb::Document mixed;
    mixed.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                   wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
    wb::LineTool mixedLine(mixed);
    mixedLine.activate();
    check(!mixedLine.click(queryAt(camera, mixed, wb::Vec3(5.0, 1.0, 0.0))),
          "the extra line anchors");
    check(mixedLine.click(queryAt(camera, mixed, wb::Vec3(6.0, 1.0, 0.0))),
          "the extra line is drawn");
    check(mixed.looseEdges().size() == 1, "the extra line is a loose edge");
    wb::SelectTool mixedSelect(mixed);
    mixedSelect.activate();
    check(mixedSelect.click(queryAt(camera, mixed, wb::Vec3(2.0, 2.0, 0.0)), false),
          "the face is selected");
    check(mixedSelect.click(queryAt(camera, mixed, wb::Vec3(5.5, 1.0, 0.0)), true),
          "Shift-click adds the drawn line");
    check(mixed.selection().faces.size() == 1 && mixed.selection().segments.size() == 1,
          "the selection holds both");
    check(mixed.deleteSelection(), "Delete removes both kinds at once");
    check(mixed.mesh().faceCount() == 0, "the line and the face are gone");
    // The face's border stays behind as four drawn lines; the extra line the
    // selection removed is gone with it.
    check(mixed.looseEdges().size() == 4, "the face's border is kept, got " +
                                               std::to_string(mixed.looseEdges().size()));
    check(mixed.undo(), "one undo restores both");
    check(mixed.looseEdges().size() == 1 && mixed.mesh().faceCount() == 1,
          "the line and the face are back");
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

/// A point placed on an existing edge is still a point: selecting it must take
/// the point, and Delete must remove it without touching the edge it lies on.
void pointsOnAnEdgeCanBeDeleted()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    Camera camera = testCamera();

    // Placed with the line tool: one click on the plate's bottom edge, then the
    // action ends.
    wb::LineTool line(document);
    line.activate();
    const wb::InferQuery onEdge = queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0), 10.0);
    check(!line.click(onEdge), "the line anchors on the edge");
    check(line.commitPendingPoint(), "finishing leaves a point on the edge");
    check(document.points().size() == 1, "one point was added");
    check(near(document.points().front().position.y, 0.0), "the point sits on the edge");

    // Selecting it takes the point, not the edge under it.
    wb::SelectTool select(document);
    select.activate();
    select.hover(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0), 10.0));
    check(select.hoveredKind() == wb::SelectionKind::Point,
          "hovering the dot reports a point");
    check(select.click(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0), 10.0), false),
          "clicking selects the point");
    check(document.selection().points.size() == 1, "the selection holds the point");
    check(document.selection().edges.empty(), "the edge is not selected too");

    const int faces = document.mesh().faceCount();
    const int edges = document.mesh().edgeCount();
    const int vertices = document.mesh().vertexCount();
    check(document.deleteSelection(), "Delete removes the point");
    check(document.points().empty(), "the point is gone");
    check(document.mesh().faceCount() == faces && document.mesh().edgeCount() == edges &&
              document.mesh().vertexCount() == vertices,
          "the edge and the plate are untouched, got " +
              std::to_string(document.mesh().faceCount()) + " faces and " +
              std::to_string(document.mesh().edgeCount()) + " edges");
    check(document.undo(), "the delete can be undone");
    check(document.points().size() == 1, "undo brings the point back");

    // The eraser has to take the dot too, not the edge beneath it.
    wb::EraserTool eraser(document);
    eraser.activate();
    eraser.hover(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0), 10.0));
    check(eraser.hoveredPoint() == 0, "the eraser hovers the point");
    check(eraser.hoveredMeshEdge() < 0, "the edge under it is not the target");
    check(eraser.click(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0), 10.0)),
          "the eraser removes the point");
    check(document.points().empty(), "the point is gone");
    check(document.mesh().faceCount() == faces && document.mesh().edgeCount() == edges,
          "erasing the point leaves the edge alone");

    // A click a few pixels off the dot still selects the point. The eraser has
    // to agree, or its 2 px smaller radius takes the edge underneath instead —
    // the reported "deletes the edge" behaviour.
    check(document.undo(), "the erased point is back");
    glm::dvec2 pointScreen;
    glm::dvec2 edgeStart;
    glm::dvec2 edgeEnd;
    check(camera.project(wb::Vec3(2.0, 0.0, 0.0), pointScreen) &&
              camera.project(wb::Vec3(0.0, 0.0, 0.0), edgeStart) &&
              camera.project(wb::Vec3(4.0, 0.0, 0.0), edgeEnd),
          "the point and its edge project in view");
    const glm::dvec2 along = glm::normalize(edgeEnd - edgeStart);
    const glm::dvec2 nearPoint = pointScreen + along * 9.0;

    select.hover(queryAtScreen(camera, document, nearPoint, 10.0));
    check(select.hoveredKind() == wb::SelectionKind::Point,
          "9 px off the dot still selects the point");

    eraser.activate();
    eraser.hover(queryAtScreen(camera, document, nearPoint, 10.0));
    check(eraser.hoveredPoint() == 0, "the eraser also finds the point 9 px away");
    check(eraser.hoveredMeshEdge() < 0, "it does not fall through to the edge");
    check(eraser.click(queryAtScreen(camera, document, nearPoint, 10.0)),
          "the near click erases the point");
    check(document.points().empty(), "the point is gone");
    check(document.mesh().edgeCount() == edges,
          "the edge under the dot survives, got " +
              std::to_string(document.mesh().edgeCount()) + " edges");
}

/// Erasing a cube edge takes the two faces that meet there. Drawing that edge
/// back must put both faces back, not leave a loose edge and no walls.
void redrawingADeletedEdgeRestoresBothFaces()
{
    int lineCases = 0;
    for (int erased = 0; erased < 12; ++erased) {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        check(document.extrudeFace(0, 2.0) >= 0, "the cube is built");
        check(document.mesh().faceCount() == 6, "the cube has six faces");

        // Every cube edge, in the order the half-edge table lists them.
        std::vector<int> edges;
        std::vector<std::pair<wb::Vec3, wb::Vec3>> ends;
        for (int halfEdge = 0; halfEdge < document.mesh().halfEdgeCount(); ++halfEdge) {
            const wb::HalfEdge& edge = document.mesh().halfEdges()[halfEdge];
            if (edge.next < 0 || edge.twin < 0) continue;
            if (std::find(edges.begin(), edges.end(), edge.edgeId) != edges.end()) continue;
            edges.push_back(edge.edgeId);
            ends.emplace_back(
                document.mesh().vertices()[edge.origin].position,
                document.mesh().vertices()[document.mesh().halfEdges()[edge.next].origin]
                    .position);
        }
        check(edges.size() == 12,
              "the cube has twelve edges, got " + std::to_string(edges.size()));

        const int halfEdge = document.mesh().halfEdgeByEdgeId(edges[erased]);
        const std::string which = "edge " + std::to_string(erased);
        check(document.eraseEdge(halfEdge), which + " is erased");
        check(document.mesh().faceCount() == 4, which + ": its two faces are gone, got " +
                                                   std::to_string(document.mesh().faceCount()));

        // Through the line tool the corners have to be reachable: a corner
        // hidden behind a face is not a snap target, so those edges are redrawn
        // through the document's own path instead.
        Camera camera = testCamera();
        const bool visible =
            !wb::hiddenBehindFaces(document.mesh(), camera, ends[erased].first) &&
            !wb::hiddenBehindFaces(document.mesh(), camera, ends[erased].second);
        if (visible) {
            wb::LineTool line(document);
            line.activate();
            check(!line.click(queryAt(camera, document, ends[erased].first)),
                  which + ": the line starts on one end");
            check(line.click(queryAt(camera, document, ends[erased].second)),
                  which + ": the line is drawn to the other end");
            ++lineCases;
        } else {
            check(document.addEdge(ends[erased].first, ends[erased].second),
                  which + ": the edge is drawn again");
        }

        check(document.mesh().faceCount() == 6, which + ": both faces are restored, got " +
                                                   std::to_string(document.mesh().faceCount()));
        check(document.looseEdges().empty(), which + ": the edge became mesh geometry");
        checkValid(document, "after redrawing a deleted cube edge");

        double volume = 0.0;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            const std::vector<int> loop = document.mesh().faceLoop(face);
            for (std::size_t i = 1; i + 1 < loop.size(); ++i) {
                const wb::Vec3 a = document.mesh().vertices()[loop[0]].position;
                const wb::Vec3 b = document.mesh().vertices()[loop[i]].position;
                const wb::Vec3 c = document.mesh().vertices()[loop[i + 1]].position;
                volume += glm::dot(a, glm::cross(b, c)) / 6.0;
            }
        }
        check(near(std::abs(volume), 8.0, 1e-6),
              which + ": the cube is closed again, volume " + std::to_string(volume));
    }
    check(lineCases >= 2, "the line tool redrew at least two of the edges, got " +
                              std::to_string(lineCases));

    // The same recovery through Select + Delete, the other way an edge goes.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        document.extrudeFace(0, 2.0);
        Camera camera = testCamera();

        wb::SelectTool select(document);
        select.activate();
        check(select.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 1.0)), false),
              "the visible corner edge is selected");
        check(select.edgeSelection().size() == 1, "one edge is selected");
        check(document.deleteSelection(), "Delete removes the selected edge");
        check(document.mesh().faceCount() == 4, "its two faces go with it, got " +
                                                    std::to_string(document.mesh().faceCount()));

        wb::LineTool line(document);
        line.activate();
        line.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
        check(line.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 2.0))),
              "the edge is drawn back with the line tool");
        check(document.mesh().faceCount() == 6, "Select + Delete recovers too, got " +
                                                    std::to_string(document.mesh().faceCount()));
        checkValid(document, "after Delete and redrawing the edge");
    }
}

}  // namespace

/// A drag follows the pointer from the first pixel and does not stick to the
/// geometry it is moving. The selection's own corners and edges sit exactly
/// where the pointer started, so treating them as snap targets held the target
/// still for the first few pixels and then snapped the object onto itself.
void moveFollowsThePointerWithoutStickingToItself()
{
    wb::Document document;
    document.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
    const Camera camera = testCamera();

    std::vector<int> faces;
    for (int face = 0; face < document.mesh().faceCount(); ++face) faces.push_back(face);

    wb::MoveTool tool(document);
    tool.activate();
    tool.setSelection(faces, {}, {});

    glm::dvec2 start{0.0};
    check(camera.project(wb::Vec3(1.0, 1.0, 2.0), start), "the grab point projects");
    tool.hover(queryAtScreen(camera, document, start));
    tool.click(queryAtScreen(camera, document, start));
    check(tool.hasBase(), "the click picks the box up");

    // One pixel of drag already moves it.
    tool.hover(queryAtScreen(camera, document, {start.x + 1.0, start.y}));
    check(glm::length(tool.snap().point - tool.base()) > 1e-6,
          "one pixel of drag moves the selection, got " +
              std::to_string(glm::length(tool.snap().point - tool.base())));

    // Every pixel moves it, and no single pixel jumps a long way: landing on one
    // of the box's own corners moved the target by the better part of a metre.
    std::vector<double> steps;
    wb::Vec3 previous = tool.snap().point;
    bool frozen = false;
    bool level = true;
    for (int step = 2; step <= 60; ++step) {
        tool.hover(queryAtScreen(camera, document, {start.x + step, start.y}));
        const double moved = glm::length(tool.snap().point - previous);
        steps.push_back(moved);
        if (moved <= 1e-9) frozen = true;
        if (std::abs(tool.snap().point.z - tool.base().z) > 1e-9) level = false;
        previous = tool.snap().point;
    }
    check(level, "the drag keeps the height it started at");
    check(!frozen, "the selection follows the pointer on every pixel of the drag");

    std::sort(steps.begin(), steps.end());
    const double median = steps[steps.size() / 2];
    const double largest = steps.back();
    check(largest <= 8.0 * median,
          "the drag does not jump onto its own geometry: largest step " +
              std::to_string(largest) + " m against a median of " +
              std::to_string(median) + " m");
}

/// Above the horizon the cursor ray meets neither the ground nor a face. The
/// drag has to keep following the pointer instead of freezing where it was.
void moveKeepsFollowingAboveTheHorizon()
{
    wb::Document document;
    document.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
    const Camera camera = testCamera();

    std::vector<int> faces;
    for (int face = 0; face < document.mesh().faceCount(); ++face) faces.push_back(face);

    wb::MoveTool tool(document);
    tool.activate();
    tool.setSelection(faces, {}, {});

    glm::dvec2 start{0.0};
    check(camera.project(wb::Vec3(1.0, 1.0, 2.0), start), "the grab point projects");
    tool.hover(queryAtScreen(camera, document, start));
    tool.click(queryAtScreen(camera, document, start));
    check(tool.hasBase(), "the click picks the box up");

    wb::Vec3 previous = tool.snap().point;
    int samples = 0;
    int changed = 0;
    bool finite = true;
    for (int step = 2; step <= 200; step += 2) {
        tool.hover(queryAtScreen(camera, document, {start.x, start.y - step}));
        const wb::Vec3 point = tool.snap().point;
        if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
            finite = false;
        if (glm::length(point - previous) > 1e-9) ++changed;
        previous = point;
        ++samples;
    }
    check(finite, "the target stays a real point above the horizon");
    check(changed >= samples - 2,
          "the selection keeps following the pointer above the horizon: moved on " +
              std::to_string(changed) + " of " + std::to_string(samples) + " samples");
}

/// Moving a component drags the whole object, one pixel of drag moves it at
/// once, and the move is one undo step.
void movingAComponentFollowsThePointer()
{
    wb::Document document;
    document.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    document.addFace({{4, 0, 0}, {6, 0, 0}, {6, 2, 0}, {4, 2, 0}});
    const int component = document.createComponent({0, 1}, "Pair");
    check(component >= 0, "the two plates are a component");
    check(document.componentFaces(component).size() == 2, "the component holds both plates");
    const Camera camera = testCamera();

    wb::MoveTool tool(document);
    tool.activate();
    tool.setSelection(document.componentFaces(component), {}, {});

    glm::dvec2 start{0.0};
    check(camera.project(wb::Vec3(1.0, 1.0, 0.0), start), "the grab point projects");
    tool.hover(queryAtScreen(camera, document, start));
    tool.click(queryAtScreen(camera, document, start));
    check(tool.hasBase(), "the component is picked up");

    tool.hover(queryAtScreen(camera, document, {start.x + 1.0, start.y}));
    check(glm::length(tool.snap().point - tool.base()) > 1e-6,
          "one pixel of drag moves the component");

    // Drop it three metres to the right, on empty ground.
    const wb::Vec3 aim(4.0, 1.0, 0.0);
    glm::dvec2 aimScreen{0.0};
    check(camera.project(aim, aimScreen), "the target projects");
    tool.hover(queryAtScreen(camera, document, aimScreen));
    glm::dvec2 projected{0.0};
    check(camera.project(tool.snap().point, projected) &&
              glm::distance(projected, aimScreen) < 1e-6,
          "the target point is under the cursor");
    const wb::Vec3 componentDrag = tool.snap().point - tool.base();
    check(tool.click(queryAtScreen(camera, document, aimScreen)), "the drag commits");

    std::vector<double> centres;
    for (int face : document.componentFaces(component))
        centres.push_back(document.mesh().faceCenter(face).x);
    std::sort(centres.begin(), centres.end());
    check(centres.size() == 2 && near(centres[0], 1.0 + componentDrag.x, 1e-6) &&
              near(centres[1], 5.0 + componentDrag.x, 1e-6),
          "both plates moved together by the drag, at " +
              std::to_string(centres.empty() ? 0.0 : centres[0]));
    check(componentDrag.x > 2.0, "the drag took the component to the right, got " +
                                     std::to_string(componentDrag.x));

    check(document.undo(), "the move is one undo step");
    centres.clear();
    for (int face : document.componentFaces(component))
        centres.push_back(document.mesh().faceCenter(face).x);
    std::sort(centres.begin(), centres.end());
    check(centres.size() == 2 && near(centres[0], 1.0, 1e-6) && near(centres[1], 5.0, 1e-6),
          "undo puts both plates back");
}

/// A move's destination is the point under the cursor, in all three axes, and
/// the commit is one undo step. A typed distance follows the drag, so an exact
/// travel can be entered instead.
void moveCommitsAtTheCursorsHeight()
{
    wb::Document document;
    document.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
    const Camera camera = testCamera();

    std::vector<int> faces;
    for (int face = 0; face < document.mesh().faceCount(); ++face) faces.push_back(face);

    wb::MoveTool tool(document);
    tool.activate();
    tool.setSelection(faces, {}, {});

    glm::dvec2 start{0.0};
    check(camera.project(wb::Vec3(1.0, 1.0, 2.0), start), "the grab point projects");
    tool.hover(queryAtScreen(camera, document, start));
    tool.click(queryAtScreen(camera, document, start));
    check(tool.hasBase(), "the box is picked up");

    // Up the screen raises the box with nothing held: the height comes from the
    // cursor's travel along the vertical through the base.
    tool.hover(queryAtScreen(camera, document, {start.x, start.y - 90.0}));
    check(tool.snap().point.z > tool.base().z + 0.05,
          "a plain drag up the screen raises the selection, z " +
              std::to_string(tool.snap().point.z));

    // Halfway back down the column lowers it again.
    const double raised = tool.snap().point.z;
    tool.hover(queryAtScreen(camera, document, {start.x, start.y - 40.0}));
    check(tool.snap().point.z < raised, "coming back down lowers the selection");

    tool.hover(queryAtScreen(camera, document, {start.x, start.y - 90.0}));
    const double targetZ = tool.snap().point.z;
    const wb::Vec3 base = tool.base();
    check(tool.click(queryAtScreen(camera, document, {start.x, start.y - 90.0})),
          "the move commits");
    // Face 0 is the bottom cap, which starts on the ground.
    check(near(document.mesh().faceCenter(0).z, targetZ - base.z, 1e-6),
          "the box moved to the cursor's height, bottom at z " +
              std::to_string(document.mesh().faceCenter(0).z));
    check(document.mesh().validate(nullptr), "the mesh is valid after a move");
    check(document.undo(), "the move is one undo step");
    check(near(document.mesh().faceCenter(0).z, 0.0, 1e-6), "undo puts the box back down");

    // A typed distance follows the drag, so it can be made exact.
    wb::MoveTool typed(document);
    typed.activate();
    typed.setSelection(faces, {}, {});
    typed.hover(queryAtScreen(camera, document, start));
    typed.click(queryAtScreen(camera, document, start));
    const wb::Vec3 from = document.mesh().faceCenter(0);
    typed.hover(queryAtScreen(camera, document, {start.x, start.y - 90.0}));
    check(typed.snap().valid, "the typed move has a direction to follow");
    // Measured from the base, so typing the exact length lands exactly there.
    check(typed.applyDistance(1.0), "a typed distance commits the move");
    const wb::Vec3 to = document.mesh().faceCenter(0);
    check(near(glm::length(to - from), 1.0, 1e-6),
          "the typed distance moves exactly one metre, got " +
              std::to_string(glm::length(to - from)));
    check(to.z > from.z, "the typed distance follows the drag upward, z " +
                             std::to_string(to.z));
}

/// A move that reaches another object's corner lands exactly on it, at that
/// corner's own height.
void moveSnapsToAnotherCorner()
{
    wb::Document document;
    document.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    check(document.extrudeFace(0, 2.0) >= 0, "the box to lift is built");
    const int second = document.mesh().faceCount();
    document.addFace({{6, 0, 0}, {8, 0, 0}, {8, 2, 0}, {6, 2, 0}});
    check(document.extrudeFace(second, 2.0) >= 0, "the target box is built");
    check(document.mesh().faceCount() == 12, "two boxes, twelve faces, got " +
                                                 std::to_string(document.mesh().faceCount()));

    const Camera camera = testCamera();
    std::vector<int> faces;
    for (int face = 0; face < 6; ++face) faces.push_back(face);

    wb::MoveTool tool(document);
    tool.activate();
    tool.setSelection(faces, {}, {});

    glm::dvec2 start{0.0};
    glm::dvec2 corner{0.0};
    check(camera.project(wb::Vec3(1.0, 1.0, 2.0), start), "the grab point projects");
    check(camera.project(wb::Vec3(6.0, 2.0, 2.0), corner), "the far corner projects");

    tool.hover(queryAtScreen(camera, document, start));
    tool.click(queryAtScreen(camera, document, start));
    check(tool.hasBase(), "the box is picked up");

    // Off the floor first, then aim at the other box's corner.
    tool.hover(queryAtScreen(camera, document, {start.x, start.y - 60.0}));

    tool.hover(queryAtScreen(camera, document, corner));
    check(tool.snap().kind == wb::SnapKind::Endpoint,
          "the move takes the corner as its target, got " +
              std::string(wb::snapLabel(tool.snap().kind)));
    check(near(tool.snap().point.x, 6.0, 1e-6) && near(tool.snap().point.y, 2.0, 1e-6),
          "the target is the corner, not the base's column");
    check(near(tool.snap().point.z, 2.0, 1e-6),
          "the corner carries its own height, z " + std::to_string(tool.snap().point.z));

    // The base may itself have snapped to geometry a few pixels away when the
    // box was picked up, so the landing is measured from where it actually is:
    // the whole selection has to travel by the corner minus the base.
    const wb::Vec3 base = tool.base();
    check(tool.click(queryAtScreen(camera, document, corner)), "the snapped lift commits");
    const wb::Vec3 landing = document.mesh().faceCenter(0);
    const wb::Vec3 expected = wb::Vec3(1.0, 1.0, 0.0) + (wb::Vec3(6.0, 2.0, 2.0) - base);
    check(near(landing.x, expected.x, 1e-6) && near(landing.y, expected.y, 1e-6) &&
              near(landing.z, expected.z, 1e-6),
          "the grab point lands exactly on the corner, bottom at " +
              std::to_string(landing.x) + ", " + std::to_string(landing.y) + ", " +
              std::to_string(landing.z));
    // The grab point was the middle of the box's top face and the target corner
    // is at the same height, so the box slides across without rising or sinking.
    check(near(landing.z, 0.0, 1e-6), "the box stays on the floor, bottom at z " +
                                           std::to_string(landing.z));
    check(document.mesh().validate(nullptr), "the mesh is valid after a snapped lift");
}

/// The selection's lowest point is measured for the status bar, so a move under
/// the floor can be reported instead of looking like any other object.
void selectionBelowTheGroundIsMeasured()
{
    wb::Document document;
    double lowest = 0.0;
    check(!document.selectionLowestZ(&lowest), "an empty selection has no lowest point");

    document.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");

    std::vector<int> faces;
    for (int face = 0; face < document.mesh().faceCount(); ++face) faces.push_back(face);
    document.selection() = wb::Selection{faces, {}, {}, {}, {}, {}, {}, {}, {}};
    check(document.selectionLowestZ(&lowest) && near(lowest, 0.0, 1e-9),
          "a box standing on the ground is at z 0, got " + std::to_string(lowest));

    const Camera camera = testCamera();
    wb::MoveTool tool(document);
    tool.activate();
    tool.setSelection(faces, {}, {});

    glm::dvec2 start{0.0};
    check(camera.project(wb::Vec3(1.0, 1.0, 2.0), start), "the grab point projects");
    tool.hover(queryAtScreen(camera, document, start));
    tool.click(queryAtScreen(camera, document, start));
    tool.setAllowBelowGround(true);
    const glm::dvec2 below{start.x, start.y + 200.0};
    tool.hover(queryAtScreen(camera, document, below));
    check(tool.snap().point.z < tool.base().z - 0.5, "Ctrl takes the box under the floor");
    check(tool.click(queryAtScreen(camera, document, below)), "the move down commits");

    document.selection() = wb::Selection{faces, {}, {}, {}, {}, {}, {}, {}, {}};
    check(document.selectionLowestZ(&lowest) && lowest < -0.5,
          "the moved box is below the ground, z " + std::to_string(lowest));
}

/// Push/pull follows the pointer at a constant rate: every pixel of drag moves
/// the pull, and no frame jumps by more than a small multiple of the median
/// step. That is the property session 83 had to restore for the move tool, so
/// it is pinned for the pull as well.
void pushPullFollowsThePointer()
{
    wb::Document document;
    document.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    check(document.extrudeFace(0, 2.0) >= 0, "the box is built");
    const Camera camera = testCamera();

    int top = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        if (document.mesh().faceNormal(face).z > 0.99) top = face;
    check(top >= 0, "the box has a top face");

    const wb::Vec3 centre = document.mesh().faceCenter(top);
    const wb::Vec3 normal = document.mesh().faceNormal(top);
    glm::dvec2 start{0.0};
    glm::dvec2 lifted{0.0};
    check(camera.project(centre, start), "the face centre projects");
    check(camera.project(centre + normal, lifted), "one metre along the normal projects");

    wb::PushPullTool tool(document);
    tool.activate();
    tool.hover(queryAtScreen(camera, document, start));
    check(!tool.click(queryAtScreen(camera, document, start)),
          "the first click selects the face");
    check(tool.hasFace(), "a face is active for pulling");

    glm::dvec2 axis = lifted - start;
    const double length = glm::length(axis);
    check(length > 5.0, "the normal has a screen direction to drag along");
    axis /= length;

    std::vector<double> offsets;
    for (int px = 1; px <= 120; ++px) {
        tool.hover(queryAtScreen(camera, document, start + axis * static_cast<double>(px)));
        offsets.push_back(tool.offset());
    }

    check(offsets.front() > 1e-6,
          "the first pixel already moves the pull, at " + std::to_string(offsets.front()));

    int dead = 0;
    int backwards = 0;
    double largest = 0.0;
    std::vector<double> steps;
    for (std::size_t i = 1; i < offsets.size(); ++i) {
        const double step = offsets[i] - offsets[i - 1];
        if (std::abs(step) < 1e-9) ++dead;
        if (step < -1e-9) ++backwards;
        largest = std::max(largest, std::abs(step));
        steps.push_back(std::abs(step));
    }
    std::sort(steps.begin(), steps.end());
    const double median = steps[steps.size() / 2];

    check(dead == 0, std::to_string(dead) + " of 120 frames did not move");
    check(backwards == 0, "the pull never runs backwards on a straight drag");
    check(largest <= median * 4.0,
          "no frame jumps: largest " + std::to_string(largest) + " against a median " +
              std::to_string(median));
    check(offsets.back() > 0.5,
          "the pull travels with the pointer, at " + std::to_string(offsets.back()));
}

/// A guide is drawn over the model, so the eraser takes it before the face it
/// crosses. Before this it always took the face, and a guide in front of a
/// surface could never be removed.
void eraserErasesAGuideInFrontOfAFace()
{
    wb::Document document;
    Camera camera = testCamera();

    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
    document.addGuide({wb::Vec3(-1.0, 2.0, 0.0)}, {wb::Vec3(5.0, 2.0, 0.0)});

    wb::EraserTool eraser(document);
    eraser.activate();
    const wb::InferQuery over = queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0));
    eraser.hover(over);
    check(eraser.hoveredGuide() == 0, "a guide lying across a face is picked before the face");
    check(eraser.click(over), "clicking removes the guide");
    check(document.guides().empty(), "the guide is gone");
    check(document.mesh().faceCount() == 1, "the face it crossed is untouched");
    check(document.undo(), "the erase is undoable");
    check(document.guides().size() == 1, "undo brings the guide back");
}

/// A moved selection can be set down on a face: the drag stops on that face's
/// plane, so an object can be put on a shelf without a typed height.
void aMoveLandsOnAFace()
{
    Camera camera = testCamera();

    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
    document.addFace({wb::Vec3(1.5, 1.5, 3.0), wb::Vec3(2.5, 1.5, 3.0),
                      wb::Vec3(2.5, 2.5, 3.0), wb::Vec3(1.5, 2.5, 3.0)});

    wb::MoveTool tool(document);
    tool.activate();
    tool.setSelection({0});
    check(!tool.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0))),
          "the base point is set");

    glm::dvec2 grab{0.0};
    check(camera.project(wb::Vec3(2.0, 2.0, 0.0), grab), "the base projects");

    const wb::InferQuery onShelf = queryAt(camera, document, wb::Vec3(2.0, 2.0, 3.0));
    tool.hover(onShelf);
    check(near(tool.snap().point.z, 3.0),
          "the lift stops on the shelf's plane, got z = " + std::to_string(tool.snap().point.z));
    check(near(tool.snap().point.x, 2.0) && near(tool.snap().point.y, 2.0),
          "and lands straight above its base");

    check(tool.click(onShelf), "the lift commits");
    double lowest = 10.0;
    for (const wb::Vertex& vertex : document.mesh().vertices())
        lowest = std::min(lowest, vertex.position.z);
    check(near(lowest, 3.0, 1e-6),
          "the plate now sits on the shelf, lowest z = " + std::to_string(lowest));
    checkValid(document, "after a lift onto a face");
}

/// A drawn line on a face is erased as a line. The eraser used to take the face
/// first, so a line drawn on a plate could only ever remove the plate.
void eraserTakesADrawnLineOnAFace()
{
    wb::Document document;
    Camera camera = testCamera();

    document.addFace({wb::Vec3(0.0, 0.0, 2.0), wb::Vec3(4.0, 0.0, 2.0),
                      wb::Vec3(4.0, 4.0, 2.0), wb::Vec3(0.0, 4.0, 2.0)});
    wb::LineTool line(document);
    line.activate();
    check(!line.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 2.0))),
          "the line starts on the plate");
    check(line.click(queryAt(camera, document, wb::Vec3(3.0, 1.0, 2.0))),
          "the line is drawn on the plate");
    check(document.looseEdges().size() == 1, "the line stays loose on the face");

    wb::EraserTool eraser(document);
    eraser.activate();
    const wb::InferQuery over = queryAt(camera, document, wb::Vec3(2.0, 1.0, 2.0));
    eraser.hover(over);
    check(eraser.hoveredLooseEdge() == 0,
          "the eraser hovers the drawn line, got " +
              std::to_string(eraser.hoveredLooseEdge()));
    check(eraser.click(over), "clicking removes the line");
    check(document.looseEdges().empty(), "the line is gone");
    check(document.mesh().faceCount() == 1, "the plate survives");
    check(document.undo(), "the erase is undoable");
    check(document.looseEdges().size() == 1, "undo brings the line back");
}

/// A typed correction of the last pull is refused for a reason too; the status
/// line should say why, not fall back to "type a new distance".
void aRefusedTypedResizeSaysWhy()
{
    Camera camera = testCamera();

    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
    check(document.extrudeFace(0, 2.0) >= 0, "the plate becomes a box");

    wb::PushPullTool tool(document);
    tool.activate();
    const wb::InferQuery top = queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0));
    check(!tool.click(top), "the top face is selected");
    check(tool.applyDistance(1.0), "the top is pulled to three metres");
    check(tool.hasLastDistance(), "the pull can still be corrected");

    check(!tool.applyDistance(-4.0), "a typed correction through the box is refused");
    const std::string prompt = tool.prompt(wb::Unit::Millimeter).text;
    check(prompt.find("refused") != std::string::npos,
          "the status line explains the refusal, got: " + prompt);
    check(document.mesh().faceCount() == 6, "the refused correction left the box as it was");
}

/// A scale handle dragged past the opposite side mirrors the selection. The
/// kernel reverses the face winding, or the mirrored solid would render inside
/// out.
/// The scale gizmo's six handles are per axis: dragging the X handle changes the
/// extent along X only, with the opposite side of the box as the pivot.
void scaleHandleScalesOneAxis()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    check(document.extrudeFace(0, 2.0) >= 0, "the plate becomes a box");

    std::vector<int> faces;
    for (int face = 0; face < document.mesh().faceCount(); ++face) faces.push_back(face);

    wb::ScaleTool tool(document);
    tool.activate();
    tool.setSelection(faces, {}, {});
    check(tool.beginHandle(wb::Vec3(0.0, 0.0, 0.0)), "an axis handle starts a drag");
    check(tool.previewHandleFactor(0, 2.0), "dragging the X handle previews");
    check(tool.commitHandle(), "the one-axis scale commits");
    checkValid(document, "after a per-axis handle drag");

    wb::Vec3 minimum(std::numeric_limits<double>::max());
    wb::Vec3 maximum(-std::numeric_limits<double>::max());
    for (const wb::Vertex& vertex : document.mesh().vertices()) {
        for (int axis = 0; axis < 3; ++axis) {
            minimum[axis] = std::min(minimum[axis], vertex.position[axis]);
            maximum[axis] = std::max(maximum[axis], vertex.position[axis]);
        }
    }
    check(near(maximum.x - minimum.x, 4.0, 1e-9),
          "the box is four metres wide, got " + std::to_string(maximum.x - minimum.x));
    check(near(maximum.y - minimum.y, 2.0, 1e-9), "the depth is unchanged");
    check(near(maximum.z - minimum.z, 2.0, 1e-9), "the height is unchanged");
    check(document.undo(), "the handle drag is one undo step");
    checkValid(document, "after undoing the handle drag");
}

void scaleHandleCanMirrorThroughThePivot()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    check(document.extrudeFace(0, 2.0) >= 0, "the plate becomes a cube");
    check(document.mesh().faceCount() == 6, "the cube has six faces");

    std::vector<int> faces;
    for (int face = 0; face < document.mesh().faceCount(); ++face) faces.push_back(face);

    wb::ScaleTool tool(document);
    tool.activate();
    tool.setSelection(faces, {}, {});
    check(tool.beginHandle(wb::Vec3(0.0, 0.0, 0.0)), "a scale handle starts a drag");
    check(tool.previewHandleFactor(0, -1.0), "a negative handle factor previews");
    check(tool.commitHandle(), "the mirrored scale commits");
    check(document.mesh().faceCount() == 6, "the mirrored cube still has six faces");
    check(document.mesh().vertexCount() == 8, "the mirrored cube keeps eight corners");

    bool mirrored = true;
    for (const wb::Vertex& vertex : document.mesh().vertices())
        if (vertex.position.x > 1e-9) mirrored = false;
    check(mirrored, "every corner moved to the other side of the pivot");

    int top = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (near(document.mesh().faceCenter(face).z, 2.0, 1e-9) &&
            std::abs(document.mesh().faceNormal(face).z) > 0.9)
            top = face;
    }
    check(top >= 0, "the top face is found after the mirror");
    check(document.mesh().faceNormal(top).z > 0.99,
          "the mirrored top still faces up, got z " +
              std::to_string(document.mesh().faceNormal(top).z));
    checkValid(document, "after a mirrored scale");

    check(document.undo(), "the mirror is one undo step");
    double highestX = -1.0;
    for (const wb::Vertex& vertex : document.mesh().vertices())
        highestX = std::max(highestX, vertex.position.x);
    check(near(highestX, 2.0, 1e-9), "undo restores the unmirrored cube");
}

/// A typed distance corrects the offset just committed, and an unrelated edit
/// in between closes the correction window instead of undoing that edit.
void offsetCanBeCorrectedAfterCommit()
{
    Camera camera = testCamera();
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

    wb::OffsetTool offset(document);
    offset.activate();
    offset.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
    check(offset.applyDistance(-0.25), "a first inward offset commits");
    check(offset.hasLastDistance(), "the committed offset accepts a typed distance");
    check(document.mesh().faceCount() == 2, "the ring and inner face are built");

    check(offset.previewDistance(-0.5), "a typed correction previews");
    check(offset.applyDistance(-0.5), "a typed correction replaces the offset");
    check(document.mesh().faceCount() == 2, "the correction replaces rather than stacks");
    check(near(area(document), 4.0, 1e-9), "the corrected ring still tiles the face, got " +
                                               std::to_string(area(document)));
    check(std::string(offset.prompt(wb::Unit::Millimeter).text).find("adjust") !=
              std::string::npos,
          "the prompt offers another correction");

    check(document.addFace({wb::Vec3(5.0, 5.0, 0.0), wb::Vec3(6.0, 5.0, 0.0),
                            wb::Vec3(6.0, 6.0, 0.0), wb::Vec3(5.0, 6.0, 0.0)}),
          "an unrelated face is added");
    check(!offset.applyDistance(-0.25),
          "a correction after another edit is refused instead of undoing it");
    checkValid(document, "after an offset and its correction");
}

/// Dragging or orbiting the camera while a value is live refreshes the hover.
/// The value must follow the pointer, not the new projection.
void aCameraMoveDoesNotChangeALiveDrag()
{
    Camera camera = testCamera();
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});

    wb::OffsetTool offset(document);
    offset.activate();
    offset.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));

    glm::dvec2 screen{0.0};
    check(camera.project(wb::Vec3(2.0, 1.0, 0.0), screen), "the live offset point projects");
    offset.hover(queryAtScreen(camera, document, screen));
    const double before = offset.distance();
    check(std::abs(before) > 1e-6, "the offset has a live value");

    camera.orbit(0.35, 0.1);
    offset.hover(queryAtScreen(camera, document, screen));
    check(near(offset.distance(), before, 1e-12),
          "orbiting keeps the offset at the pointer, got " +
              std::to_string(offset.distance()) + " from " + std::to_string(before));

    wb::RotateTool rotate(document);
    rotate.activate();
    rotate.setSelection({0}, {}, {});
    rotate.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
    check(rotate.hasPivot(), "the rotate pivot is set");

    glm::dvec2 angleScreen{0.0};
    check(camera.project(wb::Vec3(1.0, 2.0, 0.0), angleScreen), "the angle point projects");
    rotate.hover(queryAtScreen(camera, document, angleScreen));
    const double angle = rotate.angle();
    check(std::abs(angle) > 1e-6, "the rotation has a live angle");

    camera.orbit(0.35, 0.1);
    rotate.hover(queryAtScreen(camera, document, angleScreen));
    check(near(rotate.angle(), angle, 1e-12),
          "orbiting keeps the rotation at the pointer, got " +
              std::to_string(rotate.angle()) + " from " + std::to_string(angle));
}

/// A drawn line is real geometry: move, rotate and scale carry it with the rest
/// of the selection, in the same undo step.
void drawnLinesTransformWithTheSelection()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::LineTool line(document);
    line.activate();
    check(!line.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the line starts on the ground");
    check(line.click(queryAt(camera, document, wb::Vec3(3.0, 1.0, 0.0))),
          "the line is drawn");
    check(document.looseEdges().size() == 1, "the line is a loose edge");

    wb::MoveTool move(document);
    move.activate();
    move.setSelection({}, {}, {}, {}, {0});
    check(!move.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the move base point is set");
    move.hover(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0)));
    check(move.applyDistance(1.0), "a typed move carries the line");
    check(near(document.looseEdges()[0].a.x, 2.0, 1e-6) &&
              near(document.looseEdges()[0].b.x, 4.0, 1e-6),
          "both ends moved one metre");
    check(document.undo(), "the move is one undo step");
    check(near(document.looseEdges()[0].a.x, 1.0, 1e-6), "undo restores the line");

    wb::RotateTool rotate(document);
    rotate.activate();
    rotate.setSelection({}, {}, {}, {0});
    check(!rotate.click(queryAt(camera, document, wb::Vec3(2.0, 1.0, 0.0))),
          "the rotate pivot is set on the line");
    check(rotate.applyAngle(3.14159265358979323846 / 2.0), "the line rotates");
    const wb::Segment& turned = document.looseEdges()[0];
    check(near(turned.a.x, 2.0, 1e-6) && near(turned.b.x, 2.0, 1e-6) &&
              near(std::min(turned.a.y, turned.b.y), 0.0, 1e-6) &&
              near(std::max(turned.a.y, turned.b.y), 2.0, 1e-6),
          "the line turned a quarter turn about the pivot");
    check(document.undo(), "the rotation is one undo step");

    wb::ScaleTool scale(document);
    scale.activate();
    scale.setSelection({}, {}, {}, {0});
    check(!scale.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the scale pivot is set");
    check(!scale.click(queryAt(camera, document, wb::Vec3(3.0, 1.0, 0.0))),
          "the scale reference is set");
    check(scale.applyFactor(2.0), "the line scales");
    check(near(glm::distance(document.looseEdges()[0].a, document.looseEdges()[0].b), 4.0,
               1e-6),
          "the line doubled in length");
    check(document.undo(), "the scale is one undo step");
    check(near(glm::distance(document.looseEdges()[0].a, document.looseEdges()[0].b), 2.0,
               1e-6),
          "undo restores the line's length");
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

/// The text tool takes two clicks: the point being labelled, then the far end of
/// the line the label sits at. Clicking the point twice keeps the label on it.
void textTakesAPointAndALine()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::TextTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the point to label is placed");
    check(tool.hasAnchor() && !tool.hasLine(), "the tool holds the point");

    const wb::InferQuery lineQuery = queryAt(camera, document, wb::Vec3(3.0, 2.0, 0.0));
    const wb::Vec3 viewNormal = glm::normalize(camera.target() - camera.eye());
    const Ray lineRay = camera.rayThrough(lineQuery.screen);
    const double lineT = glm::dot(wb::Vec3(1.0, 1.0, 0.0) - lineRay.origin, viewNormal) /
                         glm::dot(lineRay.dir, viewNormal);
    const wb::Vec3 expectedLabelPoint = lineRay.origin + lineRay.dir * lineT;
    check(!tool.click(lineQuery),
          "the second click places the line's end");
    check(tool.hasLine(), "the second click draws a line");
    check(tool.setText("Door"), "the typed label is placed");

    check(document.texts().size() == 1, "one label is in the document");
    check(glm::distance(document.texts()[0].position, expectedLabelPoint) < 1e-9,
          "the label sits at the end of the line on the anchor's view plane");
    check(document.texts()[0].hasLeader, "the line is kept as the label's leader");
    check(near(document.texts()[0].anchor.x, 1.0, 1e-9) &&
              near(document.texts()[0].anchor.y, 1.0, 1e-9),
          "the leader starts at the point that was clicked");
    check(document.texts()[0].text == "Door", "with the text that was typed");

    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "a second point is placed");
    check(tool.setText("Flat"), "a click with no drag takes a label too");
    check(near(document.texts()[1].position.x, 0.0, 1e-9) &&
              near(document.texts()[1].position.y, 0.0, 1e-9),
          "and that one sits on the point");
    check(!document.texts()[1].hasLeader, "a click with no drag has no leader line");
}

/// A label has no shape of its own, so the selection is what lets Delete reach
/// it: selecting one, toggling it off and deleting the rest as one step.
void labelsSelectAndDelete()
{
    wb::Document document;
    document.addText(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 1.0, 0.0), "Door");

    wb::SelectTool select(document);
    select.activate();
    check(select.selectText(0, false), "a label can be selected");
    check(document.selection().texts.size() == 1 && document.selection().texts.front() == 0,
          "the label is the selection");
    check(!select.selectText(0, false), "selecting it again changes nothing");
    check(select.selectText(0, true), "a shift-click toggles the label off");
    check(document.selection().texts.empty(), "and nothing is selected");

    check(select.selectText(0, false), "the label selects again");
    check(document.deleteSelection(), "Delete removes the selected label");
    check(document.texts().empty(), "the label is gone");
    check(document.undo(), "the delete is one undo step");
    check(document.texts().size() == 1, "undo brings the label back");
}

/// A push/pull the kernel refuses says why, the way a refused fillet does.
void aRefusedPushSaysWhy()
{
    Camera camera = testCamera();

    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
    check(document.extrudeFace(0, 2.0) >= 0, "the plate becomes a box");

    wb::PushPullTool tool(document);
    tool.activate();
    const wb::InferQuery top = queryAt(camera, document, wb::Vec3(2.0, 2.0, 2.0));
    check(!tool.click(top), "the first click selects the top face");
    check(!tool.applyDistance(-2.0), "pushing the top through the box is refused");

    const std::string prompt = tool.prompt(wb::Unit::Millimeter).text;
    check(prompt.find("refused") != std::string::npos,
          "the status line says it was refused: " + prompt);
    check(prompt.find("fold") != std::string::npos, "and names the reason: " + prompt);
    check(document.mesh().faceCount() == 6, "the refused push left the box as it was");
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

/// Reported: select a cube's top face, then push/pull a side face — the top is
/// still selected afterwards. That is the intended behaviour: the selection is
/// document state, not tool state, so another tool's edit leaves it alone. The
/// part that has to be checked is that it is still the *same face*, since the
/// push rebuilds the mesh and every index around it may have moved.
void aPushLeavesTheSelectionOnItsOwnFace()
{
    wb::Document document;
    const Camera camera = testCamera();
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    document.extrudeFace(0, 1.0);
    check(document.mesh().faceCount() == 6, "the cube is built");

    wb::SelectTool select(document);
    select.activate();
    check(select.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 1.0)), false),
          "the top face is selected");
    check(select.selection().size() == 1, "one face is selected, got " +
                                              std::to_string(select.selection().size()));
    if (select.selection().size() != 1) return;

    const int selected = select.selection().front();
    const int topId = document.mesh().faceId(selected);
    check(document.mesh().faceNormal(selected).z > 0.99, "the selected face is the top one");

    // Push the near wall out by a metre, the way the report did with a side face.
    wb::PushPullTool push(document);
    push.activate();
    const wb::InferQuery wall = queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.5));
    check(!push.click(wall), "the first click only arms the wall");
    check(push.applyDistance(1.0), "the wall pushes out");
    checkValid(document, "after pushing a wall with the top face selected");

    check(select.selection().size() == 1, "the top is still the selected face");
    if (select.selection().size() != 1) return;

    const int still = select.selection().front();
    check(document.mesh().faceId(still) == topId,
          "the selection kept its stable id through the push");
    check(document.mesh().faceNormal(still).z > 0.99 &&
              near(document.mesh().faceCenter(still).z, 1.0, 1e-6),
          "and still resolves to the top of the cube");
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

/// A push may land on another part, but it may not drive through it: the two
/// bodies would overlap, with faces buried inside each other and volume counted
/// twice. The wall swept by the push is what crosses.
void pushThroughAnotherSolidIsRefused()
{
    wb::Document document;
    const auto addBox = [&document](double x0, double x1, double size) {
        const int bottom = document.mesh().faceCount();
        document.addFace({wb::Vec3(x0, 0.0, 0.0), wb::Vec3(x1, 0.0, 0.0),
                          wb::Vec3(x1, size, 0.0), wb::Vec3(x0, size, 0.0)});
        document.extrudeFace(bottom, size);
    };
    addBox(0.0, 1.0, 0.6);  // the bar
    addBox(1.3, 2.0, 0.6);  // a separate block, 0.3 m away

    int end = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceNormal(face).x < 0.99) continue;
        bool farSide = true;
        for (int vertex : document.mesh().faceLoop(face)) {
            if (std::abs(document.mesh().vertices()[vertex].position.x - 1.0) > 1e-9)
                farSide = false;
        }
        if (farSide) end = face;
    }
    check(end >= 0, "the bar's far end face is found");

    const int facesBefore = document.mesh().faceCount();
    wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
    check(document.extrudeFace(end, 0.6, false, &refusal) < 0,
          "a push through another solid is refused");
    check(refusal == wb::PushPullRefusal::SweepsThroughAnotherSolid,
          "the refusal names the solid that would be crossed");
    check(document.mesh().faceCount() == facesBefore, "a refused push changes nothing");
    checkValid(document, "after a push refused for crossing another part");

    // Stopping short of the block is an ordinary push into the gap.
    check(document.extrudeFace(end, 0.2, false, &refusal) >= 0,
          "a push into the gap beside another part is allowed");
    check(refusal == wb::PushPullRefusal::None, "an allowed push reports no refusal");
    checkValid(document, "after a push beside another part");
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

/// A small face is picked by its middle. Its own corners and edges used to take
/// every click within the snap budget, and ten pixels is most of a small face,
/// so the face could only be selected by covering it exactly.
void aSmallFaceIsPickedByItsMiddle()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                            wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
          "the plate is built");
    check(document.addFace({wb::Vec3(1.65, 1.65, 0.0), wb::Vec3(2.35, 1.65, 0.0),
                            wb::Vec3(2.35, 2.35, 0.0), wb::Vec3(1.65, 2.35, 0.0)}),
          "the small face is drawn on the plate");
    check(document.mesh().faceCount() == 2, "the plate is split in two");

    Camera camera = testCamera();
    wb::SelectTool select(document);
    select.activate();

    select.hover(queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0), 10.0));
    check(select.hoveredKind() == wb::SelectionKind::Face,
          "the middle of the small face is the face, not one of its edges");
    check(select.hoveredFace() >= 0 &&
              glm::distance(document.mesh().faceCenter(select.hoveredFace()),
                            wb::Vec3(2.0, 2.0, 0.0)) < 0.01,
          "the face picked is the small one");

    // Right on a boundary the edge still wins, so edges stay selectable.
    select.hover(queryAt(camera, document, wb::Vec3(2.34, 2.0, 0.0), 10.0));
    check(select.hoveredKind() == wb::SelectionKind::Edge,
          "an edge the pointer is on still wins");
}

/// A thin face is picked by its middle too. A strip a few pixels wide is within
/// any fixed edge budget along its whole width, so with one the face could never
/// be selected however carefully it was aimed at.
void aThinFaceIsPickedByItsMiddle()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                            wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)}),
          "the plate is built");
    // Two lines close together leave a strip 0.2 m wide between them.
    check(document.addEdge({0.0, 1.9, 0.0}, {4.0, 1.9, 0.0}), "the first line is drawn");
    check(document.addEdge({0.0, 2.1, 0.0}, {4.0, 2.1, 0.0}), "the second line is drawn");
    check(document.mesh().faceCount() == 3,
          "the plate is three faces with a strip between them, got " +
              std::to_string(document.mesh().faceCount()));

    Camera camera = testCamera();
    wb::SelectTool select(document);
    select.activate();

    select.hover(queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0), 10.0));
    check(select.hoveredKind() == wb::SelectionKind::Face,
          "the middle of the strip is the face, not one of its edges");
    check(select.hoveredFace() >= 0 &&
              glm::distance(document.mesh().faceCenter(select.hoveredFace()),
                            wb::Vec3(2.0, 2.0, 0.0)) < 0.01,
          "the face picked is the strip");
    check(select.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0), 10.0), false),
          "clicking the middle of the strip selects it");
    check(select.selection().size() == 1, "one face is selected");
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


/// Presets turn a hovered board face into a joint footprint: the nearest edge
/// sets the direction and the open side, the hovered point sets the offset, and
/// the width and depth come from the preset or from typed values. Drawing the
/// footprint and cutting it are one command, so one undo restores the board.
void jointPresetsCutBoards()
{
    const auto makeBoard = [](wb::Document& document) {
        check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.2, 0.0, 0.0),
                                wb::Vec3(0.2, 0.1, 0.0), wb::Vec3(0.0, 0.1, 0.0)}),
              "the joint board is built");
        check(document.extrudeFace(0, 0.02) >= 0, "the joint board is 20 mm thick");
    };
    Camera camera = testCamera();

    {
        // A rabbet runs flush with the nearest long edge.
        wb::Document document;
        makeBoard(document);
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Rabbet);
        check(near(joint.width(), 0.012) && near(joint.depth(), 0.012),
              "the rabbet preset is 12 x 12 mm");

        const wb::Vec3 point(0.1, 0.002, 0.02);
        joint.hover(queryAt(camera, document, point));
        check(joint.hasFace(), "the rabbet target face is picked");
        check(joint.previewLines().size() == 8, "the rabbet footprint is previewed");

        const double before = volume(document);
        const auto revision = document.revision();
        check(joint.click(queryAt(camera, document, point)), "the rabbet is cut");
        check(near(before - volume(document), 0.2 * 0.012 * 0.012, 1e-9),
              "the rabbet removes 200 x 12 x 12 mm, got " +
                  std::to_string(before - volume(document)));
        check(document.revision() == revision + 1,
              "drawing the footprint and cutting it are one undo step");
        checkValid(document, "after a preset rabbet");
        check(document.undo() && near(volume(document), before, 1e-9),
              "one undo restores the rabbet");
    }

    {
        // A dado crosses the face from the nearest edge to the far side.
        wb::Document document;
        makeBoard(document);
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Dado);

        // The default test camera frames metres, which makes this 200 mm board
        // only a few pixels wide; a closer camera keeps the middle an On Face
        // hit instead of an edge snap.
        Camera close = testCamera();
        close.setDistance(1.0);

        // A dado is usually wanted in the middle. Two and a half millimetres
        // off the centre still snaps there: the face's smaller span is 100 mm,
        // so the snap zone is 5 mm.
        const wb::Vec3 offCentre(0.1025, 0.05, 0.02);
        joint.hover(queryAt(close, document, offCentre));
        check(joint.centered(), "the dado snaps to the middle of the face");
        double minX = 1e9;
        double maxX = -1e9;
        for (const wb::Vec3& point : joint.previewLines()) {
            minX = std::min(minX, point.x);
            maxX = std::max(maxX, point.x);
        }
        check(near(minX, 0.094, 1e-9) && near(maxX, 0.106, 1e-9),
              "the centred dado straddles the face's middle");
        const wb::Vec3 awayFromCentre(0.15, 0.05, 0.02);
        joint.hover(queryAt(close, document, awayFromCentre));
        check(!joint.centered(), "the dado does not snap away from the middle");

        const double before = volume(document);
        check(joint.click(queryAt(close, document, offCentre)), "the dado is cut");
        check(near(before - volume(document), 0.012 * 0.1 * 0.008, 1e-9),
              "the dado removes a 12 x 100 x 8 mm channel, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after a preset dado");
    }

    {
        // A groove is stopped at both ends, and typed values replace the preset.
        wb::Document document;
        makeBoard(document);
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Groove);

        const wb::Vec3 point(0.1, 0.03, 0.02);
        joint.hover(queryAt(camera, document, point));
        check(joint.previewDimensions(0.008, 0.004), "typed groove dimensions are taken");
        const double before = volume(document);
        check(joint.click(queryAt(camera, document, point)), "the groove is cut");
        check(near(before - volume(document), (0.2 - 0.02) * 0.008 * 0.004, 1e-9),
              "the stopped groove removes 180 x 8 x 4 mm, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after a typed groove");
    }

    {
        // A groove preview stays on the side face near the board's end. The
        // side is only 20 mm thick, too narrow for the 10 mm stops at each end
        // of a groove running across the thickness; the nearest-edge rule used
        // to pick the short end edge and drop the preview there. Every preset
        // keeps its preview near the end and in the middle.
        wb::Document document;
        makeBoard(document);
        wb::JointTool joint(document);
        Camera front;
        front.setViewport(1000, 800);
        CameraView view;
        view.target = wb::Vec3(0.1, 0.0, 0.01);
        view.distance = 1.0;
        view.yaw = -std::numbers::pi * 0.5;
        view.pitch = 0.0;
        view.orthoHeight = 0.1;
        view.orthographic = true;
        check(front.setView(view), "the joint side camera is set");

        const wb::Vec3 nearEnd(0.196, 0.0, 0.01);
        const wb::Vec3 middle(0.1, 0.0, 0.01);
        for (wb::JointPreset preset :
             {wb::JointPreset::Groove, wb::JointPreset::Rabbet, wb::JointPreset::Dado,
              wb::JointPreset::HalfLap, wb::JointPreset::Dovetail}) {
            const std::string name = wb::jointPresetName(preset);
            joint.setPreset(preset);
            joint.hover(queryAt(front, document, nearEnd, 6.0));
            check(joint.hasFace(), name + ": the side face is picked near its end");
            check(!joint.previewLines().empty(),
                  name + ": the preview stays near the board end");
            joint.hover(queryAt(front, document, middle, 6.0));
            check(!joint.previewLines().empty(),
                  name + ": the preview stays at the middle of the board side");
        }
        joint.setPreset(wb::JointPreset::Groove);
        joint.hover(queryAt(front, document, nearEnd, 6.0));
        const double before = volume(document);
        check(joint.click(queryAt(front, document, nearEnd, 6.0)),
              "the groove near the side's end is cut");
        check(near(before - volume(document), (0.2 - 0.02) * 0.006 * 0.006, 1e-9),
              "the end-side groove runs the length of the board, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after a groove near the side's end");
    }

    {
        wb::Document document;
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::HalfLap);
        check(near(joint.width(), 0.0) && near(joint.depth(), 0.025),
              "the half lap asks for half the face and a 25 mm lap");
        joint.cyclePreset(1);
        check(joint.preset() == wb::JointPreset::Dovetail,
              "the half lap is followed by the dovetail");
        joint.setPreset(wb::JointPreset::Dovetail);
        check(near(joint.width(), 0.012) && near(joint.depth(), 0.025),
              "the dovetail preset is 12 mm at the mouth, 25 mm deep");
        joint.cyclePreset(1);
        check(joint.preset() == wb::JointPreset::Mortise,
              "the dovetail is followed by the mortise");
        joint.cyclePreset(1);
        check(joint.preset() == wb::JointPreset::Tenon,
              "the mortise is followed by the tenon");
        check(near(joint.width(), 0.012) && near(joint.depth(), 0.025),
              "the tenon preset is 12 mm wide, 25 mm long");
        joint.cyclePreset(1);
        check(joint.preset() == wb::JointPreset::Groove, "the presets wrap at the end");
        joint.cyclePreset(-1);
        check(joint.preset() == wb::JointPreset::Tenon,
              "the presets step back over the tenon");
        joint.cyclePreset(-1);
        check(joint.preset() == wb::JointPreset::Mortise,
              "the presets step back over the mortise");
        joint.cyclePreset(-1);
        check(joint.preset() == wb::JointPreset::Dovetail, "the presets wrap backwards");
    }
}

/// A 40 x 40 x 1000 mm post: a narrow face where a dado wants most or all of
/// the width. The footprint's start used to be clamped against `maxAlong -
/// width` without first checking that the channel fits, so a width equal to
/// the face (or wider) inverted the range and libstdc++ aborted the process.
void dadoOnANarrowPost()
{
    constexpr double kPost = 0.04;
    constexpr double kLength = 1.0;

    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kPost, 0.0, 0.0),
                            wb::Vec3(kPost, kPost, 0.0), wb::Vec3(0.0, kPost, 0.0)}),
          "the narrow post is built");
    check(document.extrudeFace(0, kLength) >= 0, "the post is 1 m long");

    Camera camera = testCamera();
    camera.setDistance(4.0);
    const wb::Vec3 middle(kPost * 0.5, kPost * 0.5, kLength);

    {
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Dado);
        joint.hover(queryAt(camera, document, middle));
        check(joint.hasFace(), "the post's end face is picked for a dado");

        const double before = volume(document);
        check(joint.click(queryAt(camera, document, middle)), "the post's dado is cut");
        check(near(before - volume(document), 0.012 * kPost * 0.008, 1e-12),
              "the post's dado removes 12 x 40 x 8 mm, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after a dado on a 40 mm post");
    }

    {
        // The board sits off the origin, so its 40 mm span is a hair under
        // 0.04 in binary: asking for the full 40 mm used to invert the clamp.
        wb::Document offset;
        constexpr double o = 0.001;
        check(offset.addFace({wb::Vec3(o, o, 0.0), wb::Vec3(o + kPost, o, 0.0),
                              wb::Vec3(o + kPost, o + kPost, 0.0),
                              wb::Vec3(o, o + kPost, 0.0)}),
              "the offset post is built");
        check(offset.extrudeFace(0, kLength) >= 0, "the offset post is 1 m long");

        wb::JointTool joint(offset);
        joint.setPreset(wb::JointPreset::Dado);
        check(joint.previewDimensions(kPost, 0.008), "a full-width dado is asked for");
        const wb::Vec3 point(o + kPost * 0.5, o + kPost * 0.5, kLength);
        joint.hover(queryAt(camera, offset, point));
        check(joint.hasFace(), "the offset post's end face is picked");
        check(joint.previewLines().size() == 8,
              "a full-width dado on a 40 mm face still draws a footprint");
        check(joint.click(queryAt(camera, offset, point)), "the full-width dado is cut");
        checkValid(offset, "after a full-width dado on a 40 mm post");
    }

    {
        // A long face whose nearest edge is the 40 mm end: its along span is
        // 40 mm while it runs a metre inward, so an oversized width is not
        // capped by the inward span. This is the inverted range that aborted.
        wb::Document longBoard;
        check(longBoard.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kPost, 0.0, 0.0),
                                 wb::Vec3(kPost, kLength, 0.0),
                                 wb::Vec3(0.0, kLength, 0.0)}),
              "the long board is built");
        check(longBoard.extrudeFace(0, kPost) >= 0, "the long board is 40 mm thick");

        wb::JointTool joint(longBoard);
        joint.setPreset(wb::JointPreset::Dado);
        check(joint.previewDimensions(0.05, 0.008), "a 50 mm dado is asked for on a 40 mm edge");
        const wb::Vec3 nearEnd(kPost * 0.5, 0.02, kPost);
        joint.hover(queryAt(camera, longBoard, nearEnd));
        check(joint.previewLines().size() == 8,
              "an oversized dado is clamped to the 40 mm edge");
        const double before = volume(longBoard);
        check(joint.click(queryAt(camera, longBoard, nearEnd)),
              "the clamped dado is cut");
        // A dado spans the face, so the cut is 40 mm wide along the edge,
        // the board's full length inward, and 8 mm deep.
        check(near(before - volume(longBoard), kPost * kLength * 0.008, 1e-9),
              "the clamped dado runs the board's full length, got " +
                  std::to_string(before - volume(longBoard)));
        checkValid(longBoard, "after a clamped dado on a long board");
    }

    {
        // A channel wider than a square face is clamped to the face instead of
        // inverting the clamp; the request becomes the full-face slice.
        wb::Document wide;
        check(wide.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kPost, 0.0, 0.0),
                            wb::Vec3(kPost, kPost, 0.0), wb::Vec3(0.0, kPost, 0.0)}),
              "the oversize board is built");
        check(wide.extrudeFace(0, kLength) >= 0, "the oversize board is 1 m long");

        wb::JointTool joint(wide);
        joint.setPreset(wb::JointPreset::Dado);
        check(joint.previewDimensions(0.05, 0.008), "an oversize dado is asked for");
        const wb::Vec3 point(kPost * 0.5, kPost * 0.5, kLength);
        joint.hover(queryAt(camera, wide, point));
        check(joint.previewLines().size() == 8, "an oversize dado is clamped to the face");
        check(joint.click(queryAt(camera, wide, point)),
              "the clamped dado on a square face is cut");
        checkValid(wide, "after a clamped dado on a square face");
    }
}

/// The joint preview reports the clear space between its footprint and each
/// face edge, so the placement can be read before the cut is made.
void jointPreviewShowsItsPlacement()
{
    wb::Document document;
    Camera camera = testCamera();
    constexpr double kLength = 2.0;
    constexpr double kWidth = 1.0;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kLength, 0.0, 0.0),
                            wb::Vec3(kLength, kWidth, 0.0), wb::Vec3(0.0, kWidth, 0.0)}),
          "the board face is drawn");
    const wb::Vec3 centre(kLength * 0.5, kWidth * 0.5, 0.0);

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Dado);
    joint.hover(queryAt(camera, document, centre));
    check(joint.hasFace(), "the board face is picked for the dado");
    check(joint.centered(), "the dado centres on the face");
    check(joint.gaps().size() == 2,
          "a through dado reports the two gaps along the edge, got " +
              std::to_string(joint.gaps().size()));
    if (joint.gaps().size() == 2) {
        check(near(joint.gaps()[0].distance, 0.994, 1e-9),
              "the gap before the dado is 994 mm, got " +
                  std::to_string(joint.gaps()[0].distance));
        check(near(joint.gaps()[1].distance, 0.994, 1e-9),
              "the gap after the dado is 994 mm, got " +
                  std::to_string(joint.gaps()[1].distance));
        check(near(glm::distance(joint.gaps()[0].from, joint.gaps()[0].to), 0.994, 1e-9),
              "the drawn gap spans its own distance, got " +
                  std::to_string(glm::distance(joint.gaps()[0].from, joint.gaps()[0].to)));
    }

    joint.setPreset(wb::JointPreset::Groove);
    joint.hover(queryAt(camera, document, centre));
    check(joint.gaps().size() == 4,
          "a stopped groove reports all four gaps, got " +
              std::to_string(joint.gaps().size()));
    if (joint.gaps().size() == 4) {
        check(near(joint.gaps()[0].distance, 0.010, 1e-9) &&
                  near(joint.gaps()[1].distance, 0.010, 1e-9),
              "the groove stops 10 mm short of each end");
        check(near(joint.gaps()[2].distance, 0.497, 1e-9) &&
                  near(joint.gaps()[3].distance, 0.497, 1e-9),
              "and sits 497 mm from each long edge");
    }

    // With no face under the cursor there is no footprint and no gap to draw.
    joint.hover(queryAt(camera, document, wb::Vec3(3.0, 3.0, 0.0)));
    check(!joint.hasFace() && joint.gaps().empty(),
          "leaving the face clears the placement gaps");
}

/// The reference edge is the nearest face edge, which on a square face changes
/// with the cursor. Turning it picks the direction the joint runs instead of
/// following whichever edge happens to be closest.
void jointTurnsItsReferenceEdge()
{
    wb::Document document;
    Camera camera = testCamera();
    constexpr double kSide = 2.0;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kSide, 0.0, 0.0),
                            wb::Vec3(kSide, kSide, 0.0), wb::Vec3(0.0, kSide, 0.0)}),
          "the square face is drawn");
    const wb::Vec3 centre(kSide * 0.5, kSide * 0.5, 0.0);

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Groove);
    joint.hover(queryAt(camera, document, centre));
    check(joint.hasFace() && joint.previewLines().size() >= 8,
          "the groove is previewed on the square face");

    // The preview is a thin strip: its long axis is the direction the groove
    // runs, so the bounds say which way the reference edge points it.
    const auto spans = [](const wb::JointTool& tool) {
        double minX = 1e9;
        double maxX = -1e9;
        double minY = 1e9;
        double maxY = -1e9;
        for (const wb::Vec3& point : tool.previewLines()) {
            minX = std::min(minX, point.x);
            maxX = std::max(maxX, point.x);
            minY = std::min(minY, point.y);
            maxY = std::max(maxY, point.y);
        }
        return glm::dvec2(maxX - minX, maxY - minY);
    };
    const glm::dvec2 before = spans(joint);
    check(std::abs(before.x - before.y) > 0.5,
          "the groove starts long in one direction, got " + std::to_string(before.x) + " x " +
              std::to_string(before.y));
    const bool ranAlongX = before.x > before.y;

    joint.turnReference(1);
    const glm::dvec2 after = spans(joint);
    check((after.x > after.y) != ranAlongX && std::abs(after.x - after.y) > 0.5,
          "one turn runs the groove across the face, got " + std::to_string(after.x) + " x " +
              std::to_string(after.y));

    // The turned edge is held while the cursor moves on the same face.
    joint.hover(queryAt(camera, document, wb::Vec3(centre.x + 0.2, centre.y + 0.1, 0.0)));
    const glm::dvec2 moved = spans(joint);
    check((moved.x > moved.y) == (after.x > after.y),
          "the turned reference survives moving on the same face");

    // A second face starts from its own nearest edge, not the turned one.
    check(document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                            wb::Vec3(6.0, kSide, 0.0), wb::Vec3(4.0, kSide, 0.0)}),
          "a second square face is drawn");
    joint.hover(queryAt(camera, document, wb::Vec3(5.0, kSide * 0.5, 0.0)));
    const glm::dvec2 other = spans(joint);
    check(std::abs(other.x - other.y) > 0.5,
          "the second face previews a groove, got " + std::to_string(other.x) + " x " +
              std::to_string(other.y));
}

/// A board face that already carries a groove is still cuttable: a stopped
/// groove leaves the face with an opening, and the next groove goes beside it.
void twoGroovesOnOneBoardFace()
{
    wb::Document document;
    Camera camera = testCamera();
    constexpr double kSide = 2.0;
    constexpr double kThickness = 0.02;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kSide, 0.0, 0.0),
                            wb::Vec3(kSide, kSide, 0.0), wb::Vec3(0.0, kSide, 0.0)}),
          "the board face is drawn");
    check(document.extrudeFace(0, kThickness) >= 0, "the board is 20 mm thick");

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Groove);
    check(joint.previewDimensions(0.006, 0.006), "the groove takes a size");
    const wb::InferQuery first =
        queryAt(camera, document, wb::Vec3(kSide * 0.5, kSide * 0.5, kThickness));
    joint.hover(first);
    check(joint.hasFace(), "the first groove is aimed");
    check(joint.click(first), "the first groove is cut");

    int openings = 0;
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        if (document.mesh().faceLoops(face).size() > 1) ++openings;
    check(openings > 0, "the cut left the board face with an opening");

    // Near the bottom edge, so the second groove runs beside the first rather
    // than across it: a groove that crossed the opening is refused.
    const wb::InferQuery second =
        queryAt(camera, document, wb::Vec3(kSide * 0.75, kSide * 0.15, kThickness));
    joint.hover(second);
    check(joint.hasFace(), "the second groove is aimed at the same board");
    check(!joint.previewLines().empty(), "a face with an opening still previews a groove");
    const int faces = document.mesh().faceCount();
    check(joint.click(second), "the second groove is cut");
    check(document.mesh().faceCount() > faces, "the second cut added geometry");
    std::string error;
    check(document.mesh().validate(&error), "the board stays valid: " + error);

    // Aimed across the board instead, the next groove would run through an
    // opening, and that is refused rather than cut through it.
    joint.hover(second);
    check(!joint.previewLines().empty(), "the groove aimed beside the opening previews");
    joint.turnReference(1);
    check(joint.previewLines().empty(),
          "a groove across an opening is refused instead of crossing it");
}

/// Each preset keeps the width and depth it was last given, so stepping through
/// [ ] and back does not throw a typed size away.
void jointRemembersEachPresetsDimensions()
{
    wb::Document document;
    wb::JointTool joint(document);

    joint.setPreset(wb::JointPreset::Groove);
    check(joint.previewDimensions(0.008, 0.004), "the groove takes typed dimensions");
    joint.setPreset(wb::JointPreset::Dado);
    check(near(joint.width(), wb::jointDefaultWidth(wb::JointPreset::Dado), 1e-12),
          "a preset starts at its own default the first time");
    check(joint.previewDimensions(0.02, 0.01), "the dado takes typed dimensions");

    joint.setPreset(wb::JointPreset::Groove);
    check(near(joint.width(), 0.008, 1e-12) && near(joint.depth(), 0.004, 1e-12),
          "the groove's typed size comes back");
    joint.setPreset(wb::JointPreset::Dado);
    check(near(joint.width(), 0.02, 1e-12) && near(joint.depth(), 0.01, 1e-12),
          "the dado's typed size comes back");

    joint.setPreset(wb::JointPreset::Groove);
    for (int step = 0; step < wb::kJointPresetCount; ++step) joint.cyclePreset(1);
    check(joint.preset() == wb::JointPreset::Groove, "five steps return to the groove");
    check(near(joint.width(), 0.008, 1e-12) && near(joint.depth(), 0.004, 1e-12),
          "cycling every preset keeps the groove's size");
}

/// The preview shows how deep the cut goes, not just its mouth on the face.
void jointPreviewShowsItsDepth()
{
    wb::Document document;
    Camera camera = testCamera();
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.2, 0.0, 0.0),
                            wb::Vec3(0.2, 0.1, 0.0), wb::Vec3(0.0, 0.1, 0.0)}),
          "the board face is drawn for the depth preview");

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Rabbet);
    joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.05, 0.0)));
    check(joint.hasFace(), "the rabbet is previewed on the board face");

    const std::size_t corners = joint.previewLines().size() / 2;
    check(corners == 4, "the rabbet's mouth has four corners, got " + std::to_string(corners));
    const std::vector<wb::Vec3>& depth = joint.depthPreviewLines();
    check(depth.size() == corners * 4,
          "a wall per corner and the floor, got " + std::to_string(depth.size()));

    // Each wall runs straight into the board by the joint's depth, and the
    // floor closes them all at that depth.
    bool walls = depth.size() == corners * 4;
    for (std::size_t i = 0; walls && i + 1 < corners * 2; i += 2) {
        const wb::Vec3 step = depth[i + 1] - depth[i];
        walls = near(step.x, 0.0, 1e-12) && near(step.y, 0.0, 1e-12) &&
                near(step.z, -joint.depth(), 1e-12);
    }
    check(walls, "each wall drops by the joint's depth into the board");
    bool floor = depth.size() == corners * 4;
    for (std::size_t i = corners * 2; floor && i < depth.size(); ++i)
        floor = near(depth[i].z, -joint.depth(), 1e-12);
    check(floor, "the floor outline is drawn at the joint's depth");

    // The same walls and floor as triangles for the translucent fill: two
    // triangles per wall plus the floor fan, all inside the cut's depth.
    const std::vector<wb::Vec3>& faces = joint.depthPreviewFaces();
    const std::size_t expected = (corners * 2 + (corners - 2)) * 3;
    check(faces.size() == expected,
          "the preview fills the walls and the floor, got " + std::to_string(faces.size()));
    bool inBoard = !faces.empty();
    for (const wb::Vec3& point : faces)
        inBoard = inBoard && point.z <= 1e-12 && point.z >= -joint.depth() - 1e-12;
    check(inBoard, "the preview fill stays inside the cut's depth");

    joint.hover(queryAt(camera, document, wb::Vec3(3.0, 3.0, 0.0)));
    check(joint.depthPreviewLines().empty(), "leaving the face clears the depth preview");
    check(joint.depthPreviewFaces().empty(), "leaving the face clears the depth fill");
}

/// A cut leaves the tool armed: the preset, its size and the turned direction
/// survive, so a run of joints is one hover and one click each.
void jointStaysArmedAfterACut()
{
    wb::Document document;
    Camera camera = testCamera();
    constexpr double kSide = 2.0;
    constexpr double kThickness = 0.02;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kSide, 0.0, 0.0),
                            wb::Vec3(kSide, kSide, 0.0), wb::Vec3(0.0, kSide, 0.0)}),
          "the square face is drawn");
    check(document.extrudeFace(0, kThickness) >= 0, "the board is 20 mm thick");
    const wb::Vec3 centre(kSide * 0.5, kSide * 0.5, kThickness);

    const auto runsAlongX = [](const wb::JointTool& tool) {
        double minX = 1e9;
        double maxX = -1e9;
        double minY = 1e9;
        double maxY = -1e9;
        for (const wb::Vec3& point : tool.previewLines()) {
            minX = std::min(minX, point.x);
            maxX = std::max(maxX, point.x);
            minY = std::min(minY, point.y);
            maxY = std::max(maxY, point.y);
        }
        return (maxX - minX) > (maxY - minY);
    };

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Rabbet);
    check(joint.previewDimensions(0.012, 0.008), "the rabbet takes a size");
    const wb::InferQuery first = queryAt(camera, document, centre);
    joint.hover(first);
    check(joint.hasFace(), "the first rabbet is aimed");
    joint.turnReference(1);
    const bool turnedAlongX = runsAlongX(joint);

    check(joint.click(first), "the first rabbet is cut");
    check(!joint.hasFace() && joint.previewLines().empty() && joint.gaps().empty(),
          "the cut clears the hovered face");
    check(joint.preset() == wb::JointPreset::Rabbet && near(joint.width(), 0.012, 1e-12) &&
              near(joint.depth(), 0.008, 1e-12),
          "the preset and its size survive the cut");

    // A second hover on the same board: no tool change, no preset change, and
    // the turned direction is still the one on screen even though the cut
    // rebuilt the face's loop.
    const wb::InferQuery second =
        queryAt(camera, document, wb::Vec3(centre.x + 0.2, centre.y + 0.2, kThickness));
    joint.hover(second);
    check(joint.hasFace(), "the second rabbet is aimed");
    check(!joint.previewLines().empty(), "the second rabbet previews");
    if (!joint.previewLines().empty())
        check(runsAlongX(joint) == turnedAlongX,
              "the turned direction survives the cut while the cursor stays on the face");

    // And the tool is armed for another cut without being re-selected: a new
    // board takes the click straight away, at the preset's size.
    check(document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                            wb::Vec3(6.0, kSide, 0.0), wb::Vec3(4.0, kSide, 0.0)}),
          "a second board is drawn");
    int secondBoard = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 middle = document.mesh().faceCenter(face);
        if (std::abs(middle.x - 5.0) < 1e-9 && std::abs(middle.y - 1.0) < 1e-9 &&
            std::abs(middle.z) < 1e-9)
            secondBoard = face;
    }
    check(secondBoard >= 0 && document.extrudeFace(secondBoard, kThickness) >= 0,
          "the second board is 20 mm thick");
    const int faces = document.mesh().faceCount();
    const wb::InferQuery third = queryAt(camera, document, wb::Vec3(5.0, 1.0, kThickness));
    joint.hover(third);
    check(joint.hasFace(), "the second board is aimed without re-selecting the tool");
    check(joint.click(third), "another rabbet is cut straight away");
    check(document.mesh().faceCount() > faces, "the cut changed the model");
    std::string error;
    check(document.mesh().validate(&error), "the boards stay valid: " + error);
}

/// A joint butted against an existing pocket's wall widens that pocket instead
/// of being refused, which is the material a single wider joint would take.
void aRabbetBesideAnotherWidensThePocket()
{
    wb::Document document;
    Camera camera = testCamera();
    constexpr double kSide = 2.0;
    constexpr double kThickness = 0.02;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kSide, 0.0, 0.0),
                            wb::Vec3(kSide, kSide, 0.0), wb::Vec3(0.0, kSide, 0.0)}),
          "the board face is drawn");
    check(document.extrudeFace(0, kThickness) >= 0, "the board is 20 mm thick");
    const double whole = volume(document);

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Rabbet);
    check(joint.previewDimensions(0.012, 0.008), "the rabbet takes a size");
    const wb::InferQuery first =
        queryAt(camera, document, wb::Vec3(kSide * 0.5, kSide * 0.5, kThickness));
    joint.hover(first);
    check(joint.click(first), "the first rabbet is cut");
    const double oneRabbet = 2.0 * 0.012 * 0.008;
    check(near(whole - volume(document), oneRabbet, 1e-9),
          "the first rabbet removes 12 x 8 mm along the 2 m edge, got " +
              std::to_string(whole - volume(document)));

    // The next one butts against the pocket's own wall, 12 mm further in.
    const double afterFirst = volume(document);
    const wb::InferQuery second = queryAt(camera, document, wb::Vec3(kSide * 0.5, 0.2, kThickness));
    joint.hover(second);
    check(!joint.previewLines().empty(), "the second rabbet previews beside the pocket");
    check(joint.click(second), "a rabbet butted against the pocket's wall is cut");
    check(near(afterFirst - volume(document), oneRabbet, 1e-9),
          "it takes the same 12 x 8 mm, got " + std::to_string(afterFirst - volume(document)));
    std::string error;
    check(document.mesh().validate(&error), "the widened board stays valid: " + error);
}

/// An L-shaped face's bounding span reaches past its missing corner, so a groove
/// placed from the bottom edge has to be limited by the arm it sits on.
void aGrooveOnAConcaveFaceStaysOnIt()
{
    wb::Document document;
    Camera camera = testCamera();
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                            wb::Vec3(1.0, 0.5, 0.0), wb::Vec3(0.5, 0.5, 0.0),
                            wb::Vec3(0.5, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the L-shaped face is drawn");

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Groove);
    joint.hover(queryAt(camera, document, wb::Vec3(0.75, 0.2, 0.0)));
    check(joint.hasFace(), "the bottom arm holds the first hover");
    // Lock the bottom edge, so the groove runs along it while the cursor is
    // elsewhere on the face.
    joint.turnReference(0);
    joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.95, 0.0)));

    check(!joint.previewLines().empty(), "a groove from the bottom edge still fits");
    bool onFace = true;
    for (const wb::Vec3& point : joint.previewLines())
        onFace = onFace && document.mesh().pointWithinFace(0, point);
    check(onFace, "the groove stays on the L's real boundary, not its bounding box");
    bool gapsOnFace = true;
    for (const wb::JointGap& gap : joint.gaps())
        gapsOnFace = gapsOnFace && document.mesh().pointWithinFace(0, gap.from) &&
                     document.mesh().pointWithinFace(0, gap.to);
    check(gapsOnFace, "its placement readouts stay on the face");
}

/// An L-shaped side face: a through dado in the long arm has to stop at that
/// arm's own far side instead of spanning the concave face's bounding box and
/// leaving the board, which is what made the tool refuse the cut.
void jointCutsADadoOnAnLShapedBoard()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.04, 0.0, 0.0),
                            wb::Vec3(0.04, 0.04, 0.0), wb::Vec3(0.0, 0.04, 0.0)}),
          "the L board's base is drawn");
    check(document.extrudeFace(0, 0.5) >= 0, "the 500 mm bar is built");
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.0, 0.04, 0.0),
                            wb::Vec3(0.0, 0.04, 0.04), wb::Vec3(0.0, 0.0, 0.04)}),
          "the 40 x 40 foot is drawn on the side");
    int foot = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 centre = document.mesh().faceCenter(face);
        if (std::abs(centre.x) < 1e-9 && std::abs(centre.z - 0.02) < 1e-9) foot = face;
    }
    check(foot >= 0 && document.extrudeFace(foot, 0.04) >= 0, "the foot is pushed out");
    checkValid(document, "after building the L");

    // The long side face is concave now; find it by its six corners.
    int lFace = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceLoop(face).size() == 6 &&
            document.mesh().faceNormal(face).y < -0.99)
            lFace = face;
    }
    check(lFace >= 0, "the L-shaped side face is found");

    Camera camera = testCamera();
    camera.setTarget(wb::Vec3(0.0, 0.0, 0.18));
    camera.setDistance(0.8);

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Dado);
    const wb::InferQuery middle = queryAt(camera, document, wb::Vec3(0.02, 0.0, 0.25), 10.0);
    joint.hover(middle);
    check(joint.hasFace() && joint.face() == lFace, "the middle of the L face is picked");
    check(!joint.previewLines().empty(),
          "the dado previews in the long arm instead of crossing the notch");

    // A placement readout measures to a real edge. The concave face's bounding
    // span reaches past the missing corner, so measuring to it would put a gap
    // out in empty space where the dado is flush with the arm's far side.
    for (const wb::JointGap& gap : joint.gaps()) {
        check(document.mesh().pointWithinFace(lFace, gap.from) &&
                  document.mesh().pointWithinFace(lFace, gap.to),
              "the dado's placement gap stays on the face, got " +
                  std::to_string(gap.distance));
    }

    const double before = volume(document);
    check(joint.click(middle), "the dado cuts the L-shaped board");
    std::string error;
    check(document.mesh().validate(&error), "the L stays valid after the dado: " + error);
    check(near(before - volume(document), 0.04 * 0.012 * 0.008, 1e-9),
          "the dado removes a 40 x 12 x 8 mm channel, got " +
              std::to_string(before - volume(document)));
}

/// A protractor leaves a short dashed guide through its corner. The line tool
/// has to snap along the whole line that guide is drawn as, not only the span
/// between its two stored points, or a drawing cannot follow the reference.
void aLineFollowsAProtractorGuide()
{
    wb::Document document;
    Camera camera = testCamera();
    const wb::Vec3 pivot(0.0, 0.0, 0.0);
    const wb::Vec3 reference(0.02, 0.0, 0.0);  // a 20 mm angle line
    check(document.addGuide(pivot, reference, /*dotted=*/true),
          "the protractor's dashed guide is added");

    wb::LineTool line(document);
    line.activate();

    // A metre out is far beyond the 20 mm span, but still on the drawn line.
    const wb::Vec3 beyond(1.0, 0.0, 0.0);
    line.hover(queryAt(camera, document, beyond));
    check(line.snap().valid && line.snap().kind == wb::SnapKind::OnGuide,
          "the line snaps to the guide beyond its measured span");
    check(glm::distance(line.snap().point, beyond) < 1e-6,
          "the snap lands on the guide line, got " +
              std::to_string(glm::distance(line.snap().point, beyond)));

    // Inside the span it still snaps, and it is the same guide index.
    wb::LineTool inside(document);
    inside.activate();
    inside.hover(queryAt(camera, document, wb::Vec3(0.01, 0.0, 0.0)));
    check(inside.snap().valid && inside.snap().kind == wb::SnapKind::OnGuide,
          "the guide still snaps inside its span");
}

/// A footprint drawn flush with a board's edge is not a closed recess: the cut
/// opens out of the board. These are the three joints the kernel now cuts from
/// an ordinary drawn face and an inward push, checked by the volume removed.
void jointCutsOpenThroughTheEdge()
{
    // 200 x 100 x 20 mm board, top face at z = 20 mm.
    const auto makeBoard = [](wb::Document& document) {
        check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.2, 0.0, 0.0),
                                wb::Vec3(0.2, 0.1, 0.0), wb::Vec3(0.0, 0.1, 0.0)}),
              "the board plate is built");
        check(document.extrudeFace(0, 0.02) >= 0, "the board is extruded to 20 mm");
    };
    const auto faceWithLoop = [](const wb::Document& document,
                                 const std::vector<wb::Vec3>& polygon) {
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            const std::vector<int> loop = document.mesh().faceLoop(face);
            if (loop.size() != polygon.size()) continue;
            bool all = true;
            for (const wb::Vec3& point : polygon) {
                bool found = false;
                for (int vertex : loop)
                    if (glm::distance(document.mesh().vertices()[vertex].position, point) < 1e-9)
                        found = true;
                if (!found) all = false;
            }
            if (all) return face;
        }
        return -1;
    };

    {
        // Through dado: the footprint's ends lie on the top face's long edges,
        // so the channel opens out of both sides of the board.
        wb::Document document;
        makeBoard(document);
        const double before = volume(document);
        const std::vector<wb::Vec3> footprint = {
            wb::Vec3(0.05, 0.0, 0.02), wb::Vec3(0.15, 0.0, 0.02),
            wb::Vec3(0.15, 0.1, 0.02), wb::Vec3(0.05, 0.1, 0.02)};
        check(document.addFace(footprint), "the dado footprint is drawn on the board");
        const int cut = faceWithLoop(document, footprint);
        check(cut >= 0, "the dado footprint is a face");
        check(cut >= 0 && document.extrudeFace(cut, -0.008) >= 0,
              "the dado is pushed through the board");
        check(near(before - volume(document), 0.1 * 0.1 * 0.008, 1e-9),
              "the dado removes a 100 x 100 x 8 mm channel, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after cutting a through dado");
    }

    {
        // Rabbet: the footprint shares one long edge with the board, so the cut
        // opens along that side and the other three walls stand.
        wb::Document document;
        makeBoard(document);
        const double before = volume(document);
        const std::vector<wb::Vec3> footprint = {
            wb::Vec3(0.0, 0.0, 0.02), wb::Vec3(0.2, 0.0, 0.02),
            wb::Vec3(0.2, 0.012, 0.02), wb::Vec3(0.0, 0.012, 0.02)};
        check(document.addFace(footprint), "the rabbet footprint is drawn on the board");
        const int cut = faceWithLoop(document, footprint);
        check(cut >= 0, "the rabbet footprint is a face");
        check(cut >= 0 && document.extrudeFace(cut, -0.008) >= 0,
              "the rabbet is pushed into the board's edge");
        check(near(before - volume(document), 0.2 * 0.012 * 0.008, 1e-9),
              "the rabbet removes a 200 x 12 x 8 mm rebate, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after cutting a rabbet");
    }

    {
        // Half-lap notch: a footprint on the end face, open at the end and
        // through the thickness. The push runs past the face's bottom edge.
        wb::Document document;
        makeBoard(document);
        const double before = volume(document);
        const std::vector<wb::Vec3> footprint = {
            wb::Vec3(0.2, 0.0, 0.0), wb::Vec3(0.2, 0.1, 0.0),
            wb::Vec3(0.2, 0.1, 0.012), wb::Vec3(0.2, 0.0, 0.012)};
        check(document.addFace(footprint), "the lap footprint is drawn on the end");
        const int cut = faceWithLoop(document, footprint);
        check(cut >= 0, "the lap footprint is a face");
        check(cut >= 0 && document.extrudeFace(cut, -0.03) >= 0,
              "the half-lap is pushed in from the end");
        check(near(before - volume(document), 0.1 * 0.012 * 0.03, 1e-9),
              "the half lap removes a 100 x 12 x 30 mm notch, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after cutting a half-lap notch");
    }

    {
        // Dovetail socket: a trapezoid on the end face, narrow at the mouth
        // (12 mm) and flared toward the far side (16 mm), pushed 30 mm in.
        wb::Document document;
        makeBoard(document);
        const double before = volume(document);
        const std::vector<wb::Vec3> footprint = {
            wb::Vec3(0.2, 0.044, 0.0), wb::Vec3(0.2, 0.056, 0.0),
            wb::Vec3(0.2, 0.058, 0.02), wb::Vec3(0.2, 0.042, 0.02)};
        check(document.addFace(footprint), "the dovetail footprint is drawn on the end");
        const int cut = faceWithLoop(document, footprint);
        check(cut >= 0, "the dovetail footprint is a face");
        check(cut >= 0 && document.extrudeFace(cut, -0.03) >= 0,
              "the dovetail socket is pushed in");
        check(near(before - volume(document), 0.014 * 0.02 * 0.03, 1e-9),
              "the dovetail removes its 12-16 mm trapezoid 30 mm deep, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after cutting a dovetail socket");
    }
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

/// Two components with the same name cannot be told apart in the list, so the
/// document suffixes a duplicate rather than accepting it. A rename obeys the
/// same rule, and compares without regard to case.
void componentNamesAreUnique()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    document.addFace({wb::Vec3(3.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 1.0, 0.0), wb::Vec3(3.0, 1.0, 0.0)});

    const int first = document.createComponent({0}, "Frame");
    const int second = document.createComponent({1}, "Frame");
    check(first >= 0 && second >= 0, "two components are made");
    check(document.componentName(first) == "Frame", "the first keeps its name");
    check(document.componentName(second) == "Frame 2",
          "a duplicate name takes the next free suffix");

    check(document.renameComponent(second, "frame"), "a rename to a taken name is accepted");
    check(document.componentName(second) == "frame 2",
          "a rename that collides is suffixed too, case-insensitively");
}

/// Group names share one namespace with component names, so the list to the
/// right can never show two rows with the same label. A duplicate takes the
/// next free suffix, and a rename follows the same rule regardless of case.
void groupNamesAreUnique()
{
    wb::Document document;
    for (int i = 0; i < 3; ++i) {
        document.addFace({wb::Vec3(i * 3.0, 0.0, 0.0), wb::Vec3(i * 3.0 + 1.0, 0.0, 0.0),
                          wb::Vec3(i * 3.0 + 1.0, 1.0, 0.0), wb::Vec3(i * 3.0, 1.0, 0.0)});
    }

    const int first = document.createGroup({0}, "Walls");
    const int second = document.createGroup({1}, "walls");
    check(first >= 0 && second >= 0, "two groups are made");
    check(document.groups()[0].name == "Walls", "the first group keeps its name");
    check(document.groups()[1].name == "walls 2",
          "a group with a taken name is suffixed, case-insensitively");

    const int component = document.createComponent({2}, "Walls");
    check(document.componentName(component) == "Walls 3",
          "a component cannot take a group's name either");

    check(document.renameGroup(second, "Frame"), "a group can be renamed");
    check(document.renameComponent(component, "frame"), "a component can be renamed");
    check(document.componentName(component) == "frame 2",
          "a component rename cannot take a group's name");
    check(document.groups()[1].name == "Frame", "the group keeps its name");
}

/// Copy takes the selected faces into an internal clipboard and paste adds them
/// back as one undo step. The clipboard holds positions, not indices, so it
/// survives edits between the copy and the paste.
void copyAndPasteGeometry()
{
    wb::Document document;
    document.addEdge({0.0, 0.0, 0.0}, {1.0, 0.0, 0.0});
    document.addEdge({1.0, 0.0, 0.0}, {1.0, 1.0, 0.0});
    document.addEdge({1.0, 1.0, 0.0}, {0.0, 1.0, 0.0});
    document.addEdge({0.0, 1.0, 0.0}, {0.0, 0.0, 0.0});
    check(document.mesh().faceCount() == 1, "four lines make a square");

    document.selection().faces = {0};
    const double before = area(document);
    check(document.copySelectionToClipboard() == 1, "copy takes the selected face");
    check(!document.clipboardEmpty(), "the clipboard is not empty after a copy");

    // An edit between the copy and the paste must not invalidate the clipboard.
    document.addPoint(wb::Vec3(5.0, 5.0, 0.0));

    check(!document.pasteClipboard(wb::Vec3(0.0)), "a paste in place is refused");
    check(document.pasteClipboard(wb::Vec3(2.0, 0.0, 0.0)), "the copy is pasted beside it");
    check(document.mesh().faceCount() == 2, "the paste adds a face");
    check(document.selection().faces.size() == 1, "the pasted face is selected");
    check(near(area(document), before * 2.0, 1e-9), "the copy has the same area");
    checkValid(document, "after a paste");

    wb::Vec3 low(0.0), high(0.0);
    check(document.clipboardBounds(low, high), "the clipboard reports its bounds");
    check(near(high.x - low.x, 1.0), "the bounds are the copied face's");

    check(document.undo(), "the paste can be undone");
    check(document.mesh().faceCount() == 1, "undo removes the pasted face");
    check(document.redo(), "the paste can be redone");
    check(document.mesh().faceCount() == 2, "redo brings the face back");

    document.selection().clear();
    check(document.copySelectionToClipboard() == 0, "copying nothing empties the clipboard");
    check(!document.pasteClipboard(wb::Vec3(1.0, 0.0, 0.0)), "an empty clipboard pastes nothing");
}

/// A 40 x 40 x 1000 mm board with a 40 x 40 mm square split off one side and
/// pushed out by 40 mm with Ctrl: a volume standing on the board, built on its
/// own rim. A through dado on any of the new volume's side faces has to cut
/// inside that volume instead of running into the rim, which used to make the
/// footprint fail to split and the tool report that the faces could not be
/// joined. The same joint without Ctrl is covered by
/// jointCutsADadoOnAnLShapedBoard.
void jointCutsADadoOnACtrlExtrudedFoot()
{
    const auto build = [](wb::Document& document) {
        check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.04, 0.0, 0.0),
                                wb::Vec3(0.04, 0.04, 0.0), wb::Vec3(0.0, 0.04, 0.0)}),
              "the Ctrl foot's board base is drawn");
        check(document.extrudeFace(0, 1.0) >= 0, "the 1 m board is built");
        check(document.addEdge({0.0, 0.0, 0.04}, {0.04, 0.0, 0.04}),
              "the front face is split into a 40 x 40 square");
        int lower = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            const wb::Vec3 n = document.mesh().faceNormal(face);
            if (n.y < -0.99 && document.mesh().faceCenter(face).z < 0.04) lower = face;
        }
        check(lower >= 0, "the 40 x 40 square is found");
        check(document.extrudeFace(lower, 0.04, true) >= 0,
              "Ctrl stands the 40 x 40 x 40 foot on the board");
    };

    wb::Document reference;
    build(reference);
    checkValid(reference, "after the Ctrl-extruded L");
    check(reference.mesh().faceCount() == 12,
          "the detached foot brings the board to twelve faces, got " +
              std::to_string(reference.mesh().faceCount()));

    // The foot's four side faces. Its outer cap already worked; these are the
    // faces a joint on the new section lands on.
    int examined = 0;
    for (int candidate = 0; candidate < reference.mesh().faceCount(); ++candidate) {
        const wb::Vec3 normal = reference.mesh().faceNormal(candidate);
        const wb::Vec3 centre = reference.mesh().faceCenter(candidate);
        if (centre.y > -0.005) continue;  // the board, and the foot's base rim
        if (std::abs(normal.y) > 0.01) continue;  // the outer cap
        ++examined;

        wb::Document document;
        build(document);
        int face = -1;
        for (int f = 0; f < document.mesh().faceCount(); ++f) {
            if (glm::distance(document.mesh().faceCenter(f), centre) < 1e-9 &&
                glm::distance(document.mesh().faceNormal(f), normal) < 1e-9)
                face = f;
        }
        check(face >= 0, "the foot's side face is found after a rebuild");

        Camera camera = testCamera();
        camera.setTarget(centre);
        camera.setDistance(0.3);
        // Look at the face from its own side, so picking is not edge-on.
        const double yaw = std::atan2(normal.y, normal.x);
        const double pitch =
            std::clamp(std::asin(std::clamp(normal.z, -1.0, 1.0)), -1.45, 1.45);
        camera.orbit((-0.7853981633974483 - yaw) /
                         camera.orbitDegreesPerPixel() * Camera::kDegreesPerRadian,
                     (pitch - 0.5235987755982988) /
                         camera.orbitDegreesPerPixel() * Camera::kDegreesPerRadian);

        const wb::InferQuery query = queryAt(camera, document, centre, 10.0);
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Dado);
        joint.hover(query);
        check(joint.hasFace() && joint.face() == face, "the foot's side face is picked");
        check(joint.previewLines().size() == 8, "the dado previews on the foot");

        const double before = volume(document);
        const bool cut = joint.click(query);
        check(cut, "the dado cuts the Ctrl-extruded foot");
        checkValid(document, "after a dado on the Ctrl-extruded foot");
        if (cut) {
            check(near(before - volume(document), 0.04 * 0.012 * 0.008, 1e-9),
                  "the dado removes 40 x 12 x 8 mm, got " +
                      std::to_string(before - volume(document)));
        }
    }
    check(examined == 4, "all four side faces of the foot were cut");
}

/// The rest of the joint presets on a Ctrl-extruded volume. A rabbet and a half
/// lap span the whole reference edge, a dado hovered near the unwelded rim is
/// clamped against it, and a second Ctrl volume stacks on the first. Each cut
/// has to open out at that rim and still leave a valid mesh. A joint that
/// covers the whole face has no wall left to stand on and is refused.
void jointsOnACtrlExtrudedFootOpenAtTheRim()
{
    const auto build = [](wb::Document& document) {
        check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.04, 0.0, 0.0),
                                wb::Vec3(0.04, 0.04, 0.0), wb::Vec3(0.0, 0.04, 0.0)}),
              "the open-foot board base is drawn");
        check(document.extrudeFace(0, 1.0) >= 0, "the open-foot board is built");
        check(document.addEdge({0.0, 0.0, 0.04}, {0.04, 0.0, 0.04}),
              "the open foot's square is split off");
        int lower = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).y < -0.99 &&
                document.mesh().faceCenter(face).z < 0.04)
                lower = face;
        }
        check(lower >= 0, "the open foot's square is found");
        check(document.extrudeFace(lower, 0.04, true) >= 0,
              "Ctrl stands the open foot on the board");
    };
    const auto buildDouble = [&build](wb::Document& document) {
        build(document);
        int cap = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).y < -0.99 &&
                document.mesh().faceCenter(face).y < -0.03)
                cap = face;
        }
        check(cap >= 0, "the first foot's outer cap is found");
        check(document.extrudeFace(cap, 0.04, true) >= 0,
              "Ctrl stacks a second volume on the first");
    };
    const auto faceMatching = [](const wb::Document& document, const wb::Vec3& centre,
                                 const wb::Vec3& normal) {
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (glm::distance(document.mesh().faceCenter(face), centre) < 1e-9 &&
                glm::distance(document.mesh().faceNormal(face), normal) < 1e-9)
                return face;
        }
        return -1;
    };
    const auto cameraFor = [](const wb::Vec3& centre, const wb::Vec3& normal) {
        Camera camera = testCamera();
        camera.setTarget(centre);
        camera.setDistance(0.3);
        const double yaw = std::atan2(normal.y, normal.x);
        const double pitch =
            std::clamp(std::asin(std::clamp(normal.z, -1.0, 1.0)), -1.45, 1.45);
        camera.orbit((-0.7853981633974483 - yaw) / camera.orbitDegreesPerPixel() *
                         Camera::kDegreesPerRadian,
                     (pitch - 0.5235987755982988) / camera.orbitDegreesPerPixel() *
                         Camera::kDegreesPerRadian);
        return camera;
    };
    const auto attempt = [&](const std::string& what, bool stacked, const wb::Vec3& centre,
                             const wb::Vec3& normal, const wb::Vec3& cursor,
                             wb::JointPreset preset, double width, double depth,
                             bool expectCut, double removed) {
        wb::Document document;
        if (stacked) buildDouble(document); else build(document);
        const int face = faceMatching(document, centre, normal);
        check(face >= 0, what + ": the face is found");
        const Camera camera = cameraFor(centre, normal);
        wb::JointTool joint(document);
        joint.setPreset(preset);
        if (width > 0.0) joint.previewDimensions(width, depth);
        const wb::InferQuery query = queryAt(camera, document, cursor, 10.0);
        joint.hover(query);
        check(joint.hasFace() && joint.face() == face, what + ": the face is picked");
        check(joint.previewLines().size() == 8, what + ": the footprint previews");

        const double before = volume(document);
        const bool cut = joint.click(query);
        check(cut == expectCut,
              what + (expectCut ? ": the joint is cut" : ": the joint is refused"));
        std::string error;
        check(document.mesh().validate(&error), what + ": the mesh stays valid: " + error);
        if (!expectCut) {
            check(near(volume(document), before, 1e-12), what + ": the model is unchanged");
        } else if (removed >= 0.0) {
            // A volume standing on another face keeps its base open, so its
            // signed volume is not the volume it encloses; the stacked cases
            // check the cut and the mesh instead.
            check(near(before - volume(document), removed, 1e-9),
                  what + ": removes the expected volume, got " +
                      std::to_string(before - volume(document)));
        }
    };

    wb::Document single;
    build(single);
    wb::Vec3 centre(0.0);
    wb::Vec3 normal(0.0);
    bool haveWall = false;
    for (int face = 0; face < single.mesh().faceCount() && !haveWall; ++face) {
        const wb::Vec3 c = single.mesh().faceCenter(face);
        const wb::Vec3 n = single.mesh().faceNormal(face);
        if (c.y < -0.005 && std::abs(n.y) < 0.01) {
            centre = c;
            normal = n;
            haveWall = true;
        }
    }
    check(haveWall, "a wall of the Ctrl foot is found");

    attempt("Rabbet on a detached wall", false, centre, normal, centre,
            wb::JointPreset::Rabbet, -1.0, -1.0, true, 0.04 * 0.012 * 0.012);
    attempt("Half lap on a detached wall", false, centre, normal, centre,
            wb::JointPreset::HalfLap, -1.0, -1.0, true, 0.04 * 0.020 * 0.025);

    wb::Vec3 nearRim = centre;
    nearRim.y = -0.002;
    attempt("Dado hovered near the detached rim", false, centre, normal, nearRim,
            wb::JointPreset::Dado, -1.0, -1.0, true, 0.04 * 0.012 * 0.008);

    attempt("Full-width dado on a detached wall", false, centre, normal, centre,
            wb::JointPreset::Dado, 0.04, 0.008, false, 0.0);
    attempt("Full-width rabbet on a detached wall", false, centre, normal, centre,
            wb::JointPreset::Rabbet, 0.04, 0.012, false, 0.0);

    wb::Document twice;
    buildDouble(twice);
    wb::Vec3 upperCentre(0.0);
    wb::Vec3 upperNormal(0.0);
    bool haveUpperWall = false;
    for (int face = 0; face < twice.mesh().faceCount() && !haveUpperWall; ++face) {
        const wb::Vec3 c = twice.mesh().faceCenter(face);
        const wb::Vec3 n = twice.mesh().faceNormal(face);
        if (c.y < -0.045 && std::abs(n.y) < 0.01) {
            upperCentre = c;
            upperNormal = n;
            haveUpperWall = true;
        }
    }
    check(haveUpperWall, "a wall of the stacked volume is found");
    attempt("Dado on the stacked volume", true, upperCentre, upperNormal, upperCentre,
            wb::JointPreset::Dado, -1.0, -1.0, true, -1.0);

    wb::Vec3 upperNearRim = upperCentre;
    upperNearRim.y = -0.042;
    attempt("Dado near the stacked volume's rim", true, upperCentre, upperNormal,
            upperNearRim, wb::JointPreset::Dado, -1.0, -1.0, true, -1.0);
}

/// A per-face grain override wins over the group's axis only on its own face,
/// is one undo step, and is copied with the face when the selection is copied.
void faceGrainOverrideWinsOverCollectionGrain()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                            wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the board face is drawn");
    check(document.extrudeFace(0, 1.0) >= 0, "the board is built");
    const int board = document.createGroup({0, 1, 2, 3, 4, 5}, "Board");
    check(board >= 0 && document.setGroupGrain(board, wb::Vec3(0.0, 1.0, 0.0)),
          "the board's grain runs along Y");
    document.clearHistory();

    check(document.setFaceGrain(0, wb::Vec3(2.0, 0.0, 0.0)),
          "face 0 takes an X override");
    check(!document.setFaceGrain(0, wb::Vec3(2.0, 0.0, 0.0)),
          "the same face override is refused");
    check(document.faceGrainOverride(0).x > 0.99 &&
              glm::length(document.faceGrainOverride(1)) < 1e-9,
          "only face 0 carries the override");
    check(document.grainForFace(0).y > 0.99,
          "the group's own direction stays available for readback");
    std::vector<wb::Vec3> axes = document.faceGrainAxes();
    check(axes.size() == 6 && axes[0].x > 0.99 && axes[1].y > 0.99,
          "the override reaches face 0 while face 1 keeps the group axis");

    check(document.undo() && glm::length(document.faceGrainOverride(0)) < 1e-9,
          "undo clears the face override");
    check(document.redo() && document.faceGrainOverride(0).x > 0.99,
          "redo puts the face override back");

    check(document.copyFaces({0}, wb::Vec3(3.0, 0.0, 0.0)),
          "the overridden face is copied");
    const int copiedFace = document.selection().faces.empty() ? -1 : document.selection().faces.front();
    check(copiedFace >= 0 && document.faceGrainOverride(copiedFace).x > 0.99,
          "the copied face keeps its grain override");
    check(document.undo() && document.faceGrainOverride(0).x > 0.99,
          "undoing the copy leaves the original override");

    check(document.setFaceGrains({0, 1}, wb::Vec3(0.0, 0.0, 1.0)),
          "two faces take a Z override as one step");
    axes = document.faceGrainAxes();
    check(axes[0].z > 0.99 && axes[1].z > 0.99 && axes[2].y > 0.99,
          "the two overridden faces follow Z and the rest follow the group");
    check(document.setFaceGrain(0, wb::Vec3(0.0)),
          "clearing one override is accepted");
    axes = document.faceGrainAxes();
    check(axes[0].y > 0.99 && axes[1].z > 0.99,
          "the cleared face returns to the group's direction");
    check(document.undo() && document.faceGrainOverride(0).z > 0.99,
          "undoing the clear restores the face's override");
}

/// Linear arrays repeat a placed copy at even spacing, as one undo step, for
/// both loose faces and linked placements.
void arraysRepeatFacesAndPlacements()
{
    wb::Document document;
    document.addFace({{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}});
    check(document.setFaceColors({0}, wb::Vec3(1.0, 0.0, 0.0)),
          "the array source face takes a colour");
    document.clearHistory();

    check(document.copyFaces({0}, wb::Vec3(1.0, 0.0, 0.0)), "the first face copy is placed");
    const int firstCopy = document.selection().faces.empty() ? -1 : document.selection().faces.front();
    check(firstCopy >= 0 && document.mesh().faceCount() == 2,
          "the face copy exists before arraying");
    check(!document.arrayFaces({}, wb::Vec3(1.0, 0.0, 0.0), 3),
          "arraying no face is refused");
    check(!document.arrayFaces({firstCopy}, wb::Vec3(0.0), 3),
          "arraying in place is refused");
    check(!document.arrayFaces({firstCopy}, wb::Vec3(1.0, 0.0, 0.0), 1),
          "an array needs at least two copies in total");
    check(document.arrayFaces({firstCopy}, wb::Vec3(1.0, 0.0, 0.0), 4),
          "four face copies are arrayed from the first copy");
    check(document.mesh().faceCount() == 5, "the array adds three more faces, got " +
              std::to_string(document.mesh().faceCount()));
    check(document.selection().faces.size() == 4, "the whole array becomes the selection");
    bool coloursKept = true;
    for (int face : document.selection().faces) {
        if (face < 0 || face >= document.mesh().faceCount() ||
            !document.mesh().hasFaceColor(face)) {
            coloursKept = false;
            continue;
        }
        const wb::Vec3 colour = document.mesh().faceColor(face);
        if (!near(colour.x, 1.0) || !near(colour.y, 0.0)) coloursKept = false;
    }
    check(coloursKept, "every array copy keeps the source colour");
    check(document.undo() && document.mesh().faceCount() == 2,
          "the face array is one undo step");
    check(document.redo() && document.mesh().faceCount() == 5,
          "redo restores the face array");
    checkValid(document, "after a face array");

    wb::Document placed;
    placed.addFace({{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}});
    const int component = placed.createComponent({0}, "Post");
    const int first = placed.addComponentInstance(component, wb::Vec3(3.0, 0.0, 0.0));
    check(placed.renameComponentInstance(first, "Post 1"), "the placement array source is named");
    placed.clearHistory();
    check(placed.copyComponentInstances({first}, wb::Vec3(0.0, 1.0, 0.0)),
          "the first placement copy is placed");
    const int copied = placed.selection().instances.empty() ? -1
                                                             : placed.selection().instances.front();
    check(copied >= 0 && placed.componentInstances().size() == 2,
          "the placement copy exists before arraying");
    check(!placed.arrayComponentInstances({}, wb::Vec3(0.0, 2.0, 0.0), 3),
          "arraying no placement is refused");
    check(!placed.arrayComponentInstances({copied}, wb::Vec3(0.0), 3),
          "arraying placements in place is refused");
    check(!placed.arrayComponentInstances({copied}, wb::Vec3(0.0, 2.0, 0.0), 1),
          "a placement array needs at least two copies");
    check(placed.arrayComponentInstances({copied}, wb::Vec3(0.0, 2.0, 0.0), 3),
          "three placement copies are arrayed from the first copy");
    check(placed.componentInstances().size() == 4,
          "the array adds two placement copies, got " +
              std::to_string(placed.componentInstances().size()));
    check(placed.selection().instances.size() == 3,
          "the placement array becomes the selection");
    std::vector<double> ys;
    bool namesKept = true;
    for (int id : placed.selection().instances) {
        const wb::ComponentInstance* instance = placed.componentInstance(id);
        if (!instance || instance->componentId != component || instance->name != "Post 1")
            namesKept = false;
        if (instance) ys.push_back(instance->transform.matrix[7]);
    }
    std::sort(ys.begin(), ys.end());
    check(namesKept, "every arrayed placement shares the definition and keeps its name");
    check(ys.size() == 3 && near(ys[0], 1.0) && near(ys[1], 3.0) && near(ys[2], 5.0),
          "the placement array is evenly spaced along the copy delta");
    check(placed.mesh().faceCount() == 1 && placed.components().size() == 1,
          "arraying placements leaves the definition and mesh untouched");
    check(placed.undo() && placed.componentInstances().size() == 2,
          "the placement array is one undo step");
    check(placed.redo() && placed.componentInstances().size() == 4,
          "redo restores the placement array");

    // Move-tool flow: Alt-copy places the first copy, then *N repeats it.
    wb::Document moving;
    moving.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    const Camera camera = testCamera();
    wb::MoveTool tool(moving);
    tool.activate();
    tool.setSelection({0}, {}, {});
    check(!tool.click(queryAt(camera, moving, wb::Vec3(1.0, 1.0, 0.0))),
          "the face copy's first click sets its base");
    tool.setCopyModifier(true);
    check(tool.copying(), "Alt turns the face move into a copy");
    check(tool.click(queryAt(camera, moving, wb::Vec3(3.0, 1.0, 0.0))),
          "the second click places the first face copy");
    check(tool.canArray(), "a completed copy arms the array gesture");
    check(std::string(tool.prompt(wb::Unit::Meter).text).find("*N") != std::string::npos,
          "the prompt offers *N after a copy");
    check(tool.previewArray(4), "typing *N previews the array copies");
    check(!tool.previewLines().empty(), "the array preview has outline lines");
    tool.clearArrayPreview();
    check(tool.previewLines().empty(), "clearing the text clears the array preview");
    const int firstFaceCopy = moving.selection().faces.empty()
                                  ? -1
                                  : moving.selection().faces.front();
    check(firstFaceCopy >= 0, "the copied face is selected");
    if (firstFaceCopy >= 0) {
        const wb::Vec3 step =
            moving.mesh().faceCenter(firstFaceCopy) - moving.mesh().faceCenter(0);
        check(tool.applyArray(4), "the Move tool arrays the last copy");
        check(moving.mesh().faceCount() == 5, "the tool array totals five faces including source");
        check(!tool.canArray(), "the array gesture is consumed");
        std::vector<double> xs;
        for (int face : moving.selection().faces)
            xs.push_back(moving.mesh().faceCenter(face).x);
        std::sort(xs.begin(), xs.end());
        check(xs.size() == 4 && near(xs.front(), 1.0 + step.x, 1e-5) &&
                  near(xs.back(), 1.0 + 4.0 * step.x, 1e-5),
              "the tool array spaces the copies at the copy delta");
        check(!tool.applyArray(3), "a second array without a new copy is refused");
        check(!tool.applyArray(1), "an array count below two is refused");
    }
    check(moving.undo() && moving.mesh().faceCount() == 2,
          "undoing the array leaves the first copy");
    check(moving.undo() && moving.mesh().faceCount() == 1,
          "undoing again removes the first copy");
    check(moving.redo() && moving.redo() && moving.mesh().faceCount() == 5,
          "redo restores the copy and its array");
    checkValid(moving, "after a Move-tool array");
}

/// Copy and array for edges, drawn lines and vertices: an edge or loose line
/// copies as a loose segment, a vertex copies as a point marker, and both
/// repeat linearly or around a pivot.
void copyingEdgesAndVerticesRepeatsThem()
{
    const double pi = 3.14159265358979323846;

    wb::Document document;
    document.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    document.addPoint({5.0, 0.0, 0.0});
    document.clearHistory();

    const std::vector<wb::Segment> oneLine{
        wb::Segment{wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0)}};
    check(document.copySegments(oneLine, wb::Vec3(0.0, 3.0, 0.0)),
          "a segment copy is placed");
    check(document.looseEdges().size() == 1 && document.selection().segments.size() == 1,
          "the segment copy is selected");
    const int firstSegment = document.selection().segments.empty()
                                 ? -1
                                 : document.selection().segments.front();
    check(!document.arraySegments({}, wb::Vec3(1.0, 0.0, 0.0), 3),
          "arraying no segment is refused");
    check(!document.arraySegments({firstSegment}, wb::Vec3(1.0, 0.0, 0.0), 1),
          "a segment array needs at least two copies");
    check(document.arraySegments({firstSegment}, wb::Vec3(1.0, 0.0, 0.0), 3),
          "the segment copy is arrayed");
    check(document.looseEdges().size() == 3 && document.selection().segments.size() == 3,
          "three segments including the copy are selected");
    check(document.undo() && document.looseEdges().size() == 1,
          "the segment array is one undo step");
    check(document.undo() && document.looseEdges().empty(),
          "undoing the copy removes the first segment copy");

    const std::vector<wb::Vec3> twoVertices{wb::Vec3(0.0, 0.0, 0.0),
                                            wb::Vec3(2.0, 0.0, 0.0)};
    check(document.copyPoints(twoVertices, wb::Vec3(0.0, 1.0, 0.0)),
          "two vertex copies become point markers");
    check(document.points().size() == 3 && document.selection().points.size() == 2,
          "the copied points are selected");
    check(document.arrayPoints(document.selection().points, wb::Vec3(0.0, 0.0, 1.0), 3),
          "the copied points are arrayed");
    check(document.points().size() == 7 && document.selection().points.size() == 6,
          "the point array adds two rows");
    check(document.undo() && document.points().size() == 3,
          "the point array is one undo step");
    check(document.undo() && document.points().size() == 1,
          "undoing the point copy leaves the original marker");

    check(document.copySegmentsRotated(oneLine, wb::Vec3(0.0), wb::Vec3(0.0, 0.0, 1.0),
                                       pi / 2.0),
          "a rotated segment copy is placed");
    check(document.looseEdges().size() == 1 && near(document.looseEdges()[0].a.y, 0.0, 1e-6) &&
              near(document.looseEdges()[0].b.x, 0.0, 1e-6) &&
              near(document.looseEdges()[0].b.y, 1.0, 1e-6),
          "the rotated segment copy sits a quarter turn around the pivot");
    const int rotatedSegment = document.selection().segments.empty()
                                   ? -1
                                   : document.selection().segments.front();
    check(document.arraySegmentsRotated({rotatedSegment}, wb::Vec3(0.0), wb::Vec3(0.0, 0.0, 1.0),
                                        pi / 2.0, 3),
          "the rotated segment copy is polar arrayed");
    check(document.looseEdges().size() == 3, "the polar segment array adds two segments");
    check(document.undo() && document.looseEdges().size() == 1,
          "the polar segment array is one undo step");

    // Move-tool flow: Alt-copy an edge, then *N repeats the line.
    wb::Document edgeDoc;
    edgeDoc.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    int edgeIndex = -1;
    for (int h = 0; h < edgeDoc.mesh().halfEdgeCount(); ++h) {
        const wb::HalfEdge& he = edgeDoc.mesh().halfEdges()[h];
        if (he.next < 0) continue;
        const wb::Vec3 a = edgeDoc.mesh().vertices()[he.origin].position;
        const wb::Vec3 b =
            edgeDoc.mesh().vertices()[edgeDoc.mesh().halfEdges()[he.next].origin].position;
        if (near(a.y, 0.0) && near(b.y, 0.0)) {
            edgeIndex = h;
            break;
        }
    }
    check(edgeIndex >= 0, "a boundary edge exists for the copy test");
    const Camera camera = testCamera();
    wb::MoveTool move(edgeDoc);
    move.activate();
    move.setSelection({}, {edgeIndex}, {});
    check(!move.click(queryAt(camera, edgeDoc, wb::Vec3(1.0, 0.0, 0.0))),
          "the edge copy's first click sets its base");
    move.setCopyModifier(true);
    check(move.copying(), "Alt turns an edge move into a copy");
    check(move.click(queryAt(camera, edgeDoc, wb::Vec3(1.0, 3.0, 0.0))),
          "the second click places the edge copy");
    check(edgeDoc.looseEdges().size() == 1, "the copied edge is a loose line");
    check(move.canArray(), "an edge copy arms the array gesture");
    check(move.previewArray(3) && !move.previewLines().empty(),
          "typing *N previews the edge array");
    move.clearArrayPreview();
    check(move.applyArray(3), "the Move tool arrays the copied edge");
    check(edgeDoc.looseEdges().size() == 3, "the edge array adds two more lines");
    check(edgeDoc.undo() && edgeDoc.looseEdges().size() == 1,
          "the edge array is one undo step");
    check(edgeDoc.undo() && edgeDoc.looseEdges().empty(),
          "undoing the copy removes the line");

    // Rotate-tool flow: Alt-copy a loose line, then *N repeats it around the pivot.
    wb::Document rotateDoc;
    check(rotateDoc.addEdge({3.0, 0.0, 0.0}, {4.0, 0.0, 0.0}), "a loose line is drawn");
    const int looseSegment = rotateDoc.looseEdges().empty() ? -1 : 0;
    wb::RotateTool rotate(rotateDoc);
    rotate.activate();
    rotate.setSelection({}, {}, {}, {looseSegment});
    check(!rotate.click(queryAt(camera, rotateDoc, wb::Vec3(0.0, 0.0, 0.0))),
          "the rotate pivot click only sets the pivot");
    rotate.setCopyModifier(true);
    check(rotate.copying(), "Alt turns a line rotation into a copy");
    check(rotate.applyAngle(pi / 2.0), "the copied line rotates a quarter turn");
    check(rotateDoc.looseEdges().size() == 2,
          "the source line stays and a rotated copy is added");
    const wb::Segment& turnedCopy = rotateDoc.looseEdges()[1];
    check(near(turnedCopy.a.x, 0.0, 1e-6) && near(turnedCopy.a.y, 3.0, 1e-6) &&
              near(turnedCopy.b.x, 0.0, 1e-6) && near(turnedCopy.b.y, 4.0, 1e-6),
          "the rotated line copy sits a quarter turn around the pivot");
    check(rotate.canArray(), "a completed rotated line copy arms the array gesture");
    check(rotate.previewArray(3) && !rotate.previewLines().empty(),
          "typing *N previews the polar line array");
    rotate.clearArrayPreview();
    check(rotate.applyArray(3), "the Rotate tool arrays the copied line");
    check(rotateDoc.looseEdges().size() == 4, "the polar line array adds two more lines");
    check(rotateDoc.selection().segments.size() == 3,
          "the polar line array copies become the selection");
    check(rotateDoc.undo() && rotateDoc.looseEdges().size() == 2,
          "the polar line array is one undo step");
    check(rotateDoc.undo() && rotateDoc.looseEdges().size() == 1,
          "undoing the rotated copy leaves the source line");

    // A box selection holds a face and its boundary edges together. Alt-copying
    // that selection copies the face; the edges come with it and must not also
    // be left behind as loose lines over the copy.
    wb::Document boxed;
    boxed.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    std::vector<int> boxEdges;
    for (int h = 0; h < boxed.mesh().halfEdgeCount(); ++h) {
        const wb::HalfEdge& he = boxed.mesh().halfEdges()[h];
        if (he.twin >= 0 && he.twin < h) continue;
        boxEdges.push_back(h);
    }
    check(boxEdges.size() == 4, "the face has four boundary edges");
    wb::MoveTool boxCopy(boxed);
    boxCopy.activate();
    // A box selection also holds the face's vertices; they come with the
    // face and must not become point markers (the dots on every edge).
    boxCopy.setSelection({0}, boxEdges, {0, 1, 2, 3}, {}, {});
    check(!boxCopy.click(queryAt(camera, boxed, wb::Vec3(1.0, 1.0, 0.0))),
          "the boxed copy's first click sets its base");
    boxCopy.setCopyModifier(true);
    check(boxCopy.click(queryAt(camera, boxed, wb::Vec3(5.0, 1.0, 0.0))),
          "the boxed selection copies away from the source");
    check(boxed.mesh().faceCount() == 2, "the copied face is added");
    check(boxed.looseEdges().empty(),
          "copying a face with its edges leaves no stray loose lines");
    check(boxed.points().empty(),
          "copying a face with its vertices leaves no point markers");
    check(boxed.undo() && boxed.mesh().faceCount() == 1 && boxed.looseEdges().empty() &&
              boxed.points().empty(),
          "undoing the boxed copy removes the face in one step");

    // Copy and paste two faces that touch along an edge but hold their own
    // vertices (a seam between two parts). Welding them by position on paste
    // makes the shared edge non-manifold and the second face fails to add.
    {
        wb::Document seam;
        wb::Mesh& seamMesh = seam.mesh();
        const std::vector<int> left = {seamMesh.addVertex({0.0, 0.0, 0.0}),
                                       seamMesh.addVertex({1.0, 0.0, 0.0}),
                                       seamMesh.addVertex({1.0, 1.0, 0.0}),
                                       seamMesh.addVertex({0.0, 1.0, 0.0})};
        const std::vector<int> right = {seamMesh.addVertex({1.0, 0.0, 0.0}),
                                        seamMesh.addVertex({1.0, 1.0, 0.0}),
                                        seamMesh.addVertex({2.0, 1.0, 0.0}),
                                        seamMesh.addVertex({2.0, 0.0, 0.0})};
        check(seamMesh.addFace(left, {}) >= 0 && seamMesh.addFace(right, {}) >= 0,
              "the two touching faces are built with separate vertices");
        seam.selection().faces = {0, 1};
        check(seam.copySelectionToClipboard() == 2, "both seam faces are copied");
        check(seam.pasteClipboard(wb::Vec3(0.0, 3.0, 0.0)),
              "faces that touch along a seam paste");
        check(seam.mesh().faceCount() == 4, "the pasted seam faces are added, got " +
                                               std::to_string(seam.mesh().faceCount()));
    }

    // The same boxed selection under Rotate: a rotated face copy brings its own
    // edges and leaves no loose lines behind either.
    wb::Document rotatedBox;
    rotatedBox.addFace({{0, 0, 0}, {2, 0, 0}, {2, 2, 0}, {0, 2, 0}});
    std::vector<int> rotatedBoxEdges;
    for (int h = 0; h < rotatedBox.mesh().halfEdgeCount(); ++h) {
        const wb::HalfEdge& he = rotatedBox.mesh().halfEdges()[h];
        if (he.twin >= 0 && he.twin < h) continue;
        rotatedBoxEdges.push_back(h);
    }
    wb::RotateTool boxRotate(rotatedBox);
    boxRotate.activate();
    boxRotate.setSelection({0}, rotatedBoxEdges, {}, {}, {});
    check(!boxRotate.click(queryAt(camera, rotatedBox, wb::Vec3(-5.0, 0.0, 0.0))),
          "the boxed rotate pivot click only sets the pivot");
    boxRotate.setCopyModifier(true);
    check(boxRotate.applyAngle(pi / 2.0), "the boxed selection copies at a quarter turn");
    check(rotatedBox.mesh().faceCount() == 2, "the rotated face copy is added");
    check(rotatedBox.looseEdges().empty(),
          "rotating a face with its edges leaves no stray loose lines");
    check(rotatedBox.undo() && rotatedBox.mesh().faceCount() == 1 &&
              rotatedBox.looseEdges().empty(),
          "undoing the rotated boxed copy removes the face in one step");
}

/// Polar arrays: Alt-rotating a copy around a pivot, then *N repeats it at
/// even angular spacing for faces and linked placements.
void rotatedArraysRepeatAroundPivot()
{
    const double pi = 3.14159265358979323846;

    wb::Document document;
    document.addFace({{1, 0, 0}, {2, 0, 0}, {2, 1, 0}, {1, 1, 0}});
    check(document.setFaceColors({0}, wb::Vec3(1.0, 0.0, 0.0)),
          "the rotated array source takes a colour");
    document.clearHistory();
    check(document.copyFacesRotated({0}, wb::Vec3(0.0), wb::Vec3(0.0, 0.0, 1.0), pi / 2.0),
          "the first rotated face copy is placed");
    const int firstCopy = document.selection().faces.empty() ? -1
                                                               : document.selection().faces.front();
    check(firstCopy >= 0 && document.mesh().faceCount() == 2,
          "the rotated face copy exists before arraying");
    check(!document.arrayFacesRotated({firstCopy}, wb::Vec3(0.0), wb::Vec3(0.0, 0.0, 1.0),
                                      pi / 2.0, 1),
          "a polar array needs at least two copies in total");
    check(document.arrayFacesRotated({firstCopy}, wb::Vec3(0.0), wb::Vec3(0.0, 0.0, 1.0),
                                     pi / 2.0, 3),
          "three rotated face copies are arrayed from the first copy");
    check(document.mesh().faceCount() == 4,
          "the polar array adds two more faces, got " +
              std::to_string(document.mesh().faceCount()));
    check(document.selection().faces.size() == 3,
          "the whole rotated array becomes the selection");
    bool coloursKept = true;
    for (int face : document.selection().faces) {
        if (face < 0 || face >= document.mesh().faceCount() ||
            !document.mesh().hasFaceColor(face)) {
            coloursKept = false;
            continue;
        }
        const wb::Vec3 centre = document.mesh().faceCenter(face);
        if (!near(centre.x * centre.x + centre.y * centre.y, 2.5, 1e-6)) coloursKept = false;
    }
    check(coloursKept, "rotated array copies keep their colour and radius");
    check(document.undo() && document.mesh().faceCount() == 2,
          "the polar face array is one undo step");
    check(document.redo() && document.mesh().faceCount() == 4,
          "redo restores the polar face array");
    checkValid(document, "after a polar face array");

    wb::Document placed;
    placed.addFace({{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}});
    const int component = placed.createComponent({0}, "Spoke");
    const int first = placed.addComponentInstance(component, wb::Vec3(2.0, 0.0, 0.0));
    check(placed.renameComponentInstance(first, "Spoke 1"),
          "the rotated placement source is named");
    placed.clearHistory();
    check(placed.copyComponentInstancesRotated({first}, wb::Vec3(0.0), wb::Vec3(0.0, 0.0, 1.0),
                                               pi / 2.0),
          "the first rotated placement copy is placed");
    const int copied = placed.selection().instances.empty()
                           ? -1
                           : placed.selection().instances.front();
    check(copied >= 0 && placed.componentInstances().size() == 2,
          "the rotated placement copy exists before arraying");
    if (copied >= 0) {
        const wb::ComponentInstance* copy = placed.componentInstance(copied);
        check(copy != nullptr && near(copy->transform.matrix[3], 0.0, 1e-6) &&
                  near(copy->transform.matrix[7], 2.0, 1e-6),
              "the rotated placement copy sits a quarter turn around the pivot");
    }
    check(placed.arrayComponentInstancesRotated({copied}, wb::Vec3(0.0), wb::Vec3(0.0, 0.0, 1.0),
                                                pi / 2.0, 3),
          "three rotated placement copies are arrayed");
    check(placed.componentInstances().size() == 4,
          "the polar placement array adds two copies, got " +
              std::to_string(placed.componentInstances().size()));
    check(placed.selection().instances.size() == 3,
          "the polar placement array becomes the selection");
    std::vector<std::pair<double, double>> positions;
    bool namesKept = true;
    for (int id : placed.selection().instances) {
        const wb::ComponentInstance* instance = placed.componentInstance(id);
        if (!instance || instance->componentId != component || instance->name != "Spoke 1")
            namesKept = false;
        if (instance) positions.emplace_back(instance->transform.matrix[3],
                                             instance->transform.matrix[7]);
    }
    std::sort(positions.begin(), positions.end());
    check(namesKept, "polar placement copies share the definition and keep their name");
    check(positions.size() == 3 && near(positions[0].first, -2.0, 1e-6) &&
              near(positions[0].second, 0.0, 1e-6) && near(positions[2].first, 0.0, 1e-6) &&
              near(positions[2].second, 2.0, 1e-6),
          "the polar placement array spaces copies around the pivot");
    check(placed.undo() && placed.componentInstances().size() == 2,
          "the polar placement array is one undo step");
    check(placed.redo() && placed.componentInstances().size() == 4,
          "redo restores the polar placement array");

    // Rotate-tool flow: Alt + quarter turn places the first copy, then *N.
    wb::Document rotated;
    rotated.addFace({{1, 0, 0}, {2, 0, 0}, {2, 1, 0}, {1, 1, 0}});
    const Camera camera = testCamera();
    wb::RotateTool rotate(rotated);
    rotate.activate();
    rotate.setSelection({0}, {}, {});
    check(!rotate.click(queryAt(camera, rotated, wb::Vec3(0.0, 0.0, 0.0))),
          "the rotate pivot click only sets the pivot");
    rotate.setCopyModifier(true);
    check(rotate.copying(), "Alt turns Rotate into a rotated copy");
    check(std::string(rotate.prompt(wb::Unit::Meter).text).find("Rotate copy") !=
              std::string::npos,
          "the rotate prompt names the copy verb");
    check(rotate.applyAngle(pi / 2.0), "the copied face rotates a quarter turn");
    check(rotated.mesh().faceCount() == 2,
          "the source face stays and a rotated copy is added");
    check(rotate.canArray(), "a completed rotated copy arms the array gesture");
    check(std::string(rotate.prompt(wb::Unit::Meter).text).find("*N") != std::string::npos,
          "the rotate prompt offers *N after a copy");
    check(rotate.previewArray(4), "typing *N previews the polar array");
    check(!rotate.previewLines().empty(), "the polar preview has outline lines");
    rotate.clearArrayPreview();
    check(rotate.previewLines().empty(), "clearing the text clears the polar preview");
    check(rotate.applyArray(4), "the Rotate tool arrays the last rotated copy");
    check(rotated.mesh().faceCount() == 5,
          "the polar tool array totals five faces including the source");
    check(rotated.selection().faces.size() == 4,
          "the polar array copies become the selection");
    check(!rotate.canArray(), "the polar array gesture is consumed");
    check(rotated.undo() && rotated.mesh().faceCount() == 2,
          "undoing the polar array leaves the first rotated copy");
    check(rotated.undo() && rotated.mesh().faceCount() == 1,
          "undoing again removes the first rotated copy");
    check(rotated.redo() && rotated.redo() && rotated.mesh().faceCount() == 5,
          "redo restores the rotated copy and its polar array");
    checkValid(rotated, "after a Rotate-tool polar array");
}

/// Making a placement unique turns one copy into its own component definition:
/// the new faces sit at the placed world position, the shared definition keeps
/// its other placements, and the whole change is one undo step.
void makingAPlacementUniqueLeavesTheOriginalAlone()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    const int definition = document.createComponent({0}, "Panel");
    const int copy = document.addComponentInstance(definition, wb::Vec3(2.0, 0.0, 0.0));
    check(definition > 0 && copy > 0, "a panel and a linked copy exist");
    const int facesBefore = document.mesh().faceCount();
    document.clearHistory();

    check(document.makeComponentInstanceUnique(copy), "a linked copy can be made unique");
    check(document.mesh().faceCount() == facesBefore + 1,
          "the unique copy gets its own face in the mesh");
    check(document.componentInstance(copy) == nullptr,
          "the old placement is gone, replaced by the unique definition");
    check(document.componentInstanceCount(definition) == 1,
          "the original definition keeps only its base placement");

    int uniqueId = -1;
    for (const wb::Component& component : document.components())
        if (component.name == "Panel copy") uniqueId = component.id;
    check(uniqueId > 0 && uniqueId != definition,
          "a new definition named after the original is created");
    // The unique faces sit at the placement's world position, not at the origin.
    bool atPlacement = false;
    for (int face : document.componentFaces(uniqueId)) {
        for (int vertex : document.mesh().faceLoop(face)) {
            const wb::Vec3 point = document.mesh().vertices()[vertex].position;
            if (near(point.x, 2.0) && near(point.y, 0.0)) atPlacement = true;
        }
    }
    check(atPlacement, "the unique definition's geometry is at the placement position");

    check(document.undo(), "making unique is one undo step");
    check(document.mesh().faceCount() == facesBefore &&
              document.componentInstance(copy) != nullptr &&
              document.componentInstanceCount(definition) == 2,
          "undo restores the shared placement and removes the cloned faces");
    check(document.redo() && document.componentInstance(copy) == nullptr,
          "redo makes the placement unique again");
}

/// The same Make Unique operation handles nested definitions and nested
/// placements: a selected assembly keeps its nested children at the same world
/// position, a nested placement clones into its parent's frame rather than the
/// world, and a face-less assembly keeps a placement so its transform survives.
void nestedAssembliesCanBeMadeUnique()
{
    // A top-level placement of a definition that has a nested child.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                          wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
        document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(5.0, 0.0, 0.0),
                          wb::Vec3(5.0, 1.0, 0.0), wb::Vec3(4.0, 1.0, 0.0)});
        const int leaf = document.createComponent({0}, "Leaf");
        const int body = document.createComponent({1}, "Body");
        check(leaf > 0 && body > 0, "the leaf and body definitions exist");
        check(document.addNestedComponentInstance(body, leaf,
                                                  wb::InstanceTransform::identity(), true) > 0,
              "the leaf is nested in the body");
        const int top = document.addComponentInstance(
            body, wb::InstanceTransform::translated(wb::Vec3(10.0, 0.0, 0.0)));
        check(top > 0, "the body has a top-level placement");
        const int trianglesBefore = wb::renderDocument(document).triangleCount();
        document.clearHistory();

        check(document.makeComponentInstanceUnique(top),
              "a placement with a nested child can be made unique");
        check(document.componentInstance(top) == nullptr,
              "the original top-level placement is replaced");
        int unique = -1;
        for (const wb::Component& component : document.components())
            if (component.name == "Body copy") unique = component.id;
        check(unique > 0 && document.componentFaces(unique).size() == 1,
              "the new body definition owns a cloned face");
        bool clonedAtWorld = false;
        for (int face : document.componentFaces(unique)) {
            for (int vertex : document.mesh().faceLoop(face)) {
                const wb::Vec3 point = document.mesh().vertices()[vertex].position;
                if (near(point.x, 14.0) || near(point.x, 15.0)) clonedAtWorld = true;
            }
        }
        check(clonedAtWorld, "the unique body face sits at the placed position");
        bool childKeptPlacement = false;
        for (const wb::ComponentInstance& instance : document.componentInstances()) {
            if (instance.parentId == unique && instance.componentId == leaf &&
                !instance.baseOccurrence && near(instance.transform.matrix[3], 10.0))
                childKeptPlacement = true;
        }
        check(childKeptPlacement,
              "the nested child was cloned under the unique body at the same offset");
        check(wb::renderDocument(document).triangleCount() == trianglesBefore,
              "making the assembly unique preserves the rendered triangle count");

        check(document.undo() && document.componentInstance(top) != nullptr,
              "undo restores the original assembly placement");
        check(document.componentName(unique).empty(),
              "undo removes the unique body definition");
        check(document.redo() && document.componentInstance(top) == nullptr,
              "redo makes the assembly unique again");
    }

    // A nested placement clones into the parent's coordinate frame.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                          wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
        document.addFace({wb::Vec3(6.0, 0.0, 0.0), wb::Vec3(7.0, 0.0, 0.0),
                          wb::Vec3(7.0, 1.0, 0.0), wb::Vec3(6.0, 1.0, 0.0)});
        const int child = document.createComponent({0}, "Child");
        const int parent = document.createComponent({1}, "Parent");
        const int nested = document.addNestedComponentInstance(
            parent, child, wb::InstanceTransform::translated(wb::Vec3(2.0, 0.0, 0.0)));
        const int top = document.addComponentInstance(
            parent, wb::InstanceTransform::translated(wb::Vec3(10.0, 0.0, 0.0)));
        check(child > 0 && parent > 0 && nested > 0 && top > 0,
              "the parent has a nested child and a top-level placement");
        const int trianglesBefore = wb::renderDocument(document).triangleCount();
        document.clearHistory();

        check(document.makeComponentInstanceUnique(nested),
              "a nested placement can be made unique");
        check(document.componentInstance(nested) == nullptr,
              "the original nested placement is replaced");
        int unique = -1;
        for (const wb::Component& component : document.components())
            if (component.name == "Child copy") unique = component.id;
        check(unique > 0, "the nested child gets its own definition");
        bool clonedInParentFrame = true;
        for (int face : document.componentFaces(unique)) {
            for (int vertex : document.mesh().faceLoop(face)) {
                const wb::Vec3 point = document.mesh().vertices()[vertex].position;
                if (point.x > 4.0) clonedInParentFrame = false;
            }
        }
        check(clonedInParentFrame,
              "the unique child's base geometry stays in the parent's frame, not world space");
        bool structuralPlacementFound = false;
        for (const wb::ComponentInstance& instance : document.componentInstances()) {
            if (instance.parentId == parent && instance.componentId == unique &&
                instance.baseOccurrence &&
                instance.transform == wb::InstanceTransform::identity())
                structuralPlacementFound = true;
        }
        check(structuralPlacementFound,
              "the unique child becomes the parent's structural base occurrence");
        check(wb::renderDocument(document).triangleCount() == trianglesBefore,
              "making a nested placement unique preserves the rendered triangle count");
        check(document.undo() && document.componentInstance(nested) != nullptr,
              "undo restores the nested placement");
    }

    // A face-less assembly needs a real placement to keep its transform.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                          wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
        const int leaf = document.createComponent({0}, "Panel");
        const int assembly = document.createEmptyComponent("Rack");
        check(document.addNestedComponentInstance(
                  assembly, leaf,
                  wb::InstanceTransform::translated(wb::Vec3(2.0, 0.0, 0.0))) > 0,
              "the rack has a nested panel");
        const int top = document.addComponentInstance(
            assembly, wb::InstanceTransform::translated(wb::Vec3(10.0, 0.0, 0.0)));
        check(top > 0, "the face-less rack has a top-level placement");
        const int trianglesBefore = wb::renderDocument(document).triangleCount();
        document.clearHistory();

        check(document.makeComponentInstanceUnique(top),
              "a face-less assembly placement can be made unique");
        check(document.componentInstance(top) == nullptr,
              "the old rack placement is gone");
        check(document.selection().instances.size() == 1 &&
                  document.componentInstance(document.selection().instances.front()) != nullptr,
              "a cloned child placement is selected");
        int unique = -1;
        for (const wb::Component& component : document.components())
            if (component.name == "Rack copy") unique = component.id;
        check(unique > 0 && document.componentFaces(unique).empty(),
              "the unique rack is a face-less definition");
        bool childPlaced = false;
        for (const wb::ComponentInstance& instance : document.componentInstances()) {
            if (instance.parentId == unique && instance.componentId == leaf &&
                near(instance.transform.matrix[3], 12.0))
                childPlaced = true;
        }
        check(childPlaced, "the unique rack's child keeps its world position in the new base frame");
        check(wb::renderDocument(document).triangleCount() == trianglesBefore,
              "making the face-less assembly unique preserves its rendered geometry");
        check(document.undo() && document.componentInstance(top) != nullptr,
              "undo restores the original rack placement");
    }
}

/// Hiding placements is one undo step, scenes capture the hidden set, and
/// restoring a hidden set from a scene is an undoable document change.
void hidingPlacementsIsUndoableAndScenesCaptureIt()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    const int definition = document.createComponent({0}, "Box");
    const int first = document.addComponentInstance(definition, wb::Vec3(2.0, 0.0, 0.0));
    const int second = document.addComponentInstance(definition, wb::Vec3(4.0, 0.0, 0.0));
    check(first > 0 && second > 0, "two linked copies exist for hiding");
    document.clearHistory();

    check(document.hideComponentInstances({first, second}), "placements can be hidden");
    check(document.isInstanceHidden(first) && document.isInstanceHidden(second),
          "both placements read as hidden");
    check(document.hiddenComponentInstances().size() == 2,
          "the hidden set holds both placements");

    CameraView view;
    const int scene = document.addScene("Hidden", view);
    check(scene > 0 && document.scene(scene)->hiddenInstances.size() == 2,
          "a new scene captures the hidden placements");

    check(document.unhideAll() && !document.isInstanceHidden(first),
          "Unhide All shows every placement");
    check(document.undo() && document.isInstanceHidden(first) &&
              document.isInstanceHidden(second),
          "undoing Unhide All brings the hidden set back");
    check(document.setHiddenInstances({second}) && !document.isInstanceHidden(first) &&
              document.isInstanceHidden(second),
          "setting a hidden set replaces the old one");
}

/// Scenes are named camera views stored in the document: adding, renaming and
/// removing are each one undo step, and defaults and duplicates get unique
/// labels.
void scenesAreSavedRenamedAndRemovedWithUndo()
{
    wb::Document document;
    CameraView view;
    view.target = wb::Vec3(1.0, 2.0, 3.0);
    view.distance = 7.5;
    view.yaw = 0.5;
    view.pitch = -0.25;
    view.orthoHeight = 3.0;
    view.orthographic = true;

    const int first = document.addScene(std::string(), view);
    const int second = document.addScene("Front", view);
    const int duplicate = document.addScene("front", view);
    check(first > 0 && second > 0 && duplicate > 0, "three scenes are added");
    check(document.scenes().size() == 3, "all three scenes are stored");
    check(document.scene(first) && document.scene(first)->name == "Scene 1",
          "an unnamed scene gets the next default label");
    check(document.scene(second) && document.scene(second)->name == "Front",
          "a named scene keeps its name");
    check(document.scene(duplicate) && document.scene(duplicate)->name == "front 2",
          "a duplicate scene name takes the next free suffix");
    check(document.scene(second) && document.scene(second)->view.orthographic &&
              near(document.scene(second)->view.distance, 7.5) &&
              near(document.scene(second)->view.target.z, 3.0),
          "the scene keeps its saved camera view");

    // Rename is one undo step; undoing brings the old name back.
    document.clearHistory();
    check(document.renameScene(second, "South"), "a scene can be renamed");
    check(document.scene(second)->name == "South", "the new name is stored");
    check(document.undo() && document.scene(second)->name == "Front",
          "undo restores the previous scene name");
    check(document.redo() && document.scene(second)->name == "South",
          "redo restores the renamed scene");

    // Remove is one undo step; the scene comes back with its id and view.
    document.clearHistory();
    check(document.removeScene(first), "a scene can be removed");
    check(document.scene(first) == nullptr && document.scenes().size() == 2,
          "the removed scene is gone");
    check(document.undo() && document.scenes().size() == 3,
          "undo brings the removed scene back");
    check(document.scene(first) && document.scene(first)->name == "Scene 1",
          "the restored scene keeps its id and name");

    CameraView broken = view;
    broken.distance = std::nan("1");
    check(document.addScene("Broken", broken) < 0, "a non-finite view is refused");
    check(document.scenes().size() == 3, "the refused scene is not stored");
}

/// Add Board: the stock presets, live preview, typed length and grouped undoable
/// solid all work without drawing a rectangle and pushing it first.
void boardToolPlacesQuickStock()
{
    wb::Document document;
    Camera camera = testCamera();
    wb::BoardTool board(document);
    board.activate();

    check(board.preset() == wb::BoardPreset::TwoByFour, "the board tool starts at 2x4");
    check(near(board.thickness(), 0.038) && near(board.width(), 0.089),
          "2x4 uses its dressed thickness and width");
    check(near(board.length(), 1.2), "the default board is 1.2 m long");
    check(board.previewLines().empty(), "nothing is previewed before a hover");

    const wb::InferQuery hover = queryAt(camera, document, wb::Vec3(1.0, 2.0, 0.0));
    board.hover(hover);
    check(board.hasPoint() && board.snap().valid, "hovering the ground gives a placement point");
    check(board.previewLines().size() == 24, "the preview draws the twelve box edges");
    double maxX = 0.0;
    for (const wb::Vec3& point : board.previewLines()) maxX = std::max(maxX, point.x);
    check(near(maxX, 1.0 + 1.2, 1e-6), "the preview extends the board along +X by its length");

    board.setPreset(wb::BoardPreset::OneByTwo);
    check(near(board.thickness(), 0.019) && near(board.width(), 0.038),
          "1x2 uses its dressed thickness and width");
    check(!board.previewLength(0.0), "a zero length is refused");
    check(board.previewLength(2.0), "a typed length previews the board");
    check(document.mesh().faceCount() == 0, "previewing adds no geometry");

    check(board.click(hover), "clicking places the board");
    check(document.mesh().faceCount() == 6, "a board is a closed six-face solid");
    check(document.groups().size() == 1, "a board is one grouped object");
    if (!document.groups().empty()) {
        check(document.groups().front().name == "Board 1x2", "the board is named by its stock size");
        check(document.groups().front().faceIds.size() == 6, "the whole board belongs to its group");
        if (document.mesh().faceCount() > 0)
            check(document.groupFacesForFace(0).size() == 6,
                  "clicking any board face selects the whole board");
    }
    double minY = 1e9;
    double maxY = -1e9;
    double topZ = 0.0;
    double farX = 0.0;
    double nearX = 1e9;
    for (const wb::Vertex& vertex : document.mesh().vertices()) {
        minY = std::min(minY, vertex.position.y);
        maxY = std::max(maxY, vertex.position.y);
        topZ = std::max(topZ, vertex.position.z);
        farX = std::max(farX, vertex.position.x);
        nearX = std::min(nearX, vertex.position.x);
    }
    check(near(nearX, 1.0, 1e-6) && near(farX, 3.0, 1e-6),
          "the board runs from the hovered end by the typed length");
    check(near(minY, 2.0 - 0.019, 1e-6) && near(maxY, 2.0 + 0.019, 1e-6),
          "the board is centered across the hovered point");
    check(near(topZ, 0.019, 1e-6), "the board sits on the ground at its dressed thickness");
    checkValid(document, "after adding a board");

    check(document.undo(), "adding a board is one undo step");
    check(document.mesh().faceCount() == 0 && document.groups().empty(),
          "undo removes the board and its group");
    check(document.redo(), "redo brings the board back");
    check(document.mesh().faceCount() == 6 && document.groups().size() == 1,
          "redo restores the grouped board");
    check(document.undo(), "the board can be undone again");

    board.setPreset(wb::BoardPreset::TwoByFour);
    const wb::InferQuery second = queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0));
    board.hover(second);
    check(board.previewLength(0.5), "a second typed length previews");
    check(board.applyLength(0.5), "Enter applies that length as a board");
    check(board.length() == 0.5 && !board.hasPoint(),
          "the tool stays armed with the new length after placing");
    check(document.mesh().faceCount() == 6, "the typed board is placed");
    if (!document.groups().empty())
        check(document.groups().front().name == "Board 2x4", "the second board has its own name");
    checkValid(document, "after adding a board with a typed length");

    check(wb::boardPresetLength(wb::BoardPreset::TwoByFour) == 0.0,
          "lumber presets have no fixed length");
    board.setPreset(wb::BoardPreset::Plywood18);
    check(std::string(wb::boardPresetName(wb::BoardPreset::Plywood18)) == "Plywood 18",
          "the plywood preset has its own name");
    check(near(board.thickness(), 0.018) && near(board.width(), 1.22),
          "plywood 18 uses its thickness and the sheet width");
    check(near(board.length(), 2.44), "a sheet preset starts at the sheet length");
    board.setPreset(wb::BoardPreset::Plywood12);
    check(near(board.thickness(), 0.012) && near(board.length(), 2.44),
          "plywood 12 uses its own thickness and length");
    board.setPreset(wb::BoardPreset::Plywood25);
    check(near(board.thickness(), 0.025) && near(board.width(), 1.22),
          "plywood 25 uses its own thickness");
    board.setPreset(wb::BoardPreset::TwoByFour);
    check(near(board.length(), 1.2), "going back to lumber restores the default length");

    board.cyclePreset(-1);
    check(board.preset() == wb::BoardPreset::TwoByThree,
          "the bracket cycle steps to the previous stock size");
    check(!board.applyLength(0.0), "a zero typed length cannot place a board");
}

/// Router tool: hover shows the profile, changing bit/depth or swapping the
/// reference face updates it without touching the model, and one click cuts the
/// profile as one undoable command.
/// Mortising: a stopped rectangular pocket, four cutter widths along the face
/// and one across it, cut where the pointer is.
void mortiseJointCutsAPocket()
{
    Camera camera = testCamera();
    wb::Document document;
    check(document.addFace({{0.0, 0.0, 0.0}, {0.2, 0.0, 0.0}, {0.2, 0.1, 0.0}, {0.0, 0.1, 0.0}}),
          "the mortise board is drawn");
    check(document.extrudeFace(0, 0.05) >= 0, "the mortise board is 50 mm thick");
    const double before = volume(document);

    wb::JointTool tool(document);
    tool.setPreset(wb::JointPreset::Mortise);
    check(near(tool.width(), 0.012) && near(tool.depth(), 0.025),
          "the mortise preset is a 12 mm cutter 25 mm deep");
    const wb::Vec3 point(0.1, 0.05, 0.05);
    tool.hover(queryAt(camera, document, point));
    check(!tool.previewLines().empty(), "the mortise previews on the face");
    check(tool.click(queryAt(camera, document, point)), "the mortise cuts");
    checkValid(document, "after the mortise");
    const double removed = before - volume(document);
    check(removed > 1e-6 && removed <= 4.0 * 0.012 * 0.012 * 0.025 + 1e-9,
          "the mortise removes a pocket within four cutter widths by one, got " +
              std::to_string(removed));
}

/// Tenon: the face is cut back by the tenon length around a centered tongue.
void tenonJointLeavesACenteredTongue()
{
    Camera camera = testCamera();
    wb::Document document;
    check(document.addFace({{0.0, 0.0, 0.0}, {0.2, 0.0, 0.0}, {0.2, 0.1, 0.0}, {0.0, 0.1, 0.0}}),
          "the tenon board is drawn");
    check(document.extrudeFace(0, 0.05) >= 0, "the tenon board is 50 mm thick");
    const double before = volume(document);

    wb::JointTool tool(document);
    tool.setPreset(wb::JointPreset::Tenon);
    check(near(tool.width(), 0.012) && near(tool.depth(), 0.025),
          "the tenon preset is 12 mm wide and 25 mm long");
    const wb::Vec3 point(0.1, 0.05, 0.05);
    tool.hover(queryAt(camera, document, point));
    check(!tool.previewLines().empty(), "the tenon previews on the face");
    check(tool.click(queryAt(camera, document, point)), "the tenon cuts");
    checkValid(document, "after the tenon");
    const double expected = (0.2 * 0.1 - 4.0 * 0.012 * 0.012) * 0.025;
    check(near(before - volume(document), expected, 1e-9),
          "the tenon leaves a 48 by 12 mm tongue 25 mm long, got " +
              std::to_string(before - volume(document)));
    check(document.undo(), "the tenon is one undo step");
    check(near(volume(document), before, 1e-9), "undo restores the tenon board");
}

void routerToolCutsEdgeProfiles()
{
    Camera camera = testCamera();
    camera.orbit(-0.4, 0.4);

    wb::Document document;
    document.addFace({{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 1.0, 0.0}});
    document.extrudeFace(0, 1.0);
    const double before = volume(document);

    wb::RouterTool tool(document);
    tool.activate();
    check(!tool.hasEdge(), "router tool starts idle");
    const wb::Vec3 edgeMid(1.0, 0.0, 0.5);
    wb::InferQuery query = queryAt(camera, document, edgeMid, 8.0);
    tool.hover(query);
    check(tool.hasEdge(), "hovering a vertical edge picks it");
    check(tool.refusal() == wb::RouterRefusal::None, "the edge takes the default round-over");
    check(tool.referenceFace() >= 0 && tool.bearingFace() >= 0,
          "the base and bearing faces are both known");

    const std::vector<wb::Vec3> roundPreview = tool.previewLines();
    check(roundPreview.size() > 4, "the round-over preview is drawn across the edge");

    tool.setBitKind(wb::RouterBitKind::Chamfer);
    check(tool.bit().kind == wb::RouterBitKind::Chamfer, "the chamfer bit is selected");
    const std::vector<wb::Vec3> chamferPreview = tool.previewLines();
    check(chamferPreview != roundPreview, "changing the bit changes the preview");
    check(tool.previewDimensions(0.15, 0.08, 45.0), "typed bit dimensions are accepted");
    check(tool.previewLines() != chamferPreview, "changing the depth and size changes the preview");

    const int baseFace = tool.referenceFace();
    tool.toggleReferenceFace();
    check(tool.referenceFace() != baseFace, "Tab swaps which face the base rides on");
    tool.toggleReferenceFace();
    check(tool.referenceFace() == baseFace, "Tab swaps back");

    tool.setBearing(false);
    check(tool.bearingFace() < 0, "a bearingless bit has no bearing face cue");
    tool.setBearing(true);
    check(tool.bearingFace() >= 0, "the bearing face cue returns");
    tool.setBitKind(wb::RouterBitKind::Straight);
    check(!tool.bit().bearing && tool.bearingFace() < 0,
          "a fence-guided bit rides no bearing");
    tool.setBearing(true);
    check(!tool.bit().bearing,
          "the bearing cannot be switched on for a fence-guided bit");

    tool.setBitKind(wb::RouterBitKind::RoundOver);
    check(tool.previewDimensions(0.1, 0.1, 45.0), "the round-over dimensions are set");
    const auto revision = document.revision();
    check(tool.click(query), "clicking the edge cuts the round-over");
    check(document.revision() == revision + 1, "the router cut is one undo step");
    checkValid(document, "after a router cut");
    check(document.mesh().faceCount() == 14, "the box gains eight round-over strips");
    const double after = volume(document);
    check(after < before && near(before - after, (1.0 - std::numbers::pi / 4.0) * 0.01, 1e-4),
          "the round-over removes the expected corner volume");

    check(document.undo(), "the router cut undoes");
    check(document.mesh().faceCount() == 6 && near(volume(document), before, 1e-9),
          "undo restores the square edge");

    // An over-large bit is refused and explained without changing the model.
    tool.activate();
    tool.hover(query);
    check(tool.previewDimensions(1.5, 1.5, 45.0), "an over-large size is accepted for preview");
    check(tool.refusal() == wb::RouterRefusal::RadiusTooLarge,
          "the preview reports that the bit is too large");
    check(!tool.click(query), "the over-large cut is refused");
    const std::string refused = tool.prompt(wb::Unit::Millimeter).text;
    check(refused.find("refused") != std::string::npos,
          "the status line explains the refusal, got: " + refused);
    check(document.mesh().faceCount() == 6, "a refused router cut changes nothing");
    checkValid(document, "after a refused router cut");
}

/// The shipped woodworking demo opens with two end-to-end boards and a
/// separate round-over board, and the documented walkthrough cuts a box joint
/// on both boards and rounds one long edge.
void woodworkingDemoWalkthrough()
{
    Camera camera = testCamera();
    camera.orbit(0.35, 0.35);
    wb::Document document;
    std::string error;
    const std::string path =
        std::string(WORKBENCH_SOURCE_DIR) + "/resources/samples/box_joint_router_demo.wb";
    check(wb::loadDocumentFile(document, path, &error),
          "the woodworking demo loads: " + error);
    check(document.groups().size() == 3, "the demo has three named boards");
    check(document.mesh().faceCount() == 18, "the demo boards are closed solids");
    check(document.texts().size() == 3, "the demo carries its step labels");
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        check(document.mesh().faceFinish(face) == wb::FaceFinish::Oak,
              "the demo boards are finished in oak");
    checkValid(document, "after loading the woodworking demo");

    const double startVolume = volume(document);
    wb::JointTool joint(document);
    joint.setFamily(wb::JointFamily::BoxJoint);
    check(joint.previewPattern(4, 0.0, 0.0, 10.0, 0.028, true),
          "the walkthrough box-joint settings are accepted");
    // Board A's +X end, near its long bottom edge.
    const wb::Vec3 endA(0.24, 0.0445, 0.004);
    joint.hover(queryAt(camera, document, endA, 6.0));
    check(joint.patternPolygons().size() == 4,
          "box-joint sockets preview on board A's end");
    check(joint.click(queryAt(camera, document, endA, 6.0)),
          "the primary box joint cuts board A's end");
    const double afterPrimary = volume(document);
    check(afterPrimary < startVolume, "the primary cut removes material");

    joint.setMateMode(true);
    // Board B's -X end faces board A across the gap.
    const wb::Vec3 endB(0.28, 0.0445, 0.004);
    joint.hover(queryAt(camera, document, endB, 6.0));
    check(joint.patternPolygons().size() == 4,
          "the mating cut previews on board B's facing end");
    check(joint.click(queryAt(camera, document, endB, 6.0)),
          "the mating box joint cuts board B's end");
    check(volume(document) < afterPrimary, "the mate cut removes material too");
    checkValid(document, "after the demo box joint");

    wb::RouterTool router(document);
    router.activate();
    router.setBitKind(wb::RouterBitKind::RoundOver);
    check(router.previewDimensions(0.006, 0.006, 45.0),
          "the walkthrough round-over dimensions are accepted");
    const wb::Vec3 edgeMid(0.15, 0.14, 0.019);
    const wb::InferQuery edgeQuery = queryAt(camera, document, edgeMid, 8.0);
    router.hover(edgeQuery);
    check(router.hasEdge(), "the round-over edge is hovered");
    const double beforeRound = volume(document);
    check(router.click(edgeQuery), "the round-over cuts the long top edge");
    check(volume(document) < beforeRound, "the round-over removes the corner");
    checkValid(document, "after the demo round-over");
}

/// Repeated box joints and dovetails: one cut makes every socket as a single
/// undo step, changing the count recomputes the preview, too many tails refuse
/// cleanly, and a mating board takes the complementary pattern.
void jointPatternsCutAndMate()
{
    const auto makeBoard = [](wb::Document& document, double y) {
        check(document.addFaceAndExtrude(
                  {{0.0, y, 0.0}, {0.2, y, 0.0}, {0.2, y + 0.1, 0.0}, {0.0, y + 0.1, 0.0}}, 0.02),
              "the pattern board is 20 mm thick");
    };
    Camera camera = testCamera();

    {
        // One board: box-joint fingers fit evenly across the 200 mm face.
        wb::Document document;
        makeBoard(document, 0.0);
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::BoxJoint);
        check(joint.patternMode(), "the tool enters box-joint mode");
        check(joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true),
              "fit-evenly box-joint settings are taken");
        const wb::Vec3 point(0.1, 0.01, 0.02);
        joint.hover(queryAt(camera, document, point));
        check(joint.patternPolygons().size() == 4, "fit-evenly box joints cut four fingers");

        double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;
        for (const std::vector<wb::Vec3>& polygon : joint.patternPolygons()) {
            for (const wb::Vec3& corner : polygon) {
                minX = std::min(minX, corner.x);
                maxX = std::max(maxX, corner.x);
                minY = std::min(minY, corner.y);
                maxY = std::max(maxY, corner.y);
            }
        }
        check(minX >= -1e-9 && maxX <= 0.2 + 1e-9 && minY >= -1e-9 && maxY <= 0.1 + 1e-9,
              "every finger stays inside the board end face");

        check(joint.previewPattern(5, 0.02, 0.02, 10.0, 0.012, true),
              "changing the count is accepted");
        joint.hover(queryAt(camera, document, point));
        check(joint.patternPolygons().size() == 5, "changing the count recomputes the sockets");

        check(joint.previewPattern(10, 0.02, 0.02, 10.0, 0.012, false),
              "a custom-width pattern can be previewed");
        joint.hover(queryAt(camera, document, point));
        check(joint.patternPolygons().empty(), "too many fingers are refused before cutting");
        const std::string refusal = joint.prompt(wb::Unit::Millimeter).text;
        check(refusal.find("refused") != std::string::npos,
              "the status line explains the pattern refusal, got: " + refusal);

        check(joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true),
              "a fitting count is restored");
        joint.hover(queryAt(camera, document, point));
        const double before = volume(document);
        const auto revision = document.revision();
        check(joint.click(queryAt(camera, document, point)), "the box-joint pattern is cut");
        check(document.revision() == revision + 1,
              "every finger on the board is cut as one undo step");
        checkValid(document, "after a box-joint pattern");
        // Four equal fingers cover half the 200 x 100 mm face: 10000 mm2 * 12 mm.
        check(near(before - volume(document), 0.01 * 0.012, 1e-6),
              "the box-joint fingers remove the expected volume");
        check(joint.hasPrimaryCut(), "the tool remembers the primary pattern");
        check(document.undo() && document.mesh().faceCount() == 6,
              "one undo removes every finger on the board");
        check(near(volume(document), before, 1e-9), "undo restores the box board's volume");
        check(document.redo(), "redo restores the pattern");
        checkValid(document, "after redoing the box-joint pattern");

        // Switching back to a single joint restores its remembered dimensions.
        joint.setPreset(wb::JointPreset::Rabbet);
        joint.previewDimensions(0.015, 0.010);
        joint.setFamily(wb::JointFamily::BoxJoint);
        joint.setFamily(wb::JointFamily::Single);
        check(near(joint.width(), 0.015) && near(joint.depth(), 0.010),
              "single-cut dimensions are preserved across family switches");
    }

    {
        // Two boards: the second takes the complement of the first's box joint.
        wb::Document document;
        makeBoard(document, 0.0);
        makeBoard(document, 0.2);
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::BoxJoint);
        joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true);
        joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02)));
        const double totalBefore = volume(document);
        check(joint.click(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02))),
              "the first board is cut with a box joint");
        const double afterPrimary = volume(document);
        check(joint.hasPrimaryCut(), "the primary board is recorded");
        check(joint.mateAvailable(), "Mate cut unlocks after a primary pattern cut");
        check(!joint.mateMode(), "Mate cut waits for the user to arm it");
        joint.setMateMode(true);
        check(joint.mateMode(), "mate mode can be armed");

        // A mating face with the same width and height takes the complement.
        joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.21, 0.02)));
        check(joint.patternPolygons().size() == 4,
              "the mating board gets the four complementary sockets");
        check(joint.click(queryAt(camera, document, wb::Vec3(0.1, 0.21, 0.02))),
              "the mating board is cut");
        check(joint.mateMode(), "Mate cut stays on after the matching half is cut");
        checkValid(document, "after cutting both halves of a box joint");
        check(near(afterPrimary - volume(document), 0.01 * 0.012, 1e-6),
              "the mating board removes the matching volume");
        check(near(totalBefore - volume(document), 2.0 * 0.01 * 0.012, 1e-6),
              "the pair removes complementary material");
        check(document.undo(), "the mating cut undoes");
        check(near(volume(document), afterPrimary, 1e-9),
              "undo restores only the second board, leaving the first cut intact");
        check(document.undo() && near(volume(document), totalBefore, 1e-9),
              "the primary pattern undoes as one step too");
    }

    {
        // Mate mode follows the family of the remembered primary cut and is
        // forgotten when that cut is undone or the document is reloaded.
        wb::Document document;
        makeBoard(document, 0.0);
        makeBoard(document, 0.2);
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::BoxJoint);
        joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true);
        joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02)));
        check(joint.click(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02))),
              "a box-joint primary is cut");
        check(joint.mateAvailable(), "a primary pattern cut arms mate mode");
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(!joint.mateAvailable(), "another family waits for its own primary cut");
        joint.setMateMode(true);
        check(!joint.mateMode(), "mate mode is refused without a primary in that family");
        joint.setFamily(wb::JointFamily::BoxJoint);
        check(joint.mateAvailable(), "switching back restores the remembered primary");
        joint.setMateMode(true);
        check(joint.mateMode(), "mate mode arms again for its own family");
        joint.forgetPrimaryCut();
        check(!joint.hasPrimaryCut() && !joint.mateAvailable() && !joint.mateMode(),
              "forgetting the primary cut disarms mate mode");
        joint.setMateMode(true);
        check(!joint.mateMode(), "mate mode stays off once the primary is forgotten");
    }

    {
        // Mate mode finds the nearest matching parallel face even when the
        // pointer is on another face of the mating board, keeping the primary
        // cut's orientation.
        wb::Document document;
        makeBoard(document, 0.0);
        makeBoard(document, 0.2);
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::BoxJoint);
        joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true);
        joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02)));
        const double totalBefore = volume(document);
        check(joint.click(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02))),
              "the first board is cut before auto-finding a mate");
        const double afterPrimary = volume(document);
        joint.setMateMode(true);
        // Hover the front side face of the second board, not its top face.
        const wb::Vec3 sidePoint(0.1, 0.2, 0.01);
        joint.hover(queryAt(camera, document, sidePoint));
        check(joint.patternPolygons().size() == 4,
              "mate mode finds the matching top face from a side hover");
        check(joint.patternFace() >= 0 &&
                  std::abs(document.mesh().faceCenter(joint.patternFace()).z - 0.02) < 1e-6,
              "the found mate face is the top face, not the bottom one");
        check(joint.click(queryAt(camera, document, sidePoint)),
              "clicking the side of the second board cuts the found mate face");
        checkValid(document, "after auto-finding and cutting the mate pattern");
        check(near(afterPrimary - volume(document), 0.01 * 0.012, 1e-6),
              "the auto-found mate removes the complementary volume");
        check(near(totalBefore - volume(document), 2.0 * 0.01 * 0.012, 1e-6),
              "both halves of the auto-found pattern are present");
        check(document.undo() && near(volume(document), afterPrimary, 1e-9),
              "undo removes the auto-found mate cut in one step");
    }

    {
        // A corner mate: the second board's end face is perpendicular to the
        // first's and shares only the pattern's width axis. Mate mode finds it
        // and lays the complement in that face's own frame.
        wb::Document document;
        makeBoard(document, 0.0);
        // A perpendicular 20 x 100 x 300 mm board standing along Z, its top
        // end face at z = 0.3 spanning x = 0.4..0.42 and y = 0..0.1.
        check(document.addFaceAndExtrude(
                  {{0.4, 0.0, 0.0}, {0.42, 0.0, 0.0}, {0.42, 0.1, 0.0}, {0.4, 0.1, 0.0}}, 0.3),
              "the perpendicular corner board is built");
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::BoxJoint);
        joint.previewPattern(4, 0.02, 0.02, 10.0, 0.02, true);
        const wb::Vec3 primaryPoint(0.2, 0.05, 0.001);
        joint.hover(queryAt(camera, document, primaryPoint));
        check(joint.patternPolygons().size() == 4,
              "the primary end face takes four box-joint sockets");
        const double totalBefore = volume(document);
        check(joint.click(queryAt(camera, document, primaryPoint)),
              "the primary end face is cut");
        const double afterPrimary = volume(document);
        check(joint.hasPrimaryCut(), "the primary corner cut is remembered");
        joint.setMateMode(true);
        const wb::Vec3 matePoint(0.41, 0.05, 0.3);
        joint.hover(queryAt(camera, document, matePoint));
        check(joint.patternPolygons().size() == 4,
              "mate mode finds the perpendicular end face");
        check(joint.patternFace() >= 0 &&
                  std::abs(document.mesh().faceCenter(joint.patternFace()).z - 0.3) < 1e-6,
              "the mate face is the perpendicular board's top end");
        check(joint.click(queryAt(camera, document, matePoint)),
              "the perpendicular end face takes the complementary cut");
        checkValid(document, "after a perpendicular box-joint mate");
        check(near(afterPrimary - volume(document), 0.02 * 0.001, 1e-6),
              "the perpendicular mate removes the matching volume");
        check(near(totalBefore - volume(document), 2.0 * 0.02 * 0.001, 1e-6),
              "both halves of the corner pattern remove equal material");
        check(document.undo() && near(volume(document), afterPrimary, 1e-9),
              "the perpendicular mate undoes in one step");
    }

    {
        // A corner dovetail: the primary end face takes the tail sockets, and the
        // perpendicular board takes the complement as a through cut on its broad
        // face, in the band from its end edge.
        wb::Document document;
        makeBoard(document, 0.0);
        check(document.addFaceAndExtrude(
                  {{0.4, 0.0, 0.0}, {0.42, 0.0, 0.0}, {0.42, 0.1, 0.0}, {0.4, 0.1, 0.0}}, 0.3),
              "the perpendicular dovetail board is built");
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        joint.previewPattern(3, 0.02, 0.02, 10.0, 0.02, true);
        const wb::Vec3 primaryPoint(0.2, 0.05, 0.001);
        joint.hover(queryAt(camera, document, primaryPoint));
        check(joint.patternPolygons().size() == 3,
              "the primary end face takes three dovetail sockets");
        check(!joint.patternThrough(), "the primary dovetail cut is stopped");
        const double totalBefore = volume(document);
        check(joint.click(queryAt(camera, document, primaryPoint)),
              "the primary dovetail end face is cut");
        const double afterPrimary = volume(document);
        joint.setMateMode(true);
        const auto patternZRange = [&joint]() {
            double low = 1e9;
            double high = -1e9;
            for (const std::vector<wb::Vec3>& polygon : joint.patternPolygons())
                for (const wb::Vec3& corner : polygon) {
                    low = std::min(low, corner.z);
                    high = std::max(high, corner.z);
                }
            return std::make_pair(low, high);
        };
        const wb::Vec3 lowMate(0.42, 0.05, 0.03);
        joint.hover(queryAt(camera, document, lowMate));
        check(joint.patternPolygons().size() == 4,
              "the low end of the broad face takes the complementary gaps");
        const auto lowRange = patternZRange();
        check(lowRange.first >= -1e-9 && lowRange.second <= 0.02 + 1e-9,
              "hovering near the low end puts the mate band at that end");
        const wb::Vec3 highMate(0.42, 0.05, 0.27);
        joint.hover(queryAt(camera, document, highMate));
        check(joint.patternPolygons().size() == 4,
              "the high end of the broad face also takes the complementary gaps");
        const auto highRange = patternZRange();
        check(highRange.first >= 0.28 - 1e-9 && highRange.second <= 0.3 + 1e-9,
              "hovering near the high end puts the mate band at that end");
        const wb::Vec3 matePoint(0.41, 0.05, 0.3);
        joint.hover(queryAt(camera, document, matePoint));
        check(joint.patternThrough(), "the dovetail mate is a through cut");
        check(joint.patternPolygons().size() == 4,
              "the broad face takes four complementary dovetail gaps");
        check(joint.patternFace() >= 0 &&
                  std::abs(document.mesh().faceCenter(joint.patternFace()).x - 0.4) < 0.03,
              "the mate face is the perpendicular board's broad face");
        check(joint.click(queryAt(camera, document, matePoint)),
              "the broad face takes the through complement cut");
        checkValid(document, "after a through dovetail corner mate");
        check(volume(document) < afterPrimary, "the through mate removes material");
        const double patternVolume = 0.1 * 0.02 * 0.02;
        check(near(totalBefore - volume(document), patternVolume, 1e-6),
              "the stopped tails and the through gaps remove the whole face through the board");
        check(document.undo() && near(volume(document), afterPrimary, 1e-9),
              "the through dovetail mate undoes in one step");
    }

    {
        // Grouped boards: the cuts rebuild faces and add walls and floors, but
        // every resulting face stays in its board's group. Moving a cut board
        // through its group then carries the whole board, joints included.
        wb::Document document;
        const int primaryBoard = document.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.2, 0.02, 0.1,
                                                   "Primary");
        check(primaryBoard > 0, "the grouped primary board is placed");
        const int beforeSecond = document.mesh().faceCount();
        check(document.addFaceAndExtrude(
                  {{0.4, 0.0, 0.0}, {0.42, 0.0, 0.0}, {0.42, 0.1, 0.0}, {0.4, 0.1, 0.0}}, 0.3),
              "the grouped perpendicular board is built");
        std::vector<int> secondFaces;
        for (int face = beforeSecond; face < document.mesh().faceCount(); ++face)
            secondFaces.push_back(face);
        const int secondBoard = document.createGroup(secondFaces, "Perpendicular");
        check(secondBoard > 0 && document.setGroupBoardTag(secondBoard, true),
              "the perpendicular board is a tagged group");

        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        joint.previewPattern(3, 0.02, 0.02, 10.0, 0.02, true);
        const wb::Vec3 primaryPoint(0.2, 0.05, 0.001);
        joint.hover(queryAt(camera, document, primaryPoint));
        check(joint.click(queryAt(camera, document, primaryPoint)),
              "the grouped primary end face is cut");
        joint.setMateMode(true);
        const wb::Vec3 matePoint(0.41, 0.05, 0.3);
        joint.hover(queryAt(camera, document, matePoint));
        check(joint.click(queryAt(camera, document, matePoint)),
              "the grouped perpendicular board takes the through mate");
        checkValid(document, "after cutting grouped dovetail boards");

        bool primaryKeepAll = true;
        bool secondKeepAll = true;
        int primaryCount = 0;
        int secondCount = 0;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            const wb::Vec3 center = document.mesh().faceCenter(face);
            if (center.x < 0.3) {
                ++primaryCount;
                if (document.groupIdForFace(face) != primaryBoard) primaryKeepAll = false;
            } else {
                ++secondCount;
                if (document.groupIdForFace(face) != secondBoard) secondKeepAll = false;
            }
        }
        auto groupFaceCount = [&document](int groupId) {
            for (const wb::Group& group : document.groups())
                if (group.id == groupId) return static_cast<int>(group.faceIds.size());
            return -1;
        };
        check(primaryKeepAll && groupFaceCount(primaryBoard) == primaryCount,
              "every face of the cut primary board stays in its group");
        check(secondKeepAll && groupFaceCount(secondBoard) == secondCount &&
                  secondCount > 6,
              "every face and fragment the through cut creates joins the second board's group");
        const int secondCutFaceCount = groupFaceCount(secondBoard);

        std::vector<int> secondVertices;
        for (const wb::Group& group : document.groups()) {
            if (group.id != secondBoard) continue;
            for (int faceId : group.faceIds) {
                const int face = document.mesh().faceIndexById(faceId);
                if (face < 0) continue;
                for (int vertex : document.mesh().faceLoop(face))
                    if (std::find(secondVertices.begin(), secondVertices.end(), vertex) ==
                        secondVertices.end())
                        secondVertices.push_back(vertex);
            }
        }
        check(!secondVertices.empty() &&
                  document.moveVertices(secondVertices, wb::Vec3(0.2, 0.0, 0.0)),
              "the cut perpendicular board moves by its group");
        checkValid(document, "after moving a cut board by its group");
        bool straggler = false;
        for (const wb::Vertex& vertex : document.mesh().vertices()) {
            if (vertex.position.x > 0.3 && vertex.position.x < 0.55) straggler = true;
        }
        check(!straggler, "the move carries every vertex the through cut left in the board");
        check(document.undo(), "the grouped cut-board move undoes");
        checkValid(document, "after undoing the grouped cut-board move");
        // The cut records new pitch metadata on this second grouped board as
        // its own edit, so undo the metadata first and the cut next.
        check(document.undo(), "the grouped board's new joint pitch undoes");
        check(document.undo(), "the grouped through mate undoes");
        check(groupFaceCount(secondBoard) == 6,
              "undoing the grouped mate restores the board's six-face group");
        checkValid(document, "after undoing the grouped mate");
        check(document.redo(), "the grouped through mate redoes");
        check(groupFaceCount(secondBoard) == secondCutFaceCount,
              "redoing the grouped mate restores the cut faces to its group");
        check(document.redo(), "the grouped board's joint pitch redoes");
        checkValid(document, "after redoing the grouped mate");
    }

    {
        // A through cut splits the mate's broad face and trims its side faces.
        // Every original face has a surviving piece, and one piece must keep
        // each original stable id rather than dropping it with the cut cell.
        const double width = 0.3;
        const double height = 0.14;
        const double thickness = 0.019;
        const double depth = 0.2;
        wb::Document document;
        const auto addUpright = [&](double x0, double x1, double y0, double y1) {
            const int before = document.mesh().faceCount();
            check(document.addFaceAndExtrude(
                      {{x0, y0, 0.0}, {x1, y0, 0.0}, {x1, y1, 0.0}, {x0, y1, 0.0}}, height),
                  "an upright joint board is built");
            std::vector<int> faces;
            std::vector<int> ids;
            for (int face = before; face < document.mesh().faceCount(); ++face) {
                faces.push_back(face);
                ids.push_back(document.mesh().faceId(face));
            }
            const int group = document.createGroup(faces, "Joint board");
            check(group > 0 && document.setGroupBoardTag(group, true),
                  "the upright joint board is grouped and tagged");
            return ids;
        };
        addUpright(0.0, width, 0.0, thickness);
        const std::vector<int> leftIds =
            addUpright(0.0, thickness, 4.0 * thickness, 4.0 * thickness + depth);
        Camera wallCamera;
        wallCamera.setViewport(1000, 800);
        CameraView view;
        view.target = wb::Vec3(0.0, 0.5 * thickness, 0.06);
        view.distance = 1.0;
        view.yaw = std::numbers::pi;
        view.pitch = 0.0;
        view.orthoHeight = 0.1;
        view.orthographic = true;
        check(wallCamera.setView(view), "the joint wall camera is set");
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(4, 0.02, 0.02, 10.0, thickness, true),
              "the wide dovetail pattern settings are taken");
        check(joint.click(queryAt(wallCamera, document,
                                  wb::Vec3(0.0, 0.004, 0.06), 6.0)),
              "the first board takes the wide stopped tails");
        joint.setMateMode(true);
        check(joint.click(queryAt(wallCamera, document,
                                  wb::Vec3(0.0, 4.0 * thickness + 0.005, 0.06), 6.0)),
              "the perpendicular board takes the through gaps");
        checkValid(document, "after the wide through dovetail mate");
        bool everyOriginalFaceKept = true;
        for (int id : leftIds)
            if (document.mesh().faceIndexById(id) < 0) everyOriginalFaceKept = false;
        check(everyOriginalFaceKept,
              "each original face keeps its stable id on a surviving piece after a through cut");
    }

    {
        // Dovetail flares narrow toward the roots and change with the angle.
        wb::Document document;
        makeBoard(document, 0.0);
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(3, 0.02, 0.02, 8.0, 0.012, true),
              "dovetail settings are taken");
        joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02)));
        check(joint.patternPolygons().size() == 3, "three tails are laid out");
        double widestMouth = 0.0;
        double narrowestRoot = 1e9;
        for (const std::vector<wb::Vec3>& polygon : joint.patternPolygons()) {
            if (polygon.size() != 4) continue;
            // The first two corners lie at the reference edge; the far two are
            // flared wider than the mouth.
            const double mouth = glm::length(polygon[1] - polygon[0]);
            const double root = glm::length(polygon[2] - polygon[3]);
            widestMouth = std::max(widestMouth, mouth);
            narrowestRoot = std::min(narrowestRoot, root);
        }
        check(narrowestRoot > widestMouth,
              "each dovetail tail is wider at its root than at the mouth");

        double steepMouth = 0.0;
        {
            joint.previewPattern(3, 0.02, 0.02, 12.0, 0.012, true);
            joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02)));
            for (const std::vector<wb::Vec3>& polygon : joint.patternPolygons()) {
                if (polygon.size() == 4)
                    steepMouth = std::max(steepMouth, glm::length(polygon[1] - polygon[0]));
            }
        }
        check(steepMouth > 0.0 && steepMouth < widestMouth,
              "a steeper angle narrows the tail mouth for the same root");
        checkValid(document, "after previewing dovetails");
    }

    {
        // A custom-width row follows the pointer along the reference edge and
        // clamps at the edges; fit-evenly ignores the pointer. Dovetail rows
        // also keep their flared far corners on the face.
        wb::Document document;
        makeBoard(document, 0.0);
        Camera placementCamera;
        placementCamera.setViewport(800, 600);
        CameraView view;
        view.target = wb::Vec3(0.1, 0.05, 0.02);
        view.distance = 1.0;
        view.yaw = 0.0;
        view.pitch = 1.0;
        view.orthoHeight = 0.3;
        view.orthographic = true;
        check(placementCamera.setView(view), "the pattern placement camera is set");
        wb::JointTool joint(document);
        const auto bounds = [&joint]() {
            double minX = 1e9;
            double maxX = -1e9;
            for (const std::vector<wb::Vec3>& polygon : joint.patternPolygons())
                for (const wb::Vec3& corner : polygon) {
                    minX = std::min(minX, corner.x);
                    maxX = std::max(maxX, corner.x);
                }
            return std::make_pair(minX, maxX);
        };
        const auto hoverX = [&](double x) {
            joint.hover(queryAt(placementCamera, document, wb::Vec3(x, 0.002, 0.02), 2.0));
        };

        joint.setFamily(wb::JointFamily::BoxJoint);
        check(joint.previewPattern(2, 0.03, 0.02, 10.0, 0.012, false),
              "a custom-width box-joint row is configured");
        hoverX(0.01);
        check(joint.patternPolygons().size() == 2, "the custom box-joint row has two sockets");
        const auto left = bounds();
        check(near(left.first, 0.0, 2e-4) && near(left.second, 0.08, 2e-4),
              "custom box-joint sockets sit at the pointer near the left edge, got " +
                  std::to_string(left.first) + ".." + std::to_string(left.second));
        hoverX(0.19);
        const auto right = bounds();
        check(near(right.first, 0.12, 2e-4) && near(right.second, 0.2, 2e-4),
              "custom box-joint sockets follow the pointer near the right edge, got " +
                  std::to_string(right.first) + ".." + std::to_string(right.second));
        hoverX(0.1);
        const auto middle = bounds();
        check(near(middle.first, 0.06, 2e-4) && near(middle.second, 0.14, 2e-4),
              "custom box-joint sockets centre on the pointer, got " +
                  std::to_string(middle.first) + ".." + std::to_string(middle.second));

        check(joint.previewPattern(4, 0.03, 0.02, 10.0, 0.012, true),
              "fit-evenly box-joint settings are taken");
        hoverX(0.01);
        const auto evenlyLeft = bounds();
        hoverX(0.19);
        const auto evenlyRight = bounds();
        check(near(evenlyLeft.first, evenlyRight.first, 1e-9) &&
                  near(evenlyLeft.second, evenlyRight.second, 1e-9),
              "fit-evenly sockets ignore the pointer position along the face");

        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(2, 0.03, 0.04, 5.0, 0.012, false),
              "a custom-width dovetail row is configured");
        hoverX(0.01);
        check(joint.patternPolygons().size() == 2, "the custom dovetail row has two tails");
        const auto dovetailLeft = bounds();
        hoverX(0.1);
        const auto dovetailMiddle = bounds();
        hoverX(0.19);
        const auto dovetailRight = bounds();
        check(dovetailLeft.first >= -1e-9 && dovetailLeft.second <= 0.2 + 1e-9 &&
                  dovetailMiddle.first >= -1e-9 && dovetailMiddle.second <= 0.2 + 1e-9 &&
                  dovetailRight.first >= -1e-9 && dovetailRight.second <= 0.2 + 1e-9,
              "a placed dovetail row keeps its flared corners on the face");
        check(near(dovetailLeft.first, 0.0, 2e-4) &&
                  dovetailLeft.first < dovetailMiddle.first &&
                  dovetailMiddle.first < dovetailRight.first &&
                  near(dovetailRight.second, 0.2, 2e-4),
              "custom dovetail tails move with the pointer across the face, got " +
                  std::to_string(dovetailLeft.first) + ", " +
                  std::to_string(dovetailMiddle.first) + ", " +
                  std::to_string(dovetailRight.first));
    }

    {
        // A mate cut keeps the primary row's along-edge offset so the two
        // halves stay complementary when the custom-width row is off centre.
        wb::Document document;
        makeBoard(document, 0.0);
        makeBoard(document, 0.2);
        Camera placementCamera;
        placementCamera.setViewport(800, 600);
        CameraView view;
        view.target = wb::Vec3(0.1, 0.15, 0.02);
        view.distance = 1.5;
        view.yaw = 0.0;
        view.pitch = 1.0;
        view.orthoHeight = 0.45;
        view.orthographic = true;
        check(placementCamera.setView(view), "the offset mate camera is set");
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::BoxJoint);
        check(joint.previewPattern(2, 0.03, 0.02, 10.0, 0.012, false),
              "the offset mate pattern is configured");
        const wb::Vec3 primaryPoint(0.18, 0.002, 0.02);
        joint.hover(queryAt(placementCamera, document, primaryPoint, 2.0));
        check(joint.patternPolygons().size() == 2, "the offset primary previews two sockets");
        const double totalBefore = volume(document);
        check(joint.click(queryAt(placementCamera, document, primaryPoint, 2.0)),
              "the offset primary is cut");
        const double afterPrimary = volume(document);
        check(near(totalBefore - afterPrimary, 0.06 * 0.1 * 0.012, 1e-6),
              "the offset primary removes both custom sockets");
        joint.setMateMode(true);
        check(joint.mateMode(), "mate mode is armed for the offset primary");
        joint.hover(queryAt(placementCamera, document, wb::Vec3(0.1, 0.25, 0.02), 2.0));
        check(joint.patternPolygons().size() == 2,
              "the mate previews the two complementary gaps");
        double mateMinX = 1e9;
        double mateMaxX = -1e9;
        for (const std::vector<wb::Vec3>& polygon : joint.patternPolygons())
            for (const wb::Vec3& corner : polygon) {
                mateMinX = std::min(mateMinX, corner.x);
                mateMaxX = std::max(mateMaxX, corner.x);
            }
        check(near(mateMinX, 0.0, 2e-4) && near(mateMaxX, 0.17, 2e-4),
              "the mate gaps keep the primary row's offset, got " +
                  std::to_string(mateMinX) + ".." + std::to_string(mateMaxX));
        check(joint.click(queryAt(placementCamera, document, wb::Vec3(0.1, 0.25, 0.02), 2.0)),
              "the offset mate is cut");
        checkValid(document, "after cutting an offset mate pattern");
        check(near(afterPrimary - volume(document), 0.14 * 0.1 * 0.012, 1e-6),
              "the offset mate removes the complementary gates");
    }

    {
        // Two 10 x 100 x 100 boards drawn and grouped as an L from above. The
        // primary dovetail is cut while the boards are apart, then the second
        // board is seated overlapping the first's corner and its mate is cut
        // there. The adjacent primary board must not refuse or swallow the cut;
        // both cut boards stay recognised as boards for the corner snap.
        wb::Document document;
        const auto addBoard = [&](const std::vector<wb::Vec3>& base, double height,
                                  const std::string& name) {
            const int before = document.mesh().faceCount();
            check(document.addFaceAndExtrude(base, height), "an L-joint board is built");
            std::vector<int> faces;
            for (int face = before; face < document.mesh().faceCount(); ++face)
                faces.push_back(face);
            return document.createGroup(faces, name);
        };
        const int groupA = addBoard(
            {{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}}, 0.1,
            "A");
        const int groupB = addBoard(
            {{0.5, 0.5, 0.0}, {0.51, 0.5, 0.0}, {0.51, 0.6, 0.0}, {0.5, 0.6, 0.0}}, 0.1,
            "B");
        const auto sideCamera = [](const wb::Vec3& target, double yaw) {
            Camera viewCamera;
            viewCamera.setViewport(1000, 800);
            CameraView view;
            view.target = target;
            view.distance = 1.0;
            view.yaw = yaw;
            view.pitch = 0.0;
            view.orthoHeight = 0.2;
            view.orthographic = true;
            check(viewCamera.setView(view), "the L-corner camera is set");
            return viewCamera;
        };
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(3, 0.02, 0.02, 10.0, 0.01, true),
              "the L-corner dovetail settings are taken");
        const wb::Vec3 primaryPoint(0.1, 0.001, 0.05);
        check(joint.click(queryAt(sideCamera(wb::Vec3(0.1, 0.005, 0.05), 0.0), document,
                                  primaryPoint, 6.0)),
              "the first L board takes the primary tails");
        const double afterPrimary = volume(document);
        check(wb::boardShapeForGroup(document, groupA).valid,
              "a drawn box stays recognised as a board after its primary cut");

        std::vector<int> verticesB;
        for (const wb::Group& group : document.groups()) {
            if (group.id != groupB) continue;
            for (int faceId : group.faceIds) {
                const int face = document.mesh().faceIndexById(faceId);
                if (face < 0) continue;
                for (int vertex : document.mesh().faceLoop(face)) {
                    if (std::find(verticesB.begin(), verticesB.end(), vertex) == verticesB.end())
                        verticesB.push_back(vertex);
                }
            }
            break;
        }
        check(document.moveVertices(verticesB, wb::Vec3(-0.41, -0.5, 0.0)),
              "the second board seats in the L corner");
        document.clearHistory();

        joint.setMateMode(true);
        check(joint.mateMode(), "the L-corner mate is armed");
        const wb::Vec3 matePoint(0.09, 0.003, 0.05);
        const Camera mateCamera = sideCamera(wb::Vec3(0.09, 0.05, 0.05), std::numbers::pi);
        const wb::InferQuery mateQuery = queryAt(mateCamera, document, matePoint, 6.0);
        joint.hover(mateQuery);
        check(joint.patternPolygons().size() == 4,
              "the seated board previews the complementary gaps on its touching side");
        check(joint.click(mateQuery),
              "the mate cuts the seated board beside the primary board");
        checkValid(document, "after seating and mating two L boards");
        check(volume(document) < afterPrimary, "the seated mate removes material");
        check(wb::boardShapeForGroup(document, groupB).valid,
              "a drawn box stays recognised as a board after its mate cut");

        check(document.undo(), "the L-mate pitch metadata undoes");
        check(document.undo() && near(volume(document), afterPrimary, 1e-9),
              "undoing the L mate restores only the second board");
    }

    {
        // Custom-width tails cut one by one on the same end face add up to one
        // primary pattern. A later cut lands on a leftover fragment of the
        // end face, so it must keep the first cut's full-board frame instead of
        // remembering the fragment width, or the mate cannot match board B.
        wb::Document document;
        const auto addBoard = [&](const std::vector<wb::Vec3>& base, double height) {
            check(document.addFaceAndExtrude(base, height), "a custom-tail board is built");
        };
        addBoard({{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}},
                 0.1);
        addBoard({{0.5, 0.5, 0.0}, {0.51, 0.5, 0.0}, {0.51, 0.6, 0.0}, {0.5, 0.6, 0.0}},
                 0.1);
        const auto sideCamera = [](const wb::Vec3& target, double yaw) {
            Camera viewCamera;
            viewCamera.setViewport(1000, 800);
            CameraView view;
            view.target = target;
            view.distance = 1.0;
            view.yaw = yaw;
            view.pitch = 0.0;
            view.orthoHeight = 0.2;
            view.orthographic = true;
            check(viewCamera.setView(view), "the custom-tail camera is set");
            return viewCamera;
        };
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(1, 0.010, 0.002, 14.0, 0.012, false),
              "the custom single-tail dovetail settings are taken");
        const Camera front = sideCamera(wb::Vec3(0.1, 0.005, 0.05), 0.0);
        for (int i = 0; i < 3; ++i) {
            const wb::Vec3 point(0.1, 0.001, 0.02 + 0.02 * static_cast<double>(i));
            const wb::InferQuery query = queryAt(front, document, point, 6.0);
            joint.hover(query);
            check(joint.patternPolygons().size() == 1,
                  "the next custom tail previews on the cut end face");
            check(joint.click(query), "a custom dovetail tail is cut");
            if (i == 0) {
                check(joint.mateAvailable(), "Mate cut unlocks after the first custom tail");
                check(!joint.mateMode(), "Mate cut does not arm itself after a custom tail");
            }
            checkValid(document, "after cutting a custom dovetail tail");
        }
        joint.setMateMode(true);
        check(joint.mateMode(), "mate mode is armed after the custom tails");
        const Camera mateCamera =
            sideCamera(wb::Vec3(0.5, 0.55, 0.05), std::numbers::pi);
        const wb::InferQuery mateQuery =
            queryAt(mateCamera, document, wb::Vec3(0.5, 0.503, 0.05), 6.0);
        joint.hover(mateQuery);
        check(joint.patternPolygons().size() == 4,
              "the mating face takes the four gaps for the three custom tails");
        check(joint.click(mateQuery), "the mate cuts the custom tails' complement");
        checkValid(document, "after mating custom dovetail tails cut one by one");
    }

    {
        // A single joint cut (a dado across the end face) splits the face into
        // fragments before a pattern is cut. The pattern must still measure
        // the board's whole face and lay out in that frame so the mate matches
        // the other board.
        wb::Document document;
        const auto addBoard = [&](const std::vector<wb::Vec3>& base, double height) {
            check(document.addFaceAndExtrude(base, height), "a split-face board is built");
        };
        addBoard({{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}},
                 0.1);
        addBoard({{0.5, 0.5, 0.0}, {0.51, 0.5, 0.0}, {0.51, 0.6, 0.0}, {0.5, 0.6, 0.0}},
                 0.1);
        const auto sideCamera = [](const wb::Vec3& target, double yaw) {
            Camera viewCamera;
            viewCamera.setViewport(1000, 800);
            CameraView view;
            view.target = target;
            view.distance = 1.0;
            view.yaw = yaw;
            view.pitch = 0.0;
            view.orthoHeight = 0.2;
            view.orthographic = true;
            check(viewCamera.setView(view), "the split-face camera is set");
            return viewCamera;
        };
        const Camera front = sideCamera(wb::Vec3(0.1, 0.005, 0.05), 0.0);
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Dado);
        check(joint.previewDimensions(0.010, 0.010), "the split-face dado dimensions are taken");
        const wb::InferQuery dadoQuery =
            queryAt(front, document, wb::Vec3(0.1, 0.005, 0.05), 6.0);
        joint.hover(dadoQuery);
        check(!joint.previewLines().empty(), "the dado previews on the end face");
        check(joint.click(dadoQuery), "the dado splits the end face");
        checkValid(document, "after the single dado on the end face");

        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(1, 0.010, 0.002, 5.0, 0.010, false),
              "the split-face dovetail settings are taken");
        const wb::InferQuery patternQuery =
            queryAt(front, document, wb::Vec3(0.1, 0.001, 0.08), 6.0);
        joint.hover(patternQuery);
        check(joint.patternPolygons().size() == 1,
              "the pattern previews on the leftover end-face fragment");
        check(joint.click(patternQuery), "the pattern cuts the leftover end-face fragment");
        checkValid(document, "after a pattern cut on a face split by a dado");

        joint.setMateMode(true);
        check(joint.mateMode(), "mate mode is armed after the split-face pattern");
        const Camera mateCamera =
            sideCamera(wb::Vec3(0.5, 0.55, 0.05), std::numbers::pi);
        const wb::InferQuery mateQuery =
            queryAt(mateCamera, document, wb::Vec3(0.5, 0.503, 0.05), 6.0);
        joint.hover(mateQuery);
        check(joint.patternPolygons().size() == 2,
              "the mate matches the full-board frame measured across the fragments");
        const double beforeMate = volume(document);
        check(joint.click(mateQuery), "the mate cuts the complementary gaps");
        checkValid(document, "after mating a pattern cut on a split end face");
        check(volume(document) < beforeMate, "the mate removes the board material");
    }

    {
        // A pattern on an end face with an opening: crossing the opening is
        // refused before preview, while a pattern that stays clear of it cuts
        // and leaves the opening intact.
        wb::Document document;
        check(document.addFaceAndExtrude(
                  {{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}},
                  0.1),
              "the opening board is built");
        Camera front;
        front.setViewport(1000, 800);
        CameraView view;
        view.target = wb::Vec3(0.1, 0.005, 0.05);
        view.distance = 1.0;
        view.yaw = 0.0;
        view.pitch = 0.0;
        view.orthoHeight = 0.2;
        view.orthographic = true;
        check(front.setView(view), "the opening camera is set");

        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Groove);
        check(joint.previewDimensions(0.006, 0.006), "the opening groove dimensions are taken");
        const wb::InferQuery grooveQuery =
            queryAt(front, document, wb::Vec3(0.1, 0.005, 0.05), 6.0);
        check(joint.click(grooveQuery), "a groove opens the end face");
        checkValid(document, "after grooving the end face");

        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(1, 0.008, 0.002, 5.0, 0.010, false),
              "the opening dovetail settings are taken");
        const double beforeRefused = volume(document);
        const wb::InferQuery crossing =
            queryAt(front, document, wb::Vec3(0.1, 0.001, 0.03), 6.0);
        joint.hover(crossing);
        check(joint.patternPolygons().empty(),
              "a pattern crossing the opening is not previewed");
        const std::string refusalText = joint.prompt(wb::Unit::Millimeter).text;
        check(refusalText.find("refused") != std::string::npos,
              "the crossing pattern refusal is explained, got: " + refusalText);
        check(!joint.click(crossing), "a pattern crossing the opening is refused");
        check(near(volume(document), beforeRefused, 1e-9),
              "the refused pattern changes nothing");

        const wb::InferQuery clear =
            queryAt(front, document, wb::Vec3(0.1, 0.001, 0.096), 6.0);
        joint.hover(clear);
        check(joint.patternPolygons().size() == 1,
              "a pattern clear of the opening previews");
        check(joint.click(clear), "a pattern clear of the opening cuts");
        checkValid(document, "after a pattern cut beside an opening");
    }
}

/// A saved board whose face was left as a free inward-facing cap used to open
/// the mesh and refuse a dovetail mate after reload. The loader has to weld
/// that cap back on, recognise the existing primary cut from the geometry, and
/// let the mating board take the through complement.
void reopenedJointRepairsDetachedBoardAndFindsMate()
{
    wb::Document document;
    check(document.addFaceAndExtrude(
              {{0.0, 0.0, 0.0}, {0.01, 0.0, 0.0}, {0.01, 0.1, 0.0}, {0.0, 0.1, 0.0}}, 0.1),
          "the primary board is built");
    check(document.addFaceAndExtrude(
              {{0.025, 0.0, 0.0}, {0.106, 0.0, 0.0}, {0.106, 0.01, 0.0}, {0.025, 0.01, 0.0}},
              0.1),
          "the mating board is built");

    const auto sideCamera = [](const wb::Vec3& target, double yaw) {
        Camera viewCamera;
        viewCamera.setViewport(1000, 800);
        CameraView view;
        view.target = target;
        view.distance = 1.0;
        view.yaw = yaw;
        view.pitch = 0.0;
        view.orthoHeight = 0.2;
        view.orthographic = true;
        check(viewCamera.setView(view), "the reopened joint camera is set");
        return viewCamera;
    };

    wb::JointTool joint(document);
    joint.setFamily(wb::JointFamily::ThroughDovetail);
    check(joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true),
          "the dovetail settings are taken");
    const wb::Vec3 primaryPoint(0.005, 0.0, 0.05);
    const Camera primaryCamera = sideCamera(primaryPoint, -std::numbers::pi / 2);
    check(joint.click(queryAt(primaryCamera, document, primaryPoint, 6.0)),
          "the first board takes the stopped dovetail tails");
    check(joint.hasPrimaryCut(), "the primary dovetail cut is remembered");

    int baseFace = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 center = document.mesh().faceCenter(face);
        if (center.x > 0.02 && std::abs(center.y) < 1e-6 &&
            document.mesh().faceNormal(face).y < -0.99) {
            baseFace = face;
            break;
        }
    }
    check(baseFace >= 0, "the mating board's side face is found");
    if (baseFace < 0) return;

    const std::vector<int> loop = document.mesh().faceLoop(baseFace);
    check(document.mesh().removeFace(baseFace), "the mating board's side is left open");
    std::vector<int> detached;
    for (int vertex : loop)
        detached.push_back(
            document.mesh().addVertex(document.mesh().vertices()[static_cast<std::size_t>(vertex)].position));
    std::reverse(detached.begin(), detached.end());
    check(document.mesh().addFace(detached) >= 0,
          "a free inward-facing cap sits over the open rim");

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(document, stream, &error), "the detached cap saves: " + error);
    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "the saved boards reopen: " + error);
    checkValid(loaded, "after reopening a detached cap");
    bool closed = true;
    for (const wb::HalfEdge& edge : loaded.mesh().halfEdges())
        if (edge.twin < 0) closed = false;
    check(closed, "the reopened board is closed again");
    bool outward = false;
    for (int face = 0; face < loaded.mesh().faceCount(); ++face) {
        const wb::Vec3 center = loaded.mesh().faceCenter(face);
        if (center.x > 0.02 && std::abs(center.y) < 1e-6 &&
            loaded.mesh().faceNormal(face).y < -0.99)
            outward = true;
    }
    check(outward, "the repaired mating face faces outward");

    wb::JointTool reopened(loaded);
    check(reopened.detectPrimaryCut(), "the reopened primary dovetail cut is recognised");
    check(reopened.family() == wb::JointFamily::ThroughDovetail,
          "the reopened cut selects its dovetail family");
    check(reopened.mateAvailable(), "mate mode is available for the reopened primary");
    reopened.setMateMode(true);
    const wb::Vec3 matePoint(0.03, 0.0, 0.05);
    const Camera mateCamera = sideCamera(matePoint, -std::numbers::pi / 2);
    reopened.hover(queryAt(mateCamera, loaded, matePoint, 6.0));
    check(reopened.patternPolygons().size() == 5,
          "the reopened mate previews the complementary gaps, got " +
              std::to_string(reopened.patternPolygons().size()));
    check(reopened.patternThrough(), "the reopened mate is a through cut");
    const double before = volume(loaded);
    check(reopened.click(queryAt(mateCamera, loaded, matePoint, 6.0)),
          "the reopened mate cuts the second board");
    checkValid(loaded, "after the reopened dovetail mate cut");
    check(volume(loaded) < before, "the reopened mate removes material");
}

/// A small closed box made from four walls with a repeated joint at every
/// corner. The boards are cut on a non-overlapping rack through the Joint
/// tool, moved into place, and then checked as an assembly: each primary and
/// mate removes the whole corner block between them, and no sample point in a
/// corner block lies in both boards or in neither.
void repeatedJointBoxAssembly()
{
    const double W = 0.12;
    const double D = 0.08;
    const double H = 0.06;
    const double T = 0.012;
    const double rackK = 0.30;
    const double rackL = 0.60;
    const double rackR = 0.90;
    const double blockVolume = T * T * H;

    const auto runBox = [&](wb::JointFamily family, const std::string& label) {
        wb::Document document;
        const auto groupFaces = [](const wb::Document& doc, int groupId) {
            std::vector<int> faces;
            for (const wb::Group& group : doc.groups()) {
                if (group.id != groupId) continue;
                for (int id : group.faceIds) {
                    const int index = doc.mesh().faceIndexById(id);
                    if (index >= 0) faces.push_back(index);
                }
            }
            return faces;
        };
        const auto groupVertices = [&](int groupId) {
            std::vector<int> vertices;
            for (int face : groupFaces(document, groupId)) {
                for (int vertex : document.mesh().faceLoop(face)) {
                    if (std::find(vertices.begin(), vertices.end(), vertex) == vertices.end())
                        vertices.push_back(vertex);
                }
            }
            return vertices;
        };
        const auto addWall = [&](double x0, double x1, double y0, double y1,
                                 const std::string& name) {
            const int before = document.mesh().faceCount();
            check(document.addFaceAndExtrude(
                      {{x0, y0, 0.0}, {x1, y0, 0.0}, {x1, y1, 0.0}, {x0, y1, 0.0}}, H),
                  label + ": a box wall is built");
            std::vector<int> faces;
            for (int face = before; face < document.mesh().faceCount(); ++face)
                faces.push_back(face);
            const int group = document.createGroup(faces, name);
            check(group > 0 && document.setGroupBoardTag(group, true),
                  label + ": the box wall is a grouped board");
            return group;
        };

        // Front and back run along X at their rack Y strips; left and right run
        // along Y, offset in Y so the side camera never rests on another board.
        const int front = addWall(0.0, W, 0.0, T, "Front");
        const int back = addWall(0.0, W, rackK, rackK + T, "Back");
        const int left = addWall(0.0, T, rackL, rackL + D, "Left");
        const int right = addWall(0.0, T, rackR, rackR + D, "Right");

        const auto sideCamera = [](const wb::Vec3& target, double yaw) {
            Camera camera;
            camera.setViewport(800, 600);
            CameraView view;
            view.target = target;
            view.distance = 1.0;
            view.yaw = yaw;
            view.pitch = 0.0;
            view.orthoHeight = 0.25;
            view.orthographic = true;
            check(camera.setView(view), "the box joint camera is set");
            return camera;
        };

        wb::JointTool joint(document);
        joint.setFamily(family);
        check(joint.previewPattern(3, 0.02, 0.02, 10.0, T, true),
              label + ": the box joint pattern settings are taken");

        const auto cutPair = [&](const wb::Vec3& primaryPoint, const wb::Vec3& matePoint,
                                 const char* corner) {
            const double beforePrimary = volume(document);
            joint.setMateMode(false);
            check(joint.click(queryAt(
                      sideCamera(primaryPoint, primaryPoint.x < 1e-9 ? std::numbers::pi : 0.0),
                      document, primaryPoint)),
                  label + ": the " + corner + " primary joint is cut");
            const double afterPrimary = volume(document);
            joint.setMateMode(true);
            check(joint.mateMode(), label + ": the " + corner + " mate is armed");
            const Camera mateCamera = sideCamera(matePoint, std::numbers::pi);
            joint.hover(queryAt(mateCamera, document, matePoint));
            const bool dovetail = family == wb::JointFamily::ThroughDovetail;
            check(!joint.patternPolygons().empty() && joint.patternThrough() == dovetail,
                  label + ": the " + corner + " mate previews the complementary sockets");
            check(joint.click(queryAt(mateCamera, document, matePoint)),
                  label + ": the " + corner + " mate joint is cut");
            checkValid(document, "after a box corner joint pair");
            check(near(beforePrimary - volume(document), blockVolume, 1e-7),
                  label + ": the " + corner + " pair removes exactly the corner block");
            check(volume(document) < afterPrimary, label + ": the mate removes material");
        };

        // Front wall: reference edge at the outer front face (y = 0), inward +Y.
        cutPair(wb::Vec3(0.0, 0.001, 0.5 * H), wb::Vec3(0.0, rackL + 0.002, 0.5 * H),
                "front-left");
        cutPair(wb::Vec3(W, 0.001, 0.5 * H), wb::Vec3(0.0, rackR + 0.002, 0.5 * H),
                "front-right");
        // Back wall: reference edge at the outer back face (rack max Y), inward -Y.
        cutPair(wb::Vec3(0.0, rackK + T - 0.001, 0.5 * H),
                wb::Vec3(0.0, rackL + D - 0.002, 0.5 * H), "back-left");
        cutPair(wb::Vec3(W, rackK + T - 0.001, 0.5 * H),
                wb::Vec3(0.0, rackR + D - 0.002, 0.5 * H), "back-right");

        const double expectedAfterCuts =
            2.0 * W * T * H + 2.0 * D * T * H - 4.0 * blockVolume;
        check(near(volume(document), expectedAfterCuts, 1e-7),
              label + ": the four jointed walls remove the four corner blocks in total");

        // Seat every wall into its box position (the front wall already is).
        check(document.moveVertices(groupVertices(back), wb::Vec3(0.0, (D - T) - rackK, 0.0)),
              label + ": the back wall seats");
        check(document.moveVertices(groupVertices(left), wb::Vec3(0.0, -rackL, 0.0)),
              label + ": the left wall seats");
        check(document.moveVertices(groupVertices(right), wb::Vec3(W - T, -rackR, 0.0)),
              label + ": the right wall seats");
        checkValid(document, "after seating the jointed box");

        const auto buildTriangles = [&](int groupId) {
            std::vector<int> faces = groupFaces(document, groupId);
            std::vector<bool> member(document.mesh().faceCount(), false);
            for (int face : faces) member[static_cast<std::size_t>(face)] = true;
            const wb::RenderMesh render = wb::triangulate(document.mesh());
            std::vector<std::array<wb::Vec3, 3>> triangles;
            for (int t = 0; t < render.triangleCount(); ++t) {
                const int face = render.triangleFaces[static_cast<std::size_t>(t)];
                if (face < 0 || face >= static_cast<int>(member.size()) || !member[face]) continue;
                const std::size_t base = static_cast<std::size_t>(t) * 9;
                const auto& p = render.trianglePositions;
                triangles.push_back({wb::Vec3(p[base], p[base + 1], p[base + 2]),
                                     wb::Vec3(p[base + 3], p[base + 4], p[base + 5]),
                                     wb::Vec3(p[base + 6], p[base + 7], p[base + 8])});
            }
            return triangles;
        };
        const auto inside = [](const std::vector<std::array<wb::Vec3, 3>>& triangles,
                               const wb::Vec3& p) {
            const wb::Vec3 dir = glm::normalize(wb::Vec3(0.3721, 0.5417, 0.7531));
            bool odd = false;
            for (const auto& tri : triangles) {
                const wb::Vec3& a = tri[0];
                const wb::Vec3& b = tri[1];
                const wb::Vec3& c = tri[2];
                const wb::Vec3 e1 = b - a;
                const wb::Vec3 e2 = c - a;
                const wb::Vec3 h = glm::cross(dir, e2);
                const double det = glm::dot(e1, h);
                if (std::abs(det) < 1e-14) continue;
                const double f = 1.0 / det;
                const wb::Vec3 s = p - a;
                const double u = f * glm::dot(s, h);
                if (u < -1e-9 || u > 1.0 + 1e-9) continue;
                const wb::Vec3 q = glm::cross(s, e1);
                const double v = f * glm::dot(dir, q);
                if (v < -1e-9 || u + v > 1.0 + 1e-9) continue;
                const double t = f * glm::dot(e2, q);
                if (t > 1e-9) odd = !odd;
            }
            return odd;
        };

        const int groups[4] = {front, back, left, right};
        std::vector<std::vector<std::array<wb::Vec3, 3>>> boardTris;
        for (int group : groups) boardTris.push_back(buildTriangles(group));

        struct Corner {
            const char* name;
            int primary;
            int mate;
            double x0;
            double x1;
            double y0;
            double y1;
        };
        const Corner corners[4] = {
            {"front-left", 0, 2, 0.0, T, 0.0, T},
            {"front-right", 0, 3, W - T, W, 0.0, T},
            {"back-left", 1, 2, 0.0, T, D - T, D},
            {"back-right", 1, 3, W - T, W, D - T, D},
        };
        const double fractions[6] = {0.113, 0.287, 0.431, 0.569, 0.743, 0.881};
        for (const Corner& corner : corners) {
            int overlaps = 0;
            int gaps = 0;
            int samples = 0;
            for (double fx : fractions) {
                for (double fy : fractions) {
                    for (double fz : fractions) {
                        const wb::Vec3 p(corner.x0 + (corner.x1 - corner.x0) * fx,
                                         corner.y0 + (corner.y1 - corner.y0) * fy, H * fz);
                        const bool inPrimary = inside(boardTris[corner.primary], p);
                        const bool inMate = inside(boardTris[corner.mate], p);
                        ++samples;
                        if (inPrimary && inMate) ++overlaps;
                        if (!inPrimary && !inMate) ++gaps;
                    }
                }
            }
            check(samples == 216 && overlaps == 0 && gaps == 0,
                  label + ": the " + corner.name +
                      " corner tiles the block with no overlap or gap (overlaps " +
                      std::to_string(overlaps) + ", gaps " + std::to_string(gaps) + ")");
        }

        // A finished, seated box is not a pending primary cut: reopening it
        // must not unlock Cut matching for joints that are already assembled.
        {
            wb::JointTool reopened(document);
            check(!reopened.detectPrimaryCut(),
                  label + ": a finished box shows no pending primary cut");
            check(!reopened.mateAvailable(),
                  label + ": a finished box keeps mate cut locked");
        }
    };

    runBox(wb::JointFamily::ThroughDovetail, "dovetails");
    runBox(wb::JointFamily::BoxJoint, "box joint");
}

/// Scale handle mode knows its axis and span, accepts an absolute target size
/// (`900mm`, or a bare number in the project unit) while keeping `1.5x` as
/// factor syntax, reports the live axis and size in the prompt, snaps the
/// reference point, and explains a refused planar edit.
void scaleTypedTargetSizeAndSnapping()
{
    Camera camera = testCamera();
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    check(document.extrudeFace(0, 2.0) >= 0, "the plate becomes a box");

    const auto allFaces = [&document]() {
        std::vector<int> faces;
        for (int face = 0; face < document.mesh().faceCount(); ++face) faces.push_back(face);
        return faces;
    };
    const auto extents = [&document](wb::Vec3& low, wb::Vec3& high) {
        low = wb::Vec3(std::numeric_limits<double>::max());
        high = wb::Vec3(-std::numeric_limits<double>::max());
        for (const wb::Vertex& vertex : document.mesh().vertices())
            for (int axis = 0; axis < 3; ++axis) {
                low[axis] = std::min(low[axis], vertex.position[axis]);
                high[axis] = std::max(high[axis], vertex.position[axis]);
            }
    };

    wb::ScaleTool tool(document);
    tool.activate();
    tool.setSelection(allFaces(), {}, {});

    // The reference point snaps to geometry, exposed for the on-canvas marker.
    tool.hover(queryAt(camera, document, wb::Vec3(0.0, 0.0, 2.0)));
    check(tool.snap().valid && tool.snap().kind == wb::SnapKind::Endpoint,
          "the scale reference point snaps to a vertex");

    check(tool.beginHandle(wb::Vec3(0.0, 0.0, 0.0), 0, 2.0),
          "an X handle drag starts with its axis and span");
    check(tool.handleMode() && tool.handleAxis() == 0 && near(tool.handleSpan(), 2.0),
          "handle mode knows the axis and full span");
    check(near(tool.currentSize(), 2.0), "the live size starts at the box extent");

    bool isLength = false;
    double value = 0.0;
    check(wb::ScaleTool::parseHandleTyped("900mm", wb::Unit::Millimeter, &isLength, &value) &&
              isLength && near(value, 0.9),
          "a unit suffix in handle mode is an absolute target size");
    check(wb::ScaleTool::parseHandleTyped("900", wb::Unit::Millimeter, &isLength, &value) &&
              isLength && near(value, 0.9),
          "a bare number in handle mode is a size in the project unit");
    check(wb::ScaleTool::parseHandleTyped("1.5x", wb::Unit::Millimeter, &isLength, &value) &&
              !isLength && near(value, 1.5),
          "a trailing x is a factor, keeping the factor syntax unambiguous");
    check(!wb::ScaleTool::parseHandleTyped("2,3", wb::Unit::Millimeter, &isLength, &value),
          "per-axis factors are not a handle-mode size");

    check(tool.previewHandleLength(0.9), "typing a target size previews on the handle axis");
    check(near(tool.currentSize(), 0.9, 1e-9), "the preview updates the live resulting size");
    const wb::Prompt sizing = tool.prompt(wb::Unit::Millimeter);
    check(std::string(sizing.text).find("Scale %1") != std::string::npos && sizing.name != nullptr &&
              sizing.name[0] == 'X' && sizing.first.find("900") != std::string::npos,
          "the prompt names the axis and the live size");
    check(tool.commitHandle(), "the typed target size commits");
    {
        wb::Vec3 low;
        wb::Vec3 high;
        extents(low, high);
        check(near(high.x - low.x, 0.9, 1e-9), "the box is now 900 mm wide, got " +
                                                     std::to_string(high.x - low.x));
        check(near(high.y - low.y, 2.0, 1e-9) && near(high.z - low.z, 2.0, 1e-9),
              "the other axes keep their size");
        checkValid(document, "after a typed target size");
    }
    check(document.undo(), "the typed target size is one undo step");
    checkValid(document, "after undoing the typed target size");

    // Factor syntax in handle mode still scales the single axis.
    tool.activate();
    tool.setSelection(allFaces(), {}, {});
    check(tool.beginHandle(wb::Vec3(0.0, 0.0, 0.0), 0, 2.0), "a factor handle drag starts");
    check(tool.previewHandleFactor(0, 2.0), "a factor still previews in handle mode");
    check(near(tool.currentSize(), 4.0, 1e-9), "the live size follows the factor");
    check(tool.commitHandle(), "the factor handle scale commits");
    check(document.undo(), "the factor handle scale is one undo step");

    // Scaling one corner of the box off the faces' plane bends those faces and
    // must be refused with an explanation rather than silently doing nothing.
    int cornerVertex = -1;
    for (int index = 0; index < document.mesh().vertexCount(); ++index) {
        const wb::Vec3& position = document.mesh().vertices()[static_cast<std::size_t>(index)].position;
        if (near(position.x, 0.0, 1e-9) && near(position.y, 0.0, 1e-9) &&
            near(position.z, 0.0, 1e-9))
            cornerVertex = index;
    }
    check(cornerVertex >= 0, "the bottom corner is found");
    if (cornerVertex >= 0) {
        wb::ScaleTool bent(document);
        bent.activate();
        bent.setSelection({}, {}, {cornerVertex});
        check(!bent.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 2.0))),
              "the pivot click arms the vertex scale");
        const std::uint64_t revision = document.revision();
        check(!bent.applyFactors(wb::Vec3(1.0, 1.0, 2.0)),
              "scaling one corner out of the faces' plane is refused");
        check(document.revision() == revision, "the refused scale records nothing");
        const wb::Prompt refused = bent.prompt(wb::Unit::Millimeter);
        check(refused.alert && std::string(refused.text).find("plane") != std::string::npos,
              "the refusal explains that the face would leave its plane");
        checkValid(document, "after the refused planar scale");
    }

    // A scale that changes nothing is refused with its own explanation.
    {
        wb::ScaleTool unchanged(document);
        unchanged.activate();
        unchanged.setSelection(allFaces(), {}, {});
        check(!unchanged.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 2.0))),
              "the identity test picks a pivot");
        check(unchanged.applyFactor(1.0) == false, "an identity scale is refused");
        const wb::Prompt refused = unchanged.prompt(wb::Unit::Millimeter);
        check(refused.alert && std::string(refused.text).find("not change") != std::string::npos,
              "the identity refusal says the size would not change");
    }
}

/// Board snapping: grouped boards are recognised by shape or by the Add Board
/// tag, Move offers end-to-end, face-to-face, flush-side, joint-seat and
/// corner candidates near another board, free dragging still works, and each
/// snapped move is one undo step that leaves the target alone.
/// A single Dovetail must look like a dovetail at any board size. The socket
/// used to span the whole face with a fixed 2 mm flare, which on a 400 mm face
/// made its walls 0.3 degrees apart and read as a straight slot. It now stops
/// one cut depth in and tapers at the documented 12 -> 16 mm over 25 mm.
void singleDovetailIsBoundedOnALargeFace()
{
    Camera camera = testCamera();
    wb::Document document;
    check(document.addFace({{0.0, 0.0, 0.0}, {0.4, 0.0, 0.0}, {0.4, 0.4, 0.0}, {0.0, 0.4, 0.0}}),
          "the 400 mm plate is drawn");
    check(document.extrudeFace(0, 0.4) >= 0, "the 400 mm cube is built");
    const double before = volume(document);

    wb::JointTool tool(document);
    tool.setPreset(wb::JointPreset::Dovetail);
    const wb::Vec3 point(0.2, 0.004, 0.4);
    tool.hover(queryAt(camera, document, point));
    check(tool.click(queryAt(camera, document, point)),
          "the single dovetail cuts a large face");
    checkValid(document, "after the large-face dovetail");
    check(near(before - volume(document), 0.014 * 0.025 * 0.025, 1e-8),
          "the socket removes its 12-16 mm trapezoid 25 mm in and 25 mm deep, got " +
              std::to_string(before - volume(document)));

    // The flare lives in the walls: at the socket's far edge the opening is the
    // full 16 mm, while the whole socket stays 25 mm from the reference edge.
    double farY = 0.0;
    double farMinX = 1e9;
    double farMaxX = -1e9;
    for (const wb::Vertex& vertex : document.mesh().vertices()) {
        const wb::Vec3& p = vertex.position;
        if (p.z < 0.36 || p.z > 0.4001) continue;
        if (p.x < 0.18 || p.x > 0.22) continue;
        if (p.y > farY + 1e-9) {
            farY = p.y;
            farMinX = p.x;
            farMaxX = p.x;
        } else if (std::abs(p.y - farY) <= 1e-9) {
            farMinX = std::min(farMinX, p.x);
            farMaxX = std::max(farMaxX, p.x);
        }
    }
    check(farY <= 0.026, "the socket stays within its 25 mm reach of the edge");
    check(farMaxX - farMinX >= 0.0155, "the socket flares to 16 mm at its floor");
}

void boardSnappingAssemblesBoards()
{
    Camera camera = testCamera();
    const auto groupFaces = [](const wb::Document& document, int groupId) {
        std::vector<int> faces;
        for (const wb::Group& group : document.groups()) {
            if (group.id != groupId) continue;
            for (int id : group.faceIds) {
                const int index = document.mesh().faceIndexById(id);
                if (index >= 0) faces.push_back(index);
            }
        }
        return faces;
    };
    const auto groupBounds = [&](const wb::Document& document, int groupId, wb::Vec3& low,
                                 wb::Vec3& high) {
        low = wb::Vec3(1e9);
        high = wb::Vec3(-1e9);
        for (int face : groupFaces(document, groupId)) {
            for (int vertex : document.mesh().faceLoop(face)) {
                const wb::Vec3& point = document.mesh().vertices()[vertex].position;
                for (int axis = 0; axis < 3; ++axis) {
                    low[axis] = std::min(low[axis], point[axis]);
                    high[axis] = std::max(high[axis], point[axis]);
                }
            }
        }
    };

    wb::Document document;
    const int target = document.addBoard(wb::Vec3(0.0, 0.0, 0.0), 1.0, 0.05, 0.10, "Target");
    const int moving = document.addBoard(wb::Vec3(0.3, 0.55, 0.0), 0.6, 0.05, 0.10, "Moving");
    check(target > 0 && moving > 0, "two boards are added");
    wb::Vec3 targetLow;
    wb::Vec3 targetHigh;
    groupBounds(document, target, targetLow, targetHigh);

    const wb::BoardShape shape =
        wb::boardShapeForSelection(document, groupFaces(document, moving));
    check(shape.valid && near(shape.half[0], 0.3) && near(shape.half[1], 0.05) &&
              near(shape.half[2], 0.025),
          "the grouped board is recognised with its length, width and thickness");
    check(near(shape.center.x, 0.6) && near(shape.center.y, 0.6) && near(shape.center.z, 0.025),
          "the board bounds give the right centre");

    const wb::Vec3 basePoint(0.3, 0.55, 0.05);
    const auto startDrag = [&](wb::MoveTool& tool) {
        tool.activate();
        tool.setSelection(groupFaces(document, moving));
        tool.hover(queryAt(camera, document, basePoint));
        check(!tool.click(queryAt(camera, document, basePoint)), "the board base is set");
    };
    const auto targetUnchanged = [&]() {
        wb::Vec3 low;
        wb::Vec3 high;
        groupBounds(document, target, low, high);
        return near(low.x, targetLow.x) && near(low.y, targetLow.y) && near(low.z, targetLow.z) &&
               near(high.x, targetHigh.x) && near(high.y, targetHigh.y) &&
               near(high.z, targetHigh.z);
    };

    // End-to-end: the moving board meets the target's +X end, centred on width
    // and thickness.
    {
        wb::MoveTool move(document);
        startDrag(move);
        const wb::Vec3 targetEnd(1.0, 0.05, 0.025);
        move.hover(queryAt(camera, document, targetEnd));
        check(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::EndToEnd &&
                  move.boardSnap().targetGroup == target,
              "moving near a board end offers the end-to-end candidate");
        check(!move.boardSnapPreview().empty(),
              "the board snap previews the landing box before the click");
        check(near(move.boardSnap().offset, glm::length(move.boardSnap().translation)),
              "the board snap reports its offset");
        check(move.click(queryAt(camera, document, targetEnd)), "the end-to-end move commits");
        wb::Vec3 low;
        wb::Vec3 high;
        groupBounds(document, moving, low, high);
        check(near(low.x, 1.0, 1e-6) && near(high.x, 1.6, 1e-6) && near(low.y, 0.0, 1e-6) &&
                  near(high.y, 0.1, 1e-6) && near(low.z, 0.0, 1e-6) && near(high.z, 0.05, 1e-6),
              "the moving board lands exactly end to end");
        check(targetUnchanged(), "only the selected board moves");
        checkValid(document, "after an end-to-end board move");
        check(document.undo(), "the board snap move is one undo step");
        groupBounds(document, moving, low, high);
        check(near(low.x, 0.3, 1e-6) && near(low.y, 0.55, 1e-6),
              "undo restores the moving board to its start");
    }

    // Area selection adds the board's border edges and vertices to its faces;
    // those picks must not turn off board snapping.
    {
        const std::vector<int> pickedFaces = groupFaces(document, moving);
        std::vector<int> pickedEdges;
        std::vector<int> pickedVertices;
        for (int face : pickedFaces) {
            for (int vertex : document.mesh().faceLoop(face)) {
                if (std::find(pickedVertices.begin(), pickedVertices.end(), vertex) ==
                    pickedVertices.end())
                    pickedVertices.push_back(vertex);
            }
        }
        for (int edge = 0; edge < document.mesh().halfEdgeCount(); ++edge) {
            const wb::HalfEdge& half = document.mesh().halfEdges()[edge];
            if (std::find(pickedFaces.begin(), pickedFaces.end(), half.face) != pickedFaces.end() ||
                (half.twin >= 0 &&
                 std::find(pickedFaces.begin(), pickedFaces.end(),
                           document.mesh().halfEdges()[half.twin].face) != pickedFaces.end()))
                pickedEdges.push_back(edge);
        }
        check(!pickedEdges.empty() && !pickedVertices.empty(),
              "the area selection brings the board's edges and vertices");
        wb::MoveTool move(document);
        move.activate();
        move.setSelection(pickedFaces, pickedEdges, pickedVertices);
        move.hover(queryAt(camera, document, basePoint));
        check(!move.click(queryAt(camera, document, basePoint)),
              "the area-selected board base is set");
        const wb::Vec3 targetEnd(1.0, 0.05, 0.025);
        move.hover(queryAt(camera, document, targetEnd));
        check(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::EndToEnd &&
                  move.boardSnap().targetGroup == target,
              "an area-selected board offers the end-to-end snap");
        check(move.click(queryAt(camera, document, targetEnd)),
              "the area-selected board snap commits");
        wb::Vec3 low;
        wb::Vec3 high;
        groupBounds(document, moving, low, high);
        check(near(low.x, 1.0, 1e-6) && near(high.x, 1.6, 1e-6) &&
                  near(low.y, 0.0, 1e-6) && near(high.y, 0.1, 1e-6),
              "the area-selected board lands end to end");
        checkValid(document, "after an area-selected board move");
        check(document.undo(), "the area-selected board move is one undo step");
    }

    // Shift suspends board snapping, so a board can be placed over a snap
    // target without being grabbed.
    {
        wb::MoveTool move(document);
        startDrag(move);
        const wb::Vec3 targetEnd(1.0, 0.05, 0.025);
        move.setSuspendBoardSnap(true);
        move.hover(queryAt(camera, document, targetEnd));
        check(!move.boardSnap().valid,
              "with Shift held the board does not snap over the target end");
        move.setSuspendBoardSnap(false);
        move.hover(queryAt(camera, document, targetEnd));
        check(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::EndToEnd,
              "releasing Shift offers the board snap again");
        move.activate();
    }

    // Face-to-face stacking: the moving board sits centred on the target top.
    {
        wb::MoveTool move(document);
        startDrag(move);
        const wb::Vec3 topCenter(0.5, 0.05, 0.05);
        move.hover(queryAt(camera, document, topCenter));
        check(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::FaceToFace,
              "moving near a board top offers face-to-face stacking");
        check(move.click(queryAt(camera, document, topCenter)), "the stacking move commits");
        wb::Vec3 low;
        wb::Vec3 high;
        groupBounds(document, moving, low, high);
        check(near(low.x, 0.2, 1e-6) && near(high.x, 0.8, 1e-6) && near(low.y, 0.0, 1e-6) &&
                  near(high.y, 0.1, 1e-6) && near(low.z, 0.05, 1e-6) &&
                  near(high.z, 0.10, 1e-6),
              "the moving board stacks face to face, centred on the target");
        check(targetUnchanged(), "stacking leaves the target alone");
        checkValid(document, "after a stacked board move");
        check(document.undo(), "the stack move is one undo step");
    }

    // Flush-side alignment: pointing at a side face puts the moving board
    // beside the target, side faces touching and bottom faces flush.
    {
        wb::MoveTool move(document);
        startDrag(move);
        const wb::Vec3 sideCenter(0.5, 0.0, 0.025);
        move.hover(queryAt(camera, document, sideCenter));
        check(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::FlushSide,
              "moving near a board side offers flush-side alignment");
        check(move.click(queryAt(camera, document, sideCenter)), "the flush-side move commits");
        wb::Vec3 low;
        wb::Vec3 high;
        groupBounds(document, moving, low, high);
        check(near(low.x, 0.2, 1e-6) && near(high.x, 0.8, 1e-6) && near(low.y, -0.1, 1e-6) &&
                  near(high.y, 0.0, 1e-6) && near(low.z, 0.0, 1e-6) && near(high.z, 0.05, 1e-6),
              "the moving board lands side by side with flush bottoms");
        check(targetUnchanged(), "flush-side alignment leaves the target alone");
        checkValid(document, "after a flush-side board move");
        check(document.undo(), "the flush-side move is one undo step");
    }

    // Joint seat needs real complementary cuts: plain boards whose groups
    // carry a matching pitch in their metadata must not offer it.
    {
        check(document.setGroupJointPitch(target, 0.04), "the target board records its joint pitch");
        check(document.setGroupJointPitch(moving, 0.04), "the moving board records its joint pitch");
        document.clearHistory();
        wb::MoveTool move(document);
        startDrag(move);
        const wb::Vec3 targetEnd(1.0, 0.05, 0.025);
        move.hover(queryAt(camera, document, targetEnd));
        check(!(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::JointSeat),
              "matching pitch metadata without matching cuts does not offer the joint seat");
        check(document.setGroupJointPitch(target, 0.0) &&
                  document.setGroupJointPitch(moving, 0.0),
              "the test boards drop their joint pitch");
        document.clearHistory();
    }

    // Joint seat with a real matched pair: two boards get one box-joint cut
    // each, then the moving board snaps onto the target with its cut pattern
    // interlocked and no lateral offset.
    {
        wb::Document cut;
        cut.addFaceAndExtrude(
            {{0.0, 0.0, 0.0}, {0.05, 0.0, 0.0}, {0.05, 0.1, 0.0}, {0.0, 0.1, 0.0}}, 0.02);
        cut.addFaceAndExtrude(
            {{0.0, 0.2, 0.0}, {0.05, 0.2, 0.0}, {0.05, 0.3, 0.0}, {0.0, 0.3, 0.0}}, 0.02);
        const auto sideCamera = [](const wb::Vec3& center, double yaw) {
            Camera view;
            view.setViewport(1000, 800);
            CameraView data;
            data.target = center;
            data.distance = 1.0;
            data.yaw = yaw;
            data.pitch = 0.0;
            data.orthoHeight = 0.1;
            data.orthographic = true;
            check(view.setView(data), "the box joint camera is set");
            return view;
        };
        wb::JointTool joint(cut);
        joint.setFamily(wb::JointFamily::BoxJoint);
        check(joint.previewPattern(4, 0.01, 0.01, 10.0, 0.01, true),
              "the box joint pattern settings are taken");
        joint.hover(queryAt(sideCamera(wb::Vec3(0.025, 0.0, 0.01), -std::numbers::pi * 0.5),
                            cut, wb::Vec3(0.025, 0.0, 0.01), 6.0));
        check(joint.click(queryAt(sideCamera(wb::Vec3(0.025, 0.0, 0.01), -std::numbers::pi * 0.5),
                                   cut, wb::Vec3(0.025, 0.0, 0.01), 6.0)),
              "the target board takes its box-joint cut");
        joint.setMateMode(true);
        joint.hover(queryAt(sideCamera(wb::Vec3(0.025, 0.3, 0.01), std::numbers::pi * 0.5),
                            cut, wb::Vec3(0.025, 0.3, 0.01), 6.0));
        check(joint.click(queryAt(sideCamera(wb::Vec3(0.025, 0.3, 0.01), std::numbers::pi * 0.5),
                                   cut, wb::Vec3(0.025, 0.3, 0.01), 6.0)),
              "the moving board takes its matching box-joint cut");
        checkValid(cut, "after cutting the matched box-joint pair");

        int movingFace = -1;
        for (int face = 1; face < cut.mesh().faceCount(); ++face)
            if (cut.mesh().faceCenter(face).y > 0.15) {
                movingFace = face;
                break;
            }
        check(movingFace >= 0, "the moving cut board is found");
        std::vector<int> movingFaces = wb::closedSolidFacesAt(cut.mesh(), movingFace);
        Camera moveCamera;
        moveCamera.setViewport(1000, 800);
        {
            CameraView data;
            data.target = wb::Vec3(0.025, 0.15, 0.01);
            data.distance = 1.0;
            data.yaw = -0.8;
            data.pitch = 0.0;
            data.orthoHeight = 0.35;
            data.orthographic = true;
            check(moveCamera.setView(data), "the joint move camera is set");
        }
        wb::MoveTool move(cut);
        move.activate();
        move.setSelection(movingFaces);
        const wb::Vec3 cutBasePoint(0.05, 0.25, 0.01);
        move.hover(queryAt(moveCamera, cut, cutBasePoint, 6.0));
        check(!move.click(queryAt(moveCamera, cut, cutBasePoint, 6.0)),
              "the cut board base is set");
        const wb::Vec3 targetEnd(0.025, 0.0, 0.01);
        move.hover(queryAt(moveCamera, cut, targetEnd, 6.0));
        check(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::JointSeat,
              "two boards with complementary cuts offer the joint-seat candidate");
        check(move.click(queryAt(moveCamera, cut, targetEnd, 6.0)),
              "the joint-seat move commits");
        wb::Vec3 low(1e9);
        wb::Vec3 high(-1e9);
        for (int face : wb::closedSolidFacesAt(cut.mesh(), movingFace)) {
            for (int vertex : cut.mesh().faceLoop(face)) {
                const wb::Vec3& point = cut.mesh().vertices()[vertex].position;
                for (int axis = 0; axis < 3; ++axis) {
                    low[axis] = std::min(low[axis], point[axis]);
                    high[axis] = std::max(high[axis], point[axis]);
                }
            }
        }
        check(near(low.x, 0.0, 1e-6) && near(high.x, 0.05, 1e-6) &&
                  near(low.y, -0.09, 1e-6) && near(high.y, 0.01, 1e-6) &&
                  near(low.z, 0.0, 1e-6) && near(high.z, 0.02, 1e-6),
              "the cut ends interlock at the joint with no lateral shift");
        checkValid(cut, "after the joint-seat board move");
        check(cut.undo(), "the joint-seat move is one undo step");
    }

    // Corner joint with a matched dovetail pair: the target end is cut with
    // through dovetails and the upright board's broad face takes the mate cut.
    // The corner snap lands the pieces interlocked in the corner cube.
    {
        wb::Document cornerCut;
        cornerCut.addFaceAndExtrude(
            {{0.0, 0.0, 0.0}, {0.2, 0.0, 0.0}, {0.2, 0.1, 0.0}, {0.0, 0.1, 0.0}}, 0.012);
        cornerCut.addFaceAndExtrude(
            {{0.5, 0.2, 0.0}, {0.8, 0.2, 0.0}, {0.8, 0.3, 0.0}, {0.5, 0.3, 0.0}}, 0.012);
        int movingStart = -1;
        for (int face = 0; face < cornerCut.mesh().faceCount(); ++face)
            if (cornerCut.mesh().faceCenter(face).y > 0.15) {
                movingStart = face;
                break;
            }
        std::vector<int> movingStartFaces = wb::closedSolidFacesAt(cornerCut.mesh(), movingStart);
        std::vector<int> turnVertices;
        for (int face : movingStartFaces)
            for (int vertex : cornerCut.mesh().faceLoop(face))
                if (std::find(turnVertices.begin(), turnVertices.end(), vertex) ==
                    turnVertices.end())
                    turnVertices.push_back(vertex);
        const wb::BoardShape beforeTurn = wb::boardShapeForSelection(cornerCut, movingStartFaces);
        check(beforeTurn.valid &&
                  cornerCut.rotateVertices(turnVertices, beforeTurn.center, wb::Vec3(0.0, 1.0, 0.0),
                                           std::numbers::pi * 0.5),
              "the corner moving board turns upright");
        const auto endCamera = [](const wb::Vec3& center, double yaw) {
            Camera view;
            view.setViewport(1000, 800);
            CameraView data;
            data.target = center;
            data.distance = 1.0;
            data.yaw = yaw;
            data.pitch = 0.0;
            data.orthoHeight = 0.2;
            data.orthographic = true;
            check(view.setView(data), "the corner dovetail camera is set");
            return view;
        };
        wb::JointTool joint(cornerCut);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true),
              "the corner dovetail pattern settings are taken");
        const wb::Vec3 primaryPoint(0.2, 0.05, 0.006);
        joint.hover(queryAt(endCamera(primaryPoint, 0.0), cornerCut, primaryPoint, 6.0));
        check(joint.click(queryAt(endCamera(primaryPoint, 0.0), cornerCut, primaryPoint, 6.0)),
              "the corner target end takes its dovetails");
        joint.setMateMode(true);
        const wb::Vec3 matePoint(0.656, 0.25, -0.13);
        joint.hover(queryAt(endCamera(matePoint, 0.0), cornerCut, matePoint, 6.0));
        check(!joint.patternPolygons().empty() &&
                  joint.click(queryAt(endCamera(matePoint, 0.0), cornerCut, matePoint, 6.0)),
              "the corner mate cut is taken on the upright board");
        checkValid(cornerCut, "after cutting the corner dovetail pair");

        int movingNow = -1;
        for (int face = 0; face < cornerCut.mesh().faceCount(); ++face)
            if (cornerCut.mesh().faceCenter(face).x > 0.3) {
                movingNow = face;
                break;
            }
        check(movingNow >= 0, "the cut moving board is found");
        std::vector<int> movingFaces = wb::closedSolidFacesAt(cornerCut.mesh(), movingNow);
        int baseFace = -1;
        for (int face : movingFaces) {
            const wb::Vec3 normal = cornerCut.mesh().faceNormal(face);
            const wb::Vec3 centre = cornerCut.mesh().faceCenter(face);
            if (normal.x > 0.99 && centre.x > 0.6) {
                baseFace = face;
                break;
            }
        }
        check(baseFace >= 0, "the corner moving board has a visible broad face");
        const wb::Vec3 cornerBasePoint = cornerCut.mesh().faceCenter(baseFace);
        Camera moveCamera;
        moveCamera.setViewport(1000, 800);
        {
            CameraView data;
            data.target = wb::Vec3(0.4, 0.1, 0.1);
            data.distance = 1.0;
            data.yaw = -0.8;
            data.pitch = 0.0;
            data.orthoHeight = 0.4;
            data.orthographic = true;
            check(moveCamera.setView(data), "the corner dovetail move camera is set");
        }
        wb::MoveTool move(cornerCut);
        move.activate();
        move.setSelection(movingFaces);
        move.hover(queryAt(moveCamera, cornerCut, cornerBasePoint, 6.0));
        check(!move.click(queryAt(moveCamera, cornerCut, cornerBasePoint, 6.0)),
              "the corner moving board base is set");
        const wb::Vec3 targetEnd(0.2, 0.05, 0.006);
        move.hover(queryAt(moveCamera, cornerCut, targetEnd, 6.0));
        check(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::Corner,
              "matched corner dovetails offer the corner-joint candidate");
        check(move.click(queryAt(moveCamera, cornerCut, targetEnd, 6.0)),
              "the corner dovetail move commits");
        wb::Vec3 low(1e9);
        wb::Vec3 high(-1e9);
        for (int face : wb::closedSolidFacesAt(cornerCut.mesh(), movingNow)) {
            for (int vertex : cornerCut.mesh().faceLoop(face)) {
                const wb::Vec3& point = cornerCut.mesh().vertices()[vertex].position;
                for (int axis = 0; axis < 3; ++axis) {
                    low[axis] = std::min(low[axis], point[axis]);
                    high[axis] = std::max(high[axis], point[axis]);
                }
            }
        }
        check(near(low.x, 0.188, 1e-6) && near(high.x, 0.2, 1e-6) &&
                  near(low.y, 0.0, 1e-6) && near(high.y, 0.1, 1e-6) &&
                  near(low.z, 0.0, 1e-6) && near(high.z, 0.3, 1e-6),
              "the corner dovetail board lands fitted in the corner");
        checkValid(cornerCut, "after the corner dovetail move");
        check(cornerCut.undo(), "the corner dovetail move is one undo step");
    }

    // Dovetails on a 10 mm thick board mate from either primary direction and
    // from either end of the mating board's broad face, with Fit evenly on or
    // off. The mate is always the exact complement, so the corner snap lands
    // the cut pair fitted for all four combinations.
    for (bool fitEvenly : {true, false}) {
        for (bool primaryLow : {true, false}) {
            for (bool mateLow : {true, false}) {
                wb::Document matePair;
                matePair.addFaceAndExtrude(
                    {{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}}, 0.1);
                matePair.addFaceAndExtrude(
                    {{0.5, 0.5, 0.0}, {0.51, 0.5, 0.0}, {0.51, 0.6, 0.0}, {0.5, 0.6, 0.0}}, 0.1);
                const auto pairCamera = [](const wb::Vec3& target, double yaw, double ortho) {
                    Camera viewCamera;
                    viewCamera.setViewport(1000, 800);
                    CameraView view;
                    view.target = target;
                    view.distance = 1.0;
                    view.yaw = yaw;
                    view.pitch = 0.0;
                    view.orthoHeight = ortho;
                    view.orthographic = true;
                    check(viewCamera.setView(view), "the dovetail mate pair camera is set");
                    return viewCamera;
                };
                const Camera pairFront = pairCamera(wb::Vec3(0.1, 0.005, 0.05), 0.0, 0.2);
                const Camera pairBack =
                    pairCamera(wb::Vec3(0.5, 0.55, 0.05), std::numbers::pi, 0.2);
                wb::JointTool pairJoint(matePair);
                pairJoint.setFamily(wb::JointFamily::ThroughDovetail);
                check(pairJoint.previewPattern(4, 0.008, 0.005, 10.0, 0.010, fitEvenly),
                      "the 4-dovetail mate pair settings are taken");
                const wb::Vec3 primaryPoint = primaryLow ? wb::Vec3(0.1, 0.001, 0.05)
                                                         : wb::Vec3(0.1, 0.009, 0.05);
                const wb::InferQuery primaryQuery =
                    queryAt(pairFront, matePair, primaryPoint, 6.0);
                pairJoint.hover(primaryQuery);
                check(pairJoint.click(primaryQuery),
                      "the first piece takes its 4 dovetails in either direction");
                pairJoint.setMateMode(true);
                const wb::Vec3 matePoint =
                    mateLow ? wb::Vec3(0.5, 0.501, 0.05) : wb::Vec3(0.5, 0.599, 0.05);
                const wb::InferQuery mateQuery = queryAt(pairBack, matePair, matePoint, 6.0);
                pairJoint.hover(mateQuery);
                check(pairJoint.patternPolygons().size() == 5,
                      "the mate preview has the five complementary gaps at either end");
                check(pairJoint.click(mateQuery),
                      "the second piece takes the complementary dovetails at either end");
                checkValid(matePair, "after cutting both dovetail halves in either direction");

                int pairMovingStart = -1;
                for (int face = 0; face < matePair.mesh().faceCount(); ++face)
                    if (matePair.mesh().faceCenter(face).x > 0.3) {
                        pairMovingStart = face;
                        break;
                    }
                check(pairMovingStart >= 0, "the cut second piece is found");
                const std::vector<int> pairMovingFaces =
                    wb::closedSolidFacesAt(matePair.mesh(), pairMovingStart);
                int pairBaseFace = -1;
                for (int face : pairMovingFaces) {
                    const wb::Vec3 normal = matePair.mesh().faceNormal(face);
                    const wb::Vec3 centre = matePair.mesh().faceCenter(face);
                    if (normal.x > 0.99 && centre.x > 0.505) {
                        pairBaseFace = face;
                        break;
                    }
                }
                check(pairBaseFace >= 0, "the cut second piece has a visible broad face");
                const Camera pairMoveCamera =
                    pairCamera(wb::Vec3(0.3, 0.25, 0.05), -0.8, 0.4);
                wb::MoveTool pairMove(matePair);
                pairMove.activate();
                pairMove.setSelection(pairMovingFaces);
                const wb::Vec3 pairBasePoint = matePair.mesh().faceCenter(pairBaseFace);
                pairMove.hover(queryAt(pairMoveCamera, matePair, pairBasePoint, 6.0));
                check(!pairMove.click(queryAt(pairMoveCamera, matePair, pairBasePoint, 6.0)),
                      "the cut second piece base is set");
                const wb::Vec3 pairTarget(0.1, 0.005, 0.05);
                pairMove.hover(queryAt(pairMoveCamera, matePair, pairTarget, 6.0));
                check(pairMove.boardSnap().valid &&
                          pairMove.boardSnap().kind == wb::BoardSnapKind::Corner,
                      "the complementary 4-dovetail pair offers the corner snap in either direction");
                check(pairMove.click(queryAt(pairMoveCamera, matePair, pairTarget, 6.0)),
                      "the complementary 4-dovetail move commits");
                wb::Vec3 pairLow(1e9);
                wb::Vec3 pairHigh(-1e9);
                for (int face : wb::closedSolidFacesAt(matePair.mesh(), pairMovingStart))
                    for (int vertex : matePair.mesh().faceLoop(face)) {
                        const wb::Vec3& point = matePair.mesh().vertices()[vertex].position;
                        for (int axis = 0; axis < 3; ++axis) {
                            pairLow[axis] = std::min(pairLow[axis], point[axis]);
                            pairHigh[axis] = std::max(pairHigh[axis], point[axis]);
                        }
                    }
                const double mateLowY = mateLow ? 0.0 : -0.09;
                const double mateHighY = mateLow ? 0.1 : 0.01;
                check(near(pairLow.x, 0.09, 1e-6) && near(pairHigh.x, 0.1, 1e-6) &&
                          near(pairLow.y, mateLowY, 1e-6) && near(pairHigh.y, mateHighY, 1e-6) &&
                          near(pairLow.z, 0.0, 1e-6) && near(pairHigh.z, 0.1, 1e-6),
                      "the complementary 4-dovetail pair lands fitted in the corner");
                int pairTargetFace = -1;
                for (int face = 0; face < matePair.mesh().faceCount(); ++face) {
                    const wb::Vec3 normal = matePair.mesh().faceNormal(face);
                    const wb::Vec3 centre = matePair.mesh().faceCenter(face);
                    if (normal.x < -0.99 && std::abs(centre.x) < 1e-6) {
                        pairTargetFace = face;
                        break;
                    }
                }
                check(pairTargetFace >= 0, "the cut first piece keeps its far end face");
                if (pairTargetFace >= 0)
                    checkFittedJointSeam(matePair, pairTargetFace, pairMovingStart, 0.1, 0.0,
                                         0.01, 0.0, 0.1,
                                         "for the 4-dovetail mate pair");
                checkValid(matePair, "after snapping the complementary 4-dovetail pair");
                check(matePair.undo(), "the complementary 4-dovetail move is one undo step");

                // Moving the stopped-socket first board onto the through-cut
                // second board must offer the fitted corner snap too.
                int pairFirstStart = -1;
                for (int face = 0; face < matePair.mesh().faceCount(); ++face)
                    if (matePair.mesh().faceCenter(face).x < 0.2) {
                        pairFirstStart = face;
                        break;
                    }
                check(pairFirstStart >= 0, "the cut first piece is found");
                const std::vector<int> pairFirstFaces =
                    wb::closedSolidFacesAt(matePair.mesh(), pairFirstStart);
                int pairFirstBase = -1;
                for (int face : pairFirstFaces) {
                    const wb::Vec3 normal = matePair.mesh().faceNormal(face);
                    const wb::Vec3 centre = matePair.mesh().faceCenter(face);
                    if (normal.y < -0.99 && std::abs(centre.y) < 1e-6) {
                        pairFirstBase = face;
                        break;
                    }
                }
                check(pairFirstBase >= 0, "the cut first piece has a visible broad face");
                wb::MoveTool firstMove(matePair);
                firstMove.activate();
                firstMove.setSelection(pairFirstFaces);
                const wb::Vec3 firstBasePoint = matePair.mesh().faceCenter(pairFirstBase);
                firstMove.hover(queryAt(pairMoveCamera, matePair, firstBasePoint, 6.0));
                check(!firstMove.click(queryAt(pairMoveCamera, matePair, firstBasePoint, 6.0)),
                      "the cut first piece base is set");
                const wb::Vec3 reverseTarget(0.51, mateLow ? 0.5 : 0.6, 0.05);
                firstMove.hover(queryAt(pairMoveCamera, matePair, reverseTarget, 6.0));
                check(firstMove.boardSnap().valid &&
                          firstMove.boardSnap().kind == wb::BoardSnapKind::Corner,
                      "the complementary 4-dovetail pair offers the corner snap when the "
                      "socket board moves");
                check(firstMove.click(queryAt(pairMoveCamera, matePair, reverseTarget, 6.0)),
                      "the complementary 4-dovetail reverse move commits");
                wb::Vec3 firstLow(1e9);
                wb::Vec3 firstHigh(-1e9);
                for (int face : wb::closedSolidFacesAt(matePair.mesh(), pairFirstStart))
                    for (int vertex : matePair.mesh().faceLoop(face)) {
                        const wb::Vec3& point = matePair.mesh().vertices()[vertex].position;
                        for (int axis = 0; axis < 3; ++axis) {
                            firstLow[axis] = std::min(firstLow[axis], point[axis]);
                            firstHigh[axis] = std::max(firstHigh[axis], point[axis]);
                        }
                    }
                const double firstLowY = mateLow ? 0.5 : 0.59;
                const double firstHighY = mateLow ? 0.51 : 0.6;
                check(near(firstLow.x, 0.41, 1e-6) && near(firstHigh.x, 0.51, 1e-6) &&
                          near(firstLow.y, firstLowY, 1e-6) &&
                          near(firstHigh.y, firstHighY, 1e-6) &&
                          near(firstLow.z, 0.0, 1e-6) && near(firstHigh.z, 0.1, 1e-6),
                      "the reverse 4-dovetail move lands fitted in the corner");
                checkValid(matePair, "after snapping the reverse 4-dovetail pair");
                check(matePair.undo(), "the reverse 4-dovetail move is one undo step");
            }
        }
    }

    // A custom dovetail row that exactly fills the face between its two far
    // flares has no edge pin and cannot be cut cleanly: it must be refused
    // with a message, not abort the process in std::clamp.
    {
        wb::Document exactFit;
        exactFit.addFaceAndExtrude(
            {{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}}, 0.1);
        Camera exactCamera;
        exactCamera.setViewport(1000, 800);
        CameraView exactView;
        exactView.target = wb::Vec3(0.1, 0.005, 0.05);
        exactView.distance = 1.0;
        exactView.yaw = 0.0;
        exactView.pitch = 0.0;
        exactView.orthoHeight = 0.2;
        exactView.orthographic = true;
        check(exactCamera.setView(exactView), "the exact-fit dovetail camera is set");
        wb::JointTool exactJoint(exactFit);
        exactJoint.setFamily(wb::JointFamily::ThroughDovetail);
        check(exactJoint.previewPattern(4, 0.002, 0.024, 45.0, 0.010, false),
              "the exact-fit 45 degree dovetail settings are taken");
        exactJoint.hover(queryAt(exactCamera, exactFit, wb::Vec3(0.1, 0.001, 0.05), 6.0));
        check(exactJoint.patternPolygons().empty(),
              "an exact-fit custom dovetail row with no edge pin is refused");
        check(std::string(exactJoint.prompt(wb::Unit::Millimeter).text).find("refused") !=
                  std::string::npos,
              "the exact-fit dovetail row reports a refusal");
    }

    // A custom dovetail row whose one far flare touches the face edge still
    // cuts, and its mate cuts the triangular end gap instead of refusing.
    {
        wb::Document edgeTouch;
        edgeTouch.addFaceAndExtrude(
            {{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}}, 0.1);
        edgeTouch.addFaceAndExtrude(
            {{0.5, 0.5, 0.0}, {0.51, 0.5, 0.0}, {0.51, 0.6, 0.0}, {0.5, 0.6, 0.0}}, 0.1);
        const auto edgeCamera = [](const wb::Vec3& target, double yaw) {
            Camera viewCamera;
            viewCamera.setViewport(1000, 800);
            CameraView view;
            view.target = target;
            view.distance = 1.0;
            view.yaw = yaw;
            view.pitch = 0.0;
            view.orthoHeight = 0.2;
            view.orthographic = true;
            check(viewCamera.setView(view), "the edge-touch dovetail camera is set");
            return viewCamera;
        };
        const Camera edgeFront = edgeCamera(wb::Vec3(0.1, 0.005, 0.05), 0.0);
        const Camera edgeBack = edgeCamera(wb::Vec3(0.5, 0.55, 0.05), std::numbers::pi);
        wb::JointTool edgeJoint(edgeTouch);
        edgeJoint.setFamily(wb::JointFamily::ThroughDovetail);
        check(edgeJoint.previewPattern(4, 0.008, 0.005, 10.0, 0.010, false),
              "the edge-touch custom dovetail settings are taken");
        const wb::InferQuery edgePrimary =
            queryAt(edgeFront, edgeTouch, wb::Vec3(0.1, 0.001, 0.02), 6.0);
        edgeJoint.hover(edgePrimary);
        check(edgeJoint.patternPolygons().size() == 4,
              "the row pushed to the face edge still shows four sockets");
        check(edgeJoint.click(edgePrimary), "the edge-touch dovetail row cuts");
        edgeJoint.setMateMode(true);
        const wb::InferQuery edgeMate =
            queryAt(edgeBack, edgeTouch, wb::Vec3(0.5, 0.501, 0.05), 6.0);
        edgeJoint.hover(edgeMate);
        check(edgeJoint.patternPolygons().size() == 5,
              "the mate preview includes the triangular edge gap");
        check(edgeJoint.click(edgeMate), "the edge-touch mate cut succeeds");
        checkValid(edgeTouch, "after cutting an edge-touch dovetail pair");

        int edgeMovingStart = -1;
        for (int face = 0; face < edgeTouch.mesh().faceCount(); ++face)
            if (edgeTouch.mesh().faceCenter(face).x > 0.3) {
                edgeMovingStart = face;
                break;
            }
        check(edgeMovingStart >= 0, "the edge-touch second piece is found");
        const std::vector<int> edgeMovingFaces =
            wb::closedSolidFacesAt(edgeTouch.mesh(), edgeMovingStart);
        int edgeBaseFace = -1;
        for (int face : edgeMovingFaces) {
            const wb::Vec3 normal = edgeTouch.mesh().faceNormal(face);
            const wb::Vec3 centre = edgeTouch.mesh().faceCenter(face);
            if (normal.x > 0.99 && centre.x > 0.505) {
                edgeBaseFace = face;
                break;
            }
        }
        check(edgeBaseFace >= 0, "the edge-touch second piece has a visible broad face");
        const Camera edgeMoveCamera = edgeCamera(wb::Vec3(0.3, 0.25, 0.05), -0.8);
        wb::MoveTool edgeMove(edgeTouch);
        edgeMove.activate();
        edgeMove.setSelection(edgeMovingFaces);
        const wb::Vec3 edgeBasePoint = edgeTouch.mesh().faceCenter(edgeBaseFace);
        edgeMove.hover(queryAt(edgeMoveCamera, edgeTouch, edgeBasePoint, 6.0));
        check(!edgeMove.click(queryAt(edgeMoveCamera, edgeTouch, edgeBasePoint, 6.0)),
              "the edge-touch second piece base is set");
        const wb::Vec3 edgeTarget(0.1, 0.005, 0.05);
        edgeMove.hover(queryAt(edgeMoveCamera, edgeTouch, edgeTarget, 6.0));
        check(edgeMove.boardSnap().valid &&
                  edgeMove.boardSnap().kind == wb::BoardSnapKind::Corner,
              "the edge-touch dovetail pair offers the corner snap");
        check(edgeMove.click(queryAt(edgeMoveCamera, edgeTouch, edgeTarget, 6.0)),
              "the edge-touch corner move commits");
        wb::Vec3 edgeLow(1e9);
        wb::Vec3 edgeHigh(-1e9);
        for (int face : wb::closedSolidFacesAt(edgeTouch.mesh(), edgeMovingStart))
            for (int vertex : edgeTouch.mesh().faceLoop(face)) {
                const wb::Vec3& point = edgeTouch.mesh().vertices()[vertex].position;
                for (int axis = 0; axis < 3; ++axis) {
                    edgeLow[axis] = std::min(edgeLow[axis], point[axis]);
                    edgeHigh[axis] = std::max(edgeHigh[axis], point[axis]);
                }
            }
        check(near(edgeLow.x, 0.09, 1e-6) && near(edgeHigh.x, 0.1, 1e-6) &&
                  near(edgeLow.y, 0.0, 1e-6) && near(edgeHigh.y, 0.1, 1e-6) &&
                  near(edgeLow.z, 0.0, 1e-6) && near(edgeHigh.z, 0.1, 1e-6),
              "the edge-touch board lands fitted in the corner");
        int edgeTargetFace = -1;
        for (int face = 0; face < edgeTouch.mesh().faceCount(); ++face) {
            const wb::Vec3 normal = edgeTouch.mesh().faceNormal(face);
            const wb::Vec3 centre = edgeTouch.mesh().faceCenter(face);
            if (normal.x < -0.99 && std::abs(centre.x) < 1e-6) {
                edgeTargetFace = face;
                break;
            }
        }
        check(edgeTargetFace >= 0, "the edge-touch first piece keeps its far end face");
        if (edgeTargetFace >= 0)
            checkFittedJointSeam(edgeTouch, edgeTargetFace, edgeMovingStart, 0.1, 0.0, 0.01,
                                 0.0, 0.1, "for the edge-touch dovetail pair");
        checkValid(edgeTouch, "after snapping the edge-touch dovetail pair");
    }

    // Three custom dovetails cut one at a time (count 1, Fit evenly off) at
    // 45 degrees. The repeated slanted walls must not fool board recognition
    // into a 45-degree frame, and the corner snap must seat the mate pair.
    {
        wb::Document sequence;
        sequence.addFaceAndExtrude(
            {{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}}, 0.1);
        sequence.addFaceAndExtrude(
            {{0.5, 0.5, 0.0}, {0.51, 0.5, 0.0}, {0.51, 0.6, 0.0}, {0.5, 0.6, 0.0}}, 0.1);
        const auto sequenceCamera = [](const wb::Vec3& target, double yaw) {
            Camera viewCamera;
            viewCamera.setViewport(1000, 800);
            CameraView view;
            view.target = target;
            view.distance = 1.0;
            view.yaw = yaw;
            view.pitch = 0.0;
            view.orthoHeight = 0.2;
            view.orthographic = true;
            check(viewCamera.setView(view), "the sequential dovetail camera is set");
            return viewCamera;
        };
        const Camera sequenceFront = sequenceCamera(wb::Vec3(0.1, 0.005, 0.05), 0.0);
        const Camera sequenceBack =
            sequenceCamera(wb::Vec3(0.5, 0.55, 0.05), std::numbers::pi);
        wb::JointTool sequenceJoint(sequence);
        sequenceJoint.setFamily(wb::JointFamily::ThroughDovetail);
        check(sequenceJoint.previewPattern(1, 0.008, 0.005, 45.0, 0.010, false),
              "the single-dovetail settings are taken");
        for (double z : {0.02, 0.05, 0.08}) {
            const wb::InferQuery primary = queryAt(sequenceFront, sequence, wb::Vec3(0.1, 0.001, z), 6.0);
            sequenceJoint.hover(primary);
            check(sequenceJoint.click(primary), "a single dovetail cut is added to the face");
        }
        checkValid(sequence, "after cutting three single dovetails");
        sequenceJoint.setMateMode(true);
        const wb::InferQuery sequenceMate =
            queryAt(sequenceBack, sequence, wb::Vec3(0.5, 0.501, 0.05), 6.0);
        sequenceJoint.hover(sequenceMate);
        check(sequenceJoint.patternPolygons().size() == 4,
              "the mate of three single dovetails shows the four gaps");
        check(sequenceJoint.click(sequenceMate), "the mate of three single dovetails cuts");
        checkValid(sequence, "after cutting the mate of three single dovetails");

        int sequenceMovingStart = -1;
        for (int face = 0; face < sequence.mesh().faceCount(); ++face)
            if (sequence.mesh().faceCenter(face).x > 0.3) {
                sequenceMovingStart = face;
                break;
            }
        check(sequenceMovingStart >= 0, "the sequential second piece is found");
        const std::vector<int> sequenceMovingFaces =
            wb::closedSolidFacesAt(sequence.mesh(), sequenceMovingStart);
        int sequenceBaseFace = -1;
        for (int face : sequenceMovingFaces) {
            const wb::Vec3 normal = sequence.mesh().faceNormal(face);
            const wb::Vec3 centre = sequence.mesh().faceCenter(face);
            if (normal.x > 0.99 && centre.x > 0.505) {
                sequenceBaseFace = face;
                break;
            }
        }
        check(sequenceBaseFace >= 0, "the sequential second piece has a visible broad face");
        const Camera sequenceMoveCamera =
            sequenceCamera(wb::Vec3(0.3, 0.25, 0.05), -0.8);
        wb::MoveTool sequenceMove(sequence);
        sequenceMove.activate();
        sequenceMove.setSelection(sequenceMovingFaces);
        const wb::Vec3 sequenceBasePoint = sequence.mesh().faceCenter(sequenceBaseFace);
        sequenceMove.hover(queryAt(sequenceMoveCamera, sequence, sequenceBasePoint, 6.0));
        check(!sequenceMove.click(queryAt(sequenceMoveCamera, sequence, sequenceBasePoint, 6.0)),
              "the sequential second piece base is set");
        const wb::Vec3 sequenceTarget(0.1, 0.005, 0.05);
        sequenceMove.hover(queryAt(sequenceMoveCamera, sequence, sequenceTarget, 6.0));
        check(sequenceMove.boardSnap().valid &&
                  sequenceMove.boardSnap().kind == wb::BoardSnapKind::Corner,
              "the three single-dovetail pair offers the corner snap");
        check(sequenceMove.click(queryAt(sequenceMoveCamera, sequence, sequenceTarget, 6.0)),
              "the sequential corner move commits");
        wb::Vec3 sequenceLow(1e9);
        wb::Vec3 sequenceHigh(-1e9);
        for (int face : wb::closedSolidFacesAt(sequence.mesh(), sequenceMovingStart))
            for (int vertex : sequence.mesh().faceLoop(face)) {
                const wb::Vec3& point = sequence.mesh().vertices()[vertex].position;
                for (int axis = 0; axis < 3; ++axis) {
                    sequenceLow[axis] = std::min(sequenceLow[axis], point[axis]);
                    sequenceHigh[axis] = std::max(sequenceHigh[axis], point[axis]);
                }
            }
        check(near(sequenceLow.x, 0.09, 1e-6) && near(sequenceHigh.x, 0.1, 1e-6) &&
                  near(sequenceLow.y, 0.0, 1e-6) && near(sequenceHigh.y, 0.1, 1e-6) &&
                  near(sequenceLow.z, 0.0, 1e-6) && near(sequenceHigh.z, 0.1, 1e-6),
              "the three single-dovetail board lands fitted in the corner");
        int sequenceTargetFace = -1;
        for (int face = 0; face < sequence.mesh().faceCount(); ++face) {
            const wb::Vec3 normal = sequence.mesh().faceNormal(face);
            const wb::Vec3 centre = sequence.mesh().faceCenter(face);
            if (normal.x < -0.99 && std::abs(centre.x) < 1e-6) {
                sequenceTargetFace = face;
                break;
            }
        }
        check(sequenceTargetFace >= 0, "the sequential first piece keeps its far end face");
        if (sequenceTargetFace >= 0)
            checkFittedJointSeam(sequence, sequenceTargetFace, sequenceMovingStart, 0.1, 0.0, 0.01,
                                 0.0, 0.1, "for the three single-dovetail pair");
        checkValid(sequence, "after snapping the three single-dovetail pair");
    }

    // The corner snap also triggers from over the target's cut end face when
    // the view is zoomed in so much that the face middle is more than 24 px
    // from the corner edge: the pointer no longer has to sit on that edge.
    {
        wb::Document zoomed;
        zoomed.addFaceAndExtrude(
            {{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}}, 0.1);
        zoomed.addFaceAndExtrude(
            {{0.5, 0.5, 0.0}, {0.51, 0.5, 0.0}, {0.51, 0.6, 0.0}, {0.5, 0.6, 0.0}}, 0.1);
        const auto zoomCamera = [](const wb::Vec3& target, double yaw, double ortho) {
            Camera viewCamera;
            viewCamera.setViewport(1000, 800);
            CameraView view;
            view.target = target;
            view.distance = 1.0;
            view.yaw = yaw;
            view.pitch = 0.0;
            view.orthoHeight = ortho;
            view.orthographic = true;
            check(viewCamera.setView(view), "the zoomed corner camera is set");
            return viewCamera;
        };
        const Camera zoomFront = zoomCamera(wb::Vec3(0.1, 0.005, 0.05), 0.0, 0.2);
        const Camera zoomBack = zoomCamera(wb::Vec3(0.5, 0.55, 0.05), std::numbers::pi, 0.2);
        wb::JointTool zoomJoint(zoomed);
        zoomJoint.setFamily(wb::JointFamily::ThroughDovetail);
        zoomJoint.previewPattern(4, 0.008, 0.005, 10.0, 0.010, true);
        const wb::InferQuery zoomPrimary =
            queryAt(zoomFront, zoomed, wb::Vec3(0.1, 0.001, 0.05), 6.0);
        zoomJoint.hover(zoomPrimary);
        check(zoomJoint.click(zoomPrimary), "the zoomed pair takes its primary dovetails");
        zoomJoint.setMateMode(true);
        const wb::InferQuery zoomMate =
            queryAt(zoomBack, zoomed, wb::Vec3(0.5, 0.501, 0.05), 6.0);
        zoomJoint.hover(zoomMate);
        check(zoomJoint.click(zoomMate), "the zoomed pair takes its mate dovetails");
        checkValid(zoomed, "after cutting the zoomed dovetail pair");
        int zoomMovingStart = -1;
        for (int face = 0; face < zoomed.mesh().faceCount(); ++face)
            if (zoomed.mesh().faceCenter(face).x > 0.3) {
                zoomMovingStart = face;
                break;
            }
        check(zoomMovingStart >= 0, "the zoomed second piece is found");
        const std::vector<int> zoomMovingFaces =
            wb::closedSolidFacesAt(zoomed.mesh(), zoomMovingStart);
        int zoomBaseFace = -1;
        for (int face : zoomMovingFaces) {
            const wb::Vec3 normal = zoomed.mesh().faceNormal(face);
            const wb::Vec3 centre = zoomed.mesh().faceCenter(face);
            if (normal.x > 0.99 && centre.x > 0.505) {
                zoomBaseFace = face;
                break;
            }
        }
        check(zoomBaseFace >= 0, "the zoomed second piece has a visible broad face");
        const Camera zoomMoveCamera =
            zoomCamera(wb::Vec3(0.1, 0.005, 0.05), -0.8, 0.10);
        wb::MoveTool zoomMove(zoomed);
        zoomMove.activate();
        zoomMove.setSelection(zoomMovingFaces);
        const wb::Vec3 zoomBasePoint = zoomed.mesh().faceCenter(zoomBaseFace);
        zoomMove.hover(queryAt(zoomMoveCamera, zoomed, zoomBasePoint, 6.0));
        check(!zoomMove.click(queryAt(zoomMoveCamera, zoomed, zoomBasePoint, 6.0)),
              "the zoomed second piece base is set");
        const wb::Vec3 zoomTarget(0.1, 0.005, 0.05);
        const wb::InferQuery zoomTargetQuery =
            queryAt(zoomMoveCamera, zoomed, zoomTarget, 6.0);
        zoomMove.hover(zoomTargetQuery);
        check(zoomMove.boardSnap().valid &&
                  zoomMove.boardSnap().kind == wb::BoardSnapKind::Corner,
              "the corner snap triggers from over the target end face at close zoom");
        glm::dvec2 zoomAnchorScreen{0.0};
        check(zoomMoveCamera.project(zoomMove.boardSnap().anchor, zoomAnchorScreen),
              "the corner edge anchor projects at close zoom");
        check(glm::distance(zoomAnchorScreen, zoomTargetQuery.screen) > 24.0,
              "the cursor is more than 24 px from the corner edge at close zoom");
        check(zoomMove.click(zoomTargetQuery), "the zoomed corner move commits");
        wb::Vec3 zoomLow(1e9);
        wb::Vec3 zoomHigh(-1e9);
        for (int face : wb::closedSolidFacesAt(zoomed.mesh(), zoomMovingStart))
            for (int vertex : zoomed.mesh().faceLoop(face)) {
                const wb::Vec3& point = zoomed.mesh().vertices()[vertex].position;
                for (int axis = 0; axis < 3; ++axis) {
                    zoomLow[axis] = std::min(zoomLow[axis], point[axis]);
                    zoomHigh[axis] = std::max(zoomHigh[axis], point[axis]);
                }
            }
        check(near(zoomLow.x, 0.09, 1e-6) && near(zoomHigh.x, 0.1, 1e-6) &&
                  near(zoomLow.y, 0.0, 1e-6) && near(zoomHigh.y, 0.1, 1e-6) &&
                  near(zoomLow.z, 0.0, 1e-6) && near(zoomHigh.z, 0.1, 1e-6),
              "the zoomed corner board lands fitted in the corner");
        checkValid(zoomed, "after the zoomed corner move");
        check(zoomed.undo(), "the zoomed corner move is one undo step");
    }

    // Away from the other board, dragging is still free.
    {
        document.clearHistory();
        wb::MoveTool move(document);
        startDrag(move);
        const wb::Vec3 farPoint(0.3, 2.0, 0.0);
        move.hover(queryAt(camera, document, farPoint));
        check(!move.boardSnap().valid, "far from another board the drag is free");
        check(move.click(queryAt(camera, document, farPoint)), "the free move commits");
        wb::Vec3 low;
        wb::Vec3 high;
        groupBounds(document, moving, low, high);
        check(!near(low.y, 0.55, 1e-6), "the free move actually moved the board");
        check(document.undo(), "the free move is one undo step");
    }

    // Grouped non-board solids and open geometry keep their ordinary behaviour.
    {
        wb::Document other;
        Camera otherCamera = testCamera();
        other.addBoard(wb::Vec3(0.0, 0.0, 0.0), 1.0, 0.05, 0.10, "Target");
        check(other.addFace({wb::Vec3(2.0, 0.0, 0.0), wb::Vec3(3.0, 0.0, 0.0),
                             wb::Vec3(3.0, 0.5, 0.0), wb::Vec3(2.0, 0.5, 0.0)}),
              "the non-board panel is drawn");
        const int panel = other.createGroup({0}, "Panel");
        check(panel > 0 && !wb::boardShapeForGroup(other, panel).valid,
              "a grouped flat panel is not recognised as a board");
        check(!wb::boardShapeForSelection(other, {0}).valid,
              "open geometry is not recognised as a board");
        wb::MoveTool plain(other);
        plain.activate();
        plain.setSelection({0});
        const wb::Vec3 panelPoint(2.5, 0.25, 0.0);
        plain.hover(queryAt(otherCamera, other, panelPoint));
        check(!plain.click(queryAt(otherCamera, other, panelPoint)), "the panel base is set");
        plain.hover(queryAt(otherCamera, other, wb::Vec3(1.0, 0.05, 0.025)));
        check(!plain.boardSnap().valid, "a grouped panel does not board-snap");
    }

    // Corner seating: a board turned upright around the shared width axis lands
    // at the target's end with each end face flush to the other's outer face.
    {
        wb::Document corner;
        Camera cornerCamera = testCamera();
        const int cornerTarget =
            corner.addBoard(wb::Vec3(0.0, 0.0, 0.0), 1.0, 0.05, 0.10, "Target");
        const int cornerMoving =
            corner.addBoard(wb::Vec3(0.3, 0.55, 0.5), 0.6, 0.05, 0.10, "Moving");
        wb::Vec3 targetLowBefore;
        wb::Vec3 targetHighBefore;
        groupBounds(corner, cornerTarget, targetLowBefore, targetHighBefore);
        std::vector<int> vertices;
        for (int face : groupFaces(corner, cornerMoving)) {
            for (int vertex : corner.mesh().faceLoop(face)) {
                if (std::find(vertices.begin(), vertices.end(), vertex) == vertices.end())
                    vertices.push_back(vertex);
            }
        }
        const wb::BoardShape beforeTurn = wb::boardShapeForGroup(corner, cornerMoving);
        check(beforeTurn.valid, "the moving board is recognised before turning");
        check(corner.rotateVertices(vertices, beforeTurn.center, wb::Vec3(0.0, 1.0, 0.0),
                                    std::numbers::pi * 0.5),
              "the moving board is turned upright");
        wb::MoveTool move(corner);
        move.activate();
        move.setSelection(groupFaces(corner, cornerMoving));
        move.hover(queryAt(cornerCamera, corner, beforeTurn.center));
        check(!move.click(queryAt(cornerCamera, corner, beforeTurn.center)),
              "the upright board base is set");
        const wb::Vec3 targetCorner(1.0, 0.05, 0.01);
        move.hover(queryAt(cornerCamera, corner, targetCorner));
        check(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::Corner &&
                  move.boardSnap().targetGroup == cornerTarget,
              "a board turned upright offers the corner-joint candidate");
        check(move.click(queryAt(cornerCamera, corner, targetCorner)),
              "the corner move commits");
        wb::Vec3 low;
        wb::Vec3 high;
        groupBounds(corner, cornerMoving, low, high);
        check(near(low.x, 0.95, 1e-6) && near(high.x, 1.0, 1e-6) && near(low.y, 0.0, 1e-6) &&
                  near(high.y, 0.1, 1e-6) && near(low.z, 0.0, 1e-6) &&
                  near(high.z, 0.6, 1e-6),
              "the upright board seats into the corner");
        wb::Vec3 targetLowAfter;
        wb::Vec3 targetHighAfter;
        groupBounds(corner, cornerTarget, targetLowAfter, targetHighAfter);
        check(near(targetLowAfter.x, targetLowBefore.x) &&
                  near(targetHighAfter.x, targetHighBefore.x) &&
                  near(targetHighAfter.z, targetHighBefore.z),
              "corner seating leaves the target board alone");
        checkValid(corner, "after a corner-joint board move");
        check(corner.undo(), "the corner move is one undo step");
    }

    // Equal long axes: two 10 x 100 x 100 upright boards forming an L from
    // above. The second board is turned a quarter turn around Z, so both boxes
    // have equal long axes and the corner pose needs axis 0 and axis 1 read
    // either way. The corner edge is tall, so aiming anywhere along it snaps.
    {
        wb::Document equal;
        Camera equalCamera = testCamera();
        const int equalTarget =
            equal.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.1, 0.1, 0.01, "A");
        const int equalMoving =
            equal.addBoard(wb::Vec3(0.5, 0.5, 0.0), 0.1, 0.1, 0.01, "B");
        check(equalTarget > 0 && equalMoving > 0, "the two L boards are added");
        wb::Vec3 targetLowBefore;
        wb::Vec3 targetHighBefore;
        groupBounds(equal, equalTarget, targetLowBefore, targetHighBefore);
        const wb::BoardShape beforeTurn = wb::boardShapeForGroup(equal, equalMoving);
        std::vector<int> equalVertices;
        for (int face : groupFaces(equal, equalMoving)) {
            for (int vertex : equal.mesh().faceLoop(face)) {
                if (std::find(equalVertices.begin(), equalVertices.end(), vertex) ==
                    equalVertices.end())
                    equalVertices.push_back(vertex);
            }
        }
        check(equal.rotateVertices(equalVertices, beforeTurn.center, wb::Vec3(0.0, 0.0, 1.0),
                                   std::numbers::pi * 0.5),
              "the second L board turns a quarter turn");
        wb::MoveTool move(equal);
        move.activate();
        move.setSelection(groupFaces(equal, equalMoving));
        const wb::Vec3 equalBasePoint(0.55, 0.505, 0.1);
        move.hover(queryAt(equalCamera, equal, equalBasePoint));
        check(!move.click(queryAt(equalCamera, equal, equalBasePoint)),
              "the quarter-turned L board base is set");
        const wb::Vec3 targetCorner(0.1, 0.0, 0.09);
        move.hover(queryAt(equalCamera, equal, targetCorner));
        check(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::Corner &&
                  move.boardSnap().targetGroup == equalTarget,
              "equal-extent boards offer the corner snap along the tall corner edge");
        check(move.click(queryAt(equalCamera, equal, targetCorner)),
              "the equal-extent corner move commits");
        wb::Vec3 low;
        wb::Vec3 high;
        groupBounds(equal, equalMoving, low, high);
        check(near(low.x, 0.09, 1e-6) && near(high.x, 0.10, 1e-6) &&
                  near(low.y, 0.0, 1e-6) && near(high.y, 0.1, 1e-6) &&
                  near(low.z, 0.0, 1e-6) && near(high.z, 0.1, 1e-6),
              "the equal-extent board seats in the L corner");
        wb::Vec3 targetLowAfter;
        wb::Vec3 targetHighAfter;
        groupBounds(equal, equalTarget, targetLowAfter, targetHighAfter);
        check(near(targetLowAfter.x, targetLowBefore.x) &&
                  near(targetHighAfter.y, targetHighBefore.y) &&
                  near(targetHighAfter.z, targetHighBefore.z),
              "equal-extent corner seating leaves the target board alone");
        checkValid(equal, "after an equal-extent corner board move");
        check(equal.undo(), "the equal-extent corner move is one undo step");
    }

    // A rotated board keeps its principal axes: length is still the long axis.
    {
        wb::Document turned;
        const int id = turned.addBoard(wb::Vec3(0.0, 0.0, 0.0), 1.0, 0.05, 0.10, "Turning");
        std::vector<int> vertices;
        for (int face : groupFaces(turned, id)) {
            for (int vertex : turned.mesh().faceLoop(face)) {
                if (std::find(vertices.begin(), vertices.end(), vertex) == vertices.end())
                    vertices.push_back(vertex);
            }
        }
        check(turned.rotateVertices(vertices, wb::Vec3(0.0), wb::Vec3(0.0, 0.0, 1.0),
                                    std::numbers::pi * 0.5),
              "the board is turned a quarter turn");
        const wb::BoardShape turnedShape = wb::boardShapeForGroup(turned, id);
        check(turnedShape.valid && near(turnedShape.half[0], 0.5) &&
                  near(turnedShape.half[1], 0.05) && near(turnedShape.half[2], 0.025) &&
                  std::abs(turnedShape.axis[0].y) > 0.99,
              "a rotated board is recognised with its rotated principal axes");
    }
}

/// Ungrouped closed boards are picked whole by Move, Rotate and Scale unless
/// the user already selected part of that board, and Move's board snaps work
/// on ungrouped targets too. Two ungrouped cut dovetail boards, one turned a
/// quarter turn, mate end to end even when the short piece's width is longer
/// than its cut length.
void movingUngroupedBoardsAndFittingCutPieces()
{
    Camera camera = testCamera();

    // Clicking an ungrouped box-like solid with Move takes every face. A face
    // the user selected on purpose stays a face edit.
    {
        wb::Document document;
        check(document.addFaceAndExtrude(
                  {{0.0, 0.0, 0.0}, {4.0, 0.0, 0.0}, {4.0, 1.0, 0.0}, {0.0, 1.0, 0.0}},
                  0.2),
              "the ungrouped board is drawn");
        check(document.mesh().faceCount() == 6, "the ungrouped board is a six-face solid");
        const auto findTop = [&document]() {
            for (int face = 0; face < document.mesh().faceCount(); ++face)
                if (document.mesh().faceNormal(face).z > 0.9) return face;
            return -1;
        };
        int top = findTop();
        check(top >= 0, "the ungrouped board has a top face");
        const wb::Vec3 topPoint(2.0, 0.5, 0.2);

        wb::MoveTool move(document);
        move.activate();
        check(!move.click(queryAt(camera, document, topPoint)),
              "clicking the ungrouped board with Move sets its base");
        check(move.faces().size() == 6,
              "Move picks the whole ungrouped board, got " +
                  std::to_string(move.faces().size()) + " faces");
        std::vector<wb::Vec3> beforeCenters;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            beforeCenters.push_back(document.mesh().faceCenter(face));
        const wb::Vec3 base = move.base();
        const wb::InferQuery dragQuery =
            queryAt(camera, document, wb::Vec3(3.5, 2.5, 0.2));
        move.hover(dragQuery);
        const wb::Vec3 drag = move.snap().point - base;
        check(glm::length(drag) > 0.05, "the ungrouped board drags away from its start");
        check(move.click(dragQuery), "the ungrouped board move commits");
        bool movedTogether = beforeCenters.size() ==
                                 static_cast<std::size_t>(document.mesh().faceCount());
        for (int face = 0; movedTogether && face < document.mesh().faceCount(); ++face) {
            const wb::Vec3 expected =
                beforeCenters[static_cast<std::size_t>(face)] + drag;
            const wb::Vec3 actual = document.mesh().faceCenter(face);
            if (!near(actual.x, expected.x, 1e-6) || !near(actual.y, expected.y, 1e-6) ||
                !near(actual.z, expected.z, 1e-6))
                movedTogether = false;
        }
        check(movedTogether, "every face of the ungrouped board moves with the drag");
        check(near(volume(document), 4.0 * 1.0 * 0.2, 1e-9),
              "the moved ungrouped board keeps its volume");
        checkValid(document, "after moving an ungrouped board");
        check(document.undo(), "the ungrouped board move undoes");
        top = findTop();
        check(top >= 0 && near(document.mesh().faceCenter(top).x, 2.0, 1e-9),
              "undo restores the ungrouped board");

        // A single face selected on purpose stays a face edit.
        wb::MoveTool faceMove(document);
        faceMove.activate();
        faceMove.setSelection({top});
        check(!faceMove.click(queryAt(camera, document, topPoint)),
              "the explicit face selection starts its drag");
        check(faceMove.faces().size() == 1,
              "an explicit face selection is not widened to the ungrouped board");
        wb::InferQuery faceQuery =
            queryAt(camera, document, wb::Vec3(3.0, 0.5, 0.2));
        faceQuery.lockedAxis = 0;
        faceMove.hover(faceQuery);
        check(faceMove.click(faceQuery), "the explicit face move commits");
        int bottom = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).z > -0.5) continue;
            bool onGround = true;
            for (int vertex : document.mesh().faceLoop(face))
                if (std::abs(document.mesh().vertices()[vertex].position.z) > 1e-9)
                    onGround = false;
            if (onGround) bottom = face;
        }
        check(bottom >= 0 && near(document.mesh().faceCenter(bottom).x, 2.0, 1e-9) &&
                  near(document.mesh().faceCenter(bottom).y, 0.5, 1e-9),
              "the board's bottom stays planted while its top face moves");
        check(document.undo(), "the explicit face move undoes");

        wb::RotateTool rotate(document);
        rotate.activate();
        rotate.click(queryAt(camera, document, topPoint));
        check(rotate.faces().size() == 6, "Rotate picks the whole ungrouped board");
        wb::ScaleTool scale(document);
        scale.activate();
        scale.click(queryAt(camera, document, topPoint));
        check(scale.faces().size() == 6, "Scale picks the whole ungrouped board");
    }

    const auto runCutPair = [&](double targetLength, const std::string& label) {
        wb::Document document;
        check(document.addFaceAndExtrude({{0.0, 0.0, 0.0}, {0.01, 0.0, 0.0},
                                          {0.01, targetLength, 0.0}, {0.0, targetLength, 0.0}},
                                         0.1),
              label + ": the uncut target board is built");
        check(document.addFaceAndExtrude({{0.2, 0.0, 0.0}, {0.2811, 0.0, 0.0},
                                          {0.2811, 0.01, 0.0}, {0.2, 0.01, 0.0}},
                                         0.1),
              label + ": the uncut mating board is built");
        check(document.mesh().faceCount() == 12, label + ": both boards are closed solids");
        const auto viewAt = [&](const wb::Vec3& target, double yaw, double orthoHeight) {
            Camera view;
            view.setViewport(1000, 800);
            CameraView data;
            data.target = target;
            data.distance = 1.0;
            data.yaw = yaw;
            data.pitch = 0.0;
            data.orthoHeight = orthoHeight;
            data.orthographic = true;
            check(view.setView(data), label + ": the cut camera is set");
            return view;
        };
        const auto boundsOf = [&](const std::vector<int>& faces, wb::Vec3& low, wb::Vec3& high) {
            low = wb::Vec3(1e9);
            high = wb::Vec3(-1e9);
            for (int face : faces) {
                for (int vertex : document.mesh().faceLoop(face)) {
                    const wb::Vec3& point = document.mesh().vertices()[vertex].position;
                    for (int axis = 0; axis < 3; ++axis) {
                        low[axis] = std::min(low[axis], point[axis]);
                        high[axis] = std::max(high[axis], point[axis]);
                    }
                }
            }
        };

        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true),
              label + ": the dovetail pattern is configured");
        const Camera primaryCamera =
            viewAt(wb::Vec3(0.005, 0.0, 0.05), -std::numbers::pi * 0.5, 0.25);
        const wb::Vec3 primaryPoint(0.005, 0.0, 0.05);
        const double beforePrimary = volume(document);
        joint.hover(queryAt(primaryCamera, document, primaryPoint, 6.0));
        check(joint.patternPolygons().size() == 4,
              label + ": the primary end previews four sockets");
        check(joint.click(queryAt(primaryCamera, document, primaryPoint, 6.0)),
              label + ": the primary dovetails are cut");
        check(volume(document) < beforePrimary, label + ": the primary cut removes material");
        joint.setMateMode(true);
        check(joint.mateMode(), label + ": mate mode is armed");
        const Camera mateCamera = viewAt(wb::Vec3(0.2, 0.005, 0.05), std::numbers::pi, 0.25);
        const wb::Vec3 matePoint(0.2, 0.005, 0.05);
        const double afterPrimary = volume(document);
        joint.hover(queryAt(mateCamera, document, matePoint, 6.0));
        check(!joint.patternPolygons().empty(), label + ": the mate previews its complement");
        check(joint.click(queryAt(mateCamera, document, matePoint, 6.0)),
              label + ": the mating dovetails are cut");
        check(volume(document) < afterPrimary, label + ": the mate cut removes material");
        checkValid(document, label + ": after cutting both halves");

        int mateFace = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (document.mesh().faceCenter(face).x > 0.1) {
                mateFace = face;
                break;
            }
        check(mateFace >= 0, label + ": the cut mating board is found");
        std::vector<int> mateFaces = wb::closedSolidFacesAt(document.mesh(), mateFace);
        const wb::BoardShape beforeTurn = wb::boardShapeForSelection(document, mateFaces);
        check(beforeTurn.valid && mateFaces.size() > 6,
              label + ": the cut mating board is recognised as a board");
        int targetFace = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            if (document.mesh().faceCenter(face).x < 0.05) {
                targetFace = face;
                break;
            }
        check(targetFace >= 0, label + ": the cut target board is found");
        std::vector<int> targetFaces = wb::closedSolidFacesAt(document.mesh(), targetFace);
        wb::Vec3 targetLowBefore;
        wb::Vec3 targetHighBefore;
        boundsOf(targetFaces, targetLowBefore, targetHighBefore);

        std::vector<int> vertices;
        for (int face : mateFaces) {
            for (int vertex : document.mesh().faceLoop(face)) {
                if (std::find(vertices.begin(), vertices.end(), vertex) == vertices.end())
                    vertices.push_back(vertex);
            }
        }
        check(document.rotateVertices(vertices, beforeTurn.center, wb::Vec3(0.0, 0.0, 1.0),
                                      -std::numbers::pi * 0.5),
              label + ": the cut mating board turns a quarter turn");
        checkValid(document, label + ": after turning the mating board");
        mateFaces = wb::closedSolidFacesAt(document.mesh(), mateFace);
        check(mateFaces.size() > 6, label + ": the turned board stays one closed solid");
        wb::Vec3 mateLowBefore;
        wb::Vec3 mateHighBefore;
        boundsOf(mateFaces, mateLowBefore, mateHighBefore);

        int clickFace = -1;
        for (int face : mateFaces)
            if (document.mesh().faceNormal(face).x > 0.99) {
                clickFace = face;
                break;
            }
        check(clickFace >= 0, label + ": the turned board has a visible +X face");
        const wb::Vec3 clickPoint = document.mesh().faceCenter(clickFace);

        Camera moveCamera = viewAt(wb::Vec3(0.12, 0.0, 0.05), -0.8, 0.45);
        wb::MoveTool move(document);
        move.activate();
        check(!move.click(queryAt(moveCamera, document, clickPoint, 6.0)),
              label + ": clicking the turned ungrouped board sets its base");
        check(move.faces().size() == mateFaces.size(),
              label + ": Move picks the whole ungrouped cut board");
        const wb::Vec3 targetEnd(0.005, 0.0, 0.05);
        const wb::Vec3 movingCutCenter(0.5 * (mateLowBefore.x + mateHighBefore.x),
                                       mateHighBefore.y,
                                       0.5 * (mateLowBefore.z + mateHighBefore.z));
        const wb::Vec3 rawDelta =
            targetEnd - movingCutCenter + wb::Vec3(0.002, 0.003, 0.0);
        const wb::Vec3 cursor = clickPoint + rawDelta;
        move.hover(queryAt(moveCamera, document, cursor, 6.0));
        check(move.boardSnap().valid &&
                  move.boardSnap().kind == wb::BoardSnapKind::EndToEnd &&
                  move.boardSnap().targetGroup == -1,
              label + ": the ungrouped cut edges offer an end-to-end snap");
        check(near(move.boardSnap().anchor.x, targetEnd.x, 1e-5) &&
                  near(move.boardSnap().anchor.y, targetEnd.y, 1e-5) &&
                  near(move.boardSnap().anchor.z, targetEnd.z, 1e-5),
              label + ": the snap anchor is the target's cut end centre");
        check(move.click(queryAt(moveCamera, document, cursor, 6.0)),
              label + ": the snapped cut-board move commits");
        wb::Vec3 mateLowAfter;
        wb::Vec3 mateHighAfter;
        boundsOf(wb::closedSolidFacesAt(document.mesh(), mateFace), mateLowAfter, mateHighAfter);
        // The cut boards overlap by the depth of the mating strip (the target
        // board thickness, 10 mm) so each piece's pins fill the other's
        // sockets instead of butting on their bounding end planes.
        check(near(mateLowAfter.x, 0.0, 1e-5) && near(mateHighAfter.x, 0.01, 1e-5) &&
                  near(mateLowAfter.y, 0.010 - 0.0811, 1e-5) &&
                  near(mateHighAfter.y, 0.010, 1e-5) && near(mateLowAfter.z, 0.0, 1e-5) &&
                  near(mateHighAfter.z, 0.1, 1e-5),
              label + ": the rotated cut board seats into the target sockets, got y " +
                  std::to_string(mateLowAfter.y) + " .. " + std::to_string(mateHighAfter.y));
        wb::Vec3 targetLowAfter;
        wb::Vec3 targetHighAfter;
        boundsOf(wb::closedSolidFacesAt(document.mesh(), targetFace), targetLowAfter,
                 targetHighAfter);
        check(near(targetLowAfter.x, targetLowBefore.x, 1e-9) &&
                  near(targetLowAfter.y, targetLowBefore.y, 1e-9) &&
                  near(targetLowAfter.z, targetLowBefore.z, 1e-9) &&
                  near(targetHighAfter.x, targetHighBefore.x, 1e-9) &&
                  near(targetHighAfter.y, targetHighBefore.y, 1e-9) &&
                  near(targetHighAfter.z, targetHighBefore.z, 1e-9),
              label + ": the cut target board stays put");
        checkValid(document, label + ": after fitting the cut boards");
        check(document.undo(), label + ": the cut-board fit is one undo step");
        wb::Vec3 mateLowUndone;
        wb::Vec3 mateHighUndone;
        boundsOf(wb::closedSolidFacesAt(document.mesh(), mateFace), mateLowUndone,
                 mateHighUndone);
        check(near(mateLowUndone.x, mateLowBefore.x, 1e-9) &&
                  near(mateHighUndone.y, mateHighBefore.y, 1e-9),
              label + ": undo puts the turned cut board back");

        // Making each cut board a component must not stop board snapping: the
        // pieces are still boards after Make Component.
        const int componentTarget =
            document.createComponent(wb::closedSolidFacesAt(document.mesh(), targetFace),
                                     "Target component");
        const int componentMate =
            document.createComponent(wb::closedSolidFacesAt(document.mesh(), mateFace),
                                     "Mate component");
        check(componentTarget > 0 && componentMate > 0,
              label + ": both cut boards become components");
        check(document.groups().empty() && document.components().size() == 2,
              label + ": the cut boards now belong to components, not groups");
        const std::vector<int> componentTargetFaces =
            wb::closedSolidFacesAt(document.mesh(), targetFace);
        const std::vector<int> componentMateFaces =
            wb::closedSolidFacesAt(document.mesh(), mateFace);
        check(wb::boardShapeForSelection(document, componentTargetFaces).valid &&
                  wb::boardShapeForSelection(document, componentMateFaces).valid,
              label + ": component cut boards are recognised as boards");
        int componentClickFace = -1;
        for (int face : componentMateFaces)
            if (document.mesh().faceNormal(face).x > 0.99) {
                componentClickFace = face;
                break;
            }
        check(componentClickFace >= 0,
              label + ": the turned component board has a visible +X face");
        const wb::Vec3 componentClickPoint =
            document.mesh().faceCenter(componentClickFace);
        wb::MoveTool componentMove(document);
        componentMove.activate();
        check(!componentMove.click(queryAt(moveCamera, document, componentClickPoint, 6.0)),
              label + ": clicking the turned component sets its base");
        check(componentMove.faces().size() == componentMateFaces.size(),
              label + ": Move picks the whole component cut board, got " +
                  std::to_string(componentMove.faces().size()));
        componentMove.hover(queryAt(moveCamera, document, componentClickPoint + rawDelta, 6.0));
        check(componentMove.boardSnap().valid &&
                  componentMove.boardSnap().kind == wb::BoardSnapKind::EndToEnd,
              label + ": component cut edges still offer an end-to-end snap, got kind " +
                  std::to_string(static_cast<int>(componentMove.boardSnap().kind)) +
                  " valid " + std::to_string(componentMove.boardSnap().valid));
        check(componentMove.click(queryAt(moveCamera, document, componentClickPoint + rawDelta,
                                          6.0)),
              label + ": the snapped component move commits");
        checkValid(document, label + ": after fitting component cut boards");
    };

    // The target is square in plan while the mating piece is a short offcut;
    // then both are the same short offcut. The second pair makes the cut end
    // distinguish itself from the longer width side.
    runCutPair(0.1, "cut pair");
    runCutPair(0.0811, "short cut pair");
}

/// Boards created with Add Board carry the board tag; making each a component
/// has to keep that tag and the board snapping working.
void groupedBoardsMadeComponentsStillSnap()
{
    wb::Document document;
    const int target = document.addBoard(wb::Vec3(0.0, 0.0, 0.0), 1.0, 0.05, 0.10, "Target");
    const int moving = document.addBoard(wb::Vec3(0.3, 0.55, 0.0), 0.6, 0.05, 0.10, "Moving");
    check(target > 0 && moving > 0, "the two boards are added");
    const auto groupFaces = [&](int groupId) {
        std::vector<int> faces;
        for (const wb::Group& group : document.groups()) {
            if (group.id != groupId) continue;
            for (int id : group.faceIds) {
                const int face = document.mesh().faceIndexById(id);
                if (face >= 0) faces.push_back(face);
            }
        }
        return faces;
    };
    const std::vector<int> targetFaces = groupFaces(target);
    const std::vector<int> movingFaces = groupFaces(moving);
    check(!targetFaces.empty() && !movingFaces.empty(), "the board groups hold their faces");
    const int componentTarget = document.createComponent(targetFaces, "Target component");
    const int componentMoving = document.createComponent(movingFaces, "Moving component");
    check(componentTarget > 0 && componentMoving > 0,
          "both boards become components");
    check(document.groups().empty() && document.components().size() == 2,
          "the boards are components now, with no groups left");
    const wb::BoardShape shape = wb::boardShapeForSelection(document, movingFaces);
    check(shape.valid, "the component board is recognised as a board");

    Camera camera = testCamera();
    const wb::Vec3 basePoint(0.3, 0.55, 0.05);
    const wb::Vec3 targetEnd(1.0, 0.05, 0.025);
    wb::MoveTool move(document);
    move.activate();
    move.setSelection(movingFaces);
    move.hover(queryAt(camera, document, basePoint));
    check(!move.click(queryAt(camera, document, basePoint)),
          "the component board base is set");
    move.hover(queryAt(camera, document, targetEnd));
    check(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::EndToEnd,
          "component boards still offer the end-to-end snap, got kind " +
              std::to_string(static_cast<int>(move.boardSnap().kind)) + " valid " +
              std::to_string(move.boardSnap().valid));
    check(move.click(queryAt(camera, document, targetEnd)),
          "the component board snap commits");
    wb::Vec3 low(1e9);
    wb::Vec3 high(-1e9);
    for (int face : movingFaces)
        for (int vertex : document.mesh().faceLoop(face)) {
            const wb::Vec3& point = document.mesh().vertices()[vertex].position;
            low = glm::min(low, point);
            high = glm::max(high, point);
        }
    check(near(low.x, 1.0, 1e-6) && near(high.x, 1.6, 1e-6) && near(low.y, 0.0, 1e-6) &&
              near(high.y, 0.1, 1e-6) && near(low.z, 0.0, 1e-6) && near(high.z, 0.05, 1e-6),
          "the component board lands exactly end to end");
    checkValid(document, "after a component board snap move");
    check(document.undo(), "the component board snap move undoes");
}

/// Two equal drawn boxes stack with one drag: ungrouped closed cubes are picked
/// whole as boards, and pointing near the target's top face centre snaps the
/// moving box centred on top of it; points far from that centre do not snap,
/// and the board snap can be turned off.
void stackingBoxesIsStraightforward()
{
    wb::Document document;
    check(document.addFaceAndExtrude(
              {{0.0, 0.0, 0.0}, {0.04, 0.0, 0.0}, {0.04, 0.04, 0.0}, {0.0, 0.04, 0.0}}, 0.04),
          "the lower 40 mm box is built");
    check(document.addFaceAndExtrude(
              {{0.2, 0.2, 0.0}, {0.24, 0.2, 0.0}, {0.24, 0.24, 0.0}, {0.2, 0.24, 0.0}}, 0.04),
          "the upper 40 mm box is built");
    check(document.mesh().faceCount() == 12, "two closed boxes, twelve faces");

    const auto boundsOf = [&](int firstFace, wb::Vec3& low, wb::Vec3& high) {
        low = wb::Vec3(1e9);
        high = wb::Vec3(-1e9);
        const std::vector<int> faces = wb::closedSolidFacesAt(document.mesh(), firstFace);
        check(faces.size() == 6, "the box is one closed solid");
        for (int face : faces) {
            for (int vertex : document.mesh().faceLoop(face)) {
                const wb::Vec3& point = document.mesh().vertices()[vertex].position;
                for (int axis = 0; axis < 3; ++axis) {
                    low[axis] = std::min(low[axis], point[axis]);
                    high[axis] = std::max(high[axis], point[axis]);
                }
            }
        }
    };

    Camera view;
    view.setViewport(1000, 800);
    CameraView data;
    data.target = wb::Vec3(0.1, 0.1, 0.04);
    data.distance = 1.0;
    data.yaw = -0.8;
    data.pitch = 0.6;
    data.orthoHeight = 0.3;
    data.orthographic = true;
    check(view.setView(data), "the stacking camera is set");

    const wb::BoardShape lower =
        wb::boardShapeForSelection(document, wb::closedSolidFacesAt(document.mesh(), 0));
    check(lower.valid && lower.groupId == -1,
          "an ungrouped cube is recognised as an ungrouped board");

    wb::MoveTool move(document);
    move.activate();
    // Pick the upper box whole by clicking its top face.
    const wb::Vec3 grab(0.22, 0.22, 0.04);
    check(!move.click(queryAt(view, document, grab, 4.0)),
          "clicking the upper box sets the move base");
    check(move.faces().size() == 6,
          "Move picks the whole ungrouped cube, got " + std::to_string(move.faces().size()) +
              " faces");

    // Board snapping can be turned off in Preferences: the same point then
    // leaves the move free.
    const wb::InferQuery centreQuery = queryAt(view, document, wb::Vec3(0.02, 0.02, 0.04), 4.0);
    move.setBoardSnapping(false);
    move.hover(centreQuery);
    check(!move.boardSnap().valid, "turning board snapping off leaves the move free");
    move.setBoardSnapping(true);

    // A point far from the face centre does not snap either: the trigger is
    // bounded so a board passing over the face does not jump into place.
    const wb::InferQuery farQuery = queryAt(view, document, wb::Vec3(0.002, 0.002, 0.04), 4.0);
    move.hover(farQuery);
    check(!move.boardSnap().valid, "a point far from the face centre does not snap");

    // Near the face centre the box stacks centred on top.
    wb::Vec3 lowerLowBefore;
    wb::Vec3 lowerHighBefore;
    boundsOf(0, lowerLowBefore, lowerHighBefore);
    move.hover(centreQuery);
    check(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::FaceToFace &&
              move.boardSnap().targetGroup == -1,
          "pointing near the lower box's top face centre offers face-to-face stacking, got kind " +
              std::to_string(static_cast<int>(move.boardSnap().kind)) + " valid " +
              std::to_string(move.boardSnap().valid));
    check(move.click(centreQuery), "the stacking move commits");

    wb::Vec3 upperLow;
    wb::Vec3 upperHigh;
    boundsOf(6, upperLow, upperHigh);
    check(near(upperLow.x, 0.0, 1e-6) && near(upperHigh.x, 0.04, 1e-6) &&
              near(upperLow.y, 0.0, 1e-6) && near(upperHigh.y, 0.04, 1e-6) &&
              near(upperLow.z, 0.04, 1e-6) && near(upperHigh.z, 0.08, 1e-6),
          "the upper box lands centred on top of the lower box");
    wb::Vec3 lowerLowAfter;
    wb::Vec3 lowerHighAfter;
    boundsOf(0, lowerLowAfter, lowerHighAfter);
    check(near(lowerLowAfter.x, lowerLowBefore.x, 1e-9) &&
              near(lowerLowAfter.z, lowerLowBefore.z, 1e-9) &&
              near(lowerHighAfter.z, lowerHighBefore.z, 1e-9),
          "stacking leaves the lower box alone");
    checkValid(document, "after stacking two boxes");
    check(document.undo(), "the stacked move is one undo step");
    wb::Vec3 undoneLow;
    wb::Vec3 undoneHigh;
    boundsOf(6, undoneLow, undoneHigh);
    check(near(undoneLow.z, 0.0, 1e-9) && near(undoneHigh.z, 0.04, 1e-9),
          "undo lifts the upper box back off the lower one");
}

/// Paint fills a whole component definition on a click outside component edit,
/// including a linked placement; inside the edit it fills only the clicked face.
void paintToolFillsWholeComponent()
{
    wb::Document document;
    Camera camera = testCamera();
    check(document.addFaceAndExtrude(
              {{-0.5, -0.5, 0.0}, {0.5, -0.5, 0.0}, {0.5, 0.5, 0.0}, {-0.5, 0.5, 0.0}},
              1.0),
          "a box is drawn for painting a component");
    std::vector<int> boxFaces;
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        boxFaces.push_back(face);
    const int component = document.createComponent(boxFaces, "Painted box");
    check(component > 0 && document.componentFaces(component).size() == boxFaces.size(),
          "the box becomes one component");

    const auto paintedEveryFace = [&document, component](wb::Material material) {
        for (int face : document.componentFaces(component)) {
            const wb::Mesh& mesh = document.mesh();
            if (material.kind == wb::Material::Kind::Finish) {
                if (mesh.faceFinish(face) != material.finish || mesh.hasFaceColor(face))
                    return false;
            } else if (material.kind == wb::Material::Kind::Color) {
                if (!mesh.hasFaceColor(face) || mesh.faceColor(face) != material.color ||
                    mesh.faceFinish(face) != wb::FaceFinish::Plain)
                    return false;
            } else if (mesh.hasFaceColor(face) ||
                       mesh.faceFinish(face) != wb::FaceFinish::Plain) {
                return false;
            }
        }
        return true;
    };

    const wb::Vec3 topCentre(0.0, 0.0, 1.0);
    wb::PaintTool paint(document);
    paint.activate();
    paint.setMaterial(wb::Material::finishOf(wb::FaceFinish::Oak));
    check(paint.click(queryAt(camera, document, topCentre)),
          "a Paint click on the component fills it");
    check(paintedEveryFace(wb::Material::finishOf(wb::FaceFinish::Oak)),
          "every face of the component takes the finish");
    check(document.undo(), "the component paint is one undo step");
    check(paintedEveryFace(wb::Material::none()),
          "undo clears every painted face of the component");

    const int copy = document.addComponentInstance(component, wb::Vec3(2.0, 0.0, 0.0));
    check(copy > 0, "a linked placement is added for painting");
    paint.setMaterial(wb::Material::finishOf(wb::FaceFinish::Brick));
    check(paint.click(queryAt(camera, document, topCentre + wb::Vec3(2.0, 0.0, 0.0))),
          "a Paint click on a linked placement fills its component");
    check(paintedEveryFace(wb::Material::finishOf(wb::FaceFinish::Brick)),
          "the linked placement paints the shared definition");
    check(document.undo() && paintedEveryFace(wb::Material::none()),
          "undo clears the placement paint too");

    // Inside a component edit, the click stays on the face under the cursor.
    const wb::InferQuery topQuery = queryAt(camera, document, topCentre);
    const int topFace = wb::pickFace(document.mesh(), camera, topQuery.screen);
    check(topFace >= 0 && document.componentIdForFace(topFace) == component,
          "the top face of the component is picked for editing");
    document.setActiveComponent(component);
    const wb::Vec3 red(0.8, 0.2, 0.2);
    paint.setMaterial(wb::Material::colorOf(red));
    check(paint.click(topQuery), "a Paint click inside the component edit fills one face");
    bool onlyTop = true;
    for (int face : document.componentFaces(component)) {
        const bool painted = document.mesh().hasFaceColor(face) &&
                             document.mesh().faceColor(face) == red;
        if ((face == topFace) != painted) onlyTop = false;
    }
    check(onlyTop, "the component edit leaves the other faces plain");
    check(document.undo() && paintedEveryFace(wb::Material::none()),
          "undo clears the single face painted in the edit");
    document.setActiveComponent(-1);

    paint.setMaterial(wb::Material::finishOf(wb::FaceFinish::Oak));
    check(paint.click(topQuery), "Oak fills the component again");
    paint.setMaterial(wb::Material::none());
    check(paint.click(topQuery), "Plain clears the whole component");
    check(paintedEveryFace(wb::Material::none()),
          "Plain leaves every face of the component bare");
}

/// A mate cut must still find a mating board that was drawn after the primary
/// dovetail pattern was cut.
void dovetailMateAfterNewBoard()
{
    wb::Document document;
    check(document.addFaceAndExtrude(
              {{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}},
              0.1),
          "the primary board is built before the pattern cut");
    const auto sideCamera = [](const wb::Vec3& target, double yaw) {
        Camera viewCamera;
        viewCamera.setViewport(1000, 800);
        CameraView view;
        view.target = target;
        view.distance = 1.0;
        view.yaw = yaw;
        view.pitch = 0.0;
        view.orthoHeight = 0.2;
        view.orthographic = true;
        check(viewCamera.setView(view), "the mate-after-add camera is set");
        return viewCamera;
    };
    wb::JointTool joint(document);
    joint.setFamily(wb::JointFamily::ThroughDovetail);
    check(joint.previewPattern(4, 0.008, 0.005, 10.0, 0.010, true),
          "the 4-dovetail settings are taken before adding the mate board");
    const wb::Vec3 primaryPoint(0.1, 0.001, 0.05);
    const Camera primaryCamera = sideCamera(wb::Vec3(0.1, 0.005, 0.05), 0.0);
    const wb::InferQuery primaryQuery = queryAt(primaryCamera, document, primaryPoint, 6.0);
    joint.hover(primaryQuery);
    check(joint.click(primaryQuery), "the primary dovetails are cut before adding the mate board");
    const double afterPrimary = volume(document);

    check(document.addFaceAndExtrude(
              {{0.5, 0.5, 0.0}, {0.51, 0.5, 0.0}, {0.51, 0.6, 0.0}, {0.5, 0.6, 0.0}},
              0.1),
          "a second board is drawn after the primary cut");
    const double beforeMate = volume(document);
    const wb::Vec3 matePoint(0.5, 0.501, 0.05);
    const Camera mateCamera = sideCamera(wb::Vec3(0.5, 0.55, 0.05), std::numbers::pi);
    const wb::InferQuery mateQuery = queryAt(mateCamera, document, matePoint, 6.0);
    joint.setMateMode(true);
    check(joint.mateMode(), "mate mode arms for the new board");
    joint.hover(mateQuery);
    check(joint.patternPolygons().size() == 5,
          "mate mode previews the complement on the board added after the cut, got " +
              std::to_string(joint.patternPolygons().size()));
    check(joint.patternFace() >= 0 &&
              document.mesh().faceCenter(joint.patternFace()).x > 0.4,
          "the mate preview targets the board added after the cut, x " +
              std::to_string(joint.patternFace() >= 0
                                 ? document.mesh().faceCenter(joint.patternFace()).x
                                 : -99.0));
    check(joint.click(mateQuery), "the board added after the cut takes the mate cut");
    checkValid(document, "after cutting a mate board added after the primary");
    const double afterMate = volume(document);
    check(afterMate < beforeMate,
          "the mate cut on the newly added board removes material (before " +
              std::to_string(beforeMate) + ", after " + std::to_string(afterMate) + ")");
    check(afterPrimary < beforeMate, "the primary cut left material removed before the mate");
}

/// Mate: click a face on the board to move, then the point on the face of the
/// other board it should lie on. The moving board lands with one face flat on
/// the clicked face and the clicked point over the clicked point.
void mateToolLaysBoardOnAFace()
{
    Camera camera = testCamera();
    wb::Document document;
    const int target = document.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.4, 0.05, 0.1, "Top");
    const int moving = document.addBoard(wb::Vec3(0.6, 0.2, 0.0), 0.3, 0.05, 0.1, "Leg");
    check(target > 0 && moving > 0, "mate: two boards are added");
    const auto groupBounds = [](const wb::Document& doc, int groupId, wb::Vec3& low,
                                wb::Vec3& high) {
        low = wb::Vec3(1e9);
        high = wb::Vec3(-1e9);
        for (const wb::Group& group : doc.groups()) {
            if (group.id != groupId) continue;
            for (int id : group.faceIds) {
                const int face = doc.mesh().faceIndexById(id);
                if (face < 0) continue;
                for (int vertex : doc.mesh().faceLoop(face)) {
                    const wb::Vec3& point = doc.mesh().vertices()[vertex].position;
                    for (int axis = 0; axis < 3; ++axis) {
                        low[axis] = std::min(low[axis], point[axis]);
                        high[axis] = std::max(high[axis], point[axis]);
                    }
                }
            }
        }
    };
    wb::Vec3 low;
    wb::Vec3 high;
    wb::Vec3 targetLow;
    wb::Vec3 targetHigh;
    groupBounds(document, target, targetLow, targetHigh);

    wb::MateTool mate(document);
    mate.activate();
    const wb::Vec3 source(0.75, 0.25, 0.05);  // centre of the moving board's top face
    mate.hover(queryAt(camera, document, source));
    check(!mate.hasSource(), "mate: hovering alone picks no board");
    check(!mate.click(queryAt(camera, document, source)),
          "mate: the first click picks the board without moving it");
    check(mate.hasSource(), "mate: the first pick is remembered");
    groupBounds(document, moving, low, high);
    check(near(low.x, 0.6, 1e-9) && near(low.z, 0.0, 1e-9),
          "mate: the first click leaves the board where it was");

    // Hovering a point on the target's top face shows where the board will land.
    const wb::Vec3 landing(0.2, 0.05, 0.05);
    mate.hover(queryAt(camera, document, landing));
    check(!mate.previewLines().empty(), "mate: the landing outline previews");
    check(mate.click(queryAt(camera, document, landing)),
          "mate: the second click lays the board down");
    groupBounds(document, moving, low, high);
    check(near(low.x, 0.05, 1e-6) && near(high.x, 0.35, 1e-6) &&
              near(low.y, 0.0, 1e-6) && near(high.y, 0.1, 1e-6) &&
              near(low.z, 0.05, 1e-6) && near(high.z, 0.10, 1e-6),
          "mate: the board rests flat on the target with the click over the click, got " +
              std::to_string(low.x) + "," + std::to_string(low.y) + "," +
              std::to_string(low.z));
    groupBounds(document, target, low, high);
    check(near(low.x, targetLow.x, 1e-9) && near(high.y, targetHigh.y, 1e-9),
          "mate: the target board stays put");
    checkValid(document, "after a mate");
    check(!mate.hasSource(), "mate: the pick is cleared after the board lands");
    check(document.undo(), "the mate is one undo step");
    groupBounds(document, moving, low, high);
    check(near(low.x, 0.6, 1e-6) && near(low.z, 0.0, 1e-6), "undo puts the board back");

    // A plain face is not a board to move.
    {
        wb::Document flat;
        check(flat.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.4, 0.0, 0.0),
                            wb::Vec3(0.4, 0.4, 0.0), wb::Vec3(0.0, 0.4, 0.0)}),
              "mate: the loose face is drawn");
        wb::MateTool picky(flat);
        picky.activate();
        const wb::Vec3 centre(0.2, 0.2, 0.0);
        picky.hover(queryAt(camera, flat, centre));
        check(!picky.click(queryAt(camera, flat, centre)),
              "mate: a plain face does not start a mate");
        check(!picky.hasSource() && picky.prompt().alert, "mate: the refusal asks for a board");
    }
}

/// Notch match: two hand-cut half laps on crossing boards. Move offers the
/// interlocked seat when each trench is as wide as the board that sits in it
/// and the two floors meet; it offers nothing when the floors do not meet.
void notchSnapSeatsHalfLaps()
{
    Camera camera = testCamera();
    const auto groupFaces = [](const wb::Document& doc, int groupId) {
        std::vector<int> faces;
        for (const wb::Group& group : doc.groups()) {
            if (group.id != groupId) continue;
            for (int id : group.faceIds) {
                const int index = doc.mesh().faceIndexById(id);
                if (index >= 0) faces.push_back(index);
            }
        }
        return faces;
    };
    const auto groupBounds = [&](const wb::Document& doc, int groupId, wb::Vec3& low,
                                 wb::Vec3& high) {
        low = wb::Vec3(1e9);
        high = wb::Vec3(-1e9);
        for (int face : groupFaces(doc, groupId)) {
            for (int vertex : doc.mesh().faceLoop(face)) {
                const wb::Vec3& point = doc.mesh().vertices()[vertex].position;
                for (int axis = 0; axis < 3; ++axis) {
                    low[axis] = std::min(low[axis], point[axis]);
                    high[axis] = std::max(high[axis], point[axis]);
                }
            }
        }
    };
    // Rail A runs along X with a trench cut from the top. Rail B starts along X
    // with its trench cut from the bottom, then turns to run along Y.
    const auto build = [&](wb::Document& doc, int& railA, int& railB,
                           double movingNotchDepth) {
        railA = doc.addBoard(wb::Vec3(0.0, 0.0, 0.0), 1.0, 0.05, 0.1, "Rail A");
        railB = doc.addBoard(wb::Vec3(0.0, 0.5, 0.0), 0.6, 0.05, 0.1, "Rail B");
        if (railA <= 0 || railB <= 0) return false;
        const auto faceFacing = [&](const std::vector<int>& faces, const wb::Vec3& normal) {
            for (int face : faces) {
                if (glm::dot(doc.mesh().faceNormal(face), normal) > 0.999) return face;
            }
            return -1;
        };
        const int topA = faceFacing(groupFaces(doc, railA), wb::Vec3(0.0, 0.0, 1.0));
        if (topA < 0) return false;
        if (doc.cutJoint(topA, {wb::Vec3(0.45, 0.0, 0.05), wb::Vec3(0.55, 0.0, 0.05),
                                wb::Vec3(0.55, 0.1, 0.05), wb::Vec3(0.45, 0.1, 0.05)},
                      0.025) < 0)
            return false;
        const int bottomB = faceFacing(groupFaces(doc, railB), wb::Vec3(0.0, 0.0, -1.0));
        if (bottomB < 0) return false;
        if (doc.cutJoint(bottomB, {wb::Vec3(0.25, 0.5, 0.0), wb::Vec3(0.35, 0.5, 0.0),
                                   wb::Vec3(0.35, 0.6, 0.0), wb::Vec3(0.25, 0.6, 0.0)},
                          movingNotchDepth) < 0)
            return false;
        std::vector<int> vertices;
        for (int face : groupFaces(doc, railB)) {
            for (int vertex : doc.mesh().faceLoop(face)) {
                if (std::find(vertices.begin(), vertices.end(), vertex) == vertices.end())
                    vertices.push_back(vertex);
            }
        }
        return doc.rotateVertices(vertices, wb::Vec3(0.3, 0.55, 0.025), wb::Vec3(0.0, 0.0, 1.0),
                                  std::numbers::pi * 0.5);
    };

    wb::Document document;
    int railA = -1;
    int railB = -1;
    check(build(document, railA, railB, 0.025), "half laps: the two notched rails are built");
    checkValid(document, "after cutting the two half laps");
    const wb::BoardShape shapeA =
        wb::boardShapeForSelection(document, groupFaces(document, railA));
    const wb::BoardShape shapeB =
        wb::boardShapeForSelection(document, groupFaces(document, railB));
    check(shapeA.valid && shapeB.valid, "half laps: both rails are recognised as boards");
    check(wb::boardNotches(document.mesh(), shapeA).size() == 1 &&
              wb::boardNotches(document.mesh(), shapeB).size() == 1,
          "half laps: each rail shows one full-width trench");

    wb::MoveTool move(document);
    move.activate();
    move.setSelection(groupFaces(document, railB));
    const wb::Vec3 basePoint(0.3, 0.6, 0.05);
    move.hover(queryAt(camera, document, basePoint));
    check(!move.click(queryAt(camera, document, basePoint)), "half laps: the drag starts");
    const wb::Vec3 seat(0.5, 0.05, 0.025);
    move.hover(queryAt(camera, document, seat));
    check(move.boardSnap().valid && move.boardSnap().kind == wb::BoardSnapKind::NotchSeat &&
              move.boardSnap().targetGroup == railA,
          "half laps: Move offers the notch match, kind " +
              std::to_string(static_cast<int>(move.boardSnap().kind)));
    check(!move.boardSnapPreview().empty(), "half laps: the seat previews");
    check(move.click(queryAt(camera, document, seat)), "half laps: the notch match commits");
    wb::Vec3 low;
    wb::Vec3 high;
    groupBounds(document, railB, low, high);
    check(near(low.x, 0.45, 1e-6) && near(high.x, 0.55, 1e-6) && near(low.y, -0.25, 1e-6) &&
              near(high.y, 0.35, 1e-6) && near(low.z, 0.0, 1e-6) && near(high.z, 0.05, 1e-6),
          "half laps: the moving rail crosses the other rail flush, got low " +
              std::to_string(low.x) + "," + std::to_string(low.y) + "," +
              std::to_string(low.z));
    checkValid(document, "after the notch match");
    check(document.undo(), "the notch match move is one undo step");
    groupBounds(document, railB, low, high);
    check(near(low.x, 0.25, 1e-6) && near(low.y, 0.25, 1e-6),
          "undo restores the rail to its first place");

    // Aiming a few pixels beside the notch floor still counts: the pointer ray
    // misses the small floor rectangle, yet the notch is the feature under the
    // pointer and must outrank the plain face snaps.
    {
        wb::Document near;
        int nearA = -1;
        int nearB = -1;
        check(build(near, nearA, nearB, 0.025), "near notch: the rails are built");
        const wb::BoardShape nearShapeA =
            wb::boardShapeForSelection(near, groupFaces(near, nearA));
        const std::vector<wb::BoardNotch> notches = wb::boardNotches(near.mesh(), nearShapeA);
        check(notches.size() == 1, "near notch: the target shows its trench");
        if (notches.size() == 1) {
            const wb::BoardNotch& notch = notches.front();
            const wb::Vec3 floorCentre =
                nearShapeA.center + nearShapeA.axis[0] * notch.along +
                nearShapeA.axis[2] * (static_cast<double>(notch.faceSign) *
                                      (nearShapeA.half[2] - notch.depth));
            glm::dvec2 projected;
            check(camera.project(floorCentre, projected), "near notch: the floor projects");
            wb::MoveTool nearMove(near);
            nearMove.activate();
            nearMove.setSelection(groupFaces(near, nearB));
            nearMove.hover(queryAt(camera, near, basePoint));
            check(!nearMove.click(queryAt(camera, near, basePoint)),
                  "near notch: the drag starts");
            nearMove.hover(queryAtScreen(camera, near, projected + glm::dvec2(4.0, 0.0)));
            check(nearMove.boardSnap().valid &&
                      nearMove.boardSnap().kind == wb::BoardSnapKind::NotchSeat,
                  "near notch: a pointer a few pixels beside the floor still offers the notch match, got " +
                      std::string(wb::boardSnapLabel(nearMove.boardSnap().kind)));
        }
    }

    // A trench too shallow to meet the other floor offers no notch match.
    {
        wb::Document shallow;
        int shallowA = -1;
        int shallowB = -1;
        check(build(shallow, shallowA, shallowB, 0.02), "shallow half laps: the rails are built");
        wb::MoveTool shallowMove(shallow);
        shallowMove.activate();
        shallowMove.setSelection(groupFaces(shallow, shallowB));
        shallowMove.hover(queryAt(camera, shallow, basePoint));
        check(!shallowMove.click(queryAt(camera, shallow, basePoint)),
              "shallow half laps: the drag starts");
        shallowMove.hover(queryAt(camera, shallow, seat));
        check(!(shallowMove.boardSnap().valid &&
                shallowMove.boardSnap().kind == wb::BoardSnapKind::NotchSeat),
              "shallow half laps: no notch match when the floors do not meet");
    }
}

int main()
{
    mortiseJointCutsAPocket();
    routerToolCutsEdgeProfiles();
    woodworkingDemoWalkthrough();
    jointPatternsCutAndMate();
    dovetailMateAfterNewBoard();
    reopenedJointRepairsDetachedBoardAndFindsMate();
    repeatedJointBoxAssembly();
    boardToolPlacesQuickStock();
    jointCutsADadoOnACtrlExtrudedFoot();
    jointsOnACtrlExtrudedFootOpenAtTheRim();
    moveCommitsAtTheCursorsHeight();
    moveSnapsToAnotherCorner();
    selectionBelowTheGroundIsMeasured();
    pushPullFollowsThePointer();
    moveFollowsThePointerWithoutStickingToItself();
    moveKeepsFollowingAboveTheHorizon();
    movingAComponentFollowsThePointer();
    rectangleWithTypedSize();
    rectangleByClicks();
    inferenceHits();
    facePickingIncludesItsBoundary();
    directionInference();
    axisGuidesAndLock();
    lineSplitsFace();
    triangleClosesIntoFace();
    aRefusedPullKeepsTheDrag();
    pushPullExtrudesFace();
    pushPullKeepsTrackingTheCursorAfterAZoom();
    pushPullSnapsToAParallelPlane();
    pushPullWorksAtCloseZoom();
    pushPullIgnoresNonParallelFaces();
    pushPullTracksThePointerInPerspective();
    pushPullIgnoresCameraPanDrag();
    pushPullTracksThePointerAfterAnOrbit();
    pushPullFollowsSidewaysPointerMotion();
    circleAndPolygon();
    curvesStayVisibleWhenDrawn();
    linesBetweenFacesCloseTheLoop();
    pushPullAndNewBoxWorkWithFlaps();
    connectingLinesJoinABraceAsASolid();
    editsWorkOnAModelWithFlaps();
    lineThroughACircleStaysAndSplitsIt();
    linesAcrossACircleCutBothWays();
    erasingLinesInsideACircleKeepsTheMeshValid();
    curveSelectionTakesWholeCircle();
    extrudedCircleWallsSoften();
    smoothCircleSurfaceIsOneFace();
    pushPullRefusesCurvedSurface();
    eraserRemovesGeometry();
    undoAndRedo();
    copyAndPasteGeometry();
    componentNamesAreUnique();
    groupNamesAreUnique();
    typedLengthDrawsLooseEdge();
    typedValuesPreviewFirst();
    selectionPicksAndBoxes();
    boxSelectTakesWhatItTouches();
    selectionPicksEdgesAndVertices();
    selectionBoxesLooseLinesAndVertices();
    moveTranslatesFaces();
    aMoveDragsTheObjectWithTheCursor();
    altCopiesWhileMoving();
    selectPromptNamesTheNextStep();
    softeningIgnoresEdgesAlreadySoftened();
    moveFollowsThePointerInHeight();
    moveIsNotCapturedByAWorldAxis();
    moveWorksInALevelView();
    moveClickAtBaseAcceptsTheMove();
    offsetKeepsThePlaneTiled();
    circleOffsetAndEnclosingCircle();
    drillAndFillOpening();
    pushPullToFace();
    nonUniformScale();
    rotateAndScaleSelection();
    tapeMeasureLeavesAGuide();
    protractorReadsAnglesInThePlane();
    protractorProjectsIntoTheMeasuringPlane();
    textToolPlacesALabel();
    circleSideCountCanBeSet();
    lineAlongAnEdgeDoesNotDuplicateIt();
    pointOnAnEdgeSurvivesAndDeletes();
    lineShiftLocksDirection();
    lineReferenceLinesShowThePerpendicular();
    lineSplitsTheTopOfABox();
    theFaceUnderTheCursorBeatsHiddenGeometry();
    shapeOverASolidEdgeKeepsTheOverhang();
    hiddenGeometryIsNotPicked();
    hiddenGeometryIsNotPickedByRouterFilletRotateAndScale();
    xraySnapsThroughTheGlass();
    toolsAbandonAHalfFinishedAction();
    pushPullOnHalfADividedTop();
    pushPullMeetsTheStep();
    pushPullPassesTheStep();
    ctrlPushBuildsANewVolume();
    ctrlLatchesAndTypedPullsRetarget();
    eraserErasesMeshEdges();
    eraserRemovesTextLabels();
    tapeMeasurePlacesADimension();
    dimensionsCanBeEdited();
    guidesSnapPoints();
    selectingAGuideDeletesIt();
    deleteRemovesTheSelection();
    deletingAComponentMemberDeletesTheComponent();
    deletingACutEndpointDissolvesTheLine();
    groupingMovesFacesBetweenGroups();
    componentEditScopesSelection();
    hideRestOfModelFiltersRenderToTheComponent();
    objectToolsTakeTheWholeComponent();
    componentEdgesPickTheWholeObject();
    pointsFromTheLineToolAreTheirOwnEntity();
    drawnLinesCanBeSelectedAndDeleted();
    lineSnapsToAStandalonePoint();
    pointsOnAnEdgeCanBeDeleted();
    editingAComponentCapturesNewFaces();
    componentInstancesShareTheDefinition();
    linkedPlacementsCopyAppearance();
    linkedPlacementsPickAndTransform();
    linkedPlacementHandlesAndEraser();
    placementsCanBeRenamedAndExploded();
    placementsCanBeCopied();
    arraysRepeatFacesAndPlacements();
    rotatedArraysRepeatAroundPivot();
    copyingEdgesAndVerticesRepeatsThem();
    scenesAreSavedRenamedAndRemovedWithUndo();
    makingAPlacementUniqueLeavesTheOriginalAlone();
    nestedAssembliesCanBeMadeUnique();
    hidingPlacementsIsUndoableAndScenesCaptureIt();
    nestedComponentTreeRendersAndPicks();
    nestedPlacementsCopyExplodeAndPrune();
    facelessAssemblyLifecycle();
    lineSpansSeamsToTheFarEdge();
    redrawingADeletedEdgeRestoresBothFaces();
    lineAcrossAStackedSeamReachesTheTopEdge();
    lineIgnoresAHiddenSeamOnTheFarWall();
    lineIntersectionLandsOnTheCrossing();
    sideFaceLinesCloseTheRectangle();
    closedLinesInsideAFaceSplitIt();
    closedLoopAcrossASeamCoversThePlaneOnce();
    secondGrooveOnAFaceWithAnOpeningCloses();
    rectangleFollowsTheFaceItIsDrawnOn();
    rectangleAxisFollowsTheHoveredLine();
    rectangleAxisFollowsTheHoveredVertex();
    rectangleMovesToTheSurfaceUnderTheCursor();
    rectangleKeepsSnappingToItsOwnFace();
    aFaceWoundAgainstItsNeighboursIsTurnedRound();
    rectangleTakesThePointUnderTheCursor();
    rectangleFillsTheFacesOfACShapedRecess();
    drawingTheMiddleFaceBringsBackItsNeighbours();
    rectangleFromASharedCornerStaysOnTheFace();
    rectangleStartedFromAHoveredFaceStaysOnIt();
    addFaceReportsOnlyWhatItAdds();
    rectangleRecoversFromARefusedClick();
    typedBoxRefusalClearsWhenAFlatRectangleReplacesIt();
    rectangleBesideARecessMouthAddsAFace();
    adjacentRectanglesOnAWallEachAddOneFace();
    recessMouthAcrossASeamAddsOneFace();
    faceGrainOverrideWinsOverCollectionGrain();
    typedRectangleMakesABox();
    pushThroughAnotherSolidIsRefused();
    eyeballedLengthsLandOnWholeMillimetres();
    stockLengthsSnapToStandardSizes();
    aSmallFaceIsPickedByItsMiddle();
    aThinFaceIsPickedByItsMiddle();
    linesCutEveryStackedWallBand();
    rectangleFillsAnOpening();
    rectangleFillsARecessOpeningWithAnExtraRimVertex();
    rectangleFillsARecessOpening();
    jointCutsOpenThroughTheEdge();
    jointPresetsCutBoards();
    tenonJointLeavesACenteredTongue();
    dadoOnANarrowPost();
    jointPreviewShowsItsPlacement();
    jointTurnsItsReferenceEdge();
    jointRemembersEachPresetsDimensions();
    jointPreviewShowsItsDepth();
    jointStaysArmedAfterACut();
    twoGroovesOnOneBoardFace();
    aRabbetBesideAnotherWidensThePocket();
    aGrooveOnAConcaveFaceStaysOnIt();
    jointCutsADadoOnAnLShapedBoard();
    aLineFollowsAProtractorGuide();
    lineTracesAMissingFaceBack();
    stableIdsKeepSelectionAndGroups();
    selectionSurvivesUndo();
    coplanarOverlapAndSpanningLine();
    arcAndEditableLabels();
    paintToolFillsWholeComponent();
    filletToolRoundsAnEdge();
    shapesDrawOnFaces();
    faceInferenceIsDepthOrdered();
    picksFacesWithOpenings();
    crossingShapeSplitsTheFace();
    identityTransformRecordsNothing();
    typedSizeResizesTheLastShape();
    guideIsSelectableAlongItsWholeLine();
    eraserDragMarksAndDeletesItsWholePath();
    erasingAFaceKeepsItsBorder();
    eraserDeletesTheBordersOfWhatItErases();
    boxSelectDeletesObjectWithItsBorder();
    rectangleFillsATiltedOpening();
    rectangleClosesAFoldedRim();
    edgeSnapAlignsWithVertexBelow();
    pushPullSplitSideFormsUndividedL();
    circleOnAFaceIsItsOwnFace();
    eraserErasesAGuideInFrontOfAFace();
    aMoveLandsOnAFace();
    aRefusedPushSaysWhy();
    eraserTakesADrawnLineOnAFace();
    aRefusedTypedResizeSaysWhy();
    offsetCanBeCorrectedAfterCommit();
    scaleHandleCanMirrorThroughThePivot();
    scaleHandleScalesOneAxis();
    scaleTypedTargetSizeAndSnapping();
    singleDovetailIsBoundedOnALargeFace();
    boardSnappingAssemblesBoards();
    mateToolLaysBoardOnAFace();
    notchSnapSeatsHalfLaps();
    movingUngroupedBoardsAndFittingCutPieces();
    groupedBoardsMadeComponentsStillSnap();
    stackingBoxesIsStraightforward();
    aCameraMoveDoesNotChangeALiveDrag();
    drawnLinesTransformWithTheSelection();
    typedArcBulge();
    theArcPassesThroughItsBulgePoint();
    textTakesAPointAndALine();
    labelsSelectAndDelete();
    aPushLeavesTheSelectionOnItsOwnFace();

    if (g_failures == 0) {
    std::printf("tools_test: all checks passed\n");
        return 0;
    }
    std::printf("tools_test: %d failure(s)\n", g_failures);
    return 1;
}
