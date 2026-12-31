// Camera maths tests. No Qt, no GL, no window: the camera is pure geometry, and
// these are the invariants the mouse interaction depends on.
//
// The two that matter most:
//   * zooming with the cursor anchored keeps the world point under the cursor
//     under the cursor, in both projections;
//   * panning by N pixels moves the view by exactly N pixels.

#include <cmath>
#include <cstdio>

#include <glm/glm.hpp>

#include "model/camera.h"

namespace {

int g_failures = 0;

void checkFailed(const char* what, const char* file, int line)
{
    std::printf("camera_test: FAIL - %s (%s:%d)\n", what, file, line);
    ++g_failures;
}
#define check(condition, what) do { if (!(condition)) checkFailed((what), __FILE__, __LINE__); } while (0)

bool near(double a, double b, double epsilon = 1e-9)
{
    return std::abs(a - b) <= epsilon;
}

/// World point under a screen position: the cursor ray intersected with the
/// plane through the orbit target. Parallel zoom anchors this point; perspective
/// zoom anchors the whole cursor ray.
glm::dvec3 groundPointUnderCursor(const Camera& camera, const glm::dvec2& cursor)
{
    const Ray ray = camera.rayThrough(cursor);
    const glm::dvec3 planeNormal = glm::normalize(camera.target() - camera.eye());
    const double denominator = glm::dot(ray.dir, planeNormal);
    if (std::abs(denominator) < 1e-12) return camera.target();
    const double t = glm::dot(camera.target() - ray.origin, planeNormal) / denominator;
    return ray.origin + ray.dir * t;
}

/// Project a world point to pixels (Qt convention: y grows downwards).
glm::dvec2 projectToPixels(const Camera& camera, const glm::dvec3& world, int width, int height)
{
    const glm::vec4 clip = camera.viewProjection() * glm::vec4(world, 1.0);
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    return {static_cast<double>(ndc.x * 0.5f + 0.5f) * width,
            (1.0 - static_cast<double>(ndc.y * 0.5f + 0.5f)) * height};
}

constexpr int kWidth = 1280;
constexpr int kHeight = 800;

void testDefaults()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    check(near(glm::length(camera.eye() - camera.target()), camera.distance(), 1e-9),
          "eye sits at exactly the orbit distance from the target");
    check(camera.distance() > 1.0, "default view is zoomed out enough to see the ground");
    check(!camera.orthographic(), "default projection is perspective");

    // The centre pixel must look straight at the orbit target.
    const Ray centre = camera.rayThrough({kWidth * 0.5, kHeight * 0.5});
    const glm::dvec3 toTarget = camera.target() - centre.origin;
    const double offAxis = glm::length(glm::cross(glm::normalize(toTarget), centre.dir));
    check(offAxis < 1e-9, "centre ray points at the orbit target");
}

void testOrbitKeepsTheTarget()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    const glm::dvec3 target = camera.target();
    const double distance = camera.distance();

    camera.orbit(120.0, 60.0);
    check(glm::length(camera.target() - target) < 1e-12, "orbit does not move the target");
    check(near(glm::length(camera.eye() - target), distance, 1e-9), "orbit keeps the distance");

    // Orbiting past the poles must not flip or degenerate the basis.
    camera.orbit(0.0, 100000.0);
    const glm::dvec3 forward = glm::normalize(camera.target() - camera.eye());
    check(std::isfinite(forward.x) && std::isfinite(forward.y) && std::isfinite(forward.z),
          "orbit stays finite when dragged past the pole");
    check(std::abs(forward.z) < 0.9999, "orbit clamps just short of the pole");
}

