// Kernel tests. No Qt, no GL: the mesh is pure geometry and must be verifiable
// on its own.
//
// What is checked:
//   * topology counts and Euler characteristic of a box;
//   * structural invariants after every mutation (twin/next/prev consistency);
//   * outward face orientation, via signed volume;
//   * triangulation area and volume;
//   * sticky geometry: a second face sharing an edge stitches onto it;
//   * the heal step: coplanar neighbours merge, non-coplanar ones do not.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <limits>
#include <random>
#include <string>
#include <vector>

#include "kernel/mesh.h"
#include "kernel/shapes.h"
#include "kernel/triangulate.h"

namespace {

int g_failures = 0;

void checkFailed(const std::string& what, const char* file, int line)
{
    std::printf("kernel_test: FAIL - %s (%s:%d)\n", what.c_str(), file, line);
    ++g_failures;
}
#define check(condition, what) do { if (!(condition)) checkFailed((what), __FILE__, __LINE__); } while (0)

bool near(double a, double b, double epsilon = 1e-9) { return std::abs(a - b) <= epsilon; }

std::string topology(const wb::Mesh& mesh)
{
    return "V=" + std::to_string(mesh.vertexCount()) + " E=" + std::to_string(mesh.edgeCount()) +
           " F=" + std::to_string(mesh.faceCount());
}

void checkValid(const wb::Mesh& mesh, const char* when)
{
    std::string error;
    if (!mesh.validate(&error))
        check(false, std::string("mesh is invalid ") + when + ": " + error);
}

/// Half-edges with no twin: the rim of an opening, or a T-junction left behind
/// by a split that only one of the two faces on an edge was told about. A
/// closed solid has none, and `validate` cannot see them.
int freeHalfEdges(const wb::Mesh& mesh)
{
    int count = 0;
    for (const wb::HalfEdge& edge : mesh.halfEdges())
        if (edge.twin < 0) ++count;
    return count;
}

/// Signed volume of a closed, outward-wound triangle soup.
double volumeOf(const wb::RenderMesh& renderMesh)
{
    double sixVolume = 0.0;
    const auto& p = renderMesh.trianglePositions;
    for (std::size_t i = 0; i + 8 < p.size(); i += 9) {
        const wb::Vec3 a(p[i + 0], p[i + 1], p[i + 2]);
        const wb::Vec3 b(p[i + 3], p[i + 4], p[i + 5]);
        const wb::Vec3 c(p[i + 6], p[i + 7], p[i + 8]);
        sixVolume += glm::dot(a, glm::cross(b, c));
    }
    return sixVolume / 6.0;
}

double areaOf(const wb::RenderMesh& renderMesh)
{
    double area = 0.0;
    const auto& p = renderMesh.trianglePositions;
    for (std::size_t i = 0; i + 8 < p.size(); i += 9) {
        const wb::Vec3 a(p[i + 0], p[i + 1], p[i + 2]);
        const wb::Vec3 b(p[i + 3], p[i + 4], p[i + 5]);
        const wb::Vec3 c(p[i + 6], p[i + 7], p[i + 8]);
        area += 0.5 * glm::length(glm::cross(b - a, c - a));
    }
    return area;
}

void testBoxTopology()
{
    const wb::Mesh box = wb::makeBox(2.0);

    check(box.vertexCount() == 8, "box has 8 vertices, got " + topology(box));
    check(box.edgeCount() == 12, "box has 12 edges, got " + topology(box));
    check(box.faceCount() == 6, "box has 6 faces, got " + topology(box));
    check(box.halfEdgeCount() == 24, "box has 24 half-edges, got 24? got " + topology(box));

    const int euler = box.vertexCount() - box.edgeCount() + box.faceCount();
    check(euler == 2, "box satisfies Euler's formula, got " + std::to_string(euler));

    checkValid(box, "after building a box");

    // Every edge is shared by exactly two faces on a closed solid.
    int unpaired = 0;
    for (const wb::HalfEdge& edge : box.halfEdges())
        if (edge.twin < 0) ++unpaired;
    check(unpaired == 0, "every box half-edge has a twin");
}

void testBoxOrientation()
{
    const wb::Mesh box = wb::makeBox(wb::Vec3(0.0), wb::Vec3(1.0, 2.0, 3.0));
    const wb::Vec3 centre(0.5 * 1.0, 0.5 * 2.0, 0.5 * 3.0);

    for (int face = 0; face < box.faceCount(); ++face) {
        const wb::Vec3 outward = box.faceCenter(face) - centre;
        check(glm::dot(box.faceNormal(face), outward) > 0.0,
              "face " + std::to_string(face) + " normal points outward");
    }

    const wb::RenderMesh renderMesh = wb::triangulate(box);
    check(renderMesh.triangleCount() == 12,
          "box triangulates to 12 triangles, got " + std::to_string(renderMesh.triangleCount()));
    check(renderMesh.lineVertexCount() == 24,
          "box produces 12 edge lines, got " + std::to_string(renderMesh.lineVertexCount() / 2));

    const double expectedArea = 2.0 * (1.0 * 2.0 + 2.0 * 3.0 + 1.0 * 3.0);
    check(near(areaOf(renderMesh), expectedArea, 1e-9),
          "triangulated area matches the surface area");
    check(near(volumeOf(renderMesh), 6.0, 1e-9),
          "signed volume is positive and correct, got " + std::to_string(volumeOf(renderMesh)));
}

void testSegmentCollisionAndSupport()
{
    const wb::Mesh box = wb::makeBox(wb::Vec3(0.0), wb::Vec3(2.0, 2.0, 1.0));

    double t = 0.0;
    int face = -1;
    check(box.firstFaceAlongSegment(wb::Vec3(-1.0, 1.0, 0.5), wb::Vec3(1.0, 1.0, 0.5), &t,
                                    &face),
          "a segment into the box meets its wall");
    check(near(t, 0.5, 1e-9), "the wall hit is halfway along the segment, got " +
                                  std::to_string(t));
    check(face >= 0 && face < box.faceCount(), "the wall's face index is returned");

    check(!box.firstFaceAlongSegment(wb::Vec3(-1.0, 1.0, 2.0), wb::Vec3(1.0, 1.0, 2.0)),
          "a segment above the box meets nothing");
    check(!box.firstFaceAlongSegment(wb::Vec3(-1.0, 1.0, 0.5), wb::Vec3(-0.5, 1.0, 0.5)),
          "a segment that stops short of the wall meets nothing");

    wb::Vec3 support(0.0);
    check(box.supportBelow(wb::Vec3(1.0, 1.0, 5.0), &support),
          "a point above the box has the box top as its support");
    check(near(support.z, 1.0, 1e-9), "the support is the top of the box");
    check(near(support.x, 1.0, 1e-9) && near(support.y, 1.0, 1e-9),
          "the support keeps the probe's column");
    check(!box.supportBelow(wb::Vec3(3.0, 3.0, 5.0)),
          "a point beside the box has no support");

    // A probe leaving a wall ignores it within the tolerance, which is how a
    // walk that starts close to a surface does not jam on its own position.
    check(!box.firstFaceAlongSegment(wb::Vec3(-0.0005, 1.0, 0.5), wb::Vec3(0.0005, 1.0, 0.5),
                                     nullptr, nullptr, 0.001),
          "a hit inside the tolerance from the start is ignored");
}

void testStickyGeometry()
{
    wb::Mesh mesh;

    const int first = mesh.addFaceWelded(
        {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 1.0, 0.0}});
    check(first >= 0, "first quad is accepted");

    // Shares the edge (1,0)-(1,1) with the first face.
    const int second = mesh.addFaceWelded(
        {{1.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 1.0, 0.0}, {1.0, 1.0, 0.0}});
    check(second >= 0, "second quad is accepted");

    check(mesh.vertexCount() == 6,
          "shared corners are welded, expected 6 vertices, got " + topology(mesh));
    check(mesh.edgeCount() == 7, "two quads share one edge, expected 7 edges, got " + topology(mesh));
    check(mesh.faceCount() == 2, "two faces exist, got " + topology(mesh));

    checkValid(mesh, "after stitching two quads");

    // The shared edge must have both half-edges with mutual twins.
    int sharedTwins = 0;
    for (const wb::HalfEdge& edge : mesh.halfEdges())
        if (edge.twin >= 0 && mesh.halfEdges()[edge.twin].face != edge.face) ++sharedTwins;
    check(sharedTwins == 2, "the shared edge has a pairwise twin on each side");
}

void testCoplanarMerge()
{
    wb::Mesh mesh;
    mesh.addFaceWelded({{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 1.0, 0.0}});
    mesh.addFaceWelded({{1.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 1.0, 0.0}, {1.0, 1.0, 0.0}});

    const int merged = mesh.mergeCoplanarFaces();
    check(merged == 1, "one coplanar merge is reported, got " + std::to_string(merged));
    check(mesh.faceCount() == 1, "merged mesh has a single face, got " + topology(mesh));
    check(mesh.edgeCount() == 6, "the interior edge is gone, expected 6 edges, got " + topology(mesh));
    check(mesh.vertexCount() == 6, "merging keeps all corners, got " + topology(mesh));

    const std::vector<int> loop = mesh.faceLoop(0);
    check(loop.size() == 6, "merged face has 6 corners, got " + std::to_string(loop.size()));

    const wb::RenderMesh renderMesh = wb::triangulate(mesh);
    check(renderMesh.triangleCount() == 4,
          "a 6-gon triangulates to 4 triangles, got " + std::to_string(renderMesh.triangleCount()));
    check(near(areaOf(renderMesh), 2.0, 1e-9), "merged face keeps its area");
    checkValid(mesh, "after merging coplanar faces");
}

void testMergeLeavesCornersAlone()
{
    // A box has no coplanar neighbours: merging must change nothing.
    wb::Mesh box = wb::makeBox(1.0);
    const int merged = box.mergeCoplanarFaces();
    check(merged == 0, "box has nothing to merge");
    check(box.faceCount() == 6, "box still has 6 faces");
    checkValid(box, "after a no-op merge");
}

void testDegenerateInput()
{
    wb::Mesh mesh;
    const int tooFew = mesh.addFaceWelded({{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}});
    check(tooFew < 0, "a two-corner face is rejected");
    check(mesh.faceCount() == 0, "rejected face leaves no state behind");
    checkValid(mesh, "after rejecting a degenerate face");

    // The same face twice, in the same direction, must be refused: that would
    // put two faces on the same side of one edge.
    wb::Mesh tri;
    check(tri.addFaceWelded({{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}}) >= 0,
          "triangle is accepted");
    check(tri.addFaceWelded({{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}}) < 0,
          "duplicate face in the same winding is rejected");
    check(tri.faceCount() == 1, "duplicate face is not added");
    checkValid(tri, "after rejecting a duplicate face");
}

void testExtrusion()
{
    wb::Mesh mesh;
    const int quad = mesh.addFaceWelded({{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 1.0, 0.0}});
    check(quad >= 0, "the rectangle is accepted");

    const int top = mesh.extrudeFace(quad, 2.0);
    check(top >= 0, "a standalone face can be extruded");
    check(mesh.faceCount() == 6, "two caps and four walls, got " + topology(mesh));
    check(mesh.vertexCount() == 8, "eight corners, got " + topology(mesh));
    check(mesh.edgeCount() == 12, "twelve edges, got " + topology(mesh));
    checkValid(mesh, "after extruding");

    if (top >= 0) {
        check(near(mesh.faceCenter(top).z, 2.0), "the new cap is 2 m up");
        check(mesh.faceNormal(top).z > 0.99, "the new cap points up");
        check(near(areaOf(wb::triangulate(mesh)), 10.0, 1e-6),
              "surface area is both caps plus the walls, got " +
                  std::to_string(areaOf(wb::triangulate(mesh))));
        check(near(volumeOf(wb::triangulate(mesh)), 2.0, 1e-6),
              "a pulled rectangle is a closed solid of volume 2");
    }

    // The base must stay, facing down: that is what was missing before.
    int bottom = -1;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (mesh.faceNormal(face).z < -0.99) bottom = face;
    }
    check(bottom >= 0, "the original face remains as the base");

    // Every face must be outward-facing for a closed solid.
    for (int face = 0; face < mesh.faceCount(); ++face) {
        const wb::Vec3 centre = mesh.faceCenter(face);
        const wb::Vec3 outOfBox = centre - wb::Vec3(0.5, 0.5, 1.0);
        check(glm::dot(mesh.faceNormal(face), outOfBox) > 0.0,
              "face " + std::to_string(face) + " faces outward");
    }

    // Pushing a wall: it has two stitched edges and two free ones, but it is
    // part of the surface, so it slides and the faces around it stretch instead
    // of a second shell being built.
    int wall = -1;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (face == top) continue;
        if (mesh.faceNormal(face).y < -0.99) wall = face;
    }
    check(wall >= 0, "the open box has a front wall");

    const int facesBefore = mesh.faceCount();
    check(wall >= 0 && mesh.extrudeFace(wall, 1.0) >= 0, "a wall of the open box can be pushed");
    check(mesh.faceCount() == facesBefore, "pushing a wall adds no faces, got " + topology(mesh));
    check(near(mesh.faceCenter(wall).y, -1.0), "the wall slid 1 m outward");
    checkValid(mesh, "after pushing a wall");

    // Every remaining face must still be planar for the move to be coherent.
    for (int face = 0; face < mesh.faceCount(); ++face) {
        const wb::Vec3 normal = mesh.faceNormal(face);
        const std::vector<int> loop = mesh.faceLoop(face);
        const wb::Vec3 origin = mesh.vertices()[loop.front()].position;
        for (int index : loop) {
            check(near(glm::dot(mesh.vertices()[index].position - origin, normal), 0.0, 1e-6),
                  "face " + std::to_string(face) + " stayed planar");
        }
    }
}

void testPushingAStitchedFace()
{
    // SketchUp's common case: pushing the top of a box makes it taller. The face
    // is stitched on every edge, so its vertices move and the walls stretch —
    // no new geometry.
    wb::Mesh box = wb::makeBox(wb::Vec3(-0.5, -0.5, 0.0), wb::Vec3(0.5, 0.5, 1.0));

    int top = -1;
    int side = -1;
    for (int face = 0; face < box.faceCount(); ++face) {
        if (box.faceNormal(face).z > 0.99) top = face;
        if (box.faceNormal(face).x > 0.99) side = face;
    }
    check(top >= 0 && side >= 0, "the box has top and side faces");

    const double unit = volumeOf(wb::triangulate(box));

    check(box.extrudeFace(top, 1.0) >= 0, "a stitched face can be pushed");
    check(box.faceCount() == 6, "pushing a stitched face adds no walls, got " + topology(box));
    check(near(volumeOf(wb::triangulate(box)), unit * 2.0, 1e-6), "the box got taller");
    checkValid(box, "after pushing the top face");

    // The second push is what failed in the app: the face is now the top of an
    // extruded body, and it still has to move.
    check(box.extrudeFace(top, 1.0) >= 0, "the same face can be pushed again");
    check(near(volumeOf(wb::triangulate(box)), unit * 3.0, 1e-6), "volume follows both pushes");
    checkValid(box, "after the second push");

    check(box.extrudeFace(side, 1.0) >= 0, "a side face can be pushed too");
    check(near(volumeOf(wb::triangulate(box)), unit * 6.0, 1e-6), "the box got wider");
    checkValid(box, "after pushing a side face");

    for (int face = 0; face < box.faceCount(); ++face) {
        for (int h = 0; h < box.halfEdgeCount(); ++h) {
            if (box.halfEdges()[h].face != face) continue;
            const wb::Vec3 a = box.vertices()[box.halfEdges()[h].origin].position;
            const wb::Vec3 b =
                box.vertices()[box.halfEdges()[box.halfEdges()[h].next].origin].position;
            check(glm::distance(a, b) > 1e-9, "no edge collapsed to a point");
        }
    }
}

void testMillimetreSolidPushPull()
{
    // A 1 mm solid is small in model units but comfortably above the kernel's
    // 1 micron weld tolerance. Push/pull must not collapse its topology or
    // lose a cap when the same figure is edited more than once.
    constexpr double millimetre = 0.001;
    wb::Mesh box = wb::makeBox(millimetre);
    const double unit = volumeOf(wb::triangulate(box));

    int top = -1;
    int side = -1;
    for (int face = 0; face < box.faceCount(); ++face) {
        if (box.faceNormal(face).z > 0.99) top = face;
        if (box.faceNormal(face).x > 0.99) side = face;
    }
    check(top >= 0 && side >= 0, "the millimetre solid has top and side faces");

    check(box.extrudeFace(top, millimetre) >= 0,
          "a 1 mm solid accepts a 1 mm top push");
    checkValid(box, "after the millimetre top push");
    check(near(volumeOf(wb::triangulate(box)), unit * 2.0, 1e-15),
          "the millimetre top push doubles the volume");

    check(box.extrudeFace(side, millimetre) >= 0,
          "the same 1 mm solid accepts a side push after the top push");
    checkValid(box, "after the millimetre side push");
    check(near(volumeOf(wb::triangulate(box)), unit * 4.0, 1e-15),
          "the millimetre side push preserves the expected volume");

    for (int face = 0; face < box.faceCount(); ++face) {
        const std::vector<int> loop = box.faceLoop(face);
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const wb::Vec3 a = box.vertices()[loop[i]].position;
            const wb::Vec3 b = box.vertices()[loop[(i + 1) % loop.size()]].position;
            check(glm::distance(a, b) > 1e-9,
                  "millimetre push/pull does not collapse an edge");
        }
    }
}

void testErasingEdges()
{
    // Two coplanar halves sharing a seam are one surface. Erasing the seam has
    // to heal them into a single face and drop the vertices that only existed
    // because the seam ended there.
    wb::Mesh sheet;
    check(sheet.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                               wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}) >= 0,
          "the left half is built");
    check(sheet.addFaceWelded({wb::Vec3(1.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                               wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(1.0, 1.0, 0.0)}) >= 0,
          "the right half is built");
    check(sheet.faceCount() == 2, "two coplanar halves make two faces");

    int seam = -1;
    for (int h = 0; h < sheet.halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = sheet.halfEdges()[h];
        if (edge.origin < 0 || edge.next < 0) continue;
        const wb::Vec3 a = sheet.vertices()[edge.origin].position;
        const wb::Vec3 b = sheet.vertices()[sheet.halfEdges()[edge.next].origin].position;
        if (near(a.x, 1.0) && near(b.x, 1.0)) {
            seam = h;
            break;
        }
    }
    check(seam >= 0, "the seam between the halves exists");

    check(sheet.eraseEdge(seam), "the seam can be erased");
    check(sheet.faceCount() == 1, "the halves heal into one face, got " + topology(sheet));
    check(sheet.vertexCount() == 4, "the seam vertices are gone, got " +
                                        std::to_string(sheet.vertexCount()));
    check(sheet.edgeCount() == 4, "the seam edge is gone, got " +
                                      std::to_string(sheet.edgeCount()) + " edges");
    checkValid(sheet, "after healing two halves");

    // A hard edge is the corner of a solid: both faces it holds go with it.
    wb::Mesh box = wb::makeBox(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 1.0, 1.0));
    check(box.eraseEdge(0), "a corner edge of a box can be erased");
    check(box.faceCount() == 4, "the two faces on that edge are gone, got " + topology(box));
    checkValid(box, "after erasing a box edge");

    // A border edge has one face behind it, and that face goes with the edge.
    wb::Mesh single;
    check(single.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                                wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}) >= 0,
          "a lone face is built");
    check(single.eraseEdge(0), "a border edge can be erased");
    check(single.faceCount() == 0 && single.vertexCount() == 0 && single.edgeCount() == 0,
          "the face and its vertices are gone");
}

