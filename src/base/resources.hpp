// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <string_view>

namespace eggbert {

// A file that was built into the program (see cmake/EmbedFiles.cmake), by
// its path in the repository; empty when there is none.
[[nodiscard]] std::string_view resource(std::string_view path);

} // namespace eggbert
