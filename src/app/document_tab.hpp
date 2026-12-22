// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include <functional>
#include <memory>
#include <optional>

#include "app/document_file.hpp"
#include "app/world_canvas.hpp"
#include "base/signal.hpp"
#include "ui/action.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "world/adaptive.hpp"
#include "world/custom_border.hpp"
#include "world/doctor.hpp"
#include "world/metadata.hpp"
#include "world/object_ops.hpp"
#include "world/stamp.hpp"
#include "world/tile_tools.hpp"

namespace eggbert {

enum class Tool {
    browse,
    pencil,
    eraser,
    eyedropper,
    line,
    rectangle,
    fill,
    select,
    start,
    // Select and move object records.
    object,
    // Create objects from the chosen verified preset.
    placeObject,
    // Paint with border forms recomputed as the chosen game's editor does.
    adaptive,
};

// What a broad edit would do, shown before it is applied.
struct BroadEditPreview {
    std::string label;
    std::size_t cellsChanged = 0;
    std::size_t bytesChanged = 0;
    std::size_t byteRanges = 0;
    std::size_t firstOffset = 0;
    std::size_t lastOffset = 0;
};

// Tiles copied from one layer, shared by all tabs of the application.
struct TileClipboard {
    TilePatch patch;
    GameProfile profile = GameProfile::unknown;
    // The tab the patch came from; pasting into the same tab is always
    // allowed because no cross-profile interpretation is involved.
    const void *sourceTab = nullptr;

    [[nodiscard]] static TileClipboard &shared();
};

// One open world: its file, the user-chosen game profile (never stored in
// the file), tool state, selection and canvas. All edits go through
// applyTransaction().
class DocumentTab final : public ui::Column {
public:
    // Edits changing more cells than this ask for confirmation first.
    static constexpr std::size_t broadEditCells = 64;

    explicit DocumentTab(std::unique_ptr<DocumentFile> file);

    [[nodiscard]] DocumentFile &file() { return *file_; }
    [[nodiscard]] const DocumentFile &file() const { return *file_; }
    [[nodiscard]] WorldDocument &document() { return file_->document(); }
    [[nodiscard]] const WorldDocument &document() const { return file_->document(); }
    // What lies at the place whose menu was asked for last; null before that.
    [[nodiscard]] ui::PopupMenu *placeMenu() const { return menu_.get(); }
    [[nodiscard]] WorldCanvas *canvas() const { return canvas_; }

    // File name with a trailing asterisk while there are unsaved changes.
    [[nodiscard]] std::string title() const;

    [[nodiscard]] GameProfile profile() const { return profile_; }
    void setProfile(GameProfile profile);

    [[nodiscard]] Tool tool() const { return tool_; }
    void setTool(Tool tool);
    [[nodiscard]] SectionKind activeLayer() const { return activeLayer_; }
    // Fails for a layer this document does not have.
    bool setActiveLayer(SectionKind layer);
    [[nodiscard]] std::int16_t tileId() const { return tileId_; }
    void setTileId(std::int16_t id);

    // A locked layer refuses every tile edit until unlocked.
    [[nodiscard]] bool isLayerLocked(SectionKind layer) const;
    void setLayerLocked(SectionKind layer, bool locked);
    // Shows only the active tile layer while on; restores the previous
    // visibility when turned off.
    [[nodiscard]] bool isIsolated() const { return isolated_.has_value(); }
    void setIsolated(bool isolated);

    // Asked before an edit that changes more than broadEditCells cells.
    // Unset means "apply".
    std::function<bool(const BroadEditPreview &)> confirmBroadEdit;

    // The single mutation entry point for every tool, panel and command.
    // Returns false and reports why when the document refuses the change.
    bool applyTransaction(Transaction transaction);
    // The same with the expert policy (see EditPolicy): for confirmed
    // experimental edits only.
    bool applyExpertTransaction(Transaction transaction);
    // Makes the current bytes equal to `wanted` (same length) as one undo
    // step; the document's own validation applies, so protected ranges and
    // read-only documents refuse. False when nothing differs or it fails.
    bool replaceBytes(std::span<const std::byte> wanted, const std::string &label);
    bool undo();
    bool redo();
    // Call after the file was saved or otherwise changed outside apply().
    void notifyDocumentChanged();
    // Replaces the document with a freshly loaded file (Revert).
    void replaceFile(std::unique_ptr<DocumentFile> file);

    // Tool operations, also reachable without the mouse. Each is one undo
    // step (pencil/eraser strokes merge by key) and edits only the active
    // layer, inside the selection when there is one.
    bool pencilAt(CellPos cell, std::uint64_t mergeKey);
    bool paintStroke(std::span<const CellPos> cells, std::int16_t value, const std::string &label,
                     std::uint64_t mergeKey);
    bool pickAt(CellPos cell);
    bool drawLine(CellPos from, CellPos to);
    bool drawRectangle(CellPos first, CellPos second);
    bool fillAt(CellPos cell);

