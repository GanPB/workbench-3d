// Joint tool, board and pocket cutting tests.
#include "tools_test_support.h"

namespace {

/// Presets turn a hovered board face into a joint footprint: the nearest edge
/// sets the direction and the open side, the hovered point sets the offset, and
/// the width and depth come from the preset or from typed values. Drawing the
/// footprint and cutting it are one command, so one undo restores the board.
void jointPresetsCutBoards()
{
    const auto makeBoard = [](wb::Document& document) {
        check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.2, 0.0, 0.0),
                                wb::Vec3(0.2, 0.1, 0.0), wb::Vec3(0.0, 0.1, 0.0)}),
              "the joint board is built");
        check(document.extrudeFace(0, 0.02) >= 0, "the joint board is 20 mm thick");
    };
    Camera camera = testCamera();

    {
        // A rabbet runs flush with the nearest long edge.
        wb::Document document;
        makeBoard(document);
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Rabbet);
        check(near(joint.width(), 0.012) && near(joint.depth(), 0.012),
              "the rabbet preset is 12 x 12 mm");

        const wb::Vec3 point(0.1, 0.002, 0.02);
        joint.hover(queryAt(camera, document, point));
        check(joint.hasFace(), "the rabbet target face is picked");
        check(joint.previewLines().size() == 8, "the rabbet footprint is previewed");

        const double before = volume(document);
        const auto revision = document.revision();
        check(joint.click(queryAt(camera, document, point)), "the rabbet is cut");
        check(near(before - volume(document), 0.2 * 0.012 * 0.012, 1e-9),
              "the rabbet removes 200 x 12 x 12 mm, got " +
                  std::to_string(before - volume(document)));
        check(document.revision() == revision + 1,
              "drawing the footprint and cutting it are one undo step");
        checkValid(document, "after a preset rabbet");
        check(document.undo() && near(volume(document), before, 1e-9),
              "one undo restores the rabbet");
    }

    {
        // A dado crosses the face from the nearest edge to the far side.
        wb::Document document;
        makeBoard(document);
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Dado);

        // The default test camera frames metres, which makes this 200 mm board
        // only a few pixels wide; a closer camera keeps the middle an On Face
        // hit instead of an edge snap.
        Camera close = testCamera();
        close.setDistance(1.0);

        // A dado is usually wanted in the middle. Two and a half millimetres
        // off the centre still snaps there: the face's smaller span is 100 mm,
        // so the snap zone is 5 mm.
        const wb::Vec3 offCentre(0.1025, 0.05, 0.02);
        joint.hover(queryAt(close, document, offCentre));
        check(joint.centered(), "the dado snaps to the middle of the face");
        double minX = 1e9;
        double maxX = -1e9;
        for (const wb::Vec3& point : joint.previewLines()) {
            minX = std::min(minX, point.x);
            maxX = std::max(maxX, point.x);
        }
        check(near(minX, 0.094, 1e-9) && near(maxX, 0.106, 1e-9),
              "the centred dado straddles the face's middle");
        const wb::Vec3 awayFromCentre(0.15, 0.05, 0.02);
        joint.hover(queryAt(close, document, awayFromCentre));
        check(!joint.centered(), "the dado does not snap away from the middle");

        const double before = volume(document);
        check(joint.click(queryAt(close, document, offCentre)), "the dado is cut");
        check(near(before - volume(document), 0.012 * 0.1 * 0.008, 1e-9),
              "the dado removes a 12 x 100 x 8 mm channel, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after a preset dado");
    }

    {
        // A groove is stopped at both ends, and typed values replace the preset.
        wb::Document document;
        makeBoard(document);
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Groove);

        const wb::Vec3 point(0.1, 0.03, 0.02);
        joint.hover(queryAt(camera, document, point));
        check(joint.previewDimensions(0.008, 0.004), "typed groove dimensions are taken");
        const double before = volume(document);
        check(joint.click(queryAt(camera, document, point)), "the groove is cut");
        check(near(before - volume(document), (0.2 - 0.02) * 0.008 * 0.004, 1e-9),
              "the stopped groove removes 180 x 8 x 4 mm, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after a typed groove");
    }

    {
        // A groove preview stays on the side face near the board's end. The
        // side is only 20 mm thick, too narrow for the 10 mm stops at each end
        // of a groove running across the thickness; the nearest-edge rule used
        // to pick the short end edge and drop the preview there. Every preset
        // keeps its preview near the end and in the middle.
        wb::Document document;
        makeBoard(document);
        wb::JointTool joint(document);
        Camera front;
        front.setViewport(1000, 800);
        CameraView view;
        view.target = wb::Vec3(0.1, 0.0, 0.01);
        view.distance = 1.0;
        view.yaw = -std::numbers::pi * 0.5;
        view.pitch = 0.0;
        view.orthoHeight = 0.1;
        view.orthographic = true;
        check(front.setView(view), "the joint side camera is set");

        const wb::Vec3 nearEnd(0.196, 0.0, 0.01);
        const wb::Vec3 middle(0.1, 0.0, 0.01);
        for (wb::JointPreset preset :
             {wb::JointPreset::Groove, wb::JointPreset::Rabbet, wb::JointPreset::Dado,
              wb::JointPreset::HalfLap, wb::JointPreset::Dovetail}) {
            const std::string name = wb::jointPresetName(preset);
            joint.setPreset(preset);
            joint.hover(queryAt(front, document, nearEnd, 6.0));
            check(joint.hasFace(), name + ": the side face is picked near its end");
            check(!joint.previewLines().empty(),
                  name + ": the preview stays near the board end");
            joint.hover(queryAt(front, document, middle, 6.0));
            check(!joint.previewLines().empty(),
                  name + ": the preview stays at the middle of the board side");
        }
        joint.setPreset(wb::JointPreset::Groove);
        joint.hover(queryAt(front, document, nearEnd, 6.0));
        const double before = volume(document);
        check(joint.click(queryAt(front, document, nearEnd, 6.0)),
              "the groove near the side's end is cut");
        check(near(before - volume(document), (0.2 - 0.02) * 0.006 * 0.006, 1e-9),
              "the end-side groove runs the length of the board, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after a groove near the side's end");
    }

    {
        wb::Document document;
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::HalfLap);
        check(near(joint.width(), 0.0) && near(joint.depth(), 0.025),
              "the half lap asks for half the face and a 25 mm lap");
        joint.cyclePreset(1);
        check(joint.preset() == wb::JointPreset::Dovetail,
              "the half lap is followed by the dovetail");
        joint.setPreset(wb::JointPreset::Dovetail);
        check(near(joint.width(), 0.012) && near(joint.depth(), 0.025),
              "the dovetail preset is 12 mm at the mouth, 25 mm deep");
        joint.cyclePreset(1);
        check(joint.preset() == wb::JointPreset::Mortise,
              "the dovetail is followed by the mortise");
        joint.cyclePreset(1);
        check(joint.preset() == wb::JointPreset::Tenon,
              "the mortise is followed by the tenon");
        check(near(joint.width(), 0.012) && near(joint.depth(), 0.025),
              "the tenon preset is 12 mm wide, 25 mm long");
        joint.cyclePreset(1);
        check(joint.preset() == wb::JointPreset::Groove, "the presets wrap at the end");
        joint.cyclePreset(-1);
        check(joint.preset() == wb::JointPreset::Tenon,
              "the presets step back over the tenon");
        joint.cyclePreset(-1);
        check(joint.preset() == wb::JointPreset::Mortise,
              "the presets step back over the mortise");
        joint.cyclePreset(-1);
        check(joint.preset() == wb::JointPreset::Dovetail, "the presets wrap backwards");
    }
}

/// A 40 x 40 x 1000 mm post: a narrow face where a dado wants most or all of
/// the width. The footprint's start used to be clamped against `maxAlong -
/// width` without first checking that the channel fits, so a width equal to
/// the face (or wider) inverted the range and libstdc++ aborted the process.
void dadoOnANarrowPost()
{
    constexpr double kPost = 0.04;
    constexpr double kLength = 1.0;

    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kPost, 0.0, 0.0),
                            wb::Vec3(kPost, kPost, 0.0), wb::Vec3(0.0, kPost, 0.0)}),
          "the narrow post is built");
    check(document.extrudeFace(0, kLength) >= 0, "the post is 1 m long");

    Camera camera = testCamera();
    camera.setDistance(4.0);
    const wb::Vec3 middle(kPost * 0.5, kPost * 0.5, kLength);

    {
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Dado);
        joint.hover(queryAt(camera, document, middle));
        check(joint.hasFace(), "the post's end face is picked for a dado");

        const double before = volume(document);
        check(joint.click(queryAt(camera, document, middle)), "the post's dado is cut");
        check(near(before - volume(document), 0.012 * kPost * 0.008, 1e-12),
              "the post's dado removes 12 x 40 x 8 mm, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after a dado on a 40 mm post");
    }

    {
        // The board sits off the origin, so its 40 mm span is a hair under
        // 0.04 in binary: asking for the full 40 mm used to invert the clamp.
        wb::Document offset;
        constexpr double o = 0.001;
        check(offset.addFace({wb::Vec3(o, o, 0.0), wb::Vec3(o + kPost, o, 0.0),
                              wb::Vec3(o + kPost, o + kPost, 0.0),
                              wb::Vec3(o, o + kPost, 0.0)}),
              "the offset post is built");
        check(offset.extrudeFace(0, kLength) >= 0, "the offset post is 1 m long");

        wb::JointTool joint(offset);
        joint.setPreset(wb::JointPreset::Dado);
        check(joint.previewDimensions(kPost, 0.008), "a full-width dado is asked for");
        const wb::Vec3 point(o + kPost * 0.5, o + kPost * 0.5, kLength);
        joint.hover(queryAt(camera, offset, point));
        check(joint.hasFace(), "the offset post's end face is picked");
        check(joint.previewLines().size() == 8,
              "a full-width dado on a 40 mm face still draws a footprint");
        check(joint.click(queryAt(camera, offset, point)), "the full-width dado is cut");
        checkValid(offset, "after a full-width dado on a 40 mm post");
    }

    {
        // A long face whose nearest edge is the 40 mm end: its along span is
        // 40 mm while it runs a metre inward, so an oversized width is not
        // capped by the inward span. This is the inverted range that aborted.
        wb::Document longBoard;
        check(longBoard.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kPost, 0.0, 0.0),
                                 wb::Vec3(kPost, kLength, 0.0),
                                 wb::Vec3(0.0, kLength, 0.0)}),
              "the long board is built");
        check(longBoard.extrudeFace(0, kPost) >= 0, "the long board is 40 mm thick");

        wb::JointTool joint(longBoard);
        joint.setPreset(wb::JointPreset::Dado);
        check(joint.previewDimensions(0.05, 0.008), "a 50 mm dado is asked for on a 40 mm edge");
        const wb::Vec3 nearEnd(kPost * 0.5, 0.02, kPost);
        joint.hover(queryAt(camera, longBoard, nearEnd));
        check(joint.previewLines().size() == 8,
              "an oversized dado is clamped to the 40 mm edge");
        const double before = volume(longBoard);
        check(joint.click(queryAt(camera, longBoard, nearEnd)),
              "the clamped dado is cut");
        // A dado spans the face, so the cut is 40 mm wide along the edge,
        // the board's full length inward, and 8 mm deep.
        check(near(before - volume(longBoard), kPost * kLength * 0.008, 1e-9),
              "the clamped dado runs the board's full length, got " +
                  std::to_string(before - volume(longBoard)));
        checkValid(longBoard, "after a clamped dado on a long board");
    }

    {
        // A channel wider than a square face is clamped to the face instead of
        // inverting the clamp; the request becomes the full-face slice.
        wb::Document wide;
        check(wide.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kPost, 0.0, 0.0),
                            wb::Vec3(kPost, kPost, 0.0), wb::Vec3(0.0, kPost, 0.0)}),
              "the oversize board is built");
        check(wide.extrudeFace(0, kLength) >= 0, "the oversize board is 1 m long");

        wb::JointTool joint(wide);
        joint.setPreset(wb::JointPreset::Dado);
        check(joint.previewDimensions(0.05, 0.008), "an oversize dado is asked for");
        const wb::Vec3 point(kPost * 0.5, kPost * 0.5, kLength);
        joint.hover(queryAt(camera, wide, point));
        check(joint.previewLines().size() == 8, "an oversize dado is clamped to the face");
        check(joint.click(queryAt(camera, wide, point)),
              "the clamped dado on a square face is cut");
        checkValid(wide, "after a clamped dado on a square face");
    }
}

/// The joint preview reports the clear space between its footprint and each
/// face edge, so the placement can be read before the cut is made.
void jointPreviewShowsItsPlacement()
{
    wb::Document document;
    Camera camera = testCamera();
    constexpr double kLength = 2.0;
    constexpr double kWidth = 1.0;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kLength, 0.0, 0.0),
                            wb::Vec3(kLength, kWidth, 0.0), wb::Vec3(0.0, kWidth, 0.0)}),
          "the board face is drawn");
    const wb::Vec3 centre(kLength * 0.5, kWidth * 0.5, 0.0);

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Dado);
    joint.hover(queryAt(camera, document, centre));
    check(joint.hasFace(), "the board face is picked for the dado");
    check(joint.centered(), "the dado centres on the face");
    check(joint.gaps().size() == 2,
          "a through dado reports the two gaps along the edge, got " +
              std::to_string(joint.gaps().size()));
    if (joint.gaps().size() == 2) {
        check(near(joint.gaps()[0].distance, 0.994, 1e-9),
              "the gap before the dado is 994 mm, got " +
                  std::to_string(joint.gaps()[0].distance));
        check(near(joint.gaps()[1].distance, 0.994, 1e-9),
              "the gap after the dado is 994 mm, got " +
                  std::to_string(joint.gaps()[1].distance));
        check(near(glm::distance(joint.gaps()[0].from, joint.gaps()[0].to), 0.994, 1e-9),
              "the drawn gap spans its own distance, got " +
                  std::to_string(glm::distance(joint.gaps()[0].from, joint.gaps()[0].to)));
    }

    joint.setPreset(wb::JointPreset::Groove);
    joint.hover(queryAt(camera, document, centre));
    check(joint.gaps().size() == 4,
          "a stopped groove reports all four gaps, got " +
              std::to_string(joint.gaps().size()));
    if (joint.gaps().size() == 4) {
        check(near(joint.gaps()[0].distance, 0.010, 1e-9) &&
                  near(joint.gaps()[1].distance, 0.010, 1e-9),
              "the groove stops 10 mm short of each end");
        check(near(joint.gaps()[2].distance, 0.497, 1e-9) &&
                  near(joint.gaps()[3].distance, 0.497, 1e-9),
              "and sits 497 mm from each long edge");
    }

    // With no face under the cursor there is no footprint and no gap to draw.
    joint.hover(queryAt(camera, document, wb::Vec3(3.0, 3.0, 0.0)));
    check(!joint.hasFace() && joint.gaps().empty(),
          "leaving the face clears the placement gaps");
}

