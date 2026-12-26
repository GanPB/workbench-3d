#pragma once

#include <QWidget>

#include <vector>

#include "tools/tools.h"

class QButtonGroup;
class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QToolButton;

/// Floating card listing the joint presets and their dimensions. It is the one
/// place all the joint choices live, so the Joint tool's palette button stays a
/// shortcut rather than the only way to discover what it can cut. The card does
/// not cut anything: choosing a preset arms the tool, and the click on a board
/// face still happens in the viewport.
class JointsPanel : public QWidget {
    Q_OBJECT

public:
    explicit JointsPanel(QWidget* parent = nullptr);

    /// The project unit the width and depth fields are shown in. Geometry stays
    /// in metres; changing this only reformats the two fields.
    void setUnit(wb::Unit unit);

    wb::JointPreset preset() const { return preset_; }
    /// Checks a preset without emitting anything: the shell calls this when the
    /// tool's preset changed from the keyboard.
    void setPreset(wb::JointPreset preset);
    /// Unchecks every preset, for a tool that is not the Joint tool: the card
    /// shows what the running tool will do, and nothing when it is idle.
    void clearPreset();
    /// Unchecks the family buttons while keeping the last family's fields on
    /// the card, so leaving the Joint tool does not leave half of it empty.
    void clearFamily();
    /// Shows dimensions in metres, converting to the project unit.
    void setDimensions(double width, double depth);

    wb::JointFamily family() const { return family_; }
    void setFamily(wb::JointFamily family);
    void setPattern(int count, double tailWidth, double pinWidth, double angleDegrees,
                    double depth, bool fitEvenly);
    void setMateMode(bool on);
    void setMateAvailable(bool available);

    /// Rebuilds the panel's stylesheet from the active theme's colours.
    void restyle();

signals:
    void collapseRequested();
    /// The user picked a joint. The shell arms the Joint tool with it.
    void presetChosen(wb::JointPreset preset);
    /// The user edited a dimension, in metres. Width 0 means half the face.
    void dimensionsChanged(double width, double depth);
    void familyChosen(wb::JointFamily family);
    void patternChanged(int count, double tailWidth, double pinWidth, double angleDegrees,
                        double depth, bool fitEvenly);
    void mateModeChanged(bool on);

private:
    void applyStyle();
    void updateFields();
    void updateVisibility();
    /// Writes the project unit beside the two fields. A half lap's width can read
    /// "Half" instead of a number, and the unit stands down while it does: "Half
    /// mm" is not a length.
    void syncUnitLabels();
    void emitDimensions();
    void emitPattern();

    wb::Unit unit_ = wb::Unit::Millimeter;
    wb::JointPreset preset_ = wb::JointPreset::Rabbet;
    wb::JointFamily family_ = wb::JointFamily::Single;
    /// Set while the fields are being filled from code, so valueChanged does not
    /// bounce a half-converted value back into the tool.
    bool updating_ = false;

    QButtonGroup* choices_ = nullptr;
    std::vector<QPushButton*> buttons_;
    std::vector<QToolButton*> familyButtons_;
    QWidget* singleFields_ = nullptr;
    QWidget* patternFields_ = nullptr;
    QDoubleSpinBox* width_ = nullptr;
    QDoubleSpinBox* depth_ = nullptr;
    QDoubleSpinBox* tailWidth_ = nullptr;
    QDoubleSpinBox* pinWidth_ = nullptr;
    QDoubleSpinBox* patternDepth_ = nullptr;
    QDoubleSpinBox* angle_ = nullptr;
    QSpinBox* count_ = nullptr;
    QLabel* tailLabel_ = nullptr;
    QLabel* pinLabel_ = nullptr;
    QLabel* angleLabel_ = nullptr;
    QLabel* patternDepthLabel_ = nullptr;
    QCheckBox* fitEvenly_ = nullptr;
    QPushButton* mate_ = nullptr;
    QLabel* mateBanner_ = nullptr;
    /// The unit beside each field. It is a label of its own rather than the spin
    /// box's suffix: a suffix sits inside the field's text, so a click on it does
    /// not put the caret in the number, and the unit takes width away from the
    /// digits.
    QLabel* widthUnit_ = nullptr;
    QLabel* depthUnit_ = nullptr;
    QLabel* tailUnit_ = nullptr;
    QLabel* pinUnit_ = nullptr;
    QLabel* patternDepthUnit_ = nullptr;
};
