#include "StockLayoutWindow.h"

#include "ui/AppStyle.h"
#include "ui/Kerf.h"
#include "ui/PdfReportStyle.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStringList>
#include <QTableWidget>
#include <QTransform>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "model/document.h"
#include "model/parts.h"
#include "tools/tools.h"
#include "units/units.h"

namespace {

QColor mixColor(const QColor& a, const QColor& b, double t)
{
    return QColor::fromRgbF(static_cast<float>(a.redF() + (b.redF() - a.redF()) * t),
                            static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * t),
                            static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * t));
}

QColor stockFillColor()
{
    const UiColors& colors = uiColors();
    if (appTheme() == Theme::Dark) return mixColor(colors.surface, colors.ink, 0.13);
    return QColor(238, 242, 248);
}

QColor stockOutlineColor()
{
    const UiColors& colors = uiColors();
    if (appTheme() == Theme::Dark) return mixColor(colors.surface, colors.ink, 0.42);
    return colors.border;
}

/// A distinct colour for the piece row at `index`: the hue steps by the golden
/// ratio, so neighbouring rows land far apart on the wheel.
QColor pieceColor(int index, bool print = false)
{
    const int i = std::max(0, index);
    double hue = std::fmod(0.07 + static_cast<double>(i) * 0.6180339887498949, 1.0);
    if (hue < 0.0) hue += 1.0;
    const bool dark = !print && appTheme() == Theme::Dark;
    return QColor::fromHsvF(hue, dark ? 0.32 : 0.34, dark ? 0.80 : 0.72);
}

/// Label ink that stays readable on `fill`.
QColor textOn(const QColor& fill)
{
    const auto linear = [](double c) {
        return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
    };
    const double luminance = 0.2126 * linear(fill.redF()) + 0.7152 * linear(fill.greenF()) +
                             0.0722 * linear(fill.blueF());
    return luminance > 0.22 ? QColor(16, 22, 34) : QColor(255, 255, 255);
}

double parseMetres(const QString& text, wb::Unit unit)
{
    double metres = 0.0;
    if (!wb::parseLength(text.trimmed().toStdString(), unit, false, &metres)) return 0.0;
    return metres;
}

QString csvField(const QString& text)
{
    if (!text.contains(QLatin1Char(',')) && !text.contains(QLatin1Char('"')) &&
        !text.contains(QLatin1Char('\n')) && !text.contains(QLatin1Char('\r')))
        return text;
    QString quoted = text;
    quoted.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QStringLiteral("\"%1\"").arg(quoted);
}

QString materialLabel(const QString& stockName, double stockLength, wb::Unit unit)
{
    const QString length = QString::fromStdString(wb::formatLength(stockLength, unit));
    const QString name = stockName.trimmed();
    return name.isEmpty() ? length : name + QStringLiteral(" · ") + length;
}

QString sectionLabel(double width, double thickness, wb::Unit unit)
{
    if (!(width > 0.0) || !(thickness > 0.0)) return {};
    return QString::fromStdString(wb::formatLength(width, unit)) +
           QStringLiteral(" × ") +
           QString::fromStdString(wb::formatLength(thickness, unit));
}

QString statusLabel(bool inStock)
{
    return inStock ? QCoreApplication::translate("StockLayoutWindow", "In stock")
                   : QCoreApplication::translate("StockLayoutWindow", "Need to buy");
}

/// The pieces on one board, with repeated copies grouped: "2 × 400 mm (Rail)".
QString boardPiecesText(const wb::CutPlan& plan, int board,
                        const std::vector<wb::CutItem>& items, wb::Unit unit)
{
    struct Entry {
        int item = -1;
        double length = 0.0;
        int count = 0;
    };
    std::vector<Entry> entries;
    for (const wb::CutPlacement& placement : plan.placements) {
        if (placement.board != board) continue;
        bool found = false;
        for (Entry& entry : entries) {
            if (entry.item != placement.item || std::fabs(entry.length - placement.length) > 1e-9)
                continue;
            ++entry.count;
            found = true;
            break;
        }
        if (!found) entries.push_back(Entry{placement.item, placement.length, 1});
    }
    QStringList parts;
    for (const Entry& entry : entries) {
        const QString name = entry.item >= 0 && entry.item < static_cast<int>(items.size())
                                 ? QString::fromStdString(
                                       items[static_cast<std::size_t>(entry.item)].name)
                                 : QCoreApplication::translate("StockLayoutWindow", "Piece");
        const QString length = QString::fromStdString(wb::formatLength(entry.length, unit));
        if (entry.count > 1)
            parts.append(QStringLiteral("%1 × %2 (%3)").arg(entry.count).arg(length, name));
        else
            parts.append(QStringLiteral("%1 (%2)").arg(length, name));
    }
    return parts.join(QStringLiteral(", "));
}

