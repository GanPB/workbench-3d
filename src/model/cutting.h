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

/// One stock option the user has on hand or can buy: a material/stock name, a
/// length, a cross-section and a finite on-hand count. A zero `width` or
/// `thickness` means the section is not checked. Options are never mixed on
/// one board; each board comes from exactly one option.
struct StockOption {
    std::string name;
    double length = 0.0;
    double width = 0.0;
    double thickness = 0.0;
    int available = 0;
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

/// One board in the plan: the stock option it comes from, its own length and
/// cross-section, and whether it is already on hand or has to be bought.
struct CutBoard {
    int option = 0;
    std::string stockName;
    double length = 0.0;
    double width = 0.0;
    double thickness = 0.0;
    bool inStock = false;
};

/// How many boards of one stock option have to be bought.
struct StockPurchase {
    int option = 0;
    std::string stockName;
    double length = 0.0;
    double width = 0.0;
    double thickness = 0.0;
    int count = 0;
};

/// The result of cutting the items from long stock. Read-only over the model.
struct CutPlan {
    /// Stock pieces that receive at least one cut.
    int boardCount = 0;
    /// Total number of stock pieces on hand across all options.
    int availableCount = 0;
    /// Length, width and thickness of the first stock option, in metres. Kept
    /// for the single-stock workflow; every board carries its own dimensions
    /// in `boards`.
    double stockLength = 0.0;
    double stockWidth = 0.0;
    double stockThickness = 0.0;
    /// Every board in the plan, in board-index order.
    std::vector<CutBoard> boards;
    std::vector<CutPlacement> placements;
    /// Copies that fit on no stock piece, one entry per copy.
    std::vector<CutItem> unplaced;
    /// Sum of the placed piece lengths, in metres (kerf gaps excluded).
    double usedLength = 0.0;
    /// Sum of placed piece volumes, in cubic metres.
    double usedVolume = 0.0;

    /// Stock pieces that are already on hand.
    int inStockCount() const;
    /// Stock pieces that have to be bought beyond the on-hand counts.
    int extraCount() const;
    /// True when `board` is one of the on-hand stock pieces.
    bool boardInStock(int board) const;
    /// Length of one board, in metres. Returns 0 for an out-of-range board.
    double boardLength(int board) const;
    /// Cross-section of one board, in metres. Zero means the section is not
    /// checked for that board.
    double boardWidth(int board) const;
    double boardThickness(int board) const;
    /// Material/stock name of one board, empty when the option has none.
    std::string boardStockName(int board) const;
    /// Usable material left after the last piece on `board`, in metres. This
    /// does not subtract a final trim kerf, matching the gap rule between
    /// pieces.
    double boardOffcut(int board) const;
    /// Share of the used stock outside the placed pieces. Each board uses its
    /// own volume when its section is known, otherwise its length. Returns 0
    /// when no stock is in use.
    double waste() const;
    /// Boards that have to be bought, grouped by stock option in the order the
    /// options first appear in the plan.
    std::vector<StockPurchase> purchases() const;
};

/// The two shop-practical guillotine strategies. `FreeBlocks` crosscuts a
/// whole-width blank first, then rips its strips across width and thickness.
/// `LongStrips` rips full-length strips first, then crosscuts pieces from them.
enum class CutStrategy {
    FreeBlocks,
    LongStrips,
};

/// Packs pieces into stock boards with a greedy 3D guillotine layout, across
/// any number of stock options. Each piece takes the near corner of the
/// smallest free block it fits; the block is then split according to
/// `strategy`, keeping kerf between every piece and residual block.
/// `FreeBlocks` splits length first (crosscut a whole-width blank, then rip
/// strips and split thickness layers); `LongStrips` splits width and thickness
/// first (rip full-length strips, then crosscut pieces from them). A piece
/// with a cross-section prefers the options whose section fits it most tightly,
/// so 40 x 40 pieces use 40 x 40 stock rather than filling a wider board that
/// is already open. Once the tight options are used up, a compatible free block
/// on a wider board, then another fitting option on hand, is used before
/// recommending a purchase; pieces without a section may use any fitting
/// option. Every board uses the length and cross-section of its own option,
/// and the cross-section may turn 90 degrees. On-hand stock is used before any
/// board is bought: when a piece needs a new board, a fitting option with stock
/// left on hand comes first, then the smallest fitting option to buy. A piece
/// that fits no option, or has a non-positive length, is listed in `unplaced`.
/// A zero stock section skips section packing, as does a piece with no
/// cross-section dimensions. Pure: it reads nothing and changes nothing.
CutPlan packStockOptions(const std::vector<CutItem>& items,
                         const std::vector<StockOption>& options, double kerf,
                         CutStrategy strategy = CutStrategy::FreeBlocks);

/// Single-stock convenience wrapper around `packStockOptions`: one option with
/// the given length, section and on-hand count.
CutPlan packStock(const std::vector<CutItem>& items, double stockLength, double kerf,
                  int availableCount, double stockWidth = 0.0,
                  double stockThickness = 0.0,
                  CutStrategy strategy = CutStrategy::FreeBlocks);

/// The document's board parts as stock cutting items; a part that is not a box
/// board is skipped, because its size is only a bounding box.
std::vector<CutItem> cutItemsFromParts(const PartsCollection& collection);

}  // namespace wb
