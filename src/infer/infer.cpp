#include "infer.h"
#include "profile/Profile.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace wb {
namespace {

constexpr int kRankEndpoint = 0;
constexpr int kRankMidpoint = 1;
constexpr int kRankOnEdge = 2;
constexpr int kRankDirection = 3;
constexpr int kRankAxis = 4;
constexpr int kRankOnFace = 5;
constexpr int kRankAxisLine = 6;
constexpr int kRankNone = 7;
constexpr double kOppositeEdgeTolerancePixels = 28.0;

int dominantAxis(const Vec3& normal)
{
    const glm::dvec3 magnitude = glm::abs(normal);
    if (magnitude.x >= magnitude.y && magnitude.x >= magnitude.z) return 0;
    if (magnitude.y >= magnitude.z) return 1;
    return 2;
}

glm::dvec2 dropAxis(const Vec3& point, int axis)
{
    if (axis == 0) return {point.y, point.z};
    if (axis == 1) return {point.z, point.x};
    return {point.x, point.y};
}

bool pointOnSegment(const Vec3& a, const Vec3& b, const Vec3& point)
{
    const Vec3 edge = b - a;
    const double lengthSquared = glm::dot(edge, edge);
    if (lengthSquared <= kGeometryEpsilon) return glm::distance(a, point) <= kWeldTolerance;

    const double parameter = glm::dot(point - a, edge) / lengthSquared;
    if (parameter < -1e-9 || parameter > 1.0 + 1e-9) return false;
    return glm::distance(a + edge * std::clamp(parameter, 0.0, 1.0), point) <=
           kWeldTolerance;
}

/// True when the point is on the face: inside the outer loop or on its
/// boundary, and outside every opening (a point on a hole edge belongs to the
/// edge, not to the face surface).
///
/// The rings are walked through the half-edge store rather than through
/// `faceLoops`: this runs once per face for every pick, every hover and every
/// candidate inference, and building the loop vectors allocated two arrays per
/// face per call while picking scans every face.
bool insidePolygon(const Mesh& mesh, int face, const Vec3& normal, const Vec3& point)
{
    if (face < 0 || face >= mesh.faceCount()) return false;

    const auto& halfEdges = mesh.halfEdges();
    const auto& vertices = mesh.vertices();
    const int axis = dominantAxis(normal);
    const glm::dvec2 cursor = dropAxis(point, axis);

    // -1 when the point lies on the ring, 1 when strictly inside, 0 outside.
    const auto ringTest = [&](int start) {
        if (start < 0 || start >= static_cast<int>(halfEdges.size())) return 0;
        bool inside = false;
        int halfEdge = start;
        for (std::size_t guard = 0; guard <= halfEdges.size(); ++guard) {
            const HalfEdge& edge = halfEdges[halfEdge];
            if (edge.origin < 0 || edge.next < 0) return 0;
            const int nextOrigin = halfEdges[edge.next].origin;
            if (nextOrigin < 0) return 0;

            const Vec3& a = vertices[edge.origin].position;
            const Vec3& b = vertices[nextOrigin].position;
            if (pointOnSegment(a, b, point)) return -1;

            const glm::dvec2 pa = dropAxis(a, axis);
            const glm::dvec2 pb = dropAxis(b, axis);
            if ((pa.y > cursor.y) != (pb.y > cursor.y)) {
                const double x = pa.x + (cursor.y - pa.y) / (pb.y - pa.y) * (pb.x - pa.x);
                if (cursor.x < x) inside = !inside;
            }

            halfEdge = edge.next;
            if (halfEdge == start) break;
        }
        return inside ? 1 : 0;
    };

    if (ringTest(mesh.faces()[face].halfEdge) == 0) return false;
    for (int holeStart : mesh.faces()[face].holes)
        if (ringTest(holeStart) != 0) return false;
    return true;
}

/// Camera projection of every mesh vertex, computed once per query. Hovering
/// used to project both ends of every edge independently, and inference plus
/// the tool each built their own table; one cache is shared across the query so
/// the mesh is projected once.
void ensureProjection(PickCache& cache, const Mesh& mesh, const Camera& camera)
{
    const int count = mesh.vertexCount();
    // The revision lets a hover keep the table while the camera stays put; a
    // camera move bumps it, and an edit clears the cache with the rebuild.
    if (cache.mesh == &mesh && cache.camera == &camera &&
        cache.cameraRevision == camera.revision() &&
        cache.screen.size() == static_cast<std::size_t>(count))
        return;
    cache.mesh = &mesh;
    cache.camera = &camera;
    cache.cameraRevision = camera.revision();
    cache.screen.resize(static_cast<std::size_t>(count));
    cache.visible.assign(static_cast<std::size_t>(count), 0);
    for (int vertex = 0; vertex < count; ++vertex) {
        if (camera.project(mesh.vertices()[vertex].position,
                           cache.screen[static_cast<std::size_t>(vertex)]))
            cache.visible[static_cast<std::size_t>(vertex)] = 1;
    }
}

/// The undirected, visible, hard edges whose projected segment passes within
/// `tolerance` pixels of `screen`. Inference and the select tool ask the same
/// question on every hover, over every edge of the model; one scan answers it
/// and both read the list.
void collectNearbyEdges(const Mesh& mesh, const PickCache& projected, const glm::dvec2& screen,
                        double tolerance, std::vector<int>& out,
                        std::vector<double>& distances)
{
    out.clear();
    distances.clear();
    const std::vector<HalfEdge>& edges = mesh.halfEdges();
    // `isEdgeSmooth` is a hash lookup, and most models soften nothing, so a
    // model with no softened edge skips the lookup on every half edge.
    const bool anySmooth = mesh.smoothEdgeCount() > 0;
    const double toleranceSquared = tolerance * tolerance;
    for (int h = 0; h < static_cast<int>(edges.size()); ++h) {
        if (edges[h].twin >= 0 && edges[h].twin < h) continue;
        const int next = edges[h].next;
        if (next < 0) continue;
        // A softened edge is not drawn: it must not hover or pick either.
        if (anySmooth && mesh.isEdgeSmooth(h)) continue;

        const int originIndex = edges[h].origin;
        const int destinationIndex = edges[next].origin;
        if (originIndex < 0 || destinationIndex < 0 ||
            !projected.visible[static_cast<std::size_t>(originIndex)] ||
            !projected.visible[static_cast<std::size_t>(destinationIndex)])
            continue;
        const glm::dvec2& screenA = projected.screen[static_cast<std::size_t>(originIndex)];
        const glm::dvec2& screenB = projected.screen[static_cast<std::size_t>(destinationIndex)];

        // Plain arithmetic: this runs over every edge of the model on a hover,
        // and a Debug build makes each glm call a real call.
        const double abx = screenB.x - screenA.x;
        const double aby = screenB.y - screenA.y;
        const double lengthSquared = abx * abx + aby * aby;
        double t = 0.0;
        if (lengthSquared > 1e-12) {
            t = ((screen.x - screenA.x) * abx + (screen.y - screenA.y) * aby) / lengthSquared;
        }
        if (t < 0.0) t = 0.0;
        else if (t > 1.0) t = 1.0;
        const double offsetX = screenA.x + abx * t - screen.x;
        const double offsetY = screenA.y + aby * t - screen.y;
        const double distanceSquared = offsetX * offsetX + offsetY * offsetY;
        if (distanceSquared > toleranceSquared) continue;
        out.push_back(h);
        distances.push_back(std::sqrt(distanceSquared));
    }
}

/// Fills `cache.nearbyEdges` for one cursor query and returns it. The mesh,
/// the camera revision, the cursor and the tolerance key the list, so the
/// second consumer of the same query reads the first consumer's scan.
const std::vector<int>& nearbyEdges(PickCache& cache, const Mesh& mesh, const Camera& camera,
                                    const glm::dvec2& screen, double tolerance)
{
    if (cache.edgeMesh == &mesh && cache.edgeCamera == &camera &&
        cache.edgeCameraRevision == camera.revision() &&
        cache.edgeVertexCount == mesh.vertexCount() &&
        cache.edgeHalfEdgeCount == mesh.halfEdgeCount() && cache.edgeScreen.x == screen.x &&
        cache.edgeScreen.y == screen.y && cache.edgeTolerance >= tolerance &&
        cache.edgeTolerance > 0.0)
        return cache.nearbyEdges;
    cache.edgeMesh = &mesh;
    cache.edgeCamera = &camera;
    cache.edgeCameraRevision = camera.revision();
    cache.edgeVertexCount = mesh.vertexCount();
    cache.edgeHalfEdgeCount = mesh.halfEdgeCount();
    cache.edgeScreen = screen;
    cache.edgeTolerance = tolerance;
    collectNearbyEdges(mesh, cache, screen, tolerance, cache.nearbyEdges,
                       cache.nearbyEdgeDistances);
    return cache.nearbyEdges;
}

double distanceToSegment(const Vec3& a, const Vec3& b, const Vec3& point)
{
    const Vec3 ab = b - a;
    const double lengthSquared = glm::dot(ab, ab);
    const double t = lengthSquared > kGeometryEpsilon
                         ? std::clamp(glm::dot(point - a, ab) / lengthSquared, 0.0, 1.0)
                         : 0.0;
    return glm::distance(a + ab * t, point);
}

double cross2(const glm::dvec2& a, const glm::dvec2& b)
{
    return a.x * b.y - a.y * b.x;
}

/// Convert a parameter along the projected edge back to the corresponding
/// parameter along the 3D edge. Perspective projection does not preserve the
/// interpolation fraction when the endpoints have different depths.
double worldEdgeParameter(const Camera& camera, const Vec3& a, const Vec3& b,
                          double screenParameter)
{
    if (camera.orthographic()) return screenParameter;

    const glm::dvec3 forward = glm::normalize(camera.target() - camera.eye());
    const double depthA = glm::dot(a - camera.eye(), forward);
    const double depthB = glm::dot(b - camera.eye(), forward);
    const double denominator = depthB + screenParameter * (depthA - depthB);
    if (std::abs(denominator) <= 1e-12) return screenParameter;

    return std::clamp(screenParameter * depthA / denominator, 0.0, 1.0);
}

/// Closest point between the cursor ray and the infinite line through `origin`
/// along `axis`, reported as a screen distance. False when the line is nearly
/// parallel to the view, where no unique point exists, or when the closest
/// point is behind the eye.
bool closestOnAxisLine(const Camera& camera, const InferQuery& query, const Vec3& origin,
                       const Vec3& axis, double maxPixels, SnapHit& hit, double& distance)
{
    const Ray ray = camera.rayThrough(query.screen);
    const double b = glm::dot(axis, ray.dir);
    const double denominator = 1.0 - b * b;
    if (std::abs(denominator) < 1e-9) return false;

    const Vec3 offset = origin - ray.origin;
    const double along = (b * glm::dot(ray.dir, offset) - glm::dot(axis, offset)) / denominator;
    const double depth = (glm::dot(ray.dir, offset) - b * glm::dot(axis, offset)) / denominator;
    if (!(depth > 0.0)) return false;

    const Vec3 point = origin + axis * along;
    glm::dvec2 screen;
    if (!camera.project(point, screen)) return false;

    const double pixels = glm::distance(screen, query.screen);
    if (!(pixels <= maxPixels)) return false;

    hit = SnapHit{};
    hit.valid = true;
    hit.kind = SnapKind::Axis;
    hit.point = point;
    hit.axis = axis;
    distance = pixels;
    return true;
}

/// If the anchor is on a face boundary and the cursor is approaching the
/// opposite boundary, return the boundary hit even when the cursor is still a
/// few pixels inside the face. This makes an off-centre cross-face line as easy
/// to draw as a midpoint-to-midpoint line without magnetising arbitrary points
/// in the middle of a face.
bool oppositeBoundaryHit(const Mesh& mesh, const Camera& camera, const InferQuery& query,
                         SnapHit& result, double& distance)
{
    if (!query.anchor) return false;

    const Ray ray = camera.rayThrough(query.screen);
    bool found = false;
    double bestPixels = std::numeric_limits<double>::max();
    SnapHit bestHit;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        const Vec3 normal = mesh.faceNormal(face);
        const std::vector<int> loop = mesh.faceLoop(face);
        if (loop.size() < 3) continue;
        const Vec3 origin = mesh.vertices()[loop.front()].position;

        bool anchorOnBoundary = false;
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const Vec3& a = mesh.vertices()[loop[i]].position;
            const Vec3& b = mesh.vertices()[loop[(i + 1) % loop.size()]].position;
            if (distanceToSegment(a, b, *query.anchor) <= kWeldTolerance) {
                anchorOnBoundary = true;
                break;
            }
        }
        if (!anchorOnBoundary) continue;

