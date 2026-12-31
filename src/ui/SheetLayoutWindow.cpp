#include "SheetLayoutWindow.h"

#include "ui/AppStyle.h"
#include "ui/Kerf.h"
#include "ui/PartsDocument.h"

#include <QAbstractItemView>
#include <QButtonGroup>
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
#include <QMouseEvent>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions_3_3_Core>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QPushButton>
#include <QResizeEvent>
#include <QSettings>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QStringList>
#include <QSurfaceFormat>
#include <QTableWidget>
#include <QTransform>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

#include "model/camera.h"
#include "model/document.h"
#include "model/document_render.h"
#include "model/nesting.h"
#include "model/parts.h"
#include "render/MeshRenderer.h"
#include "units/units.h"

namespace {

QColor mixColor(const QColor& a, const QColor& b, double t)
{
    return QColor::fromRgbF(static_cast<float>(a.redF() + (b.redF() - a.redF()) * t),
                            static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * t),
                            static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * t));
}

/// The sheet's own fill in the flat view: pale on a light theme, and clearly
/// above the dark surface on a dark one, where the disabled colour vanished.
QColor sheetFillColor()
{
    const UiColors& colors = uiColors();
    if (appTheme() == Theme::Dark) return mixColor(colors.surface, colors.ink, 0.13);
    return QColor(238, 242, 248);
}

QColor sheetOutlineColor()
{
    const UiColors& colors = uiColors();
    if (appTheme() == Theme::Dark) return mixColor(colors.surface, colors.ink, 0.42);
    return colors.border;
}

/// The sheet's colour in the 3D view. The mesh renderer shades faces down to
/// about 60 %, so the base has to stay well clear of the backdrop.
QColor sheet3DColor()
{
    if (appTheme() == Theme::Dark) return QColor(150, 159, 176);
    return QColor(228, 233, 241);
}

/// A distinct colour for the piece row at `index`: the hue steps by the golden
/// ratio, so neighbouring rows land far apart on the wheel.
QColor pieceColor(int index, bool print = false)
{
    const int i = std::max(0, index);
    double hue = std::fmod(0.07 + static_cast<double>(i) * 0.6180339887498949, 1.0);
    if (hue < 0.0) hue += 1.0;
    const bool dark = !print && appTheme() == Theme::Dark;
    // Muted rather than vivid: the hues stay far apart, but the pieces read
    // as coloured wood/paper tones and do not glare on either theme.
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

std::vector<double> presetSizes(std::initializer_list<double> millimetres)
{
    std::vector<double> sizes;
    for (double mm : millimetres) sizes.push_back(mm * wb::kMetersPerMillimeter);
    return sizes;
}

/// The common sheet thicknesses, in metres.
std::vector<double> thicknessPresets()
{
    return presetSizes({3.0, 6.0, 9.0, 12.0, 15.0, 18.0, 21.0, 25.0, 30.0});
}

/// A size printed in the thickness combobox, without the unit: the unit sits
/// in a label beside the field so typing is not blocked by a suffix.
QString presetText(double metres, wb::Unit unit)
{
    return QString::fromStdString(wb::formatNumber(metres, unit));
}

/// Reads the chosen or typed thickness in a preset combobox, in metres.
double comboMetres(const QComboBox* combo, wb::Unit unit)
{
    if (!combo) return 0.0;
    const QString text = combo->currentText().trimmed();
    const int index = combo->currentIndex();
    if (index >= 0 && combo->itemText(index).trimmed() == text) {
        bool ok = false;
        const double stored = combo->itemData(index).toDouble(&ok);
        if (ok && stored > 0.0) return stored;
    }
    double metres = 0.0;
    if (wb::parseLength(text.toStdString(), unit, false, &metres, false)) return metres;
    const QVariant data = combo->currentData();
    if (data.isValid()) {
        bool ok = false;
        const double stored = data.toDouble(&ok);
        if (ok && stored > 0.0) return stored;
    }
    return 0.0;
}

void fillPresetCombo(QComboBox* combo, const std::vector<double>& metresList, double current,
                     wb::Unit unit)
{
    if (!combo) return;
    const QSignalBlocker block(combo);
    combo->clear();
    int matching = -1;
    for (double metres : metresList) {
        combo->addItem(presetText(metres, unit), metres);
        if (matching < 0 && std::fabs(metres - current) < 1e-6)
            matching = combo->count() - 1;
    }
    if (matching >= 0) {
        combo->setCurrentIndex(matching);
    } else if (combo->isEditable()) {
        combo->setCurrentIndex(-1);
        combo->setEditText(presetText(current, unit));
    } else {
        combo->setCurrentIndex(0);
    }
}

}  // namespace

/// The drawing area of the sheet layout window: the chosen sheet to scale,
/// with each placed piece as a labelled rectangle in its row's colour. The
/// unused sheet area (the waste) stays in the sheet's own pale colour.
/// Draws one sheet of the layout in `area`, the same way for the window's 2D
/// canvas and for the PDF export. `print` uses fixed light colours and no theme
/// backdrop, so the page stays readable on white paper.
void drawSheetLayout(QPainter& painter, const QRectF& area, const wb::SheetLayout& layout,
                     int sheet, double sheetWidth, double sheetLength,
                     const std::vector<wb::SheetItem>& items, wb::Unit unit, bool print)
{
    painter.setRenderHint(QPainter::Antialiasing, true);
    const UiColors& colors = uiColors();
    const QColor muted = print ? QColor(90, 98, 112) : colors.muted;
    const QColor sheetFill = print ? QColor(238, 242, 248) : sheetFillColor();
    const QColor sheetOutline = print ? QColor(120, 130, 145) : sheetOutlineColor();

    const QRectF fitArea = print ? area : area.adjusted(24.0, 24.0, -24.0, -24.0);
    if (fitArea.width() < 40.0 || fitArea.height() < 40.0) return;

    QFont font = painter.font();
    font.setPixelSize(print ? 11 : 12);
    painter.setFont(font);

    if (items.empty()) {
        painter.setPen(muted);
        painter.drawText(fitArea, Qt::AlignCenter | Qt::TextWordWrap,
                         QCoreApplication::translate("SheetLayoutWindow",
                                                     "Add a piece to see the layout here."));
        return;
    }
    if (layout.sheetCount == 0) {
        painter.setPen(muted);
        painter.drawText(fitArea, Qt::AlignCenter | Qt::TextWordWrap,
                         QCoreApplication::translate("SheetLayoutWindow",
                                                     "Nothing fits on this sheet."));
        return;
    }
    if (!(sheetWidth > 0.0) || !(sheetLength > 0.0)) return;

    // Fit the sheet in the area with room for the width label above it and
    // the length label along its right side.
    const double topMargin = 18.0;
    const double sideMargin = 22.0;
    const double fitWidth = std::max(10.0, fitArea.width() - sideMargin);
    const double fitHeight = std::max(10.0, fitArea.height() - topMargin);
    const double scale = std::min(fitWidth / sheetWidth, fitHeight / sheetLength);
    const double sheetW = sheetWidth * scale;
    const double sheetH = sheetLength * scale;
    const double left = fitArea.x() + (fitWidth - sheetW) * 0.5;
    const double top = fitArea.y() + topMargin + (fitHeight - sheetH) * 0.5;
    const QRectF sheetRect(left, top, sheetW, sheetH);

    // The pale sheet is the waste; placed pieces cover their share of it.
    painter.setPen(QPen(sheetOutline, 1.6));
    painter.setBrush(sheetFill);
    painter.drawRect(sheetRect);

    painter.save();
    painter.setClipRect(sheetRect);
    for (const wb::SheetPlacement& placement : layout.placements) {
        if (placement.sheet != sheet) continue;
        if (placement.item < 0 || placement.item >= static_cast<int>(items.size())) continue;
        const wb::SheetItem& item = items[static_cast<std::size_t>(placement.item)];
        // X runs across the sheet width, Y down the sheet length; the
        // placement's width is its extent along X in either orientation.
        const QRectF pieceRect(left + placement.x * scale, top + placement.y * scale,
                               placement.width * scale, placement.length * scale);
        const QColor fill = pieceColor(placement.item, print);
        painter.setPen(QPen(fill.darker(150), 1.3));
        painter.setBrush(fill);
        painter.drawRoundedRect(pieceRect.adjusted(0.5, 0.5, -0.5, -0.5), 2.0, 2.0);
        if (pieceRect.width() > 30.0 && pieceRect.height() > 16.0) {
            QFont labelFont = painter.font();
            labelFont.setPixelSize(10);
            painter.setFont(labelFont);
            painter.setPen(textOn(fill));
            const QFontMetricsF metrics(labelFont);
            const QString name = metrics.elidedText(
                QStringLiteral("#%1 %2")
                    .arg(placement.item + 1)
                    .arg(QString::fromStdString(item.name)),
                Qt::ElideRight, pieceRect.width() - 6.0);
            painter.drawText(pieceRect, Qt::AlignCenter, name);
            painter.setFont(font);
        }
    }
    painter.restore();

    painter.setPen(QPen(sheetOutline, 1.6));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(sheetRect);

    QFont smallFont = painter.font();
    smallFont.setPixelSize(print ? 9 : 10);
    painter.setFont(smallFont);
    painter.setPen(muted);
    painter.drawText(QRectF(left, top - 17.0, sheetW, 14.0), Qt::AlignHCenter | Qt::AlignBottom,
                     QString::fromStdString(wb::formatLength(sheetWidth, unit)));
    // The length runs down the long side, so its value sits beside that
    // side, turned to read bottom to top.
    painter.save();
    painter.translate(left + sheetW + 14.0, top + sheetH * 0.5);
    painter.rotate(-90.0);
    painter.drawText(QRectF(-sheetH * 0.5, -7.0, sheetH, 14.0), Qt::AlignCenter,
                     QString::fromStdString(wb::formatLength(sheetLength, unit)));
    painter.restore();
}

