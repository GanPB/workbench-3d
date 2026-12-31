// Cancel tests: one per tool. Every tool must abandon a half-finished action
// on Esc / tool change through `cancel()`, without touching the document, and
// leave itself ready for a fresh action.
#include "tools_test_support.h"

namespace {

/// A thin box: four ground corners pushed up by 200 mm.
void makeBlock(wb::Document& document)
{
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                            wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the cancel-test block is drawn");
    check(document.extrudeFace(0, 0.2) >= 0, "the cancel-test block has height");
}

void cancelLineTool()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    const std::uint64_t revision = document.revision();

    wb::LineTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the line anchor is placed");
    check(tool.hasAnchor(), "the line tool holds an anchor before cancel");
    tool.cancel();
    check(!tool.hasAnchor(), "cancel drops the line anchor");
    check(tool.previewLines().empty(), "cancel clears the line preview");
    check(document.revision() == revision, "cancel leaves the document unchanged");
}

void cancelRectangleTool()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::RectangleTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "the rectangle corner is placed");
    check(tool.hasCorner(), "the rectangle tool holds a corner before cancel");
    tool.cancel();
    check(!tool.hasCorner(), "cancel drops the rectangle corner");
    check(tool.previewLines().empty() && tool.previewFaces().empty(),
          "cancel clears the rectangle preview");
    check(document.mesh().faceCount() == 0, "cancel adds no face");
}

void cancelCircleTool()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    const std::uint64_t revision = document.revision();

    wb::CircleTool tool(document, 24, "Circle");
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))),
          "the circle centre is placed");
    check(tool.hasCentre(), "the circle tool holds a centre before cancel");
    tool.cancel();
    check(!tool.hasCentre(), "cancel drops the circle centre");
    check(tool.previewLines().empty(), "cancel clears the circle preview");
    check(document.revision() == revision, "cancel leaves the document unchanged");
}

void cancelArcTool()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::ArcTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(-1.0, 0.0, 0.0))), "the arc start is set");
    check(!tool.click(queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.0))), "the arc end is set");
    check(tool.hasStart() && tool.hasEnd(), "the arc tool holds both ends before cancel");
    tool.cancel();
    check(!tool.hasStart() && !tool.hasEnd(), "cancel drops both arc ends");
    check(tool.previewLines().empty(), "cancel clears the arc preview");
    check(document.looseEdges().empty(), "cancel leaves no arc chain");
}

void cancelSelectTool()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});

    wb::SelectTool tool(document);
    tool.activate();
    tool.hover(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
    check(tool.hoveredKind() != wb::SelectionKind::None,
          "the select tool hovers a face before cancel");
    tool.cancel();
    check(tool.hoveredKind() == wb::SelectionKind::None && tool.hoveredFace() < 0,
          "cancel clears the select hover");
}

void cancelMoveTool()
{
    Camera camera = testCamera();
    wb::Document document;
    makeBlock(document);
    int top = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        if (document.mesh().faceNormal(face).z > 0.9) top = face;
    check(top >= 0, "the block has a top face");

    wb::MoveTool tool(document);
    tool.activate();
    tool.setSelection({top});
    const wb::InferQuery base = queryAt(camera, document, wb::Vec3(0.5, 0.5, 0.2));
    tool.hover(base);
    check(!tool.click(base), "the move drag starts at the base");
    check(tool.hasBase() && document.moveInProgress(),
          "the move drag is live before cancel");
    tool.hover(queryAt(camera, document, wb::Vec3(0.8, 0.5, 0.2)));
    tool.cancel();
    check(!tool.hasBase() && !document.moveInProgress(),
          "cancel abandons the move drag");
    check(!document.moveInProgress(), "the document has no live move after cancel");
    check(near(document.mesh().faceCenter(top).x, 0.5, 1e-9),
          "cancel puts the moved top back where it started");
}

