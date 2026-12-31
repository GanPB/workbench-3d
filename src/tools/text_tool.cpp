#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Text
// ---------------------------------------------------------------------------

void TextTool::activate()
{
    clearPending();
    snap_ = SnapHit{};
}

void TextTool::hover(const InferQuery& query)
{
    if (!hasAnchor_) {
        snap_ = infer(query);
        return;
    }
    const ShapePlane placementPlane = cameraPlaneAt(query, anchor_);
    snap_ = planeSnap(query, placementPlane, &anchor_);
}

bool TextTool::click(const InferQuery& query)
{
    hover(query);
    if (!snap_.valid) return false;

    if (!hasAnchor_) {
        anchor_ = snap_.point;
        lineEnd_ = anchor_;
        hasAnchor_ = true;
        return false;
    }

    // The second click ends the line. Landing back on the point is allowed and
    // makes a label with no leader, the same as typing into the measurements box.
    if (glm::distance(snap_.point, anchor_) > kWeldTolerance) {
        lineEnd_ = snap_.point;
        hasLine_ = true;
    } else {
        lineEnd_ = anchor_;
        hasLine_ = false;
    }
    return false;
}

void TextTool::clearPending()
{
    hasAnchor_ = false;
    hasLine_ = false;
}

bool TextTool::setText(const std::string& text)
{
    if (!hasAnchor_ || text.empty()) return false;

    // The line is part of the label, not just the gesture: it is stored as the
    // leader so the text keeps its distance from the point it describes.
    const bool changed =
        hasLine_ ? document_.addText(anchor_, lineEnd_, text) : document_.addText(anchor_, text);
    clearPending();
    return changed;
}

Prompt TextTool::prompt() const
{
    if (!hasAnchor_) return {"Text: click the point to label"};
    if (!hasLine_) return {"Text: click where the label goes"};
    return {"Text: type the label and press Enter"};
}

}  // namespace wb