        // Keep the face's half-edges handy for the straight-across guide below
        // and for the ordinary ray-to-boundary fallback that follows.
        std::vector<int> faceEdges;
        const int faceStart = mesh.faces()[face].halfEdge;
        int faceHalfEdge = faceStart;
        for (std::size_t guard = 0; guard <= mesh.halfEdges().size(); ++guard) {
            if (faceHalfEdge < 0 || faceHalfEdge >= static_cast<int>(mesh.halfEdges().size()))
                break;
            if (!mesh.isEdgeSmooth(faceHalfEdge)) faceEdges.push_back(faceHalfEdge);
            const int next = mesh.halfEdges()[faceHalfEdge].next;
            if (next < 0 || next == faceStart) break;
            faceHalfEdge = next;
        }

        // The far boundary may belong to a coplanar face that is not stitched
        // to this one. Ctrl-pulled volumes keep a private copy of their base
        // boundary, so adjacent side faces can be visually continuous while
        // remaining separate topology. Treat all faces in this plane as one
        // drawing region; the cursor tolerance below keeps distant patches from
        // attracting the inference.
        std::vector<int> regionFaces;
        for (int candidate = 0; candidate < mesh.faceCount(); ++candidate) {
            const std::vector<int> candidateLoop = mesh.faceLoop(candidate);
            if (candidateLoop.size() < 3) continue;
            const Vec3 candidateNormal = mesh.faceNormal(candidate);
            if (std::abs(glm::dot(candidateNormal, normal)) <= 1.0 - 1e-6) continue;
            const Vec3 candidateOrigin = mesh.vertices()[candidateLoop.front()].position;
            if (std::abs(glm::dot(candidateOrigin - origin, normal)) > kWeldTolerance) continue;
            regionFaces.push_back(candidate);
        }

        std::vector<int> regionEdges;
        for (int regionFace : regionFaces) {
            const int regionStart = mesh.faces()[regionFace].halfEdge;
            int halfEdge = regionStart;
            for (std::size_t guard = 0; guard <= mesh.halfEdges().size(); ++guard) {
                if (halfEdge < 0 || halfEdge >= static_cast<int>(mesh.halfEdges().size()))
                    break;
                if (!mesh.isEdgeSmooth(halfEdge)) regionEdges.push_back(halfEdge);
                const int next = mesh.halfEdges()[halfEdge].next;
                if (next < 0 || next == regionStart) break;
                halfEdge = next;
            }
        }

        // When the cursor is close to the point where a perpendicular from the
        // anchor's edge meets the opposite boundary, prefer that exact point.
        // A generic on-edge snap otherwise wins first and produces a line that
        // is visibly skewed even though the cursor is asking for a straight
        // cross-face segment.
        double straightDistance = std::numeric_limits<double>::max();
        int straightEdge = -1;
        Vec3 straightPoint{0.0};
        const int projectionAxis = dominantAxis(mesh.faceNormal(face));
        const glm::dvec2 anchor2 = dropAxis(*query.anchor, projectionAxis);
        for (int sourceHalfEdge : faceEdges) {
            const HalfEdge& source = mesh.halfEdges()[sourceHalfEdge];
            if (source.next < 0) continue;
            const int sourceDestination = mesh.halfEdges()[source.next].origin;
            if (source.origin < 0 || sourceDestination < 0) continue;

            const Vec3 sourceA3 = mesh.vertices()[source.origin].position;
            const Vec3 sourceB3 = mesh.vertices()[sourceDestination].position;
            if (distanceToSegment(sourceA3, sourceB3, *query.anchor) > kWeldTolerance)
                continue;

            const glm::dvec2 sourceVector = dropAxis(sourceB3, projectionAxis) -
                                            dropAxis(sourceA3, projectionAxis);
            if (glm::dot(sourceVector, sourceVector) <= kGeometryEpsilon) continue;
            const glm::dvec2 perpendicular =
                glm::normalize(glm::dvec2(-sourceVector.y, sourceVector.x));

            for (const double sign : {-1.0, 1.0}) {
                const glm::dvec2 direction = perpendicular * sign;
                for (int targetHalfEdge : regionEdges) {
                    if (targetHalfEdge == sourceHalfEdge) continue;
                    const HalfEdge& target = mesh.halfEdges()[targetHalfEdge];
                    if (target.next < 0) continue;
                    const int targetDestination = mesh.halfEdges()[target.next].origin;
                    if (target.origin < 0 || targetDestination < 0) continue;

                    const Vec3 targetA3 = mesh.vertices()[target.origin].position;
                    const Vec3 targetB3 = mesh.vertices()[targetDestination].position;
                    const glm::dvec2 targetA = dropAxis(targetA3, projectionAxis);
                    const glm::dvec2 targetVector = dropAxis(targetB3, projectionAxis) - targetA;
                    const double denominator = cross2(direction, targetVector);
                    if (std::abs(denominator) <= 1e-12) continue;

                    const glm::dvec2 offset = targetA - anchor2;
                    const double along = cross2(offset, targetVector) / denominator;
                    const double edgeParameter = cross2(offset, direction) / denominator;
                    if (along <= 1e-7 || edgeParameter < -1e-7 || edgeParameter > 1.0 + 1e-7)
                        continue;

                    const Vec3 candidate =
                        targetA3 + (targetB3 - targetA3) * edgeParameter;
                    glm::dvec2 candidateScreen;
                    if (!camera.project(candidate, candidateScreen)) continue;
                    const double candidateDistance =
                        glm::distance(candidateScreen, query.screen);
                    if (candidateDistance > query.tolerancePixels * 1.5 ||
                        candidateDistance >= straightDistance)
                        continue;

                    straightDistance = candidateDistance;
                    straightEdge = targetHalfEdge;
                    straightPoint = candidate;
                }
            }
        }

