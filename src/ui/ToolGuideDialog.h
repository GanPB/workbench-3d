#pragma once

#include <QDialog>
#include <QPair>
#include <QString>
#include <QVector>

class QHideEvent;
class QLabel;
class QLineEdit;
class QMovie;
class QShowEvent;
class QStackedWidget;
class QToolButton;
class QWidget;

/// The Help -> Tool Guide window: collapsible sections of icons and, under
/// them, the card for the chosen entry with an animated demonstration on the
/// left and how to use it on the right. The Tools section lists every tool and
/// camera mode; the other sections describe the cards the tools open, such as
/// the Joints card, the Router bit card and the Materials panel. Shortcuts are
/// read from the shell so the cards follow Preferences -> Key bindings rather
/// than a second table that can drift.
class ToolGuideDialog : public QDialog {
    Q_OBJECT

public:
    explicit ToolGuideDialog(const QVector<QPair<QString, QString>>& shortcuts,
                             QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    struct Section {
        QToolButton* header = nullptr;
        QWidget* body = nullptr;
        QVector<int> cards;
        bool expanded = true;
    };

    void applyFilter(const QString& query);
    void selectTool(int index);
    void setSectionExpanded(int section, bool expanded);

    QVector<QToolButton*> buttons_;
    QVector<QMovie*> movies_;
    QVector<Section> sections_;
    QLineEdit* search_ = nullptr;
    QStackedWidget* stack_ = nullptr;
    QLabel* emptyLabel_ = nullptr;
    int currentIndex_ = -1;
};
