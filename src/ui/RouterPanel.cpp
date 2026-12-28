#include "ui/RouterPanel.h"

#include "ui/AppStyle.h"
#include "ui/LucideIcons.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QSignalBlocker>
#include <QDoubleSpinBox>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr wb::RouterBitKind kBits[] = {
    wb::RouterBitKind::RoundOver,
    wb::RouterBitKind::Chamfer,
    wb::RouterBitKind::Rabbet,
    wb::RouterBitKind::Dovetail,
    wb::RouterBitKind::RoundNose,
    wb::RouterBitKind::VGroove,
    wb::RouterBitKind::Cove,
    wb::RouterBitKind::Straight,
    wb::RouterBitKind::RomanOgee,
    wb::RouterBitKind::DoubleRoman,
    wb::RouterBitKind::Mortise,
};

wb::LucideGlyph bitGlyph(wb::RouterBitKind kind)
{
    switch (kind) {
        case wb::RouterBitKind::RoundOver: return wb::LucideGlyph::RouterBitRoundOver;
        case wb::RouterBitKind::Chamfer: return wb::LucideGlyph::RouterBitChamfer;
        case wb::RouterBitKind::Rabbet: return wb::LucideGlyph::RouterBitRabbet;
        case wb::RouterBitKind::Dovetail: return wb::LucideGlyph::RouterBitDovetail;
        case wb::RouterBitKind::RoundNose: return wb::LucideGlyph::RouterBitRoundNose;
        case wb::RouterBitKind::VGroove: return wb::LucideGlyph::RouterBitVGroove;
        case wb::RouterBitKind::Cove: return wb::LucideGlyph::RouterBitCove;
        case wb::RouterBitKind::Straight: return wb::LucideGlyph::RouterBitStraight;
        case wb::RouterBitKind::RomanOgee: return wb::LucideGlyph::RouterBitRomanOgee;
        case wb::RouterBitKind::DoubleRoman: return wb::LucideGlyph::RouterBitDoubleRoman;
        case wb::RouterBitKind::Mortise: return wb::LucideGlyph::RouterBitMortise;
    }
    return wb::LucideGlyph::RouterBitStraight;
}

/// A bit's icon, in the same 24 x 24 stroked space as the palette's: the theme's
/// icon ink when idle, the accent when it is the chosen bit, so the button says
/// which bit is armed even before its ring is noticed.
QIcon bitIcon(wb::RouterBitKind kind)
{
    const auto paintGlyph = [kind](const QColor& ink) {
        constexpr int logical = 24;
        QPixmap pixmap(logical * 2, logical * 2);
        pixmap.setDevicePixelRatio(2.0);
        pixmap.fill(Qt::transparent);

        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(QPen(ink, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(wb::lucidePath(bitGlyph(kind)));
        painter.end();
        return pixmap;
    };

    QIcon icon;
    icon.addPixmap(paintGlyph(uiColors().icon), QIcon::Normal, QIcon::Off);
    icon.addPixmap(paintGlyph(uiColors().accent), QIcon::Normal, QIcon::On);
    return icon;
}

}  // namespace

void RouterPanel::applyStyle()
{
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#routerPanel { background: @panel; border: 1px solid @panelBorder; "
        "border-radius: 6px; }"
        "QLabel#routerTitle { color: @ink; font-size: 14px; font-weight: 600; }"
        "QLabel#routerSection { color: @muted; font-size: 11px; font-weight: 600; }"
        "QLabel#routerHint { color: @hint; font-size: 11px; }"
        "QLabel#routerField { color: @ink; font-size: 12px; }"
        "QLabel#routerUnit { color: @hint; font-size: 11px; }"
        "QFrame#routerDivider { background: @softBorder; border: none; }"
        "QPushButton { background: @control; border: 1px solid @border; border-radius: 5px; "
        "color: @controlText; padding: 5px 8px; text-align: left; }"
        "QPushButton:hover { background: @hover; }"
        "QPushButton:checked { background: @selected; border: 1px solid @accent; }"
        "QDoubleSpinBox { background: @control; border: 1px solid @border; border-radius: 6px; "
        "color: @controlText; padding: 2px 4px; }"
        "QDoubleSpinBox:disabled { color: @faint; background: @disabledSurface; }"
        "QCheckBox { color: @ink; font-size: 12px; }"
        "QToolButton { border: none; color: @muted; font-size: 16px; padding: 1px 6px; }"
        "QToolButton:hover { background: @hover; border-radius: 4px; }")));
}