        if (straightEdge >= 0) {
            if (straightDistance < bestPixels) {
                bestPixels = straightDistance;
                bestHit = SnapHit{};
                bestHit.valid = true;
                bestHit.kind = SnapKind::Parallel;
                bestHit.point = straightPoint;
                bestHit.edge = straightEdge;
                bestHit.face = face;
                bestHit.axis = glm::normalize(straightPoint - *query.anchor);
                found = true;
            }
            continue;
        }

        const double denom = glm::dot(ray.dir, normal);
        if (std::abs(denom) < 1e-12) continue;
        const double tPlane = glm::dot(origin - ray.origin, normal) / denom;
        if (!(tPlane > 0.0)) continue;

        const Vec3 cursorPoint = ray.origin + ray.dir * tPlane;
        const glm::dvec2 cursor2 = dropAxis(cursorPoint, projectionAxis);
        glm::dvec2 direction = cursor2 - anchor2;
        if (glm::dot(direction, direction) <= kGeometryEpsilon) continue;

        // If the cursor is following a world axis in the face plane, use that
        // exact axis for the boundary ray. This keeps the inferred endpoint
        // straight even when perspective makes the raw cursor ray slightly
        // oblique.
        if (query.allowAxis) {
            const Vec3 worldAxes[3] = {Vec3(1.0, 0.0, 0.0), Vec3(0.0, 1.0, 0.0),
                                       Vec3(0.0, 0.0, 1.0)};
            for (const Vec3& worldAxis : worldAxes) {
                if (std::abs(glm::dot(worldAxis, normal)) > 1e-7) continue;

                const double along = glm::dot(cursorPoint - *query.anchor, worldAxis);
                if (std::abs(along) <= kGeometryEpsilon) continue;

                glm::dvec2 axisScreen;
                if (!camera.project(*query.anchor + worldAxis * along, axisScreen)) continue;
                if (glm::distance(axisScreen, query.screen) > query.tolerancePixels * 1.5)
                    continue;

                const Vec3 guided = worldAxis * (along < 0.0 ? -1.0 : 1.0);
                const glm::dvec2 guidedDirection = dropAxis(guided, projectionAxis);
                if (glm::dot(guidedDirection, direction) > 0.0) direction = guidedDirection;
                break;
            }
        }

        // The endpoint is the boundary the cursor is pointing at, not the
        // nearest one along the ray: with a seam in between, the nearest
        // crossing is the seam the cursor has already moved past, and stopping
        // there is what used to cut the line short.
        double nearestOnScreen = std::numeric_limits<double>::max();
        int hitHalfEdge = -1;
        Vec3 hitPoint{0.0};

        for (int halfEdge : regionEdges) {
            const HalfEdge& edge = mesh.halfEdges()[halfEdge];
            if (edge.next < 0) continue;
            const int destination = mesh.halfEdges()[edge.next].origin;
            if (edge.origin < 0 || destination < 0) continue;

            const Vec3& a3 = mesh.vertices()[edge.origin].position;
            const Vec3& b3 = mesh.vertices()[destination].position;
            const glm::dvec2 a = dropAxis(a3, projectionAxis);
            const glm::dvec2 edgeVector = dropAxis(b3, projectionAxis) - a;
            const glm::dvec2 offset = a - anchor2;
            const double denominator = cross2(direction, edgeVector);
            if (std::abs(denominator) <= 1e-12) continue;

            const double along = cross2(offset, edgeVector) / denominator;
            const double edgeParameter = cross2(offset, direction) / denominator;
            if (along <= 1e-7 || edgeParameter < -1e-7 || edgeParameter > 1.0 + 1e-7) continue;

            const Vec3 candidate = a3 + (b3 - a3) * edgeParameter;
            glm::dvec2 candidateScreen;
            if (!camera.project(candidate, candidateScreen)) continue;
            const double pixels = glm::distance(candidateScreen, query.screen);
            if (pixels > kOppositeEdgeTolerancePixels || pixels >= nearestOnScreen) continue;

            nearestOnScreen = pixels;
            hitHalfEdge = halfEdge;
            hitPoint = candidate;
        }

        if (hitHalfEdge < 0) continue;

        if (nearestOnScreen < bestPixels) {
            bestPixels = nearestOnScreen;
            bestHit = SnapHit{};
            bestHit.valid = true;
            bestHit.kind = SnapKind::OnEdge;
            bestHit.point = hitPoint;
            bestHit.edge = hitHalfEdge;
            bestHit.face = face;
            found = true;
        }
    }

    if (!found) return false;
    result = bestHit;
    distance = bestPixels;
    return true;
}

}  // namespace

int worldAxisOfDirection(const Vec3& direction)
{
    const double length = glm::length(direction);
    if (!(length > 1e-12)) return -1;

    const glm::dvec3 unit = direction / length;
    int dominant = 0;
    for (int i = 1; i < 3; ++i) {
        if (std::abs(unit[i]) > std::abs(unit[dominant])) dominant = i;
    }

    // A locked direction copied from an axis snap is exact to rounding; the
    // tolerance only keeps deliberately angled lines from looking axis-aligned.
    constexpr double kTolerance = 1e-6;
    for (int i = 0; i < 3; ++i) {
        if (i != dominant && std::abs(unit[i]) > kTolerance) return -1;
    }
    return dominant;
}

const char* snapLabel(SnapKind kind)
{
    switch (kind) {
        case SnapKind::Endpoint: return "Endpoint";
        case SnapKind::Point: return "Point";
        case SnapKind::Midpoint: return "Midpoint";
        case SnapKind::OnEdge: return "On Edge";
        case SnapKind::Intersection: return "Intersection";
        case SnapKind::Parallel: return "Parallel";
        case SnapKind::Perpendicular: return "Perpendicular";
        case SnapKind::Axis: return "On Axis";
        case SnapKind::OnFace: return "On Face";
        case SnapKind::OnGuide: return "On Guide";
        case SnapKind::None: break;
    }
    return "Ground Plane";
}