class SheetCanvas : public QWidget {
public:
    explicit SheetCanvas(QWidget* parent = nullptr) : QWidget(parent)
    {
        setObjectName(QStringLiteral("sheetCanvas"));
        setMinimumSize(320, 240);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    void setLayoutData(const wb::SheetLayout& layout, int sheet, double sheetWidth,
                       double sheetLength, const std::vector<wb::SheetItem>& items,
                       wb::Unit unit)
    {
        layout_ = layout;
        sheet_ = sheet;
        sheetWidth_ = sheetWidth;
        sheetLength_ = sheetLength;
        items_ = items;
        unit_ = unit;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), uiColors().surface);
        drawSheetLayout(painter, QRectF(rect()), layout_, sheet_, sheetWidth_, sheetLength_,
                        items_, unit_, false);
    }

private:
    wb::SheetLayout layout_;
    int sheet_ = 0;
    double sheetWidth_ = 0.0;
    double sheetLength_ = 0.0;
    std::vector<wb::SheetItem> items_;
    wb::Unit unit_ = wb::Unit::Millimeter;
};

/// The 3D drawing area: the chosen sheet as a thin board with each placed
/// piece as a flat box on it, drawn offscreen by the viewport's mesh renderer
/// through the turntable camera. Drag orbits, the wheel zooms, a double-click
/// returns to the default three-quarter view.
class SheetView3D : public QWidget {
public:
    explicit SheetView3D(QWidget* parent = nullptr) : QWidget(parent)
    {
        setObjectName(QStringLiteral("sheetView3D"));
        setMinimumSize(320, 240);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    }

    ~SheetView3D() override
    {
        if (ready_ && context_.makeCurrent(&surface_)) {
            renderer_.destroy(&gl_);
            context_.doneCurrent();
        }
    }

    /// Shows one sheet of the layout: its board and the pieces packed on it.
    void setScene(const wb::SheetLayout& layout, int sheet, double sheetWidth,
                  double sheetLength, double thickness, const std::vector<wb::SheetItem>& items)
    {
        if (sameScene(layout, sheet, sheetWidth, sheetLength, thickness)) return;
        layout_ = layout;
        sheet_ = sheet;
        items_ = items;
        sheetWidth_ = sheetWidth;
        sheetLength_ = sheetLength;
        thickness_ = std::max(thickness, 1e-4);
        sceneValid_ = true;
        imageDirty_ = true;

        meshBase_ = wb::RenderMesh{};
        boxes_.clear();
        if (!items_.empty() && layout_.sheetCount > 0) {
            // Build the scene as a scratch document so the mesh comes from the
            // same renderer the viewport and the parts PDF use, then colour it
            // from the theme at draw time.
            wb::Document scene;
            std::vector<wb::Document::BoardSpec> boards;
            wb::Document::BoardSpec sheetBoard;
            sheetBoard.origin = wb::Vec3(0.0, 0.0, 0.0);
            sheetBoard.length = sheetWidth_;
            sheetBoard.width = sheetLength_;
            sheetBoard.thickness = thickness_;
            sheetBoard.name = "Sheet";
            boards.push_back(sheetBoard);
            for (const wb::SheetPlacement& placement : layout_.placements) {
                if (placement.sheet != sheet_) continue;
                if (placement.item < 0 ||
                    placement.item >= static_cast<int>(items_.size()))
                    continue;
                wb::Document::BoardSpec piece;
                // A tiny lift keeps the scratch box clear of the sheet's top
                // face, so each piece builds as its own six-face box.
                piece.origin = wb::Vec3(placement.x, placement.y, thickness_ + 1e-5);
                piece.length = placement.width;
                piece.width = placement.length;
                piece.thickness = thickness_;
                piece.name = items_[static_cast<std::size_t>(placement.item)].name;
                boards.push_back(piece);
                // The piece's footprint, used to give its triangles the colour
                // of its row (piece boxes never overlap).
                boxes_.push_back(PieceBox{placement.x, placement.y,
                                          placement.x + placement.width,
                                          placement.y + placement.length, placement.item});
            }
            scene.addBoards(boards);
            meshBase_ = wb::renderDocument(scene);
        }
        low_ = wb::Vec3(0.0, 0.0, 0.0);
        high_ = wb::Vec3(sheetWidth_, sheetLength_, 2.0 * thickness_);
        centre_ = 0.5 * (glm::dvec3(low_) + glm::dvec3(high_));
        radius_ = std::max(0.5 * glm::length(glm::dvec3(high_) - glm::dvec3(low_)), 1e-3);
        resetCamera();
        update();
    }

    /// Redraw after a theme change, because the colours come from the palette.
    void themeChanged()
    {
        imageDirty_ = true;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        const UiColors& colors = uiColors();
        painter.fillRect(rect(), colors.surface);
        QFont font = painter.font();
        font.setPixelSize(12);
        painter.setFont(font);

        if (items_.empty()) {
            painter.setPen(colors.muted);
            painter.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
                             QCoreApplication::translate(
                                 "SheetLayoutWindow",
                                 "Add a piece to see the layout here."));
            return;
        }
        if (layout_.sheetCount == 0 || meshBase_.empty()) {
            painter.setPen(colors.muted);
            painter.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
                             QCoreApplication::translate("SheetLayoutWindow",
                                                         "Nothing fits on this sheet."));
            return;
        }
        const QImage image = renderedImage();
        if (image.isNull()) {
            painter.setPen(colors.muted);
            painter.drawText(rect(), Qt::AlignCenter | Qt::TextWordWrap,
                             QCoreApplication::translate("SheetLayoutWindow",
                                                         "The 3D view needs OpenGL."));
            return;
        }
        painter.drawImage(rect(), image);
        QFont hintFont = painter.font();
        hintFont.setPixelSize(10);
        painter.setFont(hintFont);
        painter.setPen(colors.muted);
        painter.drawText(QRectF(12.0, height() - 24.0, width() - 24.0, 16.0),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QCoreApplication::translate(
                             "SheetLayoutWindow",
                             "Drag to orbit · Wheel to zoom · Double-click to reset."));
    }

    void resizeEvent(QResizeEvent*) override { imageDirty_ = true; }

    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton) {
            dragging_ = true;
            lastPos_ = event->position();
            setCursor(Qt::ClosedHandCursor);
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (!dragging_) {
            QWidget::mouseMoveEvent(event);
            return;
        }
        const QPointF pos = event->position();
        const QPointF delta = pos - lastPos_;
        lastPos_ = pos;
        camera_.orbit(delta.x(), delta.y());
        imageDirty_ = true;
        update();
        event->accept();
    }

    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton && dragging_) {
            dragging_ = false;
            unsetCursor();
            event->accept();
            return;
        }
        QWidget::mouseReleaseEvent(event);
    }

    void mouseDoubleClickEvent(QMouseEvent* event) override
    {
        if (event->button() == Qt::LeftButton) {
            resetCamera();
            event->accept();
            return;
        }
        QWidget::mouseDoubleClickEvent(event);
    }

    void wheelEvent(QWheelEvent* event) override
    {
        const double steps = static_cast<double>(event->angleDelta().y()) / 120.0;
        if (steps != 0.0) {
            const QPointF pos = event->position();
            camera_.zoom(steps, glm::dvec2(pos.x(), pos.y()));
            imageDirty_ = true;
            update();
        }
        event->accept();
    }

