#include "import_skp.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <openskp/model.hpp>
#include <openskp/parser.hpp>

#include "model/document.h"

namespace wb {

std::vector<std::vector<int>> splitRevisitedLoop(const std::vector<int>& walk)
{
    std::vector<std::vector<int>> cycles;
    std::vector<int> path;
    std::map<int, std::size_t> where;  // vertex -> position in `path`
    for (int vertex : walk) {
        const auto it = where.find(vertex);
        if (it == where.end()) {
            where.emplace(vertex, path.size());
            path.push_back(vertex);
            continue;
        }
        // A revisit closes the sub-walk that started at this vertex; keep it
        // when it is a real polygon (three or more corners) and continue from
        // the repeated vertex.
        const std::size_t start = it->second;
        if (path.size() - start >= 3) {
            cycles.emplace_back(path.begin() + static_cast<std::ptrdiff_t>(start), path.end());
        }
        for (std::size_t i = start + 1; i < path.size(); ++i) where.erase(path[i]);
        path.resize(start + 1);
    }
    if (path.size() >= 3) cycles.push_back(std::move(path));
    return cycles;
}

namespace {

constexpr double kInchesToMetres = 0.0254;

/// Flattening repeated definitions multiplies their face count by the number of
/// placements, and nested reuse can multiply it again. A valid SketchUp file
/// can therefore expand past what the shared mesh can hold (OpenSKP's own
/// doubling-chain fixture expands to over four million faces). Refuse such a
/// file before building anything instead of hanging or exhausting memory.
constexpr std::size_t kMaxImportedFaces = 1000000;

/// SketchUp's instance matrices store the 3x3 part row-major at indices 0..8
/// and the translation at 9..11, with a possible uniform scale at 12 that
/// OpenSKP folds into the first twelve values. Workbench only needs the affine
/// 3x4, kept in the same layout.
struct Transform {
    std::array<double, 12> m{1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0};

    static Transform identity() { return {}; }

    static Transform fromOpenSkp(const std::vector<double>& matrix)
    {
        Transform out;
        if (matrix.size() < 12) return out;
        const double scale =
            (matrix.size() >= 13 && matrix[12] != 1.0) ? matrix[12] : 1.0;
        for (std::size_t i = 0; i < 12; ++i) out.m[i] = matrix[i] * scale;
        return out;
    }

    Vec3 apply(const openskp::Vec3& point) const
    {
        return Vec3((m[0] * point[0] + m[1] * point[1] + m[2] * point[2] + m[9]) *
                        kInchesToMetres,
                    (m[3] * point[0] + m[4] * point[1] + m[5] * point[2] + m[10]) *
                        kInchesToMetres,
                    (m[6] * point[0] + m[7] * point[1] + m[8] * point[2] + m[11]) *
                        kInchesToMetres);
    }

    /// Transforms a direction (a leader or dimension offset): no translation.
    Vec3 applyVector(const openskp::Vec3& vector) const
    {
        return Vec3((m[0] * vector[0] + m[1] * vector[1] + m[2] * vector[2]) * kInchesToMetres,
                    (m[3] * vector[0] + m[4] * vector[1] + m[5] * vector[2]) * kInchesToMetres,
                    (m[6] * vector[0] + m[7] * vector[1] + m[8] * vector[2]) * kInchesToMetres);
    }
};

Transform compose(const Transform& parent, const Transform& child)
{
    Transform out;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            out.m[row * 3 + col] = parent.m[row * 3] * child.m[col] +
                                   parent.m[row * 3 + 1] * child.m[3 + col] +
                                   parent.m[row * 3 + 2] * child.m[6 + col];
        }
        out.m[9 + row] = parent.m[row * 3] * child.m[9] +
                         parent.m[row * 3 + 1] * child.m[10] +
                         parent.m[row * 3 + 2] * child.m[11] + parent.m[9 + row];
    }
    return out;
}

Transform inverse(const Transform& transform)
{
    const auto& m = transform.m;
    const double determinant =
        m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) +
        m[2] * (m[3] * m[7] - m[4] * m[6]);
    if (std::abs(determinant) <= kGeometryEpsilon) return Transform::identity();

    Transform out;
    const double inverseDet = 1.0 / determinant;
    out.m[0] = (m[4] * m[8] - m[5] * m[7]) * inverseDet;
    out.m[1] = (m[2] * m[7] - m[1] * m[8]) * inverseDet;
    out.m[2] = (m[1] * m[5] - m[2] * m[4]) * inverseDet;
    out.m[3] = (m[5] * m[6] - m[3] * m[8]) * inverseDet;
    out.m[4] = (m[0] * m[8] - m[2] * m[6]) * inverseDet;
    out.m[5] = (m[2] * m[3] - m[0] * m[5]) * inverseDet;
    out.m[6] = (m[3] * m[7] - m[4] * m[6]) * inverseDet;
    out.m[7] = (m[1] * m[6] - m[0] * m[7]) * inverseDet;
    out.m[8] = (m[0] * m[4] - m[1] * m[3]) * inverseDet;
    for (int row = 0; row < 3; ++row) {
        out.m[9 + row] = -(out.m[row * 3] * m[9] + out.m[row * 3 + 1] * m[10] +
                           out.m[row * 3 + 2] * m[11]);
    }
    return out;
}

/// Converts an OpenSKP-space affine (linear part + inch translation) into the
/// Workbench placement form, whose translation is in metres.
InstanceTransform toInstanceTransform(const Transform& transform)
{
    InstanceTransform out;
    out.matrix = {transform.m[0], transform.m[1], transform.m[2],
                  transform.m[9] * kInchesToMetres,
                  transform.m[3], transform.m[4], transform.m[5],
                  transform.m[10] * kInchesToMetres,
                  transform.m[6], transform.m[7], transform.m[8],
                  transform.m[11] * kInchesToMetres};
    return out;
}

