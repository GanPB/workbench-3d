#include "MeshRenderer.h"

#include "profile/Profile.h"

#include <algorithm>
#include <cmath>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <vector>

#include <QDebug>
#include <QOpenGLFunctions_3_3_Core>
#include <QVector3D>
#include <QVector4D>
#include <glm/gtc/type_ptr.hpp>

namespace {

const char* kSolidVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in float aMark;
layout(location = 3) in vec4 aColor;
layout(location = 4) in float aFinish;
// The solid's own space, computed on the CPU: a material's figure is in
// proportion to the object instead of the world's metres.
layout(location = 5) in vec3 aFinishPoint;
layout(location = 6) in vec4 aFinishParams;
uniform mat4 uViewProj;
uniform vec4 uClipPlane;
uniform float uClipOn;
out vec3 vNormal;
out float vMark;
out vec4 vColor;
out vec3 vFinishPoint;
out float vFinish;
flat out vec4 vFinishParams;
// Reference-relative position, for the section plane's discard.
out vec3 vPos;
void main()
{
    vPos = aPos;
    vNormal = aNormal;
    vMark = aMark;
    vColor = aColor;
    vFinishPoint = aFinishPoint;
    vFinish = aFinish;
    vFinishParams = aFinishParams;
    gl_Position = uViewProj * vec4(aPos, 1.0);
    gl_ClipDistance[0] = uClipOn > 0.5 ? (uClipPlane.w - dot(uClipPlane.xyz, vPos)) : 1.0;
}
)";

// Two-sided lighting: a single face still has to look solid from behind, which
// is how SketchUp behaves before geometry is closed.
const char* kSolidFragmentShader = R"(#version 330 core
in vec3 vNormal;
in float vMark;
in vec4 vColor;
in vec3 vFinishPoint;
in float vFinish;
flat in vec4 vFinishParams;
in vec3 vPos;
out vec4 FragColor;
uniform mat4 uLightViewProj;
uniform sampler2D uShadowMap;
uniform float uSunShadows;

// Section plane: fragments on the plane's positive side are dropped. uClipOn
// turns it off without changing the plane, so the common case costs one branch.
uniform vec4 uClipPlane;
uniform float uClipOn;

uniform vec3 uBaseColor;
uniform vec3 uKeyDirection;
uniform float uAlpha;
uniform float uDotScale;
uniform vec3 uSelectedColor;
uniform vec3 uHoverColor;

