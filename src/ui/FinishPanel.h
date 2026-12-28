#pragma once

#include <QColor>
#include <QWidget>

#include <utility>
#include <vector>

#include "model/document.h"

class QComboBox;
class QLabel;
class QPushButton;
class QButtonGroup;

/// Floating card that fills the selected faces with a material, and chooses the
/// material the Paint tool applies. The swatches are grouped into Colors and
/// Textures: one flat list of every colour and finish would not say what the
/// user is looking at. The card reads the selection's materials and reports the
/// chosen one back to the shell, which owns the undo step and the redraw.
class FinishPanel : public QWidget {
    Q_OBJECT

public:
    explicit FinishPanel(QWidget* parent = nullptr);

    /// Reads the selection and says what it carries. The checked swatch stays
    /// the active material rather than following the selection: the paint tool
    /// keeps its chosen material when the selection moves on.
    void setDocument(const wb::Document& document);

    /// Checks the swatch for `material`, which is what the Paint tool applies.
    void setActiveMaterial(const wb::Material& material);
    /// Leaves every swatch unchecked without forgetting the material, for a tool
    /// that is not Paint: the choice is still what Paint will apply.
    void clearActiveMaterial();
    wb::Material activeMaterial() const { return active_; }

    /// Rebuilds the panel's own stylesheet from the active theme's colours, so a
    /// theme change reaches a card that styled itself when it was built.
    void restyle();

signals:
    void collapseRequested();
    /// The user asked for every selected face to take `material`, and for the
    /// Paint tool to use it from now on.
    void materialRequested(wb::Material material);
    /// The user chose which way the wood grain runs through the selected group
    /// or component. A zero vector means "follow the shape".
    void grainRequested(wb::Vec3 direction);
    /// The user chose a grain direction stored only on the selected faces. A
    /// zero vector clears those overrides and lets the object decide again.
    void faceGrainRequested(wb::Vec3 direction);

protected:
    /// Hovering a swatch shows its material on the preview sphere; leaving
    /// puts the active material back.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void applyStyle();
    void showPreview(const wb::Material& material);
    void openColorPicker();
    void applyCustomColor(const QColor& color);
    void updateGrainDirection();
    QPushButton* addSwatch(const QString& objectName, const QString& text,
                           const wb::Material& material, const QString& tooltip);
    void checkOnly(const wb::Material& material);

    QLabel* status_ = nullptr;
    QLabel* hint_ = nullptr;
    QWidget* preview_ = nullptr;
    QLabel* previewName_ = nullptr;
    QWidget* picker_ = nullptr;
    QPushButton* customButton_ = nullptr;
    QPushButton* lastColorButton_ = nullptr;
    wb::Material customMaterial_;
    bool hasCustomColor_ = false;
    QComboBox* grainScope_ = nullptr;
    QComboBox* grain_ = nullptr;
    std::vector<int> grainFaces_;
    std::vector<wb::Vec3> grainObject_;
    std::vector<wb::Vec3> grainOverrides_;
    std::vector<char> grainGroupedFaces_;
    bool grainAnyGrouped_ = false;
    QButtonGroup* choices_ = nullptr;
    std::vector<std::pair<wb::Material, QPushButton*>> swatches_;
    wb::Material active_;
};
