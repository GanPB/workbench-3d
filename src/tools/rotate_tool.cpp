#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Rotate
// ---------------------------------------------------------------------------

void RotateTool::activate()
{
    hasPivot_ = false;
    hasScreen_ = false;
    angle_ = 0.0;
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
    copyModifier_ = false;
    clearArrayState();
}

void RotateTool::clearArrayState()
{
    arrayAvailable_ = false;
    arrayPreviewCount_ = 0;
    arrayFaces_.clear();
    arrayInstances_.clear();
    arraySegments_.clear();
    arrayPivot_ = Vec3(0.0);
    arrayAxis_ = Vec3(0.0, 0.0, 1.0);
    arrayStep_ = 0.0;
}

void RotateTool::setSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                              const std::vector<int>& vertices,
                              const std::vector<int>& segments,
                              const std::vector<int>& instances)
{
    clearArrayState();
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
}

void RotateTool::hover(const InferQuery& query)
{
    if (!query.camera || !query.mesh) return;

    InferQuery local = query;
    local.anchor = nullptr;
    local.allowAxis = false;
    SnapHit hit = infer(local);
    if (hasPivot_) hit = planeFallback(local, axisPlaneAt(pivot_, axis_), hit);
    if (!hit.valid) return;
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

        // The pivot click also chooses the axis: the edge under the cursor, or
        // the face's normal, or the vertical axis in empty space. This is how
        // SketchUp picks a rotation plane.
        if (hoveredEdge_ >= 0) {
            const Mesh& mesh = document_.mesh();
            if (hoveredEdge_ < mesh.halfEdgeCount()) {
                const HalfEdge& edge = mesh.halfEdges()[hoveredEdge_];
                if (edge.origin >= 0 && edge.next >= 0) {
                    const int destination = mesh.halfEdges()[edge.next].origin;
                    if (destination >= 0) {
                        const Vec3 direction = mesh.vertices()[destination].position -
                                               mesh.vertices()[edge.origin].position;
                        if (glm::length(direction) > kGeometryEpsilon) axis_ = glm::normalize(direction);
                    }
                }
            }
        } else if (hoveredFace_ >= 0) {
            axis_ = document_.mesh().faceNormal(hoveredFace_);
        } else {
            axis_ = Vec3(0.0, 0.0, 1.0);
        }
        return;
    }

    // A camera orbit refreshes the hover without moving the pointer. Keep the
    // angle from the last real pointer position; push/pull does the same.
    if (hasScreen_ && glm::distance(query.screen, lastScreen_) <= 1e-9) return;
    lastScreen_ = query.screen;
    hasScreen_ = true;

    // The angle is measured in the plane perpendicular to the axis: `u` is the
    // reference direction and `v` completes the basis.
    const Vec3 relative = cursor_ - pivot_;
    const Vec3 helper = std::abs(axis_.z) < 0.9 ? Vec3(0.0, 0.0, 1.0) : Vec3(0.0, 1.0, 0.0);
    const Vec3 u = glm::normalize(glm::cross(helper, axis_));
    const Vec3 v = glm::cross(axis_, u);
    const glm::dvec2 components(glm::dot(relative, u), glm::dot(relative, v));
    if (glm::length(components) > kGeometryEpsilon) {
        angle_ = std::atan2(components.y, components.x);

        // The angle snaps to a quarter turn while the pointer is near one, so
        // right angles are easy to hit by hand and everything between them
        // turns as freely as the pointer moves. The preview rotates to the
        // snapped angle too, which is what the readout shows.
        constexpr double step = kRotateSnapDegrees * kDegreesToRadians;
        constexpr double tolerance = kRotateSnapDegreesTolerance * kDegreesToRadians;
        const double snapped = std::round(angle_ / step) * step;
        if (std::abs(angle_ - snapped) <= tolerance) angle_ = snapped;
    }
    updatePreview();
}

