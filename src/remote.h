// The game's own TV remote. Its channel buttons go on from the game's channels to ours and back, the game's
// prompt names our channel that shows, and turning the TV off turns ours off.
//
// The game's TV script never learns about ours: its movie goes on with our picture (screen.h) and sound (voice.h) in
// place of its own, and the presses that move among our channels don't reach it.
#pragma once
#include <algorithm>
#include <atomic>
#include <cctype>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "dial.h"
#include "game.h"
#include "ticks.h"
#include "tv_actions.h"

namespace remote {

struct NativeContext {
    uint64_t* args;
    uint64_t* ret;
    int32_t argc, retc;
};
using Native = void (*)(NativeContext*);

constexpr uint32_t kTvScript = 0x5B5EEFFE, kTitleKind = 0x14253E66;
constexpr uint64_t kSetTitle = 0x1932244C80CF42D2ull, kOptionExists = 0xBF3072E0CFFAE89Eull;
constexpr uint32_t kScriptName = 0x445E0B0, kControlValue = 0x4517060;
constexpr size_t kOptionId = 0x24, kOptionHandle = 0x248, kOptionCallbacks = 0x864;
constexpr int kNoMovie = -1;

// A TV that the game's script has on.
struct Set {
    uint64_t id;
    Vector3 position;
    int movie;       // that it shows, kNoMovie between two
    bool isPlayers;  // switched on with the remote
};

class Remote {
    friend class TvFocus;
public:
    // False when the game's code is not as expected. The TV menu works without the remote.
    bool install(HMODULE module) {
        installed_ = hook(module, 0x36C2F30, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54}, onUsed, theirUsed_) &&
                     hook(module, 0x2055010, {0x48, 0x83, 0xec, 0x28, 0x48, 0x8b, 0x05, 0x5d}, onTextOf, theirTextOf_) &&
                     hook(module, 0x45071F0, {0x56, 0x48, 0x83, 0xec, 0x30, 0x83, 0x79, 0x10}, onSetTitle, theirSetTitle_) &&
                     hook(module, 0x3C17E40, {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x30, 0x83}, onPicture, theirPicture_) &&
                     hook(module, 0x3C10830, {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x83, 0x79}, onRelease, theirRelease_);
        return installed_;
    }

    // Each frame: our channels, the address of the one on the remote's TV ("" for none), and the game's movie there.
    void update(std::optional<dial::Lineup::Channels> channels, const std::string& onTv, int movie) {
        if (!installed_) return;
        std::unique_lock lock(mutex_);
        if (channels) channels_ = std::move(*channels);
        movie_ = movie;
        if (!asked_) shown_ = onTv;
        const std::string title = ownTitle();
        if (title == lastTitle_) return;
        lastTitle_ = title;
        const std::vector<int> options = options_;
        const std::string text = title.empty() ? theirTitle_ : title;
        lock.unlock();
        for (int option : options) {
            if (!call<BOOL>(kOptionExists, option)) continue;
            text_ = text.c_str();
            call<void>(kSetTitle, option, 0x1000ull, kTitleKind, 0);
            text_ = nullptr;
        }
    }

    // What the channel buttons asked for since the last call: the address of one of ours, or "" for the game's channels.
    std::optional<std::string> asked() {
        std::lock_guard lock(mutex_);
        return std::exchange(asked_, std::nullopt);
    }
    bool available() const { return installed_; }

    void bind(Actions buttons) {
        std::lock_guard lock(mutex_);
        buttons_ = buttons;
        action_ = Action::None;
    }

    Action pressed() {
        std::lock_guard lock(mutex_);
        return std::exchange(action_, Action::None);
    }

    static void label(int option, const std::string& name, const std::string& title) {
        text_ = name.c_str();
        call<void>(0xDA932CAEE92F54FBull, option, 0x1000ull);
        text_ = title.c_str();
        call<void>(kSetTitle, option, 0x1000ull, kTitleKind, 0);
        text_ = nullptr;
    }

    // Where the TVs are that were turned off since the last call.
    std::vector<Vector3> turnedOff() {
        std::unique_lock lock(mutex_);
        const std::vector<Entity> tvs = std::exchange(turnedOff_, {});
        lock.unlock();
        std::vector<Vector3> places;
        for (const Entity& tv : tvs)
            if (ENTITY::DOES_ENTITY_EXIST(tv)) places.push_back(ENTITY::GET_ENTITY_COORDS(tv, TRUE));
        return places;
    }