/// Draws one stock board as a strip to scale: each cut piece is a coloured
/// segment whose depth reflects its width within the stock section, the kerf
/// stays as a gap between pieces, and the remaining offcut is labelled at the
/// right end. The same drawing serves the window's canvas and the PDF layout.
/// `print` uses fixed light colours and no theme backdrop.
void drawStockPlan(QPainter& painter, const QRectF& area, const wb::CutPlan& plan, int board,
                   const std::vector<wb::CutItem>& items, const QString& stockName,
                   double stockLength, wb::Unit unit, bool print)
{
    painter.setRenderHint(QPainter::Antialiasing, true);
    const UiColors& colors = uiColors();
    const QColor ink = print ? QColor(17, 24, 39) : colors.ink;
    const QColor muted = print ? QColor(90, 98, 112) : colors.muted;
    const QColor stockFill = print ? QColor(238, 242, 248) : stockFillColor();
    const QColor stockOutline = print ? QColor(120, 130, 145) : stockOutlineColor();
    const QColor warning = print ? QColor(140, 75, 15) : colors.warning;

    const QRectF fitArea = print ? area : area.adjusted(24.0, 20.0, -24.0, -20.0);
    if (fitArea.width() < 80.0 || fitArea.height() < 50.0) return;

    QFont baseFont = painter.font();
    baseFont.setPixelSize(print ? 11 : 12);
    painter.setFont(baseFont);

    if (items.empty()) {
        painter.setPen(muted);
        painter.drawText(fitArea, Qt::AlignCenter | Qt::TextWordWrap,
                         QCoreApplication::translate("StockLayoutWindow",
                                                     "Add a piece to see the cuts here."));
        return;
    }
    if (plan.boardCount == 0) {
        painter.setPen(muted);
        painter.drawText(fitArea, Qt::AlignCenter | Qt::TextWordWrap,
                         QCoreApplication::translate("StockLayoutWindow",
                                                     "Nothing fits on this stock."));
        return;
    }
    if (!(stockLength > 0.0) || board < 0 || board >= plan.boardCount) return;

    const bool inStock = plan.boardInStock(board);
    QFont headingFont = baseFont;
    headingFont.setPixelSize(print ? 10 : 11);
    headingFont.setBold(true);
    painter.setFont(headingFont);
    const QString title =
        QCoreApplication::translate("StockLayoutWindow", "Board %1 of %2")
            .arg(board + 1)
            .arg(plan.boardCount) +
        QStringLiteral(" · ") + statusLabel(inStock);
    const QString material = materialLabel(stockName, stockLength, unit);
    painter.setPen(inStock ? ink : warning);
    painter.drawText(QRectF(fitArea.left(), fitArea.top(), fitArea.width() * 0.62, 16.0),
                     Qt::AlignLeft | Qt::AlignVCenter, title);
    painter.setPen(muted);
    painter.drawText(QRectF(fitArea.left() + fitArea.width() * 0.38, fitArea.top(),
                            fitArea.width() * 0.62, 16.0),
                     Qt::AlignRight | Qt::AlignVCenter, material);

    // Room for the nominal width dimension on the right and the length
    // dimensions below the board.
    const double rightSpace = plan.stockWidth > 0.0 && plan.stockThickness > 0.0 ? 92.0 : 42.0;
    const double bottomSpace = 36.0;
    const double usableWidth = std::max(10.0, fitArea.width() - rightSpace);
    const double usableHeight = std::max(20.0, fitArea.height() - 18.0 - bottomSpace);
    const double barHeight =
        std::min(print ? 74.0 : 100.0, std::max(36.0, usableHeight * 0.62));
    const double left = fitArea.left() + 8.0;
    const double width = std::max(10.0, usableWidth - 16.0);
    const double top = fitArea.top() + 18.0 + std::max(0.0, (usableHeight - barHeight) * 0.35);
    const QRectF bar(left, top, width, barHeight);

    painter.setPen(QPen(inStock ? stockOutline : warning, inStock ? 1.6 : 2.0));
    painter.setBrush(stockFill);
    painter.drawRect(bar);

    painter.save();
    painter.setClipRect(bar);
    const double scale = width / stockLength;
    double boardUsedLength = 0.0;
    double boardUsedVolume = 0.0;
    for (const wb::CutPlacement& placement : plan.placements) {
        if (placement.board != board) continue;
        boardUsedLength += placement.length;
        const double pieceWidth = placement.width > 0.0 ? placement.width : plan.stockWidth;
        const double pieceThickness =
            placement.thickness > 0.0 ? placement.thickness : plan.stockThickness;
        boardUsedVolume += placement.length * pieceWidth * pieceThickness;
        const double pieceHeight = plan.stockWidth > 0.0
                                       ? barHeight * std::clamp(pieceWidth / plan.stockWidth, 0.0,
                                                                1.0)
                                       : barHeight;
        const double pieceTop = plan.stockWidth > 0.0
                                    ? top + barHeight *
                                                std::clamp(placement.widthOffset /
                                                               plan.stockWidth,
                                                           0.0, 1.0)
                                    : top;
        const QRectF pieceRect(left + placement.start * scale,
                               pieceTop,
                               placement.length * scale, pieceHeight);
        const QColor fill = pieceColor(placement.item, print);
        painter.setPen(QPen(fill.darker(150), 1.2));
        painter.setBrush(fill);
        painter.drawRoundedRect(pieceRect.adjusted(0.5, 0.5, -0.5, -0.5), 2.0, 2.0);
        if (pieceRect.width() > 30.0 && pieceRect.height() > 20.0) {
            QFont labelFont = baseFont;
            labelFont.setPixelSize(print ? 9 : 10);
            painter.setFont(labelFont);
            painter.setPen(textOn(fill));
            const QString name =
                placement.item >= 0 && placement.item < static_cast<int>(items.size())
                    ? QStringLiteral("#%1 %2")
                          .arg(placement.item + 1)
                          .arg(QString::fromStdString(
                              items[static_cast<std::size_t>(placement.item)].name))
                    : QString();
            const QFontMetricsF metrics(labelFont);
            const QString fitted = metrics.elidedText(name, Qt::ElideRight, pieceRect.width() - 6.0);
            painter.drawText(pieceRect, Qt::AlignCenter, fitted);
            painter.setFont(baseFont);
        }
    }
    const double offcut = plan.boardOffcut(board);
    if (offcut > 1e-9) {
        const double end = stockLength - offcut;
        const double offLeft = left + end * scale;
        const double offWidth = width - end * scale;
        const double boardWaste =
            stockLength > 0.0
                ? std::max(0.0, 1.0 -
                                    (plan.stockWidth > 0.0 && plan.stockThickness > 0.0
                                         ? boardUsedVolume /
                                               (stockLength * plan.stockWidth *
                                                plan.stockThickness)
                                         : boardUsedLength / stockLength))
                : 0.0;
        QColor wasteFill = warning;
        wasteFill.setAlpha(print ? 45 : 38);
        painter.setPen(QPen(warning, 1.0, Qt::DashLine));
        painter.setBrush(QBrush(wasteFill, Qt::BDiagPattern));
        painter.drawRect(QRectF(offLeft, top, offWidth, barHeight).adjusted(0.5, 0.5, -0.5, -0.5));
        if (offWidth > 48.0) {
            QFont labelFont = baseFont;
            labelFont.setPixelSize(print ? 9 : 10);
            painter.setFont(labelFont);
            painter.setPen(muted);
            const QString label =
                QCoreApplication::translate("StockLayoutWindow", "Offcut: %1 · Waste %2 %")
                    .arg(QString::fromStdString(wb::formatLength(offcut, unit)),
                         QString::number(boardWaste * 100.0, 'f', 1));
            painter.drawText(QRectF(offLeft + 2.0, top, offWidth - 4.0, barHeight),
                             Qt::AlignCenter, label);
        }
    }
    painter.restore();

    // Size indicators: a dimension line under each piece, the overall stock
    // length under the board, and the nominal section on the right edge.
    QFont dimFont = baseFont;
    dimFont.setPixelSize(print ? 8 : 10);
    painter.setFont(dimFont);
    painter.setPen(QPen(muted, 1.0));
    const auto drawLengthDimension = [&](double x0, double x1, double lineY,
                                         const QString& text) {
        if (x1 - x0 < 2.0) return;
        const double tick = 3.0;
        painter.drawLine(QPointF(x0, bar.bottom()), QPointF(x0, lineY + tick));
        painter.drawLine(QPointF(x1, bar.bottom()), QPointF(x1, lineY + tick));
        const double mid = (x0 + x1) * 0.5;
        const QFontMetricsF metrics(dimFont);
        const double textWidth = metrics.horizontalAdvance(text);
        if (x1 - x0 > textWidth + 8.0) {
            const double gap = textWidth * 0.5 + 3.0;
            painter.drawLine(QPointF(x0, lineY), QPointF(mid - gap, lineY));
            painter.drawLine(QPointF(mid + gap, lineY), QPointF(x1, lineY));
            painter.drawText(QRectF(mid - gap, lineY - 7.0, gap * 2.0, 14.0),
                             Qt::AlignCenter, text);
        } else {
            painter.drawLine(QPointF(x0, lineY), QPointF(x1, lineY));
            painter.drawText(QRectF(mid - 30.0, lineY + 2.0, 60.0, 12.0), Qt::AlignCenter,
                             text);
        }
    };
    const double pieceDimY = bar.bottom() + 13.0;
    for (const wb::CutPlacement& placement : plan.placements) {
        if (placement.board != board) continue;
        const double x0 = left + placement.start * scale;
        const double x1 = x0 + placement.length * scale;
        if (x1 - x0 < 24.0) continue;
        drawLengthDimension(x0, x1, pieceDimY,
                            QString::fromStdString(
                                wb::formatLength(placement.length, unit)));
    }
    drawLengthDimension(left, left + width, bar.bottom() + 30.0,
                        QString::fromStdString(wb::formatLength(stockLength, unit)));

    const QString section = sectionLabel(plan.stockWidth, plan.stockThickness, unit);
    if (!section.isEmpty()) {
        const double xDim = bar.right() + 14.0;
        painter.setPen(QPen(muted, 1.0));
        painter.drawLine(QPointF(bar.right(), bar.top()), QPointF(xDim + 4.0, bar.top()));
        painter.drawLine(QPointF(bar.right(), bar.bottom()),
                         QPointF(xDim + 4.0, bar.bottom()));
        painter.drawLine(QPointF(xDim, bar.top()), QPointF(xDim, bar.bottom()));
        painter.save();
        painter.translate(xDim + 10.0, bar.center().y());
        painter.rotate(-90.0);
        painter.drawText(QRectF(-120.0, -7.0, 240.0, 14.0), Qt::AlignCenter, section);
        painter.restore();

        // A small end-on cross-section view shows how the planner uses both
        // stock dimensions. Repeated cuts through one lane overlay naturally.
        const double profileScale = 38.0 / std::max(plan.stockWidth, plan.stockThickness);
        const double profileWidth = plan.stockWidth * profileScale;
        const double profileHeight = plan.stockThickness * profileScale;
        const QRectF profile(bar.right() + 42.0,
                             bar.center().y() - profileHeight * 0.5,
                             profileWidth, profileHeight);
        painter.setPen(QPen(stockOutline, 0.9));
        painter.setBrush(stockFill);
        painter.drawRect(profile);
        painter.save();
        painter.setClipRect(profile);
        for (const wb::CutPlacement& placement : plan.placements) {
            if (placement.board != board) continue;
            const double pieceWidth =
                placement.width > 0.0 ? placement.width : plan.stockWidth;
            const double pieceThickness =
                placement.thickness > 0.0 ? placement.thickness : plan.stockThickness;
            const QRectF pieceSection(
                profile.left() + placement.widthOffset * profileScale,
                profile.top() + placement.thicknessOffset * profileScale,
                pieceWidth * profileScale, pieceThickness * profileScale);
            const QColor fill = pieceColor(placement.item, print);
            painter.setPen(QPen(fill.darker(150), 0.7));
            painter.setBrush(fill);
            painter.drawRect(pieceSection);
        }
        painter.restore();
    }
}

}  // namespace

class StockCanvas : public QWidget {
public:
    explicit StockCanvas(QWidget* parent = nullptr) : QWidget(parent)
    {
        setObjectName(QStringLiteral("stockCanvas"));
        setMinimumSize(320, 180);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void setPlanData(const wb::CutPlan& plan, double stockLength, const QString& stockName,
                     const std::vector<wb::CutItem>& items, wb::Unit unit)
    {
        plan_ = plan;
        stockLength_ = stockLength;
        stockName_ = stockName;
        items_ = items;
        unit_ = unit;
        const int boards = std::max(1, plan_.boardCount);
        setMinimumHeight(std::max(180, boards * 160));
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), uiColors().surface);
        if (plan_.boardCount <= 0) {
            drawStockPlan(painter, QRectF(rect()), plan_, 0, items_, stockName_, stockLength_,
                          unit_, false);
            return;
        }
        const double rowHeight = static_cast<double>(height()) / plan_.boardCount;
        for (int board = 0; board < plan_.boardCount; ++board) {
            const QRectF band(0.0, board * rowHeight, width(), rowHeight);
            drawStockPlan(painter, band, plan_, board, items_, stockName_, stockLength_, unit_,
                          false);
        }
    }

private:
    wb::CutPlan plan_;
    double stockLength_ = 0.0;
    QString stockName_;
    std::vector<wb::CutItem> items_;
    wb::Unit unit_ = wb::Unit::Millimeter;
};

/// A thin bar that shows the used share of the stock against the waste share.
class WasteBar : public QWidget {
public:
    explicit WasteBar(QWidget* parent = nullptr) : QWidget(parent)
    {
        setObjectName(QStringLiteral("stockWasteBar"));
        setFixedHeight(10);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setToolTip(QCoreApplication::translate(
            "StockLayoutWindow",
            "Share of the stock used by pieces. The rest is waste: kerf and offcuts."));
    }

    void setUsedFraction(double fraction)
    {
        used_ = std::clamp(fraction, 0.0, 1.0);
        active_ = true;
        update();
    }

    void clear()
    {
        used_ = 0.0;
        active_ = false;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const UiColors& colors = uiColors();
        const QRectF track = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const double radius = track.height() * 0.5;
        painter.setPen(Qt::NoPen);
        if (!active_) {
            painter.setBrush(mixColor(colors.surface, colors.ink, 0.10));
            painter.drawRoundedRect(track, radius, radius);
            return;
        }
        painter.setBrush(mixColor(colors.surface, colors.warning, 0.55));
        painter.drawRoundedRect(track, radius, radius);
        const double usedWidth = track.width() * used_;
        if (usedWidth > 1.0) {
            painter.setBrush(mixColor(colors.surface, colors.ink, 0.55));
            painter.drawRoundedRect(QRectF(track.left(), track.top(), usedWidth, track.height()),
                                    radius, radius);
        }
    }

private:
    double used_ = 0.0;
    bool active_ = false;
};

