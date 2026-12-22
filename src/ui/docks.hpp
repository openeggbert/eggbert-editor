// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "CNAUI/util/Subscription.hpp"

#include "base/signal.hpp"
#include "ui/action.hpp"
#include "ui/containers.hpp"

namespace eggbert::ui {

class DockArea;

enum class Side { left, right, top, bottom };

// A panel that can be shown at any side of the window, share its place with
// others as tabs, or float in a window of its own.
class Dock {
public:
    ~Dock();
    Dock(const Dock &) = delete;
    Dock &operator=(const Dock &) = delete;

    [[nodiscard]] const std::string &objectName() const { return name_; }
    [[nodiscard]] const std::string &windowTitle() const { return title_; }
    [[nodiscard]] Node *widget() const { return content_.get(); }
    // Shows and hides the dock; for the menu of the window.
    [[nodiscard]] Action *toggleViewAction() { return &toggle_; }

    void setVisible(bool visible);
    void show() { setVisible(true); }
    void hide() { setVisible(false); }
    // Not closed; it may be behind another tab.
    [[nodiscard]] bool isOpen() const { return open_; }
    [[nodiscard]] bool isHidden() const { return !open_; }
    // Really to be seen: open and the front one of its tabs.
    [[nodiscard]] bool isVisible() const;
    // Before the other tabs of its place.
    void raise();
    void setFloating(bool floating);
    [[nodiscard]] bool isFloating() const { return floating_; }

    // It came into view or went out of it.
    Signal<bool> visibilityChanged;

private:
    friend class DockArea;
    class Panel;
    class Window;
    class Shade;
    Dock(DockArea &area, std::string name, std::string title, NodePtr content);
    DockArea &area_;
    std::string name_, title_;
    NodePtr content_;
    Action toggle_;
    std::shared_ptr<Panel> panel_;
    std::unique_ptr<Window> window_; // while it floats and is shown
    std::unique_ptr<Shade> shade_;   // while it is dragged beyond the main window
    double leastWidth_ = 0, leastHeight_ = 0; // of the content
    bool open_ = true;
    bool floating_ = false;
    bool seen_ = false;
    bool dragged_ = false; // from its side: it floats within the main window until dropped
    // Where it floats, counted from the dock area, also outside of it.
    [[nodiscard]] Area where() const;
    void moveTo(double x, double y);
    void resize(double width, double height);
    // Shows it also beyond the main window while it is dragged from its side.
    void arrangeShade();
    Area place_{0, 0, 0, 0};
};

// The middle of a window with docks around it. Those at the top and at the
// bottom take the whole width.
class DockArea : public Widget<Region> {
public:
    DockArea();
    ~DockArea() override;

    template <typename T>
    T *setCentralWidget(std::shared_ptr<T> centre) {
        place(centre);
        return centre.get();
    }
    Dock *addDock(const std::string &name, const std::string &title, NodePtr content, Side side);
    // Moves a dock behind the tabs of another one.
    void tabify(Dock *with, Dock *dock);
    [[nodiscard]] std::vector<Dock *> tabified(const Dock *dock) const;
    [[nodiscard]] Side sideOf(const Dock *dock) const;
    void moveTo(Dock *dock, Side side);
    // How wide or high the docks of a side are.
    void setExtent(Side side, double extent);
    [[nodiscard]] double extent(Side side) const { return sides_[index(side)].extent; }
    [[nodiscard]] std::vector<Dock *> docks() const;
    [[nodiscard]] Dock *dock(const std::string &name) const;

    // Where all docks are, as text for the settings.
    [[nodiscard]] std::string saveState() const;
    bool restoreState(const std::string &state);

    // The menu that shows and hides the docks, at a place within the node.
    void showMenu(Node &node, double x, double y);
    // Adds to that menu.
    std::function<void(PopupMenu &)> extendMenu;

    // Moves a floating dock as the user would, by its title: to a place
    // within the area. Without `finish` only the target is shown.
    void drag(Dock *dock, double x, double y, bool finish);

protected:
    void layoutChildren() override;
    [[nodiscard]] double computePrefWidth(double) const override { return 800; }
    [[nodiscard]] double computePrefHeight(double) const override { return 600; }
    [[nodiscard]] double computeMinWidth(double) const override { return 100; }
    [[nodiscard]] double computeMinHeight(double) const override { return 100; }

private:
    friend class Dock;
    class Tabs;
    class Handle;
    // Docks that share a place; one of them is in front.
    struct Group {
        std::vector<Dock *> docks;
        Dock *front = nullptr;
        double weight = 1;
        std::shared_ptr<Tabs> tabs;
        Area area;
    };
    struct Place {
        double extent = 260;
        std::vector<std::unique_ptr<Group>> groups;
        std::vector<std::shared_ptr<Handle>> handles; // the first moves the extent
        Area area;
    };
    struct Target {
        Area area;
        Group *group = nullptr; // to become one of its tabs
        std::optional<Side> side;
        std::size_t at = 0; // before this group of the side
    };
    [[nodiscard]] static std::size_t index(Side side) { return static_cast<std::size_t>(side); }
    void place(const NodePtr &centre);
    [[nodiscard]] Group *groupOf(const Dock *dock) const;
    void take(Dock *dock);
    void insert(Dock *dock, Side side, std::size_t at);
    void drop(Dock *dock, const Target &target);
    [[nodiscard]] std::optional<Target> targetAt(const Dock *dock, double x, double y) const;
    void changed();
    // Gives the floating docks their windows and takes back the others.
    void arrangeWindows();
    void arrangeWindowsSoon();
    // The least extent of a side at which its docks can be used.
    [[nodiscard]] double needed(Side side) const;
    void tellSeen();
    void moveHandle(Side side, std::size_t at, double x, double y);

    std::vector<std::unique_ptr<Dock>> docks_;
    Place sides_[4];
    NodePtr centre_;
    std::shared_ptr<Region> target_;
    std::unique_ptr<PopupMenu> menu_;
    bool layingOut_ = false;
    cnaui::util::ScopedSubscription later_; // to arrange the windows
};

} // namespace eggbert::ui