float hash13(vec3 p)
{
    p = fract(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}

float valueNoise(vec3 p)
{
    vec3 cell = floor(p);
    vec3 f = fract(p);
    // Quintic curve eliminates C1 grid-aligned creases on smooth surfaces.
    f = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float n000 = hash13(cell + vec3(0.0, 0.0, 0.0));
    float n100 = hash13(cell + vec3(1.0, 0.0, 0.0));
    float n010 = hash13(cell + vec3(0.0, 1.0, 0.0));
    float n110 = hash13(cell + vec3(1.0, 1.0, 0.0));
    float n001 = hash13(cell + vec3(0.0, 0.0, 1.0));
    float n101 = hash13(cell + vec3(1.0, 0.0, 1.0));
    float n011 = hash13(cell + vec3(0.0, 1.0, 1.0));
    float n111 = hash13(cell + vec3(1.0, 1.0, 1.0));
    return mix(mix(mix(n000, n100, f.x), mix(n010, n110, f.x), f.y),
               mix(mix(n001, n101, f.x), mix(n011, n111, f.x), f.y), f.z);
}

const mat3 kOctaveRot = mat3(
     0.80, -0.48,  0.36,
     0.48,  0.88,  0.00,
    -0.36,  0.00,  0.93
);

/// Three rotated octaves: breaks up grid alignment for fine grain and pores.
float fbm3(vec3 p)
{
    float total = 0.0;
    float amplitude = 0.5;
    p += vec3(17.3, 31.7, 11.1);
    for (int i = 0; i < 3; ++i) {
        total += amplitude * valueNoise(p);
        p = kOctaveRot * (p * 2.04) + vec3(1.7, 3.1, 5.3);
        amplitude *= 0.5;
    }
    return total;
}

/// Two rotated octaves for secondary variation where a third octave adds
/// cost without changing the look at viewing distance.
float fbm2(vec3 p)
{
    float total = 0.0;
    float amplitude = 0.5;
    p += vec3(17.3, 31.7, 11.1);
    for (int i = 0; i < 2; ++i) {
        total += amplitude * valueNoise(p);
        p = kOctaveRot * (p * 2.03) + vec3(2.9, 5.1, 7.7);
        amplitude *= 0.5;
    }
    return total;
}

/// One pixel's footprint in the material's space, as the largest axis span.
/// Micro detail fades by it before it becomes small enough to shimmer.
float pixelFootprint(vec3 p)
{
    vec3 d = fwidth(p);
    return max(d.x, max(d.y, d.z));
}

/// The stipple both cues use, in logical pixels. The grid is offset by half a
/// pitch on every second row, which reads as stipple rather than as a dither
/// screen, and each dot's size is its own so the lattice does not read as
/// printed. Screen space throughout, so the size and spacing do not change
/// with the zoom.
float cueStipple(vec2 frag)
{
    const float finePitch = 6.5;
    vec2 bricked = frag;
    bricked.x += 0.5 * finePitch * mod(floor(frag.y / finePitch), 2.0);
    vec2 cell = floor(bricked / finePitch);
    float radius = mix(1.15, 1.5, hash13(vec3(cell, 7.0)));
    return 1.0 - smoothstep(radius, radius + 0.8, length(bricked - (cell + 0.5) * finePitch));
}

/// Unified 3D timber function: the solid's primary axis (from CPU) sets the
/// grain direction along boards, posts, and cubes, and cross-grain scaling
/// keeps growth rings proportional even on thin planks and trim.
///
/// Both long-grain and end-grain faces sample the exact same 3D cylindrical
/// growth-ring field, so every ring meets seamlessly across shared edges.
vec3 woodColor(vec3 p, vec3 normal, float code, vec4 params)
{
    vec3 light;
    vec3 dark;
    float ringScale;
    float figure;
    float hardness;
    float poreStrength;
    float knotStrength;
    float rayStrength;
    if (code < 1.5) {           // oak
        light = vec3(0.83, 0.68, 0.46);
        dark = vec3(0.49, 0.33, 0.18);
        ringScale = 8.5;
        figure = 0.65;
        hardness = 0.62;
        poreStrength = 0.24;
        knotStrength = 0.45;
        rayStrength = 0.14;
    } else if (code < 2.5) {    // walnut
        light = vec3(0.55, 0.39, 0.27);
        dark = vec3(0.20, 0.11, 0.07);
        ringScale = 10.5;
        figure = 0.50;
        hardness = 0.50;
        poreStrength = 0.16;
        knotStrength = 0.28;
        rayStrength = 0.04;
    } else if (code < 3.5) {    // pine
        light = vec3(0.92, 0.80, 0.58);
        dark = vec3(0.64, 0.44, 0.22);
        ringScale = 6.8;
        figure = 0.82;
        hardness = 0.46;
        poreStrength = 0.07;
        knotStrength = 0.90;
        rayStrength = 0.03;
    } else {                    // mahogany
        light = vec3(0.66, 0.30, 0.20);
        dark = vec3(0.27, 0.09, 0.06);
        ringScale = 11.0;
        figure = 0.35;
        hardness = 0.56;
        poreStrength = 0.22;
        knotStrength = 0.12;
        rayStrength = 0.05;
    }

    vec3 axis = length(params.xyz) > 0.5 ? normalize(params.xyz) : vec3(1.0, 0.0, 0.0);
    float crossScale = max(params.w, 1.0);
    vec3 helper = abs(axis.z) < 0.9 ? vec3(0.0, 0.0, 1.0) : vec3(1.0, 0.0, 0.0);
    vec3 acrossA = normalize(cross(axis, helper));
    vec3 acrossB = cross(axis, acrossA);

    float alongCoord = dot(p, axis);
    float u = dot(p, acrossA) * crossScale;
    float v = dot(p, acrossB) * crossScale;

    vec3 grainSpace = vec3(alongCoord, u, v);
    float pixel = pixelFootprint(grainSpace);
    float fine = 1.0 - smoothstep(0.004, 0.022, pixel);
    float mid = 1.0 - smoothstep(0.018, 0.065, pixel);

    // Off-centre pith in the cross-section: flat-sawn cathedral arches on long
    // faces and natural curved annual rings on cut ends.
    vec2 uvLog = vec2(u, v) - vec2(0.18, -0.34);
    float radial = length(uvLog);

    // Broad heartwood/sapwood tonal drift along the board.
    float drift = fbm3(vec3(alongCoord * 0.9, uvLog * 0.7)) - 0.5;
    float streak = fbm2(vec3(alongCoord * 0.45, uvLog * 3.8)) - 0.5;
    vec3 early = light * (0.96 + 0.12 * drift + 0.07 * streak);
    vec3 deep = dark * (0.95 + 0.12 * drift + 0.06 * streak);

    // Rare organic knots: rings deflect smoothly around the knot before the
    // heart is drawn.
    vec2 knotCoord = vec2(alongCoord, uvLog.x) / 0.78;
    vec2 knotCell = floor(knotCoord);
    vec2 knotLocal = fract(knotCoord) - 0.5;
    float knotChance = hash13(vec3(knotCell, 19.3));
    vec2 knotOffset =
        (vec2(hash13(vec3(knotCell, 1.7)), hash13(vec3(knotCell, 4.3))) - 0.5) * 0.40;
    float knotDistance = length((knotLocal - knotOffset) * vec2(1.0, 1.55));
    float knotMask = step(0.88, knotChance) * knotStrength;
    float knotDeflect = knotMask * 0.11 * exp(-knotDistance * knotDistance * 70.0);

    // Unified 3D ring field shared by both long grain and end grain.
    float warp = fbm2(vec3(alongCoord * 1.15, uvLog * 2.1)) - 0.5;
    float spacing = 0.88 + 0.24 * valueNoise(vec3(uvLog * 1.6, alongCoord * 0.55));
    float ringCoord = (radial + knotDeflect) * ringScale * spacing + warp * (0.45 + 0.85 * figure);
    float growth = floor(ringCoord);
    float phase = fract(ringCoord);

    // Asymmetric annual ring: wide earlywood -> denser latewood -> sharp boundary.
    float late = smoothstep(0.50, 0.86, phase) * (1.0 - smoothstep(0.91, 0.99, phase));
    float crisp = smoothstep(0.80, 0.91, phase) * (1.0 - smoothstep(0.94, 0.985, phase));

    float ringPixel = max(fwidth(ringCoord), 0.001);
    float ringAA = 1.0 - smoothstep(0.28, 0.85, ringPixel);

    float yearTone = hash13(vec3(growth, 3.1, 7.7));
    float ringMix = mix(0.32, 0.12 + 0.54 * late + 0.34 * hardness * crisp * mid, ringAA);
    vec3 wood = mix(early, deep, ringMix);
    wood *= 0.95 + 0.10 * yearTone * ringAA;

    // Only a face that is genuinely across the grain is a cut end. A wider
    // angle used to send chamfers and other slanted faces to this branch, where
    // their rings read as a tree cross-section on a side.
    if (abs(dot(normal, axis)) > 0.85) {
        // End grain: radial medullary rays, cross-cut pores, and pith heart.
        float angle = atan(uvLog.y, uvLog.x);
        float spokes =
            sin(angle * 78.0 + valueNoise(vec3(radial * 7.0, angle * 2.0, 3.0)) * 4.5) * 0.5 + 0.5;
        wood = mix(wood, early * 1.06, smoothstep(0.82, 0.96, spokes) * 0.14 * mid);

        float fineRing = fract(ringCoord * 3.0 + 0.25);
        float fineBand =
            smoothstep(0.55, 0.85, fineRing) * (1.0 - smoothstep(0.90, 1.0, fineRing));
        wood *= 1.0 - 0.05 * fineBand * fine * ringAA;

        float pith = 1.0 - smoothstep(0.0, 0.032, radial);
        wood = mix(wood, deep * 0.52, pith * 0.85);

        float endPores = valueNoise(vec3(uvLog * 115.0, alongCoord * 4.0));
        wood *= 0.92 + 0.15 * endPores * fine;
    } else {
        // Long grain: silky anisotropic fibers, earlywood vessel pores, and rays.
        float fiber = fbm3(vec3(alongCoord * 3.8, uvLog * 82.0)) - 0.5;
        wood *= 1.0 + 0.13 * fiber * fine;

        float vesselNoise = valueNoise(vec3(alongCoord * 16.0, uvLog * 130.0));
        float pores = smoothstep(0.70, 0.88, vesselNoise) * (1.0 - late * 0.75);
        wood = mix(wood, deep * 0.62, pores * poreStrength * fine);

        float fleck = smoothstep(0.73, 0.90, fbm2(vec3(alongCoord * 18.0, uvLog * 3.2)));
        wood = mix(wood, early * 1.08, fleck * rayStrength * mid);

        float eye = knotMask * (1.0 - smoothstep(0.008, 0.036, knotDistance));
        float bark = knotMask * smoothstep(0.028, 0.040, knotDistance) *
                     (1.0 - smoothstep(0.040, 0.058, knotDistance));
        float halo = knotMask * 0.22 * (1.0 - smoothstep(0.040, 0.14, knotDistance));
        wood = mix(wood, deep * 0.42, clamp(eye * 0.90 + bark * 0.55 + halo, 0.0, 1.0));
    }
    return wood;
}

/// The two axes a flat pattern is laid out on, chosen from the face normal so a
/// wall and a floor both show the pattern rather than having it smear along one
/// axis. Shared by brick and the patterns. The coordinates are the solid's own
/// space, so a pattern keeps its proportion on small and large objects.
vec2 faceUv(vec3 p, vec3 normal)
{
    return abs(normal.z) > 0.7 ? p.xy : (abs(normal.x) > 0.7 ? p.zy : p.xz);
}
)" R"(
/// Masonry: courses running across the face, bricks offset every other row, and
/// mortar as the joint between them. Each brick is its own clay: the tone, the
/// burn and the hand-made edge vary, and the joint is recessed.
vec3 brickColor(vec3 p, vec3 normal, float crossScale)
{
    float scale = clamp(sqrt(max(crossScale, 1.0)), 1.0, 2.8);
    vec3 sp = p * scale;
    vec2 uv = faceUv(sp, normal);
    const float course = 0.075;
    const float length = 0.215;
    const float joint = 0.011;

    float pixel = pixelFootprint(sp);
    float fine = 1.0 - smoothstep(0.003, 0.020, pixel);

    float row = floor(uv.y / course);
    // Courses sit a little unevenly, so the bond is not a ruler.
    float shift = mod(row, 2.0) * length * 0.5 +
                  (valueNoise(vec3(row, 2.0, 5.0)) - 0.5) * 0.018;
    float shifted = uv.x + shift;
    float fy = fract(uv.y / course) * course;
    float fx = fract(shifted / length) * length;
    float edge = min(min(fx, length - fx), min(fy, course - fy));

    // A rough edge: fine noise bites into the brick.
    edge += (fbm2(sp * 95.0) - 0.5) * 0.004;

    float mortar = 1.0 - smoothstep(joint, joint + 0.0035, edge);
    float cavity = smoothstep(joint, joint + 0.028, edge);

    float brickId = hash13(vec3(row, floor(shifted / length), 3.0));
    float kiln = hash13(vec3(row * 1.7, floor(shifted / length), 9.1));
    vec3 base = mix(vec3(0.45, 0.18, 0.13), vec3(0.74, 0.37, 0.25), brickId);
    base = mix(base, vec3(0.38, 0.22, 0.18), smoothstep(0.75, 1.0, kiln) * 0.45);
    // Burnt clay varies across one brick as well as between bricks.
    base *= 0.80 + 0.32 * fbm2(sp * 22.0 + vec3(brickId * 17.0));
    base *= 0.94 + 0.12 * valueNoise(sp * 165.0) * fine;

    vec3 grout = vec3(0.77, 0.75, 0.70) * (0.86 + 0.22 * valueNoise(sp * 58.0));
    vec3 color = mix(base, grout, mortar);
    color *= 0.85 + 0.15 * cavity;
    return color;
}

/// Poured concrete: broad stains from the pour, the cement's own mottling, and
/// aggregate chips and air pits. Rotated octaves avoid grid/symmetry seams.
vec3 concreteColor(vec3 p, float crossScale)
{
    float scale = clamp(sqrt(max(crossScale, 1.0)), 1.0, 2.4);
    vec3 sp = p * scale;
    float pixel = pixelFootprint(sp);
    float fine = 1.0 - smoothstep(0.003, 0.020, pixel);
    float mid = 1.0 - smoothstep(0.015, 0.050, pixel);

    float stain = fbm3(sp * 2.4 + vec3(4.2, 8.7, 1.9));
    float body = fbm2(sp * 8.5 + vec3(11.3, 2.1, 6.4));
    vec3 base = vec3(0.60, 0.61, 0.60);
    base *= 0.82 + 0.30 * stain;
    base *= 0.90 + 0.20 * body;

    // Aggregate chips and air pits at three scales: the small stones show as
    // light flecks, the shallower voids as dark pits.
    float chips = smoothstep(0.80, 0.94, valueNoise(sp * 55.0 + vec3(7.1, 3.3, 9.5)));
    base += vec3(0.045, 0.045, 0.040) * chips * mid;
    float aggregate = valueNoise(sp * 130.0 + vec3(2.5, 14.1, 5.8));
    base += vec3(0.055, 0.055, 0.050) * smoothstep(0.74, 0.92, aggregate) * fine;
    float pits = smoothstep(0.65, 0.86, fbm2(sp * 42.0 + vec3(9.2, 4.7, 12.1)));
    base *= 1.0 - 0.24 * pits * mid;

    // A little colour temperature keeps it from reading as neutral fog.
    base += vec3(0.020, 0.012, -0.008) * (valueNoise(sp * 3.0) - 0.5);
    return base;
}

/// Checkerboard: 20 cm tiles alternating charcoal and bone, set in grout. Each
/// tile has its own tone and a slight mottle, and the joint is shaded so the
/// pattern reads as tiles rather than paint.
vec3 checkerColor(vec3 p, vec3 normal, float crossScale)
{
    float scale = clamp(sqrt(max(crossScale, 1.0)), 1.0, 2.8);
    vec3 sp = p * scale;
    vec2 uv = faceUv(sp, normal);
    const float tileSize = 0.20;
    vec2 cell = floor(uv / tileSize);
    vec2 local = fract(uv / tileSize);
    float dark = mod(cell.x + cell.y, 2.0);

    // Distance to the nearest joint, in tile units.
    float edge = min(min(local.x, 1.0 - local.x), min(local.y, 1.0 - local.y));
    float grout = 1.0 - smoothstep(0.018, 0.036, edge);
    float cavity = smoothstep(0.018, 0.09, edge);

    float tileTone = hash13(vec3(cell, 5.0));
    vec3 bone = vec3(0.87, 0.85, 0.79) * (0.96 + 0.07 * tileTone);
    vec3 charcoal = vec3(0.16, 0.18, 0.22) * (0.92 + 0.12 * tileTone);
    vec3 color = mix(bone, charcoal, dark);
    color *= 0.95 + 0.09 * valueNoise(sp * 24.0);

    vec3 groutColor = vec3(0.60, 0.58, 0.54) * (0.88 + 0.16 * valueNoise(sp * 72.0));
    color = mix(color, groutColor, grout);
    color *= 0.84 + 0.16 * cavity;
    return color;
}
)" R"(
/// Diagonal stripes at 45 degrees, in a dark teal on cream. The bands are
/// measured across the face so they stay the same width on every surface; the
/// edge wanders a little, as paint does.
vec3 stripeColor(vec3 p, vec3 normal, float crossScale)
{
    float scale = clamp(sqrt(max(crossScale, 1.0)), 1.0, 2.8);
    vec3 sp = p * scale;
    float pixel = pixelFootprint(sp);
    float fine = 1.0 - smoothstep(0.003, 0.020, pixel);

    vec2 uv = faceUv(sp, normal);
    float wobble = (valueNoise(sp * 6.5) - 0.5) * 0.004;
    float coordinate = (uv.x + uv.y + wobble) / 0.13;
    float band = fract(coordinate);
    float ink = smoothstep(0.44, 0.56, band);

    float stripeId = hash13(vec3(floor(coordinate), 4.0, 6.0));
    vec3 cream = vec3(0.88, 0.86, 0.78) * (0.97 + 0.05 * stripeId);
    vec3 teal = vec3(0.13, 0.38, 0.41) * (0.94 + 0.10 * stripeId);
    vec3 tone = mix(cream, teal, ink);
    // A fine canvas tooth under the paint.
    tone *= 0.95 + 0.10 * valueNoise(sp * 80.0 + vec3(3.1)) * fine;
    tone *= 0.94 + 0.10 * fbm2(sp * 20.0);
    return tone;
}

/// Herringbone parquet: courses of boards laid diagonally, the direction
/// flipping every course so the grain meets in a V. Each board has its own
/// tone and organic wood grain running along it, and the seams are recessed.
vec3 herringboneColor(vec3 p, vec3 normal, float crossScale)
{
    float scale = clamp(sqrt(max(crossScale, 1.0)), 1.0, 2.8);
    vec3 sp = p * scale;
    float pixel = pixelFootprint(sp);
    float fine = 1.0 - smoothstep(0.003, 0.020, pixel);

    vec2 uv = faceUv(sp, normal);
    float row = floor(uv.y / 0.09);
    float direction = mod(row, 2.0) < 0.5 ? 1.0 : -1.0;
    float across = (uv.x + direction * uv.y) / 0.11;
    float along = (uv.y - direction * uv.x) / 0.11;
    float board = fract(across);
    float seam = smoothstep(0.0, 0.028, board) * (1.0 - smoothstep(0.972, 1.0, board));

    float boardId = floor(across);
    float tone = hash13(vec3(boardId, row * 0.37, 8.0));
    vec3 lightBoard = vec3(0.72, 0.53, 0.33);
    vec3 darkBoard = vec3(0.44, 0.28, 0.16);
    vec3 face = mix(lightBoard, darkBoard, tone);

    // Organic wood grain running along each parquet board.
    float warp = fbm2(vec3(along * 1.4, across * 2.2, boardId * 5.1)) - 0.5;
    float ring = fract(across * 2.4 + warp * 1.6 + tone * 3.0);
    float late = smoothstep(0.50, 0.85, ring) * (1.0 - smoothstep(0.90, 0.99, ring));
    float fiber = valueNoise(vec3(along * 3.5, across * 38.0, boardId * 2.3)) - 0.5;
    face = mix(face, face * 0.72, late * 0.55);
    face *= 1.0 + 0.12 * fiber * fine;
    face *= 0.94 + 0.12 * valueNoise(sp * 22.0);

    return mix(vec3(0.18, 0.11, 0.07), face, seam);
}

void main()
{
    vec3 normal = normalize(vNormal);
    if (!gl_FrontFacing) normal = -normal;

    float key = max(dot(normal, normalize(uKeyDirection)), 0.0);
    float fill = max(dot(normal, normalize(vec3(-0.55, 0.65, 0.25))), 0.0);
    float shade = 0.60 + 0.30 * key + 0.10 * fill;

    // A finished face draws its procedural material; otherwise a flat face
    // colour replaces the default grey. The codes are the FaceFinish enum.
    vec3 base = uBaseColor;
    if (vFinish > 8.5)
        base = herringboneColor(vFinishPoint, normal, vFinishParams.w);
    else if (vFinish > 7.5)
        base = stripeColor(vFinishPoint, normal, vFinishParams.w);
    else if (vFinish > 6.5)
        base = checkerColor(vFinishPoint, normal, vFinishParams.w);
    else if (vFinish > 5.5)
        base = concreteColor(vFinishPoint, vFinishParams.w);
    else if (vFinish > 4.5)
        base = brickColor(vFinishPoint, normal, vFinishParams.w);
    else if (vFinish > 0.5)
        base = woodColor(vFinishPoint, normal, vFinish, vFinishParams);
    else if (vColor.a > 0.5)
        base = vColor.rgb;
    vec3 color = base * shade;

    // Sun and shadows: the depth map is rendered from the sun's point of view
    // in reference-relative space, the same space vPos lives in. A sample
    // closer to the sun than this fragment means something stands between it
    // and the light, so the face falls into soft shade.
    if (uSunShadows > 0.5) {
        vec4 shadowPos = uLightViewProj * vec4(vPos, 1.0);
        vec3 proj = shadowPos.xyz / shadowPos.w * 0.5 + 0.5;
        if (proj.x > 0.001 && proj.x < 0.999 && proj.y > 0.001 && proj.y < 0.999 &&
            proj.z > 0.0 && proj.z < 1.0) {
            float closest = texture(uShadowMap, proj.xy).r;
            float lit = proj.z - 0.003 > closest ? 0.58 : 1.0;
            color *= lit;
        }
    }

    // Both cues are the same stipple; the colour says which one. A flat fill
    // for the selection would hide the face's own figure and swallow the
    // finishes under it, so the selection is held by the pattern instead,
    // permanently rather than only while the cursor is over the face. The
    // wash is thin on purpose: it makes the face read as cued from across the
    // room, while the dots are what stop it reading as a fill. Light faces
    // take more of it, because ink on light grey has the least contrast to
    // work with; a dark face already carries the ink and gets a quieter tint.
    if (vMark > 0.5) {
        bool danger = vMark > 2.5;
        bool selected = vMark > 1.5;
        vec3 cue = danger ? vec3(0.88, 0.16, 0.16)
                          : (selected ? uSelectedColor : uHoverColor);
        float luminance = dot(color, vec3(0.2126, 0.7152, 0.0722));
        float wash = danger ? 0.22 : mix(0.035, 0.05, clamp(luminance, 0.0, 1.0));
        float stipple = cueStipple(gl_FragCoord.xy / max(uDotScale, 1.0));
        color = mix(color, cue, wash);
        color = mix(color, cue * (0.72 + 0.28 * shade), stipple);
    }

    FragColor = vec4(color, uAlpha);
}
)";