namespace {

bool writeStockPlanPdf(const wb::CutPlan& plan, const std::vector<wb::CutItem>& items,
                       const QString& stockName, double stockLength, double kerf,
                       wb::Unit unit, const QString& projectName, const QString& path,
                       std::string* error)
{
    const auto fail = [error](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (items.empty()) return fail("Add a piece before exporting a layout.");
    if (!(stockLength > 0.0)) return fail("The stock length must be positive.");

    QPdfWriter writer(path);
    const double pageW = 842.0;
    const double pageH = 595.0;
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageOrientation(QPageLayout::Landscape);
    writer.setResolution(300);
    writer.setPageMargins(QMarginsF(0.0, 0.0, 0.0, 0.0));
    const QString title = projectName.trimmed().isEmpty()
                              ? QStringLiteral("Linear Stock")
                              : projectName.trimmed() + QStringLiteral(" — Linear Stock");
    writer.setTitle(title);
    writer.setCreator(QStringLiteral("Workbench 3D"));

    QPainter painter;
    if (!painter.begin(&writer)) return fail("Could not create the PDF file.");
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    const double scaleX = writer.width() / pageW;
    const double scaleY = writer.height() / pageH;
    const QColor ink = wb::ui::pdf::ink();
    const QColor muted = wb::ui::pdf::muted();
    const QColor warning(140, 75, 15);
    const QColor rule = wb::ui::pdf::rule();
    const int boards = std::max(1, plan.boardCount);
    const auto qLength = [unit](double metres) {
        return QString::fromStdString(wb::formatLength(metres, unit));
    };
    const bool hasUnplaced = !plan.unplaced.empty();
    const QString sectionText = sectionLabel(plan.stockWidth, plan.stockThickness, unit);

    // The first pages are the cut list table, then one page per board.
    const double tableTop = 158.0;
    const double headerHeight = 26.0;
    const double rowHeight = 28.0;
    const double footerLineY = 569.0;
    const int rowsPerPage = std::min(
        15, std::max(1, static_cast<int>((footerLineY - 14.0 - tableTop - headerHeight) / rowHeight)));
    const int rowCount = static_cast<int>(items.size());
    const int tablePages = std::max(1, (rowCount + rowsPerPage - 1) / rowsPerPage);
    const int totalPages = tablePages + boards;

    QFont bodyFont = painter.font();
    bodyFont.setPixelSize(9);
    bodyFont.setBold(false);
    QFont tableFont = painter.font();
    tableFont.setPixelSize(12);
    tableFont.setBold(false);

    const QString reportDetails = QCoreApplication::translate("StockLayoutWindow", "Stock: %1")
                                      .arg(materialLabel(stockName, stockLength, unit)) +
                                  (sectionText.isEmpty() ? QString() : QStringLiteral("  ·  ") +
                                      QCoreApplication::translate("StockLayoutWindow", "Section %1")
                                          .arg(sectionText)) +
                                  QStringLiteral("  ·  ") +
                                  QCoreApplication::translate("StockLayoutWindow", "Kerf %1")
                                      .arg(wb::formatKerf(kerf, unit));
    const auto beginPage = [&](int pageIndex) -> bool {
        if (pageIndex > 0 && !writer.newPage()) return false;
        painter.setWorldTransform(QTransform::fromScale(scaleX, scaleY));
        painter.fillRect(QRectF(0.0, 0.0, pageW, pageH), Qt::white);
        wb::ui::pdf::drawHeader(painter, pageW, title,
                                QCoreApplication::translate("StockLayoutWindow", "Linear stock"),
                                reportDetails);
        return true;
    };
    const auto drawFooter = [&](int pageIndex) {
        wb::ui::pdf::drawFooter(painter, pageW, pageH, title, pageIndex + 1, totalPages);
    };

    // Cut list table: one row per listed piece with its ID, sizes, quantity and
    // the boards it is cut from.
    struct Column {
        double x = 0.0;
        double width = 0.0;
        Qt::Alignment align = Qt::AlignLeft;
        QString label;
    };
    const Column columns[] = {
        {36.0, 40.0, Qt::AlignLeft | Qt::AlignVCenter,
         QCoreApplication::translate("StockLayoutWindow", "ID")},
        {76.0, 240.0, Qt::AlignLeft | Qt::AlignVCenter,
         QCoreApplication::translate("StockLayoutWindow", "Piece")},
        {316.0, 105.0, Qt::AlignRight | Qt::AlignVCenter,
         QCoreApplication::translate("StockLayoutWindow", "Length")},
        {421.0, 95.0, Qt::AlignRight | Qt::AlignVCenter,
         QCoreApplication::translate("StockLayoutWindow", "Width")},
        {516.0, 95.0, Qt::AlignRight | Qt::AlignVCenter,
         QCoreApplication::translate("StockLayoutWindow", "Thickness")},
        {611.0, 50.0, Qt::AlignRight | Qt::AlignVCenter,
         QCoreApplication::translate("StockLayoutWindow", "Qty")},
        {661.0, 145.0, Qt::AlignLeft | Qt::AlignVCenter,
         QCoreApplication::translate("StockLayoutWindow", "Boards")},
    };
    const double tableLeft = 36.0;
    const double tableWidth = pageW - 72.0;
    for (int tablePage = 0; tablePage < tablePages; ++tablePage) {
        if (!beginPage(tablePage)) {
            painter.end();
            QFile::remove(path);
            return fail("Could not add a page to the PDF file.");
        }
        wb::ui::pdf::drawMetrics(painter, pageW, 101.0,
                                 {{QCoreApplication::translate("StockLayoutWindow", "Boards needed"),
                                   QString::number(plan.boardCount)},
                                  {QCoreApplication::translate("StockLayoutWindow", "In stock"),
                                   QString::number(plan.inStockCount())},
                                  {QCoreApplication::translate("StockLayoutWindow", "To buy"),
                                   QString::number(plan.extraCount())},
                                  {QCoreApplication::translate("StockLayoutWindow", "Waste"),
                                   QString::number(plan.waste() * 100.0, 'f', 1) +
                                       QStringLiteral(" %")}});

        painter.setPen(Qt::NoPen);
        painter.setBrush(wb::ui::pdf::panel());
        painter.drawRoundedRect(QRectF(tableLeft, tableTop, tableWidth, headerHeight), 3.0, 3.0);
        QFont headFont = tableFont;
        headFont.setBold(true);
        painter.setFont(headFont);
        painter.setPen(ink);
        for (const Column& column : columns) {
            painter.drawText(QRectF(column.x + 4.0, tableTop, column.width - 8.0, headerHeight),
                             column.align, column.label);
        }
        painter.setPen(QPen(rule, 0.8));
        painter.drawLine(QPointF(tableLeft, tableTop), QPointF(tableLeft + tableWidth, tableTop));
        painter.drawLine(QPointF(tableLeft, tableTop + headerHeight),
                         QPointF(tableLeft + tableWidth, tableTop + headerHeight));

        const int rowStart = tablePage * rowsPerPage;
        const int rowEnd = std::min(rowCount, rowStart + rowsPerPage);
        const QFontMetricsF metrics(tableFont);
        double y = tableTop + headerHeight;
        for (int index = rowStart; index < rowEnd; ++index) {
            const wb::CutItem& item = items[static_cast<std::size_t>(index)];
            if ((index - rowStart) % 2 == 1) {
                painter.fillRect(QRectF(tableLeft, y, tableWidth, rowHeight),
                                 wb::ui::pdf::rowAlternate());
            }
            painter.setFont(tableFont);
            // Colour swatch matching the piece colour on the board pages.
            const QColor fill = pieceColor(index, true);
            painter.setPen(QPen(fill.darker(150), 0.6));
            painter.setBrush(fill);
            painter.drawRoundedRect(QRectF(columns[0].x + 5.0, y + 7.0, 14.0, 14.0), 2.0, 2.0);
            painter.setPen(ink);
            painter.drawText(QRectF(columns[0].x + 24.0, y, columns[0].width - 24.0, rowHeight),
                             columns[0].align, QString::number(index + 1));
            const QString name = QString::fromStdString(item.name);
            const QString fitted =
                metrics.elidedText(name, Qt::ElideRight, columns[1].width - 8.0);
            painter.drawText(QRectF(columns[1].x + 4.0, y, columns[1].width - 8.0, rowHeight),
                             columns[1].align, fitted);
            const QString values[] = {
                qLength(item.length),
                item.width > 0.0 ? qLength(item.width) : QStringLiteral("—"),
                item.thickness > 0.0 ? qLength(item.thickness) : QStringLiteral("—"),
                QString::number(std::max(1, item.quantity)),
            };
            for (int column = 2; column <= 5; ++column) {
                painter.drawText(QRectF(columns[column].x + 4.0, y,
                                        columns[column].width - 8.0, rowHeight),
                                 columns[column].align, values[column - 2]);
            }
            std::vector<int> itemBoards;
            for (const wb::CutPlacement& placement : plan.placements) {
                if (placement.item != index) continue;
                if (std::find(itemBoards.begin(), itemBoards.end(), placement.board) ==
                    itemBoards.end())
                    itemBoards.push_back(placement.board);
            }
            std::sort(itemBoards.begin(), itemBoards.end());
            QString boardsText;
            if (itemBoards.empty()) {
                painter.setPen(warning);
                boardsText = QCoreApplication::translate("StockLayoutWindow", "Not fitting");
            } else {
                painter.setPen(ink);
                QStringList numbers;
                for (int board : itemBoards) numbers.append(QString::number(board + 1));
                boardsText = numbers.join(QStringLiteral(", "));
            }
            painter.drawText(QRectF(columns[6].x + 4.0, y, columns[6].width - 8.0, rowHeight),
                             columns[6].align, boardsText);
            painter.setPen(QPen(rule, 0.6));
            painter.drawLine(QPointF(tableLeft, y + rowHeight),
                             QPointF(tableLeft + tableWidth, y + rowHeight));
            y += rowHeight;
        }
        drawFooter(tablePage);
    }

    for (int board = 0; board < boards; ++board) {
        const int pageIndex = tablePages + board;
        if (!beginPage(pageIndex)) {
            painter.end();
            QFile::remove(path);
            return fail("Could not add a page to the PDF file.");
        }

        const bool currentExtra = board < plan.boardCount && !plan.boardInStock(board);
        double bottomReserve = 58.0;
        if (currentExtra) bottomReserve += 16.0;
        if (hasUnplaced) bottomReserve += 28.0;

        painter.setFont(bodyFont);
        painter.setPen(muted);
        const bool inStock = board < plan.boardCount && plan.boardInStock(board);
        QString details = QCoreApplication::translate("StockLayoutWindow",
                                                       "Board %1 of %2  ·  %3")
                              .arg(board + 1)
                              .arg(boards)
                              .arg(statusLabel(inStock));
        if (!sectionText.isEmpty()) {
            details += QStringLiteral("  ·  ") +
                       QCoreApplication::translate("StockLayoutWindow", "Section %1")
                           .arg(sectionText);
        }
        details += QStringLiteral("  ·  ") +
                   QCoreApplication::translate("StockLayoutWindow", "Kerf %1")
                       .arg(wb::formatKerf(kerf, unit));
        details += QStringLiteral("  ·  ") +
                   QCoreApplication::translate("StockLayoutWindow", "Waste %1 %")
                       .arg(QString::number(plan.waste() * 100.0, 'f', 1));
        painter.setFont(bodyFont);
        painter.setPen(muted);
        painter.drawText(QRectF(36.0, 98.0, pageW - 72.0, 16.0),
                         Qt::AlignLeft | Qt::AlignVCenter, details);

        const QRectF sheetArea(36.0, 122.0, pageW - 72.0, pageH - 122.0 - bottomReserve);
        drawStockPlan(painter, sheetArea, plan, board, items, stockName, stockLength, unit, true);

        double y = pageH - bottomReserve + 4.0;
        if (board < plan.boardCount) {
            int piecesOnBoard = 0;
            for (const wb::CutPlacement& placement : plan.placements)
                if (placement.board == board) ++piecesOnBoard;
            painter.setFont(bodyFont);
            painter.setPen(muted);
            const QString summary =
                QCoreApplication::translate("StockLayoutWindow",
                                            "Pieces on this board: %1  ·  Offcut: %2")
                    .arg(piecesOnBoard)
                    .arg(qLength(plan.boardOffcut(board)));
            painter.drawText(QRectF(36.0, y, pageW - 72.0, 14.0),
                             Qt::AlignLeft | Qt::AlignVCenter, summary);
            y += 16.0;
            if (currentExtra) {
                painter.setPen(warning);
                const QString buy =
                    QCoreApplication::translate("StockLayoutWindow", "Need another %1")
                        .arg(materialLabel(stockName, stockLength, unit));
                painter.drawText(QRectF(36.0, y, pageW - 72.0, 14.0),
                                 Qt::AlignLeft | Qt::AlignVCenter, buy);
                y += 16.0;
            }
        }
        if (hasUnplaced) {
            QStringList names;
            for (const wb::CutItem& entry : plan.unplaced) {
                const QString label = QStringLiteral("%1 (%2)")
                                          .arg(QString::fromStdString(entry.name), qLength(entry.length));
                if (!names.contains(label)) names.append(label);
            }
            QFont smallFont = bodyFont;
            smallFont.setPixelSize(8);
            painter.setFont(smallFont);
            painter.setPen(warning);
            const QString notFitting =
                QCoreApplication::translate("StockLayoutWindow", "Not fitting: %1")
                    .arg(names.join(QStringLiteral("; ")));
            painter.drawText(QRectF(36.0, y, pageW - 72.0, 24.0),
                             Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, notFitting);
        }
        drawFooter(pageIndex);
    }
    painter.end();
    return true;
}

}  // namespace

void StockLayoutWindow::applyStyle()
{
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#stockLayoutWindow { background: @window; }"
        "QLabel#stockTitle { color: @ink; font-size: 16px; font-weight: 600; }"
        "QLabel#stockHint, QLabel#stockStatus, QLabel#stockSummary { color: @muted; "
        "font-size: 11px; }"
        "QLabel#stockNeedBuy, QLabel#stockNotFitting { color: @warning; background: @surface; "
        "border: 1px solid @warning; border-radius: 5px; padding: 6px 8px; "
        "font-size: 12px; font-weight: 600; }"
        "QLabel#stockSection { color: @ink; font-size: 12px; font-weight: 600; }"
        "QLabel#stockField { color: @ink; font-size: 12px; }"
        "QLabel#layoutUnit { color: @muted; font-size: 11px; }"
        "QTableWidget { background: @surface; border: 1px solid @border; border-radius: 5px; "
        "color: @ink; font-size: 12px; gridline-color: @softBorder; }"
        "QHeaderView::section { background: @surface; color: @muted; border: none; "
        "font-size: 11px; font-weight: 600; padding: 3px 4px; }"
        "QPushButton { background: @control; border: 1px solid @border; border-radius: 5px; "
        "color: @controlText; padding: 5px 8px; }"
        "QPushButton:hover { background: @hover; }"
        "QPushButton:disabled { color: @faint; }"
        "QLineEdit, QDoubleSpinBox, QSpinBox, QComboBox { background: @control; "
        "border: 1px solid @border; border-radius: 5px; color: @controlText; padding: 3px 5px; }"
        "QScrollArea#stockCanvasScroll { background: @window; border: none; }"
        "QScrollArea#stockCanvasScroll > QWidget > QWidget { background: @window; }")));
}

