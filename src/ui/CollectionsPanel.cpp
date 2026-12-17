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
#include "model/component_geometry.h"
#include "model/document.h"

namespace {

constexpr int kIdRole = Qt::UserRole;
constexpr int kComponentRole = Qt::UserRole + 1;
constexpr int kNameRole = Qt::UserRole + 2;
constexpr int kKindRole = Qt::UserRole + 3;
constexpr int kGroupKind = 0;
constexpr int kComponentKind = 1;
constexpr int kPlacementKind = 2;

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

        const int id = item->data(kIdRole).toInt();
        const int kind = item->data(kKindRole).toInt();
        if (kind == kPlacementKind) {
            emit instancesSelected({id});
            return;
        }

        std::vector<int> faces;
        const auto addFaces = [this, &faces](const std::vector<int>& faceIds) {
            for (int faceId : faceIds) {
                const int face = document_->mesh().faceIndexById(faceId);
                if (face >= 0) faces.push_back(face);
            }
        };
        if (kind == kComponentKind) {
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
        const int kind = item->data(kKindRole).toInt();
        const int id = item->data(kIdRole).toInt();
        if (kind == kPlacementKind) {
            // A placement's name is its own (SketchUp's instance name); the
            // definition row owns the component definition's name. Clearing
            // the field returns the row to its default "Linked copy N" label.
            const wb::ComponentInstance* instance = document_->componentInstance(id);
            if (!instance) return;
            bool accepted = false;
            const QString oldName =
                instance->name.empty() ? item->data(kNameRole).toString()
                                       : QString::fromStdString(instance->name);
            const QString name = QInputDialog::getText(
                this, tr("Rename Placement"), tr("Name:"), QLineEdit::Normal, oldName,
                &accepted);
            if (!accepted) return;
            const std::string wanted = name.trimmed().toStdString();
            if (wanted == instance->name) return;
            document_->renameComponentInstance(id, wanted);
            refresh();
            emit documentEdited();
            return;
        }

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

    const auto addRow = [this](const QString& text, const QString& name, int id, int kind) {
        auto* item = new QListWidgetItem(list_);
        item->setData(kIdRole, id);
        item->setData(kComponentRole, kind == kComponentKind);
        item->setData(kNameRole, name);
        item->setData(kKindRole, kind);
        item->setToolTip(kind == kPlacementKind
                             ? tr("Click to select this placement; double-click to rename, "
                                  "use × to remove it.")
                             : tr("Click to select, double-click to rename."));

        auto* row = new QWidget(list_);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(kind == kPlacementKind ? 20 : 6, 2, 4, 2);
        rowLayout->setSpacing(4);
        auto* label = new QLabel(text, row);
        label->setObjectName(QStringLiteral("collectionRow"));
        rowLayout->addWidget(label, 1);

        // A component can be placed again as a linked copy: the copy shares the
        // definition's faces, so any later edit to the definition shows in both.
        if (kind == kComponentKind) {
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
                // An assembly can have no faces of its own; measure its whole
                // nested tree so the copy still lands clear of what it shows.
                wb::forEachComponentOccurrence(
                    *document_, id, wb::InstanceTransform::identity(),
                    [&](const wb::Component& component, const wb::InstanceTransform& world) {
                        for (int member : component.faceIds) {
                            const int face = mesh.faceIndexById(member);
                            if (face < 0) continue;
                            for (const std::vector<int>& loop : mesh.faceLoops(face)) {
                                for (int vertex : loop) {
                                    if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
                                    const wb::Vec3 position = world.applyPoint(
                                        mesh.vertices()[vertex].position);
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
                    });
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

        // Exploding a placement turns that copy into independent geometry at
        // its place; the shared definition and its other copies stay put.
        if (kind == kPlacementKind) {
            auto* explode = new QToolButton(row);
            explode->setObjectName(QStringLiteral("explodePlacement"));
            explode->setText(QStringLiteral("✦"));
            explode->setToolTip(tr("Explode placement"));
            explode->setAccessibleName(tr("Explode placement"));
            explode->setCursor(Qt::PointingHandCursor);
            rowLayout->addWidget(explode);
            connect(explode, &QToolButton::clicked, this, [this, id] {
                if (!document_) return;
                if (!document_->explodeComponentInstance(id)) return;
                refresh();
                emit documentEdited();
            });
        }

        auto* remove = new QToolButton(row);
        remove->setObjectName(QStringLiteral("removeCollection"));
        remove->setText(QStringLiteral("✕"));
        const QString removeName = kind == kPlacementKind ? text : name;
        remove->setToolTip(tr("Remove %1").arg(removeName));
        remove->setAccessibleName(tr("Remove %1").arg(removeName));
        remove->setCursor(Qt::PointingHandCursor);
        rowLayout->addWidget(remove);
        connect(remove, &QToolButton::clicked, this, [this, id, kind] {
            if (!document_) return;
            if (kind == kPlacementKind) {
                if (!document_->removeComponentInstance(id)) return;
                std::vector<int>& selected = document_->selection().instances;
                selected.erase(std::remove(selected.begin(), selected.end(), id), selected.end());
            } else if (kind == kComponentKind) {
                document_->removeComponent(id);
            } else {
                document_->removeGroup(id);
            }
            refresh();
            emit documentEdited();
        });

        list_->setItemWidget(item, row);
    };

    for (const wb::Group& group : document_->groups()) {
        const QString name = QString::fromStdString(group.name);
        addRow(tr("Group · %1 — %n face(s)", nullptr, static_cast<int>(group.faceIds.size()))
                   .arg(name),
               name, group.id, kGroupKind);
    }
    for (const wb::Component& component : document_->components()) {
        const QString name = QString::fromStdString(component.name);
        QString label = tr("Component · %1 — %n face(s)", nullptr,
                           static_cast<int>(component.faceIds.size()))
                            .arg(name);
        const int placements = document_->componentInstanceCount(component.id);
        if (placements > 1)
            label += QStringLiteral(" · ") + tr("%n placement(s)", nullptr, placements);
        addRow(label, name, component.id, kComponentKind);

        int copyNumber = 1;
        for (const wb::ComponentInstance& instance : document_->componentInstances()) {
            if (instance.componentId != component.id) continue;
            // A base occurrence is the structural link that bakes this
            // definition's geometry into its parent body. It is not a separate
            // copy the user can select, rename or explode, so it stays off the
            // panel; its component's other placements still appear.
            if (instance.baseOccurrence) continue;
            const QString placementName =
                instance.name.empty()
                    ? tr("Linked copy %1").arg(copyNumber)
                    : QString::fromStdString(instance.name);
            ++copyNumber;
            addRow(placementName, name, instance.id, kPlacementKind);
        }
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

    // A single selected linked placement highlights its own row instead of the
    // definition's row, so a copy picked in the viewport is easy to find.
    int selectedInstanceId = -1;
    const wb::Selection& selection = document_->selection();
    if (selection.instances.size() == 1 && selection.faces.empty() &&
        selection.edges.empty() && selection.vertices.empty() && selection.points.empty() &&
        selection.segments.empty() && selection.texts.empty() && selection.guides.empty() &&
        selection.dimensions.empty())
        selectedInstanceId = selection.instances.front();

    int selectedRow = -1;
    if (selectedInstanceId >= 0) {
        for (int row = 0; row < list_->count(); ++row) {
            const QListWidgetItem* item = list_->item(row);
            if (item->data(kKindRole).toInt() == kPlacementKind &&
                item->data(kIdRole).toInt() == selectedInstanceId) {
                selectedRow = row;
                break;
            }
        }
    } else if (selectedId >= 0) {
        for (int row = 0; row < list_->count(); ++row) {
            const QListWidgetItem* item = list_->item(row);
            if (item->data(kKindRole).toInt() != kPlacementKind &&
                item->data(kIdRole).toInt() == selectedId &&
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
