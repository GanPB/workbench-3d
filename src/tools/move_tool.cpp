#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Move
// ---------------------------------------------------------------------------

void MoveTool::activate()
{
    // Leaving the tool, pressing Escape or switching mid-drag abandons the
    // gesture, and an abandoned drag puts the geometry back where it started.
    document_.cancelMove();
    hasBase_ = false;
    allowBelowGround_ = false;
    copyModifier_ = false;
    suspendBoardSnap_ = false;
    snap_ = SnapHit{};
    hoveredFace_ = -1;
    hoveredEdge_ = -1;
    hoveredVertex_ = -1;
    hoveredPoint_ = -1;
    hoveredInstance_ = -1;
    hoveredKind_ = SelectionKind::None;
    preview_.clear();
    boundary_.clear();
    faces_.clear();
    edges_.clear();
    vertexIndices_.clear();
    pointIndices_.clear();
    segmentIndices_.clear();
    instanceIds_.clear();
    movingVertexIndices_.clear();
    preDragValid_ = false;
    selectionLowestZ_ = 0.0;
    movingBoard_ = BoardShape{};
    movingBoardGroup_ = -1;
    boardSnap_ = BoardSnapCandidate{};
    boardSnapPreview_.clear();
    clearArrayState();
}

void MoveTool::clearArrayState()
{
    arrayAvailable_ = false;
    arrayPreviewCount_ = 0;
    arrayFaces_.clear();
    arrayInstances_.clear();
    arraySegments_.clear();
    arrayPoints_.clear();
    arrayDelta_ = Vec3(0.0);
}

void MoveTool::setSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                            const std::vector<int>& vertices, const std::vector<int>& points,
                            const std::vector<int>& segments, const std::vector<int>& instances)
{
    clearArrayState();
    faces_ = faces;
    edges_ = edges;
    vertexIndices_ = vertices;
    pointIndices_ = points;
    segmentIndices_ = segments;
    instanceIds_ = instances;
    movingVertexIndices_.clear();
    boundary_.clear();

    const Mesh& mesh = document_.mesh();
    const auto addVertex = [this](int vertex) {
        if (std::find(movingVertexIndices_.begin(), movingVertexIndices_.end(), vertex) ==
            movingVertexIndices_.end())
            movingVertexIndices_.push_back(vertex);
    };

    for (int face : faces_) {
        if (face < 0 || face >= mesh.faceCount()) continue;
        const std::vector<int> loop = mesh.faceLoop(face);
        for (std::size_t i = 0; i < loop.size(); ++i) {
            addVertex(loop[i]);
            boundary_.push_back(mesh.vertices()[loop[i]].position);
            boundary_.push_back(mesh.vertices()[loop[(i + 1) % loop.size()]].position);
        }
    }

    for (int edgeIndex : edges_) {
        if (edgeIndex < 0 || edgeIndex >= mesh.halfEdgeCount()) continue;
        const HalfEdge& edge = mesh.halfEdges()[edgeIndex];
        if (edge.origin < 0 || edge.next < 0) continue;
        const int destination = mesh.halfEdges()[edge.next].origin;
        if (destination < 0) continue;
        addVertex(edge.origin);
        addVertex(destination);
        boundary_.push_back(mesh.vertices()[edge.origin].position);
        boundary_.push_back(mesh.vertices()[destination].position);
    }

    for (int vertex : vertexIndices_) {
        if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
        addVertex(vertex);
    }

    // The selection's lowest point, so a drag without Ctrl can stop on the
    // ground rather than sinking the object through it.
    bool haveLowest = false;
    selectionLowestZ_ = 0.0;
    for (int vertex : movingVertexIndices_) {
        if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
        const double z = mesh.vertices()[vertex].position.z;
        if (!haveLowest || z < selectionLowestZ_) selectionLowestZ_ = z;
        haveLowest = true;
    }
    for (int index : pointIndices_) {
        if (index < 0 || index >= static_cast<int>(document_.points().size())) continue;
        const double z = document_.points()[index].position.z;
        if (!haveLowest || z < selectionLowestZ_) selectionLowestZ_ = z;
        haveLowest = true;
    }
    for (int index : segmentIndices_) {
        if (index < 0 || index >= static_cast<int>(document_.looseEdges().size())) continue;
        const Segment& line = document_.looseEdges()[index];
        boundary_.push_back(line.a);
        boundary_.push_back(line.b);
        const double low = std::min(line.a.z, line.b.z);
        if (!haveLowest || low < selectionLowestZ_) selectionLowestZ_ = low;
        haveLowest = true;
    }
    if (!instanceIds_.empty()) {
        std::vector<Vec3> corners;
        appendInstanceBoundary(document_, instanceIds_, &boundary_, &corners);
        for (const Vec3& corner : corners) {
            if (!haveLowest || corner.z < selectionLowestZ_) selectionLowestZ_ = corner.z;
            haveLowest = true;
        }
    }

    mirrorSelection(document_, faces_, edges_, vertexIndices_, pointIndices_, segmentIndices_,
                    instanceIds_);
    updateMovingBoard();
    preview_.clear();
}

