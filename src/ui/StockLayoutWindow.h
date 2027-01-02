#pragma once

#include <QString>
#include <QWidget>

#include <vector>

#include "model/cutting.h"
#include "units/units.h"

class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;
class StockCanvas;
class WasteBar;

namespace wb {
class Document;
}

/// A resizable, non-modal window that plans cuts along long stock. The user
/// keeps a list of stock options on hand (each with a material name, length,
/// cross-section and how many are available) and the pieces needed, or copies
/// the project's board parts into the list. The option table is the single
/// place to edit them: each row is one stock and the computed Used and To buy
/// columns show how the current plan spends it. Options are stored per project
/// (an untitled project starts from the default stock and is not stored), and
/// the list may be emptied completely. The plan keeps each piece on the
/// tightest-fitting stock section, picks boards across the options, uses
/// on-hand stock before recommending purchases, groups boards by stock option
/// and draws each board as layered guillotine cut diagrams with used length,
/// offcut and yield. Pieces that fit no option are listed. The window only reads
/// the project;
/// "Export report" writes a CSV cutting report and "Export PDF" prints every
/// board as a layout page plus a summary page.
class StockLayoutWindow : public QWidget {
    Q_OBJECT

public:
    explicit StockLayoutWindow(wb::Document* document = nullptr, QWidget* parent = nullptr);

    void setDocument(wb::Document* document);
    wb::Document* document() const { return document_; }
    /// Unit used for every printed length and typed number.
    void setUnit(wb::Unit unit);
    /// The guillotine cut strategy used to plan the current stock.
    wb::CutStrategy cutStrategy() const;
    /// Chooses the guillotine cut strategy and updates the plan.
    void setCutStrategy(wb::CutStrategy strategy);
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
    /// Empties the piece list (used when the open project changes).
    void clearPieces();
    int pieceCount() const;
    /// The current cutting plan for the listed pieces and stock options.
    wb::CutPlan packedPlan() const;
    /// Base name for the default export file names (the project's file name).
    void setProjectName(const QString& name) { projectName_ = name; }
    /// Selects the project whose saved stock options are shown and edited.
    /// An empty path is an untitled project: it starts from the default stock
    /// and is not stored, so another project's stock never appears here.
    void setProjectPath(const QString& path);
    /// Switches the settings to a new path for the same project (Save As),
    /// keeping the current stock options and storing them under the new path.
    void adoptProjectPath(const QString& path);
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
                      int available, bool custom);
    /// Clears the option table and restores the default 2×2 stock row.
    void resetDefaultStockOptions();
    /// QSettings group holding this project's stock options, empty when the
    /// project has no path yet.
    QString projectSettingsGroup() const;
    /// Reads one option cell's trimmed text.
    QString optionCellText(int row, int column) const;
    /// Writes one option cell's text without firing cellChanged.
    void setOptionCell(int row, int column, const QString& text);
    /// The automatic stock name for a width, thickness and kind: a lumber
    /// preset name for a preset row, or "Custom <width> × <thickness>" (or
    /// "Custom" when incomplete) for a custom row.
    QString autoOptionName(double width, double thickness, bool custom) const;
    /// The custom section label for a width and thickness.
    QString customOptionName(double width, double thickness) const;
    /// True when this row's name still follows its section automatically
    /// rather than a name the user typed.
    bool optionNameIsAuto(int row) const;
    /// Marks whether this row's name follows its section automatically.
    void setOptionNameAuto(int row, bool automatic);
    /// Updates an automatic row name after its width or thickness changed.
    void syncOptionNameFromSection(int row);
    /// True when this row is a custom stock rather than a lumber preset.
    bool optionIsCustom(int row) const;
    /// Marks a row as custom or preset and enables editing only on custom rows.
    void setOptionIsCustom(int row, bool custom);
    /// Opens the Add stock window, reads a preset or custom board and adds it.
    void addStockOptionDialog();
    /// Parses the selected option row; false when the selection is not valid.
    bool currentStockOption(wb::StockOption& option) const;
    /// Selects an option row and keeps currentOption_ in step.
    void selectOptionRow(int row);
    /// Updates the computed Used and To buy columns from the current plan.
    void updateOptionStats(const wb::CutPlan& plan);
    void removeSelectedPieces();
    void recompute();
    void note(const QString& text);
    void exportReport();
    void exportLayoutPdfDialog();
    /// Reads the saved stock options for the active project and writes them
    /// back on each change. Untitled projects neither read nor write them.
    void loadSettings();
    void saveSettings();

    wb::Document* document_ = nullptr;
    QString projectName_;
    QString projectPath_;
    wb::Unit unit_ = wb::Unit::Millimeter;
    bool updating_ = false;
    bool settingsReady_ = false;
    int currentOption_ = 0;

    QComboBox* stockKerf_ = nullptr;
    QComboBox* strategyCombo_ = nullptr;
    QTableWidget* optionTable_ = nullptr;
    QTableWidget* table_ = nullptr;
    StockCanvas* canvas_ = nullptr;
    QLabel* summary_ = nullptr;
    WasteBar* wasteBar_ = nullptr;
    QLabel* needBuy_ = nullptr;
    QLabel* notFitting_ = nullptr;
    QLabel* status_ = nullptr;
};
