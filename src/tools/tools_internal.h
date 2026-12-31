#pragma once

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
namespace detail {

inline constexpr double kTwoPi = 6.283185307179586476925286766559;


/// Closed loops of edges that only one face uses: the rims of openings. A rim is
/// the only geometry that says which plane an opening lies in, so a drawing
/// tool started on one can fill it — draw back a deleted wall, cap an open box.
/// A vertex with two free edges pinches, so those loops are skipped rather than
/// guessed at.
inline std::vector<std::vector<int>> openBoundaryCycles(const Mesh& mesh)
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
inline bool rimHas(const Mesh& mesh, const std::vector<int>& cycle, const SnapHit& hit)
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
inline double distanceToRim(const Mesh& mesh, const std::vector<int>& cycle, const Vec3& point)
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

inline std::vector<int> rimThrough(const Mesh& mesh, const Vec3& first, const Vec3& second)
{
    for (const std::vector<int>& cycle : openBoundaryCycles(mesh)) {
        if (distanceToRim(mesh, cycle, first) <= kRimClickTolerance &&
            distanceToRim(mesh, cycle, second) <= kRimClickTolerance)
            return cycle;
    }
    return {};
}

/// Whether a point in the rim's plane lies in the opening, its rim included.
inline bool insideRim(const Mesh& mesh, const std::vector<int>& cycle, const Vec3& normal,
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
inline bool rimPlaneAt(const InferQuery& query, const SnapHit& hit, int face, Vec3& normal,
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
inline bool pointInFacePlane(const Mesh& mesh, int face, const Vec3& point)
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
inline std::vector<int> facesMeetingHit(const Mesh& mesh, const SnapHit& hit)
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

inline int drawingFaceAt(const InferQuery& query, const SnapHit& hit)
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
inline ShapePlane planeAt(const InferQuery& query, const SnapHit& hit, int preferredFaceId = -1)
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
inline ShapePlane cameraPlaneAt(const InferQuery& query, const Vec3& origin)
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
inline ShapePlane axisPlaneAt(const Vec3& origin, const Vec3& axis)
{
    ShapePlane plane;
    plane.origin = origin;
    plane.normal = glm::normalize(axis);
    plane.valid = glm::length(plane.normal) > kGeometryEpsilon;
    return plane;
}

inline SnapHit rayPlaneHit(const InferQuery& query, const ShapePlane& plane)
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

inline SnapHit planeFallback(const InferQuery& query, const ShapePlane& plane, const SnapHit& hit)
{
    if (!plane.valid || !hit.valid || hit.kind != SnapKind::None || !query.camera) return hit;
    const SnapHit projected = rayPlaneHit(query, plane);
    return projected.valid ? projected : hit;
}

/// Where the cursor pulls a dimension line from: inference first, then the
/// plane facing the camera when nothing is under it. A level view with no
/// ground below the pointer can then still carry a dimension.
inline SnapHit dimensionCursor(const InferQuery& query, const Vec3& spanMiddle)
{
    SnapHit hit = infer(query);
    if (!hit.valid) hit = rayPlaneHit(query, cameraPlaneAt(query, spanMiddle));
    return hit;
}

/// The part of the cursor's move across the span `a`-`b`, which is what lifts a
/// dimension line clear of it. `enough` says the lift clears a few pixels, so a
/// line is never laid on top of the span it measures.
inline Vec3 liftAcrossSpan(const Vec3& a, const Vec3& b, const Vec3& point, double worldPerPixel,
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
inline SnapHit planeSnap(const InferQuery& query, const ShapePlane& plane, const Vec3* anchor)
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
inline void collectSelection(const Document& document, const std::vector<int>& faces,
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
inline void mirrorSelection(Document& document, const std::vector<int>& faces,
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
inline bool faceIsInOpenComponent(const Document& document, int face)
{
    return document.activeComponent() >= 0 &&
           document.componentIdForFace(face) == document.activeComponent();
}

/// The group or component a mesh edge belongs to, as current face indices, or
/// an empty list. Either face beside the edge may carry the membership, so both
/// are asked.
inline std::vector<int> groupFacesForEdge(const Document& document, int halfEdge)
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
inline std::vector<int> groupFacesForVertex(const Document& document, int vertex)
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
inline std::vector<int> pickedGroupFacesForEdge(const Document& document, int halfEdge)
{
    std::vector<int> members = groupFacesForEdge(document, halfEdge);
    if (!members.empty() && faceIsInOpenComponent(document, members.front())) return {};
    return members;
}

inline std::vector<int> pickedGroupFacesForVertex(const Document& document, int vertex)
{
    std::vector<int> members = groupFacesForVertex(document, vertex);
    if (!members.empty() && faceIsInOpenComponent(document, members.front())) return {};
    return members;
}

/// The faces of an ungrouped, untemplated closed board-like solid around
/// `face`, or an empty list when the face is not part of one. Clicking such a
/// piece with Move takes the whole board instead of dragging a single face
/// out of it. Inside an open component the face stays the edit target.
inline std::vector<int> ungroupedBoardFacesAt(const Document& document, int face)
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
inline std::vector<int> pickedMoveFaces(const Document& document, int face)
{
    if (faceIsInOpenComponent(document, face)) return {face};
    std::vector<int> members = document.groupFacesForFace(face);
    if (!members.empty()) return members;
    std::vector<int> solid = ungroupedBoardFacesAt(document, face);
    if (!solid.empty()) return solid;
    return {face};
}

inline std::vector<int> pickedMoveFacesForEdge(const Document& document, int halfEdge)
{
    std::vector<int> members = pickedGroupFacesForEdge(document, halfEdge);
    if (!members.empty()) return members;
    const Mesh& mesh = document.mesh();
    if (halfEdge < 0 || halfEdge >= mesh.halfEdgeCount()) return {};
    return ungroupedBoardFacesAt(document, mesh.halfEdges()[halfEdge].face);
}

inline std::vector<int> pickedMoveFacesForVertex(const Document& document, int vertex)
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
inline bool selectionTouchesSolid(const Document& document, const std::vector<int>& faces,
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
inline int pickVisibleEdge(const InferQuery& query, double tolerancePixels)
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
inline int pickVisibleVertex(const InferQuery& query, double tolerancePixels)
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

inline const Component* findComponentById(const Document& document, int componentId)
{
    for (const Component& component : document.components())
        if (component.id == componentId) return &component;
    return nullptr;
}

inline const ComponentInstance* findInstanceById(const Document& document, int instanceId)
{
    for (const ComponentInstance& instance : document.componentInstances())
        if (instance.id == instanceId) return &instance;
    return nullptr;
}

/// Adds the transformed outline of each named placement to `boundary`, as
/// paired endpoints, and optionally every transformed corner to `points`.
/// Nested component placements expand with their parent, so the outline is the
/// one the user sees rather than just the definition's own faces.
inline void appendInstanceBoundary(const Document& document, const std::vector<int>& instanceIds,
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

inline bool pointInScreenPolygon(const std::vector<glm::dvec2>& polygon, const glm::dvec2& point)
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

inline InstancePick pickComponentInstance(const Document& document, const Mesh& mesh,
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

inline InstanceTransform rotationAbout(const Vec3& pivot, const Vec3& axis, double radians)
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

inline InstanceTransform scalingAbout(const Vec3& pivot, const Vec3& factors)
{
    InstanceTransform result;
    result.matrix = {factors.x, 0.0, 0.0, pivot.x * (1.0 - factors.x),
                     0.0, factors.y, 0.0, pivot.y * (1.0 - factors.y),
                     0.0, 0.0, factors.z, pivot.z * (1.0 - factors.z)};
    return result;
}

/// The point marker nearest the cursor, or -1. Points are picked by their own
/// dot rather than through the mesh: they are not faces, edges or vertices.
inline int pickPointMarker(const Document& document, const InferQuery& query, double tolerancePixels)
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

inline constexpr double kRadiansToDegrees = 57.2957795130823208768;
inline constexpr double kDegreesToRadians = 0.01745329251994329577;

/// How close, in screen pixels, a push/pull has to come to a parallel face
/// before it snaps onto that face's plane.
inline constexpr double kPushPullSnapPixels = 6.0;

inline std::string degreesText(double radians)
{
    return formatNumber(radians * kRadiansToDegrees, Unit::Meter) + "°";
}

/// Rotation snaps to whole quarter turns only: 90, 180 and 270 degrees. Finer
/// steps than that made ordinary turning stutter, because the pointer was
/// pulled away from its own angle every few degrees.
inline constexpr double kRotateSnapDegrees = 90.0;

/// How close to a quarter turn, in degrees, the pointer has to be for the
/// rotation to take it.
inline constexpr double kRotateSnapDegreesTolerance = 4.0;

inline bool findRightAngleCorner(const Document& document, const Vec3& a, const Vec3& b,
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


/// Why a push/pull did nothing, in the same plain voice as the fillet reasons.
inline const char* pushPullRefusalText(PushPullRefusal refusal)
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

}  // namespace detail
}  // namespace wb
