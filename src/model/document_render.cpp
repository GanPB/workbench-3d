#include "document_render.h"
#include "profile/Profile.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

#include "model/component_geometry.h"
#include "model/document.h"

namespace wb {
namespace {

/// Appends `count` floats from `source`, or `count` copies of `fill` when the
/// base mesh does not carry that channel. `source` may be the same vector as
/// `out`: every element is read by value before the append, so a reallocation
/// cannot invalidate what is being copied.
void appendFloats(std::vector<float>& out, const std::vector<float>& source,
                  std::size_t start, std::size_t count, float fill)
{
    if (source.size() >= start + count) {
        for (std::size_t i = 0; i < count; ++i) out.push_back(source[start + i]);
    } else {
        out.insert(out.end(), count, fill);
    }
}

/// Copies the per-vertex data of one base triangle to a transformed copy.
/// Colours and finishes are constant per face; finish sample points stay in
/// the definition's local space so every placement shows the same figure, while
/// the grain axis is rotated with the placement. The source triangle is read
/// from `out` itself (indices below the base triangle count), which saves a
/// full copy of the base render mesh.
void appendTransformedTriangle(RenderMesh& out, int triangle,
                               const InstanceTransform& transform, int face, int instanceId,
                               const Vec3& offset = Vec3(0.0))
{
    const std::size_t vertexStart = static_cast<std::size_t>(triangle) * 3;
    const std::size_t positionStart = vertexStart * 3;
    Vec3 corners[3];
    for (int corner = 0; corner < 3; ++corner) {
        const std::size_t p = positionStart + static_cast<std::size_t>(corner) * 3;
        const Vec3 local(out.trianglePositions[p], out.trianglePositions[p + 1],
                         out.trianglePositions[p + 2]);
        corners[corner] = transform.applyPoint(local) + offset;
        out.trianglePositions.push_back(corners[corner].x);
        out.trianglePositions.push_back(corners[corner].y);
        out.trianglePositions.push_back(corners[corner].z);
    }

    const Vec3 edgeA = corners[1] - corners[0];
    const Vec3 edgeB = corners[2] - corners[0];
    Vec3 normal = glm::cross(edgeA, edgeB);
    // A zero-area triangle (or a placement collapsed by a zero scale) has no
    // normal; normalize would hand the renderer NaNs.
    if (glm::length(normal) > 1e-12) normal = glm::normalize(normal);
    for (int corner = 0; corner < 3; ++corner) {
        out.triangleNormals.push_back(static_cast<float>(normal.x));
        out.triangleNormals.push_back(static_cast<float>(normal.y));
        out.triangleNormals.push_back(static_cast<float>(normal.z));
    }

    appendFloats(out.triangleColors, out.triangleColors, vertexStart * 4, 12, 1.0f);
    appendFloats(out.triangleFinishes, out.triangleFinishes, vertexStart, 3, 0.0f);

    if (!out.triangleFinishPoints.empty() &&
        out.triangleFinishPoints.size() >= positionStart + 9) {
        for (std::size_t i = 0; i < 9; ++i) {
            const float value = out.triangleFinishPoints[positionStart + i];
            out.triangleFinishPoints.push_back(value);
        }
    }

    if (!out.triangleFinishParams.empty() &&
        out.triangleFinishParams.size() >= vertexStart * 4 + 12) {
        const std::size_t start = vertexStart * 4;
        for (int corner = 0; corner < 3; ++corner) {
            const std::size_t p = start + static_cast<std::size_t>(corner) * 4;
            Vec3 axis = transform.applyDirection(
                Vec3(out.triangleFinishParams[p], out.triangleFinishParams[p + 1],
                     out.triangleFinishParams[p + 2]));
            if (glm::length(axis) > 1e-12) axis = glm::normalize(axis);
            const float param = out.triangleFinishParams[p + 3];
            out.triangleFinishParams.push_back(static_cast<float>(axis.x));
            out.triangleFinishParams.push_back(static_cast<float>(axis.y));
            out.triangleFinishParams.push_back(static_cast<float>(axis.z));
            out.triangleFinishParams.push_back(param);
        }
    }

    out.triangleFaces.push_back(face);
    out.triangleInstances.push_back(instanceId);
}

}  // namespace

RenderMesh renderDocument(const Document& document, int onlyComponent,
                          const std::vector<Vec3>* faceOffsets,
                          const std::map<int, Vec3>* instanceOffsets)
{
    WB_PROFILE_SCOPE("renderDocument");
    const Mesh& mesh = document.mesh();
    RenderMesh out = triangulate(mesh, document.faceGrainAxes());

    const auto faceOffset = [faceOffsets](int face) -> Vec3 {
        if (!faceOffsets || face < 0 || face >= static_cast<int>(faceOffsets->size()))
            return Vec3(0.0);
        return (*faceOffsets)[static_cast<std::size_t>(face)];
    };
    const auto instanceOffset = [instanceOffsets](int instanceId) -> Vec3 {
        if (!instanceOffsets || instanceId <= 0) return Vec3(0.0);
        const auto found = instanceOffsets->find(instanceId);
        return found == instanceOffsets->end() ? Vec3(0.0) : found->second;
    };

    const bool hasFaceOffsets =
        faceOffsets && faceOffsets->size() >= static_cast<std::size_t>(mesh.faceCount());
    const int baseTriangleCount = out.triangleCount();
    const std::size_t baseLineDoubles = out.linePositions.size();
    // The base geometry is moved only after the linked copies are built: a copy
    // reads its local positions from the base triangles, so moving them first
    // would shift every copy twice.
    const auto applyBaseOffsets = [&]() {
        if (!hasFaceOffsets) return;
        // Only the base triangles: the copies appended after them already
        // carry their own placement offset.
        for (int t = 0; t < baseTriangleCount; ++t) {
            const Vec3 offset = faceOffset(out.triangleFaces[static_cast<std::size_t>(t)]);
            if (offset.x == 0.0 && offset.y == 0.0 && offset.z == 0.0) continue;
            const std::size_t base = static_cast<std::size_t>(t) * 9;
            for (int corner = 0; corner < 3; ++corner) {
                const std::size_t p = base + static_cast<std::size_t>(corner) * 3;
                out.trianglePositions[p] += offset.x;
                out.trianglePositions[p + 1] += offset.y;
                out.trianglePositions[p + 2] += offset.z;
            }
        }
        // Rebuild the base edge lines with the same offsets. The list built so
        // far holds the base lines first, then any copy lines appended after
        // them, so the moved base lines go back in front of that tail.
        std::vector<double> baseLines;
        const auto& halfEdges = mesh.halfEdges();
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const HalfEdge& edge = halfEdges[static_cast<std::size_t>(h)];
            if (edge.twin >= 0 &&
                edge.origin > halfEdges[static_cast<std::size_t>(edge.twin)].origin)
                continue;
            if (edge.next < 0) continue;
            if (mesh.isEdgeSmooth(h)) continue;
            const Vec3 from = mesh.vertices()[static_cast<std::size_t>(edge.origin)].position +
                              faceOffset(edge.face);
            const Vec3 to =
                mesh.vertices()[static_cast<std::size_t>(halfEdges[static_cast<std::size_t>(edge.next)].origin)]
                    .position +
                faceOffset(edge.face);
            baseLines.insert(baseLines.end(),
                             {static_cast<float>(from.x), static_cast<float>(from.y),
                              static_cast<float>(from.z), static_cast<float>(to.x),
                              static_cast<float>(to.y), static_cast<float>(to.z)});
        }
        std::vector<double> rest;
        if (out.linePositions.size() > baseLineDoubles)
            rest.assign(out.linePositions.begin() + static_cast<std::ptrdiff_t>(baseLineDoubles),
                        out.linePositions.end());
        out.linePositions = std::move(baseLines);
        out.linePositions.insert(out.linePositions.end(), rest.begin(), rest.end());
    };

