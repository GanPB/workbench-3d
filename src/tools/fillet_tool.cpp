#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Fillet
// ---------------------------------------------------------------------------

/// Plain sentences for the status line. A refusal is not an error the user can
/// see otherwise: the toolbar says what the tool is for, not what it just did.
static const char* filletRefusalText(FilletRefusal refusal)
{
    switch (refusal) {
        case FilletRefusal::None:
            return "";
        case FilletRefusal::BorderEdge:
            return "Fillet: refused — an open edge has no second face to round into";
        case FilletRefusal::CoplanarFaces:
            return "Fillet: refused — those two faces are flat against each other";
        case FilletRefusal::ConcaveEdge:
            return "Fillet: refused — that edge is concave, so a round would dig in";
        case FilletRefusal::RadiusTooLarge:
            return "Fillet: refused — the radius is too big for the faces beside it";
        case FilletRefusal::OpeningBoundary:
            return "Fillet: refused — an edge on an opening cannot be rounded yet";
        case FilletRefusal::RoundedCorner:
            return "Fillet: refused — the corner at this end is already rounded";
        case FilletRefusal::InvalidEdge:
        case FilletRefusal::RebuildFailed:
            break;
    }
    return "Fillet: refused — the corner could not be built";
}

void FilletTool::activate()
{
    hoveredEdge_ = -1;
    activeEdge_ = -1;
    radius_ = 0.0;
    refusal_ = FilletRefusal::None;
    hasScreen_ = false;
    preview_.clear();
}

void FilletTool::selectEdge(const InferQuery& query)
{
    if (!query.camera || !query.mesh) return;
    const int picked = pickVisibleEdge(query, 8.0);
    if (picked < 0) return;

    const HalfEdge& edge = query.mesh->halfEdges()[picked];
    if (edge.twin < 0) return;  // cannot fillet border edge

    activeEdge_ = picked;
    refusal_ = FilletRefusal::None;
    hasScreen_ = true;
    lastScreen_ = query.screen;
    edgeStart_ = query.mesh->vertices()[edge.origin].position;
    edgeEnd_ = query.mesh->vertices()[query.mesh->halfEdges()[edge.twin].origin].position;
    const Vec3 normalA = query.mesh->faceNormal(edge.face);
    const Vec3 edgeVec = edgeEnd_ - edgeStart_;
    const double edgeLen = glm::length(edgeVec);
    TA_ = edgeLen > kGeometryEpsilon ? glm::normalize(glm::cross(normalA, edgeVec / edgeLen))
                                     : Vec3(0.0);
    radius_ = 0.0;
    updatePreview();
}

void FilletTool::hover(const InferQuery& query)
{
    if (activeEdge_ >= 0) {
        // Camera motion refreshes the hover without moving the pointer; keep
        // the radius the pointer last asked for.
        if (hasScreen_ && glm::distance(query.screen, lastScreen_) <= 1e-9) return;
        lastScreen_ = query.screen;
        hasScreen_ = true;
        measure(query);
        updatePreview();
        return;
    }

    hoveredEdge_ = -1;
    preview_.clear();
    if (!query.camera || !query.mesh) return;

    hoveredEdge_ = pickVisibleEdge(query, 8.0);
    if (hoveredEdge_ < 0) return;

    const HalfEdge& edge = query.mesh->halfEdges()[hoveredEdge_];
    if (edge.twin < 0 || edge.next < 0) {
        hoveredEdge_ = -1;
        return;
    }

    // Pointing at a new edge starts a new attempt; the previous refusal no
    // longer describes what this edge would do.
    refusal_ = FilletRefusal::None;
    const Vec3& p0 = query.mesh->vertices()[edge.origin].position;
    const Vec3& p1 = query.mesh->vertices()[query.mesh->halfEdges()[edge.next].origin].position;

    // A fillet has no radius until the user drags one, so a hover would only
    // ever show the highlighted edge. Preview the rounded strip at a size that
    // reads on screen (and never more than a fifth of the edge), so the user can
    // see what the tool would build before committing to it.
    const double edgeLength = glm::distance(p0, p1);
    double hint = std::max(query.camera->worldPerPixelAt((p0 + p1) * 0.5) * 12.0, 1e-7);
    hint = std::min(hint, edgeLength * 0.2);
    buildPreview(hoveredEdge_, hint);
    if (preview_.empty()) {
        preview_.push_back(p0);
        preview_.push_back(p1);
    }
}

void FilletTool::measure(const InferQuery& query)
{
    if (activeEdge_ < 0 || !query.camera) return;

    const Vec3 mid = (edgeStart_ + edgeEnd_) * 0.5;
    // View-sized probe, for the same reason as push/pull and offset.
    const double probe = std::max(query.camera->worldPerPixelAt(mid) * 16.0, 1e-7);
    glm::dvec2 centre;
    glm::dvec2 lifted;
    if (!query.camera->project(mid, centre) ||
        !query.camera->project(mid + TA_ * probe, lifted)) {
        return;
    }

    const glm::dvec2 axis = lifted - centre;
    const double lengthSquared = glm::dot(axis, axis);
    if (lengthSquared < 1e-12) return;
    radius_ = std::max(0.0, glm::dot(query.screen - centre, axis) / lengthSquared * probe);
}

