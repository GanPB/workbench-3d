#include <cstdio>
#include <string>
#include <vector>

#include "kernel/mesh.h"
#include "model/document.h"
#include "model/nesting.h"
#include "model/parts.h"

namespace {

int failures = 0;

void checkFailed(const std::string& what, const char* file, int line)
{
    std::printf("parts_test: FAIL - %s (%s:%d)\n", what.c_str(), file, line);
    ++failures;
}
#define check(condition, what) do { if (!(condition)) checkFailed((what), __FILE__, __LINE__); } while (0)

bool partTotalLengthNear(double value, double expected)
{
    return value > expected - 1e-9 && value < expected + 1e-9;
}

std::vector<int> groupFaces(const wb::Document& document, const std::string& name)
{
    for (const wb::Group& group : document.groups()) {
        if (group.name != name) continue;
        std::vector<int> faces;
        for (int id : group.faceIds) {
            const int index = document.mesh().faceIndexById(id);
            if (index >= 0) faces.push_back(index);
        }
        return faces;
    }
    return {};
}

}  // namespace

int main()
{
    // Instance numbers come off the name; a bare number stays whole.
    check(wb::partRoleName("Table leg 1") == "Table leg", "role strips the trailing number");
    check(wb::partRoleName("Table leg") == "Table leg", "a name with no number is unchanged");
    check(wb::partRoleName("Leg 12") == "Leg", "a two-digit number is stripped");
    check(wb::partRoleName("123") == "123", "a name that is only digits stays whole");

    {
        wb::Document document;
        const int top = document.addBoard(wb::Vec3(0.0, 0.0, 0.0), 1.6, 0.03, 0.9, "Table top");
        check(top >= 0, "the top board is added");
        document.setFaceFinishes(groupFaces(document, "Table top"), wb::FaceFinish::Walnut);

        // Four identical legs, kept apart so addBoard accepts each one.
        for (int i = 1; i <= 4; ++i) {
            const std::string name = "Table leg " + std::to_string(i);
            const int id = document.addBoard(wb::Vec3(2.0 * i, 0.0, 0.0), 0.72, 0.07, 0.07,
                                             name);
            check(id >= 0, "leg " + std::to_string(i) + " is added");
            document.setFaceFinishes(groupFaces(document, name), wb::FaceFinish::Oak);
        }

        const wb::PartsCollection parts = wb::collectParts(document);
        check(parts.pieces.size() == 5, "five pieces are read");
        check(parts.parts.size() == 2, "the four legs group into one part");

        if (parts.parts.size() == 2) {
            const wb::PartGroup& tabletop = parts.parts[0];
            check(tabletop.role == "Table top", "the top's role");
            check(wb::partQuantity(parts, tabletop) == 1, "one table top");
            check(tabletop.length > 1.599 && tabletop.length < 1.601 &&
                      tabletop.width > 0.899 && tabletop.width < 0.901 &&
                      tabletop.thickness > 0.029 && tabletop.thickness < 0.031,
                  "the top's size is length 1.6, width 0.9, thickness 0.03");
            check(tabletop.material == "Walnut", "the top's finish is its material");
            check(tabletop.isBoard, "a board group is marked as a box");

            const wb::PartGroup& leg = parts.parts[1];
            check(leg.role == "Table leg", "the leg's role");
            check(wb::partQuantity(parts, leg) == 4, "four table legs");
            check(leg.length > 0.719 && leg.length < 0.721 && leg.width > 0.069 &&
                      leg.width < 0.071 && leg.thickness > 0.069 && leg.thickness < 0.071,
                  "the leg's longest side is its length");
            check(leg.material == "Oak", "the leg's finish is its material");

            bool names = leg.pieceIndices.size() == 4;
            if (names) {
                const wb::PartPiece& piece = parts.pieces[static_cast<std::size_t>(
                    leg.pieceIndices.front())];
                names = piece.name == "Table leg 1" && piece.names.size() == 1;
            }
            check(names, "the leg piece keeps its own name");

            check(tabletop.grain == wb::PartGrain::Length,
                  "with no stored direction the grain runs along the length");
            check(partTotalLengthNear(wb::partTotalLength(parts, tabletop), 1.6),
                  "the top's total length is its length times one");
            check(partTotalLengthNear(wb::partTotalLength(parts, leg), 2.88),
                  "the legs' total length is length times four");
            check(std::string(wb::partGrainLabel(tabletop.grain)) == "Length",
                  "the English grain label");
        }

        const wb::PartsTotals totals = wb::partTotals(parts);
        check(totals.parts == 2, "the totals count two parts");
        check(totals.pieces == 5, "the totals count five pieces");
        check(partTotalLengthNear(totals.boardLength, 4.48),
              "the totals add the board length of every piece");
    }

    {
        // Grain follows the stored group direction matched to the board's axes.
        wb::Document document;
        const int top = document.addBoard(wb::Vec3(0.0, 0.0, 0.0), 1.6, 0.03, 0.9, "Top");
        check(top >= 0, "the grain board is added");
        int groupId = -1;
        for (const wb::Group& group : document.groups())
            if (group.name == "Top") groupId = group.id;
        const auto grainOfTop = [&document]() {
            const wb::PartsCollection parts = wb::collectParts(document);
            return parts.parts.empty() ? wb::PartGrain::Length : parts.parts.front().grain;
        };
        check(grainOfTop() == wb::PartGrain::Length, "grain starts along the long side");
        check(document.setGroupGrain(groupId, wb::Vec3(0.0, 1.0, 0.0)),
              "grain is set across the width");
        check(grainOfTop() == wb::PartGrain::Width, "grain along the width reads as width");
        check(document.setGroupGrain(groupId, wb::Vec3(0.0, 0.0, 1.0)),
              "grain is set through the thickness");
        check(grainOfTop() == wb::PartGrain::Thickness,
              "grain through the thickness reads as thickness");
        check(std::string(wb::partGrainLabel(grainOfTop())) == "Thickness",
              "the thickness label");
    }

    {
        // A component definition with two placements is one piece covering two
        // copies, so its part counts two.
        wb::Document document;
        document.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.72, 0.07, 0.07, "Leg");
        const std::vector<int> faces = groupFaces(document, "Leg");
        const int component = document.createComponent(faces, "Leg");
        check(component >= 0, "the board becomes a component");
        check(document.addComponentInstance(component, wb::Vec3(2.0, 0.0, 0.0)) > 0,
              "a linked copy is added");

        const wb::PartsCollection parts = wb::collectParts(document);
        check(parts.pieces.size() == 1, "a component is one piece");
        check(parts.parts.size() == 1, "one part for the component");
        if (!parts.pieces.empty()) {
            const wb::PartPiece& piece = parts.pieces.front();
            check(piece.componentId == component, "the piece is the component");
            check(piece.count == 2, "the component counts its two placements");
            check(piece.material == "Plain", "an unfinished component reads as plain");
        }
        if (!parts.parts.empty())
            check(wb::partQuantity(parts, parts.parts.front()) == 2,
                  "the part counts both component placements");
    }

    {
        // A group that is not a box is marked, so the panel never prints its
        // bounding box as a real length, width and thickness.
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.4, 0.0, 0.0),
                          wb::Vec3(0.4, 0.3, 0.0), wb::Vec3(0.0, 0.3, 0.0)});
        document.createGroup({0}, "Panel");
        const wb::PartsCollection parts = wb::collectParts(document);
        check(parts.parts.size() == 1, "one non-box group makes one part");
        if (!parts.parts.empty()) {
            check(!parts.parts.front().isBoard, "a non-box part is not marked as a box");
            check(!parts.pieces.front().isBoard, "its piece is not marked as a box");
            check(parts.parts.front().length > 0.399 && parts.parts.front().length < 0.401,
                  "a non-box part still reports its bounding-box size");
            check(wb::partTotalLength(parts, parts.parts.front()) == 0.0,
                  "a non-box part has no board length total");
            check(wb::partTotals(parts).boardLength == 0.0,
                  "a non-box part adds nothing to the board length total");
        }
    }

    {
        // Two 300 x 200 mm parts fit on one 1220 x 2440 mm sheet; a part that
        // is larger than the sheet is reported and no sheet is started for it.
        const wb::SheetLayout small =
            wb::packSheets({{std::string("Side"), 0.3, 0.2, 2}}, 1.22, 2.44, 0.003);
        check(small.sheetCount == 1, "two small parts need one sheet");
        check(small.placements.size() == 2, "both small parts are placed");
        check(small.unplaced.empty(), "nothing is left out");
        if (small.placements.size() == 2) {
            check(!small.placements[0].rotated && !small.placements[1].rotated,
                  "a part that fits as it is stays unrotated");
            check(small.placements[0].sheet == 0 && small.placements[1].sheet == 0,
                  "both parts are on the same sheet");
            check(small.placements[1].x >= small.placements[0].x + 0.2,
                  "the kerf gap separates the two parts");
        }
        check(small.waste() > 0.9 && small.waste() < 1.0,
              "the waste fraction counts the unused sheet area");

        // A piece the size of the sheet width fits flush with the long edges.
        // Two of them still do not fit along the length once the kerf is kept.
        const wb::SheetLayout flush =
            wb::packSheets({{std::string("Square"), 1.22, 1.22, 1}}, 1.22, 2.44, 0.0032);
        check(flush.sheetCount == 1 && flush.placements.size() == 1 &&
                  flush.placements.front().x == 0.0 && flush.placements.front().y == 0.0 &&
                  flush.unplaced.empty(),
              "a sheet-width piece fits flush at the corner with kerf on");
        const wb::SheetLayout twoSquares =
            wb::packSheets({{std::string("Square"), 1.22, 1.22, 2}}, 1.22, 2.44, 0.0032);
        check(twoSquares.sheetCount == 2 && twoSquares.placements.size() == 2 &&
                  twoSquares.unplaced.empty(),
              "two sheet-width squares need two sheets once the kerf is kept");

        const wb::SheetLayout huge =
            wb::packSheets({{std::string("Panel"), 1.5, 3.0, 1}}, 1.22, 2.44, 0.003);
        check(huge.sheetCount == 0 && huge.placements.empty(),
              "an oversized part starts no sheet");
        check(huge.unplaced.size() == 1 && huge.unplaced.front().name == "Panel",
              "a part larger than the sheet is reported as not fitting");
        check(huge.waste() == 0.0, "no sheet means no waste");

        // Four 610 x 1000 mm parts take one sheet without kerf; a 3 mm kerf
        // stops two of them fitting side by side, so a second sheet is needed.
        const wb::SheetLayout noKerf =
            wb::packSheets({{std::string("Rail"), 1.0, 0.61, 4}}, 1.22, 2.44, 0.0);
        const wb::SheetLayout withKerf =
            wb::packSheets({{std::string("Rail"), 1.0, 0.61, 4}}, 1.22, 2.44, 0.003);
        check(noKerf.sheetCount == 1 && withKerf.sheetCount == 2,
              "changing the kerf changes the sheets needed");
        check(withKerf.placements.size() == 4, "every part is placed with kerf");

        // Maximal rectangles fill the hole beside a shorter row: a shelf packer
        // made a second row for C and needed a second sheet with this kerf.
        const wb::SheetLayout stronger = wb::packSheets(
            {{std::string("A"), 0.6, 0.4, 1},
             {std::string("B"), 0.5, 0.4, 1},
             {std::string("C"), 0.4, 0.4, 1}},
            1.0, 1.0, 0.01);
        check(stronger.sheetCount == 1 && stronger.placements.size() == 3 &&
                  stronger.unplaced.empty(),
              "the maximal-rectangle packer fills the gap beside a taller piece");
        bool inside = true;
        bool separated = true;
        for (std::size_t i = 0; i < stronger.placements.size(); ++i) {
            const wb::SheetPlacement& a = stronger.placements[i];
            if (a.x < -1e-9 || a.y < -1e-9 || a.x + a.width > 1.0 + 1e-9 ||
                a.y + a.length > 1.0 + 1e-9)
                inside = false;
            for (std::size_t j = i + 1; j < stronger.placements.size(); ++j) {
                const wb::SheetPlacement& b = stronger.placements[j];
                const bool apartX = a.x + a.width + 0.01 <= b.x + 1e-9 ||
                                    b.x + b.width + 0.01 <= a.x + 1e-9;
                const bool apartY = a.y + a.length + 0.01 <= b.y + 1e-9 ||
                                    b.y + b.length + 0.01 <= a.y + 1e-9;
                if (!apartX && !apartY) separated = false;
            }
        }
        check(inside, "every stronger-packed piece stays inside the sheet");
        check(separated, "stronger-packed pieces keep the kerf gap");
        check(stronger.reusableRemnantArea > 0.0,
              "the selected layout records usable rectangular remnant area");

        // A one-metre sheet can hold four 498 mm squares with 3 mm kerf in a
        // 2-by-2 arrangement. This is an exact one-sheet optimum by area.
        const wb::SheetLayout exactOptimum =
            wb::packSheets({{std::string("Square"), 0.498, 0.498, 4}}, 1.0, 1.0, 0.003);
        check(exactOptimum.sheetCount == 1 && exactOptimum.placements.size() == 4 &&
                  exactOptimum.unplaced.empty(),
              "the multi-layout search finds the one-sheet 2-by-2 optimum");
        bool exactInside = true;
        bool exactSeparated = true;
        for (std::size_t i = 0; i < exactOptimum.placements.size(); ++i) {
            const wb::SheetPlacement& a = exactOptimum.placements[i];
            if (a.x < -1e-9 || a.y < -1e-9 || a.x + a.width > 1.0 + 1e-9 ||
                a.y + a.length > 1.0 + 1e-9)
                exactInside = false;
            for (std::size_t j = i + 1; j < exactOptimum.placements.size(); ++j) {
                const wb::SheetPlacement& b = exactOptimum.placements[j];
                const bool apartX = a.x + a.width + 0.003 <= b.x + 1e-9 ||
                                    b.x + b.width + 0.003 <= a.x + 1e-9;
                const bool apartY = a.y + a.length + 0.003 <= b.y + 1e-9 ||
                                    b.y + b.length + 0.003 <= a.y + 1e-9;
                if (!apartX && !apartY) exactSeparated = false;
            }
        }
        check(exactInside && exactSeparated,
              "the exact-optimum layout is in bounds and preserves kerf between pieces");
    }

    {
        // Only board parts go into a sheet report; a non-box part is skipped.
        wb::Document document;
        document.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.3, 0.018, 0.2, "Side");
        const wb::PartsCollection boards = wb::collectParts(document);
        const std::vector<wb::SheetItem> items = wb::sheetItemsFromParts(boards);
        check(items.size() == 1 && items.front().name == "Side",
              "a board part becomes a sheet item");

        wb::Document flat;
        flat.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.4, 0.0, 0.0),
                      wb::Vec3(0.4, 0.3, 0.0), wb::Vec3(0.0, 0.3, 0.0)});
        flat.createGroup({0}, "Shape");
        check(wb::sheetItemsFromParts(wb::collectParts(flat)).empty(),
              "a non-box part is left out of the sheet items");
    }

    {
        // Invalid-size entries are skipped before the batch edit starts, and
        // a batch with only invalid entries changes nothing.
        wb::Document document;
        wb::Document::BoardSpec bad;
        bad.origin = wb::Vec3(0.0, 0.0, 0.0);
        bad.length = 0.0;
        bad.thickness = 0.018;
        bad.width = 0.2;
        bad.name = "Bad";
        wb::Document::BoardSpec good;
        good.origin = wb::Vec3(1.0, 0.0, 0.0);
        good.length = 0.3;
        good.thickness = 0.018;
        good.width = 0.2;
        good.name = "Good";
        const std::vector<int> ids = document.addBoards({bad, good});
        check(ids.size() == 1 && document.groups().size() == 1 &&
                  document.groups().front().name == "Good",
              "an invalid-size board is skipped and the valid one is added");

        wb::Document emptyDocument;
        const std::vector<int> none = emptyDocument.addBoards({bad});
        check(none.empty() && emptyDocument.groups().empty(),
              "a batch with only invalid boards changes nothing");
    }

    if (failures) {
    std::printf("parts_test: %d failures\n", failures);
        return 1;
    }
    std::printf("parts_test: PASS\n");
    return 0;
}
