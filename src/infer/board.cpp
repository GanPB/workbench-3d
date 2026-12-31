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

/// A face fragment on a cut board end, projected into the end plane's 2D
/// frame: `outer` and any `holes` are closed loops in metres from the centre
/// of the board's bounding end face.
struct EndFootprintFace {
    std::vector<glm::dvec2> outer;
    std::vector<std::vector<glm::dvec2>> holes;
};

double footprintLoopArea2(const std::vector<glm::dvec2>& loop)
{
    double twice = 0.0;
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const glm::dvec2& a = loop[i];
        const glm::dvec2& b = loop[(i + 1) % loop.size()];
        twice += a.x * b.y - a.y * b.x;
    }
    return twice;
}

bool footprintLoopContains(const std::vector<glm::dvec2>& loop, const glm::dvec2& point)
{
    bool inside = false;
    const std::size_t count = loop.size();
    for (std::size_t i = 0, j = count - 1; i < count; j = i++) {
        const glm::dvec2& a = loop[i];
        const glm::dvec2& b = loop[j];
        if (((a.y > point.y) != (b.y > point.y)) &&
            point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

bool footprintContains(const EndFootprintFace& face, const glm::dvec2& point)
{
    if (!footprintLoopContains(face.outer, point)) return false;
    for (const std::vector<glm::dvec2>& hole : face.holes)
        if (footprintLoopContains(hole, point)) return false;
    return true;
}

double footprintSegmentDistance(const glm::dvec2& a, const glm::dvec2& b,
                                const glm::dvec2& point)
{
    const glm::dvec2 ab = b - a;
    const double length2 = glm::dot(ab, ab);
    const double t =
        length2 <= 1e-18 ? 0.0 : std::clamp(glm::dot(point - a, ab) / length2, 0.0, 1.0);
    return glm::length(point - (a + ab * t));
}

double footprintBoundaryDistance(const EndFootprintFace& face, const glm::dvec2& point)
{
    double best = std::numeric_limits<double>::infinity();
    const auto scan = [&](const std::vector<glm::dvec2>& loop) {
        for (std::size_t i = 0; i < loop.size(); ++i)
            best = std::min(best,
                            footprintSegmentDistance(loop[i], loop[(i + 1) % loop.size()], point));
    };
    scan(face.outer);
    for (const std::vector<glm::dvec2>& hole : face.holes) scan(hole);
    return best;
}

bool footprintStrictlyInside(const EndFootprintFace& face, const glm::dvec2& point, double tol)
{
    return footprintContains(face, point) && footprintBoundaryDistance(face, point) > tol;
}

/// A point strictly inside the face's outer loop. A simple polygon's area
/// centroid can fall outside it (a clipped, non-convex complement does), so
/// use the centroid of the first ear triangle instead.
glm::dvec2 footprintInteriorPoint(const EndFootprintFace& face)
{
    const std::vector<glm::dvec2>& loop = face.outer;
    const std::size_t count = loop.size();
    if (count >= 3) {
        const double orientation = footprintLoopArea2(loop) >= 0.0 ? 1.0 : -1.0;
        for (std::size_t i = 0; i < count; ++i) {
            const glm::dvec2& a = loop[(i + count - 1) % count];
            const glm::dvec2& b = loop[i];
            const glm::dvec2& c = loop[(i + 1) % count];
            const double turn = (b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x);
            if (turn * orientation <= 1e-18) continue;
            bool empty = true;
            for (std::size_t j = 0; j < count && empty; ++j) {
                if (j == i || j == (i + count - 1) % count || j == (i + 1) % count) continue;
                const glm::dvec2& p = loop[j];
                const double d1 = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
                const double d2 = (c.x - b.x) * (p.y - b.y) - (c.y - b.y) * (p.x - b.x);
                const double d3 = (a.x - c.x) * (p.y - c.y) - (a.y - c.y) * (p.x - c.x);
                if (d1 * orientation > 1e-18 && d2 * orientation > 1e-18 &&
                    d3 * orientation > 1e-18)
                    empty = false;
            }
            if (empty) return (a + b + c) / 3.0;
        }
    }
    double twice = 0.0;
    glm::dvec2 sum(0.0);
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const glm::dvec2& p = loop[i];
        const glm::dvec2& q = loop[(i + 1) % loop.size()];
        const double cross = p.x * q.y - q.x * p.y;
        twice += cross;
        sum += (p + q) * cross;
    }
    if (std::abs(twice) > 1e-18) return sum / (3.0 * twice);
    glm::dvec2 average(0.0);
    for (const glm::dvec2& p : loop) average += p;
    return loop.empty() ? average : average / static_cast<double>(loop.size());
}

bool footprintSegmentsCross(const glm::dvec2& a, const glm::dvec2& b, const glm::dvec2& c,
                            const glm::dvec2& d, double tol)
{
    const auto side = [](const glm::dvec2& p, const glm::dvec2& q, const glm::dvec2& r) {
        return (q.x - p.x) * (r.y - p.y) - (q.y - p.y) * (r.x - p.x);
    };
    const double s1 = side(a, b, c);
    const double s2 = side(a, b, d);
    const double s3 = side(c, d, a);
    const double s4 = side(c, d, b);
    const double e1 = tol * glm::length(b - a) + 1e-18;
    const double e2 = tol * glm::length(d - c) + 1e-18;
    return ((s1 > e1 && s2 < -e1) || (s1 < -e1 && s2 > e1)) &&
           ((s3 > e2 && s4 < -e2) || (s3 < -e2 && s4 > e2));
}

/// True when any face of `first` overlaps any face of `second` with positive
/// area. Shared boundaries, where two complementary footprints meet, do not
/// count as overlap.
bool footprintsOverlap(const std::vector<EndFootprintFace>& first,
                       const std::vector<EndFootprintFace>& second, double tol)
{
    const auto partLoops = [](const EndFootprintFace& face) {
        std::vector<const std::vector<glm::dvec2>*> result;
        result.push_back(&face.outer);
        for (const std::vector<glm::dvec2>& hole : face.holes) result.push_back(&hole);
        return result;
    };
    for (const EndFootprintFace& a : first) {
        for (const EndFootprintFace& b : second) {
            const auto loopsA = partLoops(a);
            const auto loopsB = partLoops(b);
            for (const std::vector<glm::dvec2>* loopA : loopsA) {
                for (std::size_t i = 0; i < loopA->size(); ++i) {
                    const glm::dvec2& a0 = (*loopA)[i];
                    const glm::dvec2& a1 = (*loopA)[(i + 1) % loopA->size()];
                    for (const std::vector<glm::dvec2>* loopB : loopsB) {
                        for (std::size_t j = 0; j < loopB->size(); ++j) {
                            if (footprintSegmentsCross(a0, a1, (*loopB)[j],
                                                       (*loopB)[(j + 1) % loopB->size()], tol))
                                return true;
                        }
                    }
                }
            }
            for (const std::vector<glm::dvec2>* loopA : loopsA)
                for (const glm::dvec2& p : *loopA)
                    if (footprintStrictlyInside(b, p, tol)) return true;
            for (const std::vector<glm::dvec2>* loopB : loopsB)
                for (const glm::dvec2& p : *loopB)
                    if (footprintStrictlyInside(a, p, tol)) return true;
            if (footprintStrictlyInside(b, footprintInteriorPoint(a), tol)) return true;
            if (footprintStrictlyInside(a, footprintInteriorPoint(b), tol)) return true;
        }
    }
    return false;
}

/// The faces of `shape`'s board that lie on its `endSign` end plane facing
/// outward, in the plane frame (`frameU`, `frameV`) from that face's centre.
std::vector<EndFootprintFace> collectEndFootprint(const Mesh& mesh, const BoardShape& shape,
                                                  int endSign, const Vec3& frameU,
                                                  const Vec3& frameV, double tolerance)
{
    std::vector<EndFootprintFace> faces;
    const Vec3 endCentre = shape.faceCenter(0, endSign);
    const Vec3 outward = shape.axis[0] * static_cast<double>(endSign);
    for (int faceId : shape.faceIds) {
        const int face = mesh.faceIndexById(faceId);
        if (face < 0 || face >= mesh.faceCount()) continue;
        Vec3 normal = mesh.faceNormal(face);
        if (glm::length(normal) <= kGeometryEpsilon) continue;
        normal = glm::normalize(normal);
        if (glm::dot(normal, outward) < 0.999) continue;
        const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
        if (loops.empty() || loops.front().size() < 3) continue;
        bool onPlane = true;
        for (const std::vector<int>& loop : loops) {
            for (int vertex : loop) {
                if (vertex < 0 || vertex >= mesh.vertexCount()) {
                    onPlane = false;
                    break;
                }
                const Vec3 offset = mesh.vertices()[vertex].position - endCentre;
                if (std::abs(glm::dot(offset, shape.axis[0])) > tolerance) {
                    onPlane = false;
                    break;
                }
            }
            if (!onPlane) break;
        }
        if (!onPlane) continue;
        const auto project = [&](const std::vector<int>& loop) {
            std::vector<glm::dvec2> flat;
            flat.reserve(loop.size());
            for (int vertex : loop) {
                const Vec3 offset = mesh.vertices()[vertex].position - endCentre;
                flat.emplace_back(glm::dot(offset, frameU), glm::dot(offset, frameV));
            }
            return flat;
        };
        EndFootprintFace footprint;
        footprint.outer = project(loops.front());
        for (std::size_t i = 1; i < loops.size(); ++i) {
            if (loops[i].size() < 3) continue;
            footprint.holes.push_back(project(loops[i]));
        }
        if (std::abs(footprintLoopArea2(footprint.outer)) <= 1e-14) continue;
        faces.push_back(std::move(footprint));
    }
    return faces;
}

/// Finds the lateral offset along `target.axis[1]` that seats the moving
/// board's cut end against the target's cut end, when their end footprints
/// are exact complements. Returns false when the cut ends do not match.
bool matchCutEnds(const Mesh& mesh, const BoardShape& target, int targetEndSign,
                  const BoardShape& moving, int movingEndSign, double* lateral)
{
    const Vec3 uAxis = target.axis[1];
    const Vec3 vAxis = target.axis[2];
    const double halfU = target.half[1];
    const double halfV = target.half[2];
    const double rectArea = 4.0 * halfU * halfV;
    const double extent = 2.0 * std::max(halfU, halfV);
    if (!(rectArea > kGeometryEpsilon)) return false;
    const double planeTol = std::max(1e-6, extent * 1e-4);
    const double overlapTol = std::max(1e-6, extent * 1e-5);

    const std::vector<EndFootprintFace> targetFaces =
        collectEndFootprint(mesh, target, targetEndSign, uAxis, vAxis, planeTol);
    const std::vector<EndFootprintFace> movingFaces =
        collectEndFootprint(mesh, moving, movingEndSign, uAxis, vAxis, planeTol);
    if (targetFaces.empty() || movingFaces.empty()) return false;

    const auto faceArea = [](const EndFootprintFace& face) {
        double area = 0.5 * std::abs(footprintLoopArea2(face.outer));
        for (const std::vector<glm::dvec2>& hole : face.holes)
            area -= 0.5 * std::abs(footprintLoopArea2(hole));
        return area;
    };
    double targetArea = 0.0;
    for (const EndFootprintFace& face : targetFaces) targetArea += faceArea(face);
    double movingArea = 0.0;
    for (const EndFootprintFace& face : movingFaces) movingArea += faceArea(face);
    const double areaTol = std::max(1e-10, rectArea * 1e-6);
    if (!(targetArea > areaTol) || !(movingArea > areaTol)) return false;
    // Complementary ends tile the cross-section: no more and no less.
    if (std::abs(targetArea + movingArea - rectArea) > areaTol) return false;

    // Candidate offsets come from matching boundary vertices on the same edge
    // of the cross-section, where the cuts' mouths and gaps meet the face
    // edges. Translating one footprint by an amount that lands a boundary
    // vertex on the other's is the only way two exact complements can line up.
    std::vector<double> candidates;
    const auto collect = [&](const std::vector<EndFootprintFace>& faces,
                             std::vector<glm::dvec2>& out) {
        const auto scan = [&](const std::vector<glm::dvec2>& loop) {
            for (const glm::dvec2& p : loop)
                if (std::abs(std::abs(p.y) - halfV) <= planeTol) out.push_back(p);
        };
        for (const EndFootprintFace& face : faces) {
            scan(face.outer);
            for (const std::vector<glm::dvec2>& hole : face.holes) scan(hole);
        }
    };
    std::vector<glm::dvec2> targetBoundary;
    std::vector<glm::dvec2> movingBoundary;
    collect(targetFaces, targetBoundary);
    collect(movingFaces, movingBoundary);
    for (const glm::dvec2& t : targetBoundary) {
        for (const glm::dvec2& m : movingBoundary) {
            if (std::abs(t.y - m.y) > planeTol) continue;
            candidates.push_back(t.x - m.x);
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](double a, double b) {
        if (std::abs(a) != std::abs(b)) return std::abs(a) < std::abs(b);
        return a < b;
    });
    candidates.erase(
        std::unique(candidates.begin(), candidates.end(),
                    [](double a, double b) { return std::abs(a - b) <= 1e-9; }),
        candidates.end());

    const auto withinRectangle = [&](const std::vector<EndFootprintFace>& faces, double shift) {
        const auto check = [&](const std::vector<glm::dvec2>& loop) {
            for (const glm::dvec2& p : loop) {
                if (std::abs(p.x + shift) > halfU + planeTol) return false;
                if (std::abs(p.y) > halfV + planeTol) return false;
            }
            return true;
        };
        for (const EndFootprintFace& face : faces) {
            if (!check(face.outer)) return false;
            for (const std::vector<glm::dvec2>& hole : face.holes)
                if (!check(hole)) return false;
        }
        return true;
    };
    if (!withinRectangle(targetFaces, 0.0)) return false;

    for (double delta : candidates) {
        std::vector<EndFootprintFace> shifted = movingFaces;
        const auto shiftLoop = [&](std::vector<glm::dvec2>& loop) {
            for (glm::dvec2& p : loop) p.x += delta;
        };
        for (EndFootprintFace& face : shifted) {
            shiftLoop(face.outer);
            for (std::vector<glm::dvec2>& hole : face.holes) shiftLoop(hole);
        }
        if (footprintsOverlap(targetFaces, shifted, overlapTol)) continue;
        if (lateral) *lateral = delta;
        return true;
    }
    return false;
}

/// Clips a 2D polygon to the rectangle [-halfU, halfU] x [-halfV, halfV]
/// (Sutherland-Hodgman). Returns the clipped loop, which may be empty.
std::vector<glm::dvec2> clipFootprintToRectangle(const std::vector<glm::dvec2>& polygon,
                                                 double halfU, double halfV)
{
    std::vector<glm::dvec2> current = polygon;
    const auto clipHalfPlane = [&current](const auto& inside, const auto& cross) {
        std::vector<glm::dvec2> next;
        if (current.empty()) return;
        for (std::size_t i = 0; i < current.size(); ++i) {
            const glm::dvec2& a = current[i];
            const glm::dvec2& b = current[(i + 1) % current.size()];
            const bool inA = inside(a);
            const bool inB = inside(b);
            if (inA) next.push_back(a);
            if (inA != inB) next.push_back(cross(a, b));
        }
        current = std::move(next);
    };
    clipHalfPlane([halfU](const glm::dvec2& p) { return p.x >= -halfU; },
                  [halfU](const glm::dvec2& a, const glm::dvec2& b) {
                      const double t = (-halfU - a.x) / (b.x - a.x);
                      return glm::dvec2(-halfU, a.y + (b.y - a.y) * t);
                  });
    clipHalfPlane([halfU](const glm::dvec2& p) { return p.x <= halfU; },
                  [halfU](const glm::dvec2& a, const glm::dvec2& b) {
                      const double t = (halfU - a.x) / (b.x - a.x);
                      return glm::dvec2(halfU, a.y + (b.y - a.y) * t);
                  });
    clipHalfPlane([halfV](const glm::dvec2& p) { return p.y >= -halfV; },
                  [halfV](const glm::dvec2& a, const glm::dvec2& b) {
                      const double t = (-halfV - a.y) / (b.y - a.y);
                      return glm::dvec2(a.x + (b.x - a.x) * t, -halfV);
                  });
    clipHalfPlane([halfV](const glm::dvec2& p) { return p.y <= halfV; },
                  [halfV](const glm::dvec2& a, const glm::dvec2& b) {
                      const double t = (halfV - a.y) / (b.y - a.y);
                      return glm::dvec2(a.x + (b.x - a.x) * t, halfV);
                  });
    return current;
}

/// Outcome of checking a corner joint candidate against the two cut faces.
enum class CornerJointFit { Plain, Mismatch, Fitted };

/// Checks a corner pose where the target's `endSign` end faces the moving
/// board's thickness. A plain pair (no cuts on either face) returns Plain. Two
/// cut faces return Fitted with the lateral offset along `target.axis[1]` only
/// when the target's end depth equals the moving thickness, the moving cut is
/// through (the same open pattern on both broad faces), and the two footprints
/// are exact complements inside the target's end cross-section. Any other
/// combination returns Mismatch, so the snap is not offered for non-matching
/// cuts.
CornerJointFit matchCornerJoint(const Mesh& mesh, const BoardShape& target, int endSign,
                                const BoardShape& moving, int sideSign, double* lateral)
{
    const double halfU = target.half[1];
    const double halfV = target.half[2];
    const double rectArea = 4.0 * halfU * halfV;
    const double extent = 2.0 * std::max(halfU, halfV);
    if (!(rectArea > kGeometryEpsilon)) return CornerJointFit::Mismatch;
    const double planeTol = std::max(1e-6, extent * 1e-4);
    const double overlapTol = std::max(1e-6, extent * 1e-5);

    const double targetDepth = endCutDepth(mesh, target, 0, endSign);
    BoardShape broad = moving;
    std::swap(broad.axis[0], broad.axis[2]);
    std::swap(broad.half[0], broad.half[2]);
    const std::vector<EndFootprintFace> movingPlus =
        collectEndFootprint(mesh, broad, 1, target.axis[1], target.axis[2], planeTol);
    const std::vector<EndFootprintFace> movingMinus =
        collectEndFootprint(mesh, broad, -1, target.axis[1], target.axis[2], planeTol);
    const auto totalArea = [](const std::vector<EndFootprintFace>& faces) {
        double area = 0.0;
        for (const EndFootprintFace& face : faces) {
            area += 0.5 * std::abs(footprintLoopArea2(face.outer));
            for (const std::vector<glm::dvec2>& hole : face.holes)
                area -= 0.5 * std::abs(footprintLoopArea2(hole));
        }
        return area;
    };
    const double broadRectArea = 4.0 * broad.half[1] * broad.half[2];
    const double areaTol = std::max(1e-10, broadRectArea * 1e-6);
    const double plusArea = totalArea(movingPlus);
    const double minusArea = totalArea(movingMinus);
    const bool movingCut = plusArea < broadRectArea - areaTol &&
                           minusArea < broadRectArea - areaTol &&
                           std::abs(plusArea - minusArea) <= areaTol;
    const bool movingWhole = std::abs(plusArea - broadRectArea) <= areaTol &&
                             std::abs(minusArea - broadRectArea) <= areaTol;
    if (targetDepth <= kGeometryEpsilon && movingWhole) return CornerJointFit::Plain;
    if (targetDepth <= kGeometryEpsilon || !movingCut) return CornerJointFit::Mismatch;
    // The target's socket depth must reach exactly through the moving board.
    const double movingThickness = 2.0 * broad.half[0];
    if (std::abs(targetDepth - movingThickness) > 1e-5) return CornerJointFit::Mismatch;

    const std::vector<EndFootprintFace> targetFaces =
        collectEndFootprint(mesh, target, endSign, target.axis[1], target.axis[2], planeTol);
    if (targetFaces.empty()) return CornerJointFit::Mismatch;
    const double targetArea = totalArea(targetFaces);
    if (!(targetArea > areaTol) || targetArea >= rectArea - areaTol)
        return CornerJointFit::Mismatch;
    // The vertical placement of the moving broad face in the corner pose: its
    // length end is flush with the target's thickness face.
    const double verticalShift =
        static_cast<double>(sideSign) * (target.half[2] - moving.half[0]);

    // Candidate lateral offsets line up boundary vertices at the same height.
    std::vector<glm::dvec2> movingBoundary;
    const auto collect = [&](const std::vector<EndFootprintFace>& faces, double shift,
                             std::vector<glm::dvec2>& out) {
        const auto scan = [&](const std::vector<glm::dvec2>& loop) {
            for (const glm::dvec2& p : loop) out.emplace_back(p.x, p.y + shift);
        };
        for (const EndFootprintFace& face : faces) {
            scan(face.outer);
            for (const std::vector<glm::dvec2>& hole : face.holes) scan(hole);
        }
    };
    std::vector<glm::dvec2> targetBoundary;
    collect(targetFaces, 0.0, targetBoundary);
    collect(movingPlus, verticalShift, movingBoundary);
    collect(movingMinus, verticalShift, movingBoundary);
    std::vector<double> candidates;
    for (const glm::dvec2& t : targetBoundary) {
        for (const glm::dvec2& m : movingBoundary) {
            if (std::abs(t.y - m.y) > planeTol) continue;
            if (std::abs(t.y) > halfV + planeTol) continue;
            candidates.push_back(t.x - m.x);
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](double a, double b) {
        if (std::abs(a) != std::abs(b)) return std::abs(a) < std::abs(b);
        return a < b;
    });
    candidates.erase(
        std::unique(candidates.begin(), candidates.end(),
                    [](double a, double b) { return std::abs(a - b) <= 1e-9; }),
        candidates.end());

    for (double delta : candidates) {
        // Clip the moving broad-face material to the target cross-section.
        std::vector<EndFootprintFace> clipped;
        for (const EndFootprintFace& face : movingPlus) {
            std::vector<glm::dvec2> loop = face.outer;
            for (glm::dvec2& p : loop) {
                p.x += delta;
                p.y += verticalShift;
            }
            loop = clipFootprintToRectangle(loop, halfU, halfV);
            if (loop.size() < 3) continue;
            if (std::abs(footprintLoopArea2(loop)) <= 1e-14) continue;
            clipped.push_back({std::move(loop), {}});
        }
        if (clipped.empty()) continue;
        double clippedArea = 0.0;
        for (const EndFootprintFace& face : clipped)
            clippedArea += 0.5 * std::abs(footprintLoopArea2(face.outer));
        if (std::abs(targetArea + clippedArea - rectArea) >
            std::max(areaTol, rectArea * 1e-6))
            continue;
        if (footprintsOverlap(targetFaces, clipped, overlapTol)) continue;

        if (lateral) *lateral = delta;
        return CornerJointFit::Fitted;
    }
    return CornerJointFit::Mismatch;
}

/// The board seen with its two non-thickness axes read either way. A board
/// whose width is longer than its length (a short cut-off piece) still has a
/// cross-section end face that can meet another board's end; sorting by extent
/// puts the longer side first, so both orderings must be offered to a corner
/// match or a matching pair of ends. The penalty ranks the natural sorted
/// ordering ahead of the swapped one when both fit equally well.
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
        case BoardSnapKind::NotchSeat: return "Notch match";
        case BoardSnapKind::None: break;
    }
    return "";
}

