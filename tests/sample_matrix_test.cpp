// SPDX-License-Identifier: GPL-3.0-only
//
// Opt-in compatibility check against real world files that live outside the
// repository. Set EGGBERT_SAMPLE_DIRS to one or more directories separated
// by ':' (each entry may be prefixed with "sb1=" or "sb2=" to state the
// game). Without it the test is skipped. Nothing is ever written into the
// sample directories: every file is copied to a temporary directory first.

#include "app/document_file.hpp"
#include "app/png_export.hpp"
#include "world/doctor.hpp"

#include "base/files.hpp"
#include "base/hash.hpp"

#include "check.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <functional>

using namespace eggbert;

namespace {

std::string readAll(const std::string &path) {
    return files::read(path).value_or(std::string());
}

struct Totals {
    int files = 0;
    int editable = 0;
    int readOnly = 0;
    int notWorlds = 0;
};

void checkFile(const std::string &samplePath, GameProfile profile, const TemporaryDirectory &scratch,
               Totals &totals) {
    const auto original = readAll(samplePath);
    const auto name = files::name(samplePath);
    const auto digest =
        text::left(text::toHex(sha256(original)), 16);
    const auto workPath = scratch.filePath(Phrase("%1-%2").arg(totals.files).arg(name));
    {
        CHECK(files::write(workPath, original));
    }
    ++totals.files;

    auto loaded = DocumentFile::load(workPath);
    CHECK(loaded.has_value());
    if (!loaded) {
        return;
    }
    auto &file = *loaded.value();
    const auto &probe = file.document().probe();
    const std::string revision = probe.headerMajor
                              ? std::string(Phrase("%1.%2").arg(*probe.headerMajor).arg(*probe.headerMinor))
                              : "-";

    // Whatever the file is: an untouched Save As is byte-identical.
    const auto copyPath = workPath + ".copy";
    CHECK(file.saveAs(copyPath, false).ok());
    CHECK(readAll(copyPath) == original);
    // Inspection paths must cope with any content.
    const auto report = runDoctor(file.document().view(), profile);
    PngExportOptions options;
    options.pixelsPerCell = 2;
    CHECK(!renderWorldForExport(file.document().view(), options).empty());

    std::string outcome;
    if (probe.descriptor == nullptr) {
        ++totals.notWorlds;
        outcome = "not a world";
    } else if (!file.document().isWritable()) {
        ++totals.readOnly;
        outcome = "read-only";
        EditBuilder builder(file.document());
        builder.setCell(SectionKind::foreground, 1, 1, 7);
        if (builder.hasChanges()) {
            CHECK(!file.document().apply(builder.build("edit")).has_value());
        }
    } else {
        ++totals.editable;
        outcome = "edit/save/reopen ok";
        // Edit one cell, save, reopen: exactly its two bytes differ.
        const std::size_t x = 97;
        const std::size_t y = 3;
        const auto offset = static_cast<std::size_t>(868 + 2 * (100 * x + y));
        const auto old = *file.document().view().foreground()->cell(x, y);
        const auto replacement = static_cast<std::int16_t>(old == 1 ? 2 : 1);
        EditBuilder builder(file.document());
        builder.setCell(SectionKind::foreground, x, y, replacement);
        CHECK(file.document().apply(builder.build("Sample edit")).has_value());
        CHECK(file.save().ok());
        const auto edited = readAll(copyPath);
        CHECK_EQ(edited.size(), original.size());
        for (std::size_t index = 0; index < std::min(edited.size(), original.size()); ++index) {
            if (index != offset && index != offset + 1 && edited[index] != original[index]) {
                CHECK(false); // an unrelated byte changed
                outcome = Phrase("UNRELATED BYTE CHANGED at %1").arg(index);
                break;
            }
        }
        auto reopened = DocumentFile::load(copyPath);
        CHECK(reopened.has_value());
        if (reopened) {
            CHECK_EQ(*reopened.value()->document().view().foreground()->cell(x, y), replacement);
        }
        // Undo and save again: the original bytes are back.
        CHECK(file.document().undo());
        CHECK(file.save().ok());
        CHECK(readAll(copyPath) == original);
    }
    std::printf("%-28s %7lld  %s  rev %-5s %-22s doctor: %zu error(s), %zu warning(s)\n",
                name.c_str(), static_cast<long long>(original.size()),
                digest.c_str(), revision.c_str(),
                outcome.c_str(), report.count(Severity::error),
                report.count(Severity::warning));
}

} // namespace

int main() {
    const auto *given = std::getenv("EGGBERT_SAMPLE_DIRS");
    const std::string setting = given == nullptr ? "" : given;
    if (setting.empty()) {
        std::printf("SKIPPED: EGGBERT_SAMPLE_DIRS is not set. Point it at directories of world "
                    "files kept outside the repository to run this check.\n");
        return 77;
    }
    const TemporaryDirectory scratch;
    CHECK(scratch.isValid());
    Totals totals;
    for (auto entry : text::split(setting, ':', true)) {
        auto profile = GameProfile::unknown;
        if (entry.starts_with("sb1=")) {
            profile = GameProfile::speedyBlupi1;
            entry = entry.substr(4);
        } else if (entry.starts_with("sb2=")) {
            profile = GameProfile::speedyBlupi2;
            entry = entry.substr(4);
        }
        if (!files::isDirectory(entry)) {
            std::printf("SKIPPED directory (not found): %s\n", entry.c_str());
            continue;
        }
        std::printf("== %s (profile: %s)\n", entry.c_str(),
                    profile == GameProfile::speedyBlupi1   ? "Speedy Blupi 1"
                    : profile == GameProfile::speedyBlupi2 ? "Speedy Blupi 2"
                                                           : "not stated");
        StringList paths;
        const std::function<void(const std::string &)> look = [&](const std::string &directory) {
            for (const auto &name : files::list(directory, files::Kind::files, true)) {
                const auto extension = text::lower(files::extension(name));
                if (extension == "blp" || extension == "xch") {
                    paths << files::join(directory, name);
                }
            }
            for (const auto &name : files::list(directory, files::Kind::directories, true)) {
                look(files::join(directory, name));
            }
        };
        look(entry);
        std::ranges::sort(paths);
        for (const auto &path : paths) {
            checkFile(path, profile, scratch, totals);
        }
    }
    std::printf("%d file(s): %d editable and round-tripped, %d read-only, %d not worlds\n",
                totals.files, totals.editable, totals.readOnly, totals.notWorlds);
    if (totals.files == 0) {
        std::printf("SKIPPED: no .blp or .xch files found.\n");
        return 77;
    }
    return test::finish("sample_matrix");
}
