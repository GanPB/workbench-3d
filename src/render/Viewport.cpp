#include "Viewport.h"
#include "profile/Profile.h"

#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDebug>
#include <QLineEdit>
#include <QKeyEvent>
#include <QLineF>
#include <QMenu>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <string>

#include "infer/infer.h"
#include "kernel/triangulate.h"
#include "model/document_render.h"
#include "render/JointLabels.h"
#include "render/Overlay.h"
#include "render/RouterCues.h"

namespace {

// Defined below, beside the status line that uses them: the typed-input path
// needs both to report a tool's sentence long before that point in the file.
QString snapName(wb::SnapKind kind);
QString boardSnapName(wb::BoardSnapKind kind);
QString promptText(const wb::Prompt& prompt);

constexpr float kInk[] = {0.13f, 0.14f, 0.17f};

// Gesture travel that one wheel notch stands for, in viewport pixels. It is
// also how a touchpad's smooth scroll is read: its samples are turned into
// pixels of travel at this rate, so a swipe moves the view as far as a
// middle-drag of the same length would.
constexpr double kSwipePixelsPerNotch = 40.0;

// Walk: how far a dragged pixel carries the eye, how much Ctrl multiplies it,
// and the body the collision probes. The eye follows the surface below it at a
// constant height; a step taller than kWalkStepUp stops the walk instead of
// climbing it. Substeps keep a fast drag from skipping a thin wall.
constexpr double kWalkMetresPerPixel = 0.006;
constexpr double kWalkRunMultiplier = 3.0;
constexpr double kWalkStepUp = 0.35;
constexpr double kWalkSubstep = 0.12;
constexpr double kWalkBodyProbe = 0.40;
constexpr double kWalkBodyRadius = 0.18;
constexpr double kWalkHeadClearance = 0.15;
constexpr double kWalkMinimumEyeHeight = 0.05;

// Screen-space marker sizes, in pixels. Filled markers remain readable at
// millimetre zoom without turning into large targets.
constexpr double kSnapMarkerPixels = 4.5;
// The dark ring drawn under a marker, in pixels. It is what keeps the disc
// legible on the pale grid and on a dark finished surface alike.
constexpr double kMarkerRingPixels = 1.2;
const glm::vec3 kMarkerRingColor(0.10f, 0.11f, 0.13f);
constexpr double kAnchorMarkerPixels = 3.5;
constexpr double kVertexMarkerPixels = 4.0;
constexpr double kPointMarkerPixels = 4.0;

/// Whether two selections hold the same entities, so a tool press that only
/// refreshes them does not report a change the panels would act on.
bool sameSelection(const wb::Selection& a, const wb::Selection& b)
{
    return a.faces == b.faces && a.edges == b.edges && a.vertices == b.vertices &&
           a.points == b.points && a.segments == b.segments && a.texts == b.texts &&
           a.guides == b.guides && a.dimensions == b.dimensions;
}

glm::vec3 axisColor(const wb::Vec3& axis)
{
    if (std::abs(axis.x) > 0.5) return {0.78f, 0.16f, 0.16f};
    if (std::abs(axis.y) > 0.5) return {0.16f, 0.62f, 0.22f};
    return {0.15f, 0.32f, 0.80f};
}

/// Small glyph in the bottom-right quadrant that tells tools with their own
/// behaviour apart without hiding the hotspot.
enum class CursorBadge { None, Eraser, PushPull };

/// Drawing cursor: a small crosshair whose arms stop short of the hotspot, so
/// the inferred point markers underneath stay visible. A white underlay keeps
/// it readable on both the pale grid and dark geometry. `withDot` adds a tiny
/// centre dot for precise aiming; it is much smaller than a snap marker, so the
/// marker still shows around it.
QCursor makeCrosshairCursor(qreal devicePixelRatio, bool withDot, CursorBadge badge)
{
    constexpr int kSize = 26;  // logical pixels
    constexpr double kGap = 5.0;
    constexpr double kMargin = 1.5;
    constexpr double kDotOuter = 1.7;
    constexpr double kDotInner = 0.9;

    // Build the bitmap in device pixels and scale the painter, so the hotspot
    // needs no device-pixel-ratio bookkeeping beyond this line.
    const qreal ratio = devicePixelRatio > 0.0 ? devicePixelRatio : 1.0;
    const int size = qRound(kSize * ratio);
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);

    const double middle = kSize / 2.0;
    QPainterPath path;
    path.moveTo(middle, kMargin);
    path.lineTo(middle, middle - kGap);
    path.moveTo(middle, middle + kGap);
    path.lineTo(middle, kSize - kMargin);
    path.moveTo(kMargin, middle);
    path.lineTo(middle - kGap, middle);
    path.moveTo(middle + kGap, middle);
    path.lineTo(kSize - kMargin, middle);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.scale(ratio, ratio);
    painter.setPen(QPen(QColor(255, 255, 255, 220), 3.0, Qt::SolidLine, Qt::RoundCap));
    painter.drawPath(path);
    painter.setPen(QPen(QColor(20, 22, 28, 235), 1.2, Qt::SolidLine, Qt::RoundCap));
    painter.drawPath(path);

    if (withDot) {
        const QPointF hotspot(middle, middle);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(255, 255, 255, 220));
        painter.drawEllipse(hotspot, kDotOuter, kDotOuter);
        painter.setBrush(QColor(20, 22, 28, 235));
        painter.drawEllipse(hotspot, kDotInner, kDotInner);
    }

    if (badge != CursorBadge::None) {
        painter.save();
        painter.translate(kSize - 6.0, kSize - 6.0);

        if (badge == CursorBadge::Eraser) {
            painter.rotate(-45.0);
            const QRectF body(-5.0, -3.0, 10.0, 6.0);
            painter.setPen(QPen(QColor(255, 255, 255, 220), 3.0, Qt::SolidLine,
                                Qt::RoundCap, Qt::RoundJoin));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(body, 1.5, 1.5);
            painter.setPen(QPen(QColor(20, 22, 28, 235), 1.2));
            painter.setBrush(QColor(238, 241, 245, 235));
            painter.drawRoundedRect(body, 1.5, 1.5);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(74, 80, 92, 235));
            painter.drawRect(QRectF(0.5, -2.2, 3.8, 4.4));
        } else {
            QPainterPath arrow;
            arrow.moveTo(0.0, -4.8);
            arrow.lineTo(3.2, -1.2);
            arrow.moveTo(0.0, 4.8);
            arrow.lineTo(-3.2, 1.2);
            arrow.moveTo(0.0, -4.8);
            arrow.lineTo(0.0, 4.8);
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(QColor(255, 255, 255, 220), 3.0, Qt::SolidLine,
                                Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(arrow);
            painter.setPen(QPen(QColor(20, 22, 28, 235), 1.2, Qt::SolidLine, Qt::RoundCap,
                                Qt::RoundJoin));
            painter.drawPath(arrow);
        }

        painter.restore();
    }
    painter.end();

    return QCursor(pixmap, size / 2, size / 2);
}

glm::vec3 snapColor(wb::SnapKind kind, const wb::Vec3& axis)
{
    switch (kind) {
        case wb::SnapKind::Endpoint: return {0.06f, 0.62f, 0.24f};
        case wb::SnapKind::Point: return {0.76f, 0.43f, 0.06f};
        case wb::SnapKind::Midpoint: return {0.02f, 0.62f, 0.72f};
        case wb::SnapKind::OnEdge: return {0.72f, 0.16f, 0.16f};
        case wb::SnapKind::Intersection: return {0.82f, 0.66f, 0.04f};
        case wb::SnapKind::Parallel:
        case wb::SnapKind::Perpendicular: return {0.72f, 0.16f, 0.62f};
        case wb::SnapKind::Axis: return axisColor(axis);
        case wb::SnapKind::OnFace: return {0.18f, 0.34f, 0.78f};
        case wb::SnapKind::OnGuide: return {0.52f, 0.30f, 0.80f};
        case wb::SnapKind::None: break;
    }
    return {0.30f, 0.32f, 0.36f};
}

void appendLine(std::vector<float>& data, const wb::Vec3& origin, const wb::Vec3& a,
                const wb::Vec3& b, const glm::vec3& color, float alpha = 1.0f)
{
    const wb::Vec3 points[2] = {a, b};
    for (const wb::Vec3& point : points) {
        const wb::Vec3 local = point - origin;
        data.push_back(static_cast<float>(local.x));
        data.push_back(static_cast<float>(local.y));
        data.push_back(static_cast<float>(local.z));
        data.push_back(color.r);
        data.push_back(color.g);
        data.push_back(color.b);
        data.push_back(alpha);
    }
}

QColor snapQColor(wb::SnapKind kind, const wb::Vec3& axis)
{
    const glm::vec3 color = snapColor(kind, axis);
    return QColor::fromRgbF(color.r, color.g, color.b);
}

/// SketchUp's side-count entry: "24s" sets a circle or polygon to 24 sides.
bool parseSideCount(const QString& text, int* sides)
{
    QString value = text.trimmed();
    if (value.size() < 2) return false;
    const QChar last = value.back();
    if (last != QLatin1Char('s') && last != QLatin1Char('S')) return false;

    bool ok = false;
    const int count = value.left(value.size() - 1).trimmed().toInt(&ok);
    if (!ok || count < 3 || count > 96) return false;
    *sides = count;
    return true;
}

/// A bare number, for angles and scale factors (not affected by the project
/// unit). Returns false on anything but a finite, fully consumed value.
bool parsePlainNumber(const QString& text, double* value)
{
    const std::string text8 = text.trimmed().toStdString();
    if (text8.empty()) return false;

    try {
        std::size_t used = 0;
        const double parsed = std::stod(text8, &used);
        if (used != text8.size() || !std::isfinite(parsed)) return false;
        *value = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

constexpr double kDegreesToRadians = 0.01745329251994329577;

/// How far a dimension's value may turn with its line before it is drawn
/// level. A steep value rotated to follow the line reads bottom-to-top, which
/// is slow to read on screen; keeping it level makes a vertical dimension as
/// easy to read as a horizontal one.
constexpr double kDimensionLabelMaxRotationDegrees = 55.0;

double dimensionLabelAngle(const QPointF& a, const QPointF& b)
{
    double angle = std::atan2(b.y() - a.y(), b.x() - a.x()) * 180.0 / 3.14159265358979323846;
    if (angle > 90.0 || angle < -90.0) angle += 180.0;
    if (std::abs(angle) > kDimensionLabelMaxRotationDegrees) return 0.0;
    return angle;
}

/// The four corners of the value's box in widget pixels: `box` centred on
/// `midpoint` and turned by `angleDegrees`. The pick uses the same box the
/// painter draws, so clicking the value hits the dimension it belongs to.
QPolygonF dimensionLabelQuad(const QPointF& midpoint, double angleDegrees, const QRectF& box)
{
    const double radians = angleDegrees * 3.14159265358979323846 / 180.0;
    const double c = std::cos(radians);
    const double s = std::sin(radians);
    const QPointF corners[4] = {box.topLeft(), box.topRight(), box.bottomRight(),
                                box.bottomLeft()};
    QPolygonF quad;
    for (const QPointF& corner : corners) {
        quad << midpoint +
                    QPointF(corner.x() * c - corner.y() * s, corner.x() * s + corner.y() * c);
    }
    return quad;
}

/// Where a text label's leader ends: on the edge of the label's box, in the
/// direction of the anchor. The leader stops at the box so it always points at
/// the text, wherever the anchor stands. If the anchor is inside the box there
/// is no room for a leader, so the anchor itself is returned.
QPointF textLeaderEnd(const QRectF& box, const QPointF& anchor)
{
    const QPointF centre = box.center();
    const double dx = anchor.x() - centre.x();
    const double dy = anchor.y() - centre.y();
    if (dx == 0.0 && dy == 0.0) return centre;
    double t = std::numeric_limits<double>::max();
    if (dx != 0.0) t = std::min(t, box.width() * 0.5 / std::abs(dx));
    if (dy != 0.0) t = std::min(t, box.height() * 0.5 / std::abs(dy));
    if (t >= 1.0) return anchor;
    return centre + QPointF(dx * t, dy * t);
}

}  // namespace

/// Whether the canvas backdrop is dark enough that dark ink would vanish on it.
bool CanvasTheme::dark() const
{
    const double red = background.redF();
    const double green = background.greenF();
    const double blue = background.blueF();
    return 0.2126 * red + 0.7152 * green + 0.0722 * blue < 0.45;
}

void Viewport::setCanvasTheme(const CanvasTheme& theme)
{
    canvasTheme_ = theme;
    meshRenderer_.setLooseEdgeColor(theme.looseEdge);
    updateOverlay();
    update();
}

Viewport::Viewport(QWidget* parent)
    : QOpenGLWidget(parent),
      selectTool_(document_),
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
    // Repaint the whole widget every frame: no partial-update bookkeeping
    // while the renderer is still simple.
    setUpdateBehavior(QOpenGLWidget::NoPartialUpdate);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(320, 240);

    snapLabelTimer_.setSingleShot(true);
    snapLabelTimer_.setInterval(350);
    connect(&snapLabelTimer_, &QTimer::timeout, this, [this] {
        snapLabelVisible_ = true;
        update();
    });
}

Viewport::~Viewport()
{
    if (!resourcesCreated_) return;
    makeCurrent();
    grid_.destroy(this);
    meshRenderer_.destroy(this);
    doneCurrent();
}

void Viewport::initializeGL()
{
    // Headless platforms (Qt's "offscreen" plugin) cannot back a QOpenGLWidget
    // with a real context; bail out instead of calling through null pointers.
    if (!initializeOpenGLFunctions()) {
        const QString reason = tr("OpenGL 3.3 core is not available on this system.");
        qWarning() << "Viewport:" << reason;
        ready_ = false;
        emit initializationFailed(reason);
        return;
    }

    glVersion_ = QString::fromLatin1(reinterpret_cast<const char*>(glGetString(GL_VERSION)));
    glRenderer_ = QString::fromLatin1(reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    qInfo().noquote() << "OpenGL" << glVersion_ << "|" << glRenderer_;

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);

    // From here on the partial results have GL objects to free, even when the
    // shader setup below fails.
    resourcesCreated_ = true;
    ready_ = grid_.initialize(this) && meshRenderer_.initialize(this);
    if (!ready_) {
        const QString reason = tr("The viewport shaders failed to compile.");
        qWarning() << "Viewport:" << reason;
        emit initializationFailed(reason);
        return;
    }

    rebuildModel();
}

void Viewport::resizeGL(int w, int h)
{
    camera_.setViewport(w, h);
    // worldPerPixel() changed with the height, so the screen-sized markers need
    // rebuilding as well.
    updateOverlay();
}