/// The reference edge is the nearest face edge, which on a square face changes
/// with the cursor. Turning it picks the direction the joint runs instead of
/// following whichever edge happens to be closest.
void jointTurnsItsReferenceEdge()
{
    wb::Document document;
    Camera camera = testCamera();
    constexpr double kSide = 2.0;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kSide, 0.0, 0.0),
                            wb::Vec3(kSide, kSide, 0.0), wb::Vec3(0.0, kSide, 0.0)}),
          "the square face is drawn");
    const wb::Vec3 centre(kSide * 0.5, kSide * 0.5, 0.0);

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Groove);
    joint.hover(queryAt(camera, document, centre));
    check(joint.hasFace() && joint.previewLines().size() >= 8,
          "the groove is previewed on the square face");

    // The preview is a thin strip: its long axis is the direction the groove
    // runs, so the bounds say which way the reference edge points it.
    const auto spans = [](const wb::JointTool& tool) {
        double minX = 1e9;
        double maxX = -1e9;
        double minY = 1e9;
        double maxY = -1e9;
        for (const wb::Vec3& point : tool.previewLines()) {
            minX = std::min(minX, point.x);
            maxX = std::max(maxX, point.x);
            minY = std::min(minY, point.y);
            maxY = std::max(maxY, point.y);
        }
        return glm::dvec2(maxX - minX, maxY - minY);
    };
    const glm::dvec2 before = spans(joint);
    check(std::abs(before.x - before.y) > 0.5,
          "the groove starts long in one direction, got " + std::to_string(before.x) + " x " +
              std::to_string(before.y));
    const bool ranAlongX = before.x > before.y;

    joint.turnReference(1);
    const glm::dvec2 after = spans(joint);
    check((after.x > after.y) != ranAlongX && std::abs(after.x - after.y) > 0.5,
          "one turn runs the groove across the face, got " + std::to_string(after.x) + " x " +
              std::to_string(after.y));

    // The turned edge is held while the cursor moves on the same face.
    joint.hover(queryAt(camera, document, wb::Vec3(centre.x + 0.2, centre.y + 0.1, 0.0)));
    const glm::dvec2 moved = spans(joint);
    check((moved.x > moved.y) == (after.x > after.y),
          "the turned reference survives moving on the same face");

    // A second face starts from its own nearest edge, not the turned one.
    check(document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                            wb::Vec3(6.0, kSide, 0.0), wb::Vec3(4.0, kSide, 0.0)}),
          "a second square face is drawn");
    joint.hover(queryAt(camera, document, wb::Vec3(5.0, kSide * 0.5, 0.0)));
    const glm::dvec2 other = spans(joint);
    check(std::abs(other.x - other.y) > 0.5,
          "the second face previews a groove, got " + std::to_string(other.x) + " x " +
              std::to_string(other.y));
}

/// A board face that already carries a groove is still cuttable: a stopped
/// groove leaves the face with an opening, and the next groove goes beside it.
void twoGroovesOnOneBoardFace()
{
    wb::Document document;
    Camera camera = testCamera();
    constexpr double kSide = 2.0;
    constexpr double kThickness = 0.02;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kSide, 0.0, 0.0),
                            wb::Vec3(kSide, kSide, 0.0), wb::Vec3(0.0, kSide, 0.0)}),
          "the board face is drawn");
    check(document.extrudeFace(0, kThickness) >= 0, "the board is 20 mm thick");

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Groove);
    check(joint.previewDimensions(0.006, 0.006), "the groove takes a size");
    const wb::InferQuery first =
        queryAt(camera, document, wb::Vec3(kSide * 0.5, kSide * 0.5, kThickness));
    joint.hover(first);
    check(joint.hasFace(), "the first groove is aimed");
    check(joint.click(first), "the first groove is cut");

    int openings = 0;
    for (int face = 0; face < document.mesh().faceCount(); ++face)
        if (document.mesh().faceLoops(face).size() > 1) ++openings;
    check(openings > 0, "the cut left the board face with an opening");

    // Near the bottom edge, so the second groove runs beside the first rather
    // than across it: a groove that crossed the opening is refused.
    const wb::InferQuery second =
        queryAt(camera, document, wb::Vec3(kSide * 0.75, kSide * 0.15, kThickness));
    joint.hover(second);
    check(joint.hasFace(), "the second groove is aimed at the same board");
    check(!joint.previewLines().empty(), "a face with an opening still previews a groove");
    const int faces = document.mesh().faceCount();
    check(joint.click(second), "the second groove is cut");
    check(document.mesh().faceCount() > faces, "the second cut added geometry");
    std::string error;
    check(document.mesh().validate(&error), "the board stays valid: " + error);

    // Aimed across the board instead, the next groove would run through an
    // opening, and that is refused rather than cut through it.
    joint.hover(second);
    check(!joint.previewLines().empty(), "the groove aimed beside the opening previews");
    joint.turnReference(1);
    check(joint.previewLines().empty(),
          "a groove across an opening is refused instead of crossing it");
}

/// Each preset keeps the width and depth it was last given, so stepping through
/// [ ] and back does not throw a typed size away.
void jointRemembersEachPresetsDimensions()
{
    wb::Document document;
    wb::JointTool joint(document);

    joint.setPreset(wb::JointPreset::Groove);
    check(joint.previewDimensions(0.008, 0.004), "the groove takes typed dimensions");
    joint.setPreset(wb::JointPreset::Dado);
    check(near(joint.width(), wb::jointDefaultWidth(wb::JointPreset::Dado), 1e-12),
          "a preset starts at its own default the first time");
    check(joint.previewDimensions(0.02, 0.01), "the dado takes typed dimensions");

    joint.setPreset(wb::JointPreset::Groove);
    check(near(joint.width(), 0.008, 1e-12) && near(joint.depth(), 0.004, 1e-12),
          "the groove's typed size comes back");
    joint.setPreset(wb::JointPreset::Dado);
    check(near(joint.width(), 0.02, 1e-12) && near(joint.depth(), 0.01, 1e-12),
          "the dado's typed size comes back");

    joint.setPreset(wb::JointPreset::Groove);
    for (int step = 0; step < wb::kJointPresetCount; ++step) joint.cyclePreset(1);
    check(joint.preset() == wb::JointPreset::Groove, "five steps return to the groove");
    check(near(joint.width(), 0.008, 1e-12) && near(joint.depth(), 0.004, 1e-12),
          "cycling every preset keeps the groove's size");
}

/// The preview shows how deep the cut goes, not just its mouth on the face.
void jointPreviewShowsItsDepth()
{
    wb::Document document;
    Camera camera = testCamera();
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.2, 0.0, 0.0),
                            wb::Vec3(0.2, 0.1, 0.0), wb::Vec3(0.0, 0.1, 0.0)}),
          "the board face is drawn for the depth preview");

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Rabbet);
    joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.05, 0.0)));
    check(joint.hasFace(), "the rabbet is previewed on the board face");

    const std::size_t corners = joint.previewLines().size() / 2;
    check(corners == 4, "the rabbet's mouth has four corners, got " + std::to_string(corners));
    const std::vector<wb::Vec3>& depth = joint.depthPreviewLines();
    check(depth.size() == corners * 4,
          "a wall per corner and the floor, got " + std::to_string(depth.size()));

    // Each wall runs straight into the board by the joint's depth, and the
    // floor closes them all at that depth.
    bool walls = depth.size() == corners * 4;
    for (std::size_t i = 0; walls && i + 1 < corners * 2; i += 2) {
        const wb::Vec3 step = depth[i + 1] - depth[i];
        walls = near(step.x, 0.0, 1e-12) && near(step.y, 0.0, 1e-12) &&
                near(step.z, -joint.depth(), 1e-12);
    }
    check(walls, "each wall drops by the joint's depth into the board");
    bool floor = depth.size() == corners * 4;
    for (std::size_t i = corners * 2; floor && i < depth.size(); ++i)
        floor = near(depth[i].z, -joint.depth(), 1e-12);
    check(floor, "the floor outline is drawn at the joint's depth");

    // The same walls and floor as triangles for the translucent fill: two
    // triangles per wall plus the floor fan, all inside the cut's depth.
    const std::vector<wb::Vec3>& faces = joint.depthPreviewFaces();
    const std::size_t expected = (corners * 2 + (corners - 2)) * 3;
    check(faces.size() == expected,
          "the preview fills the walls and the floor, got " + std::to_string(faces.size()));
    bool inBoard = !faces.empty();
    for (const wb::Vec3& point : faces)
        inBoard = inBoard && point.z <= 1e-12 && point.z >= -joint.depth() - 1e-12;
    check(inBoard, "the preview fill stays inside the cut's depth");

    joint.hover(queryAt(camera, document, wb::Vec3(3.0, 3.0, 0.0)));
    check(joint.depthPreviewLines().empty(), "leaving the face clears the depth preview");
    check(joint.depthPreviewFaces().empty(), "leaving the face clears the depth fill");
}

/// A cut leaves the tool armed: the preset, its size and the turned direction
/// survive, so a run of joints is one hover and one click each.
void jointStaysArmedAfterACut()
{
    wb::Document document;
    Camera camera = testCamera();
    constexpr double kSide = 2.0;
    constexpr double kThickness = 0.02;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kSide, 0.0, 0.0),
                            wb::Vec3(kSide, kSide, 0.0), wb::Vec3(0.0, kSide, 0.0)}),
          "the square face is drawn");
    check(document.extrudeFace(0, kThickness) >= 0, "the board is 20 mm thick");
    const wb::Vec3 centre(kSide * 0.5, kSide * 0.5, kThickness);

    const auto runsAlongX = [](const wb::JointTool& tool) {
        double minX = 1e9;
        double maxX = -1e9;
        double minY = 1e9;
        double maxY = -1e9;
        for (const wb::Vec3& point : tool.previewLines()) {
            minX = std::min(minX, point.x);
            maxX = std::max(maxX, point.x);
            minY = std::min(minY, point.y);
            maxY = std::max(maxY, point.y);
        }
        return (maxX - minX) > (maxY - minY);
    };

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Rabbet);
    check(joint.previewDimensions(0.012, 0.008), "the rabbet takes a size");
    const wb::InferQuery first = queryAt(camera, document, centre);
    joint.hover(first);
    check(joint.hasFace(), "the first rabbet is aimed");
    joint.turnReference(1);
    const bool turnedAlongX = runsAlongX(joint);

    check(joint.click(first), "the first rabbet is cut");
    check(!joint.hasFace() && joint.previewLines().empty() && joint.gaps().empty(),
          "the cut clears the hovered face");
    check(joint.preset() == wb::JointPreset::Rabbet && near(joint.width(), 0.012, 1e-12) &&
              near(joint.depth(), 0.008, 1e-12),
          "the preset and its size survive the cut");

    // A second hover on the same board: no tool change, no preset change, and
    // the turned direction is still the one on screen even though the cut
    // rebuilt the face's loop.
    const wb::InferQuery second =
        queryAt(camera, document, wb::Vec3(centre.x + 0.2, centre.y + 0.2, kThickness));
    joint.hover(second);
    check(joint.hasFace(), "the second rabbet is aimed");
    check(!joint.previewLines().empty(), "the second rabbet previews");
    if (!joint.previewLines().empty())
        check(runsAlongX(joint) == turnedAlongX,
              "the turned direction survives the cut while the cursor stays on the face");

    // And the tool is armed for another cut without being re-selected: a new
    // board takes the click straight away, at the preset's size.
    check(document.addFace({wb::Vec3(4.0, 0.0, 0.0), wb::Vec3(6.0, 0.0, 0.0),
                            wb::Vec3(6.0, kSide, 0.0), wb::Vec3(4.0, kSide, 0.0)}),
          "a second board is drawn");
    int secondBoard = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 middle = document.mesh().faceCenter(face);
        if (std::abs(middle.x - 5.0) < 1e-9 && std::abs(middle.y - 1.0) < 1e-9 &&
            std::abs(middle.z) < 1e-9)
            secondBoard = face;
    }
    check(secondBoard >= 0 && document.extrudeFace(secondBoard, kThickness) >= 0,
          "the second board is 20 mm thick");
    const int faces = document.mesh().faceCount();
    const wb::InferQuery third = queryAt(camera, document, wb::Vec3(5.0, 1.0, kThickness));
    joint.hover(third);
    check(joint.hasFace(), "the second board is aimed without re-selecting the tool");
    check(joint.click(third), "another rabbet is cut straight away");
    check(document.mesh().faceCount() > faces, "the cut changed the model");
    std::string error;
    check(document.mesh().validate(&error), "the boards stay valid: " + error);
}

