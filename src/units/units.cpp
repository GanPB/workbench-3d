#include "units.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace wb {
namespace {

std::string trimmed(const std::string& text)
{
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

std::string lowered(std::string text)
{
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

bool endsWith(const std::string& text, const char* suffix)
{
    const std::string tail(suffix);
    if (text.size() < tail.size()) return false;
    return text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
}

/// Decimals needed for a readable number in this unit. The project uses whole
/// millimetres, so a millimetre readout is rounded to the nearest millimetre.
int decimalsFor(Unit unit)
{
    return unit == Unit::Millimeter ? 0 : 3;
}

/// A value already expressed in the project's unit, formatted the way a length
/// readout is. Shared by `formatNumber` (lengths) and `formatArea` (square
/// units), so the two cannot round or trim differently. A negative `decimals`
/// uses the unit's default precision (whole millimetres, otherwise thousandths).
std::string formatValue(double value, Unit unit, int decimals = -1)
{
    if (decimals < 0) {
        if (unit == Unit::Millimeter) value = std::round(value);
        decimals = decimalsFor(unit);
    }
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);

    std::string text(buffer);
    if (text.find('.') != std::string::npos) {
        while (!text.empty() && text.back() == '0') text.pop_back();
        if (!text.empty() && text.back() == '.') text.pop_back();
    }
    if (text.empty() || text == "-0") text = "0";
    return text;
}

/// Splits a typed length into its number and its explicit scale. A bare number
/// has no scale and is read in `current`.
bool splitUnit(const std::string& text, Unit current, double* numeric, double* scale,
               bool* explicitUnit)
{
    std::string body = lowered(trimmed(text));
    if (body.empty()) return false;

    *scale = unitInMeters(current);
    *explicitUnit = false;
    // Longest suffixes first: "mm" must win over "m", and "in" over "n".
    struct Suffix {
        const char* text;
        double meters;
    };
    const Suffix suffixes[] = {
        {"mm", kMetersPerMillimeter},
        {"cm", kMetersPerCentimeter},
        {"in", kMetersPerInch},
        {"ft", kMetersPerFoot},
        {"\"", kMetersPerInch},
        {"'", kMetersPerFoot},
        {"m", kMetersPerMeter},
    };

    for (const Suffix& suffix : suffixes) {
        if (!endsWith(body, suffix.text)) continue;
        body = trimmed(body.substr(0, body.size() - std::string(suffix.text).size()));
        if (body.empty()) return false;
        *scale = suffix.meters;
        *explicitUnit = true;
        break;
    }

    char* end = nullptr;
    const double value = std::strtod(body.c_str(), &end);
    if (end == body.c_str()) return false;
    while (*end != '\0' && std::isspace(static_cast<unsigned char>(*end))) ++end;
    if (*end != '\0') return false;

    *numeric = value;
    return true;
}

}  // namespace

double unitInMeters(Unit unit)
{
    switch (unit) {
        case Unit::Millimeter: return kMetersPerMillimeter;
        case Unit::Meter: return kMetersPerMeter;
        case Unit::Inch: return kMetersPerInch;
        case Unit::Centimeter: return kMetersPerCentimeter;
    }
    return kMetersPerMeter;
}

const char* unitSuffix(Unit unit)
{
    switch (unit) {
        case Unit::Millimeter: return "mm";
        case Unit::Meter: return "m";
        case Unit::Inch: return "in";
        case Unit::Centimeter: return "cm";
    }
    return "m";
}

const char* unitName(Unit unit)
{
    switch (unit) {
        case Unit::Millimeter: return "Millimeters";
        case Unit::Meter: return "Meters";
        case Unit::Inch: return "Inches";
        case Unit::Centimeter: return "Centimeters";
    }
    return "Meters";
}

std::string formatNumber(double meters, Unit unit, int decimals)
{
    return formatValue(meters / unitInMeters(unit), unit, decimals);
}

std::string formatLength(double meters, Unit unit, int decimals)
{
    return formatNumber(meters, unit, decimals) + " " + unitSuffix(unit);
}

std::string formatArea(double squareMetres, Unit unit)
{
    // One square metre is 1 / scale^2 square project units. Dividing by the
    // length scale instead read a 3 m2 face as 3,000,000,000 mm2, a thousand
    // times too large.
    const double scale = unitInMeters(unit);
    return formatValue(squareMetres / (scale * scale), unit) + " " + unitSuffix(unit) + "²";
}

bool parseLength(const std::string& text, Unit current, bool allowNegative, double* meters)
{
    double numeric = 0.0;
    double scale = 1.0;
    bool explicitUnit = false;
    if (!splitUnit(text, current, &numeric, &scale, &explicitUnit)) return false;

    const double value = numeric * scale;
    if (!std::isfinite(value)) return false;
    if (allowNegative ? value == 0.0 : value <= 0.0) return false;

    // Millimetres are the default project unit and intentionally have no
    // fractional input. Other explicit units remain available for import and
    // interoperability; they may resolve to a fractional millimetre value.
    if ((current == Unit::Millimeter && !explicitUnit) ||
        (explicitUnit && scale == kMetersPerMillimeter)) {
        const double millimetres = value / kMetersPerMillimeter;
        if (std::abs(millimetres - std::round(millimetres)) > 1e-9) return false;
    }

    if (meters) *meters = value;
    return true;
}

std::vector<std::string> splitMeasurement(const std::string& text)
{
    std::vector<std::string> tokens;
    std::string current;

    const auto flush = [&] {
        const std::string token = trimmed(current);
        if (!token.empty()) tokens.push_back(token);
        current.clear();
    };

    for (char c : text) {
        const bool separator = std::isspace(static_cast<unsigned char>(c)) || c == ',' ||
                               c == ';' || c == 'x' || c == 'X';
        if (separator)
            flush();
        else
            current.push_back(c);
    }
    flush();

    return tokens;
}

bool splitLengths(const std::string& text, Unit current, bool allowNegative,
                  std::vector<double>* meters)
{
    const std::vector<std::string> tokens = splitMeasurement(text);
    if (tokens.empty()) return false;

    std::vector<double> values;
    values.reserve(tokens.size());
    for (const std::string& token : tokens) {
        double value = 0.0;
        if (!parseLength(token, current, allowNegative, &value)) return false;
        values.push_back(value);
    }

    if (meters) *meters = values;
    return true;
}

}  // namespace wb
