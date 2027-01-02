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
    src/ui/canvas/canvasview.cpp
    src/document/artworkpainter.cpp
    src/document/gradient.cpp
    src/document/functionpaint.cpp
    src/document/gradientpoints.cpp
    src/document/gradientedit.cpp
    src/document/paintcolumns.cpp
    src/services/commandregistry.cpp
    src/ui/dialogs/keyboardpage.cpp
    src/ui/workspace/commandpalette.cpp
    src/services/keymap.cpp
    src/services/nodecatalogue.cpp
    src/services/nodesearch.cpp
    src/services/ringset.cpp
    src/services/ringdesignmodel.cpp
    src/services/scrubset.cpp
    src/services/scrubdesignmodel.cpp
    src/ui/workspace/ringdesigner.cpp
    src/ui/workspace/scrubdesigner.cpp
    src/ui/dialogs/ringspage.cpp
    src/ui/dialogs/scrubspage.cpp
    src/ui/graph/geometrytable.cpp
    src/ui/swatches/colorpickercard.cpp
    src/ui/swatches/rampmodel.cpp
    src/document/imagenode.cpp
    src/document/picture.cpp
    src/document/sketchpictures.cpp
    src/document/teststrokes.cpp
    src/document/strokepreview.cpp
    src/ui/assets/generatorpreview.cpp
    src/ui/swatches/rampcurveview.cpp
    src/ui/swatches/gradientbar.cpp
    src/ui/swatches/rampeditorcard.cpp
    src/ui/widgets/colorwheel.cpp
    src/ui/graph/graphcrumbs.cpp
    src/ui/workspace/docklayout.cpp
    src/document/paletteextract.cpp
    src/ui/dialogs/paletteimagedialog.cpp
    src/ui/dialogs/exportcheckdialog.cpp
    src/ui/dialogs/exportoptionsdialog.cpp
    src/ui/dialogs/pdfpagesdialog.cpp
    src/ui/dialogs/paletteimagemodel.cpp
    src/document/swatchimport.cpp
    src/ui/swatches/swatchestab.cpp
    src/ui/assets/assetmanagermodel.cpp
    src/ui/assets/assetlist.cpp
    src/ui/assets/assetmanagerpanel.cpp
    src/ui/assets/assetpropertiesdialog.cpp
    src/scripting/assetpropertiessession.cpp
    src/document/swatchpalettes.cpp
    src/ui/swatches/swatchstrip.cpp
    src/ui/swatches/swatchpalettecontroller.cpp
    src/ui/panels/nodepanel.cpp
    src/ui/panels/transformpanel.cpp
    src/document/selectionmodel.cpp
    src/document/pathpoints.cpp
    src/document/pathediting.cpp
    src/document/pathsimplify.cpp
    src/document/pathoperations.cpp
    src/document/scrubtags.cpp
    src/document/shapegeometry.cpp
    src/ui/graph/graphoverviews.cpp
    src/ui/widgets/numberscrubber.cpp
    src/ui/widgets/placeholder.cpp
    src/ui/widgets/referencemenu.cpp
    src/ui/graph/graphview.cpp
    src/ui/graph/nodebrowsercard.cpp
    src/ui/graph/nodebrowserviews.cpp
    src/ui/graph/nodeicons.cpp
    src/ui/graph/pointtable.cpp
    src/document/sketchnodes.cpp
    src/document/rendernode.cpp
    src/document/artboardnode.cpp
    src/document/sketchartboards.cpp
    src/document/cameranode.cpp
    src/document/sketchcameras.cpp
    src/document/camerasession.cpp
    src/document/floatsession.cpp
    src/document/depthplanes.cpp
    src/document/camerapicture.cpp
    src/document/planecompositor.cpp
    src/document/motionblur.cpp
    src/document/effectnodes.cpp
    src/document/flarenode.cpp
    src/document/lightnode.cpp
    src/document/scenelights.cpp
    src/document/imagechain.cpp
    src/document/sketcheffects.cpp
    src/document/sketchlights.cpp
    src/document/textlayout.cpp
    src/document/textcaret.cpp
    src/document/textnode.cpp
    src/document/textpath.cpp
    src/document/sketchtext.cpp
    src/document/sketchtextanimation.cpp
    src/document/textanimator.cpp
    src/document/sketchunseen.cpp
    src/document/artboardsession.cpp
    src/ui/workspace/radialmenu.cpp
    src/ui/workspace/workspacemodel.cpp
    src/ui/dialogs/newdocumentmodel.cpp
    src/base/contenthash.cpp
    src/base/syntaxproblem.cpp
    src/base/units.cpp
    src/base/rulers.cpp
    src/ui/canvas/rulerview.cpp
    src/ui/tools/guidedrag.cpp
    src/ui/dialogs/newdocumentdialog.cpp
    src/ui/dialogs/pagepreview.cpp
    src/ui/workspace/workspacecontroller.cpp
    src/ui/timeline/timelineview.cpp
    src/ui/timeline/timelineruler.cpp
    src/base/timelinescale.cpp
    src/document/timelinerows.cpp
    src/ui/panels/previewpanel.cpp
    src/ui/panels/sideviewpanel.cpp
    src/ui/panels/effectspanel.cpp
    src/ui/panels/fontcard.cpp
    src/ui/panels/fontstab.cpp
    src/ui/panels/imagesection.cpp
    src/ui/panels/symbolsection.cpp
    src/ui/panels/symbolspanel.cpp
    src/ui/canvas/symbolbar.cpp
    src/ui/workspace/symbolscontroller.cpp
    src/ui/panels/pointssection.cpp
    src/ui/panels/gradientsection.cpp
    src/ui/panels/textsection.cpp
    src/ui/timeline/xsheetpanel.cpp
    src/ui/timeline/animlayerlist.cpp
    src/ui/timeline/animlayerspanel.cpp
    src/ui/timeline/animlayerscontroller.cpp
    src/document/timelinecurves.cpp
    src/ui/timeline/timelinelanes.cpp
    src/ui/timeline/timelinepanel.cpp
    src/ui/widgets/keydiamond.cpp
    src/document/keystate.cpp
    src/ui/timeline/timelinecontroller.cpp
    src/ui/workspace/commandscontroller.cpp
    src/ui/workspace/panelscontroller.cpp
    src/ui/workspace/documentscontroller.cpp
    src/ui/workspace/settingscontroller.cpp
    src/ui/canvas/canvasinputcontroller.cpp
    src/ui/canvas/duplicatecontroller.cpp
    src/ui/workspace/ringscontroller.cpp
    src/ui/workspace/artboardscontroller.cpp
    src/ui/workspace/camerascontroller.cpp
    src/ui/workspace/effectscontroller.cpp
    src/ui/workspace/fontscontroller.cpp
    src/ui/workspace/textcontroller.cpp
    src/ui/workspace/pathcontroller.cpp
    src/ui/workspace/imagescontroller.cpp
    src/ui/workspace/motionblurcontroller.cpp
    src/ui/workspace/scrubscontroller.cpp
    src/ui/workspace/topbarmiddlecontroller.cpp
    src/ui/workspace/topbarmiddle.cpp
    src/ui/workspace/pathandsearch.cpp
    src/ui/workspace/dockgeometry.cpp
    src/ui/workspace/recentdocumentsview.cpp
    src/ui/workspace/recentdocumentscontroller.cpp
    src/ui/workspace/autosavecontroller.cpp
    src/ui/graph/graphcontroller.cpp
    src/ui/assets/librarycontroller.cpp
    src/ui/assets/assetscontroller.cpp
    src/ui/scripting/scriptingcontroller.cpp
    src/ui/swatches/swatchescontroller.cpp
    src/ui/panels/documentpanel.cpp
    src/ui/panels/artboardlist.cpp
    src/ui/panels/metadatatab.cpp
    src/ui/workspace/paneldock.cpp
    src/ui/workspace/popupmenu.cpp
    src/ui/workspace/panel.cpp
    src/services/settings.cpp
    src/io/drawnpictures.cpp
    src/io/fileformat.cpp
    src/io/drawingimport.cpp
    src/io/pathgeometry.cpp
    src/io/imageobject.cpp
    src/io/textobject.cpp
    src/io/pdf/fontprogram.cpp
    src/io/pdf/pdfcolor.cpp
    src/io/pdf/pdfimage.cpp
    src/io/pdf/pdfcrypt.cpp
    src/io/pdf/pdffont.cpp
    src/io/pdf/pdfformat.cpp
    src/io/pdf/pdfobjects.cpp
    src/io/pdf/pdfcalculator.cpp
    src/io/pdf/pdfshading.cpp
    src/io/pdf/pdfwrangle.cpp
    src/io/pdf/pdfwriter.cpp
    src/io/svg/svgformat.cpp
    src/io/svg/svgimage.cpp
    src/io/svg/svgsyntax.cpp
    src/io/svg/svgtext.cpp
    src/io/svg/svgtextwriter.cpp
    src/io/svg/svgwriter.cpp
    src/io/instanceshapes.cpp
    src/io/svg/svgxml.cpp
    src/ui/dialogs/settingsdialog.cpp
    src/document/graphdocument.cpp
    src/document/appearancenode.cpp
    src/document/objectnode.cpp
    src/document/sketchclipboard.cpp
    src/document/sketchobjects.cpp
    src/document/sketchoffsets.cpp
    src/document/sketchanimlayers.cpp
    src/document/sketchgroups.cpp
    src/document/sketchsymbols.cpp
    src/document/sketchreferences.cpp
    src/document/itemtransformsession.cpp
    src/document/transformtarget.cpp
    src/document/sketchdocument.cpp
    src/document/pagecopy.cpp
    src/document/pagesnapshot.cpp
    src/base/backgroundtask.cpp
    src/services/taskcenter.cpp
    src/services/messagelog.cpp
    src/services/systemstats.cpp
    src/ui/workspace/aboutcard.cpp
    src/ui/swatches/colorbutton.cpp
    src/ui/swatches/fillstrokecard.cpp
    src/ui/swatches/colorcontroller.cpp
    src/ui/workspace/activitycontroller.cpp
    src/ui/workspace/activitypanel.cpp
    src/scripting/scriptconsole.cpp
    src/scripting/assetevents.cpp
    src/scripting/pythonnodetrust.cpp
    src/scripting/scriptmodule.cpp
    src/scripting/scriptmoduleinternal.cpp
    src/scripting/scriptswatches.cpp
    src/scripting/scriptgradients.cpp
    src/scripting/scriptselection.cpp
    src/scripting/scriptobject.cpp
    src/scripting/scriptpath.cpp
    src/scripting/scriptsymbols.cpp
    src/scripting/scriptdocument.cpp
    src/scripting/scriptartboards.cpp
    src/scripting/scriptcameras.cpp
    src/scripting/scriptdocumentitems.cpp
    src/scripting/scriptdocumentshapes.cpp
    src/scripting/scriptdocumenttrace.cpp
    src/scripting/scriptdocumentanimation.cpp
    src/scripting/scriptdocumentmetadata.cpp
    src/scripting/scriptcommands.cpp
    src/scripting/scriptinput.cpp
    src/scripting/scriptrings.cpp
    src/scripting/scriptscrubs.cpp
    src/scripting/scriptactivity.cpp
    src/scripting/scriptformats.cpp
    src/scripting/scripttimeline.cpp
    src/ui/scripting/pyconsolepanel.cpp
    src/ui/scripting/codelanguage.cpp
    src/ui/scripting/codeeditorview.cpp
    src/ui/scripting/scripteditorpanel.cpp
    src/ui/scripting/pythonhighlight.cpp
    src/scripting/wranglecheck.cpp
    src/ui/scripting/wranglehighlight.cpp
    src/base/utf8.cpp
    src/base/base64.cpp
    src/base/timetext.cpp
    src/ui/scripting/editorfonts.cpp
    src/ui/tools/marquee.cpp
    src/ui/tools/tool.cpp
    src/ui/tools/selecttool.cpp
    src/ui/tools/directselecttool.cpp
    src/ui/tools/pathoverlay.cpp
    src/ui/tools/pentool.cpp
    src/ui/tools/boxhandles.cpp
    src/ui/tools/boxdragtool.cpp
    src/ui/tools/shapetool.cpp
    src/ui/tools/texteditor.cpp
    src/ui/tools/texttool.cpp
    src/ui/tools/textguides.cpp
    src/ui/tools/kerningdrag.cpp
    src/ui/tools/pathtextdrag.cpp
    src/ui/tools/artboarddrag.cpp
    src/ui/tools/cameradrag.cpp
    src/ui/tools/lightdrag.cpp
    src/ui/canvas/cameraframe.cpp
    src/ui/canvas/lightglyph.cpp
    src/ui/tools/artboardtool.cpp
    src/ui/tools/focustool.cpp
    src/ui/tools/gradienttool.cpp
    src/ui/tools/selectscrub.cpp
    src/ui/tools/dimensiontool.cpp
    src/document/tracelayer.cpp
    src/document/snapper.cpp
    src/document/artworksnaps.cpp
    src/document/pointdimensions.cpp
    src/ui/canvas/canvassnaps.cpp
    src/ui/tools/snapmark.cpp
    src/document/perspectiverig.cpp
    src/document/perspectivegizmo.cpp
    src/ui/tools/perspectivepicker.cpp
    src/ui/tools/traceperspectivetool.cpp
    src/ui/tools/tracelinetool.cpp
    src/ui/tools/tracepolylinetool.cpp
    src/base/curvefit.cpp
    src/base/geocoordinates.cpp
    src/base/zipfile.cpp
    src/ui/tools/freehandtool.cpp
    src/document/scattershapes.cpp
    src/document/inputattributes.cpp
    src/document/strokerecorder.cpp
    src/document/strokeproxy.cpp
    src/document/strokesession.cpp
    src/document/librarydocument.cpp
    src/document/userassetlibrary.cpp
    src/document/documentstats.cpp
    src/document/renderjob.cpp
    src/app/curvycli.cpp
    src/ui/tools/tracearctool.cpp
    src/document/sizetext.cpp
    src/document/traceimage.cpp
    src/ui/tools/traceimagetool.cpp
    src/document/tracedimensions.cpp
    src/ui/tools/tracedimensiontool.cpp
    src/ui/tools/tracerecttool.cpp
    src/ui/tools/traceselecttool.cpp
    src/ui/tools/snaptool.cpp
    src/document/dimensions.cpp
    src/document/documentmetadata.cpp
    src/document/sketchmetadata.cpp
    src/ui/canvas/dimensionfield.cpp
    src/ui/canvas/dimensionoverlay.cpp
    src/ui/tools/tooloptionscard.cpp
    src/ui/tools/tooloptionsform.cpp
    src/ui/tools/tooloptionspanel.cpp
    src/document/shapetable.cpp
    src/ui/panels/selectpanel.cpp
    src/ui/panels/outlinepanel.cpp
    src/ui/panels/outlinetree.cpp
    src/ui/tools/tooloptionsview.cpp
    src/ui/tools/toolbox.cpp
)