/// Look Around turns the view from the eye instead of around the target: the
/// eye must stay put, the direction must change, and the view height must not.
void testLookAroundTurnsFromTheEye()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    const glm::dvec3 eye = camera.eye();
    const glm::dvec3 target = camera.target();
    const glm::dvec3 forward = glm::normalize(target - eye);
    const double distance = camera.distance();
    const auto yawOf = [](const Camera& subject) {
        const glm::dvec3 direction = subject.eye() - subject.target();
        return std::atan2(direction.y, direction.x);
    };
    const double yawBefore = yawOf(camera);

    camera.lookAround(160.0, -55.0);

    check(glm::length(camera.eye() - eye) < 1e-9, "look around keeps the eye still");
    check(near(camera.distance(), distance, 1e-9),
          "look around keeps the eye-to-target distance");
    check(glm::length(camera.target() - target) > 1e-6, "look around moves the target");
    const glm::dvec3 turned = glm::normalize(camera.target() - camera.eye());
    check(glm::length(glm::cross(forward, turned)) > 1e-6, "look around turns the view");

    constexpr double kTwoPi = 6.28318530717958647693;
    double yawDelta = yawOf(camera) - yawBefore;
    while (yawDelta > 3.14159265358979323846) yawDelta -= kTwoPi;
    while (yawDelta < -3.14159265358979323846) yawDelta += kTwoPi;
    check(near(std::abs(yawDelta),
               160.0 * camera.orbitDegreesPerPixel() * 3.14159265358979323846 / 180.0,
               1e-9),
          "look around turns at the orbit rate");

    // Inverting the orbit also inverts the look-around drag, because it is the
    // same hand movement seen from the other end of the camera.
    Camera inverted;
    inverted.setViewport(kWidth, kHeight);
    inverted.setInvertOrbit(true);
    inverted.lookAround(-160.0, 55.0);
    check(glm::length(inverted.target() - camera.target()) < 1e-9,
          "inverting the orbit reverses look around");
    check(glm::length(inverted.eye() - camera.eye()) < 1e-9,
          "an inverted look around keeps the same eye");

    // Dragging past the pole clamps the pitch, but still turns about the eye.
    const glm::dvec3 fixedEye = camera.eye();
    camera.lookAround(0.0, 100000.0);
    check(glm::length(camera.eye() - fixedEye) < 1e-6,
          "look around past the pole keeps the eye");
    check(std::isfinite(camera.target().x) && std::isfinite(camera.target().y) &&
              std::isfinite(camera.target().z),
          "look around stays finite past the pole");
}

/// Position Camera puts the eye on the picked point and leaves the orbit target
/// where it was, so the view looks back at the same place.
void testPositionCameraStandsOnThePoint()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    const glm::dvec3 target = camera.target();
    const glm::dvec3 point = target + glm::dvec3(2.0, -3.0, 1.0);
    const double expectedDistance = glm::length(point - target);

    check(camera.standAt(point), "the camera stands on a picked point");
    check(glm::length(camera.eye() - point) < 1e-9, "the eye lands exactly on the point");
    check(glm::length(camera.target() - target) < 1e-12, "standing keeps the target fixed");
    check(near(camera.distance(), expectedDistance, 1e-9),
          "standing measures the distance to the target");

    const Ray centre = camera.rayThrough({kWidth * 0.5, kHeight * 0.5});
    const glm::dvec3 toTarget = target - centre.origin;
    check(glm::length(glm::cross(glm::normalize(toTarget), centre.dir)) < 1e-9,
          "standing keeps the target in the centre of the view");

    // A refused placement must leave the camera exactly as it was.
    const glm::dvec3 eye = camera.eye();
    const double distance = camera.distance();
    check(!camera.standAt(target), "the target itself is not somewhere to stand");
    check(!camera.standAt(target + glm::dvec3(0.0, 0.0, 5.0)),
          "straight above the target is refused rather than tilting the eye away");
    check(glm::length(camera.eye() - eye) < 1e-12 && near(camera.distance(), distance, 1e-12),
          "a refused placement does not move the camera");
}

/// Walk carries the eye without touching the orientation: the target must move
/// by the same delta and the eye-to-target distance must stay put.
void testMovingTheEyeKeepsTheDirection()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    const glm::dvec3 forward = glm::normalize(camera.target() - camera.eye());
    const double distance = camera.distance();
    const glm::dvec3 point = camera.eye() + glm::dvec3(1.0, -2.0, 0.5);

    camera.moveEyeTo(point);

    check(glm::length(camera.eye() - point) < 1e-12, "the eye lands on the new standpoint");
    check(near(camera.distance(), distance, 1e-12),
          "moving the eye keeps the eye-to-target distance");
    const glm::dvec3 moved = glm::normalize(camera.target() - camera.eye());
    check(glm::length(glm::cross(forward, moved)) < 1e-12,
          "moving the eye keeps the view direction");
}