void testSplittingASharedEdge()
{
    // An edge of a solid belongs to two faces. Splitting it has to put the new
    // vertex into both loops, or only one of them can be cut later.
    wb::Mesh box = wb::makeBox(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 1.0, 1.0));

    int topEdge = -1;
    for (int h = 0; h < box.halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = box.halfEdges()[h];
        if (edge.twin < 0 || edge.next < 0) continue;
        const wb::Vec3 a = box.vertices()[edge.origin].position;
        const wb::Vec3 b = box.vertices()[box.halfEdges()[edge.next].origin].position;
        if (near(a.z, 1.0) && near(b.z, 1.0)) {
            topEdge = h;
            break;
        }
    }
    check(topEdge >= 0, "the box has an edge on its top");

    const wb::HalfEdge edge = box.halfEdges()[topEdge];
    const int faceA = edge.face;
    const int faceB = box.halfEdges()[edge.twin].face;
    check(faceA != faceB, "the edge really is shared by two faces");

    const wb::Vec3 a = box.vertices()[edge.origin].position;
    const wb::Vec3 b = box.vertices()[box.halfEdges()[edge.next].origin].position;
    const int inserted = box.splitEdge(topEdge, 0.5 * (a + b));
    check(inserted >= 0, "splitting the shared edge inserts a vertex");

    const auto contains = [&box, inserted](int face) {
        const std::vector<int> loop = box.faceLoop(face);
        return std::find(loop.begin(), loop.end(), inserted) != loop.end();
    };
    check(contains(faceA) && contains(faceB), "both faces on the edge get the new corner");
    check(box.faceCount() == 6, "splitting an edge does not split a face");
    checkValid(box, "after splitting a shared edge");
}

void testPushingThroughTheFarSide()
{
    // Pushing a box top past its bottom would turn the walls inside out while
    // every face still counts as planar; the move is refused instead.
    wb::Mesh box = wb::makeBox(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 1.0, 1.0));
    int top = -1;
    for (int face = 0; face < box.faceCount(); ++face) {
        if (box.faceNormal(face).z > 0.99) top = face;
    }
    check(top >= 0, "the box has a top face");

    const double unit = volumeOf(wb::triangulate(box));
    check(box.extrudeFace(top, -1.5) < 0, "pushing the top through the bottom is refused");
    check(near(volumeOf(wb::triangulate(box)), unit, 1e-9), "the box is unchanged");
    checkValid(box, "after a refused push through the far side");

    check(box.extrudeFace(top, -0.4) >= 0, "a push that stays inside the solid works");
    check(near(volumeOf(wb::triangulate(box)), unit * 0.6, 1e-6), "the box got shorter");
    checkValid(box, "after a legal inward push");
}

/// Splits the front side of a 2 x 2 x 1 box in two and returns the left half.
int splitFrontHalf(wb::Mesh& box)
{
    const auto same = [](const wb::Vec3& a, const wb::Vec3& b) {
        return glm::distance(a, b) <= 1e-9;
    };
    const auto edgeAt = [&box, &same](const wb::Vec3& a, const wb::Vec3& b) {
        for (int h = 0; h < box.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = box.halfEdges()[h];
            if (edge.next < 0) continue;
            const wb::Vec3 from = box.vertices()[edge.origin].position;
            const wb::Vec3 to = box.vertices()[box.halfEdges()[edge.next].origin].position;
            if ((same(from, a) && same(to, b)) || (same(from, b) && same(to, a))) return h;
        }
        return -1;
    };
    const auto vertexAt = [&box, &same](const wb::Vec3& point) {
        for (int i = 0; i < box.vertexCount(); ++i)
            if (same(box.vertices()[i].position, point)) return i;
        return -1;
    };

    check(box.splitEdge(edgeAt({0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}), {1.0, 0.0, 0.0}) >= 0,
          "the split side bottom edge gets a midpoint");
    check(box.splitEdge(edgeAt({0.0, 0.0, 1.0}, {2.0, 0.0, 1.0}), {1.0, 0.0, 1.0}) >= 0,
          "the split side top edge gets a midpoint");

    const int middleBottom = vertexAt({1.0, 0.0, 0.0});
    const int middleTop = vertexAt({1.0, 0.0, 1.0});
    int side = -1;
    for (int face = 0; face < box.faceCount(); ++face) {
        const std::vector<int> loop = box.faceLoop(face);
        if (box.faceNormal(face).y < -0.99 &&
            std::find(loop.begin(), loop.end(), middleBottom) != loop.end() &&
            std::find(loop.begin(), loop.end(), middleTop) != loop.end()) {
            side = face;
            break;
        }
    }
    check(side >= 0, "the front side is found after splitting its edges");
    if (side < 0) return -1;

    check(box.splitFace(side, middleBottom, middleTop), "the front side is split in two");
    for (int face = 0; face < box.faceCount(); ++face) {
        if (box.faceNormal(face).y < -0.99 && box.faceCenter(face).x < 1.0) return face;
    }
    return -1;
}

void testSplitSidePushCutsAnOpenNotch()
{
    // Pushing half of a side face inward cuts a notch through the top, bottom
    // and side faces, instead of refusing: the walls that would have stood in
    // those planes trim the faces they are coplanar with.
    {
        wb::Mesh box = wb::makeBox(wb::Vec3(0.0), wb::Vec3(2.0, 2.0, 1.0));
        const int half = splitFrontHalf(box);
        check(half >= 0, "one split side half is found");
        if (half < 0) return;

        const double volume = volumeOf(wb::triangulate(box));
        check(box.extrudeFace(half, -0.5) >= 0,
              "an inward split-side push cuts a notch open at the side");
        check(near(volumeOf(wb::triangulate(box)), volume - 0.5, 1e-6),
              "the notch removes a 1 x 2 x 0.5 block, got " +
                  std::to_string(volumeOf(wb::triangulate(box))));
        checkValid(box, "after an inward split-side cut");

        int bottom = -1;
        for (int face = 0; face < box.faceCount(); ++face)
            if (box.faceNormal(face).z < -0.99) bottom = face;
        check(bottom >= 0, "the trimmed bottom face remains part of the solid");
    }

    // An outward push of the same half still builds the L-shaped step.
    {
        wb::Mesh box = wb::makeBox(wb::Vec3(0.0), wb::Vec3(2.0, 2.0, 1.0));
        const int half = splitFrontHalf(box);
        check(half >= 0, "one split side half is found for the outward push");
        if (half < 0) return;

        check(box.extrudeFace(half, 0.5) >= 0, "an outward split-side push still works");
        check(box.faceCount() == 8,
              "the outward push heals coplanar seams into an L-shaped solid, got " +
                  topology(box));
        checkValid(box, "after an outward split-side push");
    }
}

void testPushOnHalfADividedTopBecomesAStep()
{
    wb::Mesh mesh;
    mesh.addFaceWelded({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0},
                       {0.0, 2.0, 0.0}});
    const int top = mesh.extrudeFace(0, 1.0);
    check(top >= 0, "the square becomes a box before the top is split");
    if (top < 0) return;

    const auto same = [](const wb::Vec3& a, const wb::Vec3& b) {
        return glm::distance(a, b) <= 1e-9;
    };
    const auto edgeAt = [&mesh, &same](const wb::Vec3& a, const wb::Vec3& b) {
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = mesh.halfEdges()[h];
            if (edge.next < 0) continue;
            const wb::Vec3 from = mesh.vertices()[edge.origin].position;
            const wb::Vec3 to = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
            if ((same(from, a) && same(to, b)) || (same(from, b) && same(to, a))) return h;
        }
        return -1;
    };
    const auto vertexAt = [&mesh, &same](const wb::Vec3& point) {
        for (int index = 0; index < mesh.vertexCount(); ++index)
            if (same(mesh.vertices()[index].position, point)) return index;
        return -1;
    };

    check(mesh.splitEdge(edgeAt({0.0, 0.0, 1.0}, {2.0, 0.0, 1.0}), {1.0, 0.0, 1.0}) >= 0,
          "the box top gets a midpoint on the front edge");
    check(mesh.splitEdge(edgeAt({0.0, 2.0, 1.0}, {2.0, 2.0, 1.0}), {1.0, 2.0, 1.0}) >= 0,
          "the box top gets a midpoint on the back edge");
    check(mesh.splitFace(top, vertexAt({1.0, 0.0, 1.0}), vertexAt({1.0, 2.0, 1.0})),
          "the box top is split into two faces");

    int half = -1;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (mesh.faceNormal(face).z > 0.99 && mesh.faceCenter(face).z > 0.9 &&
            mesh.faceCenter(face).x < 1.0) {
            half = face;
            break;
        }
    }
    check(half >= 0, "one half of the split top is found");
    if (half < 0) return;

    const int halfId = mesh.faceId(half);
    const int cap = mesh.extrudeFace(half, 0.2);
    check(cap >= 0, "the split top half rises into the top of a step");
    check(mesh.faceCount() == 8,
          "coplanar seams heal so the stepped box has eight faces, got " + topology(mesh));
    check(mesh.faceId(cap) == halfId,
          "the step's top keeps the half's identity, so its colour and group travel with it");

    // The figure stays one closed solid: the box plus the raised half, and no
    // separate volume stands on the face.
    // Triangle positions are packed as float, so the volume is compared loosely.
    check(near(volumeOf(wb::triangulate(mesh)), 4.4, 1e-6),
          "the stepped solid encloses the box and the raised half, got " +
              std::to_string(volumeOf(wb::triangulate(mesh))));

    // Pushing the unified L-shaped front wall grows it in place instead of
    // standing another volume beside it.
    int side = -1;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (mesh.faceNormal(face).y < -0.99) {
            side = face;
            break;
        }
    }
    check(side >= 0, "the unified L-shaped front wall of the step is found");
    if (side < 0) return;

    const int beforeSidePush = mesh.faceCount();
    check(mesh.extrudeFace(side, 0.2) >= 0, "the front wall of the step can be pushed");
    check(mesh.faceCount() == beforeSidePush,
          "pushing the unified front wall keeps eight faces, got " + topology(mesh));
    checkValid(mesh, "after pushing a wall of a step");
}