void MoveTool::updateMovingBoard()
{
    movingBoard_ = BoardShape{};
    boardSnapPrep_ = BoardSnapPrep{};
    movingBoardGroup_ = -1;
    if (faces_.empty()) return;
    // An area selection catches a board's faces along with its border edges and
    // vertices. Those extra picks belong to the same board, so they must not
    // stop board snapping; unrelated lines, points or placements still do.
    if (!pointIndices_.empty() || !segmentIndices_.empty() || !instanceIds_.empty()) return;
    movingBoard_ = boardShapeForSelection(document_, faces_);
    if (!movingBoard_.valid) return;
    const Mesh& mesh = document_.mesh();
    std::vector<char> selectedFace(static_cast<std::size_t>(mesh.faceCount()), 0);
    for (int face : faces_) {
        if (face >= 0 && face < mesh.faceCount()) selectedFace[static_cast<std::size_t>(face)] = 1;
    }
    std::vector<char> selectedVertex(static_cast<std::size_t>(mesh.vertexCount()), 0);
    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (!selectedFace[static_cast<std::size_t>(face)]) continue;
        for (int vertex : mesh.faceLoop(face)) {
            if (vertex >= 0 && vertex < mesh.vertexCount())
                selectedVertex[static_cast<std::size_t>(vertex)] = 1;
        }
    }
    for (int edgeIndex : edges_) {
        if (edgeIndex < 0 || edgeIndex >= mesh.halfEdgeCount()) return;
        const HalfEdge& edge = mesh.halfEdges()[static_cast<std::size_t>(edgeIndex)];
        const bool onFace = edge.face >= 0 && edge.face < mesh.faceCount() &&
                            selectedFace[static_cast<std::size_t>(edge.face)];
        const int twin = edge.twin;
        const bool onTwin = twin >= 0 && twin < mesh.halfEdgeCount() &&
                            mesh.halfEdges()[static_cast<std::size_t>(twin)].face >= 0 &&
                            mesh.halfEdges()[static_cast<std::size_t>(twin)].face < mesh.faceCount() &&
                            selectedFace[static_cast<std::size_t>(
                                mesh.halfEdges()[static_cast<std::size_t>(twin)].face)];
        if (!onFace && !onTwin) {
            movingBoard_ = BoardShape{};
            return;
        }
    }
    for (int vertex : vertexIndices_) {
        if (vertex < 0 || vertex >= mesh.vertexCount() ||
            !selectedVertex[static_cast<std::size_t>(vertex)]) {
            movingBoard_ = BoardShape{};
            return;
        }
    }
    movingBoardGroup_ = movingBoard_.groupId;
    boardSnapPrep_ = prepareBoardSnap(document_, movingBoard_);
}

