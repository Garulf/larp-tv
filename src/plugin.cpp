// Plex channels on the game's TVs, and YouTube videos cast to them. The helper (helper/larp_tv) fetches them; this shows and plays what it sends.
#include "band.h"
#include "carrier.h"
#include "cast.h"
#include "glow.h"
#include "link.h"
#include <xinput.h>
#include <utility>
#include "keyboard.h"
#include "layouts.h"
#include "menu.h"
#include "phone.h"
#include "placed.h"
#include "remote.h"
#include "screen.h"
#include "spinner.h"
#include "stations.h"
#include "tv_focus.h"
#include "voice.h"
#include "wild.h"

static HMODULE module_;
static std::vector<Key> pressed;  // since the last frame; the handler and the script share a thread

static std::string clipboard() {
    std::string text;
    if (!OpenClipboard(nullptr)) return text;
    if (const HANDLE data = GetClipboardData(CF_UNICODETEXT))
        if (const auto* wide = static_cast<const wchar_t*>(GlobalLock(data))) {
            char utf8[1024] = {};
            if (WideCharToMultiByte(CP_UTF8, 0, wide, -1, utf8, sizeof utf8, nullptr, nullptr)) text = utf8;
            GlobalUnlock(data);
        }
    CloseClipboard();
    return text;
}

class Television {
public:
    Television()
        : key_(configGetInt("", "key", VK_PRIOR)),
          padOpens_(configGetBool("", "pad", TRUE)),
          volume_(std::clamp(configGetInt("", "volume", 70), 0, 100)),
          brightness_(std::clamp(configGetInt("", "brightness", 3), Glow::kLeast, Glow::kMost)),
          link_(queue_, uint16_t(configGetInt("", "port", 47610))) {
        placed_.load();
    }

    void install() {
        if (!MovieSwap::install(module_) || !remote::theRemote.install(module_)) game::log("the game's own remote won't have your channels");
        if (!voice::Voice::install(module_)) game::log("no sound: the game's movies are not as expected");
        inputClaim(module_, "larp-tv", &key_, 1, "TV menu");
        if (const char* problem = configGetBool("", "phone", TRUE) ? phone_.install(module_) : nullptr) game::log("no app on the phone: %s", problem);
    }

    void frame() {
#ifdef TV_KEYLOG
        if (GetTickCount64() < keyLogUntil_)
            for (int code = 8; code < 255; ++code)
                if (GetAsyncKeyState(code) < 0) game::log("Windows says %02x is down", code);
#endif
        const Vector3 player = world::player();
        placed_.update(player);
        for (const Key& key : std::exchange(pressed, {})) press(key);
        for (const Key& key : keyboard_.take())
            if (isFromHook(key.code)) press(key);
        if (closing_) closeOnceLetGo();
        if (!menu_.isOpen()) giveInputBack();
        sets_ = remote::theRemote.sets();
        obeyRemote();
        usePhone();
        obeyApp();
        useTvRemote(player);
        lookAfterWildTvs();
        if (watching()) watch();
        if (menu_.isOpen()) {
            menu_.update(model());
            menu_.draw();
            holdGamePad(module_, "larp-tv", XINPUT_GAMEPAD_X);
        } else if (padMayOpen()) {
            holdGamePad(module_, "larp-tv", XINPUT_GAMEPAD_DPAD_LEFT);
        }
    }

    // While the game is paused or loading, no key counts.
    void rest() {
        focus_.close();
        pressed.clear();
        keyboard_.take();
        if (!menu_.isOpen()) giveInputBack();
    }

    // The menu's own key acts when it is let go, see closeSoon.
    bool actsNow(DWORD code, bool isUp) const { return isUp == (code == DWORD(key_)); }

    // While the menu is open the keyboard hook brings the keys, except the menu's own key and the pad's buttons.
    bool isFromHook(DWORD code) const {
        const bool isPad = code >= VK_GAMEPAD_A && code <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT;
        return keyboard_.isRunning() && !isPad && code != DWORD(key_);
    }

    // Puts the game back as it was, without waiting: ViceHook is about to unload the plugin.
    void leave() {
        focus_.leave();
        if (watching()) turnOff();
        placed_.takeAll();
    }

