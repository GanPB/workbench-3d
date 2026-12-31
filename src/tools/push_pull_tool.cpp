#include "tools_internal.h"

namespace wb {
using namespace detail;

// ---------------------------------------------------------------------------
// Push/pull
// ---------------------------------------------------------------------------

namespace {

/// Wireframe of a push/pull: the moved boundary and its corner trails. Shared
/// by the live drag and by a typed correction after the pull was committed.
std::vector<Vec3> pushPullLines(const std::vector<Vec3>& boundary, const Vec3& normal,
                                double offset)
{
    std::vector<Vec3> lines;
    if (boundary.size() < 3) return lines;

    const Vec3 shift = normal * offset;
    const std::size_t count = boundary.size();
    for (std::size_t i = 0; i < count; ++i) {
        lines.push_back(boundary[i] + shift);
        lines.push_back(boundary[(i + 1) % count] + shift);
    }

    if (std::abs(offset) > kGeometryEpsilon) {
        for (const Vec3& corner : boundary) {
            lines.push_back(corner);
            lines.push_back(corner + shift);
        }
    }
    return lines;
}

}  // namespace

void PushPullTool::activate()
{
    hoveredFace_ = -1;
    activeFace_ = -1;
    targetFace_ = -1;
    boundary_.clear();
    cursorOffset_ = 0.0;
    offset_ = 0.0;
    cursorOrigin_ = origin_;
    createNew_ = false;
    hasScreen_ = false;
    lastScreen_ = {0.0, 0.0};
    typedDistance_ = false;
    hasLast_ = false;
    lastFace_ = -1;
    lastBoundary_.clear();
    preview_.clear();
}

void PushPullTool::cancel() { activate(); }

void PushPullTool::setCreateNew(bool createNew)
{
    // Ctrl is a mode for the pull, not for the key: latch it when the face is
    // picked so releasing Ctrl during the drag does not change the result.
    // Pressing Ctrl mid-pull still turns the mode on.
    if (createNew || activeFace_ < 0) createNew_ = createNew;
}

void PushPullTool::hover(const InferQuery& query)
{
    if (!query.camera || !query.mesh) return;

    if (activeFace_ < 0) {
        const int picked = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
        if (picked != hoveredFace_) {
            hoveredFace_ = picked;
            // The refusal belongs to the face it was given on; moving to
            // another face clears it for the next click.
            refusal_ = PushPullRefusal::None;
        }
        preview_.clear();
        return;
    }

    // A pan or orbit drag moves the pointer across the view as well as moving
    // the camera. That pointer motion belongs to the camera gesture, not to
    // the pull: remember where the pointer ended so the next real move resumes
    // from there, but leave the distance and snap alone.
    if (query.cameraGesture) {
        lastScreen_ = query.screen;
        hasScreen_ = true;
        if (!typedDistance_ && anchorOriginAtCursor(query, cursorOffset_, &origin_))
            cursorOrigin_ = origin_;
        return;
    }

    // Camera motion can trigger a hover refresh without any cursor motion.
    // Push/pull is driven by the cursor's movement, so keep the current offset
    // while zooming, orbiting, or panning and measure again only after the
    // cursor reaches a new screen position.
    if (hasScreen_ && glm::distance(query.screen, lastScreen_) <= 1e-9) return;
    // The distance is built from this cursor step, not from the pixel the face
    // was clicked at. A zoom or an orbit changes both the pixels-per-metre scale
    // and where the clicked point lands on screen, so a step measured from a
    // pixel captured in the old view set the pull to the wrong distance: after a
    // zoom the extrusion collapsed, and the preview stopped tracking the cursor.
    const glm::dvec2 from = hasScreen_ ? lastScreen_ : query.screen;
    lastScreen_ = query.screen;
    hasScreen_ = true;
    // The pointer moved, so the distance it is asking for is new: the previous
    // refusal no longer describes what this pull would do.
    refusal_ = PushPullRefusal::None;

    // Keep the free cursor distance following the pointer every time it moves,
    // even while a snap holds the preview. Otherwise leaving a snap resumed from
    // the snapped distance instead of the pointer's, and the preview stayed
    // permanently offset from the cursor. The measurement is absolute unless a
    // typed distance is in charge, so an orbit, zoom or pan during the drag is
    // corrected on the next real pointer move instead of leaving a permanent
    // gap between the preview and the cursor.
    measure(query, from, !typedDistance_);

    // Pointing at another face parallel to this one snaps the push/pull onto
    // that face's plane, the "push/pull to here" behaviour. Perpendicular or
    // tilted faces have no meaningful landing plane along the normal, so they
    // never capture the drag.
    double toFace = 0.0;
    if (measureToFace(query, &toFace)) {
        offset_ = toFace;
    } else {
        targetFace_ = -1;
        snapToParallelPlane(query);
    }
    updatePreview();
    if (!typedDistance_) anchorOriginAtCursor(query, cursorOffset_, &cursorOrigin_);
}

bool PushPullTool::screenDerivative(const InferQuery& query, double offset,
                                    glm::dvec2* derivative) const
{
    if (!query.camera) return false;
    const Camera& camera = *query.camera;
    const Vec3 point = origin_ + normal_ * offset;
    // One pixel of this depth gives a local difference small enough to be the
    // true derivative, but large enough not to lose precision in screen space.
    const double probe = std::max(camera.worldPerPixelAt(point), 1e-9);
    glm::dvec2 centre{0.0};
    if (!camera.project(point, centre)) return false;
    glm::dvec2 lifted{0.0};
    if (camera.project(point + normal_ * probe, lifted)) {
        *derivative = (lifted - centre) / probe;
        return glm::dot(*derivative, *derivative) > 1e-12;
    }
    // Near the eye the forward probe can cross behind the camera; the backward
    // difference has the same derivative with the opposite sign.
    if (camera.project(point - normal_ * probe, lifted)) {
        *derivative = (centre - lifted) / probe;
        return glm::dot(*derivative, *derivative) > 1e-12;
    }
    return false;
}

bool PushPullTool::anchorOriginAtCursor(const InferQuery& query, double offset,
                                           Vec3* origin) const
{
    if (!query.camera || boundary_.empty() || origin == nullptr) return false;
    const Ray ray = query.camera->rayThrough(query.screen);
    const double denominator = glm::dot(ray.dir, normal_);
    if (std::abs(denominator) <= 1e-6) return false;

    // Intersect the cursor ray with the plane the face would occupy at
    // `offset`, then subtract that offset to put the point back on the face's
    // original plane. The boundary vertex is a stable plane origin, so repeated
    // anchoring does not accumulate a normal-direction drift.
    const Vec3 planeOrigin = boundary_.front() + normal_ * offset;
    const double t = glm::dot(planeOrigin - ray.origin, normal_) / denominator;
    if (!(t > 0.0) || !std::isfinite(t)) return false;
    *origin = ray.origin + ray.dir * t - normal_ * offset;
    return true;
}

void PushPullTool::snapToParallelPlane(const InferQuery& query)
{
    if (!query.mesh || !query.camera) return;

    // The snap works in screen space: a few pixels of motion along the normal,
    // the same scale measure() uses, so it feels the same at every zoom level.
    offset_ = cursorOffset_;
    glm::dvec2 derivative{0.0};
    if (!screenDerivative(query, cursorOffset_, &derivative)) return;
    const double pixelsPerMetre = glm::length(derivative);
    if (!(pixelsPerMetre > 1e-9)) return;
    const double tolerance = kPushPullSnapPixels / pixelsPerMetre;

    const Mesh& mesh = *query.mesh;
    double bestDifference = tolerance;
    double snapped = cursorOffset_;
    int bestFace = -1;

    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (face == activeFace_) continue;
        // Only planes parallel to the face being moved can be matched.
        if (std::abs(glm::dot(mesh.faceNormal(face), normal_)) < 1.0 - 1e-6) continue;

        const std::vector<int> loop = mesh.faceLoop(face);
        if (loop.empty()) continue;
        const Vec3 point = mesh.vertices()[loop.front()].position;
        const double along = glm::dot(point - origin_, normal_);
        if (std::abs(along) <= kWeldTolerance) continue;  // this face's own plane

        const double difference = std::abs(along - cursorOffset_);
        if (difference >= bestDifference) continue;
        bestDifference = difference;
        snapped = along;
        bestFace = face;
    }