const char* kShadowVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;
uniform mat4 uLightViewProj;
void main()
{
    gl_Position = uLightViewProj * vec4(aPos, 1.0);
}
)";

const char* kShadowFragmentShader = R"(#version 330 core
out vec4 FragColor;
void main()
{
    FragColor = vec4(1.0);
}
)";

const char* kEdgeVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;
uniform mat4 uViewProj;
out vec3 vPos;
void main()
{
    vPos = aPos;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

// Edges are clipped by the same plane as the faces, so a section shows the
// inside of a solid rather than its wireframe drawn through the cut.
const char* kEdgeFragmentShader = R"(#version 330 core
in vec3 vPos;
out vec4 FragColor;
uniform vec3 uColor;
uniform vec4 uClipPlane;
uniform float uClipOn;
void main()
{
    if (uClipOn > 0.5 && dot(uClipPlane.xyz, vPos) - uClipPlane.w > 0.0) discard;
    FragColor = vec4(uColor, 1.0);
}
)";

// Preview lines and snap markers carry their own colour: the rubber band turns
// red, green or blue while it is locked to an axis.
const char* kOverlayVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec4 aColor;
uniform mat4 uViewProj;
out vec4 vColor;
void main()
{
    vColor = aColor;
    gl_Position = uViewProj * vec4(aPos, 1.0);
}
)";

