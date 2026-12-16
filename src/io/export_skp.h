#pragma once

#include <string>

namespace wb {

class Document;

/// Writes the document to a classic SketchUp `.skp` file through OpenSKP's
/// writer. Faces, holes, flat face colours, groups, component definitions and
/// linked component placements are exported (metres converted to inches).
/// Loose edges, guides, labels, dimensions, grain and procedural finishes have
/// no SketchUp counterpart here and are not written. Returns false, filling
/// `error`, when the model has no faces or the file cannot be written.
/// `path` is UTF-8, matching the save/load wrappers.
bool exportSkpFile(const Document& document, const std::string& path,
                   std::string* error = nullptr);

}  // namespace wb
