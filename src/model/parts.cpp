#include "parts.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "infer/board.h"
#include "kernel/mesh.h"
#include "model/document.h"

namespace wb {
namespace {

const char* finishLabel(FaceFinish finish)
{
    switch (finish) {
        case FaceFinish::Oak: return "Oak";
        case FaceFinish::Walnut: return "Walnut";
        case FaceFinish::Pine: return "Pine";
        case FaceFinish::Mahogany: return "Mahogany";
        case FaceFinish::Brick: return "Brick";
        case FaceFinish::Concrete: return "Concrete";
        case FaceFinish::Checker: return "Checker";
        case FaceFinish::Stripes: return "Stripes";
        case FaceFinish::Herringbone: return "Herringbone";
        case FaceFinish::Plain: return "";
    }
    return "";
}

std::string colourHex(const Vec3& colour)
{
    const auto channel = [](double value) {
        const double clamped = std::clamp(value, 0.0, 1.0);
        return static_cast<int>(std::lround(clamped * 255.0));
    };
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", channel(colour.x),
                  channel(colour.y), channel(colour.z));
    return buffer;
}

/// The one material shown for a piece: its finish when every finished face
/// shares one, otherwise the one flat colour, or Mixed when they disagree.
std::string materialOf(const Document& document, const std::vector<int>& faces)
{
    const Mesh& mesh = document.mesh();
    std::string finish;
    std::string colour;
    bool mixed = false;

    for (int face : faces) {
        if (face < 0 || face >= mesh.faceCount()) continue;
        const FaceFinish faceFinish = mesh.faceFinish(face);
        if (faceFinish != FaceFinish::Plain) {
            const std::string label = finishLabel(faceFinish);
            if (finish.empty())
                finish = label;
            else if (finish != label)
                mixed = true;
        }
        if (mesh.hasFaceColor(face)) {
            const std::string hex = colourHex(mesh.faceColor(face));
            if (colour.empty())
                colour = hex;
            else if (colour != hex)
                mixed = true;
        }
    }

    if (mixed || (!finish.empty() && !colour.empty())) return "Mixed";
    if (!finish.empty()) return finish;
    if (!colour.empty()) return colour;
    return "Plain";
}

/// Sorts the extents of the faces' bounding box longest to shortest.
void boundsSize(const Mesh& mesh, const std::vector<int>& faces, double* length, double* width,
                double* thickness)
{
    Vec3 low(1e300);
    Vec3 high(-1e300);
    bool any = false;
    for (int face : faces) {
        if (face < 0 || face >= mesh.faceCount()) continue;
        for (int vertex : mesh.faceLoop(face)) {
            const Vec3& position = mesh.vertices()[static_cast<std::size_t>(vertex)].position;
            low.x = std::min(low.x, position.x);
            low.y = std::min(low.y, position.y);
            low.z = std::min(low.z, position.z);
            high.x = std::max(high.x, position.x);
            high.y = std::max(high.y, position.y);
            high.z = std::max(high.z, position.z);
            any = true;
        }
    }
    double extents[3] = {0.0, 0.0, 0.0};
    if (any) {
        extents[0] = high.x - low.x;
        extents[1] = high.y - low.y;
        extents[2] = high.z - low.z;
    }
    std::sort(extents, extents + 3, std::greater<double>());
    *length = extents[0];
    *width = extents[1];
    *thickness = extents[2];
}

void shapeSize(const BoardShape& shape, const Mesh& mesh, const std::vector<int>& faces,
               double* length, double* width, double* thickness)
{
    if (shape.valid) {
        *length = shape.half[0] * 2.0;
        *width = shape.half[1] * 2.0;
        *thickness = shape.half[2] * 2.0;
        return;
    }
    boundsSize(mesh, faces, length, width, thickness);
}

/// The grain direction of one piece: the stored group or component direction
/// matched to the board's three axes (or the bounding box's, sorted longest to
/// shortest, for a non-board), falling back to the shape's long axis.
PartGrain grainFor(const Document& document, const BoardShape& shape, const Mesh& mesh,
                   const std::vector<int>& faces)
{
    const Vec3 stored = faces.empty() ? Vec3(0.0) : document.grainForFace(faces.front());
    if (glm::length(stored) <= 1e-9) return PartGrain::Length;
    const Vec3 direction = glm::normalize(stored);

    Vec3 axes[3];
    if (shape.valid) {
        axes[0] = shape.axis[0];
        axes[1] = shape.axis[1];
        axes[2] = shape.axis[2];
    } else {
        Vec3 low(1e300);
        Vec3 high(-1e300);
        bool any = false;
        for (int face : faces) {
            if (face < 0 || face >= mesh.faceCount()) continue;
            for (int vertex : mesh.faceLoop(face)) {
                const Vec3& position =
                    mesh.vertices()[static_cast<std::size_t>(vertex)].position;
                low.x = std::min(low.x, position.x);
                low.y = std::min(low.y, position.y);
                low.z = std::min(low.z, position.z);
                high.x = std::max(high.x, position.x);
                high.y = std::max(high.y, position.y);
                high.z = std::max(high.z, position.z);
                any = true;
            }
        }
        double extent[3] = {0.0, 0.0, 0.0};
        if (any) {
            extent[0] = high.x - low.x;
            extent[1] = high.y - low.y;
            extent[2] = high.z - low.z;
        }
        int order[3] = {0, 1, 2};
        std::sort(order, order + 3,
                  [&extent](int a, int b) { return extent[a] > extent[b]; });
        for (int i = 0; i < 3; ++i) {
            axes[i] = Vec3(0.0);
            if (order[i] == 0) axes[i].x = 1.0;
            if (order[i] == 1) axes[i].y = 1.0;
            if (order[i] == 2) axes[i].z = 1.0;
        }
    }

    double best = -1.0;
    int bestIndex = 0;
    for (int i = 0; i < 3; ++i) {
        const double along = std::abs(glm::dot(direction, axes[i]));
        if (along > best) {
            best = along;
            bestIndex = i;
        }
    }
    if (bestIndex == 1) return PartGrain::Width;
    if (bestIndex == 2) return PartGrain::Thickness;
    return PartGrain::Length;
}

std::string trimmed(const std::string& text)
{
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

struct GroupKey {
    std::string role;
    std::string material;
    long long length = 0;
    long long width = 0;
    long long thickness = 0;
    bool isBoard = false;
    PartGrain grain = PartGrain::Length;

    bool operator==(const GroupKey& other) const
    {
        return role == other.role && material == other.material && length == other.length &&
               width == other.width && thickness == other.thickness &&
               isBoard == other.isBoard && grain == other.grain;
    }
};

GroupKey keyFor(const PartPiece& piece)
{
    const auto millimetres = [](double metres) {
        return static_cast<long long>(std::llround(metres * 1000.0));
    };
    return GroupKey{piece.role, piece.material, millimetres(piece.length),
                    millimetres(piece.width), millimetres(piece.thickness), piece.isBoard,
                    piece.grain};
}

}  // namespace

std::string partRoleName(const std::string& name)
{
    std::string body = trimmed(name);
    std::size_t end = body.size();
    while (end > 0 && std::isdigit(static_cast<unsigned char>(body[end - 1]))) --end;
    if (end == body.size()) return body;  // no number at the end
    std::size_t cut = end;
    while (cut > 0 && std::isspace(static_cast<unsigned char>(body[cut - 1]))) --cut;
    if (cut == 0) return body;  // the name is only a number
    return body.substr(0, cut);
}

PartsCollection collectParts(const Document& document)
{
    PartsCollection collection;
    const Mesh& mesh = document.mesh();

    for (const Group& group : document.groups()) {
        std::vector<int> faces;
        for (int id : group.faceIds) {
            const int index = mesh.faceIndexById(id);
            if (index >= 0) faces.push_back(index);
        }
        if (faces.empty()) continue;

        PartPiece piece;
        piece.name = group.name.empty() ? "Group " + std::to_string(group.id) : group.name;
        piece.role = partRoleName(piece.name);
        piece.faces = std::move(faces);
        piece.groupId = group.id;
        piece.material = materialOf(document, piece.faces);
        piece.names = {piece.name};
        const BoardShape shape = boardShapeForGroup(document, group.id);
        piece.isBoard = shape.valid;
        shapeSize(shape, mesh, piece.faces, &piece.length, &piece.width, &piece.thickness);
        piece.grain = grainFor(document, shape, mesh, piece.faces);
        collection.pieces.push_back(std::move(piece));
    }

    for (const Component& component : document.components()) {
        const std::vector<int> faces = document.componentFaces(component.id);
        if (faces.empty()) continue;

        PartPiece piece;
        piece.name = component.name.empty() ? "Component " + std::to_string(component.id)
                                            : component.name;
        piece.role = partRoleName(piece.name);
        piece.faces = faces;
        piece.componentId = component.id;
        piece.count = std::max(1, document.componentInstanceCount(component.id));
        piece.material = materialOf(document, piece.faces);
        for (const ComponentInstance& instance : document.componentInstances()) {
            if (instance.componentId != component.id || instance.baseOccurrence) continue;
            if (!instance.name.empty()) piece.names.push_back(instance.name);
        }
        const BoardShape shape = boardShapeForMesh(mesh, component, component.id);
        piece.isBoard = shape.valid;
        shapeSize(shape, mesh, piece.faces, &piece.length, &piece.width, &piece.thickness);
        piece.grain = grainFor(document, shape, mesh, piece.faces);
        collection.pieces.push_back(std::move(piece));
    }

    std::vector<GroupKey> partKeys;
    for (int index = 0; index < static_cast<int>(collection.pieces.size()); ++index) {
        const PartPiece& piece = collection.pieces[static_cast<std::size_t>(index)];
        const GroupKey key = keyFor(piece);
        const auto found = std::find(partKeys.begin(), partKeys.end(), key);
        if (found == partKeys.end()) {
            PartGroup part;
            part.role = piece.role;
            part.material = piece.material;
            part.length = piece.length;
            part.width = piece.width;
            part.thickness = piece.thickness;
            part.isBoard = piece.isBoard;
            part.grain = piece.grain;
            part.pieceIndices.push_back(index);
            collection.parts.push_back(std::move(part));
            partKeys.push_back(key);
        } else {
            const std::size_t position =
                static_cast<std::size_t>(found - partKeys.begin());
            collection.parts[position].pieceIndices.push_back(index);
        }
    }

    return collection;
}

int partQuantity(const PartsCollection& collection, const PartGroup& part)
{
    int total = 0;
    for (int index : part.pieceIndices) {
        if (index < 0 || index >= static_cast<int>(collection.pieces.size())) continue;
        total += std::max(1, collection.pieces[static_cast<std::size_t>(index)].count);
    }
    return total;
}

double partTotalLength(const PartsCollection& collection, const PartGroup& part)
{
    if (!part.isBoard) return 0.0;
    // Sum each piece's own length: merging rounds sizes to the millimetre, so a
    // part can hold pieces that differ by a fraction of one.
    double total = 0.0;
    for (int index : part.pieceIndices) {
        if (index < 0 || index >= static_cast<int>(collection.pieces.size())) continue;
        const PartPiece& piece = collection.pieces[static_cast<std::size_t>(index)];
        total += piece.length * static_cast<double>(std::max(1, piece.count));
    }
    return total;
}

PartsTotals partTotals(const PartsCollection& collection)
{
    PartsTotals totals;
    totals.parts = static_cast<int>(collection.parts.size());
    for (const PartGroup& part : collection.parts) {
        totals.pieces += partQuantity(collection, part);
        totals.boardLength += partTotalLength(collection, part);
    }
    return totals;
}

const char* partGrainLabel(PartGrain grain)
{
    switch (grain) {
        case PartGrain::Length: return "Length";
        case PartGrain::Width: return "Width";
        case PartGrain::Thickness: return "Thickness";
    }
    return "Length";
}

}  // namespace wb
