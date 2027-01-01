cmake_minimum_required(VERSION 3.21)
project(Workbench VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets OpenGL OpenGLWidgets)
find_package(OpenGL REQUIRED)
find_package(glm QUIET)

# Tracy profiling is off by default, like OpenSKP: a default configure must not
# download anything. Pass -DWORKBENCH_TRACY=ON to build the client in. It is an
# interface target so every library and test gets the same WB_TRACY definition
# and include path; when off the profiling macros compile out completely.
option(WORKBENCH_TRACY "Build the Tracy profiler client into Workbench (downloads Tracy)" OFF)

add_library(wb_profile INTERFACE)
target_include_directories(wb_profile INTERFACE src)
if(WORKBENCH_TRACY)
    find_package(Tracy QUIET)
    if(NOT TARGET Tracy::TracyClient)
        include(FetchContent)
        set(TRACY_ENABLE ON CACHE BOOL "Enable profiling" FORCE)
        set(TRACY_ON_DEMAND ON CACHE BOOL "Capture only while the Tracy GUI is connected" FORCE)
        FetchContent_Declare(
            tracy
            GIT_REPOSITORY https://github.com/wolfpld/tracy.git
            GIT_TAG v0.15.1
            GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(tracy)
    endif()
    if(TARGET Tracy::TracyClient)
        target_compile_definitions(wb_profile INTERFACE WB_TRACY=1)
        target_link_libraries(wb_profile INTERFACE Tracy::TracyClient)
        message(STATUS "Tracy profiling: enabled")
    else()
        message(WARNING "Tracy was requested but no Tracy::TracyClient target was found; profiling is off")
    endif()
else()
    message(STATUS "Tracy profiling: disabled")
endif()

# Qt 6.10 and later may be built with -fno-direct-access-external-data, which
# makes its data symbols non-copyable: Qt then carries
# GNU_PROPERTY_1_NEEDED_INDIRECT_EXTERN_ACCESS, and the loader aborts a program
# that copies one of those symbols into itself
# (`copy relocation against non-copyable protected symbol
# _ZN12QApplication16staticMetaObjectE`). A release built on Ubuntu 26.04 with
# Qt 6.10 died this way on Arch, whose Qt has the property, before main ran.
# Position-independent code keeps external data access indirect. CMake's own
# POSITION_INDEPENDENT_CODE is not sufficient: for an executable it passes
# -fPIE, which still allows copy relocations, and the shipped binary kept all
# 31 of them. -fPIC is the flag that removes them, for the program and the
# checks alike.
if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-fPIC)
endif()

function(workbench_warnings target)
    if (MSVC)
        # Non-ASCII text is everywhere in the sources: the Spanish table,
        # ellipses, dashes, degree signs and multiplication signs in the string
        # literals, accents in the comments. MSVC reads a source file in the
        # system code page and writes narrow literals back in it, so both halves
        # of /utf-8 are needed for the window to show those characters at all.
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
    endif()
endfunction()

set(WORKBENCH_KERNEL_SOURCES
    src/kernel/types.h
    src/kernel/mesh.h
    src/kernel/mesh.cpp
    src/kernel/shapes.h
    src/kernel/shapes.cpp
    src/kernel/joint_pattern.h
    src/kernel/joint_pattern.cpp
    src/kernel/triangulate.h
    src/kernel/triangulate.cpp
)

