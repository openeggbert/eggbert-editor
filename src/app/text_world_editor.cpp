// SPDX-License-Identifier: GPL-3.0-only
#include "app/text_world_editor.hpp"

#include "app/core_texts.hpp"
#include "app/document_file.hpp"
#include "app/drawing.hpp"
#include "base/files.hpp"
#include "base/text.hpp"
#include "base/translation.hpp"
#include "ui/action.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "ui/file_dialog.hpp"
#include "ui/list_box.hpp"
#include "ui/tree_box.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::TextWorldEditor", text, count);
}

constexpr std::int64_t largestFile = 4 * 1024 * 1024;

struct ObjectColumn {
    const char *field;
    // 0 a single value, 1 the x of a point, 2 its y.
    int part;
    const char *title;
};

constexpr ObjectColumn objectColumns[] = {
    {"type", 0, "type"},           {"stepAdvance", 0, "stepAdvance"},
    {"stepRecede", 0, "stepRecede"}, {"timeStopStart", 0, "timeStopStart"},
    {"timeStopEnd", 0, "timeStopEnd"}, {"posStart", 1, "posStart x"},
    {"posStart", 2, "posStart y"}, {"posEnd", 1, "posEnd x"},
    {"posEnd", 2, "posEnd y"},     {"channel", 0, "channel"},
    {"icon", 0, "icon"},
};

Colour tileColor(long long value) {
    return Colour::fromHsv(static_cast<int>((value * 47) % 360), 150, 200);
}

std::optional<std::string> readText(const std::string &path) {
    return files::size(path) <= largestFile ? files::read(path) : std::nullopt;
}

} // namespace

TextWorldCanvas::TextWorldCanvas() {
    setAccessibleName(tr("Map of the text world"));
    addVerticalBar();
    addHorizontalBar();
    const auto cellAt = [this](const MouseEvent &event) -> std::optional<CellPos> {
        const double x = std::floor((event.getX() + horizontalBar()->getValue()) / cell_);
        const double y = std::floor((event.getY() + verticalBar()->getValue()) / cell_);
        if (x < 0 || y < 0 || x >= static_cast<double>(layout::mapWidth) ||
            y >= static_cast<double>(layout::mapHeight)) {
            return std::nullopt;
        }
        return CellPos{static_cast<std::size_t>(x), static_cast<std::size_t>(y)};
    };
    addEventHandler(MouseEvent::MOUSE_PRESSED, [this, cellAt](MouseEvent &event) {
        if (const auto cell = cellAt(event)) {
            lastDragged_ = cell;
            cellPressed(static_cast<int>(cell->x), static_cast<int>(cell->y),
                        event.getButton() == MouseButton::SECONDARY);
        }
    });
    addEventHandler(MouseEvent::MOUSE_RELEASED, [this](MouseEvent &event) {
        if (event.getButton() == MouseButton::PRIMARY) {
            lastDragged_.reset();
            dragReleased();
        }
    });
    addEventHandler(MouseEvent::MOUSE_DRAGGED, [this, cellAt](MouseEvent &event) {
        // Each further cell a drag with the left button reaches.
        if (!event.isPrimaryButtonDown()) {
            return;
        }
        if (const auto cell = cellAt(event); cell && lastDragged_ != cell) {
            lastDragged_ = cell;
            cellDragged(static_cast<int>(cell->x), static_cast<int>(cell->y));
        }
    });
    addEventHandler(ScrollEvent::SCROLL, [this](ScrollEvent &event) {
        auto *bar = event.isShiftDown() || (event.getDeltaY() == 0 && event.getDeltaX() != 0)
                        ? horizontalBar()
                        : verticalBar();
        const auto delta = event.getDeltaY() != 0 ? event.getDeltaY() : event.getDeltaX();
        if (bar->isVisible() && delta != 0) {
            bar->setValue(std::clamp(bar->getValue() - delta / ScrollEvent::NOTCH * 60,
                                     bar->getMin(), bar->getMax()));
            event.consume();
        }
    });
}