/// A joint butted against an existing pocket's wall widens that pocket instead
/// of being refused, which is the material a single wider joint would take.
void aRabbetBesideAnotherWidensThePocket()
{
    wb::Document document;
    Camera camera = testCamera();
    constexpr double kSide = 2.0;
    constexpr double kThickness = 0.02;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(kSide, 0.0, 0.0),
                            wb::Vec3(kSide, kSide, 0.0), wb::Vec3(0.0, kSide, 0.0)}),
          "the board face is drawn");
    check(document.extrudeFace(0, kThickness) >= 0, "the board is 20 mm thick");
    const double whole = volume(document);

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Rabbet);
    check(joint.previewDimensions(0.012, 0.008), "the rabbet takes a size");
    const wb::InferQuery first =
        queryAt(camera, document, wb::Vec3(kSide * 0.5, kSide * 0.5, kThickness));
    joint.hover(first);
    check(joint.click(first), "the first rabbet is cut");
    const double oneRabbet = 2.0 * 0.012 * 0.008;
    check(near(whole - volume(document), oneRabbet, 1e-9),
          "the first rabbet removes 12 x 8 mm along the 2 m edge, got " +
              std::to_string(whole - volume(document)));

    // The next one butts against the pocket's own wall, 12 mm further in.
    const double afterFirst = volume(document);
    const wb::InferQuery second = queryAt(camera, document, wb::Vec3(kSide * 0.5, 0.2, kThickness));
    joint.hover(second);
    check(!joint.previewLines().empty(), "the second rabbet previews beside the pocket");
    check(joint.click(second), "a rabbet butted against the pocket's wall is cut");
    check(near(afterFirst - volume(document), oneRabbet, 1e-9),
          "it takes the same 12 x 8 mm, got " + std::to_string(afterFirst - volume(document)));
    std::string error;
    check(document.mesh().validate(&error), "the widened board stays valid: " + error);
}

/// An L-shaped face's bounding span reaches past its missing corner, so a groove
/// placed from the bottom edge has to be limited by the arm it sits on.
void aGrooveOnAConcaveFaceStaysOnIt()
{
    wb::Document document;
    Camera camera = testCamera();
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(1.0, 0.0, 0.0),
                            wb::Vec3(1.0, 0.5, 0.0), wb::Vec3(0.5, 0.5, 0.0),
                            wb::Vec3(0.5, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the L-shaped face is drawn");

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Groove);
    joint.hover(queryAt(camera, document, wb::Vec3(0.75, 0.2, 0.0)));
    check(joint.hasFace(), "the bottom arm holds the first hover");
    // Lock the bottom edge, so the groove runs along it while the cursor is
    // elsewhere on the face.
    joint.turnReference(0);
    joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.95, 0.0)));

    check(!joint.previewLines().empty(), "a groove from the bottom edge still fits");
    bool onFace = true;
    for (const wb::Vec3& point : joint.previewLines())
        onFace = onFace && document.mesh().pointWithinFace(0, point);
    check(onFace, "the groove stays on the L's real boundary, not its bounding box");
    bool gapsOnFace = true;
    for (const wb::JointGap& gap : joint.gaps())
        gapsOnFace = gapsOnFace && document.mesh().pointWithinFace(0, gap.from) &&
                     document.mesh().pointWithinFace(0, gap.to);
    check(gapsOnFace, "its placement readouts stay on the face");
}

/// An L-shaped side face: a through dado in the long arm has to stop at that
/// arm's own far side instead of spanning the concave face's bounding box and
/// leaving the board, which is what made the tool refuse the cut.
void jointCutsADadoOnAnLShapedBoard()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.04, 0.0, 0.0),
                            wb::Vec3(0.04, 0.04, 0.0), wb::Vec3(0.0, 0.04, 0.0)}),
          "the L board's base is drawn");
    check(document.extrudeFace(0, 0.5) >= 0, "the 500 mm bar is built");
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.0, 0.04, 0.0),
                            wb::Vec3(0.0, 0.04, 0.04), wb::Vec3(0.0, 0.0, 0.04)}),
          "the 40 x 40 foot is drawn on the side");
    int foot = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 centre = document.mesh().faceCenter(face);
        if (std::abs(centre.x) < 1e-9 && std::abs(centre.z - 0.02) < 1e-9) foot = face;
    }
    check(foot >= 0 && document.extrudeFace(foot, 0.04) >= 0, "the foot is pushed out");
    checkValid(document, "after building the L");

    // The long side face is concave now; find it by its six corners.
    int lFace = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        if (document.mesh().faceLoop(face).size() == 6 &&
            document.mesh().faceNormal(face).y < -0.99)
            lFace = face;
    }
    check(lFace >= 0, "the L-shaped side face is found");

    Camera camera = testCamera();
    camera.setTarget(wb::Vec3(0.0, 0.0, 0.18));
    camera.setDistance(0.8);

    wb::JointTool joint(document);
    joint.setPreset(wb::JointPreset::Dado);
    const wb::InferQuery middle = queryAt(camera, document, wb::Vec3(0.02, 0.0, 0.25), 10.0);
    joint.hover(middle);
    check(joint.hasFace() && joint.face() == lFace, "the middle of the L face is picked");
    check(!joint.previewLines().empty(),
          "the dado previews in the long arm instead of crossing the notch");

    // A placement readout measures to a real edge. The concave face's bounding
    // span reaches past the missing corner, so measuring to it would put a gap
    // out in empty space where the dado is flush with the arm's far side.
    for (const wb::JointGap& gap : joint.gaps()) {
        check(document.mesh().pointWithinFace(lFace, gap.from) &&
                  document.mesh().pointWithinFace(lFace, gap.to),
              "the dado's placement gap stays on the face, got " +
                  std::to_string(gap.distance));
    }

    const double before = volume(document);
    check(joint.click(middle), "the dado cuts the L-shaped board");
    std::string error;
    check(document.mesh().validate(&error), "the L stays valid after the dado: " + error);
    check(near(before - volume(document), 0.04 * 0.012 * 0.008, 1e-9),
          "the dado removes a 40 x 12 x 8 mm channel, got " +
              std::to_string(before - volume(document)));
}

/// A footprint drawn flush with a board's edge is not a closed recess: the cut
/// opens out of the board. These are the three joints the kernel now cuts from
/// an ordinary drawn face and an inward push, checked by the volume removed.
void jointCutsOpenThroughTheEdge()
{
    // 200 x 100 x 20 mm board, top face at z = 20 mm.
    const auto makeBoard = [](wb::Document& document) {
        check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.2, 0.0, 0.0),
                                wb::Vec3(0.2, 0.1, 0.0), wb::Vec3(0.0, 0.1, 0.0)}),
              "the board plate is built");
        check(document.extrudeFace(0, 0.02) >= 0, "the board is extruded to 20 mm");
    };
    const auto faceWithLoop = [](const wb::Document& document,
                                 const std::vector<wb::Vec3>& polygon) {
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            const std::vector<int> loop = document.mesh().faceLoop(face);
            if (loop.size() != polygon.size()) continue;
            bool all = true;
            for (const wb::Vec3& point : polygon) {
                bool found = false;
                for (int vertex : loop)
                    if (glm::distance(document.mesh().vertices()[vertex].position, point) < 1e-9)
                        found = true;
                if (!found) all = false;
            }
            if (all) return face;
        }
        return -1;
    };

    {
        // Through dado: the footprint's ends lie on the top face's long edges,
        // so the channel opens out of both sides of the board.
        wb::Document document;
        makeBoard(document);
        const double before = volume(document);
        const std::vector<wb::Vec3> footprint = {
            wb::Vec3(0.05, 0.0, 0.02), wb::Vec3(0.15, 0.0, 0.02),
            wb::Vec3(0.15, 0.1, 0.02), wb::Vec3(0.05, 0.1, 0.02)};
        check(document.addFace(footprint), "the dado footprint is drawn on the board");
        const int cut = faceWithLoop(document, footprint);
        check(cut >= 0, "the dado footprint is a face");
        check(cut >= 0 && document.extrudeFace(cut, -0.008) >= 0,
              "the dado is pushed through the board");
        check(near(before - volume(document), 0.1 * 0.1 * 0.008, 1e-9),
              "the dado removes a 100 x 100 x 8 mm channel, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after cutting a through dado");
    }

    {
        // Rabbet: the footprint shares one long edge with the board, so the cut
        // opens along that side and the other three walls stand.
        wb::Document document;
        makeBoard(document);
        const double before = volume(document);
        const std::vector<wb::Vec3> footprint = {
            wb::Vec3(0.0, 0.0, 0.02), wb::Vec3(0.2, 0.0, 0.02),
            wb::Vec3(0.2, 0.012, 0.02), wb::Vec3(0.0, 0.012, 0.02)};
        check(document.addFace(footprint), "the rabbet footprint is drawn on the board");
        const int cut = faceWithLoop(document, footprint);
        check(cut >= 0, "the rabbet footprint is a face");
        check(cut >= 0 && document.extrudeFace(cut, -0.008) >= 0,
              "the rabbet is pushed into the board's edge");
        check(near(before - volume(document), 0.2 * 0.012 * 0.008, 1e-9),
              "the rabbet removes a 200 x 12 x 8 mm rebate, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after cutting a rabbet");
    }

    {
        // Half-lap notch: a footprint on the end face, open at the end and
        // through the thickness. The push runs past the face's bottom edge.
        wb::Document document;
        makeBoard(document);
        const double before = volume(document);
        const std::vector<wb::Vec3> footprint = {
            wb::Vec3(0.2, 0.0, 0.0), wb::Vec3(0.2, 0.1, 0.0),
            wb::Vec3(0.2, 0.1, 0.012), wb::Vec3(0.2, 0.0, 0.012)};
        check(document.addFace(footprint), "the lap footprint is drawn on the end");
        const int cut = faceWithLoop(document, footprint);
        check(cut >= 0, "the lap footprint is a face");
        check(cut >= 0 && document.extrudeFace(cut, -0.03) >= 0,
              "the half-lap is pushed in from the end");
        check(near(before - volume(document), 0.1 * 0.012 * 0.03, 1e-9),
              "the half lap removes a 100 x 12 x 30 mm notch, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after cutting a half-lap notch");
    }

    {
        // Dovetail socket: a trapezoid on the end face, narrow at the mouth
        // (12 mm) and flared toward the far side (16 mm), pushed 30 mm in.
        wb::Document document;
        makeBoard(document);
        const double before = volume(document);
        const std::vector<wb::Vec3> footprint = {
            wb::Vec3(0.2, 0.044, 0.0), wb::Vec3(0.2, 0.056, 0.0),
            wb::Vec3(0.2, 0.058, 0.02), wb::Vec3(0.2, 0.042, 0.02)};
        check(document.addFace(footprint), "the dovetail footprint is drawn on the end");
        const int cut = faceWithLoop(document, footprint);
        check(cut >= 0, "the dovetail footprint is a face");
        check(cut >= 0 && document.extrudeFace(cut, -0.03) >= 0,
              "the dovetail socket is pushed in");
        check(near(before - volume(document), 0.014 * 0.02 * 0.03, 1e-9),
              "the dovetail removes its 12-16 mm trapezoid 30 mm deep, got " +
                  std::to_string(before - volume(document)));
        checkValid(document, "after cutting a dovetail socket");
    }
}

/// A 40 x 40 x 1000 mm board with a 40 x 40 mm square split off one side and
/// pushed out by 40 mm with Ctrl: a volume standing on the board, built on its
/// own rim. A through dado on any of the new volume's side faces has to cut
/// inside that volume instead of running into the rim, which used to make the
/// footprint fail to split and the tool report that the faces could not be
/// joined. The same joint without Ctrl is covered by
/// jointCutsADadoOnAnLShapedBoard.
void jointCutsADadoOnACtrlExtrudedFoot()
{
    const auto build = [](wb::Document& document) {
        check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.04, 0.0, 0.0),
                                wb::Vec3(0.04, 0.04, 0.0), wb::Vec3(0.0, 0.04, 0.0)}),
              "the Ctrl foot's board base is drawn");
        check(document.extrudeFace(0, 1.0) >= 0, "the 1 m board is built");
        check(document.addEdge({0.0, 0.0, 0.04}, {0.04, 0.0, 0.04}),
              "the front face is split into a 40 x 40 square");
        int lower = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            const wb::Vec3 n = document.mesh().faceNormal(face);
            if (n.y < -0.99 && document.mesh().faceCenter(face).z < 0.04) lower = face;
        }
        check(lower >= 0, "the 40 x 40 square is found");
        check(document.extrudeFace(lower, 0.04, true) >= 0,
              "Ctrl stands the 40 x 40 x 40 foot on the board");
    };

    wb::Document reference;
    build(reference);
    checkValid(reference, "after the Ctrl-extruded L");
    check(reference.mesh().faceCount() == 12,
          "the detached foot brings the board to twelve faces, got " +
              std::to_string(reference.mesh().faceCount()));

    // The foot's four side faces. Its outer cap already worked; these are the
    // faces a joint on the new section lands on.
    int examined = 0;
    for (int candidate = 0; candidate < reference.mesh().faceCount(); ++candidate) {
        const wb::Vec3 normal = reference.mesh().faceNormal(candidate);
        const wb::Vec3 centre = reference.mesh().faceCenter(candidate);
        if (centre.y > -0.005) continue;  // the board, and the foot's base rim
        if (std::abs(normal.y) > 0.01) continue;  // the outer cap
        ++examined;

        wb::Document document;
        build(document);
        int face = -1;
        for (int f = 0; f < document.mesh().faceCount(); ++f) {
            if (glm::distance(document.mesh().faceCenter(f), centre) < 1e-9 &&
                glm::distance(document.mesh().faceNormal(f), normal) < 1e-9)
                face = f;
        }
        check(face >= 0, "the foot's side face is found after a rebuild");

        Camera camera = testCamera();
        camera.setTarget(centre);
        camera.setDistance(0.3);
        // Look at the face from its own side, so picking is not edge-on.
        const double yaw = std::atan2(normal.y, normal.x);
        const double pitch =
            std::clamp(std::asin(std::clamp(normal.z, -1.0, 1.0)), -1.45, 1.45);
        camera.orbit((-0.7853981633974483 - yaw) /
                         camera.orbitDegreesPerPixel() * Camera::kDegreesPerRadian,
                     (pitch - 0.5235987755982988) /
                         camera.orbitDegreesPerPixel() * Camera::kDegreesPerRadian);

        const wb::InferQuery query = queryAt(camera, document, centre, 10.0);
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Dado);
        joint.hover(query);
        check(joint.hasFace() && joint.face() == face, "the foot's side face is picked");
        check(joint.previewLines().size() == 8, "the dado previews on the foot");

        const double before = volume(document);
        const bool cut = joint.click(query);
        check(cut, "the dado cuts the Ctrl-extruded foot");
        checkValid(document, "after a dado on the Ctrl-extruded foot");
        if (cut) {
            check(near(before - volume(document), 0.04 * 0.012 * 0.008, 1e-9),
                  "the dado removes 40 x 12 x 8 mm, got " +
                      std::to_string(before - volume(document)));
        }
    }
    check(examined == 4, "all four side faces of the foot were cut");
}

