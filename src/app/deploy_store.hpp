// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "base/time.hpp"

namespace eggbert {

enum class DeployMode { replace, createOnly };

// One world put into an installation.
struct DeployRecord {
    // Identifier inside the store.
    std::string id;
    // The file that was written, inside the installation's data directory.
    std::string targetPath;
    Moment time{};
    std::string deployedSha256;
    std::int64_t deployedSize = 0;
    // What the target held before; false when the file did not exist.
    bool hadPrevious = false;
    std::string previousSha256;
    std::int64_t previousSize = 0;

    friend bool operator==(const DeployRecord &, const DeployRecord &) = default;
};

// Puts world bytes into a game installation and can take them out again.
//
// The file being replaced is first copied, verified, into a per-user
// directory (never into the installation); the new bytes then replace the
// target in one step through a temporary file in the same directory and are
// read back. Failed deployments attempt a verified restoration and report
// the retained backup path if restoration fails.
// A rollback restores the kept bytes the same way (or removes a file that
// did not exist before) and verifies them.
class DeployStore {
public:
    static constexpr std::int64_t maximumFileBytes = 64 * 1024 * 1024;

    explicit DeployStore(std::string directory = defaultDirectory());
    [[nodiscard]] static std::string defaultDirectory();
    [[nodiscard]] const std::string &directory() const { return directory_; }

    // `fileName` is created in `dataDirectory`, or replaces the entry of
    // that name there whatever its letter case. The error says which step
    // failed and where to recover original bytes if restoration also fails.
    std::expected<DeployRecord, std::string> deploy(const std::string &dataDirectory,
                                                const std::string &fileName,
                                                std::span<const std::byte> bytes,
                                                DeployMode mode = DeployMode::replace);

    // Deploys not rolled back yet, newest first.
    [[nodiscard]] std::vector<DeployRecord> records() const;

    // Refused when the target no longer holds what was deployed (the game
    // or the user changed it since), unless `evenIfChanged`.
    std::expected<void, std::string> rollBack(const DeployRecord &record, bool evenIfChanged = false);
    // Forgets a deploy and its kept bytes without touching the installation.
    bool forget(const DeployRecord &record);

    // Test hook: called before each step with its name; returning true
    // makes that step fail. Steps: "backup", "write", "verify", "record",
    // "restore".
    std::function<bool(const char *step)> failAt;

private:
    [[nodiscard]] std::string backupPath(const std::string &id) const;
    [[nodiscard]] std::string recordPath(const std::string &id) const;
    [[nodiscard]] bool fails(const char *step) const { return failAt && failAt(step); }

    std::string directory_;
};

} // namespace eggbert
