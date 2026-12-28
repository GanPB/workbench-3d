#include "triangulate.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <unordered_map>

#include "profile/Profile.h"

namespace wb {
namespace {

struct Point2 {
    double x = 0.0;
    double y = 0.0;
};

constexpr double kAreaEpsilon = 1e-14;

double area2(const Point2& a, const Point2& b, const Point2& c)
{
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

double signedArea(const std::vector<Point2>& polygon)
{
    double twiceArea = 0.0;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Point2& current = polygon[i];
        const Point2& next = polygon[(i + 1) % polygon.size()];
        twiceArea += current.x * next.y - next.x * current.y;
    }
    return twiceArea * 0.5;
}

bool samePoint(const Point2& a, const Point2& b)
{
    return std::abs(a.x - b.x) <= 1e-12 && std::abs(a.y - b.y) <= 1e-12;
}

bool pointInTriangle(const Point2& point, const Point2& a, const Point2& b, const Point2& c)
{
    const double d1 = area2(a, b, point);
    const double d2 = area2(b, c, point);
    const double d3 = area2(c, a, point);
    const bool negative = d1 < -kAreaEpsilon || d2 < -kAreaEpsilon || d3 < -kAreaEpsilon;
    const bool positive = d1 > kAreaEpsilon || d2 > kAreaEpsilon || d3 > kAreaEpsilon;
    return !(negative && positive);
}

bool pointOnSegment(const Point2& a, const Point2& b, const Point2& point)
{
    if (std::abs(area2(a, b, point)) > kAreaEpsilon) return false;
    return point.x >= std::min(a.x, b.x) - 1e-12 && point.x <= std::max(a.x, b.x) + 1e-12 &&
           point.y >= std::min(a.y, b.y) - 1e-12 && point.y <= std::max(a.y, b.y) + 1e-12;
}

bool segmentsTouch(const Point2& a, const Point2& b, const Point2& c, const Point2& d)
{
    const double o1 = area2(a, b, c);
    const double o2 = area2(a, b, d);
    const double o3 = area2(c, d, a);
    const double o4 = area2(c, d, b);
    if (((o1 > kAreaEpsilon && o2 < -kAreaEpsilon) ||
         (o1 < -kAreaEpsilon && o2 > kAreaEpsilon)) &&
        ((o3 > kAreaEpsilon && o4 < -kAreaEpsilon) ||
         (o3 < -kAreaEpsilon && o4 > kAreaEpsilon)))
        return true;
    return pointOnSegment(a, b, c) || pointOnSegment(a, b, d) || pointOnSegment(c, d, a) ||
           pointOnSegment(c, d, b);
}

bool pointInPolygon(const std::vector<Point2>& polygon, const Point2& point)
{
    bool inside = false;
    const std::size_t count = polygon.size();
    for (std::size_t i = 0, j = count - 1; i < count; j = i++) {
        const Point2& a = polygon[i];
        const Point2& b = polygon[j];
        if ((a.y > point.y) != (b.y > point.y)) {
            const double x = a.x + (point.y - a.y) / (b.y - a.y) * (b.x - a.x);
            if (point.x < x) inside = !inside;
        }
    }
    return inside;
}

/// Merge each hole into the outer loop with a bridge (a slit traversed in both
/// directions), producing the single simple polygon ear clipping expects. The
/// bridge endpoints are duplicated; ear clipping discards the resulting
/// zero-area corners.
std::vector<Point2> bridgeHoles(const std::vector<Point2>& outer,
                                const std::vector<std::vector<Point2>>& holes)
{
    std::vector<Point2> path = outer;
    if (signedArea(path) < 0.0) std::reverse(path.begin(), path.end());

    for (std::size_t holeIndex = 0; holeIndex < holes.size(); ++holeIndex) {
        std::vector<Point2> hole = holes[holeIndex];
        if (signedArea(hole) > 0.0) std::reverse(hole.begin(), hole.end());
        if (hole.size() < 3) return {};

        int bestPath = -1;
        int bestHole = -1;
        double bestLength = std::numeric_limits<double>::max();

        for (std::size_t i = 0; i < path.size(); ++i) {
            for (std::size_t j = 0; j < hole.size(); ++j) {
                const Point2& a = path[i];
                const Point2& b = hole[j];
                const Point2 midpoint{(a.x + b.x) * 0.5, (a.y + b.y) * 0.5};
                if (!pointInPolygon(path, midpoint)) continue;

                bool blocked = false;
                for (const std::vector<Point2>& loop : holes) {
                    if (pointInPolygon(loop, midpoint)) {
                        blocked = true;
                        break;
                    }
                }
                if (blocked) continue;

                // The bridge may touch only the two loops at its endpoints.
                for (std::size_t k = 0; k < path.size() && !blocked; ++k) {
                    if (k == i || (k + 1) % path.size() == i) continue;
                    if (segmentsTouch(a, b, path[k], path[(k + 1) % path.size()])) blocked = true;
                }
                for (std::size_t li = 0; li < holes.size() && !blocked; ++li) {
                    const std::vector<Point2>& loop = holes[li];
                    for (std::size_t k = 0; k < loop.size() && !blocked; ++k) {
                        if (li == holeIndex && (k == j || (k + 1) % loop.size() == j)) continue;
                        if (segmentsTouch(a, b, loop[k], loop[(k + 1) % loop.size()]))
                            blocked = true;
                    }
                }
                if (blocked) continue;

                const double length = (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y);
                if (length < bestLength) {
                    bestLength = length;
                    bestPath = static_cast<int>(i);
                    bestHole = static_cast<int>(j);
                }
            }
        }
        if (bestPath < 0) return {};

        std::vector<Point2> merged;
        merged.reserve(path.size() + hole.size() + 2);
        for (int i = 0; i <= bestPath; ++i) merged.push_back(path[static_cast<std::size_t>(i)]);
        for (std::size_t k = 0; k <= hole.size(); ++k)
            merged.push_back(hole[(static_cast<std::size_t>(bestHole) + k) % hole.size()]);
        merged.push_back(path[static_cast<std::size_t>(bestPath)]);
        for (std::size_t i = static_cast<std::size_t>(bestPath) + 1; i < path.size(); ++i)
            merged.push_back(path[i]);
        path = std::move(merged);
    }
    return path;
}

/// Ear clipping for a simple polygon, returning index triples into `polygon`.
/// The polygon is expected in counter-clockwise order; the caller guarantees
/// that by flipping when the signed area is negative.
std::vector<std::array<int, 3>> earClip(const std::vector<Point2>& polygon)
{
    std::vector<std::array<int, 3>> triangles;
    const int count = static_cast<int>(polygon.size());
    if (count < 3) return triangles;

    std::vector<int> remaining(static_cast<std::size_t>(count));
    std::iota(remaining.begin(), remaining.end(), 0);
    if (signedArea(polygon) < 0.0) std::reverse(remaining.begin(), remaining.end());

    // Each successful clip removes one vertex, so this cannot loop more than
    // `count` times. The guard is belt and braces.
    for (int guard = 0; remaining.size() > 3 && guard <= count + 1; ++guard) {
        bool clipped = false;
        const int size = static_cast<int>(remaining.size());

        for (int i = 0; i < size; ++i) {
            const int prev = remaining[(i + size - 1) % size];
            const int current = remaining[i];
            const int next = remaining[(i + 1) % size];

            const Point2& a = polygon[prev];
            const Point2& b = polygon[current];
            const Point2& c = polygon[next];

            // Only convex corners can be ears; collinear ones produce no area.
            if (area2(a, b, c) <= kAreaEpsilon) continue;

            bool encloses = false;
            for (int other : remaining) {
                if (other == prev || other == current || other == next) continue;
                // A bridged hole repeats its endpoints. The duplicate is the
                // same corner, not a point that blocks this ear.
                if (samePoint(polygon[other], a) || samePoint(polygon[other], b) ||
                    samePoint(polygon[other], c))
                    continue;
                if (pointInTriangle(polygon[other], a, b, c)) {
                    encloses = true;
                    break;
                }
            }
            if (encloses) continue;

            triangles.push_back({prev, current, next});
            remaining.erase(remaining.begin() + i);
            clipped = true;
            break;
        }

        if (!clipped) break;  // self-intersecting or otherwise pathological
    }

    if (remaining.size() == 3) {
        const int a = remaining[0];
        const int b = remaining[1];
        const int c = remaining[2];
        if (area2(polygon[a], polygon[b], polygon[c]) > kAreaEpsilon)
            triangles.push_back({a, b, c});
    }

    return triangles;
}

/// The space a procedural finish is sampled in. Faces that share an edge are
/// one solid, so a material's figure runs unbroken across them. The solid is
/// centred on its bounding box and scaled so its longest side is one unit, which
/// makes the figure suit the object instead of the world's metres: a 40 mm cube
/// and a 40 m cube show the same number of grain rings.
struct FinishSpace {
    Vec3 center{0.0};
    double extent = 1.0;
    Vec3 axis{1.0, 0.0, 0.0};
    double crossScale = 1.0;
};

/// Principal axis of a 3x3 symmetric covariance matrix via Jacobi rotations.
/// Returns the unit eigenvector of the largest eigenvalue, or `fallback` when
/// the shape has no clear dominant direction (such as a cube).
Vec3 principalAxis(const std::array<double, 6>& cov, const Vec3& fallback, double* maxSpanOut,
                   double* midSpanOut)
{
    // cov stores [xx, yy, zz, xy, xz, yz]
    double a[3][3] = {
        {cov[0], cov[3], cov[4]},
        {cov[3], cov[1], cov[5]},
        {cov[4], cov[5], cov[2]},
    };
    double v[3][3] = {
        {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0},
        {0.0, 0.0, 1.0},
    };
    for (int iter = 0; iter < 15; ++iter) {
        int p = 0, q = 1;
        double best = std::abs(a[0][1]);
        if (std::abs(a[0][2]) > best) {
            best = std::abs(a[0][2]);
            p = 0;
            q = 2;
        }
        if (std::abs(a[1][2]) > best) {
            best = std::abs(a[1][2]);
            p = 1;
            q = 2;
        }
        if (best <= 1e-18) break;
        // Standard Jacobi rotation, written through tau so it stays stable when
        // a tiny off-diagonal meets a large diagonal difference. A direct
        // diff/(2*apq) denominator with the wrong sign cancels to a huge angle
        // (and NaN) once FMA contraction leaves round-off off-diagonal terms.
        const double diff = a[q][q] - a[p][p];
        const double apq = a[p][q];
        double t = 1.0;
        if (std::abs(diff) > 1e-18) {
            const double tau = diff / (2.0 * apq);
            t = std::copysign(1.0, tau) /
                (std::abs(tau) + std::sqrt(1.0 + tau * tau));
        }
        const double c = 1.0 / std::sqrt(1.0 + t * t);
        const double s = t * c;
        const double app = a[p][p];
        const double aqq = a[q][q];
        a[p][p] = app - t * apq;
        a[q][q] = aqq + t * apq;
        a[p][q] = a[q][p] = 0.0;
        for (int r = 0; r < 3; ++r) {
            if (r == p || r == q) continue;
            const double arp = a[r][p];
            const double arq = a[r][q];
            a[r][p] = a[p][r] = c * arp - s * arq;
            a[r][q] = a[q][r] = s * arp + c * arq;
        }
        for (int r = 0; r < 3; ++r) {
            const double vrp = v[r][p];
            const double vrq = v[r][q];
            v[r][p] = c * vrp - s * vrq;
            v[r][q] = s * vrp + c * vrq;
        }
    }

    int order[3] = {0, 1, 2};
    std::sort(order, order + 3, [&a](int i, int j) { return a[i][i] > a[j][j]; });
    const double l0 = std::max(0.0, a[order[0]][order[0]]);
    const double l1 = std::max(0.0, a[order[1]][order[1]]);
    if (maxSpanOut) *maxSpanOut = std::sqrt(l0);
    if (midSpanOut) *midSpanOut = std::sqrt(l1);

    if (l0 <= 1e-18 || l0 <= 1.08 * l1) return fallback;
    Vec3 dir(v[0][order[0]], v[1][order[0]], v[2][order[0]]);
    const double len = glm::length(dir);
    if (len <= 1e-12) return fallback;
    dir /= len;
    // Canonical sign so flipped normals or vertex order do not flip the axis.
    if (std::abs(dir.x) >= std::abs(dir.y) && std::abs(dir.x) >= std::abs(dir.z)) {
        if (dir.x < 0.0) dir = -dir;
    } else if (std::abs(dir.y) >= std::abs(dir.z)) {
        if (dir.y < 0.0) dir = -dir;
    } else if (dir.z < 0.0) {
        dir = -dir;
    }
    return dir;
}

std::vector<FinishSpace> finishSpaces(const Mesh& mesh, const std::vector<Vec3>& faceGrain,
                                     bool* anyFinish)
{
    const int faces = mesh.faceCount();
    std::vector<FinishSpace> spaces(static_cast<std::size_t>(faces));

    *anyFinish = false;
    for (int face = 0; face < faces; ++face) {
        if (mesh.faceFinish(face) != FaceFinish::Plain) *anyFinish = true;
    }
    if (!*anyFinish) return spaces;

    // Union faces joined by a shared edge into one solid.
    std::vector<int> parent(static_cast<std::size_t>(faces));
    std::iota(parent.begin(), parent.end(), 0);
    const auto root = [&parent](int index) {
        while (parent[static_cast<std::size_t>(index)] != index) {
            parent[static_cast<std::size_t>(index)] =
                parent[static_cast<std::size_t>(parent[static_cast<std::size_t>(index)])];
            index = parent[static_cast<std::size_t>(index)];
        }
        return index;
    };
    for (const HalfEdge& edge : mesh.halfEdges()) {
        if (edge.face < 0 || edge.twin < 0) continue;
        const int other = mesh.halfEdges()[static_cast<std::size_t>(edge.twin)].face;
        if (other < 0 || other == edge.face) continue;
        const int left = root(edge.face);
        const int right = root(other);
        if (left != right) parent[static_cast<std::size_t>(left)] = right;
    }

    const double high = std::numeric_limits<double>::max();
    const double low = std::numeric_limits<double>::lowest();
    std::vector<Vec3> minimum(static_cast<std::size_t>(faces), Vec3(high));
    std::vector<Vec3> maximum(static_cast<std::size_t>(faces), Vec3(low));
    for (int face = 0; face < faces; ++face) {
        const int component = root(face);
        for (int vertex : mesh.faceLoop(face)) {
            const Vec3& point = mesh.vertices()[static_cast<std::size_t>(vertex)].position;
            Vec3& minimumCorner = minimum[static_cast<std::size_t>(component)];
            Vec3& maximumCorner = maximum[static_cast<std::size_t>(component)];
            minimumCorner = glm::min(minimumCorner, point);
            maximumCorner = glm::max(maximumCorner, point);
        }
    }

    // Covariance around each component's bounding-box centre for rotated solids.
    std::vector<std::array<double, 6>> cov(static_cast<std::size_t>(faces),
                                           {0.0, 0.0, 0.0, 0.0, 0.0, 0.0});
    for (int face = 0; face < faces; ++face) {
        const int component = root(face);
        const Vec3 center =
            0.5 * (minimum[static_cast<std::size_t>(component)] +
                   maximum[static_cast<std::size_t>(component)]);
        for (int vertex : mesh.faceLoop(face)) {
            const Vec3 d = mesh.vertices()[static_cast<std::size_t>(vertex)].position - center;
            auto& c = cov[static_cast<std::size_t>(component)];
            c[0] += d.x * d.x;
            c[1] += d.y * d.y;
            c[2] += d.z * d.z;
            c[3] += d.x * d.y;
            c[4] += d.x * d.z;
            c[5] += d.y * d.z;
        }
    }

    for (int face = 0; face < faces; ++face) {
        const int component = root(face);
        const Vec3& minimumCorner = minimum[static_cast<std::size_t>(component)];
        const Vec3& maximumCorner = maximum[static_cast<std::size_t>(component)];
        const Vec3 size = maximumCorner - minimumCorner;

        FinishSpace& space = spaces[static_cast<std::size_t>(face)];
        space.center = 0.5 * (minimumCorner + maximumCorner);
        space.extent = std::max({size.x, size.y, size.z});
        // A degenerate solid must not divide by zero; one unit leaves it as it
        // was before the finish had an object space.
        if (!std::isfinite(space.extent) || space.extent <= 1e-6) space.extent = 1.0;

        Vec3 fallbackAxis(1.0, 0.0, 0.0);
        if (size.y > size.x && size.y >= size.z)
            fallbackAxis = Vec3(0.0, 1.0, 0.0);
        else if (size.z > size.x && size.z > size.y)
            fallbackAxis = Vec3(0.0, 0.0, 1.0);

        double maxSpan = 0.0;
        double midSpan = 0.0;
        const Vec3 componentAxis = principalAxis(cov[static_cast<std::size_t>(component)],
                                                 fallbackAxis, &maxSpan, &midSpan);

        // A direction the model stores wins over anything the shape could say:
        // whoever built a joined frame knows which way its boards were sawn,
        // and the solid as a whole has no axis that could say it for them.
        const Vec3 stored = face < static_cast<int>(faceGrain.size())
                                ? faceGrain[static_cast<std::size_t>(face)]
                                : Vec3(0.0);
        const double storedLength = glm::length(stored);

        // End grain is only a meaningful reading on a piece with a clear long
        // axis. A cube, a short block or a plate whose two long sides are close
        // together has no geometric way to say which way it was sawn: choosing
        // one of its axes made two arbitrary side faces render as tree rings.
        // Those pieces get a grain direction in each face's own plane instead,
        // so every face reads as long grain and none is treated as a cut end.
        const bool clearAxis = maxSpan > 1.35 * midSpan;
        if (storedLength > 1e-9) {
            space.axis = stored / storedLength;
        } else if (clearAxis) {
            space.axis = componentAxis;
        } else {
            const Vec3 faceNormal = mesh.faceNormal(face);
            const Vec3 worldAxes[3] = {Vec3(1.0, 0.0, 0.0), Vec3(0.0, 1.0, 0.0),
                                       Vec3(0.0, 0.0, 1.0)};
            const double spans[3] = {size.x, size.y, size.z};
            double bestScore = -1.0;
            Vec3 bestAxis(1.0, 0.0, 0.0);
            for (int a = 0; a < 3; ++a) {
                Vec3 inPlane = worldAxes[a] - faceNormal * glm::dot(worldAxes[a], faceNormal);
                const double length = glm::length(inPlane);
                if (length <= 1e-6) continue;
                // Prefer the longer in-plane side: a long face reads as a board
                // with the grain running its length, not across its width.
                const double score = length * spans[a];
                if (score > bestScore) {
                    bestScore = score;
                    bestAxis = inPlane / length;
                }
            }
            space.axis = bestAxis;
        }

        double sorted[3] = {size.x, size.y, size.z};
        std::sort(sorted, sorted + 3);
        double aspect = (sorted[1] > 1e-6 * space.extent) ? (sorted[1] / space.extent) : 1.0;
        if (maxSpan > 1e-9 && midSpan > 1e-6 * maxSpan)
            aspect = std::min(aspect, midSpan / maxSpan);
        aspect = std::clamp(aspect, 0.08, 1.0);
        space.crossScale = 1.0 / aspect;
    }
    return spaces;
}

}  // namespace

RenderMesh triangulate(const Mesh& mesh, const std::vector<Vec3>& faceGrain)
{
    WB_PROFILE_SCOPE("wb::triangulate");
    RenderMesh out;

    bool anyFinish = false;
    std::vector<FinishSpace> spaces;
    {
        WB_PROFILE_SCOPE("triangulate::finishSpaces");
        spaces = finishSpaces(mesh, faceGrain, &anyFinish);
    }

    // A softened edge makes its two faces one surface: at the vertices it runs
    // between they share a normal instead of each shading from its own, so the
    // light does not step where the line is gone. Faces are grouped per vertex,
    // and a corner that belongs to no softened edge keeps its face's normal.
    const long long cornerStride = static_cast<long long>(mesh.faceCount()) + 1;
    const auto cornerKey = [cornerStride](int vertex, int face) {
        return static_cast<long long>(vertex) * cornerStride + face;
    };
    std::unordered_map<long long, Vec3> cornerNormals;
    if (mesh.smoothEdgeCount() > 0 && mesh.faceCount() > 0) {
        std::unordered_map<long long, int> indexOf;
        std::vector<long long> keyOf;
        std::vector<int> parentOf;
        const auto nodeFor = [&](int vertex, int face) {
            const long long key = cornerKey(vertex, face);
            const auto found = indexOf.find(key);
            if (found != indexOf.end()) return found->second;
            const int node = static_cast<int>(parentOf.size());
            indexOf.emplace(key, node);
            keyOf.push_back(key);
            parentOf.push_back(node);
            return node;
        };
        const auto rootOf = [&](int start) {
            int node = start;
            while (parentOf[static_cast<std::size_t>(node)] != node) {
                const int up = parentOf[static_cast<std::size_t>(node)];
                parentOf[static_cast<std::size_t>(node)] =
                    parentOf[static_cast<std::size_t>(up)];
                node = parentOf[static_cast<std::size_t>(node)];
            }
            return node;
        };
        const auto join = [&](int a, int b) {
            const int rootA = rootOf(a);
            const int rootB = rootOf(b);
            if (rootA != rootB) parentOf[static_cast<std::size_t>(rootA)] = rootB;
        };

        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const HalfEdge& half = mesh.halfEdges()[static_cast<std::size_t>(h)];
            if (half.twin < 0 || half.face < 0 || half.next < 0) continue;
            if (!mesh.isEdgeSmooth(h)) continue;
            const int across = mesh.halfEdges()[static_cast<std::size_t>(half.twin)].face;
            if (across < 0 || across == half.face) continue;
            const int far = mesh.halfEdges()[static_cast<std::size_t>(half.next)].origin;
            join(nodeFor(half.origin, half.face), nodeFor(half.origin, across));
            join(nodeFor(far, half.face), nodeFor(far, across));
        }

        std::unordered_map<int, Vec3> sums;
        for (std::size_t i = 0; i < keyOf.size(); ++i) {
            const int face = static_cast<int>(keyOf[i] % cornerStride);
            sums[rootOf(static_cast<int>(i))] += mesh.faceNormal(face);
        }
        for (std::size_t i = 0; i < keyOf.size(); ++i) {
            const int root = rootOf(static_cast<int>(i));
            const int face = static_cast<int>(keyOf[i] % cornerStride);
            const Vec3 sum = sums[root];
            cornerNormals[keyOf[i]] =
                glm::length(sum) > 1e-12 ? glm::normalize(sum) : mesh.faceNormal(face);
        }
    }

