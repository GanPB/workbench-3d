#pragma once

#include <QList>
#include <QMainWindow>
#include <QMap>
#include <QPair>
#include <QString>
#include <QVector>

#include <cstdint>

#include "io/document_io.h"
#include "model/document.h"
#include "tools/document_controller.h"
#include "units/units.h"
#include "ui/AppStyle.h"
#include "ui/PreferencesDialog.h"

class Viewport;
class QAction;
class QCloseEvent;
class QComboBox;
class QDialog;
class QMenu;
class QEvent;
class QFrame;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPoint;
class QScrollArea;
class QSlider;
class QShowEvent;
class QTimer;
class QToolBar;
class QToolButton;
class QVBoxLayout;
class PropertiesPanel;
class CollectionsPanel;
class LayoutWindow;
class ScenesPanel;
class FinishPanel;
class JointsPanel;
class BoardsPanel;
class RouterPanel;

enum class ToolKind;

/// Application shell: menus, the command bar under them, the floating tool
/// palette, measurements box, status bar, and the 3D viewport as the central
/// widget.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);

    Viewport* viewport() const { return viewport_; }
    /// The open document, owned by the shell's controller.
    wb::Document& document() { return controller_->document(); }
    const wb::Document& document() const { return controller_->document(); }

    /// Replaces the document with the project at `path`, recording it in the
    /// recent-projects list. Offers to save the current model first. Returns
    /// false (and leaves the model alone) when the file cannot be read.
    bool openProject(const QString& path);

    /// The per-user directory that autosave recovery snapshots are kept in.
    QString recoveryDirectory() const;
    /// Every recovery snapshot currently on disk.
    std::vector<wb::RecoverySnapshot> recoverySnapshots() const;
    /// Replaces the open document with a recovery snapshot, marking it modified
    /// and reattaching the original path; removes the snapshot once loaded.
    /// Returns false and leaves the open document untouched for a malformed
    /// snapshot.
    bool restoreRecoverySnapshot(const wb::RecoverySnapshot& snapshot,
                                 QString* error = nullptr);
    /// Deletes one recovery snapshot (never the user's original file).
    void discardRecoverySnapshot(const wb::RecoverySnapshot& snapshot);
    /// Offers to restore every recovery snapshot found on disk. Called once at
    /// startup after the window is shown.
    void offerRecovery();

    /// Draws the window in `choice` from now on and stores it, which is what
    /// accepting a theme in Preferences does. The icons are redrawn with it,
    /// since a glyph is a painted pixmap rather than a shape drawn from the
    /// palette.
    void setInterfaceTheme(ThemeChoice choice);

    /// The About window, built but not shown. `about()` runs it; the screenshot
    /// check renders it without entering a modal event loop.
    QDialog* createAboutDialog();

    /// The Tool Guide window with a card for each tool, built but not shown so
    /// the checks can inspect it without entering a modal event loop.
    QDialog* createToolGuideDialog();

    /// The row of main tool icons an empty right-click opens, built but not
    /// shown, so a check can inspect and drive it without a popup.
    QMenu* createQuickToolsMenu();

    /// Starts an empty document and saves it at `path`, so a project made from
    /// the start window is a real file with a name from the first moment.
    /// Offers to save the current model first; a failed write clears the path
    /// again rather than leaving the window claiming a file that is not there.
    bool createProject(const QString& path);

    /// The window's size when it first opens: 1280 x 800 where the screen has
    /// room, otherwise the available screen area. A fixed size opened taller
    /// than a laptop panel or a scaled desktop, so the lower half of the window
    /// sat off the screen and had to be dragged up to be seen.
    static QSize firstWindowSize(const QSize& available);
    /// Resolves the model export format from a typed suffix, or from the
    /// selected dialog filter when the name has none. Returns "stl", "obj" or
    /// "skp"; `resolvedPath` gets the path with the chosen extension appended.
    static QString exportModelFormat(const QString& path, const QString& selectedFilter,
                                     QString* resolvedPath = nullptr);
    /// Resolves a 2D outline export to "svg" or "dxf" from the typed suffix or
    /// the selected dialog filter, appending the extension when missing.
    static QString exportOutlineFormat(const QString& path, const QString& selectedFilter,
                                       QString* resolvedPath = nullptr);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;

