#include "render/RouterCues.h"

#include "kernel/mesh.h"
#include "model/camera.h"

#include <QColor>
#include <QPainter>
#include <QPen>
#include <QPointF>
#include <QPolygonF>
#include <QString>

namespace wb {

void drawRouterFaceCues(QPainter& painter, const Mesh& mesh, const Camera& camera,
                        double width, double height, int referenceFace, int bearingFace,
                        const QString& referenceLabel, const QString& bearingLabel)
{
    const glm::dvec2 viewport = camera.viewportSize();
    const double scaleX = viewport.x > 0.0 ? width / viewport.x : 1.0;
    const double scaleY = viewport.y > 0.0 ? height / viewport.y : 1.0;

    const auto paintFace = [&](int face, const QColor& fill, const QColor& border,
                               const QString& label) {
        if (face < 0 || face >= mesh.faceCount()) return;
        const std::vector<int> loop = mesh.faceLoop(face);
        if (loop.size() < 3) return;
        QPolygonF polygon;
        for (int vertex : loop) {
            if (vertex < 0 || vertex >= mesh.vertexCount()) return;
            glm::dvec2 projected;
            if (!camera.project(mesh.vertices()[vertex].position, projected)) return;
            polygon << QPointF(projected.x * scaleX, projected.y * scaleY);
        }
        painter.save();
        painter.setPen(QPen(border, 1.6));
        painter.setBrush(fill);
        painter.drawPolygon(polygon);
        glm::dvec2 centre;
        if (camera.project(mesh.faceCenter(face), centre)) {
            const QPointF at(centre.x * scaleX + 6.0, centre.y * scaleY - 6.0);
            painter.setPen(border.darker(130));
            painter.drawText(at, label);
        }
        painter.restore();
    };

    paintFace(referenceFace, QColor(56, 189, 248, 64), QColor(3, 105, 161, 220), referenceLabel);
    if (bearingFace >= 0)
        paintFace(bearingFace, QColor(245, 158, 11, 76), QColor(180, 83, 9, 220), bearingLabel);
}

}  // namespace wb
