// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include <memory>

#include "app/document_tab.hpp"
#include "base/signal.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/tree_box.hpp"
#include "ui/widget.hpp"

namespace eggbert {

class GameAssets;

// Lists the object pool of the current document and edits the exact numeric
// fields of the selected record. Everything goes through DocumentTab.
class ObjectsPanel final : public ui::Column {
public:
    ObjectsPanel();

    void setTab(DocumentTab *tab);
    // Artwork for the small picture in front of each record; may be null.
    void setArtwork(std::shared_ptr<const GameAssets> artwork);
    void refresh();
    [[nodiscard]] ui::TreeBox *tree() const { return tree_; }
    [[nodiscard]] std::string capacityText() const;
    // Spin box of an editable field; x/y select the component of a POINT
    // field (0 = x, 1 = y) and are ignored for scalar fields.
    [[nodiscard]] ui::SpinBox *fieldEditor(ObjectField field, int component = 0) const;
    // Applies the editors' current values to the selected record.
    void commitEditors();

public:
    Signal<std::uint64_t> slotActivated;

private:
    void refreshEditors();

    std::shared_ptr<const GameAssets> artwork_;

    ui::Guarded<DocumentTab> tab_;
    std::vector<Listening> following_;
    ui::Label *capacity_ = nullptr;
    ui::CheckBox *showFree_ = nullptr;
    ui::TreeBox *tree_ = nullptr;
    ui::Label *stored_ = nullptr;
    ui::Form *form_ = nullptr;
    ui::SpinBox *scalar_[15] = {};
    ui::SpinBox *pointX_[15] = {};
    ui::SpinBox *pointY_[15] = {};
    bool refreshing_ = false;
};

} // namespace eggbert
