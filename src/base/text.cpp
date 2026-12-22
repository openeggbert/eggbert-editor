// SPDX-License-Identifier: GPL-3.0-only
#include "base/text.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>

namespace eggbert {

namespace {

bool isSpace(char c) {
    return c == ' ' || (c >= '\t' && c <= '\r');
}

// One character from `text` at `at`, which moves behind it.
char32_t next(std::string_view text, std::size_t &at) {
    const auto lead = static_cast<unsigned char>(text[at++]);
    if (lead < 0x80) {
        return lead;
    }
    const int more = lead >= 0xF0 && lead < 0xF5 ? 3 : lead >= 0xE0 && lead < 0xF0 ? 2
                     : lead >= 0xC2 && lead < 0xE0                                 ? 1
                                                                                   : 0;
    if (more == 0) {
        return 0xFFFD;
    }
    char32_t value = lead & (0x3Fu >> more);
    std::size_t end = at;
    for (int index = 0; index < more; ++index, ++end) {
        if (end >= text.size() || (static_cast<unsigned char>(text[end]) & 0xC0) != 0x80) {
            return 0xFFFD;
        }
        value = (value << 6) | (static_cast<unsigned char>(text[end]) & 0x3F);
    }
    if ((more == 2 && value < 0x800) || (more == 3 && value < 0x10000) || value > 0x10FFFF ||
        (value >= 0xD800 && value < 0xE000)) {
        return 0xFFFD;
    }
    at = end;
    return value;
}

char32_t lowerOf(char32_t c) {
    if (c < 0x80) {
        return c >= 'A' && c <= 'Z' ? c + 32 : c;
    }
    if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3A9 && c != 0x3A2) ||
        (c >= 0x410 && c <= 0x42F)) {
        return c + 32;
    }
    if (c >= 0x400 && c <= 0x40F) {
        return c + 80;
    }
    if (c == 0x130) {
        return 'i';
    }
    if (c == 0x178) {
        return 0xFF;
    }
    // Pairs of an even upper and an odd lower case letter, and the reverse.
    if ((c >= 0x100 && c <= 0x137) || (c >= 0x14A && c <= 0x177) || (c >= 0x460 && c <= 0x481) ||
        (c >= 0x48A && c <= 0x4BF) || (c >= 0x4D0 && c <= 0x52F) || (c >= 0x1E00 && c <= 0x1E95) ||
        (c >= 0x1EA0 && c <= 0x1EFF)) {
        return c | 1;
    }
    if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) {
        return (c & 1) != 0 ? c + 1 : c;
    }
    return c;
}

} // namespace

std::string Phrase::toText(double value) {
    std::array<char, 64> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%g", value);
    return buffer.data();
}

Phrase Phrase::filled(std::initializer_list<std::string> values) const {
    // Places are a percent sign and one or two digits.
    struct Place {
        std::size_t at;
        std::size_t size;
        int number;
    };
    std::vector<Place> places;
    std::vector<int> numbers;
    for (std::size_t at = 0; at + 1 < size(); ++at) {
        const auto digit = [&](std::size_t where) {
            return where < size() && (*this)[where] >= '0' && (*this)[where] <= '9';
        };
        if ((*this)[at] != '%' || !digit(at + 1)) {
            continue;
        }
        Place place{at, 2, (*this)[at + 1] - '0'};
        if (digit(at + 2)) {
            place.number = place.number * 10 + ((*this)[at + 2] - '0');
            place.size = 3;
        }
        places.push_back(place);
        if (std::ranges::find(numbers, place.number) == numbers.end()) {
            numbers.push_back(place.number);
        }
        at += place.size - 1;
    }
    std::ranges::sort(numbers);
    Phrase result;
    std::size_t done = 0;
    for (const auto &place : places) {
        const auto rank = static_cast<std::size_t>(std::ranges::find(numbers, place.number) -
                                                   numbers.begin());
        if (rank < values.size()) {
            result.append(*this, done, place.at - done);
            result.append(values.begin()[rank]);
            done = place.at + place.size;
        }
    }
    result.append(*this, done);
    return result;
}

bool StringList::contains(std::string_view text) const {
    return std::ranges::find(*this, text) != end();
}

std::string StringList::join(std::string_view separator) const {
    std::string result;
    for (const auto &item : *this) {
        if (&item != &front()) {
            result += separator;
        }
        result += item;
    }
    return result;
}

namespace text {

std::string trimmed(std::string_view text) {
    while (!text.empty() && isSpace(text.front())) {
        text.remove_prefix(1);
    }
    while (!text.empty() && isSpace(text.back())) {
        text.remove_suffix(1);
    }
    return std::string(text);
}

std::string simplified(std::string_view text) {
    std::string result;
    for (const char c : trimmed(text)) {
        if (!isSpace(c)) {
            result += c;
        } else if (result.back() != ' ') {
            result += ' ';
        }
    }
    return result;
}

StringList split(std::string_view text, char separator, bool skipEmpty) {
    StringList result;
    while (true) {
        const auto end = text.find(separator);
        const auto part = text.substr(0, end);
        if (!part.empty() || !skipEmpty) {
            result.emplace_back(part);
        }
        if (end == std::string_view::npos) {
            return result;
        }
        text.remove_prefix(end + 1);
    }
}

std::string replaced(std::string text, std::string_view from, std::string_view to) {
    for (auto at = text.find(from); at != std::string::npos && !from.empty();
         at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
    }
    return text;
}

std::string before(std::string_view text, std::string_view separator) {
    return std::string(text.substr(0, text.find(separator)));
}

std::u32string decode(std::string_view text) {
    std::u32string result;
    result.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        result += next(text, at);
    }
    return result;
}

