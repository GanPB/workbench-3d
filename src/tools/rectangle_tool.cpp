#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Rectangle
// ---------------------------------------------------------------------------

namespace {

/// Corners of a `width` x `depth` rectangle leaving `corner` towards `cursor`,
/// wound counter-clockwise in (u, v). Shared by the pending shape and by a
/// typed correction of the shape that was just committed.
std::vector<Vec3> rectangleCorners(const ShapePlane& plane, const Vec3& corner,
                                   const Vec3& cursor, double width, double depth)
{
    const auto planeU = [&plane](const Vec3& point) {
        return glm::dot(point - plane.origin, plane.u);
    };
    const auto planeV = [&plane](const Vec3& point) {
        return glm::dot(point - plane.origin, plane.v);
    };
    const auto pointAt = [&plane](double u, double v) {
        return plane.origin + plane.u * u + plane.v * v;
    };

    // A typed size sets the dimensions but the quadrant still comes from where
    // the mouse is.
    const double cu = planeU(corner);
    const double cv = planeV(corner);
    const double sx = planeU(cursor) >= cu ? 1.0 : -1.0;
    const double sy = planeV(cursor) >= cv ? 1.0 : -1.0;
    const double u0 = std::min(cu, cu + sx * width);
    const double u1 = std::max(cu, cu + sx * width);
    const double v0 = std::min(cv, cv + sy * depth);
    const double v1 = std::max(cv, cv + sy * depth);

    return {pointAt(u0, v0), pointAt(u1, v0), pointAt(u1, v1), pointAt(u0, v1)};
}

}  // namespace

void RectangleTool::activate()
{
    hasCorner_ = false;
    hasFirstSnap_ = false;
    hasLast_ = false;
    hasAxisDirection_ = false;
    axisDirection_ = Vec3(0.0);
    anchor_ = Vec3(0.0);
    refused_ = false;
    sizeRefusal_ = PushPullRefusal::None;
    snap_ = SnapHit{};
    plane_ = ShapePlane{};
    hoverFaceId_ = -1;
    preview_.clear();
    previewFaces_.clear();
}

void RectangleTool::retargetPlane(const InferQuery& query)
{
    if (!hasCorner_ || !plane_.valid) return;

    const SnapHit under = infer(query);
    if (!under.valid) return;

    // Only a point demonstrably off the current plane can ask for another one. A
    // point on the edge where two faces meet belongs to both, so it keeps the
    // rectangle as it is and the plane cannot flicker along a shared edge.
    if (std::abs(glm::dot(under.point - plane_.origin, plane_.normal)) <= 1e-6) return;

    // Only a surface under the cursor says which plane the rectangle belongs in:
    // the ground, or a face the cursor is over. A vertex, an edge, a guide or an
    // axis is a point, not a plane, and letting one re-orient the rectangle made
    // it tumble whenever the cursor passed near other geometry. Every corner of
    // the face being drawn on then lay outside the rectangle's plane and the
    // pointer stopped snapping to them, which reads as "it cannot find the
    // points" while the corner was in fact found and thrown away.
    if (under.kind != SnapKind::None && under.kind != SnapKind::OnFace) return;
    if (under.kind == SnapKind::OnFace && drawingFaceAt(query, under) < 0) return;

    const ShapePlane next = planeAt(query, under);
    if (!next.valid) return;

    // The plane takes the new surface's orientation but keeps passing through the
    // first click: that point is the user's fixed reference and only the opposite
    // corner follows the cursor. Dropping the first point onto each new surface
    // instead moved the rectangle's own corner with the surface under the
    // pointer, which made a shape impossible to aim.
    plane_ = next;
    plane_.origin = anchor_;
    corner_ = anchor_;

    // A latched direction was read off the old plane and means nothing in the
    // new one.
    flattenLatchedAxis();
}

