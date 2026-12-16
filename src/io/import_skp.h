#pragma once

#include <string>

namespace wb {

class Document;

/// Replaces `document` with the geometry of a SketchUp `.skp` file. Geometry,
/// face holes, flat material colours, and top-level groups/components are read
/// through the vendored OpenSKP parser; nested instances are flattened into
/// their top-level collection, as Workbench has no nested or linked copies yet.
/// Textures, tags, scenes, dimensions, guides, texts, section planes, loose
/// edges and hidden state are not imported. The file is parsed into a
/// temporary document first, so a malformed file leaves `document` untouched.
/// `path` is UTF-8, matching the save/load wrappers.
bool loadSkpFile(Document& document, const std::string& path, std::string* error = nullptr);

}  // namespace wb
