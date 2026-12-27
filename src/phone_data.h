// Gives the pages of our app on the phone their words and values. Each goes to the game only when it changes.
#pragma once
#include <algorithm>
#include <map>
#include <string>
#include "game.h"
#include "phone_pages.h"

namespace phone {

// The game's 32-bit hash of a name.
constexpr uint32_t joaat(std::string_view name) {
    uint32_t hash = 0;
    for (const char c : name) {
        hash += uint8_t(c >= 'A' && c <= 'Z' ? c + 32 : c);
        hash += hash << 10;
        hash ^= hash >> 6;
    }
    hash += hash << 3;
    hash ^= hash >> 11;
    return hash + (hash << 15);
}

class Data {
public:
    // Before the game makes a page, so that it finds the values there.
    bool make() {
        box_ = DATABINDING::_DATABINDING_ADD_DATA_CONTAINER_FROM_PATH_BY_HASH(0, joaat("larptv"));
        return box_;
    }

    void show(const View& view) {
        for (const auto& [name, words] : view.words) say(name, words);
        for (const auto& [name, isShown] : view.shown) set(name, isShown);
        for (const auto& [name, level] : view.levels) set(name, level);
    }

    void set(const std::string& name, bool value) {
        const auto [known, isNew] = shown_.try_emplace(name, Entry<bool>{0, value});
        if (isNew) known->second.id = DATABINDING::_DATABINDING_ADD_DATA_BOOL_BY_HASH(int(box_), joaat(name), value);
        else if (std::exchange(known->second.value, value) == value) return;
        DATABINDING::_DATABINDING_WRITE_DATA_BOOL(int(known->second.id), value);
    }

private:
    template <typename Value>
    struct Entry {
        Hash id;
        Value value;
    };
    struct Said {
        std::string words;
        bool isSecond = false;
    };
    static constexpr uint64_t kAddFloat = 0xC3856A76111FE6C8ull;
    static constexpr size_t kMostBytes = 500;  // of a label

    void set(const std::string& name, float value) {
        const auto [known, isNew] = levels_.try_emplace(name, Entry<float>{0, value});
        if (isNew) known->second.id = vh::invoke<Hash>(kAddFloat, int(box_), joaat(name), value);
        else if (std::exchange(known->second.value, value) == value) return;
        DATABINDING::_DATABINDING_WRITE_DATA_FLOAT(int(known->second.id), value);
    }

    void say(const std::string& name, const std::string& words) {
        Said& said = words_[name];
        std::string next = words.empty() ? " " : words;
        if (next.size() > kMostBytes) {
            size_t end = kMostBytes;
            while (end && (uint8_t(next[end]) & 0xC0) == 0x80) --end;
            next.resize(end);
        }
        if (said.words == next) return;
        said = {std::move(next), !said.isSecond};
        textLabelSet(joaat("LTV_" + name + (said.isSecond ? kSecond : "")), said.words.c_str());
        set(turnOf(name), said.isSecond);
    }

    Hash box_ = 0;
    std::map<std::string, Entry<bool>> shown_;
    std::map<std::string, Entry<float>> levels_;
    std::map<std::string, Said> words_;
};

}  // namespace phone