void RotateTool::updatePreview()
{
    preview_.clear();
    if (boundary_.empty()) return;

    const auto appendRotated = [this](const Vec3& pivot, const Vec3& axis, double radians) {
        const Vec3 normal = glm::normalize(axis);
        const double cosine = std::cos(radians);
        const double sine = std::sin(radians);
        const auto rotated = [pivot, normal, cosine, sine](const Vec3& point) {
            const Vec3 relative = point - pivot;
            return pivot + relative * cosine + glm::cross(normal, relative) * sine +
                   normal * (glm::dot(normal, relative) * (1.0 - cosine));
        };
        for (std::size_t i = 0; i + 1 < boundary_.size(); i += 2) {
            preview_.push_back(rotated(boundary_[i]));
            preview_.push_back(rotated(boundary_[i + 1]));
        }
    };

    if (!hasPivot_) {
        if (!arrayAvailable_ || arrayPreviewCount_ < 2) return;
        for (int copy = 1; copy < arrayPreviewCount_; ++copy)
            appendRotated(arrayPivot_, arrayAxis_, arrayStep_ * static_cast<double>(copy));
        return;
    }
    appendRotated(pivot_, axis_, angle_);
}

bool RotateTool::click(const InferQuery& query)
{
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
        angle_ = 0.0;
        clearArrayState();
        preview_.clear();
        return false;
    }

    if (std::abs(angle_) <= kGeometryEpsilon) return false;
    return applyAngle(angle_);
}

bool RotateTool::applyAngle(double radians)
{
    if (!hasPivot_ ||
        (movingVertexIndices_.empty() && segmentIndices_.empty() && instanceIds_.empty()) ||
        !std::isfinite(radians) || std::abs(radians) <= kGeometryEpsilon)
        return false;

    const bool wasCopy = copying();
    const Vec3 pivot = pivot_;
    const Vec3 axis = axis_;
    clearArrayState();
    bool changed = false;
    std::vector<int> copiedFaces;
    std::vector<int> copiedInstances;
    std::vector<int> copiedSegments;
    if (wasCopy) {
        if (!faces_.empty()) {
            changed = document_.copyFacesRotated(faces_, pivot, axis, radians);
            if (changed) copiedFaces = document_.selection().faces;
        }
        if (!instanceIds_.empty()) {
            const bool copied =
                document_.copyComponentInstancesRotated(instanceIds_, pivot, axis, radians);
            if (copied) {
                copiedInstances = document_.selection().instances;
                changed = true;
            }
        }
        std::vector<wb::Segment> lineSources;
        const wb::Mesh& mesh = document_.mesh();
        const auto onCopiedFace = [this, &mesh](int edgeIndex) {
            if (faces_.empty()) return false;
            const auto copied = [this](int face) {
                return face >= 0 &&
                       std::find(faces_.begin(), faces_.end(), face) != faces_.end();
            };
            const wb::HalfEdge& edge = mesh.halfEdges()[edgeIndex];
            if (copied(edge.face)) return true;
            return edge.twin >= 0 && copied(mesh.halfEdges()[edge.twin].face);
        };
        for (int edgeIndex : edges_) {
            if (edgeIndex < 0 || edgeIndex >= mesh.halfEdgeCount()) continue;
            // A box selection holds a face and its border edges together; the
            // rotated face brings its own edges, so do not also drop loose lines
            // over them.
            if (onCopiedFace(edgeIndex)) continue;
            const wb::HalfEdge& edge = mesh.halfEdges()[edgeIndex];
            if (edge.origin < 0 || edge.next < 0) continue;
            const int destination = mesh.halfEdges()[edge.next].origin;
            if (destination < 0) continue;
            lineSources.push_back(wb::Segment{mesh.vertices()[edge.origin].position,
                                              mesh.vertices()[destination].position});
        }
        for (int index : segmentIndices_) {
            if (index < 0 || index >= static_cast<int>(document_.looseEdges().size())) continue;
            lineSources.push_back(document_.looseEdges()[index]);
        }
        if (!lineSources.empty() &&
            document_.copySegmentsRotated(lineSources, pivot, axis, radians)) {
            copiedSegments = document_.selection().segments;
            changed = true;
        }
    } else if (!instanceIds_.empty()) {
        changed = document_.transformComponentInstances(instanceIds_,
                                                        rotationAbout(pivot, axis, radians));
    } else {
        changed = document_.rotateVertices(movingVertexIndices_, pivot, axis, radians,
                                           segmentIndices_);
    }
    hasPivot_ = false;
    hasScreen_ = false;
    angle_ = 0.0;
    preview_.clear();
    if (changed) {
        if (wasCopy) {
            setSelection(copiedFaces, {}, {}, copiedSegments, copiedInstances);
            if (!copiedFaces.empty() || !copiedInstances.empty() || !copiedSegments.empty()) {
                arrayFaces_ = copiedFaces;
                arrayInstances_ = copiedInstances;
                arraySegments_ = copiedSegments;
                arrayPivot_ = pivot;
                arrayAxis_ = axis;
                arrayStep_ = radians;
                arrayAvailable_ = true;
            }
        } else {
            setSelection(faces_, edges_, vertexIndices_, segmentIndices_, instanceIds_);
        }
    }
    return changed;
}

