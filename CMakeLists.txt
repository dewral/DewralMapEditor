cmake_minimum_required(VERSION 3.24)

# Dependency setup is handled explicitly by CMakePresets.json. Prevent Qt
# Creator from injecting a second, unrelated vcpkg toolchain into local kits.
set(QT_CREATOR_SKIP_VCPKG_SETUP ON CACHE BOOL
    "Disable Qt Creator package-manager auto setup" FORCE)

project(DewralMapEditor VERSION 1.1.83 LANGUAGES C CXX)

if(MSVC AND CMAKE_GENERATOR MATCHES "Visual Studio")
    add_compile_options(/MP)
endif()

set(DME_RELEASE_REPOSITORY "dewral/DewralMapEditor" CACHE STRING
    "GitHub repository hosting the stable update packages")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

find_package(Qt6 6.10 COMPONENTS Core Gui Qml Quick ShaderTools Network Widgets Concurrent Sql REQUIRED)
if(NOT TARGET Qt6::GuiPrivate)
    find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()
qt_policy(SET QTP0001 NEW)

# Lua 5.1 matches otMapGenPublic and is linked statically into the editor.
file(GLOB DME_LUA_SOURCES CONFIGURE_DEPENDS "libs/lua/src/*.c")
list(FILTER DME_LUA_SOURCES EXCLUDE REGEX "/(lua|luac|print)\\.c$")
add_library(DmeLua STATIC ${DME_LUA_SOURCES})
target_include_directories(DmeLua PUBLIC libs/lua/src)
if(UNIX)
    target_compile_definitions(DmeLua PRIVATE LUA_USE_POSIX)
    target_link_libraries(DmeLua PRIVATE m)
endif()
add_library(DmeLuaScripts STATIC editor/core/luascriptengine.cpp editor/core/luascriptengine.h
    editor/core/customgeneratorprofiles.cpp editor/core/customgeneratorprofiles.h editor/core/custommaprecipe.h)
target_include_directories(DmeLuaScripts PUBLIC editor/core)
target_link_libraries(DmeLuaScripts PUBLIC Qt6::Core Qt6::Concurrent PRIVATE DmeLua)

