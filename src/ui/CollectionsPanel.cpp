#include "CollectionsPanel.h"

#include "ui/AppStyle.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_set>

#include "kernel/mesh.h"
#include "model/document.h"

namespace {

constexpr int kIdRole = Qt::UserRole;
constexpr int kComponentRole = Qt::UserRole + 1;
constexpr int kNameRole = Qt::UserRole + 2;

}  // namespace

void CollectionsPanel::applyStyle()
{
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#collectionsPanel { background: @panel; border: 1px solid @panelBorder; "
        "border-radius: 15px; }"
        "QLabel#collectionsTitle { color: @ink; font-size: 14px; font-weight: 600; }"
        "QListWidget { background: @surface; border: 1px solid @border; border-radius: 8px; "
        "color: @ink; font-size: 12px; }"
        "QListWidget::item { padding: 1px 0; }"
        "QLabel#collectionRow { color: @ink; background: transparent; }"
        "QToolButton { border: none; color: @muted; font-size: 13px; padding: 1px 4px; }"
        "QToolButton:hover { background: @hover; border-radius: 4px; color: @ink; }")));
}

void CollectionsPanel::restyle()
{
    applyStyle();
}

CollectionsPanel::CollectionsPanel(QWidget* parent)
    : QWidget(parent)
{
    setMinimumWidth(235);
    setMaximumWidth(420);
    setObjectName(QStringLiteral("collectionsPanel"));
    setAttribute(Qt::WA_StyledBackground, true);
    applyStyle();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(8);

    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel(tr("Groups & Components"), this);
    title->setObjectName(QStringLiteral("collectionsTitle"));
    auto* collapse = new QToolButton(this);
    collapse->setText(QStringLiteral("−"));
    collapse->setToolTip(tr("Minimize groups and components"));
    collapse->setAccessibleName(tr("Minimize groups and components"));
    connect(collapse, &QToolButton::clicked, this, &CollectionsPanel::collapseRequested);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(collapse);
    layout->addLayout(header);

    auto* separator = new QFrame(this);
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Plain);
    layout->addWidget(separator);

    list_ = new QListWidget(this);
    list_->setAlternatingRowColors(true);
    layout->addWidget(list_, 1);

    // A click selects what the row stands for; a double-click renames it; the
    // row's own close control removes it. The panel has no buttons of its own,
    // so the list is the whole interface.
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!document_ || !item) return;

        std::vector<int> faces;
        const int id = item->data(kIdRole).toInt();
        const auto addFaces = [this, &faces](const std::vector<int>& faceIds) {
            for (int faceId : faceIds) {
                const int face = document_->mesh().faceIndexById(faceId);
                if (face >= 0) faces.push_back(face);
            }
        };
        if (item->data(kComponentRole).toBool()) {
            for (const wb::Component& entry : document_->components())
                if (entry.id == id) addFaces(entry.faceIds);
        } else {
            for (const wb::Group& entry : document_->groups())
                if (entry.id == id) addFaces(entry.faceIds);
        }
        emit facesSelected(faces);
    });

    connect(list_, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        if (!document_ || !item) return;

        const int id = item->data(kIdRole).toInt();
        const bool component = item->data(kComponentRole).toBool();
        const QString oldName = item->data(kNameRole).toString();

        bool accepted = false;
        const QString name = QInputDialog::getText(
            this, component ? tr("Rename Component") : tr("Rename Group"), tr("Name:"),
            QLineEdit::Normal, oldName, &accepted);
        if (!accepted || name.trimmed().isEmpty()) return;

        if (component)
            document_->renameComponent(id, name.trimmed().toStdString());
        else
            document_->renameGroup(id, name.trimmed().toStdString());

        refresh();
        emit documentEdited();
    });
}

void CollectionsPanel::setDocument(wb::Document* document)
{
    document_ = document;
    refresh();
}

