#include "ui/ToolGuideDialog.h"

#include <QDialogButtonBox>
#include <QFrame>
#include <QGraphicsDropShadowEffect>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QIcon>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMovie>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QScrollArea>
#include <QShowEvent>
#include <QStackedWidget>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>

#include "ui/AppStyle.h"
#include "ui/LucideIcons.h"

namespace {

struct GuideCard {
    const char* name;
    /// The bundled demo, or null for a window card, which has no gesture.
    const char* gif;
    const char* defaultKey;
    const char* description;
    wb::LucideGlyph glyph;
    bool paintBucket = false;
    /// Index into kSections.
    int section = 0;
};

struct GuideSection {
    const char* title;
    bool expanded;
};

// One section for the tools themselves, then one per window a tool opens. The
// tools read as a single palette, so their section starts open; the window
// sections are collapsed until they are asked for.
const GuideSection kSections[] = {
    {"Tools", true},
    {"Joints", false},
    {"Router bit", false},
    {"Board stock", false},
    {"Materials and Paint", false},
    {"Groups and Components", false},
};

constexpr int kSectionCount = static_cast<int>(sizeof(kSections) / sizeof(kSections[0]));

// Every tool on the palette plus the four camera modes, in the order the
// palette lists them. Each demo is a GIF bundled under resources/guide; the
// text mirrors the User Guide's tool notes in a couple of sentences. The cards
// after them describe the windows the tools open.
const GuideCard kCards[] = {
    {"View", "view.gif", "V",
     "View is the camera-only mode the window opens in. Clicks and hovering leave geometry "
     "untouched, while orbit, pan and zoom keep working. Press V or choose another tool to start "
     "editing.",
     wb::LucideGlyph::Hand},
    {"Select", "select.gif", "Space",
     "Click a face, edge, vertex, point, guide or label to select it. Shift-click adds or removes "
     "items, dragging selects a box of faces, and M moves the selection.",
     wb::LucideGlyph::MousePointer},
    {"Eraser", "eraser.gif", "E",
     "Click a face, edge, label or guide to remove it, or drag across geometry to mark everything "
     "the stroke crosses and delete it in one undo step. Erasing a shared edge heals coplanar "
     "faces.",
     wb::LucideGlyph::Eraser},
    {"Line", "line.gif", "L",
     "Click the start point, then the end point. Keep clicking to chain segments; closing a loop "
     "makes a face. Type a length while drawing for an exact segment.",
     wb::LucideGlyph::Slash},
    {"Rectangle", "rectangle.gif", "R",
     "Click one corner, then the opposite corner. Point at a face, wall or opening to draw in its "
     "plane. Type width,depth, or width,depth,height to make a box.",
     wb::LucideGlyph::Square},
    {"Circle", "circle.gif", "C",
     "Click the centre, then a point on the rim. Type a side count first, such as 12s, to change "
     "the segments; type a radius for an exact size.",
     wb::LucideGlyph::Circle},
    {"Arc", "arc.gif", "A",
     "Click the start, click the end, then move the bulge and click. Type a bulge distance for "
     "exact curvature.",
     wb::LucideGlyph::Spline},
    {"Polygon", "polygon.gif", "G",
     "Click the centre, then a point on the rim to draw a six-sided polygon. Like Circle, it "
     "accepts a side count and a typed radius.",
     wb::LucideGlyph::Hexagon},
    {"Push/Pull", "pushpull.gif", "P",
     "Click a face and drag to extrude or recess it. Type a distance for an exact move, or hold "
     "Ctrl to stand a new separate volume on the face. Parallel faces snap into alignment.",
     wb::LucideGlyph::ArrowUpFromLine},
    {"Move", "move.gif", "M",
     "Click a face, edge, vertex, point or drawn line, then pick a base point and a destination. "
     "Type a distance, hold Alt to copy instead of move, or hold Shift to place the piece freely "
     "without the board snaps.",
     wb::LucideGlyph::Move},
    {"Rotate", "rotate.gif", "Q",
     "Click the pivot, then a reference point, and drag to turn the selection. Type an angle in "
     "degrees for an exact turn around the vertical axis.",
     wb::LucideGlyph::RotateCw},
    {"Scale", "scale.gif", "S",
     "Click the pivot, then a reference point, and drag to scale the selection. Type a factor, or "
     "x,y,z for per-axis scaling.",
     wb::LucideGlyph::Scaling},
    {"Tape Measure", "tape.gif", "T",
     "Click two points to measure between them. The reading stays as a guide line; hold Ctrl on "
     "the second click to keep it as a dimension that follows the project unit.",
     wb::LucideGlyph::Ruler},
    {"Protractor", "protractor.gif", "D",
     "Click the corner, then a point along the first edge. Move to preview the angle, then click a "
     "point along the second edge to leave the reading and a guide line.",
     wb::LucideGlyph::Protractor},
    {"Joint", "joint.gif", "J",
     "Hover a face to preview a joint cut at the nearest edge. Click to cut, [ or ] cycles presets, "
     "and the Joints card sets width and depth; Shift+wheel changes width and Ctrl+wheel depth, "
     "and on a touchpad Alt + swipe changes width and Alt + Ctrl + swipe depth.",
     wb::LucideGlyph::Joint},
    {"Offset", "offset.gif", "F",
     "Click a face, then click again or type a distance. Positive grows the boundary, negative "
     "shrinks it, and every opening on the face offsets with it.",
     wb::LucideGlyph::Copy},
    {"Fillet", "fillet.gif", "I",
     "Click an edge to round it between its two faces. Type a radius to adjust the preview, then "
     "click to commit; the rounded edge can be selected again later.",
     wb::LucideGlyph::CornerDownRight},
    {"Text", "text.gif", "X",
     "Click the point to label, then click where the label should sit; a leader line joins them. "
     "Type the text and press Enter. Double-click a label to edit it.",
     wb::LucideGlyph::Type},
    {"Paint", "paint.gif", "B",
     "Pick a colour or finish in the Materials panel, then choose Paint and click faces to fill "
     "them. The panel's swatch is the material Paint applies.",
     wb::LucideGlyph::MousePointer, true},
    {"Position Camera", "position_camera.gif", "Ctrl+Shift+C",
     "Click a point to stand the camera there while the orbit centre stays put. Escape cancels the "
     "click; the mode ends after one placement.",
     wb::LucideGlyph::Camera},
    {"Look Around", "look_around.gif", "Ctrl+Shift+L",
     "Drag to turn the view from where the camera already stands. The eye stays fixed and the mode "
     "stays armed between drags until Escape or another tool.",
     wb::LucideGlyph::Eye},
    {"Orbit", "orbit.gif", "Ctrl+Shift+O",
     "Drag to turn the view around its centre. The mode stays armed between drags until Escape or "
     "another tool, and works like middle-drag.",
     wb::LucideGlyph::Orbit},
    {"Walk", "walk.gif", "Ctrl+Shift+W",
     "Drag to walk through the model at the height above the floor under you. Ctrl runs, Shift "
     "changes height and Alt ignores collision; Escape ends the mode.",
     wb::LucideGlyph::PersonStanding},

    // --- The Joints card: one card per joint family and preset ----------
    {"Rabbet joint", "joint_rabbet.gif", "",
     "Choose Rabbet in the Joints card, hover the face edge it runs along, and click. It is "
     "flush with that edge and takes the preset width and depth; Shift+wheel changes the width "
     "and Ctrl+wheel the depth without leaving the canvas.",
     wb::LucideGlyph::Joint, false, 1},
    {"Groove joint", "joint_groove.gif", "",
     "Choose Groove, hover the face and click. It runs parallel to the nearest edge and stops "
     "10 mm short of each end, so the ends stay closed. Shift+wheel sets its width, Ctrl+wheel "
     "its depth; the clear gaps are read out beside the footprint before the cut.",
     wb::LucideGlyph::Joint, false, 1},
    {"Dado joint", "joint_dado.gif", "",
     "Choose Dado, hover the face and click. It crosses the face from the nearest edge to the "
     "far side, so it shows the gap to each end before the cut. Ctrl+wheel sets the depth and "
     "Shift+wheel the width.",
     wb::LucideGlyph::Joint, false, 1},
    {"Half lap", "joint_half_lap.gif", "",
     "Choose Half lap and click an end face. Its width starts at Half, half the face; scroll up "
     "for a real width, then set the depth so the notch takes half the board's thickness.",
     wb::LucideGlyph::Joint, false, 1},
    {"Dovetail", "joint_dovetail.gif", "",
     "Choose Dovetail and click the end face. The socket flares inward, narrow at the mouth, so "
     "the far side is wider than the preset width. Set the flare angle and depth in the card; a "
     "single dovetail is a stopped cut with a floor.",
     wb::LucideGlyph::Joint, false, 1},
    {"Dovetails, repeated", "joint_pattern_dovetails.gif", "",
     "Choose the Dovetails family, set the count and Fit evenly (or the tail and pin widths), "
     "then cut the end face. The Cut matching pins button (or M) then unlocks: click it and "
     "cut the pins on the second board, and seat the pair with the Corner joint snap.",
     wb::LucideGlyph::Joint, false, 1},
    {"Box joint", "joint_pattern_box.gif", "",
     "Choose the Box joint family, set the count and depth, and cut the end face. The Cut "
     "matching fingers button (or M) then unlocks: click it and cut the fingers on the second "
     "board. With Fit evenly off the row follows the pointer along the reference edge and clamps "
     "to the face.",
     wb::LucideGlyph::Joint, false, 1},

    // --- The Router bit card: one card per bit --------------------------
    {"Router: round-over", "router_roundover.gif", "",
     "Open the Router bit card, choose Round-over, set the size and depth, then hover a convex "
     "edge and click. The reference face tints, Tab swaps it for the other face, and adjacent "
     "edges meet in a clean miter.",
     wb::LucideGlyph::Router, false, 2},
    {"Router: chamfer", "router_chamfer.gif", "",
     "Choose the Chamfer bit and set its width and angle. The preview clips the corner at the "
     "leg you set; click the edge to cut the flat. A bit too large for the two faces is refused "
     "with the reason in the status line.",
     wb::LucideGlyph::Router, false, 2},
    {"Router: rabbeting", "router_rabbet.gif", "",
     "Choose the Rabbeting bit, set its size and depth, and click a convex edge to step it "
     "down. Adjacent edges can all be routed in turn, including the top edges after the bottom "
     "ones, and each cut is one undo step.",
     wb::LucideGlyph::Router, false, 2},

    // --- The remaining windows ------------------------------------------
    {"Board stock", "board_stock.gif", "",
     "Pick a dressed stock size, type or edit the length, then click the ground or a face to "
     "place the board. [ and ] step through the sizes; each placement is one undo step and the "
     "tool stays armed with the last size.",
     wb::LucideGlyph::Board, false, 3},
    {"Materials and Paint", "materials.gif", "",
     "Click a swatch to fill the selection and arm Paint (B), so the next face takes the same "
     "material. Grain chooses the direction for an object or a single face, and Plain clears "
     "both colour and texture.",
     wb::LucideGlyph::MousePointer, true, 4},
    {"Groups and Components", "groups_components.gif", "",
     "The panel lists every group and component with its face count. Click a row to select it in "
     "the model, rename it in place, or use its buttons to add a linked copy, explode it or "
     "remove it. The Properties panel measures the selection.",
     wb::LucideGlyph::Copy, false, 5},

};

/// A tool's icon, drawn in the same 24 x 24 Lucide space as the palette's and
/// the command bar's: ink when idle, the accent when it is the chosen tool.
QIcon guideToolIcon(const GuideCard& card)
{
    const auto paintGlyph = [&card](const QColor& ink) {
        constexpr int logical = 24;
        QPixmap pixmap(logical * 2, logical * 2);
        pixmap.setDevicePixelRatio(2.0);
        pixmap.fill(Qt::transparent);

        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setPen(QPen(ink, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        if (card.paintBucket) {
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
            painter.drawPath(wb::lucidePath(card.glyph));
        }
        painter.end();
        return pixmap;
    };

    QIcon icon;
    icon.addPixmap(paintGlyph(uiColors().icon), QIcon::Normal, QIcon::Off);
    icon.addPixmap(paintGlyph(uiColors().accent), QIcon::Normal, QIcon::On);
    return icon;
}

/// A small window outline for the cards that describe a window rather than a
/// tool gesture, so those sections still read as a grid of choices.
QIcon guideWindowIcon()
{
    constexpr int logical = 24;
    QPixmap pixmap(logical * 2, logical * 2);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(uiColors().icon, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(QRectF(3.0, 4.0, 18.0, 16.0), 3.0, 3.0);
    painter.drawLine(QPointF(3.0, 9.0), QPointF(21.0, 9.0));
    painter.end();
    return QIcon(pixmap);
}

/// The still picture on a window card: a mock-up of the card itself, with its
/// name, since those windows have no gesture to animate.
QPixmap guideWindowPreview(const QString& title)
{
    constexpr int width = 358;
    constexpr int height = 223;
    QPixmap pixmap(width * 2, height * 2);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(QColor(0xec, 0xf1, 0xf5));
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QRectF window(24.0, 18.0, static_cast<double>(width) - 48.0,
                        static_cast<double>(height) - 36.0);
    painter.setPen(QPen(QColor(0xc3, 0xcf, 0xda), 1.5));
    painter.setBrush(QColor(0xff, 0xff, 0xff));
    painter.drawRoundedRect(window, 12.0, 12.0);

    QPainterPath header;
    header.addRoundedRect(QRectF(window.left(), window.top(), window.width(), 26.0), 12.0, 12.0);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0xe4, 0xec, 0xf3));
    painter.drawPath(header.simplified());

    painter.setBrush(QColor(0xd4, 0xdf, 0xe9));
    for (int row = 0; row < 3; ++row) {
        const QRectF bar(window.left() + 26.0, window.top() + 49.0 + row * 28.0,
                         window.width() - 76.0 - row * 30.0, 11.0);
        painter.drawRoundedRect(bar, 5.5, 5.5);
    }
    painter.setBrush(uiColors().accent);
    painter.drawRoundedRect(
        QRectF(window.left() + 26.0, window.bottom() - 44.0, 92.0, 22.0), 8.0, 8.0);

    painter.setPen(uiColors().ink);
    QFont font = painter.font();
    font.setPointSizeF(11.0);
    font.setWeight(QFont::DemiBold);
    painter.setFont(font);
    painter.drawText(QRectF(window.left(), window.bottom() - 72.0, window.width(), 20.0),
                     Qt::AlignCenter, title);
    painter.end();
    return pixmap;
}

}  // namespace

ToolGuideDialog::ToolGuideDialog(const QVector<QPair<QString, QString>>& shortcuts, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Tool Guide"));
    setObjectName(QStringLiteral("toolGuideDialog"));
    setModal(true);
    resize(900, 780);
    setMinimumSize(780, 560);
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#toolGuideDialog { background: @window; }"
        "QLabel#guideTitle { color: @ink; font-size: 18px; font-weight: 600; }"
        "QLabel#guideIntro { color: @muted; font-size: 11px; }"
        "QLineEdit#guideSearch { background: @surface; color: @ink; border: 1px solid @border;"
        "  border-radius: 8px; padding: 5px 10px; }"
        "QLineEdit#guideSearch:focus { border-color: @accent; }"
        "QScrollArea#guideScroll { background: transparent; border: none; }"
        "QWidget#guideSections { background: transparent; }"
        "QWidget#guideIconGrid { background: transparent; }"
        "QToolButton#guideSectionButton { color: @ink; background: transparent; border: none;"
        "  border-radius: 7px; font-size: 12px; font-weight: 600; padding: 3px 8px; }"
        "QToolButton#guideSectionButton:hover { background: @hover; }"
        "QToolButton#guideSectionButton:checked { color: @ink; }"
        "QWidget#guideSectionBody { background: transparent; }"
        "QToolButton#guideToolButton { background: transparent; border: 1px solid transparent;"
        "  border-radius: 8px; padding: 1px 6px; }"
        "QToolButton#guideToolButton:hover { background: @hover; }"
        "QToolButton#guideToolButton:checked { background: @selected; border-color: @accent; }"
        "QStackedWidget#guideStack { background: transparent; }"
        "QFrame#guideCard { background: @panel; border: 1px solid @border;"
        "  border-radius: 10px; }"
        "QLabel#guideMedia { background: @surface; border: 1px solid @border;"
        "  border-radius: 8px; }"
        "QLabel#guideCardTitle { color: @ink; font-size: 15px; font-weight: 600; }"
        "QLabel#guideShortcut { color: @accent; background: @control;"
        "  border: 1px solid @border; border-radius: 5px; padding: 1px 7px;"
        "  font-size: 11px; font-weight: 600; }"
        "QLabel#guideDescription { color: @muted; font-size: 12px; }"
        "QLabel#guideEmpty { color: @muted; font-size: 12px; }")));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(18, 14, 18, 12);
    layout->setSpacing(8);

    auto* title = new QLabel(tr("Tool Guide"), this);
    title->setObjectName(QStringLiteral("guideTitle"));
    layout->addWidget(title);

    auto* intro = new QLabel(
        tr("Open a section, then pick an icon to see its gesture and how to use it. The Tools "
           "section lists every tool and camera mode; the others describe the windows the tools "
           "open. Shortcuts come from Settings → Preferences → Key bindings."),
        this);
    intro->setObjectName(QStringLiteral("guideIntro"));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    search_ = new QLineEdit(this);
    search_->setObjectName(QStringLiteral("guideSearch"));
    search_->setPlaceholderText(tr("Search the guide…"));
    search_->setClearButtonEnabled(true);
    search_->setAccessibleName(tr("Search the guide"));
    layout->addWidget(search_);

    // The sections live in a scroll area so the window sections can be opened
    // without squeezing the card below.
    auto* scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("guideScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMaximumHeight(320);
    auto* sectionHolder = new QWidget(scroll);
    sectionHolder->setObjectName(QStringLiteral("guideSections"));
    auto* sectionColumn = new QVBoxLayout(sectionHolder);
    sectionColumn->setContentsMargins(0, 0, 0, 0);
    sectionColumn->setSpacing(3);
    sectionColumn->addStretch(1);
    scroll->setWidget(sectionHolder);
    layout->addWidget(scroll, 0);

    // One header per section. The body below it holds that section's icons;
    // collapsing hides the body and turns the header's arrow.
    QVector<QGridLayout*> sectionGrids;
    for (int s = 0; s < kSectionCount; ++s) {
        auto* header = new QToolButton(sectionHolder);
        header->setObjectName(QStringLiteral("guideSectionButton"));
        header->setProperty("sectionIndex", s);
        header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        header->setCheckable(true);
        header->setFocusPolicy(Qt::NoFocus);
        header->setCursor(Qt::PointingHandCursor);
        header->setArrowType(Qt::RightArrow);
        header->setText(tr(kSections[s].title));
        header->setAccessibleName(tr(kSections[s].title));

        auto* body = new QWidget(sectionHolder);
        body->setObjectName(QStringLiteral("guideSectionBody"));
        body->setProperty("sectionIndex", s);
        auto* grid = new QGridLayout(body);
        grid->setContentsMargins(10, 0, 0, 2);
        grid->setHorizontalSpacing(4);
        grid->setVerticalSpacing(4);

        sectionColumn->insertWidget(sectionColumn->count() - 1, header);
        sectionColumn->insertWidget(sectionColumn->count() - 1, body);

        Section section;
        section.header = header;
        section.body = body;
        section.expanded = kSections[s].expanded;
        sections_.append(section);
        sectionGrids.append(grid);

        connect(header, &QToolButton::clicked, this,
                [this, s] { setSectionExpanded(s, !sections_.at(s).expanded); });
    }

    stack_ = new QStackedWidget(this);
    stack_->setObjectName(QStringLiteral("guideStack"));
    layout->addWidget(stack_, 1);

    emptyLabel_ = new QLabel(tr("Nothing matches your search."), this);
    emptyLabel_->setObjectName(QStringLiteral("guideEmpty"));
    emptyLabel_->setAlignment(Qt::AlignCenter);
    emptyLabel_->hide();
    layout->addWidget(emptyLabel_, 1);

    constexpr int kToolColumns = 7;
    constexpr int kWindowColumns = 2;
    int index = 0;
    for (const GuideCard& card : kCards) {
        const QString name = QString::fromLatin1(card.name);
        const QString toolTitle = tr(card.name);
        // A window entry is labelled beside its icon; the media depends on
        // whether the card has a demo or falls back to a still.
        const bool windowCard = card.section != 0;
        const int sectionIndex = card.section;
        QWidget* body = sections_.at(sectionIndex).body;
        QGridLayout* grid = sectionGrids.at(sectionIndex);

        QString key = QString::fromLatin1(card.defaultKey);
        for (const QPair<QString, QString>& entry : shortcuts) {
            if (entry.first == name) {
                key = entry.second;
                break;
            }
        }
        const QString shortcutText = QKeySequence(key).toString();

        auto* button = new QToolButton(body);
        button->setObjectName(QStringLiteral("guideToolButton"));
        button->setProperty("toolName", name);
        button->setProperty("guideSection", sectionIndex);
        button->setCheckable(true);
        button->setIcon(windowCard ? guideWindowIcon() : guideToolIcon(card));
        button->setIconSize(QSize(windowCard ? 20 : 21, windowCard ? 20 : 21));
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        button->setAccessibleName(toolTitle);
        if (windowCard) {
            button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            button->setMinimumHeight(30);
            button->setMinimumWidth(170);
            button->setText(toolTitle);
        } else {
            button->setToolButtonStyle(Qt::ToolButtonIconOnly);
            button->setFixedSize(38, 38);
        }
        button->setToolTip(shortcutText.isEmpty()
                               ? toolTitle
                               : tr("%1 (%2)").arg(toolTitle, shortcutText));
        const int slot = sections_.at(sectionIndex).cards.size();
        const int columns = windowCard ? kWindowColumns : kToolColumns;
        grid->addWidget(button, slot / columns, slot % columns);
        sections_[sectionIndex].cards.append(index);
        buttons_.append(button);
        connect(button, &QToolButton::clicked, this, [this, index] { selectTool(index); });

        auto* frame = new QFrame(stack_);
        frame->setObjectName(QStringLiteral("guideCard"));
        frame->setProperty("toolName", name);
        frame->setProperty("guideSection", sectionIndex);
        auto* cardLayout = new QHBoxLayout(frame);
        cardLayout->setContentsMargins(10, 10, 12, 10);
        cardLayout->setSpacing(12);
        auto* cardShadow = new QGraphicsDropShadowEffect(frame);
        cardShadow->setBlurRadius(18);
        cardShadow->setOffset(0, 4);
        cardShadow->setColor(QColor(28, 38, 58, 70));
        frame->setGraphicsEffect(cardShadow);

        auto* media = new QLabel(frame);
        media->setObjectName(QStringLiteral("guideMedia"));
        media->setAlignment(Qt::AlignCenter);
        media->setFixedSize(320, 200);
        if (card.gif == nullptr) {
            // A card with no bundled demo still gets a picture rather than an
            // empty frame.
            media->setPixmap(guideWindowPreview(toolTitle));
            movies_.append(nullptr);
        } else {
            auto* movie = new QMovie(QStringLiteral(":/resources/guide/") +
                                         QString::fromLatin1(card.gif),
                                     QByteArray(), media);
            if (movie->isValid()) {
                media->setMovie(movie);
                // The bundled demos are 240 x 150; draw them at 1.5x so the card
                // gives the GIF more of the window. The label's 1 px border
                // leaves 358 x 223 inside it.
                movie->setScaledSize(QSize(318, 198));
                movie->jumpToFrame(0);
                movies_.append(movie);
            } else {
                delete movie;
                movies_.append(nullptr);
                media->setText(toolTitle);
            }
        }
        media->setAccessibleName(tr("%1 demonstration").arg(toolTitle));
        cardLayout->addWidget(media, 0, Qt::AlignTop);

        auto* textColumn = new QVBoxLayout();
        textColumn->setContentsMargins(0, 0, 0, 0);
        textColumn->setSpacing(7);

        auto* titleRow = new QHBoxLayout();
        titleRow->setContentsMargins(0, 0, 0, 0);
        titleRow->setSpacing(8);
        auto* cardTitle = new QLabel(toolTitle, frame);
        cardTitle->setObjectName(QStringLiteral("guideCardTitle"));
        titleRow->addWidget(cardTitle);
        titleRow->addStretch(1);

        if (!key.isEmpty()) {
            auto* shortcut = new QLabel(shortcutText, frame);
            shortcut->setObjectName(QStringLiteral("guideShortcut"));
            shortcut->setProperty("toolShortcut", key);
            titleRow->addWidget(shortcut, 0, Qt::AlignVCenter);
        }
        textColumn->addLayout(titleRow);

        auto* description = new QLabel(tr(card.description), frame);
        description->setObjectName(QStringLiteral("guideDescription"));
        description->setWordWrap(true);
        description->setTextFormat(Qt::PlainText);
        description->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        textColumn->addWidget(description);
        textColumn->addStretch(1);

        cardLayout->addLayout(textColumn, 1);
        stack_->addWidget(frame);
        ++index;
    }

    for (int s = 0; s < sections_.size(); ++s)
        setSectionExpanded(s, kSections[s].expanded);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    connect(search_, &QLineEdit::textChanged, this, [this](const QString& text) {
        applyFilter(text);
    });

    applyFilter(QString());
}

