// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include <optional>
#include <vector>

#include "CNAUI/scene/text/Font.hpp"

#include "base/signal.hpp"
#include "base/text.hpp"
#include "ui/painted.hpp"
#include "world/world_document.hpp"

namespace eggbert {

// Read-only, virtualized hex dump of one document: only visible rows are
// painted. It has no editing path at all.
class HexView final : public ui::Painted {
public:
    enum class Source { current, original, saved };

    HexView();

    void setDocument(const WorldDocument *document);
    [[nodiscard]] Source source() const { return source_; }
    void setSource(Source source);
    [[nodiscard]] int bytesPerRow() const { return bytesPerRow_; }
    void setBytesPerRow(int count);
    void setBookmarks(std::vector<std::size_t> offsets);

    // The bytes shown.
    [[nodiscard]] std::span<const std::byte> bytes() const;
    [[nodiscard]] std::size_t rowCount() const;

    [[nodiscard]] std::size_t cursorOffset() const { return cursor_; }
    // Inclusive selected range (anchor to cursor, ordered).
    [[nodiscard]] ByteRange selection() const;
    // Moves the cursor and scrolls it into view. Does not emit
    // cursorMovedByUser.
    void setCursorOffset(std::size_t offset, bool extendSelection = false);
    [[nodiscard]] std::string selectionAsHex() const;
    void copySelection() const;

    // Geometry helpers.
    [[nodiscard]] std::optional<std::size_t> offsetAt(double x, double y) const;
    [[nodiscard]] Area byteRect(std::size_t offset) const;
    [[nodiscard]] std::size_t firstVisibleRow() const;
    [[nodiscard]] int visibleRowCount() const;

public:
    Signal<> cursorChanged;
    // Emitted only for mouse and keyboard navigation inside the view.
    Signal<> cursorMovedByUser;

protected:
    void paint(GraphicsContext &graphics, double width, double height) override;
    void resized() override { updateScrollBar(); }

private:
    void keyPressed(KeyEvent &event);
    void updateScrollBar();
    void moveByUser(std::size_t offset, bool extend);
    [[nodiscard]] double hexColumnX(int column) const;
    [[nodiscard]] double asciiColumnX(int column) const;

    const WorldDocument *document_ = nullptr;
    Source source_ = Source::current;
    int bytesPerRow_ = 16;
    std::size_t cursor_ = 0;
    std::size_t anchor_ = 0;
    std::vector<std::size_t> bookmarks_;
    cnaui::scene::text::Font font_;
    double charWidth_ = 8;
    double rowHeight_ = 16;
};

} // namespace eggbert
