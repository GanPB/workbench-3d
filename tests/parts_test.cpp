#include <cstdio>
#include <string>
#include <vector>

#include "kernel/mesh.h"
#include "model/document.h"
#include "model/parts.h"

namespace {

int failures = 0;

void check(bool condition, const std::string& what)
{
    if (condition) return;
    std::printf("parts_test: FAIL - %s\n", what.c_str());
    ++failures;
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
        }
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
        }
    }

    if (failures) {
        std::printf("parts_test: %d failures\n", failures);
        return 1;
    }
    std::printf("parts_test: PASS\n");
    return 0;
}
