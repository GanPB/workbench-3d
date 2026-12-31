#include "AppStyle.h"

#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QGuiApplication>
#include <QImage>
#include <QListView>
#include <QPair>
#include <QPixmap>
#include <QString>
#include <QStyleHints>
#include <QVector>

#include <algorithm>
#include <initializer_list>

namespace {

/// One table per theme. The light colours are the ones the panels and the
/// stylesheet already used: #273449 ink, #526176 muted text, #d7dfea borders and
/// the tool palette's blue #3a60a8. The dark table is the same roles moved onto
/// a slate blue-grey, with the accent lightened so it still reads as blue against
/// its own surface.
UiColors lightColors()
{
    UiColors c;
    c.window = QColor(238, 241, 246);
    c.panel = QColor(247, 249, 252);
    c.panelBorder = QColor(185, 197, 213);
    c.surface = QColor(255, 255, 255);
    c.barSurface = QColor(255, 255, 255);
    c.ink = QColor(39, 52, 73);
    c.muted = QColor(82, 97, 118);
    c.hint = QColor(122, 135, 152);
    c.faint = QColor(154, 167, 184);
    c.border = QColor(215, 223, 234);
    c.softBorder = QColor(230, 236, 244);
    c.hover = QColor(220, 230, 245);
    // The tool card is drawn over the drawing, so its hover needs more lift than
    // the quiet hover a menu item uses to be seen at all.
    c.hoverStrong = QColor(229, 237, 250);
    c.pressed = QColor(207, 220, 239);
    // A chosen tool has to stay readable while the pointer is elsewhere, so it
    // sits a step above the pressed shade rather than on it.
    c.selected = QColor(219, 230, 247);
    c.accent = QColor(58, 96, 168);
    c.accentText = QColor(255, 255, 255);
    c.accentHover = QColor(52, 89, 146);
    c.accentPressed = QColor(46, 79, 131);
    c.control = QColor(238, 243, 251);
    c.controlText = QColor(43, 58, 81);
    c.icon = QColor(52, 58, 70);
    c.disabledSurface = QColor(242, 245, 250);
    c.selectionFill = QColor(184, 205, 236);
    c.selectionText = QColor(28, 37, 52);
    c.scrollHandle = QColor(200, 211, 226);
    c.scrollHandleHover = QColor(174, 189, 209);
    c.tooltipSurface = QColor(39, 52, 73);
    c.tooltipText = QColor(255, 255, 255);
    c.warning = QColor(198, 40, 40);
    // An affirmative action carries the same green in every light palette so
    // Yes reads as positive beside the warning red rather than borrowing the
    // palette's accent for an unrelated meaning.
    c.success = QColor(46, 125, 50);
    c.shadow = QColor(154, 167, 184);
    return c;
}

UiColors darkColors()
{
    UiColors c;
    c.window = QColor(27, 34, 48);
    c.panel = QColor(35, 43, 58);
    c.panelBorder = QColor(70, 83, 107);
    c.surface = QColor(42, 51, 70);
    c.barSurface = QColor(35, 43, 58);
    c.ink = QColor(232, 238, 248);
    // Secondary and disabled ink carry real text, so they were lifted until they
    // clear 4:1 against the surfaces they sit on rather than merely looking
    // quieter than the ink.
    c.muted = QColor(188, 200, 217);
    c.hint = QColor(161, 174, 194);
    c.faint = QColor(136, 149, 170);
    // A field's outline and a panel's edge have to be visible against a dark
    // surface, where the light theme's borders were almost the surface colour.
    c.border = QColor(75, 88, 113);
    c.softBorder = QColor(52, 62, 80);
    c.hover = QColor(51, 64, 90);
    c.hoverStrong = QColor(66, 82, 114);
    c.pressed = QColor(61, 76, 106);
    c.selected = QColor(76, 93, 126);
    c.accent = QColor(111, 155, 224);
    c.accentText = QColor(15, 22, 34);
    c.accentHover = QColor(134, 173, 232);
    c.accentPressed = QColor(91, 134, 200);
    c.control = QColor(42, 51, 70);
    c.controlText = QColor(226, 233, 245);
    // The glyph ink, deliberately a little softer than the text: a 2 px stroke of
    // full ink reads heavier than a letter and makes the bars look blown out.
    c.icon = QColor(219, 227, 240);
    c.disabledSurface = QColor(36, 44, 58);
    c.selectionFill = QColor(63, 95, 150);
    c.selectionText = QColor(255, 255, 255);
    c.scrollHandle = QColor(71, 84, 108);
    c.scrollHandleHover = QColor(93, 109, 138);
    c.tooltipSurface = QColor(15, 21, 32);
    c.tooltipText = QColor(242, 246, 252);
    // The light theme's dark red has no contrast against a dark bar, so the
    // refusal is a light red of the same hue there.
    c.warning = QColor(255, 143, 143);
    // The light theme's dark green would disappear into a dark window, so the
    // affirmative button is a lighter green there, matching its warning.
    c.success = QColor(123, 216, 143);
    c.shadow = QColor(11, 15, 22);
    return c;
}

/// Builds a colour table from 32 packed 0xRRGGBB values in the order the struct
/// lists its roles: window, panel, panelBorder, surface, barSurface; ink,
/// muted, hint, faint, border; softBorder, hover, hoverStrong, pressed,
/// selected; accent, accentText, accentHover, accentPressed; control,
/// controlText, icon, disabledSurface, selectionFill; selectionText,
/// scrollHandle, scrollHandleHover, tooltipSurface, tooltipText; warning,
/// success; shadow. The named palettes below stay as flat lists so they can be
/// compared side by side; the classic light and dark tables above stay written
/// out by name because their comments explain the roles.
UiColors makePalette(std::initializer_list<QRgb> values)
{
    const QRgb* v = values.begin();
    const auto color = [](QRgb value) {
        return QColor(static_cast<int>((value >> 16) & 0xff),
                      static_cast<int>((value >> 8) & 0xff),
                      static_cast<int>(value & 0xff));
    };
    UiColors c;
    c.window = color(v[0]);
    c.panel = color(v[1]);
    c.panelBorder = color(v[2]);
    c.surface = color(v[3]);
    c.barSurface = color(v[4]);
    c.ink = color(v[5]);
    c.muted = color(v[6]);
    c.hint = color(v[7]);
    c.faint = color(v[8]);
    c.border = color(v[9]);
    c.softBorder = color(v[10]);
    c.hover = color(v[11]);
    c.hoverStrong = color(v[12]);
    c.pressed = color(v[13]);
    c.selected = color(v[14]);
    c.accent = color(v[15]);
    c.accentText = color(v[16]);
    c.accentHover = color(v[17]);
    c.accentPressed = color(v[18]);
    c.control = color(v[19]);
    c.controlText = color(v[20]);
    c.icon = color(v[21]);
    c.disabledSurface = color(v[22]);
    c.selectionFill = color(v[23]);
    c.selectionText = color(v[24]);
    c.scrollHandle = color(v[25]);
    c.scrollHandleHover = color(v[26]);
    c.tooltipSurface = color(v[27]);
    c.tooltipText = color(v[28]);
    c.warning = color(v[29]);
    c.success = color(v[30]);
    c.shadow = color(v[31]);
    return c;
}

UiColors graphiteLight()
{
    return makePalette({
        0xf2f2f1, 0xfafaf9, 0xc4c4c1, 0xffffff, 0xffffff,  // window .. barSurface
        0x2c2c2a, 0x5f5f5c, 0x8a8a86, 0xa6a6a2, 0xddddda,  // ink .. border
        0xebebe8, 0xe8e8e5, 0xededeb, 0xd9d9d5, 0xe4e4e0,  // softBorder .. selected
        0x2f6db5, 0xffffff, 0x28609f, 0x214f84,           // accent .. accentPressed
        0xf0f0ed, 0x333330, 0x3a3a38, 0xf3f3f1, 0xb9d0ee,  // control .. selectionFill
        0x1f2a38, 0xccccca, 0xb2b2af, 0x2c2c2a, 0xffffff,  // selectionText .. tooltipText
        0xc62828, 0x2e7d32, 0xa6a6a2                       // warning, success, shadow
    });
}

UiColors graphiteDark()
{
    return makePalette({
        0x1f1f1e, 0x282827, 0x484846, 0x313130, 0x282827,
        0xececeb, 0xc0c0bd, 0xa3a3a0, 0x888885, 0x4b4b48,
        0x363635, 0x3a3a38, 0x494946, 0x444442, 0x52524f,
        0x5b8de0, 0x0f141c, 0x7aa5e8, 0x4a7bd0,
        0x313130, 0xe6e6e3, 0xdededb, 0x252524, 0x3f5f96,
        0xffffff, 0x50504d, 0x696965, 0x121211, 0xf2f2f0,
        0xff8f8f, 0x7bd88f, 0x0d0d0c
    });
}

UiColors studioLight()
{
    return makePalette({
        0xf4efe7, 0xfbf7f0, 0xcbbfae, 0xfffdf8, 0xfffdf8,
        0x302820, 0x685c4e, 0x8f8170, 0xa99c8a, 0xe0d5c6,
        0xede4d7, 0xeee3d2, 0xf2e9db, 0xe3d5bf, 0xeadcc8,
        0xb5562f, 0xffffff, 0xa24a26, 0x8c3f1f,
        0xf1eae0, 0x3a3025, 0x40352a, 0xf5efe6, 0xe6c3b2,
        0x34170d, 0xd2c5b3, 0xbcae99, 0x302820, 0xfffdf8,
        0xc62828, 0x2e7d32, 0xa99c8a
    });
}

UiColors studioDark()
{
    return makePalette({
        0x1e1a17, 0x28221e, 0x4c423a, 0x322b26, 0x28221e,
        0xf2ece3, 0xcbbeb0, 0xaf9f8e, 0x928474, 0x4f443b,
        0x3a322c, 0x3f352d, 0x504338, 0x4a3d33, 0x5a493b,
        0xe08a5b, 0x1d120b, 0xea9d73, 0xc9784b,
        0x322b26, 0xeee6dc, 0xe8e1d7, 0x25201c, 0x7a4a33,
        0xfff8f0, 0x574b40, 0x716253, 0x14110e, 0xf7f1e8,
        0xff9b8a, 0x7bd88f, 0x0d0a08
    });
}

UiColors tealLight()
{
    return makePalette({
        0xf0f2f1, 0xf9fbfa, 0xc4c4c1, 0xffffff, 0xffffff,
        0x26302f, 0x586563, 0x8a8a86, 0xa6a6a2, 0xd8dedc,
        0xe8edec, 0xe4ecea, 0xe9f1ef, 0xd4e2df, 0xdfecea,
        0x1f7a6f, 0xffffff, 0x1a6a60, 0x155850,
        0xeef1f0, 0x333330, 0x26302f, 0xf3f3f1, 0xb4ddd6,
        0x123a36, 0xccccca, 0xb2b2af, 0x26302f, 0xffffff,
        0xc62828, 0x2e7d32, 0xa6a6a2
    });
}

UiColors tealDark()
{
    return makePalette({
        0x1c2322, 0x242c2b, 0x44514f, 0x2c3635, 0x242c2b,
        0xe9efee, 0xbccac7, 0x9fb0ad, 0x859793, 0x465553,
        0x323d3b, 0x34413f, 0x42514e, 0x3c4a48, 0x495b58,
        0x5cc4b4, 0x0c1a18, 0x74d2c3, 0x44ad9e,
        0x2c3635, 0xe3ebe9, 0xdbe5e3, 0x222928, 0x2c6a62,
        0xffffff, 0x50504d, 0x696965, 0x101716, 0xf2f2f0,
        0xff8f8f, 0x7bd88f, 0x0b100f
    });
}

UiColors forestLight()
{
    return makePalette({
        0xf0f3ef, 0xf8faf7, 0xbcc8bd, 0xffffff, 0xffffff,
        0x26302a, 0x56635a, 0x7f8c82, 0x9daba0, 0xd5dfd6,
        0xe4ece5, 0xe0ebe2, 0xe7f1e8, 0xd0e0d3, 0xdcebde,
        0x2f7350, 0xffffff, 0x286546, 0x20543a,
        0xedf2ed, 0x2e3a32, 0x343d36, 0xf1f4f0, 0xb6d8c2,
        0x14271c, 0xc6d2c8, 0xadbbb0, 0x26302a, 0xffffff,
        0xc62828, 0x2e7d32, 0x9daba0
    });
}

UiColors forestDark()
{
    return makePalette({
        0x1a201c, 0x232b25, 0x3f4c42, 0x2b352d, 0x232b25,
        0xe8f0e9, 0xbcc9be, 0x9faea2, 0x839286, 0x435247,
        0x303b33, 0x37443a, 0x455349, 0x3e4d42, 0x4c5e51,
        0x63b98b, 0x0a1a10, 0x7cc79c, 0x4da574,
        0x2b352d, 0xdfe9e1, 0xd7e2d9, 0x202822, 0x2f6446,
        0xffffff, 0x4c5c50, 0x627567, 0x101612, 0xf0f6f1,
        0xff8f8f, 0x7bd88f, 0x0b0f0c
    });
}

UiColors plumLight()
{
    return makePalette({
        0xf3f0f4, 0xfaf8fb, 0xc6bcc9, 0xffffff, 0xffffff,
        0x2e2732, 0x625669, 0x8b7f92, 0xa89cad, 0xddd3e0,
        0xebe4ee, 0xece2ef, 0xf1e9f3, 0xe0d2e4, 0xe9dcec,
        0x7a4a8c, 0xffffff, 0x6b407b, 0x5a3567,
        0xf2edf4, 0x372d3b, 0x3c3340, 0xf4f1f5, 0xd7c0de,
        0x2a1732, 0xd0c4d4, 0xb9aabe, 0x2e2732, 0xffffff,
        0xc62828, 0x2e7d32, 0xa89cad
    });
}

UiColors plumDark()
{
    return makePalette({
        0x1e1a21, 0x28222b, 0x493f4d, 0x322b36, 0x28222b,
        0xefe9f1, 0xc8bccd, 0xab9eb0, 0x908396, 0x4d4252,
        0x372f3b, 0x3e3445, 0x4e4156, 0x473b50, 0x56485f,
        0xb78fd0, 0x1a1020, 0xc6a2db, 0xa074bd,
        0x322b36, 0xe8e0ea, 0xe1d9e4, 0x241f27, 0x6a4a7d,
        0xffffff, 0x564a5b, 0x6d5f73, 0x130f16, 0xf4eff6,
        0xff8f9a, 0x7bd88f, 0x0d0a10
    });
}

UiColors amberLight()
{
    return makePalette({
        0xf2f2f0, 0xfafaf9, 0xc6c6c1, 0xffffff, 0xffffff,
        0x1d1d1b, 0x565652, 0x83837e, 0xa1a19b, 0xdcdcd8,
        0xebebe8, 0xeeeae0, 0xf3efe6, 0xece4d2, 0xf0e6d2,
        0xc9851a, 0x1a1204, 0xd6932c, 0xb57515,
        0xf2f1ee, 0x2b2b28, 0x2f2f2c, 0xf4f4f2, 0xf0d6a0,
        0x2a1e07, 0xccccca, 0xb2b2af, 0x1d1d1b, 0xffffff,
        0xc62828, 0x2e7d32, 0xa1a19b
    });
}

UiColors amberDark()
{
    return makePalette({
        0x141413, 0x1d1d1b, 0x3a3a37, 0x262623, 0x1d1d1b,
        0xf2f2ef, 0xc7c7c2, 0xa8a8a2, 0x8c8c86, 0x41413d,
        0x2e2e2b, 0x34332e, 0x44423b, 0x3d3b34, 0x4b473c,
        0xe8b04b, 0x1c1405, 0xf0bd63, 0xd29a34,
        0x262623, 0xebeae6, 0xe4e4e0, 0x1b1b19, 0x7a5a17,
        0xffffff, 0x4a4944, 0x61605a, 0x0d0d0c, 0xf7f7f4,
        0xff8f8f, 0x7bd88f, 0x0a0a09
    });
}

UiColors roseLight()
{
    return makePalette({
        0xf4f1f2, 0xfbf9fa, 0xcbbfc4, 0xffffff, 0xffffff,
        0x30272b, 0x675a60, 0x8f8288, 0xab9fa4, 0xe0d6da,
        0xeee6e9, 0xf0e3e8, 0xf4e9ed, 0xe6d3da, 0xeddde3,
        0xa64d68, 0xffffff, 0x93425a, 0x7f374c,
        0xf3edf0, 0x3a3034, 0x40353a, 0xf5f1f3, 0xe4c1cd,
        0x331419, 0xd3c5ca, 0xbdacb2, 0x30272b, 0xffffff,
        0xc62828, 0x2e7d32, 0xab9fa4
    });
}

UiColors roseDark()
{
    return makePalette({
        0x1e1b1c, 0x282324, 0x4a4043, 0x322c2e, 0x282324,
        0xf1ebed, 0xcbbec2, 0xafa0a5, 0x938589, 0x4f4448,
        0x3a3235, 0x3f3639, 0x504549, 0x493f42, 0x594c51,
        0xe28aa3, 0x1d0e13, 0xeb9db3, 0xcb748d,
        0x322c2e, 0xece4e6, 0xe6dde0, 0x252021, 0x7a3d50,
        0xffffff, 0x574b4f, 0x716165, 0x141011, 0xf7f0f2,
        0xff8f9f, 0x7bd88f, 0x0d0a0b
    });
}

const UiColors& colorsFor(ThemePalette palette, Theme theme)
{
    // One table per family and brightness, built once. The table order follows
    // the ThemePalette enum: Classic, Graphite, Studio, Teal, Forest, Plum,
    // Amber, Rose, each light then dark.
    static const UiColors tables[8][2] = {
        {lightColors(), darkColors()},
        {graphiteLight(), graphiteDark()},
        {studioLight(), studioDark()},
        {tealLight(), tealDark()},
        {forestLight(), forestDark()},
        {plumLight(), plumDark()},
        {amberLight(), amberDark()},
        {roseLight(), roseDark()},
    };
    const int family = static_cast<int>(palette);
    return tables[family][theme == Theme::Dark ? 1 : 0];
}

/// The choice the interface was last styled with, and the theme that resolved
/// to. Set by applyAppStyle, read by every widget that styles or paints itself.
ThemeChoice activeChoice = kDefaultThemeChoice;
Theme activeTheme = Theme::Light;
ThemePalette activePalette = ThemePalette::Classic;

/// Replaces the colour tokens with this theme's colours. The extra pair is for
/// the one value a theme cannot carry on its own: the command bar's background
/// is its own surface at the translucency preference's alpha.
QString applyColorTokens(QString sheet, const UiColors& c,
                         const QVector<QPair<QString, QString>>& extra = {})
{
    QVector<QPair<QString, QString>> tokens{
        {QStringLiteral("@window"), c.window.name()},
        {QStringLiteral("@panel"), c.panel.name()},
        {QStringLiteral("@panelBorder"), c.panelBorder.name()},
        {QStringLiteral("@surface"), c.surface.name()},
        {QStringLiteral("@bar"), c.barSurface.name()},
        {QStringLiteral("@ink"), c.ink.name()},
        {QStringLiteral("@muted"), c.muted.name()},
        {QStringLiteral("@hint"), c.hint.name()},
        {QStringLiteral("@faint"), c.faint.name()},
        {QStringLiteral("@border"), c.border.name()},
        {QStringLiteral("@softBorder"), c.softBorder.name()},
        {QStringLiteral("@hover"), c.hover.name()},
        {QStringLiteral("@hoverStrong"), c.hoverStrong.name()},
        {QStringLiteral("@pressed"), c.pressed.name()},
        {QStringLiteral("@selected"), c.selected.name()},
        {QStringLiteral("@accent"), c.accent.name()},
        {QStringLiteral("@accentText"), c.accentText.name()},
        {QStringLiteral("@accentHover"), c.accentHover.name()},
        {QStringLiteral("@accentPressed"), c.accentPressed.name()},
        {QStringLiteral("@control"), c.control.name()},
        {QStringLiteral("@controlText"), c.controlText.name()},
        {QStringLiteral("@icon"), c.icon.name()},
        {QStringLiteral("@disabledSurface"), c.disabledSurface.name()},
        {QStringLiteral("@selectionFill"), c.selectionFill.name()},
        {QStringLiteral("@selectionText"), c.selectionText.name()},
        {QStringLiteral("@scrollHandle"), c.scrollHandle.name()},
        {QStringLiteral("@scrollHandleHover"), c.scrollHandleHover.name()},
        {QStringLiteral("@tooltipSurface"), c.tooltipSurface.name()},
        {QStringLiteral("@tooltipText"), c.tooltipText.name()},
        {QStringLiteral("@warning"), c.warning.name()},
        {QStringLiteral("@success"), c.success.name()},
    };
    tokens += extra;

    // Longest first, so `@panelBorder` is not eaten by `@panel`.
    std::stable_sort(tokens.begin(), tokens.end(), [](const auto& a, const auto& b) {
        return a.first.size() > b.first.size();
    });
    for (const auto& token : tokens) sheet.replace(token.first, token.second);
    return sheet;
}

QString appStyleSheet(ThemePalette palette, Theme theme, int chromeTranslucency)
{
    // The bar's background is its own surface at an alpha the preference names,
    // so the window behind it shows through by that much.
    const int transparency = std::clamp(chromeTranslucency, 0, 100);
    const int barAlpha = 255 - (255 * transparency + 50) / 100;
    const QColor bar = colorsFor(palette, theme).barSurface;
    const QString barTint =
        QStringLiteral("rgba(%1, %2, %3, %4)").arg(bar.red()).arg(bar.green()).arg(bar.blue()).arg(barAlpha);

    return applyColorTokens(
        QStringLiteral(
            // --- Windows, menus, status bar, tooltips ------------------------
            "QMainWindow, QDialog { background: @window; color: @ink; }"
            // QMessageBox can inherit a high-contrast/platform text colour while
            // the stylesheet supplies its own dialog surface (notably on Windows).
            "QMessageBox { background: @window; color: @ink; }"
            "QMessageBox QLabel { color: @ink; background: transparent; }"
            "QDialog QLabel { color: @ink; }"
            // Set text colours without replacing native combo/spin controls or
            // their arrows; Windows may otherwise supply a platform foreground
            // on the theme's surface.
            "QComboBox, QSpinBox, QDoubleSpinBox, QCheckBox, QRadioButton { color: @ink; }"
            "QComboBox QAbstractItemView { background: @surface; color: @ink;"
            "  selection-background-color: @hover; selection-color: @ink; }"
            "QMenuBar { background: @bar; color: @ink; border-bottom: 1px solid @softBorder; }"
            "QMenuBar::item { background: transparent; padding: 4px 10px; border-radius: 4px; }"
            "QMenuBar::item:selected { background: @hover; }"
            "QMenu { background: @bar; border: 1px solid @border; padding: 4px; }"
            "QMenu::item { padding: 5px 24px 5px 20px; border-radius: 4px; color: @ink; }"
            "QMenu::item:selected { background: @hover; }"
            "QMenu::item:disabled { color: @faint; }"
            "QMenu::separator { height: 1px; background: @softBorder; margin: 4px 8px; }"
            // Slightly translucent by default, so the bar reads as a sheet laid
            // over the window rather than another solid strip; the menus above it
            // stay opaque. Preferences sets the percentage.
            "QToolBar { background: @barTint; border: none;"
            "  border-bottom: 1px solid @softBorder; padding: 3px 6px; spacing: 2px; }"
            "QToolBar::separator { background: @softBorder; width: 1px; margin: 5px 6px; }"
            "QToolBar QToolButton { background: transparent; border: 1px solid transparent;"
            "  border-radius: 6px; padding: 3px; }"
            "QToolBar QToolButton:hover { background: @hover; }"
            "QToolBar QToolButton:pressed { background: @pressed; }"
            // A checkable entry on the bar — a camera mode, Joint or Paint —
            // reads as chosen the same way a palette tool does: the selected
            // shade with the accent ring. Without this the button looked
            // identical whether it was armed or idle.
            "QToolBar QToolButton:checked { background: @selected;"
            "  border: 1px solid @accent; }"
            "QToolBar QToolButton:checked:hover { background: @selected; }"
            "QToolBar QToolButton:disabled { background: transparent; }"
            "QStatusBar { background: @bar; color: @muted; border-top: 1px solid @softBorder; }"
            "QStatusBar::item { border: none; }"
            // The strip under the canvas, so the units and the measurements box
            // read as chrome rather than floating on the drawing.
            "#bottomBar { background: @bar; border-top: 1px solid @softBorder; }"
            "#bottomBar QLabel { color: @muted; }"
            "QToolTip { background: @tooltipSurface; color: @tooltipText;"
            "  border: 1px solid @softBorder; padding: 3px 6px; }"

            // --- Text inputs -------------------------------------------------
            // Only the plain text fields are restyled. A spin box or a combo box
            // draws step buttons and a drop-down arrow as sub-controls, and
            // styling the field removes them unless each arrow is supplied as an
            // image, so those keep the platform's own drawing over the theme's
            // palette instead.
            "QLineEdit, QKeySequenceEdit {"
            "  background: @surface; color: @ink; border: 1px solid @border;"
            "  border-radius: 6px; padding: 3px 6px;"
            "  selection-background-color: @selectionFill; selection-color: @selectionText; }"
            "QLineEdit:focus, QKeySequenceEdit:focus { border: 1px solid @accent; }"
            "QLineEdit:disabled { background: @disabledSurface; color: @faint; }"

            // --- Buttons -----------------------------------------------------
            "QPushButton { background: @control; color: @controlText;"
            "  border: 1px solid @border; border-radius: 7px; padding: 4px 12px; }"
            "QPushButton:hover { background: @hover; }"
            "QPushButton:pressed { background: @pressed; }"
            "QPushButton:default { border: 1px solid @accent; }"
            "QPushButton:disabled { color: @faint; background: @disabledSurface; }"

            // --- Cards and lists ---------------------------------------------
            "QGroupBox { background: @surface; border: 1px solid @border; border-radius: 6px;"
            "  margin-top: 12px; padding: 12px 10px 8px 10px; color: @ink;"
            "  font-weight: 600; }"
            "QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left;"
            "  left: 10px; padding: 0 4px; }"
            "QListWidget, QTableWidget, QTreeWidget { background: @surface; color: @ink;"
            "  border: 1px solid @border; border-radius: 6px; }"
            "QHeaderView::section { background: @panel; color: @muted; border: none;"
            "  border-bottom: 1px solid @border; padding: 4px 8px; }"
            "QTableWidget QTableCornerButton::section { background: @panel; border: none; }"

            // --- Scroll bars -------------------------------------------------
            "QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }"
            "QScrollBar::handle:vertical { background: @scrollHandle; border-radius: 5px;"
            "  min-height: 24px; }"
            "QScrollBar::handle:vertical:hover { background: @scrollHandleHover; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }"
            "QScrollBar:horizontal { background: transparent; height: 10px; margin: 2px; }"
            "QScrollBar::handle:horizontal { background: @scrollHandle; border-radius: 5px;"
            "  min-width: 24px; }"
            "QScrollBar::handle:horizontal:hover { background: @scrollHandleHover; }"
            "QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }"
            "QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }"),
        colorsFor(palette, theme),
        {{QStringLiteral("@barTint"), barTint}});
}

QPalette buildPalette(const UiColors& c)
{
    QPalette palette;
    palette.setColor(QPalette::Window, c.window);
    palette.setColor(QPalette::WindowText, c.ink);
    palette.setColor(QPalette::Base, c.surface);
    palette.setColor(QPalette::AlternateBase, c.panel);
    palette.setColor(QPalette::Text, c.ink);
    palette.setColor(QPalette::Button, c.control);
    palette.setColor(QPalette::ButtonText, c.controlText);
    palette.setColor(QPalette::BrightText, c.accentText);
    palette.setColor(QPalette::PlaceholderText, c.faint);
    palette.setColor(QPalette::Highlight, c.accent);
    palette.setColor(QPalette::HighlightedText, c.accentText);
    palette.setColor(QPalette::ToolTipBase, c.tooltipSurface);
    palette.setColor(QPalette::ToolTipText, c.tooltipText);
    palette.setColor(QPalette::Link, c.accent);
    palette.setColor(QPalette::Light, c.surface);
    palette.setColor(QPalette::Midlight, c.control);
    palette.setColor(QPalette::Mid, c.border);
    palette.setColor(QPalette::Dark, c.softBorder);
    palette.setColor(QPalette::Shadow, c.shadow);

    // A disabled field is the theme's quiet surface with its faint ink, the same
    // as the stylesheet's `:disabled` rules.
    palette.setColor(QPalette::Disabled, QPalette::WindowText, c.faint);
    palette.setColor(QPalette::Disabled, QPalette::Text, c.faint);
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, c.faint);
    palette.setColor(QPalette::Disabled, QPalette::Base, c.disabledSurface);
    palette.setColor(QPalette::Disabled, QPalette::Button, c.disabledSurface);
    palette.setColor(QPalette::Disabled, QPalette::Highlight, c.hover);
    palette.setColor(QPalette::Disabled, QPalette::HighlightedText, c.faint);
    return palette;
}

}  // namespace

