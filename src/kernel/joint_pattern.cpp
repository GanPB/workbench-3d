#include "kernel/joint_pattern.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace wb {
namespace {

struct Span {
    double low = 0.0;
    double high = 0.0;
};

}  // namespace

JointPattern jointComplementFromPieces(double width, double height,
                                       const std::vector<JointPatternPiece>& pieces,
                                       JointPatternRefusal* refusal)
{
    const auto refuse = [refusal](JointPatternRefusal reason) {
        if (refusal) *refusal = reason;
        return JointPattern{};
    };
    if (refusal) *refusal = JointPatternRefusal::None;
    if (pieces.empty()) return refuse(JointPatternRefusal::InvalidSettings);

    // The mating board gets what the first board did not: every gap across the
    // full face at the mouth, and its matching gap at the far side. For a
    // dovetail those gaps narrow toward the far edge as the tails flare.
    std::vector<Span> bottomGaps;
    std::vector<Span> topGaps;
    bottomGaps.reserve(pieces.size() + 1);
    topGaps.reserve(pieces.size() + 1);
    double bottomCursor = 0.0;
    double topCursor = 0.0;
    for (const JointPatternPiece& piece : pieces) {
        bottomGaps.push_back({bottomCursor, piece.mouthLow});
        topGaps.push_back({topCursor, piece.farLow});
        bottomCursor = piece.mouthHigh;
        topCursor = piece.farHigh;
    }
    bottomGaps.push_back({bottomCursor, width});
    topGaps.push_back({topCursor, width});

    JointPattern result;
    result.sockets.reserve(bottomGaps.size());
    for (std::size_t i = 0; i < bottomGaps.size(); ++i) {
        const Span& bottom = bottomGaps[i];
        const Span& top = topGaps[i];
        const bool bottomEmpty = bottom.high - bottom.low <= kGeometryEpsilon;
        const bool topEmpty = top.high - top.low <= kGeometryEpsilon;
        // A box joint fitted evenly starts flush with one edge, so that first
        // gap is empty at both ends. It is not a socket; skipping it leaves the
        // matching fingers and gaps without refusing the whole complement.
        if (bottomEmpty && topEmpty) continue;
        // A gap that narrows to nothing at one end is a triangular socket: the
        // flared tail's far corner touching the board edge makes an end gap
        // that is empty at the far side and open at the mouth. Cut it as a
        // triangle instead of refusing the exact-fit row.
        if (topEmpty) {
            result.sockets.push_back({
                {bottom.low, 0.0},
                {bottom.high, 0.0},
                {top.low, height},
            });
        } else if (bottomEmpty) {
            result.sockets.push_back({
                {bottom.low, 0.0},
                {top.high, height},
                {top.low, height},
            });
        } else {
            result.sockets.push_back({
                {bottom.low, 0.0},
                {bottom.high, 0.0},
                {top.high, height},
                {top.low, height},
            });
        }
    }
    if (result.sockets.empty()) return refuse(JointPatternRefusal::Overlap);
    return result;
}

