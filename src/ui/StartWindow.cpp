#include "StartWindow.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAction>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontMetrics>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIcon>
#include <QScreen>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QStyleOptionViewItem>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <algorithm>
#include <cstdlib>

#include "ProjectLibrary.h"
#include "ui/AppStyle.h"

namespace {

/// Card metrics. The card's width comes from the column; these are the parts
/// that stay fixed. The preview keeps the cached image's 16:10 shape up to a
/// cap, so a wide column shows a wider picture rather than a cropped one.
constexpr int kCardMinWidth = 210;
constexpr int kCardGap = 10;
/// Icon mode adds a little margin around each item on top of the gap; without
/// this the last card in a row can overflow and wrap on its own.
constexpr int kGridReserve = 16;
constexpr int kCardPadding = 8;
/// A single card wider than this stops reading as a card and starts looking
/// like a banner; the row simply ends there. Wide windows get another column
/// instead.
constexpr int kCardMaxWidth = 330;
constexpr int kPreviewMaxHeight = 170;
constexpr int kCardTextHeight = 56;  // gap + name + rule + detail + bottom padding
constexpr int kEmptyCardHeight = 180;
/// Roughly the heading, the section label and the window margins above the
/// first card row, plus the bottom margin. Used only to size the window to its
/// cards; a few pixels either way does not matter.
constexpr int kChromeHeight = 120;
constexpr int kMinWindowHeight = 440;
constexpr int kMaxWindowHeight = 620;
/// The header logo tile. It stands a little taller than the title's 30 px cap
/// height so the bear is readable at a glance.
constexpr int kLogoTileSize = 72;

int previewHeightForWidth(int cardWidth)
{
    const int width = std::max(1, cardWidth - 2 * kCardPadding);
    return std::clamp(width * 5 / 8, 80, kPreviewMaxHeight);
}

int cardHeightForWidth(int cardWidth)
{
    return previewHeightForWidth(cardWidth) + kCardTextHeight;
}

/// The card inside a grid cell. The cell carries a gap on its right and bottom,
/// so a row has air between cards without indenting the first one.
QRectF cardRectForItem(const QRect& itemRect)
{
    return QRectF(itemRect).adjusted(0.5, 0.5, -kCardGap, -kCardGap);
}

QRectF previewRectForCard(const QRectF& card)
{
    return QRectF(card.left() + kCardPadding, card.top() + kCardPadding,
                  card.width() - 2 * kCardPadding,
                  previewHeightForWidth(static_cast<int>(card.width())));
}

/// The check box on a card's preview, top left. Kept here so the delegate that
/// paints it and the window that hit-tests it cannot disagree about where it
/// is.
QRectF cardCheckRect(const QRect& itemRect)
{
    const QRectF preview = previewRectForCard(cardRectForItem(itemRect));
    constexpr double size = 20.0;
    constexpr double inset = 7.0;
    return QRectF(preview.left() + inset, preview.top() + inset, size, size);
}

/// The delete control in a card's preview, top right. Kept here so the
/// delegate that paints it and the window that hit-tests it cannot disagree
/// about where it is.
QRectF cardBadgeRect(const QRect& itemRect)
{
    const QRectF preview = previewRectForCard(cardRectForItem(itemRect));
    constexpr double size = 24.0;
    constexpr double inset = 7.0;
    return QRectF(preview.right() - size - inset, preview.top() + inset, size, size);
}

/// The small bin drawn in the delete control: a lid, a handle, a tapered body
/// and a slot, in the theme's ink.
void paintTrashGlyph(QPainter& painter, const QRectF& button, const QColor& ink)
{
    const QPointF centre = button.center();
    const double s = 4.4;

    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const double lid = centre.y() - s + 2.0;
    painter.drawLine(QPointF(centre.x() - s, lid), QPointF(centre.x() + s, lid));
    painter.drawLine(QPointF(centre.x() - s * 0.45, centre.y() - s - 0.4),
                     QPointF(centre.x() + s * 0.45, centre.y() - s - 0.4));
    painter.drawLine(QPointF(centre.x() - s * 0.45, centre.y() - s - 0.4),
                     QPointF(centre.x() - s * 0.45, lid));
    painter.drawLine(QPointF(centre.x() + s * 0.45, centre.y() - s - 0.4),
                     QPointF(centre.x() + s * 0.45, lid));

    const QRectF body(centre.x() - s * 0.72, lid + 1.2, s * 1.44, s * 1.7);
    painter.drawRect(body);
    painter.drawLine(QPointF(body.center().x(), body.top() + 1.4),
                     QPointF(body.center().x(), body.bottom() - 1.4));
}

/// The quiet line drawing a project with no preview shows: a cube, in the same
/// muted ink as the rest of the window's secondary text.
void paintCubePlaceholder(QPainter& painter, const QRectF& area)
{
    painter.fillRect(area, uiColors().control);

    painter.setPen(QPen(uiColors().faint, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.setBrush(Qt::NoBrush);

    const QPointF center = area.center();
    const double s = std::clamp(area.height() * 0.18, 14.0, 24.0);
    const QPolygonF top{{center.x(), center.y() - s * 0.9},
                        {center.x() + s, center.y() - s * 0.35},
                        {center.x(), center.y() + s * 0.2},
                        {center.x() - s, center.y() - s * 0.35}};
    painter.drawPolygon(top);
    painter.drawLine(QPointF(center.x() - s, center.y() - s * 0.35),
                     QPointF(center.x() - s, center.y() + s * 0.55));
    painter.drawLine(QPointF(center.x() + s, center.y() - s * 0.35),
                     QPointF(center.x() + s, center.y() + s * 0.55));
    painter.drawLine(QPointF(center.x(), center.y() + s * 0.2),
                     QPointF(center.x(), center.y() + s * 1.1));
    painter.drawLine(QPointF(center.x() - s, center.y() + s * 0.55),
                     QPointF(center.x(), center.y() + s * 1.1));
    painter.drawLine(QPointF(center.x() + s, center.y() + s * 0.55),
                     QPointF(center.x(), center.y() + s * 1.1));
}

/// Draws a project as one card: a rounded white surface with the preview
/// filling its top, then the file name and its folder and date. The card is
/// drawn to the item's own width, which is what lets a row fill the column
/// instead of leaving a gap beside the action buttons.
class ProjectCardDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /// Icon mode sizes an item from this hint rather than from the grid cell,
    /// so the width has to follow the column: otherwise a row of cards keeps a
    /// fixed narrow size and leaves the rest of the column empty. `width` is a
    /// whole grid cell; the card is drawn with the inter-card gap inside it.
    void setCellWidth(int width)
    {
        cellWidth_ = width;
    }

    /// While any card is checked, the hover delete bin steps aside so the bulk
    /// options are the way to act on the picked projects.
    void setSelectionMode(bool on)
    {
        selectionMode_ = on;
    }

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
    {
        return QSize(cellWidth_,
                     cardHeightForWidth(cellWidth_ - kCardGap) + kCardGap);
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing, true);

        const QRectF card = cardRectForItem(option.rect);
        QPainterPath rounded;
        rounded.addRoundedRect(card, 11.0, 11.0);

        const bool selected = option.state & QStyle::State_Selected;
        const bool hovered = option.state & QStyle::State_MouseOver;
        const bool checked = index.data(Qt::CheckStateRole).toInt() == Qt::Checked;
        // The same roles the rest of the interface uses, so a card is a card in
        // either theme rather than a white rectangle on a dark window. A checked
        // card keeps its ordinary surface rather than taking the blue selected
        // fill; the tick box and the softened thumbnail say it was picked.
        const UiColors& colors = uiColors();
        painter->fillPath(rounded, selected && !checked ? colors.control
                                                        : hovered ? colors.panel : colors.surface);

        // --- Preview ------------------------------------------------------
        const QRectF preview = previewRectForCard(card);
        QPainterPath previewShape;
        previewShape.addRoundedRect(preview, 7.0, 7.0);

        painter->save();
        painter->setClipPath(previewShape);
        const QImage image = index.data(Qt::DecorationRole).value<QImage>();
        if (!image.isNull()) {
            const QImage scaled = image.scaled(preview.size().toSize(),
                                               Qt::KeepAspectRatioByExpanding,
                                               Qt::SmoothTransformation);
            painter->drawImage(QPointF(preview.center().x() - scaled.width() / 2.0,
                                       preview.center().y() - scaled.height() / 2.0),
                               scaled);
        } else {
            paintCubePlaceholder(*painter, preview);
        }
        if (checked) {
            // A slight veil over the picture only: enough to read it as chosen
            // without darkening the whole card or dyeing the thumbnail blue.
            QColor veil = colors.surface;
            veil.setAlpha(80);
            painter->fillRect(preview, veil);
        }
        painter->restore();

        painter->setPen(QPen(colors.border, 1.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(previewShape);

        // --- Check box -----------------------------------------------------
        // Like the delete control, it stays out of the way until the card is
        // hovered; a checked card keeps it visible so the choice still reads
        // when the pointer moves away.
        const QRectF check = cardCheckRect(option.rect);
        if (hovered || checked) {
            QColor checkFill = checked ? colors.accent : colors.surface;
            if (!checked) checkFill.setAlpha(230);
            painter->setPen(QPen(checked ? colors.accent : colors.border, checked ? 1.0 : 1.4));
            painter->setBrush(checkFill);
            painter->drawRoundedRect(check, 4.0, 4.0);
            if (checked) {
                painter->setPen(
                    QPen(colors.accentText, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                const QPointF centre = check.center();
                painter->drawLine(QPointF(centre.x() - 4.2, centre.y() + 0.1),
                                  QPointF(centre.x() - 1.1, centre.y() + 3.2));
                painter->drawLine(QPointF(centre.x() - 1.1, centre.y() + 3.2),
                                  QPointF(centre.x() + 4.4, centre.y() - 3.3));
            }
        }

        // --- Delete control ------------------------------------------------
        // Only on a hovered card with nothing checked, so an untouched window
        // stays quiet and the bulk options take over once a project is picked.
        if (hovered && !selectionMode_) {
            const QRectF badge = cardBadgeRect(option.rect);
            QColor fill = colors.surface;
            fill.setAlpha(235);
            painter->setPen(QPen(colors.border, 1.0));
            painter->setBrush(fill);
            painter->drawRoundedRect(badge, 6.0, 6.0);
            paintTrashGlyph(*painter, badge, colors.ink);
        }

        // --- Name and folder ----------------------------------------------
        QFont nameFont = option.font;
        nameFont.setPixelSize(12);
        nameFont.setWeight(QFont::DemiBold);
        painter->setFont(nameFont);
        painter->setPen(colors.ink);
        const QRectF nameRect(preview.left(), preview.bottom() + 7, preview.width(), 17);
        painter->drawText(nameRect, Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(nameFont).elidedText(
                              index.data(Qt::DisplayRole).toString(), Qt::ElideMiddle,
                              static_cast<int>(nameRect.width())));

        QFont detailFont = option.font;
        detailFont.setPixelSize(11);
        painter->setFont(detailFont);
        painter->setPen(colors.hint);
        const QRectF detailRect(nameRect.left(), nameRect.bottom() + 1, nameRect.width(),
                                14);
        painter->drawText(detailRect, Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(detailFont).elidedText(
                              index.data(Qt::UserRole + 1).toString(), Qt::ElideRight,
                              static_cast<int>(detailRect.width())));

        painter->setPen(QPen(selected && !checked ? colors.accent : colors.border, 1.0));
        painter->setBrush(Qt::NoBrush);
        painter->drawPath(rounded);
        painter->restore();
    }

private:
    int cellWidth_ = kCardMinWidth + kCardGap;
    bool selectionMode_ = false;
};

/// The second line of a card: the folder and the last-saved date, shortened so
/// a deep path cannot push the file name off the card.
QString cardDetail(const QFileInfo& info)
{
    QString folder = info.absolutePath();
    const QString home = QDir::homePath();
    if (!home.isEmpty() && folder.startsWith(home))
        folder = QStringLiteral("~") + folder.mid(home.size());
    if (folder.size() > 32) folder = QStringLiteral("…") + folder.right(31);

    return folder + QStringLiteral("  ·  ") +
           info.lastModified().toString(QStringLiteral("d MMM yyyy"));
}

QLabel* sectionLabel(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("startSection"));
    return label;
}

/// The confirmation that guards deleting or forgetting recent projects. The
/// platform's standard Yes/Cancel buttons carry theme icons; the actions are
/// set here as plain buttons with positive and negative colour cues instead.
bool confirmRecentAction(QWidget* parent, const QString& title, const QString& text,
                         const QString& acceptText, const QString& cancelText)
{
    QMessageBox box(QMessageBox::Question, title, text,
                    QMessageBox::Yes | QMessageBox::Cancel, parent);
    box.setObjectName(QStringLiteral("confirmAction"));
    box.setDefaultButton(QMessageBox::Cancel);
    box.setEscapeButton(QMessageBox::Cancel);

    QAbstractButton* accept = box.button(QMessageBox::Yes);
    QAbstractButton* cancel = box.button(QMessageBox::Cancel);
    if (accept) {
        accept->setObjectName(QStringLiteral("confirmPositive"));
        accept->setText(acceptText);
        accept->setIcon(QIcon());
    }
    if (cancel) {
        cancel->setObjectName(QStringLiteral("confirmNegative"));
        cancel->setText(cancelText);
        cancel->setIcon(QIcon());
    }
    // The role names must be set before the sheet is polished so the buttons
    // pick up their positive and negative rules on the first show.
    box.setStyleSheet(themedStyleSheet(QStringLiteral(
        "QMessageBox#confirmAction QPushButton#confirmPositive {"
        "  background: @control; color: @success; border: 1px solid @success;"
        "  border-radius: 7px; padding: 4px 14px; font-weight: 600; }"
        "QMessageBox#confirmAction QPushButton#confirmPositive:hover {"
        "  background: @hover; }"
        "QMessageBox#confirmAction QPushButton#confirmPositive:pressed {"
        "  background: @pressed; }"
        "QMessageBox#confirmAction QPushButton#confirmNegative {"
        "  background: @control; color: @warning; border: 1px solid @warning;"
        "  border-radius: 7px; padding: 4px 14px; font-weight: 600; }"
        "QMessageBox#confirmAction QPushButton#confirmNegative:hover {"
        "  background: @hover; }"
        "QMessageBox#confirmAction QPushButton#confirmNegative:pressed {"
        "  background: @pressed; }")));
    box.exec();
    return accept && box.clickedButton() == accept;
}

/// Asks for a project name and folder before anything is created. Keeping the
/// two apart is what makes the result predictable: a name is a file name, and
/// the folder is where it lands, so the user is not expected to type a path.
class NewProjectDialog : public QDialog {
public:
    NewProjectDialog(const QString& folder, QWidget* parent)
        : QDialog(parent)
    {
        setWindowTitle(tr("New project"));
        setObjectName(QStringLiteral("newProjectDialog"));
        setModal(true);
        setMinimumWidth(480);
        setStyleSheet(themedStyleSheet(QStringLiteral(
            "#newProjectDialog { background: @window; color: @ink; }"
            "#newProjectDialog QLabel { color: @ink; }"
            "QLabel#newProjectTitle { color: @ink; font-size: 20px; font-weight: 600; }"
            "QLabel#newProjectHint { color: @hint; font-size: 12px; }"
            "QPushButton#createProject { background: @accent; color: @accentText;"
            "  border: 1px solid @accentPressed; border-radius: 8px; padding: 9px 16px;"
            "  font-weight: 600; }"
            "QPushButton#createProject:hover { background: @accentHover; }")));

        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(26, 22, 26, 20);
        layout->setSpacing(14);

        auto* title = new QLabel(tr("New project"), this);
        title->setObjectName(QStringLiteral("newProjectTitle"));
        layout->addWidget(title);

        auto* form = new QFormLayout();
        form->setContentsMargins(0, 0, 0, 0);
        form->setSpacing(9);
        name_ = new QLineEdit(tr("Untitled"), this);
        name_->selectAll();
        folder_ = new QLineEdit(folder, this);
        auto* browse = new QPushButton(tr("Browse…"), this);
        auto* folderRow = new QHBoxLayout();
        folderRow->setSpacing(8);
        folderRow->addWidget(folder_, 1);
        folderRow->addWidget(browse);
        form->addRow(tr("Name"), name_);
        form->addRow(tr("Folder"), folderRow);
        layout->addLayout(form);

        auto* hint = new QLabel(tr("The project is saved as a .wb file in this folder."), this);
        hint->setObjectName(QStringLiteral("newProjectHint"));
        hint->setWordWrap(true);
        layout->addWidget(hint);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
        auto* create = buttons->addButton(tr("Create project"), QDialogButtonBox::AcceptRole);
        create->setObjectName(QStringLiteral("createProject"));
        create->setDefault(true);
        buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
        layout->addWidget(buttons);

        connect(buttons, &QDialogButtonBox::accepted, this, &NewProjectDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, this, &NewProjectDialog::reject);
        connect(browse, &QPushButton::clicked, this, [this] {
            const QString chosen = QFileDialog::getExistingDirectory(
                this, tr("Choose a folder"), folder_->text());
            if (!chosen.isEmpty()) folder_->setText(chosen);
        });

        name_->setFocus();
    }

    QString projectPath() const { return path_; }

    void accept() override
    {
        QString name = name_->text().trimmed();
        if (name.isEmpty()) {
            warn(tr("Give the project a name."));
            return;
        }

        // A name is a file name, not a path: separators and characters the
        // platforms disagree about become dashes instead of building a folder.
        for (QChar character : QStringLiteral("/\\:*?\"<>|"))
            name.replace(character, QLatin1Char('-'));
        if (!name.endsWith(QLatin1String(".wb"), Qt::CaseInsensitive))
            name += QLatin1String(".wb");

        const QDir directory(folder_->text().trimmed());
        if (!directory.exists()) {
            warn(tr("That folder does not exist. Pick an existing folder."));
            return;
        }

        const QString candidate = directory.absoluteFilePath(name);
        if (QFileInfo::exists(candidate)) {
            warn(tr("A project called %1 already exists in that folder.").arg(name));
            return;
        }

        path_ = candidate;
        QDialog::accept();
    }

private:
    void warn(const QString& message)
    {
        QMessageBox::warning(this, tr("New project"), message);
        name_->setFocus();
        name_->selectAll();
    }

    QLineEdit* name_ = nullptr;
    QLineEdit* folder_ = nullptr;
    QString path_;
};

}  // namespace

StartWindow::StartWindow(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Workbench 3D"));
    setObjectName(QStringLiteral("startWindow"));
    setMinimumSize(720, 480);
    // The same reason as the main window: a fixed 620-tall dialog does not fit a
    // scaled laptop panel, and its buttons would sit below the screen.
    const QSize preferred(980, 620);
    if (const QScreen* screen = QGuiApplication::primaryScreen()) {
        const QRect available = screen->availableGeometry();
        if (available.isValid())
            resize(qMin(preferred.width(), available.width()),
                   qMin(preferred.height(), available.height()));
        else
            resize(preferred);
    } else {
        resize(preferred);
    }
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#startWindow { background: @window; color: @ink; }"
        "#startWindow QLabel { color: @ink; }"
        "QLabel#startTitle { color: @ink; font-size: 30px; font-weight: 600; }"
        // The tile carries its own artwork: the supplied logo_03.png is the mark
        // on a white rounded tile with a black outline, so it sits on a light
        // or a dark window alike and needs no chip behind it.
        "QLabel#startLogo { background: transparent; border: none; padding: 0px; }"
        "QLabel#startSubtitle { color: @muted; font-size: 14px; }"
        "QLabel#startSection { color: @hint; font-size: 11px; font-weight: 600;"
        "  letter-spacing: 1px; }"
        "QListWidget#recentProjects { background: transparent; border: none; padding: 0px; }"
        "QLabel#recentEmpty { color: @hint; font-size: 14px; background: @surface;"
        "  border: 1px dashed @border; border-radius: 6px; padding: 24px; }"
        "QPushButton#newProject { background: @accent; color: @accentText;"
        "  border: 1px solid @accentPressed; border-radius: 8px; padding: 11px 16px;"
        "  font-size: 14px; font-weight: 600; }"
        "QPushButton#newProject:hover { background: @accentHover; }"
        "QPushButton#newProject:pressed { background: @accentPressed; }"
        "QPushButton#openProject { padding: 9px 16px; }"
        "QPushButton#selectAllRecents { background: transparent;"
        "  border: none; color: @accent; padding: 2px 4px; font-weight: 600; }"
        "QPushButton#selectAllRecents:hover { background: @hover; }"
        "QWidget#recentSelectionOptions { background: @surface; border: 1px solid @border;"
        "  border-radius: 6px; }"
        "QLabel#recentSelectionCount { color: @muted; font-size: 12px; }"
        "QPushButton#removeSelected, QPushButton#deleteSelected { padding: 6px 10px; }"
        "QPushButton#deleteSelected { color: @warning; }"
        "QLabel#startHint { color: @hint; font-size: 12px; }"
        "QLabel#startVersion { color: @faint; font-size: 11px; }")));

    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(30, 26, 30, 24);
    outer->setSpacing(20);