QString themeModeKey(ThemeMode mode)
{
    switch (mode) {
    case ThemeMode::Dark: return QStringLiteral("dark");
    case ThemeMode::System: return QStringLiteral("system");
    case ThemeMode::Light: break;
    }
    return QStringLiteral("light");
}

ThemeMode themeModeFromKey(const QString& key)
{
    if (key.compare(QStringLiteral("dark"), Qt::CaseInsensitive) == 0) return ThemeMode::Dark;
    if (key.compare(QStringLiteral("system"), Qt::CaseInsensitive) == 0) return ThemeMode::System;
    return ThemeMode::Light;
}

QString themePaletteKey(ThemePalette palette)
{
    switch (palette) {
    case ThemePalette::Graphite: return QStringLiteral("graphite");
    case ThemePalette::Studio: return QStringLiteral("studio");
    case ThemePalette::Teal: return QStringLiteral("teal");
    case ThemePalette::Forest: return QStringLiteral("forest");
    case ThemePalette::Plum: return QStringLiteral("plum");
    case ThemePalette::Amber: return QStringLiteral("amber");
    case ThemePalette::Rose: return QStringLiteral("rose");
    case ThemePalette::Classic: break;
    }
    return QStringLiteral("classic");
}

ThemePalette themePaletteFromKey(const QString& key)
{
    for (const ThemePalette palette :
         {ThemePalette::Graphite, ThemePalette::Studio, ThemePalette::Teal,
          ThemePalette::Forest, ThemePalette::Plum, ThemePalette::Amber,
          ThemePalette::Rose}) {
        if (key.compare(themePaletteKey(palette), Qt::CaseInsensitive) == 0) return palette;
    }
    return ThemePalette::Classic;
}

