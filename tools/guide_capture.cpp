// Renders real models receiving each tool's edit and writes the frames of the
// Tool Guide's window demos. The frames become GIFs through
// resources/guide/assemble_guide_gifs.py, so what the guide shows is the
// software's own geometry and tools rather than a drawing of them.
//
// Build with the guide target and run from the build directory:
//     ./guide_capture && python3 ../resources/guide/assemble_guide_gifs.py
#include <QApplication>
#include <QDir>
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QPolygonF>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <vector>

#include "infer/infer.h"
#include "kernel/mesh.h"
#include "model/camera.h"
#include "model/document.h"
#include "model/document_render.h"
#include "tools/tools.h"

namespace {

constexpr int kOutW = 480;
constexpr int kOutH = 300;
constexpr int kFrames = 30;

const QColor kBack(0xee, 0xf3, 0xf7);
const QColor kInk(0x28, 0x30, 0x38);
const QColor kMuted(0x6c, 0x78, 0x83);
const QColor kAccent(0xc6, 0x4e, 0x34);
const QColor kGrid(0xdd, 0xe6, 0xed);

Camera cameraFor(const wb::Vec3& target, double height, double yaw, double pitch)
{
    Camera camera;
    camera.setViewport(kOutW, kOutH);
    CameraView view;
    view.target = target;
    view.distance = 1.0;
    view.yaw = yaw;
    view.pitch = pitch;
    view.orthoHeight = height;
    view.orthographic = true;
    camera.setView(view);
    return camera;
}

wb::InferQuery queryAt(const Camera& camera, const wb::Document& document,
                       const wb::Vec3& world)
{
    wb::InferQuery query;
    query.camera = &camera;
    query.mesh = &document.mesh();
    query.segments = &document.looseEdges();
    query.points = &document.points();
    query.guides = &document.guides();
    query.tolerancePixels = 8.0;
    glm::dvec2 screen{0.0};
    camera.project(world, screen);
    query.screen = screen;
    return query;
}

bool project(const Camera& camera, const wb::Vec3& point, QPointF* out)
{
    glm::dvec2 screen{0.0};
    if (!camera.project(point, screen)) return false;
    *out = QPointF(screen.x, screen.y);
    return true;
}

QColor finishColor(float code)
{
    switch (static_cast<int>(code)) {
        case 1: return QColor(0xb0, 0x84, 0x58);
        case 2: return QColor(0x6e, 0x4a, 0x30);
        case 3: return QColor(0xc8, 0xa8, 0x76);
        case 4: return QColor(0x7c, 0x3a, 0x2c);
        case 5: return QColor(0xb4, 0x74, 0x62);
        case 6: return QColor(0xa8, 0xa8, 0xa4);
        default: return QColor(0xcc, 0xd2, 0xd8);
    }
}

QImage renderModel(const wb::Document& document, const Camera& camera,
                   const std::set<int>& highlight = {})
{
    QImage image(kOutW, kOutH, QImage::Format_ARGB32_Premultiplied);
    image.fill(kBack);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const wb::Vec3 eye = camera.eye();
    const wb::Vec3 forward = glm::normalize(camera.target() - eye);
    const auto depthOf = [&](const wb::Vec3& point) {
        return glm::dot(point - eye, forward);
    };

    painter.setPen(QPen(kGrid, 0.7));
    for (int i = -12; i <= 12; ++i) {
        const double offset = i * 0.05;
        QPointF a;
        QPointF b;
        if (project(camera, wb::Vec3(offset, -0.6, 0.0), &a) &&
            project(camera, wb::Vec3(offset, 0.6, 0.0), &b))
            painter.drawLine(a, b);
        if (project(camera, wb::Vec3(-0.6, offset, 0.0), &a) &&
            project(camera, wb::Vec3(0.6, offset, 0.0), &b))
            painter.drawLine(a, b);
    }
    const auto axis = [&](const wb::Vec3& direction, const QColor& colour) {
        QPointF a;
        QPointF b;
        if (project(camera, wb::Vec3(0.0), &a) &&
            project(camera, direction * 0.6, &b)) {
            painter.setPen(QPen(colour, 1.0));
            painter.drawLine(a, b);
        }
    };
    axis(wb::Vec3(1.0, 0.0, 0.0), QColor(0xc6, 0x60, 0x5c));
    axis(wb::Vec3(0.0, 1.0, 0.0), QColor(0x68, 0x98, 0x6c));
    axis(wb::Vec3(0.0, 0.0, 1.0), QColor(0x6e, 0x84, 0xba));

    const wb::RenderMesh mesh = wb::renderDocument(document);
    struct Triangle {
        QPointF screen[3];
        double depth = 0.0;
        QColor colour;
    };
    std::vector<Triangle> triangles;
    triangles.reserve(static_cast<std::size_t>(mesh.triangleCount()));
    const wb::Vec3 light = glm::normalize(wb::Vec3(-0.35, -0.45, 0.82));
    for (int triangle = 0; triangle < mesh.triangleCount(); ++triangle) {
        const std::size_t vertexBase = static_cast<std::size_t>(triangle) * 9;
        wb::Vec3 corners[3];
        for (int i = 0; i < 3; ++i) {
            corners[i] = wb::Vec3(mesh.trianglePositions[vertexBase + i * 3],
                                  mesh.trianglePositions[vertexBase + i * 3 + 1],
                                  mesh.trianglePositions[vertexBase + i * 3 + 2]);
        }
        Triangle item;
        bool visible = true;
        for (int i = 0; i < 3 && visible; ++i)
            visible = project(camera, corners[i], &item.screen[i]);
        if (!visible) continue;
        const wb::Vec3 normal = glm::normalize(
            glm::cross(corners[1] - corners[0], corners[2] - corners[0]));
        const wb::Vec3 centre = (corners[0] + corners[1] + corners[2]) / 3.0;
        item.depth = depthOf(centre);
        const double lambert = 0.58 + 0.42 * std::abs(glm::dot(normal, light));
        QColor tint = finishColor(mesh.triangleFinishes.empty()
                                      ? 0.0f
                                      : mesh.triangleFinishes[static_cast<std::size_t>(triangle) * 3]);
        const std::size_t colourBase = static_cast<std::size_t>(triangle) * 12;
        if (mesh.triangleColors.size() > colourBase + 3 &&
            mesh.triangleColors[colourBase + 3] > 0.5f) {
            tint = QColor::fromRgbF(mesh.triangleColors[colourBase],
                                    mesh.triangleColors[colourBase + 1],
                                    mesh.triangleColors[colourBase + 2]);
        }
        if (!mesh.triangleFaces.empty() &&
            highlight.count(mesh.triangleFaces[static_cast<std::size_t>(triangle)])) {
            tint = tint.lighter(112);
            item.colour = QColor(int(tint.red() * 0.45 + kAccent.red() * 0.55),
                                 int(tint.green() * 0.45 + kAccent.green() * 0.55),
                                 int(tint.blue() * 0.45 + kAccent.blue() * 0.55));
        } else {
            item.colour = QColor(static_cast<int>(std::min(255.0, tint.red() * lambert)),
                                 static_cast<int>(std::min(255.0, tint.green() * lambert)),
                                 static_cast<int>(std::min(255.0, tint.blue() * lambert)));
        }
        triangles.push_back(item);
    }
    std::sort(triangles.begin(), triangles.end(),
              [](const Triangle& left, const Triangle& right) { return left.depth > right.depth; });
    painter.setPen(Qt::NoPen);
    for (const Triangle& triangle : triangles) {
        painter.setBrush(triangle.colour);
        painter.drawPolygon(QPolygonF() << triangle.screen[0] << triangle.screen[1]
                                        << triangle.screen[2]);
    }

    painter.setPen(QPen(QColor(0x4c, 0x55, 0x5d), 0.8));
    for (int i = 0; i + 1 < mesh.lineVertexCount(); i += 2) {
        QPointF a;
        QPointF b;
        const std::size_t base = static_cast<std::size_t>(i) * 3;
        if (project(camera, wb::Vec3(mesh.linePositions[base], mesh.linePositions[base + 1],
                                     mesh.linePositions[base + 2]), &a) &&
            project(camera, wb::Vec3(mesh.linePositions[base + 3], mesh.linePositions[base + 4],
                                     mesh.linePositions[base + 5]), &b))
            painter.drawLine(a, b);
    }
    painter.end();
    return image;
}

struct Stage {
    QImage image;
    wb::Vec3 focus{0.0};
};

struct Demo {
    QString name;
    QString title;
    QString caption;
    Camera camera;
    std::vector<Stage> stages;
};

void writeDemo(const QDir& out, const Demo& demo)
{
    QDir().mkpath(out.filePath(demo.name));
    const int clicks = std::max(1, static_cast<int>(demo.stages.size()) - 1);
    std::vector<int> clickFrames;
    if (clicks == 1) clickFrames = {12};
    else if (clicks == 2) clickFrames = {8, 20};
    else clickFrames = {6, 14, 22};

    std::vector<QPointF> focus;
    for (const Stage& stage : demo.stages) {
        QPointF point;
        if (!project(demo.camera, stage.focus, &point)) point = QPointF(kOutW * 0.5, kOutH * 0.45);
        focus.push_back(point);
    }
    const QPointF start(26.0, kOutH - 24.0);

    for (int frame = 0; frame < kFrames; ++frame) {
        int shown = 0;
        for (int k = 0; k < clicks && k < static_cast<int>(clickFrames.size()); ++k)
            if (frame >= clickFrames[static_cast<std::size_t>(k)]) ++shown;
        shown = std::min(shown, static_cast<int>(demo.stages.size()) - 1);

        QImage canvas = demo.stages[static_cast<std::size_t>(shown)].image;
        QPainter painter(&canvas);
        painter.setRenderHint(QPainter::Antialiasing, true);

        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(255, 255, 255, 232));
        painter.drawRoundedRect(QRectF(10, 8, kOutW - 20, 50), 8, 8);
        painter.setPen(kInk);
        QFont titleFont = painter.font();
        titleFont.setPixelSize(14);
        titleFont.setWeight(QFont::DemiBold);
        painter.setFont(titleFont);
        painter.drawText(QRect(18, 11, kOutW - 36, 18), Qt::AlignLeft | Qt::AlignVCenter,
                         demo.title);
        QFont captionFont = painter.font();
        captionFont.setPixelSize(10);
        captionFont.setWeight(QFont::Normal);
        painter.setFont(captionFont);
        painter.setPen(kMuted);
        painter.drawText(QRect(18, 29, kOutW - 36, 26), Qt::AlignLeft | Qt::TextWordWrap,
                         demo.caption);

        // The pointer travels to the first cut, clicks, moves on to the next,
        // and clicks again: every demonstrated board takes more than one edit.
        QPointF at = focus.front();
        if (frame < clickFrames.front()) {
            const double travel = std::min(1.0, frame / static_cast<double>(clickFrames.front()));
            const double eased = travel * travel * (3.0 - 2.0 * travel);
            at = start + (focus.front() - start) * eased;
        }
        for (int k = 1; k < static_cast<int>(clickFrames.size()); ++k) {
            const int from = clickFrames[static_cast<std::size_t>(k - 1)];
            const int to = clickFrames[static_cast<std::size_t>(k)];
            if (frame >= from && frame < to) {
                const double travel = (frame - from) / static_cast<double>(to - from);
                const double eased = travel * travel * (3.0 - 2.0 * travel);
                if (k < static_cast<int>(focus.size()))
                    at = focus[static_cast<std::size_t>(k - 1)] +
                         (focus[static_cast<std::size_t>(k)] - focus[static_cast<std::size_t>(k - 1)]) *
                             eased;
            } else if (frame >= to && k < static_cast<int>(focus.size())) {
                at = focus[static_cast<std::size_t>(k)];
            }
        }

        for (int k = 0; k < static_cast<int>(clickFrames.size()); ++k) {
            const int clickAt = clickFrames[static_cast<std::size_t>(k)];
            if (frame < clickAt || frame > clickAt + 6) continue;
            const double t = (frame - clickAt) / 6.0;
            const QPointF centre = focus[static_cast<std::size_t>(std::min(k + 1,
                                                                          static_cast<int>(focus.size()) - 1))];
            QColor ring(int(kAccent.red() + (kBack.red() - kAccent.red()) * t),
                        int(kAccent.green() + (kBack.green() - kAccent.green()) * t),
                        int(kAccent.blue() + (kBack.blue() - kAccent.blue()) * t));
            painter.setPen(QPen(ring, 1.4));
            painter.setBrush(Qt::NoBrush);
            painter.drawEllipse(centre, 2.0 + t * 9.0, 2.0 + t * 9.0);
            at = centre;
        }

        static const QPointF shape[] = {{0, 0},      {0, 11},    {2.8, 8.4}, {5.0, 12.6},
                                        {7.2, 11.5}, {5.0, 7.3}, {8.8, 7.3}};
        QPolygonF arrow;
        for (const QPointF& point : shape) arrow << at + point;
        painter.setPen(QPen(Qt::white, 1.0));
        painter.setBrush(QColor(0x18, 0x18, 0x18));
        painter.drawPolygon(arrow);
        painter.end();

        canvas.save(out.filePath(demo.name) +
                    QStringLiteral("/frame_%1.png").arg(frame, 3, 10, QLatin1Char('0')));
    }
    std::printf("wrote %s\n", qPrintable(demo.name));
}