    auto* heading = new QVBoxLayout();
    heading->setSpacing(1);
    auto* title = new QLabel(tr("Workbench 3D"), this);
    title->setObjectName(QStringLiteral("startTitle"));
    auto* titleRow = new QHBoxLayout();
    titleRow->setSpacing(14);
    logo_ = new QLabel(this);
    logo_->setObjectName(QStringLiteral("startLogo"));
    logo_->setFixedSize(kLogoTileSize, kLogoTileSize);
    logo_->setAlignment(Qt::AlignCenter);
    logo_->setAccessibleName(tr("Workbench 3D logo"));
    // The bundled tile is the artwork as supplied: the mark inside a white
    // rounded tile with a black outline. It is the same in both themes and does
    // not need a chip behind it.
    updateLogo();
    titleRow->addWidget(logo_, 0, Qt::AlignVCenter);
    titleRow->addWidget(title, 0, Qt::AlignVCenter);
    titleRow->addStretch(1);
    // A little air under the tile, which is taller than the title text; without
    // it the subtitle sits right against the tile's bottom outline.
    titleRow->setContentsMargins(0, 0, 0, 4);
    auto* subtitle = new QLabel(tr("Sketch in 3D: draw a shape, then push it into a solid."),
                                this);
    subtitle->setObjectName(QStringLiteral("startSubtitle"));
    heading->addLayout(titleRow);
    heading->addWidget(subtitle);
    outer->addLayout(heading);

