// SPDX-License-Identifier: GPL-3.0-only
#include "app/document_file.hpp"

#include "base/files.hpp"

#include "check.hpp"
#include "fixture.hpp"

#include <algorithm>

using namespace eggbert;
using namespace eggbert::test;

namespace {

std::string raw(const Bytes &bytes) {
    return stringOf(bytes);
}

void writeRaw(const std::string &path, const std::string &bytes) {
    CHECK(files::write(path, bytes));
}

std::string readRaw(const std::string &path) {
    return files::read(path).value_or(std::string());
}

// The files in a directory whose names begin like this.
int filesBeside(const TemporaryDirectory &dir, const std::string &name) {
    const auto names = files::list(dir.path(), files::Kind::files, true);
    return static_cast<int>(std::ranges::count_if(
        names, [&](const std::string &each) { return each.starts_with(name); }));
}

// Positions where two byte arrays of equal size differ.
std::vector<std::size_t> diffPositions(const std::string &left, const std::string &right) {
    std::vector<std::size_t> positions;
    CHECK_EQ(left.size(), right.size());
    for (std::size_t index = 0; index < std::min(left.size(), right.size()); ++index) {
        if (left[index] != right[index]) {
            positions.push_back(index);
        }
    }
    return positions;
}

bool setCell(DocumentFile &file, std::size_t x, std::size_t y, std::int16_t value) {
    EditBuilder builder(file.document());
    builder.setCell(SectionKind::foreground, x, y, value);
    return file.document().apply(builder.build("Set cell")).has_value();
}

void checkLoad(const TemporaryDirectory &dir) {
    const auto missing = DocumentFile::load(dir.filePath("missing.blp"));
    CHECK(!missing.has_value());
    CHECK(missing.error().error == LoadError::cannotOpen);
    const auto directory = DocumentFile::load(dir.path());
    CHECK(!directory.has_value());

    // Any bytes load; unknown content is simply not writable.
    writeRaw(dir.filePath("empty.blp"), {});
    const auto empty = DocumentFile::load(dir.filePath("empty.blp"));
    CHECK(empty.has_value());
    CHECK(empty.value()->document().writeAccess() == WriteAccess::unknownLayout);
    CHECK(empty.value()->diskState() == DiskState::unchanged);
}

void checkUntouchedRoundTrip(const TemporaryDirectory &dir) {
    for (const auto &layout : fxRevisions) {
        const auto input = raw(patternedWorld(layout, 17));
        const auto path = dir.filePath(Phrase("untouched-%1.blp").arg(layout.minor));
        writeRaw(path, input);
        auto loaded = DocumentFile::load(path);
        CHECK(loaded.has_value());
        auto &file = *loaded.value();
        CHECK(stringOf(file.document().originalBytes()) == input);
        CHECK(file.diskState() == DiskState::unchanged);

        // Save in place and Save As both produce identical bytes, also for
        // the read-only revisions 1.0 and 1.1.
        CHECK(file.save().ok());
        CHECK(readRaw(path) == input);
        const auto copy = dir.filePath(Phrase("copy-%1.blp").arg(layout.minor));
        CHECK(file.saveAs(copy, false).ok());
        CHECK(readRaw(copy) == input);
        CHECK(readRaw(path) == input);
        CHECK_EQ(file.path(), copy);
        CHECK(!file.document().isModified());
    }
}

void checkEditSaveReopen(const TemporaryDirectory &dir) {
    const auto input = raw(patternedWorld(fxRevision13, 5));
    const auto path = dir.filePath("edit.blp");
    writeRaw(path, input);
    auto loaded = DocumentFile::load(path);
    auto &file = *loaded.value();

    CHECK(setCell(file, 3, 70, 4321));
    CHECK(file.document().isModified());
    CHECK(readRaw(path) == input); // nothing written yet
    CHECK(file.save().ok());
    CHECK(!file.document().isModified());

    const auto saved = readRaw(path);
    const auto positions = diffPositions(saved, input);
    CHECK(!positions.empty());
    CHECK(std::ranges::all_of(positions, [](std::size_t position) {
        return position >= 1608 && position < 1610; // 868 + 200*3 + 2*70
    }));

    // Reopen: the edit is there, the document is clean and writable.
    auto reopened = DocumentFile::load(path);
    CHECK_EQ(*reopened.value()->document().view().foreground()->cell(3, 70), std::int16_t{4321});
    CHECK(stringOf(reopened.value()->document().currentBytes()) == saved);

    // Repeated save without changes rewrites the same bytes.
    CHECK(file.save().ok());
    CHECK(file.save().ok());
    CHECK(readRaw(path) == saved);

    // Undo across the clean index, save again: back to the input bytes.
    CHECK(file.document().undo());
    CHECK(file.document().isModified());
    CHECK(file.save().ok());
    CHECK(readRaw(path) == input);
    CHECK(!file.document().isModified());
    CHECK(file.document().redo());
    CHECK(file.document().isModified());
    CHECK(file.save().ok());
    CHECK(readRaw(path) == saved);

    // No temporary files are left next to the document.
    CHECK_EQ(filesBeside(dir, "edit.blp"), 1);
}

void checkConflicts(const TemporaryDirectory &dir) {
    const auto input = raw(patternedWorld(fxRevision12));
    const auto path = dir.filePath("conflict.blp");

    // Externally modified content of the same size.
    {
        writeRaw(path, input);
        auto loaded = DocumentFile::load(path);
        auto &file = *loaded.value();
        CHECK(setCell(file, 1, 1, 9));
        auto external = input;
        external[30'000] = static_cast<char>(external[30'000] ^ 0x55);
        writeRaw(path, external);
        CHECK(file.diskState() == DiskState::modified);
        const auto result = file.save();
        CHECK(result.error == SaveError::conflict);
        CHECK(result.diskState == DiskState::modified);
        CHECK(!result.detail.empty());
        CHECK(readRaw(path) == external); // the foreign bytes are untouched
        CHECK(file.document().isModified());
        // Save As elsewhere remains possible and does not touch the conflict.
        const auto other = dir.filePath("conflict-resolved.blp");
        CHECK(file.saveAs(other, false).ok());
        CHECK(readRaw(path) == external);
        CHECK(!file.document().isModified());
        CHECK_EQ(*DocumentFile::load(other).value()->document().view().foreground()->cell(1, 1),
                 std::int16_t{9});
    }
    // Externally truncated and externally extended.
    for (const int delta : {-1, 1}) {
        writeRaw(path, input);
        auto loaded = DocumentFile::load(path);
        auto &file = *loaded.value();
        CHECK(setCell(file, 2, 2, 8));
        auto external = input;
        if (delta < 0) {
            external.pop_back();
        } else {
            external.push_back('x');
        }
        writeRaw(path, external);
        CHECK(file.save().error == SaveError::conflict);
        CHECK(readRaw(path) == external);
        CHECK(file.document().isModified());
    }
    // Externally deleted.
    {
        writeRaw(path, input);
        auto loaded = DocumentFile::load(path);
        auto &file = *loaded.value();
        CHECK(setCell(file, 3, 3, 7));
        CHECK(files::remove(path));
        CHECK(file.diskState() == DiskState::missing);
        const auto result = file.save();
        CHECK(result.error == SaveError::conflict);
        CHECK(result.diskState == DiskState::missing);
        CHECK(!files::exists(path)); // not silently recreated
        CHECK(file.document().isModified());
    }
    // Replaced by a directory: unreadable, still a conflict.
    {
        writeRaw(path, input);
        auto loaded = DocumentFile::load(path);
        auto &file = *loaded.value();
        CHECK(setCell(file, 4, 4, 6));
        CHECK(files::remove(path));
        CHECK(files::createDirectories(path));
        CHECK(file.save().error == SaveError::conflict);
        CHECK(file.document().isModified());
        CHECK(files::removeTree(path));
    }
}