    bool watching() const { return !url_.empty(); }
    const Link& link() const { return link_; }
    size_t channelCount() const { return lineup_.all().size(); }
    uint32_t gaps() const { return feed_.gaps(); }
    const game::Object& tv() const { return tv_; }
    size_t menuRow() const { return menu_.selected(); }
    uint32_t picturesShown() const { return picturesShown_; }
    double msPerPicture() const { return picturesShown_ ? msDrawing_ / picturesShown_ : 0; }

private:
    static constexpr const char* kNoTv = "No TV near you. Go closer to one.";
    static constexpr float kNear = 10, kNearForApp = 30, kForget = 60, kSameTv = 0.5f, kWildFrom = 20, kWildTo = 30;
    static constexpr float kLitDims = 3;  // a TV that plays a movie shines by itself: brightness 3 looks like the game's channels
    static constexpr float kOffNeeds = 3;  // the same TV switched off gives no light, in rooms that are mostly dim
    static constexpr uint64_t kLostMs = 3000, kSpinnerMs = 33, kLetGoMs = 150, kHeldTooLongMs = 2000, kLastSoundMs = 500, kTellAppMs = 1000, kCodeMs = 270000, kMovieLoadsMs = 2000;

    MenuModel model() const {
        std::string status = link_.connected() ? link_.status() : "The TV helper is not running";
        return {lineup_.tv(), url_, std::move(status), tvNear_, tvNear_ && placed_.isOneOfOurs(tv_.position), volume_, brightness_};
    }

    // In a vehicle these buttons are the radio's.
    bool padMayOpen() const { return padOpens_ && keyIsDown(VK_GAMEPAD_RIGHT_SHOULDER) && PED::IS_PED_ON_FOOT(PLAYER::PLAYER_PED_ID()); }

    void press(const Key& key) {
        const bool padCombo = key.code == VK_GAMEPAD_DPAD_LEFT && padMayOpen();
        if (key.code == DWORD(key_) || padCombo) return menu_.isOpen() ? closeSoon() : openMenu();
        if (!menu_.isOpen() || closing_ || !inputOwnerIsTop(owner_)) return;
        if (key.ctrl) return key.code == 'V' ? pressInMenu({key.code, clipboard()}) : void();
        pressInMenu(key);
    }

    void pressInMenu(const Key& key) {
        menu_.update(model());
        const Choice choice = menu_.press(key);
        switch (choice.act) {
            case Act::None: break;
            case Act::Watch: tune(choice.text); break;
            case Act::Remove: link_.say("remove " + choice.text); break;
            case Act::Add: link_.say("add " + choice.text); break;
            case Act::Skip: link_.say("next " + std::to_string(generation_)); break;
            case Act::Off: stopPlaying(); break;
            case Act::Quieter: setVolume(volume_ - 5); break;
            case Act::Louder: setVolume(volume_ + 5); break;
            case Act::Darker: setBrightness(brightness_ - 1); break;
            case Act::Brighter: setBrightness(brightness_ + 1); break;
            case Act::Place: placeTv(); break;
            case Act::TakeAway: takeTvAway(); break;
            case Act::Close: closeSoon(); break;
        }
    }