void RectangleTool::flattenLatchedAxis()
{
    if (!hasAxisDirection_) return;
    axisDirection_ -= plane_.normal * glm::dot(axisDirection_, plane_.normal);
    if (glm::length(axisDirection_) <= kGeometryEpsilon) {
        axisDirection_ = Vec3(0.0);
        hasAxisDirection_ = false;
    }
}

bool RectangleTool::tiltToContain(const Vec3& point)
{
    const Vec3 along = point - corner_;
    const double span = glm::length(along);
    if (span <= kGeometryEpsilon) return false;

    // Only the part of the normal perpendicular to the line between the two
    // points survives, so the rectangle tilts as little as it can while still
    // holding the point, and keeps the side it was being drawn from.
    Vec3 normal = plane_.normal - along * (glm::dot(plane_.normal, along) / (span * span));
    const double length = glm::length(normal);
    if (!(length > 1e-6)) return false;  // the point is straight above or below the corner
    normal /= length;

    if (glm::dot(normal, plane_.normal) > 1.0 - 1e-9) return true;  // already in the plane

    // The axes have to lie in the new plane; keeping the old u as far as it can
    // is what leaves the rectangle with the directions it had.
    Vec3 u = plane_.u - normal * glm::dot(plane_.u, normal);
    if (glm::length(u) <= 1e-6) u = Vec3(1.0, 0.0, 0.0) - normal * normal.x;
    if (glm::length(u) <= 1e-6) u = Vec3(0.0, 1.0, 0.0) - normal * normal.y;
    if (glm::length(u) <= 1e-6) return false;
    u = glm::normalize(u);

    plane_.normal = normal;
    plane_.u = u;
    plane_.v = glm::normalize(glm::cross(normal, u));
    plane_.origin = corner_;
    flattenLatchedAxis();
    return true;
}

