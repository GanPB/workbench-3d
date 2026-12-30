#include "units.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <numeric>

namespace wb {
namespace {

std::string trimmed(const std::string& text);

int gInchFraction = 16;

bool isDigits(const std::string& text)
{
    if (text.empty()) return false;
    for (char c : text)
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    return true;
}

/// Formats a bare inch value as a mixed number with `denominator` as the
/// fraction bottom, reducing the fraction and dropping an empty fraction.
std::string formatInchFractionValue(double value, int denominator)
{
    if (!std::isfinite(value)) return "0";
    const bool negative = value < 0.0;
    const double magnitude = std::abs(value);
    long long numerator = static_cast<long long>(std::llround(magnitude * denominator));
    const long long sign = negative && numerator != 0 ? -1 : 1;
    numerator = std::abs(numerator);
    const long long whole = numerator / denominator;
    long long remainder = numerator % denominator;
    if (remainder == 0)
        return std::to_string(sign * whole);
    const long long divisor = std::gcd(remainder, static_cast<long long>(denominator));
    remainder /= divisor;
    const long long bottom = denominator / divisor;
    std::string text;
    if (whole != 0) text += std::to_string(whole) + " ";
    text += std::to_string(remainder) + "/" + std::to_string(bottom);
    if (sign < 0) text.insert(text.begin(), '-');
    return text;
}

/// Reads an integer, decimal, simple fraction or mixed number. `fractional` is
/// true when the text used a/b form, so other units can reject it.
bool parseNumeric(const std::string& raw, double* numeric, bool* fractional)
{
    std::string body = trimmed(raw);
    if (body.empty()) return false;
    double sign = 1.0;
    if (body.front() == '-' || body.front() == '+') {
        if (body.front() == '-') sign = -1.0;
        body = trimmed(body.substr(1));
        // Only one leading sign is valid; "--5" and "+-5" are not numbers.
        if (body.empty() || body.front() == '-' || body.front() == '+') return false;
    }
    // A hyphen between whole and fraction ("5-1/2") is a separator, not a sign.
    for (std::size_t i = 1; i + 1 < body.size(); ++i) {
        if (body[i] == '-' && std::isdigit(static_cast<unsigned char>(body[i - 1])) &&
            std::isdigit(static_cast<unsigned char>(body[i + 1])))
            body[i] = ' ';
    }
    if (body.find('/') != std::string::npos) {
        const std::size_t slash = body.find('/');
        if (body.find('/', slash + 1) != std::string::npos) return false;
        const std::string numeratorText = trimmed(body.substr(0, slash));
        const std::string denominatorText = trimmed(body.substr(slash + 1));
        if (!isDigits(denominatorText)) return false;
        const long long denominator = std::strtoll(denominatorText.c_str(), nullptr, 10);
        if (denominator <= 0) return false;
        std::string left = numeratorText;
        for (char& c : left) {
            if (c == '\t' || c == '\n' || c == '\r') c = ' ';
        }
        std::vector<std::string> parts;
        std::string current;
        for (char c : left) {
            if (std::isspace(static_cast<unsigned char>(c))) {
                if (!current.empty()) parts.push_back(current);
                current.clear();
            } else {
                current.push_back(c);
            }
        }
        if (!current.empty()) parts.push_back(current);
        if (parts.empty() || parts.size() > 2) return false;
        for (const std::string& part : parts)
            if (!isDigits(part)) return false;
        const long long whole = parts.size() == 2 ? std::strtoll(parts[0].c_str(), nullptr, 10) : 0;
        const long long numerator =
            std::strtoll(parts.back().c_str(), nullptr, 10);
        *numeric = sign * (static_cast<double>(whole) +
                           static_cast<double>(numerator) / static_cast<double>(denominator));
        *fractional = true;
        return true;
    }
    char* end = nullptr;
    const double value = std::strtod(body.c_str(), &end);
    if (end == body.c_str()) return false;
    while (*end != '\0' && std::isspace(static_cast<unsigned char>(*end))) ++end;
    if (*end != '\0') return false;
    *numeric = sign * value;
    *fractional = false;
    return true;
}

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
               bool* explicitUnit, bool* fractional)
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

