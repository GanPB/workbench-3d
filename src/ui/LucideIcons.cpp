// The path data below is copied from Lucide (https://lucide.dev), which is
// distributed under the ISC licence:
//
// Copyright (c) for portions of Lucide are held by Cole Bemis 2013-2022 as part
// of Feather (MIT). All other copyright (c) for Lucide are held by Lucide
// Contributors 2022.
//
// Permission to use, copy, modify, and/or distribute this software for any
// purpose with or without fee is hereby granted, provided that the above
// copyright notice and this permission notice appear in all copies.
//
// THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH
// REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY
// AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT,
// INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM
// LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR
// OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR
// PERFORMANCE OF THIS SOFTWARE.

#include "ui/LucideIcons.h"

#include <QPointF>

#include <algorithm>
#include <cctype>
#include <cmath>

namespace wb {
namespace {

constexpr double kPi = 3.14159265358979323846;

/// Reads numbers out of an SVG path's `d` attribute. Separators are spaces and
/// commas; a sign or a dot starts a new number, which is how Lucide writes
/// "1.4.6" and "5-5".
class PathReader {
public:
    explicit PathReader(const char* text) : cursor_(text) {}

    bool atEnd()
    {
        skipSeparators();
        return *cursor_ == '\0';
    }

    char letter()
    {
        skipSeparators();
        return *cursor_;
    }

    void skipLetter() { ++cursor_; }

    bool number(double* value)
    {
        skipSeparators();
        const char* begin = cursor_;
        bool negative = false;
        if (*cursor_ == '+' || *cursor_ == '-') {
            negative = *cursor_ == '-';
            ++cursor_;
        }

        double read = 0.0;
        bool any = false;
        while (std::isdigit(static_cast<unsigned char>(*cursor_))) {
            read = read * 10.0 + (*cursor_ - '0');
            ++cursor_;
            any = true;
        }
        if (*cursor_ == '.') {
            ++cursor_;
            double place = 0.1;
            while (std::isdigit(static_cast<unsigned char>(*cursor_))) {
                read += (*cursor_ - '0') * place;
                place /= 10.0;
                ++cursor_;
                any = true;
            }
        }
        if (!any) {
            cursor_ = begin;
            return false;
        }
        if (*cursor_ == 'e' || *cursor_ == 'E') {
            ++cursor_;
            bool negativeExponent = false;
            if (*cursor_ == '+' || *cursor_ == '-') {
                negativeExponent = *cursor_ == '-';
                ++cursor_;
            }
            int exponent = 0;
            while (std::isdigit(static_cast<unsigned char>(*cursor_))) {
                exponent = exponent * 10 + (*cursor_ - '0');
                ++cursor_;
            }
            read *= std::pow(10.0, negativeExponent ? -exponent : exponent);
        }

        *value = negative ? -read : read;
        return true;
    }

private:
    void skipSeparators()
    {
        while (*cursor_ != '\0' &&
               (std::isspace(static_cast<unsigned char>(*cursor_)) || *cursor_ == ','))
            ++cursor_;
    }

