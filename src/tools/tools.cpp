#include "tools.h"
#include "profile/Profile.h"

#include "model/component_geometry.h"
#include "kernel/joint_pattern.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <unordered_map>

namespace wb {
namespace {

/// Closed loops of edges that only one face uses: the rims of openings. A rim is
/// the only geometry that says which plane an opening lies in, so a drawing
/// tool started on one can fill it — draw back a deleted wall, cap an open box.
/// A vertex with two free edges pinches, so those loops are skipped rather than
/// guessed at.
std::vector<std::vector<int>> openBoundaryCycles(const Mesh& mesh)
{
    std::vector<int> free;
    std::unordered_map<int, int> byOrigin;
    std::unordered_map<int, std::size_t> slot;
    for (int halfEdge = 0; halfEdge < mesh.halfEdgeCount(); ++halfEdge) {
        const HalfEdge& edge = mesh.halfEdges()[halfEdge];
        if (edge.next < 0 || edge.twin >= 0) continue;
        if (!byOrigin.emplace(edge.origin, halfEdge).second) return {};
        slot.emplace(halfEdge, free.size());
        free.push_back(halfEdge);
    }
    if (free.empty()) return {};

    std::vector<std::vector<int>> cycles;
    std::vector<char> used(free.size(), 0);
    for (std::size_t start = 0; start < free.size(); ++start) {
        if (used[start]) continue;

        std::vector<int> cycle;
        int halfEdge = free[start];
        for (std::size_t guard = 0; guard <= free.size(); ++guard) {
            const auto index = slot.find(halfEdge);
            if (index == slot.end() || used[index->second]) return {};
            used[index->second] = 1;
            cycle.push_back(mesh.halfEdges()[halfEdge].origin);

            const int next = mesh.halfEdges()[halfEdge].next;
            if (next < 0) return {};
            const auto step = byOrigin.find(mesh.halfEdges()[next].origin);
            if (step == byOrigin.end()) return {};
            halfEdge = step->second;
            if (halfEdge == free[start]) break;
        }

        if (cycle.size() < 3) return {};
        cycles.push_back(std::move(cycle));
    }
    return cycles;
}

/// Whether the inferred point sits on this rim, as an endpoint, a midpoint or a
/// point along one of its edges.
bool rimHas(const Mesh& mesh, const std::vector<int>& cycle, const SnapHit& hit)
{
    if (hit.vertex >= 0) {
        if (std::find(cycle.begin(), cycle.end(), hit.vertex) != cycle.end()) return true;
    }
    if (hit.edge < 0 || hit.edge >= mesh.halfEdgeCount()) return false;

    const HalfEdge& edge = mesh.halfEdges()[hit.edge];
    const int destination = edge.next >= 0 ? mesh.halfEdges()[edge.next].origin : -1;
    for (std::size_t i = 0; i < cycle.size(); ++i) {
        const int a = cycle[i];
        const int b = cycle[(i + 1) % cycle.size()];
        if ((a == edge.origin && b == destination) || (a == destination && b == edge.origin))
            return true;
    }
    return false;
}

/// How far `point` is from the boundary of the rim.
double distanceToRim(const Mesh& mesh, const std::vector<int>& cycle, const Vec3& point)
{
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < cycle.size(); ++i) {
        const Vec3& from = mesh.vertices()[cycle[i]].position;
        const Vec3& to = mesh.vertices()[cycle[(i + 1) % cycle.size()]].position;
        const Vec3 edge = to - from;
        const double lengthSquared = glm::dot(edge, edge);
        const double parameter =
            lengthSquared > kGeometryEpsilon
                ? std::clamp(glm::dot(point - from, edge) / lengthSquared, 0.0, 1.0)
                : 0.0;
        best = std::min(best, glm::distance(from + edge * parameter, point));
    }
    return best;
}

/// The open rim both points sit on, or empty. Two clicks on one rim ask for that
/// opening to be closed, however many corners its boundary has. Both points are
/// snap points, so they are already on the geometry; the tolerance only absorbs
/// the projection maths.
inline constexpr double kRimClickTolerance = 1e-4;

std::vector<int> rimThrough(const Mesh& mesh, const Vec3& first, const Vec3& second)
{
    for (const std::vector<int>& cycle : openBoundaryCycles(mesh)) {
        if (distanceToRim(mesh, cycle, first) <= kRimClickTolerance &&
            distanceToRim(mesh, cycle, second) <= kRimClickTolerance)
            return cycle;
    }
    return {};
}

/// Whether a point in the rim's plane lies in the opening, its rim included.
bool insideRim(const Mesh& mesh, const std::vector<int>& cycle, const Vec3& normal,
               const Vec3& point)
{
    const glm::dvec3 helper =
        std::abs(normal.x) < 0.9 ? glm::dvec3(1.0, 0.0, 0.0) : glm::dvec3(0.0, 1.0, 0.0);
    const glm::dvec3 u = glm::normalize(glm::cross(helper, normal));
    const glm::dvec3 v = glm::cross(normal, u);
    const auto flatten = [&](const glm::dvec3& position) {
        return glm::dvec2(glm::dot(position, u), glm::dot(position, v));
    };
    const glm::dvec2 flat = flatten(point);

    bool inside = false;
    for (std::size_t i = 0, j = cycle.size() - 1; i < cycle.size(); j = i++) {
        const glm::dvec2 a = flatten(mesh.vertices()[cycle[i]].position);
        const glm::dvec2 b = flatten(mesh.vertices()[cycle[j]].position);

        // On the rim counts: a click on the opening's edge is a click on it.
        const glm::dvec2 edge = b - a;
        const double lengthSquared = glm::dot(edge, edge);
        const double parameter =
            lengthSquared > kGeometryEpsilon ? glm::dot(flat - a, edge) / lengthSquared : 0.0;
        const glm::dvec2 closest = a + edge * std::clamp(parameter, 0.0, 1.0);
        if (glm::distance(closest, flat) <= kWeldTolerance) return true;

        if ((a.y > flat.y) != (b.y > flat.y)) {
            const double x = a.x + (flat.y - a.y) / (b.y - a.y) * (b.x - a.x);
            if (flat.x < x) inside = !inside;
        }
    }
    return inside;
}

/// The plane of an opening: the one whose rim the cursor touched, or the one the
/// cursor is pointing into. The rim follows the loops of the faces around the
/// opening, so the face that closes it runs the rim the other way: the outward
/// normal is the negated rim normal. A rim that lies in the picked face's own
/// plane is just that face's boundary, so the face path keeps it.
bool rimPlaneAt(const InferQuery& query, const SnapHit& hit, int face, Vec3& normal,
                Vec3& origin)
{
    if (!query.mesh) return false;
    const Mesh& mesh = *query.mesh;

    Vec3 faceNormal(0.0);
    Vec3 onFace(0.0);
    double faceDepth = std::numeric_limits<double>::infinity();
    if (face >= 0) {
        faceNormal = mesh.faceNormal(face);
        const std::vector<int> loop = mesh.faceLoop(face);
        if (!loop.empty()) {
            onFace = mesh.vertices()[loop.front()].position;
            if (query.camera) {
                const Ray ray = query.camera->rayThrough(query.screen);
                const double denominator = glm::dot(ray.dir, faceNormal);
                if (std::abs(denominator) > 1e-12)
                    faceDepth = glm::dot(onFace - ray.origin, faceNormal) / denominator;
            }
        }
    }

    const bool hasRay = query.camera != nullptr;
    const Ray ray = hasRay ? query.camera->rayThrough(query.screen) : Ray{};
    bool found = false;
    double nearest = std::numeric_limits<double>::infinity();

    for (const std::vector<int>& cycle : openBoundaryCycles(mesh)) {
        Vec3 rimNormal(0.0);
        for (std::size_t i = 0; i < cycle.size(); ++i) {
            const Vec3 a = mesh.vertices()[cycle[i]].position;
            const Vec3 b = mesh.vertices()[cycle[(i + 1) % cycle.size()]].position;
            rimNormal += glm::cross(a, b);
        }
        if (glm::length(rimNormal) <= kGeometryEpsilon) continue;
        rimNormal = -glm::normalize(rimNormal);

        const Vec3 anchor = mesh.vertices()[cycle.front()].position;
        const double offset = glm::dot(anchor, rimNormal);
        const bool planar =
            std::all_of(cycle.begin(), cycle.end(), [&](int vertex) {
                return std::abs(glm::dot(mesh.vertices()[vertex].position, rimNormal) - offset) <=
                       kWeldTolerance;
            });
        if (!planar) continue;

        const bool onRim = rimHas(mesh, cycle, hit);
        double depth = 0.0;
        if (!onRim) {
            // Pointing into the opening: the face behind it is what the pixel
            // shows, but the cursor is over the hole, so the hole wins.
            if (!hasRay) continue;
            const double denominator = glm::dot(ray.dir, rimNormal);
            if (std::abs(denominator) <= 1e-9) continue;
            depth = glm::dot(anchor - ray.origin, rimNormal) / denominator;
            if (!(depth > 0.0) || !(depth < faceDepth)) continue;
            if (!insideRim(mesh, cycle, rimNormal, ray.origin + ray.dir * depth)) continue;
        }

        if (onRim && face >= 0 && std::abs(glm::dot(faceNormal, rimNormal)) > 1.0 - 1e-6 &&
            std::abs(glm::dot(onFace, rimNormal) - offset) <= kWeldTolerance)
            return false;

        if (onRim) depth = hasRay ? glm::dot(hit.point - ray.origin, ray.dir) : 0.0;
        if (found && depth >= nearest) continue;
        nearest = depth;
        found = true;
        normal = rimNormal;
        // On the rim the click is the corner; pointing into the hole puts the
        // corner where the cursor ray meets the opening's plane.
        origin = !onRim && hasRay
                     ? ray.origin + ray.dir * depth
                     : hit.point - rimNormal * (glm::dot(hit.point, rimNormal) - offset);
    }
    return found;
}

/// Face a shape started at `hit` belongs to.
///
/// The face under the cursor pixel is not always the face the clicked point is
/// on: at a silhouette the pixel can be over no face at all, and beside an
/// opening it can be over the wall behind the hole. Taking the pixel's face
/// then pushed the shape's corner onto another plane, which is how a rectangle
/// started at a vertex no longer began at that vertex. The pixel's face still
/// wins when the point actually lies in its plane, because that is what the
/// user is looking at; otherwise a face through the point, most facing the eye,
/// is used.
bool pointInFacePlane(const Mesh& mesh, int face, const Vec3& point)
{
    if (face < 0 || face >= mesh.faceCount()) return false;
    const int start = mesh.faces()[face].halfEdge;
    if (start < 0) return false;
    const int originVertex = mesh.halfEdges()[start].origin;
    if (originVertex < 0) return false;
    const Vec3 origin = mesh.vertices()[originVertex].position;
    return std::abs(glm::dot(point - origin, mesh.faceNormal(face))) <= 1e-6;
}

/// Faces that meet `hit`: the one it reports, both sides of an edge, and every
/// face around a vertex. A corner belongs to three faces, so which one a
/// rectangle should be drawn in is not settled by the point alone.
std::vector<int> facesMeetingHit(const Mesh& mesh, const SnapHit& hit)
{
    std::vector<int> faces;
    const auto consider = [&faces, &mesh](int face) {
        if (face < 0 || face >= mesh.faceCount()) return;
        if (std::find(faces.begin(), faces.end(), face) != faces.end()) return;
        faces.push_back(face);
    };
    consider(hit.face);
    if (hit.edge >= 0 && hit.edge < mesh.halfEdgeCount()) {
        const HalfEdge& edge = mesh.halfEdges()[hit.edge];
        consider(edge.face);
        if (edge.twin >= 0) consider(mesh.halfEdges()[edge.twin].face);
    }
    if (hit.vertex >= 0) {
        for (const HalfEdge& edge : mesh.halfEdges())
            if (edge.origin == hit.vertex) consider(edge.face);
    }
    return faces;
}

int drawingFaceAt(const InferQuery& query, const SnapHit& hit)
{
    if (!query.mesh || !query.camera) return -1;
    const Mesh& mesh = *query.mesh;

    const int picked = pickFace(mesh, *query.camera, query.screen, query.cache);
    if (pointInFacePlane(mesh, picked, hit.point)) return picked;
    if (pointInFacePlane(mesh, hit.face, hit.point)) return hit.face;

    const Vec3 toEye = query.camera->eye() - hit.point;
    int best = -1;
    double bestFacing = 0.0;
    for (int face : facesMeetingHit(mesh, hit)) {
        if (!pointInFacePlane(mesh, face, hit.point)) continue;
        const double facing = glm::dot(mesh.faceNormal(face), toEye);
        if (facing <= bestFacing) continue;
        bestFacing = facing;
        best = face;
    }
    return best;
}

/// Plane of the face the hit belongs to, or a horizontal plane through the hit
/// when there is no face. An opening the cursor points into, or whose rim it
/// touches, uses the plane of the face that is missing there. The basis has
/// u x v == normal, so a CCW shape in (u, v) is wound outward like the face it
/// is drawn on.
ShapePlane planeAt(const InferQuery& query, const SnapHit& hit, int preferredFaceId = -1)
{
    ShapePlane plane;
    if (!hit.valid) return plane;

    // The face the cursor was last over wins when it holds the clicked point.
    // On a shared corner three faces meet at one pixel and the wall faces the
    // eye hardest, so the wall used to be taken even though the pointer had
    // just been moved across the top face the user meant to draw on.
    int face = -1;
    if (query.mesh && preferredFaceId >= 0) {
        const int preferred = query.mesh->faceIndexById(preferredFaceId);
        if (pointInFacePlane(*query.mesh, preferred, hit.point)) face = preferred;
    }
    if (face < 0) face = drawingFaceAt(query, hit);

    plane.origin = hit.point;
    plane.normal = face >= 0 ? query.mesh->faceNormal(face) : Vec3(0.0, 0.0, 1.0);
    if (glm::length(plane.normal) <= kGeometryEpsilon) plane.normal = Vec3(0.0, 0.0, 1.0);
    plane.normal = glm::normalize(plane.normal);

    // Keep the origin exactly on the plane (an endpoint of a face already is).
    if (face >= 0) {
        const std::vector<int> loop = query.mesh->faceLoop(face);
        if (!loop.empty()) {
            const Vec3 onPlane = query.mesh->vertices()[loop.front()].position;
            plane.origin -= plane.normal * glm::dot(plane.origin - onPlane, plane.normal);
        }
    }

    // An opening has no face to take a plane from, so the rim decides: either
    // the cursor is on the rim, or it is pointing into the hole and the face the
    // pixel shows is behind it. Without this the shape lands on that wall, or on
    // the ground, and a deleted face can never be drawn back.
    {
        Vec3 rimNormal(0.0);
        Vec3 rimOrigin(0.0);
        if (rimPlaneAt(query, hit, face, rimNormal, rimOrigin)) {
            plane.normal = rimNormal;
            plane.origin = rimOrigin;
        }
    }

    // A shape on a face follows that face's own directions: its first outer
    // boundary edge is one of them, and the other is perpendicular to it in the
    // plane. World axes made a rectangle on a rotated or tilted face ignore the
    // edges it sits between, which is not the shape the user is drawing in.
    bool aligned = false;
    if (face >= 0) {
        const std::vector<int> loop = query.mesh->faceLoop(face);
        if (loop.size() >= 2) {
            const Vec3 edge = query.mesh->vertices()[loop[1]].position -
                              query.mesh->vertices()[loop[0]].position;
            if (glm::length(edge) > kGeometryEpsilon) {
                const Vec3 u = glm::normalize(edge);
                const Vec3 v = glm::cross(plane.normal, u);
                if (glm::length(v) > kGeometryEpsilon) {
                    plane.u = u;
                    plane.v = glm::normalize(v);
                    aligned = true;
                }
            }
        }
    }

    // Otherwise keep the familiar world axes (u = X, v = Y on the ground), and
    // use the other two world axes on a vertical face. u x v is always the
    // face normal either way.
    if (!aligned) {
        const glm::dvec3 magnitude = glm::abs(plane.normal);
        if (magnitude.z >= magnitude.x && magnitude.z >= magnitude.y) {
            plane.u = Vec3(1.0, 0.0, 0.0);
            plane.v = plane.normal.z >= 0.0 ? Vec3(0.0, 1.0, 0.0) : Vec3(0.0, -1.0, 0.0);
        } else if (magnitude.x >= magnitude.y) {
            plane.u = Vec3(0.0, 1.0, 0.0);
            plane.v = plane.normal.x >= 0.0 ? Vec3(0.0, 0.0, 1.0) : Vec3(0.0, 0.0, -1.0);
        } else {
            plane.u = Vec3(0.0, 0.0, 1.0);
            plane.v = plane.normal.y >= 0.0 ? Vec3(1.0, 0.0, 0.0) : Vec3(-1.0, 0.0, 0.0);
        }
    }
    plane.valid = true;
    return plane;
}

/// Screen-relative tools keep an unconstrained cursor fallback at the depth
/// selected by their first point. Actual geometry and inference snaps still win.
ShapePlane cameraPlaneAt(const InferQuery& query, const Vec3& origin)
{
    ShapePlane plane;
    if (!query.camera) return plane;
    plane.origin = origin;
    plane.normal = glm::normalize(query.camera->target() - query.camera->eye());
    plane.valid = glm::length(plane.normal) > kGeometryEpsilon;
    return plane;
}

/// Rotation follows the plane perpendicular to its chosen axis. A camera
/// facing plane would make the same cursor position produce different angles
/// as the view orbits.
ShapePlane axisPlaneAt(const Vec3& origin, const Vec3& axis)
{
    ShapePlane plane;
    plane.origin = origin;
    plane.normal = glm::normalize(axis);
    plane.valid = glm::length(plane.normal) > kGeometryEpsilon;
    return plane;
}

SnapHit rayPlaneHit(const InferQuery& query, const ShapePlane& plane)
{
    SnapHit projected;
    if (!plane.valid || !query.camera) return projected;

    const Ray ray = query.camera->rayThrough(query.screen);
    const double denominator = glm::dot(ray.dir, plane.normal);
    if (std::abs(denominator) <= 1e-9) return projected;
    const double t = glm::dot(plane.origin - ray.origin, plane.normal) / denominator;
    if (!(t > 0.0)) return projected;

    projected.valid = true;
    projected.kind = SnapKind::None;
    projected.point = ray.origin + ray.dir * t;
    return projected;
}

SnapHit planeFallback(const InferQuery& query, const ShapePlane& plane, const SnapHit& hit)
{
    if (!plane.valid || !hit.valid || hit.kind != SnapKind::None || !query.camera) return hit;
    const SnapHit projected = rayPlaneHit(query, plane);
    return projected.valid ? projected : hit;
}

/// Where the cursor pulls a dimension line from: inference first, then the
/// plane facing the camera when nothing is under it. A level view with no
/// ground below the pointer can then still carry a dimension.
SnapHit dimensionCursor(const InferQuery& query, const Vec3& spanMiddle)
{
    SnapHit hit = infer(query);
    if (!hit.valid) hit = rayPlaneHit(query, cameraPlaneAt(query, spanMiddle));
    return hit;
}

/// The part of the cursor's move across the span `a`-`b`, which is what lifts a
/// dimension line clear of it. `enough` says the lift clears a few pixels, so a
/// line is never laid on top of the span it measures.
Vec3 liftAcrossSpan(const Vec3& a, const Vec3& b, const Vec3& point, double worldPerPixel,
                    bool* enough)
{
    if (enough) *enough = false;
    const Vec3 span = b - a;
    const double length = glm::length(span);
    if (length <= kGeometryEpsilon) return Vec3(0.0);
    const Vec3 unit = span / length;
    const Vec3 middle = (a + b) * 0.5;
    const Vec3 across = point - middle;
    const Vec3 lift = across - unit * glm::dot(across, unit);
    if (enough) *enough = glm::length(lift) > std::max(4.0 * worldPerPixel, kGeometryEpsilon);
    return lift;
}

/// Inference first, but only hits on the shape's plane are accepted; otherwise
/// the cursor ray is intersected with that plane. This is what keeps a shape on
/// the face it started on instead of jumping to the ground or a nearby wall.
SnapHit planeSnap(const InferQuery& query, const ShapePlane& plane, const Vec3* anchor)
{
    if (!plane.valid) return SnapHit{};

    InferQuery local = query;
    local.anchor = anchor;
    const SnapHit hit = infer(local);
    if (hit.valid &&
        std::abs(glm::dot(hit.point - plane.origin, plane.normal)) <= 1e-6)
        return hit;

    return rayPlaneHit(query, plane);
}

/// Collects the mesh vertices a selection moves, plus its outline for the
/// preview. Shared by Move, Rotate and Scale so all three treat faces, edges
/// and vertices the same way.
void collectSelection(const Document& document, const std::vector<int>& faces,
                      const std::vector<int>& edges, const std::vector<int>& vertices,
                      const std::vector<int>& segments, std::vector<int>* moving,
                      std::vector<Vec3>* boundary)
{
    const Mesh& mesh = document.mesh();
    const auto addVertex = [moving](int vertex) {
        if (std::find(moving->begin(), moving->end(), vertex) == moving->end())
            moving->push_back(vertex);
    };

    for (int face : faces) {
        if (face < 0 || face >= mesh.faceCount()) continue;
        for (const std::vector<int>& loop : mesh.faceLoops(face)) {
            for (std::size_t i = 0; i < loop.size(); ++i) {
                addVertex(loop[i]);
                boundary->push_back(mesh.vertices()[loop[i]].position);
                boundary->push_back(mesh.vertices()[loop[(i + 1) % loop.size()]].position);
            }
        }
    }

    for (int edgeIndex : edges) {
        if (edgeIndex < 0 || edgeIndex >= mesh.halfEdgeCount()) continue;
        const HalfEdge& edge = mesh.halfEdges()[edgeIndex];
        if (edge.origin < 0 || edge.next < 0) continue;
        const int destination = mesh.halfEdges()[edge.next].origin;
        if (destination < 0) continue;
        addVertex(edge.origin);
        addVertex(destination);
        boundary->push_back(mesh.vertices()[edge.origin].position);
        boundary->push_back(mesh.vertices()[destination].position);
    }

    for (int vertex : vertices) {
        if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
        addVertex(vertex);
    }

    // A drawn line is not mesh geometry, so it has no vertices to collect; its
    // two ends join the preview instead, and the document transforms the line
    // in the same undo step as the mesh.
    for (int index : segments) {
        if (index < 0 || index >= static_cast<int>(document.looseEdges().size())) continue;
        const Segment& line = document.looseEdges()[index];
        boundary->push_back(line.a);
        boundary->push_back(line.b);
    }
}

/// Writes the geometry a transform tool is holding into the document's own
/// selection, so the highlight, Properties and Delete agree with what the tool
/// picked. Labels and guides are not transform targets, so a selection of those
/// is left alone.
void mirrorSelection(Document& document, const std::vector<int>& faces,
                     const std::vector<int>& edges, const std::vector<int>& vertices,
                     const std::vector<int>& points, const std::vector<int>& segments,
                     const std::vector<int>& instances = {})
{
    // Switching to a transform tool copies whatever the pointer held. A point
    // or a label alone is not a transform target, so an empty transform
    // selection must leave that selection as it was.
    if (faces.empty() && edges.empty() && vertices.empty() && points.empty() &&
        segments.empty() && instances.empty())
        return;

    Selection& current = document.selection();
    current.faces = faces;
    current.edges = edges;
    current.vertices = vertices;
    current.points = points;
    current.segments = segments;
    current.instances = instances;
}

/// Whether `face` is inside the component being edited. While one is open a
/// pick stays on the piece itself, so its pieces can be worked on one by one.
bool faceIsInOpenComponent(const Document& document, int face)
{
    return document.activeComponent() >= 0 &&
           document.componentIdForFace(face) == document.activeComponent();
}

/// The group or component a mesh edge belongs to, as current face indices, or
/// an empty list. Either face beside the edge may carry the membership, so both
/// are asked.
std::vector<int> groupFacesForEdge(const Document& document, int halfEdge)
{
    const Mesh& mesh = document.mesh();
    if (halfEdge < 0 || halfEdge >= mesh.halfEdgeCount()) return {};
    const HalfEdge& edge = mesh.halfEdges()[halfEdge];
    std::vector<int> members = document.groupFacesForFace(edge.face);
    if (!members.empty()) return members;
    if (edge.twin >= 0 && edge.twin < mesh.halfEdgeCount())
        return document.groupFacesForFace(mesh.halfEdges()[edge.twin].face);
    return {};
}

/// The group or component a vertex belongs to: any group face around the
/// vertex makes it part of that object, which is the rule the edit scope uses.
std::vector<int> groupFacesForVertex(const Document& document, int vertex)
{
    const Mesh& mesh = document.mesh();
    if (vertex < 0 || vertex >= mesh.vertexCount()) return {};
    for (const HalfEdge& edge : mesh.halfEdges()) {
        if (edge.origin != vertex) continue;
        std::vector<int> members = document.groupFacesForFace(edge.face);
        if (!members.empty()) return members;
    }
    return {};
}

/// The whole object an entity belongs to, unless it is inside the open
/// component: there the entity is the target, exactly as an ungrouped face is
/// taken on its own. An empty list means the entity is not grouped.
std::vector<int> pickedGroupFacesForEdge(const Document& document, int halfEdge)
{
    std::vector<int> members = groupFacesForEdge(document, halfEdge);
    if (!members.empty() && faceIsInOpenComponent(document, members.front())) return {};
    return members;
}

std::vector<int> pickedGroupFacesForVertex(const Document& document, int vertex)
{
    std::vector<int> members = groupFacesForVertex(document, vertex);
    if (!members.empty() && faceIsInOpenComponent(document, members.front())) return {};
    return members;
}

/// The faces of an ungrouped, untemplated closed board-like solid around
/// `face`, or an empty list when the face is not part of one. Clicking such a
/// piece with Move takes the whole board instead of dragging a single face
/// out of it. Inside an open component the face stays the edit target.
std::vector<int> ungroupedBoardFacesAt(const Document& document, int face)
{
    if (faceIsInOpenComponent(document, face)) return {};
    if (document.groupIdForFace(face) >= 0 || document.componentIdForFace(face) >= 0) return {};
    const Mesh& mesh = document.mesh();
    if (face < 0 || face >= mesh.faceCount()) return {};
    std::vector<int> solid = closedSolidFacesAt(mesh, face);
    if (solid.empty() || !boardShapeForClosedSolid(document, solid).valid) return {};
    return solid;
}

/// Move's pick on a face: a group or component takes the whole object, an
/// ungrouped closed board-like solid is also taken as one piece, and any other
/// plain face stays on its own.
std::vector<int> pickedMoveFaces(const Document& document, int face)
{
    if (faceIsInOpenComponent(document, face)) return {face};
    std::vector<int> members = document.groupFacesForFace(face);
    if (!members.empty()) return members;
    std::vector<int> solid = ungroupedBoardFacesAt(document, face);
    if (!solid.empty()) return solid;
    return {face};
}

std::vector<int> pickedMoveFacesForEdge(const Document& document, int halfEdge)
{
    std::vector<int> members = pickedGroupFacesForEdge(document, halfEdge);
    if (!members.empty()) return members;
    const Mesh& mesh = document.mesh();
    if (halfEdge < 0 || halfEdge >= mesh.halfEdgeCount()) return {};
    return ungroupedBoardFacesAt(document, mesh.halfEdges()[halfEdge].face);
}

std::vector<int> pickedMoveFacesForVertex(const Document& document, int vertex)
{
    std::vector<int> members = pickedGroupFacesForVertex(document, vertex);
    if (!members.empty()) return members;
    const Mesh& mesh = document.mesh();
    if (vertex < 0 || vertex >= mesh.vertexCount()) return {};
    for (const HalfEdge& edge : mesh.halfEdges()) {
        if (edge.origin != vertex) continue;
        std::vector<int> solid = ungroupedBoardFacesAt(document, edge.face);
        if (!solid.empty()) return solid;
    }
    return {};
}

/// Whether an explicit selection already targets geometry of `solid`. Move
/// keeps such a selection (for example one face the user selected on purpose)
/// instead of widening it to the whole ungrouped board.
bool selectionTouchesSolid(const Document& document, const std::vector<int>& faces,
                           const std::vector<int>& edges,
                           const std::vector<int>& vertices,
                           const std::vector<int>& solid)
{
    if (solid.empty()) return false;
    const auto inSolid = [&solid](int face) {
        return face >= 0 && std::find(solid.begin(), solid.end(), face) != solid.end();
    };
    for (int face : faces)
        if (inSolid(face)) return true;
    const Mesh& mesh = document.mesh();
    for (int edge : edges) {
        if (edge < 0 || edge >= mesh.halfEdgeCount()) continue;
        const HalfEdge& halfEdge = mesh.halfEdges()[edge];
        if (inSolid(halfEdge.face)) return true;
        if (halfEdge.twin >= 0 && inSolid(mesh.halfEdges()[halfEdge.twin].face)) return true;
    }
    for (int vertex : vertices) {
        for (int face : solid) {
            for (int loopVertex : mesh.faceLoop(face)) {
                if (loopVertex == vertex) return true;
            }
        }
    }
    return false;
}

/// Nearest edge within `tolerancePixels` that a face does not cover. With
/// X-ray on nothing is hidden, the same rule the selection, move and eraser
/// tools apply; without it an edge behind a surface is skipped.
int pickVisibleEdge(const InferQuery& query, double tolerancePixels)
{
    if (!query.mesh || !query.camera) return -1;
    const int edge =
        pickEdge(*query.mesh, *query.camera, query.screen, tolerancePixels, query.cache);
    if (edge < 0) return -1;
    if (!query.seeThrough &&
        hiddenBehindFaces(*query.mesh, *query.camera,
                          closestPointOnHalfEdge(*query.mesh, *query.camera, edge,
                                                 query.screen)))
        return -1;
    return edge;
}

/// Nearest vertex within `tolerancePixels` that a face does not cover.
int pickVisibleVertex(const InferQuery& query, double tolerancePixels)
{
    if (!query.mesh || !query.camera) return -1;
    const int vertex =
        pickVertex(*query.mesh, *query.camera, query.screen, tolerancePixels, query.cache);
    if (vertex < 0) return -1;
    if (!query.seeThrough &&
        hiddenBehindFaces(*query.mesh, *query.camera,
                          query.mesh->vertices()[static_cast<std::size_t>(vertex)].position))
        return -1;
    return vertex;
}

const Component* findComponentById(const Document& document, int componentId)
{
    for (const Component& component : document.components())
        if (component.id == componentId) return &component;
    return nullptr;
}

const ComponentInstance* findInstanceById(const Document& document, int instanceId)
{
    for (const ComponentInstance& instance : document.componentInstances())
        if (instance.id == instanceId) return &instance;
    return nullptr;
}

/// Adds the transformed outline of each named placement to `boundary`, as
/// paired endpoints, and optionally every transformed corner to `points`.
/// Nested component placements expand with their parent, so the outline is the
/// one the user sees rather than just the definition's own faces.
void appendInstanceBoundary(const Document& document, const std::vector<int>& instanceIds,
                            std::vector<Vec3>* boundary, std::vector<Vec3>* points = nullptr)
{
    const Mesh& mesh = document.mesh();
    for (int instanceId : instanceIds) {
        const ComponentInstance* instance = findInstanceById(document, instanceId);
        if (!instance || instance->baseOccurrence) continue;
        if (!findComponentById(document, instance->componentId)) continue;
        forEachComponentOccurrence(
            document, instance->componentId, instance->transform,
            [&](const Component& component, const InstanceTransform& world) {
                for (int faceId : component.faceIds) {
                    const int face = mesh.faceIndexById(faceId);
                    if (face < 0) continue;
                    for (const std::vector<int>& loop : mesh.faceLoops(face)) {
                        for (std::size_t i = 0; i < loop.size(); ++i) {
                            const Vec3 from =
                                world.applyPoint(mesh.vertices()[loop[i]].position);
                            const Vec3 to = world.applyPoint(
                                mesh.vertices()[loop[(i + 1) % loop.size()]].position);
                            if (boundary) {
                                boundary->push_back(from);
                                boundary->push_back(to);
                            }
                            if (points) points->push_back(from);
                        }
                    }
                }
            });
    }
}

bool pointInScreenPolygon(const std::vector<glm::dvec2>& polygon, const glm::dvec2& point)
{
    if (polygon.size() < 3) return false;
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const glm::dvec2& a = polygon[i];
        const glm::dvec2& b = polygon[j];
        if ((a.y > point.y) == (b.y > point.y)) continue;
        const double crossing = (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x;
        if (point.x < crossing) inside = !inside;
    }
    return inside;
}

/// What a click on a linked placement found: the placement id, the world point
/// on its surface under the cursor, and the face of the definition it hit (for
/// choosing a rotation axis). A negative id means no placement was nearer than
/// the base mesh.
struct InstancePick {
    int instanceId = -1;
    int face = -1;
    Vec3 point{0.0};
};

InstancePick pickComponentInstance(const Document& document, const Mesh& mesh,
                                   const Camera& camera, const glm::dvec2& screen,
                                   int baseFace)
{
    InstancePick result;
    if (document.componentInstances().empty()) return result;

    const Ray ray = camera.rayThrough(screen);
    double baseT = std::numeric_limits<double>::infinity();
    if (baseFace >= 0 && baseFace < mesh.faceCount()) {
        const std::vector<int> loop = mesh.faceLoop(baseFace);
        if (!loop.empty()) {
            const Vec3 normal = mesh.faceNormal(baseFace);
            const double denominator = glm::dot(ray.dir, normal);
            if (std::abs(denominator) > 1e-12) {
                const double t = glm::dot(mesh.vertices()[loop.front()].position - ray.origin,
                                          normal) / denominator;
                if (t > 0.0) baseT = t;
            }
        }
    }

    // A placement is only picked when it is the surface the ray reaches
    // first: a copy hidden behind a face, or behind another nearer copy, must
    // not steal the click from what is visibly in front. Rendered occurrences
    // expand nested component trees under the placement that owns them, and
    // skip base occurrences whose faces are already in the base mesh.
    double bestT = baseT;
    forEachRenderedComponentOccurrence(
        document,
        [&](const Component& component, int instanceId, const InstanceTransform& world) {
            if (document.isInstanceHidden(instanceId)) return;
            for (int faceId : component.faceIds) {
                const int face = mesh.faceIndexById(faceId);
                if (face < 0) continue;
                const std::vector<std::vector<int>>& loops = mesh.faceLoops(face);
                if (loops.empty() || loops.front().size() < 3) continue;

                std::vector<glm::dvec2> projected;
                projected.reserve(loops.front().size());
                bool visible = true;
                for (int vertex : loops.front()) {
                    glm::dvec2 point;
                    const Vec3 worldPoint =
                        world.applyPoint(mesh.vertices()[vertex].position);
                    if (!camera.project(worldPoint, point)) {
                        visible = false;
                        break;
                    }
                    projected.push_back(point);
                }
                if (!visible || !pointInScreenPolygon(projected, screen)) continue;

                const Vec3 normal =
                    glm::normalize(world.applyDirection(mesh.faceNormal(face)));
                const Vec3 origin = world.applyPoint(
                    mesh.vertices()[loops.front().front()].position);
                const double denominator = glm::dot(ray.dir, normal);
                if (std::abs(denominator) <= 1e-12) continue;
                const double t = glm::dot(origin - ray.origin, normal) / denominator;
                if (!(t > 1e-9) || t >= bestT - 1e-9) continue;
                bestT = t;
                result.instanceId = instanceId;
                result.face = face;
                result.point = ray.origin + ray.dir * t;
            }
        });
    return result;
}

InstanceTransform rotationAbout(const Vec3& pivot, const Vec3& axis, double radians)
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
    const Vec3 translated = pivot - Vec3(result.matrix[0] * pivot.x +
                                             result.matrix[1] * pivot.y +
                                             result.matrix[2] * pivot.z,
                                         result.matrix[4] * pivot.x +
                                             result.matrix[5] * pivot.y +
                                             result.matrix[6] * pivot.z,
                                         result.matrix[8] * pivot.x +
                                             result.matrix[9] * pivot.y +
                                             result.matrix[10] * pivot.z);
    result.matrix[3] = translated.x;
    result.matrix[7] = translated.y;
    result.matrix[11] = translated.z;
    return result;
}

