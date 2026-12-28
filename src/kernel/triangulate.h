#pragma once

#include <vector>

#include "mesh.h"

namespace wb {

/// Flat buffers ready for upload. Triangles are unindexed (three vertices each)
/// so every face keeps a crisp flat normal, which is what a surface modeler
/// wants: no smoothing across face boundaries.
/// Positions stay `double`, as they are in the kernel: the renderer subtracts a
/// reference point from them before packing floats, so a model kilometres from
/// the world origin keeps its millimetre detail instead of losing it to the
/// float mantissa on the way in.
struct RenderMesh {
    std::vector<double> trianglePositions;  // 3 doubles per vertex
    std::vector<float> triangleNormals;     // 3 floats per vertex, constant per face
    std::vector<float> triangleColors;      // 4 floats per vertex: rgb + has-colour flag
    std::vector<float> triangleFinishes;    // 1 float per vertex: the FaceFinish code
    /// 3 floats per vertex: the point a procedural finish samples, in the own
    /// space of the connected solid the face belongs to (its longest side is
    /// one unit, centred on the solid). Empty when no face carries a finish.
    std::vector<float> triangleFinishPoints;
    /// 4 floats per vertex: the face's grain axis (xyz, unit vector: stored on
    /// the object when the model knows it, otherwise the solid's longest axis)
    /// and cross-grain scale factor (w >= 1.0, compensating for thin/elongated
    /// shapes so grain rings and patterns stay well-proportioned). Empty when
    /// no face carries a finish.
    std::vector<float> triangleFinishParams;
    std::vector<int> triangleFaces;         // face index per triangle, for highlighting
    /// Component-instance id per triangle, when linked placements exist. Empty
    /// or a missing entry means the base definition geometry.
    std::vector<int> triangleInstances;
    std::vector<double> linePositions;      // 3 doubles per vertex, two vertices per edge

    int triangleCount() const { return static_cast<int>(trianglePositions.size()) / 9; }
    int lineVertexCount() const { return static_cast<int>(linePositions.size()) / 3; }
    bool empty() const { return trianglePositions.empty(); }
};

/// Triangulates every face in its own plane (ear clipping) and collects the
/// unique edges as line pairs. A finished face's sample point is normalised to
/// the connected solid it belongs to, so a material's figure has the same
/// proportion whether the object is millimetres or metres across.
///
/// `faceGrain` is optional: one direction per face, as `Document::faceGrainAxes`
/// returns it, for the faces whose grain the model knows. A stored direction
/// wins over the shape, so the objects a frame was built from no longer have to
/// share the guess made for the whole frame. A zero entry leaves that face to
/// the shape.
RenderMesh triangulate(const Mesh& mesh, const std::vector<Vec3>& faceGrain = {});

}  // namespace wb
