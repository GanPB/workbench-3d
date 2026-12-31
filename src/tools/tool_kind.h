#pragma once

/// Which tool the viewport is running.
enum class ToolKind {
    None,
    Select,
    Move,
    Mate,
    Rotate,
    Scale,
    Eraser,
    Line,
    Rectangle,
    Circle,
    Polygon,
    Arc,
    PushPull,
    Offset,
    Fillet,
    Router,
    TapeMeasure,
    Protractor,
    Joint,
    Board,
    Paint,
    Text
};

/// Tool-directed key actions, mapped by the viewport from Qt key codes so the
/// tools stay UI-free.
enum class ToolKey {
    None,
    Alt,
    Shift,
    Tab,
    M,
    Left,
    Right,
    BracketLeft,
    BracketRight
};
