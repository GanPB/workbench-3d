#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Line
// ---------------------------------------------------------------------------

// The shortest length the millimetre-first workflow cares about. A picked
// endpoint lands on a whole one, so a run of segments drawn to the same length
// by eye stays exactly equal instead of drifting by a hair per segment. It is a
// length, not a unit: geometry is stored in metres whatever the project unit.
constexpr double kPickedLengthStep = 0.001;

void LineTool::activate()
{
    hasAnchor_ = false;
    pendingPoint_ = false;
    snap_ = SnapHit{};
    anchorReferences_.clear();
    placementPlane_ = ShapePlane{};
    lockValid_ = false;
    lockedAxis_ = -1;
    reference_.clear();
    preview_.clear();
}

void LineTool::cancel() { activate(); }

void LineTool::setDirectionLock(bool locked)
{
    if (locked == lockRequested_) return;
    lockRequested_ = locked;
    lockValid_ = false;
    // Capture what is on screen at the moment Shift goes down, not whatever the
    // next mouse move happens to infer. A pending capture is retried by hover()
    // in case there was no direction yet.
    if (locked) captureLockedDirection();
}

void LineTool::captureLockedDirection()
{
    if (!hasAnchor_ || !snap_.valid) return;

    const Vec3 direction = snap_.point - anchor_;
    const double magnitude = glm::length(direction);
    if (magnitude <= kGeometryEpsilon) return;

    lockDirection_ = direction / magnitude;
    lockValid_ = true;
}

Vec3 LineTool::currentDirection() const
{
    if (lockedAxis_ >= 0 && lockedAxis_ < 3) {
        Vec3 axis(0.0);
        axis[lockedAxis_] = 1.0;
        return axis;
    }
    if (directionLocked()) return lockDirection_;

    Vec3 direction = snap_.valid ? snap_.point - anchor_ : Vec3(0.0);
    const double magnitude = glm::length(direction);
    if (magnitude <= kGeometryEpsilon) return Vec3(1.0, 0.0, 0.0);
    return direction / magnitude;
}

Vec3 LineTool::pickedEndpoint() const
{
    if (!roundLength_ && !stockLengthSnap_) return snap_.point;

    const bool fixed = snap_.kind == SnapKind::Endpoint || snap_.kind == SnapKind::Point ||
                       snap_.kind == SnapKind::Midpoint || snap_.kind == SnapKind::OnEdge ||
                       snap_.kind == SnapKind::Intersection || snap_.kind == SnapKind::OnGuide;
    if (fixed) return snap_.point;

    const Vec3 delta = snap_.point - anchor_;
    const double length = glm::length(delta);
    // Closer than half a step is a click on the anchor, which is a point, not a
    // segment; rounding it would turn that into a zero-length line.
    if (length < kPickedLengthStep * 0.5) return snap_.point;

    double target = length;
    if (stockLengthSnap_) {
        target = snapToNextStockLength(length);
    } else {
        target = std::round(length / kPickedLengthStep) * kPickedLengthStep;
    }
    if (target <= 0.0 || target == length) return snap_.point;
    return anchor_ + delta * (target / length);
}

void LineTool::hover(const InferQuery& query)
{
    InferQuery local = query;
    local.anchor = hasAnchor_ ? &anchor_ : nullptr;
    local.allowOppositeEdge = hasAnchor_;
    local.allowDirections = hasAnchor_;
    local.allowIntersections = hasAnchor_;
    lockedAxis_ = local.lockedAxis;
    snap_ = infer(local);
    if (hasAnchor_) snap_ = planeFallback(local, placementPlane_, snap_);

    if (hasAnchor_ && lockRequested_) {
        if (!lockValid_) captureLockedDirection();
        if (lockValid_) {
            // Stay on the locked ray; the cursor only decides how far along it
            // the endpoint sits.
            const double along = glm::dot(snap_.point - anchor_, lockDirection_);
            snap_.point = anchor_ + lockDirection_ * along;
            snap_.valid = true;
            snap_.kind = SnapKind::None;
        }
    } else if (!hasAnchor_) {
        lockValid_ = false;
    }

    // A point the inference left free was placed by eye, so its distance from
    // the anchor lands on a whole millimetre. Points snapped to a vertex,
    // midpoint, edge, crossing or guide are real geometry and keep their exact
    // position, and a typed length is never rounded.
    if (hasAnchor_ && snap_.valid) snap_.point = pickedEndpoint();

    updateReferences();

    preview_.clear();
    if (hasAnchor_ && snap_.valid) {
        preview_.push_back(anchor_);
        preview_.push_back(snap_.point);
    }
}

bool LineTool::click(const InferQuery& query)
{
    hover(query);
    if (!snap_.valid) return false;

    if (!hasAnchor_) {
        anchor_ = snap_.point;
        placementPlane_ = planeAt(query, snap_);
        anchorReferences_ = referencesFor(snap_);
        hasAnchor_ = true;
        pendingPoint_ = true;
        hover(query);
        return false;
    }

    if (glm::distance(anchor_, snap_.point) <= kWeldTolerance) {
        // Clicking the anchor again leaves a point on its own: a zero-length
        // line is a marker the user can select, move and erase, not a segment.
        // The anchor stays, so drawing can continue from the same spot.
        pendingPoint_ = false;
        preview_.clear();
        return document_.addPoint(anchor_) >= 0;
    }

    const Vec3 target = snap_.point;
    // Resolve the new anchor's references before addEdge, while the half-edge
    // indices in the hit are still valid.
    anchorReferences_ = referencesFor(snap_);
    const bool changed = document_.addEdge(anchor_, target);
    anchor_ = target;
    if (query.mesh && query.camera && pickFace(*query.mesh, *query.camera, query.screen, query.cache) >= 0)
        placementPlane_ = planeAt(query, snap_);
    hasAnchor_ = true;
    pendingPoint_ = false;
    updateReferences();
    preview_.clear();
    return changed;
}

