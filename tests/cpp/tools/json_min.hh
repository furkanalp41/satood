// Minimal JSON reader for params.json (campaign runs, T22). Header-only, no dependency: the reference binary is
// also compiled inside the Trick image with a bare g++ line (sim/scripts_in_image/build_reference.sh).
//
// Full JSON syntax (RFC 8259) except that a number must fit a double. A number keeps its source text, so an
// integer such as the seed is read exactly even above 2^53, and a double written by Python's json (shortest
// round-trip form) or by "%.17g" is read back bit-identical by strtod.
#ifndef SATOOD_JSON_MIN_HH
#define SATOOD_JSON_MIN_HH

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace satood {
namespace json {

struct Value {
    enum Type { Null, Bool, Number, String, Array, Object };
    Type type = Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;  // String: the decoded string. Number: the source token.
    std::vector<Value> items;                             // Array
    std::vector<std::pair<std::string, Value>> members;   // Object, in file order

    bool is(Type t) const { return type == t; }
    // Member of an object, or nullptr (also when this is not an object).
    const Value* find(const std::string& key) const {
        for (const auto& m : members)
            if (m.first == key) return &m.second;
        return nullptr;
    }
};

namespace detail {

struct Parser {
    const std::string& s;
    size_t i = 0;
    std::string error;
    int depth = 0;

    explicit Parser(const std::string& text) : s(text) {}

    bool fail(const std::string& what) {
        if (error.empty()) error = what + " at byte " + std::to_string(i);
        return false;
    }
    void skip() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
    }
    bool literal(const char* word) {
        size_t n = 0;
        while (word[n] != '\0') ++n;
        if (s.compare(i, n, word) != 0) return fail("unexpected token");
        i += n;
        return true;
    }
    static void utf8(unsigned cp, std::string& out) {
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    bool hex4(unsigned& cp) {
        if (i + 4 > s.size()) return fail("truncated \\u escape");
        cp = 0;
        for (int k = 0; k < 4; ++k) {
            const char c = s[i++];
            cp <<= 4;
            if (c >= '0' && c <= '9') cp |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') cp |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') cp |= static_cast<unsigned>(c - 'A' + 10);
            else return fail("bad \\u escape");
        }
        return true;
    }
    bool string(std::string& out) {
        ++i;  // opening quote
        while (true) {
            if (i >= s.size()) return fail("unterminated string");
            const char c = s[i++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return fail("control character in string");
            if (c != '\\') {
                out += c;
                continue;
            }
            if (i >= s.size()) return fail("unterminated string");
            const char e = s[i++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    unsigned cp = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {  // surrogate pair
                        unsigned lo = 0;
                        if (s.compare(i, 2, "\\u") != 0) return fail("lone surrogate");
                        i += 2;
                        if (!hex4(lo)) return false;
                        if (lo < 0xDC00 || lo > 0xDFFF) return fail("lone surrogate");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return fail("lone surrogate");
                    }
                    utf8(cp, out);
                    break;
                }
                default: return fail("bad escape");
            }
        }
    }
    bool number(Value& v) {
        const size_t start = i;
        if (i < s.size() && s[i] == '-') ++i;
        if (i >= s.size()) return fail("bad number");
        if (s[i] == '0') {
            ++i;
        } else if (s[i] >= '1' && s[i] <= '9') {
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        } else {
            return fail("bad number");
        }
        if (i < s.size() && s[i] == '.') {
            ++i;
            if (i >= s.size() || s[i] < '0' || s[i] > '9') return fail("bad number");
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        }
        if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
            ++i;
            if (i < s.size() && (s[i] == '+' || s[i] == '-')) ++i;
            if (i >= s.size() || s[i] < '0' || s[i] > '9') return fail("bad number");
            while (i < s.size() && s[i] >= '0' && s[i] <= '9') ++i;
        }
        v.type = Value::Number;
        v.text = s.substr(start, i - start);
        v.number = std::strtod(v.text.c_str(), nullptr);
        if (!std::isfinite(v.number)) {
            i = start;
            return fail("number out of range");
        }
        return true;
    }
    bool value(Value& v) {
        if (++depth > 64) return fail("nesting too deep");
        skip();
        if (i >= s.size()) return fail("unexpected end");
        bool ok = false;
        const char c = s[i];
        if (c == '{') {
            v.type = Value::Object;
            ++i;
            skip();
            if (i < s.size() && s[i] == '}') {
                ++i;
                ok = true;
            } else {
                while (true) {
                    skip();
                    if (i >= s.size() || s[i] != '"') { fail("object key expected"); break; }
                    std::string key;
                    if (!string(key)) break;
                    if (v.find(key)) { fail("duplicate key \"" + key + "\""); break; }
                    skip();
                    if (i >= s.size() || s[i] != ':') { fail("':' expected"); break; }
                    ++i;
                    Value member;
                    if (!value(member)) break;
                    v.members.emplace_back(std::move(key), std::move(member));
                    skip();
                    if (i < s.size() && s[i] == ',') { ++i; continue; }
                    if (i < s.size() && s[i] == '}') { ++i; ok = true; break; }
                    fail("',' or '}' expected");
                    break;
                }
            }
        } else if (c == '[') {
            v.type = Value::Array;
            ++i;
            skip();
            if (i < s.size() && s[i] == ']') {
                ++i;
                ok = true;
            } else {
                while (true) {
                    Value item;
                    if (!value(item)) break;
                    v.items.push_back(std::move(item));
                    skip();
                    if (i < s.size() && s[i] == ',') { ++i; continue; }
                    if (i < s.size() && s[i] == ']') { ++i; ok = true; break; }
                    fail("',' or ']' expected");
                    break;
                }
            }
        } else if (c == '"') {
            v.type = Value::String;
            ok = string(v.text);
        } else if (c == 't') {
            v.type = Value::Bool;
            v.boolean = true;
            ok = literal("true");
        } else if (c == 'f') {
            v.type = Value::Bool;
            ok = literal("false");
        } else if (c == 'n') {
            ok = literal("null");
        } else {
            ok = number(v);
        }
        --depth;
        return ok;
    }
};

}  // namespace detail

// Parses one JSON document (trailing whitespace only). On failure `error` says what and where.
inline bool parse(const std::string& text, Value& out, std::string& error) {
    detail::Parser p(text);
    out = Value();
    if (!p.value(out)) {
        error = p.error;
        return false;
    }
    p.skip();
    if (p.i != text.size()) {
        p.fail("trailing characters");
        error = p.error;
        return false;
    }
    return true;
}

inline bool parse_file(const std::string& path, Value& out, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot read " + path;
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (!parse(buffer.str(), out, error)) {
        error = path + ": " + error;
        return false;
    }
    return true;
}

}  // namespace json
}  // namespace satood

#endif