void testPanMovesExactlyByPixels()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    const glm::dvec3 world = camera.target();
    const glm::dvec2 before = projectToPixels(camera, world, kWidth, kHeight);

    const double dx = 137.0;
    const double dy = -64.0;
    camera.pan(dx, dy);

    const glm::dvec2 after = projectToPixels(camera, world, kWidth, kHeight);

    // Dragging right moves the world right on screen; dragging down moves it down.
    check(std::abs((after.x - before.x) - dx) <= 1.0,
          "pan moves the view horizontally by the drag distance in pixels");
    check(std::abs((after.y - before.y) - dy) <= 1.0,
          "pan moves the view vertically by the drag distance in pixels");
}

void testPanCanAnchorAtAPointDepth()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    // A point nearer than the orbit target, so ordinary target-depth panning
    // would slide it by a different number of pixels than the drag.
    const glm::dvec3 forward = glm::normalize(camera.target() - camera.eye());
    const glm::dvec3 anchor = camera.eye() + forward * (camera.distance() * 0.4);

    glm::dvec2 before{0.0};
    check(camera.project(anchor, before), "the pan anchor projects");

    const double dx = 91.0;
    const double dy = -47.0;
    camera.pan(dx, dy, &anchor);

    glm::dvec2 after{0.0};
    check(camera.project(anchor, after), "the pan anchor still projects");
    check(std::abs((after.x - before.x) - dx) <= 1e-6,
          "an anchored pan moves the anchor horizontally by the drag distance");
    check(std::abs((after.y - before.y) - dy) <= 1e-6,
          "an anchored pan moves the anchor vertically by the drag distance");

    // A grabbed point follows the pointer even when ordinary panning is sped
    // up or inverted from Preferences.
    Camera tuned;
    tuned.setViewport(kWidth, kHeight);
    tuned.setPanSpeed(0.85);
    tuned.setInvertPan(true);
    const glm::dvec3 tunedForward = glm::normalize(tuned.target() - tuned.eye());
    const glm::dvec3 tunedAnchor =
        tuned.eye() + tunedForward * (tuned.distance() * 0.4);
    glm::dvec2 tunedBefore{0.0};
    check(tuned.project(tunedAnchor, tunedBefore), "the tuned pan anchor projects");
    tuned.pan(dx, dy, &tunedAnchor);
    glm::dvec2 tunedAfter{0.0};
    check(tuned.project(tunedAnchor, tunedAfter), "the tuned pan anchor still projects");
    check(std::abs((tunedAfter.x - tunedBefore.x) - dx) <= 1e-6 &&
              std::abs((tunedAfter.y - tunedBefore.y) - dy) <= 1e-6,
          "an anchored pan ignores pan speed and inversion");
}

void testZoomKeepsTheCursorAnchored(bool orthographic)
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);
    camera.setOrthographic(orthographic);

    const glm::dvec2 cursor{940.0, 260.0};
    const glm::dvec3 anchored = groundPointUnderCursor(camera, cursor);
    const double distanceBefore = camera.distance();

    // A one-unit segment in the view plane, used to measure apparent scale.
    const glm::dvec3 forward = glm::normalize(camera.target() - camera.eye());
    const glm::dvec3 right = glm::normalize(glm::cross(forward, glm::dvec3(0.0, 0.0, 1.0)));
    const glm::dvec3 worldA = camera.target();
    const glm::dvec3 worldB = camera.target() + right;
    const auto apparentSize = [&] {
        return glm::length(projectToPixels(camera, worldB, kWidth, kHeight) -
                           projectToPixels(camera, worldA, kWidth, kHeight));
    };

    const double sizeBefore = apparentSize();
    camera.zoom(3.0, cursor);
    const double sizeAfter = apparentSize();

    check(sizeAfter > sizeBefore * 1.2, "zooming in magnifies the view");
    if (!orthographic)
        check(camera.distance() < distanceBefore, "perspective zoom moves the eye closer");

    const glm::dvec2 pixel = projectToPixels(camera, anchored, kWidth, kHeight);
    check(std::abs(pixel.x - cursor.x) <= 1.0 && std::abs(pixel.y - cursor.y) <= 1.0,
          orthographic ? "ortho zoom keeps the point under the cursor fixed"
                       : "perspective zoom keeps the point under the cursor fixed");
}

