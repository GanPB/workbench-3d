#include "MainWindow.h"

#include "io/export_mesh.h"
#include "io/export_outline.h"

#include <QAbstractButton>
#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QDebug>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGridLayout>
#include <QGuiApplication>
#include <QImage>
#include <QInputDialog>
#include <QKeyEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QIcon>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QSlider>
#include <QPainterPath>
#include <QPixmap>
#include <QProgressDialog>
#include <QPushButton>
#include <QSettings>
#include <QScrollArea>
#include <QShowEvent>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyleHints>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QVariant>
#include <QVBoxLayout>
#include <QWidget>
#include <QWidgetAction>

#include <algorithm>
#include <cmath>

#include "io/document_io.h"
#include "io/export_skp.h"
#include "io/import_skp.h"
#include "model/nesting.h"
#include "model/parts.h"
#include "render/Viewport.h"
#include "ui/PartsDocument.h"
#include "ui/Kerf.h"
#include "ui/CollectionsPanel.h"
#include "ui/LayoutWindow.h"
#include "ui/ScenesPanel.h"
#include "ui/JointsPanel.h"
#include "ui/BoardsPanel.h"
#include "ui/RouterPanel.h"
#include "ui/FinishPanel.h"
#include "ui/LucideIcons.h"
#include "ui/PreferencesDialog.h"
#include "ui/ProjectLibrary.h"
#include "ui/PropertiesPanel.h"
#include "ui/ToolGuideDialog.h"
#include "units/units.h"