InstanceTransform scalingAbout(const Vec3& pivot, const Vec3& factors)
{
    InstanceTransform result;
    result.matrix = {factors.x, 0.0, 0.0, pivot.x * (1.0 - factors.x),
                     0.0, factors.y, 0.0, pivot.y * (1.0 - factors.y),
                     0.0, 0.0, factors.z, pivot.z * (1.0 - factors.z)};
    return result;
}

/// The point marker nearest the cursor, or -1. Points are picked by their own
/// dot rather than through the mesh: they are not faces, edges or vertices.
int pickPointMarker(const Document& document, const InferQuery& query, double tolerancePixels)
{
    if (!query.camera) return -1;

    int best = -1;
    double bestDistance = tolerancePixels;
    const std::vector<PointMarker>& points = document.points();
    for (std::size_t i = 0; i < points.size(); ++i) {
        glm::dvec2 projected;
        if (!query.camera->project(points[i].position, projected)) continue;
        const double distance = glm::distance(projected, query.screen);
        if (distance > bestDistance) continue;
        bestDistance = distance;
        best = static_cast<int>(i);
    }
    return best;
}

constexpr double kRadiansToDegrees = 57.2957795130823208768;
constexpr double kDegreesToRadians = 0.01745329251994329577;

/// How close, in screen pixels, a push/pull has to come to a parallel face
/// before it snaps onto that face's plane.
constexpr double kPushPullSnapPixels = 6.0;

std::string degreesText(double radians)
{
    return formatNumber(radians * kRadiansToDegrees, Unit::Meter) + "°";
}

/// Rotation snaps to whole quarter turns only: 90, 180 and 270 degrees. Finer
/// steps than that made ordinary turning stutter, because the pointer was
/// pulled away from its own angle every few degrees.
constexpr double kRotateSnapDegrees = 90.0;

/// How close to a quarter turn, in degrees, the pointer has to be for the
/// rotation to take it.
constexpr double kRotateSnapDegreesTolerance = 4.0;

bool findRightAngleCorner(const Document& document, const Vec3& a, const Vec3& b,
                          Vec3* cornerOut)
{
    if (!cornerOut) return false;

    const auto addUnique = [](std::vector<Vec3>& list, const Vec3& point) {
        for (const Vec3& existing : list) {
            if (glm::distance(existing, point) <= kWeldTolerance) return;
        }
        list.push_back(point);
    };
    const auto collectNeighbors = [&](const Vec3& origin, std::vector<Vec3>& out) {
        const Mesh& mesh = document.mesh();
        for (const HalfEdge& edge : mesh.halfEdges()) {
            if (edge.origin < 0 || edge.next < 0) continue;
            const int dest = mesh.halfEdges()[edge.next].origin;
            if (dest < 0) continue;
            const Vec3& p0 = mesh.vertices()[edge.origin].position;
            const Vec3& p1 = mesh.vertices()[dest].position;
            if (glm::distance(p0, origin) <= kWeldTolerance &&
                glm::distance(p1, origin) > kWeldTolerance) {
                addUnique(out, p1);
            } else if (glm::distance(p1, origin) <= kWeldTolerance &&
                       glm::distance(p0, origin) > kWeldTolerance) {
                addUnique(out, p0);
            }
        }
        for (const Segment& seg : document.looseEdges()) {
            if (glm::distance(seg.a, origin) <= kWeldTolerance &&
                glm::distance(seg.b, origin) > kWeldTolerance) {
                addUnique(out, seg.b);
            } else if (glm::distance(seg.b, origin) <= kWeldTolerance &&
                       glm::distance(seg.a, origin) > kWeldTolerance) {
                addUnique(out, seg.a);
            }
        }
    };

    std::vector<Vec3> fromA;
    collectNeighbors(a, fromA);
    if (fromA.empty()) return false;

    std::vector<Vec3> fromB;
    collectNeighbors(b, fromB);
    if (fromB.empty()) return false;

    for (const Vec3& p : fromA) {
        bool meetsB = false;
        for (const Vec3& q : fromB) {
            if (glm::distance(p, q) <= kWeldTolerance) {
                meetsB = true;
                break;
            }
        }
        if (!meetsB) continue;

        const Vec3 uVec = p - a;
        const Vec3 vVec = b - p;
        const double uLen = glm::length(uVec);
        const double vLen = glm::length(vVec);
        if (uLen <= kWeldTolerance || vLen <= kWeldTolerance) continue;
        if (std::abs(glm::dot(uVec / uLen, vVec / vLen)) > 1e-4) continue;
        if (glm::length(glm::cross(uVec, vVec)) <= kGeometryEpsilon) continue;

        *cornerOut = p;
        return true;
    }
    return false;
}

}  // namespace

int pickLinkedInstanceAt(const Document& document, const Mesh& mesh, const Camera& camera,
                         const glm::dvec2& screen, int baseFace)
{
    if (baseFace < 0) baseFace = pickFace(mesh, camera, screen);
    return pickComponentInstance(document, mesh, camera, screen, baseFace).instanceId;
}

// ---------------------------------------------------------------------------
// Line
// ---------------------------------------------------------------------------

// The shortest length the millimetre-first workflow cares about. A picked
// endpoint lands on a whole one, so a run of segments drawn to the same length
// by eye stays exactly equal instead of drifting by a hair per segment. It is a
// length, not a unit: geometry is stored in metres whatever the project unit.
constexpr double kPickedLengthStep = 0.001;

void LineTool::activate()
{
    hasAnchor_ = false;
    pendingPoint_ = false;
    snap_ = SnapHit{};
    anchorReferences_.clear();
    placementPlane_ = ShapePlane{};
    lockValid_ = false;
    lockedAxis_ = -1;
    reference_.clear();
    preview_.clear();
}

void LineTool::cancel() { activate(); }

void LineTool::setDirectionLock(bool locked)
{
    if (locked == lockRequested_) return;
    lockRequested_ = locked;
    lockValid_ = false;
    // Capture what is on screen at the moment Shift goes down, not whatever the
    // next mouse move happens to infer. A pending capture is retried by hover()
    // in case there was no direction yet.
    if (locked) captureLockedDirection();
}

void LineTool::captureLockedDirection()
{
    if (!hasAnchor_ || !snap_.valid) return;

    const Vec3 direction = snap_.point - anchor_;
    const double magnitude = glm::length(direction);
    if (magnitude <= kGeometryEpsilon) return;

    lockDirection_ = direction / magnitude;
    lockValid_ = true;
}

Vec3 LineTool::currentDirection() const
{
    if (lockedAxis_ >= 0 && lockedAxis_ < 3) {
        Vec3 axis(0.0);
        axis[lockedAxis_] = 1.0;
        return axis;
    }
    if (directionLocked()) return lockDirection_;

    Vec3 direction = snap_.valid ? snap_.point - anchor_ : Vec3(0.0);
    const double magnitude = glm::length(direction);
    if (magnitude <= kGeometryEpsilon) return Vec3(1.0, 0.0, 0.0);
    return direction / magnitude;
}

Vec3 LineTool::pickedEndpoint() const
{
    if (!roundLength_ && !stockLengthSnap_) return snap_.point;

    const bool fixed = snap_.kind == SnapKind::Endpoint || snap_.kind == SnapKind::Point ||
                       snap_.kind == SnapKind::Midpoint || snap_.kind == SnapKind::OnEdge ||
                       snap_.kind == SnapKind::Intersection || snap_.kind == SnapKind::OnGuide;
    if (fixed) return snap_.point;

    const Vec3 delta = snap_.point - anchor_;
    const double length = glm::length(delta);
    // Closer than half a step is a click on the anchor, which is a point, not a
    // segment; rounding it would turn that into a zero-length line.
    if (length < kPickedLengthStep * 0.5) return snap_.point;

    double target = length;
    if (stockLengthSnap_) {
        target = snapToNextStockLength(length);
    } else {
        target = std::round(length / kPickedLengthStep) * kPickedLengthStep;
    }
    if (target <= 0.0 || target == length) return snap_.point;
    return anchor_ + delta * (target / length);
}

void LineTool::hover(const InferQuery& query)
{
    InferQuery local = query;
    local.anchor = hasAnchor_ ? &anchor_ : nullptr;
    local.allowOppositeEdge = hasAnchor_;
    local.allowDirections = hasAnchor_;
    local.allowIntersections = hasAnchor_;
    lockedAxis_ = local.lockedAxis;
    snap_ = infer(local);
    if (hasAnchor_) snap_ = planeFallback(local, placementPlane_, snap_);

    if (hasAnchor_ && lockRequested_) {
        if (!lockValid_) captureLockedDirection();
        if (lockValid_) {
            // Stay on the locked ray; the cursor only decides how far along it
            // the endpoint sits.
            const double along = glm::dot(snap_.point - anchor_, lockDirection_);
            snap_.point = anchor_ + lockDirection_ * along;
            snap_.valid = true;
            snap_.kind = SnapKind::None;
        }
    } else if (!hasAnchor_) {
        lockValid_ = false;
    }

    // A point the inference left free was placed by eye, so its distance from
    // the anchor lands on a whole millimetre. Points snapped to a vertex,
    // midpoint, edge, crossing or guide are real geometry and keep their exact
    // position, and a typed length is never rounded.
    if (hasAnchor_ && snap_.valid) snap_.point = pickedEndpoint();

    updateReferences();

    preview_.clear();
    if (hasAnchor_ && snap_.valid) {
        preview_.push_back(anchor_);
        preview_.push_back(snap_.point);
    }
}

bool LineTool::click(const InferQuery& query)
{
    hover(query);
    if (!snap_.valid) return false;

    if (!hasAnchor_) {
        anchor_ = snap_.point;
        placementPlane_ = planeAt(query, snap_);
        anchorReferences_ = referencesFor(snap_);
        hasAnchor_ = true;
        pendingPoint_ = true;
        hover(query);
        return false;
    }

    if (glm::distance(anchor_, snap_.point) <= kWeldTolerance) {
        // Clicking the anchor again leaves a point on its own: a zero-length
        // line is a marker the user can select, move and erase, not a segment.
        // The anchor stays, so drawing can continue from the same spot.
        pendingPoint_ = false;
        preview_.clear();
        return document_.addPoint(anchor_) >= 0;
    }

    const Vec3 target = snap_.point;
    // Resolve the new anchor's references before addEdge, while the half-edge
    // indices in the hit are still valid.
    anchorReferences_ = referencesFor(snap_);
    const bool changed = document_.addEdge(anchor_, target);
    anchor_ = target;
    if (query.mesh && query.camera && pickFace(*query.mesh, *query.camera, query.screen, query.cache) >= 0)
        placementPlane_ = planeAt(query, snap_);
    hasAnchor_ = true;
    pendingPoint_ = false;
    updateReferences();
    preview_.clear();
    return changed;
}

bool LineTool::commitPendingPoint()
{
    if (!hasAnchor_ || !pendingPoint_) return false;
    pendingPoint_ = false;
    return document_.addPoint(anchor_) >= 0;
}

bool LineTool::applyLength(double length)
{
    if (stockLengthSnap_) length = snapToNextStockLength(length);
    if (!hasAnchor_ || !snap_.valid || !(length > 0.0)) return false;
    if (!directionLocked() && glm::length(snap_.point - anchor_) <= kGeometryEpsilon) return false;

    const Vec3 direction = currentDirection();
    const Vec3 target = anchor_ + direction * length;
    anchorReferences_.clear();
    const bool changed = document_.addEdge(anchor_, target);
    anchor_ = target;
    pendingPoint_ = false;
    snap_.point = target;
    snap_.valid = true;
    snap_.kind = SnapKind::None;
    updateReferences();
    preview_.clear();
    return changed;
}

bool LineTool::previewLength(double length)
{
    if (stockLengthSnap_) length = snapToNextStockLength(length);
    if (!hasAnchor_ || !(length > 0.0)) return false;

    // Keep the locked direction, else the one the cursor established, else fall
    // back to +X when the mouse has not moved since the anchor was placed.
    const Vec3 direction = currentDirection();
    snap_.point = anchor_ + direction * length;
    snap_.valid = true;
    snap_.kind = SnapKind::None;
    preview_ = {anchor_, snap_.point};
    return true;
}

void LineTool::updateReferences()
{
    reference_ = anchorReferences_;
    if (!hasAnchor_ || !snap_.valid) return;

    // Two alignment lines crossing is how the middle of a face becomes visible.
    if (glm::distance(snap_.point, anchor_) <= kWeldTolerance) return;
    const std::vector<Vec3> cursor = referencesFor(snap_);
    reference_.insert(reference_.end(), cursor.begin(), cursor.end());
}

std::vector<Vec3> LineTool::referencesFor(const SnapHit& hit) const
{
    std::vector<Vec3> lines;
    if (hit.kind != SnapKind::Midpoint && hit.kind != SnapKind::OnEdge) return lines;

    Vec3 a(0.0);
    Vec3 b(0.0);
    Vec3 planeNormal(0.0, 0.0, 1.0);
    int edgeFace = -1;

    const Mesh& mesh = document_.mesh();
    if (hit.edge >= 0 && hit.edge < mesh.halfEdgeCount()) {
        const HalfEdge& edge = mesh.halfEdges()[hit.edge];
        if (edge.origin < 0 || edge.next < 0) return lines;
        const int destination = mesh.halfEdges()[edge.next].origin;
        if (destination < 0) return lines;
        a = mesh.vertices()[edge.origin].position;
        b = mesh.vertices()[destination].position;
        edgeFace = edge.face;
        if (edgeFace >= 0) {
            const Vec3 faceNormal = mesh.faceNormal(edgeFace);
            if (glm::length(faceNormal) > kGeometryEpsilon) planeNormal = glm::normalize(faceNormal);
        }
    } else if (hit.segment >= 0 &&
               hit.segment < static_cast<int>(document_.looseEdges().size())) {
        const Segment& segment = document_.looseEdges()[hit.segment];
        a = segment.a;
        b = segment.b;
    } else {
        return lines;
    }

    Vec3 along = b - a;
    const double length = glm::length(along);
    if (length <= kGeometryEpsilon) return lines;
    along /= length;

    // The perpendicular in the edge's own face, not in some arbitrary plane.
    Vec3 perpendicular = glm::cross(planeNormal, along);
    if (glm::length(perpendicular) <= kGeometryEpsilon)
        perpendicular = glm::cross(Vec3(0.0, 0.0, 1.0), along);
    if (glm::length(perpendicular) <= kGeometryEpsilon) return lines;
    perpendicular = glm::normalize(perpendicular);

    // Keep the reference local to the edge's face: enough to cross it, not the
    // whole model. A loose edge gets one and a half times its own length.
    double span = length * 1.5;
    if (edgeFace >= 0) {
        double radius = 0.0;
        for (const std::vector<int>& loop : mesh.faceLoops(edgeFace)) {
            for (int vertex : loop)
                radius = std::max(radius,
                                  glm::distance(mesh.vertices()[vertex].position, hit.point));
        }
        if (radius > 0.0) span = radius;
    }

    lines.push_back(hit.point - perpendicular * span);
    lines.push_back(hit.point + perpendicular * span);
    return lines;
}

Prompt LineTool::prompt(Unit unit) const
{
    if (!hasAnchor_) return {"Line: click the start point"};

    Prompt prompt{"Line: click the end point, or type a length (click here again to leave a "
                  "point)"};
    if (snap_.valid) {
        const double length = glm::distance(anchor_, snap_.point);
        if (length <= kWeldTolerance)
            prompt.text = "Line: click again to leave a point here, or move to draw";
        else if (length > kGeometryEpsilon) {
            prompt.text = "Line: %1 - click the end point, or type a length";
            prompt.first = formatLength(length, unit);
        }
    }
    if (directionLocked()) prompt.suffix = "(direction locked, release Shift to change it)";
    return prompt;
}

// ---------------------------------------------------------------------------
// Rectangle
// ---------------------------------------------------------------------------

namespace {

/// Corners of a `width` x `depth` rectangle leaving `corner` towards `cursor`,
/// wound counter-clockwise in (u, v). Shared by the pending shape and by a
/// typed correction of the shape that was just committed.
std::vector<Vec3> rectangleCorners(const ShapePlane& plane, const Vec3& corner,
                                   const Vec3& cursor, double width, double depth)
{
    const auto planeU = [&plane](const Vec3& point) {
        return glm::dot(point - plane.origin, plane.u);
    };
    const auto planeV = [&plane](const Vec3& point) {
        return glm::dot(point - plane.origin, plane.v);
    };
    const auto pointAt = [&plane](double u, double v) {
        return plane.origin + plane.u * u + plane.v * v;
    };

    // A typed size sets the dimensions but the quadrant still comes from where
    // the mouse is.
    const double cu = planeU(corner);
    const double cv = planeV(corner);
    const double sx = planeU(cursor) >= cu ? 1.0 : -1.0;
    const double sy = planeV(cursor) >= cv ? 1.0 : -1.0;
    const double u0 = std::min(cu, cu + sx * width);
    const double u1 = std::max(cu, cu + sx * width);
    const double v0 = std::min(cv, cv + sy * depth);
    const double v1 = std::max(cv, cv + sy * depth);

    return {pointAt(u0, v0), pointAt(u1, v0), pointAt(u1, v1), pointAt(u0, v1)};
}

}  // namespace

void RectangleTool::activate()
{
    hasCorner_ = false;
    hasFirstSnap_ = false;
    hasLast_ = false;
    hasAxisDirection_ = false;
    axisDirection_ = Vec3(0.0);
    anchor_ = Vec3(0.0);
    refused_ = false;
    sizeRefusal_ = PushPullRefusal::None;
    snap_ = SnapHit{};
    plane_ = ShapePlane{};
    hoverFaceId_ = -1;
    preview_.clear();
    previewFaces_.clear();
}

void RectangleTool::retargetPlane(const InferQuery& query)
{
    if (!hasCorner_ || !plane_.valid) return;

    const SnapHit under = infer(query);
    if (!under.valid) return;

    // Only a point demonstrably off the current plane can ask for another one. A
    // point on the edge where two faces meet belongs to both, so it keeps the
    // rectangle as it is and the plane cannot flicker along a shared edge.
    if (std::abs(glm::dot(under.point - plane_.origin, plane_.normal)) <= 1e-6) return;

    // Only a surface under the cursor says which plane the rectangle belongs in:
    // the ground, or a face the cursor is over. A vertex, an edge, a guide or an
    // axis is a point, not a plane, and letting one re-orient the rectangle made
    // it tumble whenever the cursor passed near other geometry. Every corner of
    // the face being drawn on then lay outside the rectangle's plane and the
    // pointer stopped snapping to them, which reads as "it cannot find the
    // points" while the corner was in fact found and thrown away.
    if (under.kind != SnapKind::None && under.kind != SnapKind::OnFace) return;
    if (under.kind == SnapKind::OnFace && drawingFaceAt(query, under) < 0) return;

    const ShapePlane next = planeAt(query, under);
    if (!next.valid) return;

    // The plane takes the new surface's orientation but keeps passing through the
    // first click: that point is the user's fixed reference and only the opposite
    // corner follows the cursor. Dropping the first point onto each new surface
    // instead moved the rectangle's own corner with the surface under the
    // pointer, which made a shape impossible to aim.
    plane_ = next;
    plane_.origin = anchor_;
    corner_ = anchor_;

    // A latched direction was read off the old plane and means nothing in the
    // new one.
    flattenLatchedAxis();
}

void RectangleTool::flattenLatchedAxis()
{
    if (!hasAxisDirection_) return;
    axisDirection_ -= plane_.normal * glm::dot(axisDirection_, plane_.normal);
    if (glm::length(axisDirection_) <= kGeometryEpsilon) {
        axisDirection_ = Vec3(0.0);
        hasAxisDirection_ = false;
    }
}

bool RectangleTool::tiltToContain(const Vec3& point)
{
    const Vec3 along = point - corner_;
    const double span = glm::length(along);
    if (span <= kGeometryEpsilon) return false;

    // Only the part of the normal perpendicular to the line between the two
    // points survives, so the rectangle tilts as little as it can while still
    // holding the point, and keeps the side it was being drawn from.
    Vec3 normal = plane_.normal - along * (glm::dot(plane_.normal, along) / (span * span));
    const double length = glm::length(normal);
    if (!(length > 1e-6)) return false;  // the point is straight above or below the corner
    normal /= length;

    if (glm::dot(normal, plane_.normal) > 1.0 - 1e-9) return true;  // already in the plane

    // The axes have to lie in the new plane; keeping the old u as far as it can
    // is what leaves the rectangle with the directions it had.
    Vec3 u = plane_.u - normal * glm::dot(plane_.u, normal);
    if (glm::length(u) <= 1e-6) u = Vec3(1.0, 0.0, 0.0) - normal * normal.x;
    if (glm::length(u) <= 1e-6) u = Vec3(0.0, 1.0, 0.0) - normal * normal.y;
    if (glm::length(u) <= 1e-6) return false;
    u = glm::normalize(u);

    plane_.normal = normal;
    plane_.u = u;
    plane_.v = glm::normalize(glm::cross(normal, u));
    plane_.origin = corner_;
    flattenLatchedAxis();
    return true;
}

SnapHit RectangleTool::secondCornerSnap(const InferQuery& query)
{
    const auto onPlane = [this](const Vec3& point) {
        return std::abs(glm::dot(point - plane_.origin, plane_.normal)) <= 1e-6;
    };

    InferQuery local = query;
    local.anchor = &corner_;
    const SnapHit hit = infer(local);
    if (hit.valid && onPlane(hit.point)) return hit;

    // A first click on a shared corner can take a wall's plane, because all
    // three faces meet at that one pixel and the wall faces the eye hardest.
    // The opposite corner settles which surface is meant: a face that meets the
    // snapped point and whose plane also holds the first corner is a plane both
    // corners lie in, which is the rectangle being drawn. Without this the
    // shape turned up a wall and stood on end, or missed the face entirely.
    if (hit.valid && query.camera) {
        const Mesh& mesh = document_.mesh();
        int best = -1;
        double bestFacing = 0.0;
        const Vec3 toEye = query.camera->eye() - hit.point;
        for (int face : facesMeetingHit(mesh, hit)) {
            if (!pointInFacePlane(mesh, face, corner_)) continue;
            if (!pointInFacePlane(mesh, face, hit.point)) continue;
            const double facing = glm::dot(mesh.faceNormal(face), toEye);
            if (facing <= bestFacing) continue;
            bestFacing = facing;
            best = face;
        }
        if (best >= 0) {
            plane_.normal = glm::normalize(mesh.faceNormal(best));
            const std::vector<int> loop = mesh.faceLoop(best);
            if (loop.size() >= 2) {
                const Vec3 edge = mesh.vertices()[loop[1]].position -
                                  mesh.vertices()[loop[0]].position;
                if (glm::length(edge) > kGeometryEpsilon) {
                    plane_.u = glm::normalize(edge);
                    const Vec3 v = glm::cross(plane_.normal, plane_.u);
                    if (glm::length(v) > kGeometryEpsilon) plane_.v = glm::normalize(v);
                }
            }
            plane_.origin = corner_;
            flattenLatchedAxis();
            return hit;
        }
    }

    // A corner, an edge point or a placed point is what the user aimed at. Every
    // other tool takes it; the rectangle used to drop it because it was not in
    // the plane, and put a ray-plane point near it instead, which is what made
    // the pointer look as if it could not find the point it was on.
    const bool pointSnap = hit.valid && (hit.kind == SnapKind::Endpoint ||
                                         hit.kind == SnapKind::Point ||
                                         hit.kind == SnapKind::Midpoint ||
                                         hit.kind == SnapKind::OnEdge ||
                                         hit.kind == SnapKind::Intersection);

    // If both corners are already joined by two perpendicular edges (for
    // example, a tilted opening left by removing a wedge), those edges define
    // the exact plane of the missing rectangle.
    if (pointSnap) {
        Vec3 rightCorner(0.0);
        if (findRightAngleCorner(document_, corner_, hit.point, &rightCorner)) {
            const Vec3 uVec = rightCorner - corner_;
            const Vec3 vVec = hit.point - rightCorner;
            Vec3 normal = glm::normalize(glm::cross(uVec, vVec));
            if (query.camera && glm::dot(normal, query.camera->eye() - hit.point) < 0.0)
                normal = -normal;
            plane_.normal = normal;
            plane_.u = glm::normalize(uVec);
            plane_.v = glm::normalize(glm::cross(plane_.normal, plane_.u));
            plane_.origin = corner_;
            axisDirection_ = uVec;
            hasAxisDirection_ = true;
            return hit;
        }
    }

    // Nothing but the two corners to go on: an opening has no face, and a
    // missing wall of a C-shaped recess is exactly that case. When both points
    // agree on one coordinate, the world plane through it is the surface the
    // rectangle belongs in — the wall that is not there. Tilting cannot find
    // it, because it keeps the old normal's side and slides off sideways.
    if (pointSnap) {
        const Vec3 delta = hit.point - corner_;
        int shared = -1;
        for (int axis = 0; axis < 3 && shared < 0; ++axis)
            if (std::abs(delta[axis]) <= kWeldTolerance) shared = axis;
        if (shared >= 0) {
            Vec3 normal(0.0);
            normal[shared] = 1.0;
            if (query.camera && glm::dot(normal, query.camera->eye() - hit.point) < 0.0)
                normal = -normal;

            // World axes in that plane, wound so u x v is the normal.
            const int a = (shared + 1) % 3;
            const int b = (shared + 2) % 3;
            Vec3 u(0.0);
            Vec3 v(0.0);
            u[a] = 1.0;
            v[b] = 1.0;
            if (glm::dot(glm::cross(u, v), normal) < 0.0) v = -v;

            plane_.normal = normal;
            plane_.u = u;
            plane_.v = v;
            plane_.origin = corner_;
            flattenLatchedAxis();
            return hit;
        }
    }
    if (pointSnap) {
        const ShapePlane before = plane_;
        if (tiltToContain(hit.point)) {
            // A point in line with one of the axes would make the rectangle a
            // line: keep the plane the user was drawing in and project there.
            const double width = std::abs(glm::dot(hit.point - corner_, plane_.u));
            const double depth = std::abs(glm::dot(hit.point - corner_, plane_.v));
            if (width > kWeldTolerance && depth > kWeldTolerance) return hit;
        }
        plane_ = before;
    }

    return rayPlaneHit(query, plane_);
}

void RectangleTool::alignToHoveredGeometry(const InferQuery& query)
{
    if (!plane_.valid || !query.camera) return;
    const Mesh& mesh = document_.mesh();

    const auto onPlane = [this](const Vec3& point) {
        return std::abs(glm::dot(point - plane_.origin, plane_.normal)) <= 1e-6;
    };

    // A mesh edge or a drawn line under the cursor is the strongest statement of
    // "these are the directions here", so it is latched and outranks the face.
    Vec3 hovered(0.0);
    if (snap_.edge >= 0 && snap_.edge < mesh.halfEdgeCount()) {
        const HalfEdge& edge = mesh.halfEdges()[snap_.edge];
        if (edge.origin >= 0 && edge.next >= 0) {
            const Vec3 from = mesh.vertices()[edge.origin].position;
            const Vec3 to = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
            if (onPlane(from) && onPlane(to)) hovered = to - from;
        }
    }
    if (glm::length(hovered) <= kGeometryEpsilon && snap_.segment >= 0 &&
        snap_.segment < static_cast<int>(document_.looseEdges().size())) {
        const Segment& segment = document_.looseEdges()[snap_.segment];
        if (onPlane(segment.a) && onPlane(segment.b)) hovered = segment.b - segment.a;
    }
    // A vertex snap carries no edge of its own, so every corner of a face used to
    // fall back to the same face basis and nothing changed as the cursor moved
    // between them. The edges meeting the vertex are the directions there; take
    // the one that runs the way the cursor is heading from the first corner.
    if (glm::length(hovered) <= kGeometryEpsilon && hasCorner_ && snap_.vertex >= 0 &&
        snap_.vertex < mesh.vertexCount()) {
        const Vec3 vertexPoint = mesh.vertices()[snap_.vertex].position;
        const Vec3 fromCorner = vertexPoint - corner_;
        const Vec3 headingDirection =
            fromCorner - plane_.normal * glm::dot(fromCorner, plane_.normal);
        if (glm::length(headingDirection) > kGeometryEpsilon) {
            const Vec3 heading = glm::normalize(headingDirection);
            double bestScore = -1.0;
            for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
                const HalfEdge& edge = mesh.halfEdges()[h];
                if (edge.origin < 0 || edge.next < 0) continue;
                const int nextOrigin = mesh.halfEdges()[edge.next].origin;
                if (nextOrigin < 0) continue;
                const Vec3& from = mesh.vertices()[edge.origin].position;
                const Vec3& to = mesh.vertices()[nextOrigin].position;
                Vec3 candidate(0.0);
                if (edge.origin == snap_.vertex) candidate = to - from;
                else if (nextOrigin == snap_.vertex) candidate = from - to;
                else continue;
                const double length = glm::length(candidate);
                if (length <= kGeometryEpsilon) continue;
                if (!onPlane(from) || !onPlane(to)) continue;
                const double score = std::abs(glm::dot(candidate / length, heading));
                if (score <= bestScore) continue;
                bestScore = score;
                hovered = candidate;
            }
        }
    }

    if (glm::length(hovered) > kGeometryEpsilon) {
        axisDirection_ = hovered;
        hasAxisDirection_ = true;
    }

    Vec3 direction = hasAxisDirection_ ? axisDirection_ : Vec3(0.0);
    if (glm::length(direction) <= kGeometryEpsilon) {
        // Nothing latched: the face under the cursor supplies the directions.
        const int face = pickFace(mesh, *query.camera, query.screen, query.cache);
        if (face >= 0 && face < mesh.faceCount()) {
            const std::vector<int> loop = mesh.faceLoop(face);
            if (loop.size() >= 2) {
                const Vec3 from = mesh.vertices()[loop[0]].position;
                const Vec3 to = mesh.vertices()[loop[1]].position;
                if (onPlane(from) && onPlane(to)) direction = to - from;
            }
        }
    }
    if (glm::length(direction) <= kGeometryEpsilon) return;

    const Vec3 u = glm::normalize(direction);
    const Vec3 v = glm::cross(plane_.normal, u);
    if (glm::length(v) <= kGeometryEpsilon) return;
    plane_.u = u;
    plane_.v = glm::normalize(v);
}

void RectangleTool::cancel() { activate(); }

void RectangleTool::hover(const InferQuery& query)
{
    preview_.clear();
    // Moving the cursor keeps the typed-correction window open: it is a natural
    // movement right after finishing a shape. Only a click clears it.
    if (!query.camera) {
        snap_ = SnapHit{};
        return;
    }
    // Moving on after a refused click asks for a new corner, so the refused
    // sentence belongs to that click rather than staying on screen while the
    // pointer moves. A failed typed height keeps its own sentence until the
    // next click or a typed flat size replaces it.
    if (hasCorner_) refused_ = false;

    // The plane is not frozen by the first click: a cursor that moves onto
    // another surface takes the rectangle with it.
    if (hasCorner_) retargetPlane(query);
    snap_ = hasCorner_ ? secondCornerSnap(query) : infer(query);
    // Remember the face under the pointer before the first click: at a shared
    // corner the click itself lands on a vertex, which names no face.
    if (!hasCorner_ && snap_.valid && snap_.kind == SnapKind::OnFace && snap_.face >= 0)
        hoverFaceId_ = document_.mesh().faceId(snap_.face);
    cursor_ = snap_.point;
    // The axes follow what is under the cursor, not only the first click: point
    // at a board's edge or a line drawn on the face and the rectangle turns to
    // run along it.
    alignToHoveredGeometry(query);
    updatePreview();
}

