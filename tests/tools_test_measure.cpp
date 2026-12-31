// Tape measure, protractor, dimensions, guides, text and labels tests.
#include "tools_test_support.h"

namespace {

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

}  // namespace

void runMeasureToolTests()
{
    guideIsSelectableAlongItsWholeLine();
    tapeMeasureLeavesAGuide();
    tapeMeasurePlacesADimension();
    dimensionsCanBeEdited();
    protractorReadsAnglesInThePlane();
    protractorProjectsIntoTheMeasuringPlane();
    guidesSnapPoints();
    selectingAGuideDeletesIt();
    textToolPlacesALabel();
    textTakesAPointAndALine();
    labelsSelectAndDelete();
    aLineFollowsAProtractorGuide();
}