SnapHit RectangleTool::secondCornerSnap(const InferQuery& query)
{
    const auto onPlane = [this](const Vec3& point) {
        return std::abs(glm::dot(point - plane_.origin, plane_.normal)) <= 1e-6;
    };

    InferQuery local = query;
    local.anchor = &corner_;
    const SnapHit hit = infer(local);
    if (hit.valid && onPlane(hit.point)) return hit;

    // A first click on a shared corner can take a wall's plane, because all
    // three faces meet at that one pixel and the wall faces the eye hardest.
    // The opposite corner settles which surface is meant: a face that meets the
    // snapped point and whose plane also holds the first corner is a plane both
    // corners lie in, which is the rectangle being drawn. Without this the
    // shape turned up a wall and stood on end, or missed the face entirely.
    if (hit.valid && query.camera) {
        const Mesh& mesh = document_.mesh();
        int best = -1;
        double bestFacing = 0.0;
        const Vec3 toEye = query.camera->eye() - hit.point;
        for (int face : facesMeetingHit(mesh, hit)) {
            if (!pointInFacePlane(mesh, face, corner_)) continue;
            if (!pointInFacePlane(mesh, face, hit.point)) continue;
            const double facing = glm::dot(mesh.faceNormal(face), toEye);
            if (facing <= bestFacing) continue;
            bestFacing = facing;
            best = face;
        }
        if (best >= 0) {
            plane_.normal = glm::normalize(mesh.faceNormal(best));
            const std::vector<int> loop = mesh.faceLoop(best);
            if (loop.size() >= 2) {
                const Vec3 edge = mesh.vertices()[loop[1]].position -
                                  mesh.vertices()[loop[0]].position;
                if (glm::length(edge) > kGeometryEpsilon) {
                    plane_.u = glm::normalize(edge);
                    const Vec3 v = glm::cross(plane_.normal, plane_.u);
                    if (glm::length(v) > kGeometryEpsilon) plane_.v = glm::normalize(v);
                }
            }
            plane_.origin = corner_;
            flattenLatchedAxis();
            return hit;
        }
    }

    // A corner, an edge point or a placed point is what the user aimed at. Every
    // other tool takes it; the rectangle used to drop it because it was not in
    // the plane, and put a ray-plane point near it instead, which is what made
    // the pointer look as if it could not find the point it was on.
    const bool pointSnap = hit.valid && (hit.kind == SnapKind::Endpoint ||
                                         hit.kind == SnapKind::Point ||
                                         hit.kind == SnapKind::Midpoint ||
                                         hit.kind == SnapKind::OnEdge ||
                                         hit.kind == SnapKind::Intersection);

    // If both corners are already joined by two perpendicular edges (for
    // example, a tilted opening left by removing a wedge), those edges define
    // the exact plane of the missing rectangle.
    if (pointSnap) {
        Vec3 rightCorner(0.0);
        if (findRightAngleCorner(document_, corner_, hit.point, &rightCorner)) {
            const Vec3 uVec = rightCorner - corner_;
            const Vec3 vVec = hit.point - rightCorner;
            Vec3 normal = glm::normalize(glm::cross(uVec, vVec));
            if (query.camera && glm::dot(normal, query.camera->eye() - hit.point) < 0.0)
                normal = -normal;
            plane_.normal = normal;
            plane_.u = glm::normalize(uVec);
            plane_.v = glm::normalize(glm::cross(plane_.normal, plane_.u));
            plane_.origin = corner_;
            axisDirection_ = uVec;
            hasAxisDirection_ = true;
            return hit;
        }
    }

    // Nothing but the two corners to go on: an opening has no face, and a
    // missing wall of a C-shaped recess is exactly that case. When both points
    // agree on one coordinate, the world plane through it is the surface the
    // rectangle belongs in — the wall that is not there. Tilting cannot find
    // it, because it keeps the old normal's side and slides off sideways.
    if (pointSnap) {
        const Vec3 delta = hit.point - corner_;
        int shared = -1;
        for (int axis = 0; axis < 3 && shared < 0; ++axis)
            if (std::abs(delta[axis]) <= kWeldTolerance) shared = axis;
        if (shared >= 0) {
            Vec3 normal(0.0);
            normal[shared] = 1.0;
            if (query.camera && glm::dot(normal, query.camera->eye() - hit.point) < 0.0)
                normal = -normal;

            // World axes in that plane, wound so u x v is the normal.
            const int a = (shared + 1) % 3;
            const int b = (shared + 2) % 3;
            Vec3 u(0.0);
            Vec3 v(0.0);
            u[a] = 1.0;
            v[b] = 1.0;
            if (glm::dot(glm::cross(u, v), normal) < 0.0) v = -v;

            plane_.normal = normal;
            plane_.u = u;
            plane_.v = v;
            plane_.origin = corner_;
            flattenLatchedAxis();
            return hit;
        }
    }
    if (pointSnap) {
        const ShapePlane before = plane_;
        if (tiltToContain(hit.point)) {
            // A point in line with one of the axes would make the rectangle a
            // line: keep the plane the user was drawing in and project there.
            const double width = std::abs(glm::dot(hit.point - corner_, plane_.u));
            const double depth = std::abs(glm::dot(hit.point - corner_, plane_.v));
            if (width > kWeldTolerance && depth > kWeldTolerance) return hit;
        }
        plane_ = before;
    }

    return rayPlaneHit(query, plane_);
}

