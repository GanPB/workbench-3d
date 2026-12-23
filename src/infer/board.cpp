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

/// Projection bounds of all vertices of `shape`'s faces along `axis` in the
/// current mesh. Reading the current mesh keeps both helpers translation
/// invariant while a moving board is dragged, when its captured `BoardShape`
/// still holds the pre-drag centre.
bool shapeAxisBounds(const Mesh& mesh, const BoardShape& shape, const Vec3& axis,
                     double* minimum, double* maximum)
{
    double low = std::numeric_limits<double>::infinity();
    double high = -std::numeric_limits<double>::infinity();
    bool any = false;
    for (int faceId : shape.faceIds) {
        const int face = mesh.faceIndexById(faceId);
        if (face < 0 || face >= mesh.faceCount()) continue;
        for (int vertex : mesh.faceLoop(face)) {
            if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
            const double value =
                glm::dot(mesh.vertices()[static_cast<std::size_t>(vertex)].position, axis);
            low = std::min(low, value);
            high = std::max(high, value);
            any = true;
        }
    }
    if (!any) return false;
    if (minimum) *minimum = low;
    if (maximum) *maximum = high;
    return true;
}

/// How many faces lie coplanar on the most detailed end of `shape` facing
/// `axisIndex`. A plain box end has one face; an end that takes a joint cut is
/// split into several coplanar fragments, which tells a short board which pair
/// of faces is its real end grain. Other cuts (a dado on a broad side) can also
/// split a face, so this is only a tie-breaker after cross-section fit.
int cutEndScore(const Mesh& mesh, const BoardShape& shape, int axisIndex)
{
    const Vec3 axis = shape.axis[static_cast<std::size_t>(axisIndex)];
    double minimum = 0.0;
    double maximum = 0.0;
    if (!shapeAxisBounds(mesh, shape, axis, &minimum, &maximum)) return 0;
    const double extent = maximum - minimum;
    if (extent <= kGeometryEpsilon) return 0;
    const double tolerance = std::max(1e-6, extent * 1e-4);
    int best = 0;
    for (int sign : {-1, 1}) {
        const double endPlane = sign > 0 ? maximum : minimum;
        int count = 0;
        for (int faceId : shape.faceIds) {
            const int face = mesh.faceIndexById(faceId);
            if (face < 0 || face >= mesh.faceCount()) continue;
            Vec3 normal = mesh.faceNormal(face);
            if (glm::length(normal) <= kGeometryEpsilon) continue;
            normal = glm::normalize(normal);
            if (glm::dot(normal, axis) * static_cast<double>(sign) < 0.999) continue;
            bool onPlane = true;
            int corners = 0;
            for (int vertex : mesh.faceLoop(face)) {
                if (vertex < 0 || vertex >= mesh.vertexCount()) {
                    onPlane = false;
                    break;
                }
                if (std::abs(glm::dot(mesh.vertices()[static_cast<std::size_t>(vertex)].position,
                                      axis) -
                             endPlane) > tolerance) {
                    onPlane = false;
                    break;
                }
                ++corners;
            }
            if (onPlane && corners >= 3) ++count;
        }
        best = std::max(best, count);
    }
    return best;
}

/// Depth of a joint cut recessed into the end of `shape` on `axisIndex`
/// facing `sign`, or zero when that end is plain. A socket floor is a face of
/// the board parallel to the end plane, facing the same way as the end face and
/// strictly inside the board; the nearest such floor gives the depth the two
/// board boxes have to overlap for complementary cut ends to interlock.
double endCutDepth(const Mesh& mesh, const BoardShape& shape, int axisIndex, int sign)
{
    if (!shape.valid) return 0.0;
    const Vec3 axis = shape.axis[static_cast<std::size_t>(axisIndex)];
    double minimum = 0.0;
    double maximum = 0.0;
    if (!shapeAxisBounds(mesh, shape, axis, &minimum, &maximum)) return 0.0;
    const double extent = maximum - minimum;
    if (extent <= kGeometryEpsilon) return 0.0;
    const double endPlane = sign > 0 ? maximum : minimum;
    const double tolerance = std::max(1e-6, extent * 1e-4);
    double best = std::numeric_limits<double>::infinity();
    for (int faceId : shape.faceIds) {
        const int face = mesh.faceIndexById(faceId);
        if (face < 0 || face >= mesh.faceCount()) continue;
        Vec3 normal = mesh.faceNormal(face);
        if (glm::length(normal) <= kGeometryEpsilon) continue;
        normal = glm::normalize(normal);
        if (glm::dot(normal, axis) * static_cast<double>(sign) < 0.999) continue;
        const std::vector<int> loop = mesh.faceLoop(face);
        if (loop.empty()) continue;
        const int first = loop.front();
        if (first < 0 || first >= mesh.vertexCount()) continue;
        const double plane =
            glm::dot(mesh.vertices()[static_cast<std::size_t>(first)].position, axis);
        const double depth = static_cast<double>(sign) * (endPlane - plane);
        if (depth > tolerance && depth < extent - tolerance)
            best = std::min(best, depth);
    }
    return std::isfinite(best) ? best : 0.0;
}

