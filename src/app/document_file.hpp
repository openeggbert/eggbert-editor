// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "world/text_world_image.hpp"
#include "world/world_document.hpp"

namespace eggbert {

enum class LoadError {
    cannotOpen,
    tooLarge,
    readFailed,
    // A Mobile Eggbert text world whose shape or numbers the editor's
    // layout cannot hold; it can still be edited as text.
    textWorldShape,
};

struct LoadFailure {
    LoadError error{};
    std::string detail;
};

enum class DiskState {
    // The file holds exactly the bytes last loaded or saved.
    unchanged,
    // The file exists but its bytes differ.
    modified,
    // The file no longer exists.
    missing,
    // The file exists but cannot be read.
    unreadable,
};

enum class SaveError {
    none,
    // The destination changed, disappeared or became unreadable since the
    // document last read or wrote it. Nothing was written.
    conflict,
    // Save As onto another existing file without overwrite consent.
    destinationExists,
    openFailed,
    writeFailed,
    // A Mobile Eggbert text world was given something its text has no place
    // for (a title, different second to fourth starts). Nothing was written.
    notStorable,
    // A test hook asked for a failure just before the atomic replacement.
    abortedBeforeCommit,
    commitFailed,
};

struct SaveResult {
    SaveError error = SaveError::none;
    DiskState diskState = DiskState::unchanged;
    std::string detail;

    [[nodiscard]] bool ok() const { return error == SaveError::none; }
};

struct SaveHooks {
    // Called after all bytes are in the temporary file and before it replaces
    // the destination. Returning false abandons the save.
    std::function<bool()> beforeCommit;
};

// A world document bound to a file path. Writing always goes through an
// atomic replacement in the destination directory; a failed save leaves the
// destination and the document's modified state untouched.
class DocumentFile {
public:
    // Largest input accepted; a world is about 50 KiB.
    static constexpr std::int64_t maximumBytes = 64 * 1024 * 1024;

    // A `.blp` world is taken as its bytes. A Mobile Eggbert text world is
    // laid out as a world image (see world/text_world_image.hpp); saving
    // writes the changed values back into its text and nothing else.
    [[nodiscard]] static std::expected<std::unique_ptr<DocumentFile>, LoadFailure>
    load(const std::string &path);
    // True for a Mobile Eggbert text world.
    [[nodiscard]] bool isTextWorld() const { return text_.has_value(); }
    // True for a text world whose lines end in CR LF (kept as they are).
    [[nodiscard]] bool hasWindowsLineEnds() const {
        return text_.has_value() && text_->hasCarriageReturns();
    }

    [[nodiscard]] WorldDocument &document() { return document_; }
    [[nodiscard]] const WorldDocument &document() const { return document_; }
    [[nodiscard]] const std::string &path() const { return path_; }

    // The file's bytes as last read or written (a text world: its text).
    [[nodiscard]] std::string savedContent() const;
    // The bytes Save would write now, or why a text world cannot be written.
    [[nodiscard]] std::expected<std::string, std::string> currentContent() const;
    // The document bytes that stand for `content`, an earlier copy of this
    // file's contents (an autosave or a snapshot): the bytes themselves, or
    // for a text world the image of that text.
    [[nodiscard]] std::expected<std::vector<std::byte>, std::string>
    documentBytesOf(const std::string &content) const;

    // Compares the file at path() with the last saved bytes. Never writes.
    [[nodiscard]] DiskState diskState() const;

    // Writes the current bytes to path() unless the file changed externally.
    SaveResult save(const SaveHooks &hooks = {});
    // Writes the current bytes to another path and adopts it on success.
    // Saving onto path() itself behaves like save().
    SaveResult saveAs(const std::string &newPath, bool overwriteExisting,
                      const SaveHooks &hooks = {});

private:
    DocumentFile(std::string path, std::vector<std::byte> bytes);
    SaveResult write(const std::string &destination, const SaveHooks &hooks);

    std::string path_;
    WorldDocument document_;
    // Text worlds only: the original text, and where each
    // object slot is stored in it.
    std::optional<TextWorld> text_;
    TextWorldImage image_;
    std::string diskText_;
};

[[nodiscard]] std::vector<std::byte> toByteVector(std::string_view bytes);

} // namespace eggbert
