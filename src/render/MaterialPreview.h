#pragma once

#include <vector>

#include "model/document.h"

namespace wb {

/// Draws a lit sphere finished with `material` into an RGBA8 buffer of
/// `size` x `size` pixels, row-major with the top row first. The texture maths
/// mirrors the solid fragment shader, so the preview shows the same grain,
/// bricks, tiles and patterns the viewport draws. No Qt, no GL, no window.
void renderMaterialPreview(const Material& material, int size, std::vector<unsigned char>& rgba);

}  // namespace wb
