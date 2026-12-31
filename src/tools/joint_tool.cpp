#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Joint
// ---------------------------------------------------------------------------

const char* jointPresetName(JointPreset preset)
{
    switch (preset) {
        case JointPreset::Groove: return "Groove";
        case JointPreset::Rabbet: return "Rabbet";
        case JointPreset::Dado: return "Dado";
        case JointPreset::HalfLap: return "Half lap";
        case JointPreset::Dovetail: return "Dovetail";
        case JointPreset::Mortise: return "Mortise";
        case JointPreset::Tenon: return "Tenon";
    }
    return "";
}

double jointDefaultWidth(JointPreset preset)
{
    switch (preset) {
        case JointPreset::Groove: return 0.006;
        case JointPreset::Rabbet: return 0.012;
        case JointPreset::Dado: return 0.012;
        case JointPreset::HalfLap: return 0.0;
        case JointPreset::Dovetail: return 0.012;
        case JointPreset::Tenon: return 0.012;
    }
    return 0.012;
}

double jointDefaultDepth(JointPreset preset)
{
    switch (preset) {
        case JointPreset::Groove: return 0.006;
        case JointPreset::Rabbet: return 0.012;
        case JointPreset::Dado: return 0.008;
        case JointPreset::HalfLap: return 0.025;
        case JointPreset::Dovetail: return 0.025;
        case JointPreset::Mortise: return 0.025;
        case JointPreset::Tenon: return 0.025;
    }
    return 0.012;
}

const char* jointFamilyName(JointFamily family)
{
    switch (family) {
        case JointFamily::Single: return "Single";
        case JointFamily::ThroughDovetail: return "Through dovetail";
        case JointFamily::BoxJoint: return "Box/finger";
    }
    return "";
}

namespace {

// A stopped groove leaves a shoulder at each end. 10 mm is a common router
// stop and keeps the groove from running out of the board.
constexpr double kJointEndMargin = 0.010;

/// How near the middle of a face a joint placement has to be to snap there:
/// five percent of the face's smaller span, capped so a large board does not
/// grab the pointer from across the face, and floored so a small end face still
/// has a usable target.
double centreSnapRadius(const Mesh& mesh, int face)
{
    const std::vector<int> loop = mesh.faceLoop(face);
    if (loop.size() < 3) return 0.0;

    const Vec3 normal = mesh.faceNormal(face);
    const Vec3 origin = mesh.vertices()[loop.front()].position;
    Vec3 u = mesh.vertices()[loop[1]].position - origin;
    const double length = glm::length(u);
    if (length <= kGeometryEpsilon) return 0.0;
    u /= length;
    const Vec3 v = glm::normalize(glm::cross(normal, u));

    double minU = 0.0;
    double maxU = 0.0;
    double minV = 0.0;
    double maxV = 0.0;
    bool first = true;
    for (int vertex : loop) {
        const Vec3 d = mesh.vertices()[vertex].position - origin;
        const double a = glm::dot(d, u);
        const double b = glm::dot(d, v);
        if (first) {
            minU = maxU = a;
            minV = maxV = b;
            first = false;
        } else {
            minU = std::min(minU, a);
            maxU = std::max(maxU, a);
            minV = std::min(minV, b);
            maxV = std::max(maxV, b);
        }
    }

    const double smaller = std::min(maxU - minU, maxV - minV);
    return std::clamp(smaller * 0.05, 0.0005, 0.005);
}

/// The kernel's refusals, in the Joint tool's own voice: a joint that cannot
/// be cut is not a failed push/pull, even though it uses the same kernel path.
const char* jointRefusalText(PushPullRefusal refusal)
{
    switch (refusal) {
        case PushPullRefusal::None:
            return "";
        case PushPullRefusal::RecessNeedsFloor:
            return "Joint: refused - the cut would pass through the board and leave no floor";
        case PushPullRefusal::FaceHasOpening:
            return "Joint: refused - a face with an opening cannot carry this joint";
        case PushPullRefusal::CurvedSurface:
            break;
        case PushPullRefusal::RebuildFailed:
            return "Joint: refused - the new faces could not be joined to the board";
        case PushPullRefusal::SweepsIntoNeighbour:
            return "Joint: refused - the cut cannot open along that edge";
        case PushPullRefusal::NeighbourWouldFold:
            return "Joint: refused - the faces beside the cut would fold over";
        case PushPullRefusal::LandsOnFace:
            return "Joint: refused - the cut would land on a face already there";
        case PushPullRefusal::SweepsThroughAnotherSolid:
            return "Joint: refused - the cut would pass through another part";
        case PushPullRefusal::NoDistance:
        case PushPullRefusal::InvalidFace:
            break;
    }
    return "Joint: refused - the joint could not be cut";
}

const char* jointPatternRefusalText(JointPatternRefusal refusal)
{
    switch (refusal) {
        case JointPatternRefusal::None:
            return "";
        case JointPatternRefusal::InvalidSettings:
            return "Joint: refused - the pattern needs a positive count and widths";
        case JointPatternRefusal::DoesNotFit:
            return "Joint: refused - that pattern does not fit across this face - use fewer "
                   "sockets or smaller widths";
        case JointPatternRefusal::Overlap:
            return "Joint: refused - the sockets would overlap at the far side - reduce the "
                   "angle or count";
    }
    return "Joint: refused - the pattern could not be laid out";
}

}  // namespace

JointTool::JointTool(Document& document) : document_(document)
{
    for (int index = 0; index < kJointPresetCount; ++index) {
        const auto preset = static_cast<JointPreset>(index);
        presetWidth_[index] = jointDefaultWidth(preset);
        presetDepth_[index] = jointDefaultDepth(preset);
    }
    width_ = presetWidth_[static_cast<int>(preset_)];
    depth_ = presetDepth_[static_cast<int>(preset_)];
}

void JointTool::activate()
{
    face_ = -1;
    point_ = Vec3(0.0);
    snap_ = SnapHit{};
    refusal_ = PushPullRefusal::None;
    tooBig_ = false;
    centered_ = false;
    hasReference_ = false;
    referenceAlong_ = Vec3(0.0);
    referenceInward_ = Vec3(0.0);
    referenceFaceId_ = -1;
    resolvedEdge_ = -1;
    preview_.clear();
    depthPreview_.clear();
    depthPreviewFaces_.clear();
    gaps_.clear();
    patternPolygons_.clear();
    patternFace_ = -1;
    patternRefusal_ = JointPatternRefusal::None;
    patternMismatch_ = false;
}

void JointTool::rememberDimensions()
{
    const int index = static_cast<int>(preset_);
    if (index < 0 || index >= kJointPresetCount) return;
    presetWidth_[index] = width_;
    presetDepth_[index] = depth_;
}

void JointTool::setPreset(JointPreset preset)
{
    // The preset being left keeps the size it was last given, so stepping away
    // with [ ] and back returns to it rather than to the shipped default.
    if (preset != preset_) rememberDimensions();
    const bool wasSingle = family_ == JointFamily::Single;
    family_ = JointFamily::Single;
    mateMode_ = false;
    patternPolygons_.clear();
    preset_ = preset;
    // Returning to single cuts restores the width and depth they had, not the
    // dimensions the repeated pattern last used. A half lap's zero width asks
    // footprint() for half the face, which is what it removes; a typed width
    // overrides it.
    (void)wasSingle;
    const int index = static_cast<int>(preset);
    width_ = index >= 0 && index < kJointPresetCount ? presetWidth_[index]
                                                    : jointDefaultWidth(preset);
    depth_ = index >= 0 && index < kJointPresetCount ? presetDepth_[index]
                                                    : jointDefaultDepth(preset);
    refusal_ = PushPullRefusal::None;
    tooBig_ = false;
    centered_ = false;
    updatePreview();
}

void JointTool::cyclePreset(int step)
{
    // Presets are single cuts; the bracket keys must not pull a pattern family
    // back to One joint behind the user's back.
    if (family_ != JointFamily::Single) return;
    int index = static_cast<int>(preset_) + (step < 0 ? -1 : 1);
    index = (index % kJointPresetCount + kJointPresetCount) % kJointPresetCount;
    setPreset(static_cast<JointPreset>(index));
}

void JointTool::setFamily(JointFamily family)
{
    if (family == family_) return;
    if (family_ == JointFamily::Single) rememberDimensions();
    family_ = family;
    if (family_ != primaryFamily_) mateMode_ = false;
    if (family_ == JointFamily::Single) {
        const int index = static_cast<int>(preset_);
        width_ = index >= 0 && index < kJointPresetCount ? presetWidth_[index]
                                                        : jointDefaultWidth(preset_);
        depth_ = index >= 0 && index < kJointPresetCount ? presetDepth_[index]
                                                        : jointDefaultDepth(preset_);
    } else if (depth_ <= kGeometryEpsilon) {
        depth_ = 0.012;
    }
    refusal_ = PushPullRefusal::None;
    tooBig_ = false;
    centered_ = false;
    patternRefusal_ = JointPatternRefusal::None;
    patternMismatch_ = false;
    patternPolygons_.clear();
    patternFace_ = -1;
    updatePreview();
}

void JointTool::setPatternCount(int count)
{
    count_ = std::clamp(count, 1, 40);
    updatePreview();
}

void JointTool::setFitEvenly(bool fitEvenly)
{
    fitEvenly_ = fitEvenly;
    updatePreview();
}

bool JointTool::previewPattern(int count, double tailWidth, double pinWidth,
                               double angleDegrees, double depth, bool fitEvenly)
{
    if (count < 1 || count > 40 || !(depth > kGeometryEpsilon) ||
        !(angleDegrees > 0.0 && angleDegrees < 60.0))
        return false;
    if (!fitEvenly && (!(tailWidth > kGeometryEpsilon) || !(pinWidth > kGeometryEpsilon)))
        return false;
    count_ = count;
    if (tailWidth > kGeometryEpsilon) tailWidth_ = tailWidth;
    if (pinWidth > kGeometryEpsilon) pinWidth_ = pinWidth;
    angleDegrees_ = angleDegrees;
    depth_ = depth;
    fitEvenly_ = fitEvenly;
    updatePreview();
    return true;
}

void JointTool::setMateMode(bool on)
{
    mateMode_ = on && mateAvailable();
    updatePreview();
}

void JointTool::forgetPrimaryCut()
{
    hasPrimaryCut_ = false;
    mateMode_ = false;
    primaryPieces_.clear();
    patternPieces_.clear();
    primaryFamily_ = JointFamily::ThroughDovetail;
    primaryWidth_ = 0.0;
    primaryHeight_ = 0.0;
    primaryCount_ = 4;
    primaryTailWidth_ = 0.012;
    primaryPinWidth_ = 0.012;
    primaryAngle_ = 10.0;
    primaryFitEvenly_ = true;
    primaryStart_ = 0.0;
    primaryAlong3_ = Vec3(0.0);
    primaryInward3_ = Vec3(0.0);
    primaryNormal3_ = Vec3(0.0);
    primaryAnchor3_ = Vec3(0.0);
    primaryFaceId_ = -1;
    primaryGroup_ = -1;
    patternThrough_ = false;
    patternExtendsPrimary_ = false;
    patternRefusal_ = JointPatternRefusal::None;
    patternMismatch_ = false;
    updatePreview();
}

namespace {

bool pointInLoopProjected(const Mesh& mesh, const std::vector<int>& loop, int axis,
                          const glm::dvec2& point)
{
    bool inside = false;
    const auto project = [axis](const Vec3& p) {
        if (axis == 1) return glm::dvec2(p.z, p.x);
        if (axis == 2) return glm::dvec2(p.x, p.y);
        return glm::dvec2(p.y, p.z);
    };
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const glm::dvec2 a =
            project(mesh.vertices()[static_cast<std::size_t>(loop[i])].position);
        const glm::dvec2 b = project(
            mesh.vertices()[static_cast<std::size_t>(loop[(i + 1) % loop.size()])].position);
        if ((a.y > point.y) != (b.y > point.y)) {
            const double x = a.x + (point.y - a.y) / (b.y - a.y) * (b.x - a.x);
            if (point.x < x) inside = !inside;
        }
    }
    return inside;
}

bool rayCrossesFace(const Mesh& mesh, int face, const Vec3& origin, const Vec3& dir)
{
    if (face < 0 || face >= mesh.faceCount()) return false;
    const Vec3 normal = mesh.faceNormal(face);
    const double denom = glm::dot(dir, normal);
    if (std::abs(denom) < 1e-12) return false;
    const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
    if (loops.empty() || loops.front().size() < 3) return false;
    const Vec3& corner =
        mesh.vertices()[static_cast<std::size_t>(loops.front().front())].position;
    const double t = glm::dot(corner - origin, normal) / denom;
    if (!(t > 1e-9)) return false;
    const Vec3 hit = origin + dir * t;
    const double ax = std::abs(normal.x);
    const double ay = std::abs(normal.y);
    const double az = std::abs(normal.z);
    const int axis = (ay > ax && ay >= az) ? 1 : (az > ax && az > ay) ? 2 : 0;
    const glm::dvec2 projected = axis == 1 ? glm::dvec2(hit.z, hit.x)
                                 : axis == 2 ? glm::dvec2(hit.x, hit.y)
                                             : glm::dvec2(hit.y, hit.z);
    if (!pointInLoopProjected(mesh, loops.front(), axis, projected)) return false;
    for (std::size_t hole = 1; hole < loops.size(); ++hole)
        if (pointInLoopProjected(mesh, loops[hole], axis, projected)) return false;
    return true;
}

