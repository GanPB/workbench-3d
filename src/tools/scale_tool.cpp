#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Scale
// ---------------------------------------------------------------------------

void ScaleTool::activate()
{
    hasPivot_ = false;
    hasReference_ = false;
    hasScreen_ = false;
    referenceDistance_ = 0.0;
    factors_ = Vec3(1.0, 1.0, 1.0);
    hoveredFace_ = -1;
    hoveredEdge_ = -1;
    hoveredVertex_ = -1;
    hoveredInstance_ = -1;
    hoveredKind_ = SelectionKind::None;
    preview_.clear();
    boundary_.clear();
    faces_.clear();
    edges_.clear();
    vertexIndices_.clear();
    segmentIndices_.clear();
    instanceIds_.clear();
    movingVertexIndices_.clear();
    snap_ = SnapHit{};
    handleActive_ = false;
    handleAxis_ = -1;
    handleSpan_ = 0.0;
    refusal_ = ScaleRefusal::None;
}

void ScaleTool::setSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                             const std::vector<int>& vertices,
                             const std::vector<int>& segments,
                             const std::vector<int>& instances)
{
    faces_ = faces;
    edges_ = edges;
    vertexIndices_ = vertices;
    segmentIndices_ = segments;
    instanceIds_ = instances;
    movingVertexIndices_.clear();
    boundary_.clear();
    collectSelection(document_, faces_, edges_, vertexIndices_, segmentIndices_,
                     &movingVertexIndices_, &boundary_);
    if (!instanceIds_.empty()) appendInstanceBoundary(document_, instanceIds_, &boundary_);
    mirrorSelection(document_, faces_, edges_, vertexIndices_, {}, segmentIndices_,
                    instanceIds_);
    preview_.clear();
    handleActive_ = false;
    handleAxis_ = -1;
    handleSpan_ = 0.0;
}

void ScaleTool::resetTransformState()
{
    hasPivot_ = false;
    hasReference_ = false;
    hasScreen_ = false;
    referenceDistance_ = 0.0;
    factors_ = Vec3(1.0, 1.0, 1.0);
    preview_.clear();
    handleActive_ = false;
    handleAxis_ = -1;
    handleSpan_ = 0.0;
}

double ScaleTool::handleSpanFromBoundary(int axis) const
{
    if (axis < 0 || axis > 2) return 0.0;
    double span = 0.0;
    for (const Vec3& point : boundary_)
        span = std::max(span, std::abs(point[axis] - pivot_[axis]));
    if (span > kGeometryEpsilon) return span;
    for (int vertex : movingVertexIndices_) {
        if (vertex < 0 || vertex >= document_.mesh().vertexCount()) continue;
        span = std::max(
            span, std::abs(document_.mesh().vertices()[static_cast<std::size_t>(vertex)].position[axis] -
                           pivot_[axis]));
    }
    return span;
}

double ScaleTool::currentSize() const
{
    if (handleActive_ && handleAxis_ >= 0 && handleAxis_ <= 2) {
        const double span = handleSpan_ > kGeometryEpsilon ? handleSpan_
                                                           : handleSpanFromBoundary(handleAxis_);
        return span * std::abs(factors_[handleAxis_]);
    }
    if (hasReference_) return referenceDistance_ * std::abs(factors_.x);
    return 0.0;
}

bool ScaleTool::parseHandleTyped(const std::string& text, Unit unit, bool* isLength,
                                 double* value)
{
    const auto trim = [](const std::string& raw) {
        const std::size_t first = raw.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return std::string();
        const std::size_t last = raw.find_last_not_of(" \t\r\n");
        return raw.substr(first, last - first + 1);
    };
    const std::string trimmed = trim(text);
    if (trimmed.empty()) return false;

    if (trimmed.size() >= 2 && (trimmed.back() == 'x' || trimmed.back() == 'X')) {
        const std::string number = trim(trimmed.substr(0, trimmed.size() - 1));
        if (number.empty()) return false;
        char* end = nullptr;
        const double factor = std::strtod(number.c_str(), &end);
        if (end == number.c_str() || *end != '\0' || !std::isfinite(factor) ||
            std::abs(factor) <= kGeometryEpsilon)
            return false;
        if (isLength) *isLength = false;
        if (value) *value = factor;
        return true;
    }

    const std::vector<std::string> parts = splitMeasurement(trimmed);
    if (parts.size() != 1) return false;
    double metres = 0.0;
    if (!parseLength(parts.front(), unit, false, &metres) || metres <= kGeometryEpsilon)
        return false;
    if (isLength) *isLength = true;
    if (value) *value = metres;
    return true;
}

