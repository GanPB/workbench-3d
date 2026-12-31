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

/// One stock piece while packing: its option, dimensions, and free
/// cross-section areas and length lanes.
struct BoardState {
    int option = 0;
    std::string stockName;
    double length = 0.0;
    double width = 0.0;
    double thickness = 0.0;
    bool inStock = false;
    std::vector<SectionRect> freeSections;
    std::vector<SectionLane> lanes;
};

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

bool hasSection(const CutItem& item)
{
    return item.width > 0.0 && item.thickness > 0.0;
}

bool fitsOption(const CutItem& item, const StockOption& option, double eps)
{
    if (!std::isfinite(option.length) || !(option.length > 0.0)) return false;
    if (item.length > option.length + eps) return false;
    if (option.width > 0.0 && option.thickness > 0.0 && hasSection(item)) {
        double width = 0.0;
        double thickness = 0.0;
        if (!sectionFits(item, option.width, option.thickness, &width, &thickness))
            return false;
    }
    return true;
}

}  // namespace

int CutPlan::inStockCount() const
{
    int count = 0;
    for (const CutBoard& board : boards)
        if (board.inStock) ++count;
    return count;
}

int CutPlan::extraCount() const
{
    return std::max(0, boardCount) - inStockCount();
}

bool CutPlan::boardInStock(int board) const
{
    return board >= 0 && board < static_cast<int>(boards.size()) &&
           boards[static_cast<std::size_t>(board)].inStock;
}

double CutPlan::boardLength(int board) const
{
    if (board < 0 || board >= static_cast<int>(boards.size())) return 0.0;
    return boards[static_cast<std::size_t>(board)].length;
}

double CutPlan::boardWidth(int board) const
{
    if (board < 0 || board >= static_cast<int>(boards.size())) return 0.0;
    return boards[static_cast<std::size_t>(board)].width;
}

double CutPlan::boardThickness(int board) const
{
    if (board < 0 || board >= static_cast<int>(boards.size())) return 0.0;
    return boards[static_cast<std::size_t>(board)].thickness;
}

std::string CutPlan::boardStockName(int board) const
{
    if (board < 0 || board >= static_cast<int>(boards.size())) return std::string();
    return boards[static_cast<std::size_t>(board)].stockName;
}

double CutPlan::boardOffcut(int board) const
{
    if (board < 0 || board >= boardCount || board >= static_cast<int>(boards.size()))
        return 0.0;
    const double length = boards[static_cast<std::size_t>(board)].length;
    if (!(length > 0.0)) return 0.0;
    double end = 0.0;
    for (const CutPlacement& placement : placements) {
        if (placement.board != board) continue;
        end = std::max(end, placement.start + placement.length);
    }
    const double left = length - end;
    return left > 0.0 ? left : 0.0;
}

double CutPlan::waste() const
{
    if (boardCount <= 0 || boards.empty()) return 0.0;
    double stock = 0.0;
    double used = 0.0;
    for (int board = 0; board < static_cast<int>(boards.size()); ++board) {
        const CutBoard& entry = boards[static_cast<std::size_t>(board)];
        const bool boardHasSection = entry.width > 0.0 && entry.thickness > 0.0;
        double usedLength = 0.0;
        double usedVolume = 0.0;
        for (const CutPlacement& placement : placements) {
            if (placement.board != board) continue;
            usedLength += placement.length;
            const double pieceWidth = placement.width > 0.0 ? placement.width : entry.width;
            const double pieceThickness =
                placement.thickness > 0.0 ? placement.thickness : entry.thickness;
            usedVolume += placement.length * pieceWidth * pieceThickness;
        }
        stock += boardHasSection ? entry.length * entry.width * entry.thickness : entry.length;
        used += boardHasSection ? usedVolume : usedLength;
    }
    if (!(stock > 0.0)) return 0.0;
    const double fraction = 1.0 - used / stock;
    if (fraction < 0.0) return 0.0;
    return fraction > 1.0 ? 1.0 : fraction;
}

std::vector<StockPurchase> CutPlan::purchases() const
{
    std::vector<StockPurchase> list;
    for (int board = 0; board < static_cast<int>(boards.size()); ++board) {
        const CutBoard& entry = boards[static_cast<std::size_t>(board)];
        if (entry.inStock) continue;
        bool found = false;
        for (StockPurchase& purchase : list) {
            if (purchase.option != entry.option) continue;
            ++purchase.count;
            found = true;
            break;
        }
        if (!found) {
            list.push_back(StockPurchase{entry.option, entry.stockName, entry.length,
                                         entry.width, entry.thickness, 1});
        }
    }
    return list;
}

