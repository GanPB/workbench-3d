#include "PartsDocument.h"

#include <QColor>
#include <QCoreApplication>
#include <QFile>
#include <QFont>
#include <QFontMetricsF>
#include <QImage>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions_3_3_Core>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPen>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QSurfaceFormat>
#include <QTransform>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

#include "io/document_io.h"
#include "kernel/triangulate.h"
#include "model/camera.h"
#include "model/document.h"
#include "model/document_render.h"
#include "model/nesting.h"
#include "model/parts.h"
#include "render/MeshRenderer.h"
#include "ui/Kerf.h"
#include "units/units.h"

namespace {

// The PDF is laid out in points on an A4 landscape page (842 x 595). The
// painter is scaled to the writer's device resolution, so every coordinate,
// line width and font pixel size here is one point.
constexpr double kPageWidth = 842.0;
constexpr double kPageHeight = 595.0;
constexpr double kDegreesToRadians = 3.14159265358979323846 / 180.0;
constexpr double kExplodeFactor = 1.4;
constexpr double kExplodeFactorZ = 2.4;

const QColor kInk(0x11, 0x18, 0x27);
const QColor kMuted(0x6b, 0x72, 0x80);
const QColor kRule(0xd1, 0xd5, 0xdb);
const QColor kFill(0xf8, 0xfa, 0xfc);
const QColor kDim(0x1d, 0x4e, 0xd8);

double X(double fraction) { return fraction * kPageWidth; }

/// A page fraction measured from the bottom, as the layout is written: y = 0.94
/// is near the top. Top-left painter coordinates are kPageHeight * (1 - y).
double Y(double fraction) { return kPageHeight * (1.0 - fraction); }

QRectF fractionRect(double x, double bottom, double width, double height)
{
    return QRectF(X(x), Y(bottom + height), X(width), height * kPageHeight);
}

QString q(const std::string& text) { return QString::fromStdString(text); }

QString fmtNumber(double metres, wb::Unit unit)
{
    return QString::fromStdString(wb::formatNumber(metres, unit));
}

QString fmtLength(double metres, wb::Unit unit)
{
    return QString::fromStdString(wb::formatLength(metres, unit));
}

QString fmtSize(double length, double width, double thickness, wb::Unit unit)
{
    return QStringLiteral("%1 × %2 × %3 %4")
        .arg(fmtNumber(length, unit), fmtNumber(width, unit), fmtNumber(thickness, unit),
             QString::fromLatin1(wb::unitSuffix(unit)));
}

/// Quoted for CSV when the text carries a comma, a quote or a line break.
QString csvField(const QString& text)
{
    if (!text.contains(QLatin1Char(',')) && !text.contains(QLatin1Char('"')) &&
        !text.contains(QLatin1Char('\n')) && !text.contains(QLatin1Char('\r')))
        return text;
    QString quoted = text;
    quoted.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QStringLiteral("\"%1\"").arg(quoted);
}

/// The size a cut list prints: the real board size, or the bounding box for a
/// part that is not a box.
QString cutListSize(const wb::PartGroup& part, wb::Unit unit)
{
    const QString size = fmtSize(part.length, part.width, part.thickness, unit);
    return part.isBoard ? size : QCoreApplication::translate("PartsDocument", "Bounding box %1").arg(size);
}

// --- text ------------------------------------------------------------------

struct TextStyle {
    double px = 10.0;
    QColor color = kInk;
    bool bold = false;
    bool italic = false;
    bool backing = false;
};

void prepareFont(QPainter& painter, const TextStyle& style)
{
    QFont font = painter.font();
    font.setPixelSize(std::max(1, static_cast<int>(std::lround(style.px))));
    font.setBold(style.bold);
    font.setItalic(style.italic);
    painter.setFont(font);
    painter.setPen(style.color);
}

void drawBox(QPainter& painter, const QRectF& box, const QString& text, const QColor& color,
             Qt::Alignment alignment, bool backing)
{
    if (backing) painter.fillRect(box.adjusted(-2.0, -1.0, 2.0, 1.0), Qt::white);
    painter.setPen(color);
    painter.drawText(box, alignment, text);
}

void textLeft(QPainter& painter, double x, double y, const QString& text, const TextStyle& style)
{
    prepareFont(painter, style);
    const QFontMetricsF metrics(painter.font());
    const double height = metrics.height();
    const double width = metrics.horizontalAdvance(text) + 3.0;
    drawBox(painter, QRectF(x, y - height * 0.5, width, height), text, style.color,
            Qt::AlignLeft | Qt::AlignVCenter, style.backing);
}

void textRight(QPainter& painter, double x, double y, const QString& text, const TextStyle& style)
{
    prepareFont(painter, style);
    const QFontMetricsF metrics(painter.font());
    const double height = metrics.height();
    const double width = metrics.horizontalAdvance(text) + 3.0;
    drawBox(painter, QRectF(x - width, y - height * 0.5, width, height), text, style.color,
            Qt::AlignRight | Qt::AlignVCenter, style.backing);
}

void textCenter(QPainter& painter, double x, double y, const QString& text, const TextStyle& style)
{
    prepareFont(painter, style);
    const QFontMetricsF metrics(painter.font());
    const double height = metrics.height();
    const double width = metrics.horizontalAdvance(text) + 4.0;
    drawBox(painter, QRectF(x - width * 0.5, y - height * 0.5, width, height), text, style.color,
            Qt::AlignHCenter | Qt::AlignVCenter, style.backing);
}

void textTopCenter(QPainter& painter, double x, double y, const QString& text,
                   const TextStyle& style)
{
    prepareFont(painter, style);
    const QFontMetricsF metrics(painter.font());
    const double height = metrics.height();
    const double width = metrics.horizontalAdvance(text) + 4.0;
    drawBox(painter, QRectF(x - width * 0.5, y, width, height), text, style.color,
            Qt::AlignHCenter | Qt::AlignTop, style.backing);
}

void textBottomCenter(QPainter& painter, double x, double y, const QString& text,
                      const TextStyle& style)
{
    prepareFont(painter, style);
    const QFontMetricsF metrics(painter.font());
    const double height = metrics.height();
    const double width = metrics.horizontalAdvance(text) + 4.0;
    drawBox(painter, QRectF(x - width * 0.5, y - height, width, height), text, style.color,
            Qt::AlignHCenter | Qt::AlignBottom, style.backing);
}

// --- drawing helpers -------------------------------------------------------

void arrowLine(QPainter& painter, const QPointF& a, const QPointF& b, const QColor& color,
               double width, double head, bool headAtA = true, bool headAtB = true)
{
    const double dx = b.x() - a.x();
    const double dy = b.y() - a.y();
    const double length = std::hypot(dx, dy);
    if (length < 1e-6) return;
    const QPointF along(dx / length, dy / length);
    const QPointF normal(-along.y(), along.x());

    QPointF start = a;
    QPointF end = b;
    if (headAtA) start = a + along * (head * 0.8);
    if (headAtB) end = b - along * (head * 0.8);
    painter.setPen(QPen(color, width, Qt::SolidLine, Qt::FlatCap));
    painter.setBrush(Qt::NoBrush);
    painter.drawLine(start, end);

    if (!headAtA && !headAtB) return;
    painter.setPen(Qt::NoPen);
    painter.setBrush(color);
    if (headAtA) {
        QPolygonF headA;
        headA << a << (a + along * head + normal * (head * 0.38))
              << (a + along * head - normal * (head * 0.38));
        painter.drawPolygon(headA);
    }
    if (headAtB) {
        QPolygonF headB;
        headB << b << (b - along * head + normal * (head * 0.38))
              << (b - along * head - normal * (head * 0.38));
        painter.drawPolygon(headB);
    }
}

/// Maps the rendered image's pixels into the page rectangle it was placed in.
struct PlacedImage {
    QRectF rect;
    double scale = 1.0;