void ScaleTool::hover(const InferQuery& query)
{
    if (!query.camera || !query.mesh) return;

    InferQuery local = query;
    local.anchor = nullptr;
    local.allowAxis = false;
    SnapHit hit = infer(local);
    if (hasPivot_) hit = planeFallback(local, cameraPlaneAt(local, pivot_), hit);
    if (!hit.valid) return;
    // A point not on geometry or a face lies on the grid; quantising its ground
    // coordinates to the grid step gives the same whole-cell snap the handles get.
    if (hit.kind == SnapKind::None && gridStep_ > kGeometryEpsilon) {
        hit.point.x = std::round(hit.point.x / gridStep_) * gridStep_;
        hit.point.y = std::round(hit.point.y / gridStep_) * gridStep_;
    }
    snap_ = hit;
    cursor_ = hit.point;

    if (!hasPivot_) {
        hoveredVertex_ = pickVisibleVertex(query, query.tolerancePixels);
        hoveredEdge_ = hoveredVertex_ < 0 ? pickVisibleEdge(query, query.tolerancePixels) : -1;
        hoveredSegment_ = hoveredEdge_ < 0 && query.segments
                              ? pickSegment(*query.segments, *query.camera, query.screen,
                                            query.tolerancePixels)
                              : -1;
        if (hoveredSegment_ >= 0 && !query.seeThrough &&
            hiddenBehindFaces(*query.mesh, *query.camera,
                              closestPointOnSegment((*query.segments)[hoveredSegment_],
                                                    *query.camera, query.screen)))
            hoveredSegment_ = -1;
        hoveredFace_ = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
        hoveredInstance_ = -1;
        hoveredKind_ = hoveredVertex_ >= 0      ? SelectionKind::Vertex
                       : hoveredEdge_ >= 0      ? SelectionKind::Edge
                       : hoveredSegment_ >= 0   ? SelectionKind::Segment
                       : hoveredFace_ >= 0      ? SelectionKind::Face
                                                : SelectionKind::None;
        if (document_.activeComponent() < 0) {
            const InstancePick instance =
                pickComponentInstance(document_, *query.mesh, *query.camera, query.screen,
                                      hoveredFace_);
            if (instance.instanceId >= 0) {
                hoveredFace_ = -1;
                hoveredEdge_ = -1;
                hoveredVertex_ = -1;
                hoveredSegment_ = -1;
                hoveredInstance_ = instance.instanceId;
                hoveredKind_ = SelectionKind::Instance;
                cursor_ = instance.point;
            }
        }
        return;
    }

    if (hasScreen_ && glm::distance(query.screen, lastScreen_) <= 1e-9) return;
    lastScreen_ = query.screen;
    hasScreen_ = true;

    if (hasReference_) {
        const double distance = glm::distance(cursor_, pivot_);
        if (referenceDistance_ > kGeometryEpsilon) {
            const double factor = std::max(distance / referenceDistance_, kGeometryEpsilon);
            factors_ = Vec3(factor, factor, factor);
        }
        updatePreview();
    }
}

void ScaleTool::updatePreview()
{
    preview_.clear();
    if (!hasPivot_ || boundary_.empty()) return;

    for (std::size_t i = 0; i + 1 < boundary_.size(); i += 2) {
        preview_.push_back(pivot_ + (boundary_[i] - pivot_) * factors_);
        preview_.push_back(pivot_ + (boundary_[i + 1] - pivot_) * factors_);
    }
}