void TextWorldCanvas::setWorld(const TextWorld *world) {
    world_ = world;
    update();
}

void TextWorldCanvas::setCellSize(int pixels) {
    cell_ = std::clamp(pixels, 4, 48);
    resized();
    update();
}

void TextWorldCanvas::resized() {
    setBar(horizontalBar(), static_cast<double>(layout::mapWidth) * cell_, viewWidth(), 20);
    setBar(verticalBar(), static_cast<double>(layout::mapHeight) * cell_, viewHeight(), 20);
}

void TextWorldCanvas::paint(GraphicsContext &graphics, double width, double height) {
    const Drawing drawing(graphics);
    drawing.fill({0, 0, width, height}, Colour{24, 26, 32});
    if (world_ == nullptr) {
        return;
    }
    const auto left = static_cast<int>(std::round(horizontalBar()->getValue()));
    const auto top = static_cast<int>(std::round(verticalBar()->getValue()));
    const auto cellBox = [&](int x, int y) {
        return Box{x * cell_ - left, y * cell_ - top, cell_, cell_};
    };
    const Colour black{0, 0, 0};
    const Colour white{255, 255, 255};
    const double letters = std::max(6, cell_ / 2);
    const int lastColumn = std::min(static_cast<int>(layout::mapWidth) - 1,
                                    (left + static_cast<int>(width)) / cell_);
    const int lastRow = std::min(static_cast<int>(layout::mapHeight) - 1,
                                 (top + static_cast<int>(height)) / cell_);
    for (int x = left / cell_; x <= lastColumn; ++x) {
        for (int y = top / cell_; y <= lastRow; ++y) {
            const auto box = cellBox(x, y);
            const auto back = world_->tile(SectionKind::bigDecor, static_cast<std::size_t>(x),
                                           static_cast<std::size_t>(y));
            const auto tile = world_->tile(SectionKind::foreground, static_cast<std::size_t>(x),
                                           static_cast<std::size_t>(y));
            if (tile && *tile != -1) {
                drawing.fill(Box{box.x, box.y, box.width - 1, box.height - 1}, tileColor(*tile));
                if (cell_ >= 20) {
                    drawing.label(box, std::to_string(*tile), letters, black);
                }
            }
            if (back && *back != -1) {
                drawing.frame({box.x + 1, box.y + 1, box.width - 2, box.height - 2}, 1,
                              tileColor(*back).lighter(140), true);
            }
        }
    }
    const auto mark = [&](Point position, const std::string &label, const Colour &color,
                          bool diamond) {
        const double x = (position.x + 32.0) * cell_ / 64.0 - left;
        const double y = (position.y + 32.0) * cell_ / 64.0 - top;
        const double radius = std::max(3.0, cell_ * 0.45);
        const Area area{x - radius, y - radius, 2 * radius, 2 * radius};
        if (diamond) {
            const std::vector<double> xs{x, x + radius, x, x - radius};
            const std::vector<double> ys{y - radius, y, y + radius, y};
            graphics.setFill(cnaui::scene::paint::Color(color));
            graphics.fillPolygon(xs, ys);
            graphics.setStroke(cnaui::scene::paint::Color(white));
            graphics.setLineWidth(1);
            graphics.strokePolygon(xs, ys);
        } else {
            drawing.disc(area, color, white);
        }
        if (cell_ >= 16) {
            drawing.label(area, label, letters, black);
        }
    };
    for (std::size_t index = 0; index < world_->objectCount(); ++index) {
        const auto start = world_->objectPoint(index, "posStart");
        const auto type = world_->objectValue(index, "type");
        if (start) {
            mark(*start, type ? std::to_string(*type) : std::string("?"), Colour{255, 200, 60},
                 false);
        }
    }
    if (const auto start = world_->headerPoint("blupiPos")) {
        mark(*start, "S", Colour{120, 220, 255}, true);
    }
    // What a drag in progress would write, and the marked rectangle.
    for (const auto &cell : preview_) {
        drawing.fill(cellBox(static_cast<int>(cell.x), static_cast<int>(cell.y)),
                     Colour{255, 255, 255, 110});
    }
    if (selection_) {
        const auto first = cellBox(static_cast<int>(selection_->min.x),
                                   static_cast<int>(selection_->min.y));
        const Box box{first.x + 1, first.y + 1,
                      static_cast<int>(selection_->max.x - selection_->min.x + 1) * cell_ - 2,
                      static_cast<int>(selection_->max.y - selection_->min.y + 1) * cell_ - 2};
        drawing.frame(box, 3, black);
        drawing.frame(box, 1, white, true);
    }
}