bool MoveTool::hitIsMovingGeometry(const SnapHit& snap) const
{
    if (!snap.valid) return false;

    const auto moves = [this](int vertex) {
        return std::find(movingVertexIndices_.begin(), movingVertexIndices_.end(), vertex) !=
               movingVertexIndices_.end();
    };

    if (snap.kind == SnapKind::Point)
        return snap.marker >= 0 &&
               std::find(pointIndices_.begin(), pointIndices_.end(), snap.marker) !=
                   pointIndices_.end();

    if (snap.kind == SnapKind::Endpoint) return snap.vertex >= 0 && moves(snap.vertex);

    const Mesh& mesh = document_.mesh();
    if (snap.kind == SnapKind::Midpoint || snap.kind == SnapKind::OnEdge) {
        if (snap.edge < 0 || snap.edge >= mesh.halfEdgeCount()) return false;
        const HalfEdge& edge = mesh.halfEdges()[snap.edge];
        if (edge.next < 0) return false;
        const int destination = mesh.halfEdges()[edge.next].origin;
        return moves(edge.origin) && moves(destination);
    }

    // A face is moving only when all of it travels with the drag. A neighbour
    // that merely stretches keeps some of its corners and stays a fair target.
    if (snap.face >= 0 && snap.face < mesh.faceCount()) {
        for (const std::vector<int>& loop : mesh.faceLoops(snap.face))
            for (int vertex : loop)
                if (!moves(vertex)) return false;
        return true;
    }
    return false;
}

