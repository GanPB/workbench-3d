#include "FinishPanel.h"

#include "ui/AppStyle.h"

#include <QButtonGroup>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEnterEvent>
#include <QEvent>
#include <QFont>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QHash>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QIcon>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QRunnable>
#include <QScreen>
#include <QSet>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QThreadPool>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <functional>

#include "model/document.h"
#include "render/MaterialPreview.h"

namespace {

/// A small lit sphere that shows the material the cursor is over (or the
/// active one when the cursor is elsewhere), drawn with the same texture
/// maths as the viewport. The ball turns slowly about its vertical axis while
/// it is on screen, so the grain, courses and tiles can be seen from every
/// side without any input.
///
/// Builds one finish's cylinder map on the thread pool. Plain colours skip this
/// and are built at once, because they cost almost nothing.
class PreviewCylinderJob : public QRunnable {
public:
    using Done = std::function<void(quint64, wb::MaterialPreviewCylinder)>;

    PreviewCylinderJob(quint64 key, const wb::Material& material, int columns, int rows,
                       QObject* owner, Done done)
        : key_(key), material_(material), columns_(columns), rows_(rows), owner_(owner),
          done_(std::move(done))
    {
    }

    void run() override
    {
        wb::MaterialPreviewCylinder cylinder =
            wb::buildMaterialPreviewCylinder(material_, columns_, rows_);
        if (!owner_) return;
        QMetaObject::invokeMethod(
            owner_,
            [key = key_, cylinder = std::move(cylinder), done = std::move(done_)]() mutable {
                if (done) done(key, std::move(cylinder));
            },
            Qt::QueuedConnection);
    }

private:
    quint64 key_;
    wb::Material material_;
    int columns_;
    int rows_;
    QPointer<QObject> owner_;
    Done done_;
};

/// Each finish is sampled once into a cylinder map; every later frame is a
/// lookup in that map, so the turn costs a few milliseconds and stays smooth
/// however slowly it goes. The map is built on the thread pool, so the first
/// hover on a finish shows a quiet disc for a moment instead of freezing the
/// card while the texture maths runs.
class MaterialSpherePreview : public QWidget {
public:
    explicit MaterialSpherePreview(QWidget* parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_TranslucentBackground, true);
        clock_.start();

        spinTimer_ = new QTimer(this);
        // 60 frames a second: the turn is drawn from the map, not re-rendered.
        spinTimer_->setInterval(16);
        QObject::connect(spinTimer_, &QTimer::timeout, this, [this] {
            publishAngle();
            update();
        });
        publishAngle();
    }

    void setMaterial(const wb::Material& material)
    {
        if (hasMaterial_ && material == material_) return;
        hasMaterial_ = true;
        material_ = material;
        update();
    }
    wb::Material material() const { return material_; }

    /// One revolution takes this long, so the turn is the same on any machine.
    static constexpr double kSecondsPerTurn = 4.0;

protected:
    void showEvent(QShowEvent* event) override
    {
        QWidget::showEvent(event);
        spinTimer_->start();
    }

    void hideEvent(QHideEvent* event) override
    {
        QWidget::hideEvent(event);
        spinTimer_->stop();
    }

    void paintEvent(QPaintEvent*) override
    {
        // A paint without a show (an offscreen grab, for instance) still starts
        // the turn, so what is drawn always keeps moving.
        if (!spinTimer_->isActive()) spinTimer_->start();

        const int side = std::max(8, std::min(width(), height()));
        const double ratio = devicePixelRatioF() > 1.5 ? 2.0 : 1.0;
        const int pixels = static_cast<int>(std::lround(side * ratio));

        std::vector<unsigned char> rgba;
        const wb::MaterialPreviewCylinder* cylinder = cylinderFor(material_, pixels);
        QPainter painter(this);
        if (!cylinder) {
            // The map is still being built on a worker thread: draw a quiet
            // disc so the card never waits for the texture maths.
            const double margin = side * 0.125;
            painter.setRenderHint(QPainter::Antialiasing, true);
            painter.setPen(QPen(uiColors().softBorder, 1.0));
            painter.setBrush(uiColors().control);
            painter.drawEllipse(QRectF(margin + 0.5, margin + 0.5,
                                       side - 2.0 * margin - 1.0,
                                       side - 2.0 * margin - 1.0));
            return;
        }
        wb::renderMaterialPreview(*cylinder, pixels, rgba, spinAngle());
        QImage image(rgba.data(), pixels, pixels, pixels * 4, QImage::Format_RGBA8888);
        QPixmap pixmap = QPixmap::fromImage(image);
        pixmap.setDevicePixelRatio(ratio);

        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawPixmap(QPointF((width() - pixmap.width() / pixmap.devicePixelRatio()) * 0.5,
                                   (height() - pixmap.height() / pixmap.devicePixelRatio()) * 0.5),
                           pixmap);
    }

private:
    /// The finish sampled from every side, built once per material and kept for
    /// a few so hovering back and forth stays instant. A textured finish is
    /// scheduled on the thread pool and nullptr is returned until its map lands.
    const wb::MaterialPreviewCylinder* cylinderFor(const wb::Material& material, int pixels)
    {
        const quint64 key = materialKey(material);
        auto found = cylinders_.constFind(key);
        if (found != cylinders_.constEnd()) return &found.value();

        // Twice the drawn width by the drawn height is enough detail that the
        // map is never sampled coarser than the frame, at 1x or 2x.
        const int columns = std::clamp(pixels * 2, 64, 256);
        const int rows = std::clamp(pixels, 32, 128);
        const bool cheap = material.kind != wb::Material::Kind::Finish ||
                           material.finish == wb::FaceFinish::Plain;
        if (cheap) {
            if (cylinders_.size() >= 12) cylinders_.clear();
            return &*cylinders_.insert(key, wb::buildMaterialPreviewCylinder(material, columns, rows));
        }
        if (!pending_.contains(key)) {
            pending_.insert(key);
            QThreadPool::globalInstance()->start(new PreviewCylinderJob(
                key, material, columns, rows, this,
                [this](quint64 finishedKey, wb::MaterialPreviewCylinder cylinder) {
                    pending_.remove(finishedKey);
                    if (cylinders_.size() >= 12) cylinders_.clear();
                    cylinders_.insert(finishedKey, std::move(cylinder));
                    update();
                }));
        }
        return nullptr;
    }

    /// How far the ball has turned, in radians, from the wall clock.
    double spinAngle() const
    {
        const double seconds = static_cast<double>(clock_.elapsed()) / 1000.0;
        return seconds / kSecondsPerTurn * 2.0 * 3.14159265358979323846;
    }

    /// Tells the test, and anyone watching the widget, how far the ball has
    /// turned: the angle in degrees, 0 to 360.
    void publishAngle()
    {
        const double seconds = static_cast<double>(clock_.elapsed()) / 1000.0;
        double degrees = (seconds / kSecondsPerTurn) * 360.0;
        degrees -= 360.0 * std::floor(degrees / 360.0);
        setProperty("spinAngle", degrees);
    }

    static quint64 materialKey(const wb::Material& material)
    {
        quint64 key = static_cast<quint64>(material.kind) << 60;
        key |= static_cast<quint64>(material.finish) << 52;
        if (material.kind == wb::Material::Kind::Color) {
            const auto channel = [](double value) {
                return static_cast<quint64>(std::clamp<long>(std::lround(value * 255.0), 0L, 255L));
            };
            key |= channel(material.color.x) << 32;
            key |= channel(material.color.y) << 40;
            key |= channel(material.color.z) << 48;
        }
        return key;
    }

    wb::Material material_;
    bool hasMaterial_ = false;
    QElapsedTimer clock_;
    QHash<quint64, wb::MaterialPreviewCylinder> cylinders_;
    QSet<quint64> pending_;
    QTimer* spinTimer_ = nullptr;
};