void TextWorldCanvas::setPreview(std::vector<CellPos> cells) {
    preview_ = std::move(cells);
    update();
}

void TextWorldCanvas::setSelection(std::optional<CellRect> selection) {
    selection_ = selection;
    update();
}

std::unique_ptr<TextWorldEditor> TextWorldEditor::open(const std::string &path, ui::Window *owner,
                                                       std::string *error) {
    auto text = readText(path);
    if (!text) {
        if (error != nullptr) {
            *error = tr("%1 cannot be read (or is larger than 4 MiB).").arg(path);
        }
        return nullptr;
    }
    return std::unique_ptr<TextWorldEditor>(new TextWorldEditor(path, std::move(*text), owner));
}

TextWorldEditor::TextWorldEditor(std::string path, std::string text, ui::Window *owner)
    : ui::Dialog(owner), path_(std::move(path)),
      document_(std::make_unique<TextWorldDocument>(text)), disk_(std::move(text)) {
    showError = [this](const std::string &message) {
        ui::warn(stage(), tr("Mobile Eggbert Text World"), message);
    };
    confirmDiscard = [this] {
        return ui::ask(stage(), tr("Mobile Eggbert Text World"),
                       tr("%1 has unsaved changes. Close without saving?")
                           .arg(files::name(path_))) == ui::Standard::yes;
    };
    saveAsPath = [this](const std::string &suggested) {
        return ui::chooseSavePath(stage(), tr("Save Text World As"), suggested,
                                  tr("Text worlds (*.txt);;All files (*)"));
    };

    auto *column = layout();
    column->setObjectName("textWorldEditor");
    auto *bar = column->make<ui::Row>();
    save_ = bar->make<ui::Button>(tr("Save"));
    save_->setObjectName("textWorldSave");
    auto *saveAsButton = bar->make<ui::Button>(tr("Save As..."));
    undo_ = bar->make<ui::Button>(tr("Undo"));
    undo_->setObjectName("textWorldUndo");
    redo_ = bar->make<ui::Button>(tr("Redo"));
    redo_->setObjectName("textWorldRedo");
    layer_ = bar->make<ui::ComboBox>();
    layer_->setObjectName("textWorldLayer");
    layer_->setAccessibleName(tr("Block the map paints into"));
    layer_->addItem("Decor", static_cast<int>(SectionKind::foreground));
    layer_->addItem("BigDecor", static_cast<int>(SectionKind::bigDecor));
    value_ = bar->make<ui::SpinBox>();
    value_->setObjectName("textWorldValue");
    value_->setAccessibleName(tr("Tile number to paint (-1 empties the cell)"));
    value_->setRange(static_cast<int>(TextWorldDocument::smallestTile),
                     static_cast<int>(TextWorldDocument::largestTile));
    value_->setPrefix(tr("Tile "));
    tool_ = bar->make<ui::ComboBox>();
    tool_->setObjectName("textWorldTool");
    tool_->setAccessibleName(tr("What a drag on the map does"));
    tool_->addItem(tr("Paint"), static_cast<int>(TextTool::paint));
    tool_->addItem(tr("Line"), static_cast<int>(TextTool::line));
    tool_->addItem(tr("Rectangle"), static_cast<int>(TextTool::rectangle));
    tool_->addItem(tr("Select"), static_cast<int>(TextTool::select));
    fillSelection_ = bar->make<ui::Button>(tr("Fill Selection"));
    fillSelection_->setObjectName("textWorldFillSelection");
    fillSelection_->setToolTip(tr("Writes the tile number into every cell of the marked "
                                  "rectangle of the chosen block (-1 empties them)."));
    fillSelection_->setEnabled(false);
    auto *zoom = bar->make<ui::SpinBox>();
    zoom->setAccessibleName(tr("Cell size in pixels"));
    zoom->setRange(4, 48);
    zoom->setSuffix(tr(" px"));
    bar->addStretch();
    column->make<ui::Label>(
        tr("Click or drag on the map to write the tile number into the chosen block; right-click "
           "picks a cell's number. Line and Rectangle write on release; Select marks a "
           "rectangle for Fill Selection. Tiles are shown as numbered colours: no pictures or "
           "rules of the Windows games are applied, and nothing is converted."))
        ->setWordWrap(true);

    auto *columns = column->makeStretched<ui::Row>();
    canvas_ = columns->makeStretched<TextWorldCanvas>();
    zoom->setValue(canvas_->cellSize());

    auto *tabs = columns->make<ui::TabBox>();
    tabs->setPrefWidth(470);
    tabs->setMinWidth(300);
    auto *form = tabs->addTab(std::make_shared<ui::Form>(), tr("World"));
    const auto spin = [&](const std::string &name, const std::string &label) {
        auto *box = form->makeRow<ui::SpinBox>(label);
        box->setObjectName(name);
        box->setAccessibleName(label);
        box->setKeyboardTracking(false);
        box->setRange(-1'000'000, 1'000'000);
        return box;
    };
    region_ = spin("textWorldRegion", "region");
    direction_ = spin("textWorldDirection", "blupiDir");
    startX_ = spin("textWorldStartX", "blupiPos x");
    startY_ = spin("textWorldStartY", "blupiPos y");
    auto *objectPage = tabs->addTab(std::make_shared<ui::Column>(), tr("Objects"));
    objects_ = objectPage->makeStretched<ui::TreeBox>();
    objects_->setObjectName("textWorldObjects");
    objects_->setAccessibleName(tr("Objects of the text world"));
    objects_->setFlat(true);
    StringList titles;
    for (const auto &each : objectColumns) {
        titles.emplace_back(each.title);
    }
    objects_->setHeaderLabels(titles);
    objects_->setColumnModes(ui::TreeBox::Width::contents);
    auto *objectButtons = objectPage->make<ui::Row>();
    addObject_ = objectButtons->make<ui::Button>(tr("&Add Object"));
    addObject_->setObjectName("textWorldAddObject");
    addObject_->setToolTip(tr("Appends an object line with type 1 at the start position; give "
                              "it its numbers in the table."));
    duplicateObject_ = objectButtons->make<ui::Button>(tr("&Duplicate"));
    duplicateObject_->setObjectName("textWorldDuplicateObject");
    duplicateObject_->setToolTip(tr("Inserts an exact copy of the chosen object's line after it."));
    removeObject_ = objectButtons->make<ui::Button>(tr("&Remove"));
    removeObject_->setObjectName("textWorldRemoveObject");
    removeObject_->setToolTip(tr("Removes the chosen object's line; the objects after it move "
                                 "up by one."));
    objectButtons->addStretch();
    addObject_->clicked.connect([this] { addObject(); });
    duplicateObject_->clicked.connect([this] { duplicateSelectedObject(); });
    removeObject_->clicked.connect([this] { removeSelectedObject(); });
    objects_->currentItemChanged.connect([this] {
        const bool chosen = objects_->currentRow() >= 0;
        duplicateObject_->setEnabled(
            chosen && document_->world().objectCount() < textWorldMostObjects);
        removeObject_->setEnabled(chosen);
    });
    problems_ = tabs->addTab(std::make_shared<ui::ListBox>(), tr("Problems"));
    problems_->setObjectName("textWorldProblems");
    problems_->setAccessibleName(tr("Shape problems of the file"));
    problems_->setWordWrap(true);
    status_ = column->make<ui::Label>();
    status_->setObjectName("textWorldStatus");

    save_->clicked.connect([this] { save(); });
    saveAsButton->clicked.connect([this] {
        const auto target = saveAsPath(path_);
        if (!target.empty()) {
            saveAs(target);
        }
    });
    undo_->clicked.connect([this] {
        if (document_->undo()) {
            refresh();
        }
    });
    redo_->clicked.connect([this] {
        if (document_->redo()) {
            refresh();
        }
    });
    zoom->valueChanged.connect([this](int pixels) { canvas_->setCellSize(pixels); });
    canvas_->cellPressed.connect([this](int x, int y, bool pick) {
        const CellPos cell{static_cast<std::size_t>(x), static_cast<std::size_t>(y)};
        if (pick) {
            pickCell(cell.x, cell.y);
            return;
        }
        dragStart_ = cell;
        dragLast_ = cell;
        switch (tool()) {
        case TextTool::paint:
            paintCell(cell.x, cell.y);
            break;
        case TextTool::line:
        case TextTool::rectangle:
            canvas_->setPreview({cell});
            break;
        case TextTool::select:
            setSelection(CellRect{cell, cell});
            break;
        }
    });
    canvas_->cellDragged.connect([this](int x, int y) {
        if (!dragStart_) {
            return;
        }
        const CellPos cell{static_cast<std::size_t>(x), static_cast<std::size_t>(y)};
        switch (tool()) {
        case TextTool::paint:
            // Every cell between two samples, so a fast drag leaves no gaps.
            for (const auto &between : lineCells(dragLast_.value_or(cell), cell)) {
                paintCell(between.x, between.y);
            }
            break;
        case TextTool::line:
            canvas_->setPreview(lineCells(*dragStart_, cell));
            break;
        case TextTool::rectangle:
            canvas_->setPreview(CellMask::fromRect(rectFromCorners(*dragStart_, cell)).cells());
            break;
        case TextTool::select:
            setSelection(rectFromCorners(*dragStart_, cell));
            break;
        }
        dragLast_ = cell;
    });
    canvas_->dragReleased.connect([this] {
        const auto start = dragStart_;
        const auto last = dragLast_;
        dragStart_.reset();
        dragLast_.reset();
        canvas_->setPreview({});
        if (!start || !last) {
            return;
        }
        if (tool() == TextTool::line) {
            drawLine(*start, *last);
        } else if (tool() == TextTool::rectangle) {
            drawRectangle(*start, *last);
        }
    });
    fillSelection_->clicked.connect([this] { fillSelection(); });
    const auto header = [this](ui::SpinBox *box, const char *name) {
        box->valueChanged.connect([this, name](int value) {
            if (!refreshing_ && document_->setHeaderValue(name, value)) {
                refresh();
            }
        });
    };
    header(region_, "region");
    header(direction_, "blupiDir");
    const auto startChanged = [this] {
        if (!refreshing_ && document_->setHeaderPoint("blupiPos", {startX_->value(), startY_->value()})) {
            refresh();
        }
    };
    startX_->valueChanged.connect(startChanged);
    startY_->valueChanged.connect(startChanged);
    objects_->itemEdited.connect([this](ui::TreeItem *item, int column) {
        if (refreshing_) {
            return;
        }
        const auto &what = objectColumns[column];
        const auto value = text::toInt(text::trimmed(item->text(column)));
        const auto index = static_cast<std::size_t>(objects_->indexOfTopLevelItem(item));
        if (value && what.part == 0) {
            document_->setObjectValue(index, what.field, *value);
        } else if (value) {
            if (auto point = document_->world().objectPoint(index, what.field)) {
                (what.part == 1 ? point->x : point->y) = *value;
                document_->setObjectPoint(index, what.field, *point);
            }
        }
        refresh(); // also puts back the stored number after a rejected entry
    });
    auto &keys = stage()->getScene()->getAccelerators();
    keys.put(ui::shortcut("Ctrl+S"), [this] { save(); });
    keys.put(ui::shortcut("Ctrl+Z"), [this] { undo_->click(); });
    keys.put(ui::shortcut("Ctrl+Y"), [this] { redo_->click(); });
    keys.put(ui::shortcut("Ctrl+Shift+Z"), [this] { redo_->click(); });
    resize(1200, 800);
    refresh();
}