SnapHit infer(const InferQuery& query)
{
    WB_PROFILE_SCOPE("wb::infer");
    SnapHit result;
    if (!query.camera) return result;

    const Camera& camera = *query.camera;
    const glm::dvec2 viewport = camera.viewportSize();
    if (!(viewport.x > 0.0) || !(viewport.y > 0.0)) return result;

    const double tolerance = query.tolerancePixels;
    int bestRank = kRankNone;
    double bestDistance = std::numeric_limits<double>::max();

    const auto consider = [&](const SnapHit& hit, int rank, double distance,
                              double allowedTolerance) {
        if (!(distance <= allowedTolerance)) return;
        if (rank > bestRank) return;
        if (rank == bestRank && distance >= bestDistance) return;
        bestRank = rank;
        bestDistance = distance;
        result = hit;
        result.valid = true;
        result.pixelDistance = distance;
    };

    // Geometry that another face covers still snaps (a line may be drawn to a
    // corner you cannot see), but it must never beat geometry that is visible
    // under the cursor: in a perspective view the far wall's seam can project
    // onto the near wall's top edge, and it used to take the snap, which cut a
    // cross-seam line short.
    int hiddenRank = kRankNone;
    double hiddenDistance = std::numeric_limits<double>::max();
    SnapHit hiddenResult;
    // Set when a face is under the cursor, which is enough to rule out every
    // hidden candidate even when some other snap outranked the face point.
    bool visibleFaceUnderCursor = false;

    // With X-ray on nothing is hidden: the wireframe drawn through the glass
    // is what the user is aiming at, so every candidate competes in the
    // visible tier and a corner behind a face can be snapped to. With it off a
    // face covers what lies behind it.
    const auto hiddenUnder = [&](const SnapHit& hit) {
        return !query.seeThrough && query.mesh != nullptr &&
               hiddenBehindFaces(*query.mesh, camera, hit.point);
    };

    const auto considerHidden = [&](const SnapHit& hit, int rank, double distance,
                                    double allowedTolerance) {
        if (!(distance <= allowedTolerance)) return;
        if (rank > hiddenRank) return;
        if (rank == hiddenRank && distance >= hiddenDistance) return;
        hiddenRank = rank;
        hiddenDistance = distance;
        hiddenResult = hit;
        hiddenResult.valid = true;
        hiddenResult.pixelDistance = distance;
    };

    // A candidate picks its tier from whether a face covers it. The depth test
    // is the expensive part of inference (it casts a ray over every face), and
    // most candidates are nowhere near the cursor, so a candidate outside the
    // snap budget is dropped first: it could not have won either tier, and both
    // `consider` lambdas check the same budget.
    const auto considerSnap = [&](const SnapHit& hit, int rank, double distance,
                                  double allowedTolerance) {
        if (!(distance <= allowedTolerance)) return;
        if (hiddenUnder(hit)) considerHidden(hit, rank, distance, allowedTolerance);
        else consider(hit, rank, distance, allowedTolerance);
    };

    // An explicit axis lock outranks every inference: the user asked for this
    // axis, so the point stays on it however far the cursor has strayed from
    // the projected line. It also works before the first click, where the axis
    // runs through the origin.
    if (query.lockedAxis >= 0 && query.lockedAxis < 3) {
        const Vec3 axes[3] = {Vec3(1.0, 0.0, 0.0), Vec3(0.0, 1.0, 0.0), Vec3(0.0, 0.0, 1.0)};
        const Vec3 origin = query.anchor ? *query.anchor : Vec3(0.0);
        SnapHit locked;
        double distance = 0.0;
        if (closestOnAxisLine(camera, query, origin, axes[query.lockedAxis],
                              std::numeric_limits<double>::infinity(), locked, distance)) {
            locked.pixelDistance = distance;
            return locked;
        }
    }

    const Mesh* mesh = query.mesh;
    PickCache localCache;
    PickCache& projected = query.cache ? *query.cache : localCache;
    {
        WB_PROFILE_SCOPE("infer::projection");
        if (mesh) ensureProjection(projected, *mesh, camera);
    }

    // The face under the cursor, picked once and reused: crossing inference
    // works in its plane, and direction inference keeps a line on it.
    int cursorFace = -1;
    if (mesh && query.anchor && (query.allowIntersections || query.allowDirections))
        cursorFace = pickFace(*mesh, camera, query.screen, query.cache);

    // While a line is drawn, an edge hit is refined to the exact crossing of
    // the line with that edge. The direction is the cursor's, except when the
    // cursor is riding a world axis in the face plane: then the axis is used,
    // so a horizontal line on a wall meets a vertical at the height it started
    // from rather than a few pixels up or down. The refined hit still ranks as
    // OnEdge, so which edge wins is unchanged.
    int crossingAxis = -1;
    int crossingFace = -1;
    Vec3 crossingOrigin{0.0};
    Vec3 crossingNormal{0.0};
    Vec3 crossingDirection{0.0};
    if (mesh && query.anchor && query.allowIntersections) {
        const Ray ray = camera.rayThrough(query.screen);
        const int face = cursorFace;
        const std::vector<int> loop = face >= 0 ? mesh->faceLoop(face) : std::vector<int>{};
        if (loop.size() >= 3) {
            const Vec3 normal = mesh->faceNormal(face);
            const Vec3 origin = mesh->vertices()[loop.front()].position;
            const double denominator = glm::dot(ray.dir, normal);
            if (std::abs(denominator) > 1e-12 &&
                std::abs(glm::dot(*query.anchor - origin, normal)) <= kWeldTolerance) {
                const double t = glm::dot(origin - ray.origin, normal) / denominator;
                if (t > 0.0) {
                    const Vec3 cursorPoint = ray.origin + ray.dir * t;
                    Vec3 direction = cursorPoint - *query.anchor;

                    if (query.allowAxis) {
                        const Vec3 worldAxes[3] = {Vec3(1.0, 0.0, 0.0),
                                                   Vec3(0.0, 1.0, 0.0),
                                                   Vec3(0.0, 0.0, 1.0)};
                        for (const Vec3& worldAxis : worldAxes) {
                            if (std::abs(glm::dot(worldAxis, normal)) > 1e-7) continue;

                            const double along =
                                glm::dot(cursorPoint - *query.anchor, worldAxis);
                            if (std::abs(along) <= kGeometryEpsilon) continue;

                            glm::dvec2 axisScreen;
                            if (!camera.project(*query.anchor + worldAxis * along, axisScreen))
                                continue;
                            if (glm::distance(axisScreen, query.screen) >
                                tolerance * 1.5)
                                continue;

                            direction = worldAxis * (along < 0.0 ? -1.0 : 1.0);
                            break;
                        }
                    }

                    if (glm::dot(direction, direction) > kGeometryEpsilon) {
                        crossingAxis = dominantAxis(normal);
                        crossingFace = face;
                        crossingOrigin = origin;
                        crossingNormal = normal;
                        crossingDirection = direction;
                    }
                }
            }
        }
    }

    const auto refineOnEdge = [&](const Vec3& a, const Vec3& b, Vec3& point,
                                  double& pixels) {
        if (crossingAxis < 0) return false;
        if (std::abs(glm::dot(a - crossingOrigin, crossingNormal)) > kWeldTolerance ||
            std::abs(glm::dot(b - crossingOrigin, crossingNormal)) > kWeldTolerance)
            return false;

        const glm::dvec2 start = dropAxis(*query.anchor, crossingAxis);
        const glm::dvec2 toward =
            dropAxis(*query.anchor + crossingDirection, crossingAxis) - start;
        const glm::dvec2 edgeA = dropAxis(a, crossingAxis);
        const glm::dvec2 edge = dropAxis(b, crossingAxis) - edgeA;
        const double denominator = cross2(toward, edge);
        if (std::abs(denominator) <= 1e-12) return false;

        const glm::dvec2 offset = edgeA - start;
        const double along = cross2(offset, edge) / denominator;
        const double edgeParameter = cross2(offset, toward) / denominator;
        if (along <= 1e-9) return false;
        if (edgeParameter < -1e-7 || edgeParameter > 1.0 + 1e-7) return false;

        const Vec3 candidate = a + (b - a) * edgeParameter;
        glm::dvec2 screen;
        if (!camera.project(candidate, screen)) return false;
        const double distance = glm::distance(screen, query.screen);
        if (distance > tolerance) return false;

        point = candidate;
        pixels = distance;
        return true;
    };

    if (mesh) {
        WB_PROFILE_SCOPE("infer::vertices");
        // Endpoints are the strongest snap: they are what "sticky geometry"
        // means to the user.
        for (int vertex = 0; vertex < mesh->vertexCount(); ++vertex) {
            if (!projected.visible[static_cast<std::size_t>(vertex)]) continue;
            // Plain arithmetic, not glm: this runs for every vertex of the mesh
            // on every mouse move, and in a Debug build each glm call is a real
            // call rather than an inlined dot or square root.
            const glm::dvec2& at = projected.screen[static_cast<std::size_t>(vertex)];
            const double dx = at.x - query.screen.x;
            const double dy = at.y - query.screen.y;
            const double distance = std::sqrt(dx * dx + dy * dy);
            if (distance > tolerance) continue;

            SnapHit hit;
            hit.kind = SnapKind::Endpoint;
            hit.point = mesh->vertices()[vertex].position;
            hit.vertex = vertex;
            considerSnap(hit, kRankEndpoint, distance, tolerance);
        }

    }
    if (mesh) {
        // One pass per undirected edge, for both midpoints and on-edge points.
        // Softened seams are not drawn, so they cannot pull a snap either.
        // The select tool asks the same question on the same query, so the
        // scan over the model happens once and the loop below measures the
        // short list of edges near the cursor.
        const std::vector<int>* nearbyList = nullptr;
        {
            WB_PROFILE_SCOPE("infer::edgeScan");
            nearbyList = &nearbyEdges(projected, *mesh, camera, query.screen, tolerance);
        }
        WB_PROFILE_SCOPE("infer::edges");
        const std::vector<int>& nearby = *nearbyList;
        const std::vector<HalfEdge>& edges = mesh->halfEdges();
        // The list can have been built for a wider budget; `considerSnap` drops
        // every candidate outside this query's tolerance.
        for (std::size_t nearIndex = 0; nearIndex < nearby.size(); ++nearIndex) {
            const int h = nearby[nearIndex];
            const int originIndex = edges[h].origin;
            const int destinationIndex = edges[edges[h].next].origin;
            const Vec3 a = mesh->vertices()[originIndex].position;
            const Vec3 b = mesh->vertices()[destinationIndex].position;
            const glm::dvec2 screenA = projected.screen[static_cast<std::size_t>(originIndex)];
            const glm::dvec2 screenB = projected.screen[static_cast<std::size_t>(destinationIndex)];

            // Plain arithmetic: this is the inner loop of every hover, and a
            // Debug build pays for each glm call it makes here.
            const double abx = screenB.x - screenA.x;
            const double aby = screenB.y - screenA.y;
            const double lengthSquared = abx * abx + aby * aby;
            double t = 0.0;
            if (lengthSquared > 1e-12) {
                t = ((query.screen.x - screenA.x) * abx + (query.screen.y - screenA.y) * aby) /
                    lengthSquared;
            }
            if (t < 0.0) t = 0.0;
            else if (t > 1.0) t = 1.0;
            const double distance = projected.nearbyEdgeDistances[nearIndex];

            const Vec3 midpoint = 0.5 * (a + b);
            glm::dvec2 midpointScreen;
            if (camera.project(midpoint, midpointScreen)) {
                const double midpointX = midpointScreen.x - query.screen.x;
                const double midpointY = midpointScreen.y - query.screen.y;
                const double midpointDistance =
                    std::sqrt(midpointX * midpointX + midpointY * midpointY);
                SnapHit hit;
                hit.kind = SnapKind::Midpoint;
                hit.point = midpoint;
                hit.edge = h;
                considerSnap(hit, kRankMidpoint, midpointDistance, tolerance);
            }

            SnapHit onEdge;
            onEdge.kind = SnapKind::OnEdge;
            const double worldT = worldEdgeParameter(camera, a, b, t);
            onEdge.point = a + (b - a) * worldT;
            double onEdgePixels = distance;
            Vec3 crossed;
            double crossedPixels = 0.0;
            if (refineOnEdge(a, b, crossed, crossedPixels)) {
                onEdge.kind = SnapKind::Intersection;
                onEdge.point = crossed;
                onEdgePixels = crossedPixels;
            }
            onEdge.edge = h;
            considerSnap(onEdge, kRankOnEdge, onEdgePixels, tolerance);
        }
    }

    // Stand-alone points. They rank with endpoints: they are what the user
    // pinned on purpose, so a drawing can start or end exactly on one. Mesh
    // vertices are considered first, so where a point sits on a corner the
    // geometry keeps the snap at equal distance.
    if (query.points) {
        for (std::size_t i = 0; i < query.points->size(); ++i) {
            const Vec3 point = (*query.points)[i].position;
            glm::dvec2 screen;
            if (!camera.project(point, screen)) continue;
            const double distance = glm::distance(screen, query.screen);
            if (distance > tolerance) continue;

            SnapHit hit;
            hit.kind = SnapKind::Point;
            hit.point = point;
            hit.marker = static_cast<int>(i);
            considerSnap(hit, kRankEndpoint, distance, tolerance);
        }
    }

    // Loose edges: lines drawn in empty space are not in the mesh yet, but they
    // still have to be snappable, or a triangle could never be closed.
    if (query.segments) {
        for (const Segment& segment : *query.segments) {
            for (const Vec3& point : {segment.a, segment.b}) {
                glm::dvec2 screen;
                if (!camera.project(point, screen)) continue;
                const double distance = glm::distance(screen, query.screen);
                if (distance > tolerance) continue;

                SnapHit hit;
                hit.kind = SnapKind::Endpoint;
                hit.point = point;
                hit.segment = static_cast<int>(&segment - query.segments->data());
                consider(hit, kRankEndpoint, distance, tolerance);
            }

            glm::dvec2 screenA;
            glm::dvec2 screenB;
            if (!camera.project(segment.a, screenA) || !camera.project(segment.b, screenB)) continue;

            const glm::dvec2 ab = screenB - screenA;
            const double lengthSquared = glm::dot(ab, ab);
            double t = lengthSquared > 1e-12
                           ? glm::dot(query.screen - screenA, ab) / lengthSquared
                           : 0.0;
            t = std::clamp(t, 0.0, 1.0);
            const double distance = glm::distance(screenA + ab * t, query.screen);
            if (distance > tolerance) continue;

            const int index = static_cast<int>(&segment - query.segments->data());
            const Vec3 midpoint = 0.5 * (segment.a + segment.b);
            glm::dvec2 midpointScreen;
            if (camera.project(midpoint, midpointScreen)) {
                SnapHit hit;
                hit.kind = SnapKind::Midpoint;
                hit.point = midpoint;
                hit.segment = index;
                consider(hit, kRankMidpoint, glm::distance(midpointScreen, query.screen),
                         tolerance);
            }

            SnapHit onEdge;
            onEdge.kind = SnapKind::OnEdge;
            const double worldT = worldEdgeParameter(camera, segment.a, segment.b, t);
            onEdge.point = segment.a + (segment.b - segment.a) * worldT;
            double onEdgePixels = distance;
            Vec3 crossed;
            double crossedPixels = 0.0;
            if (refineOnEdge(segment.a, segment.b, crossed, crossedPixels)) {
                onEdge.kind = SnapKind::Intersection;
                onEdge.point = crossed;
                onEdgePixels = crossedPixels;
            }
            onEdge.segment = index;
            consider(onEdge, kRankOnEdge, onEdgePixels, tolerance);
        }
    }

    // Alignment: while a line is drawn, the axis through an existing corner is
    // a guide of its own. A horizontal line on a side face can stop where the
    // next side line would be drawn, before that line exists, so the two meet
    // at a right angle. It ranks with OnEdge and stays on the visible face.
    if (crossingAxis >= 0 && crossingFace >= 0 && mesh) {
        const Vec3 worldAxes[3] = {Vec3(1.0, 0.0, 0.0), Vec3(0.0, 1.0, 0.0),
                                   Vec3(0.0, 0.0, 1.0)};
        const glm::dvec2 start = dropAxis(*query.anchor, crossingAxis);
        const glm::dvec2 direction =
            dropAxis(*query.anchor + crossingDirection, crossingAxis) - start;

        const auto considerAlignment = [&](const Vec3& source) {
            if (std::abs(glm::dot(source - crossingOrigin, crossingNormal)) > kWeldTolerance)
                return;

            for (const Vec3& axis : worldAxes) {
                if (std::abs(glm::dot(axis, crossingNormal)) > 1e-7) continue;

                const glm::dvec2 base = dropAxis(source, crossingAxis);
                const glm::dvec2 along = dropAxis(source + axis, crossingAxis) - base;
                const double denominator = cross2(direction, along);
                if (std::abs(denominator) <= 1e-12) continue;

                const glm::dvec2 offset = base - start;
                const double t = cross2(offset, along) / denominator;
                if (t <= 1e-9) continue;

                const Vec3 candidate = *query.anchor + crossingDirection * t;
                if (!insidePolygon(*mesh, crossingFace, crossingNormal, candidate)) continue;

                glm::dvec2 screen;
                if (!camera.project(candidate, screen)) continue;
                const double distance = glm::distance(screen, query.screen);
                if (distance > tolerance) continue;

                SnapHit hit;
                hit.kind = SnapKind::Intersection;
                hit.point = candidate;
                hit.face = crossingFace;
                consider(hit, kRankOnEdge, distance, tolerance);
            }
        };

        for (int vertex = 0; vertex < mesh->vertexCount(); ++vertex)
            considerAlignment(mesh->vertices()[vertex].position);
        if (query.segments) {
            for (const Segment& segment : *query.segments) {
                considerAlignment(segment.a);
                considerAlignment(segment.b);
            }
        }
        if (query.points) {
            for (const PointMarker& point : *query.points) considerAlignment(point.position);
        }
    }

    // Guides are construction lines: not geometry, but a drawing has to be able
    // to land on one or a tape measure would be purely decorative.
    if (query.guides) {
        const Ray ray = camera.rayThrough(query.screen);
        const double rayLength = glm::dot(ray.dir, ray.dir);
        for (int index = 0; index < static_cast<int>(query.guides->size()); ++index) {
            const Segment& guide = (*query.guides)[index];
            const Vec3 along = guide.b - guide.a;
            const double lengthSquared = glm::dot(along, along);
            if (lengthSquared <= kGeometryEpsilon) continue;

            // The two measured ends are real snap points of their own, so a
            // drawing can start or end exactly where the ruler began and ended.
            for (const Vec3& end : {guide.a, guide.b}) {
                glm::dvec2 endScreen;
                if (!camera.project(end, endScreen)) continue;
                const double endDistance = glm::distance(endScreen, query.screen);
                if (endDistance > tolerance) continue;
                SnapHit endHit;
                endHit.kind = SnapKind::OnGuide;
                endHit.point = end;
                endHit.segment = index;
                consider(endHit, kRankEndpoint, endDistance, tolerance);
            }

            // Closest point between the cursor ray and the guide, solved in 3D:
            // screen-space interpolation would put the point slightly off the
            // line wherever perspective makes the spacing uneven. The guide is
            // drawn and picked as an infinite line through its two points, so a
            // drawing can follow it past the measured span: clamping to the
            // segment left only its middle snappable, which made a protractor's
            // short angle line impossible to draw along.
            const Vec3 w0 = ray.origin - guide.a;
            const double b = glm::dot(ray.dir, along);
            const double denominator = rayLength * lengthSquared - b * b;
            if (std::abs(denominator) < 1e-12) continue;  // parallel: no unique hit

            const double d = glm::dot(ray.dir, w0);
            const double e = glm::dot(along, w0);
            const double t = (rayLength * e - b * d) / denominator;
            const Vec3 point = guide.a + along * t;

            glm::dvec2 screen;
            if (!camera.project(point, screen)) continue;
            const double distance = glm::distance(screen, query.screen);
            if (distance > tolerance) continue;

            SnapHit hit;
            hit.kind = SnapKind::OnGuide;
            hit.point = point;
            hit.segment = index;
            consider(hit, kRankOnEdge, distance, tolerance);
        }
    }

    // A boundary-to-boundary line can end slightly inside the target edge. A
    // straight-across candidate is allowed to replace a generic on-edge hit;
    // that is what keeps a line between parallel rectangle edges straight.
    if (mesh && query.anchor && query.allowOppositeEdge) {
        SnapHit hit;
        double distance = 0.0;
        const bool found = oppositeBoundaryHit(*mesh, camera, query, hit, distance);
        if (found) {
            // A midpoint on a neighbouring wall's seam can project right next
            // to the boundary the cursor is pointing at, and its higher rank
            // would then stop the line at the seam. If that midpoint is not on
            // the anchor face's plane it belongs to a different surface, so the
            // cross-face boundary wins even when it is a few pixels farther.
            bool midpointOffPlane = false;
            if (bestRank == kRankMidpoint && hit.face >= 0 && hit.face < mesh->faceCount()) {
                const std::vector<int> loop = mesh->faceLoop(hit.face);
                if (loop.size() >= 3) {
                    const Vec3 origin = mesh->vertices()[loop.front()].position;
                    const Vec3 normal = mesh->faceNormal(hit.face);
                    midpointOffPlane =
                        std::abs(glm::dot(result.point - origin, normal)) > kWeldTolerance;
                }
            }

            if (hiddenUnder(hit)) {
                considerHidden(hit, kRankOnEdge, distance, kOppositeEdgeTolerancePixels);
            } else if (hit.kind == SnapKind::Parallel &&
                       ((bestRank > kRankOnEdge ||
                         (bestRank == kRankOnEdge && result.kind != SnapKind::Intersection)) ||
                        distance < bestDistance || midpointOffPlane)) {
                bestRank = kRankOnEdge;
                bestDistance = distance;
                hit.pixelDistance = distance;
                result = hit;
            } else if (bestRank > kRankOnEdge) {
                consider(hit, kRankOnEdge, distance, kOppositeEdgeTolerancePixels);
            } else if (bestRank == kRankMidpoint &&
                       (midpointOffPlane || distance < bestDistance)) {
                bestRank = kRankOnEdge;
                bestDistance = distance;
                hit.pixelDistance = distance;
                result = hit;
            }
        }
    }

    // Parallel and perpendicular direction inference: a line following the
    // direction of an existing edge, or at right angles to it. Perpendicular is
    // taken in the ground plane, which is where the drawing tools work.
    if (mesh && query.anchor && query.allowDirections) {
        const Ray ray = camera.rayThrough(query.screen);

        // A drawing that starts on the face under the cursor stays in that
        // face. A direction taken from an edge of another wall leaves the
        // surface within a fraction of a millimetre, and the point then lands
        // behind the face the user is drawing on instead of on it.
        Vec3 cursorNormal(0.0);
        bool stayOnFace = false;
        if (cursorFace >= 0) {
            const std::vector<int> loop = mesh->faceLoop(cursorFace);
            if (loop.size() >= 3) {
                cursorNormal = mesh->faceNormal(cursorFace);
                const Vec3 origin = mesh->vertices()[loop.front()].position;
                stayOnFace =
                    std::abs(glm::dot(*query.anchor - origin, cursorNormal)) <= kWeldTolerance;
            }
        }

        const auto tryDirection = [&](const Vec3& rawDirection, SnapKind kind) {
            const double length = glm::length(rawDirection);
            if (length <= kGeometryEpsilon) return;
            const Vec3 direction = rawDirection / length;
            if (stayOnFace && std::abs(glm::dot(direction, cursorNormal)) > 1e-7) return;

            // Closest point on the direction line through the anchor to the
            // cursor ray. This is the same line/ray solve as axis lock.
            const Vec3 w0 = *query.anchor - ray.origin;
            const double b = glm::dot(direction, ray.dir);
            const double denom = 1.0 - b * b;
            if (std::abs(denom) < 1e-9) return;

            const double d = glm::dot(direction, w0);
            const double e = glm::dot(ray.dir, w0);
            const double along = (b * e - d) / denom;
            const Vec3 point = *query.anchor + direction * along;

            glm::dvec2 screen;
            if (!camera.project(point, screen)) return;

            SnapHit hit;
            hit.kind = kind;
            hit.point = point;
            hit.axis = direction;
            consider(hit, kRankDirection, glm::distance(screen, query.screen), tolerance);
        };

        const auto considerEdge = [&](const Vec3& a, const Vec3& b) {
            const Vec3 direction = b - a;
            if (glm::length(direction) <= kGeometryEpsilon) return;
            tryDirection(direction, SnapKind::Parallel);

            // The in-plane perpendicular of the edge's ground-plane direction.
            const glm::dvec3 horizontal(direction.x, direction.y, 0.0);
            if (glm::length(horizontal) > kGeometryEpsilon)
                tryDirection(Vec3(-horizontal.y, horizontal.x, 0.0),
                             SnapKind::Perpendicular);
        };

        const std::vector<HalfEdge>& edges = mesh->halfEdges();
        for (int h = 0; h < static_cast<int>(edges.size()); ++h) {
            if (edges[h].twin >= 0 && edges[h].twin < h) continue;
            const int next = edges[h].next;
            if (next < 0) continue;
            if (mesh->isEdgeSmooth(h)) continue;
            considerEdge(mesh->vertices()[edges[h].origin].position,
                         mesh->vertices()[edges[next].origin].position);
        }
        if (query.segments) {
            for (const Segment& segment : *query.segments) considerEdge(segment.a, segment.b);
        }
    }

    // Axis lock from the current anchor, which is what makes a line snap to the
    // red, green or blue axis as you draw it.
    if (query.anchor && query.allowAxis) {
        const Vec3 axes[3] = {Vec3(1.0, 0.0, 0.0), Vec3(0.0, 1.0, 0.0), Vec3(0.0, 0.0, 1.0)};
        for (const Vec3& axis : axes) {
            SnapHit hit;
            double distance = 0.0;
            if (closestOnAxisLine(camera, query, *query.anchor, axis, tolerance, hit, distance))
                consider(hit, kRankAxis, distance, tolerance);
        }
    }

    // Face snap: the cursor ray meets a face plane inside its boundary. Pick
    // the nearest face along the ray, not the first one in mesh order:
    // overlapping parallel faces otherwise tie on pixel distance and the
    // result depends on how they happen to be stored.
    if (mesh) {
        const int bestFace = pickFace(*mesh, camera, query.screen, query.cache);
        if (bestFace >= 0) {
            const Vec3 normal = mesh->faceNormal(bestFace);
            const int start = mesh->faces()[bestFace].halfEdge;
            const int originVertex = start >= 0 ? mesh->halfEdges()[start].origin : -1;
            if (originVertex >= 0) {
                const Ray ray = camera.rayThrough(query.screen);
                const Vec3 origin = mesh->vertices()[originVertex].position;
                const double denom = glm::dot(ray.dir, normal);
                if (std::abs(denom) > 1e-12) {
                    const double t = glm::dot(origin - ray.origin, normal) / denom;
                    if (t > 0.0) {
                        SnapHit bestHit;
                        bestHit.kind = SnapKind::OnFace;
                        bestHit.point = ray.origin + ray.dir * t;
                        bestHit.face = bestFace;
                        glm::dvec2 screen;
                        if (camera.project(bestHit.point, screen)) {
                            const double distance = glm::distance(screen, query.screen);
                            visibleFaceUnderCursor = distance <= tolerance;
                            consider(bestHit, kRankOnFace, distance, tolerance);
                        }
                    }
                }
            }
        }
    }

    // The world axes as guides in their own right: a first point can land on
    // the red, green or blue axis with no geometry there yet. Ranked below a
    // face, so a click on geometry never jumps onto a distant axis point.
    if (query.allowAxis) {
        const Vec3 axes[3] = {Vec3(1.0, 0.0, 0.0), Vec3(0.0, 1.0, 0.0), Vec3(0.0, 0.0, 1.0)};
        for (const Vec3& axis : axes) {
            SnapHit hit;
            double distance = 0.0;
            if (closestOnAxisLine(camera, query, Vec3(0.0), axis, tolerance, hit, distance))
                consider(hit, kRankAxisLine, distance, tolerance);
        }
    }

    // Hidden geometry answers only when the cursor is over nothing visible at
    // all; every visible snap above it has already won. A face counts as
    // visible: what it hides cannot be picked, so a click in the middle of a
    // face must not land on an edge or corner behind the solid, whose
    // projection can be only a few pixels away. The face point itself only has
    // `kRankOnFace`, so the check is the face being under the cursor at all:
    // a direction or axis guide can outrank the face without making what it
    // hides clickable. A face hit outside the snap budget never counts. In
    // x-ray nothing was recorded as hidden, so this block cannot fire.
    if (!visibleFaceUnderCursor && bestRank > kRankOnEdge && bestRank != kRankOnFace &&
        hiddenRank <= kRankOnEdge) {
        bestRank = hiddenRank;
        bestDistance = hiddenDistance;
        result = hiddenResult;
    }

    if (bestRank < kRankNone) {
        // When snapping along an edge or a world axis, check if any existing
        // vertex, point, or loose-line endpoint aligns with that line along
        // another world axis (for example, a 50 mm endpoint directly below on
        // the bottom edge), and snap to the intersection.
        const auto refineAlongLine = [&](const Vec3& lineOrigin, const Vec3& rawDir,
                                         bool boundedSegment, double segmentLength) {
            const double dirLen = glm::length(rawDir);
            if (dirLen <= kGeometryEpsilon) return;
            const Vec3 lineDir = rawDir / dirLen;

            Vec3 bestQ(0.0);
            Vec3 bestP(0.0);
            double bestPx = tolerance + 1.0;
            double bestRefDist = std::numeric_limits<double>::max();
            bool found = false;

            const Vec3 worldAxes[3] = {Vec3(1.0, 0.0, 0.0), Vec3(0.0, 1.0, 0.0),
                                       Vec3(0.0, 0.0, 1.0)};
            const auto testPoint = [&](const Vec3& p) {
                if (query.anchor && glm::distance(p, *query.anchor) <= kWeldTolerance) return;
                if (boundedSegment && (glm::distance(p, lineOrigin) <= kWeldTolerance ||
                                       glm::distance(p, lineOrigin + lineDir * segmentLength) <=
                                           kWeldTolerance))
                    return;

                for (const Vec3& axis : worldAxes) {
                    const double b = glm::dot(lineDir, axis);
                    if (std::abs(b) >= 1.0 - 1e-6) continue;
                    const double denom = 1.0 - b * b;
                    const Vec3 w0 = lineOrigin - p;
                    const double d = glm::dot(lineDir, w0);
                    const double e = glm::dot(axis, w0);
                    const double t = (b * e - d) / denom;
                    const double s = (e - b * d) / denom;

                    if (boundedSegment &&
                        (t <= kWeldTolerance || t >= segmentLength - kWeldTolerance))
                        continue;

                    const Vec3 q = lineOrigin + lineDir * t;
                    const Vec3 r = p + axis * s;
                    if (glm::distance(q, r) > kWeldTolerance) continue;
                    const double refDist = glm::distance(q, p);
                    if (refDist <= kWeldTolerance) continue;
                    if (!boundedSegment && query.anchor &&
                        glm::distance(q, *query.anchor) <= kWeldTolerance)
                        continue;

                    glm::dvec2 screenQ;
                    if (!camera.project(q, screenQ)) continue;
                    const double px = glm::distance(screenQ, query.screen);
                    if (px > tolerance) continue;

                    if (!found || px < bestPx - 1e-6 ||
                        (std::abs(px - bestPx) <= 1e-6 && refDist < bestRefDist)) {
                        found = true;
                        bestPx = px;
                        bestRefDist = refDist;
                        bestQ = q;
                        bestP = p;
                    }
                }
            };

            if (mesh) {
                for (const Vertex& v : mesh->vertices()) testPoint(v.position);
            }
            if (query.points) {
                for (const PointMarker& p : *query.points) testPoint(p.position);
            }
            if (query.segments) {
                for (const Segment& seg : *query.segments) {
                    testPoint(seg.a);
                    testPoint(seg.b);
                }
            }

            if (found) {
                if (result.kind == SnapKind::OnEdge) result.kind = SnapKind::Intersection;
                result.point = bestQ;
                result.pixelDistance = bestPx;
                result.hasReference = true;
                result.referencePoint = bestP;
            }
        };

        if (result.kind == SnapKind::OnEdge) {
            if (mesh && result.edge >= 0 && result.edge < mesh->halfEdgeCount()) {
                const HalfEdge& edge = mesh->halfEdges()[result.edge];
                if (edge.origin >= 0 && edge.next >= 0) {
                    const int dest = mesh->halfEdges()[edge.next].origin;
                    if (dest >= 0) {
                        const Vec3& a = mesh->vertices()[edge.origin].position;
                        const Vec3& b = mesh->vertices()[dest].position;
                        refineAlongLine(a, b - a, true, glm::distance(a, b));
                    }
                }
            } else if (query.segments && result.segment >= 0 &&
                       result.segment < static_cast<int>(query.segments->size())) {
                const Segment& seg = (*query.segments)[result.segment];
                refineAlongLine(seg.a, seg.b - seg.a, true, glm::distance(seg.a, seg.b));
            }
        } else if (result.kind == SnapKind::Axis && query.anchor) {
            refineAlongLine(*query.anchor, result.axis, false, 0.0);
        }

        return result;
    }

    // Nothing under the cursor: fall back to the ground plane, which is where a
    // line or rectangle goes in an empty document.
    const Ray ray = camera.rayThrough(query.screen);
    if (std::abs(ray.dir.z) > 1e-9) {
        const double t = -ray.origin.z / ray.dir.z;
        if (t > 0.0) {
            result.valid = true;
            result.kind = SnapKind::None;
            result.point = ray.origin + ray.dir * t;
            result.pixelDistance = 0.0;
        }
    }
    return result;
}

