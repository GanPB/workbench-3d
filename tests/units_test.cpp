// Unit handling: typed lengths become metres, metre values become readable
// numbers in the active unit. No Qt, no window.

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "units/units.h"

namespace {

int g_failures = 0;

void checkFailed(const std::string& what, const char* file, int line)
{
    std::printf("units_test: FAIL - %s (%s:%d)\n", what.c_str(), file, line);
    ++g_failures;
}
#define check(condition, what) do { if (!(condition)) checkFailed((what), __FILE__, __LINE__); } while (0)

bool near(double a, double b, double epsilon = 1e-12) { return std::abs(a - b) <= epsilon; }

void expectParses(const char* text, wb::Unit unit, double expectedMeters)
{
    double meters = -1.0;
    const bool ok = wb::parseLength(text, unit, false, &meters);
    check(ok, std::string("parses \"") + text + "\"");
    if (ok) check(near(meters, expectedMeters, 1e-9), std::string("\"") + text + "\" is " +
                             std::to_string(expectedMeters) + " m, got " +
                             std::to_string(meters));
}

void expectRejects(const char* text, wb::Unit unit, bool allowNegative = false)
{
    double meters = 0.0;
    check(!wb::parseLength(text, unit, allowNegative, &meters),
          std::string("rejects \"") + text + "\"");
}

}  // namespace

