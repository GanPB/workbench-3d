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
    c.shadow = QColor(11, 15, 22);
    return c;
}

const UiColors& colorsFor(Theme theme)
{
    static const UiColors light = lightColors();
    static const UiColors dark = darkColors();
    return theme == Theme::Dark ? dark : light;
}

/// The choice the interface was last styled with, and the theme that resolved
/// to. Set by applyAppStyle, read by every widget that styles or paints itself.
ThemeChoice activeChoice = kDefaultThemeChoice;
Theme activeTheme = Theme::Light;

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
    };
    tokens += extra;

    // Longest first, so `@panelBorder` is not eaten by `@panel`.
    std::stable_sort(tokens.begin(), tokens.end(), [](const auto& a, const auto& b) {
        return a.first.size() > b.first.size();
    });
    for (const auto& token : tokens) sheet.replace(token.first, token.second);
    return sheet;
}

QString appStyleSheet(Theme theme, int chromeTranslucency)
{
    // The bar's background is its own surface at an alpha the preference names,
    // so the window behind it shows through by that much.
    const int transparency = std::clamp(chromeTranslucency, 0, 100);
    const int barAlpha = 255 - (255 * transparency + 50) / 100;
    const QColor bar = colorsFor(theme).barSurface;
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
            "QGroupBox { background: @surface; border: 1px solid @border; border-radius: 10px;"
            "  margin-top: 12px; padding: 12px 10px 8px 10px; color: @ink;"
            "  font-weight: 600; }"
            "QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left;"
            "  left: 10px; padding: 0 4px; }"
            "QListWidget, QTableWidget, QTreeWidget { background: @surface; color: @ink;"
            "  border: 1px solid @border; border-radius: 8px; }"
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
        colorsFor(theme),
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

QString themeKey(ThemeChoice choice)
{
    switch (choice) {
    case ThemeChoice::Dark: return QStringLiteral("dark");
    case ThemeChoice::System: return QStringLiteral("system");
    case ThemeChoice::Light: break;
    }
    return QStringLiteral("light");
}

ThemeChoice themeChoiceFromKey(const QString& key)
{
    if (key.compare(QStringLiteral("dark"), Qt::CaseInsensitive) == 0) return ThemeChoice::Dark;
    if (key.compare(QStringLiteral("system"), Qt::CaseInsensitive) == 0) return ThemeChoice::System;
    return kDefaultThemeChoice;
}

Theme resolveTheme(ThemeChoice choice)
{
    if (choice != ThemeChoice::System)
        return choice == ThemeChoice::Dark ? Theme::Dark : Theme::Light;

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
    return colorsFor(activeTheme);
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

QPalette appPalette(Theme theme)
{
    return buildPalette(colorsFor(theme));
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
        if (QGuiApplication::palette() == appPalette(theme)) return false;
        restoring = true;
        QGuiApplication::setPalette(appPalette(theme));
        activeTheme = theme;
        restoring = false;
        return false;
    }
};

}  // namespace

void applyAppStyle(QApplication& app, ThemeChoice choice, int chromeTranslucency)
{
    activeChoice = choice;
    activeTheme = resolveTheme(choice);

    app.setStyleSheet(appStyleSheet(activeTheme, chromeTranslucency));
    // The palette is what the controls the stylesheet does not draw use, and on
    // Windows it is otherwise the system's (dark, when the OS is), which leaves
    // their ink and their fields at odds with the theme. Setting it also means a
    // control added later inherits it rather than the platform's.
    app.setPalette(appPalette(activeTheme));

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
    QPalette comboPalette = appPalette(activeTheme);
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
