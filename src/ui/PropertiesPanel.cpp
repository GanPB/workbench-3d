#include "PropertiesPanel.h"

#include "ui/AppStyle.h"

#include <QFrame>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSignalBlocker>
#include <QToolButton>
#include <QStringList>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "kernel/mesh.h"
#include "model/document.h"
#include "units/units.h"

namespace {

QString length(double metres, wb::Unit unit)
{
    return QString::fromStdString(wb::formatLength(metres, unit));
}

QString coordinate(const wb::Vec3& point, wb::Unit unit)
{
    return QStringLiteral("(%1, %2, %3)")
        .arg(length(point.x, unit), length(point.y, unit), length(point.z, unit));
}

QString area(double squareMetres, wb::Unit unit)
{
    return QString::fromStdString(wb::formatArea(squareMetres, unit));
}

double faceArea(const wb::Mesh& mesh, int face)
{
    const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
    if (loops.empty() || loops.front().size() < 3) return 0.0;

    // Project onto the dominant plane and take one signed shoelace area. A fan
    // of absolute triangle areas is only correct for convex faces: the ring
    // faces left by an inner-loop split, and any inward offset of a concave
    // boundary, are concave and would be over-counted.
    const wb::Vec3 normal = glm::abs(mesh.faceNormal(face));
    int axis = 2;
    if (normal.x >= normal.y && normal.x >= normal.z)
        axis = 0;
    else if (normal.y >= normal.z)
        axis = 1;

    const auto project = [axis](const wb::Vec3& point) {
        if (axis == 0) return glm::dvec2(point.y, point.z);
        if (axis == 1) return glm::dvec2(point.z, point.x);
        return glm::dvec2(point.x, point.y);
    };

    // Outer loops wind one way and holes the other, so their signed areas sum
    // to the surface area without a special subtraction step.
    double twiceArea = 0.0;
    for (const std::vector<int>& loop : loops) {
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const glm::dvec2 a = project(mesh.vertices()[loop[i]].position);
            const glm::dvec2 b = project(mesh.vertices()[loop[(i + 1) % loop.size()]].position);
            twiceArea += a.x * b.y - b.x * a.y;
        }
    }
    return 0.5 * std::abs(twiceArea);
}

double facePerimeter(const wb::Mesh& mesh, int face)
{
    const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
    if (loops.empty() || loops.front().size() < 2) return 0.0;

    double perimeter = 0.0;
    for (const std::vector<int>& loop : loops) {
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const wb::Vec3& first = mesh.vertices()[loop[i]].position;
            const wb::Vec3& second = mesh.vertices()[loop[(i + 1) % loop.size()]].position;
            perimeter += glm::length(second - first);
        }
    }
    return perimeter;
}

QString number(double value)
{
    return QString::number(value, 'f', 3);
}

QString sizeText(const wb::Vec3& minimum, const wb::Vec3& maximum, wb::Unit unit)
{
    return QStringLiteral("%1 × %2 × %3")
        .arg(length(maximum.x - minimum.x, unit), length(maximum.y - minimum.y, unit),
             length(maximum.z - minimum.z, unit));
}

QString itemCount(std::size_t count, const QString& singular, const QString& plural)
{
    return QStringLiteral("%1 %2")
        .arg(static_cast<qulonglong>(count))
        .arg(count == 1 ? singular : plural);
}

/// How many faces meet at a vertex: a corner of a solid, or the junction of
/// several walls.
int facesAtVertex(const wb::Mesh& mesh, int vertex)
{
    int count = 0;
    for (int face = 0; face < mesh.faceCount(); ++face) {
        for (const std::vector<int>& loop : mesh.faceLoops(face)) {
            if (std::find(loop.begin(), loop.end(), vertex) != loop.end()) {
                ++count;
                break;
            }
        }
    }
    return count;
}

