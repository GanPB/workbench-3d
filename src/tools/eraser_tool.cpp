#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Eraser
// ---------------------------------------------------------------------------

void EraserTool::activate()
{
    hoveredFace_ = -1;
    hoveredMeshEdge_ = -1;
    hoveredLooseEdge_ = -1;
    hoveredGuide_ = -1;
    hoveredText_ = -1;
    hoveredDimension_ = -1;
    hoveredPoint_ = -1;
    hoveredInstance_ = -1;
    stroking_ = false;
    hasStrokeScreen_ = false;
    clearMarks();
    hoverPreview_.clear();
    preview_.clear();
}

void EraserTool::cancel() { activate(); }

void EraserTool::clearMarks()
{
    markedFaces_.clear();
    markedMeshEdges_.clear();
    markedLooseEdges_.clear();
    markedGuides_.clear();
    markedTexts_.clear();
    markedDimensions_.clear();
    markedPoints_.clear();
    markedInstances_.clear();
    markedPreview_.clear();
}

bool EraserTool::instanceMarked(int instance) const
{
    return std::find(markedInstances_.begin(), markedInstances_.end(), instance) !=
           markedInstances_.end();
}

bool EraserTool::faceMarked(int face) const
{
    return std::find(markedFaces_.begin(), markedFaces_.end(), face) != markedFaces_.end();
}

bool EraserTool::meshEdgeMarked(int edge) const
{
    return std::find(markedMeshEdges_.begin(), markedMeshEdges_.end(), edge) !=
           markedMeshEdges_.end();
}

bool EraserTool::guideMarked(int guide) const
{
    return std::find(markedGuides_.begin(), markedGuides_.end(), guide) != markedGuides_.end();
}

std::vector<int> EraserTool::highlightFaces() const
{
    std::vector<int> faces = markedFaces_;
    if (hoveredFace_ >= 0 && !faceMarked(hoveredFace_)) faces.push_back(hoveredFace_);
    return faces;
}

void EraserTool::syncPreview()
{
    // While a stroke is marking, the target under the pointer is already part
    // of the marks, so only the marks are drawn; that avoids drawing the same
    // line twice. Outside a stroke there are no marks and the hover is shown.
    preview_ = markedPreview_.empty() ? hoverPreview_ : markedPreview_;
}