/// A colour swatch: a rounded card in the colour itself, with a darker rim so a
/// white or a near-white swatch still reads as a card on the light theme.
QIcon colorSwatch(const wb::Vec3& color)
{
    constexpr int logical = 20;
    QPixmap pixmap(logical * 2, logical * 2);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    // The artwork below is drawn on an 18 px grid; scale it to the card size.
    painter.scale(logical / 18.0, logical / 18.0);
    const QColor surface(static_cast<int>(color.x * 255.0 + 0.5),
                         static_cast<int>(color.y * 255.0 + 0.5),
                         static_cast<int>(color.z * 255.0 + 0.5));
    painter.setPen(QPen(surface.darker(135), 1.0));
    painter.setBrush(surface);
    painter.drawRoundedRect(QRectF(2.0, 2.0, 14.0, 14.0), 3.0, 3.0);
    painter.end();
    return QIcon(pixmap);
}

/// The custom colour tile: a rainbow card with a plus when no custom colour is
/// chosen yet, or the chosen colour itself. Drawn at the tile's own size so it
/// can fill the space beside the preset chips.
QIcon customSwatchIcon(const wb::Vec3* color, const QSize& logical)
{
    QPixmap pixmap(logical * 2);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    // Fill the whole icon so the tile and its hover border share one box.
    const QRectF card(0.5, 0.5, logical.width() - 1.0, logical.height() - 1.0);
    if (color) {
        const QColor surface(static_cast<int>(color->x * 255.0 + 0.5),
                             static_cast<int>(color->y * 255.0 + 0.5),
                             static_cast<int>(color->z * 255.0 + 0.5));
        painter.setPen(QPen(surface.darker(135), 1.0));
        painter.setBrush(surface);
    } else {
        QLinearGradient rainbow(card.topLeft(), card.bottomRight());
        for (int i = 0; i <= 6; ++i) {
            const double t = i / 6.0;
            rainbow.setColorAt(t, QColor::fromHsvF(t * 300.0 / 360.0, 0.82, 0.95));
        }
        painter.setPen(QPen(QColor(120, 124, 134, 110), 1.0));
        painter.setBrush(rainbow);
    }
    painter.drawRoundedRect(card, 4.0, 4.0);

    if (!color) {
        const QPointF centre = card.center();
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(255, 255, 255, 230));
        painter.drawEllipse(centre, 9.0, 9.0);
        painter.setPen(QPen(QColor(45, 52, 64), 1.8, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(centre.x() - 4.0, centre.y()),
                         QPointF(centre.x() + 4.0, centre.y()));
        painter.drawLine(QPointF(centre.x(), centre.y() - 4.0),
                         QPointF(centre.x(), centre.y() + 4.0));
    }
    painter.end();
    return QIcon(pixmap);
}

/// A compact popup colour picker: a saturation/value field, a hue strip, a
/// preview and an Apply button, painted in one widget so it stays small and
/// needs no layout. Clicking outside closes it without applying.
class ColorPickerWidget : public QWidget {
public:
    explicit ColorPickerWidget(QWidget* parent) : QWidget(parent)
    {
        setWindowFlags(Qt::Popup | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_TranslucentBackground, true);
        setFixedSize(208, 200);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::CrossCursor);
    }

    std::function<void(const QColor&)> onPick;

    void setColor(const QColor& color)
    {
        QColor c = color;
        int hue = c.hue();
        hue_ = hue < 0 ? 0.0 : hue / 360.0;
        saturation_ = c.hsvSaturationF();
        value_ = c.valueF();
        update();
    }

    QRectF svRect() const { return QRectF(12.0, 12.0, width() - 24.0, 112.0); }
    QRectF hueRect() const { return QRectF(12.0, 134.0, width() - 24.0, 12.0); }
    QRectF applyRect() const { return QRectF(width() - 72.0, 156.0, 60.0, 30.0); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const UiColors& ui = uiColors();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);

        painter.setPen(QPen(ui.panelBorder, 1.0));
        painter.setBrush(ui.surface);
        painter.drawRoundedRect(QRectF(0.5, 0.5, width() - 1.0, height() - 1.0), 6.0, 6.0);

        const QRectF sv = svRect();
        const QColor pure = QColor::fromHsvF(hue_, 1.0, 1.0);
        QPainterPath clip;
        clip.addRoundedRect(sv, 4.0, 4.0);
        painter.save();
        painter.setClipPath(clip);
        QLinearGradient across(sv.topLeft(), sv.topRight());
        across.setColorAt(0.0, Qt::white);
        across.setColorAt(1.0, pure);
        painter.fillRect(sv, across);
        QLinearGradient down(sv.topLeft(), sv.bottomLeft());
        down.setColorAt(0.0, QColor(0, 0, 0, 0));
        down.setColorAt(1.0, QColor(0, 0, 0, 255));
        painter.fillRect(sv, down);
        painter.restore();

        // Cursor on the saturation/value field.
        const QPointF point(sv.left() + saturation_ * sv.width(),
                            sv.top() + (1.0 - value_) * sv.height());
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(0, 0, 0, 120), 4.0));
        painter.drawEllipse(point, 6.0, 6.0);
        painter.setPen(QPen(Qt::white, 2.0));
        painter.drawEllipse(point, 6.0, 6.0);

        // Hue strip with a handle at the chosen hue.
        const QRectF hue = hueRect();
        QLinearGradient spectrum(hue.topLeft(), hue.topRight());
        for (int i = 0; i <= 6; ++i)
            spectrum.setColorAt(i / 6.0, QColor::fromHsvF(i / 6.0 * 0.999, 1.0, 1.0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(spectrum);
        painter.drawRoundedRect(hue, 4.0, 4.0);
        const double handleX = hue.left() + hue_ * hue.width();
        painter.setPen(QPen(QColor(0, 0, 0, 90), 1.0));
        painter.setBrush(Qt::white);
        painter.drawRoundedRect(QRectF(handleX - 3.0, hue.top() - 2.0, 6.0, hue.height() + 4.0),
                                3.0, 3.0);

        // Preview of the colour the Apply button will commit.
        const QColor chosen = QColor::fromHsvF(hue_, saturation_, value_);
        const QRectF preview(12.0, 156.0, 34.0, 30.0);
        painter.setPen(QPen(chosen.darker(135), 1.0));
        painter.setBrush(chosen);
        painter.drawRoundedRect(preview, 4.0, 4.0);

        painter.setPen(ui.ink);
        QFont hexFont = font();
        hexFont.setPixelSize(12);
        hexFont.setWeight(QFont::DemiBold);
        painter.setFont(hexFont);
        painter.drawText(QRectF(54.0, 156.0, 76.0, 30.0), Qt::AlignVCenter | Qt::AlignLeft,
                         chosen.name(QColor::HexRgb).toUpper());

        const QRectF apply = applyRect();
        painter.setPen(Qt::NoPen);
        painter.setBrush(ui.accent);
        painter.drawRoundedRect(apply, 4.0, 4.0);
        painter.setPen(ui.accentText);
        QFont buttonFont = font();
        buttonFont.setPixelSize(12);
        buttonFont.setWeight(QFont::DemiBold);
        painter.setFont(buttonFont);
        painter.drawText(apply, Qt::AlignCenter, tr("Apply"));
    }

    void mousePressEvent(QMouseEvent* event) override
    {
        const QPointF pos = event->position();
        if (svRect().contains(pos)) {
            drag_ = Drag::Field;
            updateFromPoint(pos);
        } else if (hueRect().adjusted(0.0, -4.0, 0.0, 4.0).contains(pos)) {
            drag_ = Drag::Hue;
            updateFromPoint(pos);
        } else if (applyRect().contains(pos)) {
            finish();
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (drag_ != Drag::None) updateFromPoint(event->position());
    }

    void mouseReleaseEvent(QMouseEvent*) override { drag_ = Drag::None; }

    void keyPressEvent(QKeyEvent* event) override
    {
        if (event->key() == Qt::Key_Escape) {
            close();
        } else if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            finish();
        } else {
            QWidget::keyPressEvent(event);
        }
    }

private:
    enum class Drag { None, Field, Hue };

    void updateFromPoint(const QPointF& pos)
    {
        if (drag_ == Drag::Field) {
            const QRectF sv = svRect();
            saturation_ = std::clamp((pos.x() - sv.left()) / sv.width(), 0.0, 1.0);
            value_ = std::clamp(1.0 - (pos.y() - sv.top()) / sv.height(), 0.0, 1.0);
        } else if (drag_ == Drag::Hue) {
            const QRectF hue = hueRect();
            hue_ = std::clamp((pos.x() - hue.left()) / hue.width(), 0.0, 0.999);
        }
        update();
    }

    void finish()
    {
        const QColor chosen = QColor::fromHsvF(hue_, saturation_, value_);
        close();
        if (onPick) onPick(chosen);
    }

    double hue_ = 0.58;
    double saturation_ = 0.6;
    double value_ = 0.75;
    Drag drag_ = Drag::None;
};

