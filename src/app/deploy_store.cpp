// SPDX-License-Identifier: GPL-3.0-only
#include "app/deploy_store.hpp"

#include <algorithm>
#include <optional>

#include "base/files.hpp"
#include "base/hash.hpp"
#include "base/json.hpp"
#include "base/translation.hpp"

namespace eggbert {

namespace {

std::optional<std::string> readAll(const std::string &path) {
    return files::read(path, DeployStore::maximumFileBytes);
}

} // namespace

DeployStore::DeployStore(std::string directory) : directory_(std::move(directory)) {}

std::string DeployStore::defaultDirectory() {
    return files::dataDirectory() + "/deploys";
}

std::string DeployStore::backupPath(const std::string &id) const {
    return files::join(directory_, id + ".previous");
}

std::string DeployStore::recordPath(const std::string &id) const {
    return files::join(directory_, id + ".json");
}

std::expected<DeployRecord, std::string> DeployStore::deploy(const std::string &dataDirectory,
                                                         const std::string &fileName,
                                                         std::span<const std::byte> bytes,
                                                         DeployMode mode) {
    if (fileName.empty() || files::name(fileName) != fileName ||
        !files::isDirectory(dataDirectory)) {
        return std::unexpected(translate("eggbert::Files", "%1 is not a file name in an existing directory.")
                                   .arg(files::join(dataDirectory, fileName)));
    }
    if (!files::createDirectories(directory_)) {
        return std::unexpected(
            translate("eggbert::Files", "The backup directory %1 cannot be created.").arg(directory_));
    }
    // An existing entry keeps its own spelling (WORLD001.BLP stays that).
    std::string target = files::join(dataDirectory, fileName);
    for (const auto &entry : files::list(dataDirectory, files::Kind::files)) {
        if (text::equalsIgnoringCase(entry, fileName)) {
            target = files::join(dataDirectory, entry);
            break;
        }
    }
    const auto payload = stringOf(bytes);
    DeployRecord record;
    record.id = randomUuid();
    record.targetPath = target;
    record.time = now();
    record.deployedSha256 = sha256(payload);
    record.deployedSize = static_cast<std::int64_t>(payload.size());

    std::string previous;
    if (files::exists(target)) {
        if (mode == DeployMode::createOnly) {
            return std::unexpected(translate("eggbert::Files", "%1 already exists.").arg(target));
        }
        const auto read = readAll(target);
        if (!read) {
            return std::unexpected(
                translate("eggbert::Files", "%1 cannot be read, so it cannot be backed up.").arg(target));
        }
        previous = *read;
        record.hadPrevious = true;
        record.previousSha256 = sha256(previous);
        record.previousSize = static_cast<std::int64_t>(previous.size());
        const auto backup = backupPath(record.id);
        const bool written = !fails("backup") && files::write(backup, previous);
        const auto check = written ? readAll(backup) : std::nullopt;
        if (!check || *check != previous) {
            files::remove(backup);
            return std::unexpected(
                translate("eggbert::Files", "The backup of %1 could not be written and verified.").arg(target));
        }
    }
    const auto undo = [&](std::string reason) -> std::expected<DeployRecord, std::string> {
        const bool restored = !fails("restore") &&
            (record.hadPrevious ? files::write(target, previous) && readAll(target) == previous
                                : files::remove(target) && !files::exists(target));
        if (!restored) {
            reason += record.hadPrevious
                ? translate("eggbert::Files", " Recovery failed for %1. Original bytes are in %2.").arg(target, backupPath(record.id))
                : translate("eggbert::Files", " The newly written file could not be removed: %1.").arg(target);
        } else {
            files::remove(backupPath(record.id));
            reason += translate("eggbert::Files", " The previous state was restored.");
        }
        return std::unexpected(reason);
    };
    bool written = false;
    if (!fails("write")) {
        if (mode == DeployMode::createOnly) {
            // Renaming refuses to replace an existing target. Stage beside it
            // so readers only see the finished world when it is published.
            TemporaryFile staged(files::join(dataDirectory, ".eggbert-world-"), "", payload);
            if (staged.isValid()) {
                // Check again for a case variant added during staging on a case-sensitive disk.
                const auto names = files::list(dataDirectory, files::Kind::files, true);
                written = std::ranges::none_of(names,
                                               [&](const std::string &name) {
                                                   return text::equalsIgnoringCase(name, fileName);
                                               }) &&
                          files::rename(staged.path(), target);
                if (written) {
                    staged.keep();
                }
            }
        } else {
            written = files::write(target, payload);
        }
    }
    if (!written) {
        files::remove(backupPath(record.id));
        return std::unexpected(translate("eggbert::Files", "%1 could not be written.").arg(target));
    }
    const auto check = fails("verify") ? std::nullopt : readAll(target);
    if (!check || *check != payload) {
        return undo(translate("eggbert::Files", "%1 did not read back as written.").arg(target));
    }
    Json json;
    json["id"] = record.id;
    json["target"] = record.targetPath;
    json["time"] = toIso(record.time);
    json["deployedSha256"] = text::toHex(record.deployedSha256);
    json["deployedSize"] = static_cast<double>(record.deployedSize);
    json["hadPrevious"] = record.hadPrevious;
    json["previousSha256"] = text::toHex(record.previousSha256);
    json["previousSize"] = static_cast<double>(record.previousSize);
    if (fails("record") || !files::write(recordPath(record.id), json.write())) {
        return undo(translate("eggbert::Files", "The deploy of %1 could not be recorded.").arg(target));
    }
    return record;
}

std::vector<DeployRecord> DeployStore::records() const {
    std::vector<DeployRecord> result;
    for (const auto &name : files::list(directory_, files::Kind::files, false, {"json"})) {
        const auto bytes = readAll(files::join(directory_, name));
        if (!bytes) {
            continue;
        }
        const auto json = Json::parse(*bytes);
        const auto time = fromIso(json["time"].text());
        DeployRecord record;
        record.id = json["id"].text();
        record.targetPath = json["target"].text();
        record.time = time.value_or(Moment{});
        record.deployedSha256 = text::fromHex(json["deployedSha256"].text());
        record.deployedSize = static_cast<std::int64_t>(json["deployedSize"].number());
        record.hadPrevious = json["hadPrevious"].flag();
        record.previousSha256 = text::fromHex(json["previousSha256"].text());
        record.previousSize = static_cast<std::int64_t>(json["previousSize"].number());
        // The file name is the identifier: a record that says otherwise, or
        // that lost its kept bytes, is not offered.
        if (record.id + ".json" != name || record.targetPath.empty() ||
            !time || record.deployedSha256.size() != 32 ||
            (record.hadPrevious && !files::exists(backupPath(record.id)))) {
            continue;
        }
        result.push_back(std::move(record));
    }
    std::ranges::sort(result, [](const DeployRecord &a, const DeployRecord &b) {
        return a.time != b.time ? a.time > b.time : a.id > b.id;
    });
    return result;
}

std::expected<void, std::string> DeployStore::rollBack(const DeployRecord &record,
                                                   bool evenIfChanged) {
    const auto current = readAll(record.targetPath);
    const bool unchanged = current && sha256(*current) == record.deployedSha256;
    if (!unchanged && !evenIfChanged) {
        return std::unexpected(
            translate("eggbert::Files", "%1 no longer holds what was deployed (it was changed or removed "
                           "since), so it was left alone.")
                .arg(record.targetPath));
    }
    if (record.hadPrevious) {
        const auto previous = readAll(backupPath(record.id));
        if (!previous || sha256(*previous) != record.previousSha256 ||
            static_cast<std::int64_t>(previous->size()) != record.previousSize) {
            return std::unexpected(
                translate("eggbert::Files", "The kept copy of %1 is missing or damaged; nothing was changed.")
                    .arg(record.targetPath));
        }
        if (fails("restore") || !files::write(record.targetPath, *previous)) {
            return std::unexpected(
                translate("eggbert::Files", "%1 could not be written; it is as it was.").arg(record.targetPath));
        }
        const auto check = readAll(record.targetPath);
        if (!check || *check != *previous) {
            return std::unexpected(
                translate("eggbert::Files", "%1 did not read back as restored.").arg(record.targetPath));
        }
    } else if (files::exists(record.targetPath) &&
               (fails("restore") || !files::remove(record.targetPath))) {
        return std::unexpected(
            translate("eggbert::Files", "%1 could not be removed; it is as it was.").arg(record.targetPath));
    }
    forget(record);
    return {};
}

bool DeployStore::forget(const DeployRecord &record) {
    files::remove(backupPath(record.id));
    return files::remove(recordPath(record.id));
}

} // namespace eggbert
