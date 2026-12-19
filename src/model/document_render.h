#pragma once

#include "kernel/triangulate.h"

namespace wb {

class Document;

/// Triangulates the document's shared mesh and adds a transformed copy of the
/// component geometry for every `ComponentInstance`. Triangles of a linked
/// copy keep their definition face index, so highlighting a component lights
/// all of its placements; colours, finishes and grain follow the transform.
/// This is the one place viewport, thumbnail and export get geometry from, so
/// linked copies appear everywhere the definition does.
///
/// When `onlyComponent` is a component id, the result keeps only that
/// definition's own base faces and edges: outer geometry, other components and
/// every placement are dropped. This is the Hide Rest of Model render filter;
/// the document itself is not changed.
RenderMesh renderDocument(const Document& document, int onlyComponent = -1);

}  // namespace wb