/// The box around everything that is selected, faces, edges, vertices and
/// points alike. False when nothing selected has a position.
bool selectionBounds(const wb::Document& document, wb::Vec3* minimum, wb::Vec3* maximum)
{
    const wb::Mesh& mesh = document.mesh();
    const wb::Selection& selection = document.selection();

    bool found = false;
    wb::Vec3 low(0.0);
    wb::Vec3 high(0.0);
    const auto include = [&](const wb::Vec3& point) {
        if (!found) {
            low = high = point;
            found = true;
            return;
        }
        low = glm::min(low, point);
        high = glm::max(high, point);
    };

    for (int face : selection.faces) {
        if (face < 0 || face >= mesh.faceCount()) continue;
        for (const std::vector<int>& loop : mesh.faceLoops(face))
            for (int vertex : loop) include(mesh.vertices()[vertex].position);
    }
    for (int halfEdge : selection.edges) {
        if (halfEdge < 0 || halfEdge >= mesh.halfEdgeCount()) continue;
        const wb::HalfEdge& edge = mesh.halfEdges()[halfEdge];
        if (edge.next < 0 || edge.next >= mesh.halfEdgeCount()) continue;
        include(mesh.vertices()[edge.origin].position);
        include(mesh.vertices()[mesh.halfEdges()[edge.next].origin].position);
    }
    for (int vertex : selection.vertices) {
        if (vertex >= 0 && vertex < mesh.vertexCount()) include(mesh.vertices()[vertex].position);
    }
    for (int point : selection.points) {
        const int index = static_cast<int>(point);
        if (index >= 0 && index < static_cast<int>(document.points().size()))
            include(document.points()[index].position);
    }
    for (int segment : selection.segments) {
        if (segment < 0 || segment >= static_cast<int>(document.looseEdges().size())) continue;
        include(document.looseEdges()[segment].a);
        include(document.looseEdges()[segment].b);
    }
    for (int guide : selection.guides) {
        if (guide < 0 || guide >= static_cast<int>(document.guides().size())) continue;
        include(document.guides()[guide].a);
        include(document.guides()[guide].b);
    }

    if (found) {
        *minimum = low;
        *maximum = high;
    }
    return found;
}

/// Name of the group or component a face belongs to, or an empty string.
QString collectionOf(const wb::Document& document, int face)
{
    if (face < 0 || face >= document.mesh().faceCount()) return {};
    const int faceId = document.mesh().faces()[face].id;

    for (const wb::Group& group : document.groups()) {
        if (std::find(group.faceIds.begin(), group.faceIds.end(), faceId) != group.faceIds.end())
            return QObject::tr("Group “%1”").arg(QString::fromStdString(group.name));
    }
    for (const wb::Component& component : document.components()) {
        if (std::find(component.faceIds.begin(), component.faceIds.end(), faceId) !=
            component.faceIds.end())
            return QObject::tr("Component “%1”").arg(QString::fromStdString(component.name));
    }
    return {};
}

}  // namespace

void PropertiesPanel::applyStyle()
{
    setStyleSheet(themedStyleSheet(QStringLiteral(
        "#propertiesPanel { background: @panel; border: 1px solid @panelBorder; "
        "border-radius: 15px; }"
        "QLabel#propertiesTitle { color: @ink; font-size: 14px; font-weight: 600; }"
        "QLabel#propertiesSection { color: @accent; font-size: 11px; font-weight: 600; }"
        "QLabel#propertiesSummary { color: @ink; font-size: 12px; font-weight: 600; }"
        "QLabel#propertiesDetails { color: @ink; font-size: 12px; }"
        "QLabel#propertiesKey { color: @muted; font-size: 12px; }"
        "QLabel#propertiesValue { color: @ink; font-size: 12px; }"
        "QLabel#propertiesHint { color: @hint; font-size: 11px; }"
        "QToolButton { border: none; color: @muted; font-size: 16px; padding: 1px 6px; }"
        "QToolButton:hover { background: @hover; border-radius: 4px; }"
        "QLineEdit#selectedLabelText { background: @surface; color: @ink;"
        " border: 1px solid @border; border-radius: 6px; padding: 3px 6px; }"
        "QLineEdit#selectedLabelText:focus { border: 1px solid @accent; }")));
}

void PropertiesPanel::restyle()
{
    applyStyle();
}