StockLayoutWindow::StockLayoutWindow(wb::Document* document, QWidget* parent)
    : QWidget(parent), document_(document)
{
    setWindowTitle(tr("Linear stock"));
    setObjectName(QStringLiteral("stockLayoutWindow"));
    setAttribute(Qt::WA_StyledBackground, true);
    resize(1040, 700);
    setMinimumSize(760, 520);
    applyStyle();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(10);

    auto* hint = new QLabel(
        tr("Set the stock you have and the pieces you need. Viewing the plan does not change "
           "the model."),
        this);
    hint->setObjectName(QStringLiteral("stockHint"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    const double scale = wb::unitInMeters(unit_);
    // A 2x2 dressed section (38 x 38 mm) is the default stock, matching the
    // common board preset, and its name is visible from the first open.
    const double defaultThickness = 0.038;
    const double defaultWidth = 0.038;

    const auto makeLengthSpin = [&](const QString& name, double metres) {
        auto* spin = new QDoubleSpinBox(this);
        spin->setObjectName(name);
        spin->setKeyboardTracking(false);
        spin->setFocusPolicy(Qt::ClickFocus);
        spin->setDecimals(unit_ == wb::Unit::Millimeter ? 0 : 3);
        spin->setSingleStep(unit_ == wb::Unit::Millimeter ? 10.0 : 0.25);
        spin->setRange(0.0, 100000.0 / scale);
        spin->setValue(metres / scale);
        return spin;
    };

    stockName_ = new QComboBox(this);
    stockName_->setObjectName(QStringLiteral("stockName"));
    stockName_->setFocusPolicy(Qt::ClickFocus);
    stockName_->setMinimumWidth(96);
    stockName_->setMaximumWidth(140);
    stockName_->setToolTip(
        tr("Stock size: pick a lumber preset, or pick Custom… and type the nominal width "
           "and thickness. Picking a preset also sets the nominal width and thickness."));
    for (int i = 0; i <= static_cast<int>(wb::BoardPreset::FourByFour); ++i) {
        QString name =
            QString::fromLatin1(wb::boardPresetName(static_cast<wb::BoardPreset>(i)));
        name.replace(QLatin1Char('x'), QStringLiteral("×"));
        stockName_->addItem(name);
    }
    stockName_->addItem(tr("Custom…"));
    connect(stockName_, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        if (!updating_) applyStockPreset(index);
    });
    {
        const QSignalBlocker block(stockName_);
        stockName_->setCurrentIndex(static_cast<int>(wb::BoardPreset::TwoByTwo));
    }

    stockLength_ = makeLengthSpin(QStringLiteral("stockLength"), 3.2);
    stockLength_->setRange(0.001 / scale, 100000.0 / scale);

    stockWidth_ = makeLengthSpin(QStringLiteral("stockWidth"), defaultWidth);
    stockWidth_->setMinimum(0.0);
    stockWidth_->setToolTip(tr("Nominal stock width. Pieces wider than this do not fit."));

    stockThickness_ = makeLengthSpin(QStringLiteral("stockThickness"), defaultThickness);
    stockThickness_->setMinimum(0.0);
    stockThickness_->setToolTip(
        tr("Nominal stock thickness. Pieces thicker than this do not fit."));

    stockAvailable_ = new QSpinBox(this);
    stockAvailable_->setObjectName(QStringLiteral("stockAvailable"));
    stockAvailable_->setFocusPolicy(Qt::ClickFocus);
    stockAvailable_->setRange(0, 999);
    stockAvailable_->setValue(1);
    stockAvailable_->setMinimumWidth(48);
    stockAvailable_->setMaximumWidth(60);
    stockAvailable_->setToolTip(
        tr("How many lengths you already have on hand. Boards beyond this are listed as "
           "need to buy."));

    stockKerf_ = new QComboBox(this);
    stockKerf_->setObjectName(QStringLiteral("stockKerf"));
    stockKerf_->setEditable(true);
    stockKerf_->setInsertPolicy(QComboBox::NoInsert);
    stockKerf_->setFocusPolicy(Qt::ClickFocus);
    stockKerf_->setMinimumWidth(64);
    if (stockKerf_->lineEdit()) {
        stockKerf_->lineEdit()->setAlignment(Qt::AlignRight);
        connect(stockKerf_->lineEdit(), &QLineEdit::editingFinished, this, [this] {
            if (!updating_) recompute();
        });
    }
    connect(stockKerf_, &QComboBox::activated, this, [this](int) {
        if (!updating_) recompute();
    });
    styleComboBoxPopup(stockKerf_);
    wb::fillKerfCombo(stockKerf_, wb::kDefaultKerf, unit_, false);
    stockKerf_->setToolTip(tr("Common saw kerfs. Type another value if you need it."));

    connect(stockLength_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double) {
                if (!updating_) recompute();
            });
    connect(stockWidth_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double) {
                if (!updating_) applyStockSectionChange();
            });
    connect(stockThickness_, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
            [this](double) {
                if (!updating_) applyStockSectionChange();
            });
    connect(stockAvailable_, QOverload<int>::of(&QSpinBox::valueChanged), this,
            [this](int) {
                if (!updating_) recompute();
            });

    auto* stockRow = new QHBoxLayout();
    stockRow->setSpacing(14);
    const auto addField = [&](QHBoxLayout* row, const QString& labelText, QWidget* field,
                              bool showUnit = false) {
        auto* group = new QWidget(this);
        auto* groupRow = new QHBoxLayout(group);
        groupRow->setContentsMargins(0, 0, 0, 0);
        groupRow->setSpacing(4);
        auto* label = new QLabel(labelText, group);
        label->setObjectName(QStringLiteral("stockField"));
        groupRow->addWidget(label);
        groupRow->addWidget(field);
        if (showUnit) {
            auto* unitLabel =
                new QLabel(QString::fromLatin1(wb::unitSuffix(unit_)), group);
            unitLabel->setObjectName(QStringLiteral("layoutUnit"));
            unitLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
            groupRow->addWidget(unitLabel);
        }
        row->addWidget(group);
    };
    addField(stockRow, tr("Stock:"), stockName_);
    addField(stockRow, tr("Stock length:"), stockLength_, true);
    addField(stockRow, tr("On hand:"), stockAvailable_);
    addField(stockRow, tr("Kerf:"), stockKerf_, true);
    stockRow->addStretch(1);

    auto* sectionRow = new QHBoxLayout();
    sectionRow->setSpacing(14);
    addField(sectionRow, tr("Nominal width:"), stockWidth_, true);
    addField(sectionRow, tr("Nominal thickness:"), stockThickness_, true);
    auto* sectionHint = new QLabel(
        tr("Pieces wider or thicker than the nominal section do not fit."), this);
    sectionHint->setObjectName(QStringLiteral("stockHint"));
    sectionHint->setWordWrap(false);
    sectionRow->addWidget(sectionHint);
    sectionRow->addStretch(1);

    boardPickerBox_ = new QWidget(this);
    auto* pickerRow = new QHBoxLayout(boardPickerBox_);
    pickerRow->setContentsMargins(0, 0, 0, 0);
    pickerRow->setSpacing(6);
    auto* boardLabel = new QLabel(tr("Board:"), boardPickerBox_);
    boardLabel->setObjectName(QStringLiteral("stockField"));
    boardPicker_ = new QComboBox(boardPickerBox_);
    boardPicker_->setObjectName(QStringLiteral("stockBoardPicker"));
    boardPicker_->setFocusPolicy(Qt::NoFocus);
    connect(boardPicker_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (updating_ || index < 0) return;
                boardIndex_ = index;
                recompute();
            });
    pickerRow->addWidget(boardLabel);
    pickerRow->addWidget(boardPicker_);
    boardPickerBox_->setVisible(false);
    stockRow->addWidget(boardPickerBox_);
    layout->addLayout(stockRow);
    layout->addLayout(sectionRow);

    auto* body = new QHBoxLayout();
    body->setSpacing(12);

    auto* leftWidget = new QWidget(this);
    auto* left = new QVBoxLayout(leftWidget);
    left->setContentsMargins(0, 0, 0, 0);
    left->setSpacing(6);
    auto* piecesLabel = new QLabel(tr("Pieces"), leftWidget);
    piecesLabel->setObjectName(QStringLiteral("stockSection"));
    left->addWidget(piecesLabel);

    table_ = new QTableWidget(0, 5, leftWidget);
    table_->setObjectName(QStringLiteral("cutPieceTable"));
    table_->setHorizontalHeaderLabels(
        {tr("Name"), tr("Length"), tr("Width"), tr("Thickness"), tr("Qty")});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int column = 1; column < 5; ++column)
        table_->horizontalHeader()->setSectionResizeMode(column, QHeaderView::ResizeToContents);
    table_->verticalHeader()->setVisible(false);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setEditTriggers(QAbstractItemView::DoubleClicked |
                            QAbstractItemView::EditKeyPressed |
                            QAbstractItemView::SelectedClicked |
                            QAbstractItemView::AnyKeyPressed);
    connect(table_, &QTableWidget::cellChanged, this, [this](int, int) {
        if (!updating_) recompute();
    });
    left->addWidget(table_, 1);

    auto* buttonsRow = new QHBoxLayout();
    buttonsRow->setSpacing(6);
    auto* addButton = new QPushButton(tr("Add piece"), leftWidget);
    addButton->setObjectName(QStringLiteral("addCutPieceButton"));
    addButton->setFocusPolicy(Qt::NoFocus);
    auto* removeButton = new QPushButton(tr("Remove"), leftWidget);
    removeButton->setObjectName(QStringLiteral("removeCutPieceButton"));
    removeButton->setFocusPolicy(Qt::NoFocus);
    buttonsRow->addWidget(addButton);
    buttonsRow->addWidget(removeButton);
    left->addLayout(buttonsRow);

    auto* projectButton = new QPushButton(tr("From project"), leftWidget);
    projectButton->setObjectName(QStringLiteral("stockProjectPartsButton"));
    projectButton->setFocusPolicy(Qt::NoFocus);
    projectButton->setToolTip(
        tr("Add the board parts from the project, with their quantities, as pieces to cut. "
           "Existing pieces stay."));
    left->addWidget(projectButton);

    auto* exportButton = new QPushButton(tr("Export report…"), leftWidget);
    exportButton->setObjectName(QStringLiteral("exportStockReportButton"));
    exportButton->setFocusPolicy(Qt::NoFocus);
    exportButton->setToolTip(
        tr("Write the current pieces, stock length and kerf as a CSV cutting report."));
    left->addWidget(exportButton);

    auto* exportPdfButton = new QPushButton(tr("Export PDF…"), leftWidget);
    exportPdfButton->setObjectName(QStringLiteral("exportStockLayoutPdfButton"));
    exportPdfButton->setFocusPolicy(Qt::NoFocus);
    exportPdfButton->setToolTip(tr("Write the drawn cutting plan as a PDF layout."));
    left->addWidget(exportPdfButton);

    status_ = new QLabel(leftWidget);
    status_->setObjectName(QStringLiteral("stockStatus"));
    status_->setWordWrap(true);
    left->addWidget(status_);

    leftWidget->setMinimumWidth(340);
    leftWidget->setMaximumWidth(460);
    body->addWidget(leftWidget);

    auto* right = new QVBoxLayout();
    right->setSpacing(6);
    auto* canvasScroll = new QScrollArea(this);
    canvasScroll->setObjectName(QStringLiteral("stockCanvasScroll"));
    canvasScroll->setWidgetResizable(true);
    canvasScroll->setFrameShape(QFrame::NoFrame);
    canvasScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    canvas_ = new StockCanvas(canvasScroll);
    canvasScroll->setWidget(canvas_);
    right->addWidget(canvasScroll, 1);
    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("stockSummary"));
    right->addWidget(summary_);
    wasteBar_ = new WasteBar(this);
    right->addWidget(wasteBar_);
    needBuy_ = new QLabel(this);
    needBuy_->setObjectName(QStringLiteral("stockNeedBuy"));
    needBuy_->setWordWrap(true);
    needBuy_->setVisible(false);
    right->addWidget(needBuy_);
    notFitting_ = new QLabel(this);
    notFitting_->setObjectName(QStringLiteral("stockNotFitting"));
    notFitting_->setWordWrap(true);
    notFitting_->setVisible(false);
    right->addWidget(notFitting_);
    body->addLayout(right, 1);
    layout->addLayout(body, 1);

    connect(addButton, &QPushButton::clicked, this, [this] {
        const double unitScale = wb::unitInMeters(unit_);
        const double width = stockWidth_ ? stockWidth_->value() * unitScale : 0.0;
        const double thickness = stockThickness_ ? stockThickness_->value() * unitScale : 0.0;
        addPieceRow(tr("Piece %1").arg(table_->rowCount() + 1), 0.3, width, thickness, 1);
        recompute();
        if (table_->rowCount() > 0) table_->setCurrentCell(table_->rowCount() - 1, 0);
    });
    connect(removeButton, &QPushButton::clicked, this, &StockLayoutWindow::removeSelectedPieces);
    connect(projectButton, &QPushButton::clicked, this, &StockLayoutWindow::useProjectParts);
    connect(exportButton, &QPushButton::clicked, this, &StockLayoutWindow::exportReport);
    connect(exportPdfButton, &QPushButton::clicked, this,
            &StockLayoutWindow::exportLayoutPdfDialog);

    loadSettings();
    recompute();
}

