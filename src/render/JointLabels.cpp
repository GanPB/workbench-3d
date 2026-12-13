#include "render/JointLabels.h"

#include <QFontMetrics>
#include <QLineF>
#include <QPen>
#include <QString>

#include <cmath>

namespace wb {
namespace {

constexpr double kLeaderPixels = 14.0;

}  // namespace

void drawJointPlacementLabels(QPainter& painter, const Camera& camera,
                              const std::vector<Vec3>& footprint,
                              const std::vector<PlacementGap>& gaps, Unit unit, int width,
                              int height)
{
    if (gaps.empty()) return;

    const glm::dvec2 viewport = camera.viewportSize();
    const double scaleX = viewport.x > 0.0 ? width / viewport.x : 1.0;
    const double scaleY = viewport.y > 0.0 ? height / viewport.y : 1.0;

    // The footprint's screen centroid, so a gap is placed towards its face edge
    // and never back over the joint.
    QPointF centroid(0.0, 0.0);
    int centroidCount = 0;
    for (const Vec3& point : footprint) {
        glm::dvec2 projected;
        if (!camera.project(point, projected)) continue;
        centroid += QPointF(projected.x * scaleX, projected.y * scaleY);
        ++centroidCount;
    }
    if (centroidCount > 0) centroid /= centroidCount;

    std::vector<QPointF> placed;
    for (const PlacementGap& gap : gaps) {
        glm::dvec2 fromProjected;
        glm::dvec2 toProjected;
        if (!camera.project(gap.from, fromProjected) || !camera.project(gap.to, toProjected))
            continue;
        const QPointF from(fromProjected.x * scaleX, fromProjected.y * scaleY);
        const QPointF to(toProjected.x * scaleX, toProjected.y * scaleY);

        // Which end is the face edge and which the footprint is not fixed by
        // the preset, so the farther one from the footprint is taken as the
        // edge: the label belongs outside that.
        const bool fromIsEdge =
            centroidCount == 0 || QLineF(from, centroid).length() >=
                                      QLineF(to, centroid).length();
        const QPointF edgePoint = fromIsEdge ? from : to;
        const QPointF innerPoint = fromIsEdge ? to : from;

        QPointF outward = edgePoint - innerPoint;
        double outwardLength = std::hypot(outward.x(), outward.y());
        if (outwardLength <= 1e-6) {
            outward = edgePoint - centroid;
            outwardLength = std::hypot(outward.x(), outward.y());
        }
        // Upright by default when the gap is too short on screen to give a
        // direction: a few pixels still deserve their number.
        QPointF unitVector(0.0, -1.0);
        if (outwardLength > 1e-6) unitVector = outward / outwardLength;

        const QString label = QString::fromStdString(wb::formatLength(gap.distance, unit));
        const QFontMetrics metrics(painter.font());
        const QRectF box = metrics.boundingRect(label).adjusted(-5.0, -3.0, 5.0, 3.0);
        QPointF centre = edgePoint + unitVector * (box.width() * 0.5 + kLeaderPixels);

        // Small faces put all four readouts close together: a box that would
        // land on one already placed steps further out along its own gap, and
        // its leader grows with it.
        for (int guard = 0; guard < 4; ++guard) {
            bool clash = false;
            for (const QPointF& other : placed) {
                if (QLineF(centre, other).length() < box.height() + 4.0) {
                    clash = true;
                    break;
                }
            }
            if (!clash) break;
            centre += unitVector * (box.height() + 4.0);
        }
        placed.push_back(centre);

        // Dotted, like the other annotations: the box is a readout, and the
        // line says which gap it measures without touching the model.
        const QPointF nearEdge = centre - unitVector * (box.width() * 0.5);
        QPen leader(QColor(67, 91, 126, 190), 1.2);
        leader.setDashPattern({1.5, 3.0});
        leader.setCapStyle(Qt::RoundCap);
        painter.setPen(leader);
        painter.setBrush(Qt::NoBrush);
        painter.drawLine(edgePoint, nearEdge);

        // Keep the readout upright. The leader already points at the gap, and the
        // headless tests paint this block into an image; a rotated painter
        // buys nothing there.
        painter.save();
        painter.translate(centre);
        painter.setPen(QPen(QColor(67, 91, 126, 210), 1.0));
        painter.setBrush(QColor(247, 249, 252, 232));
        painter.drawRoundedRect(box, 4.0, 4.0);
        painter.setPen(QColor(39, 52, 73));
        painter.drawText(box, Qt::AlignCenter, label);
        painter.restore();
    }
}

}  // namespace wb
