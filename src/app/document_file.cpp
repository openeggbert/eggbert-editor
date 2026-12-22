// SPDX-License-Identifier: GPL-3.0-only
#include "app/document_file.hpp"

#include <algorithm>

#include "app/core_texts.hpp"
#include "base/files.hpp"
#include "base/translation.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text) {
    return translate("eggbert::DocumentFile", text);
}

struct ReadOutcome {
    DiskState state = DiskState::unreadable;
    std::string bytes;
    std::string detail;
    bool tooLarge = false; // then `bytes` is empty
};

ReadOutcome readFile(const std::string &path) {
    ReadOutcome outcome;
    if (!files::exists(path)) {
        outcome.state = DiskState::missing;
        return outcome;
    }
    if (files::size(path) > DocumentFile::maximumBytes) {
        outcome.tooLarge = true;
        outcome.state = DiskState::modified;
        return outcome;
    }
    if (auto bytes = files::read(path, DocumentFile::maximumBytes, &outcome.detail)) {
        outcome.bytes = std::move(*bytes);
        outcome.state = DiskState::modified; // refined by the caller's comparison
    }
    return outcome;
}

} // namespace

std::vector<std::byte> toByteVector(std::string_view bytes) {
    const auto view = bytesOf(bytes);
    return {view.begin(), view.end()};
}

DocumentFile::DocumentFile(std::string path, std::vector<std::byte> bytes)
    : path_(std::move(path)), document_(std::move(bytes)) {}

std::expected<std::unique_ptr<DocumentFile>, LoadFailure> DocumentFile::load(const std::string &path) {
    auto outcome = readFile(path);
    if (outcome.state == DiskState::missing) {
        return std::unexpected(LoadFailure{LoadError::cannotOpen, tr("The file does not exist.")});
    }
    if (outcome.state == DiskState::unreadable) {
        return std::unexpected(LoadFailure{LoadError::cannotOpen, outcome.detail});
    }
    if (outcome.tooLarge) {
        return std::unexpected(LoadFailure{
            LoadError::tooLarge, tr("The file is larger than %1 bytes.").arg(maximumBytes)});
    }
    if (looksLikeTextWorld(outcome.bytes)) {
        auto world = TextWorld::parse(outcome.bytes);
        auto image = makeTextWorldImage(world);
        if (!image) {
            return std::unexpected(LoadFailure{
                LoadError::textWorldShape,
                tr("This Mobile Eggbert world can only be edited as text: %1")
                    .arg(coreText(image.error()))});
        }
        std::unique_ptr<DocumentFile> file(
            new DocumentFile(files::absolute(path), image->bytes));
        file->text_ = std::move(world);
        file->image_ = std::move(*image);
        file->diskText_ = outcome.bytes;
        return file;
    }
    return std::unique_ptr<DocumentFile>(
        new DocumentFile(files::absolute(path), toByteVector(outcome.bytes)));
}

DiskState DocumentFile::diskState() const {
    const auto outcome = readFile(path_);
    if (outcome.state != DiskState::modified) {
        return outcome.state;
    }
    if (text_) {
        return outcome.bytes == diskText_ ? DiskState::unchanged : DiskState::modified;
    }
    return std::ranges::equal(bytesOf(outcome.bytes), document_.savedBytes()) ? DiskState::unchanged
                                                            : DiskState::modified;
}

SaveResult DocumentFile::save(const SaveHooks &hooks) {
    const auto state = diskState();
    if (state != DiskState::unchanged) {
        SaveResult result;
        result.error = SaveError::conflict;
        result.diskState = state;
        result.detail = state == DiskState::missing
                            ? tr("The file no longer exists on disk.")
                            : state == DiskState::modified
                                  ? tr("The file was changed on disk by something else.")
                                  : tr("The file on disk cannot be read to check for changes.");
        return result;
    }
    return write(path_, hooks);
}

SaveResult DocumentFile::saveAs(const std::string &newPath, bool overwriteExisting,
                                const SaveHooks &hooks) {
    if (files::resolved(newPath) == files::resolved(path_)) {
        return save(hooks);
    }
    if (files::exists(newPath) && !overwriteExisting) {
        SaveResult result;
        result.error = SaveError::destinationExists;
        result.detail = tr("The destination already exists.");
        return result;
    }
    auto result = write(newPath, hooks);
    if (result.ok()) {
        path_ = files::absolute(newPath);
    }
    return result;
}

std::string DocumentFile::savedContent() const {
    return text_ ? diskText_ : stringOf(document_.savedBytes());
}

std::expected<std::string, std::string> DocumentFile::currentContent() const {
    if (!text_) {
        return stringOf(document_.currentBytes());
    }
    auto text = *text_;
    auto image = image_;
    if (const auto stored = storeTextWorldImage(text, image, document_.currentBytes()); !stored) {
        return std::unexpected(coreText(stored.error()));
    }
    return text.write();
}

std::expected<std::vector<std::byte>, std::string>
DocumentFile::documentBytesOf(const std::string &content) const {
    if (!text_) {
        return toByteVector(content);
    }
    if (!looksLikeTextWorld(content)) {
        return std::unexpected(tr("It is not a Mobile Eggbert text world."));
    }
    auto image = makeTextWorldImage(TextWorld::parse(content));
    if (!image) {
        return std::unexpected(coreText(image.error()));
    }
    return std::move(image->bytes);
}

SaveResult DocumentFile::write(const std::string &destination, const SaveHooks &hooks) {
    SaveResult result;
    const auto content = currentContent();
    if (!content) {
        result.error = SaveError::notStorable;
        result.detail = content.error();
        return result;
    }
    const auto &bytes = *content;

    AtomicFile file(destination);
    if (!file.open()) {
        result.error = SaveError::openFailed;
        result.detail = file.error();
        return result;
    }
    if (!file.write(bytes)) {
        result.error = SaveError::writeFailed;
        result.detail = file.error();
        return result;
    }
    if (hooks.beforeCommit && !hooks.beforeCommit()) {
        result.error = SaveError::abortedBeforeCommit;
        result.detail = tr("The save was abandoned before replacing the file.");
        return result;
    }
    if (!file.commit()) {
        result.error = SaveError::commitFailed;
        result.detail = file.error();
        return result;
    }
    if (text_) {
        diskText_ = bytes;
    }
    document_.markSaved();
    return result;
}

} // namespace eggbert