const char* kOverlayFragmentShader = R"(#version 330 core
in vec4 vColor;
out vec4 FragColor;
void main()
{
    FragColor = vColor;
}
)";

const char* kDepthVertexShader = R"(#version 330 core
layout(location = 0) in vec3 aPos;
uniform mat4 uViewProj;
uniform vec4 uClipPlane;
uniform float uClipOn;
out vec3 vPos;
void main()
{
    vPos = aPos;
    gl_Position = uViewProj * vec4(aPos, 1.0);
    gl_ClipDistance[0] = uClipOn > 0.5 ? (uClipPlane.w - dot(uClipPlane.xyz, vPos)) : 1.0;
}
)";

const char* kDepthFragmentShader = R"(#version 330 core
in vec3 vPos;
out vec4 FragColor;
void main()
{
    FragColor = vec4(0.0);
}
)";

bool buildProgram(QOpenGLShaderProgram& program, const char* vertex, const char* fragment,
                  const char* name)
{
    if (!program.addShaderFromSourceCode(QOpenGLShader::Vertex, vertex)) {
        qWarning() << name << "vertex shader failed:" << program.log();
        return false;
    }
    if (!program.addShaderFromSourceCode(QOpenGLShader::Fragment, fragment)) {
        qWarning() << name << "fragment shader failed:" << program.log();
        return false;
    }
    if (!program.link()) {
        qWarning() << name << "shader link failed:" << program.log();
        return false;
    }
    return true;
}

}  // namespace