int main()
{
    // --- Bare numbers follow the project unit ------------------------------
    expectParses("20", wb::Unit::Millimeter, 0.02);
    expectRejects("20.5", wb::Unit::Millimeter);
    expectParses("20.0", wb::Unit::Millimeter, 0.02);
    expectParses("20", wb::Unit::Meter, 20.0);
    expectParses("2", wb::Unit::Inch, 0.0508);
    expectParses("  20  ", wb::Unit::Millimeter, 0.02);

    // --- An explicit suffix always wins ------------------------------------
    expectParses("20mm", wb::Unit::Meter, 0.02);
    expectRejects("20.5mm", wb::Unit::Meter);
    expectParses("2m", wb::Unit::Millimeter, 2.0);
    expectParses("2.5cm", wb::Unit::Millimeter, 0.025);
    expectParses("3in", wb::Unit::Millimeter, 0.0762);
    expectParses("3\"", wb::Unit::Meter, 0.0762);
    expectParses("1ft", wb::Unit::Millimeter, 0.3048);
    expectParses("6'", wb::Unit::Meter, 1.8288);
    expectParses("2 m", wb::Unit::Millimeter, 2.0);
    expectParses("20 mm", wb::Unit::Inch, 0.02);

    // --- Fractional inches -------------------------------------------------
    // Fractions are inch input only and round to the selected inch fraction.
    wb::setInchFraction(16);
    expectParses("5 1/2\"", wb::Unit::Millimeter, 5.5 * wb::kMetersPerInch);
    expectParses("5-1/2\"", wb::Unit::Millimeter, 5.5 * wb::kMetersPerInch);
    expectParses("1/2\"", wb::Unit::Meter, 0.5 * wb::kMetersPerInch);
    expectParses("5 1/2", wb::Unit::Inch, 5.5 * wb::kMetersPerInch);
    expectParses("5 1/2 in", wb::Unit::Millimeter, 5.5 * wb::kMetersPerInch);
    expectRejects("5 1/2 mm", wb::Unit::Inch);
    expectRejects("1/0\"", wb::Unit::Inch);
    {
        double meters = 0.0;
        wb::setInchFraction(16);
        check(wb::parseLength("5.54\"", wb::Unit::Inch, false, &meters) &&
                  near(meters, (5.0 + 9.0 / 16.0) * wb::kMetersPerInch, 1e-9),
              "5.54 in rounds to 1/16 in");
        check(wb::parseLength("5.54\"", wb::Unit::Inch, false, &meters, false) &&
                  near(meters, 5.54 * wb::kMetersPerInch, 1e-9),
              "exact inch parsing leaves 5.54 in unrounded");
        expectRejects("--5", wb::Unit::Meter);
        wb::setInchFraction(32);
        check(wb::parseLength("5.54\"", wb::Unit::Inch, false, &meters) &&
                  near(meters, (5.0 + 17.0 / 32.0) * wb::kMetersPerInch, 1e-9),
              "5.54 in rounds to 1/32 in");
        wb::setInchFraction(16);
        std::vector<double> fractions;
        check(wb::splitLengths("5 1/2\", 3 1/4\"", wb::Unit::Inch, false, &fractions) &&
                  fractions.size() == 2 &&
                  near(fractions[0], 5.5 * wb::kMetersPerInch, 1e-9) &&
                  near(fractions[1], 3.25 * wb::kMetersPerInch, 1e-9),
              "two mixed inch numbers split into two dimensions");
    }

    // --- Garbage and zero are refused --------------------------------------
    expectRejects("", wb::Unit::Millimeter);
    expectRejects("   ", wb::Unit::Millimeter);
    expectRejects("abc", wb::Unit::Millimeter);
    expectRejects("20mmx", wb::Unit::Millimeter);
    expectRejects("mm", wb::Unit::Millimeter);
    expectRejects("0", wb::Unit::Millimeter);
    expectRejects("0mm", wb::Unit::Meter);
    expectRejects("-5", wb::Unit::Millimeter);
    expectRejects("1e999", wb::Unit::Millimeter);

    // Push/pull can go the other way.
    {
        double meters = 0.0;
        check(wb::parseLength("-5", wb::Unit::Millimeter, true, &meters),
              "negative lengths are accepted when allowed");
        check(near(meters, -0.005), "negative length keeps its sign and its unit");
    }

    // --- The measurements box: several dimensions in one entry -------------
    // This is the rectangle path: click a corner, type "20,20".
    {
        std::vector<double> values;
        check(wb::splitLengths("20,20", wb::Unit::Millimeter, false, &values),
              "\"20,20\" gives two dimensions");
        check(values.size() == 2 && near(values[0], 0.02) && near(values[1], 0.02),
              "\"20,20\" in millimetres is 20 mm by 20 mm");

        check(wb::splitLengths("20 x 30", wb::Unit::Millimeter, false, &values),
              "a spaced x separates dimensions");
        check(values.size() == 2 && near(values[0], 0.02) && near(values[1], 0.03),
              "\"20 x 30\" keeps both dimensions");

        check(wb::splitLengths("20, 30", wb::Unit::Millimeter, false, &values) &&
                  values.size() == 2,
              "a comma and a space are one separator");
        check(wb::splitLengths("2m,300mm", wb::Unit::Inch, false, &values) &&
                  near(values[0], 2.0) && near(values[1], 0.3),
              "each dimension may carry its own suffix");
        check(wb::splitLengths("20", wb::Unit::Millimeter, false, &values) &&
                  values.size() == 1,
              "a single number is a single dimension");

        std::vector<double> untouched{9.0};
        check(!wb::splitLengths("20,abc", wb::Unit::Millimeter, false, &untouched),
              "one bad dimension rejects the whole entry");
        check(untouched.size() == 1 && near(untouched[0], 9.0),
              "a rejected entry changes nothing");
        check(!wb::splitLengths("", wb::Unit::Millimeter, false, &untouched),
              "an empty entry is rejected");
        check(!wb::splitLengths(" , ", wb::Unit::Millimeter, false, &untouched),
              "separators alone are rejected");

        check(wb::splitMeasurement("20,30").size() == 2, "\"20,30\" splits into two tokens");
    }

    // --- Formatting --------------------------------------------------------
    double parsed = 0.0;
    check(wb::formatLength(0.02, wb::Unit::Millimeter) == "20 mm", "20 mm reads back as \"20 mm\"");
    check(wb::formatLength(0.0205, wb::Unit::Millimeter) == "21 mm",
          "millimetre readouts are whole numbers");
    check(wb::formatLength(0.02, wb::Unit::Meter) == "0.02 m", "2 cm reads as \"0.02 m\"");
    check(wb::formatLength(0.025, wb::Unit::Centimeter) == "2.5 cm",
          "25 mm reads as \"2.5 cm\"");
    check(wb::parseLength("2.5", wb::Unit::Centimeter, false, &parsed) &&
              std::abs(parsed - 0.025) < 1e-12,
          "2.5 typed in centimetres is 25 mm");
    check(wb::formatLength(0.0254, wb::Unit::Inch) == "1 in", "25.4 mm reads as \"1 in\"");
    wb::setInchFraction(16);
    check(wb::formatLength(5.5 * wb::kMetersPerInch, wb::Unit::Inch) == "5 1/2 in",
          "5.5 inches reads as a mixed fraction, got \"" +
              wb::formatLength(5.5 * wb::kMetersPerInch, wb::Unit::Inch) + "\"");
    check(wb::formatLength(0.5 * wb::kMetersPerInch, wb::Unit::Inch) == "1/2 in",
          "half an inch reads as 1/2 in");
    check(wb::formatLength(5.54 * wb::kMetersPerInch, wb::Unit::Inch) == "5 9/16 in",
          "5.54 inches rounds to the nearest 1/16 in, got \"" +
              wb::formatLength(5.54 * wb::kMetersPerInch, wb::Unit::Inch) + "\"");
    wb::setInchFraction(32);
    check(wb::formatLength(5.54 * wb::kMetersPerInch, wb::Unit::Inch) == "5 17/32 in",
          "5.54 inches rounds to the nearest 1/32 in, got \"" +
              wb::formatLength(5.54 * wb::kMetersPerInch, wb::Unit::Inch) + "\"");
    wb::setInchFraction(0);
    check(wb::formatLength(5.54 * wb::kMetersPerInch, wb::Unit::Inch) == "5.54 in",
          "decimal inches stay decimal when fractions are off");
    wb::setInchFraction(16);
    check(wb::formatLength(0.0, wb::Unit::Millimeter) == "0 mm", "zero formats cleanly");
    check(wb::formatLength(0.0023, wb::Unit::Millimeter, 1) == "2.3 mm",
          "a kerf keeps its decimal millimetre");
    check(wb::formatLength(0.0032, wb::Unit::Millimeter) == "3 mm",
          "the default millimetre readout still rounds to whole millimetres");
    check(wb::formatLength(0.0023, wb::Unit::Inch, 4) == "0.0906 in",
          "a kerf in inches keeps enough decimals, got \"" +
              wb::formatLength(0.0023, wb::Unit::Inch, 4) + "\"");
    check(wb::formatLength(-0.005, wb::Unit::Millimeter) == "-5 mm",
          "negative values keep their sign");

    // Areas use the square of the length scale: a 2 m by 1.5 m face is 3 m²,
    // which is 3,000,000 mm², not 3,000,000,000.
    check(wb::formatArea(3.0, wb::Unit::Millimeter) == "3000000 mm²",
          "3 m² reads as \"3000000 mm²\", got \"" + wb::formatArea(3.0, wb::Unit::Millimeter) +
              "\"");
    check(wb::formatArea(3.0, wb::Unit::Meter) == "3 m²", "3 m² reads in metres");
    check(wb::formatArea(1.0, wb::Unit::Inch) == "1550.003 in²",
          "one square metre reads back in square inches, got \"" +
              wb::formatArea(1.0, wb::Unit::Inch) + "\"");

    // --- Standard stock-length snapping ------------------------------------
    check(wb::snapToNextStockLength(0.2) == 0.2,
          "a length below 300 mm is not snapped to a stock size");
    check(near(wb::snapToNextStockLength(1.0), 1.2), "1 m snaps up to the 1.2 m stock");
    check(near(wb::snapToNextStockLength(2.41), 2.44),
          "2.41 m snaps up to the 2440 mm sheet size");
    check(near(wb::snapToNextStockLength(5.0), 5.0),
          "a length above the largest stock size stays as typed");

    // Round trip: whatever we display must parse back to the same length.
    wb::setInchFraction(16);
    for (double meters : {0.0005, 0.02, 0.1234, 1.5, 12.7}) {
        for (wb::Unit unit : {wb::Unit::Millimeter, wb::Unit::Centimeter, wb::Unit::Meter,
                               wb::Unit::Inch}) {
            const std::string text = wb::formatLength(meters, unit);
            // A value below half the chosen inch fraction reads as zero, which
            // is not a valid length to parse back.
            if (unit == wb::Unit::Inch && text == "0 in") continue;
            double back = 0.0;
            const bool ok = wb::parseLength(text, unit, false, &back);
            check(ok, "displayed value parses back: " + text);
            // Millimetres display at whole-unit precision, inches at the chosen
            // fraction, and other units to a thousandth of a unit.
            const double tolerance =
                (unit == wb::Unit::Millimeter
                     ? 0.5
                     : unit == wb::Unit::Inch ? 0.5 / wb::inchFraction() : 0.001) *
                wb::unitInMeters(unit);
            if (ok)
                check(std::abs(back - meters) <= tolerance + 1e-12,
                      "round trip differs only by display rounding: " + text);
        }
    }
    wb::setInchFraction(16);

    std::printf("units_test: %s\n", g_failures == 0 ? "PASS" : "FAIL");
    return g_failures == 0 ? 0 : 1;
}