void StockLayoutWindow::setDocument(wb::Document* document)
{
    document_ = document;
}

void StockLayoutWindow::restyle()
{
    applyStyle();
    if (table_ && stockLength_) recompute();
    if (canvas_) canvas_->update();
}

void StockLayoutWindow::setUnit(wb::Unit unit)
{
    if (!stockLength_) return;
    const wb::Unit old = unit_;
    const double oldScale = wb::unitInMeters(old);
    const double length = stockLength_->value() * oldScale;
    const double width = stockWidth_ ? stockWidth_->value() * oldScale : 0.0;
    const double thickness = stockThickness_ ? stockThickness_->value() * oldScale : 0.0;
    const double kerf = wb::kerfFromCombo(stockKerf_, old);
    unit_ = unit;
    const double newScale = wb::unitInMeters(unit_);
    {
        const QSignalBlocker lengthBlock(stockLength_);
        const QSignalBlocker widthBlock(stockWidth_);
        const QSignalBlocker thicknessBlock(stockThickness_);
        for (QDoubleSpinBox* spin : {stockLength_, stockWidth_, stockThickness_}) {
            if (!spin) continue;
            spin->setDecimals(unit_ == wb::Unit::Millimeter ? 0 : 3);
            spin->setSingleStep(unit_ == wb::Unit::Millimeter ? 10.0 : 0.25);
            spin->setRange(spin == stockLength_ ? 0.001 / newScale : 0.0, 100000.0 / newScale);
        }
        stockLength_->setValue(length / newScale);
        if (stockWidth_) stockWidth_->setValue(width / newScale);
        if (stockThickness_) stockThickness_->setValue(thickness / newScale);
    }
    wb::fillKerfCombo(stockKerf_, kerf, unit_, false);
    for (QLabel* label : findChildren<QLabel*>(QStringLiteral("layoutUnit")))
        label->setText(QString::fromLatin1(wb::unitSuffix(unit_)));
    {
        const QSignalBlocker block(table_);
        for (int row = 0; row < table_->rowCount(); ++row) {
            for (int column = 1; column <= 3; ++column) {
                QTableWidgetItem* item = table_->item(row, column);
                if (!item || item->text().trimmed().isEmpty()) continue;
                const double metres = parseMetres(item->text(), old);
                if (metres > 0.0)
                    item->setText(QString::fromStdString(wb::formatNumber(metres, unit_)));
            }
        }
    }
    recompute();
}