void RectangleTool::alignToHoveredGeometry(const InferQuery& query)
{
    if (!plane_.valid || !query.camera) return;
    const Mesh& mesh = document_.mesh();

    const auto onPlane = [this](const Vec3& point) {
        return std::abs(glm::dot(point - plane_.origin, plane_.normal)) <= 1e-6;
    };

    // A mesh edge or a drawn line under the cursor is the strongest statement of
    // "these are the directions here", so it is latched and outranks the face.
    Vec3 hovered(0.0);
    if (snap_.edge >= 0 && snap_.edge < mesh.halfEdgeCount()) {
        const HalfEdge& edge = mesh.halfEdges()[snap_.edge];
        if (edge.origin >= 0 && edge.next >= 0) {
            const Vec3 from = mesh.vertices()[edge.origin].position;
            const Vec3 to = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
            if (onPlane(from) && onPlane(to)) hovered = to - from;
        }
    }
    if (glm::length(hovered) <= kGeometryEpsilon && snap_.segment >= 0 &&
        snap_.segment < static_cast<int>(document_.looseEdges().size())) {
        const Segment& segment = document_.looseEdges()[snap_.segment];
        if (onPlane(segment.a) && onPlane(segment.b)) hovered = segment.b - segment.a;
    }
    // A vertex snap carries no edge of its own, so every corner of a face used to
    // fall back to the same face basis and nothing changed as the cursor moved
    // between them. The edges meeting the vertex are the directions there; take
    // the one that runs the way the cursor is heading from the first corner.
    if (glm::length(hovered) <= kGeometryEpsilon && hasCorner_ && snap_.vertex >= 0 &&
        snap_.vertex < mesh.vertexCount()) {
        const Vec3 vertexPoint = mesh.vertices()[snap_.vertex].position;
        const Vec3 fromCorner = vertexPoint - corner_;
        const Vec3 headingDirection =
            fromCorner - plane_.normal * glm::dot(fromCorner, plane_.normal);
        if (glm::length(headingDirection) > kGeometryEpsilon) {
            const Vec3 heading = glm::normalize(headingDirection);
            double bestScore = -1.0;
            for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
                const HalfEdge& edge = mesh.halfEdges()[h];
                if (edge.origin < 0 || edge.next < 0) continue;
                const int nextOrigin = mesh.halfEdges()[edge.next].origin;
                if (nextOrigin < 0) continue;
                const Vec3& from = mesh.vertices()[edge.origin].position;
                const Vec3& to = mesh.vertices()[nextOrigin].position;
                Vec3 candidate(0.0);
                if (edge.origin == snap_.vertex) candidate = to - from;
                else if (nextOrigin == snap_.vertex) candidate = from - to;
                else continue;
                const double length = glm::length(candidate);
                if (length <= kGeometryEpsilon) continue;
                if (!onPlane(from) || !onPlane(to)) continue;
                const double score = std::abs(glm::dot(candidate / length, heading));
                if (score <= bestScore) continue;
                bestScore = score;
                hovered = candidate;
            }
        }
    }

    if (glm::length(hovered) > kGeometryEpsilon) {
        axisDirection_ = hovered;
        hasAxisDirection_ = true;
    }

    Vec3 direction = hasAxisDirection_ ? axisDirection_ : Vec3(0.0);
    if (glm::length(direction) <= kGeometryEpsilon) {
        // Nothing latched: the face under the cursor supplies the directions.
        const int face = pickFace(mesh, *query.camera, query.screen, query.cache);
        if (face >= 0 && face < mesh.faceCount()) {
            const std::vector<int> loop = mesh.faceLoop(face);
            if (loop.size() >= 2) {
                const Vec3 from = mesh.vertices()[loop[0]].position;
                const Vec3 to = mesh.vertices()[loop[1]].position;
                if (onPlane(from) && onPlane(to)) direction = to - from;
            }
        }
    }
    if (glm::length(direction) <= kGeometryEpsilon) return;

    const Vec3 u = glm::normalize(direction);
    const Vec3 v = glm::cross(plane_.normal, u);
    if (glm::length(v) <= kGeometryEpsilon) return;
    plane_.u = u;
    plane_.v = glm::normalize(v);
}

void RectangleTool::cancel() { activate(); }

