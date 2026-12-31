// Drawing-tool and other tool tests. No Qt, no GL, no window: the tools are
// state machines over the document, and inference is a pure function of
// camera + mesh + cursor.
//
// The tests are split by tool family, one file each:
//   tools_test_draw.cpp        line, rectangle, circle, polygon and arc drawing
//   tools_test_pushpull.cpp    push/pull, drilled openings, ctrl-extrude
//   tools_test_eraser.cpp      eraser, delete and edge healing
//   tools_test_select.cpp      selection, box select and picking
//   tools_test_move.cpp        move, rotate, scale, offset, copy, array, paste
//   tools_test_measure.cpp     tape measure, protractor, dimensions, guides, text
//   tools_test_components.cpp  groups, components, placements and scenes
//   tools_test_joint.cpp       joint tool and board/pocket cutting
//   tools_test_board.cpp       board, mate, notch, router, fillet, paint, snapping
//   tools_test_cancel.cpp      one cancel test per tool
//   tools_test_misc.cpp        undo, stable ids, softening and cross-tool cases
// tools_test_support.h has the check macro and the shared helpers.

#include "tools_test_support.h"

void runDrawToolTests();
void runPushPullToolTests();
void runEraserToolTests();
void runSelectToolTests();
void runMoveToolTests();
void runMeasureToolTests();
void runComponentTests();
void runJointToolTests();
void runBoardToolTests();
void runCancelTests();
void runMiscTests();;

int main()
{
    runDrawToolTests();
    runPushPullToolTests();
    runEraserToolTests();
    runSelectToolTests();
    runMoveToolTests();
    runMeasureToolTests();
    runComponentTests();
    runJointToolTests();
    runBoardToolTests();
    runCancelTests();
    runMiscTests();

    if (tools_test::g_failures == 0) {
        std::printf("tools_test: all checks passed\n");
        return 0;
    }
    std::printf("tools_test: %d failure(s)\n", tools_test::g_failures);
    return 1;
}