void Viewport::paintGL()
{
    WB_PROFILE_SCOPE("Viewport::paintGL");
    if (!ready_) return;

    const auto now = std::chrono::steady_clock::now();
    if (fpsLastFrame_ != std::chrono::steady_clock::time_point{}) {
        const double gap = std::chrono::duration<double>(now - fpsLastFrame_).count();
        if (gap > 0.0 && gap <= 0.25) {
            fpsActiveSeconds_ += gap;
            ++fpsActiveFrames_;
            if (fpsActiveSeconds_ >= 1.0) {
                emit frameRateChanged(fpsActiveFrames_ / fpsActiveSeconds_);
                fpsActiveSeconds_ = 0.0;
                fpsActiveFrames_ = 0;
            }
        } else {
            // An idle gap between bursts of redraws starts a fresh window
            // instead of reporting the pause as a low frame rate.
            fpsActiveSeconds_ = 0.0;
            fpsActiveFrames_ = 0;
        }
    }
    fpsLastFrame_ = now;

    const int pixelWidth = static_cast<int>(width() * devicePixelRatioF());
    const int pixelHeight = static_cast<int>(height() * devicePixelRatioF());
    glViewport(0, 0, std::max(1, pixelWidth), std::max(1, pixelHeight));

    glClearColor(static_cast<float>(canvasTheme_.background.redF()),
                 static_cast<float>(canvasTheme_.background.greenF()),
                 static_cast<float>(canvasTheme_.background.blueF()), 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    glEnable(GL_DEPTH_TEST);
    glDepthMask(GL_TRUE);
    glEnable(GL_BLEND);
    // Preserve the framebuffer alpha. The widget's back buffer is composited
    // (and read back) as premultiplied RGBA; a translucent grid that lowered
    // alpha turned the whole ground white once the RGB was unpremultiplied.
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                        GL_ONE_MINUS_SRC_ALPHA);
    glLineWidth(1.0f);

    // The grid follows the ground the view shows, not the target's column: a
    // target above the ground (a box top) used to leave the visible ground
    // outside the patch once zoomed in, and the grid vanished around the model.
    glm::dvec3 gridFocus;
    double gridHeight = 0.0;
    camera_.groundFrame(gridFocus, gridHeight);

    // Every pass uses the same reference point: the buffers and the grid are
    // packed around it and the view matrix is built around it, so the GPU's f32
    // maths never sees a coordinate far from the model.
    const glm::mat4 viewProjection = camera_.viewProjectionRelative(renderReference_);
    // The hover stipple is a screen-space pattern, so it needs the ratio between
    // the surface's pixels and the widget's logical pixels.
    meshRenderer_.setPixelScale(static_cast<float>(devicePixelRatioF()));
    grid_.draw(this, viewProjection, gridFocus, gridHeight, renderReference_);
    {
        const glm::dvec3 normal = sectionAxis_ == 0   ? glm::dvec3(1.0, 0.0, 0.0)
                                  : sectionAxis_ == 1 ? glm::dvec3(0.0, 1.0, 0.0)
                                                      : glm::dvec3(0.0, 0.0, 1.0);
        meshRenderer_.setSectionPlane(sectionAxis_ >= 0, normal, sectionPosition_);
    }
    meshRenderer_.draw(this, viewProjection);
    // Tool previews normally draw over the model so a rubber band is never lost
    // behind a face. The fillet's strip is different: it lies on the surface it
    // is rounding, and drawing it through the neighbouring face reads as an edge
    // that is already cut. With X-ray off it is depth-tested like geometry.
    meshRenderer_.setOverlayDepthTest(tool_ == ToolKind::Fillet && !xray_);
    meshRenderer_.drawOverlay(this, viewProjection);

    const wb::SnapHit& snap = activeSnap();
    const bool showLineMeasurement = tool_ == ToolKind::Line && lineTool_.hasAnchor();
    const bool showSnapName = snapLabelVisible_ && snap.valid &&
                              (snap.kind == wb::SnapKind::Endpoint ||
                               snap.kind == wb::SnapKind::Point ||
                               snap.kind == wb::SnapKind::Midpoint ||
                               snap.kind == wb::SnapKind::OnEdge ||
                               snap.kind == wb::SnapKind::Intersection ||
                               snap.kind == wb::SnapKind::Parallel ||
                               snap.kind == wb::SnapKind::Perpendicular);

    // One label style for both readouts: the line's length and the push/pull's
    // distance are the same dark box with a coloured edge at the cursor. Labels
    // stack instead of overlapping: a snapped point's name and a rectangle's
    // size both want the same corner of the cursor, and one used to hide the
    // other whenever the corner snapped.
    std::vector<QRectF> placedLabels;
    const auto drawCursorLabel = [this, &placedLabels](const QPointF& point,
                                                       const QString& text, const QColor& ink) {
        WB_PROFILE_SCOPE("paint::cursorLabel");
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const QFontMetrics metrics(painter.font());
        QRectF box = metrics.boundingRect(text).adjusted(-5.0, -3.0, 5.0, 3.0);
        box.moveTopLeft(QPointF(point.x() + 14.0, point.y() - box.height() * 0.5));
        // Keep the complete readout visible when the cursor is near an editor
        // edge, while preserving its usual position just to the cursor's right.
        box.moveLeft(std::clamp(box.left(), 4.0, std::max(4.0, width() - box.width() - 4.0)));
        box.moveTop(std::clamp(box.top(), 4.0, std::max(4.0, height() - box.height() - 4.0)));
        // A label that would cover one already on screen drops below it.
        for (int guard = 0; guard < 8; ++guard) {
            const QRectF padded = box.adjusted(-2.0, -2.0, 2.0, 2.0);
            const auto clash = std::find_if(placedLabels.begin(), placedLabels.end(),
                                            [&padded](const QRectF& other) {
                                                return other.intersects(padded);
                                            });
            if (clash == placedLabels.end()) break;
            const double below = clash->bottom() + 4.0;
            // Near the bottom edge there is no room under it, so go above.
            if (below + box.height() > height() - 4.0)
                box.moveTop(std::max(4.0, clash->top() - box.height() - 4.0));
            else
                box.moveTop(below);
        }
        placedLabels.push_back(box);
        painter.setPen(QPen(ink, 1.0));
        painter.setBrush(QColor(24, 29, 38, 220));
        painter.drawRoundedRect(box, 3.0, 3.0);
        painter.setPen(Qt::white);
        painter.drawText(box, Qt::AlignCenter, text);
    };

    if (tool_ != ToolKind::None && snap.valid && (showLineMeasurement || showSnapName)) {
        glm::dvec2 projected;
        if (camera_.project(snap.point, projected)) {
            const glm::dvec2 viewport = camera_.viewportSize();
            const double scaleX = viewport.x > 0.0 ? width() / viewport.x : 1.0;
            const double scaleY = viewport.y > 0.0 ? height() / viewport.y : 1.0;
            const QPointF point(projected.x * scaleX, projected.y * scaleY);

            const QString label = showLineMeasurement
                                      ? QString::fromStdString(
                                            wb::formatLength(lineTool_.distance(), unit_))
                                      : snapName(snap.kind);
            drawCursorLabel(point, label, snapQColor(snap.kind, snap.axis));

            // With the Select tool, resting on an edge names the snap and then
            // reads the edge's own length beneath it. It describes the edge, not
            // the point, so it appears only for an On Edge hit over an edge the
            // selection tool actually picked; endpoints and midpoints get no
            // second line.
            if (!showLineMeasurement && snapLabelVisible_ && tool_ == ToolKind::Select &&
                snap.kind == wb::SnapKind::OnEdge &&
                selectTool_.hoveredKind() == wb::SelectionKind::Edge) {
                const wb::Mesh& mesh = document_.mesh();
                const int edge = selectTool_.hoveredEdge();
                if (edge >= 0 && edge < mesh.halfEdgeCount()) {
                    const wb::HalfEdge& halfEdge = mesh.halfEdges()[edge];
                    if (halfEdge.origin >= 0 && halfEdge.next >= 0) {
                        const int destination = mesh.halfEdges()[halfEdge.next].origin;
                        if (destination >= 0) {
                            const double length = glm::distance(
                                mesh.vertices()[halfEdge.origin].position,
                                mesh.vertices()[destination].position);
                            drawCursorLabel(
                                point,
                                QString::fromStdString(wb::formatLength(length, unit_)),
                                snapQColor(snap.kind, snap.axis));
                        }
                    }
                }
            }
        }
    }

    // Push/pull reads out its distance the same way the line tool reads out a
    // length: at the cursor, while the pull is live. A negative distance is a
    // push, and the readout keeps the sign so the direction is visible. It
    // cannot ride on the snap label above: push/pull has no inference snap, so
    // that block never runs for it.
    if (tool_ == ToolKind::PushPull && pushPullTool_.hasFace()) {
        drawCursorLabel(cursorPosition_,
                        QString::fromStdString(wb::formatLength(pushPullTool_.offset(), unit_)),
                        QColor::fromRgbF(kInk[0], kInk[1], kInk[2]));
    }

    // Rotate reads out its angle the same way, at the cursor, while the pivot is
    // held. The angle has already been snapped by the tool, so this is the same
    // number the status line and the preview carry.
    if (tool_ == ToolKind::Rotate && rotateTool_.hasPivot()) {
        constexpr double kRadiansToDegrees = 57.2957795130823208768;
        QString degrees = QString::number(rotateTool_.angle() * kRadiansToDegrees, 'f', 1);
        if (degrees.endsWith(QLatin1String(".0"))) degrees.chop(2);
        drawCursorLabel(cursorPosition_, degrees + QStringLiteral("\u00b0"),
                        QColor::fromRgbF(kInk[0], kInk[1], kInk[2]));
    }

    // Board snapping names the alignment and its offset at the cursor, so the
    // placement is readable while the board is still travelling.
    if (tool_ == ToolKind::Move && moveTool_.boardSnap().valid) {
        const wb::BoardSnapCandidate& boardSnap = moveTool_.boardSnap();
        const QString label =
            QStringLiteral("%1 · %2")
                .arg(boardSnapName(boardSnap.kind),
                     QString::fromStdString(wb::formatLength(boardSnap.offset, unit_)));
        drawCursorLabel(cursorPosition_, label, QColor::fromRgbF(0.06f, 0.55f, 0.58f));
    }

    // Scale reads out the live resulting size at the cursor while a handle or
    // reference is being dragged, naming the axis for a single-axis handle.
    if (tool_ == ToolKind::Scale && scaleTool_.currentSize() > 0.0) {
        const QString size = QString::fromStdString(
            wb::formatLength(scaleTool_.currentSize(), unit_));
        const QString label =
            scaleTool_.handleMode() && scaleTool_.handleAxis() >= 0
                ? QStringLiteral("%1: %2")
                      .arg(QLatin1Char("XYZ"[scaleTool_.handleAxis()]))
                      .arg(size)
                : size;
        drawCursorLabel(cursorPosition_, label,
                        QColor::fromRgbF(kInk[0], kInk[1], kInk[2]));
    }

    // The protractor's live angle sits at the cursor, like Rotate's. The
    // status line carries the same number and keeps the finished reading.
    if (tool_ == ToolKind::Protractor && protractorTool_.hasBase()) {
        constexpr double kRadiansToDegrees = 57.2957795130823208768;
        QString degrees = QString::number(protractorTool_.angle() * kRadiansToDegrees, 'f', 1);
        if (degrees.endsWith(QLatin1String(".0"))) degrees.chop(2);
        drawCursorLabel(cursorPosition_, degrees + QStringLiteral("\u00b0"),
                        QColor::fromRgbF(kInk[0], kInk[1], kInk[2]));
    }

    // Tape measurements remain readable after the guide is committed. The
    // label is screen-facing but rotated to follow the measured segment, with
    // a small light backing so it does not disappear into the model.
    const auto drawMeasurementLabel = [this](QPainter& painter, const wb::Vec3& first,
                                              const wb::Vec3& second, double distance,
                                              const QColor& border, const QColor& text) {
        glm::dvec2 firstProjected;
        glm::dvec2 secondProjected;
        if (!camera_.project(first, firstProjected) || !camera_.project(second, secondProjected))
            return;

        const glm::dvec2 viewport = camera_.viewportSize();
        const double scaleX = viewport.x > 0.0 ? width() / viewport.x : 1.0;
        const double scaleY = viewport.y > 0.0 ? height() / viewport.y : 1.0;
        const QPointF a(firstProjected.x * scaleX, firstProjected.y * scaleY);
        const QPointF b(secondProjected.x * scaleX, secondProjected.y * scaleY);
        const QPointF midpoint = (a + b) * 0.5;
        const double screenLength = std::hypot(b.x() - a.x(), b.y() - a.y());
        if (screenLength < 14.0) return;

        const double angle = dimensionLabelAngle(a, b);

        const QString label = QString::fromStdString(wb::formatLength(distance, unit_));
        const QFontMetrics metrics(painter.font());
        const QRectF box = metrics.boundingRect(label).adjusted(-5.0, -3.0, 5.0, 3.0);
        painter.save();
        painter.translate(midpoint);
        painter.rotate(angle);
        painter.setPen(QPen(border, 1.0));
        painter.setBrush(QColor(247, 249, 252, 232));
        painter.drawRoundedRect(box, 4.0, 4.0);
        painter.setPen(text);
        painter.drawText(box, Qt::AlignCenter, label);
        painter.restore();
    };

    // Dimensions: the measured span lifted clear of the model. The value is
    // formatted here, when it is drawn, so changing the project unit changes how
    // the length reads without touching the geometry or the saved anchors.
    if (!document_.dimensions().empty()) {
        WB_PROFILE_SCOPE("paint::dimensions");
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const glm::dvec2 viewport = camera_.viewportSize();
        const double scaleX = viewport.x > 0.0 ? width() / viewport.x : 1.0;
        const double scaleY = viewport.y > 0.0 ? height() / viewport.y : 1.0;
        const std::vector<int>& selectedDimensions = document_.selection().dimensions;
        const std::vector<int>& markedDimensions = eraserTool_.markedDimensions();

        for (int index = 0; index < static_cast<int>(document_.dimensions().size()); ++index) {
            // While a dimension is being dragged the candidate is drawn in its
            // place, so the edit is visible before the document is written.
            const bool editing = dimensionEdit_.active() && dimensionEdit_.index() == index;
            const wb::Dimension& dimension =
                editing ? dimensionEdit_.candidate() : document_.dimensions()[index];
            glm::dvec2 anchorA;
            glm::dvec2 anchorB;
            glm::dvec2 lineA;
            glm::dvec2 lineB;
            if (!camera_.project(dimension.a, anchorA) ||
                !camera_.project(dimension.b, anchorB) ||
                !camera_.project(dimension.a + dimension.offset, lineA) ||
                !camera_.project(dimension.b + dimension.offset, lineB))
                continue;

            const QPointF a(anchorA.x * scaleX, anchorA.y * scaleY);
            const QPointF b(anchorB.x * scaleX, anchorB.y * scaleY);
            const QPointF liftedA(lineA.x * scaleX, lineA.y * scaleY);
            const QPointF liftedB(lineB.x * scaleX, lineB.y * scaleY);

            const bool eraseMarked =
                tool_ == ToolKind::Eraser &&
                (index == eraserTool_.hoveredDimension() ||
                 std::find(markedDimensions.begin(), markedDimensions.end(), index) !=
                     markedDimensions.end());
            const bool selected =
                std::find(selectedDimensions.begin(), selectedDimensions.end(), index) !=
                selectedDimensions.end();
            const bool hovered =
                tool_ == ToolKind::Select && index == hoveredDimension_ && !selected;

            // The label chip keeps its pale paper and dark ink in every theme,
            // but the lines have no chip behind them: on a dark canvas they
            // take a lighter slate so they do not vanish into the backdrop.
            const bool darkCanvas = canvasTheme_.dark();
            QColor lineColour = darkCanvas ? QColor(154, 168, 192, 235)
                                           : QColor(76, 94, 118, 220);
            QColor borderColour = darkCanvas ? QColor(154, 168, 192, 230)
                                             : QColor(67, 91, 126, 210);
            QColor textColour(39, 52, 73);
            if (eraseMarked) {
                lineColour = darkCanvas ? QColor(255, 120, 120) : QColor(220, 38, 38);
                borderColour = lineColour;
                textColour = QColor(153, 27, 27);
            } else if (selected) {
                lineColour = darkCanvas ? QColor(125, 165, 255) : QColor(37, 99, 235);
                borderColour = lineColour;
                textColour = QColor(23, 63, 153);
            } else if (hovered) {
                lineColour = darkCanvas ? QColor(140, 178, 238) : QColor(96, 143, 214);
                borderColour = lineColour;
                textColour = QColor(39, 52, 73);
            }

            painter.setPen(
                QPen(lineColour, selected || eraseMarked ? 1.9 : (hovered ? 1.5 : 1.1)));
            painter.setBrush(Qt::NoBrush);
            painter.drawLine(a, liftedA);
            painter.drawLine(b, liftedB);
            painter.drawLine(liftedA, liftedB);

            // An oblique tick at each end, the way a dimension marks its extent.
            const QPointF span = liftedB - liftedA;
            const double spanLength = std::hypot(span.x(), span.y());
            if (spanLength > 1e-6) {
                const QPointF along = span / spanLength;
                constexpr double kTickAngle = 0.78539816339744830962;  // 45 degrees
                const QPointF tick(std::cos(kTickAngle) * along.x() -
                                       std::sin(kTickAngle) * along.y(),
                                   std::sin(kTickAngle) * along.x() +
                                       std::cos(kTickAngle) * along.y());
                painter.drawLine(liftedA - tick * 4.0, liftedA + tick * 4.0);
                painter.drawLine(liftedB - tick * 4.0, liftedB + tick * 4.0);
            }

            drawMeasurementLabel(painter, dimension.a + dimension.offset,
                                 dimension.b + dimension.offset, dimension.length(),
                                 borderColour, textColour);

            // A selected dimension shows where it can be grabbed: its two ends
            // and the middle of its line. The line itself is a grab as well.
            if (tool_ == ToolKind::Select && selected) {
                painter.setPen(QPen(QColor(37, 99, 235), 1.2));
                painter.setBrush(QColor(255, 255, 255, 235));
                const QPointF gripPoints[] = {a, b, (liftedA + liftedB) * 0.5};
                for (const QPointF& gripPoint : gripPoints)
                    painter.drawRect(
                        QRectF(gripPoint.x() - 3.5, gripPoint.y() - 3.5, 7.0, 7.0));
            }
        }
    }

    // The joint's clear space on each side of its footprint, drawn where the
    // cut will land: this is how the placement is aimed before the click. The
    // drawing lives in render/JointLabels, so it can be painted into an image
    // and checked without a window.
    if (tool_ == ToolKind::Joint && jointTool_.hasFace() && !jointTool_.gaps().empty()) {
        WB_PROFILE_SCOPE("paint::jointLabels");
        std::vector<wb::PlacementGap> gaps;
        gaps.reserve(jointTool_.gaps().size());
        for (const wb::JointGap& gap : jointTool_.gaps())
            gaps.push_back({gap.from, gap.to, gap.distance});
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        wb::drawJointPlacementLabels(painter, camera_, jointTool_.previewLines(), gaps, unit_,
                                     width(), height());
    }

    // Router face cues: the reference face the base rides on and, when the bit
    // has a bearing, the bearing face it follows. Distinct tints make the swap
    // from Tab readable before the cut, and the labels name each face.
    if (tool_ == ToolKind::Router && routerTool_.hasEdge()) {
        WB_PROFILE_SCOPE("paint::routerCues");
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        wb::drawRouterFaceCues(painter, document_.mesh(), camera_, width(), height(),
                               routerTool_.referenceFace(), routerTool_.bearingFace(),
                               tr("Reference face"), tr("Bearing face"));
    }

    // Guides go through the model's line buffer, which draws every edge in one
    // colour, so a picked or hovered guide is drawn again here — the overlay is
    // the only place a highlight can reach it. It takes the same extension the
    // guide gets in the buffer, so the whole line reads as picked rather than a
    // highlighted stub in the middle of it.
    const std::vector<int>& pickedGuides = document_.selection().guides;
    const int hoveredGuide = selectTool_.hoveredGuide();
    if (!pickedGuides.empty() || hoveredGuide >= 0) {
        WB_PROFILE_SCOPE("paint::guideHighlight");
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const glm::dvec2 viewport = camera_.viewportSize();
        const double scaleX = viewport.x > 0.0 ? width() / viewport.x : 1.0;
        const double scaleY = viewport.y > 0.0 ? height() / viewport.y : 1.0;
        const double reach = std::max(camera_.viewHeight() * 50.0, 1.0);

        const auto paintGuide = [&](int index, const QColor& colour, double penWidth) {
            if (index < 0 || index >= static_cast<int>(document_.guides().size())) return;
            const wb::Segment& guide = document_.guides()[index];
            const wb::Vec3 span = guide.b - guide.a;
            const double length = glm::length(span);
            if (length <= wb::kGeometryEpsilon) return;
            const wb::Vec3 unit = span / length;
            wb::Vec3 worldStart = guide.a - unit * reach;
            wb::Vec3 worldEnd = guide.b + unit * reach;
            const wb::Vec3 eye = camera_.eye();
            const wb::Vec3 forward = glm::normalize(camera_.target() - eye);
            const double nearDepth = std::max(1e-3, camera_.distance() * 0.05);
            double startDepth = glm::dot(worldStart - eye, forward);
            double endDepth = glm::dot(worldEnd - eye, forward);
            if (startDepth <= nearDepth && endDepth <= nearDepth) return;
            if (startDepth <= nearDepth) {
                const double t = (nearDepth - startDepth) / (endDepth - startDepth);
                worldStart += (worldEnd - worldStart) * t;
                startDepth = nearDepth;
            }
            if (endDepth <= nearDepth) {
                const double t = (nearDepth - endDepth) / (startDepth - endDepth);
                worldEnd += (worldStart - worldEnd) * t;
            }
            glm::dvec2 start;
            glm::dvec2 end;
            if (!camera_.project(worldStart, start) || !camera_.project(worldEnd, end))
                return;
            const QPointF screenStart(start.x * scaleX, start.y * scaleY);
            const QPointF screenEnd(end.x * scaleX, end.y * scaleY);
            const QPointF screenSpan = screenEnd - screenStart;
            const double screenLength = std::hypot(screenSpan.x(), screenSpan.y());
            if (screenLength <= 1e-6) return;
            const QPointF direction = screenSpan / screenLength;
            const QPointF centre = (screenStart + screenEnd) * 0.5;
            const double screenReach = std::hypot(width(), height()) + 8.0;
            QPen pen(colour, penWidth);
            pen.setCapStyle(Qt::RoundCap);
            painter.setPen(pen);
            painter.setBrush(Qt::NoBrush);
            painter.drawLine(centre - direction * screenReach,
                             centre + direction * screenReach);

            // Also mark the measured span itself. The screen-space extension
            // identifies the infinite guide, while this brighter segment makes
            // the selected endpoints unmistakable beside its length label.
            glm::dvec2 measuredStart;
            glm::dvec2 measuredEnd;
            if (camera_.project(guide.a, measuredStart) && camera_.project(guide.b, measuredEnd)) {
                const QPointF first(measuredStart.x * scaleX, measuredStart.y * scaleY);
                const QPointF second(measuredEnd.x * scaleX, measuredEnd.y * scaleY);
                QPen measuredPen(colour, penWidth + 1.2);
                measuredPen.setCapStyle(Qt::RoundCap);
                painter.setPen(measuredPen);
                painter.drawLine(first, second);
                painter.setBrush(colour);
                painter.drawEllipse(first, penWidth + 1.0, penWidth + 1.0);
                painter.drawEllipse(second, penWidth + 1.0, penWidth + 1.0);
            }
        };

        for (int index : pickedGuides) paintGuide(index, QColor(16, 92, 198, 255), 3.2);
        if (hoveredGuide >= 0 && std::find(pickedGuides.begin(), pickedGuides.end(),
                                           hoveredGuide) == pickedGuides.end())
            paintGuide(hoveredGuide, QColor(24, 104, 196, 120), 1.8);
    }

    // Guide measurement labels are drawn after the guide highlight: the picked
    // guide is painted here, over the line buffer, so a label drawn earlier
    // would sit behind the blue line that covers it.
    if (!document_.guides().empty() || (tool_ == ToolKind::TapeMeasure && tapeTool_.hasStart())) {
        WB_PROFILE_SCOPE("paint::guides");
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        // A protractor's angle guide has a direction, not a length worth
        // reading, so it carries no measurement label.
        for (const wb::Segment& guide : document_.guides()) {
            if (guide.dotted) continue;
            drawMeasurementLabel(painter, guide.a, guide.b, glm::distance(guide.a, guide.b),
                                 QColor(67, 91, 126, 210), QColor(39, 52, 73));
        }
        if (tool_ == ToolKind::TapeMeasure && tapeTool_.hasStart() && snap.valid)
            drawMeasurementLabel(painter, tapeTool_.start(), snap.point, tapeTool_.distance(),
                                 QColor(67, 91, 126, 210), QColor(39, 52, 73));
    }

    // Model text labels: screen-facing, anchored at their model point, so they
    // stay readable at any zoom or orbit.
    if (!document_.texts().empty()) {
        WB_PROFILE_SCOPE("paint::textLabels");
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const glm::dvec2 viewport = camera_.viewportSize();
        const double scaleX = viewport.x > 0.0 ? width() / viewport.x : 1.0;
        const double scaleY = viewport.y > 0.0 ? height() / viewport.y : 1.0;

        const std::vector<int>& selectedTexts = document_.selection().texts;
        for (int index = 0; index < static_cast<int>(document_.texts().size()); ++index) {
            const wb::TextLabel& textLabel = document_.texts()[index];
            glm::dvec2 projected;
            if (!camera_.project(textLabel.position, projected)) continue;
            const QPointF point(projected.x * scaleX, projected.y * scaleY);
            const QString label = QString::fromStdString(textLabel.text);
            const QFontMetrics metrics(painter.font());
            const bool selected =
                std::find(selectedTexts.begin(), selectedTexts.end(), index) != selectedTexts.end();
            const std::vector<int>& markedTexts = eraserTool_.markedTexts();
            const bool eraseMarked =
                tool_ == ToolKind::Eraser &&
                (index == eraserTool_.hoveredText() ||
                 std::find(markedTexts.begin(), markedTexts.end(), index) != markedTexts.end());
            const QRectF box = metrics.boundingRect(label)
                                   .translated(point.x() + 12.0, point.y() - 10.0)
                                   .adjusted(-4.0, -2.0, 4.0, 2.0);

            // A label placed at the end of a drag keeps that line: it runs from
            // the point being named to the text, so the text can stand clear of
            // the geometry it describes.
            if (textLabel.hasLeader) {
                glm::dvec2 anchorProjected;
                if (camera_.project(textLabel.anchor, anchorProjected)) {
                    const QPointF start(anchorProjected.x * scaleX, anchorProjected.y * scaleY);
                    // The leader stops at the edge of the text box, so it always
                    // points at the label it names.
                    const QPointF end = textLeaderEnd(box, start);
                    // Dotted, like the guide the two clicks drew: the leader is an
                    // annotation, not an edge of the model. A selected label keeps
                    // the dots and only changes their colour.
                    const QColor leaderColour =
                        selected ? QColor(24, 104, 196, 245)
                                 : (canvasTheme_.dark() ? QColor(154, 172, 205, 220)
                                                        : QColor(96, 108, 126, 210));
                    QPen leader(leaderColour, selected ? 2.2 : 1.2, Qt::DotLine);
                    leader.setDashPattern({1.5, 2.5});
                    leader.setCapStyle(Qt::RoundCap);
                    painter.setPen(leader);
                    painter.setBrush(Qt::NoBrush);
                    painter.drawLine(start, end);
                    painter.setPen(QPen(selected ? QColor(24, 104, 196, 245)
                                                 : QColor(60, 68, 82),
                                        selected ? 1.6 : 1.0));
                    painter.setBrush(QColor(255, 255, 255, selected ? 232 : 220));
                    const double anchorRadius = selected ? 3.8 : 2.5;
                    painter.drawEllipse(start, anchorRadius, anchorRadius);
                }
            } else {
                painter.setPen(QPen(QColor(60, 68, 82), 1.0));
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(point, 2.5, 2.5);
            }

            if (index == editingText_) continue;

            painter.setPen(QPen(eraseMarked ? QColor(220, 38, 38) : QColor(60, 68, 82),
                                eraseMarked ? 1.6 : 1.0));
            painter.setBrush(eraseMarked ? QColor(254, 226, 226, 235)
                                         : QColor(255, 255, 255, 220));
            painter.drawRoundedRect(box, 3.0, 3.0);
            painter.setPen(eraseMarked ? QColor(153, 27, 27) : QColor(28, 34, 44));
            painter.drawText(box, Qt::AlignCenter, label);

            // The selection ring is the only feedback a label has: it has no
            // shaded face to tint, so the box itself says it is picked.
            if (eraseMarked) {
                painter.setPen(QPen(QColor(220, 38, 38), 1.8));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(box.adjusted(-3.0, -3.0, 3.0, 3.0), 5.0, 5.0);
            } else if (selected) {
                painter.setPen(QPen(QColor(37, 99, 235), 1.6));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(box.adjusted(-3.0, -3.0, 3.0, 3.0), 5.0, 5.0);
            }
        }
    }

    // Component edit mode says so on the canvas: the rest of the model is still
    // visible for reference, but only the open component can be picked.
    if (editComponent_ >= 0) {
        WB_PROFILE_SCOPE("paint::componentChrome");
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        // A dotted frame around what is open. Everything else stays on screen
        // for reference, so the frame is what marks the object the edit applies
        // to without hiding the rest of the model.
        const glm::dvec2 editViewport = camera_.viewportSize();
        const double editScaleX = editViewport.x > 0.0 ? width() / editViewport.x : 1.0;
        const double editScaleY = editViewport.y > 0.0 ? height() / editViewport.y : 1.0;
        QRectF frame;
        bool firstPoint = true;
        const wb::Mesh& editMesh = document_.mesh();
        for (int face : document_.componentFaces(editComponent_)) {
            if (face < 0 || face >= editMesh.faceCount()) continue;
            for (int vertex : editMesh.faceLoop(face)) {
                if (vertex < 0 || vertex >= editMesh.vertexCount()) continue;
                glm::dvec2 projected;
                if (!camera_.project(editMesh.vertices()[vertex].position, projected)) continue;
                const QPointF point(projected.x * editScaleX, projected.y * editScaleY);
                frame = firstPoint ? QRectF(point, point) : frame.united(QRectF(point, point));
                firstPoint = false;
            }
        }
        if (!firstPoint) {
            // Kept screen-aligned and slightly clear of the geometry, so the
            // frame reads as a marker around it rather than as one more edge.
            frame = frame.adjusted(-10.0, -10.0, 10.0, 10.0);
            QPen framePen(QColor(37, 99, 235, 200), 1.4);
            framePen.setDashPattern({2.0, 4.0});
            framePen.setCapStyle(Qt::RoundCap);
            painter.setPen(framePen);
            painter.setBrush(QColor(37, 99, 235, 14));
            painter.drawRoundedRect(frame, 10.0, 10.0);
        }

        QFont font = painter.font();
        font.setBold(true);
        font.setPixelSize(13);
        painter.setFont(font);

        const QString title = tr("Editing component \u201c%1\u201d").arg(editingComponentName());
        const QString hint = tr("Esc returns to the whole model");
        const QFontMetrics metrics(painter.font());
        const double textWidth =
            std::max(metrics.horizontalAdvance(title), metrics.horizontalAdvance(hint));
        const QRectF box((width() - textWidth) * 0.5 - 16.0, 14.0, textWidth + 32.0,
                         metrics.height() * 2.0 + 22.0);

        painter.setPen(QPen(QColor(53, 66, 86), 1.0));
        painter.setBrush(QColor(32, 39, 50, 238));
        painter.drawRoundedRect(box, 9.0, 9.0);
        painter.setPen(QColor(154, 212, 255));
        painter.drawText(box.adjusted(0.0, 7.0, 0.0, 0.0), Qt::AlignHCenter | Qt::AlignTop, title);
        painter.setPen(QColor(226, 232, 240));
        painter.drawText(box.adjusted(0.0, 0.0, 0.0, -7.0), Qt::AlignHCenter | Qt::AlignBottom,
                         hint);
    }

    // While a mate cut is armed, the canvas names the mode and the piece being
    // drawn, so the state is clear even when the Joints card is closed.
    if (tool_ == ToolKind::Joint && jointTool_.mateMode()) {
        WB_PROFILE_SCOPE("paint::mateBanner");
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QFont font = painter.font();
        font.setBold(true);
        font.setPixelSize(12);
        painter.setFont(font);
        const bool boxJoint = jointTool_.family() == wb::JointFamily::BoxJoint;
        const QString text = tr("Mate cut is on: click the mating board to cut %1")
                                 .arg(boxJoint ? tr("fingers") : tr("pins"));
        const QFontMetrics metrics(painter.font());
        const double textWidth = metrics.horizontalAdvance(text);
        const double top = editComponent_ >= 0 ? 70.0 : 14.0;
        const QRectF box((width() - textWidth) * 0.5 - 14.0, top, textWidth + 28.0,
                         metrics.height() + 12.0);
        painter.setPen(QPen(QColor(32, 120, 92), 1.2));
        painter.setBrush(QColor(20, 48, 40, 230));
        painter.drawRoundedRect(box, 9.0, 9.0);
        painter.setPen(QColor(154, 236, 201));
        painter.drawText(box, Qt::AlignCenter, text);
    }

    // Keep the circle's live radius at the cursor while it is being drawn, the
    // same way the rectangle reads out its sides and the line its length. A
    // typed radius already updates the tool's radius, so the label follows it.
    if ((tool_ == ToolKind::Circle && circleTool_.hasCentre()) ||
        (tool_ == ToolKind::Polygon && polygonTool_.hasCentre())) {
        const wb::CircleTool& shape = tool_ == ToolKind::Circle ? circleTool_ : polygonTool_;
        drawCursorLabel(cursorPosition_,
                        QString::fromStdString(wb::formatLength(shape.radius(), unit_)),
                        QColor::fromRgbF(kInk[0], kInk[1], kInk[2]));
    }

    // Keep the active rectangle dimensions above the model and annotations so
    // they read as cursor feedback rather than as another piece of geometry.
    if (tool_ == ToolKind::Rectangle && rectangleTool_.hasCorner()) {
        const double width = rectangleMeasurementPreview_ ? rectanglePreviewWidth_
                                                          : rectangleTool_.width();
        const double depth = rectangleMeasurementPreview_ ? rectanglePreviewDepth_
                                                          : rectangleTool_.depth();
        const QString size = QStringLiteral("%1 × %2")
                                 .arg(QString::fromStdString(
                                          wb::formatLength(width, unit_)),
                                      QString::fromStdString(
                                          wb::formatLength(depth, unit_)));
        drawCursorLabel(cursorPosition_, size,
                        QColor::fromRgbF(kInk[0], kInk[1], kInk[2]));
    }

    // Eraser stroke feedback: draw a crimson trail along the drag path,
    // thickened crimson lines over marked edges/guides, and a marked count
    // badge beside the cursor so it is obvious what will be deleted on release.
    if (tool_ == ToolKind::Eraser) {
        WB_PROFILE_SCOPE("paint::eraserFeedback");
        const std::vector<wb::Vec3>& markedLines = eraserTool_.previewLines();
        if ((erasing_ && eraserStrokePath_.size() >= 2) || !markedLines.empty()) {
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing, true);
            const glm::dvec2 viewport = camera_.viewportSize();
            const double scaleX = viewport.x > 0.0 ? width() / viewport.x : 1.0;
            const double scaleY = viewport.y > 0.0 ? height() / viewport.y : 1.0;

            if (!markedLines.empty()) {
                QPen markPen(QColor(220, 38, 38, 235), 2.6, Qt::SolidLine, Qt::RoundCap);
                painter.setPen(markPen);
                for (std::size_t i = 0; i + 1 < markedLines.size(); i += 2) {
                    glm::dvec2 pa;
                    glm::dvec2 pb;
                    if (!camera_.project(markedLines[i], pa) ||
                        !camera_.project(markedLines[i + 1], pb))
                        continue;
                    painter.drawLine(QPointF(pa.x * scaleX, pa.y * scaleY),
                                     QPointF(pb.x * scaleX, pb.y * scaleY));
                }
            }

            if (erasing_ && eraserStrokePath_.size() >= 2) {
                QPen trailPen(QColor(220, 38, 38, 110), 4.0, Qt::SolidLine, Qt::RoundCap,
                              Qt::RoundJoin);
                painter.setPen(trailPen);
                painter.setBrush(Qt::NoBrush);
                painter.drawPolyline(eraserStrokePath_.data(),
                                     static_cast<int>(eraserStrokePath_.size()));
            }
        }
        if (erasing_ && eraserTool_.markedCount() > 0) {
            drawCursorLabel(cursorPosition_,
                            QStringLiteral("× %1").arg(eraserTool_.markedCount()),
                            QColor(200, 30, 30));
        }
    }

    WB_PROFILE_FRAME();
}

// ---------------------------------------------------------------------------
// Document and rendering
// ---------------------------------------------------------------------------

void Viewport::rebuildModel()
{
    WB_PROFILE_SCOPE("Viewport::rebuildModel");
    if (!ready_) return;
    // Geometry changed: drop the cached vertex projection so the next hover
    // reprojects the mesh.
    pickCache_.clear();
    renderedRevision_ = document_.revision();

    // initializeGL already holds the context; drawing input does not.
    const bool borrowed = QOpenGLContext::currentContext() != context();
    if (borrowed) makeCurrent();

    // Edits and undo renumber faces, so the edit scope is resolved from the
    // component's stable face ids on every rebuild. A component with no faces
    // left has nothing to edit, so the mode closes itself.
    if (editComponent_ >= 0) {
        const std::vector<int> scope = document_.componentFaces(editComponent_);
        if (scope.empty())
            endComponentEdit();
        else
            selectTool_.setFaceScope(scope);
    }

    // The grain direction a group or component carries goes with the mesh: the
    // renderer guesses one from the shape only where the model has none. While
    // Hide Rest of Model is on and a component is open, only that definition's
    // own geometry is drawn; loose edges and guides go with the rest.
    const int onlyComponent = hiddenRestComponent();
    wb::RenderMesh render = wb::renderDocument(document_, onlyComponent);
    // Drawn lines, arcs and solid guides sit on the canvas rather than on a
    // face, so they go in their own line buffer and keep their own colour.
    std::vector<double> looseLines;
    if (onlyComponent < 0) {
        WB_PROFILE_SCOPE("rebuild::looseAndGuides");
        for (const wb::Segment& segment : document_.looseEdges()) {
            const wb::Vec3 points[2] = {segment.a, segment.b};
            for (const wb::Vec3& point : points) {
                looseLines.push_back(point.x);
                looseLines.push_back(point.y);
                looseLines.push_back(point.z);
            }
        }
        // Guides are reference geometry: drawn with the edges, but never in the
        // mesh, so they do not snap, cut, or push/pull. They read as infinite lines,
        // so each is extended well past the visible height around its anchor. A
        // dotted guide is drawn in the overlay instead, so its dashes keep a
        // constant screen size; it is skipped here to avoid a solid line under them.
        const double guideReach = std::max(camera_.viewHeight() * 50.0, 1.0);
        for (const wb::Segment& guide : document_.guides()) {
            if (guide.dotted) continue;
            const wb::Vec3 direction = guide.b - guide.a;
            const double length = glm::length(direction);
            if (length <= wb::kGeometryEpsilon) continue;

            const wb::Vec3 unit = direction / length;
            const wb::Vec3 start = guide.a - unit * guideReach;
            const wb::Vec3 end = guide.b + unit * guideReach;
            const wb::Vec3 segments[6] = {start, guide.a, guide.a, guide.b, guide.b, end};
            for (const wb::Vec3& point : segments) {
                looseLines.push_back(point.x);
                looseLines.push_back(point.y);
                looseLines.push_back(point.z);
            }
        }
    }

    // Pack the GPU buffers around the model's own centre. A model kilometres
    // from the world origin would otherwise lose its millimetre detail to the
    // float mantissa on the way in, however precise the camera is.
    if (!document_.empty()) {
        WB_PROFILE_SCOPE("rebuild::bounds");
        wb::Vec3 minimum;
        wb::Vec3 maximum;
        document_.bounds(minimum, maximum);
        renderReference_ = 0.5 * (minimum + maximum);
    } else {
        renderReference_ = camera_.target();
    }

    {
        WB_PROFILE_SCOPE("rebuild::setMesh");
        meshRenderer_.setMesh(this, render, highlightedFaces_, hoveredFaces_, renderReference_);
        // Loose lines are packed around the same reference as the mesh, so this
        // must follow setMesh, which records the reference.
        meshRenderer_.setLooseLines(this, looseLines);
    }
    meshRenderer_.setFaceMarks(this, highlightedFaces_, hoveredFaces_, dangerFaces_,
                               document_.selection().instances, hoveredInstances_,
                               dangerInstances_);
    if (borrowed) doneCurrent();

    emit documentChanged();
    update();
}

void Viewport::zoomExtents()
{
    if (document_.empty()) {
        camera_.reset();
    } else {
        wb::Vec3 min;
        wb::Vec3 max;
        document_.bounds(min, max);
        // focus(), not frame(): frame() has a half-metre minimum radius, which
        // leaves a millimetre-scale sketch as a speck in a metre-wide view.
        // Focus keeps the same framing and margins without that floor, so Zoom
        // Extents actually fills the window for small models.
        camera_.focus(0.5 * (min + max), std::max(0.5 * glm::length(max - min), 1e-3));
    }
    refreshHoverAtCursor();
    emit viewChanged();
    update();
}

void Viewport::refreshView()
{
    refreshHoverAtCursor();
    emit viewChanged();
    update();
}

void Viewport::reloadDocument()
{
    resetToolActions();
    jointTool_.forgetPrimaryCut();
    // A saved project may already carry a repeated pattern cut from an earlier
    // session; recover it so its mating half can still be cut after reopening.
    jointTool_.detectPrimaryCut();
    emit jointSettingsChanged();
    editComponent_ = -1;
    document_.setActiveComponent(-1);
    selectTool_.setFaceScope({});
    highlightedFaces_.clear();
    hoveredFaces_.clear();
    dangerFaces_.clear();
    dangerInstances_.clear();
    rebuildModel();
    zoomExtents();
    updateOverlay();
    emitToolStatus();
    update();
}