bool RectangleTool::click(const InferQuery& query)
{
    hover(query);
    refused_ = false;
    sizeRefusal_ = PushPullRefusal::None;
    if (!snap_.valid) return false;

    if (!hasCorner_) {
        // Starting the next shape closes the window for a typed correction.
        hasLast_ = false;
        plane_ = planeAt(query, snap_, hoverFaceId_);
        if (!plane_.valid) return false;
        // The plane may be an opening's rather than the one the inferred point
        // sits on, so the corner is the inferred point put on that plane.
        corner_ = plane_.origin;
        anchor_ = corner_;
        firstSnap_ = snap_.point;
        hasFirstSnap_ = true;
        hasCorner_ = true;
        cursor_ = corner_;
        alignToHoveredGeometry(query);
        updatePreview();
        return false;
    }

    const double width = this->width();
    const double depth = this->depth();
    // A second click on the first corner asks for nothing; keep the corner so
    // the opposite one can simply be moved further out.
    if (width <= kWeldTolerance || depth <= kWeldTolerance) {
        refused_ = true;
        return false;
    }

    // Two clicks on the boundary of one open rim are a request to close that
    // opening. A rim can fold where an extruded profile steps, and no rectangle
    // covers a folded rim: the rectangle is built on one plane and misses the
    // rest of the hole, or is refused. Closing the rim itself does what was
    // asked, with one face per planar part of it.
    if (hasFirstSnap_) {
        const std::vector<int> cycle = rimThrough(document_.mesh(), firstSnap_, snap_.point);
        if (cycle.size() >= 3 && document_.fillRim(cycle)) {
            hasCorner_ = false;
            hasFirstSnap_ = false;
            hasAxisDirection_ = false;
            axisDirection_ = Vec3(0.0);
            hasLast_ = false;
            preview_.clear();
            return true;
        }
    }

    const std::uint64_t revision = document_.revision();
    if (!document_.addFace(corners(width, depth))) {
        // Dropping the corner here used to be silently indistinguishable from
        // the rectangle tool not working at all: no face, no message, and the
        // shape gone. Keep it and let the prompt say the face was refused.
        refused_ = true;
        return false;
    }

    hasCorner_ = false;
    hasFirstSnap_ = false;
    hasAxisDirection_ = false;
    axisDirection_ = Vec3(0.0);
    preview_.clear();
    // A rectangle over an existing face adds nothing, so there is no shape for a
    // typed size to retarget and no step for it to undo.
    if (document_.revision() == revision) {
        hasLast_ = false;
        return true;
    }
    hasLast_ = true;
    lastPlane_ = plane_;
    lastCorner_ = corner_;
    lastCursor_ = cursor_;
    lastRevision_ = document_.revision();
    return true;
}

double RectangleTool::planeU(const Vec3& point) const
{
    return glm::dot(point - plane_.origin, plane_.u);
}

double RectangleTool::planeV(const Vec3& point) const
{
    return glm::dot(point - plane_.origin, plane_.v);
}

std::vector<Vec3> RectangleTool::corners(double width, double depth) const
{
    return rectangleCorners(plane_, corner_, cursor_, width, depth);
}

bool RectangleTool::place(double width, double depth)
{
    if (!hasCorner_ || !plane_.valid) return false;
    refused_ = false;
    sizeRefusal_ = PushPullRefusal::None;
    const std::uint64_t revision = document_.revision();
    if (!document_.addFace(corners(width, depth))) {
        refused_ = true;
        return false;
    }
    hasCorner_ = false;
    hasAxisDirection_ = false;
    axisDirection_ = Vec3(0.0);
    preview_.clear();
    if (document_.revision() == revision) {
        hasLast_ = false;
        return true;
    }
    hasLast_ = true;
    lastPlane_ = plane_;
    lastCorner_ = corner_;
    lastCursor_ = cursor_;
    lastRevision_ = document_.revision();
    return true;
}

bool RectangleTool::applySize(double width, double depth)
{
    if (width <= kWeldTolerance || depth <= kWeldTolerance) return false;
    if (hasCorner_) return place(width, depth);
    return resizeLast(width, depth);
}

bool RectangleTool::applySize(double width, double depth, double height)
{
    if (width <= kWeldTolerance || depth <= kWeldTolerance) return false;
    // No height is the ordinary two-number rectangle, which also works as a
    // correction of the one just committed.
    if (std::abs(height) <= kWeldTolerance) return applySize(width, depth);

    refused_ = false;
    sizeRefusal_ = PushPullRefusal::None;
    PushPullRefusal refusal = PushPullRefusal::None;

    if (!hasCorner_) {
        // The rectangle is already committed and the third number arrives
        // afterwards, which is the order most people type in. The commit is
        // undone and the shape drawn again as a box, so the pair is still one
        // undo step; that is the same trick the two-number resize uses.
        if (!hasLast_ || !lastPlane_.valid) return false;
        if (document_.revision() != lastRevision_) return false;
        const std::vector<Vec3> points =
            rectangleCorners(lastPlane_, lastCorner_, lastCursor_, width, depth);
        if (!document_.undo()) return false;
        if (!document_.addFaceAndExtrude(points, height, &refusal)) {
            document_.redo();  // put back the rectangle the box replaced
            preview_.clear();
            previewFaces_.clear();
            if (refusal != PushPullRefusal::None) sizeRefusal_ = refusal;
            return false;
        }
        hasLast_ = false;
        preview_.clear();
        previewFaces_.clear();
        return true;
    }

    if (!document_.addFaceAndExtrude(corners(width, depth), height, &refusal)) {
        // The model is back as it was, so the corner is kept and the reason is
        // shown: another size or another click can still make the box.
        preview_.clear();
        previewFaces_.clear();
        if (refusal != PushPullRefusal::None)
            sizeRefusal_ = refusal;
        else
            refused_ = true;  // no new area: there was nothing to push
        return false;
    }

    hasCorner_ = false;
    hasAxisDirection_ = false;
    axisDirection_ = Vec3(0.0);
    preview_.clear();
    previewFaces_.clear();
    // The shape is finished, so there is no committed rectangle left for a
    // later width,depth to resize.
    hasLast_ = false;
    return true;
}

bool RectangleTool::resizeLast(double width, double depth)
{
    if (!hasLast_ || hasCorner_ || !lastPlane_.valid) return false;
    if (width <= kWeldTolerance || depth <= kWeldTolerance) return false;
    // The rectangle's own step must still be the last edit, or undoing it would
    // throw away something else.
    if (document_.revision() != lastRevision_) return false;
    refused_ = false;
    sizeRefusal_ = PushPullRefusal::None;

    const std::vector<Vec3> points =
        rectangleCorners(lastPlane_, lastCorner_, lastCursor_, width, depth);
    if (!document_.undo()) return false;
    if (!document_.addFace(points)) {
        document_.redo();  // put the rectangle we replaced back
        return false;
    }
    lastRevision_ = document_.revision();
    preview_.clear();
    return true;
}

bool RectangleTool::previewSize(double width, double depth)
{
    if (width <= kWeldTolerance || depth <= kWeldTolerance) return false;

    std::vector<Vec3> points;
    if (hasCorner_) {
        points = corners(width, depth);
    } else if (hasLast_ && lastPlane_.valid) {
        points = rectangleCorners(lastPlane_, lastCorner_, lastCursor_, width, depth);
    } else {
        return false;
    }

    preview_.clear();
    previewFaces_.clear();
    for (std::size_t i = 0; i < points.size(); ++i) {
        preview_.push_back(points[i]);
        preview_.push_back(points[(i + 1) % points.size()]);
    }
    return true;
}

bool RectangleTool::previewSize(double width, double depth, double height)
{
    if (std::abs(height) <= kWeldTolerance) return previewSize(width, depth);

    std::vector<Vec3> base;
    Vec3 normal(0.0);
    if (hasCorner_ && plane_.valid) {
        base = corners(width, depth);
        normal = plane_.normal;
    } else if (hasLast_ && lastPlane_.valid) {
        base = rectangleCorners(lastPlane_, lastCorner_, lastCursor_, width, depth);
        normal = lastPlane_.normal;
    } else {
        return false;
    }
    if (base.size() < 3) return false;

    const Vec3 lift = normal * height;
    const std::size_t count = base.size();

    // The footprint, the same outline lifted, and a corner joining the two: the
    // box the third number will make, drawn before Enter commits it. A negative
    // height lifts the other way, which is why the lift is added rather than
    // pushed down from the top. The walls and the top are also given as
    // triangles, so the viewport can shade the volume instead of only outlining
    // it.
    preview_.clear();
    previewFaces_.clear();
    for (std::size_t i = 0; i < count; ++i) {
        const Vec3 low = base[i];
        const Vec3 nextLow = base[(i + 1) % count];
        const Vec3 high = low + lift;
        const Vec3 nextHigh = nextLow + lift;
        preview_.push_back(low);
        preview_.push_back(nextLow);
        preview_.push_back(high);
        preview_.push_back(nextHigh);
        preview_.push_back(low);
        preview_.push_back(high);

        previewFaces_.push_back(low);
        previewFaces_.push_back(nextLow);
        previewFaces_.push_back(nextHigh);
        previewFaces_.push_back(low);
        previewFaces_.push_back(nextHigh);
        previewFaces_.push_back(high);
    }
    // The top, as a fan from its first corner.
    for (std::size_t i = 1; i + 1 < count; ++i) {
        previewFaces_.push_back(base[0] + lift);
        previewFaces_.push_back(base[i] + lift);
        previewFaces_.push_back(base[i + 1] + lift);
    }
    return true;
}

void RectangleTool::updatePreview()
{
    preview_.clear();
    previewFaces_.clear();
    if (!hasCorner_ || !snap_.valid) return;

    const std::vector<Vec3> points = corners(width(), depth());
    for (std::size_t i = 0; i < points.size(); ++i) {
        preview_.push_back(points[i]);
        preview_.push_back(points[(i + 1) % points.size()]);
    }
}

static const char* pushPullRefusalText(PushPullRefusal refusal);

Prompt RectangleTool::prompt(Unit unit) const
{
    // A refused height has its own sentence: it was the push that said no, and
    // the face was taken back with it.
    if (sizeRefusal_ != PushPullRefusal::None) {
        Prompt refusedBox;
        refusedBox.text = pushPullRefusalText(sizeRefusal_);
        refusedBox.alert = true;
        return refusedBox;
    }
    if (refused_) {
        Prompt refusal;
        refusal.text = "Rectangle: refused - no face could be added there";
        refusal.alert = true;
        return refusal;
    }
    if (!hasCorner_)
        return hasLast_ ? Prompt{"Rectangle: type a new width,depth to resize the last one"}
                        : Prompt{"Rectangle: click the first corner"};
    if (!snap_.valid)
        return {"Rectangle: click the opposite corner, or type width,depth - add a height for a "
                "box"};

    return {"Rectangle: %1 x %2 - click the opposite corner, or type width,depth - add a height "
            "for a box",
            nullptr, formatLength(width(), unit), formatLength(depth(), unit)};
}

// ---------------------------------------------------------------------------
// Selection
// ---------------------------------------------------------------------------

namespace {

/// How close to a corner, an edge or a drawn line the pointer has to be to take
/// it instead of the face under it, once the pointer is inside a face. The
/// ordinary snap budget is wider, which is right in open space but is most of a
/// small face.
constexpr double kSelectOnEdgePixels = 7.0;

/// The share of the face's width through the pointer that a corner or an edge
/// may claim inside it. A fraction rather than a fixed distance, because a fixed
/// budget is wrong for a thin face: on a strip a few pixels wide every point
/// inside it is within any useful budget of its own edges, so the face could
/// never be picked.
constexpr double kSelectFaceReachShare = 0.4;

/// Never less than this, so a line can still be caught inside a face.
constexpr double kSelectReachFloorPixels = 2.0;

/// The reach a corner or an edge gets inside `face`: the ordinary budget when the
/// face has room to spare, less for a thin one. The width used is the chord
/// through the pointer, from the nearest boundary to the far side, so a strip is
/// measured across itself however it lies on screen. Both numbers are screen
/// pixels, so foreshortening cancels out of the comparison.
double inFaceReach(const Mesh& mesh, int face, const Camera& camera, const glm::dvec2& screen)
{
    std::vector<glm::dvec2> loop;
    for (int vertex : mesh.faceLoop(face)) {
        glm::dvec2 point;
        if (!camera.project(mesh.vertices()[vertex].position, point)) return kSelectOnEdgePixels;
        loop.push_back(point);
    }
    if (loop.size() < 3) return kSelectOnEdgePixels;

    const auto cross = [](const glm::dvec2& a, const glm::dvec2& b) {
        return a.x * b.y - a.y * b.x;
    };

    // Nearest boundary edge, and the point on it closest to the pointer.
    double nearest = std::numeric_limits<double>::max();
    glm::dvec2 nearestPoint{0.0};
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const glm::dvec2 a = loop[i];
        const glm::dvec2 edge = loop[(i + 1) % loop.size()] - a;
        const double lengthSquared = glm::dot(edge, edge);
        const double t = lengthSquared > 1e-12
                             ? std::clamp(glm::dot(screen - a, edge) / lengthSquared, 0.0, 1.0)
                             : 0.0;
        const glm::dvec2 closest = a + edge * t;
        const double distance = glm::distance(closest, screen);
        if (distance >= nearest) continue;
        nearest = distance;
        nearestPoint = closest;
    }
    if (!(nearest > 1e-9)) return kSelectReachFloorPixels;

    // How far the face runs on the other side, along the line out of that edge.
    const glm::dvec2 direction = (screen - nearestPoint) / nearest;
    double far = 0.0;
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const glm::dvec2 a = loop[i];
        const glm::dvec2 edge = loop[(i + 1) % loop.size()] - a;
        const double denominator = cross(direction, edge);
        if (std::abs(denominator) <= 1e-12) continue;
        const glm::dvec2 offset = a - screen;
        const double along = cross(offset, edge) / denominator;
        const double edgeParameter = cross(offset, direction) / denominator;
        if (!(along > 0.0) || edgeParameter < 0.0 || edgeParameter > 1.0) continue;
        far = std::max(far, along);
    }
    if (!(far > 0.0)) return kSelectOnEdgePixels;

    return std::clamp((nearest + far) * kSelectFaceReachShare, kSelectReachFloorPixels,
                      kSelectOnEdgePixels);
}

/// Whether any part of the screen-space `polygon` lies inside the box. Clipping
/// the polygon to the four sides leaves exactly the overlap, so a box that
/// catches a corner of a face counts: the old rule asked whether the face's
/// centre was inside, which made a drag feel as if it had to cover the face.
bool polygonMeetsBox(const std::vector<glm::dvec2>& polygon, const glm::dvec2& low,
                     const glm::dvec2& high)
{
    if (polygon.size() < 3) return false;

    // Most faces in a drag are nowhere near the box: reject them on their
    // screen bounds before clipping, and take a face with a corner already
    // inside the box without clipping at all.
    double minX = polygon.front().x;
    double maxX = minX;
    double minY = polygon.front().y;
    double maxY = minY;
    for (const glm::dvec2& point : polygon) {
        minX = std::min(minX, point.x);
        maxX = std::max(maxX, point.x);
        minY = std::min(minY, point.y);
        maxY = std::max(maxY, point.y);
        if (point.x >= low.x && point.x <= high.x && point.y >= low.y && point.y <= high.y)
            return true;
    }
    if (maxX < low.x || minX > high.x || maxY < low.y || minY > high.y) return false;

    std::vector<glm::dvec2> clipped = polygon;
    const auto clip = [&clipped](int axis, double limit, bool keepAbove) {
        const auto along = [axis](const glm::dvec2& point) {
            return axis == 0 ? point.x : point.y;
        };
        std::vector<glm::dvec2> kept;
        kept.reserve(clipped.size() + 4);
        for (std::size_t i = 0; i < clipped.size(); ++i) {
            const glm::dvec2& from = clipped[i];
            const glm::dvec2& to = clipped[(i + 1) % clipped.size()];
            const bool fromInside = keepAbove ? along(from) >= limit : along(from) <= limit;
            const bool toInside = keepAbove ? along(to) >= limit : along(to) <= limit;
            if (fromInside) kept.push_back(from);
            if (fromInside == toInside) continue;
            const double span = along(to) - along(from);
            if (std::abs(span) <= 1e-12) continue;
            const double t = (limit - along(from)) / span;
            glm::dvec2 crossing = from + (to - from) * t;
            if (axis == 0)
                crossing.x = limit;
            else
                crossing.y = limit;
            kept.push_back(crossing);
        }
        clipped = std::move(kept);
    };

    clip(0, low.x, true);
    clip(0, high.x, false);
    clip(1, low.y, true);
    clip(1, high.y, false);
    return clipped.size() >= 3;
}

/// Whether any part of the screen-space segment lies inside the box.
bool segmentMeetsBox(const glm::dvec2& a, const glm::dvec2& b, const glm::dvec2& low,
                     const glm::dvec2& high)
{
    const auto inside = [&low, &high](const glm::dvec2& point) {
        return point.x >= low.x && point.x <= high.x && point.y >= low.y &&
               point.y <= high.y;
    };
    if (inside(a) || inside(b)) return true;

    // Both ends outside: a segment reaches the box only across one of its sides.
    const auto side = [](const glm::dvec2& origin, const glm::dvec2& first,
                         const glm::dvec2& second) {
        return (first.x - origin.x) * (second.y - origin.y) -
               (first.y - origin.y) * (second.x - origin.x);
    };
    const auto crosses = [&side](const glm::dvec2& p, const glm::dvec2& q,
                                 const glm::dvec2& r, const glm::dvec2& s) {
        const double pSide = side(r, s, p);
        const double qSide = side(r, s, q);
        const double rSide = side(p, q, r);
        const double sSide = side(p, q, s);
        return ((pSide > 0.0) != (qSide > 0.0)) && ((rSide > 0.0) != (sSide > 0.0));
    };
    return crosses(a, b, {low.x, low.y}, {high.x, low.y}) ||
           crosses(a, b, {high.x, low.y}, {high.x, high.y}) ||
           crosses(a, b, {high.x, high.y}, {low.x, high.y}) ||
           crosses(a, b, {low.x, high.y}, {low.x, low.y});
}

}  // namespace

void SelectTool::activate()
{
    hoveredFace_ = -1;
    hoveredEdge_ = -1;
    hoveredVertex_ = -1;
    hoveredPoint_ = -1;
    hoveredSegment_ = -1;
    hoveredGuide_ = -1;
    hoveredInstance_ = -1;
    hoveredKind_ = SelectionKind::None;
}

bool SelectTool::inScope(int face) const
{
    if (scope_.empty()) return true;
    return std::find(scope_.begin(), scope_.end(), face) != scope_.end();
}

bool SelectTool::edgeInScope(int halfEdge) const
{
    if (scope_.empty()) return true;
    const Mesh& mesh = document_.mesh();
    if (halfEdge < 0 || halfEdge >= mesh.halfEdgeCount()) return false;

    const std::vector<HalfEdge>& edges = mesh.halfEdges();
    const HalfEdge& edge = edges[halfEdge];
    if (inScope(edge.face)) return true;
    const int twin = edge.twin;
    return twin >= 0 && twin < mesh.halfEdgeCount() && inScope(edges[twin].face);
}

bool SelectTool::vertexInScope(int vertex) const
{
    if (scope_.empty()) return true;
    // Any face around the vertex being edited makes the vertex part of the
    // component, which keeps a shared corner pickable from inside.
    const Mesh& mesh = document_.mesh();
    for (const HalfEdge& edge : mesh.halfEdges()) {
        if (edge.origin != vertex) continue;
        if (inScope(edge.face)) return true;
    }
    return false;
}

bool SelectTool::isSelected(int face) const
{
    const std::vector<int>& faces = document_.selection().faces;
    return std::find(faces.begin(), faces.end(), face) != faces.end();
}

bool SelectTool::isSelected(SelectionKind kind, int index) const
{
    const std::vector<int>* values = nullptr;
    switch (kind) {
        case SelectionKind::Face: values = &document_.selection().faces; break;
        case SelectionKind::Edge: values = &document_.selection().edges; break;
        case SelectionKind::Vertex: values = &document_.selection().vertices; break;
        case SelectionKind::Point: values = &document_.selection().points; break;
        case SelectionKind::Segment: values = &document_.selection().segments; break;
        case SelectionKind::Guide: values = &document_.selection().guides; break;
        case SelectionKind::Instance: values = &document_.selection().instances; break;
        case SelectionKind::None: return false;
    }
    return std::find(values->begin(), values->end(), index) != values->end();
}

bool SelectTool::sameSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                               const std::vector<int>& vertices,
                               const std::vector<int>& points,
                               const std::vector<int>& segments,
                               const std::vector<int>& guides,
                               const std::vector<int>& instances) const
{
    const auto same = [](const std::vector<int>& a, const std::vector<int>& b) {
        if (a.size() != b.size()) return false;
        for (int value : a) {
            if (std::find(b.begin(), b.end(), value) == b.end()) return false;
        }
        return true;
    };
    const Selection& current = document_.selection();
    return same(current.faces, faces) && same(current.edges, edges) &&
           same(current.vertices, vertices) && same(current.points, points) &&
           same(current.segments, segments) && same(current.guides, guides) &&
           same(current.instances, instances);
}

void SelectTool::setHovered(SelectionKind kind, int index)
{
    hoveredKind_ = kind;
    hoveredFace_ = kind == SelectionKind::Face ? index : -1;
    hoveredEdge_ = kind == SelectionKind::Edge ? index : -1;
    hoveredVertex_ = kind == SelectionKind::Vertex ? index : -1;
    hoveredPoint_ = kind == SelectionKind::Point ? index : -1;
    hoveredSegment_ = kind == SelectionKind::Segment ? index : -1;
    hoveredGuide_ = kind == SelectionKind::Guide ? index : -1;
    hoveredInstance_ = kind == SelectionKind::Instance ? index : -1;
}

void SelectTool::hover(const InferQuery& query)
{
    WB_PROFILE_SCOPE("SelectTool::hover");
    setHovered(SelectionKind::None, -1);
    if (!query.camera || !query.mesh) return;

    // A face hides the geometry behind it: without this, a cube's back edges
    // would be picked through its front face, because the highlight is drawn
    // over the model. X-ray drawing sees through, so it is exempt.
    const auto hidden = [&query](const Vec3& point) {
        return !query.seeThrough && hiddenBehindFaces(*query.mesh, *query.camera, point);
    };

    // A point is a small dot, so it is picked before the wider geometry behind
    // it. Points belong to no component, so an open component leaves them out of
    // reach like the rest of the model.
    if (!scoped()) {
        const int point = pickPointMarker(document_, query, query.tolerancePixels);
        if (point >= 0) {
            setHovered(SelectionKind::Point, point);
            return;
        }
    }

    // The face under the pointer, asked before the thin targets. Inside a face
    // they get a tighter reach than the snap budget: ten pixels is most of a
    // small face, so its own corners and edges used to take every click meant
    // for it. The reach also shrinks with the face, because on a thin strip a
    // fixed one covers the whole surface and the middle is still an edge.
    const int faceUnder = pickFace(*query.mesh, *query.camera, query.screen, query.cache);

    // A linked placement is one object, so a click anywhere on it takes the
    // placement rather than one of its definition faces. It only wins when it
    // is the surface nearest the eye: the base model and nearer copies still
    // hide it.
    if (!scoped()) {
        const InstancePick instance =
            pickComponentInstance(document_, *query.mesh, *query.camera, query.screen,
                                  faceUnder);
        if (instance.instanceId >= 0) {
            setHovered(SelectionKind::Instance, instance.instanceId);
            return;
        }
    }

    const double thinTolerance =
        faceUnder >= 0 ? inFaceReach(*query.mesh, faceUnder, *query.camera, query.screen)
                       : query.tolerancePixels;

    // Entities outside the component being edited are not hover targets: the
    // rest of the model is still drawn, but the pointer passes through it.
    const int vertex = pickVertex(*query.mesh, *query.camera, query.screen, thinTolerance, query.cache);
    if (vertex >= 0 && vertexInScope(vertex) &&
        !hidden(query.mesh->vertices()[vertex].position)) {
        setHovered(SelectionKind::Vertex, vertex);
        return;
    }

    const int edge = pickEdge(*query.mesh, *query.camera, query.screen, thinTolerance, query.cache);
    if (edge >= 0 && edgeInScope(edge) &&
        !hidden(closestPointOnHalfEdge(*query.mesh, *query.camera, edge, query.screen))) {
        setHovered(SelectionKind::Edge, edge);
        return;
    }

    // A line drawn outside the mesh — on the ground, or on a face without
    // reaching its boundary — is real geometry too. It is checked before the
    // face, otherwise the surface behind it would always take the click and the
    // line could never be picked back up. A component edit leaves it alone: the
    // line belongs to the model, not to the component being edited.
    if (!scoped() && query.segments) {
        const int segment = pickSegment(*query.segments, *query.camera, query.screen,
                                        thinTolerance);
        if (segment >= 0 && segment < static_cast<int>(query.segments->size()) &&
            !hidden(closestPointOnSegment((*query.segments)[segment], *query.camera,
                                          query.screen))) {
            setHovered(SelectionKind::Segment, segment);
            return;
        }
    }

    // A guide is drawn over the model, so it is picked before the face it
    // crosses — otherwise a guide lying in front of a surface could never be
    // removed — and with the reach a drawn line has, since it is the same kind
    // of thin target. Guides belong to no component, so editing one leaves them
    // pickable, exactly as the eraser has them.
    {
        const int guideHit = pickGuide(document_.guides(), *query.camera, query.screen, 8.0);
        if (guideHit >= 0) {
            setHovered(SelectionKind::Guide, guideHit);
            return;
        }
    }

    // Just outside an outline the boundary edge takes the click, which is what
    // an edge's reach is for: a face's own boundary always answers first within
    // the same budget, so there is no nearer face to fall back to out here.
    setHovered(faceUnder >= 0 && inScope(faceUnder) ? SelectionKind::Face
                                                    : SelectionKind::None,
               faceUnder);
}

bool SelectTool::selectText(int index, bool additive)
{
    Selection& current = document_.selection();
    if (index < 0 || index >= static_cast<int>(document_.texts().size())) {
        if (current.texts.empty()) return false;
        current.texts.clear();
        return true;
    }

    if (!additive) {
        // Faces, lines and points all give way to the label: clicking one thing
        // replaces what was selected, whatever kind it was.
        const bool unchanged = current.faces.empty() && current.edges.empty() &&
                               current.vertices.empty() && current.points.empty() &&
                               current.segments.empty() && current.dimensions.empty() &&
                               current.texts.size() == 1 && current.texts.front() == index;
        if (unchanged) return false;
        current.clear();
        current.texts = {index};
        return true;
    }

    const auto found = std::find(current.texts.begin(), current.texts.end(), index);
    if (found != current.texts.end())
        current.texts.erase(found);
    else
        current.texts.push_back(index);
    return true;
}

bool SelectTool::selectDimension(int index, bool additive)
{
    Selection& current = document_.selection();
    if (index < 0 || index >= static_cast<int>(document_.dimensions().size())) {
        if (current.dimensions.empty()) return false;
        current.dimensions.clear();
        return true;
    }

    if (!additive) {
        const bool unchanged = current.faces.empty() && current.edges.empty() &&
                               current.vertices.empty() && current.points.empty() &&
                               current.segments.empty() && current.texts.empty() &&
                               current.guides.empty() && current.dimensions.size() == 1 &&
                               current.dimensions.front() == index;
        if (unchanged) return false;
        current.clear();
        current.dimensions = {index};
        return true;
    }

    const auto found = std::find(current.dimensions.begin(), current.dimensions.end(), index);
    if (found != current.dimensions.end())
        current.dimensions.erase(found);
    else
        current.dimensions.push_back(index);
    return true;
}

bool SelectTool::selectGuide(int index, bool additive)
{
    Selection& current = document_.selection();
    if (index < 0 || index >= static_cast<int>(document_.guides().size())) {
        if (current.guides.empty()) return false;
        current.guides.clear();
        return true;
    }
    if (!additive) {
        const bool unchanged = current.faces.empty() && current.edges.empty() &&
                               current.vertices.empty() && current.points.empty() &&
                               current.segments.empty() && current.texts.empty() &&
                               current.dimensions.empty() && current.instances.empty() &&
                               current.guides.size() == 1 && current.guides.front() == index;
        if (unchanged) return false;
        current.clear();
        current.guides = {index};
        return true;
    }
    const auto found = std::find(current.guides.begin(), current.guides.end(), index);
    if (found != current.guides.end())
        current.guides.erase(found);
    else
        current.guides.push_back(index);
    return true;
}

bool SelectTool::click(const InferQuery& query, bool additive)
{
    WB_PROFILE_SCOPE("SelectTool::click");
    hover(query);
    Selection& current = document_.selection();
    if (hoveredKind_ == SelectionKind::None) {
        const bool changed = !current.empty();
        clearSelection();
        return changed;
    }

    if (hoveredKind_ == SelectionKind::Instance) {
        if (!additive) {
            if (current.faces.empty() && current.edges.empty() && current.vertices.empty() &&
                current.points.empty() && current.segments.empty() && current.texts.empty() &&
                current.guides.empty() && current.dimensions.empty() &&
                current.instances.size() == 1 && current.instances.front() == hoveredInstance_)
                return false;
            current.clear();
            current.instances = {hoveredInstance_};
            return true;
        }
        const auto found = std::find(current.instances.begin(), current.instances.end(),
                                     hoveredInstance_);
        if (found != current.instances.end())
            current.instances.erase(found);
        else
            current.instances.push_back(hoveredInstance_);
        return true;
    }

    // A grouped face, edge or vertex selects its whole group: grouping is how
    // the user says "these faces are one object", and an edge is as much part
    // of that object as a face. While editing a component the click stays on
    // the piece itself, so the pieces inside it can be worked on one by one.
    std::vector<int> groupFaces;
    if (!scoped()) {
        switch (hoveredKind_) {
            case SelectionKind::Face:
                groupFaces = document_.groupFacesForFace(hoveredFace_);
                if (groupFaces.empty())
                    groupFaces = query.mesh->smoothSurfaceFaces(hoveredFace_);
                break;
            case SelectionKind::Edge:
                groupFaces = groupFacesForEdge(document_, hoveredEdge_);
                break;
            case SelectionKind::Vertex:
                groupFaces = groupFacesForVertex(document_, hoveredVertex_);
                break;
            default: break;
        }
    }

    if (!additive) {
        const std::vector<int> faces = !groupFaces.empty()
                                           ? groupFaces
                                           : hoveredKind_ == SelectionKind::Face
                                                 ? std::vector<int>{hoveredFace_}
                                                 : std::vector<int>{};
        const std::vector<int> edges = hoveredKind_ == SelectionKind::Edge
                                           ? curveEdgeRun(document_.mesh(), hoveredEdge_)
                                           : std::vector<int>{};
        const std::vector<int> vertices = hoveredKind_ == SelectionKind::Vertex
                                              ? std::vector<int>{hoveredVertex_}
                                              : std::vector<int>{};
        const std::vector<int> points = hoveredKind_ == SelectionKind::Point
                                            ? std::vector<int>{hoveredPoint_}
                                            : std::vector<int>{};
        const std::vector<int> segments = hoveredKind_ == SelectionKind::Segment
                                              ? std::vector<int>{hoveredSegment_}
                                              : std::vector<int>{};
        const std::vector<int> guides = hoveredKind_ == SelectionKind::Guide
                                            ? std::vector<int>{hoveredGuide_}
                                            : std::vector<int>{};
        // A label or dimension selected before this click makes it a change even
        // when the geometry being picked is the same as last time.
        if (current.texts.empty() && current.dimensions.empty() &&
            sameSelection(faces, edges, vertices, points, segments, guides))
            return false;
        current = Selection{faces, edges, vertices, points, segments, {}, guides, {}, {}};
        return true;
    }

    if (!groupFaces.empty()) {
        // Toggle the whole group, not just the face that was clicked.
        const bool allSelected = std::all_of(groupFaces.begin(), groupFaces.end(), [this](int face) {
            return isSelected(face);
        });
        for (int face : groupFaces) {
            const auto found = std::find(current.faces.begin(), current.faces.end(), face);
            if (allSelected && found != current.faces.end())
                current.faces.erase(found);
            else if (!allSelected && found == current.faces.end())
                current.faces.push_back(face);
        }
        return true;
    }

    // An edge of a curve toggles the whole curve on or off, matching what a
    // plain click selects.
    if (hoveredKind_ == SelectionKind::Edge) {
        const std::vector<int> run = curveEdgeRun(document_.mesh(), hoveredEdge_);
        const bool allSelected = std::all_of(run.begin(), run.end(), [&current](int edge) {
            return std::find(current.edges.begin(), current.edges.end(), edge) !=
                   current.edges.end();
        });
        for (int edge : run) {
            const auto found = std::find(current.edges.begin(), current.edges.end(), edge);
            if (allSelected && found != current.edges.end())
                current.edges.erase(found);
            else if (!allSelected && found == current.edges.end())
                current.edges.push_back(edge);
        }
        return true;
    }

    std::vector<int>* values = nullptr;
    int index = -1;
    switch (hoveredKind_) {
        case SelectionKind::Face: values = &current.faces; index = hoveredFace_; break;
        case SelectionKind::Edge: values = &current.edges; index = hoveredEdge_; break;
        case SelectionKind::Vertex: values = &current.vertices; index = hoveredVertex_; break;
        case SelectionKind::Point: values = &current.points; index = hoveredPoint_; break;
        case SelectionKind::Segment: values = &current.segments; index = hoveredSegment_; break;
        case SelectionKind::Guide: values = &current.guides; index = hoveredGuide_; break;
        case SelectionKind::Instance: return false;
        case SelectionKind::None: return false;
    }
    const auto found = std::find(values->begin(), values->end(), index);
    if (found != values->end())
        values->erase(found);
    else
        values->push_back(index);
    return true;
}

