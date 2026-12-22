// SPDX-License-Identifier: GPL-3.0-only
#include "app/recovery_store.hpp"

#include <algorithm>
#include <string_view>

#include "base/files.hpp"
#include "base/hash.hpp"

namespace eggbert {

namespace {

constexpr std::string_view magic = "EGGBERT-RECOVERY\n";
constexpr std::uint32_t formatVersion = 1;

// The header is what QDataStream of Qt 6.0 writes, which the first versions
// of the editor used: numbers are big-endian, a text is its length in bytes
// and UTF-16, a run of bytes is its length and the bytes. The length
// 0xFFFFFFFF marks a text or run that is null.
class HeaderReader {
public:
    explicit HeaderReader(std::string_view bytes) : rest_(bytes) {}

    std::uint64_t number(std::size_t bytes) {
        std::uint64_t value = 0;
        for (const char c : take(bytes)) {
            value = value << 8 | static_cast<unsigned char>(c);
        }
        return value;
    }
    std::string bytes() {
        const auto size = number(4);
        return size == 0xFFFFFFFFu ? std::string() : std::string(take(size));
    }
    std::string text() {
        const auto units = bytes();
        std::u32string characters;
        for (std::size_t at = 0; at + 1 < units.size(); at += 2) {
            const auto unit = [&](std::size_t where) -> char32_t {
                return static_cast<char32_t>(static_cast<unsigned char>(units[where]) << 8 |
                                             static_cast<unsigned char>(units[where + 1]));
            };
            auto c = unit(at);
            if (c >= 0xD800 && c < 0xDC00 && at + 3 < units.size() && unit(at + 2) >= 0xDC00 &&
                unit(at + 2) < 0xE000) {
                c = 0x10000 + ((c - 0xD800) << 10) + (unit(at + 2) - 0xDC00);
                at += 2;
            }
            characters += c;
        }
        failed_ = failed_ || units.size() % 2 != 0;
        return text::encode(characters);
    }
    [[nodiscard]] bool failed() const { return failed_; }
    [[nodiscard]] std::string_view rest() const { return rest_; }

private:
    std::string_view take(std::size_t count) {
        if (count > rest_.size()) {
            failed_ = true;
            count = 0;
        }
        const auto taken = rest_.substr(0, count);
        rest_.remove_prefix(count);
        return taken;
    }
    std::string_view rest_;
    bool failed_ = false;
};

class HeaderWriter {
public:
    HeaderWriter &number(std::uint64_t value, int bytes) {
        for (int shift = 8 * (bytes - 1); shift >= 0; shift -= 8) {
            result_ += static_cast<char>(value >> shift);
        }
        return *this;
    }
    HeaderWriter &bytes(std::string_view value) {
        number(value.size(), 4);
        result_ += value;
        return *this;
    }
    HeaderWriter &text(std::string_view value) {
        std::string units;
        const auto unit = [&](char32_t c) {
            units += static_cast<char>(c >> 8);
            units += static_cast<char>(c);
        };
        for (const auto c : text::decode(value)) {
            if (c < 0x10000) {
                unit(c);
            } else {
                unit(0xD800 + ((c - 0x10000) >> 10));
                unit(0xDC00 + ((c - 0x10000) & 0x3FF));
            }
        }
        return bytes(units);
    }
    [[nodiscard]] const std::string &result() const { return result_; }

private:
    std::string result_;
};

struct Parsed {
    RecoveryEntry entry;
    std::string payload;
};

// Reads and validates a whole store file.
std::expected<Parsed, std::string> parse(const std::string &path) {
    if (files::size(path) > RecoveryStore::maximumPayloadBytes + 1024 * 1024) {
        return std::unexpected("is too large");
    }
    const auto contents = files::read(path);
    if (!contents) {
        return std::unexpected("cannot be opened");
    }
    if (!contents->starts_with(magic)) {
        return std::unexpected("is not a recovery file");
    }
    HeaderReader header(std::string_view(*contents).substr(magic.size()));
    if (header.number(4) != formatVersion || header.failed()) {
        return std::unexpected("has an unknown format version");
    }
    Parsed parsed;
    auto &entry = parsed.entry;
    const auto kind = header.number(1);
    entry.originalPath = header.text();
    entry.name = header.text();
    entry.baseSize = static_cast<std::int64_t>(header.number(8));
    entry.baseSha256 = header.bytes();
    entry.saved = Moment(std::chrono::milliseconds(static_cast<std::int64_t>(header.number(8))));
    entry.payloadSize = static_cast<std::int64_t>(header.number(8));
    const auto payloadSha = header.bytes();
    if (header.failed() || kind > 1 || entry.baseSize < 0 || entry.payloadSize < 0 ||
        entry.payloadSize > RecoveryStore::maximumPayloadBytes || entry.baseSha256.size() != 32 ||
        payloadSha.size() != 32 || entry.originalPath.empty()) {
        return std::unexpected("has a damaged header");
    }
    if (static_cast<std::int64_t>(header.rest().size()) != entry.payloadSize) {
        return std::unexpected("is truncated or has extra data");
    }
    if (sha256(header.rest()) != payloadSha) {
        return std::unexpected("fails its checksum");
    }
    parsed.payload = header.rest();
    entry.snapshot = kind == 1;
    entry.storePath = path;
    return parsed;
}

} // namespace

RecoveryStore::RecoveryStore(std::string directory) : directory_(std::move(directory)) {}

std::string RecoveryStore::defaultDirectory() {
    return files::dataDirectory() + "/recovery";
}

std::string RecoveryStore::sha256(std::span<const std::byte> bytes) {
    return eggbert::sha256({reinterpret_cast<const char *>(bytes.data()), bytes.size()});
}

std::string RecoveryStore::keyFor(const std::string &originalPath) const {
    return text::toHex(sha1(files::resolved(originalPath)));
}

bool RecoveryStore::write(const std::string &target, const RecoveryEntry &entry,
                          std::span<const std::byte> bytes) const {
    if (static_cast<std::int64_t>(bytes.size()) > maximumPayloadBytes ||
        !files::createDirectories(directory_)) {
        return false;
    }
    const std::string_view payload(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    HeaderWriter header;
    header.number(formatVersion, 4)
        .number(entry.snapshot ? 1 : 0, 1)
        .text(entry.originalPath)
        .text(entry.name)
        .number(static_cast<std::uint64_t>(entry.baseSize), 8)
        .bytes(entry.baseSha256)
        .number(static_cast<std::uint64_t>(entry.saved.time_since_epoch().count()), 8)
        .number(payload.size(), 8)
        .bytes(eggbert::sha256(payload));
    AtomicFile file(target);
    return file.open() && file.write(magic) && file.write(header.result()) &&
           file.write(payload) && file.commit();
}

bool RecoveryStore::writeAutosave(const std::string &originalPath, std::span<const std::byte> baseBytes,
                                  std::span<const std::byte> currentBytes) {
    RecoveryEntry entry;
    entry.originalPath = files::resolved(originalPath);
    entry.saved = now();
    entry.baseSize = static_cast<std::int64_t>(baseBytes.size());
    entry.baseSha256 = sha256(baseBytes);
    return write(files::join(directory_, keyFor(originalPath) + ".autosave"),
                 entry, currentBytes);
}

void RecoveryStore::removeAutosave(const std::string &originalPath) {
    files::remove(files::join(directory_, keyFor(originalPath) + ".autosave"));
}

bool RecoveryStore::writeSnapshot(const std::string &originalPath, const std::string &name,
                                  std::span<const std::byte> baseBytes,
                                  std::span<const std::byte> currentBytes) {
    RecoveryEntry entry;
    entry.originalPath = files::resolved(originalPath);
    entry.name = text::left(text::trimmed(name), 80);
    entry.snapshot = true;
    entry.saved = now();
    entry.baseSize = static_cast<std::int64_t>(baseBytes.size());
    entry.baseSha256 = sha256(baseBytes);
    // A unique name: time, then a counter for several in one millisecond.
    const auto stem = keyFor(originalPath) + '-' +
                      std::to_string(entry.saved.time_since_epoch().count());
    std::string target;
    for (int attempt = 0; attempt < 1000; ++attempt) {
        target = files::join(directory_, stem + '-' + std::to_string(attempt) +
                                           ".snapshot");
        if (!files::exists(target)) {
            break;
        }
    }
    if (!write(target, entry, currentBytes)) {
        return false;
    }
    auto existing = snapshots(originalPath);
    while (static_cast<int>(existing.size()) > maximumSnapshotsPerFile) {
        files::remove(existing.back().storePath);
        existing.pop_back();
    }
    return true;
}

std::vector<RecoveryEntry> RecoveryStore::list(bool snapshots, StringList *damaged) const {
    std::vector<RecoveryEntry> entries;
    for (const auto &name :
         files::list(directory_, files::Kind::files, false, {"autosave", "snapshot"})) {
        const auto path = files::join(directory_, name);
        const auto parsed = parse(path);
        if (!parsed) {
            if (damaged != nullptr) {
                *damaged << path;
            }
        } else if (parsed->entry.snapshot == snapshots) {
            entries.push_back(parsed->entry);
        }
    }
    return entries;
}

std::vector<RecoveryEntry> RecoveryStore::autosaves() const {
    return list(false, nullptr);
}

std::vector<RecoveryEntry> RecoveryStore::snapshots(const std::string &originalPath) const {
    const auto wanted = files::resolved(originalPath);
    auto entries = list(true, nullptr);
    std::erase_if(entries, [&](const RecoveryEntry &entry) { return entry.originalPath != wanted; });
    std::ranges::sort(entries, [](const RecoveryEntry &left, const RecoveryEntry &right) {
        return left.saved != right.saved ? left.saved > right.saved
                                         : left.storePath > right.storePath;
    });
    return entries;
}

StringList RecoveryStore::damagedFiles() const {
    StringList damaged;
    const auto ignored = list(false, &damaged);
    static_cast<void>(ignored);
    return damaged;
}

// Only files of this store are read and removed.
bool RecoveryStore::holds(const RecoveryEntry &entry) const {
    const auto directory = files::parent(entry.storePath);
    return directory == files::absolute(directory_) ||
           files::resolved(directory) == files::resolved(directory_);
}

std::expected<std::string, std::string> RecoveryStore::read(const RecoveryEntry &entry) const {
    if (!holds(entry)) {
        return std::unexpected("is not in the recovery store");
    }
    auto parsed = parse(entry.storePath);
    if (!parsed) {
        return std::unexpected(parsed.error());
    }
    return std::move(parsed->payload);
}

bool RecoveryStore::remove(const RecoveryEntry &entry) {
    return holds(entry) && files::remove(entry.storePath);
}

} // namespace eggbert
