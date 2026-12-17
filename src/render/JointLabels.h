#pragma once

#include <QPainter>

#include <vector>

#include "kernel/types.h"
#include "model/camera.h"
#include "units/units.h"

namespace wb {

/// One placement readout: the clear space between the joint's footprint and the
/// face's edge, as the two world points and the distance between them. The
/// viewport converts the tool's own `JointGap` into this, so the drawing code
/// stays free of `tools/`.
struct PlacementGap {
    Vec3 from{0.0};
    Vec3 to{0.0};
    double distance = 0.0;
};

/// Draws a readout per gap — a rounded box holding the distance in the
/// project's units, with a dotted leader back to the gap — outside the
/// footprint's own screen area, so the boxes never cover the preview they
/// describe. Split out of the viewport so the drawing can be painted into an
/// image and checked without a window.
void drawJointPlacementLabels(QPainter& painter, const Camera& camera,
                              const std::vector<Vec3>& footprint,
                              const std::vector<PlacementGap>& gaps, Unit unit, int width,
                              int height);

}  // namespace wb
