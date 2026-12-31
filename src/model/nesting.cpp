#include "nesting.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace wb {
namespace {

struct Instance {
    int item = 0;
    double length = 0.0;
    double width = 0.0;
    double area = 0.0;
    int serial = 0;
};

/// A piece in one of its two orientations: `across` runs along the sheet width
/// (x) and `depth` along the sheet length (y).
struct Orientation {
    double across = 0.0;
    double depth = 0.0;
    bool rotated = false;
};

/// One maximal empty rectangle left on the current sheet. Free rectangles may
/// overlap: each one is empty, and a placement is always made in one of them.
struct FreeRect {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};

bool contains(const FreeRect& outer, const FreeRect& inner, double eps)
{
    return inner.x >= outer.x - eps && inner.y >= outer.y - eps &&
           inner.x + inner.width <= outer.x + outer.width + eps &&
           inner.y + inner.height <= outer.y + outer.height + eps;
}

}  // namespace

namespace {

SheetLayout packSheetsCandidate(const std::vector<SheetItem>& items, double sheetWidth,
                                double sheetLength, double kerf, double sheetThickness,
                                int sortMode, int placementMode)
{
    SheetLayout layout;
    if (!(sheetWidth > 0.0) || !(sheetLength > 0.0)) return layout;
    const double gap = std::max(0.0, kerf);
    const double eps = 1e-9;
    const bool checkThickness = std::isfinite(sheetThickness) && sheetThickness > 0.0;
    // A piece may sit flush with a sheet edge, using the factory edge as its
    // own edge. The kerf is kept only between pieces and between rows.

    std::vector<Instance> instances;
    for (int index = 0; index < static_cast<int>(items.size()); ++index) {
        const SheetItem& item = items[index];
        const int copies = std::max(1, item.quantity);
        const bool tooThick = checkThickness && item.thickness > 0.0 &&
                              item.thickness > sheetThickness + eps;
        if (!(item.length > 0.0) || !(item.width > 0.0) || tooThick) {
            for (int copy = 0; copy < copies; ++copy)
                layout.unplaced.push_back(
                    SheetItem{item.name, item.length, item.width, 1, item.thickness});
            continue;
        }
        for (int copy = 0; copy < copies; ++copy) {
            instances.push_back(Instance{index, item.length, item.width,
                                         item.length * item.width,
                                         static_cast<int>(instances.size())});
        }
    }
    std::sort(instances.begin(), instances.end(), [sortMode](const Instance& a,
                                                             const Instance& b) {
        const double aLong = std::max(a.length, a.width);
        const double bLong = std::max(b.length, b.width);
        const double aShort = std::min(a.length, a.width);
        const double bShort = std::min(b.length, b.width);
        const double aAspect = aShort > 0.0 ? aLong / aShort : aLong;
        const double bAspect = bShort > 0.0 ? bLong / bShort : bLong;
        switch (sortMode) {
            case 1:
                if (a.area != b.area) return a.area > b.area;
                if (aLong != bLong) return aLong > bLong;
                break;
            case 2:
                if (a.length != b.length) return a.length > b.length;
                if (a.width != b.width) return a.width > b.width;
                break;
            case 3:
                if (a.width != b.width) return a.width > b.width;
                if (a.length != b.length) return a.length > b.length;
                break;
            case 4:
                if (aAspect != bAspect) return aAspect > bAspect;
                if (a.area != b.area) return a.area > b.area;
                break;
            default:
                if (aLong != bLong) return aLong > bLong;
                if (a.area != b.area) return a.area > b.area;
                break;
        }
        return a.serial < b.serial;
    });

    std::vector<FreeRect> freeRects;
    std::vector<double> sheetBestRemnants;
    const FreeRect wholeSheet{0.0, 0.0, sheetWidth, sheetLength};
    const auto place = [&](const Instance& part, const Orientation& orientation, double x,
                           double y) {
        const int item = part.item;
        const bool swapped = orientation.rotated;
        layout.placements.push_back(SheetPlacement{
            layout.sheetCount - 1, item, x, y,
            swapped ? part.width : part.length,
            swapped ? part.length : part.width,
            swapped});
        layout.usedArea += part.area;

        // The blocked rectangle gets the kerf on every side, so free rectangles
        // around the piece stay one kerf away from it. At a sheet edge the
        // blocked area extends past the sheet, which just clips the split.
        const double occX = x - gap;
        const double occY = y - gap;
        const double occW = orientation.across + 2.0 * gap;
        const double occH = orientation.depth + 2.0 * gap;
        std::vector<FreeRect> next;
        for (const FreeRect& rect : freeRects) {
            const bool intersects = occX < rect.x + rect.width - eps &&
                                    occX + occW > rect.x + eps &&
                                    occY < rect.y + rect.height - eps &&
                                    occY + occH > rect.y + eps;
            if (!intersects) {
                next.push_back(rect);
                continue;
            }
            if (occX - rect.x > eps)
                next.push_back(FreeRect{rect.x, rect.y, occX - rect.x, rect.height});
            if (rect.x + rect.width - (occX + occW) > eps)
                next.push_back(FreeRect{occX + occW, rect.y,
                                        rect.x + rect.width - (occX + occW), rect.height});
            if (occY - rect.y > eps)
                next.push_back(FreeRect{rect.x, rect.y, rect.width, occY - rect.y});
            if (rect.y + rect.height - (occY + occH) > eps)
                next.push_back(FreeRect{rect.x, occY + occH, rect.width,
                                        rect.y + rect.height - (occY + occH)});
        }

        // Keep the free list maximal: drop copies and rectangles that another
        // free rectangle already contains.
        std::vector<char> drop(next.size(), 0);
        for (std::size_t i = 0; i < next.size(); ++i) {
            for (std::size_t j = 0; j < next.size(); ++j) {
                if (i == j || drop[i]) continue;
                if (!contains(next[j], next[i], eps)) continue;
                const double areaI = next[i].width * next[i].height;
                const double areaJ = next[j].width * next[j].height;
                if (areaJ > areaI + eps || (areaJ >= areaI - eps && j < i)) {
                    drop[i] = 1;
                    break;
                }
            }
        }
        freeRects.clear();
        for (std::size_t i = 0; i < next.size(); ++i)
            if (!drop[i] && next[i].width > eps && next[i].height > eps)
                freeRects.push_back(next[i]);

        double bestRemnant = 0.0;
        for (const FreeRect& rect : freeRects)
            bestRemnant = std::max(bestRemnant, rect.width * rect.height);
        const std::size_t sheet = static_cast<std::size_t>(layout.sheetCount - 1);
        if (sheetBestRemnants.size() <= sheet) sheetBestRemnants.resize(sheet + 1, 0.0);
        if (std::fabs(bestRemnant - sheetBestRemnants[sheet]) > eps) {
            layout.reusableRemnantArea += bestRemnant - sheetBestRemnants[sheet];
            sheetBestRemnants[sheet] = bestRemnant;
        }
    };

    for (const Instance& part : instances) {
        const Orientation orientations[2] = {
            Orientation{part.width, part.length, false},
            Orientation{part.length, part.width, true},
        };
        int bestRect = -1;
        Orientation bestOrientation;
        const auto better = [&](int rectIndex, const Orientation& orientation) {
            if (bestRect < 0) return true;
            const FreeRect& candidate = freeRects[static_cast<std::size_t>(rectIndex)];
            const FreeRect& best = freeRects[static_cast<std::size_t>(bestRect)];
            const double candidateAcross = candidate.width - orientation.across;
            const double candidateDepth = candidate.height - orientation.depth;
            const double bestAcross = best.width - bestOrientation.across;
            const double bestDepth = best.height - bestOrientation.depth;
            const double candidateShort = std::min(candidateAcross, candidateDepth);
            const double bestShort = std::min(bestAcross, bestDepth);
            const double candidateLong = std::max(candidateAcross, candidateDepth);
            const double bestLong = std::max(bestAcross, bestDepth);
            const double candidateArea = candidate.width * candidate.height -
                                         orientation.across * orientation.depth;
            const double bestArea = best.width * best.height -
                                    bestOrientation.across * bestOrientation.depth;
            if (placementMode != 0) {
                const double candidateScores[3] = {
                    placementMode == 1 ? candidateShort
                                       : placementMode == 2 ? candidateArea : candidateLong,
                    placementMode == 1 ? candidateLong : candidateShort,
                    placementMode == 2 ? candidateLong : candidateArea,
                };
                const double bestScores[3] = {
                    placementMode == 1 ? bestShort
                                       : placementMode == 2 ? bestArea : bestLong,
                    placementMode == 1 ? bestLong : bestShort,
                    placementMode == 2 ? bestLong : bestArea,
                };
                for (int score = 0; score < 3; ++score) {
                    if (candidateScores[score] < bestScores[score] - eps) return true;
                    if (candidateScores[score] > bestScores[score] + eps) return false;
                }
            }
            if (candidate.y != best.y) return candidate.y < best.y - eps;
            if (candidate.x != best.x) return candidate.x < best.x - eps;
            if (orientation.rotated != bestOrientation.rotated)
                return !orientation.rotated;
            return orientation.depth < bestOrientation.depth - eps;
        };

        // Stronger than a shelf: every free rectangle on the sheet is tried, so
        // a short piece can fill the space beside a taller one.
        for (int index = 0; index < static_cast<int>(freeRects.size()); ++index) {
            const FreeRect& rect = freeRects[static_cast<std::size_t>(index)];
            for (const Orientation& orientation : orientations) {
                if (orientation.across > rect.width + eps ||
                    orientation.depth > rect.height + eps)
                    continue;
                if (better(index, orientation)) {
                    bestRect = index;
                    bestOrientation = orientation;
                }
            }
        }

        bool placed = false;
        if (bestRect >= 0) {
            const FreeRect rect = freeRects[static_cast<std::size_t>(bestRect)];
            place(part, bestOrientation, rect.x, rect.y);
            placed = true;
        } else {
            // A fresh sheet, started only when a piece actually fits on it.
            for (const Orientation& orientation : orientations) {
                if (orientation.across > sheetWidth + eps ||
                    orientation.depth > sheetLength + eps)
                    continue;
                ++layout.sheetCount;
                freeRects.clear();
                freeRects.push_back(wholeSheet);
                sheetBestRemnants.push_back(0.0);
                place(part, orientation, 0.0, 0.0);
                placed = true;
                break;
            }
        }

        if (!placed)
            layout.unplaced.push_back(SheetItem{items[static_cast<std::size_t>(part.item)].name,
                                                part.length, part.width, 1,
                                                items[static_cast<std::size_t>(part.item)].thickness});
    }

    layout.sheetArea = static_cast<double>(layout.sheetCount) * sheetWidth * sheetLength;
    return layout;
}

}  // namespace

