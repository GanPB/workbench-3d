#pragma once

#include <glm/glm.hpp>

namespace wb {

/// The kernel works in double precision. Only vertex buffers handed to the GPU
/// are narrowed to float.
using Vec3 = glm::dvec3;

/// Which group or component definition an annotation belongs to. `None` is a
/// document-level annotation; a group or component annotation is stored in the
/// document's world frame and written into that object's SketchUp definition on
/// export.
struct AnnotationOwner {
    enum class Kind { None, Group, Component };
    Kind kind = Kind::None;
    int id = -1;

    bool operator==(const AnnotationOwner& other) const
    {
        return kind == other.kind && (kind == Kind::None || id == other.id);
    }
    bool operator!=(const AnnotationOwner& other) const { return !(*this == other); }
};

/// A straight edge between two points. Geometry that is not part of a face yet
/// (a line drawn in empty space) is stored as segments until a loop closes.
struct Segment {
    Vec3 a{0.0};
    Vec3 b{0.0};
    /// Drawn as dashes rather than a solid line. Protractor guides set it so a
    /// measured angle reads as reference instead of drawn geometry; every other
    /// segment leaves it false.
    bool dotted = false;
    /// The group or component definition this guide belongs to; only guides use
    /// it, loose edges leave it at the default.
    AnnotationOwner owner{};

    Segment() = default;
    Segment(const Vec3& start, const Vec3& finish, bool dashed = false,
            const AnnotationOwner& belongsTo = {})
        : a(start), b(finish), dotted(dashed), owner(belongsTo)
    {
    }
};

/// The kind of annotation an owner can be attached to.
enum class AnnotationKind { Guide, Point, Text, Dimension };

/// A point drawn on its own: a marker the user can select, move and erase. It
/// is not part of a mesh, so it never splits, cuts or pushes anything; it exists
/// to hold a location the user cares about, and other geometry can snap to it.
struct PointMarker {
    Vec3 position{0.0};
    AnnotationOwner owner;
};

/// A measured annotation: the span between two model points, plus the offset
/// that lifts its dimension line clear of them. It is not mesh geometry — it
/// never snaps, cuts or pushes — but it stays with the document, can be picked
/// and deleted, and draws its length in the project unit.
///
/// `offset` is added to both anchors: the dimension line runs from `a + offset`
/// to `b + offset`, and an extension line joins each anchor to it. Keeping the
/// offset as a vector rather than a distance and a side is what makes it work
/// for a span in any plane without storing that plane.
struct Dimension {
    Vec3 a{0.0};
    Vec3 b{0.0};
    Vec3 offset{0.0};
    AnnotationOwner owner;

    double length() const { return glm::length(b - a); }
};

/// Tolerance for exact-ish geometric comparisons (small lengths, zero vectors).
inline constexpr double kGeometryEpsilon = 1e-9;

/// Loose linear tolerance for coplanarity, on-edge and near-point tests. The
/// kernel used to mix 1e-7 and 1e-6 in these checks; use this constant so the
/// same distance means the same thing everywhere.
inline constexpr double kPlaneTolerance = 1e-7;

/// Determinant tolerance for 2D orientation, signed area and cross products:
/// values at or below this read as zero.
inline constexpr double kOrientationEpsilon = 1e-12;

/// How far two unit normals may point apart and still read as parallel
/// (`|dot| >= 1 - kParallelTolerance`).
inline constexpr double kParallelTolerance = 1e-6;

/// Distance at which two vertices are considered the same point when drawing.
/// 1e-6 world units is 1 micrometre at 1 unit = 1 metre: far below anything a
/// user can click, far above floating point noise.
inline constexpr double kWeldTolerance = 1e-6;

}  // namespace wb