/// The user's sequence: a cube, its top split in two, one half extruded with
/// Ctrl, then a side face of that new volume. Every step has to leave the
/// earlier geometry alone and build its own volume on fresh vertices, so the
/// pieces behave as independent objects.
/// Without Ctrl, a push that can neither move the face nor build a step is
/// refused. Standing a volume inside the figure would be geometry the user never
/// asked for.
void testPushIntoADividedTopCutsAStep()
{
    wb::Mesh mesh;
    mesh.addFaceWelded({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    const int top = mesh.extrudeFace(0, 1.0);
    check(top >= 0, "the box is built");
    if (top < 0) return;

    const auto same = [](const wb::Vec3& a, const wb::Vec3& b) {
        return glm::distance(a, b) <= 1e-9;
    };
    const auto edgeAt = [&mesh, &same](const wb::Vec3& a, const wb::Vec3& b) {
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = mesh.halfEdges()[h];
            if (edge.next < 0) continue;
            const wb::Vec3 from = mesh.vertices()[edge.origin].position;
            const wb::Vec3 to = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
            if ((same(from, a) && same(to, b)) || (same(from, b) && same(to, a))) return h;
        }
        return -1;
    };
    const auto vertexAt = [&mesh, &same](const wb::Vec3& point) {
        for (int index = 0; index < mesh.vertexCount(); ++index)
            if (same(mesh.vertices()[index].position, point)) return index;
        return -1;
    };

    check(mesh.splitEdge(edgeAt({0.0, 0.0, 1.0}, {2.0, 0.0, 1.0}), {1.0, 0.0, 1.0}) >= 0 &&
              mesh.splitEdge(edgeAt({0.0, 2.0, 1.0}, {2.0, 2.0, 1.0}), {1.0, 2.0, 1.0}) >= 0,
          "both top edges get a midpoint");
    check(mesh.splitFace(top, vertexAt({1.0, 0.0, 1.0}), vertexAt({1.0, 2.0, 1.0})),
          "the top is split into two halves");

    int half = -1;
    for (int face = 0; face < mesh.faceCount(); ++face)
        if (mesh.faceNormal(face).z > 0.99 && mesh.faceCenter(face).x < 1.0) half = face;
    check(half >= 0, "one half of the split top is found");
    if (half < 0) return;

    // Pushing half of a divided top down cuts a step into the box: the half
    // becomes the floor of the notch and the three side faces it reaches are
    // trimmed, instead of the push being refused.
    const double volume = volumeOf(wb::triangulate(mesh));
    check(mesh.extrudeFace(half, -0.2) >= 0, "a push into the divided top cuts a step");
    check(near(volumeOf(wb::triangulate(mesh)), volume - 0.4, 1e-6),
          "the step removes half the box top 0.2 deep, got " +
              std::to_string(volumeOf(wb::triangulate(mesh))));
    checkValid(mesh, "after cutting a step into a divided top");
}

void testExtrudeChainStandsVolumesApart()
{
    wb::Mesh mesh;
    mesh.addFaceWelded({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    const int top = mesh.extrudeFace(0, 1.0);
    check(top >= 0 && mesh.faceCount() == 6, "the box is built, got " + topology(mesh));
    if (top < 0) return;

    // Splits the top into halves along x = 1, with a vertex on each top edge.
    const auto same = [](const wb::Vec3& a, const wb::Vec3& b) {
        return glm::distance(a, b) <= 1e-9;
    };
    const auto edgeAt = [&mesh, &same](const wb::Vec3& a, const wb::Vec3& b) {
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = mesh.halfEdges()[h];
            if (edge.next < 0) continue;
            const wb::Vec3 from = mesh.vertices()[edge.origin].position;
            const wb::Vec3 to = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
            if ((same(from, a) && same(to, b)) || (same(from, b) && same(to, a))) return h;
        }
        return -1;
    };
    const auto vertexAt = [&mesh, &same](const wb::Vec3& point) {
        for (int index = 0; index < mesh.vertexCount(); ++index)
            if (same(mesh.vertices()[index].position, point)) return index;
        return -1;
    };

    check(mesh.splitEdge(edgeAt({0.0, 0.0, 1.0}, {2.0, 0.0, 1.0}), {1.0, 0.0, 1.0}) >= 0,
          "the front top edge gets a midpoint");
    check(mesh.splitEdge(edgeAt({0.0, 2.0, 1.0}, {2.0, 2.0, 1.0}), {1.0, 2.0, 1.0}) >= 0,
          "the back top edge gets a midpoint");
    check(mesh.splitFace(top, vertexAt({1.0, 0.0, 1.0}), vertexAt({1.0, 2.0, 1.0})),
          "the top is split into two halves");

    int half = -1;
    for (int face = 0; face < mesh.faceCount(); ++face)
        if (mesh.faceNormal(face).z > 0.99 && mesh.faceCenter(face).z > 0.9 &&
            mesh.faceCenter(face).x < 1.0)
            half = face;
    check(half >= 0, "one half of the split top is found");
    if (half < 0) return;

    /// True when every face at or after `firstFace` is built from vertices the
    /// mesh did not have before the step.
    const auto newFacesAreIndependent = [&mesh](int firstFace, int oldVertexCount) {
        for (int face = firstFace; face < mesh.faceCount(); ++face) {
            for (int vertex : mesh.faceLoop(face))
                if (vertex < oldVertexCount) return false;
            for (const std::vector<int>& hole : mesh.faceLoops(face))
                for (int vertex : hole)
                    if (vertex < oldVertexCount) return false;
        }
        return true;
    };

    // Ctrl on the half: a volume standing on it, built on its own vertices.
    const int oldVertexCount = mesh.vertexCount();
    const int cap = mesh.extrudeFace(half, 0.5, true);
    check(cap >= 0, "Ctrl extrudes the half into a new volume");
    check(mesh.faceCount() == 12, "four walls and a cap are added, got " + topology(mesh));
    check(newFacesAreIndependent(mesh.faceCount() - 5, oldVertexCount),
          "the new volume owns its own vertices instead of reusing the half's");

    const wb::Vec3 floorCentre = mesh.faceCenter(half);
    check(mesh.moveFaces({cap}, wb::Vec3(0.0, 0.0, 0.5)), "the new cap can be moved on its own");
    check(near(mesh.faceCenter(half).z, floorCentre.z, 1e-9) &&
              near(mesh.faceCenter(half).x, floorCentre.x, 1e-9) &&
              near(mesh.faceCenter(half).y, floorCentre.y, 1e-9),
          "moving the cap leaves the face it stands on where it was");

    // A side face of the new volume. A plain push grows that volume: its base
    // edge stays on the floor it stands on, and the face becomes the top of a
    // step. No third figure appears.
    int side = -1;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        const wb::Vec3 centre = mesh.faceCenter(face);
        if (mesh.faceNormal(face).y < -0.99 && centre.x < 1.0 && centre.z > 1.0) side = face;
    }
    check(side >= 0, "a side of the new volume is found");
    if (side < 0) return;

    const int beforeSecond = mesh.faceCount();
    check(mesh.extrudeFace(side, 0.2, false) >= 0, "a plain push on that side grows the volume");
    check(mesh.faceCount() == beforeSecond + 1,
          "coplanar seams heal and the overhang wall is added, got " + topology(mesh));
    check(near(mesh.faceCenter(half).z, floorCentre.z, 1e-9),
          "the face the volume stands on stays where it was");
    checkValid(mesh, "after extruding a side of a detached volume");
}

/// A push whose cap lands exactly on a face that is already there must not add
/// a second face on that patch. Two faces on one surface look like z-fighting
/// and, because their coincident vertices weld on load, make a saved file
/// unreadable. The existing face closes the volume instead.
void testPushLandingOnAFaceLeavesOneFace()
{
    // A lone 1 x 1 square at x = 0 and a 2 x 2 x 2 box whose west wall is at
    // x = 4. The square is pushed until its cap sits inside that wall.
    wb::Mesh mesh;
    const int square = mesh.addFaceWelded({{0.0, 0.5, 0.5}, {0.0, 1.5, 0.5}, {0.0, 1.5, 1.5}, {0.0, 0.5, 1.5}});
    check(square >= 0, "the free-standing square is added");
    mesh.addFaceWelded({{4.0, 0.0, 0.0}, {6.0, 0.0, 0.0}, {6.0, 2.0, 0.0}, {4.0, 2.0, 0.0}});
    int boxTop = -1;
    for (int face = 0; face < mesh.faceCount(); ++face)
        if (mesh.faceNormal(face).z > 0.99) boxTop = face;
    check(boxTop >= 0, "the box has a bottom to pull up");
    check(mesh.extrudeFace(boxTop, 2.0) >= 0, "the second solid is built");

    const auto facesAt = [&mesh](const wb::Vec3& point) {
        int count = 0;
        for (int face = 0; face < mesh.faceCount(); ++face) {
            if (glm::distance(mesh.faceCenter(face), point) <= 1e-9) ++count;
        }
        return count;
    };
    check(facesAt({4.0, 1.0, 1.0}) == 1, "one face covers the west wall before the push");

    const int cap = mesh.extrudeFace(square, 4.0);
    std::string error;
    check(cap >= 0, "the push lands on the wall instead of being refused");
    check(facesAt({4.0, 1.0, 1.0}) == 1,
          "the patch still has one face, not a cap stacked on it, got " + topology(mesh));
    check(mesh.faceCount() == 11, "four walls and no duplicate cap are added, got " + topology(mesh));
    check(mesh.validate(&error), "the mesh stays valid: " + error);

    // Ctrl on a wall of the box builds a volume whose cap also lands exactly on
    // the far solid's wall.
    wb::Mesh second;
    second.addFaceWelded({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    int firstTop = -1;
    for (int face = 0; face < second.faceCount(); ++face)
        if (second.faceNormal(face).z > 0.99) firstTop = face;
    second.extrudeFace(firstTop, 2.0);
    second.addFaceWelded({{4.0, 0.0, 0.0}, {6.0, 0.0, 0.0}, {6.0, 2.0, 0.0}, {4.0, 2.0, 0.0}});
    int farTop = -1;
    for (int face = 0; face < second.faceCount(); ++face)
        if (second.faceNormal(face).z > 0.99 && second.faceCenter(face).x > 4.0) farTop = face;
    second.extrudeFace(farTop, 2.0);

    int east = -1;
    for (int face = 0; face < second.faceCount(); ++face)
        if (second.faceNormal(face).x > 0.99 && near(second.faceCenter(face).x, 2.0)) east = face;
    check(east >= 0, "the inner wall of the first solid is found");
    const int hasCap = second.extrudeFace(east, 2.0, true);
    check(hasCap >= 0, "Ctrl builds the volume up to the far wall");
    const auto facesAtFar = [&second](const wb::Vec3& point) {
        int count = 0;
        for (int face = 0; face < second.faceCount(); ++face)
            if (glm::distance(second.faceCenter(face), point) <= 1e-9) ++count;
        return count;
    };
    check(facesAtFar({4.0, 1.0, 1.0}) == 1,
          "the far wall is still one face, got " + topology(second));
    check(second.faceCount() == 16, "four walls and no duplicate cap, got " + topology(second));
    check(second.validate(&error), "the Ctrl result stays valid: " + error);
}

/// A step whose cap lands exactly on an edge of the part it reaches. The bar and
/// the block are separate solids that meet along a line, so the cap's corners
/// sit on a vertex whose edge already carries two faces of the block; welding
/// them there asks for a third and the rebuild refused the whole push, which the
/// tool reports as "the face could not be moved".
///
/// The push goes through `extrudeFaceStep` rather than `extrudeFace` because a
/// bar standing on its own would be dragged instead of stepped, and only the
/// step path welds its cap onto what it reaches.
void testStepLandingOnTheEdgeOfAnotherPart()
{
    const auto addSolid = [](wb::Mesh& mesh, const wb::Vec3& low, const wb::Vec3& high) {
        const wb::Vec3 v[8] = {{low.x, low.y, low.z},    {high.x, low.y, low.z},
                               {high.x, high.y, low.z},  {low.x, high.y, low.z},
                               {low.x, low.y, high.z},   {high.x, low.y, high.z},
                               {high.x, high.y, high.z}, {low.x, high.y, high.z}};
        mesh.addFaceWelded({v[0], v[3], v[2], v[1]});
        mesh.addFaceWelded({v[4], v[5], v[6], v[7]});
        mesh.addFaceWelded({v[0], v[1], v[5], v[4]});
        mesh.addFaceWelded({v[1], v[2], v[6], v[5]});
        mesh.addFaceWelded({v[2], v[3], v[7], v[6]});
        mesh.addFaceWelded({v[3], v[0], v[4], v[7]});
    };

    // A block, and a bar whose band ends flush with the block's front face. The
    // bar's end face is pushed until it lands on the block's side face: the cap
    // corners then sit on the block's own corner edge.
    wb::Mesh mesh = wb::makeBox(wb::Vec3(0.2, 0.0, 0.0), wb::Vec3(0.3, 0.2, 0.2));
    addSolid(mesh, {0.0, 0.2, 0.0}, {0.04, 0.4, 0.2});
    checkValid(mesh, "before a step lands on the block's edge");

    int end = -1;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (mesh.faceNormal(face).x > 0.99 && near(mesh.faceCenter(face).x, 0.04)) end = face;
    }
    check(end >= 0, "the bar's end face is found, got " + topology(mesh));
    if (end < 0) return;

    wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
    const int cap = mesh.extrudeFaceStep(end, 0.16, &refusal);
    check(cap >= 0,
          "a step that lands on another part's edge is built, not refused (" +
              std::string(refusal == wb::PushPullRefusal::None ? "ok" : "refused") + ")");
    check(refusal == wb::PushPullRefusal::None, "the accepted step reports no refusal");
    check(cap >= 0 && near(mesh.faceCenter(cap).x, 0.2),
          "the cap stands on the block's face plane");
    check(mesh.faceCount() == 12,
          "the step's walls dissolve into the bar's own sides, so the two solids keep six "
          "faces each, got " +
              topology(mesh));
    check(freeHalfEdges(mesh) == 0, "both solids stay closed");
    check(near(volumeOf(wb::triangulate(mesh)), 0.012, 1e-9),
          "the bar and the block keep their volume, got " +
              std::to_string(volumeOf(wb::triangulate(mesh))));
    checkValid(mesh, "after a step landing on another part's edge");
}

/// Soften: an edge stops being drawn and the two faces it joins average their
/// normals at the vertices it runs between, so a curve's facets shade as one
/// surface. The flag lives on the edge's stable id, which is what lets it
/// survive an edit that rebuilds the half-edges.
void testSoftenedEdgesShadeAsOneSurface()
{
    wb::Mesh mesh = wb::makeBox(wb::Vec3(0.0), wb::Vec3(1.0, 1.0, 1.0));
    std::string error;
    checkValid(mesh, "before an edge is softened");
    const double volume = volumeOf(wb::triangulate(mesh));

    // A corner of the box: two perpendicular faces meeting along one edge.
    int cornerEdge = -1;
    for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
        const wb::HalfEdge& half = mesh.halfEdges()[static_cast<std::size_t>(h)];
        if (half.twin < 0) continue;
        const wb::Vec3 a = mesh.faceNormal(half.face);
        const wb::Vec3 b = mesh.faceNormal(mesh.halfEdges()[static_cast<std::size_t>(half.twin)].face);
        if (std::abs(glm::dot(a, b)) < 0.1) {
            cornerEdge = h;
            break;
        }
    }
    check(cornerEdge >= 0, "the box has an edge between two perpendicular faces");
    if (cornerEdge < 0) return;

    const int from = mesh.halfEdges()[static_cast<std::size_t>(cornerEdge)].origin;
    const int to = mesh.halfEdges()[static_cast<std::size_t>(
                       mesh.halfEdges()[static_cast<std::size_t>(cornerEdge)].next)]
                       .origin;
    const int linesBefore = wb::triangulate(mesh).lineVertexCount();

    mesh.setEdgeSmooth(cornerEdge, true);
    check(mesh.isEdgeSmooth(cornerEdge), "the edge is softened");
    check(mesh.isEdgeSmooth(mesh.halfEdges()[static_cast<std::size_t>(cornerEdge)].twin),
          "both half-edges of the edge agree");
    check(mesh.smoothEdgeCount() == 1, "one edge carries the flag, got " +
                                          std::to_string(mesh.smoothEdgeCount()));
    checkValid(mesh, "after softening an edge");

    const wb::RenderMesh shaded = wb::triangulate(mesh);
    check(near(volumeOf(shaded), volume, 1e-12), "softening moves no geometry");
    check(shaded.lineVertexCount() == linesBefore - 2,
          "a softened edge is not drawn, got " + std::to_string(shaded.lineVertexCount()));

    // No face shades from its own normal at the ends of that edge any more: the
    // averaged normal leans between the two faces.
    bool averaged = false;
    for (int triangle = 0; triangle < shaded.triangleCount(); ++triangle) {
        const int face = shaded.triangleFaces[static_cast<std::size_t>(triangle)];
        const wb::Vec3 normal = mesh.faceNormal(face);
        for (int corner = 0; corner < 3; ++corner) {
            const std::size_t base =
                static_cast<std::size_t>(triangle) * 9 + static_cast<std::size_t>(corner) * 3;
            const wb::Vec3 shading(shaded.triangleNormals[base],
                                   shaded.triangleNormals[base + 1],
                                   shaded.triangleNormals[base + 2]);
            if (glm::dot(normal, shading) < 0.99) averaged = true;
        }
    }
    check(averaged, "the shading is averaged across the softened edge");

    // Splitting another edge rebuilds the faces and half-edges; the softened
    // edge still runs between the same two vertices, so it keeps its id and its
    // flag.
    int otherEdge = -1;
    for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
        const wb::HalfEdge& half = mesh.halfEdges()[static_cast<std::size_t>(h)];
        if (half.twin < 0 || h == cornerEdge) continue;
        otherEdge = h;
        break;
    }
    check(otherEdge >= 0, "there is another edge to split");
    if (otherEdge >= 0) {
        const wb::HalfEdge& half = mesh.halfEdges()[static_cast<std::size_t>(otherEdge)];
        const wb::Vec3 middle =
            0.5 * (mesh.vertices()[static_cast<std::size_t>(half.origin)].position +
                   mesh.vertices()[static_cast<std::size_t>(
                       mesh.halfEdges()[static_cast<std::size_t>(half.next)].origin)]
                       .position);
        check(mesh.splitEdge(otherEdge, middle) >= 0, "the other edge is split");
        checkValid(mesh, "after a rebuild");

        bool kept = false;
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = mesh.halfEdges()[static_cast<std::size_t>(h)];
            if (edge.next < 0) continue;
            const int far = mesh.halfEdges()[static_cast<std::size_t>(edge.next)].origin;
            const bool sameEdge = (edge.origin == from && far == to) ||
                                  (edge.origin == to && far == from);
            if (sameEdge && mesh.isEdgeSmooth(h)) kept = true;
        }
        check(kept, "the flag survives an edit that rebuilds the half-edges");
    }

    // Harden puts the line and the flat shading back. The split above added an
    // edge, so the count is taken now rather than from before it.
    const int linesAfterSplit = wb::triangulate(mesh).lineVertexCount();
    check(mesh.setEdgeSmoothBetween(from, to, false), "the edge is found to harden again");
    bool stillSmooth = false;
    for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = mesh.halfEdges()[static_cast<std::size_t>(h)];
        if (edge.next < 0) continue;
        const int far = mesh.halfEdges()[static_cast<std::size_t>(edge.next)].origin;
        const bool sameEdge = (edge.origin == from && far == to) ||
                              (edge.origin == to && far == from);
        if (sameEdge && mesh.isEdgeSmooth(h)) stillSmooth = true;
    }
    check(!stillSmooth, "the edge is hard again");
    check(mesh.smoothEdgeCount() == 0, "no edge carries the flag, got " +
                                           std::to_string(mesh.smoothEdgeCount()));
    check(wb::triangulate(mesh).lineVertexCount() == linesAfterSplit + 2,
          "the line is drawn again, got " +
              std::to_string(wb::triangulate(mesh).lineVertexCount()) + " against " +
              std::to_string(linesAfterSplit));
}

void testMovingFacesFreely()
{
    // Move is push/pull without the normal: the same vertices travel, the
    // neighbours stretch, and the faces must stay planar.
    wb::Mesh box = wb::makeBox(wb::Vec3(-0.5, -0.5, 0.0), wb::Vec3(0.5, 0.5, 1.0));

    int top = -1;
    int side = -1;
    int other = -1;
    for (int face = 0; face < box.faceCount(); ++face) {
        if (box.faceNormal(face).z > 0.99) top = face;
        if (box.faceNormal(face).x > 0.99) side = face;
        if (box.faceNormal(face).y > 0.99) other = face;
    }
    check(top >= 0 && side >= 0 && other >= 0, "the box has a top and two walls");

    const double unit = volumeOf(wb::triangulate(box));

    // Shearing the box sideways keeps every face planar and the volume intact.
    check(box.moveFaces({top}, wb::Vec3(0.5, 0.0, 0.0)), "a face can be moved sideways");
    check(box.faceCount() == 6, "moving adds no faces, got " + topology(box));
    check(near(box.faceCenter(top).x, 0.5, 1e-9), "the moved face followed the delta, at " +
                                                      std::to_string(box.faceCenter(top).x));
    check(near(volumeOf(wb::triangulate(box)), unit, 1e-6),
          "shearing preserves volume, got " + std::to_string(volumeOf(wb::triangulate(box))));
    checkValid(box, "after moving the top face sideways");

    // Moving a whole wall along its plane shears it; moving it out of plane
    // would bend the faces above it, so it has to be refused.
    check(box.moveFaces({side}, wb::Vec3(0.0, 0.25, 0.0)), "a wall can slide along its plane");
    checkValid(box, "after sliding a wall");

    check(near(box.faceCenter(side).y, 0.25, 1e-9) &&
              near(volumeOf(wb::triangulate(box)), unit, 1e-6),
          "sliding a wall keeps the volume and moves the wall");
    checkValid(box, "after sliding the wall");

    // Two walls share a corner of the top face. Lifting both leaves that face
    // with one moved corner, which the half-edge structure cannot store, so the
    // move is refused instead of bending it.
    const wb::Vec3 topCentre = box.faceCenter(top);
    check(!box.moveFaces({side, other}, wb::Vec3(0.0, 0.0, 0.5)),
          "moving two walls that would bend the top face is refused");
    check(near(box.faceCenter(top).z, topCentre.z, 1e-9) &&
              near(volumeOf(wb::triangulate(box)), unit, 1e-6),
          "a refused move changes nothing");
    checkValid(box, "after a refused move");

    // A face with no neighbours moves freely in any direction.
    wb::Mesh sheet;
    check(sheet.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                               wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}) >= 0,
          "a free face is built");
    check(sheet.moveFaces({0}, wb::Vec3(0.0, 0.0, 1.0)), "a free face moves up");
    check(near(sheet.faceCenter(0).z, 1.0, 1e-9), "the free face is a metre higher");
    check(sheet.faceCount() == 1, "moving leaves the face count alone");

    check(!box.moveFaces({box.faceCount()}, wb::Vec3(1.0, 0.0, 0.0)),
          "an out-of-range face is refused");
    check(!box.moveFaces({top}, wb::Vec3(0.0, 0.0, 0.0)), "a zero move is refused");
}

void testSplittingAFaceWithAnInnerLoop()
{
    wb::Mesh mesh;
    check(mesh.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                              wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}) >= 0,
          "the outer square is built");

    const std::vector<wb::Vec3> inner = {wb::Vec3(0.5, 0.5, 0.0), wb::Vec3(1.5, 0.5, 0.0),
                                         wb::Vec3(1.5, 1.5, 0.0), wb::Vec3(0.5, 1.5, 0.0)};
    const int innerFace = mesh.splitFaceByInnerLoop(0, inner);
    check(innerFace == 1, "the inner polygon is the last face, got " +
                              std::to_string(innerFace));
    check(mesh.faceCount() == 2, "the ring is one holed face plus the inner one, got " +
                                     topology(mesh));
    check(mesh.faceHasHoles(0) && mesh.faceLoops(0).size() == 2,
          "the outer face now has an inner boundary");
    check(near(areaOf(wb::triangulate(mesh)), 4.0, 1e-9),
          "the ring and inner face still cover the square once, got " +
              std::to_string(areaOf(wb::triangulate(mesh))));
    checkValid(mesh, "after splitting a face around an inner loop");

    // A polygon touching the boundary is not strictly inside and must not split.
    wb::Mesh touching;
    check(touching.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                                  wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}) >= 0,
          "the touching-case square is built");
    const int touched = touching.splitFaceByInnerLoop(
        0, {wb::Vec3(0.0, 0.5, 0.0), wb::Vec3(0.5, 0.5, 0.0), wb::Vec3(0.5, 1.0, 0.0),
            wb::Vec3(0.0, 1.0, 0.0)});
    check(touched == -1, "a touching polygon is refused");
    check(touching.faceCount() == 1, "a refused split changes nothing");

    // Face colours are keyed by stable id, so they survive topology rebuilds.
    mesh.setFaceColor(innerFace, wb::Vec3(0.2, 0.7, 0.3));
    check(mesh.hasFaceColor(innerFace), "the inner face remembers its colour");
    check(mesh.faceColor(innerFace) == wb::Vec3(0.2, 0.7, 0.3), "the colour round-trips");
    mesh.clearFaceColor(innerFace);
    check(!mesh.hasFaceColor(innerFace), "the colour can be cleared");

    // The finish rides on the same stable id, and setting it back to Plain is
    // what clears it.
    mesh.setFaceFinish(innerFace, wb::FaceFinish::Oak);
    check(mesh.faceFinish(innerFace) == wb::FaceFinish::Oak,
          "the inner face remembers its finish");
    mesh.setFaceFinish(innerFace, wb::FaceFinish::Plain);
    check(mesh.faceFinish(innerFace) == wb::FaceFinish::Plain,
          "the finish can be cleared");
}

void testFilletingEdges()
{
    // A 1m cube filleted on one vertical edge.
    wb::Mesh box = wb::makeBox(1.0);
    checkValid(box, "before fillet");

    // Find the edge between vertex at (1,0,0) and (1,0,1).
    int edgeToFillet = -1;
    for (int h = 0; h < box.halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = box.halfEdges()[h];
        if (edge.twin < 0) continue;
        const wb::Vec3& p0 = box.vertices()[edge.origin].position;
        const wb::Vec3& p1 = box.vertices()[box.halfEdges()[edge.twin].origin].position;
        if ((near(p0.x, 1.0) && near(p0.y, 0.0) && near(p0.z, 0.0) &&
             near(p1.x, 1.0) && near(p1.y, 0.0) && near(p1.z, 1.0)) ||
            (near(p1.x, 1.0) && near(p1.y, 0.0) && near(p1.z, 0.0) &&
             near(p0.x, 1.0) && near(p0.y, 0.0) && near(p0.z, 1.0))) {
            edgeToFillet = h;
            break;
        }
    }
    check(edgeToFillet >= 0, "found vertical edge on box corner");

    // Refuse an over-large radius, and say why.
    wb::FilletRefusal bigRefusal = wb::FilletRefusal::None;
    check(box.filletEdge(edgeToFillet, 1.5, 4, &bigRefusal) == -1,
          "over-large radius is refused");
    check(bigRefusal == wb::FilletRefusal::RadiusTooLarge,
          "the refusal names the over-large radius");
    checkValid(box, "after refused fillet");
    check(box.faceCount() == 6, "refused fillet leaves face count unchanged");

    // Fillet with radius 0.2 and 4 segments.
    const int filletFace = box.filletEdge(edgeToFillet, 0.2, 4);
    check(filletFace >= 0, "fillet succeeded");
    checkValid(box, "after fillet");

    // 6 original faces + 4 fillet quads = 10 faces.
    check(box.faceCount() == 10, "filleted box has 10 faces");
    const int V = box.vertexCount();
    const int E = box.edgeCount();
    const int F = box.faceCount();
    check(V - E + F == 2, "Euler characteristic is preserved (V-E+F=2)");

    // Analytical volume for 1m cube with one corner filleted at R=0.2:
    // V = 1.0 - (1 - pi/4) * R^2 = 1.0 - 0.2146 * 0.04 = 0.991416
    const double vol = volumeOf(wb::triangulate(box));
    check(vol < 1.0 && vol > 0.985, "filleted volume is slightly below 1.0 m3");

    // Border edge cannot be filleted.
    wb::Mesh sheet;
    sheet.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                         wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    check(sheet.filletEdge(0, 0.1, 4) == -1, "border edge without twin is refused");

    // A second fillet on an edge that ends at the first one. The kernel can
    // either round it or refuse it, depending on how it sits against the first
    // fillet's strip; what it must not do is apply half an edit. Both outcomes
    // are pinned here.
    int topEdge = -1;
    for (int h = 0; h < box.halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = box.halfEdges()[h];
        if (edge.twin < 0) continue;
        const wb::Vec3& p0 = box.vertices()[edge.origin].position;
        const wb::Vec3& p1 = box.vertices()[box.halfEdges()[edge.twin].origin].position;
        // The first fillet shortened this edge: it now starts where the arc
        // meets the wall, at (1, 0.2, 1), and runs to the far corner.
        if ((near(p0.x, 1.0) && near(p0.z, 1.0) && near(p0.y, 0.2) &&
             near(p1.x, 1.0) && near(p1.z, 1.0) && near(p1.y, 1.0)) ||
            (near(p1.x, 1.0) && near(p1.z, 1.0) && near(p1.y, 0.2) &&
             near(p0.x, 1.0) && near(p0.z, 1.0) && near(p0.y, 1.0))) {
            topEdge = h;
            break;
        }
    }
    check(topEdge >= 0, "found the top edge that ends at the fillet");

    // A radius too large for the first fillet's arc segments is refused, and the
    // refusal says which limit it hit.
    wb::FilletRefusal cornerRefusal = wb::FilletRefusal::None;
    check(box.filletEdge(topEdge, 0.5, 4, &cornerRefusal) == -1,
          "a second fillet that does not fit the rounded corner is refused");
    check(cornerRefusal == wb::FilletRefusal::RadiusTooLarge,
          "the refusal names the radius against the neighbouring edges");
    checkValid(box, "the box is untouched after the corner refusal");
    check(box.faceCount() == 10, "the refused corner fillet changes nothing");

    // With a radius that fits, the edge still ends at a rounded corner: the
    // face beside it is one of the first fillet's tilted strips, and replacing
    // its corner with the arc would bend it off its plane. The edit is refused
    // instead of building a non-planar face.
    wb::FilletRefusal secondRefusal = wb::FilletRefusal::None;
    check(box.filletEdge(topEdge, 0.05, 4, &secondRefusal) == -1,
          "a second fillet into a rounded corner is refused");
    check(secondRefusal == wb::FilletRefusal::RoundedCorner,
          "the refusal names the rounded corner");
    checkValid(box, "the mesh stays valid after the second fillet refusal");
    check(box.faceCount() == 10, "the refused second fillet changes nothing");
}

