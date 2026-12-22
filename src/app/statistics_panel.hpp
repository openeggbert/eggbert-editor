// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include "app/document_tab.hpp"
#include "base/signal.hpp"
#include "ui/containers.hpp"
#include "ui/tree_box.hpp"
#include "ui/widget.hpp"
#include "world/world_stats.hpp"

namespace eggbert {

// Read-only statistics of the current document. Activating a row asks the
// window to select or locate what the row counts.
class StatisticsPanel final : public ui::Column {
public:
    StatisticsPanel();

    void setTab(DocumentTab *tab);
    void refresh();
    [[nodiscard]] ui::TreeBox *tree() const { return tree_; }
    // Value column of the first row whose label matches; empty when absent.
    [[nodiscard]] std::string valueOf(const std::string &label) const;
    [[nodiscard]] ui::TreeItem *findRow(const std::string &label) const;

public:
    Signal<SectionKind, int> tileValueActivated;
    Signal<ObjectKey, int> objectKeyActivated;
    Signal<int> startActivated;
    Signal<std::uint64_t, std::uint64_t> byteRangeActivated;

private:
    void activate(ui::TreeItem *item);

    ui::Guarded<DocumentTab> tab_;
    std::vector<Listening> following_;
    ui::TreeBox *tree_ = nullptr;
};

} // namespace eggbert
