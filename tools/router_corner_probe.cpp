// Temporary probe: adjacent edge cuts with every router bit at a shared corner.
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "kernel/mesh.h"
#include "model/document.h"
#include "tools/tools.h"
#include "kernel/triangulate.h"

static double volumeOf(const wb::RenderMesh& mesh)
{
    double total = 0.0;
    for (int t = 0; t < mesh.triangleCount(); ++t) {
        const std::size_t b = static_cast<std::size_t>(t) * 9;
        const wb::Vec3 a(mesh.trianglePositions[b], mesh.trianglePositions[b + 1],
                         mesh.trianglePositions[b + 2]);
        const wb::Vec3 c(mesh.trianglePositions[b + 3], mesh.trianglePositions[b + 4],
                         mesh.trianglePositions[b + 5]);
        const wb::Vec3 d(mesh.trianglePositions[b + 6], mesh.trianglePositions[b + 7],
                         mesh.trianglePositions[b + 8]);
        total += glm::dot(a, glm::cross(c, d)) / 6.0;
    }
    return std::abs(total);
}

static int freeEdges(const wb::Mesh& mesh)
{
    int count = 0;
    for (const wb::HalfEdge& edge : mesh.halfEdges())
        if (edge.twin < 0) ++count;
    return count;
}

static int findEdge(const wb::Mesh& mesh, const wb::Vec3& mid, const wb::Vec3& along)
{
    int best = -1;
    double bestDistance = 1e9;
    for (int h = 0; h < mesh.halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = mesh.halfEdges()[h];
        if (edge.twin < h || edge.next < 0) continue;
        const wb::Vec3 a = mesh.vertices()[edge.origin].position;
        const wb::Vec3 b = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
        const wb::Vec3 direction = glm::normalize(b - a);
        if (std::abs(glm::dot(direction, along)) < 0.98) continue;
        const double distance = glm::length((a + b) * 0.5 - mid);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = h;
        }
    }
    return bestDistance < 0.03 ? best : -1;
}

int main()
{
    const double s = 0.1;
    struct Bit {
        wb::RouterBitKind kind;
        double size;
        double depth;
        double angle;
    };
    const Bit bits[] = {
        {wb::RouterBitKind::RoundOver, 0.02, 0.02, 45.0},
        {wb::RouterBitKind::Chamfer, 0.02, 0.02, 45.0},
        {wb::RouterBitKind::Rabbet, 0.02, 0.02, 45.0},
        {wb::RouterBitKind::Dovetail, 0.02, 0.02, 10.0},
        {wb::RouterBitKind::RoundNose, 0.02, 0.01, 45.0},
        {wb::RouterBitKind::VGroove, 0.02, 0.01, 60.0},
        {wb::RouterBitKind::Cove, 0.02, 0.01, 45.0},
        {wb::RouterBitKind::Straight, 0.02, 0.01, 45.0},
        {wb::RouterBitKind::RomanOgee, 0.02, 0.02, 45.0},
        {wb::RouterBitKind::DoubleRoman, 0.02, 0.02, 45.0},
        {wb::RouterBitKind::Mortise, 0.02, 0.02, 45.0},
    };
    for (const Bit& spec : bits) {
        wb::Document document;
        document.addFace({{0.0, 0.0, 0.0}, {s, 0.0, 0.0}, {s, s, 0.0}, {0.0, s, 0.0}});
        document.extrudeFace(0, s);
        wb::Mesh mesh = document.mesh();
        const int edgeA = findEdge(mesh, wb::Vec3(s * 0.5, 0.0, s), wb::Vec3(1.0, 0.0, 0.0));
        wb::RouterBit bit{spec.kind, spec.size, spec.depth, spec.angle, false};
        wb::RouterRefusal refusal = wb::RouterRefusal::None;
        const int cutA = edgeA >= 0 ? mesh.routerEdge(edgeA, bit, &refusal) : -1;
        const wb::RouterRefusal refusalA = refusal;
        const int edgeB = findEdge(mesh, wb::Vec3(s, s * 0.5, s), wb::Vec3(0.0, 1.0, 0.0));
        refusal = wb::RouterRefusal::None;
        const int cutB = edgeB >= 0 ? mesh.routerEdge(edgeB, bit, &refusal) : -1;
        std::string error;
        const bool valid = mesh.validate(&error);
        std::printf("%2d %-12s A=%d(%d) B=%d(%d) valid=%d free=%d vol=%.6f %s\n",
                    static_cast<int>(spec.kind), wb::routerBitName(spec.kind), cutA,
                    static_cast<int>(refusalA), cutB, static_cast<int>(refusal),
                    static_cast<int>(valid), freeEdges(mesh), volumeOf(wb::triangulate(mesh)),
                    error.c_str());
        if (freeEdges(mesh) > 0) {
            int shown = 0;
            for (const wb::HalfEdge& edge : mesh.halfEdges()) {
                if (edge.twin >= 0 || shown >= 12) continue;
                const wb::Vec3 a = mesh.vertices()[edge.origin].position;
                const wb::Vec3 b = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
                std::printf("    free (%.3f %.3f %.3f)-(%.3f %.3f %.3f)\n", a.x, a.y, a.z, b.x,
                            b.y, b.z);
                ++shown;
            }
        }
    }
    return 0;
}
