// SPDX-License-Identifier: GPL-3.0-only
#include "base/settings.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

#include "base/files.hpp"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace eggbert {

namespace {

constexpr std::string_view emptyListMark = "@Invalid()";

bool isPlainKeyCharacter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_' || c == '-' || c == '.';
}

std::string escapedKey(std::string_view key) {
    std::string result;
    for (const auto c : text::decode(key)) {
        if (c == '/') {
            result += '\\';
        } else if (c < 0x80 && isPlainKeyCharacter(static_cast<char>(c))) {
            result += static_cast<char>(c);
        } else if (c < 0x100) {
            result += '%' + text::padded(c, 2, '0', 16);
        } else {
            result += "%U" + text::padded(c, 4, '0', 16);
        }
    }
    // Digits are upper case in the files.
    for (std::size_t at = 0; at < result.size(); ++at) {
        if (result[at] == '%') {
            const auto count = at + 1 < result.size() && result[at + 1] == 'U' ? 5u : 2u;
            for (std::size_t digit = at + 1; digit <= at + count && digit < result.size(); ++digit) {
                if (result[digit] >= 'a' && result[digit] <= 'f') {
                    result[digit] = static_cast<char>(result[digit] - 32);
                }
            }
        }
    }
    return result;
}

std::string unescapedKey(std::string_view key) {
    std::string result;
    for (std::size_t at = 0; at < key.size(); ++at) {
        if (key[at] == '\\') {
            result += '/';
            continue;
        }
        if (key[at] == '%') {
            const bool wide = at + 1 < key.size() && (key[at + 1] == 'U' || key[at + 1] == 'u');
            const auto digits = key.substr(std::min(key.size(), at + (wide ? 2 : 1)), wide ? 4 : 2);
            const auto code = text::toInteger(digits, 16);
            if (code && digits.size() == (wide ? 4u : 2u) && *code >= 0) {
                result += text::encode(static_cast<char32_t>(*code));
                at += wide ? 5 : 2;
                continue;
            }
        }
        result += key[at];
    }
    return result;
}

} // namespace

IniDocument::IniDocument(std::string_view contents) {
    std::string section;
    if (contents.starts_with("\xEF\xBB\xBF")) {
        contents.remove_prefix(3);
    }
    while (!contents.empty()) {
        // A line ends at a line break that is not escaped.
        std::size_t end = 0;
        while (end < contents.size() && contents[end] != '\n') {
            end += contents[end] == '\\' && end + 1 < contents.size() ? 2 : 1;
        }
        end = std::min(end, contents.size());
        const auto line = text::trimmed(contents.substr(0, end));
        contents.remove_prefix(std::min(contents.size(), end + 1));
        if (line.empty() || line.starts_with(';') || line.starts_with('#')) {
            continue;
        }
        if (line.starts_with('[')) {
            const auto name = text::trimmed(line.substr(1, line.find(']') - 1));
            section = text::equalsIgnoringCase(name, "general") ? std::string()
                      : text::equalsIgnoringCase(name, "%general")
                          ? name.substr(1) + '/'
                          : unescapedKey(name) + '/';
            continue;
        }
        if (const auto equals = line.find('='); equals != std::string::npos) {
            setRaw(section + unescapedKey(text::trimmed(std::string_view(line).substr(0, equals))),
                   text::trimmed(std::string_view(line).substr(equals + 1)));
        }
    }
}

const std::string *IniDocument::raw(std::string_view key) const {
    const auto found = std::ranges::find(entries_, key, &Entry::key);
    return found == entries_.end() ? nullptr : &found->raw;
}

void IniDocument::setRaw(std::string_view key, std::string value) {
    const auto found = std::ranges::find(entries_, key, &Entry::key);
    if (found != entries_.end()) {
        found->raw = std::move(value);
    } else {
        entries_.push_back({std::string(key), std::move(value)});
    }
}

void IniDocument::remove(std::string_view key) {
    std::erase_if(entries_, [&](const Entry &entry) { return entry.key == key; });
}

std::string IniDocument::contents() const {
    std::vector<std::string> sections;
    const auto sectionOf = [](const Entry &entry) {
        const auto slash = entry.key.find('/');
        return slash == std::string::npos ? std::string() : entry.key.substr(0, slash);
    };
    for (const auto &entry : entries_) {
        if (std::ranges::find(sections, sectionOf(entry)) == sections.end()) {
            sections.push_back(sectionOf(entry));
        }
    }
    std::ranges::stable_partition(sections, [](const auto &name) { return name.empty(); });
    std::string result;
    for (const auto &section : sections) {
        result += result.empty() ? "[" : "\n[";
        result += section.empty()                                    ? "General"
                  : text::equalsIgnoringCase(section, "general") ? '%' + section
                                                                     : escapedKey(section);
        result += "]\n";
        for (const auto &entry : entries_) {
            if (sectionOf(entry) == section) {
                result += escapedKey(std::string_view(entry.key)
                                         .substr(section.empty() ? 0 : section.size() + 1)) +
                          '=' + entry.raw + '\n';
            }
        }
    }
    return result;
}