void testZoomKeepsNearbyGeometryUnderTheCursor()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    const glm::dvec2 cursor{980.0, 240.0};
    const glm::dvec3 onTargetPlane = groundPointUnderCursor(camera, cursor);
    // A point on the cursor ray but well in front of the target plane, like the
    // face of a box the cursor is actually over.
    const glm::dvec3 nearby = camera.eye() + (onTargetPlane - camera.eye()) * 0.35;

    const glm::dvec2 before = projectToPixels(camera, nearby, kWidth, kHeight);
    camera.zoom(3.0, cursor);
    const glm::dvec2 after = projectToPixels(camera, nearby, kWidth, kHeight);

    check(std::abs(after.x - cursor.x) <= 1.0 && std::abs(after.y - cursor.y) <= 1.0,
          "perspective zoom keeps a point in front of the target plane under the cursor");
    check(std::abs(before.x - after.x) <= 1.0 && std::abs(before.y - after.y) <= 1.0,
          "zooming does not slide nearby geometry across the screen");
}

void testZoomReachesFineDetail()
{
    const glm::dvec2 cursor{kWidth * 0.5, kHeight * 0.5};

    // The floor deliberately keeps a few millimetres visible. That is still
    // more than enough scale for 1 mm edits, while keeping picking and depth
    // precision usable instead of allowing an unstable extreme close-up.
    Camera perspective;
    perspective.setViewport(kWidth, kHeight);
    for (int i = 0; i < 300; ++i) perspective.zoom(1.0, cursor);
    check(perspective.viewHeight() >= 0.004 && perspective.viewHeight() <= 0.006,
          "perspective zoom stops at a usable millimetre-scale view height");

    Camera parallel;
    parallel.setViewport(kWidth, kHeight);
    parallel.setOrthographic(true);
    for (int i = 0; i < 300; ++i) parallel.zoom(1.0, cursor);
    check(near(parallel.viewHeight(), 0.005, 1e-12),
          "parallel zoom stops at a five-millimetre view height");
}

void testZoomPivotsOnTheSurfaceUnderTheCursor()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    const glm::dvec2 cursor{900.0, 300.0};
    const Ray ray = camera.rayThrough(cursor);
    // A face 0.8 m in front of the eye, well nearer than the orbit target.
    const glm::dvec3 surface = ray.origin + ray.dir * 0.8;

    for (int i = 0; i < 200; ++i) camera.zoom(1.0, cursor, &surface);

    const glm::dvec2 pixel = projectToPixels(camera, surface, kWidth, kHeight);
    check(std::abs(pixel.x - cursor.x) <= 1.0 && std::abs(pixel.y - cursor.y) <= 1.0,
          "zoom keeps the surface point under the cursor");

    // The eye must stay on the near side of the face: it dollies toward the
    // surface but never reaches or passes it.
    const glm::dvec3 toSurface = surface - camera.eye();
    const glm::dvec3 forward = glm::normalize(camera.target() - camera.eye());
    check(glm::dot(toSurface, forward) > 0.0,
          "the camera never passes through the surface under the cursor");
    check(glm::length(toSurface) > 1e-4, "the camera keeps a standoff from the surface");
}

void testZoomDoesNotDiscardAVeryCloseSurfaceAnchor()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);
    camera.setDistance(0.1);

    const glm::dvec3 forward = glm::normalize(camera.target() - camera.eye());
    const glm::dvec3 surface = camera.eye() + forward * 0.00011;
    for (int i = 0; i < 2; ++i) camera.zoom(1.0, {kWidth * 0.5, kHeight * 0.5}, &surface);

    const glm::dvec3 toSurface = surface - camera.eye();
    check(glm::dot(toSurface, forward) > 0.0,
          "a very close surface anchor stays in front of the camera");
}