namespace {

/// The tool set, in SketchUp's order. Unimplemented entries stay visible but
/// disabled so the tool bar documents the project's scope.
struct ToolEntry {
    const char* name;
    const char* milestone;
    bool implemented = false;
    ToolKind kind = ToolKind::None;
    /// The built-in key, spelled the way QKeySequence reads it.
    const char* key = "";
};

const ToolEntry kTools[] = {
    // View mode: the state the program opens in. It runs no tool, so the pointer
    // never picks or hovers geometry; a click does nothing and the camera stays
    // available. Selecting any other tool leaves it, and V or the command-bar
    // button comes back.
    {"View", "", true, ToolKind::None, "V"},
    {"Select", "", true, ToolKind::Select, "Space"},
    {"Eraser", "", true, ToolKind::Eraser, "E"},
    {"Line", "", true, ToolKind::Line, "L"},
    {"Rectangle", "", true, ToolKind::Rectangle, "R"},
    {"Circle", "", true, ToolKind::Circle, "C"},
    {"Arc", "", true, ToolKind::Arc, "A"},
    {"Polygon", "", true, ToolKind::Polygon, "G"},
    {"Push/Pull", "", true, ToolKind::PushPull, "P"},
    {"Move", "", true, ToolKind::Move, "M"},
    {"Mate", "", true, ToolKind::Mate, "N"},
    {"Rotate", "", true, ToolKind::Rotate, "Q"},
    {"Scale", "", true, ToolKind::Scale, "S"},
    {"Tape Measure", "", true, ToolKind::TapeMeasure, "T"},
    {"Protractor", "", true, ToolKind::Protractor, "D"},
    {"Joint", "", true, ToolKind::Joint, "J"},
    {"Board", "", true, ToolKind::Board, "K"},
    {"Router", "", true, ToolKind::Router, "U"},
    {"Offset", "", true, ToolKind::Offset, "F"},
    {"Fillet", "", true, ToolKind::Fillet, "I"},
    {"Text", "", true, ToolKind::Text, "X"},
    // Paint closes the palette: it is the tool driven from the materials card,
    // so it sits beside the last of the shape tools rather than among the
    // eraser and the drawing tools.
    {"Paint", "", true, ToolKind::Paint, "B"},
};

/// The stored spelling of a two-finger swipe's base action. An unknown key
/// falls back to orbit, which is the default the pad starts with.
QString swipeActionKey(Viewport::SwipeAction action)
{
    switch (action) {
    case Viewport::SwipeAction::Pan:
        return QStringLiteral("pan");
    case Viewport::SwipeAction::Zoom:
        return QStringLiteral("zoom");
    case Viewport::SwipeAction::Orbit:
        break;
    }
    return QStringLiteral("orbit");
}

Viewport::SwipeAction swipeActionFromKey(const QString& key)
{
    if (key == QStringLiteral("pan")) return Viewport::SwipeAction::Pan;
    if (key == QStringLiteral("zoom")) return Viewport::SwipeAction::Zoom;
    return Viewport::SwipeAction::Orbit;
}

/// The stored spelling of the pointer device. An unknown key is a plain mouse,
/// which is what the wheel is on every desktop before anyone says otherwise.
QString pointerDeviceKey(Viewport::PointerDevice device)
{
    switch (device) {
    case Viewport::PointerDevice::Touchpad:
        return QStringLiteral("touchpad");
    case Viewport::PointerDevice::Mouse:
        break;
    }
    return QStringLiteral("mouse");
}

Viewport::PointerDevice pointerDeviceFromKey(const QString& key)
{
    if (key == QStringLiteral("touchpad")) return Viewport::PointerDevice::Touchpad;
    return Viewport::PointerDevice::Mouse;
}

/// Takes the single-key tool shortcuts away and gives them back. A label can
/// contain any letter, so they stand down while its box is open — and only then:
/// selecting the Text tool must still leave every tool key working, or the tool
/// could only be left with the mouse.
void setToolShortcutsSuspended(const QList<QAction*>& actions, bool suspended)
{
    for (QAction* action : actions) {
        if (suspended) {
            if (!action->shortcut().isEmpty()) {
                action->setProperty("wbShortcut", action->shortcut().toString());
                action->setShortcut(QKeySequence());
            }
        } else if (action->property("wbShortcut").isValid()) {
            action->setShortcut(QKeySequence(action->property("wbShortcut").toString()));
            action->setProperty("wbShortcut", QVariant());
        }
    }
}

/// The palette's icons: Lucide's outlines, drawn in their own 24 x 24 space the
/// way the command bar's are, so the two bars share one icon family and neither
/// needs a resource bundle.
QIcon toolIcon(ToolKind kind)
{
    wb::LucideGlyph glyph = wb::LucideGlyph::MousePointer;
    bool paintBucket = false;
    bool mateGlyph = false;
    switch (kind) {
        case ToolKind::Select:
            break;
        case ToolKind::None: glyph = wb::LucideGlyph::Hand; break;
        case ToolKind::Eraser: glyph = wb::LucideGlyph::Eraser; break;
        case ToolKind::Paint: paintBucket = true; break;
        case ToolKind::Line: glyph = wb::LucideGlyph::Slash; break;
        case ToolKind::Rectangle: glyph = wb::LucideGlyph::Square; break;
        case ToolKind::Circle: glyph = wb::LucideGlyph::Circle; break;
        case ToolKind::Arc: glyph = wb::LucideGlyph::Spline; break;
        case ToolKind::Polygon: glyph = wb::LucideGlyph::Hexagon; break;
        case ToolKind::PushPull: glyph = wb::LucideGlyph::ArrowUpFromLine; break;
        case ToolKind::Move: glyph = wb::LucideGlyph::Move; break;
        case ToolKind::Mate: mateGlyph = true; break;
        case ToolKind::Rotate: glyph = wb::LucideGlyph::RotateCw; break;
        case ToolKind::Scale: glyph = wb::LucideGlyph::Scaling; break;
        case ToolKind::TapeMeasure: glyph = wb::LucideGlyph::Ruler; break;
        case ToolKind::Protractor: glyph = wb::LucideGlyph::Protractor; break;
        case ToolKind::Joint: glyph = wb::LucideGlyph::Joint; break;
        case ToolKind::Board: glyph = wb::LucideGlyph::Board; break;
        case ToolKind::Router: glyph = wb::LucideGlyph::Router; break;
        case ToolKind::Offset: glyph = wb::LucideGlyph::Copy; break;
        case ToolKind::Fillet: glyph = wb::LucideGlyph::CornerDownRight; break;
        case ToolKind::Text: glyph = wb::LucideGlyph::Type; break;
    }

    // Two states: the ordinary ink for an idle tool, and the accent for the
    // chosen one, so the glyph itself says which tool is active even before the
    // ring around the button is noticed.
    const auto paintGlyph = [paintBucket, mateGlyph, glyph](const QColor& ink) {
        constexpr int logical = 24;
        QPixmap pixmap(logical * 2, logical * 2);
        pixmap.setDevicePixelRatio(2.0);
        pixmap.fill(Qt::transparent);

        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        // The card is the theme's own surface, so the glyphs take the theme's
        // icon ink like the command bar's: a dark stroke reads on the light card
        // and disappears on the dark one. What shows through the card is the
        // canvas at the translucency preference's alpha, but the card itself is
        // what the strokes sit against.
        painter.setPen(QPen(ink, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        if (mateGlyph) {
            // Lucide has no face-mate glyph: two boards laid flat against each
            // other, drawn here in the same 24 x 24 space.
            QPainterPath boards;
            boards.addRect(QRectF(3.5, 6.0, 8.5, 12.0));
            boards.addRect(QRectF(12.0, 6.0, 8.5, 12.0));
            painter.drawPath(boards);
        } else if (paintBucket) {
            // Lucide has no paint bucket this code can reuse: the pail, its rim
            // and the handle over it are drawn here in the same 24 x 24 space.
            QPainterPath bucket;
            bucket.moveTo(6.0, 5.0);
            bucket.lineTo(18.0, 5.0);
            bucket.lineTo(16.0, 20.5);
            bucket.lineTo(8.0, 20.5);
            bucket.closeSubpath();
            bucket.moveTo(5.0, 10.5);
            bucket.lineTo(19.0, 10.5);
            bucket.moveTo(7.5, 5.0);
            bucket.cubicTo(8.6, 1.4, 15.4, 1.4, 16.5, 5.0);
            painter.drawPath(bucket);
        } else {
            painter.drawPath(wb::lucidePath(glyph));
        }
        painter.end();
        return pixmap;
    };

    QIcon icon;
    icon.addPixmap(paintGlyph(uiColors().icon), QIcon::Normal, QIcon::Off);
    icon.addPixmap(paintGlyph(uiColors().accent), QIcon::Normal, QIcon::On);
    return icon;
}

/// Which side panel an icon stands for.
enum class PanelIcon { Properties, Collections, Scenes, Finish, Joints, Boards, Router };

/// Icon for a side panel button: a list for properties, stacked cards for the
/// groups and components, a grained board for the finish.
QIcon panelIcon(PanelIcon which)
{
    constexpr int logical = 24;
    QPixmap pixmap(logical * 2, logical * 2);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QColor ink = uiColors().icon;
    painter.setPen(QPen(ink, 1.7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);

    switch (which) {
        case PanelIcon::Collections:
            // Two offset cards: a group of faces.
            painter.drawRoundedRect(QRectF(4.0, 3.0, 12.0, 10.0), 2.0, 2.0);
            painter.drawRoundedRect(QRectF(8.0, 11.0, 12.0, 10.0), 2.0, 2.0);
            break;
        case PanelIcon::Finish:
            // A board seen end on, with the grain running across it.
            painter.drawRoundedRect(QRectF(3.0, 5.5, 18.0, 13.0), 2.5, 2.5);
            painter.drawLine(QPointF(6.4, 9.4), QPointF(17.6, 9.4));
            painter.drawLine(QPointF(6.4, 13.2), QPointF(17.6, 13.2));
            painter.drawLine(QPointF(10.0, 17.0), QPointF(14.0, 17.0));
            break;
        case PanelIcon::Joints: {
            // A board with a rebate cut out of its top edge.
            QPainterPath board;
            board.moveTo(3.0, 6.0);
            board.lineTo(8.0, 6.0);
            board.lineTo(8.0, 10.0);
            board.lineTo(16.0, 10.0);
            board.lineTo(16.0, 6.0);
            board.lineTo(21.0, 6.0);
            board.lineTo(21.0, 18.0);
            board.lineTo(3.0, 18.0);
            board.closeSubpath();
            painter.drawPath(board);
            break;
        }
        case PanelIcon::Boards:
            // A stack of three boards seen from the end.
            painter.drawRoundedRect(QRectF(4.0, 4.0, 16.0, 5.0), 1.2, 1.2);
            painter.drawRoundedRect(QRectF(2.5, 10.0, 19.0, 5.0), 1.2, 1.2);
            painter.drawRoundedRect(QRectF(4.0, 16.0, 16.0, 5.0), 1.2, 1.2);
            break;
        case PanelIcon::Router:
            // A router bit: flat base, cutter body and a straight shank.
            painter.drawLine(QPointF(3.0, 6.0), QPointF(21.0, 6.0));
            painter.drawRoundedRect(QRectF(8.5, 6.0, 7.0, 7.0), 1.2, 1.2);
            painter.drawLine(QPointF(12.0, 6.0), QPointF(12.0, 3.0));
            painter.drawLine(QPointF(8.5, 16.5), QPointF(15.5, 16.5));
            painter.drawLine(QPointF(12.0, 13.0), QPointF(12.0, 16.5));
            break;
        case PanelIcon::Scenes:
            // A framed view: a small landscape with a sun inside a viewfinder.
            painter.drawRoundedRect(QRectF(3.0, 5.0, 18.0, 14.0), 2.5, 2.5);
            painter.drawEllipse(QPointF(8.0, 9.5), 1.6, 1.6);
            painter.drawLine(QPointF(6.0, 16.0), QPointF(11.0, 11.5));
            painter.drawLine(QPointF(11.0, 11.5), QPointF(15.0, 15.0));
            painter.drawLine(QPointF(15.0, 15.0), QPointF(18.0, 12.5));
            break;
        case PanelIcon::Properties:
            // A properties sheet with three lines of readout.
            painter.drawRoundedRect(QRectF(5.0, 3.0, 14.0, 18.0), 2.5, 2.5);
            painter.drawLine(QPointF(9.0, 8.0), QPointF(15.0, 8.0));
            painter.drawLine(QPointF(9.0, 12.0), QPointF(15.0, 12.0));
            painter.drawLine(QPointF(9.0, 16.0), QPointF(13.0, 16.0));
            break;
    }

    painter.end();
    return QIcon(pixmap);
}

/// Icons for the bar's commands, from Lucide's outlines drawn in its own 24 x 24
/// space: no resource bundle, and sharp at any device pixel ratio. Lucide draws
/// strokes, not fills, so every glyph is a path with a 2-wide round-capped pen.
enum class CommandIcon {
    Save,
    SaveAs,
    Undo,
    Redo,
    ZoomExtents,
    Xray,
    PositionCamera,
    LookAround,
    Orbit,
    Walk
};

QIcon commandIcon(CommandIcon which)
{
    constexpr int logical = 24;
    QPixmap pixmap(logical * 2, logical * 2);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QColor ink = uiColors().icon;
    painter.setPen(QPen(ink, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);

    switch (which) {
        case CommandIcon::Save:
            painter.drawPath(wb::lucidePath(wb::LucideGlyph::Save));
            break;
        case CommandIcon::SaveAs: {
            // Lucide has no Save As, so it is its save outline with Lucide's
            // pencil in the lower right corner, where the floppy has only its
            // edge. The floppy is drawn at its full size, not shrunk to make
            // room: beside Save it has to read as the same icon rather than a
            // smaller one, so it is only nudged up and left by half a unit and
            // the pencil sits over the corner. The white stroke first keeps the
            // pencil clear where the two cross.
            painter.save();
            painter.translate(-0.5, -0.5);
            painter.drawPath(wb::lucidePath(wb::LucideGlyph::Save));
            painter.restore();

            const QPainterPath pencil = wb::lucidePath(wb::LucideGlyph::Pencil);
            painter.save();
            painter.translate(12.4, 12.4);
            painter.scale(0.46, 0.46);
            // The under-stroke has to be the surface the icon sits on, or the
            // pencil's crossing point shows the floppy's edge through it.
            painter.setPen(QPen(uiColors().barSurface, 4.0, Qt::SolidLine, Qt::RoundCap,
                                Qt::RoundJoin));
            painter.drawPath(pencil);
            painter.setPen(QPen(ink, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            painter.drawPath(pencil);
            painter.restore();
            break;
        }
        case CommandIcon::Undo:
            painter.drawPath(wb::lucidePath(wb::LucideGlyph::Undo));
            break;
        case CommandIcon::Redo:
            painter.drawPath(wb::lucidePath(wb::LucideGlyph::Redo));
            break;
        case CommandIcon::ZoomExtents:
            painter.drawPath(wb::lucidePath(wb::LucideGlyph::Scan));
            break;
        case CommandIcon::Xray:
            painter.drawPath(wb::lucidePath(wb::LucideGlyph::Glasses));
            break;
        case CommandIcon::PositionCamera:
            painter.drawPath(wb::lucidePath(wb::LucideGlyph::Camera));
            break;
        case CommandIcon::LookAround:
            painter.drawPath(wb::lucidePath(wb::LucideGlyph::Eye));
            break;
        case CommandIcon::Orbit:
            painter.drawPath(wb::lucidePath(wb::LucideGlyph::Orbit));
            break;
        case CommandIcon::Walk:
            painter.drawPath(wb::lucidePath(wb::LucideGlyph::PersonStanding));
            break;
    }

    painter.end();
    return QIcon(pixmap);
}

/// The card the tools sit on. It paints its own rounded surface instead of
/// relying on a style-sheet background, so the container is visible against the
/// viewport's light grey whatever the platform style does with translucent
/// children.
class ToolPalette : public QFrame {
public:
    explicit ToolPalette(QWidget* parent) : QFrame(parent)
    {
        setAttribute(Qt::WA_StyledBackground, false);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setSurfaceTranslucency(kDefaultChromeTranslucency);
    }

    /// How much of the canvas shows through the card, as a percentage:
    /// 0 paints it solid. The command bar takes the same number from the same
    /// preference, so the two bars never disagree.
    void setSurfaceTranslucency(int percent)
    {
        const int transparency = std::clamp(percent, 0, 100);
        surfaceAlpha_ = 255 - (255 * transparency + 50) / 100;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        QPainterPath surface;
        surface.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6.0, 6.0);

        // Mostly opaque, so the tools stay readable as a panel, with as much of
        // the grid showing through as the preference asks for. The border keeps
        // an edge in a flat theme.
        const UiColors& colors = uiColors();
        painter.fillPath(surface, QColor(colors.surface.red(), colors.surface.green(),
                                         colors.surface.blue(), surfaceAlpha_));
        painter.setPen(QPen(colors.muted, 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(surface);
    }

private:
    int surfaceAlpha_ = 255;
};

/// The floating palette's buttons, reapplied when the interface theme changes.
QString toolPaletteStyleSheet()
{
    return themedStyleSheet(QStringLiteral("QToolButton {"
                                          "  border: none;"
                                          "  border-radius: 5px;"
                                          "  background: transparent;"
                                          "}"
                                          "QToolButton:hover { background: @hoverStrong; }"
                                          "QToolButton:checked { background: @selected; "
                                          "border: 2px solid @accent; }"
                                          "QToolButton:checked:hover { background: @selected; }"
                                          "QWidget#moreToolsPalette QLabel#moreToolsTitle {"
                                          "  color: @ink; font-size: 13px; font-weight: 600;"
                                          "}"
                                          "QWidget#moreToolsPalette QFrame#moreToolsDivider {"
                                          "  border: none; background: @softBorder;"
                                          "}"
                                          "QWidget#moreToolsPalette QToolButton {"
                                          "  color: @ink; text-align: left; padding: 4px 8px;"
                                          "  border: 1px solid transparent; border-radius: 7px;"
                                          "}"
                                          "QWidget#moreToolsPalette QToolButton:hover {"
                                          "  background: @hover;"
                                          "}"
                                          "QWidget#moreToolsPalette QToolButton:checked {"
                                          "  background: @selected; border: 1px solid @accent;"
                                          "}"
                                          "QWidget#moreToolsPalette QToolButton:checked:hover {"
                                          "  background: @selected;"
                                          "}"));
}

/// The refusal colour in the status bar. The dark theme carries a lighter red for
/// it, because a dark red cannot be read on a dark bar.
QString alertStyleSheet()
{
    return QStringLiteral("color: %1; font-weight: 600; padding-left: 8px;")
        .arg(uiColors().warning.name());
}

/// The palette's own name for a material, translated. Every colour shares one
/// name: the swatch is its identity, and its hex would not help anyone.
QString materialName(const wb::Material& material)
{
    if (material.kind == wb::Material::Kind::Color)
        return QCoreApplication::translate("MainWindow", "Colour");
    if (material.kind == wb::Material::Kind::Finish) {
        switch (material.finish) {
        case wb::FaceFinish::Oak:
            return QCoreApplication::translate("MainWindow", "Oak");
        case wb::FaceFinish::Walnut:
            return QCoreApplication::translate("MainWindow", "Walnut");
        case wb::FaceFinish::Pine:
            return QCoreApplication::translate("MainWindow", "Pine");
        case wb::FaceFinish::Mahogany:
            return QCoreApplication::translate("MainWindow", "Mahogany");
        case wb::FaceFinish::Brick:
            return QCoreApplication::translate("MainWindow", "Brick");
        case wb::FaceFinish::Concrete:
            return QCoreApplication::translate("MainWindow", "Concrete");
        case wb::FaceFinish::Checker:
            return QCoreApplication::translate("MainWindow", "Checker");
        case wb::FaceFinish::Stripes:
            return QCoreApplication::translate("MainWindow", "Stripes");
        case wb::FaceFinish::Herringbone:
            return QCoreApplication::translate("MainWindow", "Herringbone");
        case wb::FaceFinish::Plain: break;
        }
    }
    return QCoreApplication::translate("MainWindow", "Plain");
}

}  // namespace

QSize MainWindow::firstWindowSize(const QSize& available)
{
    constexpr int kPreferredWidth = 1280;
    constexpr int kPreferredHeight = 800;
    if (!available.isValid()) return QSize(kPreferredWidth, kPreferredHeight);
    return QSize(qMin(kPreferredWidth, available.width()),
                 qMin(kPreferredHeight, available.height()));
}

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(tr("Workbench 3D"));

    // The status bar and its two labels come first: loading the preferences
    // below sets the display toggles, and their handlers report the new state,
    // so a message can arrive before the rest of the window exists.
    modeLabel_ = new QLabel(this);
    modeLabel_->setObjectName(QStringLiteral("modeLabel"));
    statusBar()->addPermanentWidget(modeLabel_);

    // Refusals go here rather than through showMessage: QStatusBar paints a
    // temporary message in its own foreground colour, and recolouring the bar
    // would recolour the face count beside it too.
    alertLabel_ = new QLabel(this);
    alertLabel_->setStyleSheet(alertStyleSheet());
    alertLabel_->hide();
    statusBar()->addWidget(alertLabel_, 0);

    controller_ = std::make_unique<wb::DocumentController>();
    viewport_ = new Viewport(*controller_);
    saveToast_ = new QFrame(viewport_);
    saveToast_->setObjectName(QStringLiteral("saveToast"));
    saveToast_->setAttribute(Qt::WA_StyledBackground, true);
    saveToast_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    saveToast_->setStyleSheet(QStringLiteral(
        "QFrame#saveToast { background: #eaf6ee; border: 1px solid #9bc9a7;"
        " border-radius: 8px; }"
        "QLabel { color: #267344; font-weight: 600; background: transparent; border: none; }"));
    saveToastIcon_ = new QLabel(saveToast_);
    saveToastIcon_->setFixedSize(20, 20);
    QPixmap saveCheckPixmap(40, 40);
    saveCheckPixmap.setDevicePixelRatio(2.0);
    saveCheckPixmap.fill(Qt::transparent);
    {
        QPainter painter(&saveCheckPixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(QPen(QColor(38, 132, 76), 2.0, Qt::SolidLine, Qt::RoundCap,
                            Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(wb::lucidePath(wb::LucideGlyph::SaveCheck));
    }
    saveToastIcon_->setPixmap(saveCheckPixmap);
    saveToastText_ = new QLabel(saveToast_);
    saveToastText_->setObjectName(QStringLiteral("saveToastText"));
    saveToastText_->setMaximumWidth(360);
    auto* toastLayout = new QHBoxLayout(saveToast_);
    toastLayout->setContentsMargins(10, 6, 12, 6);
    toastLayout->setSpacing(7);
    toastLayout->addWidget(saveToastIcon_);
    toastLayout->addWidget(saveToastText_);
    saveToast_->hide();
    saveToastTimer_ = new QTimer(this);
    saveToastTimer_->setSingleShot(true);
    connect(saveToastTimer_, &QTimer::timeout, saveToast_, &QWidget::hide);

    createActions();
    createMenus();
    loadPreferences();
    createMainToolBar();
    createToolBar();
    createToolActions();
    createBottomBar();
    createSidePanels();
    layoutSidePanels();

    autoSaveTimer_ = new QTimer(this);
    connect(autoSaveTimer_, &QTimer::timeout, this, &MainWindow::autoSave);
    applyAutoSaveInterval();

#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
    // Following the system means following it while the window is open: the
    // platform says when its scheme changed, and the theme is chosen again.
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, [this] {
        if (themeModeOf(themeChoice_) == ThemeMode::System) applyInterfaceTheme();
    });
#endif

    refreshStatus();

    connect(viewport_, &Viewport::viewChanged, this, &MainWindow::refreshStatus);
    connect(viewport_, &Viewport::frameRateChanged, this, [this](double fps) {
        if (!fpsLabel_) return;
        fpsLabel_->setText(tr("%1 FPS").arg(qRound(fps)));
        if (fpsIdleTimer_) fpsIdleTimer_->start(1500);
    });
    connect(viewport_, &Viewport::documentChanged, this, &MainWindow::refreshStatus);
    connect(viewport_, &Viewport::documentChanged, this, &MainWindow::updateWindowTitle);
    connect(viewport_, &Viewport::documentChanged, this, &MainWindow::refreshProperties);
    connect(viewport_, &Viewport::selectionChanged, this, &MainWindow::refreshProperties);
    connect(viewport_, &Viewport::propertiesRequested, this, [this] {
        setPropertiesVisible(true);
    });
    connect(viewport_, &Viewport::makeGroupRequested, this, &MainWindow::makeGroup);
    // Queued: the request comes from a context-menu action, and the name dialog
    // must not open while that menu is still running its own event loop. That
    // is the one path that took the dialog out of a nested loop, and it is where
    // creating a component from the context menu could take the window down.
    connect(viewport_, &Viewport::makeComponentRequested, this, &MainWindow::makeComponent,
            Qt::QueuedConnection);
    connect(viewport_, &Viewport::collectionsRequested, this, [this] {
        setCollectionsVisible(true);
    });
    connect(viewport_, &Viewport::emptyContextMenuRequested, this,
            &MainWindow::showQuickToolsMenu);
    savedRevision_ = controller_->document().revision();
    updateWindowTitle();
    refreshProperties();
    connect(viewport_, &Viewport::toolStatusChanged, this,
            [this](const QString& status, bool alert) { showStatusMessage(status, 0, alert); });
    // Only the label box takes the letters: with the Text tool selected but no
    // box open, the tool keys switch tools like they do anywhere else.
    connect(viewport_, &Viewport::textEntryChanged, this,
            [this](bool open) { setToolShortcutsSuspended(shortcutActions_, open); });

    // SketchUp's value control box: typing over the canvas goes into the
    // measurements box without clicking it first.
    connect(viewport_, &Viewport::measurementKeyPressed, this,
            &MainWindow::onMeasurementTyped);
    connect(viewport_, &Viewport::measurementBackspacePressed, this,
            &MainWindow::onMeasurementBackspace);
    connect(viewport_, &Viewport::measurementEnterPressed, this,
            &MainWindow::onMeasurementsEntered);

    // Every new tool action starts with an empty box.
    connect(viewport_, &Viewport::measurementReset, this, [this] {
        if (measurements_) measurements_->clear();
    });
    connect(viewport_, &Viewport::measurementHintChanged, this, [this](const QString& hint) {
        if (measurements_ && measurements_->text().isEmpty())
            measurements_->setPlaceholderText(hint);
    });

    // Deferred: a modal dialog must not open from inside initializeGL.
    connect(viewport_, &Viewport::initializationFailed, this, [this](const QString& reason) {
        QTimer::singleShot(0, this, [this, reason] {
            QMessageBox::critical(this, tr("Workbench 3D"),
                                  tr("The 3D viewport could not start.\n\n%1\n\n"
                                     "Update your graphics driver, or run on a machine with "
                                     "OpenGL 3.3 support.")
                                      .arg(reason));
        });
    });
}

void MainWindow::createActions()
{
    newAct_ = new QAction(tr("&New"), this);
    newAct_->setShortcut(QKeySequence::New);
    newAct_->setStatusTip(tr("Start an empty document."));
    connect(newAct_, &QAction::triggered, this, &MainWindow::newDocument);

    openAct_ = new QAction(tr("&Open…"), this);
    openAct_->setShortcut(QKeySequence::Open);
    openAct_->setStatusTip(tr("Open a Workbench 3D document or a SketchUp model."));
    connect(openAct_, &QAction::triggered, this, &MainWindow::openDocument);

    saveAct_ = new QAction(tr("&Save"), this);
    saveAct_->setShortcut(QKeySequence::Save);
    saveAct_->setIcon(commandIcon(CommandIcon::Save));
    saveAct_->setStatusTip(tr("Save the document."));
    connect(saveAct_, &QAction::triggered, this, &MainWindow::saveDocument);

    // Save As is an action of its own rather than a menu-only entry, so the
    // tool bar can show it beside Save.
    saveAsAct_ = new QAction(tr("Save &As…"), this);
    saveAsAct_->setShortcut(QKeySequence::SaveAs);
    saveAsAct_->setIcon(commandIcon(CommandIcon::SaveAs));
    saveAsAct_->setStatusTip(tr("Save the document under a new name."));
    connect(saveAsAct_, &QAction::triggered, this, &MainWindow::saveDocumentAs);

    exportAct_ = new QAction(tr("E&xport…"), this);
    exportAct_->setStatusTip(tr("Write the model out as STL, OBJ or SketchUp."));
    connect(exportAct_, &QAction::triggered, this, &MainWindow::exportGeometry);

    outlineAct_ = new QAction(tr("Export &2D Outline…"), this);
    outlineAct_->setStatusTip(
        tr("Write the selected face or flat part as an SVG or DXF 2D outline."));
    connect(outlineAct_, &QAction::triggered, this, &MainWindow::exportOutline);

    partsPdfAct_ = new QAction(tr("Export &Parts PDF…"), this);
    partsPdfAct_->setStatusTip(
        tr("Write a parts document PDF with views and an exploded diagram."));
    connect(partsPdfAct_, &QAction::triggered, this, &MainWindow::exportPartsDocument);

    sheetReportAct_ = new QAction(tr("Export &Sheet Report…"), this);
    sheetReportAct_->setStatusTip(
        tr("Write a sheet-goods nesting report as CSV for the board parts."));
    connect(sheetReportAct_, &QAction::triggered, this, &MainWindow::exportSheetReport);

    layoutAct_ = new QAction(tr("Layouts…"), this);
    layoutAct_->setStatusTip(
        tr("Open the sheet layout and linear stock tabs for cut pieces and project parts."));
    connect(layoutAct_, &QAction::triggered, this, &MainWindow::openLayout);

    exitAct_ = new QAction(tr("E&xit"), this);
    exitAct_->setShortcut(QKeySequence::Quit);
    connect(exitAct_, &QAction::triggered, this, &QWidget::close);

    perspectiveAct_ = new QAction(tr("&Perspective"), this);
    perspectiveAct_->setCheckable(true);
    perspectiveAct_->setChecked(true);
    connect(perspectiveAct_, &QAction::triggered, this, [this] { setProjection(false); });

    parallelAct_ = new QAction(tr("Pa&rallel"), this);
    parallelAct_->setCheckable(true);
    connect(parallelAct_, &QAction::triggered, this, [this] { setProjection(true); });

    auto* projectionGroup = new QActionGroup(this);
    projectionGroup->addAction(perspectiveAct_);
    projectionGroup->addAction(parallelAct_);

    zoomExtentsAct_ = new QAction(tr("Zoom E&xtents"), this);
    zoomExtentsAct_->setShortcut(QKeySequence(tr("Ctrl+Shift+E")));
    zoomExtentsAct_->setIcon(commandIcon(CommandIcon::ZoomExtents));
    connect(zoomExtentsAct_, &QAction::triggered, this, &MainWindow::zoomExtents);

    resetViewAct_ = new QAction(tr("&Reset View"), this);
    resetViewAct_->setShortcut(QKeySequence(tr("Ctrl+0")));
    connect(resetViewAct_, &QAction::triggered, this, &MainWindow::resetView);

    // Navigation modes are not drawing tools: each leaves the active tool in
    // place and is a toggle whose button stays pressed while the mode is armed.
    // Position Camera is one shot; Look Around, Orbit and Walk stay armed
    // between drags. Pressing the button again, Escape, a right-click or a tool
    // change ends the mode and the viewport unchecks the button.
    positionCameraAct_ = new QAction(tr("Position Camera"), this);
    positionCameraAct_->setObjectName(QStringLiteral("positionCameraAction"));
    positionCameraAct_->setCheckable(true);
    positionCameraAct_->setShortcut(QKeySequence(tr("Ctrl+Shift+C")));
    positionCameraAct_->setToolTip(
        tr("%1 (%2)").arg(tr("Position Camera"), positionCameraAct_->shortcut().toString()));
    positionCameraAct_->setIcon(commandIcon(CommandIcon::PositionCamera));
    positionCameraAct_->setStatusTip(
        tr("Click a point to stand the camera there, looking at the orbit centre."));
    connect(positionCameraAct_, &QAction::triggered, this, [this] {
        if (viewport_->positioningCamera())
            viewport_->cancelCameraTool();
        else
            viewport_->beginPositionCamera();
    });

    lookAroundAct_ = new QAction(tr("Look Around"), this);
    lookAroundAct_->setObjectName(QStringLiteral("lookAroundAction"));
    lookAroundAct_->setCheckable(true);
    lookAroundAct_->setShortcut(QKeySequence(tr("Ctrl+Shift+L")));
    lookAroundAct_->setToolTip(
        tr("%1 (%2)").arg(tr("Look Around"), lookAroundAct_->shortcut().toString()));
    lookAroundAct_->setIcon(commandIcon(CommandIcon::LookAround));
    lookAroundAct_->setStatusTip(tr("Drag to turn the view from where the camera stands."));
    connect(lookAroundAct_, &QAction::triggered, this, [this] {
        if (viewport_->lookingAround())
            viewport_->cancelCameraTool();
        else
            viewport_->beginLookAround();
    });

    orbitAct_ = new QAction(tr("Orbit"), this);
    orbitAct_->setObjectName(QStringLiteral("orbitAction"));
    orbitAct_->setCheckable(true);
    orbitAct_->setShortcut(QKeySequence(tr("Ctrl+Shift+O")));
    orbitAct_->setToolTip(
        tr("%1 (%2)").arg(tr("Orbit"), orbitAct_->shortcut().toString()));
    orbitAct_->setIcon(commandIcon(CommandIcon::Orbit));
    orbitAct_->setStatusTip(tr("Drag to turn the view around its centre."));
    connect(orbitAct_, &QAction::triggered, this, [this] {
        if (viewport_->orbitingTool())
            viewport_->cancelCameraTool();
        else
            viewport_->beginOrbit();
    });

    walkAct_ = new QAction(tr("Walk"), this);
    walkAct_->setObjectName(QStringLiteral("walkAction"));
    walkAct_->setCheckable(true);
    walkAct_->setShortcut(QKeySequence(tr("Ctrl+Shift+W")));
    walkAct_->setToolTip(tr("%1 (%2)").arg(tr("Walk"), walkAct_->shortcut().toString()));
    walkAct_->setIcon(commandIcon(CommandIcon::Walk));
    walkAct_->setStatusTip(
        tr("Walk through the model; Ctrl runs, Shift moves up and down, Alt ignores collision."));
    connect(walkAct_, &QAction::triggered, this, [this] {
        if (viewport_->walking())
            viewport_->cancelCameraTool();
        else
            viewport_->beginWalk();
    });

    connect(viewport_, &Viewport::cameraModeChanged, this, [this] {
        if (positionCameraAct_) positionCameraAct_->setChecked(viewport_->positioningCamera());
        if (lookAroundAct_) lookAroundAct_->setChecked(viewport_->lookingAround());
        if (orbitAct_) orbitAct_->setChecked(viewport_->orbitingTool());
        if (walkAct_) walkAct_->setChecked(viewport_->walking());
        // A camera mode suspends the drawing tool. Leaving the palette's last
        // tool checked says the tool is still running, so stand it down until
        // the mode ends and then restore the tool that is still selected.
        syncToolPaletteWithCameraMode();
        refreshStatus();
    });

    propertiesAct_ = new QAction(tr("&Properties"), this);
    propertiesAct_->setCheckable(true);
    propertiesAct_->setChecked(true);
    propertiesAct_->setStatusTip(tr("Show the selected object's properties."));
    connect(propertiesAct_, &QAction::toggled, this, &MainWindow::setPropertiesVisible);

    collectionsAct_ = new QAction(tr("G&roups & Components"), this);
    collectionsAct_->setCheckable(true);
    collectionsAct_->setChecked(false);
    collectionsAct_->setStatusTip(tr("Show the document's groups and components."));
    connect(collectionsAct_, &QAction::toggled, this, &MainWindow::setCollectionsVisible);

    finishAct_ = new QAction(tr("&Materials"), this);
    finishAct_->setCheckable(true);
    finishAct_->setChecked(false);
    finishAct_->setStatusTip(tr("Show the materials panel for the selected faces."));
    connect(finishAct_, &QAction::toggled, this, &MainWindow::setFinishVisible);

    jointsAct_ = new QAction(tr("&Joints"), this);
    jointsAct_->setCheckable(true);
    jointsAct_->setChecked(false);
    jointsAct_->setStatusTip(tr("Show the joint presets for the Joint tool."));
    connect(jointsAct_, &QAction::toggled, this, &MainWindow::setJointsVisible);

    boardsAct_ = new QAction(tr("&Boards"), this);
    boardsAct_->setCheckable(true);
    boardsAct_->setChecked(false);
    boardsAct_->setStatusTip(tr("Show the board stock sizes for the Board tool."));
    connect(boardsAct_, &QAction::toggled, this, &MainWindow::setBoardsVisible);

    routerAct_ = new QAction(tr("&Router"), this);
    routerAct_->setCheckable(true);
    routerAct_->setChecked(false);
    routerAct_->setStatusTip(tr("Show the router bits for the Router tool."));
    connect(routerAct_, &QAction::toggled, this, &MainWindow::setRouterVisible);

    scenesAct_ = new QAction(tr("&Scenes"), this);
    scenesAct_->setCheckable(true);
    scenesAct_->setChecked(false);
    scenesAct_->setStatusTip(tr("Show the document's saved camera views."));
    connect(scenesAct_, &QAction::toggled, this, &MainWindow::setScenesVisible);

    // One key for the whole right-hand column: it hides the card that is open
    // and brings that same card back, rather than opening a particular one.
    sidePanelsAct_ = new QAction(tr("&Side Panels"), this);
    sidePanelsAct_->setShortcut(QKeySequence(tr("Ctrl+Shift+P")));
    sidePanelsAct_->setStatusTip(tr("Show or hide the side panels."));
    connect(sidePanelsAct_, &QAction::triggered, this, &MainWindow::toggleSidePanels);

    // Copy and paste act on geometry, but the keys are held at the widget, not
    // the window: the measurements box is a child of the viewport, and Ctrl+C
    // there must copy its text, not the selected faces.
    copyAct_ = new QAction(tr("&Copy"), this);
    copyAct_->setShortcut(QKeySequence::Copy);
    copyAct_->setShortcutContext(Qt::WidgetShortcut);
    copyAct_->setEnabled(false);
    copyAct_->setStatusTip(tr("Copy the selected faces or placements so they can be pasted."));
    connect(copyAct_, &QAction::triggered, this, [this] {
        if (controller_->document().copySelectionToClipboard() == 0) {
            showStatusMessage(tr("Select a face or placement to copy first."), 3000, true);
            return;
        }
        showStatusMessage(tr("Copied the selection."), 2000);
        updateEditActions();
    });
    viewport_->addAction(copyAct_);

    pasteAct_ = new QAction(tr("&Paste"), this);
    pasteAct_->setShortcut(QKeySequence::Paste);
    pasteAct_->setShortcutContext(Qt::WidgetShortcut);
    pasteAct_->setEnabled(false);
    pasteAct_->setStatusTip(tr("Paste the copied faces or placements as a new, selected copy."));
    connect(pasteAct_, &QAction::triggered, this, [this] {
        if (!viewport_->pasteClipboard()) {
            showStatusMessage(tr("Nothing to paste."), 3000, true);
            return;
        }
        showStatusMessage(tr("Pasted the copy."), 2000);
        updateEditActions();
    });
    viewport_->addAction(pasteAct_);

    toolGuideAct_ = new QAction(tr("Tool &Guide…"), this);
    toolGuideAct_->setObjectName(QStringLiteral("toolGuideAction"));
    toolGuideAct_->setShortcut(QKeySequence::HelpContents);
    toolGuideAct_->setStatusTip(
        tr("Show a card for each tool with an animated example and how to use it."));
    connect(toolGuideAct_, &QAction::triggered, this, &MainWindow::toolGuide);

    aboutAct_ = new QAction(tr("&About Workbench 3D"), this);
    connect(aboutAct_, &QAction::triggered, this, &MainWindow::about);
}

void MainWindow::createMenus()
{
    QMenu* fileMenu = menuBar()->addMenu(tr("&File"));
    fileMenu->addAction(newAct_);
    fileMenu->addAction(openAct_);
    fileMenu->addSeparator();
    fileMenu->addAction(saveAct_);
    fileMenu->addAction(saveAsAct_);
    fileMenu->addAction(exportAct_);
    fileMenu->addAction(outlineAct_);
    fileMenu->addAction(partsPdfAct_);
    fileMenu->addAction(sheetReportAct_);
    fileMenu->addAction(layoutAct_);
    fileMenu->addSeparator();
    fileMenu->addAction(exitAct_);

    QMenu* editMenu = menuBar()->addMenu(tr("&Edit"));
    undoAct_ = editMenu->addAction(tr("&Undo"));
    undoAct_->setShortcut(QKeySequence::Undo);
    undoAct_->setIcon(commandIcon(CommandIcon::Undo));
    undoAct_->setEnabled(false);
    connect(undoAct_, &QAction::triggered, this, [this] { viewport_->undo(); });

    redoAct_ = editMenu->addAction(tr("&Redo"));
    redoAct_->setShortcut(QKeySequence::Redo);
    redoAct_->setIcon(commandIcon(CommandIcon::Redo));
    redoAct_->setEnabled(false);
    connect(redoAct_, &QAction::triggered, this, [this] { viewport_->redo(); });

    editMenu->addSeparator();
    editMenu->addAction(copyAct_);
    editMenu->addAction(pasteAct_);

    editMenu->addSeparator();
    auto* groupAct = editMenu->addAction(tr("Make &Group"));
    groupAct->setShortcut(QKeySequence(tr("Ctrl+G")));
    groupAct->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(groupAct, &QAction::triggered, this, &MainWindow::makeGroup);
    viewport_->addAction(groupAct);

    auto* deleteAct = editMenu->addAction(tr("&Delete"));
    deleteAct->setShortcut(QKeySequence(QKeySequence::Delete));
    deleteAct->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(deleteAct, &QAction::triggered, this, [this] {
        if (!viewport_->deleteSelection()) {
            showStatusMessage(tr("Select something to delete first."), 3000, true);
            return;
        }
        showStatusMessage(tr("Deleted the selection."), 2000);
    });
    viewport_->addAction(deleteAct);

    auto* ungroupAct = editMenu->addAction(tr("&Ungroup"));
    ungroupAct->setShortcut(QKeySequence(tr("Ctrl+Shift+G")));
    ungroupAct->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    connect(ungroupAct, &QAction::triggered, this, [this] {
        wb::Document& document = controller_->document();
        const std::vector<int>& faces = document.selection().faces;
        if (faces.empty()) return;

        // Remove every group or component that contains a selected face.
        std::vector<int> groupIds;
        std::vector<int> componentIds;
        for (int face : faces) {
            const int id = document.mesh().faceId(face);
            for (const wb::Group& group : document.groups()) {
                if (std::find(group.faceIds.begin(), group.faceIds.end(), id) ==
                    group.faceIds.end())
                    continue;
                if (std::find(groupIds.begin(), groupIds.end(), group.id) == groupIds.end())
                    groupIds.push_back(group.id);
            }
            for (const wb::Component& component : document.components()) {
                if (std::find(component.faceIds.begin(), component.faceIds.end(), id) ==
                    component.faceIds.end())
                    continue;
                if (std::find(componentIds.begin(), componentIds.end(), component.id) ==
                    componentIds.end())
                    componentIds.push_back(component.id);
            }
        }
        for (int id : groupIds) document.removeGroup(id);
        for (int id : componentIds) document.removeComponent(id);
        viewport_->refreshView();
        updateWindowTitle();
        refreshProperties();
        const bool ungrouped = !groupIds.empty() || !componentIds.empty();
        showStatusMessage(ungrouped ? tr("Ungrouped.") : tr("Nothing to ungroup."), 3000,
                          !ungrouped);
    });
    viewport_->addAction(ungroupAct);

    editMenu->addAction(collectionsAct_);

    QMenu* viewMenu = menuBar()->addMenu(tr("&View"));
    viewMenu->addAction(perspectiveAct_);
    viewMenu->addAction(parallelAct_);
    viewMenu->addSeparator();
    viewMenu->addAction(zoomExtentsAct_);
    viewMenu->addAction(resetViewAct_);
    QAction* unhideAct = viewMenu->addAction(tr("Unhide All"));
    connect(unhideAct, &QAction::triggered, this, [this] {
        if (!controller_->document().unhideAll()) return;
        viewport_->refreshModel();
        refreshProperties();
        updateWindowTitle();
        showStatusMessage(tr("Showing all hidden placements."), 2000);
    });
    viewMenu->addSeparator();
    // Materials and Joints are tools on the command bar, and the cards open
    // with them; their panel toggles are not repeated here.
    viewMenu->addAction(sidePanelsAct_);
    viewMenu->addAction(propertiesAct_);
    viewMenu->addAction(collectionsAct_);
    viewMenu->addAction(scenesAct_);

    // Section plane: the half on the chosen side is not drawn, so a solid opens
    // up. Off by default; the bottom bar's slider appears with it.
    viewMenu->addSeparator();
    QMenu* sectionMenu = viewMenu->addMenu(tr("Section &Plane"));
    auto* sectionGroup = new QActionGroup(this);
    sectionGroup->setExclusive(true);
    const auto addSectionAction = [&](const QString& label, int axis) {
        QAction* action = sectionMenu->addAction(label);
        action->setCheckable(true);
        action->setChecked(axis == sectionAxis_);
        sectionGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, axis] { setSectionAxis(axis); });
        return action;
    };
    sectionOffAct_ = addSectionAction(tr("&Off"), -1);
    addSectionAction(tr("From &X"), 0);
    addSectionAction(tr("From &Y"), 1);
    addSectionAction(tr("From &Z"), 2);

    // The display toggles live on the Preferences Display page. X-ray is also
    // a command-bar button because it is a viewing mode people switch on and
    // off while working; it is the same action, so the toolbar, shortcut and
    // Preferences checkbox can never drift apart. Reference Lines and Cursor
    // Dot stay preferences-only. All three actions stay alive because the
    // window owns the state and the Preferences dialog reads and writes it.
    QMenu* settingsMenu = menuBar()->addMenu(tr("&Settings"));
    xrayAct_ = new QAction(tr("&X-Ray"), this);
    xrayAct_->setObjectName(QStringLiteral("xrayAction"));
    xrayAct_->setCheckable(true);
    xrayAct_->setShortcut(QKeySequence(tr("Ctrl+Shift+X")));
    xrayAct_->setIcon(commandIcon(CommandIcon::Xray));
    xrayAct_->setToolTip(tr("X-ray: draw faces as glass (Ctrl+Shift+X)"));
    xrayAct_->setStatusTip(
        tr("Draw faces as glass so every edge and corner of the model is visible."));
    addAction(xrayAct_);
    connect(xrayAct_, &QAction::toggled, this, [this](bool on) {
        viewport_->setXray(on);
        showStatusMessage(on ? tr("X-ray on") : tr("X-ray off"), 2000);
    });

    referenceLinesAct_ = new QAction(tr("&Reference Lines"), this);
    referenceLinesAct_->setCheckable(true);
    referenceLinesAct_->setChecked(false);
    referenceLinesAct_->setStatusTip(
        tr("Show dotted alignment lines while the line tool draws a segment."));
    connect(referenceLinesAct_, &QAction::toggled, this, [this](bool on) {
        viewport_->setReferenceLines(on);
        showStatusMessage(on ? tr("Reference lines on") : tr("Reference lines off"), 2000);
    });

    cursorDotAct_ = new QAction(tr("Cursor &Dot"), this);
    cursorDotAct_->setCheckable(true);
    cursorDotAct_->setChecked(false);
    cursorDotAct_->setStatusTip(
        tr("Put a small dot at the drawing cursor's hotspot for precise aiming."));
    connect(cursorDotAct_, &QAction::toggled, this, [this](bool on) {
        viewport_->setCursorDot(on);
        showStatusMessage(on ? tr("Cursor dot on") : tr("Cursor dot off"), 2000);
    });

    sketchyEdgesAct_ = new QAction(tr("Sketchy &Edges"), this);
    sketchyEdgesAct_->setCheckable(true);
    sketchyEdgesAct_->setChecked(false);
    sketchyEdgesAct_->setStatusTip(
        tr("Draw edges as slightly hand-wobbled strokes instead of straight lines."));
    connect(sketchyEdgesAct_, &QAction::toggled, this, [this](bool on) {
        viewport_->setSketchyEdges(on);
        showStatusMessage(on ? tr("Sketchy edges on") : tr("Sketchy edges off"), 2000);
    });
    settingsMenu->addAction(sketchyEdgesAct_);

    sunShadowsAct_ = new QAction(tr("Sun and &Shadows"), this);
    sunShadowsAct_->setCheckable(true);
    sunShadowsAct_->setChecked(false);
    sunShadowsAct_->setStatusTip(tr("Cast shadows from a directional sun across the model."));
    connect(sunShadowsAct_, &QAction::toggled, this, [this](bool on) {
        viewport_->setSunShadows(on);
        showStatusMessage(on ? tr("Sun and shadows on") : tr("Sun and shadows off"), 2000);
    });
    settingsMenu->addAction(sunShadowsAct_);

    hideRestAct_ = new QAction(tr("Hide &Rest of Model"), this);
    hideRestAct_->setCheckable(true);
    hideRestAct_->setChecked(false);
    hideRestAct_->setStatusTip(
        tr("While editing a component, show only its own geometry."));
    connect(hideRestAct_, &QAction::toggled, this, [this](bool on) {
        viewport_->setHideRestOfModel(on);
        showStatusMessage(on ? tr("Hide rest of model on") : tr("Hide rest of model off"),
                          2000);
    });
    settingsMenu->addAction(hideRestAct_);

    preferencesAct_ = settingsMenu->addAction(tr("&Preferences..."));
    preferencesAct_->setShortcut(QKeySequence::Preferences);
    preferencesAct_->setStatusTip(
        tr("Camera speed and display options, saved for the next session."));
    connect(preferencesAct_, &QAction::triggered, this, &MainWindow::editPreferences);

    QMenu* helpMenu = menuBar()->addMenu(tr("&Help"));
    helpMenu->addAction(toolGuideAct_);
    helpMenu->addSeparator();
    helpMenu->addAction(aboutAct_);
}

void MainWindow::applyAutoSaveInterval()
{
    // Called while the window is still being built, before the timer exists; the
    // constructor applies the loaded value once it does.
    if (!autoSaveTimer_) return;
    autoSaveTimer_->stop();
    if (!autoSaveEnabled_ || autoSaveMinutes_ <= 0) return;
    autoSaveTimer_->start(autoSaveMinutes_ * 60 * 1000);
}

QString MainWindow::recoveryDirectory() const
{
    // The environment override keeps tests (and portable runs) away from the
    // machine's real per-user data directory.
    const QByteArray override = qgetenv("WB_RECOVERY_DIR");
    if (!override.isEmpty()) return QString::fromLocal8Bit(override);
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
           QStringLiteral("/recovery");
}

std::vector<wb::RecoverySnapshot> MainWindow::recoverySnapshots() const
{
    return wb::findRecoverySnapshots(recoveryDirectory().toStdString());
}

bool MainWindow::restoreRecoverySnapshot(const wb::RecoverySnapshot& snapshot, QString* error)
{
    if (!viewport_) return false;
    std::string message;
    wb::Document restored;
    if (!wb::loadRecoverySnapshot(snapshot, restored, &message)) {
        if (error) *error = QString::fromStdString(message);
        return false;
    }
    setSectionAxis(-1);
    controller_->document() = std::move(restored);
    currentPath_ = QString::fromStdString(snapshot.originalPath);
    // Recovered work has not been saved by the user yet, so it opens modified:
    // the title keeps its star and Save writes it to the original path.
    savedRevision_ = 0;
    if (layoutWindow_) {
        layoutWindow_->setProjectPath(currentPath_);
        layoutWindow_->reloadProjectPieces();
    }
    viewport_->reloadDocument();
    updateWindowTitle();
    refreshProperties();
    if (!currentPath_.isEmpty()) noteRecentProject(currentPath_);
    wb::removeRecoverySnapshot(snapshot);
    autoSavedRevision_ = 0;
    return true;
}

void MainWindow::discardRecoverySnapshot(const wb::RecoverySnapshot& snapshot)
{
    wb::removeRecoverySnapshot(snapshot);
}

void MainWindow::offerRecovery()
{
    for (const wb::RecoverySnapshot& snapshot : recoverySnapshots()) {
        const QString name =
            snapshot.originalPath.empty()
                ? tr("Untitled")
                : QFileInfo(QString::fromStdString(snapshot.originalPath)).fileName();
        QMessageBox box(QMessageBox::Question, tr("Workbench 3D"),
                        tr("Workbench 3D found unsaved work for %1 from a previous session. "
                           "Restore it?")
                            .arg(name),
                        QMessageBox::NoButton, this);
        QAbstractButton* restore = box.addButton(tr("Restore"), QMessageBox::AcceptRole);
        box.addButton(tr("Discard"), QMessageBox::DestructiveRole);
        box.setDefaultButton(qobject_cast<QPushButton*>(restore));
        box.exec();
        if (box.clickedButton() == restore) {
            if (restoreRecoverySnapshot(snapshot))
                showStatusMessage(tr("Restored unsaved changes for %1").arg(name), 4000);
        } else if (box.clickedButton() != nullptr) {
            discardRecoverySnapshot(snapshot);
        } else {
            break;  // closed without choosing: keep the snapshot for next launch
        }
    }
}

void MainWindow::autoSave()
{
    // Off means off: a timeout that arrives after the switch was turned off, or a
    // slot called by hand, must not write.
    if (!autoSaveEnabled_ || viewport_ == nullptr) return;
    if (!isModified()) return;

    // Nothing changed since the last recovery copy: writing the same snapshot
    // again and showing the toast on every tick is noise. Remembering the
    // revision the snapshot was written at keeps the timer quiet until the
    // document changes again.
    const std::uint64_t revision = controller_->document().revision();
    if (revision == autoSavedRevision_) return;

    // The snapshot is a separate recovery file: the user's own document is only
    // ever replaced by an explicit Save or Save As. A failed write leaves the
    // document modified so the next tick tries again and a manual save still
    // reports it.
    std::string error;
    if (!wb::writeRecoverySnapshot(controller_->document(), recoveryDirectory().toStdString(),
                                   currentPath_.toStdString(), &error))
        return;
    autoSavedRevision_ = revision;
    if (autoSaveNotificationEnabled_)
        showSaveToast(
            tr("Auto-saved a recovery copy of %1")
                .arg(currentPath_.isEmpty() ? tr("Untitled")
                                            : QFileInfo(currentPath_).fileName()));
}

void MainWindow::applyChromeTranslucency()
{
    // One number, two surfaces. The command bar's background is in the
    // application stylesheet, so restyling the app is what changes it; the
    // palette paints its own card, so it takes the value directly.
    //
    if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance()))
        applyAppStyle(*app, themeChoice_, chromeTranslucency_);
    if (toolPalette_)
        static_cast<ToolPalette*>(toolPalette_)->setSurfaceTranslucency(chromeTranslucency_);
    if (moreToolsPalette_)
        static_cast<ToolPalette*>(moreToolsPalette_)->setSurfaceTranslucency(chromeTranslucency_);
}

void MainWindow::loadPreferences()
{
    QSettings settings;
    Camera& camera = viewport_->camera();
    camera.setOrbitDegreesPerPixel(
        settings
            .value(QStringLiteral("camera/orbitDegreesPerPixel"),
                   Camera::kDefaultOrbitDegreesPerPixel)
            .toDouble());
    camera.setPanSpeed(
        settings.value(QStringLiteral("camera/panSpeed"), Camera::kDefaultPanSpeed).toDouble());
    camera.setZoomSpeed(
        settings.value(QStringLiteral("camera/zoomSpeed"), Camera::kDefaultZoomSpeed).toDouble());
    camera.setInvertOrbit(settings.value(QStringLiteral("camera/invertOrbit"), false).toBool());
    camera.setInvertPan(settings.value(QStringLiteral("camera/invertPan"), false).toBool());
    camera.setInvertZoom(settings.value(QStringLiteral("camera/invertZoom"), false).toBool());

    // The project unit is a display choice like the camera speeds. It is read
    // here and applied once the bottom bar's unit list exists.
    const int storedUnit = settings.value(QStringLiteral("ui/unit"),
                                          static_cast<int>(wb::Unit::Millimeter))
                               .toInt();
    startupUnit_ = storedUnit >= 0 && storedUnit <= static_cast<int>(wb::Unit::Centimeter)
                       ? static_cast<wb::Unit>(storedUnit)
                       : wb::Unit::Millimeter;

    // Inch readouts and typed rounding follow one saved fraction choice. The
    // units layer is global and UI-free; this is where the saved choice reaches it.
    const int storedFraction = settings.value(QStringLiteral("input/inchFraction"), 16).toInt();
    wb::setInchFraction(storedFraction >= 0 && storedFraction <= 128 ? storedFraction : 16);

    // The display toggles keep their check state here, which is what the
    // Preferences dialog reads and what drives the viewport.
    xrayAct_->setChecked(settings.value(QStringLiteral("display/xray"), false).toBool());
    referenceLinesAct_->setChecked(
        settings.value(QStringLiteral("display/referenceLines"), false).toBool());
    cursorDotAct_->setChecked(
        settings.value(QStringLiteral("display/cursorDot"), false).toBool());
    sketchyEdgesAct_->setChecked(
        settings.value(QStringLiteral("display/sketchyEdges"), false).toBool());
    sunShadowsAct_->setChecked(
        settings.value(QStringLiteral("display/sunShadows"), false).toBool());
    hideRestAct_->setChecked(
        settings.value(QStringLiteral("display/hideRestOfModel"), false).toBool());
    viewport_->setPointerDevice(pointerDeviceFromKey(
        settings.value(QStringLiteral("input/pointerDevice"), QStringLiteral("mouse"))
            .toString()));
    viewport_->setSwipeAction(swipeActionFromKey(
        settings.value(QStringLiteral("input/swipeAction"), QStringLiteral("orbit")).toString()));
    viewport_->setLengthRounding(
        settings.value(QStringLiteral("input/lengthRounding"), false).toBool());
    viewport_->setStockLengthSnap(
        settings.value(QStringLiteral("input/stockSizeSnap"), false).toBool());
    viewport_->setBoardSnapping(
        settings.value(QStringLiteral("input/boardSnapping"), true).toBool());

    // The two face cues are a pair from the project palette; the inverted pair
    // is for anyone who cannot separate the bright cyan from the model's grey.
    viewport_->setMutedSelection(
        settings.value(QStringLiteral("display/mutedSelection"), false).toBool());

    // The interface language is only read here. main() installs the translation
    // before the widgets are built, so a change takes effect at the next start.
    language_ = settings.value(QStringLiteral("ui/language"), QStringLiteral("en")).toString();

    // The two translucent bars. Applied before the palette exists, which is
    // harmless: the command bar reads the application stylesheet, and the
    // palette takes the same number when it is built.
    chromeTranslucency_ =
        std::clamp(settings
                       .value(QStringLiteral("display/chromeTranslucency"),
                              kDefaultChromeTranslucency)
                       .toInt(),
                   0, 100);

    // The interface theme, the same setting main() read before the start window
    // was built. It lives here too because the shell is what changes it, draws it
    // and saves it.
    themeChoice_ = themeChoiceFromKey(settings
                                          .value(QStringLiteral("display/theme"),
                                                 themeKey(kDefaultThemeChoice))
                                          .toString());
    applyChromeTranslucency();
    applyCanvasTheme();

    // The switch, and one of the intervals the dialog offers or the shipped one:
    // a settings file carrying a number the control no longer lists still starts
    // on something it can show.
    autoSaveEnabled_ =
        settings.value(QStringLiteral("document/autoSaveEnabled"), true).toBool();
    autoSaveNotificationEnabled_ =
        settings.value(QStringLiteral("document/autoSaveNotification"), true).toBool();
    const int storedInterval = settings
                                   .value(QStringLiteral("document/autoSaveMinutes"),
                                          kDefaultAutoSaveMinutes)
                                   .toInt();
    autoSaveMinutes_ = kDefaultAutoSaveMinutes;
    for (const int minutes : kAutoSaveMinutes)
        if (minutes == storedInterval) autoSaveMinutes_ = minutes;
    applyAutoSaveInterval();

    // Tool keys: one setting per tool, by name. A tool with no saved key keeps
    // its built-in one, so an old settings file still gets a working palette.
    toolShortcuts_.clear();
    for (const ToolEntry& entry : kTools) {
        if (!entry.implemented) continue;
        const QString name = QString::fromUtf8(entry.name);
        toolShortcuts_.insert(
            name, settings
                      .value(QStringLiteral("shortcuts/") + name, QString::fromLatin1(entry.key))
                      .toString());
    }
}

void MainWindow::savePreferences() const
{
    const Camera& camera = viewport_->camera();
    QSettings settings;
    settings.setValue(QStringLiteral("camera/orbitDegreesPerPixel"),
                      camera.orbitDegreesPerPixel());
    settings.setValue(QStringLiteral("camera/panSpeed"), camera.panSpeed());
    settings.setValue(QStringLiteral("camera/zoomSpeed"), camera.zoomSpeed());
    settings.setValue(QStringLiteral("camera/invertOrbit"), camera.invertOrbit());
    settings.setValue(QStringLiteral("camera/invertPan"), camera.invertPan());
    settings.setValue(QStringLiteral("camera/invertZoom"), camera.invertZoom());
    settings.setValue(QStringLiteral("ui/unit"), static_cast<int>(viewport_->unit()));
    settings.setValue(QStringLiteral("display/xray"), xrayAct_->isChecked());
    settings.setValue(QStringLiteral("display/referenceLines"), referenceLinesAct_->isChecked());
    settings.setValue(QStringLiteral("display/cursorDot"), cursorDotAct_->isChecked());
    settings.setValue(QStringLiteral("display/sketchyEdges"), sketchyEdgesAct_->isChecked());
    settings.setValue(QStringLiteral("display/sunShadows"), sunShadowsAct_->isChecked());
    settings.setValue(QStringLiteral("display/hideRestOfModel"), hideRestAct_->isChecked());
    settings.setValue(QStringLiteral("display/mutedSelection"), viewport_->mutedSelection());
    settings.setValue(QStringLiteral("input/pointerDevice"),
                      pointerDeviceKey(viewport_->pointerDevice()));
    settings.setValue(QStringLiteral("input/swipeAction"), swipeActionKey(viewport_->swipeAction()));
    settings.setValue(QStringLiteral("input/lengthRounding"), viewport_->lengthRounding());
    settings.setValue(QStringLiteral("input/inchFraction"), wb::inchFraction());
    settings.setValue(QStringLiteral("input/stockSizeSnap"), viewport_->stockLengthSnap());
    settings.setValue(QStringLiteral("input/boardSnapping"), viewport_->boardSnapping());
    settings.setValue(QStringLiteral("display/chromeTranslucency"), chromeTranslucency_);
    settings.setValue(QStringLiteral("display/theme"), themeKey(themeChoice_));
    settings.setValue(QStringLiteral("document/autoSaveEnabled"), autoSaveEnabled_);
    settings.setValue(QStringLiteral("document/autoSaveMinutes"), autoSaveMinutes_);
    settings.setValue(QStringLiteral("document/autoSaveNotification"),
                      autoSaveNotificationEnabled_);
    settings.setValue(QStringLiteral("ui/language"), language_);

    for (const ToolEntry& entry : kTools) {
        if (!entry.implemented) continue;
        const QString name = QString::fromUtf8(entry.name);
        QAction* action = toolActions_.value(name, nullptr);
        if (!action) continue;
        settings.setValue(QStringLiteral("shortcuts/") + name,
                          action->shortcut().toString(QKeySequence::PortableText));
    }
}

QVector<QPair<QString, QString>> MainWindow::defaultToolShortcuts()
{
    QVector<QPair<QString, QString>> list;
    for (const ToolEntry& entry : kTools) {
        if (!entry.implemented) continue;
        list.append({QString::fromUtf8(entry.name), QString::fromLatin1(entry.key)});
    }
    return list;
}

QVector<QPair<QString, QString>> MainWindow::currentToolShortcuts() const
{
    QVector<QPair<QString, QString>> list;
    for (const ToolEntry& entry : kTools) {
        if (!entry.implemented) continue;
        const QString name = QString::fromUtf8(entry.name);
        QAction* action = toolActions_.value(name, nullptr);
        list.append({name, action ? action->shortcut().toString(QKeySequence::PortableText)
                                  : QString()});
    }
    return list;
}

void MainWindow::applyToolShortcuts(const QVector<QPair<QString, QString>>& shortcuts)
{
    for (const QPair<QString, QString>& entry : shortcuts) {
        QAction* action = toolActions_.value(entry.first, nullptr);
        if (!action) continue;

        const QKeySequence sequence(entry.second);
        action->setShortcut(sequence);
        action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        toolShortcuts_[entry.first] = entry.second;
        const QString toolText =
            QCoreApplication::translate("MainWindow", entry.first.toUtf8().constData());
        action->setToolTip(sequence.isEmpty()
                               ? toolText
                               : tr("%1 (%2)").arg(toolText, sequence.toString()));

        // A key that was cleared and set again has to be reachable from the
        // viewport, which is the only widget the tool keys are scoped to.
        if (!sequence.isEmpty() && !viewport_->actions().contains(action))
            viewport_->addAction(action);
    }
}

void MainWindow::setInterfaceTheme(ThemeChoice choice)
{
    themeChoice_ = choice;
    applyInterfaceTheme();
}

void MainWindow::applyInterfaceTheme()
{
    // One path for both ways the theme can change: a choice made in Preferences,
    // and the system's scheme moving while the choice is Follow the system. The
    // application sheet and palette are re-applied here; everything that wrote
    // its own stylesheet is asked to write it again; and the card that paints
    // itself is repainted.
    if (auto* app = qobject_cast<QApplication*>(QCoreApplication::instance()))
        applyAppStyle(*app, themeChoice_, chromeTranslucency_);
    applyCanvasTheme();

    if (toolPalette_) {
        toolPalette_->setStyleSheet(toolPaletteStyleSheet());
        toolPalette_->update();
    }
    if (moreToolsPalette_) {
        moreToolsPalette_->setStyleSheet(toolPaletteStyleSheet());
        moreToolsPalette_->update();
    }
    if (sidePalette_) {
        sidePalette_->setStyleSheet(toolPaletteStyleSheet());
        sidePalette_->update();
    }
    if (alertLabel_) alertLabel_->setStyleSheet(alertStyleSheet());
    if (propertiesPanel_) propertiesPanel_->restyle();
    if (collectionsPanel_) collectionsPanel_->restyle();
    if (layoutWindow_) layoutWindow_->restyle();
    if (scenesPanel_) scenesPanel_->restyle();
    if (finishPanel_) finishPanel_->restyle();
    if (jointsPanel_) jointsPanel_->restyle();
    if (boardsPanel_) boardsPanel_->restyle();
    if (routerPanel_) routerPanel_->restyle();
    refreshIcons();
}

void MainWindow::applyCanvasTheme()
{
    if (!viewport_) return;
    // The whole canvas palette follows the theme: a dark backdrop gets light
    // line work, so edges, guides and previews do not vanish into it. The
    // light set is the palette the canvas has always used.
    CanvasTheme theme;
    if (appTheme() == Theme::Dark) {
        theme.background = QColor(38, 46, 60);
        theme.looseEdge = glm::vec3(0.80f, 0.84f, 0.91f);
        theme.ink = glm::vec3(0.86f, 0.89f, 0.94f);
        theme.guide = glm::vec3(0.62f, 0.70f, 0.86f);
        theme.angleGuide = glm::vec3(0.52f, 0.62f, 0.80f);
    }
    viewport_->setCanvasTheme(theme);
}

void MainWindow::refreshIcons()
{
    // Every icon here is a pixmap painted when it was built, so a theme change
    // has to paint it again; the actions own them, and the buttons and menus show
    // whatever the action carries.
    if (saveAct_) saveAct_->setIcon(commandIcon(CommandIcon::Save));
    if (saveAsAct_) saveAsAct_->setIcon(commandIcon(CommandIcon::SaveAs));
    if (undoAct_) undoAct_->setIcon(commandIcon(CommandIcon::Undo));
    if (redoAct_) redoAct_->setIcon(commandIcon(CommandIcon::Redo));
    if (zoomExtentsAct_) zoomExtentsAct_->setIcon(commandIcon(CommandIcon::ZoomExtents));
    if (xrayAct_) xrayAct_->setIcon(commandIcon(CommandIcon::Xray));
    if (positionCameraAct_) positionCameraAct_->setIcon(commandIcon(CommandIcon::PositionCamera));
    if (lookAroundAct_) lookAroundAct_->setIcon(commandIcon(CommandIcon::LookAround));
    if (orbitAct_) orbitAct_->setIcon(commandIcon(CommandIcon::Orbit));
    if (walkAct_) walkAct_->setIcon(commandIcon(CommandIcon::Walk));
    if (propertiesAct_) propertiesAct_->setIcon(panelIcon(PanelIcon::Properties));
    if (collectionsAct_) collectionsAct_->setIcon(panelIcon(PanelIcon::Collections));
    if (scenesAct_) scenesAct_->setIcon(panelIcon(PanelIcon::Scenes));
    if (finishAct_) finishAct_->setIcon(panelIcon(PanelIcon::Finish));
    if (jointsAct_) jointsAct_->setIcon(panelIcon(PanelIcon::Joints));
    if (boardsAct_) boardsAct_->setIcon(panelIcon(PanelIcon::Boards));
    if (routerAct_) routerAct_->setIcon(panelIcon(PanelIcon::Router));

    for (const ToolEntry& entry : kTools) {
        QAction* action = toolActions_.value(QString::fromUtf8(entry.name), nullptr);
        if (action) action->setIcon(toolIcon(entry.kind));
    }
}

void MainWindow::editPreferences()
{
    const Camera& camera = viewport_->camera();
    PreferencesDialog::Settings current;
    current.orbitDegreesPerPixel = camera.orbitDegreesPerPixel();
    current.panSpeed = camera.panSpeed();
    current.zoomSpeed = camera.zoomSpeed();
    current.invertOrbit = camera.invertOrbit();
    current.invertPan = camera.invertPan();
    current.invertZoom = camera.invertZoom();
    current.xray = xrayAct_->isChecked();
    current.referenceLines = referenceLinesAct_->isChecked();
    current.cursorDot = cursorDotAct_->isChecked();
    current.mutedSelection = viewport_->mutedSelection();
    current.chromeTranslucency = chromeTranslucency_;
    current.theme = themeKey(themeChoice_);
    current.autoSaveEnabled = autoSaveEnabled_;
    current.autoSaveMinutes = autoSaveMinutes_;
    current.autoSaveNotification = autoSaveNotificationEnabled_;
    current.language = language_;
    current.pointer = pointerDeviceKey(viewport_->pointerDevice());
    current.swipe = swipeActionKey(viewport_->swipeAction());
    current.lengthRounding = viewport_->lengthRounding();
    current.inchFraction = wb::inchFraction();
    current.stockSizeSnap = viewport_->stockLengthSnap();
    current.boardSnapping = viewport_->boardSnapping();
    current.shortcuts = currentToolShortcuts();
    current.defaultShortcuts = defaultToolShortcuts();

    PreferencesDialog dialog(current, this);
    if (dialog.exec() != QDialog::Accepted) return;

    const PreferencesDialog::Settings chosen = dialog.settings();
    Camera& live = viewport_->camera();
    live.setOrbitDegreesPerPixel(chosen.orbitDegreesPerPixel);
    live.setPanSpeed(chosen.panSpeed);
    live.setZoomSpeed(chosen.zoomSpeed);
    live.setInvertOrbit(chosen.invertOrbit);
    live.setInvertPan(chosen.invertPan);
    live.setInvertZoom(chosen.invertZoom);

    // Going through the actions keeps the state Preferences reads next time in step.
    xrayAct_->setChecked(chosen.xray);
    referenceLinesAct_->setChecked(chosen.referenceLines);
    cursorDotAct_->setChecked(chosen.cursorDot);
    viewport_->setMutedSelection(chosen.mutedSelection);
    viewport_->setPointerDevice(pointerDeviceFromKey(chosen.pointer));
    viewport_->setSwipeAction(swipeActionFromKey(chosen.swipe));
    viewport_->setLengthRounding(chosen.lengthRounding);
    wb::setInchFraction(chosen.inchFraction);
    viewport_->setStockLengthSnap(chosen.stockSizeSnap);
    viewport_->setBoardSnapping(chosen.boardSnapping);
    // Unit-dependent readouts redraw with the chosen inch fraction.
    const wb::Unit formattedUnit = viewport_->unit();
    if (collectionsPanel_) collectionsPanel_->setUnit(formattedUnit);
    if (layoutWindow_) layoutWindow_->setUnit(formattedUnit);
    if (jointsPanel_) jointsPanel_->setUnit(formattedUnit);
    if (boardsPanel_) boardsPanel_->setUnit(formattedUnit);
    if (routerPanel_) routerPanel_->setUnit(formattedUnit);
    refreshStatus();
    refreshProperties();
    chromeTranslucency_ = chosen.chromeTranslucency;
    applyChromeTranslucency();
    autoSaveEnabled_ = chosen.autoSaveEnabled;
    autoSaveMinutes_ = chosen.autoSaveMinutes;
    autoSaveNotificationEnabled_ = chosen.autoSaveNotification;
    applyAutoSaveInterval();
    if (!autoSaveNotificationEnabled_) {
        saveToastTimer_->stop();
        saveToast_->hide();
    }
    applyToolShortcuts(chosen.shortcuts);

    const bool languageChanged = chosen.language != language_;
    language_ = chosen.language;

    // Unlike the language, a theme can be drawn again in place: every surface that
    // keeps its own stylesheet has a restyle for exactly this.
    const bool themeChanged = chosen.theme != themeKey(themeChoice_);
    if (themeChanged) setInterfaceTheme(themeChoiceFromKey(chosen.theme));

    savePreferences();
    showStatusMessage(tr("Preferences saved."), 2000);

    // Only the text built from here on would change, so the dialog does not
    // pretend the running window has switched languages: it says when.
    if (languageChanged) {
        QMessageBox::information(this, tr("Language"),
                                 tr("The interface language changes the next time Workbench 3D "
                                    "starts."));
    }
}

void MainWindow::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);

    // The floating panels are children of the viewport, so their geometry is
    // assigned by layoutSidePanels() rather than by the main window layout.
    // During construction the viewport is hidden and isVisible() is false for
    // its child panels; a resize is not guaranteed when the window first
    // appears (notably when Windows restores a saved maximized state). Run the
    // overlay layouts after the show event, when the final viewport geometry
    // and child visibility are available.
    QTimer::singleShot(0, this, [this] {
        layoutToolPalette();
        layoutSidePanels();
        layoutSaveToast();
    });

    // The canvas starts with the keyboard. The tool keys and the measurements
    // box are viewport-scoped shortcuts, so until the viewport has focus the
    // single-letter tool shortcuts do nothing and the first click is needed to
    // take the focus. Only the first show does this; later ones leave the focus
    // wherever the user left it.
    if (canvasFocused_) return;
    canvasFocused_ = true;
    viewport_->setFocus(Qt::OtherFocusReason);
}

void MainWindow::createMainToolBar()
{
    // Everything the window does in the course of working, on one bar under the
    // menu: the file and history commands, then every tool. Icons only — their
    // names are in the menus and the tooltips, and labels would make the bar
    // several times as wide. New and Open are left to the File menu: they are the
    // two that start over.
    QToolBar* bar = addToolBar(tr("Main"));
    bar->setObjectName(QStringLiteral("mainToolBar"));
    bar->setMovable(false);
    bar->setFloatable(false);
    bar->setIconSize(QSize(20, 20));
    bar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    bar->setFocusPolicy(Qt::NoFocus);
    mainToolBar_ = bar;

    bar->addAction(saveAct_);
    bar->addAction(saveAsAct_);
    bar->addSeparator();
    bar->addAction(undoAct_);
    bar->addAction(redoAct_);
    bar->addSeparator();
    bar->addAction(zoomExtentsAct_);
    bar->addAction(xrayAct_);
    bar->addSeparator();
    bar->addAction(positionCameraAct_);
    bar->addAction(lookAroundAct_);
    bar->addAction(orbitAct_);
    bar->addAction(walkAct_);
}

void MainWindow::createToolActions()
{
    // View sits with the camera modes on the command bar; Joint, Board and Paint
    // stay beside the document commands; the everyday tools remain on the
    // floating palette over the canvas.
    QToolBar* bar = mainToolBar_;
    if (!bar) return;

    QAction* toolSeparator = bar->addSeparator();
    auto* toolGroup = new QActionGroup(this);
    toolGroup->setExclusive(true);

    constexpr int kVisiblePaletteTools = 8;
    int paletteToolIndex = 0;
    for (const ToolEntry& entry : kTools) {
        const ToolKind kind = entry.kind;
        const QString toolName = QString::fromUtf8(entry.name);
        const QString toolText = QCoreApplication::translate("MainWindow", entry.name);
        auto* action = new QAction(toolText, this);
        action->setIcon(toolIcon(entry.kind));
        if (entry.implemented) {
            action->setCheckable(true);
            const QString key = toolShortcuts_.value(toolName, QString::fromLatin1(entry.key));
            action->setToolTip(key.isEmpty()
                                   ? toolText
                                   : tr("%1 (%2)").arg(toolText, QKeySequence(key).toString()));
            toolGroup->addAction(action);
            connect(action, &QAction::triggered, this, [this, kind] { activateTool(kind); });

            // Tool keys are viewport-scoped: a letter typed into the measurements
            // box ("250cm") must not switch tools. The sequences come from the
            // settings map, so Preferences can rebind them.
            if (!key.isEmpty()) {
                action->setShortcut(QKeySequence(key));
                action->setShortcutContext(Qt::WidgetWithChildrenShortcut);
                viewport_->addAction(action);
            }
            toolActions_.insert(toolName, action);
            shortcutActions_.append(action);
        } else {
            action->setEnabled(false);
            action->setToolTip(tr("%1 — planned for %2")
                                   .arg(QCoreApplication::translate("MainWindow", entry.name),
                                        QCoreApplication::translate("MainWindow", entry.milestone)));
        }
        if (kind == ToolKind::None || kind == ToolKind::Joint || kind == ToolKind::Board ||
            kind == ToolKind::Router || kind == ToolKind::Paint) {
            if (kind == ToolKind::None)
                bar->insertAction(toolSeparator, action);
            else
                bar->addAction(action);
            if (auto* button = qobject_cast<QToolButton*>(bar->widgetForAction(action))) {
                button->setFocusPolicy(Qt::NoFocus);
                button->setCursor(Qt::PointingHandCursor);
            }
        } else {
            if (paletteToolIndex < kVisiblePaletteTools) {
                auto* button = new QToolButton(toolPalette_);
                button->setDefaultAction(action);
                button->setToolButtonStyle(Qt::ToolButtonIconOnly);
                button->setIconSize(QSize(22, 22));
                button->setFixedSize(34, 34);
                button->setFocusPolicy(Qt::NoFocus);
                button->setCursor(Qt::PointingHandCursor);
                paletteLayout_->addWidget(button, paletteToolIndex, 0, Qt::AlignCenter);
                paletteButtons_.append(button);
                ++paletteToolIndex;
            } else {
                auto* button = new QToolButton(moreToolsPalette_);
                button->setDefaultAction(action);
                button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                button->setIconSize(QSize(20, 20));
                button->setMinimumHeight(34);
                button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                button->setFocusPolicy(Qt::NoFocus);
                button->setCursor(Qt::PointingHandCursor);
                moreToolsLayout_->addWidget(button);
                overflowToolActions_.append(action);
            }
        }
    }

    activeOverflowButton_ = new QToolButton(toolPalette_);
    activeOverflowButton_->setObjectName(QStringLiteral("activeOverflowToolButton"));
    activeOverflowButton_->setToolButtonStyle(Qt::ToolButtonIconOnly);
    activeOverflowButton_->setIconSize(QSize(22, 22));
    activeOverflowButton_->setFixedSize(34, 34);
    activeOverflowButton_->setFocusPolicy(Qt::NoFocus);
    activeOverflowButton_->setCursor(Qt::PointingHandCursor);
    if (!overflowToolActions_.isEmpty())
        activeOverflowButton_->setDefaultAction(overflowToolActions_.front());
    paletteLayout_->addWidget(activeOverflowButton_, paletteToolIndex, 0, Qt::AlignCenter);

    moreToolsButton_ = new QToolButton(toolPalette_);
    moreToolsButton_->setObjectName(QStringLiteral("moreToolsButton"));
    moreToolsButton_->setAccessibleName(tr("More tools"));
    moreToolsButton_->setToolTip(tr("More tools"));
    moreToolsButton_->setArrowType(Qt::DownArrow);
    moreToolsButton_->setFixedSize(34, 28);
    moreToolsButton_->setFocusPolicy(Qt::NoFocus);
    moreToolsButton_->setCursor(Qt::PointingHandCursor);
    moreToolsButton_->setCheckable(true);
    connect(moreToolsButton_, &QToolButton::toggled, this, [this](bool open) {
        moreToolsPalette_->setVisible(open);
        moreToolsButton_->setArrowType(open ? Qt::UpArrow : Qt::DownArrow);
        layoutToolPalette();
    });
    paletteLayout_->addWidget(moreToolsButton_, paletteToolIndex + 1, 0, Qt::AlignCenter);
    moreToolsLayout_->addStretch(1);
    // The window opens in View mode, not with Select checked over a viewport
    // that has no tool running; the command bar and the viewport must agree.
    syncToolPaletteWithCameraMode();
    updateActivePaletteTool(ToolKind::None);
    layoutToolPalette();
}

void MainWindow::createToolBar()
{
    toolPalette_ = new ToolPalette(viewport_);
    toolPalette_->setObjectName(QStringLiteral("toolPalette"));
    static_cast<ToolPalette*>(toolPalette_)->setSurfaceTranslucency(chromeTranslucency_);
    toolPalette_->setStyleSheet(toolPaletteStyleSheet());
    auto* shadow = new QGraphicsDropShadowEffect(toolPalette_);
    shadow->setBlurRadius(22);
    shadow->setOffset(0, 5);
    shadow->setColor(QColor(28, 38, 58, 80));
    toolPalette_->setGraphicsEffect(shadow);
    paletteLayout_ = new QGridLayout(toolPalette_);
    paletteLayout_->setContentsMargins(8, 12, 8, 12);
    paletteLayout_->setHorizontalSpacing(4);
    paletteLayout_->setVerticalSpacing(4);

    moreToolsPalette_ = new ToolPalette(viewport_);
    moreToolsPalette_->setObjectName(QStringLiteral("moreToolsPalette"));
    moreToolsPalette_->setFixedWidth(190);
    moreToolsPalette_->setStyleSheet(toolPaletteStyleSheet());
    static_cast<ToolPalette*>(moreToolsPalette_)->setSurfaceTranslucency(chromeTranslucency_);
    auto* moreShadow = new QGraphicsDropShadowEffect(moreToolsPalette_);
    moreShadow->setBlurRadius(22);
    moreShadow->setOffset(0, 5);
    moreShadow->setColor(QColor(28, 38, 58, 80));
    moreToolsPalette_->setGraphicsEffect(moreShadow);
    auto* moreLayout = new QVBoxLayout(moreToolsPalette_);
    moreLayout->setContentsMargins(12, 10, 12, 10);
    moreLayout->setSpacing(8);
    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel(tr("More tools"), moreToolsPalette_);
    title->setObjectName(QStringLiteral("moreToolsTitle"));
    auto* close = new QToolButton(moreToolsPalette_);
    close->setText(QStringLiteral("×"));
    close->setToolTip(tr("Close tools"));
    close->setAccessibleName(tr("Close tools"));
    close->setFixedSize(26, 26);
    close->setFocusPolicy(Qt::NoFocus);
    connect(close, &QToolButton::clicked, this, [this] {
        if (moreToolsButton_) moreToolsButton_->setChecked(false);
    });
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(close);
    moreLayout->addLayout(header);
    auto* separator = new QFrame(moreToolsPalette_);
    separator->setObjectName(QStringLiteral("moreToolsDivider"));
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Plain);
    separator->setFixedHeight(1);
    moreLayout->addWidget(separator);
    moreToolsScroll_ = new QScrollArea(moreToolsPalette_);
    moreToolsScroll_->setObjectName(QStringLiteral("moreToolsScroll"));
    moreToolsScroll_->setFrameShape(QFrame::NoFrame);
    moreToolsScroll_->setStyleSheet(QStringLiteral("background: transparent; border: none;"));
    moreToolsScroll_->viewport()->setStyleSheet(QStringLiteral("background: transparent;"));
    moreToolsScroll_->setWidgetResizable(true);
    moreToolsScroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* moreContents = new QWidget(moreToolsScroll_);
    moreContents->setStyleSheet(QStringLiteral("background: transparent;"));
    moreToolsLayout_ = new QVBoxLayout(moreContents);
    moreToolsLayout_->setContentsMargins(0, 0, 0, 0);
    moreToolsLayout_->setSpacing(4);
    moreToolsLayout_->setAlignment(Qt::AlignTop);
    moreToolsScroll_->setWidget(moreContents);
    moreLayout->addWidget(moreToolsScroll_);
    moreToolsPalette_->hide();
    viewport_->installEventFilter(this);
    layoutToolPalette();
}

void MainWindow::layoutToolPalette()
{
    if (!toolPalette_ || !viewport_ || viewport_->width() <= 0 || viewport_->height() <= 0 ||
        paletteButtons_.isEmpty()) return;
    constexpr int edge = 22;
    const QSize hint = toolPalette_->sizeHint();
    const int height = hint.height();
    int y = (viewport_->height() - height) / 2;
    if (y < 48 && viewport_->height() - height - edge >= 48) y = 48;
    y = std::max(edge, std::min(y, std::max(viewport_->height() - height - edge, edge)));
    toolPalette_->setGeometry(edge, y, hint.width(), height);
    toolPalette_->raise();
    if (moreToolsPalette_) {
        const int maxHeight = std::max(120, viewport_->height() - 2 * edge);
        moreToolsScroll_->setMaximumHeight(maxHeight - 20);
        moreToolsPalette_->adjustSize();
        const int moreHeight = std::min(moreToolsPalette_->sizeHint().height(), maxHeight);
        moreToolsPalette_->setGeometry(toolPalette_->geometry().right() + 10,
                                       toolPalette_->geometry().top(),
                                       moreToolsPalette_->sizeHint().width(), moreHeight);
        if (!moreToolsPalette_->isHidden()) moreToolsPalette_->raise();
    }
}

void MainWindow::syncToolPaletteWithCameraMode()
{
    const bool cameraMode = viewport_->positioningCamera() || viewport_->lookingAround() ||
                            viewport_->orbitingTool() || viewport_->walking();
    for (const ToolEntry& entry : kTools) {
        QAction* action = toolActions_.value(QString::fromUtf8(entry.name), nullptr);
        if (!action) continue;
        action->setChecked(!cameraMode && entry.kind == viewport_->tool());
    }
}

void MainWindow::updateActivePaletteTool(ToolKind tool)
{
    if (!activeOverflowButton_) return;
    // Only an overflow tool moves the slot: leaving it for a main-palette tool
    // or for camera mode keeps the last overflow tool where it is, so the user
    // can step back into it without hunting through More tools.
    QAction* chosen = nullptr;
    for (const ToolEntry& entry : kTools) {
        if (entry.kind != tool) continue;
        QAction* action = toolActions_.value(QString::fromUtf8(entry.name), nullptr);
        if (overflowToolActions_.contains(action))
            chosen = action;
        break;
    }
    if (!chosen) return;
    if (activeOverflowButton_->defaultAction() != chosen)
        activeOverflowButton_->setDefaultAction(chosen);
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == viewport_ && event->type() == QEvent::Resize) {
        layoutToolPalette();
        layoutSidePanels();
        layoutSaveToast();
    }
    if (watched == measurements_ && event->type() == QEvent::KeyPress) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            // Escape leaves the measurements box: clears typed numbers, drops
            // the live preview and gives the keyboard back to the canvas, so
            // tool shortcuts work without clicking outside first.
            measurements_->clear();
            viewport_->setFocus();
            key->accept();
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::showSaveToast(const QString& message)
{
    if (!saveToast_ || !saveToastText_) return;
    saveToastText_->setText(message);
    saveToast_->adjustSize();
    layoutSaveToast();
    saveToast_->show();
    saveToast_->raise();
    saveToastTimer_->start(5000);
}

void MainWindow::layoutSaveToast()
{
    if (!viewport_ || !saveToast_ || viewport_->width() <= 0) return;
    saveToast_->setMinimumWidth(0);
    saveToast_->setMaximumWidth(380);
    saveToast_->adjustSize();
    const int margin = 16;
    const int maxWidth = std::max(0, viewport_->width() - margin * 2);
    if (saveToast_->width() > maxWidth) saveToast_->setFixedWidth(maxWidth);
    saveToast_->move(std::max(margin, viewport_->width() - saveToast_->width() - margin),
                         margin);
}

void MainWindow::activateTool(ToolKind tool)
{
    measurements_->clear();

    // A tool with its own card brings that card up whenever it is chosen, so the
    // tool and its window cannot get out of step — including after the user
    // minimized the card while the tool stayed active.
    if (tool == ToolKind::Joint) setJointsVisible(true);
    else if (tool == ToolKind::Board) setBoardsVisible(true);
    else if (tool == ToolKind::Router) setRouterVisible(true);
    else if (tool == ToolKind::Paint) setFinishVisible(true);

    // The Paint tool always starts with the swatch shown as chosen, even if the
    // panel has not been opened since the last material was picked.
    if (tool == ToolKind::Paint) viewport_->setPaintMaterial(activeMaterial_);

    // A card shows the choice its own tool will use, so a tool that is not using
    // it must not leave a preset or a swatch looking chosen: leaving the Joint
    // tool or the Paint tool for Select left one button lit on the right. The
    // choice is remembered either way, so arming the tool again picks it up.
    if (jointsPanel_) {
        if (tool == ToolKind::Joint) {
            syncJointsPanel();
        } else {
            jointsPanel_->clearPreset();
            jointsPanel_->clearFamily();
        }
    }
    if (boardsPanel_) {
        if (tool == ToolKind::Board) {
            boardsPanel_->setPreset(viewport_->boardPreset());
            boardsPanel_->setLength(viewport_->boardLength());
        } else {
            boardsPanel_->clearPreset();
        }
    }
    if (routerPanel_) {
        if (tool == ToolKind::Router)
            routerPanel_->setBit(viewport_->routerBit());
        else
            routerPanel_->clearBit();
    }
    if (finishPanel_) {
        if (tool == ToolKind::Paint)
            finishPanel_->setActiveMaterial(finishPanel_->activeMaterial());
        else
            finishPanel_->clearActiveMaterial();
    }

    viewport_->setTool(tool);
    viewport_->setFocus();

    // A tool can be started from outside the palette — a materials swatch starts
    // Paint — and the palette still has to show which tool is running. The
    // actions are an exclusive group, so checking one clears the rest.
    syncToolPaletteWithCameraMode();
    updateActivePaletteTool(tool);
    if (moreToolsPalette_ && !moreToolsPalette_->isHidden()) {
        moreToolsPalette_->hide();
        moreToolsButton_->setChecked(false);
        moreToolsButton_->setArrowType(Qt::DownArrow);
    }

    // Leaving the Text tool gives back any keys a label box took away; while the
    // tool is merely selected they were never taken (textEntryChanged above).
    if (tool != ToolKind::Text) setToolShortcutsSuspended(shortcutActions_, false);
}

void MainWindow::createBottomBar()
{
    auto* bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("bottomBar"));
    bar->setAttribute(Qt::WA_StyledBackground, true);
    auto* layout = new QHBoxLayout(bar);
    layout->setContentsMargins(8, 4, 8, 4);
    layout->setSpacing(6);