CutPlan packStockOptions(const std::vector<CutItem>& items,
                         const std::vector<StockOption>& options, double kerf)
{
    CutPlan plan;
    std::vector<StockOption> opts;
    opts.reserve(options.size());
    for (const StockOption& raw : options) {
        StockOption option = raw;
        option.width = std::isfinite(option.width) && option.width > 0.0 ? option.width : 0.0;
        option.thickness =
            std::isfinite(option.thickness) && option.thickness > 0.0 ? option.thickness : 0.0;
        option.available = std::max(0, option.available);
        plan.availableCount += option.available;
        opts.push_back(option);
    }
    if (!opts.empty()) {
        plan.stockLength = std::isfinite(opts.front().length) ? opts.front().length : 0.0;
        plan.stockWidth = opts.front().width;
        plan.stockThickness = opts.front().thickness;
    }
    bool anyValid = false;
    for (const StockOption& option : opts) {
        if (std::isfinite(option.length) && option.length > 0.0) anyValid = true;
    }
    if (!anyValid) return plan;
    const double gap = std::isfinite(kerf) ? std::max(0.0, kerf) : 0.0;
    const double eps = 1e-9;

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
        bool fitsAny = false;
        for (const StockOption& option : opts) {
            if (fitsOption(item, option, eps)) {
                fitsAny = true;
                break;
            }
        }
        if (!fitsAny) {
            markUnplaced();
            continue;
        }
        for (int copy = 0; copy < copies; ++copy)
            instances.push_back(Instance{index, item.length,
                                         static_cast<int>(instances.size())});
    }
    std::sort(instances.begin(), instances.end(), [&](const Instance& a, const Instance& b) {
        const CutItem& itemA = items[static_cast<std::size_t>(a.item)];
        const CutItem& itemB = items[static_cast<std::size_t>(b.item)];
        const double areaA = hasSection(itemA) ? itemA.width * itemA.thickness : 0.0;
        const double areaB = hasSection(itemB) ? itemB.width * itemB.thickness : 0.0;
        if (areaA != areaB) return areaA > areaB;
        if (a.length != b.length) return a.length > b.length;
        return a.serial < b.serial;
    });

    // Prefer, between two options that both fit, the one with less material:
    // shorter first, then smaller cross-section. A missing section counts as
    // the largest section, so a known, tighter section wins a tie.
    const auto materialScore = [&](int option) {
        const StockOption& entry = opts[static_cast<std::size_t>(option)];
        const double area = entry.width > 0.0 && entry.thickness > 0.0
                                ? entry.width * entry.thickness
                                : 1.0;
        return entry.length * area;
    };
    const auto optionBetter = [&](int candidate, int current) {
        if (current < 0) return true;
        const double candidateScore = materialScore(candidate);
        const double currentScore = materialScore(current);
        if (candidateScore != currentScore) return candidateScore < currentScore;
        return candidate < current;
    };

    std::vector<BoardState> boards;
    std::vector<int> boardsFromOption(opts.size(), 0);
    for (const Instance& part : instances) {
        const CutItem& item = items[static_cast<std::size_t>(part.item)];

        // 1. Best existing lane on any existing board.
        int bestBoard = -1;
        int bestLane = -1;
        int bestFree = -1;
        double bestAreaSlack = 0.0;
        double bestLengthLeft = 0.0;
        double placedWidth = 0.0;
        double placedThickness = 0.0;
        for (int board = 0; board < static_cast<int>(boards.size()); ++board) {
            const BoardState& state = boards[static_cast<std::size_t>(board)];
            const bool boardHasSection = state.width > 0.0 && state.thickness > 0.0;
            for (int laneIndex = 0; laneIndex < static_cast<int>(state.lanes.size());
                 ++laneIndex) {
                const SectionLane& lane = state.lanes[static_cast<std::size_t>(laneIndex)];
                double width = 0.0;
                double thickness = 0.0;
                if (boardHasSection) {
                    if (hasSection(item)) {
                        if (!sectionFits(item, lane.width, lane.thickness, &width, &thickness))
                            continue;
                    } else {
                        if (lane.width + eps < state.width ||
                            lane.thickness + eps < state.thickness)
                            continue;
                        width = state.width;
                        thickness = state.thickness;
                    }
                }
                const double start = lane.count > 0 ? lane.end + gap : 0.0;
                const double end = start + part.length;
                if (end > state.length + eps) continue;
                const double areaSlack = lane.width * lane.thickness - width * thickness;
                const double lengthLeft = state.length - end;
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

        // 2. Best free cross-section area on an existing board.
        double bestNewWidth = 0.0;
        double bestNewThickness = 0.0;
        double bestReserveWidth = 0.0;
        double bestReserveThickness = 0.0;
        if (bestBoard < 0) {
            double bestWasteArea = 0.0;
            for (int board = 0; board < static_cast<int>(boards.size()); ++board) {
                const BoardState& state = boards[static_cast<std::size_t>(board)];
                const bool boardHasSection = state.width > 0.0 && state.thickness > 0.0;
                for (int freeIndex = 0;
                     freeIndex < static_cast<int>(state.freeSections.size()); ++freeIndex) {
                    const SectionRect& free =
                        state.freeSections[static_cast<std::size_t>(freeIndex)];
                    double width = 0.0;
                    double thickness = 0.0;
                    if (boardHasSection) {
                        if (hasSection(item)) {
                            if (!sectionFits(item, free.width, free.thickness, &width,
                                             &thickness))
                                continue;
                        } else {
                            if (free.width + eps < state.width ||
                                free.thickness + eps < state.thickness)
                                continue;
                            width = state.width;
                            thickness = state.thickness;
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
        }

        // 3. Open a new board: an option with stock left on hand first, then
        // the smallest option to buy.
        if (bestBoard < 0) {
            int chosenOption = -1;
            for (int option = 0; option < static_cast<int>(opts.size()); ++option) {
                if (boardsFromOption[static_cast<std::size_t>(option)] >=
                    opts[static_cast<std::size_t>(option)].available)
                    continue;
                if (!fitsOption(item, opts[static_cast<std::size_t>(option)], eps)) continue;
                if (optionBetter(option, chosenOption)) chosenOption = option;
            }
            if (chosenOption < 0) {
                for (int option = 0; option < static_cast<int>(opts.size()); ++option) {
                    if (!fitsOption(item, opts[static_cast<std::size_t>(option)], eps))
                        continue;
                    if (optionBetter(option, chosenOption)) chosenOption = option;
                }
            }
            if (chosenOption < 0) {
                plan.unplaced.push_back(
                    CutItem{item.name, part.length, 1, item.width, item.thickness});
                continue;
            }
            const StockOption& option = opts[static_cast<std::size_t>(chosenOption)];
            BoardState state;
            state.option = chosenOption;
            state.stockName = option.name;
            state.length = option.length;
            state.width = option.width;
            state.thickness = option.thickness;
            const int ordinal = boardsFromOption[static_cast<std::size_t>(chosenOption)]++;
            state.inStock = ordinal < option.available;
            bestFree = -1;
            bestNewWidth = 0.0;
            bestNewThickness = 0.0;
            bestReserveWidth = 0.0;
            bestReserveThickness = 0.0;
            if (state.width > 0.0 && state.thickness > 0.0) {
                double width = 0.0;
                double thickness = 0.0;
                if (hasSection(item)) {
                    if (!sectionFits(item, state.width, state.thickness, &width, &thickness)) {
                        plan.unplaced.push_back(
                            CutItem{item.name, part.length, 1, item.width, item.thickness});
                        continue;
                    }
                } else {
                    width = state.width;
                    thickness = state.thickness;
                }
                state.freeSections.push_back(
                    SectionRect{0.0, 0.0, state.width, state.thickness});
                bestFree = 0;
                bestNewWidth = width;
                bestNewThickness = thickness;
                bestReserveWidth = width;
                bestReserveThickness = thickness;
            }
            boards.push_back(std::move(state));
            bestBoard = static_cast<int>(boards.size()) - 1;
        }

        BoardState& state = boards[static_cast<std::size_t>(bestBoard)];
        const bool boardHasSection = state.width > 0.0 && state.thickness > 0.0;
        double offsetX = 0.0;
        double offsetY = 0.0;
        if (bestLane < 0) {
            if (boardHasSection) {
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

        SectionLane& lane = state.lanes[static_cast<std::size_t>(bestLane)];
        const double start = lane.count > 0 ? lane.end + gap : 0.0;
        lane.end = start + part.length;
        ++lane.count;
        const double pieceX = lane.x + std::max(0.0, (lane.width - placedWidth) * 0.5);
        const double pieceY = lane.y + std::max(0.0, (lane.thickness - placedThickness) * 0.5);
        plan.placements.push_back(CutPlacement{bestBoard, part.item, start, part.length, pieceX,
                                               pieceY, placedWidth, placedThickness});
        plan.usedLength += part.length;
        if (placedWidth > 0.0 && placedThickness > 0.0)
            plan.usedVolume += part.length * placedWidth * placedThickness;
    }

    plan.boardCount = static_cast<int>(boards.size());
    plan.boards.reserve(boards.size());
    for (const BoardState& state : boards) {
        plan.boards.push_back(CutBoard{state.option, state.stockName, state.length, state.width,
                                       state.thickness, state.inStock});
    }
    return plan;
}

CutPlan packStock(const std::vector<CutItem>& items, double stockLength, double kerf,
                  int availableCount, double stockWidth, double stockThickness)
{
    StockOption option;
    option.length = stockLength;
    option.width = stockWidth;
    option.thickness = stockThickness;
    option.available = availableCount;
    return packStockOptions(items, {option}, kerf);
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
