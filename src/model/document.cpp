#include "document.h"
#include "profile/Profile.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <queue>
#include <set>

#include "model/component_geometry.h"

namespace wb {
namespace {

/// Points closer than this to an edge or boundary count as lying on it. The
/// inference layer produces points exactly on edges, so this only has to absorb
/// double-precision noise, not click slop.
constexpr double kOnEdgeTolerance = 1e-7;

Vec3 rotatePointAround(const Vec3& point, const Vec3& pivot, const Vec3& normal, double angle)
{
    const Vec3 relative = point - pivot;
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    return pivot + relative * cosine + glm::cross(normal, relative) * sine +
           normal * (glm::dot(normal, relative) * (1.0 - cosine));
}

InstanceTransform rotationTransformAbout(const Vec3& pivot, const Vec3& axis, double radians)
{
    const Vec3 normal = glm::normalize(axis);
    const double cosine = std::cos(radians);
    const double sine = std::sin(radians);
    const double oneMinus = 1.0 - cosine;
    InstanceTransform result;
    result.matrix = {cosine + normal.x * normal.x * oneMinus,
                     normal.x * normal.y * oneMinus - normal.z * sine,
                     normal.x * normal.z * oneMinus + normal.y * sine,
                     0.0,
                     normal.y * normal.x * oneMinus + normal.z * sine,
                     cosine + normal.y * normal.y * oneMinus,
                     normal.y * normal.z * oneMinus - normal.x * sine,
                     0.0,
                     normal.z * normal.x * oneMinus - normal.y * sine,
                     normal.z * normal.y * oneMinus + normal.x * sine,
                     cosine + normal.z * normal.z * oneMinus,
                     0.0};
    const Vec3 rotatedPivot = result.applyPoint(pivot);
    const Vec3 shift = pivot - rotatedPivot;
    result.matrix[3] = shift.x;
    result.matrix[7] = shift.y;
    result.matrix[11] = shift.z;
    return result;
}

glm::dvec2 dropAxis(const Vec3& point, int axis)
{
    if (axis == 0) return {point.y, point.z};
    if (axis == 1) return {point.z, point.x};
    return {point.x, point.y};
}

int dominantAxis(const Vec3& normal)
{
    const glm::dvec3 magnitude = glm::abs(normal);
    if (magnitude.x >= magnitude.y && magnitude.x >= magnitude.z) return 0;
    if (magnitude.y >= magnitude.z) return 1;
    return 2;
}

bool faceInteriorOverlapsPolygon(const Mesh& mesh, int face,
                                 const std::vector<Vec3>& polygon);

/// Even-odd ray cast in the plane of the polygon.
bool insidePolygon(const std::vector<glm::dvec2>& polygon, const glm::dvec2& point)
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

/// Distance from `point` to the closest point on segment a-b.
double distanceToSegment(const Vec3& a, const Vec3& b, const Vec3& point, Vec3* closest)
{
    const Vec3 ab = b - a;
    const double lengthSquared = glm::dot(ab, ab);
    const double t = lengthSquared > kGeometryEpsilon
                         ? std::clamp(glm::dot(point - a, ab) / lengthSquared, 0.0, 1.0)
                         : 0.0;
    const Vec3 hit = a + ab * t;
    if (closest) *closest = hit;
    return glm::distance(hit, point);
}

double cross2(const glm::dvec2& a, const glm::dvec2& b)
{
    return a.x * b.y - a.y * b.x;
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

bool segmentsTouch2(const glm::dvec2& a, const glm::dvec2& b, const glm::dvec2& c,
                    const glm::dvec2& d)
{
    const double o1 = cross2(b - a, c - a);
    const double o2 = cross2(b - a, d - a);
    const double o3 = cross2(d - c, a - c);
    const double o4 = cross2(d - c, b - c);
    if (((o1 > 1e-12 && o2 < -1e-12) || (o1 < -1e-12 && o2 > 1e-12)) &&
        ((o3 > 1e-12 && o4 < -1e-12) || (o3 < -1e-12 && o4 > 1e-12)))
        return true;
    return pointOnSegment2(a, b, c, 1e-12) || pointOnSegment2(a, b, d, 1e-12) ||
           pointOnSegment2(c, d, a, 1e-12) || pointOnSegment2(c, d, b, 1e-12);
}

bool pointOnPolygonBoundary(const std::vector<glm::dvec2>& polygon, const glm::dvec2& point,
                            double tolerance)
{
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        if (pointOnSegment2(polygon[i], polygon[(i + 1) % polygon.size()], point, tolerance))
            return true;
    }
    return false;
}

/// Parameter ranges of segment a-b that lie strictly inside a face. Used to cut
/// every face a drawn line crosses, not just the first one that contains both
/// endpoints.
std::vector<std::pair<double, double>> intervalsInsideFace(const Mesh& mesh, int face,
                                                           const Vec3& a, const Vec3& b)
{
    std::vector<std::pair<double, double>> intervals;
    const std::vector<int> loop = mesh.faceLoop(face);
    if (loop.size() < 3) return intervals;

    const Vec3 normal = mesh.faceNormal(face);
    const Vec3 origin = mesh.vertices()[loop.front()].position;
    if (std::abs(glm::dot(a - origin, normal)) > 1e-7 ||
        std::abs(glm::dot(b - origin, normal)) > 1e-7)
        return intervals;

    const int axis = dominantAxis(normal);
    const glm::dvec2 a2 = dropAxis(a, axis);
    const glm::dvec2 b2 = dropAxis(b, axis);
    const glm::dvec2 direction = b2 - a2;

    std::vector<glm::dvec2> polygon;
    polygon.reserve(loop.size());
    for (int vertex : loop) polygon.push_back(dropAxis(mesh.vertices()[vertex].position, axis));

    std::vector<double> parameters = {0.0, 1.0};
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const glm::dvec2& c = polygon[i];
        const glm::dvec2& d = polygon[(i + 1) % polygon.size()];
        const glm::dvec2 edge = d - c;
        const double denominator = cross2(direction, edge);
        if (std::abs(denominator) <= 1e-14) continue;
        const glm::dvec2 offset = c - a2;
        const double t = cross2(offset, edge) / denominator;
        const double u = cross2(offset, direction) / denominator;
        if (t < -1e-9 || t > 1.0 + 1e-9 || u < -1e-9 || u > 1.0 + 1e-9) continue;
        parameters.push_back(std::clamp(t, 0.0, 1.0));
    }

    std::sort(parameters.begin(), parameters.end());
    parameters.erase(std::unique(parameters.begin(), parameters.end(),
                                 [](double left, double right) {
                                     return std::abs(left - right) <= 1e-9;
                                 }),
                     parameters.end());

    for (std::size_t i = 0; i + 1 < parameters.size(); ++i) {
        const double t0 = parameters[i];
        const double t1 = parameters[i + 1];
        if (t1 - t0 <= 1e-9) continue;
        const glm::dvec2 midpoint = a2 + direction * (0.5 * (t0 + t1));
        if (!insidePolygon(polygon, midpoint)) continue;
        if (pointOnPolygonBoundary(polygon, midpoint, 1e-9)) continue;
        intervals.emplace_back(t0, t1);
    }
    return intervals;
}

/// Projected bounds of a set of points in one face plane.
struct FlatBounds {
    glm::dvec2 min{0.0};
    glm::dvec2 max{0.0};
    bool valid = false;

    void add(const glm::dvec2& point)
    {
        if (!valid) {
            min = point;
            max = point;
            valid = true;
            return;
        }
        min = glm::min(min, point);
        max = glm::max(max, point);
    }
};

bool boundsOverlap(const FlatBounds& a, const FlatBounds& b)
{
    constexpr double kTolerance = 1e-9;
    return a.valid && b.valid && a.min.x <= b.max.x + kTolerance &&
           b.min.x <= a.max.x + kTolerance && a.min.y <= b.max.y + kTolerance &&
           b.min.y <= a.max.y + kTolerance;
}

/// Projected bounds of one face ring, walked through the half-edge store so the
/// rejection costs no allocation. A face whose bounds miss the polygon's cannot
/// contain it or overlap it, which is most faces in a real model.
FlatBounds ringBounds(const Mesh& mesh, int start, int axis)
{
    FlatBounds bounds;
    if (start < 0 || start >= mesh.halfEdgeCount()) return bounds;

    const auto& halfEdges = mesh.halfEdges();
    int halfEdge = start;
    for (std::size_t guard = 0; guard <= halfEdges.size(); ++guard) {
        const HalfEdge& edge = halfEdges[halfEdge];
        if (edge.origin < 0 || edge.next < 0) return FlatBounds{};
        bounds.add(dropAxis(mesh.vertices()[edge.origin].position, axis));
        halfEdge = edge.next;
        if (halfEdge == start) break;
    }
    return bounds;
}

FlatBounds polygonBounds(const std::vector<Vec3>& polygon, int axis)
{
    FlatBounds bounds;
    for (const Vec3& point : polygon) bounds.add(dropAxis(point, axis));
    return bounds;
}

/// Faces whose bounding box meets the polygon's, in ascending face order. Every
/// coplanar face that contains or overlaps `polygon` is among them, so the
/// searches below look at a few faces near the shape instead of every face in
/// the model: adding a shape used to cost time in proportion to the whole model,
/// which made drawing many small faces grow faster than linearly.
std::vector<int> candidateFacesForPolygon(const Mesh& mesh, const std::vector<Vec3>& polygon)
{
    WB_PROFILE_SCOPE("candidateFacesForPolygon");
    Vec3 low(1e300);
    Vec3 high(-1e300);
    for (const Vec3& point : polygon) {
        low.x = std::min(low.x, point.x);
        low.y = std::min(low.y, point.y);
        low.z = std::min(low.z, point.z);
        high.x = std::max(high.x, point.x);
        high.y = std::max(high.y, point.y);
        high.z = std::max(high.z, point.z);
    }
    low -= Vec3(kWeldTolerance);
    high += Vec3(kWeldTolerance);
    std::vector<int> faces;
    mesh.facesInBox(low, high, [&faces](int face) {
        faces.push_back(face);
        return true;
    });
    // facesInBox visits faces in ascending order, like the full scan did.
    return faces;
}

/// Face that strictly contains `polygon` in its own plane, or -1. "Strictly"
/// means no boundary contact: a polygon that touches an edge needs a split at
/// the touch point, which is the line path's job.
int containingFaceForPolygon(const Mesh& mesh, const std::vector<Vec3>& polygon)
{
    for (int face : candidateFacesForPolygon(mesh, polygon)) {
        const Vec3 normal = mesh.faceNormal(face);
        const int start = mesh.faces()[face].halfEdge;
        if (start < 0) continue;
        const int originVertex = mesh.halfEdges()[start].origin;
        if (originVertex < 0) continue;

        const Vec3 origin = mesh.vertices()[originVertex].position;
        bool coplanar = true;
        for (const Vec3& point : polygon) {
            if (std::abs(glm::dot(point - origin, normal)) > 1e-7) {
                coplanar = false;
                break;
            }
        }
        if (!coplanar) continue;

        // A face whose bounds miss the polygon's cannot contain it. The bounds
        // are taken from the half-edge ring, so a face that fails here costs no
        // allocation at all; drawing a shape on a plane used to allocate a loop
        // and a flat copy for every face before the exact test could say no.
        const int axis = dominantAxis(normal);
        if (!boundsOverlap(ringBounds(mesh, start, axis), polygonBounds(polygon, axis)))
            continue;

        const std::vector<int> loop = mesh.faceLoop(face);
        if (loop.size() < 3) continue;

        std::vector<glm::dvec2> outer;
        outer.reserve(loop.size());
        for (int vertex : loop) outer.push_back(dropAxis(mesh.vertices()[vertex].position, axis));
        std::vector<glm::dvec2> inner;
        inner.reserve(polygon.size());
        for (const Vec3& point : polygon) inner.push_back(dropAxis(point, axis));

        bool inside = true;
        for (const glm::dvec2& point : inner) {
            if (!insidePolygon(outer, point) || pointOnPolygonBoundary(outer, point, 1e-9)) {
                inside = false;
                break;
            }
        }
        if (!inside) continue;

        // An opening is not part of the face: the new polygon must stay outside
        // every hole and must not enclose one.
        const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
        for (std::size_t hi = 1; hi < loops.size() && inside; ++hi) {
            std::vector<glm::dvec2> hole;
            hole.reserve(loops[hi].size());
            for (int vertex : loops[hi])
                hole.push_back(dropAxis(mesh.vertices()[vertex].position, axis));

            for (const glm::dvec2& point : inner) {
                if (insidePolygon(hole, point) || pointOnPolygonBoundary(hole, point, 1e-9)) {
                    inside = false;
                    break;
                }
            }
            for (const glm::dvec2& point : hole) {
                if (insidePolygon(inner, point) || pointOnPolygonBoundary(inner, point, 1e-9)) {
                    inside = false;
                    break;
                }
            }
        }
        if (!inside) continue;

        bool crosses = false;
        for (std::size_t i = 0; i < inner.size() && !crosses; ++i) {
            for (std::size_t j = 0; j < outer.size(); ++j) {
                if (segmentsTouch2(inner[i], inner[(i + 1) % inner.size()], outer[j],
                                   outer[(j + 1) % outer.size()])) {
                    crosses = true;
                    break;
                }
            }
        }
        for (std::size_t hi = 1; hi < loops.size() && !crosses; ++hi) {
            std::vector<glm::dvec2> hole;
            hole.reserve(loops[hi].size());
            for (int vertex : loops[hi])
                hole.push_back(dropAxis(mesh.vertices()[vertex].position, axis));
            for (std::size_t i = 0; i < inner.size() && !crosses; ++i) {
                for (std::size_t j = 0; j < hole.size(); ++j) {
                    if (segmentsTouch2(inner[i], inner[(i + 1) % inner.size()], hole[j],
                                       hole[(j + 1) % hole.size()])) {
                        crosses = true;
                        break;
                    }
                }
            }
        }
        if (!crosses) return face;
    }
    return -1;
}

/// Coplanar face whose region overlaps `polygon` without strictly containing
/// it. Used when a shape crosses a face boundary: the two must be split into
/// their union instead of stacking a second face over the first.
int overlappingFaceForPolygon(const Mesh& mesh, const std::vector<Vec3>& polygon)
{
    for (int face : candidateFacesForPolygon(mesh, polygon)) {
        const Vec3 normal = mesh.faceNormal(face);
        const int start = mesh.faces()[face].halfEdge;
        if (start < 0) continue;
        const int originVertex = mesh.halfEdges()[start].origin;
        if (originVertex < 0) continue;

        const Vec3 origin = mesh.vertices()[originVertex].position;
        bool coplanar = true;
        for (const Vec3& point : polygon) {
            if (std::abs(glm::dot(point - origin, normal)) > 1e-7) {
                coplanar = false;
                break;
            }
        }
        if (!coplanar) continue;

                const int axis = dominantAxis(normal);
        if (!boundsOverlap(ringBounds(mesh, start, axis), polygonBounds(polygon, axis)))
            continue;
        // Only a face sharing interior area is split. A face that merely touches
        // the shape along an edge or a corner, or already covers exactly the
        // region, would be rebuilt without changing anything; returning it here
        // made the caller re-split it until its pass budget ran out.
        const std::vector<std::vector<int>> faceLoops = mesh.faceLoops(face);
        if (faceLoops.empty() || faceLoops.front().size() < 3) continue;
        if (faceInteriorOverlapsPolygon(mesh, face, polygon)) return face;
    }
    return -1;
}

/// True when `polygon` and `face` share interior area, as opposed to merely
/// touching along an edge or a corner. A coplanar face that shares area with a
/// drawn shape is the split path's job; if that split had to refuse, adding the
/// shape as a separate welded face would stack two faces over the same patch.
bool faceInteriorOverlapsPolygon(const Mesh& mesh, int face, const std::vector<Vec3>& polygon)
{
    const Vec3 normal = mesh.faceNormal(face);
    const int start = mesh.faces()[face].halfEdge;
    if (start < 0) return false;
    const int originVertex = mesh.halfEdges()[start].origin;
    if (originVertex < 0) return false;
    const Vec3 origin = mesh.vertices()[originVertex].position;
    for (const Vec3& point : polygon)
        if (std::abs(glm::dot(point - origin, normal)) > 1e-7) return false;

    const int axis = dominantAxis(normal);
    const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
    if (loops.empty()) return false;

    std::vector<std::vector<glm::dvec2>> flatLoops;
    flatLoops.reserve(loops.size());
    for (const std::vector<int>& loop : loops) {
        std::vector<glm::dvec2> flat;
        flat.reserve(loop.size());
        for (int vertex : loop) flat.push_back(dropAxis(mesh.vertices()[vertex].position, axis));
        flatLoops.push_back(std::move(flat));
    }
    std::vector<glm::dvec2> inner;
    inner.reserve(polygon.size());
    for (const Vec3& point : polygon) inner.push_back(dropAxis(point, axis));

    const auto strictlyInsideFace = [&](const glm::dvec2& point) {
        if (!insidePolygon(flatLoops.front(), point) ||
            pointOnPolygonBoundary(flatLoops.front(), point, 1e-9))
            return false;
        for (std::size_t li = 1; li < flatLoops.size(); ++li) {
            const std::vector<glm::dvec2>& hole = flatLoops[li];
            if (insidePolygon(hole, point) || pointOnPolygonBoundary(hole, point, 1e-9))
                return false;
        }
        return true;
    };
    for (const glm::dvec2& point : inner)
        if (strictlyInsideFace(point)) return true;
    // A shape whose corners all sit on the face boundary (a strip cut clean
    // across the face) still shares interior area through its edges. Check
    // their midpoints too, or the overlap test would read it as mere touching.
    for (std::size_t i = 0; i < inner.size(); ++i) {
        const glm::dvec2 middle = 0.5 * (inner[i] + inner[(i + 1) % inner.size()]);
        if (strictlyInsideFace(middle)) return true;
    }

    const auto strictlyInPolygon = [&](const glm::dvec2& point) {
        return insidePolygon(inner, point) && !pointOnPolygonBoundary(inner, point, 1e-9);
    };
    const std::vector<glm::dvec2>& boundary = flatLoops.front();
    for (const glm::dvec2& point : boundary)
        if (strictlyInPolygon(point)) return true;
    for (std::size_t i = 0; i < boundary.size(); ++i) {
        const glm::dvec2 middle = 0.5 * (boundary[i] + boundary[(i + 1) % boundary.size()]);
        if (strictlyInPolygon(middle)) return true;
    }

    for (std::size_t i = 0; i < inner.size(); ++i) {
        const glm::dvec2& a = inner[i];
        const glm::dvec2& b = inner[(i + 1) % inner.size()];
        for (const std::vector<glm::dvec2>& loop : flatLoops) {
            for (std::size_t j = 0; j < loop.size(); ++j) {
                const glm::dvec2& c = loop[j];
                const glm::dvec2& d = loop[(j + 1) % loop.size()];
                const double o1 = cross2(b - a, c - a);
                const double o2 = cross2(b - a, d - a);
                const double o3 = cross2(d - c, a - c);
                const double o4 = cross2(d - c, b - c);
                if (((o1 > 1e-12 && o2 < -1e-12) || (o1 < -1e-12 && o2 > 1e-12)) &&
                    ((o3 > 1e-12 && o4 < -1e-12) || (o3 < -1e-12 && o4 > 1e-12)))
                    return true;
            }
        }
    }
    return false;
}

/// True when `polygon` is the loop `hole` itself: same corners, in the order
/// they run round the opening (either direction, from any start).
bool sameLoop(const Mesh& mesh, const std::vector<int>& hole,
              const std::vector<Vec3>& polygon)
{
    if (hole.size() != polygon.size()) return false;
    const int count = static_cast<int>(hole.size());

    std::vector<int> order;
    order.reserve(polygon.size());
    std::vector<char> used(static_cast<std::size_t>(count), 0);
    for (const Vec3& point : polygon) {
        int found = -1;
        for (int i = 0; i < count; ++i) {
            if (used[static_cast<std::size_t>(i)]) continue;
            if (glm::distance(mesh.vertices()[hole[static_cast<std::size_t>(i)]].position,
                              point) <= kWeldTolerance) {
                found = i;
                break;
            }
        }
        if (found < 0) return false;
        used[static_cast<std::size_t>(found)] = 1;
        order.push_back(found);
    }

    bool forward = true;
    bool backward = true;
    for (std::size_t i = 0; i < order.size(); ++i) {
        const int next = order[(i + 1) % order.size()];
        if (next != (order[i] + 1) % count) forward = false;
        if (next != (order[i] + count - 1) % count) backward = false;
    }
    return forward || backward;
}

double loopArea(const std::vector<Vec3>& points);

/// True when `polygon` and the opening cover the same region even though they
/// carry different corners. An opening picks up an extra vertex wherever a
/// line is drawn into its rim, and the shape the user draws over it keeps the
/// corners they clicked, so an exact corner count refuses a fill that is the
/// same region. Every corner and edge midpoint of each boundary has to lie on
/// the other, and the areas have to agree: that leaves no room for a shape that
/// only partly covers the opening, or one that runs outside it.
bool sameRegion(const Mesh& mesh, const std::vector<int>& hole,
                const std::vector<Vec3>& polygon)
{
    if (hole.size() < 3 || polygon.size() < 3) return false;
    std::vector<Vec3> holePoints;
    holePoints.reserve(hole.size());
    for (int vertex : hole) holePoints.push_back(mesh.vertices()[vertex].position);

    const auto liesOn = [](const std::vector<Vec3>& boundary, const std::vector<Vec3>& shape) {
        for (std::size_t i = 0; i < shape.size(); ++i) {
            const Vec3& from = shape[i];
            const Vec3& to = shape[(i + 1) % shape.size()];
            const Vec3 middle = (from + to) * 0.5;
            for (const Vec3& point : {from, middle}) {
                bool found = false;
                for (std::size_t j = 0; j < boundary.size() && !found; ++j) {
                    if (distanceToSegment(boundary[j], boundary[(j + 1) % boundary.size()], point,
                                          nullptr) <= kOnEdgeTolerance)
                        found = true;
                }
                if (!found) return false;
            }
        }
        return true;
    };
    if (!liesOn(holePoints, polygon) || !liesOn(polygon, holePoints)) return false;

    const double holeArea = loopArea(holePoints);
    const double polygonArea = loopArea(polygon);
    return std::abs(holeArea - polygonArea) <= 1e-6 * std::max(1.0, holeArea);
}

struct OpeningMatch {
    int face = -1;
    int hole = -1;
};

/// The face and opening `polygon` covers exactly, or none.
///
/// A shape drawn over an opening asks for the opening to be filled. That is not
/// the same as a shape drawn inside a face: the rim already carries the face on
/// one side and whatever stands behind the opening on the other, so a third face
/// cannot be welded onto it. Only an exact match counts, so a smaller shape
/// inside an opening is still an ordinary face.
OpeningMatch openingForPolygon(const Mesh& mesh, const std::vector<Vec3>& polygon)
{
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (!mesh.faceHasHoles(face)) continue;
        const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
        for (std::size_t hi = 1; hi < loops.size(); ++hi) {
            if (sameLoop(mesh, loops[hi], polygon) ||
                sameRegion(mesh, loops[hi], polygon))
                return {face, static_cast<int>(hi) - 1};
        }
    }
    return {};
}

/// True when every coordinate is a real number: a saved non-finite value reads
/// as `nan` and the reader refuses it.
bool finitePoint(const Vec3& point)
{
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

/// True when `text` has a character that is not a space, tab or line break. A
/// label of only spaces would save as an empty label, which the reader refuses.
bool hasVisibleText(const std::string& text)
{
    for (char character : text) {
        if (character != ' ' && character != '\t' && character != '\n' && character != '\r')
            return true;
    }
    return false;
}

bool validInstanceTransform(const InstanceTransform& transform)
{
    for (double value : transform.matrix) {
        if (!std::isfinite(value)) return false;
    }
    const auto& m = transform.matrix;
    const double determinant =
        m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) +
        m[2] * (m[4] * m[9] - m[5] * m[8]);
    return std::abs(determinant) > kGeometryEpsilon;
}

}  // namespace

namespace {

constexpr double kCurveMaxTurn = 0.5;  // radians: keeps polygon corners out
constexpr double kCurveMinTurn = 1e-4; // radians: keeps straight joins out
constexpr int kMinCurveEdges = 6;

struct CurveNeighbour {
    int edge = -1;   // canonical half-edge of the undirected edge
    int vertex = -1; // its other end
};

/// The mesh adjacency curveEdgeRun walks. Building it is the expensive part on
/// a many-edged board, so callers that expand several seeds build it once.
struct CurveGraph {
    const Mesh& mesh;
    const std::vector<HalfEdge>& edges;
    long long stride = 1;
    std::map<long long, int> representative;
    std::vector<std::vector<CurveNeighbour>> atVertex;

    explicit CurveGraph(const Mesh& source)
        : mesh(source),
          edges(source.halfEdges()),
          stride(static_cast<long long>(source.vertexCount()) + 1),
          atVertex(static_cast<std::size_t>(source.vertexCount()))
    {
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const HalfEdge& edge = edges[static_cast<std::size_t>(h)];
            if (edge.next < 0 || edge.origin < 0) continue;
            const int far = edges[static_cast<std::size_t>(edge.next)].origin;
            if (far < 0) continue;
            const long long key = edgeKey(h);
            const auto found = representative.find(key);
            if (found == representative.end() || h < found->second) representative[key] = h;
        }

        std::map<long long, bool> visited;
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const HalfEdge& edge = edges[static_cast<std::size_t>(h)];
            if (edge.next < 0 || edge.origin < 0) continue;
            const int far = edges[static_cast<std::size_t>(edge.next)].origin;
            if (far < 0 || edge.origin >= mesh.vertexCount() || far >= mesh.vertexCount())
                continue;
            const long long key = edgeKey(h);
            if (visited[key]) continue;
            visited[key] = true;
            const int rep = canonical(h);
            if (mesh.isEdgeSmooth(rep)) continue;
            atVertex[static_cast<std::size_t>(edge.origin)].push_back({rep, far});
            atVertex[static_cast<std::size_t>(far)].push_back({rep, edge.origin});
        }
    }

    long long edgeKey(int h) const
    {
        const int a = edges[static_cast<std::size_t>(h)].origin;
        const int b =
            edges[static_cast<std::size_t>(edges[static_cast<std::size_t>(h)].next)].origin;
        return static_cast<long long>(std::min(a, b)) * stride +
               static_cast<long long>(std::max(a, b));
    }

    int canonical(int h) const
    {
        const auto found = representative.find(edgeKey(h));
        return found == representative.end() ? h : found->second;
    }

    std::vector<int> run(int halfEdge) const
    {
        if (halfEdge < 0 || halfEdge >= mesh.halfEdgeCount()) return {};
        const HalfEdge& picked = edges[static_cast<std::size_t>(halfEdge)];
        if (picked.origin < 0 || picked.next < 0) return {halfEdge};
        if (mesh.isEdgeSmooth(halfEdge)) return {halfEdge};

        const int startEdge = canonical(halfEdge);
        const HalfEdge& start = edges[static_cast<std::size_t>(startEdge)];
        const int startU = start.origin;
        const int startV = edges[static_cast<std::size_t>(start.next)].origin;
        if (startU < 0 || startV < 0 || startU >= mesh.vertexCount() ||
            startV >= mesh.vertexCount())
            return {halfEdge};
        const auto point = [this](int vertex) {
            return mesh.vertices()[static_cast<std::size_t>(vertex)].position;
        };

        // Checks the join at `at` and folds its crossing into the walk's
        // reference. A walk in the opposite direction turns the other way, so
        // the two walks keep separate references.
        const auto gentle = [&point](int from, int at, int to, Vec3& reference,
                                     bool& haveReference) {
            const Vec3 in = point(at) - point(from);
            const Vec3 out = point(to) - point(at);
            const double scale = glm::length(in) * glm::length(out);
            if (scale <= kGeometryEpsilon) return false;
            const double cosine = glm::clamp(glm::dot(in, out) / scale, -1.0, 1.0);
            const double angle = std::acos(cosine);
            if (angle < kCurveMinTurn || angle > kCurveMaxTurn) return false;
            const Vec3 crossing = glm::cross(in, out);
            if (glm::length(crossing) <= kGeometryEpsilon) return false;
            if (!haveReference) {
                reference = crossing;
                haveReference = true;
            } else if (glm::dot(crossing, reference) <= 0.0) {
                return false;
            }
            return true;
        };

        const auto otherEdgeAt = [this](int at, int current, CurveNeighbour* next) {
            const auto& incident = atVertex[static_cast<std::size_t>(at)];
            if (incident.size() != 2) return false;
            for (const CurveNeighbour& candidate : incident) {
                if (candidate.edge == current) continue;
                *next = candidate;
                return true;
            }
            return false;
        };

        std::vector<int> forward{startEdge};
        bool closed = false;
        Vec3 forwardReference(0.0);
        bool haveForwardReference = false;
        {
            int from = startU;
            int at = startV;
            int current = startEdge;
            for (int guard = 0; guard <= mesh.halfEdgeCount(); ++guard) {
                CurveNeighbour next;
                if (!otherEdgeAt(at, current, &next)) break;
                if (!gentle(from, at, next.vertex, forwardReference, haveForwardReference))
                    break;
                if (next.edge == startEdge) {
                    closed = true;
                    break;
                }
                forward.push_back(next.edge);
                from = at;
                at = next.vertex;
                current = next.edge;
            }
        }

        std::vector<int> backward;
        if (!closed) {
            Vec3 backwardReference(0.0);
            bool haveBackwardReference = false;
            int from = startV;
            int at = startU;
            int current = startEdge;
            for (int guard = 0; guard <= mesh.halfEdgeCount(); ++guard) {
                CurveNeighbour next;
                if (!otherEdgeAt(at, current, &next)) break;
                if (!gentle(from, at, next.vertex, backwardReference,
                            haveBackwardReference))
                    break;
                if (next.edge == startEdge) break;
                backward.push_back(next.edge);
                from = at;
                at = next.vertex;
                current = next.edge;
            }
        }

        std::vector<int> result;
        result.reserve(backward.size() + forward.size());
        result.insert(result.end(), backward.rbegin(), backward.rend());
        result.insert(result.end(), forward.begin(), forward.end());
        if (static_cast<int>(result.size()) < kMinCurveEdges) return {halfEdge};
        return result;
    }
};

}  // namespace

