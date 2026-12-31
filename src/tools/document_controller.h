#pragma once

#include "model/document.h"
#include "tool_kind.h"
#include "tools/tools.h"

namespace wb {

/// What one tool click reported back to the viewport.
struct ToolClickOutcome {
    bool changed = false;
    /// The second text-tool click landed: the text editor opens on release.
    bool textNeedsEditor = false;
};

/// What a tool-directed key press did.
struct ToolKeyOutcome {
    bool handled = false;
    /// The hover must be refreshed after the key changed tool state.
    bool refreshHover = false;
    bool jointSettings = false;
    bool boardSettings = false;
    bool routerSettings = false;
};

/// Owns the open document and its tool state machines, and runs the document
/// edits that are not drawing gestures: undo, redo, delete and clipboard.
///
/// The shell (MainWindow) owns one controller and hands it to the viewport, so
/// the viewport no longer owns the model. The controller is UI-free and
/// GPU-free like the tools and the kernel.
class DocumentController {
public:
    DocumentController();
    ~DocumentController() = default;
    DocumentController(const DocumentController&) = delete;
    DocumentController& operator=(const DocumentController&) = delete;

    Document& document() { return document_; }
    const Document& document() const { return document_; }

    SelectTool& selectTool() { return selectTool_; }
    MoveTool& moveTool() { return moveTool_; }
    MateTool& mateTool() { return mateTool_; }
    RotateTool& rotateTool() { return rotateTool_; }
    ScaleTool& scaleTool() { return scaleTool_; }
    TapeMeasureTool& tapeTool() { return tapeTool_; }
    DimensionEditTool& dimensionEditTool() { return dimensionEdit_; }
    ProtractorTool& protractorTool() { return protractorTool_; }
    TextTool& textTool() { return textTool_; }
    LineTool& lineTool() { return lineTool_; }
    RectangleTool& rectangleTool() { return rectangleTool_; }
    CircleTool& circleTool() { return circleTool_; }
    CircleTool& polygonTool() { return polygonTool_; }
    ArcTool& arcTool() { return arcTool_; }
    EraserTool& eraserTool() { return eraserTool_; }
    PaintTool& paintTool() { return paintTool_; }
    PushPullTool& pushPullTool() { return pushPullTool_; }
    OffsetTool& offsetTool() { return offsetTool_; }
    FilletTool& filletTool() { return filletTool_; }
    RouterTool& routerTool() { return routerTool_; }
    JointTool& jointTool() { return jointTool_; }
    BoardTool& boardTool() { return boardTool_; }

    /// Abandons every tool's in-progress action without touching the document.
    void resetTools();

    /// Tool preferences and option state.
    void setLengthRounding(bool on) { lineTool_.setLengthRounding(on); }
    void setStockLengthSnap(bool on)
    {
        lineTool_.setStockLengthSnap(on);
        boardTool_.setStockLengthSnap(on);
    }
    void setBoardSnapping(bool on) { moveTool_.setBoardSnapping(on); }
    bool boardSnapping() const { return moveTool_.boardSnapping(); }
    void setPaintMaterial(const Material& material) { paintTool_.setMaterial(material); }

    JointPreset jointPreset() const { return jointTool_.preset(); }
    double jointWidth() const { return jointTool_.width(); }
    double jointDepth() const { return jointTool_.depth(); }
    void setJointPreset(JointPreset preset) { jointTool_.setPreset(preset); }
    /// Returns false when the dimensions are unchanged or the preview refuses
    /// them.
    bool setJointDimensions(double width, double depth);
    JointFamily jointFamily() const { return jointTool_.family(); }
    int jointPatternCount() const
    {
        return jointTool_.mateMode() ? jointTool_.primaryPatternCount()
                                     : jointTool_.patternCount();
    }
    double jointTailWidth() const
    {
        return jointTool_.mateMode() ? jointTool_.primaryPatternTailWidth()
                                     : jointTool_.tailWidth();
    }
    double jointPinWidth() const
    {
        return jointTool_.mateMode() ? jointTool_.primaryPatternPinWidth()
                                     : jointTool_.pinWidth();
    }
    double jointAngleDegrees() const
    {
        return jointTool_.mateMode() ? jointTool_.primaryPatternAngleDegrees()
                                     : jointTool_.angleDegrees();
    }
    bool jointFitEvenly() const
    {
        return jointTool_.mateMode() ? jointTool_.primaryPatternFitEvenly()
                                     : jointTool_.fitEvenly();
    }
    bool jointMateMode() const { return jointTool_.mateMode(); }
    bool jointMateAvailable() const { return jointTool_.mateAvailable(); }
    void setJointFamily(JointFamily family) { jointTool_.setFamily(family); }
    bool setJointPatternSettings(int count, double tailWidth, double pinWidth,
                                 double angleDegrees, double depth, bool fitEvenly);
    void setJointMateMode(bool on) { jointTool_.setMateMode(on); }