void RouterPanel::restyle()
{
    applyStyle();
    refreshIcons();
}

void RouterPanel::refreshIcons()
{
    for (int i = 0; i < static_cast<int>(buttons_.size()); ++i) {
        buttons_[i]->setIcon(bitIcon(kBits[i]));
    }
}

RouterPanel::RouterPanel(QWidget* parent) : QWidget(parent)
{
    bit_ = wb::defaultRouterBit(wb::RouterBitKind::RoundOver);
    setMinimumWidth(235);
    setMaximumWidth(420);
    setObjectName(QStringLiteral("routerPanel"));
    setAttribute(Qt::WA_StyledBackground, true);
    applyStyle();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(7);

    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel(tr("Router bit"), this);
    title->setObjectName(QStringLiteral("routerTitle"));
    auto* collapse = new QToolButton(this);
    collapse->setText(QStringLiteral("−"));
    collapse->setToolTip(tr("Minimize router bit"));
    collapse->setAccessibleName(tr("Minimize router bit"));
    connect(collapse, &QToolButton::clicked, this, &RouterPanel::collapseRequested);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(collapse);
    layout->addLayout(header);

    auto* separator = new QFrame(this);
    separator->setObjectName(QStringLiteral("routerDivider"));
    separator->setFrameShape(QFrame::NoFrame);
    separator->setAttribute(Qt::WA_StyledBackground, true);
    separator->setFixedHeight(1);
    layout->addWidget(separator);

    auto* bitLabel = new QLabel(tr("Bit"), this);
    bitLabel->setObjectName(QStringLiteral("routerSection"));
    layout->addWidget(bitLabel);

    choices_ = new QButtonGroup(this);
    choices_->setExclusive(true);
    auto* bits = new QGridLayout();
    bits->setContentsMargins(0, 0, 0, 0);
    bits->setHorizontalSpacing(4);
    bits->setVerticalSpacing(4);
    for (int i = 0; i < static_cast<int>(std::size(kBits)); ++i) {
        const wb::RouterBitKind kind = kBits[i];
        auto* button = new QPushButton(tr(wb::routerBitName(kind)), this);
        button->setObjectName(QStringLiteral("routerBit%1").arg(i));
        button->setCheckable(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        button->setIcon(bitIcon(kind));
        button->setIconSize(QSize(18, 18));
        choices_->addButton(button);
        buttons_.push_back(button);
        // Three short names fit on one row; the grid wraps them to two columns.
        bits->addWidget(button, i / 2, i % 2);
        connect(button, &QPushButton::clicked, this, [this, kind] {
            const wb::RouterBit chosen = wb::defaultRouterBit(kind);
            bit_ = chosen;
            updating_ = true;
            setBit(chosen);
            updating_ = false;
            emit bitKindChosen(kind);
        });
    }
    layout->addLayout(bits);

    auto* bitDivider = new QFrame(this);
    bitDivider->setObjectName(QStringLiteral("routerDivider"));
    bitDivider->setFrameShape(QFrame::NoFrame);
    bitDivider->setAttribute(Qt::WA_StyledBackground, true);
    bitDivider->setFixedHeight(1);
    layout->addWidget(bitDivider);

    auto* fields = new QGridLayout();
    fields->setContentsMargins(0, 4, 0, 0);
    fields->setHorizontalSpacing(6);
    fields->setVerticalSpacing(4);

    sizeLabel_ = new QLabel(tr("Radius"), this);
    sizeLabel_->setObjectName(QStringLiteral("routerField"));
    size_ = new QDoubleSpinBox(this);
    size_->setKeyboardTracking(false);
    size_->setMinimum(0.0);
    size_->setMaximum(1000.0);
    size_->setObjectName(QStringLiteral("routerSize"));
    size_->setFocusPolicy(Qt::ClickFocus);
    sizeUnit_ = new QLabel(this);
    sizeUnit_->setObjectName(QStringLiteral("routerUnit"));

    depthLabel_ = new QLabel(tr("Depth"), this);
    depthLabel_->setObjectName(QStringLiteral("routerField"));
    depth_ = new QDoubleSpinBox(this);
    depth_->setKeyboardTracking(false);
    depth_->setMinimum(0.0);
    depth_->setMaximum(1000.0);
    depth_->setObjectName(QStringLiteral("routerDepth"));
    depth_->setFocusPolicy(Qt::ClickFocus);
    depthUnit_ = new QLabel(this);
    depthUnit_->setObjectName(QStringLiteral("routerUnit"));

    angleLabel_ = new QLabel(tr("Angle"), this);
    angleLabel_->setObjectName(QStringLiteral("routerField"));
    angle_ = new QDoubleSpinBox(this);
    angle_->setKeyboardTracking(false);
    angle_->setMinimum(5.0);
    angle_->setMaximum(85.0);
    angle_->setDecimals(1);
    angle_->setSingleStep(1.0);
    angle_->setObjectName(QStringLiteral("routerAngle"));
    angle_->setFocusPolicy(Qt::ClickFocus);
    angleUnit_ = new QLabel(tr("°"), this);
    angleUnit_->setObjectName(QStringLiteral("routerUnit"));

    insetLabel_ = new QLabel(tr("Inset"), this);
    insetLabel_->setObjectName(QStringLiteral("routerField"));
    inset_ = new QDoubleSpinBox(this);
    inset_->setKeyboardTracking(false);
    inset_->setMinimum(0.0);
    inset_->setMaximum(1000.0);
    inset_->setObjectName(QStringLiteral("routerInset"));
    inset_->setFocusPolicy(Qt::ClickFocus);
    inset_->setToolTip(tr("How far in from the edge the bit runs. Zero cuts at the edge."));
    insetUnit_ = new QLabel(this);
    insetUnit_->setObjectName(QStringLiteral("routerUnit"));

    fields->addWidget(sizeLabel_, 0, 0);
    fields->addWidget(size_, 0, 1);
    fields->addWidget(sizeUnit_, 0, 2);
    fields->addWidget(depthLabel_, 1, 0);
    fields->addWidget(depth_, 1, 1);
    fields->addWidget(depthUnit_, 1, 2);
    fields->addWidget(angleLabel_, 2, 0);
    fields->addWidget(angle_, 2, 1);
    fields->addWidget(angleUnit_, 2, 2);
    fields->addWidget(insetLabel_, 3, 0);
    fields->addWidget(inset_, 3, 1);
    fields->addWidget(insetUnit_, 3, 2);
    fields->setColumnStretch(1, 1);
    layout->addLayout(fields);

    bearing_ = new QCheckBox(tr("Bearing face cue"), this);
    bearing_->setObjectName(QStringLiteral("routerBearing"));
    bearing_->setToolTip(
        tr("Show the face a bearing would ride on. Use it to set up the same cut in the shop."));
    bearing_->setFocusPolicy(Qt::NoFocus);
    layout->addWidget(bearing_);

    auto* hint = new QLabel(
        tr("Hover a straight convex edge to see the router base and its bit, then click to "
           "cut. Tab swaps the reference face, [ and ] change bit; type a depth in the "
           "measurements box. Inset moves a Round nose or 120 V-groove cut in from the "
           "edge to leave a groove in the face."),
        this);
    hint->setObjectName(QStringLiteral("routerHint"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    connect(size_, &QDoubleSpinBox::valueChanged, this, [this] { emitBit(); });
    connect(depth_, &QDoubleSpinBox::valueChanged, this, [this] { emitBit(); });
    connect(angle_, &QDoubleSpinBox::valueChanged, this, [this] { emitBit(); });
    connect(inset_, &QDoubleSpinBox::valueChanged, this, [this] { emitBit(); });
    connect(bearing_, &QCheckBox::toggled, this, [this] { emitBit(); });

    updateFields();
    setBit(bit_);
}

void RouterPanel::setUnit(wb::Unit unit)
{
    if (unit_ == unit) return;
    unit_ = unit;
    updateFields();
    setBit(bit_);
}

void RouterPanel::updateFields()
{
    const bool millimetres = unit_ == wb::Unit::Millimeter;
    const double scale = wb::unitInMeters(unit_);
    updating_ = true;
    for (QDoubleSpinBox* field : {size_, depth_, inset_}) {
        field->setDecimals(millimetres ? 0 : 3);
        field->setSingleStep(millimetres ? 1.0 : 0.125);
        field->setMinimum(wb::kMetersPerMillimeter / scale);
    }
    updating_ = false;
}

void RouterPanel::syncUnitLabels()
{
    const QString unit = QString::fromLatin1(wb::unitSuffix(unit_));
    if (sizeUnit_) sizeUnit_->setText(unit);
    if (depthUnit_) depthUnit_->setText(unit);
    if (insetUnit_) insetUnit_->setText(unit);
    // Only a bit whose profile starts and ends on the reference face can be
    // moved away from the edge to leave a groove there.
    const bool inset = wb::routerBitCanInset(bit_.kind);
    if (insetLabel_) insetLabel_->setVisible(inset);
    if (inset_) inset_->setVisible(inset);
    if (insetUnit_) insetUnit_->setVisible(inset);
    const bool chamfer = bit_.kind == wb::RouterBitKind::Chamfer;
    const bool angled = chamfer || bit_.kind == wb::RouterBitKind::VGroove ||
                        bit_.kind == wb::RouterBitKind::Dovetail;
    if (angle_) {
        const double maxAngle = bit_.kind == wb::RouterBitKind::Dovetail ? 45.0 : 85.0;
        angle_->setMaximum(maxAngle);
        angle_->setValue(std::min(angle_->value(), maxAngle));
    }
    if (sizeLabel_) {
        switch (bit_.kind) {
            case wb::RouterBitKind::RoundOver: sizeLabel_->setText(tr("Radius")); break;
            case wb::RouterBitKind::Chamfer: sizeLabel_->setText(tr("Leg")); break;
            case wb::RouterBitKind::Dovetail:
            case wb::RouterBitKind::RoundNose:
            case wb::RouterBitKind::VGroove:
            case wb::RouterBitKind::Cove: sizeLabel_->setText(tr("Diameter")); break;
            default: sizeLabel_->setText(tr("Width")); break;
        }
    }
    if (angleLabel_) angleLabel_->setVisible(angled);
    if (angle_) angle_->setVisible(angled);
    if (angleUnit_) angleUnit_->setVisible(angled);
    // Only a bearing-guided bit has a face for the bearing to ride on; the
    // others are guided by a fence, so the cue is disabled and cleared.
    const bool bearing = wb::routerBitHasBearing(bit_.kind);
    if (bearing_) {
        const QSignalBlocker blocker(bearing_);
        bearing_->setEnabled(bearing);
        if (!bearing) bearing_->setChecked(false);
        if (!bearing) bit_.bearing = false;
    }
}

void RouterPanel::setBit(const wb::RouterBit& bit)
{
    bit_ = bit;
    for (int i = 0; i < static_cast<int>(buttons_.size()); ++i) {
        buttons_[i]->setChecked(kBits[i] == bit_.kind);
    }
    const double scale = wb::unitInMeters(unit_);
    updating_ = true;
    size_->setValue(std::max(0.0, bit_.size / scale));
    depth_->setValue(std::max(0.0, bit_.depth / scale));
    angle_->setValue(std::clamp(bit_.angleDegrees, 5.0, 85.0));
    inset_->setValue(std::max(0.0, bit_.inset / scale));
    bearing_->setChecked(bit_.bearing);
    updating_ = false;
    syncUnitLabels();
}

void RouterPanel::clearBit()
{
    choices_->setExclusive(false);
    for (QPushButton* button : buttons_) button->setChecked(false);
    choices_->setExclusive(true);
}

void RouterPanel::emitBit()
{
    if (updating_) return;
    const double scale = wb::unitInMeters(unit_);
    bit_.size = size_->value() * scale;
    bit_.depth = depth_->value() * scale;
    bit_.angleDegrees = angle_->value();
    bit_.bearing = bearing_->isChecked() && wb::routerBitHasBearing(bit_.kind);
    bit_.inset = inset_->value() * scale;
    syncUnitLabels();
    emit bitChanged(bit_.size, bit_.depth, bit_.angleDegrees, bit_.bearing, bit_.inset);
}