    // The TVs that are on.
    std::vector<Set> sets() {
        std::unique_lock lock(mutex_);
        const std::vector<Lit> lit = lit_;
        lock.unlock();
        std::vector<Set> all;
        for (const Lit& one : lit) {
            if (ENTITY::DOES_ENTITY_EXIST(one.tv)) all.push_back({one.tv.b, ENTITY::GET_ENTITY_COORDS(one.tv, TRUE), one.movie, one.isPlayers});
            else forget(one.tv);
        }
        return all;
    }

private:
    struct Lit {
        Entity tv;
        int movie;
        bool isPlayers;
    };

    void forget(const Entity& tv) {
        std::lock_guard lock(mutex_);
        std::erase_if(lit_, [&](const Lit& one) { return one.tv == tv; });
    }

    template <typename F>
    static bool hook(HMODULE module, uint32_t rva, std::initializer_list<uint8_t> starts, F* mine, F*& theirs) {
        // ViceHook suspends the game's threads to install each hook. Spread them over script ticks.
        scriptWait(0);
        if (hookInstall(module, reinterpret_cast<void*>(game::at(rva)), reinterpret_cast<void*>(mine), reinterpret_cast<void**>(&theirs),
                        starts.begin(), int(starts.size())))
            return true;
        game::log("no TV remote: %x is not as expected", rva);
        return false;
    }

    // ViceHook can run this plugin during the TV script's turn, so the hooks must be told which calls are ours.
    template <typename R, typename... Args>
    static R call(uint64_t native, Args... args) {
        isOurs_ = true;
        struct Done {
            ~Done() { isOurs_ = false; }
        } done;
        return vh::invoke<R>(native, args...);
    }

    static bool isTvScript() {
        if (isOurs_) return false;
        uint64_t result[4] = {}, none[4] = {};
        NativeContext context{none, result, 0, 1};
        reinterpret_cast<Native>(game::at(kScriptName))(&context);
        return uint32_t(result[0]) == kTvScript;
    }

    // The game's channels in the order of its remote: Weazel, Megamundo, Visit Leonida.
    static dial::Builtin builtinOf(std::string title) {
        std::transform(title.begin(), title.end(), title.begin(), [](unsigned char c) { return std::tolower(c); });
        if (title.find("weazel") != std::string::npos) return dial::Builtin::First;
        return title.find("megamundo") != std::string::npos ? dial::Builtin::Between : dial::Builtin::Last;
    }

    dial::Builtin gamesChannel(int ours) const {
        return ours != dial::kBuiltin && movie_ == kNoMovie ? dial::Builtin::None : builtinOf(theirTitle_);
    }

    int shownIndex() const {
        if (shown_.empty()) return dial::kBuiltin;
        const auto found = std::find_if(channels_.begin(), channels_.end(), [&](const auto& channel) { return channel.url == shown_; });
        return found == channels_.end() ? dial::kBuiltin : int(found - channels_.begin());
    }

    // "TV (Weazel)" with our channel's name in it; "" while the game's channel shows.
    std::string ownTitle() const {
        const int index = shownIndex();
        if (index == dial::kBuiltin) return "";
        std::string name = channels_[index].name;
        std::replace(name.begin(), name.end(), '~', '-');  // the game reads what is between two of them as a command
        return theirTitle_.substr(0, theirTitle_.find(" (")) + " (" + name + ")";
    }

    // The player used an option of a prompt. Runs on the game's threads, like everything below.
    static void onUsed(uint8_t* option) {
        const int handle = *reinterpret_cast<int*>(option + kOptionHandle);
        const uint32_t id = *reinterpret_cast<uint32_t*>(option + kOptionId);
        if (handle && only_.usedButton(handle, id)) return theirUsed_(option);
        if (id == kPowerOption) poweredAt_ = GetTickCount64();
        if (id != kChannelsOption || only_.takes(handle, wayOf(handle))) return theirUsed_(option);
        auto& callbacks = *reinterpret_cast<uint32_t*>(option + kOptionCallbacks);
        const uint32_t count = std::exchange(callbacks, 0);  // the script's function for it is not run
        theirUsed_(option);
        callbacks = count;
    }
    bool usedButton(int handle, uint32_t id) {
        if (id != kWatchOption && id != kPowerOption && id != kVolumeOption && id != kChannelsOption) return false;
        const int way = id == kVolumeOption || id == kChannelsOption ? wayOf(handle) : 0;
        std::lock_guard lock(mutex_);
        const auto action = buttons_.used(handle, id, way);
        if (action == Action::None) return false;
        action_ = action;
        return true;
    }

