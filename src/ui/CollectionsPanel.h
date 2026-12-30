#pragma once

#include <QWidget>

#include <vector>

#include "units/units.h"

namespace wb {
class Document;
}

class QLabel;
class QListWidget;
class QToolButton;

/// Floating card listing the document's groups and components, with a Parts
/// view that reads the same collections as parts. It shows the document's real
/// collections and reports edits back to the shell, which owns the viewport,
/// title and properties refresh. The panel itself has no rules: the document
/// is the source of truth.
class CollectionsPanel : public QWidget {
    Q_OBJECT

public:
    explicit CollectionsPanel(QWidget* parent = nullptr);

    /// Points the panel at a document and rebuilds the list. The pointer is the
    /// shell's live document, because rename and remove act on it.
    void setDocument(wb::Document* document);
    /// Rebuilds the list from the document, keeping the first row selected.
    void refresh();

    /// Rebuilds the panel's own stylesheet from the active theme's colours, so a
    /// theme change reaches a card that styled itself when it was built.
    void restyle();

    /// Unit used to print part sizes in the Parts view.
    void setUnit(wb::Unit unit);
    /// Switches the card between the Groups view (0) and the Parts view (1).
    void setView(int view);
    int view() const { return view_; }

signals:
    void collapseRequested();
    /// A group or component was renamed or removed.
    void documentEdited();
    /// The user asked to select a collection: mesh face indices.
    void facesSelected(const std::vector<int>& faces);
    /// The user asked to select linked placements: stable instance ids.
    void instancesSelected(const std::vector<int>& instances);
    /// The user asked to select a whole part: its faces and linked placements.
    void partSelected(const std::vector<int>& faces, const std::vector<int>& instances);
    /// The user asked to export the parts list as a CSV cut list.
    void cutListExportRequested();

private:
    void applyStyle();
    void refreshParts();

    wb::Document* document_ = nullptr;
    QListWidget* list_ = nullptr;
    QToolButton* groupsTab_ = nullptr;
    QToolButton* partsTab_ = nullptr;
    QWidget* partsHeader_ = nullptr;
    QWidget* partsFooter_ = nullptr;
    QLabel* partsTotal_ = nullptr;
    QToolButton* exportCutList_ = nullptr;
    wb::Unit unit_ = wb::Unit::Millimeter;
    int view_ = 0;
};
