// Groups, components, linked placements and scenes tests.
#include "tools_test_support.h"

namespace {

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

}  // namespace

void runComponentTests()
{
    groupingMovesFacesBetweenGroups();
    componentEditScopesSelection();
    hideRestOfModelFiltersRenderToTheComponent();
    componentInstancesShareTheDefinition();
    linkedPlacementsPickAndTransform();
    linkedPlacementHandlesAndEraser();
    linkedPlacementsCopyAppearance();
    placementsCanBeRenamedAndExploded();
    placementsCanBeCopied();
    nestedComponentTreeRendersAndPicks();
    nestedPlacementsCopyExplodeAndPrune();
    facelessAssemblyLifecycle();
    editingAComponentCapturesNewFaces();
    componentNamesAreUnique();
    groupNamesAreUnique();
    makingAPlacementUniqueLeavesTheOriginalAlone();
    nestedAssembliesCanBeMadeUnique();
    hidingPlacementsIsUndoableAndScenesCaptureIt();
    scenesAreSavedRenamedAndRemovedWithUndo();
}
