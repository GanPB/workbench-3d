#pragma once

#include <QString>

#include <string>

#include "units/units.h"

namespace wb {
class Document;
}

/// Writes a parts document PDF for the model: page 1 the assembled model with
/// overall dimension lines and the parts list; page 2 the exploded view when
/// the model has more than one piece; then one page per unique part with a
/// render of one piece and two measured views. `unit` is the unit every
/// printed length uses. Returns false and fills `error` when the model has no
/// grouped parts, OpenGL is unavailable, or the file cannot be written.
bool exportPartsDocumentPdf(const wb::Document& document, const QString& projectName,
                            wb::Unit unit, const QString& path, std::string* error = nullptr);
