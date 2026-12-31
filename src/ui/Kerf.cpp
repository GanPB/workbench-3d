#include "Kerf.h"

#include <QComboBox>
#include <QSignalBlocker>
#include <QVariant>

#include <cmath>

namespace wb {

const std::vector<double>& commonKerfPresets()
{
    static const std::vector<double> presets = [] {
        std::vector<double> out;
        for (double mm : {1.2, 1.6, 2.2, 2.3, 2.9, 3.2, 3.4, 3.5, 3.6, 4.4})
            out.push_back(mm * kMetersPerMillimeter);
        return out;
    }();
    return presets;
}

QString formatKerf(double metres, Unit unit)
{
    const int decimals = unit == Unit::Millimeter ? 1 : 4;
    return QString::fromStdString(formatLength(metres, unit, decimals));
}

double parseKerfMetres(const QString& text, Unit unit, bool* ok)
{
    if (ok) *ok = false;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) return 0.0;
    double metres = 0.0;
    // Kerf is a decimal value, so inch input must not round to the selected
    // inch fraction chosen for ordinary lengths.
    if (parseLength(trimmed.toStdString(), unit, false, &metres, false)) {
        if (ok) *ok = true;
        return metres;
    }
    // Any zero is a valid kerf, in any unit (parseLength rejects zero).
    {
        const QString first = trimmed.split(QLatin1Char(' '), Qt::SkipEmptyParts).value(0);
        bool bareOk = false;
        const double bare = first.toDouble(&bareOk);
        if (bareOk && bare == 0.0) {
            if (ok) *ok = true;
            return 0.0;
        }
    }
    bool explicitMm = false;
    QString body = trimmed;
    if (trimmed.endsWith(QStringLiteral("mm"), Qt::CaseInsensitive)) {
        explicitMm = true;
        body = trimmed.left(trimmed.size() - 2).trimmed();
    }
    bool numberOk = false;
    const double value = body.toDouble(&numberOk);
    if (numberOk && std::isfinite(value) && value > 0.0 &&
        (unit == Unit::Millimeter || explicitMm)) {
        if (ok) *ok = true;
        return value * kMetersPerMillimeter;
    }
    return 0.0;
}

void fillKerfCombo(QComboBox* combo, double current, Unit unit, bool withUnit)
{
    if (!combo) return;
    const auto text = [unit, withUnit](double metres) {
        if (withUnit) return formatKerf(metres, unit);
        const int decimals = unit == Unit::Millimeter ? 1 : 4;
        return QString::fromStdString(formatNumber(metres, unit, decimals));
    };
    const QSignalBlocker block(combo);
    combo->clear();
    int matching = -1;
    for (double metres : commonKerfPresets()) {
        combo->addItem(text(metres), metres);
        if (matching < 0 && std::fabs(metres - current) < 1e-6)
            matching = combo->count() - 1;
    }
    if (matching >= 0) {
        combo->setCurrentIndex(matching);
    } else if (combo->isEditable()) {
        combo->setCurrentIndex(-1);
        combo->setEditText(text(current));
    } else {
        combo->setCurrentIndex(0);
    }
}

double kerfFromCombo(const QComboBox* combo, Unit unit)
{
    if (!combo) return 0.0;
    const QString text = combo->currentText().trimmed();
    const int index = combo->currentIndex();
    if (index >= 0 && combo->itemText(index).trimmed() == text) {
        bool storedOk = false;
        const double stored = combo->itemData(index).toDouble(&storedOk);
        if (storedOk && stored >= 0.0) return stored;
    }
    bool ok = false;
    const double metres = parseKerfMetres(text, unit, &ok);
    if (ok) return metres;
    const QVariant data = combo->currentData();
    if (data.isValid()) {
        bool dataOk = false;
        const double stored = data.toDouble(&dataOk);
        if (dataOk && stored >= 0.0) return stored;
    }
    return 0.0;
}

}  // namespace wb
