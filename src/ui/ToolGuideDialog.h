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

/// The Help -> Tool Guide window: a searchable grid of tool icons and, under
/// it, the card for the chosen tool with an animated demonstration on the left
/// and how to use it on the right. The shortcuts are read from the shell so the
/// cards follow Preferences -> Key bindings rather than a second table that can
/// drift.
class ToolGuideDialog : public QDialog {
    Q_OBJECT

public:
    explicit ToolGuideDialog(const QVector<QPair<QString, QString>>& shortcuts,
                             QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void applyFilter(const QString& query);
    void selectTool(int index);

    QVector<QToolButton*> buttons_;
    QVector<QMovie*> movies_;
    QLineEdit* search_ = nullptr;
    QStackedWidget* stack_ = nullptr;
    QLabel* emptyLabel_ = nullptr;
    int currentIndex_ = -1;
};
