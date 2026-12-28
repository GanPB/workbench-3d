#pragma once

#include <glm/glm.hpp>

/// A ray in world space, used later for picking and inference.
struct Ray {
    glm::dvec3 origin{0.0};
    glm::dvec3 dir{0.0, 1.0, 0.0};
};

/// A saved turntable view: the complete camera state a scene restores. Angles
/// are radians and lengths metres, matching the camera's internals.
struct CameraView {
    glm::dvec3 target{0.0};
    double distance = 2.4;
    double yaw = -0.7853981633974483;    // -45 degrees
    double pitch = 0.5235987755982988;   // +30 degrees
    double orthoHeight = 1.5;
    bool orthographic = false;
};

/// Turntable camera with a pivot (orbit target), Z-up world, matching the
/// SketchUp convention. All math is double precision; matrices are cast to
/// float only when handed to the GPU.
class Camera {
public:
    Camera();

    void setViewport(int width, int height);

    /// Mouse feel, set from Preferences. Orbit is degrees of rotation per pixel
    /// of drag; pan and zoom are multipliers on the natural 1:1 behaviour.
    static constexpr double kDefaultOrbitDegreesPerPixel = 0.23;
    static constexpr double kDefaultPanSpeed = 1.0;
    static constexpr double kDefaultZoomSpeed = 1.0;

    static constexpr double kDegreesPerRadian = 57.2957795130823208768;

    void setOrbitDegreesPerPixel(double degrees);
    double orbitDegreesPerPixel() const { return orbitRadiansPerPixel_ * kDegreesPerRadian; }
    void setPanSpeed(double speed);
    double panSpeed() const { return panSpeed_; }
    void setZoomSpeed(double speed);
    double zoomSpeed() const { return zoomSpeed_; }

    /// Reverse the direction of a gesture without changing its speed. All three
    /// are off by default, so the view keeps the sense it has always had.
    void setInvertOrbit(bool on) { invertOrbit_ = on; }
    bool invertOrbit() const { return invertOrbit_; }
    void setInvertPan(bool on) { invertPan_ = on; }
    bool invertPan() const { return invertPan_; }
    void setInvertZoom(bool on) { invertZoom_ = on; }
    bool invertZoom() const { return invertZoom_; }

    void setOrthographic(bool on);
    bool orthographic() const { return ortho_; }

    /// Counter bumped by every change of view state. Picking and inference
    /// keep their vertex projection while this stays the same, so a hover
    /// that does not move the camera skips reprojecting the mesh.
    unsigned long long revision() const { return revision_; }

    /// Snapshot of the camera state for a saved scene, and the inverse that
    /// restores it. `setView` refuses non-finite values and clamps the angles,
    /// distance and height into the same range the mouse interactions use,
    /// leaving the camera untouched when the view is unusable.
    CameraView view() const;
    bool setView(const CameraView& view);

    /// Rotate about the target. Deltas are in pixels.
    void orbit(double dxPixels, double dyPixels);
    /// Turn the view in place: the eye stays where it is and the view
    /// direction rotates, so the target slides along the orbit sphere around
    /// the eye. Deltas are in pixels, at the orbit rate and with its inversion.
    void lookAround(double dxPixels, double dyPixels);
    /// Stand the camera at `point`, still looking at the current target.
    /// Returns false and leaves the camera untouched when the point is too
    /// close to the target or almost straight above or below it, where the
    /// turntable could not keep the eye on the point.
    bool standAt(const glm::dvec3& point);
    /// Slide the target in the view plane. Deltas are in pixels. When
    /// `anchor` is given it is a grabbed point: the pan scale is taken at that
    /// point's depth and follows the drag one pixel to one pixel, independent
    /// of the pan speed and inversion preferences, so a camera pan during a
    /// live drag keeps the grabbed preview under the pointer.
    void pan(double dxPixels, double dyPixels,
             const glm::dvec3* anchor = nullptr);
    /// Zoom by `steps` wheel notches while keeping the world point under
    /// `cursorPixels` stationary on screen. When `surfaceAnchor` is given it is
    /// the geometry point the cursor is over, and the zoom dollies toward that
    /// point, stopping before the camera reaches it so the view never passes
    /// through the object being zoomed. Without it the point on the view plane
    /// through the target is used.
    void zoom(double steps, const glm::dvec2& cursorPixels,
              const glm::dvec3* surfaceAnchor = nullptr);

