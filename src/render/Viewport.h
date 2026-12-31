#pragma once

#include <QColor>
#include <QOpenGLFunctions_3_3_Core>
#include <QOpenGLWidget>
#include <QPoint>
#include <QString>
#include <QTimer>

#include <chrono>
#include <vector>

class QContextMenuEvent;
class QMenu;

#include "model/camera.h"
#include "Grid.h"
#include "MeshRenderer.h"
#include "model/document.h"
#include "tools/tools.h"

/// Which tool the viewport is running.
enum class ToolKind {
    None,
    Select,
    Move,
    Mate,
    Rotate,
    Scale,
    Eraser,
    Line,
    Rectangle,
    Circle,
    Polygon,
    Arc,
    PushPull,
    Offset,
    Fillet,
    Router,
    TapeMeasure,
    Protractor,
    Joint,
    Board,
    Paint,
    Text
};

/// The canvas backdrop and the colours of the line work drawn on it. The shell
/// picks the whole set from the active theme: a dark backdrop needs light edges
/// and previews, or dark ink would vanish into the canvas. The defaults are the
/// light canvas the viewport has always used.
struct CanvasTheme {
    QColor background{QColor::fromRgbF(0.925, 0.945, 0.960)};
    glm::vec3 looseEdge{0.16f, 0.18f, 0.22f};    ///< drawn lines, arcs and solid guides
    glm::vec3 ink{0.13f, 0.14f, 0.17f};         ///< selection box and ink tool previews
    glm::vec3 guide{0.45f, 0.52f, 0.66f};       ///< dashed arc chord and text line
    glm::vec3 angleGuide{0.30f, 0.42f, 0.60f};  ///< dotted protractor guides

    /// True when the backdrop is dark, so painted overlays can pick a light
    /// line colour for lines that have no themed colour of their own.
    bool dark() const;
};

/// The 3D viewport: owns the GL context, the camera, the document and the tool
/// state machines, and turns mouse input into geometry.
class QLineEdit;

class Viewport : public QOpenGLWidget, protected QOpenGLFunctions_3_3_Core {
    Q_OBJECT

public:
    explicit Viewport(QWidget* parent = nullptr);
    ~Viewport() override;

    Camera& camera() { return camera_; }

    /// How the pointer reaches the view. A mouse's wheel turns in notches (or,
    /// with a smooth-scrolling driver, in fine deltas or pixels) and always
    /// zooms; a touchpad sends a stream that is read as a two-finger gesture.
    enum class PointerDevice { Mouse, Touchpad };
    void setPointerDevice(PointerDevice device) { pointerDevice_ = device; }
    PointerDevice pointerDevice() const { return pointerDevice_; }

    /// Whether a picked line length is rounded to a whole millimetre. Read from
    /// Preferences and handed to the line tool; off unless the user asks.
    void setLengthRounding(bool on) { lengthRounding_ = on; lineTool_.setLengthRounding(on); }
    bool lengthRounding() const { return lengthRounding_; }

    /// Whether dragged and typed line or board lengths snap up to the next
    /// standard stock length. Off unless Preferences asks for it.
    void setStockLengthSnap(bool on)
    {
        stockLengthSnap_ = on;
        lineTool_.setStockLengthSnap(on);
        boardTool_.setStockLengthSnap(on);
    }
    bool stockLengthSnap() const { return stockLengthSnap_; }

    /// Whether a board dragged with Move snaps to other boards. On by default;
    /// Preferences can turn it off for free placement.
    void setBoardSnapping(bool on) { moveTool_.setBoardSnapping(on); }
    bool boardSnapping() const { return moveTool_.boardSnapping(); }

    /// What an unmodified two-finger swipe does. Shift and Ctrl take the other
    /// two motions: for an orbit base Shift pans and Ctrl zooms, for a pan base
    /// Shift orbits and Ctrl zooms, and for a zoom base Shift orbits and Ctrl
    /// pans.
    enum class SwipeAction { Orbit, Pan, Zoom };
    void setSwipeAction(SwipeAction action) { swipeAction_ = action; }
    SwipeAction swipeAction() const { return swipeAction_; }
    const Camera& camera() const { return camera_; }

