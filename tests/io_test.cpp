// Document save/load tests. The format is plain text, so these exercise the
// writer and reader together with no Qt, no GL and no window.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

#include "io/document_io.h"
#include "io/export_mesh.h"
#include "io/export_outline.h"
#include "io/export_skp.h"
#include "io/import_skp.h"
#include "infer/board.h"
#include "kernel/triangulate.h"
#include <openskp/create.hpp>
#include <openskp/parser.hpp>
#include "model/document.h"

namespace {

int g_failures = 0;

void checkFailed(const std::string& what, const char* file, int line)
{
    std::printf("io_test: FAIL - %s (%s:%d)\n", what.c_str(), file, line);
    ++g_failures;
}
#define check(condition, what) do { if (!(condition)) checkFailed((what), __FILE__, __LINE__); } while (0)

bool near(double a, double b, double epsilon = 1e-9) { return std::abs(a - b) <= epsilon; }

wb::Document makeDocument()
{
    wb::Document document;
    document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)});
    document.addEdge(wb::Vec3(9.0, 0.0, 0.0), wb::Vec3(11.0, 0.0, 0.0));
    document.addGuide(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.0, 0.0, 2.0));
    document.addGuide(wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(2.0, 1.0, 0.0), true);
    document.addText(wb::Vec3(1.0, 1.5, 0.0), "Front door");
    document.addText(wb::Vec3(4.0, 1.0, 0.0), wb::Vec3(4.0, 3.0, 0.0), "Name plate");
    document.addPoint(wb::Vec3(5.0, 5.0, 1.0));
    document.addDimension(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                          wb::Vec3(0.0, 0.0, 0.5));
    document.setFaceColors({0}, wb::Vec3(0.2, 0.7, 0.3));
    document.setFaceFinishes({0}, wb::FaceFinish::Oak);
    document.createGroup({0}, "Walls 2");
    document.clearHistory();
    return document;
}

void roundTrip()
{
    const wb::Document original = makeDocument();

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(original, stream, &error), "saving succeeds: " + error);

    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "loading succeeds: " + error);

    check(loaded.mesh().faceCount() == 1, "the face comes back");
    check(loaded.points().size() == 1, "the point comes back, got " +
                                          std::to_string(loaded.points().size()));
    if (loaded.points().size() == 1) {
        check(near(loaded.points().front().position.x, 5.0) &&
                  near(loaded.points().front().position.y, 5.0) &&
                  near(loaded.points().front().position.z, 1.0),
              "the point keeps its position");
    }
    check(loaded.mesh().vertexCount() == 4, "four corners come back, got " +
                                                std::to_string(loaded.mesh().vertexCount()));
    check(loaded.mesh().edgeCount() == 4, "four edges come back, got " +
                                               std::to_string(loaded.mesh().edgeCount()));

    if (loaded.mesh().faceCount() == 1) {
        bool all = true;
        for (const wb::Vec3& corner : {wb::Vec3(2.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)}) {
            bool found = false;
            for (const wb::Vertex& vertex : loaded.mesh().vertices())
                if (near(vertex.position.x, corner.x) && near(vertex.position.y, corner.y))
                    found = true;
            all = all && found;
        }
        check(all, "the corners are at their original positions");
        check(near(loaded.mesh().faceNormal(0).z, 1.0, 1e-9), "the face still points up");
    }

    check(loaded.dimensions().size() == 1,
          "the dimension comes back, got " +
              std::to_string(loaded.dimensions().size()));
    if (loaded.dimensions().size() == 1) {
        const wb::Dimension& dimension = loaded.dimensions().front();
        check(near(dimension.a.x, 0.0) && near(dimension.a.z, 0.0) &&
                  near(dimension.b.x, 2.0) && near(dimension.offset.z, 0.5),
              "the dimension keeps its anchors and lift");
        check(near(dimension.length(), 2.0), "the dimension still measures 2 m");
    }

    check(loaded.mesh().faceFinish(0) == wb::FaceFinish::Oak,
          "the face finish comes back");
    check(loaded.mesh().faceFinish(1) == wb::FaceFinish::Plain,
          "a face without a finish stays plain");

    check(loaded.mesh().hasFaceColor(0), "the face colour comes back");
    if (loaded.mesh().hasFaceColor(0)) {
        check(near(loaded.mesh().faceColor(0).x, 0.2) &&
                  near(loaded.mesh().faceColor(0).y, 0.7) &&
                  near(loaded.mesh().faceColor(0).z, 0.3),
              "the face colour round-trips");
    }

    // Every finish is written by name, so brick and concrete survive a file the
    // same way wood does.
    {
        wb::Document brick;
        check(brick.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                             wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
              "a face is drawn for the brick file");
        check(brick.applyMaterial({0}, wb::Material::finishOf(wb::FaceFinish::Brick)),
              "a brick finish is applied");

        std::stringstream brickStream;
        std::string brickError;
        check(wb::saveDocument(brick, brickStream, &brickError),
              "saving the brick file succeeds: " + brickError);
        wb::Document brickLoaded;
        check(wb::loadDocument(brickLoaded, brickStream, &brickError),
              "loading the brick file succeeds: " + brickError);
        check(brickLoaded.mesh().faceFinish(0) == wb::FaceFinish::Brick,
              "the brick finish comes back");

        check(brick.applyMaterial({0}, wb::Material::finishOf(wb::FaceFinish::Checker)),
              "a checker finish is applied");
        std::stringstream checkerStream;
        std::string checkerError;
        check(wb::saveDocument(brick, checkerStream, &checkerError),
              "saving the checker file succeeds: " + checkerError);
        wb::Document checkerLoaded;
        check(wb::loadDocument(checkerLoaded, checkerStream, &checkerError),
              "loading the checker file succeeds: " + checkerError);
        check(checkerLoaded.mesh().faceFinish(0) == wb::FaceFinish::Checker,
              "the checker finish comes back");
    }

    check(loaded.looseEdges().size() == 1, "the loose edge comes back");
    if (!loaded.looseEdges().empty()) {
        check(near(loaded.looseEdges()[0].a.x, 9.0) && near(loaded.looseEdges()[0].b.x, 11.0),
              "the loose edge keeps its endpoints");
    }

    check(loaded.guides().size() == 2, "the guides come back");
    if (loaded.guides().size() == 2) {
        check(near(loaded.guides()[0].b.z, 2.0), "the guide keeps its endpoints");
        check(!loaded.guides()[0].dotted, "a tape guide stays solid");
        check(loaded.guides()[1].dotted, "the dotted angle guide comes back dotted");
        check(near(loaded.guides()[1].b.x, 2.0), "the angle guide keeps its endpoints");
    }

    check(loaded.texts().size() == 2, "the text labels come back");
    if (loaded.texts().size() == 2) {
        check(loaded.texts()[1].hasLeader, "a label keeps its leader line");
        check(near(loaded.texts()[1].anchor.x, 4.0) && near(loaded.texts()[1].anchor.y, 1.0),
              "the leader starts where it did");
        check(near(loaded.texts()[1].position.x, 4.0) &&
                  near(loaded.texts()[1].position.y, 3.0),
              "and the text keeps the point it was dragged to");
    }
    if (!loaded.texts().empty()) {
        check(loaded.texts()[0].text == "Front door", "the label text keeps its spaces, got \"" +
                                                          loaded.texts()[0].text + "\"");
        check(near(loaded.texts()[0].position.x, 1.0) &&
                  near(loaded.texts()[0].position.y, 1.5),
              "the label keeps its anchor");
    }

    check(loaded.groups().size() == 1, "the group comes back");
    if (!loaded.groups().empty()) {
        check(loaded.groups()[0].name == "Walls 2", "the group name keeps its spaces and digit, got \"" +
                                                        loaded.groups()[0].name + "\"");
        check(loaded.groups()[0].faceIds.size() == 1, "the group keeps its member face");
        if (!loaded.groups()[0].faceIds.empty() && loaded.mesh().faceCount() == 1)
            check(loaded.groupFacesForFace(0).size() == 1,
                  "the group resolves to the rebuilt face");
    }

    check(!loaded.canUndo(), "a loaded document starts with no undo history");
    check(loaded.revision() > 0, "a loaded document is ready to draw on");

    std::string meshError;
    check(loaded.mesh().validate(&meshError), "the loaded mesh is valid: " + meshError);
}

void holesRoundTrip()
{
    wb::Document original;
    original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(10.0, 0.0, 0.0),
                      wb::Vec3(10.0, 10.0, 0.0), wb::Vec3(0.0, 10.0, 0.0)});
    original.addFace({wb::Vec3(3.0, 3.0, 0.0), wb::Vec3(7.0, 3.0, 0.0),
                      wb::Vec3(7.0, 7.0, 0.0), wb::Vec3(3.0, 7.0, 0.0)});
    original.clearHistory();

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(original, stream, &error), "saving a holed face succeeds: " + error);

    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "loading a holed face succeeds: " + error);
    check(loaded.mesh().faceCount() == 2, "the ring and inner face come back");
    check(loaded.mesh().faceHasHoles(0), "the ring still has an opening");
    check(loaded.mesh().faceLoops(0).size() == 2, "the ring keeps both loops");
    const std::vector<std::vector<int>> loadedLoops = loaded.mesh().faceLoops(0);
    if (loadedLoops.size() == 2) {
        const std::vector<int>& hole = loadedLoops[1];
        check(hole.size() == 4, "the opening keeps four corners");
        bool inside = true;
        for (int vertex : hole) {
            const wb::Vec3& point = loaded.mesh().vertices()[vertex].position;
            if (point.x < 3.0 - 1e-9 || point.x > 7.0 + 1e-9 || point.y < 3.0 - 1e-9 ||
                point.y > 7.0 + 1e-9 || std::abs(point.z) > 1e-9)
                inside = false;
        }
        check(inside, "the opening keeps its position in the face");
    }
}

void malformedFilesAreRefused()
{
    const wb::Document original = makeDocument();
    wb::Document document = makeDocument();
    const int facesBefore = document.mesh().faceCount();

    const char* bad[] = {
        "",
        "not workbench\n",
        "workbench 999\n",
        "workbench 1\nface 0 0 0\n",
        "workbench 1\nface 0 0 0 1 0 0 2 0 0\n",          // collinear corners
        "workbench 1\nedge 0 0 0\n",
        "workbench 1\ntext 1 1 0\n",
        "workbench 1\nwidget 1 2 3\n",
        "workbench 1\nedge 0 0 0 0 0 0\n",
        "workbench 1\nface 0 0 0 1 0 0 1 1 0\ngroup 7 Some name\n",
        "workbench 1\nface 0 0 0 1 0 0 1 1 0\ngroup a,b Some name\n",
        "workbench 1\nface 0 0 0 1 0 0 1 1 0\ngroup 0\n",
    };

    for (const char* text : bad) {
        std::stringstream stream(text);
        std::string error;
        check(!wb::loadDocument(document, stream, &error), std::string("a bad file is refused: \"") +
                                                             text + "\"");
        check(!error.empty(), "the refusal explains itself");
        check(document.mesh().faceCount() == facesBefore,
              "a refused load leaves the open document untouched");
    }

    // The original is untouched too (makeDocument is not modified by parsing).
    check(original.mesh().faceCount() == 1, "the source document is unchanged");
}

void componentsRoundTrip()
{
    wb::Document original;
    original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    original.addFace({wb::Vec3(3.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
                      wb::Vec3(4.0, 1.0, 0.0), wb::Vec3(3.0, 1.0, 0.0)});
    original.createGroup({0}, "Walls");
    original.createComponent({1}, "Door");
    original.clearHistory();

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(original, stream, &error), "saving components succeeds: " + error);

    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "loading components succeeds: " + error);
    check(loaded.groups().size() == 1, "the group survives beside a component");
    check(loaded.components().size() == 1, "the component comes back");
    if (!loaded.components().empty()) {
        check(loaded.components()[0].name == "Door", "the component name comes back");
        check(loaded.groupFacesForFace(1).size() == 1,
              "the component resolves to its rebuilt face");
    }
}

/// Linked component placements survive a save with their transform and still
/// belong to the rebuilt component definition.
void componentInstancesRoundTrip()
{
    wb::Document original;
    original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    const int component = original.createComponent({0}, "Panel");
    wb::InstanceTransform placement;
    placement.matrix = {0.0, -2.0, 0.0, 5.0,
                        2.0, 0.0, 0.0, 7.0,
                        0.0, 0.0, 2.0, 9.0};
    const int placed = original.addComponentInstance(component, placement);
    check(placed > 0, "the linked placement is added");
    check(original.renameComponentInstance(placed, "Left panel"),
          "the linked placement has its own name");
    original.clearHistory();

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(original, stream, &error),
          "saving linked placements succeeds: " + error);
    check(stream.str().find("workbench 22") != std::string::npos,
          "linked placement names are written at format version 22");
    check(stream.str().find("Left panel") != std::string::npos,
          "the placement name is written on its instance line");

    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error),
          "loading linked placements succeeds: " + error);
    check(loaded.components().size() == 1, "the component definition comes back");
    check(loaded.componentInstances().size() == 1, "the linked placement comes back");
    if (!loaded.components().empty() && !loaded.componentInstances().empty()) {
        check(loaded.componentInstances().front().componentId == loaded.components().front().id,
              "the placement points at the rebuilt component");
        check(loaded.componentInstances().front().transform == placement,
              "the placement transform survives exactly");
        check(loaded.componentInstances().front().name == "Left panel",
              "the placement name survives the round trip");
        check(loaded.componentInstanceCount(loaded.components().front().id) == 2,
              "the loaded component counts its base and its linked copy");
    }
}

/// Nested component definitions and an assembly with no faces of its own
/// survive a save: placements keep their parent definition, base occurrence
/// flag, transform and name, and the empty assembly is written with `-`.
void nestedComponentsRoundTrip()
{
    wb::Document original;
    original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    original.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(5.0, 0.0, 0.0),
                      wb::Vec3(5.0, 1.0, 0.0), wb::Vec3(4.0, 1.0, 0.0)});
    const int bolt = original.createComponent({0}, "Bolt");
    const int bracket = original.createComponent({1}, "Bracket");
    check(bolt > 0 && bracket > 0, "the nested definitions exist");
    const int base = original.addNestedComponentInstance(
        bracket, bolt, wb::InstanceTransform::identity(), true);
    check(base > 0, "a nested base occurrence is added");
    const int extra = original.addNestedComponentInstance(
        bracket, bolt, wb::InstanceTransform::translated(wb::Vec3(2.0, 0.0, 0.0)));
    check(extra > 0, "a nested extra placement is added");
    check(original.renameComponentInstance(extra, "Spare bolt"),
          "the nested placement has its own name");
    const int assembly = original.createEmptyComponent("Assembly");
    check(assembly > 0, "an assembly definition with no faces is created");
    const int inside = original.addNestedComponentInstance(
        assembly, bracket, wb::InstanceTransform::translated(wb::Vec3(0.0, 3.0, 0.0)));
    check(inside > 0, "the assembly contains a nested placement");
    const int moved = original.addComponentInstance(
        bracket, wb::InstanceTransform::translated(wb::Vec3(10.0, 0.0, 0.0)));
    check(moved > 0, "the bracket has a top-level placement");
    check(original.renameComponentInstance(moved, "Rack unit"),
          "the top-level placement is named");
    original.clearHistory();

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(original, stream, &error),
          "saving nested components succeeds: " + error);
    check(stream.str().find("workbench 22") != std::string::npos,
          "nested components are written at format version 22");
    check(stream.str().find("component - Assembly") != std::string::npos,
          "the face-less assembly is written with a dash membership");
    const std::string text = stream.str();

    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error),
          "loading nested components succeeds: " + error);
    check(loaded.components().size() == 3, "all three definitions come back, got " +
                                               std::to_string(loaded.components().size()));
    check(loaded.componentInstances().size() == 4,
          "all four placements come back, got " +
              std::to_string(loaded.componentInstances().size()));

    const auto componentId = [&loaded](const std::string& name) {
        for (const wb::Component& component : loaded.components())
            if (component.name == name) return component.id;
        return -1;
    };
    const int loadedBolt = componentId("Bolt");
    const int loadedBracket = componentId("Bracket");
    const int loadedAssembly = componentId("Assembly");
    check(loadedBolt > 0 && loadedBracket > 0 && loadedAssembly > 0,
          "the definition names come back");
    if (loadedBolt > 0 && loadedBracket > 0 && loadedAssembly > 0) {
        check(loaded.componentFaces(loadedAssembly).empty(),
              "the assembly still has no faces of its own");
        const wb::ComponentInstance* loadedBase = nullptr;
        const wb::ComponentInstance* loadedExtra = nullptr;
        const wb::ComponentInstance* loadedInside = nullptr;
        const wb::ComponentInstance* loadedMoved = nullptr;
        for (const wb::ComponentInstance& instance : loaded.componentInstances()) {
            if (instance.componentId == loadedBolt && instance.parentId == loadedBracket &&
                instance.baseOccurrence)
                loadedBase = &instance;
            else if (instance.componentId == loadedBolt &&
                     instance.parentId == loadedBracket && !instance.baseOccurrence)
                loadedExtra = &instance;
            else if (instance.componentId == loadedBracket &&
                     instance.parentId == loadedAssembly)
                loadedInside = &instance;
            else if (instance.componentId == loadedBracket && instance.parentId == -1)
                loadedMoved = &instance;
        }
        check(loadedBase != nullptr && loadedBase->transform == wb::InstanceTransform::identity(),
              "the nested base occurrence comes back at identity");
        check(loadedExtra != nullptr && loadedExtra->name == "Spare bolt" &&
                  near(loadedExtra->transform.matrix[3], 2.0),
              "the nested extra placement keeps its transform and name");
        check(loadedInside != nullptr && loadedInside->parentId == loadedAssembly &&
                  !loadedInside->baseOccurrence && near(loadedInside->transform.matrix[7], 3.0),
              "the assembly placement keeps its parent and offset");
        check(loadedMoved != nullptr && loadedMoved->name == "Rack unit" &&
                  near(loadedMoved->transform.matrix[3], 10.0),
              "the top-level placement keeps its transform and name");
        check(loaded.hasNestedComponentInstances(),
              "the loaded document knows it has nested placements");
        check(loaded.componentInstanceCount(loadedBracket) == 3,
              "the bracket counts its base, assembly placement and top-level placement");
        check(loaded.componentInstanceCount(loadedBolt) == 2,
              "the bolt counts its base and explicit nested placement");
    }

    // Malformed nested lines are refused without touching the open document.
    const std::string identityLine = "instance 0 1 0 1 0 0 0 0 1 0 0 0 0 1 0\n";
    const std::string baseLine = "instance 0 1 1 1 0 0 0 0 1 0 0 0 0 1 0\n";
    const std::string emptyDefinitions =
        "workbench 18\ncomponent - Child\ncomponent - Parent\n";
    struct BadCase {
        std::string text;
        const char* what;
    } badCases[] = {
        {"workbench 18\ncomponent - One\ngroup - Two\n",
         "a face-less group is refused"},
        {"workbench 18\ncomponent - One\ninstance 0 -1 1 1 0 0 0 0 1 0 0 0 0 1 0\n",
         "a top-level base occurrence is refused"},
        {"workbench 18\ncomponent - One\ncomponent - Two\ninstance 0 1 1 2 0 0 0 0 1 0 0 0 0 1 0\n",
         "a base occurrence with a non-identity transform is refused"},
        {emptyDefinitions + baseLine + baseLine,
         "a duplicate base occurrence is refused"},
        {emptyDefinitions + "instance 0 1 0 1 0 0 0 0 1 0 0 0 0 1 0\n"
                            "instance 1 0 0 1 0 0 0 0 1 0 0 0 0 1 0\n",
         "a cyclic nesting is refused"},
        {emptyDefinitions + "instance 2 1 0 1 0 0 0 0 1 0 0 0 0 1 0\n",
         "a placement naming a missing component ordinal is refused"},
        {emptyDefinitions + "instance 0 5 0 1 0 0 0 0 1 0 0 0 0 1 0\n",
         "a placement naming a missing parent ordinal is refused"},
    };
    for (const BadCase& badCase : badCases) {
        std::stringstream badStream(badCase.text);
        wb::Document untouched;
        untouched.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                           wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
        std::string badError;
        check(!wb::loadDocument(untouched, badStream, &badError),
              std::string(badCase.what));
        check(!badError.empty(), "the refusal explains itself");
        check(untouched.mesh().faceCount() == 1 && untouched.components().empty() &&
                  untouched.componentInstances().empty(),
              "a refused nested load leaves the open document untouched");
    }
    (void)text;
    (void)identityLine;
}

