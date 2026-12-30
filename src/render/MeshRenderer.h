#pragma once

#include <glm/glm.hpp>

#include <vector>

#include <QOpenGLShaderProgram>

#include "kernel/triangulate.h"

class QOpenGLFunctions_3_3_Core;

/// Which of the project palette's two cue colours the selection stipple
/// carries. Both pairs use `#0EB1D2` and `#527A7A`; they differ in which one
/// is the selection, so someone who cannot separate the bright cyan from the
/// model's grey has an alternative that puts the darker ink on it.
enum class CuePalette {
    /// Cyan selection, muted teal hover. The default: the selection takes the
    /// brighter of the two inks, and the black edges drawn over a selected
    /// face stay readable.
    Bright,
    /// Muted teal selection, cyan hover. The two inks are swapped, so the
    /// selection takes the darker of them against a light model.
    Muted,
};

/// Draws a triangulated mesh as flat-shaded faces plus its edges.
///
/// The edge pass is what makes the result read as a model rather than a blob:
/// faces are pushed back with a polygon offset so the edge lines sit cleanly on
/// top of them instead of z-fighting.
class MeshRenderer {
public:
    bool initialize(QOpenGLFunctions_3_3_Core* gl);
    /// `selectedFaces` and `hoveredFaces` each carry a stipple, in the
    /// selection colour and the hover colour, so "this is held" and "a click
    /// would take this" read differently; a face in both is drawn as selected.
    /// Positions are
    /// packed relative to `reference`, which must be the point the view matrix
    /// was built around (`Camera::viewMatrixRelative`), so the float buffers
    /// keep their precision far from the world origin.
    void setMesh(QOpenGLFunctions_3_3_Core* gl, const wb::RenderMesh& mesh,
                 const std::vector<int>& selectedFaces = {},
                 const std::vector<int>& hoveredFaces = {},
                 const glm::dvec3& reference = glm::dvec3(0.0));

    /// Updates only the face cue marks, leaving the geometry buffers untouched.
    /// A hover or selection change goes through here rather than re-triangulating
    /// and re-uploading the model: the marks are one float per vertex in their
    /// own buffer, so the cost follows the visible geometry, not the document.
    void setFaceMarks(QOpenGLFunctions_3_3_Core* gl,
                      const std::vector<int>& selectedFaces,
                      const std::vector<int>& hoveredFaces,
                      const std::vector<int>& dangerFaces = {},
                      const std::vector<int>& selectedInstances = {},
                      const std::vector<int>& hoveredInstances = {},
                      const std::vector<int>& dangerInstances = {});

    void draw(QOpenGLFunctions_3_3_Core* gl, const glm::mat4& viewProjection);

    /// X-ray: faces turn glassy and stop hiding the edges behind them, so the
    /// whole wireframe of the model is visible.
    void setXray(bool on) { xray_ = on; }
    bool xray() const { return xray_; }
    /// Face opacity in x-ray, 0.25 by default (the canvas glass view). The
    /// exploded view in a parts PDF asks for a denser ghost so the pieces keep
    /// their wood colour while still showing through each other.
    void setXrayAlpha(float alpha) { xrayAlpha_ = alpha; }

    /// Loose lines and guides drawn over the canvas: drawn lines, arcs and
    /// solid guides. They sit on the canvas rather than on a face, so their
    /// colour is set separately from the model's own edges; the default is the
    /// dark ink the light canvas has always used.
    void setLooseLines(QOpenGLFunctions_3_3_Core* gl, const std::vector<double>& positions);
    void setLooseEdgeColor(const glm::vec3& color) { looseEdgeColor_ = color; }
    glm::vec3 looseEdgeColor() const { return looseEdgeColor_; }

    /// Sketchy edges: draw each edge as two slightly hand-wobbled strokes
    /// instead of a ruler-straight line. Purely a display style; geometry,
    /// picking and the saved file are untouched.
    void setSketchyEdges(bool on) { sketchyEdges_ = on; }
    bool sketchyEdges() const { return sketchyEdges_; }

    /// Sun and shadows: shade the model from a directional sun and cast its
    /// shadows across other faces with a depth map. Purely a display mode.
    void setSunShadows(bool on) { sunShadows_ = on; }
    bool sunShadows() const { return sunShadows_; }