/// True when `point` lies inside any solid in the mesh. A socket void of an
/// uncut primary opens to the outside through its mouth, so its centre is
/// outside every solid; in a finished joint the mating board fills the void,
/// and a face chosen by mistake inside solid material is inside the board.
/// Both read as occupied, so neither unlocks Cut matching.
bool pointInsideSolid(const Mesh& mesh, const Vec3& point)
{
    static const Vec3 directions[3] = {
        glm::normalize(Vec3(0.371, 0.529, 0.763)),
        glm::normalize(Vec3(-0.593, 0.287, 0.752)),
        glm::normalize(Vec3(0.223, -0.827, 0.514)),
    };
    int insideVotes = 0;
    for (const Vec3& dir : directions) {
        int crossings = 0;
        double limit = 1e9;
        mesh.raycastFaces(point, dir, limit, [&](int face, double& maxT) {
            (void)maxT;
            if (rayCrossesFace(mesh, face, point, dir)) ++crossings;
        });
        if (crossings % 2 == 1) ++insideVotes;
    }
    return insideVotes >= 2;
}

}  // namespace

bool JointTool::detectPrimaryCut()
{
    const Mesh& mesh = document_.mesh();
    const int faceCount = mesh.faceCount();
    if (faceCount <= 0) return false;

    const auto faceArea = [&mesh](int face) {
        const std::vector<int> loop = mesh.faceLoop(face);
        if (loop.size() < 3) return 0.0;
        const Vec3 anchor = mesh.vertices()[loop.front()].position;
        double area = 0.0;
        for (std::size_t i = 1; i + 1 < loop.size(); ++i) {
            const Vec3& b = mesh.vertices()[loop[i]].position;
            const Vec3& c = mesh.vertices()[loop[i + 1]].position;
            area += 0.5 * glm::length(glm::cross(b - anchor, c - anchor));
        }
        return area;
    };

    // Face components, so a cut is matched to its own board even when boards
    // are not grouped.
    std::vector<std::vector<int>> adjacency(static_cast<std::size_t>(faceCount));
    for (const HalfEdge& edge : mesh.halfEdges()) {
        if (edge.face < 0 || edge.twin < 0) continue;
        const int other = mesh.halfEdges()[edge.twin].face;
        if (other < 0 || other == edge.face) continue;
        adjacency[static_cast<std::size_t>(edge.face)].push_back(other);
    }
    std::vector<char> assigned(static_cast<std::size_t>(faceCount), 0);

    struct DetectedCut {
        bool valid = false;
        JointFamily family = JointFamily::BoxJoint;
        bool matchesCurrent = false;
        double score = 0.0;
        double width = 0.0;
        double height = 0.0;
        double depth = 0.0;
        double maxNormal = 0.0;
        double minAlong = 0.0;
        double minInward = 0.0;
        Vec3 normal{0.0};
        Vec3 along{0.0};
        Vec3 inward{0.0};
        int faceIndex = -1;
        std::vector<JointPatternPiece> pieces;
    };
    DetectedCut best;

    for (int seed = 0; seed < faceCount; ++seed) {
        if (assigned[static_cast<std::size_t>(seed)]) continue;
        std::vector<int> faces;
        std::vector<int> stack{seed};
        assigned[static_cast<std::size_t>(seed)] = 1;
        while (!stack.empty()) {
            const int face = stack.back();
            stack.pop_back();
            faces.push_back(face);
            for (int next : adjacency[static_cast<std::size_t>(face)]) {
                if (assigned[static_cast<std::size_t>(next)]) continue;
                assigned[static_cast<std::size_t>(next)] = 1;
                stack.push_back(next);
            }
        }

        std::vector<int> vertices;
        std::vector<char> seen(mesh.vertexCount(), 0);
        for (int face : faces) {
            for (int vertex : mesh.faceLoop(face)) {
                if (vertex < 0 || vertex >= mesh.vertexCount() || seen[vertex]) continue;
                seen[vertex] = 1;
                vertices.push_back(vertex);
            }
        }
        if (vertices.size() < 8) continue;

        const auto projectRange = [&](const Vec3& axis, double& low, double& high) {
            low = std::numeric_limits<double>::infinity();
            high = -low;
            for (int vertex : vertices) {
                const double value =
                    glm::dot(mesh.vertices()[vertex].position, axis);
                low = std::min(low, value);
                high = std::max(high, value);
            }
        };

        // Group coplanar four-corner faces with one normal: a pattern cut's
        // socket floors are such a group, offset inside the board from the
        // face they were cut into.
        for (int seedFace : faces) {
            if (mesh.faceLoop(seedFace).size() != 4) continue;
            const Vec3 rawNormal = mesh.faceNormal(seedFace);
            const double normalLength = glm::length(rawNormal);
            if (normalLength <= kGeometryEpsilon) continue;
            const Vec3 normal = rawNormal / normalLength;
            const double plane = glm::dot(mesh.faceCenter(seedFace), normal);

            std::vector<int> group;
            bool isFirst = true;
            for (int candidate : faces) {
                if (mesh.faceLoop(candidate).size() != 4) continue;
                const Vec3 rawCandidate = mesh.faceNormal(candidate);
                const double candidateLength = glm::length(rawCandidate);
                if (candidateLength <= kGeometryEpsilon) continue;
                if (glm::dot(rawCandidate / candidateLength, normal) < 0.999) continue;
                if (std::abs(glm::dot(mesh.faceCenter(candidate), normal) - plane) > 1e-6)
                    continue;
                if (candidate < seedFace) isFirst = false;
                group.push_back(candidate);
            }
            if (!isFirst || group.empty()) continue;

            double maxProjection = 0.0;
            double minProjection = 0.0;
            projectRange(normal, minProjection, maxProjection);
            const double depth = maxProjection - plane;
            const double thickness = maxProjection - minProjection;
            if (!(depth > 1e-6) || !(depth < thickness - 1e-6)) continue;

            // The face the pattern was cut into is still present around the
            // sockets; it lies on the board's outer plane facing the same way.
            bool hasMouthFace = false;
            for (int candidate : faces) {
                const Vec3 rawCandidate = mesh.faceNormal(candidate);
                const double candidateLength = glm::length(rawCandidate);
                if (candidateLength <= kGeometryEpsilon) continue;
                if (glm::dot(rawCandidate / candidateLength, normal) < 0.999) continue;
                if (std::abs(glm::dot(mesh.faceCenter(candidate), normal) - maxProjection) >
                    1e-6)
                    continue;
                bool onPlane = true;
                for (int vertex : mesh.faceLoop(candidate)) {
                    if (std::abs(glm::dot(mesh.vertices()[vertex].position, normal) -
                                 maxProjection) > 1e-6) {
                        onPlane = false;
                        break;
                    }
                }
                if (onPlane) {
                    hasMouthFace = true;
                    break;
                }
            }
            if (!hasMouthFace) continue;

            // The board's two in-plane axes are the dominant side-face normals
            // perpendicular to the cut face.
            struct AxisCandidate {
                Vec3 direction{0.0};
                double area = 0.0;
            };
            std::vector<AxisCandidate> axes;
            for (int candidate : faces) {
                const double area = faceArea(candidate);
                if (!(area > 0.0)) continue;
                const Vec3 rawCandidate = mesh.faceNormal(candidate);
                const double candidateLength = glm::length(rawCandidate);
                if (candidateLength <= kGeometryEpsilon) continue;
                const Vec3 unit = rawCandidate / candidateLength;
                if (std::abs(glm::dot(unit, normal)) > 1e-3) continue;
                bool found = false;
                for (AxisCandidate& axis : axes) {
                    if (std::abs(glm::dot(axis.direction, unit)) > 0.999) {
                        axis.area += area;
                        found = true;
                        break;
                    }
                }
                if (!found) axes.push_back({unit, area});
            }
            std::sort(axes.begin(), axes.end(), [](const AxisCandidate& a,
                                                   const AxisCandidate& b) {
                return a.area > b.area;
            });
            if (axes.size() < 2) continue;
            const int second = [&]() {
                for (std::size_t i = 1; i < axes.size(); ++i)
                    if (std::abs(glm::dot(axes.front().direction, axes[i].direction)) < 1e-2)
                        return static_cast<int>(i);
                return -1;
            }();
            if (second < 0) continue;
            const Vec3 axis1 = axes.front().direction;
            Vec3 axis2 = axes[static_cast<std::size_t>(second)].direction;
            axis2 -= axis1 * glm::dot(axis2, axis1);
            const double axis2Length = glm::length(axis2);
            if (axis2Length < 0.9) continue;
            axis2 /= axis2Length;

            const auto facesSpanAxis = [&](const Vec3& axis, double low, double high) {
                const double span = high - low;
                const double tolerance = 1e-4 * span + 1e-7;
                for (int candidate : group) {
                    double faceLow = std::numeric_limits<double>::infinity();
                    double faceHigh = -faceLow;
                    for (int vertex : mesh.faceLoop(candidate)) {
                        const double value =
                            glm::dot(mesh.vertices()[vertex].position, axis);
                        faceLow = std::min(faceLow, value);
                        faceHigh = std::max(faceHigh, value);
                    }
                    if (std::abs((faceHigh - faceLow) - span) > tolerance) return false;
                }
                return true;
            };
            double axis1Low = 0.0;
            double axis1High = 0.0;
            double axis2Low = 0.0;
            double axis2High = 0.0;
            projectRange(axis1, axis1Low, axis1High);
            projectRange(axis2, axis2Low, axis2High);
            const bool full1 = facesSpanAxis(axis1, axis1Low, axis1High);
            const bool full2 = facesSpanAxis(axis2, axis2Low, axis2High);
            if (full1 == full2) continue;
            Vec3 inward = full1 ? axis1 : axis2;
            Vec3 along = full1 ? axis2 : axis1;

            double minInward = 0.0;
            double maxInward = 0.0;
            double minAlong = 0.0;
            double maxAlong = 0.0;
            projectRange(inward, minInward, maxInward);
            projectRange(along, minAlong, maxAlong);
            const double width = maxAlong - minAlong;
            double height = maxInward - minInward;
            if (!(width > kGeometryEpsilon) || !(height > kGeometryEpsilon)) continue;
            const double toleranceV = 1e-4 * height + 1e-7;

            // Dovetail sockets widen away from the reference edge; orient the
            // inward axis from the narrower mouth side to the wider far side.
            double lowWidth = 0.0;
            double highWidth = 0.0;
            for (int candidate : group) {
                double lowMin = std::numeric_limits<double>::infinity();
                double lowMax = -lowMin;
                double highMin = lowMin;
                double highMax = -lowMin;
                int lowCount = 0;
                int highCount = 0;
                for (int vertex : mesh.faceLoop(candidate)) {
                    const Vec3& p = mesh.vertices()[vertex].position;
                    const double v = glm::dot(p, inward);
                    const double u = glm::dot(p, along);
                    if (std::abs(v - minInward) <= toleranceV) {
                        lowMin = std::min(lowMin, u);
                        lowMax = std::max(lowMax, u);
                        ++lowCount;
                    } else if (std::abs(v - maxInward) <= toleranceV) {
                        highMin = std::min(highMin, u);
                        highMax = std::max(highMax, u);
                        ++highCount;
                    }
                }
                if (lowCount == 2 && highCount == 2) {
                    lowWidth += lowMax - lowMin;
                    highWidth += highMax - highMin;
                }
            }
            if (highWidth < lowWidth - 1e-7) {
                inward = -inward;
                projectRange(inward, minInward, maxInward);
                height = maxInward - minInward;
                if (!(height > kGeometryEpsilon)) continue;
            }
            const double finalToleranceV = 1e-4 * height + 1e-7;

            std::vector<JointPatternPiece> pieces;
            bool valid = true;
            for (int candidate : group) {
                JointPatternPiece piece;
                double mouthLow = std::numeric_limits<double>::infinity();
                double mouthHigh = -mouthLow;
                double farLow = mouthLow;
                double farHigh = -mouthLow;
                int mouthCount = 0;
                int farCount = 0;
                for (int vertex : mesh.faceLoop(candidate)) {
                    const Vec3& p = mesh.vertices()[vertex].position;
                    const double v = glm::dot(p, inward);
                    const double u = glm::dot(p, along) - minAlong;
                    if (std::abs(v - minInward) <= finalToleranceV) {
                        mouthLow = std::min(mouthLow, u);
                        mouthHigh = std::max(mouthHigh, u);
                        ++mouthCount;
                    } else if (std::abs(v - maxInward) <= finalToleranceV) {
                        farLow = std::min(farLow, u);
                        farHigh = std::max(farHigh, u);
                        ++farCount;
                    } else {
                        valid = false;
                        break;
                    }
                }
                if (!valid || mouthCount != 2 || farCount != 2) {
                    valid = false;
                    break;
                }
                const double edgeTolerance = 1e-4 * width + 1e-7;
                if (mouthLow < -edgeTolerance || farHigh > width + edgeTolerance) {
                    valid = false;
                    break;
                }
                piece.mouthLow = std::clamp(mouthLow, 0.0, width);
                piece.mouthHigh = std::clamp(mouthHigh, 0.0, width);
                piece.farLow = std::clamp(farLow, 0.0, width);
                piece.farHigh = std::clamp(farHigh, 0.0, width);
                pieces.push_back(piece);
            }
            if (!valid || pieces.empty()) continue;
            std::sort(pieces.begin(), pieces.end(),
                      [](const JointPatternPiece& a, const JointPatternPiece& b) {
                          return a.mouthLow < b.mouthLow;
                      });
            bool overlap = false;
            for (std::size_t i = 1; i < pieces.size(); ++i) {
                if (pieces[i].farLow < pieces[i - 1].farHigh - 1e-7 ||
                    pieces[i].mouthLow < pieces[i - 1].mouthHigh - 1e-7)
                    overlap = true;
            }
            if (overlap) continue;

            // A finished joint is not a pending primary cut, and a face that
            // only looks like a socket floor sits inside solid material. In
            // both cases the sample point is inside a solid, so skip this
            // candidate and stay locked instead of offering a mate on an
            // assembled joint.
            {
                const int count = static_cast<int>(pieces.size());
                const int samples[3] = {0, count / 2, count - 1};
                bool occupied = false;
                for (int s = 0; s < 3 && !occupied; ++s) {
                    if (s > 0 && samples[s] == samples[s - 1]) continue;
                    const JointPatternPiece& piece =
                        pieces[static_cast<std::size_t>(samples[s])];
                    const double u = 0.25 * (piece.mouthLow + piece.mouthHigh +
                                             piece.farLow + piece.farHigh);
                    const double v = 0.5 * height;
                    const Vec3 point = normal * maxProjection + along * (minAlong + u) +
                                       inward * (minInward + v) -
                                       normal * (depth * 0.5);
                    occupied = pointInsideSolid(mesh, point);
                }
                if (occupied) continue;
            }

            double flareSum = 0.0;
            for (const JointPatternPiece& piece : pieces)
                flareSum += (piece.farHigh - piece.farLow) -
                            (piece.mouthHigh - piece.mouthLow);
            const JointFamily family =
                flareSum > 1e-5 ? JointFamily::ThroughDovetail : JointFamily::BoxJoint;
            double groupArea = 0.0;
            for (int candidate : group) groupArea += faceArea(candidate);
            const bool matches = family_ != JointFamily::Single && family == family_;

            if (best.valid && (best.matchesCurrent && !matches)) continue;
            if (best.valid && (!best.matchesCurrent && matches)) {
                // Prefer the active family.
            } else if (best.valid && groupArea <= best.score) {
                continue;
            }

            int chosenFace = -1;
            double chosenArea = -1.0;
            for (int candidate : faces) {
                const Vec3 rawCandidate = mesh.faceNormal(candidate);
                const double candidateLength = glm::length(rawCandidate);
                if (candidateLength <= kGeometryEpsilon) continue;
                if (glm::dot(rawCandidate / candidateLength, normal) < 0.999) continue;
                if (std::abs(glm::dot(mesh.faceCenter(candidate), normal) - maxProjection) >
                    1e-6)
                    continue;
                const double area = faceArea(candidate);
                if (area > chosenArea) {
                    chosenArea = area;
                    chosenFace = candidate;
                }
            }
            if (chosenFace < 0) chosenFace = faces.front();

            best.valid = true;
            best.family = family;
            best.matchesCurrent = matches;
            best.score = groupArea;
            best.width = width;
            best.height = height;
            best.depth = depth;
            best.maxNormal = maxProjection;
            best.minAlong = minAlong;
            best.minInward = minInward;
            best.normal = normal;
            best.along = along;
            best.inward = inward;
            best.faceIndex = chosenFace;
            best.pieces = std::move(pieces);
        }
    }

    if (!best.valid) return false;

    const int pieceCount = static_cast<int>(best.pieces.size());
    const double flare =
        [&best, pieceCount]() {
            double total = 0.0;
            for (const JointPatternPiece& piece : best.pieces)
                total += ((piece.farHigh - piece.farLow) -
                          (piece.mouthHigh - piece.mouthLow)) *
                         0.5;
            return pieceCount > 0 ? total / pieceCount : 0.0;
        }();
    double angle = angleDegrees_;
    if (best.family == JointFamily::ThroughDovetail) {
        angle = std::atan2(std::max(flare, 1e-6), std::max(best.height, 1e-9)) * 180.0 /
                std::numbers::pi;
        angle = std::clamp(angle, 1.0, 60.0);
    }

    bool fitEvenly = true;
    double mouthWidthAverage = 0.0;
    for (const JointPatternPiece& piece : best.pieces)
        mouthWidthAverage += piece.mouthHigh - piece.mouthLow;
    if (pieceCount > 0) mouthWidthAverage /= pieceCount;
    double pinWidthAverage = 0.0;
    if (pieceCount > 1) {
        for (int i = 1; i < pieceCount; ++i)
            pinWidthAverage += best.pieces[static_cast<std::size_t>(i)].mouthLow -
                               best.pieces[static_cast<std::size_t>(i - 1)].mouthHigh;
        pinWidthAverage /= static_cast<double>(pieceCount - 1);
    } else {
        pinWidthAverage = std::max(best.width - mouthWidthAverage, 1e-4);
    }
    const double layoutTolerance = 1e-5;
    if (best.family == JointFamily::ThroughDovetail) {
        const double pitch = best.width / static_cast<double>(pieceCount);
        const double farWidth = pitch * 0.65;
        const double mouthWidth = farWidth - 2.0 * flare;
        if (!(mouthWidth > kGeometryEpsilon)) {
            fitEvenly = false;
        } else {
            for (int i = 0; i < pieceCount && fitEvenly; ++i) {
                const JointPatternPiece& piece = best.pieces[static_cast<std::size_t>(i)];
                const double centre = (static_cast<double>(i) + 0.5) * pitch;
                if (std::abs((piece.mouthLow + piece.mouthHigh) * 0.5 - centre) >
                        layoutTolerance ||
                    std::abs((piece.farLow + piece.farHigh) * 0.5 - centre) >
                        layoutTolerance ||
                    std::abs((piece.mouthHigh - piece.mouthLow) - mouthWidth) >
                        layoutTolerance ||
                    std::abs((piece.farHigh - piece.farLow) - farWidth) > layoutTolerance)
                    fitEvenly = false;
            }
        }
    } else {
        const double unit = best.width / (2.0 * static_cast<double>(pieceCount));
        for (int i = 0; i < pieceCount && fitEvenly; ++i) {
            const JointPatternPiece& piece = best.pieces[static_cast<std::size_t>(i)];
            const double low = 2.0 * static_cast<double>(i) * unit;
            const double high = (2.0 * static_cast<double>(i) + 1.0) * unit;
            if (std::abs(piece.mouthLow - low) > layoutTolerance ||
                std::abs(piece.mouthHigh - high) > layoutTolerance)
                fitEvenly = false;
        }
    }

    hasPrimaryCut_ = true;
    mateMode_ = false;
    family_ = best.family;
    primaryFamily_ = best.family;
    primaryWidth_ = best.width;
    primaryHeight_ = best.height;
    primaryCount_ = pieceCount;
    primaryTailWidth_ = mouthWidthAverage;
    primaryPinWidth_ = pinWidthAverage;
    primaryAngle_ = angle;
    primaryFitEvenly_ = fitEvenly;
    primaryStart_ = fitEvenly ? 0.0 : best.pieces.front().mouthLow;
    primaryPieces_ = best.pieces;
    primaryAlong3_ = best.along;
    primaryInward3_ = best.inward;
    primaryNormal3_ = best.normal;
    primaryAnchor3_ = best.normal * best.maxNormal + best.along * best.minAlong +
                      best.inward * best.minInward;
    primaryFaceId_ = mesh.faceId(best.faceIndex);
    primaryGroup_ = document_.groupIdForFace(best.faceIndex);

    // Mirror the recovered cut's settings onto the live controls so the card
    // shows them and a mate uses the same depth.
    count_ = pieceCount;
    tailWidth_ = mouthWidthAverage;
    pinWidth_ = pinWidthAverage;
    angleDegrees_ = best.family == JointFamily::ThroughDovetail ? angle : angleDegrees_;
    depth_ = best.depth;
    fitEvenly_ = fitEvenly;
    return true;
}