    for (int face = 0; face < mesh.faceCount(); ++face) {
        WB_PROFILE_SCOPE("triangulate::face");
        const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
        if (loops.empty() || loops.front().size() < 3) continue;

        const Vec3 normal = mesh.faceNormal(face);
        const bool hasColor = mesh.hasFaceColor(face);
        const Vec3 color = hasColor ? mesh.faceColor(face) : Vec3(1.0);
        // The finish enum's value is the code the shader branches on; Plain is
        // zero, so an unfilled face needs no special case.
        const float finish = static_cast<float>(static_cast<int>(mesh.faceFinish(face)));
        const FinishSpace& space = spaces[static_cast<std::size_t>(face)];

        // Orthonormal basis in the face plane with u x v == normal, so a
        // counter-clockwise 2D polygon maps back to the outward winding.
        const Vec3 helper = std::abs(normal.x) < 0.9 ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 1.0, 0.0);
        const Vec3 u = glm::normalize(glm::cross(helper, normal));
        const Vec3 v = glm::cross(normal, u);
        const Vec3 origin = mesh.vertices()[loops.front().front()].position;

        std::vector<std::vector<Point2>> flat;
        flat.reserve(loops.size());
        for (const std::vector<int>& loop : loops) {
            std::vector<Point2> one;
            one.reserve(loop.size());
            for (int index : loop) {
                const Vec3 local = mesh.vertices()[index].position - origin;
                one.push_back({glm::dot(local, u), glm::dot(local, v)});
            }
            flat.push_back(std::move(one));
        }

