#pragma once

#include <QDialog>
#include <QPair>
#include <QString>
#include <QVector>

#include "model/camera.h"
#include "ui/AppStyle.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QKeySequenceEdit;
class QSpinBox;

/// The intervals the auto-save control offers, in minutes, and the one it starts
/// on. Whether auto-save runs at all is its own switch; the intervals only say
/// how often, and are hidden while it is off.
inline constexpr int kAutoSaveMinutes[] = {1, 3, 5, 10};
inline constexpr int kDefaultAutoSaveMinutes = 5;

/// Options that change how the program feels rather than what the document
/// contains: camera speeds, the display toggles, and the key each tool answers
/// to. These are the only place the display toggles are changed; the shell owns
/// the values, so it loads
/// them with QSettings at start, applies them to the live camera and palette,
/// and saves whatever this dialog returns.
///
/// The controls are grouped into pages so the three kinds of setting do not sit
/// in one column. The pages are listed down the left side and shown one at a
/// time: Camera, Display, and Key bindings.
class PreferencesDialog : public QDialog {
    Q_OBJECT

public:
    struct Settings {
        double orbitDegreesPerPixel = Camera::kDefaultOrbitDegreesPerPixel;
        double panSpeed = Camera::kDefaultPanSpeed;
        double zoomSpeed = Camera::kDefaultZoomSpeed;
        bool invertOrbit = false;
        bool invertPan = false;
        bool invertZoom = false;
        bool xray = false;
        bool referenceLines = false;
        bool cursorDot = false;
        /// Whether a selected face takes the palette's muted teal fill instead
        /// of its cyan. The default keeps the cyan, which leaves the edges on a
        /// selected face readable.
        bool mutedSelection = false;
        /// How much of the window shows through the command bar and the tool
        /// palette, as a percentage: 0 draws them solid.
        int chromeTranslucency = kDefaultChromeTranslucency;
        /// The interface theme's stored key ("light", "dark"). Like the language
        /// it only takes effect the next time the app starts, because the panels
        /// write their own stylesheets when they are built.
        QString theme = QStringLiteral("light");
        /// Whether a modified document is written to its own file while it is
        /// open, and how often: one of `kAutoSaveMinutes`.
        bool autoSaveEnabled = true;
        int autoSaveMinutes = kDefaultAutoSaveMinutes;
        bool autoSaveNotification = true;
        /// The interface language's stored key ("en", "es"). It only takes
        /// effect the next time the app starts, because the shell's text is fixed
        /// when its widgets are built.
        QString language = QStringLiteral("en");
        /// How wheel input is read: a mouse's notched wheel ("mouse") or a
        /// touchpad's smooth scroll ("touchpad"). It changes the rate of the
        /// zoom, not which gesture does what.
        QString pointer = QStringLiteral("mouse");
        /// What an unmodified two-finger swipe does on a touchpad: "orbit",
        /// "pan" or "zoom". Shift always orbits and Ctrl takes whichever of
        /// pan and zoom this is not.
        QString swipe = QStringLiteral("orbit");
        /// Whether a line length picked by eye is rounded to a whole
        /// millimetre, so two segments drawn to the same length match. Off by
        /// default: a picked point otherwise stays exactly under the cursor.
        bool lengthRounding = false;
        /// Inch fraction bottom for readouts and typed rounding (2, 4, 8, 16,
        /// 32); 0 shows decimal inches and leaves typed inches unrounded.
        int inchFraction = 16;
        /// Whether dragged or typed line and board lengths snap up to the next
        /// standard stock length. Off by default.
        bool stockSizeSnap = false;
        /// Whether Move snaps a board to another board. On by default; off for
        /// free placement without snaps.
        bool boardSnapping = true;
        /// Tool name and key sequence in palette order. `shortcuts` is what the
        /// dialog shows and returns; `defaultShortcuts` is what Restore Defaults
        /// puts back. Both are built by the shell, which owns the tool list.
        QVector<QPair<QString, QString>> shortcuts;
        QVector<QPair<QString, QString>> defaultShortcuts;
    };

    explicit PreferencesDialog(const Settings& current, QWidget* parent = nullptr);

    /// The values as they stand in the dialog. Only read them after exec()
    /// returned Accepted; Cancel leaves the shell's settings alone.
    Settings settings() const;

private:
    void restoreDefaults();

    QDoubleSpinBox* orbit_ = nullptr;
    QDoubleSpinBox* pan_ = nullptr;
    QDoubleSpinBox* zoom_ = nullptr;
    QCheckBox* invertOrbit_ = nullptr;
    QCheckBox* invertPan_ = nullptr;
    QCheckBox* invertZoom_ = nullptr;
    QComboBox* pointer_ = nullptr;
    QComboBox* swipe_ = nullptr;
    QCheckBox* lengthRounding_ = nullptr;
    QComboBox* inchFraction_ = nullptr;
    QCheckBox* stockSizeSnap_ = nullptr;
    QCheckBox* boardSnapping_ = nullptr;
    QCheckBox* xray_ = nullptr;
    QCheckBox* referenceLines_ = nullptr;
    QCheckBox* cursorDot_ = nullptr;
    QComboBox* cues_ = nullptr;
    QSpinBox* chromeTranslucency_ = nullptr;
    QComboBox* theme_ = nullptr;
    QComboBox* palette_ = nullptr;
    QCheckBox* autoSaveEnabled_ = nullptr;
    QCheckBox* autoSaveNotification_ = nullptr;
    QComboBox* autoSave_ = nullptr;
    QComboBox* language_ = nullptr;
    QVector<QPair<QString, QKeySequenceEdit*>> shortcutEdits_;
    /// The built-in key per tool, kept so Restore Defaults can put them back.
    QVector<QPair<QString, QString>> defaultShortcuts_;
};