// ---------------------------------------------------------------------------
// Tools
// ---------------------------------------------------------------------------

const wb::SnapHit& Viewport::activeSnap() const
{
    static const wb::SnapHit kNone;
    if (lookingAround_ || turningCamera_ || orbitTool_ || orbitDrag_ || walking_ || walkingDrag_)
        return kNone;
    if (positioningCamera_) return hoverSnap_;
    if (tool_ == ToolKind::Select) return hoverSnap_;
    if (tool_ == ToolKind::Move) return moveTool_.snap();
    if (tool_ == ToolKind::Mate) return mateTool_.snap();
    if (tool_ == ToolKind::Line) return lineTool_.snap();
    if (tool_ == ToolKind::Rectangle) return rectangleTool_.snap();
    if (tool_ == ToolKind::Circle) return circleTool_.snap();
    if (tool_ == ToolKind::Arc) return arcTool_.snap();
    if (tool_ == ToolKind::Polygon) return polygonTool_.snap();
    if (tool_ == ToolKind::TapeMeasure) return tapeTool_.snap();
    if (tool_ == ToolKind::Protractor) return protractorTool_.snap();
    if (tool_ == ToolKind::Joint) return jointTool_.snap();
    if (tool_ == ToolKind::Board) return boardTool_.snap();
    if (tool_ == ToolKind::Text) return textTool_.snap();
    if (tool_ == ToolKind::Scale)
        return draggingScaleHandle_ ? hoverSnap_ : scaleTool_.snap();
    return kNone;  // push/pull and rotate have no snap marker
}

const std::vector<wb::Vec3>& Viewport::activePreview() const
{
    static const std::vector<wb::Vec3> kNone;
    if (tool_ == ToolKind::Line) return lineTool_.previewLines();
    if (tool_ == ToolKind::Rectangle) return rectangleTool_.previewLines();
    if (tool_ == ToolKind::Circle) return circleTool_.previewLines();
    if (tool_ == ToolKind::Arc) return arcTool_.previewLines();
    if (tool_ == ToolKind::Polygon) return polygonTool_.previewLines();
    if (tool_ == ToolKind::PushPull) return pushPullTool_.previewLines();
    if (tool_ == ToolKind::Move) return moveTool_.previewLines();
    if (tool_ == ToolKind::Mate) return mateTool_.previewLines();
    if (tool_ == ToolKind::Offset) return offsetTool_.previewLines();
    if (tool_ == ToolKind::Fillet) return filletTool_.previewLines();
    if (tool_ == ToolKind::Router) return routerTool_.previewLines();
    if (tool_ == ToolKind::Rotate) return rotateTool_.previewLines();
    if (tool_ == ToolKind::Scale) return scaleTool_.previewLines();
    if (tool_ == ToolKind::TapeMeasure) return tapeTool_.previewLines();
    if (tool_ == ToolKind::Protractor) return protractorTool_.previewLines();
    if (tool_ == ToolKind::Joint) return jointTool_.previewLines();
    if (tool_ == ToolKind::Board) return boardTool_.previewLines();
    if (tool_ == ToolKind::Eraser) return eraserTool_.previewLines();
    return kNone;
}

void Viewport::resetToolActions()
{
    const bool hadCameraMode = positioningCamera_ || lookingAround_ || turningCamera_ ||
                               orbitTool_ || orbitDrag_ || walking_ || walkingDrag_;
    emit measurementReset();
    rectangleMeasurementPreview_ = false;
    // A scale handle drag is part of a tool action; abandoning the action must
    // also drop the drag, or the next mouse move keeps feeding a dead handle.
    draggingScaleHandle_ = false;
    erasing_ = false;
    eraserStrokePath_.clear();
    axisLock_ = -1;
    hoverSnap_ = wb::SnapHit{};
    snapLabelTimer_.stop();
    snapLabelVisible_ = false;
    selectTool_.activate();
    moveTool_.activate();
    mateTool_.activate();
    rotateTool_.activate();
    scaleTool_.activate();
    tapeTool_.activate();
    dimensionEdit_.cancel();
    protractorTool_.activate();
    textTool_.activate();
    positioningCamera_ = false;
    lookingAround_ = false;
    turningCamera_ = false;
    orbitTool_ = false;
    orbitDrag_ = false;
    walking_ = false;
    walkingDrag_ = false;
    cameraPlacementRefused_ = false;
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
    // Cancelling a camera mode (undo, reload, a tool change) must also take its
    // hand or crosshair cursor away, or the drawing tool looks stuck in it.
    applyToolCursor();
    if (hadCameraMode) emit cameraModeChanged();
}

std::vector<int> Viewport::hoverFaces() const
{
    // Only the hovered face goes here: the selection is its own list, tinted
    // blue, and stays that way whichever tool is running.
    std::vector<int> faces;
    const auto add = [&faces](int face) {
        if (face >= 0 && std::find(faces.begin(), faces.end(), face) == faces.end())
            faces.push_back(face);
    };

    if (tool_ == ToolKind::Select) {
        for (int face : document_.mesh().smoothSurfaceFaces(selectTool_.hoveredFace())) add(face);
    }
    else if (tool_ == ToolKind::Move)
        add(moveTool_.hoveredFace());
    else if (tool_ == ToolKind::Mate) {
        for (int face : mateTool_.highlightFaces()) add(face);
    }
    else if (tool_ == ToolKind::Rotate)
        add(rotateTool_.hoveredFace());
    else if (tool_ == ToolKind::Scale)
        add(scaleTool_.hoveredFace());
    else if (tool_ == ToolKind::PushPull) {
        // A smooth wall is one surface here too: hovering any facet lights the
        // whole wall instead of a single facet of the curve.
        for (int face : document_.mesh().smoothSurfaceFaces(pushPullTool_.highlightFace()))
            add(face);
        add(pushPullTool_.targetFace());
    }
    else if (tool_ == ToolKind::Offset)
        add(offsetTool_.highlightFace());
    else if (tool_ == ToolKind::Eraser)
        add(eraserTool_.highlightFace());
    else if (tool_ == ToolKind::Paint)
        add(paintTool_.highlightFace());
    else if (tool_ == ToolKind::Joint)
        add(jointTool_.face());

    return faces;
}

std::vector<int> Viewport::dangerFaces() const
{
    if (tool_ != ToolKind::Eraser) return {};
    return eraserTool_.markedFaces();
}

std::vector<int> Viewport::dangerInstances() const
{
    if (tool_ != ToolKind::Eraser) return {};
    return eraserTool_.markedInstances();
}

std::vector<int> Viewport::hoveredInstances() const
{
    int id = -1;
    switch (tool_) {
        case ToolKind::Select:
            if (selectTool_.hoveredKind() == wb::SelectionKind::Instance)
                id = selectTool_.hoveredInstance();
            break;
        case ToolKind::Move:
            if (moveTool_.hoveredKind() == wb::SelectionKind::Instance)
                id = moveTool_.hoveredInstance();
            break;
        case ToolKind::Rotate:
            if (rotateTool_.hoveredKind() == wb::SelectionKind::Instance)
                id = rotateTool_.hoveredInstance();
            break;
        case ToolKind::Scale:
            if (scaleTool_.hoveredKind() == wb::SelectionKind::Instance)
                id = scaleTool_.hoveredInstance();
            break;
        case ToolKind::Eraser: id = eraserTool_.hoveredInstance(); break;
        default: break;
    }
    return id > 0 ? std::vector<int>{id} : std::vector<int>{};
}

void Viewport::updateHighlight()
{
    WB_PROFILE_SCOPE("Viewport::updateHighlight");
    // The selection carries its cue stipple; whatever the active tool hovers is
    // stippled over it. Both are just per-vertex marks, so a cue change rewrites
    // the mark buffer and nothing else: no retriangulation and no geometry
    // upload, which is what made hovering a large model expensive.
    const std::vector<int> selected = selectTool_.selection();
    const std::vector<int> hovered = hoverFaces();
    const std::vector<int> danger = dangerFaces();
    const std::vector<int> hoveredPlacements = hoveredInstances();
    const std::vector<int> dangerousPlacements = dangerInstances();
    if (selected == highlightedFaces_ && hovered == hoveredFaces_ && danger == dangerFaces_ &&
        hoveredPlacements == hoveredInstances_ && dangerousPlacements == dangerInstances_)
        return;
    highlightedFaces_ = selected;
    hoveredFaces_ = hovered;
    dangerFaces_ = danger;
    hoveredInstances_ = hoveredPlacements;
    dangerInstances_ = dangerousPlacements;
    if (!ready_) return;

    const bool borrowed = QOpenGLContext::currentContext() != context();
    if (borrowed) makeCurrent();
    meshRenderer_.setFaceMarks(this, highlightedFaces_, hoveredFaces_, dangerFaces_,
                               document_.selection().instances, hoveredInstances_,
                               dangerInstances_);
    if (borrowed) doneCurrent();
    update();
}

void Viewport::setTool(ToolKind tool)
{
    // Leaving the line tool after only its first click: that click marked a spot,
    // so it stays as a point instead of vanishing with the action.
    if (tool_ == ToolKind::Line) lineTool_.commitPendingPoint();
    // Switching tools closes a label box that is still open, keeping what was
    // typed: changing tools is not a cancel, and the box would otherwise sit
    // over the next tool's canvas.
    if (tool != ToolKind::Text && textEditor_ && !textEditor_->isHidden()) commitTextEditor();
    resetToolActions();
    tool_ = tool;
    // Move, Rotate and Scale work on the current selection; picking it up front
    // means the user can select, hit the tool key, and click a base point
    // without re-picking anything.
    if (tool_ == ToolKind::Move) {
        moveTool_.setSelection(selectTool_.selection(), selectTool_.edgeSelection(),
                               selectTool_.vertexSelection(), selectTool_.pointSelection(),
                               selectTool_.segmentSelection(),
                               selectTool_.instanceSelection());
    }
    else if (tool_ == ToolKind::Rotate)
        rotateTool_.setSelection(selectTool_.selection(), selectTool_.edgeSelection(),
                                 selectTool_.vertexSelection(), selectTool_.segmentSelection(),
                                 selectTool_.instanceSelection());
    else if (tool_ == ToolKind::Scale)
        scaleTool_.setSelection(selectTool_.selection(), selectTool_.edgeSelection(),
                                selectTool_.vertexSelection(), selectTool_.segmentSelection(),
                                selectTool_.instanceSelection());
    highlightedFaces_.clear();
    hoveredFaces_.clear();
    dangerFaces_.clear();
    hoveredInstances_.clear();
    dangerInstances_.clear();
    applyToolCursor();
    rebuildModel();
    updateOverlay();
    emitToolStatus();
    update();
}

wb::JointPreset Viewport::jointPreset() const { return jointTool_.preset(); }

double Viewport::jointWidth() const { return jointTool_.width(); }

double Viewport::jointDepth() const { return jointTool_.depth(); }

void Viewport::setJointPreset(wb::JointPreset preset)
{
    jointTool_.setPreset(preset);
    if (tool_ == ToolKind::Joint)
        refreshHoverAtCursor();
    else {
        updateOverlay();
        emitToolStatus();
        update();
    }
    emit jointSettingsChanged();
}

void Viewport::setJointDimensions(double width, double depth)
{
    if (std::abs(jointTool_.width() - width) <= 1e-9 &&
        std::abs(jointTool_.depth() - depth) <= 1e-9)
        return;
    if (!jointTool_.previewDimensions(width, depth)) return;
    if (tool_ == ToolKind::Joint)
        refreshHoverAtCursor();
    else {
        updateOverlay();
        emitToolStatus();
        update();
    }
    emit jointSettingsChanged();
}

wb::JointFamily Viewport::jointFamily() const { return jointTool_.family(); }

int Viewport::jointPatternCount() const
{
    return jointTool_.mateMode() ? jointTool_.primaryPatternCount()
                                 : jointTool_.patternCount();
}
double Viewport::jointTailWidth() const
{
    return jointTool_.mateMode() ? jointTool_.primaryPatternTailWidth()
                                 : jointTool_.tailWidth();
}
double Viewport::jointPinWidth() const
{
    return jointTool_.mateMode() ? jointTool_.primaryPatternPinWidth()
                                 : jointTool_.pinWidth();
}
double Viewport::jointAngleDegrees() const
{
    return jointTool_.mateMode() ? jointTool_.primaryPatternAngleDegrees()
                                 : jointTool_.angleDegrees();
}
bool Viewport::jointFitEvenly() const
{
    return jointTool_.mateMode() ? jointTool_.primaryPatternFitEvenly()
                                 : jointTool_.fitEvenly();
}
bool Viewport::jointMateMode() const { return jointTool_.mateMode(); }
bool Viewport::jointMateAvailable() const { return jointTool_.mateAvailable(); }

void Viewport::setJointFamily(wb::JointFamily family)
{
    if (jointTool_.family() == family) return;
    jointTool_.setFamily(family);
    if (tool_ == ToolKind::Joint)
        refreshHoverAtCursor();
    else {
        updateOverlay();
        emitToolStatus();
        update();
    }
    emit jointSettingsChanged();
}

void Viewport::setJointPatternSettings(int count, double tailWidth, double pinWidth,
                                       double angleDegrees, double depth, bool fitEvenly)
{
    if (!jointTool_.previewPattern(count, tailWidth, pinWidth, angleDegrees, depth, fitEvenly))
        return;
    if (tool_ == ToolKind::Joint)
        refreshHoverAtCursor();
    else {
        updateOverlay();
        emitToolStatus();
        update();
    }
    emit jointSettingsChanged();
}

void Viewport::setJointMateMode(bool on)
{
    jointTool_.setMateMode(on);
    if (tool_ == ToolKind::Joint)
        refreshHoverAtCursor();
    else {
        updateOverlay();
        emitToolStatus();
        update();
    }
    emit jointSettingsChanged();
}

wb::RouterBit Viewport::routerBit() const { return routerTool_.bit(); }

void Viewport::setRouterBitKind(wb::RouterBitKind kind)
{
    routerTool_.setBitKind(kind);
    if (tool_ == ToolKind::Router)
        refreshHoverAtCursor();
    else {
        updateOverlay();
        emitToolStatus();
        update();
    }
    emit routerSettingsChanged();
}

void Viewport::setRouterBitBearing(bool bearing)
{
    routerTool_.setBearing(bearing);
    if (tool_ == ToolKind::Router)
        refreshHoverAtCursor();
    else {
        updateOverlay();
        emitToolStatus();
        update();
    }
    emit routerSettingsChanged();
}

void Viewport::setRouterBitDimensions(double size, double depth, double angleDegrees)
{
    if (!routerTool_.previewDimensions(size, depth, angleDegrees)) return;
    if (tool_ == ToolKind::Router)
        refreshHoverAtCursor();
    else {
        updateOverlay();
        emitToolStatus();
        update();
    }
    emit routerSettingsChanged();
}

void Viewport::setRouterBitInset(double inset)
{
    routerTool_.setInset(inset);
    if (tool_ == ToolKind::Router)
        refreshHoverAtCursor();
    else {
        updateOverlay();
        emitToolStatus();
        update();
    }
    emit routerSettingsChanged();
}

void Viewport::setBoardPreset(wb::BoardPreset preset)
{
    boardTool_.setPreset(preset);
    if (tool_ == ToolKind::Board)
        refreshHoverAtCursor();
    else {
        updateOverlay();
        emitToolStatus();
        update();
    }
    emit boardSettingsChanged();
}

void Viewport::setBoardLength(double length)
{
    if (std::abs(boardTool_.length() - length) <= 1e-9) return;
    if (!boardTool_.previewLength(length)) return;
    if (tool_ == ToolKind::Board)
        refreshHoverAtCursor();
    else {
        updateOverlay();
        emitToolStatus();
        update();
    }
    emit boardSettingsChanged();
}

void Viewport::setUnit(wb::Unit unit)
{
    if (unit == unit_) return;

    unit_ = unit;
    emitToolStatus();
    emit viewChanged();
    update();
}

void Viewport::setXray(bool on)
{
    if (on == xray_) return;

    xray_ = on;
    meshRenderer_.setXray(on);
    update();
}

void Viewport::setSectionPlane(int axis, double position)
{
    if (axis < 0) axis = -1;
    if (axis > 2) axis = 2;

    const bool same = axis == sectionAxis_ && position == sectionPosition_;
    sectionAxis_ = axis;
    sectionPosition_ = position;
    if (!same) update();
}

void Viewport::setAxisLock(int axis)
{
    const int next = axis >= 0 && axis < 3 ? axis : -1;
    if (next == axisLock_) return;

    axisLock_ = next;
    // The stored snap belongs to the old constraint, so re-infer at the cursor
    // instead of waiting for the next mouse move.
    refreshHoverAtCursor();
    emitToolStatus();
    update();
}

QString Viewport::editingComponentName() const
{
    if (editComponent_ < 0) return QString();
    return QString::fromStdString(document_.componentName(editComponent_));
}

void Viewport::beginComponentEdit(int componentId)
{
    const std::vector<int> faces = document_.componentFaces(componentId);
    if (faces.empty()) return;

    // Opening a component is a view of its own: the selection drops back to the
    // pointer tool and is limited to the component's faces, and the camera
    // frames what is being edited.
    if (tool_ != ToolKind::None) setTool(ToolKind::Select);
    resetToolActions();
    editComponent_ = componentId;
    // Geometry drawn from here on joins the component: leaving the edit must
    // leave it whole.
    document_.setActiveComponent(componentId);
    selectTool_.setFaceScope(faces);
    if (hideRest_) rebuildModel();

    wb::Vec3 min(0.0);
    wb::Vec3 max(0.0);
    bool first = true;
    const wb::Mesh& mesh = document_.mesh();
    for (int face : faces) {
        for (int vertex : mesh.faceLoop(face)) {
            if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
            const wb::Vec3& position = mesh.vertices()[vertex].position;
            if (first) {
                min = position;
                max = position;
                first = false;
            } else {
                min = glm::min(min, position);
                max = glm::max(max, position);
            }
        }
    }
    if (!first)
        camera_.focus(0.5 * (min + max), std::max(0.5 * glm::length(max - min), 1e-3));

    refreshHoverAtCursor();
    updateHighlight();
    updateOverlay();
    emitToolStatus();
    emit viewChanged();
    update();
}

void Viewport::endComponentEdit()
{
    if (editComponent_ < 0) return;

    editComponent_ = -1;
    document_.setActiveComponent(-1);
    resetToolActions();
    selectTool_.setFaceScope({});
    if (hideRest_) rebuildModel();
    refreshHoverAtCursor();
    updateHighlight();
    updateOverlay();
    emitToolStatus();
    emit viewChanged();
    update();
}

bool Viewport::selectTargetOutsideComponent(const QPointF& position) const
{
    if (editComponent_ < 0) return false;
    // With the rest of the model hidden, a click cannot land on something the
    // user cannot see: the edit stays open and Escape (or Finish) leaves it.
    if (hideRest_) return false;

    const std::vector<int> scope = document_.componentFaces(editComponent_);
    const auto inScope = [&scope](int face) {
        return std::find(scope.begin(), scope.end(), face) != scope.end();
    };

    const wb::InferQuery query = inferQueryAt(position);
    const wb::Mesh& mesh = document_.mesh();
    const int face = wb::pickFace(mesh, camera_, query.screen);
    // A linked placement is an object outside the component being edited, so
    // clicking it leaves the edit instead of passing through it.
    if (wb::pickLinkedInstanceAt(document_, mesh, camera_, query.screen, face) >= 0)
        return true;
    if (face >= 0) return !inScope(face);

    // Thin targets are taken only when they are visible. Without this, a corner
    // of another object that projects within the pick budget but sits behind the
    // component ended the edit on a click that visibly landed on the component.
    const auto hidden = [&](const wb::Vec3& point) {
        return !query.seeThrough && wb::hiddenBehindFaces(mesh, camera_, point);
    };

    // A line or a dot drawn on its own belongs to the model, never to a
    // component, so one under the pointer is something to select outside the
    // edit — the same order the select tool picks in.
    const std::vector<wb::Segment>& loose = document_.looseEdges();
    const int segment = wb::pickSegment(loose, camera_, query.screen, query.tolerancePixels);
    if (segment >= 0 && segment < static_cast<int>(loose.size()) &&
        !hidden(wb::closestPointOnSegment(loose[segment], camera_, query.screen)))
        return true;

    for (const auto& point : document_.points()) {
        glm::dvec2 projected(0.0, 0.0);
        if (!camera_.project(point.position, projected)) continue;
        if (glm::distance(projected, query.screen) > query.tolerancePixels) continue;
        if (!hidden(point.position)) return true;
    }

    // A corner of another object at the silhouette has no face under the pixel,
    // but it is still outside the component being edited.
    const int vertex = wb::pickVertex(mesh, camera_, query.screen, query.tolerancePixels);
    if (vertex >= 0 && vertex < mesh.vertexCount() &&
        !hidden(mesh.vertices()[vertex].position)) {
        bool belongs = false;
        for (const wb::HalfEdge& edge : mesh.halfEdges())
            if (edge.origin == vertex && inScope(edge.face)) belongs = true;
        if (!belongs) return true;
    }

    const int edge = wb::pickEdge(mesh, camera_, query.screen, query.tolerancePixels);
    if (edge >= 0 && edge < mesh.halfEdgeCount()) {
        const wb::HalfEdge& picked = mesh.halfEdges()[edge];
        bool belongs = inScope(picked.face);
        if (!belongs && picked.twin >= 0 && picked.twin < mesh.halfEdgeCount())
            belongs = inScope(mesh.halfEdges()[picked.twin].face);
        if (!belongs && !hidden(wb::closestPointOnHalfEdge(mesh, camera_, edge, query.screen)))
            return true;
    }

    return false;
}