bool ScaleTool::click(const InferQuery& query)
{
    refusal_ = ScaleRefusal::None;
    hover(query);

    if (!hasPivot_) {
        const bool hasSelection = !faces_.empty() || !edges_.empty() ||
                                  !vertexIndices_.empty() || !segmentIndices_.empty() ||
                                  !instanceIds_.empty();
        // Pressing a component that is not the one being transformed picks it
        // up instead, the same way Move does, so a run of them can be turned
        // or scaled without returning to the pointer tool.
        if (hasSelection) {
            std::vector<int> pressed;
            if (hoveredKind_ == SelectionKind::Face &&
                !faceIsInOpenComponent(document_, hoveredFace_)) {
                pressed = document_.groupFacesForFace(hoveredFace_);
                if (pressed.empty()) {
                    const std::vector<int> solid =
                        ungroupedBoardFacesAt(document_, hoveredFace_);
                    if (!solid.empty() &&
                        !selectionTouchesSolid(document_, faces_, edges_, vertexIndices_,
                                               solid))
                        pressed = solid;
                }
            } else if (hoveredKind_ == SelectionKind::Edge) {
                pressed = pickedGroupFacesForEdge(document_, hoveredEdge_);
                if (pressed.empty() && hoveredEdge_ >= 0 &&
                    hoveredEdge_ < document_.mesh().halfEdgeCount()) {
                    const std::vector<int> solid = ungroupedBoardFacesAt(
                        document_, document_.mesh().halfEdges()[hoveredEdge_].face);
                    if (!solid.empty() &&
                        !selectionTouchesSolid(document_, faces_, edges_, vertexIndices_,
                                               solid))
                        pressed = solid;
                }
            } else if (hoveredKind_ == SelectionKind::Vertex) {
                pressed = pickedGroupFacesForVertex(document_, hoveredVertex_);
                if (pressed.empty()) {
                    const std::vector<int> solid =
                        pickedMoveFacesForVertex(document_, hoveredVertex_);
                    if (!solid.empty() &&
                        !selectionTouchesSolid(document_, faces_, edges_, vertexIndices_,
                                               solid))
                        pressed = solid;
                }
            } else if (hoveredKind_ == SelectionKind::Instance &&
                     std::find(instanceIds_.begin(), instanceIds_.end(), hoveredInstance_) ==
                         instanceIds_.end())
                setSelection({}, {}, {}, {}, {hoveredInstance_});

            if (!pressed.empty() &&
                !std::all_of(pressed.begin(), pressed.end(), [this](int face) {
                    return std::find(faces_.begin(), faces_.end(), face) != faces_.end();
                }))
                setSelection(pressed, {}, {});
        }

        if (faces_.empty() && edges_.empty() && vertexIndices_.empty() &&
            segmentIndices_.empty() && instanceIds_.empty()) {
            if (hoveredKind_ == SelectionKind::Face)
                setSelection(pickedMoveFaces(document_, hoveredFace_), {}, {});
            else if (hoveredKind_ == SelectionKind::Edge) {
                const std::vector<int> members =
                    pickedMoveFacesForEdge(document_, hoveredEdge_);
                if (members.empty())
                    setSelection({}, curveEdgeRun(document_.mesh(), hoveredEdge_), {});
                else
                    setSelection(members, {}, {});
            } else if (hoveredKind_ == SelectionKind::Vertex) {
                const std::vector<int> members =
                    pickedMoveFacesForVertex(document_, hoveredVertex_);
                if (members.empty())
                    setSelection({}, {}, {hoveredVertex_});
                else
                    setSelection(members, {}, {});
            } else if (hoveredKind_ == SelectionKind::Segment)
                setSelection({}, {}, {}, {hoveredSegment_});
            else if (hoveredKind_ == SelectionKind::Instance)
                setSelection({}, {}, {}, {}, {hoveredInstance_});
            else
                return false;
        }
        if (movingVertexIndices_.empty() && segmentIndices_.empty() && instanceIds_.empty())
            return false;
        pivot_ = cursor_;
        hasPivot_ = true;
        hasScreen_ = true;
        lastScreen_ = query.screen;
        factors_ = Vec3(1.0, 1.0, 1.0);
        preview_.clear();
        return false;
    }

    if (!hasReference_) {
        referenceDistance_ = glm::distance(cursor_, pivot_);
        if (referenceDistance_ <= kGeometryEpsilon) return false;
        hasReference_ = true;
        hasScreen_ = true;
        lastScreen_ = query.screen;
        factors_ = Vec3(1.0, 1.0, 1.0);
        return false;
    }

    return applyFactors(factors_);
}