void MoveTool::hover(const InferQuery& query)
{
    if (!query.camera || !query.mesh) return;

    InferQuery local = query;
    local.anchor = hasBase_ ? &base_ : nullptr;
    // A move is not a drawing operation. With the anchor set, inference offers
    // the red, green and blue axis lines running through the base point, ranked
    // above a face hit, so any drag that passed within the snap tolerance of
    // one of those lines jumped onto it and the selection could not be set down
    // between the axes. Axis inference is what makes lines straight; a move is
    // free, and the arrow-key lock (lockedAxis) is the deliberate way to
    // constrain it. Edge, vertex, midpoint and face snaps still apply.
    local.allowAxis = false;
    // Inference reads the model as it stood when the drag began. The object is
    // travelling with the cursor, and reading it where it now is would both hide
    // the geometry it is being put onto and take away the plane it slides along.
    if (hasBase_ && !copying() && preDragValid_) local.mesh = &preDrag_;
    SnapHit hit = infer(local);

    // The drag must not stick to the geometry it is moving. Inference offers the
    // selection's own corners, midpoints and edges — and with the object
    // travelling under the cursor they sit exactly on the pointer — so those
    // targets would hold the object at itself. Treat them as no geometry at
    // all, so the drag behaves like a move over empty space.
    if (hasBase_ && hitIsMovingGeometry(hit)) {
        hit = SnapHit{};
        hit.kind = SnapKind::None;
    }

    // A move is free in all three axes: with no geometry to land on, the
    // selection travels in the plane through the base that faces the camera, so
    // it stays under the cursor and moves sideways, up and down in one gesture.
    // The camera's right vector is level, so a sideways drag keeps the height;
    // dragging up or down changes it. Real geometry still wins, because landing
    // exactly on a face or edge is the whole point of a move.
    if (hasBase_ && query.lockedAxis < 0 && (!hit.valid || hit.kind == SnapKind::None)) {
        const Ray ray = query.camera->rayThrough(query.screen);
        const Vec3 towardsEye = glm::normalize(query.camera->target() - query.camera->eye());
        const double denominator = glm::dot(ray.dir, towardsEye);
        if (std::abs(denominator) > 1e-12) {
            const double t = glm::dot(base_ - ray.origin, towardsEye) / denominator;
            if (t > 0.0) {
                hit = SnapHit{};
                hit.valid = true;
                hit.kind = SnapKind::None;
                hit.point = ray.origin + ray.dir * t;
            }
        }
    }
    // A locked axis already has its point. With nothing to aim at, keep the
    // last target rather than freezing the drag on a stale one.
    if (!hit.valid) return;

    // The floor. The drag follows the cursor down as far as the ground unless
    // Ctrl is held: then the selection may be taken under the grid. An object
    // already below the ground keeps the depth it has instead of being pushed
    // back up. Stopping the drag takes the height the pointer is at on the
    // horizontal line through the ground, rather than dropping Z on the point:
    // moving one coordinate alone would slide the target off the cursor.
    if (hasBase_ && !allowBelowGround_) {
        const double floorZ = std::min(selectionLowestZ_, 0.0);
        if (selectionLowestZ_ + (hit.point.z - base_.z) < floorZ) {
            const double targetZ = base_.z + (floorZ - selectionLowestZ_);
            const Ray ray = query.camera->rayThrough(query.screen);
            if (query.lockedAxis < 0 && std::abs(ray.dir.z) > 1e-9) {
                const double t = (targetZ - ray.origin.z) / ray.dir.z;
                hit.point = t > 0.0 ? ray.origin + ray.dir * t : Vec3(hit.point.x, hit.point.y, targetZ);
            } else {
                hit.point.z = targetZ;
            }
        }
    }

    boardSnap_ = BoardSnapCandidate{};
    boardSnapPreview_.clear();
    if (hasBase_ && boardSnapping_ && !suspendBoardSnap_ && movingBoard_.valid &&
        query.lockedAxis < 0) {
        const Vec3 rawTarget = hit.point;
        const Vec3 rawDelta = rawTarget - base_;
        BoardSnapCandidate candidate = findBoardSnap(document_, movingBoard_, boardSnapPrep_,
                                                     rawTarget, rawDelta, *query.camera,
                                                     query.screen);
        if (candidate.valid) {
            const double floorZ = std::min(selectionLowestZ_, 0.0);
            if (allowBelowGround_ || selectionLowestZ_ + candidate.translation.z >= floorZ - 1e-9) {
                boardSnap_ = std::move(candidate);
                boardSnapPreview_ = boardSnap_.preview;
                hit.point = base_ + boardSnap_.translation;
                hit.kind = SnapKind::None;
                hit.valid = true;
                hit.hasReference = false;
            }
        }
    }

    snap_ = hit;
    target_ = hit.point;

    if (!hasBase_) {
        // Same rule as selection: what a face hides cannot be picked.
        const auto hidden = [&query](const Vec3& point) {
            return !query.seeThrough && hiddenBehindFaces(*query.mesh, *query.camera, point);
        };

        // A point marker is picked before the face or edge behind it, the same
        // way the selection tool takes it.
        hoveredPoint_ = pickPointMarker(document_, query, query.tolerancePixels);
        hoveredFace_ = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
        hoveredVertex_ = pickVertex(*query.mesh, *query.camera, query.screen,
                                    query.tolerancePixels, query.cache);
        if (hoveredVertex_ >= 0 &&
            hidden(query.mesh->vertices()[hoveredVertex_].position))
            hoveredVertex_ = -1;
        hoveredEdge_ = hoveredVertex_ < 0
                           ? pickEdge(*query.mesh, *query.camera, query.screen,
                                      query.tolerancePixels, query.cache)
                           : -1;
        if (hoveredEdge_ >= 0 &&
            hidden(closestPointOnHalfEdge(*query.mesh, *query.camera, hoveredEdge_,
                                          query.screen)))
            hoveredEdge_ = -1;
        hoveredSegment_ = hoveredEdge_ < 0 && query.segments
                              ? pickSegment(*query.segments, *query.camera, query.screen,
                                            query.tolerancePixels)
                              : -1;
        if (hoveredSegment_ >= 0 &&
            hidden(closestPointOnSegment((*query.segments)[hoveredSegment_], *query.camera,
                                         query.screen)))
            hoveredSegment_ = -1;
        hoveredInstance_ = -1;
        hoveredKind_ = hoveredPoint_ >= 0      ? SelectionKind::Point
                       : hoveredVertex_ >= 0   ? SelectionKind::Vertex
                       : hoveredEdge_ >= 0     ? SelectionKind::Edge
                       : hoveredSegment_ >= 0  ? SelectionKind::Segment
                       : hoveredFace_ >= 0     ? SelectionKind::Face
                                               : SelectionKind::None;
        if (document_.activeComponent() < 0) {
            const InstancePick instance =
                pickComponentInstance(document_, *query.mesh, *query.camera, query.screen,
                                      hoveredFace_);
            if (instance.instanceId >= 0) {
                hoveredFace_ = -1;
                hoveredEdge_ = -1;
                hoveredVertex_ = -1;
                hoveredPoint_ = -1;
                hoveredSegment_ = -1;
                hoveredInstance_ = instance.instanceId;
                hoveredKind_ = SelectionKind::Instance;
                target_ = instance.point;
                snap_ = SnapHit{};
                snap_.valid = true;
                snap_.point = instance.point;
            }
        }
    }

    updatePreview();
}

void MoveTool::setCopyModifier(bool on)
{
    if (copyModifier_ == on) return;
    copyModifier_ = on;
    if (!hasBase_) return;

    if (copying()) {
        // The source stays where it is and a ghost shows where the copy lands.
        document_.cancelMove();
        preDragValid_ = false;
    } else {
        beginDrag();
    }
    updatePreview();
}