StringList IniDocument::decode(std::string_view raw) {
    if (raw == emptyListMark) {
        return {};
    }
    StringList values{""};
    bool quoted = false;
    bool wasQuoted = false;
    std::size_t kept = 0; // characters that trimming must not take
    const auto finish = [&] {
        auto &value = values.back();
        while (value.size() > kept && (value.back() == ' ' || value.back() == '\t')) {
            value.pop_back();
        }
        // "@@" stands for one at the beginning, which marks other types.
        if (value.starts_with("@@")) {
            value.erase(0, 1);
        }
    };
    for (std::size_t at = 0; at < raw.size(); ++at) {
        const char c = raw[at];
        auto &value = values.back();
        if (c == '"') {
            quoted = !quoted;
            wasQuoted = true;
            kept = value.size();
        } else if (c == ',' && !quoted) {
            finish();
            values << std::string();
            kept = 0;
            wasQuoted = false;
        } else if ((c == ' ' || c == '\t') && !quoted && value.empty() && !wasQuoted) {
            continue;
        } else if (c == ';' && !quoted) {
            break; // a comment
        } else if (c == '\\' && at + 1 < raw.size()) {
            const char escape = raw[++at];
            constexpr std::string_view names = "abfnrtv\"?'\\";
            constexpr std::string_view codes = "\a\b\f\n\r\t\v\"?'\\";
            const auto isDigit = [&](std::size_t where, int base) {
                return where < raw.size() &&
                       text::toInteger(raw.substr(where, 1), base).has_value() &&
                       raw[where] != ' ';
            };
            if (const auto known = names.find(escape); known != std::string_view::npos) {
                value += codes[known];
            } else if (escape == 'x' || (escape >= '0' && escape <= '7')) {
                const int base = escape == 'x' ? 16 : 8;
                std::uint32_t code = 0;
                if (escape == 'x') {
                    ++at;
                }
                const auto start = at;
                while (isDigit(at, base) && at - start < 8) {
                    code = code * static_cast<std::uint32_t>(base) +
                           static_cast<std::uint32_t>(*text::toInteger(raw.substr(at, 1), base));
                    ++at;
                }
                --at;
                // Characters outside the basic plane are written as two halves.
                if (code >= 0xD800 && code < 0xDC00 && raw.substr(at + 1).starts_with("\\x")) {
                    const auto low = text::toInteger(raw.substr(at + 3, 4), 16);
                    if (low && *low >= 0xDC00 && *low < 0xE000) {
                        code = 0x10000 + ((code - 0xD800) << 10) +
                               static_cast<std::uint32_t>(*low - 0xDC00);
                        at += 6;
                    }
                }
                value += text::encode(static_cast<char32_t>(code));
            }
            kept = value.size();
        } else {
            value += c;
        }
    }
    finish();
    return values;
}

std::string IniDocument::encode(const StringList &values, bool list) {
    if (values.empty()) {
        return list ? std::string(emptyListMark) : std::string();
    }
    std::string result;
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) {
            result += ", ";
        }
        auto value = values[index];
        if (value.starts_with('@')) {
            value.insert(0, 1, '@');
        }
        std::string escaped;
        bool quotes = value.empty() ? list : value.front() == ' ' || value.back() == ' ';
        bool digitsFollow = false; // after \x.. a digit would be read as part of it
        for (const char c : value) {
            constexpr std::string_view names = "abfnrtv\"\\";
            constexpr std::string_view codes = "\a\b\f\n\r\t\v\"\\";
            quotes = quotes || c == ';' || c == ',' || c == '=';
            const bool hexDigit = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                                  (c >= 'A' && c <= 'F');
            if (const auto known = codes.find(c); known != std::string_view::npos) {
                escaped += '\\';
                escaped += names[known];
                digitsFollow = false;
            } else if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F ||
                       (digitsFollow && hexDigit)) {
                escaped += "\\x" + text::padded(static_cast<unsigned char>(c), 1, '0', 16);
                digitsFollow = true;
            } else {
                escaped += c;
                digitsFollow = false;
            }
        }
        result += quotes ? '"' + escaped + '"' : escaped;
    }
    return result;
}

