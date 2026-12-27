// The TV menu: what it shows and what a key press in it means. The plugin does what it says.
#pragma once
#include <algorithm>
#include <string>
#include <vector>
#include "main.h"
#include "ticks.h"

struct Key {
    DWORD code;
    std::string text;
    bool ctrl = false;
};

enum class Act { None, Watch, Remove, Add, Skip, Off, Quieter, Louder, Darker, Brighter, Place, TakeAway, Close };

struct Choice {
    Act act = Act::None;
    std::string text;  // the channel's address, or what was typed
};

struct MenuModel {
    std::vector<ticks::Channel> channels;
    std::string watching, status;
    bool tvNear = false, tvIsOurs = false;
    int volume = 0, brightness = 0;
};

class Menu {
public:
    bool isOpen() const { return open_; }
    void open() {
        open_ = true;
        typing_ = false;
    }
    void close() { open_ = false; }
    size_t selected() const { return selected_; }

    void update(const MenuModel& model) {
        rows_.clear();
        for (const auto& channel : model.channels)
            rows_.push_back({Act::Watch, channel.name, channel.url == model.watching ? "on" : "", channel.url});
        rows_.push_back({Act::Add, "Add a channel", "", ""});
        if (std::ranges::find(model.channels, model.watching, &ticks::Channel::url) != model.channels.end()) rows_.push_back({Act::Skip, "Next episode or film", "", ""});
        if (!model.watching.empty()) rows_.push_back({Act::Off, "Stop playing", "", ""});
        rows_.push_back({Act::Louder, "Volume", "< " + std::to_string(model.volume) + "% >", ""});
        rows_.push_back({Act::Brighter, "Brightness", "< " + std::to_string(model.brightness) + " >", ""});
        rows_.push_back({Act::Place, "Place a TV where I'm looking", "", ""});
        if (model.tvIsOurs) rows_.push_back({Act::TakeAway, "Take this TV away", "", ""});
        status_ = model.status.empty() && !model.tvNear ? "No TV near you: a channel places one" : model.status;
        selected_ = std::min(selected_, rows_.size() - 1);
    }

    Choice press(const Key& key) {
        if (typing_) return type(key);
        const Row& row = rows_[selected_];
        switch (key.code) {
            case VK_UP: case VK_GAMEPAD_DPAD_UP: selected_ = (selected_ + rows_.size() - 1) % rows_.size(); break;
            case VK_DOWN: case VK_GAMEPAD_DPAD_DOWN: selected_ = (selected_ + 1) % rows_.size(); break;
            case VK_LEFT: case VK_GAMEPAD_DPAD_LEFT: return {row.act == Act::Louder ? Act::Quieter : row.act == Act::Brighter ? Act::Darker : Act::None, ""};
            case VK_RIGHT: case VK_GAMEPAD_DPAD_RIGHT: return {row.act == Act::Louder || row.act == Act::Brighter ? row.act : Act::None, ""};
            case VK_DELETE: case VK_GAMEPAD_X: if (row.act == Act::Watch) return {Act::Remove, row.url}; break;
            case VK_ESCAPE: case VK_BACK: case VK_GAMEPAD_B: return {Act::Close, ""};
            case VK_RETURN: case VK_GAMEPAD_A:
                if (row.act != Act::Add) return {row.act, row.url};
                typing_ = true;
                typed_.clear();
                break;
        }
        return {};
    }

    void draw() const {
        static const int font = createFont("Arial", 600, FALSE);
        const auto drawText = [](const char* text, float x, float y, float size, uint32_t color, int align) {
            drawTextFont(text, x, y, size, color, align, font);
        };
        const size_t shown = std::min(rows_.size(), kShown);
        const size_t first = selected_ < kShown ? 0 : selected_ - kShown + 1;
        const float height = kHead + kRow * float(shown) + kFoot;
        drawRect(kLeft, kTop, kWidth, height, 0x101418E0);
        drawRect(kLeft, kTop, 0.003f, height, 0xFF3355FF);
        drawText("TV", kLeft + 0.012f, kTop + 0.012f, 0.032f, 0xFFFFFFFF, 0);
        drawText(fit(status_, 46).c_str(), kLeft + 0.012f, kTop + 0.054f, 0.019f, 0xB8C4D0FF, 0);
        for (size_t i = 0; i < shown; ++i) {
            const Row& row = rows_[first + i];
            const float y = kTop + kHead + kRow * float(i);
            const bool chosen = first + i == selected_ && !typing_;
            if (chosen) drawRect(kLeft + 0.006f, y, kWidth - 0.012f, kRow, 0xFF3355C0);
            drawText(fit(row.label, 36).c_str(), kLeft + 0.014f, y + 0.007f, 0.021f, row.act == Act::Watch ? 0xFFFFFFFF : 0xC8D2DCFF, 0);
            drawText(row.value.c_str(), kLeft + kWidth - 0.014f, y + 0.007f, 0.021f, 0xFFFFFFFF, 2);
        }
        const float foot = kTop + height - kFoot;
        if (typing_) {
            drawRect(kLeft + 0.006f, foot + 0.004f, kWidth - 0.012f, 0.036f, 0xFFFFFFF0);
            drawText((tail(typed_, 40) + "|").c_str(), kLeft + 0.014f, foot + 0.011f, 0.021f, 0x101418FF, 0);
        }
        drawText(typing_ ? "Type @handle or paste a link (Ctrl+V), then Enter" : "Enter: choose   Delete: remove channel   Esc: close",
                 kLeft + 0.012f, kTop + height - 0.028f, 0.016f, 0x90A0B0FF, 0);
    }

private:
    static constexpr float kLeft = 0.03f, kTop = 0.10f, kWidth = 0.28f, kHead = 0.088f, kRow = 0.036f, kFoot = 0.078f;
    static constexpr size_t kShown = 14, kMostTyped = 300;

    struct Row {
        Act act;
        std::string label, value, url;
    };

    static bool startsLetter(char c) { return (uint8_t(c) & 0xC0) != 0x80; }

    static std::string fit(const std::string& text, size_t letters) {
        size_t end = 0, seen = 0;
        while (end < text.size() && (seen += startsLetter(text[end])) <= letters) ++end;
        return end == text.size() ? text : text.substr(0, end) + "...";
    }
    static std::string tail(const std::string& text, size_t bytes) {
        size_t from = text.size() > bytes ? text.size() - bytes : 0;
        while (from < text.size() && !startsLetter(text[from])) ++from;
        return text.substr(from);
    }

    Choice type(const Key& key) {
        if (key.code == VK_ESCAPE || key.code == VK_GAMEPAD_B) typing_ = false;
        else if (key.code == VK_BACK) {
            while (!typed_.empty() && !startsLetter(typed_.back())) typed_.pop_back();
            if (!typed_.empty()) typed_.pop_back();
        } else if (key.code == VK_RETURN) {
            typing_ = false;
            if (!typed_.empty()) return {Act::Add, typed_};
        } else {
            for (char c : key.text)
                if (uint8_t(c) >= 32 && c != 127 && typed_.size() < kMostTyped) typed_ += c;
        }
        return {};
    }

    bool open_ = false, typing_ = false;
    size_t selected_ = 0;
    std::string status_, typed_;
    std::vector<Row> rows_{{Act::Close, "", "", ""}};
};
