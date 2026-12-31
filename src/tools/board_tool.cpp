#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Board
// ---------------------------------------------------------------------------

const char* boardPresetName(BoardPreset preset)
{
    switch (preset) {
        case BoardPreset::OneByTwo: return "1x2";
        case BoardPreset::OneByThree: return "1x3";
        case BoardPreset::OneByFour: return "1x4";
        case BoardPreset::OneBySix: return "1x6";
        case BoardPreset::TwoByTwo: return "2x2";
        case BoardPreset::TwoByThree: return "2x3";
        case BoardPreset::TwoByFour: return "2x4";
        case BoardPreset::TwoBySix: return "2x6";
        case BoardPreset::FourByFour: return "4x4";
        case BoardPreset::Plywood12: return "Plywood 12";
        case BoardPreset::Plywood18: return "Plywood 18";
        case BoardPreset::Plywood25: return "Plywood 25";
    }
    return "2x4";
}

double boardPresetThickness(BoardPreset preset)
{
    switch (preset) {
        case BoardPreset::OneByTwo:
        case BoardPreset::OneByThree:
        case BoardPreset::OneByFour:
        case BoardPreset::OneBySix: return 0.019;
        case BoardPreset::TwoByTwo:
        case BoardPreset::TwoByThree:
        case BoardPreset::TwoByFour:
        case BoardPreset::TwoBySix: return 0.038;
        case BoardPreset::FourByFour: return 0.089;
        case BoardPreset::Plywood12: return 0.012;
        case BoardPreset::Plywood18: return 0.018;
        case BoardPreset::Plywood25: return 0.025;
    }
    return 0.038;
}

double boardPresetWidth(BoardPreset preset)
{
    switch (preset) {
        case BoardPreset::OneByTwo:
        case BoardPreset::TwoByTwo: return 0.038;
        case BoardPreset::OneByThree:
        case BoardPreset::TwoByThree: return 0.064;
        case BoardPreset::OneByFour:
        case BoardPreset::TwoByFour:
        case BoardPreset::FourByFour: return 0.089;
        case BoardPreset::OneBySix:
        case BoardPreset::TwoBySix: return 0.140;
        case BoardPreset::Plywood12:
        case BoardPreset::Plywood18:
        case BoardPreset::Plywood25: return 1.220;
    }
    return 0.089;
}

double boardPresetLength(BoardPreset preset)
{
    switch (preset) {
        case BoardPreset::Plywood12:
        case BoardPreset::Plywood18:
        case BoardPreset::Plywood25: return 2.440;
        default: return 0.0;
    }
}

void BoardTool::activate()
{
    hasPoint_ = false;
    snap_ = SnapHit{};
    preview_.clear();
}

void BoardTool::setPreset(BoardPreset preset)
{
    // A sheet preset carries its own length; going back to lumber restores the
    // 1.2 m default so a 2.44 m sheet length does not carry over.
    const double sheetLength = boardPresetLength(preset);
    if (sheetLength > 0.0)
        length_ = sheetLength;
    else if (boardPresetLength(preset_) > 0.0)
        length_ = 1.2;
    preset_ = preset;
    updatePreview();
}

void BoardTool::cyclePreset(int step)
{
    int index = static_cast<int>(preset_) + (step < 0 ? -1 : 1);
    index = (index % kBoardPresetCount + kBoardPresetCount) % kBoardPresetCount;
    setPreset(static_cast<BoardPreset>(index));
}

double BoardTool::thickness() const { return boardPresetThickness(preset_); }
double BoardTool::width() const { return boardPresetWidth(preset_); }

void BoardTool::hover(const InferQuery& query)
{
    if (!query.camera) {
        snap_ = SnapHit{};
        hasPoint_ = false;
        preview_.clear();
        return;
    }
    snap_ = infer(query);
    hasPoint_ = snap_.valid;
    if (hasPoint_) point_ = snap_.point;
    updatePreview();
}

bool BoardTool::click(const InferQuery& query)
{
    hover(query);
    if (!hasPoint_) return false;
    return place();
}

bool BoardTool::previewLength(double length)
{
    if (stockLengthSnap_) length = snapToNextStockLength(length);
    if (!(length > kWeldTolerance)) return false;
    length_ = length;
    updatePreview();
    return true;
}

bool BoardTool::applyLength(double length)
{
    if (!previewLength(length)) return false;
    if (!hasPoint_) return false;
    return place();
}

void BoardTool::updatePreview()
{
    preview_.clear();
    if (!hasPoint_) return;

    const double halfWidth = width() * 0.5;
    const Vec3 low(point_.x, point_.y - halfWidth, point_.z);
    const Vec3 high = low + Vec3(length_, width(), thickness());
    const Vec3 corners[8] = {
        low,
        Vec3(high.x, low.y, low.z),
        Vec3(high.x, high.y, low.z),
        Vec3(low.x, high.y, low.z),
        Vec3(low.x, low.y, high.z),
        Vec3(high.x, low.y, high.z),
        high,
        Vec3(low.x, high.y, high.z),
    };
    const int edges[12][2] = {
        {0, 1}, {1, 2}, {2, 3}, {3, 0}, {4, 5}, {5, 6},
        {6, 7}, {7, 4}, {0, 4}, {1, 5}, {2, 6}, {3, 7},
    };
    for (const auto& edge : edges) {
        preview_.push_back(corners[edge[0]]);
        preview_.push_back(corners[edge[1]]);
    }
}

bool BoardTool::place()
{
    const double halfWidth = width() * 0.5;
    const Vec3 origin(point_.x, point_.y - halfWidth, point_.z);
    const std::string name = std::string("Board ") + boardPresetName(preset_);
    if (document_.addBoard(origin, length_, thickness(), width(), name) < 0) return false;
    activate();
    return true;
}

Prompt BoardTool::prompt(Unit unit) const
{
    const std::string size =
        std::string(boardPresetName(preset_)) + " (" +
        formatLength(thickness(), unit) + " x " + formatLength(width(), unit) + ")";
    if (!hasPoint_)
        return {"Board %1, %2 long - move over the ground or a face to place, or type a length",
                nullptr, size, formatLength(length_, unit)};
    return {"Board %1, %2 long - click to place, type length, [ ] changes size", nullptr, size,
            formatLength(length_, unit)};
}

}  // namespace wb
