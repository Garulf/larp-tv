// Our app on the player's phone. Its pages are made of the game's own parts (layouts/phone_app.py, layouts.h) and run by the
// game: it moves the focus, scrolls, goes back and shows the buttons to press. Here is what the pages say, and what is done
// when the player chooses something.
#pragma once
#include <algorithm>
#include <utility>
#include "phone_data.h"
#include "phone_look.h"

class PhoneApp {
public:
    // What went wrong, or nothing.
    const char* install(HMODULE module) {
        if (!look_.isMade()) return "its pictures can't be drawn";
        if (!data_.make()) return "the game takes no values from us";
        if (!PhonePictures::install(module, phone::Look::sizeOf)) game::log("the phone has no pictures of ours: another mod or another build of the game is in the way");
        for (const char* word : {"MAIN", "JUMP_BACK", "JUMP_ON", "STOP", "QUIETER", "LOUDER", "LINK", "NOW", "LEFT", "LEFT_VIDEOS", "LEFT_PLAYER"}) know(word);
        for (int i = 0; i < screens::kChannels; ++i) know("CHANNEL_" + std::to_string(i));
        for (int i = 0; i < screens::kVideos; ++i) know("VIDEO_" + std::to_string(i));
        data_.set("focus", false);
        data_.show(pages_.view());
        return phoneAppAdd(kApp, PhonePictures::kIcon) ? nullptr : "ViceHook has no room for its tile, or doesn't know this build of the game";
    }

    bool showsCode() const { return isOpen_ && pages_.onLink(); }
    void receive(phone::Listing listing) { pages_.receive(std::move(listing)); }
    void receive(const std::string& video, phone::Preview preview) {
        if (previews_.size() >= kMostPreviews) previews_.clear();
        previews_[video] = std::move(preview);
    }

    // True once each time the player opens the app.
    bool wasOpened() {
        readMessages();
        data_.set("focus", hasFocus_);
        if (!std::exchange(wasChosen_, false)) return false;
        pages_.begin();
        showsAt_ = 0;
        return isOpen_ = true;
    }

    bool needsUpdate() const {
        return !words_.empty() || (isOpen_ && GetTickCount64() >= showsAt_);
    }

    // What the player chose since the last frame.
    std::vector<phone::Choice> frame(const phone::Now& now) {
        pages_.update(now);
        std::vector<phone::Choice> choices;
        for (const std::string& word : std::exchange(words_, {})) {
            game::log("phone: %s", word.c_str());
            isOpen_ = word != "LEFT";
            choices.push_back(pages_.choose(word));
        }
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
    static constexpr uint32_t kItemFocused = phone::joaat("item_focused"), kOurs = phone::joaat(screens::kChannel), kOpened = phone::joaat("opened");
    static constexpr uint32_t kApp = 0x4C545631;  // "LTV1", which no app of the game has
    static constexpr uint64_t kShowMs = 100;
    static constexpr size_t kMostPreviews = 100;  // 33 MB

    void know(const std::string& word) { wordOf_[phone::joaat(word)] = word; }

    // What our pages told, and the parts of the home screen (phone_edits.h).
    void readMessages() {
        alignas(16) uint64_t cells[8] = {};
        for (; UIEVENTS::EVENTS_UI_PEEK_MESSAGE(kOurs, reinterpret_cast<Any>(cells)); UIEVENTS::EVENTS_UI_POP_MESSAGE(kOurs)) {
            const uint32_t event = uint32_t(cells[0]), param = uint32_t(cells[1]);
            if (event == kItemFocused) {
                hasFocus_ = param == kApp;
                isOpen_ = false;
            } else if (param == kOpened) {
                wasChosen_ = true;
            } else if (const auto known = wordOf_.find(param); known != wordOf_.end()) {
                words_.push_back(known->second);
            } else {
                game::log("phone: a message %llx %llx %llx", cells[0], cells[1], cells[2]);
            }
        }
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

    phone::Pages pages_{{screens::kChannels, screens::kVideos}};
    phone::Look look_;
    phone::Data data_;
    std::map<uint32_t, std::string> wordOf_;
    std::map<std::string, phone::Preview> previews_;
    std::map<std::string, std::string> drawn_;
    std::vector<std::string> words_;
    std::string asked_;
    uint64_t showsAt_ = 0;
    bool hasFocus_ = false, wasChosen_ = false, isOpen_ = false, hasButtons_ = false, drawnPaused_ = false;
};
