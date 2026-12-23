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

// Tells why the program cannot go on: on the error output, and on Windows,
// where nobody sees that, also in a message of the system. Needs no window.
void showFatalError(const std::string &title, const std::string &message);

} // namespace eggbert