    bool valid() const { return !rect.isEmpty() && scale > 0.0; }
    QPointF map(double px, double py) const
    {
        return QPointF(rect.x() + px * scale, rect.y() + py * scale);
    }
};

PlacedImage drawImageFit(QPainter& painter, const QImage& image, double x, double y, double width,
                         double height)
{
    PlacedImage placed;
    if (image.isNull() || width <= 0.0 || height <= 0.0) return placed;
    const double scale =
        std::min(width / static_cast<double>(image.width()), height / static_cast<double>(image.height()));
    const double drawWidth = image.width() * scale;
    const double drawHeight = image.height() * scale;
    placed.rect = QRectF(x + (width - drawWidth) * 0.5, y + (height - drawHeight) * 0.5, drawWidth,
                         drawHeight);
    placed.scale = scale;
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(placed.rect, image);
    return placed;
}

void footer(QPainter& painter, const QString& projectName, int pageNumber, int totalPages)
{
    const TextStyle style{8.0, kMuted};
    textLeft(painter, X(0.045), Y(0.040), projectName, style);
    textRight(painter, X(0.955), Y(0.040),
              QCoreApplication::translate("PartsDocument", "Page %1 of %2").arg(pageNumber).arg(totalPages), style);
}

// --- offscreen rendering ---------------------------------------------------

bool meshBounds(const wb::RenderMesh& mesh, wb::Vec3& low, wb::Vec3& high)
{
    bool any = false;
    low = wb::Vec3(1e300);
    high = wb::Vec3(-1e300);
    for (std::size_t i = 0; i + 2 < mesh.trianglePositions.size(); i += 3) {
        const double x = mesh.trianglePositions[i];
        const double y = mesh.trianglePositions[i + 1];
        const double z = mesh.trianglePositions[i + 2];
        low.x = std::min(low.x, x);
        low.y = std::min(low.y, y);
        low.z = std::min(low.z, z);
        high.x = std::max(high.x, x);
        high.y = std::max(high.y, y);
        high.z = std::max(high.z, z);
        any = true;
    }
    return any;
}

template <typename T>
void appendRange(std::vector<T>& to, const std::vector<T>& from, std::size_t start,
                 std::size_t count)
{
    if (start + count > from.size()) return;
    to.insert(to.end(), from.begin() + static_cast<std::ptrdiff_t>(start),
              from.begin() + static_cast<std::ptrdiff_t>(start + count));
}

/// One piece rendered on its own: the base triangles of `faces` (linked copies
/// left out, so the page shows one piece) and the non-soft edges of those
/// faces.
wb::RenderMesh meshForFaces(const wb::Document& document, const std::vector<int>& faces)
{
    const wb::Mesh& mesh = document.mesh();
    const wb::RenderMesh full = wb::renderDocument(document);
    wb::RenderMesh out;

    std::vector<char> keep(static_cast<std::size_t>(mesh.faceCount()), 0);
    for (int face : faces) {
        if (face >= 0 && face < mesh.faceCount()) keep[static_cast<std::size_t>(face)] = 1;
    }

    const int triangles = full.triangleCount();
    const bool haveInstances = !full.triangleInstances.empty();
    for (int t = 0; t < triangles; ++t) {
        const int face = full.triangleFaces[static_cast<std::size_t>(t)];
        if (face < 0 || face >= mesh.faceCount() || !keep[static_cast<std::size_t>(face)]) continue;
        if (haveInstances && static_cast<std::size_t>(t) < full.triangleInstances.size() &&
            full.triangleInstances[static_cast<std::size_t>(t)] != 0)
            continue;

        const std::size_t vertexStart = static_cast<std::size_t>(t) * 3;
        const std::size_t positionStart = vertexStart * 3;
        appendRange(out.trianglePositions, full.trianglePositions, positionStart, 9);
        appendRange(out.triangleNormals, full.triangleNormals, positionStart, 9);
        appendRange(out.triangleColors, full.triangleColors, vertexStart * 4, 12);
        appendRange(out.triangleFinishes, full.triangleFinishes, vertexStart, 3);
        if (!full.triangleFinishPoints.empty())
            appendRange(out.triangleFinishPoints, full.triangleFinishPoints, positionStart, 9);
        if (!full.triangleFinishParams.empty())
            appendRange(out.triangleFinishParams, full.triangleFinishParams, vertexStart * 4, 12);
        out.triangleFaces.push_back(face);
    }

    const auto& halfEdges = mesh.halfEdges();
    for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = halfEdges[static_cast<std::size_t>(h)];
        if (edge.twin >= 0 && edge.origin > halfEdges[static_cast<std::size_t>(edge.twin)].origin)
            continue;
        if (edge.next < 0) continue;
        if (edge.face < 0 || edge.face >= mesh.faceCount() ||
            !keep[static_cast<std::size_t>(edge.face)])
            continue;
        if (mesh.isEdgeSmooth(h)) continue;
        const wb::Vec3& from = mesh.vertices()[static_cast<std::size_t>(edge.origin)].position;
        const wb::Vec3& to =
            mesh.vertices()[static_cast<std::size_t>(halfEdges[static_cast<std::size_t>(edge.next)].origin)]
                .position;
        out.linePositions.push_back(from.x);
        out.linePositions.push_back(from.y);
        out.linePositions.push_back(from.z);
        out.linePositions.push_back(to.x);
        out.linePositions.push_back(to.y);
        out.linePositions.push_back(to.z);
    }
    return out;
}

struct StillImage {
    QImage image;
    std::array<QPointF, 8> corners;
    std::array<bool, 8> cornerOk{};
    Camera camera;
    QPointF cropOrigin;

    /// Projects a model point into the cropped image's pixel coordinates.
    bool project(const wb::Vec3& point, QPointF* out) const
    {
        glm::dvec2 screen;
        if (!camera.project(point, screen)) return false;
        *out = QPointF(screen.x - cropOrigin.x(), screen.y - cropOrigin.y());
        return true;
    }
};

/// Renders geometry offscreen into a white framebuffer with no grid, axes or
/// overlays: the same mesh renderer the viewport uses, one fixed three-quarter
/// camera, cropped to the model plus a margin.
class StillRenderer {
public:
    ~StillRenderer()
    {
        if (ready_ && context_.makeCurrent(&surface_)) {
            renderer_.destroy(&gl_);
            context_.doneCurrent();
        }
    }

    bool begin()
    {
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGL);
        format.setVersion(3, 3);
        format.setProfile(QSurfaceFormat::CoreProfile);
        format.setDepthBufferSize(24);