private:
    static constexpr double kDegreesToRadians = 3.14159265358979323846 / 180.0;

    bool sameScene(const wb::SheetLayout& layout, int sheet, double sheetWidth,
                   double sheetLength, double thickness) const
    {
        if (!sceneValid_ || sheet != sheet_ || sheetWidth != sheetWidth_ ||
            sheetLength != sheetLength_ || thickness != thickness_)
            return false;
        if (layout.sheetCount != layout_.sheetCount) return false;
        if (layout.placements.size() != layout_.placements.size()) return false;
        for (std::size_t i = 0; i < layout_.placements.size(); ++i) {
            const wb::SheetPlacement& a = layout.placements[i];
            const wb::SheetPlacement& b = layout_.placements[i];
            if (a.sheet != b.sheet || a.item != b.item || a.x != b.x || a.y != b.y ||
                a.width != b.width || a.length != b.length)
                return false;
        }
        return true;
    }

    void resetCamera()
    {
        CameraView view = camera_.view();
        view.yaw = -45.0 * kDegreesToRadians;
        view.pitch = 30.0 * kDegreesToRadians;
        view.orthographic = false;
        camera_.setView(view);
        camera_.focus(centre_, radius_);
        imageDirty_ = true;
        update();
    }

    bool ensureContext()
    {
        if (ready_) return true;
        if (tried_) return false;
        tried_ = true;
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGL);
        format.setVersion(3, 3);
        format.setProfile(QSurfaceFormat::CoreProfile);
        format.setDepthBufferSize(24);

        surface_.setFormat(format);
        surface_.create();
        if (!surface_.isValid()) return false;

        context_.setFormat(format);
        if (!context_.create() || !context_.makeCurrent(&surface_)) return false;
        if (!gl_.initializeOpenGLFunctions()) {
            context_.doneCurrent();
            return false;
        }
        if (!renderer_.initialize(&gl_)) {
            context_.doneCurrent();
            return false;
        }
        // The offscreen context is current only while a render runs, so the
        // main viewport is never left with it.
        context_.doneCurrent();
        ready_ = true;
        return true;
    }

    /// Copies the base mesh and paints each triangle from the theme: the sheet
    /// pale, and each piece row in its own colour, as in the flat view.
    void applyThemeColors()
    {
        mesh_ = meshBase_;
        const int triangles = mesh_.triangleCount();
        mesh_.triangleColors.resize(static_cast<std::size_t>(triangles) * 12);
        const QColor sheet = sheet3DColor();
        std::vector<std::array<float, 3>> rowColors;
        for (int row = 0; row < static_cast<int>(items_.size()); ++row) {
            const QColor c = pieceColor(row);
            rowColors.push_back({static_cast<float>(c.redF()), static_cast<float>(c.greenF()),
                                 static_cast<float>(c.blueF())});
        }
        const double eps = 1e-6;
        for (int triangle = 0; triangle < triangles; ++triangle) {
            // The triangle's centre tells which piece box it belongs to; a
            // triangle outside every piece is the sheet board.
            double cx = 0.0;
            double cy = 0.0;
            double cz = 0.0;
            const std::size_t base = static_cast<std::size_t>(triangle) * 9;
            if (base + 8 < meshBase_.trianglePositions.size()) {
                for (int vertex = 0; vertex < 3; ++vertex) {
                    cx += meshBase_.trianglePositions[base + vertex * 3 + 0];
                    cy += meshBase_.trianglePositions[base + vertex * 3 + 1];
                    cz += meshBase_.trianglePositions[base + vertex * 3 + 2];
                }
                cx /= 3.0;
                cy /= 3.0;
                cz /= 3.0;
            }
            int item = -1;
            if (cz >= thickness_ - eps) {
                for (const PieceBox& box : boxes_) {
                    if (cx >= box.x0 - eps && cx <= box.x1 + eps && cy >= box.y0 - eps &&
                        cy <= box.y1 + eps) {
                        item = box.item;
                        break;
                    }
                }
            }
            float rgb[3] = {static_cast<float>(sheet.redF()),
                            static_cast<float>(sheet.greenF()),
                            static_cast<float>(sheet.blueF())};
            if (item >= 0 && item < static_cast<int>(rowColors.size())) {
                rgb[0] = rowColors[static_cast<std::size_t>(item)][0];
                rgb[1] = rowColors[static_cast<std::size_t>(item)][1];
                rgb[2] = rowColors[static_cast<std::size_t>(item)][2];
            }
            for (int vertex = 0; vertex < 3; ++vertex) {
                const std::size_t at = (static_cast<std::size_t>(triangle) * 3 +
                                        static_cast<std::size_t>(vertex)) *
                                       4;
                mesh_.triangleColors[at] = rgb[0];
                mesh_.triangleColors[at + 1] = rgb[1];
                mesh_.triangleColors[at + 2] = rgb[2];
                mesh_.triangleColors[at + 3] = 1.0f;
            }
        }
    }

    QImage renderedImage()
    {
        if (!imageDirty_ && !image_.isNull()) return image_;
        imageDirty_ = false;
        image_ = QImage();
        if (!ensureContext()) {
            setProperty("rendered", false);
            return image_;
        }
        const qreal dpr = devicePixelRatioF();
        const int pixelWidth = std::max(1, qRound(width() * dpr));
        const int pixelHeight = std::max(1, qRound(height() * dpr));
        if (!context_.makeCurrent(&surface_)) {
            setProperty("rendered", false);
            return image_;
        }
        const struct ReleaseContext {
            QOpenGLContext& context;
            ~ReleaseContext() { context.doneCurrent(); }
        } release{context_};

        QOpenGLFramebufferObjectFormat fboFormat;
        fboFormat.setAttachment(QOpenGLFramebufferObject::CombinedDepthStencil);
        QOpenGLFramebufferObject fbo(pixelWidth, pixelHeight, fboFormat);
        if (!fbo.isValid() || !fbo.bind()) {
            setProperty("rendered", false);
            return image_;
        }

        applyThemeColors();
        const UiColors& colors = uiColors();
        renderer_.setLooseEdgeColor(glm::vec3(static_cast<float>(colors.ink.redF()),
                                              static_cast<float>(colors.ink.greenF()),
                                              static_cast<float>(colors.ink.blueF())));
        renderer_.setMesh(&gl_, mesh_, {}, {}, centre_);
        camera_.setViewport(width(), height());
        gl_.glViewport(0, 0, pixelWidth, pixelHeight);
        gl_.glClearColor(static_cast<float>(colors.surface.redF()),
                         static_cast<float>(colors.surface.greenF()),
                         static_cast<float>(colors.surface.blueF()), 1.0f);
        gl_.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        gl_.glEnable(GL_DEPTH_TEST);
        gl_.glDepthFunc(GL_LEQUAL);
        gl_.glEnable(GL_BLEND);
        gl_.glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                                GL_ONE_MINUS_SRC_ALPHA);
        gl_.glLineWidth(1.0f);
        renderer_.draw(&gl_, camera_.viewProjectionRelative(centre_));
        gl_.glFinish();

        QImage image = fbo.toImage().convertToFormat(QImage::Format_RGB32);
        fbo.release();
        if (image.isNull()) {
            setProperty("rendered", false);
            return image_;
        }
        image.setDevicePixelRatio(dpr);
        image_ = image;
        setProperty("rendered", true);
        return image_;
    }

    QOffscreenSurface surface_;
    QOpenGLContext context_;
    QOpenGLFunctions_3_3_Core gl_;
    MeshRenderer renderer_;
    Camera camera_;
    bool ready_ = false;
    bool tried_ = false;

    wb::SheetLayout layout_;
    std::vector<wb::SheetItem> items_;
    int sheet_ = 0;
    double sheetWidth_ = 0.0;
    double sheetLength_ = 0.0;
    double thickness_ = 0.0;
    bool sceneValid_ = false;
    /// One placed piece on the shown sheet: its footprint and its row index.
    struct PieceBox {
        double x0 = 0.0;
        double y0 = 0.0;
        double x1 = 0.0;
        double y1 = 0.0;
        int item = -1;
    };
    std::vector<PieceBox> boxes_;

    wb::RenderMesh meshBase_;
    wb::RenderMesh mesh_;
    wb::Vec3 low_;
    wb::Vec3 high_;
    glm::dvec3 centre_{0.0};
    double radius_ = 1.0;

    QImage image_;
    bool imageDirty_ = true;
    bool dragging_ = false;
    QPointF lastPos_;
};

