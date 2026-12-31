#pragma once

#include <QColor>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QLineEdit>
#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <QWidget>

#include <algorithm>
#include <cmath>
#include <functional>

#include "ui/AppStyle.h"
#include "ui/Kerf.h"
#include "units/units.h"

/// Helpers shared by the Sheet Layout and Linear Stock windows: piece colours,
/// typed-length parsing, the editable kerf field and the export file dialogs.
/// Both windows used to carry their own copy of each.
namespace wb::ui::layout {

/// Blends two colours: 0 gives `a`, 1 gives `b`.
inline QColor mixColor(const QColor& a, const QColor& b, double t)
{
    return QColor::fromRgbF(static_cast<float>(a.redF() + (b.redF() - a.redF()) * t),
                            static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * t),
                            static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * t));
}

/// A distinct colour for the piece row at `index`: the hue steps by the golden
/// ratio, so neighbouring rows land far apart on the wheel.
inline QColor pieceColor(int index, bool print = false)
{
    const int i = std::max(0, index);
    double hue = std::fmod(0.07 + static_cast<double>(i) * 0.6180339887498949, 1.0);
    if (hue < 0.0) hue += 1.0;
    const bool dark = !print && appTheme() == Theme::Dark;
    // Muted rather than vivid: the hues stay far apart, but the pieces read
    // as coloured wood/paper tones and do not glare on either theme.
    return QColor::fromHsvF(hue, dark ? 0.32 : 0.34, dark ? 0.80 : 0.72);
}

/// Label ink that stays readable on `fill`.
inline QColor textOn(const QColor& fill)
{
    const auto linear = [](double c) {
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    const double luminance = 0.2126 * linear(fill.redF()) + 0.7152 * linear(fill.greenF()) +
                             0.0722 * linear(fill.blueF());
    return luminance > 0.22 ? QColor(16, 22, 34) : QColor(255, 255, 255);
}

/// Parses a typed length in the project unit and returns metres, or 0.
inline double parseMetres(const QString& text, Unit unit)
{
    double metres = 0.0;
    if (!wb::parseLength(text.trimmed().toStdString(), unit, false, &metres)) return 0.0;
    return metres;
}

/// An editable combobox for a length without a unit suffix: right aligned,
/// no automatic insert, and a popup styled like the rest of the window.
/// `changed` runs when the user types or picks a value.
inline QComboBox* makeEditableCombo(QWidget* parent, const QString& name, QWidget* owner,
                                    const std::function<void()>& changed)
{
    auto* combo = new QComboBox(parent);
    combo->setObjectName(name);
    combo->setEditable(true);
    combo->setInsertPolicy(QComboBox::NoInsert);
    combo->setFocusPolicy(Qt::ClickFocus);
    combo->setMinimumWidth(64);
    if (combo->lineEdit()) {
        combo->lineEdit()->setAlignment(Qt::AlignRight);
        QObject::connect(combo->lineEdit(), &QLineEdit::editingFinished, owner,
                         [changed] { changed(); });
    }
    QObject::connect(combo, &QComboBox::activated, owner, [changed](int) { changed(); });
    styleComboBoxPopup(combo);
    return combo;
}

/// An editable kerf combobox filled with the common saw kerfs in `unit`.
inline QComboBox* makeKerfCombo(QWidget* parent, const QString& name, QWidget* owner,
                                double initial, Unit unit,
                                const std::function<void()>& changed)
{
    QComboBox* combo = makeEditableCombo(parent, name, owner, changed);
    wb::fillKerfCombo(combo, initial, unit, false);
    return combo;
}

/// Asks for an export path, starting in the last folder saved under
/// `settingsKey` and falling back to Documents. Empty when the user cancels.
inline QString chooseExportPath(QWidget* parent, const QString& settingsKey,
                                const QString& title, const QString& suggestedName,
                                const QString& filter)
{
    QSettings settings;
    QString folder = settings.value(settingsKey).toString();
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return QFileDialog::getSaveFileName(parent, title, QDir(folder).filePath(suggestedName),
                                        filter);
}

}  // namespace wb::ui::layout
