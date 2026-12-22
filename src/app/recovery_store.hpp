// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

#include "base/text.hpp"
#include "base/time.hpp"

namespace eggbert {

// One stored copy of a document's bytes.
struct RecoveryEntry {
    // File inside the store.
    std::string storePath;
    // The world file the bytes belong to (canonical path when it existed).
    std::string originalPath;
    // Empty for an autosave; the user's name for a snapshot.
    std::string name;
    bool snapshot = false;
    Moment saved{};
    // Size and SHA-256 of the bytes that were on disk when the copy was made.
    std::int64_t baseSize = 0;
    std::string baseSha256;
    std::int64_t payloadSize = 0;

    friend bool operator==(const RecoveryEntry &, const RecoveryEntry &) = default;
};

// A per-user directory of autosaves (unsaved bytes of open documents, for
// recovery after a crash) and named snapshots. Nothing is ever written next
// to a world file. Every file carries checksums and is validated before its
// bytes are handed out; a damaged file is reported, never applied.
class RecoveryStore {
public:
    // Snapshots kept per world file; the oldest goes when one more is taken.
    static constexpr int maximumSnapshotsPerFile = 20;
    static constexpr std::int64_t maximumPayloadBytes = 64 * 1024 * 1024;

    explicit RecoveryStore(std::string directory = defaultDirectory());
    [[nodiscard]] static std::string defaultDirectory();
    [[nodiscard]] const std::string &directory() const { return directory_; }

    // One autosave per world file; writing replaces the previous one
    // atomically. `baseBytes` are the bytes last read from or written to disk.
    bool writeAutosave(const std::string &originalPath, std::span<const std::byte> baseBytes,
                       std::span<const std::byte> currentBytes);
    void removeAutosave(const std::string &originalPath);
    [[nodiscard]] std::vector<RecoveryEntry> autosaves() const;

    bool writeSnapshot(const std::string &originalPath, const std::string &name,
                       std::span<const std::byte> baseBytes,
                       std::span<const std::byte> currentBytes);
    // Newest first.
    [[nodiscard]] std::vector<RecoveryEntry> snapshots(const std::string &originalPath) const;

    // The stored bytes, or why they cannot be used.
    [[nodiscard]] std::expected<std::string, std::string> read(const RecoveryEntry &entry) const;
    bool remove(const RecoveryEntry &entry);

    // Files in the store that could not be understood (damaged, truncated,
    // foreign), by path.
    [[nodiscard]] StringList damagedFiles() const;

    [[nodiscard]] static std::string sha256(std::span<const std::byte> bytes);

private:
    [[nodiscard]] bool holds(const RecoveryEntry &entry) const;
    [[nodiscard]] std::string keyFor(const std::string &originalPath) const;
    bool write(const std::string &target, const RecoveryEntry &entry,
               std::span<const std::byte> bytes) const;
    [[nodiscard]] std::vector<RecoveryEntry> list(bool snapshots, StringList *damaged) const;

    std::string directory_;
};

} // namespace eggbert