    auto* body = new QHBoxLayout();
    body->setSpacing(22);

    // --- Recent projects --------------------------------------------------
    auto* recentColumn = new QVBoxLayout();
    recentColumn->setSpacing(9);
    recentColumn->addWidget(sectionLabel(tr("RECENT PROJECTS"), this));

    recentList_ = new QListWidget(this);
    recentList_->setObjectName(QStringLiteral("recentProjects"));
    recentList_->setAccessibleName(tr("Recent projects"));
    recentList_->setViewMode(QListView::IconMode);
    recentList_->setItemDelegate(new ProjectCardDelegate(recentList_));
    recentList_->setMovement(QListView::Static);
    recentList_->setResizeMode(QListView::Adjust);
    recentList_->setUniformItemSizes(true);
    recentList_->setWordWrap(false);
    recentList_->setSpacing(0);
    recentList_->setMouseTracking(true);
    recentList_->setSelectionMode(QAbstractItemView::SingleSelection);
    recentList_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    recentList_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    recentList_->setFrameShape(QFrame::NoFrame);

    emptyState_ = new QLabel(
        tr("No recent projects yet.\nStart a new project, or open one from your files."), this);
    emptyState_->setObjectName(QStringLiteral("recentEmpty"));
    emptyState_->setAlignment(Qt::AlignCenter);
    emptyState_->setWordWrap(true);
    emptyState_->setFixedHeight(kEmptyCardHeight);

