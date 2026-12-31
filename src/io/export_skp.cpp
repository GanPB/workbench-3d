#include "export_skp.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include <openskp/create.hpp>

#include "atomic_file.h"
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

openskp::Point3 pointInInches(const Vec3& point)
{
    return {point.x * kMetresToInches, point.y * kMetresToInches, point.z * kMetresToInches};
}

std::string vectorText(const Vec3& value)
{
    std::ostringstream out;
    out.precision(17);
    out << value.x << ' ' << value.y << ' ' << value.z;
    return out.str();
}

const char* finishName(FaceFinish finish)
{
    switch (finish) {
    case FaceFinish::Oak: return "oak";
    case FaceFinish::Walnut: return "walnut";
    case FaceFinish::Pine: return "pine";
    case FaceFinish::Mahogany: return "mahogany";
    case FaceFinish::Brick: return "brick";
    case FaceFinish::Concrete: return "concrete";
    case FaceFinish::Checker: return "checker";
    case FaceFinish::Stripes: return "stripes";
    case FaceFinish::Herringbone: return "herringbone";
    case FaceFinish::Plain: return nullptr;
    }
    return nullptr;
}

openskp::InstanceOptions instanceOptions(const ComponentInstance& instance, bool hidden = false)
{
    openskp::InstanceOptions options;
    if (!instance.name.empty()) options.name = instance.name;
    options.hidden = hidden;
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

    // OpenSKP's writer truncates its target, so it writes beside it and the
    // whole file is moved over the target once written.
    const std::filesystem::path targetPath = fromUtf8(path);
    std::filesystem::path temporaryPath = targetPath;
    temporaryPath += ".tmp";
    std::error_code ignored;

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

        // OpenSKP applies soft/smooth flags to edges declared by a call, so
        // predeclare each smoothed Workbench edge as a two-point polyline; the
        // faces then reuse those edges and keep the flags. A two-point
        // polyline writes no Curve entity, so the edge stays ordinary geometry.
        std::set<std::pair<int, int>> smoothPairs;
        for (int halfEdge = 0; halfEdge < mesh.halfEdgeCount(); ++halfEdge) {
            if (!mesh.isEdgeSmooth(halfEdge)) continue;
            const HalfEdge& edge = mesh.halfEdges()[static_cast<std::size_t>(halfEdge)];
            if (edge.origin < 0 || edge.next < 0) continue;
            const int destination =
                mesh.halfEdges()[static_cast<std::size_t>(edge.next)].origin;
            if (destination < 0 || destination == edge.origin) continue;
            smoothPairs.insert(std::minmax(edge.origin, destination));
        }
        const auto addSmoothEdges = [&](auto& target, const std::vector<int>& faces) {
            if (smoothPairs.empty()) return;
            std::set<std::pair<openskp::Point3, openskp::Point3>> declared;
            for (int face : faces) {
                for (const std::vector<int>& loop : mesh.faceLoops(face)) {
                    if (loop.size() < 2) continue;
                    for (std::size_t i = 0; i < loop.size(); ++i) {
                        const int a = loop[i];
                        const int b = loop[(i + 1) % loop.size()];
                        if (!smoothPairs.count(std::minmax(a, b))) continue;
                        if (a < 0 || b < 0 || a >= mesh.vertexCount() || b >= mesh.vertexCount())
                            continue;
                        const openskp::Point3 pa =
                            pointInInches(mesh.vertices()[static_cast<std::size_t>(a)].position);
                        const openskp::Point3 pb =
                            pointInInches(mesh.vertices()[static_cast<std::size_t>(b)].position);
                        if (pa == pb || !declared.insert(std::minmax(pa, pb)).second) continue;
                        openskp::PolylineOptions options;
                        options.soft_edges = true;
                        options.smooth_edges = true;
                        target.add_polyline({pa, pb}, options);
                    }
                }
            }
        };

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
            // Workbench-only data rides along as attributes in a namespaced
            // dictionary, so SketchUp keeps them as ordinary custom attributes
            // and the importer can restore them without touching native data.
            openskp::AttributeDict attributes;
            if (const char* finish = finishName(mesh.faceFinish(face)))
                attributes["finish"] = std::string(finish);
            const Vec3 grain = document.faceGrainOverride(face);
            if (glm::length(grain) > kGeometryEpsilon)
                attributes["grain"] = vectorText(glm::normalize(grain));
            if (!attributes.empty()) {
                options.attributes = std::move(attributes);
                options.attribute_dict_name = "Workbench";
            }
            target.add_face(outer, options);
            return true;
        };

        // Writes the annotations that belong to one collection into its SketchUp
        // builder. All Workbench annotations are in world coordinates, and a
        // definition's own base geometry is baked in world coordinates too, so
        // the definition-local coordinates are the same numbers: other
        // placements transform the annotations the way they transform the faces.
        const auto addOwnedAnnotations = [&](auto& target, const AnnotationOwner& wanted) {
            for (const Segment& guide : document.guides()) {
                if (guide.owner != wanted || glm::distance(guide.a, guide.b) <= kWeldTolerance)
                    continue;
                target.add_construction_line(pointInInches(guide.a), pointInInches(guide.b));
            }
            for (const PointMarker& point : document.points()) {
                if (point.owner != wanted) continue;
                target.add_construction_point(pointInInches(point.position));
            }
            for (const Dimension& dimension : document.dimensions()) {
                if (dimension.owner != wanted ||
                    glm::distance(dimension.a, dimension.b) <= kWeldTolerance)
                    continue;
                target.add_dimension(pointInInches(dimension.a), pointInInches(dimension.b),
                                     pointInInches(dimension.offset));
            }
            for (const TextLabel& label : document.texts()) {
                if (label.owner != wanted || label.text.empty()) continue;
                const Vec3 start = label.leaderStart();
                openskp::TextOptions textOptions;
                textOptions.display_leader = label.hasLeader;
                target.add_text(label.text, pointInInches(start),
                                pointInInches(label.position - start), textOptions);
            }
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
        std::map<int, int> instanceHandles;
        for (const Component* component : orderedComponents) {
            const std::string name =
                component->name.empty() ? "Component" : component->name;
            openskp::DefinitionOptions definitionOptions;
            if (glm::length(component->grain) > kGeometryEpsilon) {
                definitionOptions.attributes["grain"] = vectorText(glm::normalize(component->grain));
                definitionOptions.attribute_dict_name = "Workbench";
            }
            auto& target = builder->add_component_definition(name, definitionOptions);
            addSmoothEdges(target, componentFaces[component->id]);
            for (int face : componentFaces[component->id]) addFace(target, face);
            AnnotationOwner componentOwner;
            componentOwner.kind = AnnotationOwner::Kind::Component;
            componentOwner.id = component->id;
            addOwnedAnnotations(target, componentOwner);
            const auto children = nestedChildren.find(component->id);
            if (children != nestedChildren.end()) {
                for (const ComponentInstance* instance : children->second) {
                    if (instance->baseOccurrence && instance->transform !=
                            InstanceTransform::identity())
                        continue;
                    const auto childBuilder = builders.find(instance->componentId);
                    if (childBuilder == builders.end()) continue;
                    instanceHandles[instance->id] = target.add_instance(
                        *childBuilder->second,
                        instanceOptions(*instance, document.isInstanceHidden(instance->id)));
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
            if (glm::length(group.grain) > kGeometryEpsilon) {
                options.attributes["grain"] = vectorText(glm::normalize(group.grain));
                options.attribute_dict_name = "Workbench";
            }
            auto& target = builder->add_group(options);
            addSmoothEdges(target, faces);
            for (int face : faces) addFace(target, face);
            AnnotationOwner groupOwner;
            groupOwner.kind = AnnotationOwner::Kind::Group;
            groupOwner.id = group.id;
            addOwnedAnnotations(target, groupOwner);
            target.close();
        }

        std::vector<int> rootFaces;
        for (int face = 0; face < mesh.faceCount(); ++face) {
            if (!assigned[static_cast<std::size_t>(face)]) rootFaces.push_back(face);
        }
        addSmoothEdges(*builder, rootFaces);
        for (int face : rootFaces) addFace(*builder, face);

        // Root-level annotations and loose geometry map onto SketchUp's own
        // entities. A dotted Workbench guide has no dashed SketchUp counterpart,
        // so it is written as an ordinary bounded construction line. Only
        // document-level annotations stay at the root; owned annotations were
        // written into their definition builders above.
        for (const Segment& edge : document.looseEdges())
            builder->add_polyline({pointInInches(edge.a), pointInInches(edge.b)});
        addOwnedAnnotations(*builder, AnnotationOwner{});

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
            instanceHandles[instance.id] = builder->add_instance(
                *fromBuilder->second,
                instanceOptions(instance, document.isInstanceHidden(instance.id)));
        }

        for (const Scene& scene : document.scenes()) {
            const CameraView& view = scene.view;
            const double cosPitch = std::cos(view.pitch);
            const Vec3 offset(cosPitch * std::cos(view.yaw), cosPitch * std::sin(view.yaw),
                              std::sin(view.pitch));
            openskp::SceneOptions options;
            options.eye = pointInInches(view.target + offset * view.distance);
            options.target = pointInInches(view.target);
            options.perspective = !view.orthographic;
            const double orthoHeight =
                view.orthoHeight > 0.0 ? view.orthoHeight : view.distance;
            options.ortho_height = orthoHeight * kMetresToInches;
            for (int instanceId : scene.hiddenInstances) {
                const auto handle = instanceHandles.find(instanceId);
                if (handle != instanceHandles.end()) options.hidden_instances.push_back(handle->second);
            }
            builder->add_scene(scene.name.empty() ? "Scene" : scene.name, options);
        }

        builder->save(temporaryPath);
    } catch (const std::exception& exception) {
        std::filesystem::remove(temporaryPath, ignored);
        if (error) *error = exception.what();
        return false;
    } catch (...) {
        std::filesystem::remove(temporaryPath, ignored);
        if (error) *error = "Could not write the SketchUp model.";
        return false;
    }

    if (!replaceFile(temporaryPath, targetPath)) {
        std::filesystem::remove(temporaryPath, ignored);
        if (error) *error = "Could not replace " + path + ".";
        return false;
    }
    return true;
}

}  // namespace wb
