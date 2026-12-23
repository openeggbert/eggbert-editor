// SPDX-License-Identifier: GPL-3.0-only
#include "ui/file_dialog.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>

#include "CNAUI/scene/canvas/GraphicsContext.hpp"

#include "base/files.hpp"
#include "base/time.hpp"
#include "base/translation.hpp"
#include "ui/theme.hpp"

namespace eggbert::ui {

namespace {

Phrase tr(std::string_view text) {
    return translate("eggbert::FileDialog", text);
}

std::string &lastDirectory() {
    static std::string directory = files::absolute(".");
    return directory;
}

using cnaui::scene::paint::Color;

Picture folderPicture() {
    static const auto picture = Picture::drawn(16, 16, [](auto &graphics, const Area &) {
        graphics.setFill(Color::rgb(214, 160, 48));
        graphics.fillRoundRect(1, 2, 7, 5, 2, 2);
        graphics.fillRoundRect(1, 4, 14, 10, 2, 2);
        graphics.setFill(Color::rgb(244, 198, 92));
        graphics.fillRoundRect(1, 6, 14, 8, 2, 2);
    });
    return picture;
}

Picture filePicture() {
    static const auto picture = Picture::drawn(16, 16, [](auto &graphics, const Area &) {
        graphics.setFill(Color::rgb(140, 148, 160));
        graphics.fillRect(3, 1, 10, 14);
        graphics.setFill(Color::rgb(248, 249, 251));
        graphics.fillRect(4, 2, 8, 12);
        graphics.setFill(Color::rgb(160, 168, 180));
        for (int y = 4; y < 12; y += 2) {
            graphics.fillRect(5, y, 6, 1);
        }
    });
    return picture;
}

std::string shownSize(std::int64_t bytes) {
    if (bytes < 1024) {
        return tr("%1 bytes").arg(bytes);
    }
    const double kilobytes = static_cast<double>(bytes) / 1024;
    return kilobytes < 1024 ? text::fixed(kilobytes, 1) + " KiB"
                            : text::fixed(kilobytes / 1024, 1) + " MiB";
}

std::string changedAt(const std::string &path) {
    std::error_code error;
    const auto time = std::filesystem::last_write_time(files::native(path), error);
    if (error) {
        return {};
    }
    // Both clocks are asked now, as not every library converts between them.
    const auto age = std::filesystem::file_time_type::clock::now() - time;
    return shownTime(std::chrono::time_point_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now() -
        std::chrono::duration_cast<std::chrono::system_clock::duration>(age)));
}

// With "~" for the user's own folder, and against the folder shown.
std::string resolvedPath(const std::string &typed, const std::string &directory) {
    auto path = text::replaced(typed, "\\", files::exists(typed) ? "\\" : "/");
#if !defined(_WIN32)
    path = typed;
#endif
    if (path == "~" || path.starts_with("~/")) {
        path = files::homeDirectory() + path.substr(1);
    }
    return files::native(path).is_absolute() ? files::absolute(path)
                                             : files::absolute(files::join(directory, path));
}

} // namespace

bool FileDialog::matches(const std::string &name, const StringList &patterns) {
    const auto fits = [](std::string_view text, std::string_view pattern) {
        // '*' stands for any number of characters, '?' for one.
        std::size_t at = 0, in = 0, star = std::string_view::npos, from = 0;
        while (at < text.size()) {
            if (in < pattern.size() && pattern[in] == '*') {
                star = in++;
                from = at;
            } else if (in < pattern.size() && (pattern[in] == '?' || pattern[in] == text[at])) {
                ++in;
                ++at;
            } else if (star != std::string_view::npos) {
                in = star + 1;
                at = ++from;
            } else {
                return false;
            }
        }
        while (in < pattern.size() && pattern[in] == '*') {
            ++in;
        }
        return in == pattern.size();
    };
    return patterns.empty() || std::ranges::any_of(patterns, [&](const std::string &pattern) {
               return fits(text::lower(name), text::lower(pattern));
           });
}