// A per-face grain override is stored on the stable face id, so it survives a
// save separately from the object's direction. One face carries the override
// while its neighbour keeps the collection's axis.
void faceGrainRoundTrips()
{
    wb::Document original;
    check(original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                            wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the board face is drawn");
    check(original.extrudeFace(0, 1.0) >= 0, "the board is a solid");
    const int board = original.createGroup({0, 1, 2, 3, 4, 5}, "Board");
    check(board >= 0, "the board is grouped");
    check(original.setGroupGrain(board, wb::Vec3(0.0, 1.0, 0.0)),
          "the board takes a collection grain axis");
    check(original.setFaceGrain(0, wb::Vec3(0.0, 0.0, 3.0)),
          "one face takes an override axis");
    check(original.faceGrainOverride(0).z > 0.99 &&
              glm::length(original.faceGrainOverride(1)) < 1e-9,
          "only the chosen face carries the override");
    check(original.grainForFace(0).y > 0.99,
          "the object's own direction is unchanged by the override");
    check(
        [&] {
            const std::vector<wb::Vec3> axes = original.faceGrainAxes();
            return axes.size() == 6 && axes[0].z > 0.99 && axes[1].y > 0.99;
        }(),
        "the override wins on its face while its neighbour keeps the board axis");
    check(!original.setFaceGrain(0, wb::Vec3(0.0, 0.0, 3.0)),
          "the same face override is not a second undo step");
    original.clearHistory();

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(original, stream, &error), "saving face grain succeeds: " + error);
    check(stream.str().find("workbench 22") != std::string::npos,
          "the face grain format is written at the current version 22");
    check(stream.str().find("facegrain ") != std::string::npos,
          "the face override is written beside the face data");

    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "the face grain reopens: " + error);
    check(loaded.mesh().faceCount() == 6, "the board's faces come back");
    check(loaded.faceGrainOverride(0).z > 0.99 &&
              glm::length(loaded.faceGrainOverride(1)) < 1e-9,
          "only the overridden face comes back with its direction");
    check(loaded.grainForFace(0).y > 0.99 && loaded.grainForFace(1).y > 0.99,
          "the board's collection direction comes back unchanged");
    const std::vector<wb::Vec3> axes = loaded.faceGrainAxes();
    check(axes.size() == 6 && axes[0].z > 0.99 && axes[1].y > 0.99,
          "the reloaded override and collection axes reach the renderer table");

    wb::Document undoable;
    check(undoable.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                            wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the undoable face is drawn");
    check(undoable.setFaceGrain(0, wb::Vec3(1.0, 0.0, 0.0)),
          "the undoable face takes an override");
    check(undoable.undo() && glm::length(undoable.faceGrainOverride(0)) < 1e-9,
          "undo clears the face override");
    check(undoable.redo() && undoable.faceGrainOverride(0).x > 0.99,
          "redo restores the face override");
}

// The grain direction is part of the object rather than a render-time guess, so
// it has to survive a save. The `grain` entry follows the group it belongs to.
void grainRoundTrips()
{
    wb::Document original;
    original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 0.5, 0.0), wb::Vec3(0.0, 0.5, 0.0)});
    const int rail = original.createGroup({0}, "Rail");
    check(rail >= 0, "the group is created");
    check(original.setGroupGrain(rail, wb::Vec3(0.0, 0.0, 2.0)),
          "the group takes a grain direction");
    check(original.groups()[0].grain.z > 0.99 &&
              std::abs(original.groups()[0].grain.x) < 1e-9,
          "the direction is stored normalised");
    check(!original.setGroupGrain(rail, wb::Vec3(0.0, 0.0, 2.0)),
          "the same direction is not a second undo step");
    original.clearHistory();

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(original, stream, &error), "saving grain succeeds: " + error);

    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "the grain reopens: " + error);
    check(loaded.groups().size() == 1, "the group comes back with its grain");
    if (!loaded.groups().empty()) {
        check(loaded.groups()[0].grain.z > 0.99 &&
                  std::abs(loaded.groups()[0].grain.x) < 1e-9,
              "the grain direction comes back");
    }
    const std::vector<wb::Vec3> axes = loaded.faceGrainAxes();
    check(axes.size() == 1 && axes[0].z > 0.99,
          "the loaded direction reaches the renderer's per-face table");

    // Undo takes the direction back with the object it lives on.
    wb::Document undoable;
    undoable.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0)});
    const int id = undoable.createGroup({0}, "Rail");
    check(undoable.setGroupGrain(id, wb::Vec3(1.0, 0.0, 0.0)), "undoable grain is recorded");
    check(undoable.undo() && glm::length(undoable.groups()[0].grain) < 1e-9,
          "undo takes the stored direction back");
}

// A 2 x 2 x 1 box built from six drawn faces, so a push can stand a volume on
// one of its walls.
wb::Document makeBoxDocument()
{
    wb::Document document;
    document.addFace({wb::Vec3(0, 0, 0), wb::Vec3(0, 2, 0), wb::Vec3(2, 2, 0), wb::Vec3(2, 0, 0)});
    document.addFace({wb::Vec3(0, 0, 1), wb::Vec3(2, 0, 1), wb::Vec3(2, 2, 1), wb::Vec3(0, 2, 1)});
    document.addFace({wb::Vec3(0, 0, 0), wb::Vec3(2, 0, 0), wb::Vec3(2, 0, 1), wb::Vec3(0, 0, 1)});
    document.addFace({wb::Vec3(2, 2, 0), wb::Vec3(0, 2, 0), wb::Vec3(0, 2, 1), wb::Vec3(2, 2, 1)});
    document.addFace({wb::Vec3(0, 2, 0), wb::Vec3(0, 0, 0), wb::Vec3(0, 0, 1), wb::Vec3(0, 2, 1)});
    document.addFace({wb::Vec3(2, 0, 0), wb::Vec3(2, 2, 0), wb::Vec3(2, 2, 1), wb::Vec3(2, 0, 1)});
    document.clearHistory();
    return document;
}

int topFaceOf(const wb::Mesh& mesh)
{
    for (int face = 0; face < mesh.faceCount(); ++face)
        if (near(mesh.faceNormal(face).z, 1.0)) return face;
    return -1;
}

// A Ctrl push stands a volume on the face it was pulled from, and that volume
// has its own boundary corners sitting exactly on the face's. Saving must keep
// them apart: welding them into the face on load puts three faces on an edge,
// and the whole file is then refused.
void volumeStandingOnAFaceRoundTrips()
{
    wb::Document original = makeBoxDocument();
    check(original.mesh().faceCount() == 6, "the box has six faces");
    const int top = topFaceOf(original.mesh());
    check(original.extrudeFace(top, 0.5, true) >= 0, "a Ctrl push stands a volume");
    check(original.mesh().faceCount() == 11, "the volume adds four walls and a cap, got " +
                                               std::to_string(original.mesh().faceCount()));
    check(original.mesh().vertexCount() == 16, "the volume owns fresh corners, got " +
                                                 std::to_string(original.mesh().vertexCount()));

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(original, stream, &error), "saving succeeds: " + error);

    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "the volume reopens: " + error);
    check(loaded.mesh().faceCount() == 11, "all eleven faces come back, got " +
                                             std::to_string(loaded.mesh().faceCount()));
    check(loaded.mesh().vertexCount() == 16, "the coincident corners stay separate, got " +
                                               std::to_string(loaded.mesh().vertexCount()));

    std::string meshError;
    check(loaded.mesh().validate(&meshError), "the loaded mesh is valid: " + meshError);
}

// Files written before the vertex table still load: their faces carry bare
// coordinates, which are welded as they always were.
void olderFilesStillLoad()
{
    const char* text = "workbench 3\n"
                       "face 0 0 0 2 0 0 2 2 0 0 2 0\n"
                       "face 2 0 0 0 0 0 0 0 1 2 0 1\n";
    std::stringstream stream(text);
    std::string error;
    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "a version 3 file loads: " + error);
    check(loaded.mesh().faceCount() == 2, "both faces come back");
    check(loaded.mesh().vertexCount() == 6, "the shared corners are welded, got " +
                                                std::to_string(loaded.mesh().vertexCount()));

    // Version 16 placement lines have no name after the matrix and still load.
    const char* v16 = "workbench 16\n"
                      "vertex 0 0 0\n"
                      "vertex 1 0 0\n"
                      "vertex 1 1 0\n"
                      "vertex 0 1 0\n"
                      "face 0 1 2 3\n"
                      "component 0 Panel\n"
                      "instance 0 1 0 0 0 0 1 0 0 0 0 1 0\n";
    std::stringstream legacy(v16);
    wb::Document old;
    check(wb::loadDocument(old, legacy, &error), "a version 16 placement loads: " + error);
    check(old.componentInstances().size() == 1 && old.componentInstances().front().name.empty(),
          "an older placement comes back with the default label");

    // Version 17 added an optional placement name after the matrix; it still
    // loads with its scope and base-occurrence defaults.
    const char* v17 = "workbench 17\n"
                      "vertex 0 0 0\n"
                      "vertex 1 0 0\n"
                      "vertex 1 1 0\n"
                      "vertex 0 1 0\n"
                      "face 0 1 2 3\n"
                      "component 0 Panel\n"
                      "instance 0 1 0 0 0 0 1 0 0 0 0 1 0\n"
                      "instance 0 1 0 0 1 0 1 0 0 0 0 1 0 Named copy\n";
    std::stringstream v17Stream(v17);
    wb::Document named;
    check(wb::loadDocument(named, v17Stream, &error), "a version 17 placement loads: " + error);
    check(named.componentInstances().size() == 2,
          "both version 17 placements come back");
    if (named.componentInstances().size() == 2) {
        check(named.componentInstances()[0].parentId == -1 &&
                  !named.componentInstances()[0].baseOccurrence,
              "a version 17 placement defaults to top level and is not a base occurrence");
        check(named.componentInstances()[1].name == "Named copy",
              "the version 17 placement name comes back");
    }
}

}  // namespace

/// A document under a non-ASCII name has to save and load. The wrappers take
/// UTF-8, so on Windows this is the difference between a working path and the
/// ANSI code page failing to open it.
void accentedPathRoundTrips()
{
    // Explicit UTF-8 bytes ("café") so the test does not depend on the source
    // encoding or on the platform's narrow encoding.
    const std::string name = "workbench-caf\xc3\xa9.wb";
    const std::filesystem::path directory = std::filesystem::temp_directory_path();
    const std::filesystem::path filePath = directory / name;
    std::error_code ignored;
    std::filesystem::remove(filePath, ignored);

    const std::u8string wide = filePath.u8string();
    const std::string utf8(wide.begin(), wide.end());

    const wb::Document saved = makeDocument();
    std::string error;
    check(wb::saveDocumentFile(saved, utf8, &error),
          "a document under an accented name saves: " + error);
    check(std::filesystem::exists(filePath), "the accented file is on disk");

    wb::Document loaded;
    error.clear();
    check(wb::loadDocumentFile(loaded, utf8, &error),
          "a document under an accented name loads: " + error);
    check(loaded.mesh().faceCount() == saved.mesh().faceCount(),
          "the accented file keeps its faces");
    check(loaded.texts().size() == saved.texts().size(),
          "the accented file keeps its labels");

    std::filesystem::remove(filePath, ignored);
}

/// A save replaces the document in place, but never by truncating it: the bytes
/// go to `<path>.tmp` first and are moved over the file only once the whole
/// document is there. A directory sitting at the temporary path is a write that
/// fails before a byte reaches the target — the case a half-written file would
/// otherwise leave behind.
void aFailedSaveKeepsTheOldFile()
{
    const std::filesystem::path filePath =
        std::filesystem::temp_directory_path() / "workbench-atomic.wb";
    std::filesystem::path temporary = filePath;
    temporary += ".tmp";
    std::error_code ignored;
    std::filesystem::remove_all(temporary, ignored);
    std::filesystem::remove(filePath, ignored);

    const wb::Document original = makeDocument();
    std::string error;
    check(wb::saveDocumentFile(original, filePath.string(), &error),
          "the document is written once: " + error);
    check(!std::filesystem::exists(temporary), "a finished save leaves no temporary file");

    // A different shape, so what is on disk afterwards can be told apart.
    wb::Document replacement;
    replacement.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                         wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});

    check(std::filesystem::create_directory(temporary), "the temporary path is blocked");
    error.clear();
    check(!wb::saveDocumentFile(replacement, filePath.string(), &error),
          "a save that cannot write its temporary file fails");
    check(std::filesystem::exists(filePath), "the failed save leaves the old file in place");

    wb::Document loaded;
    error.clear();
    check(wb::loadDocumentFile(loaded, filePath.string(), &error),
          "the old file still loads: " + error);
    check(loaded.mesh().faceCount() == original.mesh().faceCount(),
          "the old file keeps its faces");
    check(loaded.texts().size() == original.texts().size(), "the old file keeps its labels");

    std::filesystem::remove_all(temporary, ignored);
    error.clear();
    check(wb::saveDocumentFile(replacement, filePath.string(), &error),
          "the save succeeds once the temporary path is free: " + error);
    wb::Document replaced;
    check(wb::loadDocumentFile(replaced, filePath.string(), &error),
          "the replaced file loads: " + error);
    check(replaced.mesh().faceCount() == 1 && replaced.texts().empty(),
          "the replacement is what is on disk now");

    std::filesystem::remove(filePath, ignored);
}

