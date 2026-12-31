#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Selection
// ---------------------------------------------------------------------------

namespace {

/// How close to a corner, an edge or a drawn line the pointer has to be to take
/// it instead of the face under it, once the pointer is inside a face. The
/// ordinary snap budget is wider, which is right in open space but is most of a
/// small face.
constexpr double kSelectOnEdgePixels = 7.0;

/// The share of the face's width through the pointer that a corner or an edge
/// may claim inside it. A fraction rather than a fixed distance, because a fixed
/// budget is wrong for a thin face: on a strip a few pixels wide every point
/// inside it is within any useful budget of its own edges, so the face could
/// never be picked.
constexpr double kSelectFaceReachShare = 0.4;

/// Never less than this, so a line can still be caught inside a face.
constexpr double kSelectReachFloorPixels = 2.0;

/// The reach a corner or an edge gets inside `face`: the ordinary budget when the
/// face has room to spare, less for a thin one. The width used is the chord
/// through the pointer, from the nearest boundary to the far side, so a strip is
/// measured across itself however it lies on screen. Both numbers are screen
/// pixels, so foreshortening cancels out of the comparison.
double inFaceReach(const Mesh& mesh, int face, const Camera& camera, const glm::dvec2& screen)
{
    std::vector<glm::dvec2> loop;
    for (int vertex : mesh.faceLoop(face)) {
        glm::dvec2 point;
        if (!camera.project(mesh.vertices()[vertex].position, point)) return kSelectOnEdgePixels;
        loop.push_back(point);
    }
    if (loop.size() < 3) return kSelectOnEdgePixels;

    const auto cross = [](const glm::dvec2& a, const glm::dvec2& b) {
        return a.x * b.y - a.y * b.x;
    };

    // Nearest boundary edge, and the point on it closest to the pointer.
    double nearest = std::numeric_limits<double>::max();
    glm::dvec2 nearestPoint{0.0};
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const glm::dvec2 a = loop[i];
        const glm::dvec2 edge = loop[(i + 1) % loop.size()] - a;
        const double lengthSquared = glm::dot(edge, edge);
        const double t = lengthSquared > 1e-12
                             ? std::clamp(glm::dot(screen - a, edge) / lengthSquared, 0.0, 1.0)
                             : 0.0;
        const glm::dvec2 closest = a + edge * t;
        const double distance = glm::distance(closest, screen);
        if (distance >= nearest) continue;
        nearest = distance;
        nearestPoint = closest;
    }
    if (!(nearest > 1e-9)) return kSelectReachFloorPixels;

    // How far the face runs on the other side, along the line out of that edge.
    const glm::dvec2 direction = (screen - nearestPoint) / nearest;
    double far = 0.0;
    for (std::size_t i = 0; i < loop.size(); ++i) {
        const glm::dvec2 a = loop[i];
        const glm::dvec2 edge = loop[(i + 1) % loop.size()] - a;
        const double denominator = cross(direction, edge);
        if (std::abs(denominator) <= 1e-12) continue;
        const glm::dvec2 offset = a - screen;
        const double along = cross(offset, edge) / denominator;
        const double edgeParameter = cross(offset, direction) / denominator;
        if (!(along > 0.0) || edgeParameter < 0.0 || edgeParameter > 1.0) continue;
        far = std::max(far, along);
    }
    if (!(far > 0.0)) return kSelectOnEdgePixels;

    return std::clamp((nearest + far) * kSelectFaceReachShare, kSelectReachFloorPixels,
                      kSelectOnEdgePixels);
}

/// Whether any part of the screen-space `polygon` lies inside the box. Clipping
/// the polygon to the four sides leaves exactly the overlap, so a box that
/// catches a corner of a face counts: the old rule asked whether the face's
/// centre was inside, which made a drag feel as if it had to cover the face.
bool polygonMeetsBox(const std::vector<glm::dvec2>& polygon, const glm::dvec2& low,
                     const glm::dvec2& high)
{
    if (polygon.size() < 3) return false;

    // Most faces in a drag are nowhere near the box: reject them on their
    // screen bounds before clipping, and take a face with a corner already
    // inside the box without clipping at all.
    double minX = polygon.front().x;
    double maxX = minX;
    double minY = polygon.front().y;
    double maxY = minY;
    for (const glm::dvec2& point : polygon) {
        minX = std::min(minX, point.x);
        maxX = std::max(maxX, point.x);
        minY = std::min(minY, point.y);
        maxY = std::max(maxY, point.y);
        if (point.x >= low.x && point.x <= high.x && point.y >= low.y && point.y <= high.y)
            return true;
    }
    if (maxX < low.x || minX > high.x || maxY < low.y || minY > high.y) return false;

    std::vector<glm::dvec2> clipped = polygon;
    const auto clip = [&clipped](int axis, double limit, bool keepAbove) {
        const auto along = [axis](const glm::dvec2& point) {
            return axis == 0 ? point.x : point.y;
        };
        std::vector<glm::dvec2> kept;
        kept.reserve(clipped.size() + 4);
        for (std::size_t i = 0; i < clipped.size(); ++i) {
            const glm::dvec2& from = clipped[i];
            const glm::dvec2& to = clipped[(i + 1) % clipped.size()];
            const bool fromInside = keepAbove ? along(from) >= limit : along(from) <= limit;
            const bool toInside = keepAbove ? along(to) >= limit : along(to) <= limit;
            if (fromInside) kept.push_back(from);
            if (fromInside == toInside) continue;
            const double span = along(to) - along(from);
            if (std::abs(span) <= 1e-12) continue;
            const double t = (limit - along(from)) / span;
            glm::dvec2 crossing = from + (to - from) * t;
            if (axis == 0)
                crossing.x = limit;
            else
                crossing.y = limit;
            kept.push_back(crossing);
        }
        clipped = std::move(kept);
    };

    clip(0, low.x, true);
    clip(0, high.x, false);
    clip(1, low.y, true);
    clip(1, high.y, false);
    return clipped.size() >= 3;
}