    RouterBit routerBit() const { return routerTool_.bit(); }
    void setRouterBitKind(RouterBitKind kind) { routerTool_.setBitKind(kind); }
    void setRouterBitBearing(bool bearing) { routerTool_.setBearing(bearing); }
    bool setRouterBitDimensions(double size, double depth, double angleDegrees);
    void setRouterBitInset(double inset) { routerTool_.setInset(inset); }

    BoardPreset boardPreset() const { return boardTool_.preset(); }
    void setBoardPreset(BoardPreset preset) { boardTool_.setPreset(preset); }
    double boardLength() const { return boardTool_.length(); }
    bool setBoardLength(double length);

    /// Tool gesture dispatch that only needs the inference query and modifier
    /// flags. The viewport keeps the camera, selection box, eraser stroke and
    /// text drag around it, and refreshes the view after the call.
    void hoverTool(ToolKind tool, InferQuery& query, double gridStep);
    ToolClickOutcome clickTool(ToolKind tool, const InferQuery& query, bool ctrl, bool alt,
                               bool shift);
    /// Applies the live modifier flags during a drag. Returns true when the
    /// Move prompt changed (copy verb on or off) and the viewport should emit
    /// the status again.
    bool dragModifiers(ToolKind tool, bool ctrl, bool alt, bool shift);
    /// Commits a press-drag-release shape (circle, polygon, arc, rectangle).
    bool finishDragDrawnTool(ToolKind tool, const InferQuery& query);
    bool commitScaleHandle();
    bool endEraserStroke();
    bool commitDimensionEdit();
    /// Text label helpers used by the viewport's text box.
    Vec3 textLabelPosition() const { return textTool_.labelPosition(); }
    bool setTextLabel(const std::string& text) { return textTool_.setText(text); }
    void clearTextPending() { textTool_.clearPending(); }

    ToolKeyOutcome keyPressTool(ToolKind tool, ToolKey key);
    ToolKeyOutcome keyReleaseTool(ToolKind tool, ToolKey key);

    /// Further input actions the viewport forwards without touching tools
    /// directly.
    bool boxSelect(const InferQuery& start, const glm::dvec2& endScreen, bool additive);
    bool beginScaleHandle(const Vec3& pivot, int axis, double length);
    bool previewScaleHandleFactor(int axis, double factor);
    bool previewScaleHandleLength(double value);
    void beginEraserStroke(const InferQuery& query);
    void eraserStrokeTo(const InferQuery& query);
    bool dimensionEditActive() const { return dimensionEdit_.active(); }
    bool beginDimensionEdit(int index, DimensionEditTool::Part part);
    bool selectText(int label, bool additive);
    bool selectDimension(int dimension, bool additive);
    bool selectGuide(int guide, bool additive);
    bool selectClick(const InferQuery& query, bool additive);
    /// The selection hover for a right-click menu: returns the hovered kind and
    /// stores its index in `index`.
    SelectionKind selectHover(const InferQuery& query, int* index);
    void activateSelect() { selectTool_.activate(); }
    void clearSelection() { selectTool_.clearSelection(); }
    bool moveToolHasBase() const { return moveTool_.hasBase(); }
    void setSelectFaceScope(const std::vector<int>& faces) { selectTool_.setFaceScope(faces); }
    bool previewPushPullPoint(Vec3* point) const { return pushPullTool_.previewPoint(point); }