/// The rest of the joint presets on a Ctrl-extruded volume. A rabbet and a half
/// lap span the whole reference edge, a dado hovered near the unwelded rim is
/// clamped against it, and a second Ctrl volume stacks on the first. Each cut
/// has to open out at that rim and still leave a valid mesh. A joint that
/// covers the whole face has no wall left to stand on and is refused.
void jointsOnACtrlExtrudedFootOpenAtTheRim()
{
    const auto build = [](wb::Document& document) {
        check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(0.04, 0.0, 0.0),
                                wb::Vec3(0.04, 0.04, 0.0), wb::Vec3(0.0, 0.04, 0.0)}),
              "the open-foot board base is drawn");
        check(document.extrudeFace(0, 1.0) >= 0, "the open-foot board is built");
        check(document.addEdge({0.0, 0.0, 0.04}, {0.04, 0.0, 0.04}),
              "the open foot's square is split off");
        int lower = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).y < -0.99 &&
                document.mesh().faceCenter(face).z < 0.04)
                lower = face;
        }
        check(lower >= 0, "the open foot's square is found");
        check(document.extrudeFace(lower, 0.04, true) >= 0,
              "Ctrl stands the open foot on the board");
    };
    const auto buildDouble = [&build](wb::Document& document) {
        build(document);
        int cap = -1;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (document.mesh().faceNormal(face).y < -0.99 &&
                document.mesh().faceCenter(face).y < -0.03)
                cap = face;
        }
        check(cap >= 0, "the first foot's outer cap is found");
        check(document.extrudeFace(cap, 0.04, true) >= 0,
              "Ctrl stacks a second volume on the first");
    };
    const auto faceMatching = [](const wb::Document& document, const wb::Vec3& centre,
                                 const wb::Vec3& normal) {
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            if (glm::distance(document.mesh().faceCenter(face), centre) < 1e-9 &&
                glm::distance(document.mesh().faceNormal(face), normal) < 1e-9)
                return face;
        }
        return -1;
    };
    const auto cameraFor = [](const wb::Vec3& centre, const wb::Vec3& normal) {
        Camera camera = testCamera();
        camera.setTarget(centre);
        camera.setDistance(0.3);
        const double yaw = std::atan2(normal.y, normal.x);
        const double pitch =
            std::clamp(std::asin(std::clamp(normal.z, -1.0, 1.0)), -1.45, 1.45);
        camera.orbit((-0.7853981633974483 - yaw) / camera.orbitDegreesPerPixel() *
                         Camera::kDegreesPerRadian,
                     (pitch - 0.5235987755982988) / camera.orbitDegreesPerPixel() *
                         Camera::kDegreesPerRadian);
        return camera;
    };
    const auto attempt = [&](const std::string& what, bool stacked, const wb::Vec3& centre,
                             const wb::Vec3& normal, const wb::Vec3& cursor,
                             wb::JointPreset preset, double width, double depth,
                             bool expectCut, double removed) {
        wb::Document document;
        if (stacked) buildDouble(document); else build(document);
        const int face = faceMatching(document, centre, normal);
        check(face >= 0, what + ": the face is found");
        const Camera camera = cameraFor(centre, normal);
        wb::JointTool joint(document);
        joint.setPreset(preset);
        if (width > 0.0) joint.previewDimensions(width, depth);
        const wb::InferQuery query = queryAt(camera, document, cursor, 10.0);
        joint.hover(query);
        check(joint.hasFace() && joint.face() == face, what + ": the face is picked");
        check(joint.previewLines().size() == 8, what + ": the footprint previews");

        const double before = volume(document);
        const bool cut = joint.click(query);
        check(cut == expectCut,
              what + (expectCut ? ": the joint is cut" : ": the joint is refused"));
        std::string error;
        check(document.mesh().validate(&error), what + ": the mesh stays valid: " + error);
        if (!expectCut) {
            check(near(volume(document), before, 1e-12), what + ": the model is unchanged");
        } else if (removed >= 0.0) {
            // A volume standing on another face keeps its base open, so its
            // signed volume is not the volume it encloses; the stacked cases
            // check the cut and the mesh instead.
            check(near(before - volume(document), removed, 1e-9),
                  what + ": removes the expected volume, got " +
                      std::to_string(before - volume(document)));
        }
    };

    wb::Document single;
    build(single);
    wb::Vec3 centre(0.0);
    wb::Vec3 normal(0.0);
    bool haveWall = false;
    for (int face = 0; face < single.mesh().faceCount() && !haveWall; ++face) {
        const wb::Vec3 c = single.mesh().faceCenter(face);
        const wb::Vec3 n = single.mesh().faceNormal(face);
        if (c.y < -0.005 && std::abs(n.y) < 0.01) {
            centre = c;
            normal = n;
            haveWall = true;
        }
    }
    check(haveWall, "a wall of the Ctrl foot is found");

    attempt("Rabbet on a detached wall", false, centre, normal, centre,
            wb::JointPreset::Rabbet, -1.0, -1.0, true, 0.04 * 0.012 * 0.012);
    attempt("Half lap on a detached wall", false, centre, normal, centre,
            wb::JointPreset::HalfLap, -1.0, -1.0, true, 0.04 * 0.020 * 0.025);

    wb::Vec3 nearRim = centre;
    nearRim.y = -0.002;
    attempt("Dado hovered near the detached rim", false, centre, normal, nearRim,
            wb::JointPreset::Dado, -1.0, -1.0, true, 0.04 * 0.012 * 0.008);

    attempt("Full-width dado on a detached wall", false, centre, normal, centre,
            wb::JointPreset::Dado, 0.04, 0.008, false, 0.0);
    attempt("Full-width rabbet on a detached wall", false, centre, normal, centre,
            wb::JointPreset::Rabbet, 0.04, 0.012, false, 0.0);

    wb::Document twice;
    buildDouble(twice);
    wb::Vec3 upperCentre(0.0);
    wb::Vec3 upperNormal(0.0);
    bool haveUpperWall = false;
    for (int face = 0; face < twice.mesh().faceCount() && !haveUpperWall; ++face) {
        const wb::Vec3 c = twice.mesh().faceCenter(face);
        const wb::Vec3 n = twice.mesh().faceNormal(face);
        if (c.y < -0.045 && std::abs(n.y) < 0.01) {
            upperCentre = c;
            upperNormal = n;
            haveUpperWall = true;
        }
    }
    check(haveUpperWall, "a wall of the stacked volume is found");
    attempt("Dado on the stacked volume", true, upperCentre, upperNormal, upperCentre,
            wb::JointPreset::Dado, -1.0, -1.0, true, -1.0);

    wb::Vec3 upperNearRim = upperCentre;
    upperNearRim.y = -0.042;
    attempt("Dado near the stacked volume's rim", true, upperCentre, upperNormal,
            upperNearRim, wb::JointPreset::Dado, -1.0, -1.0, true, -1.0);
}

/// A per-face grain override wins over the group's axis only on its own face,
/// is one undo step, and is copied with the face when the selection is copied.
void faceGrainOverrideWinsOverCollectionGrain()
{
    wb::Document document;
    check(document.addFace({wb::Vec3(0.0, 0.0, 0.0), wb::Vec3(2.0, 0.0, 0.0),
                            wb::Vec3(2.0, 1.0, 0.0), wb::Vec3(0.0, 1.0, 0.0)}),
          "the board face is drawn");
    check(document.extrudeFace(0, 1.0) >= 0, "the board is built");
    const int board = document.createGroup({0, 1, 2, 3, 4, 5}, "Board");
    check(board >= 0 && document.setGroupGrain(board, wb::Vec3(0.0, 1.0, 0.0)),
          "the board's grain runs along Y");
    document.clearHistory();

    check(document.setFaceGrain(0, wb::Vec3(2.0, 0.0, 0.0)),
          "face 0 takes an X override");
    check(!document.setFaceGrain(0, wb::Vec3(2.0, 0.0, 0.0)),
          "the same face override is refused");
    check(document.faceGrainOverride(0).x > 0.99 &&
              glm::length(document.faceGrainOverride(1)) < 1e-9,
          "only face 0 carries the override");
    check(document.grainForFace(0).y > 0.99,
          "the group's own direction stays available for readback");
    std::vector<wb::Vec3> axes = document.faceGrainAxes();
    check(axes.size() == 6 && axes[0].x > 0.99 && axes[1].y > 0.99,
          "the override reaches face 0 while face 1 keeps the group axis");

    check(document.undo() && glm::length(document.faceGrainOverride(0)) < 1e-9,
          "undo clears the face override");
    check(document.redo() && document.faceGrainOverride(0).x > 0.99,
          "redo puts the face override back");

    check(document.copyFaces({0}, wb::Vec3(3.0, 0.0, 0.0)),
          "the overridden face is copied");
    const int copiedFace = document.selection().faces.empty() ? -1 : document.selection().faces.front();
    check(copiedFace >= 0 && document.faceGrainOverride(copiedFace).x > 0.99,
          "the copied face keeps its grain override");
    check(document.undo() && document.faceGrainOverride(0).x > 0.99,
          "undoing the copy leaves the original override");

    check(document.setFaceGrains({0, 1}, wb::Vec3(0.0, 0.0, 1.0)),
          "two faces take a Z override as one step");
    axes = document.faceGrainAxes();
    check(axes[0].z > 0.99 && axes[1].z > 0.99 && axes[2].y > 0.99,
          "the two overridden faces follow Z and the rest follow the group");
    check(document.setFaceGrain(0, wb::Vec3(0.0)),
          "clearing one override is accepted");
    axes = document.faceGrainAxes();
    check(axes[0].y > 0.99 && axes[1].z > 0.99,
          "the cleared face returns to the group's direction");
    check(document.undo() && document.faceGrainOverride(0).z > 0.99,
          "undoing the clear restores the face's override");
}

/// Router tool: hover shows the profile, changing bit/depth or swapping the
/// reference face updates it without touching the model, and one click cuts the
/// profile as one undoable command.
/// Mortising: a stopped rectangular pocket, four cutter widths along the face
/// and one across it, cut where the pointer is.
void mortiseJointCutsAPocket()
{
    Camera camera = testCamera();
    wb::Document document;
    check(document.addFace({{0.0, 0.0, 0.0}, {0.2, 0.0, 0.0}, {0.2, 0.1, 0.0}, {0.0, 0.1, 0.0}}),
          "the mortise board is drawn");
    check(document.extrudeFace(0, 0.05) >= 0, "the mortise board is 50 mm thick");
    const double before = volume(document);

    wb::JointTool tool(document);
    tool.setPreset(wb::JointPreset::Mortise);
    check(near(tool.width(), 0.012) && near(tool.depth(), 0.025),
          "the mortise preset is a 12 mm cutter 25 mm deep");
    const wb::Vec3 point(0.1, 0.05, 0.05);
    tool.hover(queryAt(camera, document, point));
    check(!tool.previewLines().empty(), "the mortise previews on the face");
    check(tool.click(queryAt(camera, document, point)), "the mortise cuts");
    checkValid(document, "after the mortise");
    const double removed = before - volume(document);
    check(removed > 1e-6 && removed <= 4.0 * 0.012 * 0.012 * 0.025 + 1e-9,
          "the mortise removes a pocket within four cutter widths by one, got " +
              std::to_string(removed));
}

/// Tenon: the face is cut back by the tenon length around a centered tongue.
void tenonJointLeavesACenteredTongue()
{
    Camera camera = testCamera();
    wb::Document document;
    check(document.addFace({{0.0, 0.0, 0.0}, {0.2, 0.0, 0.0}, {0.2, 0.1, 0.0}, {0.0, 0.1, 0.0}}),
          "the tenon board is drawn");
    check(document.extrudeFace(0, 0.05) >= 0, "the tenon board is 50 mm thick");
    const double before = volume(document);

    wb::JointTool tool(document);
    tool.setPreset(wb::JointPreset::Tenon);
    check(near(tool.width(), 0.012) && near(tool.depth(), 0.025),
          "the tenon preset is 12 mm wide and 25 mm long");
    const wb::Vec3 point(0.1, 0.05, 0.05);
    tool.hover(queryAt(camera, document, point));
    check(!tool.previewLines().empty(), "the tenon previews on the face");
    check(tool.click(queryAt(camera, document, point)), "the tenon cuts");
    checkValid(document, "after the tenon");
    const double expected = (0.2 * 0.1 - 4.0 * 0.012 * 0.012) * 0.025;
    check(near(before - volume(document), expected, 1e-9),
          "the tenon leaves a 48 by 12 mm tongue 25 mm long, got " +
              std::to_string(before - volume(document)));
    check(document.undo(), "the tenon is one undo step");
    check(near(volume(document), before, 1e-9), "undo restores the tenon board");
}