    emptyPage_ = new QWidget(this);
    auto* emptyLayout = new QVBoxLayout(emptyPage_);
    emptyLayout->setContentsMargins(0, 0, 0, 0);
    emptyLayout->addWidget(emptyState_);
    emptyLayout->addStretch(1);

    recentStack_ = new QStackedWidget(this);
    recentStack_->addWidget(recentList_);
    recentStack_->addWidget(emptyPage_);
    recentColumn->addWidget(recentStack_, 1);

    // --- New / Open -------------------------------------------------------
    // The same section heading sits above both columns, so the first row of
    // cards and the New button start on one line.
    auto* actionColumn = new QWidget(this);
    actionColumn->setFixedWidth(248);
    auto* actionLayout = new QVBoxLayout(actionColumn);
    actionLayout->setContentsMargins(0, 0, 0, 0);
    actionLayout->setSpacing(9);

    auto* newButton = new QPushButton(tr("New project"), actionColumn);
    newButton->setObjectName(QStringLiteral("newProject"));
    newButton->setDefault(true);
    auto* openButton = new QPushButton(tr("Open project…"), actionColumn);
    openButton->setObjectName(QStringLiteral("openProject"));
    auto* hint = new QLabel(
        tr("A project holds everything you draw. Double-click a recent project to open it."),
        actionColumn);
    hint->setObjectName(QStringLiteral("startHint"));
    hint->setWordWrap(true);
    auto* version =
        new QLabel(tr("Workbench 3D %1").arg(QStringLiteral(WORKBENCH_VERSION)), actionColumn);
    version->setObjectName(QStringLiteral("startVersion"));

