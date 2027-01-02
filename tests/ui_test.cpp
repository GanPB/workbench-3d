#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QImage>
#include <QPainter>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFrame>
#include <QFontMetrics>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMovie>
#include <QPixmap>
#include <QPushButton>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QScrollArea>
#include <QScrollBar>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions_3_3_Core>
#include <QSettings>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyleOptionViewItem>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QWidgetAction>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>

#include "io/document_io.h"
#include "model/document.h"
#include "render/JointLabels.h"
#include "render/MaterialPreview.h"
#include "render/Viewport.h"
#include "ui/AppStyle.h"
#include "ui/CollectionsPanel.h"
#include "ui/ScenesPanel.h"
#include "ui/MainWindow.h"
#include "ui/PreferencesDialog.h"
#include "ui/FinishPanel.h"
#include "ui/BoardsPanel.h"
#include "ui/JointsPanel.h"
#include "ui/RouterPanel.h"
#include "ui/PartsDocument.h"
#include "ui/Kerf.h"
#include "ui/LayoutWindow.h"
#include "ui/SheetLayoutWindow.h"
#include "ui/StockLayoutWindow.h"
#include "ui/ProjectLibrary.h"
#include "ui/PropertiesPanel.h"
#include "ui/StartWindow.h"
#include "units/units.h"

namespace {

int failures = 0;

/// True when this machine can create a GL 3.3 core offscreen context. The parts
/// PDF still images and the 3D sheet view need one; the Windows runner's raster
/// offscreen plugin has none, so checks that draw through OpenGL are skipped
/// there instead of failing.
bool openGlAvailable()
{
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QOffscreenSurface surface;
    surface.setFormat(format);
    surface.create();
    if (!surface.isValid()) return false;
    QOpenGLContext context;
    context.setFormat(format);
    if (!context.create() || !context.makeCurrent(&surface)) return false;
    QOpenGLFunctions_3_3_Core functions;
    const bool ok = functions.initializeOpenGLFunctions();
    context.doneCurrent();
    return ok;
}

/// Set WB_TEST_TRACE=1 to have every check named as it completes, not only the
/// ones that fail. A check that hangs -- as the shell checks did on the Windows
/// runner -- prints nothing at all otherwise, so the log cannot say which one.
/// The Windows job sets it; a normal run stays quiet.
bool tracing = false;

void checkFailed(const char* what, const char* file, int line)
{
    std::printf("ui_test: FAILED %s (%s:%d)\n", what, file, line);
    ++failures;
}
#define check(condition, what) do { \
    if (tracing) std::printf("ui_test: ok - %s\n", what); \
    if (!(condition)) checkFailed((what), __FILE__, __LINE__); \
} while (0)

/// Runs `action` once the modal Add stock window opens, stopping the wait and
/// deleting the timer afterwards. A watchdog keeps a missing window from
/// leaking the timer into the rest of the run.
void scheduleAddStockDialog(const std::function<void(QDialog*)>& action)
{
    auto* timer = new QTimer(qApp);
    timer->setInterval(5);
    QObject::connect(timer, &QTimer::timeout, timer,
                     [timer, action, tries = 0]() mutable {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!dialog || dialog->objectName() != QLatin1String("addStockDialog")) {
            if (++tries > 400) {
                timer->stop();
                timer->deleteLater();
            }
            return;
        }
        timer->stop();
        timer->deleteLater();
        action(dialog);
    });
    timer->start();
}

void acceptAddStockDialog(QDialog* dialog)
{
    auto* button = dialog->findChild<QPushButton*>(QStringLiteral("addStockConfirmButton"));
    if (button)
        button->click();
    else
        dialog->accept();
}

void cancelAddStockDialog(QDialog* dialog)
{
    auto* button = dialog->findChild<QPushButton*>(QStringLiteral("addStockCancelButton"));
    if (button)
        button->click();
    else
        dialog->reject();
}

}  // namespace