        surface_.setFormat(format);
        surface_.create();
        if (!surface_.isValid()) return false;

        context_.setFormat(format);
        if (!context_.create() || !context_.makeCurrent(&surface_)) return false;

        if (!gl_.initializeOpenGLFunctions()) {
            context_.doneCurrent();
            return false;
        }
        if (!renderer_.initialize(&gl_)) {
            context_.doneCurrent();
            return false;
        }
        ready_ = true;
        // The offscreen context is current only while a render runs. Leaving it
        // current on the GUI thread while the shell repaints (the progress
        // window pumps events between renders) turned the viewport black.
        context_.doneCurrent();
        return true;
    }

    bool ready() const { return ready_; }

    /// Ghost mode draws faces see-through (the renderer's x-ray pass) so pieces
    /// that overlap in the exploded view all stay visible.
    void setGhost(bool on, float alpha)
    {
        renderer_.setXray(on);
        renderer_.setXrayAlpha(alpha);
    }

    StillImage render(const wb::RenderMesh& mesh, const wb::Vec3& low, const wb::Vec3& high,
                      int canvasWidth, int canvasHeight, double padFraction)
    {
        StillImage out;
        if (!ready_ || mesh.empty() || canvasWidth <= 0 || canvasHeight <= 0) return out;
        if (!context_.makeCurrent(&surface_)) return out;
        const struct ReleaseContext {
            QOpenGLContext& context;
            ~ReleaseContext() { context.doneCurrent(); }
        } release{context_};

        QOpenGLFramebufferObjectFormat fboFormat;
        fboFormat.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
        QOpenGLFramebufferObject fbo(canvasWidth, canvasHeight, fboFormat);
        if (!fbo.isValid() || !fbo.bind()) return out;

        Camera camera;
        camera.setViewport(canvasWidth, canvasHeight);
        CameraView view = camera.view();
        view.yaw = -45.0 * kDegreesToRadians;
        view.pitch = 28.0 * kDegreesToRadians;
        view.orthographic = false;
        camera.setView(view);

        const glm::dvec3 centre = 0.5 * (glm::dvec3(low) + glm::dvec3(high));
        const double radius =
            std::max(0.5 * glm::length(glm::dvec3(high) - glm::dvec3(low)), 1e-3);
        camera.focus(centre, radius);

        renderer_.setMesh(&gl_, mesh, {}, {}, centre);
        gl_.glViewport(0, 0, canvasWidth, canvasHeight);
        gl_.glClearColor(1.0f, 1.0f, 1.0f, 1.0f);
        gl_.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        gl_.glEnable(GL_DEPTH_TEST);
        gl_.glDepthFunc(GL_LEQUAL);
        gl_.glEnable(GL_BLEND);
        gl_.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                                GL_ONE_MINUS_SRC_ALPHA);
        gl_.glLineWidth(1.0f);
        renderer_.draw(&gl_, camera.viewProjectionRelative(centre));
        gl_.glFinish();

        const QImage image = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        if (image.isNull()) return out;

        double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
        bool any = false;
        for (int i = 0; i < 8; ++i) {
            const wb::Vec3 corner((i & 1) ? high.x : low.x, (i & 2) ? high.y : low.y,
                                  (i & 4) ? high.z : low.z);
            glm::dvec2 screen;
            if (!camera.project(corner, screen)) continue;
            out.corners[static_cast<std::size_t>(i)] = QPointF(screen.x, screen.y);
            out.cornerOk[static_cast<std::size_t>(i)] = true;
            x0 = std::min(x0, screen.x);
            x1 = std::max(x1, screen.x);
            y0 = std::min(y0, screen.y);
            y1 = std::max(y1, screen.y);
            any = true;
        }

        QRect crop = image.rect();
        if (any) {
            const double pad = std::max(12.0, padFraction * std::max(x1 - x0, y1 - y0));
            const QRect wanted(static_cast<int>(std::floor(x0 - pad)),
                               static_cast<int>(std::floor(y0 - pad)),
                               static_cast<int>(std::ceil(x1 - x0 + 2.0 * pad)),
                               static_cast<int>(std::ceil(y1 - y0 + 2.0 * pad)));
            const QRect clipped = wanted.intersected(image.rect());
            if (clipped.width() > 20 && clipped.height() > 20) crop = clipped;
        }
        out.image = image.copy(crop);
        out.cropOrigin = QPointF(crop.x(), crop.y());
        for (std::size_t i = 0; i < 8; ++i) {
            if (!out.cornerOk[i]) continue;
            out.corners[i] -= out.cropOrigin;
        }
        out.camera = camera;
        return out;
    }

private:
    QOffscreenSurface surface_;
    QOpenGLContext context_;
    QOpenGLFunctions_3_3_Core gl_;
    MeshRenderer renderer_;
    bool ready_ = false;
};

// --- exploded view ---------------------------------------------------------

struct ExplodedView {
    wb::RenderMesh mesh;
    std::vector<std::pair<wb::Vec3, int>> labels;  // exploded centre, 1-based part number
};