add_library(DmeLzma STATIC libs/lzma/LzmaEnc.c libs/lzma/LzmaDec.c libs/lzma/LzFind.c libs/lzma/CpuArch.c)
set_target_properties(DmeLzma PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
target_compile_definitions(DmeLzma PRIVATE Z7_ST)
target_include_directories(DmeLzma PUBLIC libs/lzma)

add_library(OTFormats STATIC
    libs/otformats/appearancesreader.cpp
    libs/otformats/appearancesreader.h
    libs/otformats/obdexport.cpp
    libs/otformats/obdexport.h
    libs/otformats/sprreader.cpp
    libs/otformats/sprreader.h
    libs/otformats/datreader.cpp
    libs/otformats/datreader.h
    libs/otformats/otbreader.cpp
    libs/otformats/otbreader.h
    libs/otformats/tmgformat.cpp
    libs/otformats/tmgformat.h
    libs/otformats/otbmreader.cpp
    libs/otformats/otbmreader.h
    libs/otformats/otbmitemtypes.h
    libs/otformats/otbmtextcodec.h
    libs/otformats/nodefilereader.cpp
    libs/otformats/nodefilereader.h
    libs/otformats/binaryreader.cpp
    libs/otformats/binaryreader.h
    libs/otformats/datattributes.h
    libs/otformats/otfireader.cpp
    libs/otformats/otfireader.h
    libs/otformats/itemsxmlreader.cpp
    libs/otformats/itemsxmlreader.h
    libs/otformats/dmedatadir.h
    libs/otformats/compactvector.h
    libs/otformats/compactqstring.h
    libs/otformats/tilepositionindex.h
    libs/otformats/loadprofile.h
)

target_compile_definitions(OTFormats PUBLIC
    $<$<CONFIG:Debug>:DME_DATA_DIR="${CMAKE_SOURCE_DIR}/data">)

target_link_libraries(OTFormats
    PRIVATE DmeLzma
    PUBLIC
        Qt6::Core
        Qt6::Gui
        Qt6::Sql
        Qt6::Qml
)

target_include_directories(OTFormats PUBLIC libs/otformats)

# Object editor backend ported from OTEditor. It keeps its own writable
# DAT/SPR/OTB/items.xml model in namespace ObjectEditor, separate from the
# renderer's readers, so editing never touches loaded maps. Consumers include
# it as "objecteditor/<file>.h"; the sources require C++20.
add_library(DmeObjectEditor STATIC
    libs/objecteditor/binaryreader.cpp
    libs/objecteditor/binaryreader.h
    libs/objecteditor/canonicalflags.h
    libs/objecteditor/datreader.cpp
    libs/objecteditor/datreader.h
    libs/objecteditor/dmedatadir.h
    libs/objecteditor/editorbackend.cpp
    libs/objecteditor/editorbackend.h
    libs/objecteditor/editorbackend_convert.cpp
    libs/objecteditor/editorbackend_export.cpp
    libs/objecteditor/editorbackend_merge.cpp
    libs/objecteditor/editorbackend_obd.cpp
    libs/objecteditor/editorbackend_sheet.cpp
    libs/objecteditor/editorbackend_slicer.cpp
    libs/objecteditor/itemsxmlreader.cpp
    libs/objecteditor/itemsxmlreader.h
    libs/objecteditor/nodefilereader.cpp
    libs/objecteditor/nodefilereader.h
    libs/objecteditor/obdcodec.cpp
    libs/objecteditor/obdcodec.h
    libs/objecteditor/otbreader.cpp
    libs/objecteditor/otbreader.h
    libs/objecteditor/otfireader.cpp
    libs/objecteditor/otfireader.h
    libs/objecteditor/projectmodel.cpp
    libs/objecteditor/projectmodel.h
    libs/objecteditor/sprreader.cpp
    libs/objecteditor/sprreader.h
)
target_compile_features(DmeObjectEditor PRIVATE cxx_std_20)
target_include_directories(DmeObjectEditor PUBLIC libs)
target_link_libraries(DmeObjectEditor
    PRIVATE DmeLzma
    PUBLIC Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick
)
qt_add_resources(DmeObjectEditor objecteditor_assets PREFIX "/" BASE libs/objecteditor
    FILES libs/objecteditor/assets/ObjectBuilder-versions.xml)

add_executable(DewralMapEditor
    editor/main.cpp
    editor/core/dmewindow.cpp
    editor/core/dmewindow.h
    editor/core/generationlibrary.cpp
    editor/core/generationlibrary.h
    editor/core/mapgeneration.cpp
    editor/core/rawmapgeneration.cpp
    editor/core/proceduralgeneration.cpp
    editor/core/mapgeneration.h
    editor/map/mapview_generation.cpp
    editor/map/mapproceduralbrush.h
    editor/core/backend.cpp
    editor/core/backend.h
    editor/core/doodadimage.cpp
    editor/core/doodadimage.h
    editor/core/tilemapgenprocess.cpp
    editor/core/tilemapgenprocess.h
    editor/core/tilemapgenprofiles.cpp
    editor/core/tilemapgenprofiles.h
    editor/core/tilemapgenassets.cpp
    editor/core/tilemapgenassets.h
    editor/core/tilemapgenmaterials.cpp
    editor/core/tilemapgenmaterials.h
    editor/core/groundbrushexport.cpp
    editor/core/groundbrushexport.h
    editor/core/wallbrushexport.cpp
    editor/core/wallbrushexport.h
    editor/core/brushpngexport.cpp
    editor/core/brushpngexport.h
    editor/core/aimapassistant.cpp
    editor/core/aimapassistant.h
    editor/core/aispritestudio.cpp
    editor/core/aispritestudio.h
    editor/core/aiconnection.cpp
    editor/core/aiconnection.h
    editor/core/aimaptools.cpp
    editor/core/aimaptools.h
    editor/mcp/mcpprotocol.cpp
    editor/mcp/mcpprotocol.h
    editor/core/brushstore.cpp
    editor/core/brushstore.h
    editor/core/tilesetstore.cpp
    editor/core/tilesetstore.h
    editor/core/profilefile.h
    editor/core/palettefilter.cpp
    editor/core/palettefilter.h
    editor/core/paletteimageprovider.cpp
    editor/core/paletteimageprovider.h
    editor/core/filetools.cpp
    editor/core/filetools.h
    editor/core/uitheme.cpp
    editor/core/uitheme.h
    editor/core/uiscale.h
    editor/core/documentmanager.cpp
    editor/core/documentmanager.h
    editor/core/creaturestore.cpp
    editor/core/creaturestore.h
    editor/core/creaturefilter.cpp
    editor/core/creaturefilter.h
    editor/core/updateservice.cpp
    editor/core/updateservice.h
    editor/core/updaterruntime.cpp
    editor/core/updaterruntime.h
    editor/core/updateversion.cpp
    editor/core/updateversion.h
    editor/core/activityservice.cpp
    editor/core/activityservice.h
    editor/core/clientloadservice.cpp
    editor/core/clientloadservice.h
    editor/core/worktimerservice.cpp
    editor/core/worktimerservice.h
    editor/core/hotkeysettings.cpp
    editor/core/hotkeysettings.h
    editor/map/mapview.cpp
    editor/core/tilemapgenbridge.cpp
    editor/core/tilemapgenbridge.h
    editor/map/mapview_tmg.cpp
    editor/map/mapview_lua.cpp
    editor/map/mapview_ai.cpp
    editor/map/mapview_ai_build.cpp
    editor/map/mapview_ai_view.cpp
    editor/map/aioperation.cpp
    editor/map/aioperation.h
    editor/map/aishape.cpp
    editor/map/aishape.h
    editor/map/flooritems.cpp
    editor/map/flooritems.h
    editor/map/mapview_edit.cpp
    editor/map/mapview_brush_core.cpp
    editor/map/mapview_brush_ground.cpp
    editor/map/mapview_brush_types.cpp
    editor/map/mapview_item_properties.cpp
    editor/map/mapview_item_context.cpp
    editor/map/mapview_query.cpp
    editor/map/mapview_selection.cpp
    editor/map/mapview_chunks.cpp
    editor/map/mapview_atlas.cpp
    editor/map/mapview_render.cpp
    editor/map/mapview_input.cpp
    editor/map/mapview_path.cpp
    editor/map/mappathbuilder.cpp
    editor/map/mappathbuilder.h
    editor/map/mapview_terrain.cpp
    editor/map/mapview_clusters.cpp
    editor/map/mapgroundclustergenerator.cpp
    editor/map/mapgroundclustergenerator.h
    editor/map/mapterraingenerator.cpp
    editor/map/mapterraingenerator.h
    editor/map/mapterrainprofile.cpp
    editor/map/mapterrainprofile.h
    editor/map/mapview_dungeon.cpp
    editor/map/mapdungeongenerator.cpp
    editor/map/mapdungeongenerator.h
    editor/map/mapview.h
    editor/map/mapview_p.h
    editor/map/mapservices.cpp
    editor/map/mapservices.h
    editor/map/maptypes.h
    editor/map/mapchunkstore.h
    editor/map/mapatlasservice.h
    editor/map/mapeditcontroller.h
    editor/map/mapbrushcontroller.h
    editor/map/mapselectioncontroller.h
    editor/map/mapnavigationcontroller.h
    editor/map/mapitemcontroller.h
    editor/map/mapminimapservice.h
    editor/map/mapspawnindexservice.h
    editor/map/maprhibackend.cpp
    editor/map/maprhibackend.h
    editor/map/maprhiview.cpp
    editor/map/maprhiview.h
    editor/map/minimapview.cpp
    editor/map/minimapview.h
    editor/map/wheelsteps.h
    editor/core/weatherregions.cpp
    editor/core/weatherregions.h
    editor/preview/weatherparticles.cpp
    editor/preview/weatherparticles.h
    editor/preview/weatherpreviewitem.cpp
    editor/preview/weatherpreviewitem.h
    editor/preview/ingamepreviewscene.cpp
    editor/preview/ingamepreviewscene.h
    editor/preview/ingamepreviewview.cpp
    editor/preview/ingamepreviewview.h
    editor/preview/ingamepreviewcontroller.cpp
    editor/preview/ingamepreviewcontroller.h
    editor/resources.qrc
)

# The sponsor logo is supplied separately. When present, embed it at the stable
# qrc URL used by AboutDialog.qml without making a missing optional image break
# local builds.
set(DME_SPONSOR_IMAGE "${CMAKE_SOURCE_DIR}/editor/ui/Midhem.png")
if(EXISTS "${DME_SPONSOR_IMAGE}")
    set_source_files_properties("${DME_SPONSOR_IMAGE}" PROPERTIES
        QT_RESOURCE_ALIAS "ui/Midhem.png")
    qt_add_resources(DewralMapEditor dme_sponsor_assets
        PREFIX "/"
        FILES "${DME_SPONSOR_IMAGE}")
endif()

if(WIN32)
    enable_language(RC)
    target_sources(DewralMapEditor PRIVATE editor/windows/DME.rc)
    target_link_libraries(DewralMapEditor PRIVATE user32 dwmapi advapi32)
endif()

include(cmake/QmlFiles.cmake)
foreach(_dme_qml_file IN LISTS DME_QML_FILES)
    string(REGEX REPLACE "^editor/" "" _dme_qml_alias "${_dme_qml_file}")
    set_source_files_properties("${_dme_qml_file}" PROPERTIES
        QT_RESOURCE_ALIAS "${_dme_qml_alias}"
        QT_QML_SKIP_QMLDIR_ENTRY TRUE)
endforeach()

qt_add_qml_module(DewralMapEditor
    URI Tibia
    VERSION 1.0
    RESOURCE_PREFIX "/"
    NO_RESOURCE_TARGET_PATH
    QML_FILES ${DME_QML_FILES}
    SOURCES
        editor/core/dmewindow.h
        editor/core/backend.h
        editor/core/generationlibrary.h
        editor/core/tilemapgenbridge.h
        editor/core/tilemapgenprofiles.h
        editor/core/aimapassistant.h
        editor/core/aispritestudio.h
        editor/core/aiconnection.h
        editor/map/mapview.h
        editor/map/maprhiview.h
        editor/map/minimapview.h
        editor/preview/ingamepreviewview.h
        editor/preview/ingamepreviewcontroller.h
        editor/core/palettefilter.h
        editor/core/documentmanager.h
        editor/core/filetools.h
        editor/core/tilesetstore.h
        editor/core/brushstore.h
        editor/core/uitheme.h
        editor/core/creaturestore.h
        editor/core/creaturefilter.h
        editor/core/updateservice.h
        editor/core/activityservice.h
        editor/core/clientloadservice.h
        editor/core/worktimerservice.h
        editor/core/hotkeysettings.h
        libs/otformats/sprreader.h
        libs/otformats/datreader.h
        libs/otformats/otbreader.h
        libs/otformats/otbmreader.h
        libs/otformats/otfireader.h
        libs/otformats/itemsxmlreader.h
)

target_include_directories(DewralMapEditor PRIVATE editor/core editor/map editor/mcp editor/preview)

target_compile_definitions(DewralMapEditor PRIVATE
    DME_VERSION="${PROJECT_VERSION}")

target_link_libraries(DewralMapEditor
    PRIVATE
        OTFormats
        DmeObjectEditor
        DmeLuaScripts
        Qt6::Quick
        Qt6::GuiPrivate
        Qt6::Sql
        Qt6::Network
        Qt6::Concurrent
)

include(CTest)
if(BUILD_TESTING)
    add_executable(doodad_image_test EXCLUDE_FROM_ALL
        tests/doodad_image_test.cpp editor/core/doodadimage.cpp editor/core/brushstore.cpp)
    target_include_directories(doodad_image_test PRIVATE editor/core)
    target_link_libraries(doodad_image_test PRIVATE OTFormats Qt6::Gui)
    add_test(NAME doodad_image COMMAND doodad_image_test "${CMAKE_SOURCE_DIR}/data/1098")
    set_tests_properties(doodad_image PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(dat_legacy_740_test EXCLUDE_FROM_ALL tests/dat_legacy_740_test.cpp)
    target_include_directories(dat_legacy_740_test PRIVATE editor/map)
    target_link_libraries(dat_legacy_740_test PRIVATE OTFormats)
    add_test(NAME dat_legacy_740 COMMAND dat_legacy_740_test)
    add_executable(otbm_rme_compatibility_test EXCLUDE_FROM_ALL tests/otbm_rme_compatibility_test.cpp)
    target_link_libraries(otbm_rme_compatibility_test PRIVATE OTFormats)
    add_test(NAME otbm_rme_compatibility COMMAND otbm_rme_compatibility_test)
    add_executable(otbm_legacy_subtypes_test EXCLUDE_FROM_ALL tests/otbm_legacy_subtypes_test.cpp)
    target_include_directories(otbm_legacy_subtypes_test PRIVATE editor/map)
    target_link_libraries(otbm_legacy_subtypes_test PRIVATE OTFormats)
    add_test(NAME otbm_legacy_subtypes COMMAND otbm_legacy_subtypes_test)
    add_executable(item_charges_test EXCLUDE_FROM_ALL tests/item_charges_test.cpp)
    target_link_libraries(item_charges_test PRIVATE OTFormats)
    add_test(NAME item_charges COMMAND item_charges_test)
    set_tests_properties(dat_legacy_740 otbm_rme_compatibility otbm_legacy_subtypes item_charges PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(lua_script_engine_test EXCLUDE_FROM_ALL tests/lua_script_engine_test.cpp)
    target_link_libraries(lua_script_engine_test PRIVATE DmeLuaScripts)
    add_test(NAME lua_script_engine COMMAND lua_script_engine_test)
    add_executable(ground_brush_export_test EXCLUDE_FROM_ALL
        tests/ground_brush_export_test.cpp editor/core/groundbrushexport.cpp)
    target_include_directories(ground_brush_export_test PRIVATE editor/core)
    target_link_libraries(ground_brush_export_test PRIVATE OTFormats Qt6::Gui)
    add_test(NAME ground_brush_export COMMAND ground_brush_export_test)
    set_tests_properties(ground_brush_export PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(wall_brush_export_test EXCLUDE_FROM_ALL
        tests/wall_brush_export_test.cpp editor/core/wallbrushexport.cpp)
    target_include_directories(wall_brush_export_test PRIVATE editor/core)
    target_link_libraries(wall_brush_export_test PRIVATE Qt6::Gui)
    add_test(NAME wall_brush_export COMMAND wall_brush_export_test)
    set_tests_properties(wall_brush_export PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(brush_png_archive_test EXCLUDE_FROM_ALL
        tests/brush_png_archive_test.cpp editor/core/brushpngexport.cpp
        editor/core/groundbrushexport.cpp editor/core/wallbrushexport.cpp)
    target_include_directories(brush_png_archive_test PRIVATE editor/core)
    target_link_libraries(brush_png_archive_test PRIVATE Qt6::GuiPrivate)
    add_test(NAME brush_png_archive COMMAND brush_png_archive_test)
    set_tests_properties(brush_png_archive PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(hotkey_settings_test EXCLUDE_FROM_ALL
        tests/hotkey_settings_test.cpp editor/core/hotkeysettings.cpp)
    target_include_directories(hotkey_settings_test PRIVATE editor/core)
    target_link_libraries(hotkey_settings_test PRIVATE Qt6::Gui Qt6::Qml)
    add_test(NAME hotkey_settings COMMAND hotkey_settings_test)
    find_package(Qt6 QUIET COMPONENTS Test QuickControls2)
    if(TARGET Qt6::Test)
        add_executable(object_editor_test EXCLUDE_FROM_ALL tests/object_editor_test.cpp)
        target_link_libraries(object_editor_test PRIVATE DmeObjectEditor Qt6::Test Qt6::QuickControls2)
        add_test(NAME object_editor COMMAND object_editor_test)
        set_tests_properties(object_editor PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
        add_executable(ai_sprite_studio_test EXCLUDE_FROM_ALL
            tests/ai_sprite_studio_test.cpp editor/core/aispritestudio.cpp)
        target_include_directories(ai_sprite_studio_test PRIVATE editor/core)
        target_link_libraries(ai_sprite_studio_test PRIVATE Qt6::Gui Qt6::Network Qt6::Qml Qt6::Test)
        if(WIN32)
            target_link_libraries(ai_sprite_studio_test PRIVATE advapi32)
        endif()
        add_test(NAME ai_sprite_studio COMMAND ai_sprite_studio_test)
        set_tests_properties(ai_sprite_studio PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
    add_executable(animation_preview_test EXCLUDE_FROM_ALL tests/animation_preview_test.cpp)
    target_link_libraries(animation_preview_test PRIVATE OTFormats)
    add_test(NAME animation_preview COMMAND animation_preview_test)
    set_tests_properties(animation_preview PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    find_package(Qt6 QUIET COMPONENTS QuickTest)
    if(TARGET Qt6::QuickTest)
        add_executable(tibia_ui_qml_test EXCLUDE_FROM_ALL tests/tibia_ui_qml.cpp
            tests/tibia_ui_resources.qrc editor/core/uitheme.cpp)
        target_include_directories(tibia_ui_qml_test PRIVATE editor/core)
        target_link_libraries(tibia_ui_qml_test PRIVATE Qt6::QuickTest Qt6::Quick)
        # Keep CI input independent of the desktop when the Qt kit provides
        # offscreen. Minimal Windows/vcpkg kits may only provide native windows.
        set(_dme_theme_test_platform offscreen)
        if(WIN32 AND NOT TARGET Qt6::QOffscreenIntegrationPlugin)
            set(_dme_theme_test_platform windows)
        endif()
        add_test(NAME tibia_ui_qml COMMAND tibia_ui_qml_test
            -platform "${_dme_theme_test_platform}"
            -input "${CMAKE_SOURCE_DIR}/tests/qml/tst_tibia_theme.qml"
            -import "${CMAKE_SOURCE_DIR}/tests/qml/imports"
            -o "${CMAKE_BINARY_DIR}/tibia-ui-test.log,txt")
        add_test(NAME classic_panels_qml COMMAND tibia_ui_qml_test
            -platform "$<IF:$<PLATFORM_ID:Windows>,windows,offscreen>"
            -input "${CMAKE_SOURCE_DIR}/tests/qml/tst_classic_panels.qml"
            -import "${CMAKE_SOURCE_DIR}/tests/qml/imports")
        add_test(NAME search_results_qml COMMAND tibia_ui_qml_test
            -platform "$<IF:$<PLATFORM_ID:Windows>,windows,offscreen>"
            -input "${CMAKE_SOURCE_DIR}/tests/qml/tst_search_results.qml"
            -import "${CMAKE_SOURCE_DIR}/tests/qml/imports")
        add_test(NAME ai_connection_qml COMMAND tibia_ui_qml_test
            -platform "$<IF:$<PLATFORM_ID:Windows>,windows,offscreen>"
            -input "${CMAKE_SOURCE_DIR}/tests/qml/tst_ai_connection.qml"
            -import "${CMAKE_SOURCE_DIR}/tests/qml/imports")
        add_test(NAME save_feedback_qml COMMAND tibia_ui_qml_test
            -platform "$<IF:$<PLATFORM_ID:Windows>,windows,offscreen>"
            -input "${CMAKE_SOURCE_DIR}/tests/qml/tst_save_feedback.qml"
            -import "${CMAKE_SOURCE_DIR}/tests/qml/imports")
        add_test(NAME item_properties_teleport_qml COMMAND tibia_ui_qml_test
            -platform "${_dme_theme_test_platform}"
            -input "${CMAKE_SOURCE_DIR}/tests/qml/tst_item_properties_teleport.qml"
            -import "${CMAKE_SOURCE_DIR}/tests/qml/imports")
        add_test(NAME container_dialog_qml COMMAND tibia_ui_qml_test
            -platform "${_dme_theme_test_platform}"
            -input "${CMAKE_SOURCE_DIR}/tests/qml/tst_container_dialog.qml"
            -import "${CMAKE_SOURCE_DIR}/tests/qml/imports")
        add_test(NAME animation_preview_qml COMMAND tibia_ui_qml_test
            -platform "${_dme_theme_test_platform}"
            -input "${CMAKE_SOURCE_DIR}/tests/qml/tst_animation_preview.qml"
            -import "${CMAKE_SOURCE_DIR}/tests/qml/imports")
        add_test(NAME object_pending_drafts_qml COMMAND tibia_ui_qml_test
            -platform "${_dme_theme_test_platform}"
            -input "${CMAKE_SOURCE_DIR}/tests/qml/tst_object_pending_drafts.qml"
            -import "${CMAKE_SOURCE_DIR}/tests/qml/imports")
        set_tests_properties(tibia_ui_qml classic_panels_qml search_results_qml ai_connection_qml save_feedback_qml item_properties_teleport_qml container_dialog_qml animation_preview_qml object_pending_drafts_qml PROPERTIES
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
            ENVIRONMENT "QT_QUICK_CONTROLS_STYLE=Basic;QT_QUICK_BACKEND=software"
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
            TIMEOUT 30)
    endif()
    add_executable(ui_colorize_test EXCLUDE_FROM_ALL tests/ui_colorize_test.cpp editor/core/uitheme.cpp)
    target_include_directories(ui_colorize_test PRIVATE editor/core)
    target_link_libraries(ui_colorize_test PRIVATE Qt6::Core Qt6::Gui Qt6::Quick)
    add_test(NAME ui_colorize COMMAND ui_colorize_test)
    add_test(NAME dme_startup COMMAND DewralMapEditor --smoke-test)
    add_test(NAME search_results_sidebar COMMAND DewralMapEditor --smoke-test --smoke-search-results)
    foreach(_shutdown_mode startup editor native hidden)
        add_test(NAME application_shutdown_${_shutdown_mode}
            COMMAND DewralMapEditor --smoke-test --smoke-shutdown ${_shutdown_mode})
        set_tests_properties(application_shutdown_${_shutdown_mode} PROPERTIES
            ENVIRONMENT "QT_QUICK_BACKEND=software;QML_IMPORT_PATH=$<TARGET_FILE_DIR:DewralMapEditor>/qml"
            TIMEOUT 20)
    endforeach()
    set_tests_properties(dme_startup search_results_sidebar PROPERTIES
        ENVIRONMENT "QT_QUICK_BACKEND=software;QML_IMPORT_PATH=$<TARGET_FILE_DIR:DewralMapEditor>/qml"
        TIMEOUT 30)
    if(WIN32)
        find_program(DME_POWERSHELL NAMES pwsh powershell)
        if(DME_POWERSHELL)
            add_test(NAME profile_map_loading_script COMMAND "${DME_POWERSHELL}"
                -NoProfile -ExecutionPolicy Bypass -File
                "${CMAKE_SOURCE_DIR}/tests/profile_map_loading_test.ps1")
            set_tests_properties(profile_map_loading_script PROPERTIES TIMEOUT 30)
        endif()
        add_executable(dme_window_test EXCLUDE_FROM_ALL
            tests/dme_window_test.cpp
            editor/windows/DME.rc
            editor/core/dmewindow.cpp
            editor/core/dmewindow.h)
        target_include_directories(dme_window_test PRIVATE editor/core)
        target_compile_definitions(dme_window_test PRIVATE
            DME_QML_SOURCE_DIR="${CMAKE_SOURCE_DIR}/editor/qml"
            DME_QT_QML_DIR="${Qt6_DIR}/../../Qt6/qml")
        target_link_libraries(dme_window_test PRIVATE Qt6::Quick user32 dwmapi)
        add_test(NAME dme_window COMMAND dme_window_test)
        add_test(NAME dme_window_scaled COMMAND dme_window_test)
        set_tests_properties(dme_window dme_window_scaled PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
            TIMEOUT 30)
        set_tests_properties(dme_window_scaled PROPERTIES ENVIRONMENT "QT_SCALE_FACTOR=1.5")
    endif()
    add_test(NAME release_manifest
        COMMAND "${CMAKE_COMMAND}"
                "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}"
                "-DTEST_ROOT=${CMAKE_BINARY_DIR}/tmp/release-manifest-test"
                -P "${CMAKE_SOURCE_DIR}/tests/release_manifest_test.cmake")

    add_executable(lightfield_test EXCLUDE_FROM_ALL tests/lightfield_test.cpp)
    target_include_directories(lightfield_test PRIVATE editor/map)
    add_test(NAME lightfield COMMAND lightfield_test)

    add_executable(otformats_reader_test EXCLUDE_FROM_ALL tests/otformats_reader_test.cpp)
    target_link_libraries(otformats_reader_test PRIVATE OTFormats Qt6::Core)
    add_test(NAME otformats_reader COMMAND otformats_reader_test)
    set_tests_properties(otformats_reader PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    add_executable(obd_export_test EXCLUDE_FROM_ALL tests/obd_export_test.cpp libs/lzma/LzmaDec.c)
    target_link_libraries(obd_export_test PRIVATE OTFormats DmeLzma)
    add_test(NAME obd_export COMMAND obd_export_test)
    set_tests_properties(obd_export PROPERTIES
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")

    add_executable(palette_visibility_test EXCLUDE_FROM_ALL
        tests/palette_visibility_test.cpp
        editor/core/tilesetstore.cpp
        editor/core/palettefilter.cpp
        editor/core/brushstore.cpp)
    target_include_directories(palette_visibility_test PRIVATE libs/otformats editor/core)
    target_link_libraries(palette_visibility_test PRIVATE OTFormats Qt6::Core Qt6::Gui)
    add_test(NAME palette_visibility COMMAND palette_visibility_test)
    add_executable(map_rhi_backend_test EXCLUDE_FROM_ALL
        tests/map_rhi_backend_test.cpp editor/map/maprhibackend.cpp)
    target_include_directories(map_rhi_backend_test PRIVATE editor/map libs/otformats)
    target_link_libraries(map_rhi_backend_test PRIVATE Qt6::GuiPrivate Qt6::Quick)
    qt_add_shaders(map_rhi_backend_test test_map_shaders
        PREFIX "/shaders" BASE "editor/map/shaders"
        GLSL "300es,330" HLSL 50 MSL 12
        FILES editor/map/shaders/map.vert editor/map/shaders/map.frag)
    add_test(NAME map_rhi_opengl COMMAND map_rhi_backend_test opengl)
    if(WIN32)
        add_test(NAME map_rhi_d3d11 COMMAND map_rhi_backend_test d3d11)
        set_tests_properties(map_rhi_opengl map_rhi_d3d11 PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
            TIMEOUT 60)
    endif()
    add_executable(brushstore_advanced_test EXCLUDE_FROM_ALL
        tests/brushstore_advanced_test.cpp editor/core/brushstore.cpp)
    target_include_directories(brushstore_advanced_test PRIVATE editor/core editor/map libs/otformats)
    target_link_libraries(brushstore_advanced_test PRIVATE Qt6::Core)
    add_test(NAME brushstore_advanced COMMAND brushstore_advanced_test)
    find_program(DME_QML_TEST_RUNNER qmltestrunner HINTS
        "${Qt6_DIR}/../../../bin" "${Qt6_DIR}/../../tools/Qt6/bin")
    if(DME_QML_TEST_RUNNER)
        # vcpkg's Windows Qt lacks offscreen; the Windows plugin also supports
        # the screenshot assertions in the QML tests.
        if(WIN32)
            set(DME_QML_TEST_PLATFORM windows)
        else()
            set(DME_QML_TEST_PLATFORM offscreen)
        endif()
        add_test(NAME advanced_brush_qml COMMAND "${DME_QML_TEST_RUNNER}"
            -platform "${DME_QML_TEST_PLATFORM}" -input "${CMAKE_SOURCE_DIR}/tests/qml"
            -import "${CMAKE_SOURCE_DIR}/tests/qml/imports")
        set_tests_properties(advanced_brush_qml PROPERTIES
            WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
            ENVIRONMENT "QT_QUICK_CONTROLS_STYLE=Basic;QT_QUICK_BACKEND=software"
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>"
            TIMEOUT 120)
    endif()
    add_executable(brushstore_border_variants_test EXCLUDE_FROM_ALL
        tests/brushstore_border_variants_test.cpp
        editor/core/brushstore.cpp)
    target_include_directories(brushstore_border_variants_test PRIVATE
        editor/core libs/otformats)
    target_link_libraries(brushstore_border_variants_test PRIVATE Qt6::Core)
    add_test(NAME brushstore_border_variants COMMAND brushstore_border_variants_test)

    add_executable(otbm_compact_storage_test EXCLUDE_FROM_ALL
        tests/otbm_compact_storage_test.cpp)
    target_include_directories(otbm_compact_storage_test PRIVATE libs/otformats)
    target_link_libraries(otbm_compact_storage_test PRIVATE OTFormats Qt6::Core)
    add_test(NAME otbm_compact_storage COMMAND otbm_compact_storage_test)
    add_executable(weather_regions_test EXCLUDE_FROM_ALL
        tests/weather_regions_test.cpp editor/core/weatherregions.cpp editor/core/weatherregions.h)
    target_include_directories(weather_regions_test PRIVATE editor/core)
    target_link_libraries(weather_regions_test PRIVATE OTFormats Qt6::Quick Qt6::Concurrent)
    add_test(NAME weather_regions COMMAND weather_regions_test)
    set_tests_properties(weather_regions PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(weather_preview_render_test EXCLUDE_FROM_ALL
        tests/weather_preview_render_test.cpp editor/preview/weatherparticles.cpp
        editor/preview/weatherpreviewitem.cpp editor/preview/weatherpreviewitem.h)
    target_include_directories(weather_preview_render_test PRIVATE editor/preview)
    target_link_libraries(weather_preview_render_test PRIVATE OTFormats Qt6::Quick)
    add_test(NAME weather_preview_render COMMAND weather_preview_render_test)
    set_tests_properties(weather_preview_render PROPERTIES TIMEOUT 30
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(weather_particles_test EXCLUDE_FROM_ALL
        tests/weather_particles_test.cpp editor/preview/weatherparticles.cpp)
    target_include_directories(weather_particles_test PRIVATE editor/preview)
    target_link_libraries(weather_particles_test PRIVATE OTFormats Qt6::Gui)
    add_test(NAME weather_particles COMMAND weather_particles_test)
    if(WIN32)
        set_tests_properties(weather_particles PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
    # Needs the user's own Tibia 15 assets and a Canary map; not part of CTest.
    add_executable(canary_format_test EXCLUDE_FROM_ALL tests/canary_format_test.cpp)
    target_link_libraries(canary_format_test PRIVATE OTFormats DmeLzma Qt6::Core)
    add_test(NAME canary_format COMMAND canary_format_test)
    if(WIN32)
        set_tests_properties(canary_format PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
    add_executable(canary_roundtrip_test EXCLUDE_FROM_ALL tests/canary_roundtrip_test.cpp)
    target_link_libraries(canary_roundtrip_test PRIVATE OTFormats Qt6::Gui)
    add_executable(otbm_numbered_zones_test EXCLUDE_FROM_ALL tests/otbm_numbered_zones_test.cpp)
    target_link_libraries(otbm_numbered_zones_test PRIVATE OTFormats Qt6::Core)
    add_test(NAME otbm_numbered_zones COMMAND otbm_numbered_zones_test)
    add_executable(otbm_editing_storage_test EXCLUDE_FROM_ALL
        tests/otbm_editing_storage_test.cpp)
    target_include_directories(otbm_editing_storage_test PRIVATE libs/otformats)
    target_link_libraries(otbm_editing_storage_test PRIVATE OTFormats Qt6::Core)
    add_test(NAME otbm_editing_storage COMMAND otbm_editing_storage_test)
    add_executable(tile_position_index_test EXCLUDE_FROM_ALL
        tests/tile_position_index_test.cpp)
    target_include_directories(tile_position_index_test PRIVATE libs/otformats)
    add_test(NAME tile_position_index COMMAND tile_position_index_test)
    add_executable(map_selection_rotation_test EXCLUDE_FROM_ALL tests/map_selection_rotation_test.cpp)
    target_include_directories(map_selection_rotation_test PRIVATE editor/map)
    target_link_libraries(map_selection_rotation_test PRIVATE Qt6::Core)
    add_test(NAME map_selection_rotation COMMAND map_selection_rotation_test)

    add_executable(map_path_builder_test EXCLUDE_FROM_ALL
        tests/map_path_builder_test.cpp
        editor/map/mappathbuilder.cpp)
    target_include_directories(map_path_builder_test PRIVATE editor/map)
    target_link_libraries(map_path_builder_test PRIVATE Qt6::Core)
    add_test(NAME map_path_builder COMMAND map_path_builder_test)
    add_executable(map_ground_cluster_generator_test EXCLUDE_FROM_ALL
        tests/map_ground_cluster_generator_test.cpp
        editor/map/mapgroundclustergenerator.cpp)
    target_include_directories(map_ground_cluster_generator_test PRIVATE editor/map)
    target_link_libraries(map_ground_cluster_generator_test PRIVATE Qt6::Core)
    add_test(NAME map_ground_cluster_generator COMMAND map_ground_cluster_generator_test)
    add_executable(map_terrain_generator_test EXCLUDE_FROM_ALL
        tests/map_terrain_generator_test.cpp
        editor/map/mapterraingenerator.cpp)
    target_include_directories(map_terrain_generator_test PRIVATE editor/map)
    target_link_libraries(map_terrain_generator_test PRIVATE Qt6::Core)
    add_test(NAME map_terrain_generator COMMAND map_terrain_generator_test)
    add_executable(map_terrain_profile_test EXCLUDE_FROM_ALL
        tests/map_terrain_profile_test.cpp
        editor/map/mapterrainprofile.cpp)
    target_include_directories(map_terrain_profile_test PRIVATE
        editor/map libs/otformats)
    target_link_libraries(map_terrain_profile_test PRIVATE OTFormats Qt6::Core)
    add_test(NAME map_terrain_profile COMMAND map_terrain_profile_test)
    add_executable(map_dungeon_generator_test EXCLUDE_FROM_ALL
        tests/map_dungeon_generator_test.cpp
        editor/map/mapdungeongenerator.cpp)
    target_include_directories(map_dungeon_generator_test PRIVATE editor/map)
    target_link_libraries(map_dungeon_generator_test PRIVATE Qt6::Core)
    add_test(NAME map_dungeon_generator COMMAND map_dungeon_generator_test)
    add_executable(tilemapgen_assets_test EXCLUDE_FROM_ALL tests/tilemapgen_assets_test.cpp
        editor/core/tilemapgenassets.cpp)
    target_include_directories(tilemapgen_assets_test PRIVATE editor/core)
    target_link_libraries(tilemapgen_assets_test PRIVATE OTFormats Qt6::Gui Qt6::Sql)
    add_test(NAME tilemapgen_assets COMMAND tilemapgen_assets_test)
    if(WIN32)
        set_tests_properties(tilemapgen_assets PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>" TIMEOUT 30)
    endif()
    add_executable(tilemapgen_asset_tool EXCLUDE_FROM_ALL tests/tilemapgen_asset_tool.cpp
        editor/core/brushstore.cpp editor/core/creaturestore.cpp editor/core/tilemapgenmaterials.cpp
        editor/core/tilemapgenassets.cpp editor/map/mapterrainprofile.cpp)
    target_include_directories(tilemapgen_asset_tool PRIVATE editor/core editor/map)
    target_link_libraries(tilemapgen_asset_tool PRIVATE OTFormats)
    add_executable(tmg_import_test EXCLUDE_FROM_ALL tests/tmg_import_test.cpp editor/core/brushstore.cpp)
    add_executable(tmg_settlement_test EXCLUDE_FROM_ALL tests/tmg_settlement_test.cpp)
    target_link_libraries(tmg_settlement_test PRIVATE OTFormats Qt6::Sql)
    set(TILEMAPGEN_SETTLEMENT_FIXTURE_DIR "" CACHE PATH "Settlement v2 cross-language fixtures")
    if(TILEMAPGEN_SETTLEMENT_FIXTURE_DIR)
        add_test(NAME tilemapgen_settlement COMMAND tmg_settlement_test "${TILEMAPGEN_SETTLEMENT_FIXTURE_DIR}")
        if(WIN32)
            set_tests_properties(tilemapgen_settlement PROPERTIES
                ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>" TIMEOUT 60)
        endif()
    endif()
    add_executable(ground_border_priority_test EXCLUDE_FROM_ALL
        tests/ground_border_priority_test.cpp editor/core/brushstore.cpp)
    target_include_directories(ground_border_priority_test PRIVATE editor/core)
    target_link_libraries(ground_border_priority_test PRIVATE OTFormats Qt6::Core)
    add_test(NAME ground_border_priority COMMAND ground_border_priority_test)
    if(WIN32)
        set_tests_properties(ground_border_priority PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>" TIMEOUT 30)
    endif()
    add_executable(tilemapgen_settings_test EXCLUDE_FROM_ALL tests/tilemapgen_settings_test.cpp
        editor/core/tilemapgenprofiles.cpp editor/core/tilemapgenprofiles.h
        editor/core/tilemapgenmaterials.cpp editor/core/tilemapgenmaterials.h)
    target_include_directories(tilemapgen_settings_test PRIVATE editor/core)
    target_link_libraries(tilemapgen_settings_test PRIVATE Qt6::Core Qt6::Qml)
    add_test(NAME tilemapgen_settings COMMAND tilemapgen_settings_test)
    add_executable(tilemapgen_materials_test EXCLUDE_FROM_ALL tests/tilemapgen_materials_test.cpp
        editor/core/brushstore.cpp editor/core/tilemapgenmaterials.cpp)
    target_include_directories(tilemapgen_materials_test PRIVATE editor/core)
    target_link_libraries(tilemapgen_materials_test PRIVATE OTFormats Qt6::Gui)
    add_test(NAME tilemapgen_materials COMMAND tilemapgen_materials_test)
    if(WIN32)
        set_tests_properties(tilemapgen_materials PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>" TIMEOUT 30)
    endif()
    if(WIN32)
        set_tests_properties(tilemapgen_settings PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>" TIMEOUT 30)
    endif()
    target_include_directories(tmg_import_test PRIVATE editor/core)
    target_link_libraries(tmg_import_test PRIVATE OTFormats Qt6::Core Qt6::Sql)
    set(TILEMAPGEN_FIXTURE_DIR "" CACHE PATH "Fixture from TileMapGen scripts/make_dewral_fixture.py")
    if(TILEMAPGEN_FIXTURE_DIR)
        add_test(NAME tilemapgen_import COMMAND tmg_import_test "${TILEMAPGEN_FIXTURE_DIR}")
    endif()
    add_executable(tilemapgen_process_test EXCLUDE_FROM_ALL tests/tilemapgen_process_test.cpp
        editor/core/tilemapgenprocess.cpp editor/core/tilemapgenprocess.h)
    target_include_directories(tilemapgen_process_test PRIVATE editor/core)
    target_link_libraries(tilemapgen_process_test PRIVATE OTFormats Qt6::Core)
    set(TILEMAPGEN_DIRECTORY "" CACHE PATH "Local Tile Map Generator installation for integration tests")
    if(TILEMAPGEN_FIXTURE_DIR AND TILEMAPGEN_DIRECTORY)
        add_test(NAME tilemapgen_process COMMAND tilemapgen_process_test
            "${TILEMAPGEN_DIRECTORY}" "${TILEMAPGEN_FIXTURE_DIR}")
        set_tests_properties(tilemapgen_process PROPERTIES TIMEOUT 180)
    endif()
    add_test(NAME tilemapgen_dialog COMMAND DewralMapEditor --smoke-test --smoke-tilemapgen)
    set_tests_properties(tilemapgen_dialog PROPERTIES
        ENVIRONMENT "QT_QUICK_BACKEND=software;QML_IMPORT_PATH=$<TARGET_FILE_DIR:DewralMapEditor>/qml"
        TIMEOUT 30)
    add_executable(otbm_background_load_test EXCLUDE_FROM_ALL
        tests/otbm_background_load_test.cpp)
    target_include_directories(otbm_background_load_test PRIVATE libs/otformats)
    target_link_libraries(otbm_background_load_test PRIVATE OTFormats Qt6::Core)
    add_test(NAME otbm_background_load COMMAND otbm_background_load_test)
    add_executable(atlas_background_build_test EXCLUDE_FROM_ALL
        tests/atlas_background_build_test.cpp
        editor/map/mapservices.cpp
        editor/core/creaturestore.cpp)
    target_include_directories(atlas_background_build_test PRIVATE
        libs/otformats editor/map editor/core)
    target_link_libraries(atlas_background_build_test PRIVATE
        OTFormats Qt6::Core Qt6::Gui)
    add_test(NAME atlas_background_build COMMAND atlas_background_build_test)
    add_executable(map_generation_test EXCLUDE_FROM_ALL
        tests/map_generation_test.cpp
        editor/core/mapgeneration.cpp
    editor/core/rawmapgeneration.cpp
    editor/core/proceduralgeneration.cpp
        editor/core/generationlibrary.cpp
        editor/core/generationlibrary.h)
    target_include_directories(map_generation_test PRIVATE editor/core libs/otformats)
    target_link_libraries(map_generation_test PRIVATE OTFormats Qt6::Core Qt6::Concurrent)
    add_test(NAME map_generation COMMAND map_generation_test)
    get_target_property(_dme_creature_refresh_sources DewralMapEditor SOURCES)
    list(FILTER _dme_creature_refresh_sources INCLUDE REGEX
        "^editor/map/(mapview[^/]*|minimapview|aioperation|aishape|flooritems|mapservices|mappathbuilder|mapgroundclustergenerator|mapterraingenerator|mapterrainprofile|mapdungeongenerator)\\.(cpp|h)$")
    add_executable(map_creature_refresh_test EXCLUDE_FROM_ALL
        editor/core/mapgeneration.cpp
    editor/core/rawmapgeneration.cpp
    editor/core/proceduralgeneration.cpp
        editor/core/generationlibrary.cpp
        editor/core/generationlibrary.h
        editor/preview/ingamepreviewscene.cpp
        editor/preview/ingamepreviewview.cpp
        editor/map/maprhibackend.cpp
        tests/preview772.qrc
        editor/preview/ingamepreviewcontroller.cpp
        tests/map_creature_refresh_test.cpp
        editor/map/maprhiview.cpp
        editor/map/maprhiview.h
        editor/core/brushstore.cpp
        editor/core/creaturestore.cpp
        editor/core/doodadimage.cpp
        ${_dme_creature_refresh_sources})
    target_include_directories(map_creature_refresh_test PRIVATE
        libs/otformats editor/map editor/core)
    target_link_libraries(map_creature_refresh_test PRIVATE
        OTFormats DmeLuaScripts Qt6::Quick Qt6::Concurrent Qt6::GuiPrivate)
    qt_add_shaders(map_creature_refresh_test preview_test_shaders
        PREFIX "/shaders" BASE "editor/map/shaders"
        GLSL "300es,330" HLSL 50 MSL 12
        FILES editor/map/shaders/map.vert editor/map/shaders/map.frag)
    target_compile_definitions(map_creature_refresh_test PRIVATE DME_RENDER_TEST_HOOKS)
    target_compile_options(map_creature_refresh_test PRIVATE
        $<$<CXX_COMPILER_ID:MSVC>:/MP4>)
    add_test(NAME map_creature_refresh COMMAND map_creature_refresh_test)
    add_test(NAME map_creature_direction COMMAND map_creature_refresh_test --creature-direction-only)
    add_test(NAME map_view_position COMMAND map_creature_refresh_test --view-position-only)
    add_test(NAME map_item_locations COMMAND map_creature_refresh_test --item-locations-only)
    add_test(NAME map_rubber_band COMMAND map_creature_refresh_test --rubber-band-only)
    add_test(NAME map_raw_erase COMMAND map_creature_refresh_test --raw-erase-only)
    add_test(NAME map_goto_render COMMAND map_creature_refresh_test --goto-render-only)
    set_tests_properties(map_goto_render PROPERTIES
        ENVIRONMENT "QSG_RHI_BACKEND=opengl;QSG_RENDER_LOOP=basic" TIMEOUT 90)
    set_tests_properties(map_goto_render PROPERTIES ENVIRONMENT_MODIFICATION
        "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    set_tests_properties(map_creature_refresh map_creature_direction map_view_position map_item_locations map_rubber_band map_raw_erase PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=minimal" TIMEOUT 30)
    if(WIN32)
        set_tests_properties(map_creature_refresh map_creature_direction map_view_position map_item_locations map_rubber_band map_raw_erase PROPERTIES ENVIRONMENT
            "QT_QPA_PLATFORM=minimal;QT_QPA_PLATFORM_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QWindowsIntegrationPlugin>")
    endif()
    add_executable(ai_connection_test EXCLUDE_FROM_ALL
        tests/ai_connection_test.cpp
        editor/core/aiconnection.cpp
        editor/core/aiconnection.h
        editor/core/aimaptools.cpp
        editor/core/brushstore.cpp
        editor/core/creaturestore.cpp
        editor/core/doodadimage.cpp
        editor/core/generationlibrary.cpp
        editor/core/generationlibrary.h
        editor/core/mapgeneration.cpp
        editor/core/proceduralgeneration.cpp
        editor/core/rawmapgeneration.cpp
        editor/core/tilesetstore.cpp
        editor/mcp/mcpprotocol.cpp
        editor/preview/ingamepreviewscene.cpp
        tests/preview772.qrc
        ${_dme_creature_refresh_sources})
    target_include_directories(ai_connection_test PRIVATE
        libs/otformats editor/map editor/core editor/mcp)
    target_link_libraries(ai_connection_test PRIVATE
        OTFormats DmeLuaScripts Qt6::Quick Qt6::Concurrent Qt6::Network Qt6::Test)
    target_compile_definitions(ai_connection_test PRIVATE
        DME_MCP_PROGRAM="$<TARGET_FILE:dme-mcp>")
    add_dependencies(ai_connection_test dme-mcp)
    add_test(NAME ai_connection COMMAND ai_connection_test -platform offscreen)
    set_tests_properties(ai_connection PROPERTIES TIMEOUT 60
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    add_executable(activity_service_test EXCLUDE_FROM_ALL tests/activity_service_test.cpp editor/core/activityservice.cpp editor/core/documentmanager.cpp)
    target_include_directories(activity_service_test PRIVATE editor/core libs/otformats)
    target_link_libraries(activity_service_test PRIVATE OTFormats Qt6::Core Qt6::Network Qt6::Sql Qt6::Qml)
    target_link_libraries(activity_service_test PRIVATE Qt6::Concurrent)
    add_test(NAME activity_service COMMAND activity_service_test)
    set_tests_properties(activity_service PROPERTIES ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>" TIMEOUT 30)

    get_target_property(_dme_client_test_sources DewralMapEditor SOURCES)
    list(FILTER _dme_client_test_sources INCLUDE REGEX "^editor/.*\\.(cpp|h)$")
    list(REMOVE_ITEM _dme_client_test_sources editor/main.cpp)
    add_executable(client_load_service_test EXCLUDE_FROM_ALL
        tests/client_load_service_test.cpp ${_dme_client_test_sources})
    target_include_directories(client_load_service_test PRIVATE editor/core editor/map editor/mcp editor/preview libs/otformats)
    target_link_libraries(client_load_service_test PRIVATE OTFormats DmeLuaScripts DmeObjectEditor
        Qt6::Quick Qt6::GuiPrivate Qt6::Network Qt6::Concurrent Qt6::Sql)
    if(WIN32)
        target_link_libraries(client_load_service_test PRIVATE user32 dwmapi)
    endif()
    add_test(NAME client_load_service COMMAND client_load_service_test)
    set_tests_properties(client_load_service PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>" TIMEOUT 60)

    add_executable(work_timer_test EXCLUDE_FROM_ALL
        tests/work_timer_test.cpp editor/core/worktimerservice.cpp editor/core/documentmanager.cpp)
    target_include_directories(work_timer_test PRIVATE libs/otformats editor/core)
    target_link_libraries(work_timer_test PRIVATE OTFormats Qt6::Core Qt6::Gui)
    target_link_libraries(work_timer_test PRIVATE Qt6::Concurrent)
    add_test(NAME work_timer COMMAND work_timer_test)
    add_executable(document_recovery_test EXCLUDE_FROM_ALL
        tests/document_recovery_test.cpp
        editor/core/documentmanager.cpp)
    target_include_directories(document_recovery_test PRIVATE
        libs/otformats editor/core)
    target_link_libraries(document_recovery_test PRIVATE OTFormats Qt6::Core)
    target_link_libraries(document_recovery_test PRIVATE Qt6::Concurrent)
    add_test(NAME document_recovery COMMAND document_recovery_test)
    add_executable(document_session_test EXCLUDE_FROM_ALL
        tests/document_session_test.cpp editor/core/documentmanager.cpp)
    target_include_directories(document_session_test PRIVATE libs/otformats editor/core)
    target_link_libraries(document_session_test PRIVATE OTFormats Qt6::Core Qt6::Concurrent)
    add_test(NAME document_session COMMAND document_session_test)
    add_test(NAME document_tabs_smoke COMMAND DewralMapEditor --smoke-test --smoke-documents)
    set_tests_properties(document_session PROPERTIES TIMEOUT 45)
    if(WIN32)
        set_tests_properties(document_session PROPERTIES
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
    add_executable(creature_store_test EXCLUDE_FROM_ALL
        tests/creature_store_test.cpp
        editor/core/creaturefilter.cpp
        editor/core/creaturestore.cpp)
    target_include_directories(creature_store_test PRIVATE
        libs/otformats editor/core)
    target_link_libraries(creature_store_test PRIVATE Qt6::Core)
    add_test(NAME creature_store COMMAND creature_store_test)
    add_executable(update_version_test EXCLUDE_FROM_ALL
        tests/update_version_test.cpp
        editor/core/updateversion.cpp)
    target_include_directories(update_version_test PRIVATE editor/core)
    target_link_libraries(update_version_test PRIVATE Qt6::Core)
    add_test(NAME update_version COMMAND update_version_test)
    if(WIN32)
        set_tests_properties(otbm_numbered_zones otbm_legacy_subtypes otbm_compact_storage otbm_editing_storage
                             otbm_background_load atlas_background_build map_path_builder
                             map_terrain_generator map_terrain_profile map_dungeon_generator
                             map_ground_cluster_generator map_selection_rotation
                             document_recovery creature_store map_creature_refresh map_view_position map_item_locations map_rubber_band update_version
                             brushstore_advanced brushstore_border_variants
                             palette_visibility hotkey_settings lua_script_engine PROPERTIES
            ENVIRONMENT_MODIFICATION
                "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
endif()

set(DME_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/dist" CACHE PATH
    "Directory used for the built application and deployed Qt runtime")

# Started by AI apps over stdio; relays their MCP tool calls to the running editor.
add_executable(dme-mcp
    editor/mcp/main.cpp
    editor/mcp/mcpprotocol.cpp
    editor/mcp/mcpprotocol.h)
target_compile_features(dme-mcp PRIVATE cxx_std_20)
target_compile_definitions(dme-mcp PRIVATE DME_VERSION="${PROJECT_VERSION}")
target_link_libraries(dme-mcp PRIVATE Qt6::Core Qt6::Network)
set_target_properties(dme-mcp PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${DME_RUNTIME_OUTPUT_DIRECTORY}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${DME_RUNTIME_OUTPUT_DIRECTORY}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${DME_RUNTIME_OUTPUT_DIRECTORY}")
add_dependencies(DewralMapEditor dme-mcp)

set_target_properties(DewralMapEditor PROPERTIES
    OUTPUT_NAME "DME"
    WIN32_EXECUTABLE TRUE
    RUNTIME_OUTPUT_DIRECTORY "${DME_RUNTIME_OUTPUT_DIRECTORY}"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${DME_RUNTIME_OUTPUT_DIRECTORY}"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${DME_RUNTIME_OUTPUT_DIRECTORY}")

add_custom_command(TARGET DewralMapEditor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/data" "$<TARGET_FILE_DIR:DewralMapEditor>/data"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/editor/qml/themes/fluent/icons/LUCIDE-LICENSE.txt"
        "$<TARGET_FILE_DIR:DewralMapEditor>/LUCIDE-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/libs/lua/LICENSE.txt"
        "$<TARGET_FILE_DIR:DewralMapEditor>/LUA-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:DewralMapEditor>/docs"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/editor/preview/assets/OTCV8-LICENSE.txt"
        "$<TARGET_FILE_DIR:DewralMapEditor>/PREVIEW-FONT-LICENSE.txt"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/editor/preview/README.md"
        "$<TARGET_FILE_DIR:DewralMapEditor>/docs/ingame-preview.md"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/NOTICE"
        "$<TARGET_FILE_DIR:DewralMapEditor>/NOTICE"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_SOURCE_DIR}/docs/custom-map-generator.md"
        "${CMAKE_SOURCE_DIR}/docs/lua-api.md"
        "$<TARGET_FILE_DIR:DewralMapEditor>/docs"
)

if(WIN32)
    add_executable(DMEUpdater WIN32
        editor/updater/main.cpp
        editor/updater/resources.qrc
        editor/windows/DME.rc)
    target_compile_features(DMEUpdater PRIVATE cxx_std_20)
    target_link_libraries(DMEUpdater PRIVATE Qt6::Widgets)
    # The updater must use the same compiler and Qt runtime as the editor.
    add_dependencies(DewralMapEditor DMEUpdater)
    if(BUILD_TESTING)
        add_executable(updater_runtime_test EXCLUDE_FROM_ALL
            tests/updater_runtime_test.cpp editor/core/updaterruntime.cpp)
        target_include_directories(updater_runtime_test PRIVATE editor/core)
        target_link_libraries(updater_runtime_test PRIVATE Qt6::Core)
        add_test(NAME updater_runtime COMMAND updater_runtime_test "$<TARGET_FILE_DIR:DMEUpdater>")
        set_tests_properties(updater_runtime PROPERTIES TIMEOUT 45
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
        add_test(NAME dme_updater_startup COMMAND DMEUpdater --smoke-test)
        set_tests_properties(dme_updater_startup PROPERTIES TIMEOUT 15)
    endif()
    set_target_properties(DMEUpdater PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${DME_RUNTIME_OUTPUT_DIRECTORY}"
        RUNTIME_OUTPUT_DIRECTORY_DEBUG "${DME_RUNTIME_OUTPUT_DIRECTORY}"
        RUNTIME_OUTPUT_DIRECTORY_RELEASE "${DME_RUNTIME_OUTPUT_DIRECTORY}")
    add_custom_command(TARGET DMEUpdater POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                "$<TARGET_FILE:Qt6::Core>"
                "$<TARGET_FILE:Qt6::Gui>"
                "$<TARGET_FILE:Qt6::Widgets>"
                "$<TARGET_FILE_DIR:DMEUpdater>"
        VERBATIM)
    if(TARGET Qt6::QWindowsIntegrationPlugin)
        add_custom_command(TARGET DMEUpdater POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E make_directory
                    "$<TARGET_FILE_DIR:DMEUpdater>/platforms"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "$<TARGET_FILE:Qt6::QWindowsIntegrationPlugin>"
                    "$<TARGET_FILE_DIR:DMEUpdater>/platforms/qwindows.dll"
            VERBATIM)
    endif()

    get_target_property(_qmake_exe Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin_dir "${_qmake_exe}" DIRECTORY)
    find_program(WINDEPLOYQT_EXE windeployqt HINTS "${_qt_bin_dir}")
    if(WINDEPLOYQT_EXE)
        add_custom_command(TARGET DewralMapEditor POST_BUILD
            COMMAND "${CMAKE_COMMAND}"
                    "-DWINDEPLOYQT_EXECUTABLE=${WINDEPLOYQT_EXE}"
                    "-DQML_SOURCE_DIRECTORY=${CMAKE_SOURCE_DIR}/editor/qml"
                    "-DAPPLICATION_FILE=$<TARGET_FILE:DewralMapEditor>"
                    "-DAPPLICATION_DIRECTORY=$<TARGET_FILE_DIR:DewralMapEditor>"
                    -P "${CMAKE_SOURCE_DIR}/cmake/DeployQtRuntime.cmake"
            COMMENT "Deploying the minimal Qt runtime next to DME.exe"
            VERBATIM)
    else()
        message(WARNING "windeployqt was not found - the release executable may not start "
                        "outside Qt Creator (QML modules are missing). Run windeployqt manually.")
    endif()
endif()

if(WIN32)
    if(MSVC)
        # windeployqt may not find the compiler runtime outside a VS developer
        # shell. Resolve it through CMake so every portable package contains it.
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS_SKIP TRUE)
        include(InstallRequiredSystemLibraries)
        if(NOT CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS)
            message(FATAL_ERROR "The MSVC redistributable runtime could not be located")
        endif()
        get_filename_component(_dme_msvc_bin "${CMAKE_LINKER}" DIRECTORY)
        find_program(DME_RUNTIME_DUMPBIN dumpbin HINTS "${_dme_msvc_bin}" REQUIRED)
    endif()

    add_custom_target(package_release
        DEPENDS DewralMapEditor DMEUpdater dme-mcp
        COMMAND "${CMAKE_COMMAND}"
                "-DDEPLOYED_DIRECTORY=$<TARGET_FILE_DIR:DewralMapEditor>"
                "-DRELEASE_ROOT=${CMAKE_SOURCE_DIR}/release"
                "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}"
                "-DSTRIP_EXECUTABLE=${CMAKE_STRIP}"
                "-DSYSTEM_RUNTIME_LIBRARIES=${CMAKE_INSTALL_SYSTEM_RUNTIME_LIBS}"
                "-DRUNTIME_DEPENDENCY_COMMAND=${DME_RUNTIME_DUMPBIN}"
                "-DQT_CORE_FILE=$<TARGET_FILE:Qt6::Core>"
                -P "${CMAKE_SOURCE_DIR}/cmake/CreateReleasePackage.cmake"
        COMMENT "Creating the production Windows release package"
        VERBATIM)

    add_custom_target(package_source
        COMMAND "${CMAKE_COMMAND}"
                "-DSOURCE_ROOT=${CMAKE_SOURCE_DIR}"
                "-DRELEASE_ROOT=${CMAKE_SOURCE_DIR}/release"
                -P "${CMAKE_SOURCE_DIR}/cmake/CreateSourcePackage.cmake"
        COMMENT "Creating the source release package"
        VERBATIM)

    add_custom_target(package_checksums
        DEPENDS package_release package_source
        COMMAND "${CMAKE_COMMAND}"
                "-DRELEASE_ROOT=${CMAKE_SOURCE_DIR}/release"
                "-DRELEASE_VERSION=${PROJECT_VERSION}"
                "-DRELEASE_REPOSITORY=${DME_RELEASE_REPOSITORY}"
                -P "${CMAKE_SOURCE_DIR}/cmake/CreateChecksums.cmake"
        COMMENT "Generating release checksums and update manifest"
        VERBATIM)

    add_custom_target(package_all DEPENDS package_checksums)
endif()

qt_add_shaders(DewralMapEditor map_shaders
    PREFIX "/shaders"
    BASE "editor/map/shaders"
    GLSL "300es,330"
    HLSL 50
    MSL 12
    FILES editor/map/shaders/map.vert editor/map/shaders/map.frag)

if(BUILD_TESTING)
    # Test programs are EXCLUDE_FROM_ALL; the release workflow builds them all through this target.
    get_property(_dme_test_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
    list(FILTER _dme_test_targets INCLUDE REGEX "_test$")
    add_custom_target(dme_tests DEPENDS ${_dme_test_targets})
endif()
