// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include "app/colour.hpp"
#include "app/document_tab.hpp"
#include "app/picture.hpp"

namespace eggbert {

// Pictograms for the tools, drawn by the project (no external artwork) in
// the given ink colour so they suit the light and the dark theme.
[[nodiscard]] Picture toolIcon(Tool tool, const Colour &ink);

} // namespace eggbert
