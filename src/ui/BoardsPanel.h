#pragma once

#include <QWidget>

#include <vector>

#include "tools/tools.h"

class QButtonGroup;
class QDoubleSpinBox;
class QLabel;

/// Floating card for the quick Add Board tool: every dressed stock size is a
/// visible choice, and the length can be set before the first click. Choosing a
/// preset or changing the length updates the live preview; the placement click
/// still happens in the viewport.
class BoardsPanel : public QWidget {
    Q_OBJECT

public:
    explicit BoardsPanel(QWidget* parent = nullptr);

    /// The project unit the stock dimensions and length field are shown in.
    void setUnit(wb::Unit unit);

    wb::BoardPreset preset() const { return preset_; }
    /// Checks a preset without emitting anything.
    void setPreset(wb::BoardPreset preset);
    /// Unchecks every preset when another tool is running.
    void clearPreset();
    /// Shows the length in metres, converting to the project unit.
    void setLength(double length);

    void restyle();

signals:
    void collapseRequested();
    void presetChosen(wb::BoardPreset preset);
    void lengthChanged(double length);

private:
    void applyStyle();
    void updatePresetLabels();
    void updateFields();
    void emitLength();

    wb::Unit unit_ = wb::Unit::Millimeter;
    wb::BoardPreset preset_ = wb::BoardPreset::TwoByFour;
    bool updating_ = false;

    QButtonGroup* choices_ = nullptr;
    std::vector<class QPushButton*> buttons_;
    QDoubleSpinBox* length_ = nullptr;
    QLabel* lengthUnit_ = nullptr;
    QLabel* lengthLabel_ = nullptr;
};
