#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace liveedit {

// A tiny, dependency-free JSON value used by the wire protocol.
//
// The mod deliberately does not depend on matjson for the transport layer so
// that the protocol code can be compiled and unit tested outside of Geode
// (see tests/). It only has to support the subset of JSON that the relay
// protocol uses.
class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json>;

    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool value) : m_type(Type::Bool), m_bool(value) {}
    Json(int value) : m_type(Type::Number), m_number(static_cast<double>(value)) {}
    Json(int64_t value) : m_type(Type::Number), m_number(static_cast<double>(value)) {}
    Json(uint64_t value) : m_type(Type::Number), m_number(static_cast<double>(value)) {}
    Json(double value) : m_type(Type::Number), m_number(value) {}
    Json(char const* value) : m_type(Type::String), m_string(value ? value : "") {}
    Json(std::string value) : m_type(Type::String), m_string(std::move(value)) {}
    Json(std::string_view value) : m_type(Type::String), m_string(value) {}

    static Json object() {
        Json j;
        j.m_type = Type::Object;
        return j;
    }
    static Json array() {
        Json j;
        j.m_type = Type::Array;
        return j;
    }

    Type type() const { return m_type; }
    bool isNull() const { return m_type == Type::Null; }
    bool isBool() const { return m_type == Type::Bool; }
    bool isNumber() const { return m_type == Type::Number; }
    bool isString() const { return m_type == Type::String; }
    bool isArray() const { return m_type == Type::Array; }
    bool isObject() const { return m_type == Type::Object; }

    // Object access ---------------------------------------------------------
    // Inserts a null member when the key is missing (unless `find` is used).
    Json& operator[](std::string const& key);
    Json const* find(std::string const& key) const;
    bool has(std::string const& key) const;
    void set(std::string key, Json value);
    Object const& fields() const { return m_object; }

    // Array access ----------------------------------------------------------
    Json& push(Json value);
    Array const& items() const { return m_array; }
    Array& items() { return m_array; }
    size_t size() const;

    // Typed reads (never throw; fall back to the default) -------------------
    std::string asString(std::string fallback = {}) const;
    double asNumber(double fallback = 0.0) const;
    int64_t asInt(int64_t fallback = 0) const;
    uint64_t asUint(uint64_t fallback = 0) const;
    bool asBool(bool fallback = false) const;

    std::string dump(bool pretty = false) const;
    static std::optional<Json> parse(std::string_view text, std::string* error = nullptr);

private:
    void dumpTo(std::string& out, bool pretty, int depth) const;

    Type m_type = Type::Null;
    bool m_bool = false;
    double m_number = 0.0;
    std::string m_string;
    Array m_array;
    Object m_object;
};

}  // namespace liveedit