/// Whether any part of the screen-space segment lies inside the box.
bool segmentMeetsBox(const glm::dvec2& a, const glm::dvec2& b, const glm::dvec2& low,
                     const glm::dvec2& high)
{
    const auto inside = [&low, &high](const glm::dvec2& point) {
        return point.x >= low.x && point.x <= high.x && point.y >= low.y &&
               point.y <= high.y;
    };
    if (inside(a) || inside(b)) return true;

    // Both ends outside: a segment reaches the box only across one of its sides.
    const auto side = [](const glm::dvec2& origin, const glm::dvec2& first,
                         const glm::dvec2& second) {
        return (first.x - origin.x) * (second.y - origin.y) -
               (first.y - origin.y) * (second.x - origin.x);
    };
    const auto crosses = [&side](const glm::dvec2& p, const glm::dvec2& q,
                                 const glm::dvec2& r, const glm::dvec2& s) {
        const double pSide = side(r, s, p);
        const double qSide = side(r, s, q);
        const double rSide = side(p, q, r);
        const double sSide = side(p, q, s);
        return ((pSide > 0.0) != (qSide > 0.0)) && ((rSide > 0.0) != (sSide > 0.0));
    };
    return crosses(a, b, {low.x, low.y}, {high.x, low.y}) ||
           crosses(a, b, {high.x, low.y}, {high.x, high.y}) ||
           crosses(a, b, {high.x, high.y}, {low.x, high.y}) ||
           crosses(a, b, {low.x, high.y}, {low.x, low.y});
}

}  // namespace

void SelectTool::activate()
{
    hoveredFace_ = -1;
    hoveredEdge_ = -1;
    hoveredVertex_ = -1;
    hoveredPoint_ = -1;
    hoveredSegment_ = -1;
    hoveredGuide_ = -1;
    hoveredInstance_ = -1;
    hoveredKind_ = SelectionKind::None;
}

bool SelectTool::inScope(int face) const
{
    if (scope_.empty()) return true;
    return std::find(scope_.begin(), scope_.end(), face) != scope_.end();
}

bool SelectTool::edgeInScope(int halfEdge) const
{
    if (scope_.empty()) return true;
    const Mesh& mesh = document_.mesh();
    if (halfEdge < 0 || halfEdge >= mesh.halfEdgeCount()) return false;

    const std::vector<HalfEdge>& edges = mesh.halfEdges();
    const HalfEdge& edge = edges[halfEdge];
    if (inScope(edge.face)) return true;
    const int twin = edge.twin;
    return twin >= 0 && twin < mesh.halfEdgeCount() && inScope(edges[twin].face);
}

bool SelectTool::vertexInScope(int vertex) const
{
    if (scope_.empty()) return true;
    // Any face around the vertex being edited makes the vertex part of the
    // component, which keeps a shared corner pickable from inside.
    const Mesh& mesh = document_.mesh();
    for (const HalfEdge& edge : mesh.halfEdges()) {
        if (edge.origin != vertex) continue;
        if (inScope(edge.face)) return true;
    }
    return false;
}

bool SelectTool::isSelected(int face) const
{
    const std::vector<int>& faces = document_.selection().faces;
    return std::find(faces.begin(), faces.end(), face) != faces.end();
}

bool SelectTool::isSelected(SelectionKind kind, int index) const
{
    const std::vector<int>* values = nullptr;
    switch (kind) {
        case SelectionKind::Face: values = &document_.selection().faces; break;
        case SelectionKind::Edge: values = &document_.selection().edges; break;
        case SelectionKind::Vertex: values = &document_.selection().vertices; break;
        case SelectionKind::Point: values = &document_.selection().points; break;
        case SelectionKind::Segment: values = &document_.selection().segments; break;
        case SelectionKind::Guide: values = &document_.selection().guides; break;
        case SelectionKind::Instance: values = &document_.selection().instances; break;
        case SelectionKind::None: return false;
    }
    return std::find(values->begin(), values->end(), index) != values->end();
}