FileDialog::FileDialog(Window *owner, Mode mode, const std::string &title,
                       const std::string &start, const std::string &filters)
    : Dialog(owner, title), mode_(mode) {
    for (const auto &each : text::split(text::replaced(filters, ";;", "\n"), '\n', true)) {
        const auto open = each.rfind('('), close = each.rfind(')');
        Filter filter{each, {}};
        if (open != std::string::npos && close != std::string::npos && open < close) {
            filter.patterns = text::split(each.substr(open + 1, close - open - 1), ' ', true);
        }
        if (filter.patterns.contains("*")) {
            filter.patterns.clear();
        }
        filters_.push_back(filter);
    }

    auto *top = layout()->make<Row>();
    back_ = top->make<Button>("←");
    back_->setObjectName("fileBack");
    back_->setToolTip(tr("Back"));
    back_->clicked.connect([this] {
        if (!visited_.empty()) {
            const auto before = visited_.back();
            visited_.pop_back();
            directory_.clear();
            go(before);
        }
    });
    up_ = top->make<Button>("↑");
    up_->setObjectName("fileUp");
    up_->setToolTip(tr("Parent folder"));
    up_->clicked.connect([this] { go(files::parent(directory_)); });
    path_ = top->makeStretched<LineEdit>();
    path_->setObjectName("filePath");
    path_->setAccessibleName(tr("Folder"));
    path_->addEventFilter(cnaui::scene::input::KeyEvent::KEY_PRESSED, [this](auto &event) {
        if (event.getCode() == cnaui::scene::input::KeyCode::ENTER) {
            event.consume(); // not the button of the dialog
            const auto typed = resolvedPath(text::trimmed(path_->text()), directory_);
            if (files::isDirectory(typed)) {
                go(typed);
                list_->setFocus();
            } else {
                warn(stage(), windowTitle(), tr("There is no folder %1.").arg(files::display(typed)));
            }
        }
    });
    auto *create = top->make<Button>(tr("New Folder..."));
    create->setObjectName("fileNewFolder");
    create->clicked.connect([this] { createFolder(); });
    create->setVisible(mode == Mode::save || mode == Mode::folder);

    auto *middle = layout()->makeStretched<Row>();
    auto *places = middle->make<ListBox>();
    places->setObjectName("filePlaces");
    places->setFixedWidth(150);
    places->setMaxHeight(unlimited);
    addPlaces(*places);
    list_ = middle->makeStretched<ListBox>();
    list_->setObjectName("fileList");
    list_->setMaxHeight(unlimited);
    list_->setMultiSelection(mode == Mode::files);
    list_->itemActivated.connect([this](ListItem *item) {
        if (item->data().toInt() == 1) {
            go(files::join(directory_, item->text()));
        } else {
            take();
        }
    });
    list_->itemSelectionChanged.connect([this] {
        StringList names;
        for (const auto *item : list_->selectedItems()) {
            if ((item->data().toInt() == 1) == (mode_ == Mode::folder)) {
                names << item->text();
            }
        }
        if (names.size() == 1) {
            name_->setText(names[0]);
        } else if (names.size() > 1) {
            name_->setText('"' + names.join("\" \"") + '"');
        } else if (mode_ != Mode::save) {
            name_->setText({});
        }
    });

    auto *form = layout()->make<Form>();
    name_ = form->makeRow<LineEdit>(mode == Mode::folder ? tr("Folder:") : tr("File name:"));
    name_->setObjectName("fileName");
    filter_ = form->makeRow<ComboBox>(tr("Files of type:"));
    filter_->setObjectName("fileFilter");
    for (const auto &filter : filters_) {
        filter_->addItem(filter.text);
    }
    form->setRowVisible(filter_, !filters_.empty());
    filter_->currentIndexChanged.connect([this](int) { fill(); });
    hidden_ = form->makeWide<CheckBox>(tr("Show hidden files"));
    hidden_->toggled.connect([this](bool) { fill(); });

    auto *buttons = layout()->make<ButtonBox>();
    if (mode == Mode::folder) {
        buttons->addButton(tr("Choose"), Role::accept);
    } else {
        buttons->addButton(mode == Mode::save ? Standard::save : Standard::open);
    }
    buttons->addButton(Standard::cancel);
    buttons->accepted.connect([this] { take(); });
    buttons->rejected.connect([this] { reject(); });
    resize(760, 520);

    // A start may be a folder, a file in one, or only a name.
    std::string directory = start, name;
    if (start.empty()) {
        directory = lastDirectory();
    } else if (mode == Mode::save || !files::isDirectory(start)) {
        name = files::name(start);
        directory = start.find('/') == std::string::npos ? lastDirectory() : files::parent(start);
    }
    while (!files::isDirectory(directory) && files::parent(directory) != directory) {
        directory = files::parent(directory);
    }
    go(files::absolute(directory));
    if (mode == Mode::save) {
        name_->setText(name);
        // The name without its ending, so that typing replaces it.
        name_->selectRange(0, static_cast<int>(files::baseName(name).size()));
    }
    name_->setFocus();
}

