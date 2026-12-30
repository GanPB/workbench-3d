#include "CollectionsPanel.h"

#include "ui/AppStyle.h"

#include <QCoreApplication>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_set>
#include <vector>

#include "infer/board.h"
#include "kernel/mesh.h"
#include "model/component_geometry.h"
#include "model/document.h"
#include "model/parts.h"
#include "units/units.h"

namespace {

constexpr int kIdRole = Qt::UserRole;
constexpr int kComponentRole = Qt::UserRole + 1;
constexpr int kNameRole = Qt::UserRole + 2;
constexpr int kKindRole = Qt::UserRole + 3;
constexpr int kGroupKind = 0;
constexpr int kComponentKind = 1;
constexpr int kPlacementKind = 2;
constexpr int kPartKind = 3;
constexpr int kHintKind = 4;

QString sizeText(double length, double width, double thickness, wb::Unit unit)
{
    return QStringLiteral("%1 × %2 × %3 %4")
        .arg(QString::fromStdString(wb::formatNumber(length, unit)),
             QString::fromStdString(wb::formatNumber(width, unit)),
             QString::fromStdString(wb::formatNumber(thickness, unit)),
             QString::fromLatin1(wb::unitSuffix(unit)));
}

/// The interface name of a grain direction; "Length" means along the long side.
QString grainText(wb::PartGrain grain)
{
    return QCoreApplication::translate("CollectionsPanel", wb::partGrainLabel(grain));
}

/// Every closed solid that belongs to no group or component, one face list
/// each. A solid only counts when none of its faces is already grouped, so it
/// is never taken away from a collection.
std::vector<std::vector<int>> ungroupedSolids(const wb::Document& document)
{
    std::vector<std::vector<int>> solids;
    const wb::Mesh& mesh = document.mesh();
    std::vector<char> seen(static_cast<std::size_t>(mesh.faceCount()), 0);
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (seen[static_cast<std::size_t>(face)]) continue;
        if (document.groupIdForFace(face) >= 0 || document.componentIdForFace(face) >= 0)
            continue;
        const std::vector<int> solid = wb::closedSolidFacesAt(mesh, face);
        if (solid.empty()) continue;
        bool clean = true;
        for (int member : solid) {
            if (member < 0 || member >= mesh.faceCount()) continue;
            seen[static_cast<std::size_t>(member)] = 1;
            if (document.groupIdForFace(member) >= 0 ||
                document.componentIdForFace(member) >= 0)
                clean = false;
        }
        if (clean) solids.push_back(solid);
    }
    return solids;
}

}  // namespace

