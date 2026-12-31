#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Editing a placed dimension
// ---------------------------------------------------------------------------

bool DimensionEditTool::begin(int index, Part part)
{
    cancel();
    if (index < 0 || index >= static_cast<int>(document_.dimensions().size())) return false;
    if (part == Part::None) return false;

    index_ = index;
    part_ = part;
    candidate_ = document_.dimensions()[index];
    active_ = true;
    return true;
}

void DimensionEditTool::cancel()
{
    index_ = -1;
    part_ = Part::None;
    active_ = false;
    candidate_ = Dimension{};
}

bool DimensionEditTool::hover(const InferQuery& query)
{
    if (!active_ || !query.camera) return false;
    const Dimension before = candidate_;

    if (part_ == Part::Line) {
        // The line is pulled by the cursor across the span, the same rule the
        // tape measure uses when it first places one.
        const Vec3 middle = (candidate_.a + candidate_.b) * 0.5;
        const SnapHit hit = dimensionCursor(query, middle);
        if (!hit.valid) return false;
        bool enough = false;
        const Vec3 lift = liftAcrossSpan(candidate_.a, candidate_.b, hit.point,
                                         query.camera->worldPerPixelAt(middle), &enough);
        if (enough) candidate_.offset = lift;
    } else {
        // An end only moves onto real geometry or the ground, so a dimension
        // cannot be let go of something by clicking empty space.
        const SnapHit hit = infer(query);
        if (!hit.valid) return false;

        const Vec3 oldSpan = candidate_.b - candidate_.a;
        const double oldLength = glm::length(oldSpan);
        if (part_ == Part::AnchorA)
            candidate_.a = hit.point;
        else
            candidate_.b = hit.point;
        if (glm::distance(candidate_.a, candidate_.b) <= kWeldTolerance) {
            candidate_ = before;
            return false;
        }

        // Keep the clearance and the side: the lift's part along the new span
        // would tilt the line off parallel, so only its part across survives,
        // scaled back to the distance it had before.
        const Vec3 span = candidate_.b - candidate_.a;
        const Vec3 unit = span / glm::length(span);
        Vec3 lift = candidate_.offset;
        lift -= unit * glm::dot(lift, unit);
        const double across = glm::length(lift);
        if (across > kGeometryEpsilon) {
            const Vec3 oldUnit = oldLength > kGeometryEpsilon ? oldSpan / oldLength : Vec3(0.0);
            const double clearance = glm::length(candidate_.offset -
                                                 oldUnit * glm::dot(candidate_.offset, oldUnit));
            // A dimension placed with no clearance has none to keep; the lift
            // itself is already across the new span, so it is left alone.
            candidate_.offset = clearance > kGeometryEpsilon ? lift * (clearance / across) : lift;
        }
    }

    return glm::distance(before.a, candidate_.a) > kGeometryEpsilon ||
           glm::distance(before.b, candidate_.b) > kGeometryEpsilon ||
           glm::distance(before.offset, candidate_.offset) > kGeometryEpsilon;
}

bool DimensionEditTool::commit()
{
    if (!active_) return false;
    const int index = index_;
    const Dimension dimension = candidate_;
    cancel();
    return document_.setDimension(index, dimension);
}

}  // namespace wb