    // Header edits. Each is one undo step.
    bool applyMetadataEdit(const Metadata &metadata);
    // Start edited by the Start tool: 0..3.
    [[nodiscard]] std::size_t activeStart() const { return activeStart_; }
    void setActiveStart(std::size_t index);
    // As in the games' editors: a click on the cell that already holds the
    // start toggles its direction; any other cell moves it there.
    bool placeStartAt(CellPos cell);
    bool copyActiveStartToAll();

    // Adaptive brush. The brush is a family id of the chosen profile, or
    // one of the two special brushes below. One stroke is one undo step.
    static constexpr const char *adaptiveTileBrush = "@tile";   // the raw tile ID
    static constexpr const char *adaptiveEraseBrush = "@erase"; // -1
    [[nodiscard]] std::string adaptiveBrush() const { return adaptiveBrush_; }
    // User-written border rules (experimental editing); brush ids
    // "custom:<index>" refer to them.
    static constexpr const char *customBrushPrefix = "custom:";
    void setCustomBorderRules(std::shared_ptr<const std::vector<CustomBorderRule>> rules);
    [[nodiscard]] const CustomBorderRule *customBorderRule() const;
    void setAdaptiveBrush(const std::string &id);
    // Value the current brush writes; nullopt when the brush is a family
    // the chosen profile does not have.
    [[nodiscard]] std::optional<std::int16_t> adaptiveValue() const;
    bool adaptiveAt(std::span<const CellPos> cells, std::uint64_t mergeKey);
    // Cells an adaptive click on `cell` would change right now: the cell
    // itself first, then cells outside it.
    [[nodiscard]] AdaptiveResult previewAdaptive(CellPos cell) const;
    // Replaces the source of random looks (tests use a fixed one).
    void setVariantSource(std::unique_ptr<VariantSource> variants);

    // Objects. Every command is one undo step through the core operations.
    [[nodiscard]] std::optional<std::size_t> selectedSlot() const { return selectedSlot_; }
    void setSelectedSlot(std::optional<std::size_t> slot);
    // Preset used by the place tool; nullptr until one is chosen or when the
    // profile has no such preset.
    [[nodiscard]] const ObjectPreset *placePreset() const;
    void setPlacePreset(const std::string &id, std::optional<std::int16_t> picture = {},
                        std::optional<std::int16_t> channel = {});
    [[nodiscard]] auto placePicture() const { return placePicture_; }
    [[nodiscard]] auto placeChannel() const { return placeChannel_; }
    // True when the record is active and its type has a verified preset for
    // the chosen profile, so its fields may be edited.
    [[nodiscard]] bool canEditObject(std::size_t slot) const;
    // True when the record is active; deleting needs no type knowledge.
    [[nodiscard]] bool canDeleteObject(std::size_t slot) const;
    std::optional<std::size_t> createObjectAt(CellPos cell, std::optional<CellPos> pathEnd);
    bool deleteSelectedObject();
    bool duplicateSelectedObject();
    // Moves the whole object (static relocation or path translation).
    bool moveSelectedObject(Point delta);
    bool moveSelectedStart(Point position);
    bool moveSelectedEnd(Point position);
    // Exact numeric edits of the fields the editor offers: durations,
    // waits, positions, channel and icon.
    bool setObjectNumber(std::size_t slot, ObjectField field, std::int16_t value);
    bool setObjectPosition(std::size_t slot, ObjectField field, Point value);
    [[nodiscard]] static bool isEditableObjectField(ObjectField field);
    // Display name of a stored type under the tab's profile.
    [[nodiscard]] std::string objectTypeText(std::int16_t type) const;

    // Selection.
    [[nodiscard]] const CellMask &selection() const { return selection_; }
    void setSelection(const CellMask &mask);
    void selectAll();
    void selectNone();
    void invertSelection();
    // Selects the active layer's cells storing the value.
    std::size_t selectValue(std::int16_t value);

    // Clipboard and selection commands.
    // Dragging from inside a selection moves both layers and its anchored entities.
    bool moveSection(CellPos from, CellPos to);
    bool copySelection();
    bool cutSelection();
    // Pastes with the patch's top-left at the cursor cell.
    bool paste();
    [[nodiscard]] bool canPaste() const;
    bool deleteSelection();
    bool fillSelection();
    bool replaceInSelection(std::int16_t from, std::int16_t to);
    // Cells of `layer` holding `from`, anywhere in the world (0 when the
    // tab is read-only or that layer is locked).
    [[nodiscard]] std::size_t countValue(SectionKind layer, std::int16_t from) const;
    // Replaces every `from` in `layer` as one undo step, whatever the
    // selection and without the broad-edit question (the caller asked).
    bool replaceEverywhere(SectionKind layer, std::int16_t from, std::int16_t to,
                           const std::string &label);
    // The selection's bounding box as a stamp; nullopt without a selection.
    [[nodiscard]] std::optional<Stamp> stampFromSelection(const std::string &name,
                                                          bool withObjects) const;
    // Places a stamp with its top-left at a cell as one undo step.
    bool placeStampAt(const Stamp &stamp, CellPos at);
    // Arms a stamp: the cells it would touch follow the pointer (or the
    // keyboard cursor) on the canvas, a click or Enter places it there and
    // Esc gives it up. It stays armed when a placement is refused. False,
    // with a status message, when this tab cannot take the stamp at all.
    bool beginStampPlacement(Stamp stamp);
    void cancelStampPlacement();
    [[nodiscard]] const Stamp *pendingStamp() const {
        return pendingStamp_ ? &*pendingStamp_ : nullptr;
    }
    // Slots of active objects whose start lies in the selection.
    [[nodiscard]] std::vector<std::size_t> objectsInSelection() const;
    // Aligns or distributes them as one undo step.
    bool alignSelectedObjects(AlignMode mode);
    bool flipSelection(bool horizontally);

