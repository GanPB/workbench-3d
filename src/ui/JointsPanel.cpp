#include "ui/JointsPanel.h"

#include "ui/AppStyle.h"

#include <QButtonGroup>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

/// The presets in the order the card shows them: the four edge joints first,
/// then the dovetail socket.
constexpr wb::JointPreset kPresets[] = {
    wb::JointPreset::Rabbet, wb::JointPreset::Groove, wb::JointPreset::Dado,
    wb::JointPreset::HalfLap, wb::JointPreset::Dovetail,
};

}  // namespace

void JointsPanel::applyStyle()
{
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#jointsPanel { background: @panel; border: 1px solid @panelBorder; "
        "border-radius: 15px; }"
        "QLabel#jointsTitle { color: @ink; font-size: 14px; font-weight: 600; }"
        "QLabel#jointsHint { color: @hint; font-size: 11px; }"
        "QLabel#jointsField { color: @ink; font-size: 12px; }"
        "QLabel#jointsUnit { color: @hint; font-size: 11px; }"
        "QPushButton { background: @control; border: 1px solid @border; border-radius: 7px; "
        "color: @controlText; padding: 5px 8px; text-align: left; }"
        "QPushButton:hover { background: @hover; }"
        "QPushButton:checked { background: @selected; border: 1px solid @accent; }"
        "QDoubleSpinBox { background: @control; border: 1px solid @border; border-radius: 6px; "
        "color: @controlText; padding: 2px 4px; }"
        "QToolButton { border: none; color: @muted; font-size: 16px; padding: 1px 6px; }"
        "QToolButton:hover { background: @hover; border-radius: 4px; }")));
}

void JointsPanel::restyle() { applyStyle(); }

