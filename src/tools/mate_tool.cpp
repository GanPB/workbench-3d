#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Mate
// ---------------------------------------------------------------------------

void MateTool::activate()
{
    clearPick();
    hoveredFace_ = -1;
    hoverPoint_ = Vec3(0.0);
    hoverOnFace_ = false;
    refusal_ = Refusal::None;
    snap_ = SnapHit{};
    highlight_.clear();
}

void MateTool::clearPick()
{
    movingFaces_.clear();
    movingVertices_.clear();
    boundary_.clear();
    movingShape_ = BoardShape{};
    sourceFace_ = -1;
    sourcePoint_ = Vec3(0.0);
    ready_ = false;
    delta_ = Vec3(0.0);
    preview_.clear();
}

bool MateTool::movingFace(int face) const
{
    return face >= 0 &&
           std::find(movingFaces_.begin(), movingFaces_.end(), face) != movingFaces_.end();
}

void MateTool::pickSource(int face, const Vec3& point, const std::vector<int>& board)
{
    clearPick();
    refusal_ = Refusal::None;
    const Mesh& mesh = document_.mesh();
    if (face < 0 || face >= mesh.faceCount()) return;
    Vec3 normal = mesh.faceNormal(face);
    const double length = glm::length(normal);
    if (length <= kGeometryEpsilon) return;
    sourceFace_ = face;
    sourcePoint_ = point;
    movingShape_ = boardShapeForSelection(document_, board);
    movingFaces_ = board;
    const auto addVertex = [this](int vertex) {
        if (vertex >= 0 && std::find(movingVertices_.begin(), movingVertices_.end(), vertex) ==
                              movingVertices_.end())
            movingVertices_.push_back(vertex);
    };
    for (int member : board) {
        if (member < 0 || member >= mesh.faceCount()) continue;
        for (const std::vector<int>& loop : mesh.faceLoops(member)) {
            for (std::size_t i = 0; i < loop.size(); ++i) {
                const int a = loop[i];
                const int b = loop[(i + 1) % loop.size()];
                if (a < 0 || b < 0 || a >= mesh.vertexCount() || b >= mesh.vertexCount()) continue;
                addVertex(a);
                addVertex(b);
                boundary_.push_back(mesh.vertices()[static_cast<std::size_t>(a)].position);
                boundary_.push_back(mesh.vertices()[static_cast<std::size_t>(b)].position);
            }
        }
    }
}

void MateTool::hover(const InferQuery& query)
{
    if (!query.mesh || !query.camera) return;
    const Mesh& mesh = *query.mesh;
    InferQuery local = query;
    // Ordinary geometry snaps only: an axis line through the cursor is not a
    // point on a face to lay the board against.
    local.allowAxis = false;
    local.anchor = nullptr;
    const SnapHit hit = infer(local);

    hoveredFace_ = pickFace(mesh, *query.camera, query.screen, query.cache);
    hoverPoint_ = Vec3(0.0);
    hoverOnFace_ = false;
    snap_ = SnapHit{};
    if (hoveredFace_ >= 0) {
        bool onFace = false;
        // A geometry snap that lands on the picked face gives the exact meeting
        // point: a corner, a midpoint or a point along an edge. Anywhere else
        // the point is where the cursor ray meets the face.
        if (hit.valid && pointInFacePlane(mesh, hoveredFace_, hit.point) &&
            mesh.pointWithinFace(hoveredFace_, hit.point)) {
            hoverPoint_ = hit.point;
            snap_ = hit;
            onFace = true;
        } else {
            const std::vector<int> loop = mesh.faceLoop(hoveredFace_);
            if (!loop.empty()) {
                const Vec3 origin =
                    mesh.vertices()[static_cast<std::size_t>(loop.front())].position;
                const Vec3 normal = mesh.faceNormal(hoveredFace_);
                const Ray ray = query.camera->rayThrough(query.screen);
                const double denominator = glm::dot(ray.dir, normal);
                if (std::abs(denominator) > 1e-12) {
                    const double t = glm::dot(origin - ray.origin, normal) / denominator;
                    if (t > 0.0) {
                        hoverPoint_ = ray.origin + ray.dir * t;
                        snap_ = SnapHit{};
                        snap_.valid = true;
                        snap_.kind = SnapKind::OnFace;
                        snap_.point = hoverPoint_;
                        snap_.face = hoveredFace_;
                        onFace = true;
                    }
                }
            }
        }
        hoverOnFace_ = onFace;
        if (!onFace) hoveredFace_ = -1;
    } else if (hit.valid && hit.kind != SnapKind::Axis) {
        snap_ = hit;
    }

    ready_ = false;
    delta_ = Vec3(0.0);
    preview_.clear();
    refusal_ = Refusal::None;
    if (sourceFace_ >= 0 && hoverOnFace_ && !movingFace(hoveredFace_) &&
        hoveredFace_ != sourceFace_ && movingShape_.valid) {
        Vec3 normal = mesh.faceNormal(hoveredFace_);
        const double length = glm::length(normal);
        if (length > kGeometryEpsilon) {
            normal /= length;
            // The board only slides, so it needs a face parallel to the target
            // face. The board rests on the viewer's side of the face, its
            // support plane along the normal sitting on the target plane.
            double axisAlign = 0.0;
            for (const Vec3& axis : movingShape_.axis)
                axisAlign = std::max(axisAlign, std::abs(glm::dot(axis, normal)));
            if (axisAlign >= 0.999) {
                const double plane = glm::dot(hoverPoint_, normal);
                const double lowest =
                    glm::dot(movingShape_.center, normal) - movingShape_.extentAlong(normal);
                const double alongNormal = plane - lowest;
                const Vec3 offset = hoverPoint_ - sourcePoint_;
                delta_ = offset + normal * (alongNormal - glm::dot(offset, normal));
                ready_ = true;
                preview_.reserve(boundary_.size());
                for (std::size_t i = 0; i + 1 < boundary_.size(); i += 2) {
                    preview_.push_back(boundary_[i] + delta_);
                    preview_.push_back(boundary_[i + 1] + delta_);
                }
            }
        }
    }

    highlight_.clear();
    const auto addHighlight = [this](int face) {
        if (face >= 0 && std::find(highlight_.begin(), highlight_.end(), face) == highlight_.end())
            highlight_.push_back(face);
    };
    addHighlight(sourceFace_);
    addHighlight(hoveredFace_);
}

