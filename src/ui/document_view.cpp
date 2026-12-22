// SPDX-License-Identifier: GPL-3.0-only
#include "ui/document_view.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "CNAUI/scene/canvas/GraphicsContext.hpp"
#include "CNAUI/scene/control/ContextMenu.hpp"
#include "CNAUI/scene/text/Text.hpp"

#include "app/drawing.hpp"
#include "base/process.hpp"
#include "base/text.hpp"
#include "ui/controls.hpp"
#include "base/translation.hpp"
#include "ui/theme.hpp"

namespace eggbert::ui {

using cnaui::scene::paint::Color;
using cnaui::scene::text::Font;
using cnaui::scene::text::FontPosture;
using cnaui::scene::text::FontWeight;

namespace {

constexpr double margin = 16;
constexpr double normalSize = 13;
constexpr double lineFactor = 1.4;

double widthOf(const std::string &text, const Font &font) {
    static std::map<std::pair<std::string, std::string>, double> known;
    if (known.size() > 40'000) {
        known.clear();
    }
    const auto key = std::pair(font.getName() + std::to_string(font.getSize()), text);
    if (const auto found = known.find(key); found != known.end()) {
        return found->second;
    }
    cnaui::scene::text::Text measured(text);
    measured.setFont(font);
    return known[key] = measured.getLayoutBounds().getWidth();
}

Font fontOf(double size, bool bold, bool italic, bool code) {
    return Font::font(code ? "Monospaced" : "System",
                      bold ? FontWeight::BOLD : FontWeight::NORMAL,
                      italic ? FontPosture::ITALIC : FontPosture::REGULAR, size);
}

std::size_t leadingSpaces(const std::string &line) {
    const auto first = line.find_first_not_of(' ');
    return first == std::string::npos ? line.size() : first;
}

// "- item" or "12. item": how long the mark is; 0 when it is none.
std::size_t listMark(const std::string &line) {
    if (line.starts_with("- ") || line.starts_with("* ") || line.starts_with("+ ")) {
        return 2;
    }
    std::size_t digits = 0;
    while (digits < line.size() && line[digits] >= '0' && line[digits] <= '9') {
        ++digits;
    }
    return digits > 0 && line.substr(digits).starts_with(". ") ? digits + 2 : 0;
}

bool isRule(const std::string &line) {
    return line.size() >= 3 && line.find_first_not_of('-') == std::string::npos;
}

StringList cellsOf(const std::string &line) {
    auto inner = text::trimmed(line);
    inner = inner.substr(1);
    if (inner.ends_with('|')) {
        inner.pop_back();
    }
    StringList cells{""};
    for (std::size_t i = 0; i < inner.size(); ++i) {
        if (inner[i] == '\\' && i + 1 < inner.size() && inner[i + 1] == '|') {
            cells.back() += '|';
            ++i;
        } else if (inner[i] == '|') {
            cells.push_back("");
        } else {
            cells.back() += inner[i];
        }
    }
    for (auto &cell : cells) {
        cell = text::trimmed(cell);
    }
    return cells;
}

} // namespace

void openAddress(const std::string &address) {
#if defined(_WIN32)
    startDetached("rundll32", {"url.dll,FileProtocolHandler", address}, {});
#elif defined(__APPLE__)
    startDetached("open", {address}, {});
#else
    startDetached("xdg-open", {address}, {});
#endif
}

DocumentView::DocumentView() {
    setFocusTraversable(true);
    addVerticalBar();
    addHorizontalBar();
    linkClicked.connect([](const std::string &address) {
        if (address.starts_with("https://") || address.starts_with("http://")) {
            openAddress(address);
        }
    });
    addEventHandler(MouseEvent::MOUSE_PRESSED, [this](MouseEvent &event) {
        requestFocus();
        if (event.getButton() != MouseButton::PRIMARY) {
            return;
        }
        const auto spot = spotAt(event.getX(), event.getY());
        if (event.getClickCount() == 2) {
            selectWord(spot);
        } else {
            end_ = spot;
            if (!event.isShiftDown()) {
                anchor_ = spot;
            }
            selecting_ = true;
        }
        update();
    });
    addEventHandler(MouseEvent::MOUSE_DRAGGED, [this](MouseEvent &event) {
        if (!selecting_) {
            return;
        }
        auto *bar = verticalBar();
        if (event.getY() < 0 || event.getY() > viewHeight()) {
            const double by = event.getY() < 0 ? event.getY() : event.getY() - viewHeight();
            bar->setValue(std::clamp(bar->getValue() + by, bar->getMin(), bar->getMax()));
        }
        end_ = spotAt(event.getX(), event.getY());
        update();
    });
    addEventHandler(MouseEvent::MOUSE_RELEASED, [this](MouseEvent &event) {
        const bool click = std::exchange(selecting_, false) && anchor_ == end_;
        if (const auto *run = runAt(event.getX(), event.getY());
            click && run != nullptr && !run->link.empty()) {
            linkClicked(std::string(run->link));
        }
    });
    addEventHandler(MouseEvent::MOUSE_MOVED, [this](MouseEvent &event) {
        const auto *run = runAt(event.getX(), event.getY());
        const bool link = run != nullptr && !run->link.empty();
        setCursor(link ? cnaui::scene::Cursor::HAND
                  : run != nullptr ? cnaui::scene::Cursor::TEXT
                                   : cnaui::scene::Cursor::DEFAULT);
        setHint(link ? run->link : std::string());
    });
    addEventHandler(ScrollEvent::SCROLL, [this](ScrollEvent &event) {
        auto *bar = event.getDeltaY() != 0 ? verticalBar() : horizontalBar();
        const double delta = event.getDeltaY() != 0 ? event.getDeltaY() : event.getDeltaX();
        bar->setValue(std::clamp(bar->getValue() - delta / ScrollEvent::NOTCH * 54, bar->getMin(),
                                 bar->getMax()));
        event.consume();
    });
    addEventHandler(KeyEvent::KEY_PRESSED, [this](KeyEvent &event) {
        auto *bar = verticalBar();
        const auto to = [&](double value) {
            bar->setValue(std::clamp(value, bar->getMin(), bar->getMax()));
            event.consume();
        };
        const auto code = event.getCode();
        if (event.isShortcutDown()) {
            if (code == KeyCode::C || code == KeyCode::INSERT) {
                copy();
                event.consume();
            } else if (code == KeyCode::A) {
                selectAll();
                event.consume();
            }
        } else if (code == KeyCode::UP) {
            to(bar->getValue() - 20);
        } else if (code == KeyCode::DOWN) {
            to(bar->getValue() + 20);
        } else if (code == KeyCode::PAGE_UP) {
            to(bar->getValue() - viewHeight() + 20);
        } else if (code == KeyCode::PAGE_DOWN || code == KeyCode::SPACE) {
            to(bar->getValue() + viewHeight() - 20);
        } else if (code == KeyCode::HOME) {
            to(0);
        } else if (code == KeyCode::END) {
            to(bar->getMax());
        }
    });
    using cnaui::scene::input::ContextMenuEvent;
    addEventHandler(ContextMenuEvent::CONTEXT_MENU_REQUESTED, [this](ContextMenuEvent &event) {
        event.consume();
        namespace control = cnaui::scene::control;
        const auto menu = std::make_shared<control::ContextMenu>();
        const auto add = [&](std::string_view text, bool enabled, std::function<void()> run) {
            auto item =
                std::make_shared<control::MenuItem>(mnemonic(translate("QWidgetTextControl", text)));
            item->setDisable(!enabled);
            item->setOnAction(std::move(run));
            menu->getItems().add(item);
        };
        add("&Copy", anchor_ != end_, [this] { copy(); });
        if (const auto *run = runAt(event.getX(), event.getY()); run != nullptr && !run->link.empty()) {
            add("Copy &Link Location", true, [link = run->link] {
                copyToClipboard(link);
            });
        }
        add("Select All", true, [this] { selectAll(); });
        getProperties()["menu"] = menu;
        menu->show(*this, event.getScreenX(), event.getScreenY());
    });
}

// ---- Reading Markdown

DocumentView::Pieces DocumentView::inlined(const std::string &text, unsigned marks) {
    Pieces result;
    std::string plainText;
    const auto flush = [&] {
        if (!plainText.empty()) {
            result.push_back({std::exchange(plainText, {}), marks, {}});
        }
    };
    const auto isWord = [&](std::size_t at) {
        return at < text.size() && (std::isalnum(static_cast<unsigned char>(text[at])) != 0 ||
                                    static_cast<unsigned char>(text[at]) >= 0x80);
    };
    for (std::size_t i = 0; i < text.size();) {
        if (text[i] == '\\' && i + 1 < text.size() &&
            std::ispunct(static_cast<unsigned char>(text[i + 1])) != 0) {
            plainText += text[i + 1];
            i += 2;
            continue;
        }
        if (text[i] == '`') {
            if (const auto end = text.find('`', i + 1); end != std::string::npos) {
                flush();
                result.push_back({text.substr(i + 1, end - i - 1), marks | code, {}});
                i = end + 1;
                continue;
            }
        }
        if (text[i] == '*') {
            const std::string mark = text.substr(i).starts_with("**") ? "**" : "*";
            // Not a mark with a space inside: "3 * 4".
            const auto begin = i + mark.size();
            if (begin < text.size() && text[begin] != ' ') {
                auto end = text.find(mark, begin + 1);
                while (mark.size() == 1 && end != std::string::npos && end + 1 < text.size() &&
                       text[end + 1] == '*') {
                    end = text.find(mark, end + 2);
                }
                if (end != std::string::npos && text[end - 1] != ' ' &&
                    (mark.size() == 2 || !isWord(end + 1))) {
                    flush();
                    const auto inner = inlined(text.substr(begin, end - begin),
                                               marks | (mark.size() == 2 ? bold : italic));
                    result.insert(result.end(), inner.begin(), inner.end());
                    i = end + mark.size();
                    continue;
                }
            }
        }
        if (text[i] == '[') {
            const auto close = text.find("](", i);
            const auto end = close == std::string::npos ? close : text.find(')', close);
            if (end != std::string::npos) {
                flush();
                for (auto piece : inlined(text.substr(i + 1, close - i - 1), marks)) {
                    piece.link = text.substr(close + 2, end - close - 2);
                    result.push_back(piece);
                }
                i = end + 1;
                continue;
            }
        }
        if (text[i] == '<' && text.substr(i + 1).starts_with("http")) {
            if (const auto end = text.find('>', i); end != std::string::npos) {
                flush();
                const auto address = text.substr(i + 1, end - i - 1);
                result.push_back({address, marks, address});
                i = end + 1;
                continue;
            }
        }
        if (text.substr(i, 8) == "https://" && !isWord(i == 0 ? text.size() : i - 1)) {
            auto end = text.find_first_of(" \t\n)>\"", i);
            end = end == std::string::npos ? text.size() : end;
            while (end > i && std::string_view(".,;:!?").contains(text[end - 1])) {
                --end;
            }
            flush();
            const auto address = text.substr(i, end - i);
            result.push_back({address, marks, address});
            i = end;
            continue;
        }
        plainText += text[i++];
    }
    flush();
    return result;
}

std::vector<DocumentView::Block> DocumentView::parsed(const std::string &source) {
    std::vector<Block> blocks;
    std::string open; // the text of the paragraph or item being read
    Block current;
    const auto finish = [&] {
        if (!open.empty()) {
            current.pieces = inlined(std::exchange(open, {}));
            blocks.push_back(std::exchange(current, {}));
        }
    };
    const auto lines = text::split(text::replaced(source, "\r", ""), '\n');
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const auto &line = lines[i];
        const auto spaces = leadingSpaces(line);
        const auto content = text::trimmed(line);
        if (content.starts_with("```")) {
            finish();
            Block block{Kind::code, 0, {}, {}, {}};
            for (++i; i < lines.size() && !text::trimmed(lines[i]).starts_with("```"); ++i) {
                block.pieces.push_back({lines[i], code, {}});
            }
            blocks.push_back(block);
        } else if (content.empty()) {
            finish();
        } else if (content.starts_with('#') && spaces == 0) {
            finish();
            const auto level = content.find_first_not_of('#');
            if (level != std::string::npos) {
                blocks.push_back({Kind::heading, static_cast<int>(level), {},
                                  inlined(text::trimmed(content.substr(level))), {}});
            }
        } else if (isRule(content)) {
            finish();
            blocks.push_back({Kind::rule, 0, {}, {}, {}});
        } else if (content.starts_with('|')) {
            finish();
            Block block{Kind::table, 0, {}, {}, {}};
            for (; i < lines.size() && text::trimmed(lines[i]).starts_with('|'); ++i) {
                if (lines[i].find_first_not_of("|-: ") == std::string::npos) {
                    continue; // the line under the header
                }
                std::vector<Pieces> row;
                for (const auto &cell : cellsOf(lines[i])) {
                    row.push_back(inlined(cell, block.rows.empty() ? unsigned{bold} : 0u));
                }
                block.rows.push_back(row);
            }
            --i;
            blocks.push_back(block);
        } else if (const auto mark = listMark(content); mark > 0) {
            finish();
            current = {Kind::item, static_cast<int>(spaces / 2),
                       mark == 2 ? std::string("•") : content.substr(0, mark - 1), {}, {}};
            open = content.substr(mark);
        } else {
            open += (open.empty() ? "" : " ") + content;
        }
    }
    finish();
    return blocks;
}

