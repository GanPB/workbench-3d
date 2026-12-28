#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

#include <glm/glm.hpp>

#include "kernel/types.h"

namespace wb {
namespace overlay {

// The preview colours the viewport and the render check share. Creation
// previews are amber; a mate cut is emerald. The joint's hidden walls and
// floor use a darker wash under brighter dashed edges, so the cut's depth
// reads against every wood finish instead of matching light oak.
inline const glm::vec3 kPreviewAmber{0.88f, 0.44f, 0.08f};
inline const glm::vec3 kJointMateColor{0.10f, 0.60f, 0.44f};
inline const glm::vec3 kJointDepthColor{1.00f, 0.45f, 0.00f};
inline const glm::vec3 kJointDepthFillColor{0.58f, 0.20f, 0.02f};
inline const glm::vec3 kJointMateDepthColor{0.05f, 0.85f, 0.55f};
inline const glm::vec3 kJointMateDepthFillColor{0.02f, 0.35f, 0.24f};
inline constexpr float kJointDepthFillAlpha = 0.42f;
// Short gaps keep the hidden edges dashed without letting them disappear
// into the grain.
inline constexpr double kJointDashedStride = 1.4;

// Overlay geometry is written straight into the interleaved buffers the
// viewport hands the renderer: three floats of position relative to a reference
// point, then three of colour. Moving it out of the viewport keeps the shapes in
// one place and lets the render check build exactly what the app builds.

inline void appendLine(std::vector<float>& data, const Vec3& origin, const Vec3& a, const Vec3& b,
                       const glm::vec3& color, float alpha = 1.0f)
{
    const Vec3 points[2] = {a, b};
    for (const Vec3& point : points) {
        const Vec3 local = point - origin;
        data.push_back(static_cast<float>(local.x));
        data.push_back(static_cast<float>(local.y));
        data.push_back(static_cast<float>(local.z));
        data.push_back(color.r);
        data.push_back(color.g);
        data.push_back(color.b);
        data.push_back(alpha);
    }
}

/// A filled triangle, for the previews that read as volume rather than as an
/// outline. Alpha below one lets the model show through, which is what a box
/// being drawn needs: an opaque fill would hide the face it is standing on.
inline void appendTriangle(std::vector<float>& data, const Vec3& origin, const Vec3& a,
                           const Vec3& b, const Vec3& c, const glm::vec3& color,
                           float alpha = 1.0f)
{
    const Vec3 points[3] = {a, b, c};
    for (const Vec3& point : points) {
        const Vec3 local = point - origin;
        data.push_back(static_cast<float>(local.x));
        data.push_back(static_cast<float>(local.y));
        data.push_back(static_cast<float>(local.z));
        data.push_back(color.r);
        data.push_back(color.g);
        data.push_back(color.b);
        data.push_back(alpha);
    }
}

/// A dashed line between two world points. Dashes and gaps are fixed in screen
/// pixels — `pixel` is the world size of one screen pixel at the line's depth —
/// so the pattern reads the same at every zoom level. The span is clipped to
/// about a viewport either side of its middle, which keeps a model-wide
/// reference line from producing a huge number of dashes from close in.
inline void appendDashedLine(std::vector<float>& data, const Vec3& origin, const Vec3& from,
                             const Vec3& to, double pixel, const glm::vec3& color,
                             float alpha = 1.0f, double stride = 1.8)
{
    const Vec3 delta = to - from;
    double length = glm::length(delta);
    if (length <= 1e-12) return;

    const Vec3 direction = delta / length;
    const Vec3 middle = 0.5 * (from + to);
    const double limit = pixel * 1600.0;
    Vec3 start = from;
    if (length > limit * 2.0) {
        start = middle - direction * limit;
        length = limit * 2.0;
    }

    const double dash = std::max(pixel * 6.0, 1e-12);
    const double step = dash * stride;
    for (double offset = 0.0; offset < length; offset += step) {
        const double tail = std::min(offset + dash, length);
        appendLine(data, origin, start + direction * offset, start + direction * tail, color,
                   alpha);
    }
}

inline void appendCircle(std::vector<float>& data, const Vec3& origin, const Vec3& center,
                         double radius, const Vec3& normal, const glm::vec3& color)
{
    constexpr int kSegments = 16;
    const Vec3 helper = std::abs(normal.z) < 0.9 ? Vec3(0.0, 0.0, 1.0) : Vec3(0.0, 1.0, 0.0);
    const Vec3 u = glm::normalize(glm::cross(normal, helper));
    const Vec3 v = glm::normalize(glm::cross(normal, u));

    for (int i = 0; i < kSegments; ++i) {
        const double first =
            6.2831853071795864769 * static_cast<double>(i) / static_cast<double>(kSegments);
        const double second =
            6.2831853071795864769 * static_cast<double>(i + 1) / static_cast<double>(kSegments);
        const Vec3 a = center + radius * (std::cos(first) * u + std::sin(first) * v);
        const Vec3 b = center + radius * (std::cos(second) * u + std::sin(second) * v);
        appendLine(data, origin, a, b, color);
    }
}

inline void appendDisc(std::vector<float>& data, const Vec3& origin, const Vec3& center,
                       double radius, const Vec3& normal, const glm::vec3& color,
                       float alpha = 1.0f)
{
    constexpr int kSegments = 24;
    const Vec3 helper = std::abs(normal.z) < 0.9 ? Vec3(0.0, 0.0, 1.0) : Vec3(0.0, 1.0, 0.0);
    const Vec3 u = glm::normalize(glm::cross(normal, helper));
    const Vec3 v = glm::normalize(glm::cross(normal, u));

    const auto appendPoint = [&data, &color, &origin, alpha](const Vec3& point) {
        const Vec3 local = point - origin;
        data.push_back(static_cast<float>(local.x));
        data.push_back(static_cast<float>(local.y));
        data.push_back(static_cast<float>(local.z));
        data.push_back(color.r);
        data.push_back(color.g);
        data.push_back(color.b);
        data.push_back(alpha);
    };

    for (int i = 0; i < kSegments; ++i) {
        const double first =
            6.2831853071795864769 * static_cast<double>(i) / static_cast<double>(kSegments);
        const double second =
            6.2831853071795864769 * static_cast<double>(i + 1) / static_cast<double>(kSegments);
        appendPoint(center);
        appendPoint(center + radius * (std::cos(first) * u + std::sin(first) * v));
        appendPoint(center + radius * (std::cos(second) * u + std::sin(second) * v));
    }
}

/// A snap marker: a disc in the inference's own colour inside a thin dark ring.
/// The ring is what makes it read on both the pale grid and a dark solid — the
/// colour alone either washed out or lost its edge. `radius` and `ringRadius` are
/// world sizes with the ring a pixel or so larger, so the outline keeps its
/// weight on screen at every zoom level.
inline void appendPointMarker(std::vector<float>& lines, std::vector<float>& fill,
                             const Vec3& origin, const Vec3& center, double radius,
                             double ringRadius, const Vec3& normal, const glm::vec3& color,
                             const glm::vec3& ringColor)
{
    if (ringRadius > radius) appendDisc(fill, origin, center, ringRadius, normal, ringColor);
    appendDisc(fill, origin, center, radius, normal, color);
    appendCircle(lines, origin, center, radius, normal, color);
}

}  // namespace overlay
}  // namespace wb