std::string encode(char32_t c) {
    std::string result;
    if (c < 0x80) {
        result += static_cast<char>(c);
    } else if (c < 0x800) {
        result += static_cast<char>(0xC0 | (c >> 6));
        result += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        result += static_cast<char>(0xE0 | (c >> 12));
        result += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        result += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        result += static_cast<char>(0xF0 | (c >> 18));
        result += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        result += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        result += static_cast<char>(0x80 | (c & 0x3F));
    }
    return result;
}

std::string encode(std::u32string_view text) {
    std::string result;
    for (const auto c : text) {
        result += encode(c);
    }
    return result;
}

std::string lower(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (std::size_t at = 0; at < text.size();) {
        const auto start = at;
        const auto c = next(text, at);
        const auto small = lowerOf(c);
        if (small == c) {
            result.append(text, start, at - start);
        } else {
            result += encode(small);
        }
    }
    return result;
}

bool equalsIgnoringCase(std::string_view a, std::string_view b) {
    return lower(a) == lower(b);
}

bool containsIgnoringCase(std::string_view text, std::string_view part) {
    return lower(text).contains(lower(part));
}

bool endsWithIgnoringCase(std::string_view text, std::string_view end) {
    return lower(text).ends_with(lower(end));
}

std::size_t length(std::string_view text) {
    return decode(text).size();
}

std::string left(std::string_view text, std::size_t characters) {
    std::size_t at = 0;
    for (; characters > 0 && at < text.size(); --characters) {
        next(text, at);
    }
    return std::string(text.substr(0, at));
}

std::string right(std::string_view text, std::size_t characters) {
    const auto all = decode(text);
    if (all.size() <= characters) {
        return std::string(text);
    }
    return encode(std::u32string_view(all).substr(all.size() - characters));
}

std::string fromLatin1(std::string_view bytes) {
    std::string result;
    for (const char c : bytes) {
        result += encode(static_cast<char32_t>(static_cast<unsigned char>(c)));
    }
    return result;
}

std::string toLatin1(std::string_view text) {
    std::string result;
    for (const auto c : decode(text)) {
        result += c < 0x100 ? static_cast<char>(c) : '?';
    }
    return result;
}

std::optional<long long> toInteger(std::string_view text, int base) {
    auto number = trimmed(text);
    if (number.starts_with('+') && !number.starts_with("+-")) {
        number.erase(0, 1);
    }
    long long value = 0;
    const auto *end = number.data() + number.size();
    const auto parsed = std::from_chars(number.data(), end, value, base);
    if (number.empty() || parsed.ec != std::errc() || parsed.ptr != end) {
        return std::nullopt;
    }
    return value;
}

std::optional<int> toInt(std::string_view text) {
    const auto value = toInteger(text);
    if (!value || *value < INT32_MIN || *value > INT32_MAX) {
        return std::nullopt;
    }
    return static_cast<int>(*value);
}

std::string padded(long long value, int width, char fill, int base) {
    std::array<char, 72> buffer{};
    const auto end = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value, base).ptr;
    std::string digits(buffer.data(), end);
    if (digits.size() < static_cast<std::size_t>(std::max(0, width))) {
        const auto missing = static_cast<std::size_t>(width) - digits.size();
        digits.insert(fill == '0' && value < 0 ? 1 : 0, missing, fill);
    }
    return digits;
}

std::string grouped(unsigned long long value) {
    auto digits = std::to_string(value);
    for (auto at = static_cast<std::ptrdiff_t>(digits.size()) - 3; at > 0; at -= 3) {
        digits.insert(static_cast<std::size_t>(at), 1, ',');
    }
    return digits;
}

std::string fixed(double value, int decimals) {
    std::array<char, 400> buffer{};
    const auto end = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
                                   std::chars_format::fixed, decimals)
                         .ptr;
    return {buffer.data(), end};
}

std::string toHex(std::string_view bytes) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string result;
    for (const char c : bytes) {
        const auto value = static_cast<unsigned char>(c);
        result += digits[value >> 4];
        result += digits[value & 15];
    }
    return result;
}

std::string fromHex(std::string_view hex) {
    std::string digits;
    for (const char c : hex) {
        const int value = c >= '0' && c <= '9'   ? c - '0'
                          : c >= 'a' && c <= 'f' ? c - 'a' + 10
                          : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                                 : -1;
        if (value >= 0) {
            digits += static_cast<char>(value);
        }
    }
    std::string result;
    for (std::size_t at = 0; at + 1 < digits.size(); at += 2) {
        result += static_cast<char>(digits[at] * 16 + digits[at + 1]);
    }
    return result;
}

std::string toBase64(std::string_view bytes) {
    constexpr std::string_view digits =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    result.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t at = 0; at < bytes.size(); at += 3) {
        const auto count = std::min<std::size_t>(3, bytes.size() - at);
        std::uint32_t group = 0;
        for (std::size_t index = 0; index < 3; ++index) {
            group = group << 8 |
                    (index < count ? static_cast<unsigned char>(bytes[at + index]) : 0u);
        }
        for (std::size_t index = 0; index < 4; ++index) {
            result += index <= count ? digits[(group >> (18 - 6 * index)) & 63] : '=';
        }
    }
    return result;
}

std::string filled(std::string_view pattern, const StringList &values) {
    std::string result;
    for (std::size_t at = 0; at < pattern.size(); ++at) {
        const char digit = at + 1 < pattern.size() ? pattern[at + 1] : '\0';
        if (pattern[at] == '%' && digit >= '1' && digit <= '9') {
            const auto number = static_cast<std::size_t>(digit - '1');
            result += number < values.size() ? values[number] : std::string();
            ++at;
        } else {
            result += pattern[at];
        }
    }
    return result;
}

} // namespace text

} // namespace eggbert
