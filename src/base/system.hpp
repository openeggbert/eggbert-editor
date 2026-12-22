// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <optional>
#include <string>

#include "base/text.hpp"

namespace eggbert {

// For reports: the name of the operating system as it calls itself, and the
// kind of processor ("x86_64").
[[nodiscard]] std::string systemName();
[[nodiscard]] std::string processorName();

// Whether the user has set Windows or macOS to dark windows. Nothing on
// Linux, where the desktops keep this in different places.
[[nodiscard]] std::optional<bool> systemIsDark();

// What the program was started with, as UTF-8 and without its own name.
[[nodiscard]] StringList argumentsOf(int argc, char **argv);

} // namespace eggbert
