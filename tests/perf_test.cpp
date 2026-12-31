// A loose performance guard for the two costs that used to follow the whole
// document instead of the screen: adding a face (which searches the faces for
// a coplanar container) and picking one (which now uses the mesh's face BVH),
// plus the per-command undo delta on a larger model and the cost of many linked
// component placements (build, render, pick, edit and undo).
//
// The ceilings are several times the measured Debug figures on purpose. The
// point is to notice a return to scanning the whole model per call, not to
// police a few percent on a loaded CI runner. The measured value is printed for
// every check, so a trend is visible in the log even when it passes.
//
// A sanitizer build runs this same code several times slower, so its timings
// say nothing about the model and the ceilings are not applied there; the
// measured values are still printed, and the correctness checks still run.

#include <chrono>
#include <cstdio>
#include <vector>

#include "infer/infer.h"
#include "kernel/mesh.h"
#include "model/document.h"
#include "model/document_render.h"
#include "model/camera.h"
#include "tools/tools.h"

namespace {

using Clock = std::chrono::steady_clock;

double milliseconds(Clock::time_point from, Clock::time_point to)
{
    return std::chrono::duration<double, std::milli>(to - from).count();
}

int g_failures = 0;

// True in the ASan/UBSan job, where every timing is inflated by instrumentation.
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
#define WB_INSTRUMENTED 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_UNDEFINED__)
#define WB_INSTRUMENTED 1
#endif

void checkTime(const char* what, double measured, double ceiling)
{
    std::printf("perf_test: %-34s %8.1f ms (ceiling %.0f ms)\n", what, measured, ceiling);
#ifdef WB_INSTRUMENTED
    (void)what;
    (void)measured;
    (void)ceiling;
    return;
#else
    if (!(measured < ceiling)) {
        std::printf("perf_test: FAIL - %s took %.1f ms, over %.0f ms\n", what, measured, ceiling);
        ++g_failures;
    }
#endif
}

void checkFailed(const char* what, const char* file, int line)
{
    std::printf("perf_test: FAIL - %s (%s:%d)\n", what, file, line);
    ++g_failures;
}
#define check(condition, what) do { if (!(condition)) checkFailed((what), __FILE__, __LINE__); } while (0)

}  // namespace

