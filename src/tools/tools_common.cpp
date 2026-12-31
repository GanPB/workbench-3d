#include "tools_internal.h"

namespace wb {

int pickLinkedInstanceAt(const Document& document, const Mesh& mesh, const Camera& camera,
                         const glm::dvec2& screen, int baseFace)
{
    if (baseFace < 0) baseFace = pickFace(mesh, camera, screen);
    return detail::pickComponentInstance(document, mesh, camera, screen, baseFace).instanceId;
}

}  // namespace wb