SectionKind TextWorldEditor::currentLayer() const {
    return static_cast<SectionKind>(layer_->currentData().toInt());
}

TextTool TextWorldEditor::tool() const {
    return static_cast<TextTool>(tool_->currentData().toInt());
}

void TextWorldEditor::setTool(TextTool tool) {
    tool_->setCurrentIndex(tool_->findData(static_cast<int>(tool)));
}

bool TextWorldEditor::drawLine(CellPos from, CellPos to) {
    const auto cells = lineCells(from, to);
    if (!document_->setTiles(currentLayer(), cells, value_->value())) {
        return false;
    }
    refresh();
    return true;
}

bool TextWorldEditor::drawRectangle(CellPos first, CellPos second) {
    const auto cells = CellMask::fromRect(rectFromCorners(first, second)).cells();
    if (!document_->setTiles(currentLayer(), cells, value_->value())) {
        return false;
    }
    refresh();
    return true;
}

void TextWorldEditor::setSelection(std::optional<CellRect> selection) {
    selection_ = selection;
    canvas_->setSelection(selection_);
    fillSelection_->setEnabled(selection_.has_value());
}

bool TextWorldEditor::fillSelection() {
    return selection_ && drawRectangle(selection_->min, selection_->max);
}

bool TextWorldEditor::paintCell(std::size_t x, std::size_t y) {
    if (!document_->setTile(currentLayer(), x, y, value_->value())) {
        return false;
    }
    refresh();
    return true;
}