private slots:
    void newDocument();
    void openDocument();
    bool saveDocument();
    bool saveDocumentAs();
    /// Writes the model out as STL, OBJ or SketchUp. `.skp` models also open
    /// through File > Open and become an unsaved Workbench document.
    void exportGeometry();
    /// Writes the selected face, or flat part, as an SVG or DXF 2D outline.
    void exportOutline();
    /// Writes the parts document PDF: general view, exploded view, and one
    /// page per unique part, in a unit the user picks.
    void exportPartsDocument();
    void exportCutList();
    void exportSheetReport();
    void openLayout();
    void makeGroup();
    void makeComponent();
    void resetView();
    void zoomExtents();
    void onMeasurementsEntered();
    void onMeasurementTyped(const QString& text);
    void onMeasurementBackspace();
    void onMeasurementsEdited(const QString& text);
    void onUnitsChanged(int index);
    void refreshStatus();
    void refreshProperties();
    /// Shows a message in the status bar. A refusal is drawn in the warning
    /// colour, because a line about an action that did not happen must not read
    /// like the ordinary grey prompt.
    void showStatusMessage(const QString& text, int milliseconds, bool alert = false);
    void editPreferences();
    /// Writes a modified document's recovery snapshot on the auto-save timer.
    /// Silent on failure: a background save must not put a dialog over the canvas.
    void autoSave();
    void toolGuide();
    void about();