/// Exports go through a temp file the same way the document save does, so a
/// failed export cannot truncate the file the user already has.
void aFailedExportKeepsTheOldFile()
{
    const wb::Document original = makeDocument();
    std::string error;
    std::error_code ignored;

    const std::filesystem::path stlPath =
        std::filesystem::temp_directory_path() / "workbench-atomic.stl";
    std::filesystem::path stlTemporary = stlPath;
    stlTemporary += ".tmp";
    std::filesystem::remove_all(stlTemporary, ignored);
    std::filesystem::remove(stlPath, ignored);
    check(wb::exportDocumentFile(original, wb::ExportFormat::Stl, stlPath.string(), &error),
          "the mesh export is written once: " + error);
    check(!std::filesystem::exists(stlTemporary), "a finished export leaves no temporary file");
    const auto stlSize = std::filesystem::file_size(stlPath, ignored);

    wb::Document replacement;
    replacement.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                         wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    check(std::filesystem::create_directory(stlTemporary), "the export temp path is blocked");
    error.clear();
    check(!wb::exportDocumentFile(replacement, wb::ExportFormat::Obj, stlPath.string(), &error),
          "a mesh export that cannot write its temporary file fails");
    check(std::filesystem::file_size(stlPath, ignored) == stlSize,
          "the failed mesh export leaves the old file in place");
    std::filesystem::remove_all(stlTemporary, ignored);
    std::filesystem::remove(stlPath, ignored);

    const std::filesystem::path skpPath =
        std::filesystem::temp_directory_path() / "workbench-atomic.skp";
    std::filesystem::path skpTemporary = skpPath;
    skpTemporary += ".tmp";
    std::filesystem::remove_all(skpTemporary, ignored);
    std::filesystem::remove(skpPath, ignored);
    check(wb::exportSkpFile(original, skpPath.string(), &error),
          "the SketchUp export is written once: " + error);
    check(!std::filesystem::exists(skpTemporary), "a finished SketchUp export leaves no temporary file");
    const auto skpSize = std::filesystem::file_size(skpPath, ignored);

    check(std::filesystem::create_directory(skpTemporary), "the SketchUp export temp path is blocked");
    error.clear();
    check(!wb::exportSkpFile(original, skpPath.string(), &error),
          "a SketchUp export that cannot write its temporary file fails");
    check(std::filesystem::file_size(skpPath, ignored) == skpSize,
          "the failed SketchUp export leaves the old file in place");
    std::filesystem::remove_all(skpTemporary, ignored);
    std::filesystem::remove(skpPath, ignored);
}

/// Values the reader refuses must not enter the document, and the writer
/// refuses them too, so a save that succeeds always loads back.
void unloadableValuesAreRefused()
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    wb::Document document = makeDocument();
    const std::uint64_t revision = document.revision();
    check(!document.moveVertices({0}, wb::Vec3(nan, 0.0, 0.0)),
          "a move with a non-finite offset is refused");
    check(!document.moveFaces({0}, wb::Vec3(0.0, inf, 0.0)),
          "a face move with a non-finite offset is refused");
    check(document.revision() == revision, "the refused moves change nothing");
    check(!document.addText(wb::Vec3(0.0), "   "), "a whitespace-only label is refused");
    check(!document.addText(wb::Vec3(0.0), "\t\n"), "a tab-only label is refused");
    check(!document.addText(wb::Vec3(nan, 0.0, 0.0), "Label"),
          "a label at a non-finite point is refused");
    check(document.addText(wb::Vec3(0.0), "Label"), "a normal label is accepted");
    check(!document.setText(0, "   "), "rewriting a label to spaces is refused");

    // The writer refuses a mesh that somehow holds a non-finite vertex, so
    // the old file on disk stays as it was.
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "workbench-nonfinite.wb";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    std::string error;
    check(wb::saveDocumentFile(document, path.string(), &error),
          "the valid document is saved: " + error);
    wb::Document broken = makeDocument();
    broken.mesh().addVertex(wb::Vec3(nan, 0.0, 0.0));
    error.clear();
    check(!wb::saveDocumentFile(broken, path.string(), &error) && !error.empty(),
          "the writer refuses a non-finite vertex");
    wb::Document loaded;
    error.clear();
    check(wb::loadDocumentFile(loaded, path.string(), &error),
          "the old file still loads: " + error);
    check(loaded.texts().size() == document.texts().size(),
          "the old file still holds its label");
    std::filesystem::remove(path, ignored);
}

std::uint32_t readLittleEndian(const std::string& bytes, std::size_t offset)
{
    return static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset])) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset + 1])) << 8 |
           static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset + 2])) << 16 |
           static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[offset + 3])) << 24;
}

float readFloat(const std::string& bytes, std::size_t offset)
{
    const std::uint32_t bits = readLittleEndian(bytes, offset);
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

/// The export leaves the project as the document and writes the model out to a
/// program that opens STL or OBJ. A round trip through a throwaway parser is
/// enough: the triangle count and the bounding box are what the file has to
/// carry.
struct Point2 {
    double x = 0.0;
    double y = 0.0;
};

double polygonArea(const std::vector<Point2>& points)
{
    double twice = 0.0;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const Point2& a = points[index];
        const Point2& b = points[(index + 1) % points.size()];
        twice += a.x * b.y - b.x * a.y;
    }
    return twice * 0.5;
}

void boundsOf(const std::vector<Point2>& points, Point2* low, Point2* high)
{
    low->x = low->y = 1e300;
    high->x = high->y = -1e300;
    for (const Point2& point : points) {
        low->x = std::min(low->x, point.x);
        low->y = std::min(low->y, point.y);
        high->x = std::max(high->x, point.x);
        high->y = std::max(high->y, point.y);
    }
}

std::vector<std::vector<Point2>> parseSvgPaths(const std::string& text)
{
    std::vector<std::vector<Point2>> loops;
    const std::string marker = "<path d=\"";
    std::size_t start = 0;
    while ((start = text.find(marker, start)) != std::string::npos) {
        start += marker.size();
        const std::size_t end = text.find('"', start);
        if (end == std::string::npos) break;
        std::string path = text.substr(start, end - start);
        for (char& c : path)
            if (c == 'M' || c == 'L' || c == 'Z') c = ' ';
        std::istringstream numbers(path);
        std::vector<Point2> points;
        Point2 point;
        while (numbers >> point.x >> point.y) points.push_back(point);
        if (!points.empty()) loops.push_back(std::move(points));
        start = end + 1;
    }
    return loops;
}

std::vector<std::vector<Point2>> parseDxfPolylines(const std::string& text)
{
    std::vector<std::string> lines;
    std::istringstream stream(text);
    std::string line;
    while (std::getline(stream, line)) lines.push_back(line);
    std::vector<std::vector<Point2>> loops;
    int current = -1;
    bool vertex = false;
    double x = 0.0;
    double y = 0.0;
    bool haveX = false;
    bool haveY = false;
    for (std::size_t index = 0; index + 1 < lines.size(); index += 2) {
        int code = 0;
        try {
            code = std::stoi(lines[index]);
        } catch (...) {
            continue;
        }
        const std::string& value = lines[index + 1];
        if (code == 0) {
            if (value == "POLYLINE") {
                loops.push_back({});
                current = static_cast<int>(loops.size()) - 1;
                vertex = false;
            } else if (value == "VERTEX") {
                vertex = true;
                x = 0.0;
                y = 0.0;
                haveX = false;
                haveY = false;
            } else if (value == "SEQEND") {
                vertex = false;
                current = -1;
            }
        } else if (vertex && current >= 0) {
            if (code == 10) {
                x = std::stod(value);
                haveX = true;
            } else if (code == 20) {
                y = std::stod(value);
                haveY = true;
            } else if (code == 30 && haveX && haveY) {
                loops[static_cast<std::size_t>(current)].push_back(Point2{x, y});
                haveX = false;
                haveY = false;
            }
        }
    }
    return loops;
}

void outlineExportRoundTrips()
{
    wb::Document document;
    // Outer 0.2 x 0.3 m rectangle, offset from the origin, with a 0.1 x 0.1 m
    // opening; the inner face splits the outer one into a ring.
    document.addFace({wb::Vec3(0.01, 0.02, 0.0), wb::Vec3(0.21, 0.02, 0.0),
                      wb::Vec3(0.21, 0.32, 0.0), wb::Vec3(0.01, 0.32, 0.0)});
    document.addFace({wb::Vec3(0.06, 0.07, 0.0), wb::Vec3(0.16, 0.07, 0.0),
                      wb::Vec3(0.16, 0.17, 0.0), wb::Vec3(0.06, 0.17, 0.0)});
    check(document.mesh().faceCount() == 2 && document.mesh().faceHasHoles(0),
          "the fixture has an outer ring and an inner face");
    document.selection().clear();
    document.selection().faces = {0};

    std::string before;
    {
        std::ostringstream stl(std::ios::binary);
        std::string error;
        check(wb::exportDocument(document, wb::ExportFormat::Stl, stl, &error),
              "the outline fixture exports as STL before: " + error);
        before = stl.str();
    }

    std::string error;
    {
        std::ostringstream svg;
        check(wb::exportOutline(document, wb::OutlineFormat::Svg, wb::Unit::Millimeter, svg,
                                &error),
              "the holed face exports to SVG: " + error);
        const std::string text = svg.str();
        check(text.find("width=\"200mm\"") != std::string::npos &&
                  text.find("height=\"300mm\"") != std::string::npos &&
                  text.find("viewBox=\"0 0 200 300\"") != std::string::npos,
              "the SVG carries the project-unit size and viewBox");
        const std::vector<std::vector<Point2>> paths = parseSvgPaths(text);
        check(paths.size() == 2, "the SVG has one path for the outer loop and one for the hole");
        if (paths.size() == 2) {
            Point2 low;
            Point2 high;
            boundsOf(paths[0], &low, &high);
            check(near(low.x, 0.0, 1e-6) && near(low.y, 0.0, 1e-6) &&
                      near(high.x, 200.0, 1e-6) && near(high.y, 300.0, 1e-6),
                  "the SVG outer loop starts at the origin and keeps the 200 x 300 mm size");
            boundsOf(paths[1], &low, &high);
            check(near(low.x, 50.0, 1e-6) && near(low.y, 150.0, 1e-6) &&
                      near(high.x, 150.0, 1e-6) && near(high.y, 250.0, 1e-6),
                  "the SVG flips Y for the hole");
            check(polygonArea(paths[0]) < 0.0 && polygonArea(paths[1]) > 0.0,
                  "the SVG outer loop and hole keep opposite winding after the Y flip");
            check(paths[0].size() == 4 && paths[1].size() == 4,
                  "the SVG loops keep their four corners");
        }
    }
    {
        std::ostringstream dxf;
        check(wb::exportOutline(document, wb::OutlineFormat::Dxf, wb::Unit::Millimeter, dxf,
                                &error),
              "the holed face exports to DXF: " + error);
        const std::string text = dxf.str();
        check(text.find("$ACADVER\n1\nAC1009\n") != std::string::npos,
              "the DXF is an R12 ASCII file");
        check(text.find("$INSUNITS\n70\n4\n") != std::string::npos,
              "the DXF records millimetres in $INSUNITS");
        const std::vector<std::vector<Point2>> loops = parseDxfPolylines(text);
        check(loops.size() == 2, "the DXF has one closed polyline per loop");
        if (loops.size() == 2) {
            Point2 low;
            Point2 high;
            boundsOf(loops[0], &low, &high);
            check(near(low.x, 0.0, 1e-6) && near(low.y, 0.0, 1e-6) &&
                      near(high.x, 200.0, 1e-6) && near(high.y, 300.0, 1e-6),
                  "the DXF outer loop is at the origin in millimetres");
            boundsOf(loops[1], &low, &high);
            check(near(low.x, 50.0, 1e-6) && near(low.y, 50.0, 1e-6) &&
                      near(high.x, 150.0, 1e-6) && near(high.y, 150.0, 1e-6),
                  "the DXF hole stays in its Y-up position");
            check(polygonArea(loops[0]) > 0.0 && polygonArea(loops[1]) < 0.0,
                  "the DXF outer loop is counter-clockwise and the hole clockwise");
        }
    }
    {
        std::ostringstream svgCm;
        check(wb::exportOutline(document, wb::OutlineFormat::Svg, wb::Unit::Centimeter, svgCm,
                                &error),
              "the outline exports to SVG in centimetres: " + error);
        check(svgCm.str().find("width=\"20cm\"") != std::string::npos &&
                  svgCm.str().find("viewBox=\"0 0 20 30\"") != std::string::npos,
              "the SVG coordinates follow the project unit");
        std::ostringstream dxfCm;
        check(wb::exportOutline(document, wb::OutlineFormat::Dxf, wb::Unit::Centimeter, dxfCm,
                                &error),
              "the outline exports to DXF in centimetres: " + error);
        check(dxfCm.str().find("$INSUNITS\n70\n5\n") != std::string::npos,
              "the DXF records centimetres in $INSUNITS");
        const std::vector<std::vector<Point2>> loops = parseDxfPolylines(dxfCm.str());
        if (!loops.empty()) {
            Point2 low;
            Point2 high;
            boundsOf(loops[0], &low, &high);
            check(near(high.x, 20.0, 1e-6) && near(high.y, 30.0, 1e-6),
                  "the DXF coordinates follow the project unit");
        }
    }
    {
        std::ostringstream svgM;
        check(wb::exportOutline(document, wb::OutlineFormat::Svg, wb::Unit::Meter, svgM,
                                &error),
              "the outline exports to SVG in metres: " + error);
        check(svgM.str().find("width=\"200mm\"") != std::string::npos &&
                  svgM.str().find("viewBox=\"0 0 0.2 0.3\"") != std::string::npos,
              "SVG keeps metre viewBox coordinates with a valid mm physical size");
        std::ostringstream dxfM;
        check(wb::exportOutline(document, wb::OutlineFormat::Dxf, wb::Unit::Meter, dxfM,
                                &error),
              "the outline exports to DXF in metres: " + error);
        check(dxfM.str().find("$INSUNITS\n70\n6\n") != std::string::npos,
              "the DXF records metres in $INSUNITS");
        const std::vector<std::vector<Point2>> loops = parseDxfPolylines(dxfM.str());
        if (!loops.empty()) {
            Point2 low;
            Point2 high;
            boundsOf(loops[0], &low, &high);
            check(near(high.x, 0.2, 1e-9) && near(high.y, 0.3, 1e-9),
                  "the metre DXF coordinates are in metres");
        }
    }
    {
        wb::Document vertical;
        vertical.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.2, 0.0, 0.0),
                          wb::Vec3(0.2, 0.0, 0.3), wb::Vec3(0.0, 0.0, 0.3)});
        vertical.selection().clear();
        vertical.selection().faces = {0};
        std::ostringstream svg;
        check(wb::exportOutline(vertical, wb::OutlineFormat::Svg, wb::Unit::Millimeter, svg,
                                &error),
              "a vertical face exports to SVG: " + error);
        const std::vector<std::vector<Point2>> paths = parseSvgPaths(svg.str());
        check(paths.size() == 1, "the vertical face has one outline path");
        if (paths.size() == 1) {
            Point2 low;
            Point2 high;
            boundsOf(paths[0], &low, &high);
            check(near(low.x, 0.0, 1e-6) && near(low.y, 0.0, 1e-6) &&
                      near(high.x, 200.0, 1e-6) && near(high.y, 300.0, 1e-6),
                  "the vertical face projects flat at its true 200 x 300 mm size");
        }
    }

    // Multiple coplanar faces form one flat part; tilted faces are refused.
    {
        wb::Document bent;
        bent.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.2, 0.0, 0.0),
                      wb::Vec3(0.2, 0.1, 0.0), wb::Vec3(0.0, 0.1, 0.0)});
        bent.addFace({wb::Vec3(0.0, 0.2, 0.0), wb::Vec3(0.2, 0.2, 0.0),
                      wb::Vec3(0.2, 0.3, 0.0), wb::Vec3(0.0, 0.3, 0.0)});
        bent.selection().clear();
        bent.selection().faces = {0, 1};
        std::ostringstream flatSvg;
        check(wb::exportOutline(bent, wb::OutlineFormat::Svg, wb::Unit::Millimeter, flatSvg,
                                &error),
              "two coplanar faces export as a flat part: " + error);
        check(parseSvgPaths(flatSvg.str()).size() == 2,
              "the flat part exports both face loops");

        wb::Document tilted;
        tilted.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.2, 0.0, 0.0),
                        wb::Vec3(0.2, 0.1, 0.0), wb::Vec3(0.0, 0.1, 0.0)});
        tilted.addFace({wb::Vec3(0.0, 0.4, 0.0), wb::Vec3(0.2, 0.4, 0.0),
                        wb::Vec3(0.2, 0.4, 0.1), wb::Vec3(0.0, 0.4, 0.1)});
        tilted.selection().clear();
        tilted.selection().faces = {0, 1};
        std::ostringstream nothing;
        error.clear();
        check(!wb::exportOutline(tilted, wb::OutlineFormat::Svg, wb::Unit::Millimeter, nothing,
                                 &error) &&
                  !error.empty(),
              "faces that are not coplanar are refused");
        tilted.selection().clear();
        error.clear();
        check(!wb::exportOutline(tilted, wb::OutlineFormat::Dxf, wb::Unit::Millimeter, nothing,
                                 &error) &&
                  !error.empty(),
              "exporting without a selected face is refused");
    }

    // A file export writes the outline and the mesh export stays unchanged.
    {
        const std::filesystem::path outlinePath =
            std::filesystem::temp_directory_path() / "workbench-outline.svg";
        std::error_code ignored;
        std::filesystem::remove(outlinePath, ignored);
        error.clear();
        check(wb::exportOutlineFile(document, wb::OutlineFormat::Svg, wb::Unit::Millimeter,
                                    outlinePath.string(), &error),
              "the outline file export succeeds: " + error);
        std::ifstream in(outlinePath, std::ios::binary);
        std::string written((std::istreambuf_iterator<char>(in)),
                            std::istreambuf_iterator<char>());
        check(written.rfind("<?xml", 0) == 0, "the exported SVG file has XML content");
        std::filesystem::remove(outlinePath, ignored);
    }

    std::string after;
    {
        std::ostringstream stl(std::ios::binary);
        check(wb::exportDocument(document, wb::ExportFormat::Stl, stl, &error),
              "the outline fixture exports as STL after: " + error);
        after = stl.str();
    }
    check(before == after && document.mesh().faceCount() == 2 &&
              document.selection().faces.size() == 1 && document.selection().faces[0] == 0,
          "outline export leaves the mesh, selection and mesh export unchanged");
}

