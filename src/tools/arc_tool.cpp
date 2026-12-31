#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Arc
// ---------------------------------------------------------------------------

namespace {

std::vector<Vec3> sampleArc(const Vec3& a, const Vec3& b, const Vec3& bulge)
{
    std::vector<Vec3> points;
    const Vec3 normal = glm::cross(b - a, bulge - a);
    const double normalLength = glm::length(normal);
    if (normalLength <= kGeometryEpsilon) {
        points = {a, b};
        return points;
    }

    const Vec3 n = normal / normalLength;
    const Vec3 u = glm::normalize(b - a);
    const Vec3 v = glm::cross(n, u);
    const auto flat = [&](const Vec3& p) {
        const Vec3 relative = p - a;
        return glm::dvec2(glm::dot(relative, u), glm::dot(relative, v));
    };

    const glm::dvec2 a2 = flat(a);
    const glm::dvec2 b2 = flat(b);
    const glm::dvec2 c2 = flat(bulge);
    const double d = 2.0 * (a2.x * (b2.y - c2.y) + b2.x * (c2.y - a2.y) +
                            c2.x * (a2.y - b2.y));
    if (std::abs(d) <= kGeometryEpsilon) {
        points = {a, b};
        return points;
    }

    const double aSq = a2.x * a2.x + a2.y * a2.y;
    const double bSq = b2.x * b2.x + b2.y * b2.y;
    const double cSq = c2.x * c2.x + c2.y * c2.y;
    const glm::dvec2 centre((aSq * (b2.y - c2.y) + bSq * (c2.y - a2.y) +
                             cSq * (a2.y - b2.y)) / d,
                            (aSq * (c2.x - b2.x) + bSq * (a2.x - c2.x) +
                             cSq * (b2.x - a2.x)) / d);
    const double radius = glm::length(a2 - centre);

    const double angleA = std::atan2(a2.y - centre.y, a2.x - centre.x);
    const double angleB = std::atan2(b2.y - centre.y, b2.x - centre.x);
    const double angleC = std::atan2(c2.y - centre.y, c2.x - centre.x);
    const auto wrap = [](double angle) {
        while (angle < 0.0) angle += kTwoPi;
        while (angle >= kTwoPi) angle -= kTwoPi;
        return angle;
    };

    const double ccw = wrap(angleB - angleA);
    const double bulgeOffset = wrap(angleC - angleA);
    const double sweep = bulgeOffset <= ccw + 1e-9 ? ccw : ccw - kTwoPi;

    const int segments = std::max(6, static_cast<int>(std::ceil(std::abs(sweep) / kTwoPi * 24.0)));

    // The bulge point becomes a vertex of the chain. Even spacing alone can
    // leave the nearest sample a few degrees off it — half a circle rounded to
    // 13 segments misses its apex by 14 degrees — so the curve would not pass
    // through the distance that was clicked or typed, and whether it did
    // depended on which way the segment count rounded.
    std::vector<double> fractions;
    fractions.reserve(static_cast<std::size_t>(segments) + 2);
    for (int i = 0; i <= segments; ++i)
        fractions.push_back(static_cast<double>(i) / segments);

    double bulgeFraction = angleC - angleA;
    if (sweep < 0.0) {
        while (bulgeFraction > 0.0) bulgeFraction -= kTwoPi;
    } else {
        while (bulgeFraction < 0.0) bulgeFraction += kTwoPi;
    }
    bulgeFraction /= sweep;
    if (bulgeFraction > 0.0 && bulgeFraction < 1.0) {
        fractions.push_back(bulgeFraction);
        std::sort(fractions.begin(), fractions.end());
        fractions.erase(std::unique(fractions.begin(), fractions.end(),
                                    [](double left, double right) {
                                        return right - left < 1e-9;
                                    }),
                        fractions.end());
    }

    points.reserve(fractions.size());
    for (double fraction : fractions) {
        const double angle = angleA + sweep * fraction;
        points.push_back(a + u * (centre.x + radius * std::cos(angle)) +
                         v * (centre.y + radius * std::sin(angle)));
    }
    return points;
}

}  // namespace