int pickFace(const Mesh& mesh, const Camera& camera, const glm::dvec2& screen,
             PickCache* cache)
{
    WB_PROFILE_SCOPE("pickFace");
    if (cache && cache->hasFace && cache->faceMesh == &mesh && cache->faceCamera == &camera &&
        cache->faceCameraRevision == camera.revision() &&
        cache->faceCount == mesh.faceCount() && cache->faceScreen.x == screen.x &&
        cache->faceScreen.y == screen.y)
        return cache->face;

    const Ray ray = camera.rayThrough(screen);
    int picked = -1;
    double closest = std::numeric_limits<double>::max();

    mesh.raycastFaces(ray.origin, ray.dir, closest, [&](int face, double& maxT) {
        const Vec3 normal = mesh.faceNormal(face);
        const int start = mesh.faces()[face].halfEdge;
        if (start < 0) return;
        const int originVertex = mesh.halfEdges()[start].origin;
        if (originVertex < 0) return;

        const double denom = glm::dot(ray.dir, normal);
        if (std::abs(denom) < 1e-12) return;

        const Vec3 origin = mesh.vertices()[originVertex].position;
        const double t = glm::dot(origin - ray.origin, normal) / denom;
        if (!(t > 0.0) || t >= maxT) return;

        const Vec3 point = ray.origin + ray.dir * t;
        if (!insidePolygon(mesh, face, normal, point)) return;

        picked = face;
        maxT = t;
    });

    if (cache) {
        cache->faceMesh = &mesh;
        cache->faceCamera = &camera;
        cache->faceCameraRevision = camera.revision();
        cache->faceCount = mesh.faceCount();
        cache->faceScreen = screen;
        cache->face = picked;
        cache->hasFace = true;
    }
    return picked;
}