void cancelMateTool()
{
    Camera camera = testCamera();
    wb::Document document;
    const int target = document.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.4, 0.05, 0.1, "Top");
    const int moving = document.addBoard(wb::Vec3(0.6, 0.2, 0.0), 0.3, 0.05, 0.1, "Leg");
    check(target > 0 && moving > 0, "the mate test adds two boards");
    const std::uint64_t revision = document.revision();

    wb::MateTool tool(document);
    tool.activate();
    const wb::Vec3 source(0.75, 0.25, 0.05);
    tool.hover(queryAt(camera, document, source));
    check(!tool.click(queryAt(camera, document, source)), "the mate source is picked");
    check(tool.hasSource(), "the mate tool holds a source board before cancel");
    tool.cancel();
    check(!tool.hasSource(), "cancel drops the mate source board");
    check(tool.previewLines().empty(), "cancel clears the mate preview");
    check(document.revision() == revision, "cancel leaves the document unchanged");
}

void cancelOffsetTool()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    const std::uint64_t revision = document.revision();

    wb::OffsetTool tool(document);
    tool.activate();
    const wb::InferQuery centre = queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0));
    tool.hover(centre);
    check(!tool.click(centre), "the offset face is picked");
    check(tool.hasFace(), "the offset tool holds a face before cancel");
    check(tool.previewDistance(0.5), "the offset previews before cancel");
    tool.cancel();
    check(!tool.hasFace(), "cancel drops the offset face");
    check(tool.previewLines().empty(), "cancel clears the offset preview");
    check(document.revision() == revision, "cancel leaves the document unchanged");
}

void cancelFilletTool()
{
    Camera camera = testCamera();
    camera.orbit(-0.4, 0.4);
    wb::Document document;
    makeBlock(document);
    const double before = volume(document);
    const std::uint64_t revision = document.revision();

    wb::FilletTool tool(document);
    tool.activate();
    const wb::InferQuery edge = queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.2), 8.0);
    tool.hover(edge);
    check(!tool.click(edge), "the fillet edge is picked");
    check(tool.hasEdge(), "the fillet tool holds an edge before cancel");
    check(tool.previewRadius(0.05), "the fillet previews before cancel");
    tool.cancel();
    check(!tool.hasEdge(), "cancel drops the fillet edge");
    check(tool.previewLines().empty(), "cancel clears the fillet preview");
    check(document.revision() == revision, "cancel leaves the document unchanged");
    check(near(volume(document), before, 1e-9), "cancel leaves the solid's volume unchanged");
}

void cancelRouterTool()
{
    Camera camera = testCamera();
    camera.orbit(-0.4, 0.4);
    wb::Document document;
    makeBlock(document);
    const double before = volume(document);
    const std::uint64_t revision = document.revision();

    wb::RouterTool tool(document);
    tool.activate();
    tool.hover(queryAt(camera, document, wb::Vec3(1.0, 0.0, 0.2), 8.0));
    check(tool.hasEdge(), "the router tool hovers an edge before cancel");
    check(!tool.previewLines().empty(), "the router shows a cut preview before cancel");
    tool.cancel();
    check(!tool.hasEdge(), "cancel drops the router edge");
    check(tool.previewLines().empty(), "cancel clears the router preview");
    check(document.revision() == revision, "cancel leaves the document unchanged");
    check(near(volume(document), before, 1e-9), "cancel leaves the solid's volume unchanged");
}

void cancelJointTool()
{
    Camera camera = testCamera();
    wb::Document document;
    document.addFace({{0.0, 0.0, 0.0}, {0.2, 0.0, 0.0}, {0.2, 0.1, 0.0}, {0.0, 0.1, 0.0}});
    check(document.extrudeFace(0, 0.02) >= 0, "the joint board is built");
    const std::uint64_t revision = document.revision();

    wb::JointTool tool(document);
    tool.setPreset(wb::JointPreset::Rabbet);
    tool.activate();
    tool.hover(queryAt(camera, document, wb::Vec3(0.1, 0.002, 0.02)));
    check(tool.hasFace(), "the joint tool hovers a face before cancel");
    check(!tool.previewLines().empty(), "the joint footprint is previewed before cancel");
    tool.cancel();
    check(!tool.hasFace(), "cancel drops the joint face");
    check(tool.previewLines().empty(), "cancel clears the joint preview");
    check(document.revision() == revision, "cancel leaves the document unchanged");
}

