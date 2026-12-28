#include "MaterialPreview.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

#include <glm/glm.hpp>

namespace wb {
namespace {

using Vec2 = glm::dvec2;
using Vec3 = glm::dvec3;

// The helpers below are direct ports of the functions in the solid fragment
// shader (src/render/MeshRenderer.cpp). Keep them in step with the shader: the
// preview is meant to show the same material that the viewport draws.

double fract(double value)
{
    return value - std::floor(value);
}

Vec3 fract(const Vec3& value)
{
    return {fract(value.x), fract(value.y), fract(value.z)};
}

double mix(double a, double b, double t)
{
    return a + (b - a) * t;
}

Vec3 mix(const Vec3& a, const Vec3& b, double t)
{
    return a + (b - a) * t;
}

double smoothstep(double edge0, double edge1, double x)
{
    const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

double step(double edge, double x)
{
    return x >= edge ? 1.0 : 0.0;
}

double hash13(const Vec3& input)
{
    Vec3 p = fract(input * 0.1031);
    p += glm::dot(p, Vec3(p.y, p.z, p.x) + 33.33);
    return fract((p.x + p.y) * p.z);
}

double valueNoise(const Vec3& point)
{
    const Vec3 cell(std::floor(point.x), std::floor(point.y), std::floor(point.z));
    const Vec3 raw = fract(point);
    const Vec3 f(raw.x * raw.x * raw.x * (raw.x * (raw.x * 6.0 - 15.0) + 10.0),
                 raw.y * raw.y * raw.y * (raw.y * (raw.y * 6.0 - 15.0) + 10.0),
                 raw.z * raw.z * raw.z * (raw.z * (raw.z * 6.0 - 15.0) + 10.0));
    const auto corner = [&cell](double x, double y, double z) {
        return hash13(cell + Vec3(x, y, z));
    };
    const double n000 = corner(0.0, 0.0, 0.0);
    const double n100 = corner(1.0, 0.0, 0.0);
    const double n010 = corner(0.0, 1.0, 0.0);
    const double n110 = corner(1.0, 1.0, 0.0);
    const double n001 = corner(0.0, 0.0, 1.0);
    const double n101 = corner(1.0, 0.0, 1.0);
    const double n011 = corner(0.0, 1.0, 1.0);
    const double n111 = corner(1.0, 1.0, 1.0);
    return mix(mix(mix(n000, n100, f.x), mix(n010, n110, f.x), f.y),
               mix(mix(n001, n101, f.x), mix(n011, n111, f.x), f.y), f.z);
}

/// The shader's kOctaveRot matrix, column-major.
Vec3 octaveRotate(const Vec3& p)
{
    return {0.80 * p.x + 0.48 * p.y - 0.36 * p.z,
            -0.48 * p.x + 0.88 * p.y,
            0.36 * p.x + 0.93 * p.z};
}

double fbm3(Vec3 p)
{
    double total = 0.0;
    double amplitude = 0.5;
    p += Vec3(17.3, 31.7, 11.1);
    for (int i = 0; i < 3; ++i) {
        total += amplitude * valueNoise(p);
        p = octaveRotate(p * 2.04) + Vec3(1.7, 3.1, 5.3);
        amplitude *= 0.5;
    }
    return total;
}

double fbm2(Vec3 p)
{
    double total = 0.0;
    double amplitude = 0.5;
    p += Vec3(17.3, 31.7, 11.1);
    for (int i = 0; i < 2; ++i) {
        total += amplitude * valueNoise(p);
        p = octaveRotate(p * 2.03) + Vec3(2.9, 5.1, 7.7);
        amplitude *= 0.5;
    }
    return total;
}

Vec2 faceUv(const Vec3& p, const Vec3& normal)
{
    if (std::abs(normal.z) > 0.7) return {p.x, p.y};
    if (std::abs(normal.x) > 0.7) return {p.z, p.y};
    return {p.x, p.z};
}

Vec3 woodColor(const Vec3& p, const Vec3& normal, FaceFinish finish, const Vec3& axisInput,
               double crossScaleInput, double pixelInput)
{
    Vec3 light;
    Vec3 dark;
    double ringScale;
    double figure;
    double hardness;
    double poreStrength;
    double knotStrength;
    double rayStrength;
    switch (finish) {
    case FaceFinish::Walnut:
        light = Vec3(0.55, 0.39, 0.27);
        dark = Vec3(0.20, 0.11, 0.07);
        ringScale = 10.5;
        figure = 0.50;
        hardness = 0.50;
        poreStrength = 0.16;
        knotStrength = 0.28;
        rayStrength = 0.04;
        break;
    case FaceFinish::Pine:
        light = Vec3(0.92, 0.80, 0.58);
        dark = Vec3(0.64, 0.44, 0.22);
        ringScale = 6.8;
        figure = 0.82;
        hardness = 0.46;
        poreStrength = 0.07;
        knotStrength = 0.90;
        rayStrength = 0.03;
        break;
    case FaceFinish::Mahogany:
        light = Vec3(0.66, 0.30, 0.20);
        dark = Vec3(0.27, 0.09, 0.06);
        ringScale = 11.0;
        figure = 0.35;
        hardness = 0.56;
        poreStrength = 0.22;
        knotStrength = 0.12;
        rayStrength = 0.05;
        break;
    case FaceFinish::Oak:
    default:
        light = Vec3(0.83, 0.68, 0.46);
        dark = Vec3(0.49, 0.33, 0.18);
        ringScale = 8.5;
        figure = 0.65;
        hardness = 0.62;
        poreStrength = 0.24;
        knotStrength = 0.45;
        rayStrength = 0.14;
        break;
    }

    const double axisLength = glm::length(axisInput);
    const Vec3 axis =
        axisLength > 0.5 ? axisInput / axisLength : Vec3(1.0, 0.0, 0.0);
    const double crossScale = std::max(crossScaleInput, 1.0);
    const Vec3 helper = std::abs(axis.z) < 0.9 ? Vec3(0.0, 0.0, 1.0) : Vec3(1.0, 0.0, 0.0);
    const Vec3 acrossA = glm::normalize(glm::cross(axis, helper));
    const Vec3 acrossB = glm::cross(axis, acrossA);

    const double alongCoord = glm::dot(p, axis);
    const double u = glm::dot(p, acrossA) * crossScale;
    const double v = glm::dot(p, acrossB) * crossScale;

    // The grain space already carries crossScale, so its larger footprint is
    // the surface footprint times crossScale (crossScale is never below 1).
    const double pixel = pixelInput * crossScale;
    const double fine = 1.0 - smoothstep(0.004, 0.022, pixel);
    const double mid = 1.0 - smoothstep(0.018, 0.065, pixel);

    const Vec2 uvLog(u - 0.18, v + 0.34);
    const double radial = glm::length(uvLog);

    const double drift = fbm3(Vec3(alongCoord * 0.9, uvLog.x * 0.7, uvLog.y * 0.7)) - 0.5;
    const double streak = fbm2(Vec3(alongCoord * 0.45, uvLog.x * 3.8, uvLog.y * 3.8)) - 0.5;
    const Vec3 early = light * (0.96 + 0.12 * drift + 0.07 * streak);
    const Vec3 deep = dark * (0.95 + 0.12 * drift + 0.06 * streak);

    const Vec2 knotCoord(alongCoord / 0.78, uvLog.x / 0.78);
    const Vec2 knotCell(std::floor(knotCoord.x), std::floor(knotCoord.y));
    const Vec2 knotLocal(fract(knotCoord.x) - 0.5, fract(knotCoord.y) - 0.5);
    const double knotChance = hash13(Vec3(knotCell.x, knotCell.y, 19.3));
    const Vec2 knotOffset =
        (Vec2(hash13(Vec3(knotCell.x, knotCell.y, 1.7)),
              hash13(Vec3(knotCell.x, knotCell.y, 4.3))) -
         0.5) *
        0.40;
    const double knotDistance =
        glm::length((knotLocal - knotOffset) * Vec2(1.0, 1.55));
    const double knotMask = step(0.88, knotChance) * knotStrength;
    const double knotDeflect =
        knotMask * 0.11 * std::exp(-knotDistance * knotDistance * 70.0);

    const double warp = fbm2(Vec3(alongCoord * 1.15, uvLog.x * 2.1, uvLog.y * 2.1)) - 0.5;
    const double spacing =
        0.88 + 0.24 * valueNoise(Vec3(uvLog.x * 1.6, uvLog.y * 1.6, alongCoord * 0.55));
    const double ringCoord =
        (radial + knotDeflect) * ringScale * spacing + warp * (0.45 + 0.85 * figure);
    const double growth = std::floor(ringCoord);
    const double phase = fract(ringCoord);

    const double late = smoothstep(0.50, 0.86, phase) * (1.0 - smoothstep(0.91, 0.99, phase));
    const double crisp =
        smoothstep(0.80, 0.91, phase) * (1.0 - smoothstep(0.94, 0.985, phase));

    const double ringPixel = std::max(std::abs(ringScale * spacing * pixel), 0.001);
    const double ringAA = 1.0 - smoothstep(0.28, 0.85, ringPixel);

    const double yearTone = hash13(Vec3(growth, 3.1, 7.7));
    const double ringMix =
        mix(0.32, 0.12 + 0.54 * late + 0.34 * hardness * crisp * mid, ringAA);
    Vec3 wood = mix(early, deep, ringMix);
    wood *= 0.95 + 0.10 * yearTone * ringAA;

    if (std::abs(glm::dot(normal, axis)) > 0.85) {
        const double angle = std::atan2(uvLog.y, uvLog.x);
        const double spokes =
            std::sin(angle * 78.0 + valueNoise(Vec3(radial * 7.0, angle * 2.0, 3.0)) * 4.5) *
                0.5 +
            0.5;
        wood = mix(wood, early * 1.06, smoothstep(0.82, 0.96, spokes) * 0.14 * mid);

        const double fineRing = fract(ringCoord * 3.0 + 0.25);
        const double fineBand =
            smoothstep(0.55, 0.85, fineRing) * (1.0 - smoothstep(0.90, 1.0, fineRing));
        wood *= 1.0 - 0.05 * fineBand * fine * ringAA;

        const double pith = 1.0 - smoothstep(0.0, 0.032, radial);
        wood = mix(wood, deep * 0.52, pith * 0.85);

        const double endPores =
            valueNoise(Vec3(uvLog.x * 115.0, uvLog.y * 115.0, alongCoord * 4.0));
        wood *= 0.92 + 0.15 * endPores * fine;
    } else {
        const double fiber =
            fbm3(Vec3(alongCoord * 3.8, uvLog.x * 82.0, uvLog.y * 82.0)) - 0.5;
        wood *= 1.0 + 0.13 * fiber * fine;

        const double vesselNoise =
            valueNoise(Vec3(alongCoord * 16.0, uvLog.x * 130.0, uvLog.y * 130.0));
        const double pores = smoothstep(0.70, 0.88, vesselNoise) * (1.0 - late * 0.75);
        wood = mix(wood, deep * 0.62, pores * poreStrength * fine);

        const double fleck =
            smoothstep(0.73, 0.90, fbm2(Vec3(alongCoord * 18.0, uvLog.x * 3.2, uvLog.y * 3.2)));
        wood = mix(wood, early * 1.08, fleck * rayStrength * mid);

        const double eye = knotMask * (1.0 - smoothstep(0.008, 0.036, knotDistance));
        const double bark = knotMask * smoothstep(0.028, 0.040, knotDistance) *
                            (1.0 - smoothstep(0.040, 0.058, knotDistance));
        const double halo = knotMask * 0.22 * (1.0 - smoothstep(0.040, 0.14, knotDistance));
        wood = mix(wood, deep * 0.42, std::clamp(eye * 0.90 + bark * 0.55 + halo, 0.0, 1.0));
    }
    return wood;
}

Vec3 brickColor(const Vec3& p, const Vec3& normal, double crossScaleInput, double pixelInput)
{
    const double scale = std::clamp(std::sqrt(std::max(crossScaleInput, 1.0)), 1.0, 2.8);
    const Vec3 sp = p * scale;
    const Vec2 uv = faceUv(sp, normal);
    constexpr double course = 0.075;
    constexpr double length = 0.215;
    constexpr double joint = 0.011;

    const double pixel = pixelInput * scale;
    const double fine = 1.0 - smoothstep(0.003, 0.020, pixel);

    const double row = std::floor(uv.y / course);
    double rowMod = row - 2.0 * std::floor(row / 2.0);
    const double shift = rowMod * length * 0.5 +
                         (valueNoise(Vec3(row, 2.0, 5.0)) - 0.5) * 0.018;
    const double shifted = uv.x + shift;
    const double fy = fract(uv.y / course) * course;
    const double fx = fract(shifted / length) * length;
    double edge = std::min(std::min(fx, length - fx), std::min(fy, course - fy));
    edge += (fbm2(sp * 95.0) - 0.5) * 0.004;

    const double mortar = 1.0 - smoothstep(joint, joint + 0.0035, edge);
    const double cavity = smoothstep(joint, joint + 0.028, edge);

    const double brickId = hash13(Vec3(row, std::floor(shifted / length), 3.0));
    const double kiln = hash13(Vec3(row * 1.7, std::floor(shifted / length), 9.1));
    Vec3 base = mix(Vec3(0.45, 0.18, 0.13), Vec3(0.74, 0.37, 0.25), brickId);
    base = mix(base, Vec3(0.38, 0.22, 0.18), smoothstep(0.75, 1.0, kiln) * 0.45);
    base *= 0.80 + 0.32 * fbm2(sp * 22.0 + Vec3(brickId * 17.0));
    base *= 0.94 + 0.12 * valueNoise(sp * 165.0) * fine;

    const Vec3 grout = Vec3(0.77, 0.75, 0.70) * (0.86 + 0.22 * valueNoise(sp * 58.0));
    Vec3 color = mix(base, grout, mortar);
    color *= 0.85 + 0.15 * cavity;
    return color;
}

Vec3 concreteColor(const Vec3& p, double crossScaleInput, double pixelInput)
{
    const double scale = std::clamp(std::sqrt(std::max(crossScaleInput, 1.0)), 1.0, 2.4);
    const Vec3 sp = p * scale;
    const double pixel = pixelInput * scale;
    const double fine = 1.0 - smoothstep(0.003, 0.020, pixel);
    const double mid = 1.0 - smoothstep(0.015, 0.050, pixel);

    const double stain = fbm3(sp * 2.4 + Vec3(4.2, 8.7, 1.9));
    const double body = fbm2(sp * 8.5 + Vec3(11.3, 2.1, 6.4));
    Vec3 base = Vec3(0.60, 0.61, 0.60);
    base *= 0.82 + 0.30 * stain;
    base *= 0.90 + 0.20 * body;

    const double chips = smoothstep(0.80, 0.94, valueNoise(sp * 55.0 + Vec3(7.1, 3.3, 9.5)));
    base += Vec3(0.045, 0.045, 0.040) * chips * mid;
    const double aggregate = valueNoise(sp * 130.0 + Vec3(2.5, 14.1, 5.8));
    base += Vec3(0.055, 0.055, 0.050) * smoothstep(0.74, 0.92, aggregate) * fine;
    const double pits = smoothstep(0.65, 0.86, fbm2(sp * 42.0 + Vec3(9.2, 4.7, 12.1)));
    base *= 1.0 - 0.24 * pits * mid;

    base += Vec3(0.020, 0.012, -0.008) * (valueNoise(sp * 3.0) - 0.5);
    return base;
}

Vec3 checkerColor(const Vec3& p, const Vec3& normal, double crossScaleInput)
{
    const double scale = std::clamp(std::sqrt(std::max(crossScaleInput, 1.0)), 1.0, 2.8);
    const Vec3 sp = p * scale;
    const Vec2 uv = faceUv(sp, normal);
    constexpr double tileSize = 0.20;
    const Vec2 cell(std::floor(uv.x / tileSize), std::floor(uv.y / tileSize));
    const Vec2 local(fract(uv.x / tileSize), fract(uv.y / tileSize));
    const double dark = cell.x + cell.y - 2.0 * std::floor((cell.x + cell.y) / 2.0);

    const double edge = std::min(std::min(local.x, 1.0 - local.x),
                                 std::min(local.y, 1.0 - local.y));
    const double grout = 1.0 - smoothstep(0.018, 0.036, edge);
    const double cavity = smoothstep(0.018, 0.09, edge);

    const double tileTone = hash13(Vec3(cell.x, cell.y, 5.0));
    const Vec3 bone = Vec3(0.87, 0.85, 0.79) * (0.96 + 0.07 * tileTone);
    const Vec3 charcoal = Vec3(0.16, 0.18, 0.22) * (0.92 + 0.12 * tileTone);
    Vec3 color = mix(bone, charcoal, dark);
    color *= 0.95 + 0.09 * valueNoise(sp * 24.0);

    const Vec3 groutColor = Vec3(0.60, 0.58, 0.54) * (0.88 + 0.16 * valueNoise(sp * 72.0));
    color = mix(color, groutColor, grout);
    color *= 0.84 + 0.16 * cavity;
    return color;
}

Vec3 stripeColor(const Vec3& p, const Vec3& normal, double crossScaleInput, double pixelInput)
{
    const double scale = std::clamp(std::sqrt(std::max(crossScaleInput, 1.0)), 1.0, 2.8);
    const Vec3 sp = p * scale;
    const double pixel = pixelInput * scale;
    const double fine = 1.0 - smoothstep(0.003, 0.020, pixel);

    const Vec2 uv = faceUv(sp, normal);
    const double wobble = (valueNoise(sp * 6.5) - 0.5) * 0.004;
    const double coordinate = (uv.x + uv.y + wobble) / 0.13;
    const double band = fract(coordinate);
    const double ink = smoothstep(0.44, 0.56, band);

    const double stripeId = hash13(Vec3(std::floor(coordinate), 4.0, 6.0));
    const Vec3 cream = Vec3(0.88, 0.86, 0.78) * (0.97 + 0.05 * stripeId);
    const Vec3 teal = Vec3(0.13, 0.38, 0.41) * (0.94 + 0.10 * stripeId);
    Vec3 tone = mix(cream, teal, ink);
    tone *= 0.95 + 0.10 * valueNoise(sp * 80.0 + Vec3(3.1)) * fine;
    tone *= 0.94 + 0.10 * fbm2(sp * 20.0);
    return tone;
}

Vec3 herringboneColor(const Vec3& p, const Vec3& normal, double crossScaleInput,
                      double pixelInput)
{
    const double scale = std::clamp(std::sqrt(std::max(crossScaleInput, 1.0)), 1.0, 2.8);
    const Vec3 sp = p * scale;
    const double pixel = pixelInput * scale;
    const double fine = 1.0 - smoothstep(0.003, 0.020, pixel);

    const Vec2 uv = faceUv(sp, normal);
    const double row = std::floor(uv.y / 0.09);
    const double rowMod = row - 2.0 * std::floor(row / 2.0);
    const double direction = rowMod < 0.5 ? 1.0 : -1.0;
    const double across = (uv.x + direction * uv.y) / 0.11;
    const double along = (uv.y - direction * uv.x) / 0.11;
    const double board = fract(across);
    const double seam = smoothstep(0.0, 0.028, board) * (1.0 - smoothstep(0.972, 1.0, board));

    const double boardId = std::floor(across);
    const double tone = hash13(Vec3(boardId, row * 0.37, 8.0));
    const Vec3 lightBoard(0.72, 0.53, 0.33);
    const Vec3 darkBoard(0.44, 0.28, 0.16);
    Vec3 face = mix(lightBoard, darkBoard, tone);

    const double warp =
        fbm2(Vec3(along * 1.4, across * 2.2, boardId * 5.1)) - 0.5;
    const double ring = fract(across * 2.4 + warp * 1.6 + tone * 3.0);
    const double late = smoothstep(0.50, 0.85, ring) * (1.0 - smoothstep(0.90, 0.99, ring));
    const double fiber = valueNoise(Vec3(along * 3.5, across * 38.0, boardId * 2.3)) - 0.5;
    face = mix(face, face * 0.72, late * 0.55);
    face *= 1.0 + 0.12 * fiber * fine;
    face *= 0.94 + 0.12 * valueNoise(sp * 22.0);

    return mix(Vec3(0.18, 0.11, 0.07), face, seam);
}

/// The finish colour on the ball's own surface, at a point and normal of the
/// unit sphere. This is the one expensive call: it runs per cylinder texel.
Vec3 finishColorAt(const Material& material, const Vec3& p, const Vec3& normal, double pixel)
{
    if (material.kind == Material::Kind::Color) return material.color;
    if (material.kind != Material::Kind::Finish) return Vec3(0.91, 0.92, 0.94);

    const Vec3 axis(1.0, 0.0, 0.0);
    constexpr double crossScale = 1.0;
    switch (material.finish) {
    case FaceFinish::Brick:
        return brickColor(p, normal, crossScale, pixel);
    case FaceFinish::Concrete:
        return concreteColor(p, crossScale, pixel);
    case FaceFinish::Checker:
        return checkerColor(p, normal, crossScale);
    case FaceFinish::Stripes:
        return stripeColor(p, normal, crossScale, pixel);
    case FaceFinish::Herringbone:
        return herringboneColor(p, normal, crossScale, pixel);
    case FaceFinish::Oak:
    case FaceFinish::Walnut:
    case FaceFinish::Pine:
    case FaceFinish::Mahogany:
        return woodColor(p, normal, material.finish, axis, crossScale, pixel);
    case FaceFinish::Plain:
    default:
        return Vec3(0.91, 0.92, 0.94);
    }
}

constexpr double kPi = 3.14159265358979323846;

unsigned char toByte(double value)
{
    return static_cast<unsigned char>(std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
}

}  // namespace

MaterialPreviewCylinder buildMaterialPreviewCylinder(const Material& material, int columns,
                                                     int rows)
{
    MaterialPreviewCylinder cylinder;
    cylinder.columns = std::max(columns, 8);
    cylinder.rows = std::max(rows, 4);
    cylinder.rgba.assign(static_cast<std::size_t>(cylinder.columns) *
                             static_cast<std::size_t>(cylinder.rows) * 4,
                         0);

    // The finish sample point is the surface point in the solid space the
    // shader uses (-0.5..0.5 across a solid's extent), so the grain, courses
    // and tiles appear at the same scale as on a model. The texel footprint
    // guides the texture maths' own detail cut-off.
    constexpr double radius = 0.5;
    const double pixel = (2.0 * radius) / cylinder.rows;

    for (int row = 0; row < cylinder.rows; ++row) {
        const double y = 1.0 - 2.0 * (row + 0.5) / cylinder.rows;
        const double ring = std::sqrt(std::max(1.0 - y * y, 0.0));
        for (int column = 0; column < cylinder.columns; ++column) {
            const double angle = 2.0 * kPi * (column + 0.5) / cylinder.columns;
            const Vec3 normal(ring * std::sin(angle), y, ring * std::cos(angle));
            const Vec3 color = finishColorAt(material, normal * radius, normal, pixel);

            const std::size_t offset =
                (static_cast<std::size_t>(row) * static_cast<std::size_t>(cylinder.columns) +
                 static_cast<std::size_t>(column)) *
                4;
            cylinder.rgba[offset] = toByte(color.x);
            cylinder.rgba[offset + 1] = toByte(color.y);
            cylinder.rgba[offset + 2] = toByte(color.z);
            cylinder.rgba[offset + 3] = 255;
        }
    }
    return cylinder;
}

void renderMaterialPreview(const MaterialPreviewCylinder& cylinder, int size,
                           std::vector<unsigned char>& rgba, double yawRadians)
{
    if (size < 2) size = 2;
    rgba.assign(static_cast<std::size_t>(size) * static_cast<std::size_t>(size) * 4, 0);

    const int columns = cylinder.columns;
    const int rows = cylinder.rows;
    if (columns < 1 || rows < 1 ||
        cylinder.rgba.size() != static_cast<std::size_t>(columns) *
                                     static_cast<std::size_t>(rows) * 4) {
        return;
    }

    // A unit-diameter sphere. The light stays in view space, so the highlight
    // does not swing with the turn; only the texture travels.
    constexpr double radius = 0.5;
    const Vec3 key = glm::normalize(Vec3(0.35, -0.55, 0.76));
    const Vec3 fill = glm::normalize(Vec3(-0.55, 0.65, 0.25));
    const double half = size * 0.5;
    // The turn in columns, so a lookup does not have to redo the angle maths.
    const double yawColumns = yawRadians / (2.0 * kPi) * columns;

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            const double sx = (x + 0.5 - half) / half;
            const double sy = -(y + 0.5 - half) / half;
            const double rr = sx * sx + sy * sy;
            if (rr >= 1.0) continue;

            const double nz = std::sqrt(1.0 - rr);
            const Vec3 normal(sx, sy, nz);

            // Math note: turning the ball by `yaw` moves the finish to a smaller
            // local azimuth, so the lookup walks the cylinder backwards.
            const double azimuth = std::atan2(sx, nz);
            double column = azimuth / (2.0 * kPi) * columns - 0.5 - yawColumns;
            column -= columns * std::floor(column / columns);
            double line = (1.0 - sy) * 0.5 * rows - 0.5;
            line = std::clamp(line, 0.0, static_cast<double>(rows - 1));

            const int column0 = static_cast<int>(std::floor(column)) % columns;
            const int column1 = (column0 + 1) % columns;
            const double columnMix = column - std::floor(column);
            const int line0 = static_cast<int>(std::floor(line));
            const int line1 = std::min(line0 + 1, rows - 1);
            const double lineMix = line - static_cast<double>(line0);

            const auto texel = [&cylinder, columns](int row, int column, int channel) {
                const std::size_t offset =
                    (static_cast<std::size_t>(row) * static_cast<std::size_t>(columns) +
                     static_cast<std::size_t>(column)) *
                        4 +
                    static_cast<std::size_t>(channel);
                return static_cast<double>(cylinder.rgba[offset]) / 255.0;
            };

            Vec3 base(0.0);
            for (int channel = 0; channel < 3; ++channel) {
                const double top = mix(texel(line0, column0, channel),
                                       texel(line0, column1, channel), columnMix);
                const double bottom = mix(texel(line1, column0, channel),
                                          texel(line1, column1, channel), columnMix);
                const double value = mix(top, bottom, lineMix);
                if (channel == 0) base.x = value;
                else if (channel == 1) base.y = value;
                else base.z = value;
            }

            const double keyLight = std::max(glm::dot(normal, key), 0.0);
            const double fillLight = std::max(glm::dot(normal, fill), 0.0);
            const double shade = 0.60 + 0.30 * keyLight + 0.10 * fillLight;
            const Vec3 color = glm::clamp(base * shade, Vec3(0.0), Vec3(1.0));

            // One pixel of soft coverage at the rim keeps the silhouette smooth.
            const double rimPixels = (1.0 - std::sqrt(rr)) * half;
            const double alpha = std::clamp(rimPixels + 0.5, 0.0, 1.0);
            const std::size_t offset =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(size) +
                 static_cast<std::size_t>(x)) *
                4;
            rgba[offset] = toByte(color.x);
            rgba[offset + 1] = toByte(color.y);
            rgba[offset + 2] = toByte(color.z);
            rgba[offset + 3] = static_cast<unsigned char>(std::lround(alpha * 255.0));
        }
    }
}

void renderMaterialTile(const Material& material, int width, int height,
                        std::vector<unsigned char>& rgba)
{
    if (width < 1) width = 1;
    if (height < 1) height = 1;
    rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, 255);
    const Vec3 normal(0.0, 0.0, 1.0);
    // Half a metre across the tile and the height it needs for its aspect: the
    // same scale the shader gives a solid's face, so the sample reads as the
    // material and not a crop of a single ring.
    const double spanX = 0.6;
    const double spanY = spanX * static_cast<double>(height) / static_cast<double>(width);
    const double pixel = spanX / static_cast<double>(width);
    for (int y = 0; y < height; ++y) {
        const double v = 0.5 - (y + 0.5) / height;
        for (int x = 0; x < width; ++x) {
            const double u = (x + 0.5) / width - 0.5;
            const Vec3 p(u * spanX, v * spanY, 0.0);
            const Vec3 color = finishColorAt(material, p, normal, pixel);
            const std::size_t offset =
                (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                 static_cast<std::size_t>(x)) *
                4;
            rgba[offset] = toByte(color.x);
            rgba[offset + 1] = toByte(color.y);
            rgba[offset + 2] = toByte(color.z);
        }
    }
}

}  // namespace wb
