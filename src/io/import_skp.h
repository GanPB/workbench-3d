#pragma once

#include <string>
#include <vector>

namespace wb {

class Document;

/// Splits a closed loop that revisits a vertex into simple cycles. A SketchUp
/// face can store two simple faces that share an edge as one loop, so the loop
/// traverses the shared edge twice and repeats its endpoints; the importer
/// adds the cycles as separate faces when the whole loop is refused. `walk`
/// lists one vertex index per coedge, with the closing edge from the last back
/// to the first. A loop with no repeated vertex comes back unchanged as its
/// only cycle; a two-vertex out-and-back spur is dropped.
std::vector<std::vector<int>> splitRevisitedLoop(const std::vector<int>& walk);

/// Replaces `document` with the geometry of a SketchUp `.skp` file. Geometry,
/// face holes, flat material colours, groups, component definitions and
/// placements at the root and nested inside other components are read through
/// the vendored OpenSKP parser. Repeated instances of one definition become one
/// Workbench component with linked placements: the first occurrence's geometry
/// is baked as the definition's base and the first nested occurrence is its
/// structural base placement, while other nested placements keep their relative
/// transforms. Groups are flattened into one face set. Textures, tags, scenes,
/// dimensions, guides, texts, section planes, loose edges and hidden state are
/// not imported. A face whose loop revisits a vertex is split into simple
/// cycles instead of being dropped. The file is parsed into a temporary
/// document first, so a malformed file leaves `document` untouched. `path` is
/// UTF-8, matching the save/load wrappers.
bool loadSkpFile(Document& document, const std::string& path, std::string* error = nullptr);

}  // namespace wb
