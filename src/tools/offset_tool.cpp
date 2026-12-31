#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Offset
// ---------------------------------------------------------------------------

void OffsetTool::activate()
{
    hoveredFace_ = -1;
    activeFace_ = -1;
    boundary_.clear();
    distance_ = 0.0;
    hasLast_ = false;
    lastFace_ = -1;
    lastDistance_ = 0.0;
    lastBoundary_.clear();
    lastRevision_ = 0;
    hasScreen_ = false;
    preview_.clear();
}

void OffsetTool::selectFace(const InferQuery& query)
{
    if (!query.mesh || !query.camera || hoveredFace_ < 0) return;

    activeFace_ = hoveredFace_;
    boundary_.clear();
    Vec3 sum(0.0);
    for (int vertex : query.mesh->faceLoop(activeFace_)) {
        const Vec3& position = query.mesh->vertices()[vertex].position;
        boundary_.push_back(position);
        sum += position;
    }
    if (boundary_.empty()) return;

    const Vec3 normal = query.mesh->faceNormal(activeFace_);
    origin_ = sum / static_cast<double>(boundary_.size());

    // Measure along the outward normal of the boundary edge nearest the click,
    // the way dragging that edge would feel. The face centre is the fallback.
    double best = std::numeric_limits<double>::max();
    outward_ = Vec3(0.0);
    for (std::size_t i = 0; i < boundary_.size(); ++i) {
        const Vec3& a = boundary_[i];
        const Vec3& b = boundary_[(i + 1) % boundary_.size()];
        glm::dvec2 screenA;
        glm::dvec2 screenB;
        if (!query.camera->project(a, screenA) || !query.camera->project(b, screenB)) continue;

        const glm::dvec2 ab = screenB - screenA;
        const double lengthSquared = glm::dot(ab, ab);
        double t = lengthSquared > 1e-12
                       ? glm::dot(query.screen - screenA, ab) / lengthSquared
                       : 0.0;
        t = std::clamp(t, 0.0, 1.0);
        const double distance = glm::distance(screenA + ab * t, query.screen);
        if (distance >= best) continue;

        best = distance;
        origin_ = a + (b - a) * t;
        const Vec3 direction = glm::cross(b - a, normal);
        if (glm::length(direction) > kGeometryEpsilon)
            outward_ = glm::normalize(direction);
    }
    if (glm::length(outward_) <= kGeometryEpsilon) outward_ = normal;

    distance_ = 0.0;
    hasScreen_ = true;
    lastScreen_ = query.screen;
    updatePreview();
}

void OffsetTool::hover(const InferQuery& query)
{
    if (!query.camera || !query.mesh) return;

    if (activeFace_ < 0) {
        hoveredFace_ = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
        preview_.clear();
        return;
    }

    // Orbit, pan and zoom refresh the hover without moving the pointer. The
    // offset is driven by pointer travel, so keep the value until it does.
    if (hasScreen_ && glm::distance(query.screen, lastScreen_) <= 1e-9) return;
    lastScreen_ = query.screen;
    hasScreen_ = true;

    measure(query);
    updatePreview();
}

void OffsetTool::measure(const InferQuery& query)
{
    // Same view-sized probe as push/pull: a full unit vector can point behind
    // the eye at close zoom and make the measured distance stay zero.
    const double probe = std::max(query.camera->worldPerPixelAt(origin_) * 16.0, 1e-7);
    glm::dvec2 centre;
    glm::dvec2 outward;
    if (!query.camera->project(origin_, centre) ||
        !query.camera->project(origin_ + outward_ * probe, outward)) {
        return;
    }

    const glm::dvec2 axis = outward - centre;
    const double lengthSquared = glm::dot(axis, axis);
    if (lengthSquared < 1e-12) return;
    distance_ = glm::dot(query.screen - centre, axis) / lengthSquared * probe;
}

void OffsetTool::updatePreview()
{
    preview_.clear();
    if (activeFace_ < 0 || boundary_.size() < 3) return;
    if (std::abs(distance_) <= kGeometryEpsilon) return;

    const std::vector<Vec3> inner = Mesh::offsetLoop(boundary_, distance_);
    if (inner.size() != boundary_.size()) return;

    for (std::size_t i = 0; i < inner.size(); ++i) {
        preview_.push_back(inner[i]);
        preview_.push_back(inner[(i + 1) % inner.size()]);
    }
}

bool OffsetTool::click(const InferQuery& query)
{
    hover(query);

    if (activeFace_ < 0) {
        if (hoveredFace_ < 0) return false;
        selectFace(query);
        return false;
    }

    if (std::abs(distance_) <= kGeometryEpsilon) return false;
    return applyDistance(distance_);
}

bool OffsetTool::applyDistance(double distance)
{
    if (std::abs(distance) <= kGeometryEpsilon) return false;
    if (activeFace_ < 0) return resizeLast(distance);

    const int face = activeFace_;
    const std::vector<Vec3> boundary = boundary_;
    const bool changed = document_.offsetFace(face, distance) >= 0;
    activate();
    if (changed) {
        hasLast_ = true;
        lastFace_ = face;
        lastDistance_ = distance;
        lastBoundary_ = boundary;
        lastRevision_ = document_.revision();
    }
    return changed;
}

bool OffsetTool::resizeLast(double distance)
{
    if (!hasLast_ || !(std::abs(distance) > kGeometryEpsilon)) return false;
    // The offset itself must still be the last edit, or undoing it would throw
    // away something else.
    if (document_.revision() != lastRevision_) return false;

    if (!document_.undo()) return false;
    if (document_.offsetFace(lastFace_, distance) < 0) {
        document_.redo();  // put the offset we replaced back
        return false;
    }
    lastDistance_ = distance;
    lastRevision_ = document_.revision();
    preview_.clear();
    return true;
}

bool OffsetTool::previewDistance(double distance)
{
    if (std::abs(distance) <= kGeometryEpsilon) return false;

    if (activeFace_ >= 0) {
        distance_ = distance;
        updatePreview();
        return true;
    }
    if (!hasLast_ || lastBoundary_.size() < 3) return false;

    const std::vector<Vec3> inner = Mesh::offsetLoop(lastBoundary_, distance);
    if (inner.size() != lastBoundary_.size()) return false;

    preview_.clear();
    for (std::size_t i = 0; i < inner.size(); ++i) {
        preview_.push_back(inner[i]);
        preview_.push_back(inner[(i + 1) % inner.size()]);
    }
    return true;
}

Prompt OffsetTool::prompt(Unit unit) const
{
    if (activeFace_ < 0) {
        if (hasLast_)
            return {"Offset %1 - type a new distance to adjust the last offset", nullptr,
                    formatLength(lastDistance_, unit)};
        return {"Offset: click a face to offset"};
    }
    return {"Offset: %1 - click to finish, or type a distance (negative goes inward)", nullptr,
            formatLength(distance_, unit)};
}

}  // namespace wb