wb::Document boardDocument(double length = 0.24, double thickness = 0.02, double width = 0.10)
{
    wb::Document document;
    document.addBoard(wb::Vec3(0.0, 0.0, 0.0), length, thickness, width, "Board");
    return document;
}

std::vector<int> facesOfGroup(const wb::Document& document, int groupId)
{
    std::vector<int> faces;
    for (const wb::Group& group : document.groups()) {
        if (group.id != groupId) continue;
        for (int faceId : group.faceIds) {
            const int face = document.mesh().faceIndexById(faceId);
            if (face >= 0) faces.push_back(face);
        }
    }
    return faces;
}

bool cutJoint(wb::Document& document, const Camera& camera, const wb::Vec3& point,
              wb::JointPreset preset, double width, double depth)
{
    wb::JointTool tool(document);
    tool.setFamily(wb::JointFamily::Single);
    tool.setPreset(preset);
    tool.previewDimensions(width, depth);
    tool.hover(queryAt(camera, document, point));
    return tool.click(queryAt(camera, document, point));
}

bool cutPattern(wb::Document& document, const Camera& camera, const wb::Vec3& point,
                wb::JointFamily family, double depth)
{
    wb::JointTool tool(document);
    tool.setFamily(family);
    tool.previewPattern(4, 0.02, 0.02, 10.0, depth, true);
    tool.hover(queryAt(camera, document, point));
    return tool.click(queryAt(camera, document, point));
}

