#include "nesting.h"

#include <algorithm>
#include <cmath>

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

/// One row of pieces across the sheet. Pieces always sit at the same `y`; the
/// row grows taller when a deeper piece joins it.
struct Shelf {
    double y = 0.0;
    double height = 0.0;
    double cursor = 0.0;
};

}  // namespace

SheetLayout packSheets(const std::vector<SheetItem>& items, double sheetWidth,
                       double sheetLength, double kerf)
{
    SheetLayout layout;
    if (!(sheetWidth > 0.0) || !(sheetLength > 0.0)) return layout;
    const double gap = std::max(0.0, kerf);
    const double eps = 1e-9;
    // A piece may sit flush with a sheet edge, using the factory edge as its
    // own edge. The kerf is kept only between pieces and between rows.
    const double limitX = sheetWidth;
    const double limitY = sheetLength;

    std::vector<Instance> instances;
    for (int index = 0; index < static_cast<int>(items.size()); ++index) {
        const SheetItem& item = items[index];
        const int copies = std::max(1, item.quantity);
        if (!(item.length > 0.0) || !(item.width > 0.0)) {
            for (int copy = 0; copy < copies; ++copy)
                layout.unplaced.push_back(SheetItem{item.name, item.length, item.width, 1});
            continue;
        }
        for (int copy = 0; copy < copies; ++copy) {
            instances.push_back(Instance{index, item.length, item.width,
                                         item.length * item.width,
                                         static_cast<int>(instances.size())});
        }
    }
    std::sort(instances.begin(), instances.end(), [](const Instance& a, const Instance& b) {
        const double aLong = std::max(a.length, a.width);
        const double bLong = std::max(b.length, b.width);
        if (aLong != bLong) return aLong > bLong;
        if (a.area != b.area) return a.area > b.area;
        return a.serial < b.serial;
    });

    std::vector<Shelf> shelves;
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
    };

    for (const Instance& part : instances) {
        const Orientation orientations[2] = {
            Orientation{part.width, part.length, false},
            Orientation{part.length, part.width, true},
        };
        bool placed = false;

        // The open shelf on the current sheet.
        if (!placed && !shelves.empty()) {
            for (const Orientation& orientation : orientations) {
                Shelf& shelf = shelves.back();
                const double height = std::max(shelf.height, orientation.depth);
                if (shelf.cursor + orientation.across > limitX + eps) continue;
                if (shelf.y + height > limitY + eps) continue;
                place(part, orientation, shelf.cursor, shelf.y);
                shelf.cursor += orientation.across + gap;
                shelf.height = height;
                placed = true;
                break;
            }
        }

        // A fresh shelf below the open one, on the same sheet.
        if (!placed && !shelves.empty()) {
            const double y = shelves.back().y + shelves.back().height + gap;
            for (const Orientation& orientation : orientations) {
                if (orientation.across > limitX + eps) continue;
                if (y + orientation.depth > limitY + eps) continue;
                place(part, orientation, 0.0, y);
                shelves.push_back(Shelf{y, orientation.depth, orientation.across + gap});
                placed = true;
                break;
            }
        }

        // A fresh sheet, started only when a piece actually fits on it.
        if (!placed) {
            for (const Orientation& orientation : orientations) {
                if (orientation.across > limitX + eps) continue;
                if (orientation.depth > limitY + eps) continue;
                ++layout.sheetCount;
                shelves.clear();
                place(part, orientation, 0.0, 0.0);
                shelves.push_back(Shelf{0.0, orientation.depth, orientation.across + gap});
                placed = true;
                break;
            }
        }

        if (!placed)
            layout.unplaced.push_back(SheetItem{items[static_cast<std::size_t>(part.item)].name,
                                                part.length, part.width, 1});
    }

    layout.sheetArea = static_cast<double>(layout.sheetCount) * sheetWidth * sheetLength;
    return layout;
}

std::vector<SheetItem> sheetItemsFromParts(const PartsCollection& collection)
{
    std::vector<SheetItem> items;
    for (const PartGroup& part : collection.parts) {
        if (!part.isBoard) continue;
        items.push_back(SheetItem{part.role, part.length, part.width,
                                  partQuantity(collection, part)});
    }
    return items;
}

}  // namespace wb
