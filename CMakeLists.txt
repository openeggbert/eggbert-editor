# SPDX-License-Identifier: GPL-3.0-only
cmake_minimum_required(VERSION 3.21)
project(EggbertEditor VERSION 0.4.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets)
if(BUILD_TESTING OR NOT DEFINED BUILD_TESTING)
    find_package(Qt6 6.2 REQUIRED COMPONENTS Test)
endif()

option(EGGBERT_SANITIZE "Build with address and undefined-behavior sanitizers" OFF)
if(MSVC)
    # The sources are UTF-8; without this MSVC reads them in the system's
    # code page and non-ASCII literals come out wrong.
    add_compile_options(/utf-8)
endif()
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    add_compile_options(-Wall -Wextra -Wpedantic)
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

# Everything of the application except main(), so tests can link it.
qt_add_library(eggbert_app STATIC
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
    src/app/metadata_dialog.cpp
    src/app/metadata_dialog.hpp
    src/app/minimap_widget.cpp
    src/app/minimap_widget.hpp
    src/app/statistics_panel.cpp
    src/app/recovery_store.cpp
    src/app/deploy_store.cpp
    src/app/catalog_translator.cpp
    src/app/catalog_texts.cpp
    src/app/doctor_texts.cpp
    src/app/core_texts.cpp
    src/app/campaign_dialog.cpp
    src/app/midi_synth.cpp
    src/app/qt_texts.cpp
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
target_link_libraries(eggbert_app PUBLIC Qt6::Widgets eggbert_world)
if(WIN32)
    # Windows' own MIDI playback (the media control interface).
    target_link_libraries(eggbert_app PUBLIC winmm)
endif()
target_compile_definitions(eggbert_app PUBLIC EGGBERT_EDITOR_VERSION="${PROJECT_VERSION}")
set_target_properties(eggbert_app PROPERTIES AUTOMOC ON)

# Documents shown by the Help menu, embedded so they are always available.
set(eggbert_documents docs/user-guide.md docs/user-guide.cs.md docs/format-notes.md NOTICE.md
    COPYING)
set_source_files_properties(docs/user-guide.md PROPERTIES QT_RESOURCE_ALIAS user-guide.md)
set_source_files_properties(docs/user-guide.cs.md PROPERTIES QT_RESOURCE_ALIAS user-guide.cs.md)
set_source_files_properties(docs/format-notes.md PROPERTIES QT_RESOURCE_ALIAS format-notes.md)
qt_add_resources(eggbert_app "documents" PREFIX "/docs" FILES ${eggbert_documents})
# Catalogues are read as `.ts` at run time: no Linguist tools are needed.
qt_add_resources(eggbert_app "translations" PREFIX "/translations"
    FILES translations/eggbert-editor_cs.ts)

qt_add_executable(eggbert-editor src/app/main.cpp)
target_link_libraries(eggbert-editor PRIVATE eggbert_app)
set_target_properties(eggbert-editor PROPERTIES
    WIN32_EXECUTABLE TRUE
    MACOSX_BUNDLE TRUE
    MACOSX_BUNDLE_BUNDLE_NAME "Eggbert Editor"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
)

# Installation: the program, desktop integration and documents. Qt comes from
# the system; nothing proprietary is installed.
include(GNUInstallDirs)
set(CMAKE_INSTALL_DOCDIR "${CMAKE_INSTALL_DATAROOTDIR}/doc/eggbert-editor")
install(TARGETS eggbert-editor
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    BUNDLE DESTINATION .)
install(FILES resources/eggbert-editor.desktop
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/applications")
install(FILES resources/eggbert-editor.svg
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/scalable/apps")
install(FILES COPYING NOTICE.md README.md docs/user-guide.md docs/user-guide.cs.md
    docs/format-notes.md
    DESTINATION "${CMAKE_INSTALL_DOCDIR}")
install(DIRECTORY docs/screenshots DESTINATION "${CMAKE_INSTALL_DOCDIR}/docs")

set(CPACK_PACKAGE_NAME "eggbert-editor")
set(CPACK_PACKAGE_VENDOR "Open Eggbert")
set(CPACK_PACKAGE_CONTACT "Open Eggbert <https://github.com/openeggbert/eggbert-editor>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "Lossless editor for Speedy Blupi and Speedy Eggbert world files")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/COPYING")
if(WIN32 OR APPLE)
    # A ZIP (Windows) or a disk image (macOS) that carries Qt along, gathered
    # by Qt's own deployment script at install time. The CI's Windows and macOS
    # jobs make these packages and start the program in them.
    if(COMMAND qt_generate_deploy_app_script)
        if(Qt6_VERSION VERSION_LESS 6.5)
            qt_generate_deploy_app_script(TARGET eggbert-editor
                FILENAME_VARIABLE eggbert_deploy_script NO_UNSUPPORTED_PLATFORM_ERROR)
        else()
            qt_generate_deploy_app_script(TARGET eggbert-editor
                OUTPUT_SCRIPT eggbert_deploy_script NO_UNSUPPORTED_PLATFORM_ERROR)
        endif()
        install(SCRIPT "${eggbert_deploy_script}")
    endif()
    if(MSVC)
        # What Visual C++ programs need, Qt's libraries too, and Windows itself
        # does not have.
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION "${CMAKE_INSTALL_BINDIR}")
        include(InstallRequiredSystemLibraries)
    endif()
    if(APPLE)
        # Gathering Qt changes the files, and macOS runs none whose signature
        # does not fit. This one names nobody; the system asks before the first
        # start.
        install(CODE "
            execute_process(COMMAND codesign --force --deep --sign -
                \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/eggbert-editor.app\" COMMAND_ERROR_IS_FATAL ANY)")
    endif()
    if(WIN32)
        set(CPACK_GENERATOR "ZIP")
    else()
        set(CPACK_GENERATOR "DragNDrop")
        # The GPL asks nobody to agree before opening the disk image.
        set(CPACK_DMG_SLA_USE_RESOURCE_FILE_LICENSE OFF)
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
set(CPACK_DEBIAN_PACKAGE_SUGGESTS "fluidsynth | timidity | wildmidi")
# Not from dpkg-shlibdeps: it knows only the names of the distribution the
# package is made on, and Ubuntu 24.04 has "t64" in names where Debian 13 has
# not. What it is built with is always enough.
set(eggbert_depends "")
foreach(library IN ITEMS core gui widgets)
    set(qt "(>= ${Qt6_VERSION_MAJOR}.${Qt6_VERSION_MINOR})")
    list(APPEND eggbert_depends "libqt6${library}6t64 ${qt} | libqt6${library}6 ${qt}")
endforeach()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    string(REGEX MATCH "^[0-9]+" compiler "${CMAKE_CXX_COMPILER_VERSION}")
    list(APPEND eggbert_depends "libstdc++6 (>= ${compiler})")
else()
    list(APPEND eggbert_depends "libstdc++6")
endif()
execute_process(COMMAND getconf GNU_LIBC_VERSION OUTPUT_VARIABLE libc ERROR_QUIET)
if(libc MATCHES "([0-9]+\\.[0-9]+)")
    list(APPEND eggbert_depends "libc6 (>= ${CMAKE_MATCH_1})")
else()
    list(APPEND eggbert_depends "libc6")
endif()
list(APPEND eggbert_depends "libgcc-s1")
list(JOIN eggbert_depends ", " CPACK_DEBIAN_PACKAGE_DEPENDS)
include(CPack)

include(CTest)
if(BUILD_TESTING)
    # Headless core tests: no Qt, no game assets.
    foreach(name layout le_reader world_probe world_view world_document world_stats offset_map tile_tools metadata object_ops hex_model doctor adaptive animation atlas_table editor_groups revision_convert new_world encyclopedia expert_edit custom_border game_convert installation campaign campaign_doors campaign_plan reachability stamp text_world text_world_document text_world_image merge scenario demo_recording view_transform)
        add_executable(${name}-test tests/${name}_test.cpp)
        target_link_libraries(${name}-test PRIVATE eggbert_world)
        add_test(NAME ${name} COMMAND ${name}-test)
    endforeach()

    # Application tests run without a display.
    foreach(name midi_synth probe_report document_file recovery_store deploy_store inflate campaign_pack cli world_renderer png_export game_assets main_window docks tools metadata_ui objects_ui inspector doctor_ui adaptive_ui workspace artwork_ui palette music_player animation_ui interface_ui recovery_ui convert_ui new_world_ui encyclopedia_ui experimental_ui convert_game_ui installation_ui campaign_ui stamps_ui merge_ui text_world_editor demo_viewer mobile_world_ui campaign_builder_ui translation)
        add_executable(${name}-test tests/${name}_test.cpp)
        target_link_libraries(${name}-test PRIVATE eggbert_app Qt6::Test)
        add_test(NAME ${name} COMMAND ${name}-test)
        set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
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
    set_tests_properties(smoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    # Informational options must work without any display.
    add_test(NAME version COMMAND eggbert-editor --version)
    set_tests_properties(version PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=xcb;DISPLAY=;WAYLAND_DISPLAY="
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

    # A test that waits for input (for example a dialog nobody answers) must
    # fail instead of blocking the run.
    get_property(eggbert_tests DIRECTORY PROPERTY TESTS)
    set_tests_properties(${eggbert_tests} PROPERTIES TIMEOUT 120)
    # Gathering Qt into the installed tree takes its time where that is done.
    set_tests_properties(install_smoke PROPERTIES TIMEOUT 600)

    # Opt-in check against real world files kept outside the repository.
    add_executable(sample_matrix-test tests/sample_matrix_test.cpp)
    target_link_libraries(sample_matrix-test PRIVATE eggbert_app Qt6::Test)
    add_test(NAME sample_matrix COMMAND sample_matrix-test)
    set_tests_properties(sample_matrix PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" SKIP_RETURN_CODE 77 TIMEOUT 600)
endif()