QString themeKey(ThemeChoice choice)
{
    const QString mode = themeModeKey(themeModeOf(choice));
    const ThemePalette palette = themePaletteOf(choice);
    if (palette == ThemePalette::Classic) return mode;
    return themePaletteKey(palette) + QLatin1Char('-') + mode;
}

ThemeChoice themeChoiceFromKey(const QString& key)
{
    static const QPair<const char*, ThemeChoice> kKeys[] = {
        {"light", ThemeChoice::Light},
        {"dark", ThemeChoice::Dark},
        {"system", ThemeChoice::System},
        {"graphite-light", ThemeChoice::GraphiteLight},
        {"graphite-dark", ThemeChoice::GraphiteDark},
        {"studio-light", ThemeChoice::StudioLight},
        {"studio-dark", ThemeChoice::StudioDark},
        {"teal-light", ThemeChoice::TealLight},
        {"teal-dark", ThemeChoice::TealDark},
        {"forest-light", ThemeChoice::ForestLight},
        {"forest-dark", ThemeChoice::ForestDark},
        {"plum-light", ThemeChoice::PlumLight},
        {"plum-dark", ThemeChoice::PlumDark},
        {"amber-light", ThemeChoice::AmberLight},
        {"amber-dark", ThemeChoice::AmberDark},
        {"rose-light", ThemeChoice::RoseLight},
        {"rose-dark", ThemeChoice::RoseDark},
        {"graphite-system", ThemeChoice::GraphiteSystem},
        {"studio-system", ThemeChoice::StudioSystem},
        {"teal-system", ThemeChoice::TealSystem},
        {"forest-system", ThemeChoice::ForestSystem},
        {"plum-system", ThemeChoice::PlumSystem},
        {"amber-system", ThemeChoice::AmberSystem},
        {"rose-system", ThemeChoice::RoseSystem},
    };
    for (const auto& entry : kKeys) {
        if (key.compare(QLatin1String(entry.first), Qt::CaseInsensitive) == 0)
            return entry.second;
    }
    return kDefaultThemeChoice;
}