void CollectionsPanel::applyStyle()
{
    // A row's labels keep their own colours over the highlight, so the selected
    // row uses the quiet hover tint instead of the default blue: the muted size
    // and Qty text stays readable on it.
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#collectionsPanel { background: @panel; border: 1px solid @panelBorder; "
        "border-radius: 6px; }"
        "QLabel#collectionsTitle { color: @ink; font-size: 14px; font-weight: 600; }"
        "QListWidget { background: @surface; border: 1px solid @border; border-radius: 5px; "
        "color: @ink; font-size: 12px; selection-background-color: @hover; "
        "selection-color: @ink; }"
        "QListWidget::item { padding: 1px 0; }"
        "QListWidget::item:hover { background: @hover; }"
        "QLabel#collectionRow { color: @ink; background: transparent; }"
        "QLabel#partSize, QLabel#partHint, QLabel#partQty, QLabel#partDetail, "
        "QLabel#partsColumn, QLabel#partsTotal { color: @muted; background: transparent; }"
        "QLabel#partsColumn { font-size: 11px; font-weight: 600; }"
        "QLabel#partDetail, QLabel#partsTotal { font-size: 11px; }"
        "QToolButton#exportCutList { border: 1px solid @border; border-radius: 4px; "
        "padding: 1px 8px; color: @muted; font-size: 11px; }"
        "QToolButton { border: none; color: @muted; font-size: 13px; padding: 1px 4px; }"
        "QToolButton:hover { background: @hover; border-radius: 4px; color: @ink; }"
        "QToolButton#groupsTab, QToolButton#partsTab { border: 1px solid @border; "
        "border-radius: 4px; padding: 1px 8px; color: @muted; font-size: 12px; }"
        "QToolButton#groupsTab:checked, QToolButton#partsTab:checked { background: @hover; "
        "color: @ink; font-weight: 600; }")));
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
    auto* title = new QLabel(tr("Collections"), this);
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

    auto* tabs = new QHBoxLayout();
    tabs->setContentsMargins(0, 0, 0, 0);
    tabs->setSpacing(4);
    groupsTab_ = new QToolButton(this);
    groupsTab_->setObjectName(QStringLiteral("groupsTab"));
    groupsTab_->setText(tr("Groups"));
    partsTab_ = new QToolButton(this);
    partsTab_->setObjectName(QStringLiteral("partsTab"));
    partsTab_->setText(tr("Parts"));
    for (QToolButton* tab : {groupsTab_, partsTab_}) {
        tab->setCheckable(true);
        tab->setAccessibleName(tab->text());
        tab->setCursor(Qt::PointingHandCursor);
        tabs->addWidget(tab);
    }
    tabs->addStretch(1);
    // The cut list export sits in the tab row, beside Parts, so the list keeps
    // its full width.
    exportCutList_ = new QToolButton(this);
    exportCutList_->setObjectName(QStringLiteral("exportCutList"));
    exportCutList_->setText(tr("Export cut list…"));
    exportCutList_->setAccessibleName(tr("Export cut list…"));
    exportCutList_->setToolTip(tr("Write the parts list as a CSV cut list."));
    exportCutList_->setCursor(Qt::PointingHandCursor);
    exportCutList_->setVisible(false);
    tabs->addWidget(exportCutList_);
    connect(exportCutList_, &QToolButton::clicked, this,
            &CollectionsPanel::cutListExportRequested);
    connect(groupsTab_, &QToolButton::toggled, this, [this](bool on) {
        if (on) setView(0);
    });
    connect(partsTab_, &QToolButton::toggled, this, [this](bool on) {
        if (on) setView(1);
    });
    layout->addLayout(tabs);

    auto* separator = new QFrame(this);
    separator->setFrameShape(QFrame::HLine);
    separator->setFrameShadow(QFrame::Plain);
    layout->addWidget(separator);

    partsHeader_ = new QWidget(this);
    auto* partsHeaderLayout = new QHBoxLayout(partsHeader_);
    partsHeaderLayout->setContentsMargins(6, 0, 4, 0);
    partsHeaderLayout->setSpacing(6);
    auto* partColumn = new QLabel(tr("Part"), partsHeader_);
    auto* sizeColumn = new QLabel(tr("Finished size"), partsHeader_);
    auto* qtyColumn = new QLabel(tr("Qty"), partsHeader_);
    for (QLabel* label : {partColumn, sizeColumn, qtyColumn})
        label->setObjectName(QStringLiteral("partsColumn"));
    partsHeaderLayout->addWidget(partColumn, 1);
    partsHeaderLayout->addWidget(sizeColumn);
    partsHeaderLayout->addWidget(qtyColumn);
    partsHeader_->setVisible(false);
    layout->addWidget(partsHeader_);

    list_ = new QListWidget(this);
    list_->setAlternatingRowColors(true);
    layout->addWidget(list_, 1);

    partsFooter_ = new QWidget(this);
    auto* footerLayout = new QHBoxLayout(partsFooter_);
    footerLayout->setContentsMargins(4, 0, 0, 0);
    footerLayout->setSpacing(6);
    partsTotal_ = new QLabel(partsFooter_);
    partsTotal_->setObjectName(QStringLiteral("partsTotal"));
    footerLayout->addWidget(partsTotal_, 1);
    partsFooter_->setVisible(false);
    layout->addWidget(partsFooter_);

    groupsTab_->setChecked(true);

    // A click selects what the row stands for; a double-click renames it; the
    // row's own close control removes it. The panel has no buttons of its own,
    // so the list is the whole interface.
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!document_ || !item) return;

        const int id = item->data(kIdRole).toInt();
        const int kind = item->data(kKindRole).toInt();
        if (kind == kPartKind) {
            const wb::PartsCollection collection = wb::collectParts(*document_);
            if (id < 0 || id >= static_cast<int>(collection.parts.size())) return;
            const wb::PartGroup& part = collection.parts[static_cast<std::size_t>(id)];
            std::vector<int> faces;
            std::vector<int> instances;
            for (int pieceIndex : part.pieceIndices) {
                if (pieceIndex < 0 ||
                    pieceIndex >= static_cast<int>(collection.pieces.size()))
                    continue;
                const wb::PartPiece& piece =
                    collection.pieces[static_cast<std::size_t>(pieceIndex)];
                faces.insert(faces.end(), piece.faces.begin(), piece.faces.end());
                if (piece.componentId < 0) continue;
                for (const wb::ComponentInstance& instance : document_->componentInstances()) {
                    if (instance.componentId == piece.componentId && !instance.baseOccurrence)
                        instances.push_back(instance.id);
                }
            }
            if (instances.empty())
                emit facesSelected(faces);
            else if (faces.empty())
                emit instancesSelected(instances);
            else
                emit partSelected(faces, instances);
            return;
        }
        if (kind == kHintKind) return;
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
        if (kind == kPartKind) {
            // A part can be built from several pieces: one name reaches every
            // piece, so a merged part stops reading as several names.
            const wb::PartsCollection collection = wb::collectParts(*document_);
            if (id < 0 || id >= static_cast<int>(collection.parts.size())) return;
            const wb::PartGroup& part = collection.parts[static_cast<std::size_t>(id)];
            bool accepted = false;
            const QString name = QInputDialog::getText(
                this, tr("Rename Part"), tr("Name:"), QLineEdit::Normal,
                QString::fromStdString(part.role), &accepted);
            if (!accepted) return;
            const std::string wanted = name.trimmed().toStdString();
            if (wanted.empty()) return;
            bool changed = false;
            for (int pieceIndex : part.pieceIndices) {
                if (pieceIndex < 0 ||
                    pieceIndex >= static_cast<int>(collection.pieces.size()))
                    continue;
                const wb::PartPiece& piece =
                    collection.pieces[static_cast<std::size_t>(pieceIndex)];
                if (piece.groupId >= 0)
                    changed |= document_->renameGroup(piece.groupId, wanted);
                else if (piece.componentId >= 0)
                    changed |= document_->renameComponent(piece.componentId, wanted);
            }
            refresh();
            if (changed) emit documentEdited();
            return;
        }
        if (kind == kHintKind) return;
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