    wb::Document& document() { return document_; }
    const wb::Document& document() const { return document_; }

    /// True once the GL context and shaders are up.
    bool ready() const { return ready_; }

    /// The canvas backdrop and the line colours drawn on it. The shell sets
    /// the whole set from the active theme so a dark interface does not frame a
    /// bright drawing area and its line work stays readable.
    void setCanvasTheme(const CanvasTheme& theme);
    const CanvasTheme& canvasTheme() const { return canvasTheme_; }

    /// Frames the whole document, or the origin when there is nothing in it.
    void zoomExtents();

    /// Rebuilds the screen-sized overlay after the camera changed from outside
    /// the viewport (projection switch, Reset View) and repaints.
    void refreshView();

    /// Rebuilds the model buffers after a visibility change made outside the
    /// viewport (Hide, Unhide All, restoring a scene) and repaints.
    void refreshModel()
    {
        rebuildModel();
        updateOverlay();
        emitToolStatus();
        update();
    }

    /// Rebuilds every buffer after the document was replaced (New, Open), and
    /// frames the new contents.
    void reloadDocument();

    ToolKind tool() const { return tool_; }
    void setTool(ToolKind tool);
    /// Abandons the current tool action (the tool stays selected).
    void cancelTool();

    /// Camera tools from the View menu. Position Camera arms one click that
    /// stands the eye on the picked point and keeps the orbit target; it is
    /// one-shot and ends on that click. Look Around turns the view with the eye
    /// fixed and stays armed between drags, like Orbit below, until Escape, the
    /// right button, another view mode or a tool change.
    void beginPositionCamera();
    void beginLookAround();
    /// Orbit: a persistent view mode for a mouse or trackpad with no usable
    /// middle button. Left-dragging orbits about the target at the same rate
    /// and inversion as middle-drag; the mode stays armed between drags until
    /// Escape, the right button, another view mode or a tool change.
    void beginOrbit();
    /// Walk: a persistent first-person mode. Dragging walks along the ground
    /// with collision against the model; Ctrl runs, Shift moves up and down,
    /// and Alt ignores collision. Escape or another tool leaves it.
    void beginWalk();
    /// Leaves a camera mode without touching the model or the camera.
    void cancelCameraTool();
    bool positioningCamera() const { return positioningCamera_; }
    bool lookingAround() const { return lookingAround_; }
    bool orbitingTool() const { return orbitTool_; }
    bool walking() const { return walking_; }

    /// Replaces the selection with these faces, as the group inspector does.
    /// Does not change the active tool.
    void selectFaces(const std::vector<int>& faces);
    /// Replaces the selection with these linked component placements, as the
    /// Groups & Components panel does. Does not change the active tool.
    void selectInstances(const std::vector<int>& instances);
    /// Replaces the selection with these faces and linked placements together,
    /// as the Parts view does when one part has both. Does not change the tool.
    void selectFacesAndInstances(const std::vector<int>& faces,
                                 const std::vector<int>& instances);

    /// Unit used for typed input, prompts and readouts. Geometry is always in
    /// metres, so changing this never moves anything.
    wb::Unit unit() const { return unit_; }
    void setUnit(wb::Unit unit);

    /// The Joint tool's preset and dimensions, for the joints card. Setting
    /// either updates a live preview and tells the shell to keep the card in
    /// step; it does not activate the tool.
    wb::JointPreset jointPreset() const;
    void setJointPreset(wb::JointPreset preset);
    double jointWidth() const;
    double jointDepth() const;
    void setJointDimensions(double width, double depth);
    wb::JointFamily jointFamily() const;
    void setJointFamily(wb::JointFamily family);
    int jointPatternCount() const;
    double jointTailWidth() const;
    double jointPinWidth() const;
    double jointAngleDegrees() const;
    bool jointFitEvenly() const;
    void setJointPatternSettings(int count, double tailWidth, double pinWidth,
                                 double angleDegrees, double depth, bool fitEvenly);
    bool jointMateMode() const;
    bool jointMateAvailable() const;
    void setJointMateMode(bool on);