void cancelBoardTool()
{
    Camera camera = testCamera();
    wb::Document document;

    wb::BoardTool tool(document);
    tool.activate();
    tool.hover(queryAt(camera, document, wb::Vec3(1.0, 2.0, 0.0)));
    check(tool.hasPoint(), "the board tool hovers a placement point before cancel");
    check(!tool.previewLines().empty(), "the board preview is drawn before cancel");
    tool.cancel();
    check(!tool.hasPoint(), "cancel drops the board placement point");
    check(tool.previewLines().empty(), "cancel clears the board preview");
    check(document.mesh().faceCount() == 0, "cancel places no board");
}

void cancelRotateTool()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 1.0, 0.0}, {0.0, 1.0, 0.0}});
    const std::uint64_t revision = document.revision();

    wb::RotateTool tool(document);
    tool.activate();
    tool.setSelection({0}, {}, {});
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "the rotate pivot is placed");
    check(tool.hasPivot(), "the rotate tool holds a pivot before cancel");
    tool.hover(queryAt(camera, document, wb::Vec3(0.0, 2.0, 0.0)));
    tool.cancel();
    check(!tool.hasPivot(), "cancel drops the rotate pivot");
    check(tool.previewLines().empty(), "cancel clears the rotate preview");
    check(document.revision() == revision, "cancel leaves the document unchanged");
}

void cancelScaleTool()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 1.0, 0.0}, {0.0, 1.0, 0.0}});
    const std::uint64_t revision = document.revision();

    wb::ScaleTool tool(document);
    tool.activate();
    tool.setSelection({0}, {}, {});
    tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0)));
    check(tool.hasPivot(), "the scale tool holds a pivot before cancel");
    tool.hover(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0)));
    tool.cancel();
    check(!tool.hasPivot() && !tool.hasReference(), "cancel drops the scale pivot and reference");
    check(tool.boundary().empty() && tool.previewLines().empty(),
          "cancel clears the scale outline and preview");
    check(document.revision() == revision, "cancel leaves the document unchanged");
}

void cancelTapeMeasureTool()
{
    wb::Document document;
    Camera camera = testCamera();

    wb::TapeMeasureTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))),
          "the tape start is placed");
    tool.hover(queryAt(camera, document, wb::Vec3(3.0, 4.0, 0.0)));
    check(tool.hasStart() && !tool.previewLines().empty(),
          "the tape holds a start and previews before cancel");
    tool.cancel();
    check(!tool.hasStart(), "cancel drops the tape start");
    check(tool.previewLines().empty(), "cancel clears the tape preview");
    check(document.guides().empty(), "cancel leaves no guide");
}

void cancelDimensionEditTool()
{
    wb::Document document;
    Camera camera = testCamera();
    check(document.addDimension(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                               wb::Vec3(0.0, 1.0, 0.0)),
          "a dimension is placed");
    const wb::Vec3 before = document.dimensions().front().offset;
    const std::uint64_t revision = document.revision();

    wb::DimensionEditTool tool(document);
    check(tool.begin(0, wb::DimensionEditTool::Part::Line), "the dimension line can be grabbed");
    check(tool.hover(queryAt(camera, document, wb::Vec3(1.0, 2.0, 0.0))),
          "the dimension edit previews a new offset");
    tool.cancel();
    check(!tool.active(), "cancel ends the dimension edit");
    check(document.revision() == revision, "cancel leaves the document unchanged");
    check(near(document.dimensions().front().offset.y, before.y, 1e-12),
          "cancel leaves the dimension offset where it was");
}

void cancelProtractorTool()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    const std::uint64_t revision = document.revision();

    wb::ProtractorTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(0.0, 0.0, 0.0))), "the protractor pivot is set");
    check(!tool.click(queryAt(camera, document, wb::Vec3(2.0, 0.0, 0.0))),
          "the protractor base edge is set");
    tool.hover(queryAt(camera, document, wb::Vec3(0.0, 2.0, 0.0)));
    check(tool.hasPivot() && tool.hasBase() && !tool.previewLines().empty(),
          "the protractor holds its corner and edge before cancel");
    tool.cancel();
    check(!tool.hasPivot() && !tool.hasBase(), "cancel drops the protractor corner and edge");
    check(tool.previewLines().empty(), "cancel clears the protractor preview");
    check(document.revision() == revision, "cancel leaves the document unchanged");
}