void ArcTool::activate()
{
    hasStart_ = false;
    hasEnd_ = false;
    snap_ = SnapHit{};
    plane_ = ShapePlane{};
    preview_.clear();
}

void ArcTool::hover(const InferQuery& query)
{
    if (!query.camera) {
        snap_ = SnapHit{};
        preview_.clear();
        return;
    }

    snap_ = hasStart_ ? planeSnap(query, plane_, &start_) : infer(query);
    if (snap_.valid) cursor_ = snap_.point;
    updatePreview();
}

bool ArcTool::click(const InferQuery& query)
{
    hover(query);
    if (!snap_.valid) return false;

    if (!hasStart_) {
        plane_ = planeAt(query, snap_);
        if (!plane_.valid) return false;
        start_ = plane_.origin;
        hasStart_ = true;
        cursor_ = start_;
        updatePreview();
        return false;
    }
    if (!hasEnd_) {
        if (glm::distance(snap_.point, start_) <= kWeldTolerance) return false;
        end_ = snap_.point;
        hasEnd_ = true;
        updatePreview();
        return false;
    }
    return commit(snap_.point);
}

void ArcTool::updatePreview()
{
    preview_.clear();
    if (!hasStart_) return;
    if (!hasEnd_) {
        if (snap_.valid && glm::distance(cursor_, start_) > kWeldTolerance)
            preview_ = {start_, cursor_};
        return;
    }

    const std::vector<Vec3> points = sampleArc(start_, end_, snap_.valid ? cursor_ : end_);
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        preview_.push_back(points[i]);
        preview_.push_back(points[i + 1]);
    }
}

Vec3 ArcTool::bulgePoint(double bulge) const
{
    const Vec3 chord = end_ - start_;
    const double length = glm::length(chord);
    if (length <= kWeldTolerance) return end_;

    const Vec3 direction = chord / length;
    Vec3 perpendicular = glm::cross(plane_.normal, direction);
    const double perpendicularLength = glm::length(perpendicular);
    if (perpendicularLength <= kGeometryEpsilon) return end_;
    perpendicular /= perpendicularLength;

    const Vec3 middle = (start_ + end_) * 0.5;
    // Type a positive distance and the arc bulges the way the cursor is
    // already pointing, so typing does not flip the curve under the pointer.
    // A cursor on the chord itself decides nothing: that dot product is then
    // zero, and the sign of a rounded zero is noise, so the plane's own
    // perpendicular wins. Without the dead band the same typed bulge curved up
    // on GCC and down on MSVC.
    const double side = glm::dot(cursor_ - middle, perpendicular);
    if (side < 0.0 && std::abs(side) > kWeldTolerance) perpendicular = -perpendicular;
    return middle + perpendicular * bulge;
}

bool ArcTool::applyBulge(double bulge)
{
    if (!hasStart_ || !hasEnd_ || bulge <= kWeldTolerance) return false;
    return commit(bulgePoint(bulge));
}

bool ArcTool::previewBulge(double bulge)
{
    if (!hasStart_ || !hasEnd_ || bulge <= kWeldTolerance) return false;
    cursor_ = bulgePoint(bulge);
    updatePreview();
    return true;
}

bool ArcTool::commit(const Vec3& bulge)
{
    if (!hasStart_ || !hasEnd_) return false;
    std::vector<Vec3> points = sampleArc(start_, end_, bulge);
    if (points.size() < 2) return false;

    // Keep the arc's segments hard: soft segments are not drawn, and an arc
    // drawn across a face was invisible until it was softened by hand.
    const bool changed = document_.addPolyline(points, false);
    hasStart_ = false;
    hasEnd_ = false;
    preview_.clear();
    return changed;
}

Prompt ArcTool::prompt(Unit unit) const
{
    (void)unit;
    if (!hasStart_) return {"Arc: click the start"};
    if (!hasEnd_) return {"Arc: click the end"};
    return {"Arc: move the bulge and click, or type the bulge distance"};
}

}  // namespace wb
