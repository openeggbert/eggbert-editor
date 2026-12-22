// SPDX-License-Identifier: GPL-3.0-only
#include "base/files.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <io.h>
#include <shlobj.h>
#else
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace eggbert {

namespace fs = std::filesystem;

namespace {

std::string &organization() {
    static std::string name = "openeggbert";
    return name;
}

std::string &application() {
    static std::string name = "Eggbert Editor";
    return name;
}

std::string lastError() {
    return std::generic_category().message(errno);
}

std::string environment(const char *name) {
#ifdef _WIN32
    const auto *value = _wgetenv(std::wstring(name, name + std::strlen(name)).c_str());
    return value == nullptr ? std::string() : files::fromNative(value);
#else
    const auto *value = std::getenv(name);
    return value == nullptr ? std::string() : value;
#endif
}

// Creates a file that must not exist yet.
std::FILE *createNew(const std::string &path, int mode = 0600) {
#ifdef _WIN32
    static_cast<void>(mode);
    return _wfopen(files::native(path).c_str(), L"wbx");
#else
    const int descriptor = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode);
    return descriptor < 0 ? nullptr : ::fdopen(descriptor, "wb");
#endif
}

bool flushToDisk(std::FILE *file) {
    if (std::fflush(file) != 0) {
        return false;
    }
#ifdef _WIN32
    return _commit(_fileno(file)) == 0;
#else
    return ::fsync(::fileno(file)) == 0;
#endif
}

} // namespace