/// Offsets every group and component placement away from the assembly centre
/// and builds the exploded render mesh plus one label anchor per piece.
ExplodedView buildExploded(const wb::Document& document, const wb::PartsCollection& collection)
{
    ExplodedView view;
    const wb::Mesh& mesh = document.mesh();
    const wb::RenderMesh full = wb::renderDocument(document);
    if (full.empty()) return view;

    // Piece key per face: group id (positive), component base (negative id), or
    // zero for ungrouped geometry.
    std::vector<int> faceKey(static_cast<std::size_t>(mesh.faceCount()), 0);
    for (const wb::Group& group : document.groups()) {
        for (int id : group.faceIds) {
            const int index = mesh.faceIndexById(id);
            if (index >= 0 && index < mesh.faceCount())
                faceKey[static_cast<std::size_t>(index)] = group.id;
        }
    }
    for (const wb::Component& component : document.components()) {
        for (int id : component.faceIds) {
            const int index = mesh.faceIndexById(id);
            if (index >= 0 && index < mesh.faceCount())
                faceKey[static_cast<std::size_t>(index)] = -component.id;
        }
    }

    struct Box {
        bool any = false;
        wb::Vec3 low{0.0};
        wb::Vec3 high{0.0};
    };
    const int triangles = full.triangleCount();
    std::map<int, Box> bounds;
    for (int t = 0; t < triangles; ++t) {
        const int face = full.triangleFaces[static_cast<std::size_t>(t)];
        int key = 0;
        if (!full.triangleInstances.empty() &&
            static_cast<std::size_t>(t) < full.triangleInstances.size() &&
            full.triangleInstances[static_cast<std::size_t>(t)] != 0) {
            key = -1000000 - full.triangleInstances[static_cast<std::size_t>(t)];
        } else if (face >= 0 && face < static_cast<int>(faceKey.size())) {
            key = faceKey[static_cast<std::size_t>(face)];
        }
        if (key == 0) continue;

        const std::size_t base = static_cast<std::size_t>(t) * 9;
        Box& box = bounds[key];
        for (int corner = 0; corner < 3; ++corner) {
            const std::size_t p = base + static_cast<std::size_t>(corner) * 3;
            const wb::Vec3 point(full.trianglePositions[p], full.trianglePositions[p + 1],
                                 full.trianglePositions[p + 2]);
            if (!box.any) {
                box.any = true;
                box.low = point;
                box.high = point;
                continue;
            }
            box.low.x = std::min(box.low.x, point.x);
            box.low.y = std::min(box.low.y, point.y);
            box.low.z = std::min(box.low.z, point.z);
            box.high.x = std::max(box.high.x, point.x);
            box.high.y = std::max(box.high.y, point.y);
            box.high.z = std::max(box.high.z, point.z);
        }
    }

    if (bounds.empty()) return view;

    wb::Vec3 assemblyLow(1e300);
    wb::Vec3 assemblyHigh(-1e300);
    for (const auto& [key, box] : bounds) {
        (void)key;
        assemblyLow.x = std::min(assemblyLow.x, box.low.x);
        assemblyLow.y = std::min(assemblyLow.y, box.low.y);
        assemblyLow.z = std::min(assemblyLow.z, box.low.z);
        assemblyHigh.x = std::max(assemblyHigh.x, box.high.x);
        assemblyHigh.y = std::max(assemblyHigh.y, box.high.y);
        assemblyHigh.z = std::max(assemblyHigh.z, box.high.z);
    }
    const wb::Vec3 assemblyCentre = 0.5 * (assemblyLow + assemblyHigh);
    const double diagonal = glm::length(assemblyHigh - assemblyLow);

    std::map<int, wb::Vec3> centres;
    std::map<int, wb::Vec3> offsets;
    for (const auto& [key, box] : bounds) {
        const wb::Vec3 centre = 0.5 * (box.low + box.high);
        centres[key] = centre;
        const wb::Vec3 away = centre - assemblyCentre;
        if (glm::length(away) < 0.08 * diagonal)
            offsets[key] = wb::Vec3(0.0, 0.0, 0.5 * diagonal);
        else
            offsets[key] = wb::Vec3(away.x * kExplodeFactor, away.y * kExplodeFactor,
                                    away.z * kExplodeFactorZ);
    }

    // Render offsets: per face for the base geometry, per instance id for the
    // linked placements.
    std::vector<wb::Vec3> faceOffsets(static_cast<std::size_t>(mesh.faceCount()), wb::Vec3(0.0));
    for (int face = 0; face < mesh.faceCount(); ++face) {
        const int key = faceKey[static_cast<std::size_t>(face)];
        if (key == 0) continue;
        const auto found = offsets.find(key);
        if (found != offsets.end()) faceOffsets[static_cast<std::size_t>(face)] = found->second;
    }
    std::map<int, wb::Vec3> instanceOffsets;
    for (const auto& [key, offset] : offsets) {
        if (key <= -1000000) instanceOffsets[-key - 1000000] = offset;
    }
    view.mesh = wb::renderDocument(document, -1, &faceOffsets, &instanceOffsets);
    if (view.mesh.empty()) return view;

    // Label anchors: one per piece, carrying its part's 1-based number.
    std::map<int, int> groupPart;
    std::map<int, int> componentPart;
    for (int partIndex = 0; partIndex < static_cast<int>(collection.parts.size()); ++partIndex) {
        for (int pieceIndex : collection.parts[static_cast<std::size_t>(partIndex)].pieceIndices) {
            const wb::PartPiece& piece =
                collection.pieces[static_cast<std::size_t>(pieceIndex)];
            if (piece.groupId >= 0) groupPart[piece.groupId] = partIndex;
            if (piece.componentId >= 0) componentPart[piece.componentId] = partIndex;
        }
    }
    const auto addLabel = [&](int key, int partIndex) {
        if (partIndex < 0) return;
        const auto found = centres.find(key);
        if (found == centres.end()) return;
        const auto shift = offsets.find(key);
        const wb::Vec3 point = found->second + (shift == offsets.end() ? wb::Vec3(0.0)
                                                                       : shift->second);
        view.labels.emplace_back(point, partIndex + 1);
    };

    for (int pieceIndex = 0; pieceIndex < static_cast<int>(collection.pieces.size()); ++pieceIndex) {
        const wb::PartPiece& piece = collection.pieces[static_cast<std::size_t>(pieceIndex)];
        int partIndex = -1;
        if (piece.groupId >= 0) {
            const auto found = groupPart.find(piece.groupId);
            if (found != groupPart.end()) partIndex = found->second;
            addLabel(piece.groupId, partIndex);
        } else if (piece.componentId >= 0) {
            const auto found = componentPart.find(piece.componentId);
            if (found != componentPart.end()) partIndex = found->second;
            addLabel(-piece.componentId, partIndex);
            for (const wb::ComponentInstance& instance : document.componentInstances()) {
                if (instance.parentId != -1 || instance.componentId != piece.componentId) continue;
                addLabel(-1000000 - instance.id, partIndex);
            }
        }
    }
    return view;
}

// --- part views ------------------------------------------------------------

struct ViewFrame {
    double scale = 1.0;
    double originX = 0.0;
    double originY = 0.0;

    QPointF map(double x, double y) const
    {
        return QPointF(originX + x * scale, originY - y * scale);
    }
};

ViewFrame makeFrame(const QRectF& rect, double lowX, double highX, double lowY, double highY)
{
    ViewFrame frame;
    frame.scale = std::min(rect.width() / (highX - lowX), rect.height() / (highY - lowY));
    const double midX = (lowX + highX) * 0.5;
    const double midY = (lowY + highY) * 0.5;
    frame.originX = rect.x() + rect.width() * 0.5 - midX * frame.scale;
    frame.originY = rect.y() + rect.height() * 0.5 + midY * frame.scale;
    return frame;
}

void dimH(QPainter& painter, const ViewFrame& frame, double x1, double x2, double y, double anchor,
          double offset, const QString& label)
{
    const double sign = y > anchor ? 1.0 : -1.0;
    painter.setPen(QPen(kMuted, 0.6));
    for (double x : {x1, x2}) {
        painter.drawLine(frame.map(x, anchor + sign * offset * 0.10),
                         frame.map(x, y + sign * offset * 0.10));
    }
    const QPointF a = frame.map(x1, y);
    const QPointF b = frame.map(x2, y);
    arrowLine(painter, a, b, kDim, 1.0, 4.5);
    const QPointF mid = frame.map((x1 + x2) * 0.5, y - offset * 0.26);
    textTopCenter(painter, mid.x(), mid.y(), label, TextStyle{10.5, kDim, true, false, true});
}

void dimV(QPainter& painter, const ViewFrame& frame, double y1, double y2, double x, double anchor,
          double offset, const QString& label, bool right)
{
    const double sign = x > anchor ? 1.0 : -1.0;
    painter.setPen(QPen(kMuted, 0.6));
    for (double y : {y1, y2}) {
        painter.drawLine(frame.map(anchor + sign * offset * 0.10, y),
                         frame.map(x + sign * offset * 0.10, y));
    }
    const QPointF a = frame.map(x, y1);
    const QPointF b = frame.map(x, y2);
    arrowLine(painter, a, b, kDim, 1.0, 4.5);
    const double tx = x + (right ? offset * 0.28 : -offset * 0.28);
    const QPointF mid = frame.map(tx, (y1 + y2) * 0.5);
    const TextStyle style{10.5, kDim, true, false, true};
    if (right)
        textLeft(painter, mid.x(), mid.y(), label, style);
    else
        textRight(painter, mid.x(), mid.y(), label, style);
}

