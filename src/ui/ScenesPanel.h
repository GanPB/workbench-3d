#pragma once

#include <QWidget>

namespace wb {
class Document;
}

class QListWidget;

/// Floating card listing the document's saved scenes (named camera views). The
/// list is the whole interface: a click restores a view, a double-click renames
/// it, the row's × removes it, and Add saves the current view. The panel has no
/// camera of its own; the shell supplies the view to add and applies the chosen
/// one.
class ScenesPanel : public QWidget {
    Q_OBJECT

public:
    explicit ScenesPanel(QWidget* parent = nullptr);

    /// Points the panel at a document and rebuilds the list. The pointer is the
    /// shell's live document, because rename and remove act on it.
    void setDocument(wb::Document* document);
    /// Rebuilds the list from the document's scenes.
    void refresh();

    /// Rebuilds the panel's own stylesheet from the active theme's colours, so
    /// a theme change reaches a card that styled itself when it was built.
    void restyle();

signals:
    void collapseRequested();
    /// The user asked to save the current camera view as a new scene.
    void addSceneRequested();
    /// The user clicked a scene; the shell restores that camera view.
    void sceneChosen(int id);
    /// A scene was renamed or removed.
    void documentEdited();

private:
    void applyStyle();

    wb::Document* document_ = nullptr;
    QListWidget* list_ = nullptr;
};
