#include "ui/BoardsPanel.h"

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
#include <array>

namespace {

constexpr wb::BoardPreset kPresets[] = {
    wb::BoardPreset::OneByTwo,   wb::BoardPreset::OneByThree,
    wb::BoardPreset::OneByFour,  wb::BoardPreset::OneBySix,
    wb::BoardPreset::TwoByTwo,   wb::BoardPreset::TwoByThree,
    wb::BoardPreset::TwoByFour,  wb::BoardPreset::TwoBySix,
    wb::BoardPreset::FourByFour, wb::BoardPreset::Plywood12,
    wb::BoardPreset::Plywood18,  wb::BoardPreset::Plywood25,
};

QString presetLabel(wb::BoardPreset preset, wb::Unit unit)
{
    const QString name = QString::fromUtf8(wb::boardPresetName(preset));
    // A sheet's name already carries its thickness, and the full sheet size is
    // in the tooltip, so the button stays as short as a lumber button.
    if (wb::boardPresetLength(preset) > 0.0) return name;
    const QString thickness =
        QString::fromStdString(wb::formatLength(wb::boardPresetThickness(preset), unit));
    const QString width =
        QString::fromStdString(wb::formatLength(wb::boardPresetWidth(preset), unit));
    return QStringLiteral("%1  ·  %2 × %3").arg(name, thickness, width);
}

}  // namespace

void BoardsPanel::applyStyle()
{
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#boardsPanel { background: @panel; border: 1px solid @panelBorder; "
        "border-radius: 6px; }"
        "QLabel#boardsTitle { color: @ink; font-size: 14px; font-weight: 600; }"
        "QLabel#boardsSection { color: @muted; font-size: 11px; font-weight: 600; }"
        "QLabel#boardsHint { color: @hint; font-size: 11px; }"
        "QLabel#boardsField { color: @ink; font-size: 12px; }"
        "QLabel#boardsUnit { color: @hint; font-size: 11px; }"
        "QFrame#boardsDivider { background: @softBorder; border: none; }"
        "QPushButton { background: @control; border: 1px solid @border; border-radius: 5px; "
        "color: @controlText; padding: 5px 8px; text-align: left; }"
        "QPushButton:hover { background: @hover; }"
        "QPushButton:checked { background: @selected; border: 1px solid @accent; }"
        "QDoubleSpinBox { background: @control; border: 1px solid @border; border-radius: 6px; "
        "color: @controlText; padding: 2px 4px; }"
        "QToolButton { border: none; color: @muted; font-size: 16px; padding: 1px 6px; }"
        "QToolButton:hover { background: @hover; border-radius: 4px; }")));
}

void BoardsPanel::restyle() { applyStyle(); }