SheetLayout packSheets(const std::vector<SheetItem>& items, double sheetWidth,
                       double sheetLength, double kerf, double sheetThickness)
{
    SheetLayout best;
    bool haveBest = false;
    const double eps = 1e-9;
    std::size_t copyCount = 0;
    for (const SheetItem& item : items)
        copyCount += static_cast<std::size_t>(std::max(1, item.quantity));
    const int sortModes = copyCount > 200 ? 2 : copyCount > 50 ? 3 : 5;
    const int placementModes = copyCount > 200 ? 2 : 4;
    for (int sortMode = 0; sortMode < sortModes; ++sortMode) {
        for (int placementMode = 0; placementMode < placementModes; ++placementMode) {
            SheetLayout candidate = packSheetsCandidate(items, sheetWidth, sheetLength, kerf,
                                                        sheetThickness, sortMode, placementMode);
            const bool better =
                !haveBest || candidate.sheetCount < best.sheetCount ||
                (candidate.sheetCount == best.sheetCount &&
                 (candidate.placements.size() > best.placements.size() ||
                  (candidate.placements.size() == best.placements.size() &&
                   candidate.reusableRemnantArea > best.reusableRemnantArea + eps)));
            if (!better) continue;
            best = std::move(candidate);
            haveBest = true;
        }
    }
    return best;
}

std::vector<SheetItem> sheetItemsFromParts(const PartsCollection& collection)
{
    std::vector<SheetItem> items;
    for (const PartGroup& part : collection.parts) {
        if (!part.isBoard) continue;
        items.push_back(SheetItem{part.role, part.length, part.width,
                                  partQuantity(collection, part), part.thickness});
    }
    return items;
}

}  // namespace wb