void EraserTool::findTarget(const InferQuery& query)
{
    hoveredFace_ = -1;
    hoveredMeshEdge_ = -1;
    hoveredLooseEdge_ = -1;
    hoveredGuide_ = -1;
    hoveredText_ = -1;
    hoveredPoint_ = -1;
    hoveredInstance_ = -1;
    hoverPreview_.clear();
    if (!query.camera || !query.mesh) return;

    // A point marker is drawn on top of the model like a label, so it is the
    // first thing the eraser checks. It uses the same tolerance as selection:
    // a dot the pointer can select has to be the dot the eraser removes, or a
    // click next to it takes the edge underneath instead.
    hoveredPoint_ = pickPointMarker(document_, query, query.tolerancePixels);
    if (hoveredPoint_ >= 0) return;

    const int baseFace = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
    // A linked placement is one object, so the eraser removes that copy whole
    // rather than editing the definition every copy shares. Placements are not
    // targets while a component is open for editing, the same rule picking and
    // the transform tools follow.
    if (document_.activeComponent() < 0) {
        const InstancePick instance =
            pickComponentInstance(document_, *query.mesh, *query.camera, query.screen, baseFace);
        if (instance.instanceId >= 0) {
            hoveredInstance_ = instance.instanceId;
            appendInstanceBoundary(document_, {hoveredInstance_}, &hoverPreview_);
            return;
        }
    }

    // Edges are picked before the faces they bound. Without that, the only way
    // to remove the line that split a face would be to erase the whole face, so
    // the two halves could never heal back into one.
    hoveredMeshEdge_ = pickEdge(*query.mesh, *query.camera, query.screen, 6.0, query.cache);
    // What a face hides cannot be erased either; x-ray shows it on purpose.
    if (hoveredMeshEdge_ >= 0 && !query.seeThrough &&
        hiddenBehindFaces(*query.mesh, *query.camera,
                          closestPointOnHalfEdge(*query.mesh, *query.camera, hoveredMeshEdge_,
                                                 query.screen)))
        hoveredMeshEdge_ = -1;
    if (hoveredMeshEdge_ >= 0) {
        const HalfEdge& edge = query.mesh->halfEdges()[hoveredMeshEdge_];
        if (edge.next >= 0) {
            hoverPreview_.push_back(query.mesh->vertices()[edge.origin].position);
            hoverPreview_.push_back(
                query.mesh->vertices()[query.mesh->halfEdges()[edge.next].origin].position);
        } else {
            hoveredMeshEdge_ = -1;
        }
        if (hoveredMeshEdge_ >= 0) return;
    }

    // A dimension is drawn over the model like a label — and over its own guide,
    // which runs along the span — so it is picked before either. Erasing one
    // removes the annotation without touching the geometry it measures.
    hoveredDimension_ =
        pickDimension(document_.dimensions(), *query.camera, query.screen, 8.0);
    if (hoveredDimension_ >= 0) {
        const Dimension& dimension = document_.dimensions()[hoveredDimension_];
        const Vec3 lineA = dimension.a + dimension.offset;
        const Vec3 lineB = dimension.b + dimension.offset;
        hoverPreview_ = {dimension.a, lineA, dimension.b, lineB, lineA, lineB};
        return;
    }

    // A guide is drawn over the model, so it is picked before the face it crosses:
    // otherwise a guide lying in front of a surface could never be removed. It is
    // picked along the whole infinite line the guide is drawn as, not only the
    // measured span between its endpoints.
    hoveredGuide_ = pickGuide(document_.guides(), *query.camera, query.screen, 8.0);
    if (hoveredGuide_ >= 0) {
        const Segment& guide = document_.guides()[hoveredGuide_];
        hoverPreview_ = {guide.a, guide.b};
        return;
    }

    // Text labels are drawn on top of everything, so they are checked before the
    // face they sit on; otherwise a label could never be removed.
    double bestText = 14.0;
    for (std::size_t i = 0; i < document_.texts().size(); ++i) {
        glm::dvec2 projected;
        if (!query.camera->project(document_.texts()[i].position, projected)) continue;
        const double distance = glm::distance(projected, query.screen);
        if (distance <= bestText) {
            bestText = distance;
            hoveredText_ = static_cast<int>(i);
        }
    }
    if (hoveredText_ >= 0) return;

    // A drawn line lies on the surface under it, so it is picked before the
    // face: otherwise a line drawn on a plate could only ever erase the plate.
    // What a face hides cannot be erased, the same rule mesh edges follow.
    const double tolerance = 8.0;
    double best = tolerance;
    for (std::size_t i = 0; i < document_.looseEdges().size(); ++i) {
        const Segment& segment = document_.looseEdges()[i];
        glm::dvec2 a;
        glm::dvec2 b;
        if (!query.camera->project(segment.a, a) || !query.camera->project(segment.b, b))
            continue;

        const glm::dvec2 ab = b - a;
        const double lengthSquared = glm::dot(ab, ab);
        double t = lengthSquared > 1e-12
                       ? glm::dot(query.screen - a, ab) / lengthSquared
                       : 0.0;
        t = std::clamp(t, 0.0, 1.0);
        const double distance = glm::distance(a + ab * t, query.screen);
        if (distance > best) continue;
        if (!query.seeThrough &&
            hiddenBehindFaces(*query.mesh, *query.camera,
                              closestPointOnSegment(segment, *query.camera, query.screen)))
            continue;

        best = distance;
        hoveredLooseEdge_ = static_cast<int>(i);
        hoverPreview_ = {segment.a, segment.b};
    }
    if (hoveredLooseEdge_ >= 0) return;

    hoveredFace_ = baseFace;
}

