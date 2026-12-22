// SPDX-License-Identifier: GPL-3.0-only
#include "ui/docks.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "CNAUI/detail/UiThread.hpp"
#include "CNAUI/scene/SnapshotParameters.hpp"
#include "CNAUI/scene/image/ImageView.hpp"
#include "CNAUI/scene/image/WritableImage.hpp"
#include "CNAUI/scene/input/InputEvents.hpp"
#include "CNAUI/scene/shape/Rectangle.hpp"
#include "CNAUI/scene/transform/Transform.hpp"
#include "CNAUI/stage/PopupWindow.hpp"
#include "CNAUI/stage/Screen.hpp"

#include "base/text.hpp"
#include "base/translation.hpp"
#include "ui/dialog.hpp"
#include "ui/theme.hpp"

namespace eggbert::ui {

using cnaui::geometry::Point2D;
using cnaui::scene::input::KeyEvent;
using cnaui::scene::input::MouseButton;
using cnaui::scene::input::MouseEvent;

namespace {

constexpr double grip = 5;     // between parts that can be resized
constexpr double least = 60;   // of a dock along its side
constexpr double titleHeight = 24;

Phrase tr(std::string_view text) {
    return translate("QDockWidget", text);
}

constexpr const char *sideNames[] = {"left", "right", "top", "bottom"};

bool isUpright(Side side) { // its docks are one below the other
    return side == Side::left || side == Side::right;
}

} // namespace

// ---- What is seen of a dock: the title bar and the contents

class Dock::Panel final : public Widget<Region> {
public:
    explicit Panel(Dock &dock) : dock_(dock), title_(std::make_shared<Row>()) {
        setObjectName(dock.name_ + "Panel");
        title_->getStyleClass().add("dock-title");
        title_->setSpacing(2);
        title_->setContentsMargins(6, 0, 2, 0);
        auto *label = title_->makeStretched<Label>(dock.title_);
        label->setMouseTransparent(true);
        const auto button = [&](const char *sign, const char *name, const char *hint) {
            auto *made = title_->make<Button>(sign);
            made->setObjectName(dock.name_ + name);
            made->setToolTip(tr(hint));
            made->setFocusTraversable(false);
            made->getStyleClass().add("flat-button");
            made->setStyle("-fx-padding: 0 5 0 5;");
            return made;
        };
        button("❐", "Float", "Undocks and re-attaches the dock widget")->clicked.connect([this] {
            dock_.setFloating(!dock_.isFloating());
        });
        button("✕", "Close", "Closes the dock widget")->clicked.connect([this] { dock_.hide(); });
        getChildren().add(title_);
        getChildren().add(dock.content_);
        // The panel hides what is larger than itself.
        cutter_ = std::make_shared<cnaui::scene::shape::Rectangle>();
        setClip(cutter_);
        listenToTitle();
        listenToEdges();
    }

protected:
    void layoutChildren() override {
        const auto inner = getInsets();
        const double left = inner.getLeft(), top = inner.getTop();
        const double width = std::max(0.0, getWidth() - left - inner.getRight());
        const double height = std::max(0.0, getHeight() - top - inner.getBottom());
        title_->resizeRelocate(left, top, width, titleHeight);
        dock_.content_->relocate(left, top + titleHeight);
        dock_.content_->resize(width, std::max(0.0, height - titleHeight));
        // One that is dragged above the others has a shadow around it.
        const double around = dock_.dragged_ ? 20 : 0;
        cutter_->setX(-around);
        cutter_->setY(-around);
        cutter_->setWidth(getWidth() + 2 * around);
        cutter_->setHeight(getHeight() + 2 * around);
    }

private:
    // The panel may be in another window than the area.
    [[nodiscard]] Point2D inArea(const MouseEvent &event) const {
        return dock_.area_.screenToLocal(event.getScreenX(), event.getScreenY());
    }
    void listenToTitle() {
        title_->addEventHandler(MouseEvent::MOUSE_PRESSED, [this](MouseEvent &event) {
            event.consume();
            dock_.raise();
            const auto at = inArea(event);
            pressed_ = at;
            holding_ = event.getButton() == MouseButton::PRIMARY;
            dragging_ = false;
            if (event.getButton() == MouseButton::SECONDARY) {
                dock_.area_.showMenu(*this, event.getX(), event.getY());
            }
        });
        title_->addEventHandler(MouseEvent::MOUSE_DRAGGED, [this](MouseEvent &event) {
            event.consume();
            const auto at = inArea(event);
            if (!holding_) {
                return;
            }
            if (!dragging_) {
                if (std::hypot(at.getX() - pressed_.getX(), at.getY() - pressed_.getY()) < 8) {
                    return;
                }
                dragging_ = true;
                if (!dock_.floating_) {
                    const double width = std::max(220.0, getWidth());
                    const double height = std::max(160.0, std::min(getHeight(), 420.0));
                    dock_.place_ = {at.getX() - std::min(width / 2, 80.0), at.getY() - 10, width, height};
                    dock_.dragged_ = true;
                    dock_.setFloating(true);
                }
                const auto place = dock_.where();
                // One that floats already is held where it was pressed.
                const auto held = dock_.window_ ? pressed_ : at;
                grabbed_ = {held.getX() - place.x, held.getY() - place.y};
            }
            dock_.moveTo(at.getX() - grabbed_.getX(), at.getY() - grabbed_.getY());
            dock_.area_.drag(&dock_, at.getX(), at.getY(), false);
        });
        title_->addEventHandler(MouseEvent::MOUSE_RELEASED, [this](MouseEvent &event) {
            event.consume();
            holding_ = false;
            if (std::exchange(dragging_, false)) {
                const auto at = inArea(event);
                dock_.dragged_ = false;
                dock_.arrangeShade();
                dock_.area_.drag(&dock_, at.getX(), at.getY(), true);
                dock_.area_.changed();
            }
        });
        title_->addEventHandler(MouseEvent::MOUSE_CLICKED, [this](MouseEvent &event) {
            if (event.getButton() == MouseButton::PRIMARY && event.getClickCount() == 2) {
                dock_.setFloating(!dock_.isFloating());
            }
        });
    }
    // A floating panel is resized at its right and lower edge.
    void listenToEdges() {
        const auto edges = [this](const MouseEvent &event) {
            return std::pair(dock_.floating_ && event.getX() >= getWidth() - 6,
                             dock_.floating_ && event.getY() >= getHeight() - 6);
        };
        addEventHandler(MouseEvent::MOUSE_MOVED, [this, edges](MouseEvent &event) {
            using cnaui::scene::Cursor;
            const auto [right, below] = edges(event);
            setCursor(right && below ? Cursor::SE_RESIZE
                      : right        ? Cursor::H_RESIZE
                      : below        ? Cursor::V_RESIZE
                                     : Cursor::DEFAULT);
        });
        addEventHandler(MouseEvent::MOUSE_PRESSED, [this, edges](MouseEvent &event) {
            resizing_ = edges(event);
        });
        addEventHandler(MouseEvent::MOUSE_DRAGGED, [this](MouseEvent &event) {
            if (resizing_.first || resizing_.second) {
                const auto place = dock_.where();
                dock_.resize(resizing_.first ? std::max(140.0, event.getX() + 2) : place.width,
                             resizing_.second ? std::max(80.0, event.getY() + 2) : place.height);
            }
        });
        addEventHandler(MouseEvent::MOUSE_RELEASED, [this](MouseEvent &) { resizing_ = {}; });
    }