std::vector<int> curveEdgeRun(const Mesh& mesh, int halfEdge)
{
    if (halfEdge < 0 || halfEdge >= mesh.halfEdgeCount()) return {};
    const auto& edges = mesh.halfEdges();
    const HalfEdge& picked = edges[static_cast<std::size_t>(halfEdge)];
    if (picked.origin < 0 || picked.next < 0) return {halfEdge};
    if (mesh.isEdgeSmooth(halfEdge)) return {halfEdge};

    // The same walk as CurveGraph::run, but the neighbours of a vertex are
    // read from its own half-edge ring instead of building the whole mesh's
    // adjacency: a single-edge query runs on every hover move, and building
    // the graph for every edge cost milliseconds on a large model.
    const auto& vertices = mesh.vertices();
    const int edgeCount = mesh.halfEdgeCount();
    const int vertexCount = mesh.vertexCount();

    const auto destination = [&](int h) {
        const int next = edges[static_cast<std::size_t>(h)].next;
        return next >= 0 ? edges[static_cast<std::size_t>(next)].origin : -1;
    };

    // Returns false when the half-edge ring does not cover every half-edge
    // leaving the vertex: a vertex where two separate fans meet (two surfaces
    // touching at one point, or a non-manifold edge) needs the full graph walk
    // to match CurveGraph.
    const auto incident = [&](int vertex, std::vector<CurveNeighbour>& list) {
        list.clear();
        if (vertex < 0 || vertex >= vertexCount) return false;
        const int start = vertices[static_cast<std::size_t>(vertex)].halfEdge;
        if (start < 0 || start >= edgeCount) return false;
        const auto add = [&](int h) {
            const int other =
                edges[static_cast<std::size_t>(h)].origin == vertex
                    ? destination(h)
                    : edges[static_cast<std::size_t>(h)].origin;
            if (other < 0 || other >= vertexCount) return;
            for (CurveNeighbour& entry : list) {
                if (entry.vertex == other) {
                    if (h < entry.edge) entry.edge = h;
                    return;
                }
            }
            list.push_back({h, other});
        };
        int h = start;
        int outgoing = 0;
        for (int guard = 0; guard <= edgeCount; ++guard) {
            if (h < 0 || h >= edgeCount) break;
            const HalfEdge& edge = edges[static_cast<std::size_t>(h)];
            if (edge.origin != vertex) break;
            ++outgoing;
            add(h);
            const int prev = edge.prev;
            if (prev >= 0 && prev < edgeCount) add(prev);
            const int twin = prev >= 0 ? edges[static_cast<std::size_t>(prev)].twin : -1;
            if (twin < 0 || twin == start) break;
            h = twin;
        }
        std::size_t keep = 0;
        for (std::size_t i = 0; i < list.size(); ++i) {
            if (list[i].edge >= 0 && !mesh.isEdgeSmooth(list[i].edge))
                list[keep++] = list[i];
        }
        list.resize(keep);
        return outgoing == vertices[static_cast<std::size_t>(vertex)].incidentHalfEdges;
    };

    const int startU = picked.origin;
    const int startV = destination(halfEdge);
    if (startU < 0 || startV < 0 || startU >= vertexCount || startV >= vertexCount)
        return {halfEdge};
    std::vector<CurveNeighbour> aroundStart;
    if (!incident(startU, aroundStart)) return CurveGraph(mesh).run(halfEdge);
    int startEdge = halfEdge;
    bool foundStart = false;
    for (const CurveNeighbour& entry : aroundStart) {
        if (entry.vertex == startV) {
            startEdge = entry.edge;
            foundStart = true;
        }
    }
    if (!foundStart) return {halfEdge};
    const HalfEdge& start = edges[static_cast<std::size_t>(startEdge)];
    if (start.origin < 0 || start.next < 0) return {halfEdge};

    const auto point = [&](int vertex) {
        return vertices[static_cast<std::size_t>(vertex)].position;
    };
    const auto gentle = [&point](int from, int at, int to, Vec3& reference,
                                 bool& haveReference) {
        const Vec3 in = point(at) - point(from);
        const Vec3 out = point(to) - point(at);
        const double scale = glm::length(in) * glm::length(out);
        if (scale <= kGeometryEpsilon) return false;
        const double cosine = glm::clamp(glm::dot(in, out) / scale, -1.0, 1.0);
        const double angle = std::acos(cosine);
        if (angle < kCurveMinTurn || angle > kCurveMaxTurn) return false;
        const Vec3 crossing = glm::cross(in, out);
        if (glm::length(crossing) <= kGeometryEpsilon) return false;
        if (!haveReference) {
            reference = crossing;
            haveReference = true;
        } else if (glm::dot(crossing, reference) <= 0.0) {
            return false;
        }
        return true;
    };
    std::vector<CurveNeighbour> incidentAt;
    bool needsGraph = false;
    const auto otherEdgeAt = [&](int at, int current, CurveNeighbour* next) {
        if (!incident(at, incidentAt)) {
            needsGraph = true;
            return false;
        }
        if (incidentAt.size() != 2) return false;
        for (const CurveNeighbour& candidate : incidentAt) {
            if (candidate.edge == current) continue;
            *next = candidate;
            return true;
        }
        return false;
    };

    const int startUCanonical = start.origin;
    const int startVCanonical = destination(startEdge);
    if (startUCanonical < 0 || startVCanonical < 0) return {halfEdge};

    std::vector<int> forward{startEdge};
    bool closed = false;
    Vec3 forwardReference(0.0);
    bool haveForwardReference = false;
    {
        int from = startUCanonical;
        int at = startVCanonical;
        int current = startEdge;
        for (int guard = 0; guard <= edgeCount; ++guard) {
            CurveNeighbour next;
            if (!otherEdgeAt(at, current, &next)) break;
            if (!gentle(from, at, next.vertex, forwardReference, haveForwardReference)) break;
            if (next.edge == startEdge) {
                closed = true;
                break;
            }
            forward.push_back(next.edge);
            from = at;
            at = next.vertex;
            current = next.edge;
        }
    }

    if (needsGraph) return CurveGraph(mesh).run(halfEdge);

    std::vector<int> backward;
    if (!closed) {
        Vec3 backwardReference(0.0);
        bool haveBackwardReference = false;
        int from = startVCanonical;
        int at = startUCanonical;
        int current = startEdge;
        for (int guard = 0; guard <= edgeCount; ++guard) {
            CurveNeighbour next;
            if (!otherEdgeAt(at, current, &next)) break;
            if (needsGraph) return CurveGraph(mesh).run(halfEdge);
            if (!gentle(from, at, next.vertex, backwardReference, haveBackwardReference)) break;
            if (next.edge == startEdge) break;
            backward.push_back(next.edge);
            from = at;
            at = next.vertex;
            current = next.edge;
        }
    }
    if (needsGraph) return CurveGraph(mesh).run(halfEdge);

    std::vector<int> result;
    result.reserve(backward.size() + forward.size());
    result.insert(result.end(), backward.rbegin(), backward.rend());
    result.insert(result.end(), forward.begin(), forward.end());
    if (static_cast<int>(result.size()) < kMinCurveEdges) return {halfEdge};
    return result;
}

std::vector<int> curveEdgeRunParts(const Mesh& mesh, const std::vector<int>& seeds)
{
    std::vector<int> extra;
    if (seeds.empty()) return extra;
    std::vector<char> seen(static_cast<std::size_t>(mesh.halfEdgeCount()), 0);
    for (int edge : seeds)
        if (edge >= 0 && edge < mesh.halfEdgeCount()) seen[static_cast<std::size_t>(edge)] = 1;
    CurveGraph graph(mesh);
    for (int edge : seeds) {
        if (edge < 0 || edge >= mesh.halfEdgeCount() || mesh.isEdgeSmooth(edge)) continue;
        for (int part : graph.run(edge)) {
            if (part < 0 || part >= mesh.halfEdgeCount() || seen[static_cast<std::size_t>(part)])
                continue;
            seen[static_cast<std::size_t>(part)] = 1;
            extra.push_back(part);
        }
    }
    return extra;
}

bool faceBoundaryIsClosedCurve(const Mesh& mesh, int face)
{
    if (face < 0 || face >= mesh.faceCount() || mesh.faceHasHoles(face)) return false;
    const std::vector<int> loop = mesh.faceLoop(face);
    if (static_cast<int>(loop.size()) < kMinCurveEdges) return false;
    const int start = mesh.faces()[face].halfEdge;
    if (start < 0) return false;
    int halfEdge = start;
    for (std::size_t guard = 0; guard <= loop.size(); ++guard) {
        if (halfEdge < 0 || halfEdge >= mesh.halfEdgeCount()) return false;
        if (mesh.isEdgeSmooth(halfEdge)) return false;
        halfEdge = mesh.halfEdges()[halfEdge].next;
        if (halfEdge == start) break;
        if (guard == loop.size()) return false;
    }
    Vec3 reference(0.0);
    bool haveReference = false;
    const std::size_t count = loop.size();
    for (std::size_t i = 0; i < count; ++i) {
        const int before = loop[(i + count - 1) % count];
        const int at = loop[i];
        const int after = loop[(i + 1) % count];
        for (int vertex : {before, at, after}) {
            if (vertex < 0 || vertex >= mesh.vertexCount()) return false;
        }
        const Vec3 in = mesh.vertices()[at].position - mesh.vertices()[before].position;
        const Vec3 out = mesh.vertices()[after].position - mesh.vertices()[at].position;
        const double scale = glm::length(in) * glm::length(out);
        if (scale <= kGeometryEpsilon) return false;
        const double cosine = glm::clamp(glm::dot(in, out) / scale, -1.0, 1.0);
        const double angle = std::acos(cosine);
        if (angle < kCurveMinTurn || angle > kCurveMaxTurn) return false;
        const Vec3 crossing = glm::cross(in, out);
        if (glm::length(crossing) <= kGeometryEpsilon) return false;
        if (!haveReference) {
            reference = crossing;
            haveReference = true;
        } else if (glm::dot(crossing, reference) <= 0.0) {
            return false;
        }
    }
    return true;
}

InstanceTransform InstanceTransform::translated(const Vec3& offset)
{
    InstanceTransform result;
    result.matrix[3] = offset.x;
    result.matrix[7] = offset.y;
    result.matrix[11] = offset.z;
    return result;
}

InstanceTransform InstanceTransform::compose(const InstanceTransform& outer,
                                             const InstanceTransform& inner)
{
    InstanceTransform result;
    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            result.matrix[row * 4 + column] =
                outer.matrix[row * 4] * inner.matrix[column] +
                outer.matrix[row * 4 + 1] * inner.matrix[4 + column] +
                outer.matrix[row * 4 + 2] * inner.matrix[8 + column];
        }
        result.matrix[row * 4 + 3] = outer.matrix[row * 4] * inner.matrix[3] +
                                     outer.matrix[row * 4 + 1] * inner.matrix[7] +
                                     outer.matrix[row * 4 + 2] * inner.matrix[11] +
                                     outer.matrix[row * 4 + 3];
    }
    return result;
}

Vec3 InstanceTransform::applyPoint(const Vec3& point) const
{
    const auto& m = matrix;
    return Vec3(m[0] * point.x + m[1] * point.y + m[2] * point.z + m[3],
                m[4] * point.x + m[5] * point.y + m[6] * point.z + m[7],
                m[8] * point.x + m[9] * point.y + m[10] * point.z + m[11]);
}

Vec3 InstanceTransform::applyDirection(const Vec3& direction) const
{
    const auto& m = matrix;
    return Vec3(m[0] * direction.x + m[1] * direction.y + m[2] * direction.z,
                m[4] * direction.x + m[5] * direction.y + m[6] * direction.z,
                m[8] * direction.x + m[9] * direction.y + m[10] * direction.z);
}

Vec3 Document::snap(const Vec3& point) const
{
    for (const Vertex& vertex : mesh_.vertices()) {
        if (glm::distance(vertex.position, point) <= kWeldTolerance) return vertex.position;
    }
    return point;
}

bool Document::pointInFace(int face, const Vec3& point) const
{
    const std::vector<std::vector<int>> loops = mesh_.faceLoops(face);
    if (loops.empty() || loops.front().size() < 3) return false;

    const Vec3 normal = mesh_.faceNormal(face);
    const int axis = dominantAxis(normal);
    const Vec3 origin = mesh_.vertices()[loops.front().front()].position;
    if (std::abs(glm::dot(point - origin, normal)) > kOnEdgeTolerance) return false;

    for (std::size_t loopIndex = 0; loopIndex < loops.size(); ++loopIndex) {
        const std::vector<int>& loop = loops[loopIndex];
        std::vector<glm::dvec2> polygon;
        polygon.reserve(loop.size());
        for (int index : loop)
            polygon.push_back(dropAxis(mesh_.vertices()[index].position, axis));

        bool hit = insidePolygon(polygon, dropAxis(point, axis));
        if (!hit) {
            // A point on the boundary is inside: SketchUp lets you draw from an
            // edge. On a hole boundary that means the point is on the edge, not
            // on the face surface.
            for (std::size_t i = 0; i < loop.size(); ++i) {
                const Vec3& a = mesh_.vertices()[loop[i]].position;
                const Vec3& b = mesh_.vertices()[loop[(i + 1) % loop.size()]].position;
                if (distanceToSegment(a, b, point, nullptr) <= kOnEdgeTolerance) {
                    hit = true;
                    break;
                }
            }
        }
        if (!hit) continue;
        return loopIndex == 0;  // outer boundary hits, hole boundary misses
    }
    return false;
}

int Document::boundaryVertexAt(int face, const Vec3& point)
{
    if (face < 0 || face >= mesh_.faceCount()) return -1;

    const int start = mesh_.faces()[face].halfEdge;
    int halfEdge = start;
    for (std::size_t guard = 0; guard <= mesh_.halfEdges().size(); ++guard) {
        const HalfEdge& edge = mesh_.halfEdges()[halfEdge];
        const Vec3 a = mesh_.vertices()[edge.origin].position;
        const Vec3 b = mesh_.vertices()[mesh_.halfEdges()[edge.next].origin].position;

        Vec3 closest;
        if (distanceToSegment(a, b, point, &closest) <= kOnEdgeTolerance) {
            return mesh_.splitEdge(halfEdge, closest);
        }

        halfEdge = edge.next;
        if (halfEdge == start) break;
    }
    return -1;
}

bool Document::cutFace(int face, const Vec3& a, const Vec3& b)
{
    const int vertexA = boundaryVertexAt(face, a);
    if (vertexA < 0) return false;
    const int vertexB = boundaryVertexAt(face, b);
    if (vertexB < 0 || vertexB == vertexA) return false;
    return mesh_.splitFace(face, vertexA, vertexB);
}

SelectionIds Document::selectionIds() const
{
    SelectionIds ids;
    for (int face : selection_.faces) ids.faces.push_back(mesh_.faceId(face));
    for (int edge : selection_.edges) ids.edges.push_back(mesh_.edgeId(edge));
    for (int vertex : selection_.vertices) ids.vertices.push_back(mesh_.vertexId(vertex));
    // Points have no topology to survive: their index is their identity.
    ids.points = selection_.points;
    // The same goes for a drawn line outside any face, a label and a guide.
    ids.segments = selection_.segments;
    ids.texts = selection_.texts;
    ids.guides = selection_.guides;
    ids.dimensions = selection_.dimensions;
    ids.instances = selection_.instances;
    return ids;
}

void Document::reconcileEntities(const SelectionIds& ids)
{
    Selection remapped;
    for (int id : ids.faces) {
        const int face = mesh_.faceIndexById(id);
        if (face >= 0) remapped.faces.push_back(face);
    }
    for (int id : ids.edges) {
        const int edge = mesh_.halfEdgeByEdgeId(id);
        if (edge >= 0) remapped.edges.push_back(edge);
    }
    for (int id : ids.vertices) {
        const int vertex = mesh_.vertexIndexById(id);
        if (vertex >= 0) remapped.vertices.push_back(vertex);
    }
    for (int id : ids.points) {
        if (id >= 0 && id < static_cast<int>(points_.size())) remapped.points.push_back(id);
    }
    for (int id : ids.segments) {
        if (id >= 0 && id < static_cast<int>(looseEdges_.size())) remapped.segments.push_back(id);
    }
    for (int id : ids.guides) {
        if (id >= 0 && id < static_cast<int>(guides_.size())) remapped.guides.push_back(id);
    }
    for (int id : ids.dimensions) {
        if (id >= 0 && id < static_cast<int>(dimensions_.size()))
            remapped.dimensions.push_back(id);
    }
    for (int id : ids.instances) {
        if (componentInstance(id)) remapped.instances.push_back(id);
    }
    selection_ = remapped;

    // Group membership is by face id, so it survives the edit the same way. A
    // face that disappeared leaves its group; a group left with no faces goes.
    for (Group& group : groups_) {
        std::vector<int> remaining;
        for (int id : group.faceIds) {
            if (mesh_.faceIndexById(id) >= 0) remaining.push_back(id);
        }
        group.faceIds = std::move(remaining);
    }
    groups_.erase(std::remove_if(groups_.begin(), groups_.end(),
                                 [](const Group& group) { return group.faceIds.empty(); }),
                  groups_.end());

    for (Component& component : components_) {
        std::vector<int> remaining;
        for (int id : component.faceIds) {
            if (mesh_.faceIndexById(id) >= 0) remaining.push_back(id);
        }
        component.faceIds = std::move(remaining);
    }
    pruneEmptyComponents();
    selection_.instances.erase(
        std::remove_if(selection_.instances.begin(), selection_.instances.end(),
                       [this](int id) { return componentInstance(id) == nullptr; }),
        selection_.instances.end());
}

void Document::dropOrphanComponentInstances()
{
    const auto componentExists = [this](int id) {
        return std::any_of(components_.begin(), components_.end(),
                           [id](const Component& component) { return component.id == id; });
    };
    componentInstances_.erase(
        std::remove_if(componentInstances_.begin(), componentInstances_.end(),
                       [&componentExists](const ComponentInstance& instance) {
                           if (!componentExists(instance.componentId)) return true;
                           return instance.parentId >= 0 && !componentExists(instance.parentId);
                       }),
        componentInstances_.end());
}

bool Document::componentHasChildren(int componentId) const
{
    return std::any_of(componentInstances_.begin(), componentInstances_.end(),
                       [componentId](const ComponentInstance& instance) {
                           return instance.parentId == componentId;
                       });
}

void Document::pruneEmptyComponents()
{
    bool changed = true;
    while (changed) {
        const std::size_t beforeInstances = componentInstances_.size();
        const std::size_t beforeComponents = components_.size();
        dropOrphanComponentInstances();
        components_.erase(
            std::remove_if(components_.begin(), components_.end(),
                           [this](const Component& component) {
                               return component.faceIds.empty() &&
                                      !componentHasChildren(component.id);
                           }),
            components_.end());
        changed = beforeInstances != componentInstances_.size() ||
                  beforeComponents != components_.size();
    }
}

int Document::createGroup(const std::vector<int>& faces, const std::string& name)
{
    std::vector<int> ids;
    for (int face : faces) {
        const int id = mesh_.faceId(face);
        if (id < 0) continue;
        if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    }
    if (ids.empty()) return -1;

    ScopedEdit edit(*this, EditGroups | EditComponents);

    // A face belongs to one group at a time: grouping it again moves it out of
    // the old group rather than leaving it in two.
    const auto claimed = [&ids](int id) {
        return std::find(ids.begin(), ids.end(), id) != ids.end();
    };
    for (Group& existing : groups_) {
        existing.faceIds.erase(
            std::remove_if(existing.faceIds.begin(), existing.faceIds.end(), claimed),
            existing.faceIds.end());
    }
    groups_.erase(std::remove_if(groups_.begin(), groups_.end(),
                                 [](const Group& existing) { return existing.faceIds.empty(); }),
                  groups_.end());
    for (Component& existing : components_) {
        existing.faceIds.erase(
            std::remove_if(existing.faceIds.begin(), existing.faceIds.end(), claimed),
            existing.faceIds.end());
    }
    pruneEmptyComponents();

    Group group;
    group.id = nextGroupId_++;
    const std::string wanted =
        name.empty() ? "Group " + std::to_string(group.id) : name;
    group.name = uniqueCollectionName(wanted, -1, -1);
    group.faceIds = std::move(ids);
    groups_.push_back(std::move(group));
    edit.commit();
    return groups_.back().id;
}

bool Document::renameGroup(int id, const std::string& name)
{
    const auto it = std::find_if(groups_.begin(), groups_.end(),
                                 [id](const Group& group) { return group.id == id; });
    if (it == groups_.end()) return false;

    const std::string cleaned = name.empty() ? "Group " + std::to_string(id) : name;
    const std::string unique = uniqueCollectionName(cleaned, id, -1);
    if (it->name == unique) return false;

    ScopedEdit edit(*this, EditGroups);
    it->name = unique;
    edit.commit();
    return true;
}

bool Document::removeGroup(int id)
{
    const auto it = std::find_if(groups_.begin(), groups_.end(),
                                 [id](const Group& group) { return group.id == id; });
    if (it == groups_.end()) return false;

    ScopedEdit edit(*this, EditGroups);
    groups_.erase(it);
    edit.commit();
    return true;
}

bool Document::makeComponentInstanceUnique(int instanceId)
{
    if (activeComponent_ >= 0) return false;
    const auto instanceIt = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                         [instanceId](const ComponentInstance& instance) {
                                             return instance.id == instanceId;
                                         });
    if (instanceIt == componentInstances_.end() || instanceIt->baseOccurrence) return false;
    const ComponentInstance instance = *instanceIt;
    const bool nested = instance.parentId >= 0;
    const auto componentExists = [this](int id) {
        return std::any_of(components_.begin(), components_.end(),
                           [id](const Component& component) { return component.id == id; });
    };
    if (nested && !componentExists(instance.parentId)) return false;
    const auto sourceIt = std::find_if(components_.begin(), components_.end(),
                                       [&instance](const Component& component) {
                                           return component.id == instance.componentId;
                                       });
    if (sourceIt == components_.end()) return false;
    const Component source = *sourceIt;
    std::vector<ComponentInstance> children;
    for (const ComponentInstance& candidate : componentInstances_) {
        if (candidate.parentId == source.id) children.push_back(candidate);
    }
    if (source.faceIds.empty() && children.empty()) return false;

    // The placement transform maps the source definition's base coordinates
    // into its target frame: world for a top-level placement, the parent
    // definition's base frame for a nested placement. Cloning the faces at
    // that transform puts the unique definition's base geometry in exactly
    // that same frame, so its nested children need the placement composed in
    // front of their own local transforms.
    ScopedEdit edit(*this, EditMesh | EditComponents | EditFaceGrain | EditSelection);
    Mesh copied = mesh_;
    std::map<int, int> vertexMap;
    std::vector<int> newFaces;
    std::vector<std::pair<int, Vec3>> copiedGrain;
    for (int member : source.faceIds) {
        const int face = mesh_.faceIndexById(member);
        if (face < 0) continue;
        std::vector<std::vector<int>> loops = mesh_.faceLoops(face);
        if (loops.empty() || loops.front().size() < 3) continue;
        for (std::vector<int>& loop : loops) {
            for (int& vertex : loop) {
                if (vertex < 0 || vertex >= mesh_.vertexCount()) continue;
                int& duplicate = vertexMap[vertex];
                if (duplicate == 0) {
                    const Vec3 point = instance.transform.applyPoint(
                        mesh_.vertices()[vertex].position);
                    duplicate = copied.addVertex(point) + 1;
                }
                vertex = duplicate - 1;
            }
        }
        const int duplicateFace = copied.addFace(
            loops.front(),
            std::vector<std::vector<int>>(loops.begin() + 1, loops.end()));
        if (duplicateFace < 0) continue;
        if (mesh_.hasFaceColor(face)) copied.setFaceColor(duplicateFace, mesh_.faceColor(face));
        if (mesh_.faceFinish(face) != FaceFinish::Plain)
            copied.setFaceFinish(duplicateFace, mesh_.faceFinish(face));
        Vec3 grain = faceGrainOverride(face);
        if (glm::length(grain) <= kGeometryEpsilon) grain = grainForFace(face);
        if (glm::length(grain) > kGeometryEpsilon) {
            grain = instance.transform.applyDirection(grain);
            if (glm::length(grain) > kGeometryEpsilon) grain = glm::normalize(grain);
        }
        if (glm::length(grain) > kGeometryEpsilon)
            copiedGrain.emplace_back(duplicateFace, grain);
        newFaces.push_back(duplicateFace);
    }
    if (!source.faceIds.empty() && newFaces.empty()) return false;

    if (!newFaces.empty()) {
        mesh_.clear();
        mesh_ = std::move(copied);
        for (const auto& [face, grain] : copiedGrain) {
            const int id = mesh_.faceId(face);
            if (id >= 0) faceGrains_[id] = grain;
        }
    }
    std::vector<int> newFaceIds;
    for (int face : newFaces) {
        const int id = mesh_.faceId(face);
        if (id >= 0) newFaceIds.push_back(id);
    }

    Component created;
    created.id = nextComponentId_++;
    created.name = uniqueCollectionName(source.name + " copy", -1, -1);
    created.faceIds = std::move(newFaceIds);
    const int createdId = created.id;
    components_.push_back(std::move(created));
    componentInstances_.erase(
        std::remove_if(componentInstances_.begin(), componentInstances_.end(),
                       [instanceId](const ComponentInstance& candidate) {
                           return candidate.id == instanceId;
                       }),
        componentInstances_.end());

    const auto addInstance = [&](int componentId, int parentId, const InstanceTransform& transform,
                                 bool baseOccurrence, const std::string& name) {
        ComponentInstance made;
        made.id = nextInstanceId_++;
        made.componentId = componentId;
        made.parentId = parentId;
        made.baseOccurrence = baseOccurrence;
        made.transform = transform;
        made.name = name;
        componentInstances_.push_back(std::move(made));
        return componentInstances_.back().id;
    };

    // The unique definition's base body sits in the target frame, so its
    // nested children carry the placement composed in front of their local
    // transforms. A nested unique definition is the parent's structural base
    // occurrence; a top-level one needs no explicit placement because every
    // definition's base body is part of the shared mesh already.
    if (nested) {
        addInstance(createdId, instance.parentId, InstanceTransform::identity(), true,
                    instance.name);
    }
    std::vector<int> newPlacementIds;
    for (const ComponentInstance& child : children) {
        const InstanceTransform childTransform =
            InstanceTransform::compose(instance.transform, child.transform);
        newPlacementIds.push_back(addInstance(child.componentId, createdId, childTransform,
                                              false, child.name));
    }

    pruneEmptyComponents();
    selection_.clear();
    selection_.faces = newFaces;
    if (newFaces.empty()) selection_.instances = newPlacementIds;
    edit.commit();
    return true;
}

int Document::addScene(const std::string& name, const CameraView& view)
{
    if (!std::isfinite(view.target.x) || !std::isfinite(view.target.y) ||
        !std::isfinite(view.target.z) || !std::isfinite(view.distance) ||
        !std::isfinite(view.yaw) || !std::isfinite(view.pitch) ||
        !std::isfinite(view.orthoHeight))
        return -1;

    ScopedEdit edit(*this, EditScenes);

    Scene scene;
    scene.id = nextSceneId_++;
    scene.view = view;
    scene.hiddenInstances = hiddenComponentInstances();
    const std::string wanted =
        name.empty() ? "Scene " + std::to_string(scene.id) : name;
    const auto taken = [this](const std::string& candidate) {
        for (const Scene& existing : scenes_) {
            if (existing.name.size() != candidate.size()) continue;
            bool same = true;
            for (std::size_t i = 0; i < candidate.size(); ++i) {
                if (std::tolower(static_cast<unsigned char>(existing.name[i])) !=
                    std::tolower(static_cast<unsigned char>(candidate[i]))) {
                    same = false;
                    break;
                }
            }
            if (same) return true;
        }
        return false;
    };
    scene.name = wanted;
    for (int suffix = 2; taken(scene.name); ++suffix)
        scene.name = wanted + " " + std::to_string(suffix);
    scenes_.push_back(std::move(scene));
    edit.commit();
    return scenes_.back().id;
}

bool Document::renameScene(int id, const std::string& name)
{
    const auto it = std::find_if(scenes_.begin(), scenes_.end(),
                                 [id](const Scene& scene) { return scene.id == id; });
    if (it == scenes_.end()) return false;

    const std::string cleaned = name.empty() ? "Scene " + std::to_string(id) : name;
    const auto sameName = [](const std::string& existing, const std::string& candidate) {
        if (existing.size() != candidate.size()) return false;
        for (std::size_t i = 0; i < candidate.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(existing[i])) !=
                std::tolower(static_cast<unsigned char>(candidate[i])))
                return false;
        }
        return true;
    };
    const auto taken = [this, id, &sameName](const std::string& candidate) {
        for (const Scene& existing : scenes_)
            if (existing.id != id && sameName(existing.name, candidate)) return true;
        return false;
    };
    std::string unique = cleaned;
    for (int suffix = 2; taken(unique); ++suffix)
        unique = cleaned + " " + std::to_string(suffix);
    if (it->name == unique) return false;

    ScopedEdit edit(*this, EditScenes);
    it->name = unique;
    edit.commit();
    return true;
}

bool Document::removeScene(int id)
{
    const auto it = std::find_if(scenes_.begin(), scenes_.end(),
                                 [id](const Scene& scene) { return scene.id == id; });
    if (it == scenes_.end()) return false;

    ScopedEdit edit(*this, EditScenes);
    scenes_.erase(it);
    edit.commit();
    return true;
}

const Scene* Document::scene(int id) const
{
    for (const Scene& scene : scenes_)
        if (scene.id == id) return &scene;
    return nullptr;
}

bool Document::isInstanceHidden(int instanceId) const
{
    return std::find(hiddenInstances_.begin(), hiddenInstances_.end(), instanceId) !=
           hiddenInstances_.end();
}

std::vector<int> Document::hiddenComponentInstances() const
{
    std::vector<int> hidden;
    for (int id : hiddenInstances_) {
        const ComponentInstance* instance = componentInstance(id);
        if (instance && !instance->baseOccurrence) hidden.push_back(id);
    }
    return hidden;
}

bool Document::setHiddenInstances(const std::vector<int>& instanceIds)
{
    std::vector<int> normalized;
    for (int id : instanceIds) {
        const ComponentInstance* instance = componentInstance(id);
        if (!instance || instance->baseOccurrence) continue;
        if (std::find(normalized.begin(), normalized.end(), id) == normalized.end())
            normalized.push_back(id);
    }
    if (normalized == hiddenInstances_) return false;

    ScopedEdit edit(*this, EditHidden | EditSelection);
    hiddenInstances_ = std::move(normalized);
    selection_.instances.erase(
        std::remove_if(selection_.instances.begin(), selection_.instances.end(),
                       [this](int id) { return isInstanceHidden(id); }),
        selection_.instances.end());
    edit.commit();
    return true;
}

bool Document::hideComponentInstances(const std::vector<int>& instanceIds)
{
    std::vector<int> combined = hiddenInstances_;
    for (int id : instanceIds) {
        const ComponentInstance* instance = componentInstance(id);
        if (!instance || instance->baseOccurrence) continue;
        if (std::find(combined.begin(), combined.end(), id) == combined.end())
            combined.push_back(id);
    }
    return setHiddenInstances(combined);
}

bool Document::unhideAll()
{
    if (hiddenInstances_.empty()) return false;
    return setHiddenInstances({});
}