namespace files {

fs::path native(std::string_view path) {
#ifdef _WIN32
    return fs::path(std::u8string(path.begin(), path.end()));
#else
    return fs::path(std::string(path));
#endif
}

std::string fromNative(const fs::path &path) {
#ifdef _WIN32
    const auto text = path.generic_u8string();
    return std::string(text.begin(), text.end());
#else
    return path.string();
#endif
}

bool exists(std::string_view path) {
    std::error_code error;
    return !path.empty() && fs::exists(native(path), error);
}

bool isFile(std::string_view path) {
    std::error_code error;
    return fs::is_regular_file(native(path), error);
}

bool isDirectory(std::string_view path) {
    std::error_code error;
    return fs::is_directory(native(path), error);
}

bool isLink(std::string_view path) {
    std::error_code error;
    return fs::is_symlink(native(path), error);
}

std::int64_t size(std::string_view path) {
    std::error_code error;
    const auto bytes = fs::file_size(native(path), error);
    return error ? -1 : static_cast<std::int64_t>(bytes);
}

std::int64_t modified(std::string_view path) {
    std::error_code error;
    const auto time = std::filesystem::last_write_time(native(path), error);
    return error ? -1 : static_cast<std::int64_t>(time.time_since_epoch().count());
}

std::string absolute(std::string_view path) {
    std::error_code error;
    auto full = fromNative(fs::absolute(native(path), error).lexically_normal());
    while (full.size() > 1 && full.ends_with('/') && !full.ends_with(":/")) {
        full.pop_back();
    }
    if (full.ends_with("/.")) {
        full.resize(std::max<std::size_t>(1, full.size() - 2));
    }
    return full;
}

std::string canonical(std::string_view path) {
    std::error_code error;
    const auto full = fs::canonical(native(path), error);
    return error || path.empty() ? std::string() : fromNative(full);
}

std::string resolved(std::string_view path) {
    const auto full = canonical(path);
    return full.empty() ? absolute(path) : full;
}

bool same(std::string_view a, std::string_view b) {
    std::error_code error;
    return resolved(a) == resolved(b) || fs::equivalent(native(a), native(b), error);
}

std::string name(std::string_view path) {
#ifdef _WIN32
    const auto slash = path.find_last_of("/\\");
#else
    const auto slash = path.rfind('/');
#endif
    return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

std::string baseName(std::string_view path) {
    const auto file = name(path);
    return file.substr(0, file.rfind('.'));
}

std::string extension(std::string_view path) {
    const auto file = name(path);
    const auto dot = file.rfind('.');
    return dot == std::string::npos ? std::string() : file.substr(dot + 1);
}

std::string parent(std::string_view path) {
    return fromNative(native(absolute(path)).parent_path());
}

std::string join(std::string_view directory, std::string_view name) {
    if (directory.empty() || native(name).is_absolute()) {
        return std::string(name);
    }
    std::string result(directory);
    if (!result.ends_with('/')) {
        result += '/';
    }
    return result.append(name);
}

std::string display(std::string_view path) {
#ifdef _WIN32
    return text::replaced(std::string(path), "/", "\\");
#else
    return std::string(path);
#endif
}

StringList list(std::string_view directory, Kind kind, bool hidden,
                std::initializer_list<std::string_view> extensions) {
    StringList names;
    std::error_code error;
    for (fs::directory_iterator at(native(directory), error), end; !error && at != end;
         at.increment(error)) {
        const auto entry = fromNative(at->path().filename());
        std::error_code kindError;
        const bool folder = at->is_directory(kindError);
        bool secret = entry.starts_with('.');
#ifdef _WIN32
        const auto attributes = GetFileAttributesW(at->path().c_str());
        secret = attributes != INVALID_FILE_ATTRIBUTES &&
                 (attributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0;
#endif
        if ((secret && !hidden) || (kind == Kind::files && !at->is_regular_file(kindError)) ||
            (kind == Kind::directories && !folder)) {
            continue;
        }
        if (extensions.size() != 0 && !folder &&
            std::ranges::none_of(extensions, [&](std::string_view wanted) {
                return text::equalsIgnoringCase(extension(entry), wanted);
            })) {
            continue;
        }
        names << entry;
    }
    std::ranges::sort(names, [](const std::string &a, const std::string &b) {
        const auto left = text::lower(a);
        const auto right = text::lower(b);
        return left != right ? left < right : a < b;
    });
    return names;
}

std::optional<std::string> read(std::string_view path, std::int64_t limit, std::string *error) {
    const auto fail = [&](const std::string &reason) -> std::optional<std::string> {
        if (error != nullptr) {
            *error = reason;
        }
        return std::nullopt;
    };
    if (isDirectory(path)) {
        return fail(std::generic_category().message(EISDIR));
    }
    errno = 0;
#ifdef _WIN32
    auto *file = _wfopen(native(path).c_str(), L"rb");
#else
    auto *file = std::fopen(std::string(path).c_str(), "rb");
#endif
    if (file == nullptr) {
        return fail(lastError());
    }
    std::string bytes;
    std::array<char, 65536> buffer{};
    std::size_t count = 0;
    while (static_cast<std::int64_t>(bytes.size()) <= limit &&
           (count = std::fread(buffer.data(), 1, buffer.size(), file)) > 0) {
        bytes.append(buffer.data(), count);
    }
    const bool failed = std::ferror(file) != 0;
    const auto reason = lastError();
    std::fclose(file);
    if (failed) {
        return fail(reason);
    }
    if (static_cast<std::int64_t>(bytes.size()) > limit) {
        return fail(std::generic_category().message(EFBIG));
    }
    return bytes;
}

bool write(std::string_view path, std::string_view bytes, std::string *error) {
    AtomicFile file{std::string(path)};
    const bool done = file.open() && file.write(bytes) && file.commit();
    if (!done && error != nullptr) {
        *error = file.error();
    }
    return done;
}

bool remove(std::string_view path) {
    std::error_code error;
    return !isDirectory(path) && fs::remove(native(path), error) && !error;
}

bool removeTree(std::string_view directory) {
    std::error_code error;
    fs::remove_all(native(directory), error);
    return !error;
}

bool rename(std::string_view from, std::string_view to) {
#ifdef _WIN32
    return MoveFileExW(native(from).c_str(), native(to).c_str(), 0) != 0;
#else
    // A hard link fails when the target exists, unlike rename(2).
    const std::string source(from);
    const std::string target(to);
    if (isFile(from) && !isLink(from) && ::link(source.c_str(), target.c_str()) == 0) {
        return ::unlink(source.c_str()) == 0;
    }
    if (exists(to) || isLink(to)) {
        return false;
    }
    return ::rename(source.c_str(), target.c_str()) == 0;
#endif
}

bool createDirectories(std::string_view directory) {
    std::error_code error;
    fs::create_directories(native(directory), error);
    return isDirectory(directory);
}

std::string temporaryDirectory() {
    std::error_code error;
    const auto path = fs::temp_directory_path(error);
    return error ? std::string("/tmp") : absolute(fromNative(path));
}

std::string homeDirectory() {
#ifdef _WIN32
    return environment("USERPROFILE");
#else
    if (const auto home = environment("HOME"); !home.empty()) {
        return home;
    }
    const auto *user = ::getpwuid(::getuid());
    return user != nullptr ? user->pw_dir : "/";
#endif
}

namespace {

std::string userDirectory(const char *variable, const char *fallback) {
#if defined(_WIN32)
    static_cast<void>(variable);
    static_cast<void>(fallback);
    PWSTR folder = nullptr;
    std::string result;
    if (SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &folder) == S_OK) {
        result = fromNative(folder);
    }
    CoTaskMemFree(folder);
    return result;
#elif defined(__APPLE__)
    static_cast<void>(variable);
    static_cast<void>(fallback);
    return homeDirectory() + "/Library/Application Support";
#else
    const auto chosen = environment(variable);
    return chosen.starts_with('/') ? chosen : homeDirectory() + fallback;
#endif
}

} // namespace

std::string dataDirectory() {
    return userDirectory("XDG_DATA_HOME", "/.local/share") + '/' + organization() + '/' +
           application();
}

std::string configurationDirectory() {
    return userDirectory("XDG_CONFIG_HOME", "/.config") + '/' + organization();
}

void setProgramName(std::string organizationName, std::string applicationName) {
    organization() = std::move(organizationName);
    application() = std::move(applicationName);
}

const std::string &organizationName() {
    return organization();
}

const std::string &applicationName() {
    return application();
}

std::string findProgram(std::string_view program) {
#ifdef _WIN32
    constexpr char separator = ';';
    const std::initializer_list<std::string_view> endings{"", ".exe", ".com", ".bat"};
#else
    constexpr char separator = ':';
    const std::initializer_list<std::string_view> endings{""};
#endif
    for (const auto &directory : text::split(environment("PATH"), separator, true)) {
        for (const auto ending : endings) {
            const auto path = join(directory, std::string(program) + std::string(ending));
#ifdef _WIN32
            if (isFile(path)) {
#else
            if (isFile(path) && ::access(path.c_str(), X_OK) == 0) {
#endif
                return path;
            }
        }
    }
    return {};
}

} // namespace files

AtomicFile::AtomicFile(std::string path) : path_(std::move(path)) {}

AtomicFile::~AtomicFile() {
    cancel();
}

bool AtomicFile::fail(const std::string &reason) {
    error_ = reason;
    cancel();
    return false;
}

bool AtomicFile::open() {
    target_ = files::resolved(path_);
    if (path_.empty() || files::isDirectory(target_)) {
        return fail(std::generic_category().message(path_.empty() ? ENOENT : EISDIR));
    }
#ifndef _WIN32
    if (files::exists(target_) && ::access(target_.c_str(), W_OK) != 0) {
        return fail(lastError());
    }
#endif
    for (int attempt = 0; attempt < 100 && file_ == nullptr; ++attempt) {
        temporary_ = target_ + '.' + randomName(6);
        errno = 0;
        file_ = createNew(temporary_, 0666);
        if (file_ == nullptr && errno != EEXIST) {
            break;
        }
    }
    if (file_ == nullptr) {
        temporary_.clear();
        return fail(lastError());
    }
#ifndef _WIN32
    // The new file has the permissions of the one it replaces.
    struct stat info{};
    if (::stat(target_.c_str(), &info) == 0) {
        static_cast<void>(::fchmod(::fileno(file_), info.st_mode & 07777));
    }
#endif
    return true;
}

bool AtomicFile::write(std::string_view bytes) {
    if (file_ == nullptr) {
        return false;
    }
    if (std::fwrite(bytes.data(), 1, bytes.size(), file_) != bytes.size()) {
        return fail(lastError());
    }
    return true;
}

bool AtomicFile::commit() {
    if (file_ == nullptr) {
        return false;
    }
    if (!flushToDisk(file_)) {
        return fail(lastError());
    }
    const bool closed = std::fclose(file_) == 0;
    file_ = nullptr;
    std::error_code error;
    if (closed) {
        fs::rename(files::native(temporary_), files::native(target_), error);
    }
    if (!closed || error) {
        return fail(error ? error.message() : lastError());
    }
    temporary_.clear();
    return true;
}

void AtomicFile::cancel() {
    if (file_ != nullptr) {
        std::fclose(file_);
        file_ = nullptr;
    }
    if (!temporary_.empty()) {
        files::remove(temporary_);
        temporary_.clear();
    }
}

TemporaryDirectory::TemporaryDirectory(std::string prefix) {
    for (int attempt = 0; attempt < 100; ++attempt) {
        const auto path = prefix + randomName(6);
        std::error_code error;
        if (fs::create_directory(files::native(path), error)) {
            fs::permissions(files::native(path), fs::perms::owner_all, error);
            path_ = path;
            return;
        }
    }
}

TemporaryDirectory::~TemporaryDirectory() {
    if (!keep_ && !path_.empty()) {
        files::removeTree(path_);
    }
}

TemporaryFile::TemporaryFile(std::string prefix, std::string_view suffix,
                             std::string_view contents) {
    for (int attempt = 0; attempt < 100; ++attempt) {
        const auto path = (prefix + randomName(6)).append(suffix);
        errno = 0;
        auto *file = createNew(path);
        if (file == nullptr) {
            if (errno == EEXIST) {
                continue;
            }
            return;
        }
        const bool written =
            std::fwrite(contents.data(), 1, contents.size(), file) == contents.size();
        if (std::fclose(file) == 0 && written) {
            path_ = path;
        } else {
            files::remove(path);
        }
        return;
    }
}

TemporaryFile::~TemporaryFile() {
    if (!keep_ && !path_.empty()) {
        files::remove(path_);
    }
}

namespace {

std::uint64_t randomNumber() {
    static thread_local std::mt19937_64 generator = [] {
        std::random_device device;
        std::seed_seq seed{device(), device(), device(), device(), device(), device()};
        return std::mt19937_64(seed);
    }();
    return generator();
}

} // namespace

std::string randomName(std::size_t length) {
    constexpr std::string_view characters =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
    std::string result;
    while (result.size() < length) {
        result += characters[randomNumber() % characters.size()];
    }
    return result;
}

std::string randomUuid() {
    const auto high = (randomNumber() & ~0xF000ULL) | 0x4000ULL;
    const auto low = (randomNumber() >> 2) | (1ULL << 63);
    std::array<char, 40> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%08llx-%04llx-%04llx-%04llx-%012llx",
                  static_cast<unsigned long long>(high >> 32),
                  static_cast<unsigned long long>((high >> 16) & 0xFFFF),
                  static_cast<unsigned long long>(high & 0xFFFF),
                  static_cast<unsigned long long>(low >> 48),
                  static_cast<unsigned long long>(low & 0xFFFFFFFFFFFFULL));
    return buffer.data();
}

} // namespace eggbert
