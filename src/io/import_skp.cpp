#include "import_skp.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <openskp/model.hpp>
#include <openskp/parser.hpp>

#include "model/document.h"

namespace wb {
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

bool finitePoint(const Vec3& point)
{
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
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

    /// Adds `definition`'s own faces and recursively the faces of every placed
    /// child instance, transforming all of them by `world`. New face indices
    /// are appended to `outFaces` so the top-level group/component can claim
    /// them while nested collections are flattened into it.
    void appendDefinition(const openskp::Definition& definition, const Transform& world,
                          std::vector<int>& outFaces, bool includeInstances = true)
    {
        Mesh& mesh = document.mesh();
        std::map<openskp::EntityId, int> vertexIndices;
        for (const auto& [id, vertex] : definition.vertices) {
            const Vec3 position = world.apply({vertex.x, vertex.y, vertex.z});
            if (!finitePoint(position)) return;
            vertexIndices.emplace(id, mesh.addVertex(position));
        }

        for (const auto& [faceId, face] : definition.faces) {
            (void)faceId;
            if (face.loops.empty()) continue;
            const std::vector<int> outer = loopFromFace(definition, face.loops.front(), vertexIndices);
            if (outer.size() < 3) continue;
            std::vector<std::vector<int>> holes;
            bool badHole = false;
            for (std::size_t holeIndex = 1; holeIndex < face.loops.size(); ++holeIndex) {
                std::vector<int> hole =
                    loopFromFace(definition, face.loops[holeIndex], vertexIndices);
                if (hole.size() < 3) {
                    badHole = true;
                    break;
                }
                holes.push_back(std::move(hole));
            }
            if (badHole) continue;

            const int facesBefore = mesh.faceCount();
            int added = mesh.addFace(outer, holes);
            if (added < 0) added = mesh.addFaceImpl(outer, holes, true);
            if (added < 0) {
                // A mirrored or differently wound face can be refused on the
                // first ordering; the opposite outer winding is the same patch.
                std::vector<int> reversed(outer.rbegin(), outer.rend());
                added = mesh.addFace(reversed, holes);
                if (added < 0) added = mesh.addFaceImpl(reversed, holes, true);
            }
            if (added < 0) continue;

            bool hasColor = false;
            Vec3 color = materialColor(model, face.material_id, &hasColor);
            if (!hasColor) color = materialColor(model, face.back_material_id, &hasColor);
            for (int faceIndex = facesBefore; faceIndex < mesh.faceCount(); ++faceIndex) {
                outFaces.push_back(faceIndex);
                if (hasColor) mesh.setFaceColor(faceIndex, color);
            }
        }

        if (!includeInstances) return;
        for (const openskp::Instance& instance : definition.instances) {
            if (!instance.ref_idx) continue;
            const auto definitionIt = model.definitions.find(*instance.ref_idx);
            if (definitionIt == model.definitions.end()) continue;
            if (activeDefinitions.count(*instance.ref_idx)) continue;

            std::vector<int> childFaces;
            activeDefinitions.insert(*instance.ref_idx);
            appendDefinition(definitionIt->second,
                             compose(world, Transform::fromOpenSkp(instance.matrix)), childFaces);
            activeDefinitions.erase(*instance.ref_idx);
            outFaces.insert(outFaces.end(), childFaces.begin(), childFaces.end());
        }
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
                *error = "The SketchUp model has too many component instances to flatten "
                         "(more than one million faces).";
            return false;
        }

        Document imported;
        imported.setHistorySuspended(true);
        Importer importer{model, imported, {}};

        std::vector<int> rootFaces;
        importer.appendDefinition(model.root(), Transform::identity(), rootFaces,
                                  /*includeInstances=*/false);

        struct PlacedDefinition {
            int componentId = -1;
            Transform base;
        };
        std::map<openskp::EntityId, PlacedDefinition> linkedDefinitions;

        for (const openskp::Instance& instance : model.root().instances) {
            if (!instance.ref_idx) continue;
            const auto definitionIt = model.definitions.find(*instance.ref_idx);
            if (definitionIt == model.definitions.end()) continue;
            const openskp::Definition& definition = definitionIt->second;
            if (importer.activeDefinitions.count(*instance.ref_idx)) continue;

            const Transform world = Transform::fromOpenSkp(instance.matrix);
            const bool isGroup = definition.is_group || instance.is_group;
            if (!isGroup) {
                const auto seen = linkedDefinitions.find(*instance.ref_idx);
                if (seen != linkedDefinitions.end()) {
                    // A repeated top-level component definition becomes a linked
                    // placement: the first instance is the base geometry in the
                    // mesh, so later placements store the transform relative to it.
                    const Transform relative = compose(inverse(seen->second.base), world);
                    const int placed = imported.addComponentInstance(
                        seen->second.componentId, toInstanceTransform(relative));
                    if (placed > 0 && !instance.name.empty())
                        imported.renameComponentInstance(placed, instance.name);
                    continue;
                }
            }

            std::vector<int> faces;
            importer.activeDefinitions.insert(*instance.ref_idx);
            importer.appendDefinition(definition, world, faces);
            importer.activeDefinitions.erase(*instance.ref_idx);
            if (faces.empty()) continue;

            std::string name = instance.name;
            if (name.empty()) name = definition.name;
            if (isGroup) {
                imported.createGroup(faces, name);
            } else {
                const int component = imported.createComponent(faces, name);
                if (component >= 0)
                    linkedDefinitions.emplace(*instance.ref_idx,
                                              PlacedDefinition{component, world});
            }
        }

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
