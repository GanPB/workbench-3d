#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Router
// ---------------------------------------------------------------------------

const char* routerBitName(RouterBitKind kind)
{
    switch (kind) {
        case RouterBitKind::RoundOver: return "Round-over";
        case RouterBitKind::Chamfer: return "Chamfer";
        case RouterBitKind::Rabbet: return "Rabbeting";
        case RouterBitKind::Dovetail: return "Dovetail";
        case RouterBitKind::RoundNose: return "Round nose";
        case RouterBitKind::VGroove: return "120 V-groove";
        case RouterBitKind::Cove: return "Cove";
        case RouterBitKind::Straight: return "Straight";
        case RouterBitKind::RomanOgee: return "Roman ogee";
        case RouterBitKind::DoubleRoman: return "Double Roman";
        case RouterBitKind::Mortise: return "Mortising";
    }
    return "";
}

bool routerBitHasBearing(RouterBitKind kind)
{
    return kind == RouterBitKind::RoundOver || kind == RouterBitKind::Chamfer ||
           kind == RouterBitKind::Rabbet || kind == RouterBitKind::RomanOgee ||
           kind == RouterBitKind::DoubleRoman;
}

bool routerBitCanInset(RouterBitKind kind)
{
    return kind == RouterBitKind::RoundNose || kind == RouterBitKind::VGroove;
}

RouterBit defaultRouterBit(RouterBitKind kind)
{
    RouterBit bit;
    bit.kind = kind;
    switch (kind) {
        case RouterBitKind::RoundOver:
            bit.size = 0.006;
            bit.depth = 0.006;
            bit.angleDegrees = 45.0;
            bit.bearing = true;
            break;
        case RouterBitKind::Chamfer:
            bit.size = 0.008;
            bit.depth = 0.008;
            bit.angleDegrees = 45.0;
            bit.bearing = true;
            break;
        case RouterBitKind::Rabbet:
            bit.size = 0.012;
            bit.depth = 0.010;
            bit.angleDegrees = 45.0;
            bit.bearing = true;
            break;
        case RouterBitKind::Dovetail:
            bit.size = 0.012;
            bit.depth = 0.012;
            bit.angleDegrees = 10.0;
            bit.bearing = false;
            break;
        case RouterBitKind::RoundNose:
            bit.size = 0.012;
            bit.depth = 0.006;
            bit.angleDegrees = 45.0;
            bit.bearing = false;
            break;
        case RouterBitKind::VGroove:
            bit.size = 0.012;
            bit.depth = 0.003;
            bit.angleDegrees = 30.0;
            bit.bearing = false;
            break;
        case RouterBitKind::Cove:
            bit.size = 0.012;
            bit.depth = 0.006;
            bit.angleDegrees = 45.0;
            bit.bearing = false;
            break;
        case RouterBitKind::Straight:
            bit.size = 0.012;
            bit.depth = 0.010;
            bit.angleDegrees = 45.0;
            bit.bearing = false;
            break;
        case RouterBitKind::RomanOgee:
            bit.size = 0.010;
            bit.depth = 0.010;
            bit.angleDegrees = 45.0;
            bit.bearing = true;
            break;
        case RouterBitKind::DoubleRoman:
            bit.size = 0.012;
            bit.depth = 0.012;
            bit.angleDegrees = 45.0;
            bit.bearing = true;
            break;
        case RouterBitKind::Mortise:
            bit.size = 0.012;
            bit.depth = 0.025;
            bit.angleDegrees = 45.0;
            bit.bearing = false;
            break;
    }
    return bit;
}