    auto* unitsLabel = new QLabel(tr("Units:"), bar);

    units_ = new QComboBox(bar);
    styleComboBoxPopup(units_);
    units_->addItem(tr("Millimeters"), static_cast<int>(wb::Unit::Millimeter));
    units_->addItem(tr("Centimeters"), static_cast<int>(wb::Unit::Centimeter));
    units_->addItem(tr("Meters"), static_cast<int>(wb::Unit::Meter));
    units_->addItem(tr("Inches"), static_cast<int>(wb::Unit::Inch));
    const int startupIndex = units_->findData(static_cast<int>(startupUnit_));
    units_->setCurrentIndex(startupIndex >= 0 ? startupIndex : 0);
    units_->setToolTip(tr("Unit for typed lengths and readouts. Geometry is unchanged."));
    connect(units_, &QComboBox::currentIndexChanged, this, &MainWindow::onUnitsChanged);
    // The list was set before its signal was connected, so the unit the
    // settings asked for is applied here rather than from onUnitsChanged.
    viewport_->setUnit(startupUnit_);

    // The section plane's slider only appears while a plane is on. It sits at
    // the left, away from the measurements box, and the stretch keeps the units
    // and measurements where they have always been.
    sectionControls_ = new QWidget(bar);
    auto* sectionLayout = new QHBoxLayout(sectionControls_);
    sectionLayout->setContentsMargins(0, 0, 0, 0);
    sectionLayout->setSpacing(6);
    sectionLayout->addWidget(new QLabel(tr("Section:"), sectionControls_));
    sectionSlider_ = new QSlider(Qt::Horizontal, sectionControls_);
    sectionSlider_->setRange(0, 1000);
    sectionSlider_->setFixedWidth(140);
    sectionSlider_->setToolTip(tr("Move the section plane through the model."));
    connect(sectionSlider_, &QSlider::valueChanged, this, [this](int value) {
        if (sectionAxis_ < 0) return;
        const double t = static_cast<double>(value) / 1000.0;
        viewport_->setSectionPlane(sectionAxis_,
                                   sectionLow_ + (sectionHigh_ - sectionLow_) * t);
        updateSectionStrip();
    });
    sectionValue_ = new QLabel(sectionControls_);
    sectionValue_->setMinimumWidth(64);
    sectionLayout->addWidget(sectionSlider_);
    sectionLayout->addWidget(sectionValue_);
    sectionControls_->hide();