namespace {

double parseMetres(const QString& text, wb::Unit unit)
{
    double metres = 0.0;
    if (!wb::parseLength(text.trimmed().toStdString(), unit, false, &metres)) return 0.0;
    return metres;
}

bool writeSheetLayoutPdf(const wb::SheetLayout& layout, const std::vector<wb::SheetItem>& items,
                         double sheetWidth, double sheetLength, double kerf, wb::Unit unit,
                         const QString& projectName, const QString& path, std::string* error)
{
    const auto fail = [error](const char* message) {
        if (error) *error = message;
        return false;
    };
    if (items.empty()) return fail("Add a piece before exporting a layout.");
    if (!(sheetWidth > 0.0) || !(sheetLength > 0.0))
        return fail("The sheet size must be positive.");

    QPdfWriter writer(path);
    const bool portrait = sheetLength > sheetWidth;
    const double pageW = portrait ? 595.0 : 842.0;
    const double pageH = portrait ? 842.0 : 595.0;
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageOrientation(portrait ? QPageLayout::Portrait : QPageLayout::Landscape);
    writer.setResolution(300);
    writer.setPageMargins(QMarginsF(0.0, 0.0, 0.0, 0.0));
    const QString title = projectName.trimmed().isEmpty() ? QStringLiteral("Sheet Layout")
                                                          : projectName.trimmed();
    writer.setTitle(title);
    writer.setCreator(QStringLiteral("Workbench 3D"));

    QPainter painter;
    if (!painter.begin(&writer)) return fail("Could not create the PDF file.");
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    const double scaleX = writer.width() / pageW;
    const double scaleY = writer.height() / pageH;
    const QColor ink(17, 24, 39);
    const QColor muted(90, 98, 112);
    const QColor warning(140, 75, 15);
    const QColor rule(200, 205, 213);
    const int sheets = std::max(1, layout.sheetCount);
    const auto qLength = [unit](double metres) {
        return QString::fromStdString(wb::formatLength(metres, unit));
    };
    const QString heading = projectName.trimmed().isEmpty()
                                ? QStringLiteral("Sheet Layout")
                                : projectName.trimmed() + QStringLiteral(" — Sheet Layout");

    // The first pages are the cut list table, then one page per sheet.
    const double tableTop = 100.0;
    const double headerHeight = 26.0;
    const double rowHeight = 28.0;
    const double footerLineY = pageH - 26.0;
    const int rowsPerPage = std::min(
        15, std::max(1, static_cast<int>((footerLineY - 14.0 - tableTop - headerHeight) / rowHeight)));
    const int rowCount = static_cast<int>(items.size());
    const int tablePages = std::max(1, (rowCount + rowsPerPage - 1) / rowsPerPage);
    const int totalPages = tablePages + sheets;

    QFont headingFont = painter.font();
    headingFont.setPixelSize(15);
    headingFont.setBold(true);
    QFont bodyFont = painter.font();
    bodyFont.setPixelSize(9);
    bodyFont.setBold(false);
    QFont tableFont = painter.font();
    tableFont.setPixelSize(12);
    tableFont.setBold(false);

    const auto beginPage = [&](int pageIndex) -> bool {
        if (pageIndex > 0 && !writer.newPage()) return false;
        painter.setWorldTransform(QTransform::fromScale(scaleX, scaleY));
        painter.fillRect(QRectF(0.0, 0.0, pageW, pageH), Qt::white);
        painter.setFont(headingFont);
        painter.setPen(ink);
        painter.drawText(QRectF(36.0, 20.0, pageW - 72.0, 22.0),
                         Qt::AlignLeft | Qt::AlignVCenter, heading);
        return true;
    };
    const auto drawFooter = [&](int pageIndex) {
        painter.setPen(QPen(rule, 0.8));
        painter.drawLine(QPointF(36.0, pageH - 26.0), QPointF(pageW - 36.0, pageH - 26.0));
        QFont footFont = bodyFont;
        footFont.setPixelSize(8);
        painter.setFont(footFont);
        painter.setPen(muted);
        painter.drawText(QRectF(36.0, pageH - 22.0, pageW - 72.0, 12.0),
                         Qt::AlignLeft | Qt::AlignVCenter, title);
        painter.drawText(QRectF(36.0, pageH - 22.0, pageW - 72.0, 12.0),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QCoreApplication::translate("SheetLayoutWindow", "Page %1 of %2")
                             .arg(pageIndex + 1)
                             .arg(totalPages));
    };

    // Cut list table: one row per piece with its ID, sides, quantity and the
    // sheets it is cut from.
    struct Column {
        double x = 0.0;
        double width = 0.0;
        Qt::Alignment align = Qt::AlignLeft;
        QString label;
    };
    const double tableLeft = 36.0;
    const double tableWidth = pageW - 72.0;
    const double idWidth = 40.0;
    const double lengthWidth = 100.0;
    const double pieceWidth = 100.0;
    const double qtyWidth = 48.0;
    const double sheetsWidth = 130.0;
    const double nameWidth =
        std::max(90.0, tableWidth - idWidth - lengthWidth - pieceWidth - qtyWidth - sheetsWidth);
    Column columns[] = {
        {tableLeft, idWidth, Qt::AlignLeft | Qt::AlignVCenter,
         QCoreApplication::translate("SheetLayoutWindow", "ID")},
        {tableLeft + idWidth, nameWidth, Qt::AlignLeft | Qt::AlignVCenter,
         QCoreApplication::translate("SheetLayoutWindow", "Piece")},
        {tableLeft + idWidth + nameWidth, lengthWidth, Qt::AlignRight | Qt::AlignVCenter,
         QCoreApplication::translate("SheetLayoutWindow", "Length")},
        {tableLeft + idWidth + nameWidth + lengthWidth, pieceWidth,
         Qt::AlignRight | Qt::AlignVCenter,
         QCoreApplication::translate("SheetLayoutWindow", "Width")},
        {tableLeft + idWidth + nameWidth + lengthWidth + pieceWidth, qtyWidth,
         Qt::AlignRight | Qt::AlignVCenter,
         QCoreApplication::translate("SheetLayoutWindow", "Qty")},
        {tableLeft + idWidth + nameWidth + lengthWidth + pieceWidth + qtyWidth, sheetsWidth,
         Qt::AlignLeft | Qt::AlignVCenter,
         QCoreApplication::translate("SheetLayoutWindow", "Sheets")},
    };
    for (int tablePage = 0; tablePage < tablePages; ++tablePage) {
        if (!beginPage(tablePage)) {
            painter.end();
            QFile::remove(path);
            return fail("Could not add a page to the PDF file.");
        }
        QFont sectionFont = bodyFont;
        sectionFont.setPixelSize(12);
        sectionFont.setBold(true);
        painter.setFont(sectionFont);
        painter.setPen(ink);
        painter.drawText(QRectF(36.0, 43.0, pageW - 72.0, 16.0),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         QCoreApplication::translate("SheetLayoutWindow", "Cut list"));
        painter.setFont(bodyFont);
        painter.setPen(muted);
        const QString details =
            QCoreApplication::translate("SheetLayoutWindow", "Sheet: %1 × %2  ·  Kerf %3")
                .arg(qLength(sheetWidth), qLength(sheetLength),
                     formatKerf(kerf, unit));
        painter.drawText(QRectF(36.0, 61.0, pageW - 72.0, 14.0),
                         Qt::AlignLeft | Qt::AlignVCenter, details);
        const QString totals =
            QCoreApplication::translate("SheetLayoutWindow", "%n sheet(s) needed", nullptr,
                                        layout.sheetCount) +
            QStringLiteral("  ·  ") +
            QCoreApplication::translate("SheetLayoutWindow", "Waste: %1 %")
                .arg(QString::number(layout.waste() * 100.0, 'f', 1));
        painter.drawText(QRectF(36.0, 77.0, pageW - 72.0, 14.0),
                         Qt::AlignLeft | Qt::AlignVCenter, totals);

        painter.fillRect(QRectF(tableLeft, tableTop, tableWidth, headerHeight),
                         QColor(238, 242, 248));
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
            const wb::SheetItem& item = items[static_cast<std::size_t>(index)];
            painter.setFont(tableFont);
            const QColor fill = pieceColor(index, true);
            painter.setPen(QPen(fill.darker(150), 0.6));
            painter.setBrush(fill);
            painter.drawRoundedRect(QRectF(columns[0].x + 5.0, y + 7.0, 14.0, 14.0), 2.0, 2.0);
            painter.setPen(ink);
            painter.drawText(QRectF(columns[0].x + 24.0, y, columns[0].width - 24.0, rowHeight),
                             columns[0].align, QString::number(index + 1));
            const QString fitted = metrics.elidedText(QString::fromStdString(item.name),
                                                      Qt::ElideRight, columns[1].width - 8.0);
            painter.drawText(QRectF(columns[1].x + 4.0, y, columns[1].width - 8.0, rowHeight),
                             columns[1].align, fitted);
            const QString values[] = {
                qLength(item.length),
                qLength(item.width),
                QString::number(std::max(1, item.quantity)),
            };
            for (int column = 2; column <= 4; ++column) {
                painter.drawText(QRectF(columns[column].x + 4.0, y,
                                        columns[column].width - 8.0, rowHeight),
                                 columns[column].align, values[column - 2]);
            }
            std::vector<int> itemSheets;
            for (const wb::SheetPlacement& placement : layout.placements) {
                if (placement.item != index) continue;
                if (std::find(itemSheets.begin(), itemSheets.end(), placement.sheet) ==
                    itemSheets.end())
                    itemSheets.push_back(placement.sheet);
            }
            std::sort(itemSheets.begin(), itemSheets.end());
            QString sheetsText;
            if (itemSheets.empty()) {
                painter.setPen(warning);
                sheetsText =
                    QCoreApplication::translate("SheetLayoutWindow", "Not fitting");
            } else {
                painter.setPen(ink);
                QStringList numbers;
                for (int sheet : itemSheets) numbers.append(QString::number(sheet + 1));
                sheetsText = numbers.join(QStringLiteral(", "));
            }
            painter.drawText(QRectF(columns[5].x + 4.0, y, columns[5].width - 8.0, rowHeight),
                             columns[5].align, sheetsText);
            painter.setPen(QPen(rule, 0.6));
            painter.drawLine(QPointF(tableLeft, y + rowHeight),
                             QPointF(tableLeft + tableWidth, y + rowHeight));
            y += rowHeight;
        }
        drawFooter(tablePage);
    }