namespace {

const char* routerRefusalText(RouterRefusal refusal)
{
    switch (refusal) {
        case RouterRefusal::None:
            return "";
        case RouterRefusal::InvalidEdge:
            return "Router: refused - that edge cannot take a router profile";
        case RouterRefusal::BorderEdge:
            return "Router: refused - an open edge has no second face to guide the cut";
        case RouterRefusal::CoplanarFaces:
            return "Router: refused - the faces beside that edge are coplanar";
        case RouterRefusal::ConcaveEdge:
            return "Router: refused - only a convex edge can be routed";
        case RouterRefusal::CurvedEdge:
            return "Router: refused - a curved edge or face cannot be routed";
        case RouterRefusal::TooShort:
            return "Router: refused - that edge is too short for the bit";
        case RouterRefusal::RadiusTooLarge:
            return "Router: refused - the bit or depth is too large for the faces beside the edge";
        case RouterRefusal::OpeningBoundary:
            return "Router: refused - an edge on an opening cannot be routed";
        case RouterRefusal::RoundedCorner:
            return "Router: refused - the edge ends at a rounded corner";
        case RouterRefusal::RebuildFailed:
            return "Router: refused - the profiled faces could not be built";
    }
    return "Router: refused - the profile could not be cut";
}

const char* faceSideName(const Vec3& normal)
{
    const double ax = std::abs(normal.x);
    const double ay = std::abs(normal.y);
    const double az = std::abs(normal.z);
    if (ax >= ay && ax >= az) return normal.x >= 0.0 ? "right" : "left";
    if (ay >= ax && ay >= az) return normal.y >= 0.0 ? "back" : "front";
    return normal.z >= 0.0 ? "top" : "bottom";
}

}  // namespace

void RouterTool::clearHover()
{
    hoveredEdge_ = -1;
    referenceFace_ = -1;
    otherFace_ = -1;
    refusal_ = RouterRefusal::None;
    preview_.clear();
}

void RouterTool::activate()
{
    bit_ = defaultRouterBit(RouterBitKind::RoundOver);
    clearHover();
    hasScreen_ = false;
    lastScreen_ = glm::dvec2(0.0);
}

void RouterTool::setBitKind(RouterBitKind kind)
{
    bit_ = defaultRouterBit(kind);
    updatePreview();
}

void RouterTool::cycleBitKind(int step)
{
    int index = static_cast<int>(bit_.kind) + (step < 0 ? -1 : 1);
    index = (index % kRouterBitKindCount + kRouterBitKindCount) % kRouterBitKindCount;
    setBitKind(static_cast<RouterBitKind>(index));
}

void RouterTool::setBearing(bool bearing)
{
    bit_.bearing = bearing && routerBitHasBearing(bit_.kind);
    updatePreview();
}

void RouterTool::setInset(double inset)
{
    bit_.inset = routerBitCanInset(bit_.kind) ? std::max(0.0, inset) : 0.0;
    updatePreview();
}

bool RouterTool::previewDimensions(double size, double depth, double angleDegrees)
{
    if (!(size > kGeometryEpsilon) || !(depth > kGeometryEpsilon) ||
        !(angleDegrees > 0.0 && angleDegrees < 90.0))
        return false;
    bit_.size = size;
    bit_.depth = depth;
    bit_.angleDegrees = angleDegrees;
    updatePreview();
    return true;
}

void RouterTool::toggleReferenceFace()
{
    if (hoveredEdge_ < 0 || referenceFace_ < 0 || otherFace_ < 0) return;
    std::swap(referenceFace_, otherFace_);
    updatePreview();
}