/// A face can carry several inner boundaries, and the render mesh leaves the
/// openings uncovered.
void testMultipleHoles()
{
    wb::Mesh mesh;
    check(mesh.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(10.0, 0.0, 0.0),
                              wb::Vec3(10.0, 10.0, 0.0), wb::Vec3(0.0, 10.0, 0.0)}) >= 0,
          "the 10x10 sheet is built");

    check(mesh.splitFaceByInnerLoop(0, {wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(4.0, 2.0, 0.0),
                                        wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(2.0, 4.0, 0.0)}) >= 0,
          "the first opening is drawn");
    check(mesh.splitFaceByInnerLoop(0, {wb::Vec3(6.0, 2.0, 0.0), wb::Vec3(8.0, 2.0, 0.0),
                                        wb::Vec3(8.0, 4.0, 0.0), wb::Vec3(6.0, 4.0, 0.0)}) >= 0,
          "the second opening is drawn on the same face");

    check(mesh.faceHasHoles(0), "the sheet has openings");
    check(mesh.faceLoops(0).size() == 3, "the sheet has three loops, got " +
                                             std::to_string(mesh.faceLoops(0).size()));
    check(near(areaOf(wb::triangulate(mesh)), 100.0, 1e-9),
          "the ring and both inner fills still cover the sheet once, got " +
              std::to_string(areaOf(wb::triangulate(mesh))));
    checkValid(mesh, "after two inner loops");

    // Erasing the inner face leaves the ring open: the mesh still has a hole.
    check(mesh.removeFace(1), "the first inner face is removed");
    check(mesh.faceHasHoles(0) && mesh.faceLoops(0).size() == 3,
          "the ring keeps both openings when the fill is erased");
    check(near(areaOf(wb::triangulate(mesh)), 96.0, 1e-9),
          "the open ring plus the remaining fill cover 96 square metres, got " +
              std::to_string(areaOf(wb::triangulate(mesh))));
    checkValid(mesh, "after erasing one inner face");
}

/// A transform that moves nothing is not an edit, and a face that is refused
/// must not leave the vertices it welded on the way in.
void testNoOpEditsAndRefusedFaces()
{
    {
        wb::Mesh face;
        face.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                            wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});

        check(!face.scaleVertices({0, 1, 2, 3}, wb::Vec3(0.0), 1.0),
              "an identity scale is refused");
        check(!face.scaleVertices({0, 1, 2, 3}, wb::Vec3(0.0), wb::Vec3(1.0, 1.0, 1.0)),
              "an identity per-axis scale is refused");
        check(near(face.vertices()[1].position.x, 2.0, 1e-12),
              "a refused identity scale leaves the geometry alone");
        checkValid(face, "after refused identity scales");
    }

    {
        // Two triangles share edge (0,0)-(1,0) in opposite directions. A third
        // face using that edge in the same direction as the first is
        // non-manifold, so it is refused after the new vertex has been welded.
        wb::Mesh mesh;
        check(mesh.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                                  wb::Vec3(0.0, 1.0, 0.0)}) >= 0,
              "first triangle is added");
        check(mesh.addFaceWelded({wb::Vec3(1.0, 0.0, 0.0), wb::Vec3(0.0, 0.0, 0.0),
                                  wb::Vec3(0.0, -1.0, 0.0)}) >= 0,
              "second triangle is added");

        const int faces = mesh.faceCount();
        const int vertices = mesh.vertexCount();
        check(mesh.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                                  wb::Vec3(0.5, -2.0, 0.0)}) < 0,
              "a non-manifold third face is refused");
        check(mesh.faceCount() == faces, "a refused face adds no face");
        check(mesh.vertexCount() == vertices,
              "a refused face leaves no stray vertices behind");
        checkValid(mesh, "after a refused non-manifold face");
    }
}

/// Offset and push/pull must treat every loop of a ring as a boundary, not
/// refuse the face because it has an opening.
void testOffsetAndPushOnAHoledFace()
{
    const std::vector<wb::Vec3> outer = {wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(10.0, 0.0, 0.0),
                                        wb::Vec3(10.0, 10.0, 0.0), wb::Vec3(0.0, 10.0, 0.0)};
    const std::vector<std::vector<wb::Vec3>> hole = {{
        wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(6.0, 4.0, 0.0),
        wb::Vec3(6.0, 6.0, 0.0), wb::Vec3(4.0, 6.0, 0.0)}};

    wb::Mesh ring;
    check(ring.addFaceWelded(outer, hole) >= 0, "the ring face is built");

    wb::Mesh outward = ring;
    check(outward.offsetFace(0, 0.5) >= 0, "a holed face offsets outward");
    check(outward.faceHasHoles(0) && outward.faceLoops(0).size() == 2,
          "the offset face keeps its opening");
    check(near(areaOf(wb::triangulate(outward)), 120.0, 1e-9),
          "the outward ring covers 11x11 minus the new 1x1 opening, got " +
              std::to_string(areaOf(wb::triangulate(outward))));
    checkValid(outward, "after offsetting a holed face outward");

    wb::Mesh inward = ring;
    check(inward.offsetFace(0, -1.0) >= 0, "a holed face offsets inward");
    check(near(areaOf(wb::triangulate(inward)), 96.0, 1e-9),
          "the inward ring still covers the sheet once, got " +
              std::to_string(areaOf(wb::triangulate(inward))));
    checkValid(inward, "after offsetting a holed face inward");

    wb::Mesh solid = ring;
    const int cap = solid.extrudeFace(0, 2.0);
    check(cap >= 0, "a holed face can be pushed into a ring solid");
    check(solid.faceHasHoles(cap) && solid.faceLoops(cap).size() == 2,
          "the far cap keeps the opening");
    check(solid.faceCount() == 10, "the ring solid has two caps and eight walls, got " +
                                       topology(solid));
    check(near(volumeOf(wb::triangulate(solid)), 192.0, 1e-9),
          "the ring solid is a 10x10x2 block minus a 2x2x2 hole, got " +
              std::to_string(volumeOf(wb::triangulate(solid))));
    checkValid(solid, "after extruding a holed face");
}

/// A plate with a shape drawn inside it is a ring plus the drawn face. That
/// opening is filled, so it is not an outline of the surface: an offset moves
/// the outer boundary and leaves the drawn square where it is.
void testOffsetWithAFilledOpening()
{
    const std::vector<wb::Vec3> outer = {wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(10.0, 0.0, 0.0),
                                        wb::Vec3(10.0, 10.0, 0.0), wb::Vec3(0.0, 10.0, 0.0)};
    const std::vector<wb::Vec3> drawn = {wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(6.0, 4.0, 0.0),
                                        wb::Vec3(6.0, 6.0, 0.0), wb::Vec3(4.0, 6.0, 0.0)};
    const auto makePlate = [&] {
        wb::Mesh mesh;
        mesh.addFaceWelded(outer);
        mesh.splitFaceByInnerLoop(0, drawn);
        return mesh;
    };

    wb::Mesh plate = makePlate();
    check(plate.faceCount() == 2 && plate.faceHasHoles(0),
          "the plate is a ring plus the drawn fill, got " + topology(plate));

    check(plate.offsetFace(0, 0.5) >= 0, "a plate with a filled opening offsets outward");
    check(plate.faceHasHoles(0) && plate.faceLoops(0).size() == 2,
          "the ring keeps its opening");
    check(plate.faceCount() == 3,
          "only the outer boundary gains one ring face, got " + topology(plate));
    check(near(areaOf(wb::triangulate(plate)), 121.0, 1e-9),
          "the plate covers 11x11 with the drawn square in place, got " +
              std::to_string(areaOf(wb::triangulate(plate))));
    checkValid(plate, "after offsetting a plate with a filled opening");

    wb::Mesh inward = makePlate();
    check(inward.offsetFace(0, -1.0) >= 0, "the plate offsets inward too");
    check(near(areaOf(wb::triangulate(inward)), 100.0, 1e-9),
          "the plate still covers its original 10x10 once, got " +
              std::to_string(areaOf(wb::triangulate(inward))));
    checkValid(inward, "after an inward offset with a filled opening");

    wb::Mesh refused = makePlate();
    check(refused.offsetFace(0, -4.5) < 0,
          "an inward offset that would cross the drawn square is refused");
    check(refused.faceCount() == 2 && near(areaOf(wb::triangulate(refused)), 100.0, 1e-9),
          "a refused offset leaves the plate alone");
    checkValid(refused, "after a refused offset past a filled opening");
}

/// Drawing across a face boundary subdivides the union instead of stacking a
/// second coplanar face over the first.
void testPolygonCrossingAFaceBoundary()
{
    wb::Mesh mesh;
    check(mesh.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(10.0, 0.0, 0.0),
                              wb::Vec3(10.0, 10.0, 0.0), wb::Vec3(0.0, 10.0, 0.0)}) >= 0,
          "the sheet is built before the crossing polygon");

    const int first = mesh.splitFaceByPolygon(
        0, {wb::Vec3(5.0, -5.0, 0.0), wb::Vec3(15.0, -5.0, 0.0),
            wb::Vec3(15.0, 5.0, 0.0), wb::Vec3(5.0, 5.0, 0.0)});
    check(first >= 0, "a polygon crossing the boundary splits the face");
    check(mesh.faceCount() == 3, "the union is three cells, got " + topology(mesh));
    check(near(areaOf(wb::triangulate(mesh)), 175.0, 1e-9),
          "the cells cover the union once, got " +
              std::to_string(areaOf(wb::triangulate(mesh))));
    checkValid(mesh, "after splitting with a crossing polygon");

    // A polygon wholly inside is the inner-loop path's job; this one must not
    // duplicate the area by treating the two loops as independent cells.
    wb::Mesh inside;
    check(inside.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(10.0, 0.0, 0.0),
                                wb::Vec3(10.0, 10.0, 0.0), wb::Vec3(0.0, 10.0, 0.0)}) >= 0,
          "the inner-test sheet is built");
    check(inside.splitFaceByPolygon(
              0, {wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(4.0, 2.0, 0.0),
                  wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(2.0, 4.0, 0.0)}) < 0,
          "a wholly inside polygon is left to the inner-loop split");
    check(inside.faceCount() == 1 && near(areaOf(wb::triangulate(inside)), 100.0, 1e-9),
          "the refused crossing split changes nothing");
}

/// A polygon that touches an opening's rim becomes a face of its own and the
/// ring's hole becomes the union outline of the opening and the shape, so the
/// sheet stays covered once. The shape touches the opening's rim, where the rim
/// already carries the ring and nothing behind it here.
void testPolygonTouchingAnOpeningRimSucceeds()
{
    wb::Mesh ring;
    check(ring.addFaceWelded(
              {wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
               wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)},
              {{wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(3.0, 1.0, 0.0),
                wb::Vec3(3.0, 3.0, 0.0), wb::Vec3(1.0, 3.0, 0.0)}}) >= 0,
          "the holed sheet is built");
    const int freeBefore = freeHalfEdges(ring);
    check(near(areaOf(wb::triangulate(ring)), 12.0, 1e-9),
          "the ring covers 16 minus the 2x2 opening");

    const int split = ring.splitFaceByPolygon(
        0, {wb::Vec3(3.0, 0.5, 0.0), wb::Vec3(3.8, 0.5, 0.0),
            wb::Vec3(3.8, 3.5, 0.0), wb::Vec3(3.0, 3.5, 0.0)});
    check(split >= 0, "a polygon touching the opening rim succeeds");
    check(ring.faceCount() == 2, "the split adds one face, got " + topology(ring));
    check(ring.faceHasHoles(0), "the ring keeps an opening around the shape");
    check(near(areaOf(wb::triangulate(ring)), 12.0, 1e-9),
          "the split covers the same area once, got " +
              std::to_string(areaOf(wb::triangulate(ring))));
    check(freeHalfEdges(ring) == freeBefore,
          "the split keeps the sheet's free rim, got " +
              std::to_string(freeHalfEdges(ring)) + " free half-edges");
    checkValid(ring, "after a polygon touching an opening rim");
}