/// A close-up on a near surface pulls the target to the zoom floor. Moving the
/// cursor to something further away and rolling the wheel must still dolly
/// toward it: the notch is measured on the anchor's depth, not the target's.
void testZoomReachesPastACloseFloorTarget()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    // Something close under the cursor, like the ground just in front of the
    // model, takes the target to the floor.
    const glm::dvec2 nearCursor{kWidth * 0.5, kHeight - 60.0};
    const Ray nearRay = camera.rayThrough(nearCursor);
    const glm::dvec3 nearSurface = nearRay.origin + nearRay.dir * 0.05;
    for (int i = 0; i < 100; ++i) camera.zoom(1.0, nearCursor, &nearSurface);
    check(near(camera.distance(), 0.008, 1e-12),
          "a close surface takes the target to the zoom floor");

    // Now the cursor is on a face 0.3 m away. One notch has to move the eye.
    const glm::dvec2 farCursor{kWidth * 0.5 + 120.0, kHeight * 0.5};
    const Ray farRay = camera.rayThrough(farCursor);
    const glm::dvec3 farSurface = farRay.origin + farRay.dir * 0.3;
    const glm::dvec3 eyeBefore = camera.eye();
    camera.zoom(1.0, farCursor, &farSurface);
    check(glm::length(camera.eye() - eyeBefore) > 0.01,
          "the wheel still dollies toward a surface beyond a close floor target");

    // Rolling on reaches the surface itself: the floor is the standoff from the
    // face being zoomed, not a distance measured to the old target.
    for (int i = 0; i < 200; ++i) camera.zoom(1.0, farCursor, &farSurface);
    check(glm::length(farSurface - camera.eye()) < 0.02,
          "the surface under the cursor can be reached from a close floor target");
    const double surfaceDepth = glm::dot(farSurface - camera.eye(),
                                         glm::normalize(camera.target() - camera.eye()));
    check(surfaceDepth > 0.0 && surfaceDepth < 0.02,
          "the zoom floor is the standoff from the anchored surface");
    check(near(camera.distance(), surfaceDepth, 1e-9),
          "the target sits at the anchored surface's depth");
    const glm::dvec2 pixel = projectToPixels(camera, farSurface, kWidth, kHeight);
    check(std::abs(pixel.x - farCursor.x) <= 1.0 && std::abs(pixel.y - farCursor.y) <= 1.0,
          "the far surface stays under the cursor through the floor");
}

void testZoomRepeatsAndRespectsLimits()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    const glm::dvec2 cursor{300.0, 500.0};
    const glm::dvec3 anchored = groundPointUnderCursor(camera, cursor);

    // A long wheel roll must stay anchored, not drift.
    for (int i = 0; i < 40; ++i) camera.zoom(1.0, cursor);

    const glm::dvec2 pixel = projectToPixels(camera, anchored, kWidth, kHeight);
    check(std::abs(pixel.x - cursor.x) <= 2.0 && std::abs(pixel.y - cursor.y) <= 2.0,
          "repeated zoom does not drift away from the cursor");

    // Rolling past the clamp must not produce nonsense.
    for (int i = 0; i < 100; ++i) camera.zoom(1.0, cursor);
    check(camera.distance() >= 0.008 && std::isfinite(camera.distance()),
          "zoom clamps to the safe perspective distance floor");

    for (int i = 0; i < 400; ++i) camera.zoom(-1.0, cursor);
    check(std::isfinite(camera.distance()), "zooming out stays finite");
}

void testProjectionSwitchKeepsTheCentre()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    const glm::dvec2 perspective = projectToPixels(camera, camera.target(), kWidth, kHeight);
    camera.setOrthographic(true);
    const glm::dvec2 orthographic = projectToPixels(camera, camera.target(), kWidth, kHeight);

    check(std::abs(perspective.x - orthographic.x) <= 0.5 &&
              std::abs(perspective.y - orthographic.y) <= 0.5,
          "switching projection keeps the view centred on the target");
}

void testFinePerspectiveProjectionKeepsMillimetresDistinct()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);
    camera.setTarget({1000000.0, -1000000.0, 1000000.0});
    camera.setDistance(0.01);

    const glm::dvec3 forward = glm::normalize(camera.target() - camera.eye());
    const glm::dvec3 right = glm::normalize(glm::cross(forward, glm::dvec3(0.0, 0.0, 1.0)));
    const glm::dvec3 a = camera.target() + right * 0.001;
    const glm::dvec3 b = camera.target() + right * 0.002;
    const glm::dvec3 c = camera.target() + right * 0.003;
    glm::dvec2 screenA;
    glm::dvec2 screenB;
    glm::dvec2 screenC;

    check(camera.project(a, screenA) && camera.project(b, screenB) && camera.project(c, screenC),
          "fine-scale perspective points project in front of the camera");
    const double first = screenB.x - screenA.x;
    const double second = screenC.x - screenB.x;
    check(first > 0.0 && second > 0.0,
          "one-millimetre perspective moves remain visible at large coordinates");
    check(std::abs(first - second) < 1e-6,
          "equal millimetre moves keep equal perspective spacing");
}

