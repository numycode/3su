#pragma once

// A small JSON reader for web API answers (the beatmap listing). Values are
// kept as a tree; strings are UTF-8. Input is untrusted: depth and size are
// limited and anything malformed fails the whole parse.

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace core::json {

struct Value {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<Value> items;                          // Array
    std::vector<std::pair<std::string, Value>> fields; // Object, in order

    const Value* get(const char* key) const; // nullptr if absent or not an object
    // Convenience readers with defaults for missing or mistyped fields.
    std::string str(const char* key, const std::string& fallback = std::string()) const;
    double num(const char* key, double fallback = 0.0) const;
    bool isArray() const { return type == Type::Array; }
    bool isObject() const { return type == Type::Object; }
};

bool parse(const std::string& text, Value& out, size_t maxDepth = 32);

} // namespace core::json