/// The board seen with its two non-thickness axes read either way. A board
/// whose width is longer than its length (a short cut-off piece) still has a
/// cross-section end face that can meet another board's end; sorting by extent
/// puts the longer side first, so both orderings must be offered to a corner
/// match or a matching pair of ends. The penalty ranks the natural sorted
/// ordering ahead of the swapped one when both fit equally well.
struct BoardAxisVariant {
    BoardShape shape;
    int penalty = 0;
    int cutEnds = 0;
};

std::vector<BoardAxisVariant> boardAxisVariants(const Mesh& mesh, const BoardShape& shape)
{
    std::vector<BoardAxisVariant> variants;
    const auto add = [&variants](BoardShape variant, int penalty) {
        for (const BoardAxisVariant& existing : variants) {
            bool sameAxes = true;
            for (int i = 0; i < 3; ++i) {
                if (glm::length(existing.shape.axis[static_cast<std::size_t>(i)] -
                                variant.axis[static_cast<std::size_t>(i)]) > 1e-6) {
                    sameAxes = false;
                    break;
                }
            }
            if (sameAxes) return;
        }
        variants.push_back({std::move(variant), penalty, 0});
    };

    // Equal extents have no intrinsic axis order, so every ordering that keeps
    // them is a valid reading of the same board (for example a square
    // cross-section's width and thickness, or a square face's length and
    // width).
    static constexpr std::array<std::array<int, 3>, 6> permutations = {{
        {0, 1, 2}, {0, 2, 1}, {1, 0, 2}, {1, 2, 0}, {2, 0, 1}, {2, 1, 0}}};
    for (const std::array<int, 3>& permutation : permutations) {
        bool sameExtents = true;
        for (int i = 0; i < 3; ++i) {
            const int source = permutation[static_cast<std::size_t>(i)];
            if (std::abs(shape.half[static_cast<std::size_t>(source)] - shape.half[i]) >
                1e-6) {
                sameExtents = false;
                break;
            }
        }
        if (!sameExtents) continue;
        BoardShape variant = shape;
        for (int i = 0; i < 3; ++i) {
            const int source = permutation[static_cast<std::size_t>(i)];
            variant.axis[static_cast<std::size_t>(i)] =
                shape.axis[static_cast<std::size_t>(source)];
            variant.half[static_cast<std::size_t>(i)] =
                shape.half[static_cast<std::size_t>(source)];
        }
        add(std::move(variant), 0);
    }

    // A short piece whose width outruns its length sorts its width first, so
    // also read the two long axes the other way round when the extents differ.
    BoardShape swapped = shape;
    std::swap(swapped.axis[0], swapped.axis[1]);
    std::swap(swapped.half[0], swapped.half[1]);
    add(std::move(swapped), 1);
    for (BoardAxisVariant& variant : variants)
        variant.cutEnds = cutEndScore(mesh, variant.shape, 0);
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

struct FaceComponent {
    std::vector<int> faces;
    bool closed = false;
};

/// Connected face sets of the mesh, joined across shared edges. A component
/// is closed when every edge of its faces has a twin in the same component.
std::vector<FaceComponent> faceComponents(const Mesh& mesh)
{
    const int faceCount = mesh.faceCount();
    std::vector<std::vector<int>> adjacency(static_cast<std::size_t>(faceCount));
    for (const HalfEdge& edge : mesh.halfEdges()) {
        if (edge.face < 0 || edge.face >= faceCount || edge.twin < 0) continue;
        const int other = mesh.halfEdges()[static_cast<std::size_t>(edge.twin)].face;
        if (other < 0 || other >= faceCount || other == edge.face) continue;
        adjacency[static_cast<std::size_t>(edge.face)].push_back(other);
        adjacency[static_cast<std::size_t>(other)].push_back(edge.face);
    }

    std::vector<char> visited(static_cast<std::size_t>(faceCount), 0);
    std::vector<int> componentOf(static_cast<std::size_t>(faceCount), -1);
    std::vector<FaceComponent> components;
    for (int start = 0; start < faceCount; ++start) {
        if (visited[static_cast<std::size_t>(start)]) continue;
        const int index = static_cast<int>(components.size());
        FaceComponent component;
        std::vector<int> stack{start};
        visited[static_cast<std::size_t>(start)] = 1;
        while (!stack.empty()) {
            const int current = stack.back();
            stack.pop_back();
            component.faces.push_back(current);
            componentOf[static_cast<std::size_t>(current)] = index;
            for (int next : adjacency[static_cast<std::size_t>(current)]) {
                if (visited[static_cast<std::size_t>(next)]) continue;
                visited[static_cast<std::size_t>(next)] = 1;
                stack.push_back(next);
            }
        }
        components.push_back(std::move(component));
    }

    for (FaceComponent& component : components)
        component.closed = component.faces.size() >= 4;
    for (const HalfEdge& edge : mesh.halfEdges()) {
        if (edge.face < 0 || edge.face >= faceCount) continue;
        const int index = componentOf[static_cast<std::size_t>(edge.face)];
        if (index < 0) continue;
        FaceComponent& component = components[static_cast<std::size_t>(index)];
        if (edge.twin < 0) {
            component.closed = false;
            continue;
        }
        const int other = mesh.halfEdges()[static_cast<std::size_t>(edge.twin)].face;
        if (other < 0 || componentOf[static_cast<std::size_t>(other)] != index)
            component.closed = false;
    }
    return components;
}

}  // namespace

