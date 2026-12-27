#include "Grid.h"

#include "profile/Profile.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QDebug>
#include <QOpenGLFunctions_3_3_Core>
#include <QVector2D>
#include <QVector3D>
#include <glm/gtc/type_ptr.hpp>

namespace {

// ---------------------------------------------------------------------------
// Ground plane: the grid itself is computed per fragment, which keeps the lines
// a constant width and antialiased at every zoom level. The cell size is chosen
// on the CPU from the camera distance.
// ---------------------------------------------------------------------------

const char* kPlaneVertexShader = R"(#version 330 core
layout(location = 0) in vec2 aPos;   // unit quad, -1..1
uniform mat4  uViewProj;
uniform vec2  uFocus;                // ground point under the view
uniform float uExtent;               // half-size of the grid patch
uniform float uPlaneZ;               // z of the ground in reference-relative space
out vec2 vGround;
void main()
{
    // The patch follows the view, but positions stay in world space so the
    // lines never slide: the pattern is locked to the world grid. The ground
    // is the z = 0 plane, and the reference is subtracted from its z as well:
    // giving it z = 0 here would put it at world z = reference.z, which lifted
    // the whole grid whenever the reference (the model's centre) moved up.
    vGround = aPos * uExtent + uFocus;
    gl_Position = uViewProj * vec4(vGround, uPlaneZ, 1.0);
}
)";

const char* kPlaneFragmentShader = R"(#version 330 core
in vec2 vGround;
out vec4 FragColor;

uniform float uSpacing;      // world units between minor lines
uniform float uMajorEvery;   // minor lines per major line
uniform vec2  uFocus;
uniform float uFadeStart;    // distance from focus where fading begins
uniform float uFadeEnd;      // distance at which the grid is fully gone
uniform vec3  uMinorColor;
uniform vec3  uMajorColor;
uniform vec2  uCorner;       // the patch's corner, reference-relative
uniform vec2  uPhase;        // where that corner falls inside a minor cell
uniform vec2  uMajorPhase;   // the same for a major cell

// Coverage of the nearest grid line, antialiased in screen space. `world` is
// relative to the render reference, so two corrections are needed: the patch's
// own corner (which keeps the pattern coordinate small enough for f32) and the
// corner's phase within a cell (without it the pattern is anchored to the
// reference and slides sideways whenever the model's centre moves).
float lineCoverage(vec2 world, vec2 corner, float spacing, vec2 phase)
{
    vec2 coord = (world - corner) / spacing + phase;
    vec2 deriv = fwidth(coord);
    vec2 distanceToLine = abs(fract(coord - 0.5) - 0.5) / max(deriv, vec2(1e-6));
    return 1.0 - min(min(distanceToLine.x, distanceToLine.y), 1.0);
}

void main()
{
    float minor = lineCoverage(vGround, uCorner, uSpacing, uPhase);
    float major = lineCoverage(vGround, uCorner, uSpacing * uMajorEvery, uMajorPhase);

    float fade = 1.0 - smoothstep(uFadeStart, uFadeEnd, length(vGround - uFocus));

    float alpha = max(minor * 0.22, major * 0.55) * fade;
    if (alpha < 0.004) discard;

    FragColor = vec4(mix(uMinorColor, uMajorColor, major), alpha);
}
)";

// ---------------------------------------------------------------------------
// Axis lines: drawn as geometry so they stay crisp and can be extended later
// with negative-axis fading.
// ---------------------------------------------------------------------------

const char* kLineVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;     // already relative to the render reference
layout(location = 1) in vec4 aColor;
uniform mat4 uViewProj;
out vec4 vColor;
void main()
{
    gl_Position = uViewProj * vec4(aPos, 1.0);
    vColor = aColor;
}
)";

const char* kLineFragmentShader = R"(#version 330 core
in vec4 vColor;
out vec4 FragColor;
void main()
{
    FragColor = vColor;
}
)";