    if (bestFace < 0) return;
    offset_ = snapped;
    targetFace_ = bestFace;
}

bool PushPullTool::measureToFace(const InferQuery& query, double* distance)
{
    targetFace_ = pickFace(*query.mesh, *query.camera, query.screen, query.cache);
    if (targetFace_ < 0 || targetFace_ == activeFace_) return false;

    const Vec3 targetNormal = query.mesh->faceNormal(targetFace_);
    // Only a parallel face is a landing plane for a face moving along its
    // normal. A tilted or perpendicular face would give a meaningless
    // intersection distance and yank the preview far away from the pointer.
    if (std::abs(glm::dot(normal_, targetNormal)) < 1.0 - 1e-6) return false;
    const double denominator = glm::dot(normal_, targetNormal);
    if (std::abs(denominator) <= 1e-9) return false;

    const std::vector<int> loop = query.mesh->faceLoop(targetFace_);
    if (loop.empty()) return false;
    const Vec3 targetOrigin = query.mesh->vertices()[loop.front()].position;

    const double along = glm::dot(targetOrigin - origin_, targetNormal) / denominator;
    if (!std::isfinite(along) || std::abs(along) <= kWeldTolerance) return false;

    *distance = along;
    return true;
}

void PushPullTool::selectFace(const InferQuery& query)
{
    if (!query.mesh || hoveredFace_ < 0) return;

    // A smoothed surface is one curved face: it cannot be pushed as a whole,
    // so do not pick one facet out of the curve or start a preview of it.
    if (query.mesh->smoothSurfaceFaces(hoveredFace_).size() > 1) {
        refusal_ = PushPullRefusal::CurvedSurface;
        return;
    }

    activeFace_ = hoveredFace_;
    normal_ = query.mesh->faceNormal(activeFace_);
    boundary_.clear();

    Vec3 sum(0.0);
    for (int index : query.mesh->faceLoop(activeFace_)) {
        const Vec3& position = query.mesh->vertices()[index].position;
        boundary_.push_back(position);
        sum += position;
    }
    if (!boundary_.empty()) origin_ = sum / static_cast<double>(boundary_.size());

    // Measure from the point that was actually clicked, not the centroid. A
    // click near a corner is metres away from the centroid on a large face,
    // which used to make the first mouse move jump the extrusion that far. It
    // also keeps the pixels-per-metre scale local, which matters at close zoom.
    const Ray ray = query.camera->rayThrough(query.screen);
    const double denominator = glm::dot(ray.dir, normal_);
    if (std::abs(denominator) > kGeometryEpsilon) {
        const double t = glm::dot(origin_ - ray.origin, normal_) / denominator;
        if (t > 0.0) origin_ = ray.origin + ray.dir * t;
    }

    // The measurement origin and the cursor anchor both start at the point
    // actually clicked, so a click near a corner does not jump to the centroid.
    cursorOrigin_ = origin_;
    cursorOffset_ = 0.0;
    offset_ = 0.0;
    refusal_ = PushPullRefusal::None;
    // The click pixel is where measuring starts, so the first mouse move pulls
    // the face by what that movement is worth instead of jumping to the point
    // under the cursor.
    lastScreen_ = query.screen;
    hasScreen_ = true;
    updatePreview();
}

