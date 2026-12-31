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
/// keeps a list of stock options on hand (each with a material name, length,
/// cross-section and how many are available) and the pieces needed, or copies
/// the project's board parts into the list. The plan picks boards across the
/// options, uses on-hand stock before recommending purchases, shows each board
/// as a strip to scale with its stock option and status (in stock or need to
/// buy), and lists pieces that fit no option. The window only reads the
/// project; "Export report" writes a CSV cutting report and "Export PDF"
/// prints every board as a layout page plus a summary page.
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

    /// Sets the current stock option's length in metres, its on-hand count and
    /// the kerf gap.
    void setStock(double length, int available, double kerf);
    /// Sets the current stock option's cross-section width and thickness in
    /// metres. Pieces with a known section that does not fit any option are
    /// listed as not fitting.
    void setStockSection(double width, double thickness);
    /// Sets the current stock option's material/section name.
    void setStockName(const QString& name);
    /// Adds a stock option row (all sizes in metres) and selects it.
    void addStockOption(const QString& name, double length, double width, double thickness,
                        int available);
    /// Removes every stock option row.
    void clearStockOptions();
    /// Number of stock option rows.
    int stockOptionCount() const;
    /// Adds one row to the piece list; length is in metres.
    void addPiece(const QString& name, double length, int quantity);
    /// Adds one row with its cross-section (all sizes in metres); the width
    /// and thickness are checked against the stock options.
    void addPiece(const QString& name, double length, double width, double thickness,
                  int quantity);
    /// Adds the project's board parts and quantities to the list. Existing rows
    /// stay, and a matching project part takes its current quantity.
    void useProjectParts();
    int pieceCount() const;
    /// The current cutting plan for the listed pieces and stock options.
    wb::CutPlan packedPlan() const;
    /// Base name for the default export file names (the project's file name).
    void setProjectName(const QString& name) { projectName_ = name; }
    QString defaultReportFileName() const;
    QString defaultLayoutFileName() const;

    /// Writes the current stock options, piece list and kerf as a CSV cutting
    /// report.
    bool exportReportCsv(const QString& path, std::string* error = nullptr) const;
    /// Writes the report to `path` (adding `.csv` when missing), remembers the
    /// folder and shows an exported note. Returns false and fills `error` when
    /// the list is empty or the file cannot be written.
    bool exportReportTo(QString path, std::string* error = nullptr);

    /// Writes one PDF page per board plus a summary page with the stock
    /// options, purchases and pieces that do not fit.
    bool exportLayoutPdf(const QString& path, std::string* error = nullptr) const;
    /// Writes the layout PDF to `path` (adding `.pdf` when missing), remembers
    /// the folder and shows an exported note.
    bool exportLayoutPdfTo(QString path, std::string* error = nullptr);

protected:
    void changeEvent(QEvent* event) override;

private:
    void applyStyle();
    std::vector<wb::CutItem> pieces(std::vector<int>* rows = nullptr) const;
    std::vector<wb::StockOption> stockOptions() const;
    void updateRowColors(const std::vector<int>& rows);
    void addPieceRow(const QString& name, double length, double width, double thickness,
                     int quantity);
    void addOptionRow(const QString& name, double length, double width, double thickness,
                      int available);
    void syncControlsFromOption();
    void updateOptionFromControls();
    void applyStockPreset(int index);
    void removeSelectedPieces();
    void recompute();
    void note(const QString& text);
    void exportReport();
    void exportLayoutPdfDialog();
    QString stockMaterial() const;
    QString boardTitle(int board, const wb::CutPlan& plan) const;
    /// Reads the saved stock options and writes them back on each change, so
    /// the setup survives between sessions.
    void loadSettings();
    void saveSettings();
    /// Switches the stock name to Custom when the nominal width or thickness no
    /// longer matches the selected preset.
    void markStockCustom();
    /// Applies a changed nominal width or thickness: switches the stock to
    /// Custom and recomputes the plan without changing piece dimensions.
    void applyStockSectionChange();

    wb::Document* document_ = nullptr;
    QString projectName_;
    wb::Unit unit_ = wb::Unit::Millimeter;
    bool updating_ = false;
    bool settingsReady_ = false;
    int boardIndex_ = 0;
    int currentOption_ = 0;

    QComboBox* stockName_ = nullptr;
    QDoubleSpinBox* stockLength_ = nullptr;
    QDoubleSpinBox* stockWidth_ = nullptr;
    QDoubleSpinBox* stockThickness_ = nullptr;
    QSpinBox* stockAvailable_ = nullptr;
    QComboBox* stockKerf_ = nullptr;
    QTableWidget* optionTable_ = nullptr;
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