    void reset();
    /// Point the camera at `center` so a sphere of `radius` comfortably fits.
    void frame(const glm::dvec3& center, double radius);
    /// Centre the view on `center` while keeping the current orbit direction.
    /// Unlike frame(), there is no half-metre minimum radius, so a small face
    /// can fill the view when it is double-clicked. The camera's close-up
    /// safety floor still applies.
    void focus(const glm::dvec3& center, double radius);

    glm::dvec3 eye() const;
    glm::dvec3 target() const { return target_; }
    double distance() const { return distance_; }

    void setTarget(const glm::dvec3& target)
    {
        target_ = target;
        ++revision_;
    }
    void setDistance(double distance);
    /// Move the eye to `point` without changing the view direction or the
    /// distance to the target. Walk uses this to follow the ground under it.
    void moveEyeTo(const glm::dvec3& point);

    glm::mat4 viewMatrix() const;
    glm::mat4 projectionMatrix() const;
    glm::mat4 viewProjection() const;

    /// View and view-projection matrices with `reference` treated as the
    /// origin. Vertex data packed relative to the same point keeps the GPU's
    /// f32 maths exact when the model sits far from the world origin; a millimetre
    /// edge 5 km out is otherwise lost to the float mantissa.
    glm::mat4 viewMatrixRelative(const glm::dvec3& reference) const;
    glm::mat4 viewProjectionRelative(const glm::dvec3& reference) const
    {
        return projectionMatrix() * viewMatrixRelative(reference);
    }

    Ray rayThrough(const glm::dvec2& cursorPixels) const;

    /// Projects a world point to pixel coordinates (origin top-left). Returns
    /// false when the point is behind a perspective camera.
    bool project(const glm::dvec3& world, glm::dvec2& screenPixels) const;

    /// World size of one pixel at the target depth. Used to size screen-
    /// constant decoration such as snap markers.
    double worldPerPixel() const;
    /// World size of one pixel at a specific point. Perspective overlays use
    /// this so markers remain screen-sized even when the point is not at the
    /// orbit target depth.
    double worldPerPixelAt(const glm::dvec3& world) const;

    /// Visible world height at the target. Markers and guides size themselves
    /// from this.
    double viewHeight() const { return 2.0 * halfHeightAtTarget(); }

    /// The ground (z = 0) point under the centre of the view, and the height of
    /// the view projected onto the ground there. The grid uses both: centring
    /// its patch on the target's XY and sizing it from the view height at the
    /// target made the ground fall outside the patch once the view was zoomed
    /// into geometry above the ground (a box top), so the grid vanished from
    /// most of the screen. Falls back to the target and the unprojected view
    /// height when the view does not meet the ground ahead.
    void groundFrame(glm::dvec3& focus, double& height) const;

    glm::dvec2 viewportSize() const
    {
        return {static_cast<double>(width_), static_cast<double>(height_)};
    }

private:
    glm::dvec3 offsetDirection() const;  // unit vector from target to eye
    glm::dvec3 forward() const;
    glm::dvec3 right() const;
    glm::dvec3 up() const;
    /// Recomputes the orbit basis once per yaw/pitch change. Picking projects
    /// every vertex and edge, so recomputing sin/cos per point dominated a
    /// hover on a large model.
    void updateBasis() const;
    /// Intersection of the cursor ray with the plane through the target,
    /// perpendicular to the view direction.
    glm::dvec3 viewPlanePoint(const glm::dvec2& cursorPixels) const;
    double halfHeightAtTarget() const;
    double aspect() const;

    glm::dvec3 target_{0.0};
    // Millimetre-scale default: the visible height starts at 1.5 m (1500 mm),
    // which is where millimetre sketching happens. Everything is metres.
    double distance_ = 2.4;
    double yaw_ = -0.7853981633974483;    // -45 degrees
    double pitch_ = 0.5235987755982988;   // +30 degrees
    double fovY_ = 0.6108652381980153;    // 35 degrees
    double orthoHeight_ = 1.5;            // metres visible vertically
    bool ortho_ = false;
    int width_ = 1;
    int height_ = 1;

    double orbitRadiansPerPixel_ = kDefaultOrbitDegreesPerPixel / kDegreesPerRadian;
    double panSpeed_ = kDefaultPanSpeed;
    double zoomSpeed_ = kDefaultZoomSpeed;
    bool invertOrbit_ = false;
    bool invertPan_ = false;
    bool invertZoom_ = false;

    void touch() { ++revision_; }
    unsigned long long revision_ = 0;

    mutable bool basisValid_ = false;
    mutable glm::dvec3 basisOffset_{0.0};
    mutable glm::dvec3 basisRight_{1.0, 0.0, 0.0};
    mutable glm::dvec3 basisUp_{0.0, 0.0, 1.0};
};
