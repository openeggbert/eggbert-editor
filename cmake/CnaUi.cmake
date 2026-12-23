# SPDX-License-Identifier: GPL-3.0-only
# The target cnaui::cnaui from a cna-ui that is already built. The editor
# does not compile cna-ui or CNA: whoever works on them builds them.
#
#   EGGBERT_CNAUI_ROOT   the source checkout, for the headers
#   EGGBERT_CNAUI_BUILD  its finished build, for the libraries
#
# The exception is EGGBERT_BUILD_CNAUI, for Windows and macOS. The hosted CI
# uses it; do not use it on a machine where others work on cna-ui.
include_guard(GLOBAL)

set(EGGBERT_CNAUI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../libcna/cna-ui" CACHE PATH
    "cna-ui source checkout")
set(EGGBERT_CNAUI_BUILD "${EGGBERT_CNAUI_ROOT}/build" CACHE PATH "Finished build of cna-ui")

option(EGGBERT_BUILD_CNAUI "Compile cna-ui and CNA together with the editor" OFF)

find_package(Freetype REQUIRED)

if(EGGBERT_BUILD_CNAUI)
    # CNA is a shared library on Linux only. Elsewhere it consists of many
    # static ones, and only its own build knows how they belong together.
    set(CNAUI_BUILD_TESTS OFF CACHE BOOL "Build the CNAUI tests")
    set(CNAUI_BUILD_EXAMPLES OFF CACHE BOOL "Build the CNAUI example applications")
    if(WIN32)
        # CNA alone would take SDL's GPU interface only, which needs Direct3D 12
        # or Vulkan. Virtual machines and older graphics cards have neither, so
        # OpenGL comes first and the other is there for when that is missing.
        set(CNA_GRAPHICS_RENDERER OPENGL33 CACHE STRING "Default CNA renderer")
        set(CNA_GRAPHICS_RENDERERS "OPENGL33;SDLGPU" CACHE STRING "Linked CNA renderers")
        # Effects of XNA games; the editor has none, and they need more libraries.
        set(CNA_EASYGL_COMPILED_EFFECTS OFF CACHE BOOL "Compiled XNA effects with OpenGL")
    endif()
    add_subdirectory("${EGGBERT_CNAUI_ROOT}" cna-ui EXCLUDE_FROM_ALL SYSTEM)
    set(EGGBERT_CNA_RUNTIME "")
    set(EGGBERT_SDL_DIRECTORY "${CNA_SDL_PREBUILT_ROOT}/install/lib")
    file(GLOB_RECURSE EGGBERT_SDL_LIBRARIES
        "${CNA_SDL_PREBUILT_ROOT}/*/libSDL3*.so.*"
        "${CNA_SDL_PREBUILT_ROOT}/*/libSDL3*.dylib"
        "${CNA_SDL_PREBUILT_ROOT}/*/SDL3*.dll")
    # The same library may also lie where it was made.
    list(FILTER EGGBERT_SDL_LIBRARIES INCLUDE REGEX "/install/")
    if(NOT EGGBERT_SDL_LIBRARIES)
        message(FATAL_ERROR "The build of CNA left no SDL in '${CNA_SDL_PREBUILT_ROOT}'.")
    endif()