void JointTool::hover(const InferQuery& query)
{
    if (!query.mesh || !query.camera) {
        activate();
        return;
    }

    snap_ = infer(query);
    int face = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
    if (face < 0) face = snap_.face;
    face_ = face;
    // A turned joint keeps its reference edge while the cursor stays on the
    // face; another face starts from that face's nearest edge. The face is
    // remembered by stable id, because a cut from this tool rebuilds the mesh.
    if (query.mesh->faceId(face_) != referenceFaceId_) {
        referenceFaceId_ = query.mesh->faceId(face_);
        hasReference_ = false;
    }
    refusal_ = PushPullRefusal::None;
    tooBig_ = false;
    patternRefusal_ = JointPatternRefusal::None;
    patternMismatch_ = false;
    patternPolygons_.clear();
    patternFace_ = -1;

    centered_ = false;
    // A face with no loop has no plane to build a footprint on; `faceLoop`
    // returns an empty list for one whose half-edge is missing, so the face is
    // dropped here rather than dereferenced below.
    if (face_ >= 0 && query.mesh->faceLoop(face_).empty()) face_ = -1;
    if (face_ >= 0) {
        const Vec3 normal = query.mesh->faceNormal(face_);
        const std::vector<int> loop = query.mesh->faceLoop(face_);
        const Vec3 planePoint = query.mesh->vertices()[loop.front()].position;
        point_ = snap_.valid ? snap_.point : query.mesh->faceCenter(face_);
        // A snap can come from geometry off this face; the footprint is built
        // in the face's plane, so the point is pulled onto it.
        point_ -= normal * glm::dot(point_ - planePoint, normal);

        // Dado, groove and dovetail are placed by where along the face they
        // sit, so the middle is a useful stop. The edge-flush joints span the
        // whole edge and gain nothing from it.
        if (family_ == JointFamily::Single &&
            (preset_ == JointPreset::Groove || preset_ == JointPreset::Dado ||
             preset_ == JointPreset::Dovetail)) {
            const Vec3 centre = query.mesh->faceCenter(face_);
            Vec3 toCentre = centre - point_;
            toCentre -= normal * glm::dot(toCentre, normal);
            if (glm::length(toCentre) <= centreSnapRadius(*query.mesh, face_)) {
                point_ = centre;
                centered_ = true;
            }
        }
    } else {
        point_ = Vec3(0.0);
    }

    updatePreview();
}

void JointTool::turnReference(int step)
{
    if (face_ < 0) return;
    const Mesh& mesh = document_.mesh();
    const std::vector<int> loop = mesh.faceLoop(face_);
    const int count = static_cast<int>(loop.size());
    if (count < 3) return;

    const int start = resolvedEdge_ < 0 ? 0 : resolvedEdge_ % count;
    const int chosen = ((start + step) % count + count) % count;
    const Vec3 a = mesh.vertices()[loop[chosen]].position;
    const Vec3 b = mesh.vertices()[loop[(chosen + 1) % count]].position;
    Vec3 along = b - a;
    if (glm::length(along) <= kGeometryEpsilon) return;
    along = glm::normalize(along);

    // The loop's winding, against the face's own normal, says which side of the
    // chosen edge is inside: that is the side a joint enters from.
    double twiceArea = 0.0;
    const Vec3 normal = mesh.faceNormal(face_);
    for (int i = 0; i < count; ++i) {
        const Vec3 p = mesh.vertices()[loop[i]].position;
        const Vec3 q = mesh.vertices()[loop[(i + 1) % count]].position;
        twiceArea += glm::dot(glm::cross(p, q), normal);
    }
    Vec3 inward = glm::cross(normal, along);
    if (glm::length(inward) <= kGeometryEpsilon) return;
    inward = glm::normalize(inward);
    if (twiceArea < 0.0) inward = -inward;

    hasReference_ = true;
    referenceAlong_ = along;
    referenceInward_ = inward;
    referenceFaceId_ = mesh.faceId(face_);
    updatePreview();
}

bool JointTool::click(const InferQuery& query)
{
    WB_PROFILE_SCOPE("JointTool::click");
    hover(query);
    if (face_ < 0) return false;
    return cut(point_);
}

bool JointTool::previewDimensions(double width, double depth)
{
    if (width < 0.0 || depth <= kGeometryEpsilon) return false;
    width_ = width;
    depth_ = depth;
    // A typed or wheeled size belongs to the preset it was given to.
    rememberDimensions();
    updatePreview();
    return true;
}

bool JointTool::applyDimensions()
{
    if (face_ < 0) return false;
    return cut(point_);
}

bool JointTool::cut(const Vec3& point)
{
    if (patternMode()) return cutPattern(point);
    const std::vector<Vec3> loop = footprint(face_, point);
    if (loop.size() < 3) {
        tooBig_ = true;
        preview_.clear();
        return false;
    }

    const int floor = preset_ == JointPreset::Tenon
                          ? document_.cutTenon(face_, loop, depth_, &refusal_)
                          : document_.cutJoint(face_, loop, depth_, &refusal_);
    if (floor < 0) {
        updatePreview();
        return false;
    }

    // The tool stays armed after a cut: the preset, its size and the turned
    // reference edge all survive, so a run of joints is one hover and click
    // each. The face itself is dropped because the cut rebuilt the mesh, and
    // the reference edge only applies while its loop is unchanged.
    face_ = -1;
    point_ = Vec3(0.0);
    snap_ = SnapHit{};
    refusal_ = PushPullRefusal::None;
    tooBig_ = false;
    centered_ = false;
        resolvedEdge_ = -1;
    preview_.clear();
    depthPreview_.clear();
    depthPreviewFaces_.clear();
    gaps_.clear();
    return true;

}

