#pragma once

#include <QWidget>

#include <vector>

#include "tools/tools.h"

class QButtonGroup;
class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;

/// Floating card for the Router tool: the bit catalog, its size, depth, chamfer
/// angle and bearing switch. Choosing a bit or changing a value updates the
/// live edge preview; the cut itself still happens on the canvas.
class RouterPanel : public QWidget {
    Q_OBJECT

public:
    explicit RouterPanel(QWidget* parent = nullptr);

    void setUnit(wb::Unit unit);
    wb::RouterBit bit() const { return bit_; }
    /// Shows a bit without emitting anything.
    void setBit(const wb::RouterBit& bit);
    /// Unchecks the bit buttons when another tool is running.
    void clearBit();

    void restyle();

signals:
    void collapseRequested();
    void bitKindChosen(wb::RouterBitKind kind);
    void bitChanged(double size, double depth, double angleDegrees, bool bearing, double inset);

private:
    void applyStyle();
    void refreshIcons();
    void updateFields();
    void syncUnitLabels();
    void emitBit();

    wb::Unit unit_ = wb::Unit::Millimeter;
    wb::RouterBit bit_;
    bool updating_ = false;

    QButtonGroup* choices_ = nullptr;
    std::vector<QPushButton*> buttons_;
    QLabel* sizeLabel_ = nullptr;
    QDoubleSpinBox* size_ = nullptr;
    QLabel* sizeUnit_ = nullptr;
    QLabel* depthLabel_ = nullptr;
    QDoubleSpinBox* depth_ = nullptr;
    QLabel* depthUnit_ = nullptr;
    QLabel* angleLabel_ = nullptr;
    QDoubleSpinBox* angle_ = nullptr;
    QLabel* angleUnit_ = nullptr;
    QLabel* insetLabel_ = nullptr;
    QDoubleSpinBox* inset_ = nullptr;
    QLabel* insetUnit_ = nullptr;
    QCheckBox* bearing_ = nullptr;
};