int pickVertex(const Mesh& mesh, const Camera& camera, const glm::dvec2& screen,
               double tolerancePixels, PickCache* cache)
{
    const Ray ray = camera.rayThrough(screen);
    int picked = -1;
    double bestDistance = tolerancePixels;
    double bestDepth = std::numeric_limits<double>::max();

    PickCache localCache;
    PickCache& projected = cache ? *cache : localCache;
    ensureProjection(projected, mesh, camera);
    for (int vertex = 0; vertex < mesh.vertexCount(); ++vertex) {
        if (!projected.visible[static_cast<std::size_t>(vertex)]) continue;

        const double distance =
            glm::distance(projected.screen[static_cast<std::size_t>(vertex)], screen);
        if (distance > tolerancePixels) continue;

        const double depth = glm::dot(mesh.vertices()[vertex].position - ray.origin, ray.dir);
        if (!(depth > 0.0)) continue;

        if (distance < bestDistance - 1e-9 ||
            (std::abs(distance - bestDistance) <= 1e-9 && depth < bestDepth)) {
            picked = vertex;
            bestDistance = distance;
            bestDepth = depth;
        }
    }
    return picked;
}

bool hiddenBehindFaces(const Mesh& mesh, const Camera& camera, const Vec3& point)
{
    glm::dvec2 screen;
    if (!camera.project(point, screen)) return false;

    // Shoot the ray back through the point's own pixel, so the depth comparison
    // is exact even when perspective makes the projection slightly lossy.
    const Ray ray = camera.rayThrough(screen);
    const double depth = glm::dot(point - ray.origin, ray.dir);
    if (!(depth > 0.0)) return false;
    const double epsilon = std::max(1e-6, depth * 1e-6);

    bool hidden = false;
    double limit = depth - epsilon;
    mesh.raycastFaces(ray.origin, ray.dir, limit, [&](int face, double& maxT) {
        if (hidden) return;
        const Vec3 normal = mesh.faceNormal(face);
        const int start = mesh.faces()[face].halfEdge;
        if (start < 0) return;
        const int originVertex = mesh.halfEdges()[start].origin;
        if (originVertex < 0) return;

        const double denom = glm::dot(ray.dir, normal);
        if (std::abs(denom) < 1e-12) return;

        const Vec3 origin = mesh.vertices()[originVertex].position;
        const double t = glm::dot(origin - ray.origin, normal) / denom;
        if (!(t > 0.0) || t > maxT) return;

        // A face cannot hide a point that lies in its own plane: the two are
        // side by side, and a rounded projection can make the face look a hair
        // in front of the point. Counting that as cover marked visible corners
        // as hidden, and a hidden corner's snap is then thrown away unless the
        // cursor is over nothing at all — which reads as the pointer failing to
        // find the point it is on.
        if (std::abs(glm::dot(point - origin, normal)) <= kWeldTolerance) return;

        const Vec3 hit = ray.origin + ray.dir * t;
        if (!insidePolygon(mesh, face, normal, hit)) return;
        hidden = true;
        maxT = 0.0;
    });
    return hidden;
}