std::vector<int> closedSolidFacesAt(const Mesh& mesh, int face)
{
    if (face < 0 || face >= mesh.faceCount()) return {};
    for (FaceComponent& component : faceComponents(mesh)) {
        if (std::find(component.faces.begin(), component.faces.end(), face) ==
            component.faces.end())
            continue;
        return component.closed ? component.faces : std::vector<int>{};
    }
    return {};
}

bool facesFormClosedSolid(const Mesh& mesh, const std::vector<int>& faces)
{
    if (faces.empty()) return false;
    std::vector<int> unique;
    for (int face : faces) {
        if (face < 0 || face >= mesh.faceCount()) return false;
        if (std::find(unique.begin(), unique.end(), face) != unique.end()) return false;
        unique.push_back(face);
    }
    for (FaceComponent& component : faceComponents(mesh)) {
        if (std::find(component.faces.begin(), component.faces.end(), unique.front()) ==
            component.faces.end())
            continue;
        if (!component.closed || component.faces.size() != unique.size()) return false;
        for (int face : unique) {
            if (std::find(component.faces.begin(), component.faces.end(), face) ==
                component.faces.end())
                return false;
        }
        return true;
    }
    return false;
}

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
        case BoardSnapKind::JointSeat: return "Joint seat";
        case BoardSnapKind::Corner: return "Corner joint";
        case BoardSnapKind::None: break;
    }
    return "";
}

