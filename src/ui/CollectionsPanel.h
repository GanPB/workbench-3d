#pragma once

#include <QWidget>

#include <vector>

namespace wb {
class Document;
}

class QListWidget;

/// Floating card listing the document's groups and components. It shows the
/// document's real collections and reports edits back to the shell, which owns
/// the viewport, title and properties refresh. The panel itself has no rules:
/// the document is the source of truth.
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

signals:
    void collapseRequested();
    /// A group or component was renamed or removed.
    void documentEdited();
    /// The user asked to select a collection: mesh face indices.
    void facesSelected(const std::vector<int>& faces);
    /// The user asked to select linked placements: stable instance ids.
    void instancesSelected(const std::vector<int>& instances);

private:
    void applyStyle();

    wb::Document* document_ = nullptr;
    QListWidget* list_ = nullptr;
};