    void setCuePalette(CuePalette palette) { cuePalette_ = palette; }
    CuePalette cuePalette() const { return cuePalette_; }

    /// A section plane through world point `position` with `normal`: faces and
    /// edges on the normal's side are not drawn, so the inside of a solid shows.
    /// The grid and the overlay pass are reference and interface, so they stay.
    void setSectionPlane(bool on, const glm::dvec3& normal, double position)
    {
        sectionOn_ = on;
        sectionNormal_ = normal;
        sectionPosition_ = position;
    }
    bool sectionPlaneOn() const { return sectionOn_; }

    /// Device pixels per logical pixel of the surface. The hover stipple is
    /// drawn in screen space, so its grid is divided by this to keep the dots
    /// the same apparent size on a HiDPI display.
    void setPixelScale(float scale) { pixelScale_ = scale > 0.0f ? scale : 1.0f; }
    float pixelScale() const { return pixelScale_; }

    /// Screen-space decoration: tool previews and snap markers. Drawn without
    /// depth testing so the rubber band never hides behind the model.
    void setOverlay(QOpenGLFunctions_3_3_Core* gl, const std::vector<float>& interleaved);
    /// Whether the overlay is hidden by the model like ordinary geometry. Off
    /// by default; the fillet preview turns it on, because its strip lies on the
    /// surface and must not be drawn through the faces with X-ray off.
    void setOverlayDepthTest(bool on) { overlayDepthTest_ = on; }
    bool overlayDepthTest() const { return overlayDepthTest_; }
    void setOverlayFill(QOpenGLFunctions_3_3_Core* gl,
                        const std::vector<float>& interleaved);
    void drawOverlay(QOpenGLFunctions_3_3_Core* gl, const glm::mat4& viewProjection);

    void destroy(QOpenGLFunctions_3_3_Core* gl);

    int triangleCount() const { return solidVertexCount_ / 3; }

private:
    QOpenGLShaderProgram solidProgram_;
    QOpenGLShaderProgram depthProgram_;
    QOpenGLShaderProgram edgeProgram_;
    QOpenGLShaderProgram shadowProgram_;

    unsigned int solidVao_ = 0;
    unsigned int solidVbo_ = 0;
    /// Selection/hover marks, one float per vertex, in their own dynamic buffer
    /// so a cue change does not touch the static geometry.
    unsigned int markVbo_ = 0;
    int solidVertexCount_ = 0;
    /// Face index per triangle, kept from the last setMesh so a mark update
    /// needs no RenderMesh.
    std::vector<int> faceIds_;
    /// Component-instance id per triangle, 0 for the base definition geometry.
    std::vector<int> instanceIds_;

    unsigned int edgeVao_ = 0;
    unsigned int edgeVbo_ = 0;
    int edgeVertexCount_ = 0;
    unsigned int looseVao_ = 0;
    unsigned int looseVbo_ = 0;
    int looseVertexCount_ = 0;
    bool sketchyEdges_ = false;
    bool sunShadows_ = false;
    double sceneRadius_ = 10.0;
    unsigned int shadowFbo_ = 0;
    unsigned int shadowTexture_ = 0;

    QOpenGLShaderProgram overlayProgram_;
    unsigned int overlayVao_ = 0;
    unsigned int overlayVbo_ = 0;
    int overlayVertexCount_ = 0;

    unsigned int overlayFillVao_ = 0;
    unsigned int overlayFillVbo_ = 0;
    int overlayFillVertexCount_ = 0;
    bool overlayDepthTest_ = false;

    bool xray_ = false;
    float xrayAlpha_ = 0.25f;
    float pixelScale_ = 1.0f;
    glm::vec3 looseEdgeColor_{0.16f, 0.18f, 0.22f};
    /// The point the packed positions were made relative to, so a model far
    /// from the origin keeps its detail in float. Finishes are sampled in the
    /// solid's own space, which the CPU packs per vertex.
    glm::dvec3 reference_ = glm::dvec3(0.0);
    CuePalette cuePalette_ = CuePalette::Bright;
    bool sectionOn_ = false;
    glm::dvec3 sectionNormal_ = glm::dvec3(0.0, 0.0, 1.0);
    double sectionPosition_ = 0.0;
};