    auto* label = new QLabel(tr("Measurements:"), bar);

    measurements_ = new QLineEdit(bar);
    measurements_->setObjectName(QStringLiteral("measurementsBox"));
    measurements_->installEventFilter(this);
    measurements_->setFixedWidth(170);
    measurements_->setAlignment(Qt::AlignRight);
    measurements_->setPlaceholderText(tr("type 20,20"));
    measurements_->setToolTip(tr("Exact dimensions in %1, for example 20,20. You can type "
                                 "while drawing — no need to click here.")
                                  .arg(QString::fromLatin1(wb::unitName(startupUnit_)).toLower()));
    connect(measurements_, &QLineEdit::returnPressed, this,
            &MainWindow::onMeasurementsEntered);
    connect(measurements_, &QLineEdit::textChanged, this,
            &MainWindow::onMeasurementsEdited);

    layout->addWidget(sectionControls_);
    layout->addStretch(1);
    layout->addWidget(unitsLabel);
    layout->addWidget(units_);
    layout->addWidget(label);
    layout->addWidget(measurements_);

    fpsLabel_ = new QLabel(tr("— FPS"), bar);
    fpsLabel_->setObjectName(QStringLiteral("fpsLabel"));
    fpsLabel_->setMinimumWidth(64);
    fpsLabel_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    fpsLabel_->setToolTip(tr("Frames drawn per second."));
    layout->addWidget(fpsLabel_);
    fpsIdleTimer_ = new QTimer(this);
    fpsIdleTimer_->setSingleShot(true);
    connect(fpsIdleTimer_, &QTimer::timeout, this, [this] {
        if (fpsLabel_) fpsLabel_->setText(tr("— FPS"));
    });

