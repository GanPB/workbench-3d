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

struct SectionRect {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double thickness = 0.0;
};

struct SectionLane {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double thickness = 0.0;
    double end = 0.0;
    int count = 0;
};

/// One stock piece while packing: free cross-section areas and length lanes.
struct BoardState {
    std::vector<SectionRect> freeSections;
    std::vector<SectionLane> lanes;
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
    const double stockSection = stockWidth > 0.0 && stockThickness > 0.0
                                    ? stockWidth * stockThickness
                                    : 1.0;
    const double stock = static_cast<double>(boardCount) * stockLength * stockSection;
    if (!(stock > 0.0)) return 0.0;
    const double used = stockWidth > 0.0 && stockThickness > 0.0 ? usedVolume : usedLength;
    const double fraction = 1.0 - used / stock;
    if (fraction < 0.0) return 0.0;
    return fraction > 1.0 ? 1.0 : fraction;
}

namespace {

bool sectionFits(const CutItem& item, double width, double thickness, double* placedWidth,
                 double* placedThickness)
{
    const double eps = 1e-9;
    if (!(item.width > 0.0) || !(item.thickness > 0.0)) {
        *placedWidth = width;
        *placedThickness = thickness;
        return true;
    }

    if (item.width <= width + eps && item.thickness <= thickness + eps) {
        *placedWidth = item.width;
        *placedThickness = item.thickness;
        return true;
    }
    if (item.thickness <= width + eps && item.width <= thickness + eps) {
        *placedWidth = item.thickness;
        *placedThickness = item.width;
        return true;
    }
    return false;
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

    const bool hasStockSection = plan.stockWidth > 0.0 && plan.stockThickness > 0.0;
    std::vector<Instance> instances;
    for (int index = 0; index < static_cast<int>(items.size()); ++index) {
        const CutItem& item = items[static_cast<std::size_t>(index)];
        const int copies = std::max(1, item.quantity);
        const auto markUnplaced = [&] {
            for (int copy = 0; copy < copies; ++copy)
                plan.unplaced.push_back(
                    CutItem{item.name, item.length, 1, item.width, item.thickness});
        };
        if (!std::isfinite(item.length) || !(item.length > 0.0)) {
            markUnplaced();
            continue;
        }
        if (hasStockSection && item.width > 0.0 && item.thickness > 0.0) {
            double placedWidth = 0.0;
            double placedThickness = 0.0;
            if (!sectionFits(item, plan.stockWidth, plan.stockThickness, &placedWidth,
                             &placedThickness)) {
                markUnplaced();
                continue;
            }
        }
        for (int copy = 0; copy < copies; ++copy)
            instances.push_back(Instance{index, item.length,
                                         static_cast<int>(instances.size())});
    }
    std::sort(instances.begin(), instances.end(), [&](const Instance& a, const Instance& b) {
        const CutItem& itemA = items[static_cast<std::size_t>(a.item)];
        const CutItem& itemB = items[static_cast<std::size_t>(b.item)];
        const double areaA = itemA.width > 0.0 && itemA.thickness > 0.0
                                 ? itemA.width * itemA.thickness
                                 : 0.0;
        const double areaB = itemB.width > 0.0 && itemB.thickness > 0.0
                                 ? itemB.width * itemB.thickness
                                 : 0.0;
        if (areaA != areaB) return areaA > areaB;
        if (a.length != b.length) return a.length > b.length;
        return a.serial < b.serial;
    });

    std::vector<BoardState> boards;
    for (const Instance& part : instances) {
        const CutItem& item = items[static_cast<std::size_t>(part.item)];
        if (part.length > stockLength + eps) {
            plan.unplaced.push_back(
                CutItem{item.name, part.length, 1, item.width, item.thickness});
            continue;
        }

        int bestBoard = -1;
        int bestLane = -1;
        double bestAreaSlack = 0.0;
        double bestLengthLeft = 0.0;
        double placedWidth = 0.0;
        double placedThickness = 0.0;
        for (int board = 0; board < static_cast<int>(boards.size()); ++board) {
            const BoardState& state = boards[static_cast<std::size_t>(board)];
            for (int laneIndex = 0; laneIndex < static_cast<int>(state.lanes.size());
                 ++laneIndex) {
                const SectionLane& lane = state.lanes[static_cast<std::size_t>(laneIndex)];
                double width = 0.0;
                double thickness = 0.0;
                if (hasStockSection) {
                    if (item.width > 0.0 && item.thickness > 0.0) {
                        if (!sectionFits(item, lane.width, lane.thickness, &width, &thickness))
                            continue;
                    } else {
                        if (lane.width + eps < plan.stockWidth ||
                            lane.thickness + eps < plan.stockThickness)
                            continue;
                        width = plan.stockWidth;
                        thickness = plan.stockThickness;
                    }
                }
                const double start = lane.count > 0 ? lane.end + gap : 0.0;
                const double end = start + part.length;
                if (end > stockLength + eps) continue;
                const double areaSlack = lane.width * lane.thickness - width * thickness;
                const double lengthLeft = stockLength - end;
                if (bestBoard < 0 || areaSlack < bestAreaSlack - eps ||
                    (std::fabs(areaSlack - bestAreaSlack) <= eps &&
                     (lengthLeft < bestLengthLeft - eps ||
                      (std::fabs(lengthLeft - bestLengthLeft) <= eps && board < bestBoard)))) {
                    bestBoard = board;
                    bestLane = laneIndex;
                    bestAreaSlack = areaSlack;
                    bestLengthLeft = lengthLeft;
                    placedWidth = width;
                    placedThickness = thickness;
                }
            }
        }

        if (bestBoard < 0) {
            double bestWasteArea = 0.0;
            int bestFree = -1;
            double bestNewWidth = 0.0;
            double bestNewThickness = 0.0;
            double bestReserveWidth = 0.0;
            double bestReserveThickness = 0.0;
            for (int board = 0; board < static_cast<int>(boards.size()); ++board) {
                const BoardState& state = boards[static_cast<std::size_t>(board)];
                for (int freeIndex = 0;
                     freeIndex < static_cast<int>(state.freeSections.size()); ++freeIndex) {
                    const SectionRect& free =
                        state.freeSections[static_cast<std::size_t>(freeIndex)];
                    double width = 0.0;
                    double thickness = 0.0;
                    if (hasStockSection) {
                        if (item.width > 0.0 && item.thickness > 0.0) {
                            if (!sectionFits(item, free.width, free.thickness, &width,
                                             &thickness))
                                continue;
                        } else {
                            if (free.width + eps < plan.stockWidth ||
                                free.thickness + eps < plan.stockThickness)
                                continue;
                            width = plan.stockWidth;
                            thickness = plan.stockThickness;
                        }
                    }
                    const double reserveWidth =
                        width + (width < free.width - eps ? gap : 0.0);
                    const double reserveThickness =
                        thickness + (thickness < free.thickness - eps ? gap : 0.0);
                    const double wasteArea = free.width * free.thickness - width * thickness;
                    if (bestBoard < 0 || wasteArea < bestWasteArea - eps ||
                        (std::fabs(wasteArea - bestWasteArea) <= eps && board < bestBoard)) {
                        bestBoard = board;
                        bestFree = freeIndex;
                        bestWasteArea = wasteArea;
                        bestNewWidth = width;
                        bestNewThickness = thickness;
                        bestReserveWidth = reserveWidth;
                        bestReserveThickness = reserveThickness;
                    }
                }
            }

            if (bestBoard < 0) {
                boards.push_back(BoardState{});
                bestBoard = static_cast<int>(boards.size()) - 1;
                if (hasStockSection) {
                    boards.back().freeSections.push_back(
                        SectionRect{0.0, 0.0, plan.stockWidth, plan.stockThickness});
                    bestFree = 0;
                    const SectionRect& free = boards.back().freeSections.front();
                    if (item.width > 0.0 && item.thickness > 0.0) {
                        if (!sectionFits(item, free.width, free.thickness, &bestNewWidth,
                                         &bestNewThickness)) {
                            plan.unplaced.push_back(
                                CutItem{item.name, part.length, 1, item.width, item.thickness});
                            boards.pop_back();
                            continue;
                        }
                    } else {
                        bestNewWidth = plan.stockWidth;
                        bestNewThickness = plan.stockThickness;
                    }
                    bestReserveWidth = bestNewWidth;
                    bestReserveThickness = bestNewThickness;
                }
            }

            BoardState& state = boards[static_cast<std::size_t>(bestBoard)];
            double offsetX = 0.0;
            double offsetY = 0.0;
            if (hasStockSection) {
                const SectionRect free = state.freeSections[static_cast<std::size_t>(bestFree)];
                offsetX = free.x;
                offsetY = free.y;
                state.freeSections.erase(state.freeSections.begin() + bestFree);
                const double remainingWidth = free.width - bestReserveWidth;
                const double remainingThickness = free.thickness - bestReserveThickness;
                if (remainingWidth > eps)
                    state.freeSections.push_back(SectionRect{
                        free.x + bestReserveWidth, free.y, remainingWidth, free.thickness});
                if (remainingThickness > eps)
                    state.freeSections.push_back(SectionRect{
                        free.x, free.y + bestReserveThickness, bestReserveWidth,
                        remainingThickness});
            }
            state.lanes.push_back(
                SectionLane{offsetX, offsetY, bestNewWidth, bestNewThickness, 0.0, 0});
            bestLane = static_cast<int>(state.lanes.size()) - 1;
            placedWidth = bestNewWidth;
            placedThickness = bestNewThickness;
        }

        BoardState& chosen = boards[static_cast<std::size_t>(bestBoard)];
        SectionLane& lane = chosen.lanes[static_cast<std::size_t>(bestLane)];
        const double start = lane.count > 0 ? lane.end + gap : 0.0;
        lane.end = start + part.length;
        ++lane.count;
        const double offsetX = lane.x + std::max(0.0, (lane.width - placedWidth) * 0.5);
        const double offsetY = lane.y + std::max(0.0, (lane.thickness - placedThickness) * 0.5);
        plan.placements.push_back(CutPlacement{bestBoard, part.item, start, part.length, offsetX,
                                               offsetY, placedWidth, placedThickness});
        plan.usedLength += part.length;
        if (hasStockSection) plan.usedVolume += part.length * placedWidth * placedThickness;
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