    actionLayout->addWidget(sectionLabel(tr("START A PROJECT"), actionColumn));
    actionLayout->addWidget(newButton);
    actionLayout->addWidget(openButton);
    // A quiet gap keeps the bulk options from crowding Open project; the
    // layout's own spacing sits on both sides of it.
    actionLayout->addSpacing(10);

    // Bulk options open below Open project once any thumbnail is checked, in
    // the same right-hand column so the cards stay untouched until then.
    selectionOptions_ = new QWidget(actionColumn);
    selectionOptions_->setObjectName(QStringLiteral("recentSelectionOptions"));
    selectionOptions_->setAttribute(Qt::WA_StyledBackground, true);
    auto* selectionLayout = new QVBoxLayout(selectionOptions_);
    selectionLayout->setContentsMargins(10, 8, 10, 8);
    selectionLayout->setSpacing(7);

    auto* countRow = new QHBoxLayout();
    countRow->setSpacing(8);
    selectionCount_ = new QLabel(selectionOptions_);
    selectionCount_->setObjectName(QStringLiteral("recentSelectionCount"));
    selectAllButton_ = new QPushButton(tr("Select all"), selectionOptions_);
    selectAllButton_->setObjectName(QStringLiteral("selectAllRecents"));
    selectAllButton_->setCursor(Qt::PointingHandCursor);
    countRow->addWidget(selectionCount_, 1);
    countRow->addWidget(selectAllButton_);

