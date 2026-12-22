// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <map>
#include <string>
#include <string_view>

#include "base/text.hpp"

namespace eggbert {

// The user's preferences, by keys such as "view/grid". They are where
// versions of the editor up to 0.2.0 kept them, in the same form, and what
// this version does not know is left alone: an INI file on Linux, the
// registry on Windows, the preferences of the user on macOS.
namespace settings {

[[nodiscard]] bool contains(std::string_view key);
[[nodiscard]] std::string text(std::string_view key, std::string_view otherwise = {});
[[nodiscard]] int number(std::string_view key, int otherwise);
[[nodiscard]] bool flag(std::string_view key, bool otherwise);
[[nodiscard]] StringList list(std::string_view key);

// Written at once.
void setText(std::string_view key, std::string_view value);
void setNumber(std::string_view key, int value);
void setFlag(std::string_view key, bool value);
void setList(std::string_view key, const StringList &values);
void remove(std::string_view key);

} // namespace settings

// The INI file, apart from where it is.
class IniDocument {
public:
    explicit IniDocument(std::string_view contents = {});
    [[nodiscard]] std::string contents() const;

    // The value as it is written in the file; see decode().
    [[nodiscard]] const std::string *raw(std::string_view key) const;
    void setRaw(std::string_view key, std::string value);
    void remove(std::string_view key);

    [[nodiscard]] static StringList decode(std::string_view raw);
    [[nodiscard]] static std::string encode(const StringList &values, bool list);

private:
    struct Entry {
        std::string key; // with its section, unescaped
        std::string raw;
    };
    std::vector<Entry> entries_;
};

} // namespace eggbert
