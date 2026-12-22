// SPDX-License-Identifier: GPL-3.0-only
#include "base/json.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <locale>
#include <sstream>

#include "base/text.hpp"

namespace eggbert {

namespace {

constexpr int deepest = 200;

// The number a text begins with, and how long it is; 0 when there is none.
std::size_t readNumber(std::string_view from, double &into) {
#if defined(__cpp_lib_to_chars) || defined(_MSC_VER)
    const auto parsed = std::from_chars(from.data(), from.data() + from.size(), into);
    return parsed.ec == std::errc() ? static_cast<std::size_t>(parsed.ptr - from.data()) : 0;
#else
    // The library of macOS reads no fractions with from_chars().
    std::istringstream stream{std::string(from.substr(0, from.find_first_not_of("+-.0123456789eE")))};
    stream.imbue(std::locale::classic());
    if (!(stream >> into)) {
        return 0;
    }
    return stream.eof() ? stream.view().size() : static_cast<std::size_t>(stream.tellg());
#endif
}

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    bool document(Json &into) {
        if (!value(into, 0)) {
            return false;
        }
        space();
        return at_ == text_.size() || fail("garbage at the end of the document");
    }
    [[nodiscard]] const std::string &error() const { return error_; }

private:
    bool fail(const char *reason) {
        if (error_.empty()) {
            error_ = reason;
        }
        return false;
    }
    void space() {
        while (at_ < text_.size() && std::string_view(" \t\r\n").contains(text_[at_])) {
            ++at_;
        }
    }
    bool take(std::string_view word) {
        if (!text_.substr(at_).starts_with(word)) {
            return false;
        }
        at_ += word.size();
        return true;
    }
    std::optional<std::uint32_t> unit() {
        const auto digits = text_.substr(std::min(at_, text_.size()), 4);
        std::uint32_t code = 0;
        const auto parsed =
            std::from_chars(digits.data(), digits.data() + digits.size(), code, 16);
        if (digits.size() != 4 || parsed.ptr != digits.data() + 4) {
            return std::nullopt;
        }
        at_ += 4;
        return code;
    }
    bool string(std::string &into) {
        while (at_ < text_.size() && text_[at_] != '"') {
            const char c = text_[at_++];
            if (static_cast<unsigned char>(c) < 0x20) {
                return fail("illegal value");
            }
            if (c != '\\') {
                into += c;
                continue;
            }
            const char escape = at_ < text_.size() ? text_[at_++] : '\0';
            constexpr std::string_view names = "\"\\/bfnrt";
            constexpr std::string_view codes = "\"\\/\b\f\n\r\t";
            if (const auto known = names.find(escape); known != std::string_view::npos) {
                into += codes[known];
                continue;
            }
            auto code = escape == 'u' ? unit() : std::nullopt;
            if (code && *code >= 0xD800 && *code < 0xDC00 && take("\\u")) {
                const auto low = unit();
                code = low && *low >= 0xDC00 && *low < 0xE000
                           ? std::optional(0x10000 + ((*code - 0xD800) << 10) + (*low - 0xDC00))
                           : std::nullopt;
            }
            if (!code || (*code >= 0xD800 && *code < 0xE000)) {
                return fail("invalid escape sequence");
            }
            into += text::encode(static_cast<char32_t>(*code));
        }
        return take("\"") || fail("unterminated string");
    }
    bool value(Json &into, int depth) {
        if (depth > deepest) {
            return fail("too deeply nested document");
        }
        space();
        if (take("{")) {
            Json::Object object;
            space();
            while (!take("}")) {
                std::string name;
                Json member;
                if (!take("\"")) {
                    return fail("unterminated object");
                }
                if (!string(name)) {
                    return false;
                }
                space();
                if (!take(":")) {
                    return fail("missing name separator");
                }
                if (!value(member, depth + 1)) {
                    return false;
                }
                object.insert_or_assign(std::move(name), std::move(member));
                space();
                if (take(",")) {
                    space();
                    if (text_.substr(at_).starts_with('}')) {
                        return fail("object is missing after a comma");
                    }
                } else if (!text_.substr(at_).starts_with('}')) {
                    return fail("unterminated object");
                }
            }
            into = Json(std::move(object));
            return true;
        }
        if (take("[")) {
            Json::Array array;
            space();
            while (!take("]")) {
                if (!value(array.emplace_back(), depth + 1)) {
                    return false;
                }
                space();
                if (take(",")) {
                    space();
                    if (text_.substr(at_).starts_with(']')) {
                        return fail("illegal value");
                    }
                } else if (!text_.substr(at_).starts_with(']')) {
                    return fail("unterminated array");
                }
            }
            into = Json(std::move(array));
            return true;
        }
        if (take("\"")) {
            std::string characters;
            if (!string(characters)) {
                return false;
            }
            into = Json(std::move(characters));
            return true;
        }
        if (take("true")) {
            into = Json(true);
            return true;
        }
        if (take("false")) {
            into = Json(false);
            return true;
        }
        if (take("null")) {
            into = Json();
            return true;
        }
        const auto rest = text_.substr(at_);
        double number = 0;
        const auto length =
            !rest.empty() && (rest[0] == '-' || (rest[0] >= '0' && rest[0] <= '9'))
                ? readNumber(rest, number)
                : 0;
        if (length == 0 || !std::isfinite(number)) {
            return fail("illegal value");
        }
        at_ += length;
        into = Json(number);
        return true;
    }