std::string Document::uniqueCollectionName(const std::string& wanted, int ignoreGroupId,
                                           int ignoreComponentId) const
{
    const auto sameName = [](const std::string& existing, const std::string& candidate) {
        if (existing.size() != candidate.size()) return false;
        for (std::size_t i = 0; i < candidate.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(existing[i])) !=
                std::tolower(static_cast<unsigned char>(candidate[i])))
                return false;
        }
        return true;
    };

    const auto taken = [this, &sameName, ignoreGroupId,
                        ignoreComponentId](const std::string& candidate) {
        for (const Group& group : groups_) {
            if (group.id == ignoreGroupId) continue;
            if (sameName(group.name, candidate)) return true;
        }
        for (const Component& component : components_) {
            if (component.id == ignoreComponentId) continue;
            if (sameName(component.name, candidate)) return true;
        }
        return false;
    };

    if (!taken(wanted)) return wanted;
    for (int suffix = 2; suffix < 1000; ++suffix) {
        const std::string candidate = wanted + " " + std::to_string(suffix);
        if (!taken(candidate)) return candidate;
    }
    return wanted;
}

int Document::createComponent(const std::vector<int>& faces, const std::string& name)
{
    std::vector<int> ids;
    for (int face : faces) {
        const int id = mesh_.faceId(face);
        if (id < 0) continue;
        if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    }
    if (ids.empty()) return -1;

    ScopedEdit edit(*this, EditGroups | EditComponents);
    const auto claimed = [&ids](int id) {
        return std::find(ids.begin(), ids.end(), id) != ids.end();
    };
    // A component made from a whole board group keeps the board tag and the
    // joint pitch, so board snapping still seats its cut ends.
    bool boardTag = false;
    double jointPitch = 0.0;
    Vec3 grain(0.0);
    for (const Group& existing : groups_) {
        if (existing.faceIds.size() != ids.size()) continue;
        if (!std::all_of(existing.faceIds.begin(), existing.faceIds.end(), claimed)) continue;
        boardTag = existing.isBoard;
        jointPitch = existing.jointPitch;
        grain = existing.grain;
        break;
    }
    for (Group& existing : groups_) {
        existing.faceIds.erase(
            std::remove_if(existing.faceIds.begin(), existing.faceIds.end(), claimed),
            existing.faceIds.end());
    }
    groups_.erase(std::remove_if(groups_.begin(), groups_.end(),
                                 [](const Group& existing) { return existing.faceIds.empty(); }),
                  groups_.end());
    for (Component& existing : components_) {
        existing.faceIds.erase(
            std::remove_if(existing.faceIds.begin(), existing.faceIds.end(), claimed),
            existing.faceIds.end());
    }
    pruneEmptyComponents();

    Component component;
    component.id = nextComponentId_++;
    const std::string wanted =
        name.empty() ? "Component " + std::to_string(component.id) : name;
    component.name = uniqueCollectionName(wanted, -1, -1);
    component.isBoard = boardTag;
    component.jointPitch = jointPitch;
    component.grain = grain;
    component.faceIds = std::move(ids);
    components_.push_back(std::move(component));
    edit.commit();
    return components_.back().id;
}

int Document::createEmptyComponent(const std::string& name)
{
    ScopedEdit edit(*this, EditComponents);
    Component component;
    component.id = nextComponentId_++;
    const std::string wanted =
        name.empty() ? "Component " + std::to_string(component.id) : name;
    component.name = uniqueCollectionName(wanted, -1, -1);
    components_.push_back(std::move(component));
    edit.commit();
    return components_.back().id;
}

bool Document::renameComponent(int id, const std::string& name)
{
    const auto it = std::find_if(components_.begin(), components_.end(),
                                 [id](const Component& component) {
                                     return component.id == id;
                                 });
    if (it == components_.end()) return false;

    const std::string cleaned = name.empty() ? "Component " + std::to_string(id) : name;
    const std::string unique = uniqueCollectionName(cleaned, -1, id);
    if (it->name == unique) return false;
    ScopedEdit edit(*this, EditComponents);
    it->name = unique;
    edit.commit();
    return true;
}

bool Document::removeComponent(int id)
{
    const auto it = std::find_if(components_.begin(), components_.end(),
                                 [id](const Component& component) {
                                     return component.id == id;
                                 });
    if (it == components_.end()) return false;
    ScopedEdit edit(*this, EditComponents);
    components_.erase(it);
    pruneEmptyComponents();
    edit.commit();
    return true;
}

int Document::addComponentInstance(int componentId, const InstanceTransform& transform)
{
    const bool known = std::any_of(components_.begin(), components_.end(),
                                   [componentId](const Component& component) {
                                       return component.id == componentId;
                                   });
    if (!known || !validInstanceTransform(transform)) return -1;

    ScopedEdit edit(*this, EditComponents);
    ComponentInstance instance;
    instance.id = nextInstanceId_++;
    instance.componentId = componentId;
    instance.transform = transform;
    componentInstances_.push_back(instance);
    edit.commit();
    return instance.id;
}

int Document::addComponentInstance(int componentId, const Vec3& offset)
{
    return addComponentInstance(componentId, InstanceTransform::translated(offset));
}

int Document::addNestedComponentInstance(int parentId, int componentId,
                                         const InstanceTransform& transform,
                                         bool baseOccurrence)
{
    const auto exists = [this](int id) {
        return std::any_of(components_.begin(), components_.end(),
                           [id](const Component& component) { return component.id == id; });
    };
    if (!exists(parentId) || !exists(componentId) || parentId == componentId ||
        !validInstanceTransform(transform))
        return -1;
    // The base occurrence's geometry already sits at the parent's base
    // coordinates, so a non-identity transform would draw a second, different
    // occurrence than the shared mesh represents.
    if (baseOccurrence && transform != InstanceTransform::identity()) return -1;
    if (baseOccurrence) {
        const bool alreadyHasBase = std::any_of(
            componentInstances_.begin(), componentInstances_.end(),
            [componentId](const ComponentInstance& instance) {
                return instance.componentId == componentId && instance.baseOccurrence;
            });
        if (alreadyHasBase) return -1;
    }

    // Adding parent -> child closes a cycle when child already reaches parent
    // through nested placements.
    std::set<int> visited;
    std::function<bool(int)> reachesParent = [&](int current) {
        if (current == parentId) return true;
        if (!visited.insert(current).second) return false;
        for (const ComponentInstance& instance : componentInstances_) {
            if (instance.parentId != current) continue;
            if (reachesParent(instance.componentId)) return true;
        }
        return false;
    };
    if (reachesParent(componentId)) return -1;

    ScopedEdit edit(*this, EditComponents);
    ComponentInstance instance;
    instance.id = nextInstanceId_++;
    instance.componentId = componentId;
    instance.parentId = parentId;
    instance.baseOccurrence = baseOccurrence;
    instance.transform = transform;
    componentInstances_.push_back(instance);
    edit.commit();
    return instance.id;
}

bool Document::hasNestedComponentInstances() const
{
    return std::any_of(componentInstances_.begin(), componentInstances_.end(),
                       [](const ComponentInstance& instance) {
                           return instance.parentId >= 0;
                       });
}

bool Document::setComponentInstanceTransform(int instanceId, const InstanceTransform& transform)
{
    if (!validInstanceTransform(transform)) return false;
    const auto it = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                 [instanceId](const ComponentInstance& instance) {
                                     return instance.id == instanceId;
                                 });
    if (it == componentInstances_.end() || it->baseOccurrence ||
        it->transform == transform)
        return false;

    ScopedEdit edit(*this, EditComponents);
    it->transform = transform;
    edit.commit();
    return true;
}

bool Document::renameComponentInstance(int instanceId, const std::string& name)
{
    const auto it = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                 [instanceId](const ComponentInstance& instance) {
                                     return instance.id == instanceId;
                                 });
    if (it == componentInstances_.end() || it->name == name) return false;

    ScopedEdit edit(*this, EditComponents);
    it->name = name;
    edit.commit();
    return true;
}

bool Document::transformComponentInstances(const std::vector<int>& instanceIds,
                                           const InstanceTransform& worldTransform)
{
    WB_PROFILE_SCOPE("Document::transformComponentInstances");
    if (!validInstanceTransform(worldTransform) || instanceIds.empty()) return false;

    ScopedEdit edit(*this, EditComponents);
    bool changed = false;
    for (int id : instanceIds) {
        const auto it = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                     [id](const ComponentInstance& instance) {
                                         return instance.id == id;
                                     });
        if (it == componentInstances_.end() || it->baseOccurrence) continue;
        const InstanceTransform next =
            InstanceTransform::compose(worldTransform, it->transform);
        if (!validInstanceTransform(next) || next == it->transform) continue;
        it->transform = next;
        changed = true;
    }
    if (!changed) {
        edit.abort();
        return false;
    }
    edit.commit();
    return true;
}

const ComponentInstance* Document::componentInstance(int instanceId) const
{
    const auto it = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                 [instanceId](const ComponentInstance& instance) {
                                     return instance.id == instanceId;
                                 });
    return it == componentInstances_.end() ? nullptr : &*it;
}

bool Document::removeComponentInstance(int instanceId)
{
    const auto it = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                 [instanceId](const ComponentInstance& instance) {
                                     return instance.id == instanceId;
                                 });
    if (it == componentInstances_.end() || it->baseOccurrence) return false;

    ScopedEdit edit(*this, EditComponents);
    componentInstances_.erase(it);
    pruneEmptyComponents();
    edit.commit();
    return true;
}

bool Document::explodeComponentInstance(int instanceId)
{
    if (activeComponent_ >= 0) return false;
    const auto instanceIt = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                         [instanceId](const ComponentInstance& instance) {
                                             return instance.id == instanceId;
                                         });
    if (instanceIt == componentInstances_.end()) return false;
    const ComponentInstance instance = *instanceIt;
    // The base occurrence is structural: its definition's faces already sit at
    // that position in the shared mesh.
    if (instance.baseOccurrence) return false;
    const bool knownComponent =
        std::any_of(components_.begin(), components_.end(),
                    [&instance](const Component& component) {
                        return component.id == instance.componentId;
                    });
    if (!knownComponent) return false;

    // Face membership and smoothed source edges are read once, before the mesh
    // starts growing. Every occurrence in the placed subtree contributes its own
    // independent loose copy.
    std::vector<int> faceComponent(static_cast<std::size_t>(mesh_.faceCount()), -1);
    for (const Component& component : components_) {
        for (int member : component.faceIds) {
            const int face = mesh_.faceIndexById(member);
            if (face >= 0 && face < mesh_.faceCount())
                faceComponent[static_cast<std::size_t>(face)] = component.id;
        }
    }
    std::map<int, std::set<std::pair<int, int>>> smoothByComponent;
    const std::vector<HalfEdge>& halfEdges = mesh_.halfEdges();
    for (int h = 0; h < mesh_.halfEdgeCount(); ++h) {
        const HalfEdge& edge = halfEdges[static_cast<std::size_t>(h)];
        if (edge.face < 0 || edge.face >= mesh_.faceCount() || edge.next < 0 ||
            !mesh_.isEdgeSmooth(h))
            continue;
        const int component = faceComponent[static_cast<std::size_t>(edge.face)];
        if (component < 0) continue;
        const int other = halfEdges[static_cast<std::size_t>(edge.next)].origin;
        if (edge.origin < 0 || other < 0) continue;
        smoothByComponent[component].insert(std::minmax(edge.origin, other));
    }

    struct SourceFace {
        std::vector<int> outer;
        std::vector<std::vector<int>> holes;
        bool hasColor = false;
        Vec3 color{1.0};
        FaceFinish finish = FaceFinish::Plain;
        Vec3 grain{0.0};
    };
    struct Occurrence {
        InstanceTransform world;
        bool mirrored = false;
        std::vector<SourceFace> faces;
        std::vector<std::pair<int, int>> smoothPairs;
    };

    std::vector<Occurrence> occurrences;
    bool anyFaces = false;
    forEachComponentOccurrence(
        *this, instance.componentId, instance.transform,
        [&](const Component& component, const InstanceTransform& world) {
            Occurrence occurrence;
            occurrence.world = world;
            const auto& matrix = world.matrix;
            const double determinant =
                matrix[0] * (matrix[5] * matrix[10] - matrix[6] * matrix[9]) -
                matrix[1] * (matrix[4] * matrix[10] - matrix[6] * matrix[8]) +
                matrix[2] * (matrix[4] * matrix[9] - matrix[5] * matrix[8]);
            occurrence.mirrored = determinant < 0.0;

            for (int member : component.faceIds) {
                const int face = mesh_.faceIndexById(member);
                if (face < 0 || face >= mesh_.faceCount()) continue;
                const std::vector<std::vector<int>> loops = mesh_.faceLoops(face);
                if (loops.empty() || loops.front().size() < 3) continue;

                SourceFace source;
                source.outer = loops.front();
                source.holes.assign(loops.begin() + 1, loops.end());
                source.hasColor = mesh_.hasFaceColor(face);
                if (source.hasColor) source.color = mesh_.faceColor(face);
                source.finish = mesh_.faceFinish(face);
                Vec3 grain = faceGrainOverride(face);
                if (glm::length(grain) <= kGeometryEpsilon) grain = grainForFace(face);
                if (glm::length(grain) > kGeometryEpsilon) {
                    grain = world.applyDirection(grain);
                    if (glm::length(grain) > kGeometryEpsilon) grain = glm::normalize(grain);
                }
                source.grain = grain;
                occurrence.faces.push_back(std::move(source));
            }
            const auto smooth = smoothByComponent.find(component.id);
            if (smooth != smoothByComponent.end()) {
                occurrence.smoothPairs.assign(smooth->second.begin(), smooth->second.end());
            }
            anyFaces = anyFaces || !occurrence.faces.empty();
            occurrences.push_back(std::move(occurrence));
        });
    if (!anyFaces) return false;

    ScopedEdit edit(*this, EditMesh | EditComponents | EditFaceGrain | EditSelection);
    std::vector<std::map<int, int>> materialized(occurrences.size());
    std::vector<int> newFaces;
    for (std::size_t occurrenceIndex = 0; occurrenceIndex < occurrences.size();
         ++occurrenceIndex) {
        const Occurrence& occurrence = occurrences[occurrenceIndex];
        std::map<int, int>& mapped = materialized[occurrenceIndex];
        const auto mappedVertex = [this, &mapped, &occurrence](int source) {
            const auto existing = mapped.find(source);
            if (existing != mapped.end()) return existing->second;
            const Vec3 point =
                occurrence.world.applyPoint(mesh_.vertices()[source].position);
            const int added = mesh_.addVertex(point);
            mapped.emplace(source, added);
            return added;
        };
        const auto mappedLoop = [&mappedVertex, &occurrence](const std::vector<int>& loop) {
            std::vector<int> result;
            result.reserve(loop.size());
            for (int vertex : loop) result.push_back(mappedVertex(vertex));
            if (occurrence.mirrored) std::reverse(result.begin(), result.end());
            return result;
        };

        for (const SourceFace& source : occurrence.faces) {
            const std::vector<int> outer = mappedLoop(source.outer);
            std::vector<std::vector<int>> holes;
            holes.reserve(source.holes.size());
            for (const std::vector<int>& hole : source.holes) holes.push_back(mappedLoop(hole));
            int face = mesh_.addFace(outer, holes);
            if (face < 0) face = mesh_.addFaceImpl(outer, holes, true);
            if (face < 0) continue;

            if (source.hasColor) mesh_.setFaceColor(face, source.color);
            if (source.finish != FaceFinish::Plain) mesh_.setFaceFinish(face, source.finish);
            if (glm::length(source.grain) > kGeometryEpsilon) {
                const int id = mesh_.faceId(face);
                if (id >= 0) faceGrains_[id] = source.grain;
            }
            newFaces.push_back(face);
        }

        for (const auto& [a, b] : occurrence.smoothPairs) {
            const auto mappedA = mapped.find(a);
            const auto mappedB = mapped.find(b);
            if (mappedA == mapped.end() || mappedB == mapped.end()) continue;
            mesh_.setEdgeSmoothBetween(mappedA->second, mappedB->second, true);
        }
    }
    if (newFaces.empty()) {
        edit.abort();
        return false;
    }

    componentInstances_.erase(instanceIt);
    pruneEmptyComponents();
    selection_.clear();
    selection_.faces = std::move(newFaces);
    edit.commit();
    return true;
}

int Document::componentInstanceCount(int componentId) const
{
    const bool known = std::any_of(components_.begin(), components_.end(),
                                   [componentId](const Component& component) {
                                       return component.id == componentId;
                                   });
    if (!known) return 0;
    int count = 1;  // the definition's own faces in the mesh are the base placement
    for (const ComponentInstance& instance : componentInstances_)
        if (instance.componentId == componentId && !instance.baseOccurrence) ++count;
    return count;
}

std::vector<int> Document::componentFaces(int id) const
{
    std::vector<int> indices;
    for (const Component& component : components_) {
        if (component.id != id) continue;
        for (int member : component.faceIds) {
            const int index = mesh_.faceIndexById(member);
            if (index >= 0) indices.push_back(index);
        }
        break;
    }
    return indices;
}

int Document::componentIdForFace(int face) const
{
    const int id = mesh_.faceId(face);
    if (id < 0) return -1;
    for (const Component& component : components_) {
        if (std::find(component.faceIds.begin(), component.faceIds.end(), id) !=
            component.faceIds.end())
            return component.id;
    }
    return -1;
}

std::string Document::componentName(int id) const
{
    for (const Component& component : components_) {
        if (component.id == id) return component.name;
    }
    return std::string();
}

std::vector<int> Document::groupFacesForFace(int face) const
{
    std::vector<int> indices;
    const int id = mesh_.faceId(face);
    if (id < 0) return indices;

    for (const Group& group : groups_) {
        if (std::find(group.faceIds.begin(), group.faceIds.end(), id) == group.faceIds.end())
            continue;
        for (int member : group.faceIds) {
            const int index = mesh_.faceIndexById(member);
            if (index >= 0) indices.push_back(index);
        }
        break;
    }
    if (!indices.empty()) return indices;
    for (const Component& component : components_) {
        if (std::find(component.faceIds.begin(), component.faceIds.end(), id) ==
            component.faceIds.end())
            continue;
        for (int member : component.faceIds) {
            const int index = mesh_.faceIndexById(member);
            if (index >= 0) indices.push_back(index);
        }
        break;
    }
    return indices;
}

bool Document::faceIsGrouped(int face) const
{
    const int id = mesh_.faceId(face);
    if (id < 0) return false;
    for (const Group& group : groups_) {
        if (std::find(group.faceIds.begin(), group.faceIds.end(), id) != group.faceIds.end())
            return true;
    }
    for (const Component& component : components_) {
        if (std::find(component.faceIds.begin(), component.faceIds.end(), id) !=
            component.faceIds.end())
            return true;
    }
    return false;
}

int Document::groupIdForFace(int face) const
{
    const int id = mesh_.faceId(face);
    if (id < 0) return -1;
    for (const Group& group : groups_) {
        if (std::find(group.faceIds.begin(), group.faceIds.end(), id) != group.faceIds.end())
            return group.id;
    }
    return -1;
}

bool Document::setCollectionGrain(std::vector<Group>& collections, int id,
                                  const Vec3& direction)
{
    // A direction too short to point anywhere is the same as not having one.
    const double length = glm::length(direction);
    if (!std::isfinite(length)) return false;
    const Vec3 wanted = length > kGeometryEpsilon ? direction / length : Vec3(0.0);

    auto it = std::find_if(collections.begin(), collections.end(),
                           [id](const Group& collection) { return collection.id == id; });
    if (it == collections.end() || it->grain == wanted) return false;

    ScopedEdit edit(*this, EditGroups | EditComponents);
    it->grain = wanted;
    edit.commit();
    return true;
}

bool Document::setGroupGrain(int id, const Vec3& direction)
{
    return setCollectionGrain(groups_, id, direction);
}

bool Document::setGroupJointPitch(int id, double pitch)
{
    if (!std::isfinite(pitch) || pitch < 0.0) return false;
    auto it = std::find_if(groups_.begin(), groups_.end(),
                           [id](const Group& group) { return group.id == id; });
    if (it == groups_.end()) return false;
    const double wanted = pitch > kGeometryEpsilon ? pitch : 0.0;
    if (std::abs(it->jointPitch - wanted) <= kGeometryEpsilon) return false;
    ScopedEdit edit(*this, EditGroups);
    it->jointPitch = wanted;
    edit.commit();
    return true;
}

bool Document::setGroupBoardTag(int id, bool isBoard)
{
    auto it = std::find_if(groups_.begin(), groups_.end(),
                           [id](const Group& group) { return group.id == id; });
    if (it == groups_.end() || it->isBoard == isBoard) return false;
    ScopedEdit edit(*this, EditGroups);
    it->isBoard = isBoard;
    edit.commit();
    return true;
}

bool Document::setComponentGrain(int id, const Vec3& direction)
{
    return setCollectionGrain(components_, id, direction);
}

Vec3 Document::grainForFace(int face) const
{
    const int id = mesh_.faceId(face);
    if (id < 0) return Vec3(0.0);
    const auto find = [id](const std::vector<Group>& collections) {
        for (const Group& collection : collections) {
            if (std::find(collection.faceIds.begin(), collection.faceIds.end(), id) !=
                collection.faceIds.end())
                return collection.grain;
        }
        return Vec3(0.0);
    };
    const Vec3 grain = find(groups_);
    return glm::length(grain) > kGeometryEpsilon ? grain : find(components_);
}

bool Document::setFaceGrains(const std::vector<int>& faces, const Vec3& direction)
{
    const double length = glm::length(direction);
    if (!std::isfinite(length)) return false;
    const Vec3 wanted = length > kGeometryEpsilon ? direction / length : Vec3(0.0);

    std::vector<int> ids;
    for (int face : faces) {
        const int id = mesh_.faceId(face);
        if (id >= 0 && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    }
    if (ids.empty()) return false;

    const auto current = [this](int id) {
        const auto it = faceGrains_.find(id);
        return it == faceGrains_.end() ? Vec3(0.0) : it->second;
    };
    bool changed = false;
    for (int id : ids) {
        if (!(current(id) == wanted)) {
            changed = true;
            break;
        }
    }
    if (!changed) return false;

    ScopedEdit edit(*this, EditFaceGrain);
    for (int id : ids) {
        if (glm::length(wanted) <= kGeometryEpsilon)
            faceGrains_.erase(id);
        else
            faceGrains_[id] = wanted;
    }
    edit.commit();
    return true;
}

bool Document::setFaceGrain(int face, const Vec3& direction)
{
    return setFaceGrains({face}, direction);
}

Vec3 Document::faceGrainOverride(int face) const
{
    const int id = mesh_.faceId(face);
    if (id < 0) return Vec3(0.0);
    const auto it = faceGrains_.find(id);
    return it == faceGrains_.end() ? Vec3(0.0) : it->second;
}

std::vector<Vec3> Document::faceGrainAxes() const
{
    std::vector<Vec3> axes(static_cast<std::size_t>(mesh_.faceCount()), Vec3(0.0));
    if (axes.empty()) return axes;

    const auto apply = [this, &axes](const std::vector<Group>& collections) {
        for (const Group& collection : collections) {
            if (glm::length(collection.grain) <= kGeometryEpsilon) continue;
            for (int member : collection.faceIds) {
                const int face = mesh_.faceIndexById(member);
                if (face >= 0) axes[static_cast<std::size_t>(face)] = collection.grain;
            }
        }
    };
    // A component is a group by another name, and a face belongs to one or the
    // other, so the order they are applied in cannot matter.
    apply(groups_);
    apply(components_);
    // A direction stored on the face itself wins over its object's direction.
    for (const auto& [id, grain] : faceGrains_) {
        if (glm::length(grain) <= kGeometryEpsilon) continue;
        const int face = mesh_.faceIndexById(id);
        if (face >= 0) axes[static_cast<std::size_t>(face)] = grain;
    }
    return axes;
}

namespace {

/// Area of a closed planar loop, by Newell. Used only to tell a shape that
/// covers a face exactly from one that merely runs along its boundary.
double loopArea(const std::vector<Vec3>& points)
{
    Vec3 sum(0.0);
    for (std::size_t i = 0; i < points.size(); ++i) {
        const Vec3& a = points[i];
        const Vec3& b = points[(i + 1) % points.size()];
        sum += glm::cross(a, b);
    }
    return 0.5 * glm::length(sum);
}

/// Draws a shape that surrounds existing coplanar face(s), with no larger face
/// behind it (a bigger circle around a smaller circle on the ground). The
/// space between the shape and those faces becomes one ring face whose outer
/// boundary is the shape and whose openings are the outlines of the enclosed
/// faces. The enclosed faces stay where they are. Returns false when the shape
/// does not fit that case or would overlap other geometry.
bool addFaceEnclosingCoplanarFaces(Mesh& mesh, const std::vector<Vec3>& polygon)
{
    if (polygon.size() < 3) return false;
    Vec3 normal(0.0);
    const Vec3& base = polygon.front();
    for (std::size_t i = 1; i + 1 < polygon.size(); ++i)
        normal += glm::cross(polygon[i] - base, polygon[i + 1] - base);
    if (glm::length(normal) <= kGeometryEpsilon) return false;
    normal = glm::normalize(normal);

    const int axis = dominantAxis(normal);
    std::vector<glm::dvec2> outer2;
    outer2.reserve(polygon.size());
    for (const Vec3& point : polygon) outer2.push_back(dropAxis(point, axis));

    const auto loopInside = [&](const std::vector<int>& loop) {
        for (int vertex : loop) {
            const glm::dvec2 point = dropAxis(mesh.vertices()[vertex].position, axis);
            if (!insidePolygon(outer2, point) || pointOnPolygonBoundary(outer2, point, 1e-9))
                return false;
        }
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const glm::dvec2 a = dropAxis(mesh.vertices()[loop[i]].position, axis);
            const glm::dvec2 b = dropAxis(mesh.vertices()[loop[(i + 1) % loop.size()]].position,
                                          axis);
            for (std::size_t j = 0; j < outer2.size(); ++j) {
                if (segmentsTouch2(a, b, outer2[j], outer2[(j + 1) % outer2.size()]))
                    return false;
            }
        }
        return true;
    };

    std::vector<int> enclosed;
    for (int face : candidateFacesForPolygon(mesh, polygon)) {
        const Vec3 faceNormal = mesh.faceNormal(face);
        if (glm::dot(faceNormal, normal) < 1.0 - 1e-6) continue;
        const int start = mesh.faces()[face].halfEdge;
        if (start < 0) continue;
        const int originVertex = mesh.halfEdges()[start].origin;
        if (originVertex < 0) continue;
        const Vec3 origin = mesh.vertices()[originVertex].position;
        bool coplanar = true;
        for (const Vec3& point : polygon) {
            if (std::abs(glm::dot(point - origin, faceNormal)) > 1e-7) {
                coplanar = false;
                break;
            }
        }
        if (!coplanar) continue;

        const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
        bool inside = !loops.empty();
        for (const std::vector<int>& loop : loops) {
            if (!loopInside(loop)) {
                inside = false;
                break;
            }
        }
        if (inside) {
            if (mesh.faceHasHoles(face)) return false;
            enclosed.push_back(face);
            continue;
        }

        // A coplanar face that is not enclosed must stay clear of the new shape.
        for (const std::vector<int>& loop : loops) {
            std::vector<glm::dvec2> flat;
            flat.reserve(loop.size());
            for (int vertex : loop) flat.push_back(dropAxis(mesh.vertices()[vertex].position, axis));
            for (const glm::dvec2& point : flat) {
                if (insidePolygon(outer2, point) && !pointOnPolygonBoundary(outer2, point, 1e-9))
                    return false;
            }
            for (std::size_t i = 0; i < flat.size(); ++i) {
                for (std::size_t j = 0; j < outer2.size(); ++j) {
                    if (segmentsTouch2(flat[i], flat[(i + 1) % flat.size()], outer2[j],
                                       outer2[(j + 1) % outer2.size()]))
                        return false;
                }
            }
            for (const glm::dvec2& point : outer2) {
                if (insidePolygon(flat, point) && !pointOnPolygonBoundary(flat, point, 1e-9))
                    return false;
            }
        }
    }
    if (enclosed.empty()) return false;

    // The outline of the enclosed faces is the edge loop left after their shared
    // interior seams cancel out. A circle split into two half disks by a line
    // therefore gives back the one circle.
    std::map<std::pair<int, int>, int> directed;
    for (int face : enclosed) {
        for (const std::vector<int>& loop : mesh.faceLoops(face)) {
            for (std::size_t i = 0; i < loop.size(); ++i) {
                const int a = loop[i];
                const int b = loop[(i + 1) % loop.size()];
                auto reverse = directed.find({b, a});
                if (reverse != directed.end() && reverse->second > 0) {
                    if (--reverse->second == 0) directed.erase(reverse);
                } else {
                    ++directed[{a, b}];
                }
            }
        }
    }
    if (directed.empty()) return false;

    std::map<int, int> next;
    for (const auto& [edge, count] : directed) {
        if (count != 1 || next.count(edge.first) != 0) return false;
        next[edge.first] = edge.second;
    }
    std::set<int> visited;
    std::vector<std::vector<Vec3>> holes;
    for (const auto& [startVertex, unused] : next) {
        (void)unused;
        if (visited.count(startVertex) != 0) continue;
        std::vector<int> loop;
        int current = startVertex;
        for (std::size_t guard = 0; guard <= next.size(); ++guard) {
            if (!loop.empty() && current == startVertex) break;
            if (visited.count(current) != 0) return false;
            visited.insert(current);
            loop.push_back(current);
            const auto it = next.find(current);
            if (it == next.end()) return false;
            current = it->second;
        }
        if (current != startVertex || loop.size() < 3) return false;
        std::vector<Vec3> points;
        points.reserve(loop.size());
        for (int vertex : loop) points.push_back(mesh.vertices()[vertex].position);
        holes.push_back(std::move(points));
    }
    if (visited.size() != next.size()) return false;

    std::vector<Vec3> outer = polygon;
    if (glm::dot(mesh.faceNormal(enclosed.front()), normal) < 0.0)
        std::reverse(outer.begin(), outer.end());
    // Around a solid's end cap the enclosed rim already carries the side walls,
    // so the new ring shares that rim as a third face, like an overhanging flap.
    return mesh.addFaceWelded(outer, holes, true) >= 0;
}

}  // namespace

