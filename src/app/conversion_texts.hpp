// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <span>
#include <string>

#include "world/game_convert.hpp"
#include "world/revision_convert.hpp"

namespace eggbert {

// One line for a note of a conversion between the two games, in the
// interface's language: what kind of value, where, and what the target game
// does with it. Without a translation it equals the command line's English
// line (`describeGameNote`).
[[nodiscard]] std::string conversionNoteLine(const GameConversionNote &note);

// What a conversion refuses or loses, sentence by sentence.
[[nodiscard]] std::string conversionFailureText(const ConversionFailure &failure);
// A note of a revision conversion; what was lost is marked "Lost: ".
[[nodiscard]] std::string conversionNoteText(const std::string &note);

// The notes' sentences, marked for the translation tools. A test checks
// that none the core can produce is missing here.
[[nodiscard]] std::span<const char *const> conversionTexts();

} // namespace eggbert