namespace {

// How the three systems keep a value. Lists and texts are told apart only
// when writing.
#if defined(_WIN32)

struct RegistryPlace {
    std::wstring path;
    std::wstring name;
    explicit RegistryPlace(std::string_view key) {
        auto folder = "Software\\" + files::organizationName() + '\\' + files::applicationName();
        const auto slash = key.rfind('/');
        if (slash != std::string_view::npos) {
            folder += '\\' + text::replaced(std::string(key.substr(0, slash)), "/", "\\");
            key.remove_prefix(slash + 1);
        }
        const auto utf16 = [](std::string_view text) {
            std::wstring result(text.size(), L'\0');
            const auto count = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                                   static_cast<int>(text.size()), result.data(),
                                                   static_cast<int>(result.size()));
            result.resize(static_cast<std::size_t>(std::max(0, count)));
            return result;
        };
        path = utf16(folder);
        name = utf16(key);
    }
};

std::string utf8(std::wstring_view text) {
    std::string result(text.size() * 3, '\0');
    const auto count =
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(),
                            static_cast<int>(result.size()), nullptr, nullptr);
    result.resize(static_cast<std::size_t>(std::max(0, count)));
    return result;
}

std::optional<StringList> stored(std::string_view key) {
    const RegistryPlace place(key);
    DWORD type = 0;
    DWORD bytes = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, place.path.c_str(), place.name.c_str(), RRF_RT_ANY, &type,
                     nullptr, &bytes) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    if (type == REG_DWORD) {
        DWORD value = 0;
        bytes = sizeof value;
        RegGetValueW(HKEY_CURRENT_USER, place.path.c_str(), place.name.c_str(), RRF_RT_REG_DWORD,
                     nullptr, &value, &bytes);
        return StringList{std::to_string(static_cast<std::int32_t>(value))};
    }
    std::wstring buffer(bytes / sizeof(wchar_t) + 1, L'\0');
    bytes = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
    if ((type != REG_SZ && type != REG_MULTI_SZ) ||
        RegGetValueW(HKEY_CURRENT_USER, place.path.c_str(), place.name.c_str(), RRF_RT_ANY,
                     nullptr, buffer.data(), &bytes) != ERROR_SUCCESS) {
        return std::nullopt;
    }
    StringList values;
    std::wstring_view rest = buffer;
    while (!rest.empty()) {
        const auto end = std::min(rest.size(), rest.find(L'\0'));
        if (end == 0 && type == REG_MULTI_SZ) {
            break;
        }
        values << utf8(rest.substr(0, end));
        if (type == REG_SZ) {
            break;
        }
        rest.remove_prefix(std::min(rest.size(), end + 1));
    }
    if (values.size() == 1 && values[0] == emptyListMark) {
        values.clear();
    }
    return values;
}

void store(std::string_view key, const std::optional<StringList> &values, bool list) {
    const RegistryPlace place(key);
    if (!values) {
        RegDeleteKeyValueW(HKEY_CURRENT_USER, place.path.c_str(), place.name.c_str());
        return;
    }
    std::wstring data;
    const bool many = list && !values->empty();
    if (values->empty() && list) {
        data = L"@Invalid()";
    }
    for (const auto &value : *values) {
        const auto count = MultiByteToWideChar(CP_UTF8, 0, value.data(),
                                               static_cast<int>(value.size()), nullptr, 0);
        std::wstring part(static_cast<std::size_t>(count), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), part.data(),
                            count);
        data += part;
        if (many) {
            data += L'\0';
        }
    }
    data += L'\0';
    RegSetKeyValueW(HKEY_CURRENT_USER, place.path.c_str(), place.name.c_str(),
                    many ? REG_MULTI_SZ : REG_SZ, data.data(),
                    static_cast<DWORD>(data.size() * sizeof(wchar_t)));
}

#elif defined(__APPLE__)

CFStringRef makeString(std::string_view text) {
    return CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8 *>(text.data()),
                                   static_cast<CFIndex>(text.size()), kCFStringEncodingUTF8, false);
}

std::string utf8(CFStringRef text) {
    const auto length =
        CFStringGetMaximumSizeForEncoding(CFStringGetLength(text), kCFStringEncodingUTF8) + 1;
    std::string result(static_cast<std::size_t>(length), '\0');
    CFStringGetCString(text, result.data(), length, kCFStringEncodingUTF8);
    result.resize(result.find('\0'));
    return result;
}

// Keys have dots where the editor has slashes.
std::string preferencesKey(std::string_view key) {
    return text::replaced(std::string(key), "/", ".");
}

std::string preferencesFile() {
    return "com." + files::organizationName() + '.' + files::applicationName();
}