    // A bottom dock area would eat vertical space reserved for the canvas, so
    // the measurements box lives in its own strip under the viewport.
    auto* container = new QWidget(this);
    auto* outer = new QVBoxLayout(container);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    propertiesPanel_ = new PropertiesPanel(viewport_);
    // A right click inside a card does nothing: without this the card ignores
    // the event and it reaches the viewport's own context menu.
    propertiesPanel_->setContextMenuPolicy(Qt::PreventContextMenu);
    auto* shadow = new QGraphicsDropShadowEffect(propertiesPanel_);
    shadow->setBlurRadius(22);
    shadow->setOffset(0, 5);
    shadow->setColor(QColor(28, 38, 58, 80));
    propertiesPanel_->setGraphicsEffect(shadow);
    connect(propertiesPanel_, &PropertiesPanel::collapseRequested, this, [this] {
        setPropertiesVisible(false);
    });
    connect(propertiesPanel_, &PropertiesPanel::labelTextEdited, this,
            [this](int index, const QString& text) {
                const QString value = text.trimmed();
                if (value.isEmpty() ||
                    !controller_->document().setText(index, value.toStdString())) {
                    refreshProperties();
                    return;
                }
                viewport_->refreshView();
                refreshProperties();
                updateWindowTitle();
            });
    outer->addWidget(viewport_, 1);
    outer->addWidget(bar);

    setCentralWidget(container);
}

void MainWindow::createSidePanels()
{
    // The right rail mirrors the tool palette: two icons that open the side
    // panels. Minimizing a panel closes it back to its icon; the rail itself
    // stays put.
    sidePalette_ = new ToolPalette(viewport_);
    // Same checked state as the tool palette: the selected panel needs a
    // filled card and an accent edge, or it disappears into the dark canvas.
    sidePalette_->setStyleSheet(toolPaletteStyleSheet());

    auto* shadow = new QGraphicsDropShadowEffect(sidePalette_);
    shadow->setBlurRadius(22);
    shadow->setOffset(0, 5);
    shadow->setColor(QColor(28, 38, 58, 80));
    sidePalette_->setGraphicsEffect(shadow);

    auto* rail = new QGridLayout(sidePalette_);
    rail->setContentsMargins(8, 12, 8, 12);
    rail->setHorizontalSpacing(0);
    rail->setVerticalSpacing(4);

    propertiesAct_->setIcon(panelIcon(PanelIcon::Properties));
    collectionsAct_->setIcon(panelIcon(PanelIcon::Collections));
    scenesAct_->setIcon(panelIcon(PanelIcon::Scenes));
    finishAct_->setIcon(panelIcon(PanelIcon::Finish));
    jointsAct_->setIcon(panelIcon(PanelIcon::Joints));
    boardsAct_->setIcon(panelIcon(PanelIcon::Boards));
    routerAct_->setIcon(panelIcon(PanelIcon::Router));

    const auto addButton = [this, rail](QAction* action, const QString& tooltip) {
        auto* button = new QToolButton(sidePalette_);
        button->setDefaultAction(action);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setIconSize(QSize(22, 22));
        button->setFixedSize(34, 34);
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        button->setToolTip(tooltip);
        rail->addWidget(button, rail->count(), 0, Qt::AlignCenter);
    };
    addButton(propertiesAct_, tr("Properties"));
    addButton(collectionsAct_, tr("Groups & Components"));
    addButton(scenesAct_, tr("Scenes"));
    addButton(finishAct_, tr("Materials"));
    addButton(jointsAct_, tr("Joints"));
    addButton(boardsAct_, tr("Boards"));
    addButton(routerAct_, tr("Router"));

    collectionsPanel_ = new CollectionsPanel(viewport_);
    collectionsPanel_->setUnit(viewport_->unit());
    collectionsPanel_->setContextMenuPolicy(Qt::PreventContextMenu);
    auto* panelShadow = new QGraphicsDropShadowEffect(collectionsPanel_);
    panelShadow->setBlurRadius(22);
    panelShadow->setOffset(0, 5);
    panelShadow->setColor(QColor(28, 38, 58, 80));
    collectionsPanel_->setGraphicsEffect(panelShadow);
    collectionsPanel_->setVisible(false);

    connect(collectionsPanel_, &CollectionsPanel::collapseRequested, this, [this] {
        setCollectionsVisible(false);
    });
    connect(collectionsPanel_, &CollectionsPanel::documentEdited, this, [this] {
        viewport_->refreshView();
        refreshProperties();
        refreshStatus();
        updateWindowTitle();
    });
    connect(collectionsPanel_, &CollectionsPanel::facesSelected, this,
            [this](const std::vector<int>& faces) { viewport_->selectFaces(faces); });
    connect(collectionsPanel_, &CollectionsPanel::instancesSelected, this,
            [this](const std::vector<int>& instances) {
                viewport_->selectInstances(instances);
            });
    connect(collectionsPanel_, &CollectionsPanel::partSelected, this,
            [this](const std::vector<int>& faces, const std::vector<int>& instances) {
                viewport_->selectFacesAndInstances(faces, instances);
            });
    connect(collectionsPanel_, &CollectionsPanel::cutListExportRequested, this,
            &MainWindow::exportCutList);

    scenesPanel_ = new ScenesPanel(viewport_);
    scenesPanel_->setContextMenuPolicy(Qt::PreventContextMenu);
    auto* scenesShadow = new QGraphicsDropShadowEffect(scenesPanel_);
    scenesShadow->setBlurRadius(22);
    scenesShadow->setOffset(0, 5);
    scenesShadow->setColor(QColor(28, 38, 58, 80));
    scenesPanel_->setGraphicsEffect(scenesShadow);
    scenesPanel_->setVisible(false);
    scenesPanel_->setDocument(&controller_->document());

    connect(scenesPanel_, &ScenesPanel::collapseRequested, this, [this] {
        setScenesVisible(false);
    });
    connect(scenesPanel_, &ScenesPanel::addSceneRequested, this, [this] {
        wb::Document& document = controller_->document();
        if (document.addScene(std::string(), viewport_->camera().view()) < 0) return;
        scenesPanel_->refresh();
        refreshProperties();
        updateWindowTitle();
        showStatusMessage(tr("Scene added."), 2000);
    });
    connect(scenesPanel_, &ScenesPanel::sceneChosen, this, [this](int id) {
        wb::Document& document = controller_->document();
        const wb::Scene* scene = document.scene(id);
        if (!scene) return;
        const CameraView view = scene->view;
        const std::vector<int> hidden = scene->hiddenInstances;
        const std::string name = scene->name;
        if (!viewport_->camera().setView(view)) return;
        if (parallelAct_ && perspectiveAct_) {
            if (view.orthographic)
                parallelAct_->setChecked(true);
            else
                perspectiveAct_->setChecked(true);
        }
        if (document.setHiddenInstances(hidden)) {
            viewport_->refreshModel();
            updateWindowTitle();
        } else {
            viewport_->refreshView();
        }
        refreshStatus();
        showStatusMessage(tr("Restored scene “%1”.").arg(QString::fromStdString(name)), 2000);
    });
    connect(scenesPanel_, &ScenesPanel::documentEdited, this, [this] {
        refreshProperties();
        updateWindowTitle();
    });

    // The materials card fills whatever is being held, so it belongs beside the
    // panels that say what that is. The three side cards are mutually exclusive:
    // calling one open closes the others.
    finishPanel_ = new FinishPanel(viewport_);
    finishPanel_->setContextMenuPolicy(Qt::PreventContextMenu);
    auto* finishShadow = new QGraphicsDropShadowEffect(finishPanel_);
    finishShadow->setBlurRadius(22);
    finishShadow->setOffset(0, 5);
    finishShadow->setColor(QColor(28, 38, 58, 80));
    finishPanel_->setGraphicsEffect(finishShadow);
    finishPanel_->setVisible(false);

    connect(finishPanel_, &FinishPanel::collapseRequested, this, [this] {
        setFinishVisible(false);
    });
    connect(finishPanel_, &FinishPanel::materialRequested, this,
            [this](wb::Material material) {
                // The choice is remembered even with nothing selected: that is
                // what the Paint tool uses on the next face.
                activeMaterial_ = material;
                viewport_->setPaintMaterial(material);
                // Picking a swatch is also picking up the bucket: the next
                // face clicked takes the material just chosen.
                activateTool(ToolKind::Paint);

                const std::vector<int> faces = controller_->document().selection().faces;
                if (faces.empty() ||
                    !controller_->document().applyMaterial(faces, material)) {
                    // Nothing changed, so there is nothing to redraw; the panel
                    // already shows what the faces carry.
                    return;
                }
                viewport_->refreshView();
                refreshProperties();
                updateWindowTitle();
                showStatusMessage(tr("%1 applied.").arg(materialName(material)), 2000);
            });
    connect(finishPanel_, &FinishPanel::grainRequested, this, [this](wb::Vec3 direction) {
        // The direction is stored on the object, so it goes on every group and
        // component the selected faces belong to. One undo step for the row.
        wb::Document& document = controller_->document();
        std::vector<int> groups;
        std::vector<int> components;
        for (int face : document.selection().faces) {
            const int group = document.groupIdForFace(face);
            const int component = document.componentIdForFace(face);
            if (group >= 0 && std::find(groups.begin(), groups.end(), group) == groups.end())
                groups.push_back(group);
            if (component >= 0 &&
                std::find(components.begin(), components.end(), component) == components.end())
                components.push_back(component);
        }
        if (groups.empty() && components.empty()) return;

        bool changed = false;
        for (int id : groups) changed |= document.setGroupGrain(id, direction);
        for (int id : components) changed |= document.setComponentGrain(id, direction);
        if (!changed) return;

        viewport_->refreshView();
        refreshProperties();
        updateWindowTitle();
        showStatusMessage(direction == wb::Vec3(0.0) ? tr("Grain follows the shape again.")
                                                    : tr("Grain direction set."),
                          2000);
    });
    connect(finishPanel_, &FinishPanel::faceGrainRequested, this, [this](wb::Vec3 direction) {
        // A per-face direction is stored on the selected faces' stable ids and
        // wins over the object's direction until cleared. One undo step.
        wb::Document& document = controller_->document();
        const std::vector<int>& faces = document.selection().faces;
        if (faces.empty() || !document.setFaceGrains(faces, direction)) return;

        viewport_->refreshView();
        refreshProperties();
        updateWindowTitle();
        showStatusMessage(direction == wb::Vec3(0.0) ? tr("Grain follows the shape again.")
                                                    : tr("Grain direction set."),
                          2000);
    });

    jointsPanel_ = new JointsPanel(viewport_);
    jointsPanel_->setContextMenuPolicy(Qt::PreventContextMenu);
    auto* jointsShadow = new QGraphicsDropShadowEffect(jointsPanel_);
    jointsShadow->setBlurRadius(22);
    jointsShadow->setOffset(0, 5);
    jointsShadow->setColor(QColor(28, 38, 58, 80));
    jointsPanel_->setGraphicsEffect(jointsShadow);
    jointsPanel_->setVisible(false);
    jointsPanel_->setUnit(viewport_->unit());
    jointsPanel_->setPreset(viewport_->jointPreset());
    jointsPanel_->setDimensions(viewport_->jointWidth(), viewport_->jointDepth());

    connect(jointsPanel_, &JointsPanel::collapseRequested, this, [this] {
        setJointsVisible(false);
    });
    connect(jointsPanel_, &JointsPanel::presetChosen, this, [this](wb::JointPreset preset) {
        viewport_->setJointPreset(preset);
        jointsPanel_->setPreset(preset);
        jointsPanel_->setDimensions(viewport_->jointWidth(), viewport_->jointDepth());
        activateTool(ToolKind::Joint);
    });
    connect(jointsPanel_, &JointsPanel::dimensionsChanged, this,
            [this](double width, double depth) {
                viewport_->setJointDimensions(width, depth);
            });
    connect(jointsPanel_, &JointsPanel::familyChosen, this, [this](wb::JointFamily family) {
        viewport_->setJointFamily(family);
        jointsPanel_->setFamily(viewport_->jointFamily());
        activateTool(ToolKind::Joint);
    });
    connect(jointsPanel_, &JointsPanel::patternChanged, this,
            [this](int count, double tailWidth, double pinWidth, double angleDegrees,
                   double depth, bool fitEvenly) {
                viewport_->setJointPatternSettings(count, tailWidth, pinWidth, angleDegrees,
                                                   depth, fitEvenly);
            });
    connect(jointsPanel_, &JointsPanel::mateModeChanged, this, [this](bool on) {
        viewport_->setJointMateMode(on);
        // The card can stay open while another tool is running (for example
        // Rectangle while drawing the mating board). Arming Mate cut from the
        // card must switch to Joint so the next click actually cuts.
        if (on) activateTool(ToolKind::Joint);
    });
    connect(viewport_, &Viewport::jointSettingsChanged, this, [this] { syncJointsPanel(); });
    syncJointsPanel();

    boardsPanel_ = new BoardsPanel(viewport_);
    boardsPanel_->setContextMenuPolicy(Qt::PreventContextMenu);
    auto* boardsShadow = new QGraphicsDropShadowEffect(boardsPanel_);
    boardsShadow->setBlurRadius(22);
    boardsShadow->setOffset(0, 5);
    boardsShadow->setColor(QColor(28, 38, 58, 80));
    boardsPanel_->setGraphicsEffect(boardsShadow);
    boardsPanel_->setVisible(false);
    boardsPanel_->setUnit(viewport_->unit());
    boardsPanel_->setPreset(viewport_->boardPreset());
    boardsPanel_->setLength(viewport_->boardLength());
    connect(boardsPanel_, &BoardsPanel::collapseRequested, this,
            [this] { setBoardsVisible(false); });
    connect(boardsPanel_, &BoardsPanel::presetChosen, this, [this](wb::BoardPreset preset) {
        viewport_->setBoardPreset(preset);
        boardsPanel_->setPreset(preset);
        boardsPanel_->setLength(viewport_->boardLength());
        activateTool(ToolKind::Board);
    });
    connect(boardsPanel_, &BoardsPanel::lengthChanged, this,
            [this](double length) { viewport_->setBoardLength(length); });
    connect(viewport_, &Viewport::boardSettingsChanged, this, [this] {
        boardsPanel_->setUnit(viewport_->unit());
        boardsPanel_->setPreset(viewport_->boardPreset());
        boardsPanel_->setLength(viewport_->boardLength());
    });

    routerPanel_ = new RouterPanel(viewport_);
    routerPanel_->setContextMenuPolicy(Qt::PreventContextMenu);
    auto* routerShadow = new QGraphicsDropShadowEffect(routerPanel_);
    routerShadow->setBlurRadius(22);
    routerShadow->setOffset(0, 5);
    routerShadow->setColor(QColor(28, 38, 58, 80));
    routerPanel_->setGraphicsEffect(routerShadow);
    routerPanel_->setVisible(false);
    routerPanel_->setUnit(viewport_->unit());
    routerPanel_->setBit(viewport_->routerBit());
    connect(routerPanel_, &RouterPanel::collapseRequested, this,
            [this] { setRouterVisible(false); });
    connect(routerPanel_, &RouterPanel::bitKindChosen, this, [this](wb::RouterBitKind kind) {
        if (viewport_->tool() != ToolKind::Router) activateTool(ToolKind::Router);
        viewport_->setRouterBitKind(kind);
        routerPanel_->setBit(viewport_->routerBit());
    });
    connect(routerPanel_, &RouterPanel::bitChanged, this,
            [this](double size, double depth, double angleDegrees, bool bearing, double inset) {
                viewport_->setRouterBitDimensions(size, depth, angleDegrees);
                viewport_->setRouterBitBearing(bearing);
                viewport_->setRouterBitInset(inset);
            });
    connect(viewport_, &Viewport::routerSettingsChanged, this, [this] {
        routerPanel_->setUnit(viewport_->unit());
        routerPanel_->setBit(viewport_->routerBit());
    });

    viewport_->setPaintMaterial(activeMaterial_);
}

