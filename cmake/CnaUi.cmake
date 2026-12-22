# SPDX-License-Identifier: GPL-3.0-only
# The target cnaui::cnaui from a cna-ui that is already built. The editor
# never compiles cna-ui or CNA: whoever works on them builds them.
#
#   EGGBERT_CNAUI_ROOT   the source checkout, for the headers
#   EGGBERT_CNAUI_BUILD  its finished build, for the libraries
include_guard(GLOBAL)

set(EGGBERT_CNAUI_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../libcna/cna-ui" CACHE PATH
    "cna-ui source checkout")
set(EGGBERT_CNAUI_BUILD "${EGGBERT_CNAUI_ROOT}/build" CACHE PATH "Finished build of cna-ui")

find_package(Freetype REQUIRED)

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