    removeSelectedButton_ = new QPushButton(tr("Remove from List"), selectionOptions_);
    removeSelectedButton_->setObjectName(QStringLiteral("removeSelected"));
    deleteSelectedButton_ = new QPushButton(tr("Delete Files…"), selectionOptions_);
    deleteSelectedButton_->setObjectName(QStringLiteral("deleteSelected"));

    selectionLayout->addLayout(countRow);
    selectionLayout->addWidget(removeSelectedButton_);
    selectionLayout->addWidget(deleteSelectedButton_);
    selectionOptions_->hide();
    actionLayout->addWidget(selectionOptions_);
    actionLayout->addStretch(1);
    actionLayout->addWidget(hint);
    actionLayout->addWidget(version);

    body->addLayout(recentColumn, 1);
    body->addWidget(actionColumn);
    outer->addLayout(body, 1);

    connect(newButton, &QPushButton::clicked, this, [this] {
        const QStringList paths = recentProjects();
        QString folder = paths.isEmpty()
                             ? QStandardPaths::writableLocation(
                                   QStandardPaths::DocumentsLocation)
                             : QFileInfo(paths.first()).absolutePath();
        if (folder.isEmpty() || !QFileInfo(folder).isDir()) folder = QDir::homePath();

        NewProjectDialog dialog(folder, this);
        if (dialog.exec() != QDialog::Accepted) return;

        selectedProject_ = dialog.projectPath();
        creatingProject_ = true;
        accept();
    });
    connect(openButton, &QPushButton::clicked, this, &StartWindow::browseForProject);
    connect(recentList_, &QListWidget::itemDoubleClicked, this, &StartWindow::openRecent);
    connect(recentList_, &QListWidget::itemActivated, this, &StartWindow::openRecent);
    connect(selectAllButton_, &QPushButton::clicked, this, [this] {
        if (checkedCount() == recentList_->count()) {
            clearCheckedItems();
        } else {
            for (int row = 0; row < recentList_->count(); ++row)
                recentList_->item(row)->setCheckState(Qt::Checked);
            recentList_->clearSelection();
            syncSelectionMode();
            recentList_->viewport()->update();
        }
    });
    connect(removeSelectedButton_, &QPushButton::clicked, this,
            [this] { requestRemoveRecent(checkedRecentPaths()); });
    connect(deleteSelectedButton_, &QPushButton::clicked, this,
            [this] { requestDeleteRecentFiles(checkedRecentPaths()); });

    recentList_->viewport()->installEventFilter(this);
    updateCardGrid();
    populateRecents();
}

bool StartWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (recentList_ && watched == recentList_->viewport()) {
        if (event->type() == QEvent::Resize) {
            // QListView can resize its viewport more than once while a window
            // enters fullscreen. Reflow after the layouts and window manager
            // have settled, or the first pass can use the old width and leave
            // the cards clipped until another interaction rebuilds the list.
            QTimer::singleShot(0, this, [this] { updateCardGrid(); });
        } else if (event->type() == QEvent::MouseButtonPress) {
            auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton) {
                QListWidgetItem* item = recentList_->itemAt(mouse->pos());
                if (item) {
                    const QRect itemRect = recentList_->visualItemRect(item);
                    if (cardCheckRect(itemRect).contains(mouse->pos())) {
                        toggleItemChecked(item);
                        return true;
                    }
                    if (selectionMode_) {
                        // Once a card is checked, a click anywhere on a card
                        // toggles its tick like a phone's selection mode
                        // rather than selecting or opening it.
                        toggleItemChecked(item);
                        return true;
                    }
                    if (cardBadgeRect(itemRect).contains(mouse->pos())) {
                        showRecentActions(item, mouse->globalPosition().toPoint());
                        return true;
                    }
                }
            }
        }
    }
    return QDialog::eventFilter(watched, event);
}

void StartWindow::updateCardGrid()
{
    const int available = recentList_->viewport()->width();
    if (available <= 0) return;

    // Cards stay large: two to a row on an ordinary window, one in a narrow
    // one, three only when there is room to spare. A card that would be wider
    // than the maximum stops there, and the extra columns are not created just
    // to fill the width.
    const int maxColumns = available >= 850 ? 3 : 2;
    int columns = (available - kGridReserve) / (kCardMinWidth + kCardGap);
    columns = std::clamp(columns, 1, maxColumns);
    const int count = recentList_->count();
    if (count > 0) columns = std::min(columns, count);

    int cellWidth = (available - kGridReserve - (columns - 1) * kCardGap) / columns;
    cellWidth = std::min(cellWidth, kCardMaxWidth);

    if (auto* delegate = static_cast<ProjectCardDelegate*>(recentList_->itemDelegate()))
        delegate->setCellWidth(cellWidth);
    recentList_->setGridSize(QSize(
        cellWidth, cardHeightForWidth(cellWidth - kCardGap) + kCardGap));

    if (columns != cardColumns_) {
        cardColumns_ = columns;
        fitHeightToCards(columns);
    }
}