bool Document::addFaceInternal(const std::vector<Vec3>& polygon)
{
    WB_PROFILE_SCOPE("Document::addFaceInternal");
    std::vector<Vec3> cleaned;
    cleaned.reserve(polygon.size());
    for (const Vec3& point : polygon) {
        if (cleaned.empty() || glm::distance(cleaned.back(), point) > kWeldTolerance)
            cleaned.push_back(point);
    }
    while (cleaned.size() > 1 && glm::distance(cleaned.front(), cleaned.back()) <= kWeldTolerance)
        cleaned.pop_back();
    if (cleaned.size() < 3) return false;

    // A corner splits the edge it lands on, the way a line's endpoint does. The
    // face then shares a vertex with the geometry around it; without that the
    // corner is a T-junction sitting in the middle of an edge, and the regions
    // beside the new face cannot close into loops through it.
    for (const Vec3& point : cleaned) splitEdgeUnderPoint(point);

    // A shape drawn inside another coplanar face must not stack a second face
    // on the same plane. Split the containing face into a ring around the new
    // face instead; that keeps the plane covered exactly once and gives the
    // inner shape real edges to select and push/pull.
    int container = containingFaceForPolygon(mesh_, cleaned);
    if (container < 0 && cleaned.size() <= 4) {
        // A four-sided shape drawn across a seam between coplanar faces (a
        // recess mouth or a groove) still covers the area as one region: absorb
        // the seam inside it instead of leaving one piece per face stacked
        // along the old edge. Curved shapes keep the seam so a line through a
        // circle stays visible and splits the circle.
        std::vector<int> spanned;
        for (int face : candidateFacesForPolygon(mesh_, cleaned)) {
            if (faceInteriorOverlapsPolygon(mesh_, face, cleaned)) spanned.push_back(face);
        }
        if (spanned.size() > 1 && mesh_.mergeCoplanarFaces(spanned) > 0)
            container = containingFaceForPolygon(mesh_, cleaned);
    }
    if (container >= 0) {
        if (mesh_.splitFaceByInnerLoop(container, cleaned) >= 0) return true;
        // The shape is the face's own boundary: drawing a rectangle over a face
        // asks for what is already there. That is not a failure and needs no
        // edit, so it is reported as done with the mesh untouched.
        std::vector<Vec3> loopPoints;
        for (int vertex : mesh_.faceLoop(container))
            loopPoints.push_back(mesh_.vertices()[vertex].position);
        const double faceArea = loopArea(loopPoints);
        if (faceArea > 0.0 &&
            std::abs(loopArea(cleaned) - faceArea) <= 1e-6 * std::max(1.0, faceArea))
            return true;
    }

    // A shape drawn around an opening of a coplanar face - a bigger circle
    // around a smaller circle already on a box face - becomes that face's new
    // opening, with the enclosed geometry kept and a ring face around it.
    for (int face : candidateFacesForPolygon(mesh_, cleaned)) {
        if (!mesh_.faceHasHoles(face)) continue;
        if (mesh_.splitFaceByEnclosingLoop(face, cleaned) >= 0) return true;
    }

    // With no larger face behind it, the shape surrounds existing coplanar
    // faces on its own: a bigger circle around a smaller circle on the ground
    // becomes a ring face with the small circle as its opening.
    if (addFaceEnclosingCoplanarFaces(mesh_, cleaned)) return true;

    // A shape crossing a face boundary is not a stack of two coplanar faces:
    // split the face along the shape so its footprint becomes real edges, and
    // cover only the union. More than one coplanar face can be crossed, so
    // repeat until no untouched face overlaps the shape. This is also the path
    // a groove or a half lap needs: its loop shares an edge with the board it
    // is cut into, so it is neither strictly inside that face nor a face of its
    // own, and trying only those two used to leave the drawn loop as loose
    // lines with nothing filled.
    const std::size_t facesBefore = mesh_.faceCount();
    const std::size_t verticesBefore = mesh_.vertexCount();
    bool split = false;
    int untouched = -1;
    for (int pass = 0; pass < 16; ++pass) {
        const int overlapping = overlappingFaceForPolygon(mesh_, cleaned);
        if (overlapping < 0) break;
        untouched = overlapping;
        if (mesh_.splitFaceByPolygon(overlapping, cleaned) < 0) break;
        split = true;
    }
    // An overlapping face the split left alone, with the shape's own area, is the
    // shape: a rectangle drawn over a face asks for what is already there.
    if (untouched >= 0 && !split) {
        std::vector<Vec3> loopPoints;
        for (int vertex : mesh_.faceLoop(untouched))
            loopPoints.push_back(mesh_.vertices()[vertex].position);
        const double faceArea = loopArea(loopPoints);
        if (faceArea > 0.0 &&
            std::abs(loopArea(cleaned) - faceArea) <= 1e-6 * std::max(1.0, faceArea))
            return true;
    }
    // A shape beside a face shares an edge with it, which the overlap test reads
    // as an overlap, but splitting that face adds nothing. Reporting success
    // there lost the shape silently: the rectangle tool saw a face added, the
    // document did not change, and nothing appeared. Only a split that changed
    // the mesh counts; otherwise the shape is added as its own face below.
    if (split && (static_cast<std::size_t>(mesh_.faceCount()) != facesBefore ||
                  static_cast<std::size_t>(mesh_.vertexCount()) != verticesBefore))
        return true;

    // The split path could not build the union (for example a shape touching a
    // recess rim, which would need a third face on that edge). Adding the shape
    // as its own face then would overlap the coplanar face rather than join it,
    // so a shape that shares interior area with that face is refused instead.
    if (untouched >= 0 && faceInteriorOverlapsPolygon(mesh_, untouched, cleaned)) return false;

    const int added = mesh_.addFaceWelded(cleaned);
    if (added >= 0) {
        fillLoopsBeside(added);
        return true;
    }

    // The loop can be wound against the geometry it meets. The rim of a deleted
    // face hands the new face its edges the other way round, so a rectangle
    // drawn into the gap was refused while the same figure traced with two
    // lines filled it — the loop the lines close runs the other way. The face
    // the user asked for is the same either way, so the opposite winding is
    // tried before refusing.
    std::vector<Vec3> reversed(cleaned.rbegin(), cleaned.rend());
    const int reversedFace = mesh_.addFaceWelded(reversed);
    if (reversedFace >= 0) {
        fillLoopsBeside(reversedFace);
        return true;
    }

    // A shape drawn exactly over an opening in a coplanar face fills it. The
    // rim already carries that face on one side and the walls behind the
    // opening on the other, so no third face can be welded on; the opening
    // itself has to go. Without this, patching a recess or a doorway cut by a
    // plain push/pull was refused and the model stayed as it was.
    const OpeningMatch opening = openingForPolygon(mesh_, cleaned);
    if (opening.face >= 0 && mesh_.fillOpening(opening.face, opening.hole) >= 0) return true;

    // Last, when every way of adding the shape has failed: a shape that is
    // exactly an existing face asks for what is already there. Same corner
    // count, same area, every corner on that face. Checked here rather than
    // first so a normal edit never pays for the scan, which is a whole-mesh
    // pass and cost `perf_test` 5%.
    const double polygonArea = loopArea(cleaned);
    if (polygonArea > 0.0) {
        for (int face = 0; face < mesh_.faceCount(); ++face) {
            const std::vector<int> loop = mesh_.faceLoop(face);
            if (loop.size() != cleaned.size()) continue;
            std::vector<Vec3> loopPoints;
            loopPoints.reserve(loop.size());
            for (int vertex : loop) loopPoints.push_back(mesh_.vertices()[vertex].position);
            const double faceArea = loopArea(loopPoints);
            if (std::abs(faceArea - polygonArea) > 1e-6 * std::max(1.0, faceArea)) continue;
            // Equal area and equal corner count is not enough: two faces side by
            // side in one plane have both. Every corner of the shape has to lie
            // on this face as well, which with the same area means it is this
            // face.
            bool covers = true;
            for (const Vec3& point : cleaned)
                if (!pointInFace(face, point)) covers = false;
            if (covers) return true;
        }
    }
    return false;
}

void Document::softenCurveEdges(const std::vector<Vec3>& points, bool closed)
{
    if (points.size() < 2) return;
    const std::size_t count = points.size();
    const std::size_t segments = closed ? count : count - 1;

    const auto same = [](const Vec3& a, const Vec3& b) {
        return glm::distance(a, b) <= kWeldTolerance;
    };

    for (std::size_t i = 0; i < segments; ++i) {
        const Vec3& from = points[i];
        const Vec3& to = points[(i + 1) % count];
        for (int h = 0; h < mesh_.halfEdgeCount(); ++h) {
            const HalfEdge& edge = mesh_.halfEdges()[static_cast<std::size_t>(h)];
            // One half-edge per edge, whichever side the loop ended up on.
            if (edge.twin >= 0 && edge.twin < h) continue;
            if (edge.origin < 0 || edge.next < 0) continue;
            const int far = mesh_.halfEdges()[static_cast<std::size_t>(edge.next)].origin;
            if (far < 0) continue;
            const Vec3& a = mesh_.vertices()[static_cast<std::size_t>(edge.origin)].position;
            const Vec3& b = mesh_.vertices()[static_cast<std::size_t>(far)].position;
            if ((same(a, from) && same(b, to)) || (same(a, to) && same(b, from))) {
                mesh_.setEdgeSmooth(h, true);
                break;
            }
        }
    }
}

bool Document::addFace(const std::vector<Vec3>& polygon, bool softenLoop)
{
    WB_PROFILE_SCOPE("Document::addFace");
    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    const std::size_t facesBefore = static_cast<std::size_t>(mesh_.faceCount());
    const std::size_t verticesBefore = static_cast<std::size_t>(mesh_.vertexCount());
    if (!addFaceInternal(polygon)) return false;

    // A shape that only covered face it was drawn on changed nothing: there is
    // no undo step to record, and the tool reads the unchanged revision as
    // "no new shape to resize".
    if (static_cast<std::size_t>(mesh_.faceCount()) == facesBefore &&
        static_cast<std::size_t>(mesh_.vertexCount()) == verticesBefore)
        return true;

    cutLooseEdgesAcrossFaces();
    consumeLooseEdgesUnderFaces();
    if (softenLoop) softenCurveEdges(polygon, true);
    reconcileEntities(selected);
    edit.commit();
    return true;
}

bool Document::addFaceAndExtrude(const std::vector<Vec3>& polygon, double height,
                                 PushPullRefusal* refusal)
{
    WB_PROFILE_SCOPE("Document::addFaceAndExtrude");
    if (refusal) *refusal = PushPullRefusal::None;
    if (polygon.size() < 3) return false;

    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    const int facesBefore = mesh_.faceCount();
    if (!addFaceInternal(polygon)) return false;

    // The shape's own face is the new one its middle falls in. A rectangle drawn
    // inside a face also builds the ring around it, and the ring's cells lie
    // outside the shape, so the middle picks the shape out of them.
    Vec3 center(0.0);
    for (const Vec3& point : polygon) center += point;
    center /= static_cast<double>(polygon.size());
    int shape = -1;
    for (int face = facesBefore; face < mesh_.faceCount() && shape < 0; ++face) {
        if (pointInFace(face, center)) shape = face;
    }
    if (shape < 0) return false;

    const int top = mesh_.extrudeFace(shape, height, false, refusal);
    if (top < 0) {
        // The face was drawn before the push was turned down. A typed box
        // promises both or neither, so the face goes back with it.
        edit.abort();
        return false;
    }
    consumeLooseEdgesUnderFaces();
    reconcileEntities(selected);
    edit.commit();
    return true;
}

int Document::addBoardGeometry(const Vec3& origin, double length, double thickness,
                               double width, const std::string& name)
{
    if (!(length > kWeldTolerance) || !(thickness > kWeldTolerance) ||
        !(width > kWeldTolerance))
        return -1;

    const std::vector<Vec3> base = {
        origin,
        origin + Vec3(length, 0.0, 0.0),
        origin + Vec3(length, width, 0.0),
        origin + Vec3(0.0, width, 0.0),
    };
    const Vec3 low = origin;
    const Vec3 high = origin + Vec3(length, width, thickness);

    const int facesBefore = mesh_.faceCount();
    if (!addFaceInternal(base)) return -1;

    Vec3 center(0.0);
    for (const Vec3& point : base) center += point;
    center /= static_cast<double>(base.size());
    int shape = -1;
    for (int face = facesBefore; face < mesh_.faceCount() && shape < 0; ++face) {
        if (pointInFace(face, center)) shape = face;
    }
    if (shape < 0) return -1;
    if (mesh_.extrudeFace(shape, thickness, false, nullptr) < 0) return -1;

    // The board's six faces are the ones whose whole outline lies in its box.
    // A face split around it keeps at least one corner outside the box, so it
    // is not taken into the board's group.
    const double eps = 1e-6;
    const auto inBox = [&](const Vec3& point) {
        return point.x >= low.x - eps && point.x <= high.x + eps &&
               point.y >= low.y - eps && point.y <= high.y + eps &&
               point.z >= low.z - eps && point.z <= high.z + eps;
    };
    std::vector<int> faceIds;
    for (int face = 0; face < mesh_.faceCount(); ++face) {
        const std::vector<int> loop = mesh_.faceLoop(face);
        if (loop.size() < 3) continue;
        bool inside = true;
        for (int vertex : loop) {
            if (vertex < 0 || vertex >= mesh_.vertexCount() ||
                !inBox(mesh_.vertices()[vertex].position)) {
                inside = false;
                break;
            }
        }
        if (!inside) continue;
        faceIds.push_back(mesh_.faceId(face));
    }
    if (faceIds.size() < 6) return -1;

    Group group;
    group.id = nextGroupId_++;
    const std::string wanted = name.empty() ? "Board" : name;
    group.name = uniqueCollectionName(wanted, -1, -1);
    group.faceIds = std::move(faceIds);
    group.isBoard = true;
    groups_.push_back(std::move(group));

    consumeLooseEdgesUnderFaces();
    return groups_.back().id;
}

int Document::addBoard(const Vec3& origin, double length, double thickness, double width,
                       const std::string& name)
{
    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    const int id = addBoardGeometry(origin, length, thickness, width, name);
    if (id < 0) return -1;
    reconcileEntities(selected);
    edit.commit();
    return id;
}

std::vector<int> Document::addBoards(const std::vector<BoardSpec>& boards)
{
    std::vector<int> ids;
    if (boards.empty()) return ids;
    // Skip invalid sizes before opening the edit. If a board still fails to
    // build partway through, abort the whole batch so no partial geometry stays.
    std::vector<const BoardSpec*> valid;
    valid.reserve(boards.size());
    for (const BoardSpec& spec : boards) {
        if (spec.length > kWeldTolerance && spec.thickness > kWeldTolerance &&
            spec.width > kWeldTolerance)
            valid.push_back(&spec);
    }
    if (valid.empty()) return ids;
    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    for (const BoardSpec* spec : valid) {
        const int id = addBoardGeometry(spec->origin, spec->length, spec->thickness,
                                        spec->width, spec->name);
        if (id < 0) {
            edit.abort();
            ids.clear();
            return ids;
        }
        ids.push_back(id);
    }
    reconcileEntities(selected);
    edit.commit();
    return ids;
}

bool Document::fillRim(const std::vector<int>& rim)
{
    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    if (mesh_.fillRim(rim) < 0) return false;
    consumeLooseEdgesUnderFaces();
    reconcileEntities(selected);
    edit.commit();
    return true;
}

bool Document::addFaceWithHoles(const std::vector<Vec3>& polygon,
                                const std::vector<std::vector<Vec3>>& holes)
{
    if (polygon.size() < 3) return false;

    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    if (mesh_.addFaceWelded(polygon, holes) < 0) return false;
    consumeLooseEdgesUnderFaces();
    reconcileEntities(selected);
    edit.commit();
    return true;
}

int Document::addVertex(const Vec3& position)
{
    const int index = mesh_.addVertex(position);
    touch();
    return index;
}

bool Document::addFaceFromVertices(const std::vector<int>& loop,
                                   const std::vector<std::vector<int>>& holes)
{
    if (loop.size() < 3) return false;

    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    int added = mesh_.addFace(loop, holes);
    if (added < 0) {
        // A saved model may hold a shape overhanging a solid's edge: the edge
        // then carries a third face. Loading it has to rebuild that face too.
        added = mesh_.addFaceImpl(loop, holes, true);
    }
    if (added < 0) return false;
    consumeLooseEdgesUnderFaces();
    reconcileEntities(selected);
    edit.commit();
    return true;
}

int Document::extrudeFace(int face, double distance, bool asNew, PushPullRefusal* refusal)
{
    WB_PROFILE_SCOPE("Document::extrudeFace");
    ScopedEdit edit(*this, EditMesh | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    const int top = mesh_.extrudeFace(face, distance, asNew, refusal);
    if (top < 0) return -1;

    reconcileEntities(selected);
    edit.commit();
    return top;
}

namespace {

/// Widens an existing pocket by the footprint's width, so a joint butted
/// against its wall takes the material a single wider joint would. Only the
/// wall's four corners move: the pocket's floor grows with its bottom edge, the
/// face above shrinks with its top edge, and the end faces stretch, so no face
/// is rebuilt. Returns a face index on success or -1 when the geometry is not
/// that shape — a pocket of another depth, or a wall that is not square to the
/// joint's plane, is a different cut and is left refused.
int widenPocketAt(Mesh& mesh, const std::vector<Vec3>& footprint, double depth,
                  const Vec3& faceNormal)
{
    if (footprint.size() != 4 || !(depth > kGeometryEpsilon)) return -1;
    if (glm::length(faceNormal) <= kGeometryEpsilon) return -1;

    // The footprint's reference edge is corners 0-1; the width runs from it to
    // the opposite side.
    const Vec3 delta = footprint[3] - footprint[0];
    const double width = glm::length(delta);
    if (width <= kGeometryEpsilon) return -1;

    const auto matches = [](const Vec3& a, const Vec3& b) {
        return glm::distance(a, b) <= kWeldTolerance;
    };

    for (int face = 0; face < mesh.faceCount(); ++face) {
        const std::vector<int> loop = mesh.faceLoop(face);
        if (loop.size() != 4) continue;

        int top = -1;
        for (int i = 0; i < 4 && top < 0; ++i) {
            const Vec3& a = mesh.vertices()[loop[i]].position;
            const Vec3& b = mesh.vertices()[loop[(i + 1) % 4]].position;
            if ((matches(a, footprint[0]) && matches(b, footprint[1])) ||
                (matches(a, footprint[1]) && matches(b, footprint[0])))
                top = i;
        }
        if (top < 0) continue;

        const int topA = loop[top];
        const int topB = loop[(top + 1) % 4];
        const int bottomB = loop[(top + 2) % 4];
        const int bottomA = loop[(top + 3) % 4];
        const Vec3& pTopA = mesh.vertices()[topA].position;
        const Vec3& pTopB = mesh.vertices()[topB].position;
        const Vec3& pBottomA = mesh.vertices()[bottomA].position;
        const Vec3& pBottomB = mesh.vertices()[bottomB].position;

        const Vec3 normal = mesh.faceNormal(face);
        if (glm::length(normal) <= kGeometryEpsilon) continue;

        // The wall has to be a square drop of exactly the joint's depth: the two
        // bottom corners the same distance below their top corners, and that
        // drop square to the edge it stands under.
        const Vec3 dropA = pBottomA - pTopA;
        const Vec3 dropB = pBottomB - pTopB;
        if (std::abs(glm::length(dropA) - depth) > 1e-9) continue;
        if (glm::distance(dropA, dropB) > 1e-9) continue;
        const Vec3 along = pTopB - pTopA;
        if (glm::length(along) <= kGeometryEpsilon) continue;
        if (std::abs(glm::dot(glm::normalize(along), glm::normalize(dropA))) > 1e-9)
            continue;
        // The wall has to drop away from the joint's face, not out of the side.
        if (glm::dot(glm::normalize(dropA), glm::normalize(faceNormal)) > -1.0 + 1e-9)
            continue;

        // The widening has to be square to the wall: the move runs along the
        // wall's normal, or it would slide the wall rather than shift it.
        if (std::abs(glm::dot(glm::normalize(delta), glm::normalize(normal))) < 1.0 - 1e-9)
            continue;

        Mesh scratch = mesh;
        if (!scratch.moveVertices({topA, topB, bottomA, bottomB}, delta)) return -1;
        // Same as the other whole-mesh replacements: clear first so the undo
        // delta is promoted to a full snapshot.
        mesh.clear();
        mesh = std::move(scratch);
        mesh.rebuildDerivedIndices();
        return face;
    }
    return -1;
}

/// Adds the faces a joint cut created to the cut face's group. A cut both
/// splits existing faces and adds walls and floors; the fragments and new
/// faces belong to the same grouped board, so moving the board later carries
/// the whole cut with it.
void adoptNewFacesIntoGroup(std::vector<Group>& groups, const Mesh& mesh, int groupId,
                            const std::set<int>& knownFaceIds)
{
    if (groupId < 0) return;
    auto target = std::find_if(groups.begin(), groups.end(),
                               [groupId](const Group& group) { return group.id == groupId; });
    if (target == groups.end()) return;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        const int id = mesh.faceId(face);
        if (id < 0 || knownFaceIds.count(id) != 0) continue;
        if (std::find(target->faceIds.begin(), target->faceIds.end(), id) ==
            target->faceIds.end())
            target->faceIds.push_back(id);
    }
}

/// True when the opening loop starting at `start` has no faces behind it: every
/// edge along it is a free border. A recess rim or a drawn shape's opening has
/// walls or a fill face on the other side, so it is not free.
bool openingRimIsFree(const Mesh& mesh, int start)
{
    if (start < 0 || start >= mesh.halfEdgeCount()) return false;
    const int halfEdgeCount = mesh.halfEdgeCount();
    int halfEdge = start;
    for (int guard = 0; guard <= halfEdgeCount; ++guard) {
        if (halfEdge < 0 || halfEdge >= halfEdgeCount) return false;
        const HalfEdge& edge = mesh.halfEdges()[halfEdge];
        if (edge.twin >= 0) return false;
        halfEdge = edge.next;
        if (halfEdge == start) return true;
    }
    return false;
}

}  // namespace

int Document::cutJointFootprint(const std::vector<Vec3>& footprint, double depth,
                                 const Vec3& faceNormal, PushPullRefusal* refusal, bool through)
{
    if (!addFaceInternal(footprint)) {
        if (refusal) *refusal = PushPullRefusal::RebuildFailed;
        return -1;
    }

    // The footprint is its own face now, inside a ring or beside the old
    // boundary. Find it by its corners: after a split it is not the last face
    // the mesh appended.
    int cutFace = -1;
    for (int candidate = 0; candidate < mesh_.faceCount(); ++candidate) {
        const std::vector<int> loop = mesh_.faceLoop(candidate);
        if (loop.size() != footprint.size()) continue;
        bool all = true;
        for (const Vec3& corner : footprint) {
            bool found = false;
            for (int vertex : loop) {
                if (glm::distance(mesh_.vertices()[vertex].position, corner) <= kWeldTolerance) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                all = false;
                break;
            }
        }
        if (all) {
            cutFace = candidate;
            break;
        }
    }
    if (cutFace < 0) {
        if (refusal) *refusal = PushPullRefusal::RebuildFailed;
        return -1;
    }

    if (through) return mesh_.extrudeFaceThrough(cutFace, refusal);

    const int floor = mesh_.extrudeFace(cutFace, -depth, false, refusal);
    if (floor >= 0) return floor;

    // A footprint flush against an existing pocket's wall asks for a wall in
    // that wall's own plane, which the push refuses as a fold. When the joint
    // is exactly as deep as the pocket it touches, the same material comes
    // away by widening that pocket instead.
    return widenPocketAt(mesh_, footprint, depth, faceNormal);
}

int Document::cutJoint(int face, const std::vector<Vec3>& footprint, double depth,
                       PushPullRefusal* refusal)
{
    WB_PROFILE_SCOPE("Document::cutJoint");
    if (refusal) *refusal = PushPullRefusal::None;
    if (face < 0 || face >= mesh_.faceCount()) {
        if (refusal) *refusal = PushPullRefusal::InvalidFace;
        return -1;
    }
    if (!(depth > kGeometryEpsilon)) {
        if (refusal) *refusal = PushPullRefusal::NoDistance;
        return -1;
    }
    if (footprint.size() < 3) {
        if (refusal) *refusal = PushPullRefusal::RebuildFailed;
        return -1;
    }

    // Drawing the footprint and pushing it are one edit: the history must not
    // hold a face with no cut in it. The mesh is edited directly, not through
    // addFace, so nothing is recorded until both steps have worked.
    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    const int cutGroup = groupIdForFace(face);
    bool plainBoxGroup = false;
    if (cutGroup >= 0) {
        for (const Group& group : groups_) {
            if (group.id != cutGroup) continue;
            std::set<int> groupVertices;
            bool allFaces = group.faceIds.size() == 6;
            for (int faceId : group.faceIds) {
                const int member = mesh_.faceIndexById(faceId);
                if (member < 0) {
                    allFaces = false;
                    break;
                }
                for (int vertex : mesh_.faceLoop(member)) groupVertices.insert(vertex);
            }
            plainBoxGroup = allFaces && groupVertices.size() == 8;
            break;
        }
    }
    std::set<int> knownFaceIds;
    if (cutGroup >= 0) {
        for (int f = 0; f < mesh_.faceCount(); ++f) knownFaceIds.insert(mesh_.faceId(f));
    }
    const Vec3 faceNormal = mesh_.faceNormal(face);
    const int floor = cutJointFootprint(footprint, depth, faceNormal, refusal);
    if (floor < 0) {
        edit.abort();
        return -1;
    }

    consumeLooseEdgesUnderFaces();
    adoptNewFacesIntoGroup(groups_, mesh_, cutGroup, knownFaceIds);
    if (plainBoxGroup) {
        for (Group& group : groups_) {
            if (group.id != cutGroup) continue;
            group.isBoard = true;
            break;
        }
    }
    reconcileEntities(selected);
    edit.commit();
    return floor;
}

int Document::cutTenon(int face, const std::vector<Vec3>& footprint, double depth,
                       PushPullRefusal* refusal)
{
    if (refusal) *refusal = PushPullRefusal::None;
    if (face < 0 || face >= mesh_.faceCount()) {
        if (refusal) *refusal = PushPullRefusal::InvalidFace;
        return -1;
    }
    if (!(depth > kGeometryEpsilon)) {
        if (refusal) *refusal = PushPullRefusal::NoDistance;
        return -1;
    }
    if (footprint.size() < 3) {
        if (refusal) *refusal = PushPullRefusal::RebuildFailed;
        return -1;
    }
    const Vec3 faceNormal = mesh_.faceNormal(face);
    const std::vector<int> faceLoop = mesh_.faceLoop(face);
    if (faceLoop.empty()) {
        if (refusal) *refusal = PushPullRefusal::InvalidFace;
        return -1;
    }
    const Vec3 faceOrigin = mesh_.vertices()[faceLoop.front()].position;
    for (const Vec3& point : footprint) {
        if (std::abs(glm::dot(point - faceOrigin, faceNormal)) > 1e-6 ||
            !mesh_.pointWithinFace(face, point)) {
            if (refusal) *refusal = PushPullRefusal::RebuildFailed;
            return -1;
        }
    }

    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    const int cutGroup = groupIdForFace(face);
    bool plainBoxGroup = false;
    if (cutGroup >= 0) {
        for (const Group& group : groups_) {
            if (group.id != cutGroup) continue;
            std::set<int> groupVertices;
            bool allFaces = group.faceIds.size() == 6;
            for (int faceId : group.faceIds) {
                const int member = mesh_.faceIndexById(faceId);
                if (member < 0) {
                    allFaces = false;
                    break;
                }
                for (int vertex : mesh_.faceLoop(member)) groupVertices.insert(vertex);
            }
            plainBoxGroup = allFaces && groupVertices.size() == 8;
            break;
        }
    }
    std::set<int> knownFaceIds;
    if (cutGroup >= 0) {
        for (int f = 0; f < mesh_.faceCount(); ++f) knownFaceIds.insert(mesh_.faceId(f));
    }

    // Shorten the whole face by the tenon length first, then push the centred
    // footprint back out on the recessed face. The result is a raised tongue
    // over the remaining ring of shoulder.
    PushPullRefusal stepRefusal = PushPullRefusal::None;
    const int shoulder = mesh_.extrudeFace(face, -depth, false, &stepRefusal);
    if (shoulder < 0) {
        if (refusal) *refusal = stepRefusal;
        edit.abort();
        return -1;
    }
    std::vector<Vec3> base = footprint;
    for (Vec3& point : base) point -= faceNormal * depth;
    if (base.size() >= 3) {
        const Vec3 winding =
            glm::cross(base[1] - base[0], base[base.size() - 1] - base[0]);
        if (glm::dot(winding, faceNormal) < 0.0) std::reverse(base.begin(), base.end());
    }
    const int inner = mesh_.splitFaceByInnerLoop(shoulder, base);
    if (inner < 0) {
        if (refusal) *refusal = PushPullRefusal::RebuildFailed;
        edit.abort();
        return -1;
    }
    stepRefusal = PushPullRefusal::None;
    const int tenon = mesh_.extrudeFace(inner, depth, false, &stepRefusal);
    if (tenon < 0) {
        if (refusal) *refusal = stepRefusal;
        edit.abort();
        return -1;
    }

    consumeLooseEdgesUnderFaces();
    adoptNewFacesIntoGroup(groups_, mesh_, cutGroup, knownFaceIds);
    if (plainBoxGroup) {
        for (Group& group : groups_) {
            if (group.id != cutGroup) continue;
            group.isBoard = true;
            break;
        }
    }
    reconcileEntities(selected);
    edit.commit();
    return tenon;
}

std::vector<int> Document::cutJoints(int face, const std::vector<std::vector<Vec3>>& footprints,
                                     double depth, PushPullRefusal* refusal, bool through,
                                     const std::vector<int>& isolateVertices,
                                     const Vec3& isolateDelta)
{
    if (refusal) *refusal = PushPullRefusal::None;
    if (face < 0 || face >= mesh_.faceCount()) {
        if (refusal) *refusal = PushPullRefusal::InvalidFace;
        return {};
    }
    if (!(depth > kGeometryEpsilon)) {
        if (refusal) *refusal = PushPullRefusal::NoDistance;
        return {};
    }
    if (footprints.empty()) {
        if (refusal) *refusal = PushPullRefusal::RebuildFailed;
        return {};
    }
    for (const std::vector<Vec3>& footprint : footprints) {
        if (footprint.size() < 3) {
            if (refusal) *refusal = PushPullRefusal::RebuildFailed;
            return {};
        }
    }

    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    const int cutGroup = groupIdForFace(face);
    bool plainBoxGroup = false;
    if (cutGroup >= 0) {
        for (const Group& group : groups_) {
            if (group.id != cutGroup) continue;
            std::set<int> groupVertices;
            bool allFaces = group.faceIds.size() == 6;
            for (int faceId : group.faceIds) {
                const int member = mesh_.faceIndexById(faceId);
                if (member < 0) {
                    allFaces = false;
                    break;
                }
                for (int vertex : mesh_.faceLoop(member)) groupVertices.insert(vertex);
            }
            plainBoxGroup = allFaces && groupVertices.size() == 8;
            break;
        }
    }
    std::set<int> knownFaceIds;
    if (cutGroup >= 0) {
        for (int f = 0; f < mesh_.faceCount(); ++f) knownFaceIds.insert(mesh_.faceId(f));
    }
    // Another board sitting against the target must not block or weld into the
    // cut, so move its vertices clear inside this edit. The delta records their
    // original positions, and the same edit puts them back after the cut.
    bool isolated = false;
    double isolatedMinX = std::numeric_limits<double>::infinity();
    if (!isolateVertices.empty() && isolateDelta.x > kGeometryEpsilon) {
        for (int vertex : isolateVertices) {
            if (vertex < 0 || vertex >= mesh_.vertexCount()) continue;
            isolatedMinX =
                std::min(isolatedMinX, mesh_.vertices()[vertex].position.x + isolateDelta.x);
        }
        isolatedMinX -= 1e-6;
        isolated = std::isfinite(isolatedMinX) &&
                   mesh_.moveVertices(isolateVertices, isolateDelta);
    }
    const Vec3 faceNormal = mesh_.faceNormal(face);
    std::vector<int> floors;
    floors.reserve(footprints.size());
    for (const std::vector<Vec3>& footprint : footprints) {
        const int floor = cutJointFootprint(footprint, depth, faceNormal, refusal, through);
        if (floor < 0) {
            edit.abort();
            return {};
        }
        floors.push_back(floor);
    }
    if (isolated) {
        std::vector<int> restore;
        for (int vertex = 0; vertex < mesh_.vertexCount(); ++vertex) {
            if (mesh_.vertices()[vertex].position.x >= isolatedMinX) restore.push_back(vertex);
        }
        if (!restore.empty()) mesh_.moveVertices(restore, -isolateDelta);
    }

    consumeLooseEdgesUnderFaces();
    adoptNewFacesIntoGroup(groups_, mesh_, cutGroup, knownFaceIds);
    if (plainBoxGroup) {
        for (Group& group : groups_) {
            if (group.id != cutGroup) continue;
            group.isBoard = true;
            break;
        }
    }
    reconcileEntities(selected);
    edit.commit();
    return floors;
}

