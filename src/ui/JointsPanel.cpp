#include "ui/JointsPanel.h"

#include "ui/AppStyle.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

/// The presets in the order the card shows them: the four edge joints first,
/// then the dovetail socket.
constexpr wb::JointPreset kPresets[] = {
    wb::JointPreset::Rabbet, wb::JointPreset::Groove, wb::JointPreset::Dado,
    wb::JointPreset::HalfLap, wb::JointPreset::Dovetail, wb::JointPreset::Mortise,
    wb::JointPreset::Tenon,
};

constexpr wb::JointFamily kFamilies[] = {
    wb::JointFamily::Single,
    wb::JointFamily::ThroughDovetail,
    wb::JointFamily::BoxJoint,
};

QString familyName(wb::JointFamily family)
{
    switch (family) {
        case wb::JointFamily::Single: return JointsPanel::tr("One joint");
        case wb::JointFamily::ThroughDovetail: return JointsPanel::tr("Dovetails");
        case wb::JointFamily::BoxJoint: return JointsPanel::tr("Box joint");
    }
    return QString();
}

/// What the complementary half is called in the card: dovetails cut pins into
/// the mating board, a box joint cuts fingers. It keeps the Mate cut button and
/// its banner naming the piece the user is about to cut.
QString matePart(wb::JointFamily family)
{
    if (family == wb::JointFamily::BoxJoint) return JointsPanel::tr("fingers");
    return JointsPanel::tr("pins");
}

QFrame* divider(QWidget* parent)
{
    auto* line = new QFrame(parent);
    line->setObjectName(QStringLiteral("jointsDivider"));
    line->setFrameShape(QFrame::NoFrame);
    line->setAttribute(Qt::WA_StyledBackground, true);
    line->setFixedHeight(1);
    return line;
}

QLabel* sectionLabel(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("jointsSection"));
    return label;
}

}  // namespace

void JointsPanel::applyStyle()
{
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#jointsPanel { background: @panel; border: 1px solid @panelBorder; "
        "border-radius: 15px; }"
        "QLabel#jointsTitle { color: @ink; font-size: 14px; font-weight: 600; }"
        "QLabel#jointsSection { color: @muted; font-size: 11px; font-weight: 600; }"
        "QLabel#jointsHint { color: @hint; font-size: 11px; }"
        "QLabel#jointsField { color: @ink; font-size: 12px; }"
        "QLabel#jointsUnit { color: @hint; font-size: 11px; }"
        "QFrame#jointsDivider { background: @softBorder; border: none; }"
        "QPushButton { background: @control; border: 1px solid @border; border-radius: 7px; "
        "color: @controlText; padding: 5px 8px; text-align: left; }"
        "QPushButton:hover { background: @hover; }"
        "QPushButton:checked { background: @selected; border: 1px solid @accent; }"
        "QPushButton:disabled { background: @disabledSurface; border: 1px solid @border; "
        "color: @faint; }"
        "QToolButton { background: @control; border: 1px solid @border; border-radius: 7px; "
        "color: @controlText; padding: 5px 8px; font-size: 12px; }"
        "QToolButton:hover { background: @hover; }"
        "QToolButton[jointFamily=\"true\"]:checked { background: @selected;"
        " border: 1px solid @accent; color: @accent; font-weight: 600; }"
        "QPushButton#jointMate { text-align: center; font-weight: 600; padding: 7px 10px;"
        " background: @control; border: 1px solid @accent; color: @accent; }"
        "QPushButton#jointMate:hover { background: @hover; }"
        "QPushButton#jointMate:disabled { background: @disabledSurface;"
        " border: 1px dashed @border; color: @faint; }"
        "QPushButton#jointMate:checked { background: @accent; border: 1px solid @accent;"
        " color: @accentText; }"
        "QPushButton#jointMate:checked:hover { background: @accentHover; }"
        "QLabel#jointsMode { background: @selected; border: 1px solid @accent;"
        " border-radius: 7px; color: @accent; font-size: 11px; font-weight: 600;"
        " padding: 6px 8px; }"
        "QDoubleSpinBox, QSpinBox { background: @control; border: 1px solid @border; "
        "border-radius: 6px; color: @controlText; padding: 2px 4px; }"
        "QDoubleSpinBox:disabled, QSpinBox:disabled { color: @faint;"
        " background: @disabledSurface; }"
        "QCheckBox { color: @ink; font-size: 11px; }"
        "QToolButton#jointsCollapse { background: transparent; border: none; color: @muted; "
        "font-size: 16px; padding: 1px 6px; }"
        "QToolButton#jointsCollapse:hover { background: @hover; border-radius: 4px; }")));
}