constexpr int kAxisFloatsPerVertex = 7;  // vec3 position + vec4 color
constexpr float kMajorEvery = 5.0f;

/// Grid patch half-size and fade radius, as multiples of the visible height.
/// Tying both to the view keeps the patch filling the screen at every zoom
/// level, and keeping the patch finite keeps fragment coordinates precise.
constexpr double kExtentFactor = 12.0;
constexpr double kFadeStartFactor = 0.45;
constexpr double kFadeEndFactor = 1.0;

struct AxisLine {
    glm::dvec3 from;
    glm::dvec3 to;
    glm::vec4 color;
};

// Where the axis segments are placed: they follow the view so both endpoints are
// always close to the camera. A long line has to be clipped in the pipeline, and
// its clipped end lands on a different pixel when the far endpoint moves, which
// made the axes shuffle by a pixel whenever the render reference (the model's
// bounds centre) changed.


}  // namespace

double Grid::spacingFor(double viewHeight)
{
    // Aim for roughly 20 minor cells across the visible ground height (the view
    // height projected onto the ground, see `Camera::groundFrame`), then snap to
    // a 1-2-5 ladder so the lines subdivide in steps instead of crawling. The
    // ladder continues below one millimetre when the camera is close to a face:
    // a 1 mm floor left only a couple of lines, or none, across a close-up
    // view. This is a visual scale aid only; typed input and readouts still use
    // whole millimetres in the default project unit. The lower clamp is far
    // above the precision at which the per-fragment coordinates would jitter.
    const double ideal = std::clamp(0.05 * viewHeight, 1e-5, 1e6);
    const double base = std::pow(10.0, std::floor(std::log10(ideal)));
    if (ideal / base >= 5.0) return base * 5.0;
    if (ideal / base >= 2.0) return base * 2.0;
    return base;
}

bool Grid::initialize(QOpenGLFunctions_3_3_Core* gl)
{
    return buildPlane(gl) && buildAxes(gl);
}

bool Grid::buildPlane(QOpenGLFunctions_3_3_Core* gl)
{
    if (!planeProgram_.addShaderFromSourceCode(QOpenGLShader::Vertex, kPlaneVertexShader)) {
        qWarning() << "Grid plane vertex shader failed:" << planeProgram_.log();
        return false;
    }
    if (!planeProgram_.addShaderFromSourceCode(QOpenGLShader::Fragment, kPlaneFragmentShader)) {
        qWarning() << "Grid plane fragment shader failed:" << planeProgram_.log();
        return false;
    }
    if (!planeProgram_.link()) {
        qWarning() << "Grid plane shader link failed:" << planeProgram_.log();
        return false;
    }

    const float quad[] = {
        -1.0f, -1.0f,  1.0f, -1.0f,  1.0f, 1.0f,
        -1.0f, -1.0f,  1.0f,  1.0f, -1.0f, 1.0f,
    };

    gl->glGenVertexArrays(1, &planeVao_);
    gl->glGenBuffers(1, &planeVbo_);
    gl->glBindVertexArray(planeVao_);
    gl->glBindBuffer(GL_ARRAY_BUFFER, planeVbo_);
    gl->glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 2 * sizeof(float), nullptr);
    gl->glBindVertexArray(0);
    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);

    return true;
}

