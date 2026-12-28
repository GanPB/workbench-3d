#include "camera.h"

#include <algorithm>
#include <cmath>
#include <numbers>

#include <glm/gtc/matrix_transform.hpp>

namespace {

constexpr double kPi = std::numbers::pi;
constexpr double kZoomFactorPerNotch = 0.88;
constexpr double kMaxPitch = 89.0 * kPi / 180.0;
// Keep a few millimetres visible at the closest zoom. At the default 800-pixel
// viewport this still gives several pixels per hundredth of a millimetre, but
// avoids the unstable projection and unusable picking that occur at extreme
// close-up distances.
constexpr double kMinDistance = 0.008;      // ~5 mm visible height
constexpr double kMaxDistance = 50000.0;
constexpr double kMinOrthoHeight = 0.005;   // 5 mm visible height
constexpr double kMaxOrthoHeight = 100000.0;
constexpr double kMinNearPlane = 1.0e-5;    // 0.01 mm, so thin faces are not clipped
constexpr double kMinPerspectiveFarPlane = 10.0;
// Only a surface behind the eye is an invalid zoom anchor. Do not reject a
// very close positive anchor: falling back to the view plane at that moment
// would let the next wheel step carry the camera through the surface.
constexpr double kMinAnchorDepth = 1e-9;

}  // namespace

Camera::Camera() = default;

void Camera::setViewport(int width, int height)
{
    const int w = std::max(1, width);
    const int h = std::max(1, height);
    if (w == width_ && h == height_) return;
    width_ = w;
    height_ = h;
    touch();
}

void Camera::setOrthographic(bool on)
{
    if (on == ortho_) return;
    ortho_ = on;
    touch();
}

CameraView Camera::view() const
{
    CameraView view;
    view.target = target_;
    view.distance = distance_;
    view.yaw = yaw_;
    view.pitch = pitch_;
    view.orthoHeight = orthoHeight_;
    view.orthographic = ortho_;
    return view;
}

bool Camera::setView(const CameraView& view)
{
    if (!std::isfinite(view.target.x) || !std::isfinite(view.target.y) ||
        !std::isfinite(view.target.z) || !std::isfinite(view.distance) ||
        !std::isfinite(view.yaw) || !std::isfinite(view.pitch) ||
        !std::isfinite(view.orthoHeight))
        return false;

    target_ = view.target;
    distance_ = std::clamp(view.distance, kMinDistance, kMaxDistance);
    orthoHeight_ = std::clamp(view.orthoHeight, kMinOrthoHeight, kMaxOrthoHeight);
    yaw_ = view.yaw;
    while (yaw_ > kPi) yaw_ -= 2.0 * kPi;
    while (yaw_ < -kPi) yaw_ += 2.0 * kPi;
    pitch_ = std::clamp(view.pitch, -kMaxPitch, kMaxPitch);
    ortho_ = view.orthographic;
    basisValid_ = false;
    touch();
    return true;
}

void Camera::updateBasis() const
{
    if (basisValid_) return;
    const double cp = std::cos(pitch_);
    basisOffset_ = {cp * std::cos(yaw_), cp * std::sin(yaw_), std::sin(pitch_)};
    const glm::dvec3 forward = -basisOffset_;
    const glm::dvec3 r = glm::cross(forward, glm::dvec3(0.0, 0.0, 1.0));
    const double len = glm::length(r);
    // Degenerate when looking straight down; fall back to world +X.
    basisRight_ = len > 1e-9 ? r / len : glm::dvec3(1.0, 0.0, 0.0);
    basisUp_ = glm::cross(basisRight_, forward);
    basisValid_ = true;
}

glm::dvec3 Camera::offsetDirection() const
{
    updateBasis();
    return basisOffset_;
}

glm::dvec3 Camera::eye() const { return target_ + offsetDirection() * distance_; }

glm::dvec3 Camera::forward() const
{
    updateBasis();
    return -basisOffset_;
}

glm::dvec3 Camera::right() const
{
    updateBasis();
    return basisRight_;
}

glm::dvec3 Camera::up() const
{
    updateBasis();
    return basisUp_;
}

void Camera::setOrbitDegreesPerPixel(double degrees)
{
    orbitRadiansPerPixel_ = std::clamp(degrees, 0.05, 1.5) * kPi / 180.0;
}

void Camera::setPanSpeed(double speed) { panSpeed_ = std::clamp(speed, 0.2, 3.0); }

void Camera::setZoomSpeed(double speed) { zoomSpeed_ = std::clamp(speed, 0.2, 3.0); }