void exportRoundTrips()
{
    const wb::Document document = makeDocument();  // one 2 x 3 quad at z = 0
    std::string error;

    {
        std::ostringstream stl(std::ios::binary);
        check(wb::exportDocument(document, wb::ExportFormat::Stl, stl, &error),
              "the model exports to STL: " + error);
        const std::string bytes = stl.str();
        check(bytes.size() >= 84, "the STL carries its header and triangle count");
        if (bytes.size() >= 84) {
            const std::uint32_t triangles = readLittleEndian(bytes, 80);
            check(triangles == 2,
                  "a quad exports as two STL triangles, got " + std::to_string(triangles));
            check(bytes.size() == 84 + 50 * static_cast<std::size_t>(triangles),
                  "the STL is the size its triangle count says");

            double lowest[3] = {1e9, 1e9, 1e9};
            double highest[3] = {-1e9, -1e9, -1e9};
            for (std::uint32_t triangle = 0; triangle < triangles; ++triangle) {
                const std::size_t base = 84 + 50 * static_cast<std::size_t>(triangle);
                for (int corner = 0; corner < 3; ++corner) {
                    for (int axis = 0; axis < 3; ++axis) {
                        const double value =
                            readFloat(bytes, base + 12 + 4 * (corner * 3 + axis));
                        lowest[axis] = std::min(lowest[axis], value);
                        highest[axis] = std::max(highest[axis], value);
                    }
                }
            }
            check(near(lowest[0], 0.0) && near(highest[0], 2.0) && near(lowest[1], 0.0) &&
                      near(highest[1], 3.0) && near(lowest[2], 0.0) && near(highest[2], 0.0),
                  "the STL covers the face the model holds");
        }
    }

    {
        std::ostringstream obj;
        check(wb::exportDocument(document, wb::ExportFormat::Obj, obj, &error),
              "the model exports to OBJ: " + error);
        std::istringstream lines(obj.str());
        std::string line;
        int vertices = 0;
        int normals = 0;
        int faces = 0;
        double lowest[3] = {1e9, 1e9, 1e9};
        double highest[3] = {-1e9, -1e9, -1e9};
        while (std::getline(lines, line)) {
            std::istringstream parts(line);
            std::string kind;
            parts >> kind;
            if (kind == "v") {
                ++vertices;
                double values[3] = {0.0, 0.0, 0.0};
                parts >> values[0] >> values[1] >> values[2];
                for (int axis = 0; axis < 3; ++axis) {
                    lowest[axis] = std::min(lowest[axis], values[axis]);
                    highest[axis] = std::max(highest[axis], values[axis]);
                }
            } else if (kind == "vn") {
                ++normals;
            } else if (kind == "f") {
                ++faces;
            }
        }
        check(vertices == 6, "two OBJ triangles carry six corners, got " +
                                 std::to_string(vertices));
        check(normals == 2, "each OBJ triangle carries one normal, got " +
                                std::to_string(normals));
        check(faces == 2, "the OBJ holds two faces, got " + std::to_string(faces));
        check(near(lowest[0], 0.0) && near(highest[0], 2.0) && near(lowest[1], 0.0) &&
                  near(highest[1], 3.0) && near(lowest[2], 0.0) && near(highest[2], 0.0),
              "the OBJ covers the face the model holds");
    }

    {
        wb::Document empty;
        std::ostringstream nothing(std::ios::binary);
        check(!wb::exportDocument(empty, wb::ExportFormat::Stl, nothing, &error),
              "an empty model has nothing to export");
    }
}

/// A softened edge is written as the pair of vertices it runs between, because
/// the edge ids are assigned as the faces are rebuilt on load.
void softenedEdgeRoundTrips()
{
    const wb::Vec3 v[8] = {{0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {1.0, 1.0, 0.0}, {0.0, 1.0, 0.0},
                           {0.0, 0.0, 1.0}, {1.0, 0.0, 1.0}, {1.0, 1.0, 1.0}, {0.0, 1.0, 1.0}};
    wb::Document document;
    document.addFace({v[0], v[3], v[2], v[1]});
    document.addFace({v[4], v[5], v[6], v[7]});
    document.addFace({v[0], v[1], v[5], v[4]});
    document.addFace({v[1], v[2], v[6], v[5]});
    document.addFace({v[2], v[3], v[7], v[6]});
    document.addFace({v[3], v[0], v[4], v[7]});
    document.clearHistory();

    int edge = -1;
    for (int h = 0; h < document.mesh().halfEdgeCount(); ++h) {
        const wb::HalfEdge& half = document.mesh().halfEdges()[static_cast<std::size_t>(h)];
        if (half.next < 0) continue;
        const wb::Vec3 from = document.mesh().vertices()[static_cast<std::size_t>(half.origin)].position;
        const wb::Vec3 to = document.mesh()
                                .vertices()[static_cast<std::size_t>(
                                    document.mesh().halfEdges()[static_cast<std::size_t>(half.next)]
                                        .origin)]
                                .position;
        const bool wanted = near(from.x, 0.0) && near(from.y, 0.0) && near(from.z, 0.0) &&
                            near(to.x, 1.0) && near(to.y, 0.0) && near(to.z, 0.0);
        if (wanted) edge = h;
    }
    check(edge >= 0, "the box has the edge that will be softened");
    if (edge < 0) return;

    check(document.setEdgeSmoothing({edge}, true), "softening an edge is one edit");
    check(document.mesh().isEdgeSmooth(edge), "the edge is softened before the save");

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(document, stream, &error), "saving a softened edge: " + error);

    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "loading a softened edge: " + error);

    int loadedEdge = -1;
    for (int h = 0; h < loaded.mesh().halfEdgeCount(); ++h) {
        const wb::HalfEdge& half = loaded.mesh().halfEdges()[static_cast<std::size_t>(h)];
        if (half.next < 0) continue;
        const wb::Vec3 from = loaded.mesh().vertices()[static_cast<std::size_t>(half.origin)].position;
        const wb::Vec3 to = loaded.mesh()
                                .vertices()[static_cast<std::size_t>(
                                    loaded.mesh().halfEdges()[static_cast<std::size_t>(half.next)]
                                        .origin)]
                                .position;
        const bool wanted = near(from.x, 0.0) && near(from.y, 0.0) && near(from.z, 0.0) &&
                            near(to.x, 1.0) && near(to.y, 0.0) && near(to.z, 0.0);
        if (wanted) loadedEdge = h;
    }
    check(loadedEdge >= 0 && loaded.mesh().isEdgeSmooth(loadedEdge),
          "the softened edge comes back softened");
    check(loaded.mesh().smoothEdgeCount() == 1,
          "no other edge gained the flag, got " +
              std::to_string(loaded.mesh().smoothEdgeCount()));
    check(wb::triangulate(loaded.mesh()).lineVertexCount() ==
              wb::triangulate(document.mesh()).lineVertexCount(),
          "the reloaded edge is still not drawn");
}

/// A shape drawn across a solid's edge leaves an overhang on a non-manifold
/// edge. Saving and loading must rebuild that third face instead of refusing
/// the file, and keep the closed solid part closed.
/// A SketchUp file opens as a Workbench document: faces, a hole and its flat
/// material colour come across, a placed component becomes a Workbench
/// component, and inches become metres. A malformed file leaves the open
/// document alone.
void sketchUpImport()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "workbench_skp_import_test.skp";
    const std::filesystem::path badPath =
        std::filesystem::temp_directory_path() / "workbench_skp_import_bad.skp";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);
    std::filesystem::remove(badPath, ignored);

    try {
        auto builder = openskp::create();
        const int red = builder->add_material("Red", openskp::Color3{255, 0, 0});
        auto& post = builder->add_component_definition("Post");
        post.add_face({{0, 0, 0}, {10, 0, 0}, {10, 10, 0}, {0, 10, 0}});
        post.close();
        openskp::InstanceOptions placement;
        placement.translation = {50, 0, 0};
        builder->add_instance(post, placement);
        openskp::InstanceOptions secondPlacement;
        secondPlacement.translation = {80, 0, 0};
        secondPlacement.name = "Far post";
        builder->add_instance(post, secondPlacement);

        openskp::FaceOptions faceOptions;
        faceOptions.material = red;
        faceOptions.holes.push_back({{50, 50, 0}, {150, 50, 0}, {150, 150, 0}, {50, 150, 0}});
        builder->add_face({{0, 0, 0}, {200, 0, 0}, {200, 200, 0}, {0, 200, 0}}, faceOptions);
        builder->save(path);
    } catch (const std::exception& exception) {
        check(false, std::string("building a SketchUp fixture failed: ") + exception.what());
        return;
    }

    wb::Document loaded;
    std::string error;
    check(wb::loadSkpFile(loaded, path.string(), &error), "the SketchUp model loads: " + error);
    check(loaded.mesh().faceCount() == 2, "the SketchUp model has its wall and post faces, got " +
                                              std::to_string(loaded.mesh().faceCount()));
    check(loaded.components().size() == 1, "the placed SketchUp component comes across, got " +
                                               std::to_string(loaded.components().size()));
    if (loaded.components().size() == 1) {
        check(loaded.components().front().name == "Post", "the component keeps its name");
        check(loaded.componentFaces(loaded.components().front().id).size() == 1,
              "the component owns its placed face");
        check(loaded.componentInstanceCount(loaded.components().front().id) == 2,
              "two SketchUp placements of one definition become linked placements");
    }
    check(loaded.componentInstances().size() == 1,
          "the repeated SketchUp placement is imported as one linked placement");
    if (!loaded.componentInstances().empty()) {
        const auto& matrix = loaded.componentInstances().front().transform.matrix;
        check(near(matrix[3], 0.762),
              "the linked placement is relative to the first placement (30 in = 0.762 m)");
        check(loaded.componentInstances().front().name == "Far post",
              "the SketchUp instance name becomes the placement name");
    }

    bool foundPostCorner = false;
    bool foundWallCorner = false;
    for (const wb::Vertex& vertex : loaded.mesh().vertices()) {
        if (near(vertex.position.x, 1.27) && near(vertex.position.y, 0.0) &&
            near(vertex.position.z, 0.0))
            foundPostCorner = true;
        if (near(vertex.position.x, 0.0) && near(vertex.position.y, 0.0) &&
            near(vertex.position.z, 0.0))
            foundWallCorner = true;
    }
    check(foundWallCorner, "the wall keeps its world position in metres");
    check(foundPostCorner, "the component placement becomes metres (50 in = 1.27 m)");

    bool colored = false;
    for (int face = 0; face < loaded.mesh().faceCount(); ++face) {
        if (!loaded.mesh().hasFaceColor(face)) continue;
        const wb::Vec3 color = loaded.mesh().faceColor(face);
        if (near(color.x, 1.0) && near(color.y, 0.0) && near(color.z, 0.0)) colored = true;
    }
    check(colored, "the SketchUp material colour comes across as a flat face colour");
    bool hasHole = false;
    for (int face = 0; face < loaded.mesh().faceCount(); ++face)
        if (loaded.mesh().faceHasHoles(face)) hasHole = true;
    check(hasHole, "the SketchUp wall hole is imported as a Workbench opening");

    {
        std::FILE* file = std::fopen(badPath.string().c_str(), "wb");
        if (file) {
            std::fputs("not a sketchup model", file);
            std::fclose(file);
        }
        wb::Document existing;
        check(existing.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                                wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
              "a document exists before the bad import");
        check(!wb::loadSkpFile(existing, badPath.string(), &error),
              "a malformed SketchUp file is refused");
        check(existing.mesh().faceCount() == 1, "a refused SketchUp import leaves the document alone");
    }

    std::filesystem::remove(path, ignored);
    std::filesystem::remove(badPath, ignored);
}

/// Exporting to SketchUp and reading it back keeps holes, colours, groups,
/// component definitions and linked placements in the right places.
void sketchUpExportRoundTrips()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "workbench_skp_export_test.skp";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    wb::Document original;
    check(original.addFaceWithHoles(
              {wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(4.0, 0.0, 0.0),
               wb::Vec3(4.0, 4.0, 0.0), wb::Vec3(0.0, 4.0, 0.0)},
              {{wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(2.0, 1.0, 0.0),
                wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(1.0, 2.0, 0.0)}}),
          "the wall with a hole is built");
    check(original.addFace({wb::Vec3(0.0, 6.0, 0.0), wb::Vec3(2.0, 6.0, 0.0),
                            wb::Vec3(2.0, 7.0, 0.0), wb::Vec3(0.0, 7.0, 0.0)}),
          "the group face is built");
    check(original.addFace({wb::Vec3(6.0, 0.0, 0.0), wb::Vec3(8.0, 0.0, 0.0),
                            wb::Vec3(8.0, 1.0, 0.0), wb::Vec3(6.0, 1.0, 0.0)}),
          "the component face is built");
    check(original.setFaceColors({0}, wb::Vec3(1.0, 0.0, 0.0)), "the wall is red");
    check(original.setFaceColors({2}, wb::Vec3(0.0, 0.0, 1.0)), "the panel is blue");
    check(original.createGroup({1}, "Walls") > 0, "the wall piece is a group");
    const int panel = original.createComponent({2}, "Panel");
    check(panel > 0, "the panel is a component");
    const int placedPanel = original.addComponentInstance(panel, wb::Vec3(0.0, 3.0, 0.0));
    check(placedPanel > 0, "the panel has a linked placement");
    check(original.renameComponentInstance(placedPanel, "Side panel"),
          "the panel placement is named");

    std::string error;
    check(wb::exportSkpFile(original, path.string(), &error),
          "exporting to SketchUp succeeds: " + error);

    wb::Document loaded;
    check(wb::loadSkpFile(loaded, path.string(), &error),
          "the exported SketchUp file loads back: " + error);
    check(loaded.mesh().faceCount() == 3,
          "the exported faces come back once each, got " +
              std::to_string(loaded.mesh().faceCount()));
    check(loaded.groups().size() == 1 && loaded.groups().front().name == "Walls",
          "the group comes back with its name");
    check(loaded.components().size() == 1 && loaded.components().front().name == "Panel",
          "the component definition comes back with its name");
    check(loaded.componentInstances().size() == 1,
          "the linked placement comes back as a placement");
    if (!loaded.componentInstances().empty() && !loaded.components().empty()) {
        check(loaded.componentInstances().front().componentId == loaded.components().front().id,
              "the placement belongs to the rebuilt component");
        check(loaded.componentInstances().front().name == "Side panel",
              "the placement name survives the SketchUp round trip");
        check(loaded.componentInstanceCount(loaded.components().front().id) == 2,
              "the component counts its base and its linked placement");
        const auto& matrix = loaded.componentInstances().front().transform.matrix;
        check(near(matrix[7], 3.0),
              "the linked placement keeps its 3 m offset, got " + std::to_string(matrix[7]));
    }
    bool hasHole = false;
    for (int face = 0; face < loaded.mesh().faceCount(); ++face)
        if (loaded.mesh().faceHasHoles(face)) hasHole = true;
    check(hasHole, "the hole survives the SketchUp round trip");
    bool red = false;
    bool blue = false;
    for (int face = 0; face < loaded.mesh().faceCount(); ++face) {
        if (!loaded.mesh().hasFaceColor(face)) continue;
        const wb::Vec3 color = loaded.mesh().faceColor(face);
        if (near(color.x, 1.0) && near(color.y, 0.0) && near(color.z, 0.0)) red = true;
        if (near(color.x, 0.0) && near(color.y, 0.0) && near(color.z, 1.0)) blue = true;
    }
    check(red && blue, "the flat face colours survive the SketchUp round trip");
    std::string validation;
    check(loaded.mesh().validate(&validation),
          "the round-tripped mesh validates: " + validation);

    wb::Document empty;
    std::string emptyError;
    check(!wb::exportSkpFile(empty, path.string(), &emptyError) && !emptyError.empty(),
          "exporting an empty document is refused with a message");

    std::filesystem::remove(path, ignored);
}