int Document::drillFace(int face, PushPullRefusal* refusal)
{
    WB_PROFILE_SCOPE("Document::drillFace");
    if (refusal) *refusal = PushPullRefusal::None;
    if (face < 0 || face >= mesh_.faceCount()) {
        if (refusal) *refusal = PushPullRefusal::InvalidFace;
        return -1;
    }

    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    const int cutGroup = groupIdForFace(face);
    std::set<int> knownFaceIds;
    for (int other = 0; other < mesh_.faceCount(); ++other)
        knownFaceIds.insert(mesh_.faceId(other));

    const int result = mesh_.extrudeFaceThrough(face, refusal);
    if (result < 0) return -1;
    consumeLooseEdgesUnderFaces();
    adoptNewFacesIntoGroup(groups_, mesh_, cutGroup, knownFaceIds);
    reconcileEntities(selected);
    edit.commit();
    return result;
}

bool Document::faceHasFreeOpening(int face) const
{
    if (face < 0 || face >= mesh_.faceCount()) return false;
    for (int start : mesh_.faces()[face].holes) {
        if (openingRimIsFree(mesh_, start)) return true;
    }
    return false;
}

int Document::fillOpenings(int face)
{
    if (!faceHasFreeOpening(face)) return -1;

    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    const int fillGroup = groupIdForFace(face);
    std::set<int> knownFaceIds;
    for (int other = 0; other < mesh_.faceCount(); ++other)
        knownFaceIds.insert(mesh_.faceId(other));

    int cap = -1;
    for (int hole = static_cast<int>(mesh_.faces()[face].holes.size()) - 1; hole >= 0; --hole) {
        const int start = mesh_.faces()[face].holes[static_cast<std::size_t>(hole)];
        if (!openingRimIsFree(mesh_, start)) continue;
        const std::vector<std::vector<int>> loops = mesh_.faceLoops(face);
        if (hole + 1 >= static_cast<int>(loops.size())) {
            edit.abort();
            return -1;
        }
        // The opening stays the ring face's hole; the cap shares its rim as the
        // opposite face, so the plane is covered once. fillOpening would also
        // drop the hole and leave the ring face covering the cap's area.
        if (mesh_.fillRim(loops[static_cast<std::size_t>(hole) + 1]) < 0) {
            edit.abort();
            return -1;
        }
        cap = mesh_.faceCount() - 1;
    }
    if (cap < 0) {
        edit.abort();
        return -1;
    }
    consumeLooseEdgesUnderFaces();
    adoptNewFacesIntoGroup(groups_, mesh_, fillGroup, knownFaceIds);
    reconcileEntities(selected);
    edit.commit();
    return cap;
}

int Document::offsetFace(int face, double distance)
{
    WB_PROFILE_SCOPE("Document::offsetFace");
    ScopedEdit edit(*this, EditMesh | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    int inner = mesh_.offsetFace(face, distance);
    if (inner < 0 && distance > kGeometryEpsilon && face >= 0 && face < mesh_.faceCount() &&
        !mesh_.faceHasHoles(face)) {
        // A face whose boundary is shared with coplanar surrounding faces (a
        // circle drawn on a box top) cannot grow a ring over them. Grow it by
        // splitting the surrounding face instead, exactly like drawing the
        // bigger circle around it: the top keeps its outer ring, gains the new
        // circle as its opening, and a clean ring face fills the space down to
        // the old boundary.
        std::vector<Vec3> positions;
        for (int vertex : mesh_.faceLoop(face))
            positions.push_back(mesh_.vertices()[vertex].position);
        const std::vector<Vec3> grown = Mesh::offsetLoop(positions, distance);
        if (grown.size() == positions.size()) {
            for (int other = 0; other < mesh_.faceCount(); ++other) {
                if (other == face || !mesh_.faceHasHoles(other)) continue;
                const int ring = mesh_.splitFaceByEnclosingLoop(other, grown);
                if (ring >= 0) {
                    inner = ring;
                    break;
                }
            }
        }
    }
    if (inner < 0) return -1;

    reconcileEntities(selected);
    edit.commit();
    return inner;
}

int Document::filletEdge(int halfEdge, double radius, int segments, FilletRefusal* refusal)
{
    WB_PROFILE_SCOPE("Document::filletEdge");
    ScopedEdit edit(*this, EditMesh | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    const int firstFace = mesh_.filletEdge(halfEdge, radius, segments, refusal);
    if (firstFace < 0) return -1;

    reconcileEntities(selected);
    edit.commit();
    return firstFace;
}

int Document::routerEdge(int halfEdge, const RouterBit& bit, RouterRefusal* refusal)
{
    WB_PROFILE_SCOPE("Document::routerEdge");
    ScopedEdit edit(*this, EditMesh | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    const int firstFace = mesh_.routerEdge(halfEdge, bit, refusal);
    if (firstFace < 0) return -1;

    reconcileEntities(selected);
    edit.commit();
    return firstFace;
}

bool Document::moveFaces(const std::vector<int>& faces, const Vec3& delta)
{
    if (!finitePoint(delta)) return false;

    ScopedEdit edit(*this, EditMesh);
    if (!mesh_.moveFaces(faces, delta)) return false;

    edit.commit();
    return true;
}

bool Document::moveVertices(const std::vector<int>& vertices, const Vec3& delta,
                            const std::vector<int>& segments)
{
    if (!finitePoint(delta) || glm::length(delta) <= kGeometryEpsilon) return false;

    ScopedEdit edit(*this,
                    (vertices.empty() ? 0u : EditMesh) | (segments.empty() ? 0u : EditLooseEdges));
    if (!vertices.empty() && !mesh_.moveVertices(vertices, delta)) return false;

    bool changed = !vertices.empty();
    std::vector<int> moved;
    for (int index : segments) {
        if (index < 0 || index >= static_cast<int>(looseEdges_.size())) continue;
        if (std::find(moved.begin(), moved.end(), index) != moved.end()) continue;
        moved.push_back(index);
        looseEdges_[index].a += delta;
        looseEdges_[index].b += delta;
        changed = true;
    }
    if (!changed) return false;

    edit.commit();
    return true;
}

bool Document::beginMove(const std::vector<int>& vertices, const std::vector<int>& segments,
                         const std::vector<int>& points,
                         const std::vector<int>& instances)
{
    // A drag always starts from the committed model, never from one that was
    // left half-moved.
    cancelMove();
    if (vertices.empty() && segments.empty() && points.empty() && instances.empty())
        return false;

    unsigned mask = 0;
    if (!vertices.empty()) mask |= EditMesh;
    if (!segments.empty()) mask |= EditLooseEdges;
    if (!points.empty()) mask |= EditPoints;
    if (!instances.empty()) mask |= EditComponents;
    beginEdit(moveEntry_, mask);
    moveVertices_ = vertices;
    moveSegments_.clear();
    for (int index : segments)
        if (index >= 0 && index < static_cast<int>(looseEdges_.size()) &&
            std::find(moveSegments_.begin(), moveSegments_.end(), index) == moveSegments_.end())
            moveSegments_.push_back(index);
    movePoints_.clear();
    for (int index : points)
        if (index >= 0 && index < static_cast<int>(points_.size()) &&
            std::find(movePoints_.begin(), movePoints_.end(), index) == movePoints_.end())
            movePoints_.push_back(index);
    moveInstances_.clear();
    for (int id : instances) {
        const ComponentInstance* instance = componentInstance(id);
        if (!instance || instance->baseOccurrence) continue;
        if (std::find(moveInstances_.begin(), moveInstances_.end(), id) == moveInstances_.end())
            moveInstances_.push_back(id);
    }
    if (moveVertices_.empty() && moveSegments_.empty() && movePoints_.empty() &&
        moveInstances_.empty()) {
        abortEdit(moveEntry_);
        moveEntry_ = UndoEntry{};
        return false;
    }

    moveApplied_ = Vec3(0.0);
    moveChanged_ = false;
    moveInProgress_ = true;
    return true;
}

bool Document::updateMove(const Vec3& totalDelta)
{
    WB_PROFILE_SCOPE("Document::updateMove");
    if (!moveInProgress_) return false;

    // Only the step since the last update is applied: the snapshot is taken
    // once, at the start of the drag, so following the cursor costs the move
    // itself and nothing else.
    const Vec3 step = totalDelta - moveApplied_;
    if (glm::length(step) <= kGeometryEpsilon) return false;
    if (!moveVertices_.empty() && !mesh_.moveVertices(moveVertices_, step)) return false;

    for (int index : moveSegments_) {
        looseEdges_[index].a += step;
        looseEdges_[index].b += step;
    }
    for (int index : movePoints_) points_[index].position += step;
    for (int id : moveInstances_) {
        for (ComponentInstance& instance : componentInstances_) {
            if (instance.id != id) continue;
            instance.transform.matrix[3] += step.x;
            instance.transform.matrix[7] += step.y;
            instance.transform.matrix[11] += step.z;
            break;
        }
    }

    moveApplied_ = totalDelta;
    moveChanged_ = true;
    touch();
    return true;
}

bool Document::endMove()
{
    WB_PROFILE_SCOPE("Document::endMove");
    if (!moveInProgress_) return false;

    const bool changed = moveChanged_ && glm::length(moveApplied_) > kGeometryEpsilon;
    if (changed)
        commitEdit(moveEntry_);
    else
        abortEdit(moveEntry_);

    moveInProgress_ = false;
    moveVertices_.clear();
    moveSegments_.clear();
    movePoints_.clear();
    moveInstances_.clear();
    moveEntry_ = UndoEntry{};
    moveApplied_ = Vec3(0.0);
    moveChanged_ = false;
    return changed;
}

void Document::cancelMove()
{
    if (!moveInProgress_) return;

    abortEdit(moveEntry_);
    moveInProgress_ = false;
    moveVertices_.clear();
    moveSegments_.clear();
    movePoints_.clear();
    moveInstances_.clear();
    moveEntry_ = UndoEntry{};
    moveApplied_ = Vec3(0.0);
    moveChanged_ = false;
}

bool Document::rotateVertices(const std::vector<int>& vertices, const Vec3& pivot, const Vec3& axis,
                              double angle, const std::vector<int>& segments)
{
    if (!std::isfinite(angle) || std::abs(angle) <= kGeometryEpsilon ||
        glm::length(axis) <= kGeometryEpsilon)
        return false;

    ScopedEdit edit(*this,
                    (vertices.empty() ? 0u : EditMesh) | (segments.empty() ? 0u : EditLooseEdges));
    if (!vertices.empty() && !mesh_.rotateVertices(vertices, pivot, axis, angle)) return false;

    const Vec3 normal = glm::normalize(axis);
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    const auto rotated = [&](const Vec3& point) {
        const Vec3 relative = point - pivot;
        return pivot + relative * cosine + glm::cross(normal, relative) * sine +
               normal * (glm::dot(normal, relative) * (1.0 - cosine));
    };

    bool changed = !vertices.empty();
    std::vector<int> moved;
    for (int index : segments) {
        if (index < 0 || index >= static_cast<int>(looseEdges_.size())) continue;
        if (std::find(moved.begin(), moved.end(), index) != moved.end()) continue;
        moved.push_back(index);
        Segment& line = looseEdges_[index];
        line.a = rotated(line.a);
        line.b = rotated(line.b);
        changed = true;
    }
    if (!changed) return false;

    edit.commit();
    return true;
}

bool Document::scaleVertices(const std::vector<int>& vertices, const Vec3& pivot, double factor)
{
    return scaleVertices(vertices, pivot, Vec3(factor));
}

bool Document::scaleVertices(const std::vector<int>& vertices, const Vec3& pivot,
                             const Vec3& factors, const std::vector<int>& segments)
{
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(factors[axis]) || std::abs(factors[axis]) <= kGeometryEpsilon)
            return false;
    }

    ScopedEdit edit(*this, (vertices.empty() ? 0u : EditMesh | EditSelection) |
                               (segments.empty() ? 0u : EditLooseEdges));
    const SelectionIds selected = selectionIds();
    if (!vertices.empty() && !mesh_.scaleVertices(vertices, pivot, factors)) return false;
    // A mirrored scale rebuilds the winding, so half-edge indices can move;
    // remap the selection through its stable ids. Face and vertex indices also
    // survive a normal scale unchanged, so doing this always is safe.
    reconcileEntities(selected);

    bool changed = !vertices.empty();
    std::vector<int> moved;
    for (int index : segments) {
        if (index < 0 || index >= static_cast<int>(looseEdges_.size())) continue;
        if (std::find(moved.begin(), moved.end(), index) != moved.end()) continue;
        moved.push_back(index);
        Segment& line = looseEdges_[index];
        line.a = pivot + (line.a - pivot) * factors;
        line.b = pivot + (line.b - pivot) * factors;
        changed = true;
    }
    if (!changed) return false;

    edit.commit();
    return true;
}

bool Document::addLooseSegments(const std::vector<Segment>& segments)
{
    std::vector<Segment> added;
    for (const Segment& segment : segments) {
        if (glm::distance(segment.a, segment.b) <= kWeldTolerance) continue;
        bool duplicate = false;
        for (const Segment& existing : looseEdges_) {
            const bool same = glm::distance(existing.a, segment.a) <= kWeldTolerance &&
                              glm::distance(existing.b, segment.b) <= kWeldTolerance;
            const bool reversed = glm::distance(existing.a, segment.b) <= kWeldTolerance &&
                                  glm::distance(existing.b, segment.a) <= kWeldTolerance;
            if (same || reversed) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate)
            for (const Segment& existing : added) {
                const bool same = glm::distance(existing.a, segment.a) <= kWeldTolerance &&
                                  glm::distance(existing.b, segment.b) <= kWeldTolerance;
                const bool reversed = glm::distance(existing.a, segment.b) <= kWeldTolerance &&
                                      glm::distance(existing.b, segment.a) <= kWeldTolerance;
                if (same || reversed) {
                    duplicate = true;
                    break;
                }
            }
        if (!duplicate) added.push_back(segment);
    }
    if (added.empty()) return false;

    ScopedEdit edit(*this, EditLooseEdges);
    looseEdges_.insert(looseEdges_.end(), added.begin(), added.end());
    edit.commit();
    return true;
}

bool Document::addGuide(const Vec3& a, const Vec3& b, bool dotted, const AnnotationOwner& owner)
{
    if (glm::distance(a, b) <= kWeldTolerance) return false;

    ScopedEdit edit(*this, EditGuides);
    Segment guide{a, b};
    guide.dotted = dotted;
    guide.owner = owner;
    guides_.push_back(guide);
    edit.commit();
    return true;
}

bool Document::eraseGuide(int index)
{
    if (index < 0 || index >= static_cast<int>(guides_.size())) return false;

    ScopedEdit edit(*this, EditGuides);
    guides_.erase(guides_.begin() + index);
    edit.commit();
    return true;
}

bool Document::addDimension(const Vec3& a, const Vec3& b, const Vec3& offset,
                            const AnnotationOwner& owner)
{
    if (glm::distance(a, b) <= kWeldTolerance) return false;
    const auto finite = [](const Vec3& point) {
        return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
    };
    if (!finite(a) || !finite(b) || !finite(offset)) return false;

    ScopedEdit edit(*this, EditDimensions);
    Dimension dimension{a, b, offset};
    dimension.owner = owner;
    dimensions_.push_back(dimension);
    edit.commit();
    return true;
}

bool Document::eraseDimension(int index)
{
    if (index < 0 || index >= static_cast<int>(dimensions_.size())) return false;

    ScopedEdit edit(*this, EditDimensions);
    dimensions_.erase(dimensions_.begin() + index);
    edit.commit();
    return true;
}

bool Document::setDimension(int index, const Dimension& dimension)
{
    if (index < 0 || index >= static_cast<int>(dimensions_.size())) return false;
    if (glm::distance(dimension.a, dimension.b) <= kWeldTolerance) return false;
    const auto finite = [](const Vec3& point) {
        return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
    };
    if (!finite(dimension.a) || !finite(dimension.b) || !finite(dimension.offset)) return false;

    const Dimension& current = dimensions_[index];
    if (glm::distance(current.a, dimension.a) <= kGeometryEpsilon &&
        glm::distance(current.b, dimension.b) <= kGeometryEpsilon &&
        glm::distance(current.offset, dimension.offset) <= kGeometryEpsilon)
        return false;

    ScopedEdit edit(*this, EditDimensions);
    dimensions_[index] = dimension;
    edit.commit();
    return true;
}

int Document::addPoint(const Vec3& position, const AnnotationOwner& owner)
{
    if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
        !std::isfinite(position.z))
        return -1;
    for (std::size_t i = 0; i < points_.size(); ++i) {
        if (points_[i].owner == owner &&
            glm::distance(points_[i].position, position) <= kWeldTolerance)
            return -1;
    }

    ScopedEdit edit(*this, EditPoints);
    PointMarker marker{position};
    marker.owner = owner;
    points_.push_back(marker);
    edit.commit();
    return static_cast<int>(points_.size()) - 1;
}

bool Document::movePoints(const std::vector<int>& points, const Vec3& delta)
{
    if (points.empty() || glm::length(delta) <= kGeometryEpsilon) return false;

    std::vector<int> valid;
    for (int index : points) {
        if (index < 0 || index >= static_cast<int>(points_.size())) continue;
        if (std::find(valid.begin(), valid.end(), index) == valid.end()) valid.push_back(index);
    }
    if (valid.empty()) return false;

    ScopedEdit edit(*this, EditPoints);
    for (int index : valid) points_[index].position += delta;
    edit.commit();
    return true;
}

bool Document::erasePoint(int index)
{
    if (index < 0 || index >= static_cast<int>(points_.size())) return false;

    ScopedEdit edit(*this, EditPoints | EditSelection);
    points_.erase(points_.begin() + index);
    // The points after the one erased move down by one, so a selection that
    // referred to them has to follow.
    std::vector<int> kept;
    for (int selected : selection_.points) {
        if (selected == index) continue;
        kept.push_back(selected > index ? selected - 1 : selected);
    }
    selection_.points = kept;
    edit.commit();
    return true;
}

bool Document::addText(const Vec3& position, const std::string& text,
                       const AnnotationOwner& owner)
{
    if (!finitePoint(position) || !hasVisibleText(text)) return false;

    ScopedEdit edit(*this, EditTexts);
    TextLabel label{position, text};
    label.owner = owner;
    texts_.push_back(label);
    edit.commit();
    return true;
}

bool Document::addText(const Vec3& anchor, const Vec3& position, const std::string& text,
                       const AnnotationOwner& owner)
{
    if (!finitePoint(anchor) || !finitePoint(position) || !hasVisibleText(text)) return false;

    ScopedEdit edit(*this, EditTexts);
    TextLabel label;
    label.position = position;
    label.text = text;
    label.owner = owner;
    // Only a label that was dragged away from its point has a line: one placed
    // on the point itself keeps the plain look it always had.
    if (glm::distance(anchor, position) > kWeldTolerance) {
        label.anchor = anchor;
        label.hasLeader = true;
    }
    texts_.push_back(label);
    edit.commit();
    return true;
}

bool Document::setAnnotationOwner(AnnotationKind kind, int index,
                                  const AnnotationOwner& owner)
{
    switch (kind) {
    case AnnotationKind::Guide:
        if (index < 0 || index >= static_cast<int>(guides_.size())) return false;
        guides_[index].owner = owner;
        return true;
    case AnnotationKind::Point:
        if (index < 0 || index >= static_cast<int>(points_.size())) return false;
        points_[index].owner = owner;
        return true;
    case AnnotationKind::Text:
        if (index < 0 || index >= static_cast<int>(texts_.size())) return false;
        texts_[index].owner = owner;
        return true;
    case AnnotationKind::Dimension:
        if (index < 0 || index >= static_cast<int>(dimensions_.size())) return false;
        dimensions_[index].owner = owner;
        return true;
    }
    return false;
}

bool Document::eraseText(int index)
{
    if (index < 0 || index >= static_cast<int>(texts_.size())) return false;

    ScopedEdit edit(*this, EditTexts);
    texts_.erase(texts_.begin() + index);
    edit.commit();
    return true;
}

bool Document::setText(int index, const std::string& text)
{
    if (index < 0 || index >= static_cast<int>(texts_.size()) || !hasVisibleText(text))
        return false;
    if (texts_[index].text == text) return false;

    ScopedEdit edit(*this, EditTexts);
    texts_[index].text = text;
    edit.commit();
    return true;
}

bool Document::moveText(int index, const Vec3& position)
{
    if (index < 0 || index >= static_cast<int>(texts_.size())) return false;
    if (glm::distance(texts_[index].position, position) <= kWeldTolerance) return false;

    ScopedEdit edit(*this, EditTexts);
    texts_[index].position = position;
    edit.commit();
    return true;
}

bool Document::deleteSelection()
{
    if (selection_.empty()) return false;

    // A linked placement is deleted on its own: the definition and its other
    // copies stay. Placements are selected on their own, so this is one edit
    // and one undo step.
    if (!selection_.instances.empty()) {
        ScopedEdit edit(*this, EditComponents);
        bool changed = false;
        for (int instanceId : selection_.instances) {
            const auto it = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                         [instanceId](const ComponentInstance& instance) {
                                             return instance.id == instanceId;
                                         });
            if (it == componentInstances_.end() || it->baseOccurrence) continue;
            componentInstances_.erase(it);
            changed = true;
        }
        if (!changed) {
            edit.abort();
            return false;
        }
        pruneEmptyComponents();
        edit.commit();
        return true;
    }

    SelectionIds ids = selectionIds();

    // A group or component is one object, so deleting any of its pieces deletes
    // the whole object. The selection itself is left alone, which is what undo
    // should restore.
    bool deletingWholeObject = false;
    const auto addFaceId = [this, &ids](int face) {
        const int id = mesh_.faceId(face);
        if (id < 0 || std::find(ids.faces.begin(), ids.faces.end(), id) != ids.faces.end())
            return;
        ids.faces.push_back(id);
    };
    const auto addObjectOfFace = [this, &addFaceId, &deletingWholeObject](int face) {
        if (face < 0 || face >= mesh_.faceCount()) return;
        // Inside the open component its pieces are deleted one at a time, the
        // same rule the pointer and the transform tools follow there.
        if (activeComponent_ >= 0 && componentIdForFace(face) == activeComponent_) return;
        const std::vector<int> members = groupFacesForFace(face);
        if (members.empty()) return;
        deletingWholeObject = true;
        for (int member : members) addFaceId(member);
    };

    for (int face : selection_.faces) addObjectOfFace(face);
    for (int halfEdge : selection_.edges) {
        if (halfEdge < 0 || halfEdge >= mesh_.halfEdgeCount()) continue;
        const HalfEdge& edge = mesh_.halfEdges()[halfEdge];
        addObjectOfFace(edge.face);
        if (edge.twin >= 0 && edge.twin < mesh_.halfEdgeCount())
            addObjectOfFace(mesh_.halfEdges()[edge.twin].face);
    }
    for (int vertex : selection_.vertices) {
        for (const HalfEdge& edge : mesh_.halfEdges()) {
            if (edge.origin == vertex) addObjectOfFace(edge.face);
        }
    }

    // A whole object goes entire: keeping each removed face's border as a drawn
    // line, which is what a plain face delete does so the outline stays to draw
    // on, left a component's other edges behind as loose lines.
    return deleteEntities(ids, /*keepBorders=*/!deletingWholeObject);
}

