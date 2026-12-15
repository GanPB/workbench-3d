#include "ui/ToolGuideDialog.h"

#include <QDialogButtonBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QKeySequence>
#include <QLabel>
#include <QMovie>
#include <QScrollArea>
#include <QShowEvent>
#include <QStyle>
#include <QVBoxLayout>

#include "ui/AppStyle.h"

namespace {

struct GuideCard {
    const char* name;
    const char* gif;
    const char* defaultKey;
    const char* description;
};

// Every tool on the palette plus the four camera modes, in the order the
// palette lists them. Each demo is a GIF bundled under resources/guide; the
// text mirrors the User Guide's tool notes in a couple of sentences.
const GuideCard kCards[] = {
    {"View", "view.gif", "V",
     "View is the camera-only mode the window opens in. Clicks and hovering leave geometry "
     "untouched, while orbit, pan and zoom keep working. Press V or choose another tool to start "
     "editing."},
    {"Select", "select.gif", "Space",
     "Click a face, edge, vertex, point, guide or label to select it. Shift-click adds or removes "
     "items, dragging selects a box of faces, and M moves the selection."},
    {"Eraser", "eraser.gif", "E",
     "Click a face, edge, label or guide to remove it, or drag across geometry to mark everything "
     "the stroke crosses and delete it in one undo step. Erasing a shared edge heals coplanar "
     "faces."},
    {"Line", "line.gif", "L",
     "Click the start point, then the end point. Keep clicking to chain segments; closing a loop "
     "makes a face. Type a length while drawing for an exact segment."},
    {"Rectangle", "rectangle.gif", "R",
     "Click one corner, then the opposite corner. Point at a face, wall or opening to draw in its "
     "plane. Type width,depth, or width,depth,height to make a box."},
    {"Circle", "circle.gif", "C",
     "Click the centre, then a point on the rim. Type a side count first, such as 12s, to change "
     "the segments; type a radius for an exact size."},
    {"Arc", "arc.gif", "A",
     "Click the start, click the end, then move the bulge and click. Type a bulge distance for "
     "exact curvature."},
    {"Polygon", "polygon.gif", "G",
     "Click the centre, then a point on the rim to draw a six-sided polygon. Like Circle, it "
     "accepts a side count and a typed radius."},
    {"Push/Pull", "pushpull.gif", "P",
     "Click a face and drag to extrude or recess it. Type a distance for an exact move, or hold "
     "Ctrl to stand a new separate volume on the face. Parallel faces snap into alignment."},
    {"Move", "move.gif", "M",
     "Click a face, edge, vertex, point or drawn line, then pick a base point and a destination. "
     "Type a distance, or hold Alt to copy instead of move."},
    {"Rotate", "rotate.gif", "Q",
     "Click the pivot, then a reference point, and drag to turn the selection. Type an angle in "
     "degrees for an exact turn around the vertical axis."},
    {"Scale", "scale.gif", "S",
     "Click the pivot, then a reference point, and drag to scale the selection. Type a factor, or "
     "x,y,z for per-axis scaling."},
    {"Tape Measure", "tape.gif", "T",
     "Click two points to measure between them. The reading stays as a guide line; hold Ctrl on "
     "the second click to keep it as a dimension that follows the project unit."},
    {"Protractor", "protractor.gif", "D",
     "Click the corner, then a point along the first edge. Move to preview the angle, then click a "
     "point along the second edge to leave the reading and a guide line."},
    {"Joint", "joint.gif", "J",
     "Hover a face to preview a joint cut at the nearest edge. Click to cut, [ or ] cycles presets, "
     "and the Joints card sets width and depth; Shift+wheel changes width and Ctrl+wheel depth."},
    {"Offset", "offset.gif", "F",
     "Click a face, then click again or type a distance. Positive grows the boundary, negative "
     "shrinks it, and every opening on the face offsets with it."},
    {"Fillet", "fillet.gif", "I",
     "Click an edge to round it between its two faces. Type a radius to adjust the preview, then "
     "click to commit; the rounded edge can be selected again later."},
    {"Text", "text.gif", "X",
     "Click the point to label, then click where the label should sit; a leader line joins them. "
     "Type the text and press Enter. Double-click a label to edit it."},
    {"Paint", "paint.gif", "B",
     "Pick a colour or finish in the Materials panel, then choose Paint and click faces to fill "
     "them. The panel's swatch is the material Paint applies."},
    {"Position Camera", "position_camera.gif", "Ctrl+Shift+C",
     "Click a point to stand the camera there while the orbit centre stays put. Escape cancels the "
     "click; the mode ends after one placement."},
    {"Look Around", "look_around.gif", "Ctrl+Shift+L",
     "Drag to turn the view from where the camera already stands. The eye stays fixed and the mode "
     "stays armed between drags until Escape or another tool."},
    {"Orbit", "orbit.gif", "Ctrl+Shift+O",
     "Drag to turn the view around its centre. The mode stays armed between drags until Escape or "
     "another tool, and works like middle-drag."},
    {"Walk", "walk.gif", "Ctrl+Shift+W",
     "Drag to walk through the model at the height above the floor under you. Ctrl runs, Shift "
     "changes height and Alt ignores collision; Escape ends the mode."},
};

}  // namespace