namespace {

/// Builds a board shape from current face indices. `requireBox` is the old
/// strict test for untagged groups (exactly six faces and eight corners).
/// `requireBoardLike` is for ungrouped solids: the faces must be aligned to an
/// orthogonal box frame. A cube counts, because two equal boxes are stacked and
/// moved whole like any other closed box.
BoardShape boardShapeFromFaces(const Mesh& mesh, const std::vector<int>& faces, int groupId,
                               double jointPitch, bool requireBox, bool requireBoardLike)
{
    BoardShape shape;
    if (faces.empty()) return shape;
    shape.groupId = groupId;

    std::set<int> vertices;
    for (int face : faces) {
        if (face < 0 || face >= mesh.faceCount()) continue;
        shape.faceIds.push_back(mesh.faceId(face));
        for (int vertex : mesh.faceLoop(face))
            if (vertex >= 0 && vertex < mesh.vertexCount()) vertices.insert(vertex);
    }
    if (faces.size() < 4 || vertices.size() < 4) return BoardShape{};

    // Geometric recognition is strict: an ordinary grouped object only counts
    // as a board when it is exactly a closed six-face box. Add Board tags its
    // group so a subsequent joint or router cut keeps it recognised.
    if (requireBox && (faces.size() != 6 || vertices.size() != 8)) return BoardShape{};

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
    if (requireBoardLike && bestAligned < 6.0 - 1e-6) return BoardShape{};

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

    // Sort longest to shortest. Equal extents (a cube, or a square face) have
    // no natural order; break the tie toward X, then Y, then Z so the base
    // axes are the same every time: a cube's Z reads as its thickness (face to
    // face stacking), its X as the length (end to end).
    const auto canonicalRank = [](Vec3 axis) {
        const Vec3 canonical = canonicalAxis(axis);
        if (std::abs(canonical.x) > 0.5) return 0;
        if (std::abs(canonical.y) > 0.5) return 1;
        return 2;
    };
    std::array<int, 3> order{0, 1, 2};
    std::sort(order.begin(), order.end(), [&](int left, int right) {
        const double leftExtent = maxProjection[left] - minProjection[left];
        const double rightExtent = maxProjection[right] - minProjection[right];
        if (std::abs(leftExtent - rightExtent) > 1e-9) return leftExtent > rightExtent;
        return canonicalRank(bestAxes[static_cast<std::size_t>(left)]) <
               canonicalRank(bestAxes[static_cast<std::size_t>(right)]);
    });
    for (int i = 0; i < 3; ++i) {
        const int source = order[static_cast<std::size_t>(i)];
        shape.axis[static_cast<std::size_t>(i)] =
            canonicalAxis(bestAxes[static_cast<std::size_t>(source)]);
        shape.half[static_cast<std::size_t>(i)] =
            0.5 * (maxProjection[source] - minProjection[source]);
    }
    shape.center = centre;
    shape.valid = true;
    if (jointPitch > kGeometryEpsilon) shape.halfPitch = jointPitch * 0.5;
    return shape;
}

}  // namespace

BoardShape boardShapeForMesh(const Mesh& mesh, const Group& group, int groupId)
{
    if (group.faceIds.empty()) return BoardShape{};
    std::vector<int> faces;
    for (int faceId : group.faceIds) {
        const int face = mesh.faceIndexById(faceId);
        if (face >= 0 && face < mesh.faceCount()) faces.push_back(face);
    }
    return boardShapeFromFaces(mesh, faces, groupId, group.jointPitch, !group.isBoard, false);
}

BoardShape boardShapeForGroup(const Document& document, int groupId)
{
    for (const Group& group : document.groups()) {
        if (group.id == groupId) return boardShapeForMesh(document.mesh(), group, groupId);
    }
    return BoardShape{};
}

BoardShape boardShapeForClosedSolid(const Document& document, const std::vector<int>& faces)
{
    if (faces.empty()) return BoardShape{};
    const Mesh& mesh = document.mesh();
    std::set<int> unique;
    for (int face : faces) {
        if (face < 0 || face >= mesh.faceCount()) return BoardShape{};
        if (document.groupIdForFace(face) >= 0 || document.componentIdForFace(face) >= 0)
            return BoardShape{};
        if (!unique.insert(face).second) return BoardShape{};
    }
    return boardShapeFromFaces(mesh, faces, -1, 0.0, false, true);
}