bool Document::deleteEntities(const SelectionIds& ids, bool keepBorders)
{
    // Labels have no stable id to carry: they are indices into a list only this
    // edit shortens, and it erases them from the back like points and lines.
    const std::vector<int> textOrdinals = ids.texts;
    // Guides and dimensions are the same kind of thing: an index into a list
    // this edit shortens.
    const std::vector<int> guideOrdinals = ids.guides;
    const std::vector<int> dimensionOrdinals = ids.dimensions;
    if (ids.empty()) return false;

    ScopedEdit edit(*this, EditAll);
    bool changed = false;

    // An endpoint of a drawn line is a vertex with a face on both sides of an
    // edge. Deleting it dissolves that line: the edge goes, the two faces heal
    // back into one, and the boundary the endpoint split closes up again. This
    // is the whole point of being able to delete the endpoint — the faces are
    // not the thing the user asked to remove.
    // Two faces are coplanar when their normals agree and both lie on the same
    // plane; that is what makes an edge between them a seam rather than a crease.
    const auto coplanarFaces = [this](int faceA, int faceB) {
        if (faceA < 0 || faceB < 0) return false;
        const Vec3 normalA = mesh_.faceNormal(faceA);
        const Vec3 normalB = mesh_.faceNormal(faceB);
        if (glm::dot(normalA, normalB) <= 1.0 - 1e-9) return false;
        const std::vector<int> loopA = mesh_.faceLoop(faceA);
        const std::vector<int> loopB = mesh_.faceLoop(faceB);
        if (loopA.empty() || loopB.empty()) return false;
        const Vec3 originA = mesh_.vertices()[loopA.front()].position;
        const Vec3 originB = mesh_.vertices()[loopB.front()].position;
        return std::abs(glm::dot(normalA, originB - originA)) <= 1e-7;
    };

    for (int vertexId : ids.vertices) {
        bool dissolved = false;
        // Every erase rebuilds the mesh, so the incident seam is found again by
        // the vertex rather than kept by index or id.
        for (int guard = 0; guard < 64; ++guard) {
            const int vertex = mesh_.vertexIndexById(vertexId);
            if (vertex < 0) {
                dissolved = true;
                break;
            }

            int halfEdge = -1;
            for (int h = 0; h < mesh_.halfEdgeCount(); ++h) {
                const HalfEdge& edge = mesh_.halfEdges()[h];
                if (edge.next < 0 || edge.twin < 0) continue;
                const int other = mesh_.halfEdges()[edge.next].origin;
                if (edge.origin != vertex && other != vertex) continue;
                if (!coplanarFaces(edge.face, mesh_.halfEdges()[edge.twin].face)) continue;
                halfEdge = h;
                break;
            }
            if (halfEdge < 0) break;
            if (!mesh_.eraseEdge(halfEdge)) break;
            changed = true;
            dissolved = true;
        }
        if (dissolved) {
            // The line the point ended is gone. If what is left is a point in
            // the middle of an edge, the split goes with it: the two halves join
            // back into one edge instead of leaving a stray vertex behind.
            const int remaining = mesh_.vertexIndexById(vertexId);
            if (remaining >= 0 && mesh_.eraseSplitVertex(remaining)) changed = true;
            continue;
        }

        // A point placed on an edge splits it even when nothing was drawn to it.
        // Deleting that point joins the edge back up; the faces around it stay.
        const int splitVertex = mesh_.vertexIndexById(vertexId);
        if (splitVertex >= 0 && mesh_.eraseSplitVertex(splitVertex)) {
            changed = true;
            continue;
        }

        // No seam runs through this vertex, so it is a corner of the surface:
        // deleting it removes the faces around it, as before.
        const int vertex = mesh_.vertexIndexById(vertexId);
        if (vertex < 0) continue;
        std::vector<int> around;
        for (int face = 0; face < mesh_.faceCount(); ++face) {
            const std::vector<int> loop = mesh_.faceLoop(face);
            if (std::find(loop.begin(), loop.end(), vertex) == loop.end()) continue;
            around.push_back(mesh_.faceId(face));
        }
        for (int faceId : around) {
            const int face = mesh_.faceIndexById(faceId);
            if (face >= 0 && mesh_.removeFace(face)) changed = true;
        }
    }

    // Record the segments of explicitly selected edges before removing faces,
    // because removeFace drops edges that no remaining face uses. Those edges
    // were asked to be deleted too, so keepFaceBorder must not leave them
    // behind as drawn lines.
    std::vector<Segment> deletedEdgeSegments;
    deletedEdgeSegments.reserve(ids.edges.size());
    for (int edgeId : ids.edges) {
        const int halfEdge = mesh_.halfEdgeByEdgeId(edgeId);
        if (halfEdge < 0) continue;
        const HalfEdge& edge = mesh_.halfEdges()[halfEdge];
        if (edge.origin < 0 || edge.next < 0) continue;
        const int destination = mesh_.halfEdges()[edge.next].origin;
        if (destination < 0) continue;
        deletedEdgeSegments.push_back(
            Segment{mesh_.vertices()[edge.origin].position,
                    mesh_.vertices()[destination].position});
    }

    // Faces go by id: every removal renumbers the faces that follow. The border
    // of each one is noted first, because an edge no remaining face uses would
    // otherwise go with the face; keeping it leaves the outline to draw on. The
    // eraser is not offered that outline: what it erases goes whole.
    for (int faceId : ids.faces) {
        const int face = mesh_.faceIndexById(faceId);
        if (face < 0) continue;
        // A face that exactly fills an opening merges into the face around it;
        // keeping its old rim as loose lines would draw a circle across the
        // merged surface.
        const bool closesHost = mesh_.faceFillsOpeningOf(face) >= 0;
        const std::vector<Segment> border = (keepBorders && !closesHost)
                                                ? faceBorderSegments(face)
                                                : std::vector<Segment>{};
        const bool removed = closesHost ? mesh_.removeFaceMergingOpening(face)
                                       : mesh_.removeFace(face);
        if (removed) {
            if (keepBorders && !closesHost) keepFaceBorder(border, deletedEdgeSegments);
            changed = true;
        }
    }

    // Edges by id too, since erasing one can take faces with it.
    std::set<int> skipEdgeIds;
    for (int edgeId : ids.edges) {
        if (skipEdgeIds.count(edgeId)) continue;
        const int halfEdge = mesh_.halfEdgeByEdgeId(edgeId);
        if (halfEdge < 0) continue;

        // A circle rim with a third face (offset flange on a cylinder cap)
        // merges its fill face into the ring when one seam edge is erased, and
        // the old rim stays on the walls. Skipping the rest of that rim keeps
        // this Delete from taking the walls with it.
        std::vector<int> consumed;
        if (mesh_.edgeFaceCount(halfEdge) > 2 && mesh_.halfEdges()[halfEdge].next >= 0) {
            const HalfEdge& edge = mesh_.halfEdges()[halfEdge];
            const int a = edge.origin;
            const int b = mesh_.halfEdges()[edge.next].origin;
            std::vector<int> incident;
            for (const HalfEdge& other : mesh_.halfEdges()) {
                if (other.face < 0 || other.next < 0) continue;
                const int oa = other.origin;
                const int ob = mesh_.halfEdges()[other.next].origin;
                if (!((oa == a && ob == b) || (oa == b && ob == a))) continue;
                if (std::find(incident.begin(), incident.end(), other.face) == incident.end())
                    incident.push_back(other.face);
            }
            for (int fill : incident) {
                const int host = mesh_.faceFillsOpeningOf(fill);
                if (host < 0 || host == fill ||
                    std::find(incident.begin(), incident.end(), host) == incident.end())
                    continue;
                const std::vector<int> fillLoop = mesh_.faceLoop(fill);
                for (std::size_t i = 0; i < fillLoop.size(); ++i) {
                    const int u = fillLoop[i];
                    const int v = fillLoop[(i + 1) % fillLoop.size()];
                    for (int h = 0; h < mesh_.halfEdgeCount(); ++h) {
                        const HalfEdge& rim = mesh_.halfEdges()[h];
                        if (rim.next < 0 || rim.origin != u) continue;
                        if (mesh_.halfEdges()[rim.next].origin != v) continue;
                        consumed.push_back(mesh_.edgeId(h));
                        break;
                    }
                }
                break;
            }
        }
        if (mesh_.eraseEdge(halfEdge)) {
            changed = true;
            for (int id : consumed) skipEdgeIds.insert(id);
        }
    }

    // Points are removed from the back, so the remaining indices stay valid
    // while the list shrinks.
    std::vector<int> pointIds = ids.points;
    std::sort(pointIds.begin(), pointIds.end());
    for (auto it = pointIds.rbegin(); it != pointIds.rend(); ++it) {
        const int index = *it;
        if (index < 0 || index >= static_cast<int>(points_.size())) continue;
        points_.erase(points_.begin() + index);
        changed = true;
    }

    // Drawn lines are removed from the back, so the remaining indices stay
    // valid while the list shrinks, and one Delete on several lines is a single
    // undo step.
    std::vector<int> segmentIds = ids.segments;
    std::sort(segmentIds.begin(), segmentIds.end());
    for (auto it = segmentIds.rbegin(); it != segmentIds.rend(); ++it) {
        const int index = *it;
        if (index < 0 || index >= static_cast<int>(looseEdges_.size())) continue;
        looseEdges_.erase(looseEdges_.begin() + index);
        changed = true;
    }

    // Labels the same way: back to front, so the ordinals that have not been
    // reached yet still point at their own labels, and one Delete on several is
    // still a single undo step.
    std::vector<int> labels = textOrdinals;
    std::sort(labels.begin(), labels.end());
    for (auto it = labels.rbegin(); it != labels.rend(); ++it) {
        const int index = *it;
        if (index < 0 || index >= static_cast<int>(texts_.size())) continue;
        texts_.erase(texts_.begin() + index);
        changed = true;
    }

    // Guides are reference lines with no topology behind them, so deleting one is
    // only this list getting shorter — also from the back, for the same reason.
    std::vector<int> guideIndices = guideOrdinals;
    std::sort(guideIndices.begin(), guideIndices.end());
    for (auto it = guideIndices.rbegin(); it != guideIndices.rend(); ++it) {
        const int index = *it;
        if (index < 0 || index >= static_cast<int>(guides_.size())) continue;
        guides_.erase(guides_.begin() + index);
        changed = true;
    }

    std::vector<int> dimensionIndices = dimensionOrdinals;
    std::sort(dimensionIndices.begin(), dimensionIndices.end());
    for (auto it = dimensionIndices.rbegin(); it != dimensionIndices.rend(); ++it) {
        const int index = *it;
        if (index < 0 || index >= static_cast<int>(dimensions_.size())) continue;
        dimensions_.erase(dimensions_.begin() + index);
        changed = true;
    }

    // Linked placements are removed whole: the shared definition and its other
    // copies stay, and the whole eraser stroke is still one undo step.
    for (int instanceId : ids.instances) {
        const auto it = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                     [instanceId](const ComponentInstance& instance) {
                                         return instance.id == instanceId;
                                     });
        if (it == componentInstances_.end() || it->baseOccurrence) continue;
        componentInstances_.erase(it);
        changed = true;
    }
    if (changed) pruneEmptyComponents();

    if (!changed) return false;

    // Points and drawn lines are gone by now, so they are not part of the remap:
    // passing the old indices through would select whatever moved into their
    // place.
    SelectionIds surviving = ids;
    surviving.points.clear();
    surviving.segments.clear();
    surviving.guides.clear();
    surviving.dimensions.clear();
    // A rim circle that merged an opening into its host is gone as a seam even
    // though the wall side keeps the old edge. Leaving it selected would let a
    // second Delete take the walls with it.
    if (!skipEdgeIds.empty()) {
        surviving.edges.erase(
            std::remove_if(surviving.edges.begin(), surviving.edges.end(),
                           [&skipEdgeIds](int id) { return skipEdgeIds.count(id) > 0; }),
            surviving.edges.end());
    }
    reconcileEntities(surviving);
    // A label, guide or dimension that was just removed cannot stay selected;
    // the survivor remap has no ordinals for any of them, and the indices
    // shifted as they went.
    selection_.texts.clear();
    selection_.guides.clear();
    selection_.dimensions.clear();
    edit.commit();
    return true;
}

bool Document::copyFaces(const std::vector<int>& faces, const Vec3& delta)
{
    if (faces.empty() || glm::length(delta) <= kWeldTolerance) return false;

    ScopedEdit edit(*this, EditMesh | EditSelection | EditFaceGrain);
    Mesh copied = mesh_;
    std::vector<int> vertexMap(static_cast<std::size_t>(mesh_.vertexCount()), -1);
    std::vector<int> newFaces;
    std::vector<std::pair<int, Vec3>> copiedGrain;

    for (int face : faces) {
        if (face < 0 || face >= mesh_.faceCount()) continue;
        std::vector<std::vector<int>> loops = mesh_.faceLoops(face);
        if (loops.empty() || loops.front().size() < 3) return false;

        for (std::vector<int>& loop : loops) {
            for (int& vertex : loop) {
                if (vertex < 0 || vertex >= mesh_.vertexCount()) return false;
                int& duplicate = vertexMap[static_cast<std::size_t>(vertex)];
                if (duplicate < 0)
                    duplicate = copied.addVertex(mesh_.vertices()[vertex].position + delta);
                vertex = duplicate;
            }
        }

        const int duplicateFace = copied.addFace(loops.front(),
                                                  std::vector<std::vector<int>>(loops.begin() + 1,
                                                                                loops.end()));
        if (duplicateFace < 0) return false;
        if (mesh_.hasFaceColor(face)) copied.setFaceColor(duplicateFace, mesh_.faceColor(face));
        if (mesh_.faceFinish(face) != FaceFinish::Plain)
            copied.setFaceFinish(duplicateFace, mesh_.faceFinish(face));
        const Vec3 grain = faceGrainOverride(face);
        if (glm::length(grain) > kGeometryEpsilon)
            copiedGrain.emplace_back(duplicateFace, grain);
        newFaces.push_back(duplicateFace);
    }

    if (newFaces.empty()) return false;
    mesh_.clear();
    mesh_ = std::move(copied);
    for (const auto& [face, grain] : copiedGrain) {
        const int id = mesh_.faceId(face);
        if (id >= 0) faceGrains_[id] = grain;
    }
    selection_.faces = std::move(newFaces);
    selection_.edges.clear();
    selection_.vertices.clear();
    edit.commit();
    return true;
}

bool Document::copyComponentInstances(const std::vector<int>& instanceIds, const Vec3& delta)
{
    if (instanceIds.empty() || glm::length(delta) <= kWeldTolerance) return false;

    ScopedEdit edit(*this, EditComponents | EditSelection);
    const InstanceTransform offset = InstanceTransform::translated(delta);
    std::vector<int> newIds;
    std::set<int> seen;
    for (int id : instanceIds) {
        if (!seen.insert(id).second) continue;
        const auto it = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                     [id](const ComponentInstance& instance) {
                                         return instance.id == id;
                                     });
        if (it == componentInstances_.end() || it->baseOccurrence) continue;
        ComponentInstance copy = *it;
        copy.transform = InstanceTransform::compose(offset, copy.transform);
        if (!validInstanceTransform(copy.transform)) continue;
        copy.id = nextInstanceId_++;
        copy.baseOccurrence = false;
        componentInstances_.push_back(copy);
        newIds.push_back(copy.id);
    }
    if (newIds.empty()) {
        edit.abort();
        return false;
    }
    selection_.clear();
    selection_.instances = newIds;
    edit.commit();
    return true;
}

bool Document::arrayFaces(const std::vector<int>& faces, const Vec3& delta, int totalCount)
{
    if (faces.empty() || totalCount < 2 || glm::length(delta) <= kWeldTolerance) return false;

    std::vector<int> uniqueFaces;
    std::set<int> seen;
    for (int face : faces) {
        if (face < 0 || face >= mesh_.faceCount()) continue;
        if (!seen.insert(face).second) continue;
        const std::vector<std::vector<int>> loops = mesh_.faceLoops(face);
        if (loops.empty() || loops.front().size() < 3) return false;
        uniqueFaces.push_back(face);
    }
    if (uniqueFaces.empty()) return false;

    ScopedEdit edit(*this, EditMesh | EditSelection | EditFaceGrain);
    Mesh copied = mesh_;
    std::vector<int> selectionFaces = uniqueFaces;
    std::vector<std::pair<int, Vec3>> copiedGrain;

    for (int copy = 1; copy < totalCount; ++copy) {
        std::vector<int> vertexMap(static_cast<std::size_t>(mesh_.vertexCount()), -1);
        const Vec3 shift = delta * static_cast<double>(copy);
        for (int face : uniqueFaces) {
            std::vector<std::vector<int>> loops = mesh_.faceLoops(face);
            for (std::vector<int>& loop : loops) {
                for (int& vertex : loop) {
                    if (vertex < 0 || vertex >= mesh_.vertexCount()) {
                        edit.abort();
                        return false;
                    }
                    int& duplicate = vertexMap[static_cast<std::size_t>(vertex)];
                    if (duplicate < 0)
                        duplicate = copied.addVertex(mesh_.vertices()[vertex].position + shift);
                    vertex = duplicate;
                }
            }

            const int duplicateFace = copied.addFace(
                loops.front(),
                std::vector<std::vector<int>>(loops.begin() + 1, loops.end()));
            if (duplicateFace < 0) {
                edit.abort();
                return false;
            }
            if (mesh_.hasFaceColor(face))
                copied.setFaceColor(duplicateFace, mesh_.faceColor(face));
            if (mesh_.faceFinish(face) != FaceFinish::Plain)
                copied.setFaceFinish(duplicateFace, mesh_.faceFinish(face));
            const Vec3 grain = faceGrainOverride(face);
            if (glm::length(grain) > kGeometryEpsilon)
                copiedGrain.emplace_back(duplicateFace, grain);
            selectionFaces.push_back(duplicateFace);
        }
    }

    mesh_.clear();
    mesh_ = std::move(copied);
    for (const auto& [face, grain] : copiedGrain) {
        const int id = mesh_.faceId(face);
        if (id >= 0) faceGrains_[id] = grain;
    }
    selection_.clear();
    selection_.faces = std::move(selectionFaces);
    edit.commit();
    return true;
}

bool Document::arrayComponentInstances(const std::vector<int>& instanceIds, const Vec3& delta,
                                       int totalCount)
{
    if (instanceIds.empty() || totalCount < 2 || glm::length(delta) <= kWeldTolerance)
        return false;

    struct Source {
        int id = -1;
        int componentId = -1;
        int parentId = -1;
        bool baseOccurrence = false;
        std::string name;
        InstanceTransform transform;
    };
    std::vector<Source> sources;
    std::set<int> seen;
    for (int id : instanceIds) {
        if (!seen.insert(id).second) continue;
        const auto it = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                     [id](const ComponentInstance& instance) {
                                         return instance.id == id;
                                     });
        if (it == componentInstances_.end() || it->baseOccurrence) continue;
        sources.push_back(Source{it->id, it->componentId, it->parentId, it->baseOccurrence,
                                 it->name, it->transform});
    }
    if (sources.empty()) return false;

    ScopedEdit edit(*this, EditComponents | EditSelection);
    std::vector<int> selectionIds;
    for (const Source& source : sources) selectionIds.push_back(source.id);
    std::vector<int> newIds;
    for (int copy = 1; copy < totalCount; ++copy) {
        const InstanceTransform offset =
            InstanceTransform::translated(delta * static_cast<double>(copy));
        for (const Source& source : sources) {
            ComponentInstance instance;
            instance.id = nextInstanceId_++;
            instance.componentId = source.componentId;
            instance.parentId = source.parentId;
            instance.baseOccurrence = false;
            instance.name = source.name;
            instance.transform = InstanceTransform::compose(offset, source.transform);
            if (!validInstanceTransform(instance.transform)) {
                --nextInstanceId_;
                continue;
            }
            componentInstances_.push_back(std::move(instance));
            newIds.push_back(componentInstances_.back().id);
        }
    }
    if (newIds.empty()) {
        edit.abort();
        return false;
    }
    selectionIds.insert(selectionIds.end(), newIds.begin(), newIds.end());
    selection_.clear();
    selection_.instances = std::move(selectionIds);
    edit.commit();
    return true;
}

bool Document::arrayFacesRotated(const std::vector<int>& faces, const Vec3& pivot, const Vec3& axis,
                                 double step, int totalCount)
{
    if (faces.empty() || totalCount < 2 || !std::isfinite(step) ||
        std::abs(step) <= kGeometryEpsilon || glm::length(axis) <= kGeometryEpsilon)
        return false;
    const Vec3 normal = glm::normalize(axis);

    std::vector<int> uniqueFaces;
    std::set<int> seen;
    for (int face : faces) {
        if (face < 0 || face >= mesh_.faceCount()) continue;
        if (!seen.insert(face).second) continue;
        const std::vector<std::vector<int>> loops = mesh_.faceLoops(face);
        if (loops.empty() || loops.front().size() < 3) return false;
        uniqueFaces.push_back(face);
    }
    if (uniqueFaces.empty()) return false;

    ScopedEdit edit(*this, EditMesh | EditSelection | EditFaceGrain);
    Mesh copied = mesh_;
    std::vector<int> selectionFaces = uniqueFaces;
    std::vector<std::pair<int, Vec3>> copiedGrain;

    for (int copy = 1; copy < totalCount; ++copy) {
        std::vector<int> vertexMap(static_cast<std::size_t>(mesh_.vertexCount()), -1);
        const double angle = step * static_cast<double>(copy);
        for (int face : uniqueFaces) {
            std::vector<std::vector<int>> loops = mesh_.faceLoops(face);
            for (std::vector<int>& loop : loops) {
                for (int& vertex : loop) {
                    if (vertex < 0 || vertex >= mesh_.vertexCount()) {
                        edit.abort();
                        return false;
                    }
                    int& duplicate = vertexMap[static_cast<std::size_t>(vertex)];
                    if (duplicate < 0)
                        duplicate = copied.addVertex(rotatePointAround(
                            mesh_.vertices()[vertex].position, pivot, normal, angle));
                    vertex = duplicate;
                }
            }
            const int duplicateFace = copied.addFace(
                loops.front(),
                std::vector<std::vector<int>>(loops.begin() + 1, loops.end()));
            if (duplicateFace < 0) {
                edit.abort();
                return false;
            }
            if (mesh_.hasFaceColor(face))
                copied.setFaceColor(duplicateFace, mesh_.faceColor(face));
            if (mesh_.faceFinish(face) != FaceFinish::Plain)
                copied.setFaceFinish(duplicateFace, mesh_.faceFinish(face));
            const Vec3 grain = faceGrainOverride(face);
            if (glm::length(grain) > kGeometryEpsilon) {
                const double cosine = std::cos(angle);
                const double sine = std::sin(angle);
                const Vec3 turned = grain * cosine + glm::cross(normal, grain) * sine +
                                    normal * (glm::dot(normal, grain) * (1.0 - cosine));
                if (glm::length(turned) > kGeometryEpsilon)
                    copiedGrain.emplace_back(duplicateFace, glm::normalize(turned));
            }
            selectionFaces.push_back(duplicateFace);
        }
    }

    mesh_.clear();
    mesh_ = std::move(copied);
    for (const auto& [face, grain] : copiedGrain) {
        const int id = mesh_.faceId(face);
        if (id >= 0) faceGrains_[id] = grain;
    }
    selection_.clear();
    selection_.faces = std::move(selectionFaces);
    edit.commit();
    return true;
}

bool Document::arrayComponentInstancesRotated(const std::vector<int>& instanceIds, const Vec3& pivot,
                                              const Vec3& axis, double step, int totalCount)
{
    if (instanceIds.empty() || totalCount < 2 || !std::isfinite(step) ||
        std::abs(step) <= kGeometryEpsilon || glm::length(axis) <= kGeometryEpsilon)
        return false;

    struct Source {
        int id = -1;
        int componentId = -1;
        int parentId = -1;
        std::string name;
        InstanceTransform transform;
    };
    std::vector<Source> sources;
    std::set<int> seen;
    for (int id : instanceIds) {
        if (!seen.insert(id).second) continue;
        const auto it = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                     [id](const ComponentInstance& instance) {
                                         return instance.id == id;
                                     });
        if (it == componentInstances_.end() || it->baseOccurrence) continue;
        sources.push_back(Source{it->id, it->componentId, it->parentId, it->name, it->transform});
    }
    if (sources.empty()) return false;

    ScopedEdit edit(*this, EditComponents | EditSelection);
    std::vector<int> selectionIds;
    for (const Source& source : sources) selectionIds.push_back(source.id);
    std::vector<int> newIds;
    for (int copy = 1; copy < totalCount; ++copy) {
        const InstanceTransform offset =
            rotationTransformAbout(pivot, axis, step * static_cast<double>(copy));
        for (const Source& source : sources) {
            ComponentInstance instance;
            instance.componentId = source.componentId;
            instance.parentId = source.parentId;
            instance.name = source.name;
            instance.transform = InstanceTransform::compose(offset, source.transform);
            if (!validInstanceTransform(instance.transform)) continue;
            instance.id = nextInstanceId_++;
            componentInstances_.push_back(std::move(instance));
            newIds.push_back(componentInstances_.back().id);
        }
    }
    if (newIds.empty()) {
        edit.abort();
        return false;
    }
    selectionIds.insert(selectionIds.end(), newIds.begin(), newIds.end());
    selection_.clear();
    selection_.instances = std::move(selectionIds);
    edit.commit();
    return true;
}

bool Document::copyFacesRotated(const std::vector<int>& faces, const Vec3& pivot, const Vec3& axis,
                                double radians)
{
    if (faces.empty() || !std::isfinite(radians) || std::abs(radians) <= kGeometryEpsilon ||
        glm::length(axis) <= kGeometryEpsilon)
        return false;
    const Vec3 normal = glm::normalize(axis);

    ScopedEdit edit(*this, EditMesh | EditSelection | EditFaceGrain);
    Mesh copied = mesh_;
    std::vector<int> newFaces;
    std::vector<std::pair<int, Vec3>> copiedGrain;
    for (int face : faces) {
        if (face < 0 || face >= mesh_.faceCount()) continue;
        std::vector<std::vector<int>> loops = mesh_.faceLoops(face);
        if (loops.empty() || loops.front().size() < 3) return false;

        std::map<int, int> vertexMap;
        for (std::vector<int>& loop : loops) {
            for (int& vertex : loop) {
                if (vertex < 0 || vertex >= mesh_.vertexCount()) return false;
                const auto existing = vertexMap.find(vertex);
                if (existing != vertexMap.end()) {
                    vertex = existing->second;
                    continue;
                }
                const int duplicate = copied.addVertex(rotatePointAround(
                    mesh_.vertices()[vertex].position, pivot, normal, radians));
                vertexMap.emplace(vertex, duplicate);
                vertex = duplicate;
            }
        }

        const int duplicateFace = copied.addFace(
            loops.front(), std::vector<std::vector<int>>(loops.begin() + 1, loops.end()));
        if (duplicateFace < 0) return false;
        if (mesh_.hasFaceColor(face)) copied.setFaceColor(duplicateFace, mesh_.faceColor(face));
        if (mesh_.faceFinish(face) != FaceFinish::Plain)
            copied.setFaceFinish(duplicateFace, mesh_.faceFinish(face));
        const Vec3 grain = faceGrainOverride(face);
        if (glm::length(grain) > kGeometryEpsilon) {
            const double cosine = std::cos(radians);
            const double sine = std::sin(radians);
            const Vec3 turned = grain * cosine + glm::cross(normal, grain) * sine +
                                normal * (glm::dot(normal, grain) * (1.0 - cosine));
            if (glm::length(turned) > kGeometryEpsilon)
                copiedGrain.emplace_back(duplicateFace, glm::normalize(turned));
        }
        newFaces.push_back(duplicateFace);
    }
    if (newFaces.empty()) return false;

    mesh_.clear();
    mesh_ = std::move(copied);
    for (const auto& [face, grain] : copiedGrain) {
        const int id = mesh_.faceId(face);
        if (id >= 0) faceGrains_[id] = grain;
    }
    selection_.clear();
    selection_.faces = std::move(newFaces);
    edit.commit();
    return true;
}

bool Document::copyComponentInstancesRotated(const std::vector<int>& instanceIds, const Vec3& pivot,
                                             const Vec3& axis, double radians)
{
    if (instanceIds.empty() || !std::isfinite(radians) || std::abs(radians) <= kGeometryEpsilon ||
        glm::length(axis) <= kGeometryEpsilon)
        return false;

    ScopedEdit edit(*this, EditComponents | EditSelection);
    const InstanceTransform outer = rotationTransformAbout(pivot, axis, radians);
    std::vector<int> newIds;
    std::set<int> seen;
    for (int id : instanceIds) {
        if (!seen.insert(id).second) continue;
        const auto it = std::find_if(componentInstances_.begin(), componentInstances_.end(),
                                     [id](const ComponentInstance& instance) {
                                         return instance.id == id;
                                     });
        if (it == componentInstances_.end() || it->baseOccurrence) continue;
        ComponentInstance copy = *it;
        copy.transform = InstanceTransform::compose(outer, it->transform);
        if (!validInstanceTransform(copy.transform)) continue;
        copy.id = nextInstanceId_++;
        copy.baseOccurrence = false;
        componentInstances_.push_back(copy);
        newIds.push_back(copy.id);
    }
    if (newIds.empty()) {
        edit.abort();
        return false;
    }
    selection_.clear();
    selection_.instances = std::move(newIds);
    edit.commit();
    return true;
}

bool Document::copySegments(const std::vector<Segment>& segments, const Vec3& delta)
{
    if (segments.empty() || glm::length(delta) <= kWeldTolerance) return false;

    ScopedEdit edit(*this, EditLooseEdges | EditSelection);
    std::vector<int> newSegments;
    for (const Segment& segment : segments) {
        Segment copy = segment;
        copy.a += delta;
        copy.b += delta;
        looseEdges_.push_back(copy);
        newSegments.push_back(static_cast<int>(looseEdges_.size()) - 1);
    }
    if (newSegments.empty()) {
        edit.abort();
        return false;
    }
    selection_.clear();
    selection_.segments = std::move(newSegments);
    edit.commit();
    return true;
}

bool Document::arraySegments(const std::vector<int>& segments, const Vec3& delta, int totalCount)
{
    if (segments.empty() || totalCount < 2 || glm::length(delta) <= kWeldTolerance) return false;

    std::vector<int> unique;
    for (int index : segments) {
        if (index < 0 || index >= static_cast<int>(looseEdges_.size())) continue;
        if (std::find(unique.begin(), unique.end(), index) == unique.end()) unique.push_back(index);
    }
    if (unique.empty()) return false;

    ScopedEdit edit(*this, EditLooseEdges | EditSelection);
    std::vector<int> selected = unique;
    for (int copy = 1; copy < totalCount; ++copy) {
        const Vec3 shift = delta * static_cast<double>(copy);
        for (int index : unique) {
            Segment segment = looseEdges_[static_cast<std::size_t>(index)];
            segment.a += shift;
            segment.b += shift;
            looseEdges_.push_back(segment);
            selected.push_back(static_cast<int>(looseEdges_.size()) - 1);
        }
    }
    selection_.clear();
    selection_.segments = std::move(selected);
    edit.commit();
    return true;
}

bool Document::copySegmentsRotated(const std::vector<Segment>& segments, const Vec3& pivot,
                                   const Vec3& axis, double radians)
{
    if (segments.empty() || !std::isfinite(radians) || std::abs(radians) <= kGeometryEpsilon ||
        glm::length(axis) <= kGeometryEpsilon)
        return false;
    const Vec3 normal = glm::normalize(axis);

    ScopedEdit edit(*this, EditLooseEdges | EditSelection);
    std::vector<int> newSegments;
    for (const Segment& segment : segments) {
        Segment copy = segment;
        copy.a = rotatePointAround(segment.a, pivot, normal, radians);
        copy.b = rotatePointAround(segment.b, pivot, normal, radians);
        looseEdges_.push_back(copy);
        newSegments.push_back(static_cast<int>(looseEdges_.size()) - 1);
    }
    selection_.clear();
    selection_.segments = std::move(newSegments);
    edit.commit();
    return true;
}

bool Document::arraySegmentsRotated(const std::vector<int>& segments, const Vec3& pivot,
                                    const Vec3& axis, double step, int totalCount)
{
    if (segments.empty() || totalCount < 2 || !std::isfinite(step) ||
        std::abs(step) <= kGeometryEpsilon || glm::length(axis) <= kGeometryEpsilon)
        return false;
    const Vec3 normal = glm::normalize(axis);

    std::vector<int> unique;
    for (int index : segments) {
        if (index < 0 || index >= static_cast<int>(looseEdges_.size())) continue;
        if (std::find(unique.begin(), unique.end(), index) == unique.end()) unique.push_back(index);
    }
    if (unique.empty()) return false;

    ScopedEdit edit(*this, EditLooseEdges | EditSelection);
    std::vector<int> selected = unique;
    for (int copy = 1; copy < totalCount; ++copy) {
        const double angle = step * static_cast<double>(copy);
        for (int index : unique) {
            const Segment& source = looseEdges_[static_cast<std::size_t>(index)];
            Segment segment = source;
            segment.a = rotatePointAround(source.a, pivot, normal, angle);
            segment.b = rotatePointAround(source.b, pivot, normal, angle);
            looseEdges_.push_back(segment);
            selected.push_back(static_cast<int>(looseEdges_.size()) - 1);
        }
    }
    selection_.clear();
    selection_.segments = std::move(selected);
    edit.commit();
    return true;
}

bool Document::copyPoints(const std::vector<Vec3>& positions, const Vec3& delta)
{
    if (positions.empty() || glm::length(delta) <= kWeldTolerance) return false;

    ScopedEdit edit(*this, EditPoints | EditSelection);
    // A point marker already at the spot (or a second copy in this batch) is
    // not added: the saved file refuses duplicate points, and two markers on
    // one spot cannot be told apart in the viewport.
    const auto occupied = [this](const Vec3& point) {
        for (const PointMarker& marker : points_)
            if (glm::distance(marker.position, point) <= kWeldTolerance) return true;
        return false;
    };
    std::vector<int> newPoints;
    for (const Vec3& position : positions) {
        const Vec3 moved = position + delta;
        if (!std::isfinite(moved.x) || !std::isfinite(moved.y) || !std::isfinite(moved.z))
            continue;
        if (occupied(moved)) continue;
        points_.push_back(PointMarker{moved});
        newPoints.push_back(static_cast<int>(points_.size()) - 1);
    }
    if (newPoints.empty()) {
        edit.abort();
        return false;
    }
    selection_.clear();
    selection_.points = std::move(newPoints);
    edit.commit();
    return true;
}

bool Document::arrayPoints(const std::vector<int>& points, const Vec3& delta, int totalCount)
{
    if (points.empty() || totalCount < 2 || glm::length(delta) <= kWeldTolerance) return false;

    std::vector<int> unique;
    for (int index : points) {
        if (index < 0 || index >= static_cast<int>(points_.size())) continue;
        if (std::find(unique.begin(), unique.end(), index) == unique.end()) unique.push_back(index);
    }
    if (unique.empty()) return false;

    ScopedEdit edit(*this, EditPoints | EditSelection);
    const auto occupied = [this](const Vec3& point) {
        for (const PointMarker& marker : points_)
            if (glm::distance(marker.position, point) <= kWeldTolerance) return true;
        return false;
    };
    std::vector<int> selected = unique;
    for (int copy = 1; copy < totalCount; ++copy) {
        const Vec3 shift = delta * static_cast<double>(copy);
        for (int index : unique) {
            const Vec3 moved = points_[static_cast<std::size_t>(index)].position + shift;
            if (occupied(moved)) continue;
            points_.push_back(PointMarker{moved});
            selected.push_back(static_cast<int>(points_.size()) - 1);
        }
    }
    selection_.clear();
    selection_.points = std::move(selected);
    edit.commit();
    return true;
}

int Document::copySelectionToClipboard()
{
    std::vector<ClipboardFace> taken;
    for (int face : selection_.faces) {
        if (face < 0 || face >= mesh_.faceCount()) continue;
        const std::vector<std::vector<int>> loops = mesh_.faceLoops(face);
        if (loops.empty() || loops.front().size() < 3) continue;

        ClipboardFace record;
        for (std::size_t loop = 0; loop < loops.size(); ++loop) {
            std::vector<Vec3> points;
            points.reserve(loops[loop].size());
            for (int vertex : loops[loop]) {
                if (vertex < 0 || vertex >= mesh_.vertexCount()) {
                    points.clear();
                    break;
                }
                points.push_back(mesh_.vertices()[vertex].position);
            }
            if (points.size() < 3) {
                record.outer.clear();
                break;
            }
            if (loop == 0) {
                record.outer = std::move(points);
                record.outerVertices = loops[loop];
            } else {
                record.holes.push_back(std::move(points));
                record.holeVertices.push_back(loops[loop]);
            }
        }
        if (record.outer.size() < 3) continue;

        record.hasColor = mesh_.hasFaceColor(face);
        if (record.hasColor) record.color = mesh_.faceColor(face);
        record.finish = mesh_.faceFinish(face);
        record.grain = faceGrainOverride(face);
        taken.push_back(std::move(record));
    }

    std::vector<ClipboardInstance> takenInstances;
    for (int instanceId : selection_.instances) {
        const ComponentInstance* instance = componentInstance(instanceId);
        if (!instance || instance->baseOccurrence) continue;
        takenInstances.push_back(ClipboardInstance{instance->componentId, instance->parentId,
                                                   instance->transform, instance->name});
    }

    clipboard_ = std::move(taken);
    clipboardInstances_ = std::move(takenInstances);
    return static_cast<int>(clipboard_.size() + clipboardInstances_.size());
}

