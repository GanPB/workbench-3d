#pragma once

#include <QWidget>

#include <vector>

#include "model/nesting.h"
#include "units/units.h"

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QStackedWidget;
class QTableWidget;
class SheetCanvas;
class SheetView3D;

namespace wb {
class Document;
}

/// A resizable, non-modal window that lays cut pieces out on sheet goods. The
/// user types the pieces they need, or copies the project's board parts into
/// the list. The sheet is drawn to scale with every piece at its packed place,
/// the waste area left plain, and pieces that fit no sheet listed beside it.
/// The window only reads the project; "Add to editor" places the listed pieces
/// into the open document as board groups in one undo step. "Export report"
/// writes the listed pieces and sheet size and kerf as a CSV sheet report, and
/// "Export PDF" prints every drawn sheet as a PDF layout page.
class SheetLayoutWindow : public QWidget {
    Q_OBJECT

public:
    /// How the right side draws the chosen sheet: flat to scale, or as a thin
    /// board with the pieces as flat boxes, seen through the turntable camera.
    enum class ViewMode { TwoD, ThreeD };

    explicit SheetLayoutWindow(wb::Document* document = nullptr, QWidget* parent = nullptr);

    void setViewMode(ViewMode mode);
    ViewMode viewMode() const { return viewMode_; }
    void setDocument(wb::Document* document);
    wb::Document* document() const { return document_; }
    /// Unit used for every printed length and typed number.
    void setUnit(wb::Unit unit);
    /// Rebuilds the stylesheet from the active theme's colours.
    void restyle();

    /// Sets the sheet size (metres) and the kerf gap (metres).
    void setSheet(double width, double length, double thickness, double kerf);
    /// Adds one row to the piece list; sizes are in metres.
    void addPiece(const QString& name, double length, double width, int quantity);
    /// Adds the project's board parts and quantities to the list. Existing rows
    /// stay, and a matching project part takes its current quantity.
    void useProjectParts();
    /// Empties the piece list (used when the open project changes).
    void clearPieces();
    int pieceCount() const;
    /// The current packing of the listed pieces on the current sheet settings.
    wb::SheetLayout packedLayout() const;
    /// Adds the selected piece rows (every copy of each row) to the document as
    /// board groups in one undo step, placed clear of the existing geometry.
    /// Returns how many boards were added and emits documentEdited.
    int addPiecesToEditor();
    /// Base name for the default CSV file name (the project's file name).
    void setProjectName(const QString& name) { projectName_ = name; }
    /// Default CSV file name, built from the project base name.
    QString defaultReportFileName() const;
    /// Default layout PDF file name, built from the project base name.
    QString defaultLayoutFileName() const;
    /// Writes the current piece list, sheet size and kerf as a CSV sheet report.
    bool exportReportCsv(const QString& path, std::string* error = nullptr) const;
    /// Writes the report to `path` (adding `.csv` when missing), remembers the
    /// folder and shows an exported note. Returns false and fills `error` when
    /// the list is empty or the file cannot be written.
    bool exportReportTo(QString path, std::string* error = nullptr);

    /// Writes one PDF page per drawn sheet (or one page saying nothing fits)
    /// with the current piece list and sheet settings.
    bool exportLayoutPdf(const QString& path, std::string* error = nullptr) const;
    /// Writes the layout PDF to `path` (adding `.pdf` when missing), remembers
    /// the folder and shows an exported note.
    bool exportLayoutPdfTo(QString path, std::string* error = nullptr);

signals:
    /// Boards were added to the open document.
    void documentEdited();

protected:
    void changeEvent(QEvent* event) override;

private:
    void applyStyle();
    std::vector<wb::SheetItem> pieces(std::vector<int>* rows = nullptr) const;
    void updateRowColors(const std::vector<int>& rows);
    void addPieceRow(const QString& name, double length, double width, int quantity);
    void removeSelectedPieces();
    void recompute();
    /// Reads the saved sheet settings and writes them back on each change, so
    /// the setup survives between sessions.
    void loadSettings();
    void saveSettings();
    void note(const QString& text);
    void exportReport();
    void exportLayoutPdfDialog();

    wb::Document* document_ = nullptr;
    QString projectName_;
    wb::Unit unit_ = wb::Unit::Millimeter;
    bool updating_ = false;
    bool settingsReady_ = false;
    int sheetIndex_ = 0;
    ViewMode viewMode_ = ViewMode::TwoD;

    QDoubleSpinBox* sheetWidth_ = nullptr;
    QDoubleSpinBox* sheetLength_ = nullptr;
    QComboBox* sheetThickness_ = nullptr;
    QComboBox* sheetKerf_ = nullptr;
    QWidget* sheetPickerBox_ = nullptr;
    QComboBox* sheetPicker_ = nullptr;
    QTableWidget* table_ = nullptr;
    QStackedWidget* viewStack_ = nullptr;
    SheetCanvas* canvas_ = nullptr;
    SheetView3D* view3D_ = nullptr;
    QPushButton* view2DButton_ = nullptr;
    QPushButton* view3DButton_ = nullptr;
    QLabel* summary_ = nullptr;
    QLabel* notFitting_ = nullptr;
    QLabel* status_ = nullptr;
};
