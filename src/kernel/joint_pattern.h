#pragma once

#include "types.h"

#include <vector>

namespace wb {

/// The repeated board-edge joint families. Through dovetail cuts a row of
/// flared sockets across the end face; box/finger cuts alternating straight
/// fingers. Both fill the face from the reference edge to the far edge, so the
/// mating board can be cut with the exact complement.
enum class JointPatternKind { ThroughDovetail, BoxJoint };

enum class JointPatternRefusal {
    None,
    InvalidSettings,
    DoesNotFit,
    Overlap,
};

/// A repeated joint pattern laid out in 2D on the joint face: u runs along the
/// reference edge from 0 to `width`, v runs inward from the reference edge to
/// `height`. `tailWidth` is the socket width at the reference edge (or the
/// finger width for a box joint); `pinWidth` is the gap between sockets when
/// not fitting evenly. With `fitEvenly` the row is divided evenly across the
/// face instead. With custom widths, `start` places the row's first mouth at
/// that u inset; a negative value centres the row. `complement` returns the
/// mating board's sockets: the gaps across the whole face, inset by the
/// dovetail flare where the sockets flare.
struct JointPatternSettings {
    JointPatternKind kind = JointPatternKind::BoxJoint;
    int count = 4;
    double width = 0.0;
    double height = 0.0;
    double tailWidth = 0.0;
    double pinWidth = 0.0;
    double angleDegrees = 10.0;
    bool fitEvenly = true;
    bool complement = false;
    /// First mouth's inset from u = 0 for a custom-width row; negative centres
    /// the row. Ignored when `fitEvenly` is true.
    double start = -1.0;
};

struct JointPattern {
    std::vector<std::vector<glm::dvec2>> sockets;
};

/// One socket laid out on the joint face: its mouth span along u at v = 0 and
/// its far span at v = height. The mate is the complement of these spans.
struct JointPatternPiece {
    double mouthLow = 0.0;
    double mouthHigh = 0.0;
    double farLow = 0.0;
    double farHigh = 0.0;
};

/// Generates the socket polygons for one board face. Each polygon is wound
/// consistently in the (u, v) face frame and stays inside [0,width] x
/// [0,height]. Returns no sockets with `refusal` set when the count, widths or
/// angle cannot fit; never returns a partial pattern.
JointPattern jointPattern2D(const JointPatternSettings& settings,
                            JointPatternRefusal* refusal = nullptr);

/// Builds the complementary sockets from an already laid out primary row: the
/// gaps across the full face at the mouth and at the far side, inset by the
/// primary pieces' flare. Used both by jointPattern2D and to mate against a
/// pattern cut already present in a saved document.
JointPattern jointComplementFromPieces(double width, double height,
                                       const std::vector<JointPatternPiece>& pieces,
                                       JointPatternRefusal* refusal = nullptr);

}  // namespace wb