void DocumentView::setMarkdown(const std::string &text) {
    plain_ = false;
    blocks_ = parsed(text);
    arrangedWidth_ = -1;
    anchor_ = end_ = {};
    requestLayout();
    update();
}

void DocumentView::setPlainText(const std::string &text) {
    plain_ = true;
    blocks_.clear();
    if (!text.empty()) {
        blocks_.push_back({Kind::code, 0, {}, {}, {}});
    }
    for (const auto &line :
         text::split(text::replaced(text, "\r", ""), '\n', text.empty())) {
        blocks_[0].pieces.push_back({text::replaced(line, "\t", "        "), code, {}});
    }
    arrangedWidth_ = -1;
    anchor_ = end_ = {};
    requestLayout();
    update();
}

std::string DocumentView::toPlainText() const {
    std::string all;
    const auto add = [&](const Pieces &pieces) {
        for (const auto &piece : pieces) {
            all += piece.text;
        }
    };
    for (const auto &block : blocks_) {
        if (block.kind == Kind::code) {
            for (const auto &piece : block.pieces) {
                all += piece.text + '\n';
            }
            continue;
        }
        if (block.kind == Kind::table) {
            for (const auto &row : block.rows) {
                for (std::size_t cell = 0; cell < row.size(); ++cell) {
                    all += cell > 0 ? "\t" : "";
                    add(row[cell]);
                }
                all += '\n';
            }
            continue;
        }
        if (block.kind == Kind::item) {
            all += block.mark + ' ';
        }
        add(block.pieces);
        all += '\n';
    }
    return all;
}

