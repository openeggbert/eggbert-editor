// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace eggbert {

// Texts are UTF-8 in std::string everywhere. Counting and cutting functions
// work with code points, never in the middle of a character.

// A text with numbered places: %1, %2, ... arg() fills the places with the
// lowest number, so a translation may put them in another order.
class Phrase : public std::string {
public:
    using std::string::string;
    Phrase() = default;
    Phrase(std::string text) : std::string(std::move(text)) {}
    Phrase(std::string_view text) : std::string(text) {}

    // Several values are filled in at once: text that looks like a place
    // inside one of them stays as it is.
    template <typename... Values>
        requires(sizeof...(Values) > 0)
    [[nodiscard]] Phrase arg(const Values &...values) const {
        return filled({toText(values)...});
    }

private:
    static std::string toText(std::string_view value) { return std::string(value); }
    static std::string toText(const std::string &value) { return value; }
    static std::string toText(const char *value) { return value; }
    static std::string toText(char value) { return std::string(1, value); }
    static std::string toText(double value);
    template <std::integral Number>
    static std::string toText(Number value) {
        return std::to_string(value);
    }
    [[nodiscard]] Phrase filled(std::initializer_list<std::string> values) const;
};

class StringList : public std::vector<std::string> {
public:
    using std::vector<std::string>::vector;
    StringList() = default;
    StringList(std::vector<std::string> list) : std::vector<std::string>(std::move(list)) {}
    StringList &operator<<(std::string text) {
        push_back(std::move(text));
        return *this;
    }
    StringList &operator<<(const StringList &more) {
        insert(end(), more.begin(), more.end());
        return *this;
    }
    [[nodiscard]] bool contains(std::string_view text) const;
    [[nodiscard]] std::string join(std::string_view separator) const;
};

[[nodiscard]] inline StringList operator+(StringList first, const StringList &second) {
    first.insert(first.end(), second.begin(), second.end());
    return first;
}

namespace text {

[[nodiscard]] std::string trimmed(std::string_view text);
// Trimmed, and every run of white space inside is one space.
[[nodiscard]] std::string simplified(std::string_view text);
[[nodiscard]] StringList split(std::string_view text, char separator, bool skipEmpty = false);
[[nodiscard]] std::string replaced(std::string text, std::string_view from, std::string_view to);
// The part before the first separator, or everything.
[[nodiscard]] std::string before(std::string_view text, std::string_view separator);

// Lower case of ASCII, Latin, Greek and Cyrillic letters.
[[nodiscard]] std::string lower(std::string_view text);
[[nodiscard]] bool equalsIgnoringCase(std::string_view a, std::string_view b);
[[nodiscard]] bool containsIgnoringCase(std::string_view text, std::string_view part);
[[nodiscard]] bool endsWithIgnoringCase(std::string_view text, std::string_view end);

// Code points; bytes that are not UTF-8 become U+FFFD.
[[nodiscard]] std::u32string decode(std::string_view text);
[[nodiscard]] std::string encode(std::u32string_view text);
[[nodiscard]] std::string encode(char32_t character);
[[nodiscard]] std::size_t length(std::string_view text);
[[nodiscard]] std::string left(std::string_view text, std::size_t characters);
[[nodiscard]] std::string right(std::string_view text, std::size_t characters);
[[nodiscard]] std::string fromLatin1(std::string_view bytes);
// Characters without a Latin-1 byte become '?'.
[[nodiscard]] std::string toLatin1(std::string_view text);

// The whole text as a number, with white space around it allowed.
[[nodiscard]] std::optional<long long> toInteger(std::string_view text, int base = 10);
[[nodiscard]] std::optional<int> toInt(std::string_view text);
// A number with at least `width` characters.
[[nodiscard]] std::string padded(long long value, int width, char fill = '0', int base = 10);
// A size with the groups of thousands separated by commas.
[[nodiscard]] std::string grouped(unsigned long long value);
// With a fixed number of decimal places and a point, whatever the locale.
[[nodiscard]] std::string fixed(double value, int decimals);

[[nodiscard]] std::string toHex(std::string_view bytes);
// Pairs of digits; other characters are left out.
[[nodiscard]] std::string fromHex(std::string_view hex);
[[nodiscard]] std::string toBase64(std::string_view bytes);

// Puts the first value in place of %1, the second in place of %2 and so on
// up to %9, all at once. A place without a value becomes empty.
[[nodiscard]] std::string filled(std::string_view pattern, const StringList &values);

} // namespace text

// File contents are std::string too; the world core reads std::byte.
[[nodiscard]] inline std::span<const std::byte> bytesOf(std::string_view text) {
    return {reinterpret_cast<const std::byte *>(text.data()), text.size()};
}
[[nodiscard]] inline std::string stringOf(std::span<const std::byte> bytes) {
    return {reinterpret_cast<const char *>(bytes.data()), bytes.size()};
}

} // namespace eggbert