void checkFailures(const TemporaryDirectory &dir) {
    const auto input = raw(patternedWorld(fxRevision13));
    const auto path = dir.filePath("failure.blp");
    writeRaw(path, input);
    auto loaded = DocumentFile::load(path);
    auto &file = *loaded.value();
    CHECK(setCell(file, 9, 9, 99));
    const auto edited = stringOf(file.document().currentBytes());

    // Injected failure after the temporary file is complete and before the
    // atomic replacement.
    bool hookRan = false;
    SaveHooks failing;
    failing.beforeCommit = [&] {
        hookRan = true;
        CHECK(readRaw(path) == input); // destination still intact at this point
        return false;
    };
    const auto aborted = file.save(failing);
    CHECK(hookRan);
    CHECK(aborted.error == SaveError::abortedBeforeCommit);
    CHECK(readRaw(path) == input);
    CHECK(file.document().isModified());
    CHECK(stringOf(file.document().currentBytes()) == edited);
    CHECK_EQ(filesBeside(dir, "failure.blp"), 1);

    // Save As with the same injected failure creates nothing.
    const auto other = dir.filePath("failure-copy.blp");
    CHECK(file.saveAs(other, false, failing).error == SaveError::abortedBeforeCommit);
    CHECK(!files::exists(other));
    CHECK_EQ(file.path(), path);

    // Unwritable destinations: the parent is a regular file, or missing.
    // (Permission bits are not used because tests may run as root.)
    const auto underFile = path + "/child.blp";
    const auto openFailure = file.saveAs(underFile, false);
    CHECK(openFailure.error == SaveError::openFailed);
    CHECK(!openFailure.detail.empty());
    CHECK(file.saveAs(dir.filePath("no-such-dir/x.blp"), false).error == SaveError::openFailed);
    CHECK(readRaw(path) == input);
    CHECK(file.document().isModified());
    CHECK_EQ(file.path(), path);

    // Save As onto another existing file needs consent.
    const auto existing = dir.filePath("existing.blp");
    writeRaw(existing, "keep me");
    CHECK(file.saveAs(existing, false).error == SaveError::destinationExists);
    CHECK(readRaw(existing) == std::string("keep me"));
    CHECK(file.document().isModified());
    CHECK(file.saveAs(existing, true).ok());
    CHECK(readRaw(existing) == edited);
    CHECK(readRaw(path) == input); // the old path keeps its bytes
    CHECK_EQ(file.path(), existing);
    CHECK(!file.document().isModified());

    // A successful hook lets the save through.
    CHECK(setCell(file, 9, 9, 100));
    SaveHooks passing;
    passing.beforeCommit = [] { return true; };
    CHECK(file.save(passing).ok());
    CHECK(readRaw(existing) == stringOf(file.document().currentBytes()));

    // Save As onto the document's own path is an ordinary, conflict-checked save.
    CHECK(setCell(file, 9, 9, 101));
    writeRaw(existing, "changed elsewhere");
    CHECK(file.saveAs(existing, true).error == SaveError::conflict);
    CHECK(readRaw(existing) == std::string("changed elsewhere"));
}

} // namespace

int main() {
    const TemporaryDirectory dir;
    CHECK(dir.isValid());
    checkLoad(dir);
    checkUntouchedRoundTrip(dir);
    checkEditSaveReopen(dir);
    checkConflicts(dir);
    checkFailures(dir);
    return test::finish("document_file");
}