/// The sample on a texture choice: a plain grey card, or a little of the
/// material the shader draws. Painted rather than an asset, like every icon
/// here, and in the material's own colours so the same swatches read in either
/// interface theme.
QIcon finishSwatch(wb::FaceFinish finish)
{
    constexpr int logical = 20;
    QPixmap pixmap(logical * 2, logical * 2);
    pixmap.setDevicePixelRatio(2.0);
    pixmap.fill(Qt::transparent);

    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    // The artwork below is drawn on an 18 px grid; scale it to the card size.
    painter.scale(logical / 18.0, logical / 18.0);
    const QRectF board(2.0, 2.0, 14.0, 14.0);

    if (finish == wb::FaceFinish::Oak || finish == wb::FaceFinish::Walnut ||
        finish == wb::FaceFinish::Pine || finish == wb::FaceFinish::Mahogany) {
        // The board in the species' own two tones, with grain arcs across it.
        QColor light;
        QColor dark;
        switch (finish) {
        case wb::FaceFinish::Oak:
            light = QColor(201, 148, 96);
            dark = QColor(146, 96, 54);
            break;
        case wb::FaceFinish::Walnut:
            light = QColor(129, 92, 64);
            dark = QColor(78, 51, 33);
            break;
        case wb::FaceFinish::Pine:
            light = QColor(224, 193, 137);
            dark = QColor(179, 138, 80);
            break;
        default:
            light = QColor(162, 82, 60);
            dark = QColor(104, 46, 34);
            break;
        }
        painter.setPen(QPen(dark, 1.0));
        painter.setBrush(light);
        painter.drawRoundedRect(board, 3.0, 3.0);

        painter.setPen(QPen(dark, 1.0, Qt::SolidLine, Qt::RoundCap));
        painter.setBrush(Qt::NoBrush);
        QPainterPath grain;
        grain.moveTo(5.0, 7.0);
        grain.cubicTo(7.0, 5.4, 10.0, 8.2, 13.0, 6.6);
        grain.moveTo(5.0, 11.0);
        grain.cubicTo(7.5, 9.4, 10.0, 12.4, 13.0, 10.8);
        grain.moveTo(4.5, 13.8);
        grain.cubicTo(7.5, 12.2, 10.5, 15.2, 13.8, 13.2);
        painter.drawPath(grain);

        // A knot, so the sample reads as a board rather than three strokes.
        painter.setPen(QPen(dark, 0.7));
        painter.setBrush(dark.darker(115));
        painter.drawEllipse(QRectF(10.4, 8.5, 2.8, 1.9));
    } else if (finish == wb::FaceFinish::Brick) {
        painter.setPen(QPen(QColor(158, 120, 105), 1.0));
        painter.setBrush(QColor(184, 148, 132));
        painter.drawRoundedRect(board, 3.0, 3.0);

        // Courses of two bricks, the upper row offset like the shader's bond.
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(166, 84, 62));
        painter.drawRect(QRectF(3.5, 3.5, 5.4, 4.3));
        painter.drawRect(QRectF(10.0, 3.5, 5.4, 4.3));
        painter.drawRect(QRectF(3.5, 8.9, 2.7, 4.3));
        painter.drawRect(QRectF(7.3, 8.9, 5.4, 4.3));
        painter.drawRect(QRectF(13.8, 8.9, 1.6, 4.3));
    } else if (finish == wb::FaceFinish::Concrete) {
        painter.setPen(QPen(QColor(150, 153, 150), 1.0));
        painter.setBrush(QColor(166, 168, 165));
        painter.drawRoundedRect(board, 3.0, 3.0);

        // A few pores, so it does not read as the plain grey card beside it.
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(143, 146, 143));
        painter.drawEllipse(QRectF(5.0, 5.4, 1.4, 1.4));
        painter.drawEllipse(QRectF(10.2, 4.6, 1.0, 1.0));
        painter.drawEllipse(QRectF(7.6, 9.8, 1.8, 1.8));
        painter.drawEllipse(QRectF(12.2, 8.4, 1.2, 1.2));
        painter.drawEllipse(QRectF(5.2, 12.4, 1.0, 1.0));
        painter.drawEllipse(QRectF(10.8, 12.6, 1.5, 1.5));
    } else if (finish == wb::FaceFinish::Checker || finish == wb::FaceFinish::Stripes ||
               finish == wb::FaceFinish::Herringbone) {
        // The pattern in miniature, clipped to the card so it reads as a tile.
        QPainterPath clip;
        clip.addRoundedRect(board, 3.0, 3.0);
        painter.setClipPath(clip);
        if (finish == wb::FaceFinish::Checker) {
            painter.fillRect(board, QColor(222, 218, 205));
            painter.fillRect(QRectF(2.0, 2.0, 7.0, 7.0), QColor(42, 47, 56));
            painter.fillRect(QRectF(9.0, 9.0, 7.0, 7.0), QColor(42, 47, 56));
        } else if (finish == wb::FaceFinish::Stripes) {
            painter.fillRect(board, QColor(225, 220, 199));
            painter.setPen(QPen(QColor(36, 98, 105), 3.0));
            for (double x = -2.0; x < 20.0; x += 8.0)
                painter.drawLine(QPointF(x, 16.0), QPointF(x + 14.0, 2.0));
        } else {
            painter.fillRect(board, QColor(54, 37, 23));
            painter.setPen(QPen(QColor(176, 128, 78), 3.0, Qt::SolidLine, Qt::RoundCap));
            painter.drawLine(QPointF(3.0, 4.0), QPointF(9.0, 10.0));
            painter.drawLine(QPointF(9.0, 10.0), QPointF(15.0, 4.0));
            painter.drawLine(QPointF(3.0, 11.0), QPointF(9.0, 17.0));
            painter.drawLine(QPointF(9.0, 17.0), QPointF(15.0, 11.0));
        }
        painter.setClipping(false);
        painter.setPen(QPen(QColor(150, 150, 145), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(board, 3.0, 3.0);
    } else {
        painter.setPen(QPen(QColor(170, 176, 186), 1.0));
        painter.setBrush(QColor(230, 232, 236));
        painter.drawRoundedRect(board, 3.0, 3.0);
    }

    painter.end();
    return QIcon(pixmap);
}

/// The grain choices the card offers, in the order the combo lists them. A world
/// axis is all the direction needs: the shader treats a face across it as a cut
/// end, and its sign does not matter. Code zero is "no stored direction", which
/// leaves the shape to decide.
wb::Vec3 grainAxis(int code)
{
    switch (code) {
    case 1: return wb::Vec3(1.0, 0.0, 0.0);
    case 2: return wb::Vec3(0.0, 1.0, 0.0);
    case 3: return wb::Vec3(0.0, 0.0, 1.0);
    default: return wb::Vec3(0.0);
    }
}

int grainCode(const wb::Vec3& direction)
{
    if (std::abs(direction.x) > 0.999) return 1;
    if (std::abs(direction.y) > 0.999) return 2;
    if (std::abs(direction.z) > 0.999) return 3;
    return 0;
}

/// A flat sample of a material plus the average brightness its name pill uses.
struct MaterialTile {
    QPixmap pixmap;
    double luminance = 0.5;
};

quint64 materialTileKey(const wb::Material& material)
{
    quint64 key = static_cast<quint64>(material.kind) << 60;
    key |= static_cast<quint64>(material.finish) << 52;
    if (material.kind == wb::Material::Kind::Color) {
        const auto channel = [](double value) {
            return static_cast<quint64>(std::clamp<long>(std::lround(value * 255.0), 0L, 255L));
        };
        key |= channel(material.color.x) << 32;
        key |= channel(material.color.y) << 40;
        key |= channel(material.color.z) << 48;
    }
    return key;
}

struct MaterialTileCache {
    QHash<quint64, MaterialTile> tiles;
    QSet<quint64> pending;
};

MaterialTileCache& materialTileCache()
{
    static MaterialTileCache cache;
    return cache;
}

QVector<QPointer<QWidget>>& materialTileWatchers()
{
    static QVector<QPointer<QWidget>> watchers;
    return watchers;
}

/// Renders one tile on the thread pool. The image is built off the UI thread
/// and handed back to the widget thread to become a QPixmap and repaint the
/// buttons waiting for it.
class MaterialTileJob : public QRunnable {
public:
    MaterialTileJob(quint64 key, const wb::Material& material)
        : key_(key), material_(material)
    {
    }

    void run() override
    {
        constexpr int width = 96;
        constexpr int height = 28;
        std::vector<unsigned char> rgba;
        wb::renderMaterialTile(material_, width, height, rgba);
        QImage image(rgba.data(), width, height, width * 4, QImage::Format_RGBA8888);
        image = image.copy();
        double total = 0.0;
        int samples = 0;
        for (int y = 0; y < height; y += 4) {
            const unsigned char* line = image.constScanLine(y);
            for (int x = 0; x < width; x += 4) {
                const unsigned char* px = line + x * 4;
                total += (0.2126 * px[0] + 0.7152 * px[1] + 0.0722 * px[2]) / 255.0;
                ++samples;
            }
        }
        const double luminance = samples > 0 ? total / samples : 0.5;
        // The cache outlives any one window, so the result is always stored; a
        // window closed before it lands just has no watcher left to repaint.
        QObject* target = QCoreApplication::instance();
        if (!target) return;
        QMetaObject::invokeMethod(
            target,
            [key = key_, image, luminance]() {
                MaterialTileCache& cache = materialTileCache();
                cache.pending.remove(key);
                MaterialTile tile;
                tile.pixmap = QPixmap::fromImage(image);
                tile.luminance = luminance;
                cache.tiles.insert(key, tile);
                auto& watchers = materialTileWatchers();
                for (int i = watchers.size() - 1; i >= 0; --i) {
                    if (watchers[i]) watchers[i]->update();
                    else watchers.removeAt(i);
                }
            },
            Qt::QueuedConnection);
    }

private:
    quint64 key_;
    wb::Material material_;
};

/// Looks up a material's flat tile. A missing tile is scheduled on the thread
/// pool and an empty tile is returned at once, so the card opens without
/// waiting for the texture maths; the buttons repaint when the job finishes.
MaterialTile materialTileFor(const wb::Material& material)
{
    MaterialTileCache& cache = materialTileCache();
    const quint64 key = materialTileKey(material);
    const auto found = cache.tiles.constFind(key);
    if (found != cache.tiles.constEnd()) return found.value();
    if (!cache.pending.contains(key)) {
        cache.pending.insert(key);
        QThreadPool::globalInstance()->start(new MaterialTileJob(key, material));
    }
    return MaterialTile{};
}

/// A solid colour chip that fills its whole box: the colour shows up to the
/// edge, and the hover or checked ring sits right on that edge instead of
/// around a smaller square with empty space in between.
class SolidColorButton : public QPushButton {
public:
    explicit SolidColorButton(QWidget* parent) : QPushButton(parent) {}

    void setColor(const QColor& color)
    {
        color_ = color;
        update();
    }

protected:
    void enterEvent(QEnterEvent* event) override
    {
        QPushButton::enterEvent(event);
        update();
    }
    void leaveEvent(QEvent* event) override
    {
        QPushButton::leaveEvent(event);
        update();
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        const UiColors& colors = uiColors();
        const double inset = isChecked() ? 1.0 : 0.5;
        const QRectF box = QRectF(rect()).adjusted(inset, inset, -inset, -inset);
        painter.setPen(Qt::NoPen);
        painter.setBrush(color_);
        painter.drawRoundedRect(box, 4.0, 4.0);
        if (isChecked())
            painter.setPen(QPen(colors.accent, 2.0));
        else if (underMouse())
            painter.setPen(QPen(colors.accent, 1.0));
        else
            painter.setPen(QPen(color_.darker(135), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(box, 4.0, 4.0);
    }

private:
    QColor color_{220, 220, 218};
};

/// A finish button whose background is the finish itself, with the name over
/// it. Set kTextureBackgrounds to false to go back to the flat tinted buttons
/// with a small swatch icon.
constexpr bool kTextureBackgrounds = true;

class MaterialTextureButton : public QPushButton {
public:
    MaterialTextureButton(const wb::Material& material, const QString& text,
                          QWidget* parent)
        : QPushButton(text, parent), material_(material)
    {
        setAttribute(Qt::WA_Hover, true);
        materialTileWatchers().append(this);
        // Start the render as soon as the button exists, so the texture is
        // usually ready before the card is opened.
        materialTileFor(material_);
    }

protected:
    void enterEvent(QEnterEvent* event) override
    {
        QPushButton::enterEvent(event);
        update();
    }
    void leaveEvent(QEvent* event) override
    {
        QPushButton::leaveEvent(event);
        update();
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath clip;
        clip.addRoundedRect(box, 4.0, 4.0);

        const MaterialTile tile = materialTileFor(material_);
        painter.save();
        painter.setClipPath(clip);
        if (!tile.pixmap.isNull()) {
            // Cover the whole button: keep the aspect and crop the overflow.
            const double scale =
                std::max(box.width() / tile.pixmap.width(), box.height() / tile.pixmap.height());
            const QSizeF drawn(tile.pixmap.width() * scale, tile.pixmap.height() * scale);
            const QPointF topLeft(box.center().x() - drawn.width() * 0.5,
                                  box.center().y() - drawn.height() * 0.5);
            painter.drawPixmap(QRectF(topLeft, drawn), tile.pixmap, QRectF(tile.pixmap.rect()));
        } else {
            painter.fillRect(rect(), uiColors().control);
        }
        if (isChecked())
            painter.fillRect(rect(), QColor(0, 0, 0, 24));
        else if (underMouse())
            painter.fillRect(rect(), QColor(255, 255, 255, 28));
        painter.restore();

        const UiColors& colors = uiColors();
        painter.setBrush(Qt::NoBrush);
        if (isChecked())
            painter.setPen(QPen(colors.accent, 2.0));
        else if (underMouse())
            painter.setPen(QPen(colors.accent, 1.0));
        else
            painter.setPen(QPen(colors.softBorder, 1.0));
        painter.drawPath(clip);

        // The name sits on a small rounded pill that hugs the text, so a mixed
        // texture (checker, bricks, stripes) cannot leave the letters on a
        // patch of the same tone. The pill takes the darker or lighter tone
        // that contrasts with the texture's average brightness, which is
        // cached with the tile instead of being sampled on every repaint.
        const bool lightText = tile.luminance < 0.5;
        const QColor ink = lightText ? QColor(250, 247, 240) : QColor(38, 30, 22);
        const QColor pill = lightText ? QColor(24, 22, 20, 200) : QColor(250, 247, 240, 228);
        QFont textFont = font();
        textFont.setPixelSize(12);
        textFont.setWeight(QFont::DemiBold);
        const QFontMetricsF metrics(textFont);
        const QString label = text();
        const double pillHeight = 18.0;
        const double pillWidth =
            std::min(metrics.horizontalAdvance(label) + 12.0, box.width() - 8.0);
        const QRectF pillBox(box.left() + 5.0, box.center().y() - pillHeight * 0.5,
                             pillWidth, pillHeight);
        painter.setPen(Qt::NoPen);
        painter.setBrush(pill);
        painter.drawRoundedRect(pillBox, 4.0, 4.0);
        painter.setFont(textFont);
        painter.setPen(ink);
        painter.drawText(pillBox.adjusted(6.0, 0.0, -6.0, 0.0),
                         Qt::AlignVCenter | Qt::AlignLeft, label);
    }

private:
    wb::Material material_;
};

/// The style key a material choice uses for its tinted background. Colour
/// swatches have none: they show the colour itself and sit on the card.
QString toneFor(const wb::Material& material)
{
    if (material.kind == wb::Material::Kind::None) return QStringLiteral("plain");
    if (material.kind != wb::Material::Kind::Finish) return QString();
    switch (material.finish) {
    case wb::FaceFinish::Oak: return QStringLiteral("oak");
    case wb::FaceFinish::Walnut: return QStringLiteral("walnut");
    case wb::FaceFinish::Pine: return QStringLiteral("pine");
    case wb::FaceFinish::Mahogany: return QStringLiteral("mahogany");
    case wb::FaceFinish::Brick: return QStringLiteral("brick");
    case wb::FaceFinish::Concrete: return QStringLiteral("concrete");
    case wb::FaceFinish::Checker: return QStringLiteral("checker");
    case wb::FaceFinish::Stripes: return QStringLiteral("stripes");
    case wb::FaceFinish::Herringbone: return QStringLiteral("herringbone");
    default: return QString();
    }
}

QIcon swatchFor(const wb::Material& material)
{
    if (material.kind == wb::Material::Kind::Color) return colorSwatch(material.color);
    return finishSwatch(material.kind == wb::Material::Kind::Finish ? material.finish
                                                                   : wb::FaceFinish::Plain);
}

/// The flat colours the palette offers. Names are the tooltips, translated.
struct ColorEntry {
    const char* name;
    double r;
    double g;
    double b;
};

const ColorEntry kColors[] = {
    {"White", 0.94, 0.94, 0.92},   {"Stone", 0.80, 0.79, 0.76},
    {"Graphite", 0.32, 0.34, 0.37}, {"Red", 0.78, 0.27, 0.22},
    {"Ochre", 0.85, 0.63, 0.25},   {"Green", 0.31, 0.56, 0.35},
    {"Blue", 0.24, 0.42, 0.67},    {"Teal", 0.18, 0.53, 0.55},
};

}  // namespace

void FinishPanel::applyStyle()
{
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#finishPanel { background: @panel; border: 1px solid @panelBorder; "
        "border-radius: 6px; }"
        "QLabel#finishTitle { color: @ink; font-size: 14px; font-weight: 700; }"
        "QLabel#finishCategory { color: @muted; font-size: 11px; font-weight: 700; }"
        "QLabel#finishPreviewName { color: @ink; font-size: 13px; font-weight: 600; }"
        "QFrame#finishDivider { background: @softBorder; border: none; }"
        "QLabel#finishStatus { color: @ink; font-size: 11px; font-weight: 600;"
        " background: @control; border: 1px solid @border; border-radius: 4px;"
        " padding: 4px 8px; }"
        "QLabel#finishHint { color: @hint; font-size: 11px; }"
        "QPushButton { background: @control; border: 1px solid @border; border-radius: 5px; "
        "color: @controlText; padding: 4px 8px; text-align: left; font-size: 12px; }"
        "QPushButton:hover { background: @hover; border: 1px solid @panelBorder; }"
        "QPushButton:checked { background: @selected; border: 1px solid @accent;"
        " color: @accent; font-weight: 600; }"
        // Each finish option carries a tint of its own texture, so the card reads
        // at a glance instead of nine identical grey buttons.
        "QPushButton[tone=\"plain\"] { background: #ecece9; color: #333a45; }"
        "QPushButton[tone=\"plain\"]:hover { background: #e2e2de; color: #333a45; }"
        "QPushButton[tone=\"plain\"]:checked { background: #e6e6e1; color: #333a45; }"
        "QPushButton[tone=\"oak\"] { background: #ecd9bd; color: #4a341d; }"
        "QPushButton[tone=\"oak\"]:hover { background: #e3cba8; color: #4a341d; }"
        "QPushButton[tone=\"oak\"]:checked { background: #e8d0ad; color: #4a341d; }"
        "QPushButton[tone=\"walnut\"] { background: #c9ad92; color: #2f1d0f; }"
        "QPushButton[tone=\"walnut\"]:hover { background: #bd9d7f; color: #2f1d0f; }"
        "QPushButton[tone=\"walnut\"]:checked { background: #c3a283; color: #2f1d0f; }"
        "QPushButton[tone=\"pine\"] { background: #f4e6c8; color: #5a431d; }"
        "QPushButton[tone=\"pine\"]:hover { background: #ebd9b1; color: #5a431d; }"
        "QPushButton[tone=\"pine\"]:checked { background: #efddb7; color: #5a431d; }"
        "QPushButton[tone=\"mahogany\"] { background: #dbaa96; color: #4a1e12; }"
        "QPushButton[tone=\"mahogany\"]:hover { background: #d0967e; color: #4a1e12; }"
        "QPushButton[tone=\"mahogany\"]:checked { background: #d59f87; color: #4a1e12; }"
        "QPushButton[tone=\"brick\"] { background: #e3b9aa; color: #4a1f13; }"
        "QPushButton[tone=\"brick\"]:hover { background: #d9a794; color: #4a1f13; }"
        "QPushButton[tone=\"brick\"]:checked { background: #dea996; color: #4a1f13; }"
        "QPushButton[tone=\"concrete\"] { background: #dadcd9; color: #333834; }"
        "QPushButton[tone=\"concrete\"]:hover { background: #cfd2ce; color: #333834; }"
        "QPushButton[tone=\"concrete\"]:checked { background: #d4d7d3; color: #333834; }"
        "QPushButton[tone=\"checker\"] { background: #474e5b; color: #f1eee5; }"
        "QPushButton[tone=\"checker\"]:hover { background: #3d444f; color: #f1eee5; }"
        "QPushButton[tone=\"checker\"]:checked { background: #414854; color: #f1eee5; }"
        "QPushButton[tone=\"stripes\"] { background: #d6e5e2; color: #1e4f52; }"
        "QPushButton[tone=\"stripes\"]:hover { background: #c5dad6; color: #1e4f52; }"
        "QPushButton[tone=\"stripes\"]:checked { background: #cde0dc; color: #1e4f52; }"
        "QPushButton[tone=\"herringbone\"] { background: #d9c4a9; color: #3b2816; }"
        "QPushButton[tone=\"herringbone\"]:hover { background: #cdb391; color: #3b2816; }"
        "QPushButton[tone=\"herringbone\"]:checked { background: #d2bb9c; color: #3b2816; }"
        "QPushButton[swatch=\"true\"] { background: transparent; border: 1px solid transparent; "
        "border-radius: 4px; padding: 0px; }"
        "QPushButton[swatch=\"true\"]:hover { background: transparent;"
        " border: 1px solid @accent; }"
        "QToolButton { border: none; color: @muted; font-size: 16px; padding: 1px 6px; }"
        "QToolButton:hover { background: @hover; border-radius: 3px; }")));
}