void jointDemos(const QDir& out, bool* ok)
{
    const Camera top = cameraFor(wb::Vec3(0.12, 0.05, 0.01), 0.19, -0.95, 0.72);
    const Camera end = cameraFor(wb::Vec3(0.23, 0.05, 0.01), 0.15, -0.62, 0.34);

    struct Step {
        wb::JointPreset preset;
        double width;
        double depth;
        bool endFace;
        std::vector<wb::Vec3> points;
        const char* name;
        const char* title;
        const char* caption;
    };
    const Step steps[] = {
        {wb::JointPreset::Rabbet, 0.012, 0.010, false,
         {{0.12, 0.002, 0.02}, {0.12, 0.098, 0.02}}, "joint_rabbet", "Rabbet",
         "Rabbet on both long edges: a rebate all round the board."},
        {wb::JointPreset::Groove, 0.006, 0.006, false,
         {{0.12, 0.035, 0.02}, {0.12, 0.065, 0.02}}, "joint_groove", "Groove",
         "Two stopped grooves for a pair of shelves."},
        {wb::JointPreset::Dado, 0.012, 0.008, false,
         {{0.07, 0.05, 0.02}, {0.17, 0.05, 0.02}}, "joint_dado", "Dado",
         "Two dados across the board, ready for shelf ends."},
        {wb::JointPreset::HalfLap, 0.0, 0.010, true,
         {{0.23, 0.05, 0.01}}, "joint_half_lap", "Half lap",
         "Half lap at the end: half the width and half the thickness removed."},
        {wb::JointPreset::Dovetail, 0.012, 0.010, true,
         {{0.23, 0.05, 0.01}}, "joint_dovetail", "Dovetail",
         "Dovetail socket at the end, narrow at the mouth and flared inside."},
    };
    for (const Step& step : steps) {
        const Camera& camera = step.endFace ? end : top;
        wb::Document after = boardDocument();
        std::vector<Stage> stages;
        stages.push_back({renderModel(after, camera), step.points.front()});
        for (int i = 0; i < static_cast<int>(step.points.size()); ++i) {
            const bool cut = cutJoint(after, camera, step.points[static_cast<std::size_t>(i)],
                                      step.preset, step.width, step.depth);
            if (!cut) *ok = false;
            Stage stage{renderModel(after, camera),
                        step.points[static_cast<std::size_t>(
                            std::min(i + 1, static_cast<int>(step.points.size()) - 1))]};
            stages.push_back(stage);
        }
        Demo demo;
        demo.name = QString::fromLatin1(step.name);
        demo.title = QString::fromLatin1(step.title);
        demo.caption = QString::fromLatin1(step.caption);
        demo.camera = camera;
        demo.stages = std::move(stages);
        writeDemo(out, demo);
    }

    // Repeated patterns: a whole row of sockets, shown close up on the end.
    struct Pattern {
        wb::JointFamily family;
        double depth;
        const char* name;
        const char* title;
        const char* caption;
    };
    const Pattern patterns[] = {
        {wb::JointFamily::ThroughDovetail, 0.02, "joint_pattern_dovetails", "Dovetails, repeated",
         "A row of dovetails across the end, cut together as one pattern."},
        {wb::JointFamily::BoxJoint, 0.02, "joint_pattern_box", "Box joint",
         "A row of box-joint fingers across the end, cut together as one pattern."},
    };
    const Camera patternCamera = cameraFor(wb::Vec3(0.24, 0.05, 0.01), 0.18, -0.62, 0.3);
    for (const Pattern& pattern : patterns) {
        wb::Document after = boardDocument();
        std::vector<Stage> stages;
        stages.push_back({renderModel(after, patternCamera), wb::Vec3(0.24, 0.05, 0.01)});
        const bool cut = cutPattern(after, patternCamera, wb::Vec3(0.24, 0.05, 0.01),
                                    pattern.family, pattern.depth);
        if (!cut) *ok = false;
        stages.push_back({renderModel(after, patternCamera), wb::Vec3(0.24, 0.05, 0.01)});
        Demo demo;
        demo.name = QString::fromLatin1(pattern.name);
        demo.title = QString::fromLatin1(pattern.title);
        demo.caption = QString::fromLatin1(pattern.caption);
        demo.camera = patternCamera;
        demo.stages = std::move(stages);
        writeDemo(out, demo);
    }
}