bool Document::clipboardBounds(Vec3& low, Vec3& high) const
{
    if (clipboardEmpty()) return false;
    bool any = false;
    const auto extend = [&low, &high, &any](const Vec3& point) {
        if (!any) {
            low = high = point;
            any = true;
        } else {
            low = glm::min(low, point);
            high = glm::max(high, point);
        }
    };
    for (const ClipboardFace& record : clipboard_) {
        for (const Vec3& point : record.outer) extend(point);
        for (const std::vector<Vec3>& hole : record.holes)
            for (const Vec3& point : hole) extend(point);
    }
    for (const ClipboardInstance& record : clipboardInstances_) {
        forEachComponentOccurrence(
            *this, record.componentId, record.transform,
            [&](const Component& component, const InstanceTransform& world) {
                for (int member : component.faceIds) {
                    const int face = mesh_.faceIndexById(member);
                    if (face < 0) continue;
                    for (const std::vector<int>& loop : mesh_.faceLoops(face)) {
                        for (int vertex : loop) {
                            if (vertex < 0 || vertex >= mesh_.vertexCount()) continue;
                            extend(world.applyPoint(
                                mesh_.vertices()[static_cast<std::size_t>(vertex)].position));
                        }
                    }
                }
            });
    }
    return any;
}

bool Document::pasteClipboard(const Vec3& delta)
{
    if (clipboardEmpty() || glm::length(delta) <= kWeldTolerance) return false;

    const bool hasFaces = !clipboard_.empty();
    const bool hasInstances = !clipboardInstances_.empty();
    unsigned mask = EditSelection;
    if (hasFaces) mask |= EditMesh | EditFaceGrain;
    if (hasInstances) mask |= EditComponents;
    ScopedEdit edit(*this, mask);

    std::vector<int> newFaces;
    if (hasFaces) {
        Mesh pasted = mesh_;
        // A pasted corner is the source vertex it came from, not any vertex at
        // the same spot. Distinct source vertices can share a position (two
        // parts that touch along a seam); welding them by position makes the
        // pasted faces share an edge in the same direction and the face fails
        // to add. Mapping the original vertex ids keeps the topology intact.
        std::unordered_map<int, int> pastedVertexMap;
        const auto vertexFor = [&pasted, &pastedVertexMap, &delta](int source,
                                                                   const Vec3& point) {
            if (source >= 0) {
                const auto found = pastedVertexMap.find(source);
                if (found != pastedVertexMap.end()) return found->second;
            }
            const int vertex = pasted.addVertex(point + delta);
            if (source >= 0) pastedVertexMap[source] = vertex;
            return vertex;
        };
        std::vector<std::pair<int, Vec3>> pastedGrain;
        newFaces.reserve(clipboard_.size());

        for (const ClipboardFace& record : clipboard_) {
            std::vector<int> outer;
            outer.reserve(record.outer.size());
            for (std::size_t i = 0; i < record.outer.size(); ++i) {
                const int source = i < record.outerVertices.size()
                                       ? record.outerVertices[i]
                                       : -1;
                outer.push_back(vertexFor(source, record.outer[i]));
            }

            std::vector<std::vector<int>> holes;
            holes.reserve(record.holes.size());
            for (std::size_t h = 0; h < record.holes.size(); ++h) {
                const std::vector<Vec3>& hole = record.holes[h];
                std::vector<int> indices;
                indices.reserve(hole.size());
                for (std::size_t i = 0; i < hole.size(); ++i) {
                    const int source = h < record.holeVertices.size() &&
                                               i < record.holeVertices[h].size()
                                           ? record.holeVertices[h][i]
                                           : -1;
                    indices.push_back(vertexFor(source, hole[i]));
                }
                holes.push_back(std::move(indices));
            }

            const int face = pasted.addFace(outer, holes);
            if (face < 0) return false;
            if (record.hasColor) pasted.setFaceColor(face, record.color);
            if (record.finish != FaceFinish::Plain) pasted.setFaceFinish(face, record.finish);
            if (glm::length(record.grain) > kGeometryEpsilon)
                pastedGrain.emplace_back(face, record.grain);
            newFaces.push_back(face);
        }

        if (newFaces.empty()) return false;
        mesh_.clear();
        mesh_ = std::move(pasted);
        for (const auto& [face, grain] : pastedGrain) {
            const int id = mesh_.faceId(face);
            if (id >= 0) faceGrains_[id] = grain;
        }
    }

    std::vector<int> newInstances;
    if (hasInstances) {
        const InstanceTransform offset = InstanceTransform::translated(delta);
        for (const ClipboardInstance& record : clipboardInstances_) {
            const auto known = [this](int id) {
                return std::any_of(components_.begin(), components_.end(),
                                   [id](const Component& component) {
                                       return component.id == id;
                                   });
            };
            if (!known(record.componentId)) continue;
            if (record.parentId >= 0 && !known(record.parentId)) continue;
            ComponentInstance copy;
            copy.componentId = record.componentId;
            copy.parentId = record.parentId;
            copy.name = record.name;
            copy.transform = InstanceTransform::compose(offset, record.transform);
            if (!validInstanceTransform(copy.transform)) continue;
            copy.id = nextInstanceId_++;
            componentInstances_.push_back(copy);
            newInstances.push_back(copy.id);
        }
    }

    if (newFaces.empty() && newInstances.empty()) return false;
    selection_.clear();
    selection_.faces = std::move(newFaces);
    selection_.instances = std::move(newInstances);
    edit.commit();
    return true;
}

std::vector<Segment> Document::faceBorderSegments(int face) const
{
    std::vector<Segment> border;
    if (face < 0 || face >= mesh_.faceCount()) return border;

    for (const std::vector<int>& loop : mesh_.faceLoops(face)) {
        if (loop.size() < 2) continue;
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const Vec3& a = mesh_.vertices()[loop[i]].position;
            const Vec3& b = mesh_.vertices()[loop[(i + 1) % loop.size()]].position;
            if (glm::distance(a, b) <= kWeldTolerance) continue;
            border.push_back(Segment{a, b});
        }
    }
    return border;
}

void Document::keepFaceBorder(const std::vector<Segment>& border,
                              const std::vector<Segment>& excluded)
{
    if (border.empty()) return;

    const auto matchesSegment = [](const Segment& a, const Segment& b) {
        const bool same = glm::distance(a.a, b.a) <= kWeldTolerance &&
                          glm::distance(a.b, b.b) <= kWeldTolerance;
        const bool reversed = glm::distance(a.a, b.b) <= kWeldTolerance &&
                              glm::distance(a.b, b.a) <= kWeldTolerance;
        return same || reversed;
    };

    for (const Segment& segment : border) {
        bool skip = false;
        for (const Segment& drop : excluded) {
            if (matchesSegment(drop, segment)) {
                skip = true;
                break;
            }
        }
        if (skip) continue;

        // The border is still part of the model when a neighbouring face uses
        // that line. It may use a longer edge that contains it.
        bool used = false;
        for (const HalfEdge& edge : mesh_.halfEdges()) {
            if (edge.next < 0) continue;
            const Vec3& a = mesh_.vertices()[edge.origin].position;
            const Vec3& b = mesh_.vertices()[mesh_.halfEdges()[edge.next].origin].position;
            if (distanceToSegment(a, b, segment.a, nullptr) <= kOnEdgeTolerance &&
                distanceToSegment(a, b, segment.b, nullptr) <= kOnEdgeTolerance) {
                used = true;
                break;
            }
        }
        if (used) continue;

        bool drawn = false;
        for (const Segment& existing : looseEdges_) {
            if (matchesSegment(existing, segment)) {
                drawn = true;
                break;
            }
        }
        if (!drawn) looseEdges_.push_back(segment);
    }
}

void Document::consumeLooseEdgesUnderFaces()
{
    if (looseEdges_.empty() || mesh_.halfEdges().empty()) return;

    std::vector<Segment> remaining;
    remaining.reserve(looseEdges_.size());
    for (const Segment& segment : looseEdges_) {
        bool covered = false;
        for (const HalfEdge& edge : mesh_.halfEdges()) {
            if (edge.next < 0) continue;
            const Vec3& a = mesh_.vertices()[edge.origin].position;
            const Vec3& b = mesh_.vertices()[mesh_.halfEdges()[edge.next].origin].position;
            if (distanceToSegment(a, b, segment.a, nullptr) <= kOnEdgeTolerance &&
                distanceToSegment(a, b, segment.b, nullptr) <= kOnEdgeTolerance) {
                covered = true;
                break;
            }
        }
        // A line that a kept border and a redrawn face share is the face's edge
        // now; keeping the drawn copy would draw every border twice.
        if (!covered) remaining.push_back(segment);
    }
    looseEdges_ = std::move(remaining);
}

bool Document::eraseFace(int face)
{
    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    const bool closesHost = mesh_.faceFillsOpeningOf(face) >= 0;
    const std::vector<Segment> border = closesHost ? std::vector<Segment>{}
                                                   : faceBorderSegments(face);
    if (!(closesHost ? mesh_.removeFaceMergingOpening(face) : mesh_.removeFace(face)))
        return false;

    if (!closesHost) keepFaceBorder(border);
    reconcileEntities(selected);
    edit.commit();
    return true;
}

bool Document::eraseEdge(int halfEdge)
{
    ScopedEdit edit(*this, EditMesh | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    if (!mesh_.eraseEdge(halfEdge)) return false;

    reconcileEntities(selected);
    edit.commit();
    return true;
}

bool Document::eraseLooseEdge(int index)
{
    if (index < 0 || index >= static_cast<int>(looseEdges_.size())) return false;

    ScopedEdit edit(*this, EditLooseEdges);
    looseEdges_.erase(looseEdges_.begin() + index);
    edit.commit();
    return true;
}

bool Document::addEdge(const Vec3& a, const Vec3& b)
{
    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    if (!addEdgeInternal(a, b)) return false;

    consumeLooseEdgesUnderFaces();
    reconcileEntities(selected);
    edit.commit();
    return true;
}

bool Document::splitEdgeUnderPoint(const Vec3& point)
{
    WB_PROFILE_SCOPE("Document::splitEdgeUnderPoint");
    // A point that lands in the middle of an edge splits it. Without that the
    // geometry leaves a T-junction: no vertex at the point, so it cannot be
    // selected, moved or deleted on its own, an erase near it takes the whole
    // edge with the faces that meet along it, and no loop can close through it.
    if (mesh_.vertexNear(point, kWeldTolerance) >= 0) return false;

    // Cheap axis-aligned rejection before the exact segment distance: most
    // edges in a larger model are nowhere near the point, and this runs for
    // every corner of every added shape.
    const Vec3 low = point - Vec3(kOnEdgeTolerance);
    const Vec3 high = point + Vec3(kOnEdgeTolerance);
    for (int halfEdge = 0; halfEdge < mesh_.halfEdgeCount(); ++halfEdge) {
        const HalfEdge& edge = mesh_.halfEdges()[halfEdge];
        if (edge.next < 0) continue;
        const Vec3 from = mesh_.vertices()[edge.origin].position;
        const Vec3 to = mesh_.vertices()[mesh_.halfEdges()[edge.next].origin].position;
        if (((from.x < low.x && to.x < low.x) || (from.x > high.x && to.x > high.x)) ||
            ((from.y < low.y && to.y < low.y) || (from.y > high.y && to.y > high.y)) ||
            ((from.z < low.z && to.z < low.z) || (from.z > high.z && to.z > high.z)))
            continue;
        if (glm::distance(from, to) <= kOnEdgeTolerance) continue;

        Vec3 closest;
        if (distanceToSegment(from, to, point, &closest) > kOnEdgeTolerance) continue;
        // Only the interior: at an endpoint the vertex is already there.
        if (glm::distance(closest, from) <= kOnEdgeTolerance ||
            glm::distance(closest, to) <= kOnEdgeTolerance)
            continue;
        return mesh_.splitEdge(halfEdge, closest) >= 0;
    }
    return false;
}

std::vector<std::pair<double, double>> Document::cutFacesAlongSegment(const Vec3& start,
                                                                      const Vec3& end)
{
    std::vector<std::pair<double, double>> cutIntervals;
    for (int pass = 0; pass < 32; ++pass) {
        bool cutSomething = false;
        for (int face = 0; face < mesh_.faceCount() && !cutSomething; ++face) {
            const std::vector<std::pair<double, double>> intervals =
                intervalsInsideFace(mesh_, face, start, end);
            for (const auto& interval : intervals) {
                const Vec3 from = start + (end - start) * interval.first;
                const Vec3 to = start + (end - start) * interval.second;
                if (glm::distance(from, to) <= kOnEdgeTolerance) continue;
                if (cutFace(face, from, to)) {
                    cutIntervals.emplace_back(interval.first, interval.second);
                    cutSomething = true;
                    break;
                }
            }
        }
        if (!cutSomething) break;
    }
    return cutIntervals;
}

void Document::addLooseRemainders(
    const Vec3& start, const Vec3& end,
    const std::vector<std::pair<double, double>>& cutIntervals)
{
    if (cutIntervals.empty()) return;
    std::vector<std::pair<double, double>> sorted = cutIntervals;
    for (auto& interval : sorted) {
        interval.first = std::clamp(interval.first, 0.0, 1.0);
        interval.second = std::clamp(interval.second, 0.0, 1.0);
        if (interval.second < interval.first) std::swap(interval.first, interval.second);
    }
    std::sort(sorted.begin(), sorted.end());
    std::vector<std::pair<double, double>> merged;
    for (const auto& interval : sorted) {
        if (interval.second - interval.first <= 1e-9) continue;
        if (merged.empty() || interval.first > merged.back().second + 1e-7)
            merged.push_back(interval);
        else
            merged.back().second = std::max(merged.back().second, interval.second);
    }
    const auto add = [this, &start, &end](double t0, double t1) {
        if (t1 - t0 <= 1e-9) return;
        const Vec3 a = start + (end - start) * t0;
        const Vec3 b = start + (end - start) * t1;
        if (glm::distance(a, b) <= kWeldTolerance) return;
        for (const Segment& existing : looseEdges_) {
            const bool same = glm::distance(existing.a, a) <= kWeldTolerance &&
                              glm::distance(existing.b, b) <= kWeldTolerance;
            const bool reversed = glm::distance(existing.a, b) <= kWeldTolerance &&
                                  glm::distance(existing.b, a) <= kWeldTolerance;
            if (same || reversed) return;
        }
        looseEdges_.push_back(Segment{a, b});
    };
    double cursor = 0.0;
    for (const auto& interval : merged) {
        if (interval.first > cursor + 1e-7) add(cursor, interval.first);
        cursor = std::max(cursor, interval.second);
    }
    if (cursor < 1.0 - 1e-7) add(cursor, 1.0);
}

void Document::cutLooseEdgesAcrossFaces()
{
    if (looseEdges_.empty()) return;
    const std::vector<Segment> segments = looseEdges_;
    looseEdges_.clear();
    for (const Segment& segment : segments) {
        const std::vector<std::pair<double, double>> cutIntervals =
            cutFacesAlongSegment(segment.a, segment.b);
        if (cutIntervals.empty()) {
            looseEdges_.push_back(segment);
            continue;
        }
        addLooseRemainders(segment.a, segment.b, cutIntervals);
    }
}

bool Document::addEdgeInternal(const Vec3& a, const Vec3& b)
{
    const Vec3 start = snap(a);
    const Vec3 end = snap(b);
    if (glm::distance(start, end) <= kWeldTolerance) return false;

    // A line's endpoint that lands in the middle of an edge splits it. Without
    // that the line leaves a T-junction: no vertex at the point, so it cannot be
    // selected, moved or deleted on its own, and an erase near it takes the
    // whole edge and the faces that meet along it. The split happens even when
    // the line itself adds nothing, so the point the user aimed at remains.
    // A split is a change even when the line itself turns out to be already
    // drawn, so it gets its own undo step instead of mutating silently.
    bool split = false;
    if (splitEdgeUnderPoint(start)) split = true;
    if (splitEdgeUnderPoint(end)) split = true;

    // A segment that runs along an existing edge is already there. Storing it
    // again would draw the line twice, leave a stray copy in the saved file and
    // (for a short piece of a boundary) split nothing but insert duplicate
    // collinear vertices.
    for (int halfEdge = 0; halfEdge < mesh_.halfEdgeCount(); ++halfEdge) {
        const HalfEdge& edge = mesh_.halfEdges()[halfEdge];
        if (edge.next < 0) continue;
        const Vec3 edgeA = mesh_.vertices()[edge.origin].position;
        const Vec3 edgeB = mesh_.vertices()[mesh_.halfEdges()[edge.next].origin].position;
        if (distanceToSegment(edgeA, edgeB, start, nullptr) <= kOnEdgeTolerance &&
            distanceToSegment(edgeA, edgeB, end, nullptr) <= kOnEdgeTolerance) {
            // Tracing an edge that is already there is how a missing face is
            // closed: the segment adds nothing, but the loop it completes may
            // still be a face that is not there. Without this, the line tool
            // did nothing on the rim of a hole left by erasing a face.
            return split || healLoops(start, end) > 0;
        }
    }

    // Cutting an existing face is the SketchUp behaviour: the edge becomes real
    // geometry shared by the two halves. A line may span more than one coplanar
    // face, so cut every face it passes through, one at a time. Each cut can
    // renumber the faces, hence the restart by index after every success.
    const std::vector<std::pair<double, double>> cutIntervals =
        cutFacesAlongSegment(start, end);
    if (!cutIntervals.empty()) {
        // The parts of the line outside the faces it cut (the pieces on either
        // side of a circle) stay as drawn lines instead of vanishing.
        addLooseRemainders(start, end, cutIntervals);
        return true;
    }

    for (const Segment& existing : looseEdges_) {
        const bool same = glm::distance(existing.a, start) <= kWeldTolerance &&
                          glm::distance(existing.b, end) <= kWeldTolerance;
        const bool reversed = glm::distance(existing.a, end) <= kWeldTolerance &&
                              glm::distance(existing.b, start) <= kWeldTolerance;
        if (same || reversed) return split;
    }

    looseEdges_.push_back(Segment{start, end});
    // Drawing the edge of an open shell back can close faces that already have
    // every edge but that one. Filling them comes first: what it restores is
    // solid geometry, not a line.
    if (healLoops(start, end) > 0) {
        // The segment is an edge of the restored faces now, so the drawn copy
        // would draw it a second time.
        looseEdges_.pop_back();
        return true;
    }

    closeLoops();
    fillLoosePaths();
    return true;
}

void Document::fillLoopsBeside(int face)
{
    WB_PROFILE_SCOPE("Document::fillLoopsBeside");
    // A face that lands between two empty regions closes both of them: its
    // boundary supplies the seams they were missing. Three faces erased from the
    // top of a slab are restored by drawing the middle one, because the two
    // regions beside it are loops of existing edges that only waited for those
    // seams.
    if (face < 0 || face >= mesh_.faceCount()) return;
    const int first = mesh_.faces()[face].halfEdge;
    if (first < 0) return;

    std::vector<Vec3> boundary;
    std::vector<int> boundaryVertices;
    int edge = first;
    do {
        const HalfEdge& half = mesh_.halfEdges()[edge];
        if (half.next < 0) return;
        boundary.push_back(mesh_.vertices()[half.origin].position);
        boundaryVertices.push_back(half.origin);
        edge = half.next;
    } while (edge >= 0 && edge != first);
    if (boundary.size() < 3) return;

    // A face that touches nothing but its own edges has no empty region beside
    // it. The check keeps an ordinary new face from paying for a search of the
    // whole mesh, which `perf_test` measures.
    bool joined = false;
    for (int vertex : boundaryVertices) {
        for (const HalfEdge& other : mesh_.halfEdges()) {
            if (other.face == face) continue;
            const int otherEnd = other.next >= 0 ? mesh_.halfEdges()[other.next].origin : -1;
            if (other.origin == vertex || otherEnd == vertex) {
                joined = true;
                break;
            }
        }
        if (joined) break;
    }
    if (!joined) return;

    // The walk must not cross the face it is healing beside: going round it
    // finds the face itself, which is already filled, instead of the empty
    // region on the far side of the side being healed.
    for (int pass = 0; pass < 8; ++pass) {
        bool created = false;
        for (std::size_t i = 0; i < boundary.size(); ++i) {
            if (healLoops(boundary[i], boundary[(i + 1) % boundary.size()], face) > 0)
                created = true;
        }
        if (!created) break;
    }
}

int Document::healLoops(const Vec3& a, const Vec3& b, int ignoreFace)
{
    const int faceMark = mesh_.faceCount();
    // Erasing a hard edge (a box corner) takes both faces that met there. When
    // the user draws that edge back, both faces have to return. Each is a flat
    // loop of existing edges closed by the new segment, and the region inside
    // the loop is empty: the face that used to fill it is gone.
    //
    // Drawn lines take part in the walk too. Two faces joined by lines make a
    // loop out of the lines and the faces' own edges; without the loose
    // segments in the graph that loop stayed as bare lines.
    std::vector<Vec3> nodes;
    nodes.reserve(static_cast<std::size_t>(mesh_.vertexCount()) + looseEdges_.size() * 2);
    for (int vertex = 0; vertex < mesh_.vertexCount(); ++vertex)
        nodes.push_back(mesh_.vertices()[vertex].position);
    const auto nodeOf = [&nodes](const Vec3& point) {
        for (std::size_t i = 0; i < nodes.size(); ++i)
            if (glm::distance(nodes[i], point) <= kWeldTolerance)
                return static_cast<int>(i);
        nodes.push_back(point);
        return static_cast<int>(nodes.size()) - 1;
    };

    const int start = nodeOf(a);
    const int end = nodeOf(b);
    if (start == end) return 0;

    std::vector<std::pair<int, int>> looseLinks;
    looseLinks.reserve(looseEdges_.size());
    for (const Segment& segment : looseEdges_)
        looseLinks.emplace_back(nodeOf(segment.a), nodeOf(segment.b));

    const std::vector<HalfEdge>& halfEdges = mesh_.halfEdges();
    std::vector<std::vector<int>> adjacent(nodes.size());
    // The edge whose loops are being restored never takes part in the walk: it
    // is the chord that closes the loop, and stepping straight along it would
    // find a two-vertex loop that fills nothing.
    const auto addLink = [&adjacent, start, end](int from, int to) {
        if (from == to) return;
        if ((from == start && to == end) || (from == end && to == start)) return;
        adjacent[static_cast<std::size_t>(from)].push_back(to);
        adjacent[static_cast<std::size_t>(to)].push_back(from);
    };
    for (const HalfEdge& edge : halfEdges) {
        if (edge.next < 0) continue;
        // The face being healed beside is not part of the walk: a loop around it
        // is already filled, and the region that is missing lies further out.
        if (ignoreFace >= 0 && (edge.face == ignoreFace ||
                                (edge.twin >= 0 && halfEdges[edge.twin].face == ignoreFace)))
            continue;
        addLink(edge.origin, halfEdges[edge.next].origin);
    }
    for (const auto& [from, to] : looseLinks) addLink(from, to);

    const Vec3 direction = b - a;
    int created = 0;
    // Each edge leaving the start point lies in a plane of its own with the new
    // segment; a face to restore lives in one of those planes.
    for (int neighbour : adjacent[static_cast<std::size_t>(start)]) {
        if (neighbour == end) continue;
        const Vec3 cross = glm::cross(direction, nodes[static_cast<std::size_t>(neighbour)] - a);
        if (glm::length(cross) <= kGeometryEpsilon) continue;
        const Vec3 normal = glm::normalize(cross);

        const auto inPlane = [&](int vertex) {
            return std::abs(glm::dot(nodes[static_cast<std::size_t>(vertex)] - a, normal)) <=
                   kOnEdgeTolerance;
        };

        // The shortest walk from the end of the segment back to its start along
        // edges in the plane closes the smallest loop through the new segment,
        // which is the face that was lost.
        std::vector<int> parent(nodes.size(), -1);
        std::queue<int> frontier;
        parent[end] = end;
        frontier.push(end);
        while (!frontier.empty() && parent[start] < 0) {
            const int vertex = frontier.front();
            frontier.pop();
            for (int next : adjacent[static_cast<std::size_t>(vertex)]) {
                if (parent[next] >= 0 || !inPlane(next)) continue;
                parent[next] = vertex;
                frontier.push(next);
            }
        }
        if (parent[start] < 0) continue;

        std::vector<int> loop;
        for (int vertex = start; vertex != end; vertex = parent[vertex]) {
            loop.push_back(vertex);
            if (parent[vertex] == vertex) break;
        }
        if (loop.size() < 2) continue;
        loop.push_back(end);
        if (loop.size() < 3) continue;

        // Only an empty region gets a face. A loop that lies on a face that is
        // still there is a duplicate, not a hole.
        Vec3 centroid(0.0);
        for (int vertex : loop) centroid += nodes[static_cast<std::size_t>(vertex)];
        centroid /= static_cast<double>(loop.size());
        bool occupied = false;
        for (int face = 0; face < mesh_.faceCount() && !occupied; ++face) {
            const std::vector<int> faceLoop = mesh_.faceLoop(face);
            if (faceLoop.size() < 3) continue;
            if (std::abs(glm::dot(centroid - mesh_.vertices()[faceLoop.front()].position,
                                  mesh_.faceNormal(face))) > kOnEdgeTolerance)
                continue;
            occupied = pointInFace(face, centroid);
        }
        if (occupied) continue;

        std::vector<Vec3> polygon;
        polygon.reserve(loop.size());
        for (int vertex : loop) polygon.push_back(nodes[static_cast<std::size_t>(vertex)]);

        // Ground loops point up, the same rule closeLoops uses for loose
        // cycles. Other planes keep the walk order first.
        Vec3 loopNormal(0.0);
        for (std::size_t i = 0; i < polygon.size(); ++i) {
            const Vec3& current = polygon[i];
            const Vec3& next = polygon[(i + 1) % polygon.size()];
            loopNormal.x += (current.y - next.y) * (current.z + next.z);
            loopNormal.y += (current.z - next.z) * (current.x + next.x);
            loopNormal.z += (current.x - next.x) * (current.y + next.y);
        }
        if (loopNormal.z < -kGeometryEpsilon) std::reverse(polygon.begin(), polygon.end());

        // Only one winding is free: the edges around the hole already belong to
        // a face on their other side, and a face may not use a directed edge
        // twice. So try both and keep whichever the mesh accepts.
        int face = mesh_.addFaceWelded(polygon);
        if (face < 0) {
            std::reverse(polygon.begin(), polygon.end());
            face = mesh_.addFaceWelded(polygon);
        }
        // Both windings meet an edge that already has a face on each side: the
        // new face sits on a strut joining two faces of a solid. It still goes
        // in (a flap, as in SketchUp), but the winding matters: the face that
        // is replaced must be the smaller patch the strut covers, never a
        // coplanar neighbour. Pick the winding whose conflicts are the smaller,
        // non-coplanar existing faces; the covered face is dropped below.
        if (face < 0) {
            const Vec3 candidateNormal = [&]() {
                Vec3 n(0.0);
                for (std::size_t i = 0; i < polygon.size(); ++i) {
                    const Vec3& current = polygon[i];
                    const Vec3& next = polygon[(i + 1) % polygon.size()];
                    n.x += (current.y - next.y) * (current.z + next.z);
                    n.y += (current.z - next.z) * (current.x + next.x);
                    n.z += (current.x - next.x) * (current.y + next.y);
                }
                return glm::length(n) > kGeometryEpsilon ? glm::normalize(n) : Vec3(0.0);
            }();
            const long long stride = static_cast<long long>(mesh_.vertexCount()) + 1;
            std::unordered_map<long long, std::vector<int>> directed;
            for (int edge = 0; edge < mesh_.halfEdgeCount(); ++edge) {
                const HalfEdge& half = mesh_.halfEdges()[edge];
                if (half.next < 0 || half.next >= mesh_.halfEdgeCount()) continue;
                const int nextOrigin = mesh_.halfEdges()[half.next].origin;
                if (half.origin < 0 || nextOrigin < 0) continue;
                directed[static_cast<long long>(half.origin) * stride + nextOrigin]
                    .push_back(half.face);
            }
            const auto nodeIndex = [&nodes](const Vec3& point) {
                for (std::size_t i = 0; i < nodes.size(); ++i)
                    if (glm::distance(nodes[i], point) <= kWeldTolerance)
                        return static_cast<int>(i);
                return -1;
            };
            const auto conflictScore = [&](const std::vector<Vec3>& candidate) {
                double score = 0.0;
                for (std::size_t i = 0; i < candidate.size(); ++i) {
                    const int from = nodeIndex(candidate[i]);
                    const int to = nodeIndex(candidate[(i + 1) % candidate.size()]);
                    if (from < 0 || to < 0 || from >= mesh_.vertexCount() || to >= mesh_.vertexCount())
                        continue;
                    const auto found = directed.find(static_cast<long long>(from) * stride + to);
                    if (found == directed.end()) continue;
                    for (int conflicting : found->second) {
                        if (conflicting < 0 || conflicting >= mesh_.faceCount()) continue;
                        const std::vector<int>& faceLoop = mesh_.faceLoop(conflicting);
                        std::vector<Vec3> facePoints;
                        facePoints.reserve(faceLoop.size());
                        for (int vertex : faceLoop)
                            facePoints.push_back(mesh_.vertices()[vertex].position);
                        const double area = std::abs(loopArea(facePoints));
                        const Vec3 faceNormal = mesh_.faceNormal(conflicting);
                        const bool coplanar =
                            !facePoints.empty() &&
                            std::abs(glm::dot(faceNormal, candidateNormal)) > 0.999 &&
                            std::abs(glm::dot(facePoints.front() - candidate.front(), faceNormal)) <=
                                kOnEdgeTolerance;
                        score += coplanar ? 1e6 : area;
                    }
                }
                return score;
            };
            std::vector<Vec3> reversed(polygon.rbegin(), polygon.rend());
            const bool keepCurrent = conflictScore(polygon) <= conflictScore(reversed);
            if (!keepCurrent) polygon = reversed;
            face = mesh_.addFaceWelded(polygon, {}, true);
            if (face < 0) {
                std::reverse(polygon.begin(), polygon.end());
                face = mesh_.addFaceWelded(polygon, {}, true);
            }
        }
        if (face < 0) continue;
        ++created;
    }

    // A face whose every edge is now shared by a new face in the same
    // direction was replaced by those new faces: a strut built between two
    // faces of one solid covers them completely. Drop the covered faces and
    // rebuild, so the new faces stitch to the neighbours instead of standing
    // as non-manifold flaps. A partly covered face stays: it is still part of
    // the old surface.
    if (created > 0 && mesh_.hasNonManifoldEdges()) {
        const std::vector<HalfEdge>& halfEdges = mesh_.halfEdges();
        const long long stride = static_cast<long long>(mesh_.vertexCount()) + 1;
        std::unordered_map<long long, std::vector<int>> directed;
        directed.reserve(halfEdges.size());
        for (int edge = 0; edge < mesh_.halfEdgeCount(); ++edge) {
            const HalfEdge& half = halfEdges[static_cast<std::size_t>(edge)];
            if (half.next < 0 || half.next >= mesh_.halfEdgeCount()) continue;
            const int nextOrigin = halfEdges[static_cast<std::size_t>(half.next)].origin;
            if (half.origin < 0 || nextOrigin < 0) continue;
            directed[static_cast<long long>(half.origin) * stride + nextOrigin].push_back(edge);
        }
        std::vector<int> covered;
        for (int face = 0; face < faceMark; ++face) {
            bool replaced = true;
            bool hasEdges = false;
            for (const std::vector<int>& loop : mesh_.faceLoops(face)) {
                const int count = static_cast<int>(loop.size());
                for (int i = 0; i < count && replaced; ++i) {
                    const int from = loop[static_cast<std::size_t>(i)];
                    const int to = loop[static_cast<std::size_t>((i + 1) % count)];
                    hasEdges = true;
                    bool matched = false;
                    const auto found = directed.find(static_cast<long long>(from) * stride + to);
                    if (found != directed.end()) {
                        for (int edge : found->second) {
                            if (halfEdges[static_cast<std::size_t>(edge)].face != face) {
                                matched = true;
                                break;
                            }
                        }
                    }
                    if (!matched) replaced = false;
                }
                if (!replaced) break;
            }
            if (hasEdges && replaced) covered.push_back(face);
        }
        if (!covered.empty()) mesh_.removeFaces(covered);
    }

    return created;
}

bool Document::addPolyline(const std::vector<Vec3>& points, bool softenSegments)
{
    if (points.size() < 2) return false;

    ScopedEdit edit(*this, EditMesh | EditLooseEdges | EditGroups | EditComponents | EditSelection);
    const SelectionIds selected = selectionIds();
    bool changed = false;
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        if (addEdgeInternal(points[i], points[i + 1])) changed = true;
    }
    if (!changed) return false;

    consumeLooseEdgesUnderFaces();
    if (softenSegments) softenCurveEdges(points, false);
    reconcileEntities(selected);
    edit.commit();
    return true;
}

