// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <span>
#include <string>

#include "world/doctor.hpp"
#include "world/encyclopedia.hpp"

namespace eggbert {

// World Doctor composes its findings in the Qt-free core, in English, as a
// pattern and the texts that fill it. These functions show them in the
// interface's language: the pattern is looked up in the catalogue and filled
// with the same arguments (catalog names among them translated too). Without
// a translation the result is the core's English sentence.
[[nodiscard]] std::string findingText(const Finding &finding);
// "structural fact", "estimate" and the other bases of a finding.
[[nodiscard]] std::string confidenceText(Confidence confidence);

// Every pattern, marked for the translation tools. A test checks that none
// the core can produce is missing here.
[[nodiscard]] std::span<const char *const> doctorTexts();

// The facts of an encyclopedia entry ("what is stored") in the interface's
// language: each part's pattern translated and filled, in order.
[[nodiscard]] std::string encyclopediaFactsText(const EncyclopediaEntry &entry);
[[nodiscard]] std::span<const char *const> encyclopediaTexts();

} // namespace eggbert
