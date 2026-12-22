// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <string_view>

namespace eggbert {

// A moment, exact to the millisecond.
using Moment = std::chrono::sys_time<std::chrono::milliseconds>;

[[nodiscard]] Moment now();
// UTC, such as "2026-11-22T10:15:30.123Z".
[[nodiscard]] std::string toIso(Moment moment);
[[nodiscard]] std::optional<Moment> fromIso(std::string_view text);
// Date and time of day in the user's time zone, in the short form chosen in
// the system.
[[nodiscard]] std::string shownTime(Moment moment);

} // namespace eggbert
