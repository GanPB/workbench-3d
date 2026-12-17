#include "ScenesPanel.h"

#include "ui/AppStyle.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <string>

#include "model/document.h"

namespace {

constexpr int kIdRole = Qt::UserRole;
constexpr int kNameRole = Qt::UserRole + 1;

}  // namespace

void ScenesPanel::applyStyle()
{
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#scenesPanel { background: @panel; border: 1px solid @panelBorder; "
        "border-radius: 15px; }"
        "QLabel#scenesTitle { color: @ink; font-size: 14px; font-weight: 600; }"
        "QListWidget { background: @surface; border: 1px solid @border; border-radius: 8px; "
        "color: @ink; font-size: 12px; }"
        "QListWidget::item { padding: 1px 0; }"
        "QLabel#sceneRow { color: @ink; background: transparent; }"
        "QPushButton#addScene { background: @surface; border: 1px solid @border; "
        "border-radius: 8px; color: @ink; font-size: 12px; padding: 5px 10px; }"
        "QPushButton#addScene:hover { background: @hover; }"
        "QToolButton { border: none; color: @muted; font-size: 13px; padding: 1px 4px; }"
        "QToolButton:hover { background: @hover; border-radius: 4px; color: @ink; }")));
}

void ScenesPanel::restyle()
{
    applyStyle();
}

ScenesPanel::ScenesPanel(QWidget* parent)
    : QWidget(parent)
{
    setMinimumWidth(235);
    setMaximumWidth(420);
    setObjectName(QStringLiteral("scenesPanel"));
    setAttribute(Qt::WA_StyledBackground, true);
    applyStyle();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(8);

    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel(tr("Scenes"), this);
    title->setObjectName(QStringLiteral("scenesTitle"));
    auto* collapse = new QToolButton(this);
    collapse->setText(QStringLiteral("−"));
    collapse->setToolTip(tr("Minimize scenes"));
    collapse->setAccessibleName(tr("Minimize scenes"));
    connect(collapse, &QToolButton::clicked, this, &ScenesPanel::collapseRequested);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(collapse);
    layout->addLayout(header);

    auto* separator = new QFrame(this);
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Plain);
    layout->addWidget(separator);

    auto* add = new QPushButton(tr("Add scene"), this);
    add->setObjectName(QStringLiteral("addScene"));
    add->setToolTip(tr("Save the current camera view as a scene."));
    add->setAccessibleName(tr("Add scene"));
    add->setCursor(Qt::PointingHandCursor);
    connect(add, &QPushButton::clicked, this, [this] { emit addSceneRequested(); });
    layout->addWidget(add);

    list_ = new QListWidget(this);
    list_->setAlternatingRowColors(true);
    layout->addWidget(list_, 1);

    // A click restores the saved view; a double-click renames it; the row's own
    // close control removes it.
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!document_ || !item) return;
        emit sceneChosen(item->data(kIdRole).toInt());
    });

    connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!document_ || !item) return;
        const int id = item->data(kIdRole).toInt();
        const wb::Scene* scene = document_->scene(id);
        if (!scene) return;
        bool accepted = false;
        const QString name = QInputDialog::getText(
            this, tr("Rename Scene"), tr("Name:"), QLineEdit::Normal,
            QString::fromStdString(scene->name), &accepted);
        if (!accepted) return;
        const std::string wanted = name.trimmed().toStdString();
        if (wanted == scene->name) return;
        if (!document_->renameScene(id, wanted)) return;
        refresh();
        emit documentEdited();
    });
}

void ScenesPanel::setDocument(wb::Document* document)
{
    document_ = document;
    refresh();
}

void ScenesPanel::refresh()
{
    if (!list_) return;

    list_->clear();
    if (!document_) return;

    for (const wb::Scene& scene : document_->scenes()) {
        auto* item = new QListWidgetItem(list_);
        item->setData(kIdRole, scene.id);
        const QString name = QString::fromStdString(scene.name);
        item->setData(kNameRole, name);
        item->setToolTip(
            tr("Click to restore this view; double-click to rename, use × to remove."));

        auto* row = new QWidget(list_);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(6, 2, 4, 2);
        rowLayout->setSpacing(4);
        auto* label = new QLabel(name, row);
        label->setObjectName(QStringLiteral("sceneRow"));
        rowLayout->addWidget(label, 1);

        auto* remove = new QToolButton(row);
        remove->setObjectName(QStringLiteral("removeScene"));
        remove->setText(QStringLiteral("✕"));
        remove->setToolTip(tr("Remove %1").arg(name));
        remove->setAccessibleName(tr("Remove %1").arg(name));
        remove->setCursor(Qt::PointingHandCursor);
        rowLayout->addWidget(remove);
        connect(remove, &QToolButton::clicked, this, [this, id = scene.id] {
            if (!document_) return;
            if (!document_->removeScene(id)) return;
            refresh();
            emit documentEdited();
        });

        list_->setItemWidget(item, row);
    }
}