void FileDialog::addPlaces(ListBox &places) {
    const auto add = [&](const std::string &title, const std::string &path) {
        if (!path.empty() && files::isDirectory(path)) {
            auto *item = places.addItem(folderPicture(), title);
            item->setData(path);
            item->setToolTip(files::display(path));
        }
    };
    const auto home = files::homeDirectory();
    add(tr("Home"), home);
#if defined(_WIN32)
    for (char drive = 'A'; drive <= 'Z'; ++drive) {
        add(std::string(1, drive) + ":", std::string(1, drive) + ":/");
    }
#else
    add(tr("Computer"), "/");
#endif
    add(tr("Last used"), lastDirectory());
    places.itemClicked.connect([this](ListItem *item) { go(item->data().toText()); });
    places.itemActivated.connect([this](ListItem *item) { go(item->data().toText()); });
}

void FileDialog::go(const std::string &directory) {
    if (directory.empty() || directory == directory_) {
        return;
    }
    if (!directory_.empty()) {
        visited_.push_back(directory_);
    }
    directory_ = directory;
    path_->setText(files::display(directory));
    if (mode_ != Mode::save) {
        name_->setText({}); // it was in the folder before
    }
    back_->setEnabled(!visited_.empty());
    up_->setEnabled(files::parent(directory) != directory);
    fill();
}

void FileDialog::fill() {
    if (list_ == nullptr || directory_.empty()) {
        return;
    }
    const Quiet quiet(list_);
    list_->clear();
    const auto byName = [](const std::string &a, const std::string &b) {
        const auto first = text::lower(a), second = text::lower(b);
        return first == second ? a < b : first < second;
    };
    const bool hidden = hidden_->isChecked();
    auto folders = files::list(directory_, files::Kind::directories, hidden);
    std::ranges::sort(folders, byName);
    for (const auto &name : folders) {
        list_->addItem(folderPicture(), name)->setData(1);
    }
    if (mode_ == Mode::folder) {
        return;
    }
    const auto chosen = static_cast<std::size_t>(std::max(0, filter_->currentIndex()));
    auto names = files::list(directory_, files::Kind::files, hidden);
    std::ranges::sort(names, byName);
    for (const auto &name : names) {
        if (chosen < filters_.size() && !matches(name, filters_[chosen].patterns)) {
            continue;
        }
        const auto path = files::join(directory_, name);
        auto *item = list_->addItem(filePicture(), name);
        item->setData(0);
        item->setDetail(shownSize(files::size(path)) + "   " + changedAt(path));
    }
}

