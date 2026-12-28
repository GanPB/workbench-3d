#pragma once

#include <QPainterPath>

namespace wb {

/// The Lucide glyphs the program draws: the command bar's, then the tool
/// palette's. Lucide (https://lucide.dev) is ISC-licensed; the path data in
/// LucideIcons.cpp is copied from the lucide-static 0.469.0 icons of the same
/// names, except the four that Lucide draws with SVG primitives rather than a
/// path — circle, square, type and copy — whose equivalent path data is written
/// out there from the same geometry.
enum class LucideGlyph {
    // The command bar.
    Save,
    SaveCheck,
    Pencil,
    Undo,
    Redo,
    Scan,
    Camera,
    Eye,
    Glasses,
    Hand,
    Orbit,
    PersonStanding,
    // The tool palette.
    MousePointer,
    Eraser,
    Slash,
    Square,
    Circle,
    Spline,
    Hexagon,
    ArrowUpFromLine,
    Move,
    RotateCw,
    Scaling,
    Ruler,
    Protractor,
    Joint,
    Board,
    Router,
    Copy,
    CornerDownRight,
    Type,
    // The router bits. Drawn here, not from Lucide: each is the bit in side
    // view, built from the cutter cross-section the kernel's routerProfile()
    // cuts, with the guide bearing drawn where the bit has one.
    RouterBitRoundOver,
    RouterBitChamfer,
    RouterBitRabbet,
    RouterBitDovetail,
    RouterBitRoundNose,
    RouterBitVGroove,
    RouterBitCove,
    RouterBitStraight,
    RouterBitRomanOgee,
    RouterBitDoubleRoman,
    RouterBitMortise,
};

/// The glyph as a painter path in Lucide's own 24 x 24 coordinate system. A
/// Lucide icon is a stroked outline with no fill: draw it with a 2-wide
/// round-capped pen and Qt::NoBrush.
QPainterPath lucidePath(LucideGlyph glyph);

}  // namespace wb