bool MeshRenderer::initialize(QOpenGLFunctions_3_3_Core* gl)
{
    if (!buildProgram(solidProgram_, kSolidVertexShader, kSolidFragmentShader, "Mesh solid"))
        return false;
    if (!buildProgram(edgeProgram_, kEdgeVertexShader, kEdgeFragmentShader, "Mesh edge"))
        return false;
    if (!buildProgram(overlayProgram_, kOverlayVertexShader, kOverlayFragmentShader, "Overlay"))
        return false;
    if (!buildProgram(depthProgram_, kDepthVertexShader, kDepthFragmentShader, "Mesh depth"))
        return false;
    if (!buildProgram(shadowProgram_, kShadowVertexShader, kShadowFragmentShader, "Mesh shadow"))
        return false;

    gl->glGenVertexArrays(1, &solidVao_);
    gl->glGenBuffers(1, &solidVbo_);
    gl->glGenBuffers(1, &markVbo_);
    gl->glBindVertexArray(solidVao_);
    gl->glBindBuffer(GL_ARRAY_BUFFER, solidVbo_);
    // Position, normal, colour, finish, finish sample point and finish params
    // are static: eighteen floats a vertex, with the cue mark in a buffer of
    // its own below.
    constexpr int stride = 18 * sizeof(float);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, stride, nullptr);
    gl->glEnableVertexAttribArray(1);
    gl->glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<const void*>(3 * sizeof(float)));
    gl->glEnableVertexAttribArray(3);
    gl->glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<const void*>(6 * sizeof(float)));
    gl->glEnableVertexAttribArray(4);
    gl->glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<const void*>(10 * sizeof(float)));
    gl->glEnableVertexAttribArray(5);
    gl->glVertexAttribPointer(5, 3, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<const void*>(11 * sizeof(float)));
    gl->glEnableVertexAttribArray(6);
    gl->glVertexAttribPointer(6, 4, GL_FLOAT, GL_FALSE, stride,
                              reinterpret_cast<const void*>(14 * sizeof(float)));
    gl->glBindBuffer(GL_ARRAY_BUFFER, markVbo_);
    gl->glEnableVertexAttribArray(2);
    gl->glVertexAttribPointer(2, 1, GL_FLOAT, GL_FALSE, 0, nullptr);
    gl->glBindVertexArray(0);

    gl->glGenVertexArrays(1, &edgeVao_);
    gl->glGenBuffers(1, &edgeVbo_);
    gl->glBindVertexArray(edgeVao_);
    gl->glBindBuffer(GL_ARRAY_BUFFER, edgeVbo_);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    gl->glBindVertexArray(0);

    gl->glGenVertexArrays(1, &looseVao_);
    gl->glGenBuffers(1, &looseVbo_);
    gl->glBindVertexArray(looseVao_);
    gl->glBindBuffer(GL_ARRAY_BUFFER, looseVbo_);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), nullptr);
    gl->glBindVertexArray(0);

    // Overlay vertices are position then RGBA: the alpha is what lets a preview
    // fill its walls without hiding the face it stands on.
    constexpr int kOverlayStride = 7;
    gl->glGenVertexArrays(1, &overlayVao_);
    gl->glGenBuffers(1, &overlayVbo_);
    gl->glBindVertexArray(overlayVao_);
    gl->glBindBuffer(GL_ARRAY_BUFFER, overlayVbo_);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, kOverlayStride * sizeof(float), nullptr);
    gl->glEnableVertexAttribArray(1);
    gl->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, kOverlayStride * sizeof(float),
                              reinterpret_cast<const void*>(3 * sizeof(float)));
    gl->glBindVertexArray(0);

    gl->glGenVertexArrays(1, &overlayFillVao_);
    gl->glGenBuffers(1, &overlayFillVbo_);
    gl->glBindVertexArray(overlayFillVao_);
    gl->glBindBuffer(GL_ARRAY_BUFFER, overlayFillVbo_);
    gl->glEnableVertexAttribArray(0);
    gl->glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, kOverlayStride * sizeof(float), nullptr);
    gl->glEnableVertexAttribArray(1);
    gl->glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, kOverlayStride * sizeof(float),
                              reinterpret_cast<const void*>(3 * sizeof(float)));
    gl->glBindVertexArray(0);

    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);
    return true;
}

void MeshRenderer::setMesh(QOpenGLFunctions_3_3_Core* gl, const wb::RenderMesh& mesh,
                           const std::vector<int>& selectedFaces,
                           const std::vector<int>& hoveredFaces,
                           const glm::dvec3& reference)
{
    reference_ = reference;
    double maxRadiusSquared = 1.0;
    for (std::size_t i = 0; i + 2 < mesh.trianglePositions.size(); i += 3) {
        const double x = mesh.trianglePositions[i] - reference.x;
        const double y = mesh.trianglePositions[i + 1] - reference.y;
        const double z = mesh.trianglePositions[i + 2] - reference.z;
        maxRadiusSquared = std::max(maxRadiusSquared, x * x + y * y + z * z);
    }
    sceneRadius_ = std::sqrt(maxRadiusSquared);
    faceIds_ = mesh.triangleFaces;
    instanceIds_ = mesh.triangleInstances;

    // Interleave the static attributes for the solid pass. The cue mark is not
    // in here: it changes on every hover and lives in its own buffer.
    std::vector<float> interleaved;
    interleaved.reserve(mesh.trianglePositions.size() * 18 / 3);
    const int vertices = static_cast<int>(mesh.trianglePositions.size() / 3);
    for (int i = 0; i < vertices; ++i) {
        interleaved.push_back(static_cast<float>(mesh.trianglePositions[i * 3 + 0] - reference.x));
        interleaved.push_back(static_cast<float>(mesh.trianglePositions[i * 3 + 1] - reference.y));
        interleaved.push_back(static_cast<float>(mesh.trianglePositions[i * 3 + 2] - reference.z));
        interleaved.push_back(mesh.triangleNormals[i * 3 + 0]);
        interleaved.push_back(mesh.triangleNormals[i * 3 + 1]);
        interleaved.push_back(mesh.triangleNormals[i * 3 + 2]);
        const bool hasColor = (i * 4 + 3) < static_cast<int>(mesh.triangleColors.size());
        if (hasColor) {
            interleaved.push_back(mesh.triangleColors[i * 4 + 0]);
            interleaved.push_back(mesh.triangleColors[i * 4 + 1]);
            interleaved.push_back(mesh.triangleColors[i * 4 + 2]);
            interleaved.push_back(mesh.triangleColors[i * 4 + 3]);
        } else {
            interleaved.push_back(1.0f);
            interleaved.push_back(1.0f);
            interleaved.push_back(1.0f);
            interleaved.push_back(0.0f);
        }
        const bool hasFinish = i < static_cast<int>(mesh.triangleFinishes.size());
        interleaved.push_back(hasFinish ? mesh.triangleFinishes[i] : 0.0f);
        const bool hasFinishPoint =
            i * 3 + 2 < static_cast<int>(mesh.triangleFinishPoints.size());
        for (int axis = 0; axis < 3; ++axis)
            interleaved.push_back(hasFinishPoint ? mesh.triangleFinishPoints[i * 3 + axis] : 0.0f);
        const bool hasFinishParams =
            i * 4 + 3 < static_cast<int>(mesh.triangleFinishParams.size());
        if (hasFinishParams) {
            for (int k = 0; k < 4; ++k)
                interleaved.push_back(mesh.triangleFinishParams[i * 4 + k]);
        } else {
            interleaved.push_back(1.0f);
            interleaved.push_back(0.0f);
            interleaved.push_back(0.0f);
            interleaved.push_back(1.0f);
        }
    }

    solidVertexCount_ = vertices;
    gl->glBindBuffer(GL_ARRAY_BUFFER, solidVbo_);
    gl->glBufferData(GL_ARRAY_BUFFER,
                     static_cast<GLsizeiptr>(interleaved.size() * sizeof(float)),
                     interleaved.empty() ? nullptr : interleaved.data(), GL_DYNAMIC_DRAW);

    // Edges are packed around the same reference as the faces. The sketchy
    // style splits each edge at a gently kinked midpoint, so a line reads as
    // hand-drawn without touching the model itself.
    std::vector<float> edges;
    edges.reserve(sketchyEdges_ ? mesh.linePositions.size() * 2 : mesh.linePositions.size());
    const auto push = [&edges](const glm::dvec3& p) {
        edges.push_back(static_cast<float>(p.x));
        edges.push_back(static_cast<float>(p.y));
        edges.push_back(static_cast<float>(p.z));
    };
    for (std::size_t i = 0; i + 5 < mesh.linePositions.size(); i += 6) {
        const glm::dvec3 a(mesh.linePositions[i + 0] - reference.x,
                           mesh.linePositions[i + 1] - reference.y,
                           mesh.linePositions[i + 2] - reference.z);
        const glm::dvec3 b(mesh.linePositions[i + 3] - reference.x,
                           mesh.linePositions[i + 4] - reference.y,
                           mesh.linePositions[i + 5] - reference.z);
        if (!sketchyEdges_) {
            push(a);
            push(b);
            continue;
        }
        const glm::dvec3 along = b - a;
        const double length = glm::length(along);
        glm::dvec3 side = glm::cross(along, glm::dvec3(0.0, 0.0, 1.0));
        if (glm::length(side) < 1e-9)
            side = glm::cross(along, glm::dvec3(1.0, 0.0, 0.0));
        if (glm::length(side) > 1e-12) side = glm::normalize(side);
        const double seed =
            std::sin(a.x * 12.9898 + a.y * 78.233 + a.z * 37.719 + b.x * 4.1414 +
                     b.y * 9.2718 + b.z * 2.7182) *
            43758.5453;
        const double wobble = (seed - std::floor(seed)) * 2.0 - 1.0;
        const glm::dvec3 middle =
            (a + b) * 0.5 + side * (wobble * std::min(length * 0.025, 0.02));
        push(a);
        push(middle);
        push(middle);
        push(b);
    }
    edgeVertexCount_ = static_cast<int>(edges.size() / 3);
    gl->glBindBuffer(GL_ARRAY_BUFFER, edgeVbo_);
    gl->glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(edges.size() * sizeof(float)),
                     edges.empty() ? nullptr : edges.data(), GL_DYNAMIC_DRAW);

    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);

    setFaceMarks(gl, selectedFaces, hoveredFaces);
}

