#include "export_skp.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <map>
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

        std::vector<char> assigned(static_cast<std::size_t>(mesh.faceCount()), 0);
        struct Definition {
            int componentId = -1;
            openskp::ComponentDefinitionBuilder* builder = nullptr;
        };
        std::vector<Definition> definitions;

        // Definitions and groups must all be started before the root gets a
        // face or instance: OpenSKP fixes their slot numbering first.
        for (const Component& component : document.components()) {
            if (component.faceIds.empty()) continue;
            const auto validFaces = [&]() {
                std::vector<int> result;
                for (int member : component.faceIds) {
                    const int face = mesh.faceIndexById(member);
                    if (face < 0 || assigned[static_cast<std::size_t>(face)]) continue;
                    result.push_back(face);
                }
                return result;
            }();
            if (validFaces.empty()) continue;

            auto& target = builder->add_component_definition(
                component.name.empty() ? "Component" : component.name);
            for (int face : validFaces) {
                if (addFace(target, face)) assigned[static_cast<std::size_t>(face)] = 1;
            }
            target.close();
            definitions.push_back({component.id, &target});
        }

        for (const Group& group : document.groups()) {
            if (group.faceIds.empty()) continue;
            std::vector<int> faces;
            for (int member : group.faceIds) {
                const int face = mesh.faceIndexById(member);
                if (face < 0 || assigned[static_cast<std::size_t>(face)]) continue;
                faces.push_back(face);
            }
            if (faces.empty()) continue;

            openskp::GroupOptions options;
            options.name = group.name.empty() ? "Group" : group.name;
            auto& target = builder->add_group(options);
            for (int face : faces) {
                if (addFace(target, face)) assigned[static_cast<std::size_t>(face)] = 1;
            }
            target.close();
        }

        for (int face = 0; face < mesh.faceCount(); ++face) {
            if (assigned[static_cast<std::size_t>(face)]) continue;
            addFace(*builder, face);
        }

        // The definition's own mesh geometry is its base placement at identity;
        // each linked placement adds one SketchUp instance with the same affine
        // transform (linear part dimensionless, translation converted to inches).
        for (const Definition& definition : definitions) {
            builder->add_instance(*definition.builder);
            for (const ComponentInstance& instance : document.componentInstances()) {
                if (instance.componentId != definition.componentId) continue;
                const auto& m = instance.transform.matrix;
                openskp::InstanceOptions options;
                if (!instance.name.empty()) options.name = instance.name;
                options.translation = {m[3] * kMetresToInches, m[7] * kMetresToInches,
                                       m[11] * kMetresToInches};
                options.matrix3x3 = openskp::Matrix3x3{m[0], m[1], m[2],
                                                       m[4], m[5], m[6],
                                                       m[8], m[9], m[10]};
                builder->add_instance(*definition.builder, options);
            }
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