int routeNear(wb::Document& document, const wb::RouterBit& bit, const wb::Vec3& near,
              bool alongX)
{
    const wb::Mesh& mesh = document.mesh();
    int best = -1;
    double bestDistance = 1e9;
    for (int edge = 0; edge < mesh.halfEdgeCount(); ++edge) {
        const wb::HalfEdge& half = mesh.halfEdges()[edge];
        if (half.twin < edge || half.face < 0 || half.next < 0) continue;
        const wb::Vec3 a = mesh.vertices()[half.origin].position;
        const wb::Vec3 b = mesh.vertices()[mesh.halfEdges()[half.next].origin].position;
        if (std::abs(a.z - b.z) > 1e-6) continue;
        const double dx = std::abs(a.x - b.x);
        const double dy = std::abs(a.y - b.y);
        if (alongX ? (dx < 0.04 || dy > 1e-6) : (dy < 0.04 || dx > 1e-6)) continue;
        const double distance = glm::length((a + b) * 0.5 - near);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = edge;
        }
    }
    if (best < 0 || bestDistance > 0.08) return 0;
    return document.routerEdge(best, bit) >= 0 ? 1 : 0;
}

void routerDemos(const QDir& out, bool* ok)
{
    const Camera camera = cameraFor(wb::Vec3(0.15, 0.05, 0.02), 0.24, -0.85, 0.55);
    const auto makeBoard = []() {
        wb::Document document;
        document.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.30, 0.05, 0.10, "Board");
        return document;
    };
    struct Step {
        wb::RouterBitKind kind;
        std::vector<std::pair<wb::Vec3, bool>> edges;
        const char* name;
        const char* title;
        const char* caption;
    };
    const Step steps[] = {
        {wb::RouterBitKind::RoundOver,
         {{{0.15, 0.0, 0.05}, true}, {{0.15, 0.1, 0.05}, true},
          {{0.0, 0.05, 0.05}, false}, {{0.3, 0.05, 0.05}, false}},
         "router_roundover", "Router: round-over",
         "All four top edges rounded over, one cut each."},
        {wb::RouterBitKind::Chamfer,
         {{{0.15, 0.0, 0.05}, true}, {{0.15, 0.1, 0.05}, true}},
         "router_chamfer", "Router: chamfer",
         "Chamfer on both long edges, meeting the short edges."},
        {wb::RouterBitKind::Rabbet,
         {{{0.15, 0.0, 0.05}, true}, {{0.15, 0.1, 0.05}, true}},
         "router_rabbet", "Router: rabbeting",
         "Rabbeting on both long edges: a step for a back panel."},
    };
    for (const Step& step : steps) {
        wb::RouterBit bit;
        bit.kind = step.kind;
        wb::Document after = makeBoard();
        std::vector<Stage> stages;
        stages.push_back({renderModel(after, camera), step.edges.front().first});
        int done = 0;
        for (const auto& edge : step.edges) {
            done += routeNear(after, bit, edge.first, edge.second);
            if (done == 0) *ok = false;
            stages.push_back({renderModel(after, camera), edge.first});
        }
        Demo demo;
        demo.name = QString::fromLatin1(step.name);
        demo.title = QString::fromLatin1(step.title);
        demo.caption = QString::fromLatin1(step.caption);
        demo.camera = camera;
        demo.stages = std::move(stages);
        writeDemo(out, demo);
    }
}

