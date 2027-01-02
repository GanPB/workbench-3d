#include "cutting.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace wb {
namespace {

struct Instance {
    int item = 0;
    double length = 0.0;
    int serial = 0;
};

/// A residual rectangular block inside a stock board. Placements always take
/// the near corner of a free block, and the rest is split into up to three
/// guillotine residual blocks.
struct FreeBox {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double length = 0.0;
    double width = 0.0;
    double thickness = 0.0;
};

/// One stock piece while packing: its option, dimensions and free blocks.
struct BoardState {
    int option = 0;
    std::string stockName;
    double length = 0.0;
    double width = 0.0;
    double thickness = 0.0;
    bool inStock = false;
    std::vector<FreeBox> freeBoxes;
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

/// How much cross-section a stock option wastes for one piece. Finite values
/// compare real sections (smaller is a tighter fit, zero is an exact section);
/// an option without a section is only chosen when no sized option fits.
double sectionSlack(const CutItem& item, const StockOption& option)
{
    const bool optionHasSection = option.width > 0.0 && option.thickness > 0.0;
    if (!optionHasSection) return std::numeric_limits<double>::infinity();
    const double optionArea = option.width * option.thickness;
    if (!hasSection(item)) return optionArea;
    return std::max(0.0, optionArea - item.width * item.thickness);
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
                         const std::vector<StockOption>& options, double kerf,
                         CutStrategy strategy)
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

