// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <string>

namespace eggbert {

// For reports: the name of the operating system as it calls itself, and the
// kind of processor ("x86_64").
[[nodiscard]] std::string systemName();
[[nodiscard]] std::string processorName();

} // namespace eggbert
