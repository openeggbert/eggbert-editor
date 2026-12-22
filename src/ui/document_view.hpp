// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "CNAUI/scene/text/Font.hpp"

#include "base/signal.hpp"
#include "ui/painted.hpp"

namespace eggbert::ui {

// Shows a text to read: plain, or written in the Markdown of the guides
// (headings, paragraphs, lists, tables, code, emphasis, links). The text can
// be selected and copied, and links open in the browser.
class DocumentView : public Painted {
public:
    DocumentView();

    void setMarkdown(const std::string &text);
    void setPlainText(const std::string &text);
    // Without the marks of Markdown, as it is shown and copied.
    [[nodiscard]] std::string toPlainText() const;
    [[nodiscard]] std::string selectedText() const;
    void selectAll();
    void copy() const;

    Signal<const std::string &> linkClicked;

protected:
    void paint(GraphicsContext &graphics, double width, double height) override;
    void resized() override;

private:
    enum Mark : unsigned { bold = 1, italic = 2, code = 4 };
    // A text in one look, before it is broken into lines.
    struct Piece {
        std::string text;
        unsigned marks = 0;
        std::string link;
    };
    using Pieces = std::vector<Piece>;
    enum class Kind { paragraph, heading, item, code, table, rule };
    struct Block {
        Kind kind = Kind::paragraph;
        int level = 0; // of a heading, or how deep an item is
        std::string mark; // before an item
        Pieces pieces;
        std::vector<std::vector<Pieces>> rows; // of a table
    };
    struct Run {
        std::string text;
        cnaui::scene::text::Font font;
        double x = 0, width = 0;
        bool isCode = false;
        std::string link;
    };
    struct Line {
        double y = 0, height = 0;
        std::vector<Run> runs;
        bool wraps = false; // the next line goes on with the same text
        bool shaded = false;
        bool cut = false; // wraps within a word
    };
    struct Stroke {
        double x, y, width, height;
    };
    // A place in the text: the line, the run in it and a byte in the run.
    struct Spot {
        std::size_t line = 0, run = 0, byte = 0;
        friend auto operator<=>(const Spot &, const Spot &) = default;
    };

    [[nodiscard]] static std::vector<Block> parsed(const std::string &text);
    [[nodiscard]] static Pieces inlined(const std::string &text, unsigned marks = 0);
    void arrange();
    double breakLines(const Pieces &pieces, double left, double right, double y, double size,
                      unsigned marks);
    [[nodiscard]] Spot spotAt(double x, double y) const;
    [[nodiscard]] const Run *runAt(double x, double y) const;
    [[nodiscard]] std::pair<Spot, Spot> selection() const;
    [[nodiscard]] std::string textBetween(Spot from, Spot to) const;
    void selectWord(Spot spot);

    std::vector<Block> blocks_;
    bool plain_ = false;
    std::vector<Line> lines_;
    std::vector<Stroke> strokes_; // of tables and rules
    double arrangedWidth_ = -1;
    double total_ = 0;
    double widest_ = 0;
    Spot anchor_, end_;
    bool selecting_ = false;
};

// Opens an address with the program the system has for it.
void openAddress(const std::string &address);

} // namespace eggbert::ui