// ---- Laying out

double DocumentView::breakLines(const Pieces &pieces, double left, double right, double y,
                                double size, unsigned marks) {
    const double height = std::round(size * lineFactor);
    Line line{y, height, {}, false, false, false};
    double x = left;
    const auto newLine = [&](bool wraps) {
        line.wraps = wraps;
        lines_.push_back(std::exchange(line, {}));
        y += height;
        line.y = y;
        line.height = height;
        x = left;
    };
    for (const auto &piece : pieces) {
        const auto all = piece.marks | marks;
        const auto font = fontOf((all & code) != 0 ? size - 1 : size, (all & bold) != 0,
                                 (all & italic) != 0, (all & code) != 0 || plain_);
        Run run{{}, font, x, 0, (all & code) != 0, piece.link};
        const auto keep = [&] {
            if (!run.text.empty()) {
                run.width = widthOf(run.text, font);
                x = run.x + run.width;
                line.runs.push_back(run);
                run.text.clear();
            }
            run.x = x;
        };
        std::size_t at = 0;
        while (at < piece.text.size()) {
            // A word with the spaces before it.
            auto end = piece.text.find_first_not_of(' ', at);
            end = end == std::string::npos ? piece.text.size() : piece.text.find(' ', end);
            end = end == std::string::npos ? piece.text.size() : end;
            auto word = piece.text.substr(at, end - at);
            if (run.x + widthOf(run.text + word, font) > right && x + widthOf(run.text, font) > left) {
                keep();
                newLine(true);
                run.x = x;
                word = word.substr(std::min(word.find_first_not_of(' '), word.size()));
            }
            // What is wider than a whole line, like a long path, is cut anywhere.
            while (word.size() > 1 && widthOf(word, font) > right - left) {
                std::size_t fits = 0;
                for (std::size_t next = 1; next <= word.size(); ++next) {
                    if (next < word.size() && (word[next] & 0xC0) == 0x80) {
                        continue; // within a character
                    }
                    if (fits > 0 && widthOf(word.substr(0, next), font) > right - left) {
                        break;
                    }
                    fits = next;
                }
                if (fits >= word.size()) {
                    break;
                }
                run.text += word.substr(0, fits);
                word.erase(0, fits);
                keep();
                newLine(true);
                lines_.back().cut = true;
                run.x = x;
            }
            run.text += word;
            at = end;
        }
        keep();
    }
    if (!line.runs.empty() || pieces.empty()) {
        newLine(false);
    }
    return y;
}