void MainWindow::toggleSidePanels()
{
    if (!propertiesPanel_) return;

    const auto open = [](QWidget* panel) { return panel && !panel->isHidden(); };
    const bool anyOpen = open(propertiesPanel_) || open(collectionsPanel_) ||
                         open(scenesPanel_) || open(finishPanel_) || open(jointsPanel_) ||
                         open(boardsPanel_) || open(routerPanel_);

    if (anyOpen) {
        // Remember which card to bring back, then close it. The cards are
        // mutually exclusive, but every one is checked so a state left over by
        // another path cannot strand a second card open.
        if (open(propertiesPanel_)) lastSidePanel_ = 0;
        else if (open(collectionsPanel_)) lastSidePanel_ = 1;
        else if (open(finishPanel_)) lastSidePanel_ = 2;
        else if (open(jointsPanel_)) lastSidePanel_ = 3;
        else if (open(scenesPanel_)) lastSidePanel_ = 4;
        else if (open(boardsPanel_)) lastSidePanel_ = 5;
        else if (open(routerPanel_)) lastSidePanel_ = 6;
        if (open(propertiesPanel_)) setPropertiesVisible(false);
        if (open(collectionsPanel_)) setCollectionsVisible(false);
        if (open(scenesPanel_)) setScenesVisible(false);
        if (open(finishPanel_)) setFinishVisible(false);
        if (open(jointsPanel_)) setJointsVisible(false);
        if (open(boardsPanel_)) setBoardsVisible(false);
        if (open(routerPanel_)) setRouterVisible(false);
        return;
    }

    switch (lastSidePanel_) {
        case 1: setCollectionsVisible(true); break;
        case 2: setFinishVisible(true); break;
        case 3: setJointsVisible(true); break;
        case 4: setScenesVisible(true); break;
        case 5: setBoardsVisible(true); break;
        case 6: setRouterVisible(true); break;
        default: setPropertiesVisible(true); break;
    }
}

void MainWindow::setPropertiesVisible(bool visible)
{
    if (!propertiesPanel_) return;
    // One card at a time: the column is for the panel the user asked for, not a
    // stack that pushes the card they were reading off the screen.
    if (visible) {
        // `isHidden` rather than `isVisible`: a card whose window is not on
        // screen yet is still logically open, and opening another must close it.
        if (collectionsPanel_ && !collectionsPanel_->isHidden()) setCollectionsVisible(false);
        if (scenesPanel_ && !scenesPanel_->isHidden()) setScenesVisible(false);
        if (finishPanel_ && !finishPanel_->isHidden()) setFinishVisible(false);
        if (jointsPanel_ && !jointsPanel_->isHidden()) setJointsVisible(false);
        if (boardsPanel_ && !boardsPanel_->isHidden()) setBoardsVisible(false);
        if (routerPanel_ && !routerPanel_->isHidden()) setRouterVisible(false);
    }
    propertiesPanel_->setVisible(visible);
    if (visible) {
        layoutSidePanels();
        refreshProperties();
    } else {
        layoutSidePanels();
    }

    if (propertiesAct_ && propertiesAct_->isChecked() != visible)
        propertiesAct_->setChecked(visible);
}

void MainWindow::setCollectionsVisible(bool visible)
{
    if (!collectionsPanel_) return;
    if (visible) {
        if (propertiesPanel_ && !propertiesPanel_->isHidden()) setPropertiesVisible(false);
        if (scenesPanel_ && !scenesPanel_->isHidden()) setScenesVisible(false);
        if (finishPanel_ && !finishPanel_->isHidden()) setFinishVisible(false);
        if (jointsPanel_ && !jointsPanel_->isHidden()) setJointsVisible(false);
        if (boardsPanel_ && !boardsPanel_->isHidden()) setBoardsVisible(false);
        if (routerPanel_ && !routerPanel_->isHidden()) setRouterVisible(false);
    }
    collectionsPanel_->setVisible(visible);
    if (visible) refreshCollections();
    layoutSidePanels();

    if (collectionsAct_ && collectionsAct_->isChecked() != visible)
        collectionsAct_->setChecked(visible);
}

void MainWindow::setScenesVisible(bool visible)
{
    if (!scenesPanel_) return;
    if (visible) {
        if (propertiesPanel_ && !propertiesPanel_->isHidden()) setPropertiesVisible(false);
        if (collectionsPanel_ && !collectionsPanel_->isHidden()) setCollectionsVisible(false);
        if (finishPanel_ && !finishPanel_->isHidden()) setFinishVisible(false);
        if (jointsPanel_ && !jointsPanel_->isHidden()) setJointsVisible(false);
        if (boardsPanel_ && !boardsPanel_->isHidden()) setBoardsVisible(false);
        if (routerPanel_ && !routerPanel_->isHidden()) setRouterVisible(false);
    }
    scenesPanel_->setVisible(visible);
    if (visible) scenesPanel_->setDocument(&controller_->document());
    layoutSidePanels();

    if (scenesAct_ && scenesAct_->isChecked() != visible) scenesAct_->setChecked(visible);
}

void MainWindow::setFinishVisible(bool visible)
{
    if (!finishPanel_) return;
    if (visible) {
        if (propertiesPanel_ && !propertiesPanel_->isHidden()) setPropertiesVisible(false);
        if (collectionsPanel_ && !collectionsPanel_->isHidden()) setCollectionsVisible(false);
        if (scenesPanel_ && !scenesPanel_->isHidden()) setScenesVisible(false);
        if (jointsPanel_ && !jointsPanel_->isHidden()) setJointsVisible(false);
        if (boardsPanel_ && !boardsPanel_->isHidden()) setBoardsVisible(false);
        if (routerPanel_ && !routerPanel_->isHidden()) setRouterVisible(false);
    }
    finishPanel_->setVisible(visible);
    if (visible) finishPanel_->setDocument(controller_->document());
    layoutSidePanels();

    if (finishAct_ && finishAct_->isChecked() != visible) finishAct_->setChecked(visible);
}

void MainWindow::syncJointsPanel()
{
    if (!jointsPanel_ || !viewport_) return;
    jointsPanel_->setUnit(viewport_->unit());
    jointsPanel_->setFamily(viewport_->jointFamily());
    jointsPanel_->setPreset(viewport_->jointPreset());
    jointsPanel_->setDimensions(viewport_->jointWidth(), viewport_->jointDepth());
    jointsPanel_->setPattern(viewport_->jointPatternCount(), viewport_->jointTailWidth(),
                             viewport_->jointPinWidth(), viewport_->jointAngleDegrees(),
                             viewport_->jointDepth(), viewport_->jointFitEvenly());
    // Availability first: setMateAvailable unchecks a box it would disable.
    jointsPanel_->setMateAvailable(viewport_->jointMateAvailable());
    jointsPanel_->setMateMode(viewport_->jointMateMode());
}

void MainWindow::setJointsVisible(bool visible)
{
    if (!jointsPanel_) return;
    if (visible) {
        if (propertiesPanel_ && !propertiesPanel_->isHidden()) setPropertiesVisible(false);
        if (collectionsPanel_ && !collectionsPanel_->isHidden()) setCollectionsVisible(false);
        if (scenesPanel_ && !scenesPanel_->isHidden()) setScenesVisible(false);
        if (finishPanel_ && !finishPanel_->isHidden()) setFinishVisible(false);
        if (boardsPanel_ && !boardsPanel_->isHidden()) setBoardsVisible(false);
        if (routerPanel_ && !routerPanel_->isHidden()) setRouterVisible(false);
        syncJointsPanel();
    }
    jointsPanel_->setVisible(visible);
    layoutSidePanels();

    if (jointsAct_ && jointsAct_->isChecked() != visible) jointsAct_->setChecked(visible);
}

void MainWindow::setBoardsVisible(bool visible)
{
    if (!boardsPanel_) return;
    if (visible) {
        if (propertiesPanel_ && !propertiesPanel_->isHidden()) setPropertiesVisible(false);
        if (collectionsPanel_ && !collectionsPanel_->isHidden()) setCollectionsVisible(false);
        if (scenesPanel_ && !scenesPanel_->isHidden()) setScenesVisible(false);
        if (finishPanel_ && !finishPanel_->isHidden()) setFinishVisible(false);
        if (jointsPanel_ && !jointsPanel_->isHidden()) setJointsVisible(false);
        if (routerPanel_ && !routerPanel_->isHidden()) setRouterVisible(false);
        boardsPanel_->setUnit(viewport_->unit());
        boardsPanel_->setPreset(viewport_->boardPreset());
        boardsPanel_->setLength(viewport_->boardLength());
    }
    boardsPanel_->setVisible(visible);
    layoutSidePanels();

    if (boardsAct_ && boardsAct_->isChecked() != visible) boardsAct_->setChecked(visible);
}

void MainWindow::setRouterVisible(bool visible)
{
    if (!routerPanel_) return;
    if (visible) {
        if (propertiesPanel_ && !propertiesPanel_->isHidden()) setPropertiesVisible(false);
        if (collectionsPanel_ && !collectionsPanel_->isHidden()) setCollectionsVisible(false);
        if (scenesPanel_ && !scenesPanel_->isHidden()) setScenesVisible(false);
        if (finishPanel_ && !finishPanel_->isHidden()) setFinishVisible(false);
        if (jointsPanel_ && !jointsPanel_->isHidden()) setJointsVisible(false);
        if (boardsPanel_ && !boardsPanel_->isHidden()) setBoardsVisible(false);
        routerPanel_->setUnit(viewport_->unit());
        routerPanel_->setBit(viewport_->routerBit());
    }
    routerPanel_->setVisible(visible);
    layoutSidePanels();

    if (routerAct_ && routerAct_->isChecked() != visible) routerAct_->setChecked(visible);
}

void MainWindow::layoutSidePanels()
{
    if (!viewport_ || viewport_->width() <= 0 || viewport_->height() <= 0) return;

    constexpr int kEdge = 22;
    constexpr int kGap = 12;
    constexpr int kWidth = 286;

    // The rail hugs the right edge, vertically centred like the tool palette.
    int railWidth = 0;
    if (sidePalette_) {
        const QSize hint = sidePalette_->sizeHint();
        const int y = std::max(kEdge, (viewport_->height() - hint.height()) / 2);
        sidePalette_->setGeometry(viewport_->width() - kEdge - hint.width(), y, hint.width(),
                                  hint.height());
        railWidth = hint.width() + kGap;
    }

    const int width = std::min(kWidth, std::max(235, viewport_->width() - 2 * kEdge - railWidth));
    const int x = std::max(kEdge, viewport_->width() - kEdge - railWidth - width);
    const int available = std::max(160, viewport_->height() - 2 * kEdge);

    // Only one card is open at a time, but the layout still handles any number:
    // each at the height it asks for until the column runs out, then all of them
    // in proportion, so no card is pushed off the top or the bottom.
    struct Card {
        QWidget* panel;
        int minimum;
        int height;
    };
    Card cards[] = {
        {propertiesPanel_, 190, 0},
        {collectionsPanel_, 220, 0},
        {scenesPanel_, 220, 0},
        {finishPanel_, 170, 0},
        {jointsPanel_, 220, 0},
        {boardsPanel_, 250, 0},
        {routerPanel_, 230, 0},
    };

    int open = 0;
    int wanted = 0;
    for (Card& card : cards) {
        // `isHidden` rather than `isVisible`, the same test the rest of the shell
        // uses to decide a card is open: a card whose window is not on screen yet
        // is still logically open, and laying it out needs no show.
        if (!card.panel || card.panel->isHidden()) continue;
        // A window can be shorter than the shortest card. The floor is capped by
        // the column here, because a minimum above `available` hands std::clamp
        // an inverted range and libstdc++ aborts the process.
        card.height = std::clamp(card.panel->sizeHint().height(),
                                 std::min(card.minimum, available), available);
        ++open;
        wanted += card.height;
    }
    const int gaps = std::max(0, open - 1) * kGap;

    if (wanted + gaps > available && wanted > 0) {
        const double scale = static_cast<double>(available - gaps) / static_cast<double>(wanted);
        wanted = 0;
        for (Card& card : cards) {
            if (card.height <= 0) continue;
            card.height = std::max(120, static_cast<int>(card.height * scale));
            wanted += card.height;
        }
    }

    int y = std::max(kEdge, (viewport_->height() - (wanted + gaps)) / 2);
    for (Card& card : cards) {
        if (card.height <= 0) continue;
        card.panel->setGeometry(x, y, width, card.height);
        card.panel->raise();
        y += card.height + kGap;
    }

    // Keep the rail clickable: a panel never covers it.
    if (sidePalette_) sidePalette_->raise();
}

void MainWindow::refreshProperties()
{
    if (propertiesPanel_ && viewport_)
        propertiesPanel_->setDocument(controller_->document(), viewport_->unit());
    if (collectionsPanel_ && !collectionsPanel_->isHidden()) collectionsPanel_->refresh();
    if (scenesPanel_ && !scenesPanel_->isHidden()) scenesPanel_->refresh();
    if (finishPanel_) finishPanel_->setDocument(controller_->document());
    updateEditActions();
}

void MainWindow::updateEditActions()
{
    if (!viewport_) return;
    if (copyAct_) {
        const wb::Selection& selection = controller_->document().selection();
        copyAct_->setEnabled(!selection.faces.empty() || !selection.instances.empty());
    }
    if (pasteAct_) pasteAct_->setEnabled(!controller_->document().clipboardEmpty());
}

void MainWindow::refreshCollections()
{
    if (collectionsPanel_ && viewport_)
        collectionsPanel_->setDocument(&controller_->document());
}

void MainWindow::makeGroup()
{
    const std::vector<int> faces = controller_->document().selection().faces;
    if (faces.empty()) {
        showStatusMessage(tr("Select faces to group first."), 3000, true);
        return;
    }
    if (controller_->document().createGroup(faces, std::string()) < 0) {
        showStatusMessage(tr("Could not group that selection."), 3000, true);
        return;
    }
    viewport_->refreshView();
    refreshProperties();
    refreshStatus();
    updateWindowTitle();
    showStatusMessage(tr("Grouped %n face(s).", nullptr, static_cast<int>(faces.size())), 3000);
}

void MainWindow::makeComponent()
{
    const std::vector<int> faces = controller_->document().selection().faces;
    if (faces.empty()) {
        showStatusMessage(tr("Select faces to make a component first."), 3000, true);
        return;
    }

    bool accepted = false;
    const QString name = QInputDialog::getText(
        this, tr("Make Component"), tr("Name:"), QLineEdit::Normal, tr("Component"), &accepted);
    if (!accepted) return;

    if (controller_->document().createComponent(faces, name.trimmed().toStdString()) < 0) {
        showStatusMessage(tr("Could not make a component from that selection."), 3000, true);
        return;
    }
    viewport_->refreshView();
    refreshProperties();
    refreshStatus();
    updateWindowTitle();
    showStatusMessage(tr("Component created."), 3000);
}

