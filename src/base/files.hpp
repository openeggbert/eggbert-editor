// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

#include "base/text.hpp"

namespace eggbert {

// Paths are UTF-8 texts with '/' between their parts on every system; only
// this module turns them into the system's own form. Nothing here throws:
// what cannot be read or written is reported by the result.
namespace files {

[[nodiscard]] std::filesystem::path native(std::string_view path);
[[nodiscard]] std::string fromNative(const std::filesystem::path &path);

[[nodiscard]] bool exists(std::string_view path);
[[nodiscard]] bool isFile(std::string_view path);
[[nodiscard]] bool isDirectory(std::string_view path);
[[nodiscard]] bool isLink(std::string_view path);
// -1 when there is no such file.
[[nodiscard]] std::int64_t size(std::string_view path);
// When the file was written last, as a number that changes with it.
[[nodiscard]] std::int64_t modified(std::string_view path);
// Without looking at the disk: absolute, and without "." and "..".
[[nodiscard]] std::string absolute(std::string_view path);
// With links resolved; empty when nothing is there.
[[nodiscard]] std::string canonical(std::string_view path);
// The canonical path of what exists, otherwise the absolute one.
[[nodiscard]] std::string resolved(std::string_view path);
// Whether both name the same file on disk (or would name it).
[[nodiscard]] bool same(std::string_view a, std::string_view b);

// The last part; empty when the path ends with '/'.
[[nodiscard]] std::string name(std::string_view path);
// The name without its last extension, and that extension without the dot.
[[nodiscard]] std::string baseName(std::string_view path);
[[nodiscard]] std::string extension(std::string_view path);
// The absolute path of the directory that holds `path`.
[[nodiscard]] std::string parent(std::string_view path);
// `name` in `directory`; an absolute name stays as it is.
[[nodiscard]] std::string join(std::string_view directory, std::string_view name);
// How the system writes the path, for showing it.
[[nodiscard]] std::string display(std::string_view path);

enum class Kind { files, directories, everything };
// Names in a directory, sorted without regard to case. Hidden ones only
// with `hidden`. `extensions` limits files, e.g. {"blp", "xch"}; letter
// case does not count.
[[nodiscard]] StringList list(std::string_view directory, Kind kind, bool hidden = false,
                              std::initializer_list<std::string_view> extensions = {});

// Everything, or nothing with the reason in `error` (also for a file of more
// than `limit` bytes).
[[nodiscard]] std::optional<std::string> read(std::string_view path,
                                              std::int64_t limit = std::int64_t{1} << 40,
                                              std::string *error = nullptr);
// Through a temporary file beside the target: the target has either its old
// or its new contents, never something between.
bool write(std::string_view path, std::string_view bytes, std::string *error = nullptr);
bool remove(std::string_view path);
bool removeTree(std::string_view directory);
// Refuses to replace anything.
bool rename(std::string_view from, std::string_view to);
bool createDirectories(std::string_view directory);

[[nodiscard]] std::string temporaryDirectory();
[[nodiscard]] std::string homeDirectory();
// Where the program keeps the user's files; see setProgramName().
[[nodiscard]] std::string dataDirectory();
[[nodiscard]] std::string configurationDirectory();
// Settings and data live under these two names.
void setProgramName(std::string organization, std::string application);
[[nodiscard]] const std::string &organizationName();
[[nodiscard]] const std::string &applicationName();
// A program in the search path; empty when there is none.
[[nodiscard]] std::string findProgram(std::string_view name);

} // namespace files

// Replaces a file in one step. Destroying it without commit() leaves the
// target as it was.
class AtomicFile {
public:
    explicit AtomicFile(std::string path);
    ~AtomicFile();
    AtomicFile(const AtomicFile &) = delete;
    AtomicFile &operator=(const AtomicFile &) = delete;

    bool open();
    bool write(std::string_view bytes);
    bool commit();
    void cancel();
    [[nodiscard]] const std::string &error() const { return error_; }

private:
    bool fail(const std::string &reason);
    std::string path_;
    std::string target_; // with links resolved
    std::string temporary_;
    std::FILE *file_ = nullptr;
    std::string error_;
};

// A directory or a file that disappears with the object. The name is
// `prefix`, random characters and `suffix`.
class TemporaryDirectory {
public:
    explicit TemporaryDirectory(std::string prefix = files::temporaryDirectory() + "/eggbert-");
    ~TemporaryDirectory();
    TemporaryDirectory(const TemporaryDirectory &) = delete;
    TemporaryDirectory &operator=(const TemporaryDirectory &) = delete;
    [[nodiscard]] bool isValid() const { return !path_.empty(); }
    [[nodiscard]] const std::string &path() const { return path_; }
    [[nodiscard]] std::string filePath(std::string_view name) const {
        return files::join(path_, name);
    }
    void keep() { keep_ = true; }

private:
    std::string path_;
    bool keep_ = false;
};

class TemporaryFile {
public:
    TemporaryFile(std::string prefix, std::string_view suffix, std::string_view contents);
    ~TemporaryFile();
    TemporaryFile(const TemporaryFile &) = delete;
    TemporaryFile &operator=(const TemporaryFile &) = delete;
    // False when the contents could not be written.
    [[nodiscard]] bool isValid() const { return !path_.empty(); }
    [[nodiscard]] const std::string &path() const { return path_; }
    void keep() { keep_ = true; }

private:
    std::string path_;
    bool keep_ = false;
};

// Letters and digits that no other call returns.
[[nodiscard]] std::string randomName(std::size_t length);
// A random UUID in lower case, without braces.
[[nodiscard]] std::string randomUuid();

} // namespace eggbert