void JointTool::updatePreview()
{
    preview_.clear();
    depthPreview_.clear();
    depthPreviewFaces_.clear();
    gaps_.clear();
    patternPolygons_.clear();
    if (face_ < 0) return;

    // The walls and the floor as triangles, for the translucent fill that
    // makes the hidden cavity read as a volume inside the board. Every joint
    // footprint is a convex polygon, so the floor fans from its first corner.
    const auto appendDepthFaces = [this](const std::vector<Vec3>& loop, const Vec3& intoBoard) {
        if (loop.size() < 3) return;
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const Vec3& a = loop[i];
            const Vec3& b = loop[(i + 1) % loop.size()];
            const Vec3 aDeep = a + intoBoard;
            const Vec3 bDeep = b + intoBoard;
            depthPreviewFaces_.push_back(a);
            depthPreviewFaces_.push_back(b);
            depthPreviewFaces_.push_back(bDeep);
            depthPreviewFaces_.push_back(a);
            depthPreviewFaces_.push_back(bDeep);
            depthPreviewFaces_.push_back(aDeep);
        }
        const Vec3 firstDeep = loop.front() + intoBoard;
        for (std::size_t i = 1; i + 1 < loop.size(); ++i) {
            depthPreviewFaces_.push_back(firstDeep);
            depthPreviewFaces_.push_back(loop[i] + intoBoard);
            depthPreviewFaces_.push_back(loop[i + 1] + intoBoard);
        }
    };

    if (patternMode()) {
        patternPolygons_ = patternAt(face_, point_);
        if (patternPolygons_.empty()) return;
        const Mesh& mesh = document_.mesh();
        const int previewFace = patternFace_ >= 0 ? patternFace_ : face_;
        if (previewFace < 0 || previewFace >= mesh.faceCount()) return;
        const Vec3 intoBoard = mesh.faceNormal(previewFace) * -depth_;
        for (const std::vector<Vec3>& loop : patternPolygons_) {
            if (loop.size() < 3) continue;
            for (std::size_t i = 0; i < loop.size(); ++i) {
                preview_.push_back(loop[i]);
                preview_.push_back(loop[(i + 1) % loop.size()]);
            }
            for (const Vec3& corner : loop) {
                depthPreview_.push_back(corner);
                depthPreview_.push_back(corner + intoBoard);
            }
            for (std::size_t i = 0; i < loop.size(); ++i) {
                depthPreview_.push_back(loop[i] + intoBoard);
                depthPreview_.push_back(loop[(i + 1) % loop.size()] + intoBoard);
            }
            appendDepthFaces(loop, intoBoard);
        }
        return;
    }

    const std::vector<Vec3> loop = footprint(face_, point_, &gaps_);
    if (loop.size() < 3) {
        gaps_.clear();
        return;
    }
    const Mesh& mesh = document_.mesh();
    const Vec3 intoBoard = mesh.faceNormal(face_) * -depth_;
    for (std::size_t i = 0; i < loop.size(); ++i) {
        preview_.push_back(loop[i]);
        preview_.push_back(loop[(i + 1) % loop.size()]);
    }
    // The cut's depth: one wall line per footprint corner and the floor outline
    // they reach, so the joint's depth and the board's thickness can be
    // compared before the click that commits it.
    for (const Vec3& corner : loop) {
        depthPreview_.push_back(corner);
        depthPreview_.push_back(corner + intoBoard);
    }
    for (std::size_t i = 0; i < loop.size(); ++i) {
        depthPreview_.push_back(loop[i] + intoBoard);
        depthPreview_.push_back(loop[(i + 1) % loop.size()] + intoBoard);
    }
    appendDepthFaces(loop, intoBoard);
}