else()
    add_library(cnaui::cnaui INTERFACE IMPORTED GLOBAL)

    function(eggbert_find_cnaui_library variable name directory)
        # Not cached: the build may have moved or been made since.
        find_library(found NAMES ${name} PATHS "${EGGBERT_CNAUI_BUILD}/${directory}"
            PATH_SUFFIXES Release RelWithDebInfo NO_DEFAULT_PATH NO_CACHE)
        if(NOT found)
            message(FATAL_ERROR "The library ${name} of cna-ui was not found in "
                "'${EGGBERT_CNAUI_BUILD}/${directory}'. Build cna-ui first (see its README), or pass "
                "-DEGGBERT_CNAUI_ROOT=<checkout> and -DEGGBERT_CNAUI_BUILD=<its build>.")
        endif()
        set(${variable} "${found}" PARENT_SCOPE)
    endfunction()

    # Those that use others come first, as static libraries have to.
    set(libraries "")
    foreach(module fxml controls media application cna-adapter graphics base)
        target_include_directories(cnaui::cnaui SYSTEM INTERFACE
            "${EGGBERT_CNAUI_ROOT}/modules/${module}/include")
        if(module STREQUAL "cna-adapter")
            set(names cnaui_cna cnaui_cna_media)
        else()
            set(names cnaui_${module})
        endif()
        foreach(name IN LISTS names)
            eggbert_find_cnaui_library(library ${name} "modules/${module}")
            list(APPEND libraries "${library}")
        endforeach()
    endforeach()
    eggbert_find_cnaui_library(harfbuzz cnaui_harfbuzz ".")
    eggbert_find_cnaui_library(cna cna CNA)
    foreach(name IN ITEMS xml diagnostics tinyxml2 io runtime threading storage resources
            security_cryptography time_zone text component_model globalization uri core)
        eggbert_find_cnaui_library(library sharp_runtime_${name} CNA/SHARP_RUNTIME)
        list(APPEND runtime "${library}")
    endforeach()
    list(APPEND libraries "${harfbuzz}" ${FREETYPE_LIBRARIES} ${runtime} "${cna}")
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND NOT APPLE)
        # The modules use each other in both directions.
        list(PREPEND libraries "-Wl,--start-group")
        list(APPEND libraries "-Wl,--end-group")
        # As cna-ui links its own programs: objects of libcna.so stay in it
        # instead of being copied into the program, and it is loaded first.
        target_compile_options(cnaui::cnaui INTERFACE -fPIC)
        target_link_options(cnaui::cnaui INTERFACE
            "LINKER:--push-state,--as-needed" -lstdc++ "LINKER:--pop-state"
            "LINKER:-z,nocopyreloc" "LINKER:-z,text")
        list(PREPEND libraries "-Wl,--push-state,--no-as-needed" "${cna}" "-Wl,--pop-state")
    endif()
    target_link_libraries(cnaui::cnaui INTERFACE ${libraries})

    # Shared libraries the program needs beside the system's, for installing.
    set(EGGBERT_CNA_RUNTIME "${cna}")
    if(WIN32)
        file(GLOB EGGBERT_CNA_RUNTIME "${EGGBERT_CNAUI_BUILD}/CNA/*cna.dll"
            "${EGGBERT_CNAUI_BUILD}/CNA/Release/*cna.dll" "${EGGBERT_CNAUI_BUILD}/bin/*cna.dll")
    endif()
    set(EGGBERT_SDL_DIRECTORY "${EGGBERT_CNAUI_BUILD}/cna-sdl-prebuilt/install/lib")
    file(GLOB EGGBERT_SDL_LIBRARIES "${EGGBERT_SDL_DIRECTORY}/libSDL3*.so.*"
        "${EGGBERT_SDL_DIRECTORY}/libSDL3*.dylib"
        "${EGGBERT_CNAUI_BUILD}/cna-sdl-prebuilt/install/bin/SDL3*.dll")
endif()

# Their licence texts, for installing: "<name in the package>|<file>". The build
# of cna-ui knows which checkouts it was made from.
set(roots CNAUI_CNA_ROOT CNA_SHARP_RUNTIME_ROOT CNAUI_HARFBUZZ_ROOT easy-gl_SOURCE_DIR
    meta-gl_SOURCE_DIR)
if(EGGBERT_BUILD_CNAUI)
    foreach(root IN LISTS roots)
        set(EGGBERT_FROM_${root} "$CACHE{${root}}")
    endforeach()
else()
    load_cache("${EGGBERT_CNAUI_BUILD}" READ_WITH_PREFIX EGGBERT_FROM_ ${roots})
endif()
set(EGGBERT_FREETYPE_LICENCE "" CACHE FILEPATH
    "Licence text of FreeType, where it is linked into the program")