void FinishPanel::restyle()
{
    applyStyle();
}

FinishPanel::FinishPanel(QWidget* parent)
    : QWidget(parent)
{
    setMinimumWidth(235);
    setMaximumWidth(420);
    setObjectName(QStringLiteral("finishPanel"));
    setAttribute(Qt::WA_StyledBackground, true);
    applyStyle();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 10, 12, 12);
    layout->setSpacing(6);

    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel(tr("Materials"), this);
    title->setObjectName(QStringLiteral("finishTitle"));
    auto* collapse = new QToolButton(this);
    collapse->setText(QStringLiteral("−"));
    collapse->setToolTip(tr("Minimize materials"));
    collapse->setAccessibleName(tr("Minimize materials"));
    connect(collapse, &QToolButton::clicked, this, &FinishPanel::collapseRequested);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(collapse);
    layout->addLayout(header);

    auto* separator = new QFrame(this);
    separator->setObjectName(QStringLiteral("finishDivider"));
    separator->setFrameShape(QFrame::NoFrame);
    separator->setAttribute(Qt::WA_StyledBackground, true);
    separator->setFixedHeight(1);
    layout->addWidget(separator);

    const auto addDivider = [this, layout]() {
        auto* line = new QFrame(this);
        line->setObjectName(QStringLiteral("finishDivider"));
        line->setFrameShape(QFrame::NoFrame);
        line->setAttribute(Qt::WA_StyledBackground, true);
        line->setFixedHeight(1);
        layout->addWidget(line);
    };

    // --- Preview sphere -----------------------------------------------------
    // Hovering any swatch shows its texture on this sphere, so the finishes
    // can be compared before one is applied.
    auto* previewRow = new QHBoxLayout();
    previewRow->setContentsMargins(0, 0, 0, 0);
    previewRow->setSpacing(10);
    auto* preview = new MaterialSpherePreview(this);
    preview->setObjectName(QStringLiteral("materialPreview"));
    preview->setFixedSize(76, 76);
    preview_ = preview;
    previewRow->addWidget(preview, 0, Qt::AlignVCenter);
    auto* previewLabels = new QVBoxLayout();
    previewLabels->setContentsMargins(0, 0, 0, 0);
    previewLabels->setSpacing(2);
    auto* previewCaption = new QLabel(tr("Preview"), this);
    previewCaption->setObjectName(QStringLiteral("finishCategory"));
    previewName_ = new QLabel(this);
    previewName_->setObjectName(QStringLiteral("finishPreviewName"));
    auto* previewHint = new QLabel(tr("Hover a swatch to preview."), this);
    previewHint->setObjectName(QStringLiteral("finishHint"));
    previewHint->setWordWrap(true);
    previewLabels->addStretch(1);
    previewLabels->addWidget(previewCaption);
    previewLabels->addWidget(previewName_);
    previewLabels->addWidget(previewHint);
    previewLabels->addStretch(1);
    previewRow->addLayout(previewLabels, 1);
    layout->addLayout(previewRow);
    layout->addSpacing(16);
    addDivider();

    choices_ = new QButtonGroup(this);
    choices_->setExclusive(true);

    // --- Colors -------------------------------------------------------------
    auto* colorsLabel = new QLabel(tr("Colors"), this);
    colorsLabel->setObjectName(QStringLiteral("finishCategory"));
    layout->addWidget(colorsLabel);

    auto* colors = new QGridLayout();
    colors->setContentsMargins(0, 0, 0, 0);
    colors->setHorizontalSpacing(4);
    colors->setVerticalSpacing(4);
    for (int i = 0; i < static_cast<int>(sizeof(kColors) / sizeof(kColors[0])); ++i) {
        const ColorEntry& entry = kColors[i];
        auto* button = addSwatch(
            QStringLiteral("materialColor%1").arg(i), QString(),
            wb::Material::colorOf(wb::Vec3(entry.r, entry.g, entry.b)), tr(entry.name));
        button->setFixedSize(26, 26);
        colors->addWidget(button, i / 4, i % 4);
    }
    customButton_ = new QPushButton(this);
    customButton_->setObjectName(QStringLiteral("materialColorCustom"));
    customButton_->setFocusPolicy(Qt::NoFocus);
    customButton_->setCursor(Qt::PointingHandCursor);
    customButton_->setToolTip(tr("Pick a custom colour."));
    customButton_->setProperty("swatch", true);
    // The button is as tall as the two colour rows and exactly as wide as the
    // tile it holds, so the hover ring sits on the tile and not around an
    // empty box.
    customButton_->setFixedSize(82, 56);
    customButton_->setIconSize(QSize(80, 54));
    customButton_->setIcon(customSwatchIcon(nullptr, QSize(80, 54)));
    customButton_->installEventFilter(this);
    customButton_->setCheckable(false);
    colors->addWidget(customButton_, 0, 4, 2, 2, Qt::AlignCenter);

    lastColorButton_ = new SolidColorButton(this);
    lastColorButton_->setObjectName(QStringLiteral("materialColorCustomLast"));
    lastColorButton_->setCheckable(true);
    lastColorButton_->setFocusPolicy(Qt::NoFocus);
    lastColorButton_->setCursor(Qt::PointingHandCursor);
    lastColorButton_->setToolTip(tr("Apply the last custom colour."));
    lastColorButton_->setFixedSize(26, 26);
    lastColorButton_->installEventFilter(this);
    lastColorButton_->setVisible(false);
    choices_->addButton(lastColorButton_);
    colors->addWidget(lastColorButton_, 0, 6, 2, 1, Qt::AlignCenter);
    colors->setColumnStretch(6, 0);

    layout->addLayout(colors);
    connect(customButton_, &QPushButton::clicked, this, [this] {
        openColorPicker();
        checkOnly(active_);
    });
    connect(lastColorButton_, &QPushButton::clicked, this, [this] {
        if (!hasCustomColor_) return;
        setActiveMaterial(customMaterial_);
        emit materialRequested(customMaterial_);
        checkOnly(customMaterial_);
    });
    customButton_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(customButton_, &QWidget::customContextMenuRequested, this, [this](const QPoint&) {
        openColorPicker();
        checkOnly(active_);
    });
    addDivider();

    // --- Woods --------------------------------------------------------------
    auto* woodsLabel = new QLabel(tr("Wood"), this);
    woodsLabel->setObjectName(QStringLiteral("finishCategory"));
    layout->addWidget(woodsLabel);

    auto* woods = new QGridLayout();
    woods->setContentsMargins(0, 0, 0, 0);
    woods->setHorizontalSpacing(6);
    woods->setVerticalSpacing(6);

    auto* oak = addSwatch(QStringLiteral("materialOak"), tr("Oak"),
                          wb::Material::finishOf(wb::FaceFinish::Oak),
                          tr("Give the selection a procedural oak board."));
    auto* walnut = addSwatch(QStringLiteral("materialWalnut"), tr("Walnut"),
                             wb::Material::finishOf(wb::FaceFinish::Walnut),
                             tr("Give the selection a procedural walnut board."));
    auto* pine = addSwatch(QStringLiteral("materialPine"), tr("Pine"),
                           wb::Material::finishOf(wb::FaceFinish::Pine),
                           tr("Give the selection a procedural pine board."));
    auto* mahogany = addSwatch(QStringLiteral("materialMahogany"), tr("Mahogany"),
                               wb::Material::finishOf(wb::FaceFinish::Mahogany),
                               tr("Give the selection a procedural mahogany board."));
    for (QPushButton* button : {oak, walnut, pine, mahogany}) {
        button->setIconSize(QSize(18, 18));
        button->setMinimumHeight(30);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    woods->addWidget(oak, 0, 0);
    woods->addWidget(walnut, 0, 1);
    woods->addWidget(pine, 1, 0);
    woods->addWidget(mahogany, 1, 1);
    woods->setColumnStretch(0, 1);
    woods->setColumnStretch(1, 1);
    layout->addLayout(woods);
    addDivider();

    // --- Surfaces -----------------------------------------------------------
    auto* surfacesLabel = new QLabel(tr("Surfaces"), this);
    surfacesLabel->setObjectName(QStringLiteral("finishCategory"));
    layout->addWidget(surfacesLabel);

    auto* surfaces = new QGridLayout();
    surfaces->setContentsMargins(0, 0, 0, 0);
    surfaces->setHorizontalSpacing(6);
    surfaces->setVerticalSpacing(6);

    // Plain stays beside the surfaces because it is the absence of one, and it
    // keeps the object names the old two-choice card used.
    auto* plain = addSwatch(QStringLiteral("finishPlain"), tr("Plain"), wb::Material::none(),
                            tr("Clear the fill and go back to the face's own colour."));
    auto* brick = addSwatch(QStringLiteral("materialBrick"), tr("Brick"),
                            wb::Material::finishOf(wb::FaceFinish::Brick),
                            tr("Give the selection a procedural brick wall."));
    auto* concrete = addSwatch(QStringLiteral("materialConcrete"), tr("Concrete"),
                               wb::Material::finishOf(wb::FaceFinish::Concrete),
                               tr("Give the selection a procedural concrete surface."));
    for (QPushButton* button : {plain, brick, concrete}) {
        button->setIconSize(QSize(18, 18));
        button->setMinimumHeight(30);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    surfaces->addWidget(plain, 0, 0);
    surfaces->addWidget(brick, 0, 1);
    surfaces->addWidget(concrete, 1, 0);
    surfaces->setColumnStretch(0, 1);
    surfaces->setColumnStretch(1, 1);
    layout->addLayout(surfaces);
    addDivider();

    // --- Patterns -----------------------------------------------------------
    auto* patternsLabel = new QLabel(tr("Patterns"), this);
    patternsLabel->setObjectName(QStringLiteral("finishCategory"));
    layout->addWidget(patternsLabel);

    auto* patterns = new QGridLayout();
    patterns->setContentsMargins(0, 0, 0, 0);
    patterns->setHorizontalSpacing(6);
    patterns->setVerticalSpacing(6);

    auto* checker = addSwatch(QStringLiteral("materialChecker"), tr("Checker"),
                              wb::Material::finishOf(wb::FaceFinish::Checker),
                              tr("Give the selection a charcoal and bone checkerboard."));
    auto* stripes = addSwatch(QStringLiteral("materialStripes"), tr("Stripes"),
                              wb::Material::finishOf(wb::FaceFinish::Stripes),
                              tr("Give the selection diagonal teal stripes."));
    auto* herringbone = addSwatch(QStringLiteral("materialHerringbone"), tr("Herringbone"),
                                  wb::Material::finishOf(wb::FaceFinish::Herringbone),
                                  tr("Give the selection a herringbone parquet."));
    for (QPushButton* button : {checker, stripes, herringbone}) {
        button->setIconSize(QSize(18, 18));
        button->setMinimumHeight(30);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    patterns->addWidget(checker, 0, 0);
    patterns->addWidget(stripes, 0, 1);
    patterns->addWidget(herringbone, 1, 0);
    patterns->setColumnStretch(0, 1);
    patterns->setColumnStretch(1, 1);
    layout->addLayout(patterns);
    addDivider();

    // --- Grain --------------------------------------------------------------
    // A grain direction can live on the group or component, or on the selected
    // faces alone. The scope combo chooses which one the direction combo edits.
    auto* grainLabel = new QLabel(tr("Grain"), this);
    grainLabel->setObjectName(QStringLiteral("finishCategory"));
    layout->addWidget(grainLabel);

    auto* grainRow = new QHBoxLayout();
    grainRow->setContentsMargins(0, 0, 0, 0);
    grainRow->setSpacing(4);

    grainScope_ = new QComboBox(this);
    grainScope_->setObjectName(QStringLiteral("materialGrainScope"));
    grainScope_->setFocusPolicy(Qt::NoFocus);
    grainScope_->setToolTip(tr("Where the grain choice applies: the group or component, or only "
                               "the selected faces."));
    grainScope_->addItem(tr("Object"), 0);
    grainScope_->addItem(tr("This face"), 1);
    grainRow->addWidget(grainScope_);

    grain_ = new QComboBox(this);
    grain_->setObjectName(QStringLiteral("materialGrain"));
    grain_->setFocusPolicy(Qt::NoFocus);
    grain_->setToolTip(tr("Which way the grain runs through the selected group or component. "
                          "Auto follows the shape."));
    grain_->addItem(tr("Auto"), 0);
    grain_->addItem(tr("Along X"), 1);
    grain_->addItem(tr("Along Y"), 2);
    grain_->addItem(tr("Along Z"), 3);
    grainRow->addWidget(grain_);
    layout->addLayout(grainRow);
    connect(grainScope_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) { updateGrainDirection(); });
    connect(grain_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        const wb::Vec3 direction = grainAxis(grain_->itemData(index).toInt());
        const bool faceOnly = grainScope_ && grainScope_->currentData().toInt() == 1;
        if (faceOnly)
            emit faceGrainRequested(direction);
        else
            emit grainRequested(direction);
    });

    status_ = new QLabel(this);
    status_->setObjectName(QStringLiteral("finishStatus"));
    status_->setWordWrap(true);
    layout->addWidget(status_);

    hint_ = new QLabel(tr("Click a swatch to fill the selection, and the Paint tool paints faces "
                          "with it."),
                       this);
    hint_->setObjectName(QStringLiteral("finishHint"));
    hint_->setWordWrap(true);
    layout->addWidget(hint_);

    setActiveMaterial(wb::Material::none());
    setDocument(wb::Document());
}