target_include_directories(curvy_core PUBLIC include)
target_include_directories(curvy_core PRIVATE src)
target_compile_definitions(curvy_core PUBLIC CURVY_VERSION="${PROJECT_VERSION}")
# The About card's commits, read on every build into a header only systemstats.cpp includes (rewritten only when a commit changed, so
# then only that file rebuilds).
set(CURVY_BUILDINFO_DIR "${CMAKE_BINARY_DIR}/generated/buildinfo")
add_custom_target(curvyBuildInfo ALL
    COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}" "-DOUTPUT=${CURVY_BUILDINFO_DIR}/curvyBuildInfo.h" "-DCONFIG=$<CONFIG>"
            "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}" -P "${CMAKE_SOURCE_DIR}/cmake/curvyBuildInfo.cmake"
    BYPRODUCTS "${CURVY_BUILDINFO_DIR}/curvyBuildInfo.h"
    COMMENT "Reading the commits for the About card"
    VERBATIM)
add_dependencies(curvy_core curvyBuildInfo)
target_include_directories(curvy_core PRIVATE "${CURVY_BUILDINFO_DIR}")
# Save as default in the ring designer writes the shipped Resources/rings.json5 here (developer builds only).
target_compile_definitions(curvy_core PRIVATE CURVY_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
target_link_libraries(curvy_core PUBLIC newui lex jitnodes::jitnodes jitnodesPython pybind11::embed zlib_static windowscodecs ole32)

if(CURVY_GUI_AUTOMATION)
    target_link_libraries(curvy_core PUBLIC newui_automation)
    target_compile_definitions(curvy_core PUBLIC CURVY_GUI_AUTOMATION)
endif()

add_executable(curvy src/app/main.cpp)
target_link_libraries(curvy PRIVATE curvy_core)
curvyCopyPython(curvy)
target_compile_definitions(curvy PRIVATE CURVY_PYTHON_HOME="${CURVY_PYTHON_HOME}")

# Headless render of a document's output node (docs/curvy-cli.md). curvy_core links Python, so its DLLs go next to this exe too.
add_executable(curvyCli src/app/curvyclimain.cpp)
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
    ${NEWUI_BLEND2D_INCLUDE_DIR})