void RouterTool::pick(const InferQuery& query)
{
    if (!query.camera || !query.mesh) {
        clearHover();
        return;
    }
    const Mesh& mesh = document_.mesh();
    const int picked = pickVisibleEdge(query, 8.0);
    if (picked < 0) {
        clearHover();
        return;
    }
    if (picked >= mesh.halfEdgeCount()) {
        clearHover();
        return;
    }
    const HalfEdge& hA = mesh.halfEdges()[picked];
    if (hA.twin < 0) {
        clearHover();
        refusal_ = RouterRefusal::BorderEdge;
        return;
    }
    const HalfEdge& hB = mesh.halfEdges()[hA.twin];
    const int faceA = hA.face;
    const int faceB = hB.face;
    if (faceA < 0 || faceB < 0 || faceA == faceB) {
        clearHover();
        refusal_ = RouterRefusal::InvalidEdge;
        return;
    }

    // Keep a reference face the user already chose for this edge; otherwise
    // prefer the more upward face, which is the one a router base usually
    // rides on.
    int reference = referenceFace_;
    if (reference != faceA && reference != faceB) {
        const Vec3 normalA = mesh.faceNormal(faceA);
        const Vec3 normalB = mesh.faceNormal(faceB);
        reference = normalA.z >= normalB.z ? faceA : faceB;
    }
    hoveredEdge_ = picked;
    referenceFace_ = reference;
    otherFace_ = reference == faceA ? faceB : faceA;
    hasBaseAnchor_ = query.camera != nullptr;
    if (hasBaseAnchor_) {
        baseAnchor_ = closestPointOnHalfEdge(mesh, *query.camera, picked, query.screen);
    }
    updatePreview();
}

void RouterTool::hover(const InferQuery& query)
{
    pick(query);
    if (query.camera && query.mesh) {
        hasScreen_ = true;
        lastScreen_ = query.screen;
    }
    updatePreview();
}

bool RouterTool::canPreview() const
{
    return hoveredEdge_ >= 0 && hoveredEdge_ < document_.mesh().halfEdgeCount() &&
           referenceFace_ >= 0 && otherFace_ >= 0;
}

void RouterTool::updatePreview()
{
    preview_.clear();
    if (hoveredEdge_ < 0) return;
    if (!canPreview()) {
        hoveredEdge_ = -1;
        return;
    }
    const Mesh& mesh = document_.mesh();
    const HalfEdge& hA = mesh.halfEdges()[hoveredEdge_];
    if (hA.twin < 0) {
        hoveredEdge_ = -1;
        return;
    }
    const int refHalf = hA.face == referenceFace_ ? hoveredEdge_ : hA.twin;
    refusal_ = mesh.routerEdgeRefusal(refHalf, bit_);
    if (refusal_ != RouterRefusal::None) return;

    const std::vector<glm::dvec2> profile = routerProfile(bit_);
    if (profile.size() < 2) return;

    const HalfEdge& hRef = mesh.halfEdges()[refHalf];
    const HalfEdge& hOther = mesh.halfEdges()[hRef.twin];
    const Vec3 posA = mesh.vertices()[hRef.origin].position;
    const Vec3 posB = mesh.vertices()[hOther.origin].position;
    const Vec3 normalA = mesh.faceNormal(referenceFace_);
    const Vec3 normalB = mesh.faceNormal(otherFace_);
    const Vec3 edgeVec = posB - posA;
    const double length = glm::length(edgeVec);
    if (length <= kGeometryEpsilon) return;
    const Vec3 E = edgeVec / length;
    const Vec3 TA = glm::normalize(glm::cross(normalA, E));
    const Vec3 TB = glm::normalize(glm::cross(E, normalB));

    std::vector<Vec3> endA;
    std::vector<Vec3> endB;
    endA.reserve(profile.size());
    endB.reserve(profile.size());
    for (const glm::dvec2& point : profile) {
        const Vec3 offset = TA * point.x + TB * point.y;
        endA.push_back(posA + offset);
        endB.push_back(posB + offset);
    }
    for (std::size_t k = 0; k + 1 < profile.size(); ++k) {
        preview_.push_back(endA[k]);
        preview_.push_back(endA[k + 1]);
        preview_.push_back(endB[k]);
        preview_.push_back(endB[k + 1]);
    }
    for (std::size_t k = 0; k < profile.size(); ++k) {
        preview_.push_back(endA[k]);
        preview_.push_back(endB[k]);
    }
    // The router base, so its position on the material is visible. It straddles
    // the edge: 110 mm along it and 90 mm across, with the bit at the anchor.
    if (hasBaseAnchor_) {
        constexpr double kHalfAlong = 0.055;
        constexpr double kHalfAcross = 0.045;
        const Vec3 along = E * kHalfAlong;
        const Vec3 across = TA * kHalfAcross;
        const Vec3 corners[4] = {baseAnchor_ - along - across, baseAnchor_ + along - across,
                                 baseAnchor_ + along + across, baseAnchor_ - along + across};
        for (int i = 0; i < 4; ++i) {
            preview_.push_back(corners[i]);
            preview_.push_back(corners[(i + 1) % 4]);
        }
        const Vec3 bitAlong = E * 0.008;
        const Vec3 bitAcross = TA * 0.008;
        const Vec3 bitCorners[4] = {baseAnchor_ - bitAlong, baseAnchor_ + bitAlong,
                                    baseAnchor_ + bitAlong + bitAcross,
                                    baseAnchor_ - bitAlong + bitAcross};
        for (int i = 0; i < 4; ++i) {
            preview_.push_back(bitCorners[i]);
            preview_.push_back(bitCorners[(i + 1) % 4]);
        }
    }
}