bool SelectTool::boxSelect(const InferQuery& query, const glm::dvec2& other, bool additive)
{
    WB_PROFILE_SCOPE("SelectTool::boxSelect");
    if (!query.camera || !query.mesh) return false;

    const glm::dvec2 low(std::min(query.screen.x, other.x), std::min(query.screen.y, other.y));
    const glm::dvec2 high(std::max(query.screen.x, other.x), std::max(query.screen.y, other.y));

    // Resolve each face to the group or component it belongs to once, through a
    // face-id map: asking the document per hit face used to rescan every group
    // and the whole mesh for each box-selected face.
    const int faceCount = query.mesh->faceCount();
    std::unordered_map<int, int> faceById;
    faceById.reserve(static_cast<std::size_t>(faceCount) * 2 + 1);
    for (int face = 0; face < faceCount; ++face)
        faceById.emplace(query.mesh->faceId(face), face);
    std::vector<std::vector<int>> collections;
    std::vector<int> collectionOfFace(static_cast<std::size_t>(faceCount), -1);
    const auto collect = [&](const std::vector<Group>& members) {
        for (const Group& group : members) {
            std::vector<int> indices;
            indices.reserve(group.faceIds.size());
            for (int id : group.faceIds) {
                const auto found = faceById.find(id);
                if (found != faceById.end()) indices.push_back(found->second);
            }
            if (indices.empty()) continue;
            const int slot = static_cast<int>(collections.size());
            collections.push_back(std::move(indices));
            for (int face : collections.back()) {
                if (collectionOfFace[face] < 0) collectionOfFace[face] = slot;
            }
        }
    };
    if (!scoped()) {
        collect(document_.groups());
        collect(document_.components());
    }

    std::vector<int> hits;
    std::vector<char> faceHit(static_cast<std::size_t>(faceCount), 0);
    const auto addHit = [&](int face) {
        if (face < 0 || face >= faceCount || faceHit[face]) return;
        faceHit[face] = 1;
        hits.push_back(face);
        if (scoped()) return;
        // A box that catches one face of a group takes the whole group.
        const int slot = collectionOfFace[face];
        if (slot < 0) return;
        for (int member : collections[slot]) {
            if (faceHit[member]) continue;
            faceHit[member] = 1;
            hits.push_back(member);
        }
    };

    const int vertexCount = query.mesh->vertexCount();
    const int halfEdgeCount = query.mesh->halfEdgeCount();
    std::vector<glm::dvec2> projected(static_cast<std::size_t>(vertexCount));
    std::vector<char> projectedOk(static_cast<std::size_t>(vertexCount), 0);
    for (int vertex = 0; vertex < vertexCount; ++vertex)
        projectedOk[vertex] = query.camera->project(
            query.mesh->vertices()[vertex].position, projected[vertex]);

    std::vector<glm::dvec2> loop;
    for (int face = 0; face < faceCount; ++face) {
        if (!inScope(face)) continue;

        // Any part of the face inside the box takes it, not just its centre.
        loop.clear();
        bool whole = true;
        const int start = query.mesh->faces()[face].halfEdge;
        int halfEdge = start;
        while (start >= 0 && halfEdge >= 0 &&
               loop.size() <= static_cast<std::size_t>(halfEdgeCount)) {
            const int vertex = query.mesh->halfEdges()[halfEdge].origin;
            if (vertex < 0 || vertex >= vertexCount || !projectedOk[vertex]) {
                whole = false;
                break;
            }
            loop.push_back(projected[vertex]);
            halfEdge = query.mesh->halfEdges()[halfEdge].next;
            if (halfEdge == start) break;
        }
        if (start < 0 || halfEdge != start) whole = false;

        bool hit = false;
        if (whole && loop.size() >= 3) {
            hit = polygonMeetsBox(loop, low, high);
        } else {
            // A face with a corner behind the camera cannot be projected whole;
            // fall back to its centre rather than guess at the rest.
            glm::dvec2 centre;
            if (query.camera->project(query.mesh->faceCenter(face), centre))
                hit = centre.x >= low.x && centre.x <= high.x && centre.y >= low.y &&
                      centre.y <= high.y;
        }
        if (hit) addHit(face);
    }

    // Edges inside or crossing the box are selected alongside faces so
    // deleting a box-selected object removes its border as well.
    std::vector<int> edgeHits;
    std::vector<char> edgeHit(static_cast<std::size_t>(halfEdgeCount), 0);
    const auto addEdgeHit = [&](int halfEdge) {
        if (halfEdge < 0 || halfEdge >= halfEdgeCount || edgeHit[halfEdge]) return;
        edgeHit[halfEdge] = 1;
        edgeHits.push_back(halfEdge);
    };
    for (int h = 0; h < query.mesh->halfEdgeCount(); ++h) {
        const HalfEdge& edge = query.mesh->halfEdges()[h];
        if (edge.twin >= 0 && edge.twin < h) continue;
        if (!edgeInScope(h)) continue;
        if (edge.origin < 0 || edge.next < 0) continue;
        const int destination = query.mesh->halfEdges()[edge.next].origin;
        if (destination < 0) continue;

        const bool whole = projectedOk[edge.origin] && projectedOk[destination];
        if (whole) {
            if (!segmentMeetsBox(projected[edge.origin], projected[destination], low, high))
                continue;
        } else {
            const Vec3& first = query.mesh->vertices()[edge.origin].position;
            const Vec3& second = query.mesh->vertices()[destination].position;
            glm::dvec2 centre;
            if (!query.camera->project(0.5 * (first + second), centre)) continue;
            if (centre.x < low.x || centre.x > high.x) continue;
            if (centre.y < low.y || centre.y > high.y) continue;
        }
        addEdgeHit(h);
    }
    if (!scoped()) {
        for (int h = 0; h < halfEdgeCount; ++h) {
            const HalfEdge& edge = query.mesh->halfEdges()[h];
            const int face = edge.face;
            if (face < 0 || face >= faceCount || !faceHit[face] || collectionOfFace[face] < 0)
                continue;
            const int canonical = (edge.twin >= 0 && edge.twin < h) ? edge.twin : h;
            addEdgeHit(canonical);
        }
    }

    // Touching any part of a curve catches the whole curve, the same way a
    // click takes the whole unbroken circle rather than one of its segments.
    {
        const std::vector<int> parts = curveEdgeRunParts(*query.mesh, edgeHits);
        for (int part : parts) {
            if (part < 0 || part >= halfEdgeCount || edgeHit[part]) continue;
            if (!edgeInScope(part)) continue;
            edgeHit[part] = 1;
            edgeHits.push_back(part);
        }
    }

    // Vertices are points too: the box catches the ones whose projected
    // corner lies inside it, within the component being edited when scoped.
    std::vector<int> vertexHits;
    for (int vertex = 0; vertex < vertexCount; ++vertex) {
        if (!projectedOk[vertex] || !vertexInScope(vertex)) continue;
        const glm::dvec2 point = projected[vertex];
        if (point.x < low.x || point.x > high.x) continue;
        if (point.y < low.y || point.y > high.y) continue;
        vertexHits.push_back(vertex);
    }

    // Points sit on their own, so a box catches one whose dot is inside it.
    std::vector<int> pointHits;
    if (!scoped()) {
        for (std::size_t i = 0; i < document_.points().size(); ++i) {
            glm::dvec2 projectedPoint;
            if (!query.camera->project(document_.points()[i].position, projectedPoint)) continue;
            if (projectedPoint.x < low.x || projectedPoint.x > high.x) continue;
            if (projectedPoint.y < low.y || projectedPoint.y > high.y) continue;
            pointHits.push_back(static_cast<int>(i));
        }
    }

    // A drawn line is caught by any part of it inside the box, for the same
    // reason a face is: dragging across one end has to take the line.
    std::vector<int> segmentHits;
    if (!scoped() && query.segments) {
        for (std::size_t i = 0; i < query.segments->size(); ++i) {
            const Segment& segment = (*query.segments)[i];
            glm::dvec2 a{0.0};
            glm::dvec2 b{0.0};
            const bool whole = query.camera->project(segment.a, a) &&
                               query.camera->project(segment.b, b);
            if (whole) {
                if (!segmentMeetsBox(a, b, low, high)) continue;
            } else {
                glm::dvec2 centre;
                if (!query.camera->project(0.5 * (segment.a + segment.b), centre)) continue;
                if (centre.x < low.x || centre.x > high.x) continue;
                if (centre.y < low.y || centre.y > high.y) continue;
            }
            segmentHits.push_back(static_cast<int>(i));
        }
    }

    // Reference guides and measured dimensions are drawn lines too, so a box
    // that touches the line or its measurement text takes it along with the
    // geometry.
    std::vector<int> guideHits;
    if (!scoped() && query.guides) {
        for (std::size_t i = 0; i < query.guides->size(); ++i) {
            const Segment& guide = (*query.guides)[i];
            glm::dvec2 a{0.0};
            glm::dvec2 b{0.0};
            const bool whole =
                query.camera->project(guide.a, a) && query.camera->project(guide.b, b);
            if (whole) {
                if (!segmentMeetsBox(a, b, low, high)) continue;
            } else {
                glm::dvec2 centre;
                if (!query.camera->project(0.5 * (guide.a + guide.b), centre)) continue;
                if (centre.x < low.x || centre.x > high.x || centre.y < low.y ||
                    centre.y > high.y)
                    continue;
            }
            guideHits.push_back(static_cast<int>(i));
        }
    }
    std::vector<int> dimensionHits;
    if (!scoped()) {
        for (std::size_t i = 0; i < document_.dimensions().size(); ++i) {
            const Dimension& dimension = document_.dimensions()[i];
            const Vec3 liftedA = dimension.a + dimension.offset;
            const Vec3 liftedB = dimension.b + dimension.offset;
            glm::dvec2 a{0.0};
            glm::dvec2 b{0.0};
            const bool whole =
                query.camera->project(liftedA, a) && query.camera->project(liftedB, b);
            bool hit = false;
            if (whole) {
                hit = segmentMeetsBox(a, b, low, high);
                const glm::dvec2 mid = (a + b) * 0.5;
                hit = hit || (mid.x >= low.x && mid.x <= high.x && mid.y >= low.y &&
                              mid.y <= high.y);
            } else {
                glm::dvec2 centre;
                if (query.camera->project(0.5 * (liftedA + liftedB), centre))
                    hit = centre.x >= low.x && centre.x <= high.x && centre.y >= low.y &&
                          centre.y <= high.y;
            }
            if (hit) dimensionHits.push_back(static_cast<int>(i));
        }
    }

    // A linked placement is caught when any of its projected corners lies in
    // the box; its whole placement becomes the selection target. Nested
    // component trees render under their owning placement, so the same
    // occurrence walk that renders and picks them drives the box test.
    std::vector<int> instanceHits;
    if (!scoped() && !document_.componentInstances().empty()) {
        forEachRenderedComponentOccurrence(
            document_,
            [&](const Component& component, int instanceId, const InstanceTransform& world) {
                if (std::find(instanceHits.begin(), instanceHits.end(), instanceId) !=
                    instanceHits.end())
                    return;
                bool caught = false;
                for (int faceId : component.faceIds) {
                    const int face = query.mesh->faceIndexById(faceId);
                    if (face < 0) continue;
                    for (int vertex : query.mesh->faceLoop(face)) {
                        glm::dvec2 projectedPoint;
                        const Vec3 point = world.applyPoint(
                            query.mesh->vertices()[vertex].position);
                        if (!query.camera->project(point, projectedPoint)) continue;
                        if (projectedPoint.x < low.x || projectedPoint.x > high.x ||
                            projectedPoint.y < low.y || projectedPoint.y > high.y)
                            continue;
                        caught = true;
                        break;
                    }
                    if (caught) break;
                }
                if (caught) instanceHits.push_back(instanceId);
            });
    }

    Selection& current = document_.selection();
    if (additive) {
        std::vector<int> merged = current.faces;
        std::vector<char> inFaces(static_cast<std::size_t>(faceCount), 0);
        for (int face : merged)
            if (face >= 0 && face < faceCount) inFaces[face] = 1;
        for (int face : hits) {
            if (face < 0 || face >= faceCount || inFaces[face]) continue;
            inFaces[face] = 1;
            merged.push_back(face);
        }
        std::vector<int> mergedEdges = current.edges;
        std::vector<char> inEdges(static_cast<std::size_t>(halfEdgeCount), 0);
        for (int edge : mergedEdges)
            if (edge >= 0 && edge < halfEdgeCount) inEdges[edge] = 1;
        for (int edge : edgeHits) {
            if (edge < 0 || edge >= halfEdgeCount || inEdges[edge]) continue;
            inEdges[edge] = 1;
            mergedEdges.push_back(edge);
        }
        const int pointCount = static_cast<int>(document_.points().size());
        std::vector<int> mergedPoints = current.points;
        std::vector<char> inPoints(static_cast<std::size_t>(pointCount), 0);
        for (int point : mergedPoints)
            if (point >= 0 && point < pointCount) inPoints[point] = 1;
        for (int point : pointHits) {
            if (point < 0 || point >= pointCount || inPoints[point]) continue;
            inPoints[point] = 1;
            mergedPoints.push_back(point);
        }
        const int segmentCount = query.segments ? static_cast<int>(query.segments->size()) : 0;
        std::vector<int> mergedSegments = current.segments;
        std::vector<char> inSegments(static_cast<std::size_t>(segmentCount), 0);
        for (int segment : mergedSegments)
            if (segment >= 0 && segment < segmentCount) inSegments[segment] = 1;
        for (int segment : segmentHits) {
            if (segment < 0 || segment >= segmentCount || inSegments[segment]) continue;
            inSegments[segment] = 1;
            mergedSegments.push_back(segment);
        }
        std::vector<int> mergedVertices = current.vertices;
        std::vector<char> inVertices(static_cast<std::size_t>(vertexCount), 0);
        for (int vertex : mergedVertices)
            if (vertex >= 0 && vertex < vertexCount) inVertices[vertex] = 1;
        for (int vertex : vertexHits) {
            if (vertex < 0 || vertex >= vertexCount || inVertices[vertex]) continue;
            inVertices[vertex] = 1;
            mergedVertices.push_back(vertex);
        }
        std::vector<int> mergedInstances = current.instances;
        for (int instance : instanceHits) {
            if (std::find(mergedInstances.begin(), mergedInstances.end(), instance) ==
                mergedInstances.end())
                mergedInstances.push_back(instance);
        }
        std::vector<int> mergedGuides = current.guides;
        for (int guide : guideHits) {
            if (std::find(mergedGuides.begin(), mergedGuides.end(), guide) ==
                mergedGuides.end())
                mergedGuides.push_back(guide);
        }
        std::vector<int> mergedDimensions = current.dimensions;
        for (int dimension : dimensionHits) {
            if (std::find(mergedDimensions.begin(), mergedDimensions.end(), dimension) ==
                mergedDimensions.end())
                mergedDimensions.push_back(dimension);
        }
        if (mergedGuides == current.guides && mergedDimensions == current.dimensions &&
            sameSelection(merged, mergedEdges, mergedVertices, mergedPoints, mergedSegments,
                          current.guides, mergedInstances))
            return false;
        current.faces = merged;
        current.edges = mergedEdges;
        current.vertices = mergedVertices;
        current.points = mergedPoints;
        current.segments = mergedSegments;
        current.guides = mergedGuides;
        current.dimensions = mergedDimensions;
        current.instances = mergedInstances;
        return true;
    }

    if (guideHits.empty() && dimensionHits.empty() &&
        sameSelection(hits, edgeHits, vertexHits, pointHits, segmentHits, {}, instanceHits))
        return false;
    current = Selection{hits, edgeHits, vertexHits, pointHits, segmentHits, {}, guideHits,
                        dimensionHits, instanceHits};
    return true;
}

Prompt SelectTool::prompt() const
{
    const Selection& current = document_.selection();
    const std::size_t count = current.faces.size() + current.edges.size() +
                              current.vertices.size() + current.points.size() +
                              current.segments.size() + current.guides.size() +
                              current.dimensions.size() + current.instances.size();
    if (count == 0)
        return {"Select: click a face, edge, vertex, point, drawn line, guide or dimension, or "
                "drag a box"};

    // The next step after picking is usually moving what is held, so the line
    // names the way there; copying applies to everything Move can duplicate.
    if (!current.faces.empty() || !current.instances.empty() || !current.edges.empty() ||
        !current.vertices.empty() || !current.points.empty() || !current.segments.empty())
        return {"Select: %n entity selected - Shift-click to add or remove, M to move (Alt to "
                "copy)",
                nullptr, {}, {}, static_cast<int>(count)};
    return {"Select: %n entity selected - Shift-click to add or remove, M to move", nullptr, {},
            {}, static_cast<int>(count)};
}

// ---------------------------------------------------------------------------
// Move
// ---------------------------------------------------------------------------

void MoveTool::activate()
{
    // Leaving the tool, pressing Escape or switching mid-drag abandons the
    // gesture, and an abandoned drag puts the geometry back where it started.
    document_.cancelMove();
    hasBase_ = false;
    allowBelowGround_ = false;
    copyModifier_ = false;
    suspendBoardSnap_ = false;
    snap_ = SnapHit{};
    hoveredFace_ = -1;
    hoveredEdge_ = -1;
    hoveredVertex_ = -1;
    hoveredPoint_ = -1;
    hoveredInstance_ = -1;
    hoveredKind_ = SelectionKind::None;
    preview_.clear();
    boundary_.clear();
    faces_.clear();
    edges_.clear();
    vertexIndices_.clear();
    pointIndices_.clear();
    segmentIndices_.clear();
    instanceIds_.clear();
    movingVertexIndices_.clear();
    preDragValid_ = false;
    selectionLowestZ_ = 0.0;
    movingBoard_ = BoardShape{};
    movingBoardGroup_ = -1;
    boardSnap_ = BoardSnapCandidate{};
    boardSnapPreview_.clear();
    clearArrayState();
}

void MoveTool::clearArrayState()
{
    arrayAvailable_ = false;
    arrayPreviewCount_ = 0;
    arrayFaces_.clear();
    arrayInstances_.clear();
    arraySegments_.clear();
    arrayPoints_.clear();
    arrayDelta_ = Vec3(0.0);
}

void MoveTool::setSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                            const std::vector<int>& vertices, const std::vector<int>& points,
                            const std::vector<int>& segments, const std::vector<int>& instances)
{
    clearArrayState();
    faces_ = faces;
    edges_ = edges;
    vertexIndices_ = vertices;
    pointIndices_ = points;
    segmentIndices_ = segments;
    instanceIds_ = instances;
    movingVertexIndices_.clear();
    boundary_.clear();

    const Mesh& mesh = document_.mesh();
    const auto addVertex = [this](int vertex) {
        if (std::find(movingVertexIndices_.begin(), movingVertexIndices_.end(), vertex) ==
            movingVertexIndices_.end())
            movingVertexIndices_.push_back(vertex);
    };

    for (int face : faces_) {
        if (face < 0 || face >= mesh.faceCount()) continue;
        const std::vector<int> loop = mesh.faceLoop(face);
        for (std::size_t i = 0; i < loop.size(); ++i) {
            addVertex(loop[i]);
            boundary_.push_back(mesh.vertices()[loop[i]].position);
            boundary_.push_back(mesh.vertices()[loop[(i + 1) % loop.size()]].position);
        }
    }

    for (int edgeIndex : edges_) {
        if (edgeIndex < 0 || edgeIndex >= mesh.halfEdgeCount()) continue;
        const HalfEdge& edge = mesh.halfEdges()[edgeIndex];
        if (edge.origin < 0 || edge.next < 0) continue;
        const int destination = mesh.halfEdges()[edge.next].origin;
        if (destination < 0) continue;
        addVertex(edge.origin);
        addVertex(destination);
        boundary_.push_back(mesh.vertices()[edge.origin].position);
        boundary_.push_back(mesh.vertices()[destination].position);
    }

    for (int vertex : vertexIndices_) {
        if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
        addVertex(vertex);
    }

    // The selection's lowest point, so a drag without Ctrl can stop on the
    // ground rather than sinking the object through it.
    bool haveLowest = false;
    selectionLowestZ_ = 0.0;
    for (int vertex : movingVertexIndices_) {
        if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
        const double z = mesh.vertices()[vertex].position.z;
        if (!haveLowest || z < selectionLowestZ_) selectionLowestZ_ = z;
        haveLowest = true;
    }
    for (int index : pointIndices_) {
        if (index < 0 || index >= static_cast<int>(document_.points().size())) continue;
        const double z = document_.points()[index].position.z;
        if (!haveLowest || z < selectionLowestZ_) selectionLowestZ_ = z;
        haveLowest = true;
    }
    for (int index : segmentIndices_) {
        if (index < 0 || index >= static_cast<int>(document_.looseEdges().size())) continue;
        const Segment& line = document_.looseEdges()[index];
        boundary_.push_back(line.a);
        boundary_.push_back(line.b);
        const double low = std::min(line.a.z, line.b.z);
        if (!haveLowest || low < selectionLowestZ_) selectionLowestZ_ = low;
        haveLowest = true;
    }
    if (!instanceIds_.empty()) {
        std::vector<Vec3> corners;
        appendInstanceBoundary(document_, instanceIds_, &boundary_, &corners);
        for (const Vec3& corner : corners) {
            if (!haveLowest || corner.z < selectionLowestZ_) selectionLowestZ_ = corner.z;
            haveLowest = true;
        }
    }

    mirrorSelection(document_, faces_, edges_, vertexIndices_, pointIndices_, segmentIndices_,
                    instanceIds_);
    updateMovingBoard();
    preview_.clear();
}

void MoveTool::updateMovingBoard()
{
    movingBoard_ = BoardShape{};
    boardSnapPrep_ = BoardSnapPrep{};
    movingBoardGroup_ = -1;
    if (faces_.empty()) return;
    // An area selection catches a board's faces along with its border edges and
    // vertices. Those extra picks belong to the same board, so they must not
    // stop board snapping; unrelated lines, points or placements still do.
    if (!pointIndices_.empty() || !segmentIndices_.empty() || !instanceIds_.empty()) return;
    movingBoard_ = boardShapeForSelection(document_, faces_);
    if (!movingBoard_.valid) return;
    const Mesh& mesh = document_.mesh();
    std::vector<char> selectedFace(static_cast<std::size_t>(mesh.faceCount()), 0);
    for (int face : faces_) {
        if (face >= 0 && face < mesh.faceCount()) selectedFace[static_cast<std::size_t>(face)] = 1;
    }
    std::vector<char> selectedVertex(static_cast<std::size_t>(mesh.vertexCount()), 0);
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (!selectedFace[static_cast<std::size_t>(face)]) continue;
        for (int vertex : mesh.faceLoop(face)) {
            if (vertex >= 0 && vertex < mesh.vertexCount())
                selectedVertex[static_cast<std::size_t>(vertex)] = 1;
        }
    }
    for (int edgeIndex : edges_) {
        if (edgeIndex < 0 || edgeIndex >= mesh.halfEdgeCount()) return;
        const HalfEdge& edge = mesh.halfEdges()[static_cast<std::size_t>(edgeIndex)];
        const bool onFace = edge.face >= 0 && edge.face < mesh.faceCount() &&
                            selectedFace[static_cast<std::size_t>(edge.face)];
        const int twin = edge.twin;
        const bool onTwin = twin >= 0 && twin < mesh.halfEdgeCount() &&
                            mesh.halfEdges()[static_cast<std::size_t>(twin)].face >= 0 &&
                            mesh.halfEdges()[static_cast<std::size_t>(twin)].face < mesh.faceCount() &&
                            selectedFace[static_cast<std::size_t>(
                                mesh.halfEdges()[static_cast<std::size_t>(twin)].face)];
        if (!onFace && !onTwin) {
            movingBoard_ = BoardShape{};
            return;
        }
    }
    for (int vertex : vertexIndices_) {
        if (vertex < 0 || vertex >= mesh.vertexCount() ||
            !selectedVertex[static_cast<std::size_t>(vertex)]) {
            movingBoard_ = BoardShape{};
            return;
        }
    }
    movingBoardGroup_ = movingBoard_.groupId;
    boardSnapPrep_ = prepareBoardSnap(document_, movingBoard_);
}

bool MoveTool::hitIsMovingGeometry(const SnapHit& snap) const
{
    if (!snap.valid) return false;

    const auto moves = [this](int vertex) {
        return std::find(movingVertexIndices_.begin(), movingVertexIndices_.end(), vertex) !=
               movingVertexIndices_.end();
    };

    if (snap.kind == SnapKind::Point)
        return snap.marker >= 0 &&
               std::find(pointIndices_.begin(), pointIndices_.end(), snap.marker) !=
                   pointIndices_.end();

    if (snap.kind == SnapKind::Endpoint) return snap.vertex >= 0 && moves(snap.vertex);

    const Mesh& mesh = document_.mesh();
    if (snap.kind == SnapKind::Midpoint || snap.kind == SnapKind::OnEdge) {
        if (snap.edge < 0 || snap.edge >= mesh.halfEdgeCount()) return false;
        const HalfEdge& edge = mesh.halfEdges()[snap.edge];
        if (edge.next < 0) return false;
        const int destination = mesh.halfEdges()[edge.next].origin;
        return moves(edge.origin) && moves(destination);
    }

    // A face is moving only when all of it travels with the drag. A neighbour
    // that merely stretches keeps some of its corners and stays a fair target.
    if (snap.face >= 0 && snap.face < mesh.faceCount()) {
        for (const std::vector<int>& loop : mesh.faceLoops(snap.face))
            for (int vertex : loop)
                if (!moves(vertex)) return false;
        return true;
    }
    return false;
}

void MoveTool::hover(const InferQuery& query)
{
    if (!query.camera || !query.mesh) return;

    InferQuery local = query;
    local.anchor = hasBase_ ? &base_ : nullptr;
    // A move is not a drawing operation. With the anchor set, inference offers
    // the red, green and blue axis lines running through the base point, ranked
    // above a face hit, so any drag that passed within the snap tolerance of
    // one of those lines jumped onto it and the selection could not be set down
    // between the axes. Axis inference is what makes lines straight; a move is
    // free, and the arrow-key lock (lockedAxis) is the deliberate way to
    // constrain it. Edge, vertex, midpoint and face snaps still apply.
    local.allowAxis = false;
    // Inference reads the model as it stood when the drag began. The object is
    // travelling with the cursor, and reading it where it now is would both hide
    // the geometry it is being put onto and take away the plane it slides along.
    if (hasBase_ && !copying() && preDragValid_) local.mesh = &preDrag_;
    SnapHit hit = infer(local);

    // The drag must not stick to the geometry it is moving. Inference offers the
    // selection's own corners, midpoints and edges — and with the object
    // travelling under the cursor they sit exactly on the pointer — so those
    // targets would hold the object at itself. Treat them as no geometry at
    // all, so the drag behaves like a move over empty space.
    if (hasBase_ && hitIsMovingGeometry(hit)) {
        hit = SnapHit{};
        hit.kind = SnapKind::None;
    }

    // A move is free in all three axes: with no geometry to land on, the
    // selection travels in the plane through the base that faces the camera, so
    // it stays under the cursor and moves sideways, up and down in one gesture.
    // The camera's right vector is level, so a sideways drag keeps the height;
    // dragging up or down changes it. Real geometry still wins, because landing
    // exactly on a face or edge is the whole point of a move.
    if (hasBase_ && query.lockedAxis < 0 && (!hit.valid || hit.kind == SnapKind::None)) {
        const Ray ray = query.camera->rayThrough(query.screen);
        const Vec3 towardsEye = glm::normalize(query.camera->target() - query.camera->eye());
        const double denominator = glm::dot(ray.dir, towardsEye);
        if (std::abs(denominator) > 1e-12) {
            const double t = glm::dot(base_ - ray.origin, towardsEye) / denominator;
            if (t > 0.0) {
                hit = SnapHit{};
                hit.valid = true;
                hit.kind = SnapKind::None;
                hit.point = ray.origin + ray.dir * t;
            }
        }
    }
    // A locked axis already has its point. With nothing to aim at, keep the
    // last target rather than freezing the drag on a stale one.
    if (!hit.valid) return;

    // The floor. The drag follows the cursor down as far as the ground unless
    // Ctrl is held: then the selection may be taken under the grid. An object
    // already below the ground keeps the depth it has instead of being pushed
    // back up. Stopping the drag takes the height the pointer is at on the
    // horizontal line through the ground, rather than dropping Z on the point:
    // moving one coordinate alone would slide the target off the cursor.
    if (hasBase_ && !allowBelowGround_) {
        const double floorZ = std::min(selectionLowestZ_, 0.0);
        if (selectionLowestZ_ + (hit.point.z - base_.z) < floorZ) {
            const double targetZ = base_.z + (floorZ - selectionLowestZ_);
            const Ray ray = query.camera->rayThrough(query.screen);
            if (query.lockedAxis < 0 && std::abs(ray.dir.z) > 1e-9) {
                const double t = (targetZ - ray.origin.z) / ray.dir.z;
                hit.point = t > 0.0 ? ray.origin + ray.dir * t : Vec3(hit.point.x, hit.point.y, targetZ);
            } else {
                hit.point.z = targetZ;
            }
        }
    }

    boardSnap_ = BoardSnapCandidate{};
    boardSnapPreview_.clear();
    if (hasBase_ && boardSnapping_ && !suspendBoardSnap_ && movingBoard_.valid &&
        query.lockedAxis < 0) {
        const Vec3 rawTarget = hit.point;
        const Vec3 rawDelta = rawTarget - base_;
        BoardSnapCandidate candidate = findBoardSnap(document_, movingBoard_, boardSnapPrep_,
                                                     rawTarget, rawDelta, *query.camera,
                                                     query.screen);
        if (candidate.valid) {
            const double floorZ = std::min(selectionLowestZ_, 0.0);
            if (allowBelowGround_ || selectionLowestZ_ + candidate.translation.z >= floorZ - 1e-9) {
                boardSnap_ = std::move(candidate);
                boardSnapPreview_ = boardSnap_.preview;
                hit.point = base_ + boardSnap_.translation;
                hit.kind = SnapKind::None;
                hit.valid = true;
                hit.hasReference = false;
            }
        }
    }

    snap_ = hit;
    target_ = hit.point;

    if (!hasBase_) {
        // Same rule as selection: what a face hides cannot be picked.
        const auto hidden = [&query](const Vec3& point) {
            return !query.seeThrough && hiddenBehindFaces(*query.mesh, *query.camera, point);
        };

        // A point marker is picked before the face or edge behind it, the same
        // way the selection tool takes it.
        hoveredPoint_ = pickPointMarker(document_, query, query.tolerancePixels);
        hoveredFace_ = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
        hoveredVertex_ = pickVertex(*query.mesh, *query.camera, query.screen,
                                    query.tolerancePixels, query.cache);
        if (hoveredVertex_ >= 0 &&
            hidden(query.mesh->vertices()[hoveredVertex_].position))
            hoveredVertex_ = -1;
        hoveredEdge_ = hoveredVertex_ < 0
                           ? pickEdge(*query.mesh, *query.camera, query.screen,
                                      query.tolerancePixels, query.cache)
                           : -1;
        if (hoveredEdge_ >= 0 &&
            hidden(closestPointOnHalfEdge(*query.mesh, *query.camera, hoveredEdge_,
                                          query.screen)))
            hoveredEdge_ = -1;
        hoveredSegment_ = hoveredEdge_ < 0 && query.segments
                              ? pickSegment(*query.segments, *query.camera, query.screen,
                                            query.tolerancePixels)
                              : -1;
        if (hoveredSegment_ >= 0 &&
            hidden(closestPointOnSegment((*query.segments)[hoveredSegment_], *query.camera,
                                         query.screen)))
            hoveredSegment_ = -1;
        hoveredInstance_ = -1;
        hoveredKind_ = hoveredPoint_ >= 0      ? SelectionKind::Point
                       : hoveredVertex_ >= 0   ? SelectionKind::Vertex
                       : hoveredEdge_ >= 0     ? SelectionKind::Edge
                       : hoveredSegment_ >= 0  ? SelectionKind::Segment
                       : hoveredFace_ >= 0     ? SelectionKind::Face
                                               : SelectionKind::None;
        if (document_.activeComponent() < 0) {
            const InstancePick instance =
                pickComponentInstance(document_, *query.mesh, *query.camera, query.screen,
                                      hoveredFace_);
            if (instance.instanceId >= 0) {
                hoveredFace_ = -1;
                hoveredEdge_ = -1;
                hoveredVertex_ = -1;
                hoveredPoint_ = -1;
                hoveredSegment_ = -1;
                hoveredInstance_ = instance.instanceId;
                hoveredKind_ = SelectionKind::Instance;
                target_ = instance.point;
                snap_ = SnapHit{};
                snap_.valid = true;
                snap_.point = instance.point;
            }
        }
    }

    updatePreview();
}

void MoveTool::setCopyModifier(bool on)
{
    if (copyModifier_ == on) return;
    copyModifier_ = on;
    if (!hasBase_) return;

    if (copying()) {
        // The source stays where it is and a ghost shows where the copy lands.
        document_.cancelMove();
        preDragValid_ = false;
    } else {
        beginDrag();
    }
    updatePreview();
}

void MoveTool::beginDrag()
{
    // Inference reads the model as it stood when the drag began, so it is
    // captured before the first step.
    updateMovingBoard();
    preDrag_ = document_.mesh();
    preDragValid_ = true;
    document_.beginMove(movingVertexIndices_, segmentIndices_, pointIndices_, instanceIds_);
}