void MoveTool::beginDrag()
{
    // Inference reads the model as it stood when the drag began, so it is
    // captured before the first step.
    updateMovingBoard();
    preDrag_ = document_.mesh();
    preDragValid_ = true;
    document_.beginMove(movingVertexIndices_, segmentIndices_, pointIndices_, instanceIds_);
}

void MoveTool::updatePreview()
{
    preview_.clear();
    if (!hasBase_) {
        if (!arrayAvailable_ || arrayPreviewCount_ < 2 || boundary_.empty()) return;
        for (int copy = 1; copy < arrayPreviewCount_; ++copy) {
            const Vec3 shift = arrayDelta_ * static_cast<double>(copy);
            for (std::size_t i = 0; i + 1 < boundary_.size(); i += 2) {
                preview_.push_back(boundary_[i] + shift);
                preview_.push_back(boundary_[i + 1] + shift);
            }
        }
        return;
    }

    const Vec3 delta = target_ - base_;
    if (copying()) {
        for (std::size_t i = 0; i + 1 < boundary_.size(); i += 2) {
            preview_.push_back(boundary_[i] + delta);
            preview_.push_back(boundary_[i + 1] + delta);
        }
        return;
    }

    // A move takes the geometry with it, so no outline is left behind: the
    // moving object is its own feedback and an old-position wireframe only
    // clutters small corrections. Copies still ghost at their target above.
    document_.updateMove(delta);
}

bool MoveTool::click(const InferQuery& query)
{
    WB_PROFILE_SCOPE("MoveTool::click");
    hover(query);

    if (!hasBase_) {
        const bool hasSelection = !faces_.empty() || !edges_.empty() ||
                                  !vertexIndices_.empty() || !pointIndices_.empty() ||
                                  !segmentIndices_.empty() || !instanceIds_.empty();
        // Pressing a component that is not the one being moved picks it up
        // instead of dragging the old selection: a row of components can be
        // placed without a trip through the select tool between each one.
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
                setSelection({}, {}, {}, {}, {}, {hoveredInstance_});

            if (!pressed.empty() &&
                !std::all_of(pressed.begin(), pressed.end(), [this](int face) {
                    return std::find(faces_.begin(), faces_.end(), face) != faces_.end();
                }))
                setSelection(pressed, {}, {});
        }

        if (faces_.empty() && edges_.empty() && vertexIndices_.empty() &&
            pointIndices_.empty() && segmentIndices_.empty() && instanceIds_.empty()) {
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
            } else if (hoveredKind_ == SelectionKind::Point)
                setSelection({}, {}, {}, {hoveredPoint_});
            else if (hoveredKind_ == SelectionKind::Segment)
                setSelection({}, {}, {}, {}, {hoveredSegment_});
            else if (hoveredKind_ == SelectionKind::Instance)
                setSelection({}, {}, {}, {}, {}, {hoveredInstance_});
            else
                return false;
        }
        base_ = target_;
        hasBase_ = true;
        clearArrayState();
        preview_.clear();
        updateMovingBoard();
        // A move drags the real geometry from here, so the drag itself is the
        // preview; a copy leaves it alone and travels as a ghost.
        if (!copying()) beginDrag();
        return false;
    }

    const Vec3 delta = target_ - base_;
    if (glm::length(delta) <= kWeldTolerance) {
        // A click back at the base point accepts the move where it stands:
        // end the gesture and let the geometry go instead of leaving the
        // object attached to the pointer. A drag is cancelled back to its
        // start (no undo step); a copy gesture creates nothing.
        if (document_.moveInProgress()) document_.cancelMove();
        hasBase_ = false;
        preDragValid_ = false;
        boardSnap_ = BoardSnapCandidate{};
        boardSnapPreview_.clear();
        preview_.clear();
        return false;
    }
    return commit(delta);
}

bool MoveTool::applyDistance(double distance)
{
    if (!hasBase_ ||
        (movingVertexIndices_.empty() && pointIndices_.empty() && segmentIndices_.empty() &&
         instanceIds_.empty()) ||
        !(distance > 0.0))
        return false;

    Vec3 direction = target_ - base_;
    const double length = glm::length(direction);
    if (length <= kGeometryEpsilon) return false;
    direction /= length;

    return commit(direction * distance);
}