void MeshRenderer::setLooseLines(QOpenGLFunctions_3_3_Core* gl,
                                 const std::vector<double>& positions)
{
    std::vector<float> packed;
    packed.reserve(positions.size());
    for (std::size_t i = 0; i + 2 < positions.size(); i += 3) {
        packed.push_back(static_cast<float>(positions[i + 0] - reference_.x));
        packed.push_back(static_cast<float>(positions[i + 1] - reference_.y));
        packed.push_back(static_cast<float>(positions[i + 2] - reference_.z));
    }
    looseVertexCount_ = static_cast<int>(packed.size() / 3);
    gl->glBindBuffer(GL_ARRAY_BUFFER, looseVbo_);
    gl->glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(packed.size() * sizeof(float)),
                     packed.empty() ? nullptr : packed.data(), GL_DYNAMIC_DRAW);
    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void MeshRenderer::setFaceMarks(QOpenGLFunctions_3_3_Core* gl,
                                const std::vector<int>& selectedFaces,
                                const std::vector<int>& hoveredFaces,
                                const std::vector<int>& dangerFaces,
                                const std::vector<int>& selectedInstances,
                                const std::vector<int>& hoveredInstances,
                                const std::vector<int>& dangerInstances)
{
    if (solidVertexCount_ <= 0) return;

    // Each face and linked placement is marked once, then looked up per vertex:
    // 0 plain, 1 hovered, 2 selected, 3 erase-marked. Erase-marked wins so
    // anything about to be deleted reads clearly in crimson even if it was
    // selected; a face on a selected placement is still selected.
    int faceSlots = 0;
    for (int face : faceIds_) faceSlots = std::max(faceSlots, face + 1);
    std::vector<unsigned char> faceMark(static_cast<std::size_t>(faceSlots), 0);
    for (int face : hoveredFaces)
        if (face >= 0 && face < faceSlots) faceMark[face] = 1;
    for (int face : selectedFaces)
        if (face >= 0 && face < faceSlots) faceMark[face] = 2;
    for (int face : dangerFaces)
        if (face >= 0 && face < faceSlots) faceMark[face] = 3;

    int instanceSlots = 1;
    for (int id : instanceIds_) instanceSlots = std::max(instanceSlots, id + 1);
    std::vector<unsigned char> instanceMark(static_cast<std::size_t>(instanceSlots), 0);
    for (int id : hoveredInstances)
        if (id > 0 && id < instanceSlots) instanceMark[id] = 1;
    for (int id : selectedInstances)
        if (id > 0 && id < instanceSlots) instanceMark[id] = 2;
    for (int id : dangerInstances)
        if (id > 0 && id < instanceSlots) instanceMark[id] = 3;

    std::vector<float> marks(static_cast<std::size_t>(solidVertexCount_), 0.0f);
    for (int i = 0; i < solidVertexCount_; ++i) {
        const int triangle = i / 3;
        if (triangle >= static_cast<int>(faceIds_.size())) continue;
        const int face = faceIds_[triangle];
        unsigned char mark = face >= 0 && face < faceSlots ? faceMark[face] : 0;
        const int instanceId = triangle < static_cast<int>(instanceIds_.size())
                                   ? instanceIds_[triangle]
                                   : 0;
        if (instanceId > 0 && instanceId < instanceSlots) {
            const unsigned char placementMark = instanceMark[instanceId];
            if (placementMark == 3) mark = 3;
            else if (mark == 0 && placementMark != 0) mark = placementMark;
            else if (mark == 1 && placementMark == 2) mark = 2;
        }
        marks[static_cast<std::size_t>(i)] = static_cast<float>(mark);
    }

    // Orphan the buffer before writing: the previous frame may still be drawing
    // from the old storage, and replacing it in place stalls the CPU waiting
    // for that frame. Fresh storage lets this upload proceed immediately.
    gl->glBindBuffer(GL_ARRAY_BUFFER, markVbo_);
    const GLsizeiptr markBytes = static_cast<GLsizeiptr>(marks.size() * sizeof(float));
    gl->glBufferData(GL_ARRAY_BUFFER, markBytes, nullptr, GL_STREAM_DRAW);
    gl->glBufferSubData(GL_ARRAY_BUFFER, 0, markBytes, marks.data());
    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void MeshRenderer::draw(QOpenGLFunctions_3_3_Core* gl, const glm::mat4& viewProjection)
{
    WB_PROFILE_SCOPE("MeshRenderer::draw");
    if (solidVertexCount_ == 0 && edgeVertexCount_ == 0 && looseVertexCount_ == 0) return;

    glm::mat4 lightViewProj(1.0f);
    if (sunShadows_ && solidVertexCount_ > 0) {
        WB_PROFILE_SCOPE("MeshRenderer::shadowPass");
        const glm::dvec3 sunDirection = glm::normalize(glm::dvec3(0.35, -0.55, 0.76));
        const double radius = std::max(sceneRadius_, 1.0);
        const double distance = radius * 3.0;
        const glm::mat4 lightView =
            glm::lookAt(sunDirection * distance, glm::dvec3(0.0), glm::dvec3(0.0, 0.0, 1.0));
        const glm::mat4 lightProjection = glm::ortho(
            -radius, radius, -radius, radius, std::max(0.01, distance - radius * 2.0),
            distance + radius * 2.0);
        lightViewProj = lightProjection * lightView;

        // Save the caller's target before creating the shadow target: a
        // viewport renders into its own framebuffer, and restoring 0 here
        // would send the rest of the frame to the wrong place.
        GLint previousFbo = 0;
        GLint previousViewport[4] = {0, 0, 1, 1};
        gl->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previousFbo);
        gl->glGetIntegerv(GL_VIEWPORT, previousViewport);

        if (shadowFbo_ == 0) {
            gl->glGenTextures(1, &shadowTexture_);
            gl->glBindTexture(GL_TEXTURE_2D, shadowTexture_);
            gl->glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, 2048, 2048, 0,
                             GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
            gl->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
            const float border[4] = {1.0f, 1.0f, 1.0f, 1.0f};
            gl->glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
            gl->glGenFramebuffers(1, &shadowFbo_);
            gl->glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
            gl->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D,
                                       shadowTexture_, 0);
            gl->glDrawBuffer(GL_NONE);
            gl->glReadBuffer(GL_NONE);
            gl->glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFbo));
            gl->glBindTexture(GL_TEXTURE_2D, 0);
        }

        gl->glBindFramebuffer(GL_FRAMEBUFFER, shadowFbo_);
        gl->glViewport(0, 0, 2048, 2048);
        gl->glEnable(GL_DEPTH_TEST);
        gl->glDepthMask(GL_TRUE);
        gl->glClear(GL_DEPTH_BUFFER_BIT);
        gl->glDisable(GL_CULL_FACE);
        gl->glDisable(GL_BLEND);
        gl->glEnable(GL_POLYGON_OFFSET_FILL);
        gl->glPolygonOffset(1.5f, 1.5f);
        shadowProgram_.bind();
        gl->glUniformMatrix4fv(shadowProgram_.uniformLocation("uLightViewProj"), 1, GL_FALSE,
                               glm::value_ptr(lightViewProj));
        gl->glBindVertexArray(solidVao_);
        gl->glDrawArrays(GL_TRIANGLES, 0, solidVertexCount_);
        gl->glBindVertexArray(0);
        shadowProgram_.release();
        gl->glDisable(GL_POLYGON_OFFSET_FILL);
        gl->glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(previousFbo));
        gl->glViewport(previousViewport[0], previousViewport[1], previousViewport[2],
                       previousViewport[3]);
    }

    // --- Faces -------------------------------------------------------------
    if (solidVertexCount_ > 0) {
        WB_PROFILE_SCOPE("MeshRenderer::faces");
        gl->glEnable(GL_DEPTH_TEST);
        // X-ray faces are glass: they never occlude what is behind them, so
        // every edge of the model stays drawable.
        gl->glDepthMask(xray_ ? GL_FALSE : GL_TRUE);
        if (xray_) {
            gl->glEnable(GL_BLEND);
            // Keep the destination alpha at 1: the framebuffer is read back as
            // premultiplied RGBA, so writing glassy alpha into it turns every
            // covered pixel white once it is un-premultiplied for display.
            gl->glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                                    GL_ONE_MINUS_SRC_ALPHA);
        } else {
            gl->glDisable(GL_BLEND);
        }
        gl->glDisable(GL_CULL_FACE);

        // Push faces away from the eye so the edge lines and coplanar guides
        // drawn next win the depth test by a comfortable margin at any scale.
        gl->glEnable(GL_POLYGON_OFFSET_FILL);
        gl->glPolygonOffset(2.0f, 4.0f);

        // The plane is stored in world space; the buffers are reference-relative,
        // so the offset is shifted to match them.
        const glm::dvec3 sectionN = glm::normalize(sectionNormal_);
        const QVector4D clipPlane(
            static_cast<float>(sectionN.x), static_cast<float>(sectionN.y),
            static_cast<float>(sectionN.z),
            static_cast<float>(glm::dot(sectionN, sectionPosition_ - reference_)));

        // Lay down the nearest depth first, with no colour and no material
        // work. The shaded pass then runs only on the visible surface instead
        // of every back face and every overlapping solid the camera can see
        // through; the textured finishes are expensive enough per pixel that
        // cutting that overdraw matters on integrated graphics. X-ray is
        // excluded because its faces deliberately leave the depth buffer empty.
        if (!xray_) {
            gl->glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            if (sectionOn_) gl->glEnable(GL_CLIP_DISTANCE0);
            depthProgram_.bind();
            gl->glUniformMatrix4fv(depthProgram_.uniformLocation("uViewProj"), 1, GL_FALSE,
                                   glm::value_ptr(viewProjection));
            depthProgram_.setUniformValue("uClipPlane", clipPlane);
            depthProgram_.setUniformValue("uClipOn", sectionOn_ ? 1.0f : 0.0f);
            gl->glBindVertexArray(solidVao_);
            gl->glDrawArrays(GL_TRIANGLES, 0, solidVertexCount_);
            gl->glBindVertexArray(0);
            depthProgram_.release();
            if (sectionOn_) gl->glDisable(GL_CLIP_DISTANCE0);
            gl->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
            // Equal depths are the surfaces this prepass just found; let them
            // through the shaded pass while everything behind them fails.
            gl->glDepthFunc(GL_LEQUAL);
        }

        if (sectionOn_) gl->glEnable(GL_CLIP_DISTANCE0);
        solidProgram_.bind();
        gl->glUniformMatrix4fv(solidProgram_.uniformLocation("uViewProj"), 1, GL_FALSE,
                               glm::value_ptr(viewProjection));
        solidProgram_.setUniformValue("uBaseColor", QVector3D(0.91f, 0.92f, 0.94f));
        solidProgram_.setUniformValue("uKeyDirection", QVector3D(0.35f, -0.55f, 0.76f));
        solidProgram_.setUniformValue("uSunShadows", sunShadows_ ? 1.0f : 0.0f);
        gl->glUniformMatrix4fv(solidProgram_.uniformLocation("uLightViewProj"), 1, GL_FALSE,
                               glm::value_ptr(lightViewProj));
        gl->glActiveTexture(GL_TEXTURE0);
        gl->glBindTexture(GL_TEXTURE_2D, shadowTexture_);
        solidProgram_.setUniformValue("uShadowMap", 0);
        solidProgram_.setUniformValue("uAlpha", xray_ ? xrayAlpha_ : 1.0f);
        solidProgram_.setUniformValue("uDotScale", pixelScale_);

        solidProgram_.setUniformValue("uClipPlane", clipPlane);
        solidProgram_.setUniformValue("uClipOn", sectionOn_ ? 1.0f : 0.0f);

        // The palette's two cue colours. The alternative pair swaps which one
        // fills a selected face: the muted teal is the strongest contrast
        // against the model, and the cyan hover keeps the stipple visible.
        const bool mutedSelected = cuePalette_ == CuePalette::Muted;
        solidProgram_.setUniformValue(
            "uSelectedColor",
            mutedSelected ? QVector3D(0.322f, 0.478f, 0.478f) : QVector3D(0.055f, 0.694f, 0.824f));
        solidProgram_.setUniformValue(
            "uHoverColor",
            mutedSelected ? QVector3D(0.055f, 0.694f, 0.824f) : QVector3D(0.322f, 0.478f, 0.478f));

        gl->glBindVertexArray(solidVao_);
        gl->glDrawArrays(GL_TRIANGLES, 0, solidVertexCount_);
        gl->glBindVertexArray(0);
        solidProgram_.release();
        if (sectionOn_) gl->glDisable(GL_CLIP_DISTANCE0);

        if (!xray_) gl->glDepthFunc(GL_LESS);
        gl->glDisable(GL_POLYGON_OFFSET_FILL);
    }

    // --- Edges -------------------------------------------------------------
    if (edgeVertexCount_ > 0 || looseVertexCount_ > 0) {
        WB_PROFILE_SCOPE("MeshRenderer::edges");
        // In x-ray the depth buffer is empty (the faces above did not write it),
        // so the far side of the model draws too; in the solid view it is tested
        // normally and the hidden lines stay hidden.
        if (xray_) {
            gl->glDisable(GL_DEPTH_TEST);
        } else {
            gl->glEnable(GL_DEPTH_TEST);
            gl->glDepthFunc(GL_LEQUAL);
        }
        gl->glDepthMask(GL_FALSE);
        gl->glLineWidth(1.0f);

        edgeProgram_.bind();
        gl->glUniformMatrix4fv(edgeProgram_.uniformLocation("uViewProj"), 1, GL_FALSE,
                               glm::value_ptr(viewProjection));
        const glm::dvec3 sectionN = glm::normalize(sectionNormal_);
        edgeProgram_.setUniformValue(
            "uClipPlane",
            QVector4D(static_cast<float>(sectionN.x), static_cast<float>(sectionN.y),
                      static_cast<float>(sectionN.z),
                      static_cast<float>(glm::dot(sectionN, sectionPosition_ - reference_))));
        edgeProgram_.setUniformValue("uClipOn", sectionOn_ ? 1.0f : 0.0f);

        if (edgeVertexCount_ > 0) {
            edgeProgram_.setUniformValue(
                "uColor", xray_ ? QVector3D(0.30f, 0.33f, 0.38f) : QVector3D(0.16f, 0.18f, 0.22f));
            gl->glBindVertexArray(edgeVao_);
            gl->glDrawArrays(GL_LINES, 0, edgeVertexCount_);
            gl->glBindVertexArray(0);
        }
        if (looseVertexCount_ > 0) {
            // Loose lines and solid guides sit on the canvas, not on a face, so
            // they take their own colour and stay readable on a dark canvas.
            edgeProgram_.setUniformValue("uColor", QVector3D(looseEdgeColor_.r, looseEdgeColor_.g,
                                                             looseEdgeColor_.b));
            gl->glBindVertexArray(looseVao_);
            gl->glDrawArrays(GL_LINES, 0, looseVertexCount_);
            gl->glBindVertexArray(0);
        }
        edgeProgram_.release();
    }

    // Leave the context in the state expected by the next pass. In particular,
    // x-ray deliberately disables depth writes and changes the blend equation;
    // callers should not have to know which mesh pass ran to draw overlays.
    gl->glDepthMask(GL_TRUE);
    gl->glEnable(GL_DEPTH_TEST);
    gl->glDisable(GL_POLYGON_OFFSET_FILL);
    gl->glEnable(GL_BLEND);
    // Keep destination alpha at 1 for the next pass. Any later translucent
    // grid or overlay would otherwise make the widget's premultiplied back
    // buffer read back as white.
    gl->glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                            GL_ONE_MINUS_SRC_ALPHA);
}