std::vector<Vec3> JointTool::footprint(int face, const Vec3& point,
                                        std::vector<JointGap>* gaps) const
{
    if (gaps) gaps->clear();
    resolvedEdge_ = -1;
    const Mesh& mesh = document_.mesh();
    if (face < 0 || face >= mesh.faceCount()) return {};
    const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
    if (loops.empty()) return {};
    // The first loop is the face's outline; anything after it is an opening. A
    // face that already has one is still cuttable — a board with a groove in it
    // takes the next groove — as long as the footprint stays in its material.
    const std::vector<int> loop = loops.front();
    if (loop.size() < 3) return {};

    const Vec3 normal = mesh.faceNormal(face);
    const Vec3 origin = mesh.vertices()[loop.front()].position;
    Vec3 u = mesh.vertices()[loop[1]].position - origin;
    const double uLength = glm::length(u);
    if (uLength <= kGeometryEpsilon) return {};
    u /= uLength;
    const Vec3 v = glm::normalize(glm::cross(normal, u));
    const auto to2D = [&](const Vec3& p) {
        const Vec3 d = p - origin;
        return glm::dvec2(glm::dot(d, u), glm::dot(d, v));
    };

    std::vector<glm::dvec2> points;
    points.reserve(loop.size());
    for (int vertex : loop) points.push_back(to2D(mesh.vertices()[vertex].position));

    // A stopped groove needs room for its end stops along the edge's own
    // direction. A board's narrow side has no such room across the thickness,
    // so a short end edge there cannot carry a groove: skip it instead of
    // letting the nearest-edge rule pick it and make the preview vanish near
    // the ends.
    const auto edgeFitsGroove = [&](std::size_t i) {
        const glm::dvec2 a = points[i];
        const glm::dvec2 d = points[(i + 1) % points.size()] - a;
        const double length = glm::length(d);
        if (length <= kGeometryEpsilon) return false;
        const glm::dvec2 dir = d / length;
        double low = std::numeric_limits<double>::infinity();
        double high = -low;
        for (const glm::dvec2& p : points) {
            const double along = glm::dot(p - a, dir);
            low = std::min(low, along);
            high = std::max(high, along);
        }
        return high - low > 2.0 * kJointEndMargin + kGeometryEpsilon;
    };

    // The nearest boundary edge is the joint's reference: a rabbet is flush
    // with it, a dado runs in from it, and a groove runs parallel to it.
    const glm::dvec2 cursor = to2D(point);
    std::size_t edge = 0;
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < points.size(); ++i) {
        if (preset_ == JointPreset::Groove && !edgeFitsGroove(i)) continue;
        const glm::dvec2 a = points[i];
        const glm::dvec2 b = points[(i + 1) % points.size()];
        const glm::dvec2 ab = b - a;
        const double length2 = glm::dot(ab, ab);
        const double t = length2 <= 1e-18
                             ? 0.0
                             : std::clamp(glm::dot(cursor - a, ab) / length2, 0.0, 1.0);
        const double distance = glm::length(cursor - (a + ab * t));
        if (distance < best) {
            best = distance;
            edge = i;
        }
    }

    // The loop's winding says which side is inside. The vertex average is not
    // enough: on a concave face like an L it can sit on the boundary, leaving
    // the inward direction undecided.
    double twiceArea = 0.0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const glm::dvec2& p = points[i];
        const glm::dvec2& q = points[(i + 1) % points.size()];
        twiceArea += p.x * q.y - p.y * q.x;
    }
    const double windingSign = twiceArea < 0.0 ? -1.0 : 1.0;
    const auto edgeInward = [&](std::size_t i) {
        const glm::dvec2 d = points[(i + 1) % points.size()] - points[i];
        const double length = glm::length(d);
        if (length <= kGeometryEpsilon) return glm::dvec2(0.0);
        return glm::dvec2(-d.y, d.x) / length * windingSign;
    };

    // A volume standing on another face keeps a private copy of the rim it
    // rests on, so that rim's edge has no neighbour: a joint run to it asks the
    // kernel to open the cut into a piece's face without stitching the two, and
    // the footprint cannot be split. Prefer a nearby edge whose cut stays
    // between boundaries that do have a neighbour. On a closed face every edge
    // qualifies, so the nearest one is unchanged; on a sheet with no such edge
    // the nearest is used as before.
    const auto edgeIsOpen = [&](std::size_t i) {
        const int a = loop[i];
        const int b = loop[(i + 1) % points.size()];
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const HalfEdge& half = mesh.halfEdges()[h];
            if (half.next < 0) continue;
            const int from = half.origin;
            const int to = mesh.halfEdges()[half.next].origin;
            if ((from == a && to == b) || (from == b && to == a)) return half.twin < 0;
        }
        return false;
    };
    // The boundary a ray from the edge's middle meets going inward.
    const auto farEdge = [&](std::size_t i) {
        const glm::dvec2 from = (points[i] + points[(i + 1) % points.size()]) * 0.5;
        const glm::dvec2 dir = edgeInward(i);
        std::size_t hit = points.size();
        double nearest = std::numeric_limits<double>::infinity();
        for (std::size_t j = 0; j < points.size(); ++j) {
            const glm::dvec2 a = points[j];
            const glm::dvec2 e = points[(j + 1) % points.size()] - a;
            const double denominator = dir.x * e.y - dir.y * e.x;
            if (std::abs(denominator) <= 1e-18) continue;
            const glm::dvec2 w = a - from;
            const double reach = (w.x * e.y - w.y * e.x) / denominator;
            const double segmentParam = (w.x * dir.y - w.y * dir.x) / denominator;
            if (reach > kGeometryEpsilon && segmentParam >= -1e-9 &&
                segmentParam <= 1.0 + 1e-9 && reach < nearest) {
                nearest = reach;
                hit = j;
            }
        }
        return hit;
    };
    bool openFace = false;
    for (std::size_t i = 0; i < points.size() && !openFace; ++i) openFace = edgeIsOpen(i);
    if (openFace) {
        const auto distanceTo = [&](std::size_t i) {
            const glm::dvec2 a = points[i];
            const glm::dvec2 ab = points[(i + 1) % points.size()] - a;
            const double length2 = glm::dot(ab, ab);
            const double t = length2 <= 1e-18
                                 ? 0.0
                                 : std::clamp(glm::dot(cursor - a, ab) / length2, 0.0, 1.0);
            return glm::length(cursor - (a + ab * t));
        };
        std::size_t safeEdge = points.size();
        double safeBest = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < points.size(); ++i) {
            if (edgeIsOpen(i)) continue;
            if (preset_ == JointPreset::Groove && !edgeFitsGroove(i)) continue;
            const std::size_t far = farEdge(i);
            if (far >= points.size() || edgeIsOpen(far)) continue;
            const double distance = distanceTo(i);
            if (distance < safeBest) {
                safeBest = distance;
                safeEdge = i;
            }
        }
        if (safeEdge < points.size()) edge = safeEdge;
    }

    // A turned direction wins over the nearest edge, and is matched as a
    // direction rather than an index: a cut this tool made rebuilds the loop
    // the index would have pointed into. Of the edges running that way with the
    // face on the same side, the one nearest the cursor keeps the joint where
    // it is on screen.
    if (hasReference_ && referenceFaceId_ >= 0 && mesh.faceId(face) == referenceFaceId_) {
        bool found = false;
        std::size_t bestEdge = edge;
        double bestDistance = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < points.size(); ++i) {
            const Vec3 a = mesh.vertices()[loop[i]].position;
            const Vec3 b = mesh.vertices()[loop[(i + 1) % points.size()]].position;
            const Vec3 run = b - a;
            if (glm::length(run) <= kGeometryEpsilon) continue;
            const Vec3 unit = glm::normalize(run);
            if (std::abs(glm::dot(unit, referenceAlong_)) < 0.999) continue;
            const Vec3 candidate = glm::normalize(glm::cross(normal, unit));
            if (glm::dot(candidate, referenceInward_) < 0.999) continue;

            const glm::dvec2 d = points[(i + 1) % points.size()] - points[i];
            const double length2 = glm::dot(d, d);
            const double t =
                length2 <= 1e-18
                    ? 0.0
                    : std::clamp(glm::dot(cursor - points[i], d) / length2, 0.0, 1.0);
            const double distance = glm::length(cursor - (points[i] + d * t));
            if (distance < bestDistance) {
                bestDistance = distance;
                bestEdge = i;
                found = true;
            }
        }
        if (found) edge = bestEdge;
    }
    resolvedEdge_ = static_cast<int>(edge);

    const glm::dvec2 edgeStart = points[edge];
    const glm::dvec2 edgeEnd = points[(edge + 1) % points.size()];
    glm::dvec2 along = edgeEnd - edgeStart;
    const double edgeLength = glm::length(along);
    if (edgeLength <= kGeometryEpsilon) return {};
    along /= edgeLength;
    const glm::dvec2 inward = edgeInward(edge);

    double minAlong = std::numeric_limits<double>::infinity();
    double maxAlong = -minAlong;
    double minInward = minAlong;
    double maxInward = -minAlong;
    for (const glm::dvec2& p : points) {
        const glm::dvec2 d = p - edgeStart;
        const double a = glm::dot(d, along);
        const double b = glm::dot(d, inward);
        minAlong = std::min(minAlong, a);
        maxAlong = std::max(maxAlong, a);
        minInward = std::min(minInward, b);
        maxInward = std::max(maxInward, b);
    }

    // How far the face reaches from the reference edge at `t` along it, in the
    // direction `dir`. `maxInward` is the bounding span, which on a concave face
    // can cross a missing corner; this follows the real boundary instead.
    const auto reachAlong = [&](double t, const glm::dvec2& dir) {
        const glm::dvec2 from = edgeStart + along * t;
        double nearest = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < points.size(); ++i) {
            const glm::dvec2 a = points[i];
            const glm::dvec2 e = points[(i + 1) % points.size()] - a;
            const double denominator = dir.x * e.y - dir.y * e.x;
            if (std::abs(denominator) <= 1e-18) continue;
            const glm::dvec2 w = a - from;
            const double reach = (w.x * e.y - w.y * e.x) / denominator;
            const double segmentParam = (w.x * dir.y - w.y * dir.x) / denominator;
            if (reach > kGeometryEpsilon && segmentParam >= -1e-9 &&
                segmentParam <= 1.0 + 1e-9)
                nearest = std::min(nearest, reach);
        }
        return nearest;
    };
    const auto inwardReach = [&](double t) { return reachAlong(t, inward); };
    const auto backReach = [&](double t) { return reachAlong(t, -inward); };
    // The narrowest inward reach across a span. The reach is linear between
    // boundary vertices, so its ends and every vertex inside them are enough.
    const auto spanReach = [&](double a0, double a1) {
        double reach = std::min(inwardReach(a0), inwardReach(a1));
        for (const glm::dvec2& vertex : points) {
            const double vertexAlong = glm::dot(vertex - edgeStart, along);
            if (vertexAlong > a0 + 1e-12 && vertexAlong < a1 - 1e-12)
                reach = std::min(reach, inwardReach(vertexAlong));
        }
        return reach;
    };

    double width = width_;
    if (preset_ == JointPreset::HalfLap && width <= kGeometryEpsilon) {
        width = (maxInward - minInward) * 0.5;
    }
    const double spanAlong = maxAlong - minAlong;
    if (spanAlong <= kGeometryEpsilon) return {};
    // A dovetail's width, like a dado's, runs along the edge rather than across
    // the face, so the board's thickness must not cap it. A dado is capped by
    // the edge's span: an unclamped width made `maxAlong - width` smaller than
    // `minAlong`, which is an inverted range and aborts std::clamp.
    if (preset_ == JointPreset::Dado || preset_ == JointPreset::Mortise ||
        preset_ == JointPreset::Tenon) {
        width = std::min(width, spanAlong);
    } else if (preset_ != JointPreset::Dovetail) {
        // These joints start at the edge and run inward, so their width is
        // bounded by the face's depth, not by its full bounding span.
        width = std::min(width, std::max(0.0, maxInward));
    }
    if (width <= kGeometryEpsilon || depth_ <= kGeometryEpsilon) return {};

    const glm::dvec2 d = cursor - edgeStart;
    const double cursorAlong = glm::dot(d, along);
    const double cursorInward = glm::dot(d, inward);

    const Vec3 along3 = u * along.x + v * along.y;
    const Vec3 inward3 = u * inward.x + v * inward.y;
    const Vec3 edgeStart3 = mesh.vertices()[loop[edge]].position;

    // A gap is reported from the footprint's side to the face's edge at the same
    // depth, so the viewport can draw the distance where the cut will land.
    const auto addGap = [&](double alongStart, double alongEnd, double inwardStart,
                            double inwardEnd, double distance) {
        if (!gaps || distance <= kGeometryEpsilon) return;
        gaps->push_back(
            JointGap{edgeStart3 + along3 * alongStart + inward3 * inwardStart,
                     edgeStart3 + along3 * alongEnd + inward3 * inwardEnd, distance});
    };

    std::vector<Vec3> corners;
    if (preset_ == JointPreset::Dovetail) {
        // A socket, narrow at the mouth and flared toward the floor, so the
        // matching tail cannot pull straight out. The flare is in the face:
        // push/pull extrudes straight, which is what makes the undercut. The
        // socket runs inward by the cut depth instead of across the whole
        // face: spanning a 400 mm face with a fixed 2 mm flare made the walls
        // 0.3 degrees apart, which read as a straight slot. At the fix the
        // sides taper 4.6 degrees (the documented 12 -> 16 mm over 25 mm).
        const double socketReach = std::min(maxInward, std::max(depth_, 2.0 * width));
        if (socketReach <= kGeometryEpsilon) return {};
        const double flare = socketReach * 0.08;
        const double mouth0 = std::clamp(cursorAlong - width * 0.5, minAlong, maxAlong);
        const double mouth1 = std::clamp(cursorAlong + width * 0.5, minAlong, maxAlong);
        if (mouth1 - mouth0 <= kGeometryEpsilon) return {};
        const double far0 = std::max(minAlong, mouth0 - flare);
        const double far1 = std::min(maxAlong, mouth1 + flare);
        addGap(minAlong, mouth0, 0.0, 0.0, mouth0 - minAlong);
        addGap(mouth1, maxAlong, 0.0, 0.0, maxAlong - mouth1);
        corners = {
            edgeStart3 + along3 * mouth0,
            edgeStart3 + along3 * mouth1,
            edgeStart3 + along3 * far1 + inward3 * socketReach,
            edgeStart3 + along3 * far0 + inward3 * socketReach,
        };
    } else {
        double a0 = 0.0;
        double a1 = edgeLength;
        double b0 = 0.0;
        double b1 = width;
        switch (preset_) {
            case JointPreset::Rabbet:
            case JointPreset::HalfLap: {
                // Both start at the reference edge and run inward by their own
                // width, so the arm the edge belongs to caps them, not the
                // face's bounding span across a missing corner.
                const double reach = spanReach(0.0, edgeLength);
                if (!std::isfinite(reach)) return {};
                width = std::min(width, std::max(0.0, reach));
                b1 = width;
                if (b1 - b0 <= kGeometryEpsilon) return {};
                break;
            }
            case JointPreset::Groove: {
                a0 = minAlong + kJointEndMargin;
                a1 = maxAlong - kJointEndMargin;
                if (a1 - a0 <= kGeometryEpsilon) return {};
                const double reach = spanReach(a0, a1);
                if (!std::isfinite(reach) || reach <= kGeometryEpsilon) return {};
                b0 = std::clamp(cursorInward - width * 0.5, 0.0,
                                std::max(0.0, reach - width));
                b1 = std::min(reach, b0 + width);
                if (b1 - b0 <= kGeometryEpsilon) return {};
                break;
            }
            case JointPreset::Dado: {
                // Across the face: the channel starts at this edge and runs to
                // the far side, so it shows on both of the board's faces.
                b0 = 0.0;
                // Rounding can leave the computed last start a hair below the
                // face's start when the channel is as wide as the face. Clamp
                // against the face itself so the range stays ordered.
                a0 = std::clamp(cursorAlong - width * 0.5, minAlong,
                                std::max(minAlong, maxAlong - width));
                a1 = std::min(maxAlong, a0 + width);
                if (a1 - a0 <= kGeometryEpsilon) return {};
                // The inward reach can shrink inside the footprint's span on a
                // concave face: an L's long arm reaches only its own far side,
                // not across the missing corner the bounding span includes.
                const double reach = spanReach(a0, a1);
                if (!std::isfinite(reach) || reach <= kGeometryEpsilon) return {};
                b1 = std::min(maxInward, reach);
                if (b1 - b0 <= kGeometryEpsilon) return {};
                break;
            }
            case JointPreset::Mortise: {
                // A stopped pocket for a mortise: the cutter's width across the
                // face and four cutter widths along it, centred under the
                // pointer so the position on the material is chosen.
                const double halfLength = 2.0 * width;
                a0 = std::clamp(cursorAlong - halfLength, minAlong, maxAlong);
                a1 = std::clamp(cursorAlong + halfLength, minAlong, maxAlong);
                if (a1 - a0 <= kGeometryEpsilon) return {};
                const double reach = spanReach(a0, a1);
                if (!std::isfinite(reach) || reach <= kGeometryEpsilon) return {};
                b0 = std::clamp(cursorInward - width * 0.5, 0.0,
                                std::max(0.0, reach - width));
                b1 = std::min(reach, b0 + width);
                if (b1 - b0 <= kGeometryEpsilon) return {};
                break;
            }
            case JointPreset::Tenon: {
                // A centered tongue matching the mortise footprint: four cutter
                // widths along the reference edge and one cutter width across
                // it, left standing when the face is cut back by the depth.
                const double halfLength = 2.0 * width;
                const double midAlong = (minAlong + maxAlong) * 0.5;
                const double midInward = (minInward + maxInward) * 0.5;
                a0 = midAlong - halfLength;
                a1 = midAlong + halfLength;
                b0 = midInward - width * 0.5;
                b1 = midInward + width * 0.5;
                if (a0 <= minAlong + kGeometryEpsilon || a1 >= maxAlong - kGeometryEpsilon ||
                    b0 <= minInward + kGeometryEpsilon || b1 >= maxInward - kGeometryEpsilon)
                    return {};
                const double reach = spanReach(a0, a1);
                if (!std::isfinite(reach) || reach <= kGeometryEpsilon) return {};
                break;
            }
            case JointPreset::Dovetail:
                break;  // handled above
        }
        const double midAlong = (a0 + a1) * 0.5;
        const double midInward = (b0 + b1) * 0.5;
        // The clear space beside the footprint runs to the face's real
        // boundary, not to its bounding extent. On a concave face the two
        // differ, and the span would report clearance past a missing corner
        // where the footprint is already flush with the arm's far side.
        double farInward = maxInward;
        const double farReach = inwardReach(midAlong);
        if (std::isfinite(farReach)) farInward = std::min(maxInward, farReach);
        double nearInward = minInward;
        const double nearReach = backReach(midAlong);
        if (std::isfinite(nearReach)) nearInward = std::max(minInward, -nearReach);
        addGap(minAlong, a0, midInward, midInward, a0 - minAlong);
        addGap(a1, maxAlong, midInward, midInward, maxAlong - a1);
        addGap(midAlong, midAlong, nearInward, b0, b0 - nearInward);
        addGap(midAlong, midAlong, b1, farInward, farInward - b1);
        corners = {
            edgeStart3 + along3 * a0 + inward3 * b0,
            edgeStart3 + along3 * a1 + inward3 * b0,
            edgeStart3 + along3 * a1 + inward3 * b1,
            edgeStart3 + along3 * a0 + inward3 * b1,
        };
    }

    const Vec3 winding = glm::cross(corners[1] - corners[0], corners[3] - corners[0]);
    if (glm::dot(winding, normal) < 0.0) std::reverse(corners.begin(), corners.end());
    for (const Vec3& corner : corners) {
        if (!mesh.pointWithinFace(face, corner)) return {};
    }

    // A corner in an opening is refused by `pointWithinFace` above; a strip that
    // crosses one, or a footprint that would enclose it, has all its corners in
    // the material and is refused here.
    if (loops.size() > 1) {
        std::vector<glm::dvec2> outline;
        outline.reserve(corners.size());
        for (const Vec3& corner : corners) outline.push_back(to2D(corner));

        const auto side = [](const glm::dvec2& a, const glm::dvec2& b, const glm::dvec2& c) {
            return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        };
        const auto crosses = [&side](const glm::dvec2& p, const glm::dvec2& q,
                                     const glm::dvec2& r, const glm::dvec2& s) {
            return ((side(p, q, r) > 0.0) != (side(p, q, s) > 0.0)) &&
                   ((side(r, s, p) > 0.0) != (side(r, s, q) > 0.0));
        };

        for (std::size_t h = 1; h < loops.size(); ++h) {
            const std::vector<int>& hole = loops[h];
            if (hole.size() < 3) continue;
            for (std::size_t i = 0; i < hole.size(); ++i) {
                const glm::dvec2 a = to2D(mesh.vertices()[hole[i]].position);
                const glm::dvec2 b =
                    to2D(mesh.vertices()[hole[(i + 1) % hole.size()]].position);
                for (std::size_t j = 0; j < outline.size(); ++j) {
                    if (crosses(outline[j], outline[(j + 1) % outline.size()], a, b)) return {};
                }

                // An opening entirely inside the footprint would be swallowed by
                // the new face, leaving a hole in a hole.
                bool inside = false;
                for (std::size_t j = 0, k = outline.size() - 1; j < outline.size(); k = j++) {
                    if ((outline[j].y > a.y) != (outline[k].y > a.y) &&
                        a.x < (outline[k].x - outline[j].x) * (a.y - outline[j].y) /
                                      (outline[k].y - outline[j].y) +
                                  outline[j].x)
                        inside = !inside;
                }
                if (inside) return {};
            }
        }
    }
    return corners;
}

