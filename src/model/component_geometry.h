#pragma once

#include <functional>

#include "model/document.h"

namespace wb {

/// Calls `visit` for `componentId` at `base` and then for every child
/// component placement nested inside that definition, with the composed world
/// transform. A nested placement's transform maps the child definition's base
/// coordinates into its parent definition's base coordinates, so composing the
/// parent transform with it gives the child's place in the world. Cycles are
/// ignored defensively even though the document refuses to create them.
void forEachComponentOccurrence(
    const Document& document, int componentId, const InstanceTransform& base,
    const std::function<void(const Component&, const InstanceTransform&)>& visit);

/// Calls `visit` once for every explicitly rendered component occurrence and
/// names the placement id that selecting or highlighting it should use. The
/// base mesh triangles are not visited; they are the implicit base geometry of
/// each definition. Top-level placements expand their whole nested tree under
/// the top-level placement's id; each definition's own base body expands its
/// non-base nested children as their own placements. Nested base occurrences
/// are skipped in the base body because their geometry is already the base
/// mesh.
void forEachRenderedComponentOccurrence(
    const Document& document,
    const std::function<void(const Component&, int instanceId,
                             const InstanceTransform& world)>& visit);

}  // namespace wb
