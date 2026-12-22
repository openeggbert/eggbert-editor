// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <string>
#include <vector>

#include "base/text.hpp"
#include "ui/dialog.hpp"
#include "ui/list_box.hpp"

namespace eggbert::ui {

// Choosing files and folders. Paths are UTF-8 with '/'; an empty one means
// that nothing was chosen. Filters are written as "Worlds (*.blp *.xch);;All
// files (*)"; an empty `start` is the folder of the last choice.
[[nodiscard]] std::string chooseFile(Window *owner, const std::string &title,
                                     const std::string &start, const std::string &filters);
[[nodiscard]] StringList chooseFiles(Window *owner, const std::string &title,
                                     const std::string &start, const std::string &filters);
// `suggested` is a name or a path with one.
[[nodiscard]] std::string chooseSavePath(Window *owner, const std::string &title,
                                         const std::string &suggested,
                                         const std::string &filters = {});
[[nodiscard]] std::string chooseFolder(Window *owner, const std::string &title,
                                       const std::string &start = {});

class FileDialog : public Dialog {
public:
    enum class Mode { file, files, save, folder };
    FileDialog(Window *owner, Mode mode, const std::string &title, const std::string &start,
               const std::string &filters);
    [[nodiscard]] const StringList &chosen() const { return chosen_; }
    [[nodiscard]] const std::string &directory() const { return directory_; }

    // Whether a name fits one of the patterns ("*.blp"), whatever its case.
    [[nodiscard]] static bool matches(const std::string &name, const StringList &patterns);

private:
    struct Filter {
        std::string text;
        StringList patterns;
    };
    void go(const std::string &directory);
    void fill();
    void take();
    void finish(const StringList &paths);
    void addPlaces(ListBox &places);
    void createFolder();

    Mode mode_;
    std::vector<Filter> filters_;
    std::string directory_;
    std::vector<std::string> visited_; // behind the present one
    StringList chosen_;
    LineEdit *path_ = nullptr;
    LineEdit *name_ = nullptr;
    ListBox *list_ = nullptr;
    ComboBox *filter_ = nullptr;
    CheckBox *hidden_ = nullptr;
    Button *back_ = nullptr;
    Button *up_ = nullptr;
};

} // namespace eggbert::ui