    for (int sheet = 0; sheet < sheets; ++sheet) {
        const int pageIndex = tablePages + sheet;
        if (!beginPage(pageIndex)) {
            painter.end();
            QFile::remove(path);
            return fail("Could not add a page to the PDF file.");
        }

        painter.setFont(bodyFont);
        painter.setPen(muted);
        const QString details =
            QCoreApplication::translate("SheetLayoutWindow",
                                        "Sheet %1 of %2  ·  %3 × %4  ·  Kerf %5")
                .arg(sheet + 1)
                .arg(sheets)
                .arg(qLength(sheetWidth), qLength(sheetLength),
                     formatKerf(kerf, unit));
        painter.drawText(QRectF(36.0, 43.0, pageW - 72.0, 16.0),
                         Qt::AlignLeft | Qt::AlignVCenter, details);

        const bool hasUnplaced = !layout.unplaced.empty();
        const double bottomReserve = hasUnplaced ? 68.0 : 38.0;
        const QRectF sheetArea(36.0, 66.0, pageW - 72.0, pageH - 66.0 - bottomReserve);
        drawSheetLayout(painter, sheetArea, layout, sheet, sheetWidth, sheetLength, items, unit,
                        true);

        if (hasUnplaced) {
            QStringList names;
            for (const wb::SheetItem& entry : layout.unplaced) {
                const QString label = QStringLiteral("%1 (%2 × %3)")
                                          .arg(QString::fromStdString(entry.name),
                                               qLength(entry.length), qLength(entry.width));
                if (!names.contains(label)) names.append(label);
            }
            QFont smallFont = painter.font();
            smallFont.setPixelSize(8);
            painter.setFont(smallFont);
            painter.setPen(warning);
            const QString notFitting =
                QCoreApplication::translate("SheetLayoutWindow", "Not fitting: %1")
                    .arg(names.join(QStringLiteral("; ")));
            painter.drawText(QRectF(36.0, pageH - bottomReserve + 4.0, pageW - 72.0,
                                    bottomReserve - 32.0),
                             Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, notFitting);
        }
        drawFooter(pageIndex);
    }
    painter.end();
    return true;
}

}  // namespace

void SheetLayoutWindow::applyStyle()
{
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#sheetLayoutWindow { background: @window; }"
        "QLabel#sheetTitle { color: @ink; font-size: 16px; font-weight: 600; }"
        "QLabel#sheetHint, QLabel#sheetStatus, QLabel#sheetSummary { color: @muted; "
        "font-size: 11px; }"
        "QLabel#sheetNotFitting { color: @warning; background: @surface; "
        "border: 1px solid @warning; border-radius: 5px; padding: 6px 8px; "
        "font-size: 13px; font-weight: 600; }"
        "QLabel#sheetSection { color: @ink; font-size: 12px; font-weight: 600; }"
        "QLabel#sheetField { color: @ink; font-size: 12px; }"
        "QLabel#layoutUnit { color: @muted; font-size: 11px; }"
        "QTableWidget { background: @surface; border: 1px solid @border; border-radius: 5px; "
        "color: @ink; font-size: 12px; gridline-color: @softBorder; }"
        "QHeaderView::section { background: @surface; color: @muted; border: none; "
        "font-size: 11px; font-weight: 600; padding: 3px 4px; }"
        "QPushButton { background: @control; border: 1px solid @border; border-radius: 5px; "
        "color: @controlText; padding: 5px 8px; }"
        "QPushButton:hover { background: @hover; }"
        "QPushButton:checked { background: @selected; border-color: @accent; }"
        "QPushButton:disabled { color: @faint; }"
        "QDoubleSpinBox, QComboBox { background: @control; border: 1px solid @border; "
        "border-radius: 5px; color: @controlText; padding: 3px 5px; }")));
}

void SheetLayoutWindow::restyle()
{
    applyStyle();
    // Rebuild the layout so the row swatches take the new theme's colours, then
    // mark both views for a redraw in the new palette.
    if (table_ && sheetWidth_) recompute();
    if (canvas_) canvas_->update();
    if (view3D_) view3D_->themeChanged();
}

void SheetLayoutWindow::setViewMode(ViewMode mode)
{
    viewMode_ = mode;
    if (viewStack_)
        viewStack_->setCurrentWidget(mode == ViewMode::ThreeD
                                         ? static_cast<QWidget*>(view3D_)
                                         : static_cast<QWidget*>(canvas_));
    if (view2DButton_) {
        const QSignalBlocker block(view2DButton_);
        view2DButton_->setChecked(mode == ViewMode::TwoD);
    }
    if (view3DButton_) {
        const QSignalBlocker block(view3DButton_);
        view3DButton_->setChecked(mode == ViewMode::ThreeD);
    }
    if (mode == ViewMode::ThreeD && view3D_) view3D_->themeChanged();
}