void ToolGuideDialog::setSectionExpanded(int section, bool expanded)
{
    if (section < 0 || section >= sections_.size()) return;
    Section& target = sections_[section];
    target.expanded = expanded;
    target.body->setVisible(expanded);
    target.header->setChecked(expanded);
    target.header->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
}

void ToolGuideDialog::applyFilter(const QString& query)
{
    const QString needle = query.trimmed();
    int firstMatch = -1;
    bool currentStillMatches = false;
    QVector<int> sectionMatches(sections_.size(), 0);
    for (int i = 0; i < buttons_.size(); ++i) {
        QToolButton* button = buttons_.at(i);
        const QString name = button->property("toolName").toString();
        const QString title = QString::fromLatin1(kCards[i].name);
        const bool cardMatches =
            needle.isEmpty() ||
            title.contains(needle, Qt::CaseInsensitive) ||
            name.contains(needle, Qt::CaseInsensitive) ||
            tr(kCards[i].name).contains(needle, Qt::CaseInsensitive);
        button->setVisible(cardMatches);
        if (cardMatches) {
            ++sectionMatches[kCards[i].section];
            if (firstMatch < 0) firstMatch = i;
            if (i == currentIndex_) currentStillMatches = true;
        }
    }

    // Searching opens every section that matched and hides the empty ones;
    // clearing the search puts each section back the way it opens.
    for (int s = 0; s < sections_.size(); ++s) {
        const bool hasMatch = sectionMatches.at(s) > 0;
        sections_.at(s).header->setVisible(needle.isEmpty() || hasMatch);
        if (needle.isEmpty())
            setSectionExpanded(s, kSections[s].expanded);
        else
            setSectionExpanded(s, hasMatch);
    }

    if (firstMatch < 0) {
        selectTool(-1);
    } else if (!currentStillMatches) {
        selectTool(firstMatch);
    }
}