JointPattern jointPattern2D(const JointPatternSettings& settings, JointPatternRefusal* refusal)
{
    const auto refuse = [refusal](JointPatternRefusal reason) {
        if (refusal) *refusal = reason;
        return JointPattern{};
    };
    if (refusal) *refusal = JointPatternRefusal::None;

    if (settings.count < 1 || !(settings.width > kGeometryEpsilon) ||
        !(settings.height > kGeometryEpsilon)) {
        return refuse(JointPatternRefusal::InvalidSettings);
    }

    const bool dovetail = settings.kind == JointPatternKind::ThroughDovetail;
    double flare = 0.0;
    if (dovetail) {
        const double angle = std::clamp(settings.angleDegrees, 1.0, 60.0) *
                             std::numbers::pi / 180.0;
        flare = settings.height * std::tan(angle);
        if (!(flare > 0.0) || !std::isfinite(flare)) {
            return refuse(JointPatternRefusal::InvalidSettings);
        }
    }

    std::vector<Span> mouths;
    mouths.reserve(static_cast<std::size_t>(settings.count));

    if (settings.fitEvenly) {
        if (settings.kind == JointPatternKind::BoxJoint) {
            const double unit = settings.width / (2.0 * settings.count);
            if (!(unit > kGeometryEpsilon)) return refuse(JointPatternRefusal::DoesNotFit);
            for (int i = 0; i < settings.count; ++i) {
                mouths.push_back({2.0 * i * unit, (2.0 * i + 1.0) * unit});
            }
        } else {
            // Fit evenly leaves a pin at each edge and between every tail. The
            // tail narrows at the mouth by the flare so its far side still has
            // clear pin space beside it.
            const double pitch = settings.width / settings.count;
            const double farGap = pitch * 0.35;
            const double farWidth = pitch - farGap;
            const double mouthWidth = farWidth - 2.0 * flare;
            if (!(mouthWidth > kGeometryEpsilon) || !(farGap > kGeometryEpsilon)) {
                return refuse(JointPatternRefusal::DoesNotFit);
            }
            for (int i = 0; i < settings.count; ++i) {
                const double centre = (i + 0.5) * pitch;
                mouths.push_back({centre - mouthWidth * 0.5, centre + mouthWidth * 0.5});
            }
        }
    } else {
        if (!(settings.tailWidth > kGeometryEpsilon) ||
            !(settings.pinWidth > kGeometryEpsilon)) {
            return refuse(JointPatternRefusal::InvalidSettings);
        }
        const double span = settings.count * settings.tailWidth +
                            (settings.count - 1) * settings.pinWidth;
        if (span > settings.width + kGeometryEpsilon) return refuse(JointPatternRefusal::DoesNotFit);
        double margin = (settings.width - span) * 0.5;
        if (settings.start >= 0.0) {
            if (settings.start > settings.width - span + kGeometryEpsilon) {
                return refuse(JointPatternRefusal::DoesNotFit);
            }
            margin = settings.start;
        }
        for (int i = 0; i < settings.count; ++i) {
            const double low = margin + i * (settings.tailWidth + settings.pinWidth);
            mouths.push_back({low, low + settings.tailWidth});
        }
    }

    std::vector<JointPatternPiece> pieces;
    pieces.reserve(mouths.size());
    for (const Span& mouth : mouths) {
        Span far = mouth;
        if (dovetail) {
            far.low -= flare;
            far.high += flare;
        }
        if (mouth.low < -kGeometryEpsilon || mouth.high > settings.width + kGeometryEpsilon ||
            far.low < -kGeometryEpsilon || far.high > settings.width + kGeometryEpsilon) {
            return refuse(JointPatternRefusal::DoesNotFit);
        }
        if (!pieces.empty() && far.low <= pieces.back().farHigh + kGeometryEpsilon) {
            return refuse(JointPatternRefusal::Overlap);
        }
        pieces.push_back({mouth.low, mouth.high, far.low, far.high});
    }
    if (pieces.empty()) return refuse(JointPatternRefusal::InvalidSettings);

    // A dovetail row whose far flare reaches both face edges at once leaves no
    // pin at either edge and a zero-width socket on both sides, which the cut
    // cannot build cleanly. Refuse it so the card asks for smaller widths or a
    // lower angle instead of producing broken geometry.
    if (dovetail && pieces.front().farLow <= kWeldTolerance &&
        pieces.back().farHigh >= settings.width - kWeldTolerance) {
        return refuse(JointPatternRefusal::DoesNotFit);
    }

    if (!settings.complement) {
        JointPattern result;
        result.sockets.reserve(pieces.size());
        for (const JointPatternPiece& piece : pieces) {
            result.sockets.push_back({
                {piece.mouthLow, 0.0},
                {piece.mouthHigh, 0.0},
                {piece.farHigh, settings.height},
                {piece.farLow, settings.height},
            });
        }
        return result;
    }

    return jointComplementFromPieces(settings.width, settings.height, pieces, refusal);
}

}  // namespace wb