bool Grid::buildAxes(QOpenGLFunctions_3_3_Core* gl)
{
    if (!lineProgram_.addShaderFromSourceCode(QOpenGLShader::Vertex, kLineVertexShader)) {
        qWarning() << "Axis vertex shader failed:" << lineProgram_.log();
        return false;
    }
    if (!lineProgram_.addShaderFromSourceCode(QOpenGLShader::Fragment, kLineFragmentShader)) {
        qWarning() << "Axis fragment shader failed:" << lineProgram_.log();
        return false;
    }
    if (!lineProgram_.link()) {
        qWarning() << "Axis shader link failed:" << lineProgram_.log();
        return false;
    }

    // The axes are rebuilt around the view in `draw`; the buffer is only sized
    // here. Their colours live with the segment list in `draw` as well.
    axisVertexCount_ = 6;
    std::vector<float> data(static_cast<std::size_t>(axisVertexCount_) * kAxisFloatsPerVertex,
                            0.0f);

    gl->glGenVertexArrays(1, &axisVao_);
    gl->glGenBuffers(1, &axisVbo_);
    gl->glBindVertexArray(axisVao_);
    gl->glBindBuffer(GL_ARRAY_BUFFER, axisVbo_);
    gl->glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(data.size() * sizeof(float)),
                     data.data(), GL_STATIC_DRAW);

    const GLsizei stride = kAxisFloatsPerVertex * sizeof(float);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
    gl->glEnableVertexAttribArray(1);
    gl->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<const void*>(3 * sizeof(float)));
    gl->glBindVertexArray(0);
    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);

    return true;
}

