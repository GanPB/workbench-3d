#include "document_controller.h"

#include <algorithm>
#include <cmath>

namespace wb {

DocumentController::DocumentController()
    : selectTool_(document_),
      moveTool_(document_),
      mateTool_(document_),
      rotateTool_(document_),
      scaleTool_(document_),
      tapeTool_(document_),
      dimensionEdit_(document_),
      protractorTool_(document_),
      textTool_(document_),
      lineTool_(document_),
      rectangleTool_(document_),
      circleTool_(document_, 24, "Circle"),
      polygonTool_(document_, 6, "Polygon"),
      arcTool_(document_),
      eraserTool_(document_),
      paintTool_(document_),
      pushPullTool_(document_),
      offsetTool_(document_),
      filletTool_(document_),
      routerTool_(document_),
      jointTool_(document_),
      boardTool_(document_)
{
}

void DocumentController::resetTools()
{
    selectTool_.activate();
    moveTool_.activate();
    mateTool_.activate();
    rotateTool_.activate();
    scaleTool_.activate();
    tapeTool_.activate();
    dimensionEdit_.cancel();
    protractorTool_.activate();
    textTool_.activate();
    lineTool_.activate();
    rectangleTool_.activate();
    circleTool_.activate();
    polygonTool_.activate();
    arcTool_.activate();
    eraserTool_.activate();
    paintTool_.activate();
    pushPullTool_.activate();
    offsetTool_.activate();
    filletTool_.activate();
    routerTool_.activate();
    jointTool_.activate();
    boardTool_.activate();
}

bool DocumentController::setJointDimensions(double width, double depth)
{
    if (std::abs(jointTool_.width() - width) <= 1e-9 &&
        std::abs(jointTool_.depth() - depth) <= 1e-9)
        return false;
    return jointTool_.previewDimensions(width, depth);
}

bool DocumentController::setJointPatternSettings(int count, double tailWidth, double pinWidth,
                                                 double angleDegrees, double depth, bool fitEvenly)
{
    return jointTool_.previewPattern(count, tailWidth, pinWidth, angleDegrees, depth, fitEvenly);
}

bool DocumentController::setRouterBitDimensions(double size, double depth, double angleDegrees)
{
    return routerTool_.previewDimensions(size, depth, angleDegrees);
}

bool DocumentController::setBoardLength(double length)
{
    if (std::abs(boardTool_.length() - length) <= 1e-9) return false;
    return boardTool_.previewLength(length);
}

void DocumentController::hoverTool(ToolKind tool, InferQuery& query, double gridStep)
{
    switch (tool) {
        case ToolKind::Select: selectTool_.hover(query); break;
        case ToolKind::Move: moveTool_.hover(query); break;
        case ToolKind::Mate: mateTool_.hover(query); break;
        case ToolKind::Rotate: rotateTool_.hover(query); break;
        case ToolKind::Scale:
            scaleTool_.setGridStep(gridStep);
            scaleTool_.hover(query);
            break;
        case ToolKind::Line: lineTool_.hover(query); break;
        case ToolKind::Rectangle: rectangleTool_.hover(query); break;
        case ToolKind::Circle: circleTool_.hover(query); break;
        case ToolKind::Arc: arcTool_.hover(query); break;
        case ToolKind::Polygon: polygonTool_.hover(query); break;
        case ToolKind::Eraser: eraserTool_.hover(query); break;
        case ToolKind::Paint: paintTool_.hover(query); break;
        case ToolKind::PushPull: pushPullTool_.hover(query); break;
        case ToolKind::Offset: offsetTool_.hover(query); break;
        case ToolKind::Fillet: filletTool_.hover(query); break;
        case ToolKind::Router: routerTool_.hover(query); break;
        case ToolKind::TapeMeasure: tapeTool_.hover(query); break;
        case ToolKind::Protractor: protractorTool_.hover(query); break;
        case ToolKind::Joint: jointTool_.hover(query); break;
        case ToolKind::Board: boardTool_.hover(query); break;
        case ToolKind::Text: textTool_.hover(query); break;
        case ToolKind::None: break;
    }
}

ToolClickOutcome DocumentController::clickTool(ToolKind tool, const InferQuery& query, bool ctrl,
                                               bool alt, bool shift)
{
    if (tool == ToolKind::PushPull) pushPullTool_.setCreateNew(ctrl);
    // Ctrl on a tape click keeps the measurement as a dimension; without it
    // the tape measures and resets, exactly as it always did.
    if (tool == ToolKind::TapeMeasure) tapeTool_.setKeepDimension(ctrl);
    // Ctrl lets a move go under the grid, Alt leaves a copy behind, and Shift
    // suspends the board to board snaps for that drag.
    if (tool == ToolKind::Move) {
        moveTool_.setAllowBelowGround(ctrl);
        moveTool_.setCopyModifier(alt);
        moveTool_.setSuspendBoardSnap(shift);
    }
    if (tool == ToolKind::Rotate) rotateTool_.setCopyModifier(alt);
    if (tool == ToolKind::Line) lineTool_.setDirectionLock(shift);

    ToolClickOutcome outcome;
    switch (tool) {
        case ToolKind::Select: break;  // handled on release, to allow a box drag
        case ToolKind::Move: outcome.changed = moveTool_.click(query); break;
        case ToolKind::Mate: outcome.changed = mateTool_.click(query); break;
        case ToolKind::Rotate: outcome.changed = rotateTool_.click(query); break;
        case ToolKind::Scale: outcome.changed = scaleTool_.click(query); break;
        case ToolKind::TapeMeasure: outcome.changed = tapeTool_.click(query); break;
        case ToolKind::Protractor: outcome.changed = protractorTool_.click(query); break;
        case ToolKind::Joint: outcome.changed = jointTool_.click(query); break;
        case ToolKind::Board: outcome.changed = boardTool_.click(query); break;
        case ToolKind::Text: {
            // Two clicks: the first is the point, the second the far end of
            // the line the text sits at, and the box opens on release.
            const bool hadPoint = textTool_.hasAnchor();
            outcome.changed = textTool_.click(query);
            outcome.textNeedsEditor = hadPoint && textTool_.hasAnchor();
            break;
        }
        case ToolKind::Line: outcome.changed = lineTool_.click(query); break;
        case ToolKind::Rectangle: outcome.changed = rectangleTool_.click(query); break;
        case ToolKind::Circle: outcome.changed = circleTool_.click(query); break;
        case ToolKind::Arc: outcome.changed = arcTool_.click(query); break;
        case ToolKind::Polygon: outcome.changed = polygonTool_.click(query); break;
        case ToolKind::Eraser: outcome.changed = eraserTool_.click(query); break;
        case ToolKind::Paint: outcome.changed = paintTool_.click(query); break;
        case ToolKind::PushPull: outcome.changed = pushPullTool_.click(query); break;
        case ToolKind::Offset: outcome.changed = offsetTool_.click(query); break;
        case ToolKind::Fillet: outcome.changed = filletTool_.click(query); break;
        case ToolKind::Router: outcome.changed = routerTool_.click(query); break;
        case ToolKind::None: break;
    }
    return outcome;
}

bool DocumentController::dragModifiers(ToolKind tool, bool ctrl, bool alt, bool shift)
{
    bool promptChanged = false;
    if (tool == ToolKind::PushPull) pushPullTool_.setCreateNew(ctrl);
    if (tool == ToolKind::Move) {
        moveTool_.setAllowBelowGround(ctrl);
        // Shift suspends the board to board snaps, so a board can be placed
        // over a snap target without being grabbed.
        moveTool_.setSuspendBoardSnap(shift);
        // Alt turns the drag into copy-and-place. The prompt names the verb the
        // next click would use, so it is refreshed when the modifier changes.
        if (alt != moveTool_.copying()) {
            moveTool_.setCopyModifier(alt);
            promptChanged = true;
        }
    }
    if (tool == ToolKind::Rotate) rotateTool_.setCopyModifier(alt);
    // Shift holds the line on the direction it was already following.
    if (tool == ToolKind::Line) lineTool_.setDirectionLock(shift);
    return promptChanged;
}

bool DocumentController::finishDragDrawnTool(ToolKind tool, const InferQuery& query)
{
    if (tool == ToolKind::Circle && circleTool_.hasCentre()) return circleTool_.click(query);
    if (tool == ToolKind::Polygon && polygonTool_.hasCentre()) return polygonTool_.click(query);
    if (tool == ToolKind::Arc && arcTool_.hasStart() && !arcTool_.hasEnd())
        return arcTool_.click(query);
    if (tool == ToolKind::Rectangle && rectangleTool_.hasCorner())
        return rectangleTool_.click(query);
    return false;
}

bool DocumentController::commitScaleHandle() { return scaleTool_.commitHandle(); }
bool DocumentController::endEraserStroke() { return eraserTool_.endStroke(); }
bool DocumentController::commitDimensionEdit() { return dimensionEdit_.commit(); }

void DocumentController::clearArrayPreview(ToolKind tool)
{
    if (tool == ToolKind::Move) moveTool_.clearArrayPreview();
    if (tool == ToolKind::Rotate) rotateTool_.clearArrayPreview();
}

bool DocumentController::previewArray(ToolKind tool, int count)
{
    return tool == ToolKind::Move ? moveTool_.previewArray(count)
                                  : rotateTool_.previewArray(count);
}

bool DocumentController::previewBulge(double value) { return arcTool_.previewBulge(value); }
bool DocumentController::previewAngle(double radians) { return rotateTool_.previewAngle(radians); }
bool DocumentController::previewScaleFactor(double factor) { return scaleTool_.previewFactor(factor); }
bool DocumentController::previewScaleFactors(const Vec3& factors)
{
    return scaleTool_.previewFactors(factors);
}
bool DocumentController::previewHandleLength(double value)
{
    return scaleTool_.previewHandleLength(value);
}

bool DocumentController::applyArray(ToolKind tool, int count)
{
    return tool == ToolKind::Move ? moveTool_.applyArray(count) : rotateTool_.applyArray(count);
}

void DocumentController::setCircleSegments(ToolKind tool, int sides)
{
    if (tool == ToolKind::Circle) circleTool_.setSegments(sides);
    else polygonTool_.setSegments(sides);
}

bool DocumentController::applyBulge(double value) { return arcTool_.applyBulge(value); }
bool DocumentController::applyRotateAngle(double radians) { return rotateTool_.applyAngle(radians); }

bool DocumentController::applyScaleHandleTyped(bool isLength, double value, int axis)
{
    if (isLength) return scaleTool_.applyHandleLength(value);
    return scaleTool_.previewHandleFactor(axis, value) && scaleTool_.commitHandle();
}

bool DocumentController::applyScaleFactor(double factor) { return scaleTool_.applyFactor(factor); }
bool DocumentController::applyScaleFactors(const Vec3& factors)
{
    return scaleTool_.applyFactors(factors);
}
bool DocumentController::applyLineLength(double value) { return lineTool_.applyLength(value); }
bool DocumentController::applyRectangleSize(double width, double depth, double height, bool hasHeight)
{
    return hasHeight ? rectangleTool_.applySize(width, depth, height)
                     : rectangleTool_.applySize(width, depth);
}
bool DocumentController::applyCircleRadius(ToolKind tool, double radius)
{
    return tool == ToolKind::Circle ? circleTool_.applyRadius(radius)
                                    : polygonTool_.applyRadius(radius);
}
bool DocumentController::applyMoveDistance(double value) { return moveTool_.applyDistance(value); }
bool DocumentController::applyOffsetDistance(double value) { return offsetTool_.applyDistance(value); }
bool DocumentController::applyFilletRadius(double value) { return filletTool_.applyRadius(value); }
bool DocumentController::applyJointDimensions() { return jointTool_.applyDimensions(); }
bool DocumentController::applyBoardLength(double value) { return boardTool_.applyLength(value); }

Prompt DocumentController::toolPrompt(ToolKind tool, Unit unit) const
{
    switch (tool) {
        case ToolKind::Select: return selectTool_.prompt();
        case ToolKind::Move: return moveTool_.prompt(unit);
        case ToolKind::Mate: return mateTool_.prompt();
        case ToolKind::Rotate: return rotateTool_.prompt(unit);
        case ToolKind::Scale: return scaleTool_.prompt(unit);
        case ToolKind::Line: return lineTool_.prompt(unit);
        case ToolKind::Rectangle: return rectangleTool_.prompt(unit);
        case ToolKind::Circle: return circleTool_.prompt(unit);
        case ToolKind::Polygon: return polygonTool_.prompt(unit);
        case ToolKind::Eraser: return eraserTool_.prompt(unit);
        case ToolKind::Paint: return paintTool_.prompt();
        case ToolKind::PushPull: return pushPullTool_.prompt(unit);
        case ToolKind::Offset: return offsetTool_.prompt(unit);
        case ToolKind::Fillet: return filletTool_.prompt(unit);
        case ToolKind::Router: return routerTool_.prompt(unit);
        case ToolKind::TapeMeasure: return tapeTool_.prompt(unit);
        case ToolKind::Protractor: return protractorTool_.prompt(unit);
        case ToolKind::Joint: return jointTool_.prompt(unit);
        case ToolKind::Board: return boardTool_.prompt(unit);
        case ToolKind::Text: return textTool_.prompt();
        case ToolKind::Arc: return arcTool_.prompt(unit);
        case ToolKind::None: return Prompt{};
    }
    return Prompt{};
}

bool DocumentController::previewLineLength(double value) { return lineTool_.previewLength(value); }
bool DocumentController::previewRectangleSize(double width, double depth, double height,
                                             bool hasHeight)
{
    return hasHeight ? rectangleTool_.previewSize(width, depth, height)
                     : rectangleTool_.previewSize(width, depth);
}
bool DocumentController::previewCircleRadius(ToolKind tool, double radius)
{
    return tool == ToolKind::Circle ? circleTool_.previewRadius(radius)
                                    : polygonTool_.previewRadius(radius);
}
bool DocumentController::previewPushPullDistance(double value)
{
    return pushPullTool_.previewDistance(value);
}
bool DocumentController::previewOffsetDistance(double value) { return offsetTool_.previewDistance(value); }
bool DocumentController::previewFilletRadius(double value) { return filletTool_.previewRadius(value); }
bool DocumentController::previewMoveDistance(double value) { return moveTool_.previewDistance(value); }
bool DocumentController::previewJointDimensions(double width, double depth)
{
    return jointTool_.previewDimensions(width, depth);
}
bool DocumentController::previewBoardLength(double value) { return boardTool_.previewLength(value); }
bool DocumentController::previewRouterDimensions(double size, double depth, double angleDegrees)
{
    return routerTool_.previewDimensions(size, depth, angleDegrees);
}
bool DocumentController::applyPushPullDistance(double value)
{
    return pushPullTool_.applyDistance(value);
}

ToolKeyOutcome DocumentController::keyPressTool(ToolKind tool, ToolKey key)
{
    ToolKeyOutcome outcome;
    switch (key) {
        case ToolKey::Alt:
            // Alt is read on the move itself, but pressing it without moving
            // the mouse still changes the prompt's verb from Move to Copy.
            if (tool == ToolKind::Move) {
                moveTool_.setCopyModifier(true);
                outcome.handled = true;
            } else if (tool == ToolKind::Rotate) {
                rotateTool_.setCopyModifier(true);
                outcome.handled = true;
            }
            break;
        case ToolKey::Tab:
            // Tab swaps which face of a routed edge the router base rides on.
            if (tool == ToolKind::Router) {
                routerTool_.toggleReferenceFace();
                outcome.handled = true;
            }
            break;
        case ToolKey::M:
            // M toggles cutting the mating half of the last repeated pattern.
            if (tool == ToolKind::Joint && jointTool_.mateAvailable()) {
                jointTool_.toggleMateMode();
                outcome.handled = true;
                outcome.refreshHover = true;
                outcome.jointSettings = true;
            }
            break;
        case ToolKey::Left:
        case ToolKey::Right:
            // Left and right turn the joint's reference edge.
            if (tool == ToolKind::Joint) {
                jointTool_.turnReference(key == ToolKey::Right ? 1 : -1);
                outcome.handled = true;
                outcome.refreshHover = true;
            }
            break;
        case ToolKey::BracketLeft:
        case ToolKey::BracketRight: {
            const int step = key == ToolKey::BracketRight ? 1 : -1;
            if (tool == ToolKind::Joint) {
                jointTool_.cyclePreset(step);
                outcome.jointSettings = true;
            } else if (tool == ToolKind::Board) {
                boardTool_.cyclePreset(step);
                outcome.boardSettings = true;
            } else if (tool == ToolKind::Router) {
                routerTool_.cycleBitKind(step);
                outcome.routerSettings = true;
            } else {
                break;
            }
            outcome.handled = true;
            outcome.refreshHover = true;
            break;
        }
        case ToolKey::Shift:
            // Shift locks the line's current direction.
            if (tool == ToolKind::Line) {
                lineTool_.setDirectionLock(true);
                outcome.handled = true;
                outcome.refreshHover = true;
            }
            break;
        case ToolKey::None:
            break;
    }
    return outcome;
}

ToolKeyOutcome DocumentController::keyReleaseTool(ToolKind tool, ToolKey key)
{
    ToolKeyOutcome outcome;
    if (key == ToolKey::Alt) {
        if (tool == ToolKind::Move) {
            moveTool_.setCopyModifier(false);
            outcome.handled = true;
        } else if (tool == ToolKind::Rotate) {
            rotateTool_.setCopyModifier(false);
            outcome.handled = true;
        }
    } else if (key == ToolKey::Shift && tool == ToolKind::Line) {
        lineTool_.setDirectionLock(false);
        outcome.handled = true;
        outcome.refreshHover = true;
    }
    return outcome;
}

bool DocumentController::boxSelect(const InferQuery& start, const glm::dvec2& endScreen,
                                   bool additive)
{
    return selectTool_.boxSelect(start, endScreen, additive);
}

bool DocumentController::beginScaleHandle(const Vec3& pivot, int axis, double length)
{
    return scaleTool_.beginHandle(pivot, axis, length);
}

bool DocumentController::previewScaleHandleFactor(int axis, double factor)
{
    return scaleTool_.previewHandleFactor(axis, factor);
}

bool DocumentController::previewScaleHandleLength(double value)
{
    return scaleTool_.previewHandleLength(value);
}

void DocumentController::beginEraserStroke(const InferQuery& query)
{
    eraserTool_.beginStroke(query);
}

void DocumentController::eraserStrokeTo(const InferQuery& query)
{
    eraserTool_.strokeTo(query);
}

bool DocumentController::beginDimensionEdit(int index, DimensionEditTool::Part part)
{
    return dimensionEdit_.begin(index, part);
}

bool DocumentController::selectText(int label, bool additive)
{
    return selectTool_.selectText(label, additive);
}

bool DocumentController::selectDimension(int dimension, bool additive)
{
    return selectTool_.selectDimension(dimension, additive);
}

bool DocumentController::selectGuide(int guide, bool additive)
{
    return selectTool_.selectGuide(guide, additive);
}

bool DocumentController::selectClick(const InferQuery& query, bool additive)
{
    return selectTool_.click(query, additive);
}

SelectionKind DocumentController::selectHover(const InferQuery& query, int* index)
{
    // The pointer's own pick, so the menu agrees with what a click would take.
    selectTool_.hover(query);
    const SelectionKind kind = selectTool_.hoveredKind();
    const int hoveredIndex = kind == SelectionKind::Face
                                 ? selectTool_.hoveredFace()
                             : kind == SelectionKind::Edge
                                 ? selectTool_.hoveredEdge()
                             : kind == SelectionKind::Point
                                 ? selectTool_.hoveredPoint()
                             : kind == SelectionKind::Segment
                                 ? selectTool_.hoveredSegment()
                             : kind == SelectionKind::Instance
                                 ? selectTool_.hoveredInstance()
                                 : selectTool_.hoveredVertex();
    if (index) *index = hoveredIndex;
    return kind;
}

bool DocumentController::commitPendingLinePoint(ToolKind tool)
{
    return tool == ToolKind::Line && lineTool_.commitPendingPoint();
}

void DocumentController::prepareTool(ToolKind tool)
{
    // Move, Rotate and Scale work on the current selection; picking it up front
    // means the user can select, hit the tool key, and click a base point
    // without re-picking anything.
    if (tool == ToolKind::Move) {
        moveTool_.setSelection(selectTool_.selection(), selectTool_.edgeSelection(),
                               selectTool_.vertexSelection(), selectTool_.pointSelection(),
                               selectTool_.segmentSelection(),
                               selectTool_.instanceSelection());
    } else if (tool == ToolKind::Rotate) {
        rotateTool_.setSelection(selectTool_.selection(), selectTool_.edgeSelection(),
                                 selectTool_.vertexSelection(), selectTool_.segmentSelection(),
                                 selectTool_.instanceSelection());
    } else if (tool == ToolKind::Scale) {
        scaleTool_.setSelection(selectTool_.selection(), selectTool_.edgeSelection(),
                                selectTool_.vertexSelection(), selectTool_.segmentSelection(),
                                selectTool_.instanceSelection());
    }
}

bool DocumentController::toolHasPendingAction(ToolKind tool) const
{
    switch (tool) {
        case ToolKind::Line: return lineTool_.hasAnchor();
        case ToolKind::Rectangle: return rectangleTool_.hasCorner();
        case ToolKind::Circle: return circleTool_.hasCentre();
        case ToolKind::Polygon: return polygonTool_.hasCentre();
        case ToolKind::Arc: return arcTool_.hasStart();
        case ToolKind::Move: return moveTool_.hasBase();
        case ToolKind::Mate: return mateTool_.hasSource();
        case ToolKind::Rotate: return rotateTool_.hasPivot();
        case ToolKind::Scale: return scaleTool_.hasPivot();
        case ToolKind::TapeMeasure: return tapeTool_.hasStart() || tapeTool_.hasSpan();
        case ToolKind::Select: return dimensionEdit_.active();
        case ToolKind::Protractor: return protractorTool_.hasPivot();
        case ToolKind::Text: return textTool_.hasAnchor();
        case ToolKind::Eraser: return eraserTool_.stroking();
        default: return false;
    }
}

bool DocumentController::toolTakesAxisLock(ToolKind tool) const
{
    switch (tool) {
        case ToolKind::Line:
        case ToolKind::Rectangle:
        case ToolKind::Circle:
        case ToolKind::Polygon:
        case ToolKind::Arc:
        case ToolKind::Move:
        case ToolKind::TapeMeasure:
        case ToolKind::Text: return true;
        default: return false;
    }
}

bool DocumentController::selectFaces(const std::vector<int>& faces)
{
    const Selection before = document_.selection();
    selectTool_.setSelection(faces);
    return before.faces != document_.selection().faces || !before.edges.empty() ||
           !before.vertices.empty() || !before.points.empty() || !before.segments.empty() ||
           !before.instances.empty();
}

bool DocumentController::selectInstances(const std::vector<int>& instances)
{
    const Selection before = document_.selection();
    document_.selection().clear();
    for (int id : instances) {
        const ComponentInstance* instance = document_.componentInstance(id);
        if (instance && !instance->baseOccurrence)
            document_.selection().instances.push_back(id);
    }
    const Selection& after = document_.selection();
    return before.faces != after.faces || before.edges != after.edges ||
           before.vertices != after.vertices || before.points != after.points ||
           before.segments != after.segments || before.texts != after.texts ||
           before.guides != after.guides || before.dimensions != after.dimensions ||
           before.instances != after.instances;
}

bool DocumentController::selectFacesAndInstances(const std::vector<int>& faces,
                                                 const std::vector<int>& instances)
{
    const Selection before = document_.selection();
    selectTool_.setSelection(faces);
    for (int id : instances) {
        const ComponentInstance* instance = document_.componentInstance(id);
        if (instance && !instance->baseOccurrence)
            document_.selection().instances.push_back(id);
    }
    const Selection& after = document_.selection();
    return before.faces != after.faces || before.edges != after.edges ||
           before.vertices != after.vertices || before.points != after.points ||
           before.segments != after.segments || before.texts != after.texts ||
           before.guides != after.guides || before.dimensions != after.dimensions ||
           before.instances != after.instances;
}

bool DocumentController::setSelectedEdgesSmoothing(bool smooth)
{
    return document_.setEdgeSmoothing(document_.selection().edges, smooth);
}

bool DocumentController::hideSelectedInstances()
{
    if (!document_.hideComponentInstances(document_.selection().instances)) return false;
    document_.selection().clear();
    return true;
}

bool DocumentController::makeComponentInstanceUnique(int instanceId)
{
    return document_.makeComponentInstanceUnique(instanceId);
}

bool DocumentController::undo()
{
    if (!document_.undo()) return false;
    resetTools();
    // A remembered primary pattern cannot be trusted after history moves: the
    // cut it described may be gone, so mate mode waits for a fresh cut.
    jointTool_.forgetPrimaryCut();
    return true;
}

bool DocumentController::redo()
{
    if (!document_.redo()) return false;
    resetTools();
    jointTool_.forgetPrimaryCut();
    return true;
}

bool DocumentController::deleteSelection()
{
    resetTools();
    return document_.deleteSelection();
}

int DocumentController::copySelection()
{
    return document_.copySelectionToClipboard();
}

bool DocumentController::pasteClipboard(const glm::dvec3& preferredDelta, bool usePreferred)
{
    Vec3 low(0.0), high(0.0);
    if (!document_.clipboardBounds(low, high)) return false;

    bool pasted = false;
    if (usePreferred && glm::length(preferredDelta) > 1e-9)
        pasted = document_.pasteClipboard(preferredDelta);
    if (!pasted) {
        const double width = std::max(high.x - low.x, 0.05);
        if (!document_.pasteClipboard(glm::dvec3(width * 1.1, 0.0, 0.0))) return false;
    }
    resetTools();
    return true;
}

}  // namespace wb
