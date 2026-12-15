#include "ui/ToolGuideDialog.h"

#include <QDialogButtonBox>
#include <QFrame>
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
    const char* gif;
    const char* defaultKey;
    const char* description;
    wb::LucideGlyph glyph;
    bool paintBucket = false;
};

// Every tool on the palette plus the four camera modes, in the order the
// palette lists them. Each demo is a GIF bundled under resources/guide; the
// text mirrors the User Guide's tool notes in a couple of sentences.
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
     "Type a distance, or hold Alt to copy instead of move.",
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
     "and the Joints card sets width and depth; Shift+wheel changes width and Ctrl+wheel depth.",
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

}  // namespace

ToolGuideDialog::ToolGuideDialog(const QVector<QPair<QString, QString>>& shortcuts, QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Tool Guide"));
    setObjectName(QStringLiteral("toolGuideDialog"));
    setModal(true);
    resize(900, 720);
    setMinimumSize(760, 560);
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#toolGuideDialog { background: @window; }"
        "QLabel#guideTitle { color: @ink; font-size: 20px; font-weight: 600; }"
        "QLabel#guideIntro { color: @muted; font-size: 12px; }"
        "QLineEdit#guideSearch { background: @surface; color: @ink; border: 1px solid @border;"
        "  border-radius: 7px; padding: 6px 10px; }"
        "QLineEdit#guideSearch:focus { border-color: @accent; }"
        "QWidget#guideIconGrid { background: transparent; }"
        "QToolButton#guideToolButton { background: transparent; border: 1px solid transparent;"
        "  border-radius: 9px; }"
        "QToolButton#guideToolButton:hover { background: @hover; }"
        "QToolButton#guideToolButton:checked { background: @selected; border-color: @accent; }"
        "QStackedWidget#guideStack { background: transparent; }"
        "QFrame#guideCard { background: @panel; border: 1px solid @border;"
        "  border-radius: 10px; }"
        "QLabel#guideMedia { background: #ecf1f5; border: 1px solid @border;"
        "  border-radius: 8px; }"
        "QLabel#guideCardTitle { color: @ink; font-size: 16px; font-weight: 600; }"
        "QLabel#guideShortcut { color: @accent; background: @control;"
        "  border: 1px solid @border; border-radius: 5px; padding: 1px 7px;"
        "  font-size: 11px; font-weight: 600; }"
        "QLabel#guideDescription { color: @muted; font-size: 12px; }"
        "QLabel#guideEmpty { color: @muted; font-size: 12px; }")));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 18, 22, 16);
    layout->setSpacing(10);

    auto* title = new QLabel(tr("Tool Guide"), this);
    title->setObjectName(QStringLiteral("guideTitle"));
    layout->addWidget(title);

    auto* intro = new QLabel(
        tr("Pick a tool icon to see its gesture and how to use it. Shortcuts come from "
           "Settings → Preferences → Key bindings."),
        this);
    intro->setObjectName(QStringLiteral("guideIntro"));
    intro->setWordWrap(true);
    layout->addWidget(intro);

    search_ = new QLineEdit(this);
    search_->setObjectName(QStringLiteral("guideSearch"));
    search_->setPlaceholderText(tr("Search tools…"));
    search_->setClearButtonEnabled(true);
    search_->setAccessibleName(tr("Search tools"));
    layout->addWidget(search_);

    auto* gridHolder = new QWidget(this);
    gridHolder->setObjectName(QStringLiteral("guideIconGrid"));
    auto* gridRow = new QHBoxLayout(gridHolder);
    gridRow->setContentsMargins(0, 0, 0, 0);
    gridRow->setSpacing(6);
    gridRow->addStretch(1);
    auto* grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(6);
    grid->setVerticalSpacing(6);
    gridRow->addLayout(grid);
    gridRow->addStretch(1);
    layout->addWidget(gridHolder);

    stack_ = new QStackedWidget(this);
    stack_->setObjectName(QStringLiteral("guideStack"));
    layout->addWidget(stack_, 1);

    emptyLabel_ = new QLabel(tr("No tools match your search."), this);
    emptyLabel_->setObjectName(QStringLiteral("guideEmpty"));
    emptyLabel_->setAlignment(Qt::AlignCenter);
    emptyLabel_->hide();
    layout->addWidget(emptyLabel_, 1);

    constexpr int kColumns = 7;
    int index = 0;
    for (const GuideCard& card : kCards) {
        const QString name = QString::fromLatin1(card.name);
        const QString toolTitle = tr(card.name);

        QString key = QString::fromLatin1(card.defaultKey);
        for (const QPair<QString, QString>& entry : shortcuts) {
            if (entry.first == name) {
                key = entry.second;
                break;
            }
        }
        const QString shortcutText = QKeySequence(key).toString();

        auto* button = new QToolButton(gridHolder);
        button->setObjectName(QStringLiteral("guideToolButton"));
        button->setProperty("toolName", name);
        button->setCheckable(true);
        button->setAutoExclusive(true);
        button->setToolButtonStyle(Qt::ToolButtonIconOnly);
        button->setIcon(guideToolIcon(card));
        button->setIconSize(QSize(26, 26));
        button->setFixedSize(46, 46);
        button->setFocusPolicy(Qt::NoFocus);
        button->setCursor(Qt::PointingHandCursor);
        button->setAccessibleName(toolTitle);
        button->setToolTip(shortcutText.isEmpty()
                               ? toolTitle
                               : tr("%1 (%2)").arg(toolTitle, shortcutText));
        grid->addWidget(button, index / kColumns, index % kColumns);
        buttons_.append(button);
        connect(button, &QToolButton::clicked, this, [this, index] { selectTool(index); });

        auto* frame = new QFrame(stack_);
        frame->setObjectName(QStringLiteral("guideCard"));
        frame->setProperty("toolName", name);
        auto* cardLayout = new QHBoxLayout(frame);
        cardLayout->setContentsMargins(12, 12, 14, 12);
        cardLayout->setSpacing(14);

        auto* media = new QLabel(frame);
        media->setObjectName(QStringLiteral("guideMedia"));
        media->setAlignment(Qt::AlignCenter);
        media->setFixedSize(360, 225);
        auto* movie = new QMovie(
            QStringLiteral(":/resources/guide/") + QString::fromLatin1(card.gif), QByteArray(),
            media);
        if (movie->isValid()) {
            media->setMovie(movie);
            // The bundled demos are 240 x 150; draw them at 1.5x so the card
            // gives the GIF more of the window. The label's 1 px border leaves
            // 358 x 223 inside it.
            movie->setScaledSize(QSize(358, 223));
            movie->jumpToFrame(0);
            movies_.append(movie);
        } else {
            delete movie;
            movies_.append(nullptr);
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

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    connect(search_, &QLineEdit::textChanged, this, [this](const QString& text) {
        applyFilter(text);
    });

    applyFilter(QString());
}

void ToolGuideDialog::applyFilter(const QString& query)
{
    const QString needle = query.trimmed();
    int firstMatch = -1;
    bool currentStillMatches = false;
    for (int i = 0; i < buttons_.size(); ++i) {
        QToolButton* button = buttons_.at(i);
        const QString name = button->property("toolName").toString();
        const QString title = QString::fromLatin1(kCards[i].name);
        const bool matches =
            needle.isEmpty() ||
            title.contains(needle, Qt::CaseInsensitive) ||
            name.contains(needle, Qt::CaseInsensitive) ||
            tr(kCards[i].name).contains(needle, Qt::CaseInsensitive);
        button->setVisible(matches);
        if (matches) {
            if (firstMatch < 0) firstMatch = i;
            if (i == currentIndex_) currentStillMatches = true;
        }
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