bool SelectTool::sameSelection(const std::vector<int>& faces, const std::vector<int>& edges,
                               const std::vector<int>& vertices,
                               const std::vector<int>& points,
                               const std::vector<int>& segments,
                               const std::vector<int>& guides,
                               const std::vector<int>& instances) const
{
    const auto same = [](const std::vector<int>& a, const std::vector<int>& b) {
        if (a.size() != b.size()) return false;
        for (int value : a) {
            if (std::find(b.begin(), b.end(), value) == b.end()) return false;
        }
        return true;
    };
    const Selection& current = document_.selection();
    return same(current.faces, faces) && same(current.edges, edges) &&
           same(current.vertices, vertices) && same(current.points, points) &&
           same(current.segments, segments) && same(current.guides, guides) &&
           same(current.instances, instances);
}

void SelectTool::setHovered(SelectionKind kind, int index)
{
    hoveredKind_ = kind;
    hoveredFace_ = kind == SelectionKind::Face ? index : -1;
    hoveredEdge_ = kind == SelectionKind::Edge ? index : -1;
    hoveredVertex_ = kind == SelectionKind::Vertex ? index : -1;
    hoveredPoint_ = kind == SelectionKind::Point ? index : -1;
    hoveredSegment_ = kind == SelectionKind::Segment ? index : -1;
    hoveredGuide_ = kind == SelectionKind::Guide ? index : -1;
    hoveredInstance_ = kind == SelectionKind::Instance ? index : -1;
}

void SelectTool::hover(const InferQuery& query)
{
    WB_PROFILE_SCOPE("SelectTool::hover");
    setHovered(SelectionKind::None, -1);
    if (!query.camera || !query.mesh) return;

    // A face hides the geometry behind it: without this, a cube's back edges
    // would be picked through its front face, because the highlight is drawn
    // over the model. X-ray drawing sees through, so it is exempt.
    const auto hidden = [&query](const Vec3& point) {
        return !query.seeThrough && hiddenBehindFaces(*query.mesh, *query.camera, point);
    };

    // A point is a small dot, so it is picked before the wider geometry behind
    // it. Points belong to no component, so an open component leaves them out of
    // reach like the rest of the model.
    if (!scoped()) {
        const int point = pickPointMarker(document_, query, query.tolerancePixels);
        if (point >= 0) {
            setHovered(SelectionKind::Point, point);
            return;
        }
    }

    // The face under the pointer, asked before the thin targets. Inside a face
    // they get a tighter reach than the snap budget: ten pixels is most of a
    // small face, so its own corners and edges used to take every click meant
    // for it. The reach also shrinks with the face, because on a thin strip a
    // fixed one covers the whole surface and the middle is still an edge.
    const int faceUnder = pickFace(*query.mesh, *query.camera, query.screen, query.cache);

    // A linked placement is one object, so a click anywhere on it takes the
    // placement rather than one of its definition faces. It only wins when it
    // is the surface nearest the eye: the base model and nearer copies still
    // hide it.
    if (!scoped()) {
        const InstancePick instance =
            pickComponentInstance(document_, *query.mesh, *query.camera, query.screen,
                                  faceUnder);
        if (instance.instanceId >= 0) {
            setHovered(SelectionKind::Instance, instance.instanceId);
            return;
        }
    }

    const double thinTolerance =
        faceUnder >= 0 ? inFaceReach(*query.mesh, faceUnder, *query.camera, query.screen)
                       : query.tolerancePixels;

    // Entities outside the component being edited are not hover targets: the
    // rest of the model is still drawn, but the pointer passes through it.
    const int vertex = pickVertex(*query.mesh, *query.camera, query.screen, thinTolerance, query.cache);
    if (vertex >= 0 && vertexInScope(vertex) &&
        !hidden(query.mesh->vertices()[vertex].position)) {
        setHovered(SelectionKind::Vertex, vertex);
        return;
    }

    const int edge = pickEdge(*query.mesh, *query.camera, query.screen, thinTolerance, query.cache);
    if (edge >= 0 && edgeInScope(edge) &&
        !hidden(closestPointOnHalfEdge(*query.mesh, *query.camera, edge, query.screen))) {
        setHovered(SelectionKind::Edge, edge);
        return;
    }

    // A line drawn outside the mesh — on the ground, or on a face without
    // reaching its boundary — is real geometry too. It is checked before the
    // face, otherwise the surface behind it would always take the click and the
    // line could never be picked back up. A component edit leaves it alone: the
    // line belongs to the model, not to the component being edited.
    if (!scoped() && query.segments) {
        const int segment = pickSegment(*query.segments, *query.camera, query.screen,
                                        thinTolerance);
        if (segment >= 0 && segment < static_cast<int>(query.segments->size()) &&
            !hidden(closestPointOnSegment((*query.segments)[segment], *query.camera,
                                          query.screen))) {
            setHovered(SelectionKind::Segment, segment);
            return;
        }
    }

    // A guide is drawn over the model, so it is picked before the face it
    // crosses — otherwise a guide lying in front of a surface could never be
    // removed — and with the reach a drawn line has, since it is the same kind
    // of thin target. Guides belong to no component, so editing one leaves them
    // pickable, exactly as the eraser has them.
    {
        const int guideHit = pickGuide(document_.guides(), *query.camera, query.screen, 8.0);
        if (guideHit >= 0) {
            setHovered(SelectionKind::Guide, guideHit);
            return;
        }
    }

    // Just outside an outline the boundary edge takes the click, which is what
    // an edge's reach is for: a face's own boundary always answers first within
    // the same budget, so there is no nearer face to fall back to out here.
    setHovered(faceUnder >= 0 && inScope(faceUnder) ? SelectionKind::Face
                                                    : SelectionKind::None,
               faceUnder);
}