bool ScaleTool::applyFactor(double factor)
{
    return applyFactors(Vec3(factor, factor, factor));
}

bool ScaleTool::previewFactor(double factor)
{
    return previewFactors(Vec3(factor, factor, factor));
}

bool ScaleTool::applyFactors(const Vec3& factors)
{
    if (!hasPivot_ ||
        (movingVertexIndices_.empty() && segmentIndices_.empty() && instanceIds_.empty())) {
        refusal_ = ScaleRefusal::NoSelection;
        resetTransformState();
        return false;
    }
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(factors[axis]) ||
            std::abs(factors[axis]) <= kGeometryEpsilon) {
            refusal_ = ScaleRefusal::InvalidFactor;
            resetTransformState();
            return false;
        }
    }

    // A mirrored scale rebuilds the mesh, so half-edge indices can move. Keep
    // the selected edges by their stable ids rather than their old indices.
    std::vector<int> edgeIds;
    edgeIds.reserve(edges_.size());
    for (int edge : edges_) edgeIds.push_back(document_.mesh().edgeId(edge));

    bool changed = false;
    if (!instanceIds_.empty())
        changed = document_.transformComponentInstances(
            instanceIds_, scalingAbout(pivot_, factors));
    else
        changed = document_.scaleVertices(movingVertexIndices_, pivot_, factors,
                                          segmentIndices_);
    if (!changed) {
        const bool identity = std::abs(factors.x - 1.0) <= kGeometryEpsilon &&
                              std::abs(factors.y - 1.0) <= kGeometryEpsilon &&
                              std::abs(factors.z - 1.0) <= kGeometryEpsilon;
        refusal_ = identity ? ScaleRefusal::NoChange : ScaleRefusal::NonPlanar;
        resetTransformState();
        return false;
    }
    resetTransformState();
    if (!instanceIds_.empty()) {
        setSelection(faces_, edges_, vertexIndices_, segmentIndices_, instanceIds_);
    } else {
        std::vector<int> edges;
        for (int id : edgeIds) {
            const int edge = document_.mesh().halfEdgeByEdgeId(id);
            if (edge >= 0) edges.push_back(edge);
        }
        setSelection(faces_, edges, vertexIndices_, segmentIndices_);
    }
    return true;
}

bool ScaleTool::previewFactors(const Vec3& factors)
{
    if (!hasPivot_) return false;
    for (int axis = 0; axis < 3; ++axis) {
        if (!std::isfinite(factors[axis]) ||
            std::abs(factors[axis]) <= kGeometryEpsilon)
            return false;
    }
    refusal_ = ScaleRefusal::None;
    factors_ = factors;
    updatePreview();
    return true;
}

bool ScaleTool::beginHandle(const Vec3& pivot, int axis, double span)
{
    if (movingVertexIndices_.empty() && segmentIndices_.empty() && instanceIds_.empty())
        return false;
    pivot_ = pivot;
    hasPivot_ = true;
    hasReference_ = false;
    hasScreen_ = false;
    referenceDistance_ = 0.0;
    factors_ = Vec3(1.0, 1.0, 1.0);
    refusal_ = ScaleRefusal::None;
    handleActive_ = true;
    handleAxis_ = axis >= 0 && axis <= 2 ? axis : -1;
    handleSpan_ = span > kGeometryEpsilon
                      ? span
                      : (handleAxis_ >= 0 ? handleSpanFromBoundary(handleAxis_) : 0.0);
    updatePreview();
    return true;
}