void MoveTool::updatePreview()
{
    preview_.clear();
    if (!hasBase_) {
        if (!arrayAvailable_ || arrayPreviewCount_ < 2 || boundary_.empty()) return;
        for (int copy = 1; copy < arrayPreviewCount_; ++copy) {
            const Vec3 shift = arrayDelta_ * static_cast<double>(copy);
            for (std::size_t i = 0; i + 1 < boundary_.size(); i += 2) {
                preview_.push_back(boundary_[i] + shift);
                preview_.push_back(boundary_[i + 1] + shift);
            }
        }
        return;
    }

    const Vec3 delta = target_ - base_;
    if (copying()) {
        for (std::size_t i = 0; i + 1 < boundary_.size(); i += 2) {
            preview_.push_back(boundary_[i] + delta);
            preview_.push_back(boundary_[i + 1] + delta);
        }
        return;
    }

    // A move takes the geometry with it, so no outline is left behind: the
    // moving object is its own feedback and an old-position wireframe only
    // clutters small corrections. Copies still ghost at their target above.
    document_.updateMove(delta);
}

bool MoveTool::click(const InferQuery& query)
{
    WB_PROFILE_SCOPE("MoveTool::click");
    hover(query);

    if (!hasBase_) {
        const bool hasSelection = !faces_.empty() || !edges_.empty() ||
                                  !vertexIndices_.empty() || !pointIndices_.empty() ||
                                  !segmentIndices_.empty() || !instanceIds_.empty();
        // Pressing a component that is not the one being moved picks it up
        // instead of dragging the old selection: a row of components can be
        // placed without a trip through the select tool between each one.
        if (hasSelection) {
            std::vector<int> pressed;
            if (hoveredKind_ == SelectionKind::Face &&
                !faceIsInOpenComponent(document_, hoveredFace_)) {
                pressed = document_.groupFacesForFace(hoveredFace_);
                if (pressed.empty()) {
                    const std::vector<int> solid =
                        ungroupedBoardFacesAt(document_, hoveredFace_);
                    if (!solid.empty() &&
                        !selectionTouchesSolid(document_, faces_, edges_, vertexIndices_,
                                               solid))
                        pressed = solid;
                }
            } else if (hoveredKind_ == SelectionKind::Edge) {
                pressed = pickedGroupFacesForEdge(document_, hoveredEdge_);
                if (pressed.empty() && hoveredEdge_ >= 0 &&
                    hoveredEdge_ < document_.mesh().halfEdgeCount()) {
                    const std::vector<int> solid = ungroupedBoardFacesAt(
                        document_, document_.mesh().halfEdges()[hoveredEdge_].face);
                    if (!solid.empty() &&
                        !selectionTouchesSolid(document_, faces_, edges_, vertexIndices_,
                                               solid))
                        pressed = solid;
                }
            } else if (hoveredKind_ == SelectionKind::Vertex) {
                pressed = pickedGroupFacesForVertex(document_, hoveredVertex_);
                if (pressed.empty()) {
                    const std::vector<int> solid =
                        pickedMoveFacesForVertex(document_, hoveredVertex_);
                    if (!solid.empty() &&
                        !selectionTouchesSolid(document_, faces_, edges_, vertexIndices_,
                                               solid))
                        pressed = solid;
                }
            } else if (hoveredKind_ == SelectionKind::Instance &&
                     std::find(instanceIds_.begin(), instanceIds_.end(), hoveredInstance_) ==
                         instanceIds_.end())
                setSelection({}, {}, {}, {}, {}, {hoveredInstance_});

            if (!pressed.empty() &&
                !std::all_of(pressed.begin(), pressed.end(), [this](int face) {
                    return std::find(faces_.begin(), faces_.end(), face) != faces_.end();
                }))
                setSelection(pressed, {}, {});
        }

        if (faces_.empty() && edges_.empty() && vertexIndices_.empty() &&
            pointIndices_.empty() && segmentIndices_.empty() && instanceIds_.empty()) {
            if (hoveredKind_ == SelectionKind::Face)
                setSelection(pickedMoveFaces(document_, hoveredFace_), {}, {});
            else if (hoveredKind_ == SelectionKind::Edge) {
                const std::vector<int> members =
                    pickedMoveFacesForEdge(document_, hoveredEdge_);
                if (members.empty())
                    setSelection({}, curveEdgeRun(document_.mesh(), hoveredEdge_), {});
                else
                    setSelection(members, {}, {});
            } else if (hoveredKind_ == SelectionKind::Vertex) {
                const std::vector<int> members =
                    pickedMoveFacesForVertex(document_, hoveredVertex_);
                if (members.empty())
                    setSelection({}, {}, {hoveredVertex_});
                else
                    setSelection(members, {}, {});
            } else if (hoveredKind_ == SelectionKind::Point)
                setSelection({}, {}, {}, {hoveredPoint_});
            else if (hoveredKind_ == SelectionKind::Segment)
                setSelection({}, {}, {}, {}, {hoveredSegment_});
            else if (hoveredKind_ == SelectionKind::Instance)
                setSelection({}, {}, {}, {}, {}, {hoveredInstance_});
            else
                return false;
        }
        base_ = target_;
        hasBase_ = true;
        clearArrayState();
        preview_.clear();
        updateMovingBoard();
        // A move drags the real geometry from here, so the drag itself is the
        // preview; a copy leaves it alone and travels as a ghost.
        if (!copying()) beginDrag();
        return false;
    }

    const Vec3 delta = target_ - base_;
    if (glm::length(delta) <= kWeldTolerance) {
        // A click back at the base point accepts the move where it stands:
        // end the gesture and let the geometry go instead of leaving the
        // object attached to the pointer. A drag is cancelled back to its
        // start (no undo step); a copy gesture creates nothing.
        if (document_.moveInProgress()) document_.cancelMove();
        hasBase_ = false;
        preDragValid_ = false;
        boardSnap_ = BoardSnapCandidate{};
        boardSnapPreview_.clear();
        preview_.clear();
        return false;
    }
    return commit(delta);
}

bool MoveTool::applyDistance(double distance)
{
    if (!hasBase_ ||
        (movingVertexIndices_.empty() && pointIndices_.empty() && segmentIndices_.empty() &&
         instanceIds_.empty()) ||
        !(distance > 0.0))
        return false;

    Vec3 direction = target_ - base_;
    const double length = glm::length(direction);
    if (length <= kGeometryEpsilon) return false;
    direction /= length;

    return commit(direction * distance);
}

bool MoveTool::commit(const Vec3& delta)
{
    bool changed = false;
    const bool wasCopy = copying();
    std::vector<int> copiedFaces;
    std::vector<int> copiedInstances;
    std::vector<int> copiedSegments;
    std::vector<int> copiedPoints;
    clearArrayState();
    if (wasCopy) {
        document_.cancelMove();
        const wb::Mesh& mesh = document_.mesh();
        // A box selection holds a face's vertices and edges together. The faces
        // and lines bring their corners with them, so those vertices must not
        // also become point markers (the dots left on every edge).
        std::vector<char> vertexOnCopy(static_cast<std::size_t>(mesh.vertexCount()), 0);
        for (int face : faces_) {
            if (face < 0 || face >= mesh.faceCount()) continue;
            for (const std::vector<int>& loop : mesh.faceLoops(face))
                for (int vertex : loop)
                    if (vertex >= 0 && vertex < mesh.vertexCount()) vertexOnCopy[vertex] = 1;
        }
        for (int edgeIndex : edges_) {
            if (edgeIndex < 0 || edgeIndex >= mesh.halfEdgeCount()) continue;
            const wb::HalfEdge& edge = mesh.halfEdges()[edgeIndex];
            if (edge.origin >= 0 && edge.origin < mesh.vertexCount())
                vertexOnCopy[edge.origin] = 1;
            if (edge.next >= 0) {
                const int destination = mesh.halfEdges()[edge.next].origin;
                if (destination >= 0 && destination < mesh.vertexCount())
                    vertexOnCopy[destination] = 1;
            }
        }
        if (!faces_.empty()) {
            changed = document_.copyFaces(faces_, delta);
            if (changed) copiedFaces = document_.selection().faces;
        }
        if (!instanceIds_.empty()) {
            const bool copied = document_.copyComponentInstances(instanceIds_, delta);
            if (copied) {
                copiedInstances = document_.selection().instances;
                changed = true;
            }
        }
        std::vector<wb::Segment> lineSources;
        const auto onCopiedFace = [this, &mesh](int edgeIndex) {
            if (faces_.empty()) return false;
            const auto copied = [this](int face) {
                return face >= 0 &&
                       std::find(faces_.begin(), faces_.end(), face) != faces_.end();
            };
            const wb::HalfEdge& edge = mesh.halfEdges()[edgeIndex];
            if (copied(edge.face)) return true;
            return edge.twin >= 0 && copied(mesh.halfEdges()[edge.twin].face);
        };
        for (int edgeIndex : edges_) {
            if (edgeIndex < 0 || edgeIndex >= mesh.halfEdgeCount()) continue;
            // A box selection holds a face and its border edges together; the
            // copied face brings its own edges, so do not also drop loose lines
            // over them.
            if (onCopiedFace(edgeIndex)) continue;
            const wb::HalfEdge& edge = mesh.halfEdges()[edgeIndex];
            if (edge.origin < 0 || edge.next < 0) continue;
            const int destination = mesh.halfEdges()[edge.next].origin;
            if (destination < 0) continue;
            lineSources.push_back(wb::Segment{mesh.vertices()[edge.origin].position,
                                              mesh.vertices()[destination].position});
        }
        for (int index : segmentIndices_) {
            if (index < 0 || index >= static_cast<int>(document_.looseEdges().size())) continue;
            lineSources.push_back(document_.looseEdges()[index]);
        }
        if (!lineSources.empty() && document_.copySegments(lineSources, delta)) {
            copiedSegments = document_.selection().segments;
            changed = true;
        }
        std::vector<wb::Vec3> pointSources;
        for (int vertex : vertexIndices_) {
            if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
            if (vertexOnCopy[static_cast<std::size_t>(vertex)]) continue;
            pointSources.push_back(mesh.vertices()[vertex].position);
        }
        for (int index : pointIndices_) {
            if (index < 0 || index >= static_cast<int>(document_.points().size())) continue;
            pointSources.push_back(document_.points()[index].position);
        }
        if (!pointSources.empty() && document_.copyPoints(pointSources, delta)) {
            copiedPoints = document_.selection().points;
            changed = true;
        }
    } else if (document_.moveInProgress()) {
        // The geometry is already at the target; this closes the drag as the one
        // undo step that covers it.
        document_.updateMove(delta);
        changed = document_.endMove();
    } else {
        if (!movingVertexIndices_.empty() || !segmentIndices_.empty())
            changed = document_.moveVertices(movingVertexIndices_, delta, segmentIndices_);
        if (!pointIndices_.empty())
            changed = document_.movePoints(pointIndices_, delta) || changed;
    }
    hasBase_ = false;
    preDragValid_ = false;
    boardSnap_ = BoardSnapCandidate{};
    boardSnapPreview_.clear();
    preview_.clear();
    if (changed) {
        if (wasCopy) {
            setSelection(copiedFaces, {}, {}, copiedPoints, copiedSegments, copiedInstances);
            if ((!copiedFaces.empty() || !copiedInstances.empty() || !copiedSegments.empty() ||
                 !copiedPoints.empty()) &&
                glm::length(delta) > kWeldTolerance) {
                arrayFaces_ = copiedFaces;
                arrayInstances_ = copiedInstances;
                arraySegments_ = copiedSegments;
                arrayPoints_ = copiedPoints;
                arrayDelta_ = delta;
                arrayAvailable_ = true;
            }
        } else {
            setSelection(faces_, edges_, vertexIndices_, pointIndices_, segmentIndices_,
                         instanceIds_);
        }
    }
    return changed;
}

bool MoveTool::applyArray(int totalCount)
{
    if (!arrayAvailable_ || totalCount < 2 || totalCount > kMaxArrayCount) return false;
    std::vector<int> selectedFaces;
    std::vector<int> selectedInstances;
    std::vector<int> selectedSegments;
    std::vector<int> selectedPoints;
    bool changed = false;
    if (!arrayFaces_.empty() && document_.arrayFaces(arrayFaces_, arrayDelta_, totalCount)) {
        selectedFaces = document_.selection().faces;
        changed = true;
    }
    if (!arrayInstances_.empty() &&
        document_.arrayComponentInstances(arrayInstances_, arrayDelta_, totalCount)) {
        selectedInstances = document_.selection().instances;
        changed = true;
    }
    if (!arraySegments_.empty() &&
        document_.arraySegments(arraySegments_, arrayDelta_, totalCount)) {
        selectedSegments = document_.selection().segments;
        changed = true;
    }
    if (!arrayPoints_.empty() &&
        document_.arrayPoints(arrayPoints_, arrayDelta_, totalCount)) {
        selectedPoints = document_.selection().points;
        changed = true;
    }
    if (!changed) return false;
    clearArrayState();
    setSelection(selectedFaces, {}, {}, selectedPoints, selectedSegments, selectedInstances);
    return true;
}

bool MoveTool::previewArray(int totalCount)
{
    if (!arrayAvailable_ || totalCount < 2 || totalCount > kMaxArrayCount) {
        arrayPreviewCount_ = 0;
        updatePreview();
        return false;
    }
    arrayPreviewCount_ = totalCount;
    updatePreview();
    return true;
}

void MoveTool::clearArrayPreview()
{
    if (arrayPreviewCount_ == 0) return;
    arrayPreviewCount_ = 0;
    updatePreview();
}

bool MoveTool::previewDistance(double distance)
{
    if (!hasBase_ || !(distance > 0.0)) return false;

    Vec3 direction = target_ - base_;
    const double length = glm::length(direction);
    if (length <= kGeometryEpsilon) return false;

    target_ = base_ + direction / length * distance;
    updatePreview();
    return true;
}

Prompt MoveTool::prompt(Unit unit) const
{
    const std::size_t count = faces_.size() + edges_.size() + vertexIndices_.size() +
                              pointIndices_.size() + segmentIndices_.size() +
                              instanceIds_.size();
    if (count == 0 && !hasBase_)
        return {"Move: click a face, edge, vertex, point, or drawn line"};
    if (!hasBase_ && arrayAvailable_)
        return {"Array: type *N to repeat the last copy (for example *5), or click a base point "
                "to move"};
    if (!hasBase_)
        return copying() ? Prompt{"Copy: click a base point"} : Prompt{"Move: click a base point"};

    // The verb is part of the sentence: a language cannot glue "Move" onto a
    // translated amount, so each state has one entry per verb.
    const std::string amount = formatLength(distance(), unit);
    // Shift is the temporary override: the drag follows the pointer exactly,
    // even over another board, and release puts the snaps back.
    if (suspendBoardSnap_ && boardSnapping_)
        return copying()
                   ? Prompt{"Copy %1 freely - board snaps are off while Shift is held", nullptr,
                            amount}
                   : Prompt{"Move %1 freely - board snaps are off while Shift is held", nullptr,
                            amount};
    if (allowBelowGround_)
        return copying()
                   ? Prompt{"Copy %1 freely, below the ground included - click the target point, or "
                            "type a distance",
                            nullptr, amount}
                   : Prompt{"Move %1 freely, below the ground included - click the target point, or "
                            "type a distance, or hold Alt to copy",
                            nullptr, amount};
    if (snap_.point.z < base_.z - kWeldTolerance)
        return copying()
                   ? Prompt{"Copy %1 down - click to drop it, type a distance, or hold Ctrl to go "
                            "below the ground",
                            nullptr, amount}
                   : Prompt{"Move %1 down - click to drop it, type a distance, hold Alt to copy, or "
                            "hold Ctrl to go below the ground",
                            nullptr, amount};
    return copying() ? Prompt{"Copy %1 - click the target point, type a distance, or hold Ctrl to "
                              "go below the ground",
                              nullptr, amount}
                     : Prompt{"Move %1 - click the target point, type a distance, hold Alt to copy, or "
                              "hold Ctrl to go below the ground",
                              nullptr, amount};
}

// ---------------------------------------------------------------------------
// Mate
// ---------------------------------------------------------------------------

void MateTool::activate()
{
    clearPick();
    hoveredFace_ = -1;
    hoverPoint_ = Vec3(0.0);
    hoverOnFace_ = false;
    refusal_ = Refusal::None;
    snap_ = SnapHit{};
    highlight_.clear();
}

void MateTool::clearPick()
{
    movingFaces_.clear();
    movingVertices_.clear();
    boundary_.clear();
    movingShape_ = BoardShape{};
    sourceFace_ = -1;
    sourcePoint_ = Vec3(0.0);
    ready_ = false;
    delta_ = Vec3(0.0);
    preview_.clear();
}

bool MateTool::movingFace(int face) const
{
    return face >= 0 &&
           std::find(movingFaces_.begin(), movingFaces_.end(), face) != movingFaces_.end();
}

void MateTool::pickSource(int face, const Vec3& point, const std::vector<int>& board)
{
    clearPick();
    refusal_ = Refusal::None;
    const Mesh& mesh = document_.mesh();
    if (face < 0 || face >= mesh.faceCount()) return;
    Vec3 normal = mesh.faceNormal(face);
    const double length = glm::length(normal);
    if (length <= kGeometryEpsilon) return;
    sourceFace_ = face;
    sourcePoint_ = point;
    movingShape_ = boardShapeForSelection(document_, board);
    movingFaces_ = board;
    const auto addVertex = [this](int vertex) {
        if (vertex >= 0 && std::find(movingVertices_.begin(), movingVertices_.end(), vertex) ==
                              movingVertices_.end())
            movingVertices_.push_back(vertex);
    };
    for (int member : board) {
        if (member < 0 || member >= mesh.faceCount()) continue;
        for (const std::vector<int>& loop : mesh.faceLoops(member)) {
            for (std::size_t i = 0; i < loop.size(); ++i) {
                const int a = loop[i];
                const int b = loop[(i + 1) % loop.size()];
                if (a < 0 || b < 0 || a >= mesh.vertexCount() || b >= mesh.vertexCount()) continue;
                addVertex(a);
                addVertex(b);
                boundary_.push_back(mesh.vertices()[static_cast<std::size_t>(a)].position);
                boundary_.push_back(mesh.vertices()[static_cast<std::size_t>(b)].position);
            }
        }
    }
}

void MateTool::hover(const InferQuery& query)
{
    if (!query.mesh || !query.camera) return;
    const Mesh& mesh = *query.mesh;
    InferQuery local = query;
    // Ordinary geometry snaps only: an axis line through the cursor is not a
    // point on a face to lay the board against.
    local.allowAxis = false;
    local.anchor = nullptr;
    const SnapHit hit = infer(local);

    hoveredFace_ = pickFace(mesh, *query.camera, query.screen, query.cache);
    hoverPoint_ = Vec3(0.0);
    hoverOnFace_ = false;
    snap_ = SnapHit{};
    if (hoveredFace_ >= 0) {
        bool onFace = false;
        // A geometry snap that lands on the picked face gives the exact meeting
        // point: a corner, a midpoint or a point along an edge. Anywhere else
        // the point is where the cursor ray meets the face.
        if (hit.valid && pointInFacePlane(mesh, hoveredFace_, hit.point) &&
            mesh.pointWithinFace(hoveredFace_, hit.point)) {
            hoverPoint_ = hit.point;
            snap_ = hit;
            onFace = true;
        } else {
            const std::vector<int> loop = mesh.faceLoop(hoveredFace_);
            if (!loop.empty()) {
                const Vec3 origin =
                    mesh.vertices()[static_cast<std::size_t>(loop.front())].position;
                const Vec3 normal = mesh.faceNormal(hoveredFace_);
                const Ray ray = query.camera->rayThrough(query.screen);
                const double denominator = glm::dot(ray.dir, normal);
                if (std::abs(denominator) > 1e-12) {
                    const double t = glm::dot(origin - ray.origin, normal) / denominator;
                    if (t > 0.0) {
                        hoverPoint_ = ray.origin + ray.dir * t;
                        snap_ = SnapHit{};
                        snap_.valid = true;
                        snap_.kind = SnapKind::OnFace;
                        snap_.point = hoverPoint_;
                        snap_.face = hoveredFace_;
                        onFace = true;
                    }
                }
            }
        }
        hoverOnFace_ = onFace;
        if (!onFace) hoveredFace_ = -1;
    } else if (hit.valid && hit.kind != SnapKind::Axis) {
        snap_ = hit;
    }

    ready_ = false;
    delta_ = Vec3(0.0);
    preview_.clear();
    refusal_ = Refusal::None;
    if (sourceFace_ >= 0 && hoverOnFace_ && !movingFace(hoveredFace_) &&
        hoveredFace_ != sourceFace_ && movingShape_.valid) {
        Vec3 normal = mesh.faceNormal(hoveredFace_);
        const double length = glm::length(normal);
        if (length > kGeometryEpsilon) {
            normal /= length;
            // The board only slides, so it needs a face parallel to the target
            // face. The board rests on the viewer's side of the face, its
            // support plane along the normal sitting on the target plane.
            double axisAlign = 0.0;
            for (const Vec3& axis : movingShape_.axis)
                axisAlign = std::max(axisAlign, std::abs(glm::dot(axis, normal)));
            if (axisAlign >= 0.999) {
                const double plane = glm::dot(hoverPoint_, normal);
                const double lowest =
                    glm::dot(movingShape_.center, normal) - movingShape_.extentAlong(normal);
                const double alongNormal = plane - lowest;
                const Vec3 offset = hoverPoint_ - sourcePoint_;
                delta_ = offset + normal * (alongNormal - glm::dot(offset, normal));
                ready_ = true;
                preview_.reserve(boundary_.size());
                for (std::size_t i = 0; i + 1 < boundary_.size(); i += 2) {
                    preview_.push_back(boundary_[i] + delta_);
                    preview_.push_back(boundary_[i + 1] + delta_);
                }
            }
        }
    }

    highlight_.clear();
    const auto addHighlight = [this](int face) {
        if (face >= 0 && std::find(highlight_.begin(), highlight_.end(), face) == highlight_.end())
            highlight_.push_back(face);
    };
    addHighlight(sourceFace_);
    addHighlight(hoveredFace_);
}

bool MateTool::click(const InferQuery& query)
{
    if (!query.mesh || !query.camera) return false;
    const Mesh& mesh = *query.mesh;
    // The click is judged from the same hover the prompt was showing.
    hover(query);
    refusal_ = Refusal::None;

    // A click on the board that is already picked starts again from this face:
    // the first pick is only a face, not a commitment.
    if (hoverOnFace_ &&
        (sourceFace_ < 0 || movingFace(hoveredFace_) || hoveredFace_ == sourceFace_)) {
        const int face = hoveredFace_;
        std::vector<int> board = pickedMoveFaces(document_, face);
        if (board.size() == 1 && board.front() == face &&
            document_.groupIdForFace(face) < 0 && document_.componentIdForFace(face) < 0) {
            const std::vector<int> solid = closedSolidFacesAt(mesh, face);
            if (!solid.empty()) board = solid;
        }
        if (board.empty() || !boardShapeForSelection(document_, board).valid) {
            refusal_ = Refusal::NotBoard;
            ready_ = false;
            preview_.clear();
            return false;
        }
        pickSource(face, hoverPoint_, board);
        highlight_.clear();
        highlight_.push_back(face);
        return false;
    }

    if (sourceFace_ >= 0 && hoverOnFace_ && ready_ && !movingVertices_.empty()) {
        const std::vector<int> vertices = movingVertices_;
        const Vec3 delta = delta_;
        clearPick();
        hoveredFace_ = -1;
        hoverOnFace_ = false;
        snap_ = SnapHit{};
        highlight_.clear();
        return document_.moveVertices(vertices, delta);
    }

    if (sourceFace_ >= 0 && hoverOnFace_) {
        refusal_ = Refusal::NotParallel;
        return false;
    }
    refusal_ = Refusal::NotBoard;
    return false;
}

Prompt MateTool::prompt() const
{
    if (refusal_ == Refusal::NotBoard)
        return {"Mate: click a face of a board to move", nullptr, {}, {}, -1, nullptr, true};
    if (refusal_ == Refusal::NotParallel)
        return {"Mate: the board needs a face parallel to that one - turn the board first",
                nullptr, {}, {}, -1, nullptr, true};
    if (sourceFace_ < 0)
        return {"Mate: click a face on the board to move, then the point on the face it should "
                "lie on"};
    if (ready_)
        return {"Mate: click to lay the board flat on this face - Esc cancels"};
    return {"Mate: click a face parallel to one of the board's faces - Esc cancels"};
}

// ---------------------------------------------------------------------------
// Eraser
// ---------------------------------------------------------------------------

void EraserTool::activate()
{
    hoveredFace_ = -1;
    hoveredMeshEdge_ = -1;
    hoveredLooseEdge_ = -1;
    hoveredGuide_ = -1;
    hoveredText_ = -1;
    hoveredDimension_ = -1;
    hoveredPoint_ = -1;
    hoveredInstance_ = -1;
    stroking_ = false;
    hasStrokeScreen_ = false;
    clearMarks();
    hoverPreview_.clear();
    preview_.clear();
}

void EraserTool::cancel() { activate(); }

void EraserTool::clearMarks()
{
    markedFaces_.clear();
    markedMeshEdges_.clear();
    markedLooseEdges_.clear();
    markedGuides_.clear();
    markedTexts_.clear();
    markedDimensions_.clear();
    markedPoints_.clear();
    markedInstances_.clear();
    markedPreview_.clear();
}

bool EraserTool::instanceMarked(int instance) const
{
    return std::find(markedInstances_.begin(), markedInstances_.end(), instance) !=
           markedInstances_.end();
}

bool EraserTool::faceMarked(int face) const
{
    return std::find(markedFaces_.begin(), markedFaces_.end(), face) != markedFaces_.end();
}

bool EraserTool::meshEdgeMarked(int edge) const
{
    return std::find(markedMeshEdges_.begin(), markedMeshEdges_.end(), edge) !=
           markedMeshEdges_.end();
}

bool EraserTool::guideMarked(int guide) const
{
    return std::find(markedGuides_.begin(), markedGuides_.end(), guide) != markedGuides_.end();
}

std::vector<int> EraserTool::highlightFaces() const
{
    std::vector<int> faces = markedFaces_;
    if (hoveredFace_ >= 0 && !faceMarked(hoveredFace_)) faces.push_back(hoveredFace_);
    return faces;
}

void EraserTool::syncPreview()
{
    // While a stroke is marking, the target under the pointer is already part
    // of the marks, so only the marks are drawn; that avoids drawing the same
    // line twice. Outside a stroke there are no marks and the hover is shown.
    preview_ = markedPreview_.empty() ? hoverPreview_ : markedPreview_;
}

void EraserTool::findTarget(const InferQuery& query)
{
    hoveredFace_ = -1;
    hoveredMeshEdge_ = -1;
    hoveredLooseEdge_ = -1;
    hoveredGuide_ = -1;
    hoveredText_ = -1;
    hoveredPoint_ = -1;
    hoveredInstance_ = -1;
    hoverPreview_.clear();
    if (!query.camera || !query.mesh) return;

    // A point marker is drawn on top of the model like a label, so it is the
    // first thing the eraser checks. It uses the same tolerance as selection:
    // a dot the pointer can select has to be the dot the eraser removes, or a
    // click next to it takes the edge underneath instead.
    hoveredPoint_ = pickPointMarker(document_, query, query.tolerancePixels);
    if (hoveredPoint_ >= 0) return;

    const int baseFace = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
    // A linked placement is one object, so the eraser removes that copy whole
    // rather than editing the definition every copy shares. Placements are not
    // targets while a component is open for editing, the same rule picking and
    // the transform tools follow.
    if (document_.activeComponent() < 0) {
        const InstancePick instance =
            pickComponentInstance(document_, *query.mesh, *query.camera, query.screen, baseFace);
        if (instance.instanceId >= 0) {
            hoveredInstance_ = instance.instanceId;
            appendInstanceBoundary(document_, {hoveredInstance_}, &hoverPreview_);
            return;
        }
    }

    // Edges are picked before the faces they bound. Without that, the only way
    // to remove the line that split a face would be to erase the whole face, so
    // the two halves could never heal back into one.
    hoveredMeshEdge_ = pickEdge(*query.mesh, *query.camera, query.screen, 6.0, query.cache);
    // What a face hides cannot be erased either; x-ray shows it on purpose.
    if (hoveredMeshEdge_ >= 0 && !query.seeThrough &&
        hiddenBehindFaces(*query.mesh, *query.camera,
                          closestPointOnHalfEdge(*query.mesh, *query.camera, hoveredMeshEdge_,
                                                 query.screen)))
        hoveredMeshEdge_ = -1;
    if (hoveredMeshEdge_ >= 0) {
        const HalfEdge& edge = query.mesh->halfEdges()[hoveredMeshEdge_];
        if (edge.next >= 0) {
            hoverPreview_.push_back(query.mesh->vertices()[edge.origin].position);
            hoverPreview_.push_back(
                query.mesh->vertices()[query.mesh->halfEdges()[edge.next].origin].position);
        } else {
            hoveredMeshEdge_ = -1;
        }
        if (hoveredMeshEdge_ >= 0) return;
    }

    // A dimension is drawn over the model like a label — and over its own guide,
    // which runs along the span — so it is picked before either. Erasing one
    // removes the annotation without touching the geometry it measures.
    hoveredDimension_ =
        pickDimension(document_.dimensions(), *query.camera, query.screen, 8.0);
    if (hoveredDimension_ >= 0) {
        const Dimension& dimension = document_.dimensions()[hoveredDimension_];
        const Vec3 lineA = dimension.a + dimension.offset;
        const Vec3 lineB = dimension.b + dimension.offset;
        hoverPreview_ = {dimension.a, lineA, dimension.b, lineB, lineA, lineB};
        return;
    }

    // A guide is drawn over the model, so it is picked before the face it crosses:
    // otherwise a guide lying in front of a surface could never be removed. It is
    // picked along the whole infinite line the guide is drawn as, not only the
    // measured span between its endpoints.
    hoveredGuide_ = pickGuide(document_.guides(), *query.camera, query.screen, 8.0);
    if (hoveredGuide_ >= 0) {
        const Segment& guide = document_.guides()[hoveredGuide_];
        hoverPreview_ = {guide.a, guide.b};
        return;
    }

    // Text labels are drawn on top of everything, so they are checked before the
    // face they sit on; otherwise a label could never be removed.
    double bestText = 14.0;
    for (std::size_t i = 0; i < document_.texts().size(); ++i) {
        glm::dvec2 projected;
        if (!query.camera->project(document_.texts()[i].position, projected)) continue;
        const double distance = glm::distance(projected, query.screen);
        if (distance <= bestText) {
            bestText = distance;
            hoveredText_ = static_cast<int>(i);
        }
    }
    if (hoveredText_ >= 0) return;

    // A drawn line lies on the surface under it, so it is picked before the
    // face: otherwise a line drawn on a plate could only ever erase the plate.
    // What a face hides cannot be erased, the same rule mesh edges follow.
    const double tolerance = 8.0;
    double best = tolerance;
    for (std::size_t i = 0; i < document_.looseEdges().size(); ++i) {
        const Segment& segment = document_.looseEdges()[i];
        glm::dvec2 a;
        glm::dvec2 b;
        if (!query.camera->project(segment.a, a) || !query.camera->project(segment.b, b))
            continue;

        const glm::dvec2 ab = b - a;
        const double lengthSquared = glm::dot(ab, ab);
        double t = lengthSquared > 1e-12
                       ? glm::dot(query.screen - a, ab) / lengthSquared
                       : 0.0;
        t = std::clamp(t, 0.0, 1.0);
        const double distance = glm::distance(a + ab * t, query.screen);
        if (distance > best) continue;
        if (!query.seeThrough &&
            hiddenBehindFaces(*query.mesh, *query.camera,
                              closestPointOnSegment(segment, *query.camera, query.screen)))
            continue;

        best = distance;
        hoveredLooseEdge_ = static_cast<int>(i);
        hoverPreview_ = {segment.a, segment.b};
    }
    if (hoveredLooseEdge_ >= 0) return;

    hoveredFace_ = baseFace;
}

void EraserTool::markCurrent()
{
    if (hoveredInstance_ >= 0) {
        if (!instanceMarked(hoveredInstance_)) {
            markedInstances_.push_back(hoveredInstance_);
            markedPreview_.insert(markedPreview_.end(), hoverPreview_.begin(),
                                  hoverPreview_.end());
        }
        return;
    }
    if (hoveredFace_ >= 0) {
        if (!faceMarked(hoveredFace_)) markedFaces_.push_back(hoveredFace_);
        return;
    }
    if (hoveredMeshEdge_ >= 0) {
        if (!meshEdgeMarked(hoveredMeshEdge_)) {
            markedMeshEdges_.push_back(hoveredMeshEdge_);
            markedPreview_.insert(markedPreview_.end(), hoverPreview_.begin(),
                                  hoverPreview_.end());
        }
        return;
    }
    if (hoveredLooseEdge_ >= 0) {
        if (std::find(markedLooseEdges_.begin(), markedLooseEdges_.end(), hoveredLooseEdge_) ==
            markedLooseEdges_.end()) {
            markedLooseEdges_.push_back(hoveredLooseEdge_);
            markedPreview_.insert(markedPreview_.end(), hoverPreview_.begin(),
                                  hoverPreview_.end());
        }
        return;
    }
    if (hoveredText_ >= 0) {
        if (std::find(markedTexts_.begin(), markedTexts_.end(), hoveredText_) ==
            markedTexts_.end())
            markedTexts_.push_back(hoveredText_);
        return;
    }
    if (hoveredDimension_ >= 0) {
        if (std::find(markedDimensions_.begin(), markedDimensions_.end(), hoveredDimension_) ==
            markedDimensions_.end()) {
            markedDimensions_.push_back(hoveredDimension_);
            markedPreview_.insert(markedPreview_.end(), hoverPreview_.begin(),
                                  hoverPreview_.end());
        }
        return;
    }
    if (hoveredGuide_ >= 0) {
        if (!guideMarked(hoveredGuide_)) {
            markedGuides_.push_back(hoveredGuide_);
            markedPreview_.insert(markedPreview_.end(), hoverPreview_.begin(),
                                  hoverPreview_.end());
        }
        return;
    }
    if (hoveredPoint_ >= 0) {
        if (std::find(markedPoints_.begin(), markedPoints_.end(), hoveredPoint_) ==
            markedPoints_.end())
            markedPoints_.push_back(hoveredPoint_);
    }
}

