#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Tape Measure
// ---------------------------------------------------------------------------

void TapeMeasureTool::activate()
{
    hasStart_ = false;
    hasSpan_ = false;
    measured_ = 0.0;
    snap_ = SnapHit{};
    placementPlane_ = ShapePlane{};
    dimensionOffset_ = Vec3(0.0);
    dimensionPlaceable_ = false;
    preview_.clear();
}

void TapeMeasureTool::hover(const InferQuery& query)
{
    preview_.clear();

    if (hasSpan_) {
        // The span is settled; the cursor now pulls the dimension line away from
        // it. Only the part of the move across the span counts, so the line stays
        // parallel to what it measures however far along the span the cursor is.
        const Vec3 middle = (spanStart_ + spanEnd_) * 0.5;
        snap_ = dimensionCursor(query, middle);
        if (!snap_.valid) {
            dimensionOffset_ = Vec3(0.0);
            dimensionPlaceable_ = false;
            return;
        }

        const double pixels = query.camera ? query.camera->worldPerPixelAt(middle) : 0.0;
        dimensionOffset_ = liftAcrossSpan(spanStart_, spanEnd_, snap_.point, pixels,
                                          &dimensionPlaceable_);

        if (dimensionPlaceable_) {
            // Paired like every tool preview: the two extension lines and the
            // dimension line between them.
            preview_.push_back(spanStart_);
            preview_.push_back(spanStart_ + dimensionOffset_);
            preview_.push_back(spanEnd_);
            preview_.push_back(spanEnd_ + dimensionOffset_);
            preview_.push_back(spanStart_ + dimensionOffset_);
            preview_.push_back(spanEnd_ + dimensionOffset_);
        }
        return;
    }

    InferQuery local = query;
    local.anchor = hasStart_ ? &start_ : nullptr;
    snap_ = infer(local);
    if (hasStart_) snap_ = planeFallback(local, placementPlane_, snap_);

    if (hasStart_ && snap_.valid) {
        preview_.push_back(start_);
        preview_.push_back(snap_.point);
    }
}

bool TapeMeasureTool::click(const InferQuery& query)
{
    hover(query);
    if (!snap_.valid) return false;

    if (hasSpan_) {
        if (dimensionPlaceable_) {
            const bool changed = document_.addDimension(spanStart_, spanEnd_, dimensionOffset_);
            hasSpan_ = false;
            dimensionOffset_ = Vec3(0.0);
            dimensionPlaceable_ = false;
            preview_.clear();
            return changed;
        }
        // Back on the line there is nothing to lift, so the click is the start
        // of the next measurement instead of being swallowed by the pending
        // dimension.
        hasSpan_ = false;
        dimensionOffset_ = Vec3(0.0);
        measured_ = 0.0;
        start_ = snap_.point;
        placementPlane_ = planeAt(query, snap_);
        hasStart_ = true;
        return false;
    }

    if (!hasStart_) {
        start_ = snap_.point;
        placementPlane_ = planeAt(query, snap_);
        hasStart_ = true;
        return false;
    }

    const double distance = glm::distance(start_, snap_.point);
    if (distance <= kWeldTolerance) return false;

    const Vec3 end = snap_.point;
    const bool changed = document_.addGuide(start_, end);
    measured_ = distance;
    // Ctrl asks for the measurement to be kept: the span stays held so the next
    // move can pull a dimension out of it. Without it the tool measures and
    // resets, exactly as it did before dimensions existed.
    hasSpan_ = keepDimension_;
    if (hasSpan_) {
        spanStart_ = start_;
        spanEnd_ = end;
        dimensionOffset_ = Vec3(0.0);
        dimensionPlaceable_ = false;
    }
    hasStart_ = false;
    placementPlane_ = ShapePlane{};
    preview_.clear();
    return changed;
}

Prompt TapeMeasureTool::prompt(Unit unit) const
{
    if (hasStart_)
        return {"Tape Measure: %1 - click the end point to leave a guide", nullptr,
                formatLength(distance(), unit)};
    if (hasSpan_ && dimensionPlaceable_)
        return {"Tape Measure: %1 - click to place the dimension, Esc for the guide only",
                nullptr, formatLength(measured_, unit)};
    if (hasSpan_)
        return {"Tape Measure: %1 - move off the line to place the dimension, or click to "
                "measure again",
                nullptr, formatLength(measured_, unit)};
    if (measured_ > kGeometryEpsilon)
        return {"Tape Measure: %1 - click the next start point", nullptr,
                formatLength(measured_, unit)};
    return {"Tape Measure: click the start point"};
}

}  // namespace wb
