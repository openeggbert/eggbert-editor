# SPDX-License-Identifier: GPL-3.0-only
# Builds files into the program: eggbert_embed_files(<target> <file>...) adds a
# source with the function resource() of src/base/resources.hpp. Run as a
# script (-DOUTPUT= -DROOT= -DFILES=) it writes that source.
if(CMAKE_SCRIPT_MODE_FILE)
    set(arrays "")
    set(entries "")
    set(number 0)
    string(REPLACE "|" ";" FILES "${FILES}")
    foreach(file IN LISTS FILES)
        file(READ "${ROOT}/${file}" hex HEX)
        string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
        string(APPEND arrays "constexpr unsigned char file${number}[] = {${bytes}0};\n")
        string(APPEND entries
            "    if (path == \"${file}\") {\n"
            "        return {reinterpret_cast<const char *>(file${number}), sizeof(file${number}) - 1};\n"
            "    }\n")
        math(EXPR number "${number} + 1")
    endforeach()
    file(WRITE "${OUTPUT}"
        "// Written by cmake/EmbedFiles.cmake.\n#include \"base/resources.hpp\"\n\n"
        "namespace {\n${arrays}} // namespace\n\n"
        "std::string_view eggbert::resource(std::string_view path) {\n${entries}    return {};\n}\n")
    return()
endif()

set(EGGBERT_EMBED_SCRIPT "${CMAKE_CURRENT_LIST_FILE}")
function(eggbert_embed_files target)
    set(output "${CMAKE_CURRENT_BINARY_DIR}/${target}_resources.cpp")
    set(inputs ${ARGN})
    list(TRANSFORM inputs PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
    string(REPLACE ";" "|" names "${ARGN}")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${CMAKE_COMMAND}" "-DOUTPUT=${output}" "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}"
                "-DFILES=${names}" -P "${EGGBERT_EMBED_SCRIPT}"
        DEPENDS ${inputs} "${EGGBERT_EMBED_SCRIPT}"
        VERBATIM)
    target_sources(${target} PRIVATE "${output}")
endfunction()
