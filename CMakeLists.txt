cmake_minimum_required(VERSION 3.24)
project(curvy VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

enable_testing()

option(CURVY_GUI_AUTOMATION "Build curvy with newui's automation server" ON)

# Fetch the submodules on first configure (a fresh clone or worktree has them empty).
find_package(Git QUIET)
if(NOT EXISTS "${CMAKE_SOURCE_DIR}/3rdparty/newui/CMakeLists.txt" OR NOT EXISTS "${CMAKE_SOURCE_DIR}/3rdparty/jitnodes/CMakeLists.txt")
    if(NOT GIT_FOUND)
        message(FATAL_ERROR "3rdparty submodules are missing and git was not found: run 'git submodule update --init --recursive'")
    endif()
    message(STATUS "Fetching submodules (git submodule update --init --recursive)")
    execute_process(COMMAND "${GIT_EXECUTABLE}" submodule update --init --recursive
                    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}" RESULT_VARIABLE CURVY_SUBMODULE_RESULT)
    if(NOT CURVY_SUBMODULE_RESULT EQUAL 0)
        message(FATAL_ERROR "git submodule update failed (${CURVY_SUBMODULE_RESULT})")
    endif()
endif()

# newui is a full application framework; only the libraries curvy links are built from it.
# It also provides the one asmjit (embedded in Blend2D) and the json5 header that jitnodes uses.
add_subdirectory(3rdparty/newui EXCLUDE_FROM_ALL)

include(cmake/jitnodes.cmake)
include(cmake/python.cmake)

# Everything but main() is one library, shared by the app and its unit tests.
# Lexing and highlighting (copied from cpp_codetools: the base lexer and highlighter, plus a Python lexer added here). Standard library only.
add_library(lex STATIC
    3rdparty/lex/src/lexer_base.cpp
    3rdparty/lex/src/highlight.cpp
    3rdparty/lex/src/python_lexer.cpp
    3rdparty/lex/src/python_language.cpp)
target_include_directories(lex PUBLIC 3rdparty/lex/include)
target_compile_features(lex PUBLIC cxx_std_17)

add_library(curvy_core STATIC
    src/canvasview.cpp
    src/artworkpainter.cpp
    src/commandregistry.cpp
    src/keyboardpage.cpp
    src/commandpalette.cpp
    src/keymap.cpp
    src/geometrytable.cpp
    src/colorpickercard.cpp
    src/rampmodel.cpp
    src/teststrokes.cpp
    src/strokepreview.cpp
    src/generatorpreview.cpp
    src/rampcurveview.cpp
    src/rampeditorcard.cpp
    src/colorwheel.cpp
    src/graphcrumbs.cpp
    src/docklayout.cpp
    src/paletteextract.cpp
    src/paletteimagedialog.cpp
    src/paletteimagemodel.cpp
    src/swatchimport.cpp
    src/swatchestab.cpp
    src/assetmanagermodel.cpp
    src/assetlist.cpp
    src/assetmanagerpanel.cpp
    src/assetpropertiesdialog.cpp
    src/assetpropertiessession.cpp
    src/swatchpalettes.cpp
    src/swatchstrip.cpp
    src/swatchpalettecontroller.cpp
    src/nodepanel.cpp
    src/transformpanel.cpp
    src/selectionmodel.cpp
    src/shapegeometry.cpp
    src/graphoverviews.cpp
    src/numberscrubber.cpp
    src/graphview.cpp
    src/pointtable.cpp
    src/sketchnodes.cpp
    src/rendernode.cpp
    src/radialmenu.cpp
    src/workspacemodel.cpp
    src/newdocumentmodel.cpp
    src/units.cpp
    src/rulers.cpp
    src/rulerview.cpp
    src/guidedrag.cpp
    src/newdocumentdialog.cpp
    src/pagepreview.cpp
    src/workspacecontroller.cpp
    src/timelineview.cpp
    src/timelineruler.cpp
    src/timelinescale.cpp
    src/timelinerows.cpp
    src/previewpanel.cpp
    src/xsheetpanel.cpp
    src/timelinecurves.cpp
    src/timelinelanes.cpp
    src/timelinepanel.cpp
    src/keydiamond.cpp
    src/keystate.cpp
    src/timelinecontroller.cpp
    src/commandscontroller.cpp
    src/panelscontroller.cpp
    src/documentscontroller.cpp
    src/settingscontroller.cpp
    src/canvasinputcontroller.cpp
    src/ringscontroller.cpp
    src/graphcontroller.cpp
    src/librarycontroller.cpp
    src/assetscontroller.cpp
    src/scriptingcontroller.cpp
    src/swatchescontroller.cpp
    src/documentpanel.cpp
    src/panelframe.cpp
    src/paneldock.cpp
    src/popupmenu.cpp
    src/panel.cpp
    src/settings.cpp
    src/settingsdialog.cpp
    src/graphdocument.cpp
    src/appearancenode.cpp
    src/objectnode.cpp
    src/sketchobjects.cpp
    src/sketchdocument.cpp
    src/backgroundtask.cpp
    src/taskcenter.cpp
    src/messagelog.cpp
    src/activitycontroller.cpp
    src/activitypanel.cpp
    src/scriptconsole.cpp
    src/assetevents.cpp
    src/pythonnodetrust.cpp
    src/scriptmodule.cpp
    src/pyconsolepanel.cpp
    src/codelanguage.cpp
    src/codeeditorview.cpp
    src/scripteditorpanel.cpp
    src/pythonhighlight.cpp
    src/wranglecheck.cpp
    src/wranglehighlight.cpp
    src/utf8.cpp
    src/editorfonts.cpp
    src/marquee.cpp
    src/tool.cpp
    src/selecttool.cpp
    src/tracelayer.cpp
    src/snapper.cpp
    src/perspectiverig.cpp
    src/perspectivegizmo.cpp
    src/perspectivepicker.cpp
    src/traceperspectivetool.cpp
    src/tracelinetool.cpp
    src/tracepolylinetool.cpp
    src/curvefit.cpp
    src/freehandtool.cpp
    src/scattershapes.cpp
    src/inputattributes.cpp
    src/strokerecorder.cpp
    src/strokeproxy.cpp
    src/strokesession.cpp
    src/librarydocument.cpp
    src/userassetlibrary.cpp
    src/documentstats.cpp
    src/renderjob.cpp
    src/curvycli.cpp
    src/tracearctool.cpp
    src/sizetext.cpp
    src/traceimage.cpp
    src/traceimagetool.cpp
    src/tracedimensions.cpp
    src/tracedimensiontool.cpp
    src/tracerecttool.cpp
    src/traceselecttool.cpp
    src/snaptool.cpp
    src/dimensions.cpp
    src/dimensionoverlay.cpp
    src/tooloptionscard.cpp
    src/tooloptionsform.cpp
    src/tooloptionspanel.cpp
    src/shapetable.cpp
    src/selectpanel.cpp
    src/tooloptionsview.cpp
)

target_include_directories(curvy_core PUBLIC include)
target_include_directories(curvy_core PRIVATE src)
target_compile_definitions(curvy_core PUBLIC CURVY_VERSION="${PROJECT_VERSION}")
target_link_libraries(curvy_core PUBLIC newui lex jitnodes::jitnodes jitnodesPython pybind11::embed zlib_static windowscodecs ole32)

if(CURVY_GUI_AUTOMATION)
    target_link_libraries(curvy_core PUBLIC newui_automation)
    target_compile_definitions(curvy_core PUBLIC CURVY_GUI_AUTOMATION)
endif()

add_executable(curvy src/main.cpp)
target_link_libraries(curvy PRIVATE curvy_core)
curvyCopyPython(curvy)
target_compile_definitions(curvy PRIVATE CURVY_PYTHON_HOME="${CURVY_PYTHON_HOME}")

# Headless render of a document's output node (docs/curvy-cli.md). curvy_core links Python, so its DLLs go next to this exe too.
add_executable(curvyCli src/curvyclimain.cpp)
target_link_libraries(curvyCli PRIVATE curvy_core)
curvyCopyPython(curvyCli)

# newui_add_reflectgen_output() reads these from the scope ReflectGen.cmake was included in (newui's).
set(NEWUI_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/newui)
set(NEWUI_REFLECTGEN_DIR ${NEWUI_ROOT}/tools/reflectgen)
set(NEWUI_REFLECTGEN_LIB_DIR ${NEWUI_ROOT}/tools/reflectgen_lib)
set(NEWUI_REFLECTGEN_PYTHON ${NEWUI_REFLECTGEN_DIR}/.venv/Scripts/python.exe)
set(NEWUI_REFLECTGEN_SCAN_DIRS ${NEWUI_ROOT}/include/newui)
set(NEWUI_REFLECTGEN_BASE_INCLUDE_DIRS
    ${NEWUI_ROOT}/include
    ${CMAKE_BINARY_DIR}/3rdparty/newui/include
    ${NEWUI_ROOT}/3rdparty/json5/include
    ${NEWUI_ROOT}/3rdparty/blend2d)

# Generates registerCurvyReflection() for curvy's reflected classes (CanvasView, GradientBar, ...) so
# curvy.newui can name them as "type"; main() calls it after newui's own registerReflectionData().
# Only the headers directly in include/curvy are scanned (the io/ subfolder is left out); reflectgen takes files as well as directories.
file(GLOB CURVY_REFLECT_HEADERS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/include/curvy/*.h)
newui_add_reflectgen_output(curvy_core
    SCAN_DIRS ${CURVY_REFLECT_HEADERS}
    INCLUDE_DIRS ${CMAKE_CURRENT_SOURCE_DIR}/include ${CMAKE_CURRENT_SOURCE_DIR}/3rdparty/jitnodes/include
    REGISTER_FUNCTION registerCurvyReflection)
# The function only tracks headers it finds by globbing a directory; the files above are not one, so say what the output depends on.
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/curvy_core_reflection_generated.cpp APPEND DEPENDS ${CURVY_REFLECT_HEADERS})

# UI classes must be views (docs/view-ownership-plan.md), events are Delegates, text converts as UTF-8 and includes keep to the
# layers (docs/cleanup-plan.md, docs/reorganize-plan.md): fails the build on anything new that breaks one of the rules.
set(CURVY_VIEW_CHECK_STAMP ${CMAKE_CURRENT_BINARY_DIR}/checkViewOwnership.stamp)
file(GLOB_RECURSE CURVY_CHECK_FILES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/include/curvy/*.h ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
add_custom_command(OUTPUT ${CURVY_VIEW_CHECK_STAMP}
    COMMAND ${NEWUI_REFLECTGEN_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/tools/checkViewOwnership.py
            --newui ${NEWUI_ROOT}/include/newui --headers ${CMAKE_CURRENT_SOURCE_DIR}/include/curvy
            --sources ${CMAKE_CURRENT_SOURCE_DIR}/src --stamp ${CURVY_VIEW_CHECK_STAMP}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/checkViewOwnership.py ${CURVY_CHECK_FILES}
    COMMENT "Checking that UI classes are views"
    VERBATIM)
add_custom_target(checkViewOwnership DEPENDS ${CURVY_VIEW_CHECK_STAMP})
add_dependencies(curvy_core checkViewOwnership)

newui_add_resources(curvy "${CMAKE_CURRENT_SOURCE_DIR}/Resources")

# Distribution: cmake --install <build dir> --prefix <folder> makes a folder that runs on its own (see docs/py-curvy-module.md, "Bundled Python").
install(TARGETS curvy RUNTIME DESTINATION .)
install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/Resources DESTINATION .)
curvyInstallPython()
# The compiler's own runtime DLLs next to the exe (app-local), so the machine needs no Visual C++ redistributable.
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
set(CMAKE_INSTALL_UCRT_LIBRARIES OFF)
include(InstallRequiredSystemLibraries)

# Unit tests: GoogleTest only, run curvyTests directly (no ctest). The window layouts load from Resources next to the exe.
file(GLOB CURVY_TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp)
add_executable(curvyTests ${CURVY_TEST_SOURCES})
target_include_directories(curvyTests PRIVATE src)
target_link_libraries(curvyTests PRIVATE curvy_core GTest::gtest_main)
curvyCopyPython(curvyTests)
target_compile_definitions(curvyTests PRIVATE PYTHON_HOME_DIR="${CURVY_PYTHON_HOME}")
newui_add_resources(curvyTests "${CMAKE_CURRENT_SOURCE_DIR}/Resources")