void MeshRenderer::setOverlay(QOpenGLFunctions_3_3_Core* gl, const std::vector<float>& interleaved)
{
    overlayVertexCount_ = static_cast<int>(interleaved.size() / 7);
    if (overlayVertexCount_ == 0) return;
    gl->glBindBuffer(GL_ARRAY_BUFFER, overlayVbo_);
    const GLsizeiptr bytes = static_cast<GLsizeiptr>(interleaved.size() * sizeof(float));
    gl->glBufferData(GL_ARRAY_BUFFER, bytes, nullptr, GL_STREAM_DRAW);
    gl->glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, interleaved.data());
    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void MeshRenderer::setOverlayFill(QOpenGLFunctions_3_3_Core* gl,
                                  const std::vector<float>& interleaved)
{
    overlayFillVertexCount_ = static_cast<int>(interleaved.size() / 7);
    if (overlayFillVertexCount_ == 0) return;
    gl->glBindBuffer(GL_ARRAY_BUFFER, overlayFillVbo_);
    const GLsizeiptr bytes = static_cast<GLsizeiptr>(interleaved.size() * sizeof(float));
    gl->glBufferData(GL_ARRAY_BUFFER, bytes, nullptr, GL_STREAM_DRAW);
    gl->glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, interleaved.data());
    gl->glBindBuffer(GL_ARRAY_BUFFER, 0);
}

