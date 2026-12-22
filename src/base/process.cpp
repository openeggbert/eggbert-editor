// SPDX-License-Identifier: GPL-3.0-only
#include "base/process.hpp"

#include <array>
#include <cerrno>
#include <chrono>
#include <thread>

#include "base/files.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace eggbert {

namespace {

constexpr std::size_t keptOutput = 64 * 1024;

} // namespace

StringList splitCommand(std::string_view command) {
    StringList parts;
    std::string part;
    bool quoted = false;
    bool any = false;
    for (std::size_t at = 0; at < command.size(); ++at) {
        const char c = command[at];
        if (c == '"') {
            if (command.substr(at).starts_with("\"\"\"")) {
                part += '"';
                at += 2;
            } else {
                quoted = !quoted;
            }
            any = true;
        } else if ((c == ' ' || (c >= '\t' && c <= '\r')) && !quoted) {
            if (any) {
                parts << part;
            }
            part.clear();
            any = false;
        } else {
            part += c;
            any = true;
        }
    }
    if (any) {
        parts << part;
    }
    return parts;
}

#ifdef _WIN32

namespace {

std::wstring wide(std::string_view text) {
    const auto count = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0);
    std::wstring result(static_cast<std::size_t>(count), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(),
                        count);
    return result;
}

// Quoted the way the C runtime of the started program takes it apart.
std::wstring commandLine(const std::string &program, const StringList &arguments) {
    std::string line = '"' + files::display(program) + '"';
    for (const auto &argument : arguments) {
        line += ' ';
        if (!argument.empty() && argument.find_first_of(" \t\"") == std::string::npos) {
            line += argument;
            continue;
        }
        line += '"';
        std::size_t slashes = 0;
        for (const char c : argument) {
            if (c == '"') {
                line.append(slashes + 1, '\\');
            }
            slashes = c == '\\' ? slashes + 1 : 0;
            line += c;
        }
        line.append(slashes, '\\');
        line += '"';
    }
    return wide(line);
}

bool create(const std::string &program, const StringList &arguments,
            const std::string &workingDirectory, STARTUPINFOW &startup, DWORD flags,
            PROCESS_INFORMATION &process) {
    auto line = commandLine(program, arguments);
    const auto directory = wide(files::display(workingDirectory));
    return CreateProcessW(nullptr, line.data(), nullptr, nullptr, startup.hStdOutput != nullptr,
                          flags, nullptr, directory.empty() ? nullptr : directory.c_str(),
                          &startup, &process) != 0;
}

} // namespace

