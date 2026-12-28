#include <QApplication>
#include <QDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QPoint>
#include <QRect>
#include <QScreen>
#include <QSettings>
#include <QStringList>
#include <QSurfaceFormat>
#include <QTimer>

#ifdef Q_OS_WIN
#include <QStyleFactory>
#endif

#include "ui/AppStyle.h"
#include "ui/Language.h"
#include "ui/MainWindow.h"
#include "ui/StartWindow.h"
#include "profile/Profile.h"

namespace {

/// Requested before the QApplication exists: QOpenGLWidget takes the context
/// format from here, so this must run before any widget is created.
void configureSurfaceFormat()
{
    QSurfaceFormat format;
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    format.setSamples(4);  // MSAA, so line work does not shimmer
    format.setSwapInterval(1);
    QSurfaceFormat::setDefaultFormat(format);
}

/// An existing project file on the command line, so a file manager can open a
/// .wb file directly. Only a real file counts: Qt's own options have values
/// that are not prefixed with a dash (`-platform xcb`), and those must not be
/// mistaken for a project.
QString startupProject()
{
    const QStringList arguments = QApplication::arguments();
    for (int i = 1; i < arguments.size(); ++i) {
        const QString& argument = arguments.at(i);
        if (argument.startsWith(QLatin1Char('-'))) continue;
        if (!QFileInfo(argument).isFile()) continue;
        return argument;
    }
    return {};
}

}  // namespace

int main(int argc, char** argv)
{
    WB_PROFILE_THREAD("Main");
    WB_PROFILE_MESSAGE("Workbench started");
    configureSurfaceFormat();

    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("Workbench"));
    QApplication::setApplicationVersion(QStringLiteral(WORKBENCH_VERSION));
    QApplication::setOrganizationName(QStringLiteral("Workbench"));
#ifdef Q_OS_LINUX
    // Ties the window to the desktop entry installed beside the program, so a
    // dock, a task switcher and a Wayland session can find its icon and group
    // its windows. It also names the file, rather than the executable, that
    // KDE and GNOME are asked to look up.
    QGuiApplication::setDesktopFileName(QStringLiteral("workbench.desktop"));
#endif
    // Before any widget exists: Qt asks the translator for a string when the
    // widget is built, so a language installed after this point would only reach
    // widgets built later. Preferences therefore applies a change at next start.
    wb::installLanguage(
        wb::languageFromKey(QSettings().value(QStringLiteral("ui/language")).toString()));

#ifdef Q_OS_WIN
    // The Windows styles paint some parts themselves — a spin box's arrows, a
    // check box's indicator, a combo box's arrow — from the system theme rather
    // than from the palette, so a dark Windows theme draws them dark inside
    // Workbench's light surfaces whichever palette the application has. Fusion
    // paints from the palette and the stylesheet alone, which is what the rest
    // of the interface already assumes.
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
#endif

    // The interface theme, read here rather than in the window: every panel and
    // dialog writes its own stylesheet when it is built, so the theme has to be
    // in place before the start window exists.
    applyAppStyle(app, themeChoiceFromKey(QSettings()
                                              .value(QStringLiteral("display/theme"),
                                                     themeKey(kDefaultThemeChoice))
                                              .toString()));

    // The mark with no background: an icon is drawn over the desktop's own
    // surface, so a white square behind it reads as a block rather than a logo.
    // It is the artwork as drawn and does not follow the interface theme, the same
    // way the mark inside the windows does not; the desktop supplies whatever it
    // puts behind an icon.
    app.setWindowIcon(QIcon(QStringLiteral(":/docs/images/logo-mark.png")));

    QString project = startupProject();
    bool creatingProject = false;
    if (project.isEmpty()) {
        StartWindow start;
        if (start.exec() != QDialog::Accepted) return 0;
        project = start.selectedProject();
        creatingProject = start.creatingProject();
    }

    MainWindow window;
    // Fit the screen. The window used to open at a hard 1280 x 800, which is
    // taller than a 1366 x 768 laptop panel and taller than a 1080p desktop at
    // 150%, so its lower half sat below the screen and could only be seen by
    // dragging the window up. The intended size is the ceiling, not a demand.
    const QScreen* screen = QGuiApplication::primaryScreen();
    const QRect available = screen ? screen->availableGeometry() : QRect();
    const QSize size = MainWindow::firstWindowSize(available.size());
    window.resize(size);
    if (available.isValid())
        window.move(available.center() - QPoint(size.width() / 2, size.height() / 2));
    if (creatingProject)
        window.createProject(project);
    else if (!project.isEmpty())
        window.openProject(project);
    window.show();
    // After the window is up, offer any recovery snapshot left by an unexpected
    // close; the document opens modified with its original path attached.
    QTimer::singleShot(0, &window, [&window] { window.offerRecovery(); });

    return app.exec();
}
