// Our app on the player's phone. Its pages are made of the game's own parts (layouts/phone_app.py, layouts.h) and run by the
// game: it moves the focus, scrolls, goes back and shows the buttons to press. Here is what the pages say, and what is done
// when the player chooses something.
#pragma once
#include <algorithm>
#include <mutex>
#include <utility>
#include "phone_data.h"
#include "phone_look.h"

class PhoneApp {
public:
    bool install(HMODULE module) {
        if (!look_.isMade() || !data_.make() || !nativeWatch(kPeekMessage, onMessage)) return false;
        if (!PhonePictures::install(module, phone::Look::sizeOf)) game::log("the phone has no pictures of ours: another mod or another build of the game is in the way");
        for (const char* word : {"MAIN", "JUMP_BACK", "JUMP_ON", "STOP", "QUIETER", "LOUDER", "LINK", "NOW", "LEFT", "LEFT_VIDEOS", "LEFT_PLAYER"}) know(word);
        for (int i = 0; i < screens::kChannels; ++i) know("CHANNEL_" + std::to_string(i));
        for (int i = 0; i < screens::kVideos; ++i) know("VIDEO_" + std::to_string(i));
        data_.set("focus", false);
        data_.show(pages_.view());
        return phoneAppAdd(kApp, PhonePictures::kIcon);
    }

    bool showsCode() const { return isOpen_ && pages_.onLink(); }
    void receive(phone::Listing listing) { pages_.receive(std::move(listing)); }
    void receive(const std::string& video, phone::Preview preview) {
        if (previews_.size() >= kMostPreviews) previews_.clear();
        previews_[video] = std::move(preview);
    }

    // True once each time the player opens the app.
    bool wasOpened() {
        bool chosen = false;
        for (const Message& message : takeMessages()) {
            if (message.event == kItemFocused) {
                focused_ = message.param;
                isOpen_ = false;
            }
            if (message.event != kItemSelected) continue;
            if (message.param == phone::joaat("temp_exit_screen")) isOpen_ = false;
            if (message.param == kLaunchFocusedApp && focused_ == kApp) chosen = true;
        }
        data_.set("focus", focused_ == kApp);
        if (chosen) {
            pages_.begin();
            isOpen_ = true;
        }
        return chosen;
    }

    // What the player chose since the last frame.
    std::vector<phone::Choice> frame(const phone::Now& now) {
        pages_.update(now);
        std::vector<phone::Choice> choices;
        while (const auto word = nextWord()) {
            game::log("phone: %s", word->c_str());
            isOpen_ = *word != "LEFT";
            choices.push_back(pages_.choose(*word));
        }
        if (choices.empty() && GetTickCount64() < showsAt_) return choices;
        showsAt_ = GetTickCount64() + kShowMs;
        data_.show(pages_.view());
        if (isOpen_) draw(now);
        if (!choices.empty()) showsAt_ = 0;  // what they do shows in the next frame
        return choices;
    }

    // The videos on the pages without a preview, once each time they change.
    std::string wantedPreviews(const phone::Now& now) {
        std::string wanted;
        if (!isOpen_) return wanted;
        const auto ask = [&](const std::string& video) { wanted += previews_.contains(video) ? "" : " " + video; };
        if (now.casting) ask(now.casting->video);
        for (const auto& video : pages_.videos()) ask(video.url);
        return std::exchange(asked_, wanted) == wanted ? "" : wanted;
    }

private:
    static constexpr uint64_t kPeekMessage = 0x0D8086C86FDC8EFCull;
    static constexpr uint32_t kCellphone = phone::joaat("cellphone"), kItemFocused = phone::joaat("item_focused"), kItemSelected = phone::joaat("item_selected");
    static constexpr uint32_t kOurs = phone::joaat("larp_tv"), kLaunchFocusedApp = 0xE15DE0A1;
    static constexpr uint32_t kApp = 0x4C545631;  // "LTV1", which no app of the game has
    static constexpr uint64_t kShowMs = 100;
    static constexpr size_t kMostPreviews = 100;  // 33 MB

    struct Message {
        uint32_t event, param;
    };

    // Called while the game's phone reads its own messages: note and return.
    static void onMessage(uint64_t, const uint64_t* args, int count, const uint64_t* result) {
        uint64_t cells[2];
        if (count < 2 || !result || !(result[0] & 0xFF) || uint32_t(args[0]) != kCellphone || !game::read(args[1], cells)) return;
        std::lock_guard lock(mutex_);
        if (messages_.size() < 64) messages_.push_back({uint32_t(cells[0]), uint32_t(cells[1])});
    }
    static std::vector<Message> takeMessages() {
        std::lock_guard lock(mutex_);
        return std::exchange(messages_, {});
    }

    void know(const std::string& word) { wordOf_[phone::joaat(word)] = word; }

    // The next thing our pages told.
    std::optional<std::string> nextWord() {
        alignas(16) uint64_t cells[8] = {};
        if (!UIEVENTS::EVENTS_UI_PEEK_MESSAGE(kOurs, reinterpret_cast<Any>(cells))) return {};
        UIEVENTS::EVENTS_UI_POP_MESSAGE(kOurs);
        const auto known = wordOf_.find(uint32_t(cells[1]));
        if (known == wordOf_.end()) game::log("phone: a message %llx %llx %llx", cells[0], cells[1], cells[2]);
        return known == wordOf_.end() ? "" : known->second;
    }

    void draw(const phone::Now& now) {
        if (!std::exchange(hasButtons_, true)) look_.drawButtons();
        drawFaces();
        drawPreviews(now);
        const bool isPaused = now.casting && now.casting->isPaused;
        if (std::exchange(drawnPaused_, isPaused) != isPaused) look_.drawMain(isPaused);
    }

    void drawFaces() {
        const auto channels = pages_.channels();
        for (size_t i = 0; i < channels.size(); ++i) {
            const std::string name = "CHANNEL_FACE_" + std::to_string(i);
            if (std::exchange(drawn_[name], channels[i].url + channels[i].name) != channels[i].url + channels[i].name) look_.drawFace(name, channels[i]);
        }
    }

    void drawPreview(const std::string& name, const std::string& video) {
        const auto found = previews_.find(video);
        const std::string state = found == previews_.end() ? "none yet" : video;
        if (std::exchange(drawn_[name], state) != state) look_.drawPreview(name, found == previews_.end() ? nullptr : &found->second);
    }

    void drawPreviews(const phone::Now& now) {
        const auto videos = pages_.videos();
        for (size_t i = 0; i < videos.size(); ++i) drawPreview("PREVIEW_" + std::to_string(i), videos[i].url);
        if (now.casting) drawPreview("PREVIEW_NOW", now.casting->video);
    }

    static inline std::mutex mutex_;
    static inline std::vector<Message> messages_;

    phone::Pages pages_{{screens::kChannels, screens::kVideos}};
    phone::Look look_;
    phone::Data data_;
    std::map<uint32_t, std::string> wordOf_;
    std::map<std::string, phone::Preview> previews_;
    std::map<std::string, std::string> drawn_;
    std::string asked_;
    uint32_t focused_ = 0;
    uint64_t showsAt_ = 0;
    bool isOpen_ = false, hasButtons_ = false, drawnPaused_ = false;
};
