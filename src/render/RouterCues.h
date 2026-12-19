#pragma once

#include "kernel/types.h"

class QPainter;
class QString;
class Camera;

namespace wb {

struct Mesh;

/// Paints the Router tool's reference and bearing face cues: a tinted polygon
/// over each face and a small label at the face centre. `width` and `height` are
/// the widget's logical pixels; the camera's viewport is mapped onto them. The
/// painter is saved and restored, so callers can layer other overlays.
void drawRouterFaceCues(QPainter& painter, const Mesh& mesh, const Camera& camera,
                        double width, double height, int referenceFace, int bearingFace,
                        const QString& referenceLabel, const QString& bearingLabel);

}  // namespace wb