bool SelectTool::selectText(int index, bool additive)
{
    Selection& current = document_.selection();
    if (index < 0 || index >= static_cast<int>(document_.texts().size())) {
        if (current.texts.empty()) return false;
        current.texts.clear();
        return true;
    }

    if (!additive) {
        // Faces, lines and points all give way to the label: clicking one thing
        // replaces what was selected, whatever kind it was.
        const bool unchanged = current.faces.empty() && current.edges.empty() &&
                               current.vertices.empty() && current.points.empty() &&
                               current.segments.empty() && current.dimensions.empty() &&
                               current.texts.size() == 1 && current.texts.front() == index;
        if (unchanged) return false;
        current.clear();
        current.texts = {index};
        return true;
    }

    const auto found = std::find(current.texts.begin(), current.texts.end(), index);
    if (found != current.texts.end())
        current.texts.erase(found);
    else
        current.texts.push_back(index);
    return true;
}

bool SelectTool::selectDimension(int index, bool additive)
{
    Selection& current = document_.selection();
    if (index < 0 || index >= static_cast<int>(document_.dimensions().size())) {
        if (current.dimensions.empty()) return false;
        current.dimensions.clear();
        return true;
    }

    if (!additive) {
        const bool unchanged = current.faces.empty() && current.edges.empty() &&
                               current.vertices.empty() && current.points.empty() &&
                               current.segments.empty() && current.texts.empty() &&
                               current.guides.empty() && current.dimensions.size() == 1 &&
                               current.dimensions.front() == index;
        if (unchanged) return false;
        current.clear();
        current.dimensions = {index};
        return true;
    }

    const auto found = std::find(current.dimensions.begin(), current.dimensions.end(), index);
    if (found != current.dimensions.end())
        current.dimensions.erase(found);
    else
        current.dimensions.push_back(index);
    return true;
}

bool SelectTool::selectGuide(int index, bool additive)
{
    Selection& current = document_.selection();
    if (index < 0 || index >= static_cast<int>(document_.guides().size())) {
        if (current.guides.empty()) return false;
        current.guides.clear();
        return true;
    }
    if (!additive) {
        const bool unchanged = current.faces.empty() && current.edges.empty() &&
                               current.vertices.empty() && current.points.empty() &&
                               current.segments.empty() && current.texts.empty() &&
                               current.dimensions.empty() && current.instances.empty() &&
                               current.guides.size() == 1 && current.guides.front() == index;
        if (unchanged) return false;
        current.clear();
        current.guides = {index};
        return true;
    }
    const auto found = std::find(current.guides.begin(), current.guides.end(), index);
    if (found != current.guides.end())
        current.guides.erase(found);
    else
        current.guides.push_back(index);
    return true;
}

