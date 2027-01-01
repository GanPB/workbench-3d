#pragma once

#include <QString>
#include <QWidget>

#include "units/units.h"

class QTabWidget;
class SheetLayoutWindow;
class StockLayoutWindow;

namespace wb {
class Document;
}

/// One window for the cutting layouts: a tab for sheet goods and a tab for
/// long stock. Both tabs share the project, the active unit, the theme and the
/// project base name, and the window is non-modal beside the model.
class LayoutWindow : public QWidget {
    Q_OBJECT

public:
    enum class Tab { Sheet = 0, LinearStock = 1 };

    explicit LayoutWindow(wb::Document* document = nullptr, QWidget* parent = nullptr);

    void setDocument(wb::Document* document);
    wb::Document* document() const;
    /// Unit used for every printed length and typed number on both tabs.
    void setUnit(wb::Unit unit);
    /// Rebuilds both tabs' stylesheets from the active theme's colours.
    void restyle();
    /// Base name for the default export file names on both tabs.
    void setProjectName(const QString& name);
    /// Selects the project whose saved linear stock options are shown.
    void setProjectPath(const QString& path);
    /// Keeps the current linear stock options after Save As and stores them
    /// under the new path.
    void adoptProjectPath(const QString& path);
    /// Adds the project's board parts to both tabs.
    void useProjectParts();
    /// Clears both piece lists and fills them from the current project, so a
    /// newly opened project never shows the previous project's pieces.
    void reloadProjectPieces();

    QTabWidget* tabs() const { return tabs_; }
    SheetLayoutWindow* sheetLayout() const { return sheet_; }
    StockLayoutWindow* stockLayout() const { return stock_; }
    int currentTab() const;
    void setCurrentTab(int index);

signals:
    /// Boards were added to the open document from the sheet tab.
    void documentEdited();

protected:
    void changeEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void applyStyle();

    QTabWidget* tabs_ = nullptr;
    SheetLayoutWindow* sheet_ = nullptr;
    StockLayoutWindow* stock_ = nullptr;
};