/// A shape that spans a face with an opening but stays clear of the opening
/// splits the face into cells and leaves the opening on the cell containing it.
void testPolygonCrossingAHoledFaceKeepsOpening()
{
    wb::Mesh mesh;
    check(mesh.addFaceWelded(
              {wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(10.0, 0.0, 0.0),
               wb::Vec3(10.0, 10.0, 0.0), wb::Vec3(0.0, 10.0, 0.0)},
              {{wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(6.0, 4.0, 0.0),
                wb::Vec3(6.0, 6.0, 0.0), wb::Vec3(4.0, 6.0, 0.0)}}) >= 0,
          "the holed sheet is built for a clear crossing split");
    check(near(areaOf(wb::triangulate(mesh)), 96.0, 1e-9),
          "the ring covers 100 minus the 4 square opening");

    const int split = mesh.splitFaceByPolygon(
        0, {wb::Vec3(0.0, 1.0, 0.0), wb::Vec3(10.0, 1.0, 0.0),
            wb::Vec3(10.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
    check(split >= 0, "a shape crossing the face clear of its opening splits it");
    check(mesh.faceCount() == 3, "the holed sheet splits into three cells, got " +
                                     topology(mesh));
    check(near(areaOf(wb::triangulate(mesh)), 96.0, 1e-9),
          "the split covers the holed sheet once, got " +
              std::to_string(areaOf(wb::triangulate(mesh))));
    bool openingKept = false;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (mesh.faceHasHoles(face) && mesh.faceLoops(face).size() == 2) openingKept = true;
    }
    check(openingKept, "the opening stays on the cell that contains it");
    checkValid(mesh, "after splitting a face clear of its opening");
}

/// A cut across a holed face keeps each opening on the half that contains it,
/// and erasing the edge between a ring and its fill dissolves the opening.
void testSplittingAndErasingHoleBoundaries()
{
    const std::vector<wb::Vec3> outer = {wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(10.0, 0.0, 0.0),
                                        wb::Vec3(10.0, 10.0, 0.0), wb::Vec3(0.0, 10.0, 0.0)};
    const std::vector<wb::Vec3> inner = {wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(6.0, 4.0, 0.0),
                                         wb::Vec3(6.0, 6.0, 0.0), wb::Vec3(4.0, 6.0, 0.0)};

    wb::Mesh mesh;
    check(mesh.addFaceWelded(outer) >= 0, "the sheet is built for the hole cut");
    check(mesh.splitFaceByInnerLoop(0, inner) >= 0, "the opening and its fill are built");

    const auto vertexAt = [&mesh](const wb::Vec3& point) {
        for (int i = 0; i < mesh.vertexCount(); ++i)
            if (glm::distance(mesh.vertices()[i].position, point) <= 1e-9) return i;
        return -1;
    };
    int outerEdge = -1;
    for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = mesh.halfEdges()[h];
        if (edge.face != 0 || edge.next < 0 || edge.origin != vertexAt(wb::Vec3(10.0, 0.0, 0.0)))
            continue;
        outerEdge = h;
        break;
    }
    check(outerEdge >= 0, "the ring has its right-hand outer edge");
    check(mesh.splitEdge(outerEdge, wb::Vec3(10.0, 2.0, 0.0)) >= 0,
          "a vertex is inserted on the ring's outer edge");

    const int corner = vertexAt(wb::Vec3(0.0, 0.0, 0.0));
    const int cut = vertexAt(wb::Vec3(10.0, 2.0, 0.0));
    check(mesh.splitFace(0, corner, cut), "a chord below the opening splits the ring");
    check(mesh.faceCount() == 3, "the ring becomes two faces plus the fill, got " +
                                     topology(mesh));
    check(near(areaOf(wb::triangulate(mesh)), 100.0, 1e-9),
          "the cut halves and the fill still cover the sheet once, got " +
              std::to_string(areaOf(wb::triangulate(mesh))));
    checkValid(mesh, "after cutting a holed face");

    wb::Mesh dissolve;
    check(dissolve.addFaceWelded(outer) >= 0, "the dissolve sheet is built");
    const int fill = dissolve.splitFaceByInnerLoop(0, inner);
    check(fill >= 0, "the dissolve fill is built");

    int seam = -1;
    for (int h = 0; h < dissolve.halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = dissolve.halfEdges()[h];
        if (edge.face == 0 && edge.twin >= 0 && dissolve.halfEdges()[edge.twin].face == fill) {
            seam = h;
            break;
        }
    }
    check(seam >= 0, "the edge between the ring and its fill exists");
    check(dissolve.eraseEdge(seam), "erasing that edge heals the ring and fill");
    check(dissolve.faceCount() == 1 && !dissolve.faceHasHoles(0),
          "the opening is gone after the fill is erased with it");
    check(near(areaOf(wb::triangulate(dissolve)), 100.0, 1e-9),
          "the healed face covers the whole sheet");
    checkValid(dissolve, "after dissolving an opening");
}

/// A vertex inserted in the middle of an edge can be taken out again: the two
/// halves join back into one edge and nothing else moves.
void testErasingASplitVertex()
{
    wb::Mesh box = wb::makeBox(1.0);
    checkValid(box, "before the split");

    int edge = -1;
    for (int h = 0; h < box.halfEdgeCount(); ++h) {
        const wb::HalfEdge& candidate = box.halfEdges()[h];
        if (candidate.twin < 0) continue;
        const wb::Vec3 a = box.vertices()[candidate.origin].position;
        const wb::Vec3 b = box.vertices()[box.halfEdges()[candidate.next].origin].position;
        if (near(a.z, 1.0) && near(b.z, 1.0)) {
            edge = h;
            break;
        }
    }
    check(edge >= 0, "found a top edge to split");

    const int vertex = box.splitEdge(edge, wb::Vec3(0.5, 0.4, 1.0));
    check(vertex >= 0, "the edge splits at a point along it");
    check(box.vertexCount() == 9, "splitting adds one vertex");
    checkValid(box, "after the split");

    check(box.eraseSplitVertex(vertex), "the split vertex can be erased");
    check(box.vertexCount() == 8, "erasing it removes the vertex");
    check(box.faceCount() == 6, "the faces are untouched by the erase");
    checkValid(box, "after erasing the split vertex");

    // A corner is not a split point: erasing is refused rather than reshaping
    // the box.
    check(!box.eraseSplitVertex(0), "a box corner is not a split vertex");
    checkValid(box, "a refused erase leaves the box alone");
}

/// Router profiles and edge sweeps: round-over, chamfer and rabbet each remove
/// their own cross-section, refuse edges they cannot ride, and leave a valid
/// closed solid behind.
/// Adjacent router cuts: every bit cuts both edges at a shared corner and
/// leaves a valid closed solid behind.
void routerCornersStayClosed()
{
    const double s = 0.1;
    const auto topEdge = [&](const wb::Mesh& mesh, const wb::Vec3& mid,
                             const wb::Vec3& along) {
        int best = -1;
        double bestDistance = 1e9;
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = mesh.halfEdges()[h];
            if (edge.twin < h || edge.next < 0) continue;
            const wb::Vec3 a = mesh.vertices()[edge.origin].position;
            const wb::Vec3 b = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
            if (std::abs(a.z - s) > 1e-6 || std::abs(b.z - s) > 1e-6) continue;
            if (std::abs(glm::dot(glm::normalize(b - a), along)) < 0.98) continue;
            const double distance = glm::length((a + b) * 0.5 - mid);
            if (distance < bestDistance) {
                bestDistance = distance;
                best = h;
            }
        }
        return bestDistance < 0.03 ? best : -1;
    };
    const wb::RouterBitKind kinds[] = {
        wb::RouterBitKind::RoundOver,  wb::RouterBitKind::Chamfer,
        wb::RouterBitKind::Rabbet,     wb::RouterBitKind::Mortise,
        wb::RouterBitKind::Straight,   wb::RouterBitKind::Dovetail,
        wb::RouterBitKind::RoundNose,  wb::RouterBitKind::VGroove,
        wb::RouterBitKind::Cove,       wb::RouterBitKind::RomanOgee,
        wb::RouterBitKind::DoubleRoman,
    };
    for (wb::RouterBitKind kind : kinds) {
        wb::Mesh mesh = wb::makeBox(s);
        const int edgeA = topEdge(mesh, wb::Vec3(s * 0.5, 0.0, s), wb::Vec3(1.0, 0.0, 0.0));
        const wb::RouterBit bit{kind, 0.02, 0.015, 45.0, false};
        wb::RouterRefusal refusal = wb::RouterRefusal::None;
        check(edgeA >= 0 && mesh.routerEdge(edgeA, bit, &refusal) >= 0,
              "the first router corner edge cuts");
        checkValid(mesh, "after the first router corner cut");
        check(freeHalfEdges(mesh) == 0, "the first cut leaves a closed solid");
        const int edgeB = topEdge(mesh, wb::Vec3(s, s * 0.5, s), wb::Vec3(0.0, 1.0, 0.0));
        refusal = wb::RouterRefusal::None;
        const int second = edgeB >= 0 ? mesh.routerEdge(edgeB, bit, &refusal) : -1;
        check(second >= 0, "the adjacent corner cut succeeds");
        checkValid(mesh, "after the second router corner cut");
        check(freeHalfEdges(mesh) == 0, "the corner is a closed solid");
        check(volumeOf(wb::triangulate(mesh)) < s * s * s &&
                  volumeOf(wb::triangulate(mesh)) > 0.0,
              "the corner cut removes material and keeps the box solid");
        check(mesh.mergeCoplanarFaces() == 0,
              "the corner cut leaves no hidden coplanar seam");
    }

    // Double Roman at two adjacent edges removes exactly the union of the two
    // swept profiles: no fan filling the miter gap and no unclipped strip left
    // in the matching corner.
    {
        wb::Mesh corner = wb::makeBox(s);
        const int edgeA = topEdge(corner, wb::Vec3(s * 0.5, 0.0, s), wb::Vec3(1.0, 0.0, 0.0));
        const wb::RouterBit doubleRoman{wb::RouterBitKind::DoubleRoman, 0.02, 0.02, 45.0, false};
        check(edgeA >= 0 && corner.routerEdge(edgeA, doubleRoman) >= 0,
              "the Double Roman corner first edge cuts");
        const int edgeB = topEdge(corner, wb::Vec3(s, s * 0.5, s), wb::Vec3(0.0, 1.0, 0.0));
        check(edgeB >= 0 && corner.routerEdge(edgeB, doubleRoman) >= 0,
              "the Double Roman corner second edge cuts");
        std::vector<glm::dvec2> profile = wb::routerProfile(doubleRoman);
        std::sort(profile.begin(), profile.end(), [](const glm::dvec2& a, const glm::dvec2& b) {
            return a.x < b.x;
        });
        double area = 0.0;
        double overlap = 0.0;
        for (std::size_t i = 0; i + 1 < profile.size(); ++i) {
            const glm::dvec2 p = profile[i];
            const glm::dvec2 q = profile[i + 1];
            const double width = q.x - p.x;
            if (width <= 0.0) continue;
            const double slope = (q.y - p.y) / width;
            const double intercept = p.y - slope * p.x;
            area += 0.5 * (p.y + q.y) * width;
            const auto integral = [&](double x) {
                return 2.0 * slope * x * x * x / 3.0 + intercept * x * x;
            };
            overlap += integral(q.x) - integral(p.x);
        }
        const double expected = s * s * s - 2.0 * s * area + overlap;
        const double actual = volumeOf(wb::triangulate(corner));
        check(std::abs(actual - expected) < 1e-10,
              "the Double Roman corner removes only the union of both profiles");
    }

    // The cut records belong to their vertices: clearing the mesh drops them,
    // and an over-large bit is still refused at a corner.
    wb::Mesh cleared = wb::makeBox(s);
    const int clearEdge = topEdge(cleared, wb::Vec3(s * 0.5, 0.0, s), wb::Vec3(1.0, 0.0, 0.0));
    const wb::RouterBit chamfer{wb::RouterBitKind::Chamfer, 0.02, 0.015, 45.0, false};
    check(clearEdge >= 0 && cleared.routerEdge(clearEdge, chamfer) >= 0,
          "the edge cuts before the clear check");
    check(!cleared.routerCuts().empty(), "a router cut is recorded");
    cleared.clear();
    check(cleared.routerCuts().empty(), "clearing a mesh drops its router cut records");

    // Records follow the vertices they name when the geometry moves.
    wb::Mesh moved = wb::makeBox(s);
    const int moveEdgeA = topEdge(moved, wb::Vec3(s * 0.5, 0.0, s), wb::Vec3(1.0, 0.0, 0.0));
    check(moveEdgeA >= 0 && moved.routerEdge(moveEdgeA, chamfer) >= 0,
          "the edge cuts before the move check");
    std::vector<int> allVertices(static_cast<std::size_t>(moved.vertexCount()));
    for (int i = 0; i < moved.vertexCount(); ++i) allVertices[static_cast<std::size_t>(i)] = i;
    check(moved.moveVertices(allVertices, wb::Vec3(0.3, 0.0, 0.0)),
          "the routed box moves");
    const int moveEdgeB =
        topEdge(moved, wb::Vec3(s + 0.3, s * 0.5, s), wb::Vec3(0.0, 1.0, 0.0));
    check(moveEdgeB >= 0 && moved.routerEdge(moveEdgeB, chamfer) >= 0,
          "the adjacent cut still succeeds after the move");
    check(freeHalfEdges(moved) == 0, "the moved corner stays a closed solid");

    wb::Mesh oversized = wb::makeBox(s);
    const int smallEdge =
        topEdge(oversized, wb::Vec3(s * 0.5, 0.0, s), wb::Vec3(1.0, 0.0, 0.0));
    const wb::RouterBit smallBit{wb::RouterBitKind::Chamfer, 0.005, 0.005, 45.0, false};
    check(smallEdge >= 0 && oversized.routerEdge(smallEdge, smallBit) >= 0,
          "the small corner cut succeeds");
    const int bigEdge =
        topEdge(oversized, wb::Vec3(s, s * 0.5, s), wb::Vec3(0.0, 1.0, 0.0));
    const wb::RouterBit bigBit{wb::RouterBitKind::Chamfer, 0.15, 0.15, 45.0, false};
    wb::RouterRefusal bigRefusal = wb::RouterRefusal::None;
    check(bigEdge >= 0 && oversized.routerEdge(bigEdge, bigBit, &bigRefusal) < 0 &&
              bigRefusal == wb::RouterRefusal::RadiusTooLarge,
          "an over-large bit is refused at a small cut corner");
    check(freeHalfEdges(oversized) == 0, "the refused corner leaves the mesh closed");
}

/// A router bit set in from the edge cuts a closed groove inside the reference
/// face: the edge stays sharp, the mouth moves in by the inset, and the groove
/// removes exactly the swept profile. A profile that does not end on the
/// reference face cannot be set in.
void routerInsetMovesTheCut()
{
    const double s = 0.1;
    // The half-edge of the top face, so the bit rides the top face as its
    // reference face and the groove lands there.
    const auto topEdge = [&](const wb::Mesh& mesh, const wb::Vec3& mid,
                             const wb::Vec3& along) {
        int best = -1;
        double bestDistance = 1e9;
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = mesh.halfEdges()[h];
            if (edge.twin < 0 || edge.next < 0) continue;
            if (edge.face < 0 || mesh.faces()[edge.face].normal.z <= 0.99) continue;
            const wb::Vec3 a = mesh.vertices()[edge.origin].position;
            const wb::Vec3 b = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
            if (std::abs(a.z - s) > 1e-6 || std::abs(b.z - s) > 1e-6) continue;
            if (std::abs(glm::dot(glm::normalize(b - a), along)) < 0.98) continue;
            const double distance = glm::length((a + b) * 0.5 - mid);
            if (distance < bestDistance) {
                bestDistance = distance;
                best = h;
            }
        }
        return bestDistance < 0.03 ? best : -1;
    };
    const auto onSomeFace = [](const wb::Mesh& mesh, const wb::Vec3& point) {
        for (int f = 0; f < mesh.faceCount(); ++f)
            if (mesh.pointWithinFace(f, point)) return true;
        return false;
    };

    wb::Mesh mesh = wb::makeBox(s);
    const int edge = topEdge(mesh, wb::Vec3(s * 0.5, 0.0, s), wb::Vec3(1.0, 0.0, 0.0));
    const double inset = 0.015;
    const wb::RouterBit bit{wb::RouterBitKind::RoundNose, 0.02, 0.01, 45.0, false, inset};
    wb::RouterRefusal refusal = wb::RouterRefusal::None;
    check(edge >= 0 && mesh.routerEdge(edge, bit, &refusal) >= 0,
          "a round nose set in from the edge cuts");
    checkValid(mesh, "after an inset round nose cut");
    check(freeHalfEdges(mesh) == 0, "the inset cut leaves a closed solid");

    // The cut removes exactly the swept profile over the whole edge length.
    const std::vector<glm::dvec2> profile = wb::routerProfile(bit);
    double area = 0.0;
    for (std::size_t i = 0; i < profile.size(); ++i) {
        const glm::dvec2& p = profile[i];
        const glm::dvec2& q = profile[(i + 1) % profile.size()];
        area += p.x * q.y - q.x * p.y;
    }
    area = std::abs(area) * 0.5;
    const double actual = volumeOf(wb::triangulate(mesh));
    check(std::abs(actual - (s * s * s - area * s)) < 1e-10,
          "the inset groove removes only the swept profile");

    // The edge is untouched, the mouth starts at the inset and the face before
    // it is still there.
    check(topEdge(mesh, wb::Vec3(s * 0.5, 0.0, s), wb::Vec3(1.0, 0.0, 0.0)) >= 0,
          "the routed edge stays in one piece");
    check(onSomeFace(mesh, wb::Vec3(s * 0.5, 0.005, s)),
          "the land between the edge and the groove is left");
    check(!onSomeFace(mesh, wb::Vec3(s * 0.5, inset + 0.01, s)),
          "the groove opens at the inset");
    check(onSomeFace(mesh, wb::Vec3(s * 0.5, s * 0.7, s)),
          "the face beyond the groove is left");

    // The profile has to end on the reference face for the bit to be set in.
    wb::Mesh stepped = wb::makeBox(s);
    const int stepEdge = topEdge(stepped, wb::Vec3(s * 0.5, 0.0, s), wb::Vec3(1.0, 0.0, 0.0));
    const wb::RouterBit straight{wb::RouterBitKind::Straight, 0.02, 0.01, 45.0, false, inset};
    refusal = wb::RouterRefusal::None;
    check(stepEdge >= 0 && stepped.routerEdge(stepEdge, straight, &refusal) < 0 &&
              refusal == wb::RouterRefusal::InvalidEdge,
          "a step bit cannot be set in from the edge");
    check(freeHalfEdges(stepped) == 0, "the refused inset leaves the box closed");

    // A bit set in so far that its mouth leaves the face is refused.
    wb::Mesh tooWide = wb::makeBox(s);
    const int wideEdge = topEdge(tooWide, wb::Vec3(s * 0.5, 0.0, s), wb::Vec3(1.0, 0.0, 0.0));
    const wb::RouterBit far{wb::RouterBitKind::RoundNose, 0.02, 0.01, 45.0, false, 0.09};
    refusal = wb::RouterRefusal::None;
    check(wideEdge >= 0 && tooWide.routerEdge(wideEdge, far, &refusal) < 0,
          "an inset that leaves the face is refused");
    check(freeHalfEdges(tooWide) == 0, "the refused wide inset leaves the box closed");
}

void testFarGeometryKeepsDoubleLinePositions()
{
    // Far from the origin, a float cast would round a line endpoint to a
    // different double (at 1e6 the step is about 0.06). Every rendered line
    // coordinate must still be one of the mesh's double coordinates.
    const wb::Vec3 min(1000000.123456789, 2000000.987654321, 3000000.111111111);
    const wb::Mesh box = wb::makeBox(min, min + wb::Vec3(1.0, 1.0, 1.0));
    const wb::RenderMesh render = wb::triangulate(box);
    bool exact = !render.linePositions.empty();
    for (double value : render.linePositions) {
        bool found = false;
        for (const wb::Vertex& vertex : box.vertices()) {
            if (value == vertex.position.x || value == vertex.position.y ||
                value == vertex.position.z) {
                found = true;
                break;
            }
        }
        if (!found) {
            exact = false;
            break;
        }
    }
    check(exact, "line positions stay double precision far from the origin");
}

void testCopyWithoutIndicesKeepsRouterCuts()
{
    const double s = 0.1;
    wb::Mesh mesh = wb::makeBox(s);
    int edge = -1;
    double bestDistance = 1e9;
    for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
        const wb::HalfEdge& halfEdge = mesh.halfEdges()[h];
        if (halfEdge.twin < 0 || halfEdge.next < 0) continue;
        if (halfEdge.face < 0 || mesh.faces()[halfEdge.face].normal.z <= 0.99) continue;
        const wb::Vec3 a = mesh.vertices()[halfEdge.origin].position;
        const wb::Vec3 b = mesh.vertices()[mesh.halfEdges()[halfEdge.next].origin].position;
        if (std::abs(a.z - s) > 1e-6 || std::abs(b.z - s) > 1e-6) continue;
        if (std::abs(glm::dot(glm::normalize(b - a), wb::Vec3(1.0, 0.0, 0.0))) < 0.98) continue;
        const double distance = glm::length((a + b) * 0.5 - wb::Vec3(s * 0.5, 0.0, s));
        if (distance < bestDistance) {
            bestDistance = distance;
            edge = h;
        }
    }
    const wb::RouterBit bit{wb::RouterBitKind::RoundNose, 0.02, 0.01, 45.0, false, 0.0};
    wb::RouterRefusal refusal = wb::RouterRefusal::None;
    check(edge >= 0 && mesh.routerEdge(edge, bit, &refusal) >= 0,
          "the router cut for the copy test succeeds");
    check(!mesh.routerCuts().empty(), "a router cut records its context");
    // A refused split restores this backup; the records must come back with it.
    const wb::Mesh copy = mesh.copyWithoutIndices();
    check(copy.routerCuts().size() == mesh.routerCuts().size(),
          "copyWithoutIndices keeps the router-cut records");
}

void testVertexNearAndFacesInBox()
{
    wb::Mesh mesh = wb::makeBox(0.1);
    const int vertexCount = mesh.vertexCount();
    check(vertexCount == 8, "the box has eight vertices");
    for (int vertex = 0; vertex < vertexCount; ++vertex) {
        const wb::Vec3 position = mesh.vertices()[vertex].position;
        check(mesh.vertexNear(position + wb::Vec3(1e-7, -1e-7, 0.0), wb::kWeldTolerance) == vertex,
              "vertexNear finds the vertex at its own position");
        check(mesh.vertexNear(position + wb::Vec3(0.01, 0.0, 0.0), wb::kWeldTolerance) == -1,
              "vertexNear misses a point far from any vertex");
    }

    // A vertex created by a later edit joins the grid too.
    const int start = mesh.halfEdges()[0].origin;
    const int end = mesh.halfEdges()[mesh.halfEdges()[0].next].origin;
    const wb::Vec3 middle = (mesh.vertices()[start].position + mesh.vertices()[end].position) * 0.5;
    check(mesh.splitEdge(0, middle) >= 0, "the box edge splits at its midpoint");
    const int added = mesh.vertexNear(middle, wb::kWeldTolerance);
    check(added >= 0 && glm::distance(mesh.vertices()[added].position, middle) <= wb::kWeldTolerance,
          "vertexNear finds the vertex made by the split");

    // facesInBox visits the faces whose box meets the query box, and stops
    // when the visitor asks it to.
    std::vector<int> all;
    mesh.facesInBox(wb::Vec3(-1.0), wb::Vec3(1.0), [&all](int face) {
        all.push_back(face);
        return true;
    });
    check(all.size() == static_cast<std::size_t>(mesh.faceCount()),
          "facesInBox visits every face for a box around the model");
    std::vector<int> none;
    mesh.facesInBox(wb::Vec3(2.0), wb::Vec3(3.0), [&none](int face) {
        none.push_back(face);
        return true;
    });
    check(none.empty(), "facesInBox visits no face for a box away from the model");
    int visited = 0;
    mesh.facesInBox(wb::Vec3(-1.0), wb::Vec3(1.0), [&visited](int) {
        ++visited;
        return false;
    });
    check(visited == 1, "facesInBox stops when the visitor returns false");
}