ToolGuideDialog::ToolGuideDialog(const QVector<QPair<QString, QString>>& shortcuts, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Tool Guide"));
    setObjectName(QStringLiteral("toolGuideDialog"));
    setModal(true);
    resize(900, 660);
    setMinimumSize(720, 480);
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#toolGuideDialog { background: @window; }"
        "QLabel#guideTitle { color: @ink; font-size: 20px; font-weight: 600; }"
        "QLabel#guideIntro { color: @muted; font-size: 12px; }"
        "QScrollArea#guideScroll { background: transparent; border: none; }"
        "QWidget#guideContents { background: transparent; }"
        "QFrame#guideCard { background: @panel; border: 1px solid @border;"
        "  border-radius: 10px; }"
        "QLabel#guideMedia { background: #ecf1f5; border: 1px solid @border;"
        "  border-radius: 8px; }"
        "QLabel#guideCardTitle { color: @ink; font-size: 16px; font-weight: 600; }"
        "QLabel#guideShortcut { color: @accent; background: @control;"
        "  border: 1px solid @border; border-radius: 5px; padding: 1px 7px;"
        "  font-size: 11px; font-weight: 600; }"
        "QLabel#guideDescription { color: @muted; font-size: 12px; }")));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 18, 22, 16);
    layout->setSpacing(10);

    auto* title = new QLabel(tr("Tool Guide"), this);
    title->setObjectName(QStringLiteral("guideTitle"));
    layout->addWidget(title);

    auto* intro = new QLabel(
        tr("Each card shows a tool's gesture and how to use it. Shortcuts come from "
           "Settings → Preferences → Key bindings."),
        this);
    intro->setObjectName(QStringLiteral("guideIntro"));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    auto* scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("guideScroll"));
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->viewport()->setStyleSheet(QStringLiteral("background: transparent;"));

    auto* contents = new QWidget(scroll);
    contents->setObjectName(QStringLiteral("guideContents"));
    auto* cardsLayout = new QVBoxLayout(contents);
    cardsLayout->setContentsMargins(0, 0, 6, 0);
    cardsLayout->setSpacing(10);
    cardsLayout->setAlignment(Qt::AlignTop);

    for (const GuideCard& card : kCards) {
        const QString name = QString::fromLatin1(card.name);
        const QString toolTitle = tr(card.name);

        auto* frame = new QFrame(contents);
        frame->setObjectName(QStringLiteral("guideCard"));
        frame->setProperty("toolName", name);
        auto* cardLayout = new QHBoxLayout(frame);
        cardLayout->setContentsMargins(12, 12, 14, 12);
        cardLayout->setSpacing(14);

        auto* media = new QLabel(frame);
        media->setObjectName(QStringLiteral("guideMedia"));
        media->setAlignment(Qt::AlignCenter);
        media->setFixedSize(240, 150);
        auto* movie = new QMovie(
            QStringLiteral(":/resources/guide/") + QString::fromLatin1(card.gif), QByteArray(),
            media);
        if (movie->isValid()) {
            media->setMovie(movie);
            movie->jumpToFrame(0);
            movies_.append(movie);
        } else {
            delete movie;
            media->setText(toolTitle);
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

        QString key = QString::fromLatin1(card.defaultKey);
        for (const QPair<QString, QString>& entry : shortcuts) {
            if (entry.first == name) {
                key = entry.second;
                break;
            }
        }
        if (!key.isEmpty()) {
            auto* shortcut = new QLabel(QKeySequence(key).toString(), frame);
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
        cardsLayout->addWidget(frame);
    }

    scroll->setWidget(contents);
    layout->addWidget(scroll, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

void ToolGuideDialog::showEvent(QShowEvent* event)
{
    for (QMovie* movie : movies_) {
        if (movie->state() == QMovie::Paused) movie->setPaused(false);
        else if (movie->state() != QMovie::Running) movie->start();
    }
    QDialog::showEvent(event);
}

void ToolGuideDialog::hideEvent(QHideEvent* event)
{
    for (QMovie* movie : movies_) {
        if (movie->state() == QMovie::Running) movie->setPaused(true);
    }
    QDialog::hideEvent(event);
}
