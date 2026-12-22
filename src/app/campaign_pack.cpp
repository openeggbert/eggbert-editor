// SPDX-License-Identifier: GPL-3.0-only
#include "app/campaign_pack.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <set>
#include <span>

#include "app/inflate.hpp"
#include "base/files.hpp"
#include "base/hash.hpp"
#include "base/json.hpp"
#include "base/translation.hpp"
#include "world/text_world_image.hpp"
#include "world/world_probe.hpp"
#include "world/world_view.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text) {
    return translate("eggbert::Files", text);
}

std::unexpected<std::string> fail(const std::string &message) {
    return std::unexpected(message);
}

std::uint32_t crc32(const std::string &bytes) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> values{};
        for (std::uint32_t index = 0; index < 256; ++index) {
            std::uint32_t value = index;
            for (int bit = 0; bit < 8; ++bit) {
                value = (value & 1u) != 0 ? 0xEDB88320u ^ (value >> 1) : value >> 1;
            }
            values[index] = value;
        }
        return values;
    }();
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const char byte : bytes) {
        crc = table[(crc ^ static_cast<std::uint8_t>(byte)) & 0xFFu] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFu;
}

void put16(std::string &out, std::uint32_t value) {
    out += static_cast<char>(value & 0xFF);
    out += static_cast<char>((value >> 8) & 0xFF);
}

void put32(std::string &out, std::uint32_t value) {
    put16(out, value & 0xFFFF);
    put16(out, value >> 16);
}

// Bounded little-endian reads; nullopt outside the archive.
std::optional<std::uint32_t> get(const std::string &bytes, std::int64_t offset, int size) {
    if (offset < 0 || offset + size > static_cast<std::int64_t>(bytes.size())) {
        return std::nullopt;
    }
    std::uint32_t value = 0;
    for (int index = 0; index < size; ++index) {
        value |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(bytes[static_cast<std::size_t>(offset + index)])) << (8 * index);
    }
    return value;
}

constexpr std::uint32_t localSignature = 0x04034B50u;
constexpr std::uint32_t centralSignature = 0x02014B50u;
constexpr std::uint32_t endSignature = 0x06054B50u;

std::string gameKey(GameProfile game) {
    return game == GameProfile::speedyBlupi1     ? "speedy-blupi-1"
           : game == GameProfile::speedyBlupi2   ? "speedy-blupi-2"
           : game == GameProfile::mobileEggbert ? "mobile-eggbert"
                                                 : std::string();
}

// The file a slot has in a game: Mobile Eggbert keeps official worlds only,
// as text files.
std::string slotFileName(GameProfile game, const WorldSlot &slot) {
    if (game == GameProfile::mobileEggbert) {
        return slot.user || !validWorldSlot(slot) ? std::string()
                                                  : portWorldFileName(slot.number);
    }
    return worldSlotFileName(slot);
}

// True for bytes a pack may carry as a world of the game: a complete world
// of a known revision, or for Mobile Eggbert a text world the editor can
// lay out.
bool completeWorld(GameProfile game, const std::string &bytes) {
    if (game == GameProfile::mobileEggbert) {
        return looksLikeTextWorld(bytes) &&
               makeTextWorldImage(TextWorld::parse(bytes)).has_value();
    }
    const auto probe = probeWorld(bytesOf(bytes));
    return probe.descriptor != nullptr &&
           (probe.status == ProbeStatus::sizeMatches || probe.status == ProbeStatus::surplus);
}

std::string sha256Hex(const std::string &bytes) {
    return text::toHex(sha256(bytes));
}

} // namespace

