// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <ostream>
#include <string>

#include "base/text.hpp"

namespace eggbert {

// Headless commands: `info`, `validate`, `diff`, `export-png`, `convert`,
// `convert-game`, `merge` and `new`. They never change a world file they
// read (export-png, the converters, merge and new write only their output
// file).
//
// Exit codes: 0 success (validate: no error finding; diff: files equal),
// 1 the command ran and found something (validate: errors; diff: files
// differ), 2 wrong usage or a file that cannot be read or written.

// True when `name` is one of the commands, so `main` can choose this path.
[[nodiscard]] bool isCommandLineCommand(const std::string &name);
// `arguments` without the program name; the first one is the command.
int runCommandLine(const StringList &arguments, std::ostream &out, std::ostream &err);
[[nodiscard]] std::string commandLineUsage();

struct GameConversionNote;
// One line for a conversion note: kind, what, how often, where, why.
[[nodiscard]] std::string describeGameNote(const GameConversionNote &note);

} // namespace eggbert