void testRoutingEdges()
{
    const auto profileContains = [](const std::vector<glm::dvec2>& points, double x, double y) {
        for (const glm::dvec2& point : points) {
            if (near(point.x, x, 1e-9) && near(point.y, y, 1e-9)) return true;
        }
        return false;
    };

    wb::RouterBit round;
    round.kind = wb::RouterBitKind::RoundOver;
    round.size = 0.1;
    round.depth = 0.1;
    const std::vector<glm::dvec2> roundProfile = wb::routerProfile(round);
    check(roundProfile.size() == 9, "a full round-over sweeps its quarter circle in eight steps");
    check(profileContains(roundProfile, 0.1, 0.0) &&
              profileContains(roundProfile, 0.0, 0.1),
          "the round-over runs between both faces at the radius");
    bool quarterCircle = true;
    for (const glm::dvec2& point : roundProfile) {
        const double a = point.x - 0.1;
        const double b = point.y - 0.1;
        if (std::abs(std::hypot(a, b) - 0.1) > 1e-9) quarterCircle = false;
    }
    check(quarterCircle, "every round-over point sits on the quarter circle");
    check(profileContains(wb::routerProfile({wb::RouterBitKind::RoundOver, 0.1, 0.04, 45.0, true}),
                          0.0, 0.04),
          "a shallow round-over stops at its depth with a land to the bearing face");
    check(profileContains(wb::routerProfile({wb::RouterBitKind::RoundOver, 0.1, 0.16, 45.0, true}),
                          0.0, 0.16),
          "a deeper round-over leaves a straight land below the radius");

    const std::vector<glm::dvec2> chamferProfile =
        wb::routerProfile({wb::RouterBitKind::Chamfer, 0.1, 0.1, 45.0, true});
    check(chamferProfile.size() == 2 && profileContains(chamferProfile, 0.1, 0.0) &&
              profileContains(chamferProfile, 0.0, 0.1),
          "a 45-degree chamfer reaches equal legs");

    const std::vector<glm::dvec2> rabbetProfile =
        wb::routerProfile({wb::RouterBitKind::Rabbet, 0.1, 0.05, 45.0, true});
    check(rabbetProfile.size() == 3 && profileContains(rabbetProfile, 0.1, 0.0) &&
              profileContains(rabbetProfile, 0.1, 0.05) &&
              profileContains(rabbetProfile, 0.0, 0.05),
          "a rabbet cuts a rectangular step");

    const auto findVerticalEdge = [](const wb::Mesh& box, double x, double y) {
        for (int h = 0; h < box.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = box.halfEdges()[h];
            if (edge.twin < 0) continue;
            const wb::Vec3& p0 = box.vertices()[edge.origin].position;
            const wb::Vec3& p1 = box.vertices()[box.halfEdges()[edge.twin].origin].position;
            if (near(p0.x, x) && near(p0.y, y) && near(p0.z, 0.0) &&
                near(p1.x, x) && near(p1.y, y) && near(p1.z, 1.0))
                return h;
        }
        return -1;
    };

    wb::Mesh box = wb::makeBox(1.0);
    const int edge = findVerticalEdge(box, 1.0, 0.0);
    check(edge >= 0, "found the vertical edge to route");
    wb::RouterRefusal refusal = wb::RouterRefusal::None;
    check(box.routerEdge(edge, {wb::RouterBitKind::RoundOver, 1.5, 1.5, 45.0, true}, &refusal) == -1,
          "a bit larger than the faces is refused");
    check(refusal == wb::RouterRefusal::RadiusTooLarge, "the refusal names the bit size");
    checkValid(box, "after a refused router cut");
    check(box.faceCount() == 6, "a refused router cut leaves the box alone");

    check(box.routerEdge(edge, round, &refusal) >= 0, "the round-over edge cut succeeds");
    check(refusal == wb::RouterRefusal::None, "the round-over has no refusal");
    checkValid(box, "after a round-over");
    check(box.faceCount() == 14, "six faces plus eight round-over strips");
    const double roundVolume = volumeOf(wb::triangulate(box));
    const double expected = 1.0 - (1.0 - std::numbers::pi / 4.0) * 0.1 * 0.1;
    check(near(roundVolume, expected, 1e-4),
          "the round-over removes the corner's square less its quarter circle, got " +
              std::to_string(roundVolume));

    wb::Mesh chamfered = wb::makeBox(1.0);
    const int chamferEdge = findVerticalEdge(chamfered, 1.0, 0.0);
    check(chamfered.routerEdge(chamferEdge, {wb::RouterBitKind::Chamfer, 0.1, 0.1, 45.0, true}) >= 0,
          "the chamfer edge cut succeeds");
    checkValid(chamfered, "after a chamfer");
    check(near(volumeOf(wb::triangulate(chamfered)), 1.0 - 0.5 * 0.1 * 0.1, 1e-6),
          "the chamfer removes a triangular prism");

    wb::Mesh rabbeted = wb::makeBox(1.0);
    const int rabbetEdge = findVerticalEdge(rabbeted, 1.0, 0.0);
    check(rabbeted.routerEdge(rabbetEdge, {wb::RouterBitKind::Rabbet, 0.1, 0.05, 45.0, true}) >= 0,
          "the rabbet edge cut succeeds");
    checkValid(rabbeted, "after a rabbet");
    check(near(volumeOf(wb::triangulate(rabbeted)), 1.0 - 0.1 * 0.05, 1e-6),
          "the rabbet removes a rectangular step");

    wb::Mesh sheet;
    sheet.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                         wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    // The rest of the catalogue: each bit cuts its own profile and leaves a
    // valid, closed solid behind.
    for (wb::RouterBitKind kind :
         {wb::RouterBitKind::Dovetail, wb::RouterBitKind::RoundNose,
          wb::RouterBitKind::VGroove, wb::RouterBitKind::Cove,
          wb::RouterBitKind::Straight, wb::RouterBitKind::RomanOgee,
          wb::RouterBitKind::DoubleRoman, wb::RouterBitKind::Mortise}) {
        wb::Mesh shaped = wb::makeBox(1.0);
        const int shapedEdge = findVerticalEdge(shaped, 1.0, 0.0);
        check(shapedEdge >= 0, "the edge to profile is found");
        wb::RouterRefusal shapedRefusal = wb::RouterRefusal::None;
        const int cut = shaped.routerEdge(shapedEdge, {kind, 0.05, 0.03, 45.0, false},
                                          &shapedRefusal);
        check(cut >= 0, "router bit " + std::to_string(static_cast<int>(kind)) +
                            " cuts its profile");
        check(shapedRefusal == wb::RouterRefusal::None, "the bit cut has no refusal");
        checkValid(shaped, "after a catalogued router bit");
        check(volumeOf(wb::triangulate(shaped)) < 1.0, "the bit removes material");
    }

    refusal = wb::RouterRefusal::None;
    check(sheet.routerEdge(0, round, &refusal) == -1,
          "an open border edge cannot be routed");
    check(refusal == wb::RouterRefusal::BorderEdge, "the refusal names the border edge");
}

/// A face with an opening can be filleted on its outer boundary; the opening
/// survives the rebuild.
void testFilletingAHoledFace()
{
    wb::Mesh mesh;
    check(mesh.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                              wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)},
                             {{wb::Vec3(0.5, 0.5, 0.0), wb::Vec3(1.5, 0.5, 0.0),
                               wb::Vec3(1.5, 1.5, 0.0), wb::Vec3(0.5, 1.5, 0.0)}}) >= 0,
          "the ring sheet with an opening is built");
    check(mesh.faceHasHoles(0), "the sheet is a ring");

    const int cap = mesh.extrudeFace(0, 1.0);
    check(cap >= 0, "the ring extrudes into a hollow box");
    checkValid(mesh, "after extruding a ring");
    const double before = volumeOf(wb::triangulate(mesh));
    check(near(before, 3.0, 1e-6), "a 2x2x1 box with a 1x1 shaft is 3 m3, got " +
                                        std::to_string(before));
    check(mesh.faceHasHoles(cap), "the cap keeps the opening");

    // A top edge between the holed cap and an outer wall.
    const std::vector<int> capLoop = mesh.faceLoop(cap);
    int halfEdge = -1;
    for (int h = 0; h < mesh.halfEdgeCount() && halfEdge < 0; ++h) {
        const wb::HalfEdge& edge = mesh.halfEdges()[h];
        if (edge.face != cap || edge.twin < 0 || edge.next < 0) continue;
        const int a = edge.origin;
        const int b = mesh.halfEdges()[edge.next].origin;
        for (std::size_t i = 0; i < capLoop.size(); ++i) {
            if (capLoop[i] == a && capLoop[(i + 1) % capLoop.size()] == b) {
                halfEdge = h;
                break;
            }
        }
    }
    check(halfEdge >= 0, "found an edge on the cap's outer boundary");

    const int capId = mesh.faces()[cap].id;
    check(mesh.filletEdge(halfEdge, 0.1, 4) >= 0,
          "a face with an opening can be filleted on its outer boundary");
    checkValid(mesh, "after filleting a holed face");

    int capAfter = -1;
    for (int face = 0; face < mesh.faceCount(); ++face)
        if (mesh.faces()[face].id == capId) capAfter = face;
    check(capAfter >= 0, "the cap face survived the fillet");
    if (capAfter >= 0) {
        check(mesh.faceHasHoles(capAfter), "the cap keeps its opening after the fillet");
        check(mesh.faceLoops(capAfter).size() == 2, "the cap still has two loops");
    }

    const double after = volumeOf(wb::triangulate(mesh));
    check(after < before && after > before - 0.1,
          "the fillet only rounds the corner, volume " + std::to_string(after));
}

/// Merging coplanar neighbours must carry their openings into the one face.
void testMergingCoplanarFacesWithHoles()
{
    wb::Mesh mesh;
    check(mesh.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                              wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}) >= 0,
          "the plain half is built");
    check(mesh.addFaceWelded({wb::Vec3(2.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                              wb::Vec3(4.0, 2.0, 0.0), wb::Vec3(2.0, 2.0, 0.0)},
                             {{wb::Vec3(2.75, 0.75, 0.0), wb::Vec3(3.25, 0.75, 0.0),
                               wb::Vec3(3.25, 1.25, 0.0), wb::Vec3(2.75, 1.25, 0.0)}}) >= 0,
          "the holed half is built on the shared edge");
    check(mesh.faceCount() == 2, "two halves exist");
    check(mesh.faceHasHoles(1), "the right half has an opening");

    check(mesh.mergeCoplanarFaces() == 1, "the two halves merge into one face");
    check(mesh.faceCount() == 1, "one face remains, got " + topology(mesh));
    check(mesh.faceHasHoles(0), "the merged face keeps the opening");
    check(mesh.faceLoops(0).size() == 2, "one outer boundary and one opening, got " +
                                             std::to_string(mesh.faceLoops(0).size()));
    check(near(areaOf(wb::triangulate(mesh)), 8.0 - 0.25, 1e-9),
          "the merged face covers 8 - 0.25 m2, got " +
              std::to_string(areaOf(wb::triangulate(mesh))));
    checkValid(mesh, "after merging faces with an opening");

    // An opening that is filled by a third coplanar face disappears with it:
    // the fill and the ring become one solid area.
    wb::Mesh filled;
    check(filled.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                                wb::Vec3(4.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}) >= 0,
          "the sheet is built for the filled case");
    const int fill = filled.splitFaceByInnerLoop(
        0, {wb::Vec3(1.0, 0.5, 0.0), wb::Vec3(2.0, 0.5, 0.0), wb::Vec3(2.0, 1.5, 0.0),
            wb::Vec3(1.0, 1.5, 0.0)});
    check(fill >= 0, "the opening and its fill are built");
    check(filled.mergeCoplanarFaces() >= 1, "the ring and the fill merge");
    check(filled.faceCount() == 1 && !filled.faceHasHoles(0),
          "the filled opening is gone after the merge, got " + topology(filled));
    check(near(areaOf(wb::triangulate(filled)), 8.0, 1e-9),
          "the merged sheet is whole again");
    checkValid(filled, "after merging a filled opening");
}

/// A shape drawn inside a face is carried by the surrounding face as a hole, so
/// a push on the shape reaches that neighbour only through its inner boundary.
/// It has to stand a step on the shape instead of trying to drag the hole.
void testPushingAFaceDrawnInsideAnother()
{
    wb::Mesh box = wb::makeBox(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 2.0, 2.0));
    int top = -1;
    for (int face = 0; face < box.faceCount(); ++face)
        if (box.faceNormal(face).z > 0.99) top = face;
    check(top >= 0, "the box has a top face");

    const int patch = box.splitFaceByInnerLoop(
        top, {wb::Vec3(0.5, 0.5, 2.0), wb::Vec3(1.5, 0.5, 2.0), wb::Vec3(1.5, 1.5, 2.0),
              wb::Vec3(0.5, 1.5, 2.0)});
    check(patch >= 0, "a 1 x 1 square is drawn inside the top face");
    check(box.faceCount() == 7, "the top becomes a ring plus the square, got " +
                                    topology(box));
    check(box.faceHasHoles(top), "the ring carries the square as an opening");
    check(freeHalfEdges(box) == 0, "the box is closed after the drawing, " +
                                       std::to_string(freeHalfEdges(box)) + " free half-edges");

    check(box.extrudeFace(patch, 0.5) >= 0,
          "the square drawn inside the top face can be pushed");
    check(box.faceCount() == 11, "the push stands four walls and a cap, got " +
                                     topology(box));
    check(freeHalfEdges(box) == 0, "the pushed figure is closed");
    check(near(volumeOf(wb::triangulate(box)), 8.5, 1e-9),
          "the box plus a 1 x 1 x 0.5 step, got " +
              std::to_string(volumeOf(wb::triangulate(box))));
    checkValid(box, "after pushing a face drawn inside another");
}

/// A shape whose corners land on the face's boundary has to split the wall
/// across that boundary at the same points; otherwise the solid keeps a
/// T-junction where the two faces no longer share their edges.
void testShapeTouchingAFaceBoundaryStaysWatertight()
{
    wb::Mesh box = wb::makeBox(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 2.0, 2.0));
    int top = -1;
    for (int face = 0; face < box.faceCount(); ++face)
        if (box.faceNormal(face).z > 0.99) top = face;
    check(top >= 0, "the box has a top face");

    // Both right-hand corners of the rectangle sit on the top face's +X edge.
    const int topId = box.faceId(top);
    const int first = box.splitFaceByPolygon(
        top, {wb::Vec3(1.0, 0.5, 2.0), wb::Vec3(2.0, 0.5, 2.0), wb::Vec3(2.0, 1.5, 2.0),
              wb::Vec3(1.0, 1.5, 2.0)});
    check(first >= 0, "a rectangle touching the top edge splits the top face");
    check(box.faceCount() == 7, "the top becomes two faces, got " + topology(box));
    const int keptTop = box.faceIndexById(topId);
    check(keptTop >= 0, "the top face keeps its stable id on a split piece");
    bool onOldRemainder = keptTop >= 0;
    if (keptTop >= 0) {
        bool reachesLeft = false;
        for (int vertex : box.faceLoop(keptTop))
            if (box.vertices()[static_cast<std::size_t>(vertex)].position.x < 0.5)
                reachesLeft = true;
        onOldRemainder = reachesLeft;
    }
    check(onOldRemainder, "the stable id stays on the old face outside the drawn shape");
    check(freeHalfEdges(box) == 0, "the wall is split with the top, " +
                                       std::to_string(freeHalfEdges(box)) + " free half-edges");
    check(near(volumeOf(wb::triangulate(box)), 8.0, 1e-9),
          "the solid keeps its volume, got " +
              std::to_string(volumeOf(wb::triangulate(box))));
    checkValid(box, "after a rectangle touching a face boundary");
}

/// A shape drawn across the edge of a solid keeps its overhang: the drawn
/// rectangle becomes a patch on the top and an open overhang sheet past the
/// edge, and the box edge under the join carries a third face. The closed solid
/// part stays closed; only the overhang has a free border.
void testShapeOverASolidEdgeKeepsTheOverhang()
{
    wb::Mesh box = wb::makeBox(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 2.0, 2.0));
    int top = -1;
    for (int face = 0; face < box.faceCount(); ++face)
        if (box.faceNormal(face).z > 0.99) top = face;
    check(top >= 0, "the box has a top face");

    // Half on the top, half past the +Y edge and in mid-air.
    const int first = box.splitFaceByPolygon(
        top, {wb::Vec3(0.5, 0.5, 2.0), wb::Vec3(1.5, 0.5, 2.0), wb::Vec3(1.5, 2.5, 2.0),
              wb::Vec3(0.5, 2.5, 2.0)});
    check(first >= 0, "a rectangle over the edge splits the top face");
    check(box.faceCount() == 8, "the top is split into a patch and an overhang, got " +
                                    topology(box));
    check(near(areaOf(wb::triangulate(box)), 24.5, 1e-9),
          "the surface is the box plus the 0.5 m2 overhang, got " +
              std::to_string(areaOf(wb::triangulate(box))));

    int borderFree = 0;
    int extraFree = 0;
    int solidFree = 0;
    int nonManifoldHalfEdges = 0;
    for (int h = 0; h < box.halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = box.halfEdges()[h];
        const int faces = box.edgeFaceCount(h);
        if (faces > 2) ++nonManifoldHalfEdges;
        if (edge.twin >= 0) continue;
        if (box.faceCenter(edge.face).y <= 2.0 + 1e-9) ++solidFree;
        if (faces == 1) ++borderFree;
        else if (faces > 2) ++extraFree;
    }
    check(solidFree == 0, "the closed solid part has no free half-edges, got " +
                              std::to_string(solidFree));
    check(borderFree == 3, "the overhang has three open border edges, got " +
                               std::to_string(borderFree));
    check(extraFree == 1, "the join edge has one extra unpaired half-edge, got " +
                              std::to_string(extraFree));
    check(nonManifoldHalfEdges == 3, "the join edge carries three faces, got " +
                                         std::to_string(nonManifoldHalfEdges) + " half-edges");
    check(freeHalfEdges(box) == 4, "the overhang reports four free half-edges, got " +
                                       std::to_string(freeHalfEdges(box)));
    checkValid(box, "after a rectangle across a solid's edge");

    // The part on the top and the overhang are separate faces of their own.
    int patch = -1;
    int overhang = -1;
    for (int face = 0; face < box.faceCount(); ++face) {
        if (box.faceNormal(face).z < 0.99 || box.faceLoop(face).size() != 4) continue;
        const wb::Vec3 centre = box.faceCenter(face);
        if (centre.y < 2.0 - 1e-9) patch = face;
        if (centre.y > 2.0 + 1e-9) overhang = face;
    }
    check(patch >= 0, "the drawn patch on the top is its own face");
    check(overhang >= 0, "the overhang past the edge is its own face");
    bool joinNonManifold = false;
    for (int h = 0; h < box.halfEdgeCount(); ++h) {
        if (box.halfEdges()[h].face != overhang || !box.isNonManifoldEdge(h)) continue;
        joinNonManifold = true;
    }
    check(joinNonManifold, "the overhang joins the box along a non-manifold edge");
}

}  // namespace

/// A hole cut in the top of a box, then the ring around it pulled up. This used
/// to take the detached-volume path: the copied base left a free rim inside the
/// solid, the original ring stayed under its own collar, and the volume came
/// out 8 m3 too large. The ring now becomes the top of a collar, stitched to the
/// box along its outer boundary and to itself around the opening.
void testRingTopPushesIntoCollar()
{
    wb::Mesh mesh;
    mesh.addFaceWelded({{0.0, 0.0, 0.0}, {4.0, 0.0, 0.0}, {4.0, 4.0, 0.0}, {0.0, 4.0, 0.0}});
    const int top = mesh.extrudeFace(0, 1.0);
    check(top >= 0, "the plate becomes a box before the hole is cut");
    if (top < 0) return;

    check(mesh.splitFaceByInnerLoop(top, {{1.0, 1.0, 1.0},
                                          {2.0, 1.0, 1.0},
                                          {2.0, 2.0, 1.0},
                                          {1.0, 2.0, 1.0}}) >= 0,
          "the box top gets a 1 x 1 opening");
    check(freeHalfEdges(mesh) == 0, "the box with a filled opening is still closed");

    int ring = -1;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (mesh.faceHasHoles(face) && mesh.faceNormal(face).z > 0.99) ring = face;
    }
    check(ring >= 0, "the ring around the opening is found");
    if (ring < 0) return;

    const double baseVolume = volumeOf(wb::triangulate(mesh));
    const int collar = mesh.extrudeFace(ring, 0.5);
    check(collar >= 0, "the ring pulls up into a collar");
    check(freeHalfEdges(mesh) == 0, "the collar leaves no free rim, free half-edges = " +
                                        std::to_string(freeHalfEdges(mesh)));
    check(mesh.faceCount() == 11,
          "the collar heals its flush outer seams and keeps eleven faces, got " +
              topology(mesh));
    check(near(volumeOf(wb::triangulate(mesh)), baseVolume + 15.0 * 0.5, 1e-6),
          "the collar adds a ring of 15 m2 raised 0.5 m, got " +
              std::to_string(volumeOf(wb::triangulate(mesh))));
    checkValid(mesh, "after pushing a ring with an opening");

    // The collar's cap is a ring as well: pushing it again keeps the opening.
    int capRing = -1;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (mesh.faceHasHoles(face) && mesh.faceNormal(face).z > 0.99 &&
            mesh.faceCenter(face).z > 1.4)
            capRing = face;
    }
    check(capRing >= 0, "the collar's cap is a ring");
    if (capRing >= 0) {
        check(mesh.extrudeFace(capRing, 0.5) >= 0, "the ring cap rises again");
        check(freeHalfEdges(mesh) == 0, "the second collar stays closed");
        checkValid(mesh, "after pushing a ring cap");
    }
}