void MeshRenderer::drawOverlay(QOpenGLFunctions_3_3_Core* gl,
                              const glm::mat4& viewProjection)
{
    WB_PROFILE_SCOPE("MeshRenderer::drawOverlay");
    if (overlayVertexCount_ == 0 && overlayFillVertexCount_ == 0) return;

    if (overlayDepthTest_)
        gl->glEnable(GL_DEPTH_TEST);
    else
        gl->glDisable(GL_DEPTH_TEST);
    gl->glDepthMask(GL_FALSE);
    gl->glEnable(GL_BLEND);
    gl->glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE,
                            GL_ONE_MINUS_SRC_ALPHA);

    overlayProgram_.bind();
    gl->glUniformMatrix4fv(overlayProgram_.uniformLocation("uViewProj"), 1, GL_FALSE,
                           glm::value_ptr(viewProjection));
    if (overlayFillVertexCount_ > 0) {
        gl->glBindVertexArray(overlayFillVao_);
        gl->glDrawArrays(GL_TRIANGLES, 0, overlayFillVertexCount_);
    }
    if (overlayVertexCount_ > 0) {
        gl->glBindVertexArray(overlayVao_);
        gl->glDrawArrays(GL_LINES, 0, overlayVertexCount_);
    }
    gl->glBindVertexArray(0);
    overlayProgram_.release();

    gl->glDepthMask(GL_TRUE);
    gl->glEnable(GL_DEPTH_TEST);
}

void MeshRenderer::destroy(QOpenGLFunctions_3_3_Core* gl)
{
    if (solidVbo_ != 0) gl->glDeleteBuffers(1, &solidVbo_);
    if (markVbo_ != 0) gl->glDeleteBuffers(1, &markVbo_);
    if (solidVao_ != 0) gl->glDeleteVertexArrays(1, &solidVao_);
    if (edgeVbo_ != 0) gl->glDeleteBuffers(1, &edgeVbo_);
    if (edgeVao_ != 0) gl->glDeleteVertexArrays(1, &edgeVao_);
    if (looseVbo_ != 0) gl->glDeleteBuffers(1, &looseVbo_);
    if (looseVao_ != 0) gl->glDeleteVertexArrays(1, &looseVao_);
    if (shadowTexture_ != 0) gl->glDeleteTextures(1, &shadowTexture_);
    if (shadowFbo_ != 0) gl->glDeleteFramebuffers(1, &shadowFbo_);
    shadowTexture_ = 0;
    shadowFbo_ = 0;
    if (overlayVbo_ != 0) gl->glDeleteBuffers(1, &overlayVbo_);
    if (overlayVao_ != 0) gl->glDeleteVertexArrays(1, &overlayVao_);
    if (overlayFillVbo_ != 0) gl->glDeleteBuffers(1, &overlayFillVbo_);
    if (overlayFillVao_ != 0) gl->glDeleteVertexArrays(1, &overlayFillVao_);
    solidVbo_ = solidVao_ = markVbo_ = edgeVbo_ = edgeVao_ = looseVbo_ = looseVao_ = 0;
    faceIds_.clear();
    overlayVbo_ = overlayVao_ = 0;
    overlayFillVbo_ = overlayFillVao_ = 0;
    solidVertexCount_ = 0;
    edgeVertexCount_ = 0;
    looseVertexCount_ = 0;
    overlayVertexCount_ = 0;
    overlayFillVertexCount_ = 0;
}