    /// Tool state preparation and queries.
    bool commitPendingLinePoint(ToolKind tool);
    void prepareTool(ToolKind tool);
    bool toolHasPendingAction(ToolKind tool) const;
    bool toolTakesAxisLock(ToolKind tool) const;
    void forgetPrimaryJointCut() { jointTool_.forgetPrimaryCut(); }
    void detectPrimaryJointCut() { jointTool_.detectPrimaryCut(); }
    const std::vector<int>& scaleMovingVertices() const { return scaleTool_.movingVertices(); }
    const std::vector<int>& scaleSegments() const { return scaleTool_.segments(); }
    const std::vector<int>& scaleInstances() const { return scaleTool_.instances(); }
    const std::vector<Vec3>& scaleBoundary() const { return scaleTool_.boundary(); }

    /// Replaces the selection with these faces, as the group inspector does.
    /// Returns true when the selection changed.
    bool selectFaces(const std::vector<int>& faces);
    /// Replaces the selection with these linked component placements.
    bool selectInstances(const std::vector<int>& instances);
    /// Replaces the selection with these faces and linked placements together.
    bool selectFacesAndInstances(const std::vector<int>& faces,
                                 const std::vector<int>& instances);

    /// Sets the component whose inside geometry is being edited, or -1.
    void setActiveComponent(int componentId) { document_.setActiveComponent(componentId); }

    /// Rewrites a text label or moves it; both return whether the document
    /// changed.
    bool setText(int index, const std::string& text) { return document_.setText(index, text); }
    bool moveText(int index, const Vec3& position) { return document_.moveText(index, position); }

    /// Makes the selected edges smooth or not, and hides the selected linked
    /// placements. Both leave the selection as the document method leaves it.
    bool setSelectedEdgesSmoothing(bool smooth);
    bool hideSelectedInstances();
    /// Gives one linked placement its own component definition.
    bool makeComponentInstanceUnique(int instanceId);

    /// Context-menu edits the viewport forwards without changing them.
    int drillFace(int face, PushPullRefusal* refusal = nullptr)
    {
        return document_.drillFace(face, refusal);
    }
    int fillOpenings(int face) { return document_.fillOpenings(face); }
    bool eraseText(int index) { return document_.eraseText(index); }
    bool unhideAll() { return document_.unhideAll(); }

    /// History steps on the document. On success every tool action is
    /// abandoned and a remembered primary joint cut is forgotten, because the
    /// history step can move or remove the geometry it described.
    bool undo();
    bool redo();

    /// Deletes the current selection in one undo step.
    bool deleteSelection();

    /// Copies the selected faces to the internal clipboard. Returns how many
    /// were copied.
    int copySelection();

    /// Pastes the clipboard as one undo step. `preferredDelta` is used when
    /// `usePreferred` is true and the delta is non-zero; otherwise, or when
    /// that paste is refused, the copy lands one width beside the original.
    bool pasteClipboard(const glm::dvec3& preferredDelta, bool usePreferred);

private:
    Document document_;
    SelectTool selectTool_;
    MoveTool moveTool_;
    MateTool mateTool_;
    RotateTool rotateTool_;
    ScaleTool scaleTool_;
    TapeMeasureTool tapeTool_;
    DimensionEditTool dimensionEdit_;
    ProtractorTool protractorTool_;
    TextTool textTool_;
    LineTool lineTool_;
    RectangleTool rectangleTool_;
    CircleTool circleTool_;
    CircleTool polygonTool_;
    ArcTool arcTool_;
    EraserTool eraserTool_;
    PaintTool paintTool_;
    PushPullTool pushPullTool_;
    OffsetTool offsetTool_;
    FilletTool filletTool_;
    RouterTool routerTool_;
    JointTool jointTool_;
    BoardTool boardTool_;
};

}  // namespace wb