void boardStockDemo(const QDir& out)
{
    const Camera camera = cameraFor(wb::Vec3(0.28, 0.12, 0.02), 0.55, -0.9, 0.58);
    wb::Document first;
    first.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.55, 0.038, 0.089, "Board 1x4");
    wb::Document second = first;
    second.addBoard(wb::Vec3(0.0, 0.14, 0.0), 0.40, 0.038, 0.089, "Board 2x4");
    wb::Document third = second;
    third.addBoard(wb::Vec3(0.0, 0.28, 0.0), 0.30, 0.038, 0.089, "Board 2x4");
    Demo demo;
    demo.name = QStringLiteral("board_stock");
    demo.title = QStringLiteral("Board stock");
    demo.caption = QStringLiteral("Boards placed one after another at the chosen stock size.");
    demo.camera = camera;
    demo.stages = {{renderModel(first, camera), wb::Vec3(0.0, 0.12, 0.02)},
                   {renderModel(second, camera), wb::Vec3(0.0, 0.26, 0.02)},
                   {renderModel(third, camera), wb::Vec3(0.0, 0.26, 0.02)}};
    writeDemo(out, demo);
}

void materialsDemo(const QDir& out)
{
    const Camera camera = cameraFor(wb::Vec3(0.12, 0.08, 0.0), 0.30, -0.9, 0.5);
    wb::Document plain;
    const int oakBoard = plain.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.24, 0.02, 0.10, "Oak");
    const int walnutBoard = plain.addBoard(wb::Vec3(0.0, 0.14, 0.0), 0.24, 0.02, 0.10, "Walnut");
    wb::Document oak = plain;
    oak.setFaceFinishes(facesOfGroup(oak, oakBoard), wb::FaceFinish::Oak);
    wb::Document both = oak;
    both.setFaceFinishes(facesOfGroup(both, walnutBoard), wb::FaceFinish::Walnut);
    Demo demo;
    demo.name = QStringLiteral("materials");
    demo.title = QStringLiteral("Materials and Paint");
    demo.caption = QStringLiteral("Paint fills each board: oak first, then walnut beside it.");
    demo.camera = camera;
    demo.stages = {{renderModel(plain, camera), wb::Vec3(0.12, 0.05, 0.02)},
                   {renderModel(oak, camera), wb::Vec3(0.12, 0.19, 0.02)},
                   {renderModel(both, camera), wb::Vec3(0.12, 0.19, 0.02)}};
    writeDemo(out, demo);
}