void RectangleTool::hover(const InferQuery& query)
{
    preview_.clear();
    // Moving the cursor keeps the typed-correction window open: it is a natural
    // movement right after finishing a shape. Only a click clears it.
    if (!query.camera) {
        snap_ = SnapHit{};
        return;
    }
    // Moving on after a refused click asks for a new corner, so the refused
    // sentence belongs to that click rather than staying on screen while the
    // pointer moves. A failed typed height keeps its own sentence until the
    // next click or a typed flat size replaces it.
    if (hasCorner_) refused_ = false;

    // The plane is not frozen by the first click: a cursor that moves onto
    // another surface takes the rectangle with it.
    if (hasCorner_) retargetPlane(query);
    snap_ = hasCorner_ ? secondCornerSnap(query) : infer(query);
    // Remember the face under the pointer before the first click: at a shared
    // corner the click itself lands on a vertex, which names no face.
    if (!hasCorner_ && snap_.valid && snap_.kind == SnapKind::OnFace && snap_.face >= 0)
        hoverFaceId_ = document_.mesh().faceId(snap_.face);
    cursor_ = snap_.point;
    // The axes follow what is under the cursor, not only the first click: point
    // at a board's edge or a line drawn on the face and the rectangle turns to
    // run along it.
    alignToHoveredGeometry(query);
    updatePreview();
}

bool RectangleTool::click(const InferQuery& query)
{
    hover(query);
    refused_ = false;
    sizeRefusal_ = PushPullRefusal::None;
    if (!snap_.valid) return false;

    if (!hasCorner_) {
        // Starting the next shape closes the window for a typed correction.
        hasLast_ = false;
        plane_ = planeAt(query, snap_, hoverFaceId_);
        if (!plane_.valid) return false;
        // The plane may be an opening's rather than the one the inferred point
        // sits on, so the corner is the inferred point put on that plane.
        corner_ = plane_.origin;
        anchor_ = corner_;
        firstSnap_ = snap_.point;
        hasFirstSnap_ = true;
        hasCorner_ = true;
        cursor_ = corner_;
        alignToHoveredGeometry(query);
        updatePreview();
        return false;
    }

    const double width = this->width();
    const double depth = this->depth();
    // A second click on the first corner asks for nothing; keep the corner so
    // the opposite one can simply be moved further out.
    if (width <= kWeldTolerance || depth <= kWeldTolerance) {
        refused_ = true;
        return false;
    }

    // Two clicks on the boundary of one open rim are a request to close that
    // opening. A rim can fold where an extruded profile steps, and no rectangle
    // covers a folded rim: the rectangle is built on one plane and misses the
    // rest of the hole, or is refused. Closing the rim itself does what was
    // asked, with one face per planar part of it.
    if (hasFirstSnap_) {
        const std::vector<int> cycle = rimThrough(document_.mesh(), firstSnap_, snap_.point);
        if (cycle.size() >= 3 && document_.fillRim(cycle)) {
            hasCorner_ = false;
            hasFirstSnap_ = false;
            hasAxisDirection_ = false;
            axisDirection_ = Vec3(0.0);
            hasLast_ = false;
            preview_.clear();
            return true;
        }
    }

    const std::uint64_t revision = document_.revision();
    if (!document_.addFace(corners(width, depth))) {
        // Dropping the corner here used to be silently indistinguishable from
        // the rectangle tool not working at all: no face, no message, and the
        // shape gone. Keep it and let the prompt say the face was refused.
        refused_ = true;
        return false;
    }

    hasCorner_ = false;
    hasFirstSnap_ = false;
    hasAxisDirection_ = false;
    axisDirection_ = Vec3(0.0);
    preview_.clear();
    // A rectangle over an existing face adds nothing, so there is no shape for a
    // typed size to retarget and no step for it to undo.
    if (document_.revision() == revision) {
        hasLast_ = false;
        return true;
    }
    hasLast_ = true;
    lastPlane_ = plane_;
    lastCorner_ = corner_;
    lastCursor_ = cursor_;
    lastRevision_ = document_.revision();
    return true;
}

double RectangleTool::planeU(const Vec3& point) const
{
    return glm::dot(point - plane_.origin, plane_.u);
}

double RectangleTool::planeV(const Vec3& point) const
{
    return glm::dot(point - plane_.origin, plane_.v);
}

std::vector<Vec3> RectangleTool::corners(double width, double depth) const
{
    return rectangleCorners(plane_, corner_, cursor_, width, depth);
}