bool RouterTool::click(const InferQuery& query)
{
    if (!query.camera || !query.mesh) return false;
    const Mesh& mesh = document_.mesh();

    // Clicking the adjacent face away from the edge swaps which face the base
    // rides on instead of cutting; a key (Tab) does the same thing.
    if (hoveredEdge_ >= 0 && hoveredEdge_ < mesh.halfEdgeCount()) {
        const int edgeAt = pickVisibleEdge(query, 8.0);
        if (edgeAt < 0) {
            const int faceAt = pickFace(mesh, *query.camera, query.screen, query.cache);
            if (faceAt == referenceFace_ || faceAt == otherFace_) {
                if (faceAt != referenceFace_) toggleReferenceFace();
                else updatePreview();
                return false;
            }
        }
    }

    hover(query);
    if (hoveredEdge_ < 0) return false;
    if (refusal_ != RouterRefusal::None) return false;
    if (!canPreview()) return false;

    const Mesh& current = document_.mesh();
    if (hoveredEdge_ >= current.halfEdgeCount()) return false;
    const HalfEdge& hA = current.halfEdges()[hoveredEdge_];
    if (hA.twin < 0) return false;
    const int refHalf = hA.face == referenceFace_ ? hoveredEdge_ : hA.twin;
    RouterRefusal refusal = RouterRefusal::None;
    const int first = document_.routerEdge(refHalf, bit_, &refusal);
    if (first < 0) {
        refusal_ = refusal;
        preview_.clear();
        return false;
    }
    const RouterBit kept = bit_;
    activate();
    bit_ = kept;
    return true;
}

Prompt RouterTool::prompt(Unit unit) const
{
    if (refusal_ != RouterRefusal::None) {
        Prompt refusal;
        refusal.text = routerRefusalText(refusal_);
        refusal.alert = true;
        return refusal;
    }
    if (hoveredEdge_ < 0 || referenceFace_ < 0 || otherFace_ < 0)
        return {"Router: hover a straight edge to preview a %1 cut - [ ] changes bit",
                routerBitName(bit_.kind)};

    const Mesh& mesh = document_.mesh();
    const std::string reference =
        std::string("base on the ") + faceSideName(mesh.faceNormal(referenceFace_)) + " face";
    const std::string bearing =
        bit_.bearing ? std::string(", bearing on the ") + faceSideName(mesh.faceNormal(otherFace_)) +
                           " face"
                     : std::string(", no bearing face");
    Prompt result;
    result.text = "Router: %1 at %2 - %3; click to cut, Tab swaps face, [ ] changes bit";
    result.name = routerBitName(bit_.kind);
    result.first = formatLength(bit_.depth, unit);
    result.second = reference + bearing;
    return result;
}

}  // namespace wb
