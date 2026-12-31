// Renders the shell's windows offscreen and writes them as PNGs, so a change
// nobody looked at still exists as an image. The startup tile is the reason:
// it was misaligned for three sessions of code review and only showed up when
// it was rendered (docs/STATUS.md, session 231).
//
// The check is two-sided on purpose. Without a golden it writes the PNGs and
// passes, which is the first step: CI keeps them as an artifact and a human
// looks. With a golden of the same name under tests/screenshots, the render is
// compared and a difference fails, which is what turns it into a check once a
// run has been inspected and committed.
//
// The windows are never shown: the viewport only makes its GL context when it
// is shown, and QWidget::grab() renders a hidden widget anyway. What is checked
// is the chrome — palettes, bars, panels, dialogs — not the 3D scene.

#include <QApplication>
#include <QColor>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFont>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <cmath>
#include <cstdio>

#include "model/document.h"
#include "model/camera.h"
#include "render/JointLabels.h"
#include "ui/AppStyle.h"
#include "ui/JointsPanel.h"
#include "ui/MainWindow.h"
#include "ui/PreferencesDialog.h"
#include "ui/StartWindow.h"

namespace {

int g_failures = 0;

/// Set WB_TEST_TRACE=1 to have every check named as it completes, not only the
/// ones that fail. A check that hangs -- as this one did on the Windows runner --
/// prints nothing at all otherwise, so the log cannot say which one.
bool g_tracing = false;

void checkFailed(const char* what, const char* file, int line)
{
    std::printf("screenshot_check: FAIL - %s (%s:%d)\n", what, file, line);
    ++g_failures;
}
#define check(condition, what) do { \
    if (g_tracing) std::printf("screenshot_check: ok - %s\n", what); \
    if (!(condition)) checkFailed((what), __FILE__, __LINE__); \
} while (0)

/// Which platform's goldens this run belongs to. A golden is a raster of the
/// platform's own fonts: glyph shapes, hinting and widths differ between Windows,
/// macOS and Linux, so comparing a render with another platform's image measures
/// the font rather than the interface. Each platform keeps its own golden, and a
/// platform without one writes its images and passes, exactly as a first run does.
QString platformKey()
{
#if defined(Q_OS_WIN)
    return QStringLiteral("windows");
#elif defined(Q_OS_MACOS)
    return QStringLiteral("macos");
#else
    return QStringLiteral("linux");
#endif
}

QString outputDirectory()
{
    // ctest runs this in the build directory, so the images land beside the
    // binaries and CI can pick the folder up as an artifact.
    return QDir::current().absoluteFilePath(QStringLiteral("screenshots"));
}

/// Writes `name`.png, and compares it with the committed golden when there is
/// one. The tolerance is generous because antialiasing and font hinting shift
/// between Qt versions: a handful of levels of mean difference is noise, a moved
/// control is not.
void save(const QString& name, const QPixmap& shot)
{
    if (shot.isNull()) {
        check(false, "the window rendered to a pixmap");
        return;
    }

    // A run under QT_SCALE_FACTOR=2 writes its own files, so a 2x render can be
    // committed as a golden beside the 1x one instead of overwriting it.
    const QString sized = shot.devicePixelRatio() > 1.5 ? name + QStringLiteral("@2x") : name;
    const QString path = outputDirectory() + QLatin1Char('/') + sized + QStringLiteral(".png");
    check(shot.save(path), "the screenshot is written");

    const QString golden = QStringLiteral(WORKBENCH_SOURCE_DIR) +
                           QStringLiteral("/tests/screenshots/") + sized + QLatin1Char('-') +
                           platformKey() + QStringLiteral(".png");
    const QImage reference(golden);
    if (reference.isNull()) {
    std::printf("screenshot_check: %-16s written, no %s golden yet\n", qPrintable(name),
                    qPrintable(platformKey()));
        return;
    }

    const QImage rendered = shot.toImage().convertToFormat(QImage::Format_RGB32);
    const QImage expected = reference.convertToFormat(QImage::Format_RGB32);
    check(rendered.size() == expected.size(), "the golden has the render's size");
    if (rendered.size() != expected.size()) return;

    double difference = 0.0;
    long long differing = 0;
    const long long pixels = static_cast<long long>(rendered.width()) * rendered.height();
    for (int y = 0; y < rendered.height(); ++y) {
        const QRgb* left = reinterpret_cast<const QRgb*>(rendered.constScanLine(y));
        const QRgb* right = reinterpret_cast<const QRgb*>(expected.constScanLine(y));
        for (int x = 0; x < rendered.width(); ++x) {
            const int dr = std::abs(qRed(left[x]) - qRed(right[x]));
            const int dg = std::abs(qGreen(left[x]) - qGreen(right[x]));
            const int db = std::abs(qBlue(left[x]) - qBlue(right[x]));
            difference += (dr + dg + db) / 3.0;
            if (dr + dg + db > 48) ++differing;
        }
    }
    const double mean = pixels > 0 ? difference / static_cast<double>(pixels) : 0.0;
    const double changed = pixels > 0 ? static_cast<double>(differing) / static_cast<double>(pixels)
                                      : 0.0;
    std::printf("screenshot_check: %-16s mean difference %.2f, %.2f%% of pixels moved\n",
                qPrintable(name), mean, 100.0 * changed);

    check(mean < 2.0, "the render matches its golden");
    check(changed < 0.02, "no part of the render moved");
}

}  // namespace

