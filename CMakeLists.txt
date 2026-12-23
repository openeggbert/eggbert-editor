# SPDX-License-Identifier: GPL-3.0-only
cmake_minimum_required(VERSION 3.25)
project(EggbertEditor VERSION 0.3.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

if(MINGW)
    # The program needs no libraries of the compiler beside it.
    set(ZLIB_USE_STATIC_LIBS ON)
    add_link_options(-static)
endif()
find_package(ZLIB REQUIRED) # for PNG files
include(CnaUi)

option(EGGBERT_SANITIZE "Build with address and undefined-behavior sanitizers" OFF)
if(MSVC)
    # The sources are UTF-8; without this MSVC reads them in the system's
    # code page and non-ASCII literals come out wrong.
    add_compile_options(/utf-8)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic)
    if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        # A mixin cannot know whether its base has what it replaces.
        add_compile_options(-Wno-inconsistent-missing-override)
    endif()
    if(EGGBERT_SANITIZE)
        add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=undefined
                            -fno-omit-frame-pointer)
        add_link_options(-fsanitize=address,undefined)
    endif()
endif()

add_library(eggbert_world STATIC
    src/world/adaptive.cpp
    src/world/adaptive.hpp
    src/world/animation.cpp
    src/world/animation.hpp
    src/world/atlas_table.cpp
    src/world/atlas_table.hpp
    src/world/doctor.cpp
    src/world/doctor.hpp
    src/world/hex_model.cpp
    src/world/hex_model.hpp
    src/world/layout.hpp
    src/world/le_reader.hpp
    src/world/metadata.cpp
    src/world/metadata.hpp
    src/world/editor_groups.cpp
    src/world/editor_groups.hpp
    src/world/object_animation_data.cpp
    src/world/object_animation_data.hpp
    src/world/object_catalog.cpp
    src/world/object_catalog.hpp
    src/world/object_ops.cpp
    src/world/object_ops.hpp
    src/world/offset_map.cpp
    src/world/offset_map.hpp
    src/world/profile.hpp
    src/world/revision_convert.cpp
    src/world/game_convert.cpp
    src/world/installation.cpp
    src/world/campaign.cpp
    src/world/stamp.cpp
    src/world/text_world.cpp
    src/world/text_world_document.cpp
    src/world/merge.cpp
    src/world/scenario.cpp
    src/world/text_world_image.cpp
    src/world/demo_recording.cpp
    src/world/campaign_doors.cpp
    src/world/campaign_plan.cpp
    src/world/reachability.cpp
    src/world/new_world.cpp
    src/world/encyclopedia.cpp
    src/world/custom_border.cpp
    src/world/revision_convert.hpp
    src/world/tile_tools.cpp
    src/world/tile_tools.hpp
    src/world/world_document.cpp
    src/world/world_document.hpp
    src/world/world_probe.cpp
    src/world/world_probe.hpp
    src/world/world_stats.cpp
    src/world/world_stats.hpp
    src/world/world_view.cpp
    src/world/world_view.hpp
)
target_include_directories(eggbert_world PUBLIC src)

# Texts, files, settings, translations and the like, for what the C++ library
# lacks. Independent of the user interface.
add_library(eggbert_base STATIC
    src/base/files.cpp
    src/base/files.hpp
    src/base/hash.cpp
    src/base/hash.hpp
    src/base/json.cpp
    src/base/json.hpp
    src/base/process.cpp
    src/base/process.hpp
    src/base/resources.hpp
    src/base/settings.cpp
    src/base/signal.hpp
    src/base/settings.hpp
    src/base/system.cpp
    src/base/system.hpp
    src/base/text.cpp
    src/base/text.hpp
    src/base/time.cpp
    src/base/time.hpp
    src/base/translation.cpp
    src/base/translation.hpp
    src/base/xml.cpp
    src/base/xml.hpp
)
target_include_directories(eggbert_base PUBLIC src)
if(APPLE)
    target_link_libraries(eggbert_base PUBLIC "-framework CoreFoundation")
endif()
# Documents shown by the Help menu and the translations, built into the
# program so they are always available.
include(EmbedFiles)
eggbert_embed_files(eggbert_base docs/user-guide.md docs/user-guide.cs.md docs/format-notes.md
    NOTICE.md COPYING COPYING.EXCEPTION translations/eggbert-editor_cs.ts)