bool validPackMemberName(const std::string &name) {
    if (name.empty() || name.size() > 64 || name.starts_with('.')) {
        return false;
    }
    for (const char c : name) {
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                             (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
        if (!allowed) {
            return false;
        }
    }
    return !name.contains("..");
}

std::string writePackManifest(const Campaign &campaign) {
    Json::Array entries;
    for (const auto &entry : campaign.entries) {
        Json item;
        item["file"] = entry.fileName;
        item["kind"] = entry.slot.user ? "designed" : "official";
        if (entry.slot.user) {
            item["player"] = entry.slot.gamer;
        }
        item["number"] = entry.slot.number;
        item["size"] = static_cast<double>(entry.size);
        item["sha256"] = entry.sha256;
        if (!entry.title.empty()) {
            item["title"] = entry.title;
        }
        entries.push_back(std::move(item));
    }
    Json root;
    root["format"] = "eggbert-campaign";
    root["version"] = packFormatVersion;
    root["name"] = campaign.name;
    root["game"] = gameKey(campaign.game);
    root["worlds"] = std::move(entries);
    return root.write();
}

std::expected<Campaign, std::string> readPackManifest(const std::string &manifest) {
    std::string error;
    const auto root = Json::parse(manifest, &error);
    if (!root.isObject()) {
        return fail(tr("The manifest is not valid JSON (%1).")
                        .arg(error.empty() ? "no object" : error));
    }
    if (root["format"].text() != "eggbert-campaign") {
        return fail(tr("The manifest is not a campaign manifest."));
    }
    if (root["version"].integer(-1) != packFormatVersion) {
        return fail(tr("The manifest has format version %1; this editor reads "
                       "version %2.")
                        .arg(root["version"].shown())
                        .arg(packFormatVersion));
    }
    Campaign campaign;
    campaign.name = text::left(root["name"].text(), 200);
    const auto game = root["game"].text();
    campaign.game = game == gameKey(GameProfile::speedyBlupi1)     ? GameProfile::speedyBlupi1
                    : game == gameKey(GameProfile::speedyBlupi2)   ? GameProfile::speedyBlupi2
                    : game == gameKey(GameProfile::mobileEggbert) ? GameProfile::mobileEggbert
                                                                   : GameProfile::unknown;
    if (campaign.game == GameProfile::unknown) {
        return fail(tr("The manifest does not say which game the campaign is for."));
    }
    const auto &worlds = root["worlds"];
    if (worlds.array().empty()) {
        return fail(tr("The manifest lists no worlds."));
    }
    if (worlds.array().size() >= static_cast<std::size_t>(packMostMembers)) {
        return fail(tr("The manifest lists more worlds than a game can hold."));
    }
    for (const auto &item : worlds.array()) {
        CampaignEntry entry;
        const auto kind = item["kind"].text();
        if (kind != "designed" && kind != "official") {
            return fail(tr("A world in the manifest has no valid kind."));
        }
        entry.slot.user = kind == "designed";
        entry.slot.gamer = entry.slot.user ? item["player"].integer() : 1;
        entry.slot.number = item["number"].integer();
        const auto slotName = slotFileName(campaign.game, entry.slot);
        const auto file = item["file"].text();
        if (slotName.empty()) {
            return fail(tr("%1 is not in a slot the games use.").arg(file));
        }
        if (file != slotName) {
            return fail(tr("%1 is listed under a name that is not its slot's (%2).")
                            .arg(file, slotName));
        }
        entry.fileName = slotName;
        const auto size = item["size"].number(-1);
        const auto hash = item["sha256"].text();
        const bool validHash = hash.size() == 64 &&
                               hash.find_first_not_of("0123456789abcdef") == std::string::npos;
        if (size < 0 || size > static_cast<double>(packLargestMember) ||
            !validHash) {
            return fail(tr("%1 has no valid size or checksum in the manifest.").arg(file));
        }
        entry.size = static_cast<std::uint64_t>(size);
        entry.sha256 = hash;
        entry.title = text::left(item["title"].text(), 100);
        campaign.entries.push_back(std::move(entry));
    }
    return campaign;
}

std::expected<std::string, std::string> writeZip(const std::vector<PackFile> &files) {
    std::string archive;
    std::string central;
    std::set<std::string> names;
    if (files.size() > static_cast<std::size_t>(packMostMembers)) {
        return fail(tr("Too many files for one pack."));
    }
    for (const auto &file : files) {
        if (!validPackMemberName(file.name) || names.contains(text::lower(file.name))) {
            return fail(tr("%1 cannot be a member of a pack.").arg(file.name));
        }
        if (static_cast<std::int64_t>(file.bytes.size()) > packLargestMember) {
            return fail(tr("%1 is too large for a pack.").arg(file.name));
        }
        names.insert(text::lower(file.name));
        const auto &name = file.name;
        const auto crc = crc32(file.bytes);
        const auto size = static_cast<std::uint32_t>(file.bytes.size());
        const auto offset = static_cast<std::uint32_t>(archive.size());
        // Local header. Time and date are fixed (1 January 1980) so the same
        // pack always gives the same bytes.
        put32(archive, localSignature);
        put16(archive, 10); // version needed
        put16(archive, 0);  // flags
        put16(archive, 0);  // method: stored
        put16(archive, 0);  // time
        put16(archive, 0x21); // date
        put32(archive, crc);
        put32(archive, size);
        put32(archive, size);
        put16(archive, static_cast<std::uint32_t>(name.size()));
        put16(archive, 0);
        archive.append(name);
        archive.append(file.bytes);
        put32(central, centralSignature);
        put16(central, 10); // made by
        put16(central, 10); // needed
        put16(central, 0);
        put16(central, 0);
        put16(central, 0);
        put16(central, 0x21);
        put32(central, crc);
        put32(central, size);
        put32(central, size);
        put16(central, static_cast<std::uint32_t>(name.size()));
        put16(central, 0); // extra
        put16(central, 0); // comment
        put16(central, 0); // disk
        put16(central, 0); // internal attributes
        put32(central, 0); // external attributes
        put32(central, offset);
        central.append(name);
    }
    const auto centralOffset = static_cast<std::uint32_t>(archive.size());
    archive.append(central);
    put32(archive, endSignature);
    put16(archive, 0);
    put16(archive, 0);
    put16(archive, static_cast<std::uint32_t>(files.size()));
    put16(archive, static_cast<std::uint32_t>(files.size()));
    put32(archive, static_cast<std::uint32_t>(central.size()));
    put32(archive, centralOffset);
    put16(archive, 0);
    return archive;
}

std::expected<std::vector<PackFile>, std::string> readZip(const std::string &archive) {
    // The end record is the last 22 bytes unless a comment follows it.
    std::int64_t end = -1;
    const auto archiveSize = static_cast<std::int64_t>(archive.size());
    for (std::int64_t offset = archiveSize - 22;
         offset >= 0 && offset >= archiveSize - 22 - 65'535; --offset) {
        if (get(archive, offset, 4) == endSignature) {
            end = offset;
            break;
        }
    }
    if (end < 0) {
        return fail(tr("This is not a ZIP archive (no end record)."));
    }
    const auto disk = *get(archive, end + 4, 2);
    const auto startDisk = *get(archive, end + 6, 2);
    const auto countHere = *get(archive, end + 8, 2);
    const auto count = *get(archive, end + 10, 2);
    const auto centralSize = *get(archive, end + 12, 4);
    const auto centralOffset = *get(archive, end + 16, 4);
    if (disk != 0 || startDisk != 0 || countHere != count) {
        return fail(tr("Split ZIP archives are not supported."));
    }
    if (count == 0xFFFF || centralSize == 0xFFFFFFFFu || centralOffset == 0xFFFFFFFFu) {
        return fail(tr("ZIP64 archives are not supported."));
    }
    if (count > static_cast<std::uint32_t>(packMostMembers)) {
        return fail(tr("The archive has more members than a pack can have."));
    }
    if (static_cast<std::int64_t>(centralOffset) + centralSize > end) {
        return fail(tr("The archive's directory lies outside the archive."));
    }
    std::vector<PackFile> files;
    std::set<std::string> names;
    std::int64_t position = centralOffset;
    for (std::uint32_t index = 0; index < count; ++index) {
        if (get(archive, position, 4) != centralSignature || position + 46 > end) {
            return fail(tr("The archive's directory is damaged."));
        }
        const auto flags = *get(archive, position + 8, 2);
        const auto method = *get(archive, position + 10, 2);
        const auto crc = *get(archive, position + 16, 4);
        const auto packed = *get(archive, position + 20, 4);
        const auto size = *get(archive, position + 24, 4);
        const auto nameLength = *get(archive, position + 28, 2);
        const auto extraLength = *get(archive, position + 30, 2);
        const auto commentLength = *get(archive, position + 32, 2);
        const auto localOffset = *get(archive, position + 42, 4);
        if (position + 46 + nameLength + extraLength + commentLength > end) {
            return fail(tr("The archive's directory is damaged."));
        }
        const auto name = text::fromLatin1(
            std::string_view(archive).substr(static_cast<std::size_t>(position) + 46, nameLength));
        position += 46 + nameLength + extraLength + commentLength;
        if (!validPackMemberName(name)) {
            return fail(tr("The archive contains a member whose name is not allowed "
                                       "in a pack: \"%1\".")
                            .arg(text::left(name, 80)));
        }
        if (names.contains(text::lower(name))) {
            return fail(tr("The archive contains %1 more than once.").arg(name));
        }
        names.insert(text::lower(name));
        if ((flags & 0x0001u) != 0) {
            return fail(tr("%1 is encrypted.").arg(name));
        }
        // Stored, or compressed the way ZIP programs do by default.
        if (method != 0 && method != 8) {
            return fail(tr("%1 is compressed with a method other than Deflate, "
                                       "which is the only one read.")
                            .arg(name));
        }
        if (method == 0 && packed != size) {
            return fail(tr("%1 has a damaged header.").arg(name));
        }
        if (size == 0xFFFFFFFFu || size > static_cast<std::uint32_t>(packLargestMember) ||
            packed == 0xFFFFFFFFu || packed > static_cast<std::uint32_t>(packLargestMember)) {
            return fail(tr("%1 is too large for a pack.").arg(name));
        }
        // The local header must agree and the data must lie before the
        // directory.
        const auto localName = get(archive, localOffset + 26, 2);
        const auto localExtra = get(archive, localOffset + 28, 2);
        if (get(archive, localOffset, 4) != localSignature || !localName || !localExtra ||
            *localName != nameLength ||
            archive.substr(localOffset + 30u, nameLength) != name) {
            return fail(tr("%1 has a damaged header.").arg(name));
        }
        const std::int64_t dataOffset = static_cast<std::int64_t>(localOffset) + 30 + *localName + *localExtra;
        if (dataOffset + packed > centralOffset) {
            return fail(tr("%1 does not lie inside the archive.").arg(name));
        }
        auto bytes = archive.substr(static_cast<std::size_t>(dataOffset), packed);
        if (method == 8) {
            // Never more than the stated size is produced, whatever the data says.
            auto inflated = inflateRaw(bytes, size);
            if (!inflated) {
                return fail(tr("%1 cannot be decompressed. %2")
                                .arg(name, inflated.error()));
            }
            bytes = std::move(*inflated);
        }
        if (crc32(bytes) != crc) {
            return fail(tr("%1 does not match its checksum.").arg(name));
        }
        files.push_back({name, std::move(bytes)});
    }
    return files;
}

std::expected<CampaignPack, std::string> makePack(std::string name, GameProfile game,
                                              std::vector<WorldSlot> places,
                                              std::vector<std::string> worlds) {
    if (places.size() != worlds.size() || places.empty()) {
        return fail(tr("A pack needs at least one world."));
    }
    std::vector<PackFile> files;
    Campaign campaign;
    campaign.name = name;
    campaign.game = game;
    for (std::size_t index = 0; index < places.size(); ++index) {
        CampaignEntry entry;
        entry.slot = places[index];
        entry.fileName = slotFileName(game, entry.slot);
        entry.size = static_cast<std::uint64_t>(worlds[index].size());
        entry.sha256 = sha256Hex(worlds[index]);
        const auto span = bytesOf(worlds[index]);
        const auto probe = probeWorld(span);
        if (probe.descriptor != nullptr && probe.descriptor->minor >= 3) {
            if (const auto header = WorldView(span, probe).header()) {
                entry.title = text::fromLatin1(stringOf(header->nameText()));
            }
        }
        files.push_back({entry.fileName, worlds[index]});
        campaign.entries.push_back(std::move(entry));
    }
    files.insert(files.begin(), {packManifestName, writePackManifest(campaign)});
    // Through the same checks a pack from elsewhere gets.
    return assemblePack(files);
}

std::expected<CampaignPack, std::string> assemblePack(const std::vector<PackFile> &files) {
    const PackFile *manifest = nullptr;
    std::map<std::string, const PackFile *> byName;
    for (const auto &file : files) {
        if (!validPackMemberName(file.name)) {
            return fail(tr("\"%1\" is not a name a pack may contain.")
                            .arg(text::left(file.name, 80)));
        }
        if (static_cast<std::int64_t>(file.bytes.size()) > packLargestMember) {
            return fail(tr("%1 is too large for a pack.").arg(file.name));
        }
        if (file.name == packManifestName) {
            manifest = &file;
        } else if (byName.contains(text::lower(file.name))) {
            return fail(tr("The pack contains %1 more than once.").arg(file.name));
        } else {
            byName.emplace(text::lower(file.name), &file);
        }
    }
    if (manifest == nullptr) {
        return fail(tr("The pack has no manifest (%1).")
                        .arg(packManifestName));
    }
    auto campaign = readPackManifest(manifest->bytes);
    if (!campaign) {
        return std::unexpected(campaign.error());
    }
    CampaignPack pack;
    std::set<std::string> used;
    for (const auto &entry : campaign->entries) {
        const auto name = entry.fileName;
        if (used.contains(name)) {
            return fail(tr("The manifest lists %1 more than once.").arg(name));
        }
        used.insert(name);
        const auto found = byName.find(text::lower(name));
        if (found == byName.end() || found->second->name != name) {
            return fail(tr("%1 is listed in the manifest but not in the pack.").arg(name));
        }
        const auto &bytes = found->second->bytes;
        if (static_cast<std::uint64_t>(bytes.size()) != entry.size ||
            sha256Hex(bytes) != entry.sha256) {
            return fail(tr("%1 is not the file the manifest describes (size or "
                                       "checksum differs).")
                            .arg(name));
        }
        if (!completeWorld(campaign->game, bytes)) {
            return fail(campaign->game == GameProfile::mobileEggbert
                            ? tr("%1 is not a Mobile Eggbert world the editor can read.")
                                  .arg(name)
                            : tr("%1 is not a complete world of a known revision.")
                                  .arg(name));
        }
        pack.worlds.push_back({name, bytes});
    }
    if (used.size() != byName.size()) {
        for (const auto &[key, file] : byName) {
            if (!used.contains(file->name)) {
                return fail(tr("The pack contains %1, which the manifest does not list.")
                                .arg(file->name));
            }
        }
    }
    pack.campaign = std::move(*campaign);
    return pack;
}

std::expected<void, std::string> writePack(const CampaignPack &pack, const std::string &path, bool zip) {
    std::vector<PackFile> members;
    members.push_back({packManifestName, writePackManifest(pack.campaign)});
    members.insert(members.end(), pack.worlds.begin(), pack.worlds.end());
    if (zip) {
        const auto archive = writeZip(members);
        if (!archive) {
            return std::unexpected(archive.error());
        }
        if (files::exists(path) || !files::write(path, *archive)) {
            return fail(tr("%1 exists already or cannot be written.").arg(path));
        }
        return {};
    }
    // A new directory only: an existing one may hold something else.
    const auto destination = files::absolute(path);
    if (files::exists(destination) || !files::createDirectories(files::parent(destination))) {
        return fail(tr("%1 exists already or cannot be created.").arg(path));
    }
    TemporaryDirectory stage(files::parent(destination) + "/.eggbert-pack-");
    if (!stage.isValid()) {
        return fail(tr("%1 exists already or cannot be created.").arg(path));
    }
    for (const auto &file : members) {
        if (!validPackMemberName(file.name) ||
            !files::write(stage.filePath(file.name), file.bytes)) {
            return fail(tr("%1 could not be written.").arg(file.name));
        }
    }
    if (const auto verified = readPack(stage.path()); !verified) {
        return fail(verified.error());
    }
    if (!files::rename(stage.path(), destination)) {
        return fail(tr("%1 exists already or cannot be created.").arg(path));
    }
    stage.keep();
    return {};
}

std::expected<CampaignPack, std::string> readPack(const std::string &path) {
    std::vector<PackFile> members;
    if (files::isDirectory(path)) {
        const auto names = files::list(path, files::Kind::files, true);
        if (names.size() > static_cast<std::size_t>(packMostMembers)) {
            return fail(tr("%1 holds more files than a pack can have.").arg(path));
        }
        for (const auto &name : names) {
            const auto member = files::join(path, name);
            auto bytes = files::isLink(member) ? std::nullopt
                                               : files::read(member, packLargestMember);
            if (!bytes) {
                return fail(tr("%1 cannot be part of a pack (a link, too large or "
                               "unreadable).")
                                .arg(name));
            }
            members.push_back({name, std::move(*bytes)});
        }
    } else {
        const auto archive =
            files::read(path, packLargestMember * static_cast<std::int64_t>(packMostMembers));
        if (!archive) {
            return fail(tr("%1 cannot be read.").arg(path));
        }
        auto read = readZip(*archive);
        if (!read) {
            return std::unexpected(read.error());
        }
        members = std::move(*read);
    }
    return assemblePack(members);
}

} // namespace eggbert
