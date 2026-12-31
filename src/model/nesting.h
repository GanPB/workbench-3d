#pragma once

#include <string>
#include <vector>

#include "model/parts.h"

namespace wb {

/// One rectangular piece to cut from sheet goods. `length` and `width` are the
/// part's own sides in metres; `quantity` is how many copies are needed.
struct SheetItem {
    std::string name;
    double length = 0.0;
    double width = 0.0;
    int quantity = 1;
    /// Part thickness in metres. Zero means the thickness is not constrained.
    /// Project board parts carry their thickness; typed pieces leave it zero.
    double thickness = 0.0;
};

/// One piece placed on a sheet. `x` runs across the sheet width from the left
/// edge and `y` runs down the sheet length from the top edge. A piece may sit
/// flush with the sheet edge (x or y at zero). `length` and `width` are the
/// piece's sides as placed: after a rotation they are swapped from the item.
struct SheetPlacement {
    /// 0-based sheet number.
    int sheet = 0;
    /// Index into the items list.
    int item = 0;
    double x = 0.0;
    double y = 0.0;
    double length = 0.0;
    double width = 0.0;
    /// True when the piece is turned a quarter turn to fit.
    bool rotated = false;
};

/// The result of packing the items on sheets. Read-only over the model.
struct SheetLayout {
    /// Sheets that receive at least one piece.
    int sheetCount = 0;
    std::vector<SheetPlacement> placements;
    /// Copies that fit on no sheet, one entry per copy.
    std::vector<SheetItem> unplaced;
    /// Area of the placed pieces, in square metres.
    double usedArea = 0.0;
    /// Area of the sheets used, in square metres.
    double sheetArea = 0.0;
    /// Sum of the largest reusable rectangular remnant on each used sheet.
    double reusableRemnantArea = 0.0;

    /// Fraction of the used sheets that is waste: 0 for a perfect pack, 1 for
    /// no placed piece, 0 when no sheet is used.
    double waste() const
    {
        if (!(sheetArea > 0.0)) return 0.0;
        const double fraction = 1.0 - usedArea / sheetArea;
        return fraction < 0.0 ? 0.0 : fraction;
    }
};

/// Tries several maximal-rectangle packings with different piece orders and
/// placement scores, then returns the plan with the fewest sheets and the most
/// useful remaining rectangles. Pieces may sit flush with the sheet edges; a
/// `kerf` gap separates pieces and stays in the free list. A piece is turned a
/// quarter turn when that lets it fit; a piece that fits no sheet in either
/// direction is listed in `unplaced`. When `sheetThickness` is positive, a
/// piece with a known thickness thicker than the sheet is listed in `unplaced`
/// (a zero item thickness skips the check). This is a multi-heuristic search,
/// not a proof of global optimality. Pure: it reads nothing and changes nothing.
SheetLayout packSheets(const std::vector<SheetItem>& items, double sheetWidth,
                       double sheetLength, double kerf, double sheetThickness = 0.0);

/// The document's board parts as sheet items; a part that is not a box board
/// is skipped, because its size is only a bounding box.
std::vector<SheetItem> sheetItemsFromParts(const PartsCollection& collection);

}  // namespace wb
