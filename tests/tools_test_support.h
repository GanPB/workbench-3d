// Shared helpers for the tool tests. Every tool test file includes this
// header; tools_test.cpp holds main() and calls each file's run...Tests().
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <sstream>
#include <string>
#include <vector>

#include "infer/infer.h"
#include "io/document_io.h"
#include "kernel/triangulate.h"
#include "model/document.h"
#include "model/document_render.h"
#include "model/camera.h"
#include "tools/tools.h"
#include "units/units.h"

namespace tools_test {

inline int g_failures = 0;

inline void checkFailed(const std::string& what, const char* file, int line)
{
    std::printf("tools_test: FAIL - %s (%s:%d)\n", what.c_str(), file, line);
    ++g_failures;
}
#define check(condition, what) \
    do { \
        if (!(condition)) tools_test::checkFailed((what), __FILE__, __LINE__); \
    } while (0)

inline bool near(double a, double b, double epsilon = 1e-9) { return std::abs(a - b) <= epsilon; }

inline bool pointInPolygon2D(const std::vector<glm::dvec2>& polygon, const glm::dvec2& point)
{
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const glm::dvec2& a = polygon[i];
        const glm::dvec2& b = polygon[j];
        if (((a.y > point.y) != (b.y > point.y)) &&
            point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

// Samples the joint plane x = planeX inside the board's end rectangle and
// checks that the two solids cover every sample point exactly once: no gap
// and no overlap across the fitted seam.
inline void checkFittedJointSeam(const wb::Document& document, int targetFace, int movingFace,
                                 double planeX, double y0, double y1, double z0, double z1,
                          const std::string& what)
{
    const std::vector<int> targetFaces = wb::closedSolidFacesAt(document.mesh(), targetFace);
    const std::vector<int> movingFaces = wb::closedSolidFacesAt(document.mesh(), movingFace);
    const auto loopsOnPlane = [&](const std::vector<int>& faces) {
        std::vector<std::vector<glm::dvec2>> loops;
        for (int face : faces) {
            if (document.mesh().faceNormal(face).x < 0.999) continue;
            const std::vector<int> loop = document.mesh().faceLoop(face);
            if (loop.empty()) continue;
            bool onPlane = true;
            std::vector<glm::dvec2> polygon;
            for (int vertex : loop) {
                const wb::Vec3& point = document.mesh().vertices()[vertex].position;
                if (std::abs(point.x - planeX) > 1e-7) {
                    onPlane = false;
                    break;
                }
                polygon.emplace_back(point.z, point.y);
            }
            if (onPlane) loops.push_back(std::move(polygon));
        }
        return loops;
    };
    const auto targetLoops = loopsOnPlane(targetFaces);
    const auto movingLoops = loopsOnPlane(movingFaces);
    check(!targetLoops.empty() && !movingLoops.empty(),
          "both solids have faces on the fitted joint plane " + what);
    int gaps = 0;
    int overlaps = 0;
    const int columns = 240;
    const int rows = 48;
    for (int column = 0; column < columns; ++column) {
        const double z = z0 + (column + 0.37) * (z1 - z0) / columns;
        for (int row = 0; row < rows; ++row) {
            const double y = y0 + (row + 0.41) * (y1 - y0) / rows;
            const glm::dvec2 point(z, y);
            int cover = 0;
            for (const auto& polygon : targetLoops)
                if (pointInPolygon2D(polygon, point)) ++cover;
            for (const auto& polygon : movingLoops)
                if (pointInPolygon2D(polygon, point)) ++cover;
            if (cover == 0)
                ++gaps;
            else if (cover > 1)
                ++overlaps;
        }
    }
    check(gaps == 0 && overlaps == 0,
          "the snapped pair covers the joint face with no gap and no overlap " + what);
}

inline void checkValid(const wb::Document& document, const std::string& when)
{
    std::string error;
    if (!document.mesh().validate(&error))
        check(false, std::string("mesh is invalid ") + when + ": " + error);
}

inline double area(const wb::Document& document)
{
    const wb::RenderMesh render = wb::triangulate(document.mesh());
    const auto& p = render.trianglePositions;
    double total = 0.0;
    for (std::size_t i = 0; i + 8 < p.size(); i += 9) {
        const wb::Vec3 a(p[i + 0], p[i + 1], p[i + 2]);
        const wb::Vec3 b(p[i + 3], p[i + 4], p[i + 5]);
        const wb::Vec3 c(p[i + 6], p[i + 7], p[i + 8]);
        total += 0.5 * glm::length(glm::cross(b - a, c - a));
    }
    return total;
}

/// Signed volume of a closed model, from its outward-wound triangles.
inline double volume(const wb::Document& document)
{
    const wb::RenderMesh render = wb::triangulate(document.mesh());
    const auto& p = render.trianglePositions;
    double total = 0.0;
    for (std::size_t i = 0; i + 8 < p.size(); i += 9) {
        const wb::Vec3 a(p[i + 0], p[i + 1], p[i + 2]);
        const wb::Vec3 b(p[i + 3], p[i + 4], p[i + 5]);
        const wb::Vec3 c(p[i + 6], p[i + 7], p[i + 8]);
        total += glm::dot(a, glm::cross(b, c)) / 6.0;
    }
    return total;
}

/// A camera framed for the metre-scale geometry these tests draw. The app now
/// opens at a millimetre-scale view, which would leave 3-4 m shapes (and their
/// far corners) behind the camera, so each test states its own framing.
inline Camera testCamera()
{
    Camera camera;
    camera.setViewport(800, 600);
    camera.setDistance(20.0);
    return camera;
}

/// A cursor query aimed at a world point, the way the viewport builds it.
inline wb::InferQuery queryAt(const Camera& camera, const wb::Document& document, const wb::Vec3& world,
                              double tolerance = 4.0)
{
    wb::InferQuery query;
    query.mesh = &document.mesh();
    query.segments = &document.looseEdges();
    query.guides = &document.guides();
    query.points = &document.points();
    query.camera = &camera;
    query.tolerancePixels = tolerance;

    glm::dvec2 screen{0.0};
    const bool visible = camera.project(world, screen);
    check(visible, "world point projects in front of the camera");
    query.screen = screen;
    return query;
}

/// The same query aimed at a screen point, the way a mouse move builds it, so a
/// test can aim a few pixels off a projected point.
inline wb::InferQuery queryAtScreen(const Camera& camera, const wb::Document& document,
                                    const glm::dvec2& screen, double tolerance = 10.0)
{
    wb::InferQuery query;
    query.mesh = &document.mesh();
    query.segments = &document.looseEdges();
    query.guides = &document.guides();
    query.points = &document.points();
    query.camera = &camera;
    query.tolerancePixels = tolerance;
    query.screen = screen;
    return query;
}

inline int freeEdges(const wb::Document& document)
{
    int count = 0;
    for (int halfEdge = 0; halfEdge < document.mesh().halfEdgeCount(); ++halfEdge)
        if (document.mesh().halfEdges()[halfEdge].twin < 0) ++count;
    return count;
}

}  // namespace tools_test

using namespace tools_test;
