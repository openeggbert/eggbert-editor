// SPDX-License-Identifier: GPL-3.0-only
#pragma once


#include <functional>

#include "base/signal.hpp"
#include "ui/controls.hpp"
#include "ui/dialog.hpp"
#include "ui/painted.hpp"
#include "ui/tree_box.hpp"
#include "world/demo_recording.hpp"

namespace eggbert {

// The keys of a demo recording over time: one row per key, a bar for every
// stretch the key is held. Moving the pointer (or the arrow keys) over it
// names the step and the keys held there.
class DemoTimeline final : public ui::Painted {
public:
    explicit DemoTimeline(const DemoRecording &recording);

    // The step under a widget x coordinate, or -1 outside the time axis.
    [[nodiscard]] int stepAt(double x) const;
    // Left edge of a step on the time axis.
    [[nodiscard]] int xOfStep(int step) const;
    // The row of a key, in widget coordinates.
    [[nodiscard]] Box rowRect(std::size_t key) const;
    [[nodiscard]] int cursorStep() const { return cursor_; }
    // Clamped to the recording.
    void setCursorStep(int step);

public:
    Signal<int> cursorStepChanged;

protected:
    void paint(GraphicsContext &graphics, double width, double height) override;
    [[nodiscard]] double computePrefWidth(double) const override { return 640; }
    [[nodiscard]] double computePrefHeight(double) const override;
    [[nodiscard]] double computeMinHeight(double) const override { return computePrefHeight(-1); }

private:
    void pointed(MouseEvent &event);
    void keyPressed(KeyEvent &event);
    [[nodiscard]] int axisLeft() const;
    [[nodiscard]] int axisWidth() const;

    const DemoRecording &recording_;
    int cursor_ = 0;
};

// A read-only window for one demo recording of the games: what it holds,
// the timeline of keys, and the world it is replayed on. Recordings hold
// keys, not positions, so no path through the world is shown.
class DemoViewer final : public ui::Dialog {
public:
    // Null, with `error` set, when the file is not a recording.
    static std::unique_ptr<DemoViewer> open(const std::string &path, ui::Window *owner,
                                            std::string *error);

    [[nodiscard]] const std::string &path() const { return path_; }
    [[nodiscard]] const DemoRecording &recording() const { return recording_; }
    [[nodiscard]] DemoTimeline *timeline() const { return timeline_; }
    [[nodiscard]] ui::Label *summaryLabel() const { return summary_; }
    [[nodiscard]] ui::Label *cursorLabel() const { return cursorLabel_; }
    [[nodiscard]] ui::Label *worldLabel() const { return worldLabel_; }
    [[nodiscard]] ui::TreeBox *keyTable() const { return keys_; }
    [[nodiscard]] ui::Button *openWorldButton() const { return openWorld_; }
    // The world file beside the recording the games replay it on; empty
    // when the recording's name has no number or no such file exists.
    [[nodiscard]] const std::string &worldPath() const { return worldPath_; }

    // Called with `worldPath()` by the Open World button.
    std::function<void(const std::string &)> openWorldFile;

private:
    DemoViewer(const std::string &path, DemoRecording recording, ui::Window *owner);
    void describeCursor(int step);

    std::string path_;
    DemoRecording recording_;
    std::string worldPath_;
    DemoTimeline *timeline_ = nullptr;
    ui::Label *summary_ = nullptr;
    ui::Label *cursorLabel_ = nullptr;
    ui::Label *worldLabel_ = nullptr;
    ui::TreeBox *keys_ = nullptr;
    ui::Button *openWorld_ = nullptr;
};

// "about 40 s" for a number of game steps at the games' normal speed.
[[nodiscard]] std::string demoDuration(int steps);
// Translated name of a key (bit 0..5) and of a set of keys.
[[nodiscard]] std::string demoKeyLabel(std::size_t key);
[[nodiscard]] std::string demoInputLabel(std::int16_t input);

} // namespace eggbert