bool SelectTool::click(const InferQuery& query, bool additive)
{
    WB_PROFILE_SCOPE("SelectTool::click");
    hover(query);
    Selection& current = document_.selection();
    if (hoveredKind_ == SelectionKind::None) {
        const bool changed = !current.empty();
        clearSelection();
        return changed;
    }

    if (hoveredKind_ == SelectionKind::Instance) {
        if (!additive) {
            if (current.faces.empty() && current.edges.empty() && current.vertices.empty() &&
                current.points.empty() && current.segments.empty() && current.texts.empty() &&
                current.guides.empty() && current.dimensions.empty() &&
                current.instances.size() == 1 && current.instances.front() == hoveredInstance_)
                return false;
            current.clear();
            current.instances = {hoveredInstance_};
            return true;
        }
        const auto found = std::find(current.instances.begin(), current.instances.end(),
                                     hoveredInstance_);
        if (found != current.instances.end())
            current.instances.erase(found);
        else
            current.instances.push_back(hoveredInstance_);
        return true;
    }

    // A grouped face, edge or vertex selects its whole group: grouping is how
    // the user says "these faces are one object", and an edge is as much part
    // of that object as a face. While editing a component the click stays on
    // the piece itself, so the pieces inside it can be worked on one by one.
    std::vector<int> groupFaces;
    if (!scoped()) {
        switch (hoveredKind_) {
            case SelectionKind::Face:
                groupFaces = document_.groupFacesForFace(hoveredFace_);
                if (groupFaces.empty())
                    groupFaces = query.mesh->smoothSurfaceFaces(hoveredFace_);
                break;
            case SelectionKind::Edge:
                groupFaces = groupFacesForEdge(document_, hoveredEdge_);
                break;
            case SelectionKind::Vertex:
                groupFaces = groupFacesForVertex(document_, hoveredVertex_);
                break;
            default: break;
        }
    }

    if (!additive) {
        const std::vector<int> faces = !groupFaces.empty()
                                           ? groupFaces
                                           : hoveredKind_ == SelectionKind::Face
                                                 ? std::vector<int>{hoveredFace_}
                                                 : std::vector<int>{};
        const std::vector<int> edges = hoveredKind_ == SelectionKind::Edge
                                           ? curveEdgeRun(document_.mesh(), hoveredEdge_)
                                           : std::vector<int>{};
        const std::vector<int> vertices = hoveredKind_ == SelectionKind::Vertex
                                              ? std::vector<int>{hoveredVertex_}
                                              : std::vector<int>{};
        const std::vector<int> points = hoveredKind_ == SelectionKind::Point
                                            ? std::vector<int>{hoveredPoint_}
                                            : std::vector<int>{};
        const std::vector<int> segments = hoveredKind_ == SelectionKind::Segment
                                              ? std::vector<int>{hoveredSegment_}
                                              : std::vector<int>{};
        const std::vector<int> guides = hoveredKind_ == SelectionKind::Guide
                                            ? std::vector<int>{hoveredGuide_}
                                            : std::vector<int>{};
        // A label or dimension selected before this click makes it a change even
        // when the geometry being picked is the same as last time.
        if (current.texts.empty() && current.dimensions.empty() &&
            sameSelection(faces, edges, vertices, points, segments, guides))
            return false;
        current = Selection{faces, edges, vertices, points, segments, {}, guides, {}, {}};
        return true;
    }

    if (!groupFaces.empty()) {
        // Toggle the whole group, not just the face that was clicked.
        const bool allSelected = std::all_of(groupFaces.begin(), groupFaces.end(), [this](int face) {
            return isSelected(face);
        });
        for (int face : groupFaces) {
            const auto found = std::find(current.faces.begin(), current.faces.end(), face);
            if (allSelected && found != current.faces.end())
                current.faces.erase(found);
            else if (!allSelected && found == current.faces.end())
                current.faces.push_back(face);
        }
        return true;
    }

    // An edge of a curve toggles the whole curve on or off, matching what a
    // plain click selects.
    if (hoveredKind_ == SelectionKind::Edge) {
        const std::vector<int> run = curveEdgeRun(document_.mesh(), hoveredEdge_);
        const bool allSelected = std::all_of(run.begin(), run.end(), [&current](int edge) {
            return std::find(current.edges.begin(), current.edges.end(), edge) !=
                   current.edges.end();
        });
        for (int edge : run) {
            const auto found = std::find(current.edges.begin(), current.edges.end(), edge);
            if (allSelected && found != current.edges.end())
                current.edges.erase(found);
            else if (!allSelected && found == current.edges.end())
                current.edges.push_back(edge);
        }
        return true;
    }

    std::vector<int>* values = nullptr;
    int index = -1;
    switch (hoveredKind_) {
        case SelectionKind::Face: values = &current.faces; index = hoveredFace_; break;
        case SelectionKind::Edge: values = &current.edges; index = hoveredEdge_; break;
        case SelectionKind::Vertex: values = &current.vertices; index = hoveredVertex_; break;
        case SelectionKind::Point: values = &current.points; index = hoveredPoint_; break;
        case SelectionKind::Segment: values = &current.segments; index = hoveredSegment_; break;
        case SelectionKind::Guide: values = &current.guides; index = hoveredGuide_; break;
        case SelectionKind::Instance: return false;
        case SelectionKind::None: return false;
    }
    const auto found = std::find(values->begin(), values->end(), index);
    if (found != values->end())
        values->erase(found);
    else
        values->push_back(index);
    return true;
}