void DocumentView::arrange() {
    const double width = viewWidth();
    if (arrangedWidth_ == width || width <= 0) {
        return;
    }
    arrangedWidth_ = width;
    lines_.clear();
    strokes_.clear();
    widest_ = 0;
    const double right = std::max(width - margin, margin + 120);
    double y = margin;
    for (const auto &block : blocks_) {
        switch (block.kind) {
        case Kind::heading: {
            const double size = block.level == 1 ? 22 : block.level == 2 ? 17.5 : 14.5;
            y += lines_.empty() ? 0 : size * 0.6;
            y = breakLines(block.pieces, margin, right, y, size, bold) + size * 0.35;
            break;
        }
        case Kind::paragraph:
            y = breakLines(block.pieces, margin, right, y, normalSize, 0) + 9;
            break;
        case Kind::item: {
            const double left = margin + 14 + 20 * block.level;
            const auto first = lines_.size();
            const auto font = fontOf(normalSize, false, false, false);
            const double markWidth = widthOf(block.mark + " ", font);
            y = breakLines(block.pieces, left + std::max(12.0, markWidth), right, y, normalSize, 0) + 4;
            if (first < lines_.size()) {
                auto &runs = lines_[first].runs;
                runs.insert(runs.begin(), Run{block.mark + " ", font, left, markWidth, false, {}});
            }
            break;
        }
        case Kind::code: {
            if (plain_) {
                for (const auto &piece : block.pieces) {
                    if (piece.text.empty()) {
                        const double height = std::round(normalSize * lineFactor);
                        lines_.push_back({y, height, {}, false, false, false});
                        y += height;
                    } else {
                        y = breakLines({{piece.text, 0, {}}}, margin, right, y, normalSize, 0);
                    }
                }
                break;
            }
            const auto font = fontOf(normalSize - 1, false, false, true);
            const double height = std::round(font.getSize() * lineFactor);
            y += 4;
            for (const auto &piece : block.pieces) {
                const double wide = piece.text.empty() ? 0 : widthOf(piece.text, font);
                lines_.push_back({y, height,
                                  {Run{piece.text, font, margin + 8, wide, false, {}}},
                                  false, true, false});
                widest_ = std::max(widest_, margin * 2 + wide);
                y += height;
            }
            y += 12;
            break;
        }
        case Kind::rule:
            strokes_.push_back({margin, y + 6, right - margin, 1});
            y += 14;
            break;
        case Kind::table: {
            // Columns share the width by what they need.
            std::vector<double> needed;
            for (const auto &row : block.rows) {
                needed.resize(std::max(needed.size(), row.size()));
                for (std::size_t cell = 0; cell < row.size(); ++cell) {
                    double wide = 13;
                    for (const auto &piece : row[cell]) {
                        wide += widthOf(piece.text,
                                        fontOf(normalSize, (piece.marks & bold) != 0, false,
                                               (piece.marks & code) != 0));
                    }
                    needed[cell] = std::max(needed[cell], std::ceil(wide));
                }
            }
            const double room = right - margin;
            double sum = 0;
            for (const double each : needed) {
                sum += each;
            }
            if (sum > room) {
                // Short columns keep their width, long ones give way.
                const double fair = room / static_cast<double>(needed.size());
                double fixed = 0, longer = 0;
                for (const double each : needed) {
                    (each <= fair ? fixed : longer) += each;
                }
                for (double &each : needed) {
                    if (each > fair) {
                        each = std::floor(each / longer * (room - fixed));
                    }
                }
                sum = room;
            }
            const double top = y;
            for (const auto &row : block.rows) {
                strokes_.push_back({margin, y, sum, 1});
                double below = y;
                double x = margin;
                for (std::size_t cell = 0; cell < row.size(); ++cell) {
                    if (!row[cell].empty()) {
                        below = std::max(below, breakLines(row[cell], x + 6, x + needed[cell] - 6,
                                                           y + 4, normalSize, 0));
                    }
                    x += needed[cell];
                }
                y = std::max(below, y + 20) + 3;
            }
            strokes_.push_back({margin, y, sum, 1});
            double x = margin;
            strokes_.push_back({x, top, 1, y - top});
            for (const double each : needed) {
                x += each;
                strokes_.push_back({x, top, 1, y - top + 1});
            }
            y += 12;
            break;
        }
        }
    }
    total_ = y + margin;
    setBar(horizontalBar(), widest_ - width, width, 40);
    setBar(verticalBar(), total_ - viewHeight(), viewHeight(), 40);
}

