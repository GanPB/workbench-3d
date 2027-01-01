#pragma once

#include <iosfwd>
#include <string>

#include "units/units.h"

namespace wb {

class Document;

/// What flat outline export can write. Both formats are a 2D dump of the
/// selected face loops: outer boundary and holes, with no kerf or tool offset.
enum class OutlineFormat { Svg, Dxf };

/// Writes the selected face, or the selected coplanar faces of a flat part, as
/// a 2D outline in `unit`. Every outer loop and hole becomes one closed path,
/// with coordinates starting at the outline's lower-left corner (0, 0); holes
/// keep the opposite winding from their outer loop. SVG flips Y so the shape is
/// upright, while DXF uses the face plane's Y-up coordinates and records the
/// project unit in `$INSUNITS`. Returns false, filling `error`, when no face is
/// selected, the selected faces are not coplanar, no closed loop remains, or
/// the stream cannot be written. Pure: it reads the document and changes
/// nothing.
bool exportOutline(const Document& document, OutlineFormat format, Unit unit, std::ostream& out,
                   std::string* error = nullptr);

/// File-path convenience wrapper. `path` is UTF-8, and the export goes through
/// a temporary file so a failed write leaves an existing file untouched.
bool exportOutlineFile(const Document& document, OutlineFormat format, Unit unit,
                       const std::string& path, std::string* error = nullptr);

}  // namespace wb