ThemePalette themePaletteOf(ThemeChoice choice)
{
    switch (choice) {
    case ThemeChoice::GraphiteLight:
    case ThemeChoice::GraphiteDark:
    case ThemeChoice::GraphiteSystem:
        return ThemePalette::Graphite;
    case ThemeChoice::StudioLight:
    case ThemeChoice::StudioDark:
    case ThemeChoice::StudioSystem:
        return ThemePalette::Studio;
    case ThemeChoice::TealLight:
    case ThemeChoice::TealDark:
    case ThemeChoice::TealSystem:
        return ThemePalette::Teal;
    case ThemeChoice::ForestLight:
    case ThemeChoice::ForestDark:
    case ThemeChoice::ForestSystem:
        return ThemePalette::Forest;
    case ThemeChoice::PlumLight:
    case ThemeChoice::PlumDark:
    case ThemeChoice::PlumSystem:
        return ThemePalette::Plum;
    case ThemeChoice::AmberLight:
    case ThemeChoice::AmberDark:
    case ThemeChoice::AmberSystem:
        return ThemePalette::Amber;
    case ThemeChoice::RoseLight:
    case ThemeChoice::RoseDark:
    case ThemeChoice::RoseSystem:
        return ThemePalette::Rose;
    case ThemeChoice::Light:
    case ThemeChoice::Dark:
    case ThemeChoice::System:
    default:
        return ThemePalette::Classic;
    }
}

