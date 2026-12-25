#pragma once

#include <QDialog>
#include <QImage>
#include <QString>
#include <QStringList>

class QEvent;
class QKeyEvent;
class QLabel;
class QPoint;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QStackedWidget;
class QWidget;

/// The window shown once at startup, before the main window exists: the recent
/// projects as preview cards, plus New project and Open project. It never
/// touches a Viewport; a project with no cached preview is rendered offscreen
/// from its file.
class StartWindow : public QDialog {
    Q_OBJECT

public:
    explicit StartWindow(QWidget* parent = nullptr);

    /// The file the user chose: a recent or browsed project to open, or a new
    /// project to create. Only meaningful when exec() returned Accepted.
    QString selectedProject() const { return selectedProject_; }

    /// True when `selectedProject()` is a project to create rather than one to
    /// open. The shell writes the empty document and opens it.
    bool creatingProject() const { return creatingProject_; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    /// Draws the mark in the tile at the window's own device pixel ratio. The
    /// pixmap is built once the window is on a screen and rebuilt when the screen
    /// or its ratio changes, so a scaled display gets the mark at its full
    /// resolution instead of an upscaled 46 px copy.
    void updateLogo();
    void populateRecents();
    void openRecent(QListWidgetItem* item);
    void browseForProject();
    /// Each card's thumbnail carries a check box. While any card is checked,
    /// the bulk options open below Open project, clicking cards toggles their
    /// check box, and double-click does not open a project until the last one
    /// is unchecked.
    void toggleItemChecked(QListWidgetItem* item);
    void clearCheckedItems();
    void syncSelectionMode();
    int checkedCount() const;
    void updateSelectionActions();
    QStringList checkedRecentPaths() const;
    /// The delete control on a hovered card: "Delete File" removes the project
    /// from disk, "Remove from Recent Projects" only drops the entry. Both ask
    /// before changing anything.
    void showRecentActions(QListWidgetItem* item, const QPoint& globalPos);
    void requestRemoveRecent(const QStringList& paths);
    void requestDeleteRecentFiles(const QStringList& paths);
    /// Chooses how many large cards fit across the recent column and sizes the
    /// grid to match. Runs on every resize of the list's viewport, because the
    /// scroll bar appearing changes the usable width.
    void updateCardGrid();
    /// Shrinks or grows the window so the card rows are what it holds, instead
    /// of leaving the lower half empty when there are only one or two projects.
    void fitHeightToCards(int columns);

    QLabel* logo_ = nullptr;
    QListWidget* recentList_ = nullptr;
    QStackedWidget* recentStack_ = nullptr;
    QWidget* emptyPage_ = nullptr;
    QLabel* emptyState_ = nullptr;
    QWidget* selectionOptions_ = nullptr;
    QLabel* selectionCount_ = nullptr;
    QPushButton* selectAllButton_ = nullptr;
    QPushButton* removeSelectedButton_ = nullptr;
    QPushButton* deleteSelectedButton_ = nullptr;
    bool selectionMode_ = false;
    int cardColumns_ = 2;
    bool fittingHeight_ = false;
    bool creatingProject_ = false;
    QString selectedProject_;
};