    void openMenu() {
        menu_.open();
        closing_ = false;
        if (!keyboard_.start()) game::log("no keyboard hook: fast typing may lose letters");
        if (!owner_) owner_ = inputOwnerPush(module_, "larp-tv", VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
        link_.say("list");  // the file may have been edited by hand
        findTv();
    }

    // The TV that the menu is for: the one that is watched, also from afar, or the nearest.
    void findTv() {
        if (watching() && !isWild_) return;
        game::Object found;
        tvNear_ = world::nearestTv(world::player(), kNear, found);
        if (watching() && (!tvNear_ || !isSame(found.position))) turnOff();
        if (tvNear_) tv_ = found;
    }
    bool isSame(const Vector3& place) const { return game::distance(place, tv_.position) < kSameTv; }

    // ViceHook's window comes and goes with the menu, and Windows misses a key that is let go at that moment: Escape
    // would stay down and open the game's pause menu. So the menu only opens and closes while no key is down.
    void closeSoon() {
        closing_ = true;
        closingSince_ = GetTickCount64();
    }
    void closeOnceLetGo() {
        if (keyboard_.isAnyHeld() && GetTickCount64() - closingSince_ < kHeldTooLongMs) return;
        closing_ = false;
        menu_.close();
        closedAt_ = GetTickCount64();
    }

    void giveInputBack() {
        if (!owner_) return;
        const uint64_t closedFor = GetTickCount64() - closedAt_;
        if (closedFor < kLetGoMs) return;
        inputOwnerPop(std::exchange(owner_, 0));
        keyboard_.stop();
#ifdef TV_KEYLOG
        game::log("let go after %llu ms, held %d", closedFor, keyboard_.isAnyHeld());
        keyLogUntil_ = GetTickCount64() + 1500;
#endif
    }

    void setVolume(int volume) {
        volume_ = std::clamp(volume, 0, 100);
        configSet("", "volume", std::to_string(volume_).c_str());
    }

    void setBrightness(int brightness) {
        brightness_ = std::clamp(brightness, Glow::kLeast, Glow::kMost);
        configSet("", "brightness", std::to_string(brightness_).c_str());
    }

    bool placeTv() {
        Vector3 at;
        if (!placed_.place(at)) {
            link_.setStatus("The game placed no TV here");
            return false;
        }
        if (watching()) turnOff();
        scriptWait(500);  // its materials load
        tvNear_ = world::nearestTv(at, 1.0f, tv_);
        link_.setStatus(tvNear_ ? "Placed a TV" : "The placed TV was not found");
        return tvNear_;
    }

    void takeTvAway() {
        const Vector3 at = tv_.position;
        if (watching()) turnOff();
        placed_.remove(at);
        tvNear_ = false;
        link_.setStatus("");
    }

    void useTvRemote(const Vector3& player) {
        using remote::Action;
        if (!focus_.focused(player, menu_.isOpen() || owner_)) return;
        const auto at = focus_.position();
        const bool here = watching() && isSame(at);
        const auto action = remote::theRemote.pressed();
        if (action == Action::Watch && focus_.closeUp()) return focus_.close();
        if (action == Action::Watch && here) focus_.watch(tv_, player);
        if (action == Action::Power && here) {
            leaveToPlayer();
            turnOff();
        } else if (action == Action::Louder || action == Action::Quieter) {
            if (here) setVolume(volume_ + (action == Action::Louder ? 5 : -5));
        } else if (action == Action::Power || action == Action::Next || action == Action::Previous) {
            const auto url = lineup_.stepFrom(here ? url_ : "", action == Action::Previous ? -1 : 1);
            if (!url.empty() && link_.connected()) {
                if (!here) {
                    game::Object screen;
                    if (!focus_.screenAtTarget(screen)) return focus_.close();
                    if (watching()) turnOff();
                    tv_ = screen;
                    tvNear_ = true;
                }
                tuneHere(url);
            }
        }
        const bool playing = watching() && isSame(at);
        focus_.show(playing, volume_, !playing ? "" : cast_.isOn() ? "YouTube" : nameOf(lineup_.all(), url_));
    }

    // The game's own remote was used on a TV of the game's.
    void obeyRemote() {
        auto& remote = remote::theRemote;
        const auto asked = remote.asked();
        const auto off = remote.turnedOff();
        const bool isOff = std::ranges::any_of(off, [&](const Vector3& place) { return isSame(place); });
        if (watching() && asked) leaveToPlayer();
        if (watching() && (isOff || (asked && asked->empty()))) turnOff();
        if (asked && !asked->empty() && *asked != url_) tuneByRemote(*asked);

        const auto place = remotesTv();
        const bool isHere = watching() && place && isSame(*place);
        auto channels = lineup_.update(link_.takeChannels(), url_, cast_.isOn());
        remote.update(std::move(channels), isHere && !isWaiting_ ? url_ : "", place ? movieAt(*place) : remote::kNoMovie);
    }

    void tuneByRemote(const std::string& url) {
        const auto place = remotesTv();
        if (!place) return;
        if (watching() && !isSame(*place)) turnOff();
        if (watching() || world::nearestTv(*place, kSameTv, tv_)) tuneHere(url);
    }

    // The TV that the game's remote is for: the nearest of those that are on.
    std::optional<Vector3> remotesTv() const {
        if (sets_.empty() && !(watching() && carrier_.isOnTv())) return {};
        const Vector3 me = world::player();
        std::optional<Vector3> nearest;
        if (watching() && carrier_.isOnTv()) nearest = tv_.position;
        for (const auto& set : sets_)
            if (!nearest || game::distance(set.position, me) < game::distance(*nearest, me)) nearest = set.position;
        return nearest;
    }
    int movieAt(const Vector3& place) const {
        const auto set = std::ranges::find_if(sets_, [&](const auto& one) { return game::distance(one.position, place) < kSameTv; });
        return set == sets_.end() ? remote::kNoMovie : set->movie;
    }
    bool isRemotesTv() const {
        return std::ranges::any_of(sets_, [&](const auto& set) { return isSame(set.position); });
    }

    // The game switched these on, not the player.
    void lookAfterWildTvs() {
        std::vector<uint64_t> tvs;
        for (const auto& set : sets_)
            if (!set.isPlayers && !stations_.isFixed(set.position)) tvs.push_back(set.id);
        wild_.see(tvs, lineup_.all());
        if (sets_.empty() && !isWild_) return;
        const Vector3 me = world::player();
        if (watching()) {
            if (isWild_ && (!isRemotesTv() || game::distance(tv_.position, me) > kWildTo)) turnOff();
            return;
        }
        const remote::Set* nearest = nullptr;
        for (const auto& set : sets_)
            if (!wild_.channelOf(set.id).empty() && game::distance(set.position, me) < (nearest ? game::distance(nearest->position, me) : kWildFrom)) nearest = &set;
        if (!nearest || nearest->movie == remote::kNoMovie) return;
        if (world::movieAt(nearest->position, kSameTv, tv_)) tuneWild(wild_.channelOf(nearest->id));
    }

    // The game's channel stays on until the first picture of ours is there.
    void tuneWild(const std::string& url) {
        url_ = url;
        isWild_ = isWaiting_ = true;
        lastDrawn_ = nullptr;
        queue_.retune(++generation_);
        link_.say("tune " + std::to_string(generation_) + " " + url);
        game::log("a TV of the game's %.0f m away gets %s", game::distance(tv_.position, world::player()), url.c_str());
    }

    // The video on the TV was sent by YouTube's own app on a real phone, so it belongs to none of the channels.
    bool isFromApp() const { return cast_.isOn() && cast_.video().channel == cast_.video().url; }

    void obeyApp() {
        using Kind = cast::Command::Kind;
        for (const cast::Command& command : link_.takeCommands()) {
            switch (command.kind) {
                case Kind::None: break;
                case Kind::Play:
                    if (!takeNearestTv(kNearForApp) || !castHere({command.video, command.video, "", "", 0}, command.number)) link_.say("refused");
                    break;
                case Kind::Pause: if (cast_.isOn() && !cast_.isPaused()) pauseOrPlay(); break;
                case Kind::Resume: if (cast_.isOn() && cast_.isPaused()) pauseOrPlay(); break;
                case Kind::Seek: if (cast_.isOn()) goTo(command.number); break;
                case Kind::Stop: if (cast_.isOn()) stopPlaying(); break;
                case Kind::Volume: setVolume(command.number); break;
                case Kind::About: if (isFromApp() && cast_.video().url == command.video) cast_.learn(command.title, command.by, command.number); break;
            }
        }
        tellApp();
    }

    // At once when something changed, and each second for how far it is.
    void tellApp() {
        if (!link_.connected()) return;
        const char* state = !cast_.isOn() ? "none" : cast_.isPaused() ? "paused" : cast_.isLoading() ? "loading" : "playing";
        const std::string after = " " + std::to_string(cast_.isOn() ? cast_.video().seconds : 0) + " " + std::to_string(volume_) + (cast_.isOn() ? " " + cast_.video().url : "");
        const uint64_t now = GetTickCount64();
        if (now < tellsApp_ && state + after == toldApp_) return;
        toldApp_ = state + after;
        tellsApp_ = now + kTellAppMs;
        link_.say("casting " + std::string(state) + " " + std::to_string(cast_.position()) + after);
    }

    void usePhone() {
        for (auto& listing : link_.takeListings()) phone_.receive(std::move(listing));
        for (auto& [video, preview] : link_.takePreviews()) phone_.receive(video, std::move(preview));
        if (phone_.wasOpened()) {
            link_.say("list");
            phoneNotice_ = cast_.isOn() || isTvNear() ? "" : kNoTv;
        }
        if (!phone_.needsUpdate()) return;
        const phone::Now now = phoneNow();
        for (const phone::Choice& choice : phone_.frame(now)) obeyPhone(choice);
        if (const uint64_t time = GetTickCount64(); phone_.showsCode() && time >= asksCode_) {
            asksCode_ = time + kCodeMs;
            link_.say("code");
        }
        if (const std::string videos = phone_.wantedPreviews(now); !videos.empty()) link_.say("pictures" + videos);
    }

    void obeyPhone(const phone::Choice& choice) {
        if (choice.act != phone::Act::None) phoneNotice_.clear();
        switch (choice.act) {
            case phone::Act::None: break;
            case phone::Act::List: link_.say("videos " + choice.channel); break;
            case phone::Act::Cast: castFromPhone(choice); break;
            case phone::Act::JumpBack: jump(-cast::Cast::kJump); break;
            case phone::Act::JumpOn: jump(cast::Cast::kJump); break;
            case phone::Act::PauseOrPlay: pauseOrPlay(); break;
            case phone::Act::Code: asksCode_ = 0; break;
            case phone::Act::Quieter: setVolume(volume_ - 5); break;
            case phone::Act::Louder: setVolume(volume_ + 5); break;
            case phone::Act::Off: stopPlaying(); break;
        }
    }

    phone::Now phoneNow() const {
        phone::Now now{link_.connected(), ticks::only(false, lineup_.all()), {}, link_.appLink(), volume_, phoneNotice_};
        if (!cast_.isOn()) return now;
        const cast::Video& video = cast_.video();
        now.casting = {video.url, video.title, video.by, video.seconds, int(cast_.position()), cast_.isPaused(), cast_.isLoading()};
        return now;
    }
    static std::string nameOf(const std::vector<ticks::Channel>& channels, const std::string& url) {
        const auto found = std::ranges::find(channels, url, &ticks::Channel::url);
        return found == channels.end() ? "" : found->name;
    }
    bool isTvNear() const {
        game::Object tv;
        return world::nearestTv(world::player(), kNear, tv);
    }

    // The phone plays on the TV nearest to the player, also when another one is on.
    bool takeNearestTv(float reach = kNear) {
        game::Object tv;
        if (!link_.connected()) return false;
        if (!world::nearestTv(world::player(), reach, tv)) {
            phoneNotice_ = kNoTv;
            return false;
        }
        if (watching() && !isSame(tv.position)) turnOff();
        if (!watching()) tv_ = tv;
        return tvNear_ = true;
    }

    void castFromPhone(const phone::Choice& choice) {
        const phone::Video& video = choice.video;
        if (takeNearestTv()) castHere({choice.channel, video.url, video.title, nameOf(lineup_.all(), choice.channel), video.seconds});
    }

    bool castHere(cast::Video video, double seconds = 0) {
        if (!lightUp()) return false;
        leaveToPlayer();
        if (!cast_.isOn()) before_ = url_;
        url_ = video.channel;
        endsAt_ = 0;
        game::log("cast %s", video.url.c_str());
        cast_.begin(std::move(video), GetTickCount64(), seconds);
        lastDrawn_ = nullptr;
        hush();
        return true;
    }

    void pauseOrPlay() {
        cast_.pauseOrPlay(GetTickCount64());
        if (cast_.isPaused()) hush();
    }

    void jump(int seconds) { goTo(cast_.position() + seconds); }
    void goTo(double seconds) {
        cast_.goTo(seconds, GetTickCount64());
        if (cast_.isPaused()) return;
        lastDrawn_ = nullptr;
        hush();
    }

    // Nothing more of what plays now, while the TV stays ours.
    void hush() {
        queue_.retune(++generation_);
        link_.say("stop " + std::to_string(generation_));
    }

    void keepCasting() {
        const uint64_t now = GetTickCount64();
        if (const auto start = cast_.takeStart(now)) {
            queue_.retune(++generation_);
            link_.say("cast " + std::to_string(generation_) + " " + std::to_string(*start) + " " + cast_.video().url + " " + cast_.video().channel);
        }
        if (const auto problem = link_.takeEnd(generation_)) {
            if (!problem->empty()) phoneNotice_ = "Can't play it: " + *problem;
            endsAt_ = now + (problem->empty() ? kLastSoundMs : 0);
        }
        if (endsAt_ && queue_.size()) endsAt_ = now + kLastSoundMs;  // the end of the video still waits to be played
        if (endsAt_ && now >= endsAt_) stopPlaying();
    }

    // After a cast the TV goes back to what it was on.
    void stopPlaying() {
        leaveToPlayer();
        const bool goesBack = cast_.isOn() && !before_.empty();
        goesBack ? tuneHere(before_) : turnOff();
    }

    void tune(const std::string& url) {
        if (!link_.connected()) return;
        findTv();
        if (!watching() && !tvNear_ && !placeTv()) return;
        tuneHere(url);
    }

    // Makes the TV ours, if it isn't yet.
    bool lightUp() {
        isWild_ = isWaiting_ = false;
        if (screen_.isAttached()) return true;
        if (!picture_.isMade() && !picture_.create()) return link_.setStatus("The game made no picture for the TV"), false;
        litAt_ = GetTickCount64();
        if (screen_.attach(tv_, focus_.hasTarget() && isSame(focus_.position()))) return true;
        screen_.detach();
        return link_.setStatus("This TV can't be used"), false;
    }

    void tuneHere(const std::string& url) {
        if (!lightUp()) return;
        leaveToPlayer();
        endCast();
        url_ = url;
        lastDrawn_ = nullptr;
        queue_.retune(++generation_);
        link_.say("tune " + std::to_string(generation_) + " " + url);
        game::log("tuned to %s", url.c_str());
    }

    void endCast() {
        cast_.end();
        endsAt_ = 0;
    }

    void turnOff() {
        endCast();
        voice::Voice::carry(nullptr, voice::kNoMovie);
        carrier_.close();
        screen_.detach();
        url_.clear();
        isWild_ = isWaiting_ = false;
        hush();
        link_.setStatus("");
    }

    void watch() {
        if (!link_.connected() || game::distance(world::player(), tv_.position) > kForget) return turnOff();
        if (cast_.isOn()) keepCasting();
        if (!watching() || (isWaiting_ && !showWild())) return;
        if (!screen_.alive() && (isWild_ ? turnOff(), true : !findAgain())) return;
        voice::Voice::setVolume(volume_ / 100.0f);
        const int movie = movieOnTv();
        voice::Voice::carry(&feed_, movie);
        const uint64_t now = GetTickCount64();
        if (movie == voice::kNoMovie && now < litAt_ + kMovieLoadsMs) return;
        ticks::TickPtr tick = voice::Voice::heard();
        if (tick && tick->generation != generation_) tick = nullptr;  // still the channel before
        if (tick && cast_.isOn()) cast_.show(tick->number);
        if (tick && tick.get() != lastDrawn_) {
            lastDrawn_ = tick.get();
            draw(tick->picture.data());
            ++picturesShown_;
        } else if (!tick && !lastDrawn_ && now >= nextSpinner_) {
            nextSpinner_ = now + kSpinnerMs;
            drawSpinner();
        }
    }

    // The player has chosen something for this TV, or nothing.
    void leaveToPlayer() {
        for (const auto& set : sets_)
            if (isSame(set.position)) wild_.giveBack(set.id);
    }

    bool showWild() {
        if (!queue_.size()) return false;
        const bool isLit = lightUp();
        isWild_ = true;
        if (!isLit) return turnOff(), false;
        if (const ticks::TickPtr first = queue_.pop()) {  // stands still until the sound begins
            lastDrawn_ = first.get();
            draw(first->picture.data());
        }
        return true;
    }

    // The movie whose sound is ours: the one the game shows on the TV, else one of our own.
    int movieOnTv() {
        const int theirs = movieAt(tv_.position);
        if (theirs == voice::kNoMovie) return carrier_.movieFor(tv_.entity);
        carrier_.giveWay();
        return theirs;
    }

    float light() const {
        if (screen_.isLit()) return float(brightness_) / kLitDims;
        return float(brightness_) * (isRemotesTv() ? kOffNeeds : 1);
    }

    void draw(const uint8_t* picture) {
        const auto began = std::chrono::steady_clock::now();
        useLight(light());
        const bool isDrawn = picture_.drawNext([&, isPlain = screen_.isPlain()](uint8_t* pixels, uint32_t pitch) {
            if (isPlain) return band::light<ticks::kWidth>(glow_, picture, ticks::kHeight, pixels, pitch);
            constexpr size_t kRow = size_t(ticks::kWidth) * 4;
            for (uint32_t y = 0; y < ticks::kHeight; ++y)
                glow_.light(picture + kRow * y, reinterpret_cast<uint64_t*>(pixels + size_t(pitch) * y), ticks::kWidth);
        });
        if (isDrawn) screen_.show(picture_.shown());
        msDrawing_ += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    }

    // The TV's object can be made anew when its room loads again.
    bool findAgain() {
        const uint64_t now = GetTickCount64();
        if (!lostAt_) {
            lostAt_ = now;
            screen_.detach();
        }
        if (now >= nextSearch_) {
            nextSearch_ = now + 500;
            game::Object found;
            if (world::nearestTv(tv_.position, kSameTv, found)) {
                tv_ = found;
                if (screen_.attach(tv_)) {
                    lostAt_ = 0;
                    return true;
                }
            }
            screen_.detach();
        }
        if (now - lostAt_ > kLostMs) {
            lostAt_ = 0;
            tvNear_ = false;
            turnOff();
        }
        return false;
    }

    void useLight(float light) {
        if (light != light_) glow_ = Glow(light_ = light);
    }

    void drawSpinner() {
        constexpr int kLeft = (ticks::kWidth - spinner::kSize) / 2, kTop = (ticks::kHeight - spinner::kSize) / 2;
        const spinner::Arc arc = spinner::arcAt(GetTickCount64());
        spinnersPicture_.resize(size_t(ticks::kWidth) * ticks::kHeight * 4);
        for (int y = 0; y < spinner::kSize; ++y)
            for (int x = 0; x < spinner::kSize; ++x)
                memset(&spinnersPicture_[(size_t(ticks::kWidth) * (kTop + y) + kLeft + x) * 4], spinner::shade(arc, x, y), 4);
        draw(spinnersPicture_.data());
    }

    const int key_;
    const bool padOpens_;
    int volume_, brightness_;
    ticks::Queue queue_{22};  // 0.73 s: up to 0.38 s of sound waits in the game
    ticks::Feed feed_{queue_};
    Carrier carrier_;
    Link link_;
    dial::Lineup lineup_;
    PlacedTvs placed_;
    remote::TvFocus focus_;
    Picture picture_{ticks::kWidth, ticks::kHeight, image::Float16};  // see glow.h
    Screen screen_;
    Menu menu_;
    PhoneApp phone_;
    std::string phoneNotice_, toldApp_;
    Keyboard keyboard_;
#ifdef TV_KEYLOG
    uint64_t keyLogUntil_ = 0;
#endif
    float light_ = 1;
    Glow glow_{light_};
    game::Object tv_;
    std::string url_;     // the channel on the TV, or that of the video cast to it
    std::string before_;  // the channel to go back to after the cast, or nothing
    cast::Cast cast_;
    std::vector<remote::Set> sets_;  // the TVs that the game has on
    WildTvs wild_{configGetInt("", "wild", 50), GetTickCount()};
    Stations stations_;
    bool isWild_ = false, isWaiting_ = false;  // a TV that the player didn't choose has our channel, or will have it
    bool tvNear_ = false, closing_ = false;
    int owner_ = 0;
    uint32_t generation_ = 0, picturesShown_ = 0;
    double msDrawing_ = 0;
    std::vector<uint8_t> spinnersPicture_;  // RGBA
    const ticks::Tick* lastDrawn_ = nullptr;
    uint64_t nextSpinner_ = 0, nextSearch_ = 0, lostAt_ = 0, closedAt_ = 0, closingSince_ = 0, endsAt_ = 0, tellsApp_ = 0, asksCode_ = 0, litAt_ = 0;
};

static std::unique_ptr<Television> television;

#ifdef TV_SELFTEST
#include "selftest.h"
#endif

static void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL, BOOL isUp) {
    if (!television->actsNow(key, isUp) || pressed.size() > 64 || television->isFromHook(key)) return;
    char text[16] = {};
    keyToText(key, text, sizeof text);
    pressed.push_back({key, text, keyIsDown(VK_CONTROL) && !keyIsDown(VK_RMENU)});
}

static void onUnload() {
    keyboardHandlerUnregister(onKey);
    if (television) television->leave();
    television.reset();
}

static void scriptMain() {
    if (!game::buildIsKnown()) return;
    remote::TvFocus::install();
    for (int steady = 0; steady < 16; steady = world::isPlaying() ? steady + 1 : 0) scriptWait(500);
    television = std::make_unique<Television>();
    television->install();
    keyboardHandlerRegister(onKey);
    game::log("ready");
    while (true) {
        scriptWait(0);
        if (!world::isPlaying()) {
            television->rest();
            continue;
        }
#ifdef TV_SELFTEST
        selftest::step(*television);
        selftest::frame(*television);
#else
        television->frame();
#endif
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        module_ = module;
        unloadHandlerRegister(module, onUnload);
        scriptRegister(module, scriptMain);
        if (!Layouts::install(module)) game::log("no app on the phone: the game's code differs");
    }
    if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return TRUE;
}