    // The option's control is the button for the next channel.
    static int wayOf(int handle) { return reinterpret_cast<float (*)(int)>(game::at(kControlValue))(handle) > 0 ? 1 : -1; }

    // True when the press is for the game's script.
    bool takes(int handle, int way) {
        std::lock_guard lock(mutex_);
        if (std::find(options_.begin(), options_.end(), handle) == options_.end()) return true;
        const int index = shownIndex();
        const dial::Step step = dial::turn(way, gamesChannel(index), index, int(channels_.size()));
        if (step.ours != index) asked_ = shown_ = step.ours == dial::kBuiltin ? "" : channels_[step.ours].url;
        return step.gameMoves;
    }

    static const char* onTextOf(void* text) { return text_ ? text_ : theirTextOf_(text); }

    static void onSetTitle(NativeContext* context) {
        std::string title;
        if (uint32_t(context->args[2]) == kTitleKind && isTvScript()) {
            std::lock_guard lock(only_.mutex_);
            only_.remember(int(context->args[0]));
            only_.theirTitle_ = theirTextOf_(reinterpret_cast<void*>(context->args[1]));
            title = only_.lastTitle_ = only_.ownTitle();
        }
        if (title.empty()) return theirSetTitle_(context);
        text_ = title.c_str();
        theirSetTitle_(context);
        text_ = nullptr;
    }
    void remember(int option) {
        if (std::find(options_.begin(), options_.end(), option) != options_.end()) return;
        if (options_.size() >= kMostOptions) options_.erase(options_.begin());
        options_.push_back(option);
    }

    static void onPicture(NativeContext* context) {
        if (isTvScript()) {
            std::lock_guard lock(only_.mutex_);
            Entity tv;
            tv.a = context->args[0], tv.b = context->args[1];
            only_.putOn(tv, int(context->args[3]));
        }
        theirPicture_(context);
    }

    void putOn(const Entity& tv, int movie) {
        const auto known = std::ranges::find(lit_, tv, &Lit::tv);
        if (movie == kNoMovie) {
            if (known != lit_.end()) lit_.erase(known);
            if (turnedOff_.size() < kMostSets) turnedOff_.push_back(tv);
        } else if (known != lit_.end()) {
            known->movie = movie;
        } else if (lit_.size() < kMostSets) {
            lit_.push_back({tv, movie, GetTickCount64() < poweredAt_ + kPowerMs});
        }
    }

    static void onRelease(NativeContext* context) {
        if (isTvScript()) {
            std::lock_guard lock(only_.mutex_);
            for (Lit& one : only_.lit_)
                if (one.movie == int(context->args[0])) one.movie = kNoMovie;
        }
        theirRelease_(context);
    }

    static constexpr size_t kMostOptions = 8, kMostSets = 64;
    static constexpr uint64_t kPowerMs = 3000;  // from the press to the picture

    static Remote& only_;
    static inline thread_local const char* text_ = nullptr;  // what the game gets for the next text it asks for
    static inline thread_local bool isOurs_ = false;
    static inline void (*theirUsed_)(uint8_t*);
    static inline const char* (*theirTextOf_)(void*);
    static inline void (*theirSetTitle_)(NativeContext*);
    static inline void (*theirPicture_)(NativeContext*);
    static inline void (*theirRelease_)(NativeContext*);

    mutable std::mutex mutex_;
    bool installed_ = false;
    Actions buttons_;
    Action action_ = Action::None;
    std::vector<ticks::Channel> channels_;
    std::vector<int> options_;  // the game's prompts for the TV, the newest last
    std::string shown_, theirTitle_ = "TV", lastTitle_;
    std::optional<std::string> asked_;
    std::vector<Lit> lit_;
    std::vector<Entity> turnedOff_;
    int movie_ = kNoMovie;  // on the remote's TV
    static inline std::atomic<uint64_t> poweredAt_ = 0;
};

// The hooks outlive a television, so what they use does too.
inline Remote theRemote;
inline Remote& Remote::only_ = theRemote;

}  // namespace remote
