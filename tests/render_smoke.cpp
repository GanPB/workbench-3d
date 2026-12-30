// Headless render check. Creates a real GL context on an offscreen surface,
// draws the grid and axes into an FBO with the same Camera and Grid used by the
// app, and asserts that the expected geometry shows up with the expected
// colours — at several zoom levels, and with the view panned off the origin.
//
// Run with QT_QPA_PLATFORM=offscreen (ctest sets this). Writes one PNG per case.

#include <QGuiApplication>
#include <QImage>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions_3_3_Core>
#include <QPainter>
#include <QPolygonF>
#include <QSurfaceFormat>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include <glm/glm.hpp>

#include "kernel/shapes.h"
#include "kernel/triangulate.h"
#include "model/document.h"
#include "model/document_render.h"
#include "model/camera.h"
#include "render/Grid.h"
#include "render/MeshRenderer.h"
#include "render/Overlay.h"
#include "render/RouterCues.h"
#include "tools/tools.h"

namespace {

constexpr int kWidth = 1280;
constexpr int kHeight = 800;
constexpr QRgb kClear = qRgb(236, 241, 245);

int fail(const char* message)
{
    std::printf("render_smoke: FAIL - %s\n", message);
    std::fflush(stdout);
    return 1;
}

enum class Axis { X, Y, Z };

/// Project a world point through the camera; false when it lands off-screen.
bool projectToPixel(const glm::mat4& viewProjection, const glm::dvec3& world, int& outX,
                    int& outY)
{
    const glm::vec4 clip = viewProjection * glm::vec4(world, 1.0);
    if (clip.w <= 0.0) return false;
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    if (ndc.x < -1.0f || ndc.x > 1.0f || ndc.y < -1.0f || ndc.y > 1.0f) return false;
    outX = static_cast<int>((ndc.x * 0.5f + 0.5f) * static_cast<float>(kWidth));
    outY = static_cast<int>((1.0f - (ndc.y * 0.5f + 0.5f)) * static_cast<float>(kHeight));
    return true;
}

/// A thin 1px line may land on either of two pixels; look at the 3x3 neighbourhood.
bool axisColourNear(const QImage& image, int px, int py, Axis axis)
{
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            const int x = px + dx;
            const int y = py + dy;
            if (x < 0 || y < 0 || x >= image.width() || y >= image.height()) continue;
            const QRgb pixel = image.pixel(x, y);
            int dominant = qBlue(pixel);
            int other1 = qRed(pixel);
            int other2 = qGreen(pixel);
            if (axis == Axis::X) {
                dominant = qRed(pixel);
                other1 = qGreen(pixel);
                other2 = qBlue(pixel);
            } else if (axis == Axis::Y) {
                dominant = qGreen(pixel);
                other1 = qRed(pixel);
                other2 = qBlue(pixel);
            }
            if (dominant > 70 && dominant - other1 > 40 && dominant - other2 > 40) return true;
        }
    }
    return false;
}

int luminance(QRgb pixel)
{
    return (qRed(pixel) * 299 + qGreen(pixel) * 587 + qBlue(pixel) * 114) / 1000;
}

/// A window over a face: how dark it gets, how light it stays, how many pixels
/// carry the cue's ink, and the average colour cast. A window is what a stipple
/// needs — one pixel can land on a dot or between them and say nothing about
/// the face.
struct PatchStats {
    int darkest = 255;
    int lightest = 0;
    int inked = 0;
    long bias = 0;
    int sampled = 0;
};

PatchStats patchStats(const QImage& image, int cx, int cy, int radius, int inkedBelow)
{
    PatchStats stats;
    for (int y = std::max(0, cy - radius); y <= std::min(image.height() - 1, cy + radius); ++y) {
        for (int x = std::max(0, cx - radius); x <= std::min(image.width() - 1, cx + radius); ++x) {
            const QRgb pixel = image.pixel(x, y);
            const int l = luminance(pixel);
            stats.darkest = std::min(stats.darkest, l);
            stats.lightest = std::max(stats.lightest, l);
            stats.bias += qBlue(pixel) - qRed(pixel);
            ++stats.sampled;
            if (l <= inkedBelow) ++stats.inked;
        }
    }
    return stats;
}

int meanBias(const PatchStats& stats)
{
    return stats.sampled ? static_cast<int>(stats.bias / stats.sampled) : 0;
}

/// Luminance at or below which a pixel counts as cue ink rather than face
/// skin. The teal and cyan inks both land well under it on any shading the
/// model produces; the pale skin between the dots stays above it.
constexpr int kInkLuminance = 170;

/// Darkest pixel in a small neighbourhood: a 1px line may straddle two pixels.
int darkestLuminanceNear(const QImage& image, int px, int py, int radius = 1)
{
    int darkest = 255;
    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            const int x = px + dx;
            const int y = py + dy;
            if (x < 0 || y < 0 || x >= image.width() || y >= image.height()) continue;
            darkest = std::min(darkest, luminance(image.pixel(x, y)));
        }
    }
    return darkest;
}

/// Largest perpendicular offset, in pixels, between the darkest ink along a
/// projected segment and the straight line itself, sampled between the
/// segment parameters `from` and `to`. A ruler-straight edge stays within a
/// pixel of the line; a hand-kinked one departs from it.
int maxEdgeDeviation(const QImage& image, const glm::mat4& viewProjection,
                     const glm::dvec3& a, const glm::dvec3& b, double from, double to,
                     int searchRadius = 24)
{
    // Endpoints may sit outside the viewport while the sampled middle does
    // not, so project without the on-screen rejection.
    const auto project = [&viewProjection](const glm::dvec3& world, double& ox, double& oy) {
        const glm::vec4 clip = viewProjection * glm::vec4(world, 1.0);
        if (clip.w <= 0.0) return false;
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        ox = (ndc.x * 0.5 + 0.5) * static_cast<double>(kWidth);
        oy = (1.0 - (ndc.y * 0.5 + 0.5)) * static_cast<double>(kHeight);
        return true;
    };
    double ax = 0.0;
    double ay = 0.0;
    double bx = 0.0;
    double by = 0.0;
    if (!project(a, ax, ay) || !project(b, bx, by)) return -1;
    const double dx = bx - ax;
    const double dy = by - ay;
    const double length = std::sqrt(dx * dx + dy * dy);
    if (length < 4.0) return -1;
    const double nx = -dy / length;
    const double ny = dx / length;
    int worst = 0;
    for (int i = 0; i <= 24; ++i) {
        const double t = from + (to - from) * static_cast<double>(i) / 24.0;
        const int px = static_cast<int>(std::lround(ax + dx * t));
        const int py = static_cast<int>(std::lround(ay + dy * t));
        int best = 256;
        int offsetAtBest = 0;
        for (int offset = -searchRadius; offset <= searchRadius; ++offset) {
            const int qx = px + static_cast<int>(std::lround(nx * offset));
            const int qy = py + static_cast<int>(std::lround(ny * offset));
            if (qx < 0 || qy < 0 || qx >= image.width() || qy >= image.height()) continue;
            const int lum = luminance(image.pixel(qx, qy));
            if (lum < best) {
                best = lum;
                offsetAtBest = offset;
            }
        }
        if (best < 170) worst = std::max(worst, std::abs(offsetAtBest));
    }
    return worst;
}

/// `reference` must match the one the mesh buffers were packed around: the
/// frame is drawn with `Camera::viewProjectionRelative(reference)`.
void renderFrame(QOpenGLFunctions_3_3_Core& gl, Grid& grid, const Camera& camera,
                 MeshRenderer* mesh = nullptr, const glm::dvec3& reference = glm::dvec3(0.0),
                 bool withGrid = true)
{
    gl.glViewport(0, 0, kWidth, kHeight);
    gl.glClearColor(0.925f, 0.945f, 0.960f, 1.0f);
    gl.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    gl.glEnable(GL_DEPTH_TEST);
    gl.glDepthFunc(GL_LEQUAL);
    gl.glEnable(GL_BLEND);
    gl.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                           GL_ONE_MINUS_SRC_ALPHA);
    gl.glLineWidth(1.0f);

    const glm::mat4 viewProjection = camera.viewProjectionRelative(reference);
    if (withGrid) {
        glm::dvec3 gridFocus;
        double gridHeight = 0.0;
        camera.groundFrame(gridFocus, gridHeight);
        grid.draw(&gl, viewProjection, gridFocus, gridHeight, reference);
    }
    if (mesh) {
        mesh->draw(&gl, viewProjection);
        mesh->drawOverlay(&gl, viewProjection);
    }
    gl.glFinish();
}

/// The widget's back buffer is composited and read back as premultiplied RGBA.
/// A translucent pass that also blends the destination alpha makes the grid
/// look white when the buffer is unpremultiplied, so every normal-view frame
/// must leave alpha at 1 everywhere.
bool framebufferIsOpaque(const QImage& raw)
{
    for (int y = 0; y < raw.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(raw.constScanLine(y));
        for (int x = 0; x < raw.width(); ++x) {
            if (qAlpha(line[x]) != 255) return false;
        }
    }
    return true;
}

/// Pixels that differ from the clear colour, i.e. everything actually drawn.
long drawnPixels(const QImage& rgb)
{
    long drawn = 0;
    for (int y = 0; y < rgb.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(rgb.constScanLine(y));
        for (int x = 0; x < rgb.width(); ++x) {
            const int delta = std::abs(qRed(line[x]) - qRed(kClear)) +
                              std::abs(qGreen(line[x]) - qGreen(kClear)) +
                              std::abs(qBlue(line[x]) - qBlue(kClear));
            if (delta > 6) ++drawn;
        }
    }
    return drawn;
}

/// Rows with no grid line at all. Perspective makes the far ground sparser, but
/// a whole band of empty rows means the grid stopped short of the view.
int blankGridRows(const QImage& image, int firstRow, int lastRow, int minimumPixels = 5)
{
    int blank = 0;
    for (int row = firstRow; row < lastRow; ++row) {
        int count = 0;
        const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(row));
        for (int x = 0; x < image.width(); ++x) {
            const int delta = std::abs(qRed(line[x]) - qRed(kClear)) +
                              std::abs(qGreen(line[x]) - qGreen(kClear)) +
                              std::abs(qBlue(line[x]) - qBlue(kClear));
            if (delta > 18) ++count;
        }
        if (count < minimumPixels) ++blank;
    }
    return blank;
}

/// The grid should always show a sane number of cells across the view,
/// including close-up views below one millimetre.
bool spacingStaysUsable()
{
    if (!(Grid::spacingFor(0.002) < 0.001)) {
        std::printf("render_smoke: grid did not subdivide for a close-up view\n");
        return false;
    }
    for (double height = 0.001; height < 13000.0; height *= 1.7) {
        const double cells = height / Grid::spacingFor(height);
        if (cells < 10.0 || cells > 60.0) {
            std::printf("render_smoke: spacing %g for view height %g gives %g cells\n",
                        Grid::spacingFor(height), height, cells);
            return false;
        }
    }
    return true;
}

}  // namespace

