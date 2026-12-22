// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "base/text.hpp"

namespace eggbert {

// Splits a command line at white space. Double quotes keep parts together;
// three of them stand for a quote.
[[nodiscard]] StringList splitCommand(std::string_view command);

// Starts a program that goes on when the editor ends. A name without a
// directory is looked for in the search path. An empty working directory
// means the editor's own.
bool startDetached(const std::string &program, const StringList &arguments,
                   const std::string &workingDirectory);

// A program that belongs to the editor and ends with it. Nothing is
// reported by itself: poll() tells whether it is still running.
class ChildProcess {
public:
    ChildProcess();
    ~ChildProcess();
    ChildProcess(const ChildProcess &) = delete;
    ChildProcess &operator=(const ChildProcess &) = delete;

    // False when the program cannot be started. Ends one started before.
    bool start(const std::string &program, const StringList &arguments);
    // Whether it runs. Also takes over what it wrote.
    bool poll();
    // Asks it to end, and forces it when it does not within half a second.
    void stop();

    // Of the program that ended last: whether it ended well, and the end
    // of what it wrote to its output and error output.
    [[nodiscard]] bool succeeded() const { return succeeded_; }
    [[nodiscard]] const std::string &output() const { return output_; }

private:
    struct System;
    void takeOutput();
    std::unique_ptr<System> system_;
    bool succeeded_ = true;
    std::string output_;
};

} // namespace eggbert