    Dock &dock_;
    std::shared_ptr<Row> title_;
    std::shared_ptr<cnaui::scene::shape::Rectangle> cutter_;
    cnaui::geometry::Point2D pressed_, grabbed_;
    bool holding_ = false, dragging_ = false;
    std::pair<bool, bool> resizing_;
};

// ---- The window of a dock that floats

class Dock::Window final {
public:
    explicit Window(Dock &dock) : dock_(dock) {
        auto *owner = dock.area_.getScene()->getWindow();
        const auto scene = std::make_shared<cnaui::scene::Scene>(dock.panel_);
        dress(scene);
        // The commands of the main window can be used from here as well.
        scene->addEventHandler(KeyEvent::KEY_PRESSED, [this](KeyEvent &event) {
            const auto *main = dock_.area_.getScene();
            if (main == nullptr) {
                return;
            }
            const auto &keys = const_cast<cnaui::scene::Scene *>(main)->getAccelerators();
            for (const auto &[combination, run] : keys) {
                if (run && combination.match(event)) {
                    event.consume();
                    const auto now = run; // it may close this window
                    now();
                    return;
                }
            }
        });
        stage_.initStyle(cnaui::stage::StageStyle::UNDECORATED);
        stage_.initOwner(owner);
        takeIcons(stage_, owner);
        stage_.setTitle(dock.title_);
        stage_.setScene(scene);
        stage_.addEventHandler(cnaui::stage::WindowEvent::WINDOW_CLOSE_REQUEST,
                               [this](cnaui::stage::WindowEvent &event) {
                                   event.consume();
                                   dock_.hide();
                               });
        // Some of its title stays within reach on one of the screens.
        double left = 0, top = 0, right = 0, bottom = 0;
        for (const auto &screen : cnaui::stage::Screen::getScreens()) {
            const auto &bounds = screen.getVisualBounds();
            left = std::min(left, bounds.getMinX());
            top = std::min(top, bounds.getMinY());
            right = std::max(right, bounds.getMaxX());
            bottom = std::max(bottom, bounds.getMaxY());
        }
        const auto &place = dock.place_;
        const auto at = dock.area_.localToScreen(place.x, place.y);
        stage_.setX(std::round(std::clamp(at.getX(), left + 60 - place.width,
                                          std::max(left + 60 - place.width, right - 60))));
        stage_.setY(std::round(std::clamp(at.getY(), top, std::max(top, bottom - titleHeight))));
        stage_.setWidth(place.width);
        stage_.setHeight(place.height);
        stage_.show();
    }
    ~Window() {
        stage_.hide();
        // The panel can be in one scene only.
        stage_.setScene(nullptr);
    }
    [[nodiscard]] Area place() const {
        const auto at = dock_.area_.screenToLocal(stage_.getX(), stage_.getY());
        return {at.getX(), at.getY(), stage_.getWidth(), stage_.getHeight()};
    }
    void move(double x, double y) {
        const auto at = dock_.area_.localToScreen(x, y);
        stage_.setX(std::round(at.getX()));
        stage_.setY(std::round(at.getY()));
    }
    void resize(double width, double height) {
        stage_.setWidth(std::round(width));
        stage_.setHeight(std::round(height));
    }
    void raise() { stage_.toFront(); }

private:
    Dock &dock_;
    cnaui::stage::Stage stage_;
};

// ---- What is seen of a dock that is dragged beyond the main window

// The mouse is held by the panel, which has to stay in the main window until it
// is dropped. So a picture of it is moved.
class Dock::Shade final {
public:
    explicit Shade(Dock &dock) : dock_(dock) {
        auto &panel = *dock.panel_;
        // As large as it will float.
        dock.area_.layout();
        cnaui::scene::SnapshotParameters how;
        // Twice the size, for screens with small pixels.
        constexpr double sharp = 2;
        how.setTransform(std::make_shared<cnaui::scene::transform::Scale>(sharp, sharp));
        how.setViewport(cnaui::geometry::Rectangle2D(panel.getLayoutX() * sharp, panel.getLayoutY() * sharp,
                                                     panel.getWidth() * sharp, panel.getHeight() * sharp));
        const auto view = std::make_shared<cnaui::scene::image::ImageView>();
        view->setImage(panel.snapshot(how));
        view->setFitWidth(panel.getWidth());
        view->setFitHeight(panel.getHeight());
        view->setMouseTransparent(true);
        popup_.getContent().add(view);
        popup_.setAutoFix(false);
        popup_.setAutoHide(false);
        popup_.setHideOnEscape(false);
        const auto at = where();
        popup_.show(*dock.area_.getScene()->getWindow(), at.getX(), at.getY());
        panel.setOpacity(0);
    }
    ~Shade() {
        dock_.panel_->setOpacity(1);
        popup_.hide();
    }
    void follow() {
        const auto at = where();
        popup_.setX(at.getX());
        popup_.setY(at.getY());
    }

private:
    [[nodiscard]] cnaui::geometry::Point2D where() const {
        const auto at = dock_.area_.localToScreen(dock_.place_.x, dock_.place_.y);
        return {std::round(at.getX()), std::round(at.getY())};
    }
    Dock &dock_;
    cnaui::stage::Popup popup_;
};

// ---- The names of docks that share a place, below them

class DockArea::Tabs final : public Widget<cnaui::scene::layout::HBox> {
public:
    explicit Tabs(DockArea &area) : area_(area) {
        getStyleClass().add("dock-tabs");
        setMinWidth(0);
    }
    void fill(const std::vector<Dock *> &docks, Dock *front) {
        if (docks == docks_ && front == front_) {
            return;
        }
        docks_ = docks;
        front_ = front;
        getChildren().clear();
        for (auto *dock : docks) {
            auto tab = std::make_shared<ToggleButton>(dock->title_);
            tab->setObjectName(dock->name_ + "Tab");
            tab->setExclusive(true);
            tab->setChecked(dock == front);
            tab->setFocusTraversable(false);
            tab->setMinWidth(24);
            tab->setMaxWidth(unlimited);
            tab->setToolTip(dock->title_);
            tab->getStyleClass().add("dock-tab");
            setHgrow(tab, cnaui::scene::layout::Priority::SOMETIMES);
            // Not at once: the tab itself is replaced by it.
            tab->addEventHandler(MouseEvent::MOUSE_PRESSED, [this, dock](MouseEvent &event) {
                if (event.getButton() == MouseButton::SECONDARY) {
                    area_.showMenu(*this, sceneToLocal(event.getSceneX(), event.getSceneY()).getX(),
                                   0);
                }
            });
            tab->clicked.connect([dock] { dock->raise(); });
            getChildren().add(tab);
        }
    }

private:
    DockArea &area_;
    std::vector<Dock *> docks_;
    Dock *front_ = nullptr;
};

// ---- What is dragged to make room

class DockArea::Handle final : public Widget<Region> {
public:
    Handle(DockArea &area, Side side, std::size_t at) {
        // The first one is between the side and the middle.
        const bool sideways = isUpright(side) == (at == 0);
        setCursor(sideways ? cnaui::scene::Cursor::H_RESIZE : cnaui::scene::Cursor::V_RESIZE);
        setPickOnBounds(true);
        addEventHandler(MouseEvent::MOUSE_DRAGGED, [&area, side, at](MouseEvent &event) {
            const auto place = area.sceneToLocal(
                cnaui::geometry::Point2D(event.getSceneX(), event.getSceneY()));
            area.moveHandle(side, at, place.getX(), place.getY());
        });
    }
};

// ---- Dock

Dock::Dock(DockArea &area, std::string name, std::string title, NodePtr content)
    : area_(area), name_(std::move(name)), title_(std::move(title)), content_(std::move(content)),
      toggle_(title_, name_ + "Toggle") {
    if (auto *region = dynamic_cast<Region *>(content_.get())) {
        // The dock takes care of it: in a small window the panel is cut.
        leastWidth_ = std::max(0.0, region->getMinWidth());
        leastHeight_ = std::max(0.0, region->getMinHeight());
        region->setMinSize(0, 0);
    }
    panel_ = std::make_shared<Panel>(*this);
    toggle_.setCheckable(true);
    toggle_.setChecked(true);
    toggle_.triggered.connect([this] {
        setVisible(toggle_.isChecked());
        if (toggle_.isChecked()) {
            raise();
        }
    });
}

Dock::~Dock() = default;

bool Dock::isVisible() const {
    if (!open_ || !isOnScreen(area_)) {
        return false;
    }
    if (floating_) {
        return true;
    }
    const auto *group = area_.groupOf(this);
    return group != nullptr && group->front == this;
}

void Dock::setVisible(bool visible) {
    if (open_ != visible) {
        open_ = visible;
        toggle_.setChecked(visible);
        // One that floats has nothing to do with the tabs of its old place.
        if (auto *group = floating_ ? nullptr : area_.groupOf(this)) {
            if (visible && (group->front == nullptr || !group->front->open_)) {
                group->front = this;
            } else if (!visible && group->front == this) {
                const auto other = std::ranges::find_if(group->docks, [](const Dock *each) {
                    return each->open_ && !each->floating_;
                });
                group->front = other == group->docks.end() ? nullptr : *other;
            }
        }
        area_.changed();
    }
}

void Dock::raise() {
    if (floating_) {
        // Its place at the side stays empty.
        if (window_) {
            window_->raise();
        }
    } else if (auto *group = area_.groupOf(this);
               group != nullptr && open_ && group->front != this) {
        group->front = this;
        area_.changed();
    }
}

Area Dock::where() const {
    return window_ ? window_->place() : place_;
}

void Dock::moveTo(double x, double y) {
    place_.x = x;
    place_.y = y;
    if (window_) {
        window_->move(x, y);
    }
    arrangeShade();
}

void Dock::arrangeShade() {
    const auto *scene = area_.getScene();
    if (!dragged_ || window_ || scene == nullptr || scene->getWindow() == nullptr) {
        shade_.reset();
        return;
    }
    const auto at = area_.localToScene(place_.x, place_.y);
    const bool beyond = at.getX() < 0 || at.getY() < 0 ||
                        at.getX() + place_.width > scene->getWidth() ||
                        at.getY() + place_.height > scene->getHeight();
    if (!beyond) {
        shade_.reset();
    } else if (shade_) {
        shade_->follow();
    } else {
        shade_ = std::make_unique<Shade>(*this);
    }
}

void Dock::resize(double width, double height) {
    place_.width = width;
    place_.height = height;
    if (window_) {
        window_->resize(width, height);
    }
}

void Dock::setFloating(bool floating) {
    if (floating_ == floating) {
        return;
    }
    if (floating && place_.empty()) {
        const auto at = area_.sceneToLocal(panel_->localToScene(0, 0));
        // One that was never shown yet has no size.
        const double width = panel_->getWidth(), height = panel_->getHeight();
        place_ = {std::max(20.0, at.getX() + 30), std::max(20.0, at.getY() + 30),
                  width > 0 ? std::max(220.0, width) : 280,
                  height > 0 ? std::clamp(height, 160.0, 420.0) : 320};
    }
    floating_ = floating;
    // Its place at the side is kept, and it goes back there.
    if (auto *group = area_.groupOf(this)) {
        if (floating && group->front == this) {
            group->front = nullptr;
        }
        if (group->front == nullptr) {
            for (auto *each : group->docks) {
                if (each->open_ && !each->floating_) {
                    group->front = each;
                }
            }
        }
        if (!floating && open_) {
            group->front = this;
        }
    }
    area_.changed();
}

// ---- DockArea

DockArea::DockArea() : target_(std::make_shared<Region>()) {
    setMinSize(0, 0);
    target_->getStyleClass().add("dock-target");
    target_->setMouseTransparent(true);
    target_->setManaged(false);
    target_->setVisible(false);
    sides_[index(Side::left)].extent = 300;
    sides_[index(Side::right)].extent = 280;
    sides_[index(Side::top)].extent = 160;
    sides_[index(Side::bottom)].extent = 220;
    getChildren().add(target_);
}

DockArea::~DockArea() {
    // The panels refer to the docks.
    getChildren().clear();
}

void DockArea::place(const NodePtr &centre) {
    if (centre_) {
        getChildren().remove(centre_);
    }
    centre_ = centre;
    getChildren().add(0, centre);
}

Dock *DockArea::addDock(const std::string &name, const std::string &title, NodePtr content,
                        Side side) {
    docks_.push_back(std::unique_ptr<Dock>(new Dock(*this, name, title, std::move(content))));
    auto *dock = docks_.back().get();
    getChildren().add(dock->panel_);
    insert(dock, side, sides_[index(side)].groups.size());
    changed();
    return dock;
}

DockArea::Group *DockArea::groupOf(const Dock *dock) const {
    for (const auto &side : sides_) {
        for (const auto &group : side.groups) {
            if (std::ranges::find(group->docks, dock) != group->docks.end()) {
                return group.get();
            }
        }
    }
    return nullptr;
}

void DockArea::take(Dock *dock) {
    for (auto &side : sides_) {
        for (const auto &group : side.groups) {
            std::erase(group->docks, dock);
            if (group->front == dock) {
                group->front = nullptr;
                for (auto *each : group->docks) {
                    if (each->open_ && !each->floating_) {
                        group->front = each;
                        break;
                    }
                }
            }
            if (group->docks.empty() && group->tabs) {
                getChildren().remove(group->tabs);
            }
        }
        std::erase_if(side.groups, [](const auto &group) { return group->docks.empty(); });
    }
}

void DockArea::insert(Dock *dock, Side side, std::size_t at) {
    auto &groups = sides_[index(side)].groups;
    auto group = std::make_unique<Group>();
    group->docks = {dock};
    group->front = dock->open_ && !dock->floating_ ? dock : nullptr;
    groups.insert(groups.begin() + static_cast<std::ptrdiff_t>(std::min(at, groups.size())),
                  std::move(group));
}

void DockArea::tabify(Dock *with, Dock *dock) {
    if (with == dock || groupOf(with) == groupOf(dock)) {
        return;
    }
    take(dock);
    auto *group = groupOf(with);
    group->docks.push_back(dock);
    if (group->front == nullptr && dock->open_ && !dock->floating_) {
        group->front = dock;
    }
    changed();
}

std::vector<Dock *> DockArea::tabified(const Dock *dock) const {
    std::vector<Dock *> others;
    if (const auto *group = groupOf(dock)) {
        std::ranges::copy_if(group->docks, std::back_inserter(others),
                             [&](const Dock *each) { return each != dock; });
    }
    return others;
}

Side DockArea::sideOf(const Dock *dock) const {
    const auto *group = groupOf(dock);
    for (std::size_t side = 0; side < 4; ++side) {
        for (const auto &each : sides_[side].groups) {
            if (each.get() == group) {
                return static_cast<Side>(side);
            }
        }
    }
    return Side::left;
}

void DockArea::moveTo(Dock *dock, Side side) {
    take(dock);
    dock->floating_ = false;
    insert(dock, side, sides_[index(side)].groups.size());
    changed();
}

void DockArea::setExtent(Side side, double extent) {
    sides_[index(side)].extent = extent;
    requestLayout();
}

std::vector<Dock *> DockArea::docks() const {
    std::vector<Dock *> all;
    for (const auto &dock : docks_) {
        all.push_back(dock.get());
    }
    return all;
}

Dock *DockArea::dock(const std::string &name) const {
    for (const auto &dock : docks_) {
        if (dock->name_ == name) {
            return dock.get();
        }
    }
    return nullptr;
}

void DockArea::changed() {
    for (const auto &dock : docks_) {
        const auto *group = groupOf(dock.get());
        dock->panel_->setVisible(dock->open_ &&
                                 (dock->floating_ || (group != nullptr && group->front == dock.get())));
        auto &classes = dock->panel_->getStyleClass();
        const auto mark = [&](const char *name, bool wanted) {
            if (wanted && !classes.contains(name)) {
                classes.add(name);
            } else if (!wanted) {
                classes.removeAll({name});
            }
        };
        mark("dock-floating", dock->floating_);
        mark("dock-dragged", dock->dragged_);
        if (dock->floating_ && !dock->window_) {
            dock->panel_->toFront();
        }
    }
    requestLayout();
    tellSeen();
    arrangeWindowsSoon();
}

void DockArea::arrangeWindowsSoon() {
    // Not at once: the panel may just be telling that it was clicked.
    later_ = cnaui::detail::UiThread::instance().schedule(std::chrono::milliseconds(0),
                                                          [this] { arrangeWindows(); });
}

void DockArea::arrangeWindows() {
    // Without a size it has no place on the screen yet.
    const bool shown = isOnScreen(*this) && getHeight() > 0;
    for (const auto &dock : docks_) {
        const bool wanted = shown && dock->open_ && dock->floating_ && !dock->dragged_;
        if (wanted == (dock->window_ != nullptr)) {
            continue;
        }
        if (wanted) {
            getChildren().remove(dock->panel_);
            dock->window_ = std::make_unique<Dock::Window>(*dock);
        } else {
            dock->place_ = dock->where();
            dock->window_.reset();
            getChildren().add(dock->panel_);
            requestLayout();
        }
    }
}

void DockArea::tellSeen() {
    for (std::size_t each = 0; each < docks_.size(); ++each) {
        auto &dock = *docks_[each];
        if (const bool seen = dock.isVisible(); dock.seen_ != seen) {
            dock.seen_ = seen;
            dock.visibilityChanged(seen);
        }
    }
}

double DockArea::needed(Side side) const {
    double extent = 0;
    for (const auto &group : sides_[index(side)].groups) {
        if (group->front == nullptr) {
            continue;
        }
        const auto shown = std::ranges::count_if(
            group->docks, [](const Dock *dock) { return dock->open_ && !dock->floating_; });
        for (const auto *dock : group->docks) {
            if (!dock->open_ || dock->floating_) {
                continue;
            }
            // Of all its tabs, so that nothing moves when another one is chosen.
            const double tabs = shown > 1 && group->tabs ? group->tabs->getHeight() : 0;
            extent = std::max(extent, isUpright(side) ? dock->leastWidth_
                              : dock->leastHeight_ > 0 ? dock->leastHeight_ + titleHeight + tabs
                                                       : 0);
        }
    }
    return extent;
}

void DockArea::layoutChildren() {
    if (layingOut_) {
        return;
    }
    layingOut_ = true;
    Area rest(0, 0, getWidth(), getHeight());
    for (const auto side : {Side::top, Side::bottom, Side::left, Side::right}) {
        auto &place = sides_[index(side)];
        std::vector<Group *> shown;
        for (const auto &group : place.groups) {
            if (group->front != nullptr) {
                shown.push_back(group.get());
            } else if (group->tabs) {
                group->tabs->setVisible(false);
            }
        }
        while (place.handles.size() < shown.size()) {
            place.handles.push_back(std::make_shared<Handle>(*this, side, place.handles.size()));
            getChildren().add(1, place.handles.back());
        }
        for (std::size_t each = 0; each < place.handles.size(); ++each) {
            place.handles[each]->setVisible(each < shown.size());
        }
        if (shown.empty()) {
            place.area = {};
            continue;
        }
        const bool upright = isUpright(side);
        const double room = upright ? rest.width : rest.height;
        // The docks get what they need, but the middle always keeps some room.
        const double extent = std::clamp(std::max(place.extent, needed(side)), std::min(least, room / 2),
                                         std::max(std::min(least, room / 2), room - 160));
        switch (side) {
        case Side::left:
            place.area = {rest.x, rest.y, extent, rest.height};
            place.handles[0]->resizeRelocate(rest.x + extent, rest.y, grip, rest.height);
            rest.x += extent + grip;
            rest.width -= extent + grip;
            break;
        case Side::right:
            place.area = {rest.right() - extent, rest.y, extent, rest.height};
            place.handles[0]->resizeRelocate(rest.right() - extent - grip, rest.y, grip, rest.height);
            rest.width -= extent + grip;
            break;
        case Side::top:
            place.area = {rest.x, rest.y, rest.width, extent};
            place.handles[0]->resizeRelocate(rest.x, rest.y + extent, rest.width, grip);
            rest.y += extent + grip;
            rest.height -= extent + grip;
            break;
        case Side::bottom:
            place.area = {rest.x, rest.bottom() - extent, rest.width, extent};
            place.handles[0]->resizeRelocate(rest.x, rest.bottom() - extent - grip, rest.width, grip);
            rest.height -= extent + grip;
            break;
        }
        double weights = 0;
        for (const auto *group : shown) {
            weights += group->weight;
        }
        const double along = (upright ? place.area.height : place.area.width) -
                             grip * static_cast<double>(shown.size() - 1);
        double at = 0;
        for (std::size_t each = 0; each < shown.size(); ++each) {
            auto &group = *shown[each];
            const double end = upright ? place.area.height : place.area.width;
            const double length = each + 1 == shown.size()
                                      ? std::max(0.0, end - at)
                                      : std::round(std::max(0.0, along) * group.weight / weights);
            group.area = upright ? Area(place.area.x, place.area.y + at, place.area.width, length)
                                 : Area(place.area.x + at, place.area.y, length, place.area.height);
            at += length;
            if (each + 1 < shown.size()) {
                if (upright) {
                    place.handles[each + 1]->resizeRelocate(place.area.x, place.area.y + at,
                                                            place.area.width, grip);
                } else {
                    place.handles[each + 1]->resizeRelocate(place.area.x + at, place.area.y, grip,
                                                            place.area.height);
                }
                at += grip;
            }
            std::vector<Dock *> tabs;
            std::ranges::copy_if(group.docks, std::back_inserter(tabs), [](const Dock *dock) {
                return dock->open_ && !dock->floating_;
            });
            double tabHeight = 0;
            if (tabs.size() > 1 || group.tabs) {
                if (!group.tabs) {
                    group.tabs = std::make_shared<Tabs>(*this);
                    getChildren().add(1, group.tabs);
                }
                group.tabs->setVisible(tabs.size() > 1);
                group.tabs->fill(tabs, group.front);
                if (tabs.size() > 1) {
                    group.tabs->applyCss();
                    tabHeight = std::ceil(group.tabs->prefHeight(-1));
                    group.tabs->resizeRelocate(group.area.x, group.area.bottom() - tabHeight,
                                               group.area.width, tabHeight);
                }
            }
            group.front->panel_->resizeRelocate(group.area.x, group.area.y, group.area.width,
                                                std::max(0.0, group.area.height - tabHeight));
        }
    }
    if (centre_) {
        centre_->resizeRelocate(rest.x, rest.y, std::max(0.0, rest.width),
                                std::max(0.0, rest.height));
    }
    for (const auto &dock : docks_) {
        if (dock->open_ && dock->floating_ && !dock->window_) {
            // At least the title stays within reach.
            auto &at = dock->place_;
            at.x = std::clamp(at.x, 60 - at.width, std::max(0.0, getWidth() - 60));
            at.y = std::clamp(at.y, 0.0, std::max(0.0, getHeight() - titleHeight));
            dock->panel_->resizeRelocate(std::round(at.x), std::round(at.y), at.width, at.height);
        }
    }
    layingOut_ = false;
    tellSeen();
    // Those that float from the beginning wait for the main window.
    if (isOnScreen(*this) && std::ranges::any_of(docks_, [](const auto &dock) {
            return dock->open_ && dock->floating_ && !dock->dragged_ && !dock->window_;
        })) {
        arrangeWindowsSoon();
    }
}

void DockArea::moveHandle(Side side, std::size_t at, double x, double y) {
    auto &place = sides_[index(side)];
    if (at == 0) {
        const auto &area = place.area;
        const double extent = side == Side::left    ? x - area.x
                              : side == Side::right ? area.right() - x
                              : side == Side::top   ? y - area.y
                                                    : area.bottom() - y;
        const double room = isUpright(side) ? getWidth() : getHeight();
        place.extent = std::clamp(std::max(extent, needed(side)), least, std::max(least, room - 160));
        requestLayout();
        return;
    }
    std::vector<Group *> shown;
    for (const auto &group : place.groups) {
        if (group->front != nullptr) {
            shown.push_back(group.get());
        }
    }
    if (at >= shown.size()) {
        return;
    }
    // The two beside the handle share their room anew.
    auto &before = *shown[at - 1];
    auto &after = *shown[at];
    const bool upright = isUpright(side);
    const double begin = upright ? before.area.y : before.area.x;
    const double end = upright ? after.area.bottom() : after.area.right();
    const double both = end - begin - grip;
    if (both < 2 * least) {
        return;
    }
    for (auto *group : shown) {
        group->weight = upright ? group->area.height : group->area.width;
    }
    const double first = std::clamp((upright ? y : x) - begin, least, both - least);
    before.weight = first;
    after.weight = both - first;
    requestLayout();
}

// ---- Dragging

std::optional<DockArea::Target> DockArea::targetAt(const Dock *dock, double x, double y) const {
    const auto contains = [&](const Area &area) {
        return x >= area.x && x < area.right() && y >= area.y && y < area.bottom();
    };
    for (std::size_t side = 0; side < 4; ++side) {
        const auto &place = sides_[side];
        const bool upright = isUpright(static_cast<Side>(side));
        for (std::size_t at = 0; at < place.groups.size(); ++at) {
            const auto &group = *place.groups[at];
            if (group.front == nullptr || !contains(group.area) || group.front == dock) {
                continue;
            }
            const auto &area = group.area;
            const double part = upright ? (y - area.y) / area.height : (x - area.x) / area.width;
            if (part > 0.25 && part < 0.75) {
                return Target{area, place.groups[at].get(), {}, 0};
            }
            Target target{area, nullptr, static_cast<Side>(side), at};
            if (upright) {
                target.area.height /= 2;
            } else {
                target.area.width /= 2;
            }
            if (part >= 0.75) {
                ++target.at;
                (upright ? target.area.y : target.area.x) +=
                    upright ? target.area.height : target.area.width;
            }
            return target;
        }
    }
    constexpr double near = 40;
    const double width = getWidth(), height = getHeight();
    if (x < -20 || y < -20 || x > width + 20 || y > height + 20) {
        return std::nullopt;
    }
    const auto atSide = [&](Side side) {
        const double extent = sides_[index(side)].extent;
        const Area area = side == Side::left     ? Area(0, 0, extent, height)
                          : side == Side::right  ? Area(width - extent, 0, extent, height)
                          : side == Side::top    ? Area(0, 0, width, extent)
                                                 : Area(0, height - extent, width, extent);
        return Target{area, nullptr, side, sides_[index(side)].groups.size()};
    };
    if (x < near) {
        return atSide(Side::left);
    }
    if (x > width - near) {
        return atSide(Side::right);
    }
    if (y < near) {
        return atSide(Side::top);
    }
    if (y > height - near) {
        return atSide(Side::bottom);
    }
    return std::nullopt;
}

void DockArea::drop(Dock *dock, const Target &target) {
    if (target.group != nullptr) {
        auto *with = target.group->front;
        dock->floating_ = false;
        if (groupOf(dock) != target.group) {
            take(dock);
            groupOf(with)->docks.push_back(dock);
        }
        groupOf(dock)->front = dock;
    } else {
        // Its old place may be before the new one at the same side.
        auto &groups = sides_[index(*target.side)].groups;
        const Group *next = target.at < groups.size() ? groups[target.at].get() : nullptr;
        if (next != nullptr && next->docks.size() == 1 && next->docks[0] == dock) {
            next = target.at + 1 < groups.size() ? groups[target.at + 1].get() : nullptr;
        }
        take(dock);
        dock->floating_ = false;
        std::size_t at = groups.size();
        for (std::size_t each = 0; each < groups.size(); ++each) {
            if (groups[each].get() == next) {
                at = each;
            }
        }
        insert(dock, *target.side, at);
    }
    changed();
}

void DockArea::drag(Dock *dock, double x, double y, bool finish) {
    const auto target = targetAt(dock, x, y);
    target_->setVisible(target.has_value() && !finish);
    if (target && finish) {
        drop(dock, *target);
    } else if (target) {
        target_->resizeRelocate(target->area.x, target->area.y, target->area.width,
                                target->area.height);
        target_->toFront();
        if (!dock->window_) {
            dock->panel_->toFront();
        }
    }
    requestLayout();
}

void DockArea::showMenu(Node &node, double x, double y) {
    menu_ = std::make_unique<PopupMenu>();
    for (const auto &dock : docks_) {
        menu_->addAction(dock->toggleViewAction());
    }
    if (extendMenu) {
        extendMenu(*menu_);
    }
    menu_->popup(node, x, y);
}

// ---- Keeping it

std::string DockArea::saveState() const {
    // "left 300 1 paletteDock+ installationDock- | right 280 ...": the sides
    // with their extents and groups; + is open, * in front, - closed.
    std::string state = "1";
    for (std::size_t side = 0; side < 4; ++side) {
        state += std::string(";") + sideNames[side] + ' ' +
                 std::to_string(std::lround(sides_[side].extent));
        for (const auto &group : sides_[side].groups) {
            state += " | " + std::to_string(std::lround(group->weight * 1000));
            for (const auto *dock : group->docks) {
                state += ' ' + dock->name_ +
                         (dock == group->front ? '*' : dock->open_ ? '+' : '-');
            }
        }
    }
    for (const auto &dock : docks_) {
        if (dock->floating_) {
            state += ";float " + dock->name_;
            const auto place = dock->where();
            for (const double number : {place.x, place.y, place.width, place.height}) {
                state += ' ' + std::to_string(std::lround(number));
            }
        }
    }
    return state;
}

bool DockArea::restoreState(const std::string &state) {
    const auto parts = text::split(state, ';');
    if (parts.empty() || parts[0] != "1") {
        return false;
    }
    std::vector<Dock *> left = docks();
    for (std::size_t part = 1; part < parts.size(); ++part) {
        const auto groups = text::split(parts[part], '|');
        const auto head = text::split(text::trimmed(groups[0]), ' ', true);
        if (head.size() < 2) {
            continue;
        }
        if (head[0] == "float") {
            auto *known = dock(head[1]);
            if (known != nullptr && head.size() == 6) {
                known->floating_ = true;
                const auto number = [&](std::size_t at) {
                    return static_cast<double>(text::toInt(head[at]).value_or(100));
                };
                known->moveTo(number(2), number(3));
                known->resize(std::max(140.0, number(4)), std::max(80.0, number(5)));
            }
            continue;
        }
        const auto name = std::ranges::find(sideNames, head[0], [](const char *each) {
            return std::string(each);
        });
        if (name == std::end(sideNames)) {
            continue;
        }
        const auto side = static_cast<Side>(name - std::begin(sideNames));
        sides_[index(side)].extent = std::clamp(text::toInt(head[1]).value_or(280), 60, 4000);
        for (std::size_t each = 1; each < groups.size(); ++each) {
            const auto words = text::split(text::trimmed(groups[each]), ' ', true);
            Dock *first = nullptr, *front = nullptr;
            for (std::size_t word = 1; word < words.size(); ++word) {
                auto *known = dock(words[word].substr(0, words[word].size() - 1));
                if (known == nullptr || std::erase(left, known) == 0) {
                    continue;
                }
                known->floating_ = false;
                known->open_ = !words[word].ends_with('-');
                known->toggle_.setChecked(known->open_);
                take(known);
                if (first == nullptr) {
                    first = known;
                    insert(known, side, sides_[index(side)].groups.size());
                } else {
                    groupOf(first)->docks.push_back(known);
                }
                if (words[word].ends_with('*')) {
                    front = known;
                }
            }
            if (first != nullptr) {
                auto *group = groupOf(first);
                group->weight =
                    std::max(1, text::toInt(words[0]).value_or(1000)) / 1000.0;
                group->front = front;
                for (auto *each2 : group->docks) {
                    if (group->front == nullptr && each2->open_) {
                        group->front = each2;
                    }
                }
            }
        }
    }
    // The front of a group cannot be one that floats.
    for (const auto &side : sides_) {
        for (const auto &group : side.groups) {
            if (group->front != nullptr && group->front->floating_) {
                group->front = nullptr;
                for (auto *each : group->docks) {
                    if (each->open_ && !each->floating_) {
                        group->front = each;
                    }
                }
            }
        }
    }
    changed();
    return true;
}

} // namespace eggbert::ui