void StockLayoutWindow::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && canvas_) canvas_->update();
}

void StockLayoutWindow::setStock(double length, int available, double kerf)
{
    if (!stockLength_) return;
    const double scale = wb::unitInMeters(unit_);
    const QSignalBlocker lengthBlock(stockLength_);
    const QSignalBlocker availableBlock(stockAvailable_);
    stockLength_->setValue(length / scale);
    stockAvailable_->setValue(std::max(0, available));
    wb::fillKerfCombo(stockKerf_, kerf, unit_, false);
    recompute();
}

void StockLayoutWindow::setStockSection(double width, double thickness)
{
    if (!stockWidth_ || !stockThickness_) return;
    const double scale = wb::unitInMeters(unit_);
    const QSignalBlocker widthBlock(stockWidth_);
    const QSignalBlocker thicknessBlock(stockThickness_);
    stockWidth_->setValue(std::max(0.0, width) / scale);
    stockThickness_->setValue(std::max(0.0, thickness) / scale);
    markStockCustom();
    recompute();
}

void StockLayoutWindow::setStockName(const QString& name)
{
    if (!stockName_) return;
    const QSignalBlocker block(stockName_);
    const QString trimmed = name.trimmed();
    const int custom = stockName_->count() - 1;
    int index = -1;
    if (!trimmed.isEmpty()) {
        for (int i = 0; i < custom; ++i) {
            if (stockName_->itemText(i).trimmed() == trimmed) {
                index = i;
                break;
            }
        }
    }
    stockName_->setCurrentIndex(index >= 0 ? index : custom);
    recompute();
}

void StockLayoutWindow::applyStockPreset(int index)
{
    if (index < 0) return;
    if (index == stockName_->count() - 1) {
        // Custom stock: keep the nominal width and thickness as they are for
        // the user to edit.
        recompute();
        return;
    }
    if (index > static_cast<int>(wb::BoardPreset::FourByFour)) return;
    const wb::BoardPreset preset = static_cast<wb::BoardPreset>(index);
    const double width = wb::boardPresetWidth(preset);
    const double thickness = wb::boardPresetThickness(preset);
    const double scale = wb::unitInMeters(unit_);
    {
        const QSignalBlocker widthBlock(stockWidth_);
        const QSignalBlocker thicknessBlock(stockThickness_);
        if (stockWidth_) stockWidth_->setValue(width / scale);
        if (stockThickness_) stockThickness_->setValue(thickness / scale);
    }
    recompute();
}

void StockLayoutWindow::applyStockSectionChange()
{
    if (!stockWidth_ || !stockThickness_) return;
    markStockCustom();
    recompute();
}

void StockLayoutWindow::markStockCustom()
{
    if (!stockName_) return;
    const int last = stockName_->count() - 1;
    const int current = stockName_->currentIndex();
    // Only a preset entry turns into Custom; Custom itself stays as it is.
    if (current < 0 || current >= last) return;
    const QSignalBlocker block(stockName_);
    stockName_->setCurrentIndex(last);
}

void StockLayoutWindow::loadSettings()
{
    QSettings settings;
    const double scale = wb::unitInMeters(unit_);
    if (settings.contains(QStringLiteral("layout/stock/length"))) {
        const double length = settings.value(QStringLiteral("layout/stock/length")).toDouble();
        const QSignalBlocker block(stockLength_);
        stockLength_->setValue(length / scale);
    }
    if (settings.contains(QStringLiteral("layout/stock/available"))) {
        const QSignalBlocker block(stockAvailable_);
        stockAvailable_->setValue(settings.value(QStringLiteral("layout/stock/available")).toInt());
    }
    if (settings.contains(QStringLiteral("layout/stock/width")) && stockWidth_) {
        const double width = settings.value(QStringLiteral("layout/stock/width")).toDouble();
        const QSignalBlocker block(stockWidth_);
        stockWidth_->setValue(width / scale);
    }
    if (settings.contains(QStringLiteral("layout/stock/thickness")) && stockThickness_) {
        const double thickness = settings.value(QStringLiteral("layout/stock/thickness")).toDouble();
        const QSignalBlocker block(stockThickness_);
        stockThickness_->setValue(thickness / scale);
    }
    if (settings.contains(QStringLiteral("layout/stock/kerf"))) {
        const double kerf = settings.value(QStringLiteral("layout/stock/kerf")).toDouble();
        wb::fillKerfCombo(stockKerf_, kerf, unit_, false);
    }
    if (settings.contains(QStringLiteral("layout/stock/name")) && stockName_) {
        const QString name = settings.value(QStringLiteral("layout/stock/name")).toString().trimmed();
        const QSignalBlocker block(stockName_);
        const int custom = stockName_->count() - 1;
        int index = -1;
        if (!name.isEmpty()) {
            for (int i = 0; i < custom; ++i) {
                if (stockName_->itemText(i).trimmed() == name) {
                    index = i;
                    break;
                }
            }
        }
        stockName_->setCurrentIndex(index >= 0 ? index : custom);
    }
    settingsReady_ = true;
}

void StockLayoutWindow::saveSettings()
{
    if (!stockLength_) return;
    const double scale = wb::unitInMeters(unit_);
    QSettings settings;
    settings.setValue(QStringLiteral("layout/stock/name"), stockMaterial());
    settings.setValue(QStringLiteral("layout/stock/length"), stockLength_->value() * scale);
    settings.setValue(QStringLiteral("layout/stock/available"),
                      stockAvailable_ ? stockAvailable_->value() : 0);
    settings.setValue(QStringLiteral("layout/stock/width"),
                      stockWidth_ ? stockWidth_->value() * scale : 0.0);
    settings.setValue(QStringLiteral("layout/stock/thickness"),
                      stockThickness_ ? stockThickness_->value() * scale : 0.0);
    settings.setValue(QStringLiteral("layout/stock/kerf"), wb::kerfFromCombo(stockKerf_, unit_));
}

void StockLayoutWindow::addPieceRow(const QString& name, double length, double width,
                                    double thickness, int quantity)
{
    if (!table_) return;
    const QSignalBlocker block(table_);
    const int row = table_->rowCount();
    table_->insertRow(row);
    table_->setItem(row, 0, new QTableWidgetItem(name));
    table_->setItem(row, 1,
                    new QTableWidgetItem(
                        QString::fromStdString(wb::formatNumber(length, unit_))));
    table_->setItem(row, 2,
                    new QTableWidgetItem(width > 0.0
                                             ? QString::fromStdString(
                                                   wb::formatNumber(width, unit_))
                                             : QString()));
    table_->setItem(row, 3,
                    new QTableWidgetItem(thickness > 0.0
                                             ? QString::fromStdString(
                                                   wb::formatNumber(thickness, unit_))
                                             : QString()));
    table_->setItem(row, 4, new QTableWidgetItem(QString::number(std::max(1, quantity))));
}

void StockLayoutWindow::addPiece(const QString& name, double length, int quantity)
{
    const double scale = wb::unitInMeters(unit_);
    addPieceRow(name, length, stockWidth_ ? stockWidth_->value() * scale : 0.0,
                stockThickness_ ? stockThickness_->value() * scale : 0.0, quantity);
    recompute();
}

void StockLayoutWindow::addPiece(const QString& name, double length, double width,
                                 double thickness, int quantity)
{
    addPieceRow(name, length, width, thickness, quantity);
    recompute();
}

void StockLayoutWindow::removeSelectedPieces()
{
    if (!table_) return;
    std::vector<int> rows;
    for (QTableWidgetItem* item : table_->selectedItems())
        if (item) rows.push_back(item->row());
    std::sort(rows.begin(), rows.end());
    rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
    if (rows.empty()) return;
    {
        const QSignalBlocker block(table_);
        for (auto it = rows.rbegin(); it != rows.rend(); ++it) table_->removeRow(*it);
    }
    recompute();
}