void CollectionsPanel::setUnit(wb::Unit unit)
{
    if (unit_ == unit) return;
    unit_ = unit;
    if (view_ == 1) refresh();
}

void CollectionsPanel::setView(int view)
{
    const int wanted = view == 1 ? 1 : 0;
    if (groupsTab_ && partsTab_) {
        const QSignalBlocker blockGroups(groupsTab_);
        const QSignalBlocker blockParts(partsTab_);
        groupsTab_->setChecked(wanted == 0);
        partsTab_->setChecked(wanted == 1);
    }
    if (view_ == wanted) return;
    view_ = wanted;
    if (partsHeader_) partsHeader_->setVisible(view_ == 1);
    if (partsFooter_) partsFooter_->setVisible(false);
    refresh();
}

void CollectionsPanel::refresh()
{
    if (!list_) return;

    list_->clear();
    if (partsFooter_) partsFooter_->setVisible(false);
    if (exportCutList_) exportCutList_->setVisible(false);
    if (!document_) return;
    if (view_ == 1) {
        refreshParts();
        return;
    }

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
        // The item rect must hold the whole row, or a row with a button is
        // clipped at its top.
        item->setSizeHint(row->sizeHint());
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

void CollectionsPanel::refreshParts()
{
    if (!list_ || !document_) return;

    const wb::PartsCollection collection = wb::collectParts(*document_);

    const auto addPartRow = [this, &collection](int partIndex, const wb::PartGroup& part,
                                                int quantity, const QString& name) {
        auto* item = new QListWidgetItem(list_);
        item->setData(kIdRole, partIndex);
        item->setData(kKindRole, kPartKind);
        item->setToolTip(part.isBoard
                             ? tr("Click to select all copies; double-click to rename.")
                             : tr("Not a box: the size is its bounding box. Click to select; "
                                  "double-click to rename."));

        auto* row = new QWidget(list_);
        auto* rowLayout = new QVBoxLayout(row);
        rowLayout->setContentsMargins(6, 2, 4, 2);
        rowLayout->setSpacing(1);
        auto* firstLine = new QHBoxLayout();
        firstLine->setContentsMargins(0, 0, 0, 0);
        firstLine->setSpacing(6);

        auto* nameLabel = new QLabel(name, row);
        nameLabel->setObjectName(QStringLiteral("collectionRow"));
        const QString size =
            part.isBoard ? sizeText(part.length, part.width, part.thickness, unit_)
                         : tr("Bounding box %1").arg(
                               sizeText(part.length, part.width, part.thickness, unit_));
        auto* sizeLabel = new QLabel(size, row);
        sizeLabel->setObjectName(QStringLiteral("partSize"));
        auto* qtyLabel = new QLabel(QString::number(quantity), row);
        qtyLabel->setObjectName(QStringLiteral("partQty"));
        firstLine->addWidget(nameLabel, 1);
        firstLine->addWidget(sizeLabel);
        firstLine->addWidget(qtyLabel);
        rowLayout->addLayout(firstLine);

        // The cut list line: material, grain direction, and the board length
        // the part needs in total (length × quantity). A non-box part has no
        // real board length, so it shows no total. A material that is a colour
        // hex has no table entry and stays as it is.
        QString detail = QCoreApplication::translate("CollectionsPanel", part.material.c_str());
        detail += QStringLiteral(" · ") + tr("Grain: %1").arg(grainText(part.grain));
        if (part.isBoard)
            detail += QStringLiteral(" · ") +
                      tr("Total: %1").arg(QString::fromStdString(
                          wb::formatLength(wb::partTotalLength(collection, part), unit_)));
        auto* detailLabel = new QLabel(detail, row);
        detailLabel->setObjectName(QStringLiteral("partDetail"));
        rowLayout->addWidget(detailLabel);

        list_->setItemWidget(item, row);
        item->setSizeHint(row->sizeHint());
    };

    for (int index = 0; index < static_cast<int>(collection.parts.size()); ++index) {
        const wb::PartGroup& part = collection.parts[static_cast<std::size_t>(index)];
        std::string display = part.role;
        if (display.empty() && !part.pieceIndices.empty()) {
            const int pieceIndex = part.pieceIndices.front();
            if (pieceIndex >= 0 && pieceIndex < static_cast<int>(collection.pieces.size()))
                display = collection.pieces[static_cast<std::size_t>(pieceIndex)].name;
        }
        addPartRow(index, part, wb::partQuantity(collection, part),
                   QString::fromStdString(display));
    }

    const std::vector<std::vector<int>> solids = ungroupedSolids(*document_);
    if (!solids.empty()) {
        auto* item = new QListWidgetItem(list_);
        item->setData(kKindRole, kHintKind);
        auto* row = new QWidget(list_);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(6, 2, 4, 2);
        rowLayout->setSpacing(4);
        auto* hint = new QLabel(
            tr("%n ungrouped solid(s)", nullptr, static_cast<int>(solids.size())), row);
        hint->setObjectName(QStringLiteral("partHint"));
        rowLayout->addWidget(hint, 1);
        auto* groupButton = new QToolButton(row);
        groupButton->setObjectName(QStringLiteral("groupUngrouped"));
        groupButton->setText(tr("Group them"));
        groupButton->setAccessibleName(tr("Group them"));
        groupButton->setToolTip(tr("Group each ungrouped solid as a part."));
        groupButton->setCursor(Qt::PointingHandCursor);
        rowLayout->addWidget(groupButton);
        list_->setItemWidget(item, row);
        item->setSizeHint(row->sizeHint());
        connect(groupButton, &QToolButton::clicked, this, [this] {
            if (!document_) return;
            const std::vector<std::vector<int>> current = ungroupedSolids(*document_);
            bool any = false;
            for (const std::vector<int>& solid : current)
                any |= document_->createGroup(solid, std::string()) >= 0;
            refresh();
            if (any) emit documentEdited();
        });
    }

    if (list_->count() == 0) return;

    if (partsTotal_ && !collection.parts.empty()) {
        const wb::PartsTotals totals = wb::partTotals(collection);
        QString text = tr("%n piece(s)", nullptr, totals.pieces);
        if (totals.boardLength > 0.0)
            text += QStringLiteral(" · ") +
                    tr("Total length: %1")
                        .arg(QString::fromStdString(
                            wb::formatLength(totals.boardLength, unit_)));
        partsTotal_->setText(text);
        if (partsFooter_) partsFooter_->setVisible(true);
        if (exportCutList_) exportCutList_->setVisible(true);
    }

    // Highlight the part that matches the whole current selection: every face
    // and every linked placement of the part, and nothing else.
    const wb::Mesh& mesh = document_->mesh();
    std::unordered_set<int> selectedFaceIds;
    for (int face : document_->selection().faces) {
        if (face < 0 || face >= mesh.faceCount()) continue;
        const int id = mesh.faceId(face);
        if (id >= 0) selectedFaceIds.insert(id);
    }
    std::unordered_set<int> selectedInstances;
    for (int id : document_->selection().instances) selectedInstances.insert(id);

    int matchRow = -1;
    if (!selectedFaceIds.empty() || !selectedInstances.empty()) {
        for (int index = 0; index < static_cast<int>(collection.parts.size()); ++index) {
            const wb::PartGroup& part = collection.parts[static_cast<std::size_t>(index)];
            std::unordered_set<int> faceIds;
            std::unordered_set<int> instances;
            for (int pieceIndex : part.pieceIndices) {
                if (pieceIndex < 0 ||
                    pieceIndex >= static_cast<int>(collection.pieces.size()))
                    continue;
                const wb::PartPiece& piece =
                    collection.pieces[static_cast<std::size_t>(pieceIndex)];
                for (int face : piece.faces) {
                    if (face < 0 || face >= mesh.faceCount()) continue;
                    const int id = mesh.faceId(face);
                    if (id >= 0) faceIds.insert(id);
                }
                if (piece.componentId < 0) continue;
                for (const wb::ComponentInstance& instance : document_->componentInstances()) {
                    if (instance.componentId == piece.componentId && !instance.baseOccurrence)
                        instances.insert(instance.id);
                }
            }
            if (faceIds.size() != selectedFaceIds.size() ||
                instances.size() != selectedInstances.size())
                continue;
            bool same = true;
            for (int id : faceIds)
                if (selectedFaceIds.find(id) == selectedFaceIds.end()) {
                    same = false;
                    break;
                }
            if (same)
                for (int id : instances)
                    if (selectedInstances.find(id) == selectedInstances.end()) {
                        same = false;
                        break;
                    }
            if (same) {
                matchRow = index;
                break;
            }
        }
    }
    if (matchRow >= 0) {
        list_->setCurrentRow(matchRow);
        list_->scrollToItem(list_->item(matchRow));
    } else {
        list_->clearSelection();
        list_->setCurrentRow(-1);
    }
}
