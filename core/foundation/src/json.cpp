// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/foundation/json.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <stdexcept>

namespace omega {

namespace {

void append_escaped(std::string& out, const std::string& s) {
    out.push_back('"');
    for (char raw_c : s) {
        const auto c = static_cast<unsigned char>(raw_c);
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (c < 0x20U) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    out.push_back('"');
}

void dump_impl(std::string& out, const JsonValue& v, int indent, int depth) {
    const auto nl = [&](int d) {
        if (indent >= 0) {
            out.push_back('\n');
            out.append(static_cast<std::size_t>(indent * d), ' ');
        }
    };

    switch (v.type()) {
    case JsonValue::Type::Null:
        out += "null";
        break;
    case JsonValue::Type::Bool:
        out += v.as_bool() ? "true" : "false";
        break;
    case JsonValue::Type::Number: {
        const double num = v.as_number();
        if (!std::isfinite(num)) {
            out += "null";
        } else if (std::floor(num) == num && std::abs(num) < 9e15) {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.0f", num);
            out += buf;
        } else {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.12g", num);
            out += buf;
        }
        break;
    }
    case JsonValue::Type::String:
        append_escaped(out, v.as_string());
        break;
    case JsonValue::Type::Array: {
        const auto& arr = v.as_array();
        out.push_back('[');
        if (!arr.empty()) {
            for (std::size_t i = 0; i < arr.size(); ++i) {
                if (i > 0) {
                    out.push_back(',');
                }
                nl(depth + 1);
                dump_impl(out, arr[i], indent, depth + 1);
            }
            nl(depth);
        }
        out.push_back(']');
        break;
    }
    case JsonValue::Type::Object: {
        const auto& obj = v.as_object();
        out.push_back('{');
        if (!obj.empty()) {
            std::size_t idx = 0;
            for (const auto& [k, val] : obj) {
                if (idx++ > 0) {
                    out.push_back(',');
                }
                nl(depth + 1);
                append_escaped(out, k);
                out += (indent >= 0) ? ": " : ":";
                dump_impl(out, val, indent, depth + 1);
            }
            nl(depth);
        }
        out.push_back('}');
        break;
    }
    }
}

void append_utf8(std::string& out, uint32_t cp) {
    if (cp <= 0x7FU) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFU) {
        out.push_back(static_cast<char>(0xC0U | (cp >> 6U)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else if (cp <= 0xFFFFU) {
        out.push_back(static_cast<char>(0xE0U | (cp >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    } else {
        out.push_back(static_cast<char>(0xF0U | (cp >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
    }
}

class Parser {
public:
    explicit Parser(std::string_view src) : src_(src) {}

    Result<JsonValue> parse() {
        skip_ws();
        auto val = parse_value(0);
        if (!val) {
            return val;
        }
        skip_ws();
        if (pos_ != src_.size()) {
            return Error{ErrorCode::ParseError, "Trailing characters in JSON"};
        }
        return val;
    }

private:
    void skip_ws() {
        while (pos_ < src_.size() && (src_[pos_] == ' ' || src_[pos_] == '\t' ||
                                      src_[pos_] == '\n' || src_[pos_] == '\r')) {
            ++pos_;
        }
    }

    Result<JsonValue> parse_value(int depth) {
        if (depth > 128) {
            return Error{ErrorCode::ResourceLimit, "JSON nesting limit exceeded"};
        }
        skip_ws();
        if (pos_ >= src_.size()) {
            return Error{ErrorCode::ParseError, "Unexpected end of JSON"};
        }
        const char ch = src_[pos_];
        if (ch == 'n') {
            if (!consume_literal("null")) {
                return Error{ErrorCode::ParseError, "Invalid literal in JSON"};
            }
            return JsonValue(nullptr);
        }
        if (ch == 't') {
            if (!consume_literal("true")) {
                return Error{ErrorCode::ParseError, "Invalid literal in JSON"};
            }
            return JsonValue(true);
        }
        if (ch == 'f') {
            if (!consume_literal("false")) {
                return Error{ErrorCode::ParseError, "Invalid literal in JSON"};
            }
            return JsonValue(false);
        }
        if (ch == '"') {
            auto s = parse_string();
            if (!s) {
                return s.error();
            }
            return JsonValue(std::move(s.value()));
        }
        if (ch == '[') {
            return parse_array(depth + 1);
        }
        if (ch == '{') {
            return parse_object(depth + 1);
        }
        if (ch == '-' || (ch >= '0' && ch <= '9')) {
            return parse_number();
        }
        return Error{ErrorCode::ParseError, "Invalid token in JSON"};
    }

    bool consume_literal(std::string_view lit) {
        if (src_.substr(pos_, lit.size()) != lit) {
            return false;
        }
        pos_ += lit.size();
        return true;
    }

    Result<std::string> parse_hex4(uint32_t& out) {
        if (pos_ + 4 > src_.size()) {
            return Error{ErrorCode::ParseError, "Truncated \\u escape"};
        }
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = src_[pos_++];
            out <<= 4U;
            if (c >= '0' && c <= '9') {
                out |= static_cast<uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                out |= static_cast<uint32_t>(10 + (c - 'a'));
            } else if (c >= 'A' && c <= 'F') {
                out |= static_cast<uint32_t>(10 + (c - 'A'));
            } else {
                return Error{ErrorCode::ParseError, "Invalid hex digit in \\u escape"};
            }
        }
        return std::string{};
    }

    Result<std::string> parse_string() {
        ++pos_; // skip '"'
        std::string out;
        while (pos_ < src_.size()) {
            const char ch = src_[pos_++];
            if (ch == '"') {
                return out;
            }
            if (ch == '\\') {
                if (pos_ >= src_.size()) {
                    return Error{ErrorCode::ParseError, "Unterminated escape sequence"};
                }
                const char esc = src_[pos_++];
                switch (esc) {
                case '"':
                    out.push_back('"');
                    break;
                case '\\':
                    out.push_back('\\');
                    break;
                case '/':
                    out.push_back('/');
                    break;
                case 'b':
                    out.push_back('\b');
                    break;
                case 'f':
                    out.push_back('\f');
                    break;
                case 'n':
                    out.push_back('\n');
                    break;
                case 'r':
                    out.push_back('\r');
                    break;
                case 't':
                    out.push_back('\t');
                    break;
                case 'u': {
                    uint32_t cp = 0;
                    auto r = parse_hex4(cp);
                    if (!r) {
                        return r.error();
                    }
                    if (cp >= 0xD800U && cp <= 0xDBFFU && src_.substr(pos_, 2) == "\\u") {
                        pos_ += 2;
                        uint32_t low = 0;
                        auto r2 = parse_hex4(low);
                        if (!r2) {
                            return r2.error();
                        }
                        if (low >= 0xDC00U && low <= 0xDFFFU) {
                            cp = 0x10000U + (((cp - 0xD800U) << 10U) | (low - 0xDC00U));
                        }
                    }
                    append_utf8(out, cp);
                    break;
                }
                default:
                    return Error{ErrorCode::ParseError, "Unknown escape in JSON string"};
                }
            } else {
                out.push_back(ch);
            }
        }
        return Error{ErrorCode::ParseError, "Unterminated JSON string"};
    }

    Result<JsonValue> parse_number() {
        const std::size_t start = pos_;
        if (src_[pos_] == '-') {
            ++pos_;
        }
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
        if (pos_ < src_.size() && src_[pos_] == '.') {
            ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) {
                ++pos_;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        }
        const std::string token(src_.substr(start, pos_ - start));
        char* end = nullptr;
        const double val = std::strtod(token.c_str(), &end);
        if (end != token.c_str() + token.size()) {
            return Error{ErrorCode::ParseError, "Invalid JSON number"};
        }
        return JsonValue(val);
    }

    Result<JsonValue> parse_array(int depth) {
        ++pos_; // skip '['
        JsonValue::Array arr;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return JsonValue(std::move(arr));
        }
        while (pos_ < src_.size()) {
            auto item = parse_value(depth);
            if (!item) {
                return item;
            }
            arr.push_back(std::move(item.value()));
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < src_.size() && src_[pos_] == ']') {
                ++pos_;
                return JsonValue(std::move(arr));
            }
            return Error{ErrorCode::ParseError, "Expected ',' or ']' in JSON array"};
        }
        return Error{ErrorCode::ParseError, "Unterminated JSON array"};
    }

    Result<JsonValue> parse_object(int depth) {
        ++pos_; // skip '{'
        JsonValue::Object obj;
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return JsonValue(std::move(obj));
        }
        while (pos_ < src_.size()) {
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != '"') {
                return Error{ErrorCode::ParseError, "Expected string key in JSON object"};
            }
            auto key = parse_string();
            if (!key) {
                return key.error();
            }
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') {
                return Error{ErrorCode::ParseError, "Expected ':' in JSON object"};
            }
            ++pos_;
            auto val = parse_value(depth);
            if (!val) {
                return val;
            }
            obj[std::move(key.value())] = std::move(val.value());
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < src_.size() && src_[pos_] == '}') {
                ++pos_;
                return JsonValue(std::move(obj));
            }
            return Error{ErrorCode::ParseError, "Expected ',' or '}' in JSON object"};
        }
        return Error{ErrorCode::ParseError, "Unterminated JSON object"};
    }

    std::string_view src_;
    std::size_t pos_ = 0;
};

} // namespace

JsonValue::Type JsonValue::type() const noexcept {
    return static_cast<Type>(data_.index());
}

bool JsonValue::as_bool(bool fallback) const noexcept {
    return is_bool() ? std::get<bool>(data_) : fallback;
}

double JsonValue::as_number(double fallback) const noexcept {
    return is_number() ? std::get<double>(data_) : fallback;
}

int64_t JsonValue::as_int64(int64_t fallback) const noexcept {
    return is_number() ? static_cast<int64_t>(std::get<double>(data_)) : fallback;
}

uint64_t JsonValue::as_uint64(uint64_t fallback) const noexcept {
    return is_number() && std::get<double>(data_) >= 0.0
               ? static_cast<uint64_t>(std::get<double>(data_))
               : fallback;
}

const std::string& JsonValue::as_string() const {
    return std::get<std::string>(data_);
}

const JsonValue::Array& JsonValue::as_array() const {
    return std::get<Array>(data_);
}

JsonValue::Array& JsonValue::as_array() {
    return std::get<Array>(data_);
}

const JsonValue::Object& JsonValue::as_object() const {
    return std::get<Object>(data_);
}

JsonValue::Object& JsonValue::as_object() {
    return std::get<Object>(data_);
}

const JsonValue* JsonValue::find(std::string_view key) const noexcept {
    if (!is_object()) {
        return nullptr;
    }
    const auto& obj = std::get<Object>(data_);
    auto it = obj.find(std::string(key));
    return (it == obj.end()) ? nullptr : &it->second;
}

JsonValue& JsonValue::operator[](const std::string& key) {
    if (!is_object()) {
        data_ = Object{};
    }
    return std::get<Object>(data_)[key];
}

std::string JsonValue::dump(int indent) const {
    std::string out;
    dump_impl(out, *this, indent, 0);
    return out;
}

Result<JsonValue> JsonValue::parse(std::string_view text) {
    Parser p(text);
    return p.parse();
}

} // namespace omega
