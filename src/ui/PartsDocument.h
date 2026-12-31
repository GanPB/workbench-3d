#pragma once

#include <QString>

#include <functional>
#include <string>
#include <vector>

#include "model/nesting.h"
#include "units/units.h"

namespace wb {
class Document;
}

/// What a parts document export will contain, for the window shown before the
/// export starts. Counts only grouped or component geometry, the same reading
/// the export uses.
struct PartsDocumentSummary {
    /// Total placed pieces: a group counts once, a component counts every
    /// placement.
    int pieces = 0;
    /// Parts after equal pieces (role, size and material) are merged.
    int uniqueParts = 0;
    /// Pages the PDF will have, when the views render: the general view, the
    /// exploded view when there are two or more pieces, and one page per part.
    int pages = 0;
    /// True when the document gets an exploded view page.
    bool hasExploded = false;
};

/// Reads the document into a summary without rendering. `pages` is zero for a
/// model with no grouped parts.
PartsDocumentSummary summarizePartsDocument(const wb::Document& document);

/// Called during an export with the steps done so far, the total steps, and
/// what is running now. Return false to cancel: the export stops and removes
/// the part-written file.
using PartsExportProgress = std::function<bool(int done, int total, const QString& stage)>;

/// Settings for the sheet-goods nesting report, in metres.
struct SheetReportSettings {
    double sheetWidth = 1.22;
    double sheetLength = 2.44;
    double kerf = 0.0032;
    /// Sheet thickness in metres. Zero skips the thickness check.
    double sheetThickness = 0.0;
};

/// Writes a sheet nesting report as CSV for `items`: the sheet size and kerf,
/// sheets needed, waste, one row per placed piece (sheet, part, X, Y, length,
/// width, rotated) and the parts that fit no sheet. `unit` is the unit every
/// printed length uses. Returns false and fills `error` when there are no
/// pieces, the sheet size is invalid, or the file cannot be written.
bool exportSheetReportCsv(const std::vector<wb::SheetItem>& items, wb::Unit unit,
                          const SheetReportSettings& settings, const QString& path,
                          std::string* error = nullptr);

/// Writes a sheet nesting report as CSV for the document's board parts, using
/// the same format as the piece-list overload.
bool exportSheetReportCsv(const wb::Document& document, wb::Unit unit,
                          const SheetReportSettings& settings, const QString& path,
                          std::string* error = nullptr);

/// Writes the cut list as CSV: a header, one row per part (name, quantity,
/// finished size, material, grain direction and total length) and a total row.
/// `unit` is the unit every printed length uses. Returns false and fills
/// `error` when the model has no grouped parts or the file cannot be written.
bool exportCutListCsv(const wb::Document& document, wb::Unit unit, const QString& path,
                      std::string* error = nullptr);

/// Writes a parts document PDF for the model: page 1 the assembled model with
/// overall dimension lines and the parts list; page 2 the exploded view when
/// the model has more than one piece; then one page per unique part with a
/// render of one piece and two measured views. `unit` is the unit every
/// printed length uses. `progress`, when given, is called before each render
/// step and each page. Returns false and fills `error` when the model has no
/// grouped parts, OpenGL is unavailable, the file cannot be written, or the
/// progress callback cancels the export (error "Export cancelled."). A failed
/// or cancelled export removes the file it started to write.
bool exportPartsDocumentPdf(const wb::Document& document, const QString& projectName,
                            wb::Unit unit, const QString& path, std::string* error = nullptr,
                            const PartsExportProgress& progress = nullptr);