Vec3 closestPointOnHalfEdge(const Mesh& mesh, const Camera& camera, int halfEdge,
                            const glm::dvec2& screen)
{
    if (halfEdge < 0 || halfEdge >= mesh.halfEdgeCount()) return Vec3(0.0);
    const HalfEdge& edge = mesh.halfEdges()[halfEdge];
    if (edge.origin < 0 || edge.next < 0) return Vec3(0.0);
    const int destination = mesh.halfEdges()[edge.next].origin;
    if (destination < 0) return Vec3(0.0);

    const Vec3& a = mesh.vertices()[edge.origin].position;
    const Vec3& b = mesh.vertices()[destination].position;

    glm::dvec2 screenA;
    glm::dvec2 screenB;
    if (!camera.project(a, screenA) || !camera.project(b, screenB)) return 0.5 * (a + b);

    const glm::dvec2 ab = screenB - screenA;
    const double lengthSquared = glm::dot(ab, ab);
    const double t = lengthSquared > 1e-12 ? glm::dot(screen - screenA, ab) / lengthSquared : 0.0;
    return a + (b - a) * std::clamp(t, 0.0, 1.0);
}

int pickEdge(const Mesh& mesh, const Camera& camera, const glm::dvec2& screen,
             double tolerancePixels, PickCache* cache)
{
    WB_PROFILE_SCOPE("pickEdge");
    const Ray ray = camera.rayThrough(screen);
    int picked = -1;
    double bestDistance = tolerancePixels;
    double bestDepth = std::numeric_limits<double>::max();

    PickCache localCache;
    PickCache& projected = cache ? *cache : localCache;
    ensureProjection(projected, mesh, camera);
    // The same list inference builds for this query: the edges within the
    // cursor's budget are found once and both consumers read them.
    const std::vector<int>& nearby = nearbyEdges(projected, mesh, camera, screen, tolerancePixels);
    for (std::size_t nearIndex = 0; nearIndex < nearby.size(); ++nearIndex) {
        // The list may have been built for a wider budget by inference; this
        // tool keeps its own narrower one.
        if (projected.nearbyEdgeDistances[nearIndex] > tolerancePixels) continue;
        const int h = nearby[nearIndex];
        const HalfEdge& edge = mesh.halfEdges()[h];
        const int destination = mesh.halfEdges()[edge.next].origin;
        const Vec3& a = mesh.vertices()[edge.origin].position;
        const Vec3& b = mesh.vertices()[destination].position;

        const glm::dvec2& screenA = projected.screen[static_cast<std::size_t>(edge.origin)];
        const glm::dvec2& screenB = projected.screen[static_cast<std::size_t>(destination)];

        const double abx = screenB.x - screenA.x;
        const double aby = screenB.y - screenA.y;
        const double lengthSquared = abx * abx + aby * aby;
        double t = 0.0;
        if (lengthSquared > 1e-12) {
            t = ((screen.x - screenA.x) * abx + (screen.y - screenA.y) * aby) / lengthSquared;
        }
        if (t < 0.0) t = 0.0;
        else if (t > 1.0) t = 1.0;
        const double distance = projected.nearbyEdgeDistances[nearIndex];

        const Vec3 closest = a + (b - a) * t;
        const double depth = glm::dot(closest - ray.origin, ray.dir);
        if (!(depth > 0.0)) continue;

        if (distance < bestDistance - 1e-9 ||
            (std::abs(distance - bestDistance) <= 1e-9 && depth < bestDepth)) {
            picked = h;
            bestDistance = distance;
            bestDepth = depth;
        }
    }
    return picked;
}

