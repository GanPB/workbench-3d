#pragma once

#include <string>

namespace wb {

class Document;

/// Replaces `document` with the geometry of a SketchUp `.skp` file. Geometry,
/// face holes, flat material colours, top-level groups, component definitions
/// and repeated component placements are read through the vendored OpenSKP
/// parser; repeated top-level instances of one definition become one Workbench
/// component with linked placements, while nested instances are flattened into
/// their top-level collection. Textures, tags, scenes, dimensions, guides,
/// texts, section planes, loose edges and hidden state are not imported. The
/// file is parsed into a temporary document first, so a malformed file leaves
/// `document` untouched. `path` is UTF-8, matching the save/load wrappers.
bool loadSkpFile(Document& document, const std::string& path, std::string* error = nullptr);

}  // namespace wb