void CollectionsPanel::refresh()
{
    if (!list_) return;

    list_->clear();
    if (!document_) return;

    const auto addRow = [this](const QString& text, const QString& name, int id, bool component) {
        auto* item = new QListWidgetItem(list_);
        item->setData(kIdRole, id);
        item->setData(kComponentRole, component);
        item->setData(kNameRole, name);
        item->setToolTip(tr("Click to select, double-click to rename."));

        auto* row = new QWidget(list_);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(6, 2, 4, 2);
        rowLayout->setSpacing(4);
        auto* label = new QLabel(text, row);
        label->setObjectName(QStringLiteral("collectionRow"));
        rowLayout->addWidget(label, 1);

        // A component can be placed again as a linked copy: the copy shares the
        // definition's faces, so any later edit to the definition shows in both.
        if (component) {
            auto* copy = new QToolButton(row);
            copy->setText(QStringLiteral("\u29c9"));
            copy->setToolTip(tr("Add a linked copy"));
            copy->setAccessibleName(tr("Add a linked copy"));
            copy->setCursor(Qt::PointingHandCursor);
            rowLayout->addWidget(copy);
            connect(copy, &QToolButton::clicked, this, [this, id] {
                if (!document_) return;
                bool any = false;
                wb::Vec3 low(0.0);
                wb::Vec3 high(0.0);
                const wb::Mesh& mesh = document_->mesh();
                for (int face : document_->componentFaces(id)) {
                    for (const std::vector<int>& loop : mesh.faceLoops(face)) {
                        for (int vertex : loop) {
                            if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
                            const wb::Vec3& position = mesh.vertices()[vertex].position;
                            if (!any) {
                                low = high = position;
                                any = true;
                            } else {
                                low = glm::min(low, position);
                                high = glm::max(high, position);
                            }
                        }
                    }
                }
                double width = any ? high.x - low.x : 1.0;
                if (!(width > 1e-3)) width = 1.0;
                const double gap = std::max(width * 0.25, 0.1);
                const int placed = std::max(1, document_->componentInstanceCount(id));
                if (document_->addComponentInstance(
                        id, wb::Vec3(placed * (width + gap), 0.0, 0.0)) < 0)
                    return;
                refresh();
                emit documentEdited();
            });
        }

        auto* remove = new QToolButton(row);
        remove->setText(QStringLiteral("✕"));
        remove->setToolTip(tr("Remove %1").arg(name));
        remove->setAccessibleName(tr("Remove %1").arg(name));
        remove->setCursor(Qt::PointingHandCursor);
        rowLayout->addWidget(remove);
        connect(remove, &QToolButton::clicked, this, [this, id, component] {
            if (!document_) return;
            if (component)
                document_->removeComponent(id);
            else
                document_->removeGroup(id);
            refresh();
            emit documentEdited();
        });

        list_->setItemWidget(item, row);
    };

    for (const wb::Group& group : document_->groups()) {
        const QString name = QString::fromStdString(group.name);
        addRow(tr("Group · %1 — %n face(s)", nullptr, static_cast<int>(group.faceIds.size()))
                   .arg(name),
               name, group.id, false);
    }
    for (const wb::Component& component : document_->components()) {
        const QString name = QString::fromStdString(component.name);
        addRow(tr("Component · %1 — %n face(s)", nullptr,
                  static_cast<int>(component.faceIds.size()))
                   .arg(name),
               name, component.id, true);
    }

    if (list_->count() == 0) return;

    // Mirror the editor selection: a click on a grouped face selects the whole
    // group, so exactly one collection's face set matches. Anything else
    // (nothing selected, ungrouped faces, or a mixed selection) leaves the list
    // without a current row rather than keeping a stale highlight.
    const std::vector<int>& selectedFaces = document_->selection().faces;
    std::unordered_set<int> selectedIds;
    selectedIds.reserve(selectedFaces.size());
    for (int face : selectedFaces) {
        if (face < 0 || face >= document_->mesh().faceCount()) continue;
        const int id = document_->mesh().faceId(face);
        if (id >= 0) selectedIds.insert(id);
    }

    const auto matches = [&selectedIds](const wb::Group& collection) {
        if (collection.faceIds.size() != selectedIds.size()) return false;
        for (int id : collection.faceIds)
            if (selectedIds.find(id) == selectedIds.end()) return false;
        return true;
    };

    int selectedId = -1;
    bool selectedComponent = false;
    if (!selectedIds.empty()) {
        for (const wb::Group& group : document_->groups()) {
            if (matches(group)) {
                selectedId = group.id;
                selectedComponent = false;
                break;
            }
        }
        if (selectedId < 0) {
            for (const wb::Component& component : document_->components()) {
                if (matches(component)) {
                    selectedId = component.id;
                    selectedComponent = true;
                    break;
                }
            }
        }
    }

    int selectedRow = -1;
    if (selectedId >= 0) {
        for (int row = 0; row < list_->count(); ++row) {
            const QListWidgetItem* item = list_->item(row);
            if (item->data(kIdRole).toInt() == selectedId &&
                item->data(kComponentRole).toBool() == selectedComponent) {
                selectedRow = row;
                break;
            }
        }
    }
    if (selectedRow >= 0) {
        list_->setCurrentRow(selectedRow);
        list_->scrollToItem(list_->item(selectedRow));
    } else {
        list_->clearSelection();
        list_->setCurrentRow(-1);
    }
}
