// Move, rotate, scale, offset, copy, array and paste tests.
#include "tools_test_support.h"

namespace {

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

}  // namespace

void runMoveToolTests()
{
    altCopiesWhileMoving();
    moveTranslatesFaces();
    aMoveDragsTheObjectWithTheCursor();
    moveFollowsThePointerInHeight();
    moveIsNotCapturedByAWorldAxis();
    moveWorksInALevelView();
    moveClickAtBaseAcceptsTheMove();
    offsetKeepsThePlaneTiled();
    nonUniformScale();
    rotateAndScaleSelection();
    moveFollowsThePointerWithoutStickingToItself();
    moveKeepsFollowingAboveTheHorizon();
    movingAComponentFollowsThePointer();
    moveCommitsAtTheCursorsHeight();
    moveSnapsToAnotherCorner();
    aMoveLandsOnAFace();
    aRefusedTypedResizeSaysWhy();
    scaleHandleScalesOneAxis();
    scaleHandleCanMirrorThroughThePivot();
    offsetCanBeCorrectedAfterCommit();
    aCameraMoveDoesNotChangeALiveDrag();
    drawnLinesTransformWithTheSelection();
    copyAndPasteGeometry();
    arraysRepeatFacesAndPlacements();
    copyingEdgesAndVerticesRepeatsThem();
    rotatedArraysRepeatAroundPivot();
    scaleTypedTargetSizeAndSnapping();
}
