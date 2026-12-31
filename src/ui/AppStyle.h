#pragma once

#include <QColor>
#include <QPalette>
#include <QPixmap>
#include <QString>

class QApplication;
class QComboBox;

/// How much of the window shows through the command bar, as a percentage of
/// transparency: 0 draws it solid. The tool palette takes the same number, so
/// the two bars always agree; see MainWindow::applyChromeTranslucency.
inline constexpr int kDefaultChromeTranslucency = 20;

/// Which colours the interface is drawn in. This is the chrome — the window,
/// menus, bars, panels, dialogs and the floating tool palette. The canvas
/// model and grid keep their own colours; only its backdrop and the line work
/// drawn over it (loose lines, guides, previews) follow the theme's brightness
/// (light or dark), set by the shell.
enum class Theme { Light, Dark };

/// The colour family a choice comes from. `Classic` is the original blue-slate
/// theme; each named family is one of the alternative palettes, and every one
/// has a light and a dark version.
enum class ThemePalette { Classic, Graphite, Studio, Teal, Forest, Plum, Amber, Rose };

/// What the user picked. It is separate from `Theme` because one of the choices
/// is not a palette: following the system means asking the platform which of the
/// two to draw, now and whenever it changes. The named choices pick one family
/// and one brightness for it.
enum class ThemeChoice {
    Light,
    Dark,
    System,
    GraphiteLight,
    GraphiteDark,
    StudioLight,
    StudioDark,
    TealLight,
    TealDark,
    ForestLight,
    ForestDark,
    PlumLight,
    PlumDark,
    AmberLight,
    AmberDark,
    RoseLight,
    RoseDark,
    GraphiteSystem,
    StudioSystem,
    TealSystem,
    ForestSystem,
    PlumSystem,
    AmberSystem,
    RoseSystem,
};

inline constexpr ThemeChoice kDefaultThemeChoice = ThemeChoice::Light;

/// The two independent parts of a theme choice: how the brightness is chosen
/// (fixed light, fixed dark, or the system's own setting) and which palette
/// supplies the colours. The Preferences dialog offers them as two lists.
enum class ThemeMode { Light, Dark, System };

/// The recorded key for a choice ("light", "dark", "system", or a palette
/// and mode such as "graphite-light" or "graphite-system") and back. An
/// unknown or empty key reads as the default, so a settings file from another
/// version still starts on something it can draw.
QString themeKey(ThemeChoice choice);
ThemeChoice themeChoiceFromKey(const QString& key);

/// The brightness mode and palette a choice is made of, and the choice that
/// combines them. `themeChoiceFor` is the reverse of `themeModeOf` and
/// `themePaletteOf`.
ThemeMode themeModeOf(ThemeChoice choice);
ThemeChoice themeChoiceFor(ThemeMode mode, ThemePalette palette);
QString themeModeKey(ThemeMode mode);
ThemeMode themeModeFromKey(const QString& key);

/// Which colour family a choice belongs to, and the recorded key for a family
/// ("classic", "graphite", ...) and back. Every palette can pair with every
/// brightness mode, including Follow the system.
ThemePalette themePaletteOf(ThemeChoice choice);
QString themePaletteKey(ThemePalette palette);
ThemePalette themePaletteFromKey(const QString& key);

/// The brightness a choice names right now. `System` asks the platform's
/// colour scheme, which is the only choice whose answer can change while the
/// app runs.
Theme resolveTheme(ThemeChoice choice);