void FinishPanel::openColorPicker()
{
    if (!picker_) {
        auto* picker = new ColorPickerWidget(this);
        picker->onPick = [this](const QColor& color) { applyCustomColor(color); };
        picker_ = picker;
    }
    static_cast<ColorPickerWidget*>(picker_)->setColor(
        hasCustomColor_ ? QColor::fromRgbF(static_cast<float>(customMaterial_.color.x),
                                          static_cast<float>(customMaterial_.color.y),
                                          static_cast<float>(customMaterial_.color.z))
                        : QColor::fromHsvF(0.58, 0.6, 0.75));
    const QPoint anchor = customButton_->mapToGlobal(QPoint(customButton_->width(),
                                                           customButton_->height()));
    QPoint pos(anchor.x() - picker_->width(), anchor.y() + 6);
    if (const QScreen* screen = QGuiApplication::screenAt(anchor)) {
        const QRect area = screen->availableGeometry();
        pos.setX(std::clamp(pos.x(), area.left(), area.right() - picker_->width()));
        if (pos.y() + picker_->height() > area.bottom())
            pos.setY(anchor.y() - customButton_->height() - picker_->height() - 6);
    }
    picker_->move(pos);
    picker_->show();
    picker_->setFocus();
}

void FinishPanel::applyCustomColor(const QColor& color)
{
    const wb::Vec3 rgb(color.redF(), color.greenF(), color.blueF());
    customMaterial_ = wb::Material::colorOf(rgb);
    hasCustomColor_ = true;
    bool found = false;
    for (auto& swatch : swatches_) {
        if (swatch.second == lastColorButton_) {
            swatch.first = customMaterial_;
            found = true;
            break;
        }
    }
    if (!found && lastColorButton_) swatches_.emplace_back(customMaterial_, lastColorButton_);
    if (lastColorButton_) {
        if (auto* chip = dynamic_cast<SolidColorButton*>(lastColorButton_))
            chip->setColor(QColor(static_cast<int>(rgb.x * 255.0 + 0.5),
                                  static_cast<int>(rgb.y * 255.0 + 0.5),
                                  static_cast<int>(rgb.z * 255.0 + 0.5)));
        lastColorButton_->setVisible(true);
    }
    setActiveMaterial(customMaterial_);
    emit materialRequested(customMaterial_);
}