# Document, inference and tools: no Qt, no GL. Linked into the app and tested
# on their own.
set(WORKBENCH_MODEL_SOURCES
    src/units/units.h
    src/units/units.cpp
    src/model/camera.h
    src/model/camera.cpp
    src/model/document.h
    src/model/document.cpp
    src/model/component_geometry.h
    src/model/component_geometry.cpp
    src/model/document_render.h
    src/model/document_render.cpp
    src/model/parts.h
    src/model/parts.cpp
    src/model/nesting.h
    src/model/nesting.cpp
    src/model/cutting.h
    src/model/cutting.cpp
    src/infer/infer.h
    src/infer/infer.cpp
    src/infer/board.h
    src/infer/board.cpp
    src/tools/tools.h
    src/tools/tools_internal.h
    src/tools/tool_kind.h
    src/tools/document_controller.h
    src/tools/document_controller.cpp
    src/tools/tools_common.cpp
    src/tools/line_tool.cpp
    src/tools/rectangle_tool.cpp
    src/tools/select_tool.cpp
    src/tools/move_tool.cpp
    src/tools/mate_tool.cpp
    src/tools/eraser_tool.cpp
    src/tools/paint_tool.cpp
    src/tools/circle_tool.cpp
    src/tools/arc_tool.cpp
    src/tools/push_pull_tool.cpp
    src/tools/offset_tool.cpp
    src/tools/fillet_tool.cpp
    src/tools/router_tool.cpp
    src/tools/rotate_tool.cpp
    src/tools/scale_tool.cpp
    src/tools/tape_measure_tool.cpp
    src/tools/dimension_edit_tool.cpp
    src/tools/protractor_tool.cpp
    src/tools/text_tool.cpp
    src/tools/joint_tool.cpp
    src/tools/board_tool.cpp
    src/io/document_io.h
    src/io/document_io.cpp
    src/io/export_mesh.h
    src/io/export_mesh.cpp
    src/io/export_outline.h
    src/io/export_outline.cpp
    src/io/export_skp.h
    src/io/export_skp.cpp
    src/io/import_skp.h
    src/io/import_skp.cpp
)