void JointsPanel::restyle() { applyStyle(); }

JointsPanel::JointsPanel(QWidget* parent)
    : QWidget(parent)
{
    setMinimumWidth(280);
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
    collapse->setObjectName(QStringLiteral("jointsCollapse"));
    collapse->setText(QStringLiteral("−"));
    collapse->setToolTip(tr("Minimize joints"));
    collapse->setAccessibleName(tr("Minimize joints"));
    connect(collapse, &QToolButton::clicked, this, &JointsPanel::collapseRequested);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(collapse);
    layout->addLayout(header);

    layout->addWidget(divider(this));

    layout->addWidget(sectionLabel(tr("Joint type"), this));
    auto* families = new QGridLayout();
    families->setContentsMargins(0, 0, 0, 0);
    families->setHorizontalSpacing(4);
    families->setVerticalSpacing(4);
    QButtonGroup* familyGroup = new QButtonGroup(this);
    familyGroup->setExclusive(true);
    for (int i = 0; i < static_cast<int>(std::size(kFamilies)); ++i) {
        const wb::JointFamily family = kFamilies[i];
        auto* button = new QToolButton(this);
        button->setObjectName(QStringLiteral("jointFamily%1").arg(i));
        button->setText(familyName(family));
        button->setCheckable(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setProperty("jointFamily", true);
        familyGroup->addButton(button);
        familyButtons_.push_back(button);
        // Two short names fit on the first row; the third spans the card so
        // the group reads as a set of tabs rather than a two-column grid with
        // a hole in it.
        if (i == 2)
            families->addWidget(button, 1, 0, 1, 2);
        else
            families->addWidget(button, i / 2, i % 2);
        connect(button, &QToolButton::clicked, this, [this, family] {
            family_ = family;
            updateVisibility();
            emit familyChosen(family);
        });
    }
    layout->addLayout(families);
    layout->addWidget(divider(this));

    choices_ = new QButtonGroup(this);
    choices_->setExclusive(true);

    auto* single = new QWidget(this);
    singleFields_ = single;
    auto* singleLayout = new QVBoxLayout(single);
    singleLayout->setContentsMargins(0, 0, 0, 0);
    singleLayout->setSpacing(7);

    singleLayout->addWidget(sectionLabel(tr("Preset"), single));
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
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        button->setMinimumHeight(26);
        presets->addWidget(button, i, 0);
        connect(button, &QPushButton::clicked, this, [this, preset] {
            preset_ = preset;
            emit presetChosen(preset);
        });
    }
    singleLayout->addLayout(presets);
    singleLayout->addWidget(divider(single));

    auto* fields = new QGridLayout();
    fields->setContentsMargins(0, 0, 0, 0);
    fields->setHorizontalSpacing(6);
    fields->setVerticalSpacing(4);

    auto* widthLabel = new QLabel(tr("Width"), this);
    widthLabel->setObjectName(QStringLiteral("jointsField"));
    width_ = new QDoubleSpinBox(this);
    width_->setObjectName(QStringLiteral("jointWidth"));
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
    depth_->setObjectName(QStringLiteral("jointDepth"));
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
    singleLayout->addLayout(fields);
    layout->addWidget(single);

    auto* pattern = new QWidget(this);
    patternFields_ = pattern;
    auto* patternLayout = new QVBoxLayout(pattern);
    patternLayout->setContentsMargins(0, 0, 0, 0);
    patternLayout->setSpacing(5);

    patternLayout->addWidget(sectionLabel(tr("Pattern"), pattern));
    auto* patternGrid = new QGridLayout();
    patternGrid->setContentsMargins(0, 0, 0, 0);
    patternGrid->setHorizontalSpacing(6);
    patternGrid->setVerticalSpacing(4);

    auto* countLabel = new QLabel(tr("Count"), pattern);
    countLabel->setObjectName(QStringLiteral("jointsField"));
    count_ = new QSpinBox(pattern);
    count_->setObjectName(QStringLiteral("jointCount"));
    count_->setKeyboardTracking(false);
    count_->setMinimum(1);
    count_->setMaximum(40);
    count_->setValue(4);
    count_->setFocusPolicy(Qt::ClickFocus);

    tailLabel_ = new QLabel(tr("Tail width"), pattern);
    tailLabel_->setObjectName(QStringLiteral("jointsField"));
    tailWidth_ = new QDoubleSpinBox(pattern);
    tailWidth_->setObjectName(QStringLiteral("jointTailWidth"));
    tailWidth_->setKeyboardTracking(false);
    tailWidth_->setMinimum(0.0);
    tailWidth_->setMaximum(1000.0);
    tailWidth_->setToolTip(tr("Width of each tail or finger. Ignored while Fit evenly is checked."));
    tailWidth_->setFocusPolicy(Qt::ClickFocus);
    tailUnit_ = new QLabel(pattern);
    tailUnit_->setObjectName(QStringLiteral("jointsUnit"));

    pinLabel_ = new QLabel(tr("Pin width"), pattern);
    pinLabel_->setObjectName(QStringLiteral("jointsField"));
    pinWidth_ = new QDoubleSpinBox(pattern);
    pinWidth_->setObjectName(QStringLiteral("jointPinWidth"));
    pinWidth_->setKeyboardTracking(false);
    pinWidth_->setMinimum(0.0);
    pinWidth_->setMaximum(1000.0);
    pinWidth_->setToolTip(tr("Gap between tails or fingers. Ignored while Fit evenly is checked."));
    pinWidth_->setFocusPolicy(Qt::ClickFocus);
    pinUnit_ = new QLabel(pattern);
    pinUnit_->setObjectName(QStringLiteral("jointsUnit"));

    angleLabel_ = new QLabel(tr("Angle"), pattern);
    angleLabel_->setObjectName(QStringLiteral("jointsField"));
    angle_ = new QDoubleSpinBox(pattern);
    angle_->setObjectName(QStringLiteral("jointAngle"));
    angle_->setKeyboardTracking(false);
    angle_->setDecimals(1);
    angle_->setSingleStep(1.0);
    angle_->setMinimum(5.0);
    angle_->setMaximum(45.0);
    angle_->setFocusPolicy(Qt::ClickFocus);
    auto* angleUnit = new QLabel(tr("°"), pattern);
    angleUnit->setObjectName(QStringLiteral("jointsUnit"));

    patternDepthLabel_ = new QLabel(tr("Depth"), pattern);
    patternDepthLabel_->setObjectName(QStringLiteral("jointsField"));
    patternDepth_ = new QDoubleSpinBox(pattern);
    patternDepth_->setObjectName(QStringLiteral("jointPatternDepth"));
    patternDepth_->setKeyboardTracking(false);
    patternDepth_->setMinimum(0.0);
    patternDepth_->setMaximum(1000.0);
    patternDepth_->setFocusPolicy(Qt::ClickFocus);
    patternDepthUnit_ = new QLabel(pattern);
    patternDepthUnit_->setObjectName(QStringLiteral("jointsUnit"));

    int row = 0;
    patternGrid->addWidget(countLabel, row, 0);
    patternGrid->addWidget(count_, row++, 1);
    patternGrid->addWidget(tailLabel_, row, 0);
    patternGrid->addWidget(tailWidth_, row, 1);
    patternGrid->addWidget(tailUnit_, row++, 2);
    patternGrid->addWidget(pinLabel_, row, 0);
    patternGrid->addWidget(pinWidth_, row, 1);
    patternGrid->addWidget(pinUnit_, row++, 2);
    patternGrid->addWidget(angleLabel_, row, 0);
    patternGrid->addWidget(angle_, row, 1);
    patternGrid->addWidget(angleUnit, row++, 2);
    patternGrid->addWidget(patternDepthLabel_, row, 0);
    patternGrid->addWidget(patternDepth_, row, 1);
    patternGrid->addWidget(patternDepthUnit_, row++, 2);
    patternGrid->setColumnStretch(1, 1);
    patternLayout->addLayout(patternGrid);
    patternLayout->addWidget(divider(pattern));

    auto* options = new QHBoxLayout();
    options->setContentsMargins(0, 0, 0, 0);
    fitEvenly_ = new QCheckBox(tr("Fit evenly"), pattern);
    fitEvenly_->setObjectName(QStringLiteral("jointFitEvenly"));
    fitEvenly_->setToolTip(tr("Space the tails and pins automatically across the face. Widths are "
                              "set automatically; uncheck to set them yourself."));
    fitEvenly_->setFocusPolicy(Qt::NoFocus);
    options->addWidget(fitEvenly_);
    options->addStretch(1);
    patternLayout->addLayout(options);

    // The complementary half is the one action that unlocks after the first
    // cut, so it sits on a line of its own as a button: grayed out with a dashed
    // edge until a pattern exists, then outlined in the accent colour, and solid
    // accent while it is armed. The banner below says the pins are being drawn.
    patternLayout->addWidget(divider(pattern));
    mate_ = new QPushButton(tr("Cut matching %1 (M)").arg(matePart(family_)), pattern);
    mate_->setObjectName(QStringLiteral("jointMate"));
    mate_->setCheckable(true);
    mate_->setFocusPolicy(Qt::NoFocus);
    mate_->setCursor(Qt::PointingHandCursor);
    mate_->setEnabled(false);
    mate_->setToolTip(tr("Locked: cut the first pattern. This button then unlocks to cut the "
                          "matching %1.")
                           .arg(matePart(family_)));
    patternLayout->addWidget(mate_);
    mateBanner_ = new QLabel(pattern);
    mateBanner_->setObjectName(QStringLiteral("jointsMode"));
    mateBanner_->setWordWrap(true);
    mateBanner_->hide();
    patternLayout->addWidget(mateBanner_);
    layout->addWidget(pattern);

    auto* hint = new QLabel(
        tr("Pick a joint, then click a board face. [ and ] cycle presets; while hovering, "
           "\u2190 and \u2192 turn the joint, Shift+wheel sizes it and Ctrl+wheel deepens it; "
           "on a touchpad Alt + swipe sizes it and Alt + Ctrl + swipe deepens it. After the "
           "first pattern cut, Cut matching unlocks; click it or press M to cut the pins on "
           "the mating board."),
        this);
    hint->setObjectName(QStringLiteral("jointsHint"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    connect(width_, &QDoubleSpinBox::valueChanged, this, [this] { emitDimensions(); });
    connect(depth_, &QDoubleSpinBox::valueChanged, this, [this] { emitDimensions(); });
    connect(count_, &QSpinBox::valueChanged, this, [this] { emitPattern(); });
    for (QDoubleSpinBox* field : {tailWidth_, pinWidth_, angle_, patternDepth_})
        connect(field, &QDoubleSpinBox::valueChanged, this, [this] { emitPattern(); });
    connect(fitEvenly_, &QCheckBox::toggled, this, [this] {
        if (!updating_) updateVisibility();
        emitPattern();
    });
    connect(mate_, &QPushButton::toggled, this, [this] {
        if (!updating_) {
            updateVisibility();
            emit mateModeChanged(mate_->isChecked());
        }
    });

    updateFields();
    setPreset(wb::JointPreset::Rabbet);
    setDimensions(wb::jointDefaultWidth(wb::JointPreset::Rabbet),
                  wb::jointDefaultDepth(wb::JointPreset::Rabbet));
    setPattern(4, 0.012, 0.012, 10.0, 0.012, true);
    setFamily(wb::JointFamily::Single);
}

void JointsPanel::setUnit(wb::Unit unit)
{
    if (unit_ == unit) return;

    // Convert what the fields show before changing their scale, so switching
    // units does not turn a 12 mm joint into a 12 inch one.
    const double oldScale = wb::unitInMeters(unit_);
    const double widthMetres = width_->value() * oldScale;
    const double depthMetres = depth_->value() * oldScale;
    const double tailMetres = tailWidth_->value() * oldScale;
    const double pinMetres = pinWidth_->value() * oldScale;
    const double patternDepthMetres = patternDepth_->value() * oldScale;
    unit_ = unit;
    updateFields();
    setDimensions(widthMetres, depthMetres);
    setPattern(count_->value(), tailMetres, pinMetres, angle_->value(), patternDepthMetres,
               fitEvenly_->isChecked());
}

void JointsPanel::updateFields()
{
    const bool millimetres = unit_ == wb::Unit::Millimeter;
    const int decimals = millimetres ? 0 : 3;
    updating_ = true;
    for (QDoubleSpinBox* field : {width_, depth_, tailWidth_, pinWidth_, patternDepth_}) {
        field->setDecimals(decimals);
        field->setSingleStep(millimetres ? 1.0 : 0.125);
    }
    // Only a half lap reads zero as "half the face". The other presets need a
    // real width, so zero is not offered to them as a special value.
    width_->setSpecialValueText(preset_ == wb::JointPreset::HalfLap ? tr("Half") : QString());
    const double minLength = wb::kMetersPerMillimeter / wb::unitInMeters(unit_);
    width_->setMinimum(preset_ == wb::JointPreset::HalfLap ? 0.0 : minLength);
    // The tool refuses a zero depth or a zero custom width, so the card must
    // not let a field show a value the cut cannot use.
    depth_->setMinimum(minLength);
    tailWidth_->setMinimum(minLength);
    pinWidth_->setMinimum(minLength);
    patternDepth_->setMinimum(minLength);
    // The unit stands outside the fields, so a click anywhere in a field puts the
    // caret in the number: with it as the spin box's suffix, the same click had
    // to miss the "mm" to reach the digits.
    syncUnitLabels();
    updating_ = false;
}

void JointsPanel::updateVisibility()
{
    const bool single = family_ == wb::JointFamily::Single;
    if (singleFields_) singleFields_->setVisible(single);
    if (patternFields_) patternFields_->setVisible(!single);
    for (int i = 0; i < static_cast<int>(familyButtons_.size()); ++i)
        familyButtons_[i]->setChecked(kFamilies[i] == family_);
    const bool dovetail = family_ == wb::JointFamily::ThroughDovetail;
    if (tailLabel_) tailLabel_->setText(dovetail ? tr("Tail width") : tr("Finger width"));
    if (pinLabel_) pinLabel_->setText(dovetail ? tr("Pin width") : tr("Gap width"));
    if (angleLabel_) angleLabel_->setText(tr("Flare angle"));
    if (angleLabel_) angleLabel_->setVisible(dovetail);
    if (angle_) angle_->setVisible(dovetail);
    // Fit evenly derives the spacing, so the hand-entered widths do not apply
    // until the box is unchecked; dim them rather than taking edits that do
    // nothing. Mate mode uses the remembered primary pattern, so its count,
    // widths, angle and fit box are read-only there; depth still sets the cut.
    const bool mateOn = mate_ && mate_->isChecked();
    const bool customWidths = !mateOn && (!fitEvenly_ || !fitEvenly_->isChecked());
    for (QDoubleSpinBox* field : {tailWidth_, pinWidth_}) {
        if (field) field->setEnabled(customWidths);
    }
    for (QLabel* label : {tailUnit_, pinUnit_, tailLabel_, pinLabel_}) {
        if (label) label->setEnabled(customWidths);
    }
    if (count_) count_->setEnabled(!mateOn);
    if (angle_) angle_->setEnabled(!mateOn);
    if (angleLabel_) angleLabel_->setEnabled(!mateOn);
    if (fitEvenly_) fitEvenly_->setEnabled(!mateOn);
    const bool mateEnabled = !single && mate_->property("available").toBool();
    const bool wasUpdating = updating_;
    mate_->setEnabled(mateEnabled);
    if (!mateEnabled && mate_->isChecked()) {
        updating_ = true;
        mate_->setChecked(false);
        updating_ = wasUpdating;
    }
    const QString part = matePart(family_);
    mate_->setText(tr("Cut matching %1 (M)").arg(part));
    if (!mateEnabled) {
        mate_->setToolTip(tr("Locked: cut the first pattern. This button then unlocks to cut the "
                              "matching %1.")
                               .arg(part));
    } else if (mate_->isChecked()) {
        mate_->setToolTip(tr("On: click the mating board to cut the matching %1. Click again or "
                              "press M to cut another pattern.")
                               .arg(part));
    } else {
        mate_->setToolTip(tr("Ready: click this or press M, then click the mating board to cut "
                              "the matching %1.")
                               .arg(part));
    }
    if (mateBanner_) {
        const bool on = mateEnabled && mate_->isChecked();
        mateBanner_->setText(tr("Mate cut is on: click the mating board to cut %1").arg(part));
        mateBanner_->setVisible(on);
    }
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

void JointsPanel::clearFamily()
{
    for (QToolButton* button : familyButtons_) button->setChecked(false);
    // Keep the fields for the family last in use. Leaving Joint for Select or
    // another tool used to hide both field groups and leave half the card blank.
    const bool single = family_ == wb::JointFamily::Single;
    if (singleFields_) singleFields_->setVisible(single);
    if (patternFields_) patternFields_->setVisible(!single);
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

void JointsPanel::setFamily(wb::JointFamily family)
{
    family_ = family;
    updateVisibility();
}

void JointsPanel::setPattern(int count, double tailWidth, double pinWidth, double angleDegrees,
                             double depth, bool fitEvenly)
{
    const double scale = wb::unitInMeters(unit_);
    updating_ = true;
    count_->setValue(std::clamp(count, count_->minimum(), count_->maximum()));
    tailWidth_->setValue(std::max(0.0, tailWidth / scale));
    pinWidth_->setValue(std::max(0.0, pinWidth / scale));
    angle_->setValue(std::clamp(angleDegrees, angle_->minimum(), angle_->maximum()));
    patternDepth_->setValue(std::max(0.0, depth / scale));
    fitEvenly_->setChecked(fitEvenly);
    updating_ = false;
    syncUnitLabels();
    updateVisibility();
}

void JointsPanel::setMateMode(bool on)
{
    if (!mate_) return;
    updating_ = true;
    mate_->setChecked(on);
    updating_ = false;
    updateVisibility();
}

void JointsPanel::setMateAvailable(bool available)
{
    if (!mate_) return;
    mate_->setProperty("available", available);
    updateVisibility();
}

void JointsPanel::syncUnitLabels()
{
    const QString unit = QString::fromLatin1(wb::unitSuffix(unit_));
    if (depthUnit_) depthUnit_->setText(unit);
    if (tailUnit_) tailUnit_->setText(unit);
    if (pinUnit_) pinUnit_->setText(unit);
    if (patternDepthUnit_) patternDepthUnit_->setText(unit);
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

void JointsPanel::emitPattern()
{
    if (updating_) return;
    const double scale = wb::unitInMeters(unit_);
    emit patternChanged(count_->value(), tailWidth_->value() * scale, pinWidth_->value() * scale,
                        angle_->value(), patternDepth_->value() * scale, fitEvenly_->isChecked());
}
