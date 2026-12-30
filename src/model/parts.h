#pragma once

#include <string>
#include <vector>

namespace wb {

class Document;

/// One piece of the legend: a group, or a component definition with its
/// linked placements. Read-only over the document; nothing here changes the
/// model.
struct PartPiece {
    /// Group name, or the component definition name.
    std::string name;
    /// Name without its trailing instance number ("Table leg 1" -> "Table leg").
    std::string role;
    /// Current mesh face indices of the piece's own geometry.
    std::vector<int> faces;
    int groupId = -1;
    int componentId = -1;
    /// How many times the piece appears: 1 for a group, the definition plus its
    /// linked placements for a component.
    int count = 1;
    /// Placement names, when the piece is a component whose placements carry
    /// their own names. Groups carry their group name here.
    std::vector<std::string> names;
    /// Sizes sorted longest to shortest: length, width, thickness.
    double length = 0.0;
    double width = 0.0;
    double thickness = 0.0;
    /// True when the piece is recognised as a plain box board, so the sizes
    /// are real edges. False for any other shape: the sizes are then only the
    /// bounding box around it.
    bool isBoard = false;
    /// Finish name, colour hex, "Plain" or "Mixed".
    std::string material;
};

/// Pieces with the same role, size and material: one part, built several times.
struct PartGroup {
    std::string role;
    std::string material;
    double length = 0.0;
    double width = 0.0;
    double thickness = 0.0;
    /// True when every piece of the part is a plain box board.
    bool isBoard = false;
    /// Indices into `PartsCollection::pieces`, in document order.
    std::vector<int> pieceIndices;
};

struct PartsCollection {
    std::vector<PartPiece> pieces;
    std::vector<PartGroup> parts;

    bool empty() const { return pieces.empty(); }
};

/// Total pieces built: a group counts once, a component counts every placement.
int partQuantity(const PartsCollection& collection, const PartGroup& part);

/// Reads every group and component of the document into pieces and groups the
/// matching ones into parts. Groups come first in document order, then
/// components. Groups and components with no faces are skipped.
PartsCollection collectParts(const Document& document);

/// "Table leg 1" -> "Table leg"; a name with no trailing number comes back
/// trimmed. A name that is only digits is left alone.
std::string partRoleName(const std::string& name);

}  // namespace wb
