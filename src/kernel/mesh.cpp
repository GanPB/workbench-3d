#include "mesh.h"
#include "profile/Profile.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <set>
#include <unordered_set>

namespace wb {
namespace {

double cross2(const glm::dvec2& a, const glm::dvec2& b)
{
    return a.x * b.y - a.y * b.x;
}

double polygonArea2(const std::vector<glm::dvec2>& polygon)
{
    double total = 0.0;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const glm::dvec2& a = polygon[i];
        const glm::dvec2& b = polygon[(i + 1) % polygon.size()];
        total += a.x * b.y - b.x * a.y;
    }
    return 0.5 * total;
}

bool pointOnSegment2(const glm::dvec2& a, const glm::dvec2& b, const glm::dvec2& point,
                     double tolerance)
{
    if (std::abs(cross2(b - a, point - a)) > tolerance) return false;
    return point.x >= std::min(a.x, b.x) - tolerance &&
           point.x <= std::max(a.x, b.x) + tolerance &&
           point.y >= std::min(a.y, b.y) - tolerance &&
           point.y <= std::max(a.y, b.y) + tolerance;
}

/// True when the closed segments share any point. Used to check that a bridge
/// or a ring boundary does not fold through another edge.
bool segmentsTouch2(const glm::dvec2& a, const glm::dvec2& b, const glm::dvec2& c,
                    const glm::dvec2& d)
{
    const double o1 = cross2(b - a, c - a);
    const double o2 = cross2(b - a, d - a);
    const double o3 = cross2(d - c, a - c);
    const double o4 = cross2(d - c, b - c);
    if (((o1 > kOrientationEpsilon && o2 < -kOrientationEpsilon) || (o1 < -kOrientationEpsilon && o2 > kOrientationEpsilon)) &&
        ((o3 > kOrientationEpsilon && o4 < -kOrientationEpsilon) || (o3 < -kOrientationEpsilon && o4 > kOrientationEpsilon)))
        return true;
    return pointOnSegment2(a, b, c, kOrientationEpsilon) || pointOnSegment2(a, b, d, kOrientationEpsilon) ||
           pointOnSegment2(c, d, a, kOrientationEpsilon) || pointOnSegment2(c, d, b, kOrientationEpsilon);
}

/// How far a closed loop is from lying in one plane: the largest distance of any
/// of its corners from the loop's Newell plane. Infinity when the loop has no
/// well-defined plane at all.
double loopOutOfPlane(const std::vector<Vec3>& loop)
{
    Vec3 sum(0.0);
    for (std::size_t i = 0; i < loop.size(); ++i)
        sum += glm::cross(loop[i], loop[(i + 1) % loop.size()]);
    const double length = glm::length(sum);
    if (length <= kGeometryEpsilon) return std::numeric_limits<double>::infinity();
    const Vec3 normal = sum / length;
    const Vec3 origin = loop.front();
    double worst = 0.0;
    for (const Vec3& point : loop)
        worst = std::max(worst, std::abs(glm::dot(point - origin, normal)));
    return worst;
}

/// A loop flatter than this is one face. Above it the loop folds, and the fold
/// has to be an edge: a face bent through it is not the surface that is there.
inline constexpr double kRimPlanarTolerance = 1e-5;

bool pointInPolygon2(const std::vector<glm::dvec2>& polygon, const glm::dvec2& point)
{
    bool inside = false;
    const std::size_t count = polygon.size();
    for (std::size_t i = 0, j = count - 1; i < count; j = i++) {
        const glm::dvec2& a = polygon[i];
        const glm::dvec2& b = polygon[j];
        if ((a.y > point.y) != (b.y > point.y)) {
            const double x = a.x + (point.y - a.y) / (b.y - a.y) * (b.x - a.x);
            if (point.x < x) inside = !inside;
        }
    }
    return inside;
}

/// A polygon whose non-adjacent edges do not touch.
bool simplePolygon2(const std::vector<glm::dvec2>& polygon)
{
    const std::size_t count = polygon.size();
    if (count < 3) return false;
    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t j = i + 1; j < count; ++j) {
            if (j == i + 1 || (i == 0 && j == count - 1)) continue;
            if (segmentsTouch2(polygon[i], polygon[(i + 1) % count], polygon[j],
                               polygon[(j + 1) % count]))
                return false;
        }
    }
    return true;
}

/// Newell's method: stable for non-convex and slightly non-planar loops, and it
/// gives the right-hand-rule normal for a counter-clockwise loop.
Vec3 loopNormal(const std::vector<Vertex>& vertices, const std::vector<int>& loop)
{
    Vec3 normal(0.0);
    const std::size_t count = loop.size();
    for (std::size_t i = 0; i < count; ++i) {
        const Vec3& current = vertices[loop[i]].position;
        const Vec3& next = vertices[loop[(i + 1) % count]].position;
        normal.x += (current.y - next.y) * (current.z + next.z);
        normal.y += (current.z - next.z) * (current.x + next.x);
        normal.z += (current.x - next.x) * (current.y + next.y);
    }
    const double length = glm::length(normal);
    return length > kGeometryEpsilon ? normal / length : Vec3(0.0, 0.0, 1.0);
}

/// What a push would do to the faces that only partly travel with it.
enum class NeighbourEffect {
    None,  ///< they only stretch, so the face can move
    Tilt,  ///< they would be bent into another plane, so new geometry is needed
    Flip   ///< they would turn over, so the push has to be refused
};

NeighbourEffect neighbourEffect(const Mesh& mesh, const std::vector<int>& loop, const Vec3& delta)
{
    std::vector<char> moved(static_cast<std::size_t>(mesh.vertexCount()), 0);
    for (int vertex : loop) moved[static_cast<std::size_t>(vertex)] = 1;

    for (int face = 0; face < mesh.faceCount(); ++face) {
        const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
        if (loops.empty() || loops.front().size() < 3) continue;

        // Every loop of the neighbour counts, not just its outer one. A shape
        // drawn inside another face is carried by that face as a hole, so a
        // push on the shape touches the surrounding face through its inner
        // boundary and nowhere else. Reading only the outer loop took that
        // face for unaffected, which sent the push down the "stretch" path:
        // the hole boundary was dragged out of the plane and the planarity
        // guard refused the whole edit.
        bool anyMoved = false;
        for (const std::vector<int>& cycle : loops)
            for (int vertex : cycle)
                if (moved[static_cast<std::size_t>(vertex)]) anyMoved = true;
        if (!anyMoved) continue;

        // A vertex that stays behind is a point of the face's plane, which is
        // what the coplanarity test measures from. No such vertex means the
        // whole face travels rigidly, and a translation bends nothing.
        Vec3 anchor(0.0);
        bool haveAnchor = false;
        for (const std::vector<int>& cycle : loops) {
            for (int vertex : cycle) {
                if (moved[static_cast<std::size_t>(vertex)]) continue;
                anchor = mesh.vertices()[vertex].position;
                haveAnchor = true;
                break;
            }
            if (haveAnchor) break;
        }
        if (!haveAnchor) continue;

        const Vec3 before = mesh.faceNormal(face);

        for (const std::vector<int>& cycle : loops) {
            const std::size_t count = cycle.size();
            bool loopMoved = false;
            for (int vertex : cycle)
                if (moved[static_cast<std::size_t>(vertex)]) loopMoved = true;
            if (!loopMoved) continue;

            // A travelling vertex that leaves the face's plane bends the face
            // out of that plane, which stretching cannot represent: the push
            // has to stand walls on the face instead.
            for (int vertex : cycle) {
                if (!moved[static_cast<std::size_t>(vertex)]) continue;
                const Vec3 target = mesh.vertices()[vertex].position + delta;
                if (std::abs(glm::dot(target - anchor, before)) > kPlaneTolerance)
                    return NeighbourEffect::Tilt;
            }

            Vec3 normal(0.0);
            for (std::size_t i = 0; i < count; ++i) {
                const int a = cycle[i];
                const int b = cycle[(i + 1) % count];
                const Vec3 current = mesh.vertices()[a].position +
                                     (moved[static_cast<std::size_t>(a)] ? delta : Vec3(0.0));
                const Vec3 next = mesh.vertices()[b].position +
                                  (moved[static_cast<std::size_t>(b)] ? delta : Vec3(0.0));
                normal.x += (current.y - next.y) * (current.z + next.z);
                normal.y += (current.z - next.z) * (current.x + next.x);
                normal.z += (current.x - next.x) * (current.y + next.y);
            }

            // Each loop against itself, because a hole winds the other way and
            // its own normal is the only fair comparison.
            const Vec3 loopBefore = loopNormal(mesh.vertices(), cycle);
            const double scale = glm::length(normal) * glm::length(loopBefore);
            if (scale <= kGeometryEpsilon) return NeighbourEffect::Flip;  // collapsed

            const double alignment = glm::dot(normal, loopBefore) / scale;
            if (alignment <= 0.0) return NeighbourEffect::Flip;
            if (alignment < 1.0 - kGeometryEpsilon) return NeighbourEffect::Tilt;
        }
    }
    return NeighbourEffect::None;
}

}  // namespace

std::size_t Mesh::memoryFootprint() const
{
    std::size_t bytes = vertices_.capacity() * sizeof(Vertex) +
                        halfEdges_.capacity() * sizeof(HalfEdge) +
                        faces_.capacity() * sizeof(Face);
    for (const Face& face : faces_) bytes += face.holes.capacity() * sizeof(int);

    // Map nodes carry the key, the value and the bucket links; the exact layout
    // is the standard library's, so this is an estimate that only has to be
    // close enough to bound the history.
    bytes += edgeSlots_.size() * (sizeof(std::pair<int, int>) + sizeof(std::array<int, 2>) +
                                  3 * sizeof(void*));
    bytes += faceColors_.size() * (sizeof(std::pair<const int, Vec3>) + 3 * sizeof(void*));
    bytes += faceFinishes_.size() *
             (sizeof(std::pair<const int, FaceFinish>) + 3 * sizeof(void*));
    bytes += smoothEdges_.size() * (sizeof(std::pair<const int, bool>) + 3 * sizeof(void*));
    bytes += spatialHash_.size() * (sizeof(CellKey) + sizeof(std::vector<int>) +
                                    3 * sizeof(void*));
    return bytes;
}

Mesh Mesh::copyWithoutIndices() const
{
    Mesh copy;
    copy.vertices_ = vertices_;
    copy.halfEdges_ = halfEdges_;
    copy.faces_ = faces_;
    copy.nextVertexId_ = nextVertexId_;
    copy.nextEdgeId_ = nextEdgeId_;
    copy.nextFaceId_ = nextFaceId_;
    copy.faceColors_ = faceColors_;
    copy.faceFinishes_ = faceFinishes_;
    copy.smoothEdges_ = smoothEdges_;
    // A refused split restores this backup, and nothing rebuilds the router-cut
    // records from topology, so they have to come back with it.
    copy.routerCuts_ = routerCuts_;
    return copy;
}

void Mesh::rebuildDerivedIndices()
{
    edgeSlots_.clear();
    for (int halfEdge = 0; halfEdge < halfEdgeCount(); ++halfEdge) {
        const HalfEdge& edge = halfEdges_[halfEdge];
        if (edge.origin < 0 || edge.next < 0) continue;
        const int nextOrigin = halfEdges_[edge.next].origin;
        if (nextOrigin < 0) continue;

        std::array<int, 2>& slot = slotFor(edge.origin, nextOrigin);
        int& entry = slot[edge.origin < nextOrigin ? 0 : 1];
        // On a non-manifold edge a third face can share the same direction.
        // Keep a twinned half-edge as the representative when one exists, so
        // neighbour walks through the edge slot do not land on the extra face.
        if (entry < 0 || (edge.twin >= 0 && halfEdges_[entry].twin < 0)) entry = halfEdge;
    }
    rebuildSpatialHash();
    invalidateFaceBvh();
}

// ---------------------------------------------------------------------------
// Vertices
// ---------------------------------------------------------------------------

Mesh::CellKey Mesh::cellOf(const Vec3& position) const
{
    return {std::llround(position.x / kWeldTolerance), std::llround(position.y / kWeldTolerance),
            std::llround(position.z / kWeldTolerance)};
}

void Mesh::indexVertex(int index)
{
    spatialHash_[cellOf(vertices_[index].position)].push_back(index);
}

int Mesh::addVertex(const Vec3& position)
{
    vertices_.push_back(Vertex{position, -1, nextVertexId_++});
    const int index = static_cast<int>(vertices_.size()) - 1;
    indexVertex(index);
    invalidateFaceBvh();
    return index;
}

int Mesh::addVertexWelded(const Vec3& position)
{
    const CellKey cell = cellOf(position);
    for (long long dx = -1; dx <= 1; ++dx) {
        for (long long dy = -1; dy <= 1; ++dy) {
            for (long long dz = -1; dz <= 1; ++dz) {
                const auto it =
                    spatialHash_.find({cell.x + dx, cell.y + dy, cell.z + dz});
                if (it == spatialHash_.end()) continue;
                for (int index : it->second) {
                    if (glm::distance(vertices_[index].position, position) <= kWeldTolerance)
                        return index;
                }
            }
        }
    }
    return addVertex(position);
}

int Mesh::vertexNear(const Vec3& position, double tolerance) const
{
    const long long reach = std::max<long long>(
        0, static_cast<long long>(std::ceil(tolerance / kWeldTolerance)));
    const CellKey cell = cellOf(position);
    int best = -1;
    double bestDistance = tolerance;
    for (long long dx = -reach; dx <= reach; ++dx) {
        for (long long dy = -reach; dy <= reach; ++dy) {
            for (long long dz = -reach; dz <= reach; ++dz) {
                const auto it = spatialHash_.find({cell.x + dx, cell.y + dy, cell.z + dz});
                if (it == spatialHash_.end()) continue;
                for (int index : it->second) {
                    const double distance = glm::distance(vertices_[index].position, position);
                    if (distance <= bestDistance) {
                        best = index;
                        bestDistance = distance;
                    }
                }
            }
        }
    }
    return best;
}

// ---------------------------------------------------------------------------
// Faces
// ---------------------------------------------------------------------------

std::array<int, 2>& Mesh::slotFor(int from, int to)
{
    const auto key = std::minmax(from, to);
    const auto pair = std::make_pair(key.first, key.second);
    auto it = edgeSlots_.find(pair);
    if (it == edgeSlots_.end())
        it = edgeSlots_.emplace(pair, std::array<int, 2>{-1, -1}).first;
    return it->second;
}

int Mesh::addFace(const std::vector<int>& loop, const std::vector<std::vector<int>>& holes)
{
    return addFaceImpl(loop, holes, false);
}

int Mesh::addFaceImpl(const std::vector<int>& loop, const std::vector<std::vector<int>>& holes,
                      bool allowNonManifold)
{
    WB_PROFILE_SCOPE("Mesh::addFaceImpl");
    const int count = static_cast<int>(loop.size());
    if (count < 3) return -1;

    const Vec3 normal = loopNormal(vertices_, loop);

    // A hole must wind opposite to the outer boundary so the face is always on
    // the same side of each edge. Normalise that here, using the face's own 2D
    // basis so it works on any plane. Most faces carry no opening, so the basis
    // is only built when there is one to orient.
    std::vector<std::vector<int>> orientedHoles;
    orientedHoles.reserve(holes.size());
    if (!holes.empty()) {
        const Vec3 helper = std::abs(normal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 1.0, 0.0);
        const Vec3 u = glm::normalize(glm::cross(helper, normal));
        const Vec3 v = glm::cross(normal, u);
        const Vec3 origin = vertices_[loop.front()].position;
        for (const std::vector<int>& hole : holes) {
            if (hole.size() < 3) return -1;
            double twiceArea = 0.0;
            for (std::size_t i = 0; i < hole.size(); ++i) {
                const Vec3 a = vertices_[hole[i]].position - origin;
                const Vec3 b = vertices_[hole[(i + 1) % hole.size()]].position - origin;
                const glm::dvec2 pa(glm::dot(a, u), glm::dot(a, v));
                const glm::dvec2 pb(glm::dot(b, u), glm::dot(b, v));
                twiceArea += pa.x * pb.y - pb.x * pa.y;
            }
            std::vector<int> oriented = hole;
            if (twiceArea > 0.0) std::reverse(oriented.begin(), oriented.end());
            orientedHoles.push_back(std::move(oriented));
        }
    }

    const int vertexTotal = vertexCount();
    // Faces arrive with a handful of corners, so a short vector beats a hash
    // set here and it saves an allocation on every face add.
    std::vector<long long> directed;
    const auto insertDirected = [&directed](long long key) {
        if (std::find(directed.begin(), directed.end(), key) != directed.end()) return false;
        directed.push_back(key);
        return true;
    };

    // Validate every cycle before mutating anything.
    const auto validateLoop = [&](const std::vector<int>& cycle) {
        const int size = static_cast<int>(cycle.size());
        for (int i = 0; i < size; ++i) {
            const int a = cycle[i];
            const int b = cycle[(i + 1) % size];
            if (a < 0 || b < 0 || a >= vertexTotal || b >= vertexTotal) return false;
            if (a == b) return false;
            if (!insertDirected(static_cast<long long>(a) * vertexTotal + b)) return false;

            const auto it = edgeSlots_.find({std::min(a, b), std::max(a, b)});
            if (it == edgeSlots_.end()) continue;
            if (!allowNonManifold && it->second[a < b ? 0 : 1] != -1) return false;
        }
        return true;
    };
    if (!validateLoop(loop)) return -1;
    for (const std::vector<int>& hole : orientedHoles)
        if (!validateLoop(hole)) return -1;

    const int faceIndex = faceCount();
    faces_.push_back(Face{});
    faces_[faceIndex].id = nextFaceId_++;

    const auto addCycle = [&](const std::vector<int>& cycle) {
        const int size = static_cast<int>(cycle.size());
        std::vector<int> halfEdges;
        halfEdges.reserve(static_cast<std::size_t>(size));

        for (int i = 0; i < size; ++i) {
            const int a = cycle[i];
            const int b = cycle[(i + 1) % size];

            const int halfEdge = halfEdgeCount();
            halfEdges_.push_back(HalfEdge{a, -1, -1, -1, faceIndex, -1});
            halfEdges.push_back(halfEdge);

            std::array<int, 2>& slot = slotFor(a, b);
            const int direction = a < b ? 0 : 1;
            const bool primary = slot[direction] == -1;
            if (primary) slot[direction] = halfEdge;
            recordVertexBefore(a);
            if (vertices_[a].halfEdge == -1) vertices_[a].halfEdge = halfEdge;
            ++vertices_[a].incidentHalfEdges;

            // Sticky geometry: if the neighbour already owns the opposite
            // direction, the two faces are now stitched along this edge. A
            // third face on the same edge has no free opposite side to pair
            // with, so its half-edge stays unpaired rather than replacing the
            // pair already stored there.
            const int opposite = slot[1 - direction];
            if (primary && opposite != -1 && halfEdges_[opposite].twin == -1) {
                recordHalfEdgeBefore(opposite);
                halfEdges_[halfEdge].twin = opposite;
                halfEdges_[opposite].twin = halfEdge;
                halfEdges_[halfEdge].edgeId = halfEdges_[opposite].edgeId;
            } else {
                halfEdges_[halfEdge].edgeId = nextEdgeId_++;
            }
        }

        for (int i = 0; i < size; ++i) {
            HalfEdge& edge = halfEdges_[halfEdges[i]];
            edge.next = halfEdges[(i + 1) % size];
            edge.prev = halfEdges[(i + size - 1) % size];
        }
        return halfEdges[0];
    };

    Face& face = faces_[faceIndex];
    face.halfEdge = addCycle(loop);
    for (const std::vector<int>& hole : orientedHoles) face.holes.push_back(addCycle(hole));
    face.normal = normal;
    invalidateFaceBvh();
    return faceIndex;
}

int Mesh::addFaceWelded(const std::vector<Vec3>& polygon,
                        const std::vector<std::vector<Vec3>>& holes, bool allowNonManifold)
{
    // Welding may append vertices before the face is validated. A refused face
    // must not leave those behind: they would inflate the vertex count, keep a
    // stale spatial-hash entry, and make an unchanged document look dirty.
    const std::size_t vertexMark = vertices_.size();

    const auto weldLoop = [this](const std::vector<Vec3>& points) {
        std::vector<int> loop;
        loop.reserve(points.size());
        for (const Vec3& point : points) loop.push_back(addVertexWelded(point));

        std::vector<int> cleaned;
        cleaned.reserve(loop.size());
        for (int index : loop) {
            if (cleaned.empty() || cleaned.back() != index) cleaned.push_back(index);
        }
        while (cleaned.size() > 1 && cleaned.front() == cleaned.back()) cleaned.pop_back();
        return cleaned;
    };

    std::vector<int> loop = weldLoop(polygon);
    std::vector<std::vector<int>> holeLoops;
    holeLoops.reserve(holes.size());
    bool holesUsable = true;
    for (const std::vector<Vec3>& hole : holes) {
        std::vector<int> holeLoop = weldLoop(hole);
        if (holeLoop.size() < 3) holesUsable = false;
        holeLoops.push_back(std::move(holeLoop));
    }

    const int face = (loop.size() < 3 || !holesUsable) ? -1 : addFaceImpl(loop, holeLoops, allowNonManifold);
    if (face < 0 && vertices_.size() != vertexMark) {
        vertices_.resize(vertexMark);
        rebuildSpatialHash();
    }
    return face;
}

std::vector<int> Mesh::faceLoop(int face) const
{
    std::vector<int> loop;
    if (face < 0 || face >= faceCount()) return loop;

    const int start = faces_[face].halfEdge;
    if (start < 0) return loop;

    int halfEdge = start;
    do {
        loop.push_back(halfEdges_[halfEdge].origin);
        halfEdge = halfEdges_[halfEdge].next;
        if (halfEdge < 0) return {};
    } while (halfEdge != start && loop.size() <= halfEdges_.size());

    return loop;
}

std::vector<std::vector<int>> Mesh::faceLoops(int face) const
{
    std::vector<std::vector<int>> loops;
    const std::vector<int> outer = faceLoop(face);
    if (outer.empty()) return loops;
    loops.push_back(outer);
    if (face < 0 || face >= faceCount()) return loops;

    for (int start : faces_[face].holes) {
        if (start < 0 || start >= halfEdgeCount()) continue;
        std::vector<int> loop;
        int halfEdge = start;
        do {
            loop.push_back(halfEdges_[halfEdge].origin);
            halfEdge = halfEdges_[halfEdge].next;
            if (halfEdge < 0) {
                loop.clear();
                break;
            }
        } while (halfEdge != start && loop.size() <= halfEdges_.size());
        if (loop.size() >= 3) loops.push_back(std::move(loop));
    }
    return loops;
}

const std::vector<int>& Mesh::faceHoles(int face) const
{
    static const std::vector<int> empty;
    if (face < 0 || face >= faceCount()) return empty;
    return faces_[face].holes;
}

bool Mesh::faceHasHoles(int face) const
{
    return face >= 0 && face < faceCount() && !faces_[face].holes.empty();
}

Vec3 Mesh::faceCenter(int face) const
{
    const std::vector<int> loop = faceLoop(face);
    if (loop.empty()) return Vec3(0.0);
    Vec3 sum(0.0);
    for (int index : loop) sum += vertices_[index].position;
    return sum / static_cast<double>(loop.size());
}

Vec3 Mesh::faceNormal(int face) const
{
    if (face < 0 || face >= faceCount()) return Vec3(0.0, 0.0, 1.0);
    return faces_[face].normal;
}

void Mesh::setFaceColor(int face, const Vec3& color)
{
    if (face < 0 || face >= faceCount()) return;
    recordColorBefore(faces_[face].id);
    faceColors_[faces_[face].id] = color;
}

void Mesh::clearFaceColor(int face)
{
    if (face < 0 || face >= faceCount()) return;
    recordColorBefore(faces_[face].id);
    faceColors_.erase(faces_[face].id);
}

bool Mesh::hasFaceColor(int face) const
{
    if (face < 0 || face >= faceCount()) return false;
    return faceColors_.find(faces_[face].id) != faceColors_.end();
}

Vec3 Mesh::faceColor(int face) const
{
    if (face < 0 || face >= faceCount()) return Vec3(0.0);
    const auto it = faceColors_.find(faces_[face].id);
    return it == faceColors_.end() ? Vec3(0.0) : it->second;
}

void Mesh::setFaceFinish(int face, FaceFinish finish)
{
    if (face < 0 || face >= faceCount()) return;
    recordFinishBefore(faces_[face].id);
    if (finish == FaceFinish::Plain)
        faceFinishes_.erase(faces_[face].id);
    else
        faceFinishes_[faces_[face].id] = finish;
}

FaceFinish Mesh::faceFinish(int face) const
{
    if (face < 0 || face >= faceCount()) return FaceFinish::Plain;
    const auto it = faceFinishes_.find(faces_[face].id);
    return it == faceFinishes_.end() ? FaceFinish::Plain : it->second;
}

void Mesh::softenExtrudedSeams(const std::vector<std::vector<int>>& baseLoops,
                               const std::vector<std::vector<int>>& topLoops)
{
    for (std::size_t li = 0; li < baseLoops.size() && li < topLoops.size(); ++li) {
        const std::vector<int>& base = baseLoops[li];
        const std::vector<int>& top = topLoops[li];
        if (base.size() < 3 || base.size() != top.size()) continue;
        const int count = static_cast<int>(base.size());
        for (int i = 0; i < count; ++i) {
            const Vec3& prev = vertices_[static_cast<std::size_t>(base[static_cast<std::size_t>((i + count - 1) % count)])].position;
            const Vec3& cur = vertices_[static_cast<std::size_t>(base[static_cast<std::size_t>(i)])].position;
            const Vec3& next = vertices_[static_cast<std::size_t>(base[static_cast<std::size_t>((i + 1) % count)])].position;
            const Vec3 in = cur - prev;
            const Vec3 out = next - cur;
            const double inLen = glm::length(in);
            const double outLen = glm::length(out);
            if (inLen <= kGeometryEpsilon || outLen <= kGeometryEpsilon) continue;
            const double cosine = glm::clamp(glm::dot(in, out) / (inLen * outLen), -1.0, 1.0);
            // A straight side (a rectangle corner is 90 degrees) stays hard;
            // the small turns between the segments of a circle or arc soften
            // so the extruded wall reads as one round surface.
            if (std::acos(cosine) > 0.6) continue;
            const int a = base[static_cast<std::size_t>(i)];
            const int b = top[static_cast<std::size_t>(i)];
            if (a >= 0 && b >= 0 && a < vertexCount() && b < vertexCount())
                setEdgeSmoothBetween(a, b, true);
        }
    }
}

void Mesh::setEdgeSmooth(int halfEdge, bool smooth)
{
    const int id = edgeId(halfEdge);
    if (id < 0) return;
    recordSmoothBefore(id);
    if (smooth)
        smoothEdges_[id] = true;
    else
        smoothEdges_.erase(id);
}

bool Mesh::isEdgeSmooth(int halfEdge) const
{
    const int id = edgeId(halfEdge);
    return id >= 0 && smoothEdges_.find(id) != smoothEdges_.end();
}

std::vector<int> Mesh::smoothSurfaceFaces(int face) const
{
    if (face < 0 || face >= faceCount()) return {};
    std::vector<int> result{face};
    std::vector<char> seen(static_cast<std::size_t>(faceCount()), 0);
    seen[static_cast<std::size_t>(face)] = 1;
    for (std::size_t index = 0; index < result.size(); ++index) {
        const Face& current = faces_[static_cast<std::size_t>(result[index])];
        const auto walk = [&](int start) {
            if (start < 0) return;
            int halfEdge = start;
            int guard = 0;
            do {
                if (isEdgeSmooth(halfEdge)) {
                    const int twin = halfEdges_[static_cast<std::size_t>(halfEdge)].twin;
                    if (twin >= 0) {
                        const int next = halfEdges_[static_cast<std::size_t>(twin)].face;
                        if (next >= 0 && next < faceCount() &&
                            !seen[static_cast<std::size_t>(next)]) {
                            seen[static_cast<std::size_t>(next)] = 1;
                            result.push_back(next);
                        }
                    }
                }
                halfEdge = halfEdges_[static_cast<std::size_t>(halfEdge)].next;
                ++guard;
            } while (halfEdge >= 0 && halfEdge != start &&
                     guard <= halfEdgeCount());
        };
        walk(current.halfEdge);
        for (int hole : current.holes) walk(hole);
    }
    return result;
}

bool Mesh::setEdgeSmoothBetween(int vertexA, int vertexB, bool smooth)
{
    if (vertexA < 0 || vertexB < 0 || vertexA >= vertexCount() || vertexB >= vertexCount() ||
        vertexA == vertexB)
        return false;

    const auto key = std::minmax(vertexA, vertexB);
    const auto it = edgeSlots_.find(std::make_pair(key.first, key.second));
    if (it == edgeSlots_.end()) return false;
    const int halfEdge = it->second[0] >= 0 ? it->second[0] : it->second[1];
    if (halfEdge < 0) return false;
    setEdgeSmooth(halfEdge, smooth);
    return true;
}

void Mesh::bounds(Vec3& min, Vec3& max) const
{
    if (vertices_.empty()) {
        min = max = Vec3(0.0);
        return;
    }
    min = max = vertices_.front().position;
    for (const Vertex& vertex : vertices_) {
        min = glm::min(min, vertex.position);
        max = glm::max(max, vertex.position);
    }
}

// ---------------------------------------------------------------------------
// Heal: merge coplanar neighbours
// ---------------------------------------------------------------------------

std::vector<std::vector<int>> Mesh::boundaryCyclesOf(const std::vector<int>& members) const
{
    const std::unordered_set<int> group(members.begin(), members.end());

    std::vector<int> boundary;
    for (int h = 0; h < halfEdgeCount(); ++h) {
        const HalfEdge& edge = halfEdges_[h];
        if (edge.face < 0 || group.count(edge.face) == 0) continue;
        if (edge.twin < 0) {
            boundary.push_back(h);
            continue;
        }
        if (group.count(halfEdges_[edge.twin].face) == 0) boundary.push_back(h);
    }
    if (boundary.empty()) return {};

    std::unordered_map<int, int> byOrigin;
    byOrigin.reserve(boundary.size());
    std::unordered_map<int, std::size_t> position;
    position.reserve(boundary.size());
    for (std::size_t i = 0; i < boundary.size(); ++i) {
        // Two boundary edges leaving one vertex would pinch the region; a single
        // face cannot represent that, so refuse instead of dropping an edge.
        if (!byOrigin.emplace(halfEdges_[boundary[i]].origin, boundary[i]).second) return {};
        position[boundary[i]] = i;
    }

    std::vector<char> used(boundary.size(), 0);
    std::vector<std::vector<int>> cycles;
    for (std::size_t start = 0; start < boundary.size(); ++start) {
        if (used[start]) continue;

        std::vector<int> cycle;
        int halfEdge = boundary[start];
        for (std::size_t guard = 0; guard <= boundary.size(); ++guard) {
            const auto slot = position.find(halfEdge);
            if (slot == position.end() || used[slot->second]) return {};
            used[slot->second] = 1;
            cycle.push_back(halfEdges_[halfEdge].origin);

            const int next = halfEdges_[halfEdge].next;
            if (next < 0) return {};
            const int destination = halfEdges_[next].origin;
            const auto step = byOrigin.find(destination);
            if (step == byOrigin.end()) return {};
            halfEdge = step->second;

            if (halfEdge == boundary[start]) break;
        }

        if (cycle.size() < 3) return {};
        cycles.push_back(std::move(cycle));
    }
    return cycles;
}

int Mesh::mergeCoplanarFaces()
{
    return mergeCoplanarFaces(std::vector<int>());
}

int Mesh::mergeCoplanarFaces(const std::vector<int>& only)
{
    WB_PROFILE_SCOPE("Mesh::mergeCoplanarFaces");
    const int total = faceCount();
    if (total < 2) return 0;

    std::vector<char> allowed;
    const bool restricted = !only.empty();
    if (restricted) {
        allowed.assign(static_cast<std::size_t>(total), 0);
        for (int face : only) {
            if (face >= 0 && face < total) allowed[static_cast<std::size_t>(face)] = 1;
        }
    }

    std::vector<int> parent(total);
    std::iota(parent.begin(), parent.end(), 0);
    const auto findRoot = [&parent](int index) {
        while (parent[index] != index) {
            parent[index] = parent[parent[index]];
            index = parent[index];
        }
        return index;
    };

    for (int h = 0; h < halfEdgeCount(); ++h) {
        const HalfEdge& edge = halfEdges_[h];
        if (edge.twin < 0) continue;
        const int left = edge.face;
        const int right = halfEdges_[edge.twin].face;
        if (left < 0 || right < 0 || left == right) continue;
        if (restricted && (!allowed[static_cast<std::size_t>(left)] ||
                           !allowed[static_cast<std::size_t>(right)]))
            continue;
        if (glm::dot(faces_[left].normal, faces_[right].normal) < 1.0 - kOrientationEpsilon) continue;

        const int a = findRoot(left);
        const int b = findRoot(right);
        if (a != b) parent[a] = b;
    }

    std::map<int, std::vector<int>> groups;
    for (int face = 0; face < total; ++face) groups[findRoot(face)].push_back(face);
    if (static_cast<int>(groups.size()) == total) return 0;

    // Signed area of a boundary cycle in 3D, used to tell the outer boundary of
    // a region from its openings. 
    const auto cycleArea = [this](const std::vector<int>& cycle) {
        Vec3 normal(0.0);
        const int count = static_cast<int>(cycle.size());
        for (int i = 0; i < count; ++i) {
            const Vec3& current = vertices_[cycle[static_cast<std::size_t>(i)]].position;
            const Vec3& next = vertices_[cycle[static_cast<std::size_t>((i + 1) % count)]].position;
            normal.x += (current.y - next.y) * (current.z + next.z);
            normal.y += (current.z - next.z) * (current.x + next.x);
            normal.z += (current.x - next.x) * (current.y + next.y);
        }
        return glm::length(normal) * 0.5;
    };

    std::vector<std::vector<int>> loops;
    std::vector<std::vector<std::vector<int>>> holes;
    std::vector<int> faceIds;
    loops.reserve(groups.size());
    holes.reserve(groups.size());
    faceIds.reserve(groups.size());
    for (const auto& entry : groups) {
        const std::vector<int>& members = entry.second;
        std::vector<std::vector<int>> faceHoles;
        if (members.size() == 1) {
            loops.push_back(faceLoop(members.front()));
            faceHoles = faceLoops(members.front());
            if (!faceHoles.empty()) faceHoles.erase(faceHoles.begin());
        } else {
            // A merged region can have openings, so every boundary cycle is
            // collected: the largest one is the outside, the rest are holes.
            std::vector<std::vector<int>> cycles = boundaryCyclesOf(members);
            if (cycles.empty()) return 0;

            std::size_t outer = 0;
            double largest = -1.0;
            for (std::size_t i = 0; i < cycles.size(); ++i) {
                const double magnitude = std::abs(cycleArea(cycles[i]));
                if (magnitude > largest) {
                    largest = magnitude;
                    outer = i;
                }
            }
            if (!(largest > 0.0)) return 0;

            for (std::size_t i = 0; i < cycles.size(); ++i) {
                if (i == outer)
                    loops.push_back(std::move(cycles[i]));
                else
                    faceHoles.push_back(std::move(cycles[i]));
            }
        }
        holes.push_back(std::move(faceHoles));
        // The merged region inherits the first member's identity.
        faceIds.push_back(faces_[members.front()].id);
    }

    // Rebuild into a scratch mesh so a failure cannot leave this one corrupt.
    if (!rebuildFromLoops(loops, faceIds, &holes, hasNonManifoldEdges())) return 0;

    return total - static_cast<int>(groups.size());
}

// ---------------------------------------------------------------------------
// Splitting: writing into existing geometry
// ---------------------------------------------------------------------------

std::vector<std::vector<int>> Mesh::allLoops() const
{
    std::vector<std::vector<int>> loops;
    loops.reserve(faces_.size());
    for (int face = 0; face < faceCount(); ++face) loops.push_back(faceLoop(face));
    return loops;
}

bool Mesh::rebuildFromLoops(const std::vector<std::vector<int>>& loops,
                            const std::vector<int>& faceIds,
                            const std::vector<std::vector<std::vector<int>>>* holes,
                            bool allowNonManifold)
{
    WB_PROFILE_SCOPE("Mesh::rebuildFromLoops");
    if (loops.size() != faceIds.size()) return false;
    if (holes && holes->size() != loops.size()) return false;

    // Most edits do not touch a face's openings, so carry them over by stable
    // face id unless the caller supplied new ones explicitly.
    std::map<int, std::vector<std::vector<int>>> oldHoles;
    for (int face = 0; face < faceCount(); ++face) {
        if (faces_[face].holes.empty()) continue;
        std::vector<std::vector<int>> all = faceLoops(face);
        all.erase(all.begin());
        oldHoles[faces_[face].id] = std::move(all);
    }

    Mesh rebuilt;
    rebuilt.vertices_ = vertices_;
    for (Vertex& vertex : rebuilt.vertices_) {
        vertex.halfEdge = -1;
        vertex.incidentHalfEdges = 0;
    }
    rebuilt.nextVertexId_ = nextVertexId_;
    rebuilt.nextFaceId_ = nextFaceId_;
    rebuilt.nextEdgeId_ = nextEdgeId_;

    // The rebuild adds the same amount of topology back, so the containers can
    // be sized once instead of growing again on every face.
    rebuilt.faces_.reserve(loops.size());
    rebuilt.halfEdges_.reserve(halfEdges_.size() + loops.size() * 2);
    rebuilt.edgeSlots_.reserve(edgeSlots_.size());

    static const std::vector<std::vector<int>> noHoles;
    for (std::size_t i = 0; i < loops.size(); ++i) {
        const std::vector<std::vector<int>>* faceHoles = nullptr;
        if (holes) {
            faceHoles = &(*holes)[i];
        } else {
            const auto found = oldHoles.find(faceIds[i]);
            if (found != oldHoles.end()) faceHoles = &found->second;
        }
        if (rebuilt.addFaceImpl(loops[i], faceHoles ? *faceHoles : noHoles, allowNonManifold) < 0)
            return false;
    }

    // Faces keep the identity the caller assigned them, rather than the scratch
    // mesh's temporary numbering.
    for (std::size_t i = 0; i < rebuilt.faces_.size(); ++i) {
        rebuilt.faces_[i].id = faceIds[i];
        rebuilt.nextFaceId_ = std::max(rebuilt.nextFaceId_, faceIds[i] + 1);
        // A face that kept its identity keeps its colour and finish too.
        const auto color = faceColors_.find(faceIds[i]);
        if (color != faceColors_.end()) rebuilt.faceColors_[faceIds[i]] = color->second;
        const auto finish = faceFinishes_.find(faceIds[i]);
        if (finish != faceFinishes_.end()) rebuilt.faceFinishes_[faceIds[i]] = finish->second;
    }

    // An edge that still runs between the same two vertices is the same edge; it
    // keeps its identity even though it was rebuilt. New edges have already been
    // given fresh ids above that cannot collide with the old ones.
    for (const auto& [pair, slot] : rebuilt.edgeSlots_) {
        const auto before = edgeSlots_.find(pair);
        if (before == edgeSlots_.end()) continue;

        int preserved = -1;
        for (int halfEdge : before->second) {
            if (halfEdge >= 0 && halfEdge < halfEdgeCount()) {
                preserved = halfEdges_[halfEdge].edgeId;
                break;
            }
        }
        if (preserved < 0) continue;

        for (int halfEdge : slot) {
            if (halfEdge >= 0) rebuilt.halfEdges_[halfEdge].edgeId = preserved;
        }
    }

    promoteDeltaToFullFallback();
    vertices_ = std::move(rebuilt.vertices_);
    halfEdges_ = std::move(rebuilt.halfEdges_);
    faces_ = std::move(rebuilt.faces_);
    edgeSlots_ = std::move(rebuilt.edgeSlots_);
    nextVertexId_ = rebuilt.nextVertexId_;
    nextFaceId_ = rebuilt.nextFaceId_;
    nextEdgeId_ = rebuilt.nextEdgeId_;
    pruneUnusedVertices();
    invalidateFaceBvh();
    return true;
}

void Mesh::pruneUnusedVertices()
{
    std::vector<int> remap(vertices_.size(), -1);
    int kept = 0;
    for (std::size_t i = 0; i < vertices_.size(); ++i) {
        if (vertices_[i].halfEdge >= 0) remap[i] = kept++;
    }
    if (kept == static_cast<int>(vertices_.size())) return;

    promoteDeltaToFullFallback();
    std::vector<Vertex> vertices;
    vertices.reserve(static_cast<std::size_t>(kept));
    for (std::size_t i = 0; i < vertices_.size(); ++i) {
        if (remap[i] >= 0) vertices.push_back(vertices_[i]);
    }
    vertices_ = std::move(vertices);

    // Half-edges and edge slots address vertices by index; renumber both so the
    // vertices that survived keep the geometry they described.
    for (HalfEdge& halfEdge : halfEdges_) halfEdge.origin = remap[halfEdge.origin];

    std::unordered_map<std::pair<int, int>, std::array<int, 2>, EdgeKeyHash> slots;
    for (const auto& [pair, slot] : edgeSlots_) {
        slots.emplace(std::make_pair(remap[pair.first], remap[pair.second]), slot);
    }
    edgeSlots_ = std::move(slots);
    rebuildSpatialHash();
    invalidateFaceBvh();
}

int Mesh::insertVertexOnEdge(int from, int to, const Vec3& position, bool allowNonManifold)
{
    WB_PROFILE_SCOPE("Mesh::insertVertexOnEdge");
    if (from < 0 || to < 0 || from >= vertexCount() || to >= vertexCount()) return -1;

    // Snap to an endpoint rather than inventing a zero-length edge.
    if (glm::distance(vertices_[from].position, position) <= kWeldTolerance) return from;
    if (glm::distance(vertices_[to].position, position) <= kWeldTolerance) return to;

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes;
    holes.reserve(loops.size());
    for (int face = 0; face < faceCount(); ++face) {
        std::vector<std::vector<int>> all = faceLoops(face);
        if (!all.empty()) all.erase(all.begin());
        holes.push_back(std::move(all));
    }

    std::vector<int> faceIds;
    faceIds.reserve(faces_.size());
    for (const Face& face : faces_) faceIds.push_back(face.id);

    // Every face on the edge gets the new vertex, not just the first one found:
    // an edge of a solid is shared, and putting the vertex into only one of the
    // two loops leaves the other face spanning the old edge, so a later
    // splitFace finds no such corner in it. Hole cycles are part of the edge
    // network too.
    //
    // `weld` reuses an existing vertex at this position, which is what stitches
    // a split into the geometry meeting there. A Ctrl-pulled volume keeps a
    // private copy of its base rim lying on the face below it, though, so
    // welding a split of that rim would put a third face on the edge beneath
    // and rebuildFromLoops rightly refuses; the split is then retried with its
    // own vertex, and the two surfaces stay separate the way they already were.
    const auto split = [&](bool weld) -> int {
        std::vector<std::vector<int>> attemptLoops = loops;
        std::vector<std::vector<std::vector<int>>> attemptHoles = holes;

        const auto tryLoop = [from, to](std::vector<int>& loop) {
            const std::size_t count = loop.size();
            for (std::size_t i = 0; i < count; ++i) {
                const int x = loop[i];
                const int y = loop[(i + 1) % count];
                if ((x == from && y == to) || (x == to && y == from)) {
                    loop.insert(loop.begin() + static_cast<std::ptrdiff_t>(i) + 1, -1);
                    return true;
                }
            }
            return false;
        };

        bool placeholder = false;
        for (std::vector<int>& loop : attemptLoops)
            placeholder = tryLoop(loop) || placeholder;
        for (std::vector<std::vector<int>>& faceHoles : attemptHoles)
            for (std::vector<int>& hole : faceHoles) placeholder = tryLoop(hole) || placeholder;
        if (!placeholder) return -1;

        const int vertex = weld ? addVertexWelded(position) : addVertex(position);
        const auto replacePlaceholder = [vertex](std::vector<int>& loop) {
            for (int& index : loop) {
                if (index == -1) index = vertex;
            }
        };
        for (std::vector<int>& loop : attemptLoops) replacePlaceholder(loop);
        for (std::vector<std::vector<int>>& faceHoles : attemptHoles)
            for (std::vector<int>& hole : faceHoles) replacePlaceholder(hole);

        if (!rebuildFromLoops(attemptLoops, faceIds, &attemptHoles, allowNonManifold)) return -1;
        return vertex;
    };

    const int welded = split(true);
    if (welded >= 0) return welded;
    return split(false);
}

int Mesh::splitEdge(int halfEdge, const Vec3& position)
{
    if (halfEdge < 0 || halfEdge >= halfEdgeCount()) return -1;

    const HalfEdge& edge = halfEdges_[halfEdge];
    if (edge.next < 0) return -1;

    const int from = edge.origin;
    const int to = halfEdges_[edge.next].origin;
    const Vec3 a = vertices_[from].position;
    const Vec3 b = vertices_[to].position;
    const Vec3 ab = b - a;
    const double lengthSquared = glm::dot(ab, ab);
    if (lengthSquared < kGeometryEpsilon) return -1;

    const double t = std::clamp(glm::dot(position - a, ab) / lengthSquared, 0.0, 1.0);
    return insertVertexOnEdge(from, to, a + ab * t, hasNonManifoldEdges());
}

bool Mesh::eraseSplitVertex(int vertex)
{
    if (vertex < 0 || vertex >= vertexCount()) return false;
    const Vec3 point = vertices_[vertex].position;

    // A point inserted on an edge is the shared end of exactly two edges, both
    // with the same two faces on either side. A border edge, a corner or any
    // junction of three or more faces is not a split and is left alone.
    int incident[2] = {-1, -1};
    int count = 0;
    for (int h = 0; h < halfEdgeCount(); ++h) {
        const HalfEdge& edge = halfEdges_[h];
        if (edge.next < 0 || edge.origin != vertex || edge.twin < 0) continue;
        if (count == 2) return false;
        incident[count++] = h;
    }
    if (count != 2) return false;

    const HalfEdge& first = halfEdges_[incident[0]];
    const HalfEdge& second = halfEdges_[incident[1]];
    if (first.face < 0 || second.face < 0) return false;

    const auto faceId = [this](const HalfEdge& edge) { return faces_[edge.face].id; };
    const auto twinFaceId = [this](const HalfEdge& edge) {
        return halfEdges_[edge.twin].face >= 0 ? faces_[halfEdges_[edge.twin].face].id : -1;
    };
    const bool sameFaces =
        (faceId(first) == faceId(second) && twinFaceId(first) == twinFaceId(second)) ||
        (faceId(first) == twinFaceId(second) && twinFaceId(first) == faceId(second));
    if (!sameFaces) return false;

    // The three points have to be in a line with this one in the middle, or it
    // is a corner the split did not create.
    const int before = halfEdges_[first.next].origin;
    const int after = halfEdges_[second.next].origin;
    if (before == after) return false;
    const Vec3 toBefore = vertices_[before].position - point;
    const Vec3 toAfter = vertices_[after].position - point;
    const double lengths = glm::length(toBefore) * glm::length(toAfter);
    if (lengths <= kGeometryEpsilon) return false;
    if (glm::length(glm::cross(toBefore, toAfter)) / lengths > 1e-6) return false;
    if (glm::dot(toBefore, toAfter) >= 0.0) return false;  // same side: not between

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes;
    holes.reserve(loops.size());
    for (int face = 0; face < faceCount(); ++face) {
        std::vector<std::vector<int>> all = faceLoops(face);
        if (!all.empty()) all.erase(all.begin());
        holes.push_back(std::move(all));
    }

    std::vector<int> faceIds;
    faceIds.reserve(faces_.size());
    for (const Face& face : faces_) faceIds.push_back(face.id);

    const auto drop = [vertex](std::vector<int>& loop) {
        for (auto it = loop.begin(); it != loop.end();) {
            if (*it == vertex) it = loop.erase(it);
            else ++it;
        }
    };
    for (std::vector<int>& loop : loops) drop(loop);
    for (std::vector<std::vector<int>>& faceHoles : holes)
        for (std::vector<int>& hole : faceHoles) drop(hole);

    return rebuildFromLoops(loops, faceIds, &holes);
}

bool Mesh::splitFace(int face, int vertexA, int vertexB)
{
    WB_PROFILE_SCOPE("Mesh::splitFace");
    std::vector<int> loop = faceLoop(face);
    const int count = static_cast<int>(loop.size());
    if (count < 3 || vertexA == vertexB) return false;

    int indexA = -1;
    int indexB = -1;
    for (int i = 0; i < count; ++i) {
        if (loop[i] == vertexA) indexA = i;
        if (loop[i] == vertexB) indexB = i;
    }
    if (indexA < 0 || indexB < 0) return false;

    std::rotate(loop.begin(), loop.begin() + indexA, loop.end());
    indexB = (indexB - indexA + count) % count;
    if (indexB == 0 || indexB == count - 1) return false;  // adjacent corners

    std::vector<int> first(loop.begin(), loop.begin() + indexB + 1);
    std::vector<int> second(loop.begin() + indexB, loop.end());
    second.push_back(loop.front());
    if (first.size() < 3 || second.size() < 3) return false;

    const std::vector<std::vector<int>> allFaceLoops = faceLoops(face);
    std::vector<std::vector<int>> holeLoops(allFaceLoops.begin() + 1, allFaceLoops.end());

    std::vector<std::vector<int>> firstHoles;
    std::vector<std::vector<int>> secondHoles;
    if (!holeLoops.empty()) {
        const Vec3 normal = faces_[face].normal;
        const Vec3 origin = vertices_[loop.front()].position;
        const Vec3 helper =
            std::abs(normal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 1.0, 0.0);
        const Vec3 u = glm::normalize(glm::cross(helper, normal));
        const Vec3 v = glm::cross(normal, u);
        const auto project = [&](int vertex) {
            const Vec3 relative = vertices_[vertex].position - origin;
            return glm::dvec2(glm::dot(relative, u), glm::dot(relative, v));
        };
        const auto flatLoop = [&](const std::vector<int>& cycle) {
            std::vector<glm::dvec2> flat;
            flat.reserve(cycle.size());
            for (int vertex : cycle) flat.push_back(project(vertex));
            return flat;
        };

        const std::vector<glm::dvec2> first2 = flatLoop(first);
        const std::vector<glm::dvec2> second2 = flatLoop(second);
        const glm::dvec2 chordA = project(vertexA);
        const glm::dvec2 chordB = project(vertexB);

        for (const std::vector<int>& hole : holeLoops) {
            const std::vector<glm::dvec2> hole2 = flatLoop(hole);
            bool crosses = false;
            for (std::size_t i = 0; i < hole2.size() && !crosses; ++i) {
                if (segmentsTouch2(chordA, chordB, hole2[i], hole2[(i + 1) % hole2.size()]))
                    crosses = true;
            }
            if (crosses) return false;  // a chord through an opening needs a new loop plan

            const glm::dvec2 sample = hole2.front();
            if (pointInPolygon2(first2, sample)) {
                firstHoles.push_back(hole);
            } else if (pointInPolygon2(second2, sample)) {
                secondHoles.push_back(hole);
            } else {
                return false;  // the opening is not on either side of the cut
            }
        }
    }

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes;
    holes.reserve(loops.size() + 1);
    for (int other = 0; other < faceCount(); ++other) {
        std::vector<std::vector<int>> all = faceLoops(other);
        if (!all.empty()) all.erase(all.begin());
        holes.push_back(std::move(all));
    }

    loops[face] = std::move(first);
    holes[static_cast<std::size_t>(face)] = std::move(firstHoles);
    loops.push_back(std::move(second));
    holes.push_back(std::move(secondHoles));

    // The first half inherits the original face's identity; the second half is
    // a new entity.
    std::vector<int> faceIds;
    faceIds.reserve(loops.size());
    for (const Face& faceEntry : faces_) faceIds.push_back(faceEntry.id);
    faceIds.push_back(nextFaceId_++);
    return rebuildFromLoops(loops, faceIds, &holes, hasNonManifoldEdges());
}

bool Mesh::splitFaceByPath(int face, int vertexA, int vertexB,
                           const std::vector<Vec3>& path)
{
    if (path.empty()) return splitFace(face, vertexA, vertexB);
    if (face < 0 || face >= faceCount()) return false;

    std::vector<int> loop = faceLoop(face);
    const int count = static_cast<int>(loop.size());
    if (count < 4 || vertexA == vertexB) return false;

    int indexA = -1;
    int indexB = -1;
    for (int i = 0; i < count; ++i) {
        if (loop[i] == vertexA) indexA = i;
        if (loop[i] == vertexB) indexB = i;
    }
    if (indexA < 0 || indexB < 0) return false;

    std::rotate(loop.begin(), loop.begin() + indexA, loop.end());
    indexB = (indexB - indexA + count) % count;
    if (indexB == 0) return false;

    const std::size_t vertexMark = vertices_.size();
    const int nextVertexId = nextVertexId_;
    const auto discardPathVertices = [this, vertexMark, nextVertexId]() {
        if (vertices_.size() > vertexMark) {
            vertices_.resize(vertexMark);
            nextVertexId_ = nextVertexId;
            rebuildSpatialHash();
        }
    };

    std::vector<int> pathVertices;
    pathVertices.reserve(path.size());
    for (const Vec3& point : path) {
        const int vertex = addVertexWelded(point);
        if (vertex < 0) {
            discardPathVertices();
            return false;
        }
        pathVertices.push_back(vertex);
    }

    const auto fail = [&]() {
        discardPathVertices();
        return false;
    };
    for (std::size_t i = 0; i < pathVertices.size(); ++i) {
        const int vertex = pathVertices[i];
        if (vertex == vertexA || vertex == vertexB) return fail();
        if (std::find(loop.begin(), loop.end(), vertex) != loop.end()) return fail();
        for (std::size_t j = 0; j < i; ++j)
            if (pathVertices[j] == vertex) return fail();
    }

    // One side walks the boundary from A to B and comes back along the path;
    // the other walks the path from A to B and returns along the rest of the
    // boundary. Both keep the original winding, so their normals agree.
    std::vector<int> first(loop.begin(), loop.begin() + indexB + 1);
    for (auto it = pathVertices.rbegin(); it != pathVertices.rend(); ++it)
        first.push_back(*it);

    std::vector<int> second;
    second.reserve(pathVertices.size() + static_cast<std::size_t>(count - indexB) + 1);
    second.push_back(vertexA);
    second.insert(second.end(), pathVertices.begin(), pathVertices.end());
    second.push_back(vertexB);
    for (int i = indexB + 1; i < count; ++i) second.push_back(loop[i]);

    if (first.size() < 3 || second.size() < 3) return fail();

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes;
    holes.reserve(loops.size() + 1);
    for (int other = 0; other < faceCount(); ++other) {
        std::vector<std::vector<int>> all = faceLoops(other);
        if (!all.empty()) all.erase(all.begin());
        holes.push_back(std::move(all));
    }

    // Openings stay with the half that contains them. Refusing a face with an
    // opening was the cheap answer, and it meant that once one groove had left
    // an opening in a surface, every later chain hanging from that surface was
    // refused: the drawn figures closed but no face appeared. A hole is carried
    // to a side only when it lies wholly inside it and the path does not cut
    // through it; anything ambiguous is still refused rather than guessed at.
    const std::vector<std::vector<int>> existingLoops = faceLoops(face);
    std::vector<std::vector<int>> firstHoles;
    std::vector<std::vector<int>> secondHoles;
    if (existingLoops.size() > 1) {
        const Vec3 faceNormal = faces_[face].normal;
        const Vec3 faceOrigin = vertices_[loop[0]].position;
        const Vec3 helper =
            std::abs(faceNormal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 1.0, 0.0);
        const Vec3 axisU = glm::normalize(glm::cross(helper, faceNormal));
        const Vec3 axisV = glm::cross(faceNormal, axisU);
        const auto flatPoint = [&](int vertex) {
            const Vec3 relative = vertices_[vertex].position - faceOrigin;
            return glm::dvec2(glm::dot(relative, axisU), glm::dot(relative, axisV));
        };
        const auto flatLoop = [&](const std::vector<int>& indices) {
            std::vector<glm::dvec2> flat;
            flat.reserve(indices.size());
            for (int vertex : indices) flat.push_back(flatPoint(vertex));
            return flat;
        };
        const auto orient = [](const glm::dvec2& p, const glm::dvec2& q,
                               const glm::dvec2& r) {
            return (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x);
        };
        const auto crosses = [&](const glm::dvec2& a, const glm::dvec2& b,
                                 const glm::dvec2& c, const glm::dvec2& d) {
            const double d1 = orient(c, d, a);
            const double d2 = orient(c, d, b);
            const double d3 = orient(a, b, c);
            const double d4 = orient(a, b, d);
            return ((d1 > 0.0) != (d2 > 0.0)) && ((d3 > 0.0) != (d4 > 0.0));
        };

        std::vector<glm::dvec2> path2d;
        path2d.push_back(flatPoint(vertexA));
        for (int vertex : pathVertices) path2d.push_back(flatPoint(vertex));
        path2d.push_back(flatPoint(vertexB));
        const std::vector<glm::dvec2> firstFlat = flatLoop(first);
        const std::vector<glm::dvec2> secondFlat = flatLoop(second);

        for (std::size_t hi = 1; hi < existingLoops.size(); ++hi) {
            const std::vector<int>& hole = existingLoops[hi];
            const std::vector<glm::dvec2> flat = flatLoop(hole);

            bool cutByPath = false;
            for (std::size_t i = 0; i < flat.size() && !cutByPath; ++i) {
                for (std::size_t j = 0; j + 1 < path2d.size() && !cutByPath; ++j) {
                    if (crosses(flat[i], flat[(i + 1) % flat.size()], path2d[j],
                                path2d[j + 1]))
                        cutByPath = true;
                }
            }
            if (cutByPath) return fail();

            int side = -1;
            for (const glm::dvec2& point : flat) {
                const bool inFirst = pointInPolygon2(firstFlat, point);
                const bool inSecond = pointInPolygon2(secondFlat, point);
                if (inFirst == inSecond) return fail();  // on the new edge
                const int here = inFirst ? 1 : 2;
                if (side < 0)
                    side = here;
                else if (side != here)
                    return fail();
            }
            if (side == 1)
                firstHoles.push_back(hole);
            else if (side == 2)
                secondHoles.push_back(hole);
            else
                return fail();
        }
    }

    loops[face] = std::move(first);
    holes[face] = std::move(firstHoles);
    loops.push_back(std::move(second));
    holes.push_back(std::move(secondHoles));

    std::vector<int> faceIds;
    faceIds.reserve(loops.size());
    for (const Face& entry : faces_) faceIds.push_back(entry.id);
    faceIds.push_back(nextFaceId_++);

    if (!rebuildFromLoops(loops, faceIds, &holes, hasNonManifoldEdges())) {
        --nextFaceId_;
        return fail();
    }
    return true;
}

int Mesh::splitFaceByInnerLoop(int face, const std::vector<Vec3>& innerLoop)
{
    if (face < 0 || face >= faceCount()) return -1;

    const std::vector<int> outer = faceLoop(face);
    if (outer.size() < 3 || innerLoop.size() < 3) return -1;

    // Work in the face's own plane, the same 2D reduction the split and offset
    // paths use.
    const Vec3 normal = faces_[face].normal;
    const Vec3 origin = vertices_[outer.front()].position;
    const Vec3 helper = std::abs(normal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 1.0, 0.0);
    const Vec3 u = glm::normalize(glm::cross(helper, normal));
    const Vec3 v = glm::cross(normal, u);
    const auto project = [&](const Vec3& point) {
        const Vec3 relative = point - origin;
        return glm::dvec2(glm::dot(relative, u), glm::dot(relative, v));
    };

    std::vector<glm::dvec2> outer2;
    outer2.reserve(outer.size());
    for (int vertex : outer) outer2.push_back(project(vertices_[vertex].position));

    const std::vector<std::vector<int>> existingLoops = faceLoops(face);
    std::vector<std::vector<glm::dvec2>> holes2;
    for (std::size_t hi = 1; hi < existingLoops.size(); ++hi) {
        const std::vector<int>& hole = existingLoops[hi];
        std::vector<glm::dvec2> flat;
        flat.reserve(hole.size());
        for (int vertex : hole) flat.push_back(project(vertices_[vertex].position));
        holes2.push_back(std::move(flat));
    }

    // Drop duplicate corners (a welded loop can arrive with them) before
    // validating the new boundary.
    std::vector<Vec3> cleaned;
    cleaned.reserve(innerLoop.size());
    for (const Vec3& point : innerLoop) {
        if (cleaned.empty() || glm::distance(cleaned.back(), point) > kWeldTolerance)
            cleaned.push_back(point);
    }
    while (cleaned.size() > 1 &&
           glm::distance(cleaned.front(), cleaned.back()) <= kWeldTolerance)
        cleaned.pop_back();
    if (cleaned.size() < 3) return -1;

    std::vector<glm::dvec2> inner2;
    inner2.reserve(cleaned.size());
    for (const Vec3& point : cleaned) {
        if (std::abs(glm::dot(point - origin, normal)) > kPlaneTolerance) return -1;
        inner2.push_back(project(point));
    }
    if (!simplePolygon2(inner2)) return -1;
    if (polygonArea2(inner2) < 0.0) {
        std::reverse(cleaned.begin(), cleaned.end());
        std::reverse(inner2.begin(), inner2.end());
    }

    // The new boundary has to be strictly inside the face region: inside the
    // outer loop, outside every existing hole, and touching neither.
    for (const glm::dvec2& point : inner2) {
        if (!pointInPolygon2(outer2, point)) return -1;
        for (std::size_t i = 0; i < outer2.size(); ++i) {
            if (pointOnSegment2(outer2[i], outer2[(i + 1) % outer2.size()], point, kGeometryEpsilon))
                return -1;
        }
    }
    for (const std::vector<glm::dvec2>& hole : holes2) {
        for (const glm::dvec2& point : inner2) {
            if (pointInPolygon2(hole, point)) return -1;
            for (std::size_t i = 0; i < hole.size(); ++i) {
                if (pointOnSegment2(hole[i], hole[(i + 1) % hole.size()], point, kGeometryEpsilon))
                    return -1;
            }
        }
        for (const glm::dvec2& point : hole) {
            if (pointInPolygon2(inner2, point)) return -1;
        }
    }

    for (std::size_t i = 0; i < inner2.size(); ++i) {
        for (std::size_t j = 0; j < outer2.size(); ++j) {
            if (segmentsTouch2(inner2[i], inner2[(i + 1) % inner2.size()], outer2[j],
                               outer2[(j + 1) % outer2.size()]))
                return -1;
        }
        for (const std::vector<glm::dvec2>& hole : holes2) {
            for (std::size_t j = 0; j < hole.size(); ++j) {
                if (segmentsTouch2(inner2[i], inner2[(i + 1) % inner2.size()], hole[j],
                                   hole[(j + 1) % hole.size()]))
                    return -1;
            }
        }
    }

    // Weld the new boundary. Refuse a boundary that lands on an existing corner
    // of this face; touching needs a split at the touch point, not a hole.
    const std::size_t vertexMark = vertices_.size();
    const int faceIdMark = nextFaceId_;
    std::vector<int> inner;
    inner.reserve(cleaned.size());
    for (const Vec3& point : cleaned) {
        const int vertex = addVertexWelded(point);
        if (std::find(outer.begin(), outer.end(), vertex) != outer.end()) {
            vertices_.resize(vertexMark);
            rebuildSpatialHash();
            return -1;
        }
        for (std::size_t hi = 1; hi < existingLoops.size(); ++hi) {
            const std::vector<int>& hole = existingLoops[hi];
            if (std::find(hole.begin(), hole.end(), vertex) != hole.end()) {
                vertices_.resize(vertexMark);
                rebuildSpatialHash();
                return -1;
            }
        }
        if (std::find(inner.begin(), inner.end(), vertex) != inner.end()) {
            vertices_.resize(vertexMark);
            rebuildSpatialHash();
            return -1;
        }
        inner.push_back(vertex);
    }

    // The ring keeps its outer loop and gains the new inner boundary. The new
    // face fills that boundary, so the plane is still covered exactly once.
    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes;
    holes.reserve(loops.size() + 1);
    for (int other = 0; other < faceCount(); ++other) {
        std::vector<std::vector<int>> all = faceLoops(other);
        if (!all.empty()) all.erase(all.begin());
        holes.push_back(std::move(all));
    }

    std::vector<int> innerHole = inner;
    std::reverse(innerHole.begin(), innerHole.end());
    holes[static_cast<std::size_t>(face)].push_back(std::move(innerHole));

    std::vector<int> faceIds;
    faceIds.reserve(faces_.size() + 1);
    for (const Face& existing : faces_) faceIds.push_back(existing.id);

    const int innerFace = faceCount();
    loops.push_back(inner);
    holes.push_back({});
    faceIds.push_back(nextFaceId_++);

    if (!rebuildFromLoops(loops, faceIds, &holes, hasNonManifoldEdges())) {
        // A failed rebuild must not leave the boundary vertices behind.
        vertices_.resize(vertexMark);
        nextFaceId_ = faceIdMark;
        rebuildSpatialHash();
        return -1;
    }
    return innerFace;
}

int Mesh::fillOpening(int face, int hole)
{
    if (face < 0 || face >= faceCount()) return -1;
    const std::vector<std::vector<int>> loopsOfFace = faceLoops(face);
    const int loopIndex = hole + 1;
    if (hole < 0 || loopIndex >= static_cast<int>(loopsOfFace.size())) return -1;
    const std::vector<int> opening = loopsOfFace[static_cast<std::size_t>(loopIndex)];
    if (opening.size() < 3) return -1;

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes;
    holes.reserve(loops.size() + 1);
    for (int other = 0; other < faceCount(); ++other) {
        std::vector<std::vector<int>> all = faceLoops(other);
        if (!all.empty()) all.erase(all.begin());
        holes.push_back(std::move(all));
    }
    // The opening stops being an opening of `face`. Leaving it on both faces
    // would put two faces on one edge, which no construction can accept.
    holes[static_cast<std::size_t>(face)].erase(
        holes[static_cast<std::size_t>(face)].begin() + hole);

    std::vector<int> faceIds;
    faceIds.reserve(faces_.size() + 1);
    for (const Face& existing : faces_) faceIds.push_back(existing.id);

    const int cap = faceCount();
    const int capId = nextFaceId_++;
    loops.push_back(opening);
    holes.push_back({});
    faceIds.push_back(capId);

    // The opening cycle winds against its face, which is the direction its
    // neighbours behind the opening already use. The opposite winding is free
    // when nothing stands behind the opening, so try it before refusing.
    if (!rebuildFromLoops(loops, faceIds, &holes, hasNonManifoldEdges())) {
        loops[static_cast<std::size_t>(cap)] = std::vector<int>(opening.rbegin(), opening.rend());
        if (!rebuildFromLoops(loops, faceIds, &holes, hasNonManifoldEdges())) return -1;
    }
    return cap;
}

int Mesh::fillRim(const std::vector<int>& rim)
{
    std::vector<int> loop;
    loop.reserve(rim.size());
    for (int vertex : rim) {
        if (vertex < 0 || vertex >= vertexCount()) return -1;
        if (!loop.empty() && loop.back() == vertex) continue;
        loop.push_back(vertex);
    }
    while (loop.size() > 1 && loop.front() == loop.back()) loop.pop_back();
    if (loop.size() < 3) return -1;

    std::vector<Vec3> positions;
    positions.reserve(loop.size());
    for (int vertex : loop) positions.push_back(vertices_[vertex].position);

    std::vector<std::vector<int>> pieces{loop};
    if (loopOutOfPlane(positions) > kRimPlanarTolerance) {
        // The chord with the flattest halves wins: on a profile step that is the
        // edge along the step, which leaves the two surfaces that really are
        // there. The split is only taken when it clearly improves on one face,
        // so a rim with rounding noise stays one face and gains no seam.
        const std::size_t count = loop.size();
        double bestScore = std::numeric_limits<double>::infinity();
        std::size_t bestFrom = 0;
        std::size_t bestTo = 0;
        for (std::size_t from = 0; from < count; ++from) {
            for (std::size_t to = from + 2; to < count; ++to) {
                if (from == 0 && to == count - 1) continue;
                std::vector<Vec3> first(positions.begin() + static_cast<std::ptrdiff_t>(from),
                                        positions.begin() + static_cast<std::ptrdiff_t>(to) + 1);
                std::vector<Vec3> second(positions.begin() + static_cast<std::ptrdiff_t>(to),
                                         positions.end());
                second.insert(second.end(), positions.begin(),
                              positions.begin() + static_cast<std::ptrdiff_t>(from) + 1);
                if (first.size() < 3 || second.size() < 3) continue;
                const double score = std::max(loopOutOfPlane(first), loopOutOfPlane(second));
                if (score < bestScore) {
                    bestScore = score;
                    bestFrom = from;
                    bestTo = to;
                }
            }
        }
        if (bestScore <= loopOutOfPlane(positions) * 0.5) {
            std::vector<int> first(loop.begin() + static_cast<std::ptrdiff_t>(bestFrom),
                                   loop.begin() + static_cast<std::ptrdiff_t>(bestTo) + 1);
            std::vector<int> second(loop.begin() + static_cast<std::ptrdiff_t>(bestTo),
                                    loop.end());
            second.insert(second.end(), loop.begin(),
                          loop.begin() + static_cast<std::ptrdiff_t>(bestFrom) + 1);
            pieces = {std::move(first), std::move(second)};
        }
    }

    // Every piece or none: closing an opening is one edit, and a half-closed
    // rim would be worse than the opening.
    Mesh trial = *this;
    for (const std::vector<int>& piece : pieces) {
        if (trial.addFace(piece) >= 0) continue;
        const std::vector<int> reversed(piece.rbegin(), piece.rend());
        if (trial.addFace(reversed) >= 0) continue;
        return -1;
    }
    promoteDeltaToFullFallback();
    *this = std::move(trial);
    return static_cast<int>(pieces.size());
}

int Mesh::splitFaceBesideOpening(int face, const std::vector<Vec3>& polygon)
{
    if (face < 0 || face >= faceCount()) return -1;
    if (polygon.size() < 3) return -1;

    const std::vector<std::vector<int>> faceLoops3 = faceLoops(face);
    if (faceLoops3.size() < 2 || faceLoops3.front().size() < 3) return -2;

    const Vec3 normal = faces_[face].normal;
    const Vec3 origin = vertices_[faceLoops3.front().front()].position;
    const Vec3 helper =
        std::abs(normal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 1.0, 0.0);
    const Vec3 u = glm::normalize(glm::cross(helper, normal));
    const Vec3 v = glm::cross(normal, u);
    const auto project = [&](const Vec3& point) {
        const Vec3 relative = point - origin;
        return glm::dvec2(glm::dot(relative, u), glm::dot(relative, v));
    };
    const auto unproject = [&](const glm::dvec2& point) {
        return origin + u * point.x + v * point.y;
    };

    std::vector<Vec3> cleaned;
    cleaned.reserve(polygon.size());
    for (const Vec3& point : polygon) {
        if (std::abs(glm::dot(point - origin, normal)) > kPlaneTolerance) return -2;
        if (cleaned.empty() || glm::distance(cleaned.back(), point) > kWeldTolerance)
            cleaned.push_back(point);
    }
    while (cleaned.size() > 1 &&
           glm::distance(cleaned.front(), cleaned.back()) <= kWeldTolerance)
        cleaned.pop_back();
    if (cleaned.size() < 3) return -1;

    std::vector<glm::dvec2> shape;
    shape.reserve(cleaned.size());
    for (const Vec3& point : cleaned) shape.push_back(project(point));
    if (!simplePolygon2(shape)) return -1;
    if (polygonArea2(shape) < 0.0) std::reverse(shape.begin(), shape.end());

    std::vector<std::vector<glm::dvec2>> face2;
    for (const std::vector<int>& loop : faceLoops3) {
        std::vector<glm::dvec2> flat;
        flat.reserve(loop.size());
        for (int index : loop) flat.push_back(project(vertices_[index].position));
        face2.push_back(std::move(flat));
    }
    const std::vector<glm::dvec2>& outer = face2.front();

    for (const glm::dvec2& point : shape) {
        if (!pointInPolygon2(outer, point)) return -2;
        for (std::size_t i = 0; i < outer.size(); ++i) {
            if (pointOnSegment2(outer[i], outer[(i + 1) % outer.size()], point, kGeometryEpsilon))
                return -2;
        }
    }

    const auto properlyCrosses = [](const glm::dvec2& a, const glm::dvec2& b,
                                    const glm::dvec2& c, const glm::dvec2& d) {
        const double o1 = cross2(b - a, c - a);
        const double o2 = cross2(b - a, d - a);
        const double o3 = cross2(d - c, a - c);
        const double o4 = cross2(d - c, b - c);
        return ((o1 > kOrientationEpsilon && o2 < -kOrientationEpsilon) || (o1 < -kOrientationEpsilon && o2 > kOrientationEpsilon)) &&
               ((o3 > kOrientationEpsilon && o4 < -kOrientationEpsilon) || (o3 < -kOrientationEpsilon && o4 > kOrientationEpsilon));
    };

    std::vector<int> touched;
    for (std::size_t hi = 1; hi < face2.size(); ++hi) {
        const std::vector<glm::dvec2>& hole = face2[hi];
        bool touches = false;
        bool overlaps = false;
        for (const glm::dvec2& point : shape) {
            bool onEdge = false;
            for (std::size_t i = 0; i < hole.size(); ++i) {
                if (pointOnSegment2(hole[i], hole[(i + 1) % hole.size()], point, kGeometryEpsilon)) {
                    onEdge = true;
                    break;
                }
            }
            if (onEdge)
                touches = true;
            else if (pointInPolygon2(hole, point))
                overlaps = true;
        }
        for (const glm::dvec2& point : hole) {
            bool onEdge = false;
            for (std::size_t i = 0; i < shape.size(); ++i) {
                if (pointOnSegment2(shape[i], shape[(i + 1) % shape.size()], point, kGeometryEpsilon)) {
                    onEdge = true;
                    break;
                }
            }
            if (onEdge)
                touches = true;
            else if (pointInPolygon2(shape, point))
                overlaps = true;
        }
        for (std::size_t i = 0; i < shape.size() && !overlaps; ++i) {
            for (std::size_t j = 0; j < hole.size(); ++j) {
                if (properlyCrosses(shape[i], shape[(i + 1) % shape.size()], hole[j],
                                    hole[(j + 1) % hole.size()]))
                    overlaps = true;
                if (segmentsTouch2(shape[i], shape[(i + 1) % shape.size()], hole[j],
                                   hole[(j + 1) % hole.size()]))
                    touches = true;
            }
        }
        if (overlaps) return -1;
        if (touches) touched.push_back(static_cast<int>(hi));
    }
    if (touched.empty()) return -2;

    // Build the union boundary of the touched openings and the shape, and the
    // shape's own boundary split at the opening corners it runs along. The
    // touching loops share a boundary (not just a point), so cancelling the
    // opposite directed segments leaves the union outline.
    std::vector<std::vector<glm::dvec2>> loops2d;
    for (int hi : touched) {
        std::vector<glm::dvec2> flat = face2[static_cast<std::size_t>(hi)];
        if (polygonArea2(flat) < 0.0) std::reverse(flat.begin(), flat.end());
        loops2d.push_back(std::move(flat));
    }
    loops2d.push_back(shape);

    std::vector<glm::dvec2> allPoints;
    for (const std::vector<glm::dvec2>& loop : loops2d)
        for (const glm::dvec2& point : loop) allPoints.push_back(point);
    const auto pointId = [&allPoints](const glm::dvec2& point) {
        for (std::size_t i = 0; i < allPoints.size(); ++i)
            if (glm::distance(allPoints[i], point) <= kPlaneTolerance) return static_cast<int>(i);
        allPoints.push_back(point);
        return static_cast<int>(allPoints.size()) - 1;
    };

    std::map<std::pair<int, int>, int> directedCount;
    for (const std::vector<glm::dvec2>& loop : loops2d) {
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const glm::dvec2& a = loop[i];
            const glm::dvec2& b = loop[(i + 1) % loop.size()];
            const glm::dvec2 ab = b - a;
            const double length2 = glm::dot(ab, ab);
            if (length2 <= 1e-20) continue;
            std::vector<std::pair<double, int>> cuts;
            cuts.emplace_back(0.0, pointId(a));
            cuts.emplace_back(1.0, pointId(b));
            for (std::size_t pi = 0; pi < allPoints.size(); ++pi) {
                if (!pointOnSegment2(a, b, allPoints[pi], kPlaneTolerance)) continue;
                const double t = glm::dot(allPoints[pi] - a, ab) / length2;
                if (t <= kGeometryEpsilon || t >= 1.0 - kGeometryEpsilon) continue;
                cuts.emplace_back(t, static_cast<int>(pi));
            }
            std::sort(cuts.begin(), cuts.end(), [](const auto& left, const auto& right) {
                return left.first < right.first;
            });
            for (std::size_t ci = 0; ci + 1 < cuts.size(); ++ci) {
                if (cuts[ci].second == cuts[ci + 1].second) continue;
                ++directedCount[{cuts[ci].second, cuts[ci + 1].second}];
            }
        }
    }
    for (auto it = directedCount.begin(); it != directedCount.end();) {
        const auto reverse = directedCount.find({it->first.second, it->first.first});
        if (reverse != directedCount.end()) {
            const int cancel = std::min(it->second, reverse->second);
            it->second -= cancel;
            reverse->second -= cancel;
        }
        if (it->second == 0) it = directedCount.erase(it);
        else ++it;
    }
    std::vector<std::pair<int, int>> outlineEdges;
    for (const auto& [edge, count] : directedCount)
        for (int n = 0; n < count; ++n) outlineEdges.push_back(edge);
    if (outlineEdges.size() < 3) return -1;

    std::map<int, std::vector<int>> outgoing;
    for (const auto& edge : outlineEdges) outgoing[edge.first].push_back(edge.second);
    const auto turnScore = [&allPoints](int previous, int current, int next) {
        const glm::dvec2 incoming = allPoints[current] - allPoints[previous];
        const glm::dvec2 outgoingDir = allPoints[next] - allPoints[current];
        return std::atan2(cross2(incoming, outgoingDir), glm::dot(incoming, outgoingDir));
    };
    std::vector<std::vector<int>> cycles;
    std::set<std::pair<int, int>> used;
    for (const auto& edge : outlineEdges) {
        if (used.count(edge)) continue;
        std::vector<int> cycle;
        int startA = edge.first;
        int a = edge.first;
        int b = edge.second;
        for (std::size_t guard = 0; guard <= outlineEdges.size() + 2; ++guard) {
            if (used.count({a, b})) break;
            used.insert({a, b});
            cycle.push_back(a);
            if (b == startA) break;
            const auto found = outgoing.find(b);
            if (found == outgoing.end()) break;
            int next = -1;
            for (int candidate : found->second) {
                if (used.count({b, candidate})) continue;
                if (next < 0 || turnScore(a, b, candidate) > turnScore(a, b, next))
                    next = candidate;
            }
            if (next < 0) break;
            a = b;
            b = next;
        }
        if (cycle.size() >= 3) cycles.push_back(std::move(cycle));
    }
    if (cycles.empty()) return -1;
    std::size_t outlineIndex = 0;
    double outlineArea = 0.0;
    for (std::size_t ci = 0; ci < cycles.size(); ++ci) {
        std::vector<glm::dvec2> flat;
        flat.reserve(cycles[ci].size());
        for (int index : cycles[ci]) flat.push_back(allPoints[static_cast<std::size_t>(index)]);
        const double area = polygonArea2(flat);
        if (std::abs(area) > std::abs(outlineArea)) {
            outlineArea = area;
            outlineIndex = ci;
        }
    }
    std::vector<glm::dvec2> outline;
    for (int index : cycles[outlineIndex])
        outline.push_back(allPoints[static_cast<std::size_t>(index)]);
    if (outline.size() < 3) return -1;

    // The shape face carries every opening corner that lies on its boundary.
    std::vector<glm::dvec2> shapeLoop;
    for (std::size_t i = 0; i < shape.size(); ++i) {
        const glm::dvec2& a = shape[i];
        const glm::dvec2& b = shape[(i + 1) % shape.size()];
        const glm::dvec2 ab = b - a;
        const double length2 = glm::dot(ab, ab);
        if (length2 <= 1e-20) continue;
        std::vector<std::pair<double, glm::dvec2>> cuts;
        cuts.emplace_back(0.0, a);
        cuts.emplace_back(1.0, b);
        for (const glm::dvec2& point : allPoints) {
            if (!pointOnSegment2(a, b, point, kPlaneTolerance)) continue;
            const double t = glm::dot(point - a, ab) / length2;
            if (t <= kGeometryEpsilon || t >= 1.0 - kGeometryEpsilon) continue;
            cuts.emplace_back(t, point);
        }
        std::sort(cuts.begin(), cuts.end(), [](const auto& left, const auto& right) {
            return left.first < right.first;
        });
        for (std::size_t ci = 0; ci + 1 < cuts.size(); ++ci) {
            if (shapeLoop.empty() ||
                glm::distance(shapeLoop.back(), cuts[ci].second) > kPlaneTolerance)
                shapeLoop.push_back(cuts[ci].second);
        }
    }
    while (shapeLoop.size() > 1 && glm::distance(shapeLoop.front(), shapeLoop.back()) <= kPlaneTolerance)
        shapeLoop.pop_back();
    if (shapeLoop.size() < 3) return -1;

    struct Reuse {
        glm::dvec2 point;
        int vertex;
    };
    std::vector<Reuse> reuse;
    for (const std::vector<int>& loop : faceLoops3) {
        for (int vertex : loop)
            reuse.push_back({project(vertices_[vertex].position), vertex});
    }
    const int vertexMark = static_cast<int>(vertices_.size());
    const auto vertexFor = [&](const glm::dvec2& point) {
        for (const Reuse& entry : reuse)
            if (glm::distance(entry.point, point) <= kGeometryEpsilon) return entry.vertex;
        return addVertexWelded(unproject(point));
    };

    const auto toLoop = [&](const std::vector<glm::dvec2>& flat) {
        std::vector<int> loop;
        for (const glm::dvec2& point : flat) {
            const int vertex = vertexFor(point);
            if (loop.empty() || loop.back() != vertex) loop.push_back(vertex);
        }
        while (loop.size() > 1 && loop.front() == loop.back()) loop.pop_back();
        return loop;
    };

    const bool hadColor = hasFaceColor(face);
    const Vec3 color = hadColor ? faceColor(face) : Vec3(0.0);
    const int originalId = faces_[face].id;

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes;
    holes.reserve(faces_.size() + 1);
    for (int other = 0; other < faceCount(); ++other) {
        std::vector<std::vector<int>> all = faceLoops(other);
        if (!all.empty()) all.erase(all.begin());
        holes.push_back(std::move(all));
    }
    loops.erase(loops.begin() + face);
    holes.erase(holes.begin() + face);

    std::vector<int> faceIds;
    faceIds.reserve(faces_.size() + 1);
    for (int other = 0; other < faceCount(); ++other) {
        if (other != face) faceIds.push_back(faces_[other].id);
    }

    const int ringIndex = static_cast<int>(loops.size());
    loops.push_back(faceLoop(face));
    std::vector<std::vector<int>> ringHoles;
    for (std::size_t hi = 1; hi < face2.size(); ++hi) {
        if (std::find(touched.begin(), touched.end(), static_cast<int>(hi)) != touched.end())
            continue;
        ringHoles.push_back(faceLoops3[hi]);
    }
    ringHoles.push_back(toLoop(outline));
    holes.push_back(std::move(ringHoles));
    faceIds.push_back(originalId);

    const int shapeIndex = static_cast<int>(loops.size());
    loops.push_back(toLoop(shapeLoop));
    holes.push_back({});
    faceIds.push_back(nextFaceId_++);
    (void)ringIndex;

    if (loops[shapeIndex].size() < 3) {
        vertices_.resize(static_cast<std::size_t>(vertexMark));
        nextFaceId_--;
        rebuildSpatialHash();
        return -1;
    }
    if (!rebuildFromLoops(loops, faceIds, &holes, hasNonManifoldEdges())) {
        vertices_.resize(static_cast<std::size_t>(vertexMark));
        nextFaceId_--;
        rebuildSpatialHash();
        return -1;
    }
    if (hadColor) setFaceColor(shapeIndex, color);
    return shapeIndex;
}

int Mesh::splitFaceByPolygon(int face, const std::vector<Vec3>& polygon,
                             bool allowTemporaryFreeEdges)
{
    WB_PROFILE_SCOPE("Mesh::splitFaceByPolygon");
    if (face < 0 || face >= faceCount()) return -1;
    if (polygon.size() < 3) return -1;

    const std::vector<std::vector<int>> faceLoops3 = faceLoops(face);
    if (faceLoops3.empty() || faceLoops3.front().size() < 3) return -1;

    const Vec3 normal = faces_[face].normal;
    const Vec3 origin = vertices_[faceLoops3.front().front()].position;
    const Vec3 helper =
        std::abs(normal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 1.0, 0.0);
    const Vec3 u = glm::normalize(glm::cross(helper, normal));
    const Vec3 v = glm::cross(normal, u);
    const auto project = [&](const Vec3& point) {
        const Vec3 relative = point - origin;
        return glm::dvec2(glm::dot(relative, u), glm::dot(relative, v));
    };
    const auto unproject = [&](const glm::dvec2& point) {
        return origin + u * point.x + v * point.y;
    };

    std::vector<Vec3> cleaned;
    cleaned.reserve(polygon.size());
    for (const Vec3& point : polygon) {
        if (std::abs(glm::dot(point - origin, normal)) > kPlaneTolerance) return -1;
        if (cleaned.empty() || glm::distance(cleaned.back(), point) > kWeldTolerance)
            cleaned.push_back(point);
    }
    while (cleaned.size() > 1 &&
           glm::distance(cleaned.front(), cleaned.back()) <= kWeldTolerance)
        cleaned.pop_back();
    if (cleaned.size() < 3) return -1;

    std::vector<glm::dvec2> shape2;
    shape2.reserve(cleaned.size());
    for (const Vec3& point : cleaned) shape2.push_back(project(point));
    if (!simplePolygon2(shape2)) return -1;

    std::vector<std::vector<glm::dvec2>> face2;
    for (const std::vector<int>& loop : faceLoops3) {
        std::vector<glm::dvec2> flat;
        flat.reserve(loop.size());
        for (int index : loop) flat.push_back(project(vertices_[index].position));
        face2.push_back(std::move(flat));
    }
    if (face2.size() > 1) {
        const int beside = splitFaceBesideOpening(face, polygon);
        if (beside != -2) return beside;
    }

    // An opening that the drawn shape stays clear of is an island in the planar
    // arrangement: the face outline and the shape divide the plane into cells
    // without it, and the opening is reattached to whichever cell contains it
    // once the cells are known. Keeping the island in the graph would make the
    // graph disconnected and refuse a perfectly good split.
    bool separateOpenings = false;
    if (face2.size() > 1) {
        separateOpenings = true;
        for (std::size_t hi = 1; hi < face2.size() && separateOpenings; ++hi) {
            const std::vector<glm::dvec2>& hole = face2[hi];
            for (const glm::dvec2& point : shape2) {
                if (pointInPolygon2(hole, point)) {
                    separateOpenings = false;
                    break;
                }
                for (std::size_t i = 0; i < hole.size(); ++i) {
                    if (pointOnSegment2(hole[i], hole[(i + 1) % hole.size()], point, kGeometryEpsilon)) {
                        separateOpenings = false;
                        break;
                    }
                }
                if (!separateOpenings) break;
            }
            for (const glm::dvec2& point : hole) {
                if (!separateOpenings) break;
                if (pointInPolygon2(shape2, point)) {
                    separateOpenings = false;
                    break;
                }
                for (std::size_t i = 0; i < shape2.size(); ++i) {
                    if (pointOnSegment2(shape2[i], shape2[(i + 1) % shape2.size()], point,
                                        kGeometryEpsilon)) {
                        separateOpenings = false;
                        break;
                    }
                }
            }
            for (std::size_t i = 0; i < shape2.size() && separateOpenings; ++i) {
                for (std::size_t j = 0; j < hole.size(); ++j) {
                    if (segmentsTouch2(shape2[i], shape2[(i + 1) % shape2.size()], hole[j],
                                       hole[(j + 1) % hole.size()])) {
                        separateOpenings = false;
                        break;
                    }
                }
            }
        }
    }
    std::vector<std::vector<int>> openingVerts;
    if (separateOpenings) {
        for (std::size_t hi = 1; hi < faceLoops3.size(); ++hi)
            openingVerts.push_back(faceLoops3[hi]);
    }

    // Planar arrangement: face boundaries plus the drawn polygon, split at every
    // intersection. The bounded cells of this graph are the pieces the plane
    // divides into; keeping those inside the face or the polygon yields the
    // union with no overlap.
    std::vector<glm::dvec2> points;
    const auto addPoint = [&points](const glm::dvec2& point) {
        for (std::size_t i = 0; i < points.size(); ++i) {
            if (glm::distance(points[i], point) <= kPlaneTolerance) return static_cast<int>(i);
        }
        points.push_back(point);
        return static_cast<int>(points.size()) - 1;
    };

    struct SourceSegment {
        int a = -1;
        int b = -1;
    };
    std::vector<SourceSegment> segments;
    const auto addLoop = [&](const std::vector<glm::dvec2>& loop) {
        std::vector<int> ids;
        ids.reserve(loop.size());
        for (const glm::dvec2& point : loop) ids.push_back(addPoint(point));
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const int a = ids[i];
            const int b = ids[(i + 1) % ids.size()];
            if (a != b) segments.push_back({a, b});
        }
    };
    if (separateOpenings) {
        addLoop(face2.front());
    } else {
        for (const std::vector<glm::dvec2>& loop : face2) addLoop(loop);
    }
    const std::size_t faceSegmentCount = segments.size();
    addLoop(shape2);

    std::vector<std::vector<double>> splits(segments.size());
    for (std::vector<double>& list : splits) {
        list.push_back(0.0);
        list.push_back(1.0);
    }

    constexpr double kPlanarEpsilon = kOrientationEpsilon;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        const glm::dvec2 a = points[static_cast<std::size_t>(segments[i].a)];
        const glm::dvec2 b = points[static_cast<std::size_t>(segments[i].b)];
        const glm::dvec2 r = b - a;
        for (std::size_t j = i + 1; j < segments.size(); ++j) {
            const glm::dvec2 c = points[static_cast<std::size_t>(segments[j].a)];
            const glm::dvec2 d = points[static_cast<std::size_t>(segments[j].b)];
            const glm::dvec2 s = d - c;
            const double denominator = cross2(r, s);
            const glm::dvec2 offset = c - a;

            if (std::abs(denominator) > kPlanarEpsilon) {
                const double t = cross2(offset, s) / denominator;
                const double w = cross2(offset, r) / denominator;
                if (t >= -kGeometryEpsilon && t <= 1.0 + kGeometryEpsilon && w >= -kGeometryEpsilon && w <= 1.0 + kGeometryEpsilon) {
                    splits[i].push_back(std::clamp(t, 0.0, 1.0));
                    splits[j].push_back(std::clamp(w, 0.0, 1.0));
                }
                continue;
            }

            // Parallel and collinear: each segment's endpoints split the other
            // where they fall inside it.
            if (std::abs(cross2(offset, r)) > kGeometryEpsilon) continue;
            const double rr = glm::dot(r, r);
            const double ss = glm::dot(s, s);
            if (rr <= kPlanarEpsilon || ss <= kPlanarEpsilon) continue;
            for (const glm::dvec2& point : {c, d}) {
                const double t = glm::dot(point - a, r) / rr;
                if (t > kGeometryEpsilon && t < 1.0 - kGeometryEpsilon) splits[i].push_back(t);
            }
            for (const glm::dvec2& point : {a, b}) {
                const double w = glm::dot(point - c, s) / ss;
                if (w > kGeometryEpsilon && w < 1.0 - kGeometryEpsilon) splits[j].push_back(w);
            }
        }
    }

    std::set<std::pair<int, int>> undirectedEdges;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        std::vector<double>& list = splits[i];
        std::sort(list.begin(), list.end());
        std::vector<double> unique;
        for (double value : list) {
            if (unique.empty() || std::abs(value - unique.back()) > kPlaneTolerance)
                unique.push_back(value);
        }

        const glm::dvec2 a = points[static_cast<std::size_t>(segments[i].a)];
        const glm::dvec2 b = points[static_cast<std::size_t>(segments[i].b)];
        int previous = -1;
        for (double value : unique) {
            const int point = addPoint(a + (b - a) * value);
            if (previous >= 0 && previous != point)
                undirectedEdges.emplace(std::min(previous, point), std::max(previous, point));
            previous = point;
        }
    }

    // Vertices this split puts in the middle of an edge the face shares with a
    // neighbour. The neighbour keeps its long edge unless it is told about the
    // new point, which leaves a T-junction: the two faces stop meeting along
    // the same edges and the solid is no longer watertight, while every
    // structural check still passes. Remember them here, while the boundary
    // edges are known, and split those edges once the face is rebuilt.
    struct Stitch {
        int fromId = -1;
        int toId = -1;
        Vec3 position{0.0};
    };
    std::vector<Stitch> stitches;
    {
        std::size_t segment = 0;
        for (std::size_t li = 0; li < faceLoops3.size(); ++li) {
            const std::vector<int>& cycle = faceLoops3[li];
            for (std::size_t i = 0; i < cycle.size() && segment < faceSegmentCount; ++i) {
                const int from = cycle[i];
                const int to = cycle[(i + 1) % cycle.size()];
                const std::vector<double>& cuts = splits[segment++];

                const auto slot = edgeSlots_.find({std::min(from, to), std::max(from, to)});
                if (slot == edgeSlots_.end() || slot->second[0] < 0 || slot->second[1] < 0)
                    continue;  // a border edge has no second face to keep in step

                const Vec3 a = vertices_[from].position;
                const Vec3 b = vertices_[to].position;
                for (double value : cuts) {
                    if (value <= kGeometryEpsilon || value >= 1.0 - kGeometryEpsilon) continue;
                    stitches.push_back({vertices_[from].id, vertices_[to].id,
                                        a + (b - a) * value});
                }
            }
        }
    }

    const int pointCount = static_cast<int>(points.size());
    std::vector<std::vector<int>> adjacency(static_cast<std::size_t>(pointCount));
    for (const auto& edge : undirectedEdges) {
        adjacency[static_cast<std::size_t>(edge.first)].push_back(edge.second);
        adjacency[static_cast<std::size_t>(edge.second)].push_back(edge.first);
    }

    // Disconnected loops (a polygon wholly inside the face, or wholly outside
    // it) do not divide the plane into shared cells: walking them separately
    // would count the same area twice. Only a connected arrangement is a valid
    // union. The containment case is handled by splitFaceByInnerLoop instead.
    {
        std::vector<char> reached(static_cast<std::size_t>(pointCount), 0);
        std::vector<int> stack;
        if (pointCount > 0) {
            stack.push_back(0);
            reached[0] = 1;
        }
        while (!stack.empty()) {
            const int vertex = stack.back();
            stack.pop_back();
            for (int next : adjacency[static_cast<std::size_t>(vertex)]) {
                if (reached[static_cast<std::size_t>(next)]) continue;
                reached[static_cast<std::size_t>(next)] = 1;
                stack.push_back(next);
            }
        }
        for (char value : reached)
            if (!value) return -1;
    }
    // Sort by angle at each vertex; the comparator needs the vertex position.
    for (int vertex = 0; vertex < pointCount; ++vertex) {
        const glm::dvec2 center = points[static_cast<std::size_t>(vertex)];
        std::sort(adjacency[static_cast<std::size_t>(vertex)].begin(),
                  adjacency[static_cast<std::size_t>(vertex)].end(),
                  [&](int left, int right) {
                      const glm::dvec2 dl = points[static_cast<std::size_t>(left)] - center;
                      const glm::dvec2 dr = points[static_cast<std::size_t>(right)] - center;
                      return std::atan2(dl.y, dl.x) < std::atan2(dr.y, dr.x);
                  });
    }

    std::unordered_set<long long> traversed;
    const auto edgeKey = [pointCount](int a, int b) {
        return static_cast<long long>(a) * pointCount + b;
    };

    std::vector<std::vector<int>> cells;
    for (int startA = 0; startA < pointCount; ++startA) {
        for (int startB : adjacency[static_cast<std::size_t>(startA)]) {
            if (traversed.count(edgeKey(startA, startB))) continue;

            std::vector<int> cycle;
            int a = startA;
            int b = startB;
            bool closed = false;
            for (std::size_t guard = 0; guard <= undirectedEdges.size() * 2 + 4; ++guard) {
                if (traversed.count(edgeKey(a, b))) break;
                traversed.insert(edgeKey(a, b));
                cycle.push_back(a);

                const std::vector<int>& neighbours = adjacency[static_cast<std::size_t>(b)];
                auto it = std::find(neighbours.begin(), neighbours.end(), a);
                if (it == neighbours.end()) break;
                const std::size_t index = static_cast<std::size_t>(it - neighbours.begin());
                const int c = neighbours[(index + neighbours.size() - 1) % neighbours.size()];
                a = b;
                b = c;
                if (a == startA && b == startB) {
                    closed = true;
                    break;
                }
            }
            if (!closed || cycle.size() < 3) continue;

            std::vector<glm::dvec2> flat;
            flat.reserve(cycle.size());
            for (int index : cycle)
                flat.push_back(points[static_cast<std::size_t>(index)]);
            if (polygonArea2(flat) <= kOrientationEpsilon) continue;
            cells.push_back(std::move(cycle));
        }
    }

    const auto pointInFace = [&](const glm::dvec2& point) {
        if (!pointInPolygon2(face2.front(), point)) return false;
        if (separateOpenings) return true;
        for (std::size_t i = 1; i < face2.size(); ++i)
            if (pointInPolygon2(face2[i], point)) return false;
        return true;
    };

    // A cell outside this face but inside another coplanar face is already
    // covered there. Adding it here would stack two faces; when the drawing
    // spans several coplanar faces they are split one at a time and each keeps
    // only its own cells.
    const auto inOtherCoplanarFace = [&](const glm::dvec2& point) {
        for (int other = 0; other < faceCount(); ++other) {
            if (other == face) continue;
            if (glm::dot(faces_[other].normal, normal) < 1.0 - kParallelTolerance) continue;

            const std::vector<std::vector<int>> loops = faceLoops(other);
            if (loops.empty()) continue;
            if (std::abs(glm::dot(vertices_[loops.front().front()].position - origin,
                                   normal)) > kPlaneTolerance)
                continue;

            std::vector<std::vector<glm::dvec2>> flatLoops;
            flatLoops.reserve(loops.size());
            for (const std::vector<int>& loop : loops) {
                std::vector<glm::dvec2> flat;
                flat.reserve(loop.size());
                for (int index : loop) flat.push_back(project(vertices_[index].position));
                flatLoops.push_back(std::move(flat));
            }
            bool inside = pointInPolygon2(flatLoops.front(), point);
            for (std::size_t li = 1; li < flatLoops.size() && inside; ++li)
                if (pointInPolygon2(flatLoops[li], point)) inside = false;
            if (inside) return true;
        }
        return false;
    };

    struct KeptCell {
        std::vector<int> cycle;
        bool inFace = false;
        bool inShape = false;
        std::vector<int> openings;
    };
    std::vector<KeptCell> kept;
    for (const std::vector<int>& cycle : cells) {
        const glm::dvec2 first = points[static_cast<std::size_t>(cycle[0])];
        const glm::dvec2 second = points[static_cast<std::size_t>(cycle[1])];
        const glm::dvec2 edge = second - first;
        const double length = glm::length(edge);
        if (length <= kPlanarEpsilon) continue;
        const glm::dvec2 inward(-edge.y / length, edge.x / length);
        const glm::dvec2 probe = (first + second) * 0.5 + inward * kPlaneTolerance;

        // Keep every cell inside the face or inside the drawn shape. Where a
        // cell crosses a solid's edge the edge itself now carries a third face;
        // the rebuild below permits that non-manifold edge instead of cutting
        // the drawn shape at the edge.
        const bool inFace = pointInFace(probe);
        const bool inShape = pointInPolygon2(shape2, probe);
        if (inFace) {
            kept.push_back({cycle, true, inShape, {}});
        } else if (inShape && !inOtherCoplanarFace(probe)) {
            kept.push_back({cycle, false, true, {}});
        }
    }
    if (kept.empty()) return -1;

    if (separateOpenings) {
        for (std::size_t hi = 0; hi < openingVerts.size(); ++hi) {
            const glm::dvec2 sample = face2[hi + 1].front();
            bool attached = false;
            for (KeptCell& cell : kept) {
                if (!cell.inFace || cell.inShape) continue;
                std::vector<glm::dvec2> flat;
                flat.reserve(cell.cycle.size());
                for (int index : cell.cycle)
                    flat.push_back(points[static_cast<std::size_t>(index)]);
                if (!pointInPolygon2(flat, sample)) continue;
                cell.openings.push_back(static_cast<int>(hi));
                attached = true;
                break;
            }
            if (!attached) return -1;
        }
    }

    // The old face's identity stays on a piece of the old face that survives
    // the split. Prefer a piece outside the drawn polygon: a joint footprint
    // added for a cut becomes its own face and is then removed by the push,
    // while the board's remaining face must keep its id for selections, groups
    // and finishes.
    std::size_t anchor = kept.size();
    for (std::size_t i = 0; i < kept.size(); ++i) {
        if (kept[i].inFace && !kept[i].inShape) {
            anchor = i;
            break;
        }
    }
    if (anchor == kept.size()) {
        for (std::size_t i = 0; i < kept.size(); ++i) {
            if (kept[i].inFace) {
                anchor = i;
                break;
            }
        }
    }
    if (anchor != kept.size() && anchor != 0) std::swap(kept[0], kept[anchor]);

    const bool hadColor = hasFaceColor(face);
    const Vec3 color = hadColor ? faceColor(face) : Vec3(0.0);
    const int firstNewFace = faceCount();
    const int originalId = faces_[face].id;

    // The split is rebuilt from every loop the face carries. When that misses
    // an opening or a neighbour's edge, the rebuild can still look successful
    // while leaving another face with an unpaired edge, which tears a closed
    // solid open. Remember the mesh so a broken rebuild can be refused whole:
    // the caller then gets -1 and the model stays exactly as it was. Faces
    // other than the split one must never gain a free edge here; a valid
    // sheet's own border may already be free and is not counted against it.
    std::unordered_map<int, int> freeEdgesByFace;
    for (const HalfEdge& edge : halfEdges_) {
        if (edge.twin >= 0 || edge.face < 0 || edge.face >= faceCount()) continue;
        const int id = faces_[static_cast<std::size_t>(edge.face)].id;
        if (id != originalId) ++freeEdgesByFace[id];
    }
    // Only the topology has to come back on a refused split; the lookup maps
    // are rebuilt from it afterwards, which is cheaper than copying them on
    // every split.
    Mesh backup = copyWithoutIndices();
    const auto restore = [&]() {
        *this = std::move(backup);
        rebuildDerivedIndices();
    };

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes;
    holes.reserve(faces_.size() + kept.size());
    for (int other = 0; other < faceCount(); ++other) {
        std::vector<std::vector<int>> all = faceLoops(other);
        if (!all.empty()) all.erase(all.begin());
        holes.push_back(std::move(all));
    }

    loops.erase(loops.begin() + face);
    holes.erase(holes.begin() + face);

    std::vector<int> faceIds;
    faceIds.reserve(faces_.size() - 1 + kept.size());
    for (int other = 0; other < faceCount(); ++other) {
        if (other != face) faceIds.push_back(faces_[other].id);
    }

    // A face's own corners keep their identity through the split. A volume
    // standing on another face keeps a private copy of the rim it rests on, so
    // its boundary vertices sit exactly on the face below's vertices. Welding
    // the rebuilt boundary by position would hand those points the other
    // solid's vertices, and the cell would then claim an edge that face below
    // already owns; the rebuild refuses it. Reuse the face's vertices here and
    // weld only the points that are new to it.
    std::vector<int> pointVertex(points.size(), -1);
    for (const std::vector<int>& loop : faceLoops3) {
        for (int vertex : loop) {
            const glm::dvec2 projected = project(vertices_[vertex].position);
            for (std::size_t pi = 0; pi < points.size(); ++pi) {
                if (glm::distance(points[pi], projected) <= kGeometryEpsilon) {
                    pointVertex[pi] = vertex;
                    break;
                }
            }
        }
    }

    const std::size_t vertexMark = vertices_.size();
    for (std::size_t ci = 0; ci < kept.size(); ++ci) {
        std::vector<int> loop;
        loop.reserve(kept[ci].cycle.size());
        for (int index : kept[ci].cycle) {
            const int vertex = pointVertex[static_cast<std::size_t>(index)] >= 0
                                   ? pointVertex[static_cast<std::size_t>(index)]
                                   : addVertexWelded(
                                         unproject(points[static_cast<std::size_t>(index)]));
            if (loop.empty() || loop.back() != vertex) loop.push_back(vertex);
        }
        while (loop.size() > 1 && loop.front() == loop.back()) loop.pop_back();
        if (loop.size() < 3) {
            vertices_.resize(vertexMark);
            rebuildSpatialHash();
            return -1;
        }
        loops.push_back(std::move(loop));
        std::vector<std::vector<int>> cellHoles;
        cellHoles.reserve(kept[ci].openings.size());
        for (int opening : kept[ci].openings)
            cellHoles.push_back(openingVerts[static_cast<std::size_t>(opening)]);
        holes.push_back(std::move(cellHoles));
        faceIds.push_back(ci == 0 ? originalId : nextFaceId_++);
    }

    if (!rebuildFromLoops(loops, faceIds, &holes, true)) {
        vertices_.resize(vertexMark);
        rebuildSpatialHash();
        return -1;
    }

    // Every face on a boundary edge has to know about the new vertex, or the
    // wall across that edge keeps the old long segment: a T-junction that no
    // validation reports but that stops the solid being a closed surface.
    //
    // An edge can receive more than one vertex (a shape sharing two corners
    // with it), so group the points per edge and split what is left each time:
    // after the first split the original segment no longer exists.
    for (std::size_t i = 0; i < stitches.size(); ++i) {
        if (stitches[i].fromId < 0) continue;
        const int fromId = stitches[i].fromId;
        const int toId = stitches[i].toId;

        std::vector<Vec3> edgePoints;
        for (std::size_t j = i; j < stitches.size(); ++j) {
            if (stitches[j].fromId != fromId || stitches[j].toId != toId) continue;
            edgePoints.push_back(stitches[j].position);
            stitches[j].fromId = -1;  // handled with this group
        }

        int from = vertexIndexById(fromId);
        const int to = vertexIndexById(toId);
        if (from < 0 || to < 0) continue;

        const Vec3 start = vertices_[from].position;
        const Vec3 ab = vertices_[to].position - start;
        if (glm::dot(ab, ab) <= kGeometryEpsilon) continue;
        std::sort(edgePoints.begin(), edgePoints.end(), [&](const Vec3& left, const Vec3& right) {
            return glm::dot(left - start, ab) < glm::dot(right - start, ab);
        });

        for (const Vec3& point : edgePoints) {
            const int inserted = insertVertexOnEdge(from, to, point, true);
            if (inserted < 0 || inserted == to) break;
            // The split rebuilds the mesh, so re-find the new vertex by id.
            from = vertexIndexById(vertexId(inserted));
            if (from < 0) break;
        }
    }

    if (!validate(nullptr)) {
        restore();
        return -1;
    }
    std::unordered_map<int, int> freeAfter;
    for (const HalfEdge& edge : halfEdges_) {
        if (edge.twin >= 0 || edge.face < 0 || edge.face >= faceCount()) continue;
        ++freeAfter[faces_[static_cast<std::size_t>(edge.face)].id];
    }
    if (!allowTemporaryFreeEdges) {
        for (const auto& [id, before] : freeEdgesByFace) {
            const auto it = freeAfter.find(id);
            if (it != freeAfter.end() && it->second > before) {
                restore();
                return -1;
            }
        }
    }

    // The cells the split kept must cover the union once, without stacking.
    // A face with an opening that this path cannot represent can come back as
    // its full outer boundary plus a cell drawn over it; the opening is then
    // gone and the same patch is covered twice. Coplanar cells sharing only an
    // edge or a corner are fine; overlapping interiors are not.
    const int firstKeptFace = faceCount() - static_cast<int>(kept.size());
    const auto strictInsideLoop = [](const std::vector<glm::dvec2>& loop,
                                     const glm::dvec2& point) {
        if (!pointInPolygon2(loop, point)) return false;
        for (std::size_t i = 0; i < loop.size(); ++i) {
            if (pointOnSegment2(loop[i], loop[(i + 1) % loop.size()], point, kGeometryEpsilon))
                return false;
        }
        return true;
    };
    std::vector<std::vector<glm::dvec2>> keptFlat;
    keptFlat.reserve(kept.size());
    for (int f = firstKeptFace; f < faceCount(); ++f) {
        std::vector<glm::dvec2> flat;
        for (int vertex : faceLoop(f))
            flat.push_back(project(vertices_[static_cast<std::size_t>(vertex)].position));
        keptFlat.push_back(std::move(flat));
    }
    for (std::size_t i = 0; i < keptFlat.size(); ++i) {
        for (std::size_t j = i + 1; j < keptFlat.size(); ++j) {
            const std::vector<glm::dvec2>& a = keptFlat[i];
            const std::vector<glm::dvec2>& b = keptFlat[j];
            bool overlaps = false;
            for (const glm::dvec2& point : a)
                if (strictInsideLoop(b, point)) overlaps = true;
            for (const glm::dvec2& point : b)
                if (strictInsideLoop(a, point)) overlaps = true;
            for (std::size_t ai = 0; ai < a.size() && !overlaps; ++ai) {
                const glm::dvec2& p0 = a[ai];
                const glm::dvec2& p1 = a[(ai + 1) % a.size()];
                for (std::size_t bi = 0; bi < b.size() && !overlaps; ++bi) {
                    const glm::dvec2& q0 = b[bi];
                    const glm::dvec2& q1 = b[(bi + 1) % b.size()];
                    const double o1 = cross2(p1 - p0, q0 - p0);
                    const double o2 = cross2(p1 - p0, q1 - p0);
                    const double o3 = cross2(q1 - q0, p0 - q0);
                    const double o4 = cross2(q1 - q0, p1 - q0);
                    if (((o1 > kOrientationEpsilon && o2 < -kOrientationEpsilon) || (o1 < -kOrientationEpsilon && o2 > kOrientationEpsilon)) &&
                        ((o3 > kOrientationEpsilon && o4 < -kOrientationEpsilon) || (o3 < -kOrientationEpsilon && o4 > kOrientationEpsilon)))
                        overlaps = true;
                }
            }
            if (overlaps) {
                restore();
                return -1;
            }
        }
    }

    if (hadColor) {
        for (int f = firstNewFace; f < faceCount(); ++f) setFaceColor(f, color);
    }
    return firstNewFace;
}

int Mesh::splitFaceByEnclosingLoop(int face, const std::vector<Vec3>& polygon)
{
    if (face < 0 || face >= faceCount()) return -1;
    if (polygon.size() < 3 || !faceHasHoles(face)) return -1;

    const std::vector<std::vector<int>> faceLoops3 = faceLoops(face);
    if (faceLoops3.size() < 2 || faceLoops3.front().size() < 3) return -1;

    const Vec3 normal = faces_[face].normal;
    const Vec3 origin = vertices_[faceLoops3.front().front()].position;
    const Vec3 helper =
        std::abs(normal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 1.0, 0.0);
    const Vec3 u = glm::normalize(glm::cross(helper, normal));
    const Vec3 v = glm::cross(normal, u);
    const auto project = [&](const Vec3& point) {
        const Vec3 relative = point - origin;
        return glm::dvec2(glm::dot(relative, u), glm::dot(relative, v));
    };

    std::vector<Vec3> cleaned;
    cleaned.reserve(polygon.size());
    for (const Vec3& point : polygon) {
        if (std::abs(glm::dot(point - origin, normal)) > kPlaneTolerance) return -1;
        if (cleaned.empty() || glm::distance(cleaned.back(), point) > kWeldTolerance)
            cleaned.push_back(point);
    }
    while (cleaned.size() > 1 &&
           glm::distance(cleaned.front(), cleaned.back()) <= kWeldTolerance)
        cleaned.pop_back();
    if (cleaned.size() < 3) return -1;

    std::vector<glm::dvec2> shape2;
    shape2.reserve(cleaned.size());
    for (const Vec3& point : cleaned) shape2.push_back(project(point));
    if (!simplePolygon2(shape2)) return -1;

    std::vector<std::vector<glm::dvec2>> flatLoops;
    flatLoops.reserve(faceLoops3.size());
    for (const std::vector<int>& loop : faceLoops3) {
        std::vector<glm::dvec2> flat;
        flat.reserve(loop.size());
        for (int index : loop) flat.push_back(project(vertices_[index].position));
        flatLoops.push_back(std::move(flat));
    }

    const auto onLoopBoundary = [](const std::vector<glm::dvec2>& loop,
                                   const glm::dvec2& point) {
        for (std::size_t i = 0; i < loop.size(); ++i) {
            if (pointOnSegment2(loop[i], loop[(i + 1) % loop.size()], point, kGeometryEpsilon))
                return true;
        }
        return false;
    };
    const auto loopsTouch = [](const std::vector<glm::dvec2>& a,
                               const std::vector<glm::dvec2>& b) {
        for (std::size_t i = 0; i < a.size(); ++i) {
            for (std::size_t j = 0; j < b.size(); ++j) {
                if (segmentsTouch2(a[i], a[(i + 1) % a.size()], b[j],
                                   b[(j + 1) % b.size()]))
                    return true;
            }
        }
        return false;
    };

    // The new loop must be strictly inside the face's outer boundary and clear
    // of every existing edge, so the rebuild only adds edges it can stitch.
    for (const glm::dvec2& point : shape2) {
        if (!pointInPolygon2(flatLoops.front(), point) ||
            onLoopBoundary(flatLoops.front(), point))
            return -1;
    }
    if (loopsTouch(shape2, flatLoops.front())) return -1;
    for (std::size_t hi = 1; hi < flatLoops.size(); ++hi) {
        if (loopsTouch(shape2, flatLoops[hi])) return -1;
        for (const glm::dvec2& point : shape2) {
            if (pointInPolygon2(flatLoops[hi], point) ||
                onLoopBoundary(flatLoops[hi], point))
                return -1;
        }
    }

    std::vector<int> enclosedHoles;
    for (std::size_t hi = 1; hi < flatLoops.size(); ++hi) {
        bool enclosed = true;
        for (const glm::dvec2& point : flatLoops[hi]) {
            if (!pointInPolygon2(shape2, point) || onLoopBoundary(shape2, point)) {
                enclosed = false;
                break;
            }
        }
        if (enclosed) enclosedHoles.push_back(static_cast<int>(hi) - 1);
    }
    if (enclosedHoles.empty()) return -1;

    const std::size_t vertexMark = vertices_.size();
    const auto rollback = [this, vertexMark] {
        if (vertices_.size() != vertexMark) {
            vertices_.resize(vertexMark);
            rebuildSpatialHash();
        }
    };
    std::vector<int> shapeLoop;
    shapeLoop.reserve(cleaned.size());
    for (const Vec3& point : cleaned) shapeLoop.push_back(addVertexWelded(point));
    for (std::size_t i = 0; i < shapeLoop.size(); ++i) {
        if (shapeLoop[i] < 0) {
            rollback();
            return -1;
        }
        for (const std::vector<int>& loop : faceLoops3) {
            if (std::find(loop.begin(), loop.end(), shapeLoop[i]) != loop.end()) {
                rollback();
                return -1;
            }
        }
        for (std::size_t j = i + 1; j < shapeLoop.size(); ++j) {
            if (shapeLoop[i] == shapeLoop[j]) {
                rollback();
                return -1;
            }
        }
    }

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<int> faceIds;
    faceIds.reserve(faces_.size() + 1);
    std::vector<std::vector<std::vector<int>>> holes;
    holes.reserve(faces_.size() + 1);
    for (int other = 0; other < faceCount(); ++other) {
        faceIds.push_back(faces_[static_cast<std::size_t>(other)].id);
        std::vector<std::vector<int>> all = faceLoops(other);
        if (!all.empty()) all.erase(all.begin());
        if (other == face) {
            std::vector<std::vector<int>> kept;
            for (std::size_t hi = 0; hi < all.size(); ++hi) {
                if (std::find(enclosedHoles.begin(), enclosedHoles.end(),
                              static_cast<int>(hi)) == enclosedHoles.end())
                    kept.push_back(std::move(all[hi]));
            }
            // The new loop is the face's new opening; the enclosed openings
            // move to the ring face below.
            kept.push_back(shapeLoop);
            holes.push_back(std::move(kept));
        } else {
            holes.push_back(std::move(all));
        }
    }

    std::vector<int> ringOuter = shapeLoop;
    if (glm::dot(loopNormal(vertices_, ringOuter), normal) < 0.0)
        std::reverse(ringOuter.begin(), ringOuter.end());
    std::vector<std::vector<int>> ringHoles;
    for (int hole : enclosedHoles) ringHoles.push_back(faceLoops3[static_cast<std::size_t>(hole) + 1]);
    loops.push_back(std::move(ringOuter));
    holes.push_back(std::move(ringHoles));
    faceIds.push_back(nextFaceId_++);

    if (!rebuildFromLoops(loops, faceIds, &holes, hasNonManifoldEdges())) {
        rollback();
        return -1;
    }
    return faceCount() - 1;
}

int Mesh::faceFillsOpeningOf(int face) const
{
    if (face < 0 || face >= faceCount()) return -1;
    const std::vector<int> loop = faceLoop(face);
    if (loop.size() < 3) return -1;
    const Vec3 normal = faces_[face].normal;
    const Vec3 origin = vertices_[loop.front()].position;
    const auto sameCycle = [](const std::vector<int>& left, const std::vector<int>& right) {
        if (left.size() != right.size()) return false;
        for (int vertex : left)
            if (std::find(right.begin(), right.end(), vertex) == right.end()) return false;
        return true;
    };
    for (int other = 0; other < faceCount(); ++other) {
        if (other == face || faces_[other].holes.empty()) continue;
        if (std::abs(glm::dot(normal, faces_[other].normal)) < 1.0 - kGeometryEpsilon) continue;
        const std::vector<int> hostOuter = faceLoop(other);
        if (hostOuter.empty()) continue;
        const Vec3 hostOrigin = vertices_[hostOuter.front()].position;
        if (std::abs(glm::dot(normal, hostOrigin - origin)) > kPlaneTolerance) continue;
        const std::vector<std::vector<int>> loopsOfOther = faceLoops(other);
        for (std::size_t hi = 1; hi < loopsOfOther.size(); ++hi)
            if (sameCycle(loopsOfOther[hi], loop)) return other;
    }
    return -1;
}

bool Mesh::removeFace(int face)
{
    if (face < 0 || face >= faceCount()) return false;

    std::vector<std::vector<int>> loops = allLoops();
    loops.erase(loops.begin() + face);

    std::vector<int> faceIds;
    faceIds.reserve(loops.size());
    for (int i = 0; i < faceCount(); ++i) {
        if (i != face) faceIds.push_back(faces_[i].id);
    }
    return rebuildFromLoops(loops, faceIds, nullptr, hasNonManifoldEdges());
}

bool Mesh::removeFaces(const std::vector<int>& faces)
{
    WB_PROFILE_SCOPE("Mesh::removeFaces");
    if (faces.empty()) return true;
    std::vector<char> drop(faces_.size(), 0);
    for (int face : faces) {
        if (face < 0 || face >= faceCount()) return false;
        drop[static_cast<std::size_t>(face)] = 1;
    }

    std::vector<std::vector<int>> loops;
    std::vector<int> faceIds;
    loops.reserve(faces_.size());
    faceIds.reserve(faces_.size());
    for (int other = 0; other < faceCount(); ++other) {
        if (drop[static_cast<std::size_t>(other)]) continue;
        loops.push_back(faceLoop(other));
        faceIds.push_back(faces_[other].id);
    }
    return rebuildFromLoops(loops, faceIds, nullptr, hasNonManifoldEdges());
}

bool Mesh::removeFaceMergingOpening(int face)
{
    if (face < 0 || face >= faceCount()) return false;
    const int host = faceFillsOpeningOf(face);
    if (host < 0) return false;

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes;
    holes.reserve(loops.size());
    const std::vector<int> fillLoop = loops[static_cast<std::size_t>(face)];
    std::vector<int> faceIds;
    faceIds.reserve(loops.size());
    for (int other = 0; other < faceCount(); ++other) {
        std::vector<std::vector<int>> all = faceLoops(other);
        std::vector<std::vector<int>> otherHoles;
        if (!all.empty()) all.erase(all.begin());
        otherHoles = std::move(all);
        if (other == host) {
            otherHoles.erase(
                std::remove_if(otherHoles.begin(), otherHoles.end(),
                               [&fillLoop](const std::vector<int>& hole) {
                                   if (hole.size() != fillLoop.size()) return false;
                                   for (int vertex : hole)
                                       if (std::find(fillLoop.begin(), fillLoop.end(), vertex) ==
                                           fillLoop.end())
                                           return false;
                                   return true;
                               }),
                otherHoles.end());
        }
        holes.push_back(std::move(otherHoles));
    }
    holes.erase(holes.begin() + face);
    for (int i = 0; i < faceCount(); ++i) {
        if (i != face) faceIds.push_back(faces_[i].id);
    }
    loops.erase(loops.begin() + face);
    std::vector<std::pair<Vec3, Vec3>> rimSegments;
    rimSegments.reserve(fillLoop.size());
    for (std::size_t i = 0; i < fillLoop.size(); ++i)
        rimSegments.emplace_back(vertices_[fillLoop[i]].position,
                                 vertices_[fillLoop[(i + 1) % fillLoop.size()]].position);
    if (!rebuildFromLoops(loops, faceIds, &holes, hasNonManifoldEdges())) return false;

    // Where walls keep the old rim (the top of an extruded circle that grew a
    // flange), that rim is now inside the merged top face. Mark it soft so it
    // is not drawn as a circle line across the clean face. Positions are used
    // because the rebuild renumbers vertices and drops any rim that is gone.
    for (const auto& [from, to] : rimSegments) {
        for (int h = 0; h < halfEdgeCount(); ++h) {
            const HalfEdge& edge = halfEdges_[static_cast<std::size_t>(h)];
            if (edge.next < 0) continue;
            const Vec3& p = vertices_[static_cast<std::size_t>(edge.origin)].position;
            const Vec3& q =
                vertices_[static_cast<std::size_t>(halfEdges_[edge.next].origin)].position;
            const bool same = (glm::distance(p, from) <= kWeldTolerance &&
                               glm::distance(q, to) <= kWeldTolerance) ||
                              (glm::distance(p, to) <= kWeldTolerance &&
                               glm::distance(q, from) <= kWeldTolerance);
            if (same) setEdgeSmooth(h, true);
        }
    }
    return true;
}

bool Mesh::eraseEdge(int halfEdge)
{
    WB_PROFILE_SCOPE("Mesh::eraseEdge");
    if (halfEdge < 0 || halfEdge >= halfEdgeCount()) return false;

    const HalfEdge& edge = halfEdges_[halfEdge];
    const int faceA = edge.face;
    const int twin = edge.twin;
    const int faceB = twin >= 0 ? halfEdges_[twin].face : -1;
    if (faceA < 0 && faceB < 0) return false;
    const bool allowExistingNonManifold = hasNonManifoldEdges();

    // A rim with three faces (an offset circle grown on a cylinder cap) pairs
    // the cap with a wall, so erasing the visible rim edge would take the wall
    // with it. When one incident face exactly fills an opening of another, the
    // edge is their seam: remove the fill face and close the opening, keeping
    // every wall in place.
    if (edgeFaceCount(halfEdge) > 2 && edge.next >= 0) {
        const int a = edge.origin;
        const int b = halfEdges_[edge.next].origin;
        std::vector<int> incident;
        for (const HalfEdge& other : halfEdges_) {
            if (other.face < 0 || other.next < 0 || other.next >= halfEdgeCount()) continue;
            const int oa = other.origin;
            const int ob = halfEdges_[other.next].origin;
            if (!((oa == a && ob == b) || (oa == b && ob == a))) continue;
            if (std::find(incident.begin(), incident.end(), other.face) == incident.end())
                incident.push_back(other.face);
        }
        for (int fill : incident) {
            const int host = faceFillsOpeningOf(fill);
            if (host < 0 || host == fill) continue;
            if (std::find(incident.begin(), incident.end(), host) == incident.end()) continue;
            return removeFaceMergingOpening(fill);
        }
    }

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes;
    holes.reserve(faces_.size());
    for (int face = 0; face < faceCount(); ++face) {
        std::vector<std::vector<int>> all = faceLoops(face);
        if (!all.empty()) all.erase(all.begin());
        holes.push_back(std::move(all));
    }

    std::vector<int> faceIds;
    faceIds.reserve(faces_.size());
    for (const Face& entry : faces_) faceIds.push_back(entry.id);

    // The same face on both sides is a slit: merging two faces across one of
    // two shared seams leaves the other seam running from the outer boundary
    // to an opening. Erasing that seam removes it from the loop and leaves the
    // outer boundary and the opening as separate loops of one face.
    if (faceA == faceB) {
        const int a = edge.origin;
        const int b = halfEdges_[edge.next].origin;
        auto splitSlit = [&](const std::vector<int>& cycle,
                             std::vector<std::vector<int>>& pieces) {
            const int count = static_cast<int>(cycle.size());
            std::vector<int> matches;
            for (int i = 0; i < count; ++i) {
                const int x = cycle[static_cast<std::size_t>(i)];
                const int y = cycle[static_cast<std::size_t>((i + 1) % count)];
                if ((x == a && y == b) || (x == b && y == a))
                    matches.push_back(i);
            }
            if (matches.size() != 2) return false;
            int i = matches[0];
            int j = matches[1];
            if (i > j) std::swap(i, j);
            std::vector<int> first;
            for (int k = (i + 1) % count;; k = (k + 1) % count) {
                first.push_back(cycle[static_cast<std::size_t>(k)]);
                if (k == j) break;
            }
            std::vector<int> second;
            for (int k = (j + 1) % count;; k = (k + 1) % count) {
                second.push_back(cycle[static_cast<std::size_t>(k)]);
                if (k == i) break;
            }
            if (first.size() > 1 && first.front() == first.back()) first.pop_back();
            if (second.size() > 1 && second.front() == second.back()) second.pop_back();
            if (first.size() < 3 || second.size() < 3) return false;
            pieces.push_back(std::move(first));
            pieces.push_back(std::move(second));
            return true;
        };
        std::vector<std::vector<int>> pieces;
        bool inOuter = splitSlit(loops[static_cast<std::size_t>(faceA)], pieces);
        bool inHole = false;
        if (!inOuter) {
            std::vector<std::vector<int>>& faceHoles = holes[static_cast<std::size_t>(faceA)];
            for (std::size_t hi = 0; hi < faceHoles.size(); ++hi) {
                if (!splitSlit(faceHoles[hi], pieces)) continue;
                faceHoles.erase(faceHoles.begin() + static_cast<std::ptrdiff_t>(hi));
                inHole = true;
                break;
            }
        }
        if (!inOuter && !inHole) return false;

        const auto loopArea = [&](const std::vector<int>& cycle) {
            Vec3 sum(0.0);
            const int count = static_cast<int>(cycle.size());
            for (int i = 0; i < count; ++i) {
                const Vec3& p = vertices_[static_cast<std::size_t>(cycle[static_cast<std::size_t>(i)])].position;
                const Vec3& q = vertices_[static_cast<std::size_t>(cycle[static_cast<std::size_t>((i + 1) % count)])].position;
                sum += glm::cross(p, q);
            }
            return 0.5 * glm::length(sum);
        };
        if (inOuter) {
            if (pieces.size() != 2) return false;
            const std::size_t outerIndex = loopArea(pieces[0]) >= loopArea(pieces[1]) ? 0 : 1;
            loops[static_cast<std::size_t>(faceA)] = pieces[outerIndex];
            holes[static_cast<std::size_t>(faceA)].push_back(pieces[1 - outerIndex]);
        } else {
            for (std::vector<int>& piece : pieces)
                holes[static_cast<std::size_t>(faceA)].push_back(std::move(piece));
        }
        return rebuildFromLoops(loops, faceIds, &holes, allowExistingNonManifold);
    }
    // A border edge holds one face on: erasing it removes that face with it.
    if (faceA < 0 || faceB < 0) {
        const int only = faceA < 0 ? faceB : faceA;
        loops.erase(loops.begin() + only);
        holes.erase(holes.begin() + only);
        faceIds.erase(faceIds.begin() + only);
        return rebuildFromLoops(loops, faceIds, &holes, allowExistingNonManifold);
    }

    // Two faces meet here. If they lie in the same plane and face the same way
    // the edge was only a seam: they heal back into one face.
    const Vec3 normalA = faces_[faceA].normal;
    const Vec3 normalB = faces_[faceB].normal;
    bool coplanar = glm::dot(normalA, normalB) > 1.0 - kGeometryEpsilon;
    if (coplanar) {
        const Vec3 originA = vertices_[loops[faceA].front()].position;
        const Vec3 originB = vertices_[loops[faceB].front()].position;
        coplanar = std::abs(glm::dot(normalA, originB - originA)) <= kPlaneTolerance;
    }

    if (coplanar) {
        const int a = edge.origin;
        const int b = halfEdges_[edge.next].origin;

        const auto findDirected = [](const std::vector<int>& loop, int from, int to) {
            const int count = static_cast<int>(loop.size());
            for (int i = 0; i < count; ++i) {
                if (loop[i] == from && loop[(i + 1) % count] == to) return i;
            }
            return -1;
        };

        struct Seam {
            int loop = -1;  // 0 is the outer loop; holes follow
            int index = -1;
        };
        const auto findSeam = [&](int face, int from, int to) {
            Seam seam;
            if (findDirected(loops[face], from, to) >= 0) {
                seam.loop = 0;
                seam.index = findDirected(loops[face], from, to);
                return seam;
            }
            for (std::size_t hi = 0; hi < holes[face].size(); ++hi) {
                const int index = findDirected(holes[face][hi], from, to);
                if (index >= 0) {
                    seam.loop = static_cast<int>(hi) + 1;
                    seam.index = index;
                    return seam;
                }
            }
            return seam;
        };

        const Seam seamA = findSeam(faceA, a, b);
        const Seam seamB = findSeam(faceB, b, a);
        if (seamA.loop < 0 || seamB.loop < 0) return false;

        // Seam between two outer boundaries: walk each loop away from the seam
        // and join them, keeping every opening from both faces.
        if (seamA.loop == 0 && seamB.loop == 0) {
            const std::vector<int>& loopA = loops[faceA];
            const std::vector<int>& loopB = loops[faceB];
            const int i = seamA.index;
            const int j = seamB.index;

            const int countA = static_cast<int>(loopA.size());
            const int countB = static_cast<int>(loopB.size());
            std::vector<int> merged;
            merged.reserve(static_cast<std::size_t>(countA + countB - 2));
            for (int k = 0; k < countA; ++k) merged.push_back(loopA[(i + 1 + k) % countA]);
            for (int k = 1; k + 1 < countB; ++k) merged.push_back(loopB[(j + 1 + k) % countB]);
            if (merged.size() < 3) return false;

            // A vertex that only existed because the seam ended there should not
            // survive as a corner on a straight boundary. One that another face
            // or opening still uses has to stay.
            const auto usedByAnotherFace = [&](int vertex) {
                for (std::size_t f = 0; f < loops.size(); ++f) {
                    if (static_cast<int>(f) == faceA || static_cast<int>(f) == faceB) continue;
                    if (std::find(loops[f].begin(), loops[f].end(), vertex) != loops[f].end())
                        return true;
                }
                for (std::size_t f = 0; f < holes.size(); ++f) {
                    for (const std::vector<int>& hole : holes[f])
                        if (std::find(hole.begin(), hole.end(), vertex) != hole.end()) return true;
                }
                return false;
            };

            std::vector<int> boundary;
            const int mergedCount = static_cast<int>(merged.size());
            boundary.reserve(merged.size());
            for (int k = 0; k < mergedCount; ++k) {
                const int previous = merged[(k + mergedCount - 1) % mergedCount];
                const int current = merged[k];
                const int next = merged[(k + 1) % mergedCount];
                const Vec3 in = vertices_[current].position - vertices_[previous].position;
                const Vec3 out = vertices_[next].position - vertices_[current].position;
                const double scale = glm::length(in) * glm::length(out);
                const bool straight = scale > kGeometryEpsilon &&
                                      glm::length(glm::cross(in, out)) / scale <= kGeometryEpsilon &&
                                      glm::dot(in, out) > 0.0;
                if (straight && !usedByAnotherFace(current)) continue;
                boundary.push_back(current);
            }
            if (boundary.size() < 3) return false;

            loops[faceA] = boundary;
            for (const std::vector<int>& hole : holes[faceB]) holes[faceA].push_back(hole);
            loops.erase(loops.begin() + faceB);
            holes.erase(holes.begin() + faceB);
            faceIds.erase(faceIds.begin() + faceB);
            return rebuildFromLoops(loops, faceIds, &holes, allowExistingNonManifold);
        }

        // A seam between an opening and an outer boundary is the shape drawn
        // inside a face: the fill face exactly covers the opening. Erasing the
        // shared edge dissolves that opening and removes the fill face.
        const bool outerA = seamA.loop == 0;
        const bool outerB = seamB.loop == 0;
        if (outerA != outerB) {
            const int ringFace = outerA ? faceB : faceA;
            const int fillFace = outerA ? faceA : faceB;
            const int holeIndex = (outerA ? seamB.loop : seamA.loop) - 1;
            if (holeIndex < 0 || holeIndex >= static_cast<int>(holes[ringFace].size()))
                return false;

            const std::vector<int>& holeLoop = holes[ringFace][static_cast<std::size_t>(holeIndex)];
            const std::vector<int>& fillLoop = loops[fillFace];
            const auto sameCycle = [](const std::vector<int>& left, const std::vector<int>& right) {
                if (left.size() != right.size()) return false;
                for (int vertex : left)
                    if (std::find(right.begin(), right.end(), vertex) == right.end()) return false;
                return true;
            };
            if (!sameCycle(holeLoop, fillLoop)) return false;  // partial fill needs a boolean

            holes[ringFace].erase(holes[ringFace].begin() + holeIndex);
            for (const std::vector<int>& hole : holes[fillFace]) holes[ringFace].push_back(hole);
            loops.erase(loops.begin() + fillFace);
            holes.erase(holes.begin() + fillFace);
            faceIds.erase(faceIds.begin() + fillFace);
            return rebuildFromLoops(loops, faceIds, &holes, allowExistingNonManifold);
        }

        return false;  // an edge shared by two openings has no seam to heal
    }

    // A hard edge (the corner of a box) holds two surfaces at an angle. Erasing
    // it removes both faces, which is what SketchUp does and what leaves a clean
    // open shell behind instead of a face without a boundary.
    const int high = std::max(faceA, faceB);
    const int low = std::min(faceA, faceB);
    loops.erase(loops.begin() + high);
    loops.erase(loops.begin() + low);
    holes.erase(holes.begin() + high);
    holes.erase(holes.begin() + low);
    faceIds.erase(faceIds.begin() + high);
    faceIds.erase(faceIds.begin() + low);
    return rebuildFromLoops(loops, faceIds, &holes, allowExistingNonManifold);
}

std::vector<Vec3> Mesh::offsetLoop(const std::vector<Vec3>& loop, double distance)
{
    const std::size_t count = loop.size();
    if (count < 3 || std::abs(distance) <= kGeometryEpsilon) return {};

    // Newell normal of the loop.
    Vec3 normal(0.0);
    for (std::size_t i = 0; i < count; ++i) {
        const Vec3& current = loop[i];
        const Vec3& next = loop[(i + 1) % count];
        normal.x += (current.y - next.y) * (current.z + next.z);
        normal.y += (current.z - next.z) * (current.x + next.x);
        normal.z += (current.x - next.x) * (current.y + next.y);
    }
    if (glm::length(normal) <= kGeometryEpsilon) return {};
    normal = glm::normalize(normal);

    // In-plane basis (u, v), with normal = u x v, so a CCW loop in this basis is
    // the same winding as the face.
    Vec3 u(0.0);
    for (std::size_t i = 0; i < count && glm::length(u) <= kGeometryEpsilon; ++i)
        u = loop[(i + 1) % count] - loop[i];
    if (glm::length(u) <= kGeometryEpsilon) return {};
    u = glm::normalize(u);
    const Vec3 v = glm::cross(normal, u);
    const Vec3 origin = loop.front();

    std::vector<glm::dvec2> points;
    points.reserve(count);
    for (const Vec3& point : loop) {
        const Vec3 relative = point - origin;
        points.emplace_back(glm::dot(relative, u), glm::dot(relative, v));
    }

    const auto signedArea = [](const std::vector<glm::dvec2>& polygon) {
        double total = 0.0;
        for (std::size_t i = 0; i < polygon.size(); ++i) {
            const glm::dvec2& a = polygon[i];
            const glm::dvec2& b = polygon[(i + 1) % polygon.size()];
            total += a.x * b.y - b.x * a.y;
        }
        return 0.5 * total;
    };
    if (signedArea(points) <= kGeometryEpsilon) return {};

    std::vector<glm::dvec2> directions(count);
    std::vector<glm::dvec2> shifted(count);
    for (std::size_t i = 0; i < count; ++i) {
        const glm::dvec2 edge = points[(i + 1) % count] - points[i];
        const double length = glm::length(edge);
        if (length <= kGeometryEpsilon) return {};
        directions[i] = edge / length;

        // Outward normal of a CCW edge is its right-hand normal.
        const glm::dvec2 outward(directions[i].y, -directions[i].x);
        shifted[i] = points[i] + outward * distance;
    }

    // Each corner is the intersection of the two offset edge lines that meet
    // there: a miter join.
    std::vector<glm::dvec2> result(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t previous = (i + count - 1) % count;
        const double denominator = cross2(directions[previous], directions[i]);
        if (std::abs(denominator) <= kOrientationEpsilon) {
            // Collinear edges: their offset lines coincide.
            result[i] = shifted[i];
            continue;
        }
        const double along =
            cross2(shifted[i] - shifted[previous], directions[i]) / denominator;
        result[i] = shifted[previous] + directions[previous] * along;
    }

    if (signedArea(result) <= kGeometryEpsilon) return {};

    // Refuse an offset past the middle of the polygon: every edge must still
    // point the way it did, otherwise the boundary has turned inside out (the
    // classic over-large inward offset, which can keep its winding).
    for (std::size_t i = 0; i < count; ++i) {
        const glm::dvec2 offsetEdge = result[(i + 1) % count] - result[i];
        if (glm::dot(offsetEdge, directions[i]) <= kOrientationEpsilon) return {};
    }

    // Refuse an offset that folds through itself (typical of over-large inward
    // offsets on a concave boundary).
    const auto orientation = [](const glm::dvec2& a, const glm::dvec2& b, const glm::dvec2& c) {
        return cross2(b - a, c - a);
    };
    const auto onSegment = [&orientation](const glm::dvec2& a, const glm::dvec2& b,
                                          const glm::dvec2& point) {
        if (std::abs(orientation(a, b, point)) > kOrientationEpsilon) return false;
        return point.x >= std::min(a.x, b.x) - kOrientationEpsilon && point.x <= std::max(a.x, b.x) + kOrientationEpsilon &&
               point.y >= std::min(a.y, b.y) - kOrientationEpsilon && point.y <= std::max(a.y, b.y) + kOrientationEpsilon;
    };
    const auto segmentsCross = [&](const glm::dvec2& a, const glm::dvec2& b,
                                   const glm::dvec2& c, const glm::dvec2& d) {
        const double o1 = orientation(a, b, c);
        const double o2 = orientation(a, b, d);
        const double o3 = orientation(c, d, a);
        const double o4 = orientation(c, d, b);
        if (((o1 > kOrientationEpsilon && o2 < -kOrientationEpsilon) || (o1 < -kOrientationEpsilon && o2 > kOrientationEpsilon)) &&
            ((o3 > kOrientationEpsilon && o4 < -kOrientationEpsilon) || (o3 < -kOrientationEpsilon && o4 > kOrientationEpsilon)))
            return true;
        return onSegment(a, b, c) || onSegment(a, b, d) || onSegment(c, d, a) ||
               onSegment(c, d, b);
    };

    for (std::size_t i = 0; i < count; ++i) {
        for (std::size_t j = i + 1; j < count; ++j) {
            if (j == i + 1 || (i == 0 && j == count - 1)) continue;
            if (segmentsCross(result[i], result[(i + 1) % count], result[j],
                              result[(j + 1) % count]))
                return {};
        }
    }

    std::vector<Vec3> offsetPoints;
    offsetPoints.reserve(count);
    for (const glm::dvec2& point : result) offsetPoints.push_back(origin + u * point.x + v * point.y);
    return offsetPoints;
}

int Mesh::offsetFace(int face, double distance)
{
    WB_PROFILE_SCOPE("Mesh::offsetFace");
    if (face < 0 || face >= faceCount()) return -1;
    if (std::abs(distance) <= kGeometryEpsilon) return -1;

    const std::vector<std::vector<int>> boundaryLoops = faceLoops(face);
    if (boundaryLoops.empty() || boundaryLoops.front().size() < 3) return -1;

    const std::size_t vertexMark = vertices_.size();
    const auto rollbackVertices = [this, vertexMark] {
        if (vertices_.size() == vertexMark) return;
        vertices_.resize(vertexMark);
        rebuildSpatialHash();
    };

    // Positive distance grows the face: the outer boundary moves out and every
    // opening shrinks. Negative distance shrinks the face the other way. Both
    // are expressed through offsetLoop's outward direction on a CCW loop, so a
    // hole is reversed before offsetting (opening shrinks when its polygon
    // grows) and reversed back afterwards.
    const bool outward = distance > 0.0;
    const std::ptrdiff_t loopCount = static_cast<std::ptrdiff_t>(boundaryLoops.size());

    // An opening that another coplanar face fills is not an outline of the
    // surface: the plane there is already covered, so there is nothing for this
    // face to grow into. A plate with a rectangle drawn inside it is the
    // everyday case - the plate carries the rectangle as a hole and the
    // rectangle itself is a face. Offsetting that opening dragged it under the
    // fill, which the rebuild refused. Such an opening stays where it is, no
    // ring is built around it, and only the outer boundary moves: growing the
    // plate leaves the drawn square untouched.
    std::vector<bool> loopMoves(static_cast<std::size_t>(loopCount), true);
    for (std::ptrdiff_t li = 1; li < loopCount; ++li) {
        loopMoves[static_cast<std::size_t>(li)] =
            faceCoveringLoop(boundaryLoops[static_cast<std::size_t>(li)], face) < 0;
    }

    std::vector<std::vector<int>> oldLoops = boundaryLoops;
    std::vector<std::vector<int>> newLoops(boundaryLoops.size());
    std::vector<std::vector<int>> faceBoundaries;
    std::vector<std::vector<std::vector<int>>> holesForRebuild;
    faceBoundaries.reserve(boundaryLoops.size());
    holesForRebuild.reserve(boundaryLoops.size());

    for (std::ptrdiff_t li = 0; li < loopCount; ++li) {
        const std::vector<int>& loop = boundaryLoops[static_cast<std::size_t>(li)];
        const bool hole = li > 0;

        if (!loopMoves[static_cast<std::size_t>(li)]) {
            newLoops[static_cast<std::size_t>(li)] = loop;
            continue;
        }

        std::vector<Vec3> positions;
        positions.reserve(loop.size());
        for (int vertex : loop) positions.push_back(vertices_[vertex].position);
        if (hole) std::reverse(positions.begin(), positions.end());

        const double loopDistance = hole ? -distance : distance;
        const std::vector<Vec3> offsetPositions = offsetLoop(positions, loopDistance);
        if (offsetPositions.size() != positions.size()) {
            rollbackVertices();
            return -1;
        }

        std::vector<Vec3> weldedPositions = offsetPositions;
        if (hole) std::reverse(weldedPositions.begin(), weldedPositions.end());

        std::vector<int>& offsetLoopIds = newLoops[static_cast<std::size_t>(li)];
        offsetLoopIds.reserve(weldedPositions.size());
        for (const Vec3& position : weldedPositions)
            offsetLoopIds.push_back(addVertexWelded(position));

        // A collapsed offset welds the new boundary onto itself or onto an old
        // boundary. That is a refusal, not a new face.
        for (int vertex : offsetLoopIds) {
            for (const std::vector<int>& old : oldLoops) {
                if (std::find(old.begin(), old.end(), vertex) != old.end()) {
                    rollbackVertices();
                    return -1;
                }
            }
        }
        for (std::size_t i = 0; i < offsetLoopIds.size(); ++i) {
            for (std::size_t j = i + 1; j < offsetLoopIds.size(); ++j) {
                if (offsetLoopIds[i] == offsetLoopIds[j]) {
                    rollbackVertices();
                    return -1;
                }
            }
        }
    }

    // The face always ends up on the smaller boundary: the old loops for an
    // outward offset, the new loops for an inward one. The ring tiles the space
    // between the inner and outer boundary of every loop, so the plane stays
    // covered exactly once.
    for (std::ptrdiff_t li = 0; li < loopCount; ++li) {
        faceBoundaries.push_back(outward ? oldLoops[static_cast<std::size_t>(li)]
                                         : newLoops[static_cast<std::size_t>(li)]);
    }
    holesForRebuild.push_back({});
    for (std::size_t li = 1; li < faceBoundaries.size(); ++li)
        holesForRebuild[0].push_back(faceBoundaries[li]);

    // Shrinking the face moves its outer boundary toward the openings that stay
    // put. Refuse the edit rather than leave an opening outside the face that
    // carries it.
    if (!outward) {
        const std::vector<int>& outerLoop = faceBoundaries.front();
        const Vec3 normal = faces_[face].normal;
        const Vec3 origin = vertices_[outerLoop.front()].position;
        const Vec3 helper = std::abs(normal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 1.0, 0.0);
        const Vec3 u = glm::normalize(glm::cross(helper, normal));
        const Vec3 v = glm::cross(normal, u);
        const auto flatten = [&](int index) {
            const Vec3 relative = vertices_[index].position - origin;
            return glm::dvec2(glm::dot(relative, u), glm::dot(relative, v));
        };
        std::vector<glm::dvec2> outer2;
        outer2.reserve(outerLoop.size());
        for (int index : outerLoop) outer2.push_back(flatten(index));

        for (std::ptrdiff_t li = 1; li < loopCount; ++li) {
            if (loopMoves[static_cast<std::size_t>(li)]) continue;
            for (int index : faceBoundaries[static_cast<std::size_t>(li)]) {
                const glm::dvec2 point = flatten(index);
                bool inside = pointInPolygon2(outer2, point);
                for (std::size_t i = 0; inside && i < outer2.size(); ++i) {
                    if (pointOnSegment2(outer2[i], outer2[(i + 1) % outer2.size()], point, kGeometryEpsilon))
                        inside = false;
                }
                if (!inside) {
                    rollbackVertices();
                    return -1;
                }
            }
        }
    }

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<int> faceIds;
    faceIds.reserve(faces_.size() + static_cast<std::size_t>(boundaryLoops.size()));
    for (const Face& existing : faces_) faceIds.push_back(existing.id);

    // Holes for every existing face are carried over by rebuildFromLoops unless
    // supplied; only the offset face changes its boundaries.
    std::vector<std::vector<std::vector<int>>> rebuildHoles;
    rebuildHoles.reserve(loops.size() + boundaryLoops.size());
    for (int other = 0; other < faceCount(); ++other) {
        if (other == face) {
            rebuildHoles.push_back(holesForRebuild[0]);
            continue;
        }
        std::vector<std::vector<int>> all = faceLoops(other);
        if (!all.empty()) all.erase(all.begin());
        rebuildHoles.push_back(std::move(all));
    }

    loops[face] = faceBoundaries.front();

    // The space between the old and new boundary is one ring face with the
    // smaller boundary as its opening, not a fan of quads joined corner to
    // corner. Offsetting a circle therefore gives two clean circles, and
    // offsetting a rectangle gives a frame with no spokes to erase before the
    // next push/pull.
    for (std::ptrdiff_t li = 0; li < loopCount; ++li) {
        if (!loopMoves[static_cast<std::size_t>(li)]) continue;  // nothing moved, no ring
        const bool hole = li > 0;
        const std::vector<int>& movedOutward = outward ? newLoops[static_cast<std::size_t>(li)]
                                                       : oldLoops[static_cast<std::size_t>(li)];
        const std::vector<int>& movedInward = outward ? oldLoops[static_cast<std::size_t>(li)]
                                                      : newLoops[static_cast<std::size_t>(li)];
        // For an outer boundary the ring's outer edge is the moved-outward
        // loop; for an opening it is the opposite, because the opening's own
        // loop winds against the face.
        std::vector<int> ringOuter = hole ? movedInward : movedOutward;
        const std::vector<int>& ringInner = hole ? movedOutward : movedInward;
        if (glm::dot(loopNormal(vertices_, ringOuter), faces_[face].normal) < 0.0)
            std::reverse(ringOuter.begin(), ringOuter.end());
        loops.push_back(std::move(ringOuter));
        rebuildHoles.push_back({ringInner});
        faceIds.push_back(nextFaceId_++);
    }

    // A ring face may meet an old boundary that already carries the solid's
    // side walls (offsetting the top of an extruded circle outward): the ring
    // then shares that rim as a third face, like an overhanging flap, so the
    // rebuild has to allow a non-manifold rim. A boundary beside a coplanar
    // face is different: the ring belongs in that face (the caller splits it),
    // so a ring stacked over it must still be refused.
    bool coplanarNeighbour = false;
    const auto scanEdge = [&](int a, int b) {
        const auto slot = edgeSlots_.find({std::min(a, b), std::max(a, b)});
        if (slot == edgeSlots_.end()) return;
        for (int halfEdge : slot->second) {
            if (halfEdge < 0 || halfEdge >= halfEdgeCount()) continue;
            const int twin = halfEdges_[halfEdge].twin;
            if (twin < 0 || twin >= halfEdgeCount()) continue;
            const int neighbour = halfEdges_[twin].face;
            if (neighbour < 0 || neighbour == face || neighbour >= faceCount()) continue;
            if (glm::dot(faces_[neighbour].normal, faces_[face].normal) > 1.0 - kParallelTolerance)
                coplanarNeighbour = true;
        }
    };
    for (const std::vector<int>& loop : oldLoops) {
        for (std::size_t i = 0; i < loop.size(); ++i)
            scanEdge(loop[i], loop[(i + 1) % loop.size()]);
    }
    if (!rebuildFromLoops(loops, faceIds, &rebuildHoles,
                          hasNonManifoldEdges() || !coplanarNeighbour)) {
        rollbackVertices();
        return -1;
    }
    return face;
}

int Mesh::filletEdge(int halfEdge, double radius, int segments, FilletRefusal* refusal)
{
    WB_PROFILE_SCOPE("Mesh::filletEdge");
    const auto refuse = [refusal](FilletRefusal reason) {
        if (refusal) *refusal = reason;
        return -1;
    };
    if (refusal) *refusal = FilletRefusal::None;

    if (halfEdge < 0 || halfEdge >= halfEdgeCount()) return refuse(FilletRefusal::InvalidEdge);
    if (radius <= kGeometryEpsilon || segments < 1) return refuse(FilletRefusal::InvalidEdge);

    const int hA = halfEdge;
    const int hB = halfEdges_[hA].twin;
    if (hB < 0) return refuse(FilletRefusal::BorderEdge);

    const int faceA = halfEdges_[hA].face;
    const int faceB = halfEdges_[hB].face;
    if (faceA < 0 || faceB < 0 || faceA == faceB) return refuse(FilletRefusal::InvalidEdge);

    const Vec3 normalA = faces_[faceA].normal;
    const Vec3 normalB = faces_[faceB].normal;
    const double normalDot = glm::dot(normalA, normalB);
    if (normalDot > 1.0 - kParallelTolerance || normalDot < -1.0 + kParallelTolerance)
        return refuse(FilletRefusal::CoplanarFaces);

    const int a = halfEdges_[hA].origin;
    const int b = halfEdges_[hB].origin;
    const Vec3 posA = vertices_[a].position;
    const Vec3 posB = vertices_[b].position;
    const Vec3 edgeVec = posB - posA;
    const double edgeLength = glm::length(edgeVec);
    if (edgeLength <= kGeometryEpsilon) return refuse(FilletRefusal::InvalidEdge);
    const Vec3 E = edgeVec / edgeLength;

    // Check convexity: in Face A, the edge runs a -> b along +E.
    // The inward vector on Face A is TA = normalA x E.
    const Vec3 TA = glm::normalize(glm::cross(normalA, E));

    const Vec3 crossN = glm::cross(normalA, normalB);
    if (glm::dot(crossN, E) <= kPlaneTolerance) return refuse(FilletRefusal::ConcaveEdge);

    const double cosPhi = std::clamp(normalDot, -1.0, 1.0);
    const double phi = std::acos(cosPhi);
    const double alpha = std::numbers::pi - phi;
    const double tanHalfAlpha = std::tan(alpha * 0.5);
    if (tanHalfAlpha <= kGeometryEpsilon) return refuse(FilletRefusal::InvalidEdge);

    const double d = radius / tanHalfAlpha;
    if (d <= kGeometryEpsilon) return refuse(FilletRefusal::RadiusTooLarge);

    // In Face A: ... prevA -> a -> b -> nextB ...
    const int prevA = halfEdges_[halfEdges_[hA].prev].origin;
    const int hNextA = halfEdges_[hA].next;
    const int nextB = halfEdges_[halfEdges_[hNextA].next].origin;

    // In Face B: ... prevB -> b -> a -> nextA ...
    const int prevB = halfEdges_[halfEdges_[hB].prev].origin;
    const int hNextB = halfEdges_[hB].next;
    const int nextA = halfEdges_[halfEdges_[hNextB].next].origin;

    const double lenPrevA = glm::length(posA - vertices_[prevA].position);
    const double lenNextB = glm::length(vertices_[nextB].position - posB);
    const double lenPrevB = glm::length(posB - vertices_[prevB].position);
    const double lenNextA = glm::length(vertices_[nextA].position - posA);

    if (d >= lenPrevA - kPlaneTolerance || d >= lenNextB - kPlaneTolerance ||
        d >= lenPrevB - kPlaneTolerance || d >= lenNextA - kPlaneTolerance) {
        return refuse(FilletRefusal::RadiusTooLarge);  // Too large for adjacent edges
    }

    std::vector<std::vector<int>> loops = allLoops();

    // The fillet rewrites the faces' outer boundaries, so the edge has to lie on
    // one. An edge on an opening boundary is left for a later pass; refusing
    // here, before any vertex is added, keeps the edit transactional. The faces'
    // other openings are carried through the rebuild by stable face id.
    const auto hasDirectedEdge = [](const std::vector<int>& loop, int from, int to) {
        const int count = static_cast<int>(loop.size());
        for (int i = 0; i < count; ++i) {
            if (loop[i] == from && loop[(i + 1) % count] == to) return true;
        }
        return false;
    };
    if (!hasDirectedEdge(loops[faceA], a, b) || !hasDirectedEdge(loops[faceB], b, a))
        return refuse(FilletRefusal::OpeningBoundary);

    // A flat end cap is replaced by the arc only when its plane is the arc's
    // plane, perpendicular to the edge. At a corner that already carries a
    // fillet, the face next to the edge is tilted: swapping its corner for the
    // arc bends it into a non-planar polygon, so that corner is refused.
    const auto isFlatEndCap = [&](int f) {
        return std::abs(glm::dot(faces_[f].normal, E)) >= 1.0 - kParallelTolerance;
    };

    // Check end cap faces at vertex b and vertex a.
    int endCapB = -1;
    bool endCapBForward = false;
    for (int f = 0; f < faceCount(); ++f) {
        if (f == faceA || f == faceB) continue;
        const std::vector<int>& loop = loops[f];
        auto it = std::find(loop.begin(), loop.end(), b);
        if (it != loop.end()) {
            const int idx = static_cast<int>(it - loop.begin());
            const int count = static_cast<int>(loop.size());
            const int p = loop[(idx - 1 + count) % count];
            const int s = loop[(idx + 1) % count];
            if (p == nextB && s == prevB) {
                if (endCapB >= 0) return refuse(FilletRefusal::RebuildFailed);
                if (!isFlatEndCap(f)) return refuse(FilletRefusal::RoundedCorner);
                endCapB = f;
                endCapBForward = true;
            } else if (p == prevB && s == nextB) {
                if (endCapB >= 0) return refuse(FilletRefusal::RebuildFailed);
                if (!isFlatEndCap(f)) return refuse(FilletRefusal::RoundedCorner);
                endCapB = f;
                endCapBForward = false;
            } else {
                // The corner already carries a fillet: its walls stop at the
                // arc instead of running to b, so a flat cap cannot close it.
                return refuse(FilletRefusal::RoundedCorner);
            }
        }
    }

    int endCapA = -1;
    bool endCapAForward = false;
    for (int f = 0; f < faceCount(); ++f) {
        if (f == faceA || f == faceB) continue;
        const std::vector<int>& loop = loops[f];
        auto it = std::find(loop.begin(), loop.end(), a);
        if (it != loop.end()) {
            const int idx = static_cast<int>(it - loop.begin());
            const int count = static_cast<int>(loop.size());
            const int p = loop[(idx - 1 + count) % count];
            const int s = loop[(idx + 1) % count];
            if (p == prevA && s == nextA) {
                if (endCapA >= 0) return refuse(FilletRefusal::RebuildFailed);
                if (!isFlatEndCap(f)) return refuse(FilletRefusal::RoundedCorner);
                endCapA = f;
                endCapAForward = true;
            } else if (p == nextA && s == prevA) {
                if (endCapA >= 0) return refuse(FilletRefusal::RebuildFailed);
                if (!isFlatEndCap(f)) return refuse(FilletRefusal::RoundedCorner);
                endCapA = f;
                endCapAForward = false;
            } else {
                return refuse(FilletRefusal::RoundedCorner);
            }
        }
    }

    // Compute arc points at a and b.
    const Vec3 PA0 = posA + d * TA;
    const Vec3 C0 = PA0 - radius * normalA;
    const Vec3 N_perp = glm::normalize(normalB - normalA * normalDot);

    std::vector<int> v0(segments + 1);
    std::vector<int> v1(segments + 1);

    for (int k = 0; k <= segments; ++k) {
        const double t = static_cast<double>(k) / segments;
        const double theta = t * phi;
        const Vec3 n_t = normalA * std::cos(theta) + N_perp * std::sin(theta);
        const Vec3 ptA = C0 + radius * n_t;
        const Vec3 ptB = ptA + edgeVec;
        v0[k] = addVertexWelded(ptA);
        v1[k] = addVertexWelded(ptB);
    }

    // Helper to replace a directed edge in a loop
    auto replaceDirectedEdge = [](std::vector<int>& loop, int from, int to, int newFrom, int newTo) {
        const int count = static_cast<int>(loop.size());
        for (int i = 0; i < count; ++i) {
            if (loop[i] == from && loop[(i + 1) % count] == to) {
                loop[i] = newFrom;
                loop[(i + 1) % count] = newTo;
                return true;
            }
        }
        return false;
    };

    // Helper to replace a single vertex with a sequence
    auto replaceVertexWithSequence = [](std::vector<int>& loop, int vertex, const std::vector<int>& seq) {
        auto it = std::find(loop.begin(), loop.end(), vertex);
        if (it == loop.end()) return false;
        const auto idx = it - loop.begin();
        loop.erase(it);
        loop.insert(loop.begin() + idx, seq.begin(), seq.end());
        return true;
    };

    if (!replaceDirectedEdge(loops[faceA], a, b, v0[0], v1[0]))
        return refuse(FilletRefusal::RebuildFailed);
    if (!replaceDirectedEdge(loops[faceB], b, a, v1[segments], v0[segments]))
        return refuse(FilletRefusal::RebuildFailed);

    if (endCapB >= 0) {
        std::vector<int> seq = v1;
        if (!endCapBForward) std::reverse(seq.begin(), seq.end());
        if (!replaceVertexWithSequence(loops[endCapB], b, seq))
            return refuse(FilletRefusal::RebuildFailed);
    }

    if (endCapA >= 0) {
        std::vector<int> seq = v0;
        if (!endCapAForward) std::reverse(seq.begin(), seq.end());
        if (!replaceVertexWithSequence(loops[endCapA], a, seq))
            return refuse(FilletRefusal::RebuildFailed);
    }

    std::vector<int> faceIds;
    faceIds.reserve(faces_.size() + static_cast<std::size_t>(segments));
    for (const Face& existing : faces_) faceIds.push_back(existing.id);

    const int firstFilletFace = faceCount();
    for (int k = 0; k < segments; ++k) {
        loops.push_back({v0[k], v0[k + 1], v1[k + 1], v1[k]});
        faceIds.push_back(nextFaceId_++);
    }

    if (!rebuildFromLoops(loops, faceIds, nullptr, hasNonManifoldEdges()))
        return refuse(FilletRefusal::RebuildFailed);

    if (hasFaceColor(faceA)) {
        const Vec3 color = faceColor(faceA);
        for (int f = firstFilletFace; f < faceCount(); ++f) setFaceColor(f, color);
    }

    return firstFilletFace;
}

double routerShapedHeight(const RouterBit& bit)
{
    switch (bit.kind) {
        case RouterBitKind::RoundOver: return bit.size;
        case RouterBitKind::Chamfer:
            return bit.size * std::tan(std::clamp(bit.angleDegrees, 5.0, 85.0) *
                                       std::numbers::pi / 180.0);
        case RouterBitKind::Rabbet: return bit.size;
        default: return std::max(bit.size, bit.depth);
    }
}

std::vector<glm::dvec2> routerProfile(const RouterBit& bit)
{
    std::vector<glm::dvec2> points;
    const double size = bit.size;
    const double depth = bit.depth;
    if (!(size > kGeometryEpsilon) || !(depth > kGeometryEpsilon)) return points;

    const auto add = [&points](double across, double down) {
        const glm::dvec2 point(std::max(0.0, across), std::max(0.0, down));
        if (!points.empty() && glm::length(points.back() - point) <= kGeometryEpsilon) return;
        points.push_back(point);
    };

    switch (bit.kind) {
        case RouterBitKind::RoundOver: {
            const double radius = size;
            const double cut = std::min(depth, radius);
            const double maxPhi = cut >= radius
                                      ? std::numbers::pi * 0.5
                                      : std::acos(std::clamp(1.0 - cut / radius, -1.0, 1.0));
            constexpr int kSegments = 8;
            for (int i = 0; i <= kSegments; ++i) {
                const double phi = maxPhi * static_cast<double>(i) / kSegments;
                add(radius - radius * std::sin(phi), radius - radius * std::cos(phi));
            }
            if (depth < radius - kGeometryEpsilon) {
                // A shallow pass stops before the round reaches the bearing
                // face; the leftover cutter leaves a straight land at that depth.
                add(0.0, depth);
            } else if (depth > radius + kGeometryEpsilon) {
                // Below the shaped height the bit runs straight, leaving a
                // straight land extending the cut to the requested depth.
                add(0.0, depth);
            }
            break;
        }
        case RouterBitKind::Chamfer: {
            const double angle = std::clamp(bit.angleDegrees, 5.0, 85.0) *
                                 std::numbers::pi / 180.0;
            const double leg = size * std::tan(angle);
            const double cut = std::min(depth, leg);
            if (cut >= leg - kGeometryEpsilon) {
                add(size, 0.0);
                add(0.0, leg);
                if (depth > leg + kGeometryEpsilon) add(0.0, depth);
            } else {
                add(size, 0.0);
                const double t = cut / leg;
                add(size * (1.0 - t), cut);
                add(0.0, cut);
            }
            break;
        }
        case RouterBitKind::Rabbet:
        case RouterBitKind::Straight:
        case RouterBitKind::Mortise: {
            // A square step: the width comes off the reference face and the
            // depth off the bearing face, leaving a straight land between them.
            add(size, 0.0);
            add(size, depth);
            add(0.0, depth);
            break;
        }
        case RouterBitKind::Dovetail: {
            // The cutter is wider at the bottom by `size` (its diameter at the
            // widest cut), so the mouth at the reference face is narrower by
            // the flare.
            const double flare = depth * std::tan(std::clamp(bit.angleDegrees, 5.0, 45.0) *
                                                  std::numbers::pi / 180.0);
            const double mouth = std::max(size - flare, size * 0.02);
            add(mouth, 0.0);
            // A tiny inward nudge keeps a square cutter (size == depth) from
            // landing its bottom corner exactly on the diagonal of an adjacent
            // miter, which made the planar cell degenerate and fail to rebuild.
            add(size * (1.0 - 1e-6), depth);
            add(0.0, depth);
            break;
        }
        case RouterBitKind::RoundNose: {
            // A round-nose cutter cuts a half-round flute along the edge. The
            // radius is half the diameter; a shallow pass keeps the same radius
            // and clips it at the cut depth with a flat floor.
            const double radius = size * 0.5;
            if (radius <= kGeometryEpsilon) return {};
            const double clip = std::min(depth, radius);
            const double maxPhi = std::asin(std::clamp(clip / radius, 0.0, 1.0));
            constexpr int kHalfSegments = 3;
            for (int i = 0; i <= kHalfSegments; ++i) {
                const double phi = maxPhi * static_cast<double>(i) / kHalfSegments;
                add(radius + radius * std::cos(phi), radius * std::sin(phi));
            }
            add(radius - radius * std::cos(maxPhi), clip);
            for (int i = 1; i <= kHalfSegments; ++i) {
                const double phi = std::numbers::pi -
                                   maxPhi + maxPhi * static_cast<double>(i) / kHalfSegments;
                add(radius + radius * std::cos(phi), radius * std::sin(phi));
            }
            break;
        }
        case RouterBitKind::VGroove: {
            // A V-groove whose walls leave the surface at angleDegrees each. The
            // depth sets the mouth width; `size` caps the mouth at the bit's
            // diameter so the angle never changes.
            const double halfAngle = std::clamp(bit.angleDegrees, 5.0, 85.0) *
                                     std::numbers::pi / 180.0;
            const double maxMouth = size;
            const double maxDepth = maxMouth * 0.5 * std::tan(halfAngle);
            const double apex = std::min(depth, maxDepth);
            const double mouth = std::min(maxMouth, 2.0 * apex / std::tan(halfAngle));
            add(mouth, 0.0);
            add(mouth * 0.5, apex);
            add(0.0, 0.0);
            break;
        }
        case RouterBitKind::Cove: {
            // A concave quarter round: the arc is centred on the edge corner and
            // its radius is half the bit diameter. A shallow pass keeps the
            // radius and stops at the cut depth with a flat land.
            const double radius = size * 0.5;
            if (radius <= kGeometryEpsilon) return {};
            const double clip = std::min(depth, radius);
            const double maxPhi = std::asin(std::clamp(clip / radius, 0.0, 1.0));
            constexpr int kSegments = 8;
            for (int i = 0; i <= kSegments; ++i) {
                const double phi = maxPhi * static_cast<double>(i) / kSegments;
                add(radius * std::cos(phi), radius * std::sin(phi));
            }
            add(0.0, depth);
            break;
        }
        case RouterBitKind::RomanOgee: {
            // A convex roll over a concave sweep, an S-curve inside size x depth.
            constexpr int kSegments = 3;
            add(size, 0.0);
            for (int i = 1; i <= kSegments; ++i) {
                const double theta = 0.5 * std::numbers::pi * static_cast<double>(i) / kSegments;
                add(0.5 * size * (1.0 + std::cos(theta)),
                    0.5 * depth * std::sin(theta));
            }
            for (int i = 1; i <= kSegments; ++i) {
                const double theta = 0.5 * std::numbers::pi +
                                     0.5 * std::numbers::pi * static_cast<double>(i) / kSegments;
                add(0.5 * size * (1.0 + std::cos(theta)),
                    depth - 0.5 * depth * std::sin(theta));
            }
            break;
        }
        case RouterBitKind::DoubleRoman: {
            // Two shallow rolls over a deeper cove, kept monotone inside
            // size x depth.
            constexpr int kSegments = 8;
            for (int i = 0; i <= kSegments; ++i) {
                const double t = static_cast<double>(i) / kSegments;
                add(size * (1.0 - t),
                    depth * (t - 0.08 * std::sin(2.0 * std::numbers::pi * t)));
            }
            break;
        }
    }
    // A bit set in from the edge cuts the same profile inside the reference
    // face instead of at the edge.
    if (bit.inset > kGeometryEpsilon) {
        for (glm::dvec2& point : points) point.x += bit.inset;
    }
    return points;
}

double Mesh::routerCutReachNear(const Vec3& point, double reach) const
{
    double best = 0.0;
    for (const RouterCutRecord& cut : routerCuts_) {
        const int ends[2] = {cut.aVertex, cut.bVertex};
        for (int id : ends) {
            const int index = vertexIndexById(id);
            if (index < 0) continue;
            if (glm::distance(point, vertices_[static_cast<std::size_t>(index)].position) <=
                cut.reach + reach)
                best = std::max(best, cut.reach);
        }
    }
    return best;
}

RouterRefusal Mesh::routerEdgeRefusal(int halfEdge, const RouterBit& bit) const
{
    if (halfEdge < 0 || halfEdge >= halfEdgeCount()) return RouterRefusal::InvalidEdge;
    const std::vector<glm::dvec2> profile = routerProfile(bit);
    if (profile.size() < 2) return RouterRefusal::InvalidEdge;

    const int hA = halfEdge;
    const int hB = halfEdges_[hA].twin;
    if (hB < 0) return RouterRefusal::BorderEdge;
    const int faceA = halfEdges_[hA].face;
    const int faceB = halfEdges_[hB].face;
    if (faceA < 0 || faceB < 0 || faceA == faceB) return RouterRefusal::InvalidEdge;
    const auto onCurvedSurface = [&](int face) {
        if (smoothSurfaceFaces(face).size() >= 3) return true;
        const std::vector<int> loop = faceLoop(face);
        if (loop.size() < 12) return false;
        Vec3 centre(0.0);
        for (int vertex : loop) centre += vertices_[vertex].position;
        centre /= static_cast<double>(loop.size());
        const Vec3 normal = faces_[face].normal;
        const double radius = glm::distance(vertices_[loop.front()].position, centre);
        if (radius <= kGeometryEpsilon) return false;
        for (int vertex : loop) {
            const Vec3& point = vertices_[vertex].position;
            if (std::abs(glm::dot(point - centre, normal)) > radius * 1e-3) return false;
            if (std::abs(glm::distance(point, centre) - radius) > radius * 1e-3) return false;
        }
        return true;
    };
    if (isEdgeSmooth(hA) || isEdgeSmooth(hB) || onCurvedSurface(faceA) ||
        onCurvedSurface(faceB))
        return RouterRefusal::CurvedEdge;

    const Vec3 normalA = faces_[faceA].normal;
    const Vec3 normalB = faces_[faceB].normal;
    const double normalDot = glm::dot(normalA, normalB);
    if (normalDot > 1.0 - kParallelTolerance || normalDot < -1.0 + kParallelTolerance)
        return RouterRefusal::CoplanarFaces;

    const int a = halfEdges_[hA].origin;
    const int b = halfEdges_[hB].origin;
    const Vec3 posA = vertices_[a].position;
    const Vec3 posB = vertices_[b].position;
    const Vec3 edgeVec = posB - posA;
    const double edgeLength = glm::length(edgeVec);
    if (edgeLength <= kGeometryEpsilon) return RouterRefusal::InvalidEdge;
    if (edgeLength < 1e-4) return RouterRefusal::TooShort;
    const Vec3 E = edgeVec / edgeLength;

    // A bit set in from the edge cuts a closed groove in the reference face, so
    // its profile has to start and end on that face.
    if (bit.inset > kGeometryEpsilon && (profile.front().y > kGeometryEpsilon ||
                                         profile.back().y > kGeometryEpsilon))
        return RouterRefusal::InvalidEdge;

    if (glm::dot(glm::cross(normalA, normalB), E) <= kPlaneTolerance)
        return RouterRefusal::ConcaveEdge;

    const Vec3 TA = glm::normalize(glm::cross(normalA, E));
    const Vec3 TB = glm::normalize(glm::cross(E, normalB));

    double maxAcross = 0.0;
    double maxDown = 0.0;
    for (const glm::dvec2& point : profile) {
        maxAcross = std::max(maxAcross, point.x);
        maxDown = std::max(maxDown, point.y);
    }
    if (maxAcross <= kGeometryEpsilon || maxDown <= kGeometryEpsilon)
        return RouterRefusal::InvalidEdge;
    const double extent = std::max(maxAcross, maxDown);
    const double priorReachA = routerCutReachNear(posA, extent * 0.5);
    const double priorReachB = routerCutReachNear(posB, extent * 0.5);
    // The fit test is skipped only where the new profile is no larger than the
    // cut it meets: an over-large bit must still be refused at a corner.
    const bool priorA = priorReachA > 0.0 && extent <= priorReachA + kWeldTolerance;
    const bool priorB = priorReachB > 0.0 && extent <= priorReachB + kWeldTolerance;
    // The profile has to fit on both faces beside the edge. Measure from both
    // ends of the edge itself rather than from the next loop vertex: an
    // earlier router cut shortens the neighbouring edge, its end vertices no
    // longer describe how far the faces reach.
    if ((!priorA && !pointWithinFace(faceA, posA + TA * maxAcross)) ||
        (!priorB && !pointWithinFace(faceA, posB + TA * maxAcross)) ||
        (!priorA && !pointWithinFace(faceB, posA + TB * maxDown)) ||
        (!priorB && !pointWithinFace(faceB, posB + TB * maxDown)))
        return RouterRefusal::RadiusTooLarge;

    const auto hasDirectedEdge = [](const std::vector<int>& loop, int from, int to) {
        const int count = static_cast<int>(loop.size());
        for (int i = 0; i < count; ++i) {
            if (loop[i] == from && loop[(i + 1) % count] == to) return true;
        }
        return false;
    };
    if (!hasDirectedEdge(faceLoop(faceA), a, b) || !hasDirectedEdge(faceLoop(faceB), b, a))
        return RouterRefusal::OpeningBoundary;

    return RouterRefusal::None;
}

int Mesh::routerEdge(int halfEdge, const RouterBit& bit, RouterRefusal* refusal)
{
    WB_PROFILE_SCOPE("Mesh::routerEdge");
    const auto refuse = [refusal](RouterRefusal reason) {
        if (refusal) *refusal = reason;
        return -1;
    };
    if (refusal) *refusal = RouterRefusal::None;

    if (halfEdge < 0 || halfEdge >= halfEdgeCount()) return refuse(RouterRefusal::InvalidEdge);
    const std::vector<glm::dvec2> profile = routerProfile(bit);
    if (profile.size() < 2) return refuse(RouterRefusal::InvalidEdge);

    const int hA = halfEdge;
    const int hB = halfEdges_[hA].twin;
    if (hB < 0) return refuse(RouterRefusal::BorderEdge);

    const int faceA = halfEdges_[hA].face;
    const int faceB = halfEdges_[hB].face;
    if (faceA < 0 || faceB < 0 || faceA == faceB) return refuse(RouterRefusal::InvalidEdge);

    const auto onCurvedSurface = [&](int face) {
        if (smoothSurfaceFaces(face).size() >= 3) return true;
        const std::vector<int> loop = faceLoop(face);
        if (loop.size() < 12) return false;
        Vec3 centre(0.0);
        for (int vertex : loop) centre += vertices_[vertex].position;
        centre /= static_cast<double>(loop.size());
        const Vec3 normal = faces_[face].normal;
        const double radius = glm::distance(vertices_[loop.front()].position, centre);
        if (radius <= kGeometryEpsilon) return false;
        for (int vertex : loop) {
            const Vec3& point = vertices_[vertex].position;
            if (std::abs(glm::dot(point - centre, normal)) > radius * 1e-3) return false;
            if (std::abs(glm::distance(point, centre) - radius) > radius * 1e-3) return false;
        }
        return true;
    };
    if (isEdgeSmooth(hA) || isEdgeSmooth(hB) || onCurvedSurface(faceA) ||
        onCurvedSurface(faceB))
        return refuse(RouterRefusal::CurvedEdge);

    const Vec3 normalA = faces_[faceA].normal;
    const Vec3 normalB = faces_[faceB].normal;
    const double normalDot = glm::dot(normalA, normalB);
    if (normalDot > 1.0 - kParallelTolerance || normalDot < -1.0 + kParallelTolerance)
        return refuse(RouterRefusal::CoplanarFaces);

    const int a = halfEdges_[hA].origin;
    const int b = halfEdges_[hB].origin;
    const Vec3 posA = vertices_[a].position;
    const Vec3 posB = vertices_[b].position;
    const int idA = vertices_[a].id;
    const int idB = vertices_[b].id;
    const Vec3 edgeVec = posB - posA;
    const double edgeLength = glm::length(edgeVec);
    if (edgeLength <= kGeometryEpsilon) return refuse(RouterRefusal::InvalidEdge);
    if (edgeLength < 1e-4) return refuse(RouterRefusal::TooShort);
    const Vec3 E = edgeVec / edgeLength;

    const Vec3 TA = glm::normalize(glm::cross(normalA, E));
    const Vec3 TB = glm::normalize(glm::cross(E, normalB));

    const Vec3 crossN = glm::cross(normalA, normalB);
    if (glm::dot(crossN, E) <= kPlaneTolerance) return refuse(RouterRefusal::ConcaveEdge);

    // A bit set in from the edge leaves the edge untouched and cuts a closed
    // groove in the reference face. That needs a profile that starts and ends
    // on that face, since each end is the lip of the groove's mouth.
    const bool pocketCut = bit.inset > kGeometryEpsilon;
    if (pocketCut && (profile.front().y > kGeometryEpsilon ||
                      profile.back().y > kGeometryEpsilon))
        return refuse(RouterRefusal::InvalidEdge);

    double maxAcross = 0.0;
    double maxDown = 0.0;
    for (const glm::dvec2& point : profile) {
        maxAcross = std::max(maxAcross, point.x);
        maxDown = std::max(maxDown, point.y);
    }
    if (maxAcross <= kGeometryEpsilon || maxDown <= kGeometryEpsilon)
        return refuse(RouterRefusal::InvalidEdge);
    const double extent = std::max(maxAcross, maxDown);
    const double priorReachA = routerCutReachNear(posA, extent * 0.5);
    const double priorReachB = routerCutReachNear(posB, extent * 0.5);
    // The fit test is skipped only where the new profile is no larger than the
    // cut it meets: an over-large bit must still be refused at a corner.
    const bool priorA = priorReachA > 0.0 && extent <= priorReachA + kWeldTolerance;
    const bool priorB = priorReachB > 0.0 && extent <= priorReachB + kWeldTolerance;
    if ((!priorA && !pointWithinFace(faceA, posA + TA * maxAcross)) ||
        (!priorB && !pointWithinFace(faceA, posB + TA * maxAcross)) ||
        (!priorA && !pointWithinFace(faceB, posA + TB * maxDown)) ||
        (!priorB && !pointWithinFace(faceB, posB + TB * maxDown))) {
        return refuse(RouterRefusal::RadiusTooLarge);
    }

    const auto hasDirectedEdge = [](const std::vector<int>& loop, int from, int to) {
        const int count = static_cast<int>(loop.size());
        for (int i = 0; i < count; ++i) {
            if (loop[i] == from && loop[(i + 1) % count] == to) return true;
        }
        return false;
    };
    if (!hasDirectedEdge(faceLoop(faceA), a, b) || !hasDirectedEdge(faceLoop(faceB), b, a))
        return refuse(RouterRefusal::OpeningBoundary);

    const auto pointAt = [&](const glm::dvec2& flat, const Vec3& origin) {
        return origin + TA * flat.x + TB * flat.y;
    };

    // When an earlier router cut shortened this edge, the neighbouring cut
    // face reaches past this end along the edge direction. Extend the cut
    // prism into it and clip the new profile faces against that face's plane
    // so the two cuts meet along a clean miter instead of a flat overlap.
    std::vector<int> neighborFaces;
    const double neighborRadius = std::max(maxAcross, maxDown) * 2.0;
    const auto collectNeighbors = [&](const Vec3& position, const Vec3& outward,
                                      double& reach) {
        reach = 0.0;
        for (int f = 0; f < faceCount(); ++f) {
            if (f == faceA || f == faceB) continue;
            const Vec3 normal = faces_[f].normal;
            if (std::abs(glm::dot(normal, normalA)) > 1.0 - kParallelTolerance ||
                std::abs(glm::dot(normal, normalB)) > 1.0 - kParallelTolerance)
                continue;
            const std::vector<int> loop = faceLoop(f);
            bool near = false;
            for (int v : loop) {
                if (glm::distance(vertices_[v].position, position) <= neighborRadius) {
                    near = true;
                    break;
                }
            }
            if (!near) continue;
            double faceReach = 0.0;
            for (int v : loop)
                faceReach = std::max(faceReach, glm::dot(vertices_[v].position - position, outward));
            reach = std::max(reach, faceReach);
            if (std::find(neighborFaces.begin(), neighborFaces.end(), f) == neighborFaces.end())
                neighborFaces.push_back(f);
        }
        const double limit = std::max(maxAcross, maxDown);
        reach = std::min(reach, limit);
    };
    double extA = 0.0;
    double extB = 0.0;
    collectNeighbors(posA, -E, extA);
    collectNeighbors(posB, E, extB);

    // The cut profile is fanned from the original edge corner into convex
    // triangular prisms and each prism is subtracted from the model. Trimming
    // the faces this way lets a new cut meet an earlier strip along a clean
    // miter instead of bending that strip's polygon.
    const auto capWorld = [&](const Vec3& corner) {
        std::vector<Vec3> points;
        points.reserve(profile.size() + 1);
        if (!pocketCut) points.push_back(corner);
        for (const glm::dvec2& point : profile) points.push_back(pointAt(point, corner));
        return points;
    };
    const auto capCovered = [&](const std::vector<Vec3>& points) {
        Vec3 centroid(0.0);
        for (const Vec3& point : points) centroid += point;
        centroid /= static_cast<double>(points.size());
        for (int f = 0; f < faceCount(); ++f) {
            const int start = faces_[f].halfEdge;
            if (start < 0) continue;
            const Vec3 origin = vertices_[halfEdges_[start].origin].position;
            const Vec3 normal = faces_[f].normal;
            bool onPlane = true;
            for (const Vec3& point : points) {
                if (std::abs(glm::dot(point - origin, normal)) > kPlaneTolerance) {
                    onPlane = false;
                    break;
                }
            }
            if (!onPlane || !pointWithinFace(f, centroid)) continue;
            bool inside = true;
            for (const Vec3& point : points) {
                if (!pointWithinFace(f, point)) {
                    inside = false;
                    break;
                }
            }
            if (inside) return true;
        }
        return false;
    };
    const bool needCapA = extA <= kPlaneTolerance && !capCovered(capWorld(posA));
    const bool needCapB = extB <= kPlaneTolerance && !capCovered(capWorld(posB));
    const bool hasColor = hasFaceColor(faceA);
    const Vec3 color = hasColor ? faceColor(faceA) : Vec3(0.0);
    const FaceFinish finish = faceFinish(faceA);
    const int referenceFaceId = faces_[faceA].id;
    const int bearingFaceId = faces_[faceB].id;

    // Earlier cuts that meet this edge end: each removed void is the union of
    // the triangular prisms fanned from the old edge corner over its profile.
    // A new strip is clipped outside each prism so it meets the old cut directly.
    struct CutHalfspace {
        Vec3 normal{0.0};
        double offset = 0.0;
    };
    using CutPrism = std::vector<CutHalfspace>;
    const bool useVoidClip = bit.kind == RouterBitKind::RoundNose ||
                             bit.kind == RouterBitKind::Cove ||
                             bit.kind == RouterBitKind::VGroove ||
                             bit.kind == RouterBitKind::RomanOgee ||
                             bit.kind == RouterBitKind::DoubleRoman;
    std::vector<CutPrism> cutPrisms;
    for (const RouterCutRecord& cut : routerCuts_) {
        if (!useVoidClip) break;
        bool near = false;
        const int ends[2] = {cut.aVertex, cut.bVertex};
        for (int end = 0; end < 2; ++end) {
            const int index = vertexIndexById(ends[end]);
            const Vec3 p = index >= 0 ? vertices_[static_cast<std::size_t>(index)].position
                                      : (end == 0 ? cut.aPosition : cut.bPosition);
            // The earlier cut may have trimmed the new edge back by exactly its
            // reach at the shared corner, so include a small tolerance or the
            // corner prism is missed and the strips are left unclipped.
            const double limit = cut.reach + extent + kWeldTolerance * 4.0;
            if (glm::distance(p, posA) <= limit || glm::distance(p, posB) <= limit)
                near = true;
        }
        if (!near || cut.profile.size() < 2) continue;
        const int ia = vertexIndexById(cut.aVertex);
        const int ib = vertexIndexById(cut.bVertex);
        const int refFace = faceIndexById(cut.referenceFaceId);
        const int bearFace = faceIndexById(cut.bearingFaceId);
        if (refFace < 0 || bearFace < 0) continue;
        const Vec3 oldA = ia >= 0 ? vertices_[static_cast<std::size_t>(ia)].position
                                  : cut.aPosition;
        const Vec3 oldB = ib >= 0 ? vertices_[static_cast<std::size_t>(ib)].position
                                  : cut.bPosition;
        if (glm::length(oldB - oldA) <= kGeometryEpsilon) continue;
        const Vec3 oldE = glm::normalize(oldB - oldA);
        const Vec3 oldTA =
            glm::normalize(glm::cross(faces_[static_cast<std::size_t>(refFace)].normal, oldE));
        const Vec3 oldTB =
            glm::normalize(glm::cross(oldE, faces_[static_cast<std::size_t>(bearFace)].normal));
        // A cut at the edge fans its void from the shared corner; a groove set
        // in from the edge fans it from the first profile point, because the
        // material between the edge and the groove stays.
        const glm::dvec2 fanOrigin = cut.pocket ? cut.profile.front() : glm::dvec2(0.0, 0.0);
        std::vector<glm::dvec2> fan{fanOrigin};
        for (const glm::dvec2& p : cut.profile) fan.push_back(p);
        for (std::size_t t = 0; t + 1 < fan.size(); ++t) {
            glm::dvec2 a = fan[t] - fanOrigin;
            glm::dvec2 b = fan[t + 1] - fanOrigin;
            const double twice = a.x * b.y - b.x * a.y;
            if (std::abs(twice) <= kOrientationEpsilon) continue;
            if (twice < 0.0) std::swap(a, b);
            a += fanOrigin;
            b += fanOrigin;
            const glm::dvec2 pts[3] = {fanOrigin, a, b};
            CutPrism prism;
            for (int e = 0; e < 3; ++e) {
                const glm::dvec2 p = pts[e];
                const glm::dvec2 q = pts[(e + 1) % 3];
                const double ax = -(q.y - p.y);
                const double bx = q.x - p.x;
                const double c = (q.y - p.y) * p.x - (q.x - p.x) * p.y;
                const Vec3 normal = ax * oldTA + bx * oldTB;
                prism.push_back({normal, c - glm::dot(oldA, normal)});
            }
            cutPrisms.push_back(std::move(prism));
        }
    }

    Mesh scratch = *this;

    // Remember the faces as they were before the cut: trimming and prism
    // clipping split the touched faces into coplanar pieces. The pieces are
    // merged again at the end so the cut surfaces do not show those internal
    // edges at a corner.
    std::map<int, std::vector<Vec3>> originalFaceOutline;
    for (int f = 0; f < scratch.faceCount(); ++f) {
        std::vector<Vec3> outline;
        for (int v : scratch.faceLoop(f)) outline.push_back(scratch.vertices_[v].position);
        originalFaceOutline.emplace(scratch.faceId(f), std::move(outline));
    }

    // Free edges the mesh already had before this cut, by vertex id pair. The
    // rim closure must not cap an opening or open border that was already there.
    std::vector<std::pair<int, int>> preExistingFree;
    for (const HalfEdge& edge : halfEdges_) {
        if (edge.twin >= 0 || edge.next < 0) continue;
        const int fromId = vertices_[edge.origin].id;
        const int toId = vertices_[halfEdges_[edge.next].origin].id;
        preExistingFree.emplace_back(std::min(fromId, toId), std::max(fromId, toId));
    }
    const auto wasFreeBefore = [&](int fromId, int toId) {
        const std::pair<int, int> key(std::min(fromId, toId), std::max(fromId, toId));
        return std::find(preExistingFree.begin(), preExistingFree.end(), key) !=
               preExistingFree.end();
    };

    const auto coords = [&](const Vec3& point) {
        const Vec3 relative = point - posA;
        return glm::dvec2(glm::dot(relative, TA), glm::dot(relative, TB));
    };
    const auto clipPolygon = [](std::vector<Vec3> polygon, const auto& value, double epsilon) {
        if (polygon.empty()) return polygon;
        std::vector<Vec3> out;
        const std::size_t count = polygon.size();
        for (std::size_t i = 0; i < count; ++i) {
            const Vec3& cur = polygon[i];
            const Vec3& next = polygon[(i + 1) % count];
            const double fc = value(cur);
            const double fn = value(next);
            const bool curIn = fc >= -epsilon;
            const bool nextIn = fn >= -epsilon;
            if (curIn) out.push_back(cur);
            if (curIn != nextIn) {
                const double denominator = fc - fn;
                if (std::abs(denominator) > 1e-15)
                    out.push_back(cur + (next - cur) * (fc / denominator));
            }
        }
        std::vector<Vec3> cleaned;
        for (const Vec3& point : out) {
            if (cleaned.empty() || glm::distance(cleaned.back(), point) > kGeometryEpsilon)
                cleaned.push_back(point);
        }
        if (cleaned.size() > 1 && glm::distance(cleaned.front(), cleaned.back()) <= kGeometryEpsilon)
            cleaned.pop_back();
        // Drop collinear points, including a zero-width spike left where the
        // polygon runs out along an edge it shares with the clip boundary.
        for (bool changed = true; changed && cleaned.size() >= 3;) {
            changed = false;
            for (std::size_t i = 0; i < cleaned.size(); ++i) {
                const Vec3& prev = cleaned[(i + cleaned.size() - 1) % cleaned.size()];
                const Vec3& cur = cleaned[i];
                const Vec3& next = cleaned[(i + 1) % cleaned.size()];
                const Vec3 stepA = cur - prev;
                const Vec3 stepB = next - cur;
                const double lenA = glm::length(stepA);
                const double lenB = glm::length(stepB);
                if (lenA <= kOrientationEpsilon || lenB <= kOrientationEpsilon ||
                    glm::length(glm::cross(stepA, stepB)) <= 1e-10 * lenA * lenB) {
                    cleaned.erase(cleaned.begin() + static_cast<std::ptrdiff_t>(i));
                    changed = true;
                    break;
                }
            }
        }
        return cleaned;
    };

    // Subtracts one convex polygon from the planar surface it lies on, the same
    // way push/pull trims faces around a recess.
    const auto subtractFromPlane = [&](const Vec3& planeNormal, const Vec3& planeOrigin,
                                       const std::vector<Vec3>& polygon) -> bool {
        std::vector<Vec3> cleaned;
        for (const Vec3& point : polygon) {
            if (cleaned.empty() || glm::distance(cleaned.back(), point) > kWeldTolerance)
                cleaned.push_back(point);
        }
        while (cleaned.size() > 1 &&
               glm::distance(cleaned.front(), cleaned.back()) <= kWeldTolerance)
            cleaned.pop_back();
        if (cleaned.size() < 3) return true;

        const Vec3 unitNormal = glm::normalize(planeNormal);
        const Vec3 helper = std::abs(unitNormal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0)
                                                         : Vec3(0.0, 1.0, 0.0);
        const Vec3 pu = glm::normalize(glm::cross(helper, unitNormal));
        const Vec3 pv = glm::cross(unitNormal, pu);
        const auto project = [&](const Vec3& point) {
            const Vec3 d = point - planeOrigin;
            return glm::dvec2(glm::dot(d, pu), glm::dot(d, pv));
        };
        std::vector<glm::dvec2> poly2;
        poly2.reserve(cleaned.size());
        for (const Vec3& point : cleaned) poly2.push_back(project(point));
        Vec3 average(0.0);
        for (const Vec3& point : cleaned) average += point;
        const glm::dvec2 centroid2 = project(average / static_cast<double>(cleaned.size()));

        const auto buildRings = [&](int target,
                                    std::vector<std::vector<glm::dvec2>>& out) {
            out.clear();
            for (const std::vector<int>& ring : scratch.faceLoops(target)) {
                std::vector<glm::dvec2> flat;
                flat.reserve(ring.size());
                for (int vertex : ring)
                    flat.push_back(project(scratch.vertices_[vertex].position));
                out.push_back(std::move(flat));
            }
        };
        const auto pointStrictlyInRings =
            [&](const std::vector<std::vector<glm::dvec2>>& all, const glm::dvec2& point) {
                if (all.empty() || !pointInPolygon2(all.front(), point)) return false;
                for (std::size_t hi = 1; hi < all.size(); ++hi)
                    if (pointInPolygon2(all[hi], point)) return false;
                for (const std::vector<glm::dvec2>& ring : all) {
                    for (std::size_t i = 0; i < ring.size(); ++i) {
                        if (pointOnSegment2(ring[i], ring[(i + 1) % ring.size()], point, kGeometryEpsilon))
                            return false;
                    }
                }
                return true;
            };
        const auto pointInsideOrOn = [&](const std::vector<glm::dvec2>& ring,
                                         const glm::dvec2& point) {
            if (pointInPolygon2(ring, point)) return true;
            for (std::size_t i = 0; i < ring.size(); ++i) {
                if (pointOnSegment2(ring[i], ring[(i + 1) % ring.size()], point, kPlaneTolerance))
                    return true;
            }
            return false;
        };

        for (int pass = 0; pass < 16; ++pass) {
            int target = -1;
            for (int f = 0; f < scratch.faceCount(); ++f) {
                if (glm::dot(scratch.faces_[f].normal, unitNormal) < 1.0 - kParallelTolerance) continue;
                const int start = scratch.faces_[f].halfEdge;
                if (start < 0 || start >= scratch.halfEdgeCount()) continue;
                const Vec3 fOrigin =
                    scratch.vertices_[scratch.halfEdges_[start].origin].position;
                if (std::abs(glm::dot(fOrigin - planeOrigin, unitNormal)) > kRimPlanarTolerance) continue;
                std::vector<std::vector<glm::dvec2>> targetRings;
                buildRings(f, targetRings);
                if (pointStrictlyInRings(targetRings, centroid2)) {
                    target = f;
                    break;
                }
            }
            if (target < 0) return pass > 0;
            std::vector<std::vector<glm::dvec2>> targetRings;
            buildRings(target, targetRings);
            bool strictlyInterior = pointStrictlyInRings(targetRings, centroid2);
            for (const glm::dvec2& point : poly2) {
                if (!pointStrictlyInRings(targetRings, point)) strictlyInterior = false;
            }
            for (std::size_t i = 0; i < poly2.size(); ++i) {
                const glm::dvec2 mid = (poly2[i] + poly2[(i + 1) % poly2.size()]) * 0.5;
                if (!pointStrictlyInRings(targetRings, mid)) strictlyInterior = false;
            }
            if (strictlyInterior) {
                const int innerFace = scratch.splitFaceByInnerLoop(target, cleaned);
                if (innerFace < 0) return false;
                if (!scratch.removeFace(innerFace)) return false;
                continue;
            }
            if (scratch.splitFaceByPolygon(target, cleaned, true) < 0) return false;
            // Every coplanar cell that lies wholly inside the polygon goes. They
            // are all found first and then removed in one rebuild, rather than
            // rebuilding the whole mesh once per removed cell.
            std::vector<int> cutCells;
            for (int f = 0; f < scratch.faceCount(); ++f) {
                    if (glm::dot(scratch.faces_[f].normal, unitNormal) < 1.0 - kParallelTolerance) continue;
                    const int start = scratch.faces_[f].halfEdge;
                    if (start < 0) continue;
                    const Vec3 fOrigin =
                        scratch.vertices_[scratch.halfEdges_[start].origin].position;
                    if (std::abs(glm::dot(fOrigin - planeOrigin, unitNormal)) > kRimPlanarTolerance) continue;
                    std::vector<std::vector<glm::dvec2>> cellRings;
                    buildRings(f, cellRings);
                    if (cellRings.empty() || cellRings.front().size() < 3) continue;
                    bool allInside = true;
                    for (const glm::dvec2& point : cellRings.front()) {
                        if (!pointInsideOrOn(poly2, point)) {
                            allInside = false;
                            break;
                        }
                    }
                    if (!allInside) continue;
                    if (!pointInPolygon2(poly2, project(scratch.faceCenter(f)))) continue;
                    cutCells.push_back(f);
            }
            if (cutCells.empty()) return false;
            if (!scratch.removeFaces(cutCells)) return false;
        }
        return false;
    };

    for (std::size_t k = 0; k + 1 < profile.size(); ++k) {
        glm::dvec2 c0 = pocketCut ? profile.front() : glm::dvec2(0.0, 0.0);
        glm::dvec2 c1 = profile[k];
        glm::dvec2 c2 = profile[k + 1];
        if (std::abs(cross2(c1 - c0, c2 - c0)) <= kOrientationEpsilon) continue;
        if (cross2(c1 - c0, c2 - c0) < 0.0) std::swap(c1, c2);
        const auto clipToPrism = [&](std::vector<Vec3> polygon) {
            polygon = clipPolygon(std::move(polygon), [&](const Vec3& point) {
                return glm::dot(point - posA, E) + extA;
            }, kGeometryEpsilon);
            polygon = clipPolygon(std::move(polygon), [&](const Vec3& point) {
                return edgeLength + extB - glm::dot(point - posA, E);
            }, kGeometryEpsilon);
            polygon = clipPolygon(std::move(polygon), [&](const Vec3& point) {
                return cross2(c1 - c0, coords(point) - c0);
            }, kOrientationEpsilon);
            polygon = clipPolygon(std::move(polygon), [&](const Vec3& point) {
                return cross2(c2 - c1, coords(point) - c1);
            }, kOrientationEpsilon);
            polygon = clipPolygon(std::move(polygon), [&](const Vec3& point) {
                return cross2(c0 - c2, coords(point) - c2);
            }, kOrientationEpsilon);
            return polygon;
        };

        std::vector<int> ids;
        ids.reserve(static_cast<std::size_t>(scratch.faceCount()));
        for (const Face& face : scratch.faces_) ids.push_back(face.id);
        for (int id : ids) {
            const int f = scratch.faceIndexById(id);
            if (f < 0) continue;
            const std::vector<int> loop = scratch.faceLoop(f);
            if (loop.size() < 3) continue;
            std::vector<Vec3> facePolygon;
            facePolygon.reserve(loop.size());
            for (int vertex : loop)
                facePolygon.push_back(scratch.vertices_[vertex].position);
            const std::vector<Vec3> cut = clipToPrism(std::move(facePolygon));
            if (cut.size() < 3) continue;
            Vec3 areaVector(0.0);
            for (std::size_t i = 1; i + 1 < cut.size(); ++i)
                areaVector += glm::cross(cut[i] - cut[0], cut[i + 1] - cut[0]);
            if (0.5 * glm::length(areaVector) <= kOrientationEpsilon) continue;
            const Vec3 normal = scratch.faces_[f].normal;
            const Vec3 origin = scratch.vertices_[loop.front()].position;
            if (!subtractFromPlane(normal, origin, cut)) return refuse(RouterRefusal::RebuildFailed);
        }
    }

    // Build the new profile strips over the extended span, then clip each strip
    // to the neighbouring cut faces' planes so the strips miter into them.
    const Vec3 startA = posA - E * extA;
    const Vec3 startB = posB + E * extB;
    const Vec3 middle = (posA + posB) * 0.5;
    std::vector<std::vector<Vec3>> profilePolygons;
    for (std::size_t k = 0; k + 1 < profile.size(); ++k) {
        std::vector<Vec3> polygon = {pointAt(profile[k], startA),
                                     pointAt(profile[k + 1], startA),
                                     pointAt(profile[k + 1], startB),
                                     pointAt(profile[k], startB)};
        Vec3 areaVector(0.0);
        for (std::size_t i = 1; i + 1 < polygon.size(); ++i)
            areaVector += glm::cross(polygon[i] - polygon[0], polygon[i + 1] - polygon[0]);
        if (0.5 * glm::length(areaVector) <= kOrientationEpsilon) continue;
        const Vec3 polygonNormal = glm::normalize(areaVector);
        if (useVoidClip) {
            // Subtract each old triangular prism from the strip. The strip is
            // convex, so it splits into one convex piece per half-space.
            std::vector<std::vector<Vec3>> pieces{polygon};
            for (const CutPrism& prism : cutPrisms) {
                std::vector<std::vector<Vec3>> nextPieces;
                for (std::vector<Vec3> piece : pieces) {
                    for (const CutHalfspace& plane : prism) {
                        const auto value = [&](const Vec3& point) {
                            return glm::dot(point, plane.normal) + plane.offset;
                        };
                        std::vector<Vec3> outside = clipPolygon(
                            piece, [&](const Vec3& point) { return -value(point); }, kGeometryEpsilon);
                        if (outside.size() >= 3) nextPieces.push_back(std::move(outside));
                        piece = clipPolygon(std::move(piece), value, kGeometryEpsilon);
                        if (piece.size() < 3) break;
                    }
                }
                pieces = std::move(nextPieces);
                if (pieces.empty()) break;
            }
            for (std::vector<Vec3>& piece : pieces) {
                if (piece.size() < 3) continue;
                areaVector = Vec3(0.0);
                for (std::size_t i = 1; i + 1 < piece.size(); ++i)
                    areaVector += glm::cross(piece[i] - piece[0], piece[i + 1] - piece[0]);
                if (0.5 * glm::length(areaVector) <= kOrientationEpsilon) continue;
                profilePolygons.push_back(std::move(piece));
            }
            continue;
        }
        // A strip parallel to the reference face (the flat land a rabbet bit
        // leaves) keeps its full span and meets the earlier cut by trimming
        // that cut, not by being clipped away.
        const bool clipToNeighbors = std::abs(glm::dot(polygonNormal, normalA)) < 1.0 - kParallelTolerance;
        if (clipToNeighbors) {
            const Vec3 reference = pointAt((profile[k] + profile[k + 1]) * 0.5, middle);
            for (int nf : neighborFaces) {
                const int start = faces_[nf].halfEdge;
                if (start < 0) continue;
                const Vec3 planeNormal = faces_[nf].normal;
                const Vec3 planeOrigin = vertices_[halfEdges_[start].origin].position;
                const double side = glm::dot(reference - planeOrigin, planeNormal);
                if (std::abs(side) <= kGeometryEpsilon) continue;
                const double sign = side > 0.0 ? 1.0 : -1.0;
                polygon = clipPolygon(std::move(polygon), [&](const Vec3& point) {
                    return sign * glm::dot(point - planeOrigin, planeNormal);
                }, kGeometryEpsilon);
                if (polygon.size() < 3) break;
            }
        }
        if (polygon.size() < 3) continue;
        areaVector = Vec3(0.0);
        for (std::size_t i = 1; i + 1 < polygon.size(); ++i)
            areaVector += glm::cross(polygon[i] - polygon[0], polygon[i + 1] - polygon[0]);
        if (0.5 * glm::length(areaVector) <= kOrientationEpsilon) continue;
        profilePolygons.push_back(std::move(polygon));
    }

    // Split any existing edge a new profile or cap vertex lands on, so the new
    // faces share a full edge instead of meeting at a T-junction.
    std::vector<Vec3> newPoints;
    for (const std::vector<Vec3>& polygon : profilePolygons) {
        for (const Vec3& point : polygon) newPoints.push_back(point);
    }
    for (const Vec3& point : newPoints) {
        for (int guard = 0; guard < 64; ++guard) {
            bool split = false;
            for (int h = 0; h < scratch.halfEdgeCount(); ++h) {
                const HalfEdge& edge = scratch.halfEdges_[h];
                if (edge.next < 0) continue;
                const int from = edge.origin;
                const int to = scratch.halfEdges_[edge.next].origin;
                const Vec3& edgeA = scratch.vertices_[from].position;
                const Vec3& edgeB = scratch.vertices_[to].position;
                const Vec3 ab = edgeB - edgeA;
                const double lengthSquared = glm::dot(ab, ab);
                if (lengthSquared <= kGeometryEpsilon) continue;
                const double t = glm::dot(point - edgeA, ab) / lengthSquared;
                if (t <= 1e-5 || t >= 1.0 - 1e-5) continue;
                if (glm::distance(edgeA + ab * t, point) > kWeldTolerance * 4.0) continue;
                if (scratch.insertVertexOnEdge(from, to, point) < 0)
                    return refuse(RouterRefusal::RebuildFailed);
                split = true;
                break;
            }
            if (!split) break;
        }
    }

    // Put every existing vertex that lies on a new face's edge into that
    // polygon, so old edges end at full edges instead of T-junctions.
    const auto insertExistingVertices = [&](std::vector<Vec3>& polygon) {
        std::vector<Vec3> expanded;
        const std::size_t count = polygon.size();
        for (std::size_t i = 0; i < count; ++i) {
            const Vec3& cornerA = polygon[i];
            const Vec3& cornerB = polygon[(i + 1) % count];
            const Vec3 along = cornerB - cornerA;
            const double lengthSquared = glm::dot(along, along);
            expanded.push_back(cornerA);
            if (lengthSquared <= kGeometryEpsilon) continue;
            struct Hit {
                double t;
                Vec3 point;
            };
            std::vector<Hit> hits;
            for (int vi = 0; vi < scratch.vertexCount(); ++vi) {
                const Vec3& p = scratch.vertices_[static_cast<std::size_t>(vi)].position;
                const double t = glm::dot(p - cornerA, along) / lengthSquared;
                if (t <= 1e-6 || t >= 1.0 - 1e-6) continue;
                if (glm::distance(cornerA + along * t, p) > kWeldTolerance * 2.0) continue;
                bool duplicate = false;
                for (const Hit& hit : hits) {
                    if (std::abs(hit.t - t) <= 1e-6) {
                        duplicate = true;
                        break;
                    }
                }
                if (!duplicate) hits.push_back({t, cornerA + along * t});
            }
            std::sort(hits.begin(), hits.end(),
                      [](const Hit& left, const Hit& right) { return left.t < right.t; });
            for (const Hit& hit : hits) expanded.push_back(hit.point);
        }
        polygon = std::move(expanded);
    };

    std::vector<int> newFaceIds;
    for (std::vector<Vec3>& polygon : profilePolygons) {
        insertExistingVertices(polygon);
        std::vector<int> loop;
        loop.reserve(polygon.size());
        for (const Vec3& point : polygon) {
            const int vertex = scratch.addVertexWelded(point);
            if (loop.empty() || loop.back() != vertex) loop.push_back(vertex);
        }
        while (loop.size() > 1 && loop.front() == loop.back()) loop.pop_back();
        if (loop.size() < 3) continue;
        const int added = scratch.addFace(loop);
        // A strip that cannot be added leaves a gap the rim closure below
        // fills; it is usually a sliver the earlier cut already trimmed.
        if (added < 0) continue;
        newFaceIds.push_back(scratch.faceId(added));
    }

    const auto addCap = [&](const Vec3& corner, bool reverse) {
        std::vector<int> loop;
        if (!pocketCut) loop.push_back(scratch.addVertexWelded(corner));
        if (reverse) {
            for (std::size_t k = profile.size(); k-- > 0;)
                loop.push_back(scratch.addVertexWelded(pointAt(profile[k], corner)));
        } else {
            for (const glm::dvec2& point : profile)
                loop.push_back(scratch.addVertexWelded(pointAt(point, corner)));
        }
        const int added = scratch.addFace(loop);
        // A cap whose edge is already closed by a neighbouring face is a
        // duplicate; leave it to the rim closure.
        if (added < 0) return;
        newFaceIds.push_back(scratch.faceId(added));
    };
    if (needCapA) addCap(posA, true);
    if (needCapB) addCap(posB, false);

    {
        const double reach = std::max(maxAcross, maxDown) * 4.0;
        const Vec3 edgeVector = posB - posA;
        const double edgeLengthSquared = glm::dot(edgeVector, edgeVector);
        const auto nearCut = [&](const Vec3& point) {
            const double t = edgeLengthSquared > kGeometryEpsilon
                                 ? std::clamp(glm::dot(point - posA, edgeVector) /
                                                  edgeLengthSquared, 0.0, 1.0)
                                 : 0.0;
            return glm::distance(point, posA + edgeVector * t) <= reach;
        };
        // Closing a rim can expose a smaller one where a fan triangle failed,
        // so repeat until nothing more can be closed. Three passes is plenty
        // for the strips a router profile can produce at a corner.
        for (int pass = 0; pass < 3; ++pass) {
            std::vector<int> free;
            for (int h = 0; h < scratch.halfEdgeCount(); ++h)
                if (scratch.halfEdges_[h].twin < 0) free.push_back(h);
            if (free.empty()) break;
            std::vector<int> freeIndex(static_cast<std::size_t>(scratch.halfEdgeCount()), -1);
            for (std::size_t i = 0; i < free.size(); ++i)
                freeIndex[free[i]] = static_cast<int>(i);
            std::vector<std::vector<int>> incident(
                static_cast<std::size_t>(scratch.vertexCount()));
            for (int h : free) {
                incident[scratch.halfEdges_[h].origin].push_back(h);
                incident[scratch.halfEdges_[scratch.halfEdges_[h].next].origin].push_back(h);
            }
            std::vector<char> used(free.size(), 0);
            int addedThisPass = 0;
            for (std::size_t seed = 0; seed < free.size(); ++seed) {
                if (used[seed]) continue;
                const int startVertex = scratch.halfEdges_[free[seed]].origin;
                std::vector<int> loopVertices = {startVertex};
                int current = free[seed];
                bool closed = false;
                bool usesPreExisting = false;
                for (std::size_t guard = 0; guard <= free.size(); ++guard) {
                    used[static_cast<std::size_t>(freeIndex[current])] = 1;
                    const int fromId =
                        scratch.vertices_[scratch.halfEdges_[current].origin].id;
                    const int toId =
                        scratch.vertices_[scratch.halfEdges_[scratch.halfEdges_[current].next]
                                              .origin]
                            .id;
                    if (wasFreeBefore(fromId, toId)) usesPreExisting = true;
                    const int destination =
                        scratch.halfEdges_[scratch.halfEdges_[current].next].origin;
                    loopVertices.push_back(destination);
                    if (destination == startVertex) {
                        closed = true;
                        break;
                    }
                    int next = -1;
                    for (int candidate : incident[destination]) {
                        if (candidate == current) continue;
                        const int index = freeIndex[candidate];
                        if (index < 0 || used[static_cast<std::size_t>(index)]) continue;
                        next = candidate;
                        break;
                    }
                    if (next < 0) break;
                    current = next;
                }
                if (!closed || loopVertices.size() < 4 || usesPreExisting) continue;
                loopVertices.pop_back();
                std::vector<Vec3> points;
                bool near = true;
                for (int v : loopVertices) {
                    const Vec3 point = scratch.vertices_[v].position;
                    if (!nearCut(point)) {
                        near = false;
                        break;
                    }
                    points.push_back(point);
                }
                if (!near) continue;
                Vec3 normal(0.0);
                for (std::size_t i = 1; i + 1 < points.size(); ++i)
                    normal += glm::cross(points[i] - points[0], points[i + 1] - points[0]);
                if (glm::length(normal) <= kOrientationEpsilon) continue;
                normal = glm::normalize(normal);
                bool planar = true;
                for (const Vec3& point : points) {
                    if (std::abs(glm::dot(point - points[0], normal)) > kPlaneTolerance) {
                        planar = false;
                        break;
                    }
                }
                // The free half-edges run with the faces around the hole; the
                // missing face must use each edge the other way.
                std::reverse(loopVertices.begin(), loopVertices.end());
                if (planar) {
                    std::vector<int> face;
                    for (int v : loopVertices) {
                        if (face.empty() || face.back() != v) face.push_back(v);
                    }
                    while (face.size() > 1 && face.front() == face.back()) face.pop_back();
                    if (face.size() >= 3) {
                        const int added = scratch.addFace(face);
                        if (added >= 0) {
                            newFaceIds.push_back(scratch.faceId(added));
                            ++addedThisPass;
                        }
                    }
                } else {
                    Vec3 holeCentre(0.0);
                    for (int v : loopVertices) holeCentre += scratch.vertices_[v].position;
                    holeCentre /= static_cast<double>(loopVertices.size());
                    const int centreVertex = scratch.addVertexWelded(holeCentre);
                    for (std::size_t i = 0; i < loopVertices.size(); ++i) {
                        const int a = loopVertices[i];
                        const int b = loopVertices[(i + 1) % loopVertices.size()];
                        if (a == b || a == centreVertex || b == centreVertex) continue;
                        const std::vector<int> face = {a, b, centreVertex};
                        const int added = scratch.addFace(face);
                        if (added >= 0) {
                            newFaceIds.push_back(scratch.faceId(added));
                            ++addedThisPass;
                        }
                    }
                }
            }
            if (addedThisPass == 0) break;
        }
    }

    // Merge only the faces this cut created or changed, so pre-existing
    // coplanar edges elsewhere in the model keep their drawn lines.
    {
        std::vector<int> affected;
        for (int f = 0; f < scratch.faceCount(); ++f) {
            const int id = scratch.faceId(f);
            const auto found = originalFaceOutline.find(id);
            bool changed = found == originalFaceOutline.end();
            if (!changed) {
                std::vector<Vec3> outline;
                for (int v : scratch.faceLoop(f))
                    outline.push_back(scratch.vertices_[v].position);
                changed = outline.size() != found->second.size();
                for (std::size_t i = 0; !changed && i < outline.size(); ++i) {
                    const Vec3& point = outline[i];
                    const Vec3& before = found->second[i];
                    changed = point.x != before.x || point.y != before.y ||
                              point.z != before.z;
                }
            }
            if (changed) affected.push_back(f);
        }
        if (!affected.empty()) scratch.mergeCoplanarFaces(affected);
    }

    // Any free half-edge left must be one the mesh already had. A new one means
    // the cut left a hole; refuse instead of saving an open solid.
    for (int h = 0; h < scratch.halfEdgeCount(); ++h) {
        const HalfEdge& edge = scratch.halfEdges_[static_cast<std::size_t>(h)];
        if (edge.twin >= 0 || edge.next < 0) continue;
        const int fromId = scratch.vertices_[edge.origin].id;
        const int toId = scratch.vertices_[scratch.halfEdges_[edge.next].origin].id;
        if (!wasFreeBefore(fromId, toId)) return refuse(RouterRefusal::RebuildFailed);
    }

    std::string error;
    if (!scratch.validate(&error)) return refuse(RouterRefusal::RebuildFailed);
    RouterCutRecord record;
    record.aVertex = idA;
    record.bVertex = idB;
    record.aPosition = posA;
    record.bPosition = posB;
    record.reach = std::max(maxAcross, maxDown);
    record.referenceFaceId = referenceFaceId;
    record.bearingFaceId = bearingFaceId;
    record.profile = profile;
    record.pocket = pocketCut;
    scratch.routerCuts_.push_back(std::move(record));
    int firstNewId = -1;
    for (int id : newFaceIds) {
        if (scratch.faceIndexById(id) >= 0) {
            firstNewId = id;
            break;
        }
    }
    promoteDeltaToFullFallback();
    *this = std::move(scratch);
    for (int id : newFaceIds) {
        const int face = faceIndexById(id);
        if (face < 0) continue;
        if (hasColor) setFaceColor(face, color);
        if (finish != FaceFinish::Plain) setFaceFinish(face, finish);
    }
    return firstNewId >= 0 ? faceIndexById(firstNewId) : -1;
}

bool Mesh::pointIsInsideFace(int face, const Vec3& point) const
{
    const std::vector<int> loop = faceLoop(face);
    if (loop.size() < 3) return false;

    const Vec3 normal = faces_[face].normal;
    const Vec3 origin = vertices_[loop.front()].position;
    if (std::abs(glm::dot(point - origin, normal)) > kPlaneTolerance) return false;

    const Vec3 helper = std::abs(normal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 1.0, 0.0);
    const Vec3 u = glm::normalize(glm::cross(helper, normal));
    const Vec3 v = glm::cross(normal, u);
    const Vec3 relative = point - origin;
    const glm::dvec2 query(glm::dot(relative, u), glm::dot(relative, v));

    bool inside = false;
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const Vec3& a3 = vertices_[loop[i]].position;
        const Vec3& b3 = vertices_[loop[(i + 1) % loop.size()]].position;
        const Vec3 aRelative = a3 - origin;
        const Vec3 bRelative = b3 - origin;
        const glm::dvec2 a(glm::dot(aRelative, u), glm::dot(aRelative, v));
        const glm::dvec2 b(glm::dot(bRelative, u), glm::dot(bRelative, v));
        const glm::dvec2 edge = b - a;
        const glm::dvec2 toQuery = query - a;
        const double edgeLengthSquared = glm::dot(edge, edge);
        const double cross = edge.x * toQuery.y - edge.y * toQuery.x;
        if (std::abs(cross) <= kGeometryEpsilon && edgeLengthSquared > kGeometryEpsilon) {
            const double along = glm::dot(toQuery, edge) / edgeLengthSquared;
            if (along >= 0.0 && along <= 1.0) return false;  // shared boundary only
        }

        if ((a.y > query.y) != (b.y > query.y)) {
            const double crossing = (b.x - a.x) * (query.y - a.y) / (b.y - a.y) + a.x;
            if (query.x < crossing) inside = !inside;
        }
    }
    return inside;
}

bool Mesh::pointWithinFace(int face, const Vec3& point) const
{
    if (face < 0 || face >= faceCount()) return false;
    const int start = faces_[face].halfEdge;
    if (start < 0 || start >= halfEdgeCount()) return false;
    const int originVertex = halfEdges_[start].origin;
    if (originVertex < 0) return false;

    const Vec3 normal = faces_[face].normal;
    const Vec3 origin = vertices_[originVertex].position;
    if (std::abs(glm::dot(point - origin, normal)) > kWeldTolerance) return false;

    const Vec3 helper = std::abs(normal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 1.0, 0.0);
    const Vec3 u = glm::normalize(glm::cross(helper, normal));
    const Vec3 v = glm::cross(normal, u);
    const glm::dvec2 query(glm::dot(point - origin, u), glm::dot(point - origin, v));

    // Walk a half-edge ring in place. This runs once per face on every ray and
    // support query (picking, walk collision), and building loop vectors there
    // dominated those scans on a large model.
    const auto ringInside = [&](int ringStart, bool* onBoundary, int* edgeCount) {
        *onBoundary = false;
        *edgeCount = 0;
        if (ringStart < 0 || ringStart >= halfEdgeCount()) return false;
        bool inside = false;
        int halfEdge = ringStart;
        for (std::size_t guard = 0; guard <= halfEdges_.size(); ++guard) {
            const HalfEdge& edge = halfEdges_[halfEdge];
            if (edge.origin < 0 || edge.next < 0) return false;
            const int nextOrigin = halfEdges_[edge.next].origin;
            if (nextOrigin < 0) return false;

            const Vec3& a3 = vertices_[edge.origin].position;
            const Vec3& b3 = vertices_[nextOrigin].position;
            const glm::dvec2 a(glm::dot(a3 - origin, u), glm::dot(a3 - origin, v));
            const glm::dvec2 b(glm::dot(b3 - origin, u), glm::dot(b3 - origin, v));
            const glm::dvec2 edge2 = b - a;
            const double edgeLengthSquared = glm::dot(edge2, edge2);
            if (edgeLengthSquared > kGeometryEpsilon) {
                const double along = glm::dot(query - a, edge2) / edgeLengthSquared;
                if (along >= 0.0 && along <= 1.0) {
                    const glm::dvec2 closest = a + edge2 * along;
                    if (glm::distance(closest, query) <= kWeldTolerance) *onBoundary = true;
                }
            }
            if ((a.y > query.y) != (b.y > query.y)) {
                const double crossing = (b.x - a.x) * (query.y - a.y) / (b.y - a.y) + a.x;
                if (query.x < crossing) inside = !inside;
            }
            ++*edgeCount;
            halfEdge = edge.next;
            if (halfEdge == ringStart) break;
        }
        return inside;
    };

    bool onBoundary = false;
    int edgeCount = 0;
    const bool outerInside = ringInside(start, &onBoundary, &edgeCount);
    if (edgeCount < 3) return false;
    if (!outerInside && !onBoundary) return false;
    // Anything after the outer cycle is an opening; strictly inside one is not
    // part of the face, while a point on its boundary is.
    for (int holeStart : faces_[face].holes) {
        bool holeOnBoundary = false;
        int holeCount = 0;
        const bool holeInside = ringInside(holeStart, &holeOnBoundary, &holeCount);
        if (holeCount < 3) continue;
        if (holeInside && !holeOnBoundary) return false;
    }
    return true;
}

bool Mesh::firstFaceAlongSegment(const Vec3& from, const Vec3& to, double* outT,
                                 int* outFace, double tolerance) const
{
    const Vec3 delta = to - from;
    const double length = glm::length(delta);
    if (!std::isfinite(length) || length <= kGeometryEpsilon) return false;
    const Vec3 direction = delta / length;

    double closest = std::numeric_limits<double>::max();
    int closestFace = -1;
    for (int face = 0; face < faceCount(); ++face) {
        const Vec3 normal = faces_[face].normal;
        const double denominator = glm::dot(direction, normal);
        if (std::abs(denominator) < kOrientationEpsilon) continue;  // parallel: no crossing

        const int start = faces_[face].halfEdge;
        if (start < 0) continue;
        const int originVertex = halfEdges_[start].origin;
        if (originVertex < 0) continue;
        const Vec3 planePoint = vertices_[originVertex].position;

        const double along = glm::dot(planePoint - from, normal) / denominator;
        if (!(along > tolerance) || along > length + kGeometryEpsilon || along >= closest)
            continue;

        Vec3 hit = from + direction * along;
        // Put the sample exactly on the plane. At large world coordinates the
        // division and multiplication can leave a plane error above the weld
        // tolerance, which would otherwise hide every wall in a far-off model.
        hit -= normal * glm::dot(hit - planePoint, normal);
        if (!pointWithinFace(face, hit)) continue;
        closest = along;
        closestFace = face;
    }

    if (closestFace < 0) return false;
    if (outT) *outT = closest / length;
    if (outFace) *outFace = closestFace;
    return true;
}

bool Mesh::supportBelow(const Vec3& point, Vec3* support) const
{
    // Starting just above the point keeps a face the eye is already standing on
    // from being ignored as a zero-length hit.
    const Vec3 origin = point + Vec3(0.0, 0.0, kWeldTolerance * 2.0);
    double closest = std::numeric_limits<double>::max();
    bool found = false;

    for (int face = 0; face < faceCount(); ++face) {
        const Vec3 normal = faces_[face].normal;
        const double denominator = -normal.z;
        if (std::abs(denominator) < kOrientationEpsilon) continue;  // vertical face

        const int start = faces_[face].halfEdge;
        if (start < 0) continue;
        const int originVertex = halfEdges_[start].origin;
        if (originVertex < 0) continue;
        const Vec3 planePoint = vertices_[originVertex].position;

        const double along = glm::dot(planePoint - origin, normal) / denominator;
        if (!(along > 0.0) || along >= closest) continue;

        Vec3 hit = origin + Vec3(0.0, 0.0, -along);
        hit -= normal * glm::dot(hit - planePoint, normal);
        if (!pointWithinFace(face, hit)) continue;
        closest = along;
        found = true;
    }

    if (found && support) *support = origin + Vec3(0.0, 0.0, -closest);
    return found;
}

int Mesh::faceCoveringLoop(const std::vector<int>& loop, int skip) const
{
    if (loop.size() < 3) return -1;
    for (int face = 0; face < faceCount(); ++face) {
        if (face == skip) continue;
        bool covered = true;
        for (int index : loop) {
            if (!pointWithinFace(face, vertices_[index].position)) {
                covered = false;
                break;
            }
        }
        if (covered) return face;
    }
    return -1;
}

double Mesh::clearanceAlong(int face, const Vec3& direction) const
{
    if (face < 0 || face >= faceCount()) return 0.0;
    const double length = glm::length(direction);
    if (length <= kGeometryEpsilon) return 0.0;
    const Vec3 unit = direction / length;
    const Vec3 origin = faceCenter(face);

    double best = std::numeric_limits<double>::max();
    for (int other = 0; other < faceCount(); ++other) {
        if (other == face) continue;
        const Vec3 normal = faces_[other].normal;
        const double denominator = glm::dot(normal, unit);
        if (std::abs(denominator) < kGeometryEpsilon) continue;
        const std::vector<int> loop = faceLoop(other);
        if (loop.empty()) continue;
        const Vec3 planePoint = vertices_[loop.front()].position;
        const double distance = glm::dot(planePoint - origin, normal) / denominator;
        if (distance <= kWeldTolerance) continue;
        const Vec3 hit = origin + unit * distance;
        if (!pointWithinFace(other, hit)) continue;
        best = std::min(best, distance);
    }
    return best;
}

bool Mesh::wallSweepsIntoNeighbour(int face, int from, int to, const Vec3& delta) const
{
    const auto slot = edgeSlots_.find(std::minmax(from, to));
    if (slot == edgeSlots_.end()) return false;

    const int halfEdge = slot->second[from < to ? 0 : 1];
    if (halfEdge < 0 || halfEdges_[halfEdge].twin < 0) return false;
    const int neighbour = halfEdges_[halfEdges_[halfEdge].twin].face;
    if (neighbour < 0 || neighbour == face) return false;

    const Vec3 edge = vertices_[to].position - vertices_[from].position;
    const Vec3 wallNormal = glm::cross(edge, delta);
    const double wallLength = glm::length(wallNormal);
    if (wallLength <= kGeometryEpsilon) return false;

    const Vec3 neighbourNormal = faces_[neighbour].normal;
    const double alignment = std::abs(glm::dot(wallNormal / wallLength, neighbourNormal));
    if (alignment < 1.0 - kGeometryEpsilon) return false;

    const Vec3 sourceMidpoint = 0.5 * (vertices_[from].position + vertices_[to].position);
    const int start = faces_[neighbour].halfEdge;
    if (start < 0) return false;
    const int originVertex = halfEdges_[start].origin;
    if (originVertex < 0) return false;
    const Vec3 faceOrigin = vertices_[originVertex].position;
    // The swept edge is parallel to the neighbour face (the alignment test
    // above), so it can only enter the face when its start lies in the plane.
    if (std::abs(glm::dot(sourceMidpoint - faceOrigin, neighbourNormal)) > kPlaneTolerance)
        return false;

    // Clip the midpoint's path against every boundary edge and test each span
    // between crossings: fixed sample fractions can step over a thin neighbour.
    const Vec3 helper = std::abs(neighbourNormal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 1.0, 0.0);
    const Vec3 u = glm::normalize(glm::cross(helper, neighbourNormal));
    const Vec3 v = glm::cross(neighbourNormal, u);
    const auto flatten = [&](const Vec3& point) {
        const Vec3 relative = point - faceOrigin;
        return glm::dvec2(glm::dot(relative, u), glm::dot(relative, v));
    };
    const glm::dvec2 start2 = flatten(sourceMidpoint);
    const glm::dvec2 dir = flatten(sourceMidpoint + delta) - start2;
    const double dirLengthSquared = glm::dot(dir, dir);
    if (dirLengthSquared <= kGeometryEpsilon) return false;

    std::vector<double> cuts{0.0, 1.0};
    const auto collectCuts = [&](int ringStart) {
        int halfEdge = ringStart;
        for (std::size_t guard = 0; guard <= halfEdges_.size(); ++guard) {
            const HalfEdge& edge = halfEdges_[halfEdge];
            if (edge.origin < 0 || edge.next < 0) return;
            const int nextOrigin = halfEdges_[edge.next].origin;
            if (nextOrigin < 0) return;
            const glm::dvec2 a = flatten(vertices_[edge.origin].position);
            const glm::dvec2 b = flatten(vertices_[nextOrigin].position);
            const glm::dvec2 edgeDir = b - a;
            const double denominator = dir.x * edgeDir.y - dir.y * edgeDir.x;
            if (std::abs(denominator) > kOrientationEpsilon) {
                const glm::dvec2 offset = a - start2;
                const double t = (offset.x * edgeDir.y - offset.y * edgeDir.x) / denominator;
                const double s = (offset.x * dir.y - offset.y * dir.x) / denominator;
                if (t > 0.0 && t < 1.0 && s >= 0.0 && s <= 1.0) cuts.push_back(t);
            } else {
                // Parallel to the edge: a corner on the line marks where the
                // collinear overlap starts and ends.
                for (const glm::dvec2& corner : {a, b}) {
                    const glm::dvec2 offset = corner - start2;
                    const double t = glm::dot(offset, dir) / dirLengthSquared;
                    if (t > 0.0 && t < 1.0 &&
                        std::abs(dir.x * offset.y - dir.y * offset.x) <= kOrientationEpsilon)
                        cuts.push_back(t);
                }
            }
            halfEdge = edge.next;
            if (halfEdge == ringStart) break;
        }
    };
    collectCuts(start);
    for (int holeStart : faces_[neighbour].holes) collectCuts(holeStart);

    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end(),
                           [](double a, double b) { return std::abs(a - b) <= kOrientationEpsilon; }),
               cuts.end());
    for (double fraction : cuts) {
        if (pointIsInsideFace(neighbour, sourceMidpoint + delta * fraction)) return true;
    }
    for (std::size_t i = 0; i + 1 < cuts.size(); ++i) {
        const double middle = 0.5 * (cuts[i] + cuts[i + 1]);
        if (pointIsInsideFace(neighbour, sourceMidpoint + delta * middle)) return true;
    }
    return false;
}

bool Mesh::sweepsThroughAnotherSolid(int face, const Vec3& delta) const
{
    if (face < 0 || face >= faceCount()) return false;
    if (glm::length(delta) <= kGeometryEpsilon) return false;

    // Which solid a face belongs to is which faces are reachable through shared
    // edges. Only faces outside the pushed face's own solid can be cut through;
    // the solid pushing into itself is push/pull's own business (a recess that
    // would leave no floor, a step, a fold).
    std::vector<int> parent(static_cast<std::size_t>(faceCount()));
    for (int i = 0; i < faceCount(); ++i) parent[static_cast<std::size_t>(i)] = i;
    const auto root = [&parent](int index) {
        while (parent[static_cast<std::size_t>(index)] != index) {
            parent[static_cast<std::size_t>(index)] =
                parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(index)])];
            index = parent[static_cast<std::size_t>(index)];
        }
        return index;
    };
    for (const HalfEdge& edge : halfEdges_) {
        if (edge.face < 0 || edge.twin < 0) continue;
        const int other = halfEdges_[static_cast<std::size_t>(edge.twin)].face;
        if (other < 0) continue;
        const int left = root(edge.face);
        const int right = root(other);
        if (left != right) parent[static_cast<std::size_t>(left)] = right;
    }
    const int home = root(face);

    // Only a closed surface is a solid to protect. A lone drawn face, a sheet or
    // an open shell has no inside to overlap with, and refusing a push through
    // one would turn an ordinary edit into a refusal.
    std::vector<bool> open(static_cast<std::size_t>(faceCount()), false);
    for (const HalfEdge& edge : halfEdges_) {
        if (edge.face < 0 || edge.twin >= 0) continue;
        open[static_cast<std::size_t>(root(edge.face))] = true;
    }

    // A wall's own edges are what would cut through: the vertical corners and
    // the far edge sweep through space, and a face of a separate solid in their
    // way is crossed. A hit at either end of a wall edge is contact (the face
    // a push starts from, or the surface it lands on), so the ends are open.
    for (const std::vector<int>& loop : faceLoops(face)) {
        const std::size_t count = loop.size();
        if (count < 2) continue;
        for (std::size_t i = 0; i < count; ++i) {
            const Vec3 a = vertices_[static_cast<std::size_t>(loop[i])].position;
            const Vec3 b = vertices_[static_cast<std::size_t>(loop[(i + 1) % count])].position;
            const Vec3 corners[4] = {a, b, b + delta, a + delta};
            for (int e = 0; e < 4; ++e) {
                const Vec3 from = corners[e];
                const Vec3 to = corners[(e + 1) % 4];
                const Vec3 direction = to - from;
                if (glm::length(direction) <= kGeometryEpsilon) continue;

                for (int other = 0; other < faceCount(); ++other) {
                    if (other == face) continue;
                    const int solid = root(other);
                    if (solid == home || open[static_cast<std::size_t>(solid)]) continue;
                    const Vec3 normal = faces_[static_cast<std::size_t>(other)].normal;
                    const double denominator = glm::dot(normal, direction);
                    if (std::abs(denominator) <= kGeometryEpsilon) continue;  // parallel: no cut
                    const std::vector<int> otherLoop = faceLoop(other);
                    if (otherLoop.empty()) continue;
                    const Vec3 planePoint =
                        vertices_[static_cast<std::size_t>(otherLoop.front())].position;
                    const double t = glm::dot(planePoint - from, normal) / denominator;
                    if (t <= kPlaneTolerance || t >= 1.0 - kPlaneTolerance) continue;  // contact, not crossing
                    if (pointWithinFace(other, from + direction * t)) return true;
                }
            }
        }
    }
    return false;
}

int Mesh::extrudeFace(int face, double distance, bool asNew, PushPullRefusal* refusal)
{
    WB_PROFILE_SCOPE("Mesh::extrudeFace");
    const auto refuse = [refusal](PushPullRefusal reason) {
        if (refusal) *refusal = reason;
        return -1;
    };
    if (refusal) *refusal = PushPullRefusal::None;

    if (face < 0 || face >= faceCount()) return refuse(PushPullRefusal::InvalidFace);
    if (std::abs(distance) <= kGeometryEpsilon) return refuse(PushPullRefusal::NoDistance);
    // A smoothed surface is one curved face to the user, not a set of separate
    // facets: pushing one facet alone would pull it out of the curve. The
    // flat caps stay separate across the hard rim and can still be pushed.
    if (smoothEdgeCount() > 0 && smoothSurfaceFaces(face).size() > 1)
        return refuse(PushPullRefusal::CurvedSurface);

    // A push may land on another part, but it may not drive through it. The
    // swept walls were the hole in the rules: a bar's end pushed into a block
    // was accepted, the face count did not change, and the model ended up with
    // two bodies overlapping and volume counted twice.
    if (sweepsThroughAnotherSolid(face, faces_[static_cast<std::size_t>(face)].normal * distance))
        return refuse(PushPullRefusal::SweepsThroughAnotherSolid);

    // A face with openings is a ring: every boundary needs its own wall, and a
    // cap needs the same openings. A stitched ring is pushed as a new volume so
    // its neighbours are not dragged into a fold.
    if (faceHasHoles(face)) {
        const std::vector<std::vector<int>> ringLoops = faceLoops(face);
        if (ringLoops.empty() || ringLoops.front().size() < 3)
            return refuse(PushPullRefusal::FaceHasOpening);

        bool stitched = false;
        for (const std::vector<int>& cycle : ringLoops) {
            const int cycleCount = static_cast<int>(cycle.size());
            for (int i = 0; i < cycleCount && !stitched; ++i) {
                const int a = cycle[static_cast<std::size_t>(i)];
                const int b = cycle[static_cast<std::size_t>((i + 1) % cycleCount)];
                const auto slot = edgeSlots_.find(std::minmax(a, b));
                if (slot == edgeSlots_.end()) continue;
                const int halfEdge = slot->second[a < b ? 0 : 1];
                if (halfEdge >= 0 && halfEdges_[halfEdge].twin >= 0) stitched = true;
            }
        }
        if (asNew) return extrudeFaceDetached(face, distance, refusal);

        // A stitched ring is part of a surface, so it becomes the top of a
        // collar: walls stand on both boundaries and the raised cap keeps the
        // opening. The detached path used to run here, and it copied the ring
        // first — which left a free rim inside the solid, a second face on the
        // ring's own patch, and a volume that read far too large.
        if (stitched) {
            const int collar = extrudeFaceStep(face, distance, refusal);
            if (collar >= 0) return collar;
            // A ring that sits in a box side cannot grow a collar: the walls on
            // its outer boundary would lie in the neighbours' planes. Moving
            // the ring itself stretches those neighbours instead, which is the
            // ordinary push for a face in a solid, and keeps every opening.
            if (refusal && *refusal == PushPullRefusal::SweepsIntoNeighbour &&
                moveFaces({face}, faces_[face].normal * distance)) {
                *refusal = PushPullRefusal::None;
                return face;
            }
            return collar;
        }

        const Vec3 ringNormal = faces_[face].normal;
        const bool ringForward = distance > 0.0;

        std::vector<std::vector<int>> newLoops(ringLoops.size());
        for (std::size_t li = 0; li < ringLoops.size(); ++li) {
            std::vector<int>& offset = newLoops[li];
            offset.reserve(ringLoops[li].size());
            for (int vertex : ringLoops[li])
                offset.push_back(addVertexWelded(vertices_[vertex].position + ringNormal * distance));
        }

        const std::vector<std::vector<int>>& low = ringForward ? ringLoops : newLoops;
        const std::vector<std::vector<int>>& high = ringForward ? newLoops : ringLoops;

        std::vector<std::vector<int>> loops = allLoops();
        std::vector<std::vector<std::vector<int>>> holes;
        holes.reserve(faces_.size() + ringLoops.size());
        for (int other = 0; other < faceCount(); ++other) {
            std::vector<std::vector<int>> all = faceLoops(other);
            if (!all.empty()) all.erase(all.begin());
            holes.push_back(std::move(all));
        }

        std::vector<int> lowOuter = low.front();
        std::reverse(lowOuter.begin(), lowOuter.end());
        loops[face] = std::move(lowOuter);
        holes[static_cast<std::size_t>(face)] = low;
        if (!holes[static_cast<std::size_t>(face)].empty())
            holes[static_cast<std::size_t>(face)].erase(
                holes[static_cast<std::size_t>(face)].begin());

        std::vector<int> faceIds;
        faceIds.reserve(faces_.size() + ringLoops.size() + 1);
        for (const Face& existing : faces_) faceIds.push_back(existing.id);

        for (std::size_t li = 0; li < ringLoops.size(); ++li) {
            const int count = static_cast<int>(ringLoops[li].size());
            for (int i = 0; i < count; ++i) {
                const int j = (i + 1) % count;
                loops.push_back({low[li][static_cast<std::size_t>(i)],
                                 low[li][static_cast<std::size_t>(j)],
                                 high[li][static_cast<std::size_t>(j)],
                                 high[li][static_cast<std::size_t>(i)]});
                holes.push_back({});
                faceIds.push_back(nextFaceId_++);
            }
        }

        loops.push_back(high.front());
        holes.push_back({});
        for (std::size_t li = 1; li < high.size(); ++li) holes.back().push_back(high[li]);
        faceIds.push_back(nextFaceId_++);

        const int capIndex = static_cast<int>(loops.size()) - 1;
        const bool allowExistingNonManifold = hasNonManifoldEdges();
        if (!rebuildFromLoops(loops, faceIds, &holes, allowExistingNonManifold))
            return refuse(PushPullRefusal::RebuildFailed);
        softenExtrudedSeams(low, high);
        return capIndex;
    }

    const std::vector<int> loop = faceLoop(face);
    const int count = static_cast<int>(loop.size());
    if (count < 3) return refuse(PushPullRefusal::InvalidFace);

    int stitched = 0;
    int border = 0;
    for (int i = 0; i < count; ++i) {
        const int a = loop[i];
        const int b = loop[(i + 1) % count];
        const auto it = edgeSlots_.find(std::minmax(a, b));
        if (it == edgeSlots_.end()) continue;
        const int halfEdge = it->second[a < b ? 0 : 1];
        if (halfEdge < 0 || halfEdges_[halfEdge].twin < 0)
            ++border;
        else
            ++stitched;
    }

    // A face that already touches another one is part of a surface: push/pull
    // moves it and lets the neighbours stretch. Building a second set of walls
    // would put three faces on the stitched edges — and would leave the old
    // walls behind as a shell inside the new one.
    if (stitched > 0) {
        // Ctrl asks for a separate volume standing on the face, which leaves the
        // face and everything around it untouched.
        if (asNew) return extrudeFaceDetached(face, distance, refusal);

        // A neighbour can follow a push when it only stretches: a wall gets
        // taller but keeps its plane. When one cannot — half of a divided top
        // would be pulled into a ramp — the face becomes the top of a step, so
        // the figure stays one solid instead of growing a new object. A
        // neighbour that would turn over means the push is trying to pass
        // through the solid, which stays refused.
        const Vec3 delta = faces_[face].normal * distance;

        // A detached volume keeps a private copy of its base, so a side face has
        // a border edge where its floor would be. Moving that face would lift
        // the base off the floor; a step grows the volume from where it is.
        //
        // Without Ctrl a push never stands a volume of its own: when no step can
        // be built (a push into the figure, or walls that would land on another
        // face) the edit is refused. Ctrl is the way to ask for new geometry, so
        // nothing appears in the model that the user did not ask for.
        if (border > 0) {
            const int step = extrudeFaceStep(face, distance, refusal);
            if (step >= 0) return step;
            // A step whose walls would lie in its neighbours' planes is refused;
            // moving the face and stretching those neighbours can still be the
            // ordinary push (for example the end of a block cut by lines).
            if (faceTouchesNonManifoldEdge(face) && refusal &&
                *refusal == PushPullRefusal::SweepsIntoNeighbour &&
                moveFaceAlongNormal(face, distance)) {
                *refusal = PushPullRefusal::None;
                return face;
            }
            return step;
        }

        switch (neighbourEffect(*this, loop, delta)) {
            case NeighbourEffect::Flip: {
                // A wall that lands exactly on the edge it already reaches is a
                // meeting, not a fold: the half of a divided top rises to the
                // height of the step beside it and the two become one surface.
                const int met = extrudeFaceMeet(face, distance);
                if (met >= 0) return met;
                // A push that goes further passes the cap beside it instead of
                // landing on it: the wall is cut where that cap ends.
                const int past = extrudeFacePast(face, distance);
                if (past >= 0) return past;
                return refuse(PushPullRefusal::NeighbourWouldFold);
            }
            case NeighbourEffect::Tilt: {
                const int step = extrudeFaceStep(face, distance, refusal);
                if (step >= 0) return step;
                if (faceTouchesNonManifoldEdge(face) && refusal &&
                    *refusal == PushPullRefusal::SweepsIntoNeighbour &&
                    moveFaceAlongNormal(face, distance)) {
                    *refusal = PushPullRefusal::None;
                    return face;
                }
                return step;
            }
            case NeighbourEffect::None: break;
        }
        return moveFaceAlongNormal(face, distance) ? face : refuse(PushPullRefusal::RebuildFailed);
    }

    const Vec3 normal = faces_[face].normal;
    const bool forward = distance > 0.0;

    std::vector<int> offset(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i)
        offset[i] = addVertexWelded(vertices_[loop[i]].position + normal * distance);

    // Two caps: the low one faces against the normal, the high one along it. The
    // source face stays in place as the low cap, so pulling a rectangle off the
    // ground leaves a closed box behind instead of an open-bottomed shell.
    const std::vector<int>& lowOriginal = forward ? loop : offset;
    const std::vector<int>& highOriginal = forward ? offset : loop;

    std::vector<int> lowFace(lowOriginal);
    std::reverse(lowFace.begin(), lowFace.end());

    // A cap that lands exactly on a face that is already there would be the
    // same patch counted twice: two faces on one surface, which z-fights and
    // (because the duplicate vertices weld on reload) leaves a saved file that
    // cannot be opened. Leave the patch to the face that already owns it and
    // let it close the volume instead.
    const int lowCover = faceCoveringLoop(lowFace, face);
    const int highCover = faceCoveringLoop(highOriginal, face);

    std::vector<std::vector<int>> walls;
    walls.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        const int j = (i + 1) % count;
        walls.push_back({lowOriginal[i], lowOriginal[j], highOriginal[j], highOriginal[i]});
    }

    // The source face keeps its identity as the low cap; the walls and the far
    // cap are new entities. A covered end is not added at all.
    std::vector<std::vector<int>> loops = allLoops();
    std::vector<int> faceIds;
    faceIds.reserve(loops.size() + static_cast<std::size_t>(count) + 1);
    for (const Face& faceEntry : faces_) faceIds.push_back(faceEntry.id);

    if (lowCover >= 0) {
        loops.erase(loops.begin() + face);
        faceIds.erase(faceIds.begin() + face);
    } else {
        loops[face] = lowFace;
    }
    for (const std::vector<int>& wall : walls) {
        loops.push_back(wall);
        faceIds.push_back(nextFaceId_++);
    }
    if (highCover < 0) {
        loops.push_back(highOriginal);
        faceIds.push_back(nextFaceId_++);
    }

    const int capIndex = static_cast<int>(loops.size()) - 1;
    const bool allowExistingNonManifold = hasNonManifoldEdges();
    if (!rebuildFromLoops(loops, faceIds, nullptr, allowExistingNonManifold))
        return refuse(PushPullRefusal::RebuildFailed);
    softenExtrudedSeams({lowOriginal}, {highOriginal});
    // Dropping the source slot shifts every later face down by one.
    if (highCover >= 0) return lowCover >= 0 && highCover > face ? highCover - 1 : highCover;
    return capIndex;  // the cap at the far end
}

int Mesh::extrudeFaceMeet(int face, double distance)
{
    if (face < 0 || face >= faceCount()) return -1;
    // A meeting is a forward push: the wall that folds stands on the face's own
    // boundary and collapses onto the far edge it already touches.
    if (!(distance > kGeometryEpsilon)) return -1;
    if (faceHasHoles(face)) return -1;

    const std::vector<int> loop = faceLoop(face);
    if (loop.size() < 3) return -1;
    const Vec3 delta = faces_[face].normal * distance;

    std::vector<char> moving(static_cast<std::size_t>(vertexCount()), 0);
    for (int vertex : loop) moving[static_cast<std::size_t>(vertex)] = 1;

    const auto adjacentFace = [&](int a, int b) {
        const auto slot = edgeSlots_.find(std::minmax(a, b));
        if (slot == edgeSlots_.end()) return -1;
        const int halfEdge = slot->second[a < b ? 0 : 1];
        if (halfEdge < 0) return -1;
        const int twin = halfEdges_[halfEdge].twin;
        return twin >= 0 ? halfEdges_[twin].face : -1;
    };

    const auto adjacentIn = [](const std::vector<int>& cycle, int a, int b) {
        const std::size_t count = cycle.size();
        for (std::size_t i = 0; i < count; ++i) {
            const int current = cycle[i];
            const int next = cycle[(i + 1) % count];
            if ((current == a && next == b) || (current == b && next == a)) return true;
        }
        return false;
    };

    // The walls that would collapse: a quad with two moving corners and two
    // still ones, each moving corner landing exactly on a still corner. The face
    // the wall stands on comes from the still edge. Anything else is the fold
    // the caller already refuses, or a shape that needs new geometry, so the
    // meeting is abandoned and the caller keeps its answer.
    std::vector<int> folds;
    std::vector<int> lands;
    const auto considerNeighbour = [&](int neighbour) {
        if (neighbour < 0 || neighbour == face) return true;
        if (std::find(folds.begin(), folds.end(), neighbour) != folds.end()) return true;

        const std::vector<int> cycle = faceLoop(neighbour);
        std::vector<int> movingCorners;
        std::vector<int> stillCorners;
        for (int vertex : cycle)
            (moving[static_cast<std::size_t>(vertex)] ? movingCorners : stillCorners)
                .push_back(vertex);
        if (movingCorners.empty()) return true;  // it only keeps its shape
        if (faceHasHoles(neighbour)) return false;

        // Where the corners end up. A face that stays in its own plane only
        // stretches or slides with the push, so it follows.
        std::vector<Vec3> after;
        after.reserve(cycle.size());
        for (int vertex : cycle)
            after.push_back(moving[static_cast<std::size_t>(vertex)]
                                ? vertices_[vertex].position + delta
                                : vertices_[vertex].position);

        const Vec3 beforeNormal = faces_[neighbour].normal;
        if (!stillCorners.empty()) {
            const Vec3 planeOrigin = vertices_[stillCorners.front()].position;
            for (const Vec3& point : after)
                if (std::abs(glm::dot(point - planeOrigin, beforeNormal)) > kPlaneTolerance) return false;
        }

        Vec3 afterNormal(0.0);
        for (std::size_t i = 0; i < after.size(); ++i) {
            const Vec3& current = after[i];
            const Vec3& next = after[(i + 1) % after.size()];
            afterNormal.x += (current.y - next.y) * (current.z + next.z);
            afterNormal.y += (current.z - next.z) * (current.x + next.x);
            afterNormal.z += (current.x - next.x) * (current.y + next.y);
        }
        if (glm::length(afterNormal) > kGeometryEpsilon) {
            // Still a real patch: a push through the solid would turn it over.
            return glm::dot(afterNormal, beforeNormal) > 0.0;
        }

        // Collapsed: only the exact wall-becomes-an-edge pattern is a meeting.
        if (cycle.size() != 4 || movingCorners.size() != 2 || stillCorners.size() != 2)
            return false;
        if (!adjacentIn(cycle, movingCorners[0], movingCorners[1]) ||
            !adjacentIn(cycle, stillCorners[0], stillCorners[1]))
            return false;

        for (int corner : movingCorners) {
            const Vec3 destination = vertices_[corner].position + delta;
            bool met = false;
            for (int still : stillCorners)
                if (glm::distance(vertices_[still].position, destination) <= kWeldTolerance)
                    met = true;
            if (!met) return false;
        }

        const int landed = adjacentFace(stillCorners[0], stillCorners[1]);
        if (landed < 0 || landed == face || landed == neighbour) return false;
        if (faceHasHoles(landed)) return false;
        // Two walls landing on one face would need a merge this path does not do.
        if (std::find(lands.begin(), lands.end(), landed) != lands.end()) return false;

        folds.push_back(neighbour);
        lands.push_back(landed);
        return true;
    };

    for (std::size_t i = 0; i < loop.size(); ++i) {
        const int neighbour = adjacentFace(loop[i], loop[(i + 1) % loop.size()]);
        if (!considerNeighbour(neighbour)) return -1;
    }
    // One wall at a time: the cap splice below assumes a single met edge.
    if (folds.size() != 1 || lands.size() != 1) return -1;

    // Work on a copy: a refusal halfway through must leave the model untouched.
    Mesh scratch = *this;
    const int pushedId = faces_[face].id;
    const int foldedId = faces_[folds.front()].id;
    const int landedId = faces_[lands.front()].id;

    const int folded = scratch.faceIndexById(foldedId);
    if (folded < 0 || !scratch.removeFace(folded)) return -1;

    const int pushed = scratch.faceIndexById(pushedId);
    const int landed = scratch.faceIndexById(landedId);
    if (pushed < 0 || landed < 0) return -1;

    // Each moving corner either welds onto the corner it reaches or travels to
    // its new position; the ones that weld become the edge the two caps share.
    const std::vector<int> current = scratch.faceLoop(pushed);
    std::vector<int> remap(static_cast<std::size_t>(scratch.vertexCount()), -1);
    std::vector<int> welded;
    std::vector<std::pair<int, Vec3>> travel;
    std::vector<int> newLoop;
    newLoop.reserve(current.size());
    for (int vertex : current) {
        const Vec3 destination = scratch.vertices_[vertex].position + delta;
        int weld = -1;
        for (int candidate = 0; candidate < scratch.vertexCount() && weld < 0; ++candidate) {
            if (std::find(current.begin(), current.end(), candidate) != current.end()) continue;
            if (glm::distance(scratch.vertices_[candidate].position, destination) <=
                kWeldTolerance)
                weld = candidate;
        }
        if (weld >= 0) {
            if (std::find(welded.begin(), welded.end(), weld) != welded.end()) return -1;
            remap[static_cast<std::size_t>(vertex)] = weld;
            newLoop.push_back(weld);
            welded.push_back(weld);
        } else {
            newLoop.push_back(vertex);
            travel.emplace_back(vertex, destination);
        }
    }
    if (welded.size() < 2) return -1;

    const auto remapCycle = [&remap](std::vector<int>& cycle) {
        for (int& vertex : cycle) {
            const int replacement = remap[static_cast<std::size_t>(vertex)];
            if (replacement >= 0) vertex = replacement;
        }
        cycle.erase(std::unique(cycle.begin(), cycle.end()), cycle.end());
        if (cycle.size() > 1 && cycle.front() == cycle.back()) cycle.pop_back();
    };

    // The cap the push lands on joins the pushed face: the wall stood on the
    // edge they now share, so one walk along both loops covers their union.
    std::vector<int> landedLoop = scratch.faceLoop(landed);
    remapCycle(landedLoop);

    int wa = -1;
    int wb = -1;
    std::size_t sharedStart = 0;
    for (std::size_t i = 0; i < newLoop.size(); ++i) {
        const int a = newLoop[i];
        const int b = newLoop[(i + 1) % newLoop.size()];
        if (std::find(welded.begin(), welded.end(), a) != welded.end() &&
            std::find(welded.begin(), welded.end(), b) != welded.end()) {
            wa = a;
            wb = b;
            sharedStart = i;
            break;
        }
    }
    if (wa < 0) return -1;

    const std::size_t landedCount = landedLoop.size();
    int landedStart = -1;
    int sharedEdges = 0;
    for (std::size_t j = 0; j < landedCount; ++j) {
        if (landedLoop[j] == wb && landedLoop[(j + 1) % landedCount] == wa) landedStart = static_cast<int>(j);
        for (std::size_t k = 0; k < newLoop.size(); ++k) {
            const int a = newLoop[k];
            const int b = newLoop[(k + 1) % newLoop.size()];
            const int c = landedLoop[j];
            const int d = landedLoop[(j + 1) % landedCount];
            if ((a == c && b == d) || (a == d && b == c)) ++sharedEdges;
        }
    }
    // One shared edge is what the splice assumes; two would double a side.
    if (landedStart < 0 || sharedEdges != 1) return -1;

    const int loopCount = static_cast<int>(newLoop.size());
    std::vector<int> merged;
    merged.reserve(newLoop.size() + landedCount - 2);
    merged.push_back(wa);
    for (int step = 2; step <= static_cast<int>(landedCount); ++step)
        merged.push_back(landedLoop[(static_cast<std::size_t>(landedStart) + step) % landedCount]);
    for (int step = 2; step <= loopCount - 1; ++step)
        merged.push_back(newLoop[(sharedStart + static_cast<std::size_t>(step)) % newLoop.size()]);
    if (merged.size() < 3) return -1;

    for (const auto& [index, position] : travel)
        scratch.vertices_[static_cast<std::size_t>(index)].position = position;
    scratch.rebuildSpatialHash();

    std::vector<std::vector<int>> rebuiltLoops;
    std::vector<std::vector<std::vector<int>>> rebuiltHoles;
    std::vector<int> rebuiltIds;
    rebuiltLoops.reserve(static_cast<std::size_t>(scratch.faceCount()));
    rebuiltHoles.reserve(static_cast<std::size_t>(scratch.faceCount()));
    rebuiltIds.reserve(static_cast<std::size_t>(scratch.faceCount()));
    for (int other = 0; other < scratch.faceCount(); ++other) {
        if (other == landed) continue;  // its patch is part of the pushed face
        const std::vector<std::vector<int>> all = scratch.faceLoops(other);
        if (all.empty()) return -1;
        std::vector<int> outer = all.front();
        std::vector<std::vector<int>> faceHoles(all.begin() + 1, all.end());
        if (other == pushed) {
            outer = merged;
            faceHoles.clear();
        } else {
            remapCycle(outer);
            for (std::vector<int>& hole : faceHoles) remapCycle(hole);
            faceHoles.erase(std::remove_if(faceHoles.begin(), faceHoles.end(),
                                           [](const std::vector<int>& hole) {
                                               return hole.size() < 3;
                                           }),
                            faceHoles.end());
        }
        if (outer.size() < 3) return -1;
        rebuiltLoops.push_back(std::move(outer));
        rebuiltHoles.push_back(std::move(faceHoles));
        rebuiltIds.push_back(scratch.faces_[other].id);
    }

    if (!scratch.rebuildFromLoops(rebuiltLoops, rebuiltIds, &rebuiltHoles)) return -1;

    // Every face has to stay planar: a corner-only neighbour of the pushed face
    // is not part of the collapse, and would hang if it could not follow.
    std::string error;
    if (!scratch.validate(&error)) return -1;
    for (int other = 0; other < scratch.faceCount(); ++other) {
        const Vec3 normal = scratch.faces_[other].normal;
        for (const std::vector<int>& cycle : scratch.faceLoops(other)) {
            if (cycle.empty()) return -1;
            const Vec3 origin = scratch.vertices_[cycle.front()].position;
            for (int vertex : cycle) {
                if (std::abs(glm::dot(scratch.vertices_[vertex].position - origin, normal)) >
                    kWeldTolerance)
                    return -1;
            }
        }
    }

    const int result = scratch.faceIndexById(pushedId);
    if (result < 0) return -1;
    promoteDeltaToFullFallback();
    *this = std::move(scratch);
    return result;
}

int Mesh::extrudeFacePastSingleWall(int face, double distance)
{
    if (face < 0 || face >= faceCount()) return -1;
    if (!(distance > kGeometryEpsilon)) return -1;
    if (faceHasHoles(face)) return -1;

    const std::vector<int> loop = faceLoop(face);
    if (loop.size() < 3) return -1;
    const Vec3 delta = faces_[face].normal * distance;
    const double deltaSquared = glm::dot(delta, delta);
    if (deltaSquared <= kGeometryEpsilon) return -1;

    std::vector<char> moving(static_cast<std::size_t>(vertexCount()), 0);
    for (int vertex : loop) moving[static_cast<std::size_t>(vertex)] = 1;

    // Exactly one wall may be run past: a quad with two moving corners and two
    // still ones, each still corner lying on its moving corner's path at the
    // same fraction of the push. That fraction is where the two caps meet; a
    // wall whose corners are passed at different fractions needs a split this
    // construction does not build.
    double fraction = 0.0;
    int stillA = -1;
    int stillB = -1;
    int candidates = 0;
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const int a = loop[i];
        const int b = loop[(i + 1) % loop.size()];
        const auto slot = edgeSlots_.find(std::minmax(a, b));
        if (slot == edgeSlots_.end()) continue;
        const int halfEdge = slot->second[a < b ? 0 : 1];
        if (halfEdge < 0 || halfEdges_[halfEdge].twin < 0) continue;
        const int neighbour = halfEdges_[halfEdges_[halfEdge].twin].face;
        if (neighbour < 0 || neighbour == face) continue;

        const std::vector<int> cycle = faceLoop(neighbour);
        if (cycle.size() != 4) continue;
        std::vector<int> movingCorners;
        std::vector<int> stillCorners;
        for (int vertex : cycle) {
            if (moving[static_cast<std::size_t>(vertex)])
                movingCorners.push_back(vertex);
            else
                stillCorners.push_back(vertex);
        }
        if (movingCorners.size() != 2 || stillCorners.size() != 2) continue;

        double wallFraction = -1.0;
        bool usable = true;
        for (int still : stillCorners) {
            const Vec3 stillPosition = vertices_[still].position;
            int match = -1;
            double matchFraction = 0.0;
            for (int corner : movingCorners) {
                const Vec3 from = vertices_[corner].position;
                const double t = glm::dot(stillPosition - from, delta) / deltaSquared;
                if (t <= 1e-6 || t >= 1.0 - 1e-6) continue;
                if (glm::length(stillPosition - (from + delta * t)) > kWeldTolerance) continue;
                if (match >= 0) {
                    usable = false;  // two corners of one wall meet the same point
                    break;
                }
                match = corner;
                matchFraction = t;
            }
            if (!usable || match < 0) {
                usable = false;
                break;
            }
            if (wallFraction < 0.0)
                wallFraction = matchFraction;
            else if (std::abs(wallFraction - matchFraction) > kGeometryEpsilon)
                usable = false;
        }
        if (!usable) continue;

        ++candidates;
        fraction = wallFraction;
        stillA = stillCorners[0];
        stillB = stillCorners[1];
    }
    if (candidates != 1) return -1;

    const double meetDistance = fraction * distance;
    if (meetDistance <= kGeometryEpsilon) return -1;
    const int pushedId = faces_[face].id;
    const Vec3 meetingCentre = faceCenter(face) + delta * fraction;
    const Vec3 stillPositions[2] = {vertices_[stillA].position, vertices_[stillB].position};

    // The fold is a meeting first: the walls collapse onto their far edges and
    // the two caps join. Then the edge the folded wall stood on is a chord
    // across that cap, and the half the push was over steps up by what is left.
    Mesh scratch = *this;
    const int merged = scratch.extrudeFaceMeet(face, meetDistance);
    if (merged < 0) return -1;

    // The weld may have chosen a vertex coincident with the far corner rather
    // than that corner itself, so the chord is found by where it is, not by an
    // index taken before the meeting.
    const std::vector<int> mergedLoop = scratch.faceLoop(merged);
    int chord[2] = {-1, -1};
    for (int end = 0; end < 2; ++end) {
        for (int vertex : mergedLoop) {
            if (glm::distance(scratch.vertices_[vertex].position, stillPositions[end]) >
                kWeldTolerance)
                continue;
            if (chord[end] >= 0 && chord[end] != vertex) return -1;
            chord[end] = vertex;
        }
        if (chord[end] < 0) return -1;
    }
    if (chord[0] == chord[1]) return -1;
    if (!scratch.splitFace(merged, chord[0], chord[1])) return -1;

    std::vector<int> halves;
    for (int candidate = 0; candidate < scratch.faceCount(); ++candidate) {
        const std::vector<int> candidateLoop = scratch.faceLoop(candidate);
        if (std::find(candidateLoop.begin(), candidateLoop.end(), chord[0]) ==
            candidateLoop.end())
            continue;
        if (std::find(candidateLoop.begin(), candidateLoop.end(), chord[1]) ==
            candidateLoop.end())
            continue;
        halves.push_back(candidate);
    }
    if (halves.size() != 2) return -1;

    int half = halves[0];
    double nearest = glm::distance(scratch.faceCenter(half), meetingCentre);
    const double further = glm::distance(scratch.faceCenter(halves[1]), meetingCentre);
    if (further < nearest) {
        half = halves[1];
        nearest = further;
    }
    const int other = halves[0] == half ? halves[1] : halves[0];
    // The two halves lie on either side of the chord, so the pushed one is the
    // one the meeting point sits over; a near-tie means this is not that shape.
    if (nearest >= glm::distance(scratch.faceCenter(other), meetingCentre)) return -1;

    // The split gives the old identity to whichever half came first in the
    // loop order; put it back on the half the push is raising.
    if (scratch.faces_[half].id != pushedId) {
        if (scratch.faces_[other].id != pushedId) return -1;
        std::swap(scratch.faces_[half].id, scratch.faces_[other].id);
    }

    const int cap = scratch.extrudeFaceStep(half, distance - meetDistance);
    if (cap < 0) return -1;

    std::string error;
    if (!scratch.validate(&error)) return -1;
    for (int otherFace = 0; otherFace < scratch.faceCount(); ++otherFace) {
        const Vec3 normal = scratch.faces_[otherFace].normal;
        for (const std::vector<int>& cycle : scratch.faceLoops(otherFace)) {
            if (cycle.empty()) return -1;
            const Vec3 origin = scratch.vertices_[cycle.front()].position;
            for (int vertex : cycle) {
                if (std::abs(glm::dot(scratch.vertices_[vertex].position - origin, normal)) >
                    kWeldTolerance)
                    return -1;
            }
        }
    }

    promoteDeltaToFullFallback();
    *this = std::move(scratch);
    return cap;
}

std::vector<std::pair<int, double>> Mesh::throughWalls(int face, double distance) const
{
    std::vector<std::pair<int, double>> walls;
    if (face < 0 || face >= faceCount()) return walls;
    if (!(distance > kGeometryEpsilon)) return walls;
    if (faceHasHoles(face)) return walls;

    const std::vector<int> loop = faceLoop(face);
    if (loop.size() < 3) return walls;
    const Vec3 delta = faces_[face].normal * distance;
    const double deltaSquared = glm::dot(delta, delta);
    if (deltaSquared <= kGeometryEpsilon) return walls;

    std::vector<char> moving(static_cast<std::size_t>(vertexCount()), 0);
    for (int vertex : loop) moving[static_cast<std::size_t>(vertex)] = 1;

    // A wall is a quad with two of the face's corners on its bottom and two
    // still ones on top; the push runs through it when each still corner sits
    // on a moving corner's path, both at the same fraction of the distance. A
    // wall whose corners are passed at different fractions needs a split this
    // construction does not build, so it simply does not count.
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const int a = loop[i];
        const int b = loop[(i + 1) % loop.size()];
        const auto slot = edgeSlots_.find(std::minmax(a, b));
        if (slot == edgeSlots_.end()) continue;
        const int halfEdge = slot->second[a < b ? 0 : 1];
        if (halfEdge < 0 || halfEdges_[halfEdge].twin < 0) continue;
        const int neighbour = halfEdges_[halfEdges_[halfEdge].twin].face;
        if (neighbour < 0 || neighbour == face) continue;
        if (std::any_of(walls.begin(), walls.end(),
                        [neighbour](const std::pair<int, double>& wall) {
                            return wall.first == neighbour;
                        }))
            continue;

        const std::vector<int> cycle = faceLoop(neighbour);
        if (cycle.size() != 4) continue;
        std::vector<int> movingCorners;
        std::vector<int> stillCorners;
        for (int vertex : cycle) {
            if (moving[static_cast<std::size_t>(vertex)])
                movingCorners.push_back(vertex);
            else
                stillCorners.push_back(vertex);
        }
        if (movingCorners.size() != 2 || stillCorners.size() != 2) continue;

        double wallFraction = -1.0;
        bool usable = true;
        for (int still : stillCorners) {
            const Vec3 stillPosition = vertices_[still].position;
            int match = -1;
            double matchFraction = 0.0;
            for (int corner : movingCorners) {
                const Vec3 from = vertices_[corner].position;
                const double t = glm::dot(stillPosition - from, delta) / deltaSquared;
                if (t <= 1e-6 || t >= 1.0 - 1e-6) continue;
                if (glm::length(stillPosition - (from + delta * t)) > kWeldTolerance) continue;
                if (match >= 0) {
                    usable = false;  // two corners of one wall meet the same point
                    break;
                }
                match = corner;
                matchFraction = t;
            }
            if (!usable || match < 0) {
                usable = false;
                break;
            }
            if (wallFraction < 0.0)
                wallFraction = matchFraction;
            else if (std::abs(wallFraction - matchFraction) > kGeometryEpsilon)
                usable = false;
        }
        if (!usable) continue;
        walls.emplace_back(neighbour, wallFraction);
    }
    return walls;
}

bool Mesh::collapseThroughWalls(int face, double distance, const std::vector<int>& walls)
{
    if (face < 0 || face >= faceCount()) return false;
    if (walls.empty()) return false;
    const std::vector<int> loop = faceLoop(face);
    if (loop.size() < 3) return false;
    const Vec3 delta = faces_[face].normal * distance;

    // Where each corner of the pushed face lands. The walls being dissolved
    // produce those landings; a corner with none belongs to a neighbour that
    // follows the push, and travels with it.
    std::vector<int> remap(static_cast<std::size_t>(vertexCount()), -1);
    for (int vertex : loop) {
        const Vec3 destination = vertices_[vertex].position + delta;
        int weld = -1;
        for (int candidate = 0; candidate < vertexCount(); ++candidate) {
            if (std::find(loop.begin(), loop.end(), candidate) != loop.end()) continue;
            if (glm::distance(vertices_[candidate].position, destination) > kWeldTolerance)
                continue;
            if (weld >= 0 && weld != candidate) return false;  // two corners share a point
            weld = candidate;
        }
        if (weld < 0) continue;
        for (int other : loop)
            if (other != vertex && remap[static_cast<std::size_t>(other)] == weld) return false;
        remap[static_cast<std::size_t>(vertex)] = weld;
    }

    std::vector<int> removed;
    removed.reserve(walls.size());
    for (int wall : walls) {
        if (wall < 0 || wall >= faceCount()) return false;
        removed.push_back(faces_[wall].id);
    }

    // A corner may only travel when every face that touches it travels with the
    // whole edge it sits on. A face that meets the push at one corner alone —
    // the wall of a step beside it, for example — would be dragged into a
    // trapezoid by this collapse, which is a split it does not build. Refuse
    // instead, and let the caller keep its answer.
    const auto moving = [&loop](int vertex) {
        return std::find(loop.begin(), loop.end(), vertex) != loop.end();
    };
    for (int other = 0; other < faceCount(); ++other) {
        if (other == face) continue;
        if (std::find(removed.begin(), removed.end(), faces_[other].id) != removed.end()) continue;
        for (const std::vector<int>& cycle : faceLoops(other)) {
            const std::size_t count = cycle.size();
            for (std::size_t i = 0; i < count; ++i) {
                if (!moving(cycle[i])) continue;
                const bool nextMoves = moving(cycle[(i + 1) % count]);
                const bool previousMoves = moving(cycle[(i + count - 1) % count]);
                if (!nextMoves && !previousMoves) return false;
            }
        }
    }

    for (int vertex : loop)
        if (remap[static_cast<std::size_t>(vertex)] < 0)
            vertices_[vertex].position += delta;

    const auto applyRemap = [&remap](std::vector<int>& cycle) {
        for (int& vertex : cycle)
            if (remap[static_cast<std::size_t>(vertex)] >= 0)
                vertex = remap[static_cast<std::size_t>(vertex)];
        cycle.erase(std::unique(cycle.begin(), cycle.end()), cycle.end());
        if (cycle.size() > 1 && cycle.front() == cycle.back()) cycle.pop_back();
    };

    std::vector<std::vector<int>> loops;
    std::vector<std::vector<std::vector<int>>> holes;
    std::vector<int> faceIds;
    loops.reserve(faces_.size());
    holes.reserve(faces_.size());
    faceIds.reserve(faces_.size());
    for (int other = 0; other < faceCount(); ++other) {
        if (std::find(removed.begin(), removed.end(), faces_[other].id) != removed.end())
            continue;
        std::vector<std::vector<int>> all = faceLoops(other);
        if (all.empty()) return false;
        std::vector<int> outer = all.front();
        std::vector<std::vector<int>> faceHoles(all.begin() + 1, all.end());
        applyRemap(outer);
        for (std::vector<int>& hole : faceHoles) applyRemap(hole);
        faceHoles.erase(std::remove_if(faceHoles.begin(), faceHoles.end(),
                                       [](const std::vector<int>& hole) {
                                           return hole.size() < 3;
                                       }),
                        faceHoles.end());
        if (outer.size() < 3) return false;
        loops.push_back(std::move(outer));
        holes.push_back(std::move(faceHoles));
        faceIds.push_back(faces_[other].id);
    }

    return rebuildFromLoops(loops, faceIds, &holes, hasNonManifoldEdges());
}

int Mesh::extrudeFacePast(int face, double distance)
{
    // The walls the push runs through, each with the fraction of the distance
    // at which it collapses. Nothing to pass means this is not that case.
    const std::vector<std::pair<int, double>> walls = throughWalls(face, distance);
    if (walls.empty()) return -1;

    // One wall on its own is the shape every single step has always been built
    // from, and its construction also settles geometry the collapse below must
    // refuse: a step's own wall meets the push at a corner, not along an edge.
    // Several walls folding together is the case that construction cannot take.
    if (walls.size() == 1) return extrudeFacePastSingleWall(face, distance);

    // The nearest wall is reached first, and no wall beyond it can fold before
    // it. Walls that reach the same height fold together, which is the case of
    // a floor between two walls of one height.
    double fraction = walls.front().second;
    for (const std::pair<int, double>& wall : walls)
        fraction = std::min(fraction, wall.second);
    const double meetDistance = fraction * distance;
    if (!(meetDistance > kGeometryEpsilon)) return -1;

    const int pushedId = faces_[face].id;

    // Work on a copy: a refusal halfway through must leave the model untouched.
    Mesh scratch = *this;
    const int pushed = scratch.faceIndexById(pushedId);
    if (pushed < 0) return -1;

    std::vector<int> folding;
    for (const std::pair<int, double>& wall : walls) {
        if (std::abs(wall.second - fraction) > kGeometryEpsilon) continue;
        const int folded = scratch.faceIndexById(faces_[wall.first].id);
        if (folded < 0) return -1;
        folding.push_back(folded);
    }
    if (folding.empty()) return -1;
    if (!scratch.collapseThroughWalls(pushed, meetDistance, folding)) return -1;

    // The face keeps its identity, so a selection or a typed correction follows
    // it through the rebuild.
    const int landed = scratch.faceIndexById(pushedId);
    if (landed < 0) return -1;

    // The rest of the push: through the next wall when one still stands in the
    // way, and as an ordinary step on the surface the face has now reached when
    // none does.
    const double remaining = distance - meetDistance;
    if (!(remaining > kGeometryEpsilon)) return -1;
    int cap = -1;
    if (!scratch.throughWalls(landed, remaining).empty())
        cap = scratch.extrudeFacePast(landed, remaining);
    else
        cap = scratch.extrudeFaceStep(landed, remaining);
    if (cap < 0) return -1;

    std::string error;
    if (!scratch.validate(&error)) return -1;
    for (int otherFace = 0; otherFace < scratch.faceCount(); ++otherFace) {
        const Vec3 normal = scratch.faces_[otherFace].normal;
        for (const std::vector<int>& cycle : scratch.faceLoops(otherFace)) {
            if (cycle.empty()) return -1;
            const Vec3 origin = scratch.vertices_[cycle.front()].position;
            for (int vertex : cycle) {
                if (std::abs(glm::dot(scratch.vertices_[vertex].position - origin, normal)) >
                    kWeldTolerance)
                    return -1;
            }
        }
    }

    promoteDeltaToFullFallback();
    *this = std::move(scratch);
    return cap;
}

int Mesh::extrudeFaceDetached(int face, double distance, PushPullRefusal* refusal)
{
    const auto refuse = [refusal](PushPullRefusal reason) {
        if (refusal) *refusal = reason;
        return -1;
    };
    if (refusal) *refusal = PushPullRefusal::None;

    if (face < 0 || face >= faceCount()) return refuse(PushPullRefusal::InvalidFace);
    if (std::abs(distance) <= kGeometryEpsilon) return refuse(PushPullRefusal::NoDistance);

    const std::vector<std::vector<int>> detachedLoops = faceLoops(face);
    if (detachedLoops.empty() || detachedLoops.front().size() < 3)
        return refuse(PushPullRefusal::FaceHasOpening);

    const Vec3 normal = faces_[face].normal;
    const bool forward = distance > 0.0;
    const Vec3 delta = normal * distance;

    // A detached volume owns fresh vertices because its source face may already
    // have two neighbours on an edge. That is safe while the volume grows away
    // from the solid, but an inward push on a split side can sweep one of its
    // boundary walls across a coplanar neighbour (the bottom or top face of a
    // box). Adding that wall would create two independent faces in the same
    // plane, which renders as z-fighting and looks like the neighbour vanished.
    // Refuse that edit instead.
    for (const std::vector<int>& cycle : detachedLoops) {
        const int cycleCount = static_cast<int>(cycle.size());
        for (int i = 0; i < cycleCount; ++i) {
            if (wallSweepsIntoNeighbour(face, cycle[static_cast<std::size_t>(i)],
                                        cycle[static_cast<std::size_t>((i + 1) % cycleCount)],
                                        delta))
                return refuse(PushPullRefusal::SweepsIntoNeighbour);
        }
    }

    // The new volume gets its own boundary vertices, sitting exactly on the
    // face's boundary. Reusing the face's vertices would put a third face on
    // every edge of the surface and break the half-edge structure.
    const std::size_t vertexMark = vertices_.size();
    const int faceIdMark = nextFaceId_;
    std::vector<std::vector<int>> base(detachedLoops.size());
    std::vector<std::vector<int>> top(detachedLoops.size());
    for (std::size_t li = 0; li < detachedLoops.size(); ++li) {
        base[li].reserve(detachedLoops[li].size());
        top[li].reserve(detachedLoops[li].size());
        for (int index : detachedLoops[li]) {
            base[li].push_back(addVertex(vertices_[index].position));
            top[li].push_back(addVertex(vertices_[index].position + normal * distance));
        }
    }

    // Walls wind outward in both directions: `low` is the end the volume grows
    // from and `high` is where it ends, whichever way the face points.
    const auto low = [&](std::size_t li, int i) { return forward ? base[li][i] : top[li][i]; };
    const auto high = [&](std::size_t li, int i) { return forward ? top[li][i] : base[li][i]; };

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes;
    holes.reserve(faces_.size() + 64);
    for (int other = 0; other < faceCount(); ++other) {
        std::vector<std::vector<int>> all = faceLoops(other);
        if (!all.empty()) all.erase(all.begin());
        holes.push_back(std::move(all));
    }

    std::vector<int> faceIds;
    faceIds.reserve(faces_.size() + 64);
    for (const Face& entry : faces_) faceIds.push_back(entry.id);

    for (std::size_t li = 0; li < detachedLoops.size(); ++li) {
        const int cycleCount = static_cast<int>(detachedLoops[li].size());
        for (int i = 0; i < cycleCount; ++i) {
            const int j = (i + 1) % cycleCount;
            loops.push_back({low(li, i), low(li, j), high(li, j), high(li, i)});
            holes.push_back({});
            faceIds.push_back(nextFaceId_++);
        }
    }

    // The cap sits at the far end and faces along the movement. When it lands
    // exactly on an existing face, that face already covers the patch: adding
    // the cap would put two faces on one surface, so let the existing one close
    // the volume.
    std::vector<int> cap = top.front();
    if (!forward) std::reverse(cap.begin(), cap.end());
    const int cover = top.size() == 1 ? faceCoveringLoop(cap, face) : -1;
    if (cover < 0) {
        loops.push_back(cap);
        holes.push_back({});
        for (std::size_t li = 1; li < top.size(); ++li) holes.back().push_back(top[li]);
        faceIds.push_back(nextFaceId_++);
    }

    const int capIndex = static_cast<int>(loops.size()) - 1;
    const bool allowExistingNonManifold = hasNonManifoldEdges();
    if (!rebuildFromLoops(loops, faceIds, &holes, allowExistingNonManifold)) {
        // A refused rebuild must not leave the volume's vertices behind.
        vertices_.resize(vertexMark);
        nextFaceId_ = faceIdMark;
        rebuildSpatialHash();
        return refuse(PushPullRefusal::RebuildFailed);
    }
    softenExtrudedSeams(base, top);
    return cover >= 0 ? cover : capIndex;
}

int Mesh::extrudeFaceStep(int face, double distance, PushPullRefusal* refusal)
{
    const auto refuse = [refusal](PushPullRefusal reason) {
        if (refusal) *refusal = reason;
        return -1;
    };
    if (refusal) *refusal = PushPullRefusal::None;

    if (face < 0 || face >= faceCount()) return refuse(PushPullRefusal::InvalidFace);
    if (std::abs(distance) <= kGeometryEpsilon) return refuse(PushPullRefusal::NoDistance);

    const std::vector<std::vector<int>> stepLoops = faceLoops(face);
    if (stepLoops.empty() || stepLoops.front().size() < 3)
        return refuse(PushPullRefusal::FaceHasOpening);

    const Vec3 delta = faces_[face].normal * distance;

    // A wall that would lie in the plane of the neighbour across its edge is
    // the symptom of a cut that opens out of the solid: a rectangle drawn flush
    // with a board's edge, then pushed in, should trim that edge instead of
    // building a duplicate wall. Collect those edges; a ring face keeps the old
    // refusal, because its neighbours are what keeps the opening closed.
    std::vector<int> openEdges;
    for (const std::vector<int>& loop : stepLoops) {
        const int count = static_cast<int>(loop.size());
        for (int i = 0; i < count; ++i) {
            if (!wallSweepsIntoNeighbour(face, loop[i], loop[(i + 1) % count], delta)) continue;
            if (stepLoops.size() != 1) return refuse(PushPullRefusal::SweepsIntoNeighbour);
            openEdges.push_back(i);
        }
    }
    if (!openEdges.empty()) {
        if (distance < 0.0) {
            const int opened = extrudeFaceOpen(face, distance, openEdges, refusal);
            if (opened >= 0) return opened;
            return -1;  // the open cut named its own reason
        }
        return refuse(PushPullRefusal::SweepsIntoNeighbour);
    }

    // The same construction works inwards. A forward push raises the cap and
    // stands new walls on the boundary the face had; a negative one lowers it
    // into the solid, and those same walls, wound the other way by the loop
    // order, become the sides of a recess whose neighbours keep their shape.
    // Only a face stitched all round has a solid to cut into, and the recess has
    // to stop before the far side: past it there would be no floor.
    if (distance < 0.0) {
        bool stitched = true;
        for (const std::vector<int>& loop : stepLoops) {
            const int count = static_cast<int>(loop.size());
            for (int i = 0; i < count && stitched; ++i) {
                const auto slot =
                    edgeSlots_.find(std::minmax(loop[i], loop[(i + 1) % count]));
                if (slot == edgeSlots_.end()) {
                    stitched = false;
                    break;
                }
                const int halfEdge =
                    slot->second[loop[i] < loop[(i + 1) % count] ? 0 : 1];
                if (halfEdge < 0 || halfEdges_[halfEdge].twin < 0) stitched = false;
            }
        }
        if (!stitched) return refuse(PushPullRefusal::RecessNeedsFloor);
        if (-distance >= clearanceAlong(face, delta))
            return refuse(PushPullRefusal::RecessNeedsFloor);
    }

    // Every loop of the face gets its own raised copy. A simple face is the
    // one-loop case; a ring becomes a collar whose outer and inner walls stand
    // on the two boundaries and whose cap keeps the opening. The corners weld
    // onto geometry they land on, which is what stitches a step to what it
    // reaches; `weld` is false only on the retry below.
    std::vector<std::vector<int>> topLoops(stepLoops.size());
    const auto raiseTop = [&](bool weld) {
        for (std::size_t li = 0; li < stepLoops.size(); ++li) {
            topLoops[li].clear();
            topLoops[li].reserve(stepLoops[li].size());
            for (int index : stepLoops[li]) {
                const Vec3 raised = vertices_[static_cast<std::size_t>(index)].position + delta;
                topLoops[li].push_back(weld ? addVertexWelded(raised) : addVertex(raised));
            }
        }
    };
    raiseTop(true);

    // A step whose top would land on existing geometry has nowhere to stand: a
    // cap there would duplicate the face it touches. Refuse rather than stack.
    if (faceCoveringLoop(topLoops.front(), face) >= 0)
        return refuse(PushPullRefusal::LandsOnFace);

    // The face leaves the surface and becomes the step's top: same id, so its
    // colour, its selection and its group membership travel with it. The walls
    // stand on the boundary the face had, which is why the neighbours keep
    // their own shape instead of being dragged along.
    const int faceId = faces_[face].id;
    const bool allowExistingNonManifold = hasNonManifoldEdges();

    std::vector<std::pair<Vec3, Vec3>> baseSegments;
    const auto commit = [&]() {
        std::vector<std::vector<int>> loops;
        std::vector<std::vector<std::vector<int>>> holes;
        std::vector<int> faceIds;
        const std::size_t extra = static_cast<std::size_t>(stepLoops.front().size() +
                                                          stepLoops.size() + 1);
        loops.reserve(faces_.size() + extra);
        holes.reserve(faces_.size() + extra);
        faceIds.reserve(faces_.size() + extra);
        baseSegments.clear();
        for (int other = 0; other < faceCount(); ++other) {
            if (other == face) continue;
            // Holes travel with their face: dropping them would turn every ring in
            // the model into a solid patch just because some other face moved.
            std::vector<std::vector<int>> all = faceLoops(other);
            std::vector<int> outerLoop;
            if (!all.empty()) {
                outerLoop = std::move(all.front());
                all.erase(all.begin());
            }
            loops.push_back(std::move(outerLoop));
            holes.push_back(std::move(all));
            faceIds.push_back(faces_[other].id);
        }
        for (std::size_t li = 0; li < stepLoops.size(); ++li) {
            const int count = static_cast<int>(stepLoops[li].size());
            for (int i = 0; i < count; ++i) {
                const int j = (i + 1) % count;
                const int a = stepLoops[li][static_cast<std::size_t>(i)];
                const int b = stepLoops[li][static_cast<std::size_t>(j)];
                loops.push_back({a, b, topLoops[li][static_cast<std::size_t>(j)],
                                 topLoops[li][static_cast<std::size_t>(i)]});
                holes.push_back({});
                faceIds.push_back(nextFaceId_++);
                baseSegments.emplace_back(vertices_[a].position, vertices_[b].position);
            }
        }
        loops.push_back(topLoops.front());
        holes.push_back(
            std::vector<std::vector<int>>(topLoops.begin() + 1, topLoops.end()));
        faceIds.push_back(faceId);
        return rebuildFromLoops(loops, faceIds, &holes, allowExistingNonManifold);
    };

    bool built = commit();
    if (!built) {
        // A raised cap can land exactly on an edge of the geometry it reaches:
        // its corner then sits on an existing vertex whose edge already carries
        // two faces, and welding would ask for a third, so the rebuild refuses.
        // Build the cap on its own vertices instead: the new surface still ends
        // on that line and the form reads as joined, which is the result the
        // same push reaches when it is made in two steps. Nothing is shared, so
        // no existing face is counted twice.
        raiseTop(false);
        built = commit();
    }
    if (!built) {
        pruneUnusedVertices();
        return refuse(PushPullRefusal::RebuildFailed);
    }
    softenExtrudedSeams(stepLoops, topLoops);

    // Dissolve coplanar seams where a new step wall extends flush with an
    // existing face (for example, pushing out part of a split side face to
    // form an L-shaped solid without dividing lines at the 90-degree joint).
    const auto findVertexNear = [this](const Vec3& p) {
        for (int v = 0; v < vertexCount(); ++v) {
            if (glm::distance(vertices_[v].position, p) <= kWeldTolerance) return v;
        }
        return -1;
    };
    for (const auto& [posA, posB] : baseSegments) {
        int seam = -1;
        for (int h = 0; h < halfEdgeCount(); ++h) {
            const HalfEdge& edge = halfEdges_[h];
            if (edge.twin < 0 || edge.origin < 0 || edge.next < 0) continue;
            const int dest = halfEdges_[edge.next].origin;
            if (dest < 0) continue;
            const Vec3& p0 = vertices_[edge.origin].position;
            const Vec3& p1 = vertices_[dest].position;
            const bool match = (glm::distance(p0, posA) <= kWeldTolerance &&
                                glm::distance(p1, posB) <= kWeldTolerance) ||
                               (glm::distance(p0, posB) <= kWeldTolerance &&
                                glm::distance(p1, posA) <= kWeldTolerance);
            if (!match) continue;
            seam = h;
            break;
        }
        if (seam < 0) continue;

        const int faceA = halfEdges_[seam].face;
        const int faceB = halfEdges_[halfEdges_[seam].twin].face;
        if (faceA < 0 || faceB < 0 || faceA == faceB) continue;
        const Vec3 normalA = faces_[faceA].normal;
        const Vec3 normalB = faces_[faceB].normal;
        if (glm::dot(normalA, normalB) <= 1.0 - kGeometryEpsilon) continue;
        const Vec3 originA = vertices_[halfEdges_[faces_[faceA].halfEdge].origin].position;
        const Vec3 originB = vertices_[halfEdges_[faces_[faceB].halfEdge].origin].position;
        if (std::abs(glm::dot(normalA, originB - originA)) > kPlaneTolerance) continue;

        if (eraseEdge(seam)) {
            const int va = findVertexNear(posA);
            if (va >= 0) eraseSplitVertex(va);
            const int vb = findVertexNear(posB);
            if (vb >= 0) eraseSplitVertex(vb);
        }
    }

    return faceIndexById(faceId);
}

int Mesh::extrudeFaceOpen(int face, double distance, const std::vector<int>& openEdges,
                          PushPullRefusal* refusal)
{
    const auto refuse = [refusal](PushPullRefusal reason) {
        if (refusal) *refusal = reason;
        return -1;
    };
    if (refusal) *refusal = PushPullRefusal::None;
    if (face < 0 || face >= faceCount()) return refuse(PushPullRefusal::InvalidFace);
    if (!(distance < -kGeometryEpsilon)) return refuse(PushPullRefusal::NoDistance);

    const std::vector<std::vector<int>> faceRings = faceLoops(face);
    if (faceRings.size() != 1 || faceRings.front().size() < 3)
        return refuse(PushPullRefusal::FaceHasOpening);
    const std::vector<int> loop = faceRings.front();
    const int count = static_cast<int>(loop.size());

    std::vector<int> isOpen(static_cast<std::size_t>(count), 0);
    for (int index : openEdges)
        if (index >= 0 && index < count) isOpen[static_cast<std::size_t>(index)] = 1;

    // An edge with no neighbouring face is an open rim, such as the base of a
    // volume stood on another face. A cut that reaches one opens out there:
    // nothing stands on that side and there is no neighbour face to trim, so it
    // is open without joining the trim list below.
    std::vector<char> borderEdge(static_cast<std::size_t>(count), 0);
    std::vector<int> trimEdges;
    trimEdges.reserve(openEdges.size());
    for (int i = 0; i < count; ++i) {
        const auto slot = edgeSlots_.find(std::minmax(loop[i], loop[(i + 1) % count]));
        bool border = slot == edgeSlots_.end();
        if (!border) {
            const int halfEdge = slot->second[loop[i] < loop[(i + 1) % count] ? 0 : 1];
            border = halfEdge < 0 || halfEdges_[halfEdge].twin < 0;
        }
        if (border) {
            borderEdge[static_cast<std::size_t>(i)] = 1;
            isOpen[static_cast<std::size_t>(i)] = 1;
        }
    }
    for (int index : openEdges) {
        if (index >= 0 && index < count && !borderEdge[static_cast<std::size_t>(index)])
            trimEdges.push_back(index);
    }

    // The cut has to leave a wall standing somewhere: a footprint bounded only
    // by open edges is the whole surface, which is an ordinary push (or one
    // through the solid), not a joint.
    int interiorEdges = 0;
    for (int i = 0; i < count; ++i) interiorEdges += isOpen[i] ? 0 : 1;
    if (interiorEdges == 0) return refuse(PushPullRefusal::SweepsIntoNeighbour);

    const Vec3 normal = faces_[face].normal;
    const Vec3 delta = normal * distance;
    if (-distance >= clearanceAlong(face, delta)) return refuse(PushPullRefusal::RecessNeedsFloor);

    // Work on a copy: a refusal halfway through must leave the model untouched.
    Mesh scratch = *this;
    const int pushedId = faces_[face].id;

    std::vector<int> lowered(static_cast<std::size_t>(count), -1);
    for (int i = 0; i < count; ++i)
        lowered[static_cast<std::size_t>(i)] = scratch.addVertexWelded(
            vertices_[loop[static_cast<std::size_t>(i)]].position + delta);

    std::vector<std::vector<int>> loops = scratch.allLoops();
    std::vector<int> faceIds;
    faceIds.reserve(scratch.faces_.size());
    for (const Face& entry : scratch.faces_) faceIds.push_back(entry.id);

    // Trim each neighbour the cut opens into. The footprint edge runs a -> b;
    // the neighbour's loop runs b -> a, and the rectangle b, b', a', a is removed
    // from it. The notch's own sides stay only where the footprint's neighbouring
    // edge is interior, because there a wall of the cut stands on them.
    for (int i : trimEdges) {
        const int a = loop[static_cast<std::size_t>(i)];
        const int b = loop[static_cast<std::size_t>((i + 1) % count)];
        const auto slot = scratch.edgeSlots_.find(std::minmax(a, b));
        if (slot == scratch.edgeSlots_.end()) return refuse(PushPullRefusal::RebuildFailed);
        const int halfEdge = slot->second[a < b ? 0 : 1];
        const int twin = scratch.halfEdges_[static_cast<std::size_t>(halfEdge)].twin;
        if (twin < 0) return refuse(PushPullRefusal::RebuildFailed);
        const int neighbour = scratch.halfEdges_[static_cast<std::size_t>(twin)].face;
        if (neighbour < 0 || neighbour == face) return refuse(PushPullRefusal::RebuildFailed);
        if (scratch.faceLoops(neighbour).size() != 1)
            return refuse(PushPullRefusal::FaceHasOpening);

        // Both ends of the notch have to stay on the neighbour: a deeper cut
        // would pass out of its far side and leave a face folded through itself.
        for (int corner : {a, b}) {
            const Vec3 loweredPoint =
                vertices_[static_cast<std::size_t>(corner)].position + delta;
            if (!scratch.pointWithinFace(neighbour, loweredPoint))
                return refuse(PushPullRefusal::RecessNeedsFloor);
        }

        std::vector<int>& target = loops[static_cast<std::size_t>(neighbour)];
        const std::size_t targetCount = target.size();
        std::size_t at = targetCount;
        for (std::size_t j = 0; j < targetCount; ++j) {
            if (target[j] == b && target[(j + 1) % targetCount] == a) {
                at = j;
                break;
            }
        }
        if (at == targetCount) return refuse(PushPullRefusal::RebuildFailed);

        const bool keepA = !isOpen[static_cast<std::size_t>((i + count - 1) % count)];
        const bool keepB = !isOpen[static_cast<std::size_t>((i + 1) % count)];

        std::vector<int> trimmed;
        trimmed.reserve(targetCount + 2);
        for (std::size_t j = 0; j < targetCount; ++j) {
            if (j == at) {
                if (keepB) trimmed.push_back(b);
                trimmed.push_back(lowered[static_cast<std::size_t>((i + 1) % count)]);
                trimmed.push_back(lowered[static_cast<std::size_t>(i)]);
                if (keepA) trimmed.push_back(a);
                continue;
            }
            if (j == (at + 1) % targetCount) continue;  // a, already placed or removed
            trimmed.push_back(target[j]);
        }
        if (trimmed.size() < 3) return refuse(PushPullRefusal::RebuildFailed);
        target = std::move(trimmed);
    }

    // The face leaves the surface and becomes the cut's floor, keeping its id
    // so its colour and selection travel with it. Walls stand only on the
    // interior edges; the open ones are now the mouth of the cut.
    std::vector<int> floorLoop;
    floorLoop.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) floorLoop.push_back(lowered[static_cast<std::size_t>(i)]);
    loops[static_cast<std::size_t>(face)] = std::move(floorLoop);

    for (int i = 0; i < count; ++i) {
        if (isOpen[static_cast<std::size_t>(i)]) continue;
        const int j = (i + 1) % count;
        loops.push_back({loop[static_cast<std::size_t>(i)], loop[static_cast<std::size_t>(j)],
                         lowered[static_cast<std::size_t>(j)],
                         lowered[static_cast<std::size_t>(i)]});
        faceIds.push_back(scratch.nextFaceId_++);
    }

    if (!scratch.rebuildFromLoops(loops, faceIds, nullptr, scratch.hasNonManifoldEdges()))
        return refuse(PushPullRefusal::RebuildFailed);
    std::string error;
    if (!scratch.validate(&error)) return refuse(PushPullRefusal::RebuildFailed);

    const int floor = scratch.faceIndexById(pushedId);
    if (floor < 0) return refuse(PushPullRefusal::RebuildFailed);
    scratch.softenExtrudedSeams({loop}, {lowered});
    promoteDeltaToFullFallback();
    *this = std::move(scratch);
    return floor;
}

int Mesh::extrudeFaceThrough(int face, PushPullRefusal* refusal)
{
    WB_PROFILE_SCOPE("Mesh::extrudeFaceThrough");
    const auto refuse = [refusal](PushPullRefusal reason) {
        if (refusal) *refusal = reason;
        return -1;
    };
    if (refusal) *refusal = PushPullRefusal::None;
    if (face < 0 || face >= faceCount()) return refuse(PushPullRefusal::InvalidFace);
    const std::vector<std::vector<int>> rings = faceLoops(face);
    if (rings.size() != 1 || rings.front().size() < 3)
        return refuse(PushPullRefusal::FaceHasOpening);
    const std::vector<int> loop = rings.front();
    const int count = static_cast<int>(loop.size());
    const Vec3 normal = faces_[face].normal;

    const double clearance = clearanceAlong(face, -normal);
    if (!std::isfinite(clearance) || clearance <= kGeometryEpsilon)
        return refuse(PushPullRefusal::RecessNeedsFloor);
    const Vec3 delta = -normal * clearance;
    if (sweepsThroughAnotherSolid(face, delta))
        return refuse(PushPullRefusal::SweepsThroughAnotherSolid);

    std::vector<Vec3> nearPositions;
    std::vector<int> nearIds;
    std::vector<Vec3> exitPositions;
    nearPositions.reserve(static_cast<std::size_t>(count));
    nearIds.reserve(static_cast<std::size_t>(count));
    exitPositions.reserve(static_cast<std::size_t>(count));
    for (int vertex : loop) {
        const Vec3& p = vertices_[vertex].position;
        nearPositions.push_back(p);
        nearIds.push_back(vertices_[vertex].id);
        exitPositions.push_back(p + delta);
    }

    std::vector<char> open(static_cast<std::size_t>(count), 0);
    std::vector<Vec3> neighbourNormals(static_cast<std::size_t>(count), Vec3(0.0));
    int wallCount = 0;
    for (int i = 0; i < count; ++i) {
        const int j = (i + 1) % count;
        if (!wallSweepsIntoNeighbour(face, loop[i], loop[j], delta)) {
            ++wallCount;
            continue;
        }
        open[static_cast<std::size_t>(i)] = 1;
        const auto slot = edgeSlots_.find(std::minmax(loop[i], loop[j]));
        if (slot == edgeSlots_.end()) return refuse(PushPullRefusal::RebuildFailed);
        const int halfEdge = slot->second[loop[i] < loop[j] ? 0 : 1];
        if (halfEdge < 0 || halfEdges_[halfEdge].twin < 0)
            return refuse(PushPullRefusal::RebuildFailed);
        const int neighbour = halfEdges_[halfEdges_[halfEdge].twin].face;
        if (neighbour < 0 || neighbour == face)
            return refuse(PushPullRefusal::RebuildFailed);
        neighbourNormals[static_cast<std::size_t>(i)] = faces_[neighbour].normal;
    }
    if (wallCount == 0) return refuse(PushPullRefusal::SweepsIntoNeighbour);

    const int footprintId = faces_[face].id;
    Mesh scratch = *this;

    // Subtracts one polygon from the surface lying in a given plane. The polygon
    // may touch the face boundary (the cut opening out of a side) or sit inside
    // it (a hole); interior cells are removed and the remaining cells stay.
    const auto subtractFromPlane = [&](const Vec3& planeNormal, const Vec3& planeOrigin,
                                       const std::vector<Vec3>& polygon) -> bool {
        std::vector<Vec3> cleaned;
        for (const Vec3& p : polygon) {
            if (cleaned.empty() || glm::distance(cleaned.back(), p) > kWeldTolerance)
                cleaned.push_back(p);
        }
        while (cleaned.size() > 1 &&
               glm::distance(cleaned.front(), cleaned.back()) <= kWeldTolerance)
            cleaned.pop_back();
        if (cleaned.size() < 3) return false;

        const Vec3 unitNormal = glm::normalize(planeNormal);
        const Vec3 helper = std::abs(unitNormal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0)
                                                         : Vec3(0.0, 1.0, 0.0);
        const Vec3 pu = glm::normalize(glm::cross(helper, unitNormal));
        const Vec3 pv = glm::cross(unitNormal, pu);
        const auto project = [&](const Vec3& p) {
            const Vec3 d = p - planeOrigin;
            return glm::dvec2(glm::dot(d, pu), glm::dot(d, pv));
        };
        std::vector<glm::dvec2> poly2;
        poly2.reserve(cleaned.size());
        for (const Vec3& p : cleaned) poly2.push_back(project(p));
        Vec3 average(0.0);
        for (const Vec3& p : cleaned) average += p;
        const glm::dvec2 centroid2 = project(average / static_cast<double>(cleaned.size()));

        const auto buildRings = [&](int target,
                                    std::vector<std::vector<glm::dvec2>>& out) {
            out.clear();
            for (const std::vector<int>& ring : scratch.faceLoops(target)) {
                std::vector<glm::dvec2> flat;
                flat.reserve(ring.size());
                for (int vertex : ring)
                    flat.push_back(project(scratch.vertices_[vertex].position));
                out.push_back(std::move(flat));
            }
        };
        const auto pointStrictlyInRings =
            [&](const std::vector<std::vector<glm::dvec2>>& all, const glm::dvec2& point) {
                if (all.empty() || !pointInPolygon2(all.front(), point)) return false;
                for (std::size_t hi = 1; hi < all.size(); ++hi)
                    if (pointInPolygon2(all[hi], point)) return false;
                for (const std::vector<glm::dvec2>& ring : all) {
                    for (std::size_t i = 0; i < ring.size(); ++i) {
                        if (pointOnSegment2(ring[i], ring[(i + 1) % ring.size()], point, kGeometryEpsilon))
                            return false;
                    }
                }
                return true;
            };
        const auto pointInsideOrOn = [&](const std::vector<glm::dvec2>& ring,
                                         const glm::dvec2& point) {
            if (pointInPolygon2(ring, point)) return true;
            for (std::size_t i = 0; i < ring.size(); ++i) {
                if (pointOnSegment2(ring[i], ring[(i + 1) % ring.size()], point, kPlaneTolerance))
                    return true;
            }
            return false;
        };

        for (int pass = 0; pass < 16; ++pass) {
            int target = -1;
            for (int f = 0; f < scratch.faceCount(); ++f) {
                if (std::abs(glm::dot(scratch.faces_[f].normal, unitNormal)) < 1.0 - kParallelTolerance)
                    continue;
                const int start = scratch.faces_[f].halfEdge;
                if (start < 0 || start >= scratch.halfEdgeCount()) continue;
                const Vec3 fOrigin =
                    scratch.vertices_[scratch.halfEdges_[start].origin].position;
                if (std::abs(glm::dot(fOrigin - planeOrigin, unitNormal)) > kRimPlanarTolerance) continue;
                std::vector<std::vector<glm::dvec2>> targetRings;
                buildRings(f, targetRings);
                if (pointStrictlyInRings(targetRings, centroid2)) {
                    target = f;
                    break;
                }
            }
            if (target < 0) return pass > 0;
            std::vector<std::vector<glm::dvec2>> targetRings;
            buildRings(target, targetRings);
            bool strictlyInterior = pointStrictlyInRings(targetRings, centroid2);
            for (const glm::dvec2& point : poly2) {
                if (!pointStrictlyInRings(targetRings, point)) strictlyInterior = false;
            }
            for (std::size_t i = 0; i < poly2.size(); ++i) {
                const glm::dvec2 mid = (poly2[i] + poly2[(i + 1) % poly2.size()]) * 0.5;
                if (!pointStrictlyInRings(targetRings, mid)) strictlyInterior = false;
            }
            if (strictlyInterior) {
                const int innerFace = scratch.splitFaceByInnerLoop(target, cleaned);
                if (innerFace < 0) return false;
                if (!scratch.removeFace(innerFace)) return false;
                continue;
            }
            if (scratch.splitFaceByPolygon(target, cleaned) < 0) return false;
            // Every coplanar cell that lies wholly inside the polygon goes. They
            // are all found first and then removed in one rebuild, rather than
            // rebuilding the whole mesh once per removed cell.
            std::vector<int> cutCells;
            for (int f = 0; f < scratch.faceCount(); ++f) {
                    if (std::abs(glm::dot(scratch.faces_[f].normal, unitNormal)) < 1.0 - kParallelTolerance)
                        continue;
                    const int start = scratch.faces_[f].halfEdge;
                    if (start < 0 || start >= scratch.halfEdgeCount()) continue;
                    const Vec3 fOrigin =
                        scratch.vertices_[scratch.halfEdges_[start].origin].position;
                    if (std::abs(glm::dot(fOrigin - planeOrigin, unitNormal)) > kRimPlanarTolerance) continue;
                    std::vector<std::vector<glm::dvec2>> cellRings;
                    buildRings(f, cellRings);
                    if (cellRings.empty() || cellRings.front().size() < 3) continue;
                    bool allInside = true;
                    for (const glm::dvec2& point : cellRings.front()) {
                        if (!pointInsideOrOn(poly2, point)) {
                            allInside = false;
                            break;
                        }
                    }
                    if (!allInside) continue;
                    if (!pointInPolygon2(poly2, project(scratch.faceCenter(f)))) continue;
                    cutCells.push_back(f);
            }
            if (cutCells.empty()) return false;
            if (!scratch.removeFaces(cutCells)) return false;
        }
        return false;
    };

    if (!subtractFromPlane(-normal, exitPositions[0], exitPositions))
        return refuse(PushPullRefusal::RecessNeedsFloor);
    for (int i = 0; i < count; ++i) {
        if (!open[static_cast<std::size_t>(i)]) continue;
        const int j = (i + 1) % count;
        const std::vector<Vec3> sideCut{nearPositions[static_cast<std::size_t>(i)],
                                        nearPositions[static_cast<std::size_t>(j)],
                                        exitPositions[static_cast<std::size_t>(j)],
                                        exitPositions[static_cast<std::size_t>(i)]};
        if (!subtractFromPlane(neighbourNormals[static_cast<std::size_t>(i)],
                               nearPositions[static_cast<std::size_t>(i)], sideCut))
            return refuse(PushPullRefusal::RebuildFailed);
    }

    std::vector<int> currentLoop(static_cast<std::size_t>(count), -1);
    for (int i = 0; i < count; ++i) {
        currentLoop[static_cast<std::size_t>(i)] =
            scratch.vertexIndexById(nearIds[static_cast<std::size_t>(i)]);
        if (currentLoop[static_cast<std::size_t>(i)] < 0)
            return refuse(PushPullRefusal::RebuildFailed);
    }
    std::vector<int> lowered(static_cast<std::size_t>(count), -1);
    std::vector<int> exitIds;
    exitIds.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        lowered[static_cast<std::size_t>(i)] =
            scratch.addVertexWelded(exitPositions[static_cast<std::size_t>(i)]);
        if (lowered[static_cast<std::size_t>(i)] < 0)
            return refuse(PushPullRefusal::RebuildFailed);
        exitIds.push_back(scratch.vertices_[static_cast<std::size_t>(lowered[static_cast<std::size_t>(i)])].id);
    }
    const int footprintIndex = scratch.faceIndexById(footprintId);
    if (footprintIndex < 0) return refuse(PushPullRefusal::RebuildFailed);

    std::vector<std::vector<int>> finalLoops;
    std::vector<std::vector<std::vector<int>>> finalHoles;
    std::vector<int> finalIds;
    const std::size_t extra = static_cast<std::size_t>(count) + 1;
    finalLoops.reserve(static_cast<std::size_t>(scratch.faceCount()) + extra);
    finalHoles.reserve(static_cast<std::size_t>(scratch.faceCount()) + extra);
    finalIds.reserve(static_cast<std::size_t>(scratch.faceCount()) + extra);
    for (int f = 0; f < scratch.faceCount(); ++f) {
        if (f == footprintIndex) continue;
        std::vector<std::vector<int>> all = scratch.faceLoops(f);
        if (all.empty()) continue;
        std::vector<int> outer = std::move(all.front());
        all.erase(all.begin());
        finalLoops.push_back(std::move(outer));
        finalHoles.push_back(std::move(all));
        finalIds.push_back(scratch.faces_[f].id);
    }
    int resultId = -1;
    for (int i = 0; i < count; ++i) {
        if (open[static_cast<std::size_t>(i)]) continue;
        const int j = (i + 1) % count;
        finalLoops.push_back({currentLoop[static_cast<std::size_t>(i)],
                              currentLoop[static_cast<std::size_t>(j)],
                              lowered[static_cast<std::size_t>(j)],
                              lowered[static_cast<std::size_t>(i)]});
        finalHoles.push_back({});
        const int id = scratch.nextFaceId_++;
        finalIds.push_back(id);
        if (resultId < 0) resultId = id;
    }
    if (!scratch.rebuildFromLoops(finalLoops, finalIds, &finalHoles,
                                  scratch.hasNonManifoldEdges()))
        return refuse(PushPullRefusal::RebuildFailed);
    std::string error;
    if (!scratch.validate(&error)) return refuse(PushPullRefusal::RebuildFailed);
    // A round hole's walls are a smooth surface, like an extruded circle's
    // walls: soften their upright seams while the rim stays hard.
    {
        std::vector<int> nearLoop;
        std::vector<int> exitLoop;
        bool resolved = true;
        for (int i = 0; i < count; ++i) {
            const int near = scratch.vertexIndexById(nearIds[static_cast<std::size_t>(i)]);
            const int exit = scratch.vertexIndexById(exitIds[static_cast<std::size_t>(i)]);
            if (near < 0 || exit < 0) {
                resolved = false;
                break;
            }
            nearLoop.push_back(near);
            exitLoop.push_back(exit);
        }
        if (resolved) scratch.softenExtrudedSeams({nearLoop}, {exitLoop});
    }
    promoteDeltaToFullFallback();
    *this = std::move(scratch);
    return resultId >= 0 ? faceIndexById(resultId) : -1;
}

bool Mesh::moveFaceAlongNormal(int face, double distance)
{
    if (face < 0 || face >= faceCount()) return false;
    return moveFaces({face}, faces_[face].normal * distance);
}

bool Mesh::moveFaces(const std::vector<int>& faces, const Vec3& delta)
{
    std::vector<int> moved;
    for (int face : faces) {
        if (face < 0 || face >= faceCount()) return false;
        for (const std::vector<int>& loop : faceLoops(face)) {
            for (int index : loop) {
                if (std::find(moved.begin(), moved.end(), index) == moved.end())
                    moved.push_back(index);
            }
        }
    }
    return moveVertices(moved, delta);
}

bool Mesh::moveVertices(const std::vector<int>& vertices, const Vec3& delta)
{
    if (vertices.empty() || glm::length(delta) <= kGeometryEpsilon) return false;

    std::vector<int> moved;
    moved.reserve(vertices.size());
    for (int index : vertices) {
        if (index < 0 || index >= vertexCount()) return false;
        if (std::find(moved.begin(), moved.end(), index) == moved.end()) moved.push_back(index);
    }
    if (moved.empty()) return false;

    std::vector<Vec3> targets;
    targets.reserve(moved.size());
    for (int index : moved) targets.push_back(vertices_[index].position + delta);
    return applyVertexTargets(moved, targets);
}

bool Mesh::rotateVertices(const std::vector<int>& vertices, const Vec3& pivot, const Vec3& axis,
                          double angle)
{
    const double axisLength = glm::length(axis);
    if (vertices.empty() || !std::isfinite(angle) ||
        std::abs(angle) <= kGeometryEpsilon || axisLength <= kGeometryEpsilon)
        return false;
    const Vec3 normal = axis / axisLength;

    std::vector<int> moved;
    std::vector<Vec3> targets;
    moved.reserve(vertices.size());
    targets.reserve(vertices.size());
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);

    for (int index : vertices) {
        if (index < 0 || index >= vertexCount()) return false;
        if (std::find(moved.begin(), moved.end(), index) != moved.end()) continue;

        // Rodrigues' rotation formula, so any axis works, not just Z.
        const Vec3 relative = vertices_[index].position - pivot;
        const Vec3 rotated = relative * cosine + glm::cross(normal, relative) * sine +
                             normal * (glm::dot(normal, relative) * (1.0 - cosine));
        moved.push_back(index);
        targets.push_back(pivot + rotated);
    }
    return applyVertexTargets(moved, targets);
}

bool Mesh::scaleVertices(const std::vector<int>& vertices, const Vec3& pivot, double factor)
{
    return scaleVertices(vertices, pivot, Vec3(factor));
}

bool Mesh::scaleVertices(const std::vector<int>& vertices, const Vec3& pivot,
                         const Vec3& factors)
{
    if (vertices.empty()) return false;
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(factors[axis]) ||
            std::abs(factors[axis]) <= kGeometryEpsilon)
            return false;
    }

    std::vector<int> moved;
    std::vector<Vec3> targets;
    std::vector<Vec3> previous;
    moved.reserve(vertices.size());
    targets.reserve(vertices.size());
    previous.reserve(vertices.size());

    for (int index : vertices) {
        if (index < 0 || index >= vertexCount()) return false;
        if (std::find(moved.begin(), moved.end(), index) != moved.end()) continue;
        moved.push_back(index);
        previous.push_back(vertices_[index].position);
        targets.push_back(pivot + (vertices_[index].position - pivot) * factors);
    }
    if (!applyVertexTargets(moved, targets)) return false;

    // A negative determinant mirrors the selection. The positions are right,
    // but every fully moved face now winds the wrong way, which would leave the
    // normals pointing into the solid. Rebuild those loops in reverse so the
    // mirrored geometry keeps its outside out. A partly moved face would have
    // been refused by the planarity guard above, so fully moved is enough.
    if (factors.x * factors.y * factors.z >= 0.0) return true;

    std::vector<char> movedFlag(static_cast<std::size_t>(vertexCount()), 0);
    for (int index : moved) movedFlag[static_cast<std::size_t>(index)] = 1;

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes(loops.size());
    std::vector<int> faceIds(loops.size());
    for (int face = 0; face < faceCount(); ++face) {
        faceIds[face] = faceId(face);
        holes[face] = faceLoops(face);
        if (!holes[face].empty()) holes[face].erase(holes[face].begin());

        const bool fullyMoved =
            std::all_of(loops[face].begin(), loops[face].end(), [&movedFlag](int index) {
                return movedFlag[static_cast<std::size_t>(index)] != 0;
            });
        if (!fullyMoved) continue;
        std::reverse(loops[face].begin(), loops[face].end());
        for (std::vector<int>& hole : holes[face]) std::reverse(hole.begin(), hole.end());
    }

    if (!rebuildFromLoops(loops, faceIds, &holes, hasNonManifoldEdges())) {
        for (std::size_t i = 0; i < moved.size(); ++i)
            vertices_[moved[i]].position = previous[i];
        for (int face = 0; face < faceCount(); ++face)
            faces_[face].normal = loopNormal(vertices_, faceLoop(face));
        rebuildSpatialHash();
        return false;
    }
    return true;
}

bool Mesh::applyVertexTargets(const std::vector<int>& vertices, const std::vector<Vec3>& targets)
{
    if (vertices.empty() || vertices.size() != targets.size()) return false;

    std::vector<int> moved;
    moved.reserve(vertices.size());
    for (int index : vertices) {
        if (index < 0 || index >= vertexCount()) return false;
        if (std::find(moved.begin(), moved.end(), index) != moved.end()) continue;
        moved.push_back(index);
    }
    if (moved.empty()) return false;

    std::vector<Vec3> before;
    before.reserve(vertices.size());
    bool anyMoved = false;
    for (std::size_t i = 0; i < vertices.size(); ++i) {
        before.push_back(vertices_[vertices[i]].position);
        if (glm::distance(before.back(), targets[i]) > kGeometryEpsilon) anyMoved = true;
    }
    // An operation that does not move anything is not an edit. Refusing it here
    // keeps an identity scale (or a zero-effect rotation) from recording an
    // undo step and bumping the revision, which would mark a saved document as
    // modified for nothing.
    if (!anyMoved) return false;

    std::vector<Vec3> normalsBefore(static_cast<std::size_t>(faceCount()));
    for (int f = 0; f < faceCount(); ++f) normalsBefore[f] = faces_[f].normal;

    // Faces that keep at least one vertex in place are dragged along by the
    // edit; if one of those ends up facing backwards (or collapses to nothing),
    // the move would turn the surface inside out.
    std::vector<char> movedFlag(static_cast<std::size_t>(vertexCount()), 0);
    for (int index : moved) {
        movedFlag[index] = 1;
        recordVertexBefore(index);
    }

    for (std::size_t i = 0; i < vertices.size(); ++i) vertices_[vertices[i]].position = targets[i];

    const auto recomputeNormals = [this] {
        for (int f = 0; f < faceCount(); ++f) {
            const Vec3 nextNormal = loopNormal(vertices_, faceLoop(f));
            if (nextNormal != faces_[f].normal) {
                recordFaceBefore(f);
                faces_[f].normal = nextNormal;
            }
        }
    };
    recomputeNormals();

    // Neighbours are dragged along by the shared vertices, and a face that is no
    // longer planar means this push would have to create new geometry instead.
    const auto rollback = [this, &vertices, &before, &recomputeNormals] {
        for (std::size_t i = 0; i < vertices.size(); ++i) vertices_[vertices[i]].position = before[i];
        recomputeNormals();
        rebuildSpatialHash();
    };

    for (int f = 0; f < faceCount(); ++f) {
        const std::vector<std::vector<int>> loops = faceLoops(f);
        if (loops.empty() || loops.front().size() < 3) {
            rollback();
            return false;
        }
        const Vec3 normal = faces_[f].normal;
        const Vec3 origin = vertices_[loops.front().front()].position;
        for (const std::vector<int>& other : loops) {
            for (int index : other) {
                if (std::abs(glm::dot(vertices_[index].position - origin, normal)) > kPlaneTolerance) {
                    rollback();
                    return false;
                }
            }
        }
    }

    // A partly moved face must not flip over. Pushing a box top past the bottom
    // used to turn the walls inside out while every face stayed planar, so the
    // planarity guard alone was not enough.
    for (int f = 0; f < faceCount(); ++f) {
        const std::vector<int> loop = faceLoop(f);
        const bool fullyMoved =
            std::all_of(loop.begin(), loop.end(), [&movedFlag](int index) {
                return movedFlag[static_cast<std::size_t>(index)] != 0;
            });
        if (fullyMoved) continue;

        const double beforeLength = glm::length(normalsBefore[f]);
        const double afterLength = glm::length(faces_[f].normal);
        if (beforeLength <= kGeometryEpsilon || afterLength <= kGeometryEpsilon) {
            rollback();
            return false;
        }
        if (glm::dot(normalsBefore[f] / beforeLength, faces_[f].normal / afterLength) <= 1e-6) {
            rollback();
            return false;
        }
    }

    rebuildSpatialHash();
    invalidateFaceBvh();
    return true;
}

void Mesh::rebuildSpatialHash()
{
    spatialHash_.clear();
    for (int index = 0; index < vertexCount(); ++index) indexVertex(index);
}

void Mesh::clear()
{
    promoteDeltaToFullFallback();
    vertices_.clear();
    halfEdges_.clear();
    faces_.clear();
    edgeSlots_.clear();
    spatialHash_.clear();
    faceColors_.clear();
    faceFinishes_.clear();
    smoothEdges_.clear();
    routerCuts_.clear();
    nextVertexId_ = 0;
    nextEdgeId_ = 0;
    nextFaceId_ = 0;
    invalidateFaceBvh();
}

int Mesh::faceId(int face) const
{
    return face >= 0 && face < faceCount() ? faces_[face].id : -1;
}

int Mesh::vertexId(int vertex) const
{
    return vertex >= 0 && vertex < vertexCount() ? vertices_[vertex].id : -1;
}

int Mesh::edgeId(int halfEdge) const
{
    return halfEdge >= 0 && halfEdge < halfEdgeCount() ? halfEdges_[halfEdge].edgeId : -1;
}

int Mesh::faceIndexById(int id) const
{
    if (id < 0) return -1;
    for (int face = 0; face < faceCount(); ++face) {
        if (faces_[face].id == id) return face;
    }
    return -1;
}

int Mesh::vertexIndexById(int id) const
{
    if (id < 0) return -1;
    for (int vertex = 0; vertex < vertexCount(); ++vertex) {
        if (vertices_[vertex].id == id) return vertex;
    }
    return -1;
}

int Mesh::halfEdgeByEdgeId(int id) const
{
    if (id < 0) return -1;
    int representative = -1;
    for (int h = 0; h < halfEdgeCount(); ++h) {
        if (halfEdges_[h].edgeId != id) continue;
        // Prefer the half-edge the pickers return (the larger of the twins).
        if (representative < 0 || h > representative) representative = h;
    }
    return representative;
}

// ---------------------------------------------------------------------------
// Validation
// ---------------------------------------------------------------------------

bool Mesh::hasNonManifoldEdges() const
{
    std::unordered_map<long long, int> pairCount;
    pairCount.reserve(static_cast<std::size_t>(halfEdges_.size()));
    const long long stride = static_cast<long long>(vertexCount()) + 1;
    for (const HalfEdge& edge : halfEdges_) {
        if (edge.next < 0 || edge.next >= halfEdgeCount()) continue;
        const int a = edge.origin;
        const int b = halfEdges_[static_cast<std::size_t>(edge.next)].origin;
        if (a < 0 || b < 0) continue;
        const long long key = static_cast<long long>(std::min(a, b)) * stride +
                              static_cast<long long>(std::max(a, b));
        if (++pairCount[key] > 2) return true;
    }
    return false;
}

bool Mesh::faceTouchesNonManifoldEdge(int face) const
{
    if (face < 0 || face >= faceCount()) return false;
    for (const std::vector<int>& loop : faceLoops(face)) {
        const int count = static_cast<int>(loop.size());
        for (int i = 0; i < count; ++i) {
            const int a = loop[static_cast<std::size_t>(i)];
            const int b = loop[static_cast<std::size_t>((i + 1) % count)];
            const auto it = edgeSlots_.find(std::minmax(a, b));
            if (it == edgeSlots_.end()) continue;
            for (int halfEdge : it->second) {
                if (halfEdge >= 0 && edgeFaceCount(halfEdge) > 2) return true;
            }
        }
    }
    return false;
}

int Mesh::edgeFaceCount(int halfEdge) const
{
    if (halfEdge < 0 || halfEdge >= halfEdgeCount()) return 0;
    const HalfEdge& edge = halfEdges_[halfEdge];
    if (edge.next < 0 || edge.next >= halfEdgeCount()) return 0;
    const int a = edge.origin;
    const int b = halfEdges_[edge.next].origin;
    int count = 0;
    for (const HalfEdge& other : halfEdges_) {
        if (other.next < 0 || other.next >= halfEdgeCount()) continue;
        const int oa = other.origin;
        const int ob = halfEdges_[other.next].origin;
        if ((oa == a && ob == b) || (oa == b && ob == a)) ++count;
    }
    return count;
}

bool Mesh::isNonManifoldEdge(int halfEdge) const
{
    return edgeFaceCount(halfEdge) > 2;
}

bool Mesh::repairDetachedCaps()
{
    const int count = faceCount();
    if (count < 2) return false;

    std::vector<std::vector<int>> loops = allLoops();
    std::vector<std::vector<std::vector<int>>> holes(static_cast<std::size_t>(count));
    for (int face = 0; face < count; ++face) {
        std::vector<std::vector<int>> all = faceLoops(face);
        if (!all.empty()) all.erase(all.begin());
        holes[static_cast<std::size_t>(face)] = std::move(all);
    }

    std::vector<bool> freeFace(static_cast<std::size_t>(count), false);
    struct OpenEdge {
        int halfEdge = -1;
        int face = -1;
        int from = -1;
        int to = -1;
    };
    std::vector<OpenEdge> openEdges;
    for (int face = 0; face < count; ++face) {
        const int start = faces_[static_cast<std::size_t>(face)].halfEdge;
        if (start < 0) continue;
        bool allOpen = true;
        int edge = start;
        do {
            if (edge < 0 || halfEdges_[static_cast<std::size_t>(edge)].twin >= 0) {
                allOpen = false;
                break;
            }
            edge = halfEdges_[static_cast<std::size_t>(edge)].next;
        } while (edge != start);
        freeFace[static_cast<std::size_t>(face)] = allOpen && !loops[static_cast<std::size_t>(face)].empty();
    }

    for (int halfEdge = 0; halfEdge < halfEdgeCount(); ++halfEdge) {
        const HalfEdge& edge = halfEdges_[static_cast<std::size_t>(halfEdge)];
        if (edge.twin >= 0 || edge.face < 0 || edge.next < 0) continue;
        if (freeFace[static_cast<std::size_t>(edge.face)]) continue;
        const int to = halfEdges_[static_cast<std::size_t>(edge.next)].origin;
        openEdges.push_back({halfEdge, edge.face, edge.origin, to});
    }
    if (openEdges.empty()) return false;

    const double tolerance = kWeldTolerance;
    const auto samePoint = [&](int a, int b) {
        return glm::distance(vertices_[static_cast<std::size_t>(a)].position,
                             vertices_[static_cast<std::size_t>(b)].position) <= tolerance;
    };

    std::vector<bool> usedOpen(openEdges.size(), false);
    std::vector<int> faceIds;
    faceIds.reserve(static_cast<std::size_t>(count));
    for (const Face& entry : faces_) faceIds.push_back(entry.id);
    bool changed = false;

    for (int face = 0; face < count; ++face) {
        if (!freeFace[static_cast<std::size_t>(face)] || !holes[static_cast<std::size_t>(face)].empty())
            continue;
        const std::vector<int>& loop = loops[static_cast<std::size_t>(face)];
        const int cornerCount = static_cast<int>(loop.size());
        if (cornerCount < 3) continue;

        std::vector<int> matched(static_cast<std::size_t>(cornerCount), -1);
        bool found = true;
        for (int i = 0; i < cornerCount && found; ++i) {
            const int next = (i + 1) % cornerCount;
            const int a = loop[static_cast<std::size_t>(i)];
            const int b = loop[static_cast<std::size_t>(next)];
            int matches = 0;
            for (std::size_t e = 0; e < openEdges.size(); ++e) {
                if (usedOpen[e]) continue;
                const OpenEdge& candidate = openEdges[e];
                if (candidate.face == face) continue;
                if ((samePoint(candidate.from, a) && samePoint(candidate.to, b)) ||
                    (samePoint(candidate.from, b) && samePoint(candidate.to, a))) {
                    matched[static_cast<std::size_t>(i)] = static_cast<int>(e);
                    ++matches;
                }
            }
            if (matches != 1) found = false;
        }
        if (!found) continue;

        bool reverseNeeded = false;
        bool first = true;
        for (int i = 0; i < cornerCount && found; ++i) {
            const int next = (i + 1) % cornerCount;
            const OpenEdge& target = openEdges[static_cast<std::size_t>(matched[static_cast<std::size_t>(i)])];
            const int a = loop[static_cast<std::size_t>(i)];
            const int b = loop[static_cast<std::size_t>(next)];
            const bool sameDirection = samePoint(target.from, a) && samePoint(target.to, b);
            const bool oppositeDirection = samePoint(target.from, b) && samePoint(target.to, a);
            if (!sameDirection && !oppositeDirection) {
                found = false;
                break;
            }
            if (first) {
                reverseNeeded = sameDirection;
                first = false;
            } else if (reverseNeeded != sameDirection) {
                found = false;
            }
        }
        if (!found) continue;

        std::vector<int> mapped(static_cast<std::size_t>(cornerCount), -1);
        for (int i = 0; i < cornerCount && found; ++i) {
            const int next = (i + 1) % cornerCount;
            const OpenEdge& target = openEdges[static_cast<std::size_t>(matched[static_cast<std::size_t>(i)])];
            const int a = loop[static_cast<std::size_t>(i)];
            const int b = loop[static_cast<std::size_t>(next)];
            if (samePoint(target.from, a) && samePoint(target.to, b)) {
                mapped[static_cast<std::size_t>(i)] = target.from;
                mapped[static_cast<std::size_t>(next)] = target.to;
            } else if (samePoint(target.from, b) && samePoint(target.to, a)) {
                mapped[static_cast<std::size_t>(i)] = target.to;
                mapped[static_cast<std::size_t>(next)] = target.from;
            } else {
                found = false;
            }
        }
        if (!found) continue;
        for (int index : mapped)
            if (index < 0) found = false;
        if (!found) continue;
        if (reverseNeeded) std::reverse(mapped.begin(), mapped.end());

        loops[static_cast<std::size_t>(face)] = mapped;
        for (int edgeIndex : matched) usedOpen[static_cast<std::size_t>(edgeIndex)] = true;
        changed = true;
    }

    if (!changed) return false;
    return rebuildFromLoops(loops, faceIds, &holes);
}

bool Mesh::validate(std::string* error) const
{
    const auto report = [error](const std::string& message) {
        if (error) *error = message;
        return false;
    };

    for (int h = 0; h < halfEdgeCount(); ++h) {
        const HalfEdge& edge = halfEdges_[h];
        if (edge.origin < 0 || edge.origin >= vertexCount())
            return report("half-edge " + std::to_string(h) + " has a bad origin");
        if (edge.face < 0 || edge.face >= faceCount())
            return report("half-edge " + std::to_string(h) + " has a bad face");
        if (edge.next < 0 || edge.next >= halfEdgeCount())
            return report("half-edge " + std::to_string(h) + " has a bad next");
        if (edge.prev < 0 || edge.prev >= halfEdgeCount())
            return report("half-edge " + std::to_string(h) + " has a bad prev");
        if (halfEdges_[edge.next].prev != h)
            return report("half-edge " + std::to_string(h) + " next/prev disagree");
        if (halfEdges_[edge.prev].next != h)
            return report("half-edge " + std::to_string(h) + " prev/next disagree");
        if (edge.twin >= 0) {
            if (edge.twin >= halfEdgeCount())
                return report("half-edge " + std::to_string(h) + " has a bad twin");
            const HalfEdge& twin = halfEdges_[edge.twin];
            if (twin.twin != h) return report("half-edge " + std::to_string(h) + " twin is not mutual");
            if (twin.origin == edge.origin) return report("half-edge " + std::to_string(h) + " twins share an origin");
        }
    }

    // Every vertex points back at the half-edge that leaves it, and every edge
    // slot names the two half-edges that run along its pair of vertices.
    for (int v = 0; v < vertexCount(); ++v) {
        const int halfEdge = vertices_[v].halfEdge;
        if (halfEdge >= halfEdgeCount())
            return report("vertex " + std::to_string(v) + " has a bad half-edge");
        if (halfEdge >= 0 && halfEdges_[halfEdge].origin != v)
            return report("vertex " + std::to_string(v) + " points at a foreign half-edge");
    }
    for (const auto& [pair, slot] : edgeSlots_) {
        for (int halfEdge : slot) {
            if (halfEdge >= halfEdgeCount())
                return report("an edge slot refers to a missing half-edge");
        }
        if (slot[0] >= 0 && halfEdges_[slot[0]].origin != pair.first)
            return report("an edge slot disagrees with its vertices");
        if (slot[1] >= 0 && halfEdges_[slot[1]].origin != pair.second)
            return report("an edge slot disagrees with its vertices");
    }

    for (int f = 0; f < faceCount(); ++f) {
        const int start = faces_[f].halfEdge;
        if (start < 0 || start >= halfEdgeCount())
            return report("face " + std::to_string(f) + " has a bad half-edge");

        int halfEdge = start;
        int edges = 0;
        do {
            if (halfEdges_[halfEdge].face != f)
                return report("face " + std::to_string(f) + " has a foreign half-edge");
            halfEdge = halfEdges_[halfEdge].next;
            if (++edges > halfEdgeCount())
                return report("face " + std::to_string(f) + " loop does not close");
        } while (halfEdge != start);

        if (edges < 3) return report("face " + std::to_string(f) + " has fewer than 3 edges");

        // Every face must be flat: a loop that bends off the face plane renders
        // and pushes wrong. The fillet refuses a corner where its end cap would
        // bend, so all faces the kernel builds stay within kPlaneTolerance.
        const Vec3 faceOrigin = vertices_[halfEdges_[start].origin].position;
        int walk = start;
        do {
            const int corner = halfEdges_[walk].origin;
            if (corner < 0 || corner >= vertexCount())
                return report("face " + std::to_string(f) + " has a bad corner");
            if (std::abs(glm::dot(vertices_[corner].position - faceOrigin, faces_[f].normal)) >
                kPlaneTolerance)
                return report("face " + std::to_string(f) + " has a corner off its plane");
            walk = halfEdges_[walk].next;
        } while (walk != start);

        for (int holeStart : faces_[f].holes) {
            if (holeStart < 0 || holeStart >= halfEdgeCount())
                return report("face " + std::to_string(f) + " has a bad hole");
            int holeEdge = holeStart;
            int holeEdges = 0;
            do {
                if (halfEdges_[holeEdge].face != f)
                    return report("face " + std::to_string(f) + " has a foreign hole edge");
                holeEdge = halfEdges_[holeEdge].next;
                if (++holeEdges > halfEdgeCount())
                    return report("face " + std::to_string(f) + " hole does not close");
            } while (holeEdge != holeStart);
            if (holeEdges < 3)
                return report("face " + std::to_string(f) + " has a hole with fewer than 3 edges");
        }
    }

    return true;
}

void Mesh::ensureFaceBoxes() const
{
    if (!faceBoxesDirty_) return;
    faceBoxesDirty_ = false;
    faceBoxes_.assign(faces_.size(), FaceBox{});
    for (int f = 0; f < faceCount(); ++f) {
        FaceBox& box = faceBoxes_[static_cast<std::size_t>(f)];
        const int start = faces_[f].halfEdge;
        if (start < 0 || start >= halfEdgeCount()) continue;
        Vec3 boxMin(std::numeric_limits<double>::max());
        Vec3 boxMax(-std::numeric_limits<double>::max());
        bool anyVertex = false;
        int he = start;
        int guard = 0;
        do {
            const int v = halfEdges_[he].origin;
            if (v >= 0 && v < vertexCount()) {
                const Vec3& p = vertices_[v].position;
                boxMin = glm::min(boxMin, p);
                boxMax = glm::max(boxMax, p);
                anyVertex = true;
            }
            he = halfEdges_[he].next;
            if (++guard > halfEdgeCount()) break;
        } while (he >= 0 && he != start);
        if (!anyVertex) continue;
        // Pad slightly so axis-aligned planar faces have non-zero box thickness,
        // matching the boxes the face BVH stores.
        constexpr double kPad = 1e-9;
        box.min = boxMin - Vec3(kPad);
        box.max = boxMax + Vec3(kPad);
        box.valid = true;
    }
}

void Mesh::ensureFaceBvh() const
{
    if (!faceBvh_.dirty) return;

    faceBvh_.nodes.clear();
    faceBvh_.faceIndices.clear();
    faceBvh_.dirty = false;

    if (faces_.empty()) return;

    struct FaceEntry {
        Vec3 min{0.0};
        Vec3 max{0.0};
        Vec3 centroid{0.0};
        int face = -1;
    };

    std::vector<FaceEntry> entries;
    entries.reserve(faces_.size());

    for (int f = 0; f < faceCount(); ++f) {
        const int start = faces_[f].halfEdge;
        if (start < 0) continue;

        Vec3 boxMin(std::numeric_limits<double>::max());
        Vec3 boxMax(-std::numeric_limits<double>::max());
        bool anyVertex = false;

        int he = start;
        int guard = 0;
        do {
            const int v = halfEdges_[he].origin;
            if (v >= 0 && v < vertexCount()) {
                const Vec3& p = vertices_[v].position;
                boxMin = glm::min(boxMin, p);
                boxMax = glm::max(boxMax, p);
                anyVertex = true;
            }
            he = halfEdges_[he].next;
            if (++guard > halfEdgeCount()) break;
        } while (he >= 0 && he != start);

        if (!anyVertex) continue;
        // Pad slightly so axis-aligned planar faces have non-zero box thickness.
        constexpr double kPad = kGeometryEpsilon;
        boxMin -= Vec3(kPad);
        boxMax += Vec3(kPad);
        entries.push_back(FaceEntry{boxMin, boxMax, (boxMin + boxMax) * 0.5, f});
    }

    if (entries.empty()) return;

    faceBvh_.nodes.reserve(entries.size());
    faceBvh_.faceIndices.reserve(entries.size());

    const auto build = [&](auto& self, int begin, int end) -> int {
        const int nodeIndex = static_cast<int>(faceBvh_.nodes.size());
        faceBvh_.nodes.emplace_back();

        Vec3 boxMin = entries[begin].min;
        Vec3 boxMax = entries[begin].max;
        Vec3 centMin = entries[begin].centroid;
        Vec3 centMax = entries[begin].centroid;
        for (int i = begin + 1; i < end; ++i) {
            boxMin = glm::min(boxMin, entries[i].min);
            boxMax = glm::max(boxMax, entries[i].max);
            centMin = glm::min(centMin, entries[i].centroid);
            centMax = glm::max(centMax, entries[i].centroid);
        }

        const int count = end - begin;
        if (count <= 4) {
            FaceBvhNode& node = faceBvh_.nodes[nodeIndex];
            node.min = boxMin;
            node.max = boxMax;
            node.left = static_cast<int>(faceBvh_.faceIndices.size());
            node.count = count;
            for (int i = begin; i < end; ++i) faceBvh_.faceIndices.push_back(entries[i].face);
            return nodeIndex;
        }

        const Vec3 span = centMax - centMin;
        int axis = 0;
        if (span.y > span.x) axis = 1;
        if (span.z > span[axis]) axis = 2;

        const int mid = begin + count / 2;
        std::nth_element(entries.begin() + begin, entries.begin() + mid, entries.begin() + end,
                         [axis](const FaceEntry& a, const FaceEntry& b) {
                             return a.centroid[axis] < b.centroid[axis];
                         });

        const int leftChild = self(self, begin, mid);
        const int rightChild = self(self, mid, end);
        FaceBvhNode& node = faceBvh_.nodes[nodeIndex];
        node.min = boxMin;
        node.max = boxMax;
        node.left = leftChild;
        node.right = rightChild;
        node.count = 0;
        return nodeIndex;
    };

    build(build, 0, static_cast<int>(entries.size()));
}

bool Mesh::Delta::empty() const
{
    if (fullFallback) return false;
    return tailVertices.empty() && modifiedVertices.empty() && tailHalfEdges.empty() &&
           modifiedHalfEdges.empty() && tailFaces.empty() && modifiedFaces.empty() &&
           modifiedColors.empty() && modifiedFinishes.empty() && modifiedSmoothEdges.empty();
}

std::size_t Mesh::Delta::memoryFootprint() const
{
    std::size_t bytes = sizeof(Delta);
    bytes += altVertices.capacity() * sizeof(Vertex);
    bytes += altHalfEdges.capacity() * sizeof(HalfEdge);
    bytes += altFaces.capacity() * sizeof(Face);
    bytes += modifiedVertices.capacity() * sizeof(std::pair<int, Vertex>);
    bytes += tailVertices.capacity() * sizeof(Vertex);
    bytes += modifiedHalfEdges.capacity() * sizeof(std::pair<int, HalfEdge>);
    bytes += tailHalfEdges.capacity() * sizeof(HalfEdge);
    bytes += modifiedFaces.capacity() * sizeof(std::pair<int, Face>);
    bytes += tailFaces.capacity() * sizeof(Face);
    bytes += modifiedColors.capacity() * sizeof(MapChange<Vec3>);
    bytes += modifiedFinishes.capacity() * sizeof(MapChange<FaceFinish>);
    bytes += modifiedSmoothEdges.capacity() * sizeof(MapChange<bool>);
    return bytes;
}

void Mesh::beginDelta(Delta& target)
{
    target = Delta{};
    target.altVertexCount = vertices_.size();
    target.altHalfEdgeCount = halfEdges_.size();
    target.altFaceCount = faces_.size();
    target.altNextVertexId = nextVertexId_;
    target.altNextEdgeId = nextEdgeId_;
    target.altNextFaceId = nextFaceId_;

    deltaJournal_.clear();
    deltaJournal_.target = &target;
}

void Mesh::endDelta()
{
    deltaJournal_.clear();
}

void Mesh::recordVertexBefore(int index)
{
    Delta* delta = deltaJournal_.target;
    if (!delta || delta->fullFallback) return;
    if (index < 0 || static_cast<std::size_t>(index) >= delta->altVertexCount) return;
    if (std::find(deltaJournal_.seenVertices.begin(), deltaJournal_.seenVertices.end(), index) !=
        deltaJournal_.seenVertices.end())
        return;
    deltaJournal_.seenVertices.push_back(index);
    delta->modifiedVertices.emplace_back(index, vertices_[index]);
}

void Mesh::recordHalfEdgeBefore(int index)
{
    Delta* delta = deltaJournal_.target;
    if (!delta || delta->fullFallback) return;
    if (index < 0 || static_cast<std::size_t>(index) >= delta->altHalfEdgeCount) return;
    if (std::find(deltaJournal_.seenHalfEdges.begin(), deltaJournal_.seenHalfEdges.end(), index) !=
        deltaJournal_.seenHalfEdges.end())
        return;
    deltaJournal_.seenHalfEdges.push_back(index);
    delta->modifiedHalfEdges.emplace_back(index, halfEdges_[index]);
}

void Mesh::recordFaceBefore(int index)
{
    Delta* delta = deltaJournal_.target;
    if (!delta || delta->fullFallback) return;
    if (index < 0 || static_cast<std::size_t>(index) >= delta->altFaceCount) return;
    if (std::find(deltaJournal_.seenFaces.begin(), deltaJournal_.seenFaces.end(), index) !=
        deltaJournal_.seenFaces.end())
        return;
    deltaJournal_.seenFaces.push_back(index);
    delta->modifiedFaces.emplace_back(index, faces_[index]);
}

void Mesh::recordColorBefore(int faceId)
{
    Delta* delta = deltaJournal_.target;
    if (!delta || delta->fullFallback || faceId < 0) return;
    if (std::find(deltaJournal_.seenColors.begin(), deltaJournal_.seenColors.end(), faceId) !=
        deltaJournal_.seenColors.end())
        return;
    deltaJournal_.seenColors.push_back(faceId);
    const auto it = faceColors_.find(faceId);
    delta->modifiedColors.push_back(
        {faceId, it != faceColors_.end(), it != faceColors_.end() ? it->second : Vec3(0.0)});
}

void Mesh::recordFinishBefore(int faceId)
{
    Delta* delta = deltaJournal_.target;
    if (!delta || delta->fullFallback || faceId < 0) return;
    if (std::find(deltaJournal_.seenFinishes.begin(), deltaJournal_.seenFinishes.end(), faceId) !=
        deltaJournal_.seenFinishes.end())
        return;
    deltaJournal_.seenFinishes.push_back(faceId);
    const auto it = faceFinishes_.find(faceId);
    delta->modifiedFinishes.push_back(
        {faceId, it != faceFinishes_.end(),
         it != faceFinishes_.end() ? it->second : FaceFinish::Plain});
}

void Mesh::recordSmoothBefore(int edgeId)
{
    Delta* delta = deltaJournal_.target;
    if (!delta || delta->fullFallback || edgeId < 0) return;
    if (std::find(deltaJournal_.seenSmoothEdges.begin(), deltaJournal_.seenSmoothEdges.end(),
                  edgeId) != deltaJournal_.seenSmoothEdges.end())
        return;
    deltaJournal_.seenSmoothEdges.push_back(edgeId);
    const auto it = smoothEdges_.find(edgeId);
    delta->modifiedSmoothEdges.push_back(
        {edgeId, it != smoothEdges_.end(), it != smoothEdges_.end() ? it->second : false});
}

void Mesh::promoteDeltaToFullFallback()
{
    Delta* delta = deltaJournal_.target;
    if (!delta || delta->fullFallback) return;

    delta->fullFallback = true;
    delta->altVertices = vertices_;
    delta->altVertices.resize(delta->altVertexCount);
    for (const auto& [index, oldVertex] : delta->modifiedVertices)
        delta->altVertices[index] = oldVertex;

    delta->altHalfEdges = halfEdges_;
    delta->altHalfEdges.resize(delta->altHalfEdgeCount);
    for (const auto& [index, oldEdge] : delta->modifiedHalfEdges)
        delta->altHalfEdges[index] = oldEdge;

    delta->altFaces = faces_;
    delta->altFaces.resize(delta->altFaceCount);
    for (const auto& [index, oldFace] : delta->modifiedFaces)
        delta->altFaces[index] = oldFace;

    delta->altColors = faceColors_;
    for (const auto& change : delta->modifiedColors) {
        if (change.hadValue)
            delta->altColors[change.id] = change.value;
        else
            delta->altColors.erase(change.id);
    }

    delta->altFinishes = faceFinishes_;
    for (const auto& change : delta->modifiedFinishes) {
        if (change.hadValue)
            delta->altFinishes[change.id] = change.value;
        else
            delta->altFinishes.erase(change.id);
    }

    delta->altSmoothEdges = smoothEdges_;
    for (const auto& change : delta->modifiedSmoothEdges) {
        if (change.hadValue)
            delta->altSmoothEdges[change.id] = change.value;
        else
            delta->altSmoothEdges.erase(change.id);
    }

    delta->modifiedVertices.clear();
    delta->tailVertices.clear();
    delta->modifiedHalfEdges.clear();
    delta->tailHalfEdges.clear();
    delta->modifiedFaces.clear();
    delta->tailFaces.clear();
    delta->modifiedColors.clear();
    delta->modifiedFinishes.clear();
    delta->modifiedSmoothEdges.clear();
}

void Mesh::toggleDelta(Delta& delta)
{
    std::swap(nextVertexId_, delta.altNextVertexId);
    std::swap(nextEdgeId_, delta.altNextEdgeId);
    std::swap(nextFaceId_, delta.altNextFaceId);

    if (delta.fullFallback) {
        std::swap(vertices_, delta.altVertices);
        std::swap(halfEdges_, delta.altHalfEdges);
        std::swap(faces_, delta.altFaces);
        std::swap(faceColors_, delta.altColors);
        std::swap(faceFinishes_, delta.altFinishes);
        std::swap(smoothEdges_, delta.altSmoothEdges);
        rebuildDerivedIndices();
        return;
    }

    bool positionsChanged = false;
    for (auto& [index, alt] : delta.modifiedVertices) {
        if (vertices_[index].position != alt.position) positionsChanged = true;
        std::swap(vertices_[index], alt);
    }

    if (delta.tailVertices.empty() && vertices_.size() > delta.altVertexCount) {
        for (int index = static_cast<int>(delta.altVertexCount); index < vertexCount(); ++index) {
            const auto it = spatialHash_.find(cellOf(vertices_[index].position));
            if (it != spatialHash_.end()) {
                auto& bucket = it->second;
                bucket.erase(std::remove(bucket.begin(), bucket.end(), index), bucket.end());
                if (bucket.empty()) spatialHash_.erase(it);
            }
        }
        delta.tailVertices.assign(std::make_move_iterator(vertices_.begin() + delta.altVertexCount),
                                  std::make_move_iterator(vertices_.end()));
        vertices_.resize(delta.altVertexCount);
    } else if (!delta.tailVertices.empty()) {
        const int firstNew = vertexCount();
        vertices_.insert(vertices_.end(), std::make_move_iterator(delta.tailVertices.begin()),
                         std::make_move_iterator(delta.tailVertices.end()));
        delta.tailVertices.clear();
        for (int index = firstNew; index < vertexCount(); ++index) indexVertex(index);
    }
    if (positionsChanged) rebuildSpatialHash();

    if (delta.tailHalfEdges.empty() && halfEdges_.size() > delta.altHalfEdgeCount) {
        for (int he = static_cast<int>(delta.altHalfEdgeCount); he < halfEdgeCount(); ++he) {
            const HalfEdge& edge = halfEdges_[he];
            if (edge.origin < 0 || edge.next < 0) continue;
            const int nextOrigin = halfEdges_[edge.next].origin;
            if (nextOrigin < 0) continue;
            const auto key = std::minmax(edge.origin, nextOrigin);
            const auto it = edgeSlots_.find(key);
            if (it != edgeSlots_.end()) {
                // A third face on a non-manifold edge never owned a slot; its
                // removal must leave the original pair's slot alone.
                const int direction = edge.origin < nextOrigin ? 0 : 1;
                if (it->second[direction] == he) {
                    it->second[direction] = -1;
                    if (it->second[0] == -1 && it->second[1] == -1) edgeSlots_.erase(it);
                }
            }
        }
        delta.tailHalfEdges.assign(
            std::make_move_iterator(halfEdges_.begin() + delta.altHalfEdgeCount),
            std::make_move_iterator(halfEdges_.end()));
        halfEdges_.resize(delta.altHalfEdgeCount);
    } else if (!delta.tailHalfEdges.empty()) {
        const int firstNew = halfEdgeCount();
        halfEdges_.insert(halfEdges_.end(), std::make_move_iterator(delta.tailHalfEdges.begin()),
                          std::make_move_iterator(delta.tailHalfEdges.end()));
        delta.tailHalfEdges.clear();
        for (int he = firstNew; he < halfEdgeCount(); ++he) {
            const HalfEdge& edge = halfEdges_[he];
            if (edge.origin < 0 || edge.next < 0) continue;
            const int nextOrigin = halfEdges_[edge.next].origin;
            if (nextOrigin < 0) continue;
            const int direction = edge.origin < nextOrigin ? 0 : 1;
            std::array<int, 2>& slot = slotFor(edge.origin, nextOrigin);
            if (slot[direction] == -1) slot[direction] = he;
        }
    }
    for (auto& [index, alt] : delta.modifiedHalfEdges) std::swap(halfEdges_[index], alt);

    if (delta.tailFaces.empty() && faces_.size() > delta.altFaceCount) {
        delta.tailFaces.assign(std::make_move_iterator(faces_.begin() + delta.altFaceCount),
                               std::make_move_iterator(faces_.end()));
        faces_.resize(delta.altFaceCount);
    } else if (!delta.tailFaces.empty()) {
        faces_.insert(faces_.end(), std::make_move_iterator(delta.tailFaces.begin()),
                      std::make_move_iterator(delta.tailFaces.end()));
        delta.tailFaces.clear();
    }
    for (auto& [index, alt] : delta.modifiedFaces) std::swap(faces_[index], alt);

    const auto toggleMap = [](auto& map, auto& changes) {
        for (auto& change : changes) {
            const auto it = map.find(change.id);
            const bool curHas = (it != map.end());
            auto curVal = curHas ? it->second : decltype(change.value){};
            if (change.hadValue)
                map[change.id] = change.value;
            else
                map.erase(change.id);
            change.hadValue = curHas;
            change.value = curVal;
        }
    };
    toggleMap(faceColors_, delta.modifiedColors);
    toggleMap(faceFinishes_, delta.modifiedFinishes);
    toggleMap(smoothEdges_, delta.modifiedSmoothEdges);

    invalidateFaceBvh();
}

}  // namespace wb