int main(int argc, char** argv)
{
    // Unbuffered: when a check hangs the runner kills the process, and anything
    // still sitting in the stdout buffer is lost with it.
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    g_tracing = qEnvironmentVariableIsSet("WB_TEST_TRACE");

    // Redirects the settings and the standard locations to a test area, so the
    // recents the start window lists are none and a developer's own projects do
    // not end up in a screenshot.
    QStandardPaths::setTestModeEnabled(true);
    QApplication app(argc, argv);

    QTemporaryDir scratch;
    check(scratch.isValid(), "a scratch directory for the settings");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, scratch.path());
    QCoreApplication::setApplicationName(QStringLiteral("Workbench"));
    QCoreApplication::setOrganizationName(QStringLiteral("Workbench"));

    check(QDir().mkpath(outputDirectory()), "the screenshot directory exists");

    {
        StartWindow start;
        start.resize(920, 620);

        // The startup tile draws the bundled mark, which is the one raster
        // asset that had drifted: a 46 px pixmap upscaled on a scaled display
        // softens. It is now built at the window's ratio, so that is what the
        // check asks for — at 1 under the default run and at 2 under the
        // QT_SCALE_FACTOR=2 run.
        auto* logo = start.findChild<QLabel*>(QStringLiteral("startLogo"));
        check(logo != nullptr, "the start window has its logo tile");
        if (logo) {
            check(!logo->pixmap().isNull(), "the logo tile carries the mark");
            check(std::abs(logo->pixmap().devicePixelRatio() - start.devicePixelRatioF()) < 1e-6,
                  "the mark is drawn at the window's pixel ratio");
        }

        save(QStringLiteral("start-window"), start.grab());
    }

    {
        MainWindow window;
        window.resize(1280, 800);
        save(QStringLiteral("main-window"), window.grab());
    }

    {
        // The command bar's pressed state. A camera mode, Joint or Paint has to
        // read as chosen the way a palette tool does, so Walk is armed and the
        // bar is grabbed: an image of it exists even though nothing asserts how
        // the stylesheet paints.
        MainWindow window;
        window.resize(1280, 800);
        if (auto* walk = window.findChild<QAction*>(QStringLiteral("walkAction"))) {
            walk->trigger();
            save(QStringLiteral("main-window-walk"), window.grab());
        }
    }

    {
        // The Joints card in place. The unit is a label beside each spin box
        // rather than a suffix inside it, so the whole field takes a click in the
        // number; arming Joint brings the card up as the user would see it.
        MainWindow window;
        window.resize(1280, 800);
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() != QStringLiteral("Joint")) continue;
            action->trigger();
            save(QStringLiteral("main-window-joints"), window.grab());
            break;
        }
    }

    {
        // The Router card in place: the eleven bit buttons carry their cutter
        // profile icons, with the chosen bit's drawn in the accent.
        MainWindow window;
        window.resize(1280, 800);
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() != QStringLiteral("Router")) continue;
            action->trigger();
            save(QStringLiteral("main-window-router"), window.grab());
            break;
        }
    }

    {
        // The Materials card in place, with the preview sphere. Arming Paint
        // brings the card up as the user would see it.
        MainWindow window;
        window.resize(1280, 800);
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->text() != QStringLiteral("Paint")) continue;
            action->trigger();
            save(QStringLiteral("main-window-materials"), window.grab());
            break;
        }
    }

    {
        // The About window, with the mark centred over the name and the
        // repository link under it. Built and rendered without being shown: a
        // modal dialog here would wait on events of its own, which is one thing
        // this check must never do.
        MainWindow window;
        if (QDialog* about = window.createAboutDialog()) {
            about->adjustSize();
            save(QStringLiteral("about-window"), about->grab());
            delete about;
        }
    }

    {
        // The Tool Guide's cards. The GIFs are static at frame 0 in a hidden
        // window, which is enough to see the card layout and the embedded
        // media; the handing of frames to QMovie is covered by ui_test.
        MainWindow window;
        if (QDialog* guide = window.createToolGuideDialog()) {
            guide->resize(760, 520);
            save(QStringLiteral("tool-guide"), guide->grab());
            delete guide;
        }
    }

    {
        PreferencesDialog dialog(PreferencesDialog::Settings{}, nullptr);
        dialog.resize(780, 680);
        save(QStringLiteral("preferences"), dialog.grab());

        // The Camera page on its own: its three speed fields carry a suffix and a
        // pair of step arrows, and the numbers were being clipped there. The page
        // is picked through the field it holds, so reordering the list cannot
        // silently capture a different one.
        auto* pages = dialog.findChild<QStackedWidget*>(QStringLiteral("preferencePageStack"));
        auto* orbit = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("orbitSpeed"));
        QWidget* cameraPage = orbit;
        while (cameraPage && cameraPage->parentWidget() != pages)
            cameraPage = cameraPage->parentWidget();
        if (pages && cameraPage) {
            if (auto* list = dialog.findChild<QListWidget*>(QStringLiteral("preferencePages")))
                list->setCurrentRow(pages->indexOf(cameraPage));
            dialog.resize(780, 680);
            save(QStringLiteral("preferences-camera"), dialog.grab());
        }
    }

    {
        // The Joint tool's placement readouts, painted on their own. They are
        // QPainter work inside the viewport, which the window screenshots never
        // show because the viewport is never displayed; a golden here pins the
        // boxes, the dotted leaders and the units.
        const int width = 420;
        const int height = 300;
        QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
        image.fill(QColor(236, 241, 245));

        Camera camera;
        camera.setViewport(width, height);
        camera.setTarget(wb::Vec3(0.0, 0.0, 0.0));
        camera.setDistance(2.6);

        const std::vector<wb::Vec3> footprint = {
            wb::Vec3(-0.10, -0.05, 0.0), wb::Vec3(0.10, -0.05, 0.0),
            wb::Vec3(0.10, 0.05, 0.0), wb::Vec3(-0.10, 0.05, 0.0)};
        const std::vector<wb::PlacementGap> gaps = {
            {wb::Vec3(-0.10, -0.05, 0.0), wb::Vec3(-0.42, -0.05, 0.0), 0.32},
            {wb::Vec3(0.10, 0.05, 0.0), wb::Vec3(0.42, 0.05, 0.0), 0.32},
            {wb::Vec3(-0.10, 0.05, 0.0), wb::Vec3(-0.10, 0.38, 0.0), 0.33},
            {wb::Vec3(0.10, -0.05, 0.0), wb::Vec3(0.10, -0.38, 0.0), 0.33}};

        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing, true);
        // Pinned so the golden is a picture of the boxes and the leaders rather
        // than of the machine's default font. The readouts in the viewport use
        // the application font, and that font's family and size come from the
        // desktop session and the Qt version, so a golden regenerated on one
        // machine did not match the render another made. The Linux CI jobs
        // install fonts-liberation, so pinning Liberation Sans first gives every
        // Linux run the same metrics as the committed golden; DejaVu Sans is the
        // next Linux fallback, and the remaining families are what exists on a
        // Windows runner (the offscreen platform there reads fonts from
        // QT_QPA_FONTDIR only).
        QFont labelFont;
        labelFont.setFamilies({QStringLiteral("Liberation Sans"), QStringLiteral("DejaVu Sans"),
                               QStringLiteral("Arial"), QStringLiteral("Segoe UI")});
        labelFont.setPixelSize(12);
        painter.setFont(labelFont);
        wb::drawJointPlacementLabels(painter, camera, footprint, gaps, wb::Unit::Millimeter,
                                     width, height);
        painter.end();
        save(QStringLiteral("joint-labels"), QPixmap::fromImage(image));
    }

    {
        // The two windows that carry the mark, in the dark theme. The artwork is
        // black line work on transparency, so it only exists on a dark surface
        // because it is drawn in the theme's ink; these images are what shows
        // that. They are written after every comparison above, so a dark render
        // can never disturb a golden.
        //
        // The window comes first: building it applies the theme from the stored
        // preferences, which is the light one here, and that would undo a dark
        // theme set before it. Only what is built afterwards reads the dark
        // colours, and those are exactly the two captures.
        MainWindow window;
        applyAppStyle(*qApp, ThemeChoice::Dark);
        {
            StartWindow start;
            start.resize(920, 620);
            save(QStringLiteral("start-window-dark"), start.grab());
        }
        if (QDialog* about = window.createAboutDialog()) {
            about->adjustSize();
            save(QStringLiteral("about-window-dark"), about->grab());
            delete about;
        }
        applyAppStyle(*qApp, kDefaultThemeChoice);
    }

    if (g_failures == 0) {
    std::printf("screenshot_check: all checks passed\n");
        return 0;
    }
    std::printf("screenshot_check: %d failure(s)\n", g_failures);
    return 1;
}