void Camera::orbit(double dxPixels, double dyPixels)
{
    if (invertOrbit_) {
        dxPixels = -dxPixels;
        dyPixels = -dyPixels;
    }
    yaw_ -= dxPixels * orbitRadiansPerPixel_;
    pitch_ = std::clamp(pitch_ + dyPixels * orbitRadiansPerPixel_, -kMaxPitch, kMaxPitch);

    while (yaw_ > kPi) yaw_ -= 2.0 * kPi;
    while (yaw_ < -kPi) yaw_ += 2.0 * kPi;
    basisValid_ = false;
    touch();
}

void Camera::lookAround(double dxPixels, double dyPixels)
{
    if (invertOrbit_) {
        dxPixels = -dxPixels;
        dyPixels = -dyPixels;
    }

    // The eye must not move, so capture it before the angles change and put the
    // target back along the new direction from it. Orbiting around the target
    // and then sliding the target to keep the eye fixed is the same turn seen
    // from the other end; the distance, and with it the view height, stays put.
    const glm::dvec3 fixedEye = eye();
    yaw_ -= dxPixels * orbitRadiansPerPixel_;
    pitch_ = std::clamp(pitch_ + dyPixels * orbitRadiansPerPixel_, -kMaxPitch, kMaxPitch);

    while (yaw_ > kPi) yaw_ -= 2.0 * kPi;
    while (yaw_ < -kPi) yaw_ += 2.0 * kPi;
    basisValid_ = false;

    target_ = fixedEye - offsetDirection() * distance_;
    touch();
}

bool Camera::standAt(const glm::dvec3& point)
{
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
        return false;

    const glm::dvec3 fromTarget = point - target_;
    const double newDistance = glm::length(fromTarget);
    if (!std::isfinite(newDistance) || newDistance < kMinDistance ||
        newDistance > kMaxDistance)
        return false;

    // The turntable cannot hold the eye on a point directly above or below the
    // target: the pitch clamp would tilt the eye away from it, and a lookAt
    // straight up or down has no usable up vector. Refuse rather than move the
    // camera somewhere other than the picked point.
    const glm::dvec3 direction = fromTarget / newDistance;
    if (std::abs(direction.z) > std::sin(kMaxPitch)) return false;

    yaw_ = std::atan2(direction.y, direction.x);
    pitch_ = std::asin(direction.z);
    distance_ = newDistance;
    basisValid_ = false;
    touch();
    return true;
}

void Camera::pan(double dxPixels, double dyPixels, const glm::dvec3* anchor)
{
    // An anchored pan is a grabbed point rather than free camera motion: it
    // must stay under the dragged pointer even when pan speed or inversion
    // would scale or reverse an ordinary view pan.
    if (invertPan_ && !anchor) {
        dxPixels = -dxPixels;
        dyPixels = -dyPixels;
    }
    const double scale =
        anchor ? worldPerPixelAt(*anchor) : worldPerPixel() * panSpeed_;
    target_ += (-right() * dxPixels + up() * dyPixels) * scale;
    touch();
}

void Camera::zoom(double steps, const glm::dvec2& cursorPixels,
                  const glm::dvec3* surfaceAnchor)
{
    if (steps == 0.0) return;
    if (invertZoom_) steps = -steps;

    const double factor = std::pow(kZoomFactorPerNotch, steps * zoomSpeed_);

    if (ortho_) {
        // Parallel projection: scaling about the cursor is exactly a translation
        // of the target in the view plane, so measure, scale, measure again and
        // shift by the difference.
        const glm::dvec3 before = viewPlanePoint(cursorPixels);
        orthoHeight_ = std::clamp(orthoHeight_ * factor, kMinOrthoHeight, kMaxOrthoHeight);
        target_ += before - viewPlanePoint(cursorPixels);
        touch();
        return;
    }

    // Dolly the eye along the cursor ray instead of translating it parallel to
    // the view plane. Every world point on that ray keeps the same pixel, so
    // geometry at any depth stays under the cursor while zooming. Translating
    // the target only anchors the point where the ray meets the target plane,
    // which is why zooming on a nearby face used to slide it away.
    //
    // Given the actual surface under the cursor, the eye moves toward that
    // point and only a fraction of the way, so it never reaches or passes
    // through the face being zoomed: the object grows until the view is close,
    // then the zoom stops.
    //
    // The fraction is measured on the anchor's depth, not on the target's. The
    // target follows whatever was zoomed last, and measuring the notch against
    // it made the wheel dead after a close-up: with the target at the 8 mm
    // floor, a face 300 mm away could not be reached at all (the clamped notch
    // never changed the target distance), which read as the view locking up.
    // Measuring the anchor instead means every notch shrinks the thing under
    // the cursor by the same fraction at any depth, and the floor is the
    // standoff from that surface.
    glm::dvec3 anchor = viewPlanePoint(cursorPixels);
    double anchorDepth = distance_;
    if (surfaceAnchor) {
        const glm::dvec3 toSurface = *surfaceAnchor - eye();
        const double depth = glm::dot(toSurface, forward());
        if (depth > kMinAnchorDepth && glm::length(toSurface) > kMinAnchorDepth) {
            anchor = *surfaceAnchor;
            anchorDepth = depth;
        }
    }

    double newDepth = std::clamp(anchorDepth * factor, kMinDistance, kMaxDistance);
    // A notch never reverses direction, even when the anchor is already inside
    // the standoff: zooming in must not back the eye away from the surface.
    newDepth = factor < 1.0 ? std::min(newDepth, anchorDepth)
                            : std::max(newDepth, anchorDepth);
    if (newDepth == anchorDepth) return;

    const double scale = newDepth / anchorDepth;
    const glm::dvec3 newEye = anchor + (eye() - anchor) * scale;

    // Put the target on the anchor's new depth. That does not change the
    // picture - the eye and the view direction stay where the anchored eye put
    // them - but it keeps the view height, pan speed and orbit pivot scaled to
    // the surface under the cursor instead of to a point millimetres from the
    // eye with the model a hand's width away.
    distance_ = newDepth;
    target_ = newEye - offsetDirection() * distance_;
    touch();
}