# OpenSKP is vendored so `.skp` import needs no network at configure or build
# time and no SketchUp SDK. Its writer/exporters are not needed here, so the
# glTF and Fragments parts (and their dependencies) are compiled out.
set(OPENSKP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/io/third_party/openskp")
set(MINIZ_DIR "${CMAKE_CURRENT_SOURCE_DIR}/src/io/third_party/miniz")
set(OPENSKP_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/openskp_generated")
file(MAKE_DIRECTORY "${OPENSKP_GENERATED_DIR}/openskp")
set(OPENSKP_SOURCES
    ${OPENSKP_DIR}/src/codegen.cpp
    ${OPENSKP_DIR}/src/core.cpp
    ${OPENSKP_DIR}/src/create.cpp
    ${OPENSKP_DIR}/src/curves.cpp
    ${OPENSKP_DIR}/src/dae_export.cpp
    ${OPENSKP_DIR}/src/dxf_export.cpp
    ${OPENSKP_DIR}/src/earcut.cpp
    ${OPENSKP_DIR}/src/edit.cpp
    ${OPENSKP_DIR}/src/errors.cpp
    ${OPENSKP_DIR}/src/face_groups.cpp
    ${OPENSKP_DIR}/src/geometry.cpp
    ${OPENSKP_DIR}/src/glb_textures.cpp
    ${OPENSKP_DIR}/src/ifc_export.cpp
    ${OPENSKP_DIR}/src/instanced_scene.cpp
    ${OPENSKP_DIR}/src/json_export.cpp
    ${OPENSKP_DIR}/src/kmz_export.cpp
    ${OPENSKP_DIR}/src/legacy.cpp
    ${OPENSKP_DIR}/src/model.cpp
    ${OPENSKP_DIR}/src/obj_export.cpp
    ${OPENSKP_DIR}/src/observability.cpp
    ${OPENSKP_DIR}/src/pages_dimensions.cpp
    ${OPENSKP_DIR}/src/parser.cpp
    ${OPENSKP_DIR}/src/ply_export.cpp
    ${OPENSKP_DIR}/src/scene.cpp
    ${OPENSKP_DIR}/src/stl_export.cpp
    ${OPENSKP_DIR}/src/tlv.cpp
    ${OPENSKP_DIR}/src/transforms.cpp
    ${OPENSKP_DIR}/src/triangulator.cpp
    ${OPENSKP_DIR}/src/vff.cpp
    ${MINIZ_DIR}/miniz.c
    ${MINIZ_DIR}/miniz_tdef.c
    ${MINIZ_DIR}/miniz_tinfl.c
    ${MINIZ_DIR}/miniz_zip.c
)
add_library(OpenSkp STATIC ${OPENSKP_SOURCES})
add_library(OpenSkp::OpenSkp ALIAS OpenSkp)
include(GenerateExportHeader)
generate_export_header(OpenSkp
    EXPORT_FILE_NAME "${OPENSKP_GENERATED_DIR}/openskp/export.hpp"
)
target_compile_features(OpenSkp PUBLIC cxx_std_17)
target_compile_definitions(OpenSkp PUBLIC
    OPENSKP_ENABLE_GLTF=0
    OPENSKP_ENABLE_FRAGMENTS=0
    OPENSKP_STATIC_DEFINE
)
if (MSVC)
    target_compile_definitions(OpenSkp PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
target_include_directories(OpenSkp SYSTEM PUBLIC
    "${OPENSKP_DIR}/include"
    "${OPENSKP_GENERATED_DIR}"
)
target_include_directories(OpenSkp PRIVATE
    "${OPENSKP_DIR}/src"
    "${OPENSKP_DIR}/third_party/stb"
    "${MINIZ_DIR}"
)

# The kernel and the model are static libraries built once and linked into the
# program and every check. Before this, each target listed the same sources, so
# a clean build compiled the kernel and the model eight times over.
add_library(wb_kernel STATIC ${WORKBENCH_KERNEL_SOURCES})
add_library(wb::kernel ALIAS wb_kernel)
target_include_directories(wb_kernel PUBLIC src)
target_link_libraries(wb_kernel PUBLIC wb_profile)
workbench_warnings(wb_kernel)

# `kernel/types.h` includes glm, so the include path has to be public: every
# consumer of a kernel header needs it.
if (glm_FOUND)
    target_link_libraries(wb_kernel PUBLIC glm::glm)
else()
    find_path(GLM_INCLUDE_DIR glm/glm.hpp REQUIRED)
    target_include_directories(wb_kernel PUBLIC ${GLM_INCLUDE_DIR})
endif()

add_library(wb_model STATIC ${WORKBENCH_MODEL_SOURCES})
add_library(wb::model ALIAS wb_model)
target_include_directories(wb_model PUBLIC src)
target_link_libraries(wb_model PUBLIC wb_kernel wb_profile PRIVATE OpenSkp)
workbench_warnings(wb_model)

set(WORKBENCH_SOURCES
    src/main.cpp
    src/ui/MainWindow.h
    src/ui/MainWindow.cpp
    src/ui/StartWindow.h
    src/ui/StartWindow.cpp
    src/ui/ProjectLibrary.h
    src/ui/ProjectLibrary.cpp
    src/ui/PartsDocument.h
    src/ui/PartsDocument.cpp
    src/ui/Kerf.h
    src/ui/Kerf.cpp
    src/ui/SheetLayoutWindow.h
    src/ui/SheetLayoutWindow.cpp
    src/ui/StockLayoutWindow.h
    src/ui/StockLayoutWindow.cpp
    src/ui/LayoutWindow.h
    src/ui/LayoutWindow.cpp
    src/ui/PropertiesPanel.h
    src/ui/PropertiesPanel.cpp
    src/ui/ToolGuideDialog.h
    src/ui/ToolGuideDialog.cpp
    src/ui/CollectionsPanel.h
    src/ui/CollectionsPanel.cpp
    src/ui/ScenesPanel.h
    src/ui/ScenesPanel.cpp
    src/ui/FinishPanel.h
    src/ui/FinishPanel.cpp
    src/ui/JointsPanel.h
    src/ui/JointsPanel.cpp
    src/ui/BoardsPanel.h
    src/ui/BoardsPanel.cpp
    src/ui/RouterPanel.h
    src/ui/RouterPanel.cpp
    src/ui/PreferencesDialog.h
    src/ui/PreferencesDialog.cpp
    src/ui/Language.h
    src/ui/Language.cpp
    src/ui/SpanishText.cpp
    src/ui/AppStyle.h
    src/ui/AppStyle.cpp
    src/ui/LucideIcons.h
    src/ui/LucideIcons.cpp
    src/render/Overlay.h
    src/render/JointLabels.h
    src/render/JointLabels.cpp
    src/render/Grid.h
    src/render/Grid.cpp
    src/render/MeshRenderer.h
    src/render/MeshRenderer.cpp
    src/render/MaterialPreview.h
    src/render/MaterialPreview.cpp
    src/render/RouterCues.h
    src/render/RouterCues.cpp
    src/render/Viewport.h
    src/render/Viewport.cpp
)

qt_add_executable(workbench ${WORKBENCH_SOURCES})
# The images the program carries at runtime. The start window reads its logo
# from the resource system, so anything that builds that window needs them too —
# a check without them renders a blank tile and sees nothing.
set(WORKBENCH_IMAGE_RESOURCES
    docs/images/logo-mark.png     # the bare mark, for the start window and About
    docs/images/logo_03.png       # the mark on its white tile, for the window icon
)
qt_add_resources(workbench "workbench_logo"
    PREFIX "/"
    FILES ${WORKBENCH_IMAGE_RESOURCES}
)

# The Tool Guide's animated tool demos. Bundled like the logo so an installed
# program carries everything it shows.
set(WORKBENCH_GUIDE_RESOURCES
    resources/guide/arc.gif
    resources/guide/circle.gif
    resources/guide/eraser.gif
    resources/guide/fillet.gif
    resources/guide/joint.gif
    resources/guide/line.gif
    resources/guide/look_around.gif
    resources/guide/move.gif
    resources/guide/offset.gif
    resources/guide/orbit.gif
    resources/guide/paint.gif
    resources/guide/polygon.gif
    resources/guide/position_camera.gif
    resources/guide/protractor.gif
    resources/guide/pushpull.gif
    resources/guide/rectangle.gif
    resources/guide/rotate.gif
    resources/guide/scale.gif
    resources/guide/select.gif
    resources/guide/tape.gif
    resources/guide/text.gif
    resources/guide/view.gif
    resources/guide/walk.gif
    resources/guide/board_stock.gif
    resources/guide/groups_components.gif
    resources/guide/joint_dado.gif
    resources/guide/joint_dovetail.gif
    resources/guide/joint_groove.gif
    resources/guide/joint_half_lap.gif
    resources/guide/joint_pattern_box.gif
    resources/guide/joint_pattern_dovetails.gif
    resources/guide/joint_rabbet.gif
    resources/guide/materials.gif
    resources/guide/router_chamfer.gif
    resources/guide/router_rabbet.gif
    resources/guide/router_roundover.gif
)
qt_add_resources(workbench "workbench_guide"
    PREFIX "/"
    FILES ${WORKBENCH_GUIDE_RESOURCES}
)
workbench_warnings(workbench)

# Mark the GUI target as a Windows application rather than a console
# application, so launching the installed program does not open a terminal.
# The executable also carries the icon resource: Windows reads the icon of a
# file, a Start-menu entry or a pinned shortcut from the .exe itself, so
# setWindowIcon() alone leaves them showing the default application icon.
if (WIN32)
    set_target_properties(workbench PROPERTIES WIN32_EXECUTABLE TRUE)
    set(WORKBENCH_RESOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/resources/windows")
    target_sources(workbench PRIVATE ${WORKBENCH_RESOURCE_DIR}/workbench.rc)
    # The .rc names its icon by a bare file name. windres resolves that against
    # the .rc's own directory, but rc.exe resolves it against the working
    # directory, which is the build tree, so the directory is handed over
    # explicitly and both compilers find the file.
    set_source_files_properties(${WORKBENCH_RESOURCE_DIR}/workbench.rc
        PROPERTIES INCLUDE_DIRECTORIES ${WORKBENCH_RESOURCE_DIR})
endif()

target_include_directories(workbench PRIVATE src)
target_compile_definitions(workbench PRIVATE WORKBENCH_VERSION="${PROJECT_VERSION}")

target_link_libraries(workbench PRIVATE
    Qt6::Widgets
    Qt6::OpenGL
    Qt6::OpenGLWidgets
    OpenGL::GL
    wb_model
    wb_profile
)

# ---------------------------------------------------------------------------
# Release surface: `cmake --install build` puts the program and its documents
# where the platform expects them, and `cpack` builds a relocatable archive.
# The program itself needs nothing installed beside it (no resources, no
# plugins, no data files), so the rules stay this short.
# ---------------------------------------------------------------------------
include(GNUInstallDirs)
install(TARGETS workbench
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
install(FILES LICENSE
    DESTINATION ${CMAKE_INSTALL_DOCDIR}
)
install(FILES
    docs/USER_GUIDE.md
    DESTINATION ${CMAKE_INSTALL_DOCDIR}/docs
)

# Linux desktop integration. The window icon set at startup only reaches the
# X11 title bar; the application menu, the dock and a Wayland session find an
# icon through a desktop entry and the icon theme beside it, so both are
# installed under their standard names.
if (UNIX AND NOT APPLE)
    install(FILES resources/linux/workbench.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
    )
    # The document type the desktop entry names, so a .wb file is known to the
    # system and the Open With menu has something to offer. A package or a
    # session runs update-mime-database and update-desktop-database; a bare
    # `cmake --install` cannot, so it lays the files down for the next update.
    install(FILES resources/linux/workbench.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages
    )
    foreach (icon_size 32 48 64 128 256)
        install(FILES
            resources/linux/icons/hicolor/${icon_size}x${icon_size}/apps/workbench.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${icon_size}x${icon_size}/apps
        )
    endforeach()
endif()

set(CPACK_PACKAGE_NAME "Workbench")
set(CPACK_PACKAGE_VENDOR "GanPB")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "A native desktop 3D sketching tool")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/GanPB/workbench")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "GanPB")
set(CPACK_DEBIAN_PACKAGE_SECTION "graphics")

if (WIN32)
    # The program is linked against Qt dynamically, so an executable copied to
    # another machine has no platform plugin and no DLLs beside it. The deploy
    # script runs windeployqt during `cmake --install`, which is the tree CPack
    # turns into the installer: bin/workbench.exe plus the Qt runtime and the
    # platforms plugin it needs.
    # Qt 6.4 spells the output argument FILENAME_VARIABLE; 6.5 renamed it to
    # OUTPUT_SCRIPT. The project supports 6.4, so both spellings are handled.
    if (Qt6_VERSION VERSION_LESS "6.5")
        qt_generate_deploy_app_script(
            TARGET workbench
            FILENAME_VARIABLE workbench_deploy_script
            NO_UNSUPPORTED_PLATFORM_ERROR
        )
    else()
        qt_generate_deploy_app_script(
            TARGET workbench
            OUTPUT_SCRIPT workbench_deploy_script
            NO_UNSUPPORTED_PLATFORM_ERROR
        )
    endif()
    install(SCRIPT ${workbench_deploy_script})

    # A real installer rather than an archive: Start-menu entry, Add/Remove
    # Programs registration and an uninstaller come with the NSIS generator.
    # `makensis` must be on PATH (choco install nsis).
    set(CPACK_GENERATOR "NSIS;ZIP")
    # The display name is what Add/Remove Programs shows; the package name stays
    # "Workbench" so an update replaces an earlier install instead of sitting
    # beside it, and so the artefact names and the install directory do not move.
    set(CPACK_NSIS_DISPLAY_NAME "Workbench 3D")
    set(CPACK_NSIS_PACKAGE_NAME "Workbench")
    set(CPACK_NSIS_INSTALL_ROOT "$PROGRAMFILES64")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_MODIFY_PATH OFF)
    set(CPACK_NSIS_URL_INFO_ABOUT "${CPACK_PACKAGE_HOMEPAGE_URL}")
    # The binary installs to bin/, so the shortcut names that path rather than
    # the install root CPACK_PACKAGE_EXECUTABLES would assume.
    set(CPACK_NSIS_CREATE_ICONS_EXTRA
        "CreateShortCut '$SMPROGRAMS\\Workbench.lnk' '$INSTDIR\\bin\\workbench.exe'")
    set(CPACK_NSIS_DELETE_ICONS_EXTRA
        "Delete '$SMPROGRAMS\\Workbench.lnk'")

    # The document type, so double-clicking a .wb file opens Workbench and the
    # extension has its own icon taken from the executable. The installer
    # elevates, so HKCR is the machine-wide HKEY_LOCAL_MACHINE\Software\Classes;
    # the uninstaller takes both keys away again.
    set(CPACK_NSIS_EXTRA_INSTALL_COMMANDS [=[
        WriteRegStr HKCR ".wb" "" "Workbench.Document"
        WriteRegStr HKCR "Workbench.Document" "" "Workbench 3D document"
        WriteRegStr HKCR "Workbench.Document\DefaultIcon" "" "$INSTDIR\bin\workbench.exe,0"
        WriteRegStr HKCR "Workbench.Document\shell\open\command" "" '"$INSTDIR\bin\workbench.exe" "%1"'
    ]=])
    set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS [=[
        DeleteRegKey HKCR "Workbench.Document"
        DeleteRegKey HKCR ".wb"
    ]=])

    # CPack writes these values as quoted `set()` arguments in CPackConfig.cmake.
    # Escape their NSIS backslashes and quotes for that intermediate CMake file;
    # otherwise CPack's config parser treats paths like `\Workbench` as invalid
    # escapes, and the embedded registry quotes terminate the value early.
    foreach(_nsis_setting IN ITEMS
            CPACK_NSIS_CREATE_ICONS_EXTRA
            CPACK_NSIS_DELETE_ICONS_EXTRA
            CPACK_NSIS_EXTRA_INSTALL_COMMANDS
            CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS)
        string(REPLACE [[\]] [[\\]] ${_nsis_setting} "${${_nsis_setting}}")
        string(REPLACE [["]] [[\"]] ${_nsis_setting} "${${_nsis_setting}}")
    endforeach()
else()
    # A portable tarball works everywhere; `cpack -G DEB` (or any other
    # generator) can be asked for explicitly where the platform supports it.
    set(CPACK_GENERATOR "TGZ")
endif()
include(CPack)

# ---------------------------------------------------------------------------
# Headless render check. Draws the viewport's grid into an offscreen
# framebuffer and asserts the result, so the renderer can be verified on a
# machine with no display server.
# ---------------------------------------------------------------------------
include(CTest)
if (BUILD_TESTING)
    add_executable(render_smoke
        tests/render_smoke.cpp
        src/render/Overlay.h
        src/render/Grid.h
        src/render/Grid.cpp
        src/render/MeshRenderer.h
        src/render/MeshRenderer.cpp
        src/render/RouterCues.h
        src/render/RouterCues.cpp
    )
    target_link_libraries(render_smoke PRIVATE
        Qt6::Gui Qt6::OpenGL OpenGL::GL wb_model wb_profile)
    workbench_warnings(render_smoke)

    add_test(NAME render_smoke COMMAND render_smoke)
    set_tests_properties(render_smoke PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    )

    # Camera maths needs no window and no GL context at all.
    add_executable(camera_test tests/camera_test.cpp)
    target_link_libraries(camera_test PRIVATE wb_model)
    workbench_warnings(camera_test)

    add_test(NAME camera_test COMMAND camera_test)

    # Geometry kernel: no Qt, no GL, no window.
    add_executable(kernel_test tests/kernel_test.cpp)
    target_link_libraries(kernel_test PRIVATE wb_kernel)
    workbench_warnings(kernel_test)

    add_test(NAME kernel_test COMMAND kernel_test)

    # Drawing tools and inference: state machines and snapping, still no window.
    # The tests are split by tool family; tools_test.cpp holds main().
    add_executable(tools_test
        tests/tools_test.cpp
        tests/tools_test_draw.cpp
        tests/tools_test_pushpull.cpp
        tests/tools_test_eraser.cpp
        tests/tools_test_select.cpp
        tests/tools_test_move.cpp
        tests/tools_test_measure.cpp
        tests/tools_test_components.cpp
        tests/tools_test_joint.cpp
        tests/tools_test_board.cpp
        tests/tools_test_cancel.cpp
        tests/tools_test_misc.cpp)
    target_link_libraries(tools_test PRIVATE wb_model)
    target_compile_definitions(tools_test PRIVATE
        WORKBENCH_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    workbench_warnings(tools_test)

    add_test(NAME tools_test COMMAND tools_test)

    # Document save/load: plain text in, plain text out, no Qt or GL.
    add_executable(io_test tests/io_test.cpp)
    target_link_libraries(io_test PRIVATE wb_model OpenSkp)
    workbench_warnings(io_test)

    add_test(NAME io_test COMMAND io_test)

    # Parts reading: groups and components grouped into parts with their size
    # and material. No window and no GL.
    add_executable(parts_test tests/parts_test.cpp)
    target_link_libraries(parts_test PRIVATE wb_model)
    workbench_warnings(parts_test)

    add_test(NAME parts_test COMMAND parts_test)

    # Long-stock cutting plan: best-fit decreasing with kerf and on-hand
    # classification. No window and no GL.
    add_executable(cutting_test tests/cutting_test.cpp)
    target_link_libraries(cutting_test PRIVATE wb_model)
    workbench_warnings(cutting_test)

    add_test(NAME cutting_test COMMAND cutting_test)

    # The interface language: a table lookup, Qt's core only, no window.
    add_executable(language_test
        tests/language_test.cpp
        src/ui/Language.h
        src/ui/Language.cpp
        src/ui/SpanishText.cpp
    )
    target_include_directories(language_test PRIVATE src)
    target_compile_definitions(language_test PRIVATE
        WORKBENCH_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(language_test PRIVATE Qt6::Core)
    workbench_warnings(language_test)

    add_test(NAME language_test COMMAND language_test)

    # Unit parsing and formatting: pure string/number work.
    add_executable(units_test
        tests/units_test.cpp
        src/units/units.h
        src/units/units.cpp
    )
    target_include_directories(units_test PRIVATE src)
    workbench_warnings(units_test)

    add_test(NAME units_test COMMAND units_test)

    # The two costs that used to follow the whole document rather than the
    # screen: adding a face and picking one. Loose ceilings, so a slow machine
    # passes and a return to scanning everything per call does not.
    add_executable(perf_test tests/perf_test.cpp)
    target_link_libraries(perf_test PRIVATE wb_model)
    workbench_warnings(perf_test)

    add_test(NAME perf_test COMMAND perf_test)

    # Seeded randomized modelling sequences: draw, split, push/pull, erase,
    # heal, undo and redo, validating the mesh and the render mesh at each step.
    add_executable(fuzz_test tests/fuzz_test.cpp)
    target_link_libraries(fuzz_test PRIVATE wb_model)
    workbench_warnings(fuzz_test)

    add_test(NAME fuzz_test COMMAND fuzz_test)

    # The shell itself: building MainWindow and opening a document. The viewport
    # only makes its GL context when the window is shown, so this needs no
    # display, and it is the one check that runs the window's own wiring — a
    # status message raised while the preferences load once reached a label that
    # did not exist yet, and every start crashed (docs/STATUS.md, session 135).
    set(WORKBENCH_SHELL_SOURCES ${WORKBENCH_SOURCES})
    list(REMOVE_ITEM WORKBENCH_SHELL_SOURCES src/main.cpp)
    add_executable(ui_test tests/ui_test.cpp ${WORKBENCH_SHELL_SOURCES})
    qt_add_resources(ui_test "workbench_logo"
        PREFIX "/"
        FILES ${WORKBENCH_IMAGE_RESOURCES}
    )
    qt_add_resources(ui_test "workbench_guide"
        PREFIX "/"
        FILES ${WORKBENCH_GUIDE_RESOURCES}
    )
    target_include_directories(ui_test PRIVATE src)
    target_compile_definitions(ui_test PRIVATE WORKBENCH_VERSION="${PROJECT_VERSION}")
    target_link_libraries(ui_test PRIVATE
        Qt6::Widgets
        Qt6::OpenGL
        Qt6::OpenGLWidgets
        OpenGL::GL
        wb_model
    )
    workbench_warnings(ui_test)

    add_test(NAME ui_test COMMAND ui_test)
    set_tests_properties(ui_test PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )

    # The shell, rendered: the start window, the main window and a preferences
    # page, written as PNGs. Without a golden under tests/screenshots it just
    # writes them, and CI keeps them as an artifact; a golden that is committed
    # turns the same run into a comparison.
    add_executable(screenshot_check tests/screenshot_check.cpp ${WORKBENCH_SHELL_SOURCES})
    qt_add_resources(screenshot_check "workbench_logo"
        PREFIX "/"
        FILES ${WORKBENCH_IMAGE_RESOURCES}
    )
    qt_add_resources(screenshot_check "workbench_guide"
        PREFIX "/"
        FILES ${WORKBENCH_GUIDE_RESOURCES}
    )
    target_include_directories(screenshot_check PRIVATE src)
    target_compile_definitions(screenshot_check PRIVATE
        WORKBENCH_VERSION="${PROJECT_VERSION}"
        WORKBENCH_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(screenshot_check PRIVATE
        Qt6::Widgets
        Qt6::OpenGL
        Qt6::OpenGLWidgets
        OpenGL::GL
        wb_model
    )
    workbench_warnings(screenshot_check)

    # Dev-only: renders the real tool windows offscreen into the frames the
    # Tool Guide's window demos are built from (resources/guide/assemble_guide_gifs.py).
    add_executable(guide_capture tools/guide_capture.cpp ${WORKBENCH_SHELL_SOURCES})
    target_include_directories(guide_capture PRIVATE src)
    target_compile_definitions(guide_capture PRIVATE
        WORKBENCH_VERSION="${PROJECT_VERSION}"
        WORKBENCH_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    )
    target_link_libraries(guide_capture PRIVATE
        Qt6::Widgets
        Qt6::OpenGL
        Qt6::OpenGLWidgets
        OpenGL::GL
        wb_model
    )
    workbench_warnings(guide_capture)

    # Dev-only: routes two adjacent edges with every bit and reports free
    # half-edges at the shared corner. docs/ROUTER_CORNERS.md explains it.
    add_executable(router_corner_probe tools/router_corner_probe.cpp)
    target_include_directories(router_corner_probe PRIVATE src)
    target_link_libraries(router_corner_probe PRIVATE wb_model)
    workbench_warnings(router_corner_probe)

    add_test(NAME screenshot_check COMMAND screenshot_check)
    set_tests_properties(screenshot_check PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    )

    # The same render at a device pixel ratio of 2. It is the check for the
    # scaled display the startup tile used to soften on, and it writes its own
    # @2x images so the two runs never share a golden.
    add_test(NAME screenshot_check_2x COMMAND screenshot_check)
    set_tests_properties(screenshot_check_2x PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=2"
        WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
    )

    # CTest's own default is 25 minutes per test, which a hang spends before the
    # job can report anything, and this property outranks ctest's --timeout, so
    # the number has to be right here. Three is far above every test's real cost
    # (the whole suite is under a minute here, and the slowest is perf_test, which
    # is a few seconds even under the sanitizers) and short enough that three hung
    # checks cost nine minutes instead of thirty.
    foreach(_test
            render_smoke camera_test kernel_test tools_test io_test parts_test cutting_test
            language_test units_test perf_test fuzz_test ui_test screenshot_check
            screenshot_check_2x)
        if(TEST ${_test})
            set_tests_properties(${_test} PROPERTIES TIMEOUT 180)
        endif()
    endforeach()
endif()