void DocumentView::resized() {
    arrangedWidth_ = -1;
    arrange();
    setBar(verticalBar(), total_ - viewHeight(), viewHeight(), 40);
}

// ---- Selecting

DocumentView::Spot DocumentView::spotAt(double x, double y) const {
    const_cast<DocumentView *>(this)->arrange();
    x += horizontalBar()->getValue();
    y += verticalBar()->getValue();
    // The nearest line: of those at this height the one nearest sideways,
    // which is a cell of a table.
    std::size_t best = 0;
    double bestDistance = 1e18;
    for (std::size_t index = 0; index < lines_.size(); ++index) {
        const auto &line = lines_[index];
        if (line.runs.empty()) {
            continue;
        }
        const double above = std::max({0.0, line.y - y, y - line.y - line.height});
        const double aside = std::max({0.0, line.runs.front().x - x,
                                       x - line.runs.back().x - line.runs.back().width});
        const double distance = above * 10'000 + aside;
        if (distance < bestDistance) {
            bestDistance = distance;
            best = index;
        }
    }
    if (lines_.empty() || lines_[best].runs.empty()) {
        return {};
    }
    const auto &runs = lines_[best].runs;
    std::size_t index = 0;
    while (index + 1 < runs.size() && x >= runs[index + 1].x) {
        ++index;
    }
    const auto &run = runs[index];
    std::size_t byte = 0;
    double before = 0;
    for (const auto character : text::decode(run.text)) {
        const auto next = byte + text::encode(character).size();
        const double after = widthOf(run.text.substr(0, next), run.font);
        if (x < run.x + (before + after) / 2) {
            break;
        }
        byte = next;
        before = after;
    }
    return {best, index, byte};
}

