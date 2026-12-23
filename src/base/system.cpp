// SPDX-License-Identifier: GPL-3.0-only
#include "base/system.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After the header above.
#include <shellapi.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#endif

#include <algorithm>
#include <cstdio>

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

std::optional<bool> systemIsDark() {
#if defined(_WIN32)
    DWORD light = 1;
    DWORD size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER,
                 L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
#elif defined(__APPLE__)
    // There is a value only when the windows are dark.
    const auto style = CFPreferencesCopyAppValue(CFSTR("AppleInterfaceStyle"),
                                                 kCFPreferencesCurrentApplication);
    if (style == nullptr) {
        return false;
    }
    CFRelease(style);
    return true;
#else
    return std::nullopt;
#endif
}

StringList argumentsOf(int argc, char **argv) {
    StringList result;
#ifdef _WIN32
    // As UTF-8, which the ordinary ones are not.
    (void)argc;
    (void)argv;
    int count = 0;
    if (auto **wide = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int index = 1; index < count; ++index) {
            const int size =
                WideCharToMultiByte(CP_UTF8, 0, wide[index], -1, nullptr, 0, nullptr, nullptr);
            std::string text(static_cast<std::size_t>(std::max(size, 1)), '\0');
            WideCharToMultiByte(CP_UTF8, 0, wide[index], -1, text.data(), size, nullptr, nullptr);
            text.pop_back(); // the zero at the end
            result.push_back(std::move(text));
        }
        LocalFree(static_cast<HLOCAL>(wide));
    }
#else
    for (int index = 1; index < argc; ++index) {
        result.emplace_back(argv[index]);
    }
#endif
    return result;
}

void showFatalError(const std::string &title, const std::string &message) {
    std::fprintf(stderr, "%s: %s\n", title.c_str(), message.c_str());
    std::fflush(stderr);
#ifdef _WIN32
    const auto wide = [](const std::string &text) {
        const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
        std::wstring result(static_cast<std::size_t>(std::max(size, 1)), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, result.data(), size);
        return result; // with the zero at the end
    };
    MessageBoxW(nullptr, wide(message).c_str(), wide(title).c_str(),
                MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
#endif
}

} // namespace eggbert
