// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace eggbert {

// Reads the parts of a UTF-8 XML document one after another. Enough for
// catalogues: no name spaces, no document type with declarations of its own.
class XmlReader {
public:
    enum class Token { start, end, text, finished, error };

    explicit XmlReader(std::string_view document) : rest_(document) {}

    // An empty element gives start and end.
    Token next();
    // Of the element that started or ended.
    [[nodiscard]] const std::string &name() const { return name_; }
    [[nodiscard]] std::string attribute(const std::string &name) const;
    [[nodiscard]] const std::string &text() const { return text_; }
    // The text up to the end of the element that just started, without that
    // of elements in it.
    std::string elementText();
    void skipElement();
    [[nodiscard]] bool failed() const { return token_ == Token::error; }

private:
    Token fail() { return token_ = Token::error; }
    bool decode(std::string_view raw, std::string &into);
    std::string_view rest_;
    std::vector<std::string> open_;
    std::string name_;
    std::string text_;
    std::map<std::string, std::string> attributes_;
    Token token_ = Token::text;
    bool closePending_ = false;
    bool sawRoot_ = false;
};

[[nodiscard]] std::string xmlEscaped(std::string_view text);

} // namespace eggbert
