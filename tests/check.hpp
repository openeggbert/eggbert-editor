// SPDX-License-Identifier: GPL-3.0-only
#pragma once

// Minimal assertion helpers for asset-free tests. A failed check is reported
// with its location and the test keeps running so one run shows every failure.

#include <iostream>
#include <source_location>
#include <string_view>
#include <type_traits>
#include <utility>

namespace eggbert::test {

inline int failureCount = 0;

inline void report(bool passed, std::string_view expression,
                   const std::source_location &where = std::source_location::current()) {
    if (!passed) {
        ++failureCount;
        std::cerr << where.file_name() << ':' << where.line() << ": check failed: "
                  << expression << '\n';
    }
}

// What std::cmp_equal takes: neither bool nor characters.
template <typename Type>
inline constexpr bool isNumber =
    std::is_integral_v<Type> &&
    !(std::is_same_v<Type, bool> || std::is_same_v<Type, char> || std::is_same_v<Type, wchar_t> ||
      std::is_same_v<Type, char8_t> || std::is_same_v<Type, char16_t> ||
      std::is_same_v<Type, char32_t>);

template <typename Left, typename Right>
void reportEqual(const Left &left, const Right &right, std::string_view expression,
                 const std::source_location &where = std::source_location::current()) {
    bool equal = false;
    if constexpr (isNumber<Left> && isNumber<Right>) {
        equal = std::cmp_equal(left, right); // whatever their signs
    } else {
        equal = left == right;
    }
    if (!equal) {
        ++failureCount;
        std::cerr << where.file_name() << ':' << where.line() << ": check failed: "
                  << expression << '\n';
    }
}

// How often a text holds another one.
inline std::size_t occurrences(std::string_view text, std::string_view part) {
    std::size_t count = 0;
    for (auto at = text.find(part); at != text.npos; at = text.find(part, at + part.size())) {
        ++count;
    }
    return count;
}

inline int finish(std::string_view name) {
    if (failureCount != 0) {
        std::cerr << name << ": " << failureCount << " failed check(s)\n";
        return 1;
    }
    return 0;
}

} // namespace eggbert::test

#define CHECK(condition) ::eggbert::test::report(static_cast<bool>(condition), #condition)
#define CHECK_EQ(left, right) ::eggbert::test::reportEqual((left), (right), #left " == " #right)