/// Nested SketchUp component definitions import as nested Workbench
/// definitions: only each definition's own faces are baked, the first
/// occurrence becomes the base occurrence, and other placements keep their
/// relative transforms and names.
void sketchUpNestedImport()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "workbench_skp_nested_import.skp";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    try {
        auto builder = openskp::create();
        auto& bolt = builder->add_component_definition("Bolt");
        bolt.add_face({{0, 0, 0}, {10, 0, 0}, {10, 10, 0}, {0, 10, 0}});
        bolt.close();

        auto& bracket = builder->add_component_definition("Bracket");
        bracket.add_face({{20, 0, 0}, {30, 0, 0}, {30, 10, 0}, {20, 10, 0}});
        openskp::InstanceOptions baseBolt;
        baseBolt.name = "Base bolt";
        bracket.add_instance(bolt, baseBolt);
        openskp::InstanceOptions farBolt;
        farBolt.translation = {40, 0, 0};
        farBolt.name = "Far bolt";
        bracket.add_instance(bolt, farBolt);
        bracket.close();

        openskp::InstanceOptions firstBracket;
        firstBracket.translation = {100, 0, 0};
        builder->add_instance(bracket, firstBracket);
        openskp::InstanceOptions secondBracket;
        secondBracket.translation = {200, 0, 0};
        secondBracket.name = "Second bracket";
        builder->add_instance(bracket, secondBracket);

        builder->add_face({{0, 60, 0}, {200, 60, 0}, {200, 80, 0}, {0, 80, 0}});
        builder->save(path);
    } catch (const std::exception& exception) {
        check(false, std::string("building a nested SketchUp fixture failed: ") +
                        exception.what());
        return;
    }

    wb::Document loaded;
    std::string error;
    check(wb::loadSkpFile(loaded, path.string(), &error),
          "the nested SketchUp model loads: " + error);
    check(loaded.mesh().faceCount() == 3,
          "only each definition's own faces are baked, got " +
              std::to_string(loaded.mesh().faceCount()));
    check(loaded.components().size() == 2,
          "both nested component definitions come across, got " +
              std::to_string(loaded.components().size()));
    int boltId = -1;
    int bracketId = -1;
    for (const wb::Component& component : loaded.components()) {
        if (component.name == "Bolt") boltId = component.id;
        if (component.name == "Bracket") bracketId = component.id;
    }
    check(boltId > 0 && bracketId > 0, "the nested definition names come back");
    if (boltId > 0 && bracketId > 0) {
        check(loaded.componentFaces(boltId).size() == 1,
              "the bolt definition owns its own face");
        check(loaded.componentFaces(bracketId).size() == 1,
              "the bracket definition owns its own face");
        check(loaded.componentInstanceCount(boltId) == 2,
              "the bolt counts its base and its explicit nested placement");
        check(loaded.componentInstanceCount(bracketId) == 2,
              "the bracket counts its base and its top-level placement");
    }
    check(loaded.componentInstances().size() == 3,
          "the nested base, nested extra and top-level placement are kept, got " +
              std::to_string(loaded.componentInstances().size()));
    const wb::ComponentInstance* nestedBase = nullptr;
    const wb::ComponentInstance* nestedFar = nullptr;
    const wb::ComponentInstance* topLevel = nullptr;
    for (const wb::ComponentInstance& instance : loaded.componentInstances()) {
        if (instance.parentId == bracketId && instance.baseOccurrence)
            nestedBase = &instance;
        else if (instance.parentId == bracketId && !instance.baseOccurrence)
            nestedFar = &instance;
        else if (instance.parentId == -1)
            topLevel = &instance;
    }
    check(nestedBase != nullptr && nestedBase->componentId == boltId &&
              nestedBase->transform == wb::InstanceTransform::identity(),
          "the first nested occurrence becomes the base occurrence");
    check(nestedFar != nullptr && nestedFar->componentId == boltId &&
              near(nestedFar->transform.matrix[3], 40.0 * 0.0254) &&
              nestedFar->name == "Far bolt",
          "the repeated nested occurrence keeps its relative 40 in offset and name");
    check(topLevel != nullptr && topLevel->componentId == bracketId &&
              near(topLevel->transform.matrix[3], 100.0 * 0.0254) &&
              topLevel->name == "Second bracket",
          "the repeated top-level occurrence keeps its 100 in relative offset and name");

    // The baked base geometry sits where the first occurrences placed it.
    bool foundBoltCorner = false;
    bool foundBracketCorner = false;
    bool foundWallCorner = false;
    for (const wb::Vertex& vertex : loaded.mesh().vertices()) {
        if (near(vertex.position.x, 100.0 * 0.0254) && near(vertex.position.y, 0.0))
            foundBoltCorner = true;
        if (near(vertex.position.x, 120.0 * 0.0254) && near(vertex.position.y, 0.0))
            foundBracketCorner = true;
        if (near(vertex.position.x, 0.0) && near(vertex.position.y, 60.0 * 0.0254))
            foundWallCorner = true;
    }
    check(foundBoltCorner, "the child base geometry is baked at its first world position");
    check(foundBracketCorner, "the parent base geometry is baked at its first world position");
    check(foundWallCorner, "root faces stay at their world position");

    std::filesystem::remove(path, ignored);
}

/// Nested Workbench definitions, including an assembly with no faces of its
/// own, export into an ordered SketchUp definition graph and load back with
/// the same nesting, base occurrence and transforms.
void sketchUpNestedExportRoundTrips()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "workbench_skp_nested_export.skp";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    wb::Document original;
    check(original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                            wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the bolt face is built");
    check(original.addFace({wb::Vec3(5.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                            wb::Vec3(6.0, 1.0, 0.0), wb::Vec3(5.0, 1.0, 0.0)}),
          "the bracket face is built");
    const int bolt = original.createComponent({0}, "Bolt");
    const int bracket = original.createComponent({1}, "Bracket");
    check(bolt > 0 && bracket > 0, "the nested Workbench definitions exist");
    const int baseBolt = original.addNestedComponentInstance(
        bracket, bolt, wb::InstanceTransform::identity(), true);
    const int spareBolt = original.addNestedComponentInstance(
        bracket, bolt, wb::InstanceTransform::translated(wb::Vec3(2.0, 0.0, 0.0)));
    check(baseBolt > 0 && spareBolt > 0, "the bracket nests its bolt definition");
    check(original.renameComponentInstance(spareBolt, "Second bolt"),
          "the nested placement is named");
    const int assembly = original.createEmptyComponent("Assembly");
    check(assembly > 0, "the face-less assembly is created");
    const int inside = original.addNestedComponentInstance(
        assembly, bracket, wb::InstanceTransform::translated(wb::Vec3(0.0, 3.0, 0.0)));
    check(inside > 0, "the assembly nests a bracket");
    check(original.renameComponentInstance(inside, "Bracket inside"),
          "the assembly child placement is named");
    const int movedBracket = original.addComponentInstance(
        bracket, wb::InstanceTransform::translated(wb::Vec3(10.0, 0.0, 0.0)));
    check(movedBracket > 0, "the bracket gets a top-level placement");
    check(original.renameComponentInstance(movedBracket, "Moved bracket"),
          "the top-level bracket placement is named");
    const int rack = original.addComponentInstance(
        assembly, wb::InstanceTransform::translated(wb::Vec3(0.0, 20.0, 0.0)));
    check(rack > 0, "the assembly gets a top-level placement");
    check(original.renameComponentInstance(rack, "Rack"), "the assembly placement is named");

    std::string error;
    check(wb::exportSkpFile(original, path.string(), &error),
          "exporting nested components to SketchUp succeeds: " + error);

    // Inspect the SketchUp file directly before importing it back, so the
    // definition graph and root placements are checked independently.
    {
        try {
            openskp::SkpFile file = openskp::SkpFile::open(path);
            openskp::SkpModel parsed = file.parse();
            const openskp::Definition* parsedBolt = nullptr;
            const openskp::Definition* parsedBracket = nullptr;
            const openskp::Definition* parsedAssembly = nullptr;
            for (const auto& [id, definition] : parsed.definitions) {
                (void)id;
                if (definition.name == "Bolt") parsedBolt = &definition;
                if (definition.name == "Bracket") parsedBracket = &definition;
                if (definition.name == "Assembly") parsedAssembly = &definition;
            }
            check(parsedBolt && parsedBracket && parsedAssembly,
                  "the SketchUp file has all three nested definitions");
            if (parsedBolt && parsedBracket && parsedAssembly) {
                check(parsedBolt->faces.size() == 1 && parsedBolt->instances.empty(),
                      "the bolt definition has its face and no children");
                check(parsedBracket->faces.size() == 1 &&
                          parsedBracket->instances.size() == 2,
                      "the bracket definition has its face and both nested bolts");
                check(parsedAssembly->faces.empty() &&
                          parsedAssembly->instances.size() == 1,
                      "the assembly definition has no faces and one nested bracket");
                bool bracketBaseIdentity = false;
                bool bracketSecondOffset = false;
                for (const auto& instance : parsedBracket->instances) {
                    if (!instance.ref_idx || instance.matrix.size() < 12) continue;
                    if (parsed.definitions.at(*instance.ref_idx).name != "Bolt") continue;
                    if (instance.name == "Second bolt") {
                        bracketSecondOffset = near(instance.matrix[9], 2.0 / 0.0254, 1e-3);
                    } else {
                        bracketBaseIdentity = near(instance.matrix[9], 0.0, 1e-6) &&
                                              near(instance.matrix[10], 0.0, 1e-6) &&
                                              near(instance.matrix[11], 0.0, 1e-6);
                    }
                }
                check(bracketBaseIdentity && bracketSecondOffset,
                      "the bracket nests an identity base bolt and a 2 m offset bolt");
                const auto& rootInstances = parsed.root().instances;
                check(rootInstances.size() == 4,
                      "the root has implicit bracket/assembly bases and both top-level placements, got " +
                          std::to_string(rootInstances.size()));
            }
        } catch (const std::exception& exception) {
            check(false, std::string("reading back the exported SketchUp file failed: ") +
                            exception.what());
        }
    }

    wb::Document loaded;
    check(wb::loadSkpFile(loaded, path.string(), &error),
          "the exported nested SketchUp file loads back: " + error);
    check(loaded.mesh().faceCount() == 2,
          "each definition's own face comes back once, got " +
              std::to_string(loaded.mesh().faceCount()));
    check(loaded.components().size() == 3,
          "all three definitions come back through SketchUp, got " +
              std::to_string(loaded.components().size()));
    int loadedBolt = -1;
    int loadedBracket = -1;
    int loadedAssembly = -1;
    for (const wb::Component& component : loaded.components()) {
        if (component.name == "Bolt") loadedBolt = component.id;
        if (component.name == "Bracket") loadedBracket = component.id;
        if (component.name == "Assembly") loadedAssembly = component.id;
    }
    check(loadedBolt > 0 && loadedBracket > 0 && loadedAssembly > 0,
          "the nested definition names survive the SketchUp round trip");
    if (loadedBolt > 0 && loadedBracket > 0 && loadedAssembly > 0) {
        check(loaded.componentFaces(loadedAssembly).empty(),
              "the face-less assembly comes back empty");
        const wb::ComponentInstance* loadedBaseBolt = nullptr;
        const wb::ComponentInstance* loadedSecondBolt = nullptr;
        const wb::ComponentInstance* loadedInside = nullptr;
        const wb::ComponentInstance* loadedMoved = nullptr;
        const wb::ComponentInstance* loadedRack = nullptr;
        for (const wb::ComponentInstance& instance : loaded.componentInstances()) {
            if (instance.componentId == loadedBolt && instance.parentId == loadedBracket &&
                instance.baseOccurrence)
                loadedBaseBolt = &instance;
            else if (instance.componentId == loadedBolt &&
                     instance.parentId == loadedBracket && !instance.baseOccurrence)
                loadedSecondBolt = &instance;
            else if (instance.componentId == loadedBracket &&
                     instance.parentId == loadedAssembly)
                loadedInside = &instance;
            else if (instance.componentId == loadedBracket && instance.parentId == -1)
                loadedMoved = &instance;
            else if (instance.componentId == loadedAssembly && instance.parentId == -1)
                loadedRack = &instance;
        }
        const int instanceTotal = static_cast<int>(loaded.componentInstances().size());
        check(instanceTotal == 5,
              "the nested occurrences survive the SketchUp round trip, got " +
                  std::to_string(instanceTotal));
        check(loadedBaseBolt != nullptr,
              "the nested base occurrence is identified again");
        check(loadedSecondBolt != nullptr &&
                  near(loadedSecondBolt->transform.matrix[3], 2.0, 1e-6) &&
                  loadedSecondBolt->name == "Second bolt",
              "the second bolt keeps its relative offset and name");
        check(loadedInside != nullptr &&
                  near(loadedInside->transform.matrix[7], 3.0, 1e-6) &&
                  loadedInside->name == "Bracket inside",
              "the assembly's bracket keeps its offset and name");
        check(loadedMoved != nullptr &&
                  near(loadedMoved->transform.matrix[3], 10.0, 1e-6) &&
                  loadedMoved->name == "Moved bracket",
              "the top-level bracket keeps its offset and name");
        check(loadedRack != nullptr &&
                  near(loadedRack->transform.matrix[7], 20.0, 1e-6) &&
                  loadedRack->name == "Rack",
              "the top-level assembly keeps its offset and name");
    }
    std::string validation;
    check(loaded.mesh().validate(&validation),
          "the nested round-tripped mesh validates: " + validation);

    std::filesystem::remove(path, ignored);
}

void overhangRoundTrips()
{
    wb::Document original;
    check(original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                            wb::Vec3(2.0, 2.0, 0.0), wb::Vec3(0.0, 2.0, 0.0)}),
          "the plate is built");
    check(original.extrudeFace(0, 2.0) >= 0, "the box is built");
    check(original.addFace({wb::Vec3(0.5, 0.5, 2.0), wb::Vec3(1.5, 0.5, 2.0),
                            wb::Vec3(1.5, 2.5, 2.0), wb::Vec3(0.5, 2.5, 2.0)}),
          "the crossing shape is built");
    check(original.mesh().faceCount() == 8, "the overhang model has eight faces");
    original.clearHistory();

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(original, stream, &error), "saving an overhang: " + error);

    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "loading an overhang: " + error);
    check(loaded.mesh().faceCount() == original.mesh().faceCount(),
          "the overhang faces come back, got " +
              std::to_string(loaded.mesh().faceCount()));
    check(loaded.mesh().vertexCount() == original.mesh().vertexCount(),
          "the overhang vertices come back, got " +
              std::to_string(loaded.mesh().vertexCount()));

    int freeEdges = 0;
    int nonManifoldHalfEdges = 0;
    int solidFree = 0;
    for (int h = 0; h < loaded.mesh().halfEdgeCount(); ++h) {
        const wb::HalfEdge& edge = loaded.mesh().halfEdges()[h];
        const int faces = loaded.mesh().edgeFaceCount(h);
        if (faces > 2) ++nonManifoldHalfEdges;
        if (edge.twin >= 0) continue;
        ++freeEdges;
        if (loaded.mesh().faceCenter(edge.face).y <= 2.0 + 1e-9) ++solidFree;
    }
    check(nonManifoldHalfEdges == 3, "the loaded join edge carries three faces, got " +
                                         std::to_string(nonManifoldHalfEdges) + " half-edges");
    check(freeEdges == 4, "the overhang comes back with four free half-edges, got " +
                              std::to_string(freeEdges));
    check(solidFree == 0, "the loaded closed solid part stays closed, got " +
                              std::to_string(solidFree) + " free half-edges");
    std::string validation;
    check(loaded.mesh().validate(&validation), "the loaded overhang validates: " + validation);
}

