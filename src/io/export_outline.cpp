#include "export_outline.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <ostream>
#include <sstream>
#include <string>
#include <vector>

#include "atomic_file.h"
#include "model/document.h"

namespace wb {
namespace {

using Vec2 = glm::dvec2;

struct OutlineLoop {
    std::vector<Vec2> points;
    bool hole = false;
};

std::filesystem::path fromUtf8(const std::string& text)
{
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

std::string numberText(double value)
{
    if (!std::isfinite(value)) value = 0.0;
    if (std::fabs(value) < 1e-12) value = 0.0;
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(15) << value;
    return out.str();
}

void writeNumber(std::ostream& out, double value)
{
    out << numberText(value);
}

double signedArea(const std::vector<Vec2>& points)
{
    double twice = 0.0;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const Vec2& here = points[index];
        const Vec2& next = points[(index + 1) % points.size()];
        twice += here.x * next.y - next.x * here.y;
    }
    return twice * 0.5;
}

int dxfUnitCode(Unit unit)
{
    switch (unit) {
        case Unit::Inch: return 1;
        case Unit::Millimeter: return 4;
        case Unit::Centimeter: return 5;
        case Unit::Meter: return 6;
    }
    return 6;
}

bool writeSvg(const std::vector<OutlineLoop>& loops, double width, double height, Unit unit,
              std::ostream& out)
{
    const double scale = 1.0 / unitInMeters(unit);
    // SVG has no metre length unit, so the physical size is carried in
    // millimetres while the viewBox stays in the project unit (metres).
    const double physicalScale = unit == Unit::Meter ? 1000.0 : scale;
    const char* physicalSuffix = unit == Unit::Meter ? "mm" : unitSuffix(unit);
    // A 0.1 mm hairline in project units; cutting software only needs the path.
    const double strokeWidth = 0.0001 / unitInMeters(unit);

    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"";
    writeNumber(out, width * physicalScale);
    out << physicalSuffix << "\" height=\"";
    writeNumber(out, height * physicalScale);
    out << physicalSuffix << "\" viewBox=\"0 0 ";
    writeNumber(out, width * scale);
    out << ' ';
    writeNumber(out, height * scale);
    out << "\" fill=\"none\" stroke=\"#000000\" stroke-width=\"";
    writeNumber(out, strokeWidth);
    out << "\" stroke-linejoin=\"round\">\n";
    for (const OutlineLoop& loop : loops) {
        if (loop.points.size() < 3) continue;
        out << "  <path d=\"M";
        for (std::size_t index = 0; index < loop.points.size(); ++index) {
            const Vec2& point = loop.points[index];
            if (index > 0) out << " L";
            out << ' ';
            writeNumber(out, point.x * scale);
            out << ' ';
            writeNumber(out, (height - point.y) * scale);
        }
        out << " Z\"/>\n";
    }
    out << "</svg>\n";
    return static_cast<bool>(out);
}

bool writeDxf(const std::vector<OutlineLoop>& loops, Unit unit, std::ostream& out)
{
    const double scale = 1.0 / unitInMeters(unit);
    out << "0\nSECTION\n2\nHEADER\n9\n$ACADVER\n1\nAC1009\n";
    out << "9\n$INSUNITS\n70\n" << dxfUnitCode(unit) << "\n";
    out << "0\nENDSEC\n0\nSECTION\n2\nENTITIES\n";
    for (const OutlineLoop& loop : loops) {
        if (loop.points.size() < 3) continue;
        // R12 POLYLINE/VERTEX entities are read by nearly every DXF importer.
        out << "0\nPOLYLINE\n8\n0\n66\n1\n70\n1\n10\n0\n20\n0\n30\n0\n";
        for (const Vec2& point : loop.points) {
            out << "0\nVERTEX\n8\n0\n10\n";
            writeNumber(out, point.x * scale);
            out << "\n20\n";
            writeNumber(out, point.y * scale);
            out << "\n30\n0\n";
        }
        out << "0\nSEQEND\n8\n0\n";
    }
    out << "0\nENDSEC\n0\nEOF\n";
    return static_cast<bool>(out);
}

}  // namespace

bool exportOutline(const Document& document, OutlineFormat format, Unit unit, std::ostream& out,
                   std::string* error)
{
    const auto fail = [error](const char* message) {
        if (error) *error = message;
        return false;
    };

    const Mesh& mesh = document.mesh();
    std::vector<int> faces;
    for (int face : document.selection().faces) {
        if (face < 0 || face >= mesh.faceCount()) continue;
        if (std::find(faces.begin(), faces.end(), face) == faces.end()) faces.push_back(face);
    }
    if (faces.empty())
        return fail("Select a face or a flat part to export an outline.");
    std::sort(faces.begin(), faces.end());

    const Vec3 rawNormal = mesh.faceNormal(faces.front());
    const double normalLength = glm::length(rawNormal);
    if (!(normalLength > 1e-12)) return fail("The selected face has no plane.");
    const Vec3 normal = rawNormal / normalLength;

    // Check that every selected face lies on the first face's plane. A flat
    // part can be several coplanar faces; anything tilted is refused rather
    // than silently projected.
    constexpr double kFlatTolerance = 1e-5;
    Vec3 anchor(0.0);
    bool haveAnchor = false;
    for (int face : faces) {
        for (const std::vector<int>& loop : mesh.faceLoops(face)) {
            for (int vertex : loop) {
                if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
                const Vec3& point = mesh.vertices()[static_cast<std::size_t>(vertex)].position;
                if (!haveAnchor) {
                    anchor = point;
                    haveAnchor = true;
                    continue;
                }
                if (std::abs(glm::dot(point - anchor, normal)) > kFlatTolerance)
                    return fail("The selected faces are not flat. Select one face or coplanar "
                                "faces.");
            }
        }
    }
    if (!haveAnchor) return fail("The selected face has no closed outline.");

    // A right-handed basis u, v with u x v = normal keeps the face's winding.
    // Pick the world axis least aligned with the normal so the projection is
    // stable and upright for the common XY, XZ and YZ faces.
    const Vec3 axes[3] = {Vec3(1.0, 0.0, 0.0), Vec3(0.0, 1.0, 0.0), Vec3(0.0, 0.0, 1.0)};
    int reference = 0;
    double smallest = std::abs(normal.x);
    for (int index = 1; index < 3; ++index) {
        const double component = std::abs(normal[static_cast<std::size_t>(index)]);
        if (component < smallest - 1e-12) {
            smallest = component;
            reference = index;
        }
    }
    Vec3 u = axes[reference] - normal * glm::dot(axes[reference], normal);
    if (glm::length(u) <= 1e-12) {
        reference = (reference + 1) % 3;
        u = axes[reference] - normal * glm::dot(axes[reference], normal);
    }
    u = glm::normalize(u);
    const Vec3 v = glm::cross(normal, u);

    std::vector<OutlineLoop> loops;
    for (int face : faces) {
        const std::vector<std::vector<int>> faceLoops = mesh.faceLoops(face);
        for (std::size_t loopIndex = 0; loopIndex < faceLoops.size(); ++loopIndex) {
            OutlineLoop loop;
            loop.hole = loopIndex > 0;
            for (int vertex : faceLoops[loopIndex]) {
                if (vertex < 0 || vertex >= mesh.vertexCount()) continue;
                const Vec3& point = mesh.vertices()[static_cast<std::size_t>(vertex)].position;
                const Vec2 projected(glm::dot(point, u), glm::dot(point, v));
                if (!loop.points.empty() &&
                    glm::distance(loop.points.back(), projected) <= 1e-9)
                    continue;
                loop.points.push_back(projected);
            }
            while (loop.points.size() >= 2 &&
                   glm::distance(loop.points.front(), loop.points.back()) <= 1e-9)
                loop.points.pop_back();
            if (loop.points.size() < 3) continue;
            const double area = signedArea(loop.points);
            if (std::abs(area) <= 1e-14) continue;
            // Outer loops run counter-clockwise and holes clockwise in the 2D
            // frame, so downstream tools see a consistent boundary direction.
            if ((!loop.hole && area < 0.0) || (loop.hole && area > 0.0))
                std::reverse(loop.points.begin(), loop.points.end());
            loops.push_back(std::move(loop));
        }
    }
    if (loops.empty()) return fail("The selected face has no closed outline.");

    // Shift the outline so its lower-left corner is the origin; this keeps
    // every exported part at (0, 0) regardless of where it sits in the model.
    double minX = loops.front().points.front().x;
    double minY = loops.front().points.front().y;
    double maxX = minX;
    double maxY = minY;
    for (const OutlineLoop& loop : loops) {
        for (const Vec2& point : loop.points) {
            minX = std::min(minX, point.x);
            minY = std::min(minY, point.y);
            maxX = std::max(maxX, point.x);
            maxY = std::max(maxY, point.y);
        }
    }
    const double width = maxX - minX;
    const double height = maxY - minY;
    if (!(width > 1e-12) || !(height > 1e-12) || !std::isfinite(width) ||
        !std::isfinite(height))
        return fail("The selected face has no closed outline.");
    for (OutlineLoop& loop : loops) {
        for (Vec2& point : loop.points) {
            point.x -= minX;
            point.y -= minY;
        }
    }

    const bool written = format == OutlineFormat::Svg
                             ? writeSvg(loops, width, height, unit, out)
                             : writeDxf(loops, unit, out);
    if (!written) return fail("Could not write the outline.");
    return true;
}

bool exportOutlineFile(const Document& document, OutlineFormat format, Unit unit,
                       const std::string& path, std::string* error)
{
    const std::filesystem::path target = fromUtf8(path);
    std::filesystem::path temporary = target;
    temporary += ".tmp";

    std::error_code ignored;
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            if (error) *error = "Could not open " + path + " for writing.";
            return false;
        }
        if (!exportOutline(document, format, unit, out, error)) {
            out.close();
            std::filesystem::remove(temporary, ignored);
            return false;
        }
        out.flush();
        if (!out) {
            out.close();
            std::filesystem::remove(temporary, ignored);
            if (error) *error = "Could not write " + path + ".";
            return false;
        }
    }
    if (!replaceFile(temporary, target)) {
        std::filesystem::remove(temporary, ignored);
        if (error) *error = "Could not replace " + path + ".";
        return false;
    }
    return true;
}

}  // namespace wb