# Pictures and drawing, and the controls and windows the editor is made of.
add_library(eggbert_ui STATIC
    src/app/colour.cpp
    src/app/colour.hpp
    src/app/drawing.cpp
    src/app/drawing.hpp
    src/app/geometry.hpp
    src/app/picture.cpp
    src/app/picture.hpp
    src/app/timer.hpp
    src/ui/action.cpp
    src/ui/action.hpp
    src/ui/containers.cpp
    src/ui/containers.hpp
    src/ui/controls.cpp
    src/ui/controls.hpp
    src/ui/dialog.cpp
    src/ui/dialog.hpp
    src/ui/docks.cpp
    src/ui/docks.hpp
    src/ui/document_view.cpp
    src/ui/document_view.hpp
    src/ui/file_dialog.cpp
    src/ui/file_dialog.hpp
    src/ui/headless.cpp
    src/ui/headless.hpp
    src/ui/list_box.cpp
    src/ui/list_box.hpp
    src/ui/painted.cpp
    src/ui/painted.hpp
    src/ui/theme.cpp
    src/ui/theme.hpp
    src/ui/tree_box.cpp
    src/ui/tree_box.hpp
    src/ui/status_bar.hpp
    src/ui/widget.hpp
)
target_link_libraries(eggbert_ui PUBLIC eggbert_base cnaui::cnaui PRIVATE ZLIB::ZLIB)

# Everything of the application except main(), so tests can link it.
add_library(eggbert_app STATIC
    src/app/appearance.cpp
    src/app/appearance.hpp
    src/app/diagnostics_panel.cpp
    src/app/diagnostics_panel.hpp
    src/app/cli.cpp
    src/app/cli.hpp
    src/app/document_file.cpp
    src/app/document_file.hpp
    src/app/document_tab.cpp
    src/app/document_tab.hpp
    src/app/game_assets.cpp
    src/app/game_assets.hpp
    src/app/hex_view.cpp
    src/app/hex_view.hpp
    src/app/inspector_panel.cpp
    src/app/inspector_panel.hpp
    src/app/main_window.cpp
    src/app/main_window_prompts.cpp
    src/app/metadata_dialog.cpp
    src/app/metadata_dialog.hpp
    src/app/minimap_widget.cpp
    src/app/minimap_widget.hpp
    src/app/statistics_panel.cpp
    src/app/recovery_store.cpp
    src/app/deploy_store.cpp
    src/app/catalog_texts.cpp
    src/app/doctor_texts.cpp
    src/app/core_texts.cpp
    src/app/campaign_dialog.cpp
    src/app/midi_synth.cpp
    src/app/conversion_texts.cpp
    src/app/campaign_pack.cpp
    src/app/recovery_store.hpp
    src/app/smoke_test.cpp
    src/app/smoke_test.hpp
    src/app/sprite_icons.cpp
    src/app/tool_icons.cpp
    src/app/tool_icons.hpp
    src/app/sprite_icons.hpp
    src/app/statistics_panel.hpp
    src/app/main_window.hpp
    src/app/music_player.cpp
    src/app/music_player.hpp
    src/app/objects_panel.cpp
    src/app/objects_panel.hpp
    src/app/palette_panel.cpp
    src/app/text_world_editor.cpp
    src/app/installation_session.cpp
    src/app/installation_panel.cpp
    src/app/encyclopedia_dialog.cpp
    src/app/palette_panel.hpp
    src/app/png_export.cpp
    src/app/svg_export.cpp
    src/app/inflate.cpp
    src/app/stamp_thumbnail.cpp
    src/app/demo_viewer.cpp
    src/app/png_export.hpp
    src/app/png_export_dialog.cpp
    src/app/png_export_dialog.hpp
    src/app/probe_report.cpp
    src/app/probe_report.hpp
    src/app/view_transform.hpp
    src/app/world_canvas.cpp
    src/app/world_canvas.hpp
    src/app/world_renderer.cpp
    src/app/world_renderer.hpp
)
target_include_directories(eggbert_app PUBLIC src)
target_link_libraries(eggbert_app PUBLIC eggbert_ui eggbert_world
    PRIVATE ZLIB::ZLIB)
if(WIN32)
    # Windows' own MIDI playback (the media control interface).
    target_link_libraries(eggbert_app PUBLIC winmm)
endif()
target_compile_definitions(eggbert_app PUBLIC EGGBERT_EDITOR_VERSION="${PROJECT_VERSION}")

add_executable(eggbert-editor src/app/main.cpp)
target_link_libraries(eggbert-editor PRIVATE eggbert_app)
if(WIN32 AND EGGBERT_BUILD_CNAUI)
    # CNA has two ways to draw here, see cmake/CnaUi.cmake.
    target_compile_definitions(eggbert-editor PRIVATE EGGBERT_SECOND_RENDERER)
endif()
set_target_properties(eggbert-editor PROPERTIES
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "Eggbert Editor"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)