bool MateTool::click(const InferQuery& query)
{
    if (!query.mesh || !query.camera) return false;
    const Mesh& mesh = *query.mesh;
    // The click is judged from the same hover the prompt was showing.
    hover(query);
    refusal_ = Refusal::None;

    // A click on the board that is already picked starts again from this face:
    // the first pick is only a face, not a commitment.
    if (hoverOnFace_ &&
        (sourceFace_ < 0 || movingFace(hoveredFace_) || hoveredFace_ == sourceFace_)) {
        const int face = hoveredFace_;
        std::vector<int> board = pickedMoveFaces(document_, face);
        if (board.size() == 1 && board.front() == face &&
            document_.groupIdForFace(face) < 0 && document_.componentIdForFace(face) < 0) {
            const std::vector<int> solid = closedSolidFacesAt(mesh, face);
            if (!solid.empty()) board = solid;
        }
        if (board.empty() || !boardShapeForSelection(document_, board).valid) {
            refusal_ = Refusal::NotBoard;
            ready_ = false;
            preview_.clear();
            return false;
        }
        pickSource(face, hoverPoint_, board);
        highlight_.clear();
        highlight_.push_back(face);
        return false;
    }

    if (sourceFace_ >= 0 && hoverOnFace_ && ready_ && !movingVertices_.empty()) {
        const std::vector<int> vertices = movingVertices_;
        const Vec3 delta = delta_;
        clearPick();
        hoveredFace_ = -1;
        hoverOnFace_ = false;
        snap_ = SnapHit{};
        highlight_.clear();
        return document_.moveVertices(vertices, delta);
    }

    if (sourceFace_ >= 0 && hoverOnFace_) {
        refusal_ = Refusal::NotParallel;
        return false;
    }
    refusal_ = Refusal::NotBoard;
    return false;
}

Prompt MateTool::prompt() const
{
    if (refusal_ == Refusal::NotBoard)
        return {"Mate: click a face of a board to move", nullptr, {}, {}, -1, nullptr, true};
    if (refusal_ == Refusal::NotParallel)
        return {"Mate: the board needs a face parallel to that one - turn the board first",
                nullptr, {}, {}, -1, nullptr, true};
    if (sourceFace_ < 0)
        return {"Mate: click a face on the board to move, then the point on the face it should "
                "lie on"};
    if (ready_)
        return {"Mate: click to lay the board flat on this face - Esc cancels"};
    return {"Mate: click a face parallel to one of the board's faces - Esc cancels"};
}

}  // namespace wb