    /// Router bit settings for the router card. Setting them updates a live
    /// preview and tells the shell to keep the card in step.
    wb::RouterBit routerBit() const;
    void setRouterBitKind(wb::RouterBitKind kind);
    void setRouterBitBearing(bool bearing);
    void setRouterBitDimensions(double size, double depth, double angleDegrees);
    void setRouterBitInset(double inset);

    wb::BoardPreset boardPreset() const { return boardTool_.preset(); }
    void setBoardPreset(wb::BoardPreset preset);
    double boardLength() const { return boardTool_.length(); }
    void setBoardLength(double length);

    /// The material the Paint tool applies, chosen in the materials panel.
    void setPaintMaterial(const wb::Material& material) { paintTool_.setMaterial(material); }

    /// X-ray drawing: glassy faces with every edge of the model visible.
    bool xray() const { return xray_; }
    void setXray(bool on);

    /// Sketchy edges: hand-wobbled edge strokes instead of straight lines.
    bool sketchyEdges() const { return meshRenderer_.sketchyEdges(); }
    void setSketchyEdges(bool on)
    {
        if (meshRenderer_.sketchyEdges() == on) return;
        meshRenderer_.setSketchyEdges(on);
        rebuildModel();
        update();
    }

    /// Sun and shadows: shade from a directional sun and cast shadows.
    bool sunShadows() const { return meshRenderer_.sunShadows(); }
    void setSunShadows(bool on)
    {
        if (meshRenderer_.sunShadows() == on) return;
        meshRenderer_.setSunShadows(on);
        update();
    }

    /// Hide Rest of Model: while a component edit is open, draw only the open
    /// definition's own faces and edges. A render/picking cue only; the model,
    /// visibility and undo history are untouched.
    bool hideRestOfModel() const { return hideRest_; }
    void setHideRestOfModel(bool on)
    {
        if (hideRest_ == on) return;
        hideRest_ = on;
        rebuildModel();
        updateOverlay();
        emitToolStatus();
        update();
    }
    /// The component id the render filter is reducing the view to, or -1 when
    /// the whole model is drawn.
    int hiddenRestComponent() const
    {
        return hideRest_ && editComponent_ >= 0 ? editComponent_ : -1;
    }

    /// Section plane: `axis` is 0 for a plane facing X, 1 for Y, 2 for Z, and
    /// -1 turns it off. `position` is the world coordinate along that axis. The
    /// half on the positive side is not drawn, so a solid opens up; the grid and
    /// the tool overlay stay, because they are reference and interface.
    void setSectionPlane(int axis, double position);
    int sectionAxis() const { return sectionAxis_; }
    double sectionPosition() const { return sectionPosition_; }

    /// Which palette colours fill the two face cues. `muted` fills a selected
    /// face with the palette's muted teal instead of its cyan: the strongest
    /// contrast against the model, at the cost of the edges drawn over it.
    bool mutedSelection() const { return meshRenderer_.cuePalette() == CuePalette::Muted; }
    void setMutedSelection(bool muted)
    {
        meshRenderer_.setCuePalette(muted ? CuePalette::Muted : CuePalette::Bright);
    }

    /// Dotted alignment lines while the line tool draws. Off by default: they
    /// are a reading aid, and some users find them distracting.
    bool referenceLines() const { return referenceLines_; }
    void setReferenceLines(bool on);

    /// A small dot at the drawing cursor's hotspot for precise aiming.
    bool cursorDot() const { return cursorDot_; }
    void setCursorDot(bool on);

    /// Axis the drawing tools are constrained to: 0 = X (red), 1 = Y (green),
    /// 2 = Z (blue), -1 = free inference. Set by the arrow keys.
    int axisLock() const { return axisLock_; }
    void setAxisLock(int axis);

