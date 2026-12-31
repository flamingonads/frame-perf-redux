// A small JSON parser for the settings file, and string escaping for writing.
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

/**
 * One JSON value. An object is an array of pairs, so its keys keep their order.
 */
struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<JsonValue> items;                              ///< the elements of an Array
    std::vector<std::pair<std::string, JsonValue>> members;    ///< the members of an Object

    /**
     * Looks a value up by its key in an object.
     * @param key the key
     * @return a pointer to the value. nullptr if this isn't an object or has no such key
     */
    const JsonValue* get(std::string_view key) const;

    /** @return true for a number */
    bool isNumber() const { return type == Type::Number; }
    /** @return true for a boolean */
    bool isBool() const { return type == Type::Bool; }
    /** @return true for a string */
    bool isString() const { return type == Type::String; }
    /** @return true for an object */
    bool isObject() const { return type == Type::Object; }
};

/**
 * Parses a JSON string.
 * @param source the text to parse (UTF-8)
 * @param out where the result goes
 * @param error the reason for a failure (with the character position)
 * @return true on success
 */
bool parseJson(const std::string& source, JsonValue& out, std::string& error);

/**
 * Puts a string in JSON quotes and escapes control characters (0x00-0x1f) as \u00XX (for writing settings and profiles).
 * @param text the string (UTF-8. Bytes from 0x20 up stay as they are)
 * @return the escaped "..."
 */
std::string jsonString(const std::string& text);

/**
 * Is this valid UTF-8 (RFC 3629: shortest form, no surrogates, up to U+10FFFF)?
 * @param text the string
 * @param size the number of bytes
 * @return true if valid
 */
bool isValidUtf8(const char* text, size_t size);

/**
 * Replaces broken UTF-8 (stray bytes, cut characters, overlong forms, surrogates) byte by byte with U+FFFD.
 * A valid string is returned untouched (only checked).
 * @param text the string to change
 */
void makeValidUtf8(std::string& text);