    // Each piece stays within the stock options whose cross-section fits it
    // most tightly. A 40 x 40 piece therefore uses 40 x 40 stock even when a
    // 70 x 40 board is already open: the narrower stock wastes less material
    // and does not leave unused strips beside every cut.
    std::vector<std::vector<char>> itemOptions(
        items.size(), std::vector<char>(opts.size(), 0));
    for (std::size_t index = 0; index < items.size(); ++index) {
        const CutItem& item = items[index];
        if (!std::isfinite(item.length) || !(item.length > 0.0)) continue;
        if (!hasSection(item)) {
            // A piece without a specified section may use any fitting stock.
            for (int option = 0; option < static_cast<int>(opts.size()); ++option)
                if (fitsOption(item, opts[static_cast<std::size_t>(option)], eps))
                    itemOptions[index][static_cast<std::size_t>(option)] = 1;
            continue;
        }
        double bestSlack = 0.0;
        bool any = false;
        for (int option = 0; option < static_cast<int>(opts.size()); ++option) {
            if (!fitsOption(item, opts[static_cast<std::size_t>(option)], eps)) continue;
            const double slack = sectionSlack(item, opts[static_cast<std::size_t>(option)]);
            if (!any || slack < bestSlack) {
                bestSlack = slack;
                any = true;
            }
        }
        if (!any) continue;
        for (int option = 0; option < static_cast<int>(opts.size()); ++option) {
            if (!fitsOption(item, opts[static_cast<std::size_t>(option)], eps)) continue;
            const double slack = sectionSlack(item, opts[static_cast<std::size_t>(option)]);
            const bool same = slack == bestSlack ||
                              (std::isfinite(slack) && std::isfinite(bestSlack) &&
                               slack <= bestSlack + eps);
            if (same) itemOptions[index][static_cast<std::size_t>(option)] = 1;
        }
    }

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
    const auto boxVolume = [](const FreeBox& box) {
        const double width = box.width > 0.0 ? box.width : 1.0;
        const double thickness = box.thickness > 0.0 ? box.thickness : 1.0;
        return box.length * width * thickness;
    };
    for (int partIndex = 0; partIndex < static_cast<int>(instances.size()); ++partIndex) {
        const Instance& part = instances[static_cast<std::size_t>(partIndex)];
        const CutItem& item = items[static_cast<std::size_t>(part.item)];

        int bestBoard = -1;
        int bestBoxIndex = -1;
        double bestWidth = 0.0;
        double bestThickness = 0.0;
        double bestVolume = 0.0;

        // Best free block on an existing board. Smallest residual volume first:
        // it fills the tightest remaining space and keeps large blocks
        // available for the next pieces. The first pass stays on the
        // tightest-section options; the fallback pass may use another fitting
        // option's leftover before a new board has to be opened or bought.
        const auto searchExisting = [&](bool tightOnly) {
            for (int board = 0; board < static_cast<int>(boards.size()); ++board) {
                const BoardState& state = boards[static_cast<std::size_t>(board)];
                if (tightOnly) {
                    if (!itemOptions[static_cast<std::size_t>(part.item)]
                                    [static_cast<std::size_t>(state.option)])
                        continue;
                } else if (!fitsOption(item, opts[static_cast<std::size_t>(state.option)],
                                       eps)) {
                    continue;
                }
                for (int boxIndex = 0;
                     boxIndex < static_cast<int>(state.freeBoxes.size()); ++boxIndex) {
                    const FreeBox& box = state.freeBoxes[static_cast<std::size_t>(boxIndex)];
                    if (!(box.length + eps >= item.length)) continue;
                    double placedWidth = 0.0;
                    double placedThickness = 0.0;
                    const bool boxHasSection = box.width > 0.0 && box.thickness > 0.0;
                    if (!boxHasSection) {
                        placedWidth = 0.0;
                        placedThickness = 0.0;
                    } else if (!hasSection(item)) {
                        placedWidth = box.width;
                        placedThickness = box.thickness;
                    } else if (!sectionFits(item, box.width, box.thickness, &placedWidth,
                                            &placedThickness)) {
                        continue;
                    }
                    const double volume = boxVolume(box);
                    const bool better =
                        bestBoard < 0 || volume < bestVolume - eps ||
                        (std::fabs(volume - bestVolume) <= eps &&
                         (board < bestBoard ||
                          (board == bestBoard && boxIndex < bestBoxIndex)));
                    if (better) {
                        bestBoard = board;
                        bestBoxIndex = boxIndex;
                        bestWidth = placedWidth;
                        bestThickness = placedThickness;
                        bestVolume = volume;
                    }
                }
            }
        };
        searchExisting(true);
        bool tightOnHand = false;
        for (int option = 0; option < static_cast<int>(opts.size()); ++option) {
            if (!itemOptions[static_cast<std::size_t>(part.item)]
                            [static_cast<std::size_t>(option)])
                continue;
            if (boardsFromOption[static_cast<std::size_t>(option)] <
                opts[static_cast<std::size_t>(option)].available) {
                tightOnHand = true;
                break;
            }
        }
        if (bestBoard < 0 && !tightOnHand) searchExisting(false);

        // 2. Open a new board: an option with stock left on hand first, then
        // the smallest option to buy. If the tight options are used up, another
        // fitting option on hand is better than recommending a purchase.
        if (bestBoard < 0) {
            int chosenOption = -1;
            for (int option = 0; option < static_cast<int>(opts.size()); ++option) {
                if (!itemOptions[static_cast<std::size_t>(part.item)]
                                [static_cast<std::size_t>(option)])
                    continue;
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
                    if (boardsFromOption[static_cast<std::size_t>(option)] >=
                        opts[static_cast<std::size_t>(option)].available)
                        continue;
                    if (optionBetter(option, chosenOption)) chosenOption = option;
                }
            }
            if (chosenOption < 0) {
                for (int option = 0; option < static_cast<int>(opts.size()); ++option) {
                    if (!itemOptions[static_cast<std::size_t>(part.item)]
                                    [static_cast<std::size_t>(option)])
                        continue;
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
            const bool hasStockSection = state.width > 0.0 && state.thickness > 0.0;
            state.freeBoxes.push_back(
                FreeBox{0.0, 0.0, 0.0, state.length,
                        hasStockSection ? state.width : 0.0,
                        hasStockSection ? state.thickness : 0.0});
            boards.push_back(std::move(state));
            bestBoard = static_cast<int>(boards.size()) - 1;
            bestBoxIndex = 0;
            const FreeBox& root = boards[static_cast<std::size_t>(bestBoard)].freeBoxes[0];
            if (hasStockSection && hasSection(item)) {
                if (!sectionFits(item, root.width, root.thickness, &bestWidth,
                                 &bestThickness)) {
                    plan.unplaced.push_back(
                        CutItem{item.name, part.length, 1, item.width, item.thickness});
                    continue;
                }
            } else if (hasStockSection) {
                bestWidth = root.width;
                bestThickness = root.thickness;
            } else {
                bestWidth = 0.0;
                bestThickness = 0.0;
            }
        }

        BoardState& state = boards[static_cast<std::size_t>(bestBoard)];
        const FreeBox box = state.freeBoxes[static_cast<std::size_t>(bestBoxIndex)];
        state.freeBoxes.erase(state.freeBoxes.begin() + bestBoxIndex);

        // The piece takes the near corner. Depending on the strategy the cut
        // order is either crosscut-first (X, then Y, then Z) or rip-first
        // (Y, then Z, then X); both leave disjoint residual blocks.
        const bool boxHasSection = box.width > 0.0 && box.thickness > 0.0;
        const double placedWidth = boxHasSection ? bestWidth : 0.0;
        const double placedThickness = boxHasSection ? bestThickness : 0.0;
        plan.placements.push_back(CutPlacement{bestBoard, part.item, box.x, part.length,
                                               box.y, box.z, placedWidth, placedThickness});
        plan.usedLength += part.length;
        if (placedWidth > 0.0 && placedThickness > 0.0)
            plan.usedVolume += part.length * placedWidth * placedThickness;

        const auto remainder = [&](double total, double used) {
            if (!(used < total - eps)) return 0.0;
            const double left = total - used - gap;
            return left > eps ? left : 0.0;
        };
        const double remLength = remainder(box.length, item.length);
        const double remWidth = boxHasSection ? remainder(box.width, placedWidth) : 0.0;
        const double remThickness =
            boxHasSection ? remainder(box.thickness, placedThickness) : 0.0;
        if (strategy == CutStrategy::LongStrips && boxHasSection) {
            // Rip the full-length strip away first, then split its thickness
            // into full-length layers, leaving the length remainder in the
            // piece's layer for the next piece in that strip.
            if (remWidth > eps) {
                state.freeBoxes.push_back(
                    FreeBox{box.x, box.y + placedWidth + gap, box.z, box.length, remWidth,
                            box.thickness});
            }
            if (remThickness > eps) {
                state.freeBoxes.push_back(
                    FreeBox{box.x, box.y, box.z + placedThickness + gap, box.length,
                            placedWidth, remThickness});
            }
            if (remLength > eps) {
                state.freeBoxes.push_back(
                    FreeBox{box.x + item.length + gap, box.y, box.z, remLength,
                            placedWidth, placedThickness});
            }
        } else {
            // Crosscut the blank first, then rip its width and split its
            // thickness. A board without a section only splits along length.
            if (remLength > eps) {
                state.freeBoxes.push_back(
                    FreeBox{box.x + item.length + gap, box.y, box.z, remLength, box.width,
                            box.thickness});
            }
            if (boxHasSection) {
                if (remWidth > eps) {
                    state.freeBoxes.push_back(
                        FreeBox{box.x, box.y + placedWidth + gap, box.z, item.length,
                                remWidth, box.thickness});
                }
                if (remThickness > eps) {
                    state.freeBoxes.push_back(
                        FreeBox{box.x, box.y, box.z + placedThickness + gap, item.length,
                                placedWidth, remThickness});
                }
            }
        }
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
                  int availableCount, double stockWidth, double stockThickness,
                  CutStrategy strategy)
{
    StockOption option;
    option.length = stockLength;
    option.width = stockWidth;
    option.thickness = stockThickness;
    option.available = availableCount;
    return packStockOptions(items, {option}, kerf, strategy);
}

std::vector<CutItem> cutItemsFromParts(const PartsCollection& collection)
{
    std::vector<CutItem> items;
    for (const PartGroup& part : collection.parts) {
        if (!part.isBoard) continue;
        items.push_back(CutItem{part.role, part.length, partQuantity(collection, part),
                                part.width, part.thickness});
    }
    // Generic groups ("Group 1", "Group 2", ...) all share one role name after
    // the trailing number is stripped. When several different board sizes
    // share a role, add the section to the name so the cutting list can tell
    // the rows apart without changing uniquely named parts.
    std::vector<int> nameCounts(items.size(), 0);
    for (std::size_t index = 0; index < items.size(); ++index) {
        for (const CutItem& other : items)
            if (other.name == items[index].name) ++nameCounts[index];
    }
    for (std::size_t index = 0; index < items.size(); ++index) {
        if (nameCounts[index] <= 1) continue;
        const auto mm = [](double metres) {
            return std::to_string(static_cast<long long>(std::llround(metres * 1000.0)));
        };
        CutItem& item = items[index];
        item.name += " " + mm(item.length) + " × " + mm(item.width) + " × " +
                     mm(item.thickness);
    }
    return items;
}

}  // namespace wb