void Grid::draw(QOpenGLFunctions_3_3_Core* gl, const glm::mat4& viewProjection,
                const glm::dvec3& focus, double viewHeight, const glm::dvec3& reference)
{
    WB_PROFILE_SCOPE("Grid::draw");
    const double height = std::max(viewHeight, 1e-9);
    // Positions are built around the reference the view matrix was made for.
    const glm::dvec3 localFocus = focus - reference;
    const double cell = spacingFor(height);
    const float spacing = static_cast<float>(cell);
    const float extent = static_cast<float>(kExtentFactor * height);

    // The patch is drawn in reference-relative coordinates, so the pattern only
    // lands on the world grid if the patch corner's own position is carried into
    // the shader. The corner and its phase are computed in double: the shader
    // then works with coordinates of a few cells, not with world positions whose
    // f32 rounding shifts the antialiased line edges.
    const glm::dvec2 corner(focus.x - extent + 0.0, focus.y - extent + 0.0);
    const auto cellFraction = [](double value, double cellSize) {
        double fraction = std::fmod(value, cellSize);
        if (fraction < 0.0) fraction += cellSize;
        return static_cast<float>(fraction / cellSize);
    };
    const QVector2D cornerLocal(static_cast<float>(corner.x - reference.x),
                                static_cast<float>(corner.y - reference.y));
    const QVector2D cornerPhase(cellFraction(corner.x, cell),
                                cellFraction(corner.y, cell));
    const QVector2D majorPhase(cellFraction(corner.x, cell * kMajorEvery),
                               cellFraction(corner.y, cell * kMajorEvery));
    const float fadeStart = static_cast<float>(kFadeStartFactor * extent);
    const float fadeEnd = static_cast<float>(kFadeEndFactor * extent);

    // The grid is translucent, so its blend must not touch the destination
    // alpha. QOpenGLWidget and QImage read the framebuffer back as
    // premultiplied RGBA: once the grid lowered alpha, the RGB values were
    // unpremultiplied and clipped to white, which made the ground look white
    // and the grid vanish as the alpha coverage changed with zoom. Keep the
    // destination alpha at 1 exactly as the x-ray pass already does.
    gl->glEnable(GL_BLEND);
    gl->glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                            GL_ONE_MINUS_SRC_ALPHA);

    // Ground plane. It never writes depth: it is a reference surface, not
    // geometry, and must not occlude or z-fight with the model.
    gl->glDisable(GL_CULL_FACE);
    gl->glDepthMask(GL_FALSE);

    planeProgram_.bind();
    gl->glUniformMatrix4fv(planeProgram_.uniformLocation("uViewProj"), 1, GL_FALSE,
                           glm::value_ptr(viewProjection));
    planeProgram_.setUniformValue("uSpacing", spacing);
    planeProgram_.setUniformValue("uMajorEvery", kMajorEvery);
    planeProgram_.setUniformValue(
        "uFocus", QVector2D(static_cast<float>(localFocus.x), static_cast<float>(localFocus.y)));
    planeProgram_.setUniformValue("uCorner", cornerLocal);
    planeProgram_.setUniformValue("uPhase", cornerPhase);
    planeProgram_.setUniformValue("uMajorPhase", majorPhase);
    planeProgram_.setUniformValue("uExtent", extent);
    // The ground is world z = 0, so its z in reference-relative space is the
    // negated reference height. Anything else draws the grid on a plane that
    // rides on the model's bounds centre.
    planeProgram_.setUniformValue("uPlaneZ", static_cast<float>(-reference.z));
    planeProgram_.setUniformValue("uFadeStart", fadeStart);
    planeProgram_.setUniformValue("uFadeEnd", fadeEnd);
    planeProgram_.setUniformValue("uMinorColor", QVector3D(0.62f, 0.68f, 0.74f));
    planeProgram_.setUniformValue("uMajorColor", QVector3D(0.45f, 0.52f, 0.60f));


    gl->glBindVertexArray(planeVao_);
    gl->glDrawArrays(GL_TRIANGLES, 0, 6);
    gl->glBindVertexArray(0);
    planeProgram_.release();

    // Axes: segments through the origin that follow the ground point under the
    // view, so the pipeline never has to clip a kilometre-long line. Offsetting
    // them by the reference happens here in double.
    const double reach = std::max(kExtentFactor * height, 1.0);
    const AxisLine axes[] = {
        {{focus.x - reach, 0.0, 0.0}, {focus.x + reach, 0.0, 0.0},
         {0.82f, 0.29f, 0.29f, 0.95f}},  // X, red
        {{0.0, focus.y - reach, 0.0}, {0.0, focus.y + reach, 0.0},
         {0.31f, 0.63f, 0.31f, 0.95f}},  // Y, green
        {{0.0, 0.0, focus.z - reach}, {0.0, 0.0, focus.z + reach},
         {0.27f, 0.42f, 0.86f, 0.95f}},  // Z, blue
    };
    std::vector<float> axisLocal;
    axisLocal.reserve(std::size(axes) * 2 * kAxisFloatsPerVertex);
    for (const AxisLine& axis : axes) {
        for (const glm::dvec3& p : {axis.from, axis.to}) {
            axisLocal.insert(axisLocal.end(),
                             {static_cast<float>(p.x - reference.x),
                              static_cast<float>(p.y - reference.y),
                              static_cast<float>(p.z - reference.z), axis.color.r, axis.color.g,
                              axis.color.b, axis.color.a});
        }
    }

    gl->glDepthMask(GL_TRUE);
    lineProgram_.bind();
    gl->glUniformMatrix4fv(lineProgram_.uniformLocation("uViewProj"), 1, GL_FALSE,
                           glm::value_ptr(viewProjection));
    gl->glBindVertexArray(axisVao_);
    gl->glBindBuffer(GL_ARRAY_BUFFER, axisVbo_);
    gl->glBufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(axisLocal.size() * sizeof(float)),
                     axisLocal.data(), GL_DYNAMIC_DRAW);
    gl->glDrawArrays(GL_LINES, 0, axisVertexCount_);
    gl->glBindVertexArray(0);
    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);
    lineProgram_.release();
}

void Grid::destroy(QOpenGLFunctions_3_3_Core* gl)
{
    if (planeVbo_ != 0) gl->glDeleteBuffers(1, &planeVbo_);
    if (planeVao_ != 0) gl->glDeleteVertexArrays(1, &planeVao_);
    if (axisVbo_ != 0) gl->glDeleteBuffers(1, &axisVbo_);
    if (axisVao_ != 0) gl->glDeleteVertexArrays(1, &axisVao_);
    planeVbo_ = planeVao_ = axisVbo_ = axisVao_ = 0;
    axisVertexCount_ = 0;
}