std::vector<std::vector<Vec3>> JointTool::patternAt(int face, const Vec3& point)
{
    patternRefusal_ = JointPatternRefusal::None;
    patternMismatch_ = false;
    patternThrough_ = false;
    patternExtendsPrimary_ = false;
    patternWidth_ = 0.0;
    patternHeight_ = 0.0;
    patternStart_ = 0.0;
    resolvedEdge_ = -1;
    const Mesh& mesh = document_.mesh();
    if (face < 0 || face >= mesh.faceCount()) return {};
    const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
    if (loops.empty()) return {};
    const std::vector<int> loop = loops.front();
    if (loop.size() < 3) return {};

    const Vec3 normal = mesh.faceNormal(face);
    const Vec3 origin = mesh.vertices()[loop.front()].position;
    Vec3 u = mesh.vertices()[loop[1]].position - origin;
    const double uLength = glm::length(u);
    if (uLength <= kGeometryEpsilon) return {};
    u /= uLength;
    const Vec3 v = glm::normalize(glm::cross(normal, u));
    const auto to2D = [&](const Vec3& p) {
        const Vec3 d = p - origin;
        return glm::dvec2(glm::dot(d, u), glm::dot(d, v));
    };

    std::vector<glm::dvec2> points;
    points.reserve(loop.size());
    for (int vertex : loop) points.push_back(to2D(mesh.vertices()[vertex].position));
    const glm::dvec2 cursor = to2D(point);

    std::size_t edge = 0;
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < points.size(); ++i) {
        const glm::dvec2 a = points[i];
        const glm::dvec2 b = points[(i + 1) % points.size()];
        const glm::dvec2 ab = b - a;
        const double length2 = glm::dot(ab, ab);
        const double t = length2 <= 1e-18
                             ? 0.0
                             : std::clamp(glm::dot(cursor - a, ab) / length2, 0.0, 1.0);
        const double distance = glm::length(cursor - (a + ab * t));
        if (distance < best) {
            best = distance;
            edge = i;
        }
    }

    double twiceArea = 0.0;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const glm::dvec2& p = points[i];
        const glm::dvec2& q = points[(i + 1) % points.size()];
        twiceArea += p.x * q.y - p.y * q.x;
    }
    const double windingSign = twiceArea < 0.0 ? -1.0 : 1.0;
    const auto edgeInward = [&](std::size_t i) {
        const glm::dvec2 d = points[(i + 1) % points.size()] - points[i];
        const double length = glm::length(d);
        if (length <= kGeometryEpsilon) return glm::dvec2(0.0);
        return glm::dvec2(-d.y, d.x) / length * windingSign;
    };

    if (hasReference_ && referenceFaceId_ >= 0 && mesh.faceId(face) == referenceFaceId_) {
        bool found = false;
        std::size_t bestEdge = edge;
        double bestDistance = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < points.size(); ++i) {
            const Vec3 a = mesh.vertices()[loop[i]].position;
            const Vec3 b = mesh.vertices()[loop[(i + 1) % points.size()]].position;
            const Vec3 run = b - a;
            if (glm::length(run) <= kGeometryEpsilon) continue;
            const Vec3 unit = glm::normalize(run);
            if (std::abs(glm::dot(unit, referenceAlong_)) < 0.999) continue;
            const Vec3 candidate = glm::normalize(glm::cross(normal, unit));
            if (glm::dot(candidate, referenceInward_) < 0.999) continue;
            const glm::dvec2 d = points[(i + 1) % points.size()] - points[i];
            const double length2 = glm::dot(d, d);
            const double t =
                length2 <= 1e-18
                    ? 0.0
                    : std::clamp(glm::dot(cursor - points[i], d) / length2, 0.0, 1.0);
            const double distance = glm::length(cursor - (points[i] + d * t));
            if (distance < bestDistance) {
                bestDistance = distance;
                bestEdge = i;
                found = true;
            }
        }
        if (found) edge = bestEdge;
    }
    int patternFace = face;
    glm::dvec2 along(0.0);
    glm::dvec2 inward(0.0);
    double minAlong = 0.0;
    double maxAlong = 0.0;
    double minInward = 0.0;
    double maxInward = 0.0;
    double width = 0.0;
    double height = 0.0;
    Vec3 along3(0.0);
    Vec3 inward3(0.0);
    Vec3 edgeStart3(0.0);

    const bool mateLookup = mateMode_ && hasPrimaryCut_ && family_ == primaryFamily_;
    double rowStart = -1.0;
    if (mateLookup) {
        const double tol = 1e-4;
        if (glm::length(primaryNormal3_) <= kGeometryEpsilon ||
            glm::length(primaryAlong3_) <= kGeometryEpsilon ||
            glm::length(primaryInward3_) <= kGeometryEpsilon) {
            patternMismatch_ = true;
            return {};
        }
        struct MateCandidate {
            int face = -1;
            double width = 0.0;
            double height = 0.0;
            Vec3 anchor{0.0};
            Vec3 along{0.0};
            Vec3 inward{0.0};
            double score = std::numeric_limits<double>::infinity();
        };
        if (family_ == JointFamily::ThroughDovetail) {
            // A dovetail corner mates against the perpendicular board's broad
            // face, which lies parallel to the primary end face and is longer
            // along the primary's thickness axis than the pattern height. The
            // complement is cut through that board's thickness in a band from
            // its end edge, so the tails can pass through.
            const auto broadCandidateFor = [&](int candidate, double score) {
                MateCandidate result;
                if (candidate < 0 || candidate >= mesh.faceCount()) return result;
                if (mesh.faceId(candidate) == primaryFaceId_) return result;
                if (primaryGroup_ >= 0 && document_.groupIdForFace(candidate) == primaryGroup_)
                    return result;
                const Vec3 candidateNormal = glm::normalize(mesh.faceNormal(candidate));
                if (std::abs(glm::dot(candidateNormal, primaryNormal3_)) < 0.999) return result;
                const std::vector<std::vector<int>> candidateLoops = mesh.faceLoops(candidate);
                if (candidateLoops.empty()) return result;
                const std::vector<int>& candidateLoop = candidateLoops.front();
                if (candidateLoop.size() < 3) return result;

                double cMinAlong = std::numeric_limits<double>::infinity();
                double cMaxAlong = -cMinAlong;
                double cMinInward = cMinAlong;
                double cMaxInward = -cMinAlong;
                for (int vertex : candidateLoop) {
                    const Vec3& p = mesh.vertices()[vertex].position;
                    const double a = glm::dot(p, primaryAlong3_);
                    const double b = glm::dot(p, primaryInward3_);
                    cMinAlong = std::min(cMinAlong, a);
                    cMaxAlong = std::max(cMaxAlong, a);
                    cMinInward = std::min(cMinInward, b);
                    cMaxInward = std::max(cMaxInward, b);
                }
                const double cWidth = cMaxAlong - cMinAlong;
                const double cInwardExtent = cMaxInward - cMinInward;
                if (std::abs(cWidth - primaryWidth_) > tol) return result;
                if (cInwardExtent <= primaryHeight_ + tol) return result;

                // The band can sit at either end edge of the broad face. Pick
                // the end nearest the pointer so hovering either end of the
                // board chooses that corner; fall back to the other end if only
                // one edge spans the face.
                const auto endHasEdge = [&](double endInward) {
                    double edgeMinAlong = cMinAlong;
                    double edgeMaxAlong = -cMinAlong;
                    int onEdge = 0;
                    for (int vertex : candidateLoop) {
                        const Vec3& p = mesh.vertices()[vertex].position;
                        const double b = glm::dot(p, primaryInward3_);
                        if (std::abs(b - endInward) > 1e-6) continue;
                        const double a = glm::dot(p, primaryAlong3_);
                        edgeMinAlong = std::min(edgeMinAlong, a);
                        edgeMaxAlong = std::max(edgeMaxAlong, a);
                        ++onEdge;
                    }
                    return onEdge >= 2 && edgeMaxAlong - edgeMinAlong >= cWidth - 1e-6;
                };
                const bool minEnd = endHasEdge(cMinInward);
                const bool maxEnd = endHasEdge(cMaxInward);
                if (!minEnd && !maxEnd) return result;
                const double pointerInward = glm::dot(point, primaryInward3_);
                const bool useMaxEnd =
                    minEnd && maxEnd
                        ? std::abs(pointerInward - cMaxInward) <
                              std::abs(pointerInward - cMinInward)
                        : maxEnd;
                // The complement is laid out with v = 0 at the primary mouth,
                // so the band's inner side must land on the same physical side
                // as that mouth. At the max end the band spans
                // [cMaxInward - height, cMaxInward] in primary inward
                // coordinates; anchoring at its low side keeps v = 0 on the
                // mouth side instead of mirroring the flare.
                const double bandInward =
                    useMaxEnd ? cMaxInward - primaryHeight_ : cMinInward;
                const Vec3 inwardDirection = primaryInward3_;

                const Vec3& p0 = mesh.vertices()[candidateLoop.front()].position;
                const Vec3 anchor =
                    p0 + primaryAlong3_ * (cMinAlong - glm::dot(p0, primaryAlong3_)) +
                    primaryInward3_ * (bandInward - glm::dot(p0, primaryInward3_));
                result.face = candidate;
                result.width = primaryWidth_;
                result.height = primaryHeight_;
                result.anchor = anchor;
                result.along = primaryAlong3_;
                result.inward = inwardDirection;
                result.score = score;
                return result;
            };
            MateCandidate mateBest;
            if (face >= 0) {
                const MateCandidate direct = broadCandidateFor(face, 0.0);
                if (direct.face >= 0) mateBest = direct;
            }
            if (mateBest.face < 0) {
                for (int candidate = 0; candidate < mesh.faceCount(); ++candidate) {
                    const double distance = glm::distance(mesh.faceCenter(candidate), point);
                    const MateCandidate found = broadCandidateFor(candidate, distance);
                    if (found.face >= 0 && found.score < mateBest.score) mateBest = found;
                }
            }
            if (mateBest.face < 0) {
                patternMismatch_ = true;
                return {};
            }
            patternFace = mateBest.face;
            along3 = mateBest.along;
            inward3 = mateBest.inward;
            edgeStart3 = mateBest.anchor;
            minAlong = 0.0;
            minInward = 0.0;
            width = mateBest.width;
            height = mateBest.height;
            resolvedEdge_ = -1;
            patternThrough_ = true;
        } else {
        const auto candidateFor = [&](int candidate, double score) {
            MateCandidate result;
            if (candidate < 0 || candidate >= mesh.faceCount()) return result;
            if (mesh.faceId(candidate) == primaryFaceId_) return result;
            if (primaryGroup_ >= 0 && document_.groupIdForFace(candidate) == primaryGroup_)
                return result;
            const Vec3 candidateNormal = glm::normalize(mesh.faceNormal(candidate));
            const double normalAlignment = glm::dot(candidateNormal, primaryNormal3_);
            // The sockets run along the primary's along axis, so the mating face
            // must contain that direction. A parallel end face and a
            // perpendicular end face at a corner both do; the mate is laid out
            // in the candidate's own face frame either way.
            if (std::abs(glm::dot(candidateNormal, primaryAlong3_)) > 1e-3) return result;
            const bool parallel = std::abs(normalAlignment) >= 0.999;
            Vec3 candidateInward =
                parallel ? primaryInward3_ : glm::cross(candidateNormal, primaryAlong3_);
            const double inwardLength = glm::length(candidateInward);
            if (inwardLength <= kGeometryEpsilon) return result;
            candidateInward /= inwardLength;
            const std::vector<std::vector<int>> candidateLoops = mesh.faceLoops(candidate);
            if (candidateLoops.empty()) return result;
            const std::vector<int>& candidateLoop = candidateLoops.front();
            if (candidateLoop.size() < 3) return result;

            double cMinAlong = std::numeric_limits<double>::infinity();
            double cMaxAlong = -cMinAlong;
            double cMinInward = cMinAlong;
            double cMaxInward = -cMinAlong;
            for (int vertex : candidateLoop) {
                const Vec3& p = mesh.vertices()[vertex].position;
                const double a = glm::dot(p, primaryAlong3_);
                const double b = glm::dot(p, candidateInward);
                cMinAlong = std::min(cMinAlong, a);
                cMaxAlong = std::max(cMaxAlong, a);
                cMinInward = std::min(cMinInward, b);
                cMaxInward = std::max(cMaxInward, b);
            }
            const double cWidth = cMaxAlong - cMinAlong;
            const double cHeight = cMaxInward - cMinInward;
            if (std::abs(cWidth - primaryWidth_) > tol ||
                std::abs(cHeight - primaryHeight_) > tol) {
                return result;
            }
            // The sockets open along the reference edge, so the candidate must
            // have a real boundary edge at the low-inward side spanning the
            // face's width.
            double edgeMinAlong = cMinAlong;
            double edgeMaxAlong = -cMinAlong;
            int onEdge = 0;
            for (int vertex : candidateLoop) {
                const Vec3& p = mesh.vertices()[vertex].position;
                const double b = glm::dot(p, candidateInward);
                if (std::abs(b - cMinInward) > 1e-6) continue;
                const double a = glm::dot(p, primaryAlong3_);
                edgeMinAlong = std::min(edgeMinAlong, a);
                edgeMaxAlong = std::max(edgeMaxAlong, a);
                ++onEdge;
            }
            if (onEdge < 2 || edgeMaxAlong - edgeMinAlong < cWidth - 1e-6) return result;

            const Vec3& p0 = mesh.vertices()[candidateLoop.front()].position;
            const Vec3 anchor = p0 + primaryAlong3_ * (cMinAlong - glm::dot(p0, primaryAlong3_)) +
                                candidateInward * (cMinInward - glm::dot(p0, candidateInward));
            const Vec3 primaryCentre =
                primaryAnchor3_ + primaryAlong3_ * (primaryWidth_ * 0.5) +
                primaryInward3_ * (primaryHeight_ * 0.5);
            if (glm::distance(mesh.faceCenter(candidate), primaryCentre) <= 1e-5) return result;

            result.face = candidate;
            result.width = cWidth;
            result.height = cHeight;
            result.anchor = anchor;
            result.along = primaryAlong3_;
            result.inward = candidateInward;
            result.score = score + (normalAlignment < 0.0 ? 1e-3 : (parallel ? 0.0 : 2e-3));
            return result;
        };

        MateCandidate mateBest;
        // Prefer the hovered face when it already matches, so clicking stays
        // direct; otherwise search every face and take the nearest matching
        // end to the pointer.
        if (face >= 0) {
            const MateCandidate direct = candidateFor(face, 0.0);
            if (direct.face >= 0) mateBest = direct;
        }
        if (mateBest.face < 0) {
            for (int candidate = 0; candidate < mesh.faceCount(); ++candidate) {
                const double distance = glm::distance(mesh.faceCenter(candidate), point);
                const MateCandidate found = candidateFor(candidate, distance);
                if (found.face >= 0 && found.score < mateBest.score) mateBest = found;
            }
        }
        if (mateBest.face < 0) {
            patternMismatch_ = true;
            return {};
        }
        patternFace = mateBest.face;
        along3 = mateBest.along;
        inward3 = mateBest.inward;
        edgeStart3 = mateBest.anchor;
        minAlong = 0.0;
        minInward = 0.0;
        width = mateBest.width;
        height = mateBest.height;
        resolvedEdge_ = -1;
        }
    } else {
        if (mateMode_) {
            patternMismatch_ = true;
            return {};
        }
        // Faces of the board this hovered face belongs to: its group when it
        // has one, otherwise its connected component in the mesh. A cut that
        // split the board leaves several fragments that are all needed to
        // recover the whole end-face frame.
        const auto boardFacesFor = [&](int targetFace) {
            std::vector<int> result;
            const int groupId = document_.groupIdForFace(targetFace);
            if (groupId >= 0) {
                for (const Group& group : document_.groups()) {
                    if (group.id != groupId) continue;
                    for (int faceId : group.faceIds) {
                        const int index = mesh.faceIndexById(faceId);
                        if (index >= 0) result.push_back(index);
                    }
                    break;
                }
            }
            if (!result.empty()) return result;
            std::vector<std::vector<int>> adjacency(mesh.faceCount());
            for (const HalfEdge& halfEdge : mesh.halfEdges()) {
                if (halfEdge.face < 0 || halfEdge.twin < 0) continue;
                const int other = mesh.halfEdges()[halfEdge.twin].face;
                if (other < 0 || other == halfEdge.face) continue;
                adjacency[halfEdge.face].push_back(other);
                adjacency[other].push_back(halfEdge.face);
            }
            std::vector<char> visited(mesh.faceCount(), 0);
            std::vector<int> stack{targetFace};
            visited[targetFace] = 1;
            while (!stack.empty()) {
                const int current = stack.back();
                stack.pop_back();
                result.push_back(current);
                for (int next : adjacency[current]) {
                    if (visited[next]) continue;
                    visited[next] = 1;
                    stack.push_back(next);
                }
            }
            return result;
        };
        const std::vector<int> boardFaces = boardFacesFor(face);

        // A face cut by an earlier socket in this run is only a fragment of
        // the board end. Keep the first cut's full-face frame so later
        // sockets use the whole board width, and let cutPattern add their
        // pieces to the same primary pattern so the mate complements them
        // all. This mirrors what detectPrimaryCut recovers after a reopen.
        bool continuesPrimary = false;
        if (hasPrimaryCut_ && family_ == primaryFamily_ &&
            glm::length(primaryNormal3_) > kGeometryEpsilon &&
            glm::length(primaryAlong3_) > kGeometryEpsilon &&
            glm::length(primaryInward3_) > kGeometryEpsilon &&
            primaryWidth_ > kGeometryEpsilon && primaryHeight_ > kGeometryEpsilon) {
            const Vec3 facePoint = mesh.vertices()[loop.front()].position;
            const double planeOffset =
                glm::dot(facePoint - primaryAnchor3_, primaryNormal3_);
            const Vec3 unitNormal = glm::normalize(mesh.faceNormal(face));
            if (glm::dot(unitNormal, primaryNormal3_) > 0.999 &&
                std::abs(planeOffset) <= 1e-6) {
                if (primaryGroup_ >= 0) {
                    continuesPrimary = document_.groupIdForFace(face) == primaryGroup_;
                } else if (primaryFaceId_ >= 0) {
                    const int primaryFace = mesh.faceIndexById(primaryFaceId_);
                    if (primaryFace >= 0) {
                        continuesPrimary =
                            std::find(boardFaces.begin(), boardFaces.end(), primaryFace) !=
                            boardFaces.end();
                    }
                }
            }
        }

        const auto customRowStart = [&](double faceWidth, double faceHeight,
                                        double cursorU) {
            // A custom-width row has slack on the face, so the pointer along
            // the reference edge places it; at the centre it lands centred.
            // A dovetail also needs room beside its flared far corners.
            const double span = count_ * tailWidth_ + (count_ - 1) * pinWidth_;
            double flare = 0.0;
            if (family_ == JointFamily::ThroughDovetail) {
                const double angle = std::clamp(angleDegrees_, 1.0, 60.0) *
                                     std::numbers::pi / 180.0;
                flare = faceHeight * std::tan(angle);
            }
            const double minStart = flare;
            const double maxStart = faceWidth - span - flare;
            if (maxStart < minStart - 1e-12) return -1.0;
            // A row that exactly fills the face between its two far flares
            // leaves minStart == maxStart up to rounding; clamp requires an
            // ordered range, so a range this close to zero width takes the one
            // start it has.
            if (maxStart <= minStart) return minStart;
            return std::clamp(cursorU - span * 0.5, minStart, maxStart);
        };

        if (continuesPrimary) {
            patternExtendsPrimary_ = true;
            resolvedEdge_ = -1;
            along3 = primaryAlong3_;
            inward3 = primaryInward3_;
            edgeStart3 = primaryAnchor3_;
            minAlong = 0.0;
            minInward = 0.0;
            width = primaryWidth_;
            height = primaryHeight_;
            if (!fitEvenly_)
                rowStart = customRowStart(width, height, glm::dot(point - edgeStart3, along3));
        } else {
            resolvedEdge_ = static_cast<int>(edge);
            const glm::dvec2 edgeStart = points[edge];
            const glm::dvec2 edgeEnd = points[(edge + 1) % points.size()];
            along = edgeEnd - edgeStart;
            const double edgeLength = glm::length(along);
            if (edgeLength <= kGeometryEpsilon) return {};
            along /= edgeLength;
            inward = edgeInward(edge);

            minAlong = std::numeric_limits<double>::infinity();
            maxAlong = -minAlong;
            minInward = minAlong;
            maxInward = -minAlong;
            for (const glm::dvec2& p : points) {
                const glm::dvec2 d = p - edgeStart;
                const double a = glm::dot(d, along);
                const double b = glm::dot(d, inward);
                minAlong = std::min(minAlong, a);
                maxAlong = std::max(maxAlong, a);
                minInward = std::min(minInward, b);
                maxInward = std::max(maxInward, b);
            }
            // A single joint cut (a dado or dovetail across the end face, for
            // example) splits the face into fragments. Measure every coplanar
            // fragment on this board, not just the hovered one, so the
            // pattern still spans the board's real face width and height and
            // its mate can match the other board.
            const Vec3 unitNormal = glm::normalize(normal);
            const double facePlane =
                glm::dot(mesh.vertices()[loop.front()].position, unitNormal);
            for (int candidate : boardFaces) {
                if (candidate == face) continue;
                const Vec3 rawCandidateNormal = mesh.faceNormal(candidate);
                const double candidateLength = glm::length(rawCandidateNormal);
                if (candidateLength <= kGeometryEpsilon) continue;
                if (glm::dot(rawCandidateNormal / candidateLength, unitNormal) < 0.999)
                    continue;
                const std::vector<int> candidateLoop = mesh.faceLoop(candidate);
                if (candidateLoop.empty()) continue;
                bool coplanar = true;
                for (int vertex : candidateLoop) {
                    if (std::abs(glm::dot(mesh.vertices()[vertex].position, unitNormal) -
                                 facePlane) > 1e-6) {
                        coplanar = false;
                        break;
                    }
                }
                if (!coplanar) continue;
                for (int vertex : candidateLoop) {
                    const glm::dvec2 p = to2D(mesh.vertices()[vertex].position);
                    const glm::dvec2 d = p - edgeStart;
                    const double a = glm::dot(d, along);
                    const double b = glm::dot(d, inward);
                    // Fragments across an internal reference edge are on the
                    // other side of the mouth and must not widen the face.
                    if (b < -1e-7) continue;
                    minAlong = std::min(minAlong, a);
                    maxAlong = std::max(maxAlong, a);
                    minInward = std::min(minInward, b);
                    maxInward = std::max(maxInward, b);
                }
            }
            width = maxAlong - minAlong;
            height = maxInward - minInward;
            if (width <= kGeometryEpsilon || height <= kGeometryEpsilon) return {};

            along3 = u * along.x + v * along.y;
            inward3 = u * inward.x + v * inward.y;
            edgeStart3 = mesh.vertices()[loop[edge]].position;
            if (!fitEvenly_) {
                const double cursorU = glm::dot(cursor - edgeStart, along) - minAlong;
                rowStart = customRowStart(width, height, cursorU);
            }
        }
    }

    JointPatternSettings settings;
    settings.kind = family_ == JointFamily::ThroughDovetail ? JointPatternKind::ThroughDovetail
                                                           : JointPatternKind::BoxJoint;
    settings.width = width;
    settings.height = height;
    settings.complement = mateLookup;
    if (mateLookup) {
        if (std::abs(width - primaryWidth_) > 1e-4 || std::abs(height - primaryHeight_) > 1e-4) {
            patternMismatch_ = true;
            return {};
        }
        settings.count = primaryCount_;
        settings.tailWidth = primaryTailWidth_;
        settings.pinWidth = primaryPinWidth_;
        settings.angleDegrees = primaryAngle_;
        settings.fitEvenly = primaryFitEvenly_;
        settings.start = primaryStart_;
    } else {
        settings.count = count_;
        settings.tailWidth = tailWidth_;
        settings.pinWidth = pinWidth_;
        settings.angleDegrees = angleDegrees_;
        settings.fitEvenly = fitEvenly_;
        settings.start = rowStart;
    }
    patternStart_ = settings.start < 0.0 ? 0.0 : settings.start;

    JointPatternRefusal refusal = JointPatternRefusal::None;
    JointPattern pattern;
    if (mateLookup && !primaryPieces_.empty()) {
        pattern = jointComplementFromPieces(width, height, primaryPieces_, &refusal);
    } else {
        pattern = jointPattern2D(settings, &refusal);
    }
    patternRefusal_ = refusal;
    if (refusal != JointPatternRefusal::None || pattern.sockets.empty()) return {};

    // Keep the laid-out spans in 2D so a primary cut remembers exactly what it
    // cut, and later mates are the geometric complement of those spans.
    patternPieces_.clear();
    patternPieces_.reserve(pattern.sockets.size());
    for (const std::vector<glm::dvec2>& socket : pattern.sockets) {
        JointPatternPiece piece;
        double mouthLow = std::numeric_limits<double>::infinity();
        double mouthHigh = -mouthLow;
        double farLow = mouthLow;
        double farHigh = -mouthLow;
        for (const glm::dvec2& corner : socket) {
            if (corner.y < height * 0.5) {
                mouthLow = std::min(mouthLow, corner.x);
                mouthHigh = std::max(mouthHigh, corner.x);
            } else {
                farLow = std::min(farLow, corner.x);
                farHigh = std::max(farHigh, corner.x);
            }
        }
        if (!(mouthLow <= mouthHigh) || !(farLow <= farHigh)) continue;
        piece.mouthLow = mouthLow;
        piece.mouthHigh = mouthHigh;
        piece.farLow = farLow;
        piece.farHigh = farHigh;
        patternPieces_.push_back(piece);
    }

    const Vec3 patternNormal =
        patternFace == face ? normal : mesh.faceNormal(patternFace);

    // A pattern footprint that crosses an opening, or swallows one, would have
    // to cut through a hole rather than the face material. Refuse it before
    // previewing it, the same way a single joint checks its footprint.
    const auto crossesOpening = [&](const std::vector<Vec3>& outline3d) {
        const std::vector<std::vector<int>> rings = mesh.faceLoops(patternFace);
        if (rings.size() <= 1 || rings.front().size() < 3) return false;
        const Vec3 ringOrigin = mesh.vertices()[rings.front().front()].position;
        Vec3 ru = mesh.vertices()[rings.front()[1]].position - ringOrigin;
        if (glm::length(ru) <= kGeometryEpsilon) return false;
        ru = glm::normalize(ru);
        const Vec3 rv = glm::normalize(glm::cross(mesh.faceNormal(patternFace), ru));
        const auto projectRing = [&](const Vec3& p) {
            const Vec3 d = p - ringOrigin;
            return glm::dvec2(glm::dot(d, ru), glm::dot(d, rv));
        };
        std::vector<glm::dvec2> outline;
        outline.reserve(outline3d.size());
        for (const Vec3& p : outline3d) outline.push_back(projectRing(p));
        const auto side = [](const glm::dvec2& a, const glm::dvec2& b,
                             const glm::dvec2& c) {
            return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        };
        const auto crosses = [&side](const glm::dvec2& p, const glm::dvec2& q,
                                     const glm::dvec2& r, const glm::dvec2& s) {
            return ((side(p, q, r) > 0.0) != (side(p, q, s) > 0.0)) &&
                   ((side(r, s, p) > 0.0) != (side(r, s, q) > 0.0));
        };
        for (std::size_t h = 1; h < rings.size(); ++h) {
            const std::vector<int>& hole = rings[h];
            if (hole.size() < 3) continue;
            for (std::size_t i = 0; i < hole.size(); ++i) {
                const glm::dvec2 a = projectRing(mesh.vertices()[hole[i]].position);
                const glm::dvec2 b =
                    projectRing(mesh.vertices()[hole[(i + 1) % hole.size()]].position);
                for (std::size_t j = 0; j < outline.size(); ++j) {
                    if (crosses(outline[j], outline[(j + 1) % outline.size()], a, b))
                        return true;
                }
                bool inside = false;
                for (std::size_t j = 0, k = outline.size() - 1; j < outline.size(); k = j++) {
                    if ((outline[j].y > a.y) != (outline[k].y > a.y) &&
                        a.x < (outline[k].x - outline[j].x) * (a.y - outline[j].y) /
                                      (outline[k].y - outline[j].y) +
                                  outline[j].x)
                        inside = !inside;
                }
                if (inside) return true;
            }
        }
        return false;
    };

    std::vector<std::vector<Vec3>> result;
    result.reserve(pattern.sockets.size());
    for (const std::vector<glm::dvec2>& socket : pattern.sockets) {
        if (socket.size() < 3) continue;
        std::vector<Vec3> world;
        world.reserve(socket.size());
        for (const glm::dvec2& p : socket) {
            world.push_back(edgeStart3 + along3 * (minAlong + p.x) +
                            inward3 * (minInward + p.y));
        }
        const Vec3 winding =
            glm::cross(world[1] - world[0], world[world.size() - 1] - world[0]);
        if (glm::dot(winding, patternNormal) < 0.0)
            std::reverse(world.begin(), world.end());
        for (const Vec3& corner : world) {
            if (!mesh.pointWithinFace(patternFace, corner)) {
                patternRefusal_ = JointPatternRefusal::DoesNotFit;
                return {};
            }
        }
        if (crossesOpening(world)) {
            patternRefusal_ = JointPatternRefusal::DoesNotFit;
            return {};
        }
        result.push_back(std::move(world));
    }
    if (result.empty()) return {};
    patternFace_ = patternFace;
    patternFaceId_ = mesh.faceId(patternFace);
    patternAlong3_ = along3;
    patternInward3_ = inward3;
    patternNormal3_ = patternNormal;
    patternAnchor3_ = edgeStart3 + along3 * minAlong + inward3 * minInward;
    patternWidth_ = width;
    patternHeight_ = height;
    return result;
}

