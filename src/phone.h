// Our app on the player's phone: its tile, its screen and its presses. While it is open the game's own phone, which waits
// underneath, gets no keys.
#pragma once
#include <xinput.h>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <utility>
#include "phone_icon.h"
#include "phone_look.h"
#include "screen.h"
#include "world.h"

class PhoneApp {
public:
    struct Model {
        phone::Now now;
        phone::Foot foot;
    };

    bool install(HMODULE module) {
        module_ = module;
        if (!canvas_.isMade() || !nativeWatch(kPeekMessage, onMessage)) return false;
        if (!PhoneIcon::install(module)) game::log("the phone shows a grey tile: the game's code differs");
        return phoneAppAdd(kApp, PhoneIcon::kKey);
    }

    bool isOpen() const { return owner_ && !closing_; }
    void openControls() { pages_.openControls(); }
    bool showsCode() const { return isOpen() && pages_.onLink(); }
    void receive(phone::Listing listing) { pages_.receive(std::move(listing)); }
    void receive(const std::string& video, phone::Preview preview) {
        if (previews_.size() >= kMostPreviews) previews_.clear();
        previews_[video] = std::move(preview);
    }

    // True once each time the player opens the app.
    bool wasOpened() {
        bool chosen = false;
        for (const Message& message : takeMessages()) {
            if (message.event == kItemFocused) focused_ = message.param;
            if (message.event == kItemSelected && message.param == kLaunchFocusedApp) chosen = focused_ == kApp;
        }
        if (!chosen || owner_) return false;
        owner_ = inputOwnerPush(module_, "larp-tv phone", VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
        pages_.begin();
        asked_.clear();
        drawn_.clear();
        waitsForRelease_ = true;
        closing_ = false;
        lastSeen_ = GetTickCount64();
        return owner_;
    }

    phone::Choice frame(const Model& model) {
        if (!owner_) return {};
        if (isPutAway()) return leave(), phone::Choice{};
        holdGamePad(module_, "larp-tv phone", VH_PADMASK_LEFT_STICK);
        if (closing_) return closeOnceLetGo(), phone::Choice{};
        pages_.update(model.now, shown());
        phone::Choice choice;
        if (const auto press = pressed()) choice = pages_.press(*press);
        if (choice.act == phone::Act::Close) {
            MovieSwap::stop(MovieSwap::Phone);
            closing_ = true;
            closingSince_ = GetTickCount64();
            return {};
        }
        pages_.update(model.now, shown());
        show(model.foot);
        return choice;
    }

    // The visible videos without a preview, once each time they change.
    std::string wantedPreviews() {
        std::string wanted;
        if (!isOpen()) return wanted;
        if (pages_.onControls() && !previews_.contains(pages_.casting()->video)) wanted = " " + pages_.casting()->video;
        for (size_t i = pages_.first(); !pages_.onControls() && i < pages_.rows().size() && i < pages_.first() + shown(); ++i)
            if (const auto& row = pages_.rows()[i]; row.kind == phone::Pages::Kind::Video && !previews_.contains(row.url)) wanted += " " + row.url;
        const uint64_t now = GetTickCount64();
        if (wanted != waiting_) {
            waiting_ = wanted;
            waitingSince_ = now;
        }
        if (wanted.empty() || wanted == asked_ || now - waitingSince_ < kSettledMs) return "";
        return asked_ = wanted;
    }

    // At once, as when the phone is gone or the plugin is about to be.
    void leave() {
        MovieSwap::stop(MovieSwap::Phone);
        if (owner_) inputOwnerPop(std::exchange(owner_, 0));
        closing_ = false;
        handset_ = {};
    }

private:
    static constexpr uint64_t kPeekMessage = 0x0D8086C86FDC8EFCull;
    static constexpr uint32_t kCellphone = 0xC44A10D7, kItemFocused = 0x984750E7, kItemSelected = 0xB841988C, kLaunchFocusedApp = 0xE15DE0A1;
    static constexpr uint32_t kApp = 0x4C545631;  // "LTV1", which no app of the game has
    static constexpr uint64_t kLetGoMs = 150, kHeldTooLongMs = 2000, kSettledMs = 150, kSearchMs = 250, kSpinnerMs = 50, kGoneMs = 1000;
    static constexpr size_t kMostPreviews = 300;  // 25 MB
    static constexpr SHORT kPushed = 16000;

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

    size_t shown() const { return phone::Look::rowsShown(pages_.inChannel()); }

    static bool isAnyDown(std::initializer_list<int> keys) {
        for (const int key : keys)
            if (keyIsDown(key)) return true;
        return false;
    }

    std::array<bool, 6> held() const {
        VhPad pad{};
        getPadState(&pad);
        return {isAnyDown({VK_UP, 'W', VK_GAMEPAD_DPAD_UP}) || pad.thumbLY > kPushed, isAnyDown({VK_DOWN, 'S', VK_GAMEPAD_DPAD_DOWN}) || pad.thumbLY < -kPushed,
                isAnyDown({VK_LEFT, 'A', VK_GAMEPAD_DPAD_LEFT}) || pad.thumbLX < -kPushed, isAnyDown({VK_RIGHT, 'D', VK_GAMEPAD_DPAD_RIGHT}) || pad.thumbLX > kPushed,
                isAnyDown({VK_SPACE, VK_RETURN, VK_GAMEPAD_A}), isAnyDown({VK_BACK, VK_ESCAPE, VK_CONTROL, VK_GAMEPAD_B})};
    }

    static bool isAnyHeld(const std::array<bool, 6>& down) { return std::ranges::find(down, true) != down.end(); }

    std::optional<phone::Press> pressed() {
        const auto down = held();
        if (waitsForRelease_ && isAnyHeld(down)) return {};  // the press that opened the app
        waitsForRelease_ = false;
        std::optional<phone::Press> press;
        for (size_t i = 0; i < down.size(); ++i)
            if (repeaters_[i].press(down[i], GetTickCount64(), i < size_t(phone::Press::Select) || pages_.isOnJump()) && !press) press = phone::Press(i);
        return press;
    }

    // The game would take a key that is still down when it gets them back for a new press, and close its phone.
    void closeOnceLetGo() {
        const uint64_t now = GetTickCount64();
        if (isAnyHeld(held())) letGoAt_ = now;
        if (now - letGoAt_ < kLetGoMs && now - closingSince_ < kHeldTooLongMs) return;
        leave();
    }

    void show(const phone::Foot& foot) {
        const uint64_t now = GetTickCount64();
        const std::string look = lookOf(foot, now);
        if (look != drawn_ && (picture_.isMade() || picture_.create())) {
            look_.draw(canvas_, pages_, foot, now, [this](const std::string& video) {
                const auto found = previews_.find(video);
                return found == previews_.end() ? nullptr : &found->second;
            });
            if (picture_.drawNext([this](uint8_t* pixels, uint32_t pitch) { canvas_.copyTo(pixels, pitch); })) drawn_ = look;
        }
        if (picture_.isMade() && isInHand()) MovieSwap::show(handset_.entity, picture_.shown(), MovieSwap::Phone);
    }

    // Everything the picture depends on: it is only drawn again when this changes.
    std::string lookOf(const phone::Foot& foot, uint64_t now) const {
        if (pages_.onLink()) return "link\n" + pages_.app().phones + '\n' + pages_.app().code + '\n' + pages_.app().problem;
        if (pages_.onControls()) {
            const phone::Casting& on = *pages_.casting();
            std::string look = "controls\n" + on.title + '\n' + on.channel + (previews_.contains(on.video) ? "|seen" : "|") + (on.isPaused ? "|paused" : "|") + (on.isLoading ? "|loading" : "|");
            for (const int number : {on.seconds, on.position, on.volume, int(pages_.button())}) look += '\n' + std::to_string(number);
            return look;
        }
        std::string look = foot.head + '\n' + foot.words + '\n' + pages_.channel() + '\n' + pages_.problem() + '\n' + std::to_string(pages_.selected());
        for (size_t i = pages_.first(); i < pages_.rows().size() && i < pages_.first() + shown(); ++i) {
            const auto& row = pages_.rows()[i];
            look += '\n' + row.label + (row.isOn ? "|on" : "|") + (previews_.contains(row.url) ? "|seen" : "|");
        }
        return pages_.isLoading() ? look + '\n' + std::to_string(now / kSpinnerMs) : look;
    }

    // ViceHook's phoneScreenOpen says no all the time when another mod has hooked the game's drawing before it.
    bool isPutAway() {
        const uint64_t now = GetTickCount64();
        if (isInHand() && MovieSwap::playsMovie(handset_.entity)) lastSeen_ = now;
        return now - lastSeen_ > kGoneMs;
    }

    bool isInHand() {
        game::Object now;
        if (handset_.entity && game::describe(handset_.entity, now) && now.model == handset_.model) return true;
        if (GetTickCount64() < nextSearch_) return false;
        nextSearch_ = GetTickCount64() + kSearchMs;
        handset_ = {};
        const Vector3 player = world::player();
        for (const auto& object : game::objectsNear(player, 1.6f))
            if (isHandset(object) && (!handset_.entity || game::distance(object.position, player) < game::distance(handset_.position, player))) handset_ = object;
        return handset_.entity;
    }

    // The two leads have different phones. Both are as large as a hand, and show what the game lends them.
    static bool isHandset(const game::Object& object) {
        const auto [least, most] = std::minmax({object.size[0], object.size[1], object.size[2]});
        return least < 0.03f && most > 0.12f && most < 0.22f && MovieSwap::playsMovie(object.entity);
    }

    static inline std::mutex mutex_;
    static inline std::vector<Message> messages_;

    HMODULE module_ = nullptr;
    phone::Pages pages_;
    phone::Look look_;
    Canvas canvas_{phone::kWidth, phone::kHeight};
    Picture picture_{phone::kWidth, phone::kHeight, image::Colour8};
    std::map<std::string, phone::Preview> previews_;
    std::string drawn_, waiting_, asked_;
    std::array<phone::Repeater, 6> repeaters_;
    game::Object handset_;
    uint32_t focused_ = 0;
    int owner_ = 0;
    bool waitsForRelease_ = false, closing_ = false;
    uint64_t closingSince_ = 0, letGoAt_ = 0, nextSearch_ = 0, waitingSince_ = 0, lastSeen_ = 0;
};
