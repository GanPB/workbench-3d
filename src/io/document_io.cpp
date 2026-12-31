#include "document_io.h"
#include "atomic_file.h"

#include <filesystem>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <sstream>
#include <vector>

#include "model/document.h"

namespace wb {
namespace {

// 6 adds the leader line's start as a second point on a text entry; 7 adds the
// per-face finish, written as `facefinish <face> wood` (or brick/concrete);
// 8 adds the brick and concrete surfaces; 9 names the wood species; 10 adds the
// pattern finishes; 11 adds softened edges, written as `smooth <a> <b>` with the
// two file vertex indices the edge runs between; 12 adds the dotted guide, a
// protractor's angle line written as `guide-dotted <a> <b>`; 13 adds the stored
// grain direction, written as `grain <x> <y> <z>` on the line after the group or
// component it belongs to; 14 adds a measured dimension, written as
// `dimension <a> <b> <offset>` with both anchors and the lift of its line; 15
// adds a per-face grain override, written as `facegrain <face> <x> <y> <z>`; 16
// adds linked component placements, written as `instance <componentOrdinal> <12>
// matrix values` (a row-major 3x4 placement of a component definition); 17 adds
// an optional placement name after those twelve values on the instance line; 18
// stores nested placements, writing `instance <componentOrdinal> <parentOrdinal|
// -1> <base 0|1> <12 matrix values> [name...]`, and lets an assembly definition
// with no faces of its own be written as `component - <name>`; 19 adds saved
// scenes, written as `scene <x> <y> <z> <distance> <yaw> <pitch> <orthoHeight>
// <ortho 0|1> <name>`; 20 adds hidden placements, written as
// `scenehidden <instance line>` after a scene and `hidden <instance line>` for
// the document, where the ordinal is the 0-based index of the written instance
// line; 21 adds annotation ownership, written as
// `owner <annotation kind> <index> <group|component> <ordinal>` where the index
// is into that kind's annotation list and the ordinal is the collection's place
// among the written `group` or `component` lines; 22 adds board metadata after
// a group line, written as `board 1` for the Add Board tag and `jointpitch
// <pitch>` for a repeated joint pattern's pitch, both in metres.
constexpr int kFormatVersion = 22;

/// The path handed in is UTF-8, which is what QString::toStdString() produces.
/// Building the filesystem path from char8_t keeps that meaning on Windows too,
/// where a narrow std::string would otherwise be read in the ANSI code page and
/// a document under an accented name could not be opened.
std::filesystem::path fromUtf8(const std::string& text)
{
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

std::string cleanText(const std::string& text)
{
    std::string cleaned = text;
    for (char& character : cleaned) {
        if (character == '\n' || character == '\r' || character == '\t') character = ' ';
    }
    return cleaned;
}

std::string trimLeft(const std::string& text)
{
    const std::size_t first = text.find_first_not_of(' ');
    return first == std::string::npos ? std::string() : text.substr(first);
}

bool parsePoint(std::istringstream& line, Vec3* point)
{
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    if (!(line >> x >> y >> z)) return false;
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return false;
    *point = Vec3(x, y, z);
    return true;
}

bool atEnd(std::istringstream& line)
{
    line >> std::ws;
    return line.eof();
}

/// A planar polygon with real area, i.e. one the kernel can honestly store.
/// Newell's method gives the normal, including for a winding that is not flat.
bool usableFace(const std::vector<Vec3>& polygon)
{
    Vec3 normal(0.0);
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Vec3& current = polygon[i];
        const Vec3& next = polygon[(i + 1) % polygon.size()];
        normal.x += (current.y - next.y) * (current.z + next.z);
        normal.y += (current.z - next.z) * (current.x + next.x);
        normal.z += (current.x - next.x) * (current.y + next.y);
    }
    if (glm::length(normal) <= kGeometryEpsilon) return false;

    const Vec3 unit = glm::normalize(normal);
    const Vec3& origin = polygon.front();
    for (const Vec3& point : polygon) {
        if (std::abs(glm::dot(point - origin, unit)) > 1e-6) return false;
    }
    return true;
}

}  // namespace

bool saveDocument(const Document& document, std::ostream& out, std::string* error)
{
    const auto fail = [error](const std::string& message) {
        if (error) *error = message;
        return false;
    };

    // The reader refuses a non-finite number and a blank text label, so the
    // writer refuses them too: a save that succeeds must load back.
    const auto finite = [](const Vec3& point) {
        return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
    };
    const auto visibleText = [](const std::string& text) {
        for (char character : text) {
            if (character != ' ' && character != '\t' && character != '\n' && character != '\r')
                return true;
        }
        return false;
    };
    const auto finiteView = [](const CameraView& view) {
        return std::isfinite(view.target.x) && std::isfinite(view.target.y) &&
               std::isfinite(view.target.z) && std::isfinite(view.distance) &&
               std::isfinite(view.yaw) && std::isfinite(view.pitch) &&
               std::isfinite(view.orthoHeight);
    };
    for (const Vertex& vertex : document.mesh().vertices())
        if (!finite(vertex.position)) return fail("The document holds a vertex that cannot be saved.");
    for (const Segment& line : document.looseEdges())
        if (!finite(line.a) || !finite(line.b))
            return fail("The document holds a line that cannot be saved.");
    for (const Segment& guide : document.guides())
        if (!finite(guide.a) || !finite(guide.b))
            return fail("The document holds a guide that cannot be saved.");
    for (const Dimension& dimension : document.dimensions())
        if (!finite(dimension.a) || !finite(dimension.b) || !finite(dimension.offset))
            return fail("The document holds a dimension that cannot be saved.");
    for (const PointMarker& marker : document.points())
        if (!finite(marker.position))
            return fail("The document holds a point that cannot be saved.");
    for (const TextLabel& label : document.texts()) {
        if (!finite(label.position) || !finite(label.anchor))
            return fail("The document holds a label that cannot be saved.");
        if (!visibleText(label.text)) return fail("A text label is empty.");
    }
    for (const Group& group : document.groups())
        if (!finite(group.grain)) return fail("The document holds a group that cannot be saved.");
    for (const Component& component : document.components())
        if (!finite(component.grain))
            return fail("The document holds a component that cannot be saved.");
    for (const ComponentInstance& instance : document.componentInstances()) {
        for (double value : instance.transform.matrix) {
            if (!std::isfinite(value))
                return fail("The document holds a placement that cannot be saved.");
        }
    }
    for (const Scene& scene : document.scenes())
        if (!finiteView(scene.view))
            return fail("The document holds a scene that cannot be saved.");

    out << "workbench " << kFormatVersion << "\n";
    out << std::setprecision(17);

    // The file carries the mesh's vertex table and faces refer to it by index,
    // so loading restores the exact topology. Writing bare coordinates instead
    // would weld corners that merely share a position, and a volume standing on
    // a face has corners exactly like that.
    const Mesh& mesh = document.mesh();
    std::vector<std::vector<std::vector<int>>> loopsByFace;
    loopsByFace.reserve(static_cast<std::size_t>(mesh.faceCount()));
    std::vector<int> fileVertex(static_cast<std::size_t>(mesh.vertexCount()), -1);
    std::vector<int> written;  // mesh vertex index in file order
    for (int face = 0; face < mesh.faceCount(); ++face) {
        loopsByFace.push_back(mesh.faceLoops(face));
        for (const std::vector<int>& loop : loopsByFace.back()) {
            for (int vertex : loop) {
                if (vertex < 0 || vertex >= mesh.vertexCount() || fileVertex[vertex] >= 0)
                    continue;
                fileVertex[vertex] = static_cast<int>(written.size());
                written.push_back(vertex);
            }
        }
    }

    for (int vertex : written) {
        const Vec3& position = mesh.vertices()[vertex].position;
        out << "vertex " << position.x << ' ' << position.y << ' ' << position.z << "\n";
    }

    for (const std::vector<std::vector<int>>& loops : loopsByFace) {
        out << "face";
        bool firstLoop = true;
        for (const std::vector<int>& loop : loops) {
            if (!firstLoop) out << " |";
            firstLoop = false;
            for (int vertex : loop) out << ' ' << fileVertex[vertex];
        }
        out << "\n";
    }

    for (int face = 0; face < mesh.faceCount(); ++face) {
        if (!mesh.hasFaceColor(face)) continue;
        const Vec3& color = mesh.faceColor(face);
        out << "facecolor " << face << ' ' << color.x << ' ' << color.y << ' ' << color.z
            << "\n";
    }

    // Only the faces that carry a finish are written; a plain face is absent.
    // The names are the palette's own, so a saved file names a finish the way
    // the program does.
    for (int face = 0; face < mesh.faceCount(); ++face) {
        switch (mesh.faceFinish(face)) {
        case FaceFinish::Oak:
            out << "facefinish " << face << " oak\n";
            break;
        case FaceFinish::Walnut:
            out << "facefinish " << face << " walnut\n";
            break;
        case FaceFinish::Pine:
            out << "facefinish " << face << " pine\n";
            break;
        case FaceFinish::Mahogany:
            out << "facefinish " << face << " mahogany\n";
            break;
        case FaceFinish::Brick:
            out << "facefinish " << face << " brick\n";
            break;
        case FaceFinish::Concrete:
            out << "facefinish " << face << " concrete\n";
            break;
        case FaceFinish::Checker:
            out << "facefinish " << face << " checker\n";
            break;
        case FaceFinish::Stripes:
            out << "facefinish " << face << " stripes\n";
            break;
        case FaceFinish::Herringbone:
            out << "facefinish " << face << " herringbone\n";
            break;
        case FaceFinish::Plain:
            break;
        }
    }

    // A face's own grain override is written by face ordinal like the finish.
    // Only overrides are stored; a face with none is absent and follows its
    // object or the shape when loaded.
    for (int face = 0; face < mesh.faceCount(); ++face) {
        const Vec3 grain = document.faceGrainOverride(face);
        if (glm::length(grain) <= kGeometryEpsilon) continue;
        const Vec3 unit = glm::normalize(grain);
        out << "facegrain " << face << ' ' << unit.x << ' ' << unit.y << ' ' << unit.z << "\n";
    }

    // Softened edges are written as the pair of vertices they run between, not
    // as edge ids: ids are assigned as the faces are rebuilt on load. A hard
    // edge is absent, which is also how an older file reads.
    for (int halfEdge = 0; halfEdge < mesh.halfEdgeCount(); ++halfEdge) {
        const HalfEdge& half = mesh.halfEdges()[static_cast<std::size_t>(halfEdge)];
        if (half.twin >= 0 &&
            half.origin > mesh.halfEdges()[static_cast<std::size_t>(half.twin)].origin)
            continue;
        if (half.next < 0 || !mesh.isEdgeSmooth(halfEdge)) continue;
        const int to = mesh.halfEdges()[static_cast<std::size_t>(half.next)].origin;
        if (fileVertex[half.origin] < 0 || fileVertex[to] < 0) continue;
        out << "smooth " << fileVertex[half.origin] << ' ' << fileVertex[to] << "\n";
    }

    for (const Segment& edge : document.looseEdges())
        out << "edge " << edge.a.x << ' ' << edge.a.y << ' ' << edge.a.z << ' ' << edge.b.x << ' '
            << edge.b.y << ' ' << edge.b.z << "\n";

    for (const Segment& guide : document.guides())
        out << (guide.dotted ? "guide-dotted " : "guide ") << guide.a.x << ' '
            << guide.a.y << ' ' << guide.a.z << ' ' << guide.b.x << ' ' << guide.b.y << ' '
            << guide.b.z << "\n";

    // A label writes the text's point and its leader's start. A label with no
    // leader repeats its own position, so the reader needs no extra flag and a
    // label whose text happens to start with a word like "leader" is safe.
    for (const TextLabel& label : document.texts()) {
        const Vec3& start = label.leaderStart();
        out << "text " << label.position.x << ' ' << label.position.y << ' ' << label.position.z
            << ' ' << start.x << ' ' << start.y << ' ' << start.z << ' '
            << cleanText(label.text) << "\n";
    }

    // A dimension is its two anchors and the offset that lifts its line clear of
    // them: that is the whole annotation, so it writes as nine numbers.
    for (const Dimension& dimension : document.dimensions()) {
        const Vec3& a = dimension.a;
        const Vec3& b = dimension.b;
        const Vec3& offset = dimension.offset;
        out << "dimension " << a.x << ' ' << a.y << ' ' << a.z << ' ' << b.x << ' ' << b.y << ' '
            << b.z << ' ' << offset.x << ' ' << offset.y << ' ' << offset.z << "\n";
    }

    // Points drawn on their own are coordinates and nothing else: no topology
    // refers to them, so they need no vertex table of their own.
    for (const PointMarker& point : document.points())
        out << "point " << point.position.x << ' ' << point.position.y << ' '
            << point.position.z << "\n";

    // Groups refer to faces by their position in this file (0-based, the order
    // the faces were written), because ids are reassigned when the file is
    // loaded. The comma-separated list comes first so the free-form name can
    // contain spaces and even leading digits.
    //
    // A stored grain direction follows the group or component it belongs to, so
    // the entry means "the object just written" and the free-form name needs no
    // escaping or id table.
    const auto writeCollection = [&out, &mesh](const char* kind, const Group& collection,
                                               bool allowEmpty, bool isGroup) {
        if (collection.faceIds.empty() && !allowEmpty) return;
        out << kind;
        bool first = true;
        for (int face = 0; face < mesh.faceCount(); ++face) {
            if (std::find(collection.faceIds.begin(), collection.faceIds.end(),
                          mesh.faceId(face)) == collection.faceIds.end())
                continue;
            out << (first ? " " : ",") << face;
            first = false;
        }
        if (first) out << " -";
        out << ' ' << cleanText(collection.name) << "\n";
        if (isGroup && collection.isBoard) out << "board 1\n";
        if (isGroup && collection.jointPitch > kGeometryEpsilon)
            out << "jointpitch " << collection.jointPitch << "\n";
        if (glm::length(collection.grain) <= kGeometryEpsilon) return;
        const Vec3 grain = glm::normalize(collection.grain);
        out << "grain " << grain.x << ' ' << grain.y << ' ' << grain.z << "\n";
    };
    std::vector<int> writtenGroups;
    for (const Group& group : document.groups()) {
        if (group.faceIds.empty()) continue;
        writeCollection("group", group, false, true);
        writtenGroups.push_back(group.id);
    }
    std::vector<int> writtenComponents;
    for (const Component& component : document.components()) {
        writeCollection("component", component, true, false);
        writtenComponents.push_back(component.id);
    }
    const auto componentOrdinal = [&writtenComponents](int componentId) {
        for (std::size_t i = 0; i < writtenComponents.size(); ++i)
            if (writtenComponents[i] == componentId) return static_cast<int>(i);
        return -1;
    };
    // Each placement names its component definition by its ordinal in the file
    // (the order the `component` lines were written), because component ids
    // are reassigned on load just like face ids. A nested placement also names
    // its containing definition's ordinal; -1 means a top-level placement.
    std::map<int, int> instanceLineOrdinal;
    int instanceLine = 0;
    for (const ComponentInstance& instance : document.componentInstances()) {
        const int ordinal = componentOrdinal(instance.componentId);
        if (ordinal < 0) continue;
        int parentOrdinal = -1;
        if (instance.parentId >= 0) {
            parentOrdinal = componentOrdinal(instance.parentId);
            if (parentOrdinal < 0) continue;
        }
        out << "instance " << ordinal << ' ' << parentOrdinal << ' '
            << (instance.baseOccurrence ? 1 : 0);
        for (double value : instance.transform.matrix) out << ' ' << value;
        if (!instance.name.empty()) out << ' ' << cleanText(instance.name);
        out << "\n";
        instanceLineOrdinal[instance.id] = instanceLine++;
    }

    // Annotations owned by a group or component are written inside that
    // object's SketchUp definition, so the ownership is recorded once with the
    // collection's ordinal. Document-level annotations have no owner line.
    const auto writeOwner = [&](const char* kind, int index, const AnnotationOwner& owner) {
        if (owner.kind == AnnotationOwner::Kind::None || owner.id < 0) return;
        int ordinal = -1;
        if (owner.kind == AnnotationOwner::Kind::Group) {
            for (std::size_t i = 0; i < writtenGroups.size(); ++i)
                if (writtenGroups[i] == owner.id) ordinal = static_cast<int>(i);
        } else {
            ordinal = componentOrdinal(owner.id);
        }
        if (ordinal < 0) return;
        out << "owner " << kind << ' ' << index << ' '
            << (owner.kind == AnnotationOwner::Kind::Group ? "group" : "component") << ' '
            << ordinal << "\n";
    };
    const std::vector<Segment>& guides = document.guides();
    for (int index = 0; index < static_cast<int>(guides.size()); ++index)
        writeOwner("guide", index, guides[static_cast<std::size_t>(index)].owner);
    const std::vector<PointMarker>& points = document.points();
    for (int index = 0; index < static_cast<int>(points.size()); ++index)
        writeOwner("point", index, points[static_cast<std::size_t>(index)].owner);
    const std::vector<TextLabel>& texts = document.texts();
    for (int index = 0; index < static_cast<int>(texts.size()); ++index)
        writeOwner("text", index, texts[static_cast<std::size_t>(index)].owner);
    const std::vector<Dimension>& dimensions = document.dimensions();
    for (int index = 0; index < static_cast<int>(dimensions.size()); ++index)
        writeOwner("dimension", index, dimensions[static_cast<std::size_t>(index)].owner);

    // A scene is its camera view plus a free-form name, so the nine numbers
    // come first and the name runs to the end of the line. Hidden placements
    // follow on their own lines, and the document's own hidden set is written
    // after the scenes.
    for (const Scene& scene : document.scenes()) {
        const CameraView& view = scene.view;
        out << "scene " << view.target.x << ' ' << view.target.y << ' ' << view.target.z << ' '
            << view.distance << ' ' << view.yaw << ' ' << view.pitch << ' ' << view.orthoHeight
            << ' ' << (view.orthographic ? 1 : 0) << ' ' << cleanText(scene.name) << "\n";
        for (int hiddenId : scene.hiddenInstances) {
            const auto found = instanceLineOrdinal.find(hiddenId);
            if (found != instanceLineOrdinal.end())
                out << "scenehidden " << found->second << "\n";
        }
    }
    for (int hiddenId : document.hiddenComponentInstances()) {
        const auto found = instanceLineOrdinal.find(hiddenId);
        if (found != instanceLineOrdinal.end()) out << "hidden " << found->second << "\n";
    }

    if (!out) return fail("Could not write the document.");
    return true;
}

bool loadDocument(Document& document, std::istream& in, std::string* error)
{
    const auto fail = [error](const std::string& message) {
        if (error) *error = message;
        return false;
    };

    std::string header;
    if (!std::getline(in, header)) return fail("The file is empty.");

    int version = 0;
    {
        std::istringstream line(header);
        std::string magic;
        if (!(line >> magic >> version) || magic != "workbench")
            return fail("Not a Workbench 3D file.");
        if (version < 1 || version > kFormatVersion)
            return fail("Unsupported file version " + std::to_string(version) + ".");
    }

    // Parse into a scratch document: a malformed file must not damage what the
    // user already has open.
    Document loaded;
    loaded.setHistorySuspended(true);

    struct PendingCollection {
        bool component = false;
        bool empty = false;
        bool board = false;
        int componentOrdinal = -1;
        std::vector<int> ordinals;
        std::string name;
        Vec3 grain{0.0};
        double jointPitch = 0.0;
    };
    struct PendingOwner {
        AnnotationKind kind = AnnotationKind::Guide;
        int index = -1;
        bool group = false;
        int ordinal = -1;
    };
    std::vector<PendingOwner> pendingOwners;
    struct PendingInstance {
        int componentOrdinal = -1;
        int parentOrdinal = -1;
        bool baseOccurrence = false;
        InstanceTransform transform;
        std::string name;
    };
    std::vector<PendingCollection> pendingCollections;
    int componentOrdinalCount = 0;
    std::vector<PendingInstance> pendingInstances;
    std::vector<std::pair<int, Vec3>> pendingFaceColors;
    std::vector<std::pair<int, FaceFinish>> pendingFaceFinishes;
    std::vector<std::pair<int, Vec3>> pendingFaceGrains;
    std::vector<std::pair<int, int>> pendingSmoothEdges;
    std::vector<Scene> pendingScenes;
    std::vector<int> pendingHidden;

    std::string line;
    int lineNumber = 1;
    while (std::getline(in, line)) {
        ++lineNumber;
        std::istringstream stream(line);
        std::string kind;
        if (!(stream >> kind)) continue;  // blank line

        const auto bad = [&fail, lineNumber](const std::string& what) {
            return fail("Line " + std::to_string(lineNumber) + ": " + what);
        };

        if (kind == "vertex") {
            if (version < 4) return bad("unknown entry \"vertex\".");
            Vec3 position;
            if (!parsePoint(stream, &position) || !atEnd(stream))
                return bad("malformed vertex coordinates.");
            loaded.addVertex(position);
        } else if (kind == "face" && version >= 4) {
            std::string rest;
            std::getline(stream, rest);
            rest = trimLeft(rest);

            const int known = loaded.mesh().vertexCount();
            std::vector<std::vector<int>> loops;
            std::size_t start = 0;
            while (start <= rest.size()) {
                const std::size_t bar = rest.find('|', start);
                std::istringstream segment(rest.substr(start, bar - start));
                std::vector<int> loop;
                int index = 0;
                while (segment >> index) {
                    if (index < 0 || index >= known)
                        return bad("a face refers to a missing vertex.");
                    loop.push_back(index);
                }
                if (!atEnd(segment)) return bad("malformed face indices.");
                if (loop.size() < 3) return bad("a face needs at least three corners.");
                loops.push_back(std::move(loop));
                if (bar == std::string::npos) break;
                start = bar + 1;
            }
            if (loops.empty()) return bad("a face needs at least three corners.");

            std::vector<std::vector<int>> holes(loops.begin() + 1, loops.end());
            if (!loaded.addFaceFromVertices(loops.front(), holes))
                return bad("a face could not be rebuilt.");
        } else if (kind == "face") {
            std::string rest;
            std::getline(stream, rest);
            rest = trimLeft(rest);

            std::vector<std::vector<Vec3>> loops;
            std::size_t start = 0;
            while (start <= rest.size()) {
                const std::size_t bar = rest.find('|', start);
                std::istringstream segment(rest.substr(start, bar - start));
                std::vector<Vec3> polygon;
                Vec3 point;
                while (parsePoint(segment, &point)) polygon.push_back(point);
                if (!atEnd(segment)) return bad("malformed face coordinates.");
                if (polygon.size() < 3) return bad("a face needs at least three corners.");
                if (!usableFace(polygon)) return bad("a face is degenerate or non-planar.");
                loops.push_back(std::move(polygon));
                if (bar == std::string::npos) break;
                start = bar + 1;
            }
            if (loops.empty()) return bad("a face needs at least three corners.");

            std::vector<std::vector<Vec3>> holes(loops.begin() + 1, loops.end());
            if (!loaded.addFaceWithHoles(loops.front(), holes))
                return bad("a face could not be rebuilt.");
        } else if (kind == "edge" || kind == "guide" || kind == "guide-dotted") {
            if (kind == "guide-dotted" && version < 12)
                return bad("a dotted guide in an older file.");
            Vec3 a;
            Vec3 b;
            if (!parsePoint(stream, &a) || !parsePoint(stream, &b) || !atEnd(stream))
                return bad("malformed line coordinates.");
            const bool added =
                kind == "edge" ? loaded.addEdge(a, b)
                                : loaded.addGuide(a, b, kind == "guide-dotted");
            if (!added) return bad("a zero-length or duplicate line.");
        } else if (kind == "point") {
            if (version < 5) return bad("a point entry in an older file.");
            Vec3 position;
            if (!parsePoint(stream, &position) || !atEnd(stream))
                return bad("malformed point coordinates.");
            // A duplicate marker is redundant, not a broken file: Alt-copy
            // used to write one on every selected vertex. Keep the first.
            loaded.addPoint(position);
        } else if (kind == "text") {
            Vec3 position;
            if (!parsePoint(stream, &position)) return bad("malformed text position.");
            // From version 6 the line's start follows; older files have the text
            // straight after the position and no leader to restore.
            Vec3 anchor = position;
            if (version >= 6 && !parsePoint(stream, &anchor))
                return bad("malformed text leader.");
            std::string text;
            std::getline(stream, text);
            text = trimLeft(text);
            if (text.empty()) return bad("a text label is empty.");
            const bool added = version >= 6 ? loaded.addText(anchor, position, text)
                                            : loaded.addText(position, text);
            if (!added) return bad("a text label is empty.");
        } else if (kind == "dimension") {
            if (version < 14) return bad("a dimension in an older file.");
            Vec3 a;
            Vec3 b;
            Vec3 offset;
            if (!parsePoint(stream, &a) || !parsePoint(stream, &b) ||
                !parsePoint(stream, &offset) || !atEnd(stream))
                return bad("malformed dimension.");
            if (!loaded.addDimension(a, b, offset))
                return bad("a dimension has no length.");
        } else if (kind == "facecolor") {
            int ordinal = 0;
            Vec3 color;
            if (!(stream >> ordinal) || !parsePoint(stream, &color) || !atEnd(stream))
                return bad("malformed face colour.");
            if (ordinal < 0) return bad("a face colour refers to a missing face.");
            pendingFaceColors.emplace_back(ordinal, color);
        } else if (kind == "facefinish") {
            if (version < 7) return bad("a face finish in an older file.");
            int ordinal = 0;
            std::string name;
            if (!(stream >> ordinal >> name) || !atEnd(stream))
                return bad("malformed face finish.");
            if (ordinal < 0) return bad("a face finish refers to a missing face.");
            // "wood" was the format's only timber before the species were
            // split out; it reads as oak so version 7 and 8 files keep their
            // finish instead of losing it.
            if (name == "oak" || name == "wood")
                pendingFaceFinishes.emplace_back(ordinal, FaceFinish::Oak);
            else if (name == "walnut")
                pendingFaceFinishes.emplace_back(ordinal, FaceFinish::Walnut);
            else if (name == "pine")
                pendingFaceFinishes.emplace_back(ordinal, FaceFinish::Pine);
            else if (name == "mahogany")
                pendingFaceFinishes.emplace_back(ordinal, FaceFinish::Mahogany);
            else if (name == "brick")
                pendingFaceFinishes.emplace_back(ordinal, FaceFinish::Brick);
            else if (name == "concrete")
                pendingFaceFinishes.emplace_back(ordinal, FaceFinish::Concrete);
            else if (name == "checker")
                pendingFaceFinishes.emplace_back(ordinal, FaceFinish::Checker);
            else if (name == "stripes")
                pendingFaceFinishes.emplace_back(ordinal, FaceFinish::Stripes);
            else if (name == "herringbone")
                pendingFaceFinishes.emplace_back(ordinal, FaceFinish::Herringbone);
            else if (name == "plain")
                pendingFaceFinishes.emplace_back(ordinal, FaceFinish::Plain);
            else
                return bad("an unknown face finish.");
        } else if (kind == "facegrain") {
            if (version < 15) return bad("a face grain direction in an older file.");
            int ordinal = 0;
            Vec3 direction;
            if (!(stream >> ordinal) || !parsePoint(stream, &direction) || !atEnd(stream))
                return bad("malformed face grain direction.");
            if (ordinal < 0) return bad("a face grain direction refers to a missing face.");
            pendingFaceGrains.emplace_back(ordinal, direction);
        } else if (kind == "smooth") {
            if (version < 11) return bad("a softened edge in an older file.");
            int from = 0;
            int to = 0;
            if (!(stream >> from >> to) || !atEnd(stream)) return bad("malformed softened edge.");
            if (from < 0 || to < 0) return bad("a softened edge refers to a missing vertex.");
            pendingSmoothEdges.emplace_back(from, to);
        } else if (kind == "grain") {
            if (version < 13) return bad("a grain direction in an older file.");
            Vec3 direction;
            if (!parsePoint(stream, &direction) || !atEnd(stream))
                return bad("malformed grain direction.");
            if (pendingCollections.empty())
                return bad("a grain direction with no object to belong to.");
            pendingCollections.back().grain = direction;
        } else if (kind == "board") {
            if (version < 22) return bad("a board tag in an older file.");
            int flag = 0;
            if (!(stream >> flag) || (flag != 0 && flag != 1) || !atEnd(stream))
                return bad("malformed board tag.");
            if (pendingCollections.empty() || pendingCollections.back().component)
                return bad("a board tag with no group to belong to.");
            pendingCollections.back().board = flag != 0;
        } else if (kind == "jointpitch") {
            if (version < 22) return bad("a joint pitch in an older file.");
            double pitch = 0.0;
            if (!(stream >> pitch) || !std::isfinite(pitch) || pitch < 0.0 || !atEnd(stream))
                return bad("malformed joint pitch.");
            if (pendingCollections.empty() || pendingCollections.back().component)
                return bad("a joint pitch with no group to belong to.");
            pendingCollections.back().jointPitch = pitch > kGeometryEpsilon ? pitch : 0.0;
        } else if (kind == "group" || kind == "component") {
            std::string ordinals;
            if (!(stream >> ordinals))
                return bad(kind == "group" ? "a group has no faces."
                                            : "a component has no faces.");
            std::string name;
            std::getline(stream, name);
            name = trimLeft(name);
            if (name.empty())
                return bad(kind == "group" ? "a group has no name."
                                            : "a component has no name.");

            PendingCollection collection;
            collection.component = kind == "component";
            collection.name = name;
            if (collection.component) collection.componentOrdinal = componentOrdinalCount++;
            if (ordinals == "-") {
                if (!collection.component || version < 18)
                    return bad(kind == "group" ? "a group has no faces."
                                               : "a component has no faces.");
                collection.empty = true;
            } else {
                std::size_t start = 0;
                while (start <= ordinals.size()) {
                    const std::size_t comma = ordinals.find(',', start);
                    const std::string token = ordinals.substr(start, comma - start);
                    if (token.empty()) return bad("malformed collection membership.");
                    try {
                        std::size_t used = 0;
                        const long value = std::stol(token, &used);
                        if (used != token.size() || value < 0)
                            return bad("malformed collection membership.");
                        collection.ordinals.push_back(static_cast<int>(value));
                    } catch (...) {
                        return bad("malformed collection membership.");
                    }
                    if (comma == std::string::npos) break;
                    start = comma + 1;
                }
            }
            pendingCollections.push_back(std::move(collection));
        } else if (kind == "instance") {
            if (version < 16) return bad("a linked placement in an older file.");
            PendingInstance pending;
            if (!(stream >> pending.componentOrdinal))
                return bad("malformed linked placement.");
            if (version >= 18) {
                int base = 0;
                if (!(stream >> pending.parentOrdinal >> base) || (base != 0 && base != 1))
                    return bad("malformed linked placement.");
                pending.baseOccurrence = base != 0;
            }
            for (double& value : pending.transform.matrix) {
                if (!(stream >> value)) return bad("malformed linked placement.");
            }
            if (version >= 17) {
                std::string name;
                std::getline(stream, name);
                pending.name = trimLeft(name);
            } else if (!atEnd(stream)) {
                return bad("malformed linked placement.");
            }
            pendingInstances.push_back(pending);
        } else if (kind == "scene") {
            if (version < 19) return bad("a scene in an older file.");
            Scene scene;
            int orthographic = 0;
            if (!parsePoint(stream, &scene.view.target) ||
                !(stream >> scene.view.distance >> scene.view.yaw >> scene.view.pitch >>
                  scene.view.orthoHeight >> orthographic) ||
                (orthographic != 0 && orthographic != 1))
                return bad("malformed scene.");
            if (!std::isfinite(scene.view.distance) || !std::isfinite(scene.view.yaw) ||
                !std::isfinite(scene.view.pitch) || !std::isfinite(scene.view.orthoHeight))
                return bad("malformed scene.");
            scene.view.orthographic = orthographic != 0;
            std::getline(stream, scene.name);
            scene.name = trimLeft(scene.name);
            if (scene.name.empty()) return bad("a scene has no name.");
            pendingScenes.push_back(std::move(scene));
        } else if (kind == "scenehidden") {
            if (version < 20) return bad("a hidden placement in an older file.");
            int ordinal = -1;
            if (!(stream >> ordinal) || ordinal < 0 || !atEnd(stream))
                return bad("malformed hidden placement.");
            if (pendingScenes.empty()) return bad("a hidden placement with no scene.");
            pendingScenes.back().hiddenInstances.push_back(ordinal);
        } else if (kind == "hidden") {
            if (version < 20) return bad("a hidden placement in an older file.");
            int ordinal = -1;
            if (!(stream >> ordinal) || ordinal < 0 || !atEnd(stream))
                return bad("malformed hidden placement.");
            pendingHidden.push_back(ordinal);
        } else if (kind == "owner") {
            if (version < 21) return bad("an annotation owner in an older file.");
            std::string annotationKind;
            std::string collectionKind;
            PendingOwner owner;
            if (!(stream >> annotationKind >> owner.index >> collectionKind >> owner.ordinal) ||
                owner.index < 0 || owner.ordinal < 0 || !atEnd(stream))
                return bad("malformed annotation owner.");
            if (annotationKind == "guide")
                owner.kind = AnnotationKind::Guide;
            else if (annotationKind == "point")
                owner.kind = AnnotationKind::Point;
            else if (annotationKind == "text")
                owner.kind = AnnotationKind::Text;
            else if (annotationKind == "dimension")
                owner.kind = AnnotationKind::Dimension;
            else
                return bad("an unknown annotation kind.");
            if (collectionKind == "group")
                owner.group = true;
            else if (collectionKind == "component")
                owner.group = false;
            else
                return bad("an unknown annotation owner kind.");
            pendingOwners.push_back(owner);
        } else {
            return bad("unknown entry \"" + kind + "\".");
        }
    }

    for (const auto& entry : pendingFaceColors) {
        if (entry.first >= loaded.mesh().faceCount())
            return fail("A face colour refers to a face that does not exist.");
        loaded.setFaceColors({entry.first}, entry.second);
    }

    for (const auto& entry : pendingFaceFinishes) {
        if (entry.first >= loaded.mesh().faceCount())
            return fail("A face finish refers to a face that does not exist.");
        loaded.setFaceFinishes({entry.first}, entry.second);
    }

    for (const auto& entry : pendingFaceGrains) {
        if (entry.first >= loaded.mesh().faceCount())
            return fail("A face grain direction refers to a face that does not exist.");
        // A zero direction is a no-op that clears the override; a repeated
        // direction is also harmless, so the setter's false is not an error.
        loaded.setFaceGrain(entry.first, entry.second);
    }

    // Softened edges are applied once the faces exist: the vertices are already
    // in file order, so the pair names the edge directly, and an edge the faces
    // did not rebuild is a broken file rather than a flag to drop.
    for (const auto& edge : pendingSmoothEdges) {
        if (edge.first >= loaded.mesh().vertexCount() ||
            edge.second >= loaded.mesh().vertexCount() ||
            !loaded.mesh().setEdgeSmoothBetween(edge.first, edge.second, true))
            return fail("A softened edge refers to an edge that does not exist.");
    }

    // Groups and components are attached after all faces exist, mapping file
    // ordinals to the face indices of the rebuilt mesh. Definitions with faces
    // come first: creating a face-bearing collection prunes empty definitions
    // that have no nested children yet, while an assembly's children are only
    // linked once every definition exists.
    std::vector<int> createdComponents(static_cast<std::size_t>(componentOrdinalCount), -1);
    std::vector<int> createdGroups;
    for (const PendingCollection& pending : pendingCollections) {
        if (pending.component && (pending.empty || pending.ordinals.empty())) continue;
        std::vector<int> faces;
        for (int ordinal : pending.ordinals) {
            if (ordinal < 0 || ordinal >= loaded.mesh().faceCount())
                return fail(pending.component ? "A component refers to a face that does not exist."
                                              : "A group refers to a face that does not exist.");
            faces.push_back(ordinal);
        }
        const int created = pending.component ? loaded.createComponent(faces, pending.name)
                                              : loaded.createGroup(faces, pending.name);
        if (created < 0)
            return fail(pending.component ? "A component could not be rebuilt."
                                          : "A group could not be rebuilt.");
        if (pending.component) {
            createdComponents[static_cast<std::size_t>(pending.componentOrdinal)] = created;
        } else {
            createdGroups.push_back(created);
            if (pending.board) loaded.setGroupBoardTag(created, true);
            if (pending.jointPitch > kGeometryEpsilon)
                loaded.setGroupJointPitch(created, pending.jointPitch);
        }
        if (glm::length(pending.grain) > kGeometryEpsilon) {
            if (pending.component)
                loaded.setComponentGrain(created, pending.grain);
            else
                loaded.setGroupGrain(created, pending.grain);
        }
    }
    for (const PendingCollection& pending : pendingCollections) {
        if (!pending.component || (!pending.empty && !pending.ordinals.empty())) continue;
        const int created = loaded.createEmptyComponent(pending.name);
        if (created < 0) return fail("A component could not be rebuilt.");
        createdComponents[static_cast<std::size_t>(pending.componentOrdinal)] = created;
        if (glm::length(pending.grain) > kGeometryEpsilon)
            loaded.setComponentGrain(created, pending.grain);
    }

    for (const PendingOwner& pending : pendingOwners) {
        int ownerId = -1;
        if (pending.group) {
            if (pending.ordinal >= static_cast<int>(createdGroups.size()))
                return fail("An annotation owner refers to a group that does not exist.");
            ownerId = createdGroups[static_cast<std::size_t>(pending.ordinal)];
        } else {
            if (pending.ordinal >= static_cast<int>(createdComponents.size()))
                return fail("An annotation owner refers to a component that does not exist.");
            ownerId = createdComponents[static_cast<std::size_t>(pending.ordinal)];
        }
        if (ownerId < 0)
            return fail("An annotation owner refers to a collection that does not exist.");
        AnnotationOwner owner;
        owner.kind = pending.group ? AnnotationOwner::Kind::Group
                                   : AnnotationOwner::Kind::Component;
        owner.id = ownerId;
        if (!loaded.setAnnotationOwner(pending.kind, pending.index, owner))
            return fail("An annotation owner refers to an annotation that does not exist.");
    }

    std::vector<int> createdInstanceIds;
    for (const PendingInstance& pending : pendingInstances) {
        if (pending.componentOrdinal < 0 || pending.parentOrdinal < -1 ||
            pending.componentOrdinal >= static_cast<int>(createdComponents.size()) ||
            pending.parentOrdinal >= static_cast<int>(createdComponents.size()))
            return fail("A linked placement refers to a component that does not exist.");
        if (pending.parentOrdinal < 0 && pending.baseOccurrence)
            return fail("A linked placement is marked as a base occurrence outside a component.");
        if (pending.baseOccurrence && pending.transform != InstanceTransform::identity())
            return fail("A base occurrence must have the identity transform.");
        const int componentId =
            createdComponents[static_cast<std::size_t>(pending.componentOrdinal)];
        if (componentId < 0) return fail("A linked placement refers to a component that does not exist.");
        int created = -1;
        if (pending.parentOrdinal >= 0) {
            const int parentId =
                createdComponents[static_cast<std::size_t>(pending.parentOrdinal)];
            if (parentId < 0)
                return fail("A linked placement refers to a component that does not exist.");
            created = loaded.addNestedComponentInstance(
                parentId, componentId, pending.transform, pending.baseOccurrence);
        } else {
            created = loaded.addComponentInstance(componentId, pending.transform);
        }
        if (created < 0) return fail("A linked placement could not be rebuilt.");
        if (!pending.name.empty()) loaded.renameComponentInstance(created, pending.name);
        createdInstanceIds.push_back(created);
    }

    const auto instanceIdForOrdinal = [&createdInstanceIds](int ordinal) -> int {
        if (ordinal < 0 || ordinal >= static_cast<int>(createdInstanceIds.size())) return -1;
        return createdInstanceIds[static_cast<std::size_t>(ordinal)];
    };
    std::vector<int> documentHidden;
    for (int ordinal : pendingHidden) {
        const int id = instanceIdForOrdinal(ordinal);
        if (id < 0) return fail("A hidden placement refers to a placement that does not exist.");
        documentHidden.push_back(id);
    }
    for (const Scene& scene : pendingScenes) {
        std::vector<int> hidden;
        for (int ordinal : scene.hiddenInstances) {
            const int id = instanceIdForOrdinal(ordinal);
            if (id < 0)
                return fail("A hidden placement refers to a placement that does not exist.");
            hidden.push_back(id);
        }
        // Add the scene with its own visibility snapshot, then restore the
        // document's own hidden set below.
        loaded.setHiddenInstances(hidden);
        if (loaded.addScene(scene.name, scene.view) < 0)
            return fail("A scene could not be rebuilt.");
    }
    loaded.setHiddenInstances(documentHidden);

    loaded.mesh().repairDetachedCaps();
    loaded.setHistorySuspended(false);
    loaded.clearHistory();
    document = std::move(loaded);
    return true;
}

bool saveDocumentFile(const Document& document, const std::string& path, std::string* error)
{
    // The document is written beside the target and moved over it once it is
    // whole, so the file the user already has is never the one being truncated:
    // a save that fails part-way leaves the previous document intact. The move
    // is one atomic replace on NTFS and on POSIX alike.
    const std::filesystem::path target = fromUtf8(path);
    std::filesystem::path temporary = target;
    temporary += ".tmp";

    std::error_code ignored;
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            if (error) *error = "Could not open " + path + " for writing.";
            return false;
        }
        if (!saveDocument(document, out, error)) {
            out.close();
            std::filesystem::remove(temporary, ignored);
            return false;
        }
        // Every byte has to be in the file the replace publishes.
        out.flush();
        if (!out) {
            out.close();
            std::filesystem::remove(temporary, ignored);
            if (error) *error = "Could not write " + path + ".";
            return false;
        }
    }

    if (!replaceFile(temporary, target)) {
        std::filesystem::remove(temporary, ignored);
        if (error) *error = "Could not replace " + path + ".";
        return false;
    }
    return true;
}