PropertiesPanel::PropertiesPanel(QWidget* parent)
    : QWidget(parent)
{
    setMinimumWidth(235);
    setMaximumWidth(420);
    setObjectName(QStringLiteral("propertiesPanel"));
    setAttribute(Qt::WA_StyledBackground, true);
    applyStyle();

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 14);
    layout->setSpacing(6);

    auto* header = new QHBoxLayout();
    header->setContentsMargins(0, 0, 0, 0);
    auto* title = new QLabel(tr("Properties"), this);
    title->setObjectName(QStringLiteral("propertiesTitle"));
    auto* collapse = new QToolButton(this);
    collapse->setText(QStringLiteral("−"));
    collapse->setToolTip(tr("Minimize properties"));
    collapse->setAccessibleName(tr("Minimize properties"));
    connect(collapse, &QToolButton::clicked, this, &PropertiesPanel::collapseRequested);
    header->addWidget(title);
    header->addStretch(1);
    header->addWidget(collapse);
    layout->addLayout(header);

    const auto rule = [this, layout]() {
        auto* separator = new QFrame(this);
        separator->setFrameShape(QFrame::HLine);
        separator->setFrameShadow(QFrame::Plain);
        separator->setObjectName(QStringLiteral("propertiesRule"));
        layout->addWidget(separator);
    };
    const auto heading = [this, layout](const QString& text) {
        auto* label = new QLabel(text, this);
        label->setObjectName(QStringLiteral("propertiesSection"));
        layout->addWidget(label);
    };

    rule();
    heading(tr("SELECTION"));

    summary_ = new QLabel(tr("Nothing selected"), this);
    summary_->setObjectName(QStringLiteral("propertiesSummary"));
    summary_->setWordWrap(true);
    layout->addWidget(summary_);

    details_ = new QLabel(this);
    details_->setObjectName(QStringLiteral("propertiesDetails"));
    details_->setTextFormat(Qt::RichText);
    details_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    details_->setWordWrap(true);
    layout->addWidget(details_);

    labelTextKey_ = new QLabel(tr("Label text"), this);
    labelTextKey_->setObjectName(QStringLiteral("propertiesKey"));
    labelTextEditor_ = new QLineEdit(this);
    labelTextEditor_->setObjectName(QStringLiteral("selectedLabelText"));
    labelTextEditor_->setToolTip(tr("Edit the selected text label"));
    labelTextKey_->hide();
    labelTextEditor_->hide();
    layout->addWidget(labelTextKey_);
    layout->addWidget(labelTextEditor_);
    connect(labelTextEditor_, &QLineEdit::editingFinished, this, [this] {
        if (editingLabel_ >= 0)
            emit labelTextEdited(editingLabel_, labelTextEditor_->text());
    });

    rule();
    heading(tr("MODEL"));

    auto* grid = new QGridLayout();
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(2);
    grid->setColumnStretch(1, 1);

    int row = 0;
    const auto addRow = [this, grid, &row](const QString& name, QLabel** value) {
        auto* key = new QLabel(name, this);
        key->setObjectName(QStringLiteral("propertiesKey"));
        auto* entry = new QLabel(QStringLiteral("—"), this);
        entry->setObjectName(QStringLiteral("propertiesValue"));
        entry->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        entry->setTextInteractionFlags(Qt::TextSelectableByMouse);
        grid->addWidget(key, row, 0);
        grid->addWidget(entry, row, 1);
        *value = entry;
        ++row;
    };

    addRow(tr("Faces"), &facesValue_);
    addRow(tr("Edges"), &edgesValue_);
    addRow(tr("Vertices"), &verticesValue_);
    addRow(tr("Drawn lines"), &linesValue_);
    addRow(tr("Guides"), &guidesValue_);
    addRow(tr("Points"), &pointsValue_);
    addRow(tr("Labels"), &labelsValue_);
    addRow(tr("Groups"), &groupsValue_);
    addRow(tr("Components"), &componentsValue_);
    addRow(tr("Size"), &extentValue_);
    addRow(tr("Unit"), &unitValue_);
    addRow(tr("Editing"), &editingValue_);

    layout->addLayout(grid);
    layout->addStretch(1);
}

