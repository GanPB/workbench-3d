#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Protractor
// ---------------------------------------------------------------------------

void ProtractorTool::activate()
{
    hasPivot_ = false;
    hasBase_ = false;
    directionValid_ = false;
    measured_ = 0.0;
    baseRadius_ = 0.0;
    snap_ = SnapHit{};
    plane_ = ShapePlane{};
    preview_.clear();
}

bool ProtractorTool::directionTo(const Vec3& point, Vec3* direction) const
{
    Vec3 relative = point - pivot_;
    // The angle is a projection onto the measuring plane, so a point snapped
    // off that plane still gives the angle its edge makes in the plane. This is
    // what lets the second edge be picked on the geometry behind the face.
    relative -= plane_.normal * glm::dot(relative, plane_.normal);
    const double length = glm::length(relative);
    if (length <= kGeometryEpsilon) return false;
    *direction = relative / length;
    return true;
}

double ProtractorTool::angle() const
{
    if (!hasBase_ || !directionValid_) return 0.0;
    const double dot = glm::clamp(glm::dot(baseDirection_, cursorDirection_), -1.0, 1.0);
    return std::acos(dot);
}

void ProtractorTool::hover(const InferQuery& query)
{
    InferQuery local = query;
    SnapHit hit = infer(local);
    if (hasPivot_) {
        // Only a fallback is moved onto the plane; a corner or edge the cursor
        // actually snapped to stays where the geometry is.
        hit = planeFallback(local, plane_, hit);
    }
    snap_ = hit;

    directionValid_ = false;
    if (hasPivot_ && snap_.valid)
        directionValid_ = directionTo(snap_.point, &cursorDirection_);

    updatePreview();
}

bool ProtractorTool::click(const InferQuery& query)
{
    hover(query);
    if (!snap_.valid) return false;

    if (!hasPivot_) {
        pivot_ = snap_.point;
        plane_ = planeAt(query, snap_);
        plane_.origin = pivot_;
        hasPivot_ = true;
        hasBase_ = false;
        directionValid_ = false;
        preview_.clear();
        return false;
    }

    Vec3 direction(0.0);
    if (!directionTo(snap_.point, &direction)) return false;

    if (!hasBase_) {
        basePoint_ = snap_.point;
        baseDirection_ = direction;
        baseRadius_ = glm::length(glm::dot(snap_.point - pivot_, direction) * direction);
        hasBase_ = true;
        cursorDirection_ = direction;
        directionValid_ = true;
        updatePreview();
        return false;
    }

    if (!directionValid_) return false;

    // The reading is kept and the second edge stays on the canvas as a dashed
    // guide through the corner, so the next line or rectangle can be drawn
    // against it. A guide, not an edge: it snaps (On Guide) but never cuts or
    // push/pulls. One undo step.
    const Vec3 end = pivot_ + cursorDirection_ * baseRadius_;
    measured_ = angle();
    const bool changed = document_.addGuide(pivot_, end, true);

    // The corner is dropped so the next angle starts from a fresh click.
    hasPivot_ = false;
    hasBase_ = false;
    directionValid_ = false;
    baseRadius_ = 0.0;
    preview_.clear();
    return changed;
}

void ProtractorTool::updatePreview()
{
    preview_.clear();
    if (!hasBase_ || !directionValid_ || baseRadius_ <= kGeometryEpsilon) return;

    const Vec3 first = pivot_ + baseDirection_ * baseRadius_;
    const Vec3 second = pivot_ + cursorDirection_ * baseRadius_;
    preview_.push_back(pivot_);
    preview_.push_back(first);
    preview_.push_back(pivot_);
    preview_.push_back(second);

    // Arc the short way round, in the measuring plane, from the first edge to
    // the second. The sign comes from which side of the first direction the
    // cursor lies on, so the arc follows the pointer instead of always taking
    // the same half turn.
    const Vec3 side = glm::cross(plane_.normal, baseDirection_);
    const double sweep = std::atan2(glm::dot(cursorDirection_, side),
                                    glm::dot(cursorDirection_, baseDirection_));
    constexpr int kArcSegments = 24;
    Vec3 previous = first;
    for (int i = 1; i <= kArcSegments; ++i) {
        const double t = sweep * static_cast<double>(i) / kArcSegments;
        const Vec3 point =
            pivot_ + (baseDirection_ * std::cos(t) + side * std::sin(t)) * baseRadius_;
        preview_.push_back(previous);
        preview_.push_back(point);
        previous = point;
    }
}

Prompt ProtractorTool::prompt(Unit) const
{
    if (!hasPivot_ && measured_ > kGeometryEpsilon)
        return {"Protractor: %1 - click the corner to measure another angle", nullptr,
                degreesText(measured_)};
    if (!hasPivot_) return {"Protractor: click the corner of the angle"};
    if (!hasBase_) return {"Protractor: click a point along the first edge"};
    return {"Protractor: %1 - move to read the angle, then click to leave a guide", nullptr,
            degreesText(angle())};
}

}  // namespace wb
