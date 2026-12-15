#pragma once

#include <QDialog>
#include <QPair>
#include <QString>
#include <QVector>

class QHideEvent;
class QMovie;
class QShowEvent;

/// The Help -> Tool Guide window: a scrolling card per tool with an animated
/// demonstration on the left and how to use it on the right. The shortcuts are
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
    QVector<QMovie*> movies_;
};
