// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <filesystem>
#include <string>

#ifdef _WIN32
// Not all of <windows.h>: its names get in the way of those of the interface.
extern "C" __declspec(dllimport) int __stdcall SetFileAttributesW(const wchar_t *,
                                                                  unsigned long);
#endif

namespace eggbert::test {

// Hides a file whose name begins with a dot. That is all it takes, except on
// Windows, where hidden files are marked as such.
inline bool hide([[maybe_unused]] const std::string &path) {
#ifdef _WIN32
    constexpr unsigned long hidden = 2; // FILE_ATTRIBUTE_HIDDEN
    const std::filesystem::path file(std::u8string(path.begin(), path.end()));
    return SetFileAttributesW(file.c_str(), hidden) != 0;
#else
    return true;
#endif
}

} // namespace eggbert::test