Vec3 closestPointOnSegment(const Segment& segment, const Camera& camera,
                           const glm::dvec2& screen)
{
    glm::dvec2 screenA;
    glm::dvec2 screenB;
    if (!camera.project(segment.a, screenA) || !camera.project(segment.b, screenB))
        return 0.5 * (segment.a + segment.b);

    const glm::dvec2 ab = screenB - screenA;
    const double lengthSquared = glm::dot(ab, ab);
    const double t = lengthSquared > 1e-12 ? glm::dot(screen - screenA, ab) / lengthSquared : 0.0;
    return segment.a + (segment.b - segment.a) * std::clamp(t, 0.0, 1.0);
}

int pickSegment(const std::vector<Segment>& segments, const Camera& camera,
                const glm::dvec2& screen, double tolerancePixels)
{
    const Ray ray = camera.rayThrough(screen);
    int picked = -1;
    double bestDistance = tolerancePixels;
    double bestDepth = std::numeric_limits<double>::max();

    for (std::size_t index = 0; index < segments.size(); ++index) {
        const Segment& segment = segments[index];
        glm::dvec2 screenA;
        glm::dvec2 screenB;
        if (!camera.project(segment.a, screenA) || !camera.project(segment.b, screenB)) continue;

        const glm::dvec2 ab = screenB - screenA;
        const double lengthSquared = glm::dot(ab, ab);
        double t = lengthSquared > 1e-12
                       ? glm::dot(screen - screenA, ab) / lengthSquared
                       : 0.0;
        t = std::clamp(t, 0.0, 1.0);
        const double distance = glm::distance(screenA + ab * t, screen);
        if (distance > tolerancePixels) continue;

        const Vec3 closest = segment.a + (segment.b - segment.a) * t;
        const double depth = glm::dot(closest - ray.origin, ray.dir);
        if (!(depth > 0.0)) continue;

        if (distance < bestDistance - 1e-9 ||
            (std::abs(distance - bestDistance) <= 1e-9 && depth < bestDepth)) {
            picked = static_cast<int>(index);
            bestDistance = distance;
            bestDepth = depth;
        }
    }
    return picked;
}

namespace {
/// Distance from `screen` to the segment `a`-`b`, both already projected.
double distanceToScreenSegment(const glm::dvec2& a, const glm::dvec2& b,
                               const glm::dvec2& screen)
{
    const glm::dvec2 span = b - a;
    const double lengthSquared = glm::dot(span, span);
    if (lengthSquared <= 1e-12) return glm::distance(a, screen);
    double t = glm::dot(screen - a, span) / lengthSquared;
    t = t < 0.0 ? 0.0 : (t > 1.0 ? 1.0 : t);
    return glm::distance(a + span * t, screen);
}
}  // namespace

int pickGuide(const std::vector<Segment>& guides, const Camera& camera,
              const glm::dvec2& screen, double tolerancePixels)
{
    int picked = -1;
    double bestDistance = tolerancePixels;

    for (std::size_t index = 0; index < guides.size(); ++index) {
        const Segment& guide = guides[index];
        glm::dvec2 screenA;
        glm::dvec2 screenB;
        if (!camera.project(guide.a, screenA) || !camera.project(guide.b, screenB)) continue;

        // The guide is drawn as an infinite line through its measured points, so
        // its reach is the distance to that line, not to the segment between
        // them. Clamping `t` here is what made only the measured span pickable.
        const glm::dvec2 ab = screenB - screenA;
        const double lengthSquared = glm::dot(ab, ab);
        if (lengthSquared <= 1e-12) continue;
        const double t = glm::dot(screen - screenA, ab) / lengthSquared;
        const double distance = glm::distance(screenA + ab * t, screen);
        if (distance > bestDistance) continue;

        bestDistance = distance;
        picked = static_cast<int>(index);
    }
    return picked;
}

int pickDimension(const std::vector<Dimension>& dimensions, const Camera& camera,
                  const glm::dvec2& screen, double tolerancePixels)
{
    int picked = -1;
    double bestDistance = tolerancePixels;

    for (std::size_t index = 0; index < dimensions.size(); ++index) {
        const Dimension& dimension = dimensions[index];
        const Vec3 anchorA = dimension.a;
        const Vec3 anchorB = dimension.b;
        const Vec3 lineA = dimension.a + dimension.offset;
        const Vec3 lineB = dimension.b + dimension.offset;

        glm::dvec2 screenA;
        glm::dvec2 screenB;
        glm::dvec2 screenLineA;
        glm::dvec2 screenLineB;
        if (!camera.project(anchorA, screenA) || !camera.project(anchorB, screenB) ||
            !camera.project(lineA, screenLineA) || !camera.project(lineB, screenLineB))
            continue;

        const double distance = std::min(
            distanceToScreenSegment(screenLineA, screenLineB, screen),
            std::min(distanceToScreenSegment(screenA, screenLineA, screen),
                     distanceToScreenSegment(screenB, screenLineB, screen)));
        if (distance > bestDistance) continue;

        bestDistance = distance;
        picked = static_cast<int>(index);
    }
    return picked;
}

}  // namespace wb
