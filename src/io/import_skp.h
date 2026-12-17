#pragma once

#include <string>

namespace wb {

class Document;

/// Replaces `document` with the geometry of a SketchUp `.skp` file. Geometry,
/// face holes, flat material colours, groups, component definitions and
/// placements at the root and nested inside other components are read through
/// the vendored OpenSKP parser. Repeated instances of one definition become one
/// Workbench component with linked placements: the first occurrence's geometry
/// is baked as the definition's base and the first nested occurrence is its
/// structural base placement, while other nested placements keep their relative
/// transforms. Groups are flattened into one face set. Textures, tags, scenes,
/// dimensions, guides, texts, section planes, loose edges and hidden state are
/// not imported. The file is parsed into a temporary document first, so a
/// malformed file leaves `document` untouched. `path` is UTF-8, matching the
/// save/load wrappers.
bool loadSkpFile(Document& document, const std::string& path, std::string* error = nullptr);

}  // namespace wb