    /// Component edit mode: the component whose insides are being edited, or -1
    /// in the ordinary view. While it is open the selection is limited to the
    /// component's own faces, the view is framed on it, and a banner says so.
    /// Escape returns to the ordinary view.
    int editingComponent() const { return editComponent_; }
    QString editingComponentName() const;
    void beginComponentEdit(int componentId);
    void endComponentEdit();

    /// True when the click at `position` targets geometry outside the component
    /// being edited, so the click should leave the edit and select it. While a
    /// component is open the rest of the model is drawn for reference, but
    /// clicking it must do what it looks like rather than pass through.
    bool selectTargetOutsideComponent(const QPointF& position) const;

    /// Document history. Both abandon any half-finished tool action first, so
    /// no tool is left holding an index into geometry that just changed.
    bool undo();
    bool redo();

    /// Deletes the current selection in one undo step, abandoning any
    /// half-finished tool action first.
    bool deleteSelection();

    /// Adds the commands every right-click on the canvas offers — the view
    /// commands and the Groups & Components card — to `menu`, after a separator.
    /// The shell uses it too: an empty patch shows its quick-tool row and then
    /// these, so the row is an addition to that menu rather than a replacement.
    void appendCanvasCommands(QMenu* menu);

    /// Copies the selected faces to the internal clipboard, and pastes them
    /// back as one undo step. A paste lands under the cursor when the cursor is
    /// over the ground, and beside the original otherwise; the copies become
    /// the selection.
    bool copySelection();
    bool pasteClipboard();

    /// Applies typed input from the measurements box. Returns true when the
    /// active tool consumed it; `error` explains a refusal otherwise.
    bool submitMeasurement(const QString& text, QString* error);

    /// Updates only the tool preview from partial typed input, so the shape
    /// follows the numbers as they are entered. Never changes the document and
    /// never reports an error, because half-typed values are normal.
    bool previewMeasurement(const QString& text);

    QString glVersion() const { return glVersion_; }
    QString glRenderer() const { return glRenderer_; }

signals:
    /// Emitted whenever the view changes, so the shell can refresh its readouts.
    void viewChanged();
    /// The camera mode (Position Camera, Look Around or Walk) started, changed
    /// or ended, so the command-bar buttons can show which one is armed.
    void cameraModeChanged();
    /// The Joint tool's preset or dimensions changed, including from a bracket
    /// key, so the joints card can follow it.
    void jointSettingsChanged();
    /// The Board tool's stock or length changed, including from a bracket key.
    void boardSettingsChanged();
    /// The Router tool's bit or dimensions changed, including from a bracket key.
    void routerSettingsChanged();

    /// Keystrokes typed over the canvas while a tool is active. The shell feeds
    /// them to the measurements box, so dimensions can be typed without
    /// clicking the box first.
    void measurementKeyPressed(const QString& text);
    void measurementBackspacePressed();
    void measurementEnterPressed();
    /// Emitted when a tool action starts over (click, cancel, undo, tool change),
    /// so the measurements box does not carry a stale value into the next one.
    void measurementReset();
    /// Live dimensions shown in the measurements field while a rectangle is
    /// being drawn. This remains a placeholder so typed input stays editable.
    void measurementHintChanged(const QString& hint);

    /// Emitted after the document changed and the render buffers were rebuilt.
    void documentChanged();

    /// Emitted whenever the current face, edge, or vertex selection changes.
    void selectionChanged();

    /// Measured redraw rate, reported about twice a second while the view is
    /// actively repainting. The shell shows it as the FPS indicator.
    void frameRateChanged(double framesPerSecond);

    /// Requests that the shell show the properties panel, typically from a
    /// context-menu action.
    void propertiesRequested();
    void makeGroupRequested();
    void makeComponentRequested();
    void collectionsRequested();
    /// An empty patch of canvas was right-clicked, at `globalPosition`. The shell
    /// owns the tool actions and their icons, so it shows the quick-tool row
    /// rather than the viewport building a second copy of them.
    void emptyContextMenuRequested(const QPoint& globalPosition);