bool Document::setFaceFinishes(const std::vector<int>& faces, FaceFinish finish)
{
    std::vector<int> ids;
    for (int face : faces) {
        const int id = mesh_.faceId(face);
        if (id >= 0 && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    }
    if (ids.empty()) return false;

    ScopedEdit edit(*this, EditMesh);
    bool changed = false;
    for (int id : ids) {
        const int face = mesh_.faceIndexById(id);
        if (face < 0 || mesh_.faceFinish(face) == finish) continue;
        mesh_.setFaceFinish(face, finish);
        changed = true;
    }
    if (!changed) return false;

    edit.commit();
    return true;
}

bool Document::setFaceColors(const std::vector<int>& faces, const Vec3& color)
{
    std::vector<int> ids;
    for (int face : faces) {
        const int id = mesh_.faceId(face);
        if (id >= 0 && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    }
    if (ids.empty()) return false;

    ScopedEdit edit(*this, EditMesh);
    bool changed = false;
    for (int id : ids) {
        const int face = mesh_.faceIndexById(id);
        if (face < 0) continue;
        if (mesh_.hasFaceColor(face) && mesh_.faceColor(face) == color) continue;
        mesh_.setFaceColor(face, color);
        changed = true;
    }
    if (!changed) return false;

    edit.commit();
    return true;
}

bool Document::setEdgeSmoothing(const std::vector<int>& edges, bool smooth)
{
    std::vector<int> ids;
    for (int edge : edges) {
        const int id = mesh_.edgeId(edge);
        if (id >= 0 && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    }
    if (ids.empty()) return false;

    ScopedEdit edit(*this, EditMesh);
    bool changed = false;
    for (int id : ids) {
        const int halfEdge = mesh_.halfEdgeByEdgeId(id);
        if (halfEdge < 0 || mesh_.isEdgeSmooth(halfEdge) == smooth) continue;
        mesh_.setEdgeSmooth(halfEdge, smooth);
        changed = true;
    }
    if (!changed) return false;

    edit.commit();
    return true;
}

bool Document::clearFaceColors(const std::vector<int>& faces)
{
    std::vector<int> ids;
    for (int face : faces) {
        const int id = mesh_.faceId(face);
        if (id >= 0 && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    }
    if (ids.empty()) return false;

    ScopedEdit edit(*this, EditMesh);
    bool changed = false;
    for (int id : ids) {
        const int face = mesh_.faceIndexById(id);
        if (face < 0 || !mesh_.hasFaceColor(face)) continue;
        mesh_.clearFaceColor(face);
        changed = true;
    }
    if (!changed) return false;

    edit.commit();
    return true;
}

bool Document::applyMaterial(const std::vector<int>& faces, const Material& material)
{
    std::vector<int> ids;
    for (int face : faces) {
        const int id = mesh_.faceId(face);
        if (id >= 0 && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    }
    if (ids.empty()) return false;

    ScopedEdit edit(*this, EditMesh);
    bool changed = false;
    for (int id : ids) {
        const int face = mesh_.faceIndexById(id);
        if (face < 0) continue;

        const bool hadColor = mesh_.hasFaceColor(face);
        const bool hadFinish = mesh_.faceFinish(face) != FaceFinish::Plain;
        switch (material.kind) {
        case Material::Kind::None:
            if (!hadColor && !hadFinish) continue;
            mesh_.clearFaceColor(face);
            mesh_.setFaceFinish(face, FaceFinish::Plain);
            break;
        case Material::Kind::Color:
            if (hadColor && mesh_.faceColor(face) == material.color && !hadFinish) continue;
            mesh_.setFaceColor(face, material.color);
            mesh_.setFaceFinish(face, FaceFinish::Plain);
            break;
        case Material::Kind::Finish:
            if (mesh_.faceFinish(face) == material.finish && !hadColor) continue;
            mesh_.setFaceFinish(face, material.finish);
            mesh_.clearFaceColor(face);
            break;
        }
        changed = true;
    }
    if (!changed) return false;

    edit.commit();
    return true;
}

int Document::closeLoops()
{
    int created = 0;
    bool progress = true;

    while (progress) {
        progress = false;
        if (looseEdges_.size() < 3) break;

        // Weld the segment endpoints into graph nodes. Document-scale counts are
        // small enough that a linear search is honest and obviously correct.
        std::vector<Vec3> nodes;
        const auto nodeOf = [&nodes](const Vec3& point) {
            for (std::size_t i = 0; i < nodes.size(); ++i) {
                if (glm::distance(nodes[i], point) <= kWeldTolerance)
                    return static_cast<int>(i);
            }
            nodes.push_back(point);
            return static_cast<int>(nodes.size()) - 1;
        };

        struct Link {
            int a = -1;
            int b = -1;
            int segment = -1;
        };
        std::vector<Link> links;
        links.reserve(looseEdges_.size());
        for (std::size_t i = 0; i < looseEdges_.size(); ++i) {
            links.push_back(Link{nodeOf(looseEdges_[i].a), nodeOf(looseEdges_[i].b),
                                 static_cast<int>(i)});
        }

        for (std::size_t candidate = 0; candidate < links.size() && !progress; ++candidate) {
            const int from = links[candidate].a;
            const int to = links[candidate].b;
            if (from == to) continue;

            std::vector<int> parentNode(nodes.size(), -1);
            std::vector<int> parentLink(nodes.size(), -1);
            std::vector<char> visited(nodes.size(), 0);
            std::queue<int> frontier;
            frontier.push(to);
            visited[to] = 1;

            while (!frontier.empty()) {
                const int node = frontier.front();
                frontier.pop();
                if (node == from) break;

                for (std::size_t j = 0; j < links.size(); ++j) {
                    if (j == candidate) continue;
                    const Link& link = links[j];
                    int next = -1;
                    if (link.a == node) next = link.b;
                    else if (link.b == node) next = link.a;
                    if (next < 0 || visited[next]) continue;
                    visited[next] = 1;
                    parentNode[next] = node;
                    parentLink[next] = static_cast<int>(j);
                    frontier.push(next);
                }
            }
            if (!visited[from]) continue;

            // Walk back from `from` to `to`, collecting the path.
            std::vector<int> chain;
            std::vector<int> used;
            used.push_back(links[candidate].segment);
            int node = from;
            bool broken = false;
            while (node != to) {
                chain.push_back(node);
                const int link = parentLink[node];
                if (link < 0) {
                    broken = true;
                    break;
                }
                used.push_back(links[link].segment);
                node = parentNode[node];
            }
            if (broken) continue;
            chain.push_back(to);
            std::reverse(chain.begin(), chain.end());  // to .. from

            std::vector<Vec3> polygon;
            polygon.push_back(nodes[from]);
            for (std::size_t i = 0; i + 1 < chain.size(); ++i) polygon.push_back(nodes[chain[i]]);
            if (polygon.size() < 3) continue;

            // Faces are planar by definition, so a non-planar loop stays loose.
            Vec3 normal(0.0);
            for (std::size_t i = 0; i < polygon.size(); ++i) {
                const Vec3& current = polygon[i];
                const Vec3& next = polygon[(i + 1) % polygon.size()];
                normal.x += (current.y - next.y) * (current.z + next.z);
                normal.y += (current.z - next.z) * (current.x + next.x);
                normal.z += (current.x - next.x) * (current.y + next.y);
            }
            if (glm::length(normal) <= kGeometryEpsilon) continue;
            normal = glm::normalize(normal);

            bool planar = true;
            for (const Vec3& point : polygon) {
                if (std::abs(glm::dot(point - polygon.front(), normal)) > kOnEdgeTolerance) {
                    planar = false;
                    break;
                }
            }
            if (!planar) continue;

            // Keep ground faces pointing up; otherwise keep the walk order.
            if (normal.z < 0.0) std::reverse(polygon.begin(), polygon.end());

            // The same construction a drawn shape gets: strictly inside a
            // coplanar face the loop splits that face around it, and one that
            // touches or crosses a face boundary is carved into the union with
            // that face. Trying only "inside" left a closed loop sitting on an
            // edge as loose lines, because a separate coplanar face is refused
            // there.
            if (!addFaceInternal(polygon)) continue;

            std::sort(used.begin(), used.end());
            for (auto it = used.rbegin(); it != used.rend(); ++it)
                looseEdges_.erase(looseEdges_.begin() + *it);

            ++created;
            progress = true;
        }
    }

    return created;
}

int Document::fillLoosePaths()
{
    int created = 0;
    bool progress = true;

    while (progress) {
        progress = false;
        if (looseEdges_.size() < 2) break;

        std::vector<Vec3> nodes;
        const auto nodeOf = [&nodes](const Vec3& point) {
            for (std::size_t i = 0; i < nodes.size(); ++i) {
                if (glm::distance(nodes[i], point) <= kWeldTolerance)
                    return static_cast<int>(i);
            }
            nodes.push_back(point);
            return static_cast<int>(nodes.size()) - 1;
        };

        struct Link {
            int a = -1;
            int b = -1;
            int segment = -1;
        };
        std::vector<Link> links;
        links.reserve(looseEdges_.size());
        for (std::size_t i = 0; i < looseEdges_.size(); ++i) {
            const Segment& segment = looseEdges_[i];
            links.push_back(Link{nodeOf(segment.a), nodeOf(segment.b), static_cast<int>(i)});
        }

        std::vector<char> seen(links.size(), 0);
        for (std::size_t seed = 0; seed < links.size() && !progress; ++seed) {
            if (seen[seed]) continue;

            std::vector<int> componentLinks;
            std::vector<char> reached(nodes.size(), 0);
            std::vector<int> stack{links[seed].a};
            reached[links[seed].a] = 1;
            while (!stack.empty()) {
                const int node = stack.back();
                stack.pop_back();
                for (std::size_t j = 0; j < links.size(); ++j) {
                    if (seen[j]) continue;
                    if (links[j].a != node && links[j].b != node) continue;
                    seen[j] = 1;
                    componentLinks.push_back(static_cast<int>(j));
                    const int other = links[j].a == node ? links[j].b : links[j].a;
                    if (!reached[other]) {
                        reached[other] = 1;
                        stack.push_back(other);
                    }
                }
            }
            if (componentLinks.size() < 2) continue;

            std::vector<int> componentNodes;
            componentNodes.reserve(nodes.size());
            for (std::size_t n = 0; n < nodes.size(); ++n)
                if (reached[n]) componentNodes.push_back(static_cast<int>(n));

            std::vector<int> ends;
            bool simple = true;
            for (int node : componentNodes) {
                int degree = 0;
                for (int link : componentLinks) {
                    if (links[link].a == node || links[link].b == node) ++degree;
                }
                if (degree == 1) ends.push_back(node);
                else if (degree != 2) simple = false;
            }
            if (!simple || ends.size() != 2) continue;

            std::vector<int> chainNodes{ends[0]};
            std::vector<int> chainLinks;
            int previous = -1;
            int current = ends[0];
            while (current != ends[1] && chainLinks.size() <= componentLinks.size()) {
                int nextLink = -1;
                for (int link : componentLinks) {
                    if (link == previous) continue;
                    if (links[link].a != current && links[link].b != current) continue;
                    nextLink = link;
                    break;
                }
                if (nextLink < 0) break;
                chainLinks.push_back(nextLink);
                const int other =
                    links[nextLink].a == current ? links[nextLink].b : links[nextLink].a;
                previous = nextLink;
                current = other;
                chainNodes.push_back(current);
            }
            if (current != ends[1] || chainLinks.size() < 2) continue;

            const Vec3 a = nodes[ends[0]];
            const Vec3 b = nodes[ends[1]];
            const auto onBoundary = [this](int face, const Vec3& point) {
                const std::vector<int> loop = mesh_.faceLoop(face);
                for (std::size_t i = 0; i < loop.size(); ++i) {
                    const Vec3& from = mesh_.vertices()[loop[i]].position;
                    const Vec3& to = mesh_.vertices()[loop[(i + 1) % loop.size()]].position;
                    if (distanceToSegment(from, to, point, nullptr) <= kOnEdgeTolerance)
                        return true;
                }
                return false;
            };

            int face = -1;
            for (int candidate = 0; candidate < mesh_.faceCount() && face < 0; ++candidate) {
                if (!onBoundary(candidate, a) || !onBoundary(candidate, b)) continue;
                // A face with an opening is no longer refused outright: the
                // split carries each hole to the half that contains it. The
                // chain still has to stay clear of the openings, which the
                // point tests below enforce.

                const std::vector<int> loop = mesh_.faceLoop(candidate);
                if (loop.size() < 4) continue;
                const Vec3 normal = mesh_.faceNormal(candidate);
                const Vec3 origin = mesh_.vertices()[loop.front()].position;

                bool valid = true;
                for (std::size_t i = 0; i < chainNodes.size() && valid; ++i) {
                    const Vec3& point = nodes[chainNodes[i]];
                    if (std::abs(glm::dot(point - origin, normal)) > kOnEdgeTolerance) {
                        valid = false;
                        break;
                    }
                    if (!pointInFace(candidate, point)) {
                        valid = false;
                        break;
                    }
                    // Only the two ends may touch the boundary. A middle point
                    // on an edge needs a different split and is left loose.
                    if (i > 0 && i + 1 < chainNodes.size() && onBoundary(candidate, point)) {
                        valid = false;
                        break;
                    }
                }

                for (std::size_t i = 0; i + 1 < chainNodes.size() && valid; ++i) {
                    const Vec3 middle =
                        0.5 * (nodes[chainNodes[i]] + nodes[chainNodes[i + 1]]);
                    if (!pointInFace(candidate, middle) || onBoundary(candidate, middle))
                        valid = false;
                }

                if (valid) {
                    const int axis = dominantAxis(normal);
                    std::vector<glm::dvec2> flat;
                    flat.reserve(chainNodes.size());
                    for (int node : chainNodes) flat.push_back(dropAxis(nodes[node], axis));
                    for (std::size_t i = 0; i + 1 < flat.size() && valid; ++i) {
                        for (std::size_t j = i + 2; j + 1 < flat.size(); ++j) {
                            if (segmentsTouch2(flat[i], flat[i + 1], flat[j], flat[j + 1])) {
                                valid = false;
                                break;
                            }
                        }
                    }
                }

                if (valid) face = candidate;
            }
            if (face < 0) continue;

            const int vertexA = boundaryVertexAt(face, a);
            if (vertexA < 0) continue;
            const int vertexB = boundaryVertexAt(face, b);
            if (vertexB < 0 || vertexB == vertexA) continue;

            std::vector<Vec3> path;
            path.reserve(chainNodes.size() - 2);
            for (std::size_t i = 1; i + 1 < chainNodes.size(); ++i)
                path.push_back(nodes[chainNodes[i]]);

            if (!mesh_.splitFaceByPath(face, vertexA, vertexB, path)) continue;

            std::vector<int> segments;
            segments.reserve(chainLinks.size());
            for (int link : chainLinks) segments.push_back(links[link].segment);
            std::sort(segments.begin(), segments.end());
            segments.erase(std::unique(segments.begin(), segments.end()), segments.end());
            for (auto it = segments.rbegin(); it != segments.rend(); ++it)
                looseEdges_.erase(looseEdges_.begin() + *it);

            ++created;
            progress = true;
        }
    }

    return created;
}

void Document::clear()
{
    ScopedEdit edit(*this, EditAll);
    mesh_.clear();
    looseEdges_.clear();
    guides_.clear();
    dimensions_.clear();
    texts_.clear();
    points_.clear();
    groups_.clear();
    components_.clear();
    componentInstances_.clear();
    scenes_.clear();
    hiddenInstances_.clear();
    faceGrains_.clear();
    selection_.clear();
    nextGroupId_ = 1;
    nextComponentId_ = 1;
    nextInstanceId_ = 1;
    nextSceneId_ = 1;
    activeComponent_ = -1;
    edit.commit();
}

// ---------------------------------------------------------------------------
// Undo / redo
// ---------------------------------------------------------------------------

void Document::captureIntoActiveComponent(int firstNewFaceId)
{
    if (activeComponent_ < 0) return;

    Component* component = nullptr;
    for (Component& candidate : components_) {
        if (candidate.id != activeComponent_) continue;
        component = &candidate;
        break;
    }
    if (!component) return;

    for (int face = 0; face < mesh_.faceCount(); ++face) {
        const int id = mesh_.faceId(face);
        if (id < firstNewFaceId) continue;
        if (std::find(component->faceIds.begin(), component->faceIds.end(), id) !=
            component->faceIds.end())
            continue;
        component->faceIds.push_back(id);
    }
}

std::size_t Document::entryBytes(const UndoEntry& entry)
{
    std::size_t bytes = sizeof(UndoEntry);
    if (entry.hasMeshDelta) bytes += entry.meshDelta.memoryFootprint();
    if (entry.looseEdgesChanged) bytes += entry.looseEdges.capacity() * sizeof(Segment);
    if (entry.guidesChanged) bytes += entry.guides.capacity() * sizeof(Segment);
    if (entry.dimensionsChanged) bytes += entry.dimensions.capacity() * sizeof(Dimension);
    if (entry.textsChanged) bytes += entry.texts.capacity() * sizeof(TextLabel);
    if (entry.pointsChanged) bytes += entry.points.capacity() * sizeof(PointMarker);
    if (entry.groupsChanged) bytes += entry.groups.capacity() * sizeof(Group);
    if (entry.componentsChanged) bytes += entry.components.capacity() * sizeof(Component);
    if (entry.instancesChanged)
        bytes += entry.instances.capacity() * sizeof(ComponentInstance);
    if (entry.faceGrainChanged)
        bytes += entry.faceGrain.size() * (sizeof(int) + sizeof(Vec3));
    if (entry.scenesChanged) bytes += entry.scenes.capacity() * sizeof(Scene);
    if (entry.hiddenChanged) bytes += entry.hiddenInstances.capacity() * sizeof(int);
    return bytes;
}

void Document::beginEdit(UndoEntry& entry, unsigned mask)
{
    entry = UndoEntry{};
    if (historySuspended_) return;

    if (mask & EditMesh) {
        entry.hasMeshDelta = true;
        entry.firstNewFaceId = mesh_.nextFaceId();
        mesh_.beginDelta(entry.meshDelta);
    }
    if (mask & EditLooseEdges) {
        entry.looseEdgesChanged = true;
        entry.looseEdges = looseEdges_;
    }
    if (mask & EditGuides) {
        entry.guidesChanged = true;
        entry.guides = guides_;
    }
    if (mask & EditDimensions) {
        entry.dimensionsChanged = true;
        entry.dimensions = dimensions_;
    }
    if (mask & EditTexts) {
        entry.textsChanged = true;
        entry.texts = texts_;
    }
    if (mask & EditPoints) {
        entry.pointsChanged = true;
        entry.points = points_;
    }
    if (mask & EditGroups) {
        entry.groupsChanged = true;
        entry.groups = groups_;
        entry.nextGroupId = nextGroupId_;
    }
    if (mask & EditComponents) {
        entry.componentsChanged = true;
        entry.components = components_;
        entry.nextComponentId = nextComponentId_;
        entry.instancesChanged = true;
        entry.instances = componentInstances_;
        entry.nextInstanceId = nextInstanceId_;
    }
    if (mask & EditSelection) {
        entry.selectionChanged = true;
        entry.selection = selection_;
    }
    if (mask & EditFaceGrain) {
        entry.faceGrainChanged = true;
        entry.faceGrain = faceGrains_;
    }
    if (mask & EditScenes) {
        entry.scenesChanged = true;
        entry.scenes = scenes_;
        entry.nextSceneId = nextSceneId_;
    }
    if (mask & EditHidden) {
        entry.hiddenChanged = true;
        entry.hiddenInstances = hiddenInstances_;
    }
}

void Document::commitEdit(UndoEntry& entry)
{
    WB_PROFILE_SCOPE("Document::commitEdit");
    if (entry.hasMeshDelta) mesh_.endDelta();
    if (historySuspended_) return;

    if (activeComponent_ >= 0 && entry.hasMeshDelta) {
        if (!entry.componentsChanged) {
            entry.componentsChanged = true;
            entry.components = components_;
            entry.nextComponentId = nextComponentId_;
        }
        captureIntoActiveComponent(entry.firstNewFaceId);
    }

    undoBytes_ += entryBytes(entry);
    undo_.push_back(std::move(entry));
    while (undo_.size() > kMaxUndo) {
        undoBytes_ -= entryBytes(undo_.front());
        undo_.erase(undo_.begin());
    }
    // The stack's size is kept as entries come and go: walking the whole
    // history on every commit made adding faces cost more as the model grew.
    while (undo_.size() > 1 && undoBytes_ > kMaxUndoBytes) {
        undoBytes_ -= entryBytes(undo_.front());
        undo_.erase(undo_.begin());
    }

    redo_.clear();
    // Every committed edit moves the revision, so a tool that compares the
    // revision before and after its own command cannot be fooled by an edit
    // path that forgot its touch() call.
    ++revision_;
}

void Document::abortEdit(UndoEntry& entry)
{
    if (entry.hasMeshDelta) mesh_.endDelta();
    if (historySuspended_) return;
    // Put the state back without touching the revision: the edit is abandoned,
    // so nothing changed as far as the document is concerned.
    applyUndoEntry(entry, false);
}

void Document::applyUndoEntry(UndoEntry& entry, bool touchRevision)
{
    if (entry.hasMeshDelta) mesh_.toggleDelta(entry.meshDelta);
    if (entry.looseEdgesChanged) std::swap(looseEdges_, entry.looseEdges);
    if (entry.guidesChanged) std::swap(guides_, entry.guides);
    if (entry.dimensionsChanged) std::swap(dimensions_, entry.dimensions);
    if (entry.textsChanged) std::swap(texts_, entry.texts);
    if (entry.pointsChanged) std::swap(points_, entry.points);
    if (entry.groupsChanged) {
        std::swap(groups_, entry.groups);
        std::swap(nextGroupId_, entry.nextGroupId);
    }
    if (entry.componentsChanged) {
        std::swap(components_, entry.components);
        std::swap(nextComponentId_, entry.nextComponentId);
    }
    if (entry.instancesChanged) {
        std::swap(componentInstances_, entry.instances);
        std::swap(nextInstanceId_, entry.nextInstanceId);
    }
    if (entry.selectionChanged) std::swap(selection_, entry.selection);
    if (entry.faceGrainChanged) std::swap(faceGrains_, entry.faceGrain);
    if (entry.scenesChanged) {
        std::swap(scenes_, entry.scenes);
        std::swap(nextSceneId_, entry.nextSceneId);
    }
    if (entry.hiddenChanged) std::swap(hiddenInstances_, entry.hiddenInstances);
    if (touchRevision) touch();
}

bool Document::undo()
{
    WB_PROFILE_SCOPE("Document::undo");
    // An unfinished drag is not on the history stack. Put its geometry back
    // before an earlier step changes the same mesh.
    if (moveInProgress_) cancelMove();
    if (undo_.empty()) return false;

    UndoEntry entry = std::move(undo_.back());
    undo_.pop_back();
    undoBytes_ -= entryBytes(entry);
    applyUndoEntry(entry);
    redo_.push_back(std::move(entry));
    return true;
}

bool Document::redo()
{
    WB_PROFILE_SCOPE("Document::redo");
    if (moveInProgress_) cancelMove();
    if (redo_.empty()) return false;

    UndoEntry entry = std::move(redo_.back());
    redo_.pop_back();
    applyUndoEntry(entry);
    undoBytes_ += entryBytes(entry);
    undo_.push_back(std::move(entry));
    return true;
}

void Document::clearHistory()
{
    undo_.clear();
    redo_.clear();
    undoBytes_ = 0;
}

void Document::bounds(Vec3& min, Vec3& max) const
{
    bool any = false;
    for (const Vertex& vertex : mesh_.vertices()) {
        // A vertex no face uses any more is left over from an erase; it must not
        // keep the model's bounds (and Zoom Extents) out where the old geometry
        // used to be.
        if (vertex.halfEdge < 0) continue;
        if (!any) {
            min = max = vertex.position;
            any = true;
        } else {
            min = glm::min(min, vertex.position);
            max = glm::max(max, vertex.position);
        }
    }
    // Linked and nested copies live outside the base mesh, so their transformed
    // corners are what keeps Zoom Extents and the Properties size covering every
    // rendered occurrence.
    forEachRenderedComponentOccurrence(
        *this, [&](const Component& component, int, const InstanceTransform& world) {
            for (int member : component.faceIds) {
                const int face = mesh_.faceIndexById(member);
                if (face < 0) continue;
                for (const std::vector<int>& loop : mesh_.faceLoops(face)) {
                    for (int vertex : loop) {
                        if (vertex < 0 || vertex >= mesh_.vertexCount()) continue;
                        const Vec3 point = world.applyPoint(mesh_.vertices()[vertex].position);
                        if (!any) {
                            min = max = point;
                            any = true;
                        } else {
                            min = glm::min(min, point);
                            max = glm::max(max, point);
                        }
                    }
                }
            }
        });
    for (const Segment& segment : looseEdges_) {
        for (const Vec3& point : {segment.a, segment.b}) {
            if (!any) {
                min = max = point;
                any = true;
            } else {
                min = glm::min(min, point);
                max = glm::max(max, point);
            }
        }
    }
    for (const Segment& guide : guides_) {
        for (const Vec3& point : {guide.a, guide.b}) {
            if (!any) {
                min = max = point;
                any = true;
            } else {
                min = glm::min(min, point);
                max = glm::max(max, point);
            }
        }
    }
    // A dimension's visible extent is its dimension line, not the anchors: the
    // line is what sits outside the model when one is pulled clear of an edge.
    for (const Dimension& dimension : dimensions_) {
        for (const Vec3& point : {dimension.a + dimension.offset,
                                  dimension.b + dimension.offset}) {
            if (!any) {
                min = max = point;
                any = true;
            } else {
                min = glm::min(min, point);
                max = glm::max(max, point);
            }
        }
    }
    for (const TextLabel& label : texts_) {
        if (!any) {
            min = max = label.position;
            any = true;
        } else {
            min = glm::min(min, label.position);
            max = glm::max(max, label.position);
        }
    }
    for (const PointMarker& point : points_) {
        if (!any) {
            min = max = point.position;
            any = true;
        } else {
            min = glm::min(min, point.position);
            max = glm::max(max, point.position);
        }
    }
    if (!any) min = max = Vec3(0.0);
}

bool Document::selectionLowestZ(double* lowest) const
{
    if (!lowest) return false;

    bool found = false;
    const auto consider = [&](const Vec3& position) {
        if (!found || position.z < *lowest) *lowest = position.z;
        found = true;
    };

    for (int face : selection_.faces) {
        if (face < 0 || face >= mesh_.faceCount()) continue;
        for (const std::vector<int>& loop : mesh_.faceLoops(face)) {
            for (int vertex : loop) {
                if (vertex < 0 || vertex >= mesh_.vertexCount()) continue;
                consider(mesh_.vertices()[vertex].position);
            }
        }
    }
    for (int edge : selection_.edges) {
        if (edge < 0 || edge >= mesh_.halfEdgeCount()) continue;
        const HalfEdge& half = mesh_.halfEdges()[edge];
        if (half.next < 0) continue;
        const int destination = mesh_.halfEdges()[half.next].origin;
        consider(mesh_.vertices()[half.origin].position);
        consider(mesh_.vertices()[destination].position);
    }
    for (int vertex : selection_.vertices) {
        if (vertex < 0 || vertex >= mesh_.vertexCount()) continue;
        consider(mesh_.vertices()[vertex].position);
    }
    for (int point : selection_.points) {
        if (point < 0 || point >= static_cast<int>(points_.size())) continue;
        consider(points_[static_cast<std::size_t>(point)].position);
    }
    for (int segment : selection_.segments) {
        if (segment < 0 || segment >= static_cast<int>(looseEdges_.size())) continue;
        consider(looseEdges_[static_cast<std::size_t>(segment)].a);
        consider(looseEdges_[static_cast<std::size_t>(segment)].b);
    }
    for (int guide : selection_.guides) {
        if (guide < 0 || guide >= static_cast<int>(guides_.size())) continue;
        consider(guides_[static_cast<std::size_t>(guide)].a);
        consider(guides_[static_cast<std::size_t>(guide)].b);
    }
    return found;
}

}  // namespace wb