void MainWindow::newDocument()
{
    if (!maybeSave()) return;
    wb::clearRecoverySnapshot(recoveryDirectory().toStdString(), currentPath_.toStdString());
    autoSavedRevision_ = 0;

    controller_->document().clear();
    controller_->document().clearHistory();
    // A plane's position is a world coordinate from the old model, so it goes
    // with it rather than cutting the new one somewhere arbitrary.
    setSectionAxis(-1);
    currentPath_.clear();
    savedRevision_ = controller_->document().revision();
    if (layoutWindow_) {
        layoutWindow_->setProjectPath(currentPath_);
        layoutWindow_->reloadProjectPieces();
    }
    updateWindowTitle();
    viewport_->reloadDocument();
    refreshProperties();
}

bool MainWindow::openProject(const QString& path)
{
    if (path.isEmpty() || !maybeSave()) return false;
    wb::clearRecoverySnapshot(recoveryDirectory().toStdString(), currentPath_.toStdString());
    autoSavedRevision_ = 0;

    const QFileInfo info(path);
    const bool sketchUp = info.suffix().compare(QLatin1String("skp"), Qt::CaseInsensitive) == 0;
    std::string error;
    const bool loaded = sketchUp ? wb::loadSkpFile(controller_->document(), path.toStdString(), &error)
                                 : wb::loadDocumentFile(controller_->document(),
                                                        path.toStdString(), &error);
    if (!loaded) {
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not open that document.\n\n%1")
                                 .arg(QString::fromStdString(error)));
        return false;
    }

    setSectionAxis(-1);
    // A SketchUp import has no Workbench path yet: saving asks for a `.wb`
    // name instead of overwriting the original `.skp` file with text.
    currentPath_ = sketchUp ? QString() : info.absoluteFilePath();
    savedRevision_ = controller_->document().revision();
    if (layoutWindow_) {
        layoutWindow_->setProjectPath(currentPath_);
        layoutWindow_->reloadProjectPieces();
    }
    updateWindowTitle();
    viewport_->reloadDocument();
    if (!currentPath_.isEmpty()) noteRecentProject(currentPath_);
    refreshProperties();
    return true;
}

bool MainWindow::createProject(const QString& path)
{
    if (path.isEmpty() || !maybeSave()) return false;
    wb::clearRecoverySnapshot(recoveryDirectory().toStdString(), currentPath_.toStdString());
    autoSavedRevision_ = 0;

    controller_->document().clear();
    controller_->document().clearHistory();
    currentPath_ = QFileInfo(path).absoluteFilePath();
    savedRevision_ = controller_->document().revision();

    std::string error;
    if (!wb::saveDocumentFile(controller_->document(), currentPath_.toStdString(), &error)) {
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not create that project.\n\n%1")
                                 .arg(QString::fromStdString(error)));
        currentPath_.clear();
        return false;
    }

    if (layoutWindow_) {
        layoutWindow_->setProjectPath(currentPath_);
        layoutWindow_->reloadProjectPieces();
    }
    updateWindowTitle();
    viewport_->reloadDocument();
    noteRecentProject(currentPath_);
    refreshProperties();
    return true;
}

void MainWindow::openDocument()
{
    const QStringList paths = recentProjects();
    const QString folder = paths.isEmpty() ? QString()
                                           : QFileInfo(paths.first()).absolutePath();
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open Workbench 3D or SketchUp Document"), folder,
        tr("Workbench & SketchUp (*.wb *.skp);;Workbench 3D documents (*.wb);;SketchUp models (*.skp);;All files (*)"));
    if (path.isEmpty()) return;

    openProject(path);
}

bool MainWindow::saveDocument()
{
    if (currentPath_.isEmpty()) return saveDocumentAs();

    std::string error;
    if (!wb::saveDocumentFile(controller_->document(), currentPath_.toStdString(), &error)) {
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not save the document.\n\n%1")
                                 .arg(QString::fromStdString(error)));
        return false;
    }
    savedRevision_ = controller_->document().revision();
    autoSavedRevision_ = 0;
    wb::clearRecoverySnapshot(recoveryDirectory().toStdString(), currentPath_.toStdString());
    updateWindowTitle();
    noteRecentProject(currentPath_);
    capturePreview();
    showSaveToast(tr("Saved %1").arg(QFileInfo(currentPath_).fileName()));
    return true;
}

bool MainWindow::saveDocumentAs()
{
    QString path = QFileDialog::getSaveFileName(
        this, tr("Save Workbench 3D Document"), currentPath_.isEmpty() ? tr("untitled.wb") : currentPath_,
        tr("Workbench 3D documents (*.wb);;All files (*)"));
    if (path.isEmpty()) return false;
    if (!path.endsWith(QLatin1String(".wb"), Qt::CaseInsensitive)) path += QLatin1String(".wb");

    // Only remember the new path once the file is really on disk, so a failed
    // write does not leave the window claiming a file that is not there.
    const QString previousPath = currentPath_;
    std::string error;
    if (!wb::saveDocumentFile(controller_->document(), path.toStdString(), &error)) {
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not save the document.\n\n%1")
                                 .arg(QString::fromStdString(error)));
        return false;
    }

    if (previousPath != path)
        wb::clearRecoverySnapshot(recoveryDirectory().toStdString(), previousPath.toStdString());
    wb::clearRecoverySnapshot(recoveryDirectory().toStdString(), path.toStdString());
    autoSavedRevision_ = 0;
    currentPath_ = path;
    if (layoutWindow_) layoutWindow_->adoptProjectPath(currentPath_);
    savedRevision_ = controller_->document().revision();
    updateWindowTitle();
    noteRecentProject(currentPath_);
    capturePreview();
    showSaveToast(tr("Saved %1").arg(QFileInfo(path).fileName()));
    return true;
}

void MainWindow::exportPartsDocument()
{
    const wb::Document& document = controller_->document();
    const PartsDocumentSummary summary = summarizePartsDocument(document);
    if (summary.uniqueParts == 0) {
        QMessageBox::information(this, tr("Export Parts PDF"),
                                 tr("This model has no grouped parts. Group each part first."));
        return;
    }

    const QString projectName =
        currentPath_.isEmpty() ? tr("Untitled") : QFileInfo(currentPath_).completeBaseName();

    // Default folder: beside the project when it is saved, otherwise the folder
    // of the last parts PDF (or Documents). A desktop export window opens on
    // the folder it used last and suggests a name, so both are pre-filled and
    // can be changed in place.
    QSettings settings;
    QString folder = currentPath_.isEmpty() ? QString() : QFileInfo(currentPath_).absolutePath();
    if (folder.isEmpty()) folder = settings.value(QStringLiteral("export/partsFolder")).toString();
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString defaultFileName = projectName + QStringLiteral("_parts.pdf");

    // One window for the whole choice: what goes in the PDF, the file name, the
    // folder, the format and the unit.
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Export Parts PDF"));
    dialog.setObjectName(QStringLiteral("exportPartsDialog"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setSpacing(12);
    auto* heading = new QLabel(projectName, &dialog);
    QFont headingFont = heading->font();
    headingFont.setBold(true);
    if (headingFont.pointSizeF() > 0.0)
        headingFont.setPointSizeF(headingFont.pointSizeF() * 1.35);
    heading->setFont(headingFont);
    layout->addWidget(heading);

    // The primary choices come first: name, folder, format and unit.
    auto* form = new QFormLayout();
    form->setVerticalSpacing(8);
    auto* nameEdit = new QLineEdit(defaultFileName, &dialog);
    nameEdit->setMinimumWidth(380);
    // Select the base name without ".pdf", as save windows do.
    const int selectLength = defaultFileName.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive)
                                 ? defaultFileName.size() - 4
                                 : defaultFileName.size();
    nameEdit->setSelection(0, selectLength);
    form->addRow(tr("File name:"), nameEdit);

    auto* locationRow = new QHBoxLayout();
    auto* locationEdit = new QLineEdit(QDir::toNativeSeparators(folder), &dialog);
    auto* browse = new QPushButton(tr("Browse…"), &dialog);
    browse->setAutoDefault(false);
    locationRow->addWidget(locationEdit, 1);
    locationRow->addWidget(browse);
    form->addRow(tr("Location:"), locationRow);
    form->addRow(tr("Format:"), new QLabel(tr("PDF document (*.pdf)"), &dialog));

    auto* unitBox = new QComboBox(&dialog);
    unitBox->addItem(tr("Millimeters"), static_cast<int>(wb::Unit::Millimeter));
    unitBox->addItem(tr("Centimeters"), static_cast<int>(wb::Unit::Centimeter));
    unitBox->addItem(tr("Meters"), static_cast<int>(wb::Unit::Meter));
    unitBox->addItem(tr("Inches"), static_cast<int>(wb::Unit::Inch));
    styleComboBoxPopup(unitBox);
    const int current = unitBox->findData(static_cast<int>(viewport_->unit()));
    unitBox->setCurrentIndex(current >= 0 ? current : 0);
    form->addRow(tr("Units:"), unitBox);
    layout->addLayout(form);
    auto* unitNote = new QLabel(tr("Every length in the PDF uses this unit."), &dialog);
    unitNote->setStyleSheet(themedStyleSheet(QStringLiteral("color: @muted;")));
    layout->addWidget(unitNote);

    // What goes in the PDF, on a compact card under the choices: three counts,
    // a line on the contents, and a warning band for a large document.
    auto* summaryCard = new QFrame(&dialog);
    summaryCard->setObjectName(QStringLiteral("exportSummary"));
    summaryCard->setStyleSheet(themedStyleSheet(QStringLiteral(
        "QFrame#exportSummary { background: @surface; border: 1px solid @border;"
        " border-radius: 8px; }")));
    auto* cardLayout = new QVBoxLayout(summaryCard);
    cardLayout->setContentsMargins(12, 8, 12, 8);
    cardLayout->setSpacing(6);
    const auto addStat = [&](QHBoxLayout* row, const QString& value, const QString& caption,
                             bool first) {
        if (!first) {
            auto* rule = new QFrame(summaryCard);
            rule->setFrameShape(QFrame::VLine);
            rule->setFrameShadow(QFrame::Plain);
            rule->setFixedHeight(22);
            rule->setStyleSheet(themedStyleSheet(QStringLiteral("color: @softBorder;")));
            row->addWidget(rule);
        }
        auto* cell = new QVBoxLayout();
        cell->setSpacing(0);
        auto* valueLabel = new QLabel(value, summaryCard);
        QFont valueFont = valueLabel->font();
        valueFont.setBold(true);
        if (valueFont.pointSizeF() > 0.0) valueFont.setPointSizeF(valueFont.pointSizeF() * 1.3);
        valueLabel->setFont(valueFont);
        valueLabel->setStyleSheet(themedStyleSheet(QStringLiteral("color: @ink;")));
        auto* captionLabel = new QLabel(caption, summaryCard);
        captionLabel->setStyleSheet(themedStyleSheet(QStringLiteral("color: @muted;")));
        cell->addWidget(valueLabel);
        cell->addWidget(captionLabel);
        row->addLayout(cell, 1);
    };
    auto* statsRow = new QHBoxLayout();
    statsRow->setSpacing(10);
    addStat(statsRow, QString::number(summary.pieces), tr("Pieces"), true);
    addStat(statsRow, QString::number(summary.uniqueParts), tr("Unique parts"), false);
    addStat(statsRow, QString::number(summary.pages), tr("Pages"), false);
    cardLayout->addLayout(statsRow);

    auto* cardRule = new QFrame(summaryCard);
    cardRule->setFrameShape(QFrame::HLine);
    cardRule->setFrameShadow(QFrame::Plain);
    cardRule->setFixedHeight(1);
    cardRule->setStyleSheet(themedStyleSheet(QStringLiteral("color: @softBorder;")));
    cardLayout->addWidget(cardRule);

    auto* contents = new QLabel(summary.hasExploded
                                    ? tr("The PDF has a general view, an exploded view and one "
                                         "page per part.")
                                    : tr("The PDF has a general view and one page per part."),
                                summaryCard);
    contents->setWordWrap(true);
    contents->setStyleSheet(themedStyleSheet(QStringLiteral("color: @muted;")));
    cardLayout->addWidget(contents);

    if (summary.pages > 40) {
        auto* warning = new QLabel(tr("This is a large document. Export can take a long time."),
                                   summaryCard);
        warning->setWordWrap(true);
        warning->setStyleSheet(themedStyleSheet(QStringLiteral(
            "color: @ink; background: @hover; border: 1px solid @warning;"
            " border-radius: 5px; padding: 4px 7px;")));
        cardLayout->addWidget(warning);
    }
    layout->addWidget(summaryCard);

    connect(browse, &QPushButton::clicked, &dialog, [&]() {
        const QString chosen = QFileDialog::getExistingDirectory(
            &dialog, tr("Choose Folder"), QDir::fromNativeSeparators(locationEdit->text()));
        if (!chosen.isEmpty()) locationEdit->setText(QDir::toNativeSeparators(chosen));
    });

    QString chosenPath;
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Export"));
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&]() {
        const QString name = nameEdit->text().trimmed();
        if (name.isEmpty()) {
            QMessageBox::warning(&dialog, tr("Export Parts PDF"), tr("Enter a file name."));
            nameEdit->setFocus();
            return;
        }
        if (name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))) {
            QMessageBox::warning(&dialog, tr("Export Parts PDF"),
                                 tr("The file name cannot contain a path."));
            nameEdit->setFocus();
            return;
        }
        const QString targetFolder = QDir::fromNativeSeparators(locationEdit->text().trimmed());
        if (targetFolder.isEmpty() || !QFileInfo(targetFolder).isDir()) {
            QMessageBox::warning(&dialog, tr("Export Parts PDF"),
                                 tr("Choose a location that exists."));
            locationEdit->setFocus();
            return;
        }
        const QString fileName = name.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive)
                                     ? name
                                     : name + QLatin1String(".pdf");
        const QString target = QDir(targetFolder).filePath(fileName);
        if (QFileInfo::exists(target) &&
            QMessageBox::question(&dialog, tr("Export Parts PDF"),
                                  tr("%1 already exists. Replace it?").arg(fileName)) !=
                QMessageBox::Yes) {
            return;
        }
        chosenPath = target;
        dialog.accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted || chosenPath.isEmpty()) return;
    const auto unit = static_cast<wb::Unit>(unitBox->currentData().toInt());
    const QString path = chosenPath;
    settings.setValue(QStringLiteral("export/partsFolder"), QFileInfo(path).absolutePath());

    // One progress window for the whole export, so the shell keeps repainting
    // and the Cancel button stays live while images render and pages write.
    QProgressDialog progress(tr("Exporting the parts PDF…"), tr("Cancel"), 0, 100, this);
    progress.setWindowTitle(tr("Export Parts PDF"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(0);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    progress.setValue(0);
    progress.show();
    const auto onProgress = [&progress](int done, int total, const QString& stage) {
        progress.setMaximum(std::max(1, total));
        progress.setValue(done);
        progress.setLabelText(stage);
        QCoreApplication::processEvents();
        return !progress.wasCanceled();
    };

    std::string error;
    const bool exported =
        exportPartsDocumentPdf(document, projectName, unit, path, &error, onProgress);
    if (exported) progress.setValue(progress.maximum());
    progress.close();
    if (!exported) {
        if (error == "Export cancelled.") {
            showStatusMessage(tr("Export cancelled"), 3000);
            return;
        }
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not export the parts PDF.\n\n%1")
                                 .arg(QString::fromStdString(error)));
        return;
    }
    showStatusMessage(tr("Exported %1").arg(QFileInfo(path).fileName()), 3000);
}

void MainWindow::openLayout()
{
    if (!layoutWindow_) {
        layoutWindow_ = new LayoutWindow(&controller_->document(), this);
        layoutWindow_->setUnit(viewport_->unit());
        connect(layoutWindow_, &LayoutWindow::documentEdited, this, [this] {
            // The boards were added to the document outside the viewport, so
            // rebuild its cached mesh before framing. Without this the new
            // boards stayed invisible until the next tool change.
            viewport_->refreshModel();
            // The added boards sit clear of the model, so frame everything to
            // show them at once.
            viewport_->zoomExtents();
            refreshProperties();
            refreshStatus();
            updateWindowTitle();
        });
        // Start both tabs from the project's board parts when the model has any.
        if (!wb::sheetItemsFromParts(wb::collectParts(controller_->document())).empty())
            layoutWindow_->useProjectParts();
    } else {
        layoutWindow_->setUnit(viewport_->unit());
    }
    layoutWindow_->setProjectPath(currentPath_);
    layoutWindow_->setProjectName(currentPath_.isEmpty()
                                      ? QString()
                                      : QFileInfo(currentPath_).completeBaseName());
    layoutWindow_->show();
    layoutWindow_->raise();
    layoutWindow_->activateWindow();
}

void MainWindow::exportSheetReport()
{
    const wb::Document& document = controller_->document();
    const std::vector<wb::SheetItem> items =
        wb::sheetItemsFromParts(wb::collectParts(document));
    if (items.empty()) {
        QMessageBox::information(this, tr("Sheet nesting report"),
                                 tr("This model has no board parts to nest."));
        return;
    }

    QSettings settings;
    const auto storedDouble = [&settings](const char* key, double fallback, double minimum) {
        bool ok = false;
        const double value = settings.value(QLatin1String(key), fallback).toDouble(&ok);
        return ok && value >= minimum ? value : fallback;
    };
    double sheetWidth = storedDouble("export/sheetWidth", 1.22, 0.001);
    double sheetLength = storedDouble("export/sheetLength", 2.44, 0.001);
    const double kerf = storedDouble("export/sheetKerf", wb::kDefaultKerf, 0.0);

    const wb::Unit unit = viewport_->unit();
    const double scale = wb::unitInMeters(unit);
    const QString suffix = QStringLiteral(" ") + QString::fromLatin1(wb::unitSuffix(unit));

    QDialog dialog(this);
    dialog.setWindowTitle(tr("Sheet nesting report"));
    dialog.setObjectName(QStringLiteral("sheetReportDialog"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setSpacing(10);
    auto* form = new QFormLayout();
    const auto makeSpin = [&](double metres, double minimum, const QString& name) {
        auto* spin = new QDoubleSpinBox(&dialog);
        spin->setObjectName(name);
        spin->setDecimals(unit == wb::Unit::Millimeter ? 0 : 3);
        spin->setRange(minimum / scale, 100000.0 / scale);
        spin->setSuffix(suffix);
        spin->setKeyboardTracking(false);
        spin->setValue(metres / scale);
        return spin;
    };
    QDoubleSpinBox* widthSpin = makeSpin(sheetWidth, 0.001, QStringLiteral("sheetWidth"));
    QDoubleSpinBox* lengthSpin = makeSpin(sheetLength, 0.001, QStringLiteral("sheetLength"));
    auto* kerfCombo = new QComboBox(&dialog);
    kerfCombo->setObjectName(QStringLiteral("sheetKerf"));
    kerfCombo->setEditable(true);
    kerfCombo->setInsertPolicy(QComboBox::NoInsert);
    kerfCombo->setToolTip(tr("Common saw kerfs. Type another value if you need it."));
    styleComboBoxPopup(kerfCombo);
    wb::fillKerfCombo(kerfCombo, kerf, unit);
    form->addRow(tr("Sheet width:"), widthSpin);
    form->addRow(tr("Sheet length:"), lengthSpin);
    form->addRow(tr("Kerf:"), kerfCombo);
    layout->addLayout(form);

    const auto chosenSettings = [&]() {
        SheetReportSettings out;
        out.sheetWidth = widthSpin->value() * scale;
        out.sheetLength = lengthSpin->value() * scale;
        out.kerf = wb::kerfFromCombo(kerfCombo, unit);
        return out;
    };
    auto* summary = new QLabel(&dialog);
    summary->setObjectName(QStringLiteral("sheetSummary"));
    summary->setWordWrap(true);
    summary->setStyleSheet(themedStyleSheet(QStringLiteral("color: @muted;")));
    layout->addWidget(summary);
    const auto updateSummary = [&]() {
        const SheetReportSettings current = chosenSettings();
        const wb::SheetLayout packed =
            wb::packSheets(items, current.sheetWidth, current.sheetLength, current.kerf);
        QString text = tr("%n sheet(s) needed", nullptr, packed.sheetCount);
        text += QStringLiteral(" · ") +
                tr("Waste: %1 %").arg(QString::number(packed.waste() * 100.0, 'f', 1));
        if (!packed.unplaced.empty())
            text += QStringLiteral(" · ") +
                    tr("%n part(s) do not fit", nullptr,
                       static_cast<int>(packed.unplaced.size()));
        summary->setText(text);
    };
    for (QDoubleSpinBox* spin : {widthSpin, lengthSpin})
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), &dialog,
                [&updateSummary](double) { updateSummary(); });
    connect(kerfCombo, &QComboBox::currentTextChanged, &dialog,
            [&updateSummary](const QString&) { updateSummary(); });
    updateSummary();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("Export…"));
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return;

    const SheetReportSettings chosen = chosenSettings();
    sheetWidth = chosen.sheetWidth;
    sheetLength = chosen.sheetLength;
    const QString projectName =
        currentPath_.isEmpty() ? tr("Untitled") : QFileInfo(currentPath_).completeBaseName();
    QString folder = currentPath_.isEmpty() ? QString() : QFileInfo(currentPath_).absolutePath();
    if (folder.isEmpty()) folder = settings.value(QStringLiteral("export/sheetFolder")).toString();
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString path = QFileDialog::getSaveFileName(
        this, tr("Export Sheet Report"), QDir(folder).filePath(projectName + "_sheets.csv"),
        tr("CSV files (*.csv);;All files (*)"));
    if (path.isEmpty()) return;
    if (!path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive))
        path += QLatin1String(".csv");

    std::string error;
    if (!exportSheetReportCsv(document, unit, chosen, path, &error)) {
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not export the sheet report.\n\n%1")
                                 .arg(QString::fromStdString(error)));
        return;
    }
    settings.setValue(QStringLiteral("export/sheetWidth"), sheetWidth);
    settings.setValue(QStringLiteral("export/sheetLength"), sheetLength);
    settings.setValue(QStringLiteral("export/sheetKerf"), chosen.kerf);
    settings.setValue(QStringLiteral("export/sheetFolder"), QFileInfo(path).absolutePath());
    showStatusMessage(tr("Exported %1").arg(QFileInfo(path).fileName()), 3000);
}