JointsPanel::JointsPanel(QWidget* parent)
    : QWidget(parent)
{
    setMinimumWidth(235);
    setMaximumWidth(420);
    setObjectName(QStringLiteral("jointsPanel"));
    setAttribute(Qt::WA_StyledBackground, true);
    applyStyle();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(7);

    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel(tr("Joints"), this);
    title->setObjectName(QStringLiteral("jointsTitle"));
    auto* collapse = new QToolButton(this);
    collapse->setText(QStringLiteral("−"));
    collapse->setToolTip(tr("Minimize joints"));
    collapse->setAccessibleName(tr("Minimize joints"));
    connect(collapse, &QToolButton::clicked, this, &JointsPanel::collapseRequested);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(collapse);
    layout->addLayout(header);

    auto* separator = new QFrame(this);
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Plain);
    layout->addWidget(separator);

    choices_ = new QButtonGroup(this);
    choices_->setExclusive(true);

    auto* presets = new QGridLayout();
    presets->setContentsMargins(0, 0, 0, 0);
    presets->setHorizontalSpacing(4);
    presets->setVerticalSpacing(4);
    buttons_.reserve(std::size(kPresets));
    for (int i = 0; i < static_cast<int>(std::size(kPresets)); ++i) {
        const wb::JointPreset preset = kPresets[i];
        auto* button = new QPushButton(tr(wb::jointPresetName(preset)), this);
        button->setCheckable(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(tr("Cut a %1 with the Joint tool.")
                               .arg(tr(wb::jointPresetName(preset)).toLower()));
        choices_->addButton(button);
        buttons_.push_back(button);
        presets->addWidget(button, i / 2, i % 2);
        connect(button, &QPushButton::clicked, this, [this, preset] {
            preset_ = preset;
            emit presetChosen(preset);
        });
    }
    layout->addLayout(presets);

    auto* fields = new QGridLayout();
    fields->setContentsMargins(0, 4, 0, 0);
    fields->setHorizontalSpacing(6);
    fields->setVerticalSpacing(4);

    auto* widthLabel = new QLabel(tr("Width"), this);
    widthLabel->setObjectName(QStringLiteral("jointsField"));
    width_ = new QDoubleSpinBox(this);
    width_->setKeyboardTracking(false);
    width_->setMinimum(0.0);
    width_->setMaximum(1000.0);
    width_->setSpecialValueText(tr("Half"));
    width_->setToolTip(tr("Width across the face. Half asks for half the face."));
    width_->setFocusPolicy(Qt::ClickFocus);
    widthUnit_ = new QLabel(this);
    widthUnit_->setObjectName(QStringLiteral("jointsUnit"));

    auto* depthLabel = new QLabel(tr("Depth"), this);
    depthLabel->setObjectName(QStringLiteral("jointsField"));
    depth_ = new QDoubleSpinBox(this);
    depth_->setKeyboardTracking(false);
    depth_->setMinimum(0.0);
    depth_->setMaximum(1000.0);
    depth_->setToolTip(tr("How far the joint cuts into the board."));
    depth_->setFocusPolicy(Qt::ClickFocus);
    depthUnit_ = new QLabel(this);
    depthUnit_->setObjectName(QStringLiteral("jointsUnit"));

    fields->addWidget(widthLabel, 0, 0);
    fields->addWidget(width_, 0, 1);
    fields->addWidget(widthUnit_, 0, 2);
    fields->addWidget(depthLabel, 1, 0);
    fields->addWidget(depth_, 1, 1);
    fields->addWidget(depthUnit_, 1, 2);
    fields->setColumnStretch(1, 1);
    layout->addLayout(fields);

    auto* hint = new QLabel(
        tr("Pick a joint, then click a board face. [ and ] cycle presets; while hovering, "
           "\u2190 and \u2192 turn the joint, Shift+wheel sizes it and Ctrl+wheel deepens it."),
        this);
    hint->setObjectName(QStringLiteral("jointsHint"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    connect(width_, &QDoubleSpinBox::valueChanged, this, [this] { emitDimensions(); });
    connect(depth_, &QDoubleSpinBox::valueChanged, this, [this] { emitDimensions(); });

    updateFields();
    setPreset(wb::JointPreset::Rabbet);
    setDimensions(wb::jointDefaultWidth(wb::JointPreset::Rabbet),
                  wb::jointDefaultDepth(wb::JointPreset::Rabbet));
}

void JointsPanel::setUnit(wb::Unit unit)
{
    if (unit_ == unit) return;

    // Convert what the fields show before changing their scale, so switching
    // units does not turn a 12 mm joint into a 12 inch one.
    const double widthMetres = width_->value() * wb::unitInMeters(unit_);
    const double depthMetres = depth_->value() * wb::unitInMeters(unit_);
    unit_ = unit;
    updateFields();
    setDimensions(widthMetres, depthMetres);
}

void JointsPanel::updateFields()
{
    const bool millimetres = unit_ == wb::Unit::Millimeter;
    const int decimals = millimetres ? 0 : 3;
    updating_ = true;
    for (QDoubleSpinBox* field : {width_, depth_}) {
        field->setDecimals(decimals);
        field->setSingleStep(millimetres ? 1.0 : 0.125);
    }
    // Only a half lap reads zero as "half the face". The other presets need a
    // real width, so zero is not offered to them as a special value.
    width_->setSpecialValueText(preset_ == wb::JointPreset::HalfLap ? tr("Half") : QString());
    width_->setMinimum(preset_ == wb::JointPreset::HalfLap
                           ? 0.0
                           : wb::kMetersPerMillimeter / wb::unitInMeters(unit_));
    // The unit stands outside the fields, so a click anywhere in a field puts the
    // caret in the number: with it as the spin box's suffix, the same click had
    // to miss the "mm" to reach the digits.
    syncUnitLabels();
    updating_ = false;
}

void JointsPanel::setPreset(wb::JointPreset preset)
{
    preset_ = preset;
    for (int i = 0; i < static_cast<int>(buttons_.size()); ++i) {
        buttons_[i]->setChecked(kPresets[i] == preset);
    }
    updateFields();
}

void JointsPanel::clearPreset()
{
    // Through the group with exclusivity off: an exclusive group refuses to
    // uncheck its last button.
    choices_->setExclusive(false);
    for (QPushButton* button : buttons_) button->setChecked(false);
    choices_->setExclusive(true);
}

void JointsPanel::setDimensions(double width, double depth)
{
    const double scale = wb::unitInMeters(unit_);
    updating_ = true;
    width_->setValue(std::max(0.0, width / scale));
    depth_->setValue(std::max(0.0, depth / scale));
    updating_ = false;
    syncUnitLabels();
}

void JointsPanel::syncUnitLabels()
{
    const QString unit = QString::fromLatin1(wb::unitSuffix(unit_));
    if (depthUnit_) depthUnit_->setText(unit);
    if (!widthUnit_) return;
    widthUnit_->setText(unit);
    widthUnit_->setVisible(!(preset_ == wb::JointPreset::HalfLap &&
                             width_->value() <= width_->minimum() + 1e-9));
}

void JointsPanel::emitDimensions()
{
    if (updating_) return;
    syncUnitLabels();
    emit dimensionsChanged(width_->value() * wb::unitInMeters(unit_),
                           depth_->value() * wb::unitInMeters(unit_));
}