void StartWindow::fitHeightToCards(int columns)
{
    // The card grid may still reflow while fullscreen or maximized, but fitting
    // its rows back into a normal-sized dialog must not undo the window state.
    if (fittingHeight_ || isFullScreen() || isMaximized()) return;

    int desired = kMinWindowHeight;
    if (recentList_ && recentStack_->currentWidget() == recentList_ &&
        recentList_->count() > 0) {
        const int rows = std::min(
            3, (recentList_->count() + columns - 1) / std::max(1, columns));
        const int options = selectionMode_ && selectionOptions_
                                ? selectionOptions_->sizeHint().height() + 9
                                : 0;
        desired = kChromeHeight + options + rows * recentList_->gridSize().height();
    }
    desired = std::clamp(desired, kMinWindowHeight, kMaxWindowHeight);
    // Cards may want more rows than the screen can show; the window itself must
    // still fit, or its bottom row is unreachable behind the screen edge.
    if (const QScreen* screen = QGuiApplication::primaryScreen())
        desired = std::min(desired, screen->availableGeometry().height());

    if (std::abs(desired - height()) <= 4) return;
    fittingHeight_ = true;
    resize(width(), desired);
    fittingHeight_ = false;
}

/// The supplied artwork has clear margin around its rounded tile. Cropping to
/// the pixels that carry ink lets the label's box be the tile itself, with no
/// empty ring inside it.
static QImage trimTransparent(const QImage& source)
{
    const QImage argb = source.convertToFormat(QImage::Format_ARGB32);
    const int width = argb.width();
    const int height = argb.height();
    constexpr int kInk = 8;

    auto rowHasInk = [&](int y) {
        const QRgb* line = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        for (int x = 0; x < width; ++x)
            if (qAlpha(line[x]) > kInk) return true;
        return false;
    };
    auto columnHasInk = [&](int x) {
        for (int y = 0; y < height; ++y)
            if (qAlpha(argb.pixel(x, y)) > kInk) return true;
        return false;
    };

    int top = 0;
    while (top < height - 1 && !rowHasInk(top)) ++top;
    int bottom = height - 1;
    while (bottom > top && !rowHasInk(bottom)) --bottom;
    int left = 0;
    while (left < width - 1 && !columnHasInk(left)) ++left;
    int right = width - 1;
    while (right > left && !columnHasInk(right)) --right;
    return argb.copy(left, top, right - left + 1, bottom - top + 1);
}