void ToolGuideDialog::selectTool(int index)
{
    currentIndex_ = index;
    for (int i = 0; i < buttons_.size(); ++i)
        buttons_.at(i)->setChecked(i == index);
    if (index >= 0 && index < stack_->count()) {
        // The chosen card's section is opened so its icon is where the sidebar
        // says it is, including when the search picked it.
        setSectionExpanded(kCards[index].section, true);
        stack_->setCurrentIndex(index);
        stack_->show();
        emptyLabel_->hide();
    } else {
        stack_->hide();
        emptyLabel_->show();
    }
    if (!isVisible()) return;
    for (int i = 0; i < movies_.size(); ++i) {
        QMovie* movie = movies_.at(i);
        if (!movie) continue;
        if (i == index) {
            if (movie->state() == QMovie::Paused) movie->setPaused(false);
            else if (movie->state() != QMovie::Running) movie->start();
        } else if (movie->state() == QMovie::Running) {
            movie->setPaused(true);
        }
    }
}

void ToolGuideDialog::showEvent(QShowEvent* event)
{
    for (int i = 0; i < movies_.size(); ++i) {
        QMovie* movie = movies_.at(i);
        if (!movie) continue;
        if (i == currentIndex_) {
            if (movie->state() == QMovie::Paused) movie->setPaused(false);
            else if (movie->state() != QMovie::Running) movie->start();
        } else if (movie->state() == QMovie::Running) {
            movie->setPaused(true);
        }
    }
    QDialog::showEvent(event);
}

void ToolGuideDialog::hideEvent(QHideEvent* event)
{
    for (QMovie* movie : movies_) {
        if (movie && movie->state() == QMovie::Running) movie->setPaused(true);
    }
    QDialog::hideEvent(event);
}
