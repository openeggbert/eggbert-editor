// SPDX-License-Identifier: GPL-3.0-only
#include "base/xml.hpp"

#include "base/text.hpp"

namespace eggbert {

namespace {

constexpr std::string_view space = " \t\r\n";

bool takePrefix(std::string_view &text, std::string_view prefix) {
    if (!text.starts_with(prefix)) {
        return false;
    }
    text.remove_prefix(prefix.size());
    return true;
}

void skipSpace(std::string_view &text) {
    text.remove_prefix(std::min(text.size(), text.find_first_not_of(space)));
}

std::string_view takeName(std::string_view &text) {
    const auto end = text.find_first_of(" \t\r\n/>=<\"'&?");
    const auto name = text.substr(0, end);
    text.remove_prefix(name.size());
    return name;
}

} // namespace

bool XmlReader::decode(std::string_view raw, std::string &into) {
    while (!raw.empty()) {
        const auto mark = raw.find('&');
        into += raw.substr(0, mark);
        if (mark == std::string_view::npos) {
            break;
        }
        raw.remove_prefix(mark + 1);
        const auto end = raw.find(';');
        if (end == std::string_view::npos) {
            return false;
        }
        const auto entity = raw.substr(0, end);
        raw.remove_prefix(end + 1);
        if (entity == "lt") {
            into += '<';
        } else if (entity == "gt") {
            into += '>';
        } else if (entity == "amp") {
            into += '&';
        } else if (entity == "quot") {
            into += '"';
        } else if (entity == "apos") {
            into += '\'';
        } else if (entity.starts_with('#')) {
            const bool hex = entity.starts_with("#x");
            const auto code = text::toInteger(entity.substr(hex ? 2 : 1), hex ? 16 : 10);
            if (!code || *code <= 0 || *code > 0x10FFFF) {
                return false;
            }
            into += text::encode(static_cast<char32_t>(*code));
        } else {
            return false;
        }
    }
    return true;
}

XmlReader::Token XmlReader::next() {
    if (token_ == Token::error || token_ == Token::finished) {
        return token_;
    }
    if (closePending_) {
        closePending_ = false;
        open_.pop_back();
        return token_ = Token::end;
    }
    text_.clear();
    while (!rest_.empty()) {
        if (!rest_.starts_with('<')) {
            const auto end = rest_.find('<');
            if (!decode(rest_.substr(0, end), text_)) {
                return fail();
            }
            rest_.remove_prefix(std::min(rest_.size(), end));
        } else if (takePrefix(rest_, "<![CDATA[")) {
            const auto end = rest_.find("]]>");
            if (end == std::string_view::npos) {
                return fail();
            }
            text_ += rest_.substr(0, end);
            rest_.remove_prefix(end + 3);
        } else if (rest_.starts_with("<!--") || rest_.starts_with("<?") ||
                   rest_.starts_with("<!")) {
            const std::string_view closing = rest_.starts_with("<!--") ? "-->"
                                             : rest_.starts_with("<?") ? "?>"
                                                                       : ">";
            const auto end = rest_.find(closing, 2);
            if (end == std::string_view::npos) {
                return fail();
            }
            rest_.remove_prefix(end + closing.size());
        } else if (!text_.empty() && !open_.empty()) {
            return token_ = Token::text;
        } else if (takePrefix(rest_, "</")) {
            name_ = takeName(rest_);
            skipSpace(rest_);
            if (open_.empty() || open_.back() != name_ || !takePrefix(rest_, ">")) {
                return fail();
            }
            open_.pop_back();
            return token_ = Token::end;
        } else {
            rest_.remove_prefix(1);
            name_ = takeName(rest_);
            attributes_.clear();
            if (name_.empty() || (open_.empty() && sawRoot_)) {
                return fail();
            }
            sawRoot_ = true;
            while (true) {
                skipSpace(rest_);
                if (takePrefix(rest_, "/>")) {
                    closePending_ = true;
                    break;
                }
                if (takePrefix(rest_, ">")) {
                    break;
                }
                const std::string key(takeName(rest_));
                skipSpace(rest_);
                if (key.empty() || !takePrefix(rest_, "=")) {
                    return fail();
                }
                skipSpace(rest_);
                const char quote = rest_.empty() ? '\0' : rest_.front();
                const auto end = rest_.find(quote, 1);
                if ((quote != '"' && quote != '\'') || end == std::string_view::npos ||
                    !decode(rest_.substr(1, end - 1), attributes_[key])) {
                    return fail();
                }
                rest_.remove_prefix(end + 1);
            }
            open_.push_back(name_);
            return token_ = Token::start;
        }
    }
    if (!open_.empty() || !sawRoot_ || !text::trimmed(text_).empty()) {
        return fail();
    }
    return token_ = Token::finished;
}

std::string XmlReader::attribute(const std::string &name) const {
    const auto found = attributes_.find(name);
    return found == attributes_.end() ? std::string() : found->second;
}

std::string XmlReader::elementText() {
    const auto depth = open_.size();
    std::string result;
    while (true) {
        const auto token = next();
        if (token == Token::text && open_.size() == depth) {
            result += text_;
        } else if (token == Token::error || token == Token::finished ||
                   (token == Token::end && open_.size() < depth)) {
            return result;
        }
    }
}

void XmlReader::skipElement() {
    static_cast<void>(elementText());
}

std::string xmlEscaped(std::string_view text) {
    std::string result;
    for (const char c : text) {
        switch (c) {
        case '<':
            result += "&lt;";
            break;
        case '>':
            result += "&gt;";
            break;
        case '&':
            result += "&amp;";
            break;
        case '"':
            result += "&quot;";
            break;
        default:
            result += c;
        }
    }
    return result;
}

} // namespace eggbert