bool loadDocumentFile(Document& document, const std::string& path, std::string* error)
{
    std::ifstream in(fromUtf8(path), std::ios::binary);
    if (!in) {
        if (error) *error = "Could not open " + path + " for reading.";
        return false;
    }
    return loadDocument(document, in, error);
}

namespace {

std::string pathToUtf8(const std::filesystem::path& path)
{
    const std::u8string text = path.u8string();
    return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

/// A stable, filesystem-safe key for the original document path.
std::string recoveryKey(const std::string& originalPath)
{
    std::uint64_t hash = 1469598103934665603ull;
    for (unsigned char byte : originalPath) {
        hash ^= byte;
        hash *= 1099511628211ull;
    }
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(16) << hash;
    return out.str();
}

std::filesystem::path recoveryBase(const std::string& directory, const std::string& originalPath)
{
    return fromUtf8(directory) / ("recovery-" + recoveryKey(originalPath));
}

std::filesystem::path metadataPathFor(const std::filesystem::path& snapshotPath)
{
    std::filesystem::path metadata = snapshotPath;
    metadata.replace_extension(".path");
    return metadata;
}

}  // namespace

std::string recoverySnapshotPath(const std::string& directory, const std::string& originalPath)
{
    return pathToUtf8(recoveryBase(directory, originalPath)) + ".wb";
}

bool writeRecoverySnapshot(const Document& document, const std::string& directory,
                           const std::string& originalPath, std::string* error)
{
    std::error_code ignored;
    const std::filesystem::path dir = fromUtf8(directory);
    std::filesystem::create_directories(dir, ignored);
    const std::filesystem::path base = recoveryBase(directory, originalPath);
    const std::string snapshotPath = pathToUtf8(base) + ".wb";
    const std::string metadataPath = pathToUtf8(base) + ".path";

    if (!saveDocumentFile(document, snapshotPath, error)) return false;

    std::ofstream metadata(fromUtf8(metadataPath), std::ios::binary | std::ios::trunc);
    if (!metadata) {
        if (error) *error = "Could not write the recovery information.";
        std::filesystem::remove(fromUtf8(snapshotPath), ignored);
        return false;
    }
    metadata << originalPath;
    metadata.flush();
    if (!metadata) {
        metadata.close();
        std::filesystem::remove(fromUtf8(snapshotPath), ignored);
        std::filesystem::remove(fromUtf8(metadataPath), ignored);
        if (error) *error = "Could not write the recovery information.";
        return false;
    }
    return true;
}

bool clearRecoverySnapshot(const std::string& directory, const std::string& originalPath)
{
    std::error_code ignored;
    const std::filesystem::path base = recoveryBase(directory, originalPath);
    std::filesystem::remove(pathToUtf8(base) + ".wb", ignored);
    std::filesystem::remove(pathToUtf8(base) + ".path", ignored);
    return true;
}

std::vector<RecoverySnapshot> findRecoverySnapshots(const std::string& directory)
{
    std::vector<RecoverySnapshot> snapshots;
    std::error_code failure;
    const std::filesystem::path dir = fromUtf8(directory);
    if (!std::filesystem::is_directory(dir, failure)) return snapshots;

    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(dir, failure)) {
        if (failure) break;
        if (!entry.is_regular_file(failure)) continue;
        const std::filesystem::path path = entry.path();
        if (path.extension() != ".wb") continue;
        const std::string name = pathToUtf8(path.filename());
        if (name.rfind("recovery-", 0) != 0) continue;
        const std::filesystem::path metadata = metadataPathFor(path);
        if (!std::filesystem::exists(metadata, failure)) continue;
        std::ifstream in(metadata, std::ios::binary);
        if (!in) continue;
        std::string originalPath((std::istreambuf_iterator<char>(in)),
                                 std::istreambuf_iterator<char>());
        while (!originalPath.empty() &&
               (originalPath.back() == '\n' || originalPath.back() == '\r'))
            originalPath.pop_back();
        snapshots.push_back(RecoverySnapshot{pathToUtf8(path), originalPath});
    }
    std::sort(snapshots.begin(), snapshots.end(),
              [](const RecoverySnapshot& a, const RecoverySnapshot& b) {
                  return a.originalPath < b.originalPath;
              });
    return snapshots;
}

bool loadRecoverySnapshot(const RecoverySnapshot& snapshot, Document& document,
                          std::string* error)
{
    Document loaded;
    if (!loadDocumentFile(loaded, snapshot.snapshotPath, error)) return false;
    document = std::move(loaded);
    return true;
}

void removeRecoverySnapshot(const RecoverySnapshot& snapshot)
{
    std::error_code ignored;
    const std::filesystem::path path = fromUtf8(snapshot.snapshotPath);
    std::filesystem::remove(path, ignored);
    std::filesystem::remove(metadataPathFor(path), ignored);
}

}  // namespace wb