std::optional<StringList> stored(std::string_view key) {
    const auto name = makeString(preferencesKey(key));
    const auto file = makeString(preferencesFile());
    const auto value = CFPreferencesCopyAppValue(name, file);
    CFRelease(name);
    CFRelease(file);
    if (value == nullptr) {
        return std::nullopt;
    }
    StringList values;
    const auto take = [&](CFTypeRef item) {
        if (CFGetTypeID(item) == CFStringGetTypeID()) {
            values << utf8(static_cast<CFStringRef>(item));
        } else if (CFGetTypeID(item) == CFBooleanGetTypeID()) {
            values << (CFBooleanGetValue(static_cast<CFBooleanRef>(item)) ? "true" : "false");
        } else if (CFGetTypeID(item) == CFNumberGetTypeID()) {
            int number = 0;
            CFNumberGetValue(static_cast<CFNumberRef>(item), kCFNumberIntType, &number);
            values << std::to_string(number);
        }
    };
    if (CFGetTypeID(value) == CFArrayGetTypeID()) {
        const auto array = static_cast<CFArrayRef>(value);
        for (CFIndex index = 0; index < CFArrayGetCount(array); ++index) {
            take(CFArrayGetValueAtIndex(array, index));
        }
    } else {
        take(value);
    }
    CFRelease(value);
    if (values.size() == 1 && values[0] == emptyListMark) {
        values.clear();
    }
    return values;
}

void store(std::string_view key, const std::optional<StringList> &values, bool list) {
    const auto name = makeString(preferencesKey(key));
    const auto file = makeString(preferencesFile());
    CFTypeRef value = nullptr;
    if (values && list && !values->empty()) {
        const auto array = CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks);
        for (const auto &item : *values) {
            const auto text = makeString(item);
            CFArrayAppendValue(array, text);
            CFRelease(text);
        }
        value = array;
    } else if (values) {
        value = makeString(values->empty() ? (list ? emptyListMark : "") : values->front());
    }
    CFPreferencesSetAppValue(name, value, file);
    CFPreferencesAppSynchronize(file);
    if (value != nullptr) {
        CFRelease(value);
    }
    CFRelease(name);
    CFRelease(file);
}

#else

std::string settingsFile() {
    return files::configurationDirectory() + '/' + files::applicationName() + ".conf";
}

std::optional<StringList> stored(std::string_view key) {
    const IniDocument document(files::read(settingsFile()).value_or(std::string()));
    const auto *raw = document.raw(key);
    return raw == nullptr ? std::nullopt : std::optional(IniDocument::decode(*raw));
}

void store(std::string_view key, const std::optional<StringList> &values, bool list) {
    const auto path = settingsFile();
    std::string error;
    const auto before = files::read(path);
    if (!before && files::exists(path)) {
        return; // unreadable: writing would lose what is there
    }
    IniDocument document(before.value_or(std::string()));
    if (values) {
        document.setRaw(key, IniDocument::encode(*values, list));
    } else {
        document.remove(key);
    }
    if (const auto after = document.contents(); after != before) {
        files::createDirectories(files::configurationDirectory());
        files::write(path, after, &error);
    }
}

#endif

} // namespace

namespace settings {

bool contains(std::string_view key) {
    return stored(key).has_value();
}

std::string text(std::string_view key, std::string_view otherwise) {
    const auto values = stored(key);
    if (!values) {
        return std::string(otherwise);
    }
    // A path with a comma, written by hand without quotes, is still a path.
    return values->join(",");
}

int number(std::string_view key, int otherwise) {
    const auto values = stored(key);
    return values && values->size() == 1 ? text::toInt(values->front()).value_or(otherwise)
                                         : otherwise;
}

bool flag(std::string_view key, bool otherwise) {
    const auto values = stored(key);
    if (!values || values->empty()) {
        return otherwise;
    }
    const auto value = text::lower(values->front());
    return !(value.empty() || value == "0" || value == "false");
}

StringList list(std::string_view key) {
    auto values = stored(key).value_or(StringList());
    if (values.size() == 1 && values.front().empty()) {
        values.clear();
    }
    return values;
}

void setText(std::string_view key, std::string_view value) {
    store(key, StringList{std::string(value)}, false);
}

void setNumber(std::string_view key, int value) {
    setText(key, std::to_string(value));
}

void setFlag(std::string_view key, bool value) {
    setText(key, value ? "true" : "false");
}

void setList(std::string_view key, const StringList &values) {
    store(key, values, true);
}

void remove(std::string_view key) {
    store(key, std::nullopt, false);
}

} // namespace settings

} // namespace eggbert