/// The window as a whole: it is built, its command bar is there, and a document
/// opens into it. The viewport only makes a GL context when it is shown, so this
/// needs no display — and it is the only check that runs the shell's own wiring.
int main(int argc, char** argv)
{
    // Unbuffered: when a check hangs the runner kills the process, and anything
    // still sitting in the stdout buffer is lost with it.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    tracing = qEnvironmentVariableIsSet("WB_TEST_TRACE");

    QApplication app(argc, argv);
    const bool glAvailable = openGlAvailable();

    // The window reads and writes QSettings while it is being built, so those go
    // to a scratch directory rather than to the machine's real settings.
    QTemporaryDir scratch;
    check(scratch.isValid(), "a scratch directory for the settings");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch.path());
    QCoreApplication::setApplicationName(QStringLiteral("Workbench"));
    QCoreApplication::setOrganizationName(QStringLiteral("Workbench"));
    // Recovery snapshots go to the scratch directory as well, never to the
    // machine's real per-user data directory.
    qputenv("WB_RECOVERY_DIR", scratch.filePath(QStringLiteral("recovery")).toUtf8());

    // Building the shell is the check that matters: loading the preferences
    // raises a status message, and that once reached a label the constructor had
    // not made yet, so every start crashed (session 135).
    MainWindow window;
    check(window.viewport() != nullptr, "the shell builds with a viewport");
    check(window.statusBar() != nullptr, "the window has a status bar");

    // A window opened taller than the screen put its lower half out of reach on
    // a laptop panel or a scaled desktop; the intended size is now a ceiling.
    check(MainWindow::firstWindowSize(QSize(1920, 1040)) == QSize(1280, 800),
          "a large screen gets the intended window size");
    check(MainWindow::firstWindowSize(QSize(1366, 728)) == QSize(1280, 728),
          "a short screen shrinks the window to fit");
    check(MainWindow::firstWindowSize(QSize()) == QSize(1280, 800),
          "an unknown screen keeps the intended size");

    {
        QString resolved;
        check(MainWindow::exportModelFormat(QStringLiteral("model"),
                                            QStringLiteral("SketchUp model (*.skp)"),
                                            &resolved) == QStringLiteral("skp") &&
                  resolved == QStringLiteral("model.skp"),
              "the SketchUp filter appends .skp to an unnamed export");
        check(MainWindow::exportModelFormat(QStringLiteral("model"),
                                            QStringLiteral("Modelo de SketchUp (*.skp)"),
                                            &resolved) == QStringLiteral("skp") &&
                  resolved == QStringLiteral("model.skp"),
              "the translated SketchUp filter also appends .skp");
        check(MainWindow::exportModelFormat(QStringLiteral("model"),
                                            QStringLiteral("Wavefront OBJ (*.obj)"),
                                            &resolved) == QStringLiteral("obj") &&
                  resolved == QStringLiteral("model.obj"),
              "the OBJ filter appends .obj");
        check(MainWindow::exportModelFormat(QStringLiteral("model"),
                                            QStringLiteral("STL, binary (*.stl)"),
                                            &resolved) == QStringLiteral("stl") &&
                  resolved == QStringLiteral("model.stl"),
              "the STL filter appends .stl");
        check(MainWindow::exportModelFormat(QStringLiteral("model.obj"),
                                            QStringLiteral("SketchUp model (*.skp)"),
                                            &resolved) == QStringLiteral("obj") &&
                  resolved == QStringLiteral("model.obj"),
              "a typed extension wins over the selected filter");
        check(MainWindow::exportOutlineFormat(QStringLiteral("part"),
                                              QStringLiteral("SVG outline (*.svg)"),
                                              &resolved) == QStringLiteral("svg") &&
                  resolved == QStringLiteral("part.svg"),
              "the SVG outline filter appends .svg");
        check(MainWindow::exportOutlineFormat(QStringLiteral("part"),
                                              QStringLiteral("Contorno DXF (*.dxf)"),
                                              &resolved) == QStringLiteral("dxf") &&
                  resolved == QStringLiteral("part.dxf"),
              "the translated DXF outline filter appends .dxf");
        check(MainWindow::exportOutlineFormat(QStringLiteral("part.dxf"),
                                              QStringLiteral("SVG outline (*.svg)"),
                                              &resolved) == QStringLiteral("dxf") &&
                  resolved == QStringLiteral("part.dxf"),
              "a typed .dxf suffix selects DXF for an outline");
    }

    QToolBar* bar = window.findChild<QToolBar*>(QStringLiteral("mainToolBar"));
    check(bar != nullptr, "the command bar is there");
    if (bar) {
        int commands = 0;
        int tools = 0;
        bool everyCommandHasAnIcon = true;
        for (QAction* action : bar->actions()) {
            if (action->isSeparator()) continue;
            ++commands;
            if (action->isCheckable()) ++tools;
            if (action->icon().isNull()) everyCommandHasAnIcon = false;
        }
        // Save, Save As, Undo, Redo, Zoom Extents, X-ray, Position Camera, Look
        // Around, Orbit and Walk are commands; View, Joint, Board and Paint
        // share the bar as tools; the other sixteen tools float over the canvas.
        check(commands == 10 + 5, "the bar holds its commands, View, Joint, Board, Router and Paint");
        check(tools == 10,
              "the display toggle, camera modes and View/Joint/Board/Router/Paint are checkable");
        check(everyCommandHasAnIcon, "every entry on the bar has an icon");
        auto* xray = window.findChild<QAction*>(QStringLiteral("xrayAction"));
        check(xray != nullptr && bar->actions().contains(xray),
              "X-ray is on the command bar");
        check(xray != nullptr && xray->isCheckable() &&
                  xray->shortcut() == QKeySequence(QStringLiteral("Ctrl+Shift+X")),
              "X-ray is a checkable command with its shortcut");
        if (xray) {
            const bool wasOn = xray->isChecked();
            xray->trigger();
            check(window.viewport()->xray() == !wasOn,
                  "the command-bar X-ray button switches the viewport");
            xray->trigger();
            check(window.viewport()->xray() == wasOn,
                  "the command-bar X-ray button toggles back");
        }
    }
    QWidget* palette = window.findChild<QWidget*>(QStringLiteral("toolPalette"));
    check(palette != nullptr, "the floating tool palette is present");
    int floatingTools = 0;
    for (QToolButton* button : palette ? palette->findChildren<QToolButton*>()
                                       : QList<QToolButton*>{}) {
        QAction* action = button->defaultAction();
        if (action && action->isCheckable()) ++floatingTools;
    }
    check(floatingTools == 9, "eight common tools and one active overflow tool occupy the column");
    auto* moreTools = palette ? palette->findChild<QToolButton*>(QStringLiteral("moreToolsButton"))
                              : nullptr;
    auto* morePalette = window.findChild<QWidget*>(QStringLiteral("moreToolsPalette"));
    int overflowTools = 0;
    for (QToolButton* button : morePalette ? morePalette->findChildren<QToolButton*>()
                                          : QList<QToolButton*>{}) {
        QAction* action = button->defaultAction();
        if (action && action->isCheckable() &&
            button->toolButtonStyle() == Qt::ToolButtonTextBesideIcon)
            ++overflowTools;
    }
    check(moreTools && moreTools->arrowType() == Qt::DownArrow,
          "the palette ends with a down arrow for More tools");
    check(morePalette && overflowTools == 9,
          "More opens a neighboring scrollable list with icons and names");
    if (moreTools && morePalette) {
        moreTools->click();
        check(!morePalette->isHidden(), "the down arrow opens the neighboring tool list");
        moreTools->click();
        check(morePalette->isHidden(), "the down arrow closes the neighboring tool list");
    }

    // The window opens in View mode: no tool is running and the command bar says
    // so. Choosing Select leaves it, and choosing View goes back to the no-tool
    // state where the pointer does not pick or hover geometry.
    {
        QAction* viewAction = nullptr;
        QAction* selectAction = nullptr;
        if (bar) {
            for (QAction* action : bar->actions())
                if (action->text() == QStringLiteral("View")) viewAction = action;
        }
        for (QToolButton* button : palette ? palette->findChildren<QToolButton*>()
                                           : QList<QToolButton*>{}) {
            QAction* action = button->defaultAction();
            if (action && action->text() == QStringLiteral("Select")) selectAction = action;
        }
        check(viewAction != nullptr && bar && bar->actions().contains(viewAction),
              "the command bar offers View");
        check(selectAction != nullptr, "the palette offers Select");
        check(window.viewport()->tool() == ToolKind::None && viewAction &&
                  viewAction->isChecked() && !selectAction->isChecked(),
              "the window opens in View mode with View checked");
        if (viewAction && selectAction) {
            selectAction->trigger();
            check(window.viewport()->tool() == ToolKind::Select && selectAction->isChecked(),
                  "choosing Select leaves View mode");
            viewAction->trigger();
            check(window.viewport()->tool() == ToolKind::None && viewAction->isChecked() &&
                      !selectAction->isChecked(),
                  "choosing View returns to the no-tool mode");
        }
    }

    // Opening a document is the path the crash was first reported against.
    wb::Document document;
    const QString path = scratch.filePath(QStringLiteral("ui-test.wb"));
    std::string error;
    check(wb::saveDocumentFile(document, path.toStdString(), &error),
          "a document is written to the scratch directory");
    check(window.openProject(path), "the window opens that document");
    check(window.document().mesh().faceCount() == 0,
          "the opened document is the empty one that was written");

    // Selecting the Text tool used to take every tool key away for as long as the
    // tool ran, so it could only be left with the mouse. The keys must stand down
    // only while a label's box is open.
    QAction* textAction = nullptr;
    QAction* selectAction = nullptr;
    for (QToolButton* button : window.findChildren<QToolButton*>()) {
        QAction* action = button->defaultAction();
        if (!action) continue;
        if (action->text().contains(QStringLiteral("Text"))) textAction = action;
        if (action->text().contains(QStringLiteral("Select"))) selectAction = action;
    }
    check(textAction != nullptr && selectAction != nullptr,
          "the palette offers Text and Select");
    if (textAction && selectAction) {
        const QKeySequence selectKey = selectAction->shortcut();
        check(!selectKey.isEmpty(), "Select has a key to switch to it");
        textAction->trigger();
        check(window.viewport()->tool() == ToolKind::Text, "the Text tool is running");
        auto* activeOverflow = palette->findChild<QToolButton*>(
            QStringLiteral("activeOverflowToolButton"));
        check(activeOverflow && activeOverflow->defaultAction() == textAction,
              "the last palette slot follows an active tool from More");
        check(selectAction->shortcut() == selectKey,
              "choosing Text leaves the other tool keys alone");
    }

    // A card shows the choice its own tool will use. Leaving the Joint tool or
    // the Paint tool for Select used to leave one button lit on the right, as if
    // the new tool had that preset or swatch chosen.
    {
        QAction* jointAction = nullptr;
        QAction* paintAction = nullptr;
        QAction* backToSelect = nullptr;
        for (QToolButton* button : window.findChildren<QToolButton*>()) {
            QAction* action = button->defaultAction();
            if (!action) continue;
            if (action->text().contains(QStringLiteral("Joint"))) jointAction = action;
            if (action->text().contains(QStringLiteral("Paint"))) paintAction = action;
            if (action->text().contains(QStringLiteral("Select"))) backToSelect = action;
        }
        check(jointAction != nullptr && paintAction != nullptr && backToSelect != nullptr,
              "the bar offers Joint, Paint and Select");

        const auto chosen = [](QWidget* panel) {
            int count = 0;
            for (QPushButton* button : panel->findChildren<QPushButton*>())
                if (button->isCheckable() && button->isChecked()) ++count;
            return count;
        };

        auto* joints = window.findChild<JointsPanel*>();
        check(joints != nullptr, "the Joints card is part of the window");
        if (joints && jointAction && backToSelect) {
            jointAction->trigger();
            check(chosen(joints) == 1, "the Joints card shows its preset while the tool runs");
            backToSelect->trigger();
            check(chosen(joints) == 0, "choosing another tool leaves no preset chosen");
            auto* widthField = joints->findChild<QDoubleSpinBox*>(QStringLiteral("jointWidth"));
            check(widthField != nullptr && widthField->isVisibleTo(joints),
                  "leaving Joint for Select keeps its fields on the card");
        }

        auto* finish = window.findChild<FinishPanel*>();
        check(finish != nullptr, "the Materials card is part of the window");
        if (finish && paintAction && backToSelect) {
            paintAction->trigger();
            check(chosen(finish) == 1, "the Materials card shows its swatch while Paint runs");
            backToSelect->trigger();
            check(chosen(finish) == 0, "leaving Paint leaves no swatch chosen");
        }
    }

    // An empty patch of canvas offers the tools a user reaches for next, as a row
    // of icons. The row is built from the palette's own actions, so a button and
    // the tool it arms cannot disagree with the floating palette. The menu is
    // built without being popped up, so the check never waits on a popup.
    {
        Viewport* canvas = window.viewport();
        QMenu* quickMenu = window.createQuickToolsMenu();
        check(quickMenu != nullptr, "an empty right-click offers the quick tools");
        if (quickMenu) {
            const QList<QToolButton*> buttons = quickMenu->findChildren<QToolButton*>();
            check(buttons.size() == 8, "the quick tools are one row of eight icons");
            QToolButton* lineButton = nullptr;
            for (QToolButton* button : buttons) {
                if (button->defaultAction() &&
                    button->defaultAction()->text() == QStringLiteral("Line"))
                    lineButton = button;
            }
            check(lineButton != nullptr, "the quick row includes the Line tool");
            if (lineButton) {
                lineButton->click();
                check(canvas->tool() == ToolKind::Line, "a quick tool button arms its tool");
                check(lineButton->isChecked(), "the armed quick tool reads as selected");
            }

            // The row is the addition; the commands an empty patch has always
            // offered stay in the menu, below it. The row is the first entry.
            const QList<QAction*> entries = quickMenu->actions();
            auto* rowAction = entries.isEmpty() ? nullptr : qobject_cast<QWidgetAction*>(entries.front());
            check(rowAction != nullptr && rowAction->defaultWidget() != nullptr &&
                      rowAction->defaultWidget()->objectName() ==
                          QStringLiteral("quickToolsRow"),
                  "the quick tools are the first entry in the menu");
            const auto offers = [&entries](const QString& text) {
                for (QAction* action : entries)
                    if (!action->isSeparator() && action->text() == text) return true;
                return false;
            };
            check(offers(QStringLiteral("Zoom Extents")),
                  "an empty right-click still offers Zoom Extents");
            check(offers(QStringLiteral("Reset View")),
                  "an empty right-click still offers Reset View");
            check(offers(QStringLiteral("Groups & Components…")),
                  "an empty right-click still opens Groups & Components");
            delete quickMenu;
        }
    }

    // The text tool's gesture, driven through the viewport's own mouse handling:
    // the first click places the point, the second the far end of the line, and
    // the box opens over that second click. Nothing in tools_test reaches this
    // wiring, and the window is never shown, so the box is checked for having
    // been shown rather than for painting.
    Viewport* viewport = window.viewport();

    // A side card has a minimum height the window can go below: Groups &
    // Components asks for 220 px while the column is `max(160, height - 44)`, so
    // the viewport at its own 240 px minimum leaves the card 196. That minimum
    // used to be handed to std::clamp as the lower bound with the smaller column
    // as the upper one, and libstdc++ aborts on an inverted range, which is what
    // took the window down after a resize with a card open.
    {
        QAction* collectionsAction = nullptr;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("G&roups & Components"))
                collectionsAction = action;
        }
        auto* panel = window.findChild<CollectionsPanel*>();
        check(collectionsAction != nullptr && panel != nullptr,
              "the Groups & Components card has a menu action to open it");
        if (collectionsAction && panel) {
            collectionsAction->setChecked(false);
            viewport->resize(400, 200);
            collectionsAction->setChecked(true);
            check(!panel->isHidden(), "a short window keeps the open card open");
            check(panel->height() <= viewport->height(),
                  "a short window shrinks the card to the room it has");
            collectionsAction->setChecked(false);
        }
    }

    // --- Scenes: the card saves the current camera and restores it ---------
    // The side card's Add button captures the viewport's own camera, and
    // clicking a saved row puts the camera back where it was, projection and
    // all.
    {
        QAction* scenesAction = nullptr;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("&Scenes")) scenesAction = action;
        }
        auto* panel = window.findChild<ScenesPanel*>();
        auto* list = panel ? panel->findChild<QListWidget*>() : nullptr;
        auto* add = panel ? panel->findChild<QPushButton*>(QStringLiteral("addScene")) : nullptr;
        check(scenesAction != nullptr && panel != nullptr && list != nullptr && add != nullptr,
              "the Scenes card and its menu action are wired into the shell");
        if (scenesAction && panel && list && add) {
            scenesAction->setChecked(true);
            check(!panel->isHidden(), "the Scenes menu action opens the card");
            panel->setDocument(&window.document());

            const std::size_t before = window.document().scenes().size();
            CameraView wanted;
            wanted.target = wb::Vec3(0.75, -1.25, 0.5);
            wanted.distance = 5.5;
            wanted.yaw = 0.35;
            wanted.pitch = 0.4;
            wanted.orthoHeight = 2.25;
            wanted.orthographic = true;
            check(viewport->camera().setView(wanted), "the viewport takes the scene's view");
            add->click();
            check(window.document().scenes().size() == before + 1,
                  "Add scene saves the current camera view");
            check(list->count() == static_cast<int>(window.document().scenes().size()),
                  "the new scene shows up in the card");

            // Move the camera somewhere else, then click the new row.
            viewport->camera().reset();
            const int lastRow = list->count() - 1;
            if (lastRow >= 0) {
                QMetaObject::invokeMethod(list, "itemClicked", Qt::DirectConnection,
                                          Q_ARG(QListWidgetItem*, list->item(lastRow)));
            }
            const CameraView restored = viewport->camera().view();
            check(restored.orthographic && std::abs(restored.distance - wanted.distance) < 1e-9 &&
                      std::abs(restored.target.x - wanted.target.x) < 1e-9 &&
                      std::abs(restored.target.y - wanted.target.y) < 1e-9 &&
                      std::abs(restored.target.z - wanted.target.z) < 1e-9,
                  "clicking a saved scene restores its camera view");

            // Put the shared camera back in its ordinary perspective state so
            // the later wheel and gesture checks start from a known view.
            viewport->camera().reset();
            viewport->camera().setOrthographic(false);
            viewport->refreshView();
            scenesAction->setChecked(false);
        }
    }

    // --- Display styles: sketchy edges and sun/shadows toggle the viewport --
    {
        QAction* sketchy = nullptr;
        QAction* sun = nullptr;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("Sketchy &Edges")) sketchy = action;
            if (action->text() == QStringLiteral("Sun and &Shadows")) sun = action;
        }
        check(sketchy != nullptr && sun != nullptr,
              "the Settings menu offers sketchy edges and sun/shadows");
        if (sketchy && sun) {
            const bool sketchyBefore = viewport->sketchyEdges();
            const bool sunBefore = viewport->sunShadows();
            sketchy->trigger();
            sun->trigger();
            check(viewport->sketchyEdges() != sketchyBefore,
                  "the sketchy-edges action switches the edge style");
            check(viewport->sunShadows() != sunBefore,
                  "the sun-and-shadows action switches shadow rendering");
            sketchy->trigger();
            sun->trigger();
            check(viewport->sketchyEdges() == sketchyBefore &&
                      viewport->sunShadows() == sunBefore,
                  "the display style actions toggle back");
        }
    }

    // --- Hide rest of model: settings action and edit-scoped render filter ---
    {
        QAction* hideRest = nullptr;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("Hide &Rest of Model")) hideRest = action;
        }
        check(hideRest != nullptr, "the Settings menu offers hide rest of model");
        Viewport* canvas = window.viewport();
        if (hideRest) {
            hideRest->setChecked(false);
            check(!canvas->hideRestOfModel(), "hide rest starts off");
            hideRest->trigger();
            check(canvas->hideRestOfModel(),
                  "the hide-rest action switches the viewport setting");
            check(canvas->hiddenRestComponent() < 0,
                  "outside a component edit nothing is filtered");

            wb::Document& doc = window.document();
            const int face = doc.mesh().faceCount();
            check(doc.addFace({wb::Vec3(40.0, 0.0, 0.0), wb::Vec3(42.0, 0.0, 0.0),
                               wb::Vec3(42.0, 2.0, 0.0), wb::Vec3(40.0, 2.0, 0.0)}),
                  "a face is there to make a component from");
            const int component = doc.createComponent({face}, "HiddenRest");
            check(component >= 0, "the face becomes a component");
            canvas->beginComponentEdit(component);
            check(canvas->hiddenRestComponent() == component,
                  "an open component edit filters the render when hide rest is on");
            canvas->endComponentEdit();
            check(canvas->hiddenRestComponent() < 0,
                  "leaving the edit restores the whole model");

            // Put the document back the way it was so later checks start clean.
            check(doc.undo(), "the test component is undone");
            check(doc.eraseFace(face), "the test face is cleared");
            canvas->selectFaces({});

            hideRest->trigger();
            check(!canvas->hideRestOfModel(), "the hide-rest action toggles back");
        }
    }

    viewport->resize(800, 600);
    viewport->setTool(ToolKind::Text);

    const auto clickAt = [viewport](const QPointF& at) {
        QMouseEvent press(QEvent::MouseButtonPress, at, at, Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QCoreApplication::sendEvent(viewport, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, at, at, Qt::LeftButton, Qt::NoButton,
                            Qt::NoModifier);
        QCoreApplication::sendEvent(viewport, &release);
    };

    const QPointF firstAt(400.0, 300.0);
    const QPointF secondAt(520.0, 340.0);
    clickAt(firstAt);
    check(viewport->findChild<QLineEdit*>(QStringLiteral("textEditor")) == nullptr,
          "the first click only places the point");
    clickAt(secondAt);

    QLineEdit* editor = viewport->findChild<QLineEdit*>(QStringLiteral("textEditor"));
    check(editor != nullptr, "releasing the text drag makes a box for the label");
    if (editor) {
        check(!editor->isHidden(), "the box is shown when the drag ends");

        // The box is centred on the end of the line, not on the point the drag
        // started from.
        const QPoint centre = editor->geometry().center();
        check(qAbs(centre.x() - secondAt.x()) <= 24 && qAbs(centre.y() - secondAt.y()) <= 24,
              "the box opens at the end of the line");
        check(qAbs(centre.x() - firstAt.x()) > 24, "the box is not at the line's start");

        editor->setText(QStringLiteral("Plate"));
        QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(editor, &enter);

        check(window.document().texts().size() == 1, "Enter places the label");
        check(window.document().texts().size() == 1 &&
                  window.document().texts().front().text == std::string("Plate"),
              "the label is the text that was typed");
        check(window.document().texts().size() == 1 &&
                  window.document().texts().front().hasLeader,
              "the label keeps the line as its leader");
        check(editor->isHidden(), "the box closes once the label is placed");
    }

    // A label is a hit target under the Select tool, so it can be picked and
    // deleted like geometry. The click lands in the middle of the label's box,
    // the same box the pick tests against.
    viewport->setTool(ToolKind::Select);
    const QFontMetrics labelMetrics{QFont()};
    const QPointF labelClick = labelMetrics.boundingRect(QStringLiteral("Plate"))
                                   .translated(secondAt.x() + 12.0, secondAt.y() - 10.0)
                                   .center();
    clickAt(labelClick);
    check(window.document().selection().texts.size() == 1,
          "clicking the label's box selects it");
    check(viewport->deleteSelection(), "Delete removes the selected label");
    check(window.document().texts().empty(), "the label is gone");
    check(viewport->undo(), "the delete is one undo step");
    check(window.document().texts().size() == 1, "undo brings the label back");

    // Rewriting a label happens in the same field, over the label, not in a
    // dialog: a double-click opens it carrying the current text.
    QMouseEvent doubleClick(QEvent::MouseButtonDblClick, labelClick, labelClick, Qt::LeftButton,
                            Qt::LeftButton, Qt::NoModifier);
    QCoreApplication::sendEvent(viewport, &doubleClick);
    if (editor) {
        check(!editor->isHidden(), "double-clicking a label opens the field over it");
        check(editor->text() == QStringLiteral("Plate"), "the field carries the label's text");
        editor->setText(QStringLiteral("Sign"));
        QKeyEvent commitEdit(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QCoreApplication::sendEvent(editor, &commitEdit);
        check(window.document().texts().size() == 1 &&
                  window.document().texts().front().text == std::string("Sign"),
              "Enter rewrites the label in place");
        check(editor->isHidden(), "and the field closes");
    }

    // A dimension made with the Tape Measure (Ctrl) is a hit target under the
    // Select tool, so it can be picked and deleted like a label. The click goes
    // through the viewport, where the pick happens — tools_test only calls
    // SelectTool::selectDimension directly.
    {
        wb::Document& doc = window.document();
        Camera& camera = viewport->camera();
        camera.setViewport(800, 600);
        camera.setTarget(wb::Vec3(0.5, 0.5, 0.0));
        camera.setDistance(3.0);

        glm::dvec2 startAt{0.0};
        glm::dvec2 endAt{0.0};
        glm::dvec2 liftAt{0.0};
        check(camera.project(wb::Vec3(0.0, 0.0, 0.0), startAt) &&
                  camera.project(wb::Vec3(1.0, 0.0, 0.0), endAt) &&
                  camera.project(wb::Vec3(0.5, 1.0, 0.0), liftAt),
              "the tape points project");

        const auto tapeClick = [viewport](const QPointF& at, Qt::KeyboardModifiers modifiers) {
            QMouseEvent press(QEvent::MouseButtonPress, at, at, Qt::LeftButton, Qt::LeftButton,
                              modifiers);
            QCoreApplication::sendEvent(viewport, &press);
            QMouseEvent release(QEvent::MouseButtonRelease, at, at, Qt::LeftButton,
                                Qt::NoButton, modifiers);
            QCoreApplication::sendEvent(viewport, &release);
        };

        viewport->setTool(ToolKind::TapeMeasure);
        tapeClick(QPointF(startAt.x, startAt.y), Qt::NoModifier);
        tapeClick(QPointF(endAt.x, endAt.y), Qt::ControlModifier);
        QMouseEvent hoverLift(QEvent::MouseMove, QPointF(liftAt.x, liftAt.y),
                              QPointF(liftAt.x, liftAt.y), Qt::NoButton, Qt::NoButton,
                              Qt::NoModifier);
        QCoreApplication::sendEvent(viewport, &hoverLift);
        tapeClick(QPointF(liftAt.x, liftAt.y), Qt::NoModifier);
        check(doc.dimensions().size() == 1, "the Ctrl tape click places a dimension");

        if (!doc.dimensions().empty()) {
            const int index = static_cast<int>(doc.dimensions().size()) - 1;
            const wb::Dimension placed = doc.dimensions().back();
            glm::dvec2 onLine{0.0};
            check(camera.project(placed.a + placed.offset + (placed.b - placed.a) * 0.5, onLine),
                  "the middle of the dimension line projects");

            viewport->setTool(ToolKind::Select);
            clickAt(QPointF(onLine.x, onLine.y));
            check(doc.selection().dimensions.size() == 1 &&
                      doc.selection().dimensions.front() == index,
                  "clicking the dimension selects it");
            check(viewport->deleteSelection(), "Delete removes the selected dimension");
            check(doc.dimensions().empty(), "the dimension is gone");
            check(viewport->undo(), "the delete is one undo step");
            check(doc.dimensions().size() == 1, "undo brings the dimension back");

            // The value drawn beside the line is a target as well: a click on
            // the box the number sits in picks the dimension, not the face
            // underneath, which is where a user aims when they want to delete it.
            // A vertical dimension's value is drawn level, so its box reaches
            // sideways past the line's own pick reach; the click lands there.
            clickAt(QPointF(4.0, 4.0));
            check(doc.addDimension(wb::Vec3(0.5, 0.5, 0.0), wb::Vec3(0.5, 0.5, 0.5),
                                   wb::Vec3(0.25, 0.0, 0.0)),
                  "the value test has a vertical dimension");
            const int vertical = static_cast<int>(doc.dimensions().size()) - 1;
            const wb::Dimension& tall = doc.dimensions().back();
            const wb::Vec3 tallMiddle = tall.a + tall.offset + (tall.b - tall.a) * 0.5;
            glm::dvec2 tallAt{0.0};
            check(camera.project(tallMiddle, tallAt), "the vertical value's midpoint projects");
            const QFontMetrics valueMetrics(viewport->font());
            const int valueText = valueMetrics.boundingRect(
                QString::fromStdString(wb::formatLength(tall.length(), viewport->unit()))).width();
            clickAt(QPointF(tallAt.x + valueText * 0.5 - 2.0, tallAt.y));
            check(doc.selection().dimensions.size() == 1 &&
                      doc.selection().dimensions.front() == vertical,
                  "clicking the value beside a vertical dimension selects it");
        }
    }

    // A rectangle is usually drawn with a press, a drag and a release, the same
    // gesture the circle and polygon take. Only the second press used to commit,
    // so dragging left the preview on screen and no face at all.
    {
        wb::Document& doc = window.document();
        check(doc.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                           wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
              "the drag test has a base face");
        check(doc.extrudeFace(0, 1.0) >= 0, "and a box to draw on");
        viewport->setTool(ToolKind::Rectangle);

        Camera& camera = viewport->camera();
        camera.setViewport(800, 600);  // the window is never shown, so resizeGL did not run
        camera.setTarget(wb::Vec3(0.5, 0.5, 0.5));
        camera.setDistance(2.0);
        glm::dvec2 from{0.0};
        glm::dvec2 to{0.0};
        check(camera.project(wb::Vec3(0.2, 0.2, 1.0), from) &&
                  camera.project(wb::Vec3(0.7, 0.7, 1.0), to),
              "the dragged rectangle's corners are on screen");

        const int before = doc.mesh().faceCount();
        const QPointF dragFrom(from.x, from.y);
        const QPointF dragTo(to.x, to.y);
        QMouseEvent press(QEvent::MouseButtonPress, dragFrom, dragFrom, Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(viewport, &press);
        check(doc.mesh().faceCount() == before,
              "the press only places the rectangle's first corner");
        QMouseEvent move(QEvent::MouseMove, dragTo, dragTo, Qt::NoButton, Qt::LeftButton,
                         Qt::NoModifier);
        QCoreApplication::sendEvent(viewport, &move);
        QMouseEvent release(QEvent::MouseButtonRelease, dragTo, dragTo, Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(viewport, &release);
        check(doc.mesh().faceCount() == before + 1,
              "releasing the dragged rectangle creates the face");
        viewport->setTool(ToolKind::Select);
    }

    // Auto-save writes a recovery snapshot, separate from the user's file, with no
    // dialog. The timer is private and would take minutes, so the slot it fires is
    // called the way the timer would.
    check(window.document().texts().size() == 1, "the canvas has the label to save");
    std::string reloadError;
    check(QMetaObject::invokeMethod(&window, "autoSave"), "the auto-save runs");
    wb::Document originalFile;
    check(wb::loadDocumentFile(originalFile, path.toStdString(), &reloadError),
          "the document's own file can still be read after the auto-save");
    check(originalFile.texts().empty(),
          "the auto-save leaves the user's document file untouched");
    const std::vector<wb::RecoverySnapshot> snapshots = window.recoverySnapshots();
    check(snapshots.size() == 1, "the auto-save writes one recovery snapshot");
    if (!snapshots.empty()) {
        check(snapshots.front().originalPath == path.toStdString(),
              "the snapshot remembers the original document path");
        check(QFileInfo(QString::fromStdString(snapshots.front().snapshotPath))
                      .absoluteFilePath() != QFileInfo(path).absoluteFilePath(),
              "the snapshot is a separate file from the document");
        wb::Document snapshotDocument;
        check(wb::loadRecoverySnapshot(snapshots.front(), snapshotDocument, &reloadError),
              "the recovery snapshot can be read back");
        check(snapshotDocument.texts().size() == 1 &&
                  !snapshotDocument.texts().empty() &&
                  snapshotDocument.texts().front().text == std::string("Sign"),
              "the recovery snapshot holds the label that was on the canvas");
    }
    check(!QFileInfo::exists(path + QStringLiteral(".bak")),
          "auto-save no longer writes a backup beside the document");

    // A timer tick with nothing changed since the last recovery copy writes
    // nothing and shows no toast.
    {
        auto* toastText = window.findChild<QLabel*>(QStringLiteral("saveToastText"));
        check(toastText != nullptr, "the window has its save toast text");
        if (toastText) {
            toastText->setText(QStringLiteral("unchanged"));
            check(QMetaObject::invokeMethod(&window, "autoSave"),
                  "the idle auto-save tick runs");
            check(toastText->text() == QStringLiteral("unchanged"),
                  "an idle auto-save tick shows no notification");
            wb::Document& doc = window.document();
            check(doc.addText(wb::Vec3(4.0, 4.0, 0.0), "Changed"),
                  "the auto-save test changes the document");
            check(QMetaObject::invokeMethod(&window, "autoSave"),
                  "the auto-save after a change runs");
            check(toastText->text().startsWith(QStringLiteral("Auto-saved")),
                  "an auto-save with a change shows the notification");
            check(doc.eraseText(static_cast<int>(doc.texts().size()) - 1),
                  "the auto-save test removes its added label");
        }
    }

    // A manual save writes the document itself and confirms itself over the
    // canvas: the same toast as the background write, reading "Saved <file>"
    // rather than "Auto-saved".
    {
        check(QMetaObject::invokeMethod(&window, "saveDocument"), "the manual save runs");
        auto* toast = window.findChild<QFrame*>(QStringLiteral("saveToast"));
        auto* toastText = window.findChild<QLabel*>(QStringLiteral("saveToastText"));
        check(toast != nullptr && toastText != nullptr, "the window has its save toast");
        if (toast && toastText) {
            check(!toast->isHidden(), "saving shows the confirmation toast");
            check(toastText->text() ==
                      QStringLiteral("Saved %1").arg(QFileInfo(path).fileName()),
                  "the toast names the file that was saved");
        }
        wb::Document saved;
        check(wb::loadDocumentFile(saved, path.toStdString(), &reloadError),
              "the manually saved file can be read back");
        check(saved.texts().size() == 1 && !saved.texts().empty() &&
                  saved.texts().front().text == std::string("Sign"),
              "the manual save writes the label to the document's file");
        check(window.recoverySnapshots().empty(),
              "a successful save removes the recovery snapshot");
        if (!snapshots.empty())
            check(!QFileInfo::exists(QString::fromStdString(snapshots.front().snapshotPath)),
                  "the recovery file is gone after saving");
    }

    // A crash leaves the recovery snapshot behind: the next window can restore
    // it as an unsaved document bearing the original path, without touching the
    // original project file.
    {
        wb::Document& doc = window.document();
        check(doc.addText(wb::Vec3(2.0, 2.0, 0.0), "Recovered"),
              "the crash test adds an unsaved label");
        check(QMetaObject::invokeMethod(&window, "autoSave"), "the crash test auto-saves");
        const std::vector<wb::RecoverySnapshot> pending = window.recoverySnapshots();
        check(pending.size() == 1, "a recovery snapshot is waiting");
        if (!pending.empty()) {
            // Work done after the snapshot is lost in a crash; the snapshot wins.
            check(doc.addText(wb::Vec3(3.0, 3.0, 0.0), "After snapshot"),
                  "more work is added after the snapshot");
            QString restoreError;
            check(window.restoreRecoverySnapshot(pending.front(), &restoreError),
                  "the waiting recovery snapshot is restored");
            check(window.document().texts().size() == 2 &&
                      window.document().texts().back().text == std::string("Recovered"),
                  "the restored document holds the snapshot's work");
            check(window.windowTitle().contains(QStringLiteral("*")),
                  "recovered work opens marked as unsaved");
            wb::Document kept;
            check(wb::loadDocumentFile(kept, path.toStdString(), &reloadError) &&
                      kept.texts().size() == 1,
                  "restoring does not touch the original project file");
            check(window.recoverySnapshots().empty(),
                  "restoring consumes the recovery snapshot");
            // Put the document back the way later checks expect it.
            check(window.document().eraseText(1), "the recovered test label is removed");
            check(QMetaObject::invokeMethod(&window, "saveDocument"),
                  "the restored document is saved clean again");
        }
    }

    // Auto-save can be switched off, and an off switch must not leave an interval
    // to choose on the page: the row goes with it.
    PreferencesDialog preferences(PreferencesDialog::Settings{}, &window);
    {
        // The Camera page sits in a scroll area: it keeps the height its contents
        // need, and a dialog made shorter scrolls the page instead of pressing
        // the Speed fields and Direction switches into each other.
        auto* cameraScroll =
            preferences.findChild<QScrollArea*>(QStringLiteral("preferencePageScroll"));
        check(cameraScroll != nullptr && cameraScroll->widgetResizable(),
              "the Camera page scrolls instead of squeezing its settings");
    }
    {
        // Shown at the smallest size the dialog allows, the page keeps its
        // height and its groups stay one under the other without overlapping.
        PreferencesDialog smallest(PreferencesDialog::Settings{}, nullptr);
        auto* pages = smallest.findChild<QStackedWidget*>(QStringLiteral("preferencePageStack"));
        auto* pageList = smallest.findChild<QListWidget*>(QStringLiteral("preferencePages"));
        auto* cameraScroll =
            smallest.findChild<QScrollArea*>(QStringLiteral("preferencePageScroll"));
        auto* cameraContent =
            smallest.findChild<QWidget*>(QStringLiteral("cameraPageContent"));
        auto* orbit = smallest.findChild<QDoubleSpinBox*>(QStringLiteral("orbitSpeed"));
        auto* pan = smallest.findChild<QDoubleSpinBox*>(QStringLiteral("panSpeed"));
        auto* zoom = smallest.findChild<QDoubleSpinBox*>(QStringLiteral("zoomSpeed"));
        auto* invertOrbit = smallest.findChild<QCheckBox*>(QStringLiteral("invertOrbit"));
        auto* invertPan = smallest.findChild<QCheckBox*>(QStringLiteral("invertPan"));
        auto* invertZoom = smallest.findChild<QCheckBox*>(QStringLiteral("invertZoom"));
        auto* pointer = smallest.findChild<QComboBox*>(QStringLiteral("pointerDevice"));
        auto* rounding = smallest.findChild<QCheckBox*>(QStringLiteral("lengthRounding"));
        const bool complete = pages && pageList && cameraScroll && cameraContent && orbit && pan &&
                              zoom && invertOrbit && invertPan && invertZoom && pointer && rounding;
        check(complete, "the Camera page carries its speed fields and direction switches");
        if (complete) {
            pageList->setCurrentRow(pages->indexOf(cameraScroll->parentWidget()));
            smallest.resize(smallest.minimumSize());
            smallest.show();
            QCoreApplication::processEvents();
            QCoreApplication::processEvents();

            const bool pageKeepsItsHeight =
                cameraContent->height() >= cameraContent->minimumSizeHint().height();
            // A row ends above the next one: the three speed fields, the three
            // switches, and the four groups that hold them.
            const auto ordered = [](QWidget* above, QWidget* below) {
                return above->geometry().bottom() < below->y();
            };
            QWidget* speedBox = orbit->parentWidget();
            QWidget* directionBox = invertOrbit->parentWidget();
            QWidget* pointerBox = pointer->parentWidget();
            QWidget* drawingBox = rounding->parentWidget();
            const bool rowsApart =
                ordered(orbit, pan) && ordered(pan, zoom) && ordered(invertOrbit, invertPan) &&
                ordered(invertPan, invertZoom) && ordered(speedBox, directionBox) &&
                ordered(directionBox, pointerBox) && ordered(pointerBox, drawingBox);
            check(pageKeepsItsHeight && rowsApart,
                  "at the smallest size, Speed and Direction keep their height and stay apart");
            smallest.hide();
        }
    }
    auto* autoSaveSwitch = preferences.findChild<QCheckBox*>(QStringLiteral("autoSaveEnabled"));
    auto* autoSaveInterval = preferences.findChild<QComboBox*>(QStringLiteral("autoSaveMinutes"));
    check(autoSaveSwitch != nullptr && autoSaveInterval != nullptr,
          "Saving offers a switch and an interval");
    if (autoSaveSwitch && autoSaveInterval) {
        check(autoSaveSwitch->isChecked(), "auto-save is on by default");
        check(!autoSaveInterval->isHidden(), "the interval shows while auto-save is on");
        autoSaveSwitch->setChecked(false);
        check(autoSaveInterval->isHidden(), "turning auto-save off hides the interval");
        autoSaveSwitch->setChecked(true);
        check(!autoSaveInterval->isHidden(), "turning it back on shows the interval again");
    }

    // Gesture direction is three independent switches, and all three start off
    // so the camera keeps the sense it has always had.
    {
        auto* invertOrbit = preferences.findChild<QCheckBox*>(QStringLiteral("invertOrbit"));
        auto* invertPan = preferences.findChild<QCheckBox*>(QStringLiteral("invertPan"));
        auto* invertZoom = preferences.findChild<QCheckBox*>(QStringLiteral("invertZoom"));
        check(invertOrbit && invertPan && invertZoom,
              "Camera offers invert switches for orbit, pan and zoom");
        if (invertOrbit && invertPan && invertZoom) {
            check(!invertOrbit->isChecked() && !invertPan->isChecked() &&
                      !invertZoom->isChecked(),
                  "the invert switches are off by default");
            invertOrbit->setChecked(true);
            check(preferences.settings().invertOrbit,
                  "an inverted orbit is returned by the dialog");
            check(!preferences.settings().invertPan && !preferences.settings().invertZoom,
                  "the other two gestures stay uninverted");
        }
    }

    // The interface theme is one table of colours for the whole chrome, and the
    // palette moves with it: a field a platform style paints itself has to follow
    // the theme, or a dark window would keep white inputs. The editor is not part
    // of it.
    {
        PreferencesDialog lightPreferences(PreferencesDialog::Settings{}, &window);
        auto* theme =
            lightPreferences.findChild<QComboBox*>(QStringLiteral("uiTheme"));
        auto* paletteCombo =
            lightPreferences.findChild<QComboBox*>(QStringLiteral("uiPalette"));
        check(theme != nullptr && paletteCombo != nullptr,
              "Display offers an appearance and a palette");
        if (theme && paletteCombo) {
            check(theme->currentData().toString() == QStringLiteral("light"),
                  "the interface starts on the light theme");
            check(theme->findData(QStringLiteral("system")) >= 0,
                  "the theme can follow the system");
            check(theme->count() == 3,
                  "the appearance list has only Light, Dark and Follow the system");
            check(paletteCombo->count() == 8,
                  "the palette list has the classic and seven named palettes");
            check(paletteCombo->findData(QStringLiteral("classic")) >= 0 &&
                      paletteCombo->findData(QStringLiteral("rose")) >= 0,
                  "the palette list carries every palette");
            theme->setCurrentIndex(theme->findData(QStringLiteral("dark")));
            check(lightPreferences.settings().theme == QStringLiteral("dark"),
                  "choosing Dark is what the dialog returns");
            theme->setCurrentIndex(theme->findData(QStringLiteral("system")));
            check(lightPreferences.settings().theme == QStringLiteral("system"),
                  "choosing Follow the system is what the dialog returns");
            paletteCombo->setCurrentIndex(
                paletteCombo->findData(QStringLiteral("amber")));
            check(lightPreferences.settings().theme == QStringLiteral("amber-system"),
                  "a palette combines with the appearance");
            theme->setCurrentIndex(theme->findData(QStringLiteral("light")));
            check(lightPreferences.settings().theme == QStringLiteral("amber-light"),
                  "a named theme is stored with its palette and appearance");
            paletteCombo->setCurrentIndex(
                paletteCombo->findData(QStringLiteral("classic")));
            check(lightPreferences.settings().theme == QStringLiteral("light"),
                  "back to the classic light theme");
        }
    }
    check(themeKey(kDefaultThemeChoice) == QStringLiteral("light"),
          "the shipped theme choice is the light one");
    check(themeChoiceFromKey(themeKey(ThemeChoice::System)) == ThemeChoice::System,
          "a theme key round-trips");
    check(themeChoiceFromKey(QStringLiteral("neon")) == kDefaultThemeChoice,
          "an unknown theme is the default");
    // Whatever the platform answers, following the system resolves to one of the
    // two themes rather than to nothing.
    check(resolveTheme(ThemeChoice::System) == Theme::Light ||
              resolveTheme(ThemeChoice::System) == Theme::Dark,
          "following the system resolves to a real theme");

    // Every named palette has light, dark and follow-the-system keys that
    // round-trip, and the palette and mode come from the choice.
    for (const ThemeChoice choice :
         {ThemeChoice::GraphiteLight, ThemeChoice::GraphiteDark,
          ThemeChoice::StudioLight, ThemeChoice::StudioDark,
          ThemeChoice::TealLight, ThemeChoice::TealDark,
          ThemeChoice::ForestLight, ThemeChoice::ForestDark,
          ThemeChoice::PlumLight, ThemeChoice::PlumDark,
          ThemeChoice::AmberLight, ThemeChoice::AmberDark,
          ThemeChoice::RoseLight, ThemeChoice::RoseDark,
          ThemeChoice::GraphiteSystem, ThemeChoice::StudioSystem,
          ThemeChoice::TealSystem, ThemeChoice::ForestSystem,
          ThemeChoice::PlumSystem, ThemeChoice::AmberSystem,
          ThemeChoice::RoseSystem}) {
        check(themeChoiceFromKey(themeKey(choice)) == choice,
              "a named theme key round-trips");
    }
    check(themePaletteOf(ThemeChoice::ForestDark) == ThemePalette::Forest,
          "a named theme resolves to its own palette");
    check(themePaletteOf(ThemeChoice::System) == ThemePalette::Classic,
          "following the system alone uses the classic palette");
    check(themePaletteOf(ThemeChoice::RoseSystem) == ThemePalette::Rose &&
              themeModeOf(ThemeChoice::RoseSystem) == ThemeMode::System &&
              themeChoiceFor(ThemeMode::System, ThemePalette::Rose) ==
                  ThemeChoice::RoseSystem,
          "a palette can follow the system too");
    check(resolveTheme(ThemeChoice::ForestSystem) == Theme::Light ||
              resolveTheme(ThemeChoice::ForestSystem) == Theme::Dark,
          "a named palette following the system resolves to a real brightness");
    check(resolveTheme(ThemeChoice::AmberLight) == Theme::Light &&
              resolveTheme(ThemeChoice::AmberDark) == Theme::Dark,
          "a named theme keeps its light or dark brightness");
    applyAppStyle(app, ThemeChoice::ForestDark);
    check(app.palette().color(QPalette::Base).lightness() < 100 &&
              uiColors().accent.green() > uiColors().accent.red(),
          "a named dark theme draws its own dark palette");
    applyAppStyle(app, ThemeChoice::RoseLight);
    check(app.palette().color(QPalette::Base).lightness() > 200 &&
              uiColors().accent.red() > uiColors().accent.green(),
          "a named light theme draws its own light palette");
    applyAppStyle(app, ThemeChoice::ForestSystem);
    check(uiColors().accent.green() > uiColors().accent.red(),
          "a named palette following the system keeps its colours");

    applyAppStyle(app, ThemeChoice::Dark);
    check(app.palette().color(QPalette::Base).lightness() < 100,
          "the dark theme gives the application a dark palette");
    {
        // The mark is the artwork's own black line work in every theme: the logo
        // looks the same in the dark interface as in the light one, and the two
        // places that show it against a dark surface put a light chip behind it
        // instead of recolouring the drawing.
        const QImage mark = logoMark(46, 1.0).toImage();
        check(!mark.isNull(), "the mark is drawn from the bundled artwork");
        // The mark and the program icon carry no background: an icon sits on the
        // desktop or taskbar's own surface, so the corners are clear and only
        // the line work has ink.
        check(mark.pixelColor(0, 0).alpha() == 0 &&
                  mark.pixelColor(mark.width() - 1, mark.height() - 1).alpha() == 0,
              "the mark has no background");
        int darkest = 255;
        for (int y = 0; y < mark.height(); ++y) {
            for (int x = 0; x < mark.width(); ++x) {
                const QColor pixel = mark.pixelColor(x, y);
                if (pixel.alpha() < 200) continue;
                darkest = std::min(darkest, pixel.lightness());
            }
        }
        check(darkest < 90, "the dark theme keeps the mark's own black ink");
    }
    check(uiColors().surface.lightness() < 100, "the dark theme's colour table is dark");
    check(uiColors().faint.lightness() > 100,
          "disabled ink is lifted so it can still be read on a dark surface");
    check(uiColors().warning.lightness() > 120,
          "a refusal is a light red on the dark theme");
    check(uiColors().selected.lightness() > uiColors().pressed.lightness(),
          "a chosen tool's fill is lighter than the pressed shade on the dark theme");
    check(uiColors().hoverStrong.lightness() > uiColors().hover.lightness() &&
              uiColors().selected.lightness() > uiColors().hoverStrong.lightness(),
          "the tool card's hover sits above the quiet hover and below the chosen tool");
    {
        PreferencesDialog darkTheme(PreferencesDialog::Settings{}, &window);
        for (const QString& objectName : {QStringLiteral("orbitSpeed"),
                                           QStringLiteral("panSpeed"),
                                           QStringLiteral("zoomSpeed")}) {
            auto* speed = darkTheme.findChild<QDoubleSpinBox*>(objectName);
            check(speed != nullptr, "Camera offers each speed field");
            if (!speed) continue;

            // The field shows two decimals and a unit, and its step arrows take
            // their own share: a Windows-style form left it at the size hint, which
            // clipped the value. Its text also needs room below the baseline;
            // platform size hints have been too short for that at some DPI levels.
            const int enoughForTheText =
                speed->fontMetrics().horizontalAdvance(speed->text()) + 30;
            check(speed->minimumWidth() >= enoughForTheText,
                  "a camera speed field is wide enough for its own value");
            const int enoughHeight = speed->fontMetrics().height() + 2;
            check(speed->minimumHeight() >= enoughHeight,
                  "a camera speed field is tall enough for its value");
            // The number is formatted in the field's own locale: a system set to
            // Spanish shows "0,23 deg/px". Asking for the C-locale form here would
            // measure the machine's language rather than the field.
            const QString expected =
                speed->locale().toString(speed->value(), 'f', 2) +
                (objectName == QStringLiteral("orbitSpeed") ? QStringLiteral(" deg/px")
                                                            : QStringLiteral("x"));
            check(speed->text() == expected,
                  "a camera speed field shows its decimals and unit");
        }
        if (auto* speed = darkTheme.findChild<QDoubleSpinBox*>(QStringLiteral("orbitSpeed")))
            check(speed->palette().color(QPalette::Base).lightness() < 100,
                  "the dark theme reaches a field the stylesheet does not draw");
        auto* combo = darkTheme.findChild<QComboBox*>(QStringLiteral("uiTheme"));
        if (combo)
            check(combo->view()->palette().color(QPalette::Base).lightness() < 100,
                  "a combo popup follows the dark theme");
    }
    // A panel writes its own stylesheet when it is built, so a theme change has
    // to reach it through restyle() rather than through the application sheet.
    {
        PropertiesPanel panel;
        check(panel.styleSheet().contains(uiColors().panel.name()),
              "a panel styles itself from the active theme");
        applyAppStyle(app, ThemeChoice::Light);
        panel.restyle();
        check(uiColors().panel.lightness() > 200 &&
                  panel.styleSheet().contains(uiColors().panel.name()),
              "restyling a panel follows a theme change");
    }
    check(app.palette().color(QPalette::Base).lightness() > 200,
          "the light theme puts the light palette back");
    check(uiColors().selected.lightness() > uiColors().pressed.lightness(),
          "a chosen tool's fill is lighter than the pressed shade on the light theme");
    check(uiColors().hoverStrong.lightness() > uiColors().hover.lightness() &&
              uiColors().hoverStrong.lightness() > uiColors().selected.lightness(),
          "the tool card's hover is the lightest of the card's states on the light theme");

    // A chosen tool also carries a glyph of its own, in the accent rather than
    // the ordinary ink, so it reads at a glance even against the light fill.
    {
        QAction* line = nullptr;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("Line")) line = action;
        }
        check(line != nullptr, "the Line tool action exists");
        if (line) {
            const auto accentBias = [](const QImage& image) {
                int best = -999;
                for (int y = 0; y < image.height(); ++y) {
                    for (int x = 0; x < image.width(); ++x) {
                        const QRgb pixel = image.pixel(x, y);
                        if (qAlpha(pixel) == 0) continue;
                        best = std::max(best, qBlue(pixel) - qRed(pixel));
                    }
                }
                return best;
            };
            const QImage idle =
                line->icon().pixmap(24, 24, QIcon::Normal, QIcon::Off).toImage();
            const QImage chosen =
                line->icon().pixmap(24, 24, QIcon::Normal, QIcon::On).toImage();
            check(idle != chosen, "a checked tool has its own glyph");
            check(accentBias(chosen) > accentBias(idle) + 40,
                  "the checked glyph takes the accent colour");
        }
    }

    // The live switch is the path a theme chosen in Preferences takes, and it is
    // where the icons matter: a glyph is a pixmap painted in the theme's ink, so a
    // dark bar would otherwise keep dark icons on it.
    window.setInterfaceTheme(ThemeChoice::Dark);
    check(appTheme() == Theme::Dark, "a theme chosen at run time is the one drawn");
    {
        QAction* save = nullptr;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("&Save")) save = action;
        }
        check(save != nullptr && !save->icon().isNull(),
              "the command bar's Save action has an icon");
        if (save) {
            // Sampled rather than judged: the stroke is the brightest opaque pixel
            // in the glyph, and on the light theme it is a dark one.
            const QImage glyph = save->icon().pixmap(24, 24).toImage();
            int brightest = 0;
            for (int y = 0; y < glyph.height(); ++y) {
                for (int x = 0; x < glyph.width(); ++x) {
                    const QColor pixel = glyph.pixelColor(x, y);
                    if (pixel.alpha() < 128) continue;
                    brightest = std::max(brightest, pixel.lightness());
                }
            }
            check(brightest > 150, "a dark interface draws light icons");
            window.setInterfaceTheme(ThemeChoice::Light);
            const QImage lightGlyph = save->icon().pixmap(24, 24).toImage();
            int darkestInLight = 255;
            for (int y = 0; y < lightGlyph.height(); ++y) {
                for (int x = 0; x < lightGlyph.width(); ++x) {
                    const QColor pixel = lightGlyph.pixelColor(x, y);
                    if (pixel.alpha() < 128) continue;
                    darkestInLight = std::min(darkestInLight, pixel.lightness());
                }
            }
            check(darkestInLight < 100, "the light interface draws dark icons again");
        }
        auto* panel = window.findChild<PropertiesPanel*>();
        check(panel != nullptr, "the window owns its properties panel");
        auto* finishPanel = window.findChild<FinishPanel*>();
        check(finishPanel != nullptr, "the window owns a finish panel");
        window.setInterfaceTheme(ThemeChoice::Dark);
        if (panel)
            check(panel->styleSheet().contains(uiColors().panel.name()),
                  "the live switch restyles the side panel");
        if (finishPanel)
            check(finishPanel->styleSheet().contains(uiColors().panel.name()),
                  "the live switch restyles the finish panel");
    }

    // A tool that owns a card brings it up whenever it is chosen, even if the
    // card was minimized while the tool stayed active; choosing the other
    // tool's card closes the first.
    {
        QAction* jointAction = nullptr;
        QAction* paintAction = nullptr;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("Joint")) jointAction = action;
            if (action->text() == QStringLiteral("Paint")) paintAction = action;
        }
        auto* joints = window.findChild<QWidget*>(QStringLiteral("jointsPanel"));
        auto* finish = window.findChild<QWidget*>(QStringLiteral("finishPanel"));
        check(jointAction != nullptr && paintAction != nullptr,
              "the palette has Joint and Paint actions");
        check(joints != nullptr && finish != nullptr,
              "the window owns its joints and materials cards");
        if (jointAction && paintAction && joints && finish) {
            check(joints->isHidden(), "the joints card starts closed");
            jointAction->trigger();
            check(!joints->isHidden(), "choosing Joint opens the joints card");
            check(window.viewport()->tool() == ToolKind::Joint,
                  "choosing the Joint action runs the Joint tool");

            joints->hide();
            jointAction->trigger();
            check(!joints->isHidden(),
                  "choosing Joint again reopens its card while it is active");

            paintAction->trigger();
            check(!finish->isHidden() && joints->isHidden(),
                  "choosing Paint switches to the materials card");
            finish->hide();
        }
    }

    // The woodworking cards: Board opens with every stock size visible and the
    // choice reaches the tool; Router opens with its bit catalog and fields;
    // Joints switches between single cuts and repeated patterns, with mate mode
    // waiting for a primary cut.
    {
        const auto actionByText = [&window](const QString& text) -> QAction* {
            for (QAction* action : window.findChildren<QAction*>())
                if (action->text() == text) return action;
            return nullptr;
        };
        QAction* boardAction = actionByText(QStringLiteral("Board"));
        QAction* routerAction = actionByText(QStringLiteral("Router"));
        auto* boards = window.findChild<BoardsPanel*>();
        auto* router = window.findChild<RouterPanel*>();
        check(boardAction != nullptr && routerAction != nullptr,
              "the command bar offers Board and Router");
        check(boards != nullptr && router != nullptr,
              "the window owns its board stock and router bit cards");
        if (boardAction && routerAction && boards && router) {
            boardAction->trigger();
            check(!boards->isHidden() && boards->findChildren<QPushButton*>().size() >= 9,
                  "choosing Board opens the card with every stock size visible");
            check(window.viewport()->tool() == ToolKind::Board, "the Board tool runs");
            auto* oneByTwo = boards->findChild<QPushButton*>(QStringLiteral("boardPreset0"));
            if (oneByTwo) {
                oneByTwo->click();
                check(window.viewport()->boardPreset() == wb::BoardPreset::OneByTwo,
                      "clicking a stock size arms the Board tool with it");
                check(oneByTwo->isChecked(), "the chosen stock stays checked");
            }
            auto* plywood = boards->findChild<QPushButton*>(QStringLiteral("boardPreset10"));
            check(plywood != nullptr, "the board card offers the plywood sheet presets");
            if (plywood) {
                plywood->click();
                check(window.viewport()->boardPreset() == wb::BoardPreset::Plywood18,
                      "clicking a plywood sheet size arms the Board tool with it");
                check(plywood->text() == QStringLiteral("Plywood 18"),
                      "the plywood button carries its short name");
                check(plywood->toolTip().contains(QStringLiteral("2440 mm")),
                      "the plywood tooltip gives the sheet length");
            }
            auto* length = boards->findChild<QDoubleSpinBox*>(QStringLiteral("boardLength"));
            if (length) {
                length->setValue(2000.0);
                check(std::abs(window.viewport()->boardLength() - 2.0) < 1e-6,
                      "editing the length field updates the board length in metres");
            }

            routerAction->trigger();
            check(!router->isHidden() && boards->isHidden(),
                  "choosing Router switches to the router bit card");
            check(window.viewport()->tool() == ToolKind::Router, "the Router tool runs");
            auto* chamfer = router->findChild<QPushButton*>(QStringLiteral("routerBit1"));
            if (chamfer) {
                chamfer->click();
                check(window.viewport()->routerBit().kind == wb::RouterBitKind::Chamfer,
                      "clicking a bit button switches the router bit");
            }
            auto* depth = router->findChild<QDoubleSpinBox*>(QStringLiteral("routerDepth"));
            if (depth) {
                depth->setValue(7.0);
                check(std::abs(window.viewport()->routerBit().depth - 0.007) < 1e-6,
                      "editing router depth updates the bit in metres");
            }
            auto* bearing = router->findChild<QCheckBox*>(QStringLiteral("routerBearing"));
            if (bearing) {
                bearing->setChecked(false);
                check(!window.viewport()->routerBit().bearing,
                      "the bearing switch reaches the router bit");
            }

            auto* joints = window.findChild<JointsPanel*>();
            auto* dovetails = joints
                                  ? joints->findChild<QToolButton*>(QStringLiteral("jointFamily1"))
                                  : nullptr;
            auto* boxJoint = joints
                                 ? joints->findChild<QToolButton*>(QStringLiteral("jointFamily2"))
                                 : nullptr;
            auto* count = joints ? joints->findChild<QSpinBox*>(QStringLiteral("jointCount")) : nullptr;
            auto* tailWidth =
                joints ? joints->findChild<QDoubleSpinBox*>(QStringLiteral("jointTailWidth"))
                       : nullptr;
            auto* pinWidth =
                joints ? joints->findChild<QDoubleSpinBox*>(QStringLiteral("jointPinWidth"))
                       : nullptr;
            auto* fitEvenly =
                joints ? joints->findChild<QCheckBox*>(QStringLiteral("jointFitEvenly")) : nullptr;
            auto* mate = joints ? joints->findChild<QPushButton*>(QStringLiteral("jointMate")) : nullptr;
            auto* widthField = joints ? joints->findChild<QDoubleSpinBox*>(QStringLiteral("jointWidth")) : nullptr;
            auto* depthField = joints ? joints->findChild<QDoubleSpinBox*>(QStringLiteral("jointDepth")) : nullptr;
            auto* angleField = joints ? joints->findChild<QDoubleSpinBox*>(QStringLiteral("jointAngle")) : nullptr;
            auto* patternDepthField =
                joints ? joints->findChild<QDoubleSpinBox*>(QStringLiteral("jointPatternDepth")) : nullptr;
            auto* hint = joints ? joints->findChild<QLabel*>(QStringLiteral("jointsHint")) : nullptr;
            check(joints != nullptr && dovetails != nullptr && boxJoint != nullptr,
                  "the Joints card offers the single, dovetail and box-joint families");
            check(hint != nullptr && hint->text().contains(QChar(0x2190)) &&
                      !hint->text().contains(QStringLiteral("\\u2190")),
                  "the Joints card hint shows the turn arrows instead of raw escapes");
            if (joints && dovetails && boxJoint) {
                dovetails->click();
                check(window.viewport()->tool() == ToolKind::Joint &&
                          window.viewport()->jointFamily() == wb::JointFamily::ThroughDovetail,
                      "choosing Dovetails arms the Joint tool in that family");
                boxJoint->click();
                check(window.viewport()->jointFamily() == wb::JointFamily::BoxJoint,
                      "choosing Box joint changes the active family");
                QKeyEvent bracket(QEvent::KeyPress, Qt::Key_BracketRight, Qt::NoModifier);
                QCoreApplication::sendEvent(window.viewport(), &bracket);
                check(window.viewport()->jointFamily() == wb::JointFamily::BoxJoint,
                      "bracket keys do not pull a pattern family back to One joint");
                check(angleField != nullptr && patternDepthField != nullptr &&
                          angleField->minimum() >= 5.0 && patternDepthField->minimum() > 0.0 &&
                          tailWidth != nullptr && pinWidth != nullptr &&
                          tailWidth->minimum() > 0.0 && pinWidth->minimum() > 0.0,
                      "the Joints card fields enforce the tool's minimum values");
                if (count) {
                    count->setValue(6);
                    check(window.viewport()->jointPatternCount() == 6,
                          "the count field reaches the joint pattern");
                }
                check(tailWidth != nullptr && pinWidth != nullptr && fitEvenly != nullptr,
                      "the Joints card exposes its pattern width fields and Fit evenly box");
                if (tailWidth && pinWidth && fitEvenly) {
                    check(fitEvenly->isChecked(), "Fit evenly starts checked");
                    check(!tailWidth->isEnabled() && !pinWidth->isEnabled(),
                          "the width fields are disabled while Fit evenly sets the spacing");
                    fitEvenly->setChecked(false);
                    check(tailWidth->isEnabled() && pinWidth->isEnabled(),
                          "unchecking Fit evenly enables the custom width fields");
                    fitEvenly->setChecked(true);
                    check(!tailWidth->isEnabled() && !pinWidth->isEnabled(),
                          "rechecking Fit evenly disables the width fields again");
                }
                check(mate != nullptr && !mate->isEnabled(),
                      "mate mode waits until a primary pattern has been cut");
                check(mate != nullptr && mate->text().contains(QStringLiteral("fingers")),
                      "the Mate cut button names the fingers a box joint will cut");
                auto* single = joints->findChild<QToolButton*>(QStringLiteral("jointFamily0"));
                if (single) {
                    single->click();
                    check(window.viewport()->jointFamily() == wb::JointFamily::Single,
                          "choosing One joint restores the single-cut presets");
                    if (widthField && depthField) {
                        widthField->setValue(15.0);
                        check(std::abs(window.viewport()->jointWidth() - 0.015) < 1e-6,
                              "the Width field reaches the single joint in metres");
                        depthField->setValue(0.0);
                        check(depthField->minimum() > 0.0 &&
                                  depthField->value() >= depthField->minimum() - 1e-9 &&
                                  window.viewport()->jointDepth() > 0.0,
                              "a zero Depth is clamped instead of showing a value the tool refuses");
                        depthField->setValue(10.0);
                        check(std::abs(window.viewport()->jointDepth() - 0.010) < 1e-6,
                              "the Depth field reaches the single joint in metres");
                        bool foundHalfLap = false;
                        for (QPushButton* button : joints->findChildren<QPushButton*>()) {
                            if (button->text() != QStringLiteral("Half lap")) continue;
                            button->click();
                            foundHalfLap = true;
                            break;
                        }
                        check(foundHalfLap &&
                                  window.viewport()->jointPreset() == wb::JointPreset::HalfLap,
                              "clicking Half lap arms that preset");
                        check(widthField->minimum() == 0.0 && widthField->value() == 0.0,
                              "Half lap starts at Half (zero width)");
                        widthField->setValue(20.0);
                        check(std::abs(window.viewport()->jointWidth() - 0.020) < 1e-6,
                              "typing a real width overrides Half");
                        // Put the card back at Half so later wheel checks start there.
                        widthField->setValue(0.0);
                        check(window.viewport()->jointWidth() == 0.0,
                              "clearing the width returns Half lap to Half");
                    }
                    QToolButton* selectButton = nullptr;
                    for (QToolButton* button : window.findChildren<QToolButton*>()) {
                        if (button->property("toolName").toString() == QStringLiteral("Select"))
                            selectButton = button;
                    }
                    if (selectButton && selectButton->defaultAction()) {
                        selectButton->defaultAction()->trigger();
                        check(!single->isChecked() && !dovetails->isChecked() &&
                                  !boxJoint->isChecked(),
                              "leaving the Joint tool clears the card's family choice");
                        check(widthField != nullptr && widthField->isVisibleTo(joints),
                              "the Joints card keeps its fields when Select runs");
                    }
                }
            }

            // Leave the shell as the next block expects it: Paint owns the
            // swatches with Plain active, and its card is minimized again.
            if (QAction* paintAction = actionByText(QStringLiteral("Paint")))
                paintAction->trigger();
            if (auto* finish = window.findChild<QWidget*>(QStringLiteral("finishPanel")))
                finish->hide();
        }
    }

    // A primary pattern cut makes the card's Mate cut available, and an undo
    // forgets that cut so the checkbox cannot arm a mate for a vanished board.
    {
        Viewport* canvas = window.viewport();
        wb::Document& doc = window.document();
        Camera& camera = canvas->camera();
        camera.setViewport(800, 600);
        camera.setTarget(wb::Vec3(100.1, 50.05, 0.02));
        camera.setDistance(0.6);

        check(doc.addFaceAndExtrude({{100.0, 50.0, 0.0},
                                     {100.2, 50.0, 0.0},
                                     {100.2, 50.1, 0.0},
                                     {100.0, 50.1, 0.0}},
                                    0.02),
              "a board is there for a pattern cut");
        canvas->setTool(ToolKind::Joint);
        canvas->setJointFamily(wb::JointFamily::BoxJoint);
        canvas->setJointPatternSettings(4, 0.02, 0.02, 10.0, 0.012, true);

        glm::dvec2 topAt{0.0};
        check(camera.project(wb::Vec3(100.1, 50.05, 0.02), topAt),
              "the board's top face projects");
        const QPointF top(topAt.x, topAt.y);
        QMouseEvent move(QEvent::MouseMove, top, top, Qt::NoButton, Qt::NoButton,
                         Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &move);
        QMouseEvent press(QEvent::MouseButtonPress, top, top, Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, top, top, Qt::LeftButton, Qt::NoButton,
                            Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &release);

        auto* jointsPanel = window.findChild<JointsPanel*>();
        auto* mateBox = jointsPanel
                            ? jointsPanel->findChild<QPushButton*>(QStringLiteral("jointMate"))
                            : nullptr;
        auto* modeBanner =
            jointsPanel ? jointsPanel->findChild<QLabel*>(QStringLiteral("jointsMode")) : nullptr;
        check(canvas->jointMateAvailable(), "a primary pattern cut unlocks Mate cut");
        check(!canvas->jointMateMode(), "Mate cut waits for the user to arm it");
        check(mateBox != nullptr && mateBox->isEnabled() && !mateBox->isChecked(),
              "the card enables Mate cut unchecked after a primary pattern cut");
        check(modeBanner != nullptr && modeBanner->isHidden(),
              "the mate banner stays hidden until Mate cut is armed");
        // The card stays open while Rectangle draws the mating piece. Arming
        // Mate cut from the card must bring the Joint tool back so the next
        // click cuts instead of drawing another rectangle.
        canvas->setTool(ToolKind::Rectangle);
        check(canvas->tool() == ToolKind::Rectangle,
              "another tool runs while Mate cut waits");
        mateBox->click();
        check(canvas->tool() == ToolKind::Joint,
              "clicking Mate cut on the card switches to the Joint tool");
        check(canvas->jointMateMode() && mateBox->isChecked(),
              "arming Mate cut from the card checks the button and mate mode");
        check(modeBanner != nullptr && !modeBanner->isHidden() &&
                  modeBanner->text().contains(QStringLiteral("fingers")),
              "arming Mate cut shows the banner naming the fingers on a box joint");
        check(canvas->undo(), "the pattern cut undoes");
        check(!canvas->jointMateAvailable() && !canvas->jointMateMode(),
              "undoing the primary cut disarms Mate cut");
        check(mateBox != nullptr && !mateBox->isEnabled() && !mateBox->isChecked(),
              "undo disables the card's Mate cut button");
        check(modeBanner != nullptr && modeBanner->isHidden(),
              "undo hides the mate banner");
        canvas->setJointMateMode(true);
        check(!canvas->jointMateMode(), "Mate cut cannot arm without a primary cut");

        // Remove the test board (its creation is one undo step).
        check(doc.undo(), "the test board is removed");
        canvas->setTool(ToolKind::Select);
        canvas->refreshView();
        // Leave the shell as the next block expects it: Paint owns the swatches
        // with Plain active, and its card is minimized again.
        QAction* paintAction = nullptr;
        for (QToolButton* button : window.findChildren<QToolButton*>()) {
            QAction* action = button->defaultAction();
            if (action && action->text().contains(QStringLiteral("Paint")))
                paintAction = action;
        }
        if (paintAction) paintAction->trigger();
        if (auto* finish = window.findChild<QWidget*>(QStringLiteral("finishPanel")))
            finish->hide();
    }

    // The materials card under the side panels: closed until asked for, grouped
    // into colours and textures, and each choice acts on the whole selection as
    // one step when it is used.
    {
        FinishPanel* finish = window.findChild<FinishPanel*>();
        auto* plain = finish ? finish->findChild<QPushButton*>(QStringLiteral("finishPlain"))
                             : nullptr;
        auto* oak = finish
                        ? finish->findChild<QPushButton*>(QStringLiteral("materialOak"))
                        : nullptr;
        auto* walnut = finish
                           ? finish->findChild<QPushButton*>(QStringLiteral("materialWalnut"))
                           : nullptr;
        auto* brick = finish
                          ? finish->findChild<QPushButton*>(QStringLiteral("materialBrick"))
                          : nullptr;
        auto* concrete = finish
                             ? finish->findChild<QPushButton*>(QStringLiteral("materialConcrete"))
                             : nullptr;
        auto* color = finish
                          ? finish->findChild<QPushButton*>(QStringLiteral("materialColor0"))
                          : nullptr;
        auto* pattern = finish
                            ? finish->findChild<QPushButton*>(QStringLiteral("materialChecker"))
                            : nullptr;
        check(plain != nullptr && oak != nullptr && walnut != nullptr && brick != nullptr &&
                  concrete != nullptr && color != nullptr && pattern != nullptr,
              "the materials panel offers plain, wood species, surfaces, patterns and colours");
        if (plain && oak && walnut && brick && concrete && color && pattern) {
            check(!finish->isVisible(), "the materials panel starts closed");
            check(oak->isEnabled(), "a swatch can be chosen before anything is selected");

            wb::Document& model = window.document();
            check(model.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                                    wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
                  "a face is drawn for the materials panel");
            window.viewport()->selectFaces({0});
            finish->setDocument(model);
            check(oak->isEnabled(), "a selected face can be filled");
            check(plain->isChecked() && !oak->isChecked(), "a fresh face reads as plain");

            oak->click();
            check(model.mesh().faceFinish(0) == wb::FaceFinish::Oak,
                  "clicking Oak finishes the selected face");
            check(oak->isChecked() && !plain->isChecked(),
                  "the panel shows the finish it just applied");

            auto* preview = finish->findChild<QWidget*>(QStringLiteral("materialPreview"));
            auto* previewName =
                finish->findChild<QLabel*>(QStringLiteral("finishPreviewName"));
            check(preview != nullptr && previewName != nullptr,
                  "the materials panel shows a preview sphere with its material name");
            if (previewName)
                check(previewName->text() == QStringLiteral("Oak"),
                      "the preview names the finish that was chosen");
            if (preview && previewName) {
                QEvent enter(QEvent::Enter);
                QCoreApplication::sendEvent(brick, &enter);
                check(previewName->text() == QStringLiteral("Brick"),
                      "hovering a texture swatch previews it on the sphere");
                QEvent leave(QEvent::Leave);
                QCoreApplication::sendEvent(brick, &leave);
                check(previewName->text() == QStringLiteral("Oak"),
                      "leaving the swatch returns the preview to the active material");
            }

            // The sphere turns by itself while it is drawn, so every side of a
            // finish can be seen without moving the pointer.
            // The sphere turns on its own while it is drawn, so every side of a
            // finish can be seen without moving the pointer. The widget reports
            // the pose, and the renderer gives a different picture for each one.
            if (preview) {
                check(preview->property("spinAngle").isValid(),
                      "the preview sphere reports the pose it is showing");
                const wb::MaterialPreviewCylinder map = wb::buildMaterialPreviewCylinder(
                    wb::Material::finishOf(wb::FaceFinish::Oak), 64, 32);
                std::vector<unsigned char> front;
                std::vector<unsigned char> side;
                wb::renderMaterialPreview(map, 32, front, 0.0);
                wb::renderMaterialPreview(map, 32, side, 3.14159265358979323846 / 2.0);
                check(!front.empty() && front != side,
                      "a turned sphere shows a different side of the texture");
            }
            check(window.viewport()->tool() == ToolKind::Paint,
                  "choosing a swatch activates the Paint tool");
            QAction* paintAction = nullptr;
            for (QToolButton* button : window.findChildren<QToolButton*>()) {
                if (button->defaultAction() &&
                    button->defaultAction()->text() == QStringLiteral("Paint"))
                    paintAction = button->defaultAction();
            }
            check(paintAction != nullptr, "the floating palette has a Paint action");
            if (paintAction)
                check(paintAction->isChecked(),
                      "the floating palette shows Paint as the running tool");

            brick->click();
            check(model.mesh().faceFinish(0) == wb::FaceFinish::Brick,
                  "clicking Brick replaces the finish with brickwork");
            check(brick->isChecked() && !oak->isChecked(),
                  "the panel checks the brick swatch");

            pattern->click();
            check(model.mesh().faceFinish(0) == wb::FaceFinish::Checker,
                  "clicking a pattern fills the selection with it");
            check(pattern->isChecked() && !brick->isChecked(),
                  "the panel checks the pattern swatch");
            check(window.viewport()->tool() == ToolKind::Paint,
                  "the Paint tool stays the running tool after a pattern click");

            plain->click();
            check(model.mesh().faceFinish(0) == wb::FaceFinish::Plain,
                  "clicking Plain clears the fill");
            check(plain->isChecked() && !pattern->isChecked(),
                  "the panel goes back to plain");

            // The grain row belongs to the object, not the face: it only means
            // something once the selected faces are in a group, and choosing an
            // axis stores the direction on that group.
            auto* grain = finish->findChild<QComboBox*>(QStringLiteral("materialGrain"));
            check(grain != nullptr, "the materials panel offers a grain direction");
            if (grain) {
                check(!grain->isEnabled(),
                      "the grain row waits for the faces to be in a group");
                const int rail = model.createGroup({0}, "Rail");
                check(rail >= 0, "the face can be grouped");
                finish->setDocument(model);
                check(grain->isEnabled(), "a grouped face can choose its grain");
                check(grain->currentIndex() == 0, "a fresh group reads as Auto");

                grain->setCurrentIndex(2);  // Along Y
                check(grain->currentIndex() == 2,
                      "the grain row keeps the direction it was given");
                check(std::abs(model.groups()[0].grain.y - 1.0) < 1e-9,
                      "choosing Along Y stores the direction on the group");
                const std::vector<wb::Vec3> axes = model.faceGrainAxes();
                check(axes.size() > 0 && axes[0].y > 0.99,
                      "the stored direction reaches the renderer's per-face table");

                // The row reads the direction back from the object, so a refresh
                // must not put it back on Auto while the group is still selected.
                finish->setDocument(model);
                check(grain->currentIndex() == 2,
                      "the grain row reads Along Y back after a refresh");

                grain->setCurrentIndex(0);
                check(glm::length(model.groups()[0].grain) < 1e-9,
                      "Auto clears the stored direction");

                // The scope row can put a direction on the selected face alone,
                // leaving the group's own direction in place for its neighbours.
                auto* scope = finish->findChild<QComboBox*>(QStringLiteral("materialGrainScope"));
                check(scope != nullptr, "the materials panel offers a grain scope");
                if (scope) {
                    check(scope->findText(QStringLiteral("This face")) >= 0,
                          "the grain scope offers This face");
                    grain->setCurrentIndex(3);  // Along Z on the object
                    check(model.groups()[0].grain.z > 0.99,
                          "the object scope still sets the group's direction");
                    const int faceScope = scope->findText(QStringLiteral("This face"));
                    scope->setCurrentIndex(faceScope);
                    check(grain->isEnabled(), "the face scope can choose a direction");
                    grain->setCurrentIndex(1);  // Along X on this face
                    check(model.faceGrainOverride(0).x > 0.99,
                          "choosing an axis in This face stores a face override");
                    check(model.groups()[0].grain.z > 0.99,
                          "the face override leaves the group's direction alone");
                    std::vector<wb::Vec3> faceAxes = model.faceGrainAxes();
                    check(faceAxes.size() > 0 && faceAxes[0].x > 0.99,
                          "the face override reaches the renderer's table");

                    finish->setDocument(model);
                    check(scope->currentData().toInt() == 1,
                          "a refresh keeps the face scope");
                    check(grain->currentIndex() == 1,
                          "a refresh reads the face override back");

                    grain->setCurrentIndex(0);
                    check(glm::length(model.faceGrainOverride(0)) < 1e-9,
                          "Auto in the face scope clears the face override");
                    faceAxes = model.faceGrainAxes();
                    check(faceAxes.size() > 0 && faceAxes[0].z > 0.99,
                          "the cleared face falls back to the group's direction");
                }
            }

            // With nothing selected, a swatch arms Paint. A click on a
            // component then fills all its faces as one undo step.
            {
                Viewport* canvas = window.viewport();
                wb::Document& componentModel = window.document();
                canvas->selectFaces({});
                const int beforeFaces = componentModel.mesh().faceCount();
                check(componentModel.addFaceAndExtrude(
                          {{100.0, 50.0, 0.0}, {100.2, 50.0, 0.0},
                           {100.2, 50.1, 0.0}, {100.0, 50.1, 0.0}},
                          0.02),
                      "a board is drawn for painting a component");
                std::vector<int> boardFaces;
                for (int face = beforeFaces; face < componentModel.mesh().faceCount(); ++face)
                    boardFaces.push_back(face);
                const int boardComponent =
                    componentModel.createComponent(boardFaces, "Painted board");
                check(boardComponent > 0 &&
                          componentModel.componentFaces(boardComponent).size() ==
                              boardFaces.size(),
                      "the board becomes one component");
                Camera& camera = canvas->camera();
                camera.setViewport(800, 600);
                camera.setTarget(wb::Vec3(100.1, 50.05, 0.02));
                camera.setDistance(0.6);
                canvas->refreshView();
                oak->click();
                check(canvas->tool() == ToolKind::Paint && componentModel.selection().empty(),
                      "picking Oak with nothing selected arms Paint");
                glm::dvec2 topAt{0.0};
                camera.project(wb::Vec3(100.1, 50.05, 0.02), topAt);
                const QPointF top(topAt.x, topAt.y);
                QMouseEvent move(QEvent::MouseMove, top, top, Qt::NoButton, Qt::NoButton,
                                 Qt::NoModifier);
                QCoreApplication::sendEvent(canvas, &move);
                QMouseEvent press(QEvent::MouseButtonPress, top, top, Qt::LeftButton,
                                  Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(canvas, &press);
                QMouseEvent release(QEvent::MouseButtonRelease, top, top, Qt::LeftButton,
                                    Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(canvas, &release);
                bool everyFaceOak = true;
                for (int face : componentModel.componentFaces(boardComponent))
                    if (componentModel.mesh().faceFinish(face) != wb::FaceFinish::Oak)
                        everyFaceOak = false;
                check(everyFaceOak,
                      "clicking a component with Paint fills its whole definition");
                check(canvas->undo(), "the component paint is one undo step");
                bool everyFacePlain = true;
                for (int face : componentModel.componentFaces(boardComponent))
                    if (componentModel.mesh().faceFinish(face) != wb::FaceFinish::Plain ||
                        componentModel.mesh().hasFaceColor(face))
                        everyFacePlain = false;
                check(everyFacePlain, "undo clears the painted component");
            }
        }
    }

    // Only one side card is open at a time: opening one puts the others away.
    {
        const auto actionText = [&window](const QString& text) -> QAction* {
            for (QAction* action : window.findChildren<QAction*>()) {
                if (action->text() == text) return action;
            }
            return nullptr;
        };
        QAction* propertiesAction = actionText(QStringLiteral("&Properties"));
        QAction* materialsAction = actionText(QStringLiteral("&Materials"));
        auto* propertiesPanel = window.findChild<PropertiesPanel*>();
        auto* finishPanel = window.findChild<FinishPanel*>();
        auto* jointsCard = window.findChild<JointsPanel*>();
        auto* boardsCard = window.findChild<BoardsPanel*>();
        auto* routerCard = window.findChild<RouterPanel*>();
        auto* scenesCard = window.findChild<ScenesPanel*>();
        auto* collectionsCard = window.findChild<CollectionsPanel*>();
        check(propertiesAction != nullptr && materialsAction != nullptr,
              "the side cards have actions");
        check(propertiesPanel && finishPanel && jointsCard && boardsCard && routerCard &&
                  scenesCard && collectionsCard &&
                  propertiesPanel->contextMenuPolicy() == Qt::PreventContextMenu &&
                  finishPanel->contextMenuPolicy() == Qt::PreventContextMenu &&
                  jointsCard->contextMenuPolicy() == Qt::PreventContextMenu &&
                  boardsCard->contextMenuPolicy() == Qt::PreventContextMenu &&
                  routerCard->contextMenuPolicy() == Qt::PreventContextMenu &&
                  scenesCard->contextMenuPolicy() == Qt::PreventContextMenu &&
                  collectionsCard->contextMenuPolicy() == Qt::PreventContextMenu,
              "a right click inside a card does not fall through to the editor menu");
        if (propertiesAction && materialsAction && propertiesPanel && finishPanel) {
            propertiesAction->setChecked(true);
            check(propertiesPanel->isVisibleTo(&window), "Properties opens");
            materialsAction->setChecked(true);
            check(propertiesPanel->isVisibleTo(&window) == false,
                  "opening Materials closes Properties");
            check(finishPanel->isVisibleTo(&window), "Materials opens");

            // One key hides whichever card is open and brings that same card
            // back, rather than always opening Properties.
            QAction* sidePanelsAction = actionText(QStringLiteral("&Side Panels"));
            check(sidePanelsAction != nullptr, "the window offers a side-panel key");
            if (sidePanelsAction) {
                sidePanelsAction->trigger();
                check(!finishPanel->isVisibleTo(&window),
                      "the side-panel key hides the open card");
                sidePanelsAction->trigger();
                check(finishPanel->isVisibleTo(&window),
                      "pressing it again reopens the card that was open");
                sidePanelsAction->trigger();
            }
            materialsAction->setChecked(false);
        }
    }
    window.setInterfaceTheme(ThemeChoice::Light);
    check(appTheme() == Theme::Light, "the window can go back to the light theme");

    // Windows in its dark theme hands the application a dark palette, and the
    // Preferences dialog's native-drawn controls (spin box fields, combo boxes,
    // check indicators) used to draw on it with dark ink. The application keeps
    // its light palette instead, restoring it whenever the platform replaces it;
    // setting a dark one here stands in for the platform, which no test can set.
    const QPalette originalPalette = app.palette();
    QPalette darkPalette;
    darkPalette.setColor(QPalette::Window, QColor(32, 32, 32));
    darkPalette.setColor(QPalette::WindowText, QColor(240, 240, 240));
    darkPalette.setColor(QPalette::Base, QColor(24, 24, 24));
    darkPalette.setColor(QPalette::Text, QColor(240, 240, 240));
    darkPalette.setColor(QPalette::Button, QColor(45, 45, 45));
    darkPalette.setColor(QPalette::ButtonText, QColor(240, 240, 240));
    app.setPalette(darkPalette);
    check(app.palette().color(QPalette::Base).lightness() > 200,
          "the application puts its light palette back after the platform replaced it");
    {
        PreferencesDialog darkPreferences(PreferencesDialog::Settings{}, &window);
        auto* speed = darkPreferences.findChild<QDoubleSpinBox*>(QStringLiteral("orbitSpeed"));
        check(speed != nullptr, "Camera offers the orbit speed field");
        if (speed) {
            check(speed->palette().color(QPalette::Base).lightness() > 200,
                  "the speed field keeps a light surface under a dark theme");
            check(speed->palette().color(QPalette::Text).lightness() < 100,
                  "the speed field keeps dark ink on that surface");
        }
        auto* language = darkPreferences.findChild<QComboBox*>(QStringLiteral("language"));
        check(language != nullptr, "General offers the language list");
        if (language) {
            check(language->palette().color(QPalette::Base).lightness() > 200,
                  "the language field keeps a light surface under a dark theme");
        }
        auto* savingSwitch =
            darkPreferences.findChild<QCheckBox*>(QStringLiteral("autoSaveEnabled"));
        check(savingSwitch != nullptr, "General offers the auto-save switch");
        if (savingSwitch) {
            check(savingSwitch->palette().color(QPalette::Base).lightness() > 200,
                  "a check box indicator keeps a light surface under a dark theme");
        }
    }
    app.setPalette(originalPalette);

    // The start window's recent cards can drop an entry from the list without
    // touching the file; a file removed from disk is pruned as the list is read.
    {
        const QString projectPath = scratch.path() + QStringLiteral("/recent.wb");
        {
            QFile file(projectPath);
            check(file.open(QIODevice::WriteOnly), "a scratch project can be written");
            file.write("workbench 1\n");
        }
        noteRecentProject(projectPath);
        check(recentProjects().contains(projectPath), "a project joins the recent list");
        forgetRecentProject(projectPath);
        check(!recentProjects().contains(projectPath), "a project leaves the recent list");
        check(QFileInfo::exists(projectPath), "forgetting a project keeps the file");
    }
    {
        const QString projectPath = scratch.path() + QStringLiteral("/gone.wb");
        {
            QFile file(projectPath);
            check(file.open(QIODevice::WriteOnly), "a project to delete can be written");
            file.write("workbench 1\n");
        }
        noteRecentProject(projectPath);
        QFile::remove(projectPath);
        check(!recentProjects().contains(projectPath),
              "a deleted file leaves the recent list");
    }

    // The start window builds a card for each recent project, and hovering a card
    // brings up its delete control in the preview's top right. The preview is
    // taken from the cache here, so this still needs no display.
    {
        const QString projectPath = scratch.filePath(QStringLiteral("scratch project.wb"));
        {
            QFile file(projectPath);
            check(file.open(QIODevice::WriteOnly), "a recent project can be written");
            file.write("workbench 1\n");
        }
        QImage picture(kPreviewWidth, kPreviewHeight, QImage::Format_RGB32);
        picture.fill(QColor(200, 210, 220));
        storeProjectPreview(projectPath, picture);
        noteRecentProject(projectPath);

        StartWindow start;
        start.resize(980, 620);
        start.show();
        QCoreApplication::processEvents();

        auto* recents = start.findChild<QListWidget*>(QStringLiteral("recentProjects"));
        check(recents != nullptr, "the start window lists recent projects");
        // Earlier checks opened a project of their own, so the card is found by
        // its file rather than by being the only one.
        QListWidgetItem* card = nullptr;
        for (int row = 0; recents && row < recents->count(); ++row)
            if (recents->item(row)->data(Qt::UserRole).toString() == projectPath)
                card = recents->item(row);
        check(card != nullptr, "the scratch project has a card");
        if (card) {
            check(card->text() == QStringLiteral("scratch project.wb"),
                  "the card carries the file name");
            check(!start.grab().isNull(), "the start window paints its cards");

            // The control is drawn only under the cursor, so the corner of the
            // card's preview gains dark ink pixels once the card is hovered. The
            // card is painted straight through its delegate for both states, which
            // is the same code the list runs.
            const QRect cardRect = recents->visualItemRect(card);
            const QRect corner(cardRect.right() - 58, cardRect.top() + 12, 46, 46);
            const auto inkInCorner = [&](bool hovered) {
                QImage shot(cardRect.size() + QSize(4, 4), QImage::Format_ARGB32_Premultiplied);
                shot.fill(Qt::white);
                QPainter painter(&shot);
                QStyleOptionViewItem option;
                option.rect = QRect(QPoint(2, 2), cardRect.size());
                option.font = recents->font();
                option.state = QStyle::State_Enabled;
                if (hovered) option.state |= QStyle::State_MouseOver;
                recents->itemDelegate()->paint(
                    &painter, option,
                    recents->model()->index(recents->row(card), 0));
                painter.end();

                int ink = 0;
                const QRect box = corner.translated(2 - cardRect.left(),
                                                    2 - cardRect.top());
                const QImage pixels = shot.convertToFormat(QImage::Format_RGB32);
                for (int y = box.top(); y <= box.bottom(); ++y)
                    for (int x = box.left(); x <= box.right(); ++x)
                        if (qGray(pixels.pixel(x, y)) < 150) ++ink;
                return ink;
            };
            check(inkInCorner(true) > inkInCorner(false),
                  "hovering a card shows its delete control");
        }

        forgetRecentProject(projectPath);
        start.close();
    }

    // Each recent card carries a check box on its thumbnail. Checking one or
    // more shows the bulk options beneath Open project while leaving the card
    // surface and thumbnail readable: just the tick and a light veil, never a
    // blue wash or heavy darkening. Clicking a check box (or any card while
    // one is checked) toggles it. Remove from List or Delete Files acts on
    // every checked card after one confirmation. Escape clears the checks
    // without opening or closing anything, and cancelling keeps them.
    {
        const auto writeScratchProject = [&](const QString& name) {
            const QString projectFile = scratch.filePath(name);
            QFile file(projectFile);
            check(file.open(QIODevice::WriteOnly), "a multi-select scratch project can be written");
            file.write("workbench 1\n");
            file.close();
            QImage picture(kPreviewWidth, kPreviewHeight, QImage::Format_RGB32);
            picture.fill(QColor(200, 210, 220));
            storeProjectPreview(projectFile, picture);
            noteRecentProject(projectFile);
            return projectFile;
        };
        const QString removeA = writeScratchProject(QStringLiteral("multi remove a.wb"));
        const QString removeB = writeScratchProject(QStringLiteral("multi remove b.wb"));
        const QString deleteA = writeScratchProject(QStringLiteral("multi delete a.wb"));
        const QString deleteB = writeScratchProject(QStringLiteral("multi delete b.wb"));

        StartWindow start;
        start.resize(980, 620);
        start.show();
        QCoreApplication::processEvents();

        auto* recents = start.findChild<QListWidget*>(QStringLiteral("recentProjects"));
        auto* openButton = start.findChild<QPushButton*>(QStringLiteral("openProject"));
        auto* selectionOptions =
            start.findChild<QWidget*>(QStringLiteral("recentSelectionOptions"));
        auto* selectionCount = start.findChild<QLabel*>(QStringLiteral("recentSelectionCount"));
        auto* selectAll = start.findChild<QPushButton*>(QStringLiteral("selectAllRecents"));
        auto* removeSelected = start.findChild<QPushButton*>(QStringLiteral("removeSelected"));
        auto* deleteSelected = start.findChild<QPushButton*>(QStringLiteral("deleteSelected"));
        check(recents && openButton && selectionOptions && selectionCount && selectAll &&
                  removeSelected && deleteSelected,
              "the start window offers card check boxes and bulk options");
        const auto cardFor = [&](const QString& projectPath) -> QListWidgetItem* {
            for (int row = 0; recents && row < recents->count(); ++row)
                if (recents->item(row)->data(Qt::UserRole).toString() == projectPath)
                    return recents->item(row);
            return nullptr;
        };
        QListWidgetItem* cardRemoveA = cardFor(removeA);
        QListWidgetItem* cardRemoveB = cardFor(removeB);
        QListWidgetItem* cardDeleteA = cardFor(deleteA);
        QListWidgetItem* cardDeleteB = cardFor(deleteB);
        check(cardRemoveA && cardRemoveB && cardDeleteA && cardDeleteB,
              "every multi-select scratch project has a card");

        if (recents && openButton && selectionOptions && selectionCount && selectAll &&
            removeSelected && deleteSelected && cardRemoveA && cardRemoveB &&
            cardDeleteA && cardDeleteB) {
            check(!selectionOptions->isVisible(),
                  "the bulk options stay hidden until a card is checked");
            check(recents->selectionMode() == QAbstractItemView::SingleSelection,
                  "cards stay single-select while their own check boxes track choices");
            for (QListWidgetItem* card : {cardRemoveA, cardRemoveB, cardDeleteA, cardDeleteB})
                check(card->checkState() == Qt::Unchecked, "recent cards start unchecked");
            check(selectionCount->text() == QStringLiteral("No projects selected") &&
                      !removeSelected->isEnabled() && !deleteSelected->isEnabled(),
                  "the hidden bulk bar reports no checked projects");

            // Painting a card shows its check box top left on the thumbnail.
            recents->scrollToItem(cardRemoveB);
            QCoreApplication::processEvents();
            const QRect cardRect = recents->visualItemRect(cardRemoveB);
            const QColor accent = uiColors().accent;
            const auto paintCard = [&](QListWidgetItem* card, const QColor& fill,
                                       bool hovered = false) {
                QImage shot(cardRect.size() + QSize(4, 4),
                            QImage::Format_ARGB32_Premultiplied);
                shot.fill(fill);
                QPainter painter(&shot);
                QStyleOptionViewItem option;
                option.rect = QRect(QPoint(2, 2), cardRect.size());
                option.font = recents->font();
                option.state = QStyle::State_Enabled;
                if (hovered) option.state |= QStyle::State_MouseOver;
                recents->itemDelegate()->paint(
                    &painter, option, recents->model()->index(recents->row(card), 0));
                painter.end();
                return shot.convertToFormat(QImage::Format_RGB32);
            };
            const auto countAccent = [&](const QImage& pixels, const QRect& box) {
                int accentPixels = 0;
                for (int y = box.top(); y <= box.bottom(); ++y) {
                    for (int x = box.left(); x <= box.right(); ++x) {
                        const QColor c = pixels.pixelColor(x, y);
                        if (std::abs(c.red() - accent.red()) < 40 &&
                            std::abs(c.green() - accent.green()) < 40 &&
                            std::abs(c.blue() - accent.blue()) < 40)
                            ++accentPixels;
                    }
                }
                return accentPixels;
            };
            const QRect checkBoxArea(2 + 15, 2 + 15, 22, 22);
            const QImage uncheckedShot = paintCard(cardRemoveB, Qt::white);
            const QImage hoveredShot = paintCard(cardRemoveB, Qt::white, true);
            // The check box stays hidden on an untouched card and appears on
            // hover like the delete control: its center turns from the picture
            // colour into the light box fill.
            const int checkCenter = 2 + 25;
            check(uncheckedShot.pixelColor(checkCenter, checkCenter) !=
                      hoveredShot.pixelColor(checkCenter, checkCenter),
                  "hovering a card shows its thumbnail check box");

            // Clicking the thumbnail check box selects that card. The point
            // sits inside the 20 px box at the preview's top-left corner; the
            // body is anywhere else inside the card.
            const auto clickCard = [&](QListWidgetItem* card, bool onCheckBox) {
                recents->scrollToItem(card);
                QCoreApplication::processEvents();
                const QRect rect = recents->visualItemRect(card);
                const QPoint at = rect.topLeft() +
                                  (onCheckBox ? QPoint(25, 25)
                                              : rect.center() - rect.topLeft());
                QMouseEvent press(QEvent::MouseButtonPress, at, at, Qt::LeftButton,
                                  Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(recents->viewport(), &press);
                QMouseEvent release(QEvent::MouseButtonRelease, at, at, Qt::LeftButton,
                                    Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(recents->viewport(), &release);
                QCoreApplication::processEvents();
            };
            const auto clickCheck = [&](QListWidgetItem* card) { clickCard(card, true); };
            const auto clickBody = [&](QListWidgetItem* card) { clickCard(card, false); };
            const auto checkedInList = [&] {
                int count = 0;
                for (int row = 0; row < recents->count(); ++row)
                    if (recents->item(row)->checkState() == Qt::Checked) ++count;
                return count;
            };
            clickCheck(cardRemoveA);
            check(cardRemoveA->checkState() == Qt::Checked,
                  "clicking a thumbnail check box checks the card");
            check(cardRemoveB->checkState() == Qt::Unchecked &&
                      cardDeleteA->checkState() == Qt::Unchecked,
                  "checking one card leaves the others unchecked");
            check(selectionOptions->isVisible() &&
                      selectionOptions->geometry().top() > openButton->geometry().bottom() + 6,
                  "checking one card opens the bulk options below Open project");
            check(removeSelected->isEnabled() && deleteSelected->isEnabled(),
                  "checking a card enables the bulk actions");
            check(selectionCount->text() == QStringLiteral("1 selected"),
                  "the count reports one project");

            // The checked card draws a filled accent tick in the box and only
            // lightly veils its thumbnail, never dyeing it blue or darkening
            // the card and picture completely.
            const QImage checkedShot = paintCard(cardRemoveA, Qt::white);
            check(countAccent(checkedShot, checkBoxArea) >
                      countAccent(uncheckedShot, checkBoxArea) + 100,
                  "a checked card shows an accent tick on its thumbnail");
            const int previewX = 2 + 8 + 60;
            const int previewY = 2 + 8 + 60;
            const QColor before = uncheckedShot.pixelColor(previewX, previewY);
            const QColor after = checkedShot.pixelColor(previewX, previewY);
            check(std::abs(after.red() - before.red()) < 90 &&
                      std::abs(after.green() - before.green()) < 90 &&
                      std::abs(after.blue() - before.blue()) < 90 &&
                      after.blue() - after.red() < 60,
                  "a checked thumbnail is only slightly veiled, not blue or heavily darkened");

            clickCheck(cardRemoveA);
            check(cardRemoveA->checkState() == Qt::Unchecked && !selectionOptions->isVisible(),
                  "unchecking the last card hides the bulk options");

            // Clicking the box on another card again starts selection; while
            // any card is checked, clicking a card body toggles its check.
            clickCheck(cardRemoveA);
            clickBody(cardRemoveB);
            check(cardRemoveA->checkState() == Qt::Checked &&
                      cardRemoveB->checkState() == Qt::Checked,
                  "several cards can be checked at once");
            check(selectionCount->text() == QStringLiteral("2 selected"),
                  "the count reports both projects");
            clickBody(cardRemoveB);
            check(cardRemoveB->checkState() == Qt::Unchecked, "clicking a checked card unchecks it");

            // A double-click while selecting must not open the project.
            recents->scrollToItem(cardRemoveA);
            QCoreApplication::processEvents();
            const QPoint doubleAt = recents->visualItemRect(cardRemoveA).center();
            QMouseEvent doubleClickEvent(QEvent::MouseButtonDblClick, doubleAt, doubleAt,
                                         Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(recents->viewport(), &doubleClickEvent);
            QCoreApplication::processEvents();
            check(start.result() != QDialog::Accepted && start.isVisible(),
                  "double-clicking while selecting does not open the project");

            // Select all checks everything; the same button clears the checks.
            selectAll->click();
            check(checkedInList() == recents->count() &&
                      selectAll->text() == QStringLiteral("Clear selection"),
                  "Select all checks every card");
            selectAll->click();
            check(checkedInList() == 0 && selectAll->text() == QStringLiteral("Select all") &&
                      !removeSelected->isEnabled(),
                  "Clear selection unchecks every card");

            // Escape clears the checks without closing the start window.
            clickCheck(cardRemoveA);
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QCoreApplication::sendEvent(&start, &escape);
            QCoreApplication::processEvents();
            check(recents->selectionMode() == QAbstractItemView::SingleSelection &&
                      !selectionOptions->isVisible() && checkedInList() == 0 &&
                      start.isVisible(),
                  "Escape clears the checks and keeps the window open");

            // Answer the next confirmation box with `answer`. A watchdog drops
            // the timer if no box ever opens, so a broken action cannot leak it.
            const auto answerNext = [](QMessageBox::StandardButton answer) {
                auto* timer = new QTimer(qApp);
                timer->setInterval(5);
                QObject::connect(timer, &QTimer::timeout, timer,
                                 [timer, answer, tries = 0]() mutable {
                                     auto* box = qobject_cast<QMessageBox*>(
                                         QApplication::activeModalWidget());
                                     if (!box) {
                                         if (++tries > 400) {
                                             timer->stop();
                                             timer->deleteLater();
                                         }
                                         return;
                                     }
                                     timer->stop();
                                     timer->deleteLater();
                                     auto* yes = box->button(QMessageBox::Yes);
                                     auto* cancel = box->button(QMessageBox::Cancel);
                                     check(yes && cancel,
                                           "the confirmation offers Yes and Cancel");
                                     check(yes && yes->icon().isNull() && cancel &&
                                               cancel->icon().isNull(),
                                           "confirmation buttons carry no icons");
                                     check(yes && yes->objectName() ==
                                                      QStringLiteral("confirmPositive") &&
                                               cancel &&
                                               cancel->objectName() ==
                                                   QStringLiteral("confirmNegative"),
                                           "confirmation buttons are styled by role");
                                     if (QAbstractButton* button = box->button(answer))
                                         button->click();
                                     else
                                         box->reject();
                                 });
                timer->start();
            };

            // Remove from List: cancelling changes nothing; confirming drops
            // the checked entries from the list and leaves their files on disk.
            clickCheck(cardRemoveA);
            clickCheck(cardRemoveB);
            answerNext(QMessageBox::Cancel);
            removeSelected->click();
            QCoreApplication::processEvents();
            check(QFileInfo::exists(removeA) && QFileInfo::exists(removeB) &&
                      recentProjects().contains(removeA) &&
                      recentProjects().contains(removeB) &&
                      selectionOptions->isVisible() &&
                      cardRemoveA->checkState() == Qt::Checked &&
                      cardRemoveB->checkState() == Qt::Checked,
                  "cancelling Remove from List keeps the checks and files");

            answerNext(QMessageBox::Yes);
            removeSelected->click();
            QCoreApplication::processEvents();
            check(QFileInfo::exists(removeA) && QFileInfo::exists(removeB),
                  "Remove from List keeps the project files on disk");
            check(!recentProjects().contains(removeA) &&
                      !recentProjects().contains(removeB),
                  "Remove from List drops the checked entries");
            check(cardFor(removeA) == nullptr && cardFor(removeB) == nullptr,
                  "the removed cards leave the start window");
            check(recents->selectionMode() == QAbstractItemView::SingleSelection &&
                      !selectionOptions->isVisible() && checkedInList() == 0,
                  "a bulk action clears the checks");

            // Delete Files: cancelling keeps the files and checks; confirming
            // deletes each file and drops both cards. Removing the two earlier
            // cards rebuilt the list, so fetch the remaining cards again.
            cardDeleteA = cardFor(deleteA);
            cardDeleteB = cardFor(deleteB);
            check(cardDeleteA && cardDeleteB,
                  "the remaining recent cards stay after a removal");
            clickCheck(cardDeleteA);
            clickCheck(cardDeleteB);
            answerNext(QMessageBox::Cancel);
            deleteSelected->click();
            QCoreApplication::processEvents();
            check(QFileInfo::exists(deleteA) && QFileInfo::exists(deleteB) &&
                      recentProjects().contains(deleteA) &&
                      recentProjects().contains(deleteB) &&
                      selectionOptions->isVisible() &&
                      cardDeleteA->checkState() == Qt::Checked &&
                      cardDeleteB->checkState() == Qt::Checked,
                  "cancelling Delete Files keeps the checks and files");

            answerNext(QMessageBox::Yes);
            deleteSelected->click();
            QCoreApplication::processEvents();
            check(!QFileInfo::exists(deleteA) && !QFileInfo::exists(deleteB),
                  "Delete Files removes every checked project from disk");
            check(!recentProjects().contains(deleteA) &&
                      !recentProjects().contains(deleteB),
                  "Delete Files drops the deleted entries from the recent list");
            check(cardFor(deleteA) == nullptr && cardFor(deleteB) == nullptr,
                  "the deleted cards leave the start window");
            check(recents->selectionMode() == QAbstractItemView::SingleSelection &&
                      !selectionOptions->isVisible() && checkedInList() == 0,
                  "deleting files clears the checks");
        }

        for (const QString& recentPath : {removeA, removeB, deleteA, deleteB})
            forgetRecentProject(recentPath);
        start.close();
    }

    // The pointer device decides how a scroll is read. A mouse wheel reports
    // notches and always zooms; a touchpad reports a stream of pixels, and one
    // gesture would zoom dozens of times if those were read as notches.
    {
        Viewport* canvas = window.viewport();
        canvas->camera().setViewport(800, 600);
        canvas->camera().setDistance(10.0);
        const auto wheel = [canvas](const QPoint& pixels, const QPoint& notches,
                                    Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QWheelEvent event(QPointF(400, 300),
                              canvas->mapToGlobal(QPointF(400, 300)),
                              pixels, notches, Qt::NoButton, mods,
                              Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(canvas, &event);
        };
        const auto sameDistance = [canvas](double expected) {
            return std::abs(canvas->camera().distance() - expected) < 1e-9;
        };

        canvas->setPointerDevice(Viewport::PointerDevice::Mouse);
        const double mouseStart = canvas->camera().distance();
        wheel(QPoint(0, 40), QPoint(0, 0));
        check(canvas->camera().distance() < mouseStart, "a mouse's pixel-only scroll zooms");
        canvas->camera().setDistance(mouseStart);
        // The direction matters, not just that the distance moved: a sign
        // flipped anywhere in the chain would still "zoom", the wrong way.
        wheel(QPoint(0, 0), QPoint(0, 120));
        const double afterNotchUp = canvas->camera().distance();
        check(afterNotchUp < mouseStart, "a wheel notch up zooms in");
        wheel(QPoint(0, 0), QPoint(0, -120));
        check(canvas->camera().distance() > afterNotchUp, "a wheel notch down zooms out");

        // A whole notch zooms even with Touchpad selected: the wheel is a
        // mouse, and someone who uses both a pad and a mouse leaves that
        // preference set for the pad. Read as a swipe there, the wheel orbited
        // or panned instead of zooming.
        canvas->setPointerDevice(Viewport::PointerDevice::Touchpad);
        canvas->setSwipeAction(Viewport::SwipeAction::Orbit);
        canvas->camera().setDistance(10.0);
        wheel(QPoint(0, 0), QPoint(0, 120));
        check(canvas->camera().distance() < 10.0,
              "a wheel notch zooms even with the Touchpad device selected");
        canvas->setPointerDevice(Viewport::PointerDevice::Mouse);

        // A mouse whose driver reports smooth scrolling sends fine deltas that
        // are not a whole notch. With two devices the choice decides: a mouse
        // zooms on them, and only a touchpad reads a stream as a gesture.
        canvas->camera().setDistance(10.0);
        wheel(QPoint(0, 0), QPoint(0, 15));
        check(canvas->camera().distance() < 10.0, "a mouse's fine delta zooms");

        // A Windows precision touchpad reports no pixel delta at all: its
        // scroll arrives as a stream of single-unit angle deltas, where a
        // notch is 120. Read as a wheel, every such event did a 1/120th of a
        // notch of work, so the view barely moved, Shift quartered that to
        // almost nothing, and Ctrl was dropped by the wheel path entirely.
        canvas->setPointerDevice(Viewport::PointerDevice::Touchpad);
        canvas->setSwipeAction(Viewport::SwipeAction::Orbit);
        canvas->camera().setDistance(10.0);
        const glm::dvec3 fineEye = canvas->camera().eye();
        wheel(QPoint(0, 0), QPoint(0, 1));
        check(sameDistance(10.0) &&
                  glm::distance(canvas->camera().eye(), fineEye) > 1e-6,
              "a fine angle stream is read as a swipe, not a wheel notch");

        canvas->camera().setDistance(10.0);
        const glm::dvec3 fineShiftTarget = canvas->camera().target();
        wheel(QPoint(0, 0), QPoint(0, 1), Qt::ShiftModifier);
        check(sameDistance(10.0) &&
                  glm::distance(canvas->camera().target(), fineShiftTarget) > 1e-9,
              "Shift + a fine angle stream pans");

        canvas->camera().setDistance(10.0);
        wheel(QPoint(0, 0), QPoint(0, 1), Qt::ControlModifier);
        check(!sameDistance(10.0), "Ctrl + a fine angle stream zooms");

        // A stream with no pixels is read at one angle unit to the pixel: the
        // rate the pixel path uses, so a Windows swipe moves the view as far as
        // the same travel does on a platform that reports pixels. Reading it at
        // forty pixels to the notch made every sample a third of a pixel, which
        // a swipe shrugged off when it orbited and did not when it panned or
        // zoomed.
        const auto swipeOver = [&wheel](Qt::KeyboardModifiers mods, bool inPixels) {
            for (int i = 0; i < 30; ++i)
                wheel(inPixels ? QPoint(0, 30) : QPoint(0, 0),
                      inPixels ? QPoint(0, 0) : QPoint(0, 30), mods);
        };
        const auto panOver = [canvas, &swipeOver](bool inPixels) {
            const glm::dvec3 before = canvas->camera().target();
            swipeOver(Qt::ShiftModifier, inPixels);
            return glm::distance(canvas->camera().target(), before);
        };
        const auto zoomOver = [canvas, &swipeOver](bool inPixels) {
            canvas->camera().setTarget(glm::dvec3(0.0));
            canvas->camera().setDistance(10.0);
            swipeOver(Qt::ControlModifier, inPixels);
            return canvas->camera().distance();
        };

        const double finePan = panOver(false);
        const double pixelPan = panOver(true);
        check(finePan > 0.0 && std::abs(finePan - pixelPan) <= 1e-9 * pixelPan,
              "a pixel-less swipe pans as far as the same travel in pixels");

        const double fineZoom = zoomOver(false);
        const double pixelZoom = zoomOver(true);
        check(std::abs(fineZoom - pixelZoom) <= 1e-9 * pixelZoom,
              "a pixel-less swipe zooms as far as the same travel in pixels");

        canvas->camera().setTarget(glm::dvec3(0.0));
        canvas->camera().setDistance(10.0);

        // A touchpad's unmodified swipe does what Preferences says. Orbit is the
        // default: it turns the view and leaves the distance alone.
        canvas->setPointerDevice(Viewport::PointerDevice::Touchpad);
        canvas->setSwipeAction(Viewport::SwipeAction::Orbit);
        canvas->camera().setDistance(10.0);
        const glm::dvec3 orbitEye = canvas->camera().eye();
        wheel(QPoint(0, 40), QPoint(0, 0));
        check(sameDistance(10.0), "an orbit swipe leaves the distance alone");
        check(glm::distance(canvas->camera().eye(), orbitEye) > 1e-6,
              "an orbit swipe turns the view");

        canvas->setSwipeAction(Viewport::SwipeAction::Pan);
        canvas->camera().setDistance(10.0);
        const glm::dvec3 panTarget = canvas->camera().target();
        wheel(QPoint(0, 40), QPoint(0, 0));
        check(glm::distance(canvas->camera().target(), panTarget) > 1e-9,
              "a pan swipe slides the view");
        check(sameDistance(10.0), "a pan swipe leaves the distance alone");

        canvas->setSwipeAction(Viewport::SwipeAction::Zoom);
        canvas->camera().setDistance(10.0);
        wheel(QPoint(0, 40), QPoint(0, 0));
        check(!sameDistance(10.0), "a zoom swipe zooms on pixels");

        // Shift and Ctrl take the other two motions, so each base leaves all
        // three one gesture apart. Orbit base: Shift pans, Ctrl zooms.
        canvas->setSwipeAction(Viewport::SwipeAction::Orbit);
        canvas->camera().setDistance(10.0);
        const glm::dvec3 orbitShiftTarget = canvas->camera().target();
        wheel(QPoint(0, 40), QPoint(0, 0), Qt::ShiftModifier);
        check(glm::distance(canvas->camera().target(), orbitShiftTarget) > 1e-9 &&
                  sameDistance(10.0),
              "with Orbit as the base, Shift + swipe pans");

        canvas->setSwipeAction(Viewport::SwipeAction::Orbit);
        canvas->camera().setDistance(10.0);
        wheel(QPoint(0, 40), QPoint(0, 0), Qt::ControlModifier);
        check(!sameDistance(10.0), "with Orbit as the base, Ctrl + swipe zooms");

        // Pan base: Shift orbits, Ctrl zooms.
        canvas->setSwipeAction(Viewport::SwipeAction::Pan);
        canvas->camera().setDistance(10.0);
        const glm::dvec3 panShiftEye = canvas->camera().eye();
        wheel(QPoint(0, 40), QPoint(0, 0), Qt::ShiftModifier);
        check(sameDistance(10.0) && glm::distance(canvas->camera().eye(), panShiftEye) > 1e-6,
              "with Pan as the base, Shift + swipe orbits");

        canvas->setSwipeAction(Viewport::SwipeAction::Pan);
        canvas->camera().setDistance(10.0);
        wheel(QPoint(0, 40), QPoint(0, 0), Qt::ControlModifier);
        check(!sameDistance(10.0), "with Pan as the base, Ctrl + swipe zooms");

        // Zoom base: Shift orbits, Ctrl pans.
        canvas->setSwipeAction(Viewport::SwipeAction::Zoom);
        canvas->camera().setDistance(10.0);
        const glm::dvec3 zoomShiftEye = canvas->camera().eye();
        wheel(QPoint(0, 40), QPoint(0, 0), Qt::ShiftModifier);
        check(sameDistance(10.0) && glm::distance(canvas->camera().eye(), zoomShiftEye) > 1e-6,
              "with Zoom as the base, Shift + swipe orbits");

        canvas->setSwipeAction(Viewport::SwipeAction::Zoom);
        canvas->camera().setDistance(10.0);
        const glm::dvec3 zoomCtrlTarget = canvas->camera().target();
        wheel(QPoint(0, 40), QPoint(0, 0), Qt::ControlModifier);
        check(glm::distance(canvas->camera().target(), zoomCtrlTarget) > 1e-9 &&
                  sameDistance(10.0),
              "with Zoom as the base, Ctrl + swipe pans");

        canvas->camera().setDistance(10.0);
        canvas->setSwipeAction(Viewport::SwipeAction::Orbit);

        // The two choices are stored and come back from the dialog that offers
        // them. The swipe row means nothing for a mouse, so it is disabled then.
        PreferencesDialog pointerDialog(PreferencesDialog::Settings{}, &window);
        auto* pointer = pointerDialog.findChild<QComboBox*>(QStringLiteral("pointerDevice"));
        check(pointer != nullptr, "Camera offers a pointer device");
        auto* swipe = pointerDialog.findChild<QComboBox*>(QStringLiteral("swipeAction"));
        check(swipe != nullptr, "Camera offers a two-finger swipe action");
        if (pointer && swipe) {
            check(pointer->currentData().toString() == QStringLiteral("mouse"),
                  "the pointer starts as a mouse");
            check(swipe->count() == 3, "the swipe offers three actions");
            check(pointerDialog.settings().swipe == QStringLiteral("orbit"),
                  "the swipe starts as orbit");
            check(swipe->isHidden(), "the swipe action is hidden for a mouse");

            check(pointer->count() == 2, "the pointer offers a mouse and a touchpad");

            pointer->setCurrentIndex(pointer->findData(QStringLiteral("touchpad")));
            check(pointerDialog.settings().pointer == QStringLiteral("touchpad"),
                  "choosing Touchpad is what the dialog returns");
            check(!swipe->isHidden(), "the swipe action appears for a touchpad");

            pointer->setCurrentIndex(pointer->findData(QStringLiteral("mouse")));
            check(swipe->isHidden(), "choosing Mouse hides the swipe action again");
            pointer->setCurrentIndex(pointer->findData(QStringLiteral("touchpad")));
            swipe->setCurrentIndex(swipe->findData(QStringLiteral("pan")));
            check(pointerDialog.settings().swipe == QStringLiteral("pan"),
                  "choosing Pan is what the dialog returns");

            auto* rounding = pointerDialog.findChild<QCheckBox*>(QStringLiteral("lengthRounding"));
            check(rounding != nullptr, "the drawing page offers length rounding");
            if (rounding) {
                check(!rounding->isChecked(), "length rounding starts off");
                rounding->setChecked(true);
                check(pointerDialog.settings().lengthRounding,
                      "choosing length rounding is what the dialog returns");
            }
            auto* inchFraction =
                pointerDialog.findChild<QComboBox*>(QStringLiteral("inchFraction"));
            check(inchFraction != nullptr, "the drawing page offers inch fractions");
            if (inchFraction) {
                check(pointerDialog.settings().inchFraction == 16,
                      "inch fractions start at 1/16 in");
                inchFraction->setCurrentIndex(inchFraction->findData(32));
                check(pointerDialog.settings().inchFraction == 32,
                      "choosing 1/32 in is what the dialog returns");
            }
            auto* stockSizeSnap =
                pointerDialog.findChild<QCheckBox*>(QStringLiteral("stockSizeSnap"));
            check(stockSizeSnap != nullptr, "the drawing page offers stock-size snapping");
            if (stockSizeSnap) {
                check(!stockSizeSnap->isChecked(), "stock-size snapping starts off");
                stockSizeSnap->setChecked(true);
                check(pointerDialog.settings().stockSizeSnap,
                      "choosing stock-size snapping is what the dialog returns");
            }
            auto* boardSnapping =
                pointerDialog.findChild<QCheckBox*>(QStringLiteral("boardSnapping"));
            check(boardSnapping != nullptr, "the drawing page offers board snapping");
            if (boardSnapping) {
                check(boardSnapping->isChecked(), "board snapping starts on");
                boardSnapping->setChecked(false);
                check(!pointerDialog.settings().boardSnapping,
                      "turning board snapping off is what the dialog returns");
            }
        }
    }

    // A circle drawn the way most people draw one: press at the centre, drag
    // out to the rim, release. The release has to commit the face; the second
    // press alone used to be the only commit, so a drag left a preview on screen
    // that looked like a circle but was never geometry.
    {
        Viewport* canvas = window.viewport();
        Camera& camera = canvas->camera();
        camera.reset();
        // Away from the face the materials panel left near the origin, so the
        // drag draws on open ground and the face count moves by exactly one.
        camera.setTarget(glm::dvec3(50.0, 0.0, 0.0));
        camera.setDistance(12.0);
        camera.setViewport(canvas->width(), canvas->height());

        wb::Document& doc = window.document();
        while (!doc.texts().empty()) check(doc.eraseText(0), "the label is cleared first");
        const int facesBefore = doc.mesh().faceCount();

        canvas->setTool(ToolKind::Circle);
        const QPointF centreAt(400.0, 300.0);
        const QPointF rimAt(470.0, 300.0);
        QMouseEvent press(QEvent::MouseButtonPress, centreAt, centreAt, Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &press);
        QMouseEvent move(QEvent::MouseMove, rimAt, rimAt, Qt::NoButton, Qt::LeftButton,
                         Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &move);
        check(doc.mesh().faceCount() == facesBefore,
              "a circle drag is not a face until the button comes up");
        QMouseEvent release(QEvent::MouseButtonRelease, rimAt, rimAt, Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &release);
        check(doc.mesh().faceCount() == facesBefore + 1,
              "releasing a circle drag adds the circle face");
        check(doc.undo(), "the circle drag is one undo step");
        check(doc.mesh().faceCount() == facesBefore, "undo removes the circle");
    }

    // While a component is open, a click on geometry outside it ends the edit and
    // selects what it pointed at. A line drawn on its own is model geometry, never
    // part of a component, so it took the selection and left the edit open — a
    // click that looked like it did nothing.
    {
        Viewport* canvas = window.viewport();
        Camera& camera = canvas->camera();
        camera.reset();
        // Away from whatever the earlier checks left on the canvas: a click that
        // landed on another object would rightly end the edit.
        camera.setTarget(glm::dvec3(20.0, 0.0, 0.0));
        camera.setDistance(12.0);
        // The window is never shown, so the camera's viewport is set here to the
        // widget's own size: projections are then widget pixels, and a click at a
        // projected point lands on it.
        camera.setViewport(canvas->width(), canvas->height());

        wb::Document& doc = window.document();
        // The label from the text test sits over the middle of the view and
        // would take the click meant for the component's face.
        while (!doc.texts().empty()) check(doc.eraseText(0), "the label is cleared first");

        const int firstFace = doc.mesh().faceCount();
        check(doc.addFace({wb::Vec3(18.0, -2.0, 0.0), wb::Vec3(22.0, -2.0, 0.0),
                           wb::Vec3(22.0, 2.0, 0.0), wb::Vec3(18.0, 2.0, 0.0)}),
              "a face is there to make a component from");
        const int component = doc.createComponent({firstFace}, "Block");
        check(component >= 0, "the face becomes a component");
        check(doc.addEdge(wb::Vec3(23.0, -2.0, 0.0), wb::Vec3(23.0, 2.0, 0.0)),
              "a loose line is drawn beside it");

        canvas->setTool(ToolKind::Select);
        canvas->beginComponentEdit(component);
        check(canvas->editingComponent() == component, "the component is open for editing");

        glm::dvec2 lineScreen;
        check(camera.project(wb::Vec3(23.0, 0.0, 0.0), lineScreen), "the loose line projects");
        clickAt(QPointF(lineScreen.x, lineScreen.y));
        check(canvas->editingComponent() < 0, "a click on a loose line ends the component edit");

        canvas->beginComponentEdit(component);
        glm::dvec2 faceScreen;
        check(camera.project(wb::Vec3(20.0, 0.0, 0.0), faceScreen),
              "the component face projects");
        clickAt(QPointF(faceScreen.x, faceScreen.y));
        check(canvas->editingComponent() == component,
              "a click that landed on the component keeps its edit open");
        canvas->endComponentEdit();
    }

    // Delete through the viewport, the way the right-click menu does it: a
    // border click selects the whole component, and Delete removes all of it.
    {
        Viewport* canvas = window.viewport();
        Camera& camera = canvas->camera();
        camera.reset();
        camera.setTarget(glm::dvec3(31.0, 1.0, 1.0));
        camera.setDistance(8.0);
        camera.setViewport(canvas->width(), canvas->height());

        wb::Document& doc = window.document();
        while (!doc.texts().empty()) check(doc.eraseText(0), "labels are cleared first");
        const int facesBefore = doc.mesh().faceCount();
        const std::size_t looseBefore = doc.looseEdges().size();
        check(doc.addFace({wb::Vec3(30.0, 0.0, 0.0), wb::Vec3(32.0, 0.0, 0.0),
                          wb::Vec3(32.0, 2.0, 0.0), wb::Vec3(30.0, 2.0, 0.0)}),
              "the delete test's cube has a base");
        check(doc.extrudeFace(doc.mesh().faceCount() - 1, 2.0) >= 0, "the cube is built");

        // The cube's faces by position, since extrusion may renumber them.
        std::vector<int> cubeFaces;
        for (int face = 0; face < doc.mesh().faceCount(); ++face) {
            const wb::Vec3 c = doc.mesh().faceCenter(face);
            if (c.x >= 29.9 && c.x <= 32.1 && c.y >= -0.1 && c.y <= 2.1 &&
                c.z >= -0.1 && c.z <= 2.1)
                cubeFaces.push_back(face);
        }
        check(cubeFaces.size() == 6, "the cube has six faces");
        const int component = doc.createComponent(cubeFaces, "Cube");
        check(component > 0, "the cube becomes a component");

        canvas->setTool(ToolKind::Select);
        glm::dvec2 edgeScreen{0.0};
        check(camera.project(wb::Vec3(31.0, 0.0, 2.0), edgeScreen),
              "the cube's top front edge projects");
        clickAt(QPointF(edgeScreen.x, edgeScreen.y));
        check(doc.selection().faces.size() == 6,
              "the border click selects all six faces");
        check(canvas->deleteSelection(), "Delete removes the component");
        check(doc.mesh().faceCount() == facesBefore, "no face of the cube is left");
        check(doc.looseEdges().size() == looseBefore,
              "the cube's edges are not left behind as drawn lines");
        check(doc.componentFaces(component).empty(), "the component is gone");
        check(doc.undo(), "the delete is one undo step");
        check(doc.mesh().faceCount() == facesBefore + 6 &&
                  doc.componentFaces(component).size() == 6,
              "undo restores the cube and its membership");
        check(doc.looseEdges().size() == looseBefore, "undo leaves no drawn line behind");
    }

    // Over a joint face the wheel sizes the joint rather than moving the view:
    // Shift is its width, Ctrl its depth, and the camera stays put.
    {
        Viewport* canvas = window.viewport();
        Camera& camera = canvas->camera();
        camera.reset();
        camera.setTarget(glm::dvec3(51.0, 1.0, 0.0));
        camera.setDistance(8.0);
        camera.setViewport(canvas->width(), canvas->height());

        wb::Document& doc = window.document();
        check(doc.addFace({wb::Vec3(50.0, 0.0, 0.0), wb::Vec3(52.0, 0.0, 0.0),
                          wb::Vec3(52.0, 2.0, 0.0), wb::Vec3(50.0, 2.0, 0.0)}),
              "the joint wheel test's face is drawn");
        canvas->setTool(ToolKind::Joint);
        canvas->setJointPreset(wb::JointPreset::Groove);
        canvas->setPointerDevice(Viewport::PointerDevice::Mouse);

        glm::dvec2 centre;
        check(camera.project(wb::Vec3(51.0, 1.0, 0.0), centre),
              "the joint wheel test's face centre projects");
        const QPointF at(centre.x, centre.y);
        QMouseEvent move(QEvent::MouseMove, at, at, Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &move);

        const auto wheel = [canvas, at](const QPoint& notches,
                                       Qt::KeyboardModifiers mods) {
            QWheelEvent event(at, canvas->mapToGlobal(at), QPoint(0, 0), notches,
                              Qt::NoButton, mods, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(canvas, &event);
        };
        const double width = canvas->jointWidth();
        const double depth = canvas->jointDepth();
        check(width > 0.0 && depth > 0.0, "the joint is hovered for the wheel");

        wheel(QPoint(0, 120), Qt::ShiftModifier);
        check(canvas->jointWidth() > width, "Shift+wheel widens the joint");
        check(std::abs(canvas->jointDepth() - depth) < 1e-12,
              "Shift+wheel leaves the depth alone");

        wheel(QPoint(0, 120), Qt::ControlModifier);
        check(canvas->jointDepth() > depth, "Ctrl+wheel deepens the joint");
        check(std::abs(canvas->jointWidth() - (width + 0.001)) < 1e-9,
              "Ctrl+wheel leaves the width as Shift left it");
        check(std::abs(camera.distance() - 8.0) < 1e-12,
              "sizing the joint does not zoom the camera");

        // On macOS Qt reports the Control key as MetaModifier and a Shift
        // wheel may arrive on the x axis; both must still size the joint.
        wheel(QPoint(0, 120), Qt::MetaModifier);
        check(canvas->jointDepth() > depth + 0.001,
              "Meta+wheel deepens the joint like Ctrl");
        const double widthBeforeAxisSwap = canvas->jointWidth();
        wheel(QPoint(40, 0), Qt::ShiftModifier);
        check(std::abs(canvas->jointWidth() - widthBeforeAxisSwap) < 1e-12,
              "a partial Shift wheel on the x axis waits for a whole millimetre");
        wheel(QPoint(80, 0), Qt::ShiftModifier);
        check(std::abs(canvas->jointWidth() - (widthBeforeAxisSwap + 0.001)) < 1e-9,
              "the rest of the Shift wheel on the x axis widens one millimetre");

        // A half lap starts at Half (zero width): a scroll up gives a real
        // width, and scrolling below 1 mm returns to Half rather than pinning
        // at the minimum.
        canvas->setJointPreset(wb::JointPreset::HalfLap);
        check(canvas->jointWidth() == 0.0, "a half lap starts at Half");
        wheel(QPoint(0, 120), Qt::ShiftModifier);
        check(std::abs(canvas->jointWidth() - 0.001) < 1e-9,
              "Shift+wheel starts a real width from Half");
        wheel(QPoint(0, -120), Qt::ShiftModifier);
        check(canvas->jointWidth() == 0.0, "Shift+wheel below 1 mm returns to Half");
        wheel(QPoint(0, -120), Qt::ShiftModifier);
        check(canvas->jointWidth() == 0.0, "and Half stays Half on another scroll down");

        // The other presets stop at 1 mm instead of dropping to zero.
        canvas->setJointPreset(wb::JointPreset::Groove);
        for (int step = 0; step < 20; ++step) wheel(QPoint(0, -120), Qt::ShiftModifier);
        check(std::abs(canvas->jointWidth() - 0.001) < 1e-9,
              "a groove's width stops at 1 mm");

        // A trackpad's Shift + swipe pans even while the pointer is over a
        // hovered joint face; it must not be read as the joint's wheel shortcut.
        canvas->setPointerDevice(Viewport::PointerDevice::Touchpad);
        canvas->setSwipeAction(Viewport::SwipeAction::Orbit);
        const double beforeSwipeWidth = canvas->jointWidth();
        const glm::dvec3 beforeSwipeTarget = camera.target();
        wheel(QPoint(0, 40), Qt::ShiftModifier);
        check(std::abs(canvas->jointWidth() - beforeSwipeWidth) < 1e-12,
              "Shift + trackpad swipe does not resize a hovered joint");
        check(glm::distance(camera.target(), beforeSwipeTarget) > 1e-9,
              "Shift + trackpad swipe pans over a hovered joint face");

        // On a touchpad Alt takes over the sizing a wheel gives to Shift and
        // Ctrl: Alt + swipe changes the width, Alt + Ctrl + swipe the depth,
        // and the view stays where it is.
        const double widthBeforeAlt = canvas->jointWidth();
        const double depthBeforeAlt = canvas->jointDepth();
        const glm::dvec3 targetBeforeAlt = camera.target();
        const double distanceBeforeAlt = camera.distance();
        const auto swipeWith = [canvas, at](const QPoint& pixels,
                                            Qt::KeyboardModifiers mods) {
            QWheelEvent event(at, canvas->mapToGlobal(at), pixels, QPoint(0, 0),
                              Qt::NoButton, mods, Qt::NoScrollPhase, false);
            QCoreApplication::sendEvent(canvas, &event);
        };
        swipeWith(QPoint(0, 40), Qt::AltModifier);
        check(std::abs(canvas->jointWidth() - (widthBeforeAlt + 0.001)) < 1e-9,
              "Alt + trackpad swipe widens a hovered joint");
        check(std::abs(canvas->jointDepth() - depthBeforeAlt) < 1e-12,
              "Alt + trackpad swipe leaves the depth alone");
        swipeWith(QPoint(0, 40), Qt::AltModifier | Qt::ControlModifier);
        check(std::abs(canvas->jointDepth() - (depthBeforeAlt + 0.001)) < 1e-9,
              "Alt + Ctrl + trackpad swipe deepens a hovered joint");
        check(std::abs(canvas->jointWidth() - (widthBeforeAlt + 0.001)) < 1e-9,
              "Alt + Ctrl + trackpad swipe leaves the width as Alt left it");
        check(glm::distance(camera.target(), targetBeforeAlt) < 1e-12 &&
                  std::abs(camera.distance() - distanceBeforeAlt) < 1e-12,
              "sizing a joint with Alt and a trackpad swipe leaves the view alone");

        // On macOS the Control key is MetaModifier: Alt + Meta + swipe must
        // deepen like Alt + Ctrl + swipe.
        swipeWith(QPoint(0, 40), Qt::AltModifier | Qt::MetaModifier);
        check(std::abs(canvas->jointDepth() - (depthBeforeAlt + 0.002)) < 1e-9,
              "Alt + Meta (Mac Control) + trackpad swipe deepens a hovered joint");
        check(std::abs(canvas->jointWidth() - (widthBeforeAlt + 0.001)) < 1e-9,
              "Alt + Meta + trackpad swipe leaves the width alone");

        // Partial swipe events accumulate to whole millimetres. A hidden
        // fraction under the rounded card value made a gesture-cut depth miss
        // the exact board thickness the corner snap checks.
        const double widthBeforePartial = canvas->jointWidth();
        const double depthBeforePartial = canvas->jointDepth();
        swipeWith(QPoint(0, 25), Qt::AltModifier);
        check(std::abs(canvas->jointWidth() - widthBeforePartial) < 1e-12,
              "a partial Alt swipe does not hide a fraction of a millimetre");
        swipeWith(QPoint(0, 15), Qt::AltModifier);
        check(std::abs(canvas->jointWidth() - (widthBeforePartial + 0.001)) < 1e-9,
              "the rest of the Alt swipe finishes one whole millimetre");
        swipeWith(QPoint(0, 60), Qt::AltModifier | Qt::ControlModifier);
        check(std::abs(canvas->jointDepth() - (depthBeforePartial + 0.001)) < 1e-9,
              "a one-and-a-half notch swipe deepens only a whole millimetre");
        swipeWith(QPoint(0, 20), Qt::AltModifier | Qt::ControlModifier);
        check(std::abs(canvas->jointDepth() - (depthBeforePartial + 0.002)) < 1e-9,
              "the leftover swipe finishes the second millimetre");
        const double widthBeforeMode = canvas->jointWidth();
        const double depthBeforeMode = canvas->jointDepth();
        swipeWith(QPoint(0, 20), Qt::AltModifier);
        swipeWith(QPoint(0, 20), Qt::AltModifier | Qt::ControlModifier);
        check(std::abs(canvas->jointWidth() - widthBeforeMode) < 1e-12 &&
                  std::abs(canvas->jointDepth() - depthBeforeMode) < 1e-12,
              "a partial width swipe is not spent on the depth");
        swipeWith(QPoint(0, 20), Qt::AltModifier | Qt::ControlModifier);
        check(std::abs(canvas->jointDepth() - (depthBeforeMode + 0.001)) < 1e-9 &&
                  std::abs(canvas->jointWidth() - widthBeforeMode) < 1e-12,
              "the depth swipe finishes its own whole millimetre");
        canvas->setPointerDevice(Viewport::PointerDevice::Mouse);

        canvas->setTool(ToolKind::Select);
    }

    // Ctrl+Z while a Move click is holding a piece cancels the uncommitted drag
    // and undoes the last history step together. The drag snapshot and the
    // history step must not touch the mesh at the same time.
    {
        Viewport* canvas = window.viewport();
        Camera& camera = canvas->camera();
        camera.reset();
        camera.setOrthographic(false);
        camera.setTarget(glm::dvec3(71.0, 1.0, 1.0));
        camera.setDistance(8.0);
        camera.setViewport(canvas->width(), canvas->height());

        wb::Document& doc = window.document();
        while (!doc.texts().empty()) check(doc.eraseText(0), "labels are cleared first");
        const int facesBefore = doc.mesh().faceCount();
        check(doc.addFace({wb::Vec3(70.0, 0.0, 0.0), wb::Vec3(72.0, 0.0, 0.0),
                          wb::Vec3(72.0, 2.0, 0.0), wb::Vec3(70.0, 2.0, 0.0)}),
              "the undo-drag test board is drawn");
        const int baseFace = doc.mesh().faceCount() - 1;
        check(doc.extrudeFace(baseFace, 2.0) >= 0, "the undo-drag test board is built");
        std::vector<int> solidFaces;
        for (int face = 0; face < doc.mesh().faceCount(); ++face) {
            const wb::Vec3 c = doc.mesh().faceCenter(face);
            if (c.x >= 69.9 && c.x <= 72.1 && c.y >= -0.1 && c.y <= 2.1 &&
                c.z >= -0.1 && c.z <= 2.1)
                solidFaces.push_back(face);
        }
        check(solidFaces.size() == 6, "the undo-drag board has six faces");
        canvas->setTool(ToolKind::Select);
        canvas->selectFaces(solidFaces);
        canvas->setTool(ToolKind::Move);

        glm::dvec2 baseScreen{0.0};
        check(camera.project(wb::Vec3(71.0, 1.0, 2.0), baseScreen),
              "the undo-drag board's top face projects");
        const QPointF baseAt(baseScreen.x, baseScreen.y);
        clickAt(baseAt);
        check(doc.moveInProgress(), "the Move tool holds the clicked board");
        const auto solidHighX = [&]() {
            double high = -1e9;
            for (int face : solidFaces)
                for (int vertex : doc.mesh().faceLoop(face))
                    high = std::max(high, doc.mesh().vertices()[vertex].position.x);
            return high;
        };
        const double highBeforeDrag = solidHighX();
        const QPointF dragAt(baseAt.x() + 80.0, baseAt.y());
        QMouseEvent move(QEvent::MouseMove, dragAt, dragAt, Qt::NoButton, Qt::NoButton,
                         Qt::NoModifier);
        QCoreApplication::sendEvent(canvas, &move);
        check(solidHighX() > highBeforeDrag + 1e-4,
              "the held board follows the pointer before the undo");

        check(canvas->undo(), "undo while holding a Move piece cancels the drag and undoes");
        check(!doc.moveInProgress(), "undo releases the held Move drag");
        check(doc.mesh().faceCount() == facesBefore + 1,
              "undo after cancelling the drag removes the last history step");
        canvas->setTool(ToolKind::Select);
    }

    // Escape leaves the measurements box: it clears typed numbers and returns
    // the keyboard to the canvas without clicking outside first.
    {
        Viewport* canvas = window.viewport();
        auto* box = window.findChild<QLineEdit*>(QStringLiteral("measurementsBox"));
        check(box != nullptr, "the bottom bar names the measurements box");
        if (box) {
            canvas->setTool(ToolKind::Line);
            box->setFocus();
            box->setText(QStringLiteral("50"));
            check(window.focusWidget() == box, "the measurements box holds the keyboard while typing");
            QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QCoreApplication::sendEvent(box, &esc);
            check(box->text().isEmpty(), "Escape clears the measurements box");
            check(window.focusWidget() == canvas,
                  "Escape returns the keyboard to the canvas");
            canvas->setTool(ToolKind::Select);
        }
    }

    // The command bar's camera tools are view modes. Position Camera waits for
    // one click and ends there; Look Around turns with the eye fixed and stays
    // armed between drags; Orbit keeps orbiting between drags; Walk stays armed
    // between drags. Escape must leave any of them without touching the camera,
    // and none may leave a half-finished action in the drawing tool.
    {
        Viewport* canvas = window.viewport();
        canvas->setTool(ToolKind::None);
        canvas->camera().setViewport(800, 600);
        canvas->camera().reset();
        canvas->camera().setTarget(glm::dvec3(0.0));
        canvas->camera().setDistance(10.0);
        canvas->camera().setOrthographic(false);

        auto* position = window.findChild<QAction*>(QStringLiteral("positionCameraAction"));
        auto* look = window.findChild<QAction*>(QStringLiteral("lookAroundAction"));
        auto* orbit = window.findChild<QAction*>(QStringLiteral("orbitAction"));
        auto* walk = window.findChild<QAction*>(QStringLiteral("walkAction"));
        QToolBar* commandBar = window.findChild<QToolBar*>(QStringLiteral("mainToolBar"));
        check(position != nullptr && look != nullptr && orbit != nullptr && walk != nullptr,
              "the window offers Position Camera, Look Around, Orbit and Walk");
        check(commandBar != nullptr && commandBar->actions().contains(position) &&
                  commandBar->actions().contains(look) && commandBar->actions().contains(orbit) &&
                  commandBar->actions().contains(walk),
              "the camera commands sit on the command bar");
        check(position && position->shortcut() == QKeySequence(QStringLiteral("Ctrl+Shift+C")),
              "Position Camera has a shortcut");
        check(look && look->shortcut() == QKeySequence(QStringLiteral("Ctrl+Shift+L")),
              "Look Around has a shortcut");
        check(orbit && orbit->shortcut() == QKeySequence(QStringLiteral("Ctrl+Shift+O")),
              "Orbit has a shortcut");
        check(walk && walk->shortcut() == QKeySequence(QStringLiteral("Ctrl+Shift+W")),
              "Walk has a shortcut");
        check(position && position->toolTip().contains(QStringLiteral("Ctrl+Shift+C")),
              "the Position Camera tooltip names its shortcut");
        check(look && look->toolTip().contains(QStringLiteral("Ctrl+Shift+L")),
              "the Look Around tooltip names its shortcut");
        check(orbit && orbit->toolTip().contains(QStringLiteral("Ctrl+Shift+O")),
              "the Orbit tooltip names its shortcut");
        check(walk && walk->toolTip().contains(QStringLiteral("Ctrl+Shift+W")),
              "the Walk tooltip names its shortcut");

        QMenu* viewMenu = nullptr;
        for (QMenu* menu : window.findChildren<QMenu*>()) {
            if (menu->title() == QStringLiteral("&View")) viewMenu = menu;
        }
        check(viewMenu != nullptr, "the View menu is there");
        if (viewMenu) {
            const QList<QAction*> entries = viewMenu->actions();
            check(!entries.contains(position) && !entries.contains(look) &&
                      !entries.contains(orbit) && !entries.contains(walk),
                  "the camera commands are not duplicated in View");
            QAction* materials = nullptr;
            QAction* joints = nullptr;
            for (QAction* action : window.findChildren<QAction*>()) {
                if (action->text() == QStringLiteral("&Materials")) materials = action;
                if (action->text() == QStringLiteral("&Joints")) joints = action;
            }
            check(materials != nullptr && joints != nullptr,
                  "the Materials and Joints card actions still exist");
            check(!entries.contains(materials) && !entries.contains(joints),
                  "their duplicate entries are gone from View");
        }

        if (position) {
            position->trigger();
            check(canvas->positioningCamera(), "Position Camera waits for a click");
            check(position->isChecked(), "the Position Camera button reads as pressed");

            const glm::dvec3 before = canvas->camera().eye();
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &escape);
            check(!canvas->positioningCamera(), "Escape leaves Position Camera");
            check(!position->isChecked(), "the Position Camera button comes back up");
            check(glm::distance(canvas->camera().eye(), before) < 1e-12,
                  "leaving Position Camera does not move the camera");

            position->trigger();
            const QPointF groundAt(600.0, 500.0);
            QMouseEvent press(QEvent::MouseButtonPress, groundAt, groundAt,
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &press);
            QMouseEvent release(QEvent::MouseButtonRelease, groundAt, groundAt,
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &release);
            check(!canvas->positioningCamera(), "the placement click ends Position Camera");
            check(glm::length(canvas->camera().target()) < 1e-9,
                  "standing leaves the orbit target where it was");
            check(glm::distance(canvas->camera().eye(), canvas->camera().target()) > 1.0,
                  "the eye lands away from the target on the picked ground");
        }

        if (look) {
            look->trigger();
            check(canvas->lookingAround(), "Look Around waits for a drag");
            check(look->isChecked(), "the Look Around button reads as pressed");

            const glm::dvec3 eye = canvas->camera().eye();
            const glm::dvec3 forward =
                glm::normalize(canvas->camera().target() - canvas->camera().eye());
            const QPointF from(400.0, 300.0);
            const QPointF to(520.0, 300.0);
            QMouseEvent press(QEvent::MouseButtonPress, from, from, Qt::LeftButton,
                              Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &press);
            QMouseEvent move(QEvent::MouseMove, to, to, Qt::NoButton, Qt::LeftButton,
                             Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &move);

            const glm::dvec3 turned =
                glm::normalize(canvas->camera().target() - canvas->camera().eye());
            check(glm::distance(canvas->camera().eye(), eye) < 1e-9,
                  "Look Around keeps the eye still while dragging");
            check(glm::length(glm::cross(forward, turned)) > 1e-6,
                  "dragging turns the view");

            QMouseEvent release(QEvent::MouseButtonRelease, to, to, Qt::LeftButton,
                                Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &release);
            check(canvas->lookingAround(), "releasing leaves Look Around armed for the next drag");
            check(look->isChecked(), "the Look Around button stays pressed between drags");

            const glm::dvec3 after = canvas->camera().eye();
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &escape);
            check(!canvas->lookingAround(), "Escape leaves Look Around");
            check(!look->isChecked(), "the Look Around button comes back up");
            check(glm::distance(canvas->camera().eye(), after) < 1e-12,
                  "leaving Look Around does not move the camera");
        }

        if (orbit) {
            orbit->trigger();
            check(canvas->orbitingTool(), "Orbit arms a drag-to-orbit mode");
            check(orbit->isChecked(), "the Orbit button reads as pressed");

            const glm::dvec3 eye = canvas->camera().eye();
            const glm::dvec3 target = canvas->camera().target();
            const double distance = glm::distance(eye, target);
            const glm::dvec3 forward = glm::normalize(target - eye);
            const QPointF from(400.0, 300.0);
            const QPointF to(520.0, 300.0);
            QMouseEvent press(QEvent::MouseButtonPress, from, from, Qt::LeftButton,
                              Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &press);
            QMouseEvent move(QEvent::MouseMove, to, to, Qt::NoButton, Qt::LeftButton,
                             Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &move);
            QMouseEvent release(QEvent::MouseButtonRelease, to, to, Qt::LeftButton,
                                Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &release);

            const glm::dvec3 turned =
                glm::normalize(canvas->camera().target() - canvas->camera().eye());
            check(glm::length(glm::cross(forward, turned)) > 1e-6,
                  "left-dragging in Orbit turns the view");
            check(glm::distance(canvas->camera().eye(), canvas->camera().target()) > distance - 1e-6 &&
                      glm::distance(canvas->camera().eye(), canvas->camera().target()) <
                          distance + 1e-6,
                  "Orbit turns about the target and keeps the distance");
            check(glm::distance(canvas->camera().target(), target) < 1e-9,
                  "Orbit leaves the target where it was");
            check(canvas->orbitingTool(), "releasing leaves Orbit armed for the next drag");
            check(orbit->isChecked(), "the Orbit button stays pressed between drags");

            const glm::dvec3 after = canvas->camera().eye();
            QKeyEvent escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &escape);
            check(!canvas->orbitingTool(), "Escape leaves Orbit");
            check(!orbit->isChecked(), "the Orbit button comes back up");
            check(glm::distance(canvas->camera().eye(), after) < 1e-12,
                  "leaving Orbit does not move the camera");
        }

        if (walk) {
            // Enter from a selected tool through the palette itself, so the check
            // covers the state the user actually sees.
            QAction* selectTool = nullptr;
            for (QAction* action : window.findChildren<QAction*>()) {
                if (action->isCheckable() && action->text() == QStringLiteral("Select"))
                    selectTool = action;
            }
            check(selectTool != nullptr, "the palette has a Select tool");
            if (selectTool) selectTool->trigger();
            auto* modeLabel = window.findChild<QLabel*>(QStringLiteral("modeLabel"));
            check(modeLabel != nullptr, "the status bar has a mode readout");

            canvas->camera().reset();
            canvas->camera().setTarget(glm::dvec3(0.0, 100.0, 1.0));
            check(canvas->camera().standAt(glm::dvec3(0.0, 104.0, 2.0)),
                  "the walk test places the eye facing the wall");
            check(window.document().mesh().addFaceWelded(
                      {wb::Vec3(-2.0, 102.0, 0.0), wb::Vec3(2.0, 102.0, 0.0),
                       wb::Vec3(2.0, 102.0, 3.0), wb::Vec3(-2.0, 102.0, 3.0)}) >= 0,
                  "a wall is built across the walk path");

            walk->trigger();
            check(canvas->walking(), "Walk stays armed until it is left");
            check(walk->isChecked(), "the Walk button reads as pressed");
            check(selectTool && !selectTool->isChecked(),
                  "Walk leaves no drawing tool selected in the palette");
            check(modeLabel && modeLabel->text().contains(QStringLiteral("Walking")),
                  "the status readout names the walking mode");

            const auto drag = [canvas](const QPointF& from, const QPointF& to,
                                       Qt::KeyboardModifiers modifiers) {
                QMouseEvent press(QEvent::MouseButtonPress, from, from, Qt::LeftButton,
                                  Qt::LeftButton, modifiers);
                QCoreApplication::sendEvent(canvas, &press);
                QMouseEvent move(QEvent::MouseMove, to, to, Qt::NoButton, Qt::LeftButton,
                                 modifiers);
                QCoreApplication::sendEvent(canvas, &move);
                QMouseEvent release(QEvent::MouseButtonRelease, to, to, Qt::LeftButton,
                                    Qt::NoButton, modifiers);
                QCoreApplication::sendEvent(canvas, &release);
            };

            drag(QPointF(400.0, 500.0), QPointF(400.0, 0.0), Qt::NoModifier);
            const double blockedY = canvas->camera().eye().y;
            check(blockedY > 102.0 && blockedY < 104.0,
                  "walking stops at the wall instead of passing through it");
            check(canvas->walking(), "the drag leaves Walk armed for the next step");

            drag(QPointF(400.0, 500.0), QPointF(400.0, 0.0), Qt::AltModifier);
            check(canvas->camera().eye().y < 102.0,
                  "Alt lets the walk pass through the wall");

            // Shift lifts the eye, and the next forward step keeps that height.
            const double heightBefore = canvas->camera().eye().z;
            drag(QPointF(400.0, 300.0), QPointF(400.0, 200.0), Qt::ShiftModifier);
            const double lifted = canvas->camera().eye().z;
            check(lifted > heightBefore + 0.5, "Shift raises the walking eye");
            drag(QPointF(400.0, 300.0), QPointF(400.0, 200.0), Qt::NoModifier);
            check(std::abs(canvas->camera().eye().z - lifted) < 1e-9,
                  "a forward step keeps the height Shift set");

            // Ctrl runs: the same drag carries about three times as far.
            const double walkStart = canvas->camera().eye().y;
            drag(QPointF(400.0, 300.0), QPointF(400.0, 400.0), Qt::NoModifier);
            const double walked = canvas->camera().eye().y - walkStart;
            const double runStart = canvas->camera().eye().y;
            drag(QPointF(400.0, 300.0), QPointF(400.0, 400.0), Qt::ControlModifier);
            const double ran = canvas->camera().eye().y - runStart;
            check(walked > 0.0 && ran > walked * 2.5,
                  "Ctrl makes the same drag walk about three times as far");

            // An orbit while Walk is armed moves the eye. The next step must keep
            // the height the eye has then, not snap back to where Walk started.
            canvas->camera().setTarget(glm::dvec3(40.0, 110.0, 2.0));
            check(canvas->camera().standAt(glm::dvec3(40.0, 114.0, 2.0)),
                  "the walk test places the eye for the orbit check");
            canvas->camera().orbit(0.0, -60.0);
            const double afterOrbit = canvas->camera().eye().z;
            drag(QPointF(400.0, 300.0), QPointF(400.0, 200.0), Qt::NoModifier);
            check(std::abs(canvas->camera().eye().z - afterOrbit) < 1e-9,
                  "an orbit does not reset the walking height");

            // A beam over the path is above the eye ray and the low probe, so
            // only a head probe stops the walk under it.
            canvas->camera().setTarget(glm::dvec3(20.0, 110.0, 2.0));
            check(canvas->camera().standAt(glm::dvec3(20.0, 114.0, 2.0)),
                  "the walk test places the eye under the beam");
            check(window.document().mesh().addFaceWelded(
                      {wb::Vec3(19.0, 108.0, 2.10), wb::Vec3(21.0, 108.0, 2.10),
                       wb::Vec3(21.0, 112.0, 2.10), wb::Vec3(19.0, 112.0, 2.10)}) >= 0,
                  "a low beam is built over the walk path");
            drag(QPointF(400.0, 500.0), QPointF(400.0, 0.0), Qt::NoModifier);
            check(canvas->camera().eye().y > 111.9,
                  "a low beam stops the walk instead of being walked through");

            // A thin post beside the walking line is still in the body's width.
            canvas->camera().setTarget(glm::dvec3(40.0, 110.0, 2.0));
            check(canvas->camera().standAt(glm::dvec3(40.0, 114.0, 2.0)),
                  "the walk test places the eye beside the thin post");
            check(window.document().mesh().addFaceWelded(
                      {wb::Vec3(40.12, 110.0, 0.0), wb::Vec3(40.12, 113.0, 0.0),
                       wb::Vec3(40.12, 113.0, 3.0), wb::Vec3(40.12, 110.0, 3.0)}) >= 0,
                  "a thin post is built beside the walk path");
            drag(QPointF(400.0, 500.0), QPointF(400.0, -200.0), Qt::NoModifier);
            check(canvas->camera().eye().y > 112.9,
                  "the body's width stops at a thin post beside the path");

            QKeyEvent leaveWalk(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QCoreApplication::sendEvent(canvas, &leaveWalk);
            check(!canvas->walking(), "Escape leaves Walk");
            check(!walk->isChecked(), "the Walk button comes back up");
            check(selectTool && selectTool->isChecked(),
                  "leaving Walk restores the selected tool in the palette");
            check(modeLabel && !modeLabel->text().contains(QStringLiteral("Walking")),
                  "the status readout leaves the walking mode behind");
        }
    }

    // --- The joint's placement readouts, painted rather than compiled ------
    // The boxes and their dotted leaders are QPainter work that nothing else
    // looks at: paint them into an image and hold the two things the drawing
    // promises — ink appears, and it sits outside the footprint it describes.
    {
        const int width = 360;
        const int height = 260;
        QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);

        Camera labelCamera;
        labelCamera.setViewport(width, height);
        labelCamera.setTarget(wb::Vec3(0.0, 0.0, 0.0));
        labelCamera.setDistance(3.0);

        const std::vector<wb::Vec3> footprint = {
            wb::Vec3(-0.05, -0.03, 0.0), wb::Vec3(0.05, -0.03, 0.0),
            wb::Vec3(0.05, 0.03, 0.0), wb::Vec3(-0.05, 0.03, 0.0)};
        const std::vector<wb::PlacementGap> gaps = {
            {wb::Vec3(-0.05, -0.03, 0.0), wb::Vec3(-0.30, -0.03, 0.0), 0.25},
            {wb::Vec3(0.05, 0.03, 0.0), wb::Vec3(0.30, 0.03, 0.0), 0.25},
            {wb::Vec3(-0.05, 0.03, 0.0), wb::Vec3(-0.05, 0.30, 0.0), 0.27},
            {wb::Vec3(0.05, -0.03, 0.0), wb::Vec3(0.05, -0.30, 0.0), 0.27}};

        {
            QPainter painter(&image);
            painter.setRenderHint(QPainter::Antialiasing, true);
            // Pinned, so the ink counted below is the readout's own and not the
            // machine's default font. On Windows the offscreen platform reads
            // fonts only from QT_QPA_FONTDIR; with that unset the font database is
            // empty, every label measured as nothing and four 10 x 6 px boxes
            // were all that was painted (41 dark pixels, session 309). DejaVu Sans
            // is on an ordinary Linux install, Segoe UI and Arial on Windows, and
            // Qt takes the first family that exists.
            QFont labelFont;
            labelFont.setFamilies({QStringLiteral("DejaVu Sans"), QStringLiteral("Segoe UI"),
                                   QStringLiteral("Arial"), QStringLiteral("Liberation Sans")});
            labelFont.setPixelSize(12);
            painter.setFont(labelFont);
            wb::drawJointPlacementLabels(painter, labelCamera, footprint, gaps,
                                         wb::Unit::Millimeter, width, height);
        }

        // The footprint's own screen box, so ink can be counted outside it.
        QRectF footprintBox;
        for (const wb::Vec3& point : footprint) {
            glm::dvec2 projected;
            if (!labelCamera.project(point, projected)) continue;
            const QRectF cell(projected.x, projected.y, 1.0, 1.0);
            footprintBox = footprintBox.isNull() ? cell : footprintBox.united(cell);
        }
        footprintBox = footprintBox.adjusted(-3.0, -3.0, 3.0, 3.0);

        int total = 0;
        int outside = 0;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                if (qGray(image.pixel(x, y)) > 200) continue;
                ++total;
                if (!footprintBox.contains(QPointF(x + 0.5, y + 0.5))) ++outside;
            }
        }
        const std::string inkReport =
            "the placement readouts put ink on the canvas, got " + std::to_string(total);
        check(total > 200, inkReport.c_str());
        const std::string outsideReport =
            "most of that ink sits outside the footprint, got " + std::to_string(outside) +
            " of " + std::to_string(total);
        check(outside > total / 2, outsideReport.c_str());

        // With no gap there is nothing to draw.
        QImage empty(width, height, QImage::Format_ARGB32_Premultiplied);
        empty.fill(Qt::white);
        {
            QPainter painter(&empty);
            wb::drawJointPlacementLabels(painter, labelCamera, footprint, {},
                                         wb::Unit::Millimeter, width, height);
        }
        bool blank = true;
        for (int y = 0; y < height && blank; ++y)
            for (int x = 0; x < width && blank; ++x)
                if (qGray(empty.pixel(x, y)) <= 200) blank = false;
        check(blank, "no readouts are drawn when there is no gap");
    }

    // --- Groups & Components follows the editor selection ----------------
    // Selecting a group's face in the viewport highlights that group's row in
    // the side card, and clearing or mixing the selection removes the highlight.
    {
        Viewport* canvas = window.viewport();
        wb::Document& model = window.document();
        QAction* collectionsAction = nullptr;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("G&roups & Components"))
                collectionsAction = action;
        }
        auto* panel = window.findChild<CollectionsPanel*>();
        auto* list = panel ? panel->findChild<QListWidget*>() : nullptr;
        check(collectionsAction != nullptr && panel != nullptr && list != nullptr,
              "the Groups & Components card is available for selection sync");
        if (collectionsAction && panel && list) {
            const auto addQuad = [&model](double x) {
                const int before = model.mesh().faceCount();
                model.addFace({wb::Vec3(x, 200.0, 0.0), wb::Vec3(x + 1.0, 200.0, 0.0),
                               wb::Vec3(x + 1.0, 201.0, 0.0), wb::Vec3(x, 201.0, 0.0)});
                return model.mesh().faceCount() > before ? before : -1;
            };
            const int faceA = addQuad(200.0);
            const int faceB = addQuad(203.0);
            const int faceC = addQuad(206.0);
            check(faceA >= 0 && faceB >= 0 && faceC >= 0,
                  "three faces are drawn for collection selection sync");
            if (faceA >= 0 && faceB >= 0 && faceC >= 0) {
                canvas->selectFaces({});
                model.createGroup({faceA}, "Sync A");
                model.createGroup({faceB}, "Sync B");
                model.createComponent({faceC}, "Sync C");
                collectionsAction->setChecked(true);
                panel->refresh();

                const auto rowOf = [list](const QString& name) {
                    for (int row = 0; row < list->count(); ++row) {
                        QWidget* widget = list->itemWidget(list->item(row));
                        QLabel* label = widget ? widget->findChild<QLabel*>() : nullptr;
                        if (label && label->text().contains(name)) return row;
                    }
                    return -1;
                };
                const int rowA = rowOf(QStringLiteral("Sync A"));
                const int rowB = rowOf(QStringLiteral("Sync B"));
                const int rowC = rowOf(QStringLiteral("Sync C"));
                check(rowA >= 0 && rowB >= 0 && rowC >= 0,
                      "the new groups and component appear in the card");

                canvas->selectFaces({faceB});
                check(list->currentRow() == rowB,
                      "selecting a group in the editor highlights its row");
                canvas->selectFaces({faceA});
                check(list->currentRow() == rowA,
                      "selecting another group moves the highlight");
                canvas->selectFaces({faceC});
                check(list->currentRow() == rowC,
                      "selecting a component in the editor highlights its row");
                canvas->selectFaces({faceA, faceB});
                check(list->currentRow() == -1,
                      "a mixed selection clears the collection highlight");
                canvas->selectFaces({});
                check(list->currentRow() == -1,
                      "an empty selection leaves no collection highlighted");
                collectionsAction->setChecked(false);
            }
        }
    }

    // --- Groups & Components lists individual linked placements ----------
    {
        CollectionsPanel placementPanel;
        wb::Document placementModel;
        placementModel.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                                wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
        const int component = placementModel.createComponent({0}, "Panel");
        const int firstCopy = placementModel.addComponentInstance(component, wb::Vec3(2.0, 0.0, 0.0));
        const int secondCopy = placementModel.addComponentInstance(component, wb::Vec3(4.0, 0.0, 0.0));
        check(component > 0 && firstCopy > 0 && secondCopy > 0,
              "a component with two linked placements exists for the panel");
        placementPanel.setDocument(&placementModel);
        auto* list = placementPanel.findChild<QListWidget*>();
        check(list != nullptr, "the Groups & Components panel has its list");
        if (list) {
            check(list->count() == 3,
                  "the panel lists the component and both linked placements");
            const auto rowText = [list](int row) {
                QWidget* widget = list->itemWidget(list->item(row));
                QLabel* label = widget ? widget->findChild<QLabel*>() : nullptr;
                return label ? label->text() : QString();
            };
            const auto rowContaining = [&rowText, list](const QString& text) {
                for (int row = 0; row < list->count(); ++row)
                    if (rowText(row).contains(text)) return row;
                return -1;
            };
            const int componentRow = rowContaining(QStringLiteral("Component"));
            const int copyRow = rowContaining(QStringLiteral("Linked copy 1"));
            check(placementModel.componentInstanceCount(component) == 3,
                  "the component reports its total placement count");
            check(componentRow >= 0, "the component row is listed");
            check(componentRow >= 0 && rowText(componentRow).contains(QStringLiteral("3 placement")),
                  "the component row shows its total placement count");
            check(copyRow >= 0, "the first linked placement has its own row");
            check(rowContaining(QStringLiteral("Linked copy 2")) >= 0,
                  "the second linked placement has its own row");

            std::vector<int> chosen;
            QObject::connect(&placementPanel, &CollectionsPanel::instancesSelected,
                             [&chosen](const std::vector<int>& instances) { chosen = instances; });
            if (copyRow >= 0) {
                QMetaObject::invokeMethod(list, "itemClicked", Qt::DirectConnection,
                                          Q_ARG(QListWidgetItem*, list->item(copyRow)));
                check(chosen.size() == 1 && chosen.front() == firstCopy,
                      "clicking a placement row asks to select that placement id");
            }

            placementModel.selection().clear();
            placementModel.selection().instances = {secondCopy};
            placementPanel.refresh();
            const int secondRow = rowContaining(QStringLiteral("Linked copy 2"));
            check(secondRow >= 0 && list->currentRow() == secondRow,
                  "a placement selected in the viewport highlights its row");

            if (copyRow >= 0) {
                QWidget* rowWidget = list->itemWidget(list->item(copyRow));
                QToolButton* remove = nullptr;
                for (QToolButton* button : rowWidget->findChildren<QToolButton*>())
                    if (button->text() == QStringLiteral("✕")) remove = button;
                check(remove != nullptr, "a linked placement row has its own remove control");
                if (remove) {
                    remove->click();
                    check(placementModel.componentInstances().size() == 1,
                          "removing a placement leaves the other copy alone");
                    check(placementModel.components().size() == 1 &&
                              placementModel.mesh().faceCount() == 1,
                          "removing a placement leaves the definition and its face");
                    check(list->count() == 2,
                          "the panel drops the removed placement row");
                }
            }

            check(placementModel.renameComponentInstance(secondCopy, "Corner post"),
                  "the remaining placement can be renamed");
            placementPanel.refresh();
            const int namedRow = rowContaining(QStringLiteral("Corner post"));
            check(namedRow >= 0, "a named placement shows its own name in the panel");
            if (namedRow >= 0) {
                QWidget* rowWidget = list->itemWidget(list->item(namedRow));
                QToolButton* explode = rowWidget
                                           ? rowWidget->findChild<QToolButton*>(
                                                 QStringLiteral("explodePlacement"))
                                           : nullptr;
                check(explode != nullptr, "a linked placement row has an explode control");
                if (explode) {
                    explode->click();
                    check(placementModel.componentInstances().empty(),
                          "exploding a placement removes only that copy");
                    check(placementModel.components().size() == 1 &&
                              placementModel.mesh().faceCount() == 2,
                          "exploding leaves the definition and adds the loose face");
                    check(placementModel.selection().faces.size() == 1,
                          "the exploded geometry is selected");
                    check(list->count() == 1, "the panel drops the exploded placement row");
                }
            }
        }
    }

    // --- Parts view in the Collections card -------------------------------
    // A board group and a component show as parts with finished size and
    // count; a non-box group says bounding box; an ungrouped solid is a hint
    // with a button to group it, not a part.
    {
        CollectionsPanel partsPanel;
        wb::Document partsModel;
        const auto groupFaces = [&partsModel](const std::string& name) {
            for (const wb::Group& group : partsModel.groups()) {
                if (group.name != name) continue;
                std::vector<int> faces;
                for (int id : group.faceIds) {
                    const int index = partsModel.mesh().faceIndexById(id);
                    if (index >= 0) faces.push_back(index);
                }
                return faces;
            }
            return std::vector<int>{};
        };

        const int top = partsModel.addBoard(wb::Vec3(0.0, 0.0, 0.0), 1.6, 0.03, 0.9, "Top");
        const int legBoard =
            partsModel.addBoard(wb::Vec3(0.0, 2.0, 0.0), 0.72, 0.07, 0.07, "Leg");
        const std::vector<int> legFaces = groupFaces("Leg");
        const int leg = partsModel.createComponent(legFaces, "Leg");
        const int legCopy = partsModel.addComponentInstance(leg, wb::Vec3(2.0, 0.0, 0.0));
        const int waste =
            partsModel.addBoard(wb::Vec3(0.0, 4.0, 0.0), 0.5, 0.05, 0.2, "Waste");
        partsModel.removeGroup(waste);
        partsModel.addFace({wb::Vec3(5.0, 0.0, 0.0), wb::Vec3(5.4, 0.0, 0.0),
                            wb::Vec3(5.4, 0.3, 0.0), wb::Vec3(5.0, 0.3, 0.0)});
        partsModel.createGroup({partsModel.mesh().faceCount() - 1}, "Shape");
        check(top >= 0 && legBoard >= 0 && leg >= 0 && legCopy > 0 && waste >= 0,
              "the parts model is built");

        partsPanel.setDocument(&partsModel);
        partsPanel.setView(1);
        auto* list = partsPanel.findChild<QListWidget*>();
        check(list != nullptr, "the Parts view has its list");
        if (list) {
            const auto rowLabel = [list](int row, const QString& objectName) {
                QWidget* widget = list->itemWidget(list->item(row));
                QLabel* label =
                    widget ? widget->findChild<QLabel*>(objectName) : nullptr;
                return label ? label->text() : QString();
            };
            const auto rowNamed = [&rowLabel, list](const QString& name) {
                for (int row = 0; row < list->count(); ++row)
                    if (rowLabel(row, QStringLiteral("collectionRow")) == name) return row;
                return -1;
            };

            check(list->count() == 4,
                  "the Parts view lists three parts and one ungrouped hint");
            const int topRow = rowNamed(QStringLiteral("Top"));
            const int shapeRow = rowNamed(QStringLiteral("Shape"));
            const int legRow = rowNamed(QStringLiteral("Leg"));
            check(topRow >= 0 && shapeRow >= 0 && legRow >= 0,
                  "the Parts view lists the board, the non-box and the component");
            if (topRow >= 0) {
                check(rowLabel(topRow, QStringLiteral("partSize")) ==
                          QStringLiteral("1600 × 900 × 30 mm"),
                      "a board row shows its finished size");
                check(rowLabel(topRow, QStringLiteral("partQty")) == QStringLiteral("1"),
                      "a group part counts once");
                check(rowLabel(topRow, QStringLiteral("partDetail")) ==
                          QStringLiteral("Plain · Grain: Length · Total: 1600 mm"),
                      "a board row shows material, grain and total length");
            }
            if (shapeRow >= 0) {
                const QString size = rowLabel(shapeRow, QStringLiteral("partSize"));
                check(size.startsWith(QStringLiteral("Bounding box")),
                      "a non-box part is labelled as a bounding box, not a board size");
                check(rowLabel(shapeRow, QStringLiteral("partDetail")) ==
                          QStringLiteral("Plain · Grain: Length"),
                      "a non-box row shows material and grain without a total");
            }
            if (legRow >= 0) {
                check(rowLabel(legRow, QStringLiteral("partQty")) == QStringLiteral("2"),
                      "a component part counts every placement");
                check(rowLabel(legRow, QStringLiteral("partDetail")) ==
                          QStringLiteral("Plain · Grain: Length · Total: 1440 mm"),
                      "a component row totals its placements");
            }

            QLabel* totalLabel =
                partsPanel.findChild<QLabel*>(QStringLiteral("partsTotal"));
            check(totalLabel && totalLabel->text() ==
                                    QStringLiteral("4 piece(s) · Total length: 3040 mm"),
                  "the Parts view totals the pieces and board length");
            QToolButton* exportButton =
                partsPanel.findChild<QToolButton*>(QStringLiteral("exportCutList"));
            check(exportButton != nullptr, "the Parts view offers Export cut list");
            if (exportButton) {
                int asked = 0;
                QObject::connect(&partsPanel, &CollectionsPanel::cutListExportRequested,
                                 [&asked]() { ++asked; });
                exportButton->click();
                check(asked == 1, "the Export cut list button asks the shell to export");
            }

            QTemporaryDir csvDir;
            const QString csvPath = csvDir.filePath(QStringLiteral("cut_list.csv"));
            std::string csvError;
            const bool csvWritten =
                exportCutListCsv(partsModel, wb::Unit::Millimeter, csvPath, &csvError);
            check(csvWritten, ("the cut list CSV is written: " + csvError).c_str());
            if (csvWritten) {
                QFile csvFile(csvPath);
                const bool opened = csvFile.open(QIODevice::ReadOnly);
                const QString text = opened ? QString::fromUtf8(csvFile.readAll()) : QString();
                const QStringList lines = text.split(QStringLiteral("\r\n"), Qt::SkipEmptyParts);
                check(lines.value(0) ==
                          QStringLiteral("Part,Quantity,Finished size,Material,Grain,Total length"),
                      "the cut list has its header");
                check(lines.value(1) ==
                          QStringLiteral("Top,1,1600 × 900 × 30 mm,Plain,Length,1600 mm"),
                      "a board row has its size, material, grain and total");
                check(lines.value(2) ==
                          QStringLiteral("Shape,1,Bounding box 400 × 300 × 0 mm,Plain,Length,"),
                      "a non-box row has a bounding box and no total");
                check(lines.value(3) ==
                          QStringLiteral("Leg,2,720 × 70 × 70 mm,Plain,Length,1440 mm"),
                      "a component row totals its placements");
                check(lines.value(4) == QStringLiteral("Total,4,,,,3040 mm"),
                      "the cut list ends with the totals");
            }

            std::vector<int> selectedFaces;
            std::vector<int> selectedInstances;
            bool partSelection = false;
            QObject::connect(&partsPanel, &CollectionsPanel::partSelected,
                             [&](const std::vector<int>& faces,
                                 const std::vector<int>& instances) {
                                 partSelection = true;
                                 selectedFaces = faces;
                                 selectedInstances = instances;
                             });
            if (legRow >= 0) {
                QMetaObject::invokeMethod(list, "itemClicked", Qt::DirectConnection,
                                          Q_ARG(QListWidgetItem*, list->item(legRow)));
                check(partSelection && !selectedFaces.empty() &&
                          selectedInstances.size() == 1 &&
                          selectedInstances.front() == legCopy,
                      "clicking a part selects its faces and every linked placement");
            }

            QToolButton* groupButton = nullptr;
            if (list->count() > 0) {
                QWidget* hintWidget = list->itemWidget(list->item(list->count() - 1));
                groupButton = hintWidget ? hintWidget->findChild<QToolButton*>(
                                               QStringLiteral("groupUngrouped"))
                                         : nullptr;
            }
            check(groupButton != nullptr, "the ungrouped hint offers a Group them button");
            if (groupButton) {
                const std::size_t before = partsModel.groups().size();
                groupButton->click();
                check(partsModel.groups().size() == before + 1,
                      "Group them groups the ungrouped solid");
                bool hintLeft = false;
                for (int row = 0; row < list->count(); ++row) {
                    QWidget* widget = list->itemWidget(list->item(row));
                    if (widget && widget->findChild<QLabel*>(QStringLiteral("partHint")))
                        hintLeft = true;
                }
                check(list->count() == 4 && rowNamed(QStringLiteral("Shape")) >= 0 &&
                          !hintLeft,
                      "the hint row goes away once the solid is grouped");
            }
        }
    }

    // --- Nested component placements in Groups & Components --------------
    // A definition inside another shows its explicit placements, hides the
    // structural base occurrence, keeps nested selection sync, and can copy a
    // face-less assembly using its nested child bounds; the viewport refuses
    // to select a base occurrence even when asked directly.
    {
        CollectionsPanel nestedPanel;
        wb::Document nestedModel;
        nestedModel.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                             wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
        nestedModel.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(5.0, 0.0, 0.0),
                             wb::Vec3(5.0, 1.0, 0.0), wb::Vec3(4.0, 1.0, 0.0)});
        const int bolt = nestedModel.createComponent({0}, "Nested Bolt");
        const int bracket = nestedModel.createComponent({1}, "Nested Bracket");
        const int baseOccurrence = nestedModel.addNestedComponentInstance(
            bracket, bolt, wb::InstanceTransform::identity(), true);
        const int nestedExtra = nestedModel.addNestedComponentInstance(
            bracket, bolt, wb::InstanceTransform::translated(wb::Vec3(2.0, 0.0, 0.0)));
        const int nestedTop = nestedModel.addComponentInstance(
            bracket, wb::InstanceTransform::translated(wb::Vec3(10.0, 0.0, 0.0)));
        check(bolt > 0 && bracket > 0 && baseOccurrence > 0 && nestedExtra > 0 &&
                  nestedTop > 0,
              "the nested panel model is built");
        check(nestedModel.renameComponentInstance(nestedExtra, "Spare bolt") &&
                  nestedModel.renameComponentInstance(nestedTop, "Rack unit"),
              "the nested placements are named");
        nestedPanel.setDocument(&nestedModel);
        auto* list = nestedPanel.findChild<QListWidget*>();
        check(list != nullptr, "the nested panel has its list");
        if (list) {
            const auto rowText = [list](int row) {
                QWidget* widget = list->itemWidget(list->item(row));
                QLabel* label = widget ? widget->findChild<QLabel*>() : nullptr;
                return label ? label->text() : QString();
            };
            const auto rowContaining = [&rowText, list](const QString& text) {
                for (int row = 0; row < list->count(); ++row)
                    if (rowText(row).contains(text)) return row;
                return -1;
            };
            const std::string nestedRowReport =
                "the nested panel lists two definitions and two explicit placements, got " +
                std::to_string(list->count());
            check(list->count() == 4, nestedRowReport.c_str());
            const int bracketRow = rowContaining(QStringLiteral("Component · Nested Bracket"));
            const int boltRow = rowContaining(QStringLiteral("Component · Nested Bolt"));
            const int spareRow = rowContaining(QStringLiteral("Spare bolt"));
            const int rackRow = rowContaining(QStringLiteral("Rack unit"));
            check(bracketRow >= 0 && boltRow >= 0 && spareRow >= 0 && rackRow >= 0,
                  "both definitions and explicit nested/top-level placements are listed");
            check(rowContaining(QStringLiteral("Linked copy")) < 0,
                  "the structural base occurrence gets no placement row");
            check(boltRow >= 0 && rowText(boltRow).contains(QStringLiteral("2 placement")),
                  "the child definition counts its base and explicit nested placement");
            check(bracketRow >= 0 && rowText(bracketRow).contains(QStringLiteral("2 placement")),
                  "the parent definition counts its base and top-level placement");

            std::vector<int> chosen;
            QObject::connect(&nestedPanel, &CollectionsPanel::instancesSelected,
                             [&chosen](const std::vector<int>& instances) {
                                 chosen = instances;
                             });
            if (spareRow >= 0) {
                QMetaObject::invokeMethod(list, "itemClicked", Qt::DirectConnection,
                                          Q_ARG(QListWidgetItem*, list->item(spareRow)));
                check(chosen.size() == 1 && chosen.front() == nestedExtra,
                      "clicking a nested placement row selects its placement id");
                QWidget* spareWidget = list->itemWidget(list->item(spareRow));
                QToolButton* explode =
                    spareWidget ? spareWidget->findChild<QToolButton*>(
                                      QStringLiteral("explodePlacement"))
                                : nullptr;
                check(explode != nullptr,
                      "a nested placement row has its own explode control");
            }
            if (rackRow >= 0) {
                QMetaObject::invokeMethod(list, "itemClicked", Qt::DirectConnection,
                                          Q_ARG(QListWidgetItem*, list->item(rackRow)));
                check(chosen.size() == 1 && chosen.front() == nestedTop,
                      "clicking a top-level placement row selects its placement id");
            }

            nestedModel.selection().clear();
            nestedModel.selection().instances = {baseOccurrence};
            nestedPanel.refresh();
            check(list->currentRow() == -1,
                  "selecting a base occurrence leaves no placement row highlighted");
            nestedModel.selection().instances = {nestedExtra};
            nestedPanel.refresh();
            const int spareAgain = rowContaining(QStringLiteral("Spare bolt"));
            check(spareAgain >= 0 && list->currentRow() == spareAgain,
                  "a nested placement selected in the viewport highlights its row");

            // Clicking the remove control on the nested placement drops only
            // that row and leaves the base occurrence and top-level copy.
            if (spareAgain >= 0) {
                QWidget* spareWidget = list->itemWidget(list->item(spareAgain));
                QToolButton* remove = nullptr;
                if (spareWidget) {
                    for (QToolButton* button : spareWidget->findChildren<QToolButton*>())
                        if (button->text() == QStringLiteral("✕")) remove = button;
                }
                check(remove != nullptr, "a nested placement row has its own remove control");
                if (remove) {
                    remove->click();
                    check(nestedModel.componentInstance(nestedExtra) == nullptr &&
                              nestedModel.componentInstance(baseOccurrence) != nullptr &&
                              nestedModel.componentInstance(nestedTop) != nullptr,
                          "removing a nested placement leaves the base occurrence and root copy");
                    check(list->count() == 3,
                          "the panel drops the removed nested placement row");
                }
            }

            // A face-less assembly shows its definition row and copies clear
            // of its nested child bounds.
            const int assembly = nestedModel.createEmptyComponent("Empty Frame");
            const int nestedChild = nestedModel.addNestedComponentInstance(
                assembly, bracket, wb::InstanceTransform::translated(wb::Vec3(0.0, 3.0, 0.0)));
            check(assembly > 0 && nestedChild > 0,
                  "the empty assembly and its nested placement are built");
            nestedPanel.refresh();
            const int frameRow = rowContaining(QStringLiteral("Component · Empty Frame"));
            check(frameRow >= 0, "the face-less assembly appears as a definition row");
            if (frameRow >= 0) {
                QWidget* frameWidget = list->itemWidget(list->item(frameRow));
                QToolButton* copy = nullptr;
                if (frameWidget) {
                    for (QToolButton* button : frameWidget->findChildren<QToolButton*>())
                        if (button->text() == QStringLiteral("\u29c9")) copy = button;
                }
                check(copy != nullptr, "the face-less assembly row has a copy control");
                if (copy) {
                    const int before = static_cast<int>(nestedModel.componentInstances().size());
                    copy->click();
                    check(static_cast<int>(nestedModel.componentInstances().size()) == before + 1,
                          "copying a face-less assembly adds a top-level placement");
                    const wb::ComponentInstance* copiedAssembly = nullptr;
                    for (const wb::ComponentInstance& instance : nestedModel.componentInstances())
                        if (instance.componentId == assembly && instance.parentId == -1)
                            copiedAssembly = &instance;
                    check(copiedAssembly != nullptr &&
                              copiedAssembly->transform.matrix[3] > 1.0,
                          "the assembly copy is offset from its nested child bounds");
                }
            }
        }

        Viewport* canvas = window.viewport();
        wb::Document& viewportModel = window.document();
        check(viewportModel.addFace({wb::Vec3(0.0, 300.0, 0.0), wb::Vec3(1.0, 300.0, 0.0),
                                     wb::Vec3(1.0, 301.0, 0.0), wb::Vec3(0.0, 301.0, 0.0)}),
              "a viewport face is drawn for the nested selection check");
        const int firstFace = viewportModel.mesh().faceCount() - 1;
        check(viewportModel.addFace({wb::Vec3(4.0, 300.0, 0.0), wb::Vec3(5.0, 300.0, 0.0),
                                     wb::Vec3(5.0, 301.0, 0.0), wb::Vec3(4.0, 301.0, 0.0)}),
              "a second viewport face is drawn for the nested selection check");
        const int secondFace = viewportModel.mesh().faceCount() - 1;
        const int viewportChild = viewportModel.createComponent({firstFace}, "View Child");
        const int viewportParent = viewportModel.createComponent({secondFace}, "View Parent");
        const int viewportBase = viewportModel.addNestedComponentInstance(
            viewportParent, viewportChild, wb::InstanceTransform::identity(), true);
        const int viewportExtra = viewportModel.addNestedComponentInstance(
            viewportParent, viewportChild,
            wb::InstanceTransform::translated(wb::Vec3(2.0, 0.0, 0.0)));
        check(viewportBase > 0 && viewportExtra > 0,
              "the viewport model has a nested base and extra placement");
        canvas->selectInstances({viewportBase, viewportExtra});
        check(viewportModel.selection().instances.size() == 1 &&
                  viewportModel.selection().instances.front() == viewportExtra,
              "the viewport refuses a base occurrence and keeps the explicit placement");
        canvas->selectInstances({viewportBase});
        check(viewportModel.selection().instances.empty(),
              "selecting only a base occurrence leaves the instance selection empty");
    }

    // --- Help -> Tool Guide cards -----------------------------------------
    // The guide is reached from the Help menu, carries a card for every tool
    // and camera mode, and each card pairs a playable animated demo with a
    // description and the tool's current shortcut.
    {
        QAction* guideAction = nullptr;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("Tool &Guide…")) guideAction = action;
        }
        check(guideAction != nullptr &&
                  guideAction->shortcut() == QKeySequence(QKeySequence::HelpContents),
              "the Help menu offers the Tool Guide with F1");
        QMenu* helpMenu = nullptr;
        for (QMenu* menu : window.findChildren<QMenu*>()) {
            if (menu->title() == QStringLiteral("&Help")) helpMenu = menu;
        }
        check(helpMenu != nullptr && guideAction != nullptr &&
                  helpMenu->actions().contains(guideAction),
              "the Tool Guide entry sits in the Help menu");

        QDialog* guide = window.createToolGuideDialog();
        check(guide != nullptr && guide->objectName() == QStringLiteral("toolGuideDialog"),
              "the Tool Guide window is built");
        if (guide) {
            const QList<QFrame*> cards =
                guide->findChildren<QFrame*>(QStringLiteral("guideCard"));
            check(cards.size() == 36,
                  "the guide has a card for every tool, camera mode and window");
            bool everyCardComplete = true;
            bool everyDemoPlayable = true;
            bool compactCards = true;
            bool lineShortcutShown = false;
            bool sawSelect = false;
            bool sawTape = false;
            bool sawPaint = false;
            bool sawWalk = false;
            for (QFrame* card : cards) {
                const QString name = card->property("toolName").toString();
                if (name == QStringLiteral("Select")) sawSelect = true;
                if (name == QStringLiteral("Tape Measure")) sawTape = true;
                if (name == QStringLiteral("Paint")) sawPaint = true;
                if (name == QStringLiteral("Walk")) sawWalk = true;
                QLabel* media = card->findChild<QLabel*>(QStringLiteral("guideMedia"));
                QLabel* title = card->findChild<QLabel*>(QStringLiteral("guideCardTitle"));
                QLabel* description =
                    card->findChild<QLabel*>(QStringLiteral("guideDescription"));
                if (!media || !title || title->text().isEmpty() || !description ||
                    description->text().isEmpty())
                    everyCardComplete = false;
                if (!media || !media->movie() || !media->movie()->isValid() ||
                    media->movie()->currentFrameNumber() < 0)
                    everyDemoPlayable = false;
                if (!media || media->width() > 260 || media->height() > 164)
                    compactCards = false;
                QLabel* shortcut = card->findChild<QLabel*>(QStringLiteral("guideShortcut"));
                if (name == QStringLiteral("Line") && shortcut &&
                    shortcut->property("toolShortcut").toString() == QStringLiteral("L"))
                    lineShortcutShown = true;
            }
            check(everyCardComplete, "every guide card has a title, a description and a demo");
            check(everyDemoPlayable,
                  "every tool and window card carries a playable animated demo");
            check(compactCards && guide->minimumWidth() <= 640,
                  "the guide keeps its cards and window compact");
            check(sawSelect && sawTape && sawPaint && sawWalk,
                  "the guide covers the core tools and camera modes");
            check(lineShortcutShown, "a guide card shows the tool's current shortcut");

            // The icon grid and the search field: one button per tool, the
            // search narrows the icons, and clicking an icon shows its card.
            const QList<QToolButton*> iconButtons =
                guide->findChildren<QToolButton*>(QStringLiteral("guideToolButton"));
            check(iconButtons.size() == 36,
                  "the guide shows an icon button for every tool, camera mode and window");
            auto* guideSearch = guide->findChild<QLineEdit*>(QStringLiteral("guideSearch"));
            auto* guideStack = guide->findChild<QStackedWidget*>(QStringLiteral("guideStack"));
            check(guideSearch != nullptr && guideStack != nullptr,
                  "the guide has a search field and a card stack");

            // Shown at the smallest size the guide allows, the chosen card stays
            // whole and the search field stays clear of the title; the section
            // list is what gives, by scrolling.
            if (guideSearch && guideStack && guideStack->currentWidget()) {
                auto* title = guide->findChild<QLabel*>(QStringLiteral("guideTitle"));
                const int cardHeight = guideStack->currentWidget()->sizeHint().height();
                guide->resize(guide->minimumSize());
                guide->show();
                QCoreApplication::processEvents();
                QCoreApplication::processEvents();
                const bool cardWhole = guideStack->height() >= cardHeight;
                const bool headerClear = title && title->geometry().right() < guideSearch->x();
                check(cardWhole, "at the smallest size, the chosen card keeps its whole height");
                check(headerClear,
                      "at the smallest size, the search field stays clear of the title");
                guide->hide();
                guide->resize(760, 520);
            }

            // The cards are grouped into sections: Tools opens by default and
            // each window section opens when its header is clicked.
            const QList<QToolButton*> sectionButtons =
                guide->findChildren<QToolButton*>(QStringLiteral("guideSectionButton"));
            check(sectionButtons.size() >= 6, "the guide groups its cards into sections");
            QToolButton* jointsHeader = nullptr;
            for (QToolButton* header : sectionButtons) {
                if (header->text() == QStringLiteral("Joints")) jointsHeader = header;
            }
            QWidget* jointsBody = nullptr;
            for (QWidget* body : guide->findChildren<QWidget*>(QStringLiteral("guideSectionBody"))) {
                if (body->property("sectionIndex").toInt() == 1) jointsBody = body;
            }
            check(jointsHeader != nullptr && jointsBody != nullptr,
                  "the Joints window has its own section");
            check(jointsHeader && !jointsHeader->isChecked() && jointsBody &&
                      jointsBody->isHidden(),
                  "the window sections start collapsed");
            if (jointsHeader && jointsBody) {
                jointsHeader->click();
                check(jointsHeader->isChecked() && !jointsBody->isHidden(),
                      "clicking a section header opens it");
                QToolButton* jointsButton = nullptr;
                for (QToolButton* button : iconButtons) {
                    if (button->property("toolName").toString() ==
                        QStringLiteral("Rabbet joint"))
                        jointsButton = button;
                }
                check(jointsButton != nullptr && !jointsButton->isHidden(),
                      "an open section shows its entries");
                if (jointsButton) {
                    jointsButton->click();
                    QFrame* jointsCard = qobject_cast<QFrame*>(guideStack->currentWidget());
                    check(jointsCard && jointsCard->property("toolName").toString() ==
                                           QStringLiteral("Rabbet joint"),
                          "a window entry shows its card");
                }
                // Leave the guide as it opens, on the first tool.
                for (QToolButton* button : iconButtons) {
                    if (button->property("toolName").toString() == QStringLiteral("View")) {
                        button->click();
                        break;
                    }
                }
            }
            if (guideSearch && guideStack) {
                auto visibleIcons = [&iconButtons]() {
                    int count = 0;
                    for (QToolButton* button : iconButtons) {
                        if (!button->isHidden()) ++count;
                    }
                    return count;
                };
                check(visibleIcons() == 36, "the guide starts with every icon shown");
                QFrame* firstCard = qobject_cast<QFrame*>(guideStack->currentWidget());
                check(guideStack->isHidden() == false && firstCard &&
                          firstCard->property("toolName").toString() == QStringLiteral("View"),
                      "the guide opens on the first tool's card");
                guideSearch->setText(QStringLiteral("line"));
                check(visibleIcons() == 1, "searching narrows the icon grid to matching tools");
                QFrame* matchCard = qobject_cast<QFrame*>(guideStack->currentWidget());
                check(matchCard &&
                          matchCard->property("toolName").toString() == QStringLiteral("Line"),
                      "a search shows the matching tool's card");
                guideSearch->setText(QStringLiteral("tape"));
                QFrame* tapeCard = qobject_cast<QFrame*>(guideStack->currentWidget());
                check(visibleIcons() == 1 && tapeCard &&
                          tapeCard->property("toolName").toString() ==
                              QStringLiteral("Tape Measure"),
                      "searching by name selects the tool card");
                guideSearch->clear();
                check(visibleIcons() == 36, "clearing the search shows every icon again");
                QToolButton* selectButton = nullptr;
                for (QToolButton* button : iconButtons) {
                    if (button->property("toolName").toString() == QStringLiteral("Select"))
                        selectButton = button;
                }
                check(selectButton != nullptr && !selectButton->icon().isNull(),
                      "a tool icon is drawn on its button");
                if (selectButton) {
                    selectButton->click();
                    QFrame* selectCard = qobject_cast<QFrame*>(guideStack->currentWidget());
                    check(selectButton->isChecked() && selectCard &&
                              selectCard->property("toolName").toString() ==
                                  QStringLiteral("Select"),
                          "clicking a tool icon displays its card");
                }
                guideSearch->setText(QStringLiteral("no such tool"));
                check(visibleIcons() == 0 && guideStack->isHidden(),
                      "a search with no matches hides the card stack");
                guideSearch->clear();
            }
            delete guide;
        }
    }

    // --- Sheet layout window: typed and project pieces drawn on a sheet ------
    {
        wb::Document sheetModel;
        sheetModel.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.3, 0.018, 0.2, "Side 1");
        sheetModel.addBoard(wb::Vec3(1.0, 0.0, 0.0), 0.3, 0.018, 0.2, "Side 2");

        bool haveLayoutAction = false;
        bool separateLayoutActions = false;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("Layouts…")) haveLayoutAction = true;
            if (action->text() == QStringLiteral("Sheet &Layout…") ||
                action->text() == QStringLiteral("Linear &Stock…"))
                separateLayoutActions = true;
        }
        check(haveLayoutAction, "the File menu offers the combined Layouts window");
        check(!separateLayoutActions,
              "sheet and linear stock no longer have separate File menu actions");

        SheetLayoutWindow sheetWindow(&sheetModel);
        sheetWindow.resize(1000, 660);
        sheetWindow.setUnit(wb::Unit::Millimeter);
        sheetWindow.setSheet(1.22, 2.44, 0.018, 0.0032);
        sheetWindow.useProjectParts();
        check(sheetWindow.pieceCount() == 1,
              "the window reads the project's board parts as one part line");
        const wb::SheetLayout projectLayout = sheetWindow.packedLayout();
        check(projectLayout.sheetCount == 1 && projectLayout.placements.size() == 2,
              "two project parts fit on one sheet");

        sheetWindow.addPiece(QStringLiteral("Door"), 3.0, 1.5, 1);
        check(sheetWindow.pieceCount() == 2, "a typed piece joins the list");
        sheetWindow.useProjectParts();
        QTableWidget* rowsAfterProject =
            sheetWindow.findChild<QTableWidget*>(QStringLiteral("pieceTable"));
        check(sheetWindow.pieceCount() == 2 && rowsAfterProject &&
                  rowsAfterProject->item(0, 0) &&
                  rowsAfterProject->item(0, 0)->text() == QStringLiteral("Side") &&
                  rowsAfterProject->item(1, 0) &&
                  rowsAfterProject->item(1, 0)->text() == QStringLiteral("Door"),
              "From project keeps typed pieces and adds no duplicate project part");
        const wb::SheetLayout typed = sheetWindow.packedLayout();
        check(typed.unplaced.size() == 1 && typed.unplaced.front().name == "Door",
              "a typed piece larger than the sheet is listed as not fitting");
        QLabel* summary = sheetWindow.findChild<QLabel*>(QStringLiteral("sheetSummary"));
        QLabel* notFitting = sheetWindow.findChild<QLabel*>(QStringLiteral("sheetNotFitting"));
        check(summary && summary->text().contains(QStringLiteral("1 sheet(s) needed")),
              "the summary counts the sheets needed");
        check(summary && summary->text().contains(QStringLiteral("Waste")),
              "the summary shows the waste");
        check(notFitting && notFitting->text().contains(QStringLiteral("Door")),
              "the window lists the piece that does not fit");

        // A part thicker than the sheet is not added to the sheet list, but it
        // still fits the linear stock tab.
        wb::Document thickSheetModel;
        thickSheetModel.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.4, 0.04, 0.04, "Post 1");
        SheetLayoutWindow thickSheetWindow(&thickSheetModel);
        thickSheetWindow.setUnit(wb::Unit::Millimeter);
        thickSheetWindow.setSheet(1.22, 2.44, 0.018, 0.0032);
        thickSheetWindow.useProjectParts();
        check(thickSheetWindow.pieceCount() == 0,
              "a part thicker than the sheet is not added to the sheet list");

        sheetWindow.setSheet(0.4, 2.44, 0.018, 0.0032);
        const wb::SheetLayout narrow = sheetWindow.packedLayout();
        check(narrow.sheetCount == 1 && narrow.placements.size() == 2,
              "a narrow sheet stacks the two parts in rows");
        sheetWindow.setSheet(1.22, 2.44, 0.018, 0.0032);

        QComboBox* thicknessCombo =
            sheetWindow.findChild<QComboBox*>(QStringLiteral("sheetThickness"));
        QComboBox* kerfCombo = sheetWindow.findChild<QComboBox*>(QStringLiteral("sheetKerf"));
        check(thicknessCombo && kerfCombo,
              "thickness and kerf are lists of the common sizes");
        check(thicknessCombo && thicknessCombo->isEditable() &&
                  thicknessCombo->currentText() == QStringLiteral("18"),
              "the thickness list shows the sheet's 18 without the unit inside the field");
        check(kerfCombo && kerfCombo->isEditable() &&
                  kerfCombo->currentText() == QStringLiteral("3.2"),
              "the kerf list shows the sheet's 3.2 with its decimal and no unit inside");
        if (kerfCombo) {
            int widest = -1;
            for (int i = 0; i < kerfCombo->count(); ++i) {
                if (std::abs(kerfCombo->itemData(i).toDouble() - 0.0044) < 1e-9) widest = i;
            }
            check(widest >= 0 && kerfCombo->itemText(widest) == QStringLiteral("4.4"),
                  "the kerf list offers realistic values such as 4.4");
            if (widest >= 0) kerfCombo->setCurrentIndex(widest);
            const wb::SheetLayout wideKerf = sheetWindow.packedLayout();
            const double gap = wideKerf.placements.size() >= 2
                                   ? wideKerf.placements[1].x -
                                         (wideKerf.placements[0].x + wideKerf.placements[0].width)
                                   : 0.0;
            check(std::abs(gap - 0.0044) < 1e-6,
                  "picking a kerf from the list changes the layout gap");
            if (kerfCombo->lineEdit()) {
                kerfCombo->setEditText(QStringLiteral("2.3 mm"));
                if (QObject* edit = kerfCombo->lineEdit()) QMetaObject::invokeMethod(edit, "editingFinished");
                const wb::SheetLayout typedKerf = sheetWindow.packedLayout();
                const double typedGap = typedKerf.placements.size() >= 2
                                            ? typedKerf.placements[1].x -
                                                  (typedKerf.placements[0].x +
                                                   typedKerf.placements[0].width)
                                            : 0.0;
                check(std::abs(typedGap - 0.0023) < 1e-6,
                      "a typed fractional millimetre kerf is accepted");
            }
        }
        sheetWindow.setSheet(1.22, 2.44, 0.018, 0.0032);

        // Export report writes the window's current pieces and settings.
        {
            QPushButton* exportButton =
                sheetWindow.findChild<QPushButton*>(QStringLiteral("exportSheetReportButton"));
            check(exportButton && exportButton->text() == QStringLiteral("Export report…"),
                  "the sheet layout window offers Export report…");
            check(sheetWindow.defaultReportFileName() == QStringLiteral("sheet_layout_sheets.csv"),
                  "the default report name falls back to sheet_layout");
            sheetWindow.setProjectName(QStringLiteral("Cabinet"));
            check(sheetWindow.defaultReportFileName() == QStringLiteral("Cabinet_sheets.csv"),
                  "the default report name uses the project base name");

            QTemporaryDir layoutDir;
            const QString layoutPath = layoutDir.filePath(QStringLiteral("layout.csv"));
            std::string layoutError;
            const bool layoutWritten = sheetWindow.exportReportCsv(layoutPath, &layoutError);
            check(layoutWritten, ("Sheet Layout exports its own report: " + layoutError).c_str());
            if (layoutWritten) {
                QFile file(layoutPath);
                const bool opened = file.open(QIODevice::ReadOnly);
                const QString report = opened ? QString::fromUtf8(file.readAll()) : QString();
                check(report.contains(QStringLiteral("Kerf,3.2 mm")),
                      "the window report uses the window's kerf");
                check(report.contains(QStringLiteral("Sheet,1220 mm")),
                      "the window report uses the window's sheet size");
                check(report.contains(QStringLiteral("Reusable offcut area,")),
                      "the sheet report includes reusable offcut area");
                check(report.contains(QStringLiteral("Side")) &&
                          report.contains(QStringLiteral("Parts not fitting,1")) &&
                          report.contains(QStringLiteral("Door,3000 mm,1500 mm,1")),
                      "the window report includes typed pieces and not fitting pieces");
            }
            sheetWindow.setSheet(1.0, 2.0, 0.018, 0.0023);
            const QString changedPath = layoutDir.filePath(QStringLiteral("changed.csv"));
            const bool changedWritten = sheetWindow.exportReportCsv(changedPath, &layoutError);
            check(changedWritten, "a changed window setting still exports a report");
            if (changedWritten) {
                QFile file(changedPath);
                const bool opened = file.open(QIODevice::ReadOnly);
                const QString report = opened ? QString::fromUtf8(file.readAll()) : QString();
                check(report.contains(QStringLiteral("Sheet,1000 mm")) &&
                          report.contains(QStringLiteral("Kerf,2.3 mm")),
                      "the window report follows sheet size and kerf changes");
            }
            sheetWindow.setSheet(1.22, 2.44, 0.018, 0.0032);

            const QString windowPath = layoutDir.filePath(QStringLiteral("from_window"));
            const bool windowWritten = sheetWindow.exportReportTo(windowPath, &layoutError);
            check(windowWritten && QFile::exists(windowPath + QStringLiteral(".csv")),
                  "exportReportTo adds the CSV extension and writes the file");
            QLabel* sheetStatus = sheetWindow.findChild<QLabel*>(QStringLiteral("sheetStatus"));
            check(sheetStatus && sheetStatus->text() == QStringLiteral("Exported from_window.csv"),
                  "the window status names the exported report");
            QSettings savedFolder;
            check(savedFolder.value(QStringLiteral("export/sheetFolder")).toString() ==
                      QFileInfo(windowPath).absolutePath(),
                  "exporting remembers the report folder");

            // Export PDF draws the current layout: one page per used sheet.
            QPushButton* layoutPdfButton =
                sheetWindow.findChild<QPushButton*>(QStringLiteral("exportLayoutPdfButton"));
            check(layoutPdfButton && layoutPdfButton->text() == QStringLiteral("Export PDF…"),
                  "the sheet layout window offers Export PDF…");
            check(sheetWindow.defaultLayoutFileName() == QStringLiteral("Cabinet_layout.pdf"),
                  "the default layout PDF name uses the project base name");
            const QString layoutPdfPath = layoutDir.filePath(QStringLiteral("layout.pdf"));
            std::string pdfError;
            const bool pdfWritten = sheetWindow.exportLayoutPdf(layoutPdfPath, &pdfError);
            check(pdfWritten, ("Sheet Layout exports a PDF layout: " + pdfError).c_str());
            if (pdfWritten) {
                QFile pdf(layoutPdfPath);
                const bool opened = pdf.open(QIODevice::ReadOnly);
                const QByteArray bytes = opened ? pdf.readAll() : QByteArray();
                check(bytes.startsWith("%PDF-") && bytes.size() > 4000,
                      "the layout PDF has a PDF header and real content");
                check(bytes.count("/Type /Page") >= 1,
                      "the layout PDF contains at least one page");
            }
            SheetLayoutWindow multiSheetWindow(nullptr);
            multiSheetWindow.setUnit(wb::Unit::Millimeter);
            multiSheetWindow.setSheet(0.9, 0.9, 0.018, 0.0);
            multiSheetWindow.addPiece(QStringLiteral("Panel"), 0.7, 0.7, 3);
            const QString multiPdfPath = layoutDir.filePath(QStringLiteral("multi.pdf"));
            const bool multiPdfWritten = multiSheetWindow.exportLayoutPdf(multiPdfPath, &pdfError);
            check(multiPdfWritten, ("the multi-sheet PDF exports: " + pdfError).c_str());
            if (multiPdfWritten) {
                QFile pdf(multiPdfPath);
                const bool opened = pdf.open(QIODevice::ReadOnly);
                const QByteArray bytes = opened ? pdf.readAll() : QByteArray();
                check(bytes.startsWith("%PDF-") && bytes.count("/Type /Page") >= 3,
                      "the layout PDF has one page for each of the three sheets");
            }

            const QString drawnPdfBase = layoutDir.filePath(QStringLiteral("drawn_layout"));
            const bool pdfToWritten = sheetWindow.exportLayoutPdfTo(drawnPdfBase, &pdfError);
            check(pdfToWritten && QFile::exists(drawnPdfBase + QStringLiteral(".pdf")),
                  "exportLayoutPdfTo adds the PDF extension and writes the file");
            check(sheetStatus && sheetStatus->text() == QStringLiteral("Exported drawn_layout.pdf"),
                  "the window status names the exported layout PDF");

            SheetLayoutWindow emptyReportWindow(nullptr);
            check(emptyReportWindow.defaultLayoutFileName() == QStringLiteral("sheet_layout.pdf"),
                  "the default layout PDF name falls back to sheet_layout");
            std::string emptyError;
            check(!emptyReportWindow.exportReportCsv(layoutDir.filePath(QStringLiteral("empty.csv")),
                                                    &emptyError) &&
                      !emptyError.empty(),
                  "exporting a report with no pieces is refused");
            QPushButton* emptyExportButton = emptyReportWindow.findChild<QPushButton*>(
                QStringLiteral("exportSheetReportButton"));
            QLabel* emptyStatus = emptyReportWindow.findChild<QLabel*>(QStringLiteral("sheetStatus"));
            check(emptyExportButton && emptyStatus, "the empty report window has its button and status");
            if (emptyExportButton && emptyStatus) {
                emptyExportButton->click();
                check(emptyStatus->text() == QStringLiteral("Add a piece before exporting a report."),
                      "the Export report button explains an empty list");
            }
            check(!emptyReportWindow.exportLayoutPdf(layoutDir.filePath(QStringLiteral("empty.pdf")),
                                                    &emptyError) &&
                      !emptyError.empty(),
                  "exporting a layout PDF with no pieces is refused");
            QPushButton* emptyLayoutPdfButton = emptyReportWindow.findChild<QPushButton*>(
                QStringLiteral("exportLayoutPdfButton"));
            if (emptyLayoutPdfButton && emptyStatus) {
                emptyLayoutPdfButton->click();
                check(emptyStatus->text() == QStringLiteral("Add a piece before exporting a layout."),
                      "the Export PDF button explains an empty list");
            }
        }

        QTableWidget* pieceTable =
            sheetWindow.findChild<QTableWidget*>(QStringLiteral("pieceTable"));
        check(pieceTable && pieceTable->rowCount() == 2, "the piece table has two rows");
        check(pieceTable && pieceTable->item(0, 0) &&
                  pieceTable->item(0, 0)->data(Qt::BackgroundRole).isValid(),
              "each piece row is tinted with its colour");
        check(pieceTable && pieceTable->item(1, 0) &&
                  pieceTable->item(0, 0)->background().color() !=
                      pieceTable->item(1, 0)->background().color(),
              "two piece rows have different colours");
        check(sheetWindow.addPiecesToEditor() == 0,
              "with nothing selected, Add to editor adds nothing");

        wb::Vec3 beforeLow(0.0), beforeHigh(0.0);
        sheetModel.bounds(beforeLow, beforeHigh);
        const std::size_t groupsBefore = sheetModel.groups().size();
        int editSignals = 0;
        const QMetaObject::Connection editConn = QObject::connect(
            &sheetWindow, &SheetLayoutWindow::documentEdited,
            [&editSignals] { ++editSignals; });
        if (pieceTable) pieceTable->selectRow(0);
        const int added = sheetWindow.addPiecesToEditor();
        check(added == 2, "Add to editor adds the selected row's copies only");
        check(sheetModel.groups().size() == groupsBefore + 2,
              "each added piece is a board group");
        check(editSignals == 1, "the window tells the editor at once");
        QObject::disconnect(editConn);
        wb::Vec3 afterLow(0.0), afterHigh(0.0);
        sheetModel.bounds(afterLow, afterHigh);
        check(afterHigh.x > beforeHigh.x + 0.1,
              "the added boards sit clear of the existing model");
        check(sheetModel.undo(), "adding the pieces is one undo step");
        check(sheetModel.groups().size() == groupsBefore,
              "undo removes every board the window added");
        check(sheetModel.redo(), "redo brings the added boards back");

        check(!sheetWindow.grab().isNull(), "the sheet layout window renders");

        // The 2D/3D switch shows the chosen sheet through the mesh renderer.
        sheetWindow.setViewMode(SheetLayoutWindow::ViewMode::ThreeD);
        check(sheetWindow.viewMode() == SheetLayoutWindow::ViewMode::ThreeD,
              "the window switches to the 3D view");
        QStackedWidget* viewStack =
            sheetWindow.findChild<QStackedWidget*>(QStringLiteral("sheetViewStack"));
        QWidget* view3D = sheetWindow.findChild<QWidget*>(QStringLiteral("sheetView3D"));
        check(viewStack && view3D && viewStack->currentWidget() == view3D,
              "the 3D view is shown in place of the flat one");
        check(!sheetWindow.grab().isNull(), "the 3D sheet view renders");
        if (glAvailable)
            check(view3D && view3D->property("rendered").toBool(),
                  "the 3D view draws the sheet with the mesh renderer");
        sheetWindow.setViewMode(SheetLayoutWindow::ViewMode::TwoD);
        check(viewStack && viewStack->currentWidget() != view3D,
              "the flat view comes back");

        // From project refreshes the quantity of a matching row instead of
        // keeping the old count, and still adds no duplicate line.
        wb::Document refreshModel;
        refreshModel.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.3, 0.018, 0.2, "Side 1");
        refreshModel.addBoard(wb::Vec3(1.0, 0.0, 0.0), 0.3, 0.018, 0.2, "Side 2");
        SheetLayoutWindow refreshWindow(&refreshModel);
        refreshWindow.setUnit(wb::Unit::Millimeter);
        refreshWindow.useProjectParts();
        QTableWidget* refreshTable =
            refreshWindow.findChild<QTableWidget*>(QStringLiteral("pieceTable"));
        check(refreshTable && refreshTable->rowCount() == 1 &&
                  refreshTable->item(0, 3) &&
                  refreshTable->item(0, 3)->text() == QStringLiteral("2"),
              "From project starts with the project quantity");
        refreshModel.addBoard(wb::Vec3(2.0, 0.0, 0.0), 0.3, 0.018, 0.2, "Side 3");
        refreshWindow.useProjectParts();
        check(refreshTable && refreshTable->rowCount() == 1 &&
                  refreshTable->item(0, 3) &&
                  refreshTable->item(0, 3)->text() == QStringLiteral("3"),
              "From project refreshes a matching row to the new project quantity");

        // Add to editor tells a selected invalid row apart from no selection.
        SheetLayoutWindow invalidWindow(nullptr);
        invalidWindow.addPiece(QStringLiteral("Bad"), 0.3, 0.2, 1);
        QTableWidget* invalidTable =
            invalidWindow.findChild<QTableWidget*>(QStringLiteral("pieceTable"));
        QPushButton* invalidEditorButton =
            invalidWindow.findChild<QPushButton*>(QStringLiteral("addToEditorButton"));
        QLabel* invalidStatus =
            invalidWindow.findChild<QLabel*>(QStringLiteral("sheetStatus"));
        if (invalidTable && invalidEditorButton && invalidStatus) {
            invalidTable->item(0, 1)->setText(QStringLiteral("abc"));
            invalidTable->selectRow(0);
            invalidEditorButton->click();
            check(invalidStatus->text().contains(QStringLiteral("positive length")),
                  "Add to editor reports an invalid selected piece");
        }
    }

    // --- Linear stock cutting planner: stock, pieces, extra boards, export ---
    {
        wb::Document cutModel;
        for (int i = 1; i <= 4; ++i) {
            const std::string name = "Rail " + std::to_string(i);
            cutModel.addBoard(wb::Vec3(1.0 * i, 0.0, 0.0), 0.4, 0.038, 0.038, name);
        }

        StockLayoutWindow stockWindow(&cutModel);
        stockWindow.resize(1000, 660);
        stockWindow.setUnit(wb::Unit::Millimeter);
        stockWindow.setProjectPath(QStringLiteral("/tmp/ui-test-cabinet.wb"));
        QTableWidget* stockOptions =
            stockWindow.findChild<QTableWidget*>(QStringLiteral("stockOptionTable"));
        check(stockOptions && stockOptions->rowCount() == 1 &&
                  stockOptions->columnCount() == 7,
              "the linear stock window starts with one default stock option and computed columns");
        check(stockOptions && stockOptions->horizontalHeaderItem(5) &&
                  stockOptions->horizontalHeaderItem(5)->text() == QStringLiteral("Used") &&
                  stockOptions->horizontalHeaderItem(6) &&
                  stockOptions->horizontalHeaderItem(6)->text() == QStringLiteral("To buy"),
              "the stock option table has Used and To buy columns");
        check(stockOptions && stockOptions->item(0, 0) &&
                  stockOptions->item(0, 0)->text() == QStringLiteral("2×2") &&
                  stockOptions->item(0, 1) &&
                  stockOptions->item(0, 1)->text() == QStringLiteral("3200") &&
                  stockOptions->item(0, 2) &&
                  stockOptions->item(0, 2)->text() == QStringLiteral("38") &&
                  stockOptions->item(0, 3) &&
                  stockOptions->item(0, 3)->text() == QStringLiteral("38") &&
                  stockOptions->item(0, 4) &&
                  stockOptions->item(0, 4)->text() == QStringLiteral("1"),
              "the default stock option is 2×2, 3200 mm, 38 x 38 mm, one on hand");
        check(stockOptions &&
                  !stockOptions->item(0, 0)->flags().testFlag(Qt::ItemIsEditable) &&
                  !stockOptions->item(0, 1)->flags().testFlag(Qt::ItemIsEditable) &&
                  !stockOptions->item(0, 2)->flags().testFlag(Qt::ItemIsEditable) &&
                  !stockOptions->item(0, 3)->flags().testFlag(Qt::ItemIsEditable) &&
                  !stockOptions->item(0, 4)->flags().testFlag(Qt::ItemIsEditable) &&
                  !stockOptions->item(0, 5)->flags().testFlag(Qt::ItemIsEditable) &&
                  !stockOptions->item(0, 6)->flags().testFlag(Qt::ItemIsEditable),
              "a preset stock row is read-only, including the computed columns");
        check(!stockWindow.findChild<QComboBox*>(QStringLiteral("stockName")) &&
                  !stockWindow.findChild<QDoubleSpinBox*>(QStringLiteral("stockWidth")) &&
                  !stockWindow.findChild<QComboBox*>(QStringLiteral("stockBoardPicker")),
              "the separate stock form and the board picker are gone");
        stockWindow.setStockName(QStringLiteral("2×2"));
        stockWindow.setStock(3.2, 1, 0.0032);
        check(stockWindow.defaultReportFileName() == QStringLiteral("stock_layout_cuts.csv"),
              "the default cutting report name falls back to stock_layout");
        check(stockWindow.defaultLayoutFileName() == QStringLiteral("stock_layout.pdf"),
              "the default stock layout PDF name falls back to stock_layout");
        stockWindow.setProjectName(QStringLiteral("Cabinet"));
        check(stockWindow.defaultReportFileName() == QStringLiteral("Cabinet_cuts.csv"),
              "the default cutting report name uses the project base name");
        check(stockWindow.defaultLayoutFileName() == QStringLiteral("Cabinet_stock.pdf"),
              "the default stock layout PDF name uses the project base name");

        stockWindow.useProjectParts();
        check(stockWindow.pieceCount() == 1,
              "the window reads the project's board parts as one part line");
        const wb::CutPlan railsOnly = stockWindow.packedPlan();
        check(railsOnly.boardCount == 1 && railsOnly.placements.size() == 4,
              "the four project rails fit on one board");
        stockWindow.addPiece(QStringLiteral("Stretcher"), 0.28, 6);
        check(stockWindow.pieceCount() == 2, "a typed piece joins the cutting list");
        stockWindow.useProjectParts();
        QTableWidget* cutRows =
            stockWindow.findChild<QTableWidget*>(QStringLiteral("cutPieceTable"));
        check(stockWindow.pieceCount() == 2 && cutRows && cutRows->columnCount() == 5 &&
                  cutRows->item(0, 0) &&
                  cutRows->item(0, 0)->text() == QStringLiteral("Rail") &&
                  cutRows->item(1, 0) &&
                  cutRows->item(1, 0)->text() == QStringLiteral("Stretcher"),
              "From project keeps typed pieces and adds no duplicate project part");
        check(cutRows && cutRows->item(0, 2) && cutRows->item(0, 2)->text() ==
                              QStringLiteral("38") &&
                  cutRows->item(0, 3) &&
                  cutRows->item(0, 3)->text() == QStringLiteral("38"),
              "project parts carry their cross-section into the cutting list");
        check(cutRows && cutRows->item(1, 2) &&
                  cutRows->item(1, 2)->text() == QStringLiteral("38") &&
                  cutRows->item(1, 3) &&
                  cutRows->item(1, 3)->text() == QStringLiteral("38"),
              "a typed piece takes the stock's nominal section");

        // Changing the stock section resizes the plan without rewriting piece
        // rows, and fits are checked against the new section.
        if (stockOptions) {
            stockWindow.setStockSection(0.089, 0.038);
            check(stockOptions->item(0, 0) &&
                      stockOptions->item(0, 0)->text() == QStringLiteral("2×4") &&
                      stockWindow.packedPlan().stockWidth == 0.089 &&
                      stockWindow.packedPlan().stockThickness == 0.038,
                  "setting a stock section updates its preset name and the plan's section");
            check(cutRows && cutRows->item(0, 2) &&
                      cutRows->item(0, 2)->text() == QStringLiteral("38") &&
                      cutRows->item(0, 3) &&
                      cutRows->item(0, 3)->text() == QStringLiteral("38"),
                  "changing the stock section preserves existing piece dimensions");
            QPushButton* addPieceButton = stockWindow.findChild<QPushButton*>(
                QStringLiteral("addCutPieceButton"));
            if (addPieceButton && cutRows) {
                const int before = cutRows->rowCount();
                addPieceButton->click();
                const int last = cutRows->rowCount() - 1;
                check(cutRows->rowCount() == before + 1 && cutRows->item(last, 2) &&
                          cutRows->item(last, 2)->text() == QStringLiteral("89") &&
                          cutRows->item(last, 3) &&
                          cutRows->item(last, 3)->text() == QStringLiteral("38"),
                      "Add piece fills the selected option's nominal section right away");
                cutRows->selectRow(last);
                QPushButton* removePiece = stockWindow.findChild<QPushButton*>(
                    QStringLiteral("removeCutPieceButton"));
                if (removePiece) removePiece->click();
            }
            stockWindow.setStockSection(0.038, 0.019);
            check(stockOptions->item(0, 0) &&
                      stockOptions->item(0, 0)->text() == QStringLiteral("1×2") &&
                      stockWindow.packedPlan().stockThickness == 0.019 &&
                      !stockWindow.packedPlan().unplaced.empty() &&
                      cutRows && cutRows->item(0, 3) &&
                      cutRows->item(0, 3)->text() == QStringLiteral("38"),
                  "a thinner stock updates fit and preserves piece dimensions");
            stockWindow.setStockSection(0.038, 0.038);
            check(stockOptions->item(0, 0) &&
                      stockOptions->item(0, 0)->text() == QStringLiteral("2×2") &&
                      stockWindow.packedPlan().stockWidth == 0.038,
                  "setting the stock back to 2×2 restores the 38 mm section");
        }

        // Custom stock rows stay editable and keep their custom kind and
        // values in the project settings; preset rows do not.
        {
            const QString customPath = QStringLiteral("/tmp/ui-test-custom-stock.wb");
            StockLayoutWindow customWindow(nullptr);
            customWindow.setUnit(wb::Unit::Millimeter);
            customWindow.setProjectPath(customPath);
            customWindow.clearStockOptions();
            customWindow.addStockOption(QString(), 3.2, 0.040, 0.040, 1);
            QTableWidget* customOptions =
                customWindow.findChild<QTableWidget*>(QStringLiteral("stockOptionTable"));
            check(customOptions && customOptions->rowCount() == 1 &&
                      customOptions->item(0, 0) &&
                      customOptions->item(0, 0)->text() ==
                          QStringLiteral("Custom 40 × 40"),
                  "a custom stock starts with its custom section name");
            check(customOptions &&
                      customOptions->item(0, 0)->flags().testFlag(Qt::ItemIsEditable) &&
                      customOptions->item(0, 1)->flags().testFlag(Qt::ItemIsEditable) &&
                      customOptions->item(0, 2)->flags().testFlag(Qt::ItemIsEditable) &&
                      customOptions->item(0, 3)->flags().testFlag(Qt::ItemIsEditable) &&
                      customOptions->item(0, 4)->flags().testFlag(Qt::ItemIsEditable) &&
                      !customOptions->item(0, 5)->flags().testFlag(Qt::ItemIsEditable) &&
                      !customOptions->item(0, 6)->flags().testFlag(Qt::ItemIsEditable),
                  "a custom stock row is editable except for the computed columns");
            if (customOptions) {
                customOptions->item(0, 2)->setText(QStringLiteral("45"));
                check(customOptions->item(0, 0) &&
                          customOptions->item(0, 0)->text() ==
                              QStringLiteral("Custom 45 × 40"),
                      "a custom stock's automatic name follows its width");
                customOptions->item(0, 0)->setText(QStringLiteral("Oak rail"));
                customOptions->item(0, 2)->setText(QStringLiteral("50"));
                check(customOptions->item(0, 0) &&
                          customOptions->item(0, 0)->text() == QStringLiteral("Oak rail"),
                      "a named custom stock keeps its name when its section changes");
            }
            StockLayoutWindow customRestored(nullptr);
            customRestored.setUnit(wb::Unit::Millimeter);
            customRestored.setProjectPath(customPath);
            QTableWidget* restoredOptions = customRestored.findChild<QTableWidget*>(
                QStringLiteral("stockOptionTable"));
            check(restoredOptions && restoredOptions->rowCount() == 1 &&
                      restoredOptions->item(0, 0) &&
                      restoredOptions->item(0, 0)->text() == QStringLiteral("Oak rail") &&
                      restoredOptions->item(0, 1) &&
                      restoredOptions->item(0, 1)->text() == QStringLiteral("3200") &&
                      restoredOptions->item(0, 2) &&
                      restoredOptions->item(0, 2)->text() == QStringLiteral("50") &&
                      restoredOptions->item(0, 3) &&
                      restoredOptions->item(0, 3)->text() == QStringLiteral("40") &&
                      restoredOptions->item(0, 0)->flags().testFlag(Qt::ItemIsEditable),
                  "a custom stock row and its editable kind restore with the project");
            StockLayoutWindow other(nullptr);
            other.setUnit(wb::Unit::Millimeter);
            other.setProjectPath(QStringLiteral("/tmp/ui-test-other.wb"));
            QTableWidget* otherOptions =
                other.findChild<QTableWidget*>(QStringLiteral("stockOptionTable"));
            check(otherOptions && otherOptions->rowCount() == 1 &&
                      otherOptions->item(0, 0) &&
                      otherOptions->item(0, 0)->text() == QStringLiteral("2×2") &&
                      !otherOptions->item(0, 0)->flags().testFlag(Qt::ItemIsEditable),
                  "another project starts with the read-only default preset");
            customRestored.setProjectPath(QStringLiteral("/tmp/ui-test-other.wb"));
            QTableWidget* switchedOptions = customRestored.findChild<QTableWidget*>(
                QStringLiteral("stockOptionTable"));
            check(switchedOptions && switchedOptions->rowCount() == 1 &&
                      switchedOptions->item(0, 2) &&
                      switchedOptions->item(0, 2)->text() == QStringLiteral("38"),
                  "switching projects replaces the previous project's stock options");
        }

        const wb::CutPlan twoBoards = stockWindow.packedPlan();
        check(twoBoards.boardCount == 2 && twoBoards.placements.size() == 10 &&
                  twoBoards.unplaced.empty(),
              "4 x 400 mm and 6 x 280 mm need two boards");
        check(twoBoards.inStockCount() == 1 && twoBoards.extraCount() == 1,
              "one board is in stock and one has to be bought");
        QLabel* cutSummary = stockWindow.findChild<QLabel*>(QStringLiteral("stockSummary"));
        QLabel* needBuy = stockWindow.findChild<QLabel*>(QStringLiteral("stockNeedBuy"));
        check(cutSummary && cutSummary->text().contains(QStringLiteral("2 board(s) needed")),
              "the summary counts the boards needed");
        check(cutSummary && cutSummary->text().contains(QStringLiteral("In stock: 1")) &&
                  cutSummary->text().contains(QStringLiteral("To buy: 1")),
              "the summary splits in-stock and to-buy boards");
        check(cutSummary && cutSummary->text().contains(QStringLiteral("Waste")),
              "the summary shows the waste");
        check(needBuy && needBuy->text().contains(QStringLiteral("Need another")) &&
                  needBuy->text().contains(QStringLiteral("board 2")) &&
                  needBuy->text().contains(QStringLiteral("Stretcher")) &&
                  needBuy->text().contains(QStringLiteral("2×2")),
              "the extra board is labelled with the piece that needs it");
        check(stockOptions && stockOptions->item(0, 5) &&
                  stockOptions->item(0, 5)->text() == QStringLiteral("2") &&
                  stockOptions->item(0, 6) &&
                  stockOptions->item(0, 6)->text() == QStringLiteral("1"),
              "the option table shows the boards used and to buy");

        // The kerf can push pieces onto another board, and the on-hand count
        // only changes which boards are extras.
        stockWindow.setStock(3.3, 1, 0.0);
        check(stockWindow.packedPlan().boardCount == 1,
              "the example fits on one 3.3 m board with no kerf");
        stockWindow.setStock(3.3, 1, 0.0032);
        check(stockWindow.packedPlan().boardCount == 2,
              "the kerf pushes the same pieces onto two 3.3 m boards");
        stockWindow.setStock(3.2, 2, 0.0032);
        check(stockWindow.packedPlan().extraCount() == 0 &&
                  needBuy && needBuy->isHidden() && needBuy->text().isEmpty(),
              "enough stock on hand hides the need-to-buy warning");
        stockWindow.setStock(3.2, 0, 0.0032);
        check(stockWindow.packedPlan().extraCount() == 2 &&
                  needBuy && needBuy->text().contains(QStringLiteral("board 1")) &&
                  needBuy->text().contains(QStringLiteral("board 2")),
              "no stock on hand lists both boards as extras");
        stockWindow.setStock(3.2, 1, 0.0032);

        QComboBox* stockKerf = stockWindow.findChild<QComboBox*>(QStringLiteral("stockKerf"));
        check(stockKerf && stockKerf->isEditable() &&
                  stockKerf->currentText() == QStringLiteral("3.2"),
              "the kerf list shows the stock's 3.2 with its decimal and no unit inside");
        check(stockOptions && stockOptions->item(0, 1) &&
                  stockOptions->item(0, 1)->text() == QStringLiteral("3200") &&
                  stockOptions->item(0, 4) &&
                  stockOptions->item(0, 4)->text() == QStringLiteral("1"),
              "the stock option row shows the stock length and on-hand count");

        stockWindow.addPiece(QStringLiteral("Beam"), 4.0, 1);
        const wb::CutPlan withBeam = stockWindow.packedPlan();
        check(withBeam.unplaced.size() == 1,
              "a piece longer than the stock is listed as unplaced");
        QLabel* cutNotFitting =
            stockWindow.findChild<QLabel*>(QStringLiteral("stockNotFitting"));
        check(cutNotFitting && cutNotFitting->text().contains(QStringLiteral("Beam")),
              "the window lists the piece that does not fit");
        if (cutRows) {
            check(cutRows->item(0, 0) &&
                      cutRows->item(0, 0)->data(Qt::BackgroundRole).isValid(),
                  "each piece row is tinted with its colour");
            check(cutRows->item(0, 0) && cutRows->item(1, 0) &&
                      cutRows->item(0, 0)->background().color() !=
                          cutRows->item(1, 0)->background().color(),
                  "two piece rows have different colours");
        }

        // Report and PDF exports write the current pieces and stock settings.
        QTemporaryDir stockDir;
        {
            QPushButton* reportButton = stockWindow.findChild<QPushButton*>(
                QStringLiteral("exportStockReportButton"));
            check(reportButton && reportButton->text() == QStringLiteral("Export report…"),
                  "the linear stock window offers Export report…");
            const QString stockReportPath = stockDir.filePath(QStringLiteral("cuts.csv"));
            std::string reportError;
            const bool reportWritten = stockWindow.exportReportCsv(stockReportPath, &reportError);
            check(reportWritten, ("Linear Stock exports its own report: " + reportError).c_str());
            if (reportWritten) {
                QFile file(stockReportPath);
                const bool opened = file.open(QIODevice::ReadOnly);
                const QString report = opened ? QString::fromUtf8(file.readAll()) : QString();
                check(report.contains(QStringLiteral("Stock,2×2 · 3200 mm")),
                      "the cutting report names the material and stock length");
                check(report.contains(QStringLiteral("Section,38 mm × 38 mm")),
                      "the cutting report records the stock cross-section");
                check(report.contains(QStringLiteral("Kerf,3.2 mm")),
                      "the cutting report uses the window's kerf");
                check(report.contains(QStringLiteral("Stock pieces needed,2")) &&
                          report.contains(QStringLiteral("In stock,1")) &&
                          report.contains(QStringLiteral("To buy,1")),
                      "the cutting report splits in-stock and to-buy boards");
                check(report.contains(QStringLiteral("Board,Stock,Status,Part,Start,Length")) &&
                          report.contains(QStringLiteral("In stock")) &&
                          report.contains(QStringLiteral("Rail")) &&
                          report.contains(QStringLiteral("Stretcher")),
                      "the cutting report lists boards, status and pieces");
                check(report.contains(QStringLiteral("Not fitting")) &&
                          report.contains(QStringLiteral("Beam")),
                      "the cutting report includes pieces that do not fit");
            }
            const QString windowPath = stockDir.filePath(QStringLiteral("from_window"));
            const bool windowWritten = stockWindow.exportReportTo(windowPath, &reportError);
            check(windowWritten && QFile::exists(windowPath + QStringLiteral(".csv")),
                  "exportReportTo adds the CSV extension and writes the file");
            QLabel* stockStatus =
                stockWindow.findChild<QLabel*>(QStringLiteral("stockStatus"));
            check(stockStatus &&
                      stockStatus->text() == QStringLiteral("Exported from_window.csv"),
                  "the window status names the exported cutting report");
            QSettings savedFolder;
            check(savedFolder.value(QStringLiteral("export/stockFolder")).toString() ==
                      QFileInfo(windowPath).absolutePath(),
                  "exporting remembers the cutting report folder");

            QPushButton* stockPdfButton = stockWindow.findChild<QPushButton*>(
                QStringLiteral("exportStockLayoutPdfButton"));
            check(stockPdfButton && stockPdfButton->text() == QStringLiteral("Export PDF…"),
                  "the linear stock window offers Export PDF…");
            const QString stockPdfPath = stockDir.filePath(QStringLiteral("cuts.pdf"));
            std::string pdfError;
            const bool pdfWritten = stockWindow.exportLayoutPdf(stockPdfPath, &pdfError);
            check(pdfWritten, ("Linear Stock exports a PDF layout: " + pdfError).c_str());
            if (pdfWritten) {
                QFile pdf(stockPdfPath);
                const bool opened = pdf.open(QIODevice::ReadOnly);
                const QByteArray bytes = opened ? pdf.readAll() : QByteArray();
                check(bytes.startsWith("%PDF-") && bytes.size() > 4000,
                      "the cutting layout PDF has a PDF header and real content");
                check(bytes.count("/Type /Page") >= 2,
                      "the cutting layout PDF has a page for each board");
            }
            const QString pdfBase = stockDir.filePath(QStringLiteral("drawn_cuts"));
            const bool pdfToWritten = stockWindow.exportLayoutPdfTo(pdfBase, &pdfError);
            check(pdfToWritten && QFile::exists(pdfBase + QStringLiteral(".pdf")),
                  "exportLayoutPdfTo adds the PDF extension and writes the file");
            check(stockStatus &&
                      stockStatus->text() == QStringLiteral("Exported drawn_cuts.pdf"),
                  "the window status names the exported cutting PDF");

            StockLayoutWindow emptyStockWindow(nullptr);
            std::string emptyError;
            check(!emptyStockWindow.exportReportCsv(
                      stockDir.filePath(QStringLiteral("empty.csv")), &emptyError) &&
                      !emptyError.empty(),
                  "exporting a cutting report with no pieces is refused");
            QPushButton* emptyReportButton = emptyStockWindow.findChild<QPushButton*>(
                QStringLiteral("exportStockReportButton"));
            QLabel* emptyStatus =
                emptyStockWindow.findChild<QLabel*>(QStringLiteral("stockStatus"));
            check(emptyReportButton && emptyStatus,
                  "the empty cutting window has its button and status");
            if (emptyReportButton && emptyStatus) {
                emptyReportButton->click();
                check(emptyStatus->text() ==
                          QStringLiteral("Add a piece before exporting a report."),
                      "the cutting Export report button explains an empty list");
            }
            check(!emptyStockWindow.exportLayoutPdf(
                      stockDir.filePath(QStringLiteral("empty.pdf")), &emptyError) &&
                      !emptyError.empty(),
                  "exporting a cutting PDF with no pieces is refused");
            QPushButton* emptyPdfButton = emptyStockWindow.findChild<QPushButton*>(
                QStringLiteral("exportStockLayoutPdfButton"));
            if (emptyPdfButton && emptyStatus) {
                emptyPdfButton->click();
                check(emptyStatus->text() ==
                          QStringLiteral("Add a piece before exporting a layout."),
                      "the cutting Export PDF button explains an empty list");
            }
        }

        check(!stockWindow.grab().isNull(), "the linear stock window renders");

        // From project refreshes a matching row's quantity without duplicating.
        wb::Document refreshCutModel;
        refreshCutModel.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.4, 0.038, 0.038, "Rail 1");
        StockLayoutWindow refreshCutWindow(&refreshCutModel);
        refreshCutWindow.setUnit(wb::Unit::Millimeter);
        refreshCutWindow.useProjectParts();
        QTableWidget* refreshCutTable =
            refreshCutWindow.findChild<QTableWidget*>(QStringLiteral("cutPieceTable"));
        check(refreshCutTable && refreshCutTable->rowCount() == 1 &&
                  refreshCutTable->item(0, 4) &&
                  refreshCutTable->item(0, 4)->text() == QStringLiteral("1"),
              "From project starts with the project quantity");
        refreshCutModel.addBoard(wb::Vec3(1.0, 0.0, 0.0), 0.4, 0.038, 0.038, "Rail 2");
        refreshCutWindow.useProjectParts();
        check(refreshCutTable && refreshCutTable->rowCount() == 1 &&
                  refreshCutTable->item(0, 4) &&
                  refreshCutTable->item(0, 4)->text() == QStringLiteral("2"),
              "From project refreshes a matching cutting row to the new quantity");

        // A project part longer than the stock is listed as not fitting and
        // uses no board.
        wb::Document oversizeCutModel;
        oversizeCutModel.addBoard(wb::Vec3(0.0, 0.0, 0.0), 4.0, 0.038, 0.038, "Beam 1");
        StockLayoutWindow oversizeCutWindow(&oversizeCutModel);
        oversizeCutWindow.setUnit(wb::Unit::Millimeter);
        oversizeCutWindow.setStock(3.2, 1, 0.0032);
        oversizeCutWindow.useProjectParts();
        const wb::CutPlan oversizePlan = oversizeCutWindow.packedPlan();
        check(oversizePlan.boardCount == 0 && oversizePlan.placements.empty() &&
                  oversizePlan.unplaced.size() == 1 &&
                  oversizePlan.unplaced[0].name == "Beam",
              "a project part longer than the stock is listed as unplaced");
        QLabel* oversizeNotFitting =
            oversizeCutWindow.findChild<QLabel*>(QStringLiteral("stockNotFitting"));
        check(oversizeNotFitting && !oversizeNotFitting->isHidden() &&
                  oversizeNotFitting->text().contains(QStringLiteral("Beam")) &&
                  oversizeNotFitting->text().contains(QStringLiteral("4000 mm")),
              "the window names the project part that does not fit");
        QLabel* oversizeSummary =
            oversizeCutWindow.findChild<QLabel*>(QStringLiteral("stockSummary"));
        check(oversizeSummary &&
                  oversizeSummary->text().contains(QStringLiteral("0 board(s) needed")),
              "a part that does not fit uses no stock board");

        // box_dovetail-style parts are 100 x 15 mm, which cannot be cut from a
        // 2x2 (38 x 38 mm) section, but fit a 2x6 (140 x 38 mm) one.
        wb::Document sectionCutModel;
        sectionCutModel.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.28, 0.015, 0.100,
                                 "Mahogany front");
        sectionCutModel.addBoard(wb::Vec3(1.0, 0.0, 0.0), 0.18, 0.015, 0.100,
                                 "Mahogany left");
        StockLayoutWindow sectionWindow(&sectionCutModel);
        sectionWindow.setUnit(wb::Unit::Millimeter);
        sectionWindow.useProjectParts();
        const wb::CutPlan tooWide = sectionWindow.packedPlan();
        check(tooWide.boardCount == 0 && tooWide.unplaced.size() == 2,
              "100 mm-wide parts do not fit the default 2x2 stock");
        QLabel* sectionNotFitting =
            sectionWindow.findChild<QLabel*>(QStringLiteral("stockNotFitting"));
        check(sectionNotFitting && !sectionNotFitting->isHidden() &&
                  sectionNotFitting->text().contains(QStringLiteral("Mahogany front")) &&
                  sectionNotFitting->text().contains(QStringLiteral("100 mm")),
              "the not-fitting list names the oversize part and its section");
        sectionWindow.setStockSection(0.140, 0.038);
        const wb::CutPlan twoBySix = sectionWindow.packedPlan();
        check(twoBySix.boardCount == 1 && twoBySix.placements.size() == 2 &&
                  twoBySix.unplaced.empty(),
              "the same parts fit a 2x6 (140 x 38 mm) section");

        // Stock options: several boards on hand, source and status in the UI
        // and in both exports, with the model untouched.
        {
            wb::Document inventoryModel;
            inventoryModel.addBoard(wb::Vec3(0.0, 0.0, 0.0), 2.0, 0.038, 0.038, "Long rail");
            inventoryModel.addBoard(wb::Vec3(3.0, 0.0, 0.0), 0.9, 0.038, 0.038, "Short rail");
            StockLayoutWindow optionWindow(&inventoryModel);
            optionWindow.setUnit(wb::Unit::Millimeter);
            optionWindow.clearStockOptions();
            optionWindow.addStockOption(QStringLiteral("2×2 long"), 2.4, 0.038, 0.038, 1);
            optionWindow.addStockOption(QStringLiteral("2×2 short"), 1.2, 0.038, 0.038, 1);
            check(optionWindow.stockOptionCount() == 2,
                  "the linear stock window keeps two stock option rows");
            QTableWidget* optionTable =
                optionWindow.findChild<QTableWidget*>(QStringLiteral("stockOptionTable"));
            check(optionTable && optionTable->rowCount() == 2 &&
                      optionTable->columnCount() == 7 && optionTable->horizontalHeaderItem(0) &&
                      optionTable->horizontalHeaderItem(0)->text() == QStringLiteral("Name") &&
                      optionTable->horizontalHeaderItem(4) &&
                      optionTable->horizontalHeaderItem(4)->text() == QStringLiteral("On hand") &&
                      optionTable->horizontalHeaderItem(5) &&
                      optionTable->horizontalHeaderItem(5)->text() == QStringLiteral("Used") &&
                      optionTable->horizontalHeaderItem(6) &&
                      optionTable->horizontalHeaderItem(6)->text() == QStringLiteral("To buy"),
                  "the stock option table shows name, sizes, on-hand counts and usage");
            check(optionTable && optionTable->item(0, 1) &&
                      optionTable->item(0, 1)->text() == QStringLiteral("2400") &&
                      optionTable->item(0, 4) &&
                      optionTable->item(0, 4)->text() == QStringLiteral("1"),
                  "stock option rows show their length and on-hand count");
            QPushButton* addStock =
                optionWindow.findChild<QPushButton*>(QStringLiteral("addStockOptionButton"));
            QPushButton* removeStock =
                optionWindow.findChild<QPushButton*>(QStringLiteral("removeStockOptionButton"));
            check(addStock && addStock->text() == QStringLiteral("Add stock") && removeStock &&
                      removeStock->text() == QStringLiteral("Remove stock"),
                  "the window offers Add stock and Remove stock");
            if (addStock) {
                bool addDialogSeen = false;
                scheduleAddStockDialog([&](QDialog* dialog) {
                    addDialogSeen = true;
                    auto* name = dialog->findChild<QLineEdit*>(
                        QStringLiteral("stockAddName"));
                    check(name && name->text() == QStringLiteral("2×2 short"),
                          "Add stock opens with the selected stock's values");
                    acceptAddStockDialog(dialog);
                });
                addStock->click();
                check(addDialogSeen, "Add stock opens its window");
                check(optionWindow.stockOptionCount() == 3,
                      "Add stock adds another stock option row");
                if (removeStock) removeStock->click();
                check(optionWindow.stockOptionCount() == 2,
                      "Remove stock removes the selected stock option row");
            }
            optionWindow.useProjectParts();
            check(optionWindow.pieceCount() == 2, "project parts fill the option window");
            const wb::CutPlan optionPlan = optionWindow.packedPlan();
            check(optionPlan.boardCount == 2 && optionPlan.inStockCount() == 2 &&
                      optionPlan.extraCount() == 0 && optionPlan.unplaced.empty(),
                  "two on-hand stock options cover the project parts with no buy");
            check(optionPlan.boards.size() == 2 &&
                      optionPlan.boardStockName(0) == "2×2 long" &&
                      optionPlan.boardStockName(1) == "2×2 short",
                  "the plan picks the long and the short stock option");
            QLabel* optionSummary =
                optionWindow.findChild<QLabel*>(QStringLiteral("stockSummary"));
            check(optionSummary && optionSummary->text().contains(QStringLiteral("In stock: 2")) &&
                      optionSummary->text().contains(QStringLiteral("To buy: 0")),
                  "the summary separates in-stock boards from boards to buy");
            check(optionTable && optionTable->item(0, 5) &&
                      optionTable->item(0, 5)->text() == QStringLiteral("1") &&
                      optionTable->item(0, 6) &&
                      optionTable->item(0, 6)->text() == QStringLiteral("0") &&
                      optionTable->item(1, 5) &&
                      optionTable->item(1, 5)->text() == QStringLiteral("1") &&
                      optionTable->item(1, 6) &&
                      optionTable->item(1, 6)->text() == QStringLiteral("0"),
                  "each stock option row shows its used and to-buy boards");
            check(!optionWindow.findChild<QComboBox*>(QStringLiteral("stockBoardPicker")),
                  "the window no longer carries a hidden board picker");

            // A shortage of the short option: extra boards are named with
            // their option and the piece that needs them.
            optionWindow.addPiece(QStringLiteral("Short rail"), 0.9, 2);
            check(optionWindow.pieceCount() == 3, "the extra short pieces are listed");
            const wb::CutPlan shortage = optionWindow.packedPlan();
            check(shortage.boardCount == 4 && shortage.inStockCount() == 2 &&
                      shortage.extraCount() == 2,
                  "the extra short pieces need two boards to buy");
            check(optionTable && optionTable->item(1, 5) &&
                      optionTable->item(1, 5)->text() == QStringLiteral("3") &&
                      optionTable->item(1, 6) &&
                      optionTable->item(1, 6)->text() == QStringLiteral("2"),
                  "the short stock option shows three boards used and two to buy");
            QLabel* optionNeedBuy =
                optionWindow.findChild<QLabel*>(QStringLiteral("stockNeedBuy"));
            check(optionNeedBuy && !optionNeedBuy->isHidden() &&
                      optionNeedBuy->text().contains(QStringLiteral("2×2 short")) &&
                      optionNeedBuy->text().contains(QStringLiteral("Short rail")),
                  "the need-to-buy note names the stock option and its pieces");
            // Planning reads the model only: pieces and boards are unchanged.
            check(optionWindow.pieceCount() == 3 &&
                      wb::collectParts(inventoryModel).parts.size() == 2,
                  "planning across stock options does not change the model");

            QTemporaryDir optionDir;
            const QString optionCsvPath = optionDir.filePath(QStringLiteral("options.csv"));
            std::string optionError;
            const bool optionCsvWritten =
                optionWindow.exportReportCsv(optionCsvPath, &optionError);
            check(optionCsvWritten,
                  ("the stock option report exports: " + optionError).c_str());
            if (optionCsvWritten) {
                QFile file(optionCsvPath);
                const bool opened = file.open(QIODevice::ReadOnly);
                const QString report = opened ? QString::fromUtf8(file.readAll()) : QString();
                check(report.contains(QStringLiteral("Stock options")) &&
                          report.contains(QStringLiteral("2×2 long")) &&
                          report.contains(QStringLiteral("2×2 short")),
                      "the CSV report lists every stock option");
                check(report.contains(QStringLiteral("Board,Stock,Status,Part,Start,Length")),
                      "the CSV placements carry the board's stock option and status");
                check(report.contains(QStringLiteral("Purchase recommendations")) &&
                          report.contains(
                              QStringLiteral("Stock,Length,Width,Thickness,Quantity")),
                      "the CSV report includes purchase recommendations");
                check(report.contains(QStringLiteral("To buy")) &&
                          report.contains(QStringLiteral("In stock")),
                      "the CSV report keeps in-stock and to-buy status");
            }
            const QString optionPdfPath = optionDir.filePath(QStringLiteral("options.pdf"));
            const bool optionPdfWritten =
                optionWindow.exportLayoutPdf(optionPdfPath, &optionError);
            check(optionPdfWritten,
                  ("the stock option layout exports: " + optionError).c_str());
            if (optionPdfWritten) {
                QFile pdf(optionPdfPath);
                const bool opened = pdf.open(QIODevice::ReadOnly);
                const QByteArray bytes = opened ? pdf.readAll() : QByteArray();
                check(bytes.startsWith("%PDF-") && bytes.size() > 4000,
                      "the multi-option layout PDF has real content");
                check(bytes.count("/Type /Page") >= 6,
                      "the layout PDF has a table page, a summary page and one page per board");
            }
            check(!optionWindow.grab().isNull(), "the multi-option stock window renders");
        }

        // The user's mixed-section project: the five 40 x 40 pieces use the
        // 40 x 40 stock and the two 70 x 40 pieces use the 70 x 40 stock, with
        // no piece centred in a wider board.
        {
            wb::Document exactModel;
            exactModel.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.450, 0.040, 0.040, "Rail 1");
            exactModel.addBoard(wb::Vec3(1.0, 0.0, 0.0), 0.450, 0.040, 0.040, "Rail 2");
            exactModel.addBoard(wb::Vec3(2.0, 0.0, 0.0), 0.450, 0.040, 0.040, "Rail 3");
            exactModel.addBoard(wb::Vec3(3.0, 0.0, 0.0), 0.280, 0.040, 0.040, "Sheet 1");
            exactModel.addBoard(wb::Vec3(4.0, 0.0, 0.0), 0.280, 0.040, 0.040, "Sheet 2");
            exactModel.addBoard(wb::Vec3(5.0, 0.0, 0.0), 0.800, 0.040, 0.070, "Shelf 1");
            exactModel.addBoard(wb::Vec3(6.0, 0.0, 0.0), 0.800, 0.040, 0.070, "Shelf 2");
            StockLayoutWindow exactWindow(&exactModel);
            exactWindow.setUnit(wb::Unit::Millimeter);
            exactWindow.setProjectPath(QStringLiteral("/tmp/ui-test-exact-stock.wb"));
            exactWindow.clearStockOptions();
            exactWindow.addStockOption(QStringLiteral("40×40"), 3.2, 0.040, 0.040, 1);
            exactWindow.addStockOption(QStringLiteral("70×40"), 3.2, 0.070, 0.040, 1);
            exactWindow.useProjectParts();
            check(exactWindow.pieceCount() == 3,
                  "the mixed-section project fills three piece rows");
            const wb::CutPlan exactPlan = exactWindow.packedPlan();
            check(exactPlan.boardCount == 2 && exactPlan.placements.size() == 7 &&
                      exactPlan.unplaced.empty() && exactPlan.inStockCount() == 2 &&
                      exactPlan.extraCount() == 0,
                  "the exact-section stock covers all seven pieces with no purchase");
            int narrow = -1;
            int wide = -1;
            for (int board = 0; board < exactPlan.boardCount; ++board) {
                if (exactPlan.boards[static_cast<std::size_t>(board)].option == 0) narrow = board;
                if (exactPlan.boards[static_cast<std::size_t>(board)].option == 1) wide = board;
            }
            int narrowPieces = 0;
            int widePieces = 0;
            bool flush = true;
            for (const wb::CutPlacement& placement : exactPlan.placements) {
                if (placement.board == narrow) {
                    ++narrowPieces;
                    if (placement.widthOffset != 0.0 ||
                        std::fabs(placement.width - 0.040) > 1e-9)
                        flush = false;
                } else if (placement.board == wide) {
                    ++widePieces;
                    if (placement.widthOffset != 0.0 ||
                        std::fabs(placement.width - 0.070) > 1e-9)
                        flush = false;
                }
            }
            check(narrow >= 0 && wide >= 0 && narrowPieces == 5 && widePieces == 2,
                  "five 40 x 40 pieces stay on the 40 x 40 board and two 70 x 40 pieces on the wide board");
            check(flush, "each piece uses its own section flush to the board edge");
            QTableWidget* exactOptions =
                exactWindow.findChild<QTableWidget*>(QStringLiteral("stockOptionTable"));
            check(exactOptions && exactOptions->item(0, 5) &&
                      exactOptions->item(0, 5)->text() == QStringLiteral("1") &&
                      exactOptions->item(1, 5) &&
                      exactOptions->item(1, 5)->text() == QStringLiteral("1"),
                  "each exact stock option shows the one board it uses");
            QLabel* exactNotFitting =
                exactWindow.findChild<QLabel*>(QStringLiteral("stockNotFitting"));
            check(exactNotFitting && exactNotFitting->isHidden(),
                  "no piece is reported as not fitting the exact stock");
        }

        // The stock list can be emptied completely and started again; an
        // empty stock list is stored for its project.
        {
            StockLayoutWindow clearWindow(nullptr);
            clearWindow.setUnit(wb::Unit::Millimeter);
            clearWindow.setProjectPath(QStringLiteral("/tmp/ui-test-cleared.wb"));
            QPushButton* removeStock =
                clearWindow.findChild<QPushButton*>(QStringLiteral("removeStockOptionButton"));
            QPushButton* addStock =
                clearWindow.findChild<QPushButton*>(QStringLiteral("addStockOptionButton"));
            check(removeStock && addStock, "the stock list has its add and remove buttons");
            if (removeStock) removeStock->click();
            check(clearWindow.stockOptionCount() == 0,
                  "Remove stock can empty the stock list completely");
            clearWindow.addPiece(QStringLiteral("Rail"), 0.4, 2);
            QLabel* clearSummary =
                clearWindow.findChild<QLabel*>(QStringLiteral("stockSummary"));
            check(clearSummary &&
                      clearSummary->text().contains(QStringLiteral("Add a stock option")),
                  "an empty stock list asks for a stock option");
            {
                StockLayoutWindow cleared(nullptr);
                cleared.setUnit(wb::Unit::Millimeter);
                cleared.setProjectPath(QStringLiteral("/tmp/ui-test-cleared.wb"));
                check(cleared.stockOptionCount() == 0,
                      "an emptied stock list stays empty for that project");
            }
            if (addStock) {
                bool clearDialogSeen = false;
                scheduleAddStockDialog([&](QDialog* dialog) {
                    clearDialogSeen = true;
                    auto* size = dialog->findChild<QComboBox*>(
                        QStringLiteral("stockAddSize"));
                    auto* length = dialog->findChild<QDoubleSpinBox*>(
                        QStringLiteral("stockAddLength"));
                    check(size && size->currentText() == QStringLiteral("2×2") &&
                              length && length->value() == 3200.0,
                          "Add stock starts a new option from the defaults");
                    acceptAddStockDialog(dialog);
                });
                addStock->click();
                check(clearDialogSeen, "Add stock opens its window when the list is empty");
            }
            check(clearWindow.stockOptionCount() == 1,
                  "Add stock starts a new option after the list was emptied");
            QTableWidget* clearOptions =
                clearWindow.findChild<QTableWidget*>(QStringLiteral("stockOptionTable"));
            check(clearOptions && clearOptions->item(0, 0) &&
                      clearOptions->item(0, 0)->text() == QStringLiteral("2×2") &&
                      clearOptions->item(0, 1) &&
                      clearOptions->item(0, 1)->text() == QStringLiteral("3200"),
                  "Add stock uses the 2×2 default after the list was emptied");
        }

        // Stock names follow the section automatically: a preset name on a
        // preset row, a custom label on a custom row; a typed name stays put.
        {
            StockLayoutWindow nameWindow(nullptr);
            nameWindow.setUnit(wb::Unit::Millimeter);
            nameWindow.setProjectPath(QStringLiteral("/tmp/ui-test-stock-names.wb"));
            nameWindow.clearStockOptions();
            nameWindow.addStockOption(QString(), 3.2, 0.045, 0.038, 1);
            QTableWidget* nameOptions =
                nameWindow.findChild<QTableWidget*>(QStringLiteral("stockOptionTable"));
            check(nameOptions && nameOptions->item(0, 0) &&
                      nameOptions->item(0, 0)->text() == QStringLiteral("Custom 45 × 38"),
                  "a custom stock row starts named from its dimensions");
            const auto setNameCell = [&](int row, int column, const QString& value) {
                QTableWidgetItem* item = nameOptions ? nameOptions->item(row, column) : nullptr;
                if (item) item->setText(value);
            };
            nameWindow.setUnit(wb::Unit::Inch);
            const QString inchWidth = nameOptions ? nameOptions->item(0, 2)->text() : QString();
            const QString inchThickness =
                nameOptions ? nameOptions->item(0, 3)->text() : QString();
            check(nameOptions && nameOptions->item(0, 0) &&
                      nameOptions->item(0, 0)->text() ==
                          QStringLiteral("Custom %1 × %2").arg(inchWidth, inchThickness),
                  "a custom section name follows a unit change");
            nameWindow.setUnit(wb::Unit::Millimeter);
            const QString mmWidth = nameOptions ? nameOptions->item(0, 2)->text() : QString();
            const QString mmThickness =
                nameOptions ? nameOptions->item(0, 3)->text() : QString();
            const QString mmCustomName =
                QStringLiteral("Custom %1 × %2").arg(mmWidth, mmThickness);
            check(nameOptions && nameOptions->item(0, 0) &&
                      nameOptions->item(0, 0)->text() == mmCustomName,
                  "the custom section name returns to millimetres with the unit");
            {
                StockLayoutWindow namesRestored(nullptr);
                namesRestored.setUnit(wb::Unit::Millimeter);
                namesRestored.setProjectPath(QStringLiteral("/tmp/ui-test-stock-names.wb"));
                QTableWidget* restoredOptions =
                    namesRestored.findChild<QTableWidget*>(QStringLiteral("stockOptionTable"));
                check(restoredOptions && restoredOptions->rowCount() == 1 &&
                          restoredOptions->item(0, 0) &&
                          restoredOptions->item(0, 0)->text() == mmCustomName &&
                          restoredOptions->item(0, 0)->flags().testFlag(Qt::ItemIsEditable),
                      "a custom section name and editable kind are restored with the project");
                if (restoredOptions && restoredOptions->item(0, 2))
                    restoredOptions->item(0, 2)->setText(QStringLiteral("50"));
                check(restoredOptions && restoredOptions->item(0, 0) &&
                          restoredOptions->item(0, 0)->text() ==
                              QStringLiteral("Custom 50 × 38"),
                      "a restored automatic name still follows the section");
            }
            // Manual names are kept when the section changes.
            setNameCell(0, 0, QStringLiteral("Oak rail"));
            setNameCell(0, 2, QStringLiteral("50"));
            check(nameOptions && nameOptions->item(0, 0) &&
                      nameOptions->item(0, 0)->text() == QStringLiteral("Oak rail"),
                  "a typed stock name is not replaced when the section changes");
            {
                StockLayoutWindow manualRestored(nullptr);
                manualRestored.setUnit(wb::Unit::Millimeter);
                manualRestored.setProjectPath(QStringLiteral("/tmp/ui-test-stock-names.wb"));
                QTableWidget* restoredOptions = manualRestored.findChild<QTableWidget*>(
                    QStringLiteral("stockOptionTable"));
                check(restoredOptions && restoredOptions->item(0, 0) &&
                          restoredOptions->item(0, 0)->text() == QStringLiteral("Oak rail"),
                      "a typed stock name is restored with the project");
            }
        }

        // Add stock is a window where a preset or a custom board is chosen;
        // preset rows stay fixed, custom rows remain editable, and the Preset
        // chooser beside the table is gone.
        {
            const QString addPath = QStringLiteral("/tmp/ui-test-add-stock.wb");
            StockLayoutWindow addWindow(nullptr);
            addWindow.setUnit(wb::Unit::Millimeter);
            addWindow.setProjectPath(addPath);
            QTableWidget* addOptions =
                addWindow.findChild<QTableWidget*>(QStringLiteral("stockOptionTable"));
            QPushButton* addStock =
                addWindow.findChild<QPushButton*>(QStringLiteral("addStockOptionButton"));
            check(addStock && addStock->text() == QStringLiteral("Add stock") &&
                      !addWindow.findChild<QComboBox*>(QStringLiteral("stockPresetCombo")),
                  "the linear stock window offers Add stock and has no Preset chooser");
            check(addOptions && addOptions->rowCount() == 1 &&
                      addOptions->item(0, 0) &&
                      addOptions->item(0, 0)->text() == QStringLiteral("2×2") &&
                      !addOptions->item(0, 0)->flags().testFlag(Qt::ItemIsEditable) &&
                      !addOptions->item(0, 4)->flags().testFlag(Qt::ItemIsEditable),
                  "the default 2×2 preset row cannot be edited in the table");
            if (addStock) {
                bool sawPresetDialog = false;
                scheduleAddStockDialog([&](QDialog* dialog) {
                    sawPresetDialog = true;
                    check(dialog->windowTitle() == QStringLiteral("Add stock"),
                          "the add stock window is titled Add stock");
                    auto* size = dialog->findChild<QComboBox*>(
                        QStringLiteral("stockAddSize"));
                    auto* name = dialog->findChild<QLineEdit*>(
                        QStringLiteral("stockAddName"));
                    auto* length = dialog->findChild<QDoubleSpinBox*>(
                        QStringLiteral("stockAddLength"));
                    auto* width = dialog->findChild<QDoubleSpinBox*>(
                        QStringLiteral("stockAddWidth"));
                    auto* thickness = dialog->findChild<QDoubleSpinBox*>(
                        QStringLiteral("stockAddThickness"));
                    auto* available = dialog->findChild<QSpinBox*>(
                        QStringLiteral("stockAddAvailable"));
                    check(size && name && length && width && thickness && available,
                          "the add stock window has its fields");
                    if (!size || !name || !length || !width || !thickness || !available) {
                        cancelAddStockDialog(dialog);
                        return;
                    }
                    check(size->currentText() == QStringLiteral("2×2") &&
                              name->text() == QStringLiteral("2×2") &&
                              length->value() == 3200.0 && available->value() == 1,
                          "the add stock window starts from the selected 2×2 stock");
                    check(width->value() == 38.0 && thickness->value() == 38.0 &&
                              !width->isEnabled() && !thickness->isEnabled(),
                          "a preset stock locks width and thickness");
                    const int twoByFour = size->findText(QStringLiteral("2×4"));
                    size->setCurrentIndex(twoByFour);
                    check(width->value() == 89.0 && thickness->value() == 38.0 &&
                              !width->isEnabled() && !thickness->isEnabled(),
                          "choosing 2×4 fills 89 x 38 mm and keeps them locked");
                    check(name->text() == QStringLiteral("2×4"),
                          "the preset stock name follows the chosen preset");
                    length->setValue(2400.0);
                    available->setValue(2);
                    acceptAddStockDialog(dialog);
                });
                addStock->click();
                check(sawPresetDialog, "Add stock opens its window");
                check(addWindow.stockOptionCount() == 2,
                      "accepting the add stock window adds a preset row");
                check(addOptions && addOptions->item(1, 0) &&
                          addOptions->item(1, 0)->text() == QStringLiteral("2×4") &&
                          addOptions->item(1, 1) &&
                          addOptions->item(1, 1)->text() == QStringLiteral("2400") &&
                          addOptions->item(1, 2) &&
                          addOptions->item(1, 2)->text() == QStringLiteral("89") &&
                          addOptions->item(1, 3) &&
                          addOptions->item(1, 3)->text() == QStringLiteral("38") &&
                          addOptions->item(1, 4) &&
                          addOptions->item(1, 4)->text() == QStringLiteral("2"),
                      "the added preset row holds the chosen values");
                check(addOptions &&
                          !addOptions->item(1, 0)->flags().testFlag(Qt::ItemIsEditable) &&
                          !addOptions->item(1, 1)->flags().testFlag(Qt::ItemIsEditable) &&
                          !addOptions->item(1, 2)->flags().testFlag(Qt::ItemIsEditable) &&
                          !addOptions->item(1, 3)->flags().testFlag(Qt::ItemIsEditable) &&
                          !addOptions->item(1, 4)->flags().testFlag(Qt::ItemIsEditable),
                      "the added preset row is read-only");

                bool sawCustomDialog = false;
                scheduleAddStockDialog([&](QDialog* dialog) {
                    sawCustomDialog = true;
                    auto* size = dialog->findChild<QComboBox*>(
                        QStringLiteral("stockAddSize"));
                    auto* name = dialog->findChild<QLineEdit*>(
                        QStringLiteral("stockAddName"));
                    auto* length = dialog->findChild<QDoubleSpinBox*>(
                        QStringLiteral("stockAddLength"));
                    auto* width = dialog->findChild<QDoubleSpinBox*>(
                        QStringLiteral("stockAddWidth"));
                    auto* thickness = dialog->findChild<QDoubleSpinBox*>(
                        QStringLiteral("stockAddThickness"));
                    auto* available = dialog->findChild<QSpinBox*>(
                        QStringLiteral("stockAddAvailable"));
                    auto* confirm = dialog->findChild<QPushButton*>(
                        QStringLiteral("addStockConfirmButton"));
                    if (!size || !name || !length || !width || !thickness || !available ||
                        !confirm) {
                        cancelAddStockDialog(dialog);
                        return;
                    }
                    const int customIndex = size->findData(-1);
                    check(customIndex >= 0 &&
                              size->itemText(customIndex) == QStringLiteral("Custom…"),
                          "the stock list ends with Custom…");
                    check(size->currentText() == QStringLiteral("2×4"),
                          "Add stock opens with the selected 2×4 preset");
                    size->setCurrentIndex(customIndex);
                    check(width->isEnabled() && thickness->isEnabled(),
                          "choosing Custom unlocks width and thickness");
                    check(name->text() == QStringLiteral("Custom 89 × 38"),
                          "choosing Custom names the row from its current section");
                    width->setValue(0.0);
                    check(!confirm->isEnabled(),
                          "a custom stock without a width cannot be added");
                    width->setValue(45.0);
                    check(confirm->isEnabled(),
                          "a custom stock with positive dimensions can be added");
                    thickness->setValue(70.0);
                    check(name->text() == QStringLiteral("Custom 45 × 70"),
                          "the custom stock name follows its dimensions");
                    length->setValue(1800.0);
                    available->setValue(3);
                    acceptAddStockDialog(dialog);
                });
                addStock->click();
                check(sawCustomDialog, "the custom add stock window opens");
                check(addWindow.stockOptionCount() == 3,
                      "accepting a custom stock adds its row");
                check(addOptions && addOptions->item(2, 0) &&
                          addOptions->item(2, 0)->text() ==
                              QStringLiteral("Custom 45 × 70") &&
                          addOptions->item(2, 1) &&
                          addOptions->item(2, 1)->text() == QStringLiteral("1800") &&
                          addOptions->item(2, 2) &&
                          addOptions->item(2, 2)->text() == QStringLiteral("45") &&
                          addOptions->item(2, 3) &&
                          addOptions->item(2, 3)->text() == QStringLiteral("70") &&
                          addOptions->item(2, 4) &&
                          addOptions->item(2, 4)->text() == QStringLiteral("3"),
                      "the added custom row holds its values and generated name");
                check(addOptions &&
                          addOptions->item(2, 0)->flags().testFlag(Qt::ItemIsEditable) &&
                          addOptions->item(2, 1)->flags().testFlag(Qt::ItemIsEditable) &&
                          addOptions->item(2, 2)->flags().testFlag(Qt::ItemIsEditable) &&
                          addOptions->item(2, 3)->flags().testFlag(Qt::ItemIsEditable) &&
                          addOptions->item(2, 4)->flags().testFlag(Qt::ItemIsEditable) &&
                          !addOptions->item(2, 5)->flags().testFlag(Qt::ItemIsEditable) &&
                          !addOptions->item(2, 6)->flags().testFlag(Qt::ItemIsEditable),
                      "the added custom row is editable except for the computed columns");

                bool sawManualDialog = false;
                scheduleAddStockDialog([&](QDialog* dialog) {
                    sawManualDialog = true;
                    auto* size = dialog->findChild<QComboBox*>(
                        QStringLiteral("stockAddSize"));
                    auto* name = dialog->findChild<QLineEdit*>(
                        QStringLiteral("stockAddName"));
                    auto* length = dialog->findChild<QDoubleSpinBox*>(
                        QStringLiteral("stockAddLength"));
                    auto* width = dialog->findChild<QDoubleSpinBox*>(
                        QStringLiteral("stockAddWidth"));
                    auto* thickness = dialog->findChild<QDoubleSpinBox*>(
                        QStringLiteral("stockAddThickness"));
                    auto* available = dialog->findChild<QSpinBox*>(
                        QStringLiteral("stockAddAvailable"));
                    if (!size || !name || !length || !width || !thickness || !available) {
                        cancelAddStockDialog(dialog);
                        return;
                    }
                    check(size->currentData().toInt() == -1,
                          "a selected custom stock opens the window in Custom");
                    width->setValue(50.0);
                    check(name->text() == QStringLiteral("Custom 50 × 70"),
                          "editing a custom width updates its automatic name");
                    name->setText(QStringLiteral("Bench slats"));
                    width->setValue(45.0);
                    check(name->text() == QStringLiteral("Bench slats"),
                          "a typed custom name survives a dimension change");
                    length->setValue(2000.0);
                    available->setValue(2);
                    acceptAddStockDialog(dialog);
                });
                addStock->click();
                check(sawManualDialog && addWindow.stockOptionCount() == 4,
                      "the custom stock with a typed name is added");
                check(addOptions && addOptions->item(3, 0) &&
                          addOptions->item(3, 0)->text() == QStringLiteral("Bench slats") &&
                          addOptions->item(3, 1) &&
                          addOptions->item(3, 1)->text() == QStringLiteral("2000") &&
                          addOptions->item(3, 2) &&
                          addOptions->item(3, 2)->text() == QStringLiteral("45") &&
                          addOptions->item(3, 3) &&
                          addOptions->item(3, 3)->text() == QStringLiteral("70") &&
                          addOptions->item(3, 4) &&
                          addOptions->item(3, 4)->text() == QStringLiteral("2"),
                      "the custom row keeps its typed name and values");

                const int rowsBeforeCancel = addWindow.stockOptionCount();
                bool sawCancelDialog = false;
                scheduleAddStockDialog([&](QDialog* dialog) {
                    sawCancelDialog = true;
                    cancelAddStockDialog(dialog);
                });
                addStock->click();
                check(sawCancelDialog &&
                          addWindow.stockOptionCount() == rowsBeforeCancel,
                      "Cancel closes the add stock window without adding a row");

                StockLayoutWindow restored(nullptr);
                restored.setUnit(wb::Unit::Millimeter);
                restored.setProjectPath(addPath);
                QTableWidget* restoredOptions = restored.findChild<QTableWidget*>(
                    QStringLiteral("stockOptionTable"));
                check(restoredOptions && restoredOptions->rowCount() == 4 &&
                          restoredOptions->item(1, 0) &&
                          restoredOptions->item(1, 0)->text() == QStringLiteral("2×4") &&
                          !restoredOptions->item(1, 0)->flags().testFlag(Qt::ItemIsEditable) &&
                          restoredOptions->item(2, 2) &&
                          restoredOptions->item(2, 2)->text() == QStringLiteral("45") &&
                          restoredOptions->item(2, 0)->flags().testFlag(Qt::ItemIsEditable) &&
                          restoredOptions->item(3, 0) &&
                          restoredOptions->item(3, 0)->text() == QStringLiteral("Bench slats") &&
                          restoredOptions->item(3, 1) &&
                          restoredOptions->item(3, 1)->text() == QStringLiteral("2000") &&
                          restoredOptions->item(3, 0)->flags().testFlag(Qt::ItemIsEditable),
                      "preset and custom rows restore with their kinds and values");
            }
        }

        // The Cut selector switches between the two guillotine strategies and
        // remembers the choice in settings; Free blocks is the default.
        {
            StockLayoutWindow strategyWindow(nullptr);
            strategyWindow.setUnit(wb::Unit::Millimeter);
            strategyWindow.setProjectPath(QStringLiteral("/tmp/ui-test-strategy.wb"));
            strategyWindow.clearStockOptions();
            strategyWindow.addStockOption(QStringLiteral("Custom 400 × 40"), 23.231, 0.400,
                                          0.040, 1);
            strategyWindow.addPiece(QStringLiteral("Slat"), 1.100, 0.105, 0.040, 6);
            QComboBox* strategy =
                strategyWindow.findChild<QComboBox*>(QStringLiteral("stockStrategy"));
            check(strategy && strategy->count() == 2 &&
                      strategy->currentText() == QStringLiteral("Free blocks") &&
                      strategy->itemText(1) == QStringLiteral("Long strips"),
                  "the linear stock window offers the Free blocks and Long strips strategies");
            check(strategyWindow.cutStrategy() == wb::CutStrategy::FreeBlocks,
                  "Free blocks is the default cut strategy");
            const wb::CutPlan freePlan = strategyWindow.packedPlan();
            strategyWindow.setCutStrategy(wb::CutStrategy::LongStrips);
            const wb::CutPlan stripPlan = strategyWindow.packedPlan();
            auto distinctWidthOffsets = [](const wb::CutPlan& plan) {
                std::vector<double> offsets;
                for (const wb::CutPlacement& placement : plan.placements) {
                    bool known = false;
                    for (double offset : offsets)
                        if (std::fabs(offset - placement.widthOffset) <= 1e-9) known = true;
                    if (!known) offsets.push_back(placement.widthOffset);
                }
                return offsets.size();
            };
            check(strategy && strategy->currentText() == QStringLiteral("Long strips") &&
                      strategyWindow.cutStrategy() == wb::CutStrategy::LongStrips &&
                      stripPlan.placements.size() == 6 && freePlan.placements.size() == 6 &&
                      distinctWidthOffsets(freePlan) > 1 &&
                      distinctWidthOffsets(stripPlan) == 1,
                  "the Cut selector updates the plan and Long strips keeps one strip width");
            {
                StockLayoutWindow strategyRestored(nullptr);
                check(strategyRestored.cutStrategy() == wb::CutStrategy::LongStrips,
                      "the chosen cut strategy is restored from settings");
            }
            strategyWindow.setCutStrategy(wb::CutStrategy::FreeBlocks);
            check(strategyWindow.cutStrategy() == wb::CutStrategy::FreeBlocks,
                  "the cut strategy can be switched back to Free blocks");
        }

        // The sheet and linear stock pages share one window as two tabs.
        wb::Document layoutModel;
        layoutModel.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.3, 0.018, 0.2, "Side 1");
        LayoutWindow layoutWindow(&layoutModel);
        layoutWindow.setUnit(wb::Unit::Millimeter);
        check(layoutWindow.tabs() && layoutWindow.tabs()->count() == 2 &&
                  layoutWindow.tabs()->tabText(0) == QStringLiteral("Sheet layout") &&
                  layoutWindow.tabs()->tabText(1) == QStringLiteral("Linear stock"),
              "the layout window has a sheet tab and a linear stock tab");
        check(layoutWindow.sheetLayout() && layoutWindow.stockLayout(),
              "both layout pages live inside the one window");
        check(layoutWindow.currentTab() == 0, "the sheet tab is shown first");
        layoutWindow.setCurrentTab(1);
        check(layoutWindow.currentTab() == 1, "the linear stock tab can be selected");
        layoutWindow.useProjectParts();
        check(layoutWindow.sheetLayout()->pieceCount() == 1 &&
                  layoutWindow.stockLayout()->pieceCount() == 1,
              "opening the layout window fills both tabs from the project");
        // Switching projects replaces the piece lists and fills them from the
        // newly opened project instead of leaving the previous project's rows.
        wb::Document secondLayoutModel;
        secondLayoutModel.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.6, 0.018, 0.030, "Top 1");
        layoutWindow.setDocument(&secondLayoutModel);
        layoutWindow.reloadProjectPieces();
        QTableWidget* sheetRows =
            layoutWindow.sheetLayout()->findChild<QTableWidget*>(QStringLiteral("pieceTable"));
        QTableWidget* stockRows =
            layoutWindow.stockLayout()->findChild<QTableWidget*>(QStringLiteral("cutPieceTable"));
        check(sheetRows && sheetRows->rowCount() == 1 && sheetRows->item(0, 0) &&
                  sheetRows->item(0, 0)->text() == QStringLiteral("Top") &&
                  stockRows && stockRows->rowCount() == 1 && stockRows->item(0, 0) &&
                  stockRows->item(0, 0)->text() == QStringLiteral("Top"),
              "switching projects reloads both piece lists from the new project");
        wb::Document emptyLayoutModel;
        layoutWindow.setDocument(&emptyLayoutModel);
        layoutWindow.reloadProjectPieces();
        check(sheetRows && sheetRows->rowCount() == 0 && stockRows &&
                  stockRows->rowCount() == 0,
              "an empty project clears the previous project's layout pieces");
        layoutWindow.setProjectName(QStringLiteral("Cabinet"));
        check(layoutWindow.sheetLayout()->defaultReportFileName() ==
                      QStringLiteral("Cabinet_sheets.csv") &&
                  layoutWindow.stockLayout()->defaultReportFileName() ==
                      QStringLiteral("Cabinet_cuts.csv"),
              "both tabs share the project base name for exports");
        check(!layoutWindow.grab().isNull(), "the combined layout window renders");
        layoutWindow.show();
        check(layoutWindow.isVisible(), "the layout window opens");
        QKeyEvent layoutEscape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(&layoutWindow, &layoutEscape);
        check(!layoutWindow.isVisible(), "Escape closes the layout window");
    }

    // --- Export Parts PDF: the menu entry, the unit list and a real export ---
    {
        bool haveAction = false;
        bool haveOutlineAction = false;
        bool centimetersShown = false;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() == QStringLiteral("Export &Parts PDF…")) haveAction = true;
            if (action->text() == QStringLiteral("Export &2D Outline…")) haveOutlineAction = true;
        }
        for (QComboBox* combo : window.findChildren<QComboBox*>()) {
            for (int i = 0; i < combo->count(); ++i) {
                if (combo->itemData(i).toInt() == static_cast<int>(wb::Unit::Centimeter))
                    centimetersShown = true;
            }
        }
        check(haveAction, "the File menu offers Export Parts PDF");
        check(haveOutlineAction, "the File menu offers Export 2D Outline");
        check(centimetersShown, "the unit list offers centimetres");

        wb::Document partsDocument;
        partsDocument.addBoard(wb::Vec3(0.0, 0.0, 0.0), 1.6, 0.03, 0.9, "Table top");
        partsDocument.addBoard(wb::Vec3(2.0, 0.0, 0.0), 0.72, 0.07, 0.07, "Table leg 1");
        partsDocument.addBoard(wb::Vec3(3.0, 0.0, 0.0), 0.72, 0.07, 0.07, "Table leg 2");
        // Make one leg a component with a linked copy, so the export exercises
        // component pieces and their exploded placements too.
        {
            std::vector<int> legFaces;
            for (const wb::Group& group : partsDocument.groups()) {
                if (group.name != "Table leg 2") continue;
                for (int id : group.faceIds) {
                    const int index = partsDocument.mesh().faceIndexById(id);
                    if (index >= 0) legFaces.push_back(index);
                }
            }
            const int legComponent = partsDocument.createComponent(legFaces, "Table leg 2");
            check(legComponent >= 0, "the test leg becomes a component");
            check(partsDocument.addComponentInstance(legComponent, wb::Vec3(1.0, 0.0, 0.0)) > 0,
                  "the test leg gets a linked copy");
        }
        QTemporaryDir dir;
        const QString pdfPath = dir.filePath(QStringLiteral("parts.pdf"));
        std::string pdfError;
        if (glAvailable) {
            const bool exported = exportPartsDocumentPdf(partsDocument, QStringLiteral("Test table"),
                                                         wb::Unit::Centimeter, pdfPath, &pdfError);
            check(exported, ("the parts PDF is exported: " + pdfError).c_str());
            if (exported) {
                QFile file(pdfPath);
                const bool opened = file.open(QIODevice::ReadOnly);
                const QByteArray head = opened ? file.read(5) : QByteArray();
                check(head == "%PDF-" && file.size() > 10000,
                      "the exported file is a PDF of real size");
            }
        }

        // The pre-export summary matches the export, and the progress callback
        // runs once for each step.
        const PartsDocumentSummary summary = summarizePartsDocument(partsDocument);
        check(summary.pieces == 4, "the summary counts placed pieces");
        check(summary.uniqueParts >= 2, "the summary counts unique parts");
        check(summary.pages == 1 + (summary.hasExploded ? 1 : 0) + summary.uniqueParts,
              "the summary page count adds the views and the part pages");
        if (glAvailable) {
            const QString progressPath = dir.filePath(QStringLiteral("progress.pdf"));
            int progressCalls = 0;
            int lastDone = 0;
            int lastTotal = 0;
            QString lastStage;
            const bool progressExported = exportPartsDocumentPdf(
                partsDocument, QStringLiteral("Test table"), wb::Unit::Millimeter, progressPath,
                &pdfError,
                [&](int done, int total, const QString& stage) {
                    ++progressCalls;
                    lastDone = done;
                    lastTotal = total;
                    lastStage = stage;
                    return true;
                });
            check(progressExported && QFile::exists(progressPath),
                  "the export with a progress callback writes the PDF");
            check(progressCalls == lastTotal && lastDone == lastTotal - 1,
                  "the progress callback runs once per step");
            check(!lastStage.isEmpty(), "the progress callback names the step");

            // Cancel stops the export and removes the part-written file.
            const QString cancelPath = dir.filePath(QStringLiteral("cancel.pdf"));
            int cancelCalls = 0;
            std::string cancelError;
            const bool cancelled = exportPartsDocumentPdf(
                partsDocument, QStringLiteral("Test table"), wb::Unit::Millimeter, cancelPath,
                &cancelError, [&](int, int, const QString&) {
                    ++cancelCalls;
                    return false;
                });
            check(!cancelled && cancelError == "Export cancelled." && cancelCalls == 1,
                  "the progress callback can cancel the export");
            check(!QFile::exists(cancelPath), "a cancelled export leaves no file");
        }

        // Kerf keeps a decimal in millimetres while normal lengths stay whole
        // millimetres; zero and typed fractional kerfs are accepted.
        check(wb::formatKerf(0.0032, wb::Unit::Millimeter) == QStringLiteral("3.2 mm"),
              "a 3.2 mm kerf prints with its decimal");
        check(wb::formatKerf(0.003, wb::Unit::Millimeter) == QStringLiteral("3 mm"),
              "a whole-millimetre kerf still prints without decimals");
        check(wb::formatKerf(0.003175, wb::Unit::Inch) == QStringLiteral("0.125 in"),
              "a kerf in inches keeps enough decimals");
        {
            bool kerfOk = false;
            const double typedKerf =
                wb::parseKerfMetres(QStringLiteral("2.3 mm"), wb::Unit::Millimeter, &kerfOk);
            check(kerfOk && std::abs(typedKerf - 0.0023) < 1e-9,
                  "a typed fractional millimetre kerf parses");
            const double bareKerf =
                wb::parseKerfMetres(QStringLiteral("3.2"), wb::Unit::Millimeter, &kerfOk);
            check(kerfOk && std::abs(bareKerf - 0.0032) < 1e-9,
                  "a bare fractional millimetre kerf parses in a millimetre project");
            const double zeroKerf =
                wb::parseKerfMetres(QStringLiteral("0 mm"), wb::Unit::Millimeter, &kerfOk);
            check(kerfOk && zeroKerf == 0.0, "a zero kerf is accepted");
            wb::parseKerfMetres(QStringLiteral("0"), wb::Unit::Inch, &kerfOk);
            check(kerfOk, "a bare zero kerf is accepted in any unit");
            // A kerf stays decimal in inches instead of rounding to the inch
            // fraction chosen for ordinary lengths.
            wb::setInchFraction(16);
            const double inchKerf =
                wb::parseKerfMetres(QStringLiteral("0.0472 in"), wb::Unit::Inch, &kerfOk);
            check(kerfOk && std::abs(inchKerf - 0.0472 * wb::kMetersPerInch) < 1e-9,
                  "an inch kerf keeps its decimal instead of rounding to 1/16 in");
            wb::setInchFraction(16);
        }
        {
            const std::vector<double>& presets = wb::commonKerfPresets();
            bool found = false;
            for (double value : presets)
                if (std::abs(value - 0.0044) < 1e-9) found = true;
            check(!presets.empty() && found, "the shared kerf list keeps the 4.4 mm preset");
            QComboBox combo;
            combo.setEditable(true);
            wb::fillKerfCombo(&combo, wb::kDefaultKerf, wb::Unit::Millimeter);
            check(combo.currentText() == QStringLiteral("3.2 mm") &&
                      std::abs(wb::kerfFromCombo(&combo, wb::Unit::Millimeter) - 0.0032) < 1e-9,
                  "the shared kerf combo shows and returns the 3.2 mm default");
            combo.setEditText(QStringLiteral("2.3 mm"));
            check(std::abs(wb::kerfFromCombo(&combo, wb::Unit::Millimeter) - 0.0023) < 1e-9,
                  "the shared kerf combo reads a typed fractional kerf");
            combo.setEditText(QStringLiteral("0"));
            check(wb::kerfFromCombo(&combo, wb::Unit::Millimeter) == 0.0,
                  "the shared kerf combo reads a zero kerf");
            QComboBox inchCombo;
            inchCombo.setEditable(true);
            wb::fillKerfCombo(&inchCombo, wb::kDefaultKerf, wb::Unit::Inch);
            check(std::abs(wb::kerfFromCombo(&inchCombo, wb::Unit::Inch) - wb::kDefaultKerf) <
                      1e-9,
                  "the inch kerf combo returns the exact stored preset");
        }

        // Sheet nesting report: two 300 x 200 mm parts take one sheet, an
        // oversized part is reported as not fitting, and the model is unchanged.
        {
            wb::Document sheetDoc;
            sheetDoc.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.3, 0.018, 0.2, "Side 1");
            sheetDoc.addBoard(wb::Vec3(1.0, 0.0, 0.0), 0.3, 0.018, 0.2, "Side 2");
            const int facesBefore = sheetDoc.mesh().faceCount();
            const SheetReportSettings sheetSettings;
            const QString sheetPath = dir.filePath(QStringLiteral("sheets.csv"));
            std::string sheetError;
            const bool sheetWritten = exportSheetReportCsv(
                sheetDoc, wb::Unit::Millimeter, sheetSettings, sheetPath, &sheetError);
            check(sheetWritten, ("the sheet report is written: " + sheetError).c_str());
            if (sheetWritten) {
                QFile file(sheetPath);
                const bool opened = file.open(QIODevice::ReadOnly);
                const QString report = opened ? QString::fromUtf8(file.readAll()) : QString();
                check(report.contains(QStringLiteral("Sheets needed,1")),
                      "two 300 x 200 mm parts take one sheet");
                check(report.contains(QStringLiteral("Kerf,3.2 mm")),
                      "the sheet report prints the default 3.2 mm kerf with its decimal");
                check(report.contains(
                          QStringLiteral("Sheet,Part,X,Y,Length,Width,Rotated")),
                      "the sheet report has its placement table");
                check(report.contains(QStringLiteral("1,Side,0 mm,0 mm,300 mm,200 mm,No")),
                      "the sheet report places the part flush with the sheet corner");
            }
            check(sheetDoc.mesh().faceCount() == facesBefore,
                  "the sheet report leaves the model unchanged");

            SheetReportSettings wholeKerfSettings = sheetSettings;
            wholeKerfSettings.kerf = 0.003;
            const QString wholeKerfPath = dir.filePath(QStringLiteral("sheets3.csv"));
            const bool wholeKerfWritten = exportSheetReportCsv(
                sheetDoc, wb::Unit::Millimeter, wholeKerfSettings, wholeKerfPath, &sheetError);
            check(wholeKerfWritten, "a sheet report with a 3 mm kerf is written");
            if (wholeKerfWritten) {
                QFile file(wholeKerfPath);
                const bool opened = file.open(QIODevice::ReadOnly);
                const QString report = opened ? QString::fromUtf8(file.readAll()) : QString();
                check(report.contains(QStringLiteral("Kerf,3 mm")),
                      "a whole-millimetre kerf prints without decimals in the report");
            }

            SheetReportSettings badSheet = sheetSettings;
            badSheet.sheetWidth = 0.0;
            std::string badError;
            check(!exportSheetReportCsv(sheetDoc, wb::Unit::Millimeter, badSheet,
                                        dir.filePath(QStringLiteral("bad.csv")), &badError) &&
                      !badError.empty(),
                  "a zero sheet size is refused");

            wb::Document oversized;
            oversized.addBoard(wb::Vec3(0.0, 0.0, 0.0), 3.0, 0.018, 1.5, "Door");
            const QString hugePath = dir.filePath(QStringLiteral("huge.csv"));
            const bool hugeWritten = exportSheetReportCsv(
                oversized, wb::Unit::Millimeter, sheetSettings, hugePath, &sheetError);
            check(hugeWritten, "a model with only an oversized board still writes a report");
            if (hugeWritten) {
                QFile file(hugePath);
                const bool opened = file.open(QIODevice::ReadOnly);
                const QString report = opened ? QString::fromUtf8(file.readAll()) : QString();
                check(report.contains(QStringLiteral("Parts not fitting,1")),
                      "the oversized part is counted as not fitting");
                check(report.contains(
                          QStringLiteral("Door,3000 mm,1500 mm,1")),
                      "the not fitting table lists the part and its size");
            }
        }
    }

    if (failures == 0) std::printf("ui_test: all checks passed\n");
    return failures == 0 ? 0 : 1;
}
