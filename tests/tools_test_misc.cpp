// Undo, stable ids, softening and other cross-tool tests.
#include "tools_test_support.h"

namespace {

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

}  // namespace

void runMiscTests()
{
    undoAndRedo();
    softeningIgnoresEdgesAlreadySoftened();
    toolsAbandonAHalfFinishedAction();
    stableIdsKeepSelectionAndGroups();
    identityTransformRecordsNothing();
}