BoardsPanel::BoardsPanel(QWidget* parent) : QWidget(parent)
{
    setMinimumWidth(235);
    setMaximumWidth(420);
    setObjectName(QStringLiteral("boardsPanel"));
    setAttribute(Qt::WA_StyledBackground, true);
    applyStyle();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(7);

    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel(tr("Board stock"), this);
    title->setObjectName(QStringLiteral("boardsTitle"));
    auto* collapse = new QToolButton(this);
    collapse->setText(QStringLiteral("−"));
    collapse->setToolTip(tr("Minimize board stock"));
    collapse->setAccessibleName(tr("Minimize board stock"));
    connect(collapse, &QToolButton::clicked, this, &BoardsPanel::collapseRequested);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(collapse);
    layout->addLayout(header);

    auto* separator = new QFrame(this);
    separator->setObjectName(QStringLiteral("boardsDivider"));
    separator->setFrameShape(QFrame::NoFrame);
    separator->setAttribute(Qt::WA_StyledBackground, true);
    separator->setFixedHeight(1);
    layout->addWidget(separator);

    auto* stockLabel = new QLabel(tr("Stock"), this);
    stockLabel->setObjectName(QStringLiteral("boardsSection"));
    layout->addWidget(stockLabel);

    choices_ = new QButtonGroup(this);
    choices_->setExclusive(true);

    auto* presets = new QGridLayout();
    presets->setContentsMargins(0, 0, 0, 0);
    presets->setHorizontalSpacing(4);
    presets->setVerticalSpacing(4);
    auto* sheetGrid = new QGridLayout();
    sheetGrid->setContentsMargins(0, 0, 0, 0);
    sheetGrid->setHorizontalSpacing(4);
    sheetGrid->setVerticalSpacing(4);
    buttons_.reserve(std::size(kPresets));
    int lumberCount = 0;
    for (const wb::BoardPreset preset : kPresets)
        if (!(wb::boardPresetLength(preset) > 0.0)) ++lumberCount;
    for (int i = 0; i < static_cast<int>(std::size(kPresets)); ++i) {
        const wb::BoardPreset preset = kPresets[i];
        auto* button = new QPushButton(this);
        button->setObjectName(QStringLiteral("boardPreset%1").arg(i));
        button->setCheckable(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        choices_->addButton(button);
        buttons_.push_back(button);
        if (i < lumberCount) {
            // The first four are the narrow 1x stocks; the rest fill the second
            // column so the card stays short enough for a small window.
            const int row = i < 4 ? i : i - 4;
            const int column = i < 4 ? 0 : 1;
            presets->addWidget(button, row, column);
        } else {
            const int cell = i - lumberCount;
            sheetGrid->addWidget(button, cell / 2, cell % 2);
        }
        connect(button, &QPushButton::clicked, this, [this, preset] {
            preset_ = preset;
            emit presetChosen(preset);
        });
    }
    layout->addLayout(presets);

    auto* sheetLabel = new QLabel(tr("Sheet goods"), this);
    sheetLabel->setObjectName(QStringLiteral("boardsSection"));
    layout->addWidget(sheetLabel);
    layout->addLayout(sheetGrid);

    auto* stockDivider = new QFrame(this);
    stockDivider->setObjectName(QStringLiteral("boardsDivider"));
    stockDivider->setFrameShape(QFrame::NoFrame);
    stockDivider->setAttribute(Qt::WA_StyledBackground, true);
    stockDivider->setFixedHeight(1);
    layout->addWidget(stockDivider);

    auto* fields = new QGridLayout();
    fields->setContentsMargins(0, 4, 0, 0);
    fields->setHorizontalSpacing(6);
    fields->setVerticalSpacing(4);
    lengthLabel_ = new QLabel(tr("Length"), this);
    lengthLabel_->setObjectName(QStringLiteral("boardsField"));
    length_ = new QDoubleSpinBox(this);
    length_->setObjectName(QStringLiteral("boardLength"));
    length_->setKeyboardTracking(false);
    length_->setMinimum(0.0);
    length_->setMaximum(1000000.0);
    length_->setToolTip(tr("How long the board is. The value is remembered for the next board."));
    length_->setFocusPolicy(Qt::ClickFocus);
    lengthUnit_ = new QLabel(this);
    lengthUnit_->setObjectName(QStringLiteral("boardsUnit"));
    fields->addWidget(lengthLabel_, 0, 0);
    fields->addWidget(length_, 0, 1);
    fields->addWidget(lengthUnit_, 0, 2);
    fields->setColumnStretch(1, 1);
    layout->addLayout(fields);

    auto* hint = new QLabel(
        tr("Pick stock, then click the ground or a face to place. Type a length or use [ and ] "
           "to change stock."),
        this);
    hint->setObjectName(QStringLiteral("boardsHint"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    connect(length_, &QDoubleSpinBox::valueChanged, this, [this] { emitLength(); });

    updateFields();
    updatePresetLabels();
    setPreset(wb::BoardPreset::TwoByFour);
    setLength(1.2);
}

void BoardsPanel::setUnit(wb::Unit unit)
{
    if (unit_ == unit) return;
    const double lengthMetres = length_->value() * wb::unitInMeters(unit_);
    unit_ = unit;
    updateFields();
    updatePresetLabels();
    setLength(lengthMetres);
}

void BoardsPanel::updateFields()
{
    const bool millimetres = unit_ == wb::Unit::Millimeter;
    const double scale = wb::unitInMeters(unit_);
    updating_ = true;
    length_->setDecimals(millimetres ? 0 : 3);
    length_->setSingleStep(millimetres ? 10.0 : 0.25);
    length_->setMinimum(wb::kMetersPerMillimeter / scale);
    if (lengthUnit_) lengthUnit_->setText(QString::fromLatin1(wb::unitSuffix(unit_)));
    updating_ = false;
}

void BoardsPanel::updatePresetLabels()
{
    for (int i = 0; i < static_cast<int>(buttons_.size()); ++i) {
        const QString name = QString::fromUtf8(wb::boardPresetName(kPresets[i]));
        buttons_[i]->setText(presetLabel(kPresets[i], unit_));
        const double sheetLength = wb::boardPresetLength(kPresets[i]);
        if (sheetLength > 0.0) {
            const QString size = QStringLiteral("%1 × %2 × %3")
                                     .arg(QString::fromStdString(wb::formatLength(
                                              wb::boardPresetThickness(kPresets[i]), unit_)),
                                          QString::fromStdString(wb::formatLength(
                                              wb::boardPresetWidth(kPresets[i]), unit_)),
                                          QString::fromStdString(
                                              wb::formatLength(sheetLength, unit_)));
            buttons_[i]->setToolTip(tr("Place a %1 sheet (%2).").arg(name, size));
        } else {
            buttons_[i]->setToolTip(tr("Place a %1 board.").arg(name));
        }
    }
}

void BoardsPanel::setPreset(wb::BoardPreset preset)
{
    preset_ = preset;
    for (int i = 0; i < static_cast<int>(buttons_.size()); ++i) {
        buttons_[i]->setChecked(kPresets[i] == preset);
    }
}

void BoardsPanel::clearPreset()
{
    choices_->setExclusive(false);
    for (QPushButton* button : buttons_) button->setChecked(false);
    choices_->setExclusive(true);
}

void BoardsPanel::setLength(double length)
{
    const double scale = wb::unitInMeters(unit_);
    updating_ = true;
    length_->setValue(std::max(0.0, length / scale));
    updating_ = false;
}

void BoardsPanel::emitLength()
{
    if (updating_) return;
    emit lengthChanged(length_->value() * wb::unitInMeters(unit_));
}
