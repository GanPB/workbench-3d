// Eraser, delete and edge-heal tests.
#include "tools_test_support.h"

namespace {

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

}  // namespace

void runEraserToolTests()
{
    eraserRemovesGeometry();
    eraserDragMarksAndDeletesItsWholePath();
    erasingAFaceKeepsItsBorder();
    eraserDeletesTheBordersOfWhatItErases();
    erasingLinesInsideACircleKeepsTheMeshValid();
    eraserErasesMeshEdges();
    deletingACutEndpointDissolvesTheLine();
    deletingAComponentMemberDeletesTheComponent();
    deleteRemovesTheSelection();
    eraserRemovesTextLabels();
    redrawingADeletedEdgeRestoresBothFaces();
    eraserErasesAGuideInFrontOfAFace();
    eraserTakesADrawnLineOnAFace();
}
