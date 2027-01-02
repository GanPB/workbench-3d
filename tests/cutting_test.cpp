// Long-stock cutting plans: best-fit packing with kerf, on-hand classification
// and project board parts. No Qt, no window.

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "model/cutting.h"
#include "model/document.h"
#include "model/parts.h"

namespace {

int failures = 0;

void checkFailed(const std::string& what, const char* file, int line)
{
    std::printf("cutting_test: FAIL - %s (%s:%d)\n", what.c_str(), file, line);
    ++failures;
}
#define check(condition, what) do { if (!(condition)) checkFailed((what), __FILE__, __LINE__); } while (0)

bool near(double a, double b, double eps = 1e-9) { return std::abs(a - b) <= eps; }

const wb::CutPlacement* placementOn(const wb::CutPlan& plan, int board, int order)
{
    int seen = 0;
    for (const wb::CutPlacement& placement : plan.placements) {
        if (placement.board != board) continue;
        if (seen == order) return &placement;
        ++seen;
    }
    return nullptr;
}

int piecesOn(const wb::CutPlan& plan, int board)
{
    int count = 0;
    for (const wb::CutPlacement& placement : plan.placements)
        if (placement.board == board) ++count;
    return count;
}

/// Checks every placement against its own board's length and cross-section, so
/// the check also covers mixed stock options.
bool placementsFitWithoutOverlap(const wb::CutPlan& plan, double eps = 1e-9)
{
    for (std::size_t i = 0; i < plan.placements.size(); ++i) {
        const wb::CutPlacement& a = plan.placements[i];
        if (a.board < 0 || a.board >= plan.boardCount || a.start < -eps ||
            a.start + a.length > plan.boardLength(a.board) + eps)
            return false;
        const double boardWidth = plan.boardWidth(a.board);
        const double boardThickness = plan.boardThickness(a.board);
        if (boardWidth > 0.0 &&
            (a.widthOffset < -eps || a.widthOffset + a.width > boardWidth + eps))
            return false;
        if (boardThickness > 0.0 &&
            (a.thicknessOffset < -eps ||
             a.thicknessOffset + a.thickness > boardThickness + eps))
            return false;
        for (std::size_t j = i + 1; j < plan.placements.size(); ++j) {
            const wb::CutPlacement& b = plan.placements[j];
            if (a.board != b.board) continue;
            const bool lengthOverlap = a.start < b.start + b.length - eps &&
                                       b.start < a.start + a.length - eps;
            const bool widthOverlap = a.widthOffset < b.widthOffset + b.width - eps &&
                                      b.widthOffset < a.widthOffset + a.width - eps;
            const bool thicknessOverlap =
                a.thicknessOffset < b.thicknessOffset + b.thickness - eps &&
                b.thicknessOffset < a.thicknessOffset + a.thickness - eps;
            if (lengthOverlap && widthOverlap && thicknessOverlap) return false;
        }
    }
    return true;
}

/// True when every pair of pieces on a board that touch in two axes is
/// separated by at least one kerf in the third, and no two overlap in 3D.
bool kerfGapsRespected(const wb::CutPlan& plan, double kerf, double eps = 1e-6)
{
    for (std::size_t i = 0; i < plan.placements.size(); ++i) {
        const wb::CutPlacement& a = plan.placements[i];
        for (std::size_t j = i + 1; j < plan.placements.size(); ++j) {
            const wb::CutPlacement& b = plan.placements[j];
            if (a.board != b.board) continue;
            const bool xOverlap = a.start < b.start + b.length - eps &&
                                  b.start < a.start + a.length - eps;
            const bool yOverlap =
                a.widthOffset < b.widthOffset + b.width - eps &&
                b.widthOffset < a.widthOffset + a.width - eps;
            const bool zOverlap =
                a.thicknessOffset < b.thicknessOffset + b.thickness - eps &&
                b.thicknessOffset < a.thicknessOffset + a.thickness - eps;
            if (xOverlap && yOverlap && zOverlap) return false;
            const auto gap = [](double loA, double hiA, double loB, double hiB) {
                return std::max(loB - hiA, loA - hiB);
            };
            if (yOverlap && zOverlap) {
                const double gx = gap(a.start, a.start + a.length, b.start,
                                      b.start + b.length);
                if (gx < kerf - eps) return false;
            } else if (xOverlap && zOverlap) {
                const double gy = gap(a.widthOffset, a.widthOffset + a.width,
                                      b.widthOffset, b.widthOffset + b.width);
                if (gy < kerf - eps) return false;
            } else if (xOverlap && yOverlap) {
                const double gz = gap(a.thicknessOffset, a.thicknessOffset + a.thickness,
                                      b.thicknessOffset, b.thicknessOffset + b.thickness);
                if (gz < kerf - eps) return false;
            }
        }
    }
    return true;
}

}  // namespace