void EraserTool::hover(const InferQuery& query)
{
    findTarget(query);
    syncPreview();
}

void EraserTool::beginStroke(const InferQuery& query)
{
    stroking_ = true;
    hasStrokeScreen_ = true;
    lastStrokeScreen_ = query.screen;
    clearMarks();
    findTarget(query);
    markCurrent();
    syncPreview();
}

void EraserTool::strokeTo(const InferQuery& query)
{
    if (!stroking_) {
        hover(query);
        return;
    }
    if (!query.camera || !query.mesh) return;

    // A fast drag can jump a long way between two mouse events. Walking the
    // screen path in steps of a few pixels marks what the pointer crossed
    // instead of only what happened to be under it on the sampled frames.
    const glm::dvec2 from = hasStrokeScreen_ ? lastStrokeScreen_ : query.screen;
    const double length = glm::distance(from, query.screen);
    const int steps = std::clamp(static_cast<int>(std::ceil(length / 6.0)), 1, 64);
    for (int step = 1; step <= steps; ++step) {
        const double t = static_cast<double>(step) / static_cast<double>(steps);
        InferQuery sample = query;
        sample.screen = from + (query.screen - from) * t;
        findTarget(sample);
        markCurrent();
    }
    lastStrokeScreen_ = query.screen;
    hasStrokeScreen_ = true;
    syncPreview();
}

bool EraserTool::endStroke()
{
    const Mesh& mesh = document_.mesh();
    SelectionIds ids;
    for (int face : markedFaces_) ids.faces.push_back(mesh.faceId(face));
    for (int edge : markedMeshEdges_) {
        // A border edge of a marked face goes with that face. Removing it as
        // well would take the face on its other side too, so a drag across a
        // face and over its rim does not eat the wall next to it.
        if (edge < 0 || edge >= mesh.halfEdgeCount()) continue;
        const HalfEdge& half = mesh.halfEdges()[edge];
        const int twinFace = half.twin >= 0 ? mesh.halfEdges()[half.twin].face : -1;
        if (faceMarked(half.face) || faceMarked(twinFace)) continue;
        ids.edges.push_back(mesh.edgeId(edge));
    }
    ids.points = markedPoints_;
    ids.segments = markedLooseEdges_;
    ids.texts = markedTexts_;
    ids.guides = markedGuides_;
    ids.dimensions = markedDimensions_;
    ids.instances = markedInstances_;

    stroking_ = false;
    hasStrokeScreen_ = false;
    // No kept border: an erased face takes its outline with it, so erasing a
    // plate or a whole solid does not leave a wireframe of it behind.
    const bool changed = document_.deleteEntities(ids, /*keepBorders=*/false);
    activate();
    return changed;
}

void EraserTool::cancelStroke()
{
    stroking_ = false;
    hasStrokeScreen_ = false;
    clearMarks();
    hoverPreview_.clear();
    preview_.clear();
}

bool EraserTool::click(const InferQuery& query)
{
    beginStroke(query);
    return endStroke();
}

Prompt EraserTool::prompt(Unit) const
{
    return {"Eraser: click or drag across geometry to remove it"};
}

// ---------------------------------------------------------------------------
// Paint
// ---------------------------------------------------------------------------

void PaintTool::activate()
{
    hoveredFace_ = -1;
}

void PaintTool::findFace(const InferQuery& query)
{
    hoveredFace_ = -1;
    if (!query.camera || !query.mesh) return;
    hoveredFace_ = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
}

void PaintTool::hover(const InferQuery& query) { findFace(query); }

bool PaintTool::click(const InferQuery& query)
{
    findFace(query);
    if (!query.mesh || !query.camera) return false;
    // A linked placement is painted whole through its component definition,
    // the same as a click on the definition's own base faces. Inside an open
    // component the click stays on the single face being edited.
    if (document_.activeComponent() < 0) {
        const InstancePick instance =
            pickComponentInstance(document_, *query.mesh, *query.camera, query.screen,
                                  hoveredFace_);
        if (instance.instanceId >= 0) {
            const ComponentInstance* linked = document_.componentInstance(instance.instanceId);
            if (linked) {
                return document_.applyMaterial(document_.componentFaces(linked->componentId),
                                               material_);
            }
        }
    }
    if (hoveredFace_ < 0) return false;
    if (document_.activeComponent() < 0) {
        const int component = document_.componentIdForFace(hoveredFace_);
        if (component >= 0) {
            return document_.applyMaterial(document_.componentFaces(component), material_);
        }
    }
    return document_.applyMaterial({hoveredFace_}, material_);
}

Prompt PaintTool::prompt() const
{
    return {"Paint: click a face or a component to fill it with the chosen colour or texture"};
}

// ---------------------------------------------------------------------------
// Circle / polygon
// ---------------------------------------------------------------------------

namespace {
constexpr double kTwoPi = 6.283185307179586476925286766559;

/// The closed polyline of a circle or polygon in its plane. Shared by the
/// pending shape and by a typed correction of the shape just committed.
std::vector<Vec3> circleLoop(const ShapePlane& plane, const Vec3& centre, double radius,
                             int segments)
{
    std::vector<Vec3> points;
    points.reserve(static_cast<std::size_t>(segments));
    for (int i = 0; i < segments; ++i) {
        const double angle = kTwoPi * static_cast<double>(i) / static_cast<double>(segments);
        points.push_back(centre + plane.u * (radius * std::cos(angle)) +
                         plane.v * (radius * std::sin(angle)));
    }
    return points;
}
}  // namespace

void CircleTool::activate()
{
    hasCentre_ = false;
    hasLast_ = false;
    radius_ = 0.0;
    snap_ = SnapHit{};
    plane_ = ShapePlane{};
    preview_.clear();
}

void CircleTool::cancel() { activate(); }

void CircleTool::hover(const InferQuery& query)
{
    preview_.clear();
    // Moving the cursor keeps the typed-correction window open; only a click
    // starts the next shape and clears it.
    if (!query.camera) {
        snap_ = SnapHit{};
        return;
    }

    snap_ = hasCentre_ ? planeSnap(query, plane_, &centre_) : infer(query);
    if (hasCentre_ && snap_.valid) {
        Vec3 delta = snap_.point - centre_;
        delta -= plane_.normal * glm::dot(delta, plane_.normal);
        radius_ = glm::length(delta);
    }

    updatePreview();
}

bool CircleTool::click(const InferQuery& query)
{
    hover(query);
    if (!snap_.valid) return false;

    if (!hasCentre_) {
        // Starting the next shape closes the window for a typed correction.
        hasLast_ = false;
        plane_ = planeAt(query, snap_);
        if (!plane_.valid) return false;
        centre_ = plane_.origin;
        hasCentre_ = true;
        hover(query);
        return false;
    }

    return commit(radius_);
}

void CircleTool::setSegments(int segments)
{
    segments_ = std::clamp(segments, 3, 96);
    // A typed radius after the commit should rebuild the circle with the count
    // the box is showing now, not the one it had when it was drawn.
    if (hasLast_) lastSegments_ = segments_;
    if (hasCentre_) updatePreview();
}

bool CircleTool::applyRadius(double radius)
{
    if (radius <= kWeldTolerance) return false;
    if (hasCentre_) return commit(radius);
    return resizeLast(radius);
}

bool CircleTool::resizeLast(double radius)
{
    if (!hasLast_ || hasCentre_ || !lastPlane_.valid) return false;
    if (radius <= kWeldTolerance) return false;
    // The circle's own step must still be the last edit, or undoing it would
    // throw away something else.
    if (document_.revision() != lastRevision_) return false;

    const std::vector<Vec3> points = circleLoop(lastPlane_, lastCentre_, radius, lastSegments_);
    if (!document_.undo()) return false;
    if (!document_.addFace(points, false)) {
        document_.redo();  // put the circle we replaced back
        return false;
    }
    lastRadius_ = radius;
    lastRevision_ = document_.revision();
    preview_.clear();
    return true;
}

bool CircleTool::previewRadius(double radius)
{
    if (radius <= kWeldTolerance) return false;

    ShapePlane plane = plane_;
    Vec3 centre = centre_;
    int segments = segments_;
    if (!hasCentre_) {
        if (!hasLast_ || !lastPlane_.valid) return false;
        plane = lastPlane_;
        centre = lastCentre_;
        segments = lastSegments_;
    } else {
        radius_ = radius;
    }

    const std::vector<Vec3> points = circleLoop(plane, centre, radius, segments);
    preview_.clear();
    for (std::size_t i = 0; i < points.size(); ++i) {
        preview_.push_back(points[i]);
        preview_.push_back(points[(i + 1) % points.size()]);
    }
    // The radius line, as SketchUp shows while you drag.
    preview_.push_back(centre);
    preview_.push_back(points.front());
    return true;
}

bool CircleTool::commit(double radius)
{
    if (!hasCentre_ || radius <= kWeldTolerance) return false;

    // The shape's edges stay hard so the circle or polygon is visible on the
    // face it is drawn on and can be selected and pushed. Softening the flat
    // segments hid the outline completely against the coplanar face.
    const bool changed = document_.addFace(circleLoop(plane_, centre_, radius, segments_), false);
    hasCentre_ = false;
    preview_.clear();
    if (changed) {
        hasLast_ = true;
        lastPlane_ = plane_;
        lastCentre_ = centre_;
        lastRadius_ = radius;
        lastSegments_ = segments_;
        lastRevision_ = document_.revision();
    }
    return changed;
}

void CircleTool::updatePreview()
{
    preview_.clear();
    if (!hasCentre_ || radius_ <= kWeldTolerance) return;

    const std::vector<Vec3> points = circleLoop(plane_, centre_, radius_, segments_);
    for (std::size_t i = 0; i < points.size(); ++i) {
        preview_.push_back(points[i]);
        preview_.push_back(points[(i + 1) % points.size()]);
    }

    // The radius line, as SketchUp shows while you drag.
    preview_.push_back(centre_);
    preview_.push_back(points.front());
}

Prompt CircleTool::prompt(Unit unit) const
{
    // The circle and the polygon share these sentences; `label_` is the tool name
    // the sentence opens with, translated on its own.
    if (!hasCentre_ && hasLast_)
        return {"%1: radius %2 - type a new radius to resize the last one", label_,
                formatLength(lastRadius_, unit)};
    if (!hasCentre_) return {"%1: click the centre", label_};
    return {"%1: radius %2 - click a point on the edge, or type a radius", label_,
            formatLength(radius_, unit)};
}

// ---------------------------------------------------------------------------
// Arc
// ---------------------------------------------------------------------------

namespace {

std::vector<Vec3> sampleArc(const Vec3& a, const Vec3& b, const Vec3& bulge)
{
    std::vector<Vec3> points;
    const Vec3 normal = glm::cross(b - a, bulge - a);
    const double normalLength = glm::length(normal);
    if (normalLength <= kGeometryEpsilon) {
        points = {a, b};
        return points;
    }

    const Vec3 n = normal / normalLength;
    const Vec3 u = glm::normalize(b - a);
    const Vec3 v = glm::cross(n, u);
    const auto flat = [&](const Vec3& p) {
        const Vec3 relative = p - a;
        return glm::dvec2(glm::dot(relative, u), glm::dot(relative, v));
    };

    const glm::dvec2 a2 = flat(a);
    const glm::dvec2 b2 = flat(b);
    const glm::dvec2 c2 = flat(bulge);
    const double d = 2.0 * (a2.x * (b2.y - c2.y) + b2.x * (c2.y - a2.y) +
                            c2.x * (a2.y - b2.y));
    if (std::abs(d) <= kGeometryEpsilon) {
        points = {a, b};
        return points;
    }

    const double aSq = a2.x * a2.x + a2.y * a2.y;
    const double bSq = b2.x * b2.x + b2.y * b2.y;
    const double cSq = c2.x * c2.x + c2.y * c2.y;
    const glm::dvec2 centre((aSq * (b2.y - c2.y) + bSq * (c2.y - a2.y) +
                             cSq * (a2.y - b2.y)) / d,
                            (aSq * (c2.x - b2.x) + bSq * (a2.x - c2.x) +
                             cSq * (b2.x - a2.x)) / d);
    const double radius = glm::length(a2 - centre);

    const double angleA = std::atan2(a2.y - centre.y, a2.x - centre.x);
    const double angleB = std::atan2(b2.y - centre.y, b2.x - centre.x);
    const double angleC = std::atan2(c2.y - centre.y, c2.x - centre.x);
    const auto wrap = [](double angle) {
        while (angle < 0.0) angle += kTwoPi;
        while (angle >= kTwoPi) angle -= kTwoPi;
        return angle;
    };

    const double ccw = wrap(angleB - angleA);
    const double bulgeOffset = wrap(angleC - angleA);
    const double sweep = bulgeOffset <= ccw + 1e-9 ? ccw : ccw - kTwoPi;

    const int segments = std::max(6, static_cast<int>(std::ceil(std::abs(sweep) / kTwoPi * 24.0)));

    // The bulge point becomes a vertex of the chain. Even spacing alone can
    // leave the nearest sample a few degrees off it — half a circle rounded to
    // 13 segments misses its apex by 14 degrees — so the curve would not pass
    // through the distance that was clicked or typed, and whether it did
    // depended on which way the segment count rounded.
    std::vector<double> fractions;
    fractions.reserve(static_cast<std::size_t>(segments) + 2);
    for (int i = 0; i <= segments; ++i)
        fractions.push_back(static_cast<double>(i) / segments);

    double bulgeFraction = angleC - angleA;
    if (sweep < 0.0) {
        while (bulgeFraction > 0.0) bulgeFraction -= kTwoPi;
    } else {
        while (bulgeFraction < 0.0) bulgeFraction += kTwoPi;
    }
    bulgeFraction /= sweep;
    if (bulgeFraction > 0.0 && bulgeFraction < 1.0) {
        fractions.push_back(bulgeFraction);
        std::sort(fractions.begin(), fractions.end());
        fractions.erase(std::unique(fractions.begin(), fractions.end(),
                                    [](double left, double right) {
                                        return right - left < 1e-9;
                                    }),
                        fractions.end());
    }

    points.reserve(fractions.size());
    for (double fraction : fractions) {
        const double angle = angleA + sweep * fraction;
        points.push_back(a + u * (centre.x + radius * std::cos(angle)) +
                         v * (centre.y + radius * std::sin(angle)));
    }
    return points;
}

}  // namespace

void ArcTool::activate()
{
    hasStart_ = false;
    hasEnd_ = false;
    snap_ = SnapHit{};
    plane_ = ShapePlane{};
    preview_.clear();
}

void ArcTool::hover(const InferQuery& query)
{
    if (!query.camera) {
        snap_ = SnapHit{};
        preview_.clear();
        return;
    }

    snap_ = hasStart_ ? planeSnap(query, plane_, &start_) : infer(query);
    if (snap_.valid) cursor_ = snap_.point;
    updatePreview();
}

bool ArcTool::click(const InferQuery& query)
{
    hover(query);
    if (!snap_.valid) return false;

    if (!hasStart_) {
        plane_ = planeAt(query, snap_);
        if (!plane_.valid) return false;
        start_ = plane_.origin;
        hasStart_ = true;
        cursor_ = start_;
        updatePreview();
        return false;
    }
    if (!hasEnd_) {
        if (glm::distance(snap_.point, start_) <= kWeldTolerance) return false;
        end_ = snap_.point;
        hasEnd_ = true;
        updatePreview();
        return false;
    }
    return commit(snap_.point);
}

void ArcTool::updatePreview()
{
    preview_.clear();
    if (!hasStart_) return;
    if (!hasEnd_) {
        if (snap_.valid && glm::distance(cursor_, start_) > kWeldTolerance)
            preview_ = {start_, cursor_};
        return;
    }

    const std::vector<Vec3> points = sampleArc(start_, end_, snap_.valid ? cursor_ : end_);
    for (std::size_t i = 0; i + 1 < points.size(); ++i) {
        preview_.push_back(points[i]);
        preview_.push_back(points[i + 1]);
    }
}

Vec3 ArcTool::bulgePoint(double bulge) const
{
    const Vec3 chord = end_ - start_;
    const double length = glm::length(chord);
    if (length <= kWeldTolerance) return end_;

    const Vec3 direction = chord / length;
    Vec3 perpendicular = glm::cross(plane_.normal, direction);
    const double perpendicularLength = glm::length(perpendicular);
    if (perpendicularLength <= kGeometryEpsilon) return end_;
    perpendicular /= perpendicularLength;

    const Vec3 middle = (start_ + end_) * 0.5;
    // Type a positive distance and the arc bulges the way the cursor is
    // already pointing, so typing does not flip the curve under the pointer.
    // A cursor on the chord itself decides nothing: that dot product is then
    // zero, and the sign of a rounded zero is noise, so the plane's own
    // perpendicular wins. Without the dead band the same typed bulge curved up
    // on GCC and down on MSVC.
    const double side = glm::dot(cursor_ - middle, perpendicular);
    if (side < 0.0 && std::abs(side) > kWeldTolerance) perpendicular = -perpendicular;
    return middle + perpendicular * bulge;
}

bool ArcTool::applyBulge(double bulge)
{
    if (!hasStart_ || !hasEnd_ || bulge <= kWeldTolerance) return false;
    return commit(bulgePoint(bulge));
}

bool ArcTool::previewBulge(double bulge)
{
    if (!hasStart_ || !hasEnd_ || bulge <= kWeldTolerance) return false;
    cursor_ = bulgePoint(bulge);
    updatePreview();
    return true;
}

bool ArcTool::commit(const Vec3& bulge)
{
    if (!hasStart_ || !hasEnd_) return false;
    std::vector<Vec3> points = sampleArc(start_, end_, bulge);
    if (points.size() < 2) return false;

    // Keep the arc's segments hard: soft segments are not drawn, and an arc
    // drawn across a face was invisible until it was softened by hand.
    const bool changed = document_.addPolyline(points, false);
    hasStart_ = false;
    hasEnd_ = false;
    preview_.clear();
    return changed;
}

Prompt ArcTool::prompt(Unit unit) const
{
    (void)unit;
    if (!hasStart_) return {"Arc: click the start"};
    if (!hasEnd_) return {"Arc: click the end"};
    return {"Arc: move the bulge and click, or type the bulge distance"};
}

// ---------------------------------------------------------------------------
// Push/pull
// ---------------------------------------------------------------------------

namespace {

/// Wireframe of a push/pull: the moved boundary and its corner trails. Shared
/// by the live drag and by a typed correction after the pull was committed.
std::vector<Vec3> pushPullLines(const std::vector<Vec3>& boundary, const Vec3& normal,
                                double offset)
{
    std::vector<Vec3> lines;
    if (boundary.size() < 3) return lines;

    const Vec3 shift = normal * offset;
    const std::size_t count = boundary.size();
    for (std::size_t i = 0; i < count; ++i) {
        lines.push_back(boundary[i] + shift);
        lines.push_back(boundary[(i + 1) % count] + shift);
    }

    if (std::abs(offset) > kGeometryEpsilon) {
        for (const Vec3& corner : boundary) {
            lines.push_back(corner);
            lines.push_back(corner + shift);
        }
    }
    return lines;
}

}  // namespace

void PushPullTool::activate()
{
    hoveredFace_ = -1;
    activeFace_ = -1;
    targetFace_ = -1;
    boundary_.clear();
    cursorOffset_ = 0.0;
    offset_ = 0.0;
    cursorOrigin_ = origin_;
    createNew_ = false;
    hasScreen_ = false;
    lastScreen_ = {0.0, 0.0};
    typedDistance_ = false;
    hasLast_ = false;
    lastFace_ = -1;
    lastBoundary_.clear();
    preview_.clear();
}

void PushPullTool::cancel() { activate(); }

void PushPullTool::setCreateNew(bool createNew)
{
    // Ctrl is a mode for the pull, not for the key: latch it when the face is
    // picked so releasing Ctrl during the drag does not change the result.
    // Pressing Ctrl mid-pull still turns the mode on.
    if (createNew || activeFace_ < 0) createNew_ = createNew;
}

void PushPullTool::hover(const InferQuery& query)
{
    if (!query.camera || !query.mesh) return;

    if (activeFace_ < 0) {
        const int picked = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
        if (picked != hoveredFace_) {
            hoveredFace_ = picked;
            // The refusal belongs to the face it was given on; moving to
            // another face clears it for the next click.
            refusal_ = PushPullRefusal::None;
        }
        preview_.clear();
        return;
    }

    // A pan or orbit drag moves the pointer across the view as well as moving
    // the camera. That pointer motion belongs to the camera gesture, not to
    // the pull: remember where the pointer ended so the next real move resumes
    // from there, but leave the distance and snap alone.
    if (query.cameraGesture) {
        lastScreen_ = query.screen;
        hasScreen_ = true;
        if (!typedDistance_ && anchorOriginAtCursor(query, cursorOffset_, &origin_))
            cursorOrigin_ = origin_;
        return;
    }

    // Camera motion can trigger a hover refresh without any cursor motion.
    // Push/pull is driven by the cursor's movement, so keep the current offset
    // while zooming, orbiting, or panning and measure again only after the
    // cursor reaches a new screen position.
    if (hasScreen_ && glm::distance(query.screen, lastScreen_) <= 1e-9) return;
    // The distance is built from this cursor step, not from the pixel the face
    // was clicked at. A zoom or an orbit changes both the pixels-per-metre scale
    // and where the clicked point lands on screen, so a step measured from a
    // pixel captured in the old view set the pull to the wrong distance: after a
    // zoom the extrusion collapsed, and the preview stopped tracking the cursor.
    const glm::dvec2 from = hasScreen_ ? lastScreen_ : query.screen;
    lastScreen_ = query.screen;
    hasScreen_ = true;
    // The pointer moved, so the distance it is asking for is new: the previous
    // refusal no longer describes what this pull would do.
    refusal_ = PushPullRefusal::None;

    // Keep the free cursor distance following the pointer every time it moves,
    // even while a snap holds the preview. Otherwise leaving a snap resumed from
    // the snapped distance instead of the pointer's, and the preview stayed
    // permanently offset from the cursor. The measurement is absolute unless a
    // typed distance is in charge, so an orbit, zoom or pan during the drag is
    // corrected on the next real pointer move instead of leaving a permanent
    // gap between the preview and the cursor.
    measure(query, from, !typedDistance_);

    // Pointing at another face parallel to this one snaps the push/pull onto
    // that face's plane, the "push/pull to here" behaviour. Perpendicular or
    // tilted faces have no meaningful landing plane along the normal, so they
    // never capture the drag.
    double toFace = 0.0;
    if (measureToFace(query, &toFace)) {
        offset_ = toFace;
    } else {
        targetFace_ = -1;
        snapToParallelPlane(query);
    }
    updatePreview();
    if (!typedDistance_) anchorOriginAtCursor(query, cursorOffset_, &cursorOrigin_);
}

bool PushPullTool::screenDerivative(const InferQuery& query, double offset,
                                    glm::dvec2* derivative) const
{
    if (!query.camera) return false;
    const Camera& camera = *query.camera;
    const Vec3 point = origin_ + normal_ * offset;
    // One pixel of this depth gives a local difference small enough to be the
    // true derivative, but large enough not to lose precision in screen space.
    const double probe = std::max(camera.worldPerPixelAt(point), 1e-9);
    glm::dvec2 centre{0.0};
    if (!camera.project(point, centre)) return false;
    glm::dvec2 lifted{0.0};
    if (camera.project(point + normal_ * probe, lifted)) {
        *derivative = (lifted - centre) / probe;
        return glm::dot(*derivative, *derivative) > 1e-12;
    }
    // Near the eye the forward probe can cross behind the camera; the backward
    // difference has the same derivative with the opposite sign.
    if (camera.project(point - normal_ * probe, lifted)) {
        *derivative = (centre - lifted) / probe;
        return glm::dot(*derivative, *derivative) > 1e-12;
    }
    return false;
}

bool PushPullTool::anchorOriginAtCursor(const InferQuery& query, double offset,
                                           Vec3* origin) const
{
    if (!query.camera || boundary_.empty() || origin == nullptr) return false;
    const Ray ray = query.camera->rayThrough(query.screen);
    const double denominator = glm::dot(ray.dir, normal_);
    if (std::abs(denominator) <= 1e-6) return false;

    // Intersect the cursor ray with the plane the face would occupy at
    // `offset`, then subtract that offset to put the point back on the face's
    // original plane. The boundary vertex is a stable plane origin, so repeated
    // anchoring does not accumulate a normal-direction drift.
    const Vec3 planeOrigin = boundary_.front() + normal_ * offset;
    const double t = glm::dot(planeOrigin - ray.origin, normal_) / denominator;
    if (!(t > 0.0) || !std::isfinite(t)) return false;
    *origin = ray.origin + ray.dir * t - normal_ * offset;
    return true;
}

void PushPullTool::snapToParallelPlane(const InferQuery& query)
{
    if (!query.mesh || !query.camera) return;

    // The snap works in screen space: a few pixels of motion along the normal,
    // the same scale measure() uses, so it feels the same at every zoom level.
    offset_ = cursorOffset_;
    glm::dvec2 derivative{0.0};
    if (!screenDerivative(query, cursorOffset_, &derivative)) return;
    const double pixelsPerMetre = glm::length(derivative);
    if (!(pixelsPerMetre > 1e-9)) return;
    const double tolerance = kPushPullSnapPixels / pixelsPerMetre;

    const Mesh& mesh = *query.mesh;
    double bestDifference = tolerance;
    double snapped = cursorOffset_;
    int bestFace = -1;

    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (face == activeFace_) continue;
        // Only planes parallel to the face being moved can be matched.
        if (std::abs(glm::dot(mesh.faceNormal(face), normal_)) < 1.0 - 1e-6) continue;

        const std::vector<int> loop = mesh.faceLoop(face);
        if (loop.empty()) continue;
        const Vec3 point = mesh.vertices()[loop.front()].position;
        const double along = glm::dot(point - origin_, normal_);
        if (std::abs(along) <= kWeldTolerance) continue;  // this face's own plane

        const double difference = std::abs(along - cursorOffset_);
        if (difference >= bestDifference) continue;
        bestDifference = difference;
        snapped = along;
        bestFace = face;
    }

    if (bestFace < 0) return;
    offset_ = snapped;
    targetFace_ = bestFace;
}

bool PushPullTool::measureToFace(const InferQuery& query, double* distance)
{
    targetFace_ = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
    if (targetFace_ < 0 || targetFace_ == activeFace_) return false;

    const Vec3 targetNormal = query.mesh->faceNormal(targetFace_);
    // Only a parallel face is a landing plane for a face moving along its
    // normal. A tilted or perpendicular face would give a meaningless
    // intersection distance and yank the preview far away from the pointer.
    if (std::abs(glm::dot(normal_, targetNormal)) < 1.0 - 1e-6) return false;
    const double denominator = glm::dot(normal_, targetNormal);
    if (std::abs(denominator) <= 1e-9) return false;

    const std::vector<int> loop = query.mesh->faceLoop(targetFace_);
    if (loop.empty()) return false;
    const Vec3 targetOrigin = query.mesh->vertices()[loop.front()].position;

    const double along = glm::dot(targetOrigin - origin_, targetNormal) / denominator;
    if (!std::isfinite(along) || std::abs(along) <= kWeldTolerance) return false;

    *distance = along;
    return true;
}

void PushPullTool::selectFace(const InferQuery& query)
{
    if (!query.mesh || hoveredFace_ < 0) return;

    // A smoothed surface is one curved face: it cannot be pushed as a whole,
    // so do not pick one facet out of the curve or start a preview of it.
    if (query.mesh->smoothSurfaceFaces(hoveredFace_).size() > 1) {
        refusal_ = PushPullRefusal::CurvedSurface;
        return;
    }

    activeFace_ = hoveredFace_;
    normal_ = query.mesh->faceNormal(activeFace_);
    boundary_.clear();

    Vec3 sum(0.0);
    for (int index : query.mesh->faceLoop(activeFace_)) {
        const Vec3& position = query.mesh->vertices()[index].position;
        boundary_.push_back(position);
        sum += position;
    }
    if (!boundary_.empty()) origin_ = sum / static_cast<double>(boundary_.size());

    // Measure from the point that was actually clicked, not the centroid. A
    // click near a corner is metres away from the centroid on a large face,
    // which used to make the first mouse move jump the extrusion that far. It
    // also keeps the pixels-per-metre scale local, which matters at close zoom.
    const Ray ray = query.camera->rayThrough(query.screen);
    const double denominator = glm::dot(ray.dir, normal_);
    if (std::abs(denominator) > kGeometryEpsilon) {
        const double t = glm::dot(origin_ - ray.origin, normal_) / denominator;
        if (t > 0.0) origin_ = ray.origin + ray.dir * t;
    }

    // The measurement origin and the cursor anchor both start at the point
    // actually clicked, so a click near a corner does not jump to the centroid.
    cursorOrigin_ = origin_;
    cursorOffset_ = 0.0;
    offset_ = 0.0;
    refusal_ = PushPullRefusal::None;
    // The click pixel is where measuring starts, so the first mouse move pulls
    // the face by what that movement is worth instead of jumping to the point
    // under the cursor.
    lastScreen_ = query.screen;
    hasScreen_ = true;
    updatePreview();
}

void PushPullTool::measure(const InferQuery& query, const glm::dvec2& from, bool absolute)
{
    // Put the preview on the normal's projected line at the pointer's position
    // along that line. The derivative at the current depth gives the line's
    // screen direction and pixels-per-metre; solving the screen projection
    // itself (rather than assuming a constant scale) keeps the preview under the
    // pointer through perspective, however fast the mouse moves or how many
    // events the platform coalesces. Working from where the preview already is
    // rather than accumulating steps from the click means a camera gesture that
    // moved the preview off the pointer is corrected on the next pointer move
    // instead of leaving the gap in place for the rest of the drag.
    if (!query.camera) return;

    glm::dvec2 derivative{0.0};
    if (!screenDerivative(query, cursorOffset_, &derivative)) return;
    const double speed = glm::length(derivative);
    if (!(speed > 1e-9)) return;
    const glm::dvec2 direction = derivative / speed;

    const Camera& camera = *query.camera;
    glm::dvec2 base{0.0};
    if (!camera.project(origin_ + normal_ * cursorOffset_, base)) return;

    double step = 0.0;
    if (absolute) {
        // The cursor may sit off the normal's screen line; use its projection
        // onto the line so a sideways drag leaves the pull on the axis.
        step = glm::dot(query.screen - base, direction);
    } else {
        const glm::dvec2 delta = query.screen - from;
        if (!(glm::length(delta) > 0.0)) return;
        step = glm::dot(delta, direction);
    }
    if (std::abs(step) < 1e-12) return;

    // Newton on the projected position along the normal line. The linear guess
    // is already close; perspective makes the true mapping converge in a few
    // steps and a residual check keeps a bad solve from moving the preview.
    double offset = cursorOffset_ + step / speed;
    for (int iteration = 0; iteration < 12; ++iteration) {
        glm::dvec2 projected{0.0};
        if (!camera.project(origin_ + normal_ * offset, projected)) return;
        const double error = glm::dot(projected - base, direction) - step;
        if (std::abs(error) < 1e-10) break;
        glm::dvec2 localDerivative{0.0};
        if (!screenDerivative(query, offset, &localDerivative)) return;
        const double localSpeed = glm::dot(localDerivative, direction);
        if (!(std::abs(localSpeed) > 1e-9)) return;
        offset -= error / localSpeed;
        if (!std::isfinite(offset)) return;
    }

    glm::dvec2 checkProjected{0.0};
    if (!camera.project(origin_ + normal_ * offset, checkProjected)) return;
    const double residual = std::abs(glm::dot(checkProjected - base, direction) - step);
    if (!(residual <= std::max(1e-4, std::abs(step) * 1e-4))) return;
    cursorOffset_ = offset;
}

void PushPullTool::updatePreview()
{
    if (activeFace_ < 0 || boundary_.size() < 3) {
        preview_.clear();
        return;
    }
    preview_ = pushPullLines(boundary_, normal_, offset_);
}

bool PushPullTool::click(const InferQuery& query)
{
    WB_PROFILE_SCOPE("PushPullTool::click");
    hover(query);

    if (activeFace_ < 0) {
        if (hoveredFace_ < 0) return false;
        selectFace(query);
        return false;
    }

    return applyDistance(offset_);
}

bool PushPullTool::previewPoint(Vec3* point) const
{
    if (activeFace_ < 0 || point == nullptr) return false;
    *point = cursorOrigin_ + normal_ * offset_;
    return true;
}

bool PushPullTool::applyDistance(double distance)
{
    if (std::abs(distance) <= kWeldTolerance) return false;
    if (activeFace_ < 0) return resizeLast(distance);

    const int face = activeFace_;
    const bool asNew = createNew_;
    const std::vector<Vec3> boundary = boundary_;
    const Vec3 normal = normal_;

    PushPullRefusal refusal = PushPullRefusal::None;
    const bool changed = document_.extrudeFace(face, distance, asNew, &refusal) >= 0;
    if (!changed) {
        // Keep the pull alive. Putting the tool back to "pick a face" here threw
        // the gesture away, so a pull that was refused made the user start again
        // from zero; now they can drag back to a distance that fits, and the
        // status line says why nothing happened until they do.
        refusal_ = refusal;
        return false;
    }
    activate();
    // The tool is back to picking a face, and the refusal belongs to the last
    // attempt only.
    refusal_ = PushPullRefusal::None;
    if (changed) {
        hasLast_ = true;
        lastFace_ = face;
        lastDistance_ = distance;
        lastAsNew_ = asNew;
        lastBoundary_ = boundary;
        lastNormal_ = normal;
        lastRevision_ = document_.revision();
    }
    return changed;
}

