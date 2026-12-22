// SPDX-License-Identifier: GPL-3.0-only
#include "base/time.hpp"

#include <array>
#include <cstdio>
#include <ctime>

#include "base/text.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <locale.h>
#include <time.h>
#ifdef __APPLE__
#include <xlocale.h>
#endif
#endif

namespace eggbert {

using namespace std::chrono;

Moment now() {
    return floor<milliseconds>(system_clock::now());
}

std::string toIso(Moment moment) {
    const auto day = floor<days>(moment);
    const year_month_day date(day);
    const hh_mm_ss time(moment - day);
    std::array<char, 64> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%04d-%02u-%02uT%02d:%02d:%02d.%03dZ",
                  static_cast<int>(date.year()), static_cast<unsigned>(date.month()),
                  static_cast<unsigned>(date.day()), static_cast<int>(time.hours().count()),
                  static_cast<int>(time.minutes().count()),
                  static_cast<int>(time.seconds().count()),
                  static_cast<int>(time.subseconds().count()));
    return buffer.data();
}

std::optional<Moment> fromIso(std::string_view text) {
    const auto number = [&](std::size_t at, std::size_t count) -> std::optional<int> {
        if (at + count > text.size()) {
            return std::nullopt;
        }
        for (const char c : text.substr(at, count)) {
            if (c < '0' || c > '9') {
                return std::nullopt;
            }
        }
        return text::toInt(text.substr(at, count));
    };
    const auto y = number(0, 4);
    const auto m = number(5, 2);
    const auto d = number(8, 2);
    const auto hour = number(11, 2);
    const auto minute = number(14, 2);
    const auto second = number(17, 2);
    if (!y || !m || !d || !hour || !minute || !second || text[4] != '-' || text[7] != '-' ||
        text[10] != 'T' || text[13] != ':' || text[16] != ':') {
        return std::nullopt;
    }
    const year_month_day date{year(*y), month(static_cast<unsigned>(*m)),
                              day(static_cast<unsigned>(*d))};
    int millisecond = 0;
    auto rest = text.substr(19);
    if (rest.starts_with('.')) {
        const auto value = number(20, 3);
        if (!value) {
            return std::nullopt;
        }
        millisecond = *value;
        rest = text.substr(23);
    }
    if (!date.ok() || *hour > 23 || *minute > 59 || *second > 59 || rest != "Z") {
        return std::nullopt;
    }
    return sys_days(date) + hours(*hour) + minutes(*minute) + seconds(*second) +
           milliseconds(millisecond);
}

std::string shownTime(Moment moment) {
    const auto seconds = system_clock::to_time_t(moment);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &seconds);
#else
    localtime_r(&seconds, &local);
#endif
    std::array<char, 128> buffer{};
#ifdef _WIN32
    SYSTEMTIME when{};
    when.wYear = static_cast<WORD>(local.tm_year + 1900);
    when.wMonth = static_cast<WORD>(local.tm_mon + 1);
    when.wDay = static_cast<WORD>(local.tm_mday);
    when.wHour = static_cast<WORD>(local.tm_hour);
    when.wMinute = static_cast<WORD>(local.tm_min);
    wchar_t date[80] = {};
    wchar_t time[80] = {};
    GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &when, nullptr, date, 80, nullptr);
    GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &when, nullptr, time, 80);
    const auto text = std::wstring(date) + L' ' + time;
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, buffer.data(),
                        static_cast<int>(buffer.size()), nullptr, nullptr);
#else
    // The program itself stays in the "C" locale, so numbers in files have
    // a point.
    static const auto users = ::newlocale(LC_ALL_MASK, "", nullptr);
    if (users != nullptr) {
        ::strftime_l(buffer.data(), buffer.size(), "%x %R", &local, users);
    } else {
        std::strftime(buffer.data(), buffer.size(), "%Y-%m-%d %R", &local);
    }
#endif
    return buffer.data();
}

} // namespace eggbert