/// Two aligned views of a board: top (L x W) and side (L x T) with the three
/// measurements and the grain arrow.
void drawPartViews(QPainter& painter, const wb::PartGroup& part, wb::Unit unit,
                   const QRectF& rect)
{
    const double L = part.length;
    const double W = part.width;
    const double T = part.thickness;
    const double S = std::max({L, W, T, 1e-6});
    const double gap = 0.15 * S;
    const double offset = 0.105 * S;

    const double sideY = -(gap + T);
    const double lowX = -offset * 2.0;
    const double highX = L + offset * 2.6;
    const double lowY = sideY - offset * 1.85;
    const double highY = W + 0.14 * S;
    const ViewFrame frame = makeFrame(rect, lowX, highX, lowY, highY);

    const auto drawBoard = [&](double x0, double y0, double x1, double y1) {
        QPolygonF polygon;
        polygon << frame.map(x0, y1) << frame.map(x1, y1) << frame.map(x1, y0)
                << frame.map(x0, y0);
        painter.setPen(QPen(kInk, 1.2));
        painter.setBrush(kFill);
        painter.drawPolygon(polygon);
    };
    drawBoard(0.0, 0.0, L, W);                 // top view
    drawBoard(0.0, sideY, L, sideY + T);       // side view

    const TextStyle labelStyle{8.5, kMuted, true};
    QPointF at = frame.map(L * 0.5, W + 0.045 * S);
    textBottomCenter(painter, at.x(), at.y(), QCoreApplication::translate("PartsDocument", "TOP VIEW"), labelStyle);
    at = frame.map(L * 0.5, -gap + 0.045 * S);
    textBottomCenter(painter, at.x(), at.y(), QCoreApplication::translate("PartsDocument", "SIDE VIEW"), labelStyle);

    const QString suffix = QString::fromLatin1(wb::unitSuffix(unit));
    dimV(painter, frame, 0.0, W, -offset, 0.0, offset,
         QCoreApplication::translate("PartsDocument", "W  %1 %2").arg(fmtNumber(W, unit), suffix), false);
    dimH(painter, frame, 0.0, L, sideY - offset, sideY, offset,
         QCoreApplication::translate("PartsDocument", "L  %1 %2").arg(fmtNumber(L, unit), suffix));
    dimV(painter, frame, sideY, sideY + T, L + offset, L, offset,
         QCoreApplication::translate("PartsDocument", "T  %1 %2").arg(fmtNumber(T, unit), suffix), true);

    // Grain arrow along the length, inside the top view.
    const double grainY = W * 0.5;
    arrowLine(painter, frame.map(L * 0.30, grainY), frame.map(L * 0.56, grainY), kMuted, 1.0, 5.0,
              false, true);
    at = frame.map(L * 0.59, grainY);
    textLeft(painter, at.x(), at.y(), QCoreApplication::translate("PartsDocument", "grain"), TextStyle{8.5, kMuted, false, true});
}

// --- pages -----------------------------------------------------------------

QStringList partPieceNames(const wb::PartsCollection& collection, const wb::PartGroup& part)
{
    QStringList names;
    for (int pieceIndex : part.pieceIndices) {
        const wb::PartPiece& piece = collection.pieces[static_cast<std::size_t>(pieceIndex)];
        for (const std::string& name : piece.names) {
            if (!name.empty()) names.append(q(name));
        }
    }
    return names;
}

QString partHeading(int number, int quantity, const wb::PartGroup& part)
{
    if (quantity == 1) return QStringLiteral("%1.  %2").arg(number).arg(q(part.role));
    return QStringLiteral("%1.  %2 × %3").arg(number).arg(quantity).arg(q(part.role));
}

void drawGeneralDims(QPainter& painter, const PlacedImage& placed, const StillImage& still,
                     const wb::Vec3& extent, wb::Unit unit)
{
    for (int index : {0, 1, 3, 7}) {
        if (!still.cornerOk[static_cast<std::size_t>(index)]) return;
    }
    const auto point = [&](int index) {
        return placed.map(still.corners[static_cast<std::size_t>(index)].x(),
                          still.corners[static_cast<std::size_t>(index)].y());
    };
    const auto segment = [&](int first, int second, const QString& label) {
        const QPointF p1 = point(first);
        const QPointF p2 = point(second);
        const double dx = p2.x() - p1.x();
        const double dy = p2.y() - p1.y();
        const double length = std::hypot(dx, dy);
        if (length < 1e-6) return;
        const QPointF normal(-dy / length, dx / length);
        const double dist = 21.0;
        const double gap = 3.0;
        const double over = 4.0;
        painter.setPen(QPen(kMuted, 0.8));
        for (const QPointF& corner : {p1, p2}) {
            painter.drawLine(corner + normal * gap, corner + normal * (dist + over));
        }
        const QPointF a = p1 + normal * dist;
        const QPointF b = p2 + normal * dist;
        arrowLine(painter, a, b, kDim, 1.2, 6.0);
        const QPointF mid = (a + b) * 0.5;
        const TextStyle style{11.0, kDim, true, false, true};
        if (std::abs(normal.x()) > std::abs(normal.y())) {
            const QPointF at = mid + QPointF(normal.x() * 7.0, 0.0);
            if (normal.x() > 0.0)
                textLeft(painter, at.x(), at.y(), label, style);
            else
                textRight(painter, at.x(), at.y(), label, style);
        } else {
            const QPointF at = mid + QPointF(normal.x() * 9.0, normal.y() * 22.0);
            textTopCenter(painter, at.x(), at.y(), label, style);
        }
    };
    segment(0, 1, fmtLength(extent.x, unit));
    segment(1, 3, fmtLength(extent.y, unit));
    segment(3, 7, fmtLength(extent.z, unit));
}