void cancelTextTool()
{
    wb::Document document;
    Camera camera = testCamera();
    const std::uint64_t revision = document.revision();

    wb::TextTool tool(document);
    tool.activate();
    check(!tool.click(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0))), "the text anchor is set");
    check(!tool.click(queryAt(camera, document, wb::Vec3(2.0, 2.0, 0.0))),
          "the text line end is set");
    check(tool.hasAnchor() && tool.hasLine(), "the text tool holds its anchor and line before cancel");
    tool.cancel();
    check(!tool.hasAnchor() && !tool.hasLine(), "cancel drops the text anchor and line");
    check(document.texts().empty(), "cancel places no label");
    check(document.revision() == revision, "cancel leaves the document unchanged");
}

void cancelEraserTool()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addEdge(wb::Vec3(9.0, 0.0, 0.0), wb::Vec3(11.0, 0.0, 0.0));
    const std::uint64_t revision = document.revision();

    wb::EraserTool tool(document);
    tool.activate();
    tool.beginStroke(queryAt(camera, document, wb::Vec3(10.0, 0.0, 0.0), 8.0));
    check(tool.stroking() && tool.markedCount() > 0,
          "the eraser stroke marks geometry before cancel");
    tool.cancel();
    check(!tool.stroking(), "cancel ends the eraser stroke");
    check(tool.markedCount() == 0, "cancel clears the eraser marks");
    check(tool.previewLines().empty(), "cancel clears the eraser preview");
    check(document.looseEdges().size() == 1, "cancel removes no edge");
    check(document.revision() == revision, "cancel leaves the document unchanged");
}

void cancelPaintTool()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    const std::uint64_t revision = document.revision();

    wb::PaintTool tool(document);
    tool.activate();
    tool.setMaterial(wb::Material::finishOf(wb::FaceFinish::Oak));
    tool.hover(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0)));
    check(tool.highlightFace() == 0, "the paint tool highlights a face before cancel");
    tool.cancel();
    check(tool.highlightFace() < 0, "cancel clears the paint highlight");
    check(document.mesh().faceFinish(0) == wb::FaceFinish::Plain,
          "cancel leaves the face unpainted");
    check(document.revision() == revision, "cancel leaves the document unchanged");
}

void cancelPushPullTool()
{
    wb::Document document;
    Camera camera = testCamera();
    document.addFace({{0.0, 0.0, 0.0}, {2.0, 0.0, 0.0}, {2.0, 2.0, 0.0}, {0.0, 2.0, 0.0}});
    const std::uint64_t revision = document.revision();

    wb::PushPullTool tool(document);
    tool.activate();
    const wb::InferQuery centre = queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.0));
    tool.hover(centre);
    check(!tool.click(centre), "the push/pull face is selected");
    check(tool.hasFace(), "the push/pull tool holds a face before cancel");
    tool.hover(queryAt(camera, document, wb::Vec3(1.0, 1.0, 0.5)));
    tool.cancel();
    check(!tool.hasFace(), "cancel drops the push/pull face");
    check(tool.previewLines().empty(), "cancel clears the push/pull preview");
    check(document.revision() == revision, "cancel leaves the document unchanged");
}

}  // namespace

void runCancelTests()
{
    cancelLineTool();
    cancelRectangleTool();
    cancelCircleTool();
    cancelArcTool();
    cancelSelectTool();
    cancelMoveTool();
    cancelMateTool();
    cancelOffsetTool();
    cancelFilletTool();
    cancelRouterTool();
    cancelJointTool();
    cancelBoardTool();
    cancelRotateTool();
    cancelScaleTool();
    cancelTapeMeasureTool();
    cancelDimensionEditTool();
    cancelProtractorTool();
    cancelTextTool();
    cancelEraserTool();
    cancelPaintTool();
    cancelPushPullTool();
}
