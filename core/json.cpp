// A small JSON parser for the settings file. Recursive descent, with a depth limit.
#include "json.h"

#include <cstdlib>

namespace {

/**
 * A small parser that holds the current position.
 */
class Parser {
public:
    /**
     * @param source the text to parse
     */
    explicit Parser(const std::string& source) : src_(source) {}

    /**
     * Parses the whole document.
     * @param out where the result goes
     * @param error the reason for a failure
     * @return true on success
     */
    bool parseDocument(JsonValue& out, std::string& error) {
        skipSpace();
        if (!parseValue(out, 0)) {
            error = error_ + " (near character " + std::to_string(pos_) + ")";
            return false;
        }
        skipSpace();
        if (pos_ != src_.size()) {
            error = "extra characters after the value (near character " + std::to_string(pos_) + ")";
            return false;
        }
        return true;
    }

private:
    static constexpr int kMaxDepth = 32;

    const std::string& src_;
    size_t pos_ = 0;
    std::string error_;

    /**
     * Records the reason for a failure.
     * @param message the reason
     * @return always false (so that one can write return fail(...))
     */
    bool fail(const std::string& message) {
        if (error_.empty()) error_ = message;
        return false;
    }

    /** Skips spaces and line breaks. */
    void skipSpace() {
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            if (c != ' ' && c != '\t' && c != '\n' && c != '\r') break;
            ++pos_;
        }
    }

    /**
     * Checks that the given word comes next and moves past it.
     * @param word the expected text
     * @return true if it matched
     */
    bool consumeWord(const char* word) {
        size_t i = 0;
        while (word[i] != '\0') {
            if (pos_ + i >= src_.size() || src_[pos_ + i] != word[i]) return false;
            ++i;
        }
        pos_ += i;
        return true;
    }

    /**
     * Parses one value.
     * @param out where the result goes
     * @param depth the current nesting depth
     * @return true on success
     */
    bool parseValue(JsonValue& out, int depth) {
        if (depth > kMaxDepth) return fail("nested too deeply");
        skipSpace();
        if (pos_ >= src_.size()) return fail("a value is missing");
        const char c = src_[pos_];
        if (c == '{') return parseObject(out, depth);
        if (c == '[') return parseArray(out, depth);
        if (c == '"') {
            out.type = JsonValue::Type::String;
            return parseString(out.text);
        }
        if (consumeWord("true")) {
            out.type = JsonValue::Type::Bool;
            out.boolean = true;
            return true;
        }
        if (consumeWord("false")) {
            out.type = JsonValue::Type::Bool;
            out.boolean = false;
            return true;
        }
        if (consumeWord("null")) {
            out.type = JsonValue::Type::Null;
            return true;
        }
        return parseNumber(out);
    }

    /**
     * Parses a number.
     * @param out where the result goes
     * @return true on success
     */
    bool parseNumber(JsonValue& out) {
        const size_t start = pos_;
        if (pos_ < src_.size() && (src_[pos_] == '-' || src_[pos_] == '+')) ++pos_;
        while (pos_ < src_.size()) {
            const char c = src_[pos_];
            const bool numberChar = (c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' || c == '-' || c == '+';
            if (!numberChar) break;
            ++pos_;
        }
        if (pos_ == start) return fail("unexpected character");
        const std::string token = src_.substr(start, pos_ - start);
        char* end = nullptr;
        const double value = std::strtod(token.c_str(), &end);
        if (end == nullptr || *end != '\0') return fail("not a valid number: " + token);
        out.type = JsonValue::Type::Number;
        out.number = value;
        return true;
    }

    /**
     * Reads 4 hex digits (for \uXXXX).
     * @param code where the value goes
     * @return true on success
     */
    bool parseHex4(unsigned& code) {
        if (pos_ + 4 > src_.size()) return fail("too few digits after \\u");
        code = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = src_[pos_++];
            code <<= 4;
            if (c >= '0' && c <= '9') code |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f') code |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') code |= static_cast<unsigned>(c - 'A' + 10);
            else return fail("not hexadecimal after \\u");
        }
        return true;
    }

    /**
     * Appends a code point as UTF-8.
     * @param code the code point
     * @param out what it is appended to
     */
    static void appendUtf8(unsigned code, std::string& out) {
        if (code < 0x80) {
            out += static_cast<char>(code);
        } else if (code < 0x800) {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else if (code < 0x10000) {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }

    /**
     * Parses a string (from its opening ").
     * @param out where the result goes
     * @return true on success
     */
    bool parseString(std::string& out) {
        ++pos_;  // the opening "
        out.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') {
                makeValidUtf8(out);  // Broken UTF-8 in raw bytes becomes U+FFFD too
                return true;
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (pos_ >= src_.size()) break;
            const char e = src_[pos_++];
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
                    unsigned code = 0;
                    if (!parseHex4(code)) return false;
                    // Surrogate pair. An unpaired surrogate becomes U+FFFD (it can't be written as UTF-8).
                    // If the \uXXXX after it isn't a low surrogate, step back and read it next as a normal character
                    if (code >= 0xD800 && code <= 0xDBFF) {
                        const size_t mark = pos_;
                        unsigned low = 0;
                        if (pos_ + 6 <= src_.size() && src_[pos_] == '\\' && src_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            if (!parseHex4(low)) return false;
                        }
                        if (low >= 0xDC00 && low <= 0xDFFF) {
                            code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                        } else {
                            pos_ = mark;
                            code = kReplacement;
                        }
                    } else if (code >= 0xDC00 && code <= 0xDFFF) {
                        code = kReplacement;
                    }
                    appendUtf8(code, out);
                    break;
                }
                default: return fail("invalid escape in a string");
            }
        }
        return fail("a string is not closed");
    }

    /** The replacement character (U+FFFD). Broken characters become this (one character shouldn't cost the whole settings file). */
    static constexpr unsigned kReplacement = 0xFFFD;

    /**
     * Parses an array (from its opening [).
     * @param out where the result goes
     * @param depth the current nesting depth
     * @return true on success
     */
    bool parseArray(JsonValue& out, int depth) {
        ++pos_;  // [
        out.type = JsonValue::Type::Array;
        skipSpace();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (true) {
            JsonValue item;
            if (!parseValue(item, depth + 1)) return false;
            out.items.push_back(std::move(item));
            skipSpace();
            if (pos_ >= src_.size()) return fail("an array is not closed");
            const char c = src_[pos_++];
            if (c == ']') return true;
            if (c != ',') return fail("expected , or ] in an array");
        }
    }

    /**
     * Parses an object (from its opening {).
     * @param out where the result goes
     * @param depth the current nesting depth
     * @return true on success
     */
    bool parseObject(JsonValue& out, int depth) {
        ++pos_;  // {
        out.type = JsonValue::Type::Object;
        skipSpace();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return true;
        }
        while (true) {
            skipSpace();
            if (pos_ >= src_.size() || src_[pos_] != '"') return fail("write keys as \"...\"");
            std::string key;
            if (!parseString(key)) return false;
            skipSpace();
            if (pos_ >= src_.size() || src_[pos_] != ':') return fail("expected : after a key");
            ++pos_;
            JsonValue value;
            if (!parseValue(value, depth + 1)) return false;
            out.members.emplace_back(std::move(key), std::move(value));
            skipSpace();
            if (pos_ >= src_.size()) return fail("an object is not closed");
            const char c = src_[pos_++];
            if (c == '}') return true;
            if (c != ',') return fail("expected , or } between members");
        }
    }
};

}  // namespace