SheetLayoutWindow::SheetLayoutWindow(wb::Document* document, QWidget* parent)
    : QWidget(parent), document_(document)
{
    setWindowTitle(tr("Sheet layout"));
    setObjectName(QStringLiteral("sheetLayoutWindow"));
    setAttribute(Qt::WA_StyledBackground, true);
    resize(1040, 700);
    setMinimumSize(760, 520);
    applyStyle();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(10);

    auto* hint = new QLabel(
        tr("Type the pieces you need, or use the board parts from the project. Viewing the "
           "layout does not change the model."),
        this);
    hint->setObjectName(QStringLiteral("sheetHint"));
    hint->setWordWrap(true);
    layout->addWidget(hint);

    const double scale = wb::unitInMeters(unit_);
    const auto makeSpin = [&](const QString& name, double metres, double minimum) {
        auto* spin = new QDoubleSpinBox(this);
        spin->setObjectName(name);
        spin->setKeyboardTracking(false);
        spin->setFocusPolicy(Qt::ClickFocus);
        spin->setDecimals(unit_ == wb::Unit::Millimeter ? 0 : 3);
        spin->setSingleStep(unit_ == wb::Unit::Millimeter ? 10.0 : 0.25);
        spin->setRange(minimum / scale, 100000.0 / scale);
        spin->setValue(metres / scale);
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                [this](double) {
                    if (!updating_) recompute();
                });
        return spin;
    };
    sheetWidth_ = makeSpin(QStringLiteral("sheetWidth"), 1.22, 0.001);
    sheetLength_ = makeSpin(QStringLiteral("sheetLength"), 2.44, 0.001);

    // Thickness and kerf are lists of the common sizes, with typing allowed for
    // any other value the user needs.
    const auto makeCombo = [&](const QString& name, double initial, const std::vector<double>& presets,
                               bool kerf) {
        auto* combo = new QComboBox(this);
        combo->setObjectName(name);
        combo->setEditable(true);
        combo->setInsertPolicy(QComboBox::NoInsert);
        combo->setFocusPolicy(Qt::ClickFocus);
        combo->setMinimumWidth(64);
        if (combo->lineEdit()) {
            combo->lineEdit()->setAlignment(Qt::AlignRight);
            connect(combo->lineEdit(), &QLineEdit::editingFinished, this, [this] {
                if (!updating_) recompute();
            });
        }
        connect(combo, &QComboBox::activated, this, [this](int) {
            if (!updating_) recompute();
        });
        styleComboBoxPopup(combo);
        if (kerf)
            wb::fillKerfCombo(combo, initial, unit_, false);
        else
            fillPresetCombo(combo, presets, initial, unit_);
        return combo;
    };
    sheetThickness_ =
        makeCombo(QStringLiteral("sheetThickness"), 0.018, thicknessPresets(), false);
    sheetThickness_->setToolTip(tr("Common sheet thicknesses. Type another value if you need it."));
    sheetKerf_ =
        makeCombo(QStringLiteral("sheetKerf"), wb::kDefaultKerf, wb::commonKerfPresets(), true);
    sheetKerf_->setToolTip(tr("Common saw kerfs. Type another value if you need it."));

    auto* sheetRow = new QHBoxLayout();
    sheetRow->setSpacing(14);
    const auto addField = [&](const QString& labelText, QWidget* field) {
        auto* group = new QWidget(this);
        auto* groupRow = new QHBoxLayout(group);
        groupRow->setContentsMargins(0, 0, 0, 0);
        groupRow->setSpacing(4);
        auto* label = new QLabel(labelText, group);
        label->setObjectName(QStringLiteral("sheetField"));
        groupRow->addWidget(label);
        groupRow->addWidget(field);
        auto* unitLabel =
            new QLabel(QString::fromLatin1(wb::unitSuffix(unit_)), group);
        unitLabel->setObjectName(QStringLiteral("layoutUnit"));
        unitLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        groupRow->addWidget(unitLabel);
        sheetRow->addWidget(group);
    };
    addField(tr("Width:"), sheetWidth_);
    addField(tr("Length:"), sheetLength_);
    addField(tr("Thickness:"), sheetThickness_);
    addField(tr("Kerf:"), sheetKerf_);
    sheetRow->addStretch(1);
    sheetPickerBox_ = new QWidget(this);
    auto* pickerRow = new QHBoxLayout(sheetPickerBox_);
    pickerRow->setContentsMargins(0, 0, 0, 0);
    pickerRow->setSpacing(6);
    auto* sheetLabel = new QLabel(tr("Sheet:"), sheetPickerBox_);
    sheetLabel->setObjectName(QStringLiteral("sheetField"));
    sheetPicker_ = new QComboBox(sheetPickerBox_);
    sheetPicker_->setObjectName(QStringLiteral("sheetPicker"));
    sheetPicker_->setFocusPolicy(Qt::NoFocus);
    connect(sheetPicker_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int index) {
                if (updating_ || index < 0) return;
                sheetIndex_ = index;
                recompute();
            });
    pickerRow->addWidget(sheetLabel);
    pickerRow->addWidget(sheetPicker_);
    sheetPickerBox_->setVisible(false);
    sheetRow->addWidget(sheetPickerBox_);

    auto* viewGroup = new QButtonGroup(this);
    viewGroup->setExclusive(true);
    view2DButton_ = new QPushButton(tr("2D"), this);
    view2DButton_->setObjectName(QStringLiteral("view2DButton"));
    view2DButton_->setCheckable(true);
    view2DButton_->setChecked(true);
    view2DButton_->setFocusPolicy(Qt::NoFocus);
    view2DButton_->setToolTip(tr("Draw the sheet flat, to scale."));
    view3DButton_ = new QPushButton(tr("3D"), this);
    view3DButton_->setObjectName(QStringLiteral("view3DButton"));
    view3DButton_->setCheckable(true);
    view3DButton_->setFocusPolicy(Qt::NoFocus);
    view3DButton_->setToolTip(
        tr("Draw the chosen sheet and its pieces in 3D. Drag to orbit, wheel to zoom, "
           "double-click to reset."));
    viewGroup->addButton(view2DButton_);
    viewGroup->addButton(view3DButton_);
    sheetRow->addWidget(view2DButton_);
    sheetRow->addWidget(view3DButton_);
    layout->addLayout(sheetRow);

    auto* body = new QHBoxLayout();
    body->setSpacing(12);

    auto* leftWidget = new QWidget(this);
    auto* left = new QVBoxLayout(leftWidget);
    left->setContentsMargins(0, 0, 0, 0);
    left->setSpacing(6);
    auto* piecesLabel = new QLabel(tr("Pieces"), leftWidget);
    piecesLabel->setObjectName(QStringLiteral("sheetSection"));
    left->addWidget(piecesLabel);

    table_ = new QTableWidget(0, 4, leftWidget);
    table_->setObjectName(QStringLiteral("pieceTable"));
    table_->setHorizontalHeaderLabels(
        {tr("Name"), tr("Length"), tr("Width"), tr("Qty")});
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table_->verticalHeader()->setVisible(false);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed |
                            QAbstractItemView::SelectedClicked | QAbstractItemView::AnyKeyPressed);
    connect(table_, &QTableWidget::cellChanged, this, [this](int, int) {
        if (!updating_) recompute();
    });
    left->addWidget(table_, 1);

    auto* buttonsRow = new QHBoxLayout();
    buttonsRow->setSpacing(6);
    auto* addButton = new QPushButton(tr("Add piece"), leftWidget);
    addButton->setObjectName(QStringLiteral("addPieceButton"));
    addButton->setFocusPolicy(Qt::NoFocus);
    auto* removeButton = new QPushButton(tr("Remove"), leftWidget);
    removeButton->setObjectName(QStringLiteral("removePieceButton"));
    removeButton->setFocusPolicy(Qt::NoFocus);
    buttonsRow->addWidget(addButton);
    buttonsRow->addWidget(removeButton);
    left->addLayout(buttonsRow);

    auto* projectButton = new QPushButton(tr("From project"), leftWidget);
    projectButton->setObjectName(QStringLiteral("projectPartsButton"));
    projectButton->setFocusPolicy(Qt::NoFocus);
    projectButton->setToolTip(
        tr("Add the board parts from the project, with their quantities, to the list. "
           "Existing pieces stay."));
    left->addWidget(projectButton);

    auto* exportButton = new QPushButton(tr("Export report…"), leftWidget);
    exportButton->setObjectName(QStringLiteral("exportSheetReportButton"));
    exportButton->setFocusPolicy(Qt::NoFocus);
    exportButton->setToolTip(
        tr("Write the current pieces, sheet size and kerf as a CSV sheet report."));
    left->addWidget(exportButton);

    auto* exportPdfButton = new QPushButton(tr("Export PDF…"), leftWidget);
    exportPdfButton->setObjectName(QStringLiteral("exportLayoutPdfButton"));
    exportPdfButton->setFocusPolicy(Qt::NoFocus);
    exportPdfButton->setToolTip(
        tr("Write the drawn sheet layout as a PDF sheet layout."));
    left->addWidget(exportPdfButton);

    auto* editorButton = new QPushButton(tr("Add to editor"), leftWidget);
    editorButton->setObjectName(QStringLiteral("addToEditorButton"));
    editorButton->setFocusPolicy(Qt::NoFocus);
    editorButton->setToolTip(
        tr("Add the selected pieces to the model as boards, clear of existing geometry, in one "
           "undo step."));
    left->addWidget(editorButton);

    auto* editorHint = new QLabel(
        tr("Adds the selected pieces to the model as boards, clear of existing geometry, as one "
           "undo step."),
        leftWidget);
    editorHint->setObjectName(QStringLiteral("sheetHint"));
    editorHint->setWordWrap(true);
    left->addWidget(editorHint);

    status_ = new QLabel(leftWidget);
    status_->setObjectName(QStringLiteral("sheetStatus"));
    status_->setWordWrap(true);
    left->addWidget(status_);

    leftWidget->setMinimumWidth(300);
    leftWidget->setMaximumWidth(380);
    body->addWidget(leftWidget);

    auto* right = new QVBoxLayout();
    right->setSpacing(6);
    viewStack_ = new QStackedWidget(this);
    viewStack_->setObjectName(QStringLiteral("sheetViewStack"));
    canvas_ = new SheetCanvas(viewStack_);
    view3D_ = new SheetView3D(viewStack_);
    viewStack_->addWidget(canvas_);
    viewStack_->addWidget(view3D_);
    right->addWidget(viewStack_, 1);
    summary_ = new QLabel(this);
    summary_->setObjectName(QStringLiteral("sheetSummary"));
    right->addWidget(summary_);
    notFitting_ = new QLabel(this);
    notFitting_->setObjectName(QStringLiteral("sheetNotFitting"));
    notFitting_->setWordWrap(true);
    right->addWidget(notFitting_);
    body->addLayout(right, 1);
    layout->addLayout(body, 1);

    connect(addButton, &QPushButton::clicked, this, [this] {
        addPieceRow(tr("Piece %1").arg(table_->rowCount() + 1), 0.3, 0.2, 1);
        recompute();
        if (table_->rowCount() > 0) table_->setCurrentCell(table_->rowCount() - 1, 0);
    });
    connect(removeButton, &QPushButton::clicked, this, &SheetLayoutWindow::removeSelectedPieces);
    connect(projectButton, &QPushButton::clicked, this, &SheetLayoutWindow::useProjectParts);
    connect(exportButton, &QPushButton::clicked, this, &SheetLayoutWindow::exportReport);
    connect(exportPdfButton, &QPushButton::clicked, this, &SheetLayoutWindow::exportLayoutPdfDialog);
    connect(view2DButton_, &QPushButton::clicked, this,
            [this] { setViewMode(ViewMode::TwoD); });
    connect(view3DButton_, &QPushButton::clicked, this,
            [this] { setViewMode(ViewMode::ThreeD); });
    connect(editorButton, &QPushButton::clicked, this, [this] {
        const int added = addPiecesToEditor();
        if (added > 0)
            note(tr("Added %n board(s) to the model.", nullptr, added));
        else if (table_->selectedItems().isEmpty())
            note(tr("Select a piece in the list first."));
        else
            note(tr("The selected piece needs a positive length and width."));
    });

    loadSettings();
    recompute();
}

void SheetLayoutWindow::loadSettings()
{
    QSettings settings;
    const double scale = wb::unitInMeters(unit_);
    if (settings.contains(QStringLiteral("layout/sheet/width"))) {
        const double width = settings.value(QStringLiteral("layout/sheet/width")).toDouble();
        const QSignalBlocker block(sheetWidth_);
        sheetWidth_->setValue(width / scale);
    }
    if (settings.contains(QStringLiteral("layout/sheet/length"))) {
        const double length = settings.value(QStringLiteral("layout/sheet/length")).toDouble();
        const QSignalBlocker block(sheetLength_);
        sheetLength_->setValue(length / scale);
    }
    if (settings.contains(QStringLiteral("layout/sheet/thickness"))) {
        const double thickness = settings.value(QStringLiteral("layout/sheet/thickness")).toDouble();
        if (thickness > 0.0)
            fillPresetCombo(sheetThickness_, thicknessPresets(), thickness, unit_);
    }
    if (settings.contains(QStringLiteral("layout/sheet/kerf"))) {
        const double kerf = settings.value(QStringLiteral("layout/sheet/kerf")).toDouble();
        wb::fillKerfCombo(sheetKerf_, kerf, unit_, false);
    }
    settingsReady_ = true;
}

void SheetLayoutWindow::saveSettings()
{
    if (!sheetWidth_ || !sheetLength_) return;
    const double scale = wb::unitInMeters(unit_);
    QSettings settings;
    settings.setValue(QStringLiteral("layout/sheet/width"), sheetWidth_->value() * scale);
    settings.setValue(QStringLiteral("layout/sheet/length"), sheetLength_->value() * scale);
    settings.setValue(QStringLiteral("layout/sheet/thickness"), comboMetres(sheetThickness_, unit_));
    settings.setValue(QStringLiteral("layout/sheet/kerf"), wb::kerfFromCombo(sheetKerf_, unit_));
}

