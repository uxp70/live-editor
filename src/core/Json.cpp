#include "Json.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

namespace liveedit {

namespace {

// Floating point conversions go through classic-locale streams rather than
// std::from_chars / std::to_chars, which some build targets do not provide for
// doubles (macOS before 13.3). The classic locale matters: the game can run
// under one whose decimal separator is a comma, and that must not leak here.
double parseDouble(std::string_view text, bool& ok) {
    std::istringstream stream{std::string(text)};
    stream.imbue(std::locale::classic());
    double value = 0.0;
    stream >> value;
    ok = !stream.fail() && stream.eof();
    return value;
}

std::string formatDouble(double value) {
    std::ostringstream stream;
    stream.imbue(std::locale::classic());
    stream << std::setprecision(17) << value;
    return stream.str();
}

void appendEscaped(std::string& out, std::string_view value) {
    out.push_back('"');
    for (unsigned char c : value) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
}

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

struct Parser {
    std::string_view text;
    size_t pos = 0;
    std::string error;
    int depth = 0;

    bool fail(std::string message) {
        if (error.empty()) {
            error = std::move(message);
        }
        return false;
    }

    void skipWhitespace() {
        while (pos < text.size()) {
            char c = text[pos];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++pos;
            } else {
                break;
            }
        }
    }

    bool atEnd() const { return pos >= text.size(); }

    bool parseValue(Json& out) {
        if (depth > 64) {
            return fail("nesting too deep");
        }
        skipWhitespace();
        if (atEnd()) {
            return fail("unexpected end of input");
        }
        char c = text[pos];
        switch (c) {
            case '{': return parseObject(out);
            case '[': return parseArray(out);
            case '"': {
                std::string value;
                if (!parseString(value)) return false;
                out = Json(std::move(value));
                return true;
            }
            case 't': return parseLiteral("true", Json(true), out);
            case 'f': return parseLiteral("false", Json(false), out);
            case 'n': return parseLiteral("null", Json(), out);
            default: return parseNumber(out);
        }
    }

    bool parseLiteral(std::string_view literal, Json value, Json& out) {
        if (text.substr(pos, literal.size()) != literal) {
            return fail("invalid literal");
        }
        pos += literal.size();
        out = std::move(value);
        return true;
    }

    bool parseNumber(Json& out) {
        size_t start = pos;
        if (pos < text.size() && (text[pos] == '-' || text[pos] == '+')) ++pos;
        bool digits = false;
        while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
            ++pos;
            digits = true;
        }
        if (pos < text.size() && text[pos] == '.') {
            ++pos;
            while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
                ++pos;
                digits = true;
            }
        }
        if (!digits) {
            return fail("invalid number");
        }
        if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E')) {
            ++pos;
            if (pos < text.size() && (text[pos] == '-' || text[pos] == '+')) ++pos;
            bool expDigits = false;
            while (pos < text.size() && text[pos] >= '0' && text[pos] <= '9') {
                ++pos;
                expDigits = true;
            }
            if (!expDigits) {
                return fail("invalid exponent");
            }
        }

        // Parse locale-independently: the game may run under a locale where
        // the decimal separator is a comma, which strtod would respect.
        bool ok = false;
        double value = parseDouble(text.substr(start, pos - start), ok);
        if (!ok) {
            return fail("number out of range");
        }
        out = Json(value);
        return true;
    }

    bool parseString(std::string& out) {
        if (atEnd() || text[pos] != '"') {
            return fail("expected string");
        }
        ++pos;
        out.clear();
        while (pos < text.size()) {
            char c = text[pos++];
            if (c == '"') {
                return true;
            }
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (atEnd()) {
                return fail("unterminated escape");
            }
            char esc = text[pos++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!parseHex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        // Surrogate pair.
                        if (pos + 1 < text.size() && text[pos] == '\\' && text[pos + 1] == 'u') {
                            pos += 2;
                            uint32_t low = 0;
                            if (!parseHex4(low)) return false;
                            if (low >= 0xDC00 && low <= 0xDFFF) {
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                            } else {
                                appendUtf8(out, 0xFFFD);
                                cp = low;
                            }
                        } else {
                            cp = 0xFFFD;
                        }
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        cp = 0xFFFD;
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: return fail("invalid escape");
            }
        }
        return fail("unterminated string");
    }

    bool parseHex4(uint32_t& out) {
        if (pos + 4 > text.size()) {
            return fail("short unicode escape");
        }
        uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            char c = text[pos++];
            value <<= 4;
            if (c >= '0' && c <= '9') {
                value |= static_cast<uint32_t>(c - '0');
            } else if (c >= 'a' && c <= 'f') {
                value |= static_cast<uint32_t>(c - 'a' + 10);
            } else if (c >= 'A' && c <= 'F') {
                value |= static_cast<uint32_t>(c - 'A' + 10);
            } else {
                return fail("invalid unicode escape");
            }
        }
        out = value;
        return true;
    }

    bool parseArray(Json& out) {
        ++pos;  // '['
        ++depth;
        Json result = Json::array();
        skipWhitespace();
        if (!atEnd() && text[pos] == ']') {
            ++pos;
            --depth;
            out = std::move(result);
            return true;
        }
        while (true) {
            Json item;
            if (!parseValue(item)) return false;
            result.push(std::move(item));
            skipWhitespace();
            if (atEnd()) return fail("unterminated array");
            if (text[pos] == ',') {
                ++pos;
                continue;
            }
            if (text[pos] == ']') {
                ++pos;
                --depth;
                out = std::move(result);
                return true;
            }
            return fail("expected ',' or ']'");
        }
    }

    bool parseObject(Json& out) {
        ++pos;  // '{'
        ++depth;
        Json result = Json::object();
        skipWhitespace();
        if (!atEnd() && text[pos] == '}') {
            ++pos;
            --depth;
            out = std::move(result);
            return true;
        }
        while (true) {
            skipWhitespace();
            std::string key;
            if (!parseString(key)) return false;
            skipWhitespace();
            if (atEnd() || text[pos] != ':') return fail("expected ':'");
            ++pos;
            Json value;
            if (!parseValue(value)) return false;
            result.set(std::move(key), std::move(value));
            skipWhitespace();
            if (atEnd()) return fail("unterminated object");
            if (text[pos] == ',') {
                ++pos;
                continue;
            }
            if (text[pos] == '}') {
                ++pos;
                --depth;
                out = std::move(result);
                return true;
            }
            return fail("expected ',' or '}'");
        }
    }
};

}  // namespace