ThemeMode themeModeOf(ThemeChoice choice)
{
    switch (choice) {
    case ThemeChoice::Light:
    case ThemeChoice::GraphiteLight:
    case ThemeChoice::StudioLight:
    case ThemeChoice::TealLight:
    case ThemeChoice::ForestLight:
    case ThemeChoice::PlumLight:
    case ThemeChoice::AmberLight:
    case ThemeChoice::RoseLight:
        return ThemeMode::Light;
    case ThemeChoice::Dark:
    case ThemeChoice::GraphiteDark:
    case ThemeChoice::StudioDark:
    case ThemeChoice::TealDark:
    case ThemeChoice::ForestDark:
    case ThemeChoice::PlumDark:
    case ThemeChoice::AmberDark:
    case ThemeChoice::RoseDark:
        return ThemeMode::Dark;
    case ThemeChoice::System:
    case ThemeChoice::GraphiteSystem:
    case ThemeChoice::StudioSystem:
    case ThemeChoice::TealSystem:
    case ThemeChoice::ForestSystem:
    case ThemeChoice::PlumSystem:
    case ThemeChoice::AmberSystem:
    case ThemeChoice::RoseSystem:
    default:
        return ThemeMode::System;
    }
}

ThemeChoice themeChoiceFor(ThemeMode mode, ThemePalette palette)
{
    const bool light = mode == ThemeMode::Light;
    const bool dark = mode == ThemeMode::Dark;
    switch (palette) {
    case ThemePalette::Graphite:
        return light ? ThemeChoice::GraphiteLight
                     : dark ? ThemeChoice::GraphiteDark : ThemeChoice::GraphiteSystem;
    case ThemePalette::Studio:
        return light ? ThemeChoice::StudioLight
                     : dark ? ThemeChoice::StudioDark : ThemeChoice::StudioSystem;
    case ThemePalette::Teal:
        return light ? ThemeChoice::TealLight
                     : dark ? ThemeChoice::TealDark : ThemeChoice::TealSystem;
    case ThemePalette::Forest:
        return light ? ThemeChoice::ForestLight
                     : dark ? ThemeChoice::ForestDark : ThemeChoice::ForestSystem;
    case ThemePalette::Plum:
        return light ? ThemeChoice::PlumLight
                     : dark ? ThemeChoice::PlumDark : ThemeChoice::PlumSystem;
    case ThemePalette::Amber:
        return light ? ThemeChoice::AmberLight
                     : dark ? ThemeChoice::AmberDark : ThemeChoice::AmberSystem;
    case ThemePalette::Rose:
        return light ? ThemeChoice::RoseLight
                     : dark ? ThemeChoice::RoseDark : ThemeChoice::RoseSystem;
    case ThemePalette::Classic:
    default:
        return light ? ThemeChoice::Light : dark ? ThemeChoice::Dark : ThemeChoice::System;
    }
}