void SheetLayoutWindow::setDocument(wb::Document* document)
{
    document_ = document;
}

void SheetLayoutWindow::setUnit(wb::Unit unit)
{
    if (!sheetWidth_) return;
    const wb::Unit old = unit_;
    const double oldScale = wb::unitInMeters(old);
    const double width = sheetWidth_->value() * oldScale;
    const double length = sheetLength_->value() * oldScale;
    double thickness = comboMetres(sheetThickness_, old);
    if (!(thickness > 0.0)) thickness = 0.018;
    const double kerf = wb::kerfFromCombo(sheetKerf_, old);
    unit_ = unit;
    const double newScale = wb::unitInMeters(unit_);
    const auto setup = [&](QDoubleSpinBox* spin, double metres, double minimum) {
        const QSignalBlocker block(spin);
        spin->setDecimals(unit_ == wb::Unit::Millimeter ? 0 : 3);
        spin->setSingleStep(unit_ == wb::Unit::Millimeter ? 10.0 : 0.25);
        spin->setRange(minimum / newScale, 100000.0 / newScale);
        spin->setValue(metres / newScale);
    };
    setup(sheetWidth_, width, 0.001);
    setup(sheetLength_, length, 0.001);
    fillPresetCombo(sheetThickness_, thicknessPresets(), thickness, unit_);
    wb::fillKerfCombo(sheetKerf_, kerf, unit_, false);
    for (QLabel* label : findChildren<QLabel*>(QStringLiteral("layoutUnit")))
        label->setText(QString::fromLatin1(wb::unitSuffix(unit_)));
    {
        const QSignalBlocker block(table_);
        for (int row = 0; row < table_->rowCount(); ++row) {
            for (int column : {1, 2}) {
                QTableWidgetItem* item = table_->item(row, column);
                if (!item) continue;
                const double metres = parseMetres(item->text(), old);
                if (metres > 0.0)
                    item->setText(QString::fromStdString(wb::formatNumber(metres, unit_)));
            }
        }
    }
    recompute();
}

void SheetLayoutWindow::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange && canvas_) canvas_->update();
    if (event->type() == QEvent::PaletteChange && view3D_) view3D_->themeChanged();
}

void SheetLayoutWindow::setSheet(double width, double length, double thickness, double kerf)
{
    if (!sheetWidth_) return;
    const double scale = wb::unitInMeters(unit_);
    const auto set = [scale](QDoubleSpinBox* spin, double metres) {
        const QSignalBlocker block(spin);
        spin->setValue(metres / scale);
    };
    set(sheetWidth_, width);
    set(sheetLength_, length);
    fillPresetCombo(sheetThickness_, thicknessPresets(), thickness, unit_);
    wb::fillKerfCombo(sheetKerf_, kerf, unit_, false);
    recompute();
}

void SheetLayoutWindow::addPieceRow(const QString& name, double length, double width,
                                    int quantity)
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
                    new QTableWidgetItem(
                        QString::fromStdString(wb::formatNumber(width, unit_))));
    table_->setItem(row, 3,
                    new QTableWidgetItem(QString::number(std::max(1, quantity))));
}

void SheetLayoutWindow::addPiece(const QString& name, double length, double width,
                                 int quantity)
{
    addPieceRow(name, length, width, quantity);
    recompute();
}

void SheetLayoutWindow::removeSelectedPieces()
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

std::vector<wb::SheetItem> SheetLayoutWindow::pieces(std::vector<int>* rows) const
{
    std::vector<wb::SheetItem> items;
    if (rows) rows->clear();
    if (!table_) return items;
    for (int row = 0; row < table_->rowCount(); ++row) {
        const QTableWidgetItem* nameItem = table_->item(row, 0);
        const QTableWidgetItem* lengthItem = table_->item(row, 1);
        const QTableWidgetItem* widthItem = table_->item(row, 2);
        const QTableWidgetItem* qtyItem = table_->item(row, 3);
        const QString name = nameItem ? nameItem->text().trimmed() : QString();
        const double length = lengthItem ? parseMetres(lengthItem->text(), unit_) : 0.0;
        const double width = widthItem ? parseMetres(widthItem->text(), unit_) : 0.0;
        if (!(length > 0.0) || !(width > 0.0)) continue;
        int quantity = 1;
        if (qtyItem) {
            bool ok = false;
            const int value = qtyItem->text().trimmed().toInt(&ok);
            if (ok && value > 0) quantity = value;
        }
        const std::string label = name.isEmpty()
                                      ? tr("Piece %1").arg(row + 1).toStdString()
                                      : name.toStdString();
        items.push_back(wb::SheetItem{label, length, width, quantity});
        if (rows) rows->push_back(row);
    }
    return items;
}

void SheetLayoutWindow::updateRowColors(const std::vector<int>& rows)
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
                // The whole row takes a light tint of its piece colour, so the
                // list reads as colour coded without a separate mark.
                const QColor rowColor = mixColor(surface, pieceColor(index), tint);
                item->setBackground(rowColor);
                item->setForeground(textOn(rowColor));
            }
        }
    }
}

int SheetLayoutWindow::pieceCount() const
{
    return table_ ? table_->rowCount() : 0;
}

wb::SheetLayout SheetLayoutWindow::packedLayout() const
{
    if (!sheetWidth_) return wb::SheetLayout{};
    const double scale = wb::unitInMeters(unit_);
    double thickness = comboMetres(sheetThickness_, unit_);
    if (!(thickness > 0.0)) thickness = 0.018;
    return wb::packSheets(pieces(), sheetWidth_->value() * scale,
                          sheetLength_->value() * scale, wb::kerfFromCombo(sheetKerf_, unit_),
                          thickness);
}