bool ScaleTool::previewHandleFactor(int axis, double factor)
{
    if (axis < 0 || axis > 2 || !hasPivot_) return false;
    handleActive_ = true;
    handleAxis_ = axis;
    if (handleSpan_ <= kGeometryEpsilon) handleSpan_ = handleSpanFromBoundary(axis);
    Vec3 factors(1.0);
    factors[axis] = factor;
    return previewFactors(factors);
}

bool ScaleTool::previewHandleLength(double targetLength)
{
    if (!handleActive_ || handleAxis_ < 0 || handleAxis_ > 2 || !hasPivot_) return false;
    if (!std::isfinite(targetLength) || targetLength <= kGeometryEpsilon) return false;
    const double span = handleSpan_ > kGeometryEpsilon ? handleSpan_
                                                       : handleSpanFromBoundary(handleAxis_);
    if (span <= kGeometryEpsilon) {
        refusal_ = ScaleRefusal::NoAxis;
        return false;
    }
    handleSpan_ = span;
    Vec3 factors(1.0);
    factors[handleAxis_] = targetLength / span;
    return previewFactors(factors);
}

bool ScaleTool::commitHandle()
{
    if (!hasPivot_) return false;
    const bool changed = applyFactors(factors_);
    handleActive_ = false;
    return changed;
}

bool ScaleTool::applyHandleLength(double targetLength)
{
    if (!previewHandleLength(targetLength)) {
        if (refusal_ == ScaleRefusal::None) refusal_ = ScaleRefusal::InvalidFactor;
        resetTransformState();
        return false;
    }
    return commitHandle();
}

Prompt ScaleTool::prompt(Unit unit) const
{
    if (refusal_ != ScaleRefusal::None) {
        Prompt refused;
        refused.alert = true;
        switch (refusal_) {
        case ScaleRefusal::NoSelection:
            refused.text = "Scale refused: select something to scale first.";
            break;
        case ScaleRefusal::InvalidFactor:
            refused.text = "Scale refused: a factor must be finite and not zero.";
            break;
        case ScaleRefusal::NoChange:
            refused.text = "Scale refused: that scale would not change the size.";
            break;
        case ScaleRefusal::NonPlanar:
            refused.text = "Scale refused: that scale would bend a face out of its plane. "
                           "Scale along the face's own axes or uniformly.";
            break;
        case ScaleRefusal::NoAxis:
            refused.text = "Scale refused: the handle has no length along that axis.";
            break;
        case ScaleRefusal::None:
            break;
        }
        return refused;
    }
    const std::size_t count =
        faces_.size() + edges_.size() + vertexIndices_.size() + segmentIndices_.size() +
        instanceIds_.size();
    if (count == 0 && !hasPivot_) return {"Scale: select something, then click the pivot"};
    // The axis handles are on screen as soon as there is a selection, so the
    // prompt points at both ways in rather than only the click-pivot flow.
    if (!hasPivot_) return {"Scale: click the pivot point, or drag a coloured handle"};
    if (handleActive_ && handleAxis_ >= 0 && handleAxis_ <= 2) {
        Prompt sizing;
        sizing.text =
            "Scale %1: %2 (%3x) — drag, or type a target size like 900 mm or a factor like 1.5x";
        sizing.name = handleAxis_ == 0 ? "X" : (handleAxis_ == 1 ? "Y" : "Z");
        sizing.first = formatLength(currentSize(), unit);
        sizing.second = formatNumber(std::abs(factors_[handleAxis_]), Unit::Meter);
        return sizing;
    }
    if (!hasReference_)
        return {"Scale: click a reference point to set the original size, or type a factor"};
    Prompt sizing;
    sizing.text = "Scale: %1x, size %2 — click a point to set the size, or type a factor "
                  "(x,y,z for per-axis)";
    sizing.first = formatNumber(factors_.x, Unit::Meter);
    sizing.second = formatLength(currentSize(), unit);
    return sizing;
}

}  // namespace wb
