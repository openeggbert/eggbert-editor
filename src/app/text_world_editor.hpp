// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "base/signal.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "ui/list_box.hpp"
#include "ui/painted.hpp"
#include "ui/tree_box.hpp"
#include "world/text_world_document.hpp"

namespace eggbert {

class TextWorldCanvas;

// What a drag on the map does.
enum class TextTool {
    // Writes the number into every cell the pointer passes.
    paint,
    // A straight line of cells, written on release as one undo step.
    line,
    // A filled rectangle, written on release as one undo step.
    rectangle,
    // Marks a rectangle of cells for Fill Selection.
    select,
};

// A window that edits one Mobile Eggbert text world: tiles of both blocks,
// the header values and the numbers of each object. Every edit replaces one
// token of the file and is one undo step; saving writes the text through a
// temporary file and refuses when the file changed on disk meanwhile.
//
// It is deliberately separate from the BLP editor: no catalogs, pictures or
// rules of the Windows games are applied, tiles are shown as numbered
// colours, and nothing is converted.
class TextWorldEditor final : public ui::Dialog {
public:
    // Null, with `error` set, when the file cannot be read.
    static std::unique_ptr<TextWorldEditor> open(const std::string &path, ui::Window *owner,
                                                 std::string *error);

    [[nodiscard]] const std::string &path() const { return path_; }
    [[nodiscard]] const TextWorldDocument &document() const { return *document_; }

    // The layer and tile number the canvas paints with.
    [[nodiscard]] ui::ComboBox *layerCombo() const { return layer_; }
    [[nodiscard]] ui::SpinBox *valueSpin() const { return value_; }
    [[nodiscard]] ui::TreeBox *objectTable() const { return objects_; }
    [[nodiscard]] ui::ListBox *problemList() const { return problems_; }
    [[nodiscard]] ui::Button *saveButton() const { return save_; }
    [[nodiscard]] ui::Button *undoButton() const { return undo_; }
    [[nodiscard]] ui::Button *redoButton() const { return redo_; }
    [[nodiscard]] TextWorldCanvas *canvas() const { return canvas_; }
    [[nodiscard]] ui::Button *addObjectButton() const { return addObject_; }
    [[nodiscard]] ui::Button *duplicateObjectButton() const { return duplicateObject_; }
    [[nodiscard]] ui::Button *removeObjectButton() const { return removeObject_; }
    [[nodiscard]] ui::Label *statusLabel() const { return status_; }
    [[nodiscard]] ui::ComboBox *toolCombo() const { return tool_; }
    [[nodiscard]] ui::Button *fillSelectionButton() const { return fillSelection_; }
    [[nodiscard]] TextTool tool() const;
    void setTool(TextTool tool);
    // Shapes in the chosen block with the chosen number, each one undo step.
    bool drawLine(CellPos from, CellPos to);
    bool drawRectangle(CellPos first, CellPos second);
    // The marked rectangle (none at first) and filling it with the number.
    [[nodiscard]] const std::optional<CellRect> &selection() const { return selection_; }
    void setSelection(std::optional<CellRect> selection);
    bool fillSelection();

    // What a click on the canvas does: paint the chosen number into a cell
    // of the chosen layer, or (right button) pick the cell's number.
    bool paintCell(std::size_t x, std::size_t y);
    void pickCell(std::size_t x, std::size_t y);
    // Whole object lines, each one undo step. A new object gets type 1 (0
    // would end the game's list) at the start position and is meant to be
    // given its numbers in the table; the other two act on the table's
    // current row.
    bool addObject();
    bool duplicateSelectedObject();
    bool removeSelectedObject();
    bool save();
    bool saveAs(const std::string &path);
    std::function<bool(const std::string &)> canSaveAs;

    // Replaceable for tests.
    std::function<void(const std::string &)> showError;
    std::function<bool()> confirmDiscard;
    std::function<std::string(const std::string &suggested)> saveAsPath;

protected:
    bool closing() override;

private:
    TextWorldEditor(std::string path, std::string text, ui::Window *owner);
    void refresh();
    [[nodiscard]] SectionKind currentLayer() const;
    bool write(const std::string &path, bool checkDisk);

    std::string path_;
    std::unique_ptr<TextWorldDocument> document_;
    // The text as last read from or written to the file.
    std::string disk_;
    bool refreshing_ = false;
    TextWorldCanvas *canvas_ = nullptr;
    ui::ComboBox *layer_ = nullptr;
    ui::SpinBox *value_ = nullptr;
    ui::TreeBox *objects_ = nullptr;
    ui::ListBox *problems_ = nullptr;
    ui::Label *status_ = nullptr;
    ui::Button *save_ = nullptr;
    ui::Button *undo_ = nullptr;
    ui::Button *redo_ = nullptr;
    ui::Button *addObject_ = nullptr;
    ui::Button *duplicateObject_ = nullptr;
    ui::Button *removeObject_ = nullptr;
    ui::ComboBox *tool_ = nullptr;
    ui::Button *fillSelection_ = nullptr;
    std::optional<CellRect> selection_;
    std::optional<CellPos> dragStart_;
    std::optional<CellPos> dragLast_;
    ui::SpinBox *region_ = nullptr;
    ui::SpinBox *direction_ = nullptr;
    ui::SpinBox *startX_ = nullptr;
    ui::SpinBox *startY_ = nullptr;
};

// The map: Decor cells as coloured squares (the number inside when there is
// room), BigDecor cells as outlines, objects as circles with their type and
// the start as a diamond.
class TextWorldCanvas final : public ui::Painted {
public:
    TextWorldCanvas();
    void setWorld(const TextWorld *world);
    void setCellSize(int pixels);
    [[nodiscard]] int cellSize() const { return cell_; }

    // Cells a drag in progress would write, and the marked rectangle.
    void setPreview(std::vector<CellPos> cells);
    void setSelection(std::optional<CellRect> selection);
    [[nodiscard]] const std::vector<CellPos> &preview() const { return preview_; }

public:
    // A press on a cell (the right button picks), each further cell a drag
    // with the left button reaches, and the end of the drag.
    Signal<int, int, bool> cellPressed;
    Signal<int, int> cellDragged;
    Signal<> dragReleased;

protected:
    void paint(GraphicsContext &graphics, double width, double height) override;
    void resized() override;

private:
    const TextWorld *world_ = nullptr;
    int cell_ = 12;
    std::vector<CellPos> preview_;
    std::optional<CellRect> selection_;
    std::optional<CellPos> lastDragged_;
};

} // namespace eggbert