set(EGGBERT_LIBRARY_LICENCES "")
if(EGGBERT_FREETYPE_LICENCE)
    list(APPEND EGGBERT_LIBRARY_LICENCES "FreeType-LICENSE.txt|${EGGBERT_FREETYPE_LICENCE}")
endif()
if(MINGW)
    # Linked into the program as well; MSYS2 keeps the texts by package.
    get_filename_component(toolchain "${CMAKE_CXX_COMPILER}" DIRECTORY)
    foreach(package IN ITEMS crt winpthreads libgcc libstdc++ zlib)
        file(GLOB texts "${toolchain}/../share/licenses/${package}/*")
        if(NOT texts)
            message(WARNING "The licence text of ${package} was not found in "
                "'${toolchain}/../share/licenses'. Do not pass on packages of this build without it.")
        endif()
        foreach(text IN LISTS texts)
            get_filename_component(file "${text}" NAME)
            list(APPEND EGGBERT_LIBRARY_LICENCES "${package}-${file}|${text}")
        endforeach()
    endforeach()
endif()
foreach(licence IN ITEMS
        "CNA-LICENSE.txt|${EGGBERT_FROM_CNAUI_CNA_ROOT}/LICENSE"
        "CNA-NOTICE.md|${EGGBERT_FROM_CNAUI_CNA_ROOT}/NOTICE.md"
        "CNA-THIRD_PARTY_NOTICES.md|${EGGBERT_FROM_CNAUI_CNA_ROOT}/THIRD_PARTY_NOTICES.md"
        "SDL-LICENSE.txt|${EGGBERT_FROM_CNAUI_CNA_ROOT}/third_party/SDL/LICENSE.txt"
        "SDL_mixer-LICENSE.txt|${EGGBERT_FROM_CNAUI_CNA_ROOT}/third_party/SDL_mixer/LICENSE.txt"
        "sharp-runtime-LICENSE.txt|${EGGBERT_FROM_CNA_SHARP_RUNTIME_ROOT}/LICENSE"
        "easy-gl-LICENSE.txt|${EGGBERT_FROM_easy-gl_SOURCE_DIR}/LICENSE"
        "meta-gl-LICENSE.txt|${EGGBERT_FROM_meta-gl_SOURCE_DIR}/LICENSE"
        "Draco-LICENSE.txt|${EGGBERT_FROM_CNAUI_CNA_ROOT}/third_party/draco/LICENSE"
        "cgltf-LICENSE.txt|${EGGBERT_FROM_CNAUI_CNA_ROOT}/third_party/cgltf/LICENSE"
        "FAudio-LICENSE.txt|${EGGBERT_FROM_CNAUI_CNA_ROOT}/third_party/faudio-reverb/LICENSE"
        "HarfBuzz-COPYING.txt|${EGGBERT_FROM_CNAUI_HARFBUZZ_ROOT}/COPYING"
        "cna-ui-LICENSE.txt|${EGGBERT_CNAUI_ROOT}/LICENSE"
        "cna-ui-THIRD_PARTY_NOTICES.md|${EGGBERT_CNAUI_ROOT}/THIRD_PARTY_NOTICES.md"
        "DejaVu-LICENSE.txt|${EGGBERT_CNAUI_ROOT}/third_party/dejavu/LICENSE"
        "stb-LICENSE.txt|${EGGBERT_CNAUI_ROOT}/third_party/stb/LICENSE")
    if(licence MATCHES "^(easy|meta)-gl" AND NOT EGGBERT_FROM_easy-gl_SOURCE_DIR)
        continue() # CNA draws with something else here
    endif()
    string(REGEX REPLACE "^[^|]*[|]" "" file "${licence}")
    if(EXISTS "${file}")
        list(APPEND EGGBERT_LIBRARY_LICENCES "${licence}")
    else()
        message(WARNING "The licence text '${file}' was not found. Do not pass on packages "
            "of this build without it.")
    endif()
endforeach()