void testClosePerspectiveKeepsOrdinaryGeometryInRange()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);
    camera.setDistance(0.008);

    // The close-up near plane is small enough for thin faces, but the far
    // plane must still contain a normal-sized square or cube.
    const glm::dvec3 forward = glm::normalize(camera.target() - camera.eye());
    const glm::dvec3 point = camera.eye() + forward * 1.0;
    const glm::vec4 clip = camera.viewProjection() * glm::vec4(point, 1.0);
    check(clip.w > 0.0f && clip.z > -clip.w && clip.z < clip.w,
          "close perspective keeps one metre of ordinary geometry in depth range");
}

void testFocusKeepsTheViewDirection()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    const glm::dvec3 direction = glm::normalize(camera.eye() - camera.target());
    const glm::dvec3 centre{1.0, -2.0, 0.5};
    const double radius = 0.05;
    camera.focus(centre, radius);

    check(glm::length(camera.target() - centre) < 1e-12, "focus centres on the requested point");
    check(glm::length(glm::normalize(camera.eye() - camera.target()) - direction) < 1e-12,
          "focus keeps the orbit direction");
    check(near(camera.viewHeight(), radius * 2.6, 1e-9),
          "focus fits the requested radius on screen");

    // A small face must be able to fill the view; frame()'s half-metre minimum
    // radius would have left it a speck.
    camera.setOrthographic(true);
    camera.focus(centre, 0.001);
    check(near(camera.viewHeight(), 0.005, 1e-12),
          "focus keeps a millimetre-sized face inside the safe close-up floor");
}

void testFrameFitsTheRadius()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    const glm::dvec3 centre{12.0, -4.0, 3.0};
    const double radius = 25.0;
    camera.frame(centre, radius);

    check(glm::length(camera.target() - centre) < 1e-12, "frame moves the target to the centre");

    // A point on the sphere edge must land inside the frame.
    const glm::dvec2 top = projectToPixels(camera, centre + glm::dvec3(0.0, 0.0, radius), kWidth,
                                           kHeight);
    check(top.y > 0.0 && top.y < kHeight, "frame keeps the bounding sphere on screen");
}

/// The Preferences speeds are real rates, not decoration: each one scales the
/// mouse behaviour the user feels.
void testCameraSpeedsScaleTheDrag()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);
    check(near(camera.orbitDegreesPerPixel(), Camera::kDefaultOrbitDegreesPerPixel, 1e-12),
          "orbit starts at its default rate");
    check(near(camera.panSpeed(), Camera::kDefaultPanSpeed, 1e-12), "pan starts at 1x");
    check(near(camera.zoomSpeed(), Camera::kDefaultZoomSpeed, 1e-12), "zoom starts at 1x");

    // Yaw, not the angle between eye directions: orbiting at a pitch shortens
    // the apparent turn, while the yaw change is exactly the orbit rate.
    const auto yawOf = [](const Camera& subject) {
        const glm::dvec3 direction = subject.eye() - subject.target();
        return std::atan2(direction.y, direction.x);
    };
    const auto turn = [&](const Camera& start, double pixels) {
        Camera turned = start;
        const double before = yawOf(turned);
        turned.orbit(pixels, 0.0);
        constexpr double kTwoPi = 6.28318530717958647693;
        double delta = yawOf(turned) - before;
        while (delta > 3.14159265358979323846) delta -= kTwoPi;
        while (delta < -3.14159265358979323846) delta += kTwoPi;
        return std::abs(delta);
    };
    const double full = turn(camera, 100.0);
    Camera half = camera;
    half.setOrbitDegreesPerPixel(camera.orbitDegreesPerPixel() * 0.5);
    check(near(turn(half, 100.0), full * 0.5, 1e-9), "half the orbit speed turns half as far");
    check(near(full, 100.0 * Camera::kDefaultOrbitDegreesPerPixel * 3.14159265358979323846 / 180.0,
               1e-9),
          "orbit turns the configured number of degrees per pixel");

    const auto panDistance = [](Camera start, double speed) {
        start.setPanSpeed(speed);
        const glm::dvec3 from = start.target();
        start.pan(100.0, 0.0);
        return glm::length(start.target() - from);
    };
    check(near(panDistance(camera, 0.5), panDistance(camera, 1.0) * 0.5, 1e-12),
          "half the pan speed slides half as far");

    const auto zoomFactor = [](Camera start, double speed) {
        start.setZoomSpeed(speed);
        const double before = start.distance();
        start.zoom(1.0, glm::dvec2(kWidth * 0.5, kHeight * 0.5));
        return start.distance() / before;
    };
    const double once = zoomFactor(camera, 1.0);
    const double twice = zoomFactor(camera, 2.0);
    check(near(twice, once * once, 1e-12), "double the zoom speed squares the notch factor");
}