/// Repeated box joints and dovetails: one cut makes every socket as a single
/// undo step, changing the count recomputes the preview, too many tails refuse
/// cleanly, and a mating board takes the complementary pattern.
void jointPatternsCutAndMate()
{
    const auto makeBoard = [](wb::Document& document, double y) {
        check(document.addFaceAndExtrude(
                  {{0.0, y, 0.0}, {0.2, y, 0.0}, {0.2, y + 0.1, 0.0}, {0.0, y + 0.1, 0.0}}, 0.02),
              "the pattern board is 20 mm thick");
    };
    Camera camera = testCamera();

    {
        // One board: box-joint fingers fit evenly across the 200 mm face.
        wb::Document document;
        makeBoard(document, 0.0);
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::BoxJoint);
        check(joint.patternMode(), "the tool enters box-joint mode");
        check(joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true),
              "fit-evenly box-joint settings are taken");
        const wb::Vec3 point(0.1, 0.01, 0.02);
        joint.hover(queryAt(camera, document, point));
        check(joint.patternPolygons().size() == 4, "fit-evenly box joints cut four fingers");

        double minX = 1e9, maxX = -1e9, minY = 1e9, maxY = -1e9;
        for (const std::vector<wb::Vec3>& polygon : joint.patternPolygons()) {
            for (const wb::Vec3& corner : polygon) {
                minX = std::min(minX, corner.x);
                maxX = std::max(maxX, corner.x);
                minY = std::min(minY, corner.y);
                maxY = std::max(maxY, corner.y);
            }
        }
        check(minX >= -1e-9 && maxX <= 0.2 + 1e-9 && minY >= -1e-9 && maxY <= 0.1 + 1e-9,
              "every finger stays inside the board end face");

        check(joint.previewPattern(5, 0.02, 0.02, 10.0, 0.012, true),
              "changing the count is accepted");
        joint.hover(queryAt(camera, document, point));
        check(joint.patternPolygons().size() == 5, "changing the count recomputes the sockets");

        check(joint.previewPattern(10, 0.02, 0.02, 10.0, 0.012, false),
              "a custom-width pattern can be previewed");
        joint.hover(queryAt(camera, document, point));
        check(joint.patternPolygons().empty(), "too many fingers are refused before cutting");
        const std::string refusal = joint.prompt(wb::Unit::Millimeter).text;
        check(refusal.find("refused") != std::string::npos,
              "the status line explains the pattern refusal, got: " + refusal);

        check(joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true),
              "a fitting count is restored");
        joint.hover(queryAt(camera, document, point));
        const double before = volume(document);
        const auto revision = document.revision();
        check(joint.click(queryAt(camera, document, point)), "the box-joint pattern is cut");
        check(document.revision() == revision + 1,
              "every finger on the board is cut as one undo step");
        checkValid(document, "after a box-joint pattern");
        // Four equal fingers cover half the 200 x 100 mm face: 10000 mm2 * 12 mm.
        check(near(before - volume(document), 0.01 * 0.012, 1e-6),
              "the box-joint fingers remove the expected volume");
        check(joint.hasPrimaryCut(), "the tool remembers the primary pattern");
        check(document.undo() && document.mesh().faceCount() == 6,
              "one undo removes every finger on the board");
        check(near(volume(document), before, 1e-9), "undo restores the box board's volume");
        check(document.redo(), "redo restores the pattern");
        checkValid(document, "after redoing the box-joint pattern");

        // Switching back to a single joint restores its remembered dimensions.
        joint.setPreset(wb::JointPreset::Rabbet);
        joint.previewDimensions(0.015, 0.010);
        joint.setFamily(wb::JointFamily::BoxJoint);
        joint.setFamily(wb::JointFamily::Single);
        check(near(joint.width(), 0.015) && near(joint.depth(), 0.010),
              "single-cut dimensions are preserved across family switches");
    }

    {
        // Two boards: the second takes the complement of the first's box joint.
        wb::Document document;
        makeBoard(document, 0.0);
        makeBoard(document, 0.2);
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::BoxJoint);
        joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true);
        joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02)));
        const double totalBefore = volume(document);
        check(joint.click(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02))),
              "the first board is cut with a box joint");
        const double afterPrimary = volume(document);
        check(joint.hasPrimaryCut(), "the primary board is recorded");
        check(joint.mateAvailable(), "Mate cut unlocks after a primary pattern cut");
        check(!joint.mateMode(), "Mate cut waits for the user to arm it");
        joint.setMateMode(true);
        check(joint.mateMode(), "mate mode can be armed");

        // A mating face with the same width and height takes the complement.
        joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.21, 0.02)));
        check(joint.patternPolygons().size() == 4,
              "the mating board gets the four complementary sockets");
        check(joint.click(queryAt(camera, document, wb::Vec3(0.1, 0.21, 0.02))),
              "the mating board is cut");
        check(joint.mateMode(), "Mate cut stays on after the matching half is cut");
        checkValid(document, "after cutting both halves of a box joint");
        check(near(afterPrimary - volume(document), 0.01 * 0.012, 1e-6),
              "the mating board removes the matching volume");
        check(near(totalBefore - volume(document), 2.0 * 0.01 * 0.012, 1e-6),
              "the pair removes complementary material");
        check(document.undo(), "the mating cut undoes");
        check(near(volume(document), afterPrimary, 1e-9),
              "undo restores only the second board, leaving the first cut intact");
        check(document.undo() && near(volume(document), totalBefore, 1e-9),
              "the primary pattern undoes as one step too");
    }

    {
        // Mate mode follows the family of the remembered primary cut and is
        // forgotten when that cut is undone or the document is reloaded.
        wb::Document document;
        makeBoard(document, 0.0);
        makeBoard(document, 0.2);
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::BoxJoint);
        joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true);
        joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02)));
        check(joint.click(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02))),
              "a box-joint primary is cut");
        check(joint.mateAvailable(), "a primary pattern cut arms mate mode");
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(!joint.mateAvailable(), "another family waits for its own primary cut");
        joint.setMateMode(true);
        check(!joint.mateMode(), "mate mode is refused without a primary in that family");
        joint.setFamily(wb::JointFamily::BoxJoint);
        check(joint.mateAvailable(), "switching back restores the remembered primary");
        joint.setMateMode(true);
        check(joint.mateMode(), "mate mode arms again for its own family");
        joint.forgetPrimaryCut();
        check(!joint.hasPrimaryCut() && !joint.mateAvailable() && !joint.mateMode(),
              "forgetting the primary cut disarms mate mode");
        joint.setMateMode(true);
        check(!joint.mateMode(), "mate mode stays off once the primary is forgotten");
    }

    {
        // Mate mode finds the nearest matching parallel face even when the
        // pointer is on another face of the mating board, keeping the primary
        // cut's orientation.
        wb::Document document;
        makeBoard(document, 0.0);
        makeBoard(document, 0.2);
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::BoxJoint);
        joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true);
        joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02)));
        const double totalBefore = volume(document);
        check(joint.click(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02))),
              "the first board is cut before auto-finding a mate");
        const double afterPrimary = volume(document);
        joint.setMateMode(true);
        // Hover the front side face of the second board, not its top face.
        const wb::Vec3 sidePoint(0.1, 0.2, 0.01);
        joint.hover(queryAt(camera, document, sidePoint));
        check(joint.patternPolygons().size() == 4,
              "mate mode finds the matching top face from a side hover");
        check(joint.patternFace() >= 0 &&
                  std::abs(document.mesh().faceCenter(joint.patternFace()).z - 0.02) < 1e-6,
              "the found mate face is the top face, not the bottom one");
        check(joint.click(queryAt(camera, document, sidePoint)),
              "clicking the side of the second board cuts the found mate face");
        checkValid(document, "after auto-finding and cutting the mate pattern");
        check(near(afterPrimary - volume(document), 0.01 * 0.012, 1e-6),
              "the auto-found mate removes the complementary volume");
        check(near(totalBefore - volume(document), 2.0 * 0.01 * 0.012, 1e-6),
              "both halves of the auto-found pattern are present");
        check(document.undo() && near(volume(document), afterPrimary, 1e-9),
              "undo removes the auto-found mate cut in one step");
    }

    {
        // A corner mate: the second board's end face is perpendicular to the
        // first's and shares only the pattern's width axis. Mate mode finds it
        // and lays the complement in that face's own frame.
        wb::Document document;
        makeBoard(document, 0.0);
        // A perpendicular 20 x 100 x 300 mm board standing along Z, its top
        // end face at z = 0.3 spanning x = 0.4..0.42 and y = 0..0.1.
        check(document.addFaceAndExtrude(
                  {{0.4, 0.0, 0.0}, {0.42, 0.0, 0.0}, {0.42, 0.1, 0.0}, {0.4, 0.1, 0.0}}, 0.3),
              "the perpendicular corner board is built");
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::BoxJoint);
        joint.previewPattern(4, 0.02, 0.02, 10.0, 0.02, true);
        const wb::Vec3 primaryPoint(0.2, 0.05, 0.001);
        joint.hover(queryAt(camera, document, primaryPoint));
        check(joint.patternPolygons().size() == 4,
              "the primary end face takes four box-joint sockets");
        const double totalBefore = volume(document);
        check(joint.click(queryAt(camera, document, primaryPoint)),
              "the primary end face is cut");
        const double afterPrimary = volume(document);
        check(joint.hasPrimaryCut(), "the primary corner cut is remembered");
        joint.setMateMode(true);
        const wb::Vec3 matePoint(0.41, 0.05, 0.3);
        joint.hover(queryAt(camera, document, matePoint));
        check(joint.patternPolygons().size() == 4,
              "mate mode finds the perpendicular end face");
        check(joint.patternFace() >= 0 &&
                  std::abs(document.mesh().faceCenter(joint.patternFace()).z - 0.3) < 1e-6,
              "the mate face is the perpendicular board's top end");
        check(joint.click(queryAt(camera, document, matePoint)),
              "the perpendicular end face takes the complementary cut");
        checkValid(document, "after a perpendicular box-joint mate");
        check(near(afterPrimary - volume(document), 0.02 * 0.001, 1e-6),
              "the perpendicular mate removes the matching volume");
        check(near(totalBefore - volume(document), 2.0 * 0.02 * 0.001, 1e-6),
              "both halves of the corner pattern remove equal material");
        check(document.undo() && near(volume(document), afterPrimary, 1e-9),
              "the perpendicular mate undoes in one step");
    }

    {
        // A corner dovetail: the primary end face takes the tail sockets, and the
        // perpendicular board takes the complement as a through cut on its broad
        // face, in the band from its end edge.
        wb::Document document;
        makeBoard(document, 0.0);
        check(document.addFaceAndExtrude(
                  {{0.4, 0.0, 0.0}, {0.42, 0.0, 0.0}, {0.42, 0.1, 0.0}, {0.4, 0.1, 0.0}}, 0.3),
              "the perpendicular dovetail board is built");
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        joint.previewPattern(3, 0.02, 0.02, 10.0, 0.02, true);
        const wb::Vec3 primaryPoint(0.2, 0.05, 0.001);
        joint.hover(queryAt(camera, document, primaryPoint));
        check(joint.patternPolygons().size() == 3,
              "the primary end face takes three dovetail sockets");
        check(!joint.patternThrough(), "the primary dovetail cut is stopped");
        const double totalBefore = volume(document);
        check(joint.click(queryAt(camera, document, primaryPoint)),
              "the primary dovetail end face is cut");
        const double afterPrimary = volume(document);
        joint.setMateMode(true);
        const auto patternZRange = [&joint]() {
            double low = 1e9;
            double high = -1e9;
            for (const std::vector<wb::Vec3>& polygon : joint.patternPolygons())
                for (const wb::Vec3& corner : polygon) {
                    low = std::min(low, corner.z);
                    high = std::max(high, corner.z);
                }
            return std::make_pair(low, high);
        };
        const wb::Vec3 lowMate(0.42, 0.05, 0.03);
        joint.hover(queryAt(camera, document, lowMate));
        check(joint.patternPolygons().size() == 4,
              "the low end of the broad face takes the complementary gaps");
        const auto lowRange = patternZRange();
        check(lowRange.first >= -1e-9 && lowRange.second <= 0.02 + 1e-9,
              "hovering near the low end puts the mate band at that end");
        const wb::Vec3 highMate(0.42, 0.05, 0.27);
        joint.hover(queryAt(camera, document, highMate));
        check(joint.patternPolygons().size() == 4,
              "the high end of the broad face also takes the complementary gaps");
        const auto highRange = patternZRange();
        check(highRange.first >= 0.28 - 1e-9 && highRange.second <= 0.3 + 1e-9,
              "hovering near the high end puts the mate band at that end");
        const wb::Vec3 matePoint(0.41, 0.05, 0.3);
        joint.hover(queryAt(camera, document, matePoint));
        check(joint.patternThrough(), "the dovetail mate is a through cut");
        check(joint.patternPolygons().size() == 4,
              "the broad face takes four complementary dovetail gaps");
        check(joint.patternFace() >= 0 &&
                  std::abs(document.mesh().faceCenter(joint.patternFace()).x - 0.4) < 0.03,
              "the mate face is the perpendicular board's broad face");
        check(joint.click(queryAt(camera, document, matePoint)),
              "the broad face takes the through complement cut");
        checkValid(document, "after a through dovetail corner mate");
        check(volume(document) < afterPrimary, "the through mate removes material");
        const double patternVolume = 0.1 * 0.02 * 0.02;
        check(near(totalBefore - volume(document), patternVolume, 1e-6),
              "the stopped tails and the through gaps remove the whole face through the board");
        check(document.undo() && near(volume(document), afterPrimary, 1e-9),
              "the through dovetail mate undoes in one step");
    }

    {
        // Grouped boards: the cuts rebuild faces and add walls and floors, but
        // every resulting face stays in its board's group. Moving a cut board
        // through its group then carries the whole board, joints included.
        wb::Document document;
        const int primaryBoard = document.addBoard(wb::Vec3(0.0, 0.0, 0.0), 0.2, 0.02, 0.1,
                                                   "Primary");
        check(primaryBoard > 0, "the grouped primary board is placed");
        const int beforeSecond = document.mesh().faceCount();
        check(document.addFaceAndExtrude(
                  {{0.4, 0.0, 0.0}, {0.42, 0.0, 0.0}, {0.42, 0.1, 0.0}, {0.4, 0.1, 0.0}}, 0.3),
              "the grouped perpendicular board is built");
        std::vector<int> secondFaces;
        for (int face = beforeSecond; face < document.mesh().faceCount(); ++face)
            secondFaces.push_back(face);
        const int secondBoard = document.createGroup(secondFaces, "Perpendicular");
        check(secondBoard > 0 && document.setGroupBoardTag(secondBoard, true),
              "the perpendicular board is a tagged group");

        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        joint.previewPattern(3, 0.02, 0.02, 10.0, 0.02, true);
        const wb::Vec3 primaryPoint(0.2, 0.05, 0.001);
        joint.hover(queryAt(camera, document, primaryPoint));
        check(joint.click(queryAt(camera, document, primaryPoint)),
              "the grouped primary end face is cut");
        joint.setMateMode(true);
        const wb::Vec3 matePoint(0.41, 0.05, 0.3);
        joint.hover(queryAt(camera, document, matePoint));
        check(joint.click(queryAt(camera, document, matePoint)),
              "the grouped perpendicular board takes the through mate");
        checkValid(document, "after cutting grouped dovetail boards");

        bool primaryKeepAll = true;
        bool secondKeepAll = true;
        int primaryCount = 0;
        int secondCount = 0;
        for (int face = 0; face < document.mesh().faceCount(); ++face) {
            const wb::Vec3 center = document.mesh().faceCenter(face);
            if (center.x < 0.3) {
                ++primaryCount;
                if (document.groupIdForFace(face) != primaryBoard) primaryKeepAll = false;
            } else {
                ++secondCount;
                if (document.groupIdForFace(face) != secondBoard) secondKeepAll = false;
            }
        }
        auto groupFaceCount = [&document](int groupId) {
            for (const wb::Group& group : document.groups())
                if (group.id == groupId) return static_cast<int>(group.faceIds.size());
            return -1;
        };
        check(primaryKeepAll && groupFaceCount(primaryBoard) == primaryCount,
              "every face of the cut primary board stays in its group");
        check(secondKeepAll && groupFaceCount(secondBoard) == secondCount &&
                  secondCount > 6,
              "every face and fragment the through cut creates joins the second board's group");
        const int secondCutFaceCount = groupFaceCount(secondBoard);

        std::vector<int> secondVertices;
        for (const wb::Group& group : document.groups()) {
            if (group.id != secondBoard) continue;
            for (int faceId : group.faceIds) {
                const int face = document.mesh().faceIndexById(faceId);
                if (face < 0) continue;
                for (int vertex : document.mesh().faceLoop(face))
                    if (std::find(secondVertices.begin(), secondVertices.end(), vertex) ==
                        secondVertices.end())
                        secondVertices.push_back(vertex);
            }
        }
        check(!secondVertices.empty() &&
                  document.moveVertices(secondVertices, wb::Vec3(0.2, 0.0, 0.0)),
              "the cut perpendicular board moves by its group");
        checkValid(document, "after moving a cut board by its group");
        bool straggler = false;
        for (const wb::Vertex& vertex : document.mesh().vertices()) {
            if (vertex.position.x > 0.3 && vertex.position.x < 0.55) straggler = true;
        }
        check(!straggler, "the move carries every vertex the through cut left in the board");
        check(document.undo(), "the grouped cut-board move undoes");
        checkValid(document, "after undoing the grouped cut-board move");
        // The cut records new pitch metadata on this second grouped board as
        // its own edit, so undo the metadata first and the cut next.
        check(document.undo(), "the grouped board's new joint pitch undoes");
        check(document.undo(), "the grouped through mate undoes");
        check(groupFaceCount(secondBoard) == 6,
              "undoing the grouped mate restores the board's six-face group");
        checkValid(document, "after undoing the grouped mate");
        check(document.redo(), "the grouped through mate redoes");
        check(groupFaceCount(secondBoard) == secondCutFaceCount,
              "redoing the grouped mate restores the cut faces to its group");
        check(document.redo(), "the grouped board's joint pitch redoes");
        checkValid(document, "after redoing the grouped mate");
    }

    {
        // A through cut splits the mate's broad face and trims its side faces.
        // Every original face has a surviving piece, and one piece must keep
        // each original stable id rather than dropping it with the cut cell.
        const double width = 0.3;
        const double height = 0.14;
        const double thickness = 0.019;
        const double depth = 0.2;
        wb::Document document;
        const auto addUpright = [&](double x0, double x1, double y0, double y1) {
            const int before = document.mesh().faceCount();
            check(document.addFaceAndExtrude(
                      {{x0, y0, 0.0}, {x1, y0, 0.0}, {x1, y1, 0.0}, {x0, y1, 0.0}}, height),
                  "an upright joint board is built");
            std::vector<int> faces;
            std::vector<int> ids;
            for (int face = before; face < document.mesh().faceCount(); ++face) {
                faces.push_back(face);
                ids.push_back(document.mesh().faceId(face));
            }
            const int group = document.createGroup(faces, "Joint board");
            check(group > 0 && document.setGroupBoardTag(group, true),
                  "the upright joint board is grouped and tagged");
            return ids;
        };
        addUpright(0.0, width, 0.0, thickness);
        const std::vector<int> leftIds =
            addUpright(0.0, thickness, 4.0 * thickness, 4.0 * thickness + depth);
        Camera wallCamera;
        wallCamera.setViewport(1000, 800);
        CameraView view;
        view.target = wb::Vec3(0.0, 0.5 * thickness, 0.06);
        view.distance = 1.0;
        view.yaw = std::numbers::pi;
        view.pitch = 0.0;
        view.orthoHeight = 0.1;
        view.orthographic = true;
        check(wallCamera.setView(view), "the joint wall camera is set");
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(4, 0.02, 0.02, 10.0, thickness, true),
              "the wide dovetail pattern settings are taken");
        check(joint.click(queryAt(wallCamera, document,
                                  wb::Vec3(0.0, 0.004, 0.06), 6.0)),
              "the first board takes the wide stopped tails");
        joint.setMateMode(true);
        check(joint.click(queryAt(wallCamera, document,
                                  wb::Vec3(0.0, 4.0 * thickness + 0.005, 0.06), 6.0)),
              "the perpendicular board takes the through gaps");
        checkValid(document, "after the wide through dovetail mate");
        bool everyOriginalFaceKept = true;
        for (int id : leftIds)
            if (document.mesh().faceIndexById(id) < 0) everyOriginalFaceKept = false;
        check(everyOriginalFaceKept,
              "each original face keeps its stable id on a surviving piece after a through cut");
    }

    {
        // Dovetail flares narrow toward the roots and change with the angle.
        wb::Document document;
        makeBoard(document, 0.0);
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(3, 0.02, 0.02, 8.0, 0.012, true),
              "dovetail settings are taken");
        joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02)));
        check(joint.patternPolygons().size() == 3, "three tails are laid out");
        double widestMouth = 0.0;
        double narrowestRoot = 1e9;
        for (const std::vector<wb::Vec3>& polygon : joint.patternPolygons()) {
            if (polygon.size() != 4) continue;
            // The first two corners lie at the reference edge; the far two are
            // flared wider than the mouth.
            const double mouth = glm::length(polygon[1] - polygon[0]);
            const double root = glm::length(polygon[2] - polygon[3]);
            widestMouth = std::max(widestMouth, mouth);
            narrowestRoot = std::min(narrowestRoot, root);
        }
        check(narrowestRoot > widestMouth,
              "each dovetail tail is wider at its root than at the mouth");

        double steepMouth = 0.0;
        {
            joint.previewPattern(3, 0.02, 0.02, 12.0, 0.012, true);
            joint.hover(queryAt(camera, document, wb::Vec3(0.1, 0.01, 0.02)));
            for (const std::vector<wb::Vec3>& polygon : joint.patternPolygons()) {
                if (polygon.size() == 4)
                    steepMouth = std::max(steepMouth, glm::length(polygon[1] - polygon[0]));
            }
        }
        check(steepMouth > 0.0 && steepMouth < widestMouth,
              "a steeper angle narrows the tail mouth for the same root");
        checkValid(document, "after previewing dovetails");
    }

    {
        // A custom-width row follows the pointer along the reference edge and
        // clamps at the edges; fit-evenly ignores the pointer. Dovetail rows
        // also keep their flared far corners on the face.
        wb::Document document;
        makeBoard(document, 0.0);
        Camera placementCamera;
        placementCamera.setViewport(800, 600);
        CameraView view;
        view.target = wb::Vec3(0.1, 0.05, 0.02);
        view.distance = 1.0;
        view.yaw = 0.0;
        view.pitch = 1.0;
        view.orthoHeight = 0.3;
        view.orthographic = true;
        check(placementCamera.setView(view), "the pattern placement camera is set");
        wb::JointTool joint(document);
        const auto bounds = [&joint]() {
            double minX = 1e9;
            double maxX = -1e9;
            for (const std::vector<wb::Vec3>& polygon : joint.patternPolygons())
                for (const wb::Vec3& corner : polygon) {
                    minX = std::min(minX, corner.x);
                    maxX = std::max(maxX, corner.x);
                }
            return std::make_pair(minX, maxX);
        };
        const auto hoverX = [&](double x) {
            joint.hover(queryAt(placementCamera, document, wb::Vec3(x, 0.002, 0.02), 2.0));
        };

        joint.setFamily(wb::JointFamily::BoxJoint);
        check(joint.previewPattern(2, 0.03, 0.02, 10.0, 0.012, false),
              "a custom-width box-joint row is configured");
        hoverX(0.01);
        check(joint.patternPolygons().size() == 2, "the custom box-joint row has two sockets");
        const auto left = bounds();
        check(near(left.first, 0.0, 2e-4) && near(left.second, 0.08, 2e-4),
              "custom box-joint sockets sit at the pointer near the left edge, got " +
                  std::to_string(left.first) + ".." + std::to_string(left.second));
        hoverX(0.19);
        const auto right = bounds();
        check(near(right.first, 0.12, 2e-4) && near(right.second, 0.2, 2e-4),
              "custom box-joint sockets follow the pointer near the right edge, got " +
                  std::to_string(right.first) + ".." + std::to_string(right.second));
        hoverX(0.1);
        const auto middle = bounds();
        check(near(middle.first, 0.06, 2e-4) && near(middle.second, 0.14, 2e-4),
              "custom box-joint sockets centre on the pointer, got " +
                  std::to_string(middle.first) + ".." + std::to_string(middle.second));

        check(joint.previewPattern(4, 0.03, 0.02, 10.0, 0.012, true),
              "fit-evenly box-joint settings are taken");
        hoverX(0.01);
        const auto evenlyLeft = bounds();
        hoverX(0.19);
        const auto evenlyRight = bounds();
        check(near(evenlyLeft.first, evenlyRight.first, 1e-9) &&
                  near(evenlyLeft.second, evenlyRight.second, 1e-9),
              "fit-evenly sockets ignore the pointer position along the face");

        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(2, 0.03, 0.04, 5.0, 0.012, false),
              "a custom-width dovetail row is configured");
        hoverX(0.01);
        check(joint.patternPolygons().size() == 2, "the custom dovetail row has two tails");
        const auto dovetailLeft = bounds();
        hoverX(0.1);
        const auto dovetailMiddle = bounds();
        hoverX(0.19);
        const auto dovetailRight = bounds();
        check(dovetailLeft.first >= -1e-9 && dovetailLeft.second <= 0.2 + 1e-9 &&
                  dovetailMiddle.first >= -1e-9 && dovetailMiddle.second <= 0.2 + 1e-9 &&
                  dovetailRight.first >= -1e-9 && dovetailRight.second <= 0.2 + 1e-9,
              "a placed dovetail row keeps its flared corners on the face");
        check(near(dovetailLeft.first, 0.0, 2e-4) &&
                  dovetailLeft.first < dovetailMiddle.first &&
                  dovetailMiddle.first < dovetailRight.first &&
                  near(dovetailRight.second, 0.2, 2e-4),
              "custom dovetail tails move with the pointer across the face, got " +
                  std::to_string(dovetailLeft.first) + ", " +
                  std::to_string(dovetailMiddle.first) + ", " +
                  std::to_string(dovetailRight.first));
    }

    {
        // A mate cut keeps the primary row's along-edge offset so the two
        // halves stay complementary when the custom-width row is off centre.
        wb::Document document;
        makeBoard(document, 0.0);
        makeBoard(document, 0.2);
        Camera placementCamera;
        placementCamera.setViewport(800, 600);
        CameraView view;
        view.target = wb::Vec3(0.1, 0.15, 0.02);
        view.distance = 1.5;
        view.yaw = 0.0;
        view.pitch = 1.0;
        view.orthoHeight = 0.45;
        view.orthographic = true;
        check(placementCamera.setView(view), "the offset mate camera is set");
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::BoxJoint);
        check(joint.previewPattern(2, 0.03, 0.02, 10.0, 0.012, false),
              "the offset mate pattern is configured");
        const wb::Vec3 primaryPoint(0.18, 0.002, 0.02);
        joint.hover(queryAt(placementCamera, document, primaryPoint, 2.0));
        check(joint.patternPolygons().size() == 2, "the offset primary previews two sockets");
        const double totalBefore = volume(document);
        check(joint.click(queryAt(placementCamera, document, primaryPoint, 2.0)),
              "the offset primary is cut");
        const double afterPrimary = volume(document);
        check(near(totalBefore - afterPrimary, 0.06 * 0.1 * 0.012, 1e-6),
              "the offset primary removes both custom sockets");
        joint.setMateMode(true);
        check(joint.mateMode(), "mate mode is armed for the offset primary");
        joint.hover(queryAt(placementCamera, document, wb::Vec3(0.1, 0.25, 0.02), 2.0));
        check(joint.patternPolygons().size() == 2,
              "the mate previews the two complementary gaps");
        double mateMinX = 1e9;
        double mateMaxX = -1e9;
        for (const std::vector<wb::Vec3>& polygon : joint.patternPolygons())
            for (const wb::Vec3& corner : polygon) {
                mateMinX = std::min(mateMinX, corner.x);
                mateMaxX = std::max(mateMaxX, corner.x);
            }
        check(near(mateMinX, 0.0, 2e-4) && near(mateMaxX, 0.17, 2e-4),
              "the mate gaps keep the primary row's offset, got " +
                  std::to_string(mateMinX) + ".." + std::to_string(mateMaxX));
        check(joint.click(queryAt(placementCamera, document, wb::Vec3(0.1, 0.25, 0.02), 2.0)),
              "the offset mate is cut");
        checkValid(document, "after cutting an offset mate pattern");
        check(near(afterPrimary - volume(document), 0.14 * 0.1 * 0.012, 1e-6),
              "the offset mate removes the complementary gates");
    }

    {
        // Two 10 x 100 x 100 boards drawn and grouped as an L from above. The
        // primary dovetail is cut while the boards are apart, then the second
        // board is seated overlapping the first's corner and its mate is cut
        // there. The adjacent primary board must not refuse or swallow the cut;
        // both cut boards stay recognised as boards for the corner snap.
        wb::Document document;
        const auto addBoard = [&](const std::vector<wb::Vec3>& base, double height,
                                  const std::string& name) {
            const int before = document.mesh().faceCount();
            check(document.addFaceAndExtrude(base, height), "an L-joint board is built");
            std::vector<int> faces;
            for (int face = before; face < document.mesh().faceCount(); ++face)
                faces.push_back(face);
            return document.createGroup(faces, name);
        };
        const int groupA = addBoard(
            {{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}}, 0.1,
            "A");
        const int groupB = addBoard(
            {{0.5, 0.5, 0.0}, {0.51, 0.5, 0.0}, {0.51, 0.6, 0.0}, {0.5, 0.6, 0.0}}, 0.1,
            "B");
        const auto sideCamera = [](const wb::Vec3& target, double yaw) {
            Camera viewCamera;
            viewCamera.setViewport(1000, 800);
            CameraView view;
            view.target = target;
            view.distance = 1.0;
            view.yaw = yaw;
            view.pitch = 0.0;
            view.orthoHeight = 0.2;
            view.orthographic = true;
            check(viewCamera.setView(view), "the L-corner camera is set");
            return viewCamera;
        };
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(3, 0.02, 0.02, 10.0, 0.01, true),
              "the L-corner dovetail settings are taken");
        const wb::Vec3 primaryPoint(0.1, 0.001, 0.05);
        check(joint.click(queryAt(sideCamera(wb::Vec3(0.1, 0.005, 0.05), 0.0), document,
                                  primaryPoint, 6.0)),
              "the first L board takes the primary tails");
        const double afterPrimary = volume(document);
        check(wb::boardShapeForGroup(document, groupA).valid,
              "a drawn box stays recognised as a board after its primary cut");

        std::vector<int> verticesB;
        for (const wb::Group& group : document.groups()) {
            if (group.id != groupB) continue;
            for (int faceId : group.faceIds) {
                const int face = document.mesh().faceIndexById(faceId);
                if (face < 0) continue;
                for (int vertex : document.mesh().faceLoop(face)) {
                    if (std::find(verticesB.begin(), verticesB.end(), vertex) == verticesB.end())
                        verticesB.push_back(vertex);
                }
            }
            break;
        }
        check(document.moveVertices(verticesB, wb::Vec3(-0.41, -0.5, 0.0)),
              "the second board seats in the L corner");
        document.clearHistory();

        joint.setMateMode(true);
        check(joint.mateMode(), "the L-corner mate is armed");
        const wb::Vec3 matePoint(0.09, 0.003, 0.05);
        const Camera mateCamera = sideCamera(wb::Vec3(0.09, 0.05, 0.05), std::numbers::pi);
        const wb::InferQuery mateQuery = queryAt(mateCamera, document, matePoint, 6.0);
        joint.hover(mateQuery);
        check(joint.patternPolygons().size() == 4,
              "the seated board previews the complementary gaps on its touching side");
        check(joint.click(mateQuery),
              "the mate cuts the seated board beside the primary board");
        checkValid(document, "after seating and mating two L boards");
        check(volume(document) < afterPrimary, "the seated mate removes material");
        check(wb::boardShapeForGroup(document, groupB).valid,
              "a drawn box stays recognised as a board after its mate cut");

        check(document.undo(), "the L-mate pitch metadata undoes");
        check(document.undo() && near(volume(document), afterPrimary, 1e-9),
              "undoing the L mate restores only the second board");
    }

    {
        // Custom-width tails cut one by one on the same end face add up to one
        // primary pattern. A later cut lands on a leftover fragment of the
        // end face, so it must keep the first cut's full-board frame instead of
        // remembering the fragment width, or the mate cannot match board B.
        wb::Document document;
        const auto addBoard = [&](const std::vector<wb::Vec3>& base, double height) {
            check(document.addFaceAndExtrude(base, height), "a custom-tail board is built");
        };
        addBoard({{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}},
                 0.1);
        addBoard({{0.5, 0.5, 0.0}, {0.51, 0.5, 0.0}, {0.51, 0.6, 0.0}, {0.5, 0.6, 0.0}},
                 0.1);
        const auto sideCamera = [](const wb::Vec3& target, double yaw) {
            Camera viewCamera;
            viewCamera.setViewport(1000, 800);
            CameraView view;
            view.target = target;
            view.distance = 1.0;
            view.yaw = yaw;
            view.pitch = 0.0;
            view.orthoHeight = 0.2;
            view.orthographic = true;
            check(viewCamera.setView(view), "the custom-tail camera is set");
            return viewCamera;
        };
        wb::JointTool joint(document);
        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(1, 0.010, 0.002, 14.0, 0.012, false),
              "the custom single-tail dovetail settings are taken");
        const Camera front = sideCamera(wb::Vec3(0.1, 0.005, 0.05), 0.0);
        for (int i = 0; i < 3; ++i) {
            const wb::Vec3 point(0.1, 0.001, 0.02 + 0.02 * static_cast<double>(i));
            const wb::InferQuery query = queryAt(front, document, point, 6.0);
            joint.hover(query);
            check(joint.patternPolygons().size() == 1,
                  "the next custom tail previews on the cut end face");
            check(joint.click(query), "a custom dovetail tail is cut");
            if (i == 0) {
                check(joint.mateAvailable(), "Mate cut unlocks after the first custom tail");
                check(!joint.mateMode(), "Mate cut does not arm itself after a custom tail");
            }
            checkValid(document, "after cutting a custom dovetail tail");
        }
        joint.setMateMode(true);
        check(joint.mateMode(), "mate mode is armed after the custom tails");
        const Camera mateCamera =
            sideCamera(wb::Vec3(0.5, 0.55, 0.05), std::numbers::pi);
        const wb::InferQuery mateQuery =
            queryAt(mateCamera, document, wb::Vec3(0.5, 0.503, 0.05), 6.0);
        joint.hover(mateQuery);
        check(joint.patternPolygons().size() == 4,
              "the mating face takes the four gaps for the three custom tails");
        check(joint.click(mateQuery), "the mate cuts the custom tails' complement");
        checkValid(document, "after mating custom dovetail tails cut one by one");
    }

    {
        // A single joint cut (a dado across the end face) splits the face into
        // fragments before a pattern is cut. The pattern must still measure
        // the board's whole face and lay out in that frame so the mate matches
        // the other board.
        wb::Document document;
        const auto addBoard = [&](const std::vector<wb::Vec3>& base, double height) {
            check(document.addFaceAndExtrude(base, height), "a split-face board is built");
        };
        addBoard({{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}},
                 0.1);
        addBoard({{0.5, 0.5, 0.0}, {0.51, 0.5, 0.0}, {0.51, 0.6, 0.0}, {0.5, 0.6, 0.0}},
                 0.1);
        const auto sideCamera = [](const wb::Vec3& target, double yaw) {
            Camera viewCamera;
            viewCamera.setViewport(1000, 800);
            CameraView view;
            view.target = target;
            view.distance = 1.0;
            view.yaw = yaw;
            view.pitch = 0.0;
            view.orthoHeight = 0.2;
            view.orthographic = true;
            check(viewCamera.setView(view), "the split-face camera is set");
            return viewCamera;
        };
        const Camera front = sideCamera(wb::Vec3(0.1, 0.005, 0.05), 0.0);
        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Dado);
        check(joint.previewDimensions(0.010, 0.010), "the split-face dado dimensions are taken");
        const wb::InferQuery dadoQuery =
            queryAt(front, document, wb::Vec3(0.1, 0.005, 0.05), 6.0);
        joint.hover(dadoQuery);
        check(!joint.previewLines().empty(), "the dado previews on the end face");
        check(joint.click(dadoQuery), "the dado splits the end face");
        checkValid(document, "after the single dado on the end face");

        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(1, 0.010, 0.002, 5.0, 0.010, false),
              "the split-face dovetail settings are taken");
        const wb::InferQuery patternQuery =
            queryAt(front, document, wb::Vec3(0.1, 0.001, 0.08), 6.0);
        joint.hover(patternQuery);
        check(joint.patternPolygons().size() == 1,
              "the pattern previews on the leftover end-face fragment");
        check(joint.click(patternQuery), "the pattern cuts the leftover end-face fragment");
        checkValid(document, "after a pattern cut on a face split by a dado");

        joint.setMateMode(true);
        check(joint.mateMode(), "mate mode is armed after the split-face pattern");
        const Camera mateCamera =
            sideCamera(wb::Vec3(0.5, 0.55, 0.05), std::numbers::pi);
        const wb::InferQuery mateQuery =
            queryAt(mateCamera, document, wb::Vec3(0.5, 0.503, 0.05), 6.0);
        joint.hover(mateQuery);
        check(joint.patternPolygons().size() == 2,
              "the mate matches the full-board frame measured across the fragments");
        const double beforeMate = volume(document);
        check(joint.click(mateQuery), "the mate cuts the complementary gaps");
        checkValid(document, "after mating a pattern cut on a split end face");
        check(volume(document) < beforeMate, "the mate removes the board material");
    }

    {
        // A pattern on an end face with an opening: crossing the opening is
        // refused before preview, while a pattern that stays clear of it cuts
        // and leaves the opening intact.
        wb::Document document;
        check(document.addFaceAndExtrude(
                  {{0.0, 0.0, 0.0}, {0.1, 0.0, 0.0}, {0.1, 0.01, 0.0}, {0.0, 0.01, 0.0}},
                  0.1),
              "the opening board is built");
        Camera front;
        front.setViewport(1000, 800);
        CameraView view;
        view.target = wb::Vec3(0.1, 0.005, 0.05);
        view.distance = 1.0;
        view.yaw = 0.0;
        view.pitch = 0.0;
        view.orthoHeight = 0.2;
        view.orthographic = true;
        check(front.setView(view), "the opening camera is set");

        wb::JointTool joint(document);
        joint.setPreset(wb::JointPreset::Groove);
        check(joint.previewDimensions(0.006, 0.006), "the opening groove dimensions are taken");
        const wb::InferQuery grooveQuery =
            queryAt(front, document, wb::Vec3(0.1, 0.005, 0.05), 6.0);
        check(joint.click(grooveQuery), "a groove opens the end face");
        checkValid(document, "after grooving the end face");

        joint.setFamily(wb::JointFamily::ThroughDovetail);
        check(joint.previewPattern(1, 0.008, 0.002, 5.0, 0.010, false),
              "the opening dovetail settings are taken");
        const double beforeRefused = volume(document);
        const wb::InferQuery crossing =
            queryAt(front, document, wb::Vec3(0.1, 0.001, 0.03), 6.0);
        joint.hover(crossing);
        check(joint.patternPolygons().empty(),
              "a pattern crossing the opening is not previewed");
        const std::string refusalText = joint.prompt(wb::Unit::Millimeter).text;
        check(refusalText.find("refused") != std::string::npos,
              "the crossing pattern refusal is explained, got: " + refusalText);
        check(!joint.click(crossing), "a pattern crossing the opening is refused");
        check(near(volume(document), beforeRefused, 1e-9),
              "the refused pattern changes nothing");

        const wb::InferQuery clear =
            queryAt(front, document, wb::Vec3(0.1, 0.001, 0.096), 6.0);
        joint.hover(clear);
        check(joint.patternPolygons().size() == 1,
              "a pattern clear of the opening previews");
        check(joint.click(clear), "a pattern clear of the opening cuts");
        checkValid(document, "after a pattern cut beside an opening");
    }
}