int main()
{
#ifdef WB_INSTRUMENTED
    std::printf("perf_test: note - instrumented build, timings are reported but not "
                "checked against the ceilings\n");
#endif

    // 600 coplanar quads drawn one at a time. Every add searches the faces
    // already there for one that contains or overlaps it, which is the path
    // that was thought to be quadratic in the number of faces.
    double documentAddMs = 0.0;
    {
        wb::Document document;
        const auto start = Clock::now();
        int added = 0;
        for (int row = 0; row < 20; ++row) {
            for (int column = 0; column < 30; ++column) {
                const double x = column * 0.05;
                const double y = row * 0.05;
                if (document.addFace({{x, y, 0.0},
                                      {x + 0.04, y, 0.0},
                                      {x + 0.04, y + 0.04, 0.0},
                                      {x, y + 0.04, 0.0}}))
                    ++added;
            }
        }
        const double elapsed = milliseconds(start, Clock::now());
        documentAddMs = elapsed;
        check(added == 600, "all 600 quads were added");
        check(document.mesh().faceCount() == 600, "the document holds 600 faces");
        checkTime("600 faces added one at a time", elapsed, 1200.0);
    }

    // The same quads welded straight into a mesh, with no document behind it.
    // The gap between this and the run above is the document's per-edit work
    // around the mesh (the coplanar overlap search and entity reconciliation),
    // not the mesh construction itself. Undo is a per-command delta, so it no
    // longer copies the whole model on every edit.
    {
        wb::Mesh mesh;
        const auto start = Clock::now();
        for (int row = 0; row < 20; ++row) {
            for (int column = 0; column < 30; ++column) {
                const double x = column * 0.05;
                const double y = row * 0.05;
                mesh.addFaceWelded({{x, y, 0.0},
                                    {x + 0.04, y, 0.0},
                                    {x + 0.04, y + 0.04, 0.0},
                                    {x, y + 0.04, 0.0}});
            }
        }
        const double elapsed = milliseconds(start, Clock::now());
        check(mesh.faceCount() == 600, "the bare mesh holds 600 faces");
        checkTime("600 quads welded, no document", elapsed, 500.0);
    std::printf("perf_test: note - the document run spends %.0f%% of its time beyond the "
                    "bare mesh (overlap search and edit bookkeeping)\n",
                    documentAddMs > 0.0 ? 100.0 * (1.0 - elapsed / documentAddMs) : 0.0);
    }

    // Picking: 4,000 quads, one screen point, 200 picks. The quads use their
    // own corners so the mesh stays a set of separate faces rather than one
    // welded surface; the face BVH keeps the picks off a full-mesh scan.
    {
        wb::Mesh mesh;
        for (int row = 0; row < 50; ++row) {
            for (int column = 0; column < 80; ++column) {
                const double x = column * 0.1;
                const double y = row * 0.1;
                const int a = mesh.addVertex({x, y, 0.0});
                const int b = mesh.addVertex({x + 0.1, y, 0.0});
                const int c = mesh.addVertex({x + 0.1, y + 0.1, 0.0});
                const int d = mesh.addVertex({x, y + 0.1, 0.0});
                mesh.addFace({a, b, c, d});
            }
        }
        check(mesh.faceCount() == 4000, "the picking grid has 4000 faces");

        Camera camera;
        camera.setViewport(1280, 800);
        camera.frame(glm::dvec3(4.0, 2.5, 0.0), 6.0);

        glm::dvec2 screen(0.0);
        check(camera.project(glm::dvec3(4.0, 2.5, 0.0), screen), "the grid centre projects");

        const auto start = Clock::now();
        int hits = 0;
        for (int i = 0; i < 200; ++i)
            if (wb::pickFace(mesh, camera, screen) >= 0) ++hits;
        const double elapsed = milliseconds(start, Clock::now());
        check(hits == 200, "every pick found the face under the centre");
        checkTime("200 picks over 4000 faces", elapsed, 1000.0);
    }

    // A model the size a sketch reaches after an afternoon: a wall of quads.
    // Undo is a per-command delta and picking uses the face BVH; these costs
    // used to follow the whole document rather than the edit. The ceilings are
    // loose and the numbers are printed, so a regression shows in the log
    // before it is felt.
    {
        wb::Document document;
        constexpr int kRows = 30;
        constexpr int kColumns = 34;
        constexpr int kFaces = kRows * kColumns;

        const auto buildStart = Clock::now();
        for (int row = 0; row < kRows; ++row) {
            for (int column = 0; column < kColumns; ++column) {
                const double x = column * 0.05;
                const double y = row * 0.05;
                document.addFace({{x, y, 0.0},
                                  {x + 0.04, y, 0.0},
                                  {x + 0.04, y + 0.04, 0.0},
                                  {x, y + 0.04, 0.0}});
            }
        }
        const double built = milliseconds(buildStart, Clock::now());
        check(document.mesh().faceCount() == kFaces, "the large model holds its faces");
        checkTime("1020 faces built one at a time", built, 2500.0);

        const auto addStart = Clock::now();
        const bool added = document.addFace({wb::Vec3(0.0, 0.0, 0.02), wb::Vec3(0.04, 0.0, 0.02),
                                            wb::Vec3(0.04, 0.04, 0.02),
                                            wb::Vec3(0.0, 0.04, 0.02)});
        check(added, "a face can still be added to the large model");
        checkTime("one face added to 1020", milliseconds(addStart, Clock::now()), 50.0);

        Camera camera;
        camera.setViewport(1280, 800);
        camera.frame(glm::dvec3(0.85, 0.75, 0.0), 3.0);
        glm::dvec2 screen(0.0);
        check(camera.project(glm::dvec3(0.85, 0.75, 0.0), screen), "the large model projects");
        const auto pickStart = Clock::now();
        int hits = 0;
        for (int i = 0; i < 20; ++i)
            if (wb::pickFace(document.mesh(), camera, screen) >= 0) ++hits;
        check(hits == 20, "every pick found a face of the large model");
        checkTime("one pick over 1020 faces",
                  milliseconds(pickStart, Clock::now()) / 20.0, 25.0);

        const auto pushStart = Clock::now();
        const int top = document.extrudeFace(0, 0.2);
        check(top >= 0, "a face of the large model pushes");
        checkTime("one push/pull on 1020 faces", milliseconds(pushStart, Clock::now()), 800.0);

        const auto undoStart = Clock::now();
        check(document.undo(), "the push is one undo step");
        checkTime("one undo step on 1020 faces", milliseconds(undoStart, Clock::now()), 400.0);
    }

    // Many linked placements: adding copies is one edit apiece, rendering
    // expands the definition once per copy, picking tests each placement against
    // the base face only, and a definition edit or one placement move undoes as
    // one step without walking into a quadratic scan of all copies.
    {
        wb::Document document;
        document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                          wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
        check(document.extrudeFace(0, 1.0) >= 0, "the placement definition is a box");
        std::vector<int> definitionFaces;
        for (int face = 0; face < document.mesh().faceCount(); ++face)
            definitionFaces.push_back(face);
        const int component = document.createComponent(definitionFaces, "Post");
        check(component > 0, "the linked placement definition is created");

        constexpr int kColumns = 20;
        constexpr int kRows = 20;
        constexpr int kPlacements = kColumns * kRows;
        constexpr int kTrianglesPerBox = 12;

        const auto placementStart = Clock::now();
        std::vector<int> instanceIds;
        for (int row = 0; row < kRows; ++row) {
            for (int column = 0; column < kColumns; ++column) {
                const int id = document.addComponentInstance(
                    component, wb::Vec3((column + 1) * 2.0, row * 2.0, 0.0));
                if (id > 0) instanceIds.push_back(id);
            }
        }
        const double placementElapsed = milliseconds(placementStart, Clock::now());
        check(static_cast<int>(instanceIds.size()) == kPlacements,
              "all 400 linked placements were added");
        check(document.componentInstances().size() == static_cast<std::size_t>(kPlacements),
              "the document holds 400 linked placements");
        checkTime("400 linked placements added", placementElapsed, 500.0);

        const auto renderStart = Clock::now();
        const wb::RenderMesh render = wb::renderDocument(document);
        const double renderElapsed = milliseconds(renderStart, Clock::now());
        check(render.triangleCount() == kTrianglesPerBox * (kPlacements + 1),
              "the render mesh expands every placement");
        checkTime("render with 400 placements", renderElapsed, 500.0);

        Camera camera;
        camera.setViewport(1280, 800);
        camera.frame(glm::dvec3(20.0, 19.0, 0.5), 30.0);
        glm::dvec2 screen(0.0);
        check(camera.project(glm::dvec3(20.5, 18.5, 0.5), screen),
              "a linked placement projects onto the screen");
        const int middleInstance = instanceIds[9 * kColumns + 9];
        const auto pickStart = Clock::now();
        int hits = 0;
        for (int i = 0; i < 100; ++i)
            if (wb::pickLinkedInstanceAt(document, document.mesh(), camera, screen, -1) ==
                middleInstance)
                ++hits;
        const double pickElapsed = milliseconds(pickStart, Clock::now());
        check(hits == 100, "every pick found the middle linked placement");
        checkTime("100 linked placement picks", pickElapsed, 2000.0);

        const auto editStart = Clock::now();
        const bool added = document.addFace({wb::Vec3(-3.0, 0.0, 5.0), wb::Vec3(-2.0, 0.0, 5.0),
                                             wb::Vec3(-2.0, 1.0, 5.0),
                                             wb::Vec3(-3.0, 1.0, 5.0)});
        check(added, "a face can be added beside 400 placements");
        checkTime("one face added beside 400 copies", milliseconds(editStart, Clock::now()), 100.0);

        const auto moveStart = Clock::now();
        check(document.transformComponentInstances(
                  {middleInstance}, wb::InstanceTransform::translated(wb::Vec3(0.0, 0.0, 1.0))),
              "one linked placement moves");
        checkTime("one placement moved among 400", milliseconds(moveStart, Clock::now()), 100.0);

        const auto moveUndoStart = Clock::now();
        check(document.undo(), "the placement move is one undo step");
        checkTime("one placement move undone", milliseconds(moveUndoStart, Clock::now()), 100.0);

        const auto deleteStart = Clock::now();
        check(document.removeComponentInstance(instanceIds.front()),
              "one linked placement is removed");
        const double deleteElapsed = milliseconds(deleteStart, Clock::now());
        check(document.componentInstances().size() == kPlacements - 1,
              "the other placements stay after deleting one");
        checkTime("one placement removed among 400", deleteElapsed, 100.0);

        const auto deleteUndoStart = Clock::now();
        check(document.undo(), "removing a placement is one undo step");
        checkTime("one placement deletion undone", milliseconds(deleteUndoStart, Clock::now()),
                  100.0);
        check(document.componentInstances().size() == static_cast<std::size_t>(kPlacements),
              "undo restores the removed placement");
    }

    // A pair of boards cut with matching dovetails, then dragged into a snap.
    // The overlap loop used to re-split the unchanged footprint face on every
    // pass, and board snapping re-read every target and re-matched every corner
    // pose on every drag step. Both costs show as lag on the real gesture, so
    // keep a loose trend guard on the click and the drag.
    {
        wb::Document document;
        const auto addBoard = [&document](const std::vector<wb::Vec3>& base, double height) {
            const int before = document.mesh().faceCount();
            if (!document.addFaceAndExtrude(base, height)) return false;
            std::vector<int> faces;
            for (int face = before; face < document.mesh().faceCount(); ++face) faces.push_back(face);
            document.createGroup(faces, "Board");
            return true;
        };
        check(addBoard({{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}},
                       0.1),
              "the dovetail pair's first board is built");
        check(addBoard({{0.5, 0.5, 0.0}, {0.51, 0.5, 0.0}, {0.51, 0.6, 0.0}, {0.5, 0.6, 0.0}},
                       0.1),
              "the dovetail pair's second board is built");

        const auto viewAt = [](const wb::Vec3& target, double yaw, double height) {
            Camera view;
            view.setViewport(1000, 800);
            CameraView data;
            data.target = target;
            data.distance = 1.0;
            data.yaw = yaw;
            data.pitch = 0.0;
            data.orthoHeight = height;
            data.orthographic = true;
            view.setView(data);
            return view;
        };
        const auto makeQuery = [](const Camera& camera, const wb::Document& doc,
                                  const wb::Vec3& world) {
            wb::InferQuery query;
            query.mesh = &doc.mesh();
            query.segments = &doc.looseEdges();
            query.guides = &doc.guides();
            query.points = &doc.points();
            query.camera = &camera;
            query.tolerancePixels = 6.0;
            camera.project(world, query.screen);
            return query;
        };

        const Camera front = viewAt(wb::Vec3(0.1, 0.005, 0.05), 0.0, 0.2);
        const Camera back = viewAt(wb::Vec3(0.5, 0.55, 0.05), 3.14159265358979323846, 0.2);
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(4, 0.008, 0.005, 10.0, 0.010, true),
              "the dovetail pattern is configured");
        const wb::Vec3 primaryPoint(0.1, 0.001, 0.05);
        const auto primaryStart = Clock::now();
        const bool primaryCut = joint.click(makeQuery(front, document, primaryPoint));
        const double primaryMs = milliseconds(primaryStart, Clock::now());
        check(primaryCut, "the primary dovetails are cut");
        checkTime("primary dovetail cut", primaryMs, 150.0);

        const wb::Vec3 matePoint(0.5, 0.501, 0.05);
        joint.setMateMode(true);
        const auto mateStart = Clock::now();
        const bool mateCut = joint.click(makeQuery(back, document, matePoint));
        const double mateMs = milliseconds(mateStart, Clock::now());
        check(mateCut, "the matching dovetails are cut");
        checkTime("mating dovetail cut", mateMs, 250.0);

        int baseFace = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).x > 0.99 &&
                document.mesh().faceCenter(face).x > 0.505) {
                baseFace = face;
                break;
            }
        }
        check(baseFace >= 0, "the cut board has a face to grab");
        if (baseFace >= 0) {
            const std::vector<int> movingFaces = wb::closedSolidFacesAt(document.mesh(), baseFace);
            check(!movingFaces.empty(), "the cut board is one closed solid");
            const Camera moveCamera = viewAt(wb::Vec3(0.3, 0.25, 0.05), -0.8, 0.4);
            {
                const wb::Vec3 boxBase = document.mesh().faceCenter(baseFace);
                wb::InferQuery boxQuery = makeQuery(moveCamera, document, boxBase);
                glm::dvec2 low(1e9);
                glm::dvec2 high(-1e9);
                for (int face : movingFaces)
                    for (int vertex : document.mesh().faceLoop(face)) {
                        glm::dvec2 point;
                        if (!moveCamera.project(document.mesh().vertices()[vertex].position,
                                                point))
                            continue;
                        low = glm::min(low, point);
                        high = glm::max(high, point);
                    }
                boxQuery.screen = low;
                wb::SelectTool boxSelect(document);
                const auto boxStart = Clock::now();
                for (int step = 0; step < 10; ++step)
                    boxSelect.boxSelect(boxQuery, high, false);
                const double boxMs = milliseconds(boxStart, Clock::now()) / 10.0;
                check(!document.selection().faces.empty(),
                      "the box drag selects the whole cut board");
                checkTime("one box-select step on cut board", boxMs, 20.0);
                document.selection().clear();
            }
            const wb::Vec3 basePoint = document.mesh().faceCenter(baseFace);
            const wb::Vec3 dragPoint(0.1, 0.005, 0.05);
            wb::MoveTool move(document);
            move.activate();
            move.setSelection(movingFaces);
            move.hover(makeQuery(moveCamera, document, basePoint));
            move.click(makeQuery(moveCamera, document, basePoint));
            const auto dragStart = Clock::now();
            for (int step = 0; step < 20; ++step)
                move.hover(makeQuery(moveCamera, document, dragPoint));
            const double dragMs = milliseconds(dragStart, Clock::now());
            check(move.boardSnap().valid, "the cut board still offers a snap while dragged");
            checkTime("20 drag steps over cut boards", dragMs, 60.0);
            document.cancelMove();
        }
    }

    if (g_failures == 0) {
    std::printf("perf_test: PASS\n");
        return 0;
    }
    std::printf("perf_test: %d failure(s)\n", g_failures);
    return 1;
}