Json& Json::operator[](std::string const& key) {
    if (m_type != Type::Object) {
        *this = Json::object();
    }
    auto it = m_object.find(key);
    if (it == m_object.end()) {
        it = m_object.emplace(key, Json()).first;
    }
    return it->second;
}

Json const* Json::find(std::string const& key) const {
    if (m_type != Type::Object) return nullptr;
    auto it = m_object.find(key);
    return it == m_object.end() ? nullptr : &it->second;
}

bool Json::has(std::string const& key) const {
    return find(key) != nullptr;
}

void Json::set(std::string key, Json value) {
    if (m_type != Type::Object) {
        *this = Json::object();
    }
    m_object[std::move(key)] = std::move(value);
}

Json& Json::push(Json value) {
    if (m_type != Type::Array) {
        *this = Json::array();
    }
    m_array.push_back(std::move(value));
    return m_array.back();
}

size_t Json::size() const {
    if (m_type == Type::Array) return m_array.size();
    if (m_type == Type::Object) return m_object.size();
    return 0;
}

std::string Json::asString(std::string fallback) const {
    if (m_type != Type::String) return fallback;
    return m_string;
}

double Json::asNumber(double fallback) const {
    if (m_type != Type::Number) return fallback;
    return m_number;
}

int64_t Json::asInt(int64_t fallback) const {
    if (m_type == Type::Number) {
        if (!std::isfinite(m_number)) return fallback;
        return static_cast<int64_t>(std::llround(m_number));
    }
    if (m_type == Type::String && !m_string.empty()) {
        char* end = nullptr;
        long long value = std::strtoll(m_string.c_str(), &end, 10);
        if (end && *end == '\0') return static_cast<int64_t>(value);
    }
    return fallback;
}

uint64_t Json::asUint(uint64_t fallback) const {
    if (m_type == Type::Number) {
        if (!std::isfinite(m_number) || m_number < 0) return fallback;
        return static_cast<uint64_t>(std::llround(m_number));
    }
    if (m_type == Type::String && !m_string.empty()) {
        char* end = nullptr;
        unsigned long long value = std::strtoull(m_string.c_str(), &end, 10);
        if (end && *end == '\0') return static_cast<uint64_t>(value);
    }
    return fallback;
}

bool Json::asBool(bool fallback) const {
    if (m_type == Type::Bool) return m_bool;
    return fallback;
}

std::string Json::dump(bool pretty) const {
    std::string out;
    out.reserve(256);
    dumpTo(out, pretty, 0);
    return out;
}

void Json::dumpTo(std::string& out, bool pretty, int depth) const {
    auto newline = [&](int d) {
        if (!pretty) return;
        out.push_back('\n');
        out.append(static_cast<size_t>(d) * 2, ' ');
    };

    switch (m_type) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += m_bool ? "true" : "false"; break;
        case Type::Number: {
            if (!std::isfinite(m_number)) {
                out += "0";
                break;
            }
            // Keep whole numbers integral so 64-bit ids survive the round trip
            // (they are kept below 2^53 by the session id allocator).
            if (m_number == std::floor(m_number) && std::fabs(m_number) < 1e15) {
                out += std::to_string(static_cast<int64_t>(m_number));
            } else {
                out += formatDouble(m_number);
            }
            break;
        }
        case Type::String: appendEscaped(out, m_string); break;
        case Type::Array: {
            out.push_back('[');
            for (size_t i = 0; i < m_array.size(); ++i) {
                if (i) out.push_back(',');
                newline(depth + 1);
                m_array[i].dumpTo(out, pretty, depth + 1);
            }
            if (!m_array.empty()) newline(depth);
            out.push_back(']');
            break;
        }
        case Type::Object: {
            out.push_back('{');
            bool first = true;
            for (auto const& [key, value] : m_object) {
                if (!first) out.push_back(',');
                first = false;
                newline(depth + 1);
                appendEscaped(out, key);
                out.push_back(':');
                if (pretty) out.push_back(' ');
                value.dumpTo(out, pretty, depth + 1);
            }
            if (!m_object.empty()) newline(depth);
            out.push_back('}');
            break;
        }
    }
}

std::optional<Json> Json::parse(std::string_view text, std::string* error) {
    Parser parser{text, 0, std::string{}, 0};
    Json out;
    if (!parser.parseValue(out)) {
        if (error) *error = parser.error;
        return std::nullopt;
    }
    parser.skipWhitespace();
    if (!parser.atEnd()) {
        if (error) *error = "trailing characters";
        return std::nullopt;
    }
    return out;
}

}  // namespace liveedit