bool LineTool::commitPendingPoint()
{
    if (!hasAnchor_ || !pendingPoint_) return false;
    pendingPoint_ = false;
    return document_.addPoint(anchor_) >= 0;
}

bool LineTool::applyLength(double length)
{
    if (stockLengthSnap_) length = snapToNextStockLength(length);
    if (!hasAnchor_ || !snap_.valid || !(length > 0.0)) return false;
    if (!directionLocked() && glm::length(snap_.point - anchor_) <= kGeometryEpsilon) return false;

    const Vec3 direction = currentDirection();
    const Vec3 target = anchor_ + direction * length;
    anchorReferences_.clear();
    const bool changed = document_.addEdge(anchor_, target);
    anchor_ = target;
    pendingPoint_ = false;
    snap_.point = target;
    snap_.valid = true;
    snap_.kind = SnapKind::None;
    updateReferences();
    preview_.clear();
    return changed;
}

bool LineTool::previewLength(double length)
{
    if (stockLengthSnap_) length = snapToNextStockLength(length);
    if (!hasAnchor_ || !(length > 0.0)) return false;

    // Keep the locked direction, else the one the cursor established, else fall
    // back to +X when the mouse has not moved since the anchor was placed.
    const Vec3 direction = currentDirection();
    snap_.point = anchor_ + direction * length;
    snap_.valid = true;
    snap_.kind = SnapKind::None;
    preview_ = {anchor_, snap_.point};
    return true;
}

void LineTool::updateReferences()
{
    reference_ = anchorReferences_;
    if (!hasAnchor_ || !snap_.valid) return;

    // Two alignment lines crossing is how the middle of a face becomes visible.
    if (glm::distance(snap_.point, anchor_) <= kWeldTolerance) return;
    const std::vector<Vec3> cursor = referencesFor(snap_);
    reference_.insert(reference_.end(), cursor.begin(), cursor.end());
}

std::vector<Vec3> LineTool::referencesFor(const SnapHit& hit) const
{
    std::vector<Vec3> lines;
    if (hit.kind != SnapKind::Midpoint && hit.kind != SnapKind::OnEdge) return lines;

    Vec3 a(0.0);
    Vec3 b(0.0);
    Vec3 planeNormal(0.0, 0.0, 1.0);
    int edgeFace = -1;

    const Mesh& mesh = document_.mesh();
    if (hit.edge >= 0 && hit.edge < mesh.halfEdgeCount()) {
        const HalfEdge& edge = mesh.halfEdges()[hit.edge];
        if (edge.origin < 0 || edge.next < 0) return lines;
        const int destination = mesh.halfEdges()[edge.next].origin;
        if (destination < 0) return lines;
        a = mesh.vertices()[edge.origin].position;
        b = mesh.vertices()[destination].position;
        edgeFace = edge.face;
        if (edgeFace >= 0) {
            const Vec3 faceNormal = mesh.faceNormal(edgeFace);
            if (glm::length(faceNormal) > kGeometryEpsilon) planeNormal = glm::normalize(faceNormal);
        }
    } else if (hit.segment >= 0 &&
               hit.segment < static_cast<int>(document_.looseEdges().size())) {
        const Segment& segment = document_.looseEdges()[hit.segment];
        a = segment.a;
        b = segment.b;
    } else {
        return lines;
    }

    Vec3 along = b - a;
    const double length = glm::length(along);
    if (length <= kGeometryEpsilon) return lines;
    along /= length;

    // The perpendicular in the edge's own face, not in some arbitrary plane.
    Vec3 perpendicular = glm::cross(planeNormal, along);
    if (glm::length(perpendicular) <= kGeometryEpsilon)
        perpendicular = glm::cross(Vec3(0.0, 0.0, 1.0), along);
    if (glm::length(perpendicular) <= kGeometryEpsilon) return lines;
    perpendicular = glm::normalize(perpendicular);

    // Keep the reference local to the edge's face: enough to cross it, not the
    // whole model. A loose edge gets one and a half times its own length.
    double span = length * 1.5;
    if (edgeFace >= 0) {
        double radius = 0.0;
        for (const std::vector<int>& loop : mesh.faceLoops(edgeFace)) {
            for (int vertex : loop)
                radius = std::max(radius,
                                  glm::distance(mesh.vertices()[vertex].position, hit.point));
        }
        if (radius > 0.0) span = radius;
    }

    lines.push_back(hit.point - perpendicular * span);
    lines.push_back(hit.point + perpendicular * span);
    return lines;
}

Prompt LineTool::prompt(Unit unit) const
{
    if (!hasAnchor_) return {"Line: click the start point"};

    Prompt prompt{"Line: click the end point, or type a length (click here again to leave a "
                  "point)"};
    if (snap_.valid) {
        const double length = glm::distance(anchor_, snap_.point);
        if (length <= kWeldTolerance)
            prompt.text = "Line: click again to leave a point here, or move to draw";
        else if (length > kGeometryEpsilon) {
            prompt.text = "Line: %1 - click the end point, or type a length";
            prompt.first = formatLength(length, unit);
        }
    }
    if (directionLocked()) prompt.suffix = "(direction locked, release Shift to change it)";
    return prompt;
}

}  // namespace wb
