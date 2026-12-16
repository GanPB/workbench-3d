#include "document_render.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>
#include <vector>

#include "model/document.h"

namespace wb {
namespace {

/// Copies the per-vertex data of one base triangle to a transformed copy.
/// Colours and finishes are constant per face; finish sample points stay in
/// the definition's local space so every placement shows the same figure, while
/// the grain axis is rotated with the placement.
void appendTransformedTriangle(RenderMesh& out, const RenderMesh& base, int triangle,
                               const InstanceTransform& transform, int face, int instanceId)
{
    const std::size_t vertexStart = static_cast<std::size_t>(triangle) * 3;
    const std::size_t positionStart = vertexStart * 3;
    Vec3 corners[3];
    for (int corner = 0; corner < 3; ++corner) {
        const std::size_t p = positionStart + static_cast<std::size_t>(corner) * 3;
        const Vec3 local(base.trianglePositions[p], base.trianglePositions[p + 1],
                         base.trianglePositions[p + 2]);
        corners[corner] = transform.applyPoint(local);
        out.trianglePositions.push_back(corners[corner].x);
        out.trianglePositions.push_back(corners[corner].y);
        out.trianglePositions.push_back(corners[corner].z);
    }

    const Vec3 edgeA = corners[1] - corners[0];
    const Vec3 edgeB = corners[2] - corners[0];
    const Vec3 normal = glm::normalize(glm::cross(edgeA, edgeB));
    for (int corner = 0; corner < 3; ++corner) {
        out.triangleNormals.push_back(static_cast<float>(normal.x));
        out.triangleNormals.push_back(static_cast<float>(normal.y));
        out.triangleNormals.push_back(static_cast<float>(normal.z));
    }

    const std::size_t colorStart = vertexStart * 4;
    if (base.triangleColors.size() >= colorStart + 12) {
        out.triangleColors.insert(out.triangleColors.end(),
                                  base.triangleColors.begin() + static_cast<long>(colorStart),
                                  base.triangleColors.begin() +
                                      static_cast<long>(colorStart + 12));
    } else {
        out.triangleColors.insert(out.triangleColors.end(), 12, 1.0f);
    }

    if (base.triangleFinishes.size() >= vertexStart + 3) {
        out.triangleFinishes.insert(
            out.triangleFinishes.end(),
            base.triangleFinishes.begin() + static_cast<long>(vertexStart),
            base.triangleFinishes.begin() + static_cast<long>(vertexStart + 3));
    } else {
        out.triangleFinishes.insert(out.triangleFinishes.end(), 3, 0.0f);
    }

    if (!base.triangleFinishPoints.empty() &&
        base.triangleFinishPoints.size() >= positionStart + 9) {
        out.triangleFinishPoints.insert(
            out.triangleFinishPoints.end(),
            base.triangleFinishPoints.begin() + static_cast<long>(positionStart),
            base.triangleFinishPoints.begin() + static_cast<long>(positionStart + 9));
    }

    if (!base.triangleFinishParams.empty() &&
        base.triangleFinishParams.size() >= vertexStart * 4 + 12) {
        const std::size_t start = vertexStart * 4;
        for (int corner = 0; corner < 3; ++corner) {
            const std::size_t p = start + static_cast<std::size_t>(corner) * 4;
            Vec3 axis = transform.applyDirection(
                Vec3(base.triangleFinishParams[p], base.triangleFinishParams[p + 1],
                     base.triangleFinishParams[p + 2]));
            if (glm::length(axis) > 1e-12) axis = glm::normalize(axis);
            out.triangleFinishParams.push_back(static_cast<float>(axis.x));
            out.triangleFinishParams.push_back(static_cast<float>(axis.y));
            out.triangleFinishParams.push_back(static_cast<float>(axis.z));
            out.triangleFinishParams.push_back(base.triangleFinishParams[p + 3]);
        }
    }

    out.triangleFaces.push_back(face);
    out.triangleInstances.push_back(instanceId);
}

}  // namespace

RenderMesh renderDocument(const Document& document)
{
    const Mesh& mesh = document.mesh();
    RenderMesh out = triangulate(mesh, document.faceGrainAxes());
    if (document.componentInstances().empty() || mesh.faceCount() == 0) return out;

    // Which face belongs to which component definition. Built once per render
    // so a model with many copies pays one pass over the components, not one
    // lookup per triangle.
    std::vector<int> faceComponent(static_cast<std::size_t>(mesh.faceCount()), -1);
    for (const Component& component : document.components()) {
        for (int member : component.faceIds) {
            const int face = mesh.faceIndexById(member);
            if (face >= 0) faceComponent[static_cast<std::size_t>(face)] = component.id;
        }
    }

    // The base triangles are the definition placement at identity, not a linked
    // instance, so their per-triangle instance id is 0.
    out.triangleInstances.assign(static_cast<std::size_t>(out.triangleCount()), 0);
    const RenderMesh base = out;
    const int baseTriangles = base.triangleCount();
    for (const ComponentInstance& instance : document.componentInstances()) {
        const auto component = std::find_if(
            document.components().begin(), document.components().end(),
            [&instance](const Component& entry) { return entry.id == instance.componentId; });
        if (component == document.components().end()) continue;

        const InstanceTransform& transform = instance.transform;
        for (int triangle = 0; triangle < baseTriangles; ++triangle) {
            const int face = base.triangleFaces[static_cast<std::size_t>(triangle)];
            if (face < 0 || face >= static_cast<int>(faceComponent.size())) continue;
            if (faceComponent[static_cast<std::size_t>(face)] != instance.componentId) continue;
            appendTransformedTriangle(out, base, triangle, transform, face, instance.id);
        }

        // Copy the definition's drawn edges too. One pass over the half-edges
        // keeps this linear: a softened edge stays hidden, and the emitted set
        // makes a shared edge appear once.
        std::set<std::pair<int, int>> emitted;
        const auto& halfEdges = mesh.halfEdges();
        for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
            const HalfEdge& edge = halfEdges[static_cast<std::size_t>(h)];
            if (edge.face < 0 || edge.face >= static_cast<int>(faceComponent.size())) continue;
            if (faceComponent[static_cast<std::size_t>(edge.face)] != instance.componentId) continue;
            if (edge.next < 0) continue;
            const int a = edge.origin;
            const int b = halfEdges[static_cast<std::size_t>(edge.next)].origin;
            if (a < 0 || b < 0 || a >= mesh.vertexCount() || b >= mesh.vertexCount()) continue;
            const auto key = std::minmax(a, b);
            if (!emitted.insert({key.first, key.second}).second) continue;
            if (mesh.isEdgeSmooth(h)) continue;

            const Vec3 from = transform.applyPoint(mesh.vertices()[a].position);
            const Vec3 to = transform.applyPoint(mesh.vertices()[b].position);
            out.linePositions.push_back(static_cast<float>(from.x));
            out.linePositions.push_back(static_cast<float>(from.y));
            out.linePositions.push_back(static_cast<float>(from.z));
            out.linePositions.push_back(static_cast<float>(to.x));
            out.linePositions.push_back(static_cast<float>(to.y));
            out.linePositions.push_back(static_cast<float>(to.z));
        }
    }
    return out;
}

}  // namespace wb
