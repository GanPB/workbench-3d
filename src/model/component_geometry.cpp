#include "component_geometry.h"

#include <set>

namespace wb {

void forEachComponentOccurrence(
    const Document& document, int componentId, const InstanceTransform& base,
    const std::function<void(const Component&, const InstanceTransform&)>& visit)
{
    const auto findComponent = [&document](int id) -> const Component* {
        for (const Component& component : document.components())
            if (component.id == id) return &component;
        return nullptr;
    };

    std::set<int> active;
    const bool nested = document.hasNestedComponentInstances();
    std::function<void(int, const InstanceTransform&)> recurse =
        [&](int id, const InstanceTransform& transform) {
            if (!active.insert(id).second) return;
            const Component* component = findComponent(id);
            if (!component) {
                active.erase(id);
                return;
            }
            visit(*component, transform);
            if (nested) {
                for (const ComponentInstance& child : document.componentInstances()) {
                    if (child.parentId != id) continue;
                    recurse(child.componentId,
                            InstanceTransform::compose(transform, child.transform));
                }
            }
            active.erase(id);
        };

    recurse(componentId, base);
}

void forEachRenderedComponentOccurrence(
    const Document& document,
    const std::function<void(const Component&, int instanceId,
                             const InstanceTransform& world)>& visit)
{
    if (document.componentInstances().empty()) return;

    // Every top-level placement draws its whole definition tree under its own
    // id, so clicking any nested part selects the placed object.
    for (const ComponentInstance& instance : document.componentInstances()) {
        if (instance.parentId != -1) continue;
        forEachComponentOccurrence(
            document, instance.componentId, instance.transform,
            [&visit, &instance](const Component& component, const InstanceTransform& world) {
                visit(component, instance.id, world);
            });
    }

    if (!document.hasNestedComponentInstances()) return;

    // A definition's own base geometry lives in the shared mesh. Its non-base
    // nested children are extra placements inside that body and render on their
    // own; a base-occurrence child is already represented by the shared mesh.
    for (const Component& parent : document.components()) {
        for (const ComponentInstance& child : document.componentInstances()) {
            if (child.parentId != parent.id || child.baseOccurrence) continue;
            forEachComponentOccurrence(
                document, child.componentId, child.transform,
                [&visit, &child](const Component& component, const InstanceTransform& world) {
                    visit(component, child.id, world);
                });
        }
    }
}

}  // namespace wb