/// Router face cues: the reference and bearing faces are painted as distinct
/// tinted polygons, swap cleanly when the reference face changes, and the
/// bearing tint disappears for a bit without a bearing.
bool routerFaceCuesRenderOffscreen()
{
    constexpr int width = 800;
    constexpr int height = 600;
    const QRgb clear = qRgb(236, 241, 245);
    wb::Mesh box = wb::makeBox(0.5);
    Camera camera;
    camera.setViewport(width, height);
    camera.setTarget(glm::dvec3(0.25, 0.25, 0.25));
    camera.setDistance(1.5);

    struct Probe {
        int face = -1;
        QPointF point;
    };
    const auto probeFace = [&](int face) {
        Probe probe;
        const std::vector<int> loop = box.faceLoop(face);
        if (loop.size() < 3) return probe;
        QPolygonF polygon;
        for (int vertex : loop) {
            glm::dvec2 projected;
            if (!camera.project(box.vertices()[vertex].position, projected)) return probe;
            polygon << QPointF(projected.x, projected.y);
        }
        double area = 0.0;
        QPointF centroid(0.0, 0.0);
        for (int i = 0; i < polygon.size(); ++i) {
            const QPointF& a = polygon[i];
            const QPointF& b = polygon[(i + 1) % polygon.size()];
            area += a.x() * b.y() - b.x() * a.y();
            centroid += a;
        }
        if (std::abs(area) * 0.5 < 1500.0) return probe;
        centroid /= static_cast<double>(polygon.size());
        // Pick a point well inside the face but away from the centre label:
        // move partway toward the corner farthest from the centre.
        QPointF far = polygon.front();
        double best = 0.0;
        for (const QPointF& corner : polygon) {
            const double distance = std::hypot(corner.x() - centroid.x(), corner.y() - centroid.y());
            if (distance > best) {
                best = distance;
                far = corner;
            }
        }
        const QPointF sample = centroid + (far - centroid) * 0.45;
        if (!polygon.containsPoint(sample, Qt::OddEvenFill)) return probe;
        probe.face = face;
        probe.point = sample;
        return probe;
    };

    std::vector<Probe> probes;
    for (int face = 0; face < box.faceCount() && probes.size() < 2; ++face) {
        const Probe probe = probeFace(face);
        if (probe.face >= 0) probes.push_back(probe);
    }
    if (probes.size() < 2) return false;

    const auto pixel = [&](const QImage& image, const QPointF& at) {
        const int x = std::clamp(static_cast<int>(std::lround(at.x())), 0, width - 1);
        const int y = std::clamp(static_cast<int>(std::lround(at.y())), 0, height - 1);
        return image.pixel(x, y);
    };
    const auto blueish = [](QRgb p) { return qBlue(p) - qRed(p) >= 15; };
    const auto warm = [](QRgb p) { return qRed(p) - qBlue(p) >= 15; };
    const auto nearClear = [clear](QRgb p) {
        return std::abs(qRed(p) - qRed(clear)) < 12 && std::abs(qGreen(p) - qGreen(clear)) < 12 &&
               std::abs(qBlue(p) - qBlue(clear)) < 12;
    };

    const Probe& first = probes[0];
    const Probe& second = probes[1];

    QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
    image.fill(clear);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    wb::drawRouterFaceCues(painter, box, camera, width, height, first.face, second.face,
                           QStringLiteral("Reference face"), QStringLiteral("Bearing face"));
    painter.end();
    image.save(QStringLiteral("render_router_cues.png"));

    const QRgb firstRef = pixel(image, first.point);
    const QRgb secondBearing = pixel(image, second.point);
    if (!blueish(firstRef) || !warm(secondBearing)) return false;

    image.fill(clear);
    painter.begin(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    wb::drawRouterFaceCues(painter, box, camera, width, height, second.face, first.face,
                           QStringLiteral("Reference face"), QStringLiteral("Bearing face"));
    painter.end();
    if (!warm(pixel(image, first.point)) || !blueish(pixel(image, second.point))) return false;

    image.fill(clear);
    painter.begin(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    wb::drawRouterFaceCues(painter, box, camera, width, height, first.face, -1,
                           QStringLiteral("Reference face"), QStringLiteral("Bearing face"));
    painter.end();
    if (!blueish(pixel(image, first.point)) || !nearClear(pixel(image, second.point))) return false;
    return true;
}

int main(int argc, char** argv)
{

    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    QSurfaceFormat::setDefaultFormat(format);

    QGuiApplication app(argc, argv);

    if (!spacingStaysUsable()) return fail("grid spacing left the usable range");
    if (!routerFaceCuesRenderOffscreen())
        return fail("router reference/bearing face cues did not render as distinct tints");

    QOffscreenSurface surface;
    surface.setFormat(format);
    surface.create();
    if (!surface.isValid()) return fail("could not create an offscreen surface");

    QOpenGLContext context;
    context.setFormat(format);
    if (!context.create() || !context.makeCurrent(&surface))
        return fail("could not create a GL context");

    QOpenGLFunctions_3_3_Core gl;
    if (!gl.initializeOpenGLFunctions()) return fail("OpenGL 3.3 core is unavailable");

    std::printf("render_smoke: GL %s | %s\n",
                reinterpret_cast<const char*>(gl.glGetString(GL_VERSION)),
                reinterpret_cast<const char*>(gl.glGetString(GL_RENDERER)));

    QOpenGLFramebufferObjectFormat fboFormat;
    fboFormat.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
    QOpenGLFramebufferObject fbo(kWidth, kHeight, fboFormat);
    if (!fbo.isValid()) return fail("could not create the framebuffer object");
    if (!fbo.bind()) return fail("could not bind the framebuffer object");

    Grid grid;
    if (!grid.initialize(&gl)) return fail("grid shaders failed to build");

    // --- Axis colours at the default view ------------------------------------
    Camera camera;
    camera.setViewport(kWidth, kHeight);
    renderFrame(gl, grid, camera);

    bool ok = true;
    const QImage defaultRaw = fbo.toImage();
    const QImage defaultFrame = defaultRaw.convertToFormat(QImage::Format_RGB32);
    defaultFrame.save(QStringLiteral("render_smoke.png"));
    if (!framebufferIsOpaque(defaultRaw)) {
        std::printf("render_smoke: the grid lowered the framebuffer alpha\n");
        ok = false;
    }

    const glm::mat4 viewProjection = camera.viewProjection();
    struct Probe {
        Axis axis;
        glm::dvec3 world;
        const char* label;
    };
    // Probe points a few hundred millimetres out, matching the millimetre-scale
    // default view (1.5 m of ground visible vertically).
    const Probe probes[] = {
        {Axis::X, {0.5, 0.0, 0.0}, "X axis at (500,0,0) mm"},
        {Axis::Y, {0.0, 0.5, 0.0}, "Y axis at (0,500,0) mm"},
        {Axis::Z, {0.0, 0.0, 0.3}, "Z axis at (0,0,300) mm"},
    };

    for (const Probe& probe : probes) {
        int px = 0;
        int py = 0;
        if (!projectToPixel(viewProjection, probe.world, px, py)) {
            std::printf("render_smoke: %s projects off-screen\n", probe.label);
            ok = false;
            continue;
        }
        const bool found = axisColourNear(defaultFrame, px, py, probe.axis);
        std::printf("render_smoke: %-22s -> pixel (%d,%d): %s\n", probe.label, px, py,
                    found ? "ok" : "MISSING");
        ok = ok && found;
    }

    const long defaultDrawn = drawnPixels(defaultFrame);
    std::printf("render_smoke: default view, %ld drawn pixels\n", defaultDrawn);
    if (defaultDrawn < 20000) {
        std::printf("render_smoke: grid appears not to have been drawn\n");
        ok = false;
    }

    // --- The grid must survive zooming in and panning -------------------------
    // Regression test: the grid used to be built around the world origin with a
    // radius proportional to the camera distance, so zooming in shrank it to
    // nothing and panning away removed it entirely.
    struct Case {
        const char* label;
        glm::dvec3 target;
        double distance;
        long minPixels;
        const char* file;
    };
    const Case cases[] = {
        {"zoomed to distance 10", {0.0, 0.0, 0.0}, 10.0, 20000, "render_zoom_10.png"},
        {"zoomed to distance 1", {0.0, 0.0, 0.0}, 1.0, 20000, "render_zoom_1.png"},
        {"zoomed to distance 0.1", {0.0, 0.0, 0.0}, 0.1, 20000, "render_zoom_0.1.png"},
        {"zoomed to distance 0.01", {0.0, 0.0, 0.0}, 0.01, 20000, "render_zoom_0.01.png"},
        {"panned to (500,500)", {500.0, 500.0, 0.0}, 2.0, 20000, "render_panned.png"},
    };

    for (const Case& testCase : cases) {
        camera.setTarget(testCase.target);
        camera.setDistance(testCase.distance);
        renderFrame(gl, grid, camera);

        const QImage frame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        frame.save(QString::fromLatin1(testCase.file));

        const long drawn = drawnPixels(frame);
        const bool enough = drawn >= testCase.minPixels;
        std::printf("render_smoke: %-24s %ld drawn pixels: %s\n", testCase.label, drawn,
                    enough ? "ok" : "TOO EMPTY");
        ok = ok && enough;
    }

    // --- Zooming the way the app does: wheel notches, cursor anchored --------
    // Regression test: the grid used to be spaced from the orbit distance, which
    // never changes in parallel projection — zoom in there and the cells stayed
    // metres wide while the view shrank to centimetres, so the ground looked
    // blank.
    {
        struct ZoomCase {
            bool orthographic;
            int notches;
            const char* label;
            const char* file;
        };
        const ZoomCase zoomCases[] = {
            {false, 60, "perspective, 60 wheel notches", "render_zoom_wheel.png"},
            {true, 40, "parallel, 40 wheel notches", "render_ortho_zoom.png"},
        };

        for (const ZoomCase& zoomCase : zoomCases) {
            Camera zoomCamera;
            zoomCamera.setViewport(kWidth, kHeight);
            zoomCamera.setOrthographic(zoomCase.orthographic);
            for (int i = 0; i < zoomCase.notches; ++i)
                zoomCamera.zoom(1.0, {kWidth * 0.5, kHeight * 0.5});

            const double cells =
                zoomCamera.viewHeight() / Grid::spacingFor(zoomCamera.viewHeight());
            renderFrame(gl, grid, zoomCamera);

            const QImage frame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
            frame.save(QString::fromLatin1(zoomCase.file));

            const long drawn = drawnPixels(frame);
            const bool enough = drawn >= 20000 && cells >= 10.0 && cells <= 60.0;
            std::printf("render_smoke: %-31s view %.4g m, %.1f cells, %ld px: %s\n",
                        zoomCase.label, zoomCamera.viewHeight(), cells, drawn,
                        enough ? "ok" : "BLANK");
            ok = ok && enough;
        }
    }

    // --- The grid must stay legible when the view is close to a face --------
    // The camera keeps a few millimetres visible at its close-up floor. The
    // grid still has to subdivide with that view instead of leaving only a
    // couple of lines.
    {
        Camera closeCamera;
        closeCamera.setViewport(kWidth, kHeight);
        closeCamera.setOrthographic(true);
        closeCamera.focus({0.0, 0.0, 0.0}, 0.0008);  // clamped to the close-up floor

        const double cells = closeCamera.viewHeight() / Grid::spacingFor(closeCamera.viewHeight());
        renderFrame(gl, grid, closeCamera);

        const QImage raw = fbo.toImage();
        const QImage frame = raw.convertToFormat(QImage::Format_RGB32);
        frame.save(QString::fromLatin1("render_zoom_close.png"));

        const long drawn = drawnPixels(frame);
        const bool opaque = framebufferIsOpaque(raw);
        if (!opaque) {
            std::printf("render_smoke: close-up grid lowered the framebuffer alpha\n");
            ok = false;
        }
        const bool enough = drawn >= 20000 && cells >= 10.0 && cells <= 60.0 && opaque;
        std::printf("render_smoke: close to a face                view %.4g m, %.1f cells, %ld px: %s\n",
                    closeCamera.viewHeight(), cells, drawn, enough ? "ok" : "BLANK");
        ok = ok && enough;
    }

    // --- The grid follows the ground the view shows -------------------------
    // Regression test: the patch was centred on the target's XY and sized from
    // the view height at the target. Zooming into geometry above the ground (a
    // box top) therefore left the visible ground outside the patch: at 0.1 m
    // with the target 0.5 m up, half the sampled rows had no grid line at all,
    // and with the target 2 m up every row was empty.
    {
        struct GroundCase {
            glm::dvec3 target;
            double distance;
            int maxBlank;
            const char* label;
            const char* file;
        };
        const GroundCase groundCases[] = {
            {{0.0, 0.0, 0.0}, 0.1, 4, "target on the ground, 0.1 m",
             "render_grid_ground.png"},
            {{0.0, 0.0, 0.5}, 0.1, 4, "target 0.5 m up, 0.1 m",
             "render_grid_elevated.png"},
            {{0.0, 0.0, 2.0}, 0.1, 4, "target 2 m up, 0.1 m",
             "render_grid_elevated_2m.png"},
        };
        const int firstRow = kHeight / 3;
        for (const GroundCase& groundCase : groundCases) {
            Camera groundCamera;
            groundCamera.setViewport(kWidth, kHeight);
            groundCamera.setTarget(groundCase.target);
            groundCamera.setDistance(groundCase.distance);
            renderFrame(gl, grid, groundCamera);

            const QImage frame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
            frame.save(QString::fromLatin1(groundCase.file));

            const int blank = blankGridRows(frame, firstRow, kHeight);
            const bool enough = blank <= groundCase.maxBlank;
            std::printf("render_smoke: %-26s %3d blank rows of %d: %s\n", groundCase.label,
                        blank, kHeight - firstRow, enough ? "ok" : "GRID MISSING");
            ok = ok && enough;
        }
    }

    // --- Millimetre detail survives a model far from the origin --------------
    // Regression test: the buffers were packed as float world positions and the
    // view matrix carried the world offset, so the same box 5 km out lost its
    // detail and no longer drew like the one at the origin.
    {
        const glm::dvec3 nearMin{0.0, 0.0, 0.0};
        const glm::dvec3 nearMax{2.0, 2.0, 1.0};
        const glm::dvec3 shift{5000.0, 5000.0, 0.0};
        const glm::dvec3 nearCentre = 0.5 * (nearMin + nearMax);
        const glm::dvec3 farCentre = nearCentre + shift;

        Camera farCamera;
        farCamera.setViewport(kWidth, kHeight);
        farCamera.setTarget(farCentre);
        // Close enough that one pixel is 0.05 mm: the float mantissa at 5 km is
        // 0.5 mm, so a world-space float buffer cannot hold this view.
        farCamera.setDistance(0.05);
        Camera nearCamera = farCamera;
        nearCamera.setTarget(nearCentre);

        MeshRenderer preciseRenderer;
        if (!preciseRenderer.initialize(&gl))
            return fail("model shaders failed to build for the precision case");

        preciseRenderer.setMesh(&gl, wb::triangulate(wb::makeBox(nearMin, nearMax)), {}, {},
                                nearCentre);
        renderFrame(gl, grid, nearCamera, &preciseRenderer, nearCentre, false);
        const QImage nearFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        nearFrame.save(QStringLiteral("render_precision_near.png"));
        const long nearDrawn = drawnPixels(nearFrame);

        preciseRenderer.setMesh(&gl, wb::triangulate(wb::makeBox(nearMin + shift,
                                                                 nearMax + shift)),
                                {}, {}, farCentre);
        renderFrame(gl, grid, farCamera, &preciseRenderer, farCentre, false);
        const QImage farFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        farFrame.save(QStringLiteral("render_precision_far.png"));
        const long farDrawn = drawnPixels(farFrame);

        const double ratio = nearDrawn > 0 ? static_cast<double>(farDrawn) / nearDrawn : 0.0;
        const bool closeEnough = nearDrawn > 5000 && std::abs(ratio - 1.0) < 0.02;
        std::printf("render_smoke: model at the origin %ld px, at 5 km %ld px (%.3f): %s\n",
                    nearDrawn, farDrawn, ratio, closeEnough ? "ok" : "DETAIL LOST");
        ok = ok && closeEnough;
    }

    // --- The ground stays on z = 0 whatever the reference is -----------------
    // Regression test: the patch was emitted with z = 0 in reference-relative
    // space, so it was drawn at world z = reference.z. The viewport's reference
    // is the document's bounds centre, so every draw or push/pull that moved
    // that centre up hoisted the whole grid with the model.
    {
        Camera groundCamera;
        groundCamera.setViewport(kWidth, kHeight);
        groundCamera.setTarget({0.0, 0.0, 0.0});
        groundCamera.setDistance(4.0);

        renderFrame(gl, grid, groundCamera);
        const QImage base = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        base.save(QStringLiteral("render_grid_reference_zero.png"));

        // A 3 m tall solid puts its bounds centre 1.5 m up, which is what the
        // viewport hands the grid as the reference.
        const glm::dvec3 lifted{0.0, 0.0, 1.5};
        renderFrame(gl, grid, groundCamera, nullptr, lifted);
        const QImage liftedFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        liftedFrame.save(QStringLiteral("render_grid_reference_lifted.png"));

        long changed = 0;
        for (int y = 0; y < kHeight; ++y) {
            const auto* a = reinterpret_cast<const QRgb*>(base.constScanLine(y));
            const auto* b = reinterpret_cast<const QRgb*>(liftedFrame.constScanLine(y));
            for (int x = 0; x < kWidth; ++x) {
                const int delta = std::abs(qRed(a[x]) - qRed(b[x])) +
                                  std::abs(qGreen(a[x]) - qGreen(b[x])) +
                                  std::abs(qBlue(a[x]) - qBlue(b[x]));
                if (delta > 6) ++changed;
            }
        }
        const long total = static_cast<long>(kWidth) * kHeight;
        const bool stable = changed <= total / 100;
        std::printf("render_smoke: grid with a lifted reference, %ld of %ld px differ: %s\n",
                    changed, total, stable ? "ok" : "GRID MOVED");
        ok = ok && stable;
    }

    // --- The grid looks the same wherever the reference sits ----------------
    // Regression test: the pattern is computed from reference-relative
    // coordinates, so a reference that moves by a fraction of a cell (the
    // document's bounds centre after each edit) could re-round the pattern and
    // make the grid appear to move with the model. Two frames that differ only
    // in the reference must be the same picture.
    {
        struct RefCase {
            glm::dvec3 reference;
            glm::dvec3 target;
            double distance;
            const char* label;
        };
        const RefCase refCases[] = {
            {{0.0, 0.0, 0.0}, {0.0, 0.0, 0.0}, 4.0, "reference at zero, 4 m"},
            {{0.37, 0.23, 0.0}, {0.0, 0.0, 0.0}, 4.0, "reference off the axes, 4 m"},
            {{2.5, 1.5, 0.75}, {0.0, 0.0, 0.0}, 4.0, "reference at a box centre, 4 m"},
            // The camera is nudged off the origin so the vertical axis does not sit
            // exactly on the pixel boundary at the centre column: which of the two
            // columns a boundary-aligned line lands on is a coin toss, not a move.
            {{0.37, 0.23, 0.0}, {0.013, 0.007, 0.0}, 0.05, "reference off the axes, 0.05 m"},
            {{2.5, 1.5, 0.75}, {0.013, 0.007, 0.0}, 0.05, "reference at a box centre, 0.05 m"},
            // Away from the world axes: separates the pattern from the axes pass.
            {{2.5, 1.5, 0.0}, {10.0, 10.0, 0.0}, 0.05, "no axes in view, 0.05 m"},
            {{12.5, 11.5, 0.75}, {10.0, 10.0, 0.0}, 0.05, "no axes in view, off cell"},
        };
        for (const RefCase& refCase : refCases) {
            Camera refCamera;
            refCamera.setViewport(kWidth, kHeight);
            refCamera.setTarget(refCase.target);
            refCamera.setDistance(refCase.distance);

            renderFrame(gl, grid, refCamera);
            const QImage base = fbo.toImage().convertToFormat(QImage::Format_RGB32);
            renderFrame(gl, grid, refCamera, nullptr, refCase.reference);
            const QImage shifted = fbo.toImage().convertToFormat(QImage::Format_RGB32);

            long changed = 0;
            long loud = 0;
            int strongest = 0;
            int minX = kWidth, maxX = -1, minY = kHeight, maxY = -1;
            for (int y = 0; y < kHeight; ++y) {
                const auto* a = reinterpret_cast<const QRgb*>(base.constScanLine(y));
                const auto* b = reinterpret_cast<const QRgb*>(shifted.constScanLine(y));
                for (int x = 0; x < kWidth; ++x) {
                    const int delta = std::abs(qRed(a[x]) - qRed(b[x])) +
                                      std::abs(qGreen(a[x]) - qGreen(b[x])) +
                                      std::abs(qBlue(a[x]) - qBlue(b[x]));
                    if (delta > 6) {
                        ++changed;
                        minX = std::min(minX, x);
                        maxX = std::max(maxX, x);
                        minY = std::min(minY, y);
                        maxY = std::max(maxY, y);
                    }
                    if (delta > 30) ++loud;
                    strongest = std::max(strongest, delta);
                }
            }
            // A grid that really moved shifts whole line edges, so it shows up as
            // many pixels changing by a lot. Rounding can still flip the odd
            // antialiased pixel, and the square where two axes cross is one of
            // them, which is what the two bounds below allow for. The loud limit
            // allows for the 1-pixel axis edge flips from reference-relative
            // float rounding: 17 on radeonsi, 15 on llvmpipe at 0.05 m (all on
            // the axes, none on the grid plane), so 24 leaves a small margin.
            const long total = static_cast<long>(kWidth) * kHeight;
            const bool same = loud <= 24 && changed <= total / 100;
            std::printf("render_smoke: %-32s %6ld px differ: %s", refCase.label, changed,
                        same ? "ok\n" : "GRID MOVED");
            if (!same) {
                std::printf(" (x %d..%d, y %d..%d, >30: %ld, max %d)\n", minX, maxX, minY, maxY,
                            loud, strongest);
                base.save(QString::fromLatin1("render_ref_base_") +
                          QString::number(changed) + QStringLiteral(".png"));
                shifted.save(QString::fromLatin1("render_ref_shift_") +
                             QString::number(changed) + QStringLiteral(".png"));
            }
            ok = ok && same;
        }
    }

    // --- Solid rendering: faces lit, edges darker ---------------------------
    const wb::Mesh box = wb::makeBox(wb::Vec3(-0.5, -0.5, 0.0), wb::Vec3(0.5, 0.5, 1.0));
    MeshRenderer meshRenderer;
    if (!meshRenderer.initialize(&gl)) return fail("model shaders failed to build");
    meshRenderer.setMesh(&gl, wb::triangulate(box));

    Camera boxCamera;
    boxCamera.setViewport(kWidth, kHeight);
    wb::Vec3 boxMin;
    wb::Vec3 boxMax;
    box.bounds(boxMin, boxMax);
    boxCamera.frame(0.5 * (boxMin + boxMax), 0.5 * glm::length(boxMax - boxMin));

    renderFrame(gl, grid, boxCamera, &meshRenderer);
    const QImage boxRaw = fbo.toImage();
    const QImage boxFrame = boxRaw.convertToFormat(QImage::Format_RGB32);
    boxFrame.save(QStringLiteral("render_box.png"));
    if (!framebufferIsOpaque(boxRaw)) {
        std::printf("render_smoke: the solid mesh pass lowered the framebuffer alpha\n");
        ok = false;
    }

    const glm::mat4 boxViewProjection = boxCamera.viewProjection();
    int faceX = 0;
    int faceY = 0;
    int edgeX = 0;
    int edgeY = 0;
    const bool faceOnScreen =
        projectToPixel(boxViewProjection, {0.0, 0.0, 1.0}, faceX, faceY);   // top face centre
    const bool edgeOnScreen =
        projectToPixel(boxViewProjection, {0.5, -0.5, 0.5}, edgeX, edgeY);  // nearest vertical edge

    int boxFaceLum = 0;
    if (!faceOnScreen || !edgeOnScreen) {
        std::printf("render_smoke: box probes project off-screen\n");
        ok = false;
    } else {
        boxFaceLum = luminance(boxFrame.pixel(faceX, faceY));
        const int edgeLum = darkestLuminanceNear(boxFrame, edgeX, edgeY);
        const int clearLum = luminance(kClear);

        std::printf("render_smoke: box top face luminance %d at (%d,%d), "
                    "edge luminance %d at (%d,%d), background %d\n",
                    boxFaceLum, faceX, faceY, edgeLum, edgeX, edgeY, clearLum);

        if (boxFaceLum > clearLum - 10 || boxFaceLum < 120) {
            std::printf("render_smoke: top face is not shaded as a solid\n");
            ok = false;
        }
        if (edgeLum >= boxFaceLum * 3 / 5) {
            std::printf("render_smoke: edges are not darker than faces\n");
            ok = false;
        }
        if (drawnPixels(boxFrame) < 100000) {
            std::printf("render_smoke: box did not fill the expected part of the view\n");
            ok = false;
        }
    }

    // --- X-ray: glassy faces, and the far corner edge comes into view --------
    if (faceOnScreen) {
        // The vertical edge diagonally opposite the eye is the one the solid
        // view hides behind the front faces.
        const glm::dvec3 eye = boxCamera.eye();
        const double oppositeX = eye.x >= 0.0 ? -0.5 : 0.5;
        const double oppositeY = eye.y >= 0.0 ? -0.5 : 0.5;
        int hiddenX = 0;
        int hiddenY = 0;
        const bool hiddenOnScreen =
            projectToPixel(boxViewProjection, {oppositeX, oppositeY, 0.5}, hiddenX, hiddenY);

        // The far vertical edge should be hidden behind the front faces in the
        // solid view and drawn in the x-ray view. Look in a small window: the
        // edge is one pixel wide and the probe is on a rounded projection.
        const int kEdgeSearch = 3;
        const int solidHiddenLum = hiddenOnScreen
                                       ? darkestLuminanceNear(boxFrame, hiddenX, hiddenY, kEdgeSearch)
                                       : 0;

        meshRenderer.setXray(true);
        renderFrame(gl, grid, boxCamera, &meshRenderer);
        const QImage xrayRaw = fbo.toImage();
        const QImage xrayFrame = xrayRaw.convertToFormat(QImage::Format_RGB32);
        xrayFrame.save(QStringLiteral("render_box_xray.png"));
        if (!framebufferIsOpaque(xrayRaw)) {
            std::printf("render_smoke: the x-ray mesh pass lowered the framebuffer alpha\n");
            ok = false;
        }

        const int xrayFaceLum = luminance(xrayFrame.pixel(faceX, faceY));
        const int xrayHiddenLum =
            hiddenOnScreen ? darkestLuminanceNear(xrayFrame, hiddenX, hiddenY, kEdgeSearch) : -1;
        std::printf("render_smoke: x-ray top face %d (solid %d), hidden corner edge %d -> %d "
                    "at (%d,%d)\n",
                    xrayFaceLum, boxFaceLum, solidHiddenLum, xrayHiddenLum, hiddenX, hiddenY);

        if (xrayFaceLum <= boxFaceLum) {
            std::printf("render_smoke: x-ray faces are not more transparent than solid ones\n");
            ok = false;
        }
        if (!hiddenOnScreen) {
            std::printf("render_smoke: the far corner of the box projects off-screen\n");
            ok = false;
        } else if (xrayHiddenLum >= solidHiddenLum - 20) {
            std::printf("render_smoke: the hidden corner edge is not visible in x-ray\n");
            ok = false;
        }

        meshRenderer.setXray(false);
        renderFrame(gl, grid, boxCamera, &meshRenderer);
        const QImage restoredFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        const int restoredFaceLum = luminance(restoredFrame.pixel(faceX, faceY));
        const int restoredHiddenLum = hiddenOnScreen
                                          ? darkestLuminanceNear(restoredFrame, hiddenX, hiddenY,
                                                                 kEdgeSearch)
                                          : -1;
        std::printf("render_smoke: solid restore top face %d, hidden corner edge %d\n",
                    restoredFaceLum, restoredHiddenLum);

        if (std::abs(restoredFaceLum - boxFaceLum) > 2) {
            std::printf("render_smoke: disabling x-ray did not restore solid face shading\n");
            ok = false;
        }
        if (hiddenOnScreen && std::abs(restoredHiddenLum - solidHiddenLum) > 2) {
            std::printf("render_smoke: disabling x-ray did not restore depth-tested edges\n");
            ok = false;
        }
    }

    // --- Section plane: only the half behind the plane is drawn -------------
    // The check is what a section is for: the model opens up along the cut, and
    // everything on the plane's positive side stops being drawn.
    {
        const auto sectionFrame = [&](bool on, double position) {
            meshRenderer.setSectionPlane(on, glm::dvec3(0.0, 0.0, 1.0), position);
            renderFrame(gl, grid, boxCamera, &meshRenderer, glm::dvec3(0.0), false);
            return fbo.toImage().convertToFormat(QImage::Format_RGB32);
        };

        const QImage whole = sectionFrame(false, 0.0);
        whole.save(QStringLiteral("render_section_whole.png"));
        const long wholeDrawn = drawnPixels(whole);
        const QRgb wholeTop = whole.pixel(faceX, faceY);

        // A point on the wall facing the camera, below the cut at z = 0.5 m.
        const glm::dvec3 eye = boxCamera.eye();
        const bool wallUsesX = std::abs(eye.x) >= std::abs(eye.y);
        const double wallSide =
            wallUsesX ? (eye.x >= 0.0 ? 0.5 : -0.5) : (eye.y >= 0.0 ? 0.5 : -0.5);
        const glm::dvec3 wallPoint = wallUsesX ? glm::dvec3(wallSide, 0.0, 0.25)
                                               : glm::dvec3(0.0, wallSide, 0.25);
        int wallX = 0;
        int wallY = 0;
        const bool wallOnScreen = projectToPixel(boxViewProjection, wallPoint, wallX, wallY);
        const int wholeWallLum = wallOnScreen ? luminance(whole.pixel(wallX, wallY)) : 0;

        const QImage half = sectionFrame(true, 0.5);
        half.save(QStringLiteral("render_section.png"));
        const long halfDrawn = drawnPixels(half);
        const int halfWallLum = wallOnScreen ? luminance(half.pixel(wallX, wallY)) : 0;
        const int halfTopLum = luminance(half.pixel(faceX, faceY));

        std::printf("render_smoke: section at z=0.5: %ld of %ld px drawn, wall %d -> %d, "
                    "top %d -> %d\n",
                    halfDrawn, wholeDrawn, wholeWallLum, halfWallLum, luminance(wholeTop),
                    halfTopLum);

        if (!wallOnScreen) {
            std::printf("render_smoke: the wall probe projects off-screen\n");
            ok = false;
        } else if (std::abs(halfWallLum - wholeWallLum) > 3) {
            std::printf("render_smoke: the section clipped the part below the plane\n");
            ok = false;
        }
        // The top of the box is above the cut, so that ray no longer lands on it.
        if (std::abs(halfTopLum - luminance(wholeTop)) < 10) {
            std::printf("render_smoke: the section did not remove the top of the box\n");
            ok = false;
        }
        if (halfDrawn == 0 || halfDrawn >= wholeDrawn * 95 / 100) {
            std::printf("render_smoke: the section did not remove roughly half the model\n");
            ok = false;
        }

        // With the plane below the box, every fragment is on the positive side,
        // so the model disappears and the background is untouched.
        const QImage empty = sectionFrame(true, -1.0);
        empty.save(QStringLiteral("render_section_all.png"));
        const long emptyDrawn = drawnPixels(empty);
        std::printf("render_smoke: section below the box draws %ld px\n", emptyDrawn);
        if (emptyDrawn != 0) {
            std::printf("render_smoke: the section did not remove the whole model\n");
            ok = false;
        }

        // Turning it off restores the picture exactly.
        const QImage restored = sectionFrame(false, 0.0);
        if (luminance(restored.pixel(faceX, faceY)) != luminance(wholeTop)) {
            std::printf("render_smoke: turning the section off did not restore the model\n");
            ok = false;
        }
    }

    // --- Drawing: a rectangle cut by a line, with the tool preview -----------
    // The M3 acceptance path, rendered the way the app renders it.
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)});

    Camera drawCamera;
    drawCamera.setViewport(kWidth, kHeight);
    drawCamera.setTarget({2.0, 1.5, 0.0});
    drawCamera.setDistance(14.0);

    wb::InferQuery query;
    query.mesh = &document.mesh();
    query.camera = &drawCamera;
    query.tolerancePixels = 6.0;

    wb::LineTool lineTool(document);
    lineTool.activate();

    glm::dvec2 corner;
    drawCamera.project({2.0, 0.0, 0.0}, corner);
    query.screen = corner;
    lineTool.click(query);
    drawCamera.project({2.0, 3.0, 0.0}, corner);
    query.screen = corner;
    lineTool.click(query);

    if (document.mesh().faceCount() != 2) {
        std::printf("render_smoke: line tool did not cut the rectangle (%d faces)\n",
                    document.mesh().faceCount());
        ok = false;
    }

    // Leave a rubber band running to the midpoint of the right edge, so the
    // overlay pass and the midpoint marker both get exercised.
    drawCamera.project({4.0, 1.5, 0.0}, corner);
    query.screen = corner;
    lineTool.hover(query);

    std::vector<float> overlay;
    const auto append = [&overlay](const wb::Vec3& a, const wb::Vec3& b, float r, float g,
                                   float bl) {
        for (const wb::Vec3& p : {a, b}) {
            overlay.push_back(static_cast<float>(p.x));
            overlay.push_back(static_cast<float>(p.y));
            overlay.push_back(static_cast<float>(p.z));
            overlay.push_back(r);
            overlay.push_back(g);
            overlay.push_back(bl);
            overlay.push_back(1.0f);
        }
    };
    const std::vector<wb::Vec3>& preview = lineTool.previewLines();
    for (std::size_t i = 0; i + 1 < preview.size(); i += 2)
        append(preview[i], preview[i + 1], 0.13f, 0.14f, 0.17f);
    if (lineTool.snap().valid) {
        const wb::Vec3 p = lineTool.snap().point;
        const double size = 4.0 * drawCamera.worldPerPixel();
        append(p - wb::Vec3(size, 0.0, 0.0), p + wb::Vec3(size, 0.0, 0.0), 0.02f, 0.62f, 0.72f);
        append(p - wb::Vec3(0.0, size, 0.0), p + wb::Vec3(0.0, size, 0.0), 0.02f, 0.62f, 0.72f);
    }

    meshRenderer.setMesh(&gl, wb::triangulate(document.mesh()));
    meshRenderer.setOverlay(&gl, overlay);
    renderFrame(gl, grid, drawCamera, &meshRenderer);

    const QImage drawFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
    drawFrame.save(QStringLiteral("render_draw.png"));

    const glm::mat4 drawViewProjection = drawCamera.viewProjection();
    int cutX = 0;
    int cutY = 0;
    int faceX2 = 0;
    int faceY2 = 0;
    int markerX = 0;
    int markerY = 0;
    const bool cutOnScreen = projectToPixel(drawViewProjection, {2.0, 1.5, 0.0}, cutX, cutY);
    const bool leftFaceOnScreen =
        projectToPixel(drawViewProjection, {1.0, 1.5, 0.0}, faceX2, faceY2);
    const bool markerOnScreen = projectToPixel(drawViewProjection, {4.0, 1.5, 0.0}, markerX,
                                               markerY);

    if (!cutOnScreen || !leftFaceOnScreen || !markerOnScreen) {
        std::printf("render_smoke: drawing probes project off-screen\n");
        ok = false;
    } else {
        const int cutLum = darkestLuminanceNear(drawFrame, cutX, cutY);
        const int faceLum = luminance(drawFrame.pixel(faceX2, faceY2));
        const int markerLum = darkestLuminanceNear(drawFrame, markerX, markerY);

        std::printf("render_smoke: split edge luminance %d, face luminance %d, "
                    "midpoint marker luminance %d\n",
                    cutLum, faceLum, markerLum);

        if (cutLum >= faceLum * 3 / 5) {
            std::printf("render_smoke: the cut edge is not visible on the face\n");
            ok = false;
        }
        // The marker is cyan rather than ink, so it only has to read as
        // clearly darker than the face it sits on.
        if (markerLum >= faceLum - 25) {
            std::printf("render_smoke: the snap marker is not drawn over the face\n");
            ok = false;
        }
    }

    // --- A typed box preview: shaded walls over a plate ---------------------
    // The rectangle tool reports four walls and a top as triangles while a height
    // is typed, and the viewport fills them at a little under a third of an
    // alpha so the face the box stands on still shows through. This is the same
    // geometry through the same overlay pass, so the look is checked here.
    {
        wb::Document previewDocument;
        previewDocument.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                                 wb::Vec3(6.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});

        wb::RectangleTool boxTool(previewDocument);
        boxTool.activate();
        wb::InferQuery boxQuery;
        boxQuery.mesh = &previewDocument.mesh();
        boxQuery.camera = &drawCamera;
        boxQuery.tolerancePixels = 6.0;
        drawCamera.project({1.0, 1.0, 0.0}, corner);
        boxQuery.screen = corner;
        boxTool.click(boxQuery);
        if (!boxTool.previewSize(2.0, 1.0, 1.0)) {
            std::printf("render_smoke: the typed height did not preview a box\n");
            ok = false;
        }

        const glm::vec3 amber = wb::overlay::kPreviewAmber;
        std::vector<float> boxLines;
        const std::vector<wb::Vec3>& outline = boxTool.previewLines();
        for (std::size_t i = 0; i + 1 < outline.size(); i += 2)
            wb::overlay::appendLine(boxLines, wb::Vec3(0.0), outline[i], outline[i + 1], amber);
        std::vector<float> boxFill;
        const std::vector<wb::Vec3>& facets = boxTool.previewFaces();
        for (std::size_t i = 0; i + 2 < facets.size(); i += 3)
            wb::overlay::appendTriangle(boxFill, wb::Vec3(0.0), facets[i], facets[i + 1],
                                        facets[i + 2], amber, 0.30f);

        meshRenderer.setMesh(&gl, wb::triangulate(previewDocument.mesh()));
        meshRenderer.setOverlay(&gl, boxLines);
        const std::vector<float> noFill;
        meshRenderer.setOverlayFill(&gl, noFill);
        renderFrame(gl, grid, drawCamera, &meshRenderer);
        const QImage outlineFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);

        meshRenderer.setOverlayFill(&gl, boxFill);
        renderFrame(gl, grid, drawCamera, &meshRenderer);
        const QImage filledFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        filledFrame.save(QStringLiteral("render_box_preview.png"));

        int changed = 0;
        for (int y = 0; y < kHeight; ++y) {
            for (int x = 0; x < kWidth; ++x) {
                if (outlineFrame.pixel(x, y) != filledFrame.pixel(x, y)) ++changed;
            }
        }

        int footX = 0, footY = 0, topX = 0, topY = 0;
        const glm::mat4 boxProjection = drawCamera.viewProjection();
        const bool boxProbes =
            projectToPixel(boxProjection, {2.0, 1.5, 0.0}, footX, footY) &&
            projectToPixel(boxProjection, {2.0, 1.5, 1.0}, topX, topY);
        if (!boxProbes) {
            std::printf("render_smoke: the box preview probes project off-screen\n");
            ok = false;
        } else {
            const QRgb plain = outlineFrame.pixel(footX, footY);
            const QRgb shaded = filledFrame.pixel(footX, footY);
            const QRgb top = filledFrame.pixel(topX, topY);
            std::printf("render_smoke: box preview moved %d px, plate %d/%d/%d -> %d/%d/%d, "
                        "shaded top %d/%d/%d\n",
                        changed, qRed(plain), qGreen(plain), qBlue(plain), qRed(shaded),
                        qGreen(shaded), qBlue(shaded), qRed(top), qGreen(top), qBlue(top));

            if (changed < 2000) {
                std::printf("render_smoke: the shaded preview is not visible\n");
                ok = false;
            }
            // Amber over the plate, not instead of it: red rises, and enough of
            // the plate's blue has to survive to prove the fill is translucent.
            if (qRed(shaded) <= qRed(plain) || qBlue(shaded) < qBlue(plain) * 2 / 5) {
                std::printf("render_smoke: the preview fill is not translucent over the plate\n");
                ok = false;
            }
            if (qRed(top) <= qBlue(top) + 20) {
                std::printf("render_smoke: the top of the preview is not warm\n");
                ok = false;
            }
        }
    }

    // --- A point drawn on its own: an amber dot in the overlay pass ---------
    // The viewport draws a point as a small camera-facing disc in amber, so it
    // reads differently from the green endpoint and blue midpoint snap markers.
    // Reproduce that marker here: the overlay fill path and the colour both get
    // exercised.
    {
        wb::Document pointDocument;
        pointDocument.addPoint({2.0, 1.5, 0.0});

        Camera pointCamera;
        pointCamera.setViewport(kWidth, kHeight);
        pointCamera.setTarget({2.0, 1.5, 0.0});
        pointCamera.setDistance(14.0);

        const wb::Vec3 point = pointDocument.points().front().position;
        const wb::Vec3 normal = glm::normalize(pointCamera.eye() - pointCamera.target());
        const double size = 4.5 * pointCamera.worldPerPixelAt(point);
        const double ring = size + 1.2 * pointCamera.worldPerPixelAt(point);

        // The same builder the viewport uses for every snap marker: an amber
        // disc inside a thin dark ring. Both are sampled below, so the marker's
        // look is checked against the pixels it actually produces.
        std::vector<float> fill;
        std::vector<float> lines;
        wb::overlay::appendPointMarker(lines, fill, wb::Vec3(0.0), point, size, ring, normal,
                                      glm::vec3(0.76f, 0.43f, 0.06f),
                                      glm::vec3(0.10f, 0.11f, 0.13f));

        meshRenderer.setMesh(&gl, wb::triangulate(pointDocument.mesh()));
        meshRenderer.setOverlay(&gl, lines);
        meshRenderer.setOverlayFill(&gl, fill);
        renderFrame(gl, grid, pointCamera, &meshRenderer);

        const QImage pointFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        pointFrame.save(QStringLiteral("render_point.png"));

        int pointX = 0;
        int pointY = 0;
        if (!projectToPixel(pointCamera.viewProjection(), point, pointX, pointY)) {
            std::printf("render_smoke: the point projects off-screen\n");
            ok = false;
        } else {
            const QRgb pixel = pointFrame.pixel(pointX, pointY);
            std::printf("render_smoke: point marker rgb %d,%d,%d at (%d,%d)\n", qRed(pixel),
                        qGreen(pixel), qBlue(pixel), pointX, pointY);
            if (qRed(pixel) < 120 || qRed(pixel) < qBlue(pixel) + 60) {
                std::printf("render_smoke: the point marker is not drawn in amber\n");
                ok = false;
            }

            // The ring sits just outside the 4.5 px disc, so five pixels out is
            // inside the dark band. It is what keeps the marker readable on a
            // pale grid and on a dark finished face alike.
            const int ringX = std::min(pointX + 5, kWidth - 1);
            const QRgb ringPixel = pointFrame.pixel(ringX, pointY);
            std::printf("render_smoke: marker ring rgb %d,%d,%d at (%d,%d)\n",
                        qRed(ringPixel), qGreen(ringPixel), qBlue(ringPixel), ringX, pointY);
            if (qGray(ringPixel) > 95) {
                std::printf("render_smoke: the point marker has no dark ring\n");
                ok = false;
            }
        }
        meshRenderer.setOverlay(&gl, {});
        meshRenderer.setOverlayFill(&gl, {});
    }

    // --- A dotted angle guide: dashes at a constant screen size -------------
    // The protractor draws its angle line in the overlay with the same dashed
    // builder the viewport uses. A solid line of the same world length is drawn
    // beside it, and how much of each is inked is compared, so "dotted" means
    // visibly less coverage than a solid line rather than merely not crashing.
    {
        wb::Document guideDocument;
        Camera guideCamera;
        guideCamera.setViewport(kWidth, kHeight);
        guideCamera.setTarget({0.0, 0.0, 0.0});
        guideCamera.setDistance(10.0);

        const wb::Vec3 dashedStart(-3.0, 0.0, 0.0);
        const wb::Vec3 dashedEnd(3.0, 0.0, 0.0);
        const wb::Vec3 solidStart(-3.0, 1.5, 0.0);
        const wb::Vec3 solidEnd(3.0, 1.5, 0.0);
        const glm::vec3 color(0.30f, 0.42f, 0.60f);
        const wb::Vec3 middle = 0.5 * (dashedStart + dashedEnd);

        std::vector<float> lines;
        wb::overlay::appendDashedLine(lines, wb::Vec3(0.0), dashedStart, dashedEnd,
                                      guideCamera.worldPerPixelAt(middle), color);
        wb::overlay::appendLine(lines, wb::Vec3(0.0), solidStart, solidEnd, color);

        meshRenderer.setMesh(&gl, wb::triangulate(guideDocument.mesh()));
        meshRenderer.setOverlay(&gl, lines);
        meshRenderer.setOverlayFill(&gl, {});
        renderFrame(gl, grid, guideCamera, &meshRenderer);

        const QImage guideFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        guideFrame.save(QStringLiteral("render_angle_guide.png"));

        // The guide's ink is blue against a neutral grid, so a pixel counts only
        // when it carries that blue bias. Grid lines are grey and must not count.
        const auto guideInk = [&guideFrame](int x, int y) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int px = x + dx;
                    const int py = y + dy;
                    if (px < 0 || py < 0 || px >= guideFrame.width() ||
                        py >= guideFrame.height())
                        continue;
                    const QRgb pixel = guideFrame.pixel(px, py);
                    if (qBlue(pixel) > qRed(pixel) + 25 && qBlue(pixel) > 110) return true;
                }
            }
            return false;
        };
        const auto coverage = [&guideCamera, &guideInk](const wb::Vec3& a, const wb::Vec3& b) {
            int ax = 0;
            int ay = 0;
            int bx = 0;
            int by = 0;
            if (!projectToPixel(guideCamera.viewProjection(), a, ax, ay) ||
                !projectToPixel(guideCamera.viewProjection(), b, bx, by))
                return -1.0;
            int drawn = 0;
            int samples = 0;
            for (int i = 20; i <= 180; ++i) {
                const double t = static_cast<double>(i) / 200.0;
                const int x = static_cast<int>(std::lround(ax + (bx - ax) * t));
                const int y = static_cast<int>(std::lround(ay + (by - ay) * t));
                ++samples;
                if (guideInk(x, y)) ++drawn;
            }
            return static_cast<double>(drawn) / samples;
        };

        const double dashedCoverage = coverage(dashedStart, dashedEnd);
        const double solidCoverage = coverage(solidStart, solidEnd);
        std::printf("render_smoke: angle guide coverage dashed %.2f solid %.2f\n",
                    dashedCoverage, solidCoverage);
        if (dashedCoverage < 0.0 || solidCoverage < 0.0) {
            std::printf("render_smoke: an angle guide line projects off-screen\n");
            ok = false;
        } else {
            if (solidCoverage < 0.85) {
                std::printf("render_smoke: the solid reference line is not drawn\n");
                ok = false;
            }
            if (dashedCoverage < 0.2 || dashedCoverage > solidCoverage * 0.9) {
                std::printf("render_smoke: the dashed line does not read as dotted\n");
                ok = false;
            }
        }
        meshRenderer.setOverlay(&gl, {});
    }

    // --- A joint preview: its mouth and the cut's depth ----------------------
    // The Joint tool produces the lines the viewport draws for a previewed
    // joint: the footprint on the face, and the walls and floor at the cut's
    // depth. Both are taken from the tool itself and sampled here, so "the
    // preview shows the depth" is measured in pixels rather than assumed.
    {
        wb::Document jointDocument;
        jointDocument.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                               wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
        constexpr double kBoard = 0.30;
        jointDocument.extrudeFace(0, kBoard);

        Camera jointCamera;
        jointCamera.setViewport(kWidth, kHeight);
        jointCamera.setTarget({0.5, 0.5, kBoard * 0.5});
        jointCamera.setDistance(2.4);

        wb::JointTool joint(jointDocument);
        joint.setPreset(wb::JointPreset::Rabbet);
        joint.previewDimensions(0.08, kBoard * 0.6);

        glm::dvec2 screen;
        if (!jointCamera.project(wb::Vec3(0.5, 0.5, kBoard), screen)) {
            std::printf("render_smoke: the joint preview point projects off-screen\n");
            ok = false;
        } else {
            wb::InferQuery jointQuery;
            jointQuery.mesh = &jointDocument.mesh();
            jointQuery.segments = &jointDocument.looseEdges();
            jointQuery.guides = &jointDocument.guides();
            jointQuery.points = &jointDocument.points();
            jointQuery.camera = &jointCamera;
            jointQuery.screen = screen;
            joint.hover(jointQuery);
        }

        if (!joint.hasFace() || joint.previewLines().empty() ||
            joint.depthPreviewLines().empty()) {
            std::printf("render_smoke: the joint preview produced no lines\n");
            ok = false;
        } else {
            std::vector<float> lines;
            const glm::vec3 mouthColor = wb::overlay::kPreviewAmber;
            const glm::vec3 depthColor = wb::overlay::kJointDepthColor;
            for (std::size_t i = 0; i + 1 < joint.previewLines().size(); i += 2)
                wb::overlay::appendLine(lines, wb::Vec3(0.0), joint.previewLines()[i],
                                        joint.previewLines()[i + 1], mouthColor);
            // Dashed, as the viewport draws them: the walls and the floor are
            // inside the board.
            for (std::size_t i = 0; i + 1 < joint.depthPreviewLines().size(); i += 2) {
                const wb::Vec3& a = joint.depthPreviewLines()[i];
                const wb::Vec3& b = joint.depthPreviewLines()[i + 1];
                wb::overlay::appendDashedLine(lines, wb::Vec3(0.0), a, b,
                                              jointCamera.worldPerPixelAt(0.5 * (a + b)),
                                              depthColor, 1.0f, wb::overlay::kJointDashedStride);
            }

            meshRenderer.setMesh(&gl, wb::triangulate(jointDocument.mesh()));
            meshRenderer.setOverlay(&gl, lines);
            meshRenderer.setOverlayFill(&gl, {});
            renderFrame(gl, grid, jointCamera, &meshRenderer);

            const QImage jointFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
            jointFrame.save(QStringLiteral("render_joint_preview.png"));

            // The preview's ink is warm — red well above blue — unlike the pale
            // cool background and the grey grid, so a grid line cannot pass for
            // a drawn joint.
            const auto jointInkAt = [&jointFrame](int x, int y) {
                if (x < 0 || y < 0 || x >= jointFrame.width() || y >= jointFrame.height())
                    return false;
                const QRgb pixel = jointFrame.pixel(x, y);
                return qRed(pixel) > qBlue(pixel) + 40 && qRed(pixel) > 130;
            };
            const auto jointInk = [&jointInkAt](int x, int y) {
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if (jointInkAt(x + dx, y + dy)) return true;
                return false;
            };
            const auto coverage = [&jointCamera, &jointInk](const wb::Vec3& a,
                                                           const wb::Vec3& b) {
                int ax = 0;
                int ay = 0;
                int bx = 0;
                int by = 0;
                if (!projectToPixel(jointCamera.viewProjection(), a, ax, ay) ||
                    !projectToPixel(jointCamera.viewProjection(), b, bx, by))
                    return -1.0;
                int drawn = 0;
                int samples = 0;
                for (int i = 20; i <= 180; ++i) {
                    const double t = static_cast<double>(i) / 200.0;
                    const int x = static_cast<int>(std::lround(ax + (bx - ax) * t));
                    const int y = static_cast<int>(std::lround(ay + (by - ay) * t));
                    ++samples;
                    if (jointInk(x, y)) ++drawn;
                }
                return static_cast<double>(drawn) / samples;
            };

            const std::vector<wb::Vec3>& mouth = joint.previewLines();
            const std::vector<wb::Vec3>& depth = joint.depthPreviewLines();
            const double mouthCoverage = coverage(mouth[0], mouth[1]);
            const double wallCoverage = coverage(depth[0], depth[1]);
            std::printf("render_smoke: joint preview coverage mouth %.2f wall %.2f\n",
                        mouthCoverage, wallCoverage);
            if (mouthCoverage < 0.85) {
                std::printf("render_smoke: the joint's footprint is not drawn\n");
                ok = false;
            }
            if (wallCoverage < 0.5) {
                std::printf("render_smoke: the joint's depth is not drawn\n");
                ok = false;
            }

            // Dashed, because the walls are inside the board: a solid wall would
            // read as geometry already cut. Both the dashed lines and a solid
            // copy are drawn from the same edges, and the dashed frame has to
            // ink fewer pixels. Sampling pixels along the projected line cannot
            // judge this: a one-pixel line lands on either side of the rounded
            // sample point depending on the driver, and the gaps have to be
            // seen whatever the rasteriser picks.
            const auto inkCount = [](const QImage& image) {
                int inked = 0;
                for (int y = 0; y < image.height(); ++y) {
                    const auto* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
                    for (int x = 0; x < image.width(); ++x) {
                        const QRgb pixel = line[x];
                        if (qRed(pixel) > qBlue(pixel) + 40 && qRed(pixel) > 130) ++inked;
                    }
                }
                return inked;
            };
            const auto renderDepthOnly = [&](bool dashed) {
                std::vector<float> depthLines;
                for (std::size_t i = 0; i + 1 < depth.size(); i += 2) {
                    const wb::Vec3& a = depth[i];
                    const wb::Vec3& b = depth[i + 1];
                    if (dashed)
                        wb::overlay::appendDashedLine(
                            depthLines, wb::Vec3(0.0), a, b,
                            jointCamera.worldPerPixelAt(0.5 * (a + b)), depthColor, 1.0f,
                            wb::overlay::kJointDashedStride);
                    else
                        wb::overlay::appendLine(depthLines, wb::Vec3(0.0), a, b, depthColor);
                }
                meshRenderer.setOverlay(&gl, depthLines);
                renderFrame(gl, grid, jointCamera, &meshRenderer);
                const QImage frame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
                return inkCount(frame);
            };
            const int dashedInk = renderDepthOnly(true);
            const int solidInk = renderDepthOnly(false);
            meshRenderer.setOverlay(&gl, lines);
            std::printf("render_smoke: joint depth ink dashed %d px, solid %d px\n", dashedInk,
                        solidInk);
            if (solidInk < 100) {
                std::printf("render_smoke: the joint's depth has no solid reference to compare\n");
                ok = false;
            } else if (dashedInk > solidInk * 90 / 100 || dashedInk < solidInk / 3) {
                std::printf("render_smoke: the joint's depth is not dashed\n");
                ok = false;
            }

            // The hidden walls and floor carry a translucent fill so the cavity
            // reads as a volume on the board's finish. Fill the same triangles
            // the viewport uses and check the footprint's centre warms up.
            const std::vector<wb::Vec3>& faces = joint.depthPreviewFaces();
            std::vector<float> fill;
            for (std::size_t i = 0; i + 2 < faces.size(); i += 3)
                wb::overlay::appendTriangle(fill, wb::Vec3(0.0), faces[i], faces[i + 1],
                                            faces[i + 2], wb::overlay::kJointDepthFillColor,
                                            wb::overlay::kJointDepthFillAlpha);
            wb::Vec3 centre(0.0);
            for (const wb::Vec3& point : mouth) centre += point;
            if (!mouth.empty()) centre /= static_cast<double>(mouth.size());
            int cx = 0;
            int cy = 0;
            const bool centreOnScreen =
                projectToPixel(jointCamera.viewProjection(), centre, cx, cy);
            const auto warmthAround = [](const QImage& image, int x, int y) {
                int warmth = 0;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) {
                        const QRgb pixel = image.pixel(x + dx, y + dy);
                        warmth = std::max(warmth, qRed(pixel) - qBlue(pixel));
                    }
                return warmth;
            };
            const bool centreInFrame = centreOnScreen && cx >= 1 && cx < kWidth - 1 &&
                                       cy >= 1 && cy < kHeight - 1;
            const int warmthBefore = centreInFrame ? warmthAround(jointFrame, cx, cy) : 0;
            meshRenderer.setOverlayFill(&gl, fill);
            renderFrame(gl, grid, jointCamera, &meshRenderer);
            const QImage jointFillFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
            jointFillFrame.save(QStringLiteral("render_joint_preview_fill.png"));
            const int warmthAfter = centreInFrame ? warmthAround(jointFillFrame, cx, cy) : 0;
            if (faces.empty() || faces.size() % 3 != 0) {
                std::printf("render_smoke: the joint preview produced no fill triangles\n");
                ok = false;
            }
            if (!centreInFrame || warmthAfter < warmthBefore + 20) {
                std::printf("render_smoke: the joint preview fill did not warm the cavity "
                            "(%d -> %d)\n",
                            warmthBefore, warmthAfter);
                ok = false;
            }
        }
        meshRenderer.setOverlay(&gl, {});
        meshRenderer.setOverlayFill(&gl, {});
    }

    // --- A face with an opening must not be filled across it ----------------
    {
        wb::Mesh holed;
        holed.addFaceWelded({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                             wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)});
        const int fill = holed.splitFaceByInnerLoop(
            0, {wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(3.0, 1.0, 0.0), wb::Vec3(3.0, 3.0, 0.0),
                wb::Vec3(1.0, 3.0, 0.0)});
        if (fill < 0 || !holed.removeFace(fill)) {
            std::printf("render_smoke: could not build a face with an opening\n");
            ok = false;
        } else {
            holed.setFaceColor(0, wb::Vec3(0.18, 0.48, 0.88));

            Camera holeCamera;
            holeCamera.setViewport(kWidth, kHeight);
            holeCamera.setTarget({2.0, 2.0, 0.0});
            holeCamera.setDistance(14.0);

            meshRenderer.setMesh(&gl, wb::triangulate(holed));
            meshRenderer.setOverlay(&gl, {});
            renderFrame(gl, grid, holeCamera, &meshRenderer);

            const QImage holeFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
            holeFrame.save(QStringLiteral("render_hole.png"));

            const glm::mat4 holeViewProjection = holeCamera.viewProjection();
            int openingX = 0;
            int openingY = 0;
            int ringX = 0;
            int ringY = 0;
            const bool projected = projectToPixel(holeViewProjection, {2.0, 2.0, 0.0}, openingX,
                                                  openingY) &&
                                   projectToPixel(holeViewProjection, {0.5, 0.5, 0.0}, ringX, ringY);
            if (!projected) {
                std::printf("render_smoke: hole probes project off-screen\n");
                ok = false;
            } else {
                const QRgb opening = holeFrame.pixel(openingX, openingY);
                const QRgb ring = holeFrame.pixel(ringX, ringY);
                const int openingBias = qBlue(opening) - qRed(opening);
                const int ringBias = qBlue(ring) - qRed(ring);
                std::printf("render_smoke: hole opening blue bias %d, ring %d\n", openingBias,
                            ringBias);
                if (ringBias < 25 || openingBias > ringBias - 25) {
                    std::printf("render_smoke: the opening is filled like the face\n");
                    ok = false;
                }
            }
        }
    }

    // --- Push/pull: an extruded face with the selection highlight -----------
    {
        wb::Document extruded;
        extruded.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                          wb::Vec3(4.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)});
        extruded.extrudeFace(0, 2.0);

        int topFace = -1;
        double highest = -1e9;
        for (int face = 0; face < extruded.mesh().faceCount(); ++face) {
            const double z = extruded.mesh().faceCenter(face).z;
            if (z > highest) {
                highest = z;
                topFace = face;
            }
        }

        Camera extrudeCamera;
        extrudeCamera.setViewport(kWidth, kHeight);
        extrudeCamera.setTarget({2.0, 1.5, 1.0});
        extrudeCamera.setDistance(14.0);

        // The marks arrive through their own path, exactly as a hover or a
        // selection change does, so this also covers the route that no longer
        // retriangulates or re-uploads the model.
        meshRenderer.setMesh(&gl, wb::triangulate(extruded.mesh()));
        meshRenderer.setFaceMarks(&gl, {topFace}, {});
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, extrudeCamera, &meshRenderer);

        const QImage frame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        frame.save(QStringLiteral("render_pushpull.png"));

        const glm::mat4 viewProjection2 = extrudeCamera.viewProjection();
        int topX = 0;
        int topY = 0;
        int sideX = 0;
        int sideY = 0;
        const bool topOnScreen = projectToPixel(viewProjection2, {2.0, 1.5, 2.0}, topX, topY);
        const bool sideOnScreen = projectToPixel(viewProjection2, {2.0, 0.0, 1.0}, sideX, sideY);

        if (extruded.mesh().faceCount() != 6 || !topOnScreen || !sideOnScreen) {
            std::printf("render_smoke: extrusion or its probes failed\n");
            ok = false;
        } else {
            // The selection stipple is the palette's cyan, so the selected top
            // carries a blue cast the walls that are not selected do not. A
            // window rather than one pixel: the dots leave plain skin between
            // them, and a sample between dots would understate the cue.
            const PatchStats top = patchStats(frame, topX, topY, 10, kInkLuminance);
            const PatchStats side = patchStats(frame, sideX, sideY, 10, kInkLuminance);
            const int topBias = meanBias(top);
            const int sideBias = meanBias(side);

            std::printf("render_smoke: selected face blue bias %d, unselected %d\n",
                        topBias, sideBias);

            if (topBias < 40 || topBias < sideBias + 20) {
                std::printf("render_smoke: the selected face is not highlighted\n");
                ok = false;
            }

            // The alternative pair swaps the palette's two colours: a muted
            // selected face, which is as much contrast as the palette can make
            // against the model, and a cyan stipple. The ink is counted over
            // the window, and plain face colour is still required to be there:
            // together those are what say stipple rather than fill.
            meshRenderer.setCuePalette(CuePalette::Muted);
            meshRenderer.setMesh(&gl, wb::triangulate(extruded.mesh()), {topFace});
            renderFrame(gl, grid, extrudeCamera, &meshRenderer);
            const QImage inkFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
            inkFrame.save(QStringLiteral("render_selection_ink.png"));
            meshRenderer.setCuePalette(CuePalette::Bright);

            const PatchStats ink = patchStats(inkFrame, topX, topY, 10, kInkLuminance);
            const PatchStats inkWall = patchStats(inkFrame, sideX, sideY, 10, kInkLuminance);
            std::printf("render_smoke: muted selection %d/%d inked, darkest %d, lightest %d; wall darkest %d\n",
                        ink.inked, ink.sampled, ink.darkest, ink.lightest, inkWall.darkest);
            if (ink.inked == 0 || ink.darkest >= inkWall.darkest - 40) {
                std::printf("render_smoke: the muted selection has no dark cue\n");
                ok = false;
            }
            if (ink.lightest < ink.darkest + 60) {
                std::printf("render_smoke: the muted selection is a fill, not a stipple\n");
                ok = false;
            }

            // Hover must not look like the selection: a stipple of dark ink on
            // the face's own shading, not a solid fill. The dots are a
            // screen-space pattern, so a small window over the face has both
            // inked and plain pixels.
            meshRenderer.setMesh(&gl, wb::triangulate(extruded.mesh()), {}, {topFace});
            renderFrame(gl, grid, extrudeCamera, &meshRenderer);
            const QImage hoverFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
            hoverFrame.save(QStringLiteral("render_hover.png"));

            int brightest = 0;
            for (int y = std::max(0, topY - 8); y <= std::min(kHeight - 1, topY + 8); ++y) {
                for (int x = std::max(0, topX - 8); x <= std::min(kWidth - 1, topX + 8); ++x)
                    brightest = std::max(brightest, luminance(hoverFrame.pixel(x, y)));
            }

            int dots = 0;
            int sampled = 0;
            for (int y = std::max(0, topY - 8); y <= std::min(kHeight - 1, topY + 8); ++y) {
                for (int x = std::max(0, topX - 8); x <= std::min(kWidth - 1, topX + 8); ++x) {
                    ++sampled;
                    if (luminance(hoverFrame.pixel(x, y)) <= brightest - 40) ++dots;
                }
            }
            std::printf("render_smoke: hovered face ink dots %d of %d px\n", dots, sampled);
            if (dots == 0 || dots >= sampled) {
                std::printf("render_smoke: the hovered face is not a dark stipple\n");
                ok = false;
            }

            // Erase-marked faces are tinted crimson so they stand out from both
            // selection and hover before the mouse button is released.
            meshRenderer.setFaceMarks(&gl, {}, {}, {topFace});
            renderFrame(gl, grid, extrudeCamera, &meshRenderer);
            const QImage dangerFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
            const QRgb dangerPixel = dangerFrame.pixel(topX, topY);
            const int redBias = qRed(dangerPixel) - qBlue(dangerPixel);
            std::printf("render_smoke: erase-marked face red bias %d at (%d,%d)\n", redBias,
                        topX, topY);
            if (redBias < 20) {
                std::printf("render_smoke: erase-marked face is not tinted crimson\n");
                ok = false;
            }

            // The dot grid is screen-space, so it is divided by the device pixel
            // ratio. Doubling that scale has to change the frame while keeping
            // the stipple: that is what a HiDPI surface asks it to do.
            meshRenderer.setPixelScale(2.0f);
            renderFrame(gl, grid, extrudeCamera, &meshRenderer);
            const QImage hidpiFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
            hidpiFrame.save(QStringLiteral("render_hover_hidpi.png"));
            meshRenderer.setPixelScale(1.0f);

            int hidpiBrightest = 0;
            for (int y = std::max(0, topY - 8); y <= std::min(kHeight - 1, topY + 8); ++y) {
                for (int x = std::max(0, topX - 8); x <= std::min(kWidth - 1, topX + 8); ++x)
                    hidpiBrightest = std::max(hidpiBrightest, luminance(hidpiFrame.pixel(x, y)));
            }

            int hidpiDots = 0;
            int changed = 0;
            for (int y = std::max(0, topY - 8); y <= std::min(kHeight - 1, topY + 8); ++y) {
                for (int x = std::max(0, topX - 8); x <= std::min(kWidth - 1, topX + 8); ++x) {
                    const QRgb pixel = hidpiFrame.pixel(x, y);
                    if (luminance(pixel) <= hidpiBrightest - 40) ++hidpiDots;
                    if (pixel != hoverFrame.pixel(x, y)) ++changed;
                }
            }
            std::printf("render_smoke: hi-dpi stipple %d dots, %d px changed\n", hidpiDots,
                        changed);
            if (hidpiDots == 0 || changed == 0) {
                std::printf("render_smoke: the dot grid did not follow the pixel scale\n");
                ok = false;
            }
        }
    }

    // --- An erase-marked linked placement tints that copy, not the base ------
    {
        wb::Document placed;
        placed.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                        wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)});
        const int component = placed.createComponent({0}, "Panel");
        const int copy = placed.addComponentInstance(component, wb::Vec3(4.0, 0.0, 0.0));

        Camera placedCamera;
        placedCamera.setViewport(kWidth, kHeight);
        placedCamera.setTarget({3.0, 1.0, 0.0});
        placedCamera.setDistance(12.0);

        meshRenderer.setMesh(&gl, wb::renderDocument(placed));
        meshRenderer.setFaceMarks(&gl, {}, {}, {}, {}, {}, {copy});
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, placedCamera, &meshRenderer);
        const QImage placedFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        placedFrame.save(QStringLiteral("render_erase_placement.png"));

        int copyX = 0;
        int copyY = 0;
        int baseX = 0;
        int baseY = 0;
        const glm::mat4 placedViewProjection = placedCamera.viewProjection();
        if (component <= 0 || copy <= 0 ||
            !projectToPixel(placedViewProjection, {5.0, 1.0, 0.0}, copyX, copyY) ||
            !projectToPixel(placedViewProjection, {1.0, 1.0, 0.0}, baseX, baseY)) {
            std::printf("render_smoke: placement probes failed\n");
            ok = false;
        } else {
            const QRgb copyPixel = placedFrame.pixel(copyX, copyY);
            const QRgb basePixel = placedFrame.pixel(baseX, baseY);
            const int copyBias = qRed(copyPixel) - qBlue(copyPixel);
            const int baseBias = qRed(basePixel) - qBlue(basePixel);
            std::printf("render_smoke: erase-marked placement red bias %d, base %d\n", copyBias,
                        baseBias);
            if (copyBias < baseBias + 20 || copyBias < 20) {
                std::printf("render_smoke: the erase-marked placement is not tinted crimson\n");
                ok = false;
            }
        }
        meshRenderer.setFaceMarks(&gl, {}, {}, {});
    }

    // --- A wood finish: warm, and a figure rather than a flat colour --------
    // The figure is a function of the connected solid's own space, so the faces
    // of one solid sample one board; this check holds the part a picture would
    // show at a glance, which is that a finished face is brown and its grain
    // varies.
    {
        wb::Document finished;
        finished.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.2, 0.0, 0.0),
                          wb::Vec3(1.2, 0.9, 0.0), wb::Vec3(0.0, 0.9, 0.0)});
        finished.setFaceFinishes({0}, wb::FaceFinish::Oak);

        Camera woodCamera;
        woodCamera.setViewport(kWidth, kHeight);
        woodCamera.setOrthographic(true);
        woodCamera.setTarget({0.6, 0.45, 0.0});
        woodCamera.setDistance(2.0);

        meshRenderer.setMesh(&gl, wb::triangulate(finished.mesh()));
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, woodCamera, &meshRenderer);
        const QImage woodFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        woodFrame.save(QStringLiteral("render_wood.png"));

        int woodPixels = 0;
        int finest = 0;
        int deepest = 255;
        for (int y = 0; y < kHeight; ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(woodFrame.constScanLine(y));
            for (int x = 0; x < kWidth; ++x) {
                const QRgb pixel = line[x];
                // Wood is warm: red well above blue, unlike the grey model face
                // and the cool clear colour behind it.
                if (qRed(pixel) - qBlue(pixel) < 40) continue;
                ++woodPixels;
                const int lum = luminance(pixel);
                finest = std::max(finest, lum);
                deepest = std::min(deepest, lum);
            }
        }
        std::printf("render_smoke: wood face %d warm px, luminance %d..%d\n", woodPixels,
                    deepest, finest);
        if (woodPixels < 40000) {
            std::printf("render_smoke: the wood face is not on screen or not warm\n");
            ok = false;
        }
        if (finest - deepest < 25) {
            std::printf("render_smoke: the wood face has no grain, it is one flat tone\n");
            ok = false;
        }
    }

    // --- A finished cube: end grain and long grain on one solid -------------
    // The flat sample above only reaches the long-grain branch. A cube shows
    // end grain on its cut faces (rings closing around the pith) as well as
    // long grain, and both have to vary rather than render as flat tones.
    {
        wb::Document cubeDoc;
        cubeDoc.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.2, 0.0, 0.0),
                         wb::Vec3(1.2, 0.9, 0.0), wb::Vec3(0.0, 0.9, 0.0)});
        cubeDoc.extrudeFace(0, 1.2);
        std::vector<int> allFaces;
        for (int face = 0; face < cubeDoc.mesh().faceCount(); ++face) allFaces.push_back(face);
        cubeDoc.applyMaterial(allFaces, wb::Material::finishOf(wb::FaceFinish::Oak));

        Camera cubeCamera;
        cubeCamera.setViewport(kWidth, kHeight);
        cubeCamera.setOrthographic(true);
        cubeCamera.focus({0.6, 0.45, 0.6}, 1.0);

        meshRenderer.setMesh(&gl, wb::triangulate(cubeDoc.mesh()));
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, cubeCamera, &meshRenderer);
        const QImage cubeFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        cubeFrame.save(QStringLiteral("render_wood_cube.png"));

        int cubePixels = 0;
        int cubeLightest = 0;
        int cubeDarkest = 255;
        for (int y = 0; y < kHeight; ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(cubeFrame.constScanLine(y));
            for (int x = 0; x < kWidth; ++x) {
                const QRgb pixel = line[x];
                if (qRed(pixel) - qBlue(pixel) < 40) continue;
                ++cubePixels;
                const int lum = luminance(pixel);
                cubeLightest = std::max(cubeLightest, lum);
                cubeDarkest = std::min(cubeDarkest, lum);
            }
        }
        std::printf("render_smoke: wood cube %d warm px, luminance %d..%d\n", cubePixels,
                    cubeDarkest, cubeLightest);
        if (cubePixels < 100000) {
            std::printf("render_smoke: the wood cube is not on screen or not warm\n");
            ok = false;
        }
        if (cubeLightest - cubeDarkest < 30) {
            std::printf("render_smoke: the wood cube has no figure, it is one flat tone\n");
            ok = false;
        }

        // A direction the model stores has to reach the shader, not stop at the
        // triangulator: the same cube with the grain turned across it must not
        // render the same.
        const std::vector<wb::Vec3> grain(
            static_cast<std::size_t>(cubeDoc.mesh().faceCount()), wb::Vec3(1.0, 0.0, 0.0));
        meshRenderer.setMesh(&gl, wb::triangulate(cubeDoc.mesh(), grain));
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, cubeCamera, &meshRenderer);
        const QImage turnedFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        turnedFrame.save(QStringLiteral("render_wood_cube_turned.png"));

        long long moved = 0;
        for (int y = 0; y < kHeight; ++y) {
            const auto* before = reinterpret_cast<const QRgb*>(cubeFrame.constScanLine(y));
            const auto* after = reinterpret_cast<const QRgb*>(turnedFrame.constScanLine(y));
            for (int x = 0; x < kWidth; ++x) {
                if (std::abs(luminance(before[x]) - luminance(after[x])) > 8) ++moved;
            }
        }
        std::printf("render_smoke: stored grain direction moved %lld px\n", moved);
        if (moved < 5000) {
            std::printf("render_smoke: a stored grain direction does not reach the shader\n");
            ok = false;
        }
    }

    // --- Brick and concrete: the two textures beside wood -------------------
    // These are new shader branches, so they are sampled like the wood: brick
    // has to read warm with light mortar courses between them, and concrete has
    // to be a neutral grey with some variation rather than one flat tone.
    {
        wb::Document textured;
        textured.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.2, 0.0, 0.0),
                          wb::Vec3(1.2, 0.9, 0.0), wb::Vec3(0.0, 0.9, 0.0)});

        Camera faceCamera;
        faceCamera.setViewport(kWidth, kHeight);
        faceCamera.setOrthographic(true);
        faceCamera.setTarget({0.6, 0.45, 0.0});
        faceCamera.setDistance(2.0);

        textured.applyMaterial({0}, wb::Material::finishOf(wb::FaceFinish::Brick));
        meshRenderer.setMesh(&gl, wb::triangulate(textured.mesh()));
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, faceCamera, &meshRenderer);
        const QImage brickFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        brickFrame.save(QStringLiteral("render_brick.png"));

        int warmPixels = 0;
        int brickLightest = 0;
        int brickDarkest = 255;
        for (int y = 0; y < kHeight; ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(brickFrame.constScanLine(y));
            for (int x = 0; x < kWidth; ++x) {
                const QRgb pixel = line[x];
                if (qRed(pixel) - qBlue(pixel) < 25) continue;
                ++warmPixels;
                const int lum = luminance(pixel);
                brickLightest = std::max(brickLightest, lum);
                brickDarkest = std::min(brickDarkest, lum);
            }
        }
        std::printf("render_smoke: brick face %d warm px, luminance %d..%d\n", warmPixels,
                    brickDarkest, brickLightest);
        if (warmPixels < 30000) {
            std::printf("render_smoke: the brick face is not on screen or not warm\n");
            ok = false;
        }
        if (brickLightest - brickDarkest < 25) {
            std::printf("render_smoke: the brick face has no courses, it is one flat tone\n");
            ok = false;
        }

        textured.applyMaterial({0}, wb::Material::finishOf(wb::FaceFinish::Concrete));
        meshRenderer.setMesh(&gl, wb::triangulate(textured.mesh()));
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, faceCamera, &meshRenderer);
        const QImage concreteFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        concreteFrame.save(QStringLiteral("render_concrete.png"));

        int greyPixels = 0;
        int concreteLightest = 0;
        int concreteDarkest = 255;
        for (int y = 0; y < kHeight; ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(concreteFrame.constScanLine(y));
            for (int x = 0; x < kWidth; ++x) {
                const QRgb pixel = line[x];
                if (std::abs(qRed(pixel) - qBlue(pixel)) > 14) continue;
                const int lum = luminance(pixel);
                if (lum < 70 || lum > 230) continue;
                ++greyPixels;
                concreteLightest = std::max(concreteLightest, lum);
                concreteDarkest = std::min(concreteDarkest, lum);
            }
        }
        std::printf("render_smoke: concrete face %d grey px, luminance %d..%d\n", greyPixels,
                    concreteDarkest, concreteLightest);
        if (greyPixels < 30000) {
            std::printf("render_smoke: the concrete face is not on screen or not grey\n");
            ok = false;
        }
        if (concreteLightest - concreteDarkest < 6) {
            std::printf("render_smoke: the concrete face has no grain, it is one flat tone\n");
            ok = false;
        }
    }

    // --- Walnut: the species table, not just one brown board ----------------
    // The second wood has to be visibly darker than the oak above, which is the
    // part of "more wood types" a picture would show at a glance.
    {
        wb::Document walnutDoc;
        walnutDoc.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.2, 0.0, 0.0),
                           wb::Vec3(1.2, 0.9, 0.0), wb::Vec3(0.0, 0.9, 0.0)});
        walnutDoc.applyMaterial({0}, wb::Material::finishOf(wb::FaceFinish::Walnut));

        Camera walnutCamera;
        walnutCamera.setViewport(kWidth, kHeight);
        walnutCamera.setOrthographic(true);
        walnutCamera.setTarget({0.6, 0.45, 0.0});
        walnutCamera.setDistance(2.0);

        meshRenderer.setMesh(&gl, wb::triangulate(walnutDoc.mesh()));
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, walnutCamera, &meshRenderer);
        const QImage walnutFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        walnutFrame.save(QStringLiteral("render_walnut.png"));

        int walnutPixels = 0;
        int walnutLightest = 0;
        for (int y = 0; y < kHeight; ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(walnutFrame.constScanLine(y));
            for (int x = 0; x < kWidth; ++x) {
                const QRgb pixel = line[x];
                if (qRed(pixel) - qBlue(pixel) < 25) continue;
                ++walnutPixels;
                walnutLightest = std::max(walnutLightest, luminance(pixel));
            }
        }
        std::printf("render_smoke: walnut face %d warm px, brightest %d\n", walnutPixels,
                    walnutLightest);
        if (walnutPixels < 30000) {
            std::printf("render_smoke: the walnut face is not on screen or not warm\n");
            ok = false;
        }
        if (walnutLightest > 180) {
            std::printf("render_smoke: walnut is not darker than oak\n");
            ok = false;
        }
    }

    // --- Checker: the pattern category --------------------------------------
    // A pattern has to be two tones, not a grey average: both the bone and the
    // charcoal squares must be present on the rendered face.
    {
        wb::Document checkerDoc;
        checkerDoc.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.2, 0.0, 0.0),
                            wb::Vec3(1.2, 0.9, 0.0), wb::Vec3(0.0, 0.9, 0.0)});
        checkerDoc.applyMaterial({0}, wb::Material::finishOf(wb::FaceFinish::Checker));

        Camera checkerCamera;
        checkerCamera.setViewport(kWidth, kHeight);
        checkerCamera.setOrthographic(true);
        checkerCamera.setTarget({0.6, 0.45, 0.0});
        checkerCamera.setDistance(2.0);

        meshRenderer.setMesh(&gl, wb::triangulate(checkerDoc.mesh()));
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, checkerCamera, &meshRenderer);
        const QImage checkerFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        checkerFrame.save(QStringLiteral("render_checker.png"));

        int lightPixels = 0;
        int darkPixels = 0;
        for (int y = 0; y < kHeight; ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(checkerFrame.constScanLine(y));
            for (int x = 0; x < kWidth; ++x) {
                const int lum = luminance(line[x]);
                if (lum > 170)
                    ++lightPixels;
                else if (lum < 70)
                    ++darkPixels;
            }
        }
        std::printf("render_smoke: checker face %d light px, %d dark px\n", lightPixels,
                    darkPixels);
        if (lightPixels < 5000 || darkPixels < 5000) {
            std::printf("render_smoke: the checker face is missing one of its two tones\n");
            ok = false;
        }
    }

    // --- Stripes: teal bands on cream, with a wandering painted edge --------
    {
        wb::Document stripeDoc;
        stripeDoc.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.2, 0.0, 0.0),
                           wb::Vec3(1.2, 0.9, 0.0), wb::Vec3(0.0, 0.9, 0.0)});
        stripeDoc.applyMaterial({0}, wb::Material::finishOf(wb::FaceFinish::Stripes));

        Camera stripeCamera;
        stripeCamera.setViewport(kWidth, kHeight);
        stripeCamera.setOrthographic(true);
        stripeCamera.setTarget({0.6, 0.45, 0.0});
        stripeCamera.setDistance(2.0);

        meshRenderer.setMesh(&gl, wb::triangulate(stripeDoc.mesh()));
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, stripeCamera, &meshRenderer);
        const QImage stripeFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        stripeFrame.save(QStringLiteral("render_stripes.png"));

        int tealPixels = 0;
        int creamPixels = 0;
        for (int y = 0; y < kHeight; ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(stripeFrame.constScanLine(y));
            for (int x = 0; x < kWidth; ++x) {
                const QRgb pixel = line[x];
                if (qGreen(pixel) > qRed(pixel) + 30 && qBlue(pixel) > qRed(pixel) + 25)
                    ++tealPixels;
                else if (qRed(pixel) > 170 && qGreen(pixel) > 150)
                    ++creamPixels;
            }
        }
        std::printf("render_smoke: stripe face %d teal px, %d cream px\n", tealPixels,
                    creamPixels);
        if (tealPixels < 20000 || creamPixels < 20000) {
            std::printf("render_smoke: the stripe face is missing one of its two tones\n");
            ok = false;
        }
    }

    // --- Herringbone: boards alternating direction, dark seams between ------
    {
        wb::Document parquetDoc;
        parquetDoc.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.2, 0.0, 0.0),
                            wb::Vec3(1.2, 0.9, 0.0), wb::Vec3(0.0, 0.9, 0.0)});
        parquetDoc.applyMaterial({0}, wb::Material::finishOf(wb::FaceFinish::Herringbone));

        Camera parquetCamera;
        parquetCamera.setViewport(kWidth, kHeight);
        parquetCamera.setOrthographic(true);
        parquetCamera.setTarget({0.6, 0.45, 0.0});
        parquetCamera.setDistance(2.0);

        meshRenderer.setMesh(&gl, wb::triangulate(parquetDoc.mesh()));
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, parquetCamera, &meshRenderer);
        const QImage parquetFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        parquetFrame.save(QStringLiteral("render_herringbone.png"));

        int boardPixels = 0;
        int seamPixels = 0;
        for (int y = 0; y < kHeight; ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(parquetFrame.constScanLine(y));
            for (int x = 0; x < kWidth; ++x) {
                const QRgb pixel = line[x];
                if (qRed(pixel) - qBlue(pixel) < 25) continue;
                const int lum = luminance(pixel);
                if (lum < 55)
                    ++seamPixels;
                else
                    ++boardPixels;
            }
        }
        std::printf("render_smoke: herringbone face %d board px, %d seam px\n", boardPixels,
                    seamPixels);
        if (boardPixels < 30000 || seamPixels < 2000) {
            std::printf("render_smoke: the herringbone face has no grain or no seams\n");
            ok = false;
        }
    }

    // --- Size and aspect-ratio independence: 40 mm cube, 40 m cube, thin plank
    for (double size : {0.04, 40.0}) {
        wb::Document doc;
        doc.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(size, 0.0, 0.0),
                     wb::Vec3(size, size, 0.0), wb::Vec3(0.0, size, 0.0)});
        doc.extrudeFace(0, size);
        std::vector<int> faces;
        for (int f = 0; f < doc.mesh().faceCount(); ++f) faces.push_back(f);
        doc.applyMaterial(faces, wb::Material::finishOf(wb::FaceFinish::Oak));

        Camera cam;
        cam.setViewport(kWidth, kHeight);
        cam.setOrthographic(true);
        cam.focus({size * 0.5, size * 0.5, size * 0.5}, size * 0.85);

        meshRenderer.setMesh(&gl, wb::triangulate(doc.mesh()));
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, cam, &meshRenderer);
        const QImage frame = fbo.toImage().convertToFormat(QImage::Format_RGB32);

        int warm = 0;
        int hi = 0;
        int lo = 255;
        for (int y = 0; y < kHeight; ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(frame.constScanLine(y));
            for (int x = 0; x < kWidth; ++x) {
                const QRgb pixel = line[x];
                if (qRed(pixel) - qBlue(pixel) < 35) continue;
                ++warm;
                const int lum = luminance(pixel);
                hi = std::max(hi, lum);
                lo = std::min(lo, lum);
            }
        }
        std::printf("render_smoke: %.2f m oak cube %d warm px, luminance %d..%d\n", size, warm, lo,
                    hi);
        if (warm < 80000 || hi - lo < 25) {
            std::printf("render_smoke: %.2f m oak cube lost its grain or warmth\n", size);
            ok = false;
        }
    }

    {
        wb::Document plankDoc;
        plankDoc.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(2.0, 0.16, 0.0), wb::Vec3(0.0, 0.16, 0.0)});
        plankDoc.extrudeFace(0, 0.04);
        std::vector<int> faces;
        for (int f = 0; f < plankDoc.mesh().faceCount(); ++f) faces.push_back(f);
        plankDoc.applyMaterial(faces, wb::Material::finishOf(wb::FaceFinish::Oak));

        Camera plankCam;
        plankCam.setViewport(kWidth, kHeight);
        plankCam.setOrthographic(true);
        plankCam.setTarget({1.0, 0.08, 0.02});
        plankCam.setDistance(1.2);

        meshRenderer.setMesh(&gl, wb::triangulate(plankDoc.mesh()));
        meshRenderer.setOverlay(&gl, {});
        renderFrame(gl, grid, plankCam, &meshRenderer);
        const QImage plankFrame = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        plankFrame.save(QStringLiteral("render_plank.png"));

        int warm = 0;
        int hi = 0;
        int lo = 255;
        for (int y = 0; y < kHeight; ++y) {
            const auto* line = reinterpret_cast<const QRgb*>(plankFrame.constScanLine(y));
            for (int x = 0; x < kWidth; ++x) {
                const QRgb pixel = line[x];
                if (qRed(pixel) - qBlue(pixel) < 35) continue;
                ++warm;
                const int lum = luminance(pixel);
                hi = std::max(hi, lum);
                lo = std::min(lo, lum);
            }
        }
        std::printf("render_smoke: 2.0x0.16x0.04 m oak plank %d warm px, luminance %d..%d\n", warm,
                    lo, hi);
        if (warm < 20000 || hi - lo < 25) {
            std::printf("render_smoke: elongated oak plank has no grain\n");
            ok = false;
        }
    }

    // --- Display styles: sketchy edges and sun shadows ----------------------
    // Sketchy edges redraw a straight edge as two hand-wobbled segments; sun
    // shadows darken ground a wall stands in front of. Both are display-only,
    // so the geometry frame is compared pixel for pixel with the style on and
    // off.
    {
        // A long rectangle whose near edge crosses a close orthographic view.
        // The kink is deterministic and its midpoint lands at the view centre.
        wb::Document sketchDoc;
        sketchDoc.addFace(
            {{-4.0, -2.0, 0.0}, {4.0, -2.0, 0.0}, {4.0, 2.0, 0.0}, {-4.0, 2.0, 0.0}});

        Camera sketchCamera;
        sketchCamera.setViewport(kWidth, kHeight);
        CameraView sketchView;
        sketchView.target = {0.0, -2.0, 0.0};
        sketchView.distance = 10.0;
        sketchView.yaw = -0.7853981633974483;
        sketchView.pitch = 0.5235987755982988;
        sketchView.orthoHeight = 0.65;
        sketchView.orthographic = true;
        if (!sketchCamera.setView(sketchView)) {
            std::printf("render_smoke: the sketchy-edge view was refused\n");
            ok = false;
        }
        const glm::mat4 sketchViewProjection = sketchCamera.viewProjection();
        const glm::dvec3 edgeA(-4.0, -2.0, 0.0);
        const glm::dvec3 edgeB(4.0, -2.0, 0.0);

        meshRenderer.setOverlay(&gl, {});
        meshRenderer.setSketchyEdges(false);
        meshRenderer.setMesh(&gl, wb::triangulate(sketchDoc.mesh()));
        renderFrame(gl, grid, sketchCamera, &meshRenderer, glm::dvec3(0.0), false);
        const QImage plainEdges = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        plainEdges.save(QStringLiteral("render_edges_plain.png"));

        meshRenderer.setSketchyEdges(true);
        meshRenderer.setMesh(&gl, wb::triangulate(sketchDoc.mesh()));
        renderFrame(gl, grid, sketchCamera, &meshRenderer, glm::dvec3(0.0), false);
        const QImage sketchyEdges = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        sketchyEdges.save(QStringLiteral("render_sketchy_edges.png"));
        meshRenderer.setSketchyEdges(false);

        const int plainDeviation =
            maxEdgeDeviation(plainEdges, sketchViewProjection, edgeA, edgeB, 0.44, 0.56);
        const int sketchyDeviation =
            maxEdgeDeviation(sketchyEdges, sketchViewProjection, edgeA, edgeB, 0.44, 0.56);
        std::printf("render_smoke: edge deviation plain %d px, sketchy %d px\n", plainDeviation,
                    sketchyDeviation);
        if (plainDeviation < 0 || plainDeviation > 2) {
            std::printf("render_smoke: the plain edge is not ruler straight\n");
            ok = false;
        }
        if (sketchyDeviation < plainDeviation + 6) {
            std::printf("render_smoke: sketchy edges did not kink the edge\n");
            ok = false;
        }
    }

    {
        // A wall standing on the ground: the sun sits on the +x side, so the
        // wall casts its shadow across the ground on the -x side. Both probes
        // lie on the ground and clear of the wall in the near top-down view.
        wb::Document shadowDoc;
        shadowDoc.addFace(
            {{-3.0, -3.0, 0.0}, {3.0, -3.0, 0.0}, {3.0, 3.0, 0.0}, {-3.0, 3.0, 0.0}});
        shadowDoc.addFace(
            {{0.0, -1.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 1.0, 2.0}, {0.0, -1.0, 2.0}});
        const wb::RenderMesh shadowMesh = wb::triangulate(shadowDoc.mesh());

        Camera shadowCamera;
        shadowCamera.setViewport(kWidth, kHeight);
        CameraView shadowView;
        shadowView.target = {0.0, 0.0, 0.0};
        shadowView.distance = 10.0;
        shadowView.yaw = 0.0;
        shadowView.pitch = 1.45;
        shadowView.orthoHeight = 7.0;
        shadowView.orthographic = true;
        if (!shadowCamera.setView(shadowView)) {
            std::printf("render_smoke: the shadow view was refused\n");
            ok = false;
        }
        const glm::mat4 shadowViewProjection = shadowCamera.viewProjection();
        int shadedX = 0;
        int shadedY = 0;
        int litX = 0;
        int litY = 0;
        const bool probesOnScreen =
            projectToPixel(shadowViewProjection, {-0.45, 0.5, 0.0}, shadedX, shadedY) &&
            projectToPixel(shadowViewProjection, {1.5, 0.5, 0.0}, litX, litY);

        meshRenderer.setOverlay(&gl, {});
        meshRenderer.setSketchyEdges(false);
        meshRenderer.setSunShadows(false);
        meshRenderer.setMesh(&gl, shadowMesh);
        renderFrame(gl, grid, shadowCamera, &meshRenderer, glm::dvec3(0.0), false);
        const QImage noShadows = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        noShadows.save(QStringLiteral("render_shadows_off.png"));

        meshRenderer.setSunShadows(true);
        renderFrame(gl, grid, shadowCamera, &meshRenderer, glm::dvec3(0.0), false);
        const QImage withShadows = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        withShadows.save(QStringLiteral("render_sun_shadows.png"));
        meshRenderer.setSunShadows(false);

        if (!probesOnScreen) {
            std::printf("render_smoke: the shadow probes project off-screen\n");
            ok = false;
        } else {
            const int offShaded = luminance(noShadows.pixel(shadedX, shadedY));
            const int onShaded = luminance(withShadows.pixel(shadedX, shadedY));
            const int offLit = luminance(noShadows.pixel(litX, litY));
            const int onLit = luminance(withShadows.pixel(litX, litY));
            std::printf("render_smoke: shadow probe %d -> %d, lit probe %d -> %d\n", offShaded,
                        onShaded, offLit, onLit);
            if (onShaded >= offShaded * 4 / 5) {
                std::printf("render_smoke: the wall cast no shadow on the ground\n");
                ok = false;
            }
            if (std::abs(onLit - offLit) > 3) {
                std::printf("render_smoke: sun shadows changed the lit ground\n");
                ok = false;
            }
        }

        // Turning the style off again has to bring back the plain frame.
        renderFrame(gl, grid, shadowCamera, &meshRenderer, glm::dvec3(0.0), false);
        const QImage restoredShadows = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        if (restoredShadows != noShadows) {
            std::printf("render_smoke: disabling sun shadows did not restore the frame\n");
            ok = false;
        }
    }

    std::printf("render_smoke: %s\n", ok ? "PASS" : "FAIL");
    std::fflush(stdout);
    return ok ? 0 : 1;
}