/// Saved scenes (named camera views) round-trip at format version 20, and an
/// older document with no scene lines still loads with none.
void scenesRoundTrip()
{
    wb::Document original;
    original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 3.0, 0.0), wb::Vec3(0.0, 3.0, 0.0)});
    original.addFace({wb::Vec3(5.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                      wb::Vec3(6.0, 1.0, 0.0), wb::Vec3(5.0, 1.0, 0.0)});
    const int panel = original.createComponent({1}, "Panel");
    const int linked = original.addComponentInstance(panel, wb::Vec3(2.0, 0.0, 0.0));
    check(linked > 0, "a linked placement exists for hiding");
    check(original.hideComponentInstances({linked}), "a linked placement can be hidden");
    CameraView front;
    front.target = wb::Vec3(1.25, -2.5, 0.75);
    front.distance = 6.5;
    front.yaw = 0.42;
    front.pitch = -0.18;
    front.orthoHeight = 4.25;
    front.orthographic = true;
    CameraView back = front;
    back.orthographic = false;
    back.distance = 12.0;
    check(original.addScene("Front view", front) > 0, "a named scene is added");
    check(original.addScene("Back view", back) > 0, "a second scene is added");
    original.clearHistory();

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(original, stream, &error), "saving scenes succeeds: " + error);
    check(stream.str().find("workbench 22") != std::string::npos,
          "scenes are written at format version 22");
    check(stream.str().find("scene ") != std::string::npos,
          "a scene is written as its own line");
    check(stream.str().find("scenehidden ") != std::string::npos,
          "the scene's hidden placement is written");
    check(stream.str().find("\nhidden ") != std::string::npos,
          "the document's hidden placement is written");

    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "the scenes reopen: " + error);
    check(loaded.scenes().size() == 2, "both scenes come back");
    if (loaded.scenes().size() == 2) {
        const wb::Scene& first = loaded.scenes()[0];
        check(first.name == "Front view", "the first scene keeps its name");
        check(near(first.view.target.x, front.target.x) &&
                  near(first.view.target.y, front.target.y) &&
                  near(first.view.target.z, front.target.z),
              "the first scene keeps its target");
        check(near(first.view.distance, front.distance) && near(first.view.yaw, front.yaw) &&
                  near(first.view.pitch, front.pitch) &&
                  near(first.view.orthoHeight, front.orthoHeight) &&
                  first.view.orthographic == front.orthographic,
              "the first scene keeps its camera view and projection");
        check(loaded.scenes()[1].name == "Back view" &&
                  !loaded.scenes()[1].view.orthographic &&
                  near(loaded.scenes()[1].view.distance, back.distance),
              "the second scene keeps its own view");
        check(loaded.scenes()[0].hiddenInstances.size() == 1,
              "the scene keeps its hidden placement");
    }
    check(loaded.hiddenComponentInstances().size() == 1,
          "the document's hidden placement comes back");
    if (!loaded.hiddenComponentInstances().empty() && loaded.scenes().size() == 2)
        check(loaded.scenes()[0].hiddenInstances == loaded.hiddenComponentInstances(),
              "the scene's hidden placement matches the loaded placement");

    // A version 18 document has no scene lines and still loads with none.
    std::stringstream legacy("workbench 18\nvertex 0 0 0\nvertex 1 0 0\nvertex 1 1 0\n"
                             "vertex 0 1 0\nface 0 1 2 3\n");
    wb::Document old;
    check(wb::loadDocument(old, legacy, &error), "a version 18 file loads: " + error);
    check(old.scenes().empty(), "an older file has no scenes");

    // A scene line in a version 18 file is refused like any other new entry.
    std::stringstream tooOld("workbench 18\nscene 0 0 0 2 0 0 1 0 Front\n");
    wb::Document rejected;
    check(!wb::loadDocument(rejected, tooOld, &error),
          "a scene line in a version 18 file is refused");

    // Malformed scene lines are refused rather than loaded half-read.
    const char* badScenes[] = {
        "workbench 20\nscene 0 0 0 2 0 0\n",
        "workbench 20\nscene 0 0 0 2 0 0 1 2 Front\n",
        "workbench 20\nscene 0 0 0 2 0 0 1 0\n",
        "workbench 20\nscene 0 0 nan 2 0 0 1 0 Front\n",
        "workbench 20\nscenehidden 0\n",
        "workbench 19\nscenehidden 0\n",
        "workbench 20\nscene 0 0 0 2 0 0 1 0 Front\nscenehidden -1\n",
        "workbench 20\nhidden 0\n",
    };
    for (const char* text : badScenes) {
        std::stringstream input(text);
        wb::Document bad;
        check(!wb::loadDocument(bad, input, &error), "a malformed scene line is refused");
    }
}

void revisitedLoopsSplitIntoSimpleCycles()
{
    // A face in OpenSKP's coedge_orientation_regression fixture stores two
    // faces sharing edge B-C as one loop A B C D E B C: triangle A-B-C plus
    // quad B-C-D-E. The importer splits it into those two cycles.
    const std::vector<std::vector<int>> cycles = wb::splitRevisitedLoop({0, 1, 2, 3, 4, 1, 2});
    check(cycles.size() == 2, "a loop that revisits B and C splits into two cycles");
    if (cycles.size() == 2) {
        check(cycles[0] == std::vector<int>({1, 2, 3, 4}),
              "the first cycle is the B-C-D-E quad");
        check(cycles[1] == std::vector<int>({0, 1, 2}),
              "the second cycle is the A-B-C triangle");
    }
    check(wb::splitRevisitedLoop({0, 1, 2, 3}) == std::vector<std::vector<int>>({{0, 1, 2, 3}}),
          "a simple loop comes back unchanged");
    check(wb::splitRevisitedLoop({0, 1, 2, 1, 3}) == std::vector<std::vector<int>>({{0, 1, 3}}),
          "an out-and-back spur is dropped leaving the simple polygon");
}

/// Workbench's annotations, loose geometry and face/collection materials ride
/// through SketchUp export as native entities and a Workbench attribute
/// dictionary, and come back on import.
void sketchUpExtraDataRoundTrips()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "workbench_skp_extra_data_test.skp";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    wb::Document original;
    check(original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                            wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the finished face is built");
    check(original.setFaceFinishes({0}, wb::FaceFinish::Oak), "the face gets an oak finish");
    check(original.setFaceGrain(0, wb::Vec3(1.0, 0.0, 0.0)),
          "the face gets its own grain override");
    check(original.addFace({wb::Vec3(0.0, 5.0, 0.0), wb::Vec3(1.0, 5.0, 0.0),
                            wb::Vec3(1.0, 6.0, 0.0), wb::Vec3(0.0, 6.0, 0.0)}),
          "the group face is built");
    const int group = original.createGroup({1}, "Frame");
    check(group > 0 && original.setGroupGrain(group, wb::Vec3(0.0, 1.0, 0.0)),
          "the group gets a grain direction");
    check(original.addFace({wb::Vec3(5.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                            wb::Vec3(6.0, 1.0, 0.0), wb::Vec3(5.0, 1.0, 0.0)}),
          "the component face is built");
    const int component = original.createComponent({2}, "Post");
    check(component > 0 && original.setComponentGrain(component, wb::Vec3(0.0, 0.0, 1.0)),
          "the component gets a grain direction");
    check(original.addGuide(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0)),
          "the guide is added");
    check(original.addDimension(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                                wb::Vec3(0.0, 1.0, 0.0)),
          "the dimension is added");
    check(original.addText(wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 1.0, 0.0), "Leader label"),
          "the leader label is added");
    check(original.addText(wb::Vec3(2.0, 0.0, 0.0), "Plain label"),
          "the plain label is added");
    check(original.addEdge(wb::Vec3(0.0, 3.0, 0.0), wb::Vec3(2.0, 3.0, 0.0)),
          "the loose edge is added");
    check(original.addPoint(wb::Vec3(3.0, 3.0, 0.0)) >= 0, "the point is added");

    std::string error;
    check(wb::exportSkpFile(original, path.string(), &error),
          "exporting extra data to SketchUp succeeds: " + error);
    wb::Document loaded;
    check(wb::loadSkpFile(loaded, path.string(), &error),
          "the exported SketchUp file loads back: " + error);
    check(loaded.mesh().faceCount() == 3,
          "all three faces come back, got " + std::to_string(loaded.mesh().faceCount()));

    bool oak = false;
    bool faceGrain = false;
    for (int face = 0; face < loaded.mesh().faceCount(); ++face) {
        if (loaded.mesh().faceFinish(face) != wb::FaceFinish::Oak) continue;
        oak = true;
        const wb::Vec3 grain = loaded.faceGrainOverride(face);
        if (near(grain.x, 1.0) && near(grain.y, 0.0) && near(grain.z, 0.0)) faceGrain = true;
    }
    check(oak, "the face finish survives the SketchUp round trip");
    check(faceGrain, "the face grain override survives the SketchUp round trip");
    check(loaded.groups().size() == 1 && loaded.groups().front().name == "Frame",
          "the group comes back");
    if (loaded.groups().size() == 1) {
        const wb::Vec3 grain = loaded.groups().front().grain;
        check(near(grain.x, 0.0) && near(grain.y, 1.0) && near(grain.z, 0.0),
              "the group grain survives the SketchUp round trip");
    }
    check(loaded.components().size() == 1 && loaded.components().front().name == "Post",
          "the component comes back");
    if (loaded.components().size() == 1) {
        const wb::Vec3 grain = loaded.components().front().grain;
        check(near(grain.x, 0.0) && near(grain.y, 0.0) && near(grain.z, 1.0),
              "the component grain survives the SketchUp round trip");
    }

    check(loaded.guides().size() == 1, "the guide comes back");
    if (loaded.guides().size() == 1) {
        const wb::Segment& guide = loaded.guides().front();
        check(near(guide.a.x, 0.0) && near(guide.a.y, 0.0) && near(guide.b.x, 1.0),
              "the guide keeps its endpoints");
    }
    check(loaded.dimensions().size() == 1, "the dimension comes back");
    if (loaded.dimensions().size() == 1) {
        const wb::Dimension& dimension = loaded.dimensions().front();
        check(near(dimension.a.x, 0.0) && near(dimension.b.x, 1.0) &&
                  near(dimension.offset.y, 1.0),
              "the dimension keeps its anchors and offset");
    }
    check(loaded.texts().size() == 2, "both labels come back, got " +
                                         std::to_string(loaded.texts().size()));
    if (loaded.texts().size() == 2) {
        bool leader = false;
        bool plain = false;
        for (const wb::TextLabel& label : loaded.texts()) {
            if (label.text == "Leader label") {
                leader = label.hasLeader && near(label.anchor.x, 0.0) &&
                         near(label.anchor.y, 0.0) && near(label.position.x, 1.0) &&
                         near(label.position.y, 1.0);
            } else if (label.text == "Plain label") {
                plain = !label.hasLeader && near(label.position.x, 2.0) &&
                        near(label.position.y, 0.0);
            }
        }
        check(leader, "the leader label keeps its anchor and text position");
        check(plain, "the plain label keeps its position and has no leader");
    }
    check(loaded.points().size() == 1, "the point comes back");
    if (loaded.points().size() == 1) {
        const wb::Vec3 position = loaded.points().front().position;
        check(near(position.x, 3.0) && near(position.y, 3.0),
              "the point keeps its position");
    }
    check(loaded.looseEdges().size() == 1, "the loose edge comes back");
    if (loaded.looseEdges().size() == 1) {
        const wb::Segment& edge = loaded.looseEdges().front();
        check(near(edge.a.y, 3.0) && near(edge.b.x, 2.0),
              "the loose edge keeps its endpoints");
    }
    std::string validation;
    check(loaded.mesh().validate(&validation),
          "the extra-data round-tripped mesh validates: " + validation);

    std::filesystem::remove(path, ignored);
}

/// Soft and smooth SketchUp edges become Workbench's softened edges, so curved
/// surfaces shade smoothly and their edges are not drawn as hard corners.
void sketchUpImportKeepsSoftAndSmoothEdges()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "workbench_skp_smooth_edges.skp";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    try {
        auto builder = openskp::create();
        openskp::FaceOptions soft;
        soft.soft_edges = true;
        soft.smooth_edges = true;
        builder->add_face({{0, 0, 0}, {10, 0, 0}, {10, 10, 0}, {0, 10, 0}}, soft);
        openskp::FaceOptions hard;
        builder->add_face({{0, 60, 0}, {10, 60, 0}, {10, 70, 0}, {0, 70, 0}}, hard);
        builder->save(path);
    } catch (const std::exception& exception) {
        check(false, std::string("building the smooth-edge SketchUp fixture failed: ") +
                        exception.what());
        return;
    }

    wb::Document loaded;
    std::string error;
    check(wb::loadSkpFile(loaded, path.string(), &error),
          "the smooth-edge SketchUp model loads: " + error);
    check(loaded.mesh().faceCount() == 2,
          "both faces import, got " + std::to_string(loaded.mesh().faceCount()));
    check(loaded.mesh().smoothEdgeCount() == 4,
          "the four soft edges are marked smooth, got " +
              std::to_string(loaded.mesh().smoothEdgeCount()));
    int softFace = -1;
    int hardFace = -1;
    for (int face = 0; face < loaded.mesh().faceCount(); ++face) {
        const std::vector<int> loop = loaded.mesh().faceLoop(face);
        if (loop.empty()) continue;
        const wb::Vec3 center =
            loaded.mesh().vertices()[static_cast<std::size_t>(loop.front())].position;
        if (center.y < 0.5) softFace = face;
        else hardFace = face;
    }
    check(softFace >= 0 && hardFace >= 0, "both imported faces are found");
    if (softFace >= 0 && hardFace >= 0) {
        int softCount = 0;
        int hardCount = 0;
        for (int halfEdge = 0; halfEdge < loaded.mesh().halfEdgeCount(); ++halfEdge) {
            const wb::HalfEdge& edge =
                loaded.mesh().halfEdges()[static_cast<std::size_t>(halfEdge)];
            if (edge.next < 0 || !loaded.mesh().isEdgeSmooth(halfEdge)) continue;
            if (edge.face == softFace) ++softCount;
            if (edge.face == hardFace) ++hardCount;
        }
        check(softCount == 4, "all four edges of the soft face are smooth, got " +
                                  std::to_string(softCount));
        check(hardCount == 0, "the hard face keeps its hard edges, got " +
                                  std::to_string(hardCount));
    }
    std::string validation;
    check(loaded.mesh().validate(&validation),
          "the smooth-edge imported mesh validates: " + validation);

    std::filesystem::remove(path, ignored);
}

/// Two triangles forming one planar square through a soft/smooth diagonal are
/// merged back into one face, so hover and selection cover the whole square.
/// A hard diagonal or differently coloured halves stay separate.
void sketchUpImportMergesSmoothTriangles()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "workbench_skp_smooth_triangles.skp";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    try {
        auto builder = openskp::create();
        const int red = builder->add_material("Red", openskp::Color3{255, 0, 0});
        const int green = builder->add_material("Green", openskp::Color3{0, 255, 0});

        // Smooth diagonal square: two coplanar triangles with one soft diagonal.
        openskp::FaceOptions soft;
        soft.soft_edges = true;
        soft.smooth_edges = true;
        builder->add_face({{0, 0, 0}, {10, 0, 0}, {10, 10, 0}}, soft);
        builder->add_face({{0, 0, 0}, {10, 10, 0}, {0, 10, 0}});

        // Hard diagonal square: same geometry, but the halves stay separate.
        builder->add_face({{0, 60, 0}, {10, 60, 0}, {10, 70, 0}});
        builder->add_face({{0, 60, 0}, {10, 70, 0}, {0, 70, 0}});

        // Smooth diagonal but differently coloured halves: stay separate.
        openskp::FaceOptions redHalf;
        redHalf.soft_edges = true;
        redHalf.smooth_edges = true;
        redHalf.material = red;
        builder->add_face({{0, 120, 0}, {10, 120, 0}, {10, 130, 0}}, redHalf);
        openskp::FaceOptions greenHalf;
        greenHalf.material = green;
        builder->add_face({{0, 120, 0}, {10, 130, 0}, {0, 130, 0}}, greenHalf);
        builder->save(path);
    } catch (const std::exception& exception) {
        check(false, std::string("building the smooth-triangle SketchUp fixture failed: ") +
                        exception.what());
        return;
    }

    wb::Document loaded;
    std::string error;
    check(wb::loadSkpFile(loaded, path.string(), &error),
          "the triangulated SketchUp model loads: " + error);
    check(loaded.mesh().faceCount() == 5,
          "only the smooth same-colour pair merges, got " +
              std::to_string(loaded.mesh().faceCount()));
    int mergedFace = -1;
    for (int face = 0; face < loaded.mesh().faceCount(); ++face) {
        const std::vector<int> loop = loaded.mesh().faceLoop(face);
        if (loop.size() != 4) continue;
        const wb::Vec3& first = loaded.mesh().vertices()[loop.front()].position;
        if (first.y < 0.5) mergedFace = face;
    }
    check(mergedFace >= 0, "the smooth square imports as one four-corner face");
    int hardTriangles = 0;
    int colouredTriangles = 0;
    for (int face = 0; face < loaded.mesh().faceCount(); ++face) {
        if (loaded.mesh().faceLoop(face).size() != 3) continue;
        const wb::Vec3& first =
            loaded.mesh().vertices()[loaded.mesh().faceLoop(face).front()].position;
        if (first.y > 1.0 && first.y < 2.0) ++hardTriangles;
        if (first.y > 2.5) ++colouredTriangles;
    }
    check(hardTriangles == 2, "the hard-diagonal square keeps both triangles");
    check(colouredTriangles == 2, "the differently coloured pair keeps both triangles");
    std::string validation;
    check(loaded.mesh().validate(&validation),
          "the merged-triangle imported mesh validates: " + validation);

    std::filesystem::remove(path, ignored);
}