/// The grid is built around the ground under the view, so zooming into geometry
/// above the ground must not leave the visible ground outside its patch.
void testGroundFrameFollowsTheGround()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);

    glm::dvec3 focus(0.0);
    double height = 0.0;
    camera.groundFrame(focus, height);
    check(near(focus.z, 0.0), "the grid focus lies on the ground");
    check(near(focus.x, camera.target().x) && near(focus.y, camera.target().y),
          "with the target on the ground the focus is its column");
    const double pitch = std::asin((camera.eye().z - camera.target().z) /
                                   glm::length(camera.eye() - camera.target()));
    check(near(height, camera.viewHeight() / std::sin(pitch), 1e-9),
          "the grid height is the view height stretched along the ground");

    // A target 2 m up: the ground the view shows is metres from that column.
    camera.setTarget({0.0, 0.0, 2.0});
    camera.setDistance(0.1);
    camera.groundFrame(focus, height);
    check(near(focus.z, 0.0), "elevated: the focus is still on the ground");
    check(glm::length(glm::dvec3(focus.x, focus.y, 0.0)) > 1.0,
          "elevated: the focus follows the view down to the ground");
    check(height > 4.0 * camera.viewHeight(),
          "elevated: the grid height grows with the ground distance");

    // Parallel projection measures the same way.
    Camera parallel;
    parallel.setViewport(kWidth, kHeight);
    parallel.setOrthographic(true);
    parallel.setTarget({0.0, 0.0, 2.0});
    parallel.groundFrame(focus, height);
    const double parallelPitch = std::asin((parallel.eye().z - parallel.target().z) /
                                           glm::length(parallel.eye() - parallel.target()));
    check(near(height, parallel.viewHeight() / std::sin(parallelPitch), 1e-9),
          "parallel: the grid height is stretched the same way");
    check(glm::length(glm::dvec3(focus.x, focus.y, 0.0)) > 1.0,
          "parallel: the focus reaches the ground under the view");

    // A level view has no ground ahead to centre on.
    Camera level;
    level.setViewport(kWidth, kHeight);
    const double levelPitch = std::asin((level.eye().z - level.target().z) /
                                        glm::length(level.eye() - level.target()));
    level.orbit(0.0, -levelPitch / (level.orbitDegreesPerPixel() * 3.14159265358979 / 180.0));
    level.groundFrame(focus, height);
    check(near(focus.x, level.target().x) && near(focus.y, level.target().y),
          "a level view keeps the target's column");
    check(near(height, level.viewHeight()), "a level view keeps the view height");
}

void testInvertedGesturesReverseTheirDirection()
{
    // An inverted gesture is exactly the same gesture with the other sign, so
    // it must land the camera where the un-inverted drag in the other direction
    // would have. Speed is untouched.
    Camera normalOrbit;
    normalOrbit.setViewport(kWidth, kHeight);
    normalOrbit.orbit(-120.0, -45.0);

    Camera invertedOrbit;
    invertedOrbit.setViewport(kWidth, kHeight);
    invertedOrbit.setInvertOrbit(true);
    invertedOrbit.orbit(120.0, 45.0);
    check(glm::length(invertedOrbit.eye() - normalOrbit.eye()) < 1e-9,
          "inverting orbit reverses the turn");
    check(invertedOrbit.invertOrbit() && !invertedOrbit.invertPan() &&
              !invertedOrbit.invertZoom(),
          "the inversion switches are independent and off unless set");

    Camera normalPan;
    normalPan.setViewport(kWidth, kHeight);
    normalPan.pan(-90.0, 40.0);

    Camera invertedPan;
    invertedPan.setViewport(kWidth, kHeight);
    invertedPan.setInvertPan(true);
    invertedPan.pan(90.0, -40.0);
    check(glm::length(invertedPan.target() - normalPan.target()) < 1e-9,
          "inverting pan slides the view the other way");

    const glm::dvec2 cursor{kWidth * 0.5, kHeight * 0.5};
    Camera normalZoom;
    normalZoom.setViewport(kWidth, kHeight);
    normalZoom.zoom(-2.0, cursor);

    Camera invertedZoom;
    invertedZoom.setViewport(kWidth, kHeight);
    invertedZoom.setInvertZoom(true);
    invertedZoom.zoom(2.0, cursor);
    check(near(invertedZoom.distance(), normalZoom.distance(), 1e-9),
          "inverting zoom turns a notch in into a notch out");
}