/// A face of the solid itself pushed into it carves a recess: the cap holds the
/// face's identity, the walls drop from the boundary it had, and the faces
/// around it keep their shape instead of folding.
void testRecessIntoASolid()
{
    wb::Mesh mesh = wb::makeBox(wb::Vec3(0.0), wb::Vec3(4.0, 4.0, 1.0));
    int top = -1;
    for (int face = 0; face < mesh.faceCount(); ++face)
        if (mesh.faceNormal(face).z > 0.99) top = face;
    check(top >= 0, "the slab has a top face");

    const int fill = mesh.splitFaceByInnerLoop(top, {{1.0, 1.0, 1.0},
                                                     {2.0, 1.0, 1.0},
                                                     {2.0, 2.0, 1.0},
                                                     {1.0, 2.0, 1.0}});
    check(fill >= 0, "a square is cut into the top as an inner face");
    checkValid(mesh, "after cutting the square into the top");

    wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
    check(mesh.extrudeFace(fill, -2.0, false, &refusal) < 0,
          "a recess deeper than the solid is refused");
    check(refusal == wb::PushPullRefusal::RecessNeedsFloor,
          "the refusal names the missing floor");
    check(near(volumeOf(wb::triangulate(mesh)), 16.0, 1e-9),
          "the refused recess leaves the slab unchanged");

    const int recess = mesh.extrudeFace(fill, -0.5, false, &refusal);
    check(recess >= 0, "half a metre into the solid carves a recess");
    check(mesh.faceCount() == 11, "four walls and a floor follow the face, got " + topology(mesh));
    check(freeHalfEdges(mesh) == 0, "the recess is closed");
    check(near(volumeOf(wb::triangulate(mesh)), 15.5, 1e-9),
          "the recess removes half a cubic metre, got " +
              std::to_string(volumeOf(wb::triangulate(mesh))));
    checkValid(mesh, "after a recess into a solid");

    // The floor faces up, the four walls face into the opening.
    const wb::Vec3 floorCentre = mesh.faceCenter(recess);
    check(near(floorCentre.z, 0.5, 1e-9), "the floor sits half a metre down");
    check(mesh.faceNormal(recess).z > 0.99, "the floor faces into the opening");
}

/// A push that passes the height of the step beside it cuts the wall where the
/// step's cap ends, instead of being refused: meeting the step first and then
/// raising the pushed half by what is left gives the same figure as one push.
void testPushPastAStep()
{
    wb::Mesh mesh = wb::makeBox(wb::Vec3(0.0), wb::Vec3(2.0, 2.0, 1.0));
    const auto vertexAt = [&mesh](const wb::Vec3& point) {
        for (int index = 0; index < mesh.vertexCount(); ++index)
            if (glm::distance(mesh.vertices()[index].position, point) < 1e-9) return index;
        return -1;
    };
    const auto edgeNear = [&mesh](const wb::Vec3& from, const wb::Vec3& to) {
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = mesh.halfEdges()[h];
            if (edge.next < 0) continue;
            const wb::Vec3 a = mesh.vertices()[edge.origin].position;
            const wb::Vec3 b = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
            if ((glm::distance(a, from) < 1e-9 && glm::distance(b, to) < 1e-9) ||
                (glm::distance(a, to) < 1e-9 && glm::distance(b, from) < 1e-9))
                return h;
        }
        return -1;
    };
    const auto topAt = [&mesh](double x) {
        int found = -1;
        for (int face = 0; face < mesh.faceCount(); ++face) {
            if (mesh.faceNormal(face).z > 0.99 &&
                std::abs(mesh.faceCenter(face).x - x) < 0.5)
                found = face;
        }
        return found;
    };

    int top = -1;
    for (int face = 0; face < mesh.faceCount(); ++face)
        if (mesh.faceNormal(face).z > 0.99) top = face;
    check(top >= 0, "the box has a top face");
    check(mesh.splitEdge(edgeNear({0.0, 0.0, 1.0}, {2.0, 0.0, 1.0}), {1.0, 0.0, 1.0}) >= 0,
          "the front top edge gets a midpoint");
    check(mesh.splitEdge(edgeNear({0.0, 2.0, 1.0}, {2.0, 2.0, 1.0}), {1.0, 2.0, 1.0}) >= 0,
          "the back top edge gets a midpoint");
    check(mesh.splitFace(top, vertexAt({1.0, 0.0, 1.0}), vertexAt({1.0, 2.0, 1.0})),
          "the top is divided in two");

    const int left = topAt(0.5);
    check(left >= 0, "the left half is found");
    if (left < 0) return;
    check(mesh.extrudeFace(left, 0.5) >= 0, "the left half becomes a step");
    const double stepped = volumeOf(wb::triangulate(mesh));

    const int right = topAt(1.5);
    check(right >= 0, "the right half is found after the step");
    if (right < 0) return;

    wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
    check(mesh.extrudeFace(right, 0.6, false, &refusal) >= 0,
          "a push past the step is built instead of refused, refusal " +
              std::to_string(static_cast<int>(refusal)));
    check(freeHalfEdges(mesh) == 0, "the passed push stays closed");
    check(near(volumeOf(wb::triangulate(mesh)), stepped + 2.0 * 0.6, 1e-9),
          "the right half adds its own 1.2 m3, got " +
              std::to_string(volumeOf(wb::triangulate(mesh))));
    checkValid(mesh, "after a push past a step");

    int raised = 0;
    int kept = 0;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (mesh.faceNormal(face).z <= 0.99) continue;
        const double z = mesh.faceCenter(face).z;
        if (near(z, 1.6, 1e-9) && mesh.faceCenter(face).x > 1.01) ++raised;
        if (near(z, 1.5, 1e-9) && mesh.faceCenter(face).x < 0.99) ++kept;
    }
    check(raised == 1, "one raised cap sits at 1.6 m, got " + std::to_string(raised));
    check(kept == 1, "the step's own top is untouched at 1.5 m, got " + std::to_string(kept));
}

/// The floor of a recess is bounded by walls on every side. Raised above them,
/// it passes all four at once instead of being refused: they dissolve, the
/// floor lands on their far edges and steps up by the rest.
void testPushPastTheWallsAroundARecess()
{
    wb::Mesh mesh = wb::makeBox(wb::Vec3(0.0), wb::Vec3(4.0, 4.0, 1.0));
    int top = -1;
    for (int face = 0; face < mesh.faceCount(); ++face)
        if (mesh.faceNormal(face).z > 0.99) top = face;
    check(top >= 0, "the slab has a top face");
    if (top < 0) return;

    const int fill = mesh.splitFaceByInnerLoop(top, {{1.0, 1.0, 1.0},
                                                     {2.0, 1.0, 1.0},
                                                     {2.0, 2.0, 1.0},
                                                     {1.0, 2.0, 1.0}});
    check(fill >= 0, "a square is cut into the top as an inner face");
    if (fill < 0) return;

    const int floor = mesh.extrudeFace(fill, -0.5);
    check(floor >= 0, "half a metre in carves the recess");
    if (floor < 0) return;
    const double carved = volumeOf(wb::triangulate(mesh));
    check(near(carved, 15.5, 1e-9), "the recess removes half a cubic metre");

    // Up a metre: the floor at 0.5 passes the four half-metre walls and ends at
    // 1.5, a block standing on the slab's top.
    wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
    const int cap = mesh.extrudeFace(floor, 1.0, false, &refusal);
    check(cap >= 0, "a floor pushed past the walls around it is built, refusal " +
                        std::to_string(static_cast<int>(refusal)));
    if (cap < 0) return;
    check(freeHalfEdges(mesh) == 0, "the passed recess floor stays closed");
    check(near(volumeOf(wb::triangulate(mesh)), carved + 1.0, 1e-9),
          "the raised block adds its own cubic metre, got " +
              std::to_string(volumeOf(wb::triangulate(mesh))));
    checkValid(mesh, "after pushing a recess floor past its walls");
    check(near(mesh.faceCenter(cap).z, 1.5, 1e-9), "the cap sits half a metre above the slab");
    check(mesh.faceNormal(cap).z > 0.99, "the cap still faces up");

    // The recess walls are gone: the block's own four sides stand between 1.0
    // and 1.5, and the slab's top is one face with the block's base as its hole.
    int blockSides = 0;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (std::abs(mesh.faceNormal(face).z) > 0.5) continue;
        if (near(mesh.faceCenter(face).z, 1.25, 1e-9)) ++blockSides;
    }
    check(blockSides == 4, "four sides stand on the slab, got " + std::to_string(blockSides));

    int slabTop = 0;
    for (int face = 0; face < mesh.faceCount(); ++face)
        if (mesh.faceNormal(face).z > 0.99 && near(mesh.faceCenter(face).z, 1.0, 1e-9)) ++slabTop;
    check(slabTop == 1, "the slab's top is one face, got " + std::to_string(slabTop));
}

/// The floor between two steps is the case the collapse does not build: its
/// corners are shared with the walls of the steps beside it, which the push
/// would meet at a corner instead of along an edge. The refusal is what keeps
/// that recognisable, instead of dragging those walls into trapezoids.
void testPushPastTwoWallsAtOnce()
{
    wb::Mesh mesh = wb::makeBox(wb::Vec3(0.0), wb::Vec3(2.0, 2.0, 1.0));
    const auto vertexAt = [&mesh](const wb::Vec3& point) {
        for (int index = 0; index < mesh.vertexCount(); ++index)
            if (glm::distance(mesh.vertices()[index].position, point) < 1e-9) return index;
        return -1;
    };
    // The edge a point lies on, so a second split finds the half that the first
    // one shortened.
    const auto edgeThrough = [&mesh](const wb::Vec3& point) {
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = mesh.halfEdges()[h];
            if (edge.next < 0) continue;
            const wb::Vec3 a = mesh.vertices()[edge.origin].position;
            const wb::Vec3 b = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
            const wb::Vec3 span = b - a;
            const double length = glm::length(span);
            if (length < 1e-9) continue;
            const double along = glm::dot(point - a, span) / (length * length);
            if (along <= 1e-9 || along >= 1.0 - 1e-9) continue;
            if (glm::length(point - (a + span * along)) > 1e-9) continue;
            return h;
        }
        return -1;
    };
    // The faces are found by where they are, because every split renumbers them.
    const auto faceFacing = [&mesh](const wb::Vec3& normal, double x) {
        for (int face = 0; face < mesh.faceCount(); ++face) {
            if (glm::dot(mesh.faceNormal(face), normal) < 0.99) continue;
            if (std::abs(mesh.faceCenter(face).x - x) > 0.5) continue;
            return face;
        }
        return -1;
    };
    const wb::Vec3 up(0.0, 0.0, 1.0);
    const wb::Vec3 front(0.0, -1.0, 0.0);
    const wb::Vec3 back(0.0, 1.0, 0.0);

    for (const double x : {0.7, 1.3}) {
        check(mesh.splitEdge(edgeThrough({x, 0.0, 1.0}), {x, 0.0, 1.0}) >= 0,
              "the front top edge is divided");
        check(mesh.splitEdge(edgeThrough({x, 2.0, 1.0}), {x, 2.0, 1.0}) >= 0,
              "the back top edge is divided");
        check(mesh.splitEdge(edgeThrough({x, 0.0, 0.0}), {x, 0.0, 0.0}) >= 0,
              "the front bottom edge is divided");
        check(mesh.splitEdge(edgeThrough({x, 2.0, 0.0}), {x, 2.0, 0.0}) >= 0,
              "the back bottom edge is divided");
    }

    // The front and back walls become three columns each, so the push stretches
    // the middle one instead of folding the whole wall.
    for (const double x : {0.7, 1.3}) {
        const int splitFront = faceFacing(front, 1.0);
        check(splitFront >= 0 && mesh.splitFace(splitFront, vertexAt({x, 0.0, 0.0}),
                                               vertexAt({x, 0.0, 1.0})),
              "the front wall is divided at x = " + std::to_string(x));
        const int splitBack = faceFacing(back, 1.0);
        check(splitBack >= 0 && mesh.splitFace(splitBack, vertexAt({x, 2.0, 0.0}),
                                              vertexAt({x, 2.0, 1.0})),
              "the back wall is divided at x = " + std::to_string(x));
    }

    for (const double x : {0.7, 1.3}) {
        const int splitTop = faceFacing(up, 1.0);
        check(splitTop >= 0 && mesh.splitFace(splitTop, vertexAt({x, 0.0, 1.0}),
                                             vertexAt({x, 2.0, 1.0})),
              "the top is divided at x = " + std::to_string(x));
    }
    checkValid(mesh, "after dividing the top and its side walls");

    const int left = faceFacing(up, 0.35);
    const int right = faceFacing(up, 1.65);
    check(left >= 0 && right >= 0, "the two outer strips are found");
    if (left < 0 || right < 0) return;

    check(mesh.extrudeFace(left, 0.5) >= 0, "the left strip becomes a step");
    check(mesh.extrudeFace(right, 0.8) >= 0, "the right strip becomes a taller step");

    // A step rebuilds the mesh, so the middle strip is found again by where it
    // is rather than by the index it had before the other two were raised.
    const int middle = faceFacing(up, 1.0);
    check(middle >= 0, "the middle strip is found between the steps");
    if (middle < 0) return;
    const double stepped = volumeOf(wb::triangulate(mesh));
    check(near(stepped, 4.0 + 0.7 * 2.0 * 0.5 + 0.7 * 2.0 * 0.8, 1e-9),
          "the two steps add their own volume");

    // Its corners are shared with the walls of the steps either side. Those
    // walls meet the push at a single corner rather than along a whole edge, so
    // they would be dragged into a trapezoid: the push is refused and the model
    // is left exactly as it was.
    wb::PushPullRefusal refusal = wb::PushPullRefusal::None;
    check(mesh.extrudeFace(middle, 1.0, false, &refusal) < 0,
          "a floor whose corners meet the steps' own walls is still refused");
    check(refusal == wb::PushPullRefusal::NeighbourWouldFold,
          "the refusal names the wall that would fold");
    check(near(volumeOf(wb::triangulate(mesh)), stepped, 1e-9),
          "the refused push leaves the model unchanged");
    checkValid(mesh, "after a refused push between two steps");
}

/// A procedural finish is sampled in its connected solid's own space, scaled so
/// the solid's longest side is one unit. The same material therefore has the
/// same proportion on a 40 mm cube and on a 40 m one, instead of being a flat
/// tone on the small object and a dense moiré on the large one.
void testFinishScaleFollowsTheObject()
{
    const auto finishSpan = [](double size) {
        wb::Mesh box = wb::makeBox(size);
        for (int face = 0; face < box.faceCount(); ++face)
            box.setFaceFinish(face, wb::FaceFinish::Oak);

        const wb::RenderMesh render = wb::triangulate(box);
        const std::vector<float>& points = render.triangleFinishPoints;
        check(points.size() == render.trianglePositions.size(),
              "a finished vertex carries one sample point, got " +
                  std::to_string(points.size()) + " floats for " +
                  std::to_string(render.trianglePositions.size()) + " coordinates");

        double longest = 0.0;
        double offCentre = 0.0;
        for (int axis = 0; axis < 3; ++axis) {
            double low = std::numeric_limits<double>::max();
            double high = std::numeric_limits<double>::lowest();
            for (std::size_t i = static_cast<std::size_t>(axis); i < points.size(); i += 3) {
                low = std::min(low, static_cast<double>(points[i]));
                high = std::max(high, static_cast<double>(points[i]));
            }
            longest = std::max(longest, high - low);
            offCentre = std::max(offCentre, std::abs(high + low));
        }
        return std::pair<double, double>{longest, offCentre};
    };

    for (double size : {0.04, 40.0}) {
        const auto span = finishSpan(size);
        check(near(span.first, 1.0, 1e-6),
              "a " + std::to_string(size) + " m solid spans one finish unit, got " +
                  std::to_string(span.first));
        check(span.second <= 1e-6,
              "the finish space is centred on the solid, off by " +
                  std::to_string(span.second));
    }

    // A model with no finish keeps the buffer empty instead of paying for it.
    check(wb::triangulate(wb::makeBox(1.0)).triangleFinishPoints.empty(),
          "an unfinished model has no finish points");
    check(wb::triangulate(wb::makeBox(1.0)).triangleFinishParams.empty(),
          "an unfinished model has no finish params");

    // Elongated solids orient the grain along their longest axis and scale
    // cross-grain coordinates so thin planks and posts keep their rings.
    {
        wb::Mesh plank = wb::makeBox(wb::Vec3(0.0), wb::Vec3(2.0, 0.15, 0.03));
        for (int face = 0; face < plank.faceCount(); ++face)
            plank.setFaceFinish(face, wb::FaceFinish::Oak);
        const wb::RenderMesh render = wb::triangulate(plank);
        check(render.triangleFinishParams.size() == (render.trianglePositions.size() / 3) * 4,
              "plank carries 4 finish params per vertex");
        check(std::abs(render.triangleFinishParams[0]) > 0.99f &&
                  render.triangleFinishParams[3] > 5.0f,
              "horizontal plank aligns grain along X with cross-grain compensation");
    }
    {
        wb::Mesh post = wb::makeBox(wb::Vec3(0.0), wb::Vec3(0.10, 0.10, 2.40));
        for (int face = 0; face < post.faceCount(); ++face)
            post.setFaceFinish(face, wb::FaceFinish::Oak);
        const wb::RenderMesh render = wb::triangulate(post);
        const std::vector<float>& params = render.triangleFinishParams;
        const bool hasParams = params.size() >= 4;
        const float axisZ = hasParams ? params[2] : 0.0f;
        const float crossScale = hasParams ? params[3] : 0.0f;
        check(hasParams && std::abs(axisZ) > 0.99f && crossScale > 5.0f,
              "vertical post aligns grain along Z with cross-grain compensation (params " +
                  std::to_string(params.size()) + ", axis z " + std::to_string(axisZ) +
                  ", cross " + std::to_string(crossScale) + ")");
    }

    // A cube has no long axis to call the grain. Its faces must not be split
    // into an arbitrary pair of cut ends: each face gets a grain direction in
    // its own plane, so no face normal is parallel to the axis the shader uses
    // to decide end grain.
    {
        wb::Mesh cube = wb::makeBox(1.0);
        for (int face = 0; face < cube.faceCount(); ++face)
            cube.setFaceFinish(face, wb::FaceFinish::Oak);
        const wb::RenderMesh render = wb::triangulate(cube);
        const std::size_t vertices = render.trianglePositions.size() / 3;
        bool everyFaceIsLongGrain = true;
        bool everyAxisIsFinite = true;
        for (std::size_t i = 0; i < vertices; ++i) {
            const float ax = render.triangleFinishParams[i * 4 + 0];
            const float ay = render.triangleFinishParams[i * 4 + 1];
            const float az = render.triangleFinishParams[i * 4 + 2];
            const float nx = render.triangleNormals[i * 3 + 0];
            const float ny = render.triangleNormals[i * 3 + 1];
            const float nz = render.triangleNormals[i * 3 + 2];
            if (!std::isfinite(ax) || !std::isfinite(ay) || !std::isfinite(az))
                everyAxisIsFinite = false;
            if (std::abs(ax * nx + ay * ny + az * nz) > 1e-4f)
                everyFaceIsLongGrain = false;
        }
        check(everyAxisIsFinite, "a cube gives every face a finite grain direction");
        check(everyFaceIsLongGrain,
              "a cube's faces all read as long grain, with no arbitrary end grain");
    }

    // A stored direction wins over the shape: the object says how it was sawn,
    // every one of its faces samples that axis, and only the faces across it read
    // as cut ends.
    {
        wb::Mesh cube = wb::makeBox(1.0);
        for (int face = 0; face < cube.faceCount(); ++face)
            cube.setFaceFinish(face, wb::FaceFinish::Oak);
        const std::vector<wb::Vec3> grain(static_cast<std::size_t>(cube.faceCount()),
                                          wb::Vec3(0.0, 0.0, 1.0));
        const wb::RenderMesh render = wb::triangulate(cube, grain);
        const std::size_t vertices = render.trianglePositions.size() / 3;
        int storedAxis = 0;
        int across = 0;
        for (std::size_t i = 0; i < vertices; ++i) {
            const float ax = render.triangleFinishParams[i * 4 + 0];
            const float ay = render.triangleFinishParams[i * 4 + 1];
            const float az = render.triangleFinishParams[i * 4 + 2];
            const float nx = render.triangleNormals[i * 3 + 0];
            const float ny = render.triangleNormals[i * 3 + 1];
            const float nz = render.triangleNormals[i * 3 + 2];
            if (std::abs(ax) < 1e-4f && std::abs(ay) < 1e-4f && std::abs(az - 1.0f) < 1e-4f)
                ++storedAxis;
            if (std::abs(ax * nx + ay * ny + az * nz) > 0.99f) ++across;
        }
        check(storedAxis == static_cast<int>(vertices),
              "a stored grain direction reaches every face of the object, got " +
                  std::to_string(storedAxis) + " of " + std::to_string(vertices));
        check(across == 12,
              "only the two faces across the stored direction read as cut ends, got " +
                  std::to_string(across) + " corners");
    }
}