# Generates registerCurvyReflection() for curvy's reflected classes (CanvasView, GradientBar, ...) so
# curvy.newui can name them as "type"; main() calls it after newui's own registerReflectionData().
# Every header under include/curvy is scanned (the unported v1 io code is in attic/, outside it); reflectgen takes files as well as directories.
file(GLOB_RECURSE CURVY_REFLECT_HEADERS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/include/curvy/*.h)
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

# Win32 stays inside newui: fails the build on any in src and include.
set(CURVY_WIN32_CHECK_STAMP ${CMAKE_CURRENT_BINARY_DIR}/checkNoWin32.stamp)
add_custom_command(OUTPUT ${CURVY_WIN32_CHECK_STAMP}
    COMMAND ${NEWUI_REFLECTGEN_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/tools/checkNoWin32.py --stamp ${CURVY_WIN32_CHECK_STAMP}
    DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/checkNoWin32.py ${NEWUI_ROOT}/tools/win32WideNames.txt ${CURVY_CHECK_FILES}
    COMMENT "Checking that Win32 stays inside newui"
    VERBATIM)
add_custom_target(checkNoWin32 DEPENDS ${CURVY_WIN32_CHECK_STAMP})
add_dependencies(curvy_core checkNoWin32)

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
set_source_files_properties(tests/test_thirdpartynotices.cpp PROPERTIES
    COMPILE_DEFINITIONS "NEWUI_BLEND2D_DIR=\"${NEWUI_BLEND2D_DIR}\";NEWUI_ASMJIT_DIR=\"${NEWUI_ASMJIT_DIR}\"")
newui_add_resources(curvyTests "${CMAKE_CURRENT_SOURCE_DIR}/Resources")
