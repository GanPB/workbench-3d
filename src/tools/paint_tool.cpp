#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Paint
// ---------------------------------------------------------------------------

void PaintTool::activate()
{
    hoveredFace_ = -1;
}

void PaintTool::findFace(const InferQuery& query)
{
    hoveredFace_ = -1;
    if (!query.camera || !query.mesh) return;
    hoveredFace_ = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
}

void PaintTool::hover(const InferQuery& query) { findFace(query); }

bool PaintTool::click(const InferQuery& query)
{
    findFace(query);
    if (!query.mesh || !query.camera) return false;
    // A linked placement is painted whole through its component definition,
    // the same as a click on the definition's own base faces. Inside an open
    // component the click stays on the single face being edited.
    if (document_.activeComponent() < 0) {
        const InstancePick instance =
            pickComponentInstance(document_, *query.mesh, *query.camera, query.screen,
                                  hoveredFace_);
        if (instance.instanceId >= 0) {
            const ComponentInstance* linked = document_.componentInstance(instance.instanceId);
            if (linked) {
                return document_.applyMaterial(document_.componentFaces(linked->componentId),
                                               material_);
            }
        }
    }
    if (hoveredFace_ < 0) return false;
    if (document_.activeComponent() < 0) {
        const int component = document_.componentIdForFace(hoveredFace_);
        if (component >= 0) {
            return document_.applyMaterial(document_.componentFaces(component), material_);
        }
    }
    return document_.applyMaterial({hoveredFace_}, material_);
}

Prompt PaintTool::prompt() const
{
    return {"Paint: click a face or a component to fill it with the chosen colour or texture"};
}

}  // namespace wb