/// Nested SketchUp groups keep their hierarchy as Workbench component
/// definitions and nested placements instead of flattening into one face set;
/// a single top-level leaf group still comes across as a Workbench group.
void sketchUpGroupsKeepNesting()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "workbench_skp_group_nesting.skp";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    try {
        auto builder = openskp::create();
        openskp::DefinitionOptions innerOptions;
        innerOptions.is_group = true;
        auto& inner = builder->add_component_definition("Inner group", innerOptions);
        inner.add_face({{0, 0, 0}, {10, 0, 0}, {10, 10, 0}, {0, 10, 0}});
        inner.close();

        openskp::DefinitionOptions outerOptions;
        outerOptions.is_group = true;
        auto& outer = builder->add_component_definition("Outer group", outerOptions);
        outer.add_face({{0, 20, 0}, {10, 20, 0}, {10, 30, 0}, {0, 30, 0}});
        openskp::InstanceOptions child;
        child.translation = {100, 0, 0};
        child.name = "Inner group";
        outer.add_instance(inner, child);
        outer.close();

        openskp::DefinitionOptions leafOptions;
        leafOptions.is_group = true;
        auto& leaf = builder->add_component_definition("Leaf group", leafOptions);
        leaf.add_face({{0, 80, 0}, {10, 80, 0}, {10, 90, 0}, {0, 90, 0}});
        leaf.close();

        // All definitions must be created before any root instance is placed.
        openskp::InstanceOptions root;
        root.name = "Outer group";
        builder->add_instance(outer, root);
        openskp::InstanceOptions leafRoot;
        leafRoot.name = "Leaf group";
        builder->add_instance(leaf, leafRoot);
        builder->save(path);
    } catch (const std::exception& exception) {
        check(false, std::string("building the group nesting fixture failed: ") +
                        exception.what());
        return;
    }

    wb::Document loaded;
    std::string error;
    check(wb::loadSkpFile(loaded, path.string(), &error),
          "the nested-group SketchUp model loads: " + error);
    check(loaded.groups().size() == 1 && loaded.groups().front().name == "Leaf group",
          "the single top-level leaf group stays a Workbench group, got " +
              std::to_string(loaded.groups().size()));
    check(loaded.components().size() == 2,
          "the nested group tree becomes two component definitions, got " +
              std::to_string(loaded.components().size()));
    int outerId = -1;
    int innerId = -1;
    for (const wb::Component& component : loaded.components()) {
        if (component.name == "Outer group") outerId = component.id;
        if (component.name == "Inner group") innerId = component.id;
    }
    check(outerId > 0 && innerId > 0, "both nested group definitions keep their names");
    if (outerId > 0 && innerId > 0) {
        check(loaded.componentFaces(outerId).size() == 1,
              "the outer group owns its own face");
        check(loaded.componentFaces(innerId).size() == 1,
              "the inner group owns its own face");
        check(loaded.componentInstanceCount(outerId) == 1,
              "the outer group has only its base placement");
        check(loaded.componentInstances().size() == 1,
              "the nesting is kept as one placement, got " +
                  std::to_string(loaded.componentInstances().size()));
        if (!loaded.componentInstances().empty()) {
            const wb::ComponentInstance& nested = loaded.componentInstances().front();
            check(nested.parentId == outerId && nested.componentId == innerId &&
                      nested.baseOccurrence,
                  "the inner group is a nested placement of the outer group");
        }
    }
    check(loaded.mesh().faceCount() == 3,
          "all three group faces are imported once, got " +
              std::to_string(loaded.mesh().faceCount()));
    std::string validation;
    check(loaded.mesh().validate(&validation),
          "the nested-group mesh validates: " + validation);

    std::filesystem::remove(path, ignored);
}

/// Saved SketchUp scenes become Workbench scenes with the same camera
/// (perspective and parallel), and a textured face takes the texture's
/// average colour instead of the material tint.
void sketchUpScenesAndTextureAverage()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "workbench_skp_scenes.skp";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    try {
        auto builder = openskp::create();
        // 1x1 opaque PNG, RGB (200, 100, 50).
        const std::vector<unsigned char> png = {
            0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48,
            0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00,
            0x00, 0x1f, 0x15, 0xc4, 0x89, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x44, 0x41, 0x54, 0x78,
            0x9c, 0x63, 0x38, 0x91, 0x62, 0xf4, 0x1f, 0x00, 0x05, 0xb4, 0x02, 0x5e, 0x1f, 0x3a,
            0xfb, 0xcb, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82};
        openskp::TextureMaterialOptions texture;
        texture.width = 10.0;
        texture.height = 10.0;
        const int textureMaterial = builder->add_texture_material_bytes("Tile", png, texture);
        openskp::FaceOptions face;
        face.material = textureMaterial;
        builder->add_face({{0, 0, 0}, {10, 0, 0}, {10, 10, 0}, {0, 10, 0}}, face);

        openskp::SceneOptions front;
        front.eye = {0.0, -100.0, 0.0};
        front.target = {0.0, 0.0, 0.0};
        front.perspective = true;
        builder->add_scene("Front view", front);

        openskp::SceneOptions parallel;
        parallel.eye = {100.0, -100.0, 100.0};
        parallel.target = {0.0, 0.0, 0.0};
        parallel.perspective = false;
        parallel.ortho_height = 200.0;
        builder->add_scene("Parallel view", parallel);
        builder->save(path);
    } catch (const std::exception& exception) {
        check(false, std::string("building the scene fixture failed: ") + exception.what());
        return;
    }

    wb::Document loaded;
    std::string error;
    check(wb::loadSkpFile(loaded, path.string(), &error),
          "the scene SketchUp model loads: " + error);
    check(loaded.mesh().faceCount() == 1, "the textured face imports");
    if (loaded.mesh().faceCount() == 1) {
        check(loaded.mesh().hasFaceColor(0), "the textured face keeps a fallback colour");
        const wb::Vec3 color = loaded.mesh().faceColor(0);
        check(near(color.x, 200.0 / 255.0, 1e-6) && near(color.y, 100.0 / 255.0, 1e-6) &&
                  near(color.z, 50.0 / 255.0, 1e-6),
              "the textured face uses the texture average colour");
    }

    check(loaded.scenes().size() == 2,
          "both SketchUp scenes import, got " + std::to_string(loaded.scenes().size()));
    if (loaded.scenes().size() == 2) {
        const wb::Scene& front = loaded.scenes()[0];
        check(front.name == "Front view", "the first scene keeps its name");
        check(near(front.view.target.x, 0.0) && near(front.view.target.y, 0.0) &&
                  near(front.view.target.z, 0.0),
              "the front camera keeps its target");
        check(near(front.view.distance, 2.54, 1e-6), "the front camera keeps its distance");
        check(near(front.view.yaw, -1.5707963267948966, 1e-6),
              "the front camera keeps its direction");
        check(near(front.view.pitch, 0.0, 1e-6), "the front camera is level");
        check(!front.view.orthographic, "the front camera stays perspective");

        const wb::Scene& parallel = loaded.scenes()[1];
        check(parallel.name == "Parallel view", "the second scene keeps its name");
        check(near(parallel.view.distance, 2.54 * std::sqrt(3.0), 1e-6),
              "the parallel camera keeps its distance");
        check(near(parallel.view.yaw, -0.7853981633974483, 1e-6),
              "the parallel camera keeps its yaw");
        check(near(parallel.view.pitch, std::asin(1.0 / std::sqrt(3.0)), 1e-6),
              "the parallel camera keeps its pitch");
        check(parallel.view.orthographic, "the parallel camera stays orthographic");
        check(near(parallel.view.orthoHeight, 5.08, 1e-6),
              "the parallel camera keeps its visible height");
    }

    std::filesystem::remove(path, ignored);
}

/// Workbench scenes and hidden placements export as SketchUp pages and hidden
/// instances, including each scene's own hidden set, and come back on import.
void sketchUpExportRoundTripsScenesAndHidden()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "workbench_skp_export_scenes.skp";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    wb::Document original;
    original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                      wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)});
    const int panel = original.createComponent({0}, "Panel");
    const int copyA = original.addComponentInstance(panel, wb::Vec3(2.0, 0.0, 0.0));
    const int copyB = original.addComponentInstance(panel, wb::Vec3(4.0, 0.0, 0.0));
    check(original.renameComponentInstance(copyA, "Copy A") &&
              original.renameComponentInstance(copyB, "Copy B"),
          "the two placements are named");

    CameraView first;
    first.target = wb::Vec3(1.25, -2.5, 0.75);
    first.distance = 6.5;
    first.yaw = 0.42;
    first.pitch = -0.18;
    first.orthoHeight = first.distance;
    first.orthographic = false;
    CameraView second;
    second.target = wb::Vec3(-0.5, 1.0, 2.0);
    second.distance = 9.0;
    second.yaw = -2.1;
    second.pitch = 0.55;
    second.orthoHeight = 3.25;
    second.orthographic = true;

    check(original.setHiddenInstances({copyA}), "the first placement is hidden initially");
    check(original.addScene("First view", first) > 0, "the first scene is saved with copy A hidden");
    check(original.setHiddenInstances({copyB}), "only the second placement is hidden next");
    check(original.addScene("Second view", second) > 0,
          "the second scene is saved with copy B hidden");
    check(original.setHiddenInstances({copyA}), "the document returns to copy A hidden");
    original.clearHistory();

    std::string error;
    check(wb::exportSkpFile(original, path.string(), &error),
          "exporting scenes and hidden placements succeeds: " + error);

    try {
        openskp::SkpFile file = openskp::SkpFile::open(path);
        openskp::SkpModel parsed = file.parse();
        check(parsed.pages.size() == 2, "the SketchUp file stores both scenes");
        std::optional<openskp::EntityId> copyAPid;
        std::optional<openskp::EntityId> copyBPid;
        bool copyAHidden = false;
        bool copyBHidden = false;
        for (const auto& instance : parsed.root().instances) {
            if (instance.name == "Copy A") {
                copyAPid = instance.id;
                copyAHidden = instance.hidden;
            } else if (instance.name == "Copy B") {
                copyBPid = instance.id;
                copyBHidden = instance.hidden;
            }
        }
        check(copyAHidden && !copyBHidden,
              "the model-level hidden flag is written on the right placement");
        if (parsed.pages.size() == 2) {
            check(parsed.pages[0].name == "First view" &&
                      parsed.pages[1].name == "Second view",
                  "the SketchUp scenes keep their names and order");
            check(parsed.pages[0].hidden_entity_ids.size() == 1 && copyAPid &&
                      parsed.pages[0].hidden_entity_ids[0] == *copyAPid,
                  "the first scene hides copy A in SketchUp");
            check(parsed.pages[1].hidden_entity_ids.size() == 1 && copyBPid &&
                      parsed.pages[1].hidden_entity_ids[0] == *copyBPid,
                  "the second scene hides copy B in SketchUp");
            check(!parsed.pages[0].parallel,
                  "the first scene keeps perspective projection");
            check(parsed.pages[1].parallel &&
                      near(parsed.pages[1].ortho_height, 3.25 / 0.0254, 1e-4),
                  "the second scene keeps parallel projection and visible height");
        }
    } catch (const std::exception& exception) {
        check(false, std::string("reading back the exported scenes failed: ") +
                        exception.what());
    }

    wb::Document loaded;
    check(wb::loadSkpFile(loaded, path.string(), &error),
          "the exported scene file loads back: " + error);
    int loadedA = -1;
    int loadedB = -1;
    for (const wb::ComponentInstance& instance : loaded.componentInstances()) {
        if (instance.name == "Copy A") loadedA = instance.id;
        if (instance.name == "Copy B") loadedB = instance.id;
    }
    check(loadedA > 0 && loadedB > 0, "both named placements come back");
    if (loadedA > 0 && loadedB > 0) {
        check(loaded.isInstanceHidden(loadedA) && !loaded.isInstanceHidden(loadedB),
              "the document's hidden placement comes back");
    }
    check(loaded.scenes().size() == 2,
          "both scenes come back from SketchUp, got " + std::to_string(loaded.scenes().size()));
    if (loaded.scenes().size() == 2) {
        const wb::Scene& a = loaded.scenes()[0];
        const wb::Scene& b = loaded.scenes()[1];
        check(a.name == "First view" && b.name == "Second view", "the scene names come back");
        check(near(a.view.target.x, first.target.x, 1e-5) &&
                  near(a.view.target.y, first.target.y, 1e-5) &&
                  near(a.view.target.z, first.target.z, 1e-5) &&
                  near(a.view.distance, first.distance, 1e-5) &&
                  near(a.view.yaw, first.yaw, 1e-5) && near(a.view.pitch, first.pitch, 1e-5) &&
                  near(a.view.orthoHeight, first.orthoHeight, 1e-5) &&
                  !a.view.orthographic,
              "the first camera round-trips through SketchUp");
        check(near(b.view.target.x, second.target.x, 1e-5) &&
                  near(b.view.target.y, second.target.y, 1e-5) &&
                  near(b.view.target.z, second.target.z, 1e-5) &&
                  near(b.view.distance, second.distance, 1e-5) &&
                  near(b.view.yaw, second.yaw, 1e-5) && near(b.view.pitch, second.pitch, 1e-5) &&
                  near(b.view.orthoHeight, second.orthoHeight, 1e-5) &&
                  b.view.orthographic,
              "the second parallel camera round-trips through SketchUp");
        check(a.hiddenInstances == std::vector<int>{loadedA} &&
                  b.hiddenInstances == std::vector<int>{loadedB},
              "each scene restores its own hidden placement");
    }
    std::string validation;
    check(loaded.mesh().validate(&validation),
          "the scene/hidden round-trip mesh validates: " + validation);

    std::filesystem::remove(path, ignored);
}

/// A smoothed Workbench edge is written as a soft and smooth SketchUp edge and
/// survives exporting and importing again.
void sketchUpExportKeepsSoftenedEdges()
{
    const std::filesystem::path path =
        std::filesystem::temp_directory_path() / "workbench_skp_export_smooth.skp";
    std::error_code ignored;
    std::filesystem::remove(path, ignored);

    wb::Document original;
    check(original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.0, 1.0, 0.0),
                            wb::Vec3(0.0, 1.0, 1.0), wb::Vec3(0.0, 0.0, 1.0)}),
          "the vertical face is built");
    check(original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                            wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the floor face is built");
    int shared = -1;
    for (int halfEdge = 0; halfEdge < original.mesh().halfEdgeCount(); ++halfEdge) {
        if (original.mesh().edgeFaceCount(halfEdge) >= 2) {
            shared = halfEdge;
            break;
        }
    }
    check(shared >= 0, "the faces share an edge");
    if (shared >= 0) original.mesh().setEdgeSmooth(shared, true);

    std::string error;
    check(wb::exportSkpFile(original, path.string(), &error),
          "exporting smoothed edges to SketchUp succeeds: " + error);

    try {
        openskp::SkpFile file = openskp::SkpFile::open(path);
        openskp::SkpModel parsed = file.parse();
        int softSmooth = 0;
        for (const auto& [id, edge] : parsed.root().edges) {
            (void)id;
            if (edge.soft && edge.smooth) ++softSmooth;
        }
        check(softSmooth == 1,
              "the SketchUp file stores one soft and smooth edge, got " +
                  std::to_string(softSmooth));
        check(parsed.root().faces.size() == 2,
              "the two faces are still faces, got " +
                  std::to_string(parsed.root().faces.size()));
    } catch (const std::exception& exception) {
        check(false, std::string("reading back the smooth-edge export failed: ") +
                        exception.what());
    }

    wb::Document loaded;
    check(wb::loadSkpFile(loaded, path.string(), &error),
          "the exported smoothed-edge file loads back: " + error);
    check(loaded.mesh().faceCount() == 2,
          "the exported faces come back, got " +
              std::to_string(loaded.mesh().faceCount()));
    check(loaded.mesh().smoothEdgeCount() == 1,
          "the smoothed edge survives the round trip, got " +
              std::to_string(loaded.mesh().smoothEdgeCount()));
    std::string validation;
    check(loaded.mesh().validate(&validation),
          "the round-tripped smoothed-edge mesh validates: " + validation);

    std::filesystem::remove(path, ignored);
}