/// The interface's colours, gathered by role. One table per theme, used by the
/// application stylesheet, the palette and the widgets that paint or style
/// themselves, so a theme cannot be half applied and a menu cannot drift from a
/// panel.
struct UiColors {
    QColor window;             ///< the surface behind every panel
    QColor panel;              ///< a docked panel's card
    QColor panelBorder;        ///< that card's outline
    QColor surface;            ///< fields, menus, lists, cards
    QColor barSurface;         ///< menu bar, status bar, bottom strip
    QColor ink;                ///< primary text
    QColor muted;              ///< secondary text
    QColor hint;               ///< quiet notes and captions
    QColor faint;              ///< disabled text and quiet rules
    QColor border;             ///< a control's outline
    QColor softBorder;         ///< hairlines between strips
    QColor hover;
    QColor hoverStrong;        ///< a hover strong enough to read on the translucent tool card
    QColor pressed;
    QColor selected;           ///< the fill behind a chosen tool, lighter than pressed
    QColor accent;             ///< the blue: focus, selection, primary buttons
    QColor accentText;         ///< text drawn on the accent
    QColor accentHover;
    QColor accentPressed;
    QColor control;            ///< a push button's face
    QColor controlText;
    QColor icon;               ///< the stroke of a drawn glyph (Lucide outlines)
    QColor disabledSurface;
    QColor selectionFill;      ///< selected text inside a field
    QColor selectionText;
    QColor scrollHandle;
    QColor scrollHandleHover;
    QColor tooltipSurface;
    QColor tooltipText;
    QColor warning;            ///< a refusal, which must not read as ordinary text
    QColor success;            ///< an affirmative action, which reads as positive
    QColor shadow;
};

/// The active theme's colours. `applyAppStyle` sets them, and the shell calls
/// that before it builds any window, so a widget can build its own stylesheet
/// from the same roles the application sheet uses.
const UiColors& uiColors();

/// The theme the interface is currently drawn in: the resolved answer, so a
/// running app that follows the system reports the light or dark theme it is
/// actually drawing.
Theme appTheme();

/// The Workbench mark from the bundled artwork, `pixels` logical pixels square
/// (`devicePixelRatio` says how many device pixels that is). It is drawn in the
/// artwork's own ink and does not take the theme's: the logo looks the same in
/// every theme, and a place that would show it on a dark surface gives it a light
/// chip of its own instead (see the start tile and the About window).
QPixmap logoMark(int pixels, qreal devicePixelRatio);

/// The palette for a theme: the roles a control paints itself with. The
/// stylesheet cannot reach those parts (a spin box's field and arrows, a check
/// box's indicator, a combo box's closed field), so every theme carries its own
/// palette rather than leaving them to the platform.
QPalette appPalette(ThemeChoice choice);

/// Applies a theme to the whole application: its stylesheet, its palette, and
/// the filter that puts the palette back when the platform replaces it. Safe to
/// call again at any time — that is how a theme change lands without a restart,
/// and how following the system follows it.
///
/// `chromeTranslucency` is the percentage of the window left visible through the
/// command bar (0-100). The menus, the status bar and the bottom strip stay
/// opaque whatever it is.
void applyAppStyle(QApplication& app, ThemeChoice choice = kDefaultThemeChoice,
                   int chromeTranslucency = kDefaultChromeTranslucency);

/// Replaces the colour tokens in a widget's own stylesheet with the active
/// theme's colours, so a panel keeps one readable set of rules instead of
/// repeating hex values that would go stale the moment a theme was added.
///
/// The tokens are `@window`, `@panel`, `@panelBorder`, `@surface`, `@bar`,
/// `@ink`, `@muted`, `@hint`, `@faint`, `@border`, `@softBorder`, `@hover`,
/// `@hoverStrong`, `@pressed`, `@selected`, `@accent`, `@accentText`,
/// `@accentHover`, `@accentPressed`,
/// `@control`, `@controlText`, `@icon`, `@disabledSurface`, `@selectionFill`,
/// `@selectionText`, `@scrollHandle`, `@scrollHandleHover`, `@tooltipSurface`,
/// `@tooltipText` and `@warning`.
QString themedStyleSheet(const QString& sheet);

/// Gives combo-box popup lists explicit colours, since some Windows styles
/// ignore the application palette while drawing the popup.
void styleComboBoxPopup(QComboBox* combo);
