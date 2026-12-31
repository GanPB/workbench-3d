#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Circle / polygon
// ---------------------------------------------------------------------------

namespace {
/// The closed polyline of a circle or polygon in its plane. Shared by the
/// pending shape and by a typed correction of the shape just committed.
std::vector<Vec3> circleLoop(const ShapePlane& plane, const Vec3& centre, double radius,
                             int segments)
{
    std::vector<Vec3> points;
    points.reserve(static_cast<std::size_t>(segments));
    for (int i = 0; i < segments; ++i) {
        const double angle = kTwoPi * static_cast<double>(i) / static_cast<double>(segments);
        points.push_back(centre + plane.u * (radius * std::cos(angle)) +
                         plane.v * (radius * std::sin(angle)));
    }
    return points;
}
}  // namespace

void CircleTool::activate()
{
    hasCentre_ = false;
    hasLast_ = false;
    radius_ = 0.0;
    snap_ = SnapHit{};
    plane_ = ShapePlane{};
    preview_.clear();
}

void CircleTool::cancel() { activate(); }

void CircleTool::hover(const InferQuery& query)
{
    preview_.clear();
    // Moving the cursor keeps the typed-correction window open; only a click
    // starts the next shape and clears it.
    if (!query.camera) {
        snap_ = SnapHit{};
        return;
    }

    snap_ = hasCentre_ ? planeSnap(query, plane_, &centre_) : infer(query);
    if (hasCentre_ && snap_.valid) {
        Vec3 delta = snap_.point - centre_;
        delta -= plane_.normal * glm::dot(delta, plane_.normal);
        radius_ = glm::length(delta);
    }

    updatePreview();
}

bool CircleTool::click(const InferQuery& query)
{
    hover(query);
    if (!snap_.valid) return false;

    if (!hasCentre_) {
        // Starting the next shape closes the window for a typed correction.
        hasLast_ = false;
        plane_ = planeAt(query, snap_);
        if (!plane_.valid) return false;
        centre_ = plane_.origin;
        hasCentre_ = true;
        hover(query);
        return false;
    }

    return commit(radius_);
}

void CircleTool::setSegments(int segments)
{
    segments_ = std::clamp(segments, 3, 96);
    // A typed radius after the commit should rebuild the circle with the count
    // the box is showing now, not the one it had when it was drawn.
    if (hasLast_) lastSegments_ = segments_;
    if (hasCentre_) updatePreview();
}

bool CircleTool::applyRadius(double radius)
{
    if (radius <= kWeldTolerance) return false;
    if (hasCentre_) return commit(radius);
    return resizeLast(radius);
}

bool CircleTool::resizeLast(double radius)
{
    if (!hasLast_ || hasCentre_ || !lastPlane_.valid) return false;
    if (radius <= kWeldTolerance) return false;
    // The circle's own step must still be the last edit, or undoing it would
    // throw away something else.
    if (document_.revision() != lastRevision_) return false;

    const std::vector<Vec3> points = circleLoop(lastPlane_, lastCentre_, radius, lastSegments_);
    if (!document_.undo()) return false;
    if (!document_.addFace(points, false)) {
        document_.redo();  // put the circle we replaced back
        return false;
    }
    lastRadius_ = radius;
    lastRevision_ = document_.revision();
    preview_.clear();
    return true;
}

bool CircleTool::previewRadius(double radius)
{
    if (radius <= kWeldTolerance) return false;

    ShapePlane plane = plane_;
    Vec3 centre = centre_;
    int segments = segments_;
    if (!hasCentre_) {
        if (!hasLast_ || !lastPlane_.valid) return false;
        plane = lastPlane_;
        centre = lastCentre_;
        segments = lastSegments_;
    } else {
        radius_ = radius;
    }

    const std::vector<Vec3> points = circleLoop(plane, centre, radius, segments);
    preview_.clear();
    for (std::size_t i = 0; i < points.size(); ++i) {
        preview_.push_back(points[i]);
        preview_.push_back(points[(i + 1) % points.size()]);
    }
    // The radius line, as SketchUp shows while you drag.
    preview_.push_back(centre);
    preview_.push_back(points.front());
    return true;
}

bool CircleTool::commit(double radius)
{
    if (!hasCentre_ || radius <= kWeldTolerance) return false;

    // The shape's edges stay hard so the circle or polygon is visible on the
    // face it is drawn on and can be selected and pushed. Softening the flat
    // segments hid the outline completely against the coplanar face.
    const bool changed = document_.addFace(circleLoop(plane_, centre_, radius, segments_), false);
    hasCentre_ = false;
    preview_.clear();
    if (changed) {
        hasLast_ = true;
        lastPlane_ = plane_;
        lastCentre_ = centre_;
        lastRadius_ = radius;
        lastSegments_ = segments_;
        lastRevision_ = document_.revision();
    }
    return changed;
}

void CircleTool::updatePreview()
{
    preview_.clear();
    if (!hasCentre_ || radius_ <= kWeldTolerance) return;

    const std::vector<Vec3> points = circleLoop(plane_, centre_, radius_, segments_);
    for (std::size_t i = 0; i < points.size(); ++i) {
        preview_.push_back(points[i]);
        preview_.push_back(points[(i + 1) % points.size()]);
    }

    // The radius line, as SketchUp shows while you drag.
    preview_.push_back(centre_);
    preview_.push_back(points.front());
}

Prompt CircleTool::prompt(Unit unit) const
{
    // The circle and the polygon share these sentences; `label_` is the tool name
    // the sentence opens with, translated on its own.
    if (!hasCentre_ && hasLast_)
        return {"%1: radius %2 - type a new radius to resize the last one", label_,
                formatLength(lastRadius_, unit)};
    if (!hasCentre_) return {"%1: click the centre", label_};
    return {"%1: radius %2 - click a point on the edge, or type a radius", label_,
            formatLength(radius_, unit)};
}

}  // namespace wb
