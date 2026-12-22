// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace eggbert {

// A JSON value. Reading something that is not there, or of another type,
// gives the neutral value of the asked type.
class Json {
public:
    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json, std::less<>>;

    Json() = default;
    Json(bool value) : value_(value) {}
    Json(double value) : value_(value) {}
    Json(int value) : value_(static_cast<double>(value)) {}
    Json(std::string value) : value_(std::move(value)) {}
    Json(const char *value) : value_(std::string(value)) {}
    Json(Array value) : value_(std::move(value)) {}
    Json(Object value) : value_(std::move(value)) {}

    // Null and the reason in `error` when the text is not JSON.
    [[nodiscard]] static Json parse(std::string_view text, std::string *error = nullptr);
    // Indented by four spaces, members sorted by name, with a line break at
    // the end.
    [[nodiscard]] std::string write() const;

    [[nodiscard]] bool isObject() const { return std::holds_alternative<Object>(value_); }
    [[nodiscard]] bool isArray() const { return std::holds_alternative<Array>(value_); }
    [[nodiscard]] const Json &operator[](std::string_view name) const;
    Json &operator[](std::string_view name);
    [[nodiscard]] const Array &array() const;
    [[nodiscard]] std::string text() const;
    [[nodiscard]] double number(double otherwise = 0) const;
    // `otherwise` also for a number that is not whole.
    [[nodiscard]] int integer(int otherwise = 0) const;
    [[nodiscard]] bool flag() const;
    // A text, number or truth value as text, for showing it.
    [[nodiscard]] std::string shown() const;

private:
    void write(std::string &into, int depth) const;
    std::variant<std::monostate, bool, double, std::string, Array, Object> value_;
};

} // namespace eggbert