const JsonValue* JsonValue::get(std::string_view key) const {
    if (type != Type::Object) return nullptr;
    for (const auto& member : members) {
        if (member.first == key) return &member.second;
    }
    return nullptr;
}

bool parseJson(const std::string& source, JsonValue& out, std::string& error) {
    out = JsonValue();
    Parser parser(source);
    return parser.parseDocument(out, error);
}

std::string jsonString(const std::string& text) {
    std::string out = "\"";
    out.reserve(text.size() + 2);
    constexpr char hex[] = "0123456789abcdef";
    for (const unsigned char c : text) {
        if (c < 0x20) {
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else {
            if (c == '"' || c == '\\') out += '\\';
            out += static_cast<char>(c);
        }
    }
    return out + "\"";
}

namespace {

/**
 * The length of the UTF-8 character that starts at text[i].
 * @return 1 to 4, or 0 if it is broken
 */
size_t utf8Length(const unsigned char* p, size_t left) {
    const unsigned char c = p[0];
    if (c < 0x80) return 1;
    size_t n = 0;
    unsigned char lo = 0x80, hi = 0xBF;  // The second byte's range (rules out overlong forms and surrogates)
    if (c >= 0xC2 && c <= 0xDF) {
        n = 2;
    } else if (c >= 0xE0 && c <= 0xEF) {
        n = 3;
        if (c == 0xE0) lo = 0xA0;
        if (c == 0xED) hi = 0x9F;
    } else if (c >= 0xF0 && c <= 0xF4) {
        n = 4;
        if (c == 0xF0) lo = 0x90;
        if (c == 0xF4) hi = 0x8F;
    } else {
        return 0;
    }
    if (left < n || p[1] < lo || p[1] > hi) return 0;
    for (size_t k = 2; k < n; ++k) {
        if (p[k] < 0x80 || p[k] > 0xBF) return 0;
    }
    return n;
}

}  // namespace

bool isValidUtf8(const char* text, size_t size) {
    const auto* p = reinterpret_cast<const unsigned char*>(text);
    for (size_t i = 0; i < size;) {
        if (p[i] < 0x80) {  // ASCII passes straight through (most strings never get further)
            ++i;
            continue;
        }
        const size_t n = utf8Length(p + i, size - i);
        if (n == 0) return false;
        i += n;
    }
    return true;
}

void makeValidUtf8(std::string& text) {
    if (isValidUtf8(text.data(), text.size())) return;
    const auto* p = reinterpret_cast<const unsigned char*>(text.data());
    std::string out;
    out.reserve(text.size() + 8);
    for (size_t i = 0; i < text.size();) {
        const size_t n = utf8Length(p + i, text.size() - i);
        if (n == 0) {
            out += "\xEF\xBF\xBD";  // U+FFFD
            ++i;
        } else {
            out.append(text, i, n);
            i += n;
        }
    }
    text.swap(out);
}