    /// Prompt for the status bar: what the tool expects next, and what the
    /// cursor is currently snapped to. `alert` is set for a refusal, which the
    /// shell shows in its warning colour instead of the ordinary grey.
    void toolStatusChanged(const QString& status, bool alert);

    /// Whether the box a text label is typed into is open. The shell stands its
    /// single-key tool shortcuts down while it is, so letters reach the label.
    void textEntryChanged(bool open);

    /// Emitted when the GL context or shaders could not be brought up, so the
    /// shell can say so instead of showing an empty window.
    void initializationFailed(const QString& reason);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    bool event(QEvent* event) override;
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;

private:
    /// Installs the arrow or the drawing crosshair for the active tool.
    void applyToolCursor();

    /// Cursor position in the camera's pixel space (equals widget pixels unless
    /// the display is scaled).
    wb::InferQuery inferQueryAt(const QPointF& position) const;

    /// The dimension under the pointer while Select is armed, or -1. Drawn with
    /// the hover cue so an annotation reads as a pickable target.
    int hoveredDimension_ = -1;

    /// `cameraGesture` marks a hover refresh caused by a pan or orbit drag,
    /// which moves both the camera and the pointer and must not pull an active
    /// extrusion along with it.
    void hoverTool(const QPointF& position, bool cameraGesture = false);
    /// Re-runs inference at the cursor after the camera changed, so the stored
    /// snap belongs to the current view rather than the previous zoom level.
    void refreshHoverAtCursor(bool cameraGesture = false);
    void updateOverlay();
    void scheduleSnapLabel();
    /// Whether the active tool places points, so an arrow key can lock it to an
    /// axis. Selection, push/pull, offset and fillet take no base point.
    bool toolTakesAxisLock() const;
    /// Whether the active tool is part-way through an action (a line anchor, a
    /// rectangle corner, a move base...). Escape abandons that before it
    /// touches the selection or the open component.
    bool toolHasPendingAction() const;
    /// Re-uploads the document to the GPU. Requires a current context.
    void rebuildModel();
    /// Re-uploads only when the selected or hovered faces changed.
    void updateHighlight();
    /// Faces the active tool would act on, drawn as hover rather than selection.
    std::vector<int> hoverFaces() const;
    std::vector<int> dangerFaces() const;
    /// Linked placements the eraser has marked, drawn as erase-marked.
    std::vector<int> dangerInstances() const;
    /// Linked placements the active tool hovers, drawn with the hover cue.
    std::vector<int> hoveredInstances() const;
    /// World point under the cursor on the plane through the camera target.
    /// Used to draw the selection box at the right place on screen.
    wb::Vec3 viewPlanePoint(const QPointF& position) const;
    /// The geometry point under the cursor: the nearest face hit by the cursor
    /// ray, or the ground plane in empty space. Used as the zoom pivot.
    bool zoomAnchorAt(const QPointF& position, glm::dvec3& anchor) const;
    /// Runs (or repeats) the selection box from the press point to `to`.
    void applyBoxSelect(const QPointF& to);
    /// Index of the text label whose screen box contains `position`, or -1.
    int textLabelAt(const QPointF& position) const;
    /// Index of the dimension whose drawn line, extension lines or value is
    /// under `position`, or -1.
    int dimensionAt(const QPointF& position) const;
    int guideLabelAt(const QPointF& position) const;
    /// A grab point on a selected dimension: its line or one of its ends.
    struct DimensionGrip {
        int index = -1;
        wb::DimensionEditTool::Part part = wb::DimensionEditTool::Part::None;
    };
    DimensionGrip dimensionGripAt(const QPointF& position) const;
    /// Opens the box the label is typed into, over the point it will sit at.
    /// With an index it rewrites that label instead: the same field, opened over
    /// the label itself and carrying its text.
    void beginTextEditor(int index = -1);
    /// Takes what is in the box: places the label, or forgets the drag when it is
    /// empty. Enter, Escape and losing focus all come through here.
    void commitTextEditor();