QPushButton* FinishPanel::addSwatch(const QString& objectName, const QString& text,
                                    const wb::Material& material, const QString& tooltip)
{
    QPushButton* button = nullptr;
    if (material.kind == wb::Material::Kind::Color) {
        auto* chip = new SolidColorButton(this);
        chip->setColor(QColor(static_cast<int>(material.color.x * 255.0 + 0.5),
                              static_cast<int>(material.color.y * 255.0 + 0.5),
                              static_cast<int>(material.color.z * 255.0 + 0.5)));
        button = chip;
    } else if (kTextureBackgrounds) {
        button = new MaterialTextureButton(material, text, this);
    } else {
        button = new QPushButton(swatchFor(material), text, this);
        const QString tone = toneFor(material);
        if (!tone.isEmpty()) button->setProperty("tone", tone);
    }
    button->setObjectName(objectName);
    button->setCheckable(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setCursor(Qt::PointingHandCursor);
    button->setToolTip(tooltip);
    button->installEventFilter(this);
    choices_->addButton(button);
    swatches_.emplace_back(material, button);

    connect(button, &QPushButton::clicked, this, [this, material] {
        // The swatch is the choice either way: with a selection it fills it,
        // and with none it still arms the Paint tool.
        setActiveMaterial(material);
        emit materialRequested(material);
    });
    return button;
}

void FinishPanel::checkOnly(const wb::Material& material)
{
    // Clearing the checked state means going through the group with exclusivity
    // off: an exclusive group will not let the last button be unchecked.
    choices_->setExclusive(false);
    for (const auto& swatch : swatches_)
        swatch.second->setChecked(swatch.first == material);
    choices_->setExclusive(true);
}

void FinishPanel::setActiveMaterial(const wb::Material& material)
{
    active_ = material;
    checkOnly(material);
    showPreview(material);
}

void FinishPanel::showPreview(const wb::Material& material)
{
    if (preview_) static_cast<MaterialSpherePreview*>(preview_)->setMaterial(material);
    if (!previewName_) return;
    switch (material.kind) {
    case wb::Material::Kind::Color:
        previewName_->setText(tr("Colour"));
        break;
    case wb::Material::Kind::Finish:
        switch (material.finish) {
        case wb::FaceFinish::Oak: previewName_->setText(tr("Oak")); break;
        case wb::FaceFinish::Walnut: previewName_->setText(tr("Walnut")); break;
        case wb::FaceFinish::Pine: previewName_->setText(tr("Pine")); break;
        case wb::FaceFinish::Mahogany: previewName_->setText(tr("Mahogany")); break;
        case wb::FaceFinish::Brick: previewName_->setText(tr("Brick")); break;
        case wb::FaceFinish::Concrete: previewName_->setText(tr("Concrete")); break;
        case wb::FaceFinish::Checker: previewName_->setText(tr("Checker")); break;
        case wb::FaceFinish::Stripes: previewName_->setText(tr("Stripes")); break;
        case wb::FaceFinish::Herringbone: previewName_->setText(tr("Herringbone")); break;
        case wb::FaceFinish::Plain:
        default: previewName_->setText(tr("Plain")); break;
        }
        break;
    case wb::Material::Kind::None:
    default:
        previewName_->setText(tr("Plain"));
        break;
    }
}

bool FinishPanel::eventFilter(QObject* watched, QEvent* event)
{
    if (preview_ && (event->type() == QEvent::Enter || event->type() == QEvent::Leave)) {
        if (event->type() == QEvent::Enter) {
            for (const auto& swatch : swatches_) {
                if (swatch.second == watched) {
                    showPreview(swatch.first);
                    break;
                }
            }
        } else {
            showPreview(active_);
        }
    }
    return QWidget::eventFilter(watched, event);
}

void FinishPanel::clearActiveMaterial()
{
    choices_->setExclusive(false);
    for (const auto& swatch : swatches_) swatch.second->setChecked(false);
    choices_->setExclusive(true);
}

void FinishPanel::updateGrainDirection()
{
    const bool faceOnly = grainScope_ && grainScope_->currentData().toInt() == 1;
    const bool enabled = !grainFaces_.empty() && (faceOnly || grainAnyGrouped_);

    // Mixed directions fall back to Auto rather than promising one direction for
    // all the selected faces.
    bool haveGrain = false;
    wb::Vec3 direction(0.0);
    if (enabled) {
        for (std::size_t i = 0; i < grainFaces_.size(); ++i) {
            if (!faceOnly && !grainGroupedFaces_[i]) continue;
            const wb::Vec3 current = faceOnly ? grainOverrides_[i] : grainObject_[i];
            if (!haveGrain) {
                haveGrain = true;
                direction = current;
            } else if (!(current == direction)) {
                direction = wb::Vec3(0.0);
            }
        }
    }
    {
        const QSignalBlocker blocker(grain_);
        grain_->setCurrentIndex(grain_->findData(grainCode(direction)));
    }
    grain_->setEnabled(enabled);
    if (faceOnly) {
        grain_->setToolTip(tr("Which way the grain runs through the selected faces. Auto follows "
                              "the group or shape."));
    } else {
        grain_->setToolTip(enabled ? tr("Which way the grain runs through the selected group or "
                                        "component. Auto follows the shape.")
                                   : tr("Group the faces or make a component to choose their grain."));
    }
}

void FinishPanel::setDocument(const wb::Document& document)
{
    const wb::Mesh& mesh = document.mesh();
    const std::vector<int>& faces = document.selection().faces;

    int total = 0;
    int plain = 0;
    int coloured = 0;
    int finishes[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
    bool haveColor = false;
    bool mixedColors = false;
    wb::Vec3 firstColor{1.0};
    for (int face : faces) {
        if (face < 0 || face >= mesh.faceCount()) continue;
        ++total;

        const wb::FaceFinish finish = mesh.faceFinish(face);
        if (finish != wb::FaceFinish::Plain) {
            ++finishes[static_cast<int>(finish)];
        } else if (mesh.hasFaceColor(face)) {
            ++coloured;
            const wb::Vec3 color = mesh.faceColor(face);
            if (!haveColor) {
                haveColor = true;
                firstColor = color;
            } else if (!(color == firstColor)) {
                mixedColors = true;
            }
        } else {
            ++plain;
        }
    }

    // Cache the selected faces' object and face-grain directions so changing
    // the scope combo can read them back without another document scan.
    std::vector<int> selectedFaces;
    std::vector<wb::Vec3> objectDirections;
    std::vector<wb::Vec3> overrides;
    std::vector<char> groupedFlags;
    bool anyGrouped = false;
    for (int face : faces) {
        if (face < 0 || face >= mesh.faceCount()) continue;
        selectedFaces.push_back(face);
        objectDirections.push_back(document.grainForFace(face));
        overrides.push_back(document.faceGrainOverride(face));
        const char grouped = document.faceIsGrouped(face) ? 1 : 0;
        groupedFlags.push_back(grouped);
        anyGrouped = anyGrouped || grouped != 0;
    }
    const bool selectionChanged = grainFaces_ != selectedFaces;
    grainFaces_ = std::move(selectedFaces);
    grainObject_ = std::move(objectDirections);
    grainOverrides_ = std::move(overrides);
    grainGroupedFaces_ = std::move(groupedFlags);
    grainAnyGrouped_ = anyGrouped;

    if (grainScope_) {
        bool anyOverride = false;
        for (const wb::Vec3& grain : grainOverrides_)
            if (glm::length(grain) > wb::kGeometryEpsilon) anyOverride = true;
        const QSignalBlocker blocker(grainScope_);
        int scope = grainScope_->currentData().toInt();
        if (selectionChanged) scope = anyOverride ? 1 : 0;
        const int index = grainScope_->findData(scope);
        grainScope_->setCurrentIndex(index >= 0 ? index : 0);
        grainScope_->setEnabled(!grainFaces_.empty());
    }
    updateGrainDirection();

    if (total == 0) {
        status_->setText(tr("Select faces to fill."));
        return;
    }
    if (plain == total) {
        status_->setText(tr("Plain · %n face(s)", nullptr, total));
    } else if (finishes[static_cast<int>(wb::FaceFinish::Oak)] == total) {
        status_->setText(tr("Oak · %n face(s)", nullptr, total));
    } else if (finishes[static_cast<int>(wb::FaceFinish::Walnut)] == total) {
        status_->setText(tr("Walnut · %n face(s)", nullptr, total));
    } else if (finishes[static_cast<int>(wb::FaceFinish::Pine)] == total) {
        status_->setText(tr("Pine · %n face(s)", nullptr, total));
    } else if (finishes[static_cast<int>(wb::FaceFinish::Mahogany)] == total) {
        status_->setText(tr("Mahogany · %n face(s)", nullptr, total));
    } else if (finishes[static_cast<int>(wb::FaceFinish::Brick)] == total) {
        status_->setText(tr("Brick · %n face(s)", nullptr, total));
    } else if (finishes[static_cast<int>(wb::FaceFinish::Concrete)] == total) {
        status_->setText(tr("Concrete · %n face(s)", nullptr, total));
    } else if (finishes[static_cast<int>(wb::FaceFinish::Checker)] == total) {
        status_->setText(tr("Checker · %n face(s)", nullptr, total));
    } else if (finishes[static_cast<int>(wb::FaceFinish::Stripes)] == total) {
        status_->setText(tr("Stripes · %n face(s)", nullptr, total));
    } else if (finishes[static_cast<int>(wb::FaceFinish::Herringbone)] == total) {
        status_->setText(tr("Herringbone · %n face(s)", nullptr, total));
    } else if (coloured == total && !mixedColors) {
        status_->setText(tr("Colour · %n face(s)", nullptr, total));
    } else {
        status_->setText(tr("Mixed materials · %n face(s)", nullptr, total));
    }
}