bool PushPullTool::resizeLast(double distance)
{
    if (!hasLast_ || activeFace_ >= 0) return false;
    // The pull's own step must still be the last edit, or undoing it would throw
    // away something else.
    if (document_.revision() != lastRevision_) return false;

    if (!document_.undo()) return false;
    PushPullRefusal refusal = PushPullRefusal::None;
    if (document_.extrudeFace(lastFace_, distance, lastAsNew_, &refusal) < 0) {
        document_.redo();  // put the pull we replaced back
        // The correction was refused for a reason; keep it for the status line
        // instead of falling back to the ordinary "type a new distance".
        refusal_ = refusal;
        return false;
    }
    lastDistance_ = distance;
    lastRevision_ = document_.revision();
    preview_.clear();
    return true;
}

bool PushPullTool::previewDistance(double distance)
{
    if (std::abs(distance) <= kWeldTolerance) return false;

    if (activeFace_ >= 0) {
        cursorOffset_ = distance;
        offset_ = distance;
        typedDistance_ = true;
        updatePreview();
        return true;
    }

    if (!hasLast_ || lastBoundary_.size() < 3) return false;
    preview_ = pushPullLines(lastBoundary_, lastNormal_, distance);
    return true;
}

static const char* pushPullRefusalText(PushPullRefusal refusal);

Prompt PushPullTool::prompt(Unit unit) const
{
    if (refusal_ != PushPullRefusal::None) {
        Prompt refusal;
        refusal.text = pushPullRefusalText(refusal_);
        refusal.alert = true;
        return refusal;
    }
    if (activeFace_ < 0) {
        if (hasLast_)
            return {"Push/Pull %1 - type a new distance to adjust the last pull", nullptr,
                    formatLength(lastDistance_, unit)};
        return {"Push/Pull: click a face to move it (Ctrl: stand a new volume on it)"};
    }

    // The volume is part of each sentence, not a phrase appended to a template:
    // a language has to be able to place it where its own grammar wants it.
    const std::string amount = formatLength(offset_, unit);
    if (targetFace_ >= 0)
        return createNew_
                   ? Prompt{"Push/Pull %1 - a new volume, aligned with a face, or type a distance",
                            nullptr, amount}
                   : Prompt{"Push/Pull %1 - the face, aligned with a face, or type a distance",
                            nullptr, amount};
    return createNew_ ? Prompt{"Push/Pull %1 - a new volume, click to finish, or type a distance",
                              nullptr, amount}
                      : Prompt{"Push/Pull %1 - the face, click to finish, or type a distance",
                              nullptr, amount};
}

// ---------------------------------------------------------------------------
// Offset
// ---------------------------------------------------------------------------

void OffsetTool::activate()
{
    hoveredFace_ = -1;
    activeFace_ = -1;
    boundary_.clear();
    distance_ = 0.0;
    hasLast_ = false;
    lastFace_ = -1;
    lastDistance_ = 0.0;
    lastBoundary_.clear();
    lastRevision_ = 0;
    hasScreen_ = false;
    preview_.clear();
}

void OffsetTool::selectFace(const InferQuery& query)
{
    if (!query.mesh || !query.camera || hoveredFace_ < 0) return;

    activeFace_ = hoveredFace_;
    boundary_.clear();
    Vec3 sum(0.0);
    for (int vertex : query.mesh->faceLoop(activeFace_)) {
        const Vec3& position = query.mesh->vertices()[vertex].position;
        boundary_.push_back(position);
        sum += position;
    }
    if (boundary_.empty()) return;

    const Vec3 normal = query.mesh->faceNormal(activeFace_);
    origin_ = sum / static_cast<double>(boundary_.size());

    // Measure along the outward normal of the boundary edge nearest the click,
    // the way dragging that edge would feel. The face centre is the fallback.
    double best = std::numeric_limits<double>::max();
    outward_ = Vec3(0.0);
    for (std::size_t i = 0; i < boundary_.size(); ++i) {
        const Vec3& a = boundary_[i];
        const Vec3& b = boundary_[(i + 1) % boundary_.size()];
        glm::dvec2 screenA;
        glm::dvec2 screenB;
        if (!query.camera->project(a, screenA) || !query.camera->project(b, screenB)) continue;

        const glm::dvec2 ab = screenB - screenA;
        const double lengthSquared = glm::dot(ab, ab);
        double t = lengthSquared > 1e-12
                       ? glm::dot(query.screen - screenA, ab) / lengthSquared
                       : 0.0;
        t = std::clamp(t, 0.0, 1.0);
        const double distance = glm::distance(screenA + ab * t, query.screen);
        if (distance >= best) continue;

        best = distance;
        origin_ = a + (b - a) * t;
        const Vec3 direction = glm::cross(b - a, normal);
        if (glm::length(direction) > kGeometryEpsilon)
            outward_ = glm::normalize(direction);
    }
    if (glm::length(outward_) <= kGeometryEpsilon) outward_ = normal;

    distance_ = 0.0;
    hasScreen_ = true;
    lastScreen_ = query.screen;
    updatePreview();
}

void OffsetTool::hover(const InferQuery& query)
{
    if (!query.camera || !query.mesh) return;

    if (activeFace_ < 0) {
        hoveredFace_ = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
        preview_.clear();
        return;
    }

    // Orbit, pan and zoom refresh the hover without moving the pointer. The
    // offset is driven by pointer travel, so keep the value until it does.
    if (hasScreen_ && glm::distance(query.screen, lastScreen_) <= 1e-9) return;
    lastScreen_ = query.screen;
    hasScreen_ = true;

    measure(query);
    updatePreview();
}

void OffsetTool::measure(const InferQuery& query)
{
    // Same view-sized probe as push/pull: a full unit vector can point behind
    // the eye at close zoom and make the measured distance stay zero.
    const double probe = std::max(query.camera->worldPerPixelAt(origin_) * 16.0, 1e-7);
    glm::dvec2 centre;
    glm::dvec2 outward;
    if (!query.camera->project(origin_, centre) ||
        !query.camera->project(origin_ + outward_ * probe, outward)) {
        return;
    }

    const glm::dvec2 axis = outward - centre;
    const double lengthSquared = glm::dot(axis, axis);
    if (lengthSquared < 1e-12) return;
    distance_ = glm::dot(query.screen - centre, axis) / lengthSquared * probe;
}

void OffsetTool::updatePreview()
{
    preview_.clear();
    if (activeFace_ < 0 || boundary_.size() < 3) return;
    if (std::abs(distance_) <= kGeometryEpsilon) return;

    const std::vector<Vec3> inner = Mesh::offsetLoop(boundary_, distance_);
    if (inner.size() != boundary_.size()) return;

    for (std::size_t i = 0; i < inner.size(); ++i) {
        preview_.push_back(inner[i]);
        preview_.push_back(inner[(i + 1) % inner.size()]);
    }
}

bool OffsetTool::click(const InferQuery& query)
{
    hover(query);

    if (activeFace_ < 0) {
        if (hoveredFace_ < 0) return false;
        selectFace(query);
        return false;
    }

    if (std::abs(distance_) <= kGeometryEpsilon) return false;
    return applyDistance(distance_);
}

bool OffsetTool::applyDistance(double distance)
{
    if (std::abs(distance) <= kGeometryEpsilon) return false;
    if (activeFace_ < 0) return resizeLast(distance);

    const int face = activeFace_;
    const std::vector<Vec3> boundary = boundary_;
    const bool changed = document_.offsetFace(face, distance) >= 0;
    activate();
    if (changed) {
        hasLast_ = true;
        lastFace_ = face;
        lastDistance_ = distance;
        lastBoundary_ = boundary;
        lastRevision_ = document_.revision();
    }
    return changed;
}

bool OffsetTool::resizeLast(double distance)
{
    if (!hasLast_ || !(std::abs(distance) > kGeometryEpsilon)) return false;
    // The offset itself must still be the last edit, or undoing it would throw
    // away something else.
    if (document_.revision() != lastRevision_) return false;

    if (!document_.undo()) return false;
    if (document_.offsetFace(lastFace_, distance) < 0) {
        document_.redo();  // put the offset we replaced back
        return false;
    }
    lastDistance_ = distance;
    lastRevision_ = document_.revision();
    preview_.clear();
    return true;
}

bool OffsetTool::previewDistance(double distance)
{
    if (std::abs(distance) <= kGeometryEpsilon) return false;

    if (activeFace_ >= 0) {
        distance_ = distance;
        updatePreview();
        return true;
    }
    if (!hasLast_ || lastBoundary_.size() < 3) return false;

    const std::vector<Vec3> inner = Mesh::offsetLoop(lastBoundary_, distance);
    if (inner.size() != lastBoundary_.size()) return false;

    preview_.clear();
    for (std::size_t i = 0; i < inner.size(); ++i) {
        preview_.push_back(inner[i]);
        preview_.push_back(inner[(i + 1) % inner.size()]);
    }
    return true;
}

Prompt OffsetTool::prompt(Unit unit) const
{
    if (activeFace_ < 0) {
        if (hasLast_)
            return {"Offset %1 - type a new distance to adjust the last offset", nullptr,
                    formatLength(lastDistance_, unit)};
        return {"Offset: click a face to offset"};
    }
    return {"Offset: %1 - click to finish, or type a distance (negative goes inward)", nullptr,
            formatLength(distance_, unit)};
}

// ---------------------------------------------------------------------------
// Fillet
// ---------------------------------------------------------------------------

/// Why a push/pull did nothing, in the same plain voice as the fillet reasons.
static const char* pushPullRefusalText(PushPullRefusal refusal)
{
    switch (refusal) {
        case PushPullRefusal::None:
            return "";
        case PushPullRefusal::NeighbourWouldFold:
            return "Push/Pull: refused - the faces beside it would fold over at that distance";
        case PushPullRefusal::SweepsIntoNeighbour:
            return "Push/Pull: refused - a wall would land in the plane of a face beside it";
        case PushPullRefusal::SweepsThroughAnotherSolid:
            return "Push/Pull: refused - the push would pass through another part";
        case PushPullRefusal::LandsOnFace:
            return "Push/Pull: refused - the far face would land on one that is already there";
        case PushPullRefusal::RecessNeedsFloor:
            return "Push/Pull: refused - the recess would pass through the solid and leave no "
                   "floor";
        case PushPullRefusal::FaceHasOpening:
            return "Push/Pull: refused - a face with an opening cannot be stepped yet";
        case PushPullRefusal::CurvedSurface:
            return "Push/Pull: refused - a curved or smoothed surface cannot be pushed or pulled";
        case PushPullRefusal::RebuildFailed:
            return "Push/Pull: refused - the new faces could not be joined to the ones already "
                   "there";
        case PushPullRefusal::NoDistance:
        case PushPullRefusal::InvalidFace:
            break;
    }
    return "Push/Pull: refused - the face could not be moved";
}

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

// ---------------------------------------------------------------------------
// Rotate
// ---------------------------------------------------------------------------

void RotateTool::activate()
{
    hasPivot_ = false;
    hasScreen_ = false;
    angle_ = 0.0;
    hoveredFace_ = -1;
    hoveredEdge_ = -1;
    hoveredVertex_ = -1;
    hoveredInstance_ = -1;
    hoveredKind_ = SelectionKind::None;
    preview_.clear();
    boundary_.clear();
    faces_.clear();
    edges_.clear();
    vertexIndices_.clear();
    segmentIndices_.clear();
    instanceIds_.clear();
    movingVertexIndices_.clear();
    copyModifier_ = false;
    clearArrayState();
}

void RotateTool::clearArrayState()
{
    arrayAvailable_ = false;
    arrayPreviewCount_ = 0;
    arrayFaces_.clear();
    arrayInstances_.clear();
    arraySegments_.clear();
    arrayPivot_ = Vec3(0.0);
    arrayAxis_ = Vec3(0.0, 0.0, 1.0);
    arrayStep_ = 0.0;
}

void RotateTool::setSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                              const std::vector<int>& vertices,
                              const std::vector<int>& segments,
                              const std::vector<int>& instances)
{
    clearArrayState();
    faces_ = faces;
    edges_ = edges;
    vertexIndices_ = vertices;
    segmentIndices_ = segments;
    instanceIds_ = instances;
    movingVertexIndices_.clear();
    boundary_.clear();
    collectSelection(document_, faces_, edges_, vertexIndices_, segmentIndices_,
                     &movingVertexIndices_, &boundary_);
    if (!instanceIds_.empty()) appendInstanceBoundary(document_, instanceIds_, &boundary_);
    mirrorSelection(document_, faces_, edges_, vertexIndices_, {}, segmentIndices_,
                    instanceIds_);
    preview_.clear();
}

void RotateTool::hover(const InferQuery& query)
{
    if (!query.camera || !query.mesh) return;

    InferQuery local = query;
    local.anchor = nullptr;
    local.allowAxis = false;
    SnapHit hit = infer(local);
    if (hasPivot_) hit = planeFallback(local, axisPlaneAt(pivot_, axis_), hit);
    if (!hit.valid) return;
    cursor_ = hit.point;

    if (!hasPivot_) {
        hoveredVertex_ = pickVisibleVertex(query, query.tolerancePixels);
        hoveredEdge_ = hoveredVertex_ < 0 ? pickVisibleEdge(query, query.tolerancePixels) : -1;
        hoveredSegment_ = hoveredEdge_ < 0 && query.segments
                              ? pickSegment(*query.segments, *query.camera, query.screen,
                                            query.tolerancePixels)
                              : -1;
        if (hoveredSegment_ >= 0 && !query.seeThrough &&
            hiddenBehindFaces(*query.mesh, *query.camera,
                              closestPointOnSegment((*query.segments)[hoveredSegment_],
                                                    *query.camera, query.screen)))
            hoveredSegment_ = -1;
        hoveredFace_ = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
        hoveredInstance_ = -1;
        hoveredKind_ = hoveredVertex_ >= 0      ? SelectionKind::Vertex
                       : hoveredEdge_ >= 0      ? SelectionKind::Edge
                       : hoveredSegment_ >= 0   ? SelectionKind::Segment
                       : hoveredFace_ >= 0      ? SelectionKind::Face
                                                : SelectionKind::None;
        if (document_.activeComponent() < 0) {
            const InstancePick instance =
                pickComponentInstance(document_, *query.mesh, *query.camera, query.screen,
                                      hoveredFace_);
            if (instance.instanceId >= 0) {
                hoveredFace_ = -1;
                hoveredEdge_ = -1;
                hoveredVertex_ = -1;
                hoveredSegment_ = -1;
                hoveredInstance_ = instance.instanceId;
                hoveredKind_ = SelectionKind::Instance;
                cursor_ = instance.point;
            }
        }

        // The pivot click also chooses the axis: the edge under the cursor, or
        // the face's normal, or the vertical axis in empty space. This is how
        // SketchUp picks a rotation plane.
        if (hoveredEdge_ >= 0) {
            const Mesh& mesh = document_.mesh();
            if (hoveredEdge_ < mesh.halfEdgeCount()) {
                const HalfEdge& edge = mesh.halfEdges()[hoveredEdge_];
                if (edge.origin >= 0 && edge.next >= 0) {
                    const int destination = mesh.halfEdges()[edge.next].origin;
                    if (destination >= 0) {
                        const Vec3 direction = mesh.vertices()[destination].position -
                                               mesh.vertices()[edge.origin].position;
                        if (glm::length(direction) > kGeometryEpsilon) axis_ = glm::normalize(direction);
                    }
                }
            }
        } else if (hoveredFace_ >= 0) {
            axis_ = document_.mesh().faceNormal(hoveredFace_);
        } else {
            axis_ = Vec3(0.0, 0.0, 1.0);
        }
        return;
    }

    // A camera orbit refreshes the hover without moving the pointer. Keep the
    // angle from the last real pointer position; push/pull does the same.
    if (hasScreen_ && glm::distance(query.screen, lastScreen_) <= 1e-9) return;
    lastScreen_ = query.screen;
    hasScreen_ = true;

    // The angle is measured in the plane perpendicular to the axis: `u` is the
    // reference direction and `v` completes the basis.
    const Vec3 relative = cursor_ - pivot_;
    const Vec3 helper = std::abs(axis_.z) < 0.9 ? Vec3(0.0, 0.0, 1.0) : Vec3(0.0, 1.0, 0.0);
    const Vec3 u = glm::normalize(glm::cross(helper, axis_));
    const Vec3 v = glm::cross(axis_, u);
    const glm::dvec2 components(glm::dot(relative, u), glm::dot(relative, v));
    if (glm::length(components) > kGeometryEpsilon) {
        angle_ = std::atan2(components.y, components.x);

        // The angle snaps to a quarter turn while the pointer is near one, so
        // right angles are easy to hit by hand and everything between them
        // turns as freely as the pointer moves. The preview rotates to the
        // snapped angle too, which is what the readout shows.
        constexpr double step = kRotateSnapDegrees * kDegreesToRadians;
        constexpr double tolerance = kRotateSnapDegreesTolerance * kDegreesToRadians;
        const double snapped = std::round(angle_ / step) * step;
        if (std::abs(angle_ - snapped) <= tolerance) angle_ = snapped;
    }
    updatePreview();
}

void RotateTool::updatePreview()
{
    preview_.clear();
    if (boundary_.empty()) return;

    const auto appendRotated = [this](const Vec3& pivot, const Vec3& axis, double radians) {
        const Vec3 normal = glm::normalize(axis);
        const double cosine = std::cos(radians);
        const double sine = std::sin(radians);
        const auto rotated = [pivot, normal, cosine, sine](const Vec3& point) {
            const Vec3 relative = point - pivot;
            return pivot + relative * cosine + glm::cross(normal, relative) * sine +
                   normal * (glm::dot(normal, relative) * (1.0 - cosine));
        };
        for (std::size_t i = 0; i + 1 < boundary_.size(); i += 2) {
            preview_.push_back(rotated(boundary_[i]));
            preview_.push_back(rotated(boundary_[i + 1]));
        }
    };

    if (!hasPivot_) {
        if (!arrayAvailable_ || arrayPreviewCount_ < 2) return;
        for (int copy = 1; copy < arrayPreviewCount_; ++copy)
            appendRotated(arrayPivot_, arrayAxis_, arrayStep_ * static_cast<double>(copy));
        return;
    }
    appendRotated(pivot_, axis_, angle_);
}

bool RotateTool::click(const InferQuery& query)
{
    hover(query);

    if (!hasPivot_) {
        const bool hasSelection = !faces_.empty() || !edges_.empty() ||
                                  !vertexIndices_.empty() || !segmentIndices_.empty() ||
                                  !instanceIds_.empty();
        // Pressing a component that is not the one being transformed picks it
        // up instead, the same way Move does, so a run of them can be turned
        // or scaled without returning to the pointer tool.
        if (hasSelection) {
            std::vector<int> pressed;
            if (hoveredKind_ == SelectionKind::Face &&
                !faceIsInOpenComponent(document_, hoveredFace_)) {
                pressed = document_.groupFacesForFace(hoveredFace_);
                if (pressed.empty()) {
                    const std::vector<int> solid =
                        ungroupedBoardFacesAt(document_, hoveredFace_);
                    if (!solid.empty() &&
                        !selectionTouchesSolid(document_, faces_, edges_, vertexIndices_,
                                               solid))
                        pressed = solid;
                }
            } else if (hoveredKind_ == SelectionKind::Edge) {
                pressed = pickedGroupFacesForEdge(document_, hoveredEdge_);
                if (pressed.empty() && hoveredEdge_ >= 0 &&
                    hoveredEdge_ < document_.mesh().halfEdgeCount()) {
                    const std::vector<int> solid = ungroupedBoardFacesAt(
                        document_, document_.mesh().halfEdges()[hoveredEdge_].face);
                    if (!solid.empty() &&
                        !selectionTouchesSolid(document_, faces_, edges_, vertexIndices_,
                                               solid))
                        pressed = solid;
                }
            } else if (hoveredKind_ == SelectionKind::Vertex) {
                pressed = pickedGroupFacesForVertex(document_, hoveredVertex_);
                if (pressed.empty()) {
                    const std::vector<int> solid =
                        pickedMoveFacesForVertex(document_, hoveredVertex_);
                    if (!solid.empty() &&
                        !selectionTouchesSolid(document_, faces_, edges_, vertexIndices_,
                                               solid))
                        pressed = solid;
                }
            } else if (hoveredKind_ == SelectionKind::Instance &&
                     std::find(instanceIds_.begin(), instanceIds_.end(), hoveredInstance_) ==
                         instanceIds_.end())
                setSelection({}, {}, {}, {}, {hoveredInstance_});

            if (!pressed.empty() &&
                !std::all_of(pressed.begin(), pressed.end(), [this](int face) {
                    return std::find(faces_.begin(), faces_.end(), face) != faces_.end();
                }))
                setSelection(pressed, {}, {});
        }

        if (faces_.empty() && edges_.empty() && vertexIndices_.empty() &&
            segmentIndices_.empty() && instanceIds_.empty()) {
            if (hoveredKind_ == SelectionKind::Face)
                setSelection(pickedMoveFaces(document_, hoveredFace_), {}, {});
            else if (hoveredKind_ == SelectionKind::Edge) {
                const std::vector<int> members =
                    pickedMoveFacesForEdge(document_, hoveredEdge_);
                if (members.empty())
                    setSelection({}, curveEdgeRun(document_.mesh(), hoveredEdge_), {});
                else
                    setSelection(members, {}, {});
            } else if (hoveredKind_ == SelectionKind::Vertex) {
                const std::vector<int> members =
                    pickedMoveFacesForVertex(document_, hoveredVertex_);
                if (members.empty())
                    setSelection({}, {}, {hoveredVertex_});
                else
                    setSelection(members, {}, {});
            } else if (hoveredKind_ == SelectionKind::Segment)
                setSelection({}, {}, {}, {hoveredSegment_});
            else if (hoveredKind_ == SelectionKind::Instance)
                setSelection({}, {}, {}, {}, {hoveredInstance_});
            else
                return false;
        }
        if (movingVertexIndices_.empty() && segmentIndices_.empty() && instanceIds_.empty())
            return false;
        pivot_ = cursor_;
        hasPivot_ = true;
        hasScreen_ = true;
        lastScreen_ = query.screen;
        angle_ = 0.0;
        clearArrayState();
        preview_.clear();
        return false;
    }

    if (std::abs(angle_) <= kGeometryEpsilon) return false;
    return applyAngle(angle_);
}

bool RotateTool::applyAngle(double radians)
{
    if (!hasPivot_ ||
        (movingVertexIndices_.empty() && segmentIndices_.empty() && instanceIds_.empty()) ||
        !std::isfinite(radians) || std::abs(radians) <= kGeometryEpsilon)
        return false;

    const bool wasCopy = copying();
    const Vec3 pivot = pivot_;
    const Vec3 axis = axis_;
    clearArrayState();
    bool changed = false;
    std::vector<int> copiedFaces;
    std::vector<int> copiedInstances;
    std::vector<int> copiedSegments;
    if (wasCopy) {
        if (!faces_.empty()) {
            changed = document_.copyFacesRotated(faces_, pivot, axis, radians);
            if (changed) copiedFaces = document_.selection().faces;
        }
        if (!instanceIds_.empty()) {
            const bool copied =
                document_.copyComponentInstancesRotated(instanceIds_, pivot, axis, radians);
            if (copied) {
                copiedInstances = document_.selection().instances;
                changed = true;
            }
        }
        std::vector<wb::Segment> lineSources;
        const wb::Mesh& mesh = document_.mesh();
        const auto onCopiedFace = [this, &mesh](int edgeIndex) {
            if (faces_.empty()) return false;
            const auto copied = [this](int face) {
                return face >= 0 &&
                       std::find(faces_.begin(), faces_.end(), face) != faces_.end();
            };
            const wb::HalfEdge& edge = mesh.halfEdges()[edgeIndex];
            if (copied(edge.face)) return true;
            return edge.twin >= 0 && copied(mesh.halfEdges()[edge.twin].face);
        };
        for (int edgeIndex : edges_) {
            if (edgeIndex < 0 || edgeIndex >= mesh.halfEdgeCount()) continue;
            // A box selection holds a face and its border edges together; the
            // rotated face brings its own edges, so do not also drop loose lines
            // over them.
            if (onCopiedFace(edgeIndex)) continue;
            const wb::HalfEdge& edge = mesh.halfEdges()[edgeIndex];
            if (edge.origin < 0 || edge.next < 0) continue;
            const int destination = mesh.halfEdges()[edge.next].origin;
            if (destination < 0) continue;
            lineSources.push_back(wb::Segment{mesh.vertices()[edge.origin].position,
                                              mesh.vertices()[destination].position});
        }
        for (int index : segmentIndices_) {
            if (index < 0 || index >= static_cast<int>(document_.looseEdges().size())) continue;
            lineSources.push_back(document_.looseEdges()[index]);
        }
        if (!lineSources.empty() &&
            document_.copySegmentsRotated(lineSources, pivot, axis, radians)) {
            copiedSegments = document_.selection().segments;
            changed = true;
        }
    } else if (!instanceIds_.empty()) {
        changed = document_.transformComponentInstances(instanceIds_,
                                                        rotationAbout(pivot, axis, radians));
    } else {
        changed = document_.rotateVertices(movingVertexIndices_, pivot, axis, radians,
                                           segmentIndices_);
    }
    hasPivot_ = false;
    hasScreen_ = false;
    angle_ = 0.0;
    preview_.clear();
    if (changed) {
        if (wasCopy) {
            setSelection(copiedFaces, {}, {}, copiedSegments, copiedInstances);
            if (!copiedFaces.empty() || !copiedInstances.empty() || !copiedSegments.empty()) {
                arrayFaces_ = copiedFaces;
                arrayInstances_ = copiedInstances;
                arraySegments_ = copiedSegments;
                arrayPivot_ = pivot;
                arrayAxis_ = axis;
                arrayStep_ = radians;
                arrayAvailable_ = true;
            }
        } else {
            setSelection(faces_, edges_, vertexIndices_, segmentIndices_, instanceIds_);
        }
    }
    return changed;
}

bool RotateTool::applyArray(int totalCount)
{
    if (!arrayAvailable_ || totalCount < 2 || totalCount > kMaxArrayCount) return false;
    std::vector<int> selectedFaces;
    std::vector<int> selectedInstances;
    std::vector<int> selectedSegments;
    bool changed = false;
    if (!arrayFaces_.empty() &&
        document_.arrayFacesRotated(arrayFaces_, arrayPivot_, arrayAxis_, arrayStep_, totalCount)) {
        selectedFaces = document_.selection().faces;
        changed = true;
    }
    if (!arrayInstances_.empty() &&
        document_.arrayComponentInstancesRotated(arrayInstances_, arrayPivot_, arrayAxis_,
                                                 arrayStep_, totalCount)) {
        selectedInstances = document_.selection().instances;
        changed = true;
    }
    if (!arraySegments_.empty() &&
        document_.arraySegmentsRotated(arraySegments_, arrayPivot_, arrayAxis_, arrayStep_,
                                       totalCount)) {
        selectedSegments = document_.selection().segments;
        changed = true;
    }
    if (!changed) return false;
    clearArrayState();
    setSelection(selectedFaces, {}, {}, selectedSegments, selectedInstances);
    return true;
}

bool RotateTool::previewArray(int totalCount)
{
    if (!arrayAvailable_ || totalCount < 2 || totalCount > kMaxArrayCount) {
        arrayPreviewCount_ = 0;
        updatePreview();
        return false;
    }
    arrayPreviewCount_ = totalCount;
    updatePreview();
    return true;
}

void RotateTool::clearArrayPreview()
{
    if (arrayPreviewCount_ == 0) return;
    arrayPreviewCount_ = 0;
    updatePreview();
}

bool RotateTool::previewAngle(double radians)
{
    if (!hasPivot_ || !std::isfinite(radians)) return false;
    angle_ = radians;
    updatePreview();
    return true;
}

Prompt RotateTool::prompt(Unit) const
{
    const std::size_t count =
        faces_.size() + edges_.size() + vertexIndices_.size() + segmentIndices_.size() +
        instanceIds_.size();
    if (!hasPivot_ && arrayAvailable_)
        return {"Array: type *N to repeat the last rotated copy (for example *5), or click a "
                "pivot to rotate"};
    if (count == 0 && !hasPivot_) return {"Rotate: select something, then click the pivot"};
    if (!hasPivot_)
        return copying() ? Prompt{"Rotate copy: click the pivot (an edge or face sets the axis)"}
                         : Prompt{"Rotate: click the pivot (an edge or face sets the axis)"};
    return copying()
               ? Prompt{"Rotate copy: %1 - click a point to set the angle, or type degrees",
                        nullptr, degreesText(angle_)}
               : Prompt{"Rotate: %1 - click a point to set the angle, or type degrees", nullptr,
                        degreesText(angle_)};
}

// ---------------------------------------------------------------------------
// Scale
// ---------------------------------------------------------------------------

void ScaleTool::activate()
{
    hasPivot_ = false;
    hasReference_ = false;
    hasScreen_ = false;
    referenceDistance_ = 0.0;
    factors_ = Vec3(1.0, 1.0, 1.0);
    hoveredFace_ = -1;
    hoveredEdge_ = -1;
    hoveredVertex_ = -1;
    hoveredInstance_ = -1;
    hoveredKind_ = SelectionKind::None;
    preview_.clear();
    boundary_.clear();
    faces_.clear();
    edges_.clear();
    vertexIndices_.clear();
    segmentIndices_.clear();
    instanceIds_.clear();
    movingVertexIndices_.clear();
    snap_ = SnapHit{};
    handleActive_ = false;
    handleAxis_ = -1;
    handleSpan_ = 0.0;
    refusal_ = ScaleRefusal::None;
}

void ScaleTool::setSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                             const std::vector<int>& vertices,
                             const std::vector<int>& segments,
                             const std::vector<int>& instances)
{
    faces_ = faces;
    edges_ = edges;
    vertexIndices_ = vertices;
    segmentIndices_ = segments;
    instanceIds_ = instances;
    movingVertexIndices_.clear();
    boundary_.clear();
    collectSelection(document_, faces_, edges_, vertexIndices_, segmentIndices_,
                     &movingVertexIndices_, &boundary_);
    if (!instanceIds_.empty()) appendInstanceBoundary(document_, instanceIds_, &boundary_);
    mirrorSelection(document_, faces_, edges_, vertexIndices_, {}, segmentIndices_,
                    instanceIds_);
    preview_.clear();
    handleActive_ = false;
    handleAxis_ = -1;
    handleSpan_ = 0.0;
}

void ScaleTool::resetTransformState()
{
    hasPivot_ = false;
    hasReference_ = false;
    hasScreen_ = false;
    referenceDistance_ = 0.0;
    factors_ = Vec3(1.0, 1.0, 1.0);
    preview_.clear();
    handleActive_ = false;
    handleAxis_ = -1;
    handleSpan_ = 0.0;
}

double ScaleTool::handleSpanFromBoundary(int axis) const
{
    if (axis < 0 || axis > 2) return 0.0;
    double span = 0.0;
    for (const Vec3& point : boundary_)
        span = std::max(span, std::abs(point[axis] - pivot_[axis]));
    if (span > kGeometryEpsilon) return span;
    for (int vertex : movingVertexIndices_) {
        if (vertex < 0 || vertex >= document_.mesh().vertexCount()) continue;
        span = std::max(
            span, std::abs(document_.mesh().vertices()[static_cast<std::size_t>(vertex)].position[axis] -
                           pivot_[axis]));
    }
    return span;
}

double ScaleTool::currentSize() const
{
    if (handleActive_ && handleAxis_ >= 0 && handleAxis_ <= 2) {
        const double span = handleSpan_ > kGeometryEpsilon ? handleSpan_
                                                           : handleSpanFromBoundary(handleAxis_);
        return span * std::abs(factors_[handleAxis_]);
    }
    if (hasReference_) return referenceDistance_ * std::abs(factors_.x);
    return 0.0;
}

bool ScaleTool::parseHandleTyped(const std::string& text, Unit unit, bool* isLength,
                                 double* value)
{
    const auto trim = [](const std::string& raw) {
        const std::size_t first = raw.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return std::string();
        const std::size_t last = raw.find_last_not_of(" \t\r\n");
        return raw.substr(first, last - first + 1);
    };
    const std::string trimmed = trim(text);
    if (trimmed.empty()) return false;

    if (trimmed.size() >= 2 && (trimmed.back() == 'x' || trimmed.back() == 'X')) {
        const std::string number = trim(trimmed.substr(0, trimmed.size() - 1));
        if (number.empty()) return false;
        char* end = nullptr;
        const double factor = std::strtod(number.c_str(), &end);
        if (end == number.c_str() || *end != '\0' || !std::isfinite(factor) ||
            std::abs(factor) <= kGeometryEpsilon)
            return false;
        if (isLength) *isLength = false;
        if (value) *value = factor;
        return true;
    }

    const std::vector<std::string> parts = splitMeasurement(trimmed);
    if (parts.size() != 1) return false;
    double metres = 0.0;
    if (!parseLength(parts.front(), unit, false, &metres) || metres <= kGeometryEpsilon)
        return false;
    if (isLength) *isLength = true;
    if (value) *value = metres;
    return true;
}