const DocumentView::Run *DocumentView::runAt(double x, double y) const {
    const_cast<DocumentView *>(this)->arrange();
    x += horizontalBar()->getValue();
    y += verticalBar()->getValue();
    for (const auto &line : lines_) {
        if (y < line.y || y >= line.y + line.height) {
            continue;
        }
        for (const auto &run : line.runs) {
            if (x >= run.x && x < run.x + run.width) {
                return &run;
            }
        }
    }
    return nullptr;
}

std::pair<DocumentView::Spot, DocumentView::Spot> DocumentView::selection() const {
    return {std::min(anchor_, end_), std::max(anchor_, end_)};
}

std::string DocumentView::textBetween(Spot from, Spot to) const {
    std::string result;
    for (std::size_t index = from.line; index <= to.line && index < lines_.size(); ++index) {
        const auto &runs = lines_[index].runs;
        for (std::size_t run = 0; run < runs.size(); ++run) {
            const Spot begin{index, run, 0}, end{index, run, runs[run].text.size()};
            const auto first = std::max(begin, from), last = std::min(end, to);
            if (first < last) {
                result += runs[run].text.substr(first.byte, last.byte - first.byte);
            }
        }
        if (index < to.line) {
            if (!lines_[index].cut) {
                result += lines_[index].wraps ? ' ' : '\n';
            }
        }
    }
    return result;
}

