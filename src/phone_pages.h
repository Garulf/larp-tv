// The app on the phone: what its pages say, and what choosing something on them does. The pages themselves are the game's kind
// (layouts/phone_app.py), and the game moves the focus and goes from one to another. No Windows or game code here
// (tests/phone_pages_test.cpp).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "ticks.h"

namespace phone {

struct Video {
    std::string url, title;
    int seconds = 0;
};

struct Listing {
    std::string channel;
    std::string problem;  // why there is nothing
    std::vector<Video> videos;
};

inline Listing parseListing(const std::string& text) {
    Listing listing;
    for (size_t at = 0, line = 0; at <= text.size(); ++line) {
        const size_t end = std::min(text.find('\n', at), text.size());
        const std::string words = text.substr(at, end - at);
        at = end + 1;
        const size_t tab = words.find('\t'), next = tab == std::string::npos ? tab : words.find('\t', tab + 1);
        if (!line) listing.channel = words;
        else if (words.starts_with('!')) listing.problem = words.substr(1);
        else if (next != std::string::npos) listing.videos.push_back({words.substr(0, tab), words.substr(next + 1), std::atoi(words.c_str() + tab + 1)});
    }
    return listing;
}

// How YouTube's own app on a real phone is linked.
struct AppLink {
    std::string phones;  // that are linked now
    std::string code;    // to link one with, "" until it is there
    std::string problem;
    bool operator==(const AppLink&) const = default;
};

inline AppLink parseAppLink(const std::string& text) {
    const size_t end = std::min(text.find('\n'), text.size());
    AppLink link{text.substr(0, end), end < text.size() ? text.substr(end + 1) : "", ""};
    if (link.code.starts_with('!')) link.problem = std::exchange(link.code, "").substr(1);
    return link;
}

// In groups of three, as the app has it.
inline std::string grouped(const std::string& code) {
    std::string words;
    for (size_t i = 0; i < code.size(); ++i) words += (i && i % 3 == 0 ? " " : "") + std::string(1, code[i]);
    return words;
}

// As YouTube writes it: 4:05, 1:02:03.
inline std::string length(int seconds) {
    const auto two = [](int number) { return (number < 10 ? "0" : "") + std::to_string(number); };
    const int hours = seconds / 3600, minutes = seconds / 60 % 60;
    return (hours ? std::to_string(hours) + ":" + two(minutes) : std::to_string(minutes)) + ":" + two(seconds % 60);
}

enum class Act { None, List, Cast, Off, JumpBack, PauseOrPlay, JumpOn, Louder, Quieter, Code };

struct Choice {
    Act act = Act::None;
    std::string channel;
    Video video;
};

struct Casting {
    std::string video, title, channel;
    int seconds = 0, position = 0;  // no seconds when it is live
    bool isPaused = false, isLoading = false;
    bool operator==(const Casting&) const = default;
};

struct Now {
    bool hasHelper = false;
    std::vector<ticks::Channel> channels;
    std::optional<Casting> casting;
    AppLink app;
    int volume = 0;
    std::string problem;  // why the TV does not show what was chosen
};

// How many rows the pages have room for.
struct Room {
    size_t channels, videos;
};

// What the pages show, by the names they have in layouts/phone_app.py: the words of labels, and values.
struct View {
    std::map<std::string, std::string> words;
    std::map<std::string, bool> shown;
    std::map<std::string, float> levels;
};

// The game reads a label once, so words that change have two: the value of this name tells which of them shows.
constexpr const char* kSecond = "_B";
inline std::string turnOf(std::string name) {
    name += kSecond;
    for (char& c : name) c = c >= 'A' && c <= 'Z' ? char(c + 32) : c;
    return name;
}

class Pages {
public:
    explicit Pages(Room room) : room_(room) {}

    void begin() {
        channel_.clear();
        linking_ = false;
    }

    void receive(Listing listing) {
        const std::string channel = listing.channel;
        listings_[channel] = std::move(listing);
    }

    void update(Now now) { now_ = std::move(now); }

    bool onLink() const { return linking_; }
    const std::string& channel() const { return channel_; }

    // The videos of the open channel that have a row.
    std::vector<Video> videos() const {
        const auto found = listings_.find(channel_);
        if (found == listings_.end()) return {};
        const auto& all = found->second.videos;
        return {all.begin(), all.begin() + ptrdiff_t(std::min(all.size(), room_.videos))};
    }

    // Those that have a row.
    std::vector<ticks::Channel> channels() const {
        return {now_.channels.begin(), now_.channels.begin() + ptrdiff_t(std::min(now_.channels.size(), room_.channels))};
    }

    // WORD is what the chosen part of a page tells.
    Choice choose(std::string_view word) {
        static const std::map<std::string_view, Act> kButtons{{"MAIN", Act::PauseOrPlay}, {"JUMP_BACK", Act::JumpBack}, {"JUMP_ON", Act::JumpOn}, {"STOP", Act::Off}, {"QUIETER", Act::Quieter}, {"LOUDER", Act::Louder}};
        if (const auto button = kButtons.find(word); button != kButtons.end()) return {linking_ || !now_.casting ? Act::None : button->second, "", {}};
        linking_ = word == "LINK";
        if (linking_) return {Act::Code, "", {}};
        if (const auto row = rowOf(word, "CHANNEL_"); row && *row < channels().size()) return open(channels()[*row].url);
        if (const auto row = rowOf(word, "VIDEO_"); row && *row < videos().size()) return {Act::Cast, channel_, videos()[*row]};
        return {};
    }

