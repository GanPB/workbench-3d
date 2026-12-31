#include "export_mesh.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ostream>
#include <string>

#include "atomic_file.h"
#include "kernel/triangulate.h"
#include "model/document.h"
#include "model/document_render.h"

namespace wb {
namespace {

/// UTF-8 in, filesystem path out, so a Windows export finds a path with an
/// accented name instead of reading the bytes in the ANSI code page.
std::filesystem::path fromUtf8(const std::string& text)
{
    return std::filesystem::path(
        std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
}

void writeLittleEndian(std::ostream& out, std::uint32_t value)
{
    char bytes[4];
    bytes[0] = static_cast<char>(value & 0xffu);
    bytes[1] = static_cast<char>((value >> 8) & 0xffu);
    bytes[2] = static_cast<char>((value >> 16) & 0xffu);
    bytes[3] = static_cast<char>((value >> 24) & 0xffu);
    out.write(bytes, 4);
}

void writeFloat(std::ostream& out, float value)
{
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof bits);
    writeLittleEndian(out, bits);
}

/// Binary STL: an 80-byte header, a triangle count, then fifty bytes a triangle
/// — the face normal, its three corners and a filler word. The format defines
/// little-endian, so the bytes are written by hand rather than by copying a
/// struct.
bool writeStl(const RenderMesh& mesh, std::ostream& out)
{
    const int triangles = mesh.triangleCount();

    const std::string note = "Workbench 3D binary STL, model in metres";
    char header[80] = {};
    std::memcpy(header, note.data(), std::min(sizeof header, note.size()));
    out.write(header, sizeof header);
    writeLittleEndian(out, static_cast<std::uint32_t>(triangles));

    for (int triangle = 0; triangle < triangles; ++triangle) {
        const std::size_t firstVertex = static_cast<std::size_t>(triangle) * 3;
        for (int axis = 0; axis < 3; ++axis)
            writeFloat(out, mesh.triangleNormals[firstVertex * 3 + static_cast<std::size_t>(axis)]);
        for (int corner = 0; corner < 3; ++corner) {
            const std::size_t position = (firstVertex + static_cast<std::size_t>(corner)) * 3;
            for (int axis = 0; axis < 3; ++axis)
                writeFloat(out, static_cast<float>(mesh.trianglePositions[position + axis]));
        }
        out.put('\0');
        out.put('\0');
    }
    return static_cast<bool>(out);
}

/// Wavefront OBJ. The triangles are unindexed on the way out of the kernel, so
/// each one gets its own three `v` entries and one `vn`; that is the same
/// geometry a modelling program draws, without inventing an index buffer here.
bool writeObj(const RenderMesh& mesh, std::ostream& out)
{
    const int triangles = mesh.triangleCount();

    out << "# Workbench 3D export, model in metres\n";
    out << std::setprecision(17);

    for (int vertex = 0; vertex < triangles * 3; ++vertex) {
        const std::size_t position = static_cast<std::size_t>(vertex) * 3;
        out << "v " << mesh.trianglePositions[position] << ' '
            << mesh.trianglePositions[position + 1] << ' ' << mesh.trianglePositions[position + 2]
            << '\n';
    }
    for (int triangle = 0; triangle < triangles; ++triangle) {
        const std::size_t normal = static_cast<std::size_t>(triangle) * 3;
        out << "vn " << mesh.triangleNormals[normal] << ' ' << mesh.triangleNormals[normal + 1]
            << ' ' << mesh.triangleNormals[normal + 2] << '\n';
    }
    for (int triangle = 0; triangle < triangles; ++triangle) {
        const int first = triangle * 3 + 1;
        const int normal = triangle + 1;
        out << "f " << first << "//" << normal << ' ' << first + 1 << "//" << normal << ' '
            << first + 2 << "//" << normal << '\n';
    }
    return static_cast<bool>(out);
}

}  // namespace

bool exportDocument(const Document& document, ExportFormat format, std::ostream& out,
                    std::string* error)
{
    const RenderMesh mesh = renderDocument(document);
    if (mesh.triangleCount() == 0) {
        if (error) *error = "There is nothing to export: the model has no faces.";
        return false;
    }

    const bool written = format == ExportFormat::Stl ? writeStl(mesh, out) : writeObj(mesh, out);
    if (!written && error) *error = "Could not write the export.";
    return written;
}

bool exportDocumentFile(const Document& document, ExportFormat format, const std::string& path,
                        std::string* error)
{
    // Like the document save, the export goes to a temp file beside the target
    // and is moved over it only when whole, so a failed export leaves the old
    // file intact.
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
        if (!exportDocument(document, format, out, error)) {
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
