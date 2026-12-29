#pragma once

#include <array>
#include <vector>

#include "kernel/types.h"
#include "model/camera.h"

namespace wb {

class Document;
class Mesh;
struct Group;

/// A recognised board: an oriented box grouped as one solid, with its axes
/// sorted longest to shortest (length, width, thickness). `half` holds the
/// half extents along `axis`. `halfPitch` is half of the repeated joint pitch
/// stored when a multi-socket joint pattern was cut on the board, or zero.
struct BoardShape {
    bool valid = false;
    int groupId = -1;
    Vec3 center{0.0};
    std::array<Vec3, 3> axis{Vec3(1.0, 0.0, 0.0), Vec3(0.0, 1.0, 0.0), Vec3(0.0, 0.0, 1.0)};
    std::array<double, 3> half{0.0, 0.0, 0.0};
    double halfPitch = 0.0;
    /// Stable mesh face ids of the board, so an ungrouped board (groupId -1)
    /// can still be told apart from the other ungrouped solids and itself.
    std::vector<int> faceIds;

    /// Centre of the face on `axis[which]` facing `sign` (+1 or -1).
    Vec3 faceCenter(int which, int sign) const
    {
        return center + axis[static_cast<std::size_t>(which)] *
                            (half[static_cast<std::size_t>(which)] * static_cast<double>(sign));
    }

    /// Half extent of the box along an arbitrary direction: the support of the
    /// box from its centre toward `direction`.
    double extentAlong(const Vec3& direction) const;

    /// The twelve box edges at `translation` from the board's current place,
    /// as paired endpoints, for drawing a preview of where it will land.
    std::vector<Vec3> previewAt(const Vec3& translation) const;
};

/// Why a board snap candidate was offered. Order is implementation-free; the
/// interface names the kind directly.
enum class BoardSnapKind {
    None,
    EndToEnd,
    FaceToFace,
    FlushSide,
    JointSeat,
    Corner,
    NotchSeat
};

/// English name for the candidate, used by prompts and status text.
const char* boardSnapLabel(BoardSnapKind kind);

/// One board-to-board snap candidate.
struct BoardSnapCandidate {
    bool valid = false;
    BoardSnapKind kind = BoardSnapKind::None;
    int targetGroup = -1;
    /// Target feature point the cursor snapped near, in world coordinates.
    Vec3 anchor{0.0};
    /// Translation from the moving board's start position to the snapped one.
    Vec3 translation{0.0};
    /// Distance the board moves from its start, for the offset readout.
    double offset = 0.0;
    /// The moving board's outline at the snapped position, as paired endpoints.
    std::vector<Vec3> preview;
};

/// Recognises a grouped box solid as a board. A group created by Add Board is
/// tagged and stays recognised after joints or router cuts add faces; otherwise
/// a group is recognised only when it is a closed six-face eight-corner box.
BoardShape boardShapeForGroup(const Document& document, int groupId);

/// The same recognition against an arbitrary mesh, for pre-drag snapshots.
BoardShape boardShapeForMesh(const Mesh& mesh, const Group& group, int groupId);

/// The moving board when `faces` is exactly every face of one grouped or
/// component board, or every face of one closed box-like solid that has not
/// been grouped. A board made into a component is still a board.
BoardShape boardShapeForSelection(const Document& document, const std::vector<int>& faces);

/// Recognises the faces of one closed ungrouped solid as a board. The caller
/// already knows the faces form a closed component (for example from
/// `closedSolidFacesAt`); this does not scan the mesh for components again.
BoardShape boardShapeForClosedSolid(const Document& document, const std::vector<int>& faces);

/// Faces of the closed solid component containing `face` (faces joining across
/// shared edges), or empty when that component is open or `face` is invalid.
/// A closed solid has a twin across every one of its edges.
std::vector<int> closedSolidFacesAt(const Mesh& mesh, int face);

/// Whether `faces` is exactly one closed solid component of `mesh`.
bool facesFormClosedSolid(const Mesh& mesh, const std::vector<int>& faces);

/// A half-lap style step cut across the full width of a board, sunk into one
/// broad face. `faceSign` is +1 when the cut opens on the board's + thickness
/// face (axis[2]) and -1 on the other. `depth` is the distance from the cut's
/// face down to its floor, `width` the cut's length along the board's length
/// axis, and `along` the floor centre's offset from the board centre along the
/// length axis. Two notches on crossing boards, one opening up and one down,
/// interlock when each trench is as wide as the board that sits in it and the
/// two floors meet.
struct BoardNotch {
    int faceSign = 0;
    double depth = 0.0;
    double width = 0.0;
    double along = 0.0;
};

/// All full-width step cuts in the broad faces of `shape`, read from `mesh`
/// where the board currently sits. Empty for a plain board.
std::vector<BoardNotch> boardNotches(const Mesh& mesh, const BoardShape& shape);

/// A board read with its two long axes in either order, plus how many faces lie
/// on its most detailed end. Kept with the prepared snap targets, because it is
/// derived from a board's faces and does not change while that board travels.
struct BoardAxisVariant {
    BoardShape shape;
    int penalty = 0;
    int cutEnds = 0;
};

/// One valid corner pose between a target and the moving board.
struct BoardCornerMatch {
    int targetVariant = 0;
    int movingVariant = 0;
    int endSign = 0;
    int sideSign = 0;
    bool fitted = false;
    /// True when the moving board carries the stopped end sockets and the
    /// target board carries the through cut on its broad face. The pose is the
    /// mirror of the ordinary corner seat, so the fit is solved with the two
    /// shapes exchanged and the translation reversed.
    bool reversed = false;
    double lateral = 0.0;
};

/// Snap targets and their axis variants, prepared once for a drag. Rebuilding
/// this on every mouse move re-reads every target board's faces, re-scores
/// its cut ends and re-matches every corner footprint, which reads as lag
/// while a cut board travels.
struct BoardSnapPrep {
    struct Target {
        BoardShape shape;
        int groupId = -1;
        std::vector<BoardAxisVariant> variants;
            std::vector<BoardCornerMatch> cornerMatches;
    bool cornerMatched = false;
    /// Half-lap notches found on this target board at drag start.
    std::vector<BoardNotch> notches;
};
    std::vector<Target> targets;
    std::vector<BoardAxisVariant> movingVariants;
    /// Half-lap notches of the moving board at drag start.
    std::vector<BoardNotch> movingNotches;
};

/// Collects the snap targets for `moving` and prepares their axis variants.
/// Call once at the start of a drag; the target boards do not move during it.
BoardSnapPrep prepareBoardSnap(const Document& document, const BoardShape& moving);

/// Finds the best board-to-board snap for `moving` against every other board
/// in `document`, reusing prepared targets. `rawTarget` is the free cursor
/// target, `rawDelta` the free translation from the drag's base point, and
/// `screen` the cursor position used to choose whose board feature is near
/// enough. Pure: it reads the document and changes nothing.
BoardSnapCandidate findBoardSnap(const Document& document, const BoardShape& moving,
                                 const BoardSnapPrep& prepared, const Vec3& rawTarget,
                                 const Vec3& rawDelta, const Camera& camera,
                                 const glm::dvec2& screen);

/// Convenience overload that prepares targets for a single call.
BoardSnapCandidate findBoardSnap(const Document& document, const BoardShape& moving,
                                 const Vec3& rawTarget, const Vec3& rawDelta, const Camera& camera,
                                 const glm::dvec2& screen);

}  // namespace wb