void Camera::setDistance(double distance)
{
    distance_ = std::clamp(distance, kMinDistance, kMaxDistance);
    touch();
}

void Camera::moveEyeTo(const glm::dvec3& point)
{
    if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
        return;
    // Carrying the target along by the same delta keeps yaw, pitch and distance
    // exactly as they were; only the standpoint changes.
    target_ += point - eye();
    touch();
}

void Camera::reset()
{
    target_ = glm::dvec3(0.0);
    distance_ = 2.4;   // 1.5 m of ground visible vertically, the mm-scale default
    orthoHeight_ = 1.5;
    yaw_ = -0.7853981633974483;
    pitch_ = 0.5235987755982988;
    basisValid_ = false;
    touch();
}

void Camera::frame(const glm::dvec3& center, double radius)
{
    target_ = center;
    radius = std::max(radius, 0.5);
    distance_ = std::clamp(radius / std::tan(fovY_ * 0.5) * 1.3, kMinDistance, kMaxDistance);
    orthoHeight_ = std::clamp(radius * 2.6, kMinOrthoHeight, kMaxOrthoHeight);
    touch();
}

void Camera::focus(const glm::dvec3& center, double radius)
{
    target_ = center;
    radius = std::max(radius, 1e-4);
    distance_ = std::clamp(radius / std::tan(fovY_ * 0.5) * 1.3, kMinDistance, kMaxDistance);
    orthoHeight_ = std::clamp(radius * 2.6, kMinOrthoHeight, kMaxOrthoHeight);
    touch();
}

void Camera::groundFrame(glm::dvec3& focus, double& height) const
{
    focus = target_;
    height = viewHeight();

    // Within about a degree of level there is no ground ahead worth centring
    // on: the intersection is at the horizon, so keep the target's own column.
    const glm::dvec3 direction = forward();
    if (direction.z > -0.017) return;

    const glm::dvec3 origin = ortho_ ? target_ - direction * distance_ : eye();
    if (!(origin.z > 0.0)) return;  // the ground is not below the view

    const double depth = -origin.z / direction.z;
    if (!(depth > 0.0)) return;

    focus = origin + direction * depth;
    focus.z = 0.0;

    // The view height at that depth, stretched along the ground by the viewing
    // angle. Near a level view the stretch is capped so the cells keep a
    // readable size instead of collapsing to a couple of lines per screen.
    const double projected = ortho_ ? orthoHeight_ : 2.0 * depth * std::tan(fovY_ * 0.5);
    height = projected / std::max(-direction.z, 0.25);
}

double Camera::halfHeightAtTarget() const
{
    return ortho_ ? orthoHeight_ * 0.5 : distance_ * std::tan(fovY_ * 0.5);
}

double Camera::worldPerPixel() const
{
    return 2.0 * halfHeightAtTarget() / static_cast<double>(std::max(1, height_));
}

double Camera::worldPerPixelAt(const glm::dvec3& world) const
{
    if (ortho_) return worldPerPixel();

    const double depth = glm::dot(world - eye(), forward());
    if (!(depth > 0.0)) return worldPerPixel();
    return 2.0 * depth * std::tan(fovY_ * 0.5) /
           static_cast<double>(std::max(1, height_));
}