bool MoveTool::commit(const Vec3& delta)
{
    bool changed = false;
    const bool wasCopy = copying();
    std::vector<int> copiedFaces;
    std::vector<int> copiedInstances;
    std::vector<int> copiedSegments;
    std::vector<int> copiedPoints;
    clearArrayState();
    if (wasCopy) {
        document_.cancelMove();
        const wb::Mesh& mesh = document_.mesh();
        // A box selection holds a face's vertices and edges together. The faces
        // and lines bring their corners with them, so those vertices must not
        // also become point markers (the dots left on every edge).
        std::vector<char> vertexOnCopy(static_cast<std::size_t>(mesh.vertexCount()), 0);
        for (int face : faces_) {
            if (face < 0 || face >= mesh.faceCount()) continue;
            for (const std::vector<int>& loop : mesh.faceLoops(face))
                for (int vertex : loop)
                    if (vertex >= 0 && vertex < mesh.vertexCount()) vertexOnCopy[vertex] = 1;
        }
        for (int edgeIndex : edges_) {
            if (edgeIndex < 0 || edgeIndex >= mesh.halfEdgeCount()) continue;
            const wb::HalfEdge& edge = mesh.halfEdges()[edgeIndex];
            if (edge.origin >= 0 && edge.origin < mesh.vertexCount())
                vertexOnCopy[edge.origin] = 1;
            if (edge.next >= 0) {
                const int destination = mesh.halfEdges()[edge.next].origin;
                if (destination >= 0 && destination < mesh.vertexCount())
                    vertexOnCopy[destination] = 1;
            }
        }
        if (!faces_.empty()) {
            changed = document_.copyFaces(faces_, delta);
            if (changed) copiedFaces = document_.selection().faces;
        }
        if (!instanceIds_.empty()) {
            const bool copied = document_.copyComponentInstances(instanceIds_, delta);
            if (copied) {
                copiedInstances = document_.selection().instances;
                changed = true;
            }
        }
        std::vector<wb::Segment> lineSources;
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
            // copied face brings its own edges, so do not also drop loose lines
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
        if (!lineSources.empty() && document_.copySegments(lineSources, delta)) {
            copiedSegments = document_.selection().segments;
            changed = true;
        }
        std::vector<wb::Vec3> pointSources;
        for (int vertex : vertexIndices_) {
            if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
            if (vertexOnCopy[static_cast<std::size_t>(vertex)]) continue;
            pointSources.push_back(mesh.vertices()[vertex].position);
        }
        for (int index : pointIndices_) {
            if (index < 0 || index >= static_cast<int>(document_.points().size())) continue;
            pointSources.push_back(document_.points()[index].position);
        }
        if (!pointSources.empty() && document_.copyPoints(pointSources, delta)) {
            copiedPoints = document_.selection().points;
            changed = true;
        }
    } else if (document_.moveInProgress()) {
        // The geometry is already at the target; this closes the drag as the one
        // undo step that covers it.
        document_.updateMove(delta);
        changed = document_.endMove();
    } else {
        if (!movingVertexIndices_.empty() || !segmentIndices_.empty())
            changed = document_.moveVertices(movingVertexIndices_, delta, segmentIndices_);
        if (!pointIndices_.empty())
            changed = document_.movePoints(pointIndices_, delta) || changed;
    }
    hasBase_ = false;
    preDragValid_ = false;
    boardSnap_ = BoardSnapCandidate{};
    boardSnapPreview_.clear();
    preview_.clear();
    if (changed) {
        if (wasCopy) {
            setSelection(copiedFaces, {}, {}, copiedPoints, copiedSegments, copiedInstances);
            if ((!copiedFaces.empty() || !copiedInstances.empty() || !copiedSegments.empty() ||
                 !copiedPoints.empty()) &&
                glm::length(delta) > kWeldTolerance) {
                arrayFaces_ = copiedFaces;
                arrayInstances_ = copiedInstances;
                arraySegments_ = copiedSegments;
                arrayPoints_ = copiedPoints;
                arrayDelta_ = delta;
                arrayAvailable_ = true;
            }
        } else {
            setSelection(faces_, edges_, vertexIndices_, pointIndices_, segmentIndices_,
                         instanceIds_);
        }
    }
    return changed;
}