std::vector<BoardNotch> boardNotches(const Mesh& mesh, const BoardShape& shape)
{
    std::vector<BoardNotch> notches;
    if (!shape.valid) return notches;
    double low[3] = {0.0, 0.0, 0.0};
    double high[3] = {0.0, 0.0, 0.0};
    for (int k = 0; k < 3; ++k) {
        if (!shapeAxisBounds(mesh, shape, shape.axis[static_cast<std::size_t>(k)], &low[k],
                             &high[k]))
            return notches;
    }
    const double ext[3] = {high[0] - low[0], high[1] - low[1], high[2] - low[2]};
    if (ext[0] <= kGeometryEpsilon || ext[1] <= kGeometryEpsilon ||
        ext[2] <= kGeometryEpsilon)
        return notches;
    const Vec3 lengthAxis = shape.axis[0];
    const Vec3 widthAxis = shape.axis[1];
    const Vec3 thickAxis = shape.axis[2];
    const double depthTolerance = std::max(1e-6, ext[2] * 1e-4);
    const double planeTolerance = std::max(1e-6, std::max(ext[0], ext[1]) * 1e-4);
    const double areaTolerance = std::max(1e-10, ext[0] * ext[1] * 1e-6);

    const auto faceArea = [&mesh](int face) {
        const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
        double area = 0.0;
        for (std::size_t loopIndex = 0; loopIndex < loops.size(); ++loopIndex) {
            const std::vector<int>& loop = loops[loopIndex];
            if (loop.size() < 3) continue;
            Vec3 normal = mesh.faceNormal(face);
            double twice = 0.0;
            for (std::size_t i = 0; i < loop.size(); ++i) {
                const Vec3& p = mesh.vertices()[static_cast<std::size_t>(loop[i])].position;
                const Vec3& q =
                    mesh.vertices()[static_cast<std::size_t>(loop[(i + 1) % loop.size()])].position;
                twice += glm::dot(glm::cross(p, q), normal);
            }
            const double loopArea = 0.5 * std::abs(twice);
            if (loopIndex == 0)
                area += loopArea;
            else
                area = std::max(0.0, area - loopArea);
        }
        return area;
    };

    for (int sign : {-1, 1}) {
        const double facePlane = sign > 0 ? high[2] : low[2];
        // The nearest face parallel to this broad face, strictly inside the
        // board, is the notch floor. A plain face has none.
        double depth = std::numeric_limits<double>::infinity();
        for (int faceId : shape.faceIds) {
            const int face = mesh.faceIndexById(faceId);
            if (face < 0 || face >= mesh.faceCount()) continue;
            Vec3 normal = mesh.faceNormal(face);
            if (glm::length(normal) <= kGeometryEpsilon) continue;
            normal = glm::normalize(normal);
            if (glm::dot(normal, thickAxis) * static_cast<double>(sign) < 0.999) continue;
            const std::vector<int> loop = mesh.faceLoop(face);
            if (loop.empty()) continue;
            const Vec3& point =
                mesh.vertices()[static_cast<std::size_t>(loop.front())].position;
            const double plane = glm::dot(point, thickAxis);
            const double candidate = static_cast<double>(sign) * (facePlane - plane);
            if (candidate > depthTolerance && candidate < ext[2] - depthTolerance)
                depth = std::min(depth, candidate);
        }
        if (!std::isfinite(depth)) continue;

        // Every floor fragment at that depth, bounded along the length and the
        // width. A clean rectangular floor fills its own bounding rectangle.
        double uMin = std::numeric_limits<double>::infinity();
        double uMax = -std::numeric_limits<double>::infinity();
        double vMin = std::numeric_limits<double>::infinity();
        double vMax = -std::numeric_limits<double>::infinity();
        double area = 0.0;
        bool any = false;
        bool onBoard = true;
        for (int faceId : shape.faceIds) {
            const int face = mesh.faceIndexById(faceId);
            if (face < 0 || face >= mesh.faceCount()) continue;
            Vec3 normal = mesh.faceNormal(face);
            if (glm::length(normal) <= kGeometryEpsilon) continue;
            normal = glm::normalize(normal);
            if (glm::dot(normal, thickAxis) * static_cast<double>(sign) < 0.999) continue;
            const std::vector<int> loop = mesh.faceLoop(face);
            if (loop.empty()) continue;
            const Vec3& point =
                mesh.vertices()[static_cast<std::size_t>(loop.front())].position;
            const double plane = glm::dot(point, thickAxis);
            const double candidate = static_cast<double>(sign) * (facePlane - plane);
            if (std::abs(candidate - depth) > depthTolerance) continue;
            area += faceArea(face);
            for (const std::vector<int>& faceLoop : mesh.faceLoops(face)) {
                for (int vertex : faceLoop) {
                    if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
                    const Vec3& position = mesh.vertices()[static_cast<std::size_t>(vertex)].position;
                    const double u = glm::dot(position, lengthAxis);
                    const double v = glm::dot(position, widthAxis);
                    uMin = std::min(uMin, u);
                    uMax = std::max(uMax, u);
                    vMin = std::min(vMin, v);
                    vMax = std::max(vMax, v);
                    if (u < low[0] - planeTolerance || u > high[0] + planeTolerance ||
                        v < low[1] - planeTolerance || v > high[1] + planeTolerance)
                        onBoard = false;
                }
            }
            any = true;
        }
        if (!any || !onBoard) continue;
        const double rectangleArea = (uMax - uMin) * (vMax - vMin);
        if (rectangleArea <= kGeometryEpsilon) continue;
        if (std::abs(area - rectangleArea) > std::max(areaTolerance, rectangleArea * 1e-4))
            continue;
        // A half lap's trench runs across the whole width of the board.
        if (std::abs(vMin - low[1]) > planeTolerance ||
            std::abs(vMax - high[1]) > planeTolerance)
            continue;
        const double width = uMax - uMin;
        if (width <= planeTolerance || width >= ext[0] - planeTolerance) continue;
        BoardNotch notch;
        notch.faceSign = sign;
        notch.depth = depth;
        notch.width = width;
        notch.along = 0.5 * (uMin + uMax) - 0.5 * (low[0] + high[0]);
        notches.push_back(notch);
    }
    return notches;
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
    std::vector<double> normalAreas;
    for (int face : faces) {
        const Vec3 normal = mesh.faceNormal(face);
        if (glm::length(normal) <= kGeometryEpsilon) continue;
        const Vec3 unit = glm::normalize(normal);
        normals.push_back(unit);
        // Face area, so a few large box faces outvote many small cut walls
        // whose normals happen to line up with another orthogonal frame.
        double area = 0.0;
        const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
        for (std::size_t loopIndex = 0; loopIndex < loops.size(); ++loopIndex) {
            const std::vector<int>& loop = loops[loopIndex];
            if (loop.size() < 3) continue;
            double twice = 0.0;
            for (std::size_t i = 0; i < loop.size(); ++i) {
                const Vec3& p = mesh.vertices()[loop[i]].position;
                const Vec3& q = mesh.vertices()[loop[(i + 1) % loop.size()]].position;
                twice += glm::dot(glm::cross(p, q), unit);
            }
            const double loopArea = 0.5 * std::abs(twice);
            if (loopIndex == 0)
                area += loopArea;
            else
                area = std::max(0.0, area - loopArea);
        }
        normalAreas.push_back(area);
    }
    if (normals.size() < 3) return BoardShape{};

    // The frame search tries every pair of face normals. A cut board repeats the
    // same few directions on many small faces (socket walls, pin floors), so the
    // pairs are taken from the distinct directions only: the frames offered are
    // the same, and the search stops growing with the square of the face count.
    std::vector<Vec3> directions;
    directions.reserve(normals.size());
    for (const Vec3& normal : normals) {
        bool duplicate = false;
        for (const Vec3& existing : directions) {
            if (std::abs(glm::dot(normal, existing)) >= 0.999) {
                duplicate = true;
                break;
            }
        }
        if (!duplicate) directions.push_back(normal);
    }
    if (directions.size() < 3) return BoardShape{};

    std::vector<Vec3> points;
    points.reserve(vertices.size());
    for (int vertex : vertices) points.push_back(mesh.vertices()[vertex].position);

    bool found = false;
    std::array<Vec3, 3> bestAxes{};
    double bestAlignedCount = -1.0;
    double bestAlignedArea = -1.0;
    double bestVolume = std::numeric_limits<double>::infinity();
    for (const Vec3& first : directions) {
        for (const Vec3& second : directions) {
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
            double alignedArea = 0.0;
            for (std::size_t normalIndex = 0; normalIndex < normals.size(); ++normalIndex) {
                const Vec3& normal = normals[normalIndex];
                double best = 0.0;
                for (int k = 0; k < 3; ++k)
                    best = std::max(best, std::abs(glm::dot(normal,
                                                           axes[static_cast<std::size_t>(k)])));
                if (best >= 1.0 - kBoardBoxTolerance) {
                    aligned += 1.0;
                    alignedArea += normalAreas[normalIndex];
                }
            }
            const double volume = ext0 * ext1 * ext2;
            // Score by aligned area first: a board cut with a repeated joint
            // adds many small slanted wall faces, and at 45 degrees their
            // normals form an orthogonal frame of their own that can outnumber
            // the true box faces. Area keeps the big box faces in charge.
            if (!found || alignedArea > bestAlignedArea + 1e-12 ||
                (std::abs(alignedArea - bestAlignedArea) <= 1e-12 &&
                 (aligned > bestAlignedCount + 1e-6 ||
                  (std::abs(aligned - bestAlignedCount) <= 1e-6 &&
                   volume < bestVolume - 1e-9)))) {
                found = true;
                bestAlignedCount = aligned;
                bestAlignedArea = alignedArea;
                bestVolume = volume;
                bestAxes = axes;
            }
        }
    }
    if (!found) return BoardShape{};
    if (requireBoardLike && bestAlignedCount < 6.0 - 1e-6) return BoardShape{};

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
        // A component is a collection by another name: its faces form one
        // board too, so a board made into a component keeps snapping.
        const int componentId = document.componentIdForFace(faces.front());
        if (componentId >= 0) {
            const Component* selectedComponent = nullptr;
            for (const Component& component : document.components()) {
                if (component.id == componentId) {
                    selectedComponent = &component;
                    break;
                }
            }
            if (!selectedComponent) return BoardShape{};
            if (selectedComponent->faceIds.size() != faces.size()) return BoardShape{};
            std::set<int> selectedIds;
            for (int face : faces) {
                if (face < 0 || face >= mesh.faceCount()) return BoardShape{};
                if (document.componentIdForFace(face) != componentId) return BoardShape{};
                selectedIds.insert(mesh.faceId(face));
            }
            if (selectedIds.size() != selectedComponent->faceIds.size()) return BoardShape{};
            for (int id : selectedComponent->faceIds) {
                if (selectedIds.find(id) == selectedIds.end()) return BoardShape{};
            }
            if (!facesFormClosedSolid(mesh, faces)) return BoardShape{};
            return boardShapeFromFaces(mesh, faces, -1, selectedComponent->jointPitch, false, true);
        }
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

BoardSnapPrep prepareBoardSnap(const Document& document, const BoardShape& moving)
{
    BoardSnapPrep prepared;
    if (!moving.valid) return prepared;
    const Mesh& targetMesh = document.mesh();
    for (const Group& group : document.groups()) {
        if (group.id == moving.groupId) continue;
        BoardShape shape = boardShapeForMesh(targetMesh, group, group.id);
        if (shape.valid)
            prepared.targets.push_back({std::move(shape), group.id, {}, {}, false});
    }
    // Component boards are targets too: making a board a component does not
    // stop it being a board.
    std::set<int> movingFaceIds;
    for (int faceId : moving.faceIds) movingFaceIds.insert(faceId);
    for (const Component& component : document.components()) {
        if (component.faceIds.empty()) continue;
        bool isMoving = false;
        std::vector<int> faces;
        faces.reserve(component.faceIds.size());
        for (int faceId : component.faceIds) {
            if (movingFaceIds.find(faceId) != movingFaceIds.end()) {
                isMoving = true;
                break;
            }
            const int face = targetMesh.faceIndexById(faceId);
            if (face >= 0 && face < targetMesh.faceCount()) faces.push_back(face);
        }
        if (isMoving || faces.empty()) continue;
        BoardShape shape = boardShapeFromFaces(targetMesh, faces, -1, component.jointPitch,
                                               false, true);
        if (shape.valid)
            prepared.targets.push_back({std::move(shape), -1, {}, {}, false});
    }
    // Ungrouped closed solids are targets too: a drawn or cut board does not
    // have to be grouped to offer a snap to the other piece.
    for (const FaceComponent& component : faceComponents(targetMesh)) {
        if (!component.closed) continue;
        bool isMoving = false;
        bool isGrouped = false;
        for (int face : component.faces) {
            if (movingFaceIds.find(targetMesh.faceId(face)) != movingFaceIds.end()) {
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
            boardShapeFromFaces(targetMesh, component.faces, -1, 0.0, false, true);
        if (shape.valid)
            prepared.targets.push_back({std::move(shape), -1, {}, {}, false});
    }
    prepared.movingVariants = boardAxisVariants(targetMesh, moving);
    prepared.movingNotches = boardNotches(targetMesh, moving);
    for (BoardSnapPrep::Target& target : prepared.targets)
        target.notches = boardNotches(targetMesh, target.shape);
    constexpr double kParallel = 0.999;
    for (BoardSnapPrep::Target& target : prepared.targets) {
        target.variants = boardAxisVariants(targetMesh, target.shape);
        for (std::size_t targetIndex = 0; targetIndex < target.variants.size(); ++targetIndex) {
            const BoardShape& targetAxis = target.variants[targetIndex].shape;
            for (std::size_t movingIndex = 0; movingIndex < prepared.movingVariants.size();
                 ++movingIndex) {
                const BoardShape& movingAxis = prepared.movingVariants[movingIndex].shape;
                const bool sharedWidth =
                    std::abs(glm::dot(movingAxis.axis[1], targetAxis.axis[1])) > kParallel;
                const bool swappedLengths =
                    std::abs(glm::dot(movingAxis.axis[0], targetAxis.axis[2])) > kParallel &&
                    std::abs(glm::dot(movingAxis.axis[2], targetAxis.axis[0])) > kParallel;
                if (!sharedWidth || !swappedLengths) continue;
                constexpr double kCubeTolerance = 1e-6;
                if (std::abs(movingAxis.half[0] - movingAxis.half[2]) <= kCubeTolerance ||
                    std::abs(targetAxis.half[0] - targetAxis.half[2]) <= kCubeTolerance)
                    continue;
                target.cornerMatched = true;
                std::vector<BoardCornerMatch> forwardFits;
                std::vector<BoardCornerMatch> forwardPlains;
                std::vector<BoardCornerMatch> reversedFits;
                for (const int endSign : {-1, 1}) {
                    for (const int sideSign : {-1, 1}) {
                        double lateral = 0.0;
                        const CornerJointFit fit = matchCornerJoint(
                            targetMesh, targetAxis, endSign, movingAxis, sideSign, &lateral);
                        if (fit == CornerJointFit::Fitted) {
                            forwardFits.push_back({static_cast<int>(targetIndex),
                                                   static_cast<int>(movingIndex), endSign,
                                                   sideSign, true, false, lateral});
                        } else if (fit == CornerJointFit::Plain) {
                            forwardPlains.push_back({static_cast<int>(targetIndex),
                                                     static_cast<int>(movingIndex), endSign,
                                                     sideSign, false, false, lateral});
                        }
                        // The moving board may be the one with stopped end
                        // sockets while the target has the through cut on its
                        // broad face. Solve that role swap with the shapes
                        // exchanged; the pose below reverses the translation.
                        double reversedLateral = 0.0;
                        const CornerJointFit reversedFit = matchCornerJoint(
                            targetMesh, movingAxis, endSign, targetAxis, sideSign,
                            &reversedLateral);
                        if (reversedFit == CornerJointFit::Fitted) {
                            reversedFits.push_back({static_cast<int>(targetIndex),
                                                    static_cast<int>(movingIndex), endSign,
                                                    sideSign, true, true, reversedLateral});
                        }
                    }
                }
                // A fitted role-swapped match replaces the plain corner pose
                // that the ordinary direction reports for the same pair.
                if (!forwardFits.empty() || !reversedFits.empty()) {
                    target.cornerMatches.insert(target.cornerMatches.end(),
                                                forwardFits.begin(), forwardFits.end());
                    target.cornerMatches.insert(target.cornerMatches.end(),
                                                reversedFits.begin(), reversedFits.end());
                } else {
                    target.cornerMatches.insert(target.cornerMatches.end(),
                                                forwardPlains.begin(), forwardPlains.end());
                }
            }
        }
    }
    return prepared;
}

BoardSnapCandidate findBoardSnap(const Document& document, const BoardShape& moving,
                                 const BoardSnapPrep& prepared, const Vec3& rawTarget,
                                 const Vec3& rawDelta, const Camera& camera,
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

    // During a live drag the mesh is already at the previous cursor position
    // while `moving` still describes the board where the drag began. Find the
    // shift between the two so end footprints are read from the right place.
    Vec3 movingShift(0.0);
    {
        const Mesh& mesh = document.mesh();
        Vec3 low(std::numeric_limits<double>::max());
        Vec3 high(-std::numeric_limits<double>::max());
        bool any = false;
        for (int faceId : moving.faceIds) {
            const int face = mesh.faceIndexById(faceId);
            if (face < 0 || face >= mesh.faceCount()) continue;
            for (int vertex : mesh.faceLoop(face)) {
                if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
                const Vec3& point = mesh.vertices()[vertex].position;
                low = glm::min(low, point);
                high = glm::max(high, point);
                any = true;
            }
        }
        if (any) movingShift = (low + high) * 0.5 - moving.center;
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

    // True when the cursor is over the target notch: the ray lands inside the
    // floor rectangle (then `cursorPoint` receives the hit, so the notch fires
    // right under the pointer), or the floor centre is only a few pixels from
    // the pointer on screen, so aiming at a small notch does not have to hit
    // its exact quad. Aiming at the notch offers the notch match even when a
    // plain face snap is nearer to the pointer.
    constexpr double kNotchPixels = 12.0;
    const auto cursorOnNotchFloor = [&](const BoardShape& board, const BoardNotch& notch,
                                        const Vec3& floorCentre, Vec3* cursorPoint) {
        const Vec3 normal = board.axis[2];
        const Ray ray = camera.rayThrough(screen);
        const double denominator = glm::dot(ray.dir, normal);
        if (!(std::abs(denominator) < 1e-12)) {
            const double t = glm::dot(floorCentre - ray.origin, normal) / denominator;
            if (t > 0.0) {
                const Vec3 hit = ray.origin + ray.dir * t;
                const Vec3 offset = hit - floorCentre;
                const double extent = std::max({board.half[0], board.half[1], board.half[2]});
                const double tolerance = std::max(1e-6, extent * 1e-3);
                if (std::abs(glm::dot(offset, board.axis[0])) <= notch.width * 0.5 + tolerance &&
                    std::abs(glm::dot(offset, board.axis[1])) <= board.half[1] + tolerance) {
                    if (cursorPoint) *cursorPoint = hit;
                    return true;
                }
            }
        }
        glm::dvec2 projected;
        if (!camera.project(floorCentre, projected)) return false;
        if (glm::distance(projected, screen) > kNotchPixels) return false;
        // The ray missed the floor quad, so the notch still fires at its floor
        // centre: the caller projects this point, and leaving it unset made the
        // snap depend on whatever was on the stack.
        if (cursorPoint) *cursorPoint = floorCentre;
        return true;
    };

    // A `forceCursor` candidate wins the cursor slot whenever it is within
    // kCursorPixels, even when another candidate is nearer to the pointer. It
    // is used for a deliberate aim (the pointer is on the notch floor), so a
    // broad face snap cannot take the slot from under the pointer.
    bool bestCursorForced = false;
    const auto consider = [&](int targetGroup, BoardSnapKind kind, const Vec3& anchor,
                              const Vec3& translation, const Vec3& movingPoint, int priority,
                              bool boardProximity, const Vec3* cursorPoint = nullptr,
                              bool forceCursor = false) {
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
        const bool closer = cursorDistance < bestCursorDistance - 1e-6 ||
                            (std::abs(cursorDistance - bestCursorDistance) <= 1e-6 &&
                             priority > bestCursorPriority);
        const bool cursorWins =
            cursorDistance <= kCursorPixels &&
            (forceCursor ? (!bestCursorForced || closer) : (!bestCursorForced && closer));
        if (cursorWins) {
            bestCursorDistance = cursorDistance;
            bestCursorPriority = priority;
            bestCursorForced = forceCursor;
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

    const std::vector<BoardAxisVariant>& movingVariants = prepared.movingVariants;
    for (const BoardSnapPrep::Target& targetBoard : prepared.targets) {
        const BoardShape& target = targetBoard.shape;
        const int targetGroup = targetBoard.groupId;
        const std::vector<BoardAxisVariant>& targetVariants = targetBoard.variants;

        // Notch match: two hand-cut half laps cross at right angles, one trench
        // opening up and the other down. Their thicknesses match, each trench
        // is as wide as the board that sits in it, and the two floors meet so
        // the boards lie flush. Only translations are offered: both boards must
        // already be turned the right way.
        constexpr double kNotchTolerance = 1e-5;
        for (const BoardNotch& targetNotch : targetBoard.notches) {
            for (const BoardNotch& movingNotch : prepared.movingNotches) {
                if (std::abs(target.half[2] - moving.half[2]) > kNotchTolerance) continue;
                if (std::abs(targetNotch.depth + movingNotch.depth - 2.0 * target.half[2]) >
                    kNotchTolerance)
                    continue;
                const Vec3 u = target.axis[2];
                const double movingThickAlign = glm::dot(moving.axis[2], u);
                if (std::abs(movingThickAlign) < kParallel) continue;
                const double sTarget = static_cast<double>(targetNotch.faceSign);
                const double sMoving =
                    static_cast<double>(movingNotch.faceSign) * movingThickAlign;
                if (sTarget * sMoving >= 0.0) continue;  // both open the same way
                const Vec3 e0 = target.axis[0];
                const Vec3 e1 = target.axis[1];
                const double lengthAlongWidth = glm::dot(moving.axis[0], e1);
                if (std::abs(lengthAlongWidth) < kParallel) continue;
                if (std::abs(glm::dot(moving.axis[1], e0)) < kParallel) continue;
                if (std::abs(2.0 * moving.half[1] - targetNotch.width) > kNotchTolerance)
                    continue;
                if (std::abs(2.0 * target.half[1] - movingNotch.width) > kNotchTolerance)
                    continue;
                const double sideSign = lengthAlongWidth >= 0.0 ? 1.0 : -1.0;
                Vec3 newCenter =
                    target.center + e0 * targetNotch.along - e1 * (movingNotch.along * sideSign);
                const double targetFloor = sTarget * (target.half[2] - targetNotch.depth);
                const double movingFloor = sMoving * (moving.half[2] - movingNotch.depth);
                newCenter += u * (glm::dot(target.center, u) + targetFloor - movingFloor -
                                  glm::dot(newCenter, u));
                const Vec3 targetFloorCentre =
                    target.center + e0 * targetNotch.along + u * targetFloor;
                const Vec3 movingFloorCentre =
                    moving.center + moving.axis[0] * movingNotch.along +
                    moving.axis[2] * (static_cast<double>(movingNotch.faceSign) *
                                      (moving.half[2] - movingNotch.depth));
                Vec3 notchCursor{0.0};
                const bool notchOnCursor =
                    cursorOnNotchFloor(target, targetNotch, targetFloorCentre, &notchCursor);
                consider(targetGroup, BoardSnapKind::NotchSeat, targetFloorCentre,
                         newCenter - moving.center, movingFloorCentre, 7, true,
                         notchOnCursor ? &notchCursor : nullptr, notchOnCursor);
            }
        }

        // Corner seating: a board turned upright around the shared width axis
        // lands at the target's end with each end face flush against the other
        // board's outer broad face. That is the pose a box-joint or dovetail
        // corner needs before the cut ends can interlock; the ordinary
        // translation snaps do not apply when the length and thickness axes have
        // swapped over. Either long axis may be read as the board's length.
        // The valid poses are precomputed with the targets: they depend on the
        // two cut footprints, not on where the cursor is.
        for (const BoardCornerMatch& match : targetBoard.cornerMatches) {
            const BoardShape& targetAxis = targetVariants[match.targetVariant].shape;
            const BoardShape& movingAxis = movingVariants[match.movingVariant].shape;
            const int cornerEndSign = match.reversed ? match.sideSign : match.endSign;
            const int cornerSideSign = match.reversed ? match.endSign : match.sideSign;
            Vec3 newCenter = target.center;
            if (!match.reversed) {
                newCenter += targetAxis.axis[0] *
                             (static_cast<double>(cornerEndSign) *
                              (targetAxis.half[0] - movingAxis.half[2]));
                newCenter += targetAxis.axis[2] *
                             (static_cast<double>(cornerSideSign) *
                              (targetAxis.half[2] - movingAxis.half[0]));
                newCenter += targetAxis.axis[1] * match.lateral;
            } else {
                // Solved as target = moving socket board and moving = target
                // through-cut board, so shift the moving board to the mirror
                // position around the target with the delta negated.
                newCenter -= targetAxis.axis[2] *
                             (static_cast<double>(match.endSign) *
                              (movingAxis.half[0] - targetAxis.half[2]));
                newCenter -= targetAxis.axis[0] *
                             (static_cast<double>(match.sideSign) *
                              (movingAxis.half[2] - targetAxis.half[0]));
                newCenter -= targetAxis.axis[1] * match.lateral;
            }
            const Vec3 corner =
                target.center +
                targetAxis.axis[0] * (static_cast<double>(cornerEndSign) * targetAxis.half[0]) +
                targetAxis.axis[2] * (static_cast<double>(cornerSideSign) * targetAxis.half[2]);
            const Vec3 edgeStart = corner - targetAxis.axis[1] * targetAxis.half[1];
            const Vec3 edgeEnd = corner + targetAxis.axis[1] * targetAxis.half[1];
            const Vec3 anchor = nearestPointOnEdge(camera, edgeStart, edgeEnd, screen);
            // A fitted cut pair also triggers from over the target's cut end
            // face, like the other face-directed snaps. The corner edge sits on
            // the face boundary, so on a narrow end face pointing at the face
            // middle could otherwise be too far from it to offer the snap.
            Vec3 endCursor;
            const bool endOnFace =
                match.fitted && cursorOnFace(targetAxis, 0, cornerEndSign, &endCursor);
            consider(targetGroup, BoardSnapKind::Corner, anchor, newCenter - moving.center,
                     moving.center, 6, true, endOnFace ? &endCursor : nullptr);
        }
        if (targetBoard.cornerMatched) continue;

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

            // Joint seat: offer the interlocked pose only when both cut ends
            // exist at the same depth, their cross-sections match, and their
            // end-plane footprints complement each other exactly. Two boards
            // with the same pitch in their metadata but non-matching cuts
            // must not offer it.
            constexpr double kJointMatchTolerance = 1e-5;
            if (targetDepth > kGeometryEpsilon && movingDepth > kGeometryEpsilon &&
                std::abs(targetDepth - movingDepth) <= kJointMatchTolerance &&
                bestFiniteMismatch && bestMismatch <= kJointMatchTolerance) {
                double lateral = 0.0;
                BoardShape liveM = m;
                liveM.center += movingShift;
                if (matchCutEnds(document.mesh(), t, targetEndSign, liveM, movingEndSign,
                                 &lateral)) {
                    Vec3 newCenter = seatedEnd - m.axis[0] * (m.half[0] * movingEndSign);
                    newCenter += t.axis[1] * lateral;
                    consider(targetGroup, BoardSnapKind::JointSeat, targetEnd,
                             newCenter - moving.center, movingEnd, 5, true,
                             endOnFace ? &endCursor : nullptr);
                }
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

BoardSnapCandidate findBoardSnap(const Document& document, const BoardShape& moving,
                                 const Vec3& rawTarget, const Vec3& rawDelta, const Camera& camera,
                                 const glm::dvec2& screen)
{
    return findBoardSnap(document, moving, prepareBoardSnap(document, moving), rawTarget,
                         rawDelta, camera, screen);
}

}  // namespace wb
