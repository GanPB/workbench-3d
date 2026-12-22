#include "infer/board.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

#include "model/camera.h"
#include "model/document.h"
#include "kernel/mesh.h"

namespace wb {
namespace {

constexpr double kBoardBoxTolerance = 1e-4;

Vec3 canonicalAxis(Vec3 axis)
{
    const double length = glm::length(axis);
    if (length <= kGeometryEpsilon) return axis;
    axis /= length;
    int dominant = 0;
    for (int i = 1; i < 3; ++i) {
        if (std::abs(axis[i]) > std::abs(axis[dominant])) dominant = i;
    }
    if (axis[dominant] < 0.0) axis = -axis;
    return axis;
}

/// The board seen through every axis ordering that keeps its sorted half
/// extents. Equal long axes (a square board face) have no intrinsic length and
/// width order, so a corner pose may need axis 0 and axis 1 swapped.
std::vector<BoardShape> boardAxisVariants(const BoardShape& shape)
{
    static constexpr std::array<std::array<int, 3>, 6> permutations = {{
        {0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}}};
    std::vector<BoardShape> variants;
    for (const std::array<int, 3>& permutation : permutations) {
        bool sameExtents = true;
        for (int i = 0; i < 3; ++i) {
            const int source = permutation[static_cast<std::size_t>(i)];
            if (std::abs(shape.half[static_cast<std::size_t>(source)] - shape.half[i]) > 1e-6) {
                sameExtents = false;
                break;
            }
        }
        if (!sameExtents) continue;
        BoardShape variant = shape;
        for (int i = 0; i < 3; ++i) {
            const int source = permutation[static_cast<std::size_t>(i)];
            variant.axis[i] = shape.axis[static_cast<std::size_t>(source)];
            variant.half[i] = shape.half[static_cast<std::size_t>(source)];
        }
        bool duplicate = false;
        for (const BoardShape& existing : variants) {
            bool sameAxes = true;
            for (int i = 0; i < 3; ++i) {
                if (glm::length(existing.axis[i] - variant.axis[i]) > 1e-6) {
                    sameAxes = false;
                    break;
                }
            }
            if (sameAxes) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) variants.push_back(std::move(variant));
    }
    return variants;
}

Vec3 nearestPointOnEdge(const Camera& camera, const Vec3& start, const Vec3& end,
                        const glm::dvec2& screen)
{
    glm::dvec2 projectedStart;
    glm::dvec2 projectedEnd;
    if (camera.project(start, projectedStart) && camera.project(end, projectedEnd)) {
        const glm::dvec2 direction = projectedEnd - projectedStart;
        const double length2 = glm::dot(direction, direction);
        if (length2 > 1e-12) {
            const double t = std::clamp(glm::dot(screen - projectedStart, direction) / length2,
                                        0.0, 1.0);
            return start + (end - start) * t;
        }
    }
    return 0.5 * (start + end);
}

}  // namespace

double BoardShape::extentAlong(const Vec3& direction) const
{
    double total = 0.0;
    for (std::size_t i = 0; i < axis.size(); ++i)
        total += std::abs(glm::dot(axis[i], direction)) * half[i];
    return total;
}

std::vector<Vec3> BoardShape::previewAt(const Vec3& translation) const
{
    std::vector<Vec3> lines;
    if (!valid) return lines;
    const Vec3 centre = center + translation;
    std::array<Vec3, 8> corners;
    for (int bit = 0; bit < 8; ++bit) {
        corners[static_cast<std::size_t>(bit)] =
            centre + axis[0] * ((bit & 1) ? half[0] : -half[0]) +
            axis[1] * ((bit & 2) ? half[1] : -half[1]) +
            axis[2] * ((bit & 4) ? half[2] : -half[2]);
    }
    const auto add = [&lines, &corners](int a, int b) {
        lines.push_back(corners[static_cast<std::size_t>(a)]);
        lines.push_back(corners[static_cast<std::size_t>(b)]);
    };
    for (int bit = 0; bit < 8; ++bit) {
        for (int axisIndex = 0; axisIndex < 3; ++axisIndex) {
            const int mask = 1 << axisIndex;
            if (bit & mask) continue;
            add(bit, bit | mask);
        }
    }
    return lines;
}

const char* boardSnapLabel(BoardSnapKind kind)
{
    switch (kind) {
        case BoardSnapKind::EndToEnd: return "End to end";
        case BoardSnapKind::FaceToFace: return "Face to face";
        case BoardSnapKind::FlushSide: return "Flush side";
        case BoardSnapKind::CenteredWidth: return "Centered width";
        case BoardSnapKind::JointSeat: return "Joint seat";
        case BoardSnapKind::Corner: return "Corner joint";
        case BoardSnapKind::None: break;
    }
    return "";
}

BoardShape boardShapeForMesh(const Mesh& mesh, const Group& group, int groupId)
{
    BoardShape shape;
    if (group.faceIds.empty()) return shape;
    shape.groupId = groupId;

    std::vector<int> faces;
    std::set<int> vertices;
    for (int faceId : group.faceIds) {
        const int face = mesh.faceIndexById(faceId);
        if (face < 0 || face >= mesh.faceCount()) continue;
        faces.push_back(face);
        for (int vertex : mesh.faceLoop(face))
            if (vertex >= 0 && vertex < mesh.vertexCount()) vertices.insert(vertex);
    }
    if (faces.size() < 4 || vertices.size() < 4) return BoardShape{};

    // Geometric recognition is strict: an ordinary grouped object only counts
    // as a board when it is exactly a closed six-face box. Add Board tags its
    // group so a subsequent joint or router cut keeps it recognised.
    if (!group.isBoard && (faces.size() != 6 || vertices.size() != 8)) return BoardShape{};

    std::vector<Vec3> normals;
    for (int face : faces) {
        const Vec3 normal = mesh.faceNormal(face);
        if (glm::length(normal) <= kGeometryEpsilon) continue;
        normals.push_back(glm::normalize(normal));
    }
    if (normals.size() < 3) return BoardShape{};

    std::vector<Vec3> points;
    points.reserve(vertices.size());
    for (int vertex : vertices) points.push_back(mesh.vertices()[vertex].position);

    bool found = false;
    std::array<Vec3, 3> bestAxes{};
    double bestAligned = -1.0;
    double bestVolume = std::numeric_limits<double>::infinity();
    for (const Vec3& first : normals) {
        for (const Vec3& second : normals) {
            if (std::abs(glm::dot(first, second)) >= 0.999) continue;
            const Vec3 a = glm::normalize(first);
            Vec3 b = second - a * glm::dot(second, a);
            if (glm::length(b) <= kGeometryEpsilon) continue;
            b = glm::normalize(b);
            Vec3 c = glm::cross(a, b);
            if (glm::length(c) <= kGeometryEpsilon) continue;
            c = glm::normalize(c);
            const std::array<Vec3, 3> axes{a, b, c};

            double minExtent[3] = {std::numeric_limits<double>::infinity(),
                                   std::numeric_limits<double>::infinity(),
                                   std::numeric_limits<double>::infinity()};
            double maxExtent[3] = {-std::numeric_limits<double>::infinity(),
                                   -std::numeric_limits<double>::infinity(),
                                   -std::numeric_limits<double>::infinity()};
            for (const Vec3& point : points) {
                for (int k = 0; k < 3; ++k) {
                    const double value = glm::dot(point, axes[static_cast<std::size_t>(k)]);
                    minExtent[k] = std::min(minExtent[k], value);
                    maxExtent[k] = std::max(maxExtent[k], value);
                }
            }
            const double ext0 = maxExtent[0] - minExtent[0];
            const double ext1 = maxExtent[1] - minExtent[1];
            const double ext2 = maxExtent[2] - minExtent[2];
            if (ext0 <= kWeldTolerance || ext1 <= kWeldTolerance || ext2 <= kWeldTolerance)
                continue;
            double aligned = 0.0;
            for (const Vec3& normal : normals) {
                double best = 0.0;
                for (int k = 0; k < 3; ++k)
                    best = std::max(best, std::abs(glm::dot(normal,
                                                           axes[static_cast<std::size_t>(k)])));
                if (best >= 1.0 - kBoardBoxTolerance) aligned += 1.0;
            }
            const double volume = ext0 * ext1 * ext2;
            if (!found || aligned > bestAligned + 1e-6 ||
                (std::abs(aligned - bestAligned) <= 1e-6 && volume < bestVolume - 1e-9)) {
                found = true;
                bestAligned = aligned;
                bestVolume = volume;
                bestAxes = axes;
            }
        }
    }
    if (!found) return BoardShape{};

    double minProjection[3];
    double maxProjection[3];
    for (int k = 0; k < 3; ++k) {
        minProjection[k] = std::numeric_limits<double>::infinity();
        maxProjection[k] = -std::numeric_limits<double>::infinity();
        for (const Vec3& point : points) {
            const double value = glm::dot(point, bestAxes[static_cast<std::size_t>(k)]);
            minProjection[k] = std::min(minProjection[k], value);
            maxProjection[k] = std::max(maxProjection[k], value);
        }
    }
    Vec3 centre(0.0);
    for (int k = 0; k < 3; ++k) {
        const double middle = 0.5 * (minProjection[k] + maxProjection[k]);
        centre += bestAxes[static_cast<std::size_t>(k)] * middle;
    }

    std::array<int, 3> order{0, 1, 2};
    std::sort(order.begin(), order.end(), [&](int left, int right) {
        return maxProjection[left] - minProjection[left] >
               maxProjection[right] - minProjection[right];
    });
    for (int i = 0; i < 3; ++i) {
        const int source = order[static_cast<std::size_t>(i)];
        shape.axis[static_cast<std::size_t>(i)] = canonicalAxis(bestAxes[static_cast<std::size_t>(source)]);
        shape.half[static_cast<std::size_t>(i)] =
            0.5 * (maxProjection[source] - minProjection[source]);
    }
    shape.center = centre;
    shape.valid = true;
    if (group.jointPitch > kGeometryEpsilon) shape.halfPitch = group.jointPitch * 0.5;
    return shape;
}

BoardShape boardShapeForGroup(const Document& document, int groupId)
{
    for (const Group& group : document.groups()) {
        if (group.id == groupId) return boardShapeForMesh(document.mesh(), group, groupId);
    }
    return BoardShape{};
}

BoardShape boardShapeForSelection(const Document& document, const std::vector<int>& faces)
{
    if (faces.empty()) return BoardShape{};
    const Mesh& mesh = document.mesh();
    const int groupId = document.groupIdForFace(faces.front());
    if (groupId < 0) return BoardShape{};
    const Group* selectedGroup = nullptr;
    for (const Group& group : document.groups()) {
        if (group.id == groupId) {
            selectedGroup = &group;
            break;
        }
    }
    if (!selectedGroup) return BoardShape{};
    if (selectedGroup->faceIds.size() != faces.size()) return BoardShape{};
    std::set<int> selectedIds;
    for (int face : faces) {
        if (face < 0 || face >= mesh.faceCount()) return BoardShape{};
        if (document.groupIdForFace(face) != groupId) return BoardShape{};
        selectedIds.insert(mesh.faceId(face));
    }
    if (selectedIds.size() != selectedGroup->faceIds.size()) return BoardShape{};
    for (int id : selectedGroup->faceIds) {
        if (selectedIds.find(id) == selectedIds.end()) return BoardShape{};
    }
    return boardShapeForMesh(mesh, *selectedGroup, groupId);
}

BoardSnapCandidate findBoardSnap(const Document& document, const BoardShape& moving,
                                 const Vec3& rawTarget, const Vec3& rawDelta, const Camera& camera,
                                 const glm::dvec2& screen)
{
    BoardSnapCandidate best;
    if (!moving.valid) return best;
    constexpr double kMaxPixels = 24.0;
    double bestDistance = std::numeric_limits<double>::infinity();
    int bestPriority = -1;

    const auto signOf = [](double value) { return value >= 0.0 ? 1 : -1; };
    const auto consider = [&](int targetGroup, BoardSnapKind kind, const Vec3& anchor,
                              const Vec3& translation, int priority) {
        glm::dvec2 projected;
        if (!camera.project(anchor, projected)) return;
        const double distance = glm::distance(projected, screen);
        if (distance > kMaxPixels) return;
        if (distance > bestDistance + 1e-6) return;
        if (std::abs(distance - bestDistance) <= 1e-6 && priority <= bestPriority) return;
        bestDistance = distance;
        bestPriority = priority;
        best.valid = true;
        best.kind = kind;
        best.targetGroup = targetGroup;
        best.anchor = anchor;
        best.translation = translation;
        best.offset = glm::length(translation);
        best.preview = moving.previewAt(translation);
    };

    const std::vector<BoardShape> movingVariants = boardAxisVariants(moving);
    for (const Group& group : document.groups()) {
        if (group.id == moving.groupId) continue;
        const BoardShape target = boardShapeForMesh(document.mesh(), group, group.id);
        if (!target.valid) continue;

        // Corner seating: a board turned upright around the shared width axis
        // lands at the target's end with each end face flush against the other
        // board's outer broad face. That is the pose a box-joint or dovetail
        // corner needs before the cut ends can interlock; the ordinary
        // translation snaps do not apply when the length and thickness axes have
        // swapped over. Equal long axes can be read in either order, so try
        // every axis ordering those ties allow.
        bool cornerMatched = false;
        for (const BoardShape& targetAxis : boardAxisVariants(target)) {
            for (const BoardShape& movingAxis : movingVariants) {
                const bool sharedWidth =
                    std::abs(glm::dot(movingAxis.axis[1], targetAxis.axis[1])) > 0.999;
                const bool swappedLengths =
                    std::abs(glm::dot(movingAxis.axis[0], targetAxis.axis[2])) > 0.999 &&
                    std::abs(glm::dot(movingAxis.axis[2], targetAxis.axis[0])) > 0.999;
                if (!sharedWidth || !swappedLengths) continue;
                cornerMatched = true;
                // Both ends and both sides of the target are offered; the
                // cursor's nearest corner edge picks the corner, independent of
                // whether the raw drag target landed on a face or on the drag
                // plane. The anchor follows the cursor along that edge so a
                // tall upright board snaps anywhere down the corner.
                for (const int cornerEndSign : {-1, 1}) {
                    for (const int cornerSideSign : {-1, 1}) {
                        Vec3 newCenter = target.center;
                        newCenter += targetAxis.axis[0] *
                                     (static_cast<double>(cornerEndSign) *
                                      (targetAxis.half[0] - movingAxis.half[2]));
                        newCenter += targetAxis.axis[2] *
                                     (static_cast<double>(cornerSideSign) *
                                      (targetAxis.half[2] - movingAxis.half[0]));
                        const Vec3 corner =
                            target.center +
                            targetAxis.axis[0] *
                                (static_cast<double>(cornerEndSign) * targetAxis.half[0]) +
                            targetAxis.axis[2] *
                                (static_cast<double>(cornerSideSign) * targetAxis.half[2]);
                        const Vec3 edgeStart =
                            corner - targetAxis.axis[1] * targetAxis.half[1];
                        const Vec3 edgeEnd =
                            corner + targetAxis.axis[1] * targetAxis.half[1];
                        const Vec3 anchor =
                            nearestPointOnEdge(camera, edgeStart, edgeEnd, screen);
                        consider(group.id, BoardSnapKind::Corner, anchor,
                                 newCenter - moving.center, 6);
                    }
                }
            }
        }
        if (cornerMatched) continue;

        const double align0 = glm::dot(moving.axis[0], target.axis[0]) >= 0.0 ? 1.0 : -1.0;
        const double align1 = glm::dot(moving.axis[1], target.axis[1]) >= 0.0 ? 1.0 : -1.0;
        const double align2 = glm::dot(moving.axis[2], target.axis[2]) >= 0.0 ? 1.0 : -1.0;

        const int targetEndSign = signOf(glm::dot(rawTarget - target.center, target.axis[0]));
        const int movingEndSign = -targetEndSign * signOf(align0);
        const Vec3 targetEnd = target.faceCenter(0, targetEndSign);
        const Vec3 endTranslation = targetEnd - moving.faceCenter(0, movingEndSign);
        consider(group.id, BoardSnapKind::EndToEnd, targetEnd, endTranslation, 4);

        const int targetFaceSign = signOf(glm::dot(rawTarget - target.center, target.axis[2]));
        const int movingFaceSign = -targetFaceSign * signOf(align2);
        const Vec3 targetFace = target.faceCenter(2, targetFaceSign);
        const Vec3 faceTranslation = targetFace - moving.faceCenter(2, movingFaceSign);
        consider(group.id, BoardSnapKind::FaceToFace, targetFace, faceTranslation, 3);

        const int targetSideSign = signOf(glm::dot(rawTarget - target.center, target.axis[1]));
        const int movingSideSign = -targetSideSign * signOf(align1);
        const Vec3 targetSide = target.faceCenter(1, targetSideSign);
        Vec3 sideCenter = targetSide - moving.axis[1] * (moving.half[1] * movingSideSign);
        const double bottomDiff =
            (glm::dot(target.center, target.axis[2]) - target.extentAlong(target.axis[2])) -
            (glm::dot(sideCenter, target.axis[2]) - moving.extentAlong(target.axis[2]));
        sideCenter += target.axis[2] * bottomDiff;
        consider(group.id, BoardSnapKind::FlushSide, targetSide, sideCenter - moving.center, 2);

        if (std::abs(glm::dot(moving.axis[1], target.axis[1])) > 0.9) {
            Vec3 centered = moving.center + rawDelta;
            centered += target.axis[1] * glm::dot(target.center - centered, target.axis[1]);
            consider(group.id, BoardSnapKind::CenteredWidth, target.center, centered - moving.center,
                     1);
        }

        if (moving.halfPitch > kGeometryEpsilon && target.halfPitch > kGeometryEpsilon &&
            std::abs(moving.halfPitch - target.halfPitch) <= 1e-5 &&
            std::abs(glm::dot(moving.axis[0], target.axis[0])) > 0.999 &&
            std::abs(glm::dot(moving.axis[1], target.axis[1])) > 0.999) {
            Vec3 newCenter = targetEnd - moving.axis[0] * (moving.half[0] * movingEndSign);
            newCenter += target.axis[1] * target.halfPitch;
            consider(group.id, BoardSnapKind::JointSeat, targetEnd, newCenter - moving.center, 5);
        }
    }
    return best;
}

}  // namespace wb