void TextWorldEditor::pickCell(std::size_t x, std::size_t y) {
    if (const auto stored = document_->world().tile(currentLayer(), x, y)) {
        value_->setValue(static_cast<int>(*stored));
    }
}

bool TextWorldEditor::write(const std::string &path, bool checkDisk) {
    if (checkDisk) {
        // Something else changed or removed the file since it was read.
        const auto now = readText(path);
        if (!now || *now != disk_) {
            showError(tr("%1 was changed or removed on disk since it was opened here. Nothing was "
                         "written; use Save As to keep your version under another name.")
                          .arg(path));
            return false;
        }
    }
    const auto text = document_->text();
    if (!files::write(path, text)) {
        showError(tr("%1 could not be written; the file is as it was.").arg(path));
        return false;
    }
    path_ = path;
    disk_ = text;
    document_->markSaved();
    refresh();
    return true;
}

bool TextWorldEditor::addObject() {
    const auto start = document_->world().headerPoint("blupiPos").value_or(Point{0, 0});
    if (!document_->addObject(1, start, 0, 0)) {
        status_->setText(tr("No object was added: the game reads at most %1 object lines.")
                             .arg(textWorldMostObjects));
        return false;
    }
    refresh();
    objects_->setCurrentItem(objects_->topLevelItem(objects_->topLevelItemCount() - 1));
    status_->setText(tr("Object %1 added with type 1 at the start position. Set its numbers in "
                        "the table.")
                         .arg(objects_->topLevelItemCount()));
    return true;
}