std::vector<wb::CutItem> StockLayoutWindow::pieces(std::vector<int>* rows) const
{
    std::vector<wb::CutItem> items;
    if (rows) rows->clear();
    if (!table_) return items;
    for (int row = 0; row < table_->rowCount(); ++row) {
        const QTableWidgetItem* nameItem = table_->item(row, 0);
        const QTableWidgetItem* lengthItem = table_->item(row, 1);
        const QTableWidgetItem* widthItem = table_->item(row, 2);
        const QTableWidgetItem* thicknessItem = table_->item(row, 3);
        const QTableWidgetItem* qtyItem = table_->item(row, 4);
        const QString name = nameItem ? nameItem->text().trimmed() : QString();
        const double length = lengthItem ? parseMetres(lengthItem->text(), unit_) : 0.0;
        if (!(length > 0.0)) continue;
        double width = widthItem ? parseMetres(widthItem->text(), unit_) : 0.0;
        double thickness = thicknessItem ? parseMetres(thicknessItem->text(), unit_) : 0.0;
        if (!(width > 0.0) || !(thickness > 0.0)) {
            width = 0.0;
            thickness = 0.0;
        }
        int quantity = 1;
        if (qtyItem) {
            bool ok = false;
            const int value = qtyItem->text().trimmed().toInt(&ok);
            if (ok && value > 0) quantity = value;
        }
        const std::string label = name.isEmpty()
                                      ? tr("Piece %1").arg(row + 1).toStdString()
                                      : name.toStdString();
        items.push_back(wb::CutItem{label, length, quantity, width, thickness});
        if (rows) rows->push_back(row);
    }
    return items;
}

void StockLayoutWindow::updateRowColors(const std::vector<int>& rows)
{
    if (!table_) return;
    std::vector<int> itemForRow(static_cast<std::size_t>(table_->rowCount()), -1);
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i] >= 0 && rows[i] < table_->rowCount())
            itemForRow[static_cast<std::size_t>(rows[i])] = static_cast<int>(i);
    }
    const QColor surface = uiColors().surface;
    const double tint = appTheme() == Theme::Dark ? 0.45 : 0.38;
    const QSignalBlocker block(table_);
    for (int row = 0; row < table_->rowCount(); ++row) {
        const int index = itemForRow[static_cast<std::size_t>(row)];
        for (int column = 0; column < table_->columnCount(); ++column) {
            QTableWidgetItem* item = table_->item(row, column);
            if (!item) continue;
            if (index < 0) {
                item->setData(Qt::BackgroundRole, QVariant());
                item->setData(Qt::ForegroundRole, QVariant());
            } else {
                const QColor rowColor = mixColor(surface, pieceColor(index), tint);
                item->setBackground(rowColor);
                item->setForeground(textOn(rowColor));
            }
        }
    }
}

int StockLayoutWindow::pieceCount() const
{
    return table_ ? table_->rowCount() : 0;
}

QString StockLayoutWindow::stockMaterial() const
{
    if (!stockName_) return QString();
    const int current = stockName_->currentIndex();
    // The Custom entry stands for a board with its own section, so it has no
    // preset name to show beside the stock length.
    if (current < 0 || current >= stockName_->count() - 1) return QString();
    return stockName_->itemText(current).trimmed();
}

QString StockLayoutWindow::boardTitle(int board, const wb::CutPlan& plan) const
{
    return tr("Board %1 of %2")
               .arg(board + 1)
               .arg(plan.boardCount) +
           QStringLiteral(" · ") +
           (plan.boardInStock(board) ? tr("In stock") : tr("Need to buy"));
}

wb::CutPlan StockLayoutWindow::packedPlan() const
{
    if (!stockLength_) return wb::CutPlan{};
    const double scale = wb::unitInMeters(unit_);
    const double length = stockLength_->value() * scale;
    const double width = stockWidth_ ? stockWidth_->value() * scale : 0.0;
    const double thickness = stockThickness_ ? stockThickness_->value() * scale : 0.0;
    const int available = stockAvailable_ ? stockAvailable_->value() : 0;
    return wb::packStock(pieces(), length, wb::kerfFromCombo(stockKerf_, unit_), available,
                         width, thickness);
}

void StockLayoutWindow::useProjectParts()
{
    if (!document_) {
        note(tr("No board parts in the project."));
        return;
    }
    const wb::PartsCollection collection = wb::collectParts(*document_);
    const std::vector<wb::CutItem> items = wb::cutItemsFromParts(collection);
    if (items.empty()) {
        note(tr("No board parts in the project."));
        return;
    }
    std::vector<int> existingRows;
    std::vector<wb::CutItem> existing = pieces(&existingRows);
    int added = 0;
    {
        const QSignalBlocker block(table_);
        for (const wb::CutItem& item : items) {
            bool present = false;
            for (std::size_t index = 0; index < existing.size(); ++index) {
                wb::CutItem& row = existing[index];
                if (row.name != item.name || std::fabs(row.length - item.length) >= 1e-6)
                    continue;
                const int quantity = std::max(1, item.quantity);
                if (index < existingRows.size()) {
                    const int tableRow = existingRows[index];
                    if (row.quantity != quantity) {
                        QTableWidgetItem* qtyItem = table_->item(tableRow, 4);
                        if (qtyItem) qtyItem->setText(QString::number(quantity));
                        row.quantity = quantity;
                    }
                    if (std::fabs(row.width - item.width) >= 1e-6 ||
                        std::fabs(row.thickness - item.thickness) >= 1e-6) {
                        if (QTableWidgetItem* widthItem = table_->item(tableRow, 2))
                            widthItem->setText(
                                item.width > 0.0
                                    ? QString::fromStdString(
                                          wb::formatNumber(item.width, unit_))
                                    : QString());
                        if (QTableWidgetItem* thicknessItem = table_->item(tableRow, 3))
                            thicknessItem->setText(
                                item.thickness > 0.0
                                    ? QString::fromStdString(
                                          wb::formatNumber(item.thickness, unit_))
                                    : QString());
                        row.width = item.width;
                        row.thickness = item.thickness;
                    }
                }
                present = true;
                break;
            }
            if (present) continue;
            addPieceRow(QString::fromStdString(item.name), item.length, item.width,
                        item.thickness, item.quantity);
            existing.push_back(item);
            existingRows.push_back(table_->rowCount() - 1);
            ++added;
        }
    }
    if (added > 0)
        note(tr("Added %n project part(s).", nullptr, added));
    else
        note(tr("The list already has the project parts."));
    recompute();
}

void StockLayoutWindow::recompute()
{
    if (!stockLength_ || !canvas_) return;
    const double scale = wb::unitInMeters(unit_);
    const double stockLength = stockLength_->value() * scale;
    const double stockWidth = stockWidth_ ? stockWidth_->value() * scale : 0.0;
    const double stockThickness = stockThickness_ ? stockThickness_->value() * scale : 0.0;
    const double kerf = wb::kerfFromCombo(stockKerf_, unit_);
    const int available = stockAvailable_->value();
    std::vector<int> rows;
    const std::vector<wb::CutItem> items = pieces(&rows);
    const wb::CutPlan plan =
        wb::packStock(items, stockLength, kerf, available, stockWidth, stockThickness);
    updateRowColors(rows);

    if (boardIndex_ >= plan.boardCount) boardIndex_ = std::max(0, plan.boardCount - 1);
    if (boardIndex_ < 0) boardIndex_ = 0;

    if (boardPicker_) {
        const QSignalBlocker block(boardPicker_);
        boardPicker_->clear();
        for (int board = 0; board < plan.boardCount; ++board)
            boardPicker_->addItem(boardTitle(board, plan));
        if (plan.boardCount > 0) boardPicker_->setCurrentIndex(boardIndex_);
        if (boardPickerBox_) boardPickerBox_->setVisible(false);
    }

    canvas_->setPlanData(plan, stockLength, stockMaterial(), items, unit_);

    if (summary_) {
        if (items.empty()) {
            summary_->setText(tr("Type a piece, or use the board parts from the project."));
        } else {
            QString text = tr("%n board(s) needed", nullptr, plan.boardCount);
            text += QStringLiteral(" · ") + tr("In stock: %1").arg(plan.inStockCount());
            text += QStringLiteral(" · ") + tr("To buy: %1").arg(plan.extraCount());
            text += QStringLiteral(" · ") +
                    tr("Waste: %1 %").arg(QString::number(plan.waste() * 100.0, 'f', 1));
            summary_->setText(text);
        }
    }

    if (wasteBar_) {
        if (items.empty() || plan.boardCount <= 0)
            wasteBar_->clear();
        else
            wasteBar_->setUsedFraction(1.0 - plan.waste());
    }

    if (needBuy_) {
        if (plan.extraCount() > 0) {
            QStringList lines;
            const QString material = materialLabel(stockMaterial(), stockLength, unit_);
            lines.append(tr("Need %n more board(s): %1", nullptr, plan.extraCount())
                             .arg(material));
            for (int board = plan.inStockCount(); board < plan.boardCount; ++board) {
                const QString piecesText = boardPiecesText(plan, board, items, unit_);
                lines.append(tr("Need another %1 — board %2: %3")
                                 .arg(material)
                                 .arg(board + 1)
                                 .arg(piecesText));
            }
            needBuy_->setText(lines.join(QStringLiteral("\n")));
            needBuy_->setVisible(true);
        } else {
            needBuy_->clear();
            needBuy_->setVisible(false);
        }
    }

    if (notFitting_) {
        if (plan.unplaced.empty()) {
            notFitting_->clear();
            notFitting_->setVisible(false);
        } else {
            std::vector<wb::CutItem> grouped;
            for (const wb::CutItem& copy : plan.unplaced) {
                bool found = false;
                for (wb::CutItem& entry : grouped) {
                    if (entry.name != copy.name || entry.length != copy.length ||
                        entry.width != copy.width || entry.thickness != copy.thickness)
                        continue;
                    entry.quantity += std::max(1, copy.quantity);
                    found = true;
                    break;
                }
                if (!found)
                    grouped.push_back(wb::CutItem{copy.name, copy.length,
                                                  std::max(1, copy.quantity), copy.width,
                                                  copy.thickness});
            }
            QStringList entries;
            for (const wb::CutItem& entry : grouped) {
                QString label = QString::fromStdString(entry.name);
                if (entry.width > 0.0 && entry.thickness > 0.0) {
                    label = QStringLiteral("%1 · %2")
                                .arg(label, sectionLabel(entry.width, entry.thickness, unit_));
                }
                entries.append(tr("%1 × %2 (%3)")
                                   .arg(std::max(1, entry.quantity))
                                   .arg(QString::fromStdString(
                                       wb::formatLength(entry.length, unit_)),
                                       label));
            }
            notFitting_->setText(tr("Not fitting: %1").arg(entries.join(QStringLiteral("; "))));
            notFitting_->setVisible(true);
        }
    }
    if (settingsReady_) saveSettings();
}