/// A saved board whose face was left as a free inward-facing cap used to open
/// the mesh and refuse a dovetail mate after reload. The loader has to weld
/// that cap back on, recognise the existing primary cut from the geometry, and
/// let the mating board take the through complement.
void reopenedJointRepairsDetachedBoardAndFindsMate()
{
    wb::Document document;
    check(document.addFaceAndExtrude(
              {{0.0, 0.0, 0.0}, {0.01, 0.0, 0.0}, {0.01, 0.1, 0.0}, {0.0, 0.1, 0.0}}, 0.1),
          "the primary board is built");
    check(document.addFaceAndExtrude(
              {{0.025, 0.0, 0.0}, {0.106, 0.0, 0.0}, {0.106, 0.01, 0.0}, {0.025, 0.01, 0.0}},
              0.1),
          "the mating board is built");

    const auto sideCamera = [](const wb::Vec3& target, double yaw) {
        Camera viewCamera;
        viewCamera.setViewport(1000, 800);
        CameraView view;
        view.target = target;
        view.distance = 1.0;
        view.yaw = yaw;
        view.pitch = 0.0;
        view.orthoHeight = 0.2;
        view.orthographic = true;
        check(viewCamera.setView(view), "the reopened joint camera is set");
        return viewCamera;
    };

    wb::JointTool joint(document);
    joint.setFamily(wb::JointFamily::ThroughDovetail);
    check(joint.previewPattern(4, 0.02, 0.02, 10.0, 0.012, true),
          "the dovetail settings are taken");
    const wb::Vec3 primaryPoint(0.005, 0.0, 0.05);
    const Camera primaryCamera = sideCamera(primaryPoint, -std::numbers::pi / 2);
    check(joint.click(queryAt(primaryCamera, document, primaryPoint, 6.0)),
          "the first board takes the stopped dovetail tails");
    check(joint.hasPrimaryCut(), "the primary dovetail cut is remembered");

    int baseFace = -1;
    for (int face = 0; face < document.mesh().faceCount(); ++face) {
        const wb::Vec3 center = document.mesh().faceCenter(face);
        if (center.x > 0.02 && std::abs(center.y) < 1e-6 &&
            document.mesh().faceNormal(face).y < -0.99) {
            baseFace = face;
            break;
        }
    }
    check(baseFace >= 0, "the mating board's side face is found");
    if (baseFace < 0) return;

    const std::vector<int> loop = document.mesh().faceLoop(baseFace);
    check(document.mesh().removeFace(baseFace), "the mating board's side is left open");
    std::vector<int> detached;
    for (int vertex : loop)
        detached.push_back(
            document.mesh().addVertex(document.mesh().vertices()[static_cast<std::size_t>(vertex)].position));
    std::reverse(detached.begin(), detached.end());
    check(document.mesh().addFace(detached) >= 0,
          "a free inward-facing cap sits over the open rim");

    std::stringstream stream;
    std::string error;
    check(wb::saveDocument(document, stream, &error), "the detached cap saves: " + error);
    wb::Document loaded;
    check(wb::loadDocument(loaded, stream, &error), "the saved boards reopen: " + error);
    checkValid(loaded, "after reopening a detached cap");
    bool closed = true;
    for (const wb::HalfEdge& edge : loaded.mesh().halfEdges())
        if (edge.twin < 0) closed = false;
    check(closed, "the reopened board is closed again");
    bool outward = false;
    for (int face = 0; face < loaded.mesh().faceCount(); ++face) {
        const wb::Vec3 center = loaded.mesh().faceCenter(face);
        if (center.x > 0.02 && std::abs(center.y) < 1e-6 &&
            loaded.mesh().faceNormal(face).y < -0.99)
            outward = true;
    }
    check(outward, "the repaired mating face faces outward");

    wb::JointTool reopened(loaded);
    check(reopened.detectPrimaryCut(), "the reopened primary dovetail cut is recognised");
    check(reopened.family() == wb::JointFamily::ThroughDovetail,
          "the reopened cut selects its dovetail family");
    check(reopened.mateAvailable(), "mate mode is available for the reopened primary");
    reopened.setMateMode(true);
    const wb::Vec3 matePoint(0.03, 0.0, 0.05);
    const Camera mateCamera = sideCamera(matePoint, -std::numbers::pi / 2);
    reopened.hover(queryAt(mateCamera, loaded, matePoint, 6.0));
    check(reopened.patternPolygons().size() == 5,
          "the reopened mate previews the complementary gaps, got " +
              std::to_string(reopened.patternPolygons().size()));
    check(reopened.patternThrough(), "the reopened mate is a through cut");
    const double before = volume(loaded);
    check(reopened.click(queryAt(mateCamera, loaded, matePoint, 6.0)),
          "the reopened mate cuts the second board");
    checkValid(loaded, "after the reopened dovetail mate cut");
    check(volume(loaded) < before, "the reopened mate removes material");
}