    struct ScaleHandle {
        wb::Vec3 position{0.0};
        wb::Vec3 pivot{0.0};
        int axis = 0;
    };
    /// Six box-face handles for the current scale selection, one per axis end.
    std::vector<ScaleHandle> buildScaleHandles() const;
    int scaleHandleAt(const QPointF& position) const;
    /// Abandons every tool's in-progress action without touching the document.
    void resetToolActions();
    void emitToolStatus();

    const wb::SnapHit& activeSnap() const;
    const std::vector<wb::Vec3>& activePreview() const;

    Camera camera_;
    Grid grid_;
    MeshRenderer meshRenderer_;
    /// World point the model, grid and overlay floats are packed around. Kept
    /// near the geometry so the GPU's f32 maths keeps millimetre detail even
    /// when the model sits far from the world origin.
    wb::Vec3 renderReference_{0.0};
    wb::Document document_;
    wb::SelectTool selectTool_;
    wb::MoveTool moveTool_;
    wb::MateTool mateTool_;
    wb::RotateTool rotateTool_;
    wb::ScaleTool scaleTool_;
    wb::TapeMeasureTool tapeTool_;
    wb::DimensionEditTool dimensionEdit_;
    wb::ProtractorTool protractorTool_;
    wb::TextTool textTool_;
    wb::LineTool lineTool_;
    wb::RectangleTool rectangleTool_;
    wb::CircleTool circleTool_;
    wb::CircleTool polygonTool_;
    wb::ArcTool arcTool_;
    wb::EraserTool eraserTool_;
    wb::PaintTool paintTool_;
    wb::PushPullTool pushPullTool_;
    wb::OffsetTool offsetTool_;
    wb::FilletTool filletTool_;
    wb::RouterTool routerTool_;
    wb::JointTool jointTool_;
    wb::BoardTool boardTool_;
    wb::Unit unit_ = wb::Unit::Millimeter;
    ToolKind tool_ = ToolKind::None;
    wb::SnapHit hoverSnap_;
    /// One cursor query's projections and face pick, shared by inference and
    /// the active tool so hovering does not scan and project the model twice.
    wb::PickCache pickCache_;
    /// Last measurement-box placeholder, so hover moves do not reset it.
    QString lastMeasurementHint_;
    /// Faces drawn as held, and faces drawn as hovered. Kept apart because the
    /// two states have to read differently on screen.
    std::vector<int> highlightedFaces_;
    std::vector<int> hoveredFaces_;
    std::vector<int> dangerFaces_;
    std::vector<int> hoveredInstances_;
    std::vector<int> dangerInstances_;
    QTimer snapLabelTimer_;
    bool snapLabelVisible_ = false;
    /// Frame-rate window for the FPS indicator. Only frames that follow the
    /// previous one closely are counted, so a pause between mouse moves is
    /// not reported as a slow frame, and the readout averages one second of
    /// active redraws to avoid flickering between values.
    std::chrono::steady_clock::time_point fpsLastFrame_{};
    double fpsActiveSeconds_ = 0.0;
    int fpsActiveFrames_ = 0;

    bool ready_ = false;
    /// True once initialization got past the GL function setup: the grid and
    /// renderer may hold GL objects even when `ready_` stays false.
    bool resourcesCreated_ = false;
    /// The document revision the vertex buffers were built from. A tool can move
    /// the model while merely hovering (the Move tool drags the selection with
    /// the cursor), so a hover compares this and rebuilds.
    std::uint64_t renderedRevision_ = 0;
    bool xray_ = false;
    /// Hide Rest of Model: when true and a component edit is open, only the
    /// open definition renders. Not stored in the document.
    bool hideRest_ = false;
    /// Section plane axis (-1 off) and its world coordinate on that axis.
    int sectionAxis_ = -1;
    double sectionPosition_ = 0.0;
    /// Open component edit, or -1. The face scope is refreshed from it on every
    /// rebuild, because edits and undo renumber faces.
    int editComponent_ = -1;
    PointerDevice pointerDevice_ = PointerDevice::Mouse;
    SwipeAction swipeAction_ = SwipeAction::Orbit;
    /// Fractional joint-sizing steps, in wheel or swipe notches, not yet spent
    /// on a whole 1 mm step.
    double jointSizeRemainder_ = 0.0;
    /// Which joint dimension the partial steps belong to (0 none, 1 depth,
    /// 2 pattern count, 3 pattern finger and gap, 4 single-cut width).
    int jointSizeMode_ = 0;
    bool lengthRounding_ = false;
    bool stockLengthSnap_ = false;
    bool referenceLines_ = false;
    int axisLock_ = -1;
    bool cursorDot_ = false;
    QString glVersion_;
    QString glRenderer_;