void testViewSnapshotRestoresTheCamera()
{
    Camera camera;
    camera.setViewport(kWidth, kHeight);
    camera.setTarget({1.5, -2.25, 0.75});
    camera.setDistance(4.2);
    camera.orbit(120.0, -35.0);
    camera.setOrthographic(true);
    camera.zoom(-2.0, {kWidth * 0.5, kHeight * 0.5});

    const CameraView saved = camera.view();

    Camera restored;
    restored.setViewport(kWidth, kHeight);
    check(restored.setView(saved), "a saved view restores on another camera");
    check(glm::length(restored.target() - camera.target()) < 1e-9,
          "the restored camera looks at the same target");
    check(near(restored.distance(), camera.distance(), 1e-9),
          "the restored camera stands at the same distance");
    check(restored.orthographic() == camera.orthographic(),
          "the restored camera keeps its projection");
    const glm::mat4 before = camera.viewProjection();
    const glm::mat4 after = restored.viewProjection();
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            check(near(before[column][row], after[column][row], 1e-9),
                  "the restored camera projects the scene identically");
        }
    }

    // A non-finite view is refused and leaves the camera as it was.
    CameraView broken = saved;
    broken.distance = std::nan("1");
    check(!restored.setView(broken), "a non-finite view is refused");
    check(near(restored.distance(), camera.distance(), 1e-9),
          "a refused view leaves the camera untouched");

    // Out-of-range angles are clamped into the turntable's own limits.
    CameraView extreme = saved;
    extreme.yaw = 30.0;
    extreme.pitch = 10.0;
    check(restored.setView(extreme), "an out-of-range view restores with clamped angles");
    const double maxPitch = 89.0 * 3.14159265358979323846 / 180.0;
    check(near(restored.view().pitch, maxPitch, 1e-9),
          "the clamped pitch stops at the turntable limit");
    check(std::abs(restored.view().yaw) <= 3.14159265358979323846 + 1e-9,
          "the wrapped yaw stays within one turn");
}

}  // namespace

int main()
{
    testInvertedGesturesReverseTheirDirection();
    testViewSnapshotRestoresTheCamera();
    testDefaults();
    testCameraSpeedsScaleTheDrag();
    testOrbitKeepsTheTarget();
    testLookAroundTurnsFromTheEye();
    testPositionCameraStandsOnThePoint();
    testMovingTheEyeKeepsTheDirection();
    testPanMovesExactlyByPixels();
    testPanCanAnchorAtAPointDepth();
    testZoomKeepsTheCursorAnchored(false);
    testZoomKeepsTheCursorAnchored(true);
    testZoomKeepsNearbyGeometryUnderTheCursor();
    testZoomReachesFineDetail();
    testZoomPivotsOnTheSurfaceUnderTheCursor();
    testZoomDoesNotDiscardAVeryCloseSurfaceAnchor();
    testZoomReachesPastACloseFloorTarget();
    testZoomRepeatsAndRespectsLimits();
    testProjectionSwitchKeepsTheCentre();
    testFinePerspectiveProjectionKeepsMillimetresDistinct();
    testClosePerspectiveKeepsOrdinaryGeometryInRange();
    testFocusKeepsTheViewDirection();
    testFrameFitsTheRadius();
    testGroundFrameFollowsTheGround();

    if (g_failures == 0) {
    std::printf("camera_test: PASS\n");
        return 0;
    }
    std::printf("camera_test: %d failure(s)\n", g_failures);
    return 1;
}