std::filesystem::path fromUtf8(const std::string& text)
{
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

Vec3 pointFromInches(const openskp::Vec3& point)
{
    return Vec3(point[0] * kInchesToMetres, point[1] * kInchesToMetres,
                point[2] * kInchesToMetres);
}

bool finitePoint(const Vec3& point)
{
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
}

/// Converts a SketchUp camera to Workbench's turntable view. SketchUp stores
/// eye and target in inches; Workbench looks from `target + offset * distance`
/// with yaw around world Z and pitch above the XY plane.
bool cameraViewFromSketchUp(const openskp::Vec3& eyeIn, const openskp::Vec3& targetIn,
                            bool parallel, double orthoHeightInches, CameraView* view)
{
    const Vec3 eye = pointFromInches(eyeIn);
    const Vec3 target = pointFromInches(targetIn);
    if (!finitePoint(eye) || !finitePoint(target)) return false;
    const Vec3 offset = eye - target;
    const double distance = glm::length(offset);
    if (!std::isfinite(distance) || distance <= 1e-9) return false;

    constexpr double kMaxPitch = 89.0 * 3.14159265358979323846 / 180.0;
    CameraView result;
    result.target = target;
    result.distance = distance;
    result.pitch = std::clamp(std::asin(std::clamp(offset.z / distance, -1.0, 1.0)), -kMaxPitch,
                              kMaxPitch);
    result.yaw = std::atan2(offset.y, offset.x);
    result.orthographic = parallel;
    result.orthoHeight = parallel && std::isfinite(orthoHeightInches) && orthoHeightInches > 0.0
                             ? orthoHeightInches * kInchesToMetres
                             : distance;
    *view = result;
    return true;
}

const openskp::ParsedAttribute* workbenchAttribute(const openskp::ParsedAttrDictionaries& dictionaries,
                                                   const std::string& key)
{
    const auto dictionary = dictionaries.find("Workbench");
    if (dictionary == dictionaries.end()) return nullptr;
    const auto attribute = dictionary->second.find(key);
    if (attribute == dictionary->second.end() ||
        attribute->second.kind != openskp::ParsedAttribute::Kind::String)
        return nullptr;
    return &attribute->second;
}

bool parseVectorText(const std::string& text, Vec3* value)
{
    std::istringstream stream(text);
    Vec3 parsed(0.0);
    if (!(stream >> parsed.x >> parsed.y >> parsed.z)) return false;
    if (!finitePoint(parsed)) return false;
    *value = parsed;
    return true;
}

FaceFinish finishFromName(const std::string& name)
{
    if (name == "oak" || name == "wood") return FaceFinish::Oak;
    if (name == "walnut") return FaceFinish::Walnut;
    if (name == "pine") return FaceFinish::Pine;
    if (name == "mahogany") return FaceFinish::Mahogany;
    if (name == "brick") return FaceFinish::Brick;
    if (name == "concrete") return FaceFinish::Concrete;
    if (name == "checker") return FaceFinish::Checker;
    if (name == "stripes") return FaceFinish::Stripes;
    if (name == "herringbone") return FaceFinish::Herringbone;
    return FaceFinish::Plain;
}

bool definitionGrain(const openskp::Definition& definition, Vec3* grain)
{
    const openskp::ParsedAttribute* attribute =
        workbenchAttribute(definition.parsed_dictionaries, "grain");
    return attribute && parseVectorText(attribute->text, grain);
}

/// Drops repeated consecutive corners and a repeated closing corner, so an
/// imported loop has the same shape Workbench's own faces use.
std::vector<int> cleanLoop(const std::vector<int>& loop)
{
    std::vector<int> cleaned;
    for (int vertex : loop) {
        if (vertex < 0) return {};
        if (!cleaned.empty() && cleaned.back() == vertex) continue;
        cleaned.push_back(vertex);
    }
    if (cleaned.size() > 1 && cleaned.front() == cleaned.back()) cleaned.pop_back();
    return cleaned;
}

std::vector<int> loopFromFace(const openskp::Definition& definition,
                              const std::vector<openskp::CoEdge>& coedges,
                              const std::map<openskp::EntityId, int>& vertexIndices)
{
    std::vector<int> loop;
    loop.reserve(coedges.size());
    for (const openskp::CoEdge& coedge : coedges) {
        const auto edgeIt = definition.edges.find(coedge.edge_id);
        if (edgeIt == definition.edges.end()) return {};
        const openskp::Edge& edge = edgeIt->second;
        const openskp::EntityId vertexId =
            coedge.orientation >= 0 ? edge.v1_id : edge.v2_id;
        const auto indexIt = vertexIndices.find(vertexId);
        if (indexIt == vertexIndices.end()) return {};
        loop.push_back(indexIt->second);
    }
    return cleanLoop(loop);
}

Vec3 materialColor(const openskp::SkpModel& model, std::optional<openskp::EntityId> materialId,
                   bool* found)
{
    *found = false;
    if (!materialId) return Vec3(1.0);
    const openskp::Material* material = model.material_by_id(*materialId);
    if (!material) return Vec3(1.0);
    *found = true;
    // Workbench has no texture mapping, so a textured material stands in as
    // its image average colour when the file records one.
    if (material->texture && material->texture->average_color) {
        const auto& average = *material->texture->average_color;
        return Vec3(average[0] / 255.0, average[1] / 255.0, average[2] / 255.0);
    }
    return Vec3(material->color[0] / 255.0, material->color[1] / 255.0,
                material->color[2] / 255.0);
}

std::size_t flattenedFaceCount(const openskp::SkpModel& model, const openskp::Definition& definition,
                               std::set<openskp::EntityId>& active,
                               std::map<openskp::EntityId, std::size_t>& memo,
                               std::size_t limit)
{
    auto count = [&](auto&& self, const openskp::Definition& currentDefinition,
                     std::optional<openskp::EntityId> currentId) -> std::size_t {
        if (currentId) {
            const auto cached = memo.find(*currentId);
            if (cached != memo.end()) return cached->second;
            if (active.count(*currentId)) return 0;  // a recursive placement adds nothing
            active.insert(*currentId);
        }

        std::size_t total = currentDefinition.faces.size();
        if (total > limit) total = limit + 1;
        for (const openskp::Instance& instance : currentDefinition.instances) {
            if (!instance.ref_idx) continue;
            const auto child = model.definitions.find(*instance.ref_idx);
            if (child == model.definitions.end()) continue;
            const std::size_t childCount =
                self(self, child->second, *instance.ref_idx);
            if (total > limit - std::min(childCount, limit)) {
                total = limit + 1;
                break;
            }
            total += childCount;
        }

        if (currentId) {
            active.erase(*currentId);
            memo[*currentId] = total;
        }
        return total;
    };
    return count(count, definition, std::nullopt);
}

struct Importer {
    const openskp::SkpModel& model;
    Document& document;
    std::set<openskp::EntityId> activeDefinitions;

    struct ComponentRecord {
        Transform base;
        int componentId = -1;
        std::string name;
        bool needsEmpty = false;
        bool usable = false;
    };
    struct PendingNested {
        openskp::EntityId parentDefinition = 0;
        openskp::EntityId childDefinition = 0;
        Transform transform;
        bool baseOccurrence = false;
        std::string name;
        bool hidden = false;
        std::optional<openskp::EntityId> persistentId;
    };
    struct PendingTopLevel {
        openskp::EntityId childDefinition = 0;
        Transform transform;
        std::string name;
        bool hidden = false;
        std::optional<openskp::EntityId> persistentId;
    };

    struct ImportedAnnotations {
        std::vector<Segment> guides;
        std::vector<PointMarker> points;
        std::vector<Dimension> dimensions;
        std::vector<TextLabel> texts;
    };

    std::map<openskp::EntityId, ComponentRecord> componentsByDefinition;
    std::vector<PendingNested> nestedPlacements;
    std::vector<PendingTopLevel> topLevelPlacements;
    std::vector<std::pair<int, Vec3>> pendingFaceGrains;
    /// Annotations defined inside a SketchUp definition, already transformed
    /// into Workbench's world frame for its base occurrence.
    std::map<openskp::EntityId, ImportedAnnotations> definitionAnnotations;
    /// The Workbench group created for a single-placement leaf group definition.
    std::map<openskp::EntityId, int> groupIdByDefinition;

    /// Reads a definition's guides, points, dimensions and labels in its local
    /// space and stores them in world coordinates, transformed by `world`.
    void collectAnnotations(openskp::EntityId definitionId, const openskp::Definition& definition,
                            const Transform& world)
    {
        ImportedAnnotations annotations;
        for (const openskp::ConstructionLine& guide : definition.construction_lines) {
            if (!guide.start || !guide.end) continue;
            const Vec3 a = world.apply(*guide.start);
            const Vec3 b = world.apply(*guide.end);
            if (!finitePoint(a) || !finitePoint(b) ||
                glm::distance(a, b) <= kWeldTolerance)
                continue;
            Segment segment{a, b};
            annotations.guides.push_back(segment);
        }
        for (const openskp::ConstructionPoint& point : definition.construction_points) {
            const Vec3 position = world.apply(point.position);
            if (!finitePoint(position)) continue;
            PointMarker marker{position};
            annotations.points.push_back(marker);
        }
        for (const openskp::Dimension& dimension : definition.dimensions) {
            if (!dimension.a || !dimension.b) continue;
            const Vec3 a = world.apply(*dimension.a);
            const Vec3 b = world.apply(*dimension.b);
            Vec3 offset(0.0);
            if (dimension.offset_vector) offset = world.applyVector(*dimension.offset_vector);
            if (!finitePoint(a) || !finitePoint(b) || !finitePoint(offset) ||
                glm::distance(a, b) <= kWeldTolerance)
                continue;
            Dimension item;
            item.a = a;
            item.b = b;
            item.offset = offset;
            annotations.dimensions.push_back(item);
        }
        for (const openskp::TextEntity& text : definition.texts) {
            if (!text.point || text.text.empty()) continue;
            const Vec3 anchor = world.apply(*text.point);
            Vec3 position = anchor;
            if (text.display_leader && text.leader && text.leader_type == 2)
                position = anchor + world.applyVector(*text.leader);
            if (!finitePoint(anchor) || !finitePoint(position)) continue;
            TextLabel label;
            label.text = text.text;
            label.position = position;
            if (text.display_leader && glm::distance(anchor, position) > kWeldTolerance) {
                label.anchor = anchor;
                label.hasLeader = true;
            } else {
                label.position = anchor;
            }
            annotations.texts.push_back(label);
        }
        if (!annotations.guides.empty() || !annotations.points.empty() ||
            !annotations.dimensions.empty() || !annotations.texts.empty())
            definitionAnnotations[definitionId] = std::move(annotations);
    }

    /// Adds `definition`'s own vertices and faces, transformed by `world`. New
    /// face indices are appended to `outFaces`.
    void appendOwnFaces(const openskp::Definition& definition, const Transform& world,
                        std::vector<int>& outFaces)
    {
        Mesh& mesh = document.mesh();
        std::map<openskp::EntityId, int> vertexIndices;
        for (const auto& [id, vertex] : definition.vertices) {
            const Vec3 position = world.apply({vertex.x, vertex.y, vertex.z});
            if (!finitePoint(position)) return;
            vertexIndices.emplace(id, mesh.addVertex(position));
        }

        // SketchUp stores soft edges (not drawn) and smooth edges (averaged
        // shading) independently. Workbench has one softened-edge flag that
        // does both, so either flag marks the imported edge smooth. Collect the
        // pairs now so they can be applied after faces are added or merged.
        std::set<std::pair<int, int>> smoothPairs;
        for (const auto& [faceId, face] : definition.faces) {
            (void)faceId;
            for (const std::vector<openskp::CoEdge>& loop : face.loops) {
                for (const openskp::CoEdge& coedge : loop) {
                    const auto edgeIt = definition.edges.find(coedge.edge_id);
                    if (edgeIt == definition.edges.end()) continue;
                    const openskp::Edge& edge = edgeIt->second;
                    if (!edge.soft && !edge.smooth) continue;
                    const auto a = vertexIndices.find(edge.v1_id);
                    const auto b = vertexIndices.find(edge.v2_id);
                    if (a == vertexIndices.end() || b == vertexIndices.end()) continue;
                    smoothPairs.insert(std::minmax(a->second, b->second));
                }
            }
        }

        const auto addLoop = [&](const std::vector<int>& loop,
                                 const std::vector<std::vector<int>>& loopHoles) {
            int added = mesh.addFace(loop, loopHoles);
            if (added < 0) added = mesh.addFaceImpl(loop, loopHoles, true);
            if (added < 0) {
                // A mirrored or differently wound face can be refused on the
                // first ordering; the opposite outer winding is the same patch.
                std::vector<int> reversed(loop.rbegin(), loop.rend());
                added = mesh.addFace(reversed, loopHoles);
                if (added < 0) added = mesh.addFaceImpl(reversed, loopHoles, true);
            }
            return added >= 0;
        };

        struct ImportedFace {
            std::vector<int> outer;
            std::vector<std::vector<int>> holes;
            bool hasColor = false;
            Vec3 color{1.0};
            FaceFinish finish = FaceFinish::Plain;
            bool hasFaceGrain = false;
            Vec3 faceGrain{0.0};
            bool simple = false;
            Vec3 normal{0.0};
        };
        std::vector<ImportedFace> records;
        records.reserve(definition.faces.size());
        for (const auto& [faceId, face] : definition.faces) {
            (void)faceId;
            if (face.loops.empty()) continue;
            ImportedFace record;
            record.outer = loopFromFace(definition, face.loops.front(), vertexIndices);
            if (record.outer.size() < 3) continue;
            bool badHole = false;
            for (std::size_t holeIndex = 1; holeIndex < face.loops.size(); ++holeIndex) {
                std::vector<int> hole =
                    loopFromFace(definition, face.loops[holeIndex], vertexIndices);
                if (hole.size() < 3) {
                    badHole = true;
                    break;
                }
                record.holes.push_back(std::move(hole));
            }
            if (badHole) continue;

            record.hasColor = false;
            record.color = materialColor(model, face.material_id, &record.hasColor);
            if (!record.hasColor)
                record.color = materialColor(model, face.back_material_id, &record.hasColor);
            if (const openskp::ParsedAttribute* attribute =
                    workbenchAttribute(face.attribute_dictionaries, "finish"))
                record.finish = finishFromName(attribute->text);
            if (const openskp::ParsedAttribute* attribute =
                    workbenchAttribute(face.attribute_dictionaries, "grain"))
                record.hasFaceGrain = parseVectorText(attribute->text, &record.faceGrain);

            if (record.holes.empty()) {
                std::set<int> uniqueVertices(record.outer.begin(), record.outer.end());
                if (uniqueVertices.size() == record.outer.size()) {
                    const auto& positions = mesh.vertices();
                    Vec3 areaVector(0.0);
                    for (std::size_t i = 0; i < record.outer.size(); ++i) {
                        const Vec3& a = positions[record.outer[i]].position;
                        const Vec3& b =
                            positions[record.outer[(i + 1) % record.outer.size()]].position;
                        areaVector += glm::cross(a, b);
                    }
                    if (glm::length(areaVector) > kGeometryEpsilon) {
                        record.simple = true;
                        record.normal = areaVector;
                    }
                }
            }
            records.push_back(std::move(record));
        }

        const auto sameProperties = [](const ImportedFace& a, const ImportedFace& b) {
            if (a.hasColor != b.hasColor) return false;
            if (a.hasColor && (a.color.x != b.color.x || a.color.y != b.color.y ||
                               a.color.z != b.color.z))
                return false;
            if (a.finish != b.finish) return false;
            if (a.hasFaceGrain != b.hasFaceGrain) return false;
            return !a.hasFaceGrain || (a.faceGrain.x == b.faceGrain.x &&
                                       a.faceGrain.y == b.faceGrain.y &&
                                       a.faceGrain.z == b.faceGrain.z);
        };

        // SketchUp can store a planar face as triangles joined by soft/smooth
        // diagonals. Hovering one triangle then highlights half of what looks
        // like a single square, so coplanar, smooth-adjacent, identically
        // painted simple faces are merged into one polygon before adding.
        std::vector<int> parent(records.size());
        for (std::size_t i = 0; i < parent.size(); ++i) parent[i] = static_cast<int>(i);
        const auto findRoot = [&parent](int index) {
            while (parent[index] != index) {
                parent[index] = parent[parent[index]];
                index = parent[index];
            }
            return index;
        };
        const auto unite = [&](int a, int b) {
            a = findRoot(a);
            b = findRoot(b);
            if (a != b) parent[a] = b;
        };

        struct EdgeUse {
            int face = -1;
            bool forward = true;
        };
        std::map<std::pair<int, int>, std::vector<EdgeUse>> edgeUses;
        for (std::size_t i = 0; i < records.size(); ++i) {
            if (!records[i].simple) continue;
            const std::vector<int>& loop = records[i].outer;
            for (std::size_t k = 0; k < loop.size(); ++k) {
                const int a = loop[k];
                const int b = loop[(k + 1) % loop.size()];
                edgeUses[std::minmax(a, b)].push_back(EdgeUse{static_cast<int>(i), a < b});
            }
        }
        for (const auto& [edge, uses] : edgeUses) {
            if (uses.size() != 2 || uses[0].face == uses[1].face) continue;
            if (!smoothPairs.count(edge)) continue;
            if (uses[0].forward == uses[1].forward) continue;
            const ImportedFace& first = records[uses[0].face];
            const ImportedFace& second = records[uses[1].face];
            if (!sameProperties(first, second)) continue;
            const Vec3 firstNormal = glm::normalize(first.normal);
            const Vec3 secondNormal = glm::normalize(second.normal);
            if (glm::dot(firstNormal, secondNormal) < 1.0 - 1e-9) continue;
            const Vec3& firstPoint = mesh.vertices()[first.outer.front()].position;
            const Vec3& secondPoint = mesh.vertices()[second.outer.front()].position;
            if (std::abs(glm::dot(firstNormal, secondPoint - firstPoint)) > 1e-7) continue;
            unite(uses[0].face, uses[1].face);
        }

        std::map<int, std::vector<int>> mergeGroups;
        for (std::size_t i = 0; i < records.size(); ++i) {
            if (records[i].simple) mergeGroups[findRoot(static_cast<int>(i))].push_back(
                static_cast<int>(i));
        }

        const auto applyProperties = [&](const ImportedFace& record, int facesBefore) {
            for (int faceIndex = facesBefore; faceIndex < mesh.faceCount(); ++faceIndex) {
                outFaces.push_back(faceIndex);
                if (record.hasColor) mesh.setFaceColor(faceIndex, record.color);
                if (record.finish != FaceFinish::Plain)
                    mesh.setFaceFinish(faceIndex, record.finish);
                if (record.hasFaceGrain)
                    pendingFaceGrains.emplace_back(faceIndex, record.faceGrain);
            }
        };

        std::vector<char> merged(records.size(), 0);
        for (const auto& [root, members] : mergeGroups) {
            (void)root;
            if (members.size() < 2) continue;
            std::map<std::pair<int, int>, int> edges;
            for (int member : members) {
                const std::vector<int>& loop = records[member].outer;
                for (std::size_t k = 0; k < loop.size(); ++k) {
                    const int a = loop[k];
                    const int b = loop[(k + 1) % loop.size()];
                    const auto reverse = edges.find({b, a});
                    if (reverse != edges.end()) {
                        if (--reverse->second == 0) edges.erase(reverse);
                        continue;
                    }
                    const auto forward = edges.find({a, b});
                    if (forward != edges.end())
                        ++forward->second;
                    else
                        edges.emplace(std::make_pair(a, b), 1);
                }
            }
            bool bad = edges.empty();
            for (const auto& [edge, count] : edges) {
                (void)edge;
                if (count != 1) bad = true;
            }
            if (bad) continue;

            std::map<int, int> nextVertex;
            for (const auto& [edge, count] : edges) {
                (void)count;
                if (!nextVertex.emplace(edge.first, edge.second).second) {
                    bad = true;
                    break;
                }
            }
            if (bad) continue;

            std::vector<std::vector<int>> cycles;
            while (!nextVertex.empty()) {
                const int start = nextVertex.begin()->first;
                int current = start;
                std::vector<int> cycle;
                for (std::size_t guard = 0; guard <= edges.size(); ++guard) {
                    const auto step = nextVertex.find(current);
                    if (step == nextVertex.end()) {
                        bad = true;
                        break;
                    }
                    cycle.push_back(current);
                    current = step->second;
                    nextVertex.erase(step);
                    if (current == start) break;
                }
                if (bad || current != start || cycle.size() < 3) {
                    bad = true;
                    break;
                }
                cycles.push_back(std::move(cycle));
            }
            if (bad || cycles.empty()) continue;

            const Vec3 normal = glm::normalize(records[members.front()].normal);
            const auto& positions = mesh.vertices();
            const auto signedArea = [&](const std::vector<int>& cycle) {
                Vec3 sum(0.0);
                for (std::size_t i = 0; i < cycle.size(); ++i) {
                    const Vec3& a = positions[cycle[i]].position;
                    const Vec3& b = positions[cycle[(i + 1) % cycle.size()]].position;
                    sum += glm::cross(a, b);
                }
                return glm::dot(sum, normal);
            };
            int outerIndex = -1;
            double largest = 0.0;
            for (std::size_t i = 0; i < cycles.size(); ++i) {
                const double magnitude = std::abs(signedArea(cycles[i]));
                if (magnitude > largest) {
                    largest = magnitude;
                    outerIndex = static_cast<int>(i);
                }
            }
            if (outerIndex < 0 || largest <= 0.0 || signedArea(cycles[outerIndex]) < 0.0)
                continue;
            std::vector<std::vector<int>> holes;
            bool holeOk = true;
            for (std::size_t i = 0; i < cycles.size(); ++i) {
                if (static_cast<int>(i) == outerIndex) continue;
                if (signedArea(cycles[i]) >= 0.0) {
                    holeOk = false;
                    break;
                }
                holes.push_back(cycles[i]);
            }
            if (!holeOk) continue;

            const int facesBefore = mesh.faceCount();
            if (!addLoop(cycles[outerIndex], holes)) continue;
            for (int member : members) merged[member] = 1;
            applyProperties(records[members.front()], facesBefore);
        }

        for (std::size_t i = 0; i < records.size(); ++i) {
            if (merged[i]) continue;
            const ImportedFace& record = records[i];
            const int facesBefore = mesh.faceCount();
            bool added = addLoop(record.outer, record.holes);
            if (!added && record.holes.empty()) {
                // A loop that revisits a vertex is not one polygon. If it
                // decomposes into several simple cycles, the face is the
                // region wound the same way as the largest cycle: a cycle
                // wound the other way is a reversed sliver from the tangled
                // loop, not part of the face.
                const std::vector<std::vector<int>> cycles = splitRevisitedLoop(record.outer);
                if (cycles.size() > 1) {
                    const auto& vertices = mesh.vertices();
                    auto areaVector = [&](const std::vector<int>& cycle) {
                        Vec3 sum(0.0);
                        for (std::size_t k = 0; k < cycle.size(); ++k) {
                            const Vec3& a = vertices[cycle[k]].position;
                            const Vec3& b = vertices[cycle[(k + 1) % cycle.size()]].position;
                            sum += glm::cross(a, b);
                        }
                        return sum;
                    };
                    std::vector<Vec3> areas;
                    areas.reserve(cycles.size());
                    std::size_t dominant = 0;
                    for (std::size_t k = 0; k < cycles.size(); ++k) {
                        areas.push_back(areaVector(cycles[k]));
                        if (glm::length(areas.back()) > glm::length(areas[dominant]))
                            dominant = k;
                    }
                    bool anyAdded = false;
                    for (std::size_t k = 0; k < cycles.size(); ++k) {
                        if (glm::dot(areas[k], areas[dominant]) <= 0.0) continue;
                        if (addLoop(cycles[k], {})) anyAdded = true;
                    }
                    added = anyAdded;
                }
            }
            if (!added) continue;
            applyProperties(record, facesBefore);
        }

        for (const auto& [a, b] : smoothPairs)
            mesh.setEdgeSmoothBetween(a, b, true);
    }

    /// Flattens `definitionId` and everything it contains at `world`. Used for a
    /// simple top-level SketchUp leaf group, which Workbench represents as one
    /// flat face set; groups with nested parts keep their hierarchy as
    /// component definitions and placements.
    bool appendDefinitionSubtree(openskp::EntityId definitionId, const Transform& world,
                                 std::vector<int>& outFaces)
    {
        if (activeDefinitions.count(definitionId)) return false;
        const auto definitionIt = model.definitions.find(definitionId);
        if (definitionIt == model.definitions.end()) return false;

        activeDefinitions.insert(definitionId);
        appendOwnFaces(definitionIt->second, world, outFaces);
        for (const openskp::Instance& instance : definitionIt->second.instances) {
            if (!instance.ref_idx) continue;
            if (!model.definitions.count(*instance.ref_idx)) continue;
            appendDefinitionSubtree(
                *instance.ref_idx,
                compose(world, Transform::fromOpenSkp(instance.matrix)), outFaces);
        }
        activeDefinitions.erase(definitionId);
        return true;
    }

    /// Creates the Workbench component definition for a SketchUp component or
    /// nested-group definition the first time any occurrence of it is reached.
    /// `base` is the world transform chosen for its base occurrence; the
    /// definition's own geometry is baked there, and nested component or group
    /// occurrences become placements relative to the chosen base transforms.
    bool importComponentDefinition(openskp::EntityId definitionId, const Transform& base,
                                   const std::string& componentName,
                                   const openskp::ParsedAttrDictionaries* placementAttributes = nullptr)
    {
        if (componentsByDefinition.count(definitionId)) return false;
        if (activeDefinitions.count(definitionId)) return false;
        const auto definitionIt = model.definitions.find(definitionId);
        if (definitionIt == model.definitions.end()) return false;
        const openskp::Definition& definition = definitionIt->second;

        activeDefinitions.insert(definitionId);
        ComponentRecord record;
        record.base = base;
        record.name = componentName;
        componentsByDefinition.emplace(definitionId, record);

        std::vector<int> ownFaces;
        appendOwnFaces(definition, base, ownFaces);
        collectAnnotations(definitionId, definition, base);

        ComponentRecord& ownRecord = componentsByDefinition.at(definitionId);
        Vec3 grain(0.0);
        bool hasGrain = definitionGrain(definition, &grain);
        if (!hasGrain && placementAttributes) {
            if (const openskp::ParsedAttribute* attribute =
                    workbenchAttribute(*placementAttributes, "grain"))
                hasGrain = parseVectorText(attribute->text, &grain);
        }
        if (!ownFaces.empty()) {
            const int componentId = document.createComponent(ownFaces, componentName);
            if (componentId >= 0) {
                ownRecord.componentId = componentId;
                ownRecord.usable = true;
                if (hasGrain) document.setComponentGrain(componentId, grain);
            }
        }

        bool hasChildPlacement = false;
        for (const openskp::Instance& instance : definition.instances) {
            if (!instance.ref_idx) continue;
            const auto childIt = model.definitions.find(*instance.ref_idx);
            if (childIt == model.definitions.end()) continue;
            if (activeDefinitions.count(*instance.ref_idx)) continue;

            const Transform local = Transform::fromOpenSkp(instance.matrix);
            const auto seen = componentsByDefinition.find(*instance.ref_idx);
            if (seen == componentsByDefinition.end()) {
                const Transform childBase = compose(base, local);
                // Keep the definition name independent of the placement name:
                // an unnamed definition lets createComponent assign its default
                // label instead of taking the first instance's name too.
                const std::string childName = childIt->second.name;
                if (!importComponentDefinition(*instance.ref_idx, childBase, childName,
                                               &instance.attribute_dictionaries))
                    continue;
                // The child's base geometry was baked at this occurrence, so
                // the placement that represents it in the parent body is
                // structural and sits at identity.
                nestedPlacements.push_back(PendingNested{
                    definitionId, *instance.ref_idx, Transform::identity(), true, instance.name,
                    instance.hidden, instance.id});
                hasChildPlacement = true;
            } else {
                if (!seen->second.usable) continue;
                // Both transforms map base geometry into the shared mesh/world
                // frame: base(parent) * local * inverse(base(child)) maps the
                // child's baked coordinates into the parent's baked coordinates.
                const Transform relative =
                    compose(compose(base, local), inverse(seen->second.base));
                nestedPlacements.push_back(PendingNested{definitionId, *instance.ref_idx,
                                                         relative, false, instance.name,
                                                         instance.hidden, instance.id});
                hasChildPlacement = true;
            }
        }

        activeDefinitions.erase(definitionId);
        ComponentRecord& finished = componentsByDefinition.at(definitionId);
        if (finished.componentId < 0 && hasChildPlacement) {
            finished.needsEmpty = true;
            finished.usable = true;
        }
        if (!finished.usable) {
            componentsByDefinition.erase(definitionId);
            // Placements already recorded from this definition to its children
            // cannot stand without the parent definition; drop them.
            nestedPlacements.erase(
                std::remove_if(nestedPlacements.begin(), nestedPlacements.end(),
                               [definitionId](const PendingNested& placement) {
                                   return placement.parentDefinition == definitionId;
                               }),
                nestedPlacements.end());
            return false;
        }
        return true;
    }
};

}  // namespace

