// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/foundation/result.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace omega {

class JsonValue {
public:
    using Array = std::vector<JsonValue>;
    using Object = std::map<std::string, JsonValue>;

    enum class Type { Null, Bool, Number, String, Array, Object };

    JsonValue() : data_(std::monostate{}) {}
    JsonValue(std::nullptr_t) : data_(std::monostate{}) {}
    JsonValue(bool b) : data_(b) {}
    JsonValue(int v) : data_(static_cast<double>(v)) {}
    JsonValue(int64_t v) : data_(static_cast<double>(v)) {}
    JsonValue(uint64_t v) : data_(static_cast<double>(v)) {}
    JsonValue(double v) : data_(v) {}
    JsonValue(const char* s) : data_(std::string(s)) {}
    JsonValue(std::string s) : data_(std::move(s)) {}
    JsonValue(Array a) : data_(std::move(a)) {}
    JsonValue(Object o) : data_(std::move(o)) {}

    static JsonValue make_array() { return JsonValue(Array{}); }
    static JsonValue make_object() { return JsonValue(Object{}); }

    [[nodiscard]] Type type() const noexcept;
    [[nodiscard]] bool is_null() const noexcept { return type() == Type::Null; }
    [[nodiscard]] bool is_bool() const noexcept { return type() == Type::Bool; }
    [[nodiscard]] bool is_number() const noexcept { return type() == Type::Number; }
    [[nodiscard]] bool is_string() const noexcept { return type() == Type::String; }
    [[nodiscard]] bool is_array() const noexcept { return type() == Type::Array; }
    [[nodiscard]] bool is_object() const noexcept { return type() == Type::Object; }

    [[nodiscard]] bool as_bool(bool fallback = false) const noexcept;
    [[nodiscard]] double as_number(double fallback = 0.0) const noexcept;
    [[nodiscard]] int64_t as_int64(int64_t fallback = 0) const noexcept;
    [[nodiscard]] uint64_t as_uint64(uint64_t fallback = 0) const noexcept;
    [[nodiscard]] const std::string& as_string() const;
    [[nodiscard]] const Array& as_array() const;
    [[nodiscard]] Array& as_array();
    [[nodiscard]] const Object& as_object() const;
    [[nodiscard]] Object& as_object();

    [[nodiscard]] const JsonValue* find(std::string_view key) const noexcept;
    JsonValue& operator[](const std::string& key);

    [[nodiscard]] std::string dump(int indent = -1) const;
    static Result<JsonValue> parse(std::string_view text);

private:
    std::variant<std::monostate, bool, double, std::string, Array, Object> data_;
};

} // namespace omega