    QPoint lastMouse_;
    QPointF cursorPosition_;
    /// Where the left button went down, so a release can tell a drag from a
    /// click with a little hand jitter.
    QPointF toolPressPosition_;
    bool hasCursor_ = false;
    bool rectangleMeasurementPreview_ = false;
    double rectanglePreviewWidth_ = 0.0;
    double rectanglePreviewDepth_ = 0.0;
    bool orbiting_ = false;
    bool panning_ = false;

    // Selection box drag in widget coordinates.
    bool selecting_ = false;
    bool boxSelecting_ = false;
    int movingText_ = -1;
    wb::Vec3 movingTextBase_{0.0};
    wb::Vec3 movingTextStart_{0.0};
    bool boxAdditive_ = false;
    QPointF boxStart_;
    QPointF boxCurrent_;

    /// A press of the eraser is marking a stroke; the model changes when the
    /// button comes back up, so the whole drag is one undo step.
    bool erasing_ = false;
    std::vector<QPointF> eraserStrokePath_;

    bool draggingScaleHandle_ = false;
    int scaleHandleAxis_ = 0;
    wb::Vec3 scaleHandlePivot_{0.0};
    wb::Vec3 scaleHandlePosition_{0.0};

    /// View-menu camera modes. A placement is waiting for its click; a look
    /// around stays armed between drags, and `turningCamera_` says the left
    /// button is down. Position Camera is one-shot; all are cleared by Escape,
    /// a tool change or a drawing press.
    bool positioningCamera_ = false;
    bool lookingAround_ = false;
    bool turningCamera_ = false;
    /// The last placement was refused (too close to the target, or almost
    /// straight above or below it), so the prompt asks for another point.
    bool cameraPlacementRefused_ = false;

    /// Orbit is a persistent mode like Walk: `orbitTool_` stays true between
    /// drags and `orbitDrag_` says the left button is down.
    bool orbitTool_ = false;
    bool orbitDrag_ = false;

    /// Walk is a persistent mode rather than a one-shot gesture: `walking_`
    /// stays true between drags and `walkingDrag_` says a button is down.
    /// `walkEyeHeight_` is the height above the support under the eye that the
    /// walk keeps while crossing the model.
    bool walking_ = false;
    bool walkingDrag_ = false;
    QPointF walkLast_;
    double walkEyeHeight_ = 0.0;
    /// One walk drag: turn by `dxPixels`, walk by `dyPixels`. `run` is Ctrl,
    /// `vertical` is Shift and `noCollision` is Alt. Returns true when the eye
    /// or the direction changed.
    bool walkBy(double dxPixels, double dyPixels, bool run, bool vertical,
                bool noCollision);

    /// The label being typed, in a box over the viewport. Null until the first
    /// text is drawn.
    QLineEdit* textEditor_ = nullptr;
    /// The label the field is rewriting, or -1 when it is for a new label.
    int editingText_ = -1;
    /// The second text click has landed: the box for the label opens when the
    /// button comes back up.
    bool textAwaitingEditor_ = false;
    /// A right-click just ended a tool or a camera mode. The platform still sends
    /// the context-menu event that follows, and that click was a cancel, not a
    /// request for a menu.
    bool suppressContextMenu_ = false;

    /// The canvas colours, set by the shell to follow the theme's brightness.
    CanvasTheme canvasTheme_;
};