bool TextWorldEditor::duplicateSelectedObject() {
    const auto row = objects_->currentRow();
    if (row < 0 || !document_->duplicateObject(static_cast<std::size_t>(row))) {
        return false;
    }
    refresh();
    objects_->setCurrentItem(objects_->topLevelItem(row + 1));
    status_->setText(tr("Object %1 copied as object %2.").arg(row + 1).arg(row + 2));
    return true;
}

bool TextWorldEditor::removeSelectedObject() {
    const auto row = objects_->currentRow();
    if (row < 0 || !document_->removeObject(static_cast<std::size_t>(row))) {
        return false;
    }
    refresh();
    if (objects_->topLevelItemCount() > 0) {
        objects_->setCurrentItem(objects_->topLevelItem(std::min(row, objects_->topLevelItemCount() - 1)));
    }
    status_->setText(tr("Object %1 removed; the objects after it moved up by one.").arg(row + 1));
    return true;
}

bool TextWorldEditor::save() {
    return document_->isModified() && write(path_, true);
}

bool TextWorldEditor::saveAs(const std::string &path) {
    return (!canSaveAs || canSaveAs(path)) && write(path, files::same(path, path_));
}

bool TextWorldEditor::closing() {
    return !document_->isModified() || confirmDiscard();
}

void TextWorldEditor::refresh() {
    refreshing_ = true;
    const auto &world = document_->world();
    canvas_->setWorld(&world);
    setWindowTitle(tr("%1%2 - Mobile Eggbert text world")
                       .arg(files::name(path_),
                            document_->isModified() ? " *" : std::string()));
    save_->setEnabled(document_->isModified());
    undo_->setEnabled(document_->canUndo());
    redo_->setEnabled(document_->canRedo());
    undo_->setToolTip(coreText(document_->undoLabel()));
    const auto show = [&](ui::SpinBox *box, std::optional<long long> value) {
        box->setEnabled(value.has_value());
        box->setValue(value ? static_cast<int>(*value) : 0);
    };
    show(region_, world.headerValue("region"));
    show(direction_, world.headerValue("blupiDir"));
    const auto start = world.headerPoint("blupiPos");
    show(startX_, start ? std::optional<long long>(start->x) : std::nullopt);
    show(startY_, start ? std::optional<long long>(start->y) : std::nullopt);

    // The rows stay when only their numbers changed: one of them may be the
    // one whose edit led here.
    const auto chosenRow = objects_->currentRow();
    const auto rows = static_cast<int>(world.objectCount());
    if (objects_->topLevelItemCount() != rows) {
        objects_->clear();
        for (int row = 0; row < rows; ++row) {
            objects_->addItem();
        }
    }
    for (std::size_t index = 0; index < world.objectCount(); ++index) {
        auto *item = objects_->topLevelItem(static_cast<int>(index));
        for (int column = 0; column < static_cast<int>(std::size(objectColumns)); ++column) {
            const auto &what = objectColumns[column];
            std::optional<long long> value;
            if (what.part == 0) {
                value = world.objectValue(index, what.field);
            } else if (const auto point = world.objectPoint(index, what.field)) {
                value = what.part == 1 ? point->x : point->y;
            }
            item->setText(column, value ? std::to_string(*value) : std::string());
            // A field the file does not have cannot be typed into existence.
            item->setEditable(column, value.has_value());
        }
    }
    // Filling the table must not lose the chosen row.
    if (chosenRow >= 0 && chosenRow < rows && objects_->currentRow() != chosenRow) {
        objects_->setCurrentItem(objects_->topLevelItem(chosenRow));
    }
    const bool full = world.objectCount() >= textWorldMostObjects;
    addObject_->setEnabled(!full);
    duplicateObject_->setEnabled(!full && objects_->currentRow() >= 0);
    removeObject_->setEnabled(objects_->currentRow() >= 0);
    problems_->clear();
    const auto found = world.problems();
    for (const auto &problem : found) {
        problems_->addItem(coreText(problem));
    }
    if (found.empty()) {
        problems_->addItem(tr("The file has the expected shape."));
    }
    status_->setText(tr("%1 object(s), %2 shape problem(s)%3")
                         .arg(world.objectCount())
                         .arg(found.size())
                         .arg(document_->isModified() ? tr(" - unsaved changes") : std::string()));
    refreshing_ = false;
}

} // namespace eggbert
