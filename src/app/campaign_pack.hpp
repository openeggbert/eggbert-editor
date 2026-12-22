// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <vector>

#include "world/campaign.hpp"

namespace eggbert {

// A campaign pack: a manifest and the world files it lists, as a directory
// or as one ZIP file. Everything read from a pack is validated before any
// of it is used; nothing in a pack can name a place outside the pack.

inline constexpr int packFormatVersion = 1;
inline constexpr char packManifestName[] = "eggbert-campaign.json";
inline constexpr std::int64_t packLargestMember = 1024 * 1024; // a world is about 50 KiB
inline constexpr int packMostMembers = 1200;             // 999 official + 160 designed + manifest

struct PackFile {
    std::string name;
    std::string bytes;

    friend bool operator==(const PackFile &, const PackFile &) = default;
};

struct CampaignPack {
    Campaign campaign;
    // The world files in manifest order.
    std::vector<PackFile> worlds;
};

// True for a name a pack may contain: plain ASCII letters, digits, dot,
// hyphen and underscore, not starting with a dot, at most 64 characters.
[[nodiscard]] bool validPackMemberName(const std::string &name);

// The manifest text for a campaign (stable: the same campaign gives the
// same bytes), and back.
[[nodiscard]] std::string writePackManifest(const Campaign &campaign);
[[nodiscard]] std::expected<Campaign, std::string> readPackManifest(const std::string &manifest);

// Writes a ZIP archive without compression (method "stored"), with CRC-32.
[[nodiscard]] std::expected<std::string, std::string> writeZip(const std::vector<PackFile> &files);
// Reads members that are stored or compressed with Deflate (what ZIP
// programs do by default); a member never yields more than its stated
// size. Refuses other methods, encrypted, split or ZIP64 archives, names
// that are not valid member names, duplicates, wrong checksums, and
// anything that does not lie inside the archive.
[[nodiscard]] std::expected<std::vector<PackFile>, std::string> readZip(const std::string &archive);

// Builds the pack of a campaign from its world files (`worlds[i]` belongs
// to `campaign.entries[i]`): sizes, checksums and file names are filled in
// from the bytes and the places.
[[nodiscard]] std::expected<CampaignPack, std::string> makePack(std::string name, GameProfile game,
                                                            std::vector<WorldSlot> places,
                                                            std::vector<std::string> worlds);
// Checks that the files are exactly what the manifest lists (names, sizes,
// checksums), that every entry is in a valid slot under its slot's file
// name, and that every world is a complete world of a known revision.
[[nodiscard]] std::expected<CampaignPack, std::string> assemblePack(const std::vector<PackFile> &files);

// A pack on disk: a `.zip` file, or a directory.
[[nodiscard]] std::expected<void, std::string> writePack(const CampaignPack &pack, const std::string &path,
                                                     bool zip);
[[nodiscard]] std::expected<CampaignPack, std::string> readPack(const std::string &path);

} // namespace eggbert
