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
    /// Share of the used stock that is not part of a placed piece: 0 for a
    /// perfect fill, 1 for no placed piece, 0 when no stock is used.
    double waste() const;
};

/// Packs the items along long stock, choosing the arrangement that uses as few
/// stock pieces as possible and, among equal counts, the tightest fit so spare
/// boards keep the longest remnant. Pieces are sorted longest first and placed
/// into the board where they fit with the least material left; a new board is
/// opened only when no existing board can take the piece. The kerf sits only
/// between pieces, so a piece may sit flush with either factory end. A piece
/// longer than the stock, wider or thicker than the stock section (allowing a
/// 90-degree turn of the cross-section), or with a non-positive length is
/// listed in `unplaced`. A zero stock width or thickness skips the section
/// check, as does a piece with no cross-section dimensions. `availableCount`
/// only classifies which resulting boards are in stock and which are extras to
/// buy. Pure: it reads nothing and changes nothing.
CutPlan packStock(const std::vector<CutItem>& items, double stockLength, double kerf,
                  int availableCount, double stockWidth = 0.0,
                  double stockThickness = 0.0);

/// The document's board parts as stock cutting items; a part that is not a box
/// board is skipped, because its size is only a bounding box.
std::vector<CutItem> cutItemsFromParts(const PartsCollection& collection);

}  // namespace wb
