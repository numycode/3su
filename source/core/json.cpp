#include "json.hpp"

#include <cstdlib>
#include <cstring>

namespace core::json {
namespace {

struct Parser {
    const char* p;
    const char* end;
    size_t maxDepth;

    void ws() {
        while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) ++p;
    }
    bool lit(const char* word) {
        size_t n = std::strlen(word);
        if (static_cast<size_t>(end - p) < n || std::memcmp(p, word, n) != 0) return false;
        p += n;
        return true;
    }
    static void utf8(std::string& out, unsigned cp) {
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
    bool hex4(unsigned& v) {
        if (end - p < 4) return false;
        v = 0;
        for (int i = 0; i < 4; ++i) {
            char c = *p++;
            v <<= 4;
            if (c >= '0' && c <= '9') v |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') v |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= static_cast<unsigned>(c - 'A' + 10);
            else return false;
        }
        return true;
    }
    bool str(std::string& out) {
        if (p >= end || *p != '"') return false;
        ++p;
        while (p < end) {
            char c = *p++;
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return false;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (p >= end) return false;
            char e = *p++;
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
                if (cp >= 0xD800 && cp < 0xDC00) {
                    unsigned lo = 0;
                    if (!lit("\\u") || !hex4(lo) || lo < 0xDC00 || lo >= 0xE000) return false;
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                } else if (cp >= 0xDC00 && cp < 0xE000) {
                    return false;
                }
                utf8(out, cp);
                break;
            }
            default: return false;
            }
        }
        return false;
    }
    bool number(double& out) {
        const char* start = p;
        if (p < end && *p == '-') ++p;
        bool digits = false;
        while (p < end && ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' || *p == '-')) {
            if (*p >= '0' && *p <= '9') digits = true;
            ++p;
        }
        if (!digits || p - start > 64) return false;
        std::string tmp(start, p);
        char* stop = nullptr;
        out = std::strtod(tmp.c_str(), &stop);
        return stop == tmp.c_str() + tmp.size();
    }
    bool value(Value& v, size_t depth) {
        if (depth > maxDepth) return false;
        ws();
        if (p >= end) return false;
        char c = *p;
        if (c == '{') {
            ++p;
            v.type = Value::Type::Object;
            ws();
            if (p < end && *p == '}') return ++p, true;
            for (;;) {
                ws();
                std::string key;
                if (!str(key)) return false;
                ws();
                if (p >= end || *p++ != ':') return false;
                v.fields.emplace_back(std::move(key), Value());
                if (!value(v.fields.back().second, depth + 1)) return false;
                ws();
                if (p >= end) return false;
                if (*p == ',') { ++p; continue; }
                if (*p == '}') return ++p, true;
                return false;
            }
        }
        if (c == '[') {
            ++p;
            v.type = Value::Type::Array;
            ws();
            if (p < end && *p == ']') return ++p, true;
            for (;;) {
                v.items.emplace_back();
                if (!value(v.items.back(), depth + 1)) return false;
                ws();
                if (p >= end) return false;
                if (*p == ',') { ++p; continue; }
                if (*p == ']') return ++p, true;
                return false;
            }
        }
        if (c == '"') {
            v.type = Value::Type::String;
            return str(v.string);
        }
        if (lit("true")) { v.type = Value::Type::Bool; v.boolean = true; return true; }
        if (lit("false")) { v.type = Value::Type::Bool; return true; }
        if (lit("null")) return true;
        v.type = Value::Type::Number;
        return number(v.number);
    }
};

} // namespace

const Value* Value::get(const char* key) const {
    if (type != Type::Object) return nullptr;
    for (const auto& f : fields)
        if (f.first == key) return &f.second;
    return nullptr;
}

std::string Value::str(const char* key, const std::string& fallback) const {
    const Value* v = get(key);
    return v && v->type == Type::String ? v->string : fallback;
}

double Value::num(const char* key, double fallback) const {
    const Value* v = get(key);
    return v && v->type == Type::Number ? v->number : fallback;
}

bool parse(const std::string& text, Value& out, size_t maxDepth) {
    out = Value();
    Parser ps{text.data(), text.data() + text.size(), maxDepth};
    if (!ps.value(out, 0)) {
        out = Value();
        return false;
    }
    ps.ws();
    if (ps.p != ps.end) {
        out = Value();
        return false;
    }
    return true;
}

} // namespace core::json