void MainWindow::exportCutList()
{
    const wb::Document& document = controller_->document();
    if (wb::collectParts(document).parts.empty()) {
        QMessageBox::information(this, tr("Export Cut List"),
                                 tr("This model has no grouped parts. Group each part first."));
        return;
    }

    const QString projectName =
        currentPath_.isEmpty() ? tr("Untitled") : QFileInfo(currentPath_).completeBaseName();
    QSettings settings;
    QString folder = currentPath_.isEmpty() ? QString() : QFileInfo(currentPath_).absolutePath();
    if (folder.isEmpty()) folder = settings.value(QStringLiteral("export/cutListFolder")).toString();
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString defaultName = projectName + QStringLiteral("_cut_list.csv");

    QString path = QFileDialog::getSaveFileName(this, tr("Export Cut List"),
                                                QDir(folder).filePath(defaultName),
                                                tr("CSV files (*.csv);;All files (*)"));
    if (path.isEmpty()) return;
    if (!path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive))
        path += QLatin1String(".csv");

    std::string error;
    if (!exportCutListCsv(document, viewport_->unit(), path, &error)) {
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not export the cut list.\n\n%1")
                                 .arg(QString::fromStdString(error)));
        return;
    }
    settings.setValue(QStringLiteral("export/cutListFolder"), QFileInfo(path).absolutePath());
    showStatusMessage(tr("Exported %1").arg(QFileInfo(path).fileName()), 3000);
}

QString MainWindow::exportModelFormat(const QString& path, const QString& selectedFilter,
                                      QString* resolvedPath)
{
    // The name decides the format when it carries one, so typing model.obj in
    // the STL filter still writes OBJ; the filter only answers an unnamed file.
    const QString suffix = QFileInfo(path).suffix().toLower();
    QString chosen = suffix;
    if (chosen.isEmpty()) {
        const QString filter = selectedFilter.toLower();
        if (filter.contains(QStringLiteral("*.skp")))
            chosen = QStringLiteral("skp");
        else if (filter.contains(QStringLiteral("*.obj")))
            chosen = QStringLiteral("obj");
        else
            chosen = QStringLiteral("stl");
    }
    if (resolvedPath) {
        *resolvedPath = path;
        if (suffix.isEmpty()) *resolvedPath += QLatin1Char('.') + chosen;
    }
    return chosen;
}

void MainWindow::exportGeometry()
{
    const QString filters =
        tr("STL, binary (*.stl);;Wavefront OBJ (*.obj);;SketchUp model (*.skp)");
    QString selectedFilter;
    QString path = QFileDialog::getSaveFileName(
        this, tr("Export Model"),
        currentPath_.isEmpty() ? QString() : QFileInfo(currentPath_).absolutePath(), filters,
        &selectedFilter);
    if (path.isEmpty()) return;

    QString resolvedPath;
    const QString chosen = exportModelFormat(path, selectedFilter, &resolvedPath);
    path = resolvedPath;

    std::string error;
    const bool exported = chosen == QLatin1String("skp")
                              ? wb::exportSkpFile(controller_->document(),
                                                  path.toStdString(), &error)
                              : wb::exportDocumentFile(
                                    controller_->document(),
                                    chosen == QLatin1String("obj") ? wb::ExportFormat::Obj
                                                                   : wb::ExportFormat::Stl,
                                    path.toStdString(), &error);
    if (!exported) {
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not export the model.\n\n%1")
                                 .arg(QString::fromStdString(error)));
        return;
    }
    showStatusMessage(tr("Exported %1").arg(QFileInfo(path).fileName()), 3000);
}

QString MainWindow::exportOutlineFormat(const QString& path, const QString& selectedFilter,
                                        QString* resolvedPath)
{
    const QString suffix = QFileInfo(path).suffix().toLower();
    QString chosen = suffix;
    if (chosen.isEmpty()) {
        chosen = selectedFilter.contains(QStringLiteral("*.dxf"), Qt::CaseInsensitive)
                     ? QStringLiteral("dxf")
                     : QStringLiteral("svg");
    }
    if (resolvedPath) {
        *resolvedPath = path;
        if (suffix.isEmpty()) *resolvedPath += QLatin1Char('.') + chosen;
    }
    return chosen == QLatin1String("dxf") ? QStringLiteral("dxf") : QStringLiteral("svg");
}

void MainWindow::exportOutline()
{
    const wb::Document& document = controller_->document();
    if (document.selection().faces.empty()) {
        QMessageBox::information(this, tr("Export 2D Outline"),
                                 tr("Select a face or a flat part to export an outline."));
        return;
    }
    const QString filters = tr("SVG outline (*.svg);;DXF outline (*.dxf)");
    QString selectedFilter;
    QString path = QFileDialog::getSaveFileName(
        this, tr("Export 2D Outline"),
        currentPath_.isEmpty() ? QString() : QFileInfo(currentPath_).absolutePath(), filters,
        &selectedFilter);
    if (path.isEmpty()) return;

    QString resolvedPath;
    const QString chosen = exportOutlineFormat(path, selectedFilter, &resolvedPath);
    path = resolvedPath;
    const wb::OutlineFormat format = chosen == QLatin1String("dxf")
                                        ? wb::OutlineFormat::Dxf
                                        : wb::OutlineFormat::Svg;
    std::string error;
    if (!wb::exportOutlineFile(document, format, viewport_->unit(), path.toStdString(),
                               &error)) {
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not export the outline.\n\n%1")
                                 .arg(QString::fromStdString(error)));
        return;
    }
    showStatusMessage(tr("Exported %1").arg(QFileInfo(path).fileName()), 3000);
}

bool MainWindow::isModified() const
{
    return viewport_ && controller_->document().revision() != savedRevision_;
}

void MainWindow::capturePreview()
{
    if (currentPath_.isEmpty() || !viewport_ || !viewport_->ready()) return;
    storeProjectPreview(currentPath_, viewport_->grabFramebuffer());
}

bool MainWindow::maybeSave()
{
    if (!isModified()) return true;

    // Plain text buttons with the roles of the standard three. The standard
    // buttons take an icon from the platform style; this is a plain choice, so
    // the words carry it. The roles keep the platform's button order, the
    // default and Escape, and tr() keeps them in the interface language.
    QMessageBox box(QMessageBox::Warning, tr("Workbench 3D"),
                    tr("This model has unsaved changes."), QMessageBox::NoButton, this);
    QAbstractButton* save = box.addButton(tr("Save"), QMessageBox::AcceptRole);
    QAbstractButton* discard = box.addButton(tr("Discard"), QMessageBox::DestructiveRole);
    QAbstractButton* cancel = box.addButton(tr("Cancel"), QMessageBox::RejectRole);
    box.setDefaultButton(qobject_cast<QPushButton*>(save));

    box.exec();
    if (box.clickedButton() == cancel || box.clickedButton() == nullptr) return false;
    if (box.clickedButton() == discard) return true;
    return saveDocument();
}

void MainWindow::updateWindowTitle()
{
    const QString name = currentPath_.isEmpty() ? tr("Untitled")
                                                : QFileInfo(currentPath_).fileName();
    const QString mark = isModified() ? QStringLiteral(" *") : QString();
    setWindowTitle(tr("%1%2 — Workbench 3D").arg(name, mark));
    // Keep the layout report and PDF default file names current when the
    // project is saved or another project is opened while the window is open.
    if (layoutWindow_)
        layoutWindow_->setProjectName(currentPath_.isEmpty()
                                          ? QString()
                                          : QFileInfo(currentPath_).completeBaseName());
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (!maybeSave()) {
        event->ignore();
        return;
    }

    // A discarded edit must not replace the preview of what is still on disk.
    if (!isModified()) capturePreview();
    // Saved, discarded or never modified: no recovery copy should outlive the
    // window for this document.
    wb::clearRecoverySnapshot(recoveryDirectory().toStdString(), currentPath_.toStdString());
    autoSavedRevision_ = 0;
    event->accept();
}

void MainWindow::setProjection(bool orthographic)
{
    viewport_->camera().setOrthographic(orthographic);
    viewport_->refreshView();
    refreshStatus();
}

void MainWindow::resetView()
{
    viewport_->camera().reset();
    viewport_->refreshView();
    refreshStatus();
}

void MainWindow::zoomExtents()
{
    viewport_->zoomExtents();
    refreshStatus();
}

void MainWindow::onUnitsChanged(int index)
{
    if (!units_ || !viewport_) return;

    const auto unit = static_cast<wb::Unit>(units_->itemData(index).toInt());
    viewport_->setUnit(unit);
    if (collectionsPanel_) collectionsPanel_->setUnit(unit);
    if (layoutWindow_) layoutWindow_->setUnit(unit);
    if (jointsPanel_) jointsPanel_->setUnit(unit);
    if (boardsPanel_) boardsPanel_->setUnit(unit);
    if (routerPanel_) routerPanel_->setUnit(unit);
    if (measurements_) {
        measurements_->setToolTip(tr("Exact dimensions in %1. Enter applies them to the "
                                     "active tool.")
                                      .arg(QString::fromLatin1(wb::unitName(unit)).toLower()));
    }
    // The choice is a preference, so it survives the next start even when the
    // user never opens the Preferences dialog.
    QSettings().setValue(QStringLiteral("ui/unit"), static_cast<int>(unit));
    refreshStatus();
    refreshProperties();
    updateSectionStrip();
    // Hand focus back so typing a dimension keeps working after a unit change.
    viewport_->setFocus();
}

void MainWindow::setSectionAxis(int axis)
{
    if (!viewport_ || axis < -1 || axis > 2) return;
    sectionAxis_ = axis;

    if (axis < 0) {
        viewport_->setSectionPlane(-1, 0.0);
        if (sectionControls_) sectionControls_->hide();
        if (sectionOffAct_) sectionOffAct_->setChecked(true);
        return;
    }

    // The slider spans the model on that axis with a margin, so its ends sit
    // just outside the geometry rather than on it. An empty model gets a metre
    // either way, which is enough to see the plane do something.
    wb::Vec3 low(0.0);
    wb::Vec3 high(0.0);
    const wb::Document& document = controller_->document();
    if (!document.empty()) document.bounds(low, high);
    double from = low[axis];
    double to = high[axis];
    if (to - from < 1e-9) {
        from -= 0.5;
        to += 0.5;
    }
    const double margin = 0.05 * (to - from);
    sectionLow_ = from - margin;
    sectionHigh_ = to + margin;

    if (sectionSlider_) {
        sectionSlider_->blockSignals(true);
        sectionSlider_->setValue(500);
        sectionSlider_->blockSignals(false);
    }
    if (sectionControls_) sectionControls_->show();
    viewport_->setSectionPlane(axis, 0.5 * (from + to));
    updateSectionStrip();
}

void MainWindow::updateSectionStrip()
{
    if (!sectionValue_ || !viewport_ || sectionAxis_ < 0) return;
    sectionValue_->setText(QString::fromStdString(
        wb::formatLength(viewport_->sectionPosition(), viewport_->unit())));
}

void MainWindow::onMeasurementTyped(const QString& text)
{
    measurements_->setText(measurements_->text() + text);
    measurements_->setFocus();
    measurements_->setCursorPosition(measurements_->text().size());
}

void MainWindow::onMeasurementBackspace()
{
    QString text = measurements_->text();
    if (text.isEmpty()) return;

    text.chop(1);
    measurements_->setText(text);
    measurements_->setFocus();
    measurements_->setCursorPosition(text.size());
}

void MainWindow::onMeasurementsEdited(const QString& text)
{
    // Live feedback: the shape follows the numbers before Enter is pressed.
    viewport_->previewMeasurement(text);
}

void MainWindow::onMeasurementsEntered()
{
    if (measurements_->text().trimmed().isEmpty()) {
        viewport_->setFocus();
        return;
    }

    QString error;
    if (viewport_->submitMeasurement(measurements_->text(), &error)) {
        measurements_->clear();
        viewport_->setFocus();
        return;
    }

    showStatusMessage(error, 4000, true);
    measurements_->selectAll();
}

void MainWindow::showStatusMessage(const QString& text, int milliseconds, bool alert)
{
    if (!alert) {
        if (!alertLabel_->isHidden()) alertLabel_->hide();
        // Hovering emits the same prompt on every mouse move. Qt repaints the
        // status bar for each showMessage call, so leave it alone while the
        // text is already there; a temporary message clears it and the next
        // hover puts the prompt back.
        if (milliseconds == 0 && statusBar()->currentMessage() == text) return;
        statusBar()->showMessage(text, milliseconds);
        return;
    }

    statusBar()->clearMessage();
    alertLabel_->setText(text);
    alertLabel_->show();
    const int generation = ++alertGeneration_;
    if (milliseconds > 0) {
        QTimer::singleShot(milliseconds, this, [this, generation] {
            if (generation == alertGeneration_) alertLabel_->hide();
        });
    }
}

void MainWindow::refreshStatus()
{
    const Camera& camera = viewport_->camera();
    const QString mode =
        viewport_->walking()
            ? tr("Walking")
            : viewport_->orbitingTool()
                  ? tr("Orbit")
                  : viewport_->lookingAround()
                        ? tr("Look Around")
                        : viewport_->positioningCamera()
                              ? tr("Position Camera")
                              : viewport_->editingComponent() >= 0
                                    ? tr("Editing %1").arg(viewport_->editingComponentName())
                                    : camera.orthographic() ? tr("Parallel") : tr("Perspective");
    const int faces = controller_->document().mesh().faceCount();
    const QString status = tr("%1  ·  distance %2  ·  %n face(s)", nullptr, faces)
                               .arg(mode)
                               .arg(QString::fromStdString(
                                   wb::formatLength(camera.distance(), viewport_->unit())));
    // viewChanged fires for every orbit, pan and walk frame; most of those
    // do not change the status line, and resetting the label each frame makes
    // the status bar relayout and repaint while the user is moving the camera.
    if (status != lastStatusLabel_) {
        lastStatusLabel_ = status;
        modeLabel_->setText(status);
    }

    if (undoAct_) {
        const bool canUndo = controller_->document().canUndo();
        if (undoAct_->isEnabled() != canUndo) undoAct_->setEnabled(canUndo);
    }
    if (redoAct_) {
        const bool canRedo = controller_->document().canRedo();
        if (redoAct_->isEnabled() != canRedo) redoAct_->setEnabled(canRedo);
    }
}

QDialog* MainWindow::createAboutDialog()
{
    // A message box puts its icon at the left of the text. The mark belongs over
    // the name, and the repository address has to be selectable and clickable,
    // so this is a small dialog of its own rather than QMessageBox::about.
    auto* dialog = new QDialog(this);
    dialog->setWindowTitle(tr("About Workbench 3D"));
    dialog->setObjectName(QStringLiteral("aboutDialog"));
    dialog->setStyleSheet(themedStyleSheet(QStringLiteral(
        "#aboutDialog { background: @window; }"
        "QLabel#aboutTitle { color: @ink; font-size: 17px; font-weight: 600; }"
        "QLabel#aboutDescription { color: @muted; font-size: 12px; }"
        "QLabel#aboutLink { color: @accent; font-size: 12px; }")));

    auto* layout = new QVBoxLayout(dialog);
    layout->setContentsMargins(32, 26, 32, 22);
    layout->setSpacing(10);

    auto* mark = new QLabel(dialog);
    mark->setObjectName(QStringLiteral("aboutLogo"));
    mark->setAlignment(Qt::AlignCenter);
    // The mark is the artwork's own black line work, the same in every theme, so
    // it carries the light theme's surface behind it: identical in either theme
    // and visible on the dark dialog, where bare black would vanish.
    mark->setStyleSheet(QStringLiteral(
        "background: #f7f9fc; border: 1px solid #d7dfea; border-radius: 8px;"));
    mark->setContentsMargins(10, 10, 10, 10);
    mark->setFixedSize(106, 106);
    const QPixmap image = logoMark(84, devicePixelRatioF());
    if (!image.isNull()) mark->setPixmap(image);
    layout->addWidget(mark, 0, Qt::AlignHCenter);

    auto* title = new QLabel(tr("Workbench 3D %1").arg(QStringLiteral(WORKBENCH_VERSION)), dialog);
    title->setObjectName(QStringLiteral("aboutTitle"));
    title->setAlignment(Qt::AlignCenter);
    layout->addWidget(title);

    auto* description = new QLabel(
        tr("A focused 3D sketching tool: draw a shape, push and pull it into a solid, and "
           "measure it. Line and Rectangle draw with live inference."),
        dialog);
    description->setObjectName(QStringLiteral("aboutDescription"));
    description->setWordWrap(true);
    description->setAlignment(Qt::AlignCenter);
    description->setMaximumWidth(360);
    layout->addWidget(description, 0, Qt::AlignHCenter);

    auto* link = new QLabel(
        QStringLiteral("<a href=\"%1\">%2</a>")
            .arg(QStringLiteral("https://github.com/GanPB/workbench-3d"),
                 tr("Workbench 3D on GitHub")),
        dialog);
    link->setObjectName(QStringLiteral("aboutLink"));
    link->setAlignment(Qt::AlignCenter);
    link->setTextInteractionFlags(Qt::TextBrowserInteraction);
    link->setOpenExternalLinks(true);
    layout->addWidget(link, 0, Qt::AlignHCenter);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    layout->addWidget(buttons);

    return dialog;
}

QDialog* MainWindow::createToolGuideDialog()
{
    return new ToolGuideDialog(currentToolShortcuts(), this);
}

void MainWindow::toolGuide()
{
    QDialog* dialog = createToolGuideDialog();
    dialog->exec();
    delete dialog;
}

void MainWindow::about()
{
    QDialog* dialog = createAboutDialog();
    dialog->exec();
    delete dialog;
}

QMenu* MainWindow::createQuickToolsMenu()
{
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("quickToolsMenu"));
    // The menu is a popup shown without a nested event loop, so it deletes
    // itself once it closes and neither an empty canvas nor a second click
    // leaves one behind.
    menu->setAttribute(Qt::WA_DeleteOnClose, true);

    const auto actionFor = [this](ToolKind kind) -> QAction* {
        for (const ToolEntry& entry : kTools) {
            if (entry.kind != kind) continue;
            return toolActions_.value(QString::fromUtf8(entry.name), nullptr);
        }
        return nullptr;
    };

    auto* row = new QWidget(menu);
    row->setObjectName(QStringLiteral("quickToolsRow"));
    row->setStyleSheet(themedStyleSheet(QStringLiteral(
        "#quickToolsRow { background: transparent; }"
        "#quickToolsRow QToolButton { border: none; border-radius: 7px;"
        "  background: transparent; padding: 2px; }"
        "#quickToolsRow QToolButton:hover { background: @hover; }"
        "#quickToolsRow QToolButton:checked { background: @selected;"
        "  border: 1px solid @accent; }")));
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(2, 2, 2, 2);
    layout->setSpacing(2);

    constexpr ToolKind kQuickTools[] = {
        ToolKind::Select,  ToolKind::Line,   ToolKind::Rectangle, ToolKind::Circle,
        ToolKind::PushPull, ToolKind::Move,  ToolKind::TapeMeasure, ToolKind::Eraser,
    };
    for (ToolKind kind : kQuickTools) {
        QAction* action = actionFor(kind);
        if (!action) continue;
        auto* button = new QToolButton(row);
        button->setObjectName(QStringLiteral("quickToolButton"));
        button->setDefaultAction(action);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setIconSize(QSize(20, 20));
        button->setFixedSize(32, 32);
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        connect(button, &QToolButton::clicked, menu, [menu] { menu->close(); });
        layout->addWidget(button);
    }

    auto* rowAction = new QWidgetAction(menu);
    rowAction->setDefaultWidget(row);
    menu->addAction(rowAction);

    // A copy waiting on the clipboard is the other thing an empty patch can do.
    if (!controller_->document().clipboardEmpty()) {
        menu->addSeparator();
        QAction* paste = menu->addAction(tr("Paste"));
        connect(paste, &QAction::triggered, menu, [this] { viewport_->pasteClipboard(); });
    }

    // The row is the first entry, not the whole menu: the view commands the
    // canvas has always offered for an empty patch sit below it, from the
    // viewport's own list, so the two menus cannot drift apart.
    viewport_->appendCanvasCommands(menu);

    return menu;
}

void MainWindow::showQuickToolsMenu(const QPoint& globalPosition)
{
    QMenu* menu = createQuickToolsMenu();
    menu->popup(globalPosition);
}
