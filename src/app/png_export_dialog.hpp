// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <optional>

#include "app/png_export.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "world/tile_tools.hpp"

namespace eggbert {

// Collects PNG export settings and shows the resulting dimensions and
// memory estimate before anything is rendered.
class PngExportDialog final : public ui::Dialog {
public:
    // `available` is the artwork that may be used for this document (null
    // when none is loaded for its game).
    explicit PngExportDialog(const RenderOptions &initial,
                             std::shared_ptr<const GameAssets> available = nullptr,
                             ui::Window *owner = nullptr);

    // Offers "selected cells only" for this rectangle (the bounds of the
    // document's selection); without a call the whole world is exported.
    void setSelectionBounds(std::optional<CellRect> bounds);

    [[nodiscard]] PngExportOptions options() const;
    [[nodiscard]] std::string estimateText() const;

private:
    void refresh();

    ui::ComboBox *scale_ = nullptr;
    ui::CheckBox *foreground_ = nullptr;
    ui::CheckBox *bigDecor_ = nullptr;
    ui::CheckBox *objects_ = nullptr;
    ui::CheckBox *starts_ = nullptr;
    ui::CheckBox *paths_ = nullptr;
    ui::CheckBox *grid_ = nullptr;
    ui::CheckBox *labels_ = nullptr;
    ui::CheckBox *transparent_ = nullptr;
    ui::CheckBox *artwork_ = nullptr;
    ui::CheckBox *backdrop_ = nullptr;
    ui::CheckBox *selectionOnly_ = nullptr;
    std::optional<CellRect> selection_;
    std::shared_ptr<const GameAssets> available_;
    ui::Label *estimate_ = nullptr;
};

} // namespace eggbert