void drawGeneralPage(QPainter& painter, const wb::Document& document,
                     const wb::PartsCollection& collection, const QString& projectName,
                     wb::Unit unit, const StillImage& general,
                     const std::vector<StillImage>& partImages, int pageNumber, int totalPages)
{
    const TextStyle titleStyle{27.0, kInk, true};
    textLeft(painter, X(0.045), Y(0.934), projectName, titleStyle);
    textRight(painter, X(0.955), Y(0.934),
              QCoreApplication::translate("PartsDocument", "Units: %1").arg(QString::fromLatin1(wb::unitSuffix(unit))),
              TextStyle{10.0, kMuted});
    painter.setPen(QPen(kRule, 1.0));
    painter.drawLine(QPointF(X(0.045), Y(0.892)), QPointF(X(0.955), Y(0.892)));

    // The rendered general view with overall dimensions.
    const QRectF imageRect = fractionRect(0.025, 0.070, 0.610, 0.795);
    const PlacedImage placed =
        drawImageFit(painter, general.image, imageRect.x(), imageRect.y(), imageRect.width(),
                     imageRect.height());
    if (placed.valid()) {
        wb::Vec3 low;
        wb::Vec3 high;
        document.bounds(low, high);
        drawGeneralDims(painter, placed, general, high - low, unit);
    }

    // Parts list, each line with a small render of the part.
    const double left = 0.655;
    const double right = 0.955;
    textLeft(painter, X(left), Y(0.850), QCoreApplication::translate("PartsDocument", "Parts list"),
             TextStyle{13.0, kInk, true});
    double y = 0.826;
    painter.setPen(QPen(kInk, 0.9));
    painter.drawLine(QPointF(X(left), Y(y)), QPointF(X(right), Y(y)));

    for (int index = 0; index < static_cast<int>(collection.parts.size()); ++index) {
        const wb::PartGroup& part = collection.parts[static_cast<std::size_t>(index)];
        const double top = y - 0.018;
        const QRectF thumbRect = fractionRect(left - 0.004, top - 0.070, 0.062, 0.074);
        if (index < static_cast<int>(partImages.size())) {
            drawImageFit(painter, partImages[static_cast<std::size_t>(index)].image,
                         thumbRect.x(), thumbRect.y(), thumbRect.width(), thumbRect.height());
        }
        const int quantity = wb::partQuantity(collection, part);
        const double tx = X(left + 0.068);
        textLeft(painter, tx, Y(top - 0.012), partHeading(index + 1, quantity, part),
                 TextStyle{11.0, kInk, true});
        textLeft(painter, tx, Y(top - 0.036),
                 QCoreApplication::translate("PartsDocument", "%1  ·  %2  ·  Grain: %3")
                     .arg(fmtSize(part.length, part.width, part.thickness, unit),
                          q(part.material), QCoreApplication::translate("PartsDocument", wb::partGrainLabel(part.grain))),
                 TextStyle{8.6, kInk});
        const QStringList names = partPieceNames(collection, part);
        const bool showNames = quantity > 1 && !names.isEmpty();
        if (showNames) {
            textLeft(painter, tx, Y(top - 0.055), names.join(QStringLiteral(", ")),
                     TextStyle{7.3, kMuted});
        }
        const double ruleY = top - (showNames ? 0.068 : 0.058);
        painter.setPen(QPen(kRule, 0.7));
        painter.drawLine(QPointF(X(left), Y(ruleY)), QPointF(X(right), Y(ruleY)));
        y = ruleY - 0.006;
    }

    const wb::PartsTotals totals = wb::partTotals(collection);
    QString summary = QCoreApplication::translate("PartsDocument", "%1 pieces  ·  %2 unique parts")
                          .arg(totals.pieces)
                          .arg(totals.parts);
    if (totals.boardLength > 0.0) {
        summary += QCoreApplication::translate("PartsDocument", "  ·  Total length: %1")
                       .arg(q(wb::formatLength(totals.boardLength, unit)));
    }
    textLeft(painter, X(left), Y(0.225), summary, TextStyle{9.5, kMuted});
    footer(painter, projectName, pageNumber, totalPages);
}

void drawExplodedBadge(QPainter& painter, const QPointF& point, int number)
{
    const double radius = 10.0;
    painter.setPen(QPen(kDim, 1.4));
    painter.setBrush(Qt::white);
    painter.drawEllipse(point, radius, radius);
    textCenter(painter, point.x(), point.y(), QString::number(number),
               TextStyle{10.0, kDim, true});
}

void drawExplodedPage(QPainter& painter, const ExplodedView& exploded, const StillImage& still,
                      const QString& projectName, wb::Unit unit, int pageNumber, int totalPages)
{
    textLeft(painter, X(0.045), Y(0.934), QCoreApplication::translate("PartsDocument", "Exploded view"),
             TextStyle{27.0, kInk, true});
    textRight(painter, X(0.955), Y(0.934),
              QCoreApplication::translate("PartsDocument", "Units: %1").arg(QString::fromLatin1(wb::unitSuffix(unit))),
              TextStyle{10.0, kMuted});
    painter.setPen(QPen(kRule, 1.0));
    painter.drawLine(QPointF(X(0.045), Y(0.892)), QPointF(X(0.955), Y(0.892)));
    textLeft(painter, X(0.045), Y(0.862), QCoreApplication::translate("PartsDocument", "Numbers match the parts list."),
             TextStyle{10.0, kMuted});

    const QRectF imageRect = fractionRect(0.045, 0.075, 0.91, 0.775);
    const PlacedImage placed =
        drawImageFit(painter, still.image, imageRect.x(), imageRect.y(), imageRect.width(),
                     imageRect.height());
    if (placed.valid()) {
        std::vector<QPointF> placedBadges;
        for (std::size_t i = 0; i < exploded.labels.size(); ++i) {
            const int number = exploded.labels[i].second;
            QPointF pixel;
            if (!still.project(exploded.labels[i].first, &pixel)) continue;
            QPointF at = placed.map(pixel.x(), pixel.y());
            for (int guard = 0; guard < 12; ++guard) {
                bool clash = false;
                for (const QPointF& other : placedBadges) {
                    if (std::hypot(other.x() - at.x(), other.y() - at.y()) < 22.0) {
                        clash = true;
                        break;
                    }
                }
                if (!clash) break;
                at.setY(at.y() + 22.0);
            }
            placedBadges.push_back(at);
            drawExplodedBadge(painter, at, number);
        }
    }
    footer(painter, projectName, pageNumber, totalPages);
}

void drawPartPage(QPainter& painter, const wb::PartsCollection& collection,
                  const wb::PartGroup& part, int partNumber, const StillImage& image,
                  const QString& projectName, wb::Unit unit, int pageNumber, int totalPages)
{
    const int quantity = wb::partQuantity(collection, part);
    textLeft(painter, X(0.045), Y(0.930), partHeading(partNumber, quantity, part),
             TextStyle{26.0, kInk, true});
    QString detail = QCoreApplication::translate("PartsDocument", "%1  ·  %2  ·  Grain: %3")
                         .arg(fmtSize(part.length, part.width, part.thickness, unit),
                              q(part.material), QCoreApplication::translate("PartsDocument", wb::partGrainLabel(part.grain)));
    if (part.isBoard) {
        detail += QCoreApplication::translate("PartsDocument", "  ·  Total length: %1")
                      .arg(q(wb::formatLength(wb::partTotalLength(collection, part), unit)));
    }
    textLeft(painter, X(0.045), Y(0.874), detail, TextStyle{11.5, kInk});
    const QStringList names = partPieceNames(collection, part);
    if (quantity > 1) {
        const QString line = names.isEmpty()
                                 ? QCoreApplication::translate("PartsDocument", "%1 pieces").arg(quantity)
                                 : QCoreApplication::translate("PartsDocument", "%1 pieces: %2")
                                       .arg(quantity)
                                       .arg(names.join(QStringLiteral(", ")));
        textLeft(painter, X(0.045), Y(0.836), line, TextStyle{9.0, kMuted});
    }
    painter.setPen(QPen(kRule, 1.0));
    painter.drawLine(QPointF(X(0.045), Y(0.805)), QPointF(X(0.955), Y(0.805)));

    const QRectF imageRect = fractionRect(0.025, 0.120, 0.405, 0.655);
    drawImageFit(painter, image.image, imageRect.x(), imageRect.y(), imageRect.width(),
                 imageRect.height());

    textLeft(painter, X(0.510), Y(0.770), QCoreApplication::translate("PartsDocument", "Measurements"),
             TextStyle{12.0, kInk, true});
    textLeft(painter, X(0.510), Y(0.734),
             QCoreApplication::translate("PartsDocument", "L = length   ·   W = width   ·   T = thickness   ·   in %1")
                 .arg(QString::fromLatin1(wb::unitSuffix(unit))),
             TextStyle{8.2, kMuted});
    const QRectF viewsRect = fractionRect(0.500, 0.095, 0.465, 0.610);
    drawPartViews(painter, part, unit, viewsRect);

    footer(painter, projectName, pageNumber, totalPages);
}

}  // namespace