void FilletTool::buildPreview(int edge, double radius)
{
    preview_.clear();
    if (edge < 0) return;

    const Mesh& mesh = document_.mesh();
    if (edge >= mesh.halfEdgeCount()) return;

    const HalfEdge& hA = mesh.halfEdges()[edge];
    if (hA.twin < 0 || hA.next < 0) return;

    const HalfEdge& hB = mesh.halfEdges()[hA.twin];
    const Vec3 edgeStart = mesh.vertices()[hA.origin].position;
    const Vec3 edgeEnd = mesh.vertices()[hB.origin].position;

    const int faceA = hA.face;
    const int faceB = hB.face;
    if (faceA < 0 || faceB < 0 || faceA == faceB) return;

    const Vec3 normalA = mesh.faceNormal(faceA);
    const Vec3 normalB = mesh.faceNormal(faceB);
    const double normalDot = glm::dot(normalA, normalB);
    if (normalDot > 1.0 - 1e-7 || normalDot < -1.0 + 1e-7) return;

    const Vec3 edgeVec = edgeEnd - edgeStart;
    const double edgeLen = glm::length(edgeVec);
    if (edgeLen <= kGeometryEpsilon) return;
    const Vec3 E = edgeVec / edgeLen;

    const Vec3 TA = glm::normalize(glm::cross(normalA, E));
    const Vec3 crossN = glm::cross(normalA, normalB);
    if (glm::dot(crossN, E) <= 1e-7) return;  // Convex only

    if (radius <= kGeometryEpsilon) {
        preview_.push_back(edgeStart);
        preview_.push_back(edgeEnd);
        return;
    }

    const double cosPhi = std::clamp(normalDot, -1.0, 1.0);
    const double phi = std::acos(cosPhi);
    const double alpha = std::numbers::pi - phi;
    const double tanHalfAlpha = std::tan(alpha * 0.5);
    if (tanHalfAlpha <= 1e-9) return;

    const double d = radius / tanHalfAlpha;
    if (d <= kGeometryEpsilon) return;

    const Vec3 PA0 = edgeStart + d * TA;
    const Vec3 C0 = PA0 - radius * normalA;
    const Vec3 N_perp = glm::normalize(normalB - normalA * normalDot);

    constexpr int segments = 4;
    std::vector<Vec3> arcA;
    std::vector<Vec3> arcB;
    arcA.reserve(segments + 1);
    arcB.reserve(segments + 1);

    for (int k = 0; k <= segments; ++k) {
        const double t = static_cast<double>(k) / segments;
        const double theta = t * phi;
        const Vec3 n_t = normalA * std::cos(theta) + N_perp * std::sin(theta);
        const Vec3 ptA = C0 + radius * n_t;
        const Vec3 ptB = ptA + edgeVec;
        arcA.push_back(ptA);
        arcB.push_back(ptB);
    }

    // Tangent lines on Face A and Face B
    preview_.push_back(arcA.front());
    preview_.push_back(arcB.front());
    preview_.push_back(arcA.back());
    preview_.push_back(arcB.back());

    // Arc profile at both ends
    for (int k = 0; k < segments; ++k) {
        preview_.push_back(arcA[k]);
        preview_.push_back(arcA[k + 1]);
        preview_.push_back(arcB[k]);
        preview_.push_back(arcB[k + 1]);
    }

    // Longitudinal fillet lines
    for (int k = 1; k < segments; ++k) {
        preview_.push_back(arcA[k]);
        preview_.push_back(arcB[k]);
    }
}

void FilletTool::updatePreview() { buildPreview(activeEdge_, radius_); }

bool FilletTool::click(const InferQuery& query)
{
    if (activeEdge_ < 0) {
        selectEdge(query);
        return false;
    }

    measure(query);
    if (radius_ <= kGeometryEpsilon) {
        activate();
        return false;
    }

    return applyRadius(radius_);
}

bool FilletTool::applyRadius(double radius)
{
    if (activeEdge_ < 0 || radius <= kGeometryEpsilon) {
        activate();
        return false;
    }

    FilletRefusal refusal = FilletRefusal::None;
    const bool changed = document_.filletEdge(activeEdge_, radius, 4, &refusal) >= 0;
    activate();
    // The tool is back to picking an edge, but the status line should still say
    // why the last commit did nothing.
    refusal_ = changed ? FilletRefusal::None : refusal;
    return changed;
}

bool FilletTool::previewRadius(double radius)
{
    if (activeEdge_ < 0 || radius <= kGeometryEpsilon) return false;
    radius_ = radius;
    updatePreview();
    return true;
}

Prompt FilletTool::prompt(Unit unit) const
{
    if (refusal_ != FilletRefusal::None) {
        Prompt refusal;
        refusal.text = filletRefusalText(refusal_);
        refusal.alert = true;
        return refusal;
    }
    if (activeEdge_ < 0) return {"Fillet: click an edge to round"};
    return {"Fillet: %1 — click to commit, or type radius", nullptr,
            formatLength(radius_, unit)};
}

}  // namespace wb
