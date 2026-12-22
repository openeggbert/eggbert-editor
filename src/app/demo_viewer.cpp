// SPDX-License-Identifier: GPL-3.0-only
#include "demo_viewer.hpp"

#include <algorithm>
#include <cmath>

#include "CNAUI/scene/canvas/GraphicsContext.hpp"

#include "app/core_texts.hpp"
#include "app/drawing.hpp"
#include "base/files.hpp"
#include "base/text.hpp"
#include "base/translation.hpp"
#include "ui/containers.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "ui/theme.hpp"
#include "ui/tree_box.hpp"
#include "world/installation.hpp"

namespace eggbert {

namespace {

Phrase tr(std::string_view text, int count = -1) {
    return translate("eggbert::DemoViewer", text, count);
}

constexpr int rowHeight = 22;
constexpr int rowGap = 4;
constexpr int topMargin = 6;
constexpr int rightMargin = 8;
// Demo files are small; this bounds what is read before it is checked.
constexpr std::int64_t maximumFileBytes = 1024 * 1024;

} // namespace

std::string demoKeyLabel(std::size_t key) {
    switch (key) {
    case 0:
        return tr("Left");
    case 1:
        return tr("Right");
    case 2:
        return tr("Up");
    case 3:
        return tr("Down");
    case 4:
        return tr("Jump");
    case 5:
        return tr("Fire");
    default:
        return {};
    }
}

std::string demoInputLabel(std::int16_t input) {
    StringList names;
    for (std::size_t key = 0; key < demoKeyCount; ++key) {
        if ((input & (1 << key)) != 0) {
            names << demoKeyLabel(key);
        }
    }
    return names.empty() ? tr("no key") : names.join(" + ");
}

std::string demoDuration(int steps) {
    const auto tenths = (static_cast<long long>(steps) * demoStepMilliseconds + 50) / 100;
    return tr("about %1 s").arg(text::fixed(static_cast<double>(tenths) / 10.0, 1));
}

DemoTimeline::DemoTimeline(const DemoRecording &recording) : recording_(recording) {
    setFocusTraversable(true);
    setAccessibleName(
        tr("Timeline of the keys held") + ". " +
        tr("One row per key; the arrow keys move the step whose keys are named below."));
    addEventHandler(MouseEvent::MOUSE_PRESSED, [this](MouseEvent &event) {
        requestFocus();
        pointed(event);
    });
    addEventHandler(MouseEvent::MOUSE_MOVED, [this](MouseEvent &event) { pointed(event); });
    addEventHandler(MouseEvent::MOUSE_DRAGGED, [this](MouseEvent &event) { pointed(event); });
    addEventHandler(KeyEvent::KEY_PRESSED, [this](KeyEvent &event) { keyPressed(event); });
    focusedProperty().subscribe([this](const bool &, const bool &) { update(); });
}

double DemoTimeline::computePrefHeight(double) const {
    return topMargin * 2 + static_cast<int>(demoKeyCount) * (rowHeight + rowGap);
}

int DemoTimeline::axisLeft() const {
    int widest = 0;
    for (std::size_t key = 0; key < demoKeyCount; ++key) {
        widest = std::max(widest, static_cast<int>(std::ceil(ui::textWidth(demoKeyLabel(key)))));
    }
    return widest + 16;
}

int DemoTimeline::axisWidth() const { return std::max(1, static_cast<int>(viewWidth()) - axisLeft() - rightMargin); }

int DemoTimeline::xOfStep(int step) const {
    const auto last = std::max(1, recording_.lastTime());
    return axisLeft() + static_cast<int>(static_cast<long long>(step) * axisWidth() / last);
}

int DemoTimeline::stepAt(double x) const {
    if (x < axisLeft() || x >= axisLeft() + axisWidth()) {
        return -1;
    }
    const auto last = std::max(1, recording_.lastTime());
    return static_cast<int>(std::floor((x - axisLeft()) * last / axisWidth()));
}

Box DemoTimeline::rowRect(std::size_t key) const {
    return {axisLeft(), topMargin + static_cast<int>(key) * (rowHeight + rowGap), axisWidth(),
            rowHeight};
}

void DemoTimeline::setCursorStep(int step) {
    step = std::clamp(step, 0, recording_.lastTime());
    if (step == cursor_) {
        return;
    }
    cursor_ = step;
    update();
    cursorStepChanged(cursor_);
}

void DemoTimeline::paint(GraphicsContext &graphics, double width, double height) {
    const Drawing drawing(graphics);
    const auto &colours = palette();
    drawing.fill(Area(0, 0, width, height), colours.window);
    graphics.setTextAlign(cnaui::scene::text::TextAlignment::RIGHT);
    graphics.setTextBaseline(cnaui::geometry::VPos::CENTER);
    for (std::size_t key = 0; key < demoKeyCount; ++key) {
        const auto row = rowRect(key);
        graphics.setFill(cnaui::scene::paint::Color(colours.text));
        graphics.fillText(demoKeyLabel(key), axisLeft() - 8, row.y + row.height / 2.0);
        drawing.fill(row, colours.base);
        for (const auto &interval : recording_.held(key)) {
            const auto left = xOfStep(interval.from);
            // Even the shortest press stays visible.
            const auto right = std::max(left + 1, xOfStep(interval.to));
            drawing.fill(Box{left, row.y + 3, right - left, row.height - 6}, colours.highlight);
        }
        drawing.frame(row, 1, colours.border);
    }
    const auto top = topMargin - 3;
    drawing.fill(Box{xOfStep(cursor_), top, isFocused() ? 2 : 1,
                     rowRect(demoKeyCount - 1).bottom() + 3 - top},
                 colours.text);
}

void DemoTimeline::pointed(MouseEvent &event) {
    if (const auto step = stepAt(event.getX()); step >= 0) {
        setCursorStep(step);
    }
}

void DemoTimeline::keyPressed(KeyEvent &event) {
    const auto page = std::max(1, recording_.lastTime() / 20);
    switch (event.getCode()) {
    case KeyCode::LEFT:
        setCursorStep(cursor_ - 1);
        break;
    case KeyCode::RIGHT:
        setCursorStep(cursor_ + 1);
        break;
    case KeyCode::PAGE_UP:
        setCursorStep(cursor_ - page);
        break;
    case KeyCode::PAGE_DOWN:
        setCursorStep(cursor_ + page);
        break;
    case KeyCode::HOME:
        setCursorStep(0);
        break;
    case KeyCode::END:
        setCursorStep(recording_.lastTime());
        break;
    default:
        return;
    }
    event.consume();
}

std::unique_ptr<DemoViewer> DemoViewer::open(const std::string &path, ui::Window *owner,
                                             std::string *error) {
    const auto bytes = files::read(path, maximumFileBytes);
    if (!bytes) {
        if (error != nullptr) {
            *error = tr("%1 could not be read.").arg(path);
        }
        return nullptr;
    }
    auto recording = DemoRecording::parse(bytesOf(*bytes));
    if (!recording) {
        if (error != nullptr) {
            *error = tr("%1 is not a demo recording. %2")
                         .arg(path, coreText(recording.error()));
        }
        return nullptr;
    }
    return std::unique_ptr<DemoViewer>(new DemoViewer(path, std::move(*recording), owner));
}

DemoViewer::DemoViewer(const std::string &path, DemoRecording recording, ui::Window *owner)
    : ui::Dialog(owner), path_(path), recording_(std::move(recording)) {
    const auto fileName = files::name(path);
    setWindowTitle(tr("Demo Recording - %1").arg(fileName));

    auto *column = layout();
    summary_ = column->make<ui::Label>(tr("%1 recorded event(s) over %2 game step(s), %3 at the games' normal "
                             "speed. The file is only read, never changed.")
                              .arg(recording_.events.size())
                              .arg(recording_.lastTime())
                              .arg(demoDuration(recording_.lastTime())));
    summary_->setWordWrap(true);

    // The games replay demo NNN on world NNN of the same folder.
    const auto name = classifyDataFileName(fileName);
    worldLabel_ = column->make<ui::Label>();
    worldLabel_->setWordWrap(true);
    const auto openWorld = std::make_shared<ui::Button>();
    openWorld_ = openWorld.get();
    if (name.kind == DataFileKind::demoRecording) {
        const auto wanted = worldSlotFileName({false, 0, name.number});
        const auto folder = files::parent(path);
        for (const auto &candidate : files::list(folder, files::Kind::files)) {
            if (!wanted.empty() && text::equalsIgnoringCase(candidate, wanted)) {
                worldPath_ = files::join(folder, candidate);
                break;
            }
        }
        worldLabel_->setText(worldPath_.empty()
                                 ? tr("The games replay it on world %1; no file for that world "
                                      "is in this folder.")
                                       .arg(name.number)
                                 : tr("The games replay it on world %1.").arg(name.number));
        openWorld_->setText(tr("&Open World %1").arg(name.number));
    } else {
        worldLabel_->setText(tr("The file name is not one the games use (demo and three "
                                "digits), so the world it belongs to is not known."));
        openWorld_->setText(tr("&Open World"));
    }
    openWorld_->setEnabled(!worldPath_.empty());
    openWorld_->clicked.connect([this] {
        if (openWorldFile && !worldPath_.empty()) {
            openWorldFile(worldPath_);
        }
    });

    timeline_ = column->make<DemoTimeline>(recording_);
    cursorLabel_ = column->make<ui::Label>();
    timeline_->cursorStepChanged.connect([this](int step) { describeCursor(step); });
    describeCursor(0);

    keys_ = column->makeStretched<ui::TreeBox>();
    keys_->setAccessibleName(tr("Keys of the recording"));
    keys_->setHeaderLabels({tr("Key"), tr("Pressed"), tr("Held")});
    keys_->setFlat(true);
    const auto presses = recording_.presses();
    const auto steps = recording_.heldSteps();
    for (std::size_t key = 0; key < demoKeyCount; ++key) {
        keys_->addItem({demoKeyLabel(key), tr("%1 time(s)").arg(presses[key]),
                        tr("%1 step(s), %2")
                            .arg(steps[key])
                            .arg(demoDuration(static_cast<int>(steps[key])))});
    }
    keys_->setColumnModes(ui::TreeBox::Width::contents);
    keys_->setColumnMode(2, ui::TreeBox::Width::rest);

    auto *note = column->make<ui::Label>(tr("A recording holds the keys the player held, not where the "
                               "player was: a path through the world cannot be drawn from it."));
    note->setWordWrap(true);
    column->make<ui::Row>()->add(openWorld);
    resize(720, 520);
}

void DemoViewer::describeCursor(int step) {
    cursorLabel_->setText(tr("Step %1 (%2): %3")
                              .arg(step)
                              .arg(demoDuration(step), demoInputLabel(recording_.inputAt(step))));
}

} // namespace eggbert
