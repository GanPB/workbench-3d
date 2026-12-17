#include "export_skp.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <openskp/create.hpp>

#include "model/document.h"

namespace wb {
namespace {

/// Workbench stores metres; SketchUp's native unit (and OpenSKP's writer
/// coordinates) is inches.
constexpr double kMetresToInches = 1.0 / 0.0254;

std::filesystem::path fromUtf8(const std::string& text)
{
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

int colorKey(const Vec3& color)
{
    const auto channel = [](double value) {
        const double clamped = std::clamp(value, 0.0, 1.0);
        return static_cast<int>(std::lround(clamped * 255.0)) & 0xff;
    };
    return (channel(color.x) << 16) | (channel(color.y) << 8) | channel(color.z);
}

openskp::Color3 colorFromKey(int key)
{
    return openskp::Color3{static_cast<std::uint8_t>((key >> 16) & 0xff),
                           static_cast<std::uint8_t>((key >> 8) & 0xff),
                           static_cast<std::uint8_t>(key & 0xff)};
}

std::vector<openskp::Point3> loopInInches(const Mesh& mesh,
                                          const std::vector<int>& loop)
{
    std::vector<openskp::Point3> points;
    points.reserve(loop.size());
    for (int vertex : loop) {
        if (vertex < 0 || vertex >= mesh.vertexCount()) return {};
        const Vec3& position = mesh.vertices()[static_cast<std::size_t>(vertex)].position;
        points.push_back({position.x * kMetresToInches, position.y * kMetresToInches,
                          position.z * kMetresToInches});
    }
    return points;
}

openskp::InstanceOptions instanceOptions(const ComponentInstance& instance)
{
    openskp::InstanceOptions options;
    if (!instance.name.empty()) options.name = instance.name;
    const auto& m = instance.transform.matrix;
    options.translation = {m[3] * kMetresToInches, m[7] * kMetresToInches,
                           m[11] * kMetresToInches};
    options.matrix3x3 = openskp::Matrix3x3{m[0], m[1], m[2],
                                           m[4], m[5], m[6],
                                           m[8], m[9], m[10]};
    return options;
}

}  // namespace

bool exportSkpFile(const Document& document, const std::string& path, std::string* error)
{
    const Mesh& mesh = document.mesh();
    if (mesh.faceCount() == 0) {
        if (error) *error = "There is nothing to export: the model has no faces.";
        return false;
    }

    try {
        auto builder = openskp::create();

        // Every material must be registered before definitions, layers and
        // geometry. Workbench colours are per face, so each distinct quantised
        // colour becomes one SketchUp material.
        std::map<int, openskp::Color3> colors;
        for (int face = 0; face < mesh.faceCount(); ++face) {
            if (!mesh.hasFaceColor(face)) continue;
            const int key = colorKey(mesh.faceColor(face));
            colors.emplace(key, colorFromKey(key));
        }
        std::map<int, int> materialHandles;
        for (const auto& [key, color] : colors) {
            materialHandles[key] =
                builder->add_material("Colour " + std::to_string(key), color);
        }

        const auto addFace = [&](auto& target, int face) -> bool {
            const std::vector<std::vector<int>> loops = mesh.faceLoops(face);
            if (loops.empty() || loops.front().size() < 3) return false;
            std::vector<openskp::Point3> outer = loopInInches(mesh, loops.front());
            if (outer.size() < 3) return false;

            openskp::FaceOptions options;
            for (std::size_t hole = 1; hole < loops.size(); ++hole) {
                std::vector<openskp::Point3> holePoints = loopInInches(mesh, loops[hole]);
                if (holePoints.size() >= 3) options.holes.push_back(std::move(holePoints));
            }
            if (mesh.hasFaceColor(face)) {
                const auto material = materialHandles.find(colorKey(mesh.faceColor(face)));
                if (material != materialHandles.end()) options.material = material->second;
            }
            target.add_face(outer, options);
            return true;
        };

        // Claim each face once, in the same order the old flat exporter used:
        // components first (in document order), then groups, then root faces.
        std::vector<char> assigned(static_cast<std::size_t>(mesh.faceCount()), 0);
        std::map<int, std::vector<int>> componentFaces;
        std::map<int, const Component*> componentById;
        std::vector<const Component*> documentComponents;
        for (const Component& component : document.components()) {
            documentComponents.push_back(&component);
            componentById.emplace(component.id, &component);
            std::vector<int> faces;
            for (int member : component.faceIds) {
                const int face = mesh.faceIndexById(member);
                if (face < 0 || assigned[static_cast<std::size_t>(face)]) continue;
                faces.push_back(face);
                assigned[static_cast<std::size_t>(face)] = 1;
            }
            componentFaces[component.id] = std::move(faces);
        }
        std::map<int, std::vector<int>> groupFaces;
        for (const Group& group : document.groups()) {
            std::vector<int> faces;
            for (int member : group.faceIds) {
                const int face = mesh.faceIndexById(member);
                if (face < 0 || assigned[static_cast<std::size_t>(face)]) continue;
                faces.push_back(face);
                assigned[static_cast<std::size_t>(face)] = 1;
            }
            groupFaces[group.id] = std::move(faces);
        }

        // Map the nested placements by their containing definition and the
        // top-level placements by their target definition.
        std::map<int, std::vector<const ComponentInstance*>> nestedChildren;
        std::map<int, std::vector<const ComponentInstance*>> topLevelByComponent;
        for (const ComponentInstance& instance : document.componentInstances()) {
            if (!componentById.count(instance.componentId)) continue;
            if (instance.parentId >= 0) {
                if (!componentById.count(instance.parentId)) continue;
                nestedChildren[instance.parentId].push_back(&instance);
            } else {
                topLevelByComponent[instance.componentId].push_back(&instance);
            }
        }

        // OpenSKP requires definitions to be closed strictly before a parent
        // that nests them is opened, and rejects cycles. Work out which
        // definitions are non-empty (own faces or non-empty children) and
        // produce a children-before-parent order.
        std::map<int, int> visitState;
        std::map<int, bool> usable;
        std::vector<const Component*> orderedComponents;

        std::function<bool(const Component&)> plan = [&](const Component& component) -> bool {
            const auto state = visitState.find(component.id);
            if (state != visitState.end()) {
                if (state->second == 2) return usable[component.id];
                // A cycle should never exist in the model, but drop the edge
                // rather than handing OpenSKP a malformed graph.
                return false;
            }
            visitState[component.id] = 1;
            const bool hasOwnFaces = !componentFaces[component.id].empty();
            bool hasChild = false;
            const auto children = nestedChildren.find(component.id);
            if (children != nestedChildren.end()) {
                for (const ComponentInstance* instance : children->second) {
                    const auto childIt = componentById.find(instance->componentId);
                    if (childIt == componentById.end() ||
                        instance->componentId == component.id)
                        continue;
                    if (plan(*childIt->second)) hasChild = true;
                }
            }
            visitState[component.id] = 2;
            const bool ok = hasOwnFaces || hasChild;
            usable[component.id] = ok;
            if (ok) orderedComponents.push_back(&component);
            return ok;
        };

        for (const Component* component : documentComponents) {
            if (componentById[component->id] != component) continue;
            plan(*component);
        }

        // A definition's base geometry is normally placed implicitly at its
        // own coordinates, unless its base occurrence is nested inside another
        // definition that already places that body.
        std::set<int> nestedBaseComponents;
        for (const auto& [parentId, children] : nestedChildren) {
            if (!usable[parentId]) continue;
            for (const ComponentInstance* instance : children) {
                if (instance->baseOccurrence && usable[instance->componentId])
                    nestedBaseComponents.insert(instance->componentId);
            }
        }

        // Definitions and groups must all be started before the root gets any
        // face or instance: OpenSKP fixes their slot numbering first.
        std::map<int, openskp::ComponentDefinitionBuilder*> builders;
        for (const Component* component : orderedComponents) {
            const std::string name =
                component->name.empty() ? "Component" : component->name;
            auto& target = builder->add_component_definition(name);
            for (int face : componentFaces[component->id]) addFace(target, face);
            const auto children = nestedChildren.find(component->id);
            if (children != nestedChildren.end()) {
                for (const ComponentInstance* instance : children->second) {
                    if (instance->baseOccurrence && instance->transform !=
                            InstanceTransform::identity())
                        continue;
                    const auto childBuilder = builders.find(instance->componentId);
                    if (childBuilder == builders.end()) continue;
                    target.add_instance(*childBuilder->second, instanceOptions(*instance));
                }
            }
            target.close();
            builders.emplace(component->id, &target);
        }

        for (const Group& group : document.groups()) {
            const std::vector<int>& faces = groupFaces[group.id];
            if (faces.empty()) continue;

            openskp::GroupOptions options;
            options.name = group.name.empty() ? "Group" : group.name;
            auto& target = builder->add_group(options);
            for (int face : faces) addFace(target, face);
            target.close();
        }

        for (int face = 0; face < mesh.faceCount(); ++face) {
            if (assigned[static_cast<std::size_t>(face)]) continue;
            addFace(*builder, face);
        }

        // Root: the implicit base placement at identity unless the base
        // occurrence belongs to a parent definition, plus every explicit
        // top-level placement with its transform.
        for (const Component* component : orderedComponents) {
            if (!nestedBaseComponents.count(component->id)) {
                const auto target = builders.find(component->id);
                if (target != builders.end()) builder->add_instance(*target->second);
            }
        }
        for (const ComponentInstance& instance : document.componentInstances()) {
            if (instance.parentId >= 0 || instance.baseOccurrence) continue;
            const auto fromBuilder = builders.find(instance.componentId);
            if (fromBuilder == builders.end()) continue;
            builder->add_instance(*fromBuilder->second, instanceOptions(instance));
        }

        builder->save(fromUtf8(path));
        return true;
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
        return false;
    } catch (...) {
        if (error) *error = "Could not write the SketchUp model.";
        return false;
    }
}

}  // namespace wb
