// The game's own TV remote. Its channel buttons go on from the game's channels to the YouTube ones and back, the game's
// prompt names the YouTube channel that shows, and turning the TV off turns YouTube off.
//
// The game's TV script never learns about YouTube: its movie goes on in silence with our picture in its place (screen.h),
// and the presses that move among YouTube channels don't reach it.
#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "dial.h"
#include "game.h"
#include "ticks.h"

namespace remote {

struct NativeContext {
    uint64_t* args;
    uint64_t* ret;
    int32_t argc, retc;
};
using Native = void (*)(NativeContext*);

constexpr uint32_t kTvScript = 0x5B5EEFFE, kChannelsOption = 0xBA161076, kTitleKind = 0x14253E66;
constexpr uint64_t kSetTitle = 0x1932244C80CF42D2ull, kPictureOnEntity = 0xB385BE27CFC70B7Aull,
                   kMovieVolume = 0x1EB7555E83290BD6ull, kOptionExists = 0xBF3072E0CFFAE89Eull;
constexpr uint32_t kScriptName = 0x445E0B0, kControlValue = 0x4517060;
constexpr size_t kOptionId = 0x24, kOptionHandle = 0x248, kOptionCallbacks = 0x864;
constexpr int kNoMovie = -1;
// The game's movies: the ids of the ones scripts opened, and the function that finds one. A movie lists the things it is
// heard from, each with the level the remote set, in decibels.
constexpr uint32_t kMovieIds = 0xAB42E40, kFindMovie = 0x51B60;
constexpr size_t kSounds = 0x10, kSoundBytes = 0x14, kMostSounds = 32, kSoundLevel = 0x10;
constexpr uint32_t kNoSound = 0xFFFFFFFF;

class Remote {
public:
    // False when the game's code is not as expected. The TV menu works without the remote.
    bool install(HMODULE module) {
        installed_ = hook(module, 0x36C2F30, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54}, onUsed, theirUsed_) &&
                     hook(module, 0x2055010, {0x48, 0x83, 0xec, 0x28, 0x48, 0x8b, 0x05, 0x5d}, onTextOf, theirTextOf_) &&
                     hook(module, 0x45071F0, {0x56, 0x48, 0x83, 0xec, 0x30, 0x83, 0x79, 0x10}, onSetTitle, theirSetTitle_) &&
                     hook(module, 0x3C17E40, {0x56, 0x57, 0x53, 0x48, 0x83, 0xec, 0x30, 0x83}, onPicture, theirPicture_) &&
                     hook(module, 0x3C10830, {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x83, 0x79}, onRelease, theirRelease_) &&
                     hook(module, 0x3C128E0, {0x56, 0x57, 0x48, 0x83, 0xec, 0x28, 0x83, 0x79}, onVolume, theirVolume_);
        return installed_;
    }

