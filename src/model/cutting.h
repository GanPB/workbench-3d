#pragma once

#include <string>
#include <vector>

#include "model/parts.h"

namespace wb {

/// One piece to cut from long stock. `length`, `width` and `thickness` are in
/// metres and `quantity` is how many copies are needed. A zero `width` or
/// `thickness` means the cross-section is not constrained, so only the length
/// is checked; project board parts fill all three.
struct CutItem {
    std::string name;
    double length = 0.0;
    int quantity = 1;
    double width = 0.0;
    double thickness = 0.0;
};

/// One piece placed along a stock length. `board` is the 0-based stock piece,
/// `start` is the distance from its factory end, and `length` is the piece's
/// length along the stock.
struct CutPlacement {
    int board = 0;
    int item = 0;
    double start = 0.0;
    double length = 0.0;
    /// Cross-section position and size of this cut, in metres.
    double widthOffset = 0.0;
    double thicknessOffset = 0.0;
    double width = 0.0;
    double thickness = 0.0;
};

/// The result of cutting the items from long stock. Read-only over the model.
struct CutPlan {
    /// Stock pieces that receive at least one cut.
    int boardCount = 0;
    /// How many stock pieces the user has on hand. Board indices below this
    /// count are in stock; the rest have to be bought.
    int availableCount = 0;
    /// Length of one stock piece, in metres.
    double stockLength = 0.0;
    /// Stock cross-section, in metres. Zero means the section is not checked.
    double stockWidth = 0.0;
    double stockThickness = 0.0;
    std::vector<CutPlacement> placements;
    /// Copies that fit on no stock piece, one entry per copy.
    std::vector<CutItem> unplaced;
    /// Sum of the placed piece lengths, in metres (kerf gaps excluded).
    double usedLength = 0.0;
    /// Sum of placed piece volumes, in cubic metres.
    double usedVolume = 0.0;

    /// Stock pieces that are already on hand.
    int inStockCount() const;
    /// Stock pieces that have to be bought beyond the on-hand count.
    int extraCount() const;
    /// True when `board` is one of the on-hand stock pieces.
    bool boardInStock(int board) const;
    /// Usable material left after the last piece on `board`, in metres. This
    /// does not subtract a final trim kerf, matching the gap rule between
    /// pieces.
    double boardOffcut(int board) const;
    /// Share of the used stock outside the placed pieces. Uses volume when the
    /// stock section is known, otherwise length. Returns 0 when no stock is in use.
    double waste() const;
};

/// Packs pieces along stock length and across the stock cross-section using a
/// best-fit heuristic. Pieces may share a section lane sequentially, or occupy
/// separate lanes when their lengths overlap. The cross-section may turn 90
/// degrees. Kerf is kept between length cuts and section lanes. A piece that
/// exceeds stock length or cross-section, or has a non-positive length, is
/// listed in `unplaced`. A zero stock section skips section packing, as does a
/// piece with no cross-section dimensions. `availableCount` classifies the
/// resulting boards as in stock or extra. Pure: it reads nothing and changes
/// nothing.
CutPlan packStock(const std::vector<CutItem>& items, double stockLength, double kerf,
                  int availableCount, double stockWidth = 0.0,
                  double stockThickness = 0.0);

/// The document's board parts as stock cutting items; a part that is not a box
/// board is skipped, because its size is only a bounding box.
std::vector<CutItem> cutItemsFromParts(const PartsCollection& collection);

}  // namespace wb