    View view() const {
        View view;
        showChannels(view);
        showVideos(view);
        showPlayer(view);
        showLink(view);
        return view;
    }

private:
    static std::optional<size_t> rowOf(std::string_view word, std::string_view kind) {
        if (!word.starts_with(kind)) return {};
        return size_t(std::atoi(std::string(word.substr(kind.size())).c_str()));
    }

    // The videos are asked for again each time: there may be new ones. The old list shows until the answer comes.
    Choice open(const std::string& url) {
        channel_ = url;
        if (const auto found = listings_.find(url); found != listings_.end() && !found->second.problem.empty()) listings_.erase(found);
        return {Act::List, url, {}};
    }

    std::string nameOf(const std::string& url) const {
        const auto found = std::ranges::find(now_.channels, url, &ticks::Channel::url);
        return found == now_.channels.end() ? "" : found->name;
    }

    void showChannels(View& view) const {
        const auto list = channels();
        for (size_t i = 0; i < room_.channels; ++i) {
            const std::string row = std::to_string(i);
            view.shown["channel" + row] = i < list.size();
            if (i < list.size()) view.words["CHANNEL_" + row] = list[i].name;
        }
        view.shown["ready"] = now_.hasHelper;
        view.shown["noted"] = list.empty();
        view.words["NOTE"] = now_.hasHelper ? "No channels yet. Add one in the TV menu." : "The TV helper is not running";
        view.words["NOW"] = now_.casting ? now_.casting->title : "Ready to cast";
        view.words["NOW_DETAIL"] = !now_.casting ? "Choose a channel" : now_.casting->isPaused ? "Paused on TV" : "Casting to TV";
        view.words["LINK"] = "Use your real phone";
        view.words["LINK_DETAIL"] = now_.app.phones.empty() ? "With the YouTube app" : "Linked: " + now_.app.phones;
    }

    void showVideos(View& view) const {
        const auto found = listings_.find(channel_);
        const auto list = videos();
        for (size_t i = 0; i < room_.videos; ++i) {
            const std::string row = std::to_string(i);
            view.shown["video" + row] = i < list.size();
            view.shown["video" + row + "on"] = i < list.size() && now_.casting && now_.casting->video == list[i].url;
            if (i >= list.size()) continue;
            view.words["VIDEO_" + row] = list[i].title;
            view.words["VIDEO_" + row + "_DETAIL"] = list[i].seconds ? length(list[i].seconds) : "LIVE";
        }
        const std::string problem = found == listings_.end() ? "Loading..." : found->second.problem;
        view.shown["notedvideos"] = !problem.empty();
        view.words["NOTE_VIDEOS"] = problem;
        view.words["HEADING"] = nameOf(channel_);
        view.words["ON_TV"] = "ON TV";
    }

    void showPlayer(View& view) const {
        const bool isCasting = now_.casting.has_value();
        view.shown["player"] = !linking_;
        view.shown["casting"] = isCasting;
        view.shown["timed"] = isCasting && now_.casting->seconds;
        view.words["NOW_HEADING"] = linking_ ? "Your real phone" : isCasting ? "Casting to TV" : "Ready to cast";
        view.words["NOW_TITLE"] = isCasting ? now_.casting->title : now_.problem.empty() ? "Choose a video to cast it to the TV near you." : now_.problem;
        view.words["NOW_CHANNEL"] = isCasting ? now_.casting->channel : "";
        view.words["VOLUME"] = "TV volume " + std::to_string(now_.volume) + "%";
        view.levels["volume"] = float(now_.volume) / 100;
        if (!isCasting) return;
        const Casting& on = *now_.casting;
        view.words["NOW_POSITION"] = on.isLoading ? "Loading..." : on.seconds ? length(on.position) : "LIVE";
        view.words["NOW_LENGTH"] = length(on.seconds);
        view.levels["position"] = on.seconds ? std::clamp(float(on.position) / float(on.seconds), 0.0f, 1.0f) : 0.0f;
    }

    void showLink(View& view) const {
        const AppLink& app = now_.app;
        view.shown["linking"] = linking_;
        view.words["LINK_WHAT"] = "Cast to this TV from the YouTube app on your real phone";
        view.words["LINK_HOW"] = "In the app: the cast icon, then \"Link with TV code\"";
        view.words["CODE"] = !app.problem.empty() ? app.problem : app.code.empty() ? "Asking YouTube..." : grouped(app.code);
        view.words["LINK_GOOD"] = "The code is good for five minutes. The app remembers this TV after that.";
        view.words["LINKED"] = app.phones.empty() ? " " : "Linked now: " + app.phones;
    }

    const Room room_;
    Now now_;
    std::map<std::string, Listing> listings_;
    std::string channel_;
    bool linking_ = false;
};

}  // namespace phone