bool RectangleTool::place(double width, double depth)
{
    if (!hasCorner_ || !plane_.valid) return false;
    refused_ = false;
    sizeRefusal_ = PushPullRefusal::None;
    const std::uint64_t revision = document_.revision();
    if (!document_.addFace(corners(width, depth))) {
        refused_ = true;
        return false;
    }
    hasCorner_ = false;
    hasAxisDirection_ = false;
    axisDirection_ = Vec3(0.0);
    preview_.clear();
    if (document_.revision() == revision) {
        hasLast_ = false;
        return true;
    }
    hasLast_ = true;
    lastPlane_ = plane_;
    lastCorner_ = corner_;
    lastCursor_ = cursor_;
    lastRevision_ = document_.revision();
    return true;
}

bool RectangleTool::applySize(double width, double depth)
{
    if (width <= kWeldTolerance || depth <= kWeldTolerance) return false;
    if (hasCorner_) return place(width, depth);
    return resizeLast(width, depth);
}

bool RectangleTool::applySize(double width, double depth, double height)
{
    if (width <= kWeldTolerance || depth <= kWeldTolerance) return false;
    // No height is the ordinary two-number rectangle, which also works as a
    // correction of the one just committed.
    if (std::abs(height) <= kWeldTolerance) return applySize(width, depth);

    refused_ = false;
    sizeRefusal_ = PushPullRefusal::None;
    PushPullRefusal refusal = PushPullRefusal::None;

    if (!hasCorner_) {
        // The rectangle is already committed and the third number arrives
        // afterwards, which is the order most people type in. The commit is
        // undone and the shape drawn again as a box, so the pair is still one
        // undo step; that is the same trick the two-number resize uses.
        if (!hasLast_ || !lastPlane_.valid) return false;
        if (document_.revision() != lastRevision_) return false;
        const std::vector<Vec3> points =
            rectangleCorners(lastPlane_, lastCorner_, lastCursor_, width, depth);
        if (!document_.undo()) return false;
        if (!document_.addFaceAndExtrude(points, height, &refusal)) {
            document_.redo();  // put back the rectangle the box replaced
            preview_.clear();
            previewFaces_.clear();
            if (refusal != PushPullRefusal::None) sizeRefusal_ = refusal;
            return false;
        }
        hasLast_ = false;
        preview_.clear();
        previewFaces_.clear();
        return true;
    }

    if (!document_.addFaceAndExtrude(corners(width, depth), height, &refusal)) {
        // The model is back as it was, so the corner is kept and the reason is
        // shown: another size or another click can still make the box.
        preview_.clear();
        previewFaces_.clear();
        if (refusal != PushPullRefusal::None)
            sizeRefusal_ = refusal;
        else
            refused_ = true;  // no new area: there was nothing to push
        return false;
    }

    hasCorner_ = false;
    hasAxisDirection_ = false;
    axisDirection_ = Vec3(0.0);
    preview_.clear();
    previewFaces_.clear();
    // The shape is finished, so there is no committed rectangle left for a
    // later width,depth to resize.
    hasLast_ = false;
    return true;
}

bool RectangleTool::resizeLast(double width, double depth)
{
    if (!hasLast_ || hasCorner_ || !lastPlane_.valid) return false;
    if (width <= kWeldTolerance || depth <= kWeldTolerance) return false;
    // The rectangle's own step must still be the last edit, or undoing it would
    // throw away something else.
    if (document_.revision() != lastRevision_) return false;
    refused_ = false;
    sizeRefusal_ = PushPullRefusal::None;

    const std::vector<Vec3> points =
        rectangleCorners(lastPlane_, lastCorner_, lastCursor_, width, depth);
    if (!document_.undo()) return false;
    if (!document_.addFace(points)) {
        document_.redo();  // put the rectangle we replaced back
        return false;
    }
    lastRevision_ = document_.revision();
    preview_.clear();
    return true;
}