        // A face with openings becomes one bridged polygon for ear clipping;
        // the bridge corners are zero-area and are skipped by the clipper.
        std::vector<Point2> polygon = flat.size() > 1
                                          ? bridgeHoles(flat.front(),
                                                        std::vector<std::vector<Point2>>(
                                                            flat.begin() + 1, flat.end()))
                                          : flat.front();
        if (polygon.size() < 3) continue;

        // Smoothing is read off the face's own corners, which only the unbridged
        // polygon keeps: a face with openings is bridged for the clipper and its
        // corner order no longer matches the loop, so it stays flat.
        const bool shadesCorners = flat.size() == 1 && !cornerNormals.empty();
        const std::vector<int>& cornerVertex = loops.front();

        for (const std::array<int, 3>& triangle : earClip(polygon)) {
            out.triangleFaces.push_back(face);
            for (int corner : triangle) {
                const Point2& point = polygon[corner];
                const Vec3 position = origin + u * point.x + v * point.y;
                out.trianglePositions.push_back(position.x);
                out.trianglePositions.push_back(position.y);
                out.trianglePositions.push_back(position.z);
                Vec3 shade = normal;
                if (shadesCorners) {
                    const auto found = cornerNormals.find(
                        cornerKey(cornerVertex[static_cast<std::size_t>(corner)], face));
                    if (found != cornerNormals.end()) shade = found->second;
                }
                out.triangleNormals.push_back(static_cast<float>(shade.x));
                out.triangleNormals.push_back(static_cast<float>(shade.y));
                out.triangleNormals.push_back(static_cast<float>(shade.z));
                out.triangleColors.push_back(static_cast<float>(color.x));
                out.triangleColors.push_back(static_cast<float>(color.y));
                out.triangleColors.push_back(static_cast<float>(color.z));
                out.triangleColors.push_back(hasColor ? 1.0f : 0.0f);
                out.triangleFinishes.push_back(finish);
                if (anyFinish) {
                    // Sample the finish in the solid's own space, so its figure
                    // is in proportion to the object rather than to the metre.
                    const Vec3 sample = (position - space.center) / space.extent;
                    out.triangleFinishPoints.push_back(static_cast<float>(sample.x));
                    out.triangleFinishPoints.push_back(static_cast<float>(sample.y));
                    out.triangleFinishPoints.push_back(static_cast<float>(sample.z));
                    out.triangleFinishParams.push_back(static_cast<float>(space.axis.x));
                    out.triangleFinishParams.push_back(static_cast<float>(space.axis.y));
                    out.triangleFinishParams.push_back(static_cast<float>(space.axis.z));
                    out.triangleFinishParams.push_back(static_cast<float>(space.crossScale));
                }
            }
        }
    }

    // One line per undirected edge. A softened edge is not drawn: the point of
    // the flag is that the surface reads as one piece there.
    {
        WB_PROFILE_SCOPE("triangulate::edges");
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const HalfEdge& edge = mesh.halfEdges()[h];
            if (edge.twin >= 0 && edge.origin > mesh.halfEdges()[edge.twin].origin) continue;
            const int next = edge.next;
            if (next < 0) continue;
            if (mesh.isEdgeSmooth(h)) continue;

            const Vec3& from = mesh.vertices()[edge.origin].position;
            const Vec3& to = mesh.vertices()[mesh.halfEdges()[next].origin].position;
            out.linePositions.insert(out.linePositions.end(),
                                     {static_cast<float>(from.x), static_cast<float>(from.y),
                                      static_cast<float>(from.z), static_cast<float>(to.x),
                                      static_cast<float>(to.y), static_cast<float>(to.z)});
        }
    }

    return out;
}

}  // namespace wb