bool startDetached(const std::string &program, const StringList &arguments,
                   const std::string &workingDirectory) {
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    if (program.empty() || !create(program, arguments, workingDirectory, startup,
                                   CREATE_NEW_CONSOLE, process)) {
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

struct ChildProcess::System {
    HANDLE process = nullptr;
    HANDLE output = nullptr;
};

ChildProcess::ChildProcess() : system_(std::make_unique<System>()) {}

bool ChildProcess::start(const std::string &program, const StringList &arguments) {
    stop();
    output_.clear();
    succeeded_ = true;
    SECURITY_ATTRIBUTES inherited{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE read = nullptr;
    HANDLE write = nullptr;
    if (!CreatePipe(&read, &write, &inherited, 0)) {
        return false;
    }
    SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdOutput = write;
    startup.hStdError = write;
    PROCESS_INFORMATION process{};
    const bool started =
        !program.empty() && create(program, arguments, {}, startup, CREATE_NO_WINDOW, process);
    CloseHandle(write);
    if (!started) {
        CloseHandle(read);
        return false;
    }
    CloseHandle(process.hThread);
    system_->process = process.hProcess;
    system_->output = read;
    return true;
}

void ChildProcess::takeOutput() {
    DWORD waiting = 0;
    std::array<char, 4096> buffer{};
    while (system_->output != nullptr &&
           PeekNamedPipe(system_->output, nullptr, 0, nullptr, &waiting, nullptr) &&
           waiting > 0) {
        DWORD count = 0;
        if (!ReadFile(system_->output, buffer.data(), static_cast<DWORD>(buffer.size()), &count,
                      nullptr) ||
            count == 0) {
            break;
        }
        output_.append(buffer.data(), count);
    }
    if (output_.size() > keptOutput) {
        output_.erase(0, output_.size() - keptOutput);
    }
}

bool ChildProcess::poll() {
    if (system_->process == nullptr) {
        return false;
    }
    takeOutput();
    if (WaitForSingleObject(system_->process, 0) == WAIT_TIMEOUT) {
        return true;
    }
    takeOutput();
    DWORD code = 1;
    GetExitCodeProcess(system_->process, &code);
    succeeded_ = code == 0;
    CloseHandle(system_->process);
    CloseHandle(system_->output);
    *system_ = {};
    return false;
}

void ChildProcess::stop() {
    if (poll()) {
        TerminateProcess(system_->process, 1);
        WaitForSingleObject(system_->process, 1000);
        poll();
    }
}

#else

namespace {

// In the child: becomes the program, or reports why not through `report`.
[[noreturn]] void becomeProgram(const std::string &program, std::vector<char *> &arguments,
                                int report) {
    std::signal(SIGPIPE, SIG_DFL);
    ::execvp(program.c_str(), arguments.data());
    const int reason = errno;
    static_cast<void>(!::write(report, &reason, sizeof reason));
    ::_exit(127);
}

std::vector<char *> argumentVector(const std::string &program, const StringList &arguments) {
    std::vector<char *> result{const_cast<char *>(program.c_str())};
    for (const auto &argument : arguments) {
        result.push_back(const_cast<char *>(argument.c_str()));
    }
    result.push_back(nullptr);
    return result;
}

bool makePipe(std::array<int, 2> &ends) {
    if (::pipe(ends.data()) != 0) {
        return false;
    }
    for (const int end : ends) {
        ::fcntl(end, F_SETFD, FD_CLOEXEC);
    }
    return true;
}

// Whether the other side became the program: then the pipe closes silently.
bool started(int report) {
    int reason = 0;
    ssize_t count = 0;
    do {
        count = ::read(report, &reason, sizeof reason);
    } while (count < 0 && errno == EINTR);
    ::close(report);
    return count == 0;
}

} // namespace

bool startDetached(const std::string &program, const StringList &arguments,
                   const std::string &workingDirectory) {
    std::array<int, 2> report{};
    if (program.empty() || !makePipe(report)) {
        return false;
    }
    auto vector = argumentVector(program, arguments);
    const auto child = ::fork();
    if (child == 0) {
        // A child of the child belongs to nobody, so nobody has to wait for it.
        ::setsid();
        const auto grandchild = ::fork();
        if (grandchild == 0) {
            const int nothing = ::open("/dev/null", O_RDWR);
            ::dup2(nothing, 0);
            if (!workingDirectory.empty() && ::chdir(workingDirectory.c_str()) != 0) {
                const int reason = errno;
                static_cast<void>(!::write(report[1], &reason, sizeof reason));
                ::_exit(127);
            }
            becomeProgram(program, vector, report[1]);
        }
        ::_exit(grandchild < 0 ? 1 : 0);
    }
    ::close(report[1]);
    int status = 0;
    const bool forked = child > 0 && ::waitpid(child, &status, 0) == child && status == 0;
    return started(report[0]) && forked;
}

struct ChildProcess::System {
    pid_t process = 0;
    int output = -1;
};

ChildProcess::ChildProcess() : system_(std::make_unique<System>()) {}

bool ChildProcess::start(const std::string &program, const StringList &arguments) {
    stop();
    output_.clear();
    succeeded_ = true;
    std::array<int, 2> report{};
    std::array<int, 2> output{};
    if (program.empty() || !makePipe(report)) {
        return false;
    }
    if (!makePipe(output)) {
        ::close(report[0]);
        ::close(report[1]);
        return false;
    }
    auto vector = argumentVector(program, arguments);
    const auto child = ::fork();
    if (child == 0) {
        const int nothing = ::open("/dev/null", O_RDONLY);
        ::dup2(nothing, 0);
        ::dup2(output[1], 1);
        ::dup2(output[1], 2);
        becomeProgram(program, vector, report[1]);
    }
    ::close(report[1]);
    ::close(output[1]);
    if (!started(report[0]) || child < 0) {
        ::close(output[0]);
        if (child > 0) {
            ::waitpid(child, nullptr, 0);
        }
        return false;
    }
    ::fcntl(output[0], F_SETFL, O_NONBLOCK);
    system_->process = child;
    system_->output = output[0];
    return true;
}

void ChildProcess::takeOutput() {
    std::array<char, 4096> buffer{};
    ssize_t count = 0;
    while (system_->output >= 0 &&
           (count = ::read(system_->output, buffer.data(), buffer.size())) > 0) {
        output_.append(buffer.data(), static_cast<std::size_t>(count));
    }
    if (output_.size() > keptOutput) {
        output_.erase(0, output_.size() - keptOutput);
    }
}

bool ChildProcess::poll() {
    if (system_->process == 0) {
        return false;
    }
    takeOutput();
    int status = 0;
    const auto ended = ::waitpid(system_->process, &status, WNOHANG);
    if (ended == 0) {
        return true;
    }
    takeOutput();
    succeeded_ = ended > 0 && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    ::close(system_->output);
    *system_ = {};
    return false;
}

void ChildProcess::stop() {
    using namespace std::chrono_literals;
    if (!poll()) {
        return;
    }
    ::kill(system_->process, SIGTERM);
    for (int wait = 0; wait < 50 && poll(); ++wait) {
        std::this_thread::sleep_for(10ms);
    }
    if (system_->process != 0) {
        ::kill(system_->process, SIGKILL);
        ::waitpid(system_->process, nullptr, 0);
        ::close(system_->output);
        *system_ = {};
        succeeded_ = false;
    }
}

#endif

ChildProcess::~ChildProcess() {
    stop();
}

} // namespace eggbert