bool loadSkpFile(Document& document, const std::string& path, std::string* error)
{
    try {
        openskp::SkpFile file = openskp::SkpFile::open(fromUtf8(path));
        openskp::SkpModel model = file.parse();

        std::set<openskp::EntityId> countingActive;
        std::map<openskp::EntityId, std::size_t> countingMemo;
        if (flattenedFaceCount(model, model.root(), countingActive, countingMemo,
                               kMaxImportedFaces) > kMaxImportedFaces) {
            if (error)
                *error = "The SketchUp model has too many component instances to import "
                         "(more than one million faces).";
            return false;
        }

        Document imported;
        imported.setHistorySuspended(true);
        Importer importer{model, imported, {}, {}, {}, {}, {}};

        std::vector<int> rootFaces;
        importer.appendOwnFaces(model.root(), Transform::identity(), rootFaces);

        std::map<openskp::EntityId, int> rootReferenceCounts;
        for (const openskp::Instance& instance : model.root().instances)
            if (instance.ref_idx) ++rootReferenceCounts[*instance.ref_idx];

        for (const openskp::Instance& instance : model.root().instances) {
            if (!instance.ref_idx) continue;
            const auto definitionIt = model.definitions.find(*instance.ref_idx);
            if (definitionIt == model.definitions.end()) continue;
            const openskp::Definition& definition = definitionIt->second;
            if (importer.activeDefinitions.count(*instance.ref_idx)) continue;

            const Transform world = Transform::fromOpenSkp(instance.matrix);
            const bool isGroup = definition.is_group || instance.is_group;
            std::string name = instance.name;
            if (name.empty()) name = definition.name;

            // A single top-level leaf group stays a Workbench Group. A group
            // with nested parts (or one shared by several placements) uses the
            // component definition/placement path so its hierarchy survives.
            if (isGroup && definition.instances.empty() &&
                rootReferenceCounts[*instance.ref_idx] == 1) {
                std::vector<int> faces;
                if (importer.appendDefinitionSubtree(*instance.ref_idx, world, faces) &&
                    !faces.empty()) {
                    const int groupId = imported.createGroup(faces, name);
                    Vec3 grain(0.0);
                    bool hasGrain = definitionGrain(definition, &grain);
                    if (!hasGrain &&
                        workbenchAttribute(instance.attribute_dictionaries, "grain"))
                        hasGrain = parseVectorText(
                            workbenchAttribute(instance.attribute_dictionaries, "grain")->text,
                            &grain);
                    if (groupId > 0) {
                        if (hasGrain) imported.setGroupGrain(groupId, grain);
                        importer.groupIdByDefinition[*instance.ref_idx] = groupId;
                        importer.collectAnnotations(*instance.ref_idx, definition, world);
                    }
                }
                continue;
            }

            const auto seen = importer.componentsByDefinition.find(*instance.ref_idx);
            if (seen == importer.componentsByDefinition.end()) {
                // The first occurrence of a definition becomes its base
                // geometry in the shared mesh; any later occurrence is stored
                // relative to that base.
                importer.importComponentDefinition(*instance.ref_idx, world, name,
                                                   &instance.attribute_dictionaries);
            } else if (seen->second.usable) {
                const Transform relative = compose(world, inverse(seen->second.base));
                importer.topLevelPlacements.push_back(Importer::PendingTopLevel{
                    *instance.ref_idx, relative, instance.name, instance.hidden, instance.id});
            }
        }

        // Root-level annotations and loose geometry were dropped by earlier
        // importers; restore the ones that have a Workbench counterpart.
        const openskp::Definition& root = model.root();
        for (const openskp::ConstructionLine& guide : root.construction_lines) {
            if (!guide.start || !guide.end) continue;
            imported.addGuide(pointFromInches(*guide.start), pointFromInches(*guide.end));
        }
        for (const openskp::ConstructionPoint& point : root.construction_points)
            imported.addPoint(pointFromInches(point.position));
        for (const openskp::Dimension& dimension : root.dimensions) {
            if (!dimension.a || !dimension.b) continue;
            Vec3 offset(0.0);
            if (dimension.offset_vector) offset = pointFromInches(*dimension.offset_vector);
            imported.addDimension(pointFromInches(*dimension.a), pointFromInches(*dimension.b),
                                  offset);
        }
        for (const openskp::TextEntity& text : root.texts) {
            if (!text.point || text.text.empty()) continue;
            const Vec3 anchor = pointFromInches(*text.point);
            Vec3 position = anchor;
            if (text.display_leader && text.leader && text.leader_type == 2)
                position = pointFromInches({(*text.point)[0] + (*text.leader)[0],
                                            (*text.point)[1] + (*text.leader)[1],
                                            (*text.point)[2] + (*text.leader)[2]});
            if (glm::distance(anchor, position) > kWeldTolerance)
                imported.addText(anchor, position, text.text);
            else
                imported.addText(anchor, text.text);
        }
        {
            std::set<openskp::EntityId> faceEdges;
            for (const auto& [faceId, face] : root.faces) {
                (void)faceId;
                for (const std::vector<openskp::CoEdge>& loop : face.loops)
                    for (const openskp::CoEdge& coedge : loop)
                        faceEdges.insert(coedge.edge_id);
            }
            std::vector<Segment> loose;
            for (const auto& [edgeId, edge] : root.edges) {
                if (faceEdges.count(edgeId)) continue;
                const auto v1 = root.vertices.find(edge.v1_id);
                const auto v2 = root.vertices.find(edge.v2_id);
                if (v1 == root.vertices.end() || v2 == root.vertices.end()) continue;
                const Vec3 a = pointFromInches({v1->second.x, v1->second.y, v1->second.z});
                const Vec3 b = pointFromInches({v2->second.x, v2->second.y, v2->second.z});
                if (finitePoint(a) && finitePoint(b)) loose.push_back(Segment{a, b});
            }
            if (!loose.empty()) imported.addLooseSegments(loose);
        }

        // Assembly definitions with no faces of their own need their child
        // placements linked before they are meaningful; create them after every
        // face-bearing definition so collection creation cannot prune them.
        for (auto& entry : importer.componentsByDefinition) {
            Importer::ComponentRecord& record = entry.second;
            if (record.componentId >= 0 || !record.needsEmpty) continue;
            record.componentId = imported.createEmptyComponent(record.name);
        }

        // Annotations defined inside a component or leaf group are stored once
        // at the base occurrence in world coordinates and owned by that
        // collection, so the exporter writes them back into its definition.
        const auto applyAnnotations = [&imported](const Importer::ImportedAnnotations& annotations,
                                                  const AnnotationOwner& owner) {
            for (const Segment& guide : annotations.guides)
                imported.addGuide(guide.a, guide.b, guide.dotted, owner);
            for (const PointMarker& point : annotations.points)
                imported.addPoint(point.position, owner);
            for (const Dimension& dimension : annotations.dimensions)
                imported.addDimension(dimension.a, dimension.b, dimension.offset, owner);
            for (const TextLabel& label : annotations.texts) {
                if (label.hasLeader)
                    imported.addText(label.anchor, label.position, label.text, owner);
                else
                    imported.addText(label.position, label.text, owner);
            }
        };
        for (const auto& [definitionId, record] : importer.componentsByDefinition) {
            if (record.componentId < 0) continue;
            const auto found = importer.definitionAnnotations.find(definitionId);
            if (found == importer.definitionAnnotations.end()) continue;
            AnnotationOwner owner;
            owner.kind = AnnotationOwner::Kind::Component;
            owner.id = record.componentId;
            applyAnnotations(found->second, owner);
        }
        for (const auto& [definitionId, groupId] : importer.groupIdByDefinition) {
            const auto found = importer.definitionAnnotations.find(definitionId);
            if (found == importer.definitionAnnotations.end()) continue;
            AnnotationOwner owner;
            owner.kind = AnnotationOwner::Kind::Group;
            owner.id = groupId;
            applyAnnotations(found->second, owner);
        }

        std::vector<int> modelHidden;
        std::map<openskp::EntityId, int> instanceIdByPersistent;
        for (const Importer::PendingNested& placement : importer.nestedPlacements) {
            const auto parentIt = importer.componentsByDefinition.find(placement.parentDefinition);
            const auto childIt = importer.componentsByDefinition.find(placement.childDefinition);
            if (parentIt == importer.componentsByDefinition.end() ||
                childIt == importer.componentsByDefinition.end())
                continue;
            if (parentIt->second.componentId < 0 || childIt->second.componentId < 0) continue;
            const int created = imported.addNestedComponentInstance(
                parentIt->second.componentId, childIt->second.componentId,
                toInstanceTransform(placement.transform), placement.baseOccurrence);
            if (created > 0) {
                if (!placement.name.empty())
                    imported.renameComponentInstance(created, placement.name);
                if (placement.hidden) modelHidden.push_back(created);
                if (placement.persistentId)
                    instanceIdByPersistent.emplace(*placement.persistentId, created);
            }
        }
        for (const Importer::PendingTopLevel& placement : importer.topLevelPlacements) {
            const auto childIt = importer.componentsByDefinition.find(placement.childDefinition);
            if (childIt == importer.componentsByDefinition.end() ||
                childIt->second.componentId < 0)
                continue;
            const int created = imported.addComponentInstance(
                childIt->second.componentId, toInstanceTransform(placement.transform));
            if (created > 0) {
                if (!placement.name.empty())
                    imported.renameComponentInstance(created, placement.name);
                if (placement.hidden) modelHidden.push_back(created);
                if (placement.persistentId)
                    instanceIdByPersistent.emplace(*placement.persistentId, created);
            }
        }
        if (!modelHidden.empty()) imported.setHiddenInstances(modelHidden);

        for (const auto& [faceIndex, grain] : importer.pendingFaceGrains) {
            if (faceIndex >= 0 && faceIndex < imported.mesh().faceCount())
                imported.setFaceGrain(faceIndex, grain);
        }

        const std::vector<int> documentHidden = imported.hiddenComponentInstances();
        for (const openskp::Page& page : model.pages) {
            if (page.use_camera() && !*page.use_camera()) continue;
            if (!page.eye || !page.target) continue;
            CameraView view;
            if (!cameraViewFromSketchUp(*page.eye, *page.target, page.parallel,
                                        page.ortho_height, &view))
                continue;
            const bool capturesObjects = page.use_hidden_objects().value_or(false);
            const bool capturesGeometry = page.use_hidden_geometry().value_or(false);
            const bool capturesHidden = capturesObjects || capturesGeometry ||
                                        (!page.capture_flags && !page.hidden_entity_ids.empty());
            if (capturesHidden) {
                std::vector<int> pageHidden;
                for (openskp::EntityId persistentId : page.hidden_entity_ids) {
                    const auto found = instanceIdByPersistent.find(persistentId);
                    if (found == instanceIdByPersistent.end()) continue;
                    if (std::find(pageHidden.begin(), pageHidden.end(), found->second) ==
                        pageHidden.end())
                        pageHidden.push_back(found->second);
                }
                imported.setHiddenInstances(pageHidden);
            } else {
                imported.setHiddenInstances(documentHidden);
            }
            imported.addScene(page.name, view);
        }
        imported.setHiddenInstances(documentHidden);

        imported.setHistorySuspended(false);
        imported.clearHistory();
        document = std::move(imported);
        return true;
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
        return false;
    } catch (...) {
        if (error) *error = "Could not read the SketchUp model.";
        return false;
    }
}

}  // namespace wb