bool JointTool::cutPattern(const Vec3& point)
{
    const std::vector<std::vector<Vec3>> polygons = patternAt(face_, point);
    if (polygons.empty()) {
        preview_.clear();
        depthPreview_.clear();
        depthPreviewFaces_.clear();
        patternPolygons_.clear();
        return false;
    }

    const int cutFace = patternFace_ >= 0 ? patternFace_ : face_;
    const int cutGroup = cutFace >= 0 ? document_.groupIdForFace(cutFace) : -1;
    PushPullRefusal refusal = PushPullRefusal::None;
    const bool through = patternThrough_;

    // A mate cut often happens while the mating board already sits against the
    // primary board. The cut must carve only the board it was aimed at, so the
    // primary board's solid is handed to cutJoints to move clear for the cut
    // and put back inside that same edit.
    std::vector<int> asideVertices;
    Vec3 asideShift(0.0);
    if (mateMode_ && hasPrimaryCut_ && cutFace >= 0) {
        const Mesh& mesh = document_.mesh();
        std::vector<int> primaryFaces;
        if (primaryGroup_ >= 0) {
            for (const Group& group : document_.groups()) {
                if (group.id != primaryGroup_) continue;
                for (int faceId : group.faceIds) {
                    const int face = mesh.faceIndexById(faceId);
                    if (face >= 0) primaryFaces.push_back(face);
                }
                break;
            }
        } else if (primaryFaceId_ >= 0) {
            const int start = mesh.faceIndexById(primaryFaceId_);
            if (start >= 0) {
                std::vector<std::vector<int>> adjacent(mesh.faceCount());
                for (const HalfEdge& edge : mesh.halfEdges()) {
                    if (edge.face < 0 || edge.twin < 0) continue;
                    const int other = mesh.halfEdges()[edge.twin].face;
                    if (other < 0 || other == edge.face) continue;
                    adjacent[edge.face].push_back(other);
                    adjacent[other].push_back(edge.face);
                }
                std::vector<char> visited(mesh.faceCount(), 0);
                std::vector<int> stack{start};
                visited[start] = 1;
                while (!stack.empty()) {
                    const int face = stack.back();
                    stack.pop_back();
                    primaryFaces.push_back(face);
                    for (int next : adjacent[face]) {
                        if (visited[next]) continue;
                        visited[next] = 1;
                        stack.push_back(next);
                    }
                }
            }
        }
        const bool targetsPrimary =
            std::find(primaryFaces.begin(), primaryFaces.end(), cutFace) != primaryFaces.end();
        if (!primaryFaces.empty() && !targetsPrimary) {
            std::vector<char> primaryFace(mesh.faceCount(), 0);
            for (int face : primaryFaces) primaryFace[face] = 1;
            std::vector<char> primaryVertex(mesh.vertexCount(), 0);
            for (int face : primaryFaces) {
                for (int vertex : mesh.faceLoop(face)) {
                    if (vertex < 0 || vertex >= mesh.vertexCount() || primaryVertex[vertex]) continue;
                    primaryVertex[vertex] = 1;
                    asideVertices.push_back(vertex);
                }
            }
            bool sharesGeometry = false;
            for (int face = 0; face < mesh.faceCount() && !sharesGeometry; ++face) {
                if (primaryFace[face]) continue;
                for (int vertex : mesh.faceLoop(face)) {
                    if (vertex >= 0 && vertex < mesh.vertexCount() && primaryVertex[vertex]) {
                        sharesGeometry = true;
                        break;
                    }
                }
            }
            if (!sharesGeometry && !asideVertices.empty()) {
                double restMinX = std::numeric_limits<double>::infinity();
                double restMaxX = -restMinX;
                double restMinY = restMinX;
                double restMaxY = -restMinX;
                double restMinZ = restMinX;
                double restMaxZ = -restMinX;
                double primaryMinX = restMinX;
                bool hasRest = false;
                for (int vertex = 0; vertex < mesh.vertexCount(); ++vertex) {
                    const Vec3& vertexPoint = mesh.vertices()[vertex].position;
                    if (primaryVertex[vertex]) {
                        primaryMinX = std::min(primaryMinX, vertexPoint.x);
                        continue;
                    }
                    hasRest = true;
                    restMinX = std::min(restMinX, vertexPoint.x);
                    restMaxX = std::max(restMaxX, vertexPoint.x);
                    restMinY = std::min(restMinY, vertexPoint.y);
                    restMaxY = std::max(restMaxY, vertexPoint.y);
                    restMinZ = std::min(restMinZ, vertexPoint.z);
                    restMaxZ = std::max(restMaxZ, vertexPoint.z);
                }
                if (hasRest) {
                    const double extent = std::max({restMaxX - restMinX, restMaxY - restMinY,
                                                    restMaxZ - restMinZ, 1e-6});
                    asideShift = Vec3((restMaxX + extent + 1.0) - primaryMinX, 0.0, 0.0);
                }
            }
        }
    }

    const std::vector<int> floors = document_.cutJoints(
        cutFace, polygons, depth_, &refusal, through, asideVertices, asideShift);
    if (floors.empty()) {
        refusal_ = refusal;
        updatePreview();
        return false;
    }

    const int pitchCount = mateMode_ ? primaryCount_ : count_;
    if (cutGroup >= 0 && patternWidth_ > kGeometryEpsilon && pitchCount > 0)
        document_.setGroupJointPitch(cutGroup, patternWidth_ / static_cast<double>(pitchCount));

    if (!mateMode_ && family_ != JointFamily::Single) {
        bool merged = false;
        if (patternExtendsPrimary_ && hasPrimaryCut_ && primaryFamily_ == family_ &&
            !primaryPieces_.empty() && !patternPieces_.empty()) {
            std::vector<JointPatternPiece> combined = primaryPieces_;
            combined.insert(combined.end(), patternPieces_.begin(), patternPieces_.end());
            std::sort(combined.begin(), combined.end(),
                      [](const JointPatternPiece& a, const JointPatternPiece& b) {
                          return a.mouthLow < b.mouthLow;
                      });
            bool overlap = false;
            for (std::size_t i = 1; i < combined.size(); ++i) {
                if (combined[i].mouthLow < combined[i - 1].mouthHigh - 1e-9 ||
                    combined[i].farLow < combined[i - 1].farHigh - 1e-9) {
                    overlap = true;
                    break;
                }
            }
            if (!overlap) {
                merged = true;
                primaryPieces_ = std::move(combined);
                primaryCount_ = static_cast<int>(primaryPieces_.size());
                primaryStart_ = primaryPieces_.front().mouthLow;
                primaryFitEvenly_ = false;
                primaryFaceId_ = patternFaceId_;
            }
        }
        if (!merged) {
            hasPrimaryCut_ = true;
            primaryFamily_ = family_;
            primaryWidth_ = patternWidth_;
            primaryHeight_ = patternHeight_;
            primaryCount_ = count_;
            primaryTailWidth_ = tailWidth_;
            primaryPinWidth_ = pinWidth_;
            primaryAngle_ = angleDegrees_;
            primaryFitEvenly_ = fitEvenly_;
            primaryStart_ = patternStart_;
            primaryPieces_ = patternPieces_;
            primaryAlong3_ = patternAlong3_;
            primaryInward3_ = patternInward3_;
            primaryNormal3_ = patternNormal3_;
            primaryAnchor3_ = patternAnchor3_;
            primaryFaceId_ = patternFaceId_;
            primaryGroup_ = cutGroup;
        }
    }

    // Stay armed with the same pattern for the next board.
    face_ = -1;
    point_ = Vec3(0.0);
    snap_ = SnapHit{};
    refusal_ = PushPullRefusal::None;
    tooBig_ = false;
    centered_ = false;
    resolvedEdge_ = -1;
    preview_.clear();
    depthPreview_.clear();
    depthPreviewFaces_.clear();
    gaps_.clear();
    patternPolygons_.clear();
    patternFace_ = -1;
    patternRefusal_ = JointPatternRefusal::None;
    patternMismatch_ = false;
    patternThrough_ = false;
    patternExtendsPrimary_ = false;
    return true;
}

