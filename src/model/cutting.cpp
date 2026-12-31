#include "cutting.h"

#include <algorithm>
#include <cmath>

namespace wb {
namespace {

struct Instance {
    int item = 0;
    double length = 0.0;
    int serial = 0;
};

/// One stock piece while packing: its next free position and piece count.
struct BoardState {
    double end = 0.0;
    int count = 0;
};

}  // namespace

int CutPlan::inStockCount() const
{
    return std::min(std::max(0, boardCount), std::max(0, availableCount));
}

int CutPlan::extraCount() const
{
    return std::max(0, boardCount) - inStockCount();
}

bool CutPlan::boardInStock(int board) const
{
    return board >= 0 && board < inStockCount();
}

double CutPlan::boardOffcut(int board) const
{
    if (board < 0 || board >= boardCount || !(stockLength > 0.0)) return 0.0;
    double end = 0.0;
    for (const CutPlacement& placement : placements) {
        if (placement.board != board) continue;
        end = std::max(end, placement.start + placement.length);
    }
    const double left = stockLength - end;
    return left > 0.0 ? left : 0.0;
}

double CutPlan::waste() const
{
    if (!(stockLength > 0.0) || boardCount <= 0) return 0.0;
    const double stock = static_cast<double>(boardCount) * stockLength;
    if (!(stock > 0.0)) return 0.0;
    const double fraction = 1.0 - usedLength / stock;
    if (fraction < 0.0) return 0.0;
    return fraction > 1.0 ? 1.0 : fraction;
}

namespace {

bool crossSectionFits(const CutItem& item, double stockWidth, double stockThickness)
{
    if (!(stockWidth > 0.0) || !(stockThickness > 0.0)) return true;
    if (!(item.width > 0.0) || !(item.thickness > 0.0)) return true;
    const double stockLarge = std::max(stockWidth, stockThickness);
    const double stockSmall = std::min(stockWidth, stockThickness);
    const double pieceLarge = std::max(item.width, item.thickness);
    const double pieceSmall = std::min(item.width, item.thickness);
    const double eps = 1e-9;
    return pieceLarge <= stockLarge + eps && pieceSmall <= stockSmall + eps;
}

}  // namespace

CutPlan packStock(const std::vector<CutItem>& items, double stockLength, double kerf,
                  int availableCount, double stockWidth, double stockThickness)
{
    CutPlan plan;
    plan.stockLength = stockLength;
    plan.stockWidth = std::isfinite(stockWidth) && stockWidth > 0.0 ? stockWidth : 0.0;
    plan.stockThickness =
        std::isfinite(stockThickness) && stockThickness > 0.0 ? stockThickness : 0.0;
    plan.availableCount = std::max(0, availableCount);
    if (!std::isfinite(stockLength) || !(stockLength > 0.0)) return plan;
    const double gap = std::isfinite(kerf) ? std::max(0.0, kerf) : 0.0;
    const double eps = 1e-9;

    std::vector<Instance> instances;
    for (int index = 0; index < static_cast<int>(items.size()); ++index) {
        const CutItem& item = items[static_cast<std::size_t>(index)];
        const int copies = std::max(1, item.quantity);
        if (!std::isfinite(item.length) || !(item.length > 0.0)) {
            for (int copy = 0; copy < copies; ++copy)
                plan.unplaced.push_back(
                    CutItem{item.name, item.length, 1, item.width, item.thickness});
            continue;
        }
        for (int copy = 0; copy < copies; ++copy) {
            instances.push_back(
                Instance{index, item.length, static_cast<int>(instances.size())});
        }
    }
    std::sort(instances.begin(), instances.end(),
              [](const Instance& a, const Instance& b) {
                  if (a.length != b.length) return a.length > b.length;
                  return a.serial < b.serial;
              });

    std::vector<BoardState> boards;
    for (const Instance& part : instances) {
        const CutItem& source = items[static_cast<std::size_t>(part.item)];
        if (part.length > stockLength + eps ||
            !crossSectionFits(source, plan.stockWidth, plan.stockThickness)) {
            plan.unplaced.push_back(
                CutItem{source.name, part.length, 1, source.width, source.thickness});
            continue;
        }

        // Best fit: leave the least usable material on the chosen board. Among
        // equal fits the lower board keeps the packing deterministic and
        // leaves later boards untouched.
        int best = -1;
        double bestLeft = 0.0;
        for (int board = 0; board < static_cast<int>(boards.size()); ++board) {
            const BoardState& state = boards[static_cast<std::size_t>(board)];
            const double start = state.count > 0 ? state.end + gap : 0.0;
            const double end = start + part.length;
            if (end > stockLength + eps) continue;
            const double left = stockLength - end;
            if (best < 0 || left < bestLeft - eps ||
                (std::fabs(left - bestLeft) <= eps && board < best)) {
                best = board;
                bestLeft = left;
            }
        }
        if (best < 0) {
            boards.push_back(BoardState{});
            best = static_cast<int>(boards.size()) - 1;
        }

        BoardState& chosen = boards[static_cast<std::size_t>(best)];
        const double start = chosen.count > 0 ? chosen.end + gap : 0.0;
        chosen.end = start + part.length;
        chosen.count += 1;
        plan.placements.push_back(CutPlacement{best, part.item, start, part.length});
        plan.usedLength += part.length;
    }

    plan.boardCount = static_cast<int>(boards.size());
    return plan;
}

std::vector<CutItem> cutItemsFromParts(const PartsCollection& collection)
{
    std::vector<CutItem> items;
    for (const PartGroup& part : collection.parts) {
        if (!part.isBoard) continue;
        items.push_back(CutItem{part.role, part.length, partQuantity(collection, part),
                                part.width, part.thickness});
    }
    return items;
}

}  // namespace wb
