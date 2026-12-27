// The game's screens as it reads them: RBF0, a stream of tokens in which each name is written once and numbered after that.
// Taking a screen apart, changing it and putting it together again. No Windows or game code here (tests/rbf_test.cpp).
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace rbf {

enum class Kind : uint8_t { Struct, Int, True, False, Float, Vector, String, Close, Data, Version };

struct Token {
    Kind kind;
    std::string name, value;
    bool operator==(const Token&) const = default;
};
using Tokens = std::vector<Token>;

constexpr uint16_t kClose = 0xFFFF, kData = 0xFFFD, kVersion = 0xFFFB;

inline bool isScreen(const void* bytes, size_t size) { return size >= 4 && !memcmp(bytes, "RBF0", 4); }

// Empty when BYTES are not whole.
inline Tokens read(std::string_view bytes) {
    if (!isScreen(bytes.data(), bytes.size())) return {};
    Tokens tokens;
    std::vector<std::string> names;
    size_t at = 4;
    int depth = 0;
    bool isWhole = true;
    const auto take = [&](size_t size) {
        if (size > bytes.size() - at) return isWhole = false, std::string();
        at += size;
        return std::string(bytes.substr(at - size, size));
    };
    const auto number = [&](size_t size) {
        const std::string part = take(size);
        uint32_t value = 0;
        memcpy(&value, part.data(), part.size());
        return value;
    };
    while (isWhole && at < bytes.size()) {
        const uint32_t tag = number(2);
        if (tag == kClose) {
            tokens.push_back({Kind::Close, {}, {}});
            isWhole = isWhole && --depth >= 0;
        } else if (tag == kVersion) {
            tokens.push_back({Kind::Version, {}, take(2)});
        } else if (tag == kData) {
            tokens.push_back({Kind::Data, {}, take(number(4))});
        } else {
            const uint32_t kind = tag >> 12, index = tag & 0xFFF;
            if (kind > uint32_t(Kind::String) || index > names.size()) return {};
            if (index == names.size()) names.push_back(take(number(2)));
            static constexpr size_t kSizes[] = {6, 8, 0, 0, 8, 24};
            const size_t size = Kind(kind) == Kind::String ? number(2) : kSizes[kind];
            tokens.push_back({Kind(kind), names[index], take(size)});
            depth += Kind(kind) == Kind::Struct;
        }
    }
    return isWhole && !depth ? tokens : Tokens();
}

inline std::string write(const Tokens& tokens) {
    std::string bytes = "RBF0";
    std::map<std::string, uint32_t> names;
    const auto number = [&](uint32_t value, size_t size) { bytes.append(reinterpret_cast<const char*>(&value), size); };
    for (const Token& token : tokens) {
        if (token.kind == Kind::Close) number(kClose, 2);
        else if (token.kind == Kind::Version) number(kVersion, 2);
        else if (token.kind == Kind::Data) number(kData, 2), number(uint32_t(token.value.size()), 4);
        else {
            const auto [name, isNew] = names.emplace(token.name, uint32_t(names.size()));
            number(name->second | uint32_t(token.kind) << 12, 2);
            if (isNew) number(uint32_t(token.name.size()), 2), bytes += token.name;
            if (token.kind == Kind::String) number(uint32_t(token.value.size()), 2);
        }
        bytes += token.value;
    }
    return bytes;
}

constexpr size_t kNone = ~size_t(0);

// The place after the element, or the single value, at AT.
inline size_t after(const Tokens& tokens, size_t at) {
    int depth = 0;
    do depth += tokens[at].kind == Kind::Struct ? 1 : tokens[at].kind == Kind::Close ? -1 : 0;
    while (++at < tokens.size() && depth > 0);
    return at;
}

inline size_t childOf(const Tokens& tokens, size_t parent, std::string_view name) {
    if (parent == kNone) return kNone;
    const size_t end = after(tokens, parent) - 1;
    for (size_t at = parent + 1; at < end; at = after(tokens, at))
        if (tokens[at].kind == Kind::Struct && tokens[at].name == name) return at;
    return kNone;
}

inline std::string wordOf(const Tokens& tokens, size_t element) {
    if (element == kNone || tokens[element + 1].kind != Kind::Data) return "";
    return tokens[element + 1].value.c_str();
}

// The only element with a child CHILD that holds WORD, and with a child BESIDE when that is given.
inline size_t withChild(const Tokens& tokens, std::string_view child, std::string_view word, std::string_view beside = {}) {
    size_t found = kNone;
    for (size_t at = 0; at < tokens.size(); ++at) {
        if (tokens[at].kind != Kind::Struct || wordOf(tokens, childOf(tokens, at, child)) != word) continue;
        if (!beside.empty() && childOf(tokens, at, beside) == kNone) continue;
        if (found != kNone) return kNone;
        found = at;
    }
    return found;
}

inline Tokens part(const Tokens& tokens, size_t element) {
    return Tokens(tokens.begin() + ptrdiff_t(element), tokens.begin() + ptrdiff_t(after(tokens, element)));
}

inline void insert(Tokens& tokens, size_t at, const Tokens& more) { tokens.insert(tokens.begin() + ptrdiff_t(at), more.begin(), more.end()); }

}  // namespace rbf
