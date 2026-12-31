// Push/pull, drilled openings and ctrl-extrude tests.
#include "tools_test_support.h"

namespace {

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

}  // namespace

void runPushPullToolTests()
{
    aRefusedPullKeepsTheDrag();
    pushPullExtrudesFace();
    pushPullKeepsTrackingTheCursorAfterAZoom();
    pushPullWorksAtCloseZoom();
    pushPullSplitSideFormsUndividedL();
    pushPullAndNewBoxWorkWithFlaps();
    editsWorkOnAModelWithFlaps();
    extrudedCircleWallsSoften();
    smoothCircleSurfaceIsOneFace();
    pushPullRefusesCurvedSurface();
    drillAndFillOpening();
    pushPullToFace();
    pushPullIgnoresNonParallelFaces();
    pushPullTracksThePointerInPerspective();
    pushPullIgnoresCameraPanDrag();
    pushPullTracksThePointerAfterAnOrbit();
    pushPullFollowsSidewaysPointerMotion();
    pushPullOnHalfADividedTop();
    pushPullPassesTheStep();
    pushPullMeetsTheStep();
    ctrlPushBuildsANewVolume();
    ctrlLatchesAndTypedPullsRetarget();
    pushPullSnapsToAParallelPlane();
    pushPullFollowsThePointer();
    aRefusedPushSaysWhy();
    aPushLeavesTheSelectionOnItsOwnFace();
    pushThroughAnotherSolidIsRefused();
}
