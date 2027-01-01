#include "StockLayoutWindow.h"

#include "ui/AppStyle.h"
#include "ui/Kerf.h"
#include "ui/LayoutShared.h"
#include "ui/PdfReportStyle.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPair>
#include <QVector>
#include <QPdfWriter>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QSignalBlocker>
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

using namespace wb::ui::layout;

namespace {

constexpr int kOptionPresetCustomRole = Qt::UserRole + 1;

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

/// The lumber preset whose dressed width and thickness match, either way round,
/// or -1 when the section is custom.
int stockPresetForSection(double width, double thickness)
{
    if (!(width > 0.0) || !(thickness > 0.0)) return -1;
    const double tolerance = 2e-4;
    for (int index = 0; index <= static_cast<int>(wb::BoardPreset::FourByFour); ++index) {
        const wb::BoardPreset preset = static_cast<wb::BoardPreset>(index);
        const double presetWidth = wb::boardPresetWidth(preset);
        const double presetThickness = wb::boardPresetThickness(preset);
        const bool straight = std::fabs(width - presetWidth) <= tolerance &&
                              std::fabs(thickness - presetThickness) <= tolerance;
        const bool turned = std::fabs(width - presetThickness) <= tolerance &&
                            std::fabs(thickness - presetWidth) <= tolerance;
        if (straight || turned) return index;
    }
    return -1;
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

/// One cross-section lane on a drawn board: its position and size across the
/// stock section, the length range it covers and the first piece placed in it.
struct DrawnLane {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double thickness = 0.0;
    double start = 0.0;
    double end = 0.0;
    int item = -1;
};

/// Groups a board's placements into cross-section lanes. Placements sharing a
/// width and thickness offset run in the same lane; the lane takes the widest
/// and thickest piece in it, which is how the planner allocated it.
std::vector<DrawnLane> collectBoardLanes(const wb::CutPlan& plan, int board, double stockWidth,
                                         double stockThickness, double eps)
{
    std::vector<DrawnLane> lanes;
    for (const wb::CutPlacement& placement : plan.placements) {
        if (placement.board != board) continue;
        const double pieceWidth = placement.width > 0.0 ? placement.width : stockWidth;
        const double pieceThickness =
            placement.thickness > 0.0 ? placement.thickness : stockThickness;
        DrawnLane* found = nullptr;
        for (DrawnLane& lane : lanes) {
            if (std::fabs(lane.x - placement.widthOffset) <= eps &&
                std::fabs(lane.y - placement.thicknessOffset) <= eps) {
                found = &lane;
                break;
            }
        }
        if (!found) {
            DrawnLane lane;
            lane.x = placement.widthOffset;
            lane.y = placement.thicknessOffset;
            lane.width = pieceWidth;
            lane.thickness = pieceThickness;
            lane.start = placement.start;
            lane.end = placement.start + placement.length;
            lane.item = placement.item;
            lanes.push_back(lane);
        } else {
            found->width = std::max(found->width, pieceWidth);
            found->thickness = std::max(found->thickness, pieceThickness);
            found->start = std::min(found->start, placement.start);
            found->end = std::max(found->end, placement.start + placement.length);
        }
    }
    std::sort(lanes.begin(), lanes.end(), [](const DrawnLane& a, const DrawnLane& b) {
        if (std::fabs(a.x - b.x) > 1e-9) return a.x < b.x;
        if (std::fabs(a.y - b.y) > 1e-9) return a.y < b.y;
        return a.start < b.start;
    });
    return lanes;
}

int boardLaneCount(const wb::CutPlan& plan, int board)
{
    const double stockWidth = plan.boardWidth(board);
    const double stockThickness = plan.boardThickness(board);
    if (!(stockWidth > 0.0) || !(stockThickness > 0.0)) return 1;
    return std::max(1, static_cast<int>(
                           collectBoardLanes(plan, board, stockWidth, stockThickness, 1e-9)
                               .size()));
}

/// Draws one stock board as a strip to scale: each cross-section lane is a
/// lightly outlined band, each cut piece is a coloured segment at its own
/// width with side waste hatched, the kerf stays as a gap between pieces, and
/// the remaining offcut is hatched at the right end. Length dimensions sit in
/// one row per lane so they do not overlap, with the overall stock length
/// below them. The same drawing serves the window's canvas and the PDF layout.
/// `print` uses fixed light colours and no theme backdrop.
void drawStockPlan(QPainter& painter, const QRectF& area, const wb::CutPlan& plan, int board,
                   const std::vector<wb::CutItem>& items, wb::Unit unit, bool print)
{
    painter.setRenderHint(QPainter::Antialiasing, true);
    const double stockLength = plan.boardLength(board);
    const double stockWidth = plan.boardWidth(board);
    const double stockThickness = plan.boardThickness(board);
    const QString stockName = QString::fromStdString(plan.boardStockName(board));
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
    const bool hasSection = stockWidth > 0.0 && stockThickness > 0.0;
    const std::vector<DrawnLane> lanes =
        hasSection ? collectBoardLanes(plan, board, stockWidth, stockThickness, 1e-9)
                   : std::vector<DrawnLane>{};
    const int laneCount = std::max(1, static_cast<int>(lanes.size()));
    const auto laneFor = [&](const wb::CutPlacement& placement) -> const DrawnLane* {
        for (const DrawnLane& lane : lanes) {
            if (std::fabs(lane.x - placement.widthOffset) <= 1e-9 &&
                std::fabs(lane.y - placement.thicknessOffset) <= 1e-9)
                return &lane;
        }
        return nullptr;
    };
    const auto laneIndexFor = [&](const wb::CutPlacement& placement) {
        for (int index = 0; index < static_cast<int>(lanes.size()); ++index) {
            if (std::fabs(lanes[static_cast<std::size_t>(index)].x - placement.widthOffset) <=
                    1e-9 &&
                std::fabs(lanes[static_cast<std::size_t>(index)].y -
                          placement.thicknessOffset) <= 1e-9)
                return index;
        }
        return 0;
    };

    double stackedLength = 0.0;
    double boardUsedVolume = 0.0;
    for (const wb::CutPlacement& placement : plan.placements) {
        if (placement.board != board) continue;
        stackedLength += placement.length;
        const double pieceWidth = placement.width > 0.0 ? placement.width : stockWidth;
        const double pieceThickness =
            placement.thickness > 0.0 ? placement.thickness : stockThickness;
        boardUsedVolume += placement.length * pieceWidth * pieceThickness;
    }
    const double offcut = plan.boardOffcut(board);
    // The length used is what the longest lane consumes, so Used + Offcut is
    // the stock length; a multi-lane board's parallel lengths are not added.
    const double usedLength = std::max(0.0, stockLength - offcut);
    const double usedFraction =
        stockLength > 0.0
            ? (hasSection ? boardUsedVolume / (stockLength * stockWidth * stockThickness)
                          : stackedLength / stockLength)
            : 0.0;
    const double wasteFraction = std::max(0.0, 1.0 - usedFraction);

    // With parallel lanes the top lane's length dimensions go above the board
    // and the remaining lanes get rows below it, so both sides of the stock
    // carry measurements and the rows stay visually tied to their lanes.
    const bool topLaneRow = laneCount >= 2;
    const int belowLaneRows = topLaneRow ? std::max(0, laneCount - 1) : laneCount;
    // Room for the nominal width dimension on the right and the length
    // dimension rows below the board. The header stays over the board itself
    // so it never collides with the section dimension and profile.
    const double rightSpace = hasSection ? 92.0 : 42.0;
    const double dimRowHeight = 12.0;
    const double bottomSpace = 25.0 + belowLaneRows * dimRowHeight;
    const double usableWidth = std::max(10.0, fitArea.width() - rightSpace);
    const double headerLeft = fitArea.left();
    const double headerWidth = std::max(80.0, usableWidth - 8.0);

    // Two header lines: the board and its stock status first, then the stock
    // option with the board's used length, offcut and yield.
    QFont headingFont = baseFont;
    headingFont.setPixelSize(print ? 10 : 11);
    headingFont.setBold(true);
    const double headerHeight = (print ? 32.0 : 36.0) + (topLaneRow ? 13.0 : 0.0);
    const double lineHeight = print ? 13.0 : 15.0;
    QFontMetricsF headingMetrics(headingFont);
    painter.setFont(headingFont);
    const QString title =
        QCoreApplication::translate("StockLayoutWindow", "Board %1 of %2")
            .arg(board + 1)
            .arg(plan.boardCount);
    const QString status = statusLabel(inStock);
    const double statusWidth = headingMetrics.horizontalAdvance(status);
    const double titleWidth = std::max(40.0, headerWidth - statusWidth - 12.0);
    painter.setPen(inStock ? ink : warning);
    painter.drawText(QRectF(headerLeft, fitArea.top(), titleWidth, lineHeight),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     headingMetrics.elidedText(title, Qt::ElideRight, titleWidth));
    painter.drawText(QRectF(headerLeft + headerWidth - statusWidth - 2.0, fitArea.top(),
                            statusWidth + 2.0, lineHeight),
                     Qt::AlignRight | Qt::AlignVCenter, status);
    painter.setFont(baseFont);
    QFontMetricsF bodyMetrics(baseFont);
    QString material = materialLabel(stockName, stockLength, unit);
    const QString section = sectionLabel(stockWidth, stockThickness, unit);
    if (!section.isEmpty()) material += QStringLiteral(" · ") + section;
    const QString stats =
        QCoreApplication::translate("StockLayoutWindow", "Used %1 · Offcut %2 · %3 %")
            .arg(QString::fromStdString(wb::formatLength(usedLength, unit)),
                 QString::fromStdString(wb::formatLength(offcut, unit)),
                 QString::number((1.0 - wasteFraction) * 100.0, 'f', 0));
    const double statsWidth = bodyMetrics.horizontalAdvance(stats);
    const double secondLineTop = fitArea.top() + lineHeight;
    const double materialWidth = std::max(40.0, headerWidth - statsWidth - 12.0);
    painter.setPen(muted);
    painter.drawText(QRectF(headerLeft, secondLineTop, materialWidth, lineHeight),
                     Qt::AlignLeft | Qt::AlignVCenter,
                     bodyMetrics.elidedText(material, Qt::ElideRight, materialWidth));
    painter.drawText(QRectF(headerLeft + headerWidth - statsWidth - 2.0, secondLineTop,
                            statsWidth + 2.0, lineHeight),
                     Qt::AlignRight | Qt::AlignVCenter, stats);

    const double usableHeight = std::max(20.0, fitArea.height() - headerHeight - bottomSpace);
    const double barHeight =
        std::min(print ? 74.0 : 100.0, std::max(36.0, usableHeight * 0.62));
    const double left = fitArea.left() + 8.0;
    const double width = std::max(10.0, usableWidth - 16.0);
    const double top =
        fitArea.top() + headerHeight + std::max(0.0, (usableHeight - barHeight) * 0.35);
    const QRectF bar(left, top, width, barHeight);

    painter.setPen(QPen(inStock ? stockOutline : warning, inStock ? 1.6 : 2.0));
    painter.setBrush(stockFill);
    painter.drawRect(bar);

    painter.save();
    painter.setClipRect(bar);
    const double scale = width / stockLength;
    const QColor laneFill = mixColor(stockFill, ink, print ? 0.05 : 0.06);
    const QPen lanePen(mixColor(stockOutline, ink, 0.15), 0.8);
    QColor wasteFill = warning;
    wasteFill.setAlpha(print ? 45 : 38);
    if (hasSection) {
        // Lane bands show which part of the stock section each run occupies;
        // the first piece opens it and narrower pieces later share it.
        for (const DrawnLane& lane : lanes) {
            const double laneLeft = left + lane.start * scale;
            const double laneRight = left + lane.end * scale;
            const double laneTop =
                top + barHeight * std::clamp(lane.x / stockWidth, 0.0, 1.0);
            const double laneHeight =
                barHeight * std::clamp(lane.width / stockWidth, 0.0, 1.0);
            if (laneRight - laneLeft < 1.0 || laneHeight < 1.0) continue;
            painter.setPen(lanePen);
            painter.setBrush(laneFill);
            painter.drawRect(QRectF(laneLeft, laneTop, laneRight - laneLeft, laneHeight)
                                 .adjusted(0.25, 0.25, -0.25, -0.25));
        }
        // A piece narrower than its lane leaves a side strip of waste; hatch
        // it inside the lane so the gap reads as waste, not as an empty board.
        for (const wb::CutPlacement& placement : plan.placements) {
            if (placement.board != board) continue;
            const DrawnLane* lane = laneFor(placement);
            if (!lane) continue;
            const double pieceWidth = placement.width > 0.0 ? placement.width : stockWidth;
            if (lane->width <= pieceWidth + 1e-9) continue;
            const double pieceTop =
                top + barHeight * std::clamp(placement.widthOffset / stockWidth, 0.0, 1.0);
            const double pieceHeight =
                barHeight * std::clamp(pieceWidth / stockWidth, 0.0, 1.0);
            const double wasteTop = pieceTop + pieceHeight;
            const double wasteBottom =
                top + barHeight *
                          std::clamp((placement.widthOffset + lane->width) / stockWidth, 0.0,
                                     1.0);
            if (wasteBottom - wasteTop < 0.4) continue;
            painter.setPen(QPen(warning, 0.7, Qt::DotLine));
            painter.setBrush(QBrush(wasteFill, Qt::BDiagPattern));
            painter.drawRect(QRectF(left + placement.start * scale, wasteTop,
                                    placement.length * scale, wasteBottom - wasteTop)
                                 .adjusted(0.3, 0.3, -0.3, -0.3));
        }
    }
    for (const wb::CutPlacement& placement : plan.placements) {
        if (placement.board != board) continue;
        const double pieceWidth = placement.width > 0.0 ? placement.width : stockWidth;
        const double pieceHeight = stockWidth > 0.0
                                       ? barHeight * std::clamp(pieceWidth / stockWidth, 0.0,
                                                                1.0)
                                       : barHeight;
        const double pieceTop = stockWidth > 0.0
                                    ? top + barHeight *
                                                std::clamp(placement.widthOffset /
                                                               stockWidth,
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
    if (offcut > 1e-9) {
        const double end = stockLength - offcut;
        const double offLeft = left + end * scale;
        const double offWidth = width - end * scale;
        painter.setPen(QPen(warning, 1.0, Qt::DashLine));
        painter.setBrush(QBrush(wasteFill, Qt::BDiagPattern));
        painter.drawRect(QRectF(offLeft, top, offWidth, barHeight).adjusted(0.5, 0.5, -0.5, -0.5));
    }
    painter.restore();

    // Size indicators: the top lane is measured above the board, the other
    // lanes in rows below it, with short tick marks instead of long lines that
    // would cross other rows.
    QFont dimFont = baseFont;
    dimFont.setPixelSize(print ? 8 : 10);
    painter.setFont(dimFont);
    painter.setPen(QPen(muted, 1.0));
    const auto drawLengthDimension = [&](double x0, double x1, double lineY,
                                         const QString& text) {
        if (x1 - x0 < 2.0) return;
        const double tick = 3.0;
        painter.drawLine(QPointF(x0, lineY - tick), QPointF(x0, lineY + tick));
        painter.drawLine(QPointF(x1, lineY - tick), QPointF(x1, lineY + tick));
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
    const double pieceDimBase = bar.bottom() + 13.0;
    for (const wb::CutPlacement& placement : plan.placements) {
        if (placement.board != board) continue;
        const double x0 = left + placement.start * scale;
        const double x1 = x0 + placement.length * scale;
        if (x1 - x0 < 24.0) continue;
        const int laneIndex = hasSection ? laneIndexFor(placement) : 0;
        double lineY = pieceDimBase + laneIndex * dimRowHeight;
        if (topLaneRow) {
            if (laneIndex == 0)
                lineY = top - 11.0;
            else
                lineY = pieceDimBase + (laneIndex - 1) * dimRowHeight;
        }
        drawLengthDimension(x0, x1, lineY,
                            QString::fromStdString(
                                wb::formatLength(placement.length, unit)));
    }
    drawLengthDimension(left, left + width,
                        pieceDimBase + belowLaneRows * dimRowHeight + 2.0,
                        QString::fromStdString(wb::formatLength(stockLength, unit)));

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

        // A small end-on cross-section view shows the lane footprints, so the
        // stock width and thickness used (and the gaps between lanes) read at
        // a glance.
        const double profileScale = 38.0 / std::max(stockWidth, stockThickness);
        const double profileWidth = stockWidth * profileScale;
        const double profileHeight = stockThickness * profileScale;
        const QRectF profile(bar.right() + 42.0,
                             bar.center().y() - profileHeight * 0.5,
                             profileWidth, profileHeight);
        painter.setPen(QPen(stockOutline, 0.9));
        painter.setBrush(stockFill);
        painter.drawRect(profile);
        painter.save();
        painter.setClipRect(profile);
        for (const DrawnLane& lane : lanes) {
            if (!(lane.width > 0.0) || !(lane.thickness > 0.0)) continue;
            const QRectF laneSection(
                profile.left() + lane.x * profileScale,
                profile.top() + lane.y * profileScale,
                lane.width * profileScale, lane.thickness * profileScale);
            const QColor fill = pieceColor(lane.item, print);
            painter.setPen(QPen(fill.darker(150), 0.6));
            painter.setBrush(fill);
            painter.drawRect(laneSection);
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

    void setPlanData(const wb::CutPlan& plan, const std::vector<wb::CutItem>& items, wb::Unit unit,
                     bool hasStock)
    {
        plan_ = plan;
        items_ = items;
        unit_ = unit;
        hasStock_ = hasStock;
        const int boards = std::max(1, plan_.boardCount);
        const int groups = static_cast<int>(groupOptions().size());
        const double needed = boards * boardRowHeight() + groups * kGroupHeight;
        setMinimumHeight(std::max(180, static_cast<int>(needed)));
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), uiColors().surface);
        if (plan_.boardCount <= 0) {
            if (!hasStock_ && !items_.empty()) {
                QFont font = painter.font();
                font.setPixelSize(12);
                painter.setFont(font);
                painter.setPen(uiColors().muted);
                painter.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
                                 QCoreApplication::translate(
                                     "StockLayoutWindow",
                                     "Add a stock option to see the cuts."));
            } else {
                drawStockPlan(painter, QRectF(rect()), plan_, 0, items_, unit_, false);
            }
            return;
        }
        const std::vector<int> groups = groupOptions();
        if (groups.empty() ||
            plan_.boards.size() < static_cast<std::size_t>(plan_.boardCount)) {
            // Defensive fallback when a plan has no per-board option records.
            const double rowHeight = static_cast<double>(height()) / plan_.boardCount;
            for (int board = 0; board < plan_.boardCount; ++board)
                drawStockPlan(painter, QRectF(0.0, board * rowHeight, width(), rowHeight),
                              plan_, board, items_, unit_, false);
            return;
        }
        const double needed =
            plan_.boardCount * boardRowHeight() +
            static_cast<double>(groups.size()) * kGroupHeight;
        const double extra = std::max(0.0, static_cast<double>(height()) - needed);
        const double boardHeight = boardRowHeight() + extra / plan_.boardCount;
        double y = 0.0;
        for (int option : groups) {
            std::vector<int> boards;
            for (int board = 0; board < plan_.boardCount; ++board)
                if (plan_.boards[static_cast<std::size_t>(board)].option == option)
                    boards.push_back(board);
            if (boards.empty()) continue;
            drawGroupHeader(painter, QRectF(0.0, y, width(), kGroupHeight), boards);
            y += kGroupHeight;
            for (int board : boards) {
                drawStockPlan(painter, QRectF(0.0, y, width(), boardHeight), plan_, board,
                              items_, unit_, false);
                y += boardHeight;
            }
        }
    }

private:
    static constexpr double kBoardHeight = 172.0;
    static constexpr double kGroupHeight = 40.0;

    /// Taller boards when a plan uses four or more cross-section lanes, so
    /// every lane's length dimension gets its own row below the board.
    double boardRowHeight() const
    {
        int maxLanes = 1;
        for (int board = 0; board < plan_.boardCount; ++board)
            maxLanes = std::max(maxLanes, boardLaneCount(plan_, board));
        return std::max(kBoardHeight, 136.0 + 12.0 * maxLanes);
    }

    std::vector<int> groupOptions() const
    {
        std::vector<int> options;
        for (int board = 0;
             board < plan_.boardCount && board < static_cast<int>(plan_.boards.size()); ++board) {
            const int option = plan_.boards[static_cast<std::size_t>(board)].option;
            if (std::find(options.begin(), options.end(), option) == options.end())
                options.push_back(option);
        }
        return options;
    }

    void drawGroupHeader(QPainter& painter, const QRectF& band, const std::vector<int>& boards) const
    {
        const wb::CutBoard& first = plan_.boards[static_cast<std::size_t>(boards.front())];
        const UiColors& colors = uiColors();
        QString label =
            materialLabel(QString::fromStdString(first.stockName), first.length, unit_);
        const QString section = sectionLabel(first.width, first.thickness, unit_);
        if (!section.isEmpty()) label += QStringLiteral(" · ") + section;
        int onHand = 0;
        for (int board : boards)
            if (plan_.boardInStock(board)) ++onHand;
        const QString counts =
            QCoreApplication::translate("StockLayoutWindow", "%n board(s) used", nullptr,
                                        static_cast<int>(boards.size())) +
            QStringLiteral(" · ") +
            QCoreApplication::translate("StockLayoutWindow", "In stock: %1").arg(onHand) +
            QStringLiteral(" · ") +
            QCoreApplication::translate("StockLayoutWindow", "To buy: %1")
                .arg(static_cast<int>(boards.size()) - onHand);
        QFont labelFont = painter.font();
        labelFont.setPixelSize(12);
        labelFont.setBold(true);
        QFont smallFont = labelFont;
        smallFont.setPixelSize(11);
        smallFont.setBold(false);
        QFontMetricsF labelMetrics(labelFont);
        QFontMetricsF smallMetrics(smallFont);
        const double countsWidth = smallMetrics.horizontalAdvance(counts);
        const double left = 24.0;
        const double labelWidth = std::max(60.0, band.width() - left - countsWidth - 36.0);
        painter.setFont(labelFont);
        painter.setPen(colors.ink);
        painter.drawText(QRectF(left, band.top() + 6.0, labelWidth, band.height() - 12.0),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         labelMetrics.elidedText(label, Qt::ElideRight, labelWidth));
        painter.setFont(smallFont);
        painter.setPen(colors.muted);
        painter.drawText(QRectF(band.right() - countsWidth - 24.0, band.top() + 6.0,
                                countsWidth + 2.0, band.height() - 12.0),
                         Qt::AlignRight | Qt::AlignVCenter, counts);
        painter.setPen(QPen(mixColor(colors.surface, colors.ink, 0.14), 1.0));
        painter.drawLine(QPointF(left, band.bottom() - 1.0),
                         QPointF(band.right() - 24.0, band.bottom() - 1.0));
    }

    wb::CutPlan plan_;
    std::vector<wb::CutItem> items_;
    wb::Unit unit_ = wb::Unit::Millimeter;
    bool hasStock_ = false;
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
                       const std::vector<wb::StockOption>& options, double kerf,
                       wb::Unit unit, const QString& projectName, const QString& path,
                       std::string* error)
{
    const auto fail = [error](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (items.empty()) return fail("Add a piece before exporting a layout.");
    bool anyStock = false;
    for (const wb::StockOption& option : options)
        if (option.length > 0.0) anyStock = true;
    if (!anyStock)
        return fail("Add a stock option with a positive length before exporting.");

    const QString title = projectName.trimmed().isEmpty()
                              ? QStringLiteral("Linear Stock")
                              : projectName.trimmed() + QStringLiteral(" — Linear Stock");
    wb::ui::pdf::ReportPage page(path, title, false);
    if (!page.begin()) return fail("Could not create the PDF file.");
    QPainter& painter = page.painter;
    const double pageW = page.pageWidth;
    const double pageH = page.pageHeight;
    const QColor ink = wb::ui::pdf::ink();
    const QColor muted = wb::ui::pdf::muted();
    const QColor warning(140, 75, 15);
    const QColor rule = wb::ui::pdf::rule();
    const int boards = std::max(1, plan.boardCount);
    const auto qLength = [unit](double metres) {
        return QString::fromStdString(wb::formatLength(metres, unit));
    };
    const bool hasUnplaced = !plan.unplaced.empty();

    // The first pages are the cut list table, then the summary page, then one
    // page per board.
    const double tableTop = 158.0;
    const double headerHeight = 26.0;
    const double rowHeight = 28.0;
    const double footerLineY = 569.0;
    const int rowsPerPage = std::min(
        15, std::max(1, static_cast<int>((footerLineY - 14.0 - tableTop - headerHeight) / rowHeight)));
    const int rowCount = static_cast<int>(items.size());
    const int tablePages = std::max(1, (rowCount + rowsPerPage - 1) / rowsPerPage);
    const int summaryPage = tablePages;
    const int firstBoardPage = summaryPage + 1;
    const int totalPages = firstBoardPage + boards;

    QFont bodyFont = painter.font();
    bodyFont.setPixelSize(9);
    bodyFont.setBold(false);
    QFont tableFont = painter.font();
    tableFont.setPixelSize(12);
    tableFont.setBold(false);

    QStringList optionLabels;
    for (const wb::StockOption& option : options) {
        if (!(option.length > 0.0)) continue;
        QString label =
            materialLabel(QString::fromStdString(option.name), option.length, unit);
        const QString optionSection = sectionLabel(option.width, option.thickness, unit);
        if (!optionSection.isEmpty())
            label += QStringLiteral(" (") + optionSection + QStringLiteral(")");
        optionLabels.append(label);
    }
    const QString stockText =
        optionLabels.size() <= 2
            ? optionLabels.join(QStringLiteral("; "))
            : QCoreApplication::translate("StockLayoutWindow", "%1 stock options")
                  .arg(optionLabels.size());
    const QString reportDetails =
        QCoreApplication::translate("StockLayoutWindow", "Stock: %1").arg(stockText) +
        QStringLiteral("  ·  ") +
        QCoreApplication::translate("StockLayoutWindow", "Kerf %1")
            .arg(wb::formatKerf(kerf, unit));
    const auto beginPage = [&](int pageIndex) -> bool {
        return page.beginPage(pageIndex, title,
                              QCoreApplication::translate("StockLayoutWindow", "Linear stock"),
                              reportDetails);
    };
    const auto drawFooter = [&](int pageIndex) {
        page.drawFooter(pageIndex, title, totalPages);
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

    // Summary page: every stock option with its usage, the boards to buy and
    // the pieces that fit no option.
    {
        const int pageIndex = summaryPage;
        if (!beginPage(pageIndex)) {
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
        double y = 162.0;
        QFont sectionHead = tableFont;
        sectionHead.setBold(true);
        const auto drawSectionRow = [&](const QVector<QPair<QString, double>>& tableColumns,
                                        const QStringList& values, bool header, double* rowY) {
            double x = 36.0;
            painter.setFont(header ? sectionHead : tableFont);
            painter.setPen(header ? muted : ink);
            for (int column = 0; column < tableColumns.size(); ++column) {
                const QString text = column < values.size() ? values.at(column) : QString();
                const double width = tableColumns.at(column).second - 8.0;
                painter.drawText(QRectF(x, *rowY, width, 22.0),
                                 Qt::AlignLeft | Qt::AlignVCenter,
                                 QFontMetricsF(painter.font())
                                     .elidedText(text, Qt::ElideRight, width));
                x += tableColumns.at(column).second;
            }
            *rowY += 22.0;
        };
        painter.setFont(sectionHead);
        painter.setPen(ink);
        painter.drawText(QRectF(36.0, y, pageW - 72.0, 20.0),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QCoreApplication::translate("StockLayoutWindow", "Stock options"));
        y += 24.0;
        const QVector<QPair<QString, double>> optionColumns = {
            {QCoreApplication::translate("StockLayoutWindow", "Name"), 240.0},
            {QCoreApplication::translate("StockLayoutWindow", "Length"), 110.0},
            {QCoreApplication::translate("StockLayoutWindow", "Width"), 100.0},
            {QCoreApplication::translate("StockLayoutWindow", "Thickness"), 100.0},
            {QCoreApplication::translate("StockLayoutWindow", "On hand"), 80.0},
            {QCoreApplication::translate("StockLayoutWindow", "Used"), 60.0},
            {QCoreApplication::translate("StockLayoutWindow", "To buy"), 80.0},
        };
        QStringList optionHeader;
        for (const auto& column : optionColumns) optionHeader << column.first;
        drawSectionRow(optionColumns, optionHeader, true, &y);
        for (int option = 0; option < static_cast<int>(options.size()); ++option) {
            const wb::StockOption& entry = options[static_cast<std::size_t>(option)];
            int used = 0;
            int inStock = 0;
            for (const wb::CutBoard& board : plan.boards) {
                if (board.option != option) continue;
                ++used;
                if (board.inStock) ++inStock;
            }
            QStringList values;
            values << QString::fromStdString(entry.name) << qLength(entry.length)
                   << (entry.width > 0.0 ? qLength(entry.width) : QStringLiteral("—"))
                   << (entry.thickness > 0.0 ? qLength(entry.thickness) : QStringLiteral("—"))
                   << QString::number(entry.available) << QString::number(used)
                   << QString::number(used - inStock);
            drawSectionRow(optionColumns, values, false, &y);
        }
        y += 16.0;
        const std::vector<wb::StockPurchase> purchases = plan.purchases();
        if (!purchases.empty()) {
            painter.setFont(sectionHead);
            painter.setPen(ink);
            painter.drawText(QRectF(36.0, y, pageW - 72.0, 20.0),
                             Qt::AlignLeft | Qt::AlignVCenter,
                             QCoreApplication::translate("StockLayoutWindow",
                                                         "Purchase recommendations"));
            y += 24.0;
            const QVector<QPair<QString, double>> purchaseColumns = {
                {QCoreApplication::translate("StockLayoutWindow", "Stock"), 250.0},
                {QCoreApplication::translate("StockLayoutWindow", "Length"), 120.0},
                {QCoreApplication::translate("StockLayoutWindow", "Width"), 100.0},
                {QCoreApplication::translate("StockLayoutWindow", "Thickness"), 110.0},
                {QCoreApplication::translate("StockLayoutWindow", "Quantity"), 90.0},
            };
            QStringList header;
            for (const auto& column : purchaseColumns) header << column.first;
            drawSectionRow(purchaseColumns, header, true, &y);
            for (const wb::StockPurchase& purchase : purchases) {
                painter.setPen(warning);
                QStringList values;
                values << QString::fromStdString(purchase.stockName) << qLength(purchase.length)
                       << (purchase.width > 0.0 ? qLength(purchase.width) : QStringLiteral("—"))
                       << (purchase.thickness > 0.0 ? qLength(purchase.thickness)
                                                    : QStringLiteral("—"))
                       << QString::number(purchase.count);
                drawSectionRow(purchaseColumns, values, false, &y);
            }
            painter.setPen(ink);
            y += 16.0;
        }
        if (hasUnplaced) {
            painter.setFont(sectionHead);
            painter.setPen(ink);
            painter.drawText(QRectF(36.0, y, pageW - 72.0, 20.0),
                             Qt::AlignLeft | Qt::AlignVCenter,
                             QCoreApplication::translate("StockLayoutWindow", "Not fitting"));
            y += 24.0;
            const QVector<QPair<QString, double>> unplacedColumns = {
                {QCoreApplication::translate("StockLayoutWindow", "Piece"), 250.0},
                {QCoreApplication::translate("StockLayoutWindow", "Length"), 120.0},
                {QCoreApplication::translate("StockLayoutWindow", "Width"), 100.0},
                {QCoreApplication::translate("StockLayoutWindow", "Thickness"), 110.0},
                {QCoreApplication::translate("StockLayoutWindow", "Quantity"), 90.0},
            };
            QStringList header;
            for (const auto& column : unplacedColumns) header << column.first;
            drawSectionRow(unplacedColumns, header, true, &y);
            for (const wb::CutItem& entry : plan.unplaced) {
                if (y > pageH - 60.0) break;
                painter.setPen(warning);
                QStringList values;
                values << QString::fromStdString(entry.name) << qLength(entry.length)
                       << (entry.width > 0.0 ? qLength(entry.width) : QStringLiteral("—"))
                       << (entry.thickness > 0.0 ? qLength(entry.thickness) : QStringLiteral("—"))
                       << QString::number(std::max(1, entry.quantity));
                drawSectionRow(unplacedColumns, values, false, &y);
            }
        }
        drawFooter(pageIndex);
    }

    for (int board = 0; board < boards; ++board) {
        const int pageIndex = firstBoardPage + board;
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
        const QString boardMaterial =
            board < plan.boardCount
                ? materialLabel(QString::fromStdString(plan.boardStockName(board)),
                                plan.boardLength(board), unit)
                : QString();
        const QString statusText =
            boardMaterial.isEmpty()
                ? statusLabel(inStock)
                : boardMaterial + QStringLiteral("  ·  ") + statusLabel(inStock);
        QString details = QCoreApplication::translate("StockLayoutWindow",
                                                       "Board %1 of %2  ·  %3")
                              .arg(board + 1)
                              .arg(boards)
                              .arg(statusText);
        const QString sectionText =
            board < plan.boardCount
                ? sectionLabel(plan.boardWidth(board), plan.boardThickness(board), unit)
                : QString();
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
        drawStockPlan(painter, sheetArea, plan, board, items, unit, true);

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
                        .arg(materialLabel(
                            QString::fromStdString(plan.boardStockName(board)),
                            plan.boardLength(board), unit));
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

    // A 2x2 dressed section (38 x 38 mm) is the default stock, matching the
    // common board preset, and its name is visible from the first open.
    const double defaultThickness = 0.038;
    const double defaultWidth = 0.038;

    stockKerf_ = makeKerfCombo(this, QStringLiteral("stockKerf"), this, wb::kDefaultKerf, unit_,
                               [this] {
                                   if (!updating_) recompute();
                               });
    stockKerf_->setToolTip(tr("Common saw kerfs. Type another value if you need it."));

    auto* optionsLabel = new QLabel(tr("Stock options"), this);
    optionsLabel->setObjectName(QStringLiteral("stockSection"));
    layout->addWidget(optionsLabel);
    optionTable_ = new QTableWidget(0, 7, this);
    optionTable_->setObjectName(QStringLiteral("stockOptionTable"));
    optionTable_->setHorizontalHeaderLabels({tr("Name"), tr("Length"), tr("Width"),
                                             tr("Thickness"), tr("On hand"), tr("Used"),
                                             tr("To buy")});
    optionTable_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int column = 1; column < 7; ++column)
        optionTable_->horizontalHeader()->setSectionResizeMode(column,
                                                               QHeaderView::ResizeToContents);
    optionTable_->verticalHeader()->setVisible(false);
    optionTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    optionTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    optionTable_->setEditTriggers(QAbstractItemView::DoubleClicked |
                                  QAbstractItemView::EditKeyPressed |
                                  QAbstractItemView::SelectedClicked |
                                  QAbstractItemView::AnyKeyPressed);
    optionTable_->setToolTip(
        tr("Each row is one stock you can cut from. Double-click a cell to edit its name, "
           "length, section or on-hand count. A name you have not typed yourself follows the "
           "section, picking a lumber preset when the width and thickness match one."));
    connect(optionTable_, &QTableWidget::cellChanged, this, [this](int row, int column) {
        if (updating_) return;
        if (column == 0) {
            setOptionNameAuto(row, false);
        } else if (column == 2 || column == 3) {
            syncOptionNameFromSection(row);
        }
        recompute();
    });
    connect(optionTable_, &QTableWidget::currentCellChanged, this,
            [this](int currentRow, int, int, int) {
                if (updating_ || currentRow < 0) return;
                currentOption_ = currentRow;
                syncPresetCombo();
            });
    layout->addWidget(optionTable_);
    auto* optionButtons = new QHBoxLayout();
    optionButtons->setSpacing(6);
    auto* addStockButton = new QPushButton(tr("Add stock"), this);
    addStockButton->setObjectName(QStringLiteral("addStockOptionButton"));
    addStockButton->setFocusPolicy(Qt::NoFocus);
    auto* removeStockButton = new QPushButton(tr("Remove stock"), this);
    removeStockButton->setObjectName(QStringLiteral("removeStockOptionButton"));
    removeStockButton->setFocusPolicy(Qt::NoFocus);
    optionButtons->addWidget(addStockButton);
    optionButtons->addWidget(removeStockButton);
    optionButtons->addSpacing(10);
    auto* presetLabel = new QLabel(tr("Preset:"), this);
    presetLabel->setObjectName(QStringLiteral("stockField"));
    presetCombo_ = new QComboBox(this);
    presetCombo_->setObjectName(QStringLiteral("stockPresetCombo"));
    presetCombo_->setFocusPolicy(Qt::ClickFocus);
    presetCombo_->setToolTip(
        tr("Choose a lumber preset for the selected stock row. Custom sections are typed in "
           "the Width and Thickness cells."));
    presetCombo_->addItem(tr("Custom"), -1);
    for (int index = 0; index <= static_cast<int>(wb::BoardPreset::FourByFour); ++index) {
        QString name = QString::fromLatin1(
            wb::boardPresetName(static_cast<wb::BoardPreset>(index)));
        name.replace(QLatin1Char('x'), QStringLiteral("×"));
        presetCombo_->addItem(name, index);
    }
    connect(presetCombo_, QOverload<int>::of(&QComboBox::activated), this, [this](int index) {
        if (updating_ || !presetCombo_) return;
        const int preset = presetCombo_->itemData(index).toInt();
        if (preset >= 0)
            applyPresetToCurrentOption(preset);
        else
            makeCurrentOptionCustom();
    });
    optionButtons->addWidget(presetLabel);
    optionButtons->addWidget(presetCombo_);
    auto* sectionHint = new QLabel(
        tr("Pieces wider or thicker than the nominal section do not fit."), this);
    sectionHint->setObjectName(QStringLiteral("stockHint"));
    sectionHint->setWordWrap(false);
    optionButtons->addSpacing(12);
    optionButtons->addWidget(sectionHint);
    optionButtons->addStretch(1);
    layout->addLayout(optionButtons);
    connect(addStockButton, &QPushButton::clicked, this,
            [this, defaultWidth, defaultThickness] {
        wb::StockOption option;
        option.name = "2×2";
        option.length = 3.2;
        option.width = defaultWidth;
        option.thickness = defaultThickness;
        option.available = 1;
        if (currentStockOption(option)) {
            // Duplicate the selected stock so a second length or count is one
            // edit away; fall back to the defaults when the selection is empty.
        }
        addOptionRow(QString::fromStdString(option.name), option.length, option.width,
                     option.thickness, option.available);
        selectOptionRow(optionTable_->rowCount() - 1);
        recompute();
    });
    connect(removeStockButton, &QPushButton::clicked, this, [this] {
        if (!optionTable_ || optionTable_->rowCount() == 0) return;
        int row = optionTable_->currentRow();
        if (row < 0) row = currentOption_;
        if (row < 0 || row >= optionTable_->rowCount()) return;
        {
            const QSignalBlocker block(optionTable_);
            optionTable_->removeRow(row);
        }
        selectOptionRow(std::min(row, optionTable_->rowCount() - 1));
        recompute();
    });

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
    auto* planRow = new QHBoxLayout();
    planRow->setSpacing(6);
    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("stockSummary"));
    planRow->addWidget(summary_, 1);
    auto* kerfLabel = new QLabel(tr("Kerf:"), this);
    kerfLabel->setObjectName(QStringLiteral("stockField"));
    planRow->addWidget(kerfLabel);
    planRow->addWidget(stockKerf_);
    auto* kerfUnit = new QLabel(QString::fromLatin1(wb::unitSuffix(unit_)), this);
    kerfUnit->setObjectName(QStringLiteral("layoutUnit"));
    planRow->addWidget(kerfUnit);
    right->addLayout(planRow);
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
        double width = 0.0;
        double thickness = 0.0;
        wb::StockOption option;
        if (currentStockOption(option)) {
            width = option.width;
            thickness = option.thickness;
        }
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
    selectOptionRow(currentOption_);
    recompute();
}

void StockLayoutWindow::setDocument(wb::Document* document)
{
    document_ = document;
}

void StockLayoutWindow::clearPieces()
{
    if (!table_) return;
    {
        const QSignalBlocker block(table_);
        table_->setRowCount(0);
    }
    recompute();
}

void StockLayoutWindow::setProjectPath(const QString& path)
{
    if (!optionTable_) return;
    const QString normalized =
        path.trimmed().isEmpty() ? QString() : QDir::cleanPath(path.trimmed());
    if (normalized == projectPath_) return;
    if (settingsReady_ && !projectSettingsGroup().isEmpty()) saveSettings();
    projectPath_ = normalized;
    loadSettings();
    selectOptionRow(currentOption_);
    recompute();
}

void StockLayoutWindow::adoptProjectPath(const QString& path)
{
    if (!optionTable_) return;
    const QString normalized =
        path.trimmed().isEmpty() ? QString() : QDir::cleanPath(path.trimmed());
    if (normalized == projectPath_) return;
    if (settingsReady_ && !projectSettingsGroup().isEmpty()) saveSettings();
    projectPath_ = normalized;
    saveSettings();
}

void StockLayoutWindow::restyle()
{
    applyStyle();
    if (table_ && optionTable_) recompute();
    if (canvas_) canvas_->update();
}

void StockLayoutWindow::setUnit(wb::Unit unit)
{
    if (!optionTable_ || !stockKerf_) return;
    const wb::Unit old = unit_;
    const double kerf = wb::kerfFromCombo(stockKerf_, old);
    unit_ = unit;
    wb::fillKerfCombo(stockKerf_, kerf, unit_, false);
    for (QLabel* label : findChildren<QLabel*>(QStringLiteral("layoutUnit")))
        label->setText(QString::fromLatin1(wb::unitSuffix(unit_)));
    const auto convertLengths = [&](QTableWidget* rows) {
        if (!rows) return;
        const QSignalBlocker block(rows);
        for (int row = 0; row < rows->rowCount(); ++row) {
            for (int column = 1; column <= 3; ++column) {
                QTableWidgetItem* item = rows->item(row, column);
                if (!item || item->text().trimmed().isEmpty()) continue;
                const double metres = parseMetres(item->text(), old);
                if (metres > 0.0)
                    item->setText(QString::fromStdString(wb::formatNumber(metres, unit_)));
            }
        }
    };
    convertLengths(table_);
    convertLengths(optionTable_);
    if (optionTable_) {
        for (int row = 0; row < optionTable_->rowCount(); ++row) {
            if (!optionNameIsAuto(row)) continue;
            const double width = parseMetres(optionCellText(row, 2), unit_);
            const double thickness = parseMetres(optionCellText(row, 3), unit_);
            setOptionCell(row, 0, autoOptionName(width, thickness));
            setOptionNameAuto(row, true);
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
    if (!optionTable_ || !stockKerf_) return;
    if (optionTable_->rowCount() == 0)
        addOptionRow(QString(), 3.2, 0.0, 0.0, 1);
    int row = currentOption_;
    if (row < 0 || row >= optionTable_->rowCount()) row = 0;
    selectOptionRow(row);
    setOptionCell(row, 1,
                  QString::fromStdString(wb::formatNumber(std::max(0.0, length), unit_)));
    setOptionCell(row, 4, QString::number(std::max(0, available)));
    wb::fillKerfCombo(stockKerf_, kerf, unit_, false);
    recompute();
}

void StockLayoutWindow::setStockSection(double width, double thickness)
{
    if (!optionTable_) return;
    if (optionTable_->rowCount() == 0)
        addOptionRow(QString(), 3.2, 0.0, 0.0, 1);
    int row = currentOption_;
    if (row < 0 || row >= optionTable_->rowCount()) row = 0;
    selectOptionRow(row);
    setOptionCell(row, 2, width > 0.0 ? QString::fromStdString(wb::formatNumber(width, unit_))
                                      : QString());
    setOptionCell(row, 3, thickness > 0.0
                              ? QString::fromStdString(wb::formatNumber(thickness, unit_))
                              : QString());
    setOptionPresetCustom(row, false);
    syncOptionNameFromSection(row);
    recompute();
}

void StockLayoutWindow::setStockName(const QString& name)
{
    if (!optionTable_) return;
    if (optionTable_->rowCount() == 0)
        addOptionRow(QString(), 3.2, 0.0, 0.0, 1);
    int row = currentOption_;
    if (row < 0 || row >= optionTable_->rowCount()) row = 0;
    selectOptionRow(row);
    const double width = parseMetres(optionCellText(row, 2), unit_);
    const double thickness = parseMetres(optionCellText(row, 3), unit_);
    const QString trimmed = name.trimmed();
    setOptionCell(row, 0, trimmed);
    setOptionNameAuto(row, trimmed.isEmpty() || trimmed == autoOptionName(width, thickness));
    recompute();
}

QString StockLayoutWindow::optionCellText(int row, int column) const
{
    if (!optionTable_ || row < 0 || row >= optionTable_->rowCount()) return QString();
    const QTableWidgetItem* item = optionTable_->item(row, column);
    return item ? item->text().trimmed() : QString();
}

void StockLayoutWindow::setOptionCell(int row, int column, const QString& text)
{
    if (!optionTable_ || row < 0 || row >= optionTable_->rowCount()) return;
    const QSignalBlocker block(optionTable_);
    QTableWidgetItem* item = optionTable_->item(row, column);
    if (item)
        item->setText(text);
    else
        optionTable_->setItem(row, column, new QTableWidgetItem(text));
}

QString StockLayoutWindow::autoOptionName(double width, double thickness) const
{
    if (!(width > 0.0) || !(thickness > 0.0)) return tr("Custom");
    const int presetIndex = stockPresetForSection(width, thickness);
    if (presetIndex >= 0) {
        QString name = QString::fromLatin1(
            wb::boardPresetName(static_cast<wb::BoardPreset>(presetIndex)));
        name.replace(QLatin1Char('x'), QStringLiteral("×"));
        return name;
    }
    return customOptionName(width, thickness);
}

QString StockLayoutWindow::customOptionName(double width, double thickness) const
{
    if (!(width > 0.0) || !(thickness > 0.0)) return tr("Custom");
    return tr("Custom %1 × %2")
        .arg(QString::fromStdString(wb::formatNumber(width, unit_)),
             QString::fromStdString(wb::formatNumber(thickness, unit_)));
}

bool StockLayoutWindow::optionPresetIsCustom(int row) const
{
    if (!optionTable_ || row < 0 || row >= optionTable_->rowCount()) return false;
    const QTableWidgetItem* item = optionTable_->item(row, 0);
    return item && item->data(kOptionPresetCustomRole).toBool();
}

void StockLayoutWindow::setOptionPresetCustom(int row, bool custom)
{
    if (!optionTable_ || row < 0 || row >= optionTable_->rowCount()) return;
    const QSignalBlocker block(optionTable_);
    if (QTableWidgetItem* item = optionTable_->item(row, 0))
        item->setData(kOptionPresetCustomRole, custom);
}

bool StockLayoutWindow::optionNameIsAuto(int row) const
{
    if (!optionTable_ || row < 0 || row >= optionTable_->rowCount()) return false;
    const QTableWidgetItem* item = optionTable_->item(row, 0);
    return item && item->data(Qt::UserRole).toBool();
}

void StockLayoutWindow::setOptionNameAuto(int row, bool automatic)
{
    if (!optionTable_ || row < 0 || row >= optionTable_->rowCount()) return;
    const QSignalBlocker block(optionTable_);
    if (QTableWidgetItem* item = optionTable_->item(row, 0))
        item->setData(Qt::UserRole, automatic);
}

void StockLayoutWindow::syncOptionNameFromSection(int row)
{
    if (!optionTable_ || row < 0 || row >= optionTable_->rowCount()) return;
    if (!optionNameIsAuto(row)) return;
    const double width = parseMetres(optionCellText(row, 2), unit_);
    const double thickness = parseMetres(optionCellText(row, 3), unit_);
    const QString name = autoOptionName(width, thickness);
    const QSignalBlocker block(optionTable_);
    setOptionCell(row, 0, name);
    setOptionNameAuto(row, true);
}

void StockLayoutWindow::syncPresetCombo()
{
    if (!presetCombo_ || !optionTable_) return;
    const bool hasRow =
        currentOption_ >= 0 && currentOption_ < optionTable_->rowCount();
    presetCombo_->setEnabled(hasRow);
    int comboIndex = 0;
    if (hasRow) {
        const double width = parseMetres(optionCellText(currentOption_, 2), unit_);
        const double thickness = parseMetres(optionCellText(currentOption_, 3), unit_);
        const int preset = stockPresetForSection(width, thickness);
        if (preset < 0 && optionPresetIsCustom(currentOption_))
            setOptionPresetCustom(currentOption_, false);
        if (preset >= 0 && !optionPresetIsCustom(currentOption_)) {
            const int found = presetCombo_->findData(preset);
            if (found >= 0) comboIndex = found;
        }
    }
    const QSignalBlocker block(presetCombo_);
    presetCombo_->setCurrentIndex(comboIndex);
}

void StockLayoutWindow::applyPresetToCurrentOption(int presetIndex)
{
    if (!optionTable_ || currentOption_ < 0 || currentOption_ >= optionTable_->rowCount()) return;
    if (presetIndex < 0 || presetIndex > static_cast<int>(wb::BoardPreset::FourByFour)) return;
    const wb::BoardPreset preset = static_cast<wb::BoardPreset>(presetIndex);
    const double width = wb::boardPresetWidth(preset);
    const double thickness = wb::boardPresetThickness(preset);
    setOptionPresetCustom(currentOption_, false);
    setOptionCell(currentOption_, 2,
                  QString::fromStdString(wb::formatNumber(width, unit_)));
    setOptionCell(currentOption_, 3,
                  QString::fromStdString(wb::formatNumber(thickness, unit_)));
    syncOptionNameFromSection(currentOption_);
    syncPresetCombo();
    recompute();
}

void StockLayoutWindow::makeCurrentOptionCustom()
{
    if (!optionTable_ || currentOption_ < 0 || currentOption_ >= optionTable_->rowCount()) return;
    const double width = parseMetres(optionCellText(currentOption_, 2), unit_);
    const double thickness = parseMetres(optionCellText(currentOption_, 3), unit_);
    if (stockPresetForSection(width, thickness) < 0) {
        setOptionPresetCustom(currentOption_, false);
        syncPresetCombo();
        return;
    }
    setOptionPresetCustom(currentOption_, true);
    if (optionNameIsAuto(currentOption_)) {
        setOptionCell(currentOption_, 0, customOptionName(width, thickness));
        setOptionNameAuto(currentOption_, true);
    }
    syncPresetCombo();
    recompute();
}

bool StockLayoutWindow::currentStockOption(wb::StockOption& option) const
{
    if (!optionTable_ || currentOption_ < 0 || currentOption_ >= optionTable_->rowCount())
        return false;
    option.name = optionCellText(currentOption_, 0).toStdString();
    option.length = parseMetres(optionCellText(currentOption_, 1), unit_);
    option.width = parseMetres(optionCellText(currentOption_, 2), unit_);
    option.thickness = parseMetres(optionCellText(currentOption_, 3), unit_);
    if (!(option.width > 0.0) || !(option.thickness > 0.0)) {
        option.width = 0.0;
        option.thickness = 0.0;
    }
    bool ok = false;
    const int available = optionCellText(currentOption_, 4).toInt(&ok);
    option.available = ok ? std::max(0, available) : 0;
    return true;
}

void StockLayoutWindow::selectOptionRow(int row)
{
    if (!optionTable_) return;
    if (optionTable_->rowCount() == 0) {
        currentOption_ = -1;
        {
            const QSignalBlocker block(optionTable_);
            optionTable_->clearSelection();
            optionTable_->setCurrentCell(-1, -1);
        }
        syncPresetCombo();
        return;
    }
    const int clamped = std::clamp(row, 0, optionTable_->rowCount() - 1);
    currentOption_ = clamped;
    {
        const QSignalBlocker block(optionTable_);
        optionTable_->setCurrentCell(clamped, 0);
    }
    syncPresetCombo();
}

void StockLayoutWindow::updateOptionStats(const wb::CutPlan& plan)
{
    if (!optionTable_) return;
    const QSignalBlocker block(optionTable_);
    const UiColors& colors = uiColors();
    for (int row = 0; row < optionTable_->rowCount(); ++row) {
        int used = 0;
        int toBuy = 0;
        for (const wb::CutBoard& board : plan.boards) {
            if (board.option != row) continue;
            ++used;
            if (!board.inStock) ++toBuy;
        }
        const auto setStat = [&](int column, int value) {
            QTableWidgetItem* item = optionTable_->item(row, column);
            if (!item) {
                item = new QTableWidgetItem();
                item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
                optionTable_->setItem(row, column, item);
            }
            item->setText(QString::number(value));
            if (column == 6 && value > 0)
                item->setForeground(colors.warning);
            else
                item->setData(Qt::ForegroundRole, QVariant());
        };
        setStat(5, used);
        setStat(6, toBuy);
    }
}

void StockLayoutWindow::addOptionRow(const QString& name, double length, double width,
                                     double thickness, int available)
{
    if (!optionTable_) return;
    const QSignalBlocker block(optionTable_);
    const int row = optionTable_->rowCount();
    optionTable_->insertRow(row);
    const auto setCell = [&](int column, const QString& text, bool editable) {
        auto* item = new QTableWidgetItem(text);
        Qt::ItemFlags flags = Qt::ItemIsEnabled | Qt::ItemIsSelectable;
        if (editable) flags |= Qt::ItemIsEditable;
        item->setFlags(flags);
        optionTable_->setItem(row, column, item);
    };
    setCell(0, name, true);
    if (QTableWidgetItem* nameItem = optionTable_->item(row, 0)) {
        const QString autoName = autoOptionName(width, thickness);
        nameItem->setData(Qt::UserRole, name.isEmpty() || name == autoName);
        nameItem->setData(kOptionPresetCustomRole, false);
    }
    setCell(1, QString::fromStdString(wb::formatNumber(length, unit_)), true);
    setCell(2,
            width > 0.0 ? QString::fromStdString(wb::formatNumber(width, unit_)) : QString(),
            true);
    setCell(3,
            thickness > 0.0 ? QString::fromStdString(wb::formatNumber(thickness, unit_))
                            : QString(),
            true);
    setCell(4, QString::number(std::max(0, available)), true);
    setCell(5, QStringLiteral("0"), false);
    setCell(6, QStringLiteral("0"), false);
}

void StockLayoutWindow::addStockOption(const QString& name, double length, double width,
                                       double thickness, int available)
{
    addOptionRow(name, length, width, thickness, available);
    if (optionTable_ && optionTable_->rowCount() > 0)
        selectOptionRow(optionTable_->rowCount() - 1);
    recompute();
}

void StockLayoutWindow::clearStockOptions()
{
    if (!optionTable_) return;
    {
        const QSignalBlocker block(optionTable_);
        optionTable_->setRowCount(0);
    }
    selectOptionRow(-1);
}

int StockLayoutWindow::stockOptionCount() const
{
    return optionTable_ ? optionTable_->rowCount() : 0;
}

std::vector<wb::StockOption> StockLayoutWindow::stockOptions() const
{
    std::vector<wb::StockOption> options;
    if (!optionTable_) return options;
    for (int row = 0; row < optionTable_->rowCount(); ++row) {
        const auto cellText = [&](int column) {
            const QTableWidgetItem* item = optionTable_->item(row, column);
            return item ? item->text().trimmed() : QString();
        };
        wb::StockOption option;
        option.name = cellText(0).toStdString();
        option.length = parseMetres(cellText(1), unit_);
        option.width = parseMetres(cellText(2), unit_);
        option.thickness = parseMetres(cellText(3), unit_);
        if (!(option.width > 0.0) || !(option.thickness > 0.0)) {
            option.width = 0.0;
            option.thickness = 0.0;
        }
        bool ok = false;
        const int available = cellText(4).toInt(&ok);
        option.available = ok ? std::max(0, available) : 0;
        options.push_back(option);
    }
    return options;
}

QString StockLayoutWindow::projectSettingsGroup() const
{
    if (projectPath_.isEmpty()) return QString();
    const QByteArray digest =
        QCryptographicHash::hash(projectPath_.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QStringLiteral("layout/stock/projects/") + QString::fromLatin1(digest);
}

void StockLayoutWindow::resetDefaultStockOptions()
{
    if (!optionTable_) return;
    {
        const QSignalBlocker block(optionTable_);
        optionTable_->setRowCount(0);
    }
    addOptionRow(QStringLiteral("2×2"), 3.2, 0.038, 0.038, 1);
    currentOption_ = 0;
}

void StockLayoutWindow::loadSettings()
{
    if (!optionTable_) return;
    bool loaded = false;
    const QString group = projectSettingsGroup();
    if (!group.isEmpty()) {
        QSettings settings;
        settings.beginGroup(group);
        const bool configured = settings.value(QStringLiteral("configured"), false).toBool();
        const int count = settings.beginReadArray(QStringLiteral("options"));
        if (configured || count > 0) {
            {
                const QSignalBlocker block(optionTable_);
                optionTable_->setRowCount(0);
            }
            for (int index = 0; index < count; ++index) {
                settings.setArrayIndex(index);
                const QString name = settings.value(QStringLiteral("name")).toString();
                const double length = settings.value(QStringLiteral("length"), 0.0).toDouble();
                const double width = settings.value(QStringLiteral("width"), 0.0).toDouble();
                const double thickness =
                    settings.value(QStringLiteral("thickness"), 0.0).toDouble();
                const int available = settings.value(QStringLiteral("available"), 0).toInt();
                addOptionRow(name, length, width, thickness, available);
                if (settings.contains(QStringLiteral("autoName"))) {
                    setOptionNameAuto(optionTable_->rowCount() - 1,
                                      settings.value(QStringLiteral("autoName")).toBool());
                }
                if (settings.contains(QStringLiteral("customPreset"))) {
                    setOptionPresetCustom(
                        optionTable_->rowCount() - 1,
                        settings.value(QStringLiteral("customPreset")).toBool());
                }
            }
            settings.endArray();
            loaded = true;
            currentOption_ = optionTable_->rowCount() > 0 ? 0 : -1;
        } else {
            settings.endArray();
        }
        settings.endGroup();
    }
    if (!loaded) resetDefaultStockOptions();
    if (stockKerf_) {
        QSettings settings;
        if (settings.contains(QStringLiteral("layout/stock/kerf"))) {
            const double kerf = settings.value(QStringLiteral("layout/stock/kerf")).toDouble();
            wb::fillKerfCombo(stockKerf_, kerf, unit_, false);
        }
    }
    settingsReady_ = true;
}

void StockLayoutWindow::saveSettings()
{
    if (!settingsReady_ || !optionTable_ || !stockKerf_) return;
    QSettings settings;
    settings.setValue(QStringLiteral("layout/stock/kerf"), wb::kerfFromCombo(stockKerf_, unit_));
    const QString group = projectSettingsGroup();
    if (group.isEmpty()) return;
    const std::vector<wb::StockOption> options = stockOptions();
    settings.beginGroup(group);
    settings.setValue(QStringLiteral("configured"), true);
    settings.remove(QStringLiteral("options"));
    settings.beginWriteArray(QStringLiteral("options"), static_cast<int>(options.size()));
    for (int index = 0; index < static_cast<int>(options.size()); ++index) {
        settings.setArrayIndex(index);
        const wb::StockOption& option = options[static_cast<std::size_t>(index)];
        settings.setValue(QStringLiteral("name"), QString::fromStdString(option.name));
        settings.setValue(QStringLiteral("length"), option.length);
        settings.setValue(QStringLiteral("width"), option.width);
        settings.setValue(QStringLiteral("thickness"), option.thickness);
        settings.setValue(QStringLiteral("available"), option.available);
        settings.setValue(QStringLiteral("autoName"), optionNameIsAuto(index));
        settings.setValue(QStringLiteral("customPreset"), optionPresetIsCustom(index));
    }
    settings.endArray();
    settings.endGroup();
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
    double width = 0.0;
    double thickness = 0.0;
    wb::StockOption option;
    if (currentStockOption(option)) {
        width = option.width;
        thickness = option.thickness;
    }
    addPieceRow(name, length, width, thickness, quantity);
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

wb::CutPlan StockLayoutWindow::packedPlan() const
{
    if (!optionTable_ || !stockKerf_) return wb::CutPlan{};
    return wb::packStockOptions(pieces(), stockOptions(), wb::kerfFromCombo(stockKerf_, unit_));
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
    if (!optionTable_ || !stockKerf_ || !canvas_) return;
    const double kerf = wb::kerfFromCombo(stockKerf_, unit_);
    std::vector<int> rows;
    const std::vector<wb::CutItem> items = pieces(&rows);
    const std::vector<wb::StockOption> options = stockOptions();
    const wb::CutPlan plan =
        options.empty() ? wb::CutPlan{} : wb::packStockOptions(items, options, kerf);
    updateRowColors(rows);
    updateOptionStats(plan);
    syncPresetCombo();
    {
        // Fit the option table to its rows up to a scrollable four.
        const int rowHeight = std::max(24, optionTable_->verticalHeader()->defaultSectionSize());
        const int headerHeight =
            std::max(22, optionTable_->horizontalHeader()->sizeHint().height());
        const int visibleRows = std::clamp(optionTable_->rowCount(), 1, 4);
        optionTable_->setFixedHeight(
            std::clamp(headerHeight + visibleRows * rowHeight + 4, 64, 190));
    }

    canvas_->setPlanData(plan, items, unit_, !options.empty());

    if (summary_) {
        if (items.empty()) {
            summary_->setText(tr("Type a piece, or use the board parts from the project."));
        } else if (options.empty()) {
            summary_->setText(tr("Add a stock option to plan the cuts."));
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
            const std::vector<wb::StockPurchase> purchases = plan.purchases();
            QStringList labels;
            for (const wb::StockPurchase& purchase : purchases) {
                const QString label = materialLabel(
                    QString::fromStdString(purchase.stockName), purchase.length, unit_);
                labels.append(purchases.size() > 1
                                  ? QStringLiteral("%1 ×%2").arg(label).arg(purchase.count)
                                  : label);
            }
            lines.append(tr("Need %n more board(s): %1", nullptr, plan.extraCount())
                             .arg(labels.join(QStringLiteral(", "))));
            for (int board = 0; board < plan.boardCount; ++board) {
                if (plan.boardInStock(board)) continue;
                const QString material = materialLabel(
                    QString::fromStdString(plan.boardStockName(board)), plan.boardLength(board),
                    unit_);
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
    if (!optionTable_ || !stockKerf_)
        return fail("Add a stock option with a positive length before exporting.");
    const std::vector<wb::CutItem> items = pieces();
    if (items.empty()) return fail("Add a piece before exporting a report.");
    const std::vector<wb::StockOption> options = stockOptions();
    bool anyStock = false;
    for (const wb::StockOption& option : options)
        if (option.length > 0.0) anyStock = true;
    if (!anyStock)
        return fail("Add a stock option with a positive length before exporting.");
    const double kerf = wb::kerfFromCombo(stockKerf_, unit_);
    const wb::CutPlan plan = wb::packStockOptions(items, options, kerf);
    const auto qLength = [this](double metres) {
        return QString::fromStdString(wb::formatLength(metres, unit_));
    };

    QStringList lines;
    lines.append(QStringLiteral("Cutting stock plan"));
    const wb::StockOption& first = options.front();
    lines.append(QStringLiteral("Stock,%1")
                     .arg(csvField(materialLabel(QString::fromStdString(first.name),
                                                first.length, unit_))));
    lines.append(QStringLiteral("Stock length,%1").arg(csvField(qLength(first.length))));
    const QString section = sectionLabel(first.width, first.thickness, unit_);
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
    lines.append(QStringLiteral("Stock options"));
    lines.append(QStringLiteral("Name,Length,Width,Thickness,On hand,Used,In stock,To buy"));
    for (int option = 0; option < static_cast<int>(options.size()); ++option) {
        const wb::StockOption& entry = options[static_cast<std::size_t>(option)];
        int used = 0;
        int inStock = 0;
        for (const wb::CutBoard& board : plan.boards) {
            if (board.option != option) continue;
            ++used;
            if (board.inStock) ++inStock;
        }
        lines.append(
            QStringList{csvField(QString::fromStdString(entry.name)),
                        csvField(qLength(entry.length)),
                        entry.width > 0.0 ? csvField(qLength(entry.width)) : QString(),
                        entry.thickness > 0.0 ? csvField(qLength(entry.thickness)) : QString(),
                        QString::number(entry.available), QString::number(used),
                        QString::number(inStock), QString::number(used - inStock)}
                .join(QLatin1Char(',')));
    }
    lines.append(QString());
    lines.append(QStringLiteral("Boards"));
    lines.append(QStringLiteral("Board,Stock,Status,Length,Width,Thickness,Offcut"));
    for (int board = 0; board < plan.boardCount; ++board) {
        const wb::CutBoard& entry = plan.boards[static_cast<std::size_t>(board)];
        lines.append(
            QStringList{QString::number(board + 1), csvField(QString::fromStdString(entry.stockName)),
                        plan.boardInStock(board) ? QStringLiteral("In stock")
                                                 : QStringLiteral("To buy"),
                        csvField(qLength(entry.length)),
                        entry.width > 0.0 ? csvField(qLength(entry.width)) : QString(),
                        entry.thickness > 0.0 ? csvField(qLength(entry.thickness)) : QString(),
                        csvField(qLength(plan.boardOffcut(board)))}
                .join(QLatin1Char(',')));
    }
    lines.append(QString());
    lines.append(QStringLiteral(
        "Board,Stock,Status,Part,Start,Length,Width offset,Thickness offset,Piece width,Piece thickness"));
    for (const wb::CutPlacement& placement : plan.placements) {
        if (placement.item < 0 || placement.item >= static_cast<int>(items.size())) continue;
        const wb::CutItem& item = items[static_cast<std::size_t>(placement.item)];
        const wb::CutBoard& board = plan.boards[static_cast<std::size_t>(placement.board)];
        lines.append(
            QStringList{QString::number(placement.board + 1),
                        csvField(QString::fromStdString(board.stockName)),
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
    const std::vector<wb::StockPurchase> purchases = plan.purchases();
    if (!purchases.empty()) {
        lines.append(QString());
        lines.append(QStringLiteral("Purchase recommendations"));
        lines.append(QStringLiteral("Stock,Length,Width,Thickness,Quantity"));
        for (const wb::StockPurchase& purchase : purchases) {
            lines.append(
                QStringList{csvField(QString::fromStdString(purchase.stockName)),
                            csvField(qLength(purchase.length)),
                            purchase.width > 0.0 ? csvField(qLength(purchase.width)) : QString(),
                            purchase.thickness > 0.0 ? csvField(qLength(purchase.thickness))
                                                     : QString(),
                            QString::number(purchase.count)}
                    .join(QLatin1Char(',')));
        }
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
    if (!optionTable_ || !stockKerf_)
        return fail("Add a stock option with a positive length before exporting.");
    const std::vector<wb::CutItem> items = pieces();
    if (items.empty()) return fail("Add a piece before exporting a layout.");
    const std::vector<wb::StockOption> options = stockOptions();
    const double kerf = wb::kerfFromCombo(stockKerf_, unit_);
    const wb::CutPlan plan = wb::packStockOptions(items, options, kerf);
    return writeStockPlanPdf(plan, items, options, kerf, unit_, projectName_, path, error);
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
    const QString path = chooseExportPath(this, QStringLiteral("export/stockFolder"),
                                          tr("Export Stock Layout PDF"), defaultLayoutFileName(),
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
    const QString path = chooseExportPath(this, QStringLiteral("export/stockFolder"),
                                          tr("Export Cutting Plan Report"), defaultReportFileName(),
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