bool RectangleTool::previewSize(double width, double depth)
{
    if (width <= kWeldTolerance || depth <= kWeldTolerance) return false;

    std::vector<Vec3> points;
    if (hasCorner_) {
        points = corners(width, depth);
    } else if (hasLast_ && lastPlane_.valid) {
        points = rectangleCorners(lastPlane_, lastCorner_, lastCursor_, width, depth);
    } else {
        return false;
    }

    preview_.clear();
    previewFaces_.clear();
    for (std::size_t i = 0; i < points.size(); ++i) {
        preview_.push_back(points[i]);
        preview_.push_back(points[(i + 1) % points.size()]);
    }
    return true;
}

bool RectangleTool::previewSize(double width, double depth, double height)
{
    if (std::abs(height) <= kWeldTolerance) return previewSize(width, depth);

    std::vector<Vec3> base;
    Vec3 normal(0.0);
    if (hasCorner_ && plane_.valid) {
        base = corners(width, depth);
        normal = plane_.normal;
    } else if (hasLast_ && lastPlane_.valid) {
        base = rectangleCorners(lastPlane_, lastCorner_, lastCursor_, width, depth);
        normal = lastPlane_.normal;
    } else {
        return false;
    }
    if (base.size() < 3) return false;

    const Vec3 lift = normal * height;
    const std::size_t count = base.size();

    // The footprint, the same outline lifted, and a corner joining the two: the
    // box the third number will make, drawn before Enter commits it. A negative
    // height lifts the other way, which is why the lift is added rather than
    // pushed down from the top. The walls and the top are also given as
    // triangles, so the viewport can shade the volume instead of only outlining
    // it.
    preview_.clear();
    previewFaces_.clear();
    for (std::size_t i = 0; i < count; ++i) {
        const Vec3 low = base[i];
        const Vec3 nextLow = base[(i + 1) % count];
        const Vec3 high = low + lift;
        const Vec3 nextHigh = nextLow + lift;
        preview_.push_back(low);
        preview_.push_back(nextLow);
        preview_.push_back(high);
        preview_.push_back(nextHigh);
        preview_.push_back(low);
        preview_.push_back(high);

        previewFaces_.push_back(low);
        previewFaces_.push_back(nextLow);
        previewFaces_.push_back(nextHigh);
        previewFaces_.push_back(low);
        previewFaces_.push_back(nextHigh);
        previewFaces_.push_back(high);
    }
    // The top, as a fan from its first corner.
    for (std::size_t i = 1; i + 1 < count; ++i) {
        previewFaces_.push_back(base[0] + lift);
        previewFaces_.push_back(base[i] + lift);
        previewFaces_.push_back(base[i + 1] + lift);
    }
    return true;
}

void RectangleTool::updatePreview()
{
    preview_.clear();
    previewFaces_.clear();
    if (!hasCorner_ || !snap_.valid) return;

    const std::vector<Vec3> points = corners(width(), depth());
    for (std::size_t i = 0; i < points.size(); ++i) {
        preview_.push_back(points[i]);
        preview_.push_back(points[(i + 1) % points.size()]);
    }
}


Prompt RectangleTool::prompt(Unit unit) const
{
    // A refused height has its own sentence: it was the push that said no, and
    // the face was taken back with it.
    if (sizeRefusal_ != PushPullRefusal::None) {
        Prompt refusedBox;
        refusedBox.text = pushPullRefusalText(sizeRefusal_);
        refusedBox.alert = true;
        return refusedBox;
    }
    if (refused_) {
        Prompt refusal;
        refusal.text = "Rectangle: refused - no face could be added there";
        refusal.alert = true;
        return refusal;
    }
    if (!hasCorner_)
        return hasLast_ ? Prompt{"Rectangle: type a new width,depth to resize the last one"}
                        : Prompt{"Rectangle: click the first corner"};
    if (!snap_.valid)
        return {"Rectangle: click the opposite corner, or type width,depth - add a height for a "
                "box"};

    return {"Rectangle: %1 x %2 - click the opposite corner, or type width,depth - add a height "
            "for a box",
            nullptr, formatLength(width(), unit), formatLength(depth(), unit)};
}

}  // namespace wb