bool MoveTool::applyArray(int totalCount)
{
    if (!arrayAvailable_ || totalCount < 2 || totalCount > kMaxArrayCount) return false;
    std::vector<int> selectedFaces;
    std::vector<int> selectedInstances;
    std::vector<int> selectedSegments;
    std::vector<int> selectedPoints;
    bool changed = false;
    if (!arrayFaces_.empty() && document_.arrayFaces(arrayFaces_, arrayDelta_, totalCount)) {
        selectedFaces = document_.selection().faces;
        changed = true;
    }
    if (!arrayInstances_.empty() &&
        document_.arrayComponentInstances(arrayInstances_, arrayDelta_, totalCount)) {
        selectedInstances = document_.selection().instances;
        changed = true;
    }
    if (!arraySegments_.empty() &&
        document_.arraySegments(arraySegments_, arrayDelta_, totalCount)) {
        selectedSegments = document_.selection().segments;
        changed = true;
    }
    if (!arrayPoints_.empty() &&
        document_.arrayPoints(arrayPoints_, arrayDelta_, totalCount)) {
        selectedPoints = document_.selection().points;
        changed = true;
    }
    if (!changed) return false;
    clearArrayState();
    setSelection(selectedFaces, {}, {}, selectedPoints, selectedSegments, selectedInstances);
    return true;
}

bool MoveTool::previewArray(int totalCount)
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

void MoveTool::clearArrayPreview()
{
    if (arrayPreviewCount_ == 0) return;
    arrayPreviewCount_ = 0;
    updatePreview();
}

bool MoveTool::previewDistance(double distance)
{
    if (!hasBase_ || !(distance > 0.0)) return false;

    Vec3 direction = target_ - base_;
    const double length = glm::length(direction);
    if (length <= kGeometryEpsilon) return false;

    target_ = base_ + direction / length * distance;
    updatePreview();
    return true;
}

Prompt MoveTool::prompt(Unit unit) const
{
    const std::size_t count = faces_.size() + edges_.size() + vertexIndices_.size() +
                              pointIndices_.size() + segmentIndices_.size() +
                              instanceIds_.size();
    if (count == 0 && !hasBase_)
        return {"Move: click a face, edge, vertex, point, or drawn line"};
    if (!hasBase_ && arrayAvailable_)
        return {"Array: type *N to repeat the last copy (for example *5), or click a base point "
                "to move"};
    if (!hasBase_)
        return copying() ? Prompt{"Copy: click a base point"} : Prompt{"Move: click a base point"};

    // The verb is part of the sentence: a language cannot glue "Move" onto a
    // translated amount, so each state has one entry per verb.
    const std::string amount = formatLength(distance(), unit);
    // Shift is the temporary override: the drag follows the pointer exactly,
    // even over another board, and release puts the snaps back.
    if (suspendBoardSnap_ && boardSnapping_)
        return copying()
                   ? Prompt{"Copy %1 freely - board snaps are off while Shift is held", nullptr,
                            amount}
                   : Prompt{"Move %1 freely - board snaps are off while Shift is held", nullptr,
                            amount};
    if (allowBelowGround_)
        return copying()
                   ? Prompt{"Copy %1 freely, below the ground included - click the target point, or "
                            "type a distance",
                            nullptr, amount}
                   : Prompt{"Move %1 freely, below the ground included - click the target point, or "
                            "type a distance, or hold Alt to copy",
                            nullptr, amount};
    if (snap_.point.z < base_.z - kWeldTolerance)
        return copying()
                   ? Prompt{"Copy %1 down - click to drop it, type a distance, or hold Ctrl to go "
                            "below the ground",
                            nullptr, amount}
                   : Prompt{"Move %1 down - click to drop it, type a distance, hold Alt to copy, or "
                            "hold Ctrl to go below the ground",
                            nullptr, amount};
    return copying() ? Prompt{"Copy %1 - click the target point, type a distance, or hold Ctrl to "
                              "go below the ground",
                              nullptr, amount}
                     : Prompt{"Move %1 - click the target point, type a distance, hold Alt to copy, or "
                              "hold Ctrl to go below the ground",
                              nullptr, amount};
}

}  // namespace wb