    std::string_view text_;
    std::size_t at_ = 0;
    std::string error_;
};

void writeString(std::string &into, std::string_view text) {
    into += '"';
    for (const char c : text) {
        constexpr std::string_view names = "\"\\bfnrt";
        constexpr std::string_view codes = "\"\\\b\f\n\r\t";
        if (const auto known = codes.find(c); known != std::string_view::npos) {
            into += '\\';
            into += names[known];
        } else if (static_cast<unsigned char>(c) < 0x20) {
            into += "\\u" + text::padded(c, 4, '0', 16);
        } else {
            into += c;
        }
    }
    into += '"';
}

std::string numberText(double value) {
    std::array<char, 40> buffer{};
    const bool whole = value == std::floor(value) && std::abs(value) < 9007199254740992.0;
    const auto end =
        whole ? std::to_chars(buffer.data(), buffer.data() + buffer.size(),
                              static_cast<long long>(value))
                    .ptr
              : std::to_chars(buffer.data(), buffer.data() + buffer.size(), value).ptr;
    return {buffer.data(), end};
}

const Json nothing;

} // namespace

Json Json::parse(std::string_view text, std::string *error) {
    Json result;
    Parser parser(text);
    if (!parser.document(result)) {
        if (error != nullptr) {
            *error = parser.error();
        }
        return {};
    }
    return result;
}

std::string Json::write() const {
    std::string result;
    write(result, 0);
    return result + '\n';
}

void Json::write(std::string &into, int depth) const {
    const auto line = [&](int indent) {
        into += '\n';
        into.append(static_cast<std::size_t>(indent) * 4, ' ');
    };
    if (const auto *object = std::get_if<Object>(&value_)) {
        into += '{';
        bool first = true;
        for (const auto &[name, value] : *object) {
            into += first ? "" : ",";
            first = false;
            line(depth + 1);
            writeString(into, name);
            into += ": ";
            value.write(into, depth + 1);
        }
        line(depth);
        into += '}';
    } else if (const auto *list = std::get_if<Array>(&value_)) {
        into += '[';
        for (std::size_t index = 0; index < list->size(); ++index) {
            into += index == 0 ? "" : ",";
            line(depth + 1);
            (*list)[index].write(into, depth + 1);
        }
        line(depth);
        into += ']';
    } else if (const auto *string = std::get_if<std::string>(&value_)) {
        writeString(into, *string);
    } else if (const auto *number = std::get_if<double>(&value_)) {
        into += numberText(*number);
    } else if (const auto *truth = std::get_if<bool>(&value_)) {
        into += *truth ? "true" : "false";
    } else {
        into += "null";
    }
}

const Json &Json::operator[](std::string_view name) const {
    if (const auto *object = std::get_if<Object>(&value_)) {
        if (const auto found = object->find(name); found != object->end()) {
            return found->second;
        }
    }
    return nothing;
}

Json &Json::operator[](std::string_view name) {
    if (!isObject()) {
        value_ = Object();
    }
    auto &object = std::get<Object>(value_);
    const auto found = object.find(name);
    return found != object.end() ? found->second : object[std::string(name)];
}

const Json::Array &Json::array() const {
    static const Array none;
    const auto *list = std::get_if<Array>(&value_);
    return list != nullptr ? *list : none;
}

std::string Json::text() const {
    const auto *string = std::get_if<std::string>(&value_);
    return string != nullptr ? *string : std::string();
}

double Json::number(double otherwise) const {
    const auto *value = std::get_if<double>(&value_);
    return value != nullptr ? *value : otherwise;
}

int Json::integer(int otherwise) const {
    const auto value = number(otherwise);
    return value == std::floor(value) && std::abs(value) < 2147483648.0 ? static_cast<int>(value)
                                                                        : otherwise;
}

bool Json::flag() const {
    const auto *value = std::get_if<bool>(&value_);
    return value != nullptr && *value;
}

std::string Json::shown() const {
    if (const auto *value = std::get_if<double>(&value_)) {
        return numberText(*value);
    }
    if (const auto *value = std::get_if<bool>(&value_)) {
        return *value ? "true" : "false";
    }
    return text();
}

} // namespace eggbert
