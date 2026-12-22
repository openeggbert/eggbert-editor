// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>
#include <expected>
#include <string>

namespace eggbert {

// Decompresses a raw DEFLATE stream (RFC 1951), the compression ZIP
// programs use, for campaign packs. The input is untrusted: every read is
// bounds-checked, the output never grows beyond `size`, and anything else
// than exactly `size` bytes from exactly the whole input is an error.
[[nodiscard]] std::expected<std::string, std::string> inflateRaw(const std::string &packed,
                                                            std::int64_t size);

} // namespace eggbert
