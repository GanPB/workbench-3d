#pragma once

#include <QString>

#include <vector>

#include "units/units.h"

class QComboBox;

namespace wb {

/// Default saw kerf in metres (3.2 mm).
inline constexpr double kDefaultKerf = 0.0032;

/// Common saw kerfs in metres: real blades and cutters leave between about
/// 1.2 mm and 4.4 mm.
const std::vector<double>& commonKerfPresets();

/// Formats a kerf for display: up to one decimal in millimetres, so 3.2 mm
/// stays "3.2 mm" while 3.0 mm prints "3 mm". Other units keep four decimals.
QString formatKerf(double metres, Unit unit);

/// Reads a kerf from typed text. Like `wb::parseLength`, but a millimetre value
/// may carry a decimal ("2.3 mm" or bare "2.3" in a millimetre project), and
/// zero is accepted, because no kerf is valid.
double parseKerfMetres(const QString& text, Unit unit, bool* ok = nullptr);

/// Fills an editable combo with the common kerfs in `unit` and selects
/// `current` (or shows it as typed text when it is not a preset). When
/// `withUnit` is false the entries carry only the number; the unit is shown
/// outside the field instead.
void fillKerfCombo(QComboBox* combo, double current, Unit unit, bool withUnit = true);

/// Reads the chosen or typed kerf from a combo made by `fillKerfCombo`, in
/// metres. An invalid typed value falls back to the selected preset's data.
double kerfFromCombo(const QComboBox* combo, Unit unit);

}  // namespace wb