bool SelectTool::boxSelect(const InferQuery& query, const glm::dvec2& other, bool additive)
{
    WB_PROFILE_SCOPE("SelectTool::boxSelect");
    if (!query.camera || !query.mesh) return false;

    const glm::dvec2 low(std::min(query.screen.x, other.x), std::min(query.screen.y, other.y));
    const glm::dvec2 high(std::max(query.screen.x, other.x), std::max(query.screen.y, other.y));

    // Resolve each face to the group or component it belongs to once, through a
    // face-id map: asking the document per hit face used to rescan every group
    // and the whole mesh for each box-selected face.
    const int faceCount = query.mesh->faceCount();
    std::unordered_map<int, int> faceById;
    faceById.reserve(static_cast<std::size_t>(faceCount) * 2 + 1);
    for (int face = 0; face < faceCount; ++face)
        faceById.emplace(query.mesh->faceId(face), face);
    std::vector<std::vector<int>> collections;
    std::vector<int> collectionOfFace(static_cast<std::size_t>(faceCount), -1);
    const auto collect = [&](const std::vector<Group>& members) {
        for (const Group& group : members) {
            std::vector<int> indices;
            indices.reserve(group.faceIds.size());
            for (int id : group.faceIds) {
                const auto found = faceById.find(id);
                if (found != faceById.end()) indices.push_back(found->second);
            }
            if (indices.empty()) continue;
            const int slot = static_cast<int>(collections.size());
            collections.push_back(std::move(indices));
            for (int face : collections.back()) {
                if (collectionOfFace[face] < 0) collectionOfFace[face] = slot;
            }
        }
    };
    if (!scoped()) {
        collect(document_.groups());
        collect(document_.components());
    }

    std::vector<int> hits;
    std::vector<char> faceHit(static_cast<std::size_t>(faceCount), 0);
    const auto addHit = [&](int face) {
        if (face < 0 || face >= faceCount || faceHit[face]) return;
        faceHit[face] = 1;
        hits.push_back(face);
        if (scoped()) return;
        // A box that catches one face of a group takes the whole group.
        const int slot = collectionOfFace[face];
        if (slot < 0) return;
        for (int member : collections[slot]) {
            if (faceHit[member]) continue;
            faceHit[member] = 1;
            hits.push_back(member);
        }
    };

    const int vertexCount = query.mesh->vertexCount();
    const int halfEdgeCount = query.mesh->halfEdgeCount();
    std::vector<glm::dvec2> projected(static_cast<std::size_t>(vertexCount));
    std::vector<char> projectedOk(static_cast<std::size_t>(vertexCount), 0);
    for (int vertex = 0; vertex < vertexCount; ++vertex)
        projectedOk[vertex] = query.camera->project(
            query.mesh->vertices()[vertex].position, projected[vertex]);

    std::vector<glm::dvec2> loop;
    for (int face = 0; face < faceCount; ++face) {
        if (!inScope(face)) continue;

        // Any part of the face inside the box takes it, not just its centre.
        loop.clear();
        bool whole = true;
        const int start = query.mesh->faces()[face].halfEdge;
        int halfEdge = start;
        while (start >= 0 && halfEdge >= 0 &&
               loop.size() <= static_cast<std::size_t>(halfEdgeCount)) {
            const int vertex = query.mesh->halfEdges()[halfEdge].origin;
            if (vertex < 0 || vertex >= vertexCount || !projectedOk[vertex]) {
                whole = false;
                break;
            }
            loop.push_back(projected[vertex]);
            halfEdge = query.mesh->halfEdges()[halfEdge].next;
            if (halfEdge == start) break;
        }
        if (start < 0 || halfEdge != start) whole = false;

        bool hit = false;
        if (whole && loop.size() >= 3) {
            hit = polygonMeetsBox(loop, low, high);
        } else {
            // A face with a corner behind the camera cannot be projected whole;
            // fall back to its centre rather than guess at the rest.
            glm::dvec2 centre;
            if (query.camera->project(query.mesh->faceCenter(face), centre))
                hit = centre.x >= low.x && centre.x <= high.x && centre.y >= low.y &&
                      centre.y <= high.y;
        }
        if (hit) addHit(face);
    }

    // Edges inside or crossing the box are selected alongside faces so
    // deleting a box-selected object removes its border as well.
    std::vector<int> edgeHits;
    std::vector<char> edgeHit(static_cast<std::size_t>(halfEdgeCount), 0);
    const auto addEdgeHit = [&](int halfEdge) {
        if (halfEdge < 0 || halfEdge >= halfEdgeCount || edgeHit[halfEdge]) return;
        edgeHit[halfEdge] = 1;
        edgeHits.push_back(halfEdge);
    };
    for (int h = 0; h < query.mesh->halfEdgeCount(); ++h) {
        const HalfEdge& edge = query.mesh->halfEdges()[h];
        if (edge.twin >= 0 && edge.twin < h) continue;
        if (!edgeInScope(h)) continue;
        if (edge.origin < 0 || edge.next < 0) continue;
        const int destination = query.mesh->halfEdges()[edge.next].origin;
        if (destination < 0) continue;

        const bool whole = projectedOk[edge.origin] && projectedOk[destination];
        if (whole) {
            if (!segmentMeetsBox(projected[edge.origin], projected[destination], low, high))
                continue;
        } else {
            const Vec3& first = query.mesh->vertices()[edge.origin].position;
            const Vec3& second = query.mesh->vertices()[destination].position;
            glm::dvec2 centre;
            if (!query.camera->project(0.5 * (first + second), centre)) continue;
            if (centre.x < low.x || centre.x > high.x) continue;
            if (centre.y < low.y || centre.y > high.y) continue;
        }
        addEdgeHit(h);
    }
    if (!scoped()) {
        for (int h = 0; h < halfEdgeCount; ++h) {
            const HalfEdge& edge = query.mesh->halfEdges()[h];
            const int face = edge.face;
            if (face < 0 || face >= faceCount || !faceHit[face] || collectionOfFace[face] < 0)
                continue;
            const int canonical = (edge.twin >= 0 && edge.twin < h) ? edge.twin : h;
            addEdgeHit(canonical);
        }
    }

    // Touching any part of a curve catches the whole curve, the same way a
    // click takes the whole unbroken circle rather than one of its segments.
    {
        const std::vector<int> parts = curveEdgeRunParts(*query.mesh, edgeHits);
        for (int part : parts) {
            if (part < 0 || part >= halfEdgeCount || edgeHit[part]) continue;
            if (!edgeInScope(part)) continue;
            edgeHit[part] = 1;
            edgeHits.push_back(part);
        }
    }

    // Vertices are points too: the box catches the ones whose projected
    // corner lies inside it, within the component being edited when scoped.
    std::vector<int> vertexHits;
    for (int vertex = 0; vertex < vertexCount; ++vertex) {
        if (!projectedOk[vertex] || !vertexInScope(vertex)) continue;
        const glm::dvec2 point = projected[vertex];
        if (point.x < low.x || point.x > high.x) continue;
        if (point.y < low.y || point.y > high.y) continue;
        vertexHits.push_back(vertex);
    }

    // Points sit on their own, so a box catches one whose dot is inside it.
    std::vector<int> pointHits;
    if (!scoped()) {
        for (std::size_t i = 0; i < document_.points().size(); ++i) {
            glm::dvec2 projectedPoint;
            if (!query.camera->project(document_.points()[i].position, projectedPoint)) continue;
            if (projectedPoint.x < low.x || projectedPoint.x > high.x) continue;
            if (projectedPoint.y < low.y || projectedPoint.y > high.y) continue;
            pointHits.push_back(static_cast<int>(i));
        }
    }

    // A drawn line is caught by any part of it inside the box, for the same
    // reason a face is: dragging across one end has to take the line.
    std::vector<int> segmentHits;
    if (!scoped() && query.segments) {
        for (std::size_t i = 0; i < query.segments->size(); ++i) {
            const Segment& segment = (*query.segments)[i];
            glm::dvec2 a{0.0};
            glm::dvec2 b{0.0};
            const bool whole = query.camera->project(segment.a, a) &&
                               query.camera->project(segment.b, b);
            if (whole) {
                if (!segmentMeetsBox(a, b, low, high)) continue;
            } else {
                glm::dvec2 centre;
                if (!query.camera->project(0.5 * (segment.a + segment.b), centre)) continue;
                if (centre.x < low.x || centre.x > high.x) continue;
                if (centre.y < low.y || centre.y > high.y) continue;
            }
            segmentHits.push_back(static_cast<int>(i));
        }
    }

    // Reference guides and measured dimensions are drawn lines too, so a box
    // that touches the line or its measurement text takes it along with the
    // geometry.
    std::vector<int> guideHits;
    if (!scoped() && query.guides) {
        for (std::size_t i = 0; i < query.guides->size(); ++i) {
            const Segment& guide = (*query.guides)[i];
            glm::dvec2 a{0.0};
            glm::dvec2 b{0.0};
            const bool whole =
                query.camera->project(guide.a, a) && query.camera->project(guide.b, b);
            if (whole) {
                if (!segmentMeetsBox(a, b, low, high)) continue;
            } else {
                glm::dvec2 centre;
                if (!query.camera->project(0.5 * (guide.a + guide.b), centre)) continue;
                if (centre.x < low.x || centre.x > high.x || centre.y < low.y ||
                    centre.y > high.y)
                    continue;
            }
            guideHits.push_back(static_cast<int>(i));
        }
    }
    std::vector<int> dimensionHits;
    if (!scoped()) {
        for (std::size_t i = 0; i < document_.dimensions().size(); ++i) {
            const Dimension& dimension = document_.dimensions()[i];
            const Vec3 liftedA = dimension.a + dimension.offset;
            const Vec3 liftedB = dimension.b + dimension.offset;
            glm::dvec2 a{0.0};
            glm::dvec2 b{0.0};
            const bool whole =
                query.camera->project(liftedA, a) && query.camera->project(liftedB, b);
            bool hit = false;
            if (whole) {
                hit = segmentMeetsBox(a, b, low, high);
                const glm::dvec2 mid = (a + b) * 0.5;
                hit = hit || (mid.x >= low.x && mid.x <= high.x && mid.y >= low.y &&
                              mid.y <= high.y);
            } else {
                glm::dvec2 centre;
                if (query.camera->project(0.5 * (liftedA + liftedB), centre))
                    hit = centre.x >= low.x && centre.x <= high.x && centre.y >= low.y &&
                          centre.y <= high.y;
            }
            if (hit) dimensionHits.push_back(static_cast<int>(i));
        }
    }

    // A linked placement is caught when any of its projected corners lies in
    // the box; its whole placement becomes the selection target. Nested
    // component trees render under their owning placement, so the same
    // occurrence walk that renders and picks them drives the box test.
    std::vector<int> instanceHits;
    if (!scoped() && !document_.componentInstances().empty()) {
        forEachRenderedComponentOccurrence(
            document_,
            [&](const Component& component, int instanceId, const InstanceTransform& world) {
                if (std::find(instanceHits.begin(), instanceHits.end(), instanceId) !=
                    instanceHits.end())
                    return;
                bool caught = false;
                for (int faceId : component.faceIds) {
                    const int face = query.mesh->faceIndexById(faceId);
                    if (face < 0) continue;
                    for (int vertex : query.mesh->faceLoop(face)) {
                        glm::dvec2 projectedPoint;
                        const Vec3 point = world.applyPoint(
                            query.mesh->vertices()[vertex].position);
                        if (!query.camera->project(point, projectedPoint)) continue;
                        if (projectedPoint.x < low.x || projectedPoint.x > high.x ||
                            projectedPoint.y < low.y || projectedPoint.y > high.y)
                            continue;
                        caught = true;
                        break;
                    }
                    if (caught) break;
                }
                if (caught) instanceHits.push_back(instanceId);
            });
    }

    Selection& current = document_.selection();
    if (additive) {
        std::vector<int> merged = current.faces;
        std::vector<char> inFaces(static_cast<std::size_t>(faceCount), 0);
        for (int face : merged)
            if (face >= 0 && face < faceCount) inFaces[face] = 1;
        for (int face : hits) {
            if (face < 0 || face >= faceCount || inFaces[face]) continue;
            inFaces[face] = 1;
            merged.push_back(face);
        }
        std::vector<int> mergedEdges = current.edges;
        std::vector<char> inEdges(static_cast<std::size_t>(halfEdgeCount), 0);
        for (int edge : mergedEdges)
            if (edge >= 0 && edge < halfEdgeCount) inEdges[edge] = 1;
        for (int edge : edgeHits) {
            if (edge < 0 || edge >= halfEdgeCount || inEdges[edge]) continue;
            inEdges[edge] = 1;
            mergedEdges.push_back(edge);
        }
        const int pointCount = static_cast<int>(document_.points().size());
        std::vector<int> mergedPoints = current.points;
        std::vector<char> inPoints(static_cast<std::size_t>(pointCount), 0);
        for (int point : mergedPoints)
            if (point >= 0 && point < pointCount) inPoints[point] = 1;
        for (int point : pointHits) {
            if (point < 0 || point >= pointCount || inPoints[point]) continue;
            inPoints[point] = 1;
            mergedPoints.push_back(point);
        }
        const int segmentCount = query.segments ? static_cast<int>(query.segments->size()) : 0;
        std::vector<int> mergedSegments = current.segments;
        std::vector<char> inSegments(static_cast<std::size_t>(segmentCount), 0);
        for (int segment : mergedSegments)
            if (segment >= 0 && segment < segmentCount) inSegments[segment] = 1;
        for (int segment : segmentHits) {
            if (segment < 0 || segment >= segmentCount || inSegments[segment]) continue;
            inSegments[segment] = 1;
            mergedSegments.push_back(segment);
        }
        std::vector<int> mergedVertices = current.vertices;
        std::vector<char> inVertices(static_cast<std::size_t>(vertexCount), 0);
        for (int vertex : mergedVertices)
            if (vertex >= 0 && vertex < vertexCount) inVertices[vertex] = 1;
        for (int vertex : vertexHits) {
            if (vertex < 0 || vertex >= vertexCount || inVertices[vertex]) continue;
            inVertices[vertex] = 1;
            mergedVertices.push_back(vertex);
        }
        std::vector<int> mergedInstances = current.instances;
        for (int instance : instanceHits) {
            if (std::find(mergedInstances.begin(), mergedInstances.end(), instance) ==
                mergedInstances.end())
                mergedInstances.push_back(instance);
        }
        std::vector<int> mergedGuides = current.guides;
        for (int guide : guideHits) {
            if (std::find(mergedGuides.begin(), mergedGuides.end(), guide) ==
                mergedGuides.end())
                mergedGuides.push_back(guide);
        }
        std::vector<int> mergedDimensions = current.dimensions;
        for (int dimension : dimensionHits) {
            if (std::find(mergedDimensions.begin(), mergedDimensions.end(), dimension) ==
                mergedDimensions.end())
                mergedDimensions.push_back(dimension);
        }
        if (mergedGuides == current.guides && mergedDimensions == current.dimensions &&
            sameSelection(merged, mergedEdges, mergedVertices, mergedPoints, mergedSegments,
                          current.guides, mergedInstances))
            return false;
        current.faces = merged;
        current.edges = mergedEdges;
        current.vertices = mergedVertices;
        current.points = mergedPoints;
        current.segments = mergedSegments;
        current.guides = mergedGuides;
        current.dimensions = mergedDimensions;
        current.instances = mergedInstances;
        return true;
    }

    if (guideHits.empty() && dimensionHits.empty() &&
        sameSelection(hits, edgeHits, vertexHits, pointHits, segmentHits, {}, instanceHits))
        return false;
    current = Selection{hits, edgeHits, vertexHits, pointHits, segmentHits, {}, guideHits,
                        dimensionHits, instanceHits};
    return true;
}

Prompt SelectTool::prompt() const
{
    const Selection& current = document_.selection();
    const std::size_t count = current.faces.size() + current.edges.size() +
                              current.vertices.size() + current.points.size() +
                              current.segments.size() + current.guides.size() +
                              current.dimensions.size() + current.instances.size();
    if (count == 0)
        return {"Select: click a face, edge, vertex, point, drawn line, guide or dimension, or "
                "drag a box"};

    // The next step after picking is usually moving what is held, so the line
    // names the way there; copying applies to everything Move can duplicate.
    if (!current.faces.empty() || !current.instances.empty() || !current.edges.empty() ||
        !current.vertices.empty() || !current.points.empty() || !current.segments.empty())
        return {"Select: %n entity selected - Shift-click to add or remove, M to move (Alt to "
                "copy)",
                nullptr, {}, {}, static_cast<int>(count)};
    return {"Select: %n entity selected - Shift-click to add or remove, M to move", nullptr, {},
            {}, static_cast<int>(count)};
}

}  // namespace wb
