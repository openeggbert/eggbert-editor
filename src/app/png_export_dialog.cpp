// SPDX-License-Identifier: GPL-3.0-only
#include "png_export_dialog.hpp"

#include "base/text.hpp"
#include "base/translation.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::PngExportDialog", text, count);
}

} // namespace

PngExportDialog::PngExportDialog(const RenderOptions &initial,
                                 std::shared_ptr<const GameAssets> available, ui::Window *owner)
    : ui::Dialog(owner), available_(std::move(available)) {
    setWindowTitle(tr("Export World PNG"));
    auto *column = layout();
    auto *form = column->make<ui::Form>();

    scale_ = form->makeRow<ui::ComboBox>(tr("Size"));
    scale_->setObjectName("pngScaleCombo");
    for (const int pixels : {64, 32, 16, 8, 4, 2}) {
        scale_->addItem(pixels == 64 ? tr("Native: 64 pixels per cell")
                                     : tr("%1 pixels per cell").arg(pixels),
                        pixels);
    }

    const auto addBox = [&](const std::string &name, const std::string &text, bool checked) {
        auto *box = form->makeWide<ui::CheckBox>(text);
        box->setObjectName(name);
        box->setChecked(checked);
        box->toggled.connect([this] { refresh(); });
        return box;
    };
    foreground_ = addBox("pngForeground", tr("Foreground layer"),
                         initial.showForeground);
    bigDecor_ = addBox("pngBigDecor", tr("bigDecor layer"), initial.showBigDecor);
    objects_ = addBox("pngObjects", tr("Objects"), initial.showObjects);
    starts_ = addBox("pngStarts", tr("Player starts"), initial.showStarts);
    paths_ = addBox("pngPaths", tr("Motion paths"), initial.showPaths);
    grid_ = addBox("pngGrid", tr("Grid"), initial.showGrid);
    labels_ = addBox("pngLabels", tr("Value labels (large sizes only)"),
                     initial.showLabels);
    transparent_ = addBox("pngTransparent", tr("Transparent background"), false);
    artwork_ = addBox("pngArtwork", tr("Draw with game artwork"),
                      available_ != nullptr && initial.artwork != nullptr);
    artwork_->setEnabled(available_ != nullptr && available_->usable());
    backdrop_ = addBox("pngBackdrop", tr("Backdrop picture (with game artwork)"),
                       initial.showBackdrop);
    const auto syncBackdrop = [this] {
        backdrop_->setEnabled(artwork_->isEnabled() && artwork_->isChecked() &&
                              !transparent_->isChecked());
    };
    artwork_->toggled.connect(syncBackdrop);
    transparent_->toggled.connect(syncBackdrop);
    syncBackdrop();

    selectionOnly_ = addBox("pngSelectionOnly", tr("Selected cells only"), false);
    selectionOnly_->setEnabled(false);

    estimate_ = column->make<ui::Label>();
    estimate_->setObjectName("pngEstimate");
    estimate_->setWordWrap(true);

    addButtons({ui::Standard::save, ui::Standard::cancel});
    scale_->currentIndexChanged.connect([this] { refresh(); });
    refresh();
}

void PngExportDialog::setSelectionBounds(std::optional<CellRect> bounds) {
    selection_ = bounds;
    selectionOnly_->setEnabled(selection_.has_value());
    if (!selection_) {
        selectionOnly_->setChecked(false);
    } else {
        selectionOnly_->setText(tr("Selected cells only (%1 x %2 cells from %3, %4)")
                                    .arg(selection_->width())
                                    .arg(selection_->height())
                                    .arg(selection_->min.x)
                                    .arg(selection_->min.y));
    }
    refresh();
}

PngExportOptions PngExportDialog::options() const {
    PngExportOptions options;
    if (selection_ && selectionOnly_->isChecked()) {
        options.crop = selection_;
    }
    options.pixelsPerCell = scale_->currentData().toInt();
    options.render.showForeground = foreground_->isChecked();
    options.render.showBigDecor = bigDecor_->isChecked();
    options.render.showObjects = objects_->isChecked();
    options.render.showStarts = starts_->isChecked();
    options.render.showPaths = paths_->isChecked();
    options.render.showGrid = grid_->isChecked();
    options.render.showLabels = labels_->isChecked();
    options.render.transparentBackground = transparent_->isChecked();
    options.render.showBackdrop = backdrop_->isChecked();
    if (artwork_->isChecked() && artwork_->isEnabled()) {
        options.render.artwork = available_;
    }
    return options;
}

std::string PngExportDialog::estimateText() const {
    return estimate_->text();
}

void PngExportDialog::refresh() {
    const auto estimate = estimatePngExport(options());
    auto text = tr("The image will be %1 x %2 pixels and needs about %3 MiB of memory while it "
                   "is written.")
                    .arg(estimate.width)
                    .arg(estimate.height)
                    .arg(text::fixed(static_cast<double>(estimate.imageBytes) / (1024.0 * 1024.0), 1));
    text += ' ' +
            (options().render.artwork != nullptr
                 ? tr("It will contain artwork from your game directory. That artwork is "
                      "copyrighted by its owners: keep such pictures for your own use unless you "
                      "have permission to share them.")
                 : tr("It is drawn with the schematic renderer, which uses no game artwork."));
    estimate_->setText(text);
}

} // namespace eggbert