void groupsDemo(const QDir& out)
{
    const Camera camera = cameraFor(wb::Vec3(0.20, 0.09, 0.0), 0.34, -0.9, 0.5);
    wb::Document plain;
    plain.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.20, 0.02, 0.10, "Rail");
    plain.addBoard(wb::Vec3(0.0, 0.12, 0.0), 0.20, 0.02, 0.10, "Stile");
    wb::Document grouped = plain;
    std::vector<int> faces;
    for (int face = 0; face < grouped.mesh().faceCount(); ++face) faces.push_back(face);
    const int group = grouped.createGroup(faces, "Frame");
    std::set<int> highlight;
    for (int face : faces)
        if (grouped.groupIdForFace(face) == group) highlight.insert(face);
    wb::Document moved = grouped;
    std::vector<int> vertices;
    for (int face : facesOfGroup(moved, group))
        for (int vertex : moved.mesh().faceLoop(face))
            if (std::find(vertices.begin(), vertices.end(), vertex) == vertices.end())
                vertices.push_back(vertex);
    moved.moveVertices(vertices, wb::Vec3(0.06, 0.0, 0.0));
    Demo demo;
    demo.name = QStringLiteral("groups_components");
    demo.title = QStringLiteral("Groups and Components");
    demo.caption = QStringLiteral("Both boards made a group, then moved together as one object.");
    demo.camera = camera;
    demo.stages = {{renderModel(plain, camera), wb::Vec3(0.10, 0.06, 0.02)},
                   {renderModel(grouped, camera, highlight), wb::Vec3(0.10, 0.06, 0.02)},
                   {renderModel(moved, camera, highlight), wb::Vec3(0.16, 0.06, 0.02)}};
    writeDemo(out, demo);
}

}  // namespace

int main(int argc, char** argv)
{
    qputenv("QT_QPA_PLATFORM", QByteArray("offscreen"));
    QApplication app(argc, argv);
    QDir out(QDir::current().filePath(QStringLiteral("guide_frames")));
    QDir(out.path()).removeRecursively();
    QDir().mkpath(out.path());

    bool ok = true;
    jointDemos(out, &ok);
    routerDemos(out, &ok);
    boardStockDemo(out);
    materialsDemo(out);
    groupsDemo(out);
    std::printf("capture %s\n", ok ? "complete" : "had refusals");
    return ok ? 0 : 1;
}