    if (onlyComponent >= 0) {
        // Hide Rest of Model: keep only the open definition's own base faces
        // and edges. Outer geometry, loose edges and every placement are left
        // out of the render mesh only; the document is untouched.
        const Component* component = nullptr;
        for (const Component& candidate : document.components()) {
            if (candidate.id == onlyComponent) {
                component = &candidate;
                break;
            }
        }
        std::vector<char> keepFace(static_cast<std::size_t>(mesh.faceCount()), 0);
        if (component) {
            for (int member : component->faceIds) {
                const int face = mesh.faceIndexById(member);
                if (face >= 0 && face < mesh.faceCount())
                    keepFace[static_cast<std::size_t>(face)] = 1;
            }
        }

        RenderMesh filtered;
        const int triangleCount = out.triangleCount();
        for (int t = 0; t < triangleCount; ++t) {
            const std::size_t index = static_cast<std::size_t>(t);
            const int face = out.triangleFaces[index];
            if (face < 0 || face >= static_cast<int>(keepFace.size()) ||
                !keepFace[static_cast<std::size_t>(face)])
                continue;
            const std::size_t v = index * 3;
            const std::size_t p = v * 3;
            filtered.trianglePositions.insert(filtered.trianglePositions.end(),
                                              out.trianglePositions.begin() +
                                                  static_cast<std::ptrdiff_t>(p),
                                              out.trianglePositions.begin() +
                                                  static_cast<std::ptrdiff_t>(p + 9));
            const auto copyFloats = [&](std::vector<float>& to, const std::vector<float>& from,
                                        std::size_t start, std::size_t count) {
                if (from.size() < start + count) return;
                to.insert(to.end(), from.begin() + static_cast<std::ptrdiff_t>(start),
                          from.begin() + static_cast<std::ptrdiff_t>(start + count));
            };
            copyFloats(filtered.triangleNormals, out.triangleNormals, v * 3, 9);
            copyFloats(filtered.triangleColors, out.triangleColors, v * 4, 12);
            copyFloats(filtered.triangleFinishes, out.triangleFinishes, v, 3);
            if (!out.triangleFinishPoints.empty())
                copyFloats(filtered.triangleFinishPoints, out.triangleFinishPoints, v * 3, 9);
            if (!out.triangleFinishParams.empty())
                copyFloats(filtered.triangleFinishParams, out.triangleFinishParams, v * 4, 12);
            filtered.triangleFaces.push_back(face);
        }

        std::set<std::pair<int, int>> emitted;
        const auto& halfEdges = mesh.halfEdges();
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const HalfEdge& edge = halfEdges[static_cast<std::size_t>(h)];
            if (edge.face < 0 || edge.face >= static_cast<int>(keepFace.size())) continue;
            if (!keepFace[static_cast<std::size_t>(edge.face)] || edge.next < 0) continue;
            if (mesh.isEdgeSmooth(h)) continue;
            const int a = edge.origin;
            const int b = halfEdges[static_cast<std::size_t>(edge.next)].origin;
            if (a < 0 || b < 0 || a >= mesh.vertexCount() || b >= mesh.vertexCount()) continue;
            const auto key = std::minmax(a, b);
            if (!emitted.insert({key.first, key.second}).second) continue;
            const Vec3& from = mesh.vertices()[static_cast<std::size_t>(a)].position;
            const Vec3& to = mesh.vertices()[static_cast<std::size_t>(b)].position;
            filtered.linePositions.insert(filtered.linePositions.end(),
                                          {from.x, from.y, from.z, to.x, to.y, to.z});
        }
        return filtered;
    }
    if (document.componentInstances().empty() || mesh.faceCount() == 0) {
        applyBaseOffsets();
        return out;
    }

    // Which face belongs to which component definition, and the definitions by
    // id. Built once per render so a model with many copies pays one pass over
    // the components, not one lookup per triangle.
    std::vector<int> faceComponent(static_cast<std::size_t>(mesh.faceCount()), -1);
    std::unordered_map<int, const Component*> componentsById;
    componentsById.reserve(document.components().size());
    for (const Component& component : document.components()) {
        componentsById.emplace(component.id, &component);
        for (int member : component.faceIds) {
            const int face = mesh.faceIndexById(member);
            if (face >= 0) faceComponent[static_cast<std::size_t>(face)] = component.id;
        }
    }

    const int baseTriangles = out.triangleCount();

    // Pre-index the definition geometry: each placement then walks only its own
    // triangles and edges instead of scanning the whole base mesh per copy.
    std::unordered_map<int, std::vector<int>> trianglesByComponent;
    for (int triangle = 0; triangle < baseTriangles; ++triangle) {
        const int face = out.triangleFaces[static_cast<std::size_t>(triangle)];
        if (face < 0 || face >= static_cast<int>(faceComponent.size())) continue;
        const int component = faceComponent[static_cast<std::size_t>(face)];
        if (component >= 0) trianglesByComponent[component].push_back(triangle);
    }

    // Deduplicate the drawn edges once per definition: a shared edge appears
    // once, and a softened edge stays hidden.
    struct ComponentEdge {
        int a = 0;
        int b = 0;
        int face = -1;
    };
    std::unordered_map<int, std::vector<ComponentEdge>> edgesByComponent;
    {
        std::unordered_map<int, std::set<std::pair<int, int>>> emitted;
        const auto& halfEdges = mesh.halfEdges();
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const HalfEdge& edge = halfEdges[static_cast<std::size_t>(h)];
            if (edge.face < 0 || edge.face >= static_cast<int>(faceComponent.size())) continue;
            const int component = faceComponent[static_cast<std::size_t>(edge.face)];
            if (component < 0 || edge.next < 0) continue;
            const int a = edge.origin;
            const int b = halfEdges[static_cast<std::size_t>(edge.next)].origin;
            if (a < 0 || b < 0 || a >= mesh.vertexCount() || b >= mesh.vertexCount()) continue;
            const auto key = std::minmax(a, b);
            if (!emitted[component].insert({key.first, key.second}).second) continue;
            if (mesh.isEdgeSmooth(h)) continue;
            edgesByComponent[component].push_back({key.first, key.second, edge.face});
        }
    }

    // Every explicit occurrence (top-level placements expanding their whole
    // nested tree, and each definition's non-base nested children) is drawn as
    // its own transformed copy. The base mesh already carries each definition's
    // own base body once, including nested base occurrences.
    struct Visit {
        int componentId = -1;
        int instanceId = -1;
        InstanceTransform world;
    };
    std::vector<Visit> visits;
    forEachRenderedComponentOccurrence(
        document,
        [&visits](const Component& component, int instanceId, const InstanceTransform& world) {
            visits.push_back(Visit{component.id, instanceId, world});
        });
    // A hidden placement is not drawn at all; hiding a top-level placement
    // removes its whole nested tree because its visits carry its own id.
    visits.erase(std::remove_if(visits.begin(), visits.end(),
                                [&document](const Visit& visit) {
                                    return document.isInstanceHidden(visit.instanceId);
                                }),
                 visits.end());

    // Count the copies first so every output buffer is reserved once instead of
    // reallocating its way through a long instance list.
    std::size_t addedTriangles = 0;
    std::size_t addedEdges = 0;
    for (const Visit& visit : visits) {
        const auto triangles = trianglesByComponent.find(visit.componentId);
        if (triangles != trianglesByComponent.end()) addedTriangles += triangles->second.size();
        const auto edges = edgesByComponent.find(visit.componentId);
        if (edges != edgesByComponent.end()) addedEdges += edges->second.size();
    }
    out.trianglePositions.reserve(out.trianglePositions.size() + addedTriangles * 9);
    out.triangleNormals.reserve(out.triangleNormals.size() + addedTriangles * 9);
    out.triangleColors.reserve(out.triangleColors.size() + addedTriangles * 12);
    out.triangleFinishes.reserve(out.triangleFinishes.size() + addedTriangles * 3);
    out.triangleFinishPoints.reserve(out.triangleFinishPoints.size() + addedTriangles * 9);
    out.triangleFinishParams.reserve(out.triangleFinishParams.size() + addedTriangles * 12);
    out.triangleFaces.reserve(out.triangleFaces.size() + addedTriangles);
    out.triangleInstances.reserve(static_cast<std::size_t>(baseTriangles) + addedTriangles);
    out.linePositions.reserve(out.linePositions.size() + addedEdges * 6);

    // The base triangles are the definition placement at identity, not a linked
    // instance, so their per-triangle instance id is 0.
    out.triangleInstances.assign(static_cast<std::size_t>(baseTriangles), 0);

    for (const Visit& visit : visits) {
        if (componentsById.find(visit.componentId) == componentsById.end()) continue;

        const Vec3 offset = instanceOffset(visit.instanceId);
        const auto triangles = trianglesByComponent.find(visit.componentId);
        if (triangles != trianglesByComponent.end()) {
            for (int triangle : triangles->second) {
                appendTransformedTriangle(
                    out, triangle, visit.world,
                    out.triangleFaces[static_cast<std::size_t>(triangle)], visit.instanceId,
                    offset);
            }
        }

        // Copy the definition's drawn edges too, transformed with the placement.
        const auto edges = edgesByComponent.find(visit.componentId);
        if (edges == edgesByComponent.end()) continue;
        for (const ComponentEdge& edge : edges->second) {
            const Vec3 from = visit.world.applyPoint(mesh.vertices()[edge.a].position) + offset;
            const Vec3 to = visit.world.applyPoint(mesh.vertices()[edge.b].position) + offset;
            out.linePositions.push_back(static_cast<float>(from.x));
            out.linePositions.push_back(static_cast<float>(from.y));
            out.linePositions.push_back(static_cast<float>(from.z));
            out.linePositions.push_back(static_cast<float>(to.x));
            out.linePositions.push_back(static_cast<float>(to.y));
            out.linePositions.push_back(static_cast<float>(to.z));
        }
    }
    applyBaseOffsets();
    return out;
}

}  // namespace wb