void PushPullTool::measure(const InferQuery& query, const glm::dvec2& from, bool absolute)
{
    // Put the preview on the normal's projected line at the pointer's position
    // along that line. The derivative at the current depth gives the line's
    // screen direction and pixels-per-metre; solving the screen projection
    // itself (rather than assuming a constant scale) keeps the preview under the
    // pointer through perspective, however fast the mouse moves or how many
    // events the platform coalesces. Working from where the preview already is
    // rather than accumulating steps from the click means a camera gesture that
    // moved the preview off the pointer is corrected on the next pointer move
    // instead of leaving the gap in place for the rest of the drag.
    if (!query.camera) return;

    glm::dvec2 derivative{0.0};
    if (!screenDerivative(query, cursorOffset_, &derivative)) return;
    const double speed = glm::length(derivative);
    if (!(speed > 1e-9)) return;
    const glm::dvec2 direction = derivative / speed;

    const Camera& camera = *query.camera;
    glm::dvec2 base{0.0};
    if (!camera.project(origin_ + normal_ * cursorOffset_, base)) return;

    double step = 0.0;
    if (absolute) {
        // The cursor may sit off the normal's screen line; use its projection
        // onto the line so a sideways drag leaves the pull on the axis.
        step = glm::dot(query.screen - base, direction);
    } else {
        const glm::dvec2 delta = query.screen - from;
        if (!(glm::length(delta) > 0.0)) return;
        step = glm::dot(delta, direction);
    }
    if (std::abs(step) < 1e-12) return;

    // Newton on the projected position along the normal line. The linear guess
    // is already close; perspective makes the true mapping converge in a few
    // steps and a residual check keeps a bad solve from moving the preview.
    double offset = cursorOffset_ + step / speed;
    for (int iteration = 0; iteration < 12; ++iteration) {
        glm::dvec2 projected{0.0};
        if (!camera.project(origin_ + normal_ * offset, projected)) return;
        const double error = glm::dot(projected - base, direction) - step;
        if (std::abs(error) < 1e-10) break;
        glm::dvec2 localDerivative{0.0};
        if (!screenDerivative(query, offset, &localDerivative)) return;
        const double localSpeed = glm::dot(localDerivative, direction);
        if (!(std::abs(localSpeed) > 1e-9)) return;
        offset -= error / localSpeed;
        if (!std::isfinite(offset)) return;
    }

    glm::dvec2 checkProjected{0.0};
    if (!camera.project(origin_ + normal_ * offset, checkProjected)) return;
    const double residual = std::abs(glm::dot(checkProjected - base, direction) - step);
    if (!(residual <= std::max(1e-4, std::abs(step) * 1e-4))) return;
    cursorOffset_ = offset;
}

