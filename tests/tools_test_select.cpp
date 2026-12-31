// Selection, box select, picking and hidden-geometry tests.
#include "tools_test_support.h"

namespace {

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

}  // namespace

void runSelectToolTests()
{
    facePickingIncludesItsBoundary();
    boxSelectDeletesObjectWithItsBorder();
    curveSelectionTakesWholeCircle();
    selectionPicksAndBoxes();
    boxSelectTakesWhatItTouches();
    selectionPicksEdgesAndVertices();
    selectionBoxesLooseLinesAndVertices();
    selectPromptNamesTheNextStep();
    hiddenGeometryIsNotPicked();
    hiddenGeometryIsNotPickedByRouterFilletRotateAndScale();
    xraySnapsThroughTheGlass();
    theFaceUnderTheCursorBeatsHiddenGeometry();
    pointOnAnEdgeSurvivesAndDeletes();
    selectionSurvivesUndo();
    faceInferenceIsDepthOrdered();
    picksFacesWithOpenings();
    objectToolsTakeTheWholeComponent();
    componentEdgesPickTheWholeObject();
    pointsFromTheLineToolAreTheirOwnEntity();
    drawnLinesCanBeSelectedAndDeleted();
    pointsOnAnEdgeCanBeDeleted();
    selectionBelowTheGroundIsMeasured();
    aSmallFaceIsPickedByItsMiddle();
    aThinFaceIsPickedByItsMiddle();
}
