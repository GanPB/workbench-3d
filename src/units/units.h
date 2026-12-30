#pragma once

#include <string>
#include <vector>

namespace wb {

/// The unit the user types and reads. Geometry is always stored in metres, so
/// switching units never moves anything: only the numbers in the prompts, the
/// measurements box and the status bar change.
enum class Unit { Millimeter, Meter, Inch, Centimeter };

inline constexpr double kMetersPerMillimeter = 0.001;
inline constexpr double kMetersPerCentimeter = 0.01;
inline constexpr double kMetersPerMeter = 1.0;
inline constexpr double kMetersPerInch = 0.0254;
inline constexpr double kMetersPerFoot = 0.3048;

/// Size of one unit in metres.
double unitInMeters(Unit unit);

/// Short suffix, used for typed input and for value readouts: "mm", "m", "in", "cm".
const char* unitSuffix(Unit unit);

/// Full name, for menus and messages: "Millimeters".
const char* unitName(Unit unit);

/// The inch fraction used for default inch readouts and typed inch rounding:
/// 2, 4, 8, 16 or 32. 0 shows decimal inches and leaves typed inches unrounded.
/// The default is 1/16 in.
void setInchFraction(int denominator);
int inchFraction();

/// Rounds `meters` to the nearest 1/`denominator` inch; denominator <= 0 leaves
/// the value unchanged. roundToInchFraction(0.140335, 16) is 5 1/2 in.
double roundToInchFraction(double meters, int denominator);

/// `meters` expressed in `unit`, without a suffix, with trailing zeros trimmed.
/// Millimetre values are rounded to whole millimetres:
/// formatNumber(0.0205, Millimeter) == "21". Inch values use the selected inch
/// fraction unless `decimals` is given, for example "5 1/2".
/// `decimals` overrides that precision; a negative value keeps the default.
std::string formatNumber(double meters, Unit unit, int decimals = -1);

/// `meters` expressed in `unit` with its suffix: "20 mm".
/// `decimals` overrides the default precision for values such as a saw kerf;
/// formatLength(0.0023, Millimeter, 1) == "2.3 mm".
std::string formatLength(double meters, Unit unit, int decimals = -1);

/// `squareMetres` expressed in the project's square unit with its suffix:
/// formatArea(3.0, Millimeter) == "3000000 mm²". Square units use the square
/// of the length scale, not the length scale itself.
std::string formatArea(double squareMetres, Unit unit);

/// Parses a typed length into metres. A trailing unit overrides the project's
/// current one (mm, cm, m, in or ", ft or '), so "2m" means two metres even
/// while the project is in millimetres. Bare numbers are read in `current`.
/// Inch input also accepts fractions: "5 1/2\"", "5-1/2 in" and "1/2\"".
/// Typed inch values round to the selected inch fraction when one is chosen;
/// pass `roundInches = false` for decimal values such as a kerf that must keep
/// their precision.
/// Bare millimetre values and explicit `mm` values must be whole millimetres;
/// other explicit units may still express fractional millimetres.
/// Returns false for anything that is not a finite number, or for zero (and,
/// unless `allowNegative`, negative) values.
bool parseLength(const std::string& text, Unit current, bool allowNegative, double* meters,
                 bool roundInches = true);

/// Standard lumber and sheet lengths in metres, sorted: 600 mm through 4.8 m,
/// including the 1220 mm and 2440 mm sheet sides.
const std::vector<double>& standardStockLengths();
/// Rounds a dragged or typed length up to the next standard stock length. A
/// length below 300 mm stays as it is, and a length above 4.8 m stays as it is,
/// because neither is a stock length the board tool can offer.
double snapToNextStockLength(double meters);

/// Splits a measurements-box entry on commas, semicolons, `x`/`X` and whitespace:
/// "20,20", "20 x 30" and "20 30" all give two tokens. A mixed inch number
/// such as "5 1/2\"" stays one token, and an attached unit may follow a space.
std::vector<std::string> splitMeasurement(const std::string& text);

/// Splits and parses in one step: "20,20" in millimetres gives {0.02, 0.02}.
/// False when any token is unusable; `meters` is left untouched then.
bool splitLengths(const std::string& text, Unit current, bool allowNegative,
                  std::vector<double>* meters);

}  // namespace wb