/// A per-face grain direction reaches only the face that carries it: the face's
/// own override wins over the object's axis while its neighbour keeps the
/// object's stored direction.
void testPerFaceGrainOverride()
{
    wb::Mesh box = wb::makeBox(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 1.0, 1.0));
    for (int face = 0; face < box.faceCount(); ++face)
        box.setFaceFinish(face, wb::FaceFinish::Oak);

    int right = -1;
    int front = -1;
    for (int face = 0; face < box.faceCount(); ++face) {
        const wb::Vec3 normal = box.faceNormal(face);
        if (normal.x > 0.99) right = face;
        if (normal.y < -0.99) front = face;
    }
    check(right >= 0 && front >= 0, "the box has a right and a front face");

    std::vector<wb::Vec3> grain(static_cast<std::size_t>(box.faceCount()), wb::Vec3(1.0, 0.0, 0.0));
    grain[static_cast<std::size_t>(right)] = wb::Vec3(0.0, 0.0, 1.0);
    const wb::RenderMesh render = wb::triangulate(box, grain);

    int rightTriangles = 0;
    int frontTriangles = 0;
    bool rightUsesOverride = true;
    bool frontKeepsObject = true;
    for (int triangle = 0; triangle < render.triangleCount(); ++triangle) {
        const int face = render.triangleFaces[static_cast<std::size_t>(triangle)];
        if (face != right && face != front) continue;
        if (face == right) ++rightTriangles;
        else ++frontTriangles;
        for (int corner = 0; corner < 3; ++corner) {
            const std::size_t vertex = static_cast<std::size_t>(triangle) * 3 + corner;
            const float ax = render.triangleFinishParams[vertex * 4 + 0];
            const float ay = render.triangleFinishParams[vertex * 4 + 1];
            const float az = render.triangleFinishParams[vertex * 4 + 2];
            if (face == right) {
                if (std::abs(ax) > 1e-4f || std::abs(ay) > 1e-4f || std::abs(az - 1.0f) > 1e-4f)
                    rightUsesOverride = false;
            } else if (std::abs(ax - 1.0f) > 1e-4f || std::abs(ay) > 1e-4f ||
                       std::abs(az) > 1e-4f) {
                frontKeepsObject = false;
            }
        }
    }
    check(rightTriangles > 0 && frontTriangles > 0,
          "both faces are tessellated with their finish");
    check(rightUsesOverride, "the overridden face takes the face's own grain direction");
    check(frontKeepsObject, "the neighbouring face keeps the object's grain direction");
}

/// A seeded run of pushes, on whatever face the sequence lands on. Every
/// accepted edit has to leave a valid half-edge structure and a closed surface:
/// starting from a box, a push may be refused, but a success must not open a
/// hole or leave a T-junction. This is the property the hand-written cases could
/// only sample, and it is where a change to the step/meet/past rules would show
/// up as a regression on a shape nobody wrote down.
void testRandomPushesKeepTheSurfaceClosed()
{
    wb::Mesh mesh = wb::makeBox(1.0);
    std::mt19937 random(20261207u);
    std::uniform_real_distribution<double> distance(-0.6, 0.6);

    int accepted = 0;
    for (int step = 0; step < 40 && mesh.faceCount() > 0; ++step) {
        const int face =
            static_cast<int>(random() % static_cast<unsigned>(mesh.faceCount()));
        const double delta = distance(random);
        if (mesh.extrudeFace(face, delta) < 0) {
            checkValid(mesh, "after a refused random push");
            continue;
        }
        ++accepted;
        const std::string which = " on step " + std::to_string(step);
        checkValid(mesh, "after a random push");
        check(freeHalfEdges(mesh) == 0, "a random push left a hole in the solid" + which);
        check(mesh.faceCount() > 0, "a random push removed every face" + which);
    }

    check(accepted > 0, "the random push sequence was refused entirely");
}

/// A free cap face left by an old detached push can be saved apart from the
/// shell behind it. Repairing the file has to weld it onto that open rim and
/// flip it outward so the box is a closed solid again.
void testRepairingDetachedCaps()
{
    wb::Mesh mesh = wb::makeBox(wb::Vec3(0.02, 0.0, 0.0), wb::Vec3(0.12, 0.01, 0.1));
    int left = -1;
    for (int face = 0; face < mesh.faceCount(); ++face)
        if (mesh.faceNormal(face).x < -0.99) left = face;
    check(left >= 0, "the box's left face is found");
    if (left < 0) return;

    const std::vector<int> loop = mesh.faceLoop(left);
    check(mesh.removeFace(left), "the left face is left open for the detached cap");
    std::vector<int> detached;
    for (int vertex : loop)
        detached.push_back(mesh.addVertex(mesh.vertices()[static_cast<std::size_t>(vertex)].position));
    std::reverse(detached.begin(), detached.end());
    check(mesh.addFace(detached) >= 0, "an inward-facing free cap is added");
    check(freeHalfEdges(mesh) == 8, "the free cap and the open rim are both open, got " +
                                         std::to_string(freeHalfEdges(mesh)) + " free half-edges");

    check(mesh.repairDetachedCaps(), "the detached cap is welded onto its rim");
    check(mesh.faceCount() == 6 && mesh.vertexCount() == 8,
          "the box is whole again, got " + topology(mesh));
    check(freeHalfEdges(mesh) == 0, "the repaired box has no open rim, got " +
                                        std::to_string(freeHalfEdges(mesh)) + " free half-edges");
    check(near(volumeOf(wb::triangulate(mesh)), 0.0001, 1e-9),
          "the repaired box has its full volume, got " +
              std::to_string(volumeOf(wb::triangulate(mesh))));
    bool outward = false;
    for (int face = 0; face < mesh.faceCount(); ++face)
        if (mesh.faceNormal(face).x < -0.99 && mesh.faceCenter(face).x < 0.03) outward = true;
    check(outward, "the repaired cap faces outward");
    checkValid(mesh, "after repairing a detached cap");
}

/// Adjacent router cuts on a box: each cut must trim the earlier strips
/// cleanly. The second edge used to reuse the first chamfer face as its end
/// cap and bend that face into a non-planar polygon, breaking the first cut.
void testRoutingAdjacentBoxEdges()
{
    const auto topEdgeFacing = [](const wb::Mesh& mesh, wb::Vec3 sideNormal) {
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const wb::HalfEdge& edge = mesh.halfEdges()[h];
            if (edge.twin < 0 || edge.face < 0) continue;
            if (mesh.faces()[edge.face].normal.z < 0.99) continue;
            const wb::HalfEdge& twin = mesh.halfEdges()[edge.twin];
            if (twin.face < 0) continue;
            if (glm::dot(mesh.faces()[twin.face].normal, sideNormal) < 0.99) continue;
            const wb::Vec3& p0 = mesh.vertices()[edge.origin].position;
            const wb::Vec3& p1 = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
            if (near(p0.z, 1.0, 1e-6) && near(p1.z, 1.0, 1e-6)) return h;
        }
        return -1;
    };
    const auto facesArePlanar = [](const wb::Mesh& mesh) {
        for (int f = 0; f < mesh.faceCount(); ++f) {
            const std::vector<int> loop = mesh.faceLoop(f);
            if (loop.size() < 3) return false;
            const wb::Vec3 normal = mesh.faceNormal(f);
            const wb::Vec3& origin = mesh.vertices()[loop.front()].position;
            for (int vertex : loop) {
                if (std::abs(glm::dot(mesh.vertices()[vertex].position - origin, normal)) > 1e-6)
                    return false;
            }
        }
        return true;
    };
    const std::vector<wb::Vec3> sides = {{0.0, -1.0, 0.0}, {1.0, 0.0, 0.0},
                                         {0.0, 1.0, 0.0}, {-1.0, 0.0, 0.0}};

    // Four chamfered top edges: each edge loses its own wedge and the ones
    // beside it shorten it, so the volume steps are 0.005, 0.004667,
    // 0.004667, 0.004667. Adjacent chamfer faces meet in a straight miter
    // edge at every shared corner; no extra flat cap face is needed.
    {
        const wb::RouterBit chamfer{wb::RouterBitKind::Chamfer, 0.1, 0.1, 45.0, true};
        const double expectedVolume[] = {0.995, 0.990333, 0.985667, 0.981333};
        const int expectedFaces[] = {7, 8, 9, 10};
        wb::Mesh box = wb::makeBox(1.0);
        for (std::size_t i = 0; i < sides.size(); ++i) {
            const int edge = topEdgeFacing(box, sides[i]);
            wb::RouterRefusal refusal = wb::RouterRefusal::None;
            const int first = edge >= 0 ? box.routerEdge(edge, chamfer, &refusal) : -1;
            const std::string step = " on chamfer " + std::to_string(i + 1);
            check(first >= 0 && refusal == wb::RouterRefusal::None,
                  "the chamfer cut succeeds" + step);
            checkValid(box, "after an adjacent chamfer");
            check(facesArePlanar(box), "every face stays planar" + step);
            check(box.faceCount() == expectedFaces[i],
                  "the chamfer face count is right" + step + ", got " +
                      std::to_string(box.faceCount()));
            const double volume = volumeOf(wb::triangulate(box));
            check(near(volume, expectedVolume[i], 1e-5),
                  "the chamfer removes the right volume" + step + ", got " +
                      std::to_string(volume));
            check(freeHalfEdges(box) == 0, "the solid stays closed" + step);
        }
    }

    // The same adjacent-edge case for round-over and rabbeting bits.
    for (const wb::RouterBit& bit :
         {wb::RouterBit{wb::RouterBitKind::RoundOver, 0.1, 0.1, 45.0, true},
          wb::RouterBit{wb::RouterBitKind::Rabbet, 0.1, 0.05, 45.0, true}}) {
        wb::Mesh box = wb::makeBox(1.0);
        for (std::size_t i = 0; i < 2; ++i) {
            const int edge = topEdgeFacing(box, sides[i]);
            wb::RouterRefusal refusal = wb::RouterRefusal::None;
            const int first = edge >= 0 ? box.routerEdge(edge, bit, &refusal) : -1;
            const std::string step = std::string(bit.kind == wb::RouterBitKind::RoundOver
                                                     ? "round-over "
                                                     : "rabbet ") +
                                     std::to_string(i + 1);
            check(first >= 0 && refusal == wb::RouterRefusal::None,
                  step + " succeeds (edge " + std::to_string(edge) + " refusal " +
                      std::to_string(static_cast<int>(refusal)) + ")");
            checkValid(box, "after an adjacent router cut");
            check(facesArePlanar(box), "every face stays planar after " + step);
            check(freeHalfEdges(box) == 0, "the solid stays closed after " + step);
            const double volume = volumeOf(wb::triangulate(box));
            check(volume > 0.9 && volume < 1.0, "the volume drops after " + step);
        }
        check(box.faceCount() > 8, "both edges add their profiled faces");
    }

    // A round-over on all twelve edges of a box. A small bit leaves thin
    // slivers where two round-over strips meet near a corner. Trimming one
    // takes a split with a temporary open boundary that the new profile face
    // fills later; the split guard used to refuse it once a side face already
    // carried a round-over from the bottom edge.
    {
        const wb::RouterBit round{wb::RouterBitKind::RoundOver, 0.01, 0.01, 45.0, true};
        wb::Mesh box = wb::makeBox(1.0);
        const auto edgeBetween = [&](wb::Vec3 nA, wb::Vec3 nB, wb::Vec3 axis, double coord) {
            for (int h = 0; h < box.halfEdgeCount(); ++h) {
                const wb::HalfEdge& edge = box.halfEdges()[h];
                if (edge.twin < 0 || edge.face < 0 || edge.twin <= h) continue;
                const wb::HalfEdge& twin = box.halfEdges()[edge.twin];
                if (twin.face < 0) continue;
                const wb::Vec3 fa = box.faces()[edge.face].normal;
                const wb::Vec3 fb = box.faces()[twin.face].normal;
                const bool match = (glm::dot(fa, nA) > 0.99 && glm::dot(fb, nB) > 0.99) ||
                                   (glm::dot(fa, nB) > 0.99 && glm::dot(fb, nA) > 0.99);
                if (!match) continue;
                const wb::Vec3 p0 = box.vertices()[edge.origin].position;
                const wb::Vec3 p1 = box.vertices()[twin.origin].position;
                if (std::abs(glm::dot(p0, axis) - coord) > 1e-6) continue;
                if (std::abs(glm::dot(p1, axis) - coord) > 1e-6) continue;
                return fa.z >= fb.z ? h : edge.twin;
            }
            return -1;
        };
        struct RouteSpec {
            const char* name;
            wb::Vec3 first;
            wb::Vec3 second;
            wb::Vec3 axis;
            double coord;
        };
        const std::vector<RouteSpec> edges = {
            {"bottom front", {0.0, 0.0, -1.0}, {0.0, -1.0, 0.0}, {0.0, 0.0, 1.0}, 0.0},
            {"bottom right", {0.0, 0.0, -1.0}, {1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, 0.0},
            {"bottom back", {0.0, 0.0, -1.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}, 0.0},
            {"bottom left", {0.0, 0.0, -1.0}, {-1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, 0.0},
            {"top front", {0.0, 0.0, 1.0}, {0.0, -1.0, 0.0}, {0.0, 0.0, 1.0}, 1.0},
            {"top right", {0.0, 0.0, 1.0}, {1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, 1.0},
            {"top back", {0.0, 0.0, 1.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}, 1.0},
            {"top left", {0.0, 0.0, 1.0}, {-1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, 1.0},
            {"side x1y0", {1.0, 0.0, 0.0}, {0.0, -1.0, 0.0}, {0.0, 1.0, 0.0}, 0.0},
            {"side x1y1", {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {1.0, 0.0, 0.0}, 1.0},
            {"side x0y1", {-1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 1.0, 0.0}, 1.0},
            {"side x0y0", {-1.0, 0.0, 0.0}, {0.0, -1.0, 0.0}, {1.0, 0.0, 0.0}, 0.0},
        };
        for (const RouteSpec& spec : edges) {
            const int edge = edgeBetween(spec.first, spec.second, spec.axis, spec.coord);
            wb::RouterRefusal refusal = wb::RouterRefusal::None;
            const int first = edge >= 0 ? box.routerEdge(edge, round, &refusal) : -1;
            const std::string step = std::string(" on the ") + spec.name + " edge";
            check(first >= 0 && refusal == wb::RouterRefusal::None,
                  std::string("the round-over succeeds") + step +
                      " (edge " + std::to_string(edge) + " refusal " +
                      std::to_string(static_cast<int>(refusal)) + ")");
            const std::string after = std::string("after rounding") + step;
            checkValid(box, after.c_str());
            check(facesArePlanar(box), std::string("every face stays planar") + step);
            check(freeHalfEdges(box) == 0, std::string("the solid stays closed") + step);
        }
        const double volume = volumeOf(wb::triangulate(box));
        check(near(volume, 0.999743817, 1e-5),
              "all twelve round-overs remove the right volume, got " +
                  std::to_string(volume));
        check(box.faceCount() > 90, "all twelve round-overs add their profiled faces");
    }
}

int main()
{
    testBoxTopology();
    testRoutingAdjacentBoxEdges();
    testBoxOrientation();
    testSegmentCollisionAndSupport();
    testStickyGeometry();
    testCoplanarMerge();
    testMergeLeavesCornersAlone();
    testDegenerateInput();
    testExtrusion();
    testPushingAStitchedFace();
    testMillimetreSolidPushPull();
    testErasingEdges();
    testSplittingASharedEdge();
    testPushingThroughTheFarSide();
    testSplitSidePushCutsAnOpenNotch();
    testPushOnHalfADividedTopBecomesAStep();
    testRingTopPushesIntoCollar();
    testPushIntoADividedTopCutsAStep();
    testExtrudeChainStandsVolumesApart();
    testPushLandingOnAFaceLeavesOneFace();
    testStepLandingOnTheEdgeOfAnotherPart();
    testSoftenedEdgesShadeAsOneSurface();
    testMovingFacesFreely();
    testSplittingAFaceWithAnInnerLoop();
    testFilletingEdges();
    routerCornersStayClosed();
    routerInsetMovesTheCut();
    testFarGeometryKeepsDoubleLinePositions();
    testCopyWithoutIndicesKeepsRouterCuts();
    testVertexNearAndFacesInBox();
    testRoutingEdges();
    testNoOpEditsAndRefusedFaces();
    testMultipleHoles();
    testOffsetAndPushOnAHoledFace();
    testOffsetWithAFilledOpening();
    testPolygonCrossingAFaceBoundary();
    testPolygonTouchingAnOpeningRimSucceeds();
    testPolygonCrossingAHoledFaceKeepsOpening();
    testSplittingAndErasingHoleBoundaries();
    testFilletingAHoledFace();
    testErasingASplitVertex();
    testMergingCoplanarFacesWithHoles();
    testPushingAFaceDrawnInsideAnother();
    testShapeTouchingAFaceBoundaryStaysWatertight();
    testShapeOverASolidEdgeKeepsTheOverhang();
    testRecessIntoASolid();
    testPushPastAStep();
    testPushPastTheWallsAroundARecess();
    testPushPastTwoWallsAtOnce();
    testFinishScaleFollowsTheObject();
    testPerFaceGrainOverride();
    testRandomPushesKeepTheSurfaceClosed();
    testRepairingDetachedCaps();

    if (g_failures == 0) {
    std::printf("kernel_test: PASS\n");
        return 0;
    }
    std::printf("kernel_test: %d failure(s)\n", g_failures);
    return 1;
}