/// Annotations imported from a component definition or a group carry that
/// owner, survive `.wb` save/load, and export back inside the same SketchUp
/// definition (never at the root).
void nestedAnnotationsRoundTrip()
{
    const std::filesystem::path skpPath =
        std::filesystem::temp_directory_path() / "workbench_skp_nested_annotations.skp";
    const std::filesystem::path exportedPath =
        std::filesystem::temp_directory_path() / "workbench_skp_nested_annotations_out.skp";
    std::error_code ignored;
    std::filesystem::remove(skpPath, ignored);
    std::filesystem::remove(exportedPath, ignored);

    // A component holding a label, dimension and bounded guide, placed at a
    // translated position, plus a root leaf group holding its own annotations.
    try {
        auto builder = openskp::create();
        auto& panel = builder->add_component_definition("Panel");
        panel.add_face({{0, 0, 0}, {10, 0, 0}, {10, 10, 0}, {0, 10, 0}});
        panel.add_construction_line({0, 0, 0}, openskp::Point3{0, 0, 10});
        panel.add_dimension({0, 0, 0}, {10, 0, 0}, {0, 0, 5});
        openskp::TextOptions panelText;
        panelText.display_leader = true;
        panel.add_text("Panel label", {5, 5, 0}, {15, 15, 0}, panelText);
        panel.close();

        openskp::GroupOptions groupOptions;
        groupOptions.name = "Board";
        auto& board = builder->add_group(groupOptions);
        board.add_face({{0, 50, 0}, {10, 50, 0}, {10, 60, 0}, {0, 60, 0}});
        board.add_construction_line({0, 50, 1}, openskp::Point3{10, 50, 1});
        board.add_dimension({0, 50, 0}, {10, 50, 0}, {0, 0, 5});
        openskp::TextOptions boardText;
        boardText.display_leader = false;
        board.add_text("Board label", {5, 55, 0}, {5, 55, 0}, boardText);
        board.close();

        openskp::InstanceOptions placement;
        placement.name = "Panel placement";
        placement.translation = {100, 200, 0};
        builder->add_instance(panel, placement);
        builder->save(skpPath);
    } catch (const std::exception& exception) {
        check(false, std::string("building the nested-annotation fixture failed: ") +
                        exception.what());
        return;
    }

    wb::Document loaded;
    std::string error;
    check(wb::loadSkpFile(loaded, skpPath.string(), &error),
          "the nested-annotation model loads: " + error);
    check(loaded.components().size() == 1, "the component definition imports");
    check(loaded.groups().size() == 1, "the leaf group imports");
    check(loaded.texts().size() == 2, "both nested labels import, got " +
                                         std::to_string(loaded.texts().size()));
    check(loaded.dimensions().size() == 2, "both nested dimensions import, got " +
                                              std::to_string(loaded.dimensions().size()));
    check(loaded.guides().size() == 2, "both nested guides import, got " +
                                          std::to_string(loaded.guides().size()));

    const int componentId = loaded.components().empty() ? -1 : loaded.components().front().id;
    const int groupId = loaded.groups().empty() ? -1 : loaded.groups().front().id;
    int componentLabels = 0;
    int groupLabels = 0;
    for (const wb::TextLabel& label : loaded.texts()) {
        if (label.owner.kind == wb::AnnotationOwner::Kind::Component &&
            label.owner.id == componentId) {
            ++componentLabels;
            check(label.text == "Panel label", "the component label keeps its text");
            // Local (5,5,0) + leader (15,15,0) = (20,20,0) in, shifted by the
            // placement (100,200,0) in and converted to metres.
            check(near(label.position.x, 120.0 * 0.0254, 1e-6) &&
                      near(label.position.y, 220.0 * 0.0254, 1e-6),
                  "the component label is transformed by the definition placement");
            check(label.hasLeader && near(label.anchor.x, 105.0 * 0.0254, 1e-6) &&
                      near(label.anchor.y, 205.0 * 0.0254, 1e-6),
                  "the component label leader anchor is transformed too");
        } else if (label.owner.kind == wb::AnnotationOwner::Kind::Group &&
                   label.owner.id == groupId) {
            ++groupLabels;
            check(label.text == "Board label", "the group label keeps its text");
            check(near(label.position.x, 5.0 * 0.0254, 1e-6) &&
                      near(label.position.y, 55.0 * 0.0254, 1e-6),
                  "the group label sits at the transformed anchor");
        }
    }
    check(componentLabels == 1, "one label is owned by the component");
    check(groupLabels == 1, "one label is owned by the group");
    for (const wb::Dimension& dimension : loaded.dimensions()) {
        if (dimension.owner.kind == wb::AnnotationOwner::Kind::Component) {
            check(dimension.owner.id == componentId,
                  "the dimension is owned by the component");
            check(near(dimension.a.x, 100.0 * 0.0254, 1e-6) &&
                      near(dimension.a.y, 200.0 * 0.0254, 1e-6) &&
                      near(dimension.offset.z, 5.0 * 0.0254, 1e-6),
                  "the component dimension anchors and offset are transformed");
        } else {
            check(dimension.owner.kind == wb::AnnotationOwner::Kind::Group &&
                      dimension.owner.id == groupId,
                  "the dimension is owned by the group");
        }
    }
    for (const wb::Segment& guide : loaded.guides()) {
        if (guide.owner.kind == wb::AnnotationOwner::Kind::Component) {
            check(guide.owner.id == componentId, "the guide is owned by the component");
            check(near(guide.a.x, 100.0 * 0.0254, 1e-6) &&
                      near(guide.b.z, 10.0 * 0.0254, 1e-6),
                  "the component guide endpoints are transformed");
        } else {
            check(guide.owner.kind == wb::AnnotationOwner::Kind::Group &&
                      guide.owner.id == groupId,
                  "the guide is owned by the group");
            check(near(guide.a.y, 50.0 * 0.0254, 1e-6) &&
                      near(guide.b.x, 10.0 * 0.0254, 1e-6),
                  "the group guide endpoints keep their position");
        }
    }

    // The ownership survives the Workbench format as well.
    {
        std::stringstream stream;
        check(wb::saveDocument(loaded, stream, &error), "saving owned annotations: " + error);
        check(stream.str().find("workbench 22") != std::string::npos &&
                  stream.str().find("owner text") != std::string::npos,
              "annotations are written with owners at format version 22");
        wb::Document reloaded;
        check(wb::loadDocument(reloaded, stream, &error),
              "loading owned annotations: " + error);
        check(reloaded.texts().size() == 2 && reloaded.dimensions().size() == 2 &&
                  reloaded.guides().size() == 2,
              "the owned annotations come back from .wb");
        if (reloaded.texts().size() == 2) {
            check(reloaded.texts()[0].owner == loaded.texts()[0].owner &&
                      reloaded.texts()[1].owner == loaded.texts()[1].owner,
                  "the annotation owners come back from .wb");
        }
        // A malformed owner line is refused without touching an open document.
        std::stringstream badStream("workbench 22\nowner text 0 group 3\n");
        wb::Document untouched;
        untouched.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                           wb::Vec3(1.0, 1.0, 0.0)});
        std::string badError;
        check(!wb::loadDocument(untouched, badStream, &badError),
              "an owner line with no annotation is refused");
        check(untouched.mesh().faceCount() == 1,
              "the refused owner line leaves the open document untouched");
    }

    // Exporting writes the annotations inside their definitions and not at the root.
    check(wb::exportSkpFile(loaded, exportedPath.string(), &error),
          "exporting owned annotations succeeds: " + error);
    try {
        openskp::SkpFile file = openskp::SkpFile::open(exportedPath);
        openskp::SkpModel parsed = file.parse();
        check(parsed.root().texts.empty() && parsed.root().dimensions.empty() &&
                  parsed.root().construction_lines.empty() &&
                  parsed.root().construction_points.empty(),
              "owned annotations are not written at the SketchUp root");
        int definitionTexts = 0;
        int definitionDimensions = 0;
        int definitionGuides = 0;
        for (const auto& [definitionId, definition] : parsed.definitions) {
            (void)definitionId;
            definitionTexts += static_cast<int>(definition.texts.size());
            definitionDimensions += static_cast<int>(definition.dimensions.size());
            definitionGuides += static_cast<int>(definition.construction_lines.size());
        }
        check(definitionTexts == 2 && definitionDimensions == 2 && definitionGuides == 2,
              "the exported definitions hold both labels, dimensions and guides");
    } catch (const std::exception& exception) {
        check(false, std::string("reading back the nested-annotation export failed: ") +
                        exception.what());
    }

    wb::Document reimported;
    check(wb::loadSkpFile(reimported, exportedPath.string(), &error),
          "the exported nested annotations load back: " + error);
    check(reimported.texts().size() == 2 && reimported.dimensions().size() == 2 &&
              reimported.guides().size() == 2,
          "the nested annotations survive the SketchUp round trip");
    std::string validation;
    check(reimported.mesh().validate(&validation),
          "the nested-annotation round-trip mesh validates: " + validation);

    std::filesystem::remove(skpPath, ignored);
    std::filesystem::remove(exportedPath, ignored);
}

/// Board tags and repeated-joint pitch are tool metadata on groups. They must
/// survive a save so cut boards remain recognised and can still seat by half
/// pitch after reload, while older files and malformed entries stay harmless.
void boardMetadataRoundTrips()
{
    wb::Document original;
    const int board = original.addBoard(wb::Vec3(0.0, 0.0, 0.0), 1.0, 0.05, 0.10,
                                        "Dovetail board");
    check(board > 0, "the board is placed");
    int top = -1;
    for (int face = 0; face < original.mesh().faceCount(); ++face)
        if (original.mesh().faceNormal(face).z > 0.99) top = face;
    check(top >= 0, "the board has a top face");
    const std::vector<wb::Vec3> cut = {
        {0.2, 0.02, 0.05}, {0.6, 0.02, 0.05}, {0.6, 0.08, 0.05}, {0.2, 0.08, 0.05}};
    check(original.cutJoint(top, cut, 0.01) >= 0, "the board takes a cut");
    check(original.mesh().faceCount() > 6,
          "the cut makes the board no longer a plain six-face box");
    check(original.groups().front().isBoard, "the Add Board tag stays set after the cut");
    check(original.setGroupJointPitch(board, 0.04), "the board records its joint pitch");
    original.clearHistory();

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(original, stream, &error), "saving board metadata succeeds: " + error);
    const std::string text = stream.str();
    check(text.find("workbench 22") != std::string::npos,
          "board metadata is written at format version 22");
    check(text.find("\nboard 1\n") != std::string::npos, "the board tag is written on its group");
    check(text.find("\njointpitch ") != std::string::npos,
          "the joint pitch is written on its group");

    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "the board metadata reopens: " + error);
    check(loaded.groups().size() == 1 && loaded.groups().front().isBoard,
          "the cut board keeps its Add Board tag after reload");
    if (loaded.groups().size() == 1) {
        check(near(loaded.groups().front().jointPitch, 0.04, 1e-12),
              "the repeated-joint pitch comes back in metres");
        const wb::BoardShape shape = wb::boardShapeForGroup(loaded, loaded.groups().front().id);
        check(shape.valid && near(shape.halfPitch, 0.02, 1e-12),
              "the reloaded cut board is recognised with its joint half pitch");
    }

    wb::Document undoable;
    const int undoBoard = undoable.addBoard(wb::Vec3(0.0, 0.0, 0.0), 1.0, 0.05, 0.10, "Tagged");
    check(undoBoard > 0 && undoable.groups().front().isBoard, "a placed board starts tagged");
    undoable.clearHistory();
    check(undoable.setGroupBoardTag(undoBoard, false), "the board tag can be cleared");
    check(undoable.undo() && undoable.groups().front().isBoard,
          "undo restores the board tag");
    check(undoable.redo() && !undoable.groups().front().isBoard,
          "redo clears the board tag again");

    struct BadCase {
        const char* text;
        const char* what;
    };
    const BadCase badCases[] = {
        {"workbench 21\ngroup 0 Board\nboard 1\n", "a board tag in an older file is refused"},
        {"workbench 22\nboard 1\n", "a board tag with no group is refused"},
        {"workbench 22\ngroup 0 Board\nboard 2\n", "an invalid board tag value is refused"},
        {"workbench 22\ngroup 0 Board\njointpitch -1\n",
         "a negative joint pitch is refused"},
        {"workbench 22\ncomponent 0 Part\njointpitch 0.04\n",
         "a joint pitch on a component is refused"},
    };
    for (const BadCase& badCase : badCases) {
        std::stringstream badStream(badCase.text);
        wb::Document untouched;
        untouched.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                           wb::Vec3(1.0, 1.0, 0.0)});
        std::string badError;
        check(!wb::loadDocument(untouched, badStream, &badError), badCase.what);
        check(untouched.mesh().faceCount() == 1,
              "a refused board metadata load leaves the open document untouched");
    }
}

/// Autosave recovery snapshots live apart from the user's document, round-trip
/// the model, and a malformed snapshot is refused without touching an open
/// document or being deleted behind the user's back.
void recoverySnapshotsRoundTrip()
{
    const std::filesystem::path directory =
        std::filesystem::temp_directory_path() / "workbench_recovery_test";
    std::error_code ignored;
    std::filesystem::remove_all(directory, ignored);

    wb::Document original;
    check(original.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                            wb::Vec3(1.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the recovery document has a face");
    check(original.addText(wb::Vec3(0.5, 0.5, 0.0), "Unsaved label"),
          "the recovery document has a label");

    std::string error;
    const std::string projectPath = "/tmp/workbench_recovery_project.wb";
    check(wb::writeRecoverySnapshot(original, directory.string(), projectPath, &error),
          "writing a recovery snapshot succeeds: " + error);
    check(!std::filesystem::exists(projectPath),
          "writing a recovery snapshot does not create the project file");
    std::vector<wb::RecoverySnapshot> snapshots = wb::findRecoverySnapshots(directory.string());
    check(snapshots.size() == 1, "the written snapshot is found, got " +
                                         std::to_string(snapshots.size()));
    if (!snapshots.empty()) {
        check(snapshots.front().originalPath == projectPath,
              "the snapshot remembers the original project path");
        check(snapshots.front().snapshotPath ==
                  wb::recoverySnapshotPath(directory.string(), projectPath),
              "the snapshot path is derived from the original path");
        wb::Document loaded;
        check(wb::loadRecoverySnapshot(snapshots.front(), loaded, &error),
              "the recovery snapshot loads: " + error);
        check(loaded.mesh().faceCount() == 1 && loaded.texts().size() == 1 &&
                  loaded.texts().front().text == "Unsaved label",
              "the recovery snapshot keeps the model");
    }

    // An untitled document has no file path, yet still gets one recovery slot.
    check(wb::writeRecoverySnapshot(original, directory.string(), "", &error),
          "an untitled recovery snapshot writes");
    snapshots = wb::findRecoverySnapshots(directory.string());
    check(snapshots.size() == 2, "both the named and untitled snapshots are found");
    bool hasUntitled = false;
    for (const wb::RecoverySnapshot& snapshot : snapshots)
        if (snapshot.originalPath.empty()) hasUntitled = true;
    check(hasUntitled, "the untitled snapshot is recognised");

    check(wb::clearRecoverySnapshot(directory.string(), projectPath),
          "clearing the named snapshot succeeds");
    check(wb::findRecoverySnapshots(directory.string()).size() == 1,
          "only the untitled snapshot remains after clearing the named one");
    check(wb::clearRecoverySnapshot(directory.string(), ""),
          "clearing the untitled snapshot succeeds");
    check(wb::findRecoverySnapshots(directory.string()).empty(),
          "no snapshots remain after clearing both");

    // A malformed snapshot is listed so it can be reported, but loading refuses
    // safely and leaves the open document untouched.
    const std::string badPath = wb::recoverySnapshotPath(directory.string(), "/broken.wb");
    {
        std::ofstream bad(badPath, std::ios::binary | std::ios::trunc);
        bad << "this is not a workbench document\n";
    }
    {
        std::filesystem::path metadata(badPath);
        metadata.replace_extension(".path");
        std::ofstream meta(metadata, std::ios::binary | std::ios::trunc);
        meta << "/broken.wb";
    }
    snapshots = wb::findRecoverySnapshots(directory.string());
    check(snapshots.size() == 1, "the malformed snapshot is still listed");
    if (!snapshots.empty()) {
        wb::Document keep;
        keep.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                      wb::Vec3(2.0, 2.0, 0.0)});
        wb::Document untouched = keep;
        std::string badError;
        check(!wb::loadRecoverySnapshot(snapshots.front(), untouched, &badError),
              "a malformed recovery snapshot is refused");
        check(untouched.mesh().faceCount() == keep.mesh().faceCount(),
              "a refused recovery snapshot leaves the open document untouched");
        check(std::filesystem::exists(badPath),
              "a malformed snapshot file is kept rather than silently deleted");
        wb::removeRecoverySnapshot(snapshots.front());
        check(wb::findRecoverySnapshots(directory.string()).empty(),
              "removing a snapshot deletes its files");
    }

    std::filesystem::remove_all(directory, ignored);
}

/// A file saved while Alt-copy wrote two markers on one spot still opens: the
/// extra point line is redundant and the first marker is kept.
void duplicatePointLinesLoadAsOne()
{
    wb::Document original;
    original.addPoint(wb::Vec3(2.0, 1.0, 0.0));
    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(original, stream, &error), "saving a point succeeds: " + error);
    std::string text = stream.str();
    const std::size_t at = text.find("point ");
    check(at != std::string::npos, "the saved file holds a point line");
    if (at == std::string::npos) return;
    const std::size_t end = text.find('\n', at);
    check(end != std::string::npos, "the point line ends");
    if (end == std::string::npos) return;
    text.insert(end + 1, text.substr(at, end - at + 1));
    std::stringstream repaired(text);
    wb::Document loaded;
    check(wb::loadDocument(loaded, repaired, &error), "a duplicate point loads: " + error);
    check(loaded.points().size() == 1,
          "the duplicate point is dropped, got " + std::to_string(loaded.points().size()));
}

int main()
{
    roundTrip();
    holesRoundTrip();
    malformedFilesAreRefused();
    componentsRoundTrip();
    componentInstancesRoundTrip();
    nestedComponentsRoundTrip();
    grainRoundTrips();
    faceGrainRoundTrips();
    scenesRoundTrip();
    volumeStandingOnAFaceRoundTrips();
    olderFilesStillLoad();
    accentedPathRoundTrips();
    aFailedSaveKeepsTheOldFile();
    aFailedExportKeepsTheOldFile();
    unloadableValuesAreRefused();
    exportRoundTrips();
    outlineExportRoundTrips();
    softenedEdgeRoundTrips();
    overhangRoundTrips();
    sketchUpImport();
    revisitedLoopsSplitIntoSimpleCycles();
    sketchUpNestedImport();
    sketchUpExportRoundTrips();
    sketchUpNestedExportRoundTrips();
    sketchUpExtraDataRoundTrips();
    sketchUpImportKeepsSoftAndSmoothEdges();
    sketchUpImportMergesSmoothTriangles();
    sketchUpGroupsKeepNesting();
    sketchUpScenesAndTextureAverage();
    sketchUpExportRoundTripsScenesAndHidden();
    sketchUpExportKeepsSoftenedEdges();
    nestedAnnotationsRoundTrip();
    boardMetadataRoundTrips();
    recoverySnapshotsRoundTrip();
    duplicatePointLinesLoadAsOne();

    if (g_failures == 0) {
    std::printf("io_test: all checks passed\n");
        return 0;
    }
    std::printf("io_test: %d failure(s)\n", g_failures);
    return 1;
}