# Installation: the program, the libraries it was built with that no system
# has (CNA and its SDL), desktop integration and documents.
include(GNUInstallDirs)
set(CMAKE_INSTALL_DOCDIR "${CMAKE_INSTALL_DATAROOTDIR}/doc/eggbert-editor")
install(TARGETS eggbert-editor
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    BUNDLE DESTINATION .)
if(WIN32)
    install(FILES ${EGGBERT_CNA_RUNTIME} ${EGGBERT_SDL_LIBRARIES}
        DESTINATION "${CMAKE_INSTALL_BINDIR}")
elseif(APPLE)
    set(eggbert_library_dir "eggbert-editor.app/Contents/Frameworks")
    set_target_properties(eggbert-editor PROPERTIES INSTALL_RPATH "@executable_path/../Frameworks")
    install(FILES ${EGGBERT_CNA_RUNTIME} ${EGGBERT_SDL_LIBRARIES}
        DESTINATION "${eggbert_library_dir}")
    # Installing changes the files, and macOS runs none whose signature does
    # not fit. This one names nobody; the system asks before the first start.
    install(CODE "
        execute_process(COMMAND codesign --force --deep --sign -
            \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/eggbert-editor.app\" COMMAND_ERROR_IS_FATAL ANY)")
else()
    # In a directory of their own, so that they are nobody else's libraries.
    set(eggbert_library_dir "${CMAKE_INSTALL_LIBDIR}/eggbert-editor")
    file(RELATIVE_PATH to_libraries "/${CMAKE_INSTALL_BINDIR}" "/${eggbert_library_dir}")
    set_target_properties(eggbert-editor PROPERTIES INSTALL_RPATH "$ORIGIN/${to_libraries}")
    install(PROGRAMS ${EGGBERT_CNA_RUNTIME} ${EGGBERT_SDL_LIBRARIES}
        DESTINATION "${eggbert_library_dir}")
    # CNA looks for SDL where it was built; from now on, beside itself. Its
    # names for a debugger are left out: they are most of the file.
    get_filename_component(cna_name "${EGGBERT_CNA_RUNTIME}" NAME)
    install(CODE "
        set(cna \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${eggbert_library_dir}/${cna_name}\")
        file(RPATH_SET FILE \"\${cna}\" NEW_RPATH \"\\$ORIGIN\")
        execute_process(COMMAND \"${CMAKE_STRIP}\" --strip-unneeded \"\${cna}\")")
endif()
install(FILES resources/eggbert-editor.desktop
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/applications")
install(FILES resources/eggbert-editor.svg
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/scalable/apps")
install(FILES COPYING COPYING.EXCEPTION NOTICE.md README.md docs/user-guide.md docs/user-guide.cs.md
    docs/format-notes.md
    DESTINATION "${CMAKE_INSTALL_DOCDIR}")
install(DIRECTORY docs/screenshots DESTINATION "${CMAKE_INSTALL_DOCDIR}/docs")
# The licences of what is linked into the program or lies beside it.
foreach(licence IN LISTS EGGBERT_LIBRARY_LICENCES)
    string(REPLACE "|" ";" licence "${licence}")
    list(GET licence 0 name)
    list(GET licence 1 file)
    install(FILES "${file}" DESTINATION "${CMAKE_INSTALL_DOCDIR}/licenses" RENAME "${name}")
endforeach()

set(CPACK_PACKAGE_NAME "eggbert-editor")
# Without the information for debuggers, which is most of the program.
set(CPACK_STRIP_FILES TRUE)
set(CPACK_PACKAGE_VENDOR "Open Eggbert")
set(CPACK_PACKAGE_CONTACT "Open Eggbert <https://github.com/openeggbert/eggbert-editor>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "Lossless editor for Speedy Blupi and Speedy Eggbert world files")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/COPYING")
if(WIN32 OR APPLE)
    # A ZIP (Windows) or a disk image (macOS) with the libraries inside.
    # Not verified with cna-ui on these systems yet.
    if(WIN32)
        set(CPACK_GENERATOR "ZIP")
    else()
        set(CPACK_GENERATOR "DragNDrop")
    endif()
else()
    set(CPACK_GENERATOR "TGZ;DEB")
endif()
set(CPACK_SOURCE_GENERATOR "TGZ")
set(CPACK_SOURCE_IGNORE_FILES "/build[^/]*/;/\\.git/;/CMakeUserPresets\\.json$")
set(CPACK_DEBIAN_PACKAGE_SECTION "games")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://github.com/openeggbert/eggbert-editor")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
# Listening to a game's music uses an installed MIDI player; none is required.
# SDL looks for the desktop's libraries when it starts and names none of them.
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "libx11-6, libxext6, libxcursor1, libxi6, libxrandr2, libxkbcommon0, libgl1, libasound2t64 | libasound2")
set(CPACK_DEBIAN_PACKAGE_SUGGESTS "fluidsynth | timidity | wildmidi")
find_program(EGGBERT_DPKG_SHLIBDEPS dpkg-shlibdeps)
if(EGGBERT_DPKG_SHLIBDEPS)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    # The libraries inside the package are not another package's.
    get_filename_component(eggbert_cna_directory "${EGGBERT_CNA_RUNTIME}" DIRECTORY)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS_PRIVATE_DIRS "${eggbert_cna_directory}"
        "${EGGBERT_SDL_DIRECTORY}")
else()
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "libstdc++6, libfreetype6, zlib1g, libzstd1")
endif()
include(CPack)

include(CTest)
if(BUILD_TESTING)
    # Tests of the core: neither windows nor game assets.
    foreach(name layout le_reader world_probe world_view world_document world_stats offset_map tile_tools metadata object_ops hex_model doctor adaptive animation atlas_table editor_groups revision_convert new_world encyclopedia expert_edit custom_border game_convert installation campaign campaign_doors campaign_plan reachability stamp text_world text_world_document text_world_image merge scenario demo_recording view_transform)
        add_executable(${name}-test tests/${name}_test.cpp)
        target_link_libraries(${name}-test PRIVATE eggbert_world)
        add_test(NAME ${name} COMMAND ${name}-test)
    endforeach()

    # Tests of the application need no display: windows are only worked in
    # memory (src/ui/headless.hpp).
    foreach(name base document_view file_dialog midi_synth probe_report document_file recovery_store deploy_store inflate campaign_pack cli world_renderer png_export game_assets main_window docks tools metadata_ui objects_ui inspector doctor_ui adaptive_ui workspace artwork_ui palette music_player animation_ui interface_ui recovery_ui convert_ui new_world_ui encyclopedia_ui experimental_ui convert_game_ui installation_ui campaign_ui stamps_ui merge_ui text_world_editor demo_viewer mobile_world_ui campaign_builder_ui translation)
        add_executable(${name}-test tests/${name}_test.cpp)
        target_link_libraries(${name}-test PRIVATE eggbert_app)
        add_test(NAME ${name} COMMAND ${name}-test)
    endforeach()

    # A stand-in MIDI player for the two tests that start one.
    add_executable(standin-player tests/standin_player.cpp)
    foreach(name palette music_player)
        add_dependencies(${name}-test standin-player)
        target_compile_definitions(${name}-test PRIVATE
            EGGBERT_STANDIN_PLAYER="$<TARGET_FILE:standin-player>")
    endforeach()

    # The built program's own self check, then the same from an installed tree.
    # The headless commands of the built program, without any display.
    add_test(NAME cli_usage COMMAND eggbert-editor info)
    set_tests_properties(cli_usage PROPERTIES WILL_FAIL TRUE TIMEOUT 60)
    add_test(NAME smoke COMMAND eggbert-editor --smoke-test)
    # Informational options must work without any display.
    add_test(NAME version COMMAND eggbert-editor --version)
    set_tests_properties(version PROPERTIES
        ENVIRONMENT "DISPLAY=;WAYLAND_DISPLAY="
        PASS_REGULAR_EXPRESSION "Eggbert Editor ${PROJECT_VERSION}")
    # Where an installation puts the program, relative to its prefix.
    if(APPLE)
        set(eggbert_installed_program "eggbert-editor.app/Contents/MacOS/eggbert-editor")
    else()
        set(eggbert_installed_program
            "${CMAKE_INSTALL_BINDIR}/eggbert-editor${CMAKE_EXECUTABLE_SUFFIX}")
    endif()
    add_test(NAME install_smoke
        COMMAND "${CMAKE_COMMAND}" -DBUILD_DIR=${CMAKE_BINARY_DIR}
                -DPREFIX=${CMAKE_BINARY_DIR}/install-smoke
                -DPROGRAM=${eggbert_installed_program} -DCONFIG=$<CONFIG> -P
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/install_smoke.cmake")

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_FOUND)
        add_test(NAME translation_catalogue
            COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tools/check_translations.py"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()

    # A test that waits for input (for example a dialog nobody answers) must
    # fail instead of blocking the run.
    get_property(eggbert_tests DIRECTORY PROPERTY TESTS)
    set_tests_properties(${eggbert_tests} PROPERTIES TIMEOUT 120)
    set_tests_properties(install_smoke PROPERTIES TIMEOUT 600)

    # Opt-in check against real world files kept outside the repository.
    add_executable(sample_matrix-test tests/sample_matrix_test.cpp)
    target_link_libraries(sample_matrix-test PRIVATE eggbert_app)
    add_test(NAME sample_matrix COMMAND sample_matrix-test)
    set_tests_properties(sample_matrix PROPERTIES
        SKIP_RETURN_CODE 77 TIMEOUT 600)
endif()