int main()
{
    const double kerf = 0.0032;
    const double stock = 3.2;

    {
        // The example from the user: 4 x 400 mm and 6 x 280 mm from 3.2 m stock.
        std::vector<wb::CutItem> items = {
            wb::CutItem{"Rail", 0.400, 4},
            wb::CutItem{"Stretcher", 0.280, 6},
        };
        const wb::CutPlan plan = wb::packStock(items, stock, kerf, 1);
        check(plan.boardCount == 2, "the example needs two boards");
        check(plan.placements.size() == 10, "all ten pieces are placed");
        check(plan.unplaced.empty(), "nothing is left unplaced");
        check(plan.inStockCount() == 1, "one board is in stock");
        check(plan.extraCount() == 1, "one board has to be bought");
        check(plan.boardInStock(0) && !plan.boardInStock(1),
              "only the first board is in stock");
        check(!plan.boardInStock(-1) && !plan.boardInStock(2),
              "out-of-range boards are not in stock");
        check(near(plan.usedLength, 4 * 0.4 + 6 * 0.28), "used length is the piece total");
        check(near(plan.waste(), 1.0 - plan.usedLength / (2.0 * stock)),
              "waste is the share of the used stock outside the pieces");

        check(piecesOn(plan, 0) == 9 && piecesOn(plan, 1) == 1,
              "best-fit fills the first board and leaves one piece for the extra");
        const wb::CutPlacement* first = placementOn(plan, 0, 0);
        check(first && near(first->start, 0.0) && near(first->length, 0.4),
              "the first cut starts at the factory end");
        bool kerfOk = true;
        for (int board = 0; board < plan.boardCount; ++board) {
            const wb::CutPlacement* previous = nullptr;
            for (int order = 0; order < piecesOn(plan, board); ++order) {
                const wb::CutPlacement* current = placementOn(plan, board, order);
                if (!current) {
                    kerfOk = false;
                    break;
                }
                if (previous) {
                    const double gap = current->start - (previous->start + previous->length);
                    if (!near(gap, kerf, 1e-9)) kerfOk = false;
                }
                if (current->start + current->length > stock + 1e-9) kerfOk = false;
                previous = current;
            }
        }
        check(kerfOk, "cuts sit in order with exactly one kerf between pieces and fit the stock");
        check(near(plan.boardOffcut(0), stock - (4 * 0.4 + 5 * 0.28 + 8 * kerf)),
              "the first board's offcut accounts for the pieces and kerfs");
        check(near(plan.boardOffcut(1), stock - 0.28),
              "the extra board keeps a long offcut");
        check(near(plan.boardOffcut(-1), 0.0) && near(plan.boardOffcut(5), 0.0),
              "an out-of-range board has no offcut");
    }

    {
        // Exact-length fits: a single full-length piece fits, but two halves
        // need the kerf gap between them.
        const std::vector<wb::CutItem> exact = {wb::CutItem{"Full", stock, 1}};
        const wb::CutPlan one = wb::packStock(exact, stock, kerf, 0);
        check(one.boardCount == 1 && one.placements.size() == 1 && one.unplaced.empty(),
              "a full-length piece fits exactly");
        check(one.inStockCount() == 0 && one.extraCount() == 1,
              "with none on hand the board is extra");

        const std::vector<wb::CutItem> halves = {wb::CutItem{"Half", stock / 2.0, 2}};
        const wb::CutPlan noKerf = wb::packStock(halves, stock, 0.0, 1);
        check(noKerf.boardCount == 1 && noKerf.placements.size() == 2,
              "two halves fit exactly with no kerf");
        const wb::CutPlan withKerf = wb::packStock(halves, stock, kerf, 1);
        check(withKerf.boardCount == 2,
              "the kerf pushes the second half onto another board");
        const wb::CutPlan singleKerf = wb::packStock(exact, stock, kerf, 1);
        check(singleKerf.boardCount == 1 && singleKerf.placements.size() == 1,
              "a piece flush at both ends needs no kerf");
    }

    {
        // Pieces that cannot fit are listed, one per copy, and invalid lengths
        // too. Stock length itself must be positive.
        std::vector<wb::CutItem> items = {
            wb::CutItem{"Too long", 4.0, 2},
            wb::CutItem{"Zero", 0.0, 1},
            wb::CutItem{"Negative", -0.5, 3},
            wb::CutItem{"Good", 0.5, 1},
        };
        const wb::CutPlan plan = wb::packStock(items, stock, kerf, 1);
        check(plan.boardCount == 1 && plan.placements.size() == 1,
              "only the fitting piece is placed");
        check(plan.unplaced.size() == 6,
              "every impossible copy is listed as unplaced");
        int tooLong = 0;
        int zero = 0;
        int negative = 0;
        for (const wb::CutItem& entry : plan.unplaced) {
            if (entry.name == "Too long") ++tooLong;
            if (entry.name == "Zero") ++zero;
            if (entry.name == "Negative") ++negative;
            if (entry.quantity != 1) tooLong += 100;
        }
        check(tooLong == 2 && zero == 1 && negative == 3,
              "unplaced copies are counted one by one under their names");

        const wb::CutPlan badStock = wb::packStock(items, 0.0, kerf, 1);
        check(badStock.boardCount == 0 && badStock.placements.empty() &&
                  badStock.unplaced.empty(),
              "a non-positive stock length produces an empty plan");
        const wb::CutPlan empty = wb::packStock({}, stock, kerf, 1);
        check(empty.boardCount == 0 && near(empty.waste(), 0.0),
              "an empty list uses no boards and has no waste");
    }

    {
        // On-hand count only classifies boards; the packing stays the same.
        const std::vector<wb::CutItem> items = {wb::CutItem{"Piece", 1.0, 5}};
        const wb::CutPlan three = wb::packStock(items, 2.5, 0.1, 0);
        check(three.boardCount == 3, "five 1 m pieces with 0.1 m kerf need three boards");
        check(three.inStockCount() == 0 && three.extraCount() == 3,
              "with zero on hand every board is extra");
        const wb::CutPlan two = wb::packStock(items, 2.5, 0.1, 2);
        check(two.boardCount == 3 && two.inStockCount() == 2 && two.extraCount() == 1,
              "two on hand leaves one board to buy");
        const wb::CutPlan many = wb::packStock(items, 2.5, 0.1, 10);
        check(many.boardCount == 3 && many.inStockCount() == 3 && many.extraCount() == 0,
              "more stock on hand than needed means nothing to buy");
        check(three.placements.size() == many.placements.size(),
              "available count does not change placement count");
        bool same = three.placements.size() == many.placements.size();
        if (same) {
            for (std::size_t i = 0; i < three.placements.size(); ++i) {
                const wb::CutPlacement& a = three.placements[i];
                const wb::CutPlacement& b = many.placements[i];
                if (a.board != b.board || a.item != b.item || !near(a.start, b.start) ||
                    !near(a.length, b.length))
                    same = false;
            }
        }
        check(same, "available count leaves the packing untouched");
        check(near(two.boardOffcut(0), 2.5 - (2.0 + 0.1)) &&
                  near(two.boardOffcut(1), 2.5 - (2.0 + 0.1)),
              "the first two boards take two pieces each");
        check(near(two.boardOffcut(2), 1.5),
              "the last board takes the remaining piece");
    }

    {
        // Project board parts become cut items with their quantities; other
        // shapes are skipped.
        wb::Document document;
        document.addBoard(wb::Vec3(0.0, 0.0, 0.0), 2.0, 0.03, 0.3, "Shelf 1");
        document.addBoard(wb::Vec3(3.0, 0.0, 0.0), 2.0, 0.03, 0.3, "Shelf 2");
        document.addBoard(wb::Vec3(6.0, 0.0, 0.0), 1.2, 0.03, 0.3, "Side");
        const wb::PartsCollection parts = wb::collectParts(document);
        const std::vector<wb::CutItem> items = wb::cutItemsFromParts(parts);
        check(items.size() == 2, "the project boards become two cut items");
        if (items.size() == 2) {
            check(items[0].name == "Shelf" && near(items[0].length, 2.0) &&
                      items[0].quantity == 2,
                  "matching boards group into one item with their quantity");
            check(items[1].name == "Side" && near(items[1].length, 1.2) &&
                      items[1].quantity == 1,
                  "the other board keeps its own length");
            check(near(items[0].width, 0.3) && near(items[0].thickness, 0.03),
                  "project parts carry their cross-section into the cutting list");
        }
        wb::Document empty;
        check(wb::cutItemsFromParts(wb::collectParts(empty)).empty(),
              "an empty project has no cut items");

        // Generic group names with different board sizes are kept apart by
        // adding each part's section to the shared role name.
        wb::Document groups;
        groups.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.700, 0.040, 0.040, "Group 1");
        groups.addBoard(wb::Vec3(1.0, 0.0, 0.0), 0.700, 0.040, 0.040, "Group 2");
        groups.addBoard(wb::Vec3(2.0, 0.0, 0.0), 0.400, 0.040, 0.070, "Group 3");
        const std::vector<wb::CutItem> named = wb::cutItemsFromParts(wb::collectParts(groups));
        check(named.size() == 2, "two different board sizes become two cut items");
        if (named.size() == 2) {
            check(named[0].name == "Group 700 × 40 × 40" && named[0].quantity == 2 &&
                      named[1].name == "Group 400 × 70 × 40" && named[1].quantity == 1,
                  "different-sized generic groups get their section in the name");
        }
    }

    {
        // Cross-section fit: a 100 x 15 mm part cannot come from a 2x2
        // (38 x 38 mm) board, fits a 2x6 (140 x 38 mm) one, and may be turned
        // 90 degrees. A zero stock or item section skips the check.
        const std::vector<wb::CutItem> wide = {
            wb::CutItem{"Front", 0.28, 1, 0.100, 0.015},
            wb::CutItem{"Narrow", 0.30, 1, 0.038, 0.015},
        };
        const wb::CutPlan twoByTwo = wb::packStock(wide, stock, kerf, 1, 0.038, 0.038);
        check(twoByTwo.boardCount == 1 && twoByTwo.placements.size() == 1,
              "only the narrow part is placed on 2x2 stock");
        check(twoByTwo.unplaced.size() == 1 && twoByTwo.unplaced[0].name == "Front" &&
                  near(twoByTwo.unplaced[0].width, 0.100) &&
                  near(twoByTwo.unplaced[0].thickness, 0.015),
              "the too-wide part keeps its section in the unplaced list");
        check(near(twoByTwo.stockWidth, 0.038) && near(twoByTwo.stockThickness, 0.038),
              "the plan records the stock cross-section");

        const wb::CutPlan twoBySix = wb::packStock(wide, stock, kerf, 1, 0.140, 0.038);
        check(twoBySix.boardCount == 1 && twoBySix.placements.size() == 2 &&
                  twoBySix.unplaced.empty(),
              "both parts fit 2x6 stock");

        const std::vector<wb::CutItem> rotated = {
            wb::CutItem{"Turned", 0.5, 1, 0.015, 0.100},
        };
        const wb::CutPlan turned = wb::packStock(rotated, stock, kerf, 1, 0.140, 0.038);
        check(turned.boardCount == 1 && turned.placements.size() == 1 &&
                  turned.unplaced.empty(),
              "a part fits when turned 90 degrees in the stock section");
        const wb::CutPlan tooThick = wb::packStock(
            {wb::CutItem{"Block", 0.5, 1, 0.100, 0.100}}, stock, kerf, 1, 0.140, 0.038);
        check(tooThick.boardCount == 0 && tooThick.unplaced.size() == 1,
              "a part thicker than the stock section does not fit");

        const wb::CutPlan unchecked = wb::packStock(wide, stock, kerf, 1);
        check(unchecked.boardCount == 1 && unchecked.placements.size() == 2 &&
                  unchecked.unplaced.empty() &&
                  near(unchecked.stockWidth, 0.0) && near(unchecked.stockThickness, 0.0),
              "a stock with no section skips the cross-section check");
        const wb::CutPlan noItemSection =
            wb::packStock({wb::CutItem{"Plain", 0.5, 1}}, stock, kerf, 1, 0.038, 0.038);
        check(noItemSection.boardCount == 1 && noItemSection.placements.size() == 1,
              "a piece with no section fits any stock section");
    }

    {
        // Known optimum: an 89 x 89 mm stock section holds four 40 x 40 mm
        // full-length pieces with 3.2 mm kerf, but not five.
        const std::vector<wb::CutItem> four = {
            wb::CutItem{"Forty square", 2.0, 4, 0.040, 0.040},
        };
        const wb::CutPlan oneBoard = wb::packStock(four, 2.0, 0.0032, 1, 0.089, 0.089);
        check(oneBoard.boardCount == 1 && oneBoard.placements.size() == 4 &&
                  oneBoard.unplaced.empty(),
              "four full-length 40 mm squares use the optimal single stock board");
        check(placementsFitWithoutOverlap(oneBoard),
              "the four cross-section cuts fit inside stock without overlapping");
        check(near(oneBoard.waste(),
                   1.0 - (4.0 * 2.0 * 0.040 * 0.040) / (2.0 * 0.089 * 0.089)),
              "waste is measured from the occupied stock volume");

        const std::vector<wb::CutItem> five = {
            wb::CutItem{"Forty square", 2.0, 5, 0.040, 0.040},
        };
        const wb::CutPlan twoBoards = wb::packStock(five, 2.0, 0.0032, 1, 0.089, 0.089);
        check(twoBoards.boardCount == 2 && twoBoards.placements.size() == 5 &&
                  twoBoards.unplaced.empty(),
              "a fifth full-length square needs exactly one extra stock board");
        check(placementsFitWithoutOverlap(twoBoards),
              "the multi-board cross-section cuts fit without overlapping");
    }

    {
        // Two available board lengths: the long piece takes the long stock on
        // hand and the short piece takes the short stock on hand, with no buy.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"Long", 2.4, 0.038, 0.038, 1},
            wb::StockOption{"Short", 1.2, 0.038, 0.038, 1},
        };
        const std::vector<wb::CutItem> items = {
            wb::CutItem{"Rail", 2.0, 1, 0.038, 0.038},
            wb::CutItem{"Stretcher", 1.0, 1, 0.038, 0.038},
        };
        const wb::CutPlan plan = wb::packStockOptions(items, options, kerf);
        check(plan.boardCount == 2 && plan.placements.size() == 2 && plan.unplaced.empty(),
              "two available board lengths place both pieces on two boards");
        check(plan.inStockCount() == 2 && plan.extraCount() == 0,
              "two on-hand options cover the cut list with no purchase");
        check(plan.boards.size() == 2 && plan.boardStockName(0) == "Long" &&
                  plan.boardStockName(1) == "Short",
              "each board names the stock option it comes from");
        check(plan.boards.size() == 2 && plan.boards[0].option == 0 &&
                  plan.boards[1].option == 1,
              "each board records its stock option index");
        check(near(plan.boardLength(0), 2.4) && near(plan.boardLength(1), 1.2),
              "each board keeps its own stock length");
        check(near(plan.boardOffcut(0), 0.4) && near(plan.boardOffcut(1), 0.2),
              "offcuts come from each board's own length");
        check(placementsFitWithoutOverlap(plan),
              "mixed-length placements fit their boards without overlapping");
        check(near(plan.waste(), 1.0 - 3.0 / 3.6),
              "waste is measured across all used board lengths");
        check(plan.purchases().empty(), "nothing is recommended for purchase");
    }

    {
        // Mixed sections: the wide piece fits only the 2x6 option and the
        // narrow one fits either, so the narrow piece uses the free 2x2 board.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"2×2", 3.2, 0.038, 0.038, 1},
            wb::StockOption{"2×6", 3.2, 0.140, 0.038, 1},
        };
        const std::vector<wb::CutItem> items = {
            wb::CutItem{"Wide", 3.2, 1, 0.140, 0.038},
            wb::CutItem{"Narrow", 0.30, 1, 0.038, 0.015},
        };
        const wb::CutPlan plan = wb::packStockOptions(items, options, kerf);
        check(plan.boardCount == 2 && plan.placements.size() == 2 && plan.unplaced.empty(),
              "mixed sections place every piece on the option that fits it");
        check(plan.boards.size() == 2 && plan.boards[0].option == 1 &&
                  plan.boards[1].option == 0 && plan.boardStockName(0) == "2×6" &&
                  plan.boardStockName(1) == "2×2",
              "the wide piece takes the 2x6 board and the narrow piece the 2x2 board");
        check(plan.inStockCount() == 2 && plan.extraCount() == 0,
              "both fitting options are on hand");
        check(placementsFitWithoutOverlap(plan),
              "mixed-section placements stay inside their own board section");
    }

    {
        // Exact-section stock keeps the pieces that match it even when a wider
        // board is already open: all five 40 x 40 pieces go on the 3200 x 40 x 40
        // board, and the two 70 x 40 pieces go on their own 3200 x 70 x 40 board.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"40×40", 3.2, 0.040, 0.040, 1},
            wb::StockOption{"70×40", 3.2, 0.070, 0.040, 1},
        };
        const std::vector<wb::CutItem> items = {
            wb::CutItem{"Rail", 0.450, 3, 0.040, 0.040},
            wb::CutItem{"Stretcher", 0.280, 2, 0.040, 0.040},
            wb::CutItem{"Wide", 0.800, 2, 0.070, 0.040},
        };
        const wb::CutPlan plan = wb::packStockOptions(items, options, kerf);
        check(plan.boardCount == 2 && plan.placements.size() == 7 &&
                  plan.unplaced.empty(),
              "the matching-section pieces and wide pieces use two boards");
        check(plan.inStockCount() == 2 && plan.extraCount() == 0,
              "both matching stock options are on hand");
        int narrowBoard = -1;
        int wideBoard = -1;
        for (int board = 0; board < plan.boardCount; ++board) {
            if (plan.boards[static_cast<std::size_t>(board)].option == 0)
                narrowBoard = board;
            else if (plan.boards[static_cast<std::size_t>(board)].option == 1)
                wideBoard = board;
        }
        check(narrowBoard >= 0 && wideBoard >= 0,
              "the plan keeps one board for each stock option");
        check(narrowBoard >= 0 && piecesOn(plan, narrowBoard) == 5 &&
                  wideBoard >= 0 && piecesOn(plan, wideBoard) == 2,
              "the five 40 x 40 pieces share the 40 x 40 board and the wide pieces the 70 x 40 board");
        check(narrowBoard >= 0 &&
                  near(plan.boardOffcut(narrowBoard),
                       3.2 - (3 * 0.450 + 2 * 0.280 + 4 * kerf)) &&
                  wideBoard >= 0 &&
                  near(plan.boardOffcut(wideBoard), 3.2 - (2 * 0.800 + kerf)),
              "each option's offcut accounts for only its own pieces");
        bool flush = true;
        for (const wb::CutPlacement& placement : plan.placements) {
            const int option =
                plan.boards[static_cast<std::size_t>(placement.board)].option;
            if (option == 0 && (!near(placement.widthOffset, 0.0) ||
                                !near(placement.width, 0.040) ||
                                !near(placement.thicknessOffset, 0.0)))
                flush = false;
            if (option == 1 && (!near(placement.widthOffset, 0.0) ||
                                !near(placement.width, 0.070)))
                flush = false;
        }
        check(flush,
              "pieces start at the stock corner with their own section, with no side waste");
        check(placementsFitWithoutOverlap(plan),
              "the exact-section placements fit their boards without overlapping");
    }

    {
        // Mixed widths on one wider board: the 40 mm pieces get their own lane
        // instead of sharing the 80 mm lane, and a kerf separates the lanes.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"150×51", 3.2, 0.150, 0.051, 1},
        };
        const std::vector<wb::CutItem> items = {
            wb::CutItem{"Rail", 0.700, 3, 0.040, 0.040},
            wb::CutItem{"Stretcher", 0.400, 2, 0.070, 0.040},
            wb::CutItem{"Shelf", 0.600, 2, 0.080, 0.040},
        };
        const wb::CutPlan plan = wb::packStockOptions(items, options, kerf);
        check(plan.boardCount == 1 && plan.placements.size() == 7 &&
                  plan.unplaced.empty(),
              "the mixed widths still fit one 150 x 51 board");
        bool sectionsKept = true;
        for (const wb::CutPlacement& placement : plan.placements) {
            const wb::CutItem& item = items[static_cast<std::size_t>(placement.item)];
            if (!near(placement.width, item.width) ||
                !near(placement.thickness, item.thickness))
                sectionsKept = false;
        }
        check(sectionsKept,
              "the mixed-width pieces keep their own sections in the guillotine layout");
        check(placementsFitWithoutOverlap(plan),
              "the mixed-width pieces fit their board without overlapping");
        check(kerfGapsRespected(plan, kerf),
              "every pair of neighbouring mixed-width pieces keeps a kerf gap");
    }

    {
        // Repeated full-section pieces spread over a second pure lane when
        // there is room to keep every other section in its own lane. This is
        // the custom_board_layout cut list: six tabletop slats split 3+3 over
        // two 105 mm lanes, with separate leg and apron lanes; the six bench
        // slats need a thicker section and stay unplaced.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"Custom 400 × 40", 23.231, 0.400, 0.040, 1},
        };
        const std::vector<wb::CutItem> items = {
            wb::CutItem{"Table leg", 0.750, 4, 0.080, 0.030},
            wb::CutItem{"Table apron", 0.900, 4, 0.068, 0.035},
            wb::CutItem{"Tabletop slat", 1.100, 6, 0.105, 0.040},
            wb::CutItem{"Bench slat", 1.150, 6, 0.055, 0.055},
        };
        const wb::CutPlan plan = wb::packStockOptions(items, options, kerf);
        check(plan.boardCount == 1 && plan.placements.size() == 14 &&
                  plan.unplaced.size() == 6,
              "the 400 x 40 board takes the 14 fitting pieces and leaves six bench slats out");
        double maxEnd = 0.0;
        for (const wb::CutPlacement& placement : plan.placements)
            maxEnd = std::max(maxEnd, placement.start + placement.length);
        check(maxEnd < 4.0,
              "the guillotine plan uses under 4 m of the 23 m board instead of one long slat strip");
        check(plan.unplaced.size() == 6 && plan.unplaced.front().name == "Bench slat",
              "the thick bench slats are reported as not fitting");
        check(placementsFitWithoutOverlap(plan),
              "the guillotine pieces fit the board without overlapping");
        check(kerfGapsRespected(plan, kerf),
              "the guillotine pieces keep the kerf gap across all three axes");
    }

    {
        // Two identical pieces stay in one lane instead of adding an extra rip.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"150×51", 3.2, 0.150, 0.051, 1},
        };
        const std::vector<wb::CutItem> items = {
            wb::CutItem{"Shelf", 0.600, 2, 0.080, 0.040},
        };
        const wb::CutPlan plan = wb::packStockOptions(items, options, kerf);
        check(plan.boardCount == 1 && plan.placements.size() == 2 &&
                  near(plan.placements[0].widthOffset, plan.placements[1].widthOffset) &&
                  near(plan.boardOffcut(0), 3.2 - (2 * 0.600 + kerf)),
              "two identical pieces share one lane rather than adding a rip");
    }

    {
        // Shop-practical guillotine cuts: the three 520 mm legs fit side by
        // side across a 520 mm blank instead of three narrow strips end to end
        // in a full-width lane; the four legs fit on two 173 x 47 boards.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"Custom 173 × 47", 3.42, 0.173, 0.047, 2},
            wb::StockOption{"Custom 112 × 31", 2.87, 0.112, 0.031, 1},
            wb::StockOption{"Custom 248 × 53", 4.06, 0.248, 0.053, 1},
        };
        const std::vector<wb::CutItem> items = {
            wb::CutItem{"Leg", 0.520, 4, 0.046, 0.046},
            wb::CutItem{"Top slat", 0.780, 6, 0.170, 0.046},
            wb::CutItem{"Apron", 0.690, 5, 0.110, 0.030},
            wb::CutItem{"Wide shelf", 1.250, 3, 0.240, 0.052},
        };
        const wb::CutPlan plan = wb::packStockOptions(items, options, kerf);
        check(plan.boardCount == 4 && plan.placements.size() == 18 &&
                  plan.unplaced.empty() && plan.extraCount() == 0,
              "the mixed stock options fit four boards with nothing to buy");
        int optionZeroBoards = 0;
        for (const wb::CutBoard& board : plan.boards)
            if (board.option == 0) ++optionZeroBoards;
        check(optionZeroBoards == 2,
              "the legs fit on the two on-hand 173 x 47 boards");
        double bestLegStart = -1.0;
        int mostLegsSameStart = 0;
        bool distinctLegWidths = true;
        for (const wb::CutPlacement& placement : plan.placements) {
            const wb::CutItem& item = items[static_cast<std::size_t>(placement.item)];
            if (item.name != "Leg") continue;
            int count = 0;
            bool distinct = true;
            for (const wb::CutPlacement& other : plan.placements) {
                if (other.board != placement.board || other.item != placement.item ||
                    !near(other.start, placement.start))
                    continue;
                ++count;
                if (&other != &placement && near(other.widthOffset, placement.widthOffset))
                    distinct = false;
            }
            if (count > mostLegsSameStart) {
                mostLegsSameStart = count;
                bestLegStart = placement.start;
                distinctLegWidths = distinct;
            }
        }
        check(mostLegsSameStart >= 3 && distinctLegWidths && bestLegStart >= 0.0,
              "three 520 mm legs sit side by side across width in one blank");
        check(placementsFitWithoutOverlap(plan),
              "the practical guillotine layout fits the boards without overlapping");
        check(kerfGapsRespected(plan, kerf),
              "the practical guillotine layout keeps the kerf between every cut");
    }

    {
        // Finite inventory is consumed before extra boards are bought, and a
        // piece that fits no option is reported.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"2×2", 2.5, 0.038, 0.038, 2},
        };
        const std::vector<wb::CutItem> items = {wb::CutItem{"Piece", 1.0, 5}};
        const wb::CutPlan plan = wb::packStockOptions(items, options, 0.1);
        check(plan.boardCount == 3 && plan.placements.size() == 5 && plan.unplaced.empty(),
              "five 1 m pieces on 2.5 m stock need three boards");
        check(plan.inStockCount() == 2 && plan.extraCount() == 1,
              "two boards on hand are used before one board is bought");
        check(plan.boardInStock(0) && plan.boardInStock(1) && !plan.boardInStock(2),
              "the first two boards are in stock and the third is to buy");
        const std::vector<wb::StockPurchase> purchases = plan.purchases();
        check(purchases.size() == 1 && purchases[0].count == 1 &&
                  purchases[0].stockName == "2×2" && near(purchases[0].length, 2.5),
              "the purchase list groups the extra board under its option");
    }

    {
        // On-hand stock is preferred over buying a shorter board.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"Short", 1.2, 0.038, 0.038, 0},
            wb::StockOption{"Long", 3.0, 0.038, 0.038, 5},
        };
        const std::vector<wb::CutItem> items = {wb::CutItem{"Piece", 1.0, 2}};
        const wb::CutPlan plan = wb::packStockOptions(items, options, kerf);
        check(plan.boardCount == 1 && plan.inStockCount() == 1 && plan.extraCount() == 0,
              "on-hand stock is used before recommending a purchase");
        check(plan.boards.size() == 1 && plan.boards[0].option == 1 &&
                  plan.boardStockName(0) == "Long",
              "the on-hand option wins over the shorter option to buy");
        check(plan.purchases().empty(), "no purchase is recommended while stock is on hand");
    }

    {
        // A shortage reports the board options to buy and the pieces that fit
        // no option at all.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"2×2", 2.0, 0.038, 0.038, 1},
            wb::StockOption{"2×6", 2.0, 0.140, 0.038, 0},
        };
        const std::vector<wb::CutItem> items = {
            wb::CutItem{"Rail", 1.5, 2},
            wb::CutItem{"Beam", 3.0, 1},
            wb::CutItem{"Wide", 0.5, 1, 0.100, 0.015},
        };
        const wb::CutPlan plan = wb::packStockOptions(items, options, kerf);
        check(plan.boardCount == 3 && plan.placements.size() == 3,
              "the fitting pieces are placed across the options");
        check(plan.inStockCount() == 1 && plan.extraCount() == 2,
              "the shortage needs two boards beyond the on-hand stock");
        check(plan.unplaced.size() == 1 && plan.unplaced[0].name == "Beam",
              "the piece longer than every option is listed as unplaced");
        const std::vector<wb::StockPurchase> purchases = plan.purchases();
        check(purchases.size() == 2, "the shortage reports both options to buy");
        if (purchases.size() == 2) {
            check(purchases[0].stockName == "2×6" && purchases[0].count == 1 &&
                      purchases[1].stockName == "2×2" && purchases[1].count == 1,
                  "each purchase recommendation names its option and count");
        }
        check(placementsFitWithoutOverlap(plan),
              "shortage placements fit their own boards without overlapping");
    }

    {
        // Kerf, 90-degree rotation and bounds across mixed board types.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"Square", 2.0, 0.089, 0.089, 1},
            wb::StockOption{"Beam", 2.0, 0.140, 0.038, 1},
        };
        const std::vector<wb::CutItem> items = {
            wb::CutItem{"Square 40", 2.0, 4, 0.040, 0.040},
            wb::CutItem{"Turned", 0.9, 2, 0.015, 0.100},
        };
        const wb::CutPlan plan = wb::packStockOptions(items, options, 0.0032);
        check(plan.boardCount == 2 && plan.placements.size() == 6 && plan.unplaced.empty(),
              "the mixed-section cut list fits two boards");
        check(plan.boards.size() == 2 && plan.boards[0].option == 0 &&
                  plan.boards[1].option == 1,
              "squares use the square stock and turned pieces the beam stock");
        check(piecesOn(plan, 0) == 4 && piecesOn(plan, 1) == 2,
              "four squares and two turned pieces land on their boards");
        check(placementsFitWithoutOverlap(plan),
              "kerf, rotation and bounds hold across both board types");
        const wb::CutPlacement* firstTurned = placementOn(plan, 1, 0);
        const wb::CutPlacement* secondTurned = placementOn(plan, 1, 1);
        check(firstTurned && secondTurned && near(firstTurned->width, 0.100) &&
                  near(firstTurned->thickness, 0.015),
              "the turned piece is rotated into the beam section");
        check(kerfGapsRespected(plan, 0.0032),
              "the two turned pieces keep exactly one kerf between them");
        const double stockVolume =
            2.0 * 0.089 * 0.089 + 2.0 * 0.140 * 0.038;
        const double usedVolume =
            4.0 * 2.0 * 0.040 * 0.040 + 2.0 * 0.9 * 0.100 * 0.015;
        check(near(plan.waste(), 1.0 - usedVolume / stockVolume, 1e-9),
              "waste is measured across the mixed board volumes");
    }

    {
        // When the tightest section has no on-hand stock left, another fitting
        // option on hand is used before recommending a purchase.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"Narrow", 1.0, 0.112, 0.031, 0},
            wb::StockOption{"Wide", 2.0, 0.173, 0.047, 1},
        };
        const std::vector<wb::CutItem> items = {
            wb::CutItem{"Apron", 0.690, 1, 0.110, 0.030},
        };
        const wb::CutPlan plan = wb::packStockOptions(items, options, kerf);
        check(plan.boardCount == 1 && plan.extraCount() == 0 &&
                  plan.boards.size() == 1 && plan.boards[0].option == 1,
              "a wider fitting stock on hand is used before buying the tight section");
    }

    {
        // Two guillotine strategies: Free blocks crosscuts whole-width blanks
        // and puts pieces side by side; Long strips rips full-length strips and
        // crosscuts them in sequence. Both keep kerf and fit the board.
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"Custom 400 × 40", 23.231, 0.400, 0.040, 1},
        };
        const std::vector<wb::CutItem> items = {
            wb::CutItem{"Slat", 1.100, 6, 0.105, 0.040},
            wb::CutItem{"Leg", 0.520, 4, 0.080, 0.030},
        };
        const wb::CutPlan blocks = wb::packStockOptions(items, options, kerf);
        const wb::CutPlan strips =
            wb::packStockOptions(items, options, kerf, wb::CutStrategy::LongStrips);
        const auto maxEnd = [](const wb::CutPlan& plan) {
            double end = 0.0;
            for (const wb::CutPlacement& placement : plan.placements)
                end = std::max(end, placement.start + placement.length);
            return end;
        };
        const auto slatWidthOffsets = [&](const wb::CutPlan& plan) {
            std::vector<double> offsets;
            for (const wb::CutPlacement& placement : plan.placements) {
                if (placement.item != 0) continue;
                bool known = false;
                for (double offset : offsets)
                    if (near(offset, placement.widthOffset)) known = true;
                if (!known) offsets.push_back(placement.widthOffset);
            }
            return offsets.size();
        };
        check(blocks.boardCount == 1 && strips.boardCount == 1 &&
                  blocks.placements.size() == 10 && strips.placements.size() == 10 &&
                  blocks.unplaced.empty() && strips.unplaced.empty(),
              "both guillotine strategies place the same pieces on one board");
        check(slatWidthOffsets(blocks) > 1 && slatWidthOffsets(strips) == 1 &&
                  maxEnd(blocks) < maxEnd(strips),
              "free blocks sit slats across the width; long strips run them end to end");
        check(placementsFitWithoutOverlap(blocks) && placementsFitWithoutOverlap(strips),
              "both guillotine strategies fit without overlap");
        check(kerfGapsRespected(blocks, kerf) && kerfGapsRespected(strips, kerf),
              "both guillotine strategies keep kerf between every cut");
    }

    {
        // One stock option reproduces the single-stock planner exactly.
        const std::vector<wb::CutItem> items = {
            wb::CutItem{"Rail", 0.400, 4},
            wb::CutItem{"Stretcher", 0.280, 6},
        };
        const wb::CutPlan single = wb::packStock(items, stock, kerf, 1);
        const std::vector<wb::StockOption> options = {
            wb::StockOption{"2×2", stock, 0.0, 0.0, 1},
        };
        const wb::CutPlan merged = wb::packStockOptions(items, options, kerf);
        bool same = single.boardCount == merged.boardCount &&
                    single.placements.size() == merged.placements.size() &&
                    single.unplaced.size() == merged.unplaced.size() &&
                    single.inStockCount() == merged.inStockCount() &&
                    single.extraCount() == merged.extraCount() &&
                    near(single.usedLength, merged.usedLength) &&
                    near(single.waste(), merged.waste());
        if (same) {
            for (std::size_t i = 0; i < single.placements.size(); ++i) {
                const wb::CutPlacement& a = single.placements[i];
                const wb::CutPlacement& b = merged.placements[i];
                if (a.board != b.board || a.item != b.item || !near(a.start, b.start) ||
                    !near(a.length, b.length) || !near(a.widthOffset, b.widthOffset) ||
                    !near(a.thicknessOffset, b.thicknessOffset))
                    same = false;
            }
            for (int board = 0; board < single.boardCount; ++board) {
                if (!near(single.boardOffcut(board), merged.boardOffcut(board)))
                    same = false;
            }
        }
        check(same, "one stock option reproduces the single-stock planner");
    }

    if (failures) {
    std::printf("cutting_test: %d failures\n", failures);
        return 1;
    }
    std::printf("cutting_test: PASS\n");
    return 0;
}