bool RotateTool::applyArray(int totalCount)
{
    if (!arrayAvailable_ || totalCount < 2 || totalCount > kMaxArrayCount) return false;
    std::vector<int> selectedFaces;
    std::vector<int> selectedInstances;
    std::vector<int> selectedSegments;
    bool changed = false;
    if (!arrayFaces_.empty() &&
        document_.arrayFacesRotated(arrayFaces_, arrayPivot_, arrayAxis_, arrayStep_, totalCount)) {
        selectedFaces = document_.selection().faces;
        changed = true;
    }
    if (!arrayInstances_.empty() &&
        document_.arrayComponentInstancesRotated(arrayInstances_, arrayPivot_, arrayAxis_,
                                                 arrayStep_, totalCount)) {
        selectedInstances = document_.selection().instances;
        changed = true;
    }
    if (!arraySegments_.empty() &&
        document_.arraySegmentsRotated(arraySegments_, arrayPivot_, arrayAxis_, arrayStep_,
                                       totalCount)) {
        selectedSegments = document_.selection().segments;
        changed = true;
    }
    if (!changed) return false;
    clearArrayState();
    setSelection(selectedFaces, {}, {}, selectedSegments, selectedInstances);
    return true;
}

bool RotateTool::previewArray(int totalCount)
{
    if (!arrayAvailable_ || totalCount < 2 || totalCount > kMaxArrayCount) {
        arrayPreviewCount_ = 0;
        updatePreview();
        return false;
    }
    arrayPreviewCount_ = totalCount;
    updatePreview();
    return true;
}

void RotateTool::clearArrayPreview()
{
    if (arrayPreviewCount_ == 0) return;
    arrayPreviewCount_ = 0;
    updatePreview();
}

bool RotateTool::previewAngle(double radians)
{
    if (!hasPivot_ || !std::isfinite(radians)) return false;
    angle_ = radians;
    updatePreview();
    return true;
}

Prompt RotateTool::prompt(Unit) const
{
    const std::size_t count =
        faces_.size() + edges_.size() + vertexIndices_.size() + segmentIndices_.size() +
        instanceIds_.size();
    if (!hasPivot_ && arrayAvailable_)
        return {"Array: type *N to repeat the last rotated copy (for example *5), or click a "
                "pivot to rotate"};
    if (count == 0 && !hasPivot_) return {"Rotate: select something, then click the pivot"};
    if (!hasPivot_)
        return copying() ? Prompt{"Rotate copy: click the pivot (an edge or face sets the axis)"}
                         : Prompt{"Rotate: click the pivot (an edge or face sets the axis)"};
    return copying()
               ? Prompt{"Rotate copy: %1 - click a point to set the angle, or type degrees",
                        nullptr, degreesText(angle_)}
               : Prompt{"Rotate: %1 - click a point to set the angle, or type degrees", nullptr,
                        degreesText(angle_)};
}

}  // namespace wb