PartsDocumentSummary summarizePartsDocument(const wb::Document& document)
{
    PartsDocumentSummary summary;
    const wb::PartsCollection collection = wb::collectParts(document);
    for (const wb::PartPiece& piece : collection.pieces) {
        summary.pieces += std::max(1, piece.count);
    }
    summary.uniqueParts = static_cast<int>(collection.parts.size());
    summary.hasExploded = summary.pieces >= 2;
    if (summary.uniqueParts > 0)
        summary.pages = 1 + (summary.hasExploded ? 1 : 0) + summary.uniqueParts;
    return summary;
}

bool exportSheetReportCsv(const std::vector<wb::SheetItem>& items, wb::Unit unit,
                          const SheetReportSettings& settings, const QString& path,
                          std::string* error)
{
    const auto fail = [error](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (items.empty()) return fail("There are no pieces to nest.");
    if (!(settings.sheetWidth > 0.0) || !(settings.sheetLength > 0.0))
        return fail("The sheet size must be positive.");

    const wb::SheetLayout layout = wb::packSheets(
        items, settings.sheetWidth, settings.sheetLength, settings.kerf,
        settings.sheetThickness);

    QStringList lines;
    lines.append(QCoreApplication::translate("PartsDocument", "Sheet nesting report"));
    lines.append(QCoreApplication::translate("PartsDocument", "Sheet,%1 × %2")
                     .arg(q(wb::formatLength(settings.sheetWidth, unit)),
                          q(wb::formatLength(settings.sheetLength, unit))));
    lines.append(QCoreApplication::translate("PartsDocument", "Kerf,%1")
                     .arg(wb::formatKerf(std::max(0.0, settings.kerf), unit)));
    lines.append(QCoreApplication::translate("PartsDocument", "Sheets needed,%1").arg(layout.sheetCount));
    lines.append(QCoreApplication::translate("PartsDocument", "Waste,%1 %").arg(
        QString::number(layout.waste() * 100.0, 'f', 1)));
    lines.append(QCoreApplication::translate("PartsDocument", "Reusable offcut area,%1")
                     .arg(q(wb::formatArea(layout.reusableRemnantArea, unit))));
    lines.append(QCoreApplication::translate("PartsDocument", "Parts placed,%1").arg(layout.placements.size()));
    lines.append(QCoreApplication::translate("PartsDocument", "Parts not fitting,%1").arg(layout.unplaced.size()));
    lines.append(QString());
    lines.append(QCoreApplication::translate("PartsDocument", "Sheet,Part,X,Y,Length,Width,Rotated"));
    for (const wb::SheetPlacement& placement : layout.placements) {
        if (placement.item < 0 || placement.item >= static_cast<int>(items.size())) continue;
        const wb::SheetItem& item = items[static_cast<std::size_t>(placement.item)];
        lines.append(QStringList{QString::number(placement.sheet + 1), csvField(q(item.name)),
                                 q(wb::formatLength(placement.x, unit)),
                                 q(wb::formatLength(placement.y, unit)),
                                 q(wb::formatLength(placement.length, unit)),
                                 q(wb::formatLength(placement.width, unit)),
                                 placement.rotated ? QCoreApplication::translate("PartsDocument", "Yes") : QCoreApplication::translate("PartsDocument", "No")}
                         .join(QLatin1Char(',')));
    }

    if (!layout.unplaced.empty()) {
        // One line per part name and size, with how many copies fitted nowhere.
        std::vector<wb::SheetItem> grouped;
        for (const wb::SheetItem& copy : layout.unplaced) {
            bool found = false;
            for (wb::SheetItem& entry : grouped) {
                if (entry.name != copy.name || entry.length != copy.length ||
                    entry.width != copy.width)
                    continue;
                entry.quantity += std::max(1, copy.quantity);
                found = true;
                break;
            }
            if (!found)
                grouped.push_back(wb::SheetItem{copy.name, copy.length, copy.width,
                                                std::max(1, copy.quantity)});
        }
        lines.append(QString());
        lines.append(QCoreApplication::translate("PartsDocument", "Not fitting"));
        lines.append(QCoreApplication::translate("PartsDocument", "Part,Length,Width,Quantity"));
        for (const wb::SheetItem& entry : grouped) {
            lines.append(QStringList{csvField(q(entry.name)),
                                     q(wb::formatLength(entry.length, unit)),
                                     q(wb::formatLength(entry.width, unit)),
                                     QString::number(entry.quantity)}
                             .join(QLatin1Char(',')));
        }
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return fail("Could not create the file.");
    const QByteArray data =
        (lines.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n")).toUtf8();
    if (file.write(data) != data.size()) {
        file.close();
        QFile::remove(path);
        return fail("Could not write the file.");
    }
    file.close();
    return true;
}

bool exportSheetReportCsv(const wb::Document& document, wb::Unit unit,
                          const SheetReportSettings& settings, const QString& path,
                          std::string* error)
{
    const auto fail = [error](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (document.empty()) return fail("The model is empty.");
    const wb::PartsCollection collection = wb::collectParts(document);
    const std::vector<wb::SheetItem> items = wb::sheetItemsFromParts(collection);
    if (items.empty()) return fail("This model has no board parts to nest.");
    return exportSheetReportCsv(items, unit, settings, path, error);
}

bool exportCutListCsv(const wb::Document& document, wb::Unit unit, const QString& path,
                      std::string* error)
{
    const auto fail = [error](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (document.empty()) return fail("The model is empty.");
    const wb::PartsCollection collection = wb::collectParts(document);
    if (collection.parts.empty())
        return fail("This model has no grouped parts. Group each part first.");

    QStringList lines;
    lines.append(QCoreApplication::translate("PartsDocument", "Part,Quantity,Finished size,Material,Grain,Total length"));
    for (const wb::PartGroup& part : collection.parts) {
        const int quantity = wb::partQuantity(collection, part);
        const double total = wb::partTotalLength(collection, part);
        const QStringList row{csvField(q(part.role)),
                              QString::number(quantity),
                              csvField(cutListSize(part, unit)),
                              csvField(q(part.material)),
                              csvField(QCoreApplication::translate("PartsDocument", wb::partGrainLabel(part.grain))),
                              part.isBoard ? csvField(q(wb::formatLength(total, unit)))
                                           : QString()};
        lines.append(row.join(QLatin1Char(',')));
    }
    const wb::PartsTotals totals = wb::partTotals(collection);
    const QStringList totalRow{QCoreApplication::translate("PartsDocument", "Total"), QString::number(totals.pieces),
                               QString(), QString(), QString(),
                               totals.boardLength > 0.0
                                   ? csvField(q(wb::formatLength(totals.boardLength, unit)))
                                   : QString()};
    lines.append(totalRow.join(QLatin1Char(',')));

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return fail("Could not create the file.");
    const QByteArray data =
        (lines.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n")).toUtf8();
    if (file.write(data) != data.size()) {
        file.close();
        QFile::remove(path);
        return fail("Could not write the file.");
    }
    file.close();
    return true;
}

bool exportPartsDocumentPdf(const wb::Document& document, const QString& projectName,
                            wb::Unit unit, const QString& path, std::string* error,
                            const PartsExportProgress& progress)
{
    const auto fail = [error](const char* message) {
        if (error) *error = message;
        return false;
    };
    const auto cancelled = [&fail]() { return fail("Export cancelled."); };
    const auto translate = [](const char* text) {
        return QCoreApplication::translate("PartsDocument", text);
    };

    if (document.empty()) return fail("The model is empty.");
    const wb::PartsCollection collection = wb::collectParts(document);
    if (collection.empty()) return fail("This model has no grouped parts. Group each part first.");

    wb::Vec3 low;
    wb::Vec3 high;
    document.bounds(low, high);
    if (glm::length(high - low) <= 1e-9) return fail("The model is empty.");

    // Steps shown to a progress callback: the general render, the part renders,
    // the exploded render when it applies, and then the same pages in writing.
    int totalPieces = 0;
    for (const wb::PartPiece& piece : collection.pieces) totalPieces += std::max(1, piece.count);
    const int partCount = static_cast<int>(collection.parts.size());
    const bool expectExploded = totalPieces >= 2;
    const int totalSteps = 2 + (expectExploded ? 2 : 0) + 2 * partCount;
    int doneSteps = 0;
    const auto say = [&](const QString& stage) -> bool {
        return !progress || progress(doneSteps, totalSteps, stage);
    };

    StillImage general;
    std::vector<StillImage> partImages(collection.parts.size());
    ExplodedView exploded;
    StillImage explodedImage;
    {
        StillRenderer renderer;
        if (!renderer.begin()) return fail("OpenGL 3.3 is unavailable for the document images.");

        // General view of the whole model.
        if (!say(translate("Rendering the general view…"))) return cancelled();
        const wb::RenderMesh generalMesh = wb::renderDocument(document);
        general = renderer.render(generalMesh, low, high, 1800, 1300, 0.24);
        if (general.image.isNull()) return fail("Could not render the model for the document.");
        ++doneSteps;

        // One render per unique part: the first piece of the part on its own.
        for (std::size_t index = 0; index < collection.parts.size(); ++index) {
            if (!say(QCoreApplication::translate("PartsDocument", "Rendering part %1 of %2…")
                         .arg(index + 1)
                         .arg(partCount)))
                return cancelled();
            const wb::PartGroup& part = collection.parts[index];
            if (!part.pieceIndices.empty()) {
                const wb::PartPiece& piece =
                    collection.pieces[static_cast<std::size_t>(part.pieceIndices.front())];
                const wb::RenderMesh mesh = meshForFaces(document, piece.faces);
                wb::Vec3 partLow;
                wb::Vec3 partHigh;
                if (meshBounds(mesh, partLow, partHigh))
                    partImages[index] = renderer.render(mesh, partLow, partHigh, 1400, 1000, 0.10);
            }
            ++doneSteps;
        }

        // Exploded view when there is more than one piece to pull apart.
        if (expectExploded) {
            if (!say(translate("Rendering the exploded view…"))) return cancelled();
            exploded = buildExploded(document, collection);
            if (!exploded.mesh.empty()) {
                wb::Vec3 explodedLow;
                wb::Vec3 explodedHigh;
                if (meshBounds(exploded.mesh, explodedLow, explodedHigh)) {
                    // Ghosted pieces: no depth writes and partly clear faces, so
                    // every piece stays visible where pieces overlap in the view.
                    renderer.setGhost(true, 0.45f);
                    explodedImage = renderer.render(exploded.mesh, explodedLow, explodedHigh, 1800,
                                                    1300, 0.12);
                    renderer.setGhost(false, 0.25f);
                }
            }
            ++doneSteps;
        }
    }
    // The offscreen renderer is gone before any page is written or the shell
    // processes events again, so the viewport keeps the only live GL state.
    const bool showExploded =
        expectExploded && !exploded.mesh.empty() && !explodedImage.image.isNull();
    const int totalPages = 1 + (showExploded ? 1 : 0) + partCount;
    const auto pageStage = [&](int page) {
        return QCoreApplication::translate("PartsDocument", "Writing page %1 of %2…")
            .arg(page)
            .arg(totalPages);
    };
    const auto cancelFile = [&](QPainter& writerPainter) {
        writerPainter.end();
        QFile::remove(path);
        return cancelled();
    };

    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageOrientation(QPageLayout::Landscape);
    writer.setResolution(300);
    writer.setPageMargins(QMarginsF(0.0, 0.0, 0.0, 0.0));
    writer.setTitle(projectName);
    writer.setCreator(QStringLiteral("Workbench 3D"));

    QPainter painter;
    if (!painter.begin(&writer)) return fail("Could not create the PDF file.");
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const double scaleX = writer.width() / kPageWidth;
    const double scaleY = writer.height() / kPageHeight;
    const auto resetPageTransform = [&]() {
        painter.setWorldTransform(QTransform::fromScale(scaleX, scaleY));
    };
    resetPageTransform();

    int pageNumber = 1;
    if (!say(pageStage(pageNumber))) return cancelFile(painter);
    drawGeneralPage(painter, document, collection, projectName, unit, general, partImages,
                    pageNumber, totalPages);
    ++doneSteps;

    if (showExploded) {
        ++pageNumber;
        if (!say(pageStage(pageNumber))) return cancelFile(painter);
        if (!writer.newPage()) {
            painter.end();
            QFile::remove(path);
            return fail("Could not add a page to the PDF file.");
        }
        resetPageTransform();
        drawExplodedPage(painter, exploded, explodedImage, projectName, unit, pageNumber,
                         totalPages);
        ++doneSteps;
    }

    for (int index = 0; index < partCount; ++index) {
        ++pageNumber;
        if (!say(pageStage(pageNumber))) return cancelFile(painter);
        if (!writer.newPage()) {
            painter.end();
            QFile::remove(path);
            return fail("Could not add a page to the PDF file.");
        }
        resetPageTransform();
        drawPartPage(painter, collection, collection.parts[static_cast<std::size_t>(index)],
                     index + 1, partImages[static_cast<std::size_t>(index)], projectName, unit,
                     pageNumber, totalPages);
        ++doneSteps;
    }

    if (!painter.end()) {
        QFile::remove(path);
        return fail("Could not finish the PDF file.");
    }
    return true;
}