void SheetLayoutWindow::useProjectParts()
{
    if (!document_) {
        note(tr("No board parts in the project."));
        return;
    }
    const wb::PartsCollection collection = wb::collectParts(*document_);
    const std::vector<wb::SheetItem> fromProject = wb::sheetItemsFromParts(collection);
    if (fromProject.empty()) {
        note(tr("No board parts in the project."));
        return;
    }
    // Parts thicker than the sheet cannot be cut from it, so leave them out of
    // the sheet list; they still appear on the linear stock tab.
    double sheetThickness = comboMetres(sheetThickness_, unit_);
    if (!(sheetThickness > 0.0)) sheetThickness = 0.018;
    std::vector<wb::SheetItem> items;
    for (const wb::SheetItem& item : fromProject) {
        if (item.thickness > 0.0 && item.thickness > sheetThickness + 1e-9) continue;
        items.push_back(item);
    }
    if (items.empty()) {
        note(tr("No board parts fit the sheet thickness."));
        return;
    }
    // Keep the pieces already in the list and add only the project parts that
    // are missing, so a typed piece is never lost by pressing the button. A
    // matching row takes the project part's current quantity.
    std::vector<int> existingRows;
    std::vector<wb::SheetItem> existing = pieces(&existingRows);
    int added = 0;
    {
        const QSignalBlocker block(table_);
        for (const wb::SheetItem& item : items) {
            bool present = false;
            for (std::size_t index = 0; index < existing.size(); ++index) {
                wb::SheetItem& row = existing[index];
                if (row.name != item.name ||
                    std::fabs(row.length - item.length) >= 1e-6 ||
                    std::fabs(row.width - item.width) >= 1e-6)
                    continue;
                const int quantity = std::max(1, item.quantity);
                if (row.quantity != quantity && index < existingRows.size()) {
                    QTableWidgetItem* qtyItem = table_->item(existingRows[index], 3);
                    if (qtyItem) qtyItem->setText(QString::number(quantity));
                    row.quantity = quantity;
                }
                present = true;
                break;
            }
            if (present) continue;
            addPieceRow(QString::fromStdString(item.name), item.length, item.width,
                        item.quantity);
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

void SheetLayoutWindow::recompute()
{
    if (!sheetWidth_ || !canvas_) return;
    const double scale = wb::unitInMeters(unit_);
    const double sheetWidth = sheetWidth_->value() * scale;
    const double sheetLength = sheetLength_->value() * scale;
    const double kerf = wb::kerfFromCombo(sheetKerf_, unit_);
    std::vector<int> rows;
    const std::vector<wb::SheetItem> items = pieces(&rows);
    double thickness = comboMetres(sheetThickness_, unit_);
    if (!(thickness > 0.0)) thickness = 0.018;
    const wb::SheetLayout current =
        wb::packSheets(items, sheetWidth, sheetLength, kerf, thickness);
    updateRowColors(rows);

    if (sheetIndex_ >= current.sheetCount)
        sheetIndex_ = std::max(0, current.sheetCount - 1);
    if (sheetIndex_ < 0) sheetIndex_ = 0;

    if (sheetPicker_) {
        const QSignalBlocker block(sheetPicker_);
        sheetPicker_->clear();
        for (int index = 0; index < current.sheetCount; ++index)
            sheetPicker_->addItem(tr("Sheet %1 of %2").arg(index + 1).arg(current.sheetCount));
        if (current.sheetCount > 0) sheetPicker_->setCurrentIndex(sheetIndex_);
        if (sheetPickerBox_) sheetPickerBox_->setVisible(current.sheetCount > 1);
    }
    canvas_->setLayoutData(current, sheetIndex_, sheetWidth, sheetLength, items, unit_);
    view3D_->setScene(current, sheetIndex_, sheetWidth, sheetLength, thickness, items);

    if (summary_) {
        if (items.empty()) {
            summary_->setText(tr("Type a piece, or use the board parts from the project."));
        } else {
            QString text = tr("%n sheet(s) needed", nullptr, current.sheetCount);
            text += QStringLiteral(" · ") +
                    tr("Waste: %1 %").arg(QString::number(current.waste() * 100.0, 'f', 1));
            summary_->setText(text);
        }
    }
    if (notFitting_) {
        if (current.unplaced.empty()) {
            notFitting_->clear();
            notFitting_->setVisible(false);
        } else {
            std::vector<wb::SheetItem> grouped;
            for (const wb::SheetItem& copy : current.unplaced) {
                bool found = false;
                for (wb::SheetItem& entry : grouped) {
                    if (entry.name != copy.name || entry.length != copy.length ||
                        entry.width != copy.width)
                        continue;
                    entry.quantity += std::max(1, copy.quantity);
                    found = true;
                    break;
                }
                if (!found)
                    grouped.push_back(
                        wb::SheetItem{copy.name, copy.length, copy.width,
                                      std::max(1, copy.quantity)});
            }
            QStringList entries;
            for (const wb::SheetItem& entry : grouped) {
                entries.append(
                    QStringLiteral("%1 × %2 (%3 × %4)")
                        .arg(QString::fromStdString(entry.name))
                        .arg(std::max(1, entry.quantity))
                        .arg(QString::fromStdString(wb::formatLength(entry.length, unit_)),
                             QString::fromStdString(wb::formatLength(entry.width, unit_))));
            }
            notFitting_->setText(tr("Not fitting: %1").arg(entries.join(QStringLiteral("; "))));
            notFitting_->setVisible(true);
        }
    }
    if (settingsReady_) saveSettings();
}

int SheetLayoutWindow::addPiecesToEditor()
{
    if (!document_ || !table_) return 0;
    // Only the rows the user selected: a row brings every copy of that piece.
    std::vector<char> selected(static_cast<std::size_t>(table_->rowCount()), 0);
    for (QTableWidgetItem* item : table_->selectedItems()) {
        if (item && item->row() >= 0 && item->row() < table_->rowCount())
            selected[static_cast<std::size_t>(item->row())] = 1;
    }
    if (std::find(selected.begin(), selected.end(), 1) == selected.end()) return 0;
    std::vector<int> rows;
    const std::vector<wb::SheetItem> allItems = pieces(&rows);
    std::vector<wb::SheetItem> items;
    for (std::size_t i = 0; i < allItems.size(); ++i) {
        if (rows[i] >= 0 && selected[static_cast<std::size_t>(rows[i])])
            items.push_back(allItems[i]);
    }
    if (items.empty()) return 0;
    double thickness = comboMetres(sheetThickness_, unit_);
    if (!(thickness > 0.0)) thickness = 0.018;
    thickness = std::max(thickness, 0.0001);

    // Place the boards in a row just past the model's current bounds, so they
    // never land inside existing geometry.
    wb::Vec3 low(0.0);
    wb::Vec3 high(0.0);
    const bool hasGeometry = !document_->empty();
    if (hasGeometry) document_->bounds(low, high);
    double x = hasGeometry ? high.x + 0.1 : 0.0;
    const double y = hasGeometry ? low.y : 0.0;
    const double gap = 0.1;

    std::vector<wb::Document::BoardSpec> boards;
    for (const wb::SheetItem& item : items) {
        const int count = std::max(1, item.quantity);
        for (int copy = 0; copy < count; ++copy) {
            wb::Document::BoardSpec spec;
            spec.origin = wb::Vec3(x, y, 0.0);
            spec.length = item.length;
            spec.width = item.width;
            spec.thickness = thickness;
            spec.name = item.name;
            boards.push_back(spec);
            x += item.length + gap;
        }
    }
    if (boards.empty()) return 0;
    const std::vector<int> added = document_->addBoards(boards);
    if (added.empty()) return 0;
    emit documentEdited();
    return static_cast<int>(added.size());
}

bool SheetLayoutWindow::exportReportCsv(const QString& path, std::string* error) const
{
    if (!sheetWidth_ || !sheetLength_) {
        if (error) *error = "The sheet size must be positive.";
        return false;
    }
    const double scale = wb::unitInMeters(unit_);
    SheetReportSettings settings;
    settings.sheetWidth = sheetWidth_->value() * scale;
    settings.sheetLength = sheetLength_->value() * scale;
    settings.kerf = wb::kerfFromCombo(sheetKerf_, unit_);
    double thickness = comboMetres(sheetThickness_, unit_);
    if (!(thickness > 0.0)) thickness = 0.018;
    settings.sheetThickness = thickness;
    return exportSheetReportCsv(pieces(), unit_, settings, path, error);
}

QString SheetLayoutWindow::defaultReportFileName() const
{
    const QString base = projectName_.trimmed().isEmpty() ? QStringLiteral("sheet_layout")
                                                          : projectName_.trimmed();
    return base + QStringLiteral("_sheets.csv");
}

bool SheetLayoutWindow::exportReportTo(QString path, std::string* error)
{
    if (!path.endsWith(QLatin1String(".csv"), Qt::CaseInsensitive))
        path += QLatin1String(".csv");
    if (!exportReportCsv(path, error)) return false;
    QSettings().setValue(QStringLiteral("export/sheetFolder"), QFileInfo(path).absolutePath());
    note(tr("Exported %1").arg(QFileInfo(path).fileName()));
    return true;
}

QString SheetLayoutWindow::defaultLayoutFileName() const
{
    const QString base = projectName_.trimmed();
    return base.isEmpty() ? QStringLiteral("sheet_layout.pdf")
                          : base + QStringLiteral("_layout.pdf");
}

bool SheetLayoutWindow::exportLayoutPdf(const QString& path, std::string* error) const
{
    if (!sheetWidth_ || !sheetLength_) {
        if (error) *error = "The sheet size must be positive.";
        return false;
    }
    const auto listed = pieces();
    if (listed.empty()) {
        if (error) *error = "Add a piece before exporting a layout.";
        return false;
    }
    const double scale = wb::unitInMeters(unit_);
    const double sheetWidth = sheetWidth_->value() * scale;
    const double sheetLength = sheetLength_->value() * scale;
    const double kerf = wb::kerfFromCombo(sheetKerf_, unit_);
    double thickness = comboMetres(sheetThickness_, unit_);
    if (!(thickness > 0.0)) thickness = 0.018;
    const wb::SheetLayout layout =
        wb::packSheets(listed, sheetWidth, sheetLength, kerf, thickness);
    return writeSheetLayoutPdf(layout, listed, sheetWidth, sheetLength, kerf, unit_, projectName_,
                               path, error);
}

bool SheetLayoutWindow::exportLayoutPdfTo(QString path, std::string* error)
{
    if (!path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
        path += QLatin1String(".pdf");
    if (!exportLayoutPdf(path, error)) return false;
    QSettings().setValue(QStringLiteral("export/sheetFolder"), QFileInfo(path).absolutePath());
    note(tr("Exported %1").arg(QFileInfo(path).fileName()));
    return true;
}

void SheetLayoutWindow::exportLayoutPdfDialog()
{
    if (pieces().empty()) {
        note(tr("Add a piece before exporting a layout."));
        return;
    }
    QSettings settings;
    QString folder = settings.value(QStringLiteral("export/sheetFolder")).toString();
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export Sheet Layout PDF"), QDir(folder).filePath(defaultLayoutFileName()),
        tr("PDF files (*.pdf);;All files (*)"));
    if (path.isEmpty()) return;

    std::string error;
    if (!exportLayoutPdfTo(path, &error)) {
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not export the sheet layout PDF.\n\n%1")
                                 .arg(QString::fromStdString(error)));
    }
}

void SheetLayoutWindow::exportReport()
{
    if (pieces().empty()) {
        note(tr("Add a piece before exporting a report."));
        return;
    }
    QSettings settings;
    QString folder = settings.value(QStringLiteral("export/sheetFolder")).toString();
    if (folder.isEmpty() || !QFileInfo(folder).isDir())
        folder = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export Sheet Report"), QDir(folder).filePath(defaultReportFileName()),
        tr("CSV files (*.csv);;All files (*)"));
    if (path.isEmpty()) return;

    std::string error;
    if (!exportReportTo(path, &error)) {
        QMessageBox::warning(this, tr("Workbench 3D"),
                             tr("Could not export the sheet report.\n\n%1")
                                 .arg(QString::fromStdString(error)));
    }
}

void SheetLayoutWindow::note(const QString& text)
{
    if (status_) status_->setText(text);
}
