#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# For the hosted CI: puts the libraries the editor is made with beside its
# checkout, at the commits named in .github/workflows/ci.yml.
# Usage: tools/fetch_libraries.sh <directory that gets libcna, harfbuzz and freetype>
set -eu
mkdir -p "$1/libcna"
cd "$1"
get() { # name, commit
    git init -q "libcna/$1"
    git -C "libcna/$1" fetch -q --depth 1 "https://github.com/libcna/$1" "$2"
    git -C "libcna/$1" checkout -q FETCH_HEAD
}
get cna-ui "$CNA_UI_COMMIT"
get cna "$CNA_COMMIT"
get sharp-runtime "$SHARP_RUNTIME_COMMIT"
get easy-gl "$EASY_GL_COMMIT"
get meta-gl "$META_GL_COMMIT"
git -C libcna/cna submodule update -q --init --depth 1 \
    third_party/SDL third_party/SDL_mixer third_party/draco
git clone -q --depth 1 --branch "$HARFBUZZ_VERSION" https://github.com/harfbuzz/harfbuzz harfbuzz
git clone -q --depth 1 --branch "$FREETYPE_VERSION" https://github.com/freetype/freetype freetype