    // Applies a World Doctor proposal as one named undo step.
    bool applyFix(const DoctorFix &fix);

    // Offsets the user marked in the binary inspector (view state only).
    [[nodiscard]] const std::vector<std::size_t> &bookmarks() const { return bookmarks_; }
    void toggleBookmark(std::size_t offset);

    // Human-readable description of what is stored at a cell.
    [[nodiscard]] std::string describeCell(CellPos cell) const;

public:
    // The tab now holds a different WorldDocument object (Revert or reload):
    // anything keeping a pointer to the old one must drop it. Emitted before
    // documentChanged.
    Signal<> documentReplaced;
    // Bytes, history or modified state changed.
    Signal<> documentChanged;
    Signal<> profileChanged;
    Signal<> toolStateChanged;
    Signal<> selectionChanged;
    Signal<> objectSelectionChanged;
    Signal<const std::string &> statusMessage;

    // Puts the keyboard to the map.
    void setFocus() { canvas_->requestFocus(); }

private:
    bool applyWithPolicy(Transaction transaction, EditPolicy policy);
    void updateBanner();
    // Checks writability and the layer lock for a tile edit.
    bool canEditActiveLayer();
    [[nodiscard]] const CellMask *limit() const;
    // Applies the builder's pending changes, asking first when broad.
    bool commit(EditBuilder &builder, std::size_t cellsChanged, const std::string &label,
                std::uint64_t mergeKey = 0, bool confirmOverwrite = false);
    void onToolPressed(CellPos cell);
    void showStampGhost(CellPos at);
    void endStampPlacement();
    void onToolDragged(CellPos cell);
    void onToolReleased();
    bool requireWritable();
    bool applyObjectEdit(EditBuilder &builder, const std::string &label);
    void reportObjectError(ObjectOpError error);

    std::unique_ptr<DocumentFile> file_;
    GameProfile profile_ = GameProfile::unknown;
    Tool tool_ = Tool::browse;
    SectionKind activeLayer_ = SectionKind::foreground;
    std::int16_t tileId_ = 0;
    std::size_t activeStart_ = 0;
    bool foregroundLocked_ = false;
    bool bigDecorLocked_ = false;
    std::optional<RenderOptions> isolated_;
    struct SectionDestination {
        CellMask cells;
        CellMask overwritten;
        bool outside = false;
        std::vector<std::size_t> objects;
        std::optional<std::size_t> invalidPath;
    };
    SectionDestination sectionDestination(CellPos from, CellPos to) const;
    void cancelSectionDrag();
    void inspectAt(Pixel pixel);
    bool movingSection_ = false;
    CellMask selection_;
    std::uint64_t gestureKey_ = 0;
    std::uint64_t nextGestureKey_ = 1;
    std::optional<CellPos> gestureStart_;
    std::optional<CellPos> gestureLast_;
    std::optional<std::size_t> selectedSlot_;
    std::optional<CellPos> inspectedObjectCell_;
    std::string placePresetId_;
    std::optional<std::int16_t> placePicture_;
    std::optional<std::int16_t> placeChannel_;
    std::vector<std::size_t> bookmarks_;
    std::string adaptiveBrush_ = adaptiveTileBrush;
    std::shared_ptr<const std::vector<CustomBorderRule>> customRules_;
    std::unique_ptr<VariantSource> variants_;
    enum class Grab { none, body, end };
    Grab grab_ = Grab::none;
    std::optional<Stamp> pendingStamp_;
    // Where the armed stamp's outline is shown: the cell the pointer or the
    // keyboard cursor moved to last.
    CellPos stampGhostAt_{0, 0};
    std::unique_ptr<ui::PopupMenu> menu_;
    ui::Label *banner_ = nullptr;
    WorldCanvas *canvas_ = nullptr;
};

[[nodiscard]] std::string editErrorText(const EditFailure &failure);
[[nodiscard]] std::string profileDisplayName(GameProfile profile);
[[nodiscard]] std::string layerDisplayName(SectionKind layer);

} // namespace eggbert
