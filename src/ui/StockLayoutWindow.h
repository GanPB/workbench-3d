#pragma once

#include <QString>
#include <QWidget>

#include <vector>

#include "model/cutting.h"
#include "units/units.h"

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class StockCanvas;
class WasteBar;

namespace wb {
class Document;
}

/// A resizable, non-modal window that plans cuts along long stock. The user
/// types the material on hand (name, stock length, how many lengths are
/// available, and the kerf) and the pieces needed, or copies the project's
/// board parts into the list. The plan shows each board as a strip to scale,
/// labels boards beyond the on-hand count as needing to be bought with their
/// assigned pieces, and lists pieces longer than the stock. The window only
/// reads the project; "Export report" writes a CSV cutting report and "Export
/// PDF" prints every board as a layout page.
class StockLayoutWindow : public QWidget {
    Q_OBJECT

public:
    explicit StockLayoutWindow(wb::Document* document = nullptr, QWidget* parent = nullptr);

    void setDocument(wb::Document* document);
    wb::Document* document() const { return document_; }
    /// Unit used for every printed length and typed number.
    void setUnit(wb::Unit unit);
    /// Rebuilds the stylesheet from the active theme's colours.
    void restyle();

    /// Sets the stock length in metres, the on-hand count and the kerf gap.
    void setStock(double length, int available, double kerf);
    /// Sets the stock cross-section width and thickness in metres. Pieces with
    /// a known section that does not fit are listed as not fitting.
    void setStockSection(double width, double thickness);
    /// Sets the material/section name shown beside the stock length.
    void setStockName(const QString& name);
    /// Adds one row to the piece list; length is in metres.
    void addPiece(const QString& name, double length, int quantity);
    /// Adds one row with its cross-section (all sizes in metres); the width
    /// and thickness are checked against the stock section.
    void addPiece(const QString& name, double length, double width, double thickness,
                  int quantity);
    /// Adds the project's board parts and quantities to the list. Existing rows
    /// stay, and a matching project part takes its current quantity.
    void useProjectParts();
    int pieceCount() const;
    /// The current cutting plan for the listed pieces and stock settings.
    wb::CutPlan packedPlan() const;
    /// Base name for the default export file names (the project's file name).
    void setProjectName(const QString& name) { projectName_ = name; }
    QString defaultReportFileName() const;
    QString defaultLayoutFileName() const;

    /// Writes the current piece list, stock length, on-hand count and kerf as a
    /// CSV cutting report.
    bool exportReportCsv(const QString& path, std::string* error = nullptr) const;
    /// Writes the report to `path` (adding `.csv` when missing), remembers the
    /// folder and shows an exported note. Returns false and fills `error` when
    /// the list is empty or the file cannot be written.
    bool exportReportTo(QString path, std::string* error = nullptr);

    /// Writes one PDF page per board (or one page saying nothing fits) with
    /// the current piece list and stock settings.
    bool exportLayoutPdf(const QString& path, std::string* error = nullptr) const;
    /// Writes the layout PDF to `path` (adding `.pdf` when missing), remembers
    /// the folder and shows an exported note.
    bool exportLayoutPdfTo(QString path, std::string* error = nullptr);

protected:
    void changeEvent(QEvent* event) override;

private:
    void applyStyle();
    std::vector<wb::CutItem> pieces(std::vector<int>* rows = nullptr) const;
    void updateRowColors(const std::vector<int>& rows);
    void addPieceRow(const QString& name, double length, double width, double thickness,
                     int quantity);
    void applyStockPreset(int index);
    void updateRowsSection(double oldWidth, double oldThickness, double newWidth,
                           double newThickness);
    void removeSelectedPieces();
    void recompute();
    void note(const QString& text);
    void exportReport();
    void exportLayoutPdfDialog();
    QString stockMaterial() const;
    QString boardTitle(int board, const wb::CutPlan& plan) const;
    /// Reads the saved stock settings and writes them back on each change, so
    /// the setup survives between sessions.
    void loadSettings();
    void saveSettings();
    /// Switches the stock name to Custom when the nominal width or thickness no
    /// longer matches the selected preset.
    void markStockCustom();
    /// Applies a changed nominal width or thickness: switches the stock to
    /// Custom, moves the piece rows that carried the old stock section to the
    /// new one, and recomputes the plan.
    void applyStockSectionChange();

    wb::Document* document_ = nullptr;
    QString projectName_;
    wb::Unit unit_ = wb::Unit::Millimeter;
    bool updating_ = false;
    bool settingsReady_ = false;
    int boardIndex_ = 0;
    /// Last nominal stock section in metres, used to update the piece rows that
    /// followed the old stock section.
    double stockSectionWidth_ = 0.038;
    double stockSectionThickness_ = 0.038;

    QComboBox* stockName_ = nullptr;
    QDoubleSpinBox* stockLength_ = nullptr;
    QDoubleSpinBox* stockWidth_ = nullptr;
    QDoubleSpinBox* stockThickness_ = nullptr;
    QSpinBox* stockAvailable_ = nullptr;
    QComboBox* stockKerf_ = nullptr;
    QWidget* boardPickerBox_ = nullptr;
    QComboBox* boardPicker_ = nullptr;
    QTableWidget* table_ = nullptr;
    StockCanvas* canvas_ = nullptr;
    QLabel* summary_ = nullptr;
    WasteBar* wasteBar_ = nullptr;
    QLabel* needBuy_ = nullptr;
    QLabel* notFitting_ = nullptr;
    QLabel* status_ = nullptr;
};