void PushPullTool::updatePreview()
{
    if (activeFace_ < 0 || boundary_.size() < 3) {
        preview_.clear();
        return;
    }
    preview_ = pushPullLines(boundary_, normal_, offset_);
}

bool PushPullTool::click(const InferQuery& query)
{
    WB_PROFILE_SCOPE("PushPullTool::click");
    hover(query);

    if (activeFace_ < 0) {
        if (hoveredFace_ < 0) return false;
        selectFace(query);
        return false;
    }

    return applyDistance(offset_);
}

bool PushPullTool::previewPoint(Vec3* point) const
{
    if (activeFace_ < 0 || point == nullptr) return false;
    *point = cursorOrigin_ + normal_ * offset_;
    return true;
}

bool PushPullTool::applyDistance(double distance)
{
    if (std::abs(distance) <= kWeldTolerance) return false;
    if (activeFace_ < 0) return resizeLast(distance);

    const int face = activeFace_;
    const bool asNew = createNew_;
    const std::vector<Vec3> boundary = boundary_;
    const Vec3 normal = normal_;

    PushPullRefusal refusal = PushPullRefusal::None;
    const bool changed = document_.extrudeFace(face, distance, asNew, &refusal) >= 0;
    if (!changed) {
        // Keep the pull alive. Putting the tool back to "pick a face" here threw
        // the gesture away, so a pull that was refused made the user start again
        // from zero; now they can drag back to a distance that fits, and the
        // status line says why nothing happened until they do.
        refusal_ = refusal;
        return false;
    }
    activate();
    // The tool is back to picking a face, and the refusal belongs to the last
    // attempt only.
    refusal_ = PushPullRefusal::None;
    if (changed) {
        hasLast_ = true;
        lastFace_ = face;
        lastDistance_ = distance;
        lastAsNew_ = asNew;
        lastBoundary_ = boundary;
        lastNormal_ = normal;
        lastRevision_ = document_.revision();
    }
    return changed;
}

bool PushPullTool::resizeLast(double distance)
{
    if (!hasLast_ || activeFace_ >= 0) return false;
    // The pull's own step must still be the last edit, or undoing it would throw
    // away something else.
    if (document_.revision() != lastRevision_) return false;

    if (!document_.undo()) return false;
    PushPullRefusal refusal = PushPullRefusal::None;
    if (document_.extrudeFace(lastFace_, distance, lastAsNew_, &refusal) < 0) {
        document_.redo();  // put the pull we replaced back
        // The correction was refused for a reason; keep it for the status line
        // instead of falling back to the ordinary "type a new distance".
        refusal_ = refusal;
        return false;
    }
    lastDistance_ = distance;
    lastRevision_ = document_.revision();
    preview_.clear();
    return true;
}

bool PushPullTool::previewDistance(double distance)
{
    if (std::abs(distance) <= kWeldTolerance) return false;

    if (activeFace_ >= 0) {
        cursorOffset_ = distance;
        offset_ = distance;
        typedDistance_ = true;
        updatePreview();
        return true;
    }

    if (!hasLast_ || lastBoundary_.size() < 3) return false;
    preview_ = pushPullLines(lastBoundary_, lastNormal_, distance);
    return true;
}


Prompt PushPullTool::prompt(Unit unit) const
{
    if (refusal_ != PushPullRefusal::None) {
        Prompt refusal;
        refusal.text = pushPullRefusalText(refusal_);
        refusal.alert = true;
        return refusal;
    }
    if (activeFace_ < 0) {
        if (hasLast_)
            return {"Push/Pull %1 - type a new distance to adjust the last pull", nullptr,
                    formatLength(lastDistance_, unit)};
        return {"Push/Pull: click a face to move it (Ctrl: stand a new volume on it)"};
    }

    // The volume is part of each sentence, not a phrase appended to a template:
    // a language has to be able to place it where its own grammar wants it.
    const std::string amount = formatLength(offset_, unit);
    if (targetFace_ >= 0)
        return createNew_
                   ? Prompt{"Push/Pull %1 - a new volume, aligned with a face, or type a distance",
                            nullptr, amount}
                   : Prompt{"Push/Pull %1 - the face, aligned with a face, or type a distance",
                            nullptr, amount};
    return createNew_ ? Prompt{"Push/Pull %1 - a new volume, click to finish, or type a distance",
                              nullptr, amount}
                      : Prompt{"Push/Pull %1 - the face, click to finish, or type a distance",
                              nullptr, amount};
}

}  // namespace wb