void EraserTool::markCurrent()
{
    if (hoveredInstance_ >= 0) {
        if (!instanceMarked(hoveredInstance_)) {
            markedInstances_.push_back(hoveredInstance_);
            markedPreview_.insert(markedPreview_.end(), hoverPreview_.begin(),
                                  hoverPreview_.end());
        }
        return;
    }
    if (hoveredFace_ >= 0) {
        if (!faceMarked(hoveredFace_)) markedFaces_.push_back(hoveredFace_);
        return;
    }
    if (hoveredMeshEdge_ >= 0) {
        if (!meshEdgeMarked(hoveredMeshEdge_)) {
            markedMeshEdges_.push_back(hoveredMeshEdge_);
            markedPreview_.insert(markedPreview_.end(), hoverPreview_.begin(),
                                  hoverPreview_.end());
        }
        return;
    }
    if (hoveredLooseEdge_ >= 0) {
        if (std::find(markedLooseEdges_.begin(), markedLooseEdges_.end(), hoveredLooseEdge_) ==
            markedLooseEdges_.end()) {
            markedLooseEdges_.push_back(hoveredLooseEdge_);
            markedPreview_.insert(markedPreview_.end(), hoverPreview_.begin(),
                                  hoverPreview_.end());
        }
        return;
    }
    if (hoveredText_ >= 0) {
        if (std::find(markedTexts_.begin(), markedTexts_.end(), hoveredText_) ==
            markedTexts_.end())
            markedTexts_.push_back(hoveredText_);
        return;
    }
    if (hoveredDimension_ >= 0) {
        if (std::find(markedDimensions_.begin(), markedDimensions_.end(), hoveredDimension_) ==
            markedDimensions_.end()) {
            markedDimensions_.push_back(hoveredDimension_);
            markedPreview_.insert(markedPreview_.end(), hoverPreview_.begin(),
                                  hoverPreview_.end());
        }
        return;
    }
    if (hoveredGuide_ >= 0) {
        if (!guideMarked(hoveredGuide_)) {
            markedGuides_.push_back(hoveredGuide_);
            markedPreview_.insert(markedPreview_.end(), hoverPreview_.begin(),
                                  hoverPreview_.end());
        }
        return;
    }
    if (hoveredPoint_ >= 0) {
        if (std::find(markedPoints_.begin(), markedPoints_.end(), hoveredPoint_) ==
            markedPoints_.end())
            markedPoints_.push_back(hoveredPoint_);
    }
}

void EraserTool::hover(const InferQuery& query)
{
    findTarget(query);
    syncPreview();
}

void EraserTool::beginStroke(const InferQuery& query)
{
    stroking_ = true;
    hasStrokeScreen_ = true;
    lastStrokeScreen_ = query.screen;
    clearMarks();
    findTarget(query);
    markCurrent();
    syncPreview();
}

void EraserTool::strokeTo(const InferQuery& query)
{
    if (!stroking_) {
        hover(query);
        return;
    }
    if (!query.camera || !query.mesh) return;

    // A fast drag can jump a long way between two mouse events. Walking the
    // screen path in steps of a few pixels marks what the pointer crossed
    // instead of only what happened to be under it on the sampled frames.
    const glm::dvec2 from = hasStrokeScreen_ ? lastStrokeScreen_ : query.screen;
    const double length = glm::distance(from, query.screen);
    const int steps = std::clamp(static_cast<int>(std::ceil(length / 6.0)), 1, 64);
    for (int step = 1; step <= steps; ++step) {
        const double t = static_cast<double>(step) / static_cast<double>(steps);
        InferQuery sample = query;
        sample.screen = from + (query.screen - from) * t;
        findTarget(sample);
        markCurrent();
    }
    lastStrokeScreen_ = query.screen;
    hasStrokeScreen_ = true;
    syncPreview();
}

bool EraserTool::endStroke()
{
    const Mesh& mesh = document_.mesh();
    SelectionIds ids;
    for (int face : markedFaces_) ids.faces.push_back(mesh.faceId(face));
    for (int edge : markedMeshEdges_) {
        // A border edge of a marked face goes with that face. Removing it as
        // well would take the face on its other side too, so a drag across a
        // face and over its rim does not eat the wall next to it.
        if (edge < 0 || edge >= mesh.halfEdgeCount()) continue;
        const HalfEdge& half = mesh.halfEdges()[edge];
        const int twinFace = half.twin >= 0 ? mesh.halfEdges()[half.twin].face : -1;
        if (faceMarked(half.face) || faceMarked(twinFace)) continue;
        ids.edges.push_back(mesh.edgeId(edge));
    }
    ids.points = markedPoints_;
    ids.segments = markedLooseEdges_;
    ids.texts = markedTexts_;
    ids.guides = markedGuides_;
    ids.dimensions = markedDimensions_;
    ids.instances = markedInstances_;

    stroking_ = false;
    hasStrokeScreen_ = false;
    // No kept border: an erased face takes its outline with it, so erasing a
    // plate or a whole solid does not leave a wireframe of it behind.
    const bool changed = document_.deleteEntities(ids, /*keepBorders=*/false);
    activate();
    return changed;
}

void EraserTool::cancelStroke()
{
    stroking_ = false;
    hasStrokeScreen_ = false;
    clearMarks();
    hoverPreview_.clear();
    preview_.clear();
}

bool EraserTool::click(const InferQuery& query)
{
    beginStroke(query);
    return endStroke();
}

Prompt EraserTool::prompt(Unit) const
{
    return {"Eraser: click or drag across geometry to remove it"};
}

}  // namespace wb