Prompt JointTool::prompt(Unit unit) const
{
    (void)unit;
    if (refusal_ != PushPullRefusal::None) {
        Prompt refusal;
        refusal.text = jointRefusalText(refusal_);
        refusal.alert = true;
        return refusal;
    }
    if (patternMode() && patternMismatch_) {
        Prompt refusal;
        refusal.text = "Joint: refused - the mating face must match the first board's width "
                       "and height";
        refusal.alert = true;
        return refusal;
    }
    if (patternMode() && patternRefusal_ != JointPatternRefusal::None) {
        Prompt refusal;
        refusal.text = jointPatternRefusalText(patternRefusal_);
        refusal.alert = true;
        return refusal;
    }
    if (tooBig_) {
        Prompt refusal;
        refusal.text = "Joint: that joint does not fit on this face - move nearer an edge or "
                       "type smaller dimensions";
        refusal.alert = true;
        return refusal;
    }

    if (patternMode()) {
        Prompt result;
        if (mateMode_) {
            result.text =
                "Joint: mate cut - click the mating board end to cut the matching half of the "
                "%1 pattern";
            result.name = jointFamilyName(family_);
        } else {
            result.text =
                "Joint: click a board end to cut a %1 pattern - the Joints card sets sockets "
                "and spacing";
            result.name = jointFamilyName(family_);
        }
        return result;
    }

    Prompt result;
    switch (preset_) {
        case JointPreset::Groove:
            result.text =
                "Joint: click a board face to cut a stopped groove - [ ] changes the preset";
            break;
        case JointPreset::Rabbet:
            result.text = "Joint: click a board face to cut a rabbet - [ ] changes the preset";
            break;
        case JointPreset::Dado:
            result.text =
                "Joint: click a board face to cut a through dado - [ ] changes the preset";
            break;
        case JointPreset::HalfLap:
            result.text =
                "Joint: click a board face to cut a half-lap notch - [ ] changes the preset";
            break;
        case JointPreset::Dovetail:
            result.text = "Joint: click a board end face to cut a dovetail socket - [ ] changes "
                          "the preset";
            break;
        case JointPreset::Mortise:
            result.text = "Joint: click a board face to cut a mortise - [ ] changes the preset";
            break;
        case JointPreset::Tenon:
            result.text =
                "Joint: click a board end face to cut a centered tenon - [ ] changes the preset";
            break;
    }
    if (centered_) result.suffix = " - centred on the face";
    return result;
}

}  // namespace wb