BoardShape boardShapeForSelection(const Document& document, const std::vector<int>& faces)
{
    if (faces.empty()) return BoardShape{};
    const Mesh& mesh = document.mesh();
    const int groupId = document.groupIdForFace(faces.front());
    if (groupId < 0) {
        if (!facesFormClosedSolid(mesh, faces)) return BoardShape{};
        return boardShapeForClosedSolid(document, faces);
    }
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
    constexpr double kCursorPixels = 24.0;
    constexpr double kBoardPixels = 32.0;
    // A face-directed snap fires near the face centre, not anywhere over the
    // whole face: a board passing over a large face otherwise jumps into place
    // from far away.
    constexpr double kFaceCenterPixels = 40.0;
    constexpr double kParallel = 0.999;
    BoardSnapCandidate bestBoard;
    double bestBoardDistance = std::numeric_limits<double>::infinity();
    int bestBoardPriority = -1;
    double bestCursorDistance = std::numeric_limits<double>::infinity();
    int bestCursorPriority = -1;

    struct TargetBoard {
        BoardShape shape;
        int groupId = -1;
    };
    std::vector<TargetBoard> targets;
    for (const Group& group : document.groups()) {
        if (group.id == moving.groupId) continue;
        BoardShape shape = boardShapeForMesh(document.mesh(), group, group.id);
        if (shape.valid) targets.push_back({std::move(shape), group.id});
    }
    // Ungrouped closed solids are targets too: a drawn or cut board does not
    // have to be grouped to offer a snap to the other piece.
    std::set<int> movingFaceIds;
    for (int faceId : moving.faceIds) movingFaceIds.insert(faceId);
    for (const FaceComponent& component : faceComponents(document.mesh())) {
        if (!component.closed) continue;
        bool isMoving = false;
        bool isGrouped = false;
        for (int face : component.faces) {
            if (movingFaceIds.find(document.mesh().faceId(face)) != movingFaceIds.end()) {
                isMoving = true;
                break;
            }
            if (document.groupIdForFace(face) >= 0 ||
                document.componentIdForFace(face) >= 0) {
                isGrouped = true;
            }
        }
        if (isMoving || isGrouped) continue;
        BoardShape shape =
            boardShapeFromFaces(document.mesh(), component.faces, -1, 0.0, false, true);
        if (shape.valid) targets.push_back({std::move(shape), -1});
    }

    const auto signOf = [](double value) { return value >= 0.0 ? 1 : -1; };

    // True when the cursor is over the inside of the target's board face on
    // `axisIndex` facing `sign`. That face is a rectangle spanning the other
    // two half extents. When the cursor is over it, `cursorPoint` receives the
    // ray's landing point on the face. The snap only fires when that point is
    // within kFaceCenterPixels of the face centre on screen, so it stays a
    // deliberate target rather than grabbing every pass over the face. Edges
    // and corners of the face are left out on purpose: aiming at a corner keeps
    // the precise endpoint and edge snaps.
    const auto cursorOnFace = [&](const BoardShape& board, int axisIndex, int sign,
                                  Vec3* cursorPoint) {
        const std::size_t index = static_cast<std::size_t>(axisIndex);
        const Vec3 center = board.faceCenter(axisIndex, sign);
        const Vec3 normal = board.axis[index];
        const double extent = std::max({board.half[0], board.half[1], board.half[2]});
        const double tolerance = std::max(1e-6, extent * 1e-3);
        // The point inference found under the cursor must lie on this face (a
        // snap to a nearby edge still counts), so a face in front or another
        // object does not trigger a snap through it.
        const Vec3 offset = rawTarget - center;
        if (std::abs(glm::dot(offset, normal)) > tolerance) return false;
        const std::size_t u = (index + 1) % 3;
        const std::size_t v = (index + 2) % 3;
        if (std::abs(glm::dot(offset, board.axis[u])) > board.half[u] + tolerance ||
            std::abs(glm::dot(offset, board.axis[v])) > board.half[v] + tolerance)
            return false;
        // The cursor ray itself must land strictly inside the face, clear of
        // its boundary edges.
        const Ray ray = camera.rayThrough(screen);
        const double denom = glm::dot(ray.dir, normal);
        if (std::abs(denom) < 1e-12) return false;
        const double t = glm::dot(center - ray.origin, normal) / denom;
        if (!(t > 0.0)) return false;
        const Vec3 hit = ray.origin + ray.dir * t;
        const Vec3 inside = hit - center;
        const double margin = tolerance;
        if (std::abs(glm::dot(inside, board.axis[u])) >= board.half[u] - margin ||
            std::abs(glm::dot(inside, board.axis[v])) >= board.half[v] - margin)
            return false;
        glm::dvec2 projectedCenter;
        glm::dvec2 projectedHit;
        if (!camera.project(center, projectedCenter) || !camera.project(hit, projectedHit))
            return false;
        if (glm::distance(projectedCenter, projectedHit) > kFaceCenterPixels) return false;
        if (cursorPoint) *cursorPoint = hit;
        return true;
    };

    const auto consider = [&](int targetGroup, BoardSnapKind kind, const Vec3& anchor,
                              const Vec3& translation, const Vec3& movingPoint, int priority,
                              bool boardProximity, const Vec3* cursorPoint = nullptr) {
        glm::dvec2 projectedAnchor;
        if (!camera.project(cursorPoint ? *cursorPoint : anchor, projectedAnchor)) return;
        const auto fill = [&](BoardSnapCandidate& candidate) {
            candidate.valid = true;
            candidate.kind = kind;
            candidate.targetGroup = targetGroup;
            candidate.anchor = anchor;
            candidate.translation = translation;
            candidate.offset = glm::length(translation);
            candidate.preview = moving.previewAt(translation);
        };

        const double cursorDistance = glm::distance(projectedAnchor, screen);
        if (cursorDistance <= kCursorPixels &&
            (cursorDistance < bestCursorDistance - 1e-6 ||
             (std::abs(cursorDistance - bestCursorDistance) <= 1e-6 &&
              priority > bestCursorPriority))) {
            bestCursorDistance = cursorDistance;
            bestCursorPriority = priority;
            fill(best);
        }

        if (boardProximity) {
            const Vec3 rawPoint = movingPoint + rawDelta;
            const Vec3 snappedPoint = movingPoint + translation;
            glm::dvec2 rawProjected;
            glm::dvec2 snappedProjected;
            if (camera.project(rawPoint, rawProjected) &&
                camera.project(snappedPoint, snappedProjected)) {
                const double boardDistance = glm::distance(rawProjected, snappedProjected);
                if (boardDistance <= kBoardPixels &&
                    (boardDistance < bestBoardDistance - 1e-6 ||
                     (std::abs(boardDistance - bestBoardDistance) <= 1e-6 &&
                      priority > bestBoardPriority))) {
                    bestBoardDistance = boardDistance;
                    bestBoardPriority = priority;
                    fill(bestBoard);
                }
            }
        }
    };

    const std::vector<BoardAxisVariant> movingVariants =
        boardAxisVariants(document.mesh(), moving);
    for (const TargetBoard& targetBoard : targets) {
        const BoardShape& target = targetBoard.shape;
        const int targetGroup = targetBoard.groupId;
        const std::vector<BoardAxisVariant> targetVariants =
            boardAxisVariants(document.mesh(), target);

        // Corner seating: a board turned upright around the shared width axis
        // lands at the target's end with each end face flush against the other
        // board's outer broad face. That is the pose a box-joint or dovetail
        // corner needs before the cut ends can interlock; the ordinary
        // translation snaps do not apply when the length and thickness axes have
        // swapped over. Either long axis may be read as the board's length.
        bool cornerMatched = false;
        for (const BoardAxisVariant& targetVariant : targetVariants) {
            for (const BoardAxisVariant& movingVariant : movingVariants) {
                const BoardShape& targetAxis = targetVariant.shape;
                const BoardShape& movingAxis = movingVariant.shape;
                const bool sharedWidth =
                    std::abs(glm::dot(movingAxis.axis[1], targetAxis.axis[1])) > kParallel;
                const bool swappedLengths =
                    std::abs(glm::dot(movingAxis.axis[0], targetAxis.axis[2])) > kParallel &&
                    std::abs(glm::dot(movingAxis.axis[2], targetAxis.axis[0])) > kParallel;
                if (!sharedWidth || !swappedLengths) continue;
                // A cube has no distinct length and thickness, so turning it
                // upright is the same box pose as leaving it flat. Corner
                // seating would then fire at every corner like an ordinary
                // snap and hijack exact corner moves.
                constexpr double kCubeTolerance = 1e-6;
                if (std::abs(movingAxis.half[0] - movingAxis.half[2]) <= kCubeTolerance ||
                    std::abs(targetAxis.half[0] - targetAxis.half[2]) <= kCubeTolerance)
                    continue;
                cornerMatched = true;
                // Both ends and both sides of the target are offered; the
                // cursor's nearest corner edge picks the corner when the board
                // is not already close, and a board dragged near its fitted pose
                // wins on its own position. The anchor follows the cursor along
                // that edge so a tall upright board snaps anywhere down the
                // corner.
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
                        consider(targetGroup, BoardSnapKind::Corner, anchor,
                                 newCenter - moving.center, moving.center, 6, true);
                    }
                }
            }
        }
        if (cornerMatched) continue;

        // Pick the best pair of end axes. Normally that is the sorted length
        // axis of both boards, but a short piece whose width outruns its length
        // sorts its width first, and after a quarter turn its real end axis can
        // pair with the target's other long axis. Cross-sections are compared
        // with the remaining axes in either order, so the matching ends of two
        // cut boards are found even when their bounding boxes sort differently.
        const auto crossSectionMismatch = [&](const BoardShape& m, const BoardShape& t) {
            const auto mismatch = [&](int m1, int m2, int t1, int t2) {
                if (std::abs(glm::dot(m.axis[static_cast<std::size_t>(m1)],
                                      t.axis[static_cast<std::size_t>(t1)])) <= kParallel ||
                    std::abs(glm::dot(m.axis[static_cast<std::size_t>(m2)],
                                      t.axis[static_cast<std::size_t>(t2)])) <= kParallel)
                    return std::numeric_limits<double>::infinity();
                return std::abs(m.half[static_cast<std::size_t>(m1)] -
                                t.half[static_cast<std::size_t>(t1)]) +
                       std::abs(m.half[static_cast<std::size_t>(m2)] -
                                t.half[static_cast<std::size_t>(t2)]);
            };
            return std::min(mismatch(1, 2, 1, 2), mismatch(1, 2, 2, 1));
        };
        const BoardAxisVariant* bestMovingVariant = nullptr;
        const BoardAxisVariant* bestTargetVariant = nullptr;
        bool bestFiniteMismatch = false;
        double bestMismatch = std::numeric_limits<double>::infinity();
        int bestCutEnds = -1;
        int bestVariantPenalty = std::numeric_limits<int>::max();
        // Only pairs whose chosen end axes run parallel can meet. Among those,
        // a matching cross-section wins; a cut end breaks a tie between equal
        // boxes; the natural sorted ordering is the last tie-breaker.
        const auto betterPair = [&](bool finiteMismatch, double mismatch, int cutEnds,
                                    int penalty) {
            if (!bestMovingVariant) return true;
            if (finiteMismatch != bestFiniteMismatch) return finiteMismatch;
            if (finiteMismatch) {
                if (mismatch < bestMismatch - 1e-6) return true;
                if (mismatch > bestMismatch + 1e-6) return false;
            }
            if (cutEnds != bestCutEnds) return cutEnds > bestCutEnds;
            return penalty < bestVariantPenalty;
        };
        for (const BoardAxisVariant& targetVariant : targetVariants) {
            for (const BoardAxisVariant& movingVariant : movingVariants) {
                const BoardShape& m = movingVariant.shape;
                const BoardShape& t = targetVariant.shape;
                if (std::abs(glm::dot(m.axis[0], t.axis[0])) <= kParallel) continue;
                const double mismatch = crossSectionMismatch(m, t);
                const bool finiteMismatch = std::isfinite(mismatch);
                const int cutEnds = std::min(targetVariant.cutEnds, movingVariant.cutEnds);
                const int penalty = targetVariant.penalty + movingVariant.penalty;
                if (betterPair(finiteMismatch, mismatch, cutEnds, penalty)) {
                    bestMovingVariant = &movingVariant;
                    bestTargetVariant = &targetVariant;
                    bestFiniteMismatch = finiteMismatch;
                    bestMismatch = mismatch;
                    bestCutEnds = cutEnds;
                    bestVariantPenalty = penalty;
                }
            }
        }

        if (bestMovingVariant && bestTargetVariant) {
            const BoardShape& m = bestMovingVariant->shape;
            const BoardShape& t = bestTargetVariant->shape;
            const double align0 = glm::dot(m.axis[0], t.axis[0]) >= 0.0 ? 1.0 : -1.0;
            const int targetEndSign = signOf(glm::dot(rawTarget - t.center, t.axis[0]));
            const int movingEndSign = -targetEndSign * signOf(align0);
            const Vec3 targetEnd = t.faceCenter(0, targetEndSign);
            const Vec3 movingEnd = m.faceCenter(0, movingEndSign);
            // Cut ends seat together by overlapping the board boxes by the
            // socket depth: each board's pins then fill the other's sockets.
            // Plain ends have depth zero and still meet on their end planes.
            const double targetDepth =
                endCutDepth(document.mesh(), t, 0, targetEndSign);
            const double movingDepth =
                endCutDepth(document.mesh(), m, 0, movingEndSign);
            const double overlap =
                (targetDepth > kGeometryEpsilon && movingDepth > kGeometryEpsilon)
                    ? std::min(targetDepth, movingDepth)
                    : 0.0;
            const Vec3 seatedEnd =
                targetEnd + t.axis[0] * (-static_cast<double>(targetEndSign) * overlap);
            Vec3 endCursor;
            const bool endOnFace = cursorOnFace(t, 0, targetEndSign, &endCursor);
            consider(targetGroup, BoardSnapKind::EndToEnd, targetEnd, seatedEnd - movingEnd,
                     movingEnd, 4, true, endOnFace ? &endCursor : nullptr);

            if (moving.halfPitch > kGeometryEpsilon && target.halfPitch > kGeometryEpsilon &&
                std::abs(moving.halfPitch - target.halfPitch) <= 1e-5 &&
                std::abs(glm::dot(m.axis[1], t.axis[1])) > kParallel) {
                Vec3 newCenter = seatedEnd - m.axis[0] * (m.half[0] * movingEndSign);
                newCenter += t.axis[1] * t.halfPitch;
                consider(targetGroup, BoardSnapKind::JointSeat, targetEnd,
                         newCenter - moving.center, movingEnd, 5, true,
                         endOnFace ? &endCursor : nullptr);
            }
        }

        // Face to face: the moving board stacks on a face of the target. Every
        // pair of parallel thickness axes is offered, so equal boxes with no
        // intrinsically thicker axis can stack along any of their faces. The
        // cursor anywhere over the target face counts, not only its centre.
        for (const BoardAxisVariant& targetVariant : targetVariants) {
            const BoardShape& t = targetVariant.shape;
            for (const BoardAxisVariant& movingVariant : movingVariants) {
                const BoardShape& m = movingVariant.shape;
                if (std::abs(glm::dot(m.axis[2], t.axis[2])) <= kParallel) continue;
                const double align2 = glm::dot(m.axis[2], t.axis[2]) >= 0.0 ? 1.0 : -1.0;
                const int targetFaceSign = signOf(glm::dot(rawTarget - t.center, t.axis[2]));
                const int movingFaceSign = -targetFaceSign * signOf(align2);
                const Vec3 targetFace = t.faceCenter(2, targetFaceSign);
                const Vec3 movingFace = m.faceCenter(2, movingFaceSign);
                Vec3 faceCursor;
                const bool faceOnCursor = cursorOnFace(t, 2, targetFaceSign, &faceCursor);
                consider(targetGroup, BoardSnapKind::FaceToFace, targetFace,
                         targetFace - movingFace, movingFace, 3, true,
                         faceOnCursor ? &faceCursor : nullptr);
            }
        }

        for (const BoardAxisVariant& targetVariant : targetVariants) {
            const BoardShape& t = targetVariant.shape;
            for (const BoardAxisVariant& movingVariant : movingVariants) {
                const BoardShape& m = movingVariant.shape;
                if (std::abs(glm::dot(m.axis[1], t.axis[1])) <= kParallel) continue;
                const double align1 = glm::dot(m.axis[1], t.axis[1]) >= 0.0 ? 1.0 : -1.0;
                const int targetSideSign = signOf(glm::dot(rawTarget - t.center, t.axis[1]));
                const int movingSideSign = -targetSideSign * signOf(align1);
                const Vec3 targetSide = t.faceCenter(1, targetSideSign);
                const Vec3 movingSide = m.faceCenter(1, movingSideSign);
                Vec3 sideCenter = targetSide - m.axis[1] * (m.half[1] * movingSideSign);
                const double bottomDiff =
                    (glm::dot(t.center, t.axis[2]) - t.extentAlong(t.axis[2])) -
                    (glm::dot(sideCenter, t.axis[2]) - m.extentAlong(t.axis[2]));
                sideCenter += t.axis[2] * bottomDiff;
                Vec3 sideCursor;
                const bool sideOnCursor = cursorOnFace(t, 1, targetSideSign, &sideCursor);
                consider(targetGroup, BoardSnapKind::FlushSide, targetSide,
                         sideCenter - moving.center, movingSide, 2, true,
                         sideOnCursor ? &sideCursor : nullptr);
            }
        }
    }
    if (best.valid) return best;
    return bestBoard;
}

}  // namespace wb