    const char* cursor_ = nullptr;
};

/// SVG's elliptical arc in endpoint form (`A`/`a`), sampled as short segments:
/// at the 20-24 logical pixels these icons are drawn at, a polyline through
/// twelve points a quarter turn is indistinguishable from the curve.
void appendArc(QPainterPath& path, const QPointF& from, double rx, double ry, double rotationDeg,
               bool largeArc, bool sweep, const QPointF& to)
{
    if (rx == 0.0 || ry == 0.0) {
        path.lineTo(to);
        return;
    }

    const double phi = rotationDeg * kPi / 180.0;
    const double cosPhi = std::cos(phi);
    const double sinPhi = std::sin(phi);
    const double dx = (from.x() - to.x()) / 2.0;
    const double dy = (from.y() - to.y()) / 2.0;
    const double x1 = cosPhi * dx + sinPhi * dy;
    const double y1 = -sinPhi * dx + cosPhi * dy;
    rx = std::abs(rx);
    ry = std::abs(ry);

    // The radii may be too small to span the two ends; SVG scales them up.
    const double lambda = (x1 * x1) / (rx * rx) + (y1 * y1) / (ry * ry);
    if (lambda > 1.0) {
        const double scale = std::sqrt(lambda);
        rx *= scale;
        ry *= scale;
    }

    const double rx2 = rx * rx;
    const double ry2 = ry * ry;
    const double numerator = std::max(0.0, rx2 * ry2 - rx2 * y1 * y1 - ry2 * x1 * x1);
    const double denominator = rx2 * y1 * y1 + ry2 * x1 * x1;
    const double factor = (largeArc == sweep ? -1.0 : 1.0) *
                          std::sqrt(denominator > 0.0 ? numerator / denominator : 0.0);
    const double cx1 = factor * (rx * y1 / ry);
    const double cy1 = factor * (-ry * x1 / rx);
    const double cx = cosPhi * cx1 - sinPhi * cy1 + (from.x() + to.x()) / 2.0;
    const double cy = sinPhi * cx1 + cosPhi * cy1 + (from.y() + to.y()) / 2.0;

    const double v1x = (x1 - cx1) / rx;
    const double v1y = (y1 - cy1) / ry;
    const double v2x = (-x1 - cx1) / rx;
    const double v2y = (-y1 - cy1) / ry;
    const double startAngle = std::atan2(v1y, v1x);
    double delta = std::atan2(v1x * v2y - v1y * v2x, v1x * v2x + v1y * v2y);
    if (!sweep && delta > 0.0) delta -= 2.0 * kPi;
    if (sweep && delta < 0.0) delta += 2.0 * kPi;

    const int steps = std::max(6, static_cast<int>(std::ceil(std::abs(delta) / (kPi / 12.0))));
    for (int i = 1; i <= steps; ++i) {
        const double t = startAngle + delta * static_cast<double>(i) / steps;
        const double ex = rx * std::cos(t);
        const double ey = ry * std::sin(t);
        path.lineTo(cx + cosPhi * ex - sinPhi * ey, cy + sinPhi * ex + cosPhi * ey);
    }
}

/// Appends one `d` attribute to `path`. Commands are followed without
/// separators, and extra coordinate pairs after a moveto are implicit line
/// segments, as SVG specifies.
void appendPathData(QPainterPath& path, const char* data)
{
    PathReader reader(data);
    QPointF current(0.0, 0.0);
    QPointF start(0.0, 0.0);
    QPointF lastControl(0.0, 0.0);
    bool hasControl = false;
    char command = '\0';

    while (!reader.atEnd()) {
        const char letter = reader.letter();
        if (std::isalpha(static_cast<unsigned char>(letter))) {
            command = letter;
            reader.skipLetter();
        } else if (command == 'M') {
            command = 'L';
        } else if (command == 'm') {
            command = 'l';
        } else if (command == 'Z' || command == 'z') {
            return;
        } else if (command == '\0') {
            return;
        }

        const bool relative = std::islower(static_cast<unsigned char>(command)) != 0;
        double a = 0.0, b = 0.0, c = 0.0, d = 0.0, e = 0.0, f = 0.0;

        switch (std::toupper(static_cast<unsigned char>(command))) {
            case 'M':
                if (!reader.number(&a) || !reader.number(&b)) return;
                current = relative ? current + QPointF(a, b) : QPointF(a, b);
                path.moveTo(current);
                start = current;
                hasControl = false;
                break;
            case 'L':
                if (!reader.number(&a) || !reader.number(&b)) return;
                current = relative ? current + QPointF(a, b) : QPointF(a, b);
                path.lineTo(current);
                hasControl = false;
                break;
            case 'H':
                if (!reader.number(&a)) return;
                current.setX(relative ? current.x() + a : a);
                path.lineTo(current);
                hasControl = false;
                break;
            case 'V':
                if (!reader.number(&a)) return;
                current.setY(relative ? current.y() + a : a);
                path.lineTo(current);
                hasControl = false;
                break;
            case 'C': {
                if (!reader.number(&a) || !reader.number(&b) || !reader.number(&c) ||
                    !reader.number(&d) || !reader.number(&e) || !reader.number(&f))
                    return;
                const QPointF c1 = relative ? current + QPointF(a, b) : QPointF(a, b);
                const QPointF c2 = relative ? current + QPointF(c, d) : QPointF(c, d);
                const QPointF end = relative ? current + QPointF(e, f) : QPointF(e, f);
                path.cubicTo(c1, c2, end);
                lastControl = c2;
                hasControl = true;
                current = end;
                break;
            }
            case 'S': {
                if (!reader.number(&a) || !reader.number(&b) || !reader.number(&c) ||
                    !reader.number(&d))
                    return;
                const QPointF c1 = hasControl ? current * 2.0 - lastControl : current;
                const QPointF c2 = relative ? current + QPointF(a, b) : QPointF(a, b);
                const QPointF end = relative ? current + QPointF(c, d) : QPointF(c, d);
                path.cubicTo(c1, c2, end);
                lastControl = c2;
                hasControl = true;
                current = end;
                break;
            }
            case 'Q': {
                if (!reader.number(&a) || !reader.number(&b) || !reader.number(&c) ||
                    !reader.number(&d))
                    return;
                const QPointF c1 = relative ? current + QPointF(a, b) : QPointF(a, b);
                const QPointF end = relative ? current + QPointF(c, d) : QPointF(c, d);
                path.quadTo(c1, end);
                lastControl = c1;
                hasControl = true;
                current = end;
                break;
            }
            case 'T': {
                if (!reader.number(&a) || !reader.number(&b)) return;
                const QPointF c1 = hasControl ? current * 2.0 - lastControl : current;
                current = relative ? current + QPointF(a, b) : QPointF(a, b);
                path.quadTo(c1, current);
                lastControl = c1;
                hasControl = true;
                break;
            }
            case 'A': {
                // rx ry x-axis-rotation large-arc-flag sweep-flag x y
                double rx = 0.0, ry = 0.0, rotation = 0.0, largeFlag = 0.0, sweepFlag = 0.0;
                double x = 0.0, y = 0.0;
                if (!reader.number(&rx) || !reader.number(&ry) || !reader.number(&rotation) ||
                    !reader.number(&largeFlag) || !reader.number(&sweepFlag) ||
                    !reader.number(&x) || !reader.number(&y))
                    return;
                const QPointF end = relative ? current + QPointF(x, y) : QPointF(x, y);
                appendArc(path, current, rx, ry, rotation, largeFlag != 0.0, sweepFlag != 0.0, end);
                current = end;
                hasControl = false;
                break;
            }
            case 'Z':
                path.closeSubpath();
                current = start;
                hasControl = false;
                break;
            default:
                return;
        }
    }
}

// Lucide 0.469.0 path data, verbatim from the icons of the same names.
const char* const kSaveData[] = {
    "M15.2 3a2 2 0 0 1 1.4.6l3.8 3.8a2 2 0 0 1 .6 1.4V19a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 "
    "0 0 1 2-2z",
    "M17 21v-7a1 1 0 0 0-1-1H8a1 1 0 0 0-1 1v7",
    "M7 3v4a1 1 0 0 0 1 1h7",
};
const char* const kSaveCheckData[] = {
    "M15.2 3a2 2 0 0 1 1.4.6l3.8 3.8a2 2 0 0 1 .6 1.4V19a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2z",
    "M17 21v-7a1 1 0 0 0-1-1H8a1 1 0 0 0-1 1v7",
    "M7 3v4a1 1 0 0 0 1 1h7",
    "m9 15 2 2 4-4",
};
const char* const kPencilData[] = {
    "M21.174 6.812a1 1 0 0 0-3.986-3.987L3.842 16.174a2 2 0 0 0-.5.83l-1.321 4.352a.5.5 0 0 0 "
    ".623.622l4.353-1.32a2 2 0 0 0 .83-.497z",
    "m15 5 4 4",
};
const char* const kUndoData[] = {
    "M9 14 4 9l5-5",
    "M4 9h10.5a5.5 5.5 0 0 1 5.5 5.5a5.5 5.5 0 0 1-5.5 5.5H11",
};
const char* const kRedoData[] = {
    "m15 14 5-5-5-5",
    "M20 9H9.5A5.5 5.5 0 0 0 4 14.5A5.5 5.5 0 0 0 9.5 20H13",
};
const char* const kScanData[] = {
    "M3 7V5a2 2 0 0 1 2-2h2",
    "M17 3h2a2 2 0 0 1 2 2v2",
    "M21 17v2a2 2 0 0 1-2 2h-2",
    "M7 21H5a2 2 0 0 1-2-2v-2",
};
const char* const kCameraData[] = {
    "M14.5 4h-5L7 7H4a2 2 0 0 0-2 2v9a2 2 0 0 0 2 2h16a2 2 0 0 0 2-2V9a2 2 0 "
    "0-2-2h-3l-2.5-3z",
    // `circle cx="12" cy="13" r="3"` from the same icon, written as two arcs.
    "M12 10a3 3 0 1 0 0 6 3 3 0 1 0 0-6",
};
const char* const kEyeData[] = {
    "M2.062 12.348a1 1 0 0 1 0-.696 10.75 10.75 0 0 1 19.876 0 1 1 0 0 1 0 .696 10.75 "
    "10.75 0 0 1-19.876 0",
    // `circle cx="12" cy="12" r="3"` from the same icon, written as two arcs.
    "M12 9a3 3 0 1 0 0 6 3 3 0 1 0 0-6",
};
const char* const kGlassesData[] = {
    // `circle cx="6" cy="15" r="4"` and `circle cx="18" cy="15" r="4"`,
    // each written as two arcs like the other circles.
    "M6 11a4 4 0 1 0 0 8 4 4 0 1 0 0-8",
    "M18 11a4 4 0 1 0 0 8 4 4 0 1 0 0-8",
    "M14 15a2 2 0 0 0-2-2 2 2 0 0 0-2 2",
    "M2.5 13 5 7c.7-1.3 1.4-2 3-2",
    "M21.5 13 19 7c-.7-1.3-1.5-2-3-2",
};
const char* const kHandData[] = {
    "M18 11V6a2 2 0 0 0-4 0v5",
    "M14 10V4a2 2 0 0 0-4 0v2",
    "M10 10.5V6a2 2 0 0 0-4 0v8",
    "M18 8a2 2 0 1 1 4 0v6a8 8 0 0 1-8 8h-2c-2.8 0-4.5-.86-5.99-2.34l-3.6-3.6a2 2 0 0 1 "
    "2.83-2.82L7 15",
};
const char* const kPersonStandingData[] = {
    // `circle cx="12" cy="5" r="1"` from the same icon, written as two arcs.
    "M12 4a1 1 0 1 0 0 2 1 1 0 1 0 0-2",
    "m9 20 3-6 3 6",
    "m6 8 6 2 6-2",
    "M12 10v4",
};

const char* const kMousePointerData[] = {
    "M4.037 4.688a.495.495 0 0 1 .651-.651l16 6.5a.5.5 0 0 1-.063.947l-6.124 1.58a2 2 0 0 "
    "0-1.438 1.435l-1.579 6.126a.5.5 0 0 1-.947.063z",
};
const char* const kEraserData[] = {
    "m7 21-4.3-4.3c-1-1-1-2.5 0-3.4l9.6-9.6c1-1 2.5-1 3.4 0l5.6 5.6c1 1 1 2.5 0 3.4L13 21",
    "M22 21H7",
    "m5 11 9 9",
};
const char* const kSlashData[] = {
    "M22 2 2 22",
};
// Lucide draws `square` as a rect and `circle` as a circle; the paths below are
// the same geometry.
const char* const kSquareData[] = {
    "M5 3h14a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2z",
};
const char* const kCircleData[] = {
    "M12 2a10 10 0 1 0 0 20 10 10 0 1 0 0-20",
};
const char* const kSplineData[] = {
    "M5 17A12 12 0 0 1 17 5",
};
const char* const kHexagonData[] = {
    "M21 16V8a2 2 0 0 0-1-1.73l-7-4a2 2 0 0 0-2 0l-7 4A2 2 0 0 0 3 8v8a2 2 0 0 0 1 1.73l7 "
    "4a2 2 0 0 0 2 0l7-4A2 2 0 0 0 21 16z",
};
const char* const kArrowUpFromLineData[] = {
    "m18 9-6-6-6 6",
    "M12 3v14",
    "M5 21h14",
};
const char* const kMoveData[] = {
    "M12 2v20",
    "m15 19-3 3-3-3",
    "m19 9 3 3-3 3",
    "M2 12h20",
    "m5 9-3 3 3 3",
    "m9 5 3-3 3 3",
};
const char* const kOrbitData[] = {
    "M12 9a3 3 0 1 0 0 6 3 3 0 1 0 0-6",
    "M19 3a2 2 0 1 0 0 4 2 2 0 1 0 0-4",
    "M5 17a2 2 0 1 0 0 4 2 2 0 1 0 0-4",
    "M10.4 21.9a10 10 0 0 0 9.941-15.416",
    "M13.5 2.1a10 10 0 0 0-9.841 15.416",
};
const char* const kRotateCwData[] = {
    "M21 12a9 9 0 1 1-9-9c2.52 0 4.93 1 6.74 2.74L21 8",
    "M21 3v5h-5",
};
const char* const kScalingData[] = {
    "M12 3H5a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h14a2 2 0 0 0 2-2v-7",
    "M14 15H9v-5",
    "M16 3h5v5",
    "M21 3 9 15",
};
const char* const kRulerData[] = {
    "M21.3 15.3a2.4 2.4 0 0 1 0 3.4l-2.6 2.6a2.4 2.4 0 0 1-3.4 0L2.7 8.7a2.41 2.41 0 0 1 "
    "0-3.4l2.6-2.6a2.41 2.41 0 0 1 3.4 0Z",
    "m14.5 12.5 2-2",
    "m11.5 9.5 2-2",
    "m8.5 6.5 2-2",
    "m17.5 15.5 2-2",
};
// Lucide 0.469.0 has no protractor icon, so this one is drawn here in the same
// 24 x 24 stroked style: a half disc on its straight edge, with a needle.
const char* const kProtractorData[] = {
    "M3 17a9 9 0 0 1 18 0",
    "M3 17h18",
    "m12 17 5-8",
};
// A board with a rebate cut along its top edge: the joint tool's preset cut.
const char* const kJointData[] = {
    "M3 6h6v4h6V6h6v12H3z",
};
// `copy` is a rect plus one path in Lucide; the rect is written as a path here.
const char* const kBoardData[] = {
    "M3 8l9-4 9 4v8l-9 4-9-4z",
    "M3 8l9 4 9-4",
    "M12 12v8",
};
const char* const kRouterData[] = {
    "M3 6h18",
    "M9 6v7h6V6",
    "M12 6V3",
    "M9 13h6v5H9z",
};
const char* const kCopyData[] = {
    "M10 8h10a2 2 0 0 1 2 2v10a2 2 0 0 1-2 2H10a2 2 0 0 1-2-2V10a2 2 0 0 1 2-2z",
    "M4 16c-1.1 0-2-.9-2-2V4c0-1.1.9-2 2-2h10c1.1 0 2 .9 2 2",
};
const char* const kCornerDownRightData[] = {
    "M4 4v7a4 4 0 0 0 4 4h12",
};
// `type` is a polyline and two lines in Lucide, written as paths here.
const char* const kTypeData[] = {
    "M4 7V4h16v3",
    "M9 20h6",
    "M12 4v20",
};

// The router bits, drawn here in the same 24 x 24 stroked style and not taken
// from Lucide. Each is the bit upright in side view: the shank at the top, the
// cutter silhouette below it (the radius at each depth is the kernel's
// routerProfile() across-value plus the guide radius), and the bearing as a
// small rounded guide under the cutter on the bits that ride one. The four
// curved profiles (round-over, cove, Roman ogee, the wavy Double Roman) are the
// sampled profile curves; the rest are straight edges.
const char* const kBitRoundOverData[] = {
    "M10 4a2 2 0 0 1 4 0V8H20A5 9.5 0 0 0 15 17.5V20.3a1.2 1.2 0 0 1-1.2 1.2H10.2a1.2 1.2 0 0 "
    "1-1.2-1.2V17.5H9A5 9.5 0 0 0 4 8H10Z",
};
const char* const kBitChamferData[] = {
    "M10 4a2 2 0 0 1 4 0V8H20L15 17.5V20.3a1.2 1.2 0 0 1-1.2 1.2H10.2a1.2 1.2 0 0 1-1.2-1.2V17.5H9L4 8H10Z",
};
const char* const kBitRabbetData[] = {
    "M10 4a2 2 0 0 1 4 0V8H20V17.5H15V20.3a1.2 1.2 0 0 1-1.2 1.2H10.2a1.2 1.2 0 0 1-1.2-1.2V17.5H4V8H10Z",
};
const char* const kBitDovetailData[] = {
    "M10 4a2 2 0 0 1 4 0V8L20 21.5H4L10 8Z",
};
const char* const kBitRoundNoseData[] = {
    "M10 4a2 2 0 0 1 4 0V8H18V12A6 6 0 0 1 6 12V8H10Z",
};
const char* const kBitVGrooveData[] = {
    "M10 4a2 2 0 0 1 4 0V9.5H20L12 21.5L4 9.5H10Z",
};
const char* const kBitCoveData[] = {
    "M10 4a2 2 0 0 1 4 0V8H20A5.5 13.5 0 0 1 14.5 21.5H9.5A5.5 13.5 0 0 1 4 8H10Z",
};
const char* const kBitStraightData[] = {
    "M10 4a2 2 0 0 1 4 0V8H18.5V21.5H5.5V8H10Z",
};
const char* const kBitRomanOgeeData[] = {
    "M10 4a2 2 0 0 1 4 0V8H20A2.5 4.75 0 0 1 17.5 12.75A2.5 4.75 0 0 0 15 17.5V20.3a1.2 1.2 0 0 1-1.2 "
    "1.2H10.2a1.2 1.2 0 0 1-1.2-1.2V17.5A2.5 4.75 0 0 0 6.5 12.75A2.5 4.75 0 0 1 4 8H10Z",
};
const char* const kBitDoubleRomanData[] = {
    "M10 4a2 2 0 0 1 4 0V8H20L19.56 9 18.5 9.99 17.44 10.99 17 11.99 17.19 12.61 17.65 13.23 18.11 13.84 "
    "18.3 14.46 17.82 15.22 16.65 15.98 15.48 16.74 15 17.5V20.3a1.2 1.2 0 0 1-1.2 1.2H10.2a1.2 1.2 0 0 1-1.2-1.2V17.5"
    "L8.52 16.74 7.35 15.98 6.18 15.22 5.7 14.46 5.89 13.84 6.35 13.23 6.81 12.61 7 11.99 6.56 10.99 5.5 9.99 4.44 9 4 8H10Z",
};
const char* const kBitMortiseData[] = {
    "M10 4a2 2 0 0 1 4 0V8H16.5V21.5H7.5V8H10Z",
    "M8.5 11.5 16 14.2",
    "M8.5 15.6 16 18.3",
};

}  // namespace

QPainterPath lucidePath(LucideGlyph glyph)
{
    const char* const* data = kSaveData;
    int count = static_cast<int>(sizeof(kSaveData) / sizeof(kSaveData[0]));
    switch (glyph) {
        case LucideGlyph::Save:
            break;
        case LucideGlyph::SaveCheck:
            data = kSaveCheckData;
            count = static_cast<int>(sizeof(kSaveCheckData) / sizeof(kSaveCheckData[0]));
            break;
        case LucideGlyph::Pencil:
            data = kPencilData;
            count = static_cast<int>(sizeof(kPencilData) / sizeof(kPencilData[0]));
            break;
        case LucideGlyph::Undo:
            data = kUndoData;
            count = static_cast<int>(sizeof(kUndoData) / sizeof(kUndoData[0]));
            break;
        case LucideGlyph::Redo:
            data = kRedoData;
            count = static_cast<int>(sizeof(kRedoData) / sizeof(kRedoData[0]));
            break;
        case LucideGlyph::Scan:
            data = kScanData;
            count = static_cast<int>(sizeof(kScanData) / sizeof(kScanData[0]));
            break;
        case LucideGlyph::Camera:
            data = kCameraData;
            count = static_cast<int>(sizeof(kCameraData) / sizeof(kCameraData[0]));
            break;
        case LucideGlyph::Eye:
            data = kEyeData;
            count = static_cast<int>(sizeof(kEyeData) / sizeof(kEyeData[0]));
            break;
        case LucideGlyph::Glasses:
            data = kGlassesData;
            count = static_cast<int>(sizeof(kGlassesData) / sizeof(kGlassesData[0]));
            break;
        case LucideGlyph::Hand:
            data = kHandData;
            count = static_cast<int>(sizeof(kHandData) / sizeof(kHandData[0]));
            break;
        case LucideGlyph::PersonStanding:
            data = kPersonStandingData;
            count = static_cast<int>(sizeof(kPersonStandingData) /
                                     sizeof(kPersonStandingData[0]));
            break;
        case LucideGlyph::MousePointer:
            data = kMousePointerData;
            count = static_cast<int>(sizeof(kMousePointerData) / sizeof(kMousePointerData[0]));
            break;
        case LucideGlyph::Eraser:
            data = kEraserData;
            count = static_cast<int>(sizeof(kEraserData) / sizeof(kEraserData[0]));
            break;
        case LucideGlyph::Slash:
            data = kSlashData;
            count = static_cast<int>(sizeof(kSlashData) / sizeof(kSlashData[0]));
            break;
        case LucideGlyph::Square:
            data = kSquareData;
            count = static_cast<int>(sizeof(kSquareData) / sizeof(kSquareData[0]));
            break;
        case LucideGlyph::Circle:
            data = kCircleData;
            count = static_cast<int>(sizeof(kCircleData) / sizeof(kCircleData[0]));
            break;
        case LucideGlyph::Spline:
            data = kSplineData;
            count = static_cast<int>(sizeof(kSplineData) / sizeof(kSplineData[0]));
            break;
        case LucideGlyph::Hexagon:
            data = kHexagonData;
            count = static_cast<int>(sizeof(kHexagonData) / sizeof(kHexagonData[0]));
            break;
        case LucideGlyph::ArrowUpFromLine:
            data = kArrowUpFromLineData;
            count = static_cast<int>(sizeof(kArrowUpFromLineData) / sizeof(kArrowUpFromLineData[0]));
            break;
        case LucideGlyph::Move:
            data = kMoveData;
            count = static_cast<int>(sizeof(kMoveData) / sizeof(kMoveData[0]));
            break;
        case LucideGlyph::Orbit:
            data = kOrbitData;
            count = static_cast<int>(sizeof(kOrbitData) / sizeof(kOrbitData[0]));
            break;
        case LucideGlyph::RotateCw:
            data = kRotateCwData;
            count = static_cast<int>(sizeof(kRotateCwData) / sizeof(kRotateCwData[0]));
            break;
        case LucideGlyph::Scaling:
            data = kScalingData;
            count = static_cast<int>(sizeof(kScalingData) / sizeof(kScalingData[0]));
            break;
        case LucideGlyph::Ruler:
            data = kRulerData;
            count = static_cast<int>(sizeof(kRulerData) / sizeof(kRulerData[0]));
            break;
        case LucideGlyph::Protractor:
            data = kProtractorData;
            count = static_cast<int>(sizeof(kProtractorData) / sizeof(kProtractorData[0]));
            break;
        case LucideGlyph::Joint:
            data = kJointData;
            count = static_cast<int>(sizeof(kJointData) / sizeof(kJointData[0]));
            break;
        case LucideGlyph::Board:
            data = kBoardData;
            count = static_cast<int>(sizeof(kBoardData) / sizeof(kBoardData[0]));
            break;
        case LucideGlyph::Router:
            data = kRouterData;
            count = static_cast<int>(sizeof(kRouterData) / sizeof(kRouterData[0]));
            break;
        case LucideGlyph::Copy:
            data = kCopyData;
            count = static_cast<int>(sizeof(kCopyData) / sizeof(kCopyData[0]));
            break;
        case LucideGlyph::CornerDownRight:
            data = kCornerDownRightData;
            count = static_cast<int>(sizeof(kCornerDownRightData) / sizeof(kCornerDownRightData[0]));
            break;
        case LucideGlyph::Type:
            data = kTypeData;
            count = static_cast<int>(sizeof(kTypeData) / sizeof(kTypeData[0]));
            break;
        case LucideGlyph::RouterBitRoundOver:
            data = kBitRoundOverData;
            count = static_cast<int>(sizeof(kBitRoundOverData) / sizeof(kBitRoundOverData[0]));
            break;
        case LucideGlyph::RouterBitChamfer:
            data = kBitChamferData;
            count = static_cast<int>(sizeof(kBitChamferData) / sizeof(kBitChamferData[0]));
            break;
        case LucideGlyph::RouterBitRabbet:
            data = kBitRabbetData;
            count = static_cast<int>(sizeof(kBitRabbetData) / sizeof(kBitRabbetData[0]));
            break;
        case LucideGlyph::RouterBitDovetail:
            data = kBitDovetailData;
            count = static_cast<int>(sizeof(kBitDovetailData) / sizeof(kBitDovetailData[0]));
            break;
        case LucideGlyph::RouterBitRoundNose:
            data = kBitRoundNoseData;
            count = static_cast<int>(sizeof(kBitRoundNoseData) / sizeof(kBitRoundNoseData[0]));
            break;
        case LucideGlyph::RouterBitVGroove:
            data = kBitVGrooveData;
            count = static_cast<int>(sizeof(kBitVGrooveData) / sizeof(kBitVGrooveData[0]));
            break;
        case LucideGlyph::RouterBitCove:
            data = kBitCoveData;
            count = static_cast<int>(sizeof(kBitCoveData) / sizeof(kBitCoveData[0]));
            break;
        case LucideGlyph::RouterBitStraight:
            data = kBitStraightData;
            count = static_cast<int>(sizeof(kBitStraightData) / sizeof(kBitStraightData[0]));
            break;
        case LucideGlyph::RouterBitRomanOgee:
            data = kBitRomanOgeeData;
            count = static_cast<int>(sizeof(kBitRomanOgeeData) / sizeof(kBitRomanOgeeData[0]));
            break;
        case LucideGlyph::RouterBitDoubleRoman:
            data = kBitDoubleRomanData;
            count = static_cast<int>(sizeof(kBitDoubleRomanData) / sizeof(kBitDoubleRomanData[0]));
            break;
        case LucideGlyph::RouterBitMortise:
            data = kBitMortiseData;
            count = static_cast<int>(sizeof(kBitMortiseData) / sizeof(kBitMortiseData[0]));
            break;
    }

    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    for (int i = 0; i < count; ++i) appendPathData(path, data[i]);
    return path;
}

}  // namespace wb