std::string DocumentView::selectedText() const {
    const auto [from, to] = selection();
    return from == to ? std::string() : textBetween(from, to);
}

void DocumentView::selectAll() {
    arrange();
    anchor_ = {};
    end_ = {};
    if (!lines_.empty()) {
        const auto &runs = lines_.back().runs;
        end_ = {lines_.size() - 1, runs.empty() ? 0 : runs.size() - 1,
                runs.empty() ? 0 : runs.back().text.size()};
    }
    update();
}

void DocumentView::selectWord(Spot spot) {
    if (spot.line >= lines_.size() || lines_[spot.line].runs.empty()) {
        return;
    }
    const auto &word = lines_[spot.line].runs[spot.run].text;
    const auto isPart = [&](std::size_t at) {
        const auto c = static_cast<unsigned char>(word[at]);
        return c >= 0x80 || std::isalnum(c) != 0 || c == '_';
    };
    auto from = spot.byte, to = spot.byte;
    while (from > 0 && isPart(from - 1)) {
        --from;
    }
    while (to < word.size() && isPart(to)) {
        ++to;
    }
    anchor_ = {spot.line, spot.run, from};
    end_ = {spot.line, spot.run, to};
}

void DocumentView::copy() const {
    if (const auto selected = selectedText(); !selected.empty()) {
        copyToClipboard(selected);
    }
}

void DocumentView::paint(GraphicsContext &graphics, double width, double height) {
    arrange();
    const auto &colours = palette();
    const Drawing drawing(graphics);
    drawing.fill(Area(0, 0, width, height), colours.border);
    drawing.fill(Area(1, 1, width - 2, height - 2), colours.base);
    drawing.clip(Area(1, 1, width - 2, height - 2));
    const double left = -horizontalBar()->getValue(), top = -verticalBar()->getValue();
    graphics.setTextAlign(cnaui::scene::text::TextAlignment::LEFT);
    graphics.setTextBaseline(cnaui::geometry::VPos::TOP);
    const auto [from, to] = selection();
    for (std::size_t index = 0; index < lines_.size(); ++index) {
        const auto &line = lines_[index];
        const double y = line.y + top;
        if (y + line.height < 0 || y > height) {
            continue;
        }
        if (line.shaded) {
            drawing.fill(Area(margin + left, y, std::max(width, widest_) - 2 * margin, line.height),
                         colours.alternateBase);
        }
        for (std::size_t at = 0; at < line.runs.size(); ++at) {
            const auto &run = line.runs[at];
            const double x = run.x + left;
            if (run.isCode && !line.shaded) {
                drawing.fill(Area(x - 1, y + 1, run.width + 2, line.height - 2),
                             colours.alternateBase);
            }
            const Spot begin{index, at, 0}, end{index, at, run.text.size()};
            if (const auto first = std::max(begin, from), last = std::min(end, to); first < last) {
                const double start = widthOf(run.text.substr(0, first.byte), run.font);
                const double stop = widthOf(run.text.substr(0, last.byte), run.font);
                drawing.fill(Area(x + start, y, stop - start, line.height),
                             colours.inactiveHighlight);
            }
            graphics.setFont(run.font);
            graphics.setFill(Color(run.link.empty() ? colours.text : colours.link));
            const double down = std::round((line.height - run.font.getSize() * 1.17) / 2);
            graphics.fillText(run.text, x, y + down);
            if (!run.link.empty()) {
                drawing.fill(Area(x, y + line.height - 3, run.width, 1), colours.link);
            }
        }
    }
    for (const auto &stroke : strokes_) {
        drawing.fill(Area(stroke.x + left, stroke.y + top, stroke.width, stroke.height),
                     colours.border);
    }
    drawing.restore();
}

} // namespace eggbert::ui