double Camera::aspect() const
{
    return static_cast<double>(width_) / static_cast<double>(std::max(1, height_));
}

Ray Camera::rayThrough(const glm::dvec2& cursorPixels) const
{
    const double ndcX = 2.0 * cursorPixels.x / static_cast<double>(width_) - 1.0;
    const double ndcY = 1.0 - 2.0 * cursorPixels.y / static_cast<double>(height_);

    const double halfH = halfHeightAtTarget();
    const double halfW = halfH * aspect();

    Ray ray;
    if (ortho_) {
        ray.origin = target_ - forward() * distance_ + right() * (ndcX * halfW) + up() * (ndcY * halfH);
        ray.dir = forward();
    } else {
        ray.origin = eye();
        const double t = std::tan(fovY_ * 0.5);
        ray.dir = glm::normalize(forward() + right() * (ndcX * t * aspect()) + up() * (ndcY * t));
    }
    return ray;
}

bool Camera::project(const glm::dvec3& world, glm::dvec2& screenPixels) const
{
    // Keep picking and inference in double precision. The render matrices are
    // intentionally float-sized for OpenGL, but using that same path here
    // makes a 1 mm move disappear when the model or camera is far from the
    // origin.
    const glm::dvec3 fromEye = world - eye();
    const double depth = glm::dot(fromEye, forward());
    if (!(depth > 1e-12)) return false;

    double ndcX = 0.0;
    double ndcY = 0.0;
    if (ortho_) {
        const glm::dvec3 fromTarget = world - target_;
        const double halfH = orthoHeight_ * 0.5;
        const double halfW = halfH * aspect();
        if (!(halfW > 0.0) || !(halfH > 0.0)) return false;
        ndcX = glm::dot(fromTarget, right()) / halfW;
        ndcY = glm::dot(fromTarget, up()) / halfH;
    } else {
        const double tangent = std::tan(fovY_ * 0.5);
        if (!(tangent > 0.0)) return false;
        ndcX = glm::dot(fromEye, right()) / (depth * tangent * aspect());
        ndcY = glm::dot(fromEye, up()) / (depth * tangent);
    }
    screenPixels.x = (ndcX * 0.5 + 0.5) * static_cast<double>(width_);
    screenPixels.y = (1.0 - (ndcY * 0.5 + 0.5)) * static_cast<double>(height_);
    return true;
}

glm::dvec3 Camera::viewPlanePoint(const glm::dvec2& cursorPixels) const
{
    const Ray ray = rayThrough(cursorPixels);
    const glm::dvec3 n = forward();
    const double denom = glm::dot(ray.dir, n);
    if (std::abs(denom) < 1e-9) return target_;
    const double t = glm::dot(target_ - ray.origin, n) / denom;
    return ray.origin + ray.dir * t;
}

glm::mat4 Camera::viewMatrix() const
{
    return glm::mat4(glm::lookAt(eye(), target_, glm::dvec3(0.0, 0.0, 1.0)));
}

glm::mat4 Camera::viewMatrixRelative(const glm::dvec3& reference) const
{
    return glm::mat4(glm::lookAt(eye() - reference, target_ - reference,
                                 glm::dvec3(0.0, 0.0, 1.0)));
}

glm::mat4 Camera::projectionMatrix() const
{
    const double a = aspect();

    if (ortho_) {
        const double halfH = orthoHeight_ * 0.5;
        const double halfW = halfH * a;
        // Scale the depth range with the current view. A fixed 200 km range
        // throws away nearly all depth precision in a millimetre close-up,
        // which makes thin faces flicker or appear to vanish.
        const double depthRange = std::max(0.1, std::max(distance_, orthoHeight_) * 20.0);
        return glm::mat4(glm::ortho(-halfW, halfW, -halfH, halfH, -depthRange, depthRange));
    }

    // Depth range is scaled with the view so precision holds at every zoom
    // level. A fixed far plane against a fixed near plane is what makes a
    // zoomed-in view shimmer and z-fight.
    const double nearPlane = std::max(kMinNearPlane, distance_ * 1.0e-4);
    // The near plane is intentionally tiny for thin faces, so keeping only a
    // fixed near/far ratio would make the far plane collapse to a few
    // centimetres at the close-up floor and clip the far side of normal-sized
    // squares. Keep a useful minimum depth range as well.
    const double farPlane =
        std::max({nearPlane * 4.0e4, distance_ * 20.0, kMinPerspectiveFarPlane});
    return glm::mat4(glm::perspective(fovY_, a, nearPlane, farPlane));
}

glm::mat4 Camera::viewProjection() const { return projectionMatrix() * viewMatrix(); }
