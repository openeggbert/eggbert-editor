// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include "app/document_tab.hpp"
#include "app/hex_view.hpp"
#include "base/signal.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/widget.hpp"

namespace eggbert {

// Read-only binary inspector: full-file hex view with structural details,
// jumps, search, bookmarks and original/current comparison. Nothing here can
// change a document.
class InspectorPanel final : public ui::Column {
public:
    enum class Compare { current, original, sideBySide };

    InspectorPanel();

    void setTab(DocumentTab *tab);
    [[nodiscard]] HexView *currentView() const { return currentView_; }
    [[nodiscard]] HexView *originalView() const { return originalView_; }
    [[nodiscard]] std::size_t cursorOffset() const { return currentView_->cursorOffset(); }
    [[nodiscard]] std::string detailsText() const;

    // Programmatic navigation; does not offsetChosenByUser.
    void goToOffset(std::size_t offset, std::size_t length = 1);
    // Parses "1608", "0x648", "cell 3,70", "big 3,70" or "slot 137".
    bool goToText(const std::string &text);
    bool goToSection(const std::string &name);
    // Finds the next occurrence after the cursor, wrapping around.
    bool findNext(const std::string &pattern, bool ascii);
    void setCompare(Compare compare);
    void setBytesPerRow(int count);
    // Adds or removes a bookmark at the cursor.
    void toggleBookmark();
    [[nodiscard]] std::vector<std::size_t> bookmarks() const;

public:
    // The user moved the cursor inside the hex view.
    Signal<std::uint64_t> offsetChosenByUser;

private:
    void refresh();
    void adoptDocument();
    void refreshDetails();
    void rebuildSections();
    void rebuildBookmarks();

    ui::Guarded<DocumentTab> tab_;
    std::vector<Listening> following_;
    HexView *currentView_ = nullptr;
    HexView *originalView_ = nullptr;
    ui::LineEdit *jumpEdit_ = nullptr;
    ui::ComboBox *sectionCombo_ = nullptr;
    ui::LineEdit *searchEdit_ = nullptr;
    ui::ComboBox *searchMode_ = nullptr;
    ui::ComboBox *widthCombo_ = nullptr;
    ui::ComboBox *compareCombo_ = nullptr;
    ui::ComboBox *bookmarkCombo_ = nullptr;
    ui::Label *details_ = nullptr;
    ui::Label *message_ = nullptr;
    bool rebuilding_ = false;
};

} // namespace eggbert
