// Seeded randomized tests over the document's modelling operations: draw faces
// and lines, push/pull, erase, undo/redo and heal. Each step must leave the
// mesh structurally valid and the render mesh well-formed, so a topology
// regression fails deterministically with the seed and step in the message.

#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

#include "model/document.h"
#include "model/document_render.h"

namespace {

int g_failures = 0;

void checkFailed(const std::string& what, const char* file, int line)
{
    std::printf("fuzz_test: FAIL - %s (%s:%d)\n", what.c_str(), file, line);
    ++g_failures;
}
#define check(condition, what) do { if (!(condition)) checkFailed((what), __FILE__, __LINE__); } while (0)

bool finitePoint(const wb::Vec3& point)
{
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

wb::Vec3 gridPoint(std::mt19937& rng)
{
    const int x = static_cast<int>(rng() % 7) - 3;
    const int y = static_cast<int>(rng() % 7) - 3;
    return wb::Vec3(x, y, 0.0);
}

wb::Vec3 rectangleCorner(std::mt19937& rng)
{
    const int x = static_cast<int>(rng() % 5) - 2;
    const int y = static_cast<int>(rng() % 5) - 2;
    return wb::Vec3(x, y, 0.0);
}

void checkMesh(const wb::Document& document, const std::string& where)
{
    std::string error;
    if (!document.mesh().validate(&error))
        check(false, "mesh is invalid at " + where + ": " + error);
    for (const wb::Vertex& vertex : document.mesh().vertices()) {
        if (!finitePoint(vertex.position)) {
            check(false, "a vertex is not finite at " + where);
            break;
        }
    }
    if (document.mesh().faceCount() > 0) {
        wb::Vec3 low(0.0);
        wb::Vec3 high(0.0);
        document.bounds(low, high);
        if (!finitePoint(low) || !finitePoint(high))
            check(false, "the bounds are not finite at " + where);
        if (low.x > high.x || low.y > high.y || low.z > high.z)
            check(false, "the bounds are inverted at " + where);
    }
}

void checkRender(const wb::Document& document, const std::string& where)
{
    const wb::RenderMesh render = wb::renderDocument(document);
    const std::size_t triangles = static_cast<std::size_t>(render.triangleCount());
    check(render.trianglePositions.size() == triangles * 9,
          "triangle positions are complete at " + where);
    check(render.triangleNormals.size() == triangles * 9,
          "triangle normals are complete at " + where);
    check(render.triangleFaces.size() == triangles,
          "triangle faces are complete at " + where);
    check(render.triangleInstances.empty() || render.triangleInstances.size() == triangles,
          "triangle instances match the triangle count at " + where);
    check(render.linePositions.size() % 6 == 0,
          "line positions are whole segments at " + where);
    for (float value : render.trianglePositions) {
        if (!std::isfinite(value)) {
            check(false, "a rendered position is not finite at " + where);
            break;
        }
    }
    for (float value : render.triangleNormals) {
        if (!std::isfinite(value)) {
            check(false, "a rendered normal is not finite at " + where);
            break;
        }
    }
    for (float value : render.linePositions) {
        if (!std::isfinite(value)) {
            check(false, "a rendered line position is not finite at " + where);
            break;
        }
    }
}

struct Counts {
    int faces = 0;
    int vertices = 0;
    int edges = 0;
    bool operator==(const Counts& other) const
    {
        return faces == other.faces && vertices == other.vertices && edges == other.edges;
    }
};

void runSeed(unsigned seed, int steps)
{
    wb::Document document;
    std::mt19937 rng(seed);
    auto context = [seed](int step) {
        return "seed " + std::to_string(seed) + " step " + std::to_string(step);
    };
    auto counts = [&document]() {
        return Counts{document.mesh().faceCount(), document.mesh().vertexCount(),
                      document.mesh().edgeCount()};
    };

    for (int step = 0; step < steps; ++step) {
        const std::string where = context(step);
        const int faceCount = document.mesh().faceCount();
        const int halfEdgeCount = document.mesh().halfEdgeCount();

        switch (rng() % 10) {
        case 0: {
            // A rectangle on the ground, sometimes overlapping existing faces.
            const wb::Vec3 corner = rectangleCorner(rng);
            const double width = 1.0 + static_cast<int>(rng() % 3);
            const double height = 1.0 + static_cast<int>(rng() % 3);
            document.addFace({corner, corner + wb::Vec3(width, 0.0, 0.0),
                              corner + wb::Vec3(width, height, 0.0),
                              corner + wb::Vec3(0.0, height, 0.0)});
            break;
        }
        case 1: {
            // A triangle, which exercises a different ear-clipping path.
            const wb::Vec3 corner = rectangleCorner(rng);
            const double width = 1.0 + static_cast<int>(rng() % 3);
            const double height = 1.0 + static_cast<int>(rng() % 3);
            document.addFace({corner, corner + wb::Vec3(width, 0.0, 0.0),
                              corner + wb::Vec3(0.0, height, 0.0)});
            break;
        }
        case 2: {
            // Draw and immediately push/pull into a solid.
            const wb::Vec3 corner = rectangleCorner(rng);
            const double width = 1.0 + static_cast<int>(rng() % 3);
            const double height = 1.0 + static_cast<int>(rng() % 3);
            const double lift = (rng() & 1u) ? 1.0 : -1.0;
            document.addFaceAndExtrude({corner, corner + wb::Vec3(width, 0.0, 0.0),
                                        corner + wb::Vec3(width, height, 0.0),
                                        corner + wb::Vec3(0.0, height, 0.0)},
                                       lift);
            break;
        }
        case 3: {
            // A line across or along existing faces: splits and heals.
            document.addEdge(gridPoint(rng), gridPoint(rng));
            break;
        }
        case 4: {
            if (faceCount > 0) {
                const int face = static_cast<int>(rng() % static_cast<unsigned>(faceCount));
                const double distance = 0.5 + static_cast<int>(rng() % 4) * 0.5;
                document.extrudeFace(face, (rng() & 1u) ? distance : -distance);
            }
            break;
        }
        case 5: {
            if (faceCount > 0) {
                const int face = static_cast<int>(rng() % static_cast<unsigned>(faceCount));
                document.eraseFace(face);
            }
            break;
        }
        case 6: {
            if (halfEdgeCount > 0) {
                const int halfEdge =
                    static_cast<int>(rng() % static_cast<unsigned>(halfEdgeCount));
                if (document.mesh().halfEdges()[static_cast<std::size_t>(halfEdge)].next >= 0)
                    document.eraseEdge(halfEdge);
            }
            break;
        }
        case 7:
            if (document.canUndo()) document.undo();
            break;
        case 8:
            if (document.canRedo()) document.redo();
            break;
        case 9: {
            // Re-trace an existing face edge, the way closing a missing face
            // through the line tool does, so the heal loop runs.
            if (faceCount > 0) {
                const int face = static_cast<int>(rng() % static_cast<unsigned>(faceCount));
                const std::vector<std::vector<int>> loops = document.mesh().faceLoops(face);
                if (!loops.empty() && loops.front().size() >= 2) {
                    const std::vector<int>& loop = loops.front();
                    const std::size_t edge = rng() % loop.size();
                    const int a = loop[edge];
                    const int b = loop[(edge + 1) % loop.size()];
                    if (a >= 0 && b >= 0 && a < document.mesh().vertexCount() &&
                        b < document.mesh().vertexCount()) {
                        document.addEdge(document.mesh().vertices()[a].position,
                                         document.mesh().vertices()[b].position);
                    }
                }
            }
            break;
        }
        }

        checkMesh(document, where);
        checkRender(document, where);
    }

    checkRender(document, context(steps));
    checkMesh(document, context(steps));

    // Every recorded step undoes cleanly back to the empty document, and redo
    // restores the same topology. Record the counts after each undo so the
    // redo pass can be compared entry by entry and name the one that diverged.
    const Counts finalCounts = counts();
    std::vector<Counts> afterUndo{finalCounts};
    while (document.canUndo()) {
        const std::string where = "undoing " + context(steps);
        document.undo();
        checkMesh(document, where);
        afterUndo.push_back(counts());
    }
    const std::size_t history = afterUndo.size() - 1;
    check(document.mesh().faceCount() == 0 && document.mesh().vertexCount() == 0 &&
              document.looseEdges().empty(),
          "undoing every step returns seed " + std::to_string(seed) + " to empty");
    for (std::size_t step = 1; step <= history; ++step) {
        const std::string where = "redoing " + context(static_cast<int>(step));
        document.redo();
        checkMesh(document, where);
        const Counts& expected = afterUndo[history - step];
        check(counts() == expected,
              "redo restores topology at history step " + std::to_string(step) + " of seed " +
                  std::to_string(seed) + " (expected faces " + std::to_string(expected.faces) +
                  ", vertices " + std::to_string(expected.vertices) + ", edges " +
                  std::to_string(expected.edges) + "; got faces " +
                  std::to_string(counts().faces) + ", vertices " +
                  std::to_string(counts().vertices) + ", edges " +
                  std::to_string(counts().edges) + ")");
    }
    check(counts() == finalCounts,
          "redo restores the final topology for seed " + std::to_string(seed));
    checkRender(document, "redo of seed " + std::to_string(seed));
}

wb::Vec3 fractionalPoint(std::mt19937& rng)
{
    const auto step = [&rng]() {
        return static_cast<double>(static_cast<int>(rng() % 25) - 12) * 0.125;
    };
    double x = step();
    double y = step();
    // A tiny nudge puts some points inside the weld and on-edge tolerance bands.
    if (rng() % 3 == 0) x += static_cast<double>(rng() % 11) * 1e-9;
    if (rng() % 3 == 0) y -= static_cast<double>(rng() % 11) * 1e-9;
    return wb::Vec3(x, y, 0.0);
}

wb::Vec3 fractionalCorner(std::mt19937& rng)
{
    double x = static_cast<double>(static_cast<int>(rng() % 9) - 4) * 0.25;
    double y = static_cast<double>(static_cast<int>(rng() % 9) - 4) * 0.25;
    if (rng() % 2 == 0) x += static_cast<double>(rng() % 9) * 1e-8;
    if (rng() % 2 == 0) y += static_cast<double>(rng() % 9) * 1e-8;
    return wb::Vec3(x, y, 0.0);
}

// The same validation loop on fractional coordinates, where corners land close to
// edges and each other, and with the offset, fillet and router cuts added. Those
// operations used to have no randomized coverage at all.
void runFractionalSeed(unsigned seed, int steps)
{
    wb::Document document;
    std::mt19937 rng(seed * 7919u + 17u);
    auto context = [seed](int step) {
        return "fractional seed " + std::to_string(seed) + " step " + std::to_string(step);
    };
    auto counts = [&document]() {
        return Counts{document.mesh().faceCount(), document.mesh().vertexCount(),
                      document.mesh().edgeCount()};
    };
    const wb::RouterBit bit{wb::RouterBitKind::RoundOver, 0.125, 0.0625, 90.0, false, 0.0};

    for (int step = 0; step < steps; ++step) {
        const std::string where = context(step);
        const int faceCount = document.mesh().faceCount();
        const int halfEdgeCount = document.mesh().halfEdgeCount();

        switch (rng() % 13) {
        case 0: {
            const wb::Vec3 corner = fractionalCorner(rng);
            const double width = 0.25 * (1 + static_cast<int>(rng() % 4));
            const double height = 0.25 * (1 + static_cast<int>(rng() % 4));
            document.addFace({corner, corner + wb::Vec3(width, 0.0, 0.0),
                              corner + wb::Vec3(width, height, 0.0),
                              corner + wb::Vec3(0.0, height, 0.0)});
            break;
        }
        case 1: {
            const wb::Vec3 corner = fractionalCorner(rng);
            const double width = 0.25 * (1 + static_cast<int>(rng() % 4));
            const double height = 0.25 * (1 + static_cast<int>(rng() % 4));
            document.addFace({corner, corner + wb::Vec3(width, 0.0, 0.0),
                              corner + wb::Vec3(0.0, height, 0.0)});
            break;
        }
        case 2: {
            const wb::Vec3 corner = fractionalCorner(rng);
            const double width = 0.25 * (1 + static_cast<int>(rng() % 3));
            const double height = 0.25 * (1 + static_cast<int>(rng() % 3));
            const double lift = ((rng() & 1u) ? 1.0 : -1.0) * 0.25 * (1 + static_cast<int>(rng() % 3));
            document.addFaceAndExtrude({corner, corner + wb::Vec3(width, 0.0, 0.0),
                                        corner + wb::Vec3(width, height, 0.0),
                                        corner + wb::Vec3(0.0, height, 0.0)},
                                       lift);
            break;
        }
        case 3:
            document.addEdge(fractionalPoint(rng), fractionalPoint(rng));
            break;
        case 4: {
            if (faceCount > 0) {
                const int face = static_cast<int>(rng() % static_cast<unsigned>(faceCount));
                const double distance = 0.25 * (1 + static_cast<int>(rng() % 3));
                document.extrudeFace(face, (rng() & 1u) ? distance : -distance);
            }
            break;
        }
        case 5: {
            if (faceCount > 0) {
                const int face = static_cast<int>(rng() % static_cast<unsigned>(faceCount));
                document.eraseFace(face);
            }
            break;
        }
        case 6: {
            if (halfEdgeCount > 0) {
                const int halfEdge =
                    static_cast<int>(rng() % static_cast<unsigned>(halfEdgeCount));
                if (document.mesh().halfEdges()[static_cast<std::size_t>(halfEdge)].next >= 0)
                    document.eraseEdge(halfEdge);
            }
            break;
        }
        case 7:
            if (document.canUndo()) document.undo();
            break;
        case 8:
            if (document.canRedo()) document.redo();
            break;
        case 9: {
            if (faceCount > 0) {
                const int face = static_cast<int>(rng() % static_cast<unsigned>(faceCount));
                const std::vector<std::vector<int>> loops = document.mesh().faceLoops(face);
                if (!loops.empty() && loops.front().size() >= 2) {
                    const std::vector<int>& loop = loops.front();
                    const std::size_t edge = rng() % loop.size();
                    const int a = loop[edge];
                    const int b = loop[(edge + 1) % loop.size()];
                    if (a >= 0 && b >= 0 && a < document.mesh().vertexCount() &&
                        b < document.mesh().vertexCount()) {
                        document.addEdge(document.mesh().vertices()[a].position,
                                         document.mesh().vertices()[b].position);
                    }
                }
            }
            break;
        }
        case 10: {
            if (faceCount > 0) {
                const int face = static_cast<int>(rng() % static_cast<unsigned>(faceCount));
                const double distance =
                    ((rng() & 1u) ? 1.0 : -1.0) * 0.125 * (1 + static_cast<int>(rng() % 2));
                document.offsetFace(face, distance);
            }
            break;
        }
        case 11: {
            if (halfEdgeCount > 0) {
                const int halfEdge =
                    static_cast<int>(rng() % static_cast<unsigned>(halfEdgeCount));
                if (document.mesh().halfEdges()[static_cast<std::size_t>(halfEdge)].next >= 0)
                    document.filletEdge(halfEdge, 0.0625 * (1 + static_cast<int>(rng() % 2)));
            }
            break;
        }
        case 12: {
            if (halfEdgeCount > 0) {
                const int halfEdge =
                    static_cast<int>(rng() % static_cast<unsigned>(halfEdgeCount));
                if (document.mesh().halfEdges()[static_cast<std::size_t>(halfEdge)].next >= 0)
                    document.routerEdge(halfEdge, bit);
            }
            break;
        }
        }

        checkMesh(document, where);
        checkRender(document, where);
    }

    checkRender(document, context(steps));
    checkMesh(document, context(steps));

    const Counts finalCounts = counts();
    std::vector<Counts> afterUndo{finalCounts};
    while (document.canUndo()) {
        const std::string where = "undoing " + context(steps);
        document.undo();
        checkMesh(document, where);
        afterUndo.push_back(counts());
    }
    const std::size_t history = afterUndo.size() - 1;
    check(document.mesh().faceCount() == 0 && document.mesh().vertexCount() == 0 &&
              document.looseEdges().empty(),
          "undoing every step returns fractional seed " + std::to_string(seed) + " to empty");
    for (std::size_t step = 1; step <= history; ++step) {
        const std::string where = "redoing " + context(static_cast<int>(step));
        document.redo();
        checkMesh(document, where);
        const Counts& expected = afterUndo[history - step];
        check(counts() == expected,
              "redo restores topology at history step " + std::to_string(step) +
                  " of fractional seed " + std::to_string(seed) + " (expected faces " +
                  std::to_string(expected.faces) + ", vertices " +
                  std::to_string(expected.vertices) + ", edges " +
                  std::to_string(expected.edges) + "; got faces " +
                  std::to_string(counts().faces) + ", vertices " +
                  std::to_string(counts().vertices) + ", edges " +
                  std::to_string(counts().edges) + ")");
    }
    check(counts() == finalCounts,
          "redo restores the final topology for fractional seed " + std::to_string(seed));
    checkRender(document, "redo of fractional seed " + std::to_string(seed));
}

}  // namespace

int main()
{
    for (unsigned seed = 1; seed <= 12; ++seed) runSeed(seed, 80);
    for (unsigned seed = 1; seed <= 12; ++seed) runFractionalSeed(seed, 80);

    if (g_failures == 0) {
    std::printf("fuzz_test: PASS\n");
        return 0;
    }
    std::printf("fuzz_test: %d failure(s)\n", g_failures);
    return 1;
}