void PropertiesPanel::setDocument(const wb::Document& document, wb::Unit unit)
{
    const wb::Selection& selection = document.selection();
    const wb::Mesh& mesh = document.mesh();

    const std::size_t otherSelectionCount = selection.faces.size() + selection.edges.size() +
                                           selection.vertices.size() + selection.points.size() +
                                           selection.segments.size() + selection.guides.size() +
                                           selection.dimensions.size();
    editingLabel_ = -1;
    if (otherSelectionCount == 0 && selection.texts.size() == 1) {
        const int index = selection.texts.front();
        if (index >= 0 && index < static_cast<int>(document.texts().size())) {
            editingLabel_ = index;
            const QSignalBlocker blocker(labelTextEditor_);
            labelTextEditor_->setText(QString::fromStdString(document.texts()[index].text));
            labelTextKey_->show();
            labelTextEditor_->show();
        }
    }
    if (editingLabel_ < 0) {
        labelTextKey_->hide();
        labelTextEditor_->hide();
    }

    // --- what the model holds ------------------------------------------------
    facesValue_->setText(QString::number(mesh.faceCount()));
    edgesValue_->setText(QString::number(mesh.edgeCount()));
    verticesValue_->setText(QString::number(mesh.vertexCount()));
    linesValue_->setText(QString::number(document.looseEdges().size()));
    guidesValue_->setText(QString::number(document.guides().size()));
    pointsValue_->setText(QString::number(document.points().size()));
    labelsValue_->setText(QString::number(document.texts().size()));
    groupsValue_->setText(QString::number(document.groups().size()));
    componentsValue_->setText(QString::number(document.components().size()));

    wb::Vec3 low(0.0);
    wb::Vec3 high(0.0);
    document.bounds(low, high);
    const bool hasGeometry = mesh.faceCount() > 0 || !document.looseEdges().empty() ||
                             !document.points().empty() || !document.guides().empty() ||
                             !document.dimensions().empty();
    extentValue_->setText(hasGeometry ? sizeText(low, high, unit) : tr("—"));

    unitValue_->setText(tr("%1 (1 m = %2)")
                            .arg(QString::fromLatin1(wb::unitSuffix(unit)),
                                 QString::fromStdString(wb::formatLength(1.0, unit))));

    const int editing = document.activeComponent();
    const std::string editingName = editing >= 0 ? document.componentName(editing) : std::string();
    editingValue_->setText(editingName.empty() ? tr("—")
                                               : QString::fromStdString(editingName));
    editingValue_->setToolTip(editingName.empty() ? tr("Not editing a component")
                                                  : tr("Editing this component"));

    // --- what is selected ----------------------------------------------------
    const std::size_t total = selection.faces.size() + selection.edges.size() +
                              selection.vertices.size() + selection.points.size() +
                              selection.segments.size() + selection.guides.size() +
                              selection.texts.size() + selection.dimensions.size();

    if (total == 0) {
        summary_->setText(tr("Nothing selected"));
        details_->setText(
            tr("Click a face, edge, vertex, point, drawn line or guide to see what it measures."));
        return;
    }

    QStringList parts;
    const auto addPart = [&parts](std::size_t count, const QString& singular,
                                  const QString& plural) {
        if (count > 0) parts << itemCount(count, singular, plural);
    };
    addPart(selection.faces.size(), tr("face"), tr("faces"));
    addPart(selection.edges.size(), tr("edge"), tr("edges"));
    addPart(selection.vertices.size(), tr("vertex"), tr("vertices"));
    addPart(selection.points.size(), tr("point"), tr("points"));
    addPart(selection.segments.size(), tr("drawn line"), tr("drawn lines"));
    addPart(selection.guides.size(), tr("guide"), tr("guides"));
    addPart(selection.texts.size(), tr("text label"), tr("text labels"));
    addPart(selection.dimensions.size(), tr("dimension"), tr("dimensions"));
    summary_->setText(parts.join(QStringLiteral(", ")));

    QStringList lines;

    // Totals for a multi-selection: the sum is usually the reason several faces
    // were selected in the first place.
    if (selection.faces.size() > 1) {
        double totalArea = 0.0;
        for (int face : selection.faces)
            if (face >= 0 && face < mesh.faceCount()) totalArea += faceArea(mesh, face);
        lines << tr("Total area: <b>%1</b>").arg(area(totalArea, unit));
    }
    if (selection.edges.size() > 1) {
        double totalLength = 0.0;
        for (int halfEdge : selection.edges) {
            if (halfEdge < 0 || halfEdge >= mesh.halfEdgeCount()) continue;
            const wb::HalfEdge& edge = mesh.halfEdges()[halfEdge];
            if (edge.next < 0 || edge.next >= mesh.halfEdgeCount()) continue;
            totalLength += glm::length(mesh.vertices()[mesh.halfEdges()[edge.next].origin].position -
                                       mesh.vertices()[edge.origin].position);
        }
        lines << tr("Total length: <b>%1</b>").arg(length(totalLength, unit));
    }
    if (selection.segments.size() > 1) {
        double totalLength = 0.0;
        for (int segment : selection.segments) {
            if (segment < 0 || segment >= static_cast<int>(document.looseEdges().size())) continue;
            const wb::Segment& drawn = document.looseEdges()[segment];
            totalLength += glm::length(drawn.b - drawn.a);
        }
        lines << tr("Total length: <b>%1</b>").arg(length(totalLength, unit));
    }
    if (selection.guides.size() > 1) {
        double totalLength = 0.0;
        for (int guide : selection.guides) {
            if (guide < 0 || guide >= static_cast<int>(document.guides().size())) continue;
            const wb::Segment& measured = document.guides()[guide];
            totalLength += glm::length(measured.b - measured.a);
        }
        lines << tr("Total length: <b>%1</b>").arg(length(totalLength, unit));
    }

    wb::Vec3 selectionLow(0.0);
    wb::Vec3 selectionHigh(0.0);
    if (selectionBounds(document, &selectionLow, &selectionHigh))
        lines << tr("Extent: <b>%1</b>").arg(sizeText(selectionLow, selectionHigh, unit));

    double lowest = 0.0;
    if (document.selectionLowestZ(&lowest) && lowest < -1e-9)
        lines << tr("Below the ground: <b>%1</b>").arg(length(-lowest, unit));

    if (selection.edges.size() == 1) {
        const int halfEdge = selection.edges.front();
        if (halfEdge >= 0 && halfEdge < mesh.halfEdgeCount()) {
            const wb::HalfEdge& edge = mesh.halfEdges()[halfEdge];
            if (edge.next >= 0 && edge.next < mesh.halfEdgeCount()) {
                const wb::Vec3& first = mesh.vertices()[edge.origin].position;
                const wb::Vec3& second = mesh.vertices()[mesh.halfEdges()[edge.next].origin].position;
                const int adjacent = edge.twin >= 0 && edge.twin < mesh.halfEdgeCount() &&
                                              mesh.halfEdges()[edge.twin].face >= 0
                                          ? 2
                                          : (edge.face >= 0 ? 1 : 0);
                lines << tr("Length: %1").arg(length(glm::length(second - first), unit))
                      << tr("Start: %1").arg(coordinate(first, unit))
                      << tr("End: %1").arg(coordinate(second, unit))
                      << tr("Faces on this edge: %1").arg(adjacent);
            }
        }
    }

    if (selection.dimensions.size() == 1) {
        const int index = selection.dimensions.front();
        if (index >= 0 && index < static_cast<int>(document.dimensions().size()))
            lines << tr("Length: %1").arg(
                length(document.dimensions()[index].length(), unit));
    }

    if (selection.faces.size() == 1) {
        const int face = selection.faces.front();
        if (face >= 0 && face < mesh.faceCount()) {
            const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
            const std::size_t sides = loops.empty() ? 0 : loops.front().size();
            const std::size_t openings = loops.size() > 1 ? loops.size() - 1 : 0;

            lines << tr("Area: <b>%1</b>").arg(area(faceArea(mesh, face), unit))
                  << tr("Perimeter: %1").arg(length(facePerimeter(mesh, face), unit))
                  << tr("Sides: %1").arg(sides);
            if (openings > 0) lines << tr("Openings: %1").arg(openings);
            lines << tr("Normal: (%1, %2, %3)")
                         .arg(number(mesh.faceNormal(face).x))
                         .arg(number(mesh.faceNormal(face).y))
                         .arg(number(mesh.faceNormal(face).z));
            const QString collection = collectionOf(document, face);
            if (!collection.isEmpty()) lines << tr("In: <b>%1</b>").arg(collection);
        }
    }

    if (selection.vertices.size() == 1) {
        const int vertex = selection.vertices.front();
        if (vertex >= 0 && vertex < mesh.vertexCount())
            lines << tr("Position: %1").arg(coordinate(mesh.vertices()[vertex].position, unit))
                  << tr("Faces at this point: %1").arg(facesAtVertex(mesh, vertex));
    }

    if (selection.points.size() == 1) {
        const int point = selection.points.front();
        if (point >= 0 && point < static_cast<int>(document.points().size()))
            lines << tr("Position: %1")
                         .arg(coordinate(document.points()[point].position, unit));
    }

    if (selection.segments.size() == 1) {
        const int segment = selection.segments.front();
        if (segment >= 0 && segment < static_cast<int>(document.looseEdges().size())) {
            const wb::Segment& drawn = document.looseEdges()[segment];
            lines << tr("Length: %1").arg(length(glm::length(drawn.b - drawn.a), unit))
                  << tr("Start: %1").arg(coordinate(drawn.a, unit))
                  << tr("End: %1").arg(coordinate(drawn.b, unit));
        }
    }

    // A guide reads out like a drawn line, because that is what a measurement
    // is: two points and the distance between them.
    if (selection.guides.size() == 1) {
        const int guide = selection.guides.front();
        if (guide >= 0 && guide < static_cast<int>(document.guides().size())) {
            const wb::Segment& measured = document.guides()[guide];
            lines << tr("Length: %1").arg(length(glm::length(measured.b - measured.a), unit))
                  << tr("Start: %1").arg(coordinate(measured.a, unit))
                  << tr("End: %1").arg(coordinate(measured.b, unit));
        }
    }

    details_->setText(lines.join(QStringLiteral("<br>")));
}