Theme resolveTheme(ThemeChoice choice)
{
    const ThemeMode mode = themeModeOf(choice);
    if (mode == ThemeMode::Light) return Theme::Light;
    if (mode == ThemeMode::Dark) return Theme::Dark;

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    // The platform's own answer, not its palette: by this point the application
    // palette is Workbench's own and would only echo the choice back.
    if (QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark)
        return Theme::Dark;
#endif
    // Before Qt 6.5 there is no colour-scheme answer to ask for, so following the
    // system means the light theme.
    return Theme::Light;
}

const UiColors& uiColors()
{
    return colorsFor(activePalette, activeTheme);
}

QPixmap logoMark(int pixels, qreal devicePixelRatio)
{
    const QImage source(QStringLiteral(":/docs/images/logo-mark.png"));
    if (source.isNull() || pixels <= 0) return {};

    // Round the device size up rather than down, so the mark stays crisp at 125%
    // and 150% as well as at 200%. Nothing about the pixels is changed here: the
    // mark is the artwork, in every theme.
    const qreal ratio = devicePixelRatio > 1.0 ? devicePixelRatio : 1.0;
    const int side = qMax(1, qRound(pixels * ratio));
    QPixmap pixmap = QPixmap::fromImage(
        source.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    pixmap.setDevicePixelRatio(ratio);
    return pixmap;
}

Theme appTheme()
{
    return activeTheme;
}

QPalette appPalette(ThemeChoice choice)
{
    return buildPalette(colorsFor(themePaletteOf(choice), resolveTheme(choice)));
}

QString themedStyleSheet(const QString& sheet)
{
    return applyColorTokens(sheet, uiColors());
}

namespace {

/// Watches the application for a palette the platform has replaced — Windows
/// sends one when the system theme changes — and puts the theme's own palette
/// back. The stylesheet cannot draw the native-drawn parts of a control, so once
/// the application palette is the platform's those parts stop matching the
/// theme the rest of the window is drawn in.
class PaletteKeeper : public QObject {
public:
    using QObject::QObject;

    bool eventFilter(QObject*, QEvent* event) override
    {
        if (event->type() != QEvent::ApplicationPaletteChange) return false;
        // Replacing the palette is what this filter does, so it must not react to
        // its own change.
        static bool restoring = false;
        if (restoring) return false;
        // Re-resolved rather than reused: under "follow the system" a platform
        // palette change is exactly the signal that the scheme has changed, so the
        // answer now may not be the one the last apply resolved to.
        const Theme theme = resolveTheme(activeChoice);
        if (QGuiApplication::palette() == appPalette(activeChoice)) return false;
        restoring = true;
        QGuiApplication::setPalette(appPalette(activeChoice));
        activeTheme = theme;
        restoring = false;
        return false;
    }
};

}  // namespace

void applyAppStyle(QApplication& app, ThemeChoice choice, int chromeTranslucency)
{
    activeChoice = choice;
    activePalette = themePaletteOf(choice);
    activeTheme = resolveTheme(choice);

    app.setStyleSheet(appStyleSheet(activePalette, activeTheme, chromeTranslucency));
    // The palette is what the controls the stylesheet does not draw use, and on
    // Windows it is otherwise the system's (dark, when the OS is), which leaves
    // their ink and their fields at odds with the theme. Setting it also means a
    // control added later inherits it rather than the platform's.
    app.setPalette(appPalette(activeChoice));

    // Switching the system theme while Workbench runs replaces the application
    // palette, and with it every control the stylesheet leaves alone. The keeper
    // puts the theme's palette back. Installed once: the shell re-applies the
    // style whenever the translucency preference changes.
    if (!app.property("wbPaletteKeeperInstalled").toBool()) {
        app.setProperty("wbPaletteKeeperInstalled", true);
        app.installEventFilter(new PaletteKeeper(&app));
    }
}

void styleComboBoxPopup(QComboBox* combo)
{
    if (!combo) return;

    const UiColors& c = uiColors();
    auto* view = new QListView(combo);
    QPalette comboPalette = appPalette(activeChoice);
    for (const QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive,
                                              QPalette::Disabled}) {
        comboPalette.setColor(group, QPalette::Base, c.surface);
        comboPalette.setColor(group, QPalette::Window, c.surface);
        comboPalette.setColor(group, QPalette::Button, c.surface);
        comboPalette.setColor(group, QPalette::Text, c.ink);
        comboPalette.setColor(group, QPalette::WindowText, c.ink);
        comboPalette.setColor(group, QPalette::ButtonText, c.ink);
    }
    combo->setPalette(comboPalette);

    QPalette palette = comboPalette;
    for (const QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive,
                                              QPalette::Disabled}) {
        palette.setColor(group, QPalette::Highlight, c.accent);
        palette.setColor(group, QPalette::HighlightedText, c.accentText);
    }
    view->setPalette(palette);
    view->setStyleSheet(themedStyleSheet(QStringLiteral(
        "QListView { background: @surface; color: @ink; outline: none; }"
        "QListView::item { color: @ink; padding: 4px 8px; min-height: 22px; }"
        "QListView::item:hover { background: @hover; color: @ink; }"
        "QListView::item:selected { background: @accent; color: @accentText; }")));
    combo->setView(view);
}