/// A small closed box made from four walls with a repeated joint at every
/// corner. The boards are cut on a non-overlapping rack through the Joint
/// tool, moved into place, and then checked as an assembly: each primary and
/// mate removes the whole corner block between them, and no sample point in a
/// corner block lies in both boards or in neither.
void repeatedJointBoxAssembly()
{
    const double W = 0.12;
    const double D = 0.08;
    const double H = 0.06;
    const double T = 0.012;
    const double rackK = 0.30;
    const double rackL = 0.60;
    const double rackR = 0.90;
    const double blockVolume = T * T * H;

    const auto runBox = [&](wb::JointFamily family, const std::string& label) {
        wb::Document document;
        const auto groupFaces = [](const wb::Document& doc, int groupId) {
            std::vector<int> faces;
            for (const wb::Group& group : doc.groups()) {
                if (group.id != groupId) continue;
                for (int id : group.faceIds) {
                    const int index = doc.mesh().faceIndexById(id);
                    if (index >= 0) faces.push_back(index);
                }
            }
            return faces;
        };
        const auto groupVertices = [&](int groupId) {
            std::vector<int> vertices;
            for (int face : groupFaces(document, groupId)) {
                for (int vertex : document.mesh().faceLoop(face)) {
                    if (std::find(vertices.begin(), vertices.end(), vertex) == vertices.end())
                        vertices.push_back(vertex);
                }
            }
            return vertices;
        };
        const auto addWall = [&](double x0, double x1, double y0, double y1,
                                 const std::string& name) {
            const int before = document.mesh().faceCount();
            check(document.addFaceAndExtrude(
                      {{x0, y0, 0.0}, {x1, y0, 0.0}, {x1, y1, 0.0}, {x0, y1, 0.0}}, H),
                  label + ": a box wall is built");
            std::vector<int> faces;
            for (int face = before; face < document.mesh().faceCount(); ++face)
                faces.push_back(face);
            const int group = document.createGroup(faces, name);
            check(group > 0 && document.setGroupBoardTag(group, true),
                  label + ": the box wall is a grouped board");
            return group;
        };

        // Front and back run along X at their rack Y strips; left and right run
        // along Y, offset in Y so the side camera never rests on another board.
        const int front = addWall(0.0, W, 0.0, T, "Front");
        const int back = addWall(0.0, W, rackK, rackK + T, "Back");
        const int left = addWall(0.0, T, rackL, rackL + D, "Left");
        const int right = addWall(0.0, T, rackR, rackR + D, "Right");

        const auto sideCamera = [](const wb::Vec3& target, double yaw) {
            Camera camera;
            camera.setViewport(800, 600);
            CameraView view;
            view.target = target;
            view.distance = 1.0;
            view.yaw = yaw;
            view.pitch = 0.0;
            view.orthoHeight = 0.25;
            view.orthographic = true;
            check(camera.setView(view), "the box joint camera is set");
            return camera;
        };

        wb::JointTool joint(document);
        joint.setFamily(family);
        check(joint.previewPattern(3, 0.02, 0.02, 10.0, T, true),
              label + ": the box joint pattern settings are taken");

        const auto cutPair = [&](const wb::Vec3& primaryPoint, const wb::Vec3& matePoint,
                                 const char* corner) {
            const double beforePrimary = volume(document);
            joint.setMateMode(false);
            check(joint.click(queryAt(
                      sideCamera(primaryPoint, primaryPoint.x < 1e-9 ? std::numbers::pi : 0.0),
                      document, primaryPoint)),
                  label + ": the " + corner + " primary joint is cut");
            const double afterPrimary = volume(document);
            joint.setMateMode(true);
            check(joint.mateMode(), label + ": the " + corner + " mate is armed");
            const Camera mateCamera = sideCamera(matePoint, std::numbers::pi);
            joint.hover(queryAt(mateCamera, document, matePoint));
            const bool dovetail = family == wb::JointFamily::ThroughDovetail;
            check(!joint.patternPolygons().empty() && joint.patternThrough() == dovetail,
                  label + ": the " + corner + " mate previews the complementary sockets");
            check(joint.click(queryAt(mateCamera, document, matePoint)),
                  label + ": the " + corner + " mate joint is cut");
            checkValid(document, "after a box corner joint pair");
            check(near(beforePrimary - volume(document), blockVolume, 1e-7),
                  label + ": the " + corner + " pair removes exactly the corner block");
            check(volume(document) < afterPrimary, label + ": the mate removes material");
        };

        // Front wall: reference edge at the outer front face (y = 0), inward +Y.
        cutPair(wb::Vec3(0.0, 0.001, 0.5 * H), wb::Vec3(0.0, rackL + 0.002, 0.5 * H),
                "front-left");
        cutPair(wb::Vec3(W, 0.001, 0.5 * H), wb::Vec3(0.0, rackR + 0.002, 0.5 * H),
                "front-right");
        // Back wall: reference edge at the outer back face (rack max Y), inward -Y.
        cutPair(wb::Vec3(0.0, rackK + T - 0.001, 0.5 * H),
                wb::Vec3(0.0, rackL + D - 0.002, 0.5 * H), "back-left");
        cutPair(wb::Vec3(W, rackK + T - 0.001, 0.5 * H),
                wb::Vec3(0.0, rackR + D - 0.002, 0.5 * H), "back-right");

        const double expectedAfterCuts =
            2.0 * W * T * H + 2.0 * D * T * H - 4.0 * blockVolume;
        check(near(volume(document), expectedAfterCuts, 1e-7),
              label + ": the four jointed walls remove the four corner blocks in total");

        // Seat every wall into its box position (the front wall already is).
        check(document.moveVertices(groupVertices(back), wb::Vec3(0.0, (D - T) - rackK, 0.0)),
              label + ": the back wall seats");
        check(document.moveVertices(groupVertices(left), wb::Vec3(0.0, -rackL, 0.0)),
              label + ": the left wall seats");
        check(document.moveVertices(groupVertices(right), wb::Vec3(W - T, -rackR, 0.0)),
              label + ": the right wall seats");
        checkValid(document, "after seating the jointed box");

        const auto buildTriangles = [&](int groupId) {
            std::vector<int> faces = groupFaces(document, groupId);
            std::vector<bool> member(document.mesh().faceCount(), false);
            for (int face : faces) member[static_cast<std::size_t>(face)] = true;
            const wb::RenderMesh render = wb::triangulate(document.mesh());
            std::vector<std::array<wb::Vec3, 3>> triangles;
            for (int t = 0; t < render.triangleCount(); ++t) {
                const int face = render.triangleFaces[static_cast<std::size_t>(t)];
                if (face < 0 || face >= static_cast<int>(member.size()) || !member[face]) continue;
                const std::size_t base = static_cast<std::size_t>(t) * 9;
                const auto& p = render.trianglePositions;
                triangles.push_back({wb::Vec3(p[base], p[base + 1], p[base + 2]),
                                     wb::Vec3(p[base + 3], p[base + 4], p[base + 5]),
                                     wb::Vec3(p[base + 6], p[base + 7], p[base + 8])});
            }
            return triangles;
        };
        const auto inside = [](const std::vector<std::array<wb::Vec3, 3>>& triangles,
                               const wb::Vec3& p) {
            const wb::Vec3 dir = glm::normalize(wb::Vec3(0.3721, 0.5417, 0.7531));
            bool odd = false;
            for (const auto& tri : triangles) {
                const wb::Vec3& a = tri[0];
                const wb::Vec3& b = tri[1];
                const wb::Vec3& c = tri[2];
                const wb::Vec3 e1 = b - a;
                const wb::Vec3 e2 = c - a;
                const wb::Vec3 h = glm::cross(dir, e2);
                const double det = glm::dot(e1, h);
                if (std::abs(det) < 1e-14) continue;
                const double f = 1.0 / det;
                const wb::Vec3 s = p - a;
                const double u = f * glm::dot(s, h);
                if (u < -1e-9 || u > 1.0 + 1e-9) continue;
                const wb::Vec3 q = glm::cross(s, e1);
                const double v = f * glm::dot(dir, q);
                if (v < -1e-9 || u + v > 1.0 + 1e-9) continue;
                const double t = f * glm::dot(e2, q);
                if (t > 1e-9) odd = !odd;
            }
            return odd;
        };

        const int groups[4] = {front, back, left, right};
        std::vector<std::vector<std::array<wb::Vec3, 3>>> boardTris;
        for (int group : groups) boardTris.push_back(buildTriangles(group));

        struct Corner {
            const char* name;
            int primary;
            int mate;
            double x0;
            double x1;
            double y0;
            double y1;
        };
        const Corner corners[4] = {
            {"front-left", 0, 2, 0.0, T, 0.0, T},
            {"front-right", 0, 3, W - T, W, 0.0, T},
            {"back-left", 1, 2, 0.0, T, D - T, D},
            {"back-right", 1, 3, W - T, W, D - T, D},
        };
        const double fractions[6] = {0.113, 0.287, 0.431, 0.569, 0.743, 0.881};
        for (const Corner& corner : corners) {
            int overlaps = 0;
            int gaps = 0;
            int samples = 0;
            for (double fx : fractions) {
                for (double fy : fractions) {
                    for (double fz : fractions) {
                        const wb::Vec3 p(corner.x0 + (corner.x1 - corner.x0) * fx,
                                         corner.y0 + (corner.y1 - corner.y0) * fy, H * fz);
                        const bool inPrimary = inside(boardTris[corner.primary], p);
                        const bool inMate = inside(boardTris[corner.mate], p);
                        ++samples;
                        if (inPrimary && inMate) ++overlaps;
                        if (!inPrimary && !inMate) ++gaps;
                    }
                }
            }
            check(samples == 216 && overlaps == 0 && gaps == 0,
                  label + ": the " + corner.name +
                      " corner tiles the block with no overlap or gap (overlaps " +
                      std::to_string(overlaps) + ", gaps " + std::to_string(gaps) + ")");
        }

        // A finished, seated box is not a pending primary cut: reopening it
        // must not unlock Cut matching for joints that are already assembled.
        {
            wb::JointTool reopened(document);
            check(!reopened.detectPrimaryCut(),
                  label + ": a finished box shows no pending primary cut");
            check(!reopened.mateAvailable(),
                  label + ": a finished box keeps mate cut locked");
        }
    };

    runBox(wb::JointFamily::ThroughDovetail, "dovetails");
    runBox(wb::JointFamily::BoxJoint, "box joint");
}

}  // namespace

void runJointToolTests()
{
    jointPresetsCutBoards();
    dadoOnANarrowPost();
    jointPreviewShowsItsPlacement();
    jointTurnsItsReferenceEdge();
    twoGroovesOnOneBoardFace();
    jointRemembersEachPresetsDimensions();
    jointPreviewShowsItsDepth();
    jointStaysArmedAfterACut();
    aRabbetBesideAnotherWidensThePocket();
    aGrooveOnAConcaveFaceStaysOnIt();
    jointCutsADadoOnAnLShapedBoard();
    jointCutsOpenThroughTheEdge();
    jointCutsADadoOnACtrlExtrudedFoot();
    jointsOnACtrlExtrudedFootOpenAtTheRim();
    faceGrainOverrideWinsOverCollectionGrain();
    mortiseJointCutsAPocket();
    tenonJointLeavesACenteredTongue();
    jointPatternsCutAndMate();
    reopenedJointRepairsDetachedBoardAndFindsMate();
    repeatedJointBoxAssembly();
}