bool Viewport::toolHasPendingAction() const
{
    if (positioningCamera_ || lookingAround_ || turningCamera_ || orbitTool_ || orbitDrag_ ||
        walking_ || walkingDrag_)
        return true;
    switch (tool_) {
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

bool Viewport::toolTakesAxisLock() const
{
    switch (tool_) {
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

void Viewport::setReferenceLines(bool on)
{
    if (on == referenceLines_) return;

    referenceLines_ = on;
    updateOverlay();
    update();
}

void Viewport::setCursorDot(bool on)
{
    if (on == cursorDot_) return;

    cursorDot_ = on;
    applyToolCursor();
}

bool Viewport::event(QEvent* event)
{
    // The drawing cursor is a bitmap built for a device pixel ratio. A window
    // that moves to another screen, or a screen whose scale changes, needs it
    // drawn again at the new ratio — otherwise the crosshair is either soft or
    // the wrong size until the tool changes.
    const bool screenChanged = event->type() == QEvent::ScreenChangeInternal;
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    const bool ratioChanged = event->type() == QEvent::DevicePixelRatioChange;
#else
    const bool ratioChanged = false;
#endif
    if (screenChanged || ratioChanged) applyToolCursor();
    return QOpenGLWidget::event(event);
}

void Viewport::applyToolCursor()
{
    if (positioningCamera_) {
        setCursor(makeCrosshairCursor(devicePixelRatioF(), cursorDot_, CursorBadge::None));
        return;
    }
    if (turningCamera_ || orbitDrag_ || walkingDrag_) {
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    if (lookingAround_ || orbitTool_ || walking_) {
        setCursor(Qt::OpenHandCursor);
        return;
    }

    const bool arrow = tool_ == ToolKind::None || tool_ == ToolKind::Select;
    if (arrow) {
        setCursor(QCursor(Qt::ArrowCursor));
        return;
    }

    CursorBadge badge = CursorBadge::None;
    if (tool_ == ToolKind::Eraser)
        badge = CursorBadge::Eraser;
    else if (tool_ == ToolKind::PushPull)
        badge = CursorBadge::PushPull;

    setCursor(makeCrosshairCursor(devicePixelRatioF(), cursorDot_, badge));
}

void Viewport::beginPositionCamera()
{
    resetToolActions();
    positioningCamera_ = true;
    lookingAround_ = false;
    turningCamera_ = false;
    orbitTool_ = false;
    orbitDrag_ = false;
    cameraPlacementRefused_ = false;
    hoverSnap_ = wb::SnapHit{};
    setFocus();
    applyToolCursor();
    updateOverlay();
    emitToolStatus();
    emit cameraModeChanged();
    update();
}

void Viewport::beginLookAround()
{
    resetToolActions();
    positioningCamera_ = false;
    lookingAround_ = true;
    turningCamera_ = false;
    orbitTool_ = false;
    orbitDrag_ = false;
    cameraPlacementRefused_ = false;
    hoverSnap_ = wb::SnapHit{};
    setFocus();
    applyToolCursor();
    updateOverlay();
    emitToolStatus();
    emit cameraModeChanged();
    update();
}

void Viewport::beginOrbit()
{
    resetToolActions();
    positioningCamera_ = false;
    lookingAround_ = false;
    turningCamera_ = false;
    orbitTool_ = true;
    orbitDrag_ = false;
    cameraPlacementRefused_ = false;
    hoverSnap_ = wb::SnapHit{};
    setFocus();
    applyToolCursor();
    updateOverlay();
    emitToolStatus();
    emit cameraModeChanged();
    update();
}

void Viewport::beginWalk()
{
    resetToolActions();
    positioningCamera_ = false;
    lookingAround_ = false;
    turningCamera_ = false;
    orbitTool_ = false;
    orbitDrag_ = false;
    walking_ = true;
    walkingDrag_ = false;
    cameraPlacementRefused_ = false;
    hoverSnap_ = wb::SnapHit{};

    // Keep the eye at the height it already has above whatever is under it, so
    // entering Walk does not drop the viewpoint to the floor. With nothing
    // below, the ground plane is the support.
    const glm::dvec3 eye = camera_.eye();
    wb::Vec3 support(0.0);
    const double supportZ = document_.mesh().supportBelow(eye, &support) ? support.z : 0.0;
    walkEyeHeight_ = std::max(kWalkMinimumEyeHeight, eye.z - supportZ);

    setFocus();
    applyToolCursor();
    updateOverlay();
    emitToolStatus();
    emit cameraModeChanged();
    update();
}

bool Viewport::walkBy(double dxPixels, double dyPixels, bool run, bool vertical,
                      bool noCollision)
{
    const glm::dvec3 eyeBefore = camera_.eye();
    const glm::dvec3 forwardBefore = glm::normalize(camera_.target() - camera_.eye());

    // Turn first, so the walk follows the direction the drag leaves the camera
    // facing rather than the one it had when the move began.
    if (dxPixels != 0.0) camera_.lookAround(dxPixels, 0.0);

    const double speed = kWalkMetresPerPixel * (run ? kWalkRunMultiplier : 1.0);
    if (vertical) {
        // Shift lifts or lowers the eye and remembers the new height, so the
        // next forward step keeps it instead of snapping back to the old one.
        const double newHeight = std::max(kWalkMinimumEyeHeight, walkEyeHeight_ - dyPixels * speed);
        wb::Vec3 support(0.0);
        const double supportZ =
            document_.mesh().supportBelow(camera_.eye(), &support) ? support.z : 0.0;
        const glm::dvec3 eye = camera_.eye();
        camera_.moveEyeTo(glm::dvec3(eye.x, eye.y, supportZ + newHeight));
        walkEyeHeight_ = newHeight;
    } else {
        // Orbit or zoom can move the eye while Walk is armed. Take the height
        // from where the eye is now rather than from the start of the mode, so
        // the next step does not snap back to an old viewpoint.
        wb::Vec3 startSupport(0.0);
        const double startSupportZ = document_.mesh().supportBelow(camera_.eye(), &startSupport)
                                         ? startSupport.z
                                         : 0.0;
        walkEyeHeight_ =
            std::max(kWalkMinimumEyeHeight, camera_.eye().z - startSupportZ);

        const double distance = -dyPixels * speed;
        if (std::abs(distance) > 1e-12) {
            glm::dvec3 forward = camera_.target() - camera_.eye();
            forward.z = 0.0;
            const double forwardLength = glm::length(forward);
            if (forwardLength > 1e-9) {
                forward /= forwardLength;
                // The body's width runs across the walk, in the horizontal
                // plane. A sweep along it catches a thin post that would slip
                // between two forward probes.
                const glm::dvec3 right(-forward.y, forward.x, 0.0);
                const int steps = std::max(
                    1, static_cast<int>(std::ceil(std::abs(distance) / kWalkSubstep)));
                const double step = distance / static_cast<double>(steps);
                glm::dvec3 eye = camera_.eye();

                for (int i = 0; i < steps; ++i) {
                    const glm::dvec3 candidate = eye + forward * step;
                    wb::Vec3 support(0.0);
                    const bool hasSupport = document_.mesh().supportBelow(candidate, &support);
                    const double supportZ = hasSupport ? support.z : 0.0;
                    const double currentSupport = eye.z - walkEyeHeight_;
                    const double destinationEyeZ = supportZ + walkEyeHeight_;

                    if (!noCollision) {
                        // A rise taller than a step is a wall or a table, not
                        // ground to climb.
                        if (supportZ > currentSupport + kWalkStepUp) break;

                        // The eye's own ray catches walls above the support;
                        // the low probe catches waist-high walls that the eye
                        // looks over.
                        if (document_.mesh().firstFaceAlongSegment(eye, candidate)) break;
                        // Measure from the higher of the two supports, so a step
                        // down does not start the low probe inside the floor
                        // being left.
                        const double bodyZ = std::max(currentSupport, supportZ) + kWalkBodyProbe;
                        if (bodyZ > supportZ + 0.02 && bodyZ < eye.z - 0.02) {
                            const wb::Vec3 lowFrom(eye.x, eye.y, bodyZ);
                            const wb::Vec3 lowTo(candidate.x, candidate.y, bodyZ);
                            if (document_.mesh().firstFaceAlongSegment(lowFrom, lowTo)) break;
                        }

                        // Sweep the body's width at both heights. This is what
                        // stops the walk at a thin post or the jamb of a door
                        // rather than only when the centre line meets it.
                        bool bodyBlocked = false;
                        for (const double z : {destinationEyeZ, bodyZ}) {
                            if (z <= supportZ + 0.02) continue;
                            const wb::Vec3 acrossFrom = wb::Vec3(
                                candidate.x - right.x * kWalkBodyRadius,
                                candidate.y - right.y * kWalkBodyRadius, z);
                            const wb::Vec3 acrossTo = wb::Vec3(
                                candidate.x + right.x * kWalkBodyRadius,
                                candidate.y + right.y * kWalkBodyRadius, z);
                            if (document_.mesh().firstFaceAlongSegment(acrossFrom, acrossTo)) {
                                bodyBlocked = true;
                                break;
                            }
                        }
                        if (bodyBlocked) break;

                        // A low beam over the path is not underfoot and not
                        // straight ahead, so only a probe above the eye finds
                        // it.
                        const wb::Vec3 headFrom(candidate.x, candidate.y,
                                                destinationEyeZ + 0.02);
                        const wb::Vec3 headTo(candidate.x, candidate.y,
                                              destinationEyeZ + kWalkHeadClearance);
                        if (document_.mesh().firstFaceAlongSegment(headFrom, headTo)) break;
                    }

                    eye = candidate;
                    eye.z = destinationEyeZ;
                }
                camera_.moveEyeTo(eye);
            }
        }
    }

    const glm::dvec3 forwardAfter = glm::normalize(camera_.target() - camera_.eye());
    return glm::length(camera_.eye() - eyeBefore) > 1e-12 ||
           glm::length(glm::cross(forwardBefore, forwardAfter)) > 1e-12;
}

void Viewport::cancelCameraTool()
{
    if (!positioningCamera_ && !lookingAround_ && !turningCamera_ && !orbitTool_ &&
        !orbitDrag_ && !walking_ && !walkingDrag_)
        return;
    positioningCamera_ = false;
    lookingAround_ = false;
    turningCamera_ = false;
    orbitTool_ = false;
    orbitDrag_ = false;
    walking_ = false;
    walkingDrag_ = false;
    cameraPlacementRefused_ = false;
    hoverSnap_ = wb::SnapHit{};
    applyToolCursor();
    updateOverlay();
    emitToolStatus();
    emit cameraModeChanged();
    update();
}

void Viewport::cancelTool()
{
    // A right click finishes the action the same way a tool change does, so a
    // lone line click still leaves its point.
    const bool pointLeft = tool_ == ToolKind::Line && lineTool_.commitPendingPoint();
    resetToolActions();
    if (pointLeft) rebuildModel();
    const bool hadSelection = !document_.selection().empty();
    selectTool_.clearSelection();
    if (hadSelection) emit selectionChanged();
    updateHighlight();
    updateOverlay();
    emitToolStatus();
    update();
}

void Viewport::selectFaces(const std::vector<int>& faces)
{
    const wb::Selection before = document_.selection();
    selectTool_.setSelection(faces);
    if (before.faces != document_.selection().faces || !before.edges.empty() ||
        !before.vertices.empty() || !before.points.empty() || !before.segments.empty() ||
        !before.instances.empty())
        emit selectionChanged();
    updateHighlight();
    updateOverlay();
    emitToolStatus();
    update();
}

void Viewport::selectInstances(const std::vector<int>& instances)
{
    const wb::Selection before = document_.selection();
    document_.selection().clear();
    for (int id : instances) {
        const wb::ComponentInstance* instance = document_.componentInstance(id);
        if (instance && !instance->baseOccurrence)
            document_.selection().instances.push_back(id);
    }
    const wb::Selection& after = document_.selection();
    if (before.faces != after.faces || before.edges != after.edges ||
        before.vertices != after.vertices || before.points != after.points ||
        before.segments != after.segments || before.texts != after.texts ||
        before.guides != after.guides || before.dimensions != after.dimensions ||
        before.instances != after.instances)
        emit selectionChanged();
    updateHighlight();
    updateOverlay();
    emitToolStatus();
    update();
}

void Viewport::selectFacesAndInstances(const std::vector<int>& faces,
                                       const std::vector<int>& instances)
{
    const wb::Selection before = document_.selection();
    selectTool_.setSelection(faces);
    for (int id : instances) {
        const wb::ComponentInstance* instance = document_.componentInstance(id);
        if (instance && !instance->baseOccurrence)
            document_.selection().instances.push_back(id);
    }
    const wb::Selection& after = document_.selection();
    if (before.faces != after.faces || before.edges != after.edges ||
        before.vertices != after.vertices || before.points != after.points ||
        before.segments != after.segments || before.texts != after.texts ||
        before.guides != after.guides || before.dimensions != after.dimensions ||
        before.instances != after.instances)
        emit selectionChanged();
    updateHighlight();
    updateOverlay();
    emitToolStatus();
    update();
}

bool Viewport::undo()
{
    // A Move click that holds a piece is an uncommitted drag, not a history
    // step. Abandon it before undo so the drag snapshot and the history step
    // are never applied to the mesh at the same time.
    const bool hadMoveDrag = moveTool_.hasBase() || document_.moveInProgress();
    if (hadMoveDrag) resetToolActions();
    if (!document_.undo()) {
        if (hadMoveDrag) {
            highlightedFaces_.clear();
            hoveredFaces_.clear();
            dangerFaces_.clear();
            hoveredInstances_.clear();
            rebuildModel();
            updateOverlay();
            emitToolStatus();
            update();
        }
        return false;
    }

    resetToolActions();
    // A remembered primary pattern cannot be trusted after history moves: the
    // cut it described may be gone, so mate mode waits for a fresh cut.
    jointTool_.forgetPrimaryCut();
    emit jointSettingsChanged();
    // The undo snapshot restored the selection along with the mesh it referred
    // to, so the indices are valid again; keep it instead of clearing.
    highlightedFaces_.clear();
    hoveredFaces_.clear();
    dangerFaces_.clear();
    hoveredInstances_.clear();

    rebuildModel();
    updateOverlay();
    emitToolStatus();
    return true;
}

bool Viewport::deleteSelection()
{
    resetToolActions();
    if (!document_.deleteSelection()) return false;

    highlightedFaces_.clear();
    hoveredFaces_.clear();
    dangerFaces_.clear();
    hoveredInstances_.clear();
    rebuildModel();
    updateOverlay();
    emitToolStatus();
    update();
    return true;
}

bool Viewport::copySelection()
{
    return document_.copySelectionToClipboard() > 0;
}

bool Viewport::pasteClipboard()
{
    wb::Vec3 low(0.0), high(0.0);
    if (!document_.clipboardBounds(low, high)) return false;

    // A paste goes under the cursor when the cursor is over the ground; the
    // copy keeps its height and its orientation, and only slides in plan. When
    // there is no cursor to use, or the cursor is exactly where the copy came
    // from, it goes one width beside the original so it is seen at all.
    glm::dvec3 delta(0.0);
    if (hasCursor_) {
        const glm::dvec2 viewport = camera_.viewportSize();
        const double sx = viewport.x / std::max(1.0, static_cast<double>(width()));
        const double sy = viewport.y / std::max(1.0, static_cast<double>(height()));
        const Ray ray = camera_.rayThrough(
            glm::dvec2(cursorPosition_.x() * sx, cursorPosition_.y() * sy));
        if (std::abs(ray.dir.z) > 1e-9) {
            const double t = -ray.origin.z / ray.dir.z;
            if (t > 0.0) {
                const glm::dvec3 ground = ray.origin + ray.dir * t;
                const glm::dvec3 centre = (low + high) * 0.5;
                delta = glm::dvec3(ground.x - centre.x, ground.y - centre.y, 0.0);
            }
        }
    }

    const double width = std::max(high.x - low.x, 0.05);
    if (glm::length(delta) <= 1e-9 || !document_.pasteClipboard(delta)) {
        if (!document_.pasteClipboard(glm::dvec3(width * 1.1, 0.0, 0.0))) return false;
    }

    resetToolActions();
    highlightedFaces_.clear();
    hoveredFaces_.clear();
    dangerFaces_.clear();
    rebuildModel();
    updateOverlay();
    emit selectionChanged();
    emitToolStatus();
    update();
    return true;
}

bool Viewport::redo()
{
    const bool hadMoveDrag = moveTool_.hasBase() || document_.moveInProgress();
    if (hadMoveDrag) resetToolActions();
    if (!document_.redo()) {
        if (hadMoveDrag) {
            highlightedFaces_.clear();
            hoveredFaces_.clear();
            dangerFaces_.clear();
            rebuildModel();
            updateOverlay();
            emitToolStatus();
            update();
        }
        return false;
    }

    resetToolActions();
    jointTool_.forgetPrimaryCut();
    emit jointSettingsChanged();
    highlightedFaces_.clear();
    hoveredFaces_.clear();
    dangerFaces_.clear();

    rebuildModel();
    updateOverlay();
    emitToolStatus();
    return true;
}

wb::InferQuery Viewport::inferQueryAt(const QPointF& position) const
{
    wb::InferQuery query;
    query.mesh = &document_.mesh();
    query.segments = &document_.looseEdges();
    query.guides = &document_.guides();
    query.points = &document_.points();
    query.camera = &camera_;

    // Mouse events are in logical pixels; the camera works in its own pixel
    // space, which is the same on a 1x display and possibly not on HiDPI.
    const glm::dvec2 viewport = camera_.viewportSize();
    const double sx = viewport.x / std::max(1.0, static_cast<double>(width()));
    const double sy = viewport.y / std::max(1.0, static_cast<double>(height()));
    query.screen = {position.x() * sx, position.y() * sy};
    query.lockedAxis = axisLock_;
    // X-ray drawing shows the wireframe through the surfaces, so picks follow
    // what is drawn. With it off, a face hides the geometry behind it.
    query.seeThrough = xray_;
    return query;
}

void Viewport::hoverTool(const QPointF& position, bool cameraGesture)
{
    if (tool_ == ToolKind::None) return;

    // The cache survives between moves and validates itself against the camera
    // revision and the face screen position, so a hover no longer reprojects
    // the whole mesh on every mouse move.
    wb::InferQuery query = inferQueryAt(position);
    query.cache = &pickCache_;
    query.cameraGesture = cameraGesture;
    if (tool_ == ToolKind::Select) {
        // Selection shows the marker for what it would pick; an axis guide
        // would advertise a snap the tool cannot use.
        wb::InferQuery local = query;
        local.allowAxis = false;
        hoverSnap_ = wb::infer(local);
        // The drawn dimension lights up under the pointer, so an annotation
        // reads as a pickable target the way a face or a guide does.
        hoveredDimension_ = dimensionAt(position);
    } else {
        hoveredDimension_ = -1;
    }
    switch (tool_) {
        case ToolKind::Select: selectTool_.hover(query); break;
        case ToolKind::Move: moveTool_.hover(query); break;
        case ToolKind::Mate: mateTool_.hover(query); break;
        case ToolKind::Rotate: rotateTool_.hover(query); break;
        case ToolKind::Scale:
            scaleTool_.setGridStep(Grid::spacingFor(camera_.viewHeight()));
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

    // A tool can move the model while hovering, so the buffers may be stale.
    if (renderedRevision_ != document_.revision()) rebuildModel();

    scheduleSnapLabel();

    updateHighlight();
    updateOverlay();
    emitToolStatus();
    update();
}

void Viewport::refreshHoverAtCursor(bool cameraGesture)
{
    if (hasCursor_ && tool_ != ToolKind::None)
        hoverTool(cursorPosition_, cameraGesture);
    else
        updateOverlay();
}

void Viewport::scheduleSnapLabel()
{
    snapLabelTimer_.stop();
    snapLabelVisible_ = false;

    const wb::SnapHit& snap = activeSnap();
    if (snap.valid && (snap.kind == wb::SnapKind::Endpoint ||
                       snap.kind == wb::SnapKind::Point ||
                       snap.kind == wb::SnapKind::Midpoint ||
                       snap.kind == wb::SnapKind::OnEdge ||
                       snap.kind == wb::SnapKind::Intersection ||
                       snap.kind == wb::SnapKind::Parallel ||
                       snap.kind == wb::SnapKind::Perpendicular))
        snapLabelTimer_.start();
}

void Viewport::applyBoxSelect(const QPointF& to)
{
    const wb::InferQuery query = inferQueryAt(boxStart_);
    const wb::InferQuery end = inferQueryAt(to);

    if (selectTool_.boxSelect(query, end.screen, boxAdditive_)) emit selectionChanged();
    updateHighlight();
    emitToolStatus();
}

wb::Vec3 Viewport::viewPlanePoint(const QPointF& position) const
{
    const wb::InferQuery query = inferQueryAt(position);
    const Ray ray = camera_.rayThrough(query.screen);
    const glm::dvec3 normal = glm::normalize(camera_.target() - camera_.eye());
    const double denominator = glm::dot(ray.dir, normal);
    if (std::abs(denominator) < 1e-9) return camera_.target();

    const double t = glm::dot(camera_.target() - ray.origin, normal) / denominator;
    return ray.origin + ray.dir * t;
}

bool Viewport::zoomAnchorAt(const QPointF& position, glm::dvec3& anchor) const
{
    const wb::InferQuery query = inferQueryAt(position);
    const Ray ray = camera_.rayThrough(query.screen);

    // Zoom pivots on the visible face under the cursor, so the face grows in
    // place and the camera cannot dolly past it into the object.
    const int face = wb::pickFace(document_.mesh(), camera_, query.screen);
    if (face >= 0) {
        const std::vector<int> loop = document_.mesh().faceLoop(face);
        if (!loop.empty()) {
            const wb::Vec3 normal = document_.mesh().faceNormal(face);
            const wb::Vec3 origin = document_.mesh().vertices()[loop.front()].position;
            const double denominator = glm::dot(ray.dir, normal);
            if (std::abs(denominator) > 1e-12) {
                const double t = glm::dot(origin - ray.origin, normal) / denominator;
                if (t > 0.0) {
                    anchor = ray.origin + ray.dir * t;
                    return true;
                }
            }
        }
    }

    // A cursor on a face corner is also a valid zoom anchor. Face containment
    // is boundary-inclusive, but loose edges and a point on a vertex can still
    // have no face to return. Keeping that geometry point as the anchor avoids
    // falling through to the ground plane and carrying the camera through the
    // object during a close-up wheel roll.
    const wb::SnapHit& snap = activeSnap();
    if (snap.valid && snap.kind != wb::SnapKind::None && snap.kind != wb::SnapKind::Axis) {
        anchor = snap.point;
        return true;
    }

    const int vertex = wb::pickVertex(document_.mesh(), camera_, query.screen, 14.0);
    if (vertex >= 0) {
        anchor = document_.mesh().vertices()[vertex].position;
        return true;
    }

    // Empty space: pivot on the ground so zooming over the canvas still follows
    // the cursor rather than the view centre.
    if (std::abs(ray.dir.z) > 1e-12) {
        const double t = -ray.origin.z / ray.dir.z;
        if (t > 0.0) {
            anchor = ray.origin + ray.dir * t;
            return true;
        }
    }

    return false;
}

void Viewport::updateOverlay()
{
    WB_PROFILE_SCOPE("Viewport::updateOverlay");
    if (!ready_) return;

    std::vector<float> overlay;
    std::vector<float> overlayFill;

    const glm::vec3 selectedColor(0.18f, 0.34f, 0.78f);
    const glm::vec3 hoveredColor(0.02f, 0.62f, 0.72f);
    const auto appendVertex = [this, &overlay](const wb::Vec3& point,
                                               const glm::vec3& color) {
        const double vertexSize = kVertexMarkerPixels * camera_.worldPerPixelAt(point);
        appendLine(overlay, renderReference_, point - wb::Vec3(vertexSize, 0.0, 0.0),
                   point + wb::Vec3(vertexSize, 0.0, 0.0), color);
        appendLine(overlay, renderReference_, point - wb::Vec3(0.0, vertexSize, 0.0),
                   point + wb::Vec3(0.0, vertexSize, 0.0), color);
        appendLine(overlay, renderReference_, point - wb::Vec3(0.0, 0.0, vertexSize),
                   point + wb::Vec3(0.0, 0.0, vertexSize), color);
    };
    const auto appendEdge = [this, &overlay](const wb::Mesh& mesh, int halfEdge,
                                             const glm::vec3& color) {
        if (halfEdge < 0 || halfEdge >= mesh.halfEdgeCount()) return;
        const wb::HalfEdge& edge = mesh.halfEdges()[halfEdge];
        if (edge.origin < 0 || edge.next < 0) return;
        const int destination = mesh.halfEdges()[edge.next].origin;
        if (destination < 0) return;
        appendLine(overlay, renderReference_, mesh.vertices()[edge.origin].position,
                   mesh.vertices()[destination].position, color);
    };
    // A hovered edge of a curve lights up the whole curve, matching what a
    // click selects.
    const auto appendEdgeRun = [this, &appendEdge](const wb::Mesh& mesh, int halfEdge,
                                                   const glm::vec3& color) {
        WB_PROFILE_SCOPE("overlay::edgeRun");
        for (int edge : wb::curveEdgeRun(mesh, halfEdge)) appendEdge(mesh, edge, color);
    };
    const auto appendSegment = [this, &overlay](int index, const glm::vec3& color) {
        if (index < 0 || index >= static_cast<int>(document_.looseEdges().size())) return;
        const wb::Segment& segment = document_.looseEdges()[index];
        appendLine(overlay, renderReference_, segment.a, segment.b, color);
    };
    const auto appendPointMarker = [this, &overlay, &overlayFill](const wb::Vec3& point,
                                                                  double size,
                                                                  const wb::Vec3& normal,
                                                                  const glm::vec3& color) {
        // A shared builder: the render check draws the same marker, so its
        // ring and colour are verified against the pixels it produces.
        const double ring = size + kMarkerRingPixels * camera_.worldPerPixelAt(point);
        wb::overlay::appendPointMarker(overlay, overlayFill, renderReference_, point, size, ring,
                                       normal, color, kMarkerRingColor);
    };
    // Dashes are generated in world space at a constant screen size, so a dotted
    // reference line stays dotted at every zoom level. The builder is shared
    // with the render check, which samples the pixels it produces.
    const auto appendDashedLine = [this, &overlay](const wb::Vec3& from, const wb::Vec3& to,
                                                   const glm::vec3& color, double stride = 1.8) {
        const wb::Vec3 middle = 0.5 * (from + to);
        wb::overlay::appendDashedLine(overlay, renderReference_, from, to,
                                      camera_.worldPerPixelAt(middle), color, 1.0f, stride);
    };

    // A protractor's angle guide is reference, so it is drawn dashed at a
    // constant screen size rather than as a drawn edge. It keeps the guide's
    // usual infinite reach, and snapping along it (On Guide) is unchanged, so
    // the next line or rectangle can be drawn against it.
    const glm::vec3 angleGuideColor = canvasTheme_.angleGuide;
    for (const wb::Segment& guide : document_.guides()) {
        if (!guide.dotted) continue;
        const wb::Vec3 span = guide.b - guide.a;
        const double length = glm::length(span);
        if (length <= wb::kGeometryEpsilon) continue;
        const wb::Vec3 unit = span / length;
        const double reach = std::max(camera_.viewHeight() * 50.0, 1.0);
        appendDashedLine(guide.a - unit * reach, guide.b + unit * reach, angleGuideColor);
    }

    const wb::SelectTool& selection = selectTool_;
    for (int edge : selection.edgeSelection()) appendEdge(document_.mesh(), edge, selectedColor);
    for (int segment : selection.segmentSelection()) appendSegment(segment, selectedColor);
    for (int vertex : selection.vertexSelection()) {
        if (vertex >= 0 && vertex < document_.mesh().vertexCount())
            appendVertex(document_.mesh().vertices()[vertex].position, selectedColor);
    }

    // A point is not drawn at rest: a model can carry many of them and they would
    // speckle it. It appears in its own amber when the cursor reaches it, and
    // stays visible in the selection blue while it is selected.
    const glm::vec3 pointColor(0.76f, 0.43f, 0.06f);
    const wb::Vec3 pointNormal = glm::normalize(camera_.eye() - camera_.target());
    const auto appendModelPoint = [&](int index, const glm::vec3& color) {
        if (index < 0 || index >= static_cast<int>(document_.points().size())) return;
        const wb::Vec3& position = document_.points()[index].position;
        appendPointMarker(position, kPointMarkerPixels * camera_.worldPerPixelAt(position),
                          pointNormal, color);
    };
    for (int point : selection.pointSelection()) appendModelPoint(point, selectedColor);
    if (tool_ == ToolKind::Select)
        appendModelPoint(selectTool_.hoveredPoint(), pointColor);
    else if (tool_ == ToolKind::Move)
        appendModelPoint(moveTool_.hoveredPoint(), pointColor);
    else if (tool_ == ToolKind::Eraser) {
        const glm::vec3 eraseColor(0.90f, 0.16f, 0.16f);
        for (int point : eraserTool_.markedPoints()) appendModelPoint(point, eraseColor);
        appendModelPoint(eraserTool_.hoveredPoint(),
                         eraserTool_.stroking() ? eraseColor : pointColor);
    }

    if (tool_ == ToolKind::Move) {
        for (int edge : moveTool_.edges()) appendEdge(document_.mesh(), edge, selectedColor);
        for (int vertex : moveTool_.vertices()) {
            if (vertex >= 0 && vertex < document_.mesh().vertexCount())
                appendVertex(document_.mesh().vertices()[vertex].position, selectedColor);
        }
        if (!moveTool_.hasBase()) {
            appendEdgeRun(document_.mesh(), moveTool_.hoveredEdge(), hoveredColor);
            if (moveTool_.hoveredVertex() >= 0 &&
                moveTool_.hoveredVertex() < document_.mesh().vertexCount())
                appendVertex(document_.mesh().vertices()[moveTool_.hoveredVertex()].position,
                             hoveredColor);
        }
    } else if (tool_ == ToolKind::Rotate) {
        for (int edge : rotateTool_.edges()) appendEdge(document_.mesh(), edge, selectedColor);
        for (int vertex : rotateTool_.vertices()) {
            if (vertex >= 0 && vertex < document_.mesh().vertexCount())
                appendVertex(document_.mesh().vertices()[vertex].position, selectedColor);
        }
        if (!rotateTool_.hasPivot()) {
            appendEdgeRun(document_.mesh(), rotateTool_.hoveredEdge(), hoveredColor);
            if (rotateTool_.hoveredVertex() >= 0 &&
                rotateTool_.hoveredVertex() < document_.mesh().vertexCount())
                appendVertex(document_.mesh().vertices()[rotateTool_.hoveredVertex()].position,
                             hoveredColor);
        }
    } else if (tool_ == ToolKind::Scale) {
        for (int edge : scaleTool_.edges()) appendEdge(document_.mesh(), edge, selectedColor);
        for (int vertex : scaleTool_.vertices()) {
            if (vertex >= 0 && vertex < document_.mesh().vertexCount())
                appendVertex(document_.mesh().vertices()[vertex].position, selectedColor);
        }
        if (!scaleTool_.hasPivot()) {
            appendEdgeRun(document_.mesh(), scaleTool_.hoveredEdge(), hoveredColor);
            if (scaleTool_.hoveredVertex() >= 0 &&
                scaleTool_.hoveredVertex() < document_.mesh().vertexCount())
                appendVertex(document_.mesh().vertices()[scaleTool_.hoveredVertex()].position,
                             hoveredColor);
        }
    } else if (tool_ == ToolKind::Select) {
        appendEdgeRun(document_.mesh(), selection.hoveredEdge(), hoveredColor);
        appendSegment(selection.hoveredSegment(), hoveredColor);
        if (selection.hoveredVertex() >= 0 &&
            selection.hoveredVertex() < document_.mesh().vertexCount())
            appendVertex(document_.mesh().vertices()[selection.hoveredVertex()].position,
                         hoveredColor);
    }

    if (tool_ != ToolKind::None) {
        const wb::Vec3 viewNormal = glm::normalize(camera_.eye() - camera_.target());
        const glm::vec3 anchorPointColor(0.06f, 0.62f, 0.24f);
        const auto appendAnchor = [&](const wb::Vec3& point) {
            appendPointMarker(point, kAnchorMarkerPixels * camera_.worldPerPixelAt(point),
                              viewNormal, anchorPointColor);
        };
        if (tool_ == ToolKind::Line && lineTool_.hasAnchor()) appendAnchor(lineTool_.anchor());
        if (tool_ == ToolKind::Mate && mateTool_.hasSource())
            appendAnchor(mateTool_.sourcePoint());
        if (tool_ == ToolKind::Rectangle && rectangleTool_.hasCorner())
            appendAnchor(rectangleTool_.corner());
        if ((tool_ == ToolKind::Circle && circleTool_.hasCentre()) ||
            (tool_ == ToolKind::Polygon && polygonTool_.hasCentre())) {
            const wb::Vec3 centre = tool_ == ToolKind::Circle ? circleTool_.centre()
                                                               : polygonTool_.centre();
            appendAnchor(centre);
        }
        if (tool_ == ToolKind::Arc && arcTool_.hasStart()) appendAnchor(arcTool_.start());
        if (tool_ == ToolKind::Arc && arcTool_.hasEnd()) appendAnchor(arcTool_.end());
        if (tool_ == ToolKind::Arc && arcTool_.hasBulgeCursor()) {
            // The curve is drawn through three points and the third one is the
            // whole gesture, so it gets a handle of its own, with the chord it is
            // measured from drawn as a guide. Without them the preview is just a
            // line and there is nothing to aim at.
            const wb::Vec3 bulge = arcTool_.bulgeCursor();
            appendPointMarker(bulge, kAnchorMarkerPixels * camera_.worldPerPixelAt(bulge),
                              viewNormal, glm::vec3(0.86f, 0.47f, 0.10f));
            appendDashedLine(arcTool_.start(), arcTool_.end(), canvasTheme_.guide);
        }

        if (tool_ == ToolKind::Scale) {
            const std::vector<ScaleHandle> handles = buildScaleHandles();
            const int hoverIndex = !draggingScaleHandle_ && hasCursor_
                                       ? scaleHandleAt(cursorPosition_)
                                       : -1;
            for (int index = 0; index < static_cast<int>(handles.size()); ++index) {
                const ScaleHandle& handle = handles[static_cast<std::size_t>(index)];
                const glm::vec3 color = handle.axis == 0   ? glm::vec3(0.82f, 0.22f, 0.22f)
                                        : handle.axis == 1 ? glm::vec3(0.20f, 0.66f, 0.28f)
                                                           : glm::vec3(0.24f, 0.38f, 0.86f);
                const bool active = draggingScaleHandle_ &&
                                    handle.axis == scaleHandleAxis_ &&
                                    glm::distance(handle.position, scaleHandlePosition_) <=
                                        wb::kWeldTolerance;
                // The dashed stem to the small pivot marker shows which side
                // stays put while the handle moves, so the anchoring is visible
                // before the drag as well as during it.
                appendDashedLine(handle.position, handle.pivot, color);
                appendPointMarker(handle.pivot,
                                  kAnchorMarkerPixels * 0.75 *
                                      camera_.worldPerPixelAt(handle.pivot),
                                  viewNormal, color);
                const double scale = active ? 2.0 : (index == hoverIndex ? 1.8 : 1.4);
                if (active) {
                    const wb::Vec3 live =
                        scaleTool_.pivot() +
                        (handle.position - scaleTool_.pivot()) * scaleTool_.factors();
                    appendPointMarker(live,
                                      kAnchorMarkerPixels * 1.8 *
                                          camera_.worldPerPixelAt(live),
                                      viewNormal, color);
                }
                appendPointMarker(handle.position,
                                  kAnchorMarkerPixels * scale *
                                      camera_.worldPerPixelAt(handle.position),
                                  viewNormal, color);
            }
        }
        if ((tool_ == ToolKind::Rotate && rotateTool_.hasPivot()) ||
            (tool_ == ToolKind::Scale && scaleTool_.hasPivot())) {
            const wb::Vec3 pivot = tool_ == ToolKind::Rotate ? rotateTool_.pivot()
                                                              : scaleTool_.pivot();
            appendAnchor(pivot);
            // A short vertical staff makes a pivot off the ground readable.
            const double pointSize = kAnchorMarkerPixels * camera_.worldPerPixelAt(pivot);
            appendLine(overlay, renderReference_, pivot, pivot + viewNormal * (pointSize * 6.0), pointColor);
        }
        if (tool_ == ToolKind::TapeMeasure && tapeTool_.hasStart())
            appendAnchor(tapeTool_.start());
        if (tool_ == ToolKind::Protractor) {
            if (protractorTool_.hasPivot()) appendAnchor(protractorTool_.pivot());
            if (protractorTool_.hasBase()) appendAnchor(protractorTool_.basePoint());
        }
        if (tool_ == ToolKind::Text && textTool_.hasAnchor()) {
            appendAnchor(textTool_.anchor());
            // Between the two clicks the line follows the cursor as a dotted
            // guide, so the second click lands on a line already drawn; once it
            // has landed the line is fixed and the box opens over its end.
            const bool previewing = !textTool_.hasLine() && textTool_.snap().valid;
            const wb::Vec3 end =
                textTool_.hasLine() ? textTool_.lineEnd() : textTool_.snap().point;
            if ((textTool_.hasLine() || previewing) &&
                glm::distance(end, textTool_.anchor()) > wb::kWeldTolerance) {
                appendDashedLine(textTool_.anchor(), end, canvasTheme_.guide);
                appendPointMarker(end, kAnchorMarkerPixels * camera_.worldPerPixelAt(end),
                                  viewNormal, glm::vec3(0.86f, 0.47f, 0.10f));
            }
        }

        const wb::SnapHit& snap = activeSnap();
        const std::vector<wb::Vec3>& preview = activePreview();

        const bool isCreateTool = tool_ == ToolKind::Line || tool_ == ToolKind::Rectangle ||
                                  tool_ == ToolKind::Circle || tool_ == ToolKind::Polygon ||
                                  tool_ == ToolKind::Arc || tool_ == ToolKind::Board ||
                                  tool_ == ToolKind::Joint;
        // Creation previews use a distinct amber so the shape being drawn
        // stands out against existing dark-ink model edges; the eraser uses
        // crimson so marked edges and lines stand out from the model.
        glm::vec3 color = tool_ == ToolKind::Eraser
                              ? glm::vec3(0.90f, 0.16f, 0.16f)
                              : (isCreateTool ? wb::overlay::kPreviewAmber
                                              : canvasTheme_.ink);
        // A mate cut draws the complementary pins on the mating board, so its
        // preview switches from amber to an emerald accent that matches the
        // card's button and banner.
        if (tool_ == ToolKind::Joint && jointTool_.mateMode())
            color = wb::overlay::kJointMateColor;
        // Mate's ghost outline uses the board snap teal, the same colour a
        // moving board's landing box takes.
        if (tool_ == ToolKind::Mate) color = glm::vec3(0.06f, 0.55f, 0.58f);
        if (tool_ == ToolKind::Line && preview.size() >= 2) {
            // A line that follows a world axis takes that axis's colour, whether
            // it got there by inference or by the Shift lock.
            const int axis = wb::worldAxisOfDirection(preview[preview.size() - 1] -
                                                      preview[preview.size() - 2]);
            if (axis >= 0)
                color = axisColor(wb::Vec3(axis == 0 ? 1.0 : 0.0, axis == 1 ? 1.0 : 0.0,
                                           axis == 2 ? 1.0 : 0.0));
        } else if (snap.valid && snap.kind == wb::SnapKind::Axis) {
            color = axisColor(snap.axis);
        }

        for (std::size_t i = 0; i + 1 < preview.size(); i += 2)
            appendLine(overlay, renderReference_, preview[i], preview[i + 1], color);

        if (tool_ == ToolKind::Move && !moveTool_.boardSnapPreview().empty()) {
            const std::vector<wb::Vec3>& boardPreview = moveTool_.boardSnapPreview();
            const glm::vec3 boardColor(0.06f, 0.55f, 0.58f);
            for (std::size_t i = 0; i + 1 < boardPreview.size(); i += 2)
                appendDashedLine(boardPreview[i], boardPreview[i + 1], boardColor);
        }

        if (tool_ == ToolKind::Rectangle) {
            // A typed box shades its walls and top while the height is being
            // typed. Twelve lines alone read as three overlapping rectangles,
            // and a solid fill would hide the face the box is standing on, so
            // it goes over the model at a little under a third of an alpha.
            const std::vector<wb::Vec3>& facets = rectangleTool_.previewFaces();
            for (std::size_t i = 0; i + 2 < facets.size(); i += 3)
                wb::overlay::appendTriangle(overlayFill, renderReference_, facets[i],
                                            facets[i + 1], facets[i + 2], color, 0.30f);
        }

        if (tool_ == ToolKind::Joint) {
            // The joint's walls and floor sit inside the board. A translucent
            // dark wash makes the hidden cavity read as a volume on any finish,
            // and bright, closely dashed edges show its depth without reading
            // as geometry already cut. A mate cut uses the same emerald as its
            // mouth.
            const bool mate = jointTool_.mateMode();
            const glm::vec3 depthColor =
                mate ? wb::overlay::kJointMateDepthColor : wb::overlay::kJointDepthColor;
            const glm::vec3 fillColor =
                mate ? wb::overlay::kJointMateDepthFillColor : wb::overlay::kJointDepthFillColor;
            const std::vector<wb::Vec3>& depthFaces = jointTool_.depthPreviewFaces();
            for (std::size_t i = 0; i + 2 < depthFaces.size(); i += 3)
                wb::overlay::appendTriangle(overlayFill, renderReference_, depthFaces[i],
                                            depthFaces[i + 1], depthFaces[i + 2], fillColor,
                                            wb::overlay::kJointDepthFillAlpha);
            const std::vector<wb::Vec3>& depthPreview = jointTool_.depthPreviewLines();
            for (std::size_t i = 0; i + 1 < depthPreview.size(); i += 2)
                appendDashedLine(depthPreview[i], depthPreview[i + 1], depthColor,
                                 wb::overlay::kJointDashedStride);
        }

        // Dotted alignment lines through the anchor and the point under the
        // cursor: a midpoint's perpendicular runs through the opposite midpoint,
        // and two of them cross at the middle of the face. Optional, and always
        // a muted violet so they cannot be mistaken for axis inference.
        if (referenceLines_ && tool_ == ToolKind::Line) {
            const std::vector<wb::Vec3>& references = lineTool_.referenceLines();
            const glm::vec3 referenceColor(0.58f, 0.32f, 0.74f);
            for (std::size_t i = 0; i + 1 < references.size(); i += 2)
                appendDashedLine(references[i], references[i + 1], referenceColor);
        }

        if (snap.valid && snap.kind == wb::SnapKind::Axis) {
            // Show the axis itself as a dotted guide in its own colour, so the
            // constraint is visible instead of only being implied by the
            // status bar. The span is about a viewport either side.
            const double length = glm::length(snap.axis);
            if (length > 1e-9) {
                const wb::Vec3 axis = snap.axis / length;
                const double span = camera_.worldPerPixelAt(snap.point) * 800.0;
                appendDashedLine(snap.point - axis * span, snap.point + axis * span,
                                 axisColor(axis));
            }
        }

        if (snap.valid && snap.hasReference) {
            const int axis = wb::worldAxisOfDirection(snap.point - snap.referencePoint);
            const glm::vec3 refColor =
                axis >= 0 ? axisColor(wb::Vec3(axis == 0 ? 1.0 : 0.0, axis == 1 ? 1.0 : 0.0,
                                               axis == 2 ? 1.0 : 0.0))
                          : glm::vec3(0.58f, 0.32f, 0.74f);
            appendDashedLine(snap.referencePoint, snap.point, refColor);
        }

        if (snap.valid) {
            // Edge-related snaps use a filled camera-facing circle: green
            // endpoints, blue midpoints, and red points elsewhere along an
            // edge. The marker stays exactly on the represented point so the
            // cursor and the inference location remain aligned.
            const double size = kSnapMarkerPixels * camera_.worldPerPixelAt(snap.point);
            const glm::vec3 marker = snapColor(snap.kind, snap.axis);
            // Every inference now reads the same way: a ringed disc in the
            // snap's own colour. The colour identifies the snap, so the marker
            // does not also have to change shape — and a camera-facing disc
            // survives an orbit unchanged, where the three-axis cross used to
            // turn with the view and read like geometry.
            const wb::Vec3 normal = glm::normalize(camera_.eye() - camera_.target());
            appendPointMarker(snap.point, size, normal, marker);
        }
    }

    // The selection box lives on the view plane through the target, so it reads
    // as a screen-space rectangle in both projections.
    if (selecting_ && boxSelecting_) {
        const glm::vec3 ink = canvasTheme_.ink;
        const wb::Vec3 p00 = viewPlanePoint(QPointF(boxStart_.x(), boxStart_.y()));
        const wb::Vec3 p10 = viewPlanePoint(QPointF(boxCurrent_.x(), boxStart_.y()));
        const wb::Vec3 p11 = viewPlanePoint(QPointF(boxCurrent_.x(), boxCurrent_.y()));
        const wb::Vec3 p01 = viewPlanePoint(QPointF(boxStart_.x(), boxCurrent_.y()));
        appendLine(overlay, renderReference_, p00, p10, ink);
        appendLine(overlay, renderReference_, p10, p11, ink);
        appendLine(overlay, renderReference_, p11, p01, ink);
        appendLine(overlay, renderReference_, p01, p00, ink);
    }

    // With nothing to draw the two calls only reset their vertex counts; do
    // not borrow the context for an empty overlay, which happens on every
    // camera drag step in View mode.
    {
        WB_PROFILE_SCOPE("overlay::upload");
        const bool hasOverlay = !overlay.empty() || !overlayFill.empty();
        const bool borrowed = hasOverlay && QOpenGLContext::currentContext() != context();
        if (borrowed) makeCurrent();
        meshRenderer_.setOverlayFill(this, overlayFill);
        meshRenderer_.setOverlay(this, overlay);
        if (borrowed) doneCurrent();
    }
}

namespace {

/// The snap kinds in the interface's words. The kernel's `snapLabel` is Qt-free
/// and returns the English a log line wants; this is what the user reads, on the
/// cursor's label and in the status line.
QString snapName(wb::SnapKind kind)
{
    switch (kind) {
        case wb::SnapKind::Endpoint: return QCoreApplication::translate("Viewport", "Endpoint");
        case wb::SnapKind::Point: return QCoreApplication::translate("Viewport", "Point");
        case wb::SnapKind::Midpoint: return QCoreApplication::translate("Viewport", "Midpoint");
        case wb::SnapKind::OnEdge: return QCoreApplication::translate("Viewport", "On Edge");
        case wb::SnapKind::Intersection:
            return QCoreApplication::translate("Viewport", "Intersection");
        case wb::SnapKind::Parallel: return QCoreApplication::translate("Viewport", "Parallel");
        case wb::SnapKind::Perpendicular:
            return QCoreApplication::translate("Viewport", "Perpendicular");
        case wb::SnapKind::Axis: return QCoreApplication::translate("Viewport", "On Axis");
        case wb::SnapKind::OnFace: return QCoreApplication::translate("Viewport", "On Face");
        case wb::SnapKind::OnGuide: return QCoreApplication::translate("Viewport", "On Guide");
        case wb::SnapKind::None: break;
    }
    return QCoreApplication::translate("Viewport", "Ground Plane");
}

QString boardSnapName(wb::BoardSnapKind kind)
{
    return QCoreApplication::translate("Viewport", wb::boardSnapLabel(kind));
}

/// A prompt from a tool, translated. The tools are Qt-free, so the sentence
/// arrives in English with its arguments already formatted: the placeholders are
/// filled in the order the sentence lists them, which lets a language put them
/// wherever its own grammar wants them.
QString promptText(const wb::Prompt& prompt)
{
    QString text = QCoreApplication::translate("Viewport", prompt.text, nullptr, prompt.count);
    if (prompt.name) text = text.arg(QCoreApplication::translate("Viewport", prompt.name));
    if (!prompt.first.empty()) text = text.arg(QString::fromStdString(prompt.first));
    if (!prompt.second.empty()) text = text.arg(QString::fromStdString(prompt.second));
    if (prompt.suffix) text += QCoreApplication::translate("Viewport", prompt.suffix);
    return text;
}

}  // namespace

void Viewport::emitToolStatus()
{
    const auto emitHint = [this](const QString& hint) {
        if (hint == lastMeasurementHint_) return;
        lastMeasurementHint_ = hint;
        emit measurementHintChanged(hint);
    };
    if (tool_ == ToolKind::Rectangle && rectangleTool_.hasCorner()) {
        emitHint(QStringLiteral("%1 × %2")
                     .arg(QString::fromStdString(wb::formatLength(rectangleTool_.width(), unit_)),
                          QString::fromStdString(wb::formatLength(rectangleTool_.depth(), unit_))));
    } else if (tool_ == ToolKind::Joint) {
        if (jointTool_.patternMode()) {
            // A repeated pattern is read by its socket count and depth; its
            // single-cut width is not part of it.
            emitHint(QStringLiteral("%1 × %2")
                         .arg(jointTool_.patternCount())
                         .arg(QString::fromStdString(
                             wb::formatLength(jointTool_.depth(), unit_))));
        } else {
            const double width = jointTool_.width();
            if (width > 0.0)
                emitHint(QStringLiteral("%1 × %2")
                             .arg(QString::fromStdString(wb::formatLength(width, unit_)),
                                  QString::fromStdString(
                                      wb::formatLength(jointTool_.depth(), unit_))));
            else
                emitHint(QString::fromStdString(wb::formatLength(jointTool_.depth(), unit_)));
        }
    } else if (tool_ == ToolKind::Board) {
        emitHint(QString::fromStdString(wb::formatLength(boardTool_.length(), unit_)));
    } else if (tool_ == ToolKind::Router) {
        emitHint(QString::fromStdString(wb::formatLength(routerTool_.bit().depth, unit_)));
    } else if (tool_ == ToolKind::Scale && scaleTool_.currentSize() > 0.0) {
        emitHint(QString::fromStdString(wb::formatLength(scaleTool_.currentSize(), unit_)));
    } else {
        emitHint(tr("type 20,20"));
    }

    if (tool_ == ToolKind::None) {
        emit toolStatusChanged(tr("View mode: middle-drag to orbit  ·  Shift+middle-drag to pan  ·  "
                                  "Wheel to zoom  ·  pick a tool to edit"),
                               false);
        return;
    }

    wb::Prompt prompt;
    switch (tool_) {
        case ToolKind::Select: prompt = selectTool_.prompt(); break;
        case ToolKind::Move: prompt = moveTool_.prompt(unit_); break;
        case ToolKind::Mate: prompt = mateTool_.prompt(); break;
        case ToolKind::Rotate: prompt = rotateTool_.prompt(unit_); break;
        case ToolKind::Scale: prompt = scaleTool_.prompt(unit_); break;
        case ToolKind::Line: prompt = lineTool_.prompt(unit_); break;
        case ToolKind::Rectangle: prompt = rectangleTool_.prompt(unit_); break;
        case ToolKind::Circle: prompt = circleTool_.prompt(unit_); break;
        case ToolKind::Polygon: prompt = polygonTool_.prompt(unit_); break;
        case ToolKind::Eraser: prompt = eraserTool_.prompt(unit_); break;
        case ToolKind::Paint: prompt = paintTool_.prompt(); break;
        case ToolKind::PushPull: prompt = pushPullTool_.prompt(unit_); break;
        case ToolKind::Offset: prompt = offsetTool_.prompt(unit_); break;
        case ToolKind::Fillet: prompt = filletTool_.prompt(unit_); break;
        case ToolKind::Router: prompt = routerTool_.prompt(unit_); break;
        case ToolKind::TapeMeasure: prompt = tapeTool_.prompt(unit_); break;
        case ToolKind::Protractor: prompt = protractorTool_.prompt(unit_); break;
        case ToolKind::Joint: prompt = jointTool_.prompt(unit_); break;
        case ToolKind::Board: prompt = boardTool_.prompt(unit_); break;
        case ToolKind::Text: prompt = textTool_.prompt(); break;
        case ToolKind::Arc: prompt = arcTool_.prompt(unit_); break;
        case ToolKind::None: break;
    }
    QString status = promptText(prompt);
    if (tool_ == ToolKind::Text && textEditor_ && textEditor_->isVisible())
        status = tr("Text: type the label and press Enter");
    if (positioningCamera_) {
        status = cameraPlacementRefused_
                     ? tr("Position Camera: pick a point away from the view centre")
                     : tr("Position Camera: click where the camera should stand  ·  Esc cancels");
    } else if (lookingAround_ || turningCamera_) {
        status = tr("Look Around: drag to turn the view  ·  Esc ends");
    } else if (orbitTool_ || orbitDrag_) {
        status = tr("Orbit: drag to turn the view around its centre  ·  Esc ends");
    } else if (walking_ || walkingDrag_) {
        status = tr("Walk: drag to walk, Ctrl runs, Shift moves up/down, Alt ignores "
                     "collision  ·  Esc ends");
    }

    const wb::SnapHit& snap = activeSnap();
    const bool lineHasDistance = tool_ == ToolKind::Line && lineTool_.hasAnchor();
    if (snap.valid && !lineHasDistance) {
        status += tr("  ·  %1").arg(snapName(snap.kind));
        status += tr(" (inferred)");
    }
    if (tool_ == ToolKind::Move && moveTool_.boardSnap().valid)
        status += tr("  ·  %1").arg(boardSnapName(moveTool_.boardSnap().kind));
    if (tool_ == ToolKind::Joint && pointerDevice_ == PointerDevice::Touchpad &&
        jointTool_.hasFace())
        status += tr("  ·  on a touchpad, Alt + swipe sizes it and Alt + Ctrl + swipe "
                     "deepens it");
    if (axisLock_ >= 0) {
        static const char* const names[3] = {"red (X)", "green (Y)", "blue (Z)"};
        status += tr("  ·  %1 axis locked, press the arrow again to release")
                      .arg(QString::fromLatin1(names[axisLock_]));
    }

    // Nothing on screen tells a selection under the floor from one standing on
    // it: both look like an object. Say how far its lowest point is from the
    // ground — and while a move is running, that is where it is about to land,
    // which is the number worth reading before the click.
    const bool moving = tool_ == ToolKind::Move && moveTool_.hasBase();
    double lowest = 0.0;
    if (moving) {
        lowest = moveTool_.landingLowestZ();
    } else if (!document_.selectionLowestZ(&lowest)) {
        lowest = 0.0;
    }
    if (lowest < -1e-9) {
        const QString depth =
            QString::fromStdString(wb::formatLength(-lowest, unit_));
        status += moving ? tr("  ·  lands %1 below the ground").arg(depth)
                         : tr("  ·  selection is %1 below the ground").arg(depth);
    } else if (moving && lowest > 1e-9) {
        status += tr("  ·  lands %1 above the ground")
                      .arg(QString::fromStdString(wb::formatLength(lowest, unit_)));
    }
    emit toolStatusChanged(status, prompt.alert);
}

bool Viewport::previewMeasurement(const QString& text)
{
    if (tool_ == ToolKind::None) return false;
    if (text.trimmed().isEmpty()) {
        rectangleMeasurementPreview_ = false;
        if (tool_ == ToolKind::Move) moveTool_.clearArrayPreview();
        if (tool_ == ToolKind::Rotate) rotateTool_.clearArrayPreview();
        refreshHoverAtCursor();
        return false;
    }

    // While typing "*N" after a copy, show ghost outlines of the copies the
    // array would add. Any other text clears that preview first.
    if (tool_ == ToolKind::Move || tool_ == ToolKind::Rotate) {
        const QString trimmed = text.trimmed();
        if (trimmed.startsWith('*')) {
            bool ok = false;
            const int count = trimmed.mid(1).toInt(&ok);
            const int maxCopies = tool_ == ToolKind::Move ? wb::MoveTool::kMaxArrayCount
                                                          : wb::RotateTool::kMaxArrayCount;
            const bool previewed =
                ok && count >= 2 && count <= maxCopies &&
                (tool_ == ToolKind::Move ? moveTool_.previewArray(count)
                                         : rotateTool_.previewArray(count));
            if (!previewed) {
                if (tool_ == ToolKind::Move)
                    moveTool_.clearArrayPreview();
                else
                    rotateTool_.clearArrayPreview();
                updateOverlay();
                update();
                return false;
            }
            updateOverlay();
            emitToolStatus();
            update();
            return true;
        }
        if (tool_ == ToolKind::Move)
            moveTool_.clearArrayPreview();
        else
            rotateTool_.clearArrayPreview();
    }

    // Angles and scale factors are plain numbers, not project lengths, so they
    // are parsed before the unit-aware path (a 0.5 scale factor is legitimate
    // even though fractional millimetres are not).
    // An arc's typed value is the bulge distance from its chord, not a size.
    if (tool_ == ToolKind::Arc) {
        const std::vector<std::string> parts = wb::splitMeasurement(text.toStdString());
        double bulge = 0.0;
        if (parts.size() != 1 || !wb::parseLength(parts.front(), unit_, false, &bulge))
            return false;
        if (!arcTool_.previewBulge(bulge)) return false;

        updateOverlay();
        emitToolStatus();
        update();
        return true;
    }

    if (tool_ == ToolKind::Rotate || tool_ == ToolKind::Scale) {
        if (tool_ == ToolKind::Scale && draggingScaleHandle_ && scaleTool_.handleMode()) {
            bool isLength = false;
            double value = 0.0;
            if (!wb::ScaleTool::parseHandleTyped(text.trimmed().toStdString(), unit_, &isLength,
                                                 &value))
                return false;
            const bool previewed = isLength
                                       ? scaleTool_.previewHandleLength(value)
                                       : scaleTool_.previewHandleFactor(scaleHandleAxis_, value);
            if (!previewed) {
                emitToolStatus();
                return false;
            }
            updateOverlay();
            emitToolStatus();
            update();
            return true;
        }
        const std::vector<std::string> parts = wb::splitMeasurement(text.toStdString());
        if (parts.empty() || parts.size() > 3) return false;

        double numbers[3] = {0.0, 0.0, 0.0};
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (!parsePlainNumber(QString::fromStdString(parts[i]), &numbers[i])) return false;
        }

        const bool previewed =
            tool_ == ToolKind::Rotate
                ? parts.size() == 1 && rotateTool_.previewAngle(numbers[0] * kDegreesToRadians)
                : parts.size() == 1
                      ? scaleTool_.previewFactor(numbers[0])
                      : scaleTool_.previewFactors(
                            wb::Vec3(numbers[0], numbers[1], numbers[2]));
        if (!previewed) return false;

        updateOverlay();
        emitToolStatus();
        update();
        return true;
    }

    // Push/pull and offset accept a negative value (push in / offset inward);
    // the preview has to parse them the same way the commit path does, or
    // typing "-5" shows no preview at all.
    const bool signedInput = tool_ == ToolKind::PushPull || tool_ == ToolKind::Offset;
    std::vector<double> values;
    const std::vector<std::string> previewParts = wb::splitMeasurement(text.toStdString());
    for (std::size_t i = 0; i < previewParts.size(); ++i) {
        // A rectangle's third number is a height, and a negative one boxes the
        // other side of the face, so that one value is allowed a sign.
        const bool mayBeNegative =
            signedInput || (tool_ == ToolKind::Rectangle && i == 2);
        double value = 0.0;
        if (!wb::parseLength(previewParts[i], unit_, mayBeNegative, &value)) return false;
        values.push_back(value);
    }
    if (values.empty()) return false;

    bool previewed = false;
    switch (tool_) {
        case ToolKind::Line:
            previewed = values.size() == 1 && lineTool_.previewLength(values.front());
            break;
        case ToolKind::Rectangle: {
            if (values.size() > 3) return false;
            // One number is a square; two are width then depth; three add a
            // height and show the box before Enter commits it.
            const double depth = values.size() >= 2 ? values[1] : values.front();
            previewed = values.size() == 3
                            ? rectangleTool_.previewSize(values.front(), depth, values[2])
                            : rectangleTool_.previewSize(values.front(), depth);
            if (previewed) {
                rectangleMeasurementPreview_ = true;
                rectanglePreviewWidth_ = values.front();
                rectanglePreviewDepth_ = depth;
            }
            break;
        }
        case ToolKind::Circle:
            previewed = values.size() == 1 && circleTool_.previewRadius(values.front());
            break;
        case ToolKind::Polygon:
            previewed = values.size() == 1 && polygonTool_.previewRadius(values.front());
            break;
        case ToolKind::PushPull:
            previewed = values.size() == 1 && pushPullTool_.previewDistance(values.front());
            break;
        case ToolKind::Offset:
            previewed = values.size() == 1 && offsetTool_.previewDistance(values.front());
            break;
        case ToolKind::Fillet:
            previewed = values.size() == 1 && filletTool_.previewRadius(values.front());
            break;
        case ToolKind::Joint:
            if (values.empty() || values.size() > 2) return false;
            previewed = jointTool_.previewDimensions(
                values.front(), values.size() == 2 ? values[1] : jointTool_.depth());
            break;
        case ToolKind::Board:
            previewed = values.size() == 1 && boardTool_.previewLength(values.front());
            break;
        case ToolKind::Router: {
            if (values.empty() || values.size() > 3) return false;
            const wb::RouterBit current = routerTool_.bit();
            double size = current.size;
            double depth = current.depth;
            double angle = current.angleDegrees;
            if (values.size() == 1) {
                depth = values.front();
            } else {
                size = values.front();
                depth = values[1];
                if (values.size() == 3) angle = values[2];
            }
            previewed = routerTool_.previewDimensions(size, depth, angle);
            break;
        }
        case ToolKind::Move:
            previewed = values.size() == 1 && moveTool_.previewDistance(values.front());
            break;
        case ToolKind::Mate:
            return false;
        case ToolKind::Rotate: {
            double degrees = 0.0;
            if (values.size() != 1 || !parsePlainNumber(text, &degrees)) return false;
            previewed = rotateTool_.previewAngle(degrees * kDegreesToRadians);
            break;
        }
        case ToolKind::Scale: {
            double factor = 0.0;
            if (values.size() != 1 || !parsePlainNumber(text, &factor)) return false;
            previewed = scaleTool_.previewFactor(factor);
            break;
        }
        case ToolKind::TapeMeasure:
        case ToolKind::Protractor:
        case ToolKind::Text:
        case ToolKind::Arc:
        case ToolKind::Select:
        case ToolKind::Eraser:
        case ToolKind::Paint:
        case ToolKind::None:
            return false;
    }

    if (!previewed) return false;

    updateOverlay();
    emitToolStatus();
    update();
    return true;
}

bool Viewport::submitMeasurement(const QString& text, QString* error)
{
    const auto fail = [error](const QString& message) {
        if (error) *error = message;
        return false;
    };

    if (tool_ == ToolKind::None) return fail(tr("No drawing tool is active."));

    // SketchUp-style arrays: after a copy is placed, "*5" repeats it into five
    // evenly spaced copies in total (linear for Move, polar for Rotate).
    if (tool_ == ToolKind::Move || tool_ == ToolKind::Rotate) {
        const QString trimmed = text.trimmed();
        if (trimmed.startsWith('*')) {
            bool ok = false;
            const int count = trimmed.mid(1).toInt(&ok);
            if (!ok || count < 2)
                return fail(tr("Type *N with a whole number of at least 2, for example *5."));
            if (tool_ == ToolKind::Move && count > wb::MoveTool::kMaxArrayCount)
                return fail(tr("An array can have at most %1 copies.")
                                .arg(wb::MoveTool::kMaxArrayCount));
            if (tool_ == ToolKind::Rotate && count > wb::RotateTool::kMaxArrayCount)
                return fail(tr("An array can have at most %1 copies.")
                                .arg(wb::RotateTool::kMaxArrayCount));
            const bool applied = tool_ == ToolKind::Move ? moveTool_.applyArray(count)
                                                          : rotateTool_.applyArray(count);
            if (!applied)
                return fail(tr("Place a copy with Alt first, then type *N to array it."));
            rebuildModel();
            updateHighlight();
            updateOverlay();
            emitToolStatus();
            return true;
        }
    }

    // Side count for circles and polygons, as in SketchUp: "24s".
    if (tool_ == ToolKind::Circle || tool_ == ToolKind::Polygon) {
        int sides = 0;
        if (parseSideCount(text, &sides)) {
            wb::CircleTool& shape = tool_ == ToolKind::Circle ? circleTool_ : polygonTool_;
            shape.setSegments(sides);
            emitToolStatus();
            update();
            return true;
        }
    }

    if (tool_ == ToolKind::Text) {
        const QString label = text.trimmed();
        if (!textTool_.hasAnchor()) return fail(tr("Click the point to label first."));
        if (!textTool_.setText(label.toStdString())) return fail(tr("Type a label first."));
        rebuildModel();
        updateOverlay();
        emitToolStatus();
        return true;
    }

    if (tool_ == ToolKind::TapeMeasure)
        return fail(tr("The tape measure reads clicks; there is nothing to type."));

    if (tool_ == ToolKind::Protractor)
        return fail(tr("The protractor reads angles; there is nothing to type."));

    if (tool_ == ToolKind::Arc) {
        const std::vector<std::string> parts = wb::splitMeasurement(text.toStdString());
        double bulge = 0.0;
        if (parts.size() != 1 || !wb::parseLength(parts.front(), unit_, false, &bulge))
            return fail(tr("Type the bulge distance."));
        if (!arcTool_.hasStart() || !arcTool_.hasEnd())
            return fail(tr("Click the arc's start and end first."));
        if (!arcTool_.applyBulge(bulge)) return fail(tr("That bulge was not usable."));
        rebuildModel();
        updateOverlay();
        emitToolStatus();
        return true;
    }

    if (tool_ == ToolKind::Rotate) {
        const std::vector<std::string> parts = wb::splitMeasurement(text.toStdString());
        double degrees = 0.0;
        if (parts.size() != 1 ||
            !parsePlainNumber(QString::fromStdString(parts.front()), &degrees))
            return fail(tr("Type an angle in degrees."));
        if (!rotateTool_.hasPivot()) return fail(tr("Click the pivot point first."));
        if (!rotateTool_.applyAngle(degrees * kDegreesToRadians))
            return fail(tr("That angle was not usable."));
        rebuildModel();
        updateHighlight();
        updateOverlay();
        emitToolStatus();
        return true;
    }

    if (tool_ == ToolKind::Scale) {
        if (draggingScaleHandle_ && scaleTool_.handleMode()) {
            bool isLength = false;
            double value = 0.0;
            if (!wb::ScaleTool::parseHandleTyped(text.trimmed().toStdString(), unit_, &isLength,
                                                 &value))
                return fail(tr("Type a target size like 900 mm, or a factor like 1.5x."));
            const bool changed =
                isLength
                    ? scaleTool_.applyHandleLength(value)
                    : (scaleTool_.previewHandleFactor(scaleHandleAxis_, value) &&
                       scaleTool_.commitHandle());
            if (!changed) {
                const QString message = promptText(scaleTool_.prompt(unit_));
                return fail(message.isEmpty() ? tr("That size was not usable.") : message);
            }
            draggingScaleHandle_ = false;
            hoverSnap_ = wb::SnapHit{};
            rebuildModel();
            updateHighlight();
            updateOverlay();
            emitToolStatus();
            return true;
        }
        const std::vector<std::string> parts = wb::splitMeasurement(text.toStdString());
        if (parts.empty() || parts.size() > 3)
            return fail(tr("Type a factor, or x,y,z for per-axis scaling."));

        double numbers[3] = {0.0, 0.0, 0.0};
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (!parsePlainNumber(QString::fromStdString(parts[i]), &numbers[i]))
                return fail(tr("Type a factor, or x,y,z for per-axis scaling."));
        }
        if (!scaleTool_.hasPivot()) return fail(tr("Click the pivot point first."));

        const bool changed =
            parts.size() == 1
                ? scaleTool_.applyFactor(numbers[0])
                : scaleTool_.applyFactors(wb::Vec3(numbers[0], numbers[1], numbers[2]));
        if (!changed) {
            const QString message = promptText(scaleTool_.prompt(unit_));
            return fail(message.isEmpty() ? tr("That factor was not usable.") : message);
        }
        rebuildModel();
        updateHighlight();
        updateOverlay();
        emitToolStatus();
        return true;
    }

    // Split and parse in the project unit: "20,20" means two dimensions.
    const std::vector<std::string> parts = wb::splitMeasurement(text.toStdString());
    if (parts.empty()) return fail(tr("Type a number first."));

    const bool signedInput = tool_ == ToolKind::PushPull || tool_ == ToolKind::Offset;
    std::vector<double> values;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        // The rectangle's third value is a height, and a negative height makes
        // the box on the other side of the face.
        const bool mayBeNegative =
            signedInput || (tool_ == ToolKind::Rectangle && i == 2);
        double value = 0.0;
        if (!wb::parseLength(parts[i], unit_, mayBeNegative, &value))
            return fail(tr("\"%1\" is not a usable length in %2.")
                            .arg(QString::fromStdString(parts[i]),
                                 QString::fromLatin1(wb::unitName(unit_)).toLower()));
        values.push_back(value);
    }

    bool changed = false;
    if (tool_ == ToolKind::Line) {
        if (values.size() != 1) return fail(tr("The line tool takes a single length."));
        if (!lineTool_.hasAnchor()) return fail(tr("Click a start point first."));
        changed = lineTool_.applyLength(values.front());
    } else if (tool_ == ToolKind::Rectangle) {
        if (values.empty() || values.size() > 3)
            return fail(tr("Type width,depth — for example 20,30 in %1 — or one length for a "
                           "square, or width,depth,height to make a box")
                            .arg(QString::fromLatin1(wb::unitSuffix(unit_))));
        if (!rectangleTool_.hasCorner() && !rectangleTool_.hasLastSize())
            return fail(tr("Click the first corner first."));
        const double depth = values.size() >= 2 ? values[1] : values.front();
        if (values.size() == 3) {
            changed = rectangleTool_.applySize(values[0], depth, values[2]);
            if (!changed) return fail(promptText(rectangleTool_.prompt(unit_)));
        } else {
            changed = rectangleTool_.applySize(values[0], depth);
        }
    } else if (tool_ == ToolKind::Circle || tool_ == ToolKind::Polygon) {
        if (values.size() != 1) return fail(tr("Type a single radius."));
        wb::CircleTool& shape = tool_ == ToolKind::Circle ? circleTool_ : polygonTool_;
        if (!shape.hasCentre() && !shape.hasLastRadius())
            return fail(tr("Click the centre first."));
        changed = shape.applyRadius(values.front());
    } else if (tool_ == ToolKind::Move) {
        if (values.size() != 1) return fail(tr("Move takes a single distance."));
        if (!moveTool_.hasBase()) return fail(tr("Click a base point first."));
        changed = moveTool_.applyDistance(values.front());
    } else if (tool_ == ToolKind::Offset) {
        if (values.size() != 1)
            return fail(tr("Offset takes a single distance - negative goes inward."));
        if (!offsetTool_.hasFace() && !offsetTool_.hasLastDistance())
            return fail(tr("Click a face first."));
        changed = offsetTool_.applyDistance(values.front());
    } else if (tool_ == ToolKind::Fillet) {
        if (values.size() != 1) return fail(tr("Fillet takes a single radius."));
        if (!filletTool_.hasEdge()) return fail(tr("Click an edge first."));
        changed = filletTool_.applyRadius(values.front());
        // A refused fillet carries its own sentence; the generic message below
        // would throw it away.
        if (!changed) return fail(promptText(filletTool_.prompt(unit_)));
    } else if (tool_ == ToolKind::Joint) {
        if (values.empty() || values.size() > 2)
            return fail(tr("Joint takes a width, or width,depth."));
        if (!jointTool_.hasFace()) return fail(tr("Move over a board face first."));
        const double depth = values.size() == 2 ? values[1] : jointTool_.depth();
        if (!jointTool_.previewDimensions(values.front(), depth))
            return fail(tr("Those dimensions were not usable."));
        changed = jointTool_.applyDimensions();
        if (!changed) return fail(promptText(jointTool_.prompt(unit_)));
    } else if (tool_ == ToolKind::Board) {
        if (values.size() != 1) return fail(tr("Board takes a single length."));
        if (!boardTool_.hasPoint())
            return fail(tr("Move over the ground or a face to place a board."));
        changed = boardTool_.applyLength(values.front());
        if (!changed) return fail(tr("That length was not usable."));
        emit boardSettingsChanged();
    } else if (tool_ == ToolKind::Router) {
        if (values.empty() || values.size() > 3)
            return fail(tr("Router takes a depth, or size,depth,angle."));
        const wb::RouterBit current = routerTool_.bit();
        double size = current.size;
        double depth = current.depth;
        double angle = current.angleDegrees;
        if (values.size() == 1) {
            depth = values.front();
        } else {
            size = values.front();
            depth = values[1];
            if (values.size() == 3) angle = values[2];
        }
        if (!routerTool_.previewDimensions(size, depth, angle))
            return fail(tr("Those router dimensions were not usable."));
        updateOverlay();
        emitToolStatus();
        emit routerSettingsChanged();
        update();
        return true;
    } else if (tool_ == ToolKind::Eraser || tool_ == ToolKind::Select) {
        return fail(tr("This tool takes no typed input."));
    } else {
        if (values.size() != 1)
            return fail(tr("Push/Pull takes a single distance — negative pushes in."));
        if (!pushPullTool_.hasFace() && !pushPullTool_.hasLastDistance())
            return fail(tr("Click a face first."));
        changed = pushPullTool_.applyDistance(values.front());
        // A refused pull carries its own sentence, like a refused fillet.
        if (!changed) return fail(promptText(pushPullTool_.prompt(unit_)));
    }

    if (!changed) return fail(tr("Those dimensions were not usable."));

    rebuildModel();
    updateHighlight();
    updateOverlay();
    emitToolStatus();
    return true;
}

void Viewport::beginTextEditor(int index)
{
    if (!textEditor_) {
        textEditor_ = new QLineEdit(this);
        textEditor_->setObjectName(QStringLiteral("textEditor"));
        textEditor_->setStyleSheet(QStringLiteral("QLineEdit { background: rgba(255,255,255,220);"
                                                  " color: #1c222c; border: 1px solid #3a60a8;"
                                                  " border-radius: 3px; padding: 2px 4px; }"));
        textEditor_->installEventFilter(this);
        connect(textEditor_, &QLineEdit::returnPressed, this, [this] { commitTextEditor(); });
    }

    const bool editing = index >= 0 && index < static_cast<int>(document_.texts().size());
    editingText_ = editing ? index : -1;
    wb::Vec3 placePoint = textTool_.labelPosition();
    if (editing) {
        // Rewriting a label: the field opens over the text itself and carries it,
        // so the label is changed where it stands instead of in a dialog.
        placePoint = document_.texts()[index].position;
        textEditor_->setText(QString::fromStdString(document_.texts()[index].text));
        textEditor_->selectAll();
    } else {
        textEditor_->clear();
    }

    // The box sits where the label will be written, so it lands at the end of the
    // line that was just drawn rather than somewhere unrelated.
    QPointF place(cursorPosition_);
    const glm::dvec2 viewport = camera_.viewportSize();
    glm::dvec2 projected(0.0, 0.0);
    if (viewport.x > 0.0 && viewport.y > 0.0 && camera_.project(placePoint, projected)) {
        place = QPointF(projected.x * width() / viewport.x, projected.y * height() / viewport.y);
    }

    int boxWidth = 190;
    int boxHeight = textEditor_->sizeHint().height();
    QPointF topLeft(qRound(place.x()) - boxWidth / 2, qRound(place.y()) - boxHeight / 2);
    if (editing) {
        // Sit over the label's own box instead of opening a second field beside it.
        const QFontMetrics metrics{font()};
        const QRect textRect = metrics.boundingRect(QString::fromStdString(document_.texts()[index].text));
        boxWidth = std::max(60, textRect.width() + 24);
        boxHeight = std::max(boxHeight, textRect.height() + 8);
        topLeft = QPointF(qRound(place.x()) + 12 - 4, qRound(place.y()) - 10 - 2);
        textEditor_->setGeometry(QRect(qRound(topLeft.x()), qRound(topLeft.y()), boxWidth, boxHeight));
    } else {
        textEditor_->setGeometry(QRect(qRound(place.x()) - boxWidth / 2,
                                       qRound(place.y()) - boxHeight / 2, boxWidth, boxHeight));
    }
    textEditor_->show();
    textEditor_->raise();
    textEditor_->setFocus(Qt::OtherFocusReason);
    emit textEntryChanged(true);
    update();
}

void Viewport::commitTextEditor()
{
    // "Open" is isHidden() being false, not isVisible(): the box is a child of
    // the viewport, so a window that is not mapped — minimised, or hidden in a
    // test — would otherwise swallow the text the user just typed.
    if (!textEditor_ || textEditor_->isHidden()) return;

    const QString text = textEditor_->text().trimmed();
    textEditor_->hide();
    emit textEntryChanged(false);
    if (editingText_ >= 0) {
        // An existing label is rewritten in place. Empty text leaves it as it was:
        // deleting is a separate action, not a slip in the field.
        const int index = editingText_;
        editingText_ = -1;
        if (!text.isEmpty() && document_.setText(index, text.toStdString())) rebuildModel();
    } else if (!text.isEmpty() && textTool_.setText(text.toStdString())) {
        rebuildModel();
    }
    textTool_.clearPending();
    updateHighlight();
    updateOverlay();
    emitToolStatus();
    setFocus(Qt::OtherFocusReason);
    update();
}

bool Viewport::eventFilter(QObject* watched, QEvent* event)
{
    if (textEditor_ && watched == textEditor_) {
        if (event->type() == QEvent::KeyPress &&
            static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
            // Escape is the other way to finish, as asked: what was typed is
            // placed rather than thrown away. Empty text still places nothing.
            commitTextEditor();
            return true;
        }
        if (event->type() == QEvent::FocusOut) commitTextEditor();
    }
    return QOpenGLWidget::eventFilter(watched, event);
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

void Viewport::mousePressEvent(QMouseEvent* event)
{
    WB_PROFILE_SCOPE("Viewport::mousePressEvent");
    cursorPosition_ = event->position();
    hasCursor_ = true;

    if (event->button() == Qt::MiddleButton) {
        lastMouse_ = event->position().toPoint();
        const bool shift = event->modifiers().testFlag(Qt::ShiftModifier);
        panning_ = shift;
        orbiting_ = !shift;
        event->accept();
        return;
    }

    // Walk stays armed between drags, so each press starts another step and the
    // release leaves the mode running until Escape or another tool.
    if (walking_) {
        if (event->button() == Qt::LeftButton) {
            setFocus();
            walkingDrag_ = true;
            walkLast_ = event->position().toPoint();
            setCursor(Qt::ClosedHandCursor);
            updateOverlay();
            event->accept();
            return;
        }
        if (event->button() == Qt::RightButton) {
            cancelCameraTool();
            suppressContextMenu_ = true;
            event->accept();
            return;
        }
    }

    // The command bar's camera modes take the left button before any drawing
    // tool. Position Camera is one click; Look Around starts a turn and stays
    // armed between drags.
    if (positioningCamera_) {
        if (event->button() == Qt::LeftButton) {
            wb::InferQuery query = inferQueryAt(event->position());
            // An axis guide is a direction, not somewhere to stand.
            query.allowAxis = false;
            const wb::SnapHit hit = wb::infer(query);
            if (hit.valid && camera_.standAt(hit.point)) {
                positioningCamera_ = false;
                cameraPlacementRefused_ = false;
                hoverSnap_ = wb::SnapHit{};
                applyToolCursor();
                refreshHoverAtCursor();
                emit viewChanged();
                emit cameraModeChanged();
            } else {
                // Stay armed so the next click can try a different point, and
                // drop the marker so it does not advertise the refused point.
                cameraPlacementRefused_ = true;
                hoverSnap_ = wb::SnapHit{};
            }
            updateOverlay();
            emitToolStatus();
            update();
        } else if (event->button() == Qt::RightButton) {
            cancelCameraTool();
            suppressContextMenu_ = true;
        }
        event->accept();
        return;
    }

    if (lookingAround_) {
        if (event->button() == Qt::LeftButton) {
            turningCamera_ = true;
            lastMouse_ = event->position().toPoint();
            setCursor(Qt::ClosedHandCursor);
            updateOverlay();
            event->accept();
            return;
        }
        if (event->button() == Qt::RightButton) {
            cancelCameraTool();
            suppressContextMenu_ = true;
            event->accept();
            return;
        }
    }

    // Orbit stays armed between drags, so each press starts another orbit and
    // the release leaves the mode running until Escape, the right button or
    // another tool.
    if (orbitTool_) {
        if (event->button() == Qt::LeftButton) {
            orbitDrag_ = true;
            lastMouse_ = event->position().toPoint();
            setCursor(Qt::ClosedHandCursor);
            updateOverlay();
            event->accept();
            return;
        }
        if (event->button() == Qt::RightButton) {
            cancelCameraTool();
            suppressContextMenu_ = true;
            event->accept();
            return;
        }
    }

    // A scale handle drags directly, bypassing the click-pivot/reference flow.
    if (event->button() == Qt::LeftButton && tool_ == ToolKind::Scale) {
        const int handleIndex = scaleHandleAt(event->position());
        if (handleIndex >= 0) {
            const std::vector<ScaleHandle> handles = buildScaleHandles();
            const ScaleHandle& handle = handles[handleIndex];
            scaleHandleAxis_ = handle.axis;
            scaleHandlePivot_ = handle.pivot;
            scaleHandlePosition_ = handle.position;
            draggingScaleHandle_ = scaleTool_.beginHandle(
                handle.pivot, handle.axis,
                std::abs(handle.position[handle.axis] - handle.pivot[handle.axis]));
            if (draggingScaleHandle_) {
                hoverSnap_ = wb::SnapHit{};
                updateOverlay();
                emitToolStatus();
                update();
                event->accept();
                return;
            }
        }
    }

    // The eraser is a drag: the press starts marking, the moves add to the
    // marks, and the release removes everything marked in one undo step. A
    // plain click is a stroke that only ever marked one thing.
    if (event->button() == Qt::LeftButton && tool_ == ToolKind::Eraser) {
        erasing_ = true;
        eraserStrokePath_.clear();
        eraserStrokePath_.push_back(event->position());
        eraserTool_.beginStroke(inferQueryAt(event->position()));
        updateHighlight();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    // Selection decides on release: a short press is a click, a drag is a box.
    if (event->button() == Qt::LeftButton && tool_ == ToolKind::Select) {
        setFocus();
        // A selected dimension drags directly, the way a scale handle does: the
        // line changes its lift and an end is re-anchored. The document is
        // written once, when the button comes back up.
        const DimensionGrip grip = dimensionGripAt(event->position());
        if (grip.index >= 0 && dimensionEdit_.begin(grip.index, grip.part)) {
            if (editComponent_ >= 0) endComponentEdit();
            setCursor(Qt::SizeAllCursor);
            updateOverlay();
            update();
            event->accept();
            return;
        }
        selecting_ = true;
        boxSelecting_ = false;
        boxStart_ = event->position();
        boxCurrent_ = boxStart_;
        boxAdditive_ = event->modifiers().testFlag(Qt::ShiftModifier);
        emit measurementReset();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && tool_ != ToolKind::None) {
        toolPressPosition_ = event->position();
        const wb::InferQuery query = inferQueryAt(event->position());
        if (tool_ == ToolKind::PushPull)
            pushPullTool_.setCreateNew(event->modifiers().testFlag(Qt::ControlModifier));
        // Ctrl on a tape click keeps the measurement as a dimension; without it
        // the tape measures and resets, exactly as it always did.
        if (tool_ == ToolKind::TapeMeasure)
            tapeTool_.setKeepDimension(event->modifiers().testFlag(Qt::ControlModifier));
        // Ctrl lets a move go under the grid, Alt leaves a copy behind, and
        // Shift suspends the board to board snaps for that drag.
        if (tool_ == ToolKind::Move) {
            const int labelHit = textLabelAt(event->position());
            if (labelHit >= 0) {
                const Ray ray = camera_.rayThrough(query.screen);
                const wb::Vec3 towardsEye = glm::normalize(camera_.target() - camera_.eye());
                const wb::Vec3 base = document_.texts()[labelHit].position;
                const double denominator = glm::dot(ray.dir, towardsEye);
                if (std::abs(denominator) > 1e-12) {
                    const double t = glm::dot(base - ray.origin, towardsEye) / denominator;
                    if (t > 0.0) {
                        movingText_ = labelHit;
                        movingTextBase_ = base;
                        movingTextStart_ = ray.origin + ray.dir * t;
                        emitToolStatus();
                        event->accept();
                        return;
                    }
                }
            }
            moveTool_.setAllowBelowGround(event->modifiers().testFlag(Qt::ControlModifier));
            moveTool_.setCopyModifier(event->modifiers().testFlag(Qt::AltModifier));
            moveTool_.setSuspendBoardSnap(event->modifiers().testFlag(Qt::ShiftModifier));
        }
        if (tool_ == ToolKind::Rotate)
            rotateTool_.setCopyModifier(event->modifiers().testFlag(Qt::AltModifier));
        if (tool_ == ToolKind::Line)
            lineTool_.setDirectionLock(event->modifiers().testFlag(Qt::ShiftModifier));
        const wb::Selection selectionBefore = document_.selection();
        bool changed = false;
        switch (tool_) {
            case ToolKind::Select: break;  // handled on release, to allow a box drag
            case ToolKind::Move: changed = moveTool_.click(query); break;
            case ToolKind::Mate: changed = mateTool_.click(query); break;
            case ToolKind::Rotate: changed = rotateTool_.click(query); break;
            case ToolKind::Scale: changed = scaleTool_.click(query); break;
            case ToolKind::TapeMeasure: changed = tapeTool_.click(query); break;
            case ToolKind::Protractor: changed = protractorTool_.click(query); break;
            case ToolKind::Joint: changed = jointTool_.click(query); break;
            case ToolKind::Board: changed = boardTool_.click(query); break;
            case ToolKind::Text: {
                // Two clicks: the first is the point, the second the far end of
                // the line the text sits at, and the box opens on release.
                const bool hadPoint = textTool_.hasAnchor();
                changed = textTool_.click(query);
                textAwaitingEditor_ = hadPoint && textTool_.hasAnchor();
                break;
            }
            case ToolKind::Line: changed = lineTool_.click(query); break;
            case ToolKind::Rectangle: changed = rectangleTool_.click(query); break;
            case ToolKind::Circle: changed = circleTool_.click(query); break;
            case ToolKind::Arc: changed = arcTool_.click(query); break;
            case ToolKind::Polygon: changed = polygonTool_.click(query); break;
            case ToolKind::Eraser: changed = eraserTool_.click(query); break;
            case ToolKind::Paint: changed = paintTool_.click(query); break;
            case ToolKind::PushPull: changed = pushPullTool_.click(query); break;
            case ToolKind::Offset: changed = offsetTool_.click(query); break;
            case ToolKind::Fillet: changed = filletTool_.click(query); break;
            case ToolKind::Router: changed = routerTool_.click(query); break;
            case ToolKind::None: break;
        }
        if (changed) rebuildModel();
        if (changed && tool_ == ToolKind::Joint) emit jointSettingsChanged();
        if (changed && tool_ == ToolKind::Board) emit boardSettingsChanged();
        // Move, Rotate and Scale pick their own target when nothing is selected
        // or a different component is pressed, writing it to the document
        // selection; the panels must hear about that even though no Select
        // click produced it.
        if (!sameSelection(selectionBefore, document_.selection())) emit selectionChanged();
        emit measurementReset();
        updateHighlight();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    // Right-click abandons a drawing tool, but Select is the tool for building
    // a selection: cancelling it here would clear the selection before the
    // context menu can offer actions for it. The menu handles Select itself.
    if (event->button() == Qt::RightButton && tool_ != ToolKind::None &&
        tool_ != ToolKind::Select) {
        cancelTool();
        suppressContextMenu_ = true;
        event->accept();
        return;
    }

    QOpenGLWidget::mousePressEvent(event);
}

void Viewport::mouseMoveEvent(QMouseEvent* event)
{
    WB_PROFILE_SCOPE("Viewport::mouseMoveEvent");
    cursorPosition_ = event->position();
    hasCursor_ = true;

    if (orbiting_ || panning_ || orbitDrag_) {
        const QPoint now = event->position().toPoint();
        const double dx = now.x() - lastMouse_.x();
        const double dy = now.y() - lastMouse_.y();
        lastMouse_ = now;

        // The camera measures in its own pixel space, which on a scaled display
        // is the widget's logical pixels times the device ratio. Converting the
        // drag keeps the orbit and pan rate the same at any scale; without it an
        // orbit turns faster (and a pan slides slower) by that ratio.
        const glm::dvec2 cameraPixels = camera_.viewportSize();
        const double sx = cameraPixels.x / std::max(1.0, static_cast<double>(width()));
        const double sy = cameraPixels.y / std::max(1.0, static_cast<double>(height()));

        if (panning_) {
            // While an extrusion is live, pan at the preview point's depth so
            // the preview stays under the pointer instead of sliding away
            // with the perspective parallax between it and the orbit target.
            wb::Vec3 preview;
            const bool anchorPan =
                tool_ == ToolKind::PushPull && pushPullTool_.previewPoint(&preview);
            camera_.pan(dx * sx, dy * sy, anchorPan ? &preview : nullptr);
        } else {
            camera_.orbit(dx * sx, dy * sy);
        }

        // Snap markers are sized in world units for a constant screen size and
        // circles face the camera, so a camera move invalidates the overlay.
        // Re-running full hover inference on every drag step made Select much
        // slower than View near the model; while a camera drag is in progress,
        // hide its hover cue and restore it under the cursor on release.
        if (tool_ == ToolKind::Select) {
            hoverSnap_ = wb::SnapHit{};
            hoveredDimension_ = -1;
            selectTool_.activate();
            updateHighlight();
            emitToolStatus();
            updateOverlay();
        } else {
            refreshHoverAtCursor(true);
        }
        emit viewChanged();
        update();
        event->accept();
        return;
    }

    if (walkingDrag_) {
        const QPoint now = event->position().toPoint();
        const double dx = now.x() - walkLast_.x();
        const double dy = now.y() - walkLast_.y();
        walkLast_ = now;

        const glm::dvec2 cameraPixels = camera_.viewportSize();
        const double sx = cameraPixels.x / std::max(1.0, static_cast<double>(width()));
        const double sy = cameraPixels.y / std::max(1.0, static_cast<double>(height()));
        const Qt::KeyboardModifiers modifiers = event->modifiers();
        walkBy(dx * sx, dy * sy, modifiers.testFlag(Qt::ControlModifier),
               modifiers.testFlag(Qt::ShiftModifier),
               modifiers.testFlag(Qt::AltModifier));

        updateOverlay();
        emit viewChanged();
        update();
        event->accept();
        return;
    }

    if (turningCamera_) {
        const QPoint now = event->position().toPoint();
        const double dx = now.x() - lastMouse_.x();
        const double dy = now.y() - lastMouse_.y();
        lastMouse_ = now;

        const glm::dvec2 cameraPixels = camera_.viewportSize();
        const double sx = cameraPixels.x / std::max(1.0, static_cast<double>(width()));
        const double sy = cameraPixels.y / std::max(1.0, static_cast<double>(height()));
        camera_.lookAround(dx * sx, dy * sy);

        // Every world-space marker is sized against the view and points are
        // projected with the camera, so the overlay is stale after a turn.
        updateOverlay();
        emit viewChanged();
        update();
        event->accept();
        return;
    }

    if (positioningCamera_) {
        wb::InferQuery query = inferQueryAt(event->position());
        query.allowAxis = false;
        hoverSnap_ = wb::infer(query);
        cameraPlacementRefused_ = false;
        scheduleSnapLabel();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    if (dimensionEdit_.active()) {
        dimensionEdit_.hover(inferQueryAt(event->position()));
        updateOverlay();
        update();
        event->accept();
        return;
    }

    if (draggingScaleHandle_) {
        wb::InferQuery query = inferQueryAt(event->position());
        query.allowAxis = false;
        const Ray ray = camera_.rayThrough(query.screen);
        const wb::Vec3 axis = scaleHandlePosition_ - scaleHandlePivot_;
        const double axisLength = glm::length(axis);
        if (axisLength > 1e-12) {
            const wb::Vec3 direction = axis / axisLength;
            const wb::SnapHit snap = wb::infer(query);
            double parameter = 0.0;
            if (snap.valid && snap.kind != wb::SnapKind::None) {
                // Snap the handle to the inferred point, edge or face point,
                // projected onto the scale axis through the pivot.
                parameter = glm::dot(snap.point - scaleHandlePivot_, direction);
                hoverSnap_ = snap;
            } else {
                const wb::Vec3 offset = ray.origin - scaleHandlePivot_;
                const wb::Vec3 cross = glm::cross(direction, ray.dir);
                const double denominator = glm::dot(cross, cross);
                if (denominator > 1e-12) {
                    parameter = glm::dot(glm::cross(offset, ray.dir), cross) / denominator;
                }
                // Off geometry the drag lands on whole grid steps along the axis.
                const double step = Grid::spacingFor(camera_.viewHeight());
                if (step > 1e-12) {
                    parameter = std::round(parameter / step) * step;
                    wb::SnapHit grid;
                    grid.valid = true;
                    grid.kind = wb::SnapKind::None;
                    grid.point = scaleHandlePivot_ + direction * parameter;
                    hoverSnap_ = grid;
                } else {
                    hoverSnap_ = wb::SnapHit{};
                }
            }
            // Crossing the opposite side of the box mirrors the selection, so
            // the factor is allowed to go negative. The small dead band keeps
            // it from landing on zero, where the geometry would collapse.
            double factor = parameter / axisLength;
            if (std::abs(factor) < 0.01) factor = factor < 0.0 ? -0.01 : 0.01;
            scaleTool_.previewHandleFactor(scaleHandleAxis_, factor);
        }
        scheduleSnapLabel();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    if (movingText_ >= 0 && tool_ == ToolKind::Move &&
        (event->buttons() & Qt::LeftButton)) {
        wb::InferQuery query = inferQueryAt(event->position());
        const Ray ray = camera_.rayThrough(query.screen);
        const wb::Vec3 towardsEye = glm::normalize(camera_.target() - camera_.eye());
        const double denominator = glm::dot(ray.dir, towardsEye);
        if (std::abs(denominator) > 1e-12) {
            const double t = glm::dot(movingTextBase_ - ray.origin, towardsEye) / denominator;
            if (t > 0.0) {
                const wb::Vec3 delta = (ray.origin + ray.dir * t) - movingTextStart_;
                if (document_.moveText(movingText_, movingTextBase_ + delta)) {
                    rebuildModel();
                    updateHighlight();
                    updateOverlay();
                    emitToolStatus();
                    update();
                }
            }
        }
        event->accept();
        return;
    }

    if (erasing_ && tool_ == ToolKind::Eraser) {
        if (eraserStrokePath_.empty() ||
            (event->position() - eraserStrokePath_.back()).manhattanLength() >= 2.0) {
            eraserStrokePath_.push_back(event->position());
        }
        eraserTool_.strokeTo(inferQueryAt(event->position()));
        updateHighlight();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    if (selecting_ && tool_ == ToolKind::Select) {
        boxCurrent_ = event->position();
        if (!boxSelecting_ && (boxCurrent_ - boxStart_).manhattanLength() > 4)
            boxSelecting_ = true;

        if (boxSelecting_) applyBoxSelect(boxCurrent_);

        updateOverlay();
        update();
        event->accept();
        return;
    }

    // Ctrl turns push/pull into "stand a new volume on this face", and lets a
    // move go under the grid; the tools have no Qt, so the modifier state is
    // handed over here.
    if (tool_ == ToolKind::PushPull)
        pushPullTool_.setCreateNew(event->modifiers().testFlag(Qt::ControlModifier));
    if (tool_ == ToolKind::Move) {
        moveTool_.setAllowBelowGround(event->modifiers().testFlag(Qt::ControlModifier));
        // Shift suspends the board to board snaps, so a board can be placed
        // over a snap target without being grabbed.
        moveTool_.setSuspendBoardSnap(event->modifiers().testFlag(Qt::ShiftModifier));
        // Alt turns the drag into copy-and-place. The prompt names the verb the
        // next click would use, so it is refreshed when the modifier changes.
        const bool copying = event->modifiers().testFlag(Qt::AltModifier);
        if (copying != moveTool_.copying()) {
            moveTool_.setCopyModifier(copying);
            emitToolStatus();
        }
    }
    if (tool_ == ToolKind::Rotate)
        rotateTool_.setCopyModifier(event->modifiers().testFlag(Qt::AltModifier));
    // Shift holds the line on the direction it was already following.
    if (tool_ == ToolKind::Line)
        lineTool_.setDirectionLock(event->modifiers().testFlag(Qt::ShiftModifier));

    hoverTool(event->position());

    QOpenGLWidget::mouseMoveEvent(event);
}

void Viewport::mouseReleaseEvent(QMouseEvent* event)
{
    WB_PROFILE_SCOPE("Viewport::mouseReleaseEvent");
    if (event->button() == Qt::LeftButton && walkingDrag_) {
        // The drag is over but Walk stays armed for the next step.
        walkingDrag_ = false;
        applyToolCursor();
        refreshHoverAtCursor(true);
        updateOverlay();
        emit viewChanged();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && orbitDrag_) {
        // The drag is over but Orbit stays armed for the next one.
        orbitDrag_ = false;
        applyToolCursor();
        refreshHoverAtCursor(true);
        updateOverlay();
        emit viewChanged();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && turningCamera_) {
        // The drag is over but Look Around stays armed for the next one, like
        // Orbit and Walk.
        turningCamera_ = false;
        applyToolCursor();
        refreshHoverAtCursor(true);
        updateOverlay();
        emit viewChanged();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && dimensionEdit_.active()) {
        const bool changed = dimensionEdit_.commit();
        if (changed) rebuildModel();
        applyToolCursor();
        updateHighlight();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    // A circle, polygon, arc or rectangle is usually drawn with a press, a drag
    // and a release, as well as with two clicks. The second press commits, but a
    // drag ends with the button coming up; without this the release left only
    // the preview on screen — a shape that looked drawn but had never become a
    // face. The rectangle was the worst of them: dragging across a face is how
    // most people draw one, and the face never appeared. The arc's end point
    // works the same way, so a drag sets the chord.
    const bool pointerDragged =
        (event->position() - toolPressPosition_).manhattanLength() > 4.0;
    const bool dragDrawnTool = tool_ == ToolKind::Circle || tool_ == ToolKind::Polygon ||
                               tool_ == ToolKind::Arc || tool_ == ToolKind::Rectangle;
    if (event->button() == Qt::LeftButton && pointerDragged && dragDrawnTool) {
        const wb::InferQuery query = inferQueryAt(event->position());
        bool changed = false;
        if (tool_ == ToolKind::Circle && circleTool_.hasCentre())
            changed = circleTool_.click(query);
        else if (tool_ == ToolKind::Polygon && polygonTool_.hasCentre())
            changed = polygonTool_.click(query);
        else if (tool_ == ToolKind::Arc && arcTool_.hasStart() && !arcTool_.hasEnd())
            changed = arcTool_.click(query);
        else if (tool_ == ToolKind::Rectangle && rectangleTool_.hasCorner())
            changed = rectangleTool_.click(query);
        if (changed) rebuildModel();
        updateHighlight();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    // A text click decides on release, like a selection: the second click has
    // already placed the far end of the line, and the box opens over it.
    if (event->button() == Qt::LeftButton && tool_ == ToolKind::Text && textAwaitingEditor_) {
        textAwaitingEditor_ = false;
        beginTextEditor();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && draggingScaleHandle_) {
        draggingScaleHandle_ = false;
        hoverSnap_ = wb::SnapHit{};
        snapLabelTimer_.stop();
        snapLabelVisible_ = false;
        if (scaleTool_.commitHandle()) rebuildModel();
        updateHighlight();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && erasing_ && tool_ == ToolKind::Eraser) {
        erasing_ = false;
        eraserStrokePath_.clear();
        if (eraserTool_.endStroke()) rebuildModel();
        updateHighlight();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && movingText_ >= 0) {
        movingText_ = -1;
        rebuildModel();
        updateHighlight();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && tool_ == ToolKind::Select && selecting_) {
        if (boxSelecting_) {
            applyBoxSelect(event->position());
        } else {
            // A label is drawn over the model it annotates, so its box and its
            // leader are picked before the face behind them.
            const int label = textLabelAt(event->position());
            const int dimension = label < 0 ? dimensionAt(event->position()) : -1;
            const int guideLabel =
                label < 0 && dimension < 0 ? guideLabelAt(event->position()) : -1;
            if (label >= 0) {
                // Labels belong to the model, not to a component, so picking one
                // is a click outside the edit like any other. Without this the
                // label was selected and the component stayed open.
                if (editComponent_ >= 0) endComponentEdit();
                if (selectTool_.selectText(label, boxAdditive_)) emit selectionChanged();
                updateHighlight();
                emitToolStatus();
            } else if (dimension >= 0) {
                // A dimension is drawn over the model the same way, and it also
                // belongs to no component.
                if (editComponent_ >= 0) endComponentEdit();
                if (selectTool_.selectDimension(dimension, boxAdditive_))
                    emit selectionChanged();
                updateHighlight();
                emitToolStatus();
            } else if (guideLabel >= 0) {
                if (editComponent_ >= 0) endComponentEdit();
                if (selectTool_.selectGuide(guideLabel, boxAdditive_))
                    emit selectionChanged();
                updateHighlight();
                emitToolStatus();
            } else {
                // Clicking another object leaves the component being edited, so
                // the click selects what it points at instead of passing through
                // geometry that only looked selectable.
                if (selectTargetOutsideComponent(event->position())) endComponentEdit();
                if (selectTool_.click(inferQueryAt(event->position()), boxAdditive_))
                    emit selectionChanged();
                updateHighlight();
                emitToolStatus();
            }
        }

        selecting_ = false;
        boxSelecting_ = false;
        updateOverlay();
        update();
        event->accept();
        return;
    }

    if (event->button() == Qt::MiddleButton && (orbiting_ || panning_)) {
        orbiting_ = false;
        panning_ = false;
        refreshHoverAtCursor(true);
        update();
        event->accept();
        return;
    }
    QOpenGLWidget::mouseReleaseEvent(event);
}

int Viewport::guideLabelAt(const QPointF& position) const
{
    if (document_.guides().empty()) return -1;
    const glm::dvec2 viewport = camera_.viewportSize();
    if (viewport.x <= 0.0 || viewport.y <= 0.0) return -1;
    const double scaleX = width() / viewport.x;
    const double scaleY = height() / viewport.y;
    const QFontMetrics metrics{font()};
    for (int index = 0; index < static_cast<int>(document_.guides().size()); ++index) {
        const wb::Segment& guide = document_.guides()[index];
        if (guide.dotted) continue;
        glm::dvec2 first;
        glm::dvec2 second;
        if (!camera_.project(guide.a, first) || !camera_.project(guide.b, second)) continue;
        const QPointF a(first.x * scaleX, first.y * scaleY);
        const QPointF b(second.x * scaleX, second.y * scaleY);
        if (std::hypot(b.x() - a.x(), b.y() - a.y()) < 14.0) continue;
        const QPointF midpoint = (a + b) * 0.5;
        const QString label =
            QString::fromStdString(wb::formatLength(glm::distance(guide.a, guide.b), unit_));
        const QRectF box = metrics.boundingRect(label).adjusted(-8.0, -5.0, 8.0, 5.0);
        const QRectF around(midpoint.x() + box.x(), midpoint.y() + box.y(), box.width(),
                            box.height());
        if (around.contains(position)) return index;
    }
    return -1;
}

int Viewport::dimensionAt(const QPointF& position) const
{
    if (document_.dimensions().empty()) return -1;
    const glm::dvec2 viewport = camera_.viewportSize();
    if (viewport.x <= 0.0 || viewport.y <= 0.0) return -1;
    const double scaleX = width() / viewport.x;
    const double scaleY = height() / viewport.y;

    // The value is part of the annotation: clicking the number picks the
    // dimension even where its box stands off the line, so the text the user
    // reads is the target they would aim at.
    const QFontMetrics metrics{font()};
    for (int index = 0; index < static_cast<int>(document_.dimensions().size()); ++index) {
        const wb::Dimension& dimension = document_.dimensions()[index];
        glm::dvec2 first;
        glm::dvec2 second;
        if (!camera_.project(dimension.a + dimension.offset, first) ||
            !camera_.project(dimension.b + dimension.offset, second))
            continue;
        const QPointF a(first.x * scaleX, first.y * scaleY);
        const QPointF b(second.x * scaleX, second.y * scaleY);
        if (std::hypot(b.x() - a.x(), b.y() - a.y()) < 14.0) continue;
        const QString label =
            QString::fromStdString(wb::formatLength(dimension.length(), unit_));
        const QRectF box = metrics.boundingRect(label).adjusted(-5.0, -3.0, 5.0, 3.0);
        const QPolygonF value =
            dimensionLabelQuad((a + b) * 0.5, dimensionLabelAngle(a, b), box);
        if (value.containsPoint(position, Qt::OddEvenFill)) return index;
    }

    return wb::pickDimension(document_.dimensions(), camera_,
                             glm::dvec2(position.x() / scaleX, position.y() / scaleY), 12.0);
}

Viewport::DimensionGrip Viewport::dimensionGripAt(const QPointF& position) const
{
    DimensionGrip grip;
    if (tool_ != ToolKind::Select) return grip;
    const std::vector<int>& selected = document_.selection().dimensions;
    if (selected.empty()) return grip;

    const glm::dvec2 viewport = camera_.viewportSize();
    if (viewport.x <= 0.0 || viewport.y <= 0.0) return grip;
    const double scaleX = width() / viewport.x;
    const double scaleY = height() / viewport.y;

    double best = 8.0;
    for (int index : selected) {
        if (index < 0 || index >= static_cast<int>(document_.dimensions().size())) continue;
        const wb::Dimension& dimension = document_.dimensions()[index];
        glm::dvec2 anchorA;
        glm::dvec2 anchorB;
        glm::dvec2 lineA;
        glm::dvec2 lineB;
        if (!camera_.project(dimension.a, anchorA) ||
            !camera_.project(dimension.b, anchorB) ||
            !camera_.project(dimension.a + dimension.offset, lineA) ||
            !camera_.project(dimension.b + dimension.offset, lineB))
            continue;

        const QPointF a(anchorA.x * scaleX, anchorA.y * scaleY);
        const QPointF b(anchorB.x * scaleX, anchorB.y * scaleY);
        const QPointF liftedA(lineA.x * scaleX, lineA.y * scaleY);
        const QPointF liftedB(lineB.x * scaleX, lineB.y * scaleY);

        const std::pair<QPointF, wb::DimensionEditTool::Part> grips[] = {
            {a, wb::DimensionEditTool::Part::AnchorA},
            {b, wb::DimensionEditTool::Part::AnchorB},
            {(liftedA + liftedB) * 0.5, wb::DimensionEditTool::Part::Line}};
        for (const auto& gripPoint : grips) {
            const double distance =
                std::hypot(position.x() - gripPoint.first.x(), position.y() - gripPoint.first.y());
            if (distance > best) continue;
            best = distance;
            grip.index = index;
            grip.part = gripPoint.second;
        }

        // The whole dimension line is a grab as well, so a selected dimension
        // can be pulled anywhere along it rather than only by its middle tick.
        const QPointF span = liftedB - liftedA;
        const double lengthSquared = QPointF::dotProduct(span, span);
        double t = 0.0;
        if (lengthSquared > 0.0)
            t = QPointF::dotProduct(position - liftedA, span) / lengthSquared;
        t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
        const QPointF nearest = liftedA + span * t;
        const double lineDistance =
            std::hypot(position.x() - nearest.x(), position.y() - nearest.y());
        if (lineDistance <= 6.0 && lineDistance < best) {
            best = lineDistance;
            grip.index = index;
            grip.part = wb::DimensionEditTool::Part::Line;
        }
    }
    return grip;
}

int Viewport::textLabelAt(const QPointF& position) const
{
    if (document_.texts().empty()) return -1;
    const glm::dvec2 viewport = camera_.viewportSize();
    if (viewport.x <= 0.0 || viewport.y <= 0.0) return -1;
    const double scaleX = width() / viewport.x;
    const double scaleY = height() / viewport.y;
    const QFontMetrics metrics{QFont()};

    for (int index = 0; index < static_cast<int>(document_.texts().size()); ++index) {
        const wb::TextLabel& label = document_.texts()[index];
        glm::dvec2 projected;
        if (!camera_.project(label.position, projected)) continue;
        const QPointF point(projected.x * scaleX, projected.y * scaleY);
        const QString text = QString::fromStdString(label.text);
        const QRectF box = metrics.boundingRect(text)
                               .translated(point.x() + 12.0, point.y() - 10.0)
                               .adjusted(-6.0, -4.0, 6.0, 4.0);
        if (box.contains(position)) return index;

        // The leader counts as part of the label, so clicking the dotted line
        // picks the same label as clicking its box.
        if (!label.hasLeader) continue;
        glm::dvec2 anchorProjected;
        if (!camera_.project(label.anchor, anchorProjected)) continue;
        const QPointF start(anchorProjected.x * scaleX, anchorProjected.y * scaleY);
        const QPointF end = textLeaderEnd(box.adjusted(2.0, 2.0, -2.0, -2.0), start);
        const QPointF direction = end - start;
        const double lengthSquared = QPointF::dotProduct(direction, direction);
        double t = 0.0;
        if (lengthSquared > 0.0) {
            t = QPointF::dotProduct(position - start, direction) / lengthSquared;
            t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
        }
        const QPointF nearest = start + direction * t;
        if (std::hypot(position.x() - nearest.x(), position.y() - nearest.y()) <= 6.0)
            return index;
    }
    return -1;
}

std::vector<Viewport::ScaleHandle> Viewport::buildScaleHandles() const
{
    std::vector<ScaleHandle> handles;
    if (tool_ != ToolKind::Scale) return handles;

    const std::vector<int>& moving = scaleTool_.movingVertices();
    const std::vector<int>& lines = scaleTool_.segments();
    const std::vector<int>& instances = scaleTool_.instances();
    if (moving.empty() && lines.empty() && instances.empty()) return handles;

    wb::Vec3 minimum(std::numeric_limits<double>::max());
    wb::Vec3 maximum(-std::numeric_limits<double>::max());
    const auto include = [&minimum, &maximum](const wb::Vec3& position) {
        for (int axis = 0; axis < 3; ++axis) {
            minimum[axis] = std::min(minimum[axis], position[axis]);
            maximum[axis] = std::max(maximum[axis], position[axis]);
        }
    };
    for (int vertex : moving) {
        if (vertex < 0 || vertex >= document_.mesh().vertexCount()) continue;
        include(document_.mesh().vertices()[vertex].position);
    }
    for (int index : lines) {
        if (index < 0 || index >= static_cast<int>(document_.looseEdges().size())) continue;
        include(document_.looseEdges()[index].a);
        include(document_.looseEdges()[index].b);
    }
    // Linked placements have no moving mesh vertices: their box is the world
    // extent of the transformed definition outline.
    if (!instances.empty()) {
        const std::vector<wb::Vec3>& boundary = scaleTool_.boundary();
        for (const wb::Vec3& point : boundary) include(point);
    }

    const wb::Vec3 centre = (minimum + maximum) * 0.5;
    for (int axis = 0; axis < 3; ++axis) {
        if (maximum[axis] - minimum[axis] <= 1e-9) continue;
        for (int sign = -1; sign <= 1; sign += 2) {
            ScaleHandle handle;
            handle.axis = axis;
            handle.position = centre;
            handle.position[axis] = sign > 0 ? maximum[axis] : minimum[axis];
            handle.pivot = centre;
            handle.pivot[axis] = sign > 0 ? minimum[axis] : maximum[axis];
            handles.push_back(handle);
        }
    }
    return handles;
}

int Viewport::scaleHandleAt(const QPointF& position) const
{
    const std::vector<ScaleHandle> handles = buildScaleHandles();
    const glm::dvec2 viewport = camera_.viewportSize();
    if (viewport.x <= 0.0 || viewport.y <= 0.0) return -1;
    const double scaleX = width() / viewport.x;
    const double scaleY = height() / viewport.y;

    int best = -1;
    double bestDistance = 9.0;
    for (int index = 0; index < static_cast<int>(handles.size()); ++index) {
        glm::dvec2 projected;
        if (!camera_.project(handles[index].position, projected)) continue;
        const QPointF point(projected.x * scaleX, projected.y * scaleY);
        const double distance = QLineF(point, position).length();
        if (distance <= bestDistance) {
            bestDistance = distance;
            best = index;
        }
    }
    return best;
}

void Viewport::contextMenuEvent(QContextMenuEvent* event)
{
    // The press that ended a tool was a cancel; the menu event that follows it
    // must not open the quick tools over the canvas the cancel just cleared.
    if (suppressContextMenu_) {
        suppressContextMenu_ = false;
        event->accept();
        return;
    }

    cursorPosition_ = event->pos();
    hasCursor_ = true;

    const wb::InferQuery query = inferQueryAt(event->pos());
    const wb::Selection& current = document_.selection();
    const auto contains = [](const std::vector<int>& values, int value) {
        return std::find(values.begin(), values.end(), value) != values.end();
    };

    // Prefer a selected entity under the pointer over a more specific but
    // unselected vertex/edge hit. This keeps a multi-selection intact when the
    // user right-clicks one of its corners or boundary edges.
    wb::SelectionKind kind = wb::SelectionKind::None;
    int index = -1;
    // The picks below bypass the selection tool, so the same "a face hides what
    // is behind it" rule is applied here.
    const auto hidden = [this](const wb::Vec3& point) {
        return !xray_ && wb::hiddenBehindFaces(document_.mesh(), camera_, point);
    };
    int vertexHit = wb::pickVertex(document_.mesh(), camera_, query.screen,
                                   query.tolerancePixels);
    if (vertexHit >= 0 && hidden(document_.mesh().vertices()[vertexHit].position))
        vertexHit = -1;
    int edgeHit = wb::pickEdge(document_.mesh(), camera_, query.screen,
                               query.tolerancePixels);
    if (edgeHit >= 0 && hidden(wb::closestPointOnHalfEdge(document_.mesh(), camera_, edgeHit,
                                                         query.screen)))
        edgeHit = -1;
    int segmentHit = -1;
    if (query.segments) {
        segmentHit = wb::pickSegment(*query.segments, camera_, query.screen,
                                     query.tolerancePixels);
        if (segmentHit >= 0 &&
            hidden(wb::closestPointOnSegment((*query.segments)[segmentHit], camera_,
                                             query.screen)))
            segmentHit = -1;
    }
    const int faceHit = wb::pickFace(document_.mesh(), camera_, query.screen);
    // The pointer's own pick, so the menu agrees with what a click would take.
    selectTool_.hover(query);
    const wb::SelectionKind hoveredKind = selectTool_.hoveredKind();
    const int hoveredIndex = hoveredKind == wb::SelectionKind::Face
                                 ? selectTool_.hoveredFace()
                             : hoveredKind == wb::SelectionKind::Edge
                                 ? selectTool_.hoveredEdge()
                             : hoveredKind == wb::SelectionKind::Point
                                 ? selectTool_.hoveredPoint()
                             : hoveredKind == wb::SelectionKind::Segment
                                 ? selectTool_.hoveredSegment()
                             : hoveredKind == wb::SelectionKind::Instance
                                 ? selectTool_.hoveredInstance()
                                 : selectTool_.hoveredVertex();
    // A point is a dot drawn on top of everything, so a point already in the
    // selection wins over the edge or vertex underneath it. Without this, Delete
    // on a selected point lying on an edge removed the edge instead.
    if (hoveredKind == wb::SelectionKind::Point && contains(current.points, hoveredIndex)) {
        kind = wb::SelectionKind::Point;
        index = hoveredIndex;
    } else if (contains(current.vertices, vertexHit)) {
        kind = wb::SelectionKind::Vertex;
        index = vertexHit;
    } else if (contains(current.edges, edgeHit)) {
        kind = wb::SelectionKind::Edge;
        index = edgeHit;
    } else if (contains(current.faces, faceHit)) {
        kind = wb::SelectionKind::Face;
        index = faceHit;
    } else if (contains(current.segments, segmentHit)) {
        kind = wb::SelectionKind::Segment;
        index = segmentHit;
    } else {
        kind = hoveredKind;
        index = hoveredIndex;
    }
    // A face inside a component offers to open that component for editing,
    // instead of offering to make a new one out of it; a linked placement
    // offers the same edit through its copy, which edits the shared definition.
    int componentHere = -1;
    if (kind == wb::SelectionKind::Face && index >= 0)
        componentHere = document_.componentIdForFace(index);
    else if (kind == wb::SelectionKind::Instance && index >= 0) {
        const wb::ComponentInstance* instance = document_.componentInstance(index);
        if (instance && !instance->baseOccurrence) componentHere = instance->componentId;
    }
    const bool hasTarget = kind != wb::SelectionKind::None && index >= 0;
    const bool targetSelected = hasTarget &&
                                ((kind == wb::SelectionKind::Face &&
                                  contains(current.faces, index)) ||
                                 (kind == wb::SelectionKind::Edge &&
                                  contains(current.edges, index)) ||
                                 (kind == wb::SelectionKind::Vertex &&
                                  contains(current.vertices, index)) ||
                                 (kind == wb::SelectionKind::Point &&
                                  contains(current.points, index)) ||
                                 (kind == wb::SelectionKind::Segment &&
                                  contains(current.segments, index)) ||
                                 (kind == wb::SelectionKind::Instance &&
                                  contains(current.instances, index)));
    if (hasTarget) {
        if (!targetSelected) {
            if (selectTool_.click(query, false)) emit selectionChanged();
            updateHighlight();
            updateOverlay();
            emitToolStatus();
        }
    }

    const int labelHit = textLabelAt(event->pos());
    // An empty patch of canvas has no actions of its own, so it offers the tools
    // a user reaches for next, as a row of icons. The shell builds that row from
    // its own actions, so it and the palette cannot disagree about a tool.
    if (!hasTarget && labelHit < 0 && editComponent_ < 0 && document_.selection().empty()) {
        emit emptyContextMenuRequested(event->globalPos());
        event->accept();
        return;
    }

    QMenu menu(this);
    if (editComponent_ >= 0) {
        QAction* finish = menu.addAction(tr("Finish Component Edit"));
        connect(finish, &QAction::triggered, this, &Viewport::endComponentEdit);
        menu.addSeparator();
    }
    if (labelHit >= 0) {
        QAction* editLabel = menu.addAction(tr("Edit Label…"));
        connect(editLabel, &QAction::triggered, this,
                [this, labelHit] { beginTextEditor(labelHit); });
        QAction* deleteLabel = menu.addAction(tr("Delete Label"));
        connect(deleteLabel, &QAction::triggered, this, [this, labelHit] {
            if (document_.eraseText(labelHit)) rebuildModel();
        });
        menu.addSeparator();
    }
    // A full circular face offers Drill: it cuts straight through the solid
    // behind it. A face or rim with a free opening offers Fill Opening to put
    // the missing face back, such as after deleting an extruded cylinder.
    const auto faceIsFullCircle = [this](int face) {
        const wb::Mesh& mesh = document_.mesh();
        if (face < 0 || face >= mesh.faceCount() || mesh.faceHasHoles(face)) return false;
        const int start = mesh.faces()[face].halfEdge;
        if (start < 0) return false;
        const std::vector<int> loop = mesh.faceLoop(face);
        if (!wb::faceBoundaryIsClosedCurve(mesh, face)) return false;
        // Drill cuts through the material behind a shape drawn inside a
        // larger face or at the floor of a recess. Every rim edge needs a
        // neighbour, and a neighbour that is not coplanar (a recess wall) must
        // rise from the rim, never drop below it into the solid: a cylinder
        // cap has its walls below it, so it has nothing Drill can cut.
        const wb::Vec3 normal = mesh.faceNormal(face);
        const wb::Vec3 origin = mesh.vertices()[loop.front()].position;
        int halfEdge = start;
        for (std::size_t guard = 0; guard <= mesh.halfEdgeCount(); ++guard) {
            const int twin = mesh.halfEdges()[halfEdge].twin;
            if (twin < 0) return false;
            const int neighbour = mesh.halfEdges()[twin].face;
            if (neighbour < 0 || neighbour >= mesh.faceCount()) return false;
            if (glm::dot(normal, mesh.faceNormal(neighbour)) < 1.0 - 1e-6) {
                if (glm::dot(mesh.faceCenter(neighbour) - origin, normal) < -1e-7)
                    return false;
            }
            halfEdge = mesh.halfEdges()[halfEdge].next;
            if (halfEdge < 0) return false;
            if (halfEdge == start) return true;
        }
        return false;
    };
    const auto openHoleFaceOnEdge = [this](int edge) {
        const wb::Mesh& mesh = document_.mesh();
        if (edge < 0 || edge >= mesh.halfEdgeCount()) return -1;
        const int twin = mesh.halfEdges()[edge].twin;
        const int sides[2] = {mesh.halfEdges()[edge].face,
                              twin >= 0 ? mesh.halfEdges()[twin].face : -1};
        for (int face : sides) {
            if (face < 0 || face >= mesh.faceCount() || !document_.faceHasFreeOpening(face))
                continue;
            for (int start : mesh.faces()[face].holes) {
                if (start < 0 || start >= mesh.halfEdgeCount()) continue;
                int halfEdge = start;
                for (int guard = 0; guard <= mesh.halfEdgeCount(); ++guard) {
                    if (halfEdge == edge || mesh.halfEdges()[halfEdge].twin == edge) return face;
                    halfEdge = mesh.halfEdges()[halfEdge].next;
                    if (halfEdge < 0 || halfEdge == start) break;
                }
            }
        }
        return -1;
    };

    if (hasTarget) {
        const std::size_t count = kind == wb::SelectionKind::Face
                                      ? current.faces.size()
                                      : kind == wb::SelectionKind::Edge ? current.edges.size()
                                      : kind == wb::SelectionKind::Point ? current.points.size()
                                      : kind == wb::SelectionKind::Segment ? current.segments.size()
                                      : kind == wb::SelectionKind::Instance ? current.instances.size()
                                                                         : current.vertices.size();
        const QString label =
            kind == wb::SelectionKind::Face
                ? (count > 1 ? tr("%1 faces selected").arg(count) : tr("Face selected"))
                : kind == wb::SelectionKind::Edge
                      ? (count > 1 ? tr("%1 edges selected").arg(count)
                                   : tr("Edge selected"))
                : kind == wb::SelectionKind::Point
                      ? (count > 1 ? tr("%1 points selected").arg(count)
                                   : tr("Point selected"))
                : kind == wb::SelectionKind::Segment
                      ? (count > 1 ? tr("%1 drawn lines selected").arg(count)
                                   : tr("Drawn line selected"))
                : kind == wb::SelectionKind::Instance
                      ? (count > 1 ? tr("%1 linked placements selected").arg(count)
                                   : tr("Linked placement selected"))
                      : (count > 1 ? tr("%1 vertices selected").arg(count)
                                   : tr("Vertex selected"));
        QAction* target = menu.addAction(label);
        target->setEnabled(false);
        menu.addSeparator();
    }

    if (hasTarget || !document_.selection().empty()) {
        // A full circular face leads with Drill: it is the action the user
        // most often wants on a circle, before the editing commands.
        if (kind == wb::SelectionKind::Face && faceIsFullCircle(index)) {
            QAction* drillAction = menu.addAction(tr("Drill"));
            connect(drillAction, &QAction::triggered, this, [this, index] {
                if (document_.drillFace(index) >= 0) {
                    rebuildModel();
                    updateOverlay();
                    emitToolStatus();
                    update();
                }
            });
            menu.addSeparator();
        }

        if (!document_.selection().faces.empty()) {
            QAction* copyAction = menu.addAction(tr("Copy"));
            connect(copyAction, &QAction::triggered, this, [this] {
                copySelection();
                // The paste item is enabled from the clipboard, and this menu is
                // already built, so tell the shell to refresh its own actions.
                emit selectionChanged();
            });
        }

        // Paste is offered even with nothing selected: the copy to paste may be
        // the one the user made a moment ago.
        QAction* pasteAction = menu.addAction(tr("Paste"));
        pasteAction->setEnabled(!document_.clipboardEmpty());
        connect(pasteAction, &QAction::triggered, this, [this] { pasteClipboard(); });

        QAction* deleteAction = menu.addAction(tr("Delete"));
        connect(deleteAction, &QAction::triggered, this, [this] {
            deleteSelection();
        });

        // Soften what the selection holds, not only what the cursor is over: a
        // box over a solid takes its faces and their edges together, so the
        // entry has to stay available while a face is the thing under the
        // pointer. An edge already in the wanted state is skipped, so softening
        // a whole figure that has one edge softened softens only the rest.
        if (!document_.selection().edges.empty()) {
            // Soften: the edge stops being drawn and the shading is averaged
            // across it, so the facets of a curve read as one surface. Harden
            // puts the line and the flat shading back. Both act on the whole
            // edge selection as one undo step.
            QAction* softenAction = menu.addAction(tr("Soften Edges"));
            connect(softenAction, &QAction::triggered, this, [this] {
                if (document_.setEdgeSmoothing(document_.selection().edges, true))
                    rebuildModel();
            });
            QAction* hardenAction = menu.addAction(tr("Harden Edges"));
            connect(hardenAction, &QAction::triggered, this, [this] {
                if (document_.setEdgeSmoothing(document_.selection().edges, false))
                    rebuildModel();
            });
        }

        if (kind == wb::SelectionKind::Face) {
            if (document_.faceHasFreeOpening(index)) {
                QAction* fillAction = menu.addAction(tr("Fill Opening"));
                connect(fillAction, &QAction::triggered, this, [this, index] {
                    if (document_.fillOpenings(index) >= 0) {
                        rebuildModel();
                        updateOverlay();
                        emitToolStatus();
                        update();
                    }
                });
            }

        }

        if (kind == wb::SelectionKind::Edge) {
            const int fillFace = openHoleFaceOnEdge(index);
            if (fillFace >= 0) {
                QAction* fillAction = menu.addAction(tr("Fill Opening"));
                connect(fillAction, &QAction::triggered, this, [this, fillFace] {
                    if (document_.fillOpenings(fillFace) >= 0) {
                        rebuildModel();
                        updateOverlay();
                        emitToolStatus();
                        update();
                    }
                });
            }
        }

        if (!document_.selection().instances.empty()) {
            QAction* hideAction = menu.addAction(tr("Hide"));
            connect(hideAction, &QAction::triggered, this, [this] {
                if (!document_.hideComponentInstances(document_.selection().instances)) return;
                document_.selection().clear();
                rebuildModel();
                updateOverlay();
                emitToolStatus();
                update();
            });
        }

        if (kind == wb::SelectionKind::Instance && index >= 0) {
            QAction* uniqueAction = menu.addAction(tr("Make Unique"));
            connect(uniqueAction, &QAction::triggered, this, [this, index] {
                if (document_.makeComponentInstanceUnique(index)) {
                    rebuildModel();
                    updateOverlay();
                    emitToolStatus();
                    update();
                }
            });
        }

        QAction* clearAction = menu.addAction(tr("Clear Selection"));
        connect(clearAction, &QAction::triggered, this, [this] { cancelTool(); });

        if (componentHere >= 0) {
            const QString name = QString::fromStdString(document_.componentName(componentHere));
            QAction* editComponent =
                menu.addAction(tr("Edit Component “%1”").arg(name));
            connect(editComponent, &QAction::triggered, this,
                    [this, componentHere] { beginComponentEdit(componentHere); });
        } else if (!document_.selection().faces.empty()) {
            QAction* groupAction = menu.addAction(tr("Make Group"));
            connect(groupAction, &QAction::triggered, this,
                    &Viewport::makeGroupRequested);
            QAction* componentAction = menu.addAction(tr("Make Component…"));
            connect(componentAction, &QAction::triggered, this,
                    &Viewport::makeComponentRequested);
        }
    } else {
        QAction* clearAction = menu.addAction(tr("Clear Selection"));
        clearAction->setEnabled(!document_.selection().empty());
        connect(clearAction, &QAction::triggered, this, [this] { cancelTool(); });
    }

    appendCanvasCommands(&menu);

    menu.exec(event->globalPos());
    event->accept();
}

void Viewport::appendCanvasCommands(QMenu* menu)
{
    menu->addSeparator();
    QAction* zoomAction = menu->addAction(tr("Zoom Extents"));
    connect(zoomAction, &QAction::triggered, this, &Viewport::zoomExtents);
    QAction* resetAction = menu->addAction(tr("Reset View"));
    connect(resetAction, &QAction::triggered, this, [this] {
        camera_.reset();
        refreshView();
    });
    QAction* unhideAction = menu->addAction(tr("Unhide All"));
    connect(unhideAction, &QAction::triggered, this, [this] {
        if (!document_.unhideAll()) return;
        rebuildModel();
        updateOverlay();
        emitToolStatus();
        update();
    });
    QAction* collectionsAction = menu->addAction(tr("Groups & Components…"));
    connect(collectionsAction, &QAction::triggered, this, &Viewport::collectionsRequested);
}

void Viewport::mouseDoubleClickEvent(QMouseEvent* event)
{
    // Zoom to the face under the cursor without changing the view direction.
    // Drawing tools keep their own double-click behaviour, and the pointer
    // tools use it as a shortcut for "frame this face".
    if (event->button() == Qt::LeftButton && !orbitTool_ && !lookingAround_ && !walking_ &&
        (tool_ == ToolKind::None || tool_ == ToolKind::Select)) {
        // A label sits on top of the face it annotates, so edit it first: the
        // same field the label was typed into opens over it, carrying the text.
        const int labelHit = textLabelAt(event->position());
        if (labelHit >= 0) {
            beginTextEditor(labelHit);
            event->accept();
            return;
        }

        const wb::InferQuery query = inferQueryAt(event->position());
        const int face = wb::pickFace(document_.mesh(), camera_, query.screen);
        if (face >= 0) {
            const std::vector<int> loop = document_.mesh().faceLoop(face);
            if (!loop.empty()) {
                glm::dvec3 centre(0.0);
                for (int vertex : loop)
                    centre += document_.mesh().vertices()[vertex].position;
                centre /= static_cast<double>(loop.size());

                double radius = 0.0;
                for (int vertex : loop) {
                    radius = std::max(radius, glm::length(
                                                  document_.mesh().vertices()[vertex].position -
                                                  centre));
                }

                camera_.focus(centre, radius);
                refreshView();
                event->accept();
                return;
            }
        }
    }

    QOpenGLWidget::mouseDoubleClickEvent(event);
}

void Viewport::wheelEvent(QWheelEvent* event)
{
    WB_PROFILE_SCOPE("Viewport::wheelEvent");
    const QPointF pos = event->position();
    const glm::dvec2 viewport = camera_.viewportSize();
    const double sx = viewport.x / std::max(1.0, static_cast<double>(width()));
    const double sy = viewport.y / std::max(1.0, static_cast<double>(height()));

    // A touchpad's scroll is a stream of small samples, not wheel notches. A
    // whole notch still counts as a wheel even when Touchpad is the selected
    // device, so a mouse plugged into a laptop keeps its wheel.
    const QPoint angle = event->angleDelta();
    const bool wholeNotch = (angle.y() != 0 || angle.x() != 0) &&
                            angle.y() % 120 == 0 && angle.x() % 120 == 0;
    const bool fineAngle = angle.x() % 120 != 0 || angle.y() % 120 != 0;
    const bool touchpadSwipe = pointerDevice_ == PointerDevice::Touchpad && !wholeNotch;

    // Over a joint face the modifiers size the joint instead of moving the
    // view: Shift changes the width and Ctrl the depth, one millimetre a notch,
    // so a joint can be fitted without leaving the board for the card. The
    // preview, its readouts and the card all follow through setJointDimensions.
    // On a touchpad Shift and Ctrl belong to the camera gestures (pan, orbit
    // and zoom), so there Alt (Option) does the sizing instead: Alt + swipe
    // changes the width or the socket count and Alt + Ctrl + swipe the depth.
    // A wheel keeps Shift and Ctrl. On macOS Qt reports the Control key as
    // MetaModifier and Command as ControlModifier, so both count as Ctrl here.
    const Qt::KeyboardModifiers modifiers = event->modifiers();
    const bool ctrlDown = modifiers.testFlag(Qt::ControlModifier) ||
                          modifiers.testFlag(Qt::MetaModifier);
    const bool jointSizing =
        tool_ == ToolKind::Joint && jointTool_.hasFace() &&
        (touchpadSwipe ? modifiers.testFlag(Qt::AltModifier)
                       : modifiers.testFlag(Qt::ShiftModifier) || ctrlDown);
    if (!jointSizing) {
        jointSizeRemainder_ = 0.0;
        jointSizeMode_ = 0;
    }
    if (jointSizing) {
        const bool sizingWidth =
            touchpadSwipe ? !ctrlDown : modifiers.testFlag(Qt::ShiftModifier);
        const int sizingMode =
            !sizingWidth ? 1
            : jointTool_.patternMode() ? (jointTool_.fitEvenly() ? 2 : 3)
                                       : 4;
        if (sizingMode != jointSizeMode_) {
            jointSizeRemainder_ = 0.0;
            jointSizeMode_ = sizingMode;
        }
        if (event->phase() == Qt::ScrollBegin) jointSizeRemainder_ = 0.0;
        double notches = 0.0;
        double deltaNotches = 0.0;
        if (touchpadSwipe) {
            QPointF swipe = event->pixelDelta();
            if (swipe.isNull())
                swipe = fineAngle ? QPointF(angle)
                                  : QPointF(angle) * (kSwipePixelsPerNotch / 120.0);
            if (swipe.isNull()) {
                if (event->phase() == Qt::ScrollEnd) jointSizeRemainder_ = 0.0;
                event->accept();
                return;
            }
            // With Shift held, Qt on macOS may move the scroll to the x axis.
            deltaNotches =
                (swipe.y() != 0.0 ? swipe.y() : swipe.x()) / kSwipePixelsPerNotch;
        } else {
            if (angle.y() != 0)
                deltaNotches = static_cast<double>(angle.y()) / 120.0;
            else if (angle.x() != 0)
                deltaNotches = static_cast<double>(angle.x()) / 120.0;
            else {
                const QPointF pixels = event->pixelDelta();
                deltaNotches =
                    (pixels.y() != 0.0 ? pixels.y() : pixels.x()) / kSwipePixelsPerNotch;
            }
            if (deltaNotches == 0.0) {
                event->ignore();
                return;
            }
        }
        // Partial touchpad swipes and fine wheel angles arrive as a stream.
        // Keep the leftover so sizing moves in whole millimetres, the precision
        // the Joints card shows: a hidden fraction under the rounded card value
        // fails a corner-joint snap that checks the board's exact thickness.
        jointSizeRemainder_ += deltaNotches;
        const double steps = std::trunc(jointSizeRemainder_);
        jointSizeRemainder_ -= steps;
        if (event->phase() == Qt::ScrollEnd) jointSizeRemainder_ = 0.0;
        if (steps == 0.0) {
            event->accept();
            return;
        }
        notches = steps;
        constexpr double kMillimetre = 0.001;
        const double change = notches * kMillimetre;
        if (sizingWidth) {
            if (jointTool_.patternMode()) {
                // A repeated pattern's size is its socket count while it fits
                // evenly, or its finger and gap widths when they are set by
                // hand; the single-cut width is not used there.
                if (jointTool_.fitEvenly()) {
                    const int direction = notches > 0.0 ? 1 : -1;
                    const int amount =
                        std::max(1, static_cast<int>(std::lround(std::abs(notches))));
                    const int count =
                        std::clamp(jointTool_.patternCount() + direction * amount, 1, 40);
                    setJointPatternSettings(count, jointTool_.tailWidth(),
                                            jointTool_.pinWidth(),
                                            jointTool_.angleDegrees(), jointTool_.depth(),
                                            jointTool_.fitEvenly());
                } else {
                    const double tail =
                        std::max(kMillimetre, jointTool_.tailWidth() + change);
                    const double pin = std::max(kMillimetre, jointTool_.pinWidth() + change);
                    setJointPatternSettings(jointTool_.patternCount(), tail, pin,
                                            jointTool_.angleDegrees(), jointTool_.depth(),
                                            jointTool_.fitEvenly());
                }
            } else {
                double width = jointTool_.width() + change;
                if (width < kMillimetre) {
                    // A half lap's zero width means "half the face": scrolling
                    // below the smallest real width returns to it, while the
                    // other presets stop at 1 mm rather than asking for
                    // nothing. Starting from Half, a scroll up gives a real
                    // 1 mm width instead.
                    width = jointPreset() == wb::JointPreset::HalfLap ? 0.0 : kMillimetre;
                }
                setJointDimensions(width, jointTool_.depth());
            }
        } else {
            const double depth = std::max(kMillimetre, jointTool_.depth() + change);
            if (jointTool_.patternMode()) {
                setJointPatternSettings(jointTool_.patternCount(), jointTool_.tailWidth(),
                                        jointTool_.pinWidth(), jointTool_.angleDegrees(), depth,
                                        jointTool_.fitEvenly());
            } else {
                setJointDimensions(jointTool_.width(), depth);
            }
        }
        event->accept();
        return;
    }

    // A touchpad's two-finger swipe is the gesture Preferences maps to orbit,
    // pan or zoom. It arrives as a stream of small samples rather than wheel
    // notches, one gesture making dozens of events, so kSwipePixelsPerNotch
    // stands in for one notch and lets the view follow the fingers. Shift and
    // Ctrl take the other two motions: Shift is orbit unless orbit is the base
    // (then pan), and Ctrl is whichever of the three is left over, so all of
    // them stay reachable without leaving the pad.
    //
    // The device choice is the whole rule, with no attempt to tell a pad's
    // stream from a wheel by the shape of its deltas: the two are not reliably
    // distinguishable, and guessing wrong turned the wheel into a gesture. A
    // mouse, which may report notches, fine deltas or only pixels, zooms. A
    // whole notch zooms even with Touchpad selected, so a laptop with a mouse
    // plugged in keeps its wheel.
    if (touchpadSwipe) {
        QPointF swipe = event->pixelDelta();
        if (swipe.isNull())
            swipe = fineAngle ? QPointF(angle)
                              : QPointF(angle) * (kSwipePixelsPerNotch / 120.0);
        if (swipe.isNull()) {
            event->ignore();
            return;
        }
        cursorPosition_ = pos;
        hasCursor_ = true;

        // Shift and Ctrl each take one of the two motions the base is not, which
        // leaves every swipe, Shift + swipe and Ctrl + swipe doing a different
        // thing whatever the base is.
        SwipeAction shiftAction = SwipeAction::Orbit;
        SwipeAction ctrlAction = SwipeAction::Pan;
        if (swipeAction_ == SwipeAction::Orbit) {
            shiftAction = SwipeAction::Pan;
            ctrlAction = SwipeAction::Zoom;
        } else if (swipeAction_ == SwipeAction::Pan) {
            ctrlAction = SwipeAction::Zoom;
        }

        SwipeAction action = swipeAction_;
        if (event->modifiers().testFlag(Qt::ShiftModifier))
            action = shiftAction;
        else if (event->modifiers().testFlag(Qt::ControlModifier))
            action = ctrlAction;

        // The swipe moves the view the way a middle-drag of the same length
        // would: the wheel's positive y is a scroll up, and a drag up is
        // negative, so the two axes are turned round together.
        const double dx = swipe.x() * sx;
        const double dy = -swipe.y() * sy;

        switch (action) {
        case SwipeAction::Orbit:
            camera_.orbit(dx, dy);
            break;
        case SwipeAction::Pan: {
            wb::Vec3 preview;
            const bool anchorPan =
                tool_ == ToolKind::PushPull && pushPullTool_.previewPoint(&preview);
            camera_.pan(dx, dy, anchorPan ? &preview : nullptr);
            break;
        }
        case SwipeAction::Zoom: {
            glm::dvec3 anchor;
            const bool hasAnchor = zoomAnchorAt(pos, anchor);
            // Both axes are turned into camera pixels first, like the pan and
            // the orbit above, so a scaled display does not zoom at a
            // different rate from the way it slides.
            camera_.zoom(swipe.y() * sy / kSwipePixelsPerNotch,
                         glm::dvec2(pos.x() * sx, pos.y() * sy),
                         hasAnchor ? &anchor : nullptr);
            break;
        }
        }

        // The stored snap was inferred for the old view. Recompute it here
        // instead of waiting for the next mouse move; the markers are also
        // resized for the new scale. A swipe moves the pointer's view, not the
        // tool's drag, so Push/Pull treats it as a camera gesture.
        refreshHoverAtCursor(true);
        emit viewChanged();
        update();
        event->accept();
        return;
    }

    // A mouse wheel reports notches, and a pixel-only scroll is not one: it is
    // ignored so the wheel keeps the behaviour users already know. Shift gives
    // a quarter-step zoom for placing points at millimetre distances, where a
    // full notch can overshoot the neighbourhood.
    double steps = static_cast<double>(event->angleDelta().y()) / 120.0;
    // A mouse whose driver reports smooth scrolling may send fine angles, and
    // some send only pixels. The swipe rate is one pixel to the pixel, so a
    // notch's worth of it is a notch's worth of zoom.
    if (steps == 0.0) steps = event->pixelDelta().y() / kSwipePixelsPerNotch;
    if (steps == 0.0) {
        event->ignore();
        return;
    }
    if (event->modifiers().testFlag(Qt::ShiftModifier)) steps *= 0.25;

    cursorPosition_ = pos;
    hasCursor_ = true;

    glm::dvec3 anchor;
    const bool hasAnchor = zoomAnchorAt(pos, anchor);
    camera_.zoom(steps, glm::dvec2(pos.x() * sx, pos.y() * sy),
                 hasAnchor ? &anchor : nullptr);
    // The stored snap was inferred for the old scale. Zooming magnifies its
    // pixel offset from the cursor, so recompute it here instead of waiting for
    // the next mouse move; the markers are also resized for the new scale. A
    // wheel turn is a camera gesture, not pointer motion for a live drag.
    refreshHoverAtCursor(true);
    emit viewChanged();
    update();
    event->accept();
}

void Viewport::keyPressEvent(QKeyEvent* event)
{
    // Alt is read on the move itself, but pressing it without moving the mouse
    // still has to change the prompt's verb from Move to Copy (and for Rotate).
    if ((tool_ == ToolKind::Move || tool_ == ToolKind::Rotate) &&
        event->key() == Qt::Key_Alt) {
        if (tool_ == ToolKind::Move)
            moveTool_.setCopyModifier(true);
        else
            rotateTool_.setCopyModifier(true);
        emitToolStatus();
        event->accept();
        return;
    }

    // Tab swaps which face of a routed edge the router base rides on.
    if (tool_ == ToolKind::Router && event->key() == Qt::Key_Tab) {
        routerTool_.toggleReferenceFace();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    // M toggles cutting the mating half of the last repeated joint pattern.
    if (tool_ == ToolKind::Joint && event->key() == Qt::Key_M &&
        jointTool_.mateAvailable()) {
        jointTool_.toggleMateMode();
        refreshHoverAtCursor();
        emit jointSettingsChanged();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    // Left and right turn the joint's reference edge, so a groove on a square
    // face can run along either axis instead of following whichever edge is
    // nearest the cursor. The choice holds while the cursor stays on that face.
    if (tool_ == ToolKind::Joint &&
        (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right)) {
        jointTool_.turnReference(event->key() == Qt::Key_Right ? 1 : -1);
        refreshHoverAtCursor();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    // The joint and board presets cycle with the bracket keys, which the
    // measurements box never needs; digits stay reserved for dimensions.
    if ((tool_ == ToolKind::Joint || tool_ == ToolKind::Board ||
         tool_ == ToolKind::Router) &&
        (event->key() == Qt::Key_BracketLeft || event->key() == Qt::Key_BracketRight)) {
        const int step = event->key() == Qt::Key_BracketRight ? 1 : -1;
        if (tool_ == ToolKind::Joint) {
            jointTool_.cyclePreset(step);
            emit jointSettingsChanged();
        } else if (tool_ == ToolKind::Board) {
            boardTool_.cyclePreset(step);
            emit boardSettingsChanged();
        } else {
            routerTool_.cycleBitKind(step);
            emit routerSettingsChanged();
        }
        refreshHoverAtCursor();
        updateOverlay();
        emitToolStatus();
        update();
        event->accept();
        return;
    }

    // Arrow keys constrain the next point to a world axis: right = red (X),
    // left = green (Y), up = blue (Z). Pressing the same arrow again, Down,
    // Esc or a tool change releases it. Latched rather than held, so a typed
    // length still follows the axis with both hands free.
    if (toolTakesAxisLock() &&
        !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        const int axis = event->key() == Qt::Key_Right   ? 0
                         : event->key() == Qt::Key_Left  ? 1
                         : event->key() == Qt::Key_Up    ? 2
                                                         : -1;
        if (axis >= 0) {
            setAxisLock(axisLock_ == axis ? -1 : axis);
            event->accept();
            return;
        }
        if (event->key() == Qt::Key_Down && axisLock_ >= 0) {
            setAxisLock(-1);
            event->accept();
            return;
        }
    }

    // Shift locks the line's current direction. Modifier keys arrive here too,
    // so the preview can change without any mouse movement.
    if (tool_ == ToolKind::Line && event->key() == Qt::Key_Shift) {
        lineTool_.setDirectionLock(true);
        refreshHoverAtCursor();
        event->accept();
        return;
    }

    if (event->key() == Qt::Key_Escape) {
        // A camera mode takes the canvas before any drawing tool, including in
        // View mode where no tool is running; Escape leaves it first.
        if (positioningCamera_ || lookingAround_ || turningCamera_ || orbitTool_ ||
            orbitDrag_ || walking_ || walkingDrag_) {
            cancelCameraTool();
            event->accept();
            return;
        }
        // Escape unwinds one layer at a time: the half-finished action first,
        // then the open component, then the selection. A line in progress inside
        // a component is abandoned on its own; leaving the component takes
        // another Escape.
        if (toolHasPendingAction()) {
            // Restart the tool rather than cancel it, so the tool, the selection
            // and the open component all stay as they were.
            setTool(tool_);
            event->accept();
            return;
        }
        if (editComponent_ >= 0) {
            endComponentEdit();
            event->accept();
            return;
        }
        if (tool_ != ToolKind::None) {
            cancelTool();
            event->accept();
            return;
        }
    }

    // While a tool is running, anything typed over the canvas belongs to the
    // measurements box: that is how SketchUp's value control box behaves.
    if (tool_ != ToolKind::None) {
        const Qt::KeyboardModifiers modifiers = event->modifiers();
        const bool plain = !(modifiers & (Qt::ControlModifier | Qt::AltModifier |
                                          Qt::MetaModifier));

        if (plain && (event->key() == Qt::Key_Backspace)) {
            emit measurementBackspacePressed();
            event->accept();
            return;
        }
        if (plain && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
            emit measurementEnterPressed();
            event->accept();
            return;
        }

        const QString text = event->text();
        if (plain && !text.trimmed().isEmpty() && text.at(0).isPrint()) {
            emit measurementKeyPressed(text);
            event->accept();
            return;
        }
    }

    QOpenGLWidget::keyPressEvent(event);
}

void Viewport::keyReleaseEvent(QKeyEvent* event)
{
    if ((tool_ == ToolKind::Move || tool_ == ToolKind::Rotate) &&
        event->key() == Qt::Key_Alt) {
        if (tool_ == ToolKind::Move)
            moveTool_.setCopyModifier(false);
        else
            rotateTool_.setCopyModifier(false);
        emitToolStatus();
        event->accept();
        return;
    }

    if (tool_ == ToolKind::Line && event->key() == Qt::Key_Shift) {
        lineTool_.setDirectionLock(false);
        refreshHoverAtCursor();
        event->accept();
        return;
    }

    QOpenGLWidget::keyReleaseEvent(event);
}
