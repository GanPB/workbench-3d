#pragma once

#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QMarginsF>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QRectF>
#include <QString>
#include <QTransform>

#include <vector>

namespace wb::ui::pdf {

struct Metric {
    QString label;
    QString value;
};

inline QColor ink() { return QColor(25, 34, 49); }
inline QColor muted() { return QColor(93, 106, 123); }
inline QColor rule() { return QColor(218, 225, 234); }
inline QColor accent() { return QColor(45, 101, 176); }
inline QColor panel() { return QColor(246, 249, 253); }
inline QColor rowAlternate() { return QColor(249, 251, 254); }

inline void drawHeader(QPainter& painter, double pageWidth, const QString& title,
                       const QString& reportType, const QString& details)
{
    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(accent());
    painter.drawRoundedRect(QRectF(36.0, 19.0, 24.0, 3.0), 1.5, 1.5);

    QFont brand = painter.font();
    brand.setPixelSize(8);
    brand.setBold(true);
    brand.setLetterSpacing(QFont::AbsoluteSpacing, 1.1);
    painter.setFont(brand);
    painter.setPen(accent());
    painter.drawText(QRectF(67.0, 14.0, pageWidth - 103.0, 14.0),
                     Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("WORKBENCH 3D"));
    painter.setPen(muted());
    painter.drawText(QRectF(36.0, 27.0, pageWidth - 72.0, 13.0),
                     Qt::AlignRight | Qt::AlignVCenter, reportType.toUpper());

    QFont heading = painter.font();
    heading.setPixelSize(19);
    heading.setBold(true);
    heading.setLetterSpacing(QFont::AbsoluteSpacing, 0.0);
    painter.setFont(heading);
    painter.setPen(ink());
    const QFontMetricsF headingMetrics(heading);
    const QString fittedTitle = headingMetrics.elidedText(title, Qt::ElideRight, pageWidth - 72.0);
    painter.drawText(QRectF(36.0, 37.0, pageWidth - 72.0, 25.0),
                     Qt::AlignLeft | Qt::AlignVCenter, fittedTitle);

    QFont metadata = painter.font();
    metadata.setPixelSize(9);
    metadata.setBold(false);
    painter.setFont(metadata);
    painter.setPen(muted());
    const QFontMetricsF metrics(metadata);
    const QString fitted = metrics.elidedText(details, Qt::ElideRight, pageWidth - 80.0);
    painter.drawText(QRectF(36.0, 65.0, pageWidth - 72.0, 14.0),
                     Qt::AlignLeft | Qt::AlignVCenter, fitted);

    painter.setPen(QPen(rule(), 0.8));
    painter.drawLine(QPointF(36.0, 86.0), QPointF(pageWidth - 36.0, 86.0));
    painter.restore();
}

inline void drawMetrics(QPainter& painter, double pageWidth, double top,
                        const std::vector<Metric>& metrics)
{
    if (metrics.empty()) return;
    painter.save();
    const double gap = 8.0;
    const double left = 36.0;
    const double usable = pageWidth - 72.0 - gap * static_cast<double>(metrics.size() - 1);
    const double cardWidth = usable / static_cast<double>(metrics.size());
    const double cardHeight = 46.0;
    for (std::size_t index = 0; index < metrics.size(); ++index) {
        const QRectF card(left + static_cast<double>(index) * (cardWidth + gap), top,
                          cardWidth, cardHeight);
        painter.setPen(QPen(rule(), 0.6));
        painter.setBrush(panel());
        painter.drawRoundedRect(card, 4.0, 4.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(accent());
        painter.drawRoundedRect(QRectF(card.left(), card.top() + 7.0, 2.5, cardHeight - 14.0),
                                1.2, 1.2);

        QFont label = painter.font();
        label.setPixelSize(8);
        label.setBold(true);
        painter.setFont(label);
        painter.setPen(muted());
        painter.drawText(QRectF(card.left() + 12.0, card.top() + 7.0, card.width() - 18.0, 12.0),
                         Qt::AlignLeft | Qt::AlignVCenter, metrics[index].label.toUpper());

        QFont value = painter.font();
        value.setPixelSize(13);
        value.setBold(true);
        painter.setFont(value);
        painter.setPen(ink());
        const QFontMetricsF valueMetrics(value);
        const QString fitted = valueMetrics.elidedText(metrics[index].value, Qt::ElideRight,
                                                        card.width() - 18.0);
        painter.drawText(QRectF(card.left() + 12.0, card.top() + 21.0, card.width() - 18.0, 18.0),
                         Qt::AlignLeft | Qt::AlignVCenter, fitted);
    }
    painter.restore();
}

inline void drawFooter(QPainter& painter, double pageWidth, double pageHeight,
                       const QString& title, int pageNumber, int totalPages)
{
    painter.save();
    painter.setPen(QPen(rule(), 0.8));
    painter.drawLine(QPointF(36.0, pageHeight - 28.0),
                     QPointF(pageWidth - 36.0, pageHeight - 28.0));
    QFont font = painter.font();
    font.setPixelSize(8);
    font.setBold(false);
    painter.setFont(font);
    painter.setPen(muted());
    painter.drawText(QRectF(36.0, pageHeight - 24.0, pageWidth - 72.0, 12.0),
                     Qt::AlignLeft | Qt::AlignVCenter, title);
    painter.drawText(QRectF(36.0, pageHeight - 24.0, pageWidth - 72.0, 12.0),
                     Qt::AlignRight | Qt::AlignVCenter,
                     QStringLiteral("%1 / %2").arg(pageNumber).arg(totalPages));
    painter.restore();
}

/// The shared page scaffold for the layout report PDFs: an A4 PDF writer at
/// 300 dpi with no margins, the painter scaled to a 72 dpi page space, the
/// white page fill, and the header and footer drawn in the same style. The
/// sheet and stock reports used to copy all of this.
struct ReportPage {
    QPdfWriter writer;
    QPainter painter;
    double pageWidth = 595.0;
    double pageHeight = 842.0;
    double scaleX = 1.0;
    double scaleY = 1.0;

    ReportPage(const QString& path, const QString& title, bool portrait)
        : writer(path),
          pageWidth(portrait ? 595.0 : 842.0),
          pageHeight(portrait ? 842.0 : 595.0)
    {
        writer.setPageSize(QPageSize(QPageSize::A4));
        writer.setPageOrientation(portrait ? QPageLayout::Portrait : QPageLayout::Landscape);
        writer.setResolution(300);
        writer.setPageMargins(QMarginsF(0.0, 0.0, 0.0, 0.0));
        writer.setTitle(title);
        writer.setCreator(QStringLiteral("Workbench 3D"));
    }

    /// Starts the painter and computes the page-space scale.
    bool begin()
    {
        if (!painter.begin(&writer)) return false;
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::TextAntialiasing, true);
        scaleX = writer.width() / pageWidth;
        scaleY = writer.height() / pageHeight;
        return true;
    }

    /// Starts page `pageIndex` (0 based): white fill and the report header.
    bool beginPage(int pageIndex, const QString& title, const QString& reportType,
                   const QString& details)
    {
        if (pageIndex > 0 && !writer.newPage()) return false;
        painter.setWorldTransform(QTransform::fromScale(scaleX, scaleY));
        painter.fillRect(QRectF(0.0, 0.0, pageWidth, pageHeight), Qt::white);
        drawHeader(painter, pageWidth, title, reportType, details);
        return true;
    }

    void drawFooter(int pageIndex, const QString& title, int totalPages)
    {
        wb::ui::pdf::drawFooter(painter, pageWidth, pageHeight, title, pageIndex + 1, totalPages);
    }
};

}  // namespace wb::ui::pdf