void StartWindow::updateLogo()
{
    if (!logo_) return;
    // The tile fills the label. The artwork's own margin is cropped away first,
    // so the outline sits at the edge of the box rather than inside a ring of
    // empty space.
    const QImage source(QStringLiteral(":/docs/images/logo_03.png"));
    if (source.isNull()) return;
    const QImage tile = trimTransparent(source);
    const qreal ratio = devicePixelRatioF() > 1.0 ? devicePixelRatioF() : 1.0;
    const int side = qMax(1, qRound(kLogoTileSize * ratio));
    QPixmap pixmap = QPixmap::fromImage(
        tile.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    pixmap.setDevicePixelRatio(ratio);
    logo_->setPixmap(pixmap);
}

bool StartWindow::event(QEvent* event)
{
    // A window that moves to another screen, or whose screen changes its scale,
    // has to draw the mark again: the pixmap carries the ratio it was built for.
    const bool screenChanged = event->type() == QEvent::ScreenChangeInternal;
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    const bool ratioChanged = event->type() == QEvent::DevicePixelRatioChange;
#else
    const bool ratioChanged = false;
#endif
    if (screenChanged || ratioChanged) updateLogo();
    const bool stateChanged = event->type() == QEvent::WindowStateChange;
    const bool handled = QDialog::event(event);
    if (stateChanged)
        QTimer::singleShot(0, this, [this] { updateCardGrid(); });
    return handled;
}

void StartWindow::keyPressEvent(QKeyEvent* event)
{
    if (selectionMode_ && event->key() == Qt::Key_Escape) {
        clearCheckedItems();
        return;
    }
    QDialog::keyPressEvent(event);
}

void StartWindow::toggleItemChecked(QListWidgetItem* item)
{
    if (!item) return;

    const bool checked = item->checkState() == Qt::Checked;
    item->setCheckState(checked ? Qt::Unchecked : Qt::Checked);
    // The check box carries the choice, not the list's own selection fill.
    recentList_->clearSelection();
    syncSelectionMode();
    recentList_->viewport()->update();
}

void StartWindow::clearCheckedItems()
{
    for (int row = 0; row < recentList_->count(); ++row)
        recentList_->item(row)->setCheckState(Qt::Unchecked);
    recentList_->clearSelection();
    syncSelectionMode();
    recentList_->viewport()->update();
}

void StartWindow::syncSelectionMode()
{
    const bool active = recentList_->count() > 0 && checkedCount() > 0;
    if (selectionMode_ != active) {
        selectionMode_ = active;
        if (auto* delegate = static_cast<ProjectCardDelegate*>(recentList_->itemDelegate()))
            delegate->setSelectionMode(active);
        recentList_->viewport()->update();
        fitHeightToCards(cardColumns_);
    }
    if (selectionOptions_) selectionOptions_->setVisible(active);
    updateSelectionActions();
}

int StartWindow::checkedCount() const
{
    int count = 0;
    for (int row = 0; row < recentList_->count(); ++row) {
        if (recentList_->item(row)->checkState() == Qt::Checked) ++count;
    }
    return count;
}

void StartWindow::updateSelectionActions()
{
    if (!selectionCount_ || !selectAllButton_ || !removeSelectedButton_ ||
        !deleteSelectedButton_)
        return;

    const int count = recentList_->count();
    const int checked = checkedCount();
    selectionCount_->setText(checked == 0
                                 ? tr("No projects selected")
                                 : tr("%n selected", nullptr, checked));
    selectAllButton_->setText(checked == count && count > 0 ? tr("Clear selection")
                                                             : tr("Select all"));
    selectAllButton_->setEnabled(count > 0);
    removeSelectedButton_->setEnabled(checked > 0);
    deleteSelectedButton_->setEnabled(checked > 0);
}

QStringList StartWindow::checkedRecentPaths() const
{
    QStringList paths;
    for (int row = 0; row < recentList_->count(); ++row) {
        const QListWidgetItem* item = recentList_->item(row);
        if (item && item->checkState() == Qt::Checked)
            paths.append(item->data(Qt::UserRole).toString());
    }
    return paths;
}

void StartWindow::populateRecents()
{
    recentList_->clear();

    const QStringList paths = recentProjects();
    for (const QString& path : paths) {
        const QFileInfo info(path);
        auto* item = new QListWidgetItem(info.fileName(), recentList_);
        item->setData(Qt::DecorationRole, projectPreview(path));
        item->setData(Qt::UserRole, path);
        item->setData(Qt::UserRole + 1, cardDetail(info));
        item->setCheckState(Qt::Unchecked);
        item->setToolTip(path);
        recentList_->addItem(item);
    }

    selectionMode_ = false;
    if (auto* delegate = static_cast<ProjectCardDelegate*>(recentList_->itemDelegate()))
        delegate->setSelectionMode(false);
    recentStack_->setCurrentWidget(paths.isEmpty() ? emptyPage_ : recentList_);
    updateCardGrid();
    syncSelectionMode();
    fitHeightToCards(cardColumns_);
}

void StartWindow::openRecent(QListWidgetItem* item)
{
    if (!item || selectionMode_) return;

    const QString path = item->data(Qt::UserRole).toString();
    if (path.isEmpty() || !QFileInfo::exists(path)) return;

    selectedProject_ = path;
    accept();
}

void StartWindow::showRecentActions(QListWidgetItem* item, const QPoint& globalPos)
{
    if (!item) return;

    QMenu menu(this);
    QAction* deleteFile = menu.addAction(tr("Delete File…"));
    QAction* removeProject = menu.addAction(tr("Remove from Recent Projects"));
    QAction* chosen = menu.exec(globalPos);

    const QString path = item->data(Qt::UserRole).toString();
    if (chosen == deleteFile)
        requestDeleteRecentFiles({path});
    else if (chosen == removeProject)
        requestRemoveRecent({path});
}

void StartWindow::requestRemoveRecent(const QStringList& paths)
{
    if (paths.isEmpty()) return;

    const QString text =
        paths.size() == 1
            ? tr("Remove “%1” from the recent projects?\n\nThe file stays on disk.")
                  .arg(QFileInfo(paths.first()).fileName())
            : tr("Remove %n project(s) from the recent projects?\n\nThe files stay on disk.",
                 nullptr, static_cast<int>(paths.size()));
    if (!confirmRecentAction(this, tr("Remove from Recent Projects"), text, tr("Yes"),
                             tr("Cancel")))
        return;

    for (const QString& path : paths) forgetRecentProject(path);
    populateRecents();
}

void StartWindow::requestDeleteRecentFiles(const QStringList& paths)
{
    if (paths.isEmpty()) return;

    const QString text =
        paths.size() == 1
            ? tr("Delete “%1” from disk?\n\nThis cannot be undone.")
                  .arg(QFileInfo(paths.first()).fileName())
            : tr("Delete %n project file(s) from disk?\n\nThis cannot be undone.", nullptr,
                 static_cast<int>(paths.size()));
    const QString title = paths.size() == 1 ? tr("Delete File") : tr("Delete Files");
    if (!confirmRecentAction(this, title, text, tr("Yes"), tr("Cancel"))) return;

    QStringList failed;
    for (const QString& path : paths) {
        if (QFile::remove(path) || !QFileInfo::exists(path))
            forgetRecentProject(path);
        else
            failed.append(path);
    }
    populateRecents();

    if (failed.size() == 1) {
        QMessageBox::warning(this, tr("Delete File"),
                             tr("Could not delete “%1”.")
                                 .arg(QFileInfo(failed.first()).fileName()));
    } else if (!failed.isEmpty()) {
        QStringList names;
        for (const QString& path : failed) names.append(QFileInfo(path).fileName());
        QMessageBox::warning(this, tr("Delete Files"),
                             tr("Could not delete: %1").arg(names.join(QStringLiteral(", "))));
    }
}

void StartWindow::browseForProject()
{
    const QStringList paths = recentProjects();
    const QString folder = paths.isEmpty() ? QString()
                                           : QFileInfo(paths.first()).absolutePath();
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Open Workbench 3D or SketchUp Document"), folder,
        tr("Workbench & SketchUp (*.wb *.skp);;Workbench 3D documents (*.wb);;SketchUp models (*.skp);;All files (*)"));
    if (path.isEmpty()) return;

    selectedProject_ = path;
    accept();
}