    // Each frame: the YouTube channels, and the address of the one on the remote's TV ("" for none).
    void update(std::vector<ticks::Channel> channels, const std::string& onTv) {
        if (!installed_) return;
        std::unique_lock lock(mutex_);
        channels_ = std::move(channels);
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

    // What the channel buttons asked for since the last call: a YouTube channel's address, or "" for the game's channels.
    std::optional<std::string> asked() {
        std::lock_guard lock(mutex_);
        return std::exchange(asked_, std::nullopt);
    }
    bool wasTurnedOff() {
        std::lock_guard lock(mutex_);
        return std::exchange(turnedOff_, false);
    }

    // The TV the game's script last put a picture on.
    bool whereIsTv(Vector3& at) const {
        std::unique_lock lock(mutex_);
        const Entity tv = tv_;
        lock.unlock();
        if (!tv.valid() || !ENTITY::DOES_ENTITY_EXIST(tv)) return false;
        at = ENTITY::GET_ENTITY_COORDS(tv, TRUE);
        return true;
    }

    // How loud the remote has the TV, from 0 to 1.
    float loudness() const {
        std::unique_lock lock(mutex_);
        const int movie = movie_;
        lock.unlock();
        uint32_t id = 0;
        if (movie == kNoMovie || !game::read(game::at(kMovieIds) + 4 * movie, id)) return 1;
        const uintptr_t found = reinterpret_cast<uintptr_t (*)(uint32_t)>(game::at(kFindMovie))(id);
        for (size_t i = 0; found && i < kMostSounds; ++i) {
            const uintptr_t sound = found + kSounds + kSoundBytes * i;
            uint32_t from = kNoSound;
            float level = 0;
            if (game::read(sound, from) && from != kNoSound && game::read(sound + kSoundLevel, level))
                return std::pow(10.0f, std::clamp(level, -100.0f, 0.0f) / 20);
        }
        return 1;
    }

    // Silences the game's movie on its TV.
    void silence() {
        std::unique_lock lock(mutex_);
        silent_ = true;
        const int movie = movie_;
        lock.unlock();
        if (movie != kNoMovie) call<void>(kMovieVolume, movie, 0.0f);
    }
    void giveSoundBack() {
        std::unique_lock lock(mutex_);
        const bool wasSilent = std::exchange(silent_, false);
        const int movie = movie_;
        lock.unlock();
        if (wasSilent && movie != kNoMovie) call<void>(kMovieVolume, movie, 1.0f);
    }

private:
    template <typename F>
    static bool hook(HMODULE module, uint32_t rva, std::initializer_list<uint8_t> starts, F* mine, F*& theirs) {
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

    int shownIndex() const {
        const auto found = std::find_if(channels_.begin(), channels_.end(), [&](const auto& channel) { return channel.url == shown_; });
        return shown_.empty() || found == channels_.end() ? dial::kBuiltin : int(found - channels_.begin());
    }

    // "TV (Weazel)" with the YouTube channel's name in it; "" while the game's channel shows.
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
        if (*reinterpret_cast<uint32_t*>(option + kOptionId) != kChannelsOption || only_.takes(handle, wayOf(handle))) return theirUsed_(option);
        auto& callbacks = *reinterpret_cast<uint32_t*>(option + kOptionCallbacks);
        const uint32_t count = std::exchange(callbacks, 0);  // the script's function for it is not run
        theirUsed_(option);
        callbacks = count;
    }
    // The option's control is the button for the next channel.
    static int wayOf(int handle) { return reinterpret_cast<float (*)(int)>(game::at(kControlValue))(handle) > 0 ? 1 : -1; }

    // True when the press is for the game's script.
    bool takes(int handle, int way) {
        std::lock_guard lock(mutex_);
        if (std::find(options_.begin(), options_.end(), handle) == options_.end()) return true;
        const int index = shownIndex();
        const dial::Step step = dial::turn(way, builtinOf(theirTitle_), index, int(channels_.size()));
        if (step.youtube != index) asked_ = shown_ = step.youtube == dial::kBuiltin ? "" : channels_[step.youtube].url;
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
            const int movie = int(context->args[3]);
            if (movie == kNoMovie && tv == only_.tv_ && only_.movie_ != kNoMovie) only_.turnedOff_ = true;
            if (movie != kNoMovie || tv == only_.tv_) only_.movie_ = movie;
            if (movie != kNoMovie) only_.tv_ = tv;
        }
        theirPicture_(context);
    }

    static void onRelease(NativeContext* context) {
        if (isTvScript()) {
            std::lock_guard lock(only_.mutex_);
            if (int(context->args[0]) == only_.movie_) only_.movie_ = kNoMovie;
        }
        theirRelease_(context);
    }

    static void onVolume(NativeContext* context) {
        uint64_t silent[2] = {context->args[0], 0};
        NativeContext changed{silent, context->ret, context->argc, context->retc};
        bool isSilent = false;
        if (isTvScript()) {
            std::lock_guard lock(only_.mutex_);
            isSilent = only_.silent_;
        }
        theirVolume_(isSilent ? &changed : context);
    }

    static constexpr size_t kMostOptions = 8;

    static Remote& only_;
    static inline thread_local const char* text_ = nullptr;  // what the game gets for the next text it asks for
    static inline thread_local bool isOurs_ = false;
    static inline void (*theirUsed_)(uint8_t*);
    static inline const char* (*theirTextOf_)(void*);
    static inline void (*theirSetTitle_)(NativeContext*);
    static inline void (*theirPicture_)(NativeContext*);
    static inline void (*theirRelease_)(NativeContext*);
    static inline void (*theirVolume_)(NativeContext*);

    mutable std::mutex mutex_;
    bool installed_ = false, turnedOff_ = false, silent_ = false;
    std::vector<ticks::Channel> channels_;
    std::vector<int> options_;  // the game's prompts for the TV, the newest last
    std::string shown_, theirTitle_ = "TV", lastTitle_;
    std::optional<std::string> asked_;
    Entity tv_;
    int movie_ = kNoMovie;
};

// The hooks outlive a television, so what they use does too.
inline Remote theRemote;
inline Remote& Remote::only_ = theRemote;

}  // namespace remote
