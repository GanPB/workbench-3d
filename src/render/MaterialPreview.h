#pragma once

#include <vector>

#include "model/document.h"

namespace wb {

/// One finish seen from every direction, sampled on a cylinder around the
/// preview ball: columns are compass angles (column 0 looks along +Z, angles
/// grow toward +X), rows run from the +Y pole to the -Y pole. Built once per
/// material, it lets a frame at any turn angle be a cheap lookup instead of a
/// full re-evaluation of the texture maths (which mirrors the solid fragment
/// shader). No Qt, no GL, no window.
struct MaterialPreviewCylinder {
    int columns = 0;
    int rows = 0;
    /// Row-major RGBA8, `columns` x `rows` entries, each colour 0..255.
    std::vector<unsigned char> rgba;
};

/// Samples `material` onto the cylinder. `columns` and `rows` set the detail;
/// a preview about 76 px across wants 128 x 64, and 256 x 128 for a 2x display.
MaterialPreviewCylinder buildMaterialPreviewCylinder(const Material& material, int columns,
                                                     int rows);

/// Draws the lit sphere turned by `yawRadians` about its vertical axis into an
/// RGBA8 buffer of `size` x `size` pixels, row-major with the top row first.
/// The finish is looked up in `cylinder`, so the grain, courses and tiles stay
/// stuck to the ball as it turns; the light and the silhouette stay in view
/// space. Zero draws the sphere in its starting pose.
void renderMaterialPreview(const MaterialPreviewCylinder& cylinder, int size,
                           std::vector<unsigned char>& rgba, double yawRadians = 0.0);

/// Draws a flat sample of `material` into an RGBA8 buffer of `width` x `height`
/// pixels, row-major with the top row first. Used for the texture behind a
/// material button in the Materials card, with the same maths as the solid
/// shader so the button shows the finish it applies.
void renderMaterialTile(const Material& material, int width, int height,
                        std::vector<unsigned char>& rgba);

}  // namespace wb