void ScaleTool::hover(const InferQuery& query)
{
    if (!query.camera || !query.mesh) return;

    InferQuery local = query;
    local.anchor = nullptr;
    local.allowAxis = false;
    SnapHit hit = infer(local);
    if (hasPivot_) hit = planeFallback(local, cameraPlaneAt(local, pivot_), hit);
    if (!hit.valid) return;
    // A point not on geometry or a face lies on the grid; quantising its ground
    // coordinates to the grid step gives the same whole-cell snap the handles get.
    if (hit.kind == SnapKind::None && gridStep_ > kGeometryEpsilon) {
        hit.point.x = std::round(hit.point.x / gridStep_) * gridStep_;
        hit.point.y = std::round(hit.point.y / gridStep_) * gridStep_;
    }
    snap_ = hit;
    cursor_ = hit.point;

    if (!hasPivot_) {
        hoveredVertex_ = pickVisibleVertex(query, query.tolerancePixels);
        hoveredEdge_ = hoveredVertex_ < 0 ? pickVisibleEdge(query, query.tolerancePixels) : -1;
        hoveredSegment_ = hoveredEdge_ < 0 && query.segments
                              ? pickSegment(*query.segments, *query.camera, query.screen,
                                            query.tolerancePixels)
                              : -1;
        if (hoveredSegment_ >= 0 && !query.seeThrough &&
            hiddenBehindFaces(*query.mesh, *query.camera,
                              closestPointOnSegment((*query.segments)[hoveredSegment_],
                                                    *query.camera, query.screen)))
            hoveredSegment_ = -1;
        hoveredFace_ = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
        hoveredInstance_ = -1;
        hoveredKind_ = hoveredVertex_ >= 0      ? SelectionKind::Vertex
                       : hoveredEdge_ >= 0      ? SelectionKind::Edge
                       : hoveredSegment_ >= 0   ? SelectionKind::Segment
                       : hoveredFace_ >= 0      ? SelectionKind::Face
                                                : SelectionKind::None;
        if (document_.activeComponent() < 0) {
            const InstancePick instance =
                pickComponentInstance(document_, *query.mesh, *query.camera, query.screen,
                                      hoveredFace_);
            if (instance.instanceId >= 0) {
                hoveredFace_ = -1;
                hoveredEdge_ = -1;
                hoveredVertex_ = -1;
                hoveredSegment_ = -1;
                hoveredInstance_ = instance.instanceId;
                hoveredKind_ = SelectionKind::Instance;
                cursor_ = instance.point;
            }
        }
        return;
    }

    if (hasScreen_ && glm::distance(query.screen, lastScreen_) <= 1e-9) return;
    lastScreen_ = query.screen;
    hasScreen_ = true;

    if (hasReference_) {
        const double distance = glm::distance(cursor_, pivot_);
        if (referenceDistance_ > kGeometryEpsilon) {
            const double factor = std::max(distance / referenceDistance_, kGeometryEpsilon);
            factors_ = Vec3(factor, factor, factor);
        }
        updatePreview();
    }
}

void ScaleTool::updatePreview()
{
    preview_.clear();
    if (!hasPivot_ || boundary_.empty()) return;

    for (std::size_t i = 0; i + 1 < boundary_.size(); i += 2) {
        preview_.push_back(pivot_ + (boundary_[i] - pivot_) * factors_);
        preview_.push_back(pivot_ + (boundary_[i + 1] - pivot_) * factors_);
    }
}

bool ScaleTool::click(const InferQuery& query)
{
    refusal_ = ScaleRefusal::None;
    hover(query);

    if (!hasPivot_) {
        const bool hasSelection = !faces_.empty() || !edges_.empty() ||
                                  !vertexIndices_.empty() || !segmentIndices_.empty() ||
                                  !instanceIds_.empty();
        // Pressing a component that is not the one being transformed picks it
        // up instead, the same way Move does, so a run of them can be turned
        // or scaled without returning to the pointer tool.
        if (hasSelection) {
            std::vector<int> pressed;
            if (hoveredKind_ == SelectionKind::Face &&
                !faceIsInOpenComponent(document_, hoveredFace_)) {
                pressed = document_.groupFacesForFace(hoveredFace_);
                if (pressed.empty()) {
                    const std::vector<int> solid =
                        ungroupedBoardFacesAt(document_, hoveredFace_);
                    if (!solid.empty() &&
                        !selectionTouchesSolid(document_, faces_, edges_, vertexIndices_,
                                               solid))
                        pressed = solid;
                }
            } else if (hoveredKind_ == SelectionKind::Edge) {
                pressed = pickedGroupFacesForEdge(document_, hoveredEdge_);
                if (pressed.empty() && hoveredEdge_ >= 0 &&
                    hoveredEdge_ < document_.mesh().halfEdgeCount()) {
                    const std::vector<int> solid = ungroupedBoardFacesAt(
                        document_, document_.mesh().halfEdges()[hoveredEdge_].face);
                    if (!solid.empty() &&
                        !selectionTouchesSolid(document_, faces_, edges_, vertexIndices_,
                                               solid))
                        pressed = solid;
                }
            } else if (hoveredKind_ == SelectionKind::Vertex) {
                pressed = pickedGroupFacesForVertex(document_, hoveredVertex_);
                if (pressed.empty()) {
                    const std::vector<int> solid =
                        pickedMoveFacesForVertex(document_, hoveredVertex_);
                    if (!solid.empty() &&
                        !selectionTouchesSolid(document_, faces_, edges_, vertexIndices_,
                                               solid))
                        pressed = solid;
                }
            } else if (hoveredKind_ == SelectionKind::Instance &&
                     std::find(instanceIds_.begin(), instanceIds_.end(), hoveredInstance_) ==
                         instanceIds_.end())
                setSelection({}, {}, {}, {}, {hoveredInstance_});

            if (!pressed.empty() &&
                !std::all_of(pressed.begin(), pressed.end(), [this](int face) {
                    return std::find(faces_.begin(), faces_.end(), face) != faces_.end();
                }))
                setSelection(pressed, {}, {});
        }

        if (faces_.empty() && edges_.empty() && vertexIndices_.empty() &&
            segmentIndices_.empty() && instanceIds_.empty()) {
            if (hoveredKind_ == SelectionKind::Face)
                setSelection(pickedMoveFaces(document_, hoveredFace_), {}, {});
            else if (hoveredKind_ == SelectionKind::Edge) {
                const std::vector<int> members =
                    pickedMoveFacesForEdge(document_, hoveredEdge_);
                if (members.empty())
                    setSelection({}, curveEdgeRun(document_.mesh(), hoveredEdge_), {});
                else
                    setSelection(members, {}, {});
            } else if (hoveredKind_ == SelectionKind::Vertex) {
                const std::vector<int> members =
                    pickedMoveFacesForVertex(document_, hoveredVertex_);
                if (members.empty())
                    setSelection({}, {}, {hoveredVertex_});
                else
                    setSelection(members, {}, {});
            } else if (hoveredKind_ == SelectionKind::Segment)
                setSelection({}, {}, {}, {hoveredSegment_});
            else if (hoveredKind_ == SelectionKind::Instance)
                setSelection({}, {}, {}, {}, {hoveredInstance_});
            else
                return false;
        }
        if (movingVertexIndices_.empty() && segmentIndices_.empty() && instanceIds_.empty())
            return false;
        pivot_ = cursor_;
        hasPivot_ = true;
        hasScreen_ = true;
        lastScreen_ = query.screen;
        factors_ = Vec3(1.0, 1.0, 1.0);
        preview_.clear();
        return false;
    }

    if (!hasReference_) {
        referenceDistance_ = glm::distance(cursor_, pivot_);
        if (referenceDistance_ <= kGeometryEpsilon) return false;
        hasReference_ = true;
        hasScreen_ = true;
        lastScreen_ = query.screen;
        factors_ = Vec3(1.0, 1.0, 1.0);
        return false;
    }

    return applyFactors(factors_);
}

bool ScaleTool::applyFactor(double factor)
{
    return applyFactors(Vec3(factor, factor, factor));
}

bool ScaleTool::previewFactor(double factor)
{
    return previewFactors(Vec3(factor, factor, factor));
}

bool ScaleTool::applyFactors(const Vec3& factors)
{
    if (!hasPivot_ ||
        (movingVertexIndices_.empty() && segmentIndices_.empty() && instanceIds_.empty())) {
        refusal_ = ScaleRefusal::NoSelection;
        resetTransformState();
        return false;
    }
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(factors[axis]) ||
            std::abs(factors[axis]) <= kGeometryEpsilon) {
            refusal_ = ScaleRefusal::InvalidFactor;
            resetTransformState();
            return false;
        }
    }

    // A mirrored scale rebuilds the mesh, so half-edge indices can move. Keep
    // the selected edges by their stable ids rather than their old indices.
    std::vector<int> edgeIds;
    edgeIds.reserve(edges_.size());
    for (int edge : edges_) edgeIds.push_back(document_.mesh().edgeId(edge));

    bool changed = false;
    if (!instanceIds_.empty())
        changed = document_.transformComponentInstances(
            instanceIds_, scalingAbout(pivot_, factors));
    else
        changed = document_.scaleVertices(movingVertexIndices_, pivot_, factors,
                                          segmentIndices_);
    if (!changed) {
        const bool identity = std::abs(factors.x - 1.0) <= kGeometryEpsilon &&
                              std::abs(factors.y - 1.0) <= kGeometryEpsilon &&
                              std::abs(factors.z - 1.0) <= kGeometryEpsilon;
        refusal_ = identity ? ScaleRefusal::NoChange : ScaleRefusal::NonPlanar;
        resetTransformState();
        return false;
    }
    resetTransformState();
    if (!instanceIds_.empty()) {
        setSelection(faces_, edges_, vertexIndices_, segmentIndices_, instanceIds_);
    } else {
        std::vector<int> edges;
        for (int id : edgeIds) {
            const int edge = document_.mesh().halfEdgeByEdgeId(id);
            if (edge >= 0) edges.push_back(edge);
        }
        setSelection(faces_, edges, vertexIndices_, segmentIndices_);
    }
    return true;
}

bool ScaleTool::previewFactors(const Vec3& factors)
{
    if (!hasPivot_) return false;
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(factors[axis]) ||
            std::abs(factors[axis]) <= kGeometryEpsilon)
            return false;
    }
    refusal_ = ScaleRefusal::None;
    factors_ = factors;
    updatePreview();
    return true;
}

bool ScaleTool::beginHandle(const Vec3& pivot, int axis, double span)
{
    if (movingVertexIndices_.empty() && segmentIndices_.empty() && instanceIds_.empty())
        return false;
    pivot_ = pivot;
    hasPivot_ = true;
    hasReference_ = false;
    hasScreen_ = false;
    referenceDistance_ = 0.0;
    factors_ = Vec3(1.0, 1.0, 1.0);
    refusal_ = ScaleRefusal::None;
    handleActive_ = true;
    handleAxis_ = axis >= 0 && axis <= 2 ? axis : -1;
    handleSpan_ = span > kGeometryEpsilon
                      ? span
                      : (handleAxis_ >= 0 ? handleSpanFromBoundary(handleAxis_) : 0.0);
    updatePreview();
    return true;
}

bool ScaleTool::previewHandleFactor(int axis, double factor)
{
    if (axis < 0 || axis > 2 || !hasPivot_) return false;
    handleActive_ = true;
    handleAxis_ = axis;
    if (handleSpan_ <= kGeometryEpsilon) handleSpan_ = handleSpanFromBoundary(axis);
    Vec3 factors(1.0);
    factors[axis] = factor;
    return previewFactors(factors);
}

bool ScaleTool::previewHandleLength(double targetLength)
{
    if (!handleActive_ || handleAxis_ < 0 || handleAxis_ > 2 || !hasPivot_) return false;
    if (!std::isfinite(targetLength) || targetLength <= kGeometryEpsilon) return false;
    const double span = handleSpan_ > kGeometryEpsilon ? handleSpan_
                                                       : handleSpanFromBoundary(handleAxis_);
    if (span <= kGeometryEpsilon) {
        refusal_ = ScaleRefusal::NoAxis;
        return false;
    }
    handleSpan_ = span;
    Vec3 factors(1.0);
    factors[handleAxis_] = targetLength / span;
    return previewFactors(factors);
}

bool ScaleTool::commitHandle()
{
    if (!hasPivot_) return false;
    const bool changed = applyFactors(factors_);
    handleActive_ = false;
    return changed;
}

bool ScaleTool::applyHandleLength(double targetLength)
{
    if (!previewHandleLength(targetLength)) {
        if (refusal_ == ScaleRefusal::None) refusal_ = ScaleRefusal::InvalidFactor;
        resetTransformState();
        return false;
    }
    return commitHandle();
}

Prompt ScaleTool::prompt(Unit unit) const
{
    if (refusal_ != ScaleRefusal::None) {
        Prompt refused;
        refused.alert = true;
        switch (refusal_) {
        case ScaleRefusal::NoSelection:
            refused.text = "Scale refused: select something to scale first.";
            break;
        case ScaleRefusal::InvalidFactor:
            refused.text = "Scale refused: a factor must be finite and not zero.";
            break;
        case ScaleRefusal::NoChange:
            refused.text = "Scale refused: that scale would not change the size.";
            break;
        case ScaleRefusal::NonPlanar:
            refused.text = "Scale refused: that scale would bend a face out of its plane. "
                           "Scale along the face's own axes or uniformly.";
            break;
        case ScaleRefusal::NoAxis:
            refused.text = "Scale refused: the handle has no length along that axis.";
            break;
        case ScaleRefusal::None:
            break;
        }
        return refused;
    }
    const std::size_t count =
        faces_.size() + edges_.size() + vertexIndices_.size() + segmentIndices_.size() +
        instanceIds_.size();
    if (count == 0 && !hasPivot_) return {"Scale: select something, then click the pivot"};
    // The axis handles are on screen as soon as there is a selection, so the
    // prompt points at both ways in rather than only the click-pivot flow.
    if (!hasPivot_) return {"Scale: click the pivot point, or drag a coloured handle"};
    if (handleActive_ && handleAxis_ >= 0 && handleAxis_ <= 2) {
        Prompt sizing;
        sizing.text =
            "Scale %1: %2 (%3x) — drag, or type a target size like 900 mm or a factor like 1.5x";
        sizing.name = handleAxis_ == 0 ? "X" : (handleAxis_ == 1 ? "Y" : "Z");
        sizing.first = formatLength(currentSize(), unit);
        sizing.second = formatNumber(std::abs(factors_[handleAxis_]), Unit::Meter);
        return sizing;
    }
    if (!hasReference_)
        return {"Scale: click a reference point to set the original size, or type a factor"};
    Prompt sizing;
    sizing.text = "Scale: %1x, size %2 — click a point to set the size, or type a factor "
                  "(x,y,z for per-axis)";
    sizing.first = formatNumber(factors_.x, Unit::Meter);
    sizing.second = formatLength(currentSize(), unit);
    return sizing;
}

// ---------------------------------------------------------------------------
// Tape Measure
// ---------------------------------------------------------------------------

void TapeMeasureTool::activate()
{
    hasStart_ = false;
    hasSpan_ = false;
    measured_ = 0.0;
    snap_ = SnapHit{};
    placementPlane_ = ShapePlane{};
    dimensionOffset_ = Vec3(0.0);
    dimensionPlaceable_ = false;
    preview_.clear();
}

void TapeMeasureTool::hover(const InferQuery& query)
{
    preview_.clear();

    if (hasSpan_) {
        // The span is settled; the cursor now pulls the dimension line away from
        // it. Only the part of the move across the span counts, so the line stays
        // parallel to what it measures however far along the span the cursor is.
        const Vec3 middle = (spanStart_ + spanEnd_) * 0.5;
        snap_ = dimensionCursor(query, middle);
        if (!snap_.valid) {
            dimensionOffset_ = Vec3(0.0);
            dimensionPlaceable_ = false;
            return;
        }

        const double pixels = query.camera ? query.camera->worldPerPixelAt(middle) : 0.0;
        dimensionOffset_ = liftAcrossSpan(spanStart_, spanEnd_, snap_.point, pixels,
                                          &dimensionPlaceable_);

        if (dimensionPlaceable_) {
            // Paired like every tool preview: the two extension lines and the
            // dimension line between them.
            preview_.push_back(spanStart_);
            preview_.push_back(spanStart_ + dimensionOffset_);
            preview_.push_back(spanEnd_);
            preview_.push_back(spanEnd_ + dimensionOffset_);
            preview_.push_back(spanStart_ + dimensionOffset_);
            preview_.push_back(spanEnd_ + dimensionOffset_);
        }
        return;
    }

    InferQuery local = query;
    local.anchor = hasStart_ ? &start_ : nullptr;
    snap_ = infer(local);
    if (hasStart_) snap_ = planeFallback(local, placementPlane_, snap_);

    if (hasStart_ && snap_.valid) {
        preview_.push_back(start_);
        preview_.push_back(snap_.point);
    }
}

bool TapeMeasureTool::click(const InferQuery& query)
{
    hover(query);
    if (!snap_.valid) return false;

    if (hasSpan_) {
        if (dimensionPlaceable_) {
            const bool changed = document_.addDimension(spanStart_, spanEnd_, dimensionOffset_);
            hasSpan_ = false;
            dimensionOffset_ = Vec3(0.0);
            dimensionPlaceable_ = false;
            preview_.clear();
            return changed;
        }
        // Back on the line there is nothing to lift, so the click is the start
        // of the next measurement instead of being swallowed by the pending
        // dimension.
        hasSpan_ = false;
        dimensionOffset_ = Vec3(0.0);
        measured_ = 0.0;
        start_ = snap_.point;
        placementPlane_ = planeAt(query, snap_);
        hasStart_ = true;
        return false;
    }

    if (!hasStart_) {
        start_ = snap_.point;
        placementPlane_ = planeAt(query, snap_);
        hasStart_ = true;
        return false;
    }

    const double distance = glm::distance(start_, snap_.point);
    if (distance <= kWeldTolerance) return false;

    const Vec3 end = snap_.point;
    const bool changed = document_.addGuide(start_, end);
    measured_ = distance;
    // Ctrl asks for the measurement to be kept: the span stays held so the next
    // move can pull a dimension out of it. Without it the tool measures and
    // resets, exactly as it did before dimensions existed.
    hasSpan_ = keepDimension_;
    if (hasSpan_) {
        spanStart_ = start_;
        spanEnd_ = end;
        dimensionOffset_ = Vec3(0.0);
        dimensionPlaceable_ = false;
    }
    hasStart_ = false;
    placementPlane_ = ShapePlane{};
    preview_.clear();
    return changed;
}

Prompt TapeMeasureTool::prompt(Unit unit) const
{
    if (hasStart_)
        return {"Tape Measure: %1 - click the end point to leave a guide", nullptr,
                formatLength(distance(), unit)};
    if (hasSpan_ && dimensionPlaceable_)
        return {"Tape Measure: %1 - click to place the dimension, Esc for the guide only",
                nullptr, formatLength(measured_, unit)};
    if (hasSpan_)
        return {"Tape Measure: %1 - move off the line to place the dimension, or click to "
                "measure again",
                nullptr, formatLength(measured_, unit)};
    if (measured_ > kGeometryEpsilon)
        return {"Tape Measure: %1 - click the next start point", nullptr,
                formatLength(measured_, unit)};
    return {"Tape Measure: click the start point"};
}

// ---------------------------------------------------------------------------
// Editing a placed dimension
// ---------------------------------------------------------------------------

bool DimensionEditTool::begin(int index, Part part)
{
    cancel();
    if (index < 0 || index >= static_cast<int>(document_.dimensions().size())) return false;
    if (part == Part::None) return false;

    index_ = index;
    part_ = part;
    candidate_ = document_.dimensions()[index];
    active_ = true;
    return true;
}

void DimensionEditTool::cancel()
{
    index_ = -1;
    part_ = Part::None;
    active_ = false;
    candidate_ = Dimension{};
}

bool DimensionEditTool::hover(const InferQuery& query)
{
    if (!active_ || !query.camera) return false;
    const Dimension before = candidate_;

    if (part_ == Part::Line) {
        // The line is pulled by the cursor across the span, the same rule the
        // tape measure uses when it first places one.
        const Vec3 middle = (candidate_.a + candidate_.b) * 0.5;
        const SnapHit hit = dimensionCursor(query, middle);
        if (!hit.valid) return false;
        bool enough = false;
        const Vec3 lift = liftAcrossSpan(candidate_.a, candidate_.b, hit.point,
                                         query.camera->worldPerPixelAt(middle), &enough);
        if (enough) candidate_.offset = lift;
    } else {
        // An end only moves onto real geometry or the ground, so a dimension
        // cannot be let go of something by clicking empty space.
        const SnapHit hit = infer(query);
        if (!hit.valid) return false;

        const Vec3 oldSpan = candidate_.b - candidate_.a;
        const double oldLength = glm::length(oldSpan);
        if (part_ == Part::AnchorA)
            candidate_.a = hit.point;
        else
            candidate_.b = hit.point;
        if (glm::distance(candidate_.a, candidate_.b) <= kWeldTolerance) {
            candidate_ = before;
            return false;
        }

        // Keep the clearance and the side: the lift's part along the new span
        // would tilt the line off parallel, so only its part across survives,
        // scaled back to the distance it had before.
        const Vec3 span = candidate_.b - candidate_.a;
        const Vec3 unit = span / glm::length(span);
        Vec3 lift = candidate_.offset;
        lift -= unit * glm::dot(lift, unit);
        const double across = glm::length(lift);
        if (across > kGeometryEpsilon) {
            const Vec3 oldUnit = oldLength > kGeometryEpsilon ? oldSpan / oldLength : Vec3(0.0);
            const double clearance = glm::length(candidate_.offset -
                                                 oldUnit * glm::dot(candidate_.offset, oldUnit));
            // A dimension placed with no clearance has none to keep; the lift
            // itself is already across the new span, so it is left alone.
            candidate_.offset = clearance > kGeometryEpsilon ? lift * (clearance / across) : lift;
        }
    }

    return glm::distance(before.a, candidate_.a) > kGeometryEpsilon ||
           glm::distance(before.b, candidate_.b) > kGeometryEpsilon ||
           glm::distance(before.offset, candidate_.offset) > kGeometryEpsilon;
}

bool DimensionEditTool::commit()
{
    if (!active_) return false;
    const int index = index_;
    const Dimension dimension = candidate_;
    cancel();
    return document_.setDimension(index, dimension);
}

// ---------------------------------------------------------------------------
// Protractor
// ---------------------------------------------------------------------------

void ProtractorTool::activate()
{
    hasPivot_ = false;
    hasBase_ = false;
    directionValid_ = false;
    measured_ = 0.0;
    baseRadius_ = 0.0;
    snap_ = SnapHit{};
    plane_ = ShapePlane{};
    preview_.clear();
}

bool ProtractorTool::directionTo(const Vec3& point, Vec3* direction) const
{
    Vec3 relative = point - pivot_;
    // The angle is a projection onto the measuring plane, so a point snapped
    // off that plane still gives the angle its edge makes in the plane. This is
    // what lets the second edge be picked on the geometry behind the face.
    relative -= plane_.normal * glm::dot(relative, plane_.normal);
    const double length = glm::length(relative);
    if (length <= kGeometryEpsilon) return false;
    *direction = relative / length;
    return true;
}

double ProtractorTool::angle() const
{
    if (!hasBase_ || !directionValid_) return 0.0;
    const double dot = glm::clamp(glm::dot(baseDirection_, cursorDirection_), -1.0, 1.0);
    return std::acos(dot);
}

void ProtractorTool::hover(const InferQuery& query)
{
    InferQuery local = query;
    SnapHit hit = infer(local);
    if (hasPivot_) {
        // Only a fallback is moved onto the plane; a corner or edge the cursor
        // actually snapped to stays where the geometry is.
        hit = planeFallback(local, plane_, hit);
    }
    snap_ = hit;

    directionValid_ = false;
    if (hasPivot_ && snap_.valid)
        directionValid_ = directionTo(snap_.point, &cursorDirection_);

    updatePreview();
}

bool ProtractorTool::click(const InferQuery& query)
{
    hover(query);
    if (!snap_.valid) return false;

    if (!hasPivot_) {
        pivot_ = snap_.point;
        plane_ = planeAt(query, snap_);
        plane_.origin = pivot_;
        hasPivot_ = true;
        hasBase_ = false;
        directionValid_ = false;
        preview_.clear();
        return false;
    }

    Vec3 direction(0.0);
    if (!directionTo(snap_.point, &direction)) return false;

    if (!hasBase_) {
        basePoint_ = snap_.point;
        baseDirection_ = direction;
        baseRadius_ = glm::length(glm::dot(snap_.point - pivot_, direction) * direction);
        hasBase_ = true;
        cursorDirection_ = direction;
        directionValid_ = true;
        updatePreview();
        return false;
    }

    if (!directionValid_) return false;

    // The reading is kept and the second edge stays on the canvas as a dashed
    // guide through the corner, so the next line or rectangle can be drawn
    // against it. A guide, not an edge: it snaps (On Guide) but never cuts or
    // push/pulls. One undo step.
    const Vec3 end = pivot_ + cursorDirection_ * baseRadius_;
    measured_ = angle();
    const bool changed = document_.addGuide(pivot_, end, true);

    // The corner is dropped so the next angle starts from a fresh click.
    hasPivot_ = false;
    hasBase_ = false;
    directionValid_ = false;
    baseRadius_ = 0.0;
    preview_.clear();
    return changed;
}

void ProtractorTool::updatePreview()
{
    preview_.clear();
    if (!hasBase_ || !directionValid_ || baseRadius_ <= kGeometryEpsilon) return;

    const Vec3 first = pivot_ + baseDirection_ * baseRadius_;
    const Vec3 second = pivot_ + cursorDirection_ * baseRadius_;
    preview_.push_back(pivot_);
    preview_.push_back(first);
    preview_.push_back(pivot_);
    preview_.push_back(second);

    // Arc the short way round, in the measuring plane, from the first edge to
    // the second. The sign comes from which side of the first direction the
    // cursor lies on, so the arc follows the pointer instead of always taking
    // the same half turn.
    const Vec3 side = glm::cross(plane_.normal, baseDirection_);
    const double sweep = std::atan2(glm::dot(cursorDirection_, side),
                                    glm::dot(cursorDirection_, baseDirection_));
    constexpr int kArcSegments = 24;
    Vec3 previous = first;
    for (int i = 1; i <= kArcSegments; ++i) {
        const double t = sweep * static_cast<double>(i) / kArcSegments;
        const Vec3 point =
            pivot_ + (baseDirection_ * std::cos(t) + side * std::sin(t)) * baseRadius_;
        preview_.push_back(previous);
        preview_.push_back(point);
        previous = point;
    }
}

Prompt ProtractorTool::prompt(Unit) const
{
    if (!hasPivot_ && measured_ > kGeometryEpsilon)
        return {"Protractor: %1 - click the corner to measure another angle", nullptr,
                degreesText(measured_)};
    if (!hasPivot_) return {"Protractor: click the corner of the angle"};
    if (!hasBase_) return {"Protractor: click a point along the first edge"};
    return {"Protractor: %1 - move to read the angle, then click to leave a guide", nullptr,
            degreesText(angle())};
}

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------

void TextTool::activate()
{
    clearPending();
    snap_ = SnapHit{};
}

void TextTool::hover(const InferQuery& query)
{
    if (!hasAnchor_) {
        snap_ = infer(query);
        return;
    }
    const ShapePlane placementPlane = cameraPlaneAt(query, anchor_);
    snap_ = planeSnap(query, placementPlane, &anchor_);
}

bool TextTool::click(const InferQuery& query)
{
    hover(query);
    if (!snap_.valid) return false;

    if (!hasAnchor_) {
        anchor_ = snap_.point;
        lineEnd_ = anchor_;
        hasAnchor_ = true;
        return false;
    }

    // The second click ends the line. Landing back on the point is allowed and
    // makes a label with no leader, the same as typing into the measurements box.
    if (glm::distance(snap_.point, anchor_) > kWeldTolerance) {
        lineEnd_ = snap_.point;
        hasLine_ = true;
    } else {
        lineEnd_ = anchor_;
        hasLine_ = false;
    }
    return false;
}

void TextTool::clearPending()
{
    hasAnchor_ = false;
    hasLine_ = false;
}

bool TextTool::setText(const std::string& text)
{
    if (!hasAnchor_ || text.empty()) return false;

    // The line is part of the label, not just the gesture: it is stored as the
    // leader so the text keeps its distance from the point it describes.
    const bool changed =
        hasLine_ ? document_.addText(anchor_, lineEnd_, text) : document_.addText(anchor_, text);
    clearPending();
    return changed;
}

Prompt TextTool::prompt() const
{
    if (!hasAnchor_) return {"Text: click the point to label"};
    if (!hasLine_) return {"Text: click where the label goes"};
    return {"Text: type the label and press Enter"};
}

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

// ---------------------------------------------------------------------------
// Board
// ---------------------------------------------------------------------------

const char* boardPresetName(BoardPreset preset)
{
    switch (preset) {
        case BoardPreset::OneByTwo: return "1x2";
        case BoardPreset::OneByThree: return "1x3";
        case BoardPreset::OneByFour: return "1x4";
        case BoardPreset::OneBySix: return "1x6";
        case BoardPreset::TwoByTwo: return "2x2";
        case BoardPreset::TwoByThree: return "2x3";
        case BoardPreset::TwoByFour: return "2x4";
        case BoardPreset::TwoBySix: return "2x6";
        case BoardPreset::FourByFour: return "4x4";
        case BoardPreset::Plywood12: return "Plywood 12";
        case BoardPreset::Plywood18: return "Plywood 18";
        case BoardPreset::Plywood25: return "Plywood 25";
    }
    return "2x4";
}

double boardPresetThickness(BoardPreset preset)
{
    switch (preset) {
        case BoardPreset::OneByTwo:
        case BoardPreset::OneByThree:
        case BoardPreset::OneByFour:
        case BoardPreset::OneBySix: return 0.019;
        case BoardPreset::TwoByTwo:
        case BoardPreset::TwoByThree:
        case BoardPreset::TwoByFour:
        case BoardPreset::TwoBySix: return 0.038;
        case BoardPreset::FourByFour: return 0.089;
        case BoardPreset::Plywood12: return 0.012;
        case BoardPreset::Plywood18: return 0.018;
        case BoardPreset::Plywood25: return 0.025;
    }
    return 0.038;
}

double boardPresetWidth(BoardPreset preset)
{
    switch (preset) {
        case BoardPreset::OneByTwo:
        case BoardPreset::TwoByTwo: return 0.038;
        case BoardPreset::OneByThree:
        case BoardPreset::TwoByThree: return 0.064;
        case BoardPreset::OneByFour:
        case BoardPreset::TwoByFour:
        case BoardPreset::FourByFour: return 0.089;
        case BoardPreset::OneBySix:
        case BoardPreset::TwoBySix: return 0.140;
        case BoardPreset::Plywood12:
        case BoardPreset::Plywood18:
        case BoardPreset::Plywood25: return 1.220;
    }
    return 0.089;
}

double boardPresetLength(BoardPreset preset)
{
    switch (preset) {
        case BoardPreset::Plywood12:
        case BoardPreset::Plywood18:
        case BoardPreset::Plywood25: return 2.440;
        default: return 0.0;
    }
}

void BoardTool::activate()
{
    hasPoint_ = false;
    snap_ = SnapHit{};
    preview_.clear();
}

void BoardTool::setPreset(BoardPreset preset)
{
    // A sheet preset carries its own length; going back to lumber restores the
    // 1.2 m default so a 2.44 m sheet length does not carry over.
    const double sheetLength = boardPresetLength(preset);
    if (sheetLength > 0.0)
        length_ = sheetLength;
    else if (boardPresetLength(preset_) > 0.0)
        length_ = 1.2;
    preset_ = preset;
    updatePreview();
}

void BoardTool::cyclePreset(int step)
{
    int index = static_cast<int>(preset_) + (step < 0 ? -1 : 1);
    index = (index % kBoardPresetCount + kBoardPresetCount) % kBoardPresetCount;
    setPreset(static_cast<BoardPreset>(index));
}

double BoardTool::thickness() const { return boardPresetThickness(preset_); }
double BoardTool::width() const { return boardPresetWidth(preset_); }

void BoardTool::hover(const InferQuery& query)
{
    if (!query.camera) {
        snap_ = SnapHit{};
        hasPoint_ = false;
        preview_.clear();
        return;
    }
    snap_ = infer(query);
    hasPoint_ = snap_.valid;
    if (hasPoint_) point_ = snap_.point;
    updatePreview();
}

bool BoardTool::click(const InferQuery& query)
{
    hover(query);
    if (!hasPoint_) return false;
    return place();
}

bool BoardTool::previewLength(double length)
{
    if (stockLengthSnap_) length = snapToNextStockLength(length);
    if (!(length > kWeldTolerance)) return false;
    length_ = length;
    updatePreview();
    return true;
}

bool BoardTool::applyLength(double length)
{
    if (!previewLength(length)) return false;
    if (!hasPoint_) return false;
    return place();
}

void BoardTool::updatePreview()
{
    preview_.clear();
    if (!hasPoint_) return;

    const double halfWidth = width() * 0.5;
    const Vec3 low(point_.x, point_.y - halfWidth, point_.z);
    const Vec3 high = low + Vec3(length_, width(), thickness());
    const Vec3 corners[8] = {
        low,
        Vec3(high.x, low.y, low.z),
        Vec3(high.x, high.y, low.z),
        Vec3(low.x, high.y, low.z),
        Vec3(low.x, low.y, high.z),
        Vec3(high.x, low.y, high.z),
        high,
        Vec3(low.x, high.y, high.z),
    };
    const int edges[12][2] = {
        {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
        {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7},
    };
    for (const auto& edge : edges) {
        preview_.push_back(corners[edge[0]]);
        preview_.push_back(corners[edge[1]]);
    }
}

bool BoardTool::place()
{
    const double halfWidth = width() * 0.5;
    const Vec3 origin(point_.x, point_.y - halfWidth, point_.z);
    const std::string name = std::string("Board ") + boardPresetName(preset_);
    if (document_.addBoard(origin, length_, thickness(), width(), name) < 0) return false;
    activate();
    return true;
}

Prompt BoardTool::prompt(Unit unit) const
{
    const std::string size =
        std::string(boardPresetName(preset_)) + " (" +
        formatLength(thickness(), unit) + " x " + formatLength(width(), unit) + ")";
    if (!hasPoint_)
        return {"Board %1, %2 long - move over the ground or a face to place, or type a length",
                nullptr, size, formatLength(length_, unit)};
    return {"Board %1, %2 long - click to place, type length, [ ] changes size", nullptr, size,
            formatLength(length_, unit)};
}

}  // namespace wb