private:
    void createActions();
    void createMenus();
    /// The docked bar under the menu bar: file commands, undo and redo, and fit.
    void createMainToolBar();
    /// The floating tool palette over the viewport.
    void createToolBar();
    void createToolActions();
    void layoutToolPalette();
    /// Shows no tool while a camera mode is armed, and restores the selected
    /// tool when the mode ends.
    void syncToolPaletteWithCameraMode();
    void updateActivePaletteTool(ToolKind tool);
    void createSidePanels();
    void layoutSidePanels();
    void createBottomBar();
    /// The row of main tool icons an empty right-click on the canvas opens. It
    /// is built from the palette's own actions, so a button and the tool it arms
    /// cannot go out of step with the floating palette.
    void showQuickToolsMenu(const QPoint& globalPosition);
    void setProjection(bool orthographic);
    void activateTool(ToolKind tool);
    /// Shows the last side panel that was open, or hides whichever one is. One
    /// key for the whole right-hand column rather than one key per card.
    void toggleSidePanels();
    void setPropertiesVisible(bool visible);
    void setCollectionsVisible(bool visible);
    void setScenesVisible(bool visible);
    void setFinishVisible(bool visible);
    void setJointsVisible(bool visible);
    void setBoardsVisible(bool visible);
    void setRouterVisible(bool visible);
    void refreshCollections();
    /// Copy is offered when a face is selected, paste when the clipboard holds
    /// something; both are re-read whenever the selection or the model changes.
    void updateEditActions();
    void updateMeasurementPreview();
    /// Shows the save confirmation over the canvas: the manual save and the
    /// background auto-save share one toast, so a save is always acknowledged
    /// the same way.
    void showSaveToast(const QString& message);
    void layoutSaveToast();
    /// Camera speed, display toggles and tool keys, saved with QSettings under
    /// the application's own organisation and name.
    void loadPreferences();
    void savePreferences() const;
    /// Hands the stored translucency to the two bars that use it: the command
    /// bar paints from the application stylesheet, the tool palette from its own
    /// paintEvent, so both are restyled from the one number.
    void applyChromeTranslucency();
    /// Applies the current theme choice to the whole window: the application
    /// sheet and palette, then the surfaces that carry their own stylesheets.
    /// Used for a choice made in Preferences and for the system's scheme moving
    /// while the choice is Follow the system.
    void applyInterfaceTheme();
    /// Hands the canvas its colours for the resolved theme: the light grey
    /// backdrop and dark line work in a light theme, a dark slate and light
    /// line work in a dark one. Called from startup and from every theme change,
    /// because Follow the system can flip it while running.
    void applyCanvasTheme();
    /// Redraws every icon in the theme's glyph ink. A pixmap icon carries the
    /// colour it was painted with, so the theme cannot reach it any other way.
    void refreshIcons();
    /// Shows, moves or turns off the section plane. The plane spans the model's
    /// bounds on the chosen axis and is not part of the document, so it is not
    /// saved and does not touch the undo history.
    void setSectionAxis(int axis);
    void updateSectionStrip();
    /// Starts, restarts or stops the auto-save timer to match the preference.
    void applyAutoSaveInterval();
    /// Applies tool keys to the palette actions and keeps their tooltips in
    /// step. `shortcuts` is (tool name, key sequence) in palette order.
    void applyToolShortcuts(const QVector<QPair<QString, QString>>& shortcuts);
    /// The keys the palette actions carry right now, and the built-in ones.
    QVector<QPair<QString, QString>> currentToolShortcuts() const;
    static QVector<QPair<QString, QString>> defaultToolShortcuts();

    /// True when the model has changed since it was last saved (or created).
    bool isModified() const;
    /// Offers to save before an action that would discard the model. Returns
    /// false when the user cancels.
    bool maybeSave();
    /// Stores the current view as this project's start-window preview. Best
    /// effort: a context that is not up yet simply leaves the old preview.
    void capturePreview();
    void updateWindowTitle();
    /// Brings the Joints card's fields and mate box in line with the tool.
    void syncJointsPanel();

    /// Owns the document and the tool state machines for the window.
    std::unique_ptr<wb::DocumentController> controller_;
    Viewport* viewport_ = nullptr;
    PropertiesPanel* propertiesPanel_ = nullptr;
    CollectionsPanel* collectionsPanel_ = nullptr;
    LayoutWindow* layoutWindow_ = nullptr;
    ScenesPanel* scenesPanel_ = nullptr;
    FinishPanel* finishPanel_ = nullptr;
    JointsPanel* jointsPanel_ = nullptr;
    BoardsPanel* boardsPanel_ = nullptr;
    RouterPanel* routerPanel_ = nullptr;
    /// The material the Paint tool applies and the materials panel shows as
    /// checked. Kept by the shell so switching tools or documents does not lose
    /// the user's choice.
    wb::Material activeMaterial_;
    /// The icon rail on the right that reopens the side panels.
    QFrame* sidePalette_ = nullptr;
    /// The floating tool palette, a child of the viewport so it overlays the
    /// scene instead of taking a column of its own.
    QFrame* toolPalette_ = nullptr;
    QFrame* moreToolsPalette_ = nullptr;
    /// Document revision at the last save, so "modified" is a comparison rather
    /// than a flag that some code path forgets to clear.
    std::uint64_t savedRevision_ = 0;
    /// Document revision the last recovery snapshot was written at, so an
    /// unchanged modified document is neither written nor announced again on
    /// every timer tick. Zero whenever the snapshot is cleared.
    std::uint64_t autoSavedRevision_ = 0;
    QGridLayout* paletteLayout_ = nullptr;
    QList<QToolButton*> paletteButtons_;
    QToolButton* moreToolsButton_ = nullptr;
    QToolButton* activeOverflowButton_ = nullptr;
    QList<QAction*> overflowToolActions_;
    QVBoxLayout* moreToolsLayout_ = nullptr;
    QScrollArea* moreToolsScroll_ = nullptr;
    QToolBar* mainToolBar_ = nullptr;
    QString currentPath_;
    /// Last text put in the status bar's mode label, to skip redundant relayouts.
    QString lastStatusLabel_;
    QLineEdit* measurements_ = nullptr;
    QComboBox* units_ = nullptr;
    /// The section-plane strip in the bottom bar, shown only while a plane is
    /// on. Its slider spans `sectionLow_..sectionHigh_` on the active axis.
    QWidget* sectionControls_ = nullptr;
    QSlider* sectionSlider_ = nullptr;
    QLabel* sectionValue_ = nullptr;
    /// The submenu's Off entry, so replacing the document can put the menu back
    /// in step with a plane that was turned off from code.
    QAction* sectionOffAct_ = nullptr;
    int sectionAxis_ = -1;
    double sectionLow_ = 0.0;
    double sectionHigh_ = 1.0;
    QLabel* modeLabel_ = nullptr;
    /// The bottom bar's live redraw-rate readout. It returns to `— FPS`
    /// after a moment without redraws, so it never looks frozen in View mode.
    QLabel* fpsLabel_ = nullptr;
    QTimer* fpsIdleTimer_ = nullptr;
    /// The label a refusal is written into, at the left of the status bar where
    /// messages go.
    QLabel* alertLabel_ = nullptr;
    QFrame* saveToast_ = nullptr;
    QLabel* saveToastIcon_ = nullptr;
    QLabel* saveToastText_ = nullptr;
    QTimer* saveToastTimer_ = nullptr;
    /// Bumped for every refusal shown, so a timer for an older one cannot hide a
    /// newer message.
    int alertGeneration_ = 0;
    /// Tool shortcuts, disabled while the Text tool is running so letters can
    /// be typed into a label instead of switching tools.
    QList<QAction*> shortcutActions_;
    /// Tool name -> palette action, and the key each tool answers to. The keys
    /// are settings, so they are read before the palette is built.
    QMap<QString, QAction*> toolActions_;
    QMap<QString, QString> toolShortcuts_;
    /// Whether the first show has already handed the keyboard to the viewport.
    bool canvasFocused_ = false;

    QAction* newAct_ = nullptr;
    QAction* openAct_ = nullptr;
    QAction* saveAct_ = nullptr;
    QAction* saveAsAct_ = nullptr;
    QAction* exportAct_ = nullptr;
    QAction* outlineAct_ = nullptr;
    QAction* partsPdfAct_ = nullptr;
    QAction* sheetReportAct_ = nullptr;
    QAction* layoutAct_ = nullptr;
    QAction* undoAct_ = nullptr;
    QAction* redoAct_ = nullptr;
    QAction* copyAct_ = nullptr;
    QAction* pasteAct_ = nullptr;
    QAction* exitAct_ = nullptr;
    QAction* perspectiveAct_ = nullptr;
    QAction* parallelAct_ = nullptr;
    QAction* zoomExtentsAct_ = nullptr;
    QAction* resetViewAct_ = nullptr;
    QAction* positionCameraAct_ = nullptr;
    QAction* lookAroundAct_ = nullptr;
    QAction* orbitAct_ = nullptr;
    QAction* walkAct_ = nullptr;
    QAction* sidePanelsAct_ = nullptr;
    QAction* propertiesAct_ = nullptr;
    QAction* collectionsAct_ = nullptr;
    QAction* scenesAct_ = nullptr;
    QAction* finishAct_ = nullptr;
    QAction* jointsAct_ = nullptr;
    QAction* boardsAct_ = nullptr;
    QAction* routerAct_ = nullptr;
    QAction* xrayAct_ = nullptr;
    QAction* sketchyEdgesAct_ = nullptr;
    QAction* sunShadowsAct_ = nullptr;
    QAction* hideRestAct_ = nullptr;
    QAction* referenceLinesAct_ = nullptr;
    QAction* cursorDotAct_ = nullptr;
    QAction* preferencesAct_ = nullptr;
    QAction* toolGuideAct_ = nullptr;
    QAction* aboutAct_ = nullptr;

    /// The interface language as stored in the settings ("en", "es"). It is read
    /// at start and written when Preferences is accepted, but never applied to a
    /// running window: a widget's text is fixed when the widget is built, so the
    /// change lands at the next start.
    QString language_ = QStringLiteral("en");

    /// Which side card the panel key reopens: 0 Properties, 1 Groups &
    /// Components, 2 Materials, 3 Joints, 4 Scenes, 5 Boards. Properties is
    /// the default, since it is also the card that starts open.
    int lastSidePanel_ = 0;
    /// The project unit read from the settings, applied once the bottom bar and
    /// its unit list exist.
    wb::Unit startupUnit_ = wb::Unit::Millimeter;

    /// How much of what is behind the command bar and the tool palette shows
    /// through, as a percentage: 0 draws both solid. Read from the settings at
    /// start, changed in Preferences, and applied to both at once.
    int chromeTranslucency_ = kDefaultChromeTranslucency;

    /// The interface theme the settings ask for: Workbench's light or dark, or the
    /// system's own choice. Read at start, changed in Preferences, and applied to
    /// the running window rather than kept for the next start.
    ThemeChoice themeChoice_ = kDefaultThemeChoice;

    /// Writes the open document to its own file every `autoSaveMinutes_`
    /// minutes; nullptr until the constructor has built it.
    QTimer* autoSaveTimer_ = nullptr;
    /// Whether the auto-save timer runs, and how often. Read at start, both set
    /// in Preferences; the timer is only started while it is enabled.
    bool autoSaveEnabled_ = true;
    int autoSaveMinutes_ = kDefaultAutoSaveMinutes;
    bool autoSaveNotificationEnabled_ = true;
};