bool StockLayoutWindow::exportReportCsv(const QString& path, std::string* error) const
{
    const auto fail = [error](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (!stockLength_) return fail("The stock length must be positive.");
    const std::vector<wb::CutItem> items = pieces();
    if (items.empty()) return fail("Add a piece before exporting a report.");
    const double scale = wb::unitInMeters(unit_);
    const double stockLength = stockLength_->value() * scale;
    if (!(stockLength > 0.0)) return fail("The stock length must be positive.");
    const double stockWidth = stockWidth_ ? stockWidth_->value() * scale : 0.0;
    const double stockThickness = stockThickness_ ? stockThickness_->value() * scale : 0.0;
    const double kerf = wb::kerfFromCombo(stockKerf_, unit_);
    const int available = stockAvailable_ ? stockAvailable_->value() : 0;
    const wb::CutPlan plan = wb::packStock(items, stockLength, kerf, available, stockWidth,
                                           stockThickness);
    const auto qLength = [this](double metres) {
        return QString::fromStdString(wb::formatLength(metres, unit_));
    };

    QStringList lines;
    lines.append(QStringLiteral("Cutting stock plan"));
    lines.append(QStringLiteral("Stock,%1")
                     .arg(csvField(materialLabel(stockMaterial(), stockLength, unit_))));
    lines.append(QStringLiteral("Stock length,%1").arg(csvField(qLength(stockLength))));
    const QString section = sectionLabel(stockWidth, stockThickness, unit_);
    if (!section.isEmpty())
        lines.append(QStringLiteral("Section,%1").arg(csvField(section)));
    lines.append(QStringLiteral("Kerf,%1").arg(wb::formatKerf(std::max(0.0, kerf), unit_)));
    lines.append(QStringLiteral("Stock pieces needed,%1").arg(plan.boardCount));
    lines.append(QStringLiteral("In stock,%1").arg(plan.inStockCount()));
    lines.append(QStringLiteral("To buy,%1").arg(plan.extraCount()));
    lines.append(QStringLiteral("Waste,%1 %")
                     .arg(QString::number(plan.waste() * 100.0, 'f', 1)));
    lines.append(QStringLiteral("Pieces placed,%1").arg(plan.placements.size()));
    lines.append(QStringLiteral("Pieces not fitting,%1").arg(plan.unplaced.size()));
    lines.append(QString());
    lines.append(QStringLiteral(
        "Board,Status,Part,Start,Length,Width offset,Thickness offset,Piece width,Piece thickness"));
    for (const wb::CutPlacement& placement : plan.placements) {
        if (placement.item < 0 || placement.item >= static_cast<int>(items.size())) continue;
        const wb::CutItem& item = items[static_cast<std::size_t>(placement.item)];
        lines.append(
            QStringList{QString::number(placement.board + 1),
                        plan.boardInStock(placement.board) ? QStringLiteral("In stock")
                                                           : QStringLiteral("To buy"),
                        csvField(QString::fromStdString(item.name)),
                        csvField(qLength(placement.start)),
                        csvField(qLength(placement.length)),
                        csvField(qLength(placement.widthOffset)),
                        csvField(qLength(placement.thicknessOffset)),
                        csvField(placement.width > 0.0 ? qLength(placement.width)
                                                       : QStringLiteral("—")),
                        csvField(placement.thickness > 0.0 ? qLength(placement.thickness)
                                                           : QStringLiteral("—"))}
                .join(QLatin1Char(',')));
    }
    if (!plan.unplaced.empty()) {
        std::vector<wb::CutItem> grouped;
        for (const wb::CutItem& copy : plan.unplaced) {
            bool found = false;
            for (wb::CutItem& entry : grouped) {
                if (entry.name != copy.name || entry.length != copy.length ||
                    entry.width != copy.width || entry.thickness != copy.thickness)
                    continue;
                entry.quantity += std::max(1, copy.quantity);
                found = true;
                break;
            }
            if (!found)
                grouped.push_back(wb::CutItem{copy.name, copy.length,
                                              std::max(1, copy.quantity), copy.width,
                                              copy.thickness});
        }
        lines.append(QString());
        lines.append(QStringLiteral("Not fitting"));
        lines.append(QStringLiteral("Part,Length,Width,Thickness,Quantity"));
        for (const wb::CutItem& entry : grouped) {
            lines.append(
                QStringList{csvField(QString::fromStdString(entry.name)),
                            csvField(qLength(entry.length)),
                            entry.width > 0.0 ? csvField(qLength(entry.width)) : QString(),
                            entry.thickness > 0.0 ? csvField(qLength(entry.thickness)) : QString(),
                            QString::number(std::max(1, entry.quantity))}
                    .join(QLatin1Char(',')));
        }
    }

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return fail("Could not create the file.");
    const QByteArray bytes =
        (lines.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n")).toUtf8();
    if (file.write(bytes) != bytes.size()) {
        file.close();
        QFile::remove(path);
        return fail("Could not write the file.");
    }
    file.close();
    return true;
}

QString StockLayoutWindow::defaultReportFileName() const
{
    const QString base = projectName_.trimmed().isEmpty() ? QStringLiteral("stock_layout")
                                                          : projectName_.trimmed();
    return base + QStringLiteral("_cuts.csv");
}

bool StockLayoutWindow::exportReportTo(QString path, std::string* error)
{
    if (!path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive))
        path += QLatin1String(".csv");
    if (!exportReportCsv(path, error)) return false;
    QSettings().setValue(QStringLiteral("export/stockFolder"), QFileInfo(path).absolutePath());
    note(tr("Exported %1").arg(QFileInfo(path).fileName()));
    return true;
}

QString StockLayoutWindow::defaultLayoutFileName() const
{
    const QString base = projectName_.trimmed();
    return base.isEmpty() ? QStringLiteral("stock_layout.pdf")
                          : base + QStringLiteral("_stock.pdf");
}

bool StockLayoutWindow::exportLayoutPdf(const QString& path, std::string* error) const
{
    const auto fail = [error](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (!stockLength_) return fail("The stock length must be positive.");
    const std::vector<wb::CutItem> items = pieces();
    if (items.empty()) return fail("Add a piece before exporting a layout.");
    const double scale = wb::unitInMeters(unit_);
    const double stockLength = stockLength_->value() * scale;
    if (!(stockLength > 0.0)) return fail("The stock length must be positive.");
    const double stockWidth = stockWidth_ ? stockWidth_->value() * scale : 0.0;
    const double stockThickness = stockThickness_ ? stockThickness_->value() * scale : 0.0;
    const double kerf = wb::kerfFromCombo(stockKerf_, unit_);
    const int available = stockAvailable_ ? stockAvailable_->value() : 0;
    const wb::CutPlan plan = wb::packStock(items, stockLength, kerf, available, stockWidth,
                                           stockThickness);
    return writeStockPlanPdf(plan, items, stockMaterial(), stockLength, kerf, unit_, projectName_,
                             path, error);
}

bool StockLayoutWindow::exportLayoutPdfTo(QString path, std::string* error)
{
    if (!path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
        path += QLatin1String(".pdf");
    if (!exportLayoutPdf(path, error)) return false;
    QSettings().setValue(QStringLiteral("export/stockFolder"), QFileInfo(path).absolutePath());
    note(tr("Exported %1").arg(QFileInfo(path).fileName()));
    return true;
}

void StockLayoutWindow::exportLayoutPdfDialog()
{
    if (pieces().empty()) {
        note(tr("Add a piece before exporting a layout."));
        return;
    }
    QSettings settings;
    QString folder = settings.value(QStringLiteral("export/stockFolder")).toString();
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export Stock Layout PDF"), QDir(folder).filePath(defaultLayoutFileName()),
        tr("PDF files (*.pdf);;All files (*)"));
    if (path.isEmpty()) return;

    std::string error;
    if (!exportLayoutPdfTo(path, &error)) {
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not export the cutting plan PDF.\n\n%1")
                                 .arg(QString::fromStdString(error)));
    }
}

void StockLayoutWindow::exportReport()
{
    if (pieces().empty()) {
        note(tr("Add a piece before exporting a report."));
        return;
    }
    QSettings settings;
    QString folder = settings.value(QStringLiteral("export/stockFolder")).toString();
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export Cutting Plan Report"), QDir(folder).filePath(defaultReportFileName()),
        tr("CSV files (*.csv);;All files (*)"));
    if (path.isEmpty()) return;

    std::string error;
    if (!exportReportTo(path, &error)) {
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not export the cutting plan report.\n\n%1")
                                 .arg(QString::fromStdString(error)));
    }
}

void StockLayoutWindow::note(const QString& text)
{
    if (status_) status_->setText(text);
}