    return parseNumeric(body, numeric, fractional);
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

void setInchFraction(int denominator)
{
    if (denominator < 0 || denominator > 128) return;
    gInchFraction = denominator;
}

int inchFraction() { return gInchFraction; }

double roundToInchFraction(double meters, int denominator)
{
    if (denominator <= 0) return meters;
    const double step = kMetersPerInch / static_cast<double>(denominator);
    return std::round(meters / step) * step;
}

std::string formatNumber(double meters, Unit unit, int decimals)
{
    if (unit == Unit::Inch && decimals < 0 && gInchFraction > 0)
        return formatInchFractionValue(meters / kMetersPerInch, gInchFraction);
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

bool parseLength(const std::string& text, Unit current, bool allowNegative, double* meters,
                 bool roundInches)
{
    double numeric = 0.0;
    double scale = 1.0;
    bool explicitUnit = false;
    bool fractional = false;
    if (!splitUnit(text, current, &numeric, &scale, &explicitUnit, &fractional)) return false;
    // Fraction syntax (a/b) is inch input only; millimetre and metric values
    // keep their existing decimal rules.
    if (fractional && scale != kMetersPerInch) return false;

    double value = numeric * scale;
    if (!std::isfinite(value)) return false;
    if (roundInches && scale == kMetersPerInch && gInchFraction > 0)
        value = roundToInchFraction(value, gInchFraction);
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

const std::vector<double>& standardStockLengths()
{
    static const std::vector<double> sizes = {
        0.6, 0.9, 1.2, 1.22, 1.5, 1.8, 2.1, 2.4, 2.44, 2.7, 3.0, 3.6, 4.2, 4.8};
    return sizes;
}

double snapToNextStockLength(double meters)
{
    if (!(meters > 0.0) || !std::isfinite(meters) || meters < 0.3 - 1e-9) return meters;
    for (double size : standardStockLengths())
        if (size >= meters - 1e-9) return size;
    return meters;
}

std::vector<std::string> splitMeasurement(const std::string& text)
{
    std::vector<std::string> tokens;
    const auto isFraction = [](const std::string& word) {
        const std::size_t slash = word.find('/');
        if (slash == std::string::npos || slash == 0) return false;
        std::size_t end = slash + 1;
        while (end < word.size() && std::isdigit(static_cast<unsigned char>(word[end]))) ++end;
        if (end == slash + 1) return false;
        if (slash == 1 && end == word.size()) return true;
        // Also accept a fraction with an attached suffix such as 1/2\".
        for (std::size_t i = 0; i < slash; ++i)
            if (!std::isdigit(static_cast<unsigned char>(word[i]))) return false;
        if (end < word.size() && (word[end] == '"' || word[end] == '\'' ||
                                  std::isalpha(static_cast<unsigned char>(word[end]))))
            return true;
        return end == word.size();
    };
    const auto isUnitWord = [](const std::string& word) {
        return word == "mm" || word == "cm" || word == "in" || word == "m" || word == "ft" ||
               word == "\"" || word == "'";
    };

    // Hard separators end a token: commas, semicolons and x/X between dimensions.
    std::vector<std::string> chunks;
    std::string chunk;
    for (char c : text) {
        if (c == ',' || c == ';' || c == 'x' || c == 'X') {
            chunks.push_back(chunk);
            chunk.clear();
        } else {
            chunk.push_back(c);
        }
    }
    chunks.push_back(chunk);

    for (const std::string& rawChunk : chunks) {
        std::vector<std::string> words;
        std::string current;
        for (char c : rawChunk) {
            if (std::isspace(static_cast<unsigned char>(c))) {
                if (!current.empty()) words.push_back(current);
                current.clear();
            } else {
                current.push_back(c);
            }
        }
        if (!current.empty()) words.push_back(current);

        for (std::size_t i = 0; i < words.size();) {
            std::string token = words[i++];
            // A whole number followed by a fraction is one mixed number: 5 1/2".
            if (isDigits(token) && i < words.size() && isFraction(words[i]))
                token += " " + words[i++];
            // A unit word after a number may be joined with one space: 2 in,
            // 5 1/2 in. A bare unit word stays a token and parses as bad input.
            if (i < words.size() && isUnitWord(words[i]) &&
                (std::isdigit(static_cast<unsigned char>(token[0])) || token[0] == '-'))
                token += " " + words[i++];
            tokens.push_back(token);
        }
    }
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