void FileDialog::createFolder() {
    const auto name = askText(stage(), tr("New Folder"), tr("Name of the new folder:"));
    if (!name || text::trimmed(*name).empty()) {
        return;
    }
    const auto path = files::join(directory_, text::trimmed(*name));
    if (files::exists(path) || !files::createDirectories(path)) {
        warn(stage(), tr("New Folder"), tr("%1 could not be created.").arg(files::display(path)));
        return;
    }
    go(path);
}

void FileDialog::take() {
    const auto typed = text::trimmed(name_->text());
    StringList names;
    if (typed.starts_with('"') && typed.size() > 1) {
        const auto parts = text::split(typed, '"');
        for (std::size_t index = 1; index < parts.size(); index += 2) {
            names << parts[index];
        }
    } else if (!typed.empty()) {
        names << typed;
    }
    if (names.empty()) {
        // A path that was typed at the top, but without Enter.
        if (path_->text() != files::display(directory_)) {
            const auto folder = resolvedPath(text::trimmed(path_->text()), directory_);
            if (!files::isDirectory(folder)) {
                warn(stage(), windowTitle(),
                     tr("There is no folder %1.").arg(files::display(folder)));
                return;
            }
            go(folder);
            if (mode_ != Mode::folder) {
                return;
            }
        }
        if (mode_ == Mode::folder) {
            finish({directory_});
        } else if (const auto *item = list_->currentItem();
                   item != nullptr && item->isSelected() && item->data().toInt() == 1) {
            go(files::join(directory_, item->text()));
        }
        return;
    }
    StringList paths;
    for (const auto &name : names) {
        const auto path = resolvedPath(name, directory_);
        const bool folder = files::isDirectory(path);
        if (folder && mode_ != Mode::folder) {
            name_->setText({});
            go(path);
            return;
        }
        if (mode_ == Mode::save) {
            if (!files::isDirectory(files::parent(path))) {
                warn(stage(), windowTitle(),
                     tr("There is no folder %1.").arg(files::display(files::parent(path))));
                return;
            }
            if (files::exists(path) &&
                warn(stage(), windowTitle(),
                     tr("%1 already exists.\nDo you want to replace it?").arg(files::name(path)),
                     {Standard::yes, Standard::no}, Standard::no) != Standard::yes) {
                return;
            }
        } else if (!files::exists(path) || folder != (mode_ == Mode::folder)) {
            warn(stage(), windowTitle(),
                 (mode_ == Mode::folder ? tr("There is no folder %1.") : tr("There is no file %1."))
                     .arg(files::display(path)));
            return;
        }
        paths << path;
    }
    finish(paths);
}

void FileDialog::finish(const StringList &paths) {
    chosen_ = paths;
    lastDirectory() = mode_ == Mode::folder ? paths[0] : files::parent(paths[0]);
    accept();
}

namespace {

StringList choose(Window *owner, FileDialog::Mode mode, const std::string &title,
                  const std::string &start, const std::string &filters) {
    FileDialog dialog(owner, mode, title, start, filters);
    return dialog.exec() ? dialog.chosen() : StringList();
}

std::string firstOf(const StringList &paths) {
    return paths.empty() ? std::string() : paths[0];
}

} // namespace

std::string chooseFile(Window *owner, const std::string &title, const std::string &start,
                       const std::string &filters) {
    return firstOf(choose(owner, FileDialog::Mode::file, title, start, filters));
}

StringList chooseFiles(Window *owner, const std::string &title, const std::string &start,
                       const std::string &filters) {
    return choose(owner, FileDialog::Mode::files, title, start, filters);
}

std::string chooseSavePath(Window *owner, const std::string &title, const std::string &suggested,
                           const std::string &filters) {
    return firstOf(choose(owner, FileDialog::Mode::save, title, suggested, filters));
}

std::string chooseFolder(Window *owner, const std::string &title, const std::string &start) {
    return firstOf(choose(owner, FileDialog::Mode::folder, title, start, {}));
}

} // namespace eggbert::ui
