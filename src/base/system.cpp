// SPDX-License-Identifier: GPL-3.0-only
#include "base/system.hpp"

#include "base/files.hpp"
#include "base/text.hpp"

namespace eggbert {

std::string systemName() {
#if defined(_WIN32)
    return "Windows";
#elif defined(__APPLE__)
    return "macOS";
#else
    for (const char *path : {"/etc/os-release", "/usr/lib/os-release"}) {
        const auto content = files::read(path, 1024 * 1024);
        for (const auto &line : text::split(content.value_or(std::string()), '\n')) {
            if (line.starts_with("PRETTY_NAME=")) {
                return text::replaced(line.substr(12), "\"", "");
            }
        }
    }
    return "Linux";
#endif
}

std::string processorName() {
#if defined(__x86_64__) || defined(_M_X64)
    return "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__i386__) || defined(_M_IX86)
    return "i386";
#else
    return "unknown";
#endif
}

} // namespace eggbert
