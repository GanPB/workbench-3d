// Board, mate, notch, router, fillet, paint and snapping tests.
#include "tools_test_support.h"

namespace {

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

}  // namespace

void runBoardToolTests()
{
    filletToolRoundsAnEdge();
    boardToolPlacesQuickStock();
    routerToolCutsEdgeProfiles();
    woodworkingDemoWalkthrough();
    singleDovetailIsBoundedOnALargeFace();
    boardSnappingAssemblesBoards();
    movingUngroupedBoardsAndFittingCutPieces();
    groupedBoardsMadeComponentsStillSnap();
    stackingBoxesIsStraightforward();
    paintToolFillsWholeComponent();
    dovetailMateAfterNewBoard();
    mateToolLaysBoardOnAFace();
    notchSnapSeatsHalfLaps();
}
