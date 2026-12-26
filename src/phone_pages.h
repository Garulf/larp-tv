// The pages of the app on the phone: what they hold, where the player is, and what a press does. No Windows or game code
// here (tests/phone_pages_test.cpp).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <string>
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

// As YouTube writes it: 4:05, 1:02:03.
inline std::string length(int seconds) {
    const auto two = [](int number) { return (number < 10 ? "0" : "") + std::to_string(number); };
    const int hours = seconds / 3600, minutes = seconds / 60 % 60;
    return (hours ? std::to_string(hours) + ":" + two(minutes) : std::to_string(minutes)) + ":" + two(seconds % 60);
}

enum class Press { Up, Down, Select, Back };
enum class Act { None, List, Watch, Play, Skip, Off, Close };

struct Choice {
    Act act = Act::None;
    std::string channel, video;
};

struct Now {
    std::vector<ticks::Channel> channels;
    std::string watching;  // the channel's address
    std::string title;     // of the video on the TV
};

class Pages {
public:
    enum class Kind { Channel, Everything, Video, Skip, Off };
    struct Row {
        Kind kind;
        std::string label, url;
        int seconds = 0;
        bool isOn = false;
    };

    bool inChannel() const { return !channel_.empty(); }
    const std::string& channel() const { return channel_; }
    const std::string& title() const { return title_; }
    const std::vector<Row>& rows() const { return rows_; }
    size_t selected() const { return selected_; }
    size_t first() const { return first_; }
    bool isLoading() const { return inChannel() && !listings_.contains(channel_); }
    std::string problem() const {
        const auto found = listings_.find(channel_);
        return found == listings_.end() ? "" : found->second.problem;
    }

    void begin() {
        channel_.clear();
        selected_ = channelRow_ = first_ = 0;
    }

    void receive(Listing listing) {
        const std::string channel = listing.channel;
        listings_[channel] = std::move(listing);
    }

    // SHOWN is how many rows fit on the page.
    void update(const Now& now, size_t shown) {
        rows_.clear();
        if (inChannel()) {
            rows_.push_back({Kind::Everything, "Watch the channel", channel_, 0, false});
            if (const auto found = listings_.find(channel_); found != listings_.end())
                for (const Video& video : found->second.videos)
                    rows_.push_back({Kind::Video, video.title, video.url, video.seconds, now.watching == channel_ && video.title == now.title});
        } else {
            for (const auto& channel : now.channels) rows_.push_back({Kind::Channel, channel.name, channel.url, 0, channel.url == now.watching});
            if (!now.watching.empty()) {
                rows_.push_back({Kind::Skip, "Next video", "", 0, false});
                rows_.push_back({Kind::Off, "Turn the TV off", "", 0, false});
            }
        }
        selected_ = rows_.empty() ? 0 : std::min(selected_, rows_.size() - 1);
        if (selected_ < first_) first_ = selected_;
        if (selected_ >= first_ + shown) first_ = selected_ - shown + 1;
        first_ = std::min(first_, rows_.size() > shown ? rows_.size() - shown : 0);
    }

    Choice press(Press press) {
        if (press == Press::Back) {
            if (!inChannel()) return {Act::Close, "", ""};
            channel_.clear();
            selected_ = channelRow_;
            return {};
        }
        if (rows_.empty()) return {};
        if (press == Press::Up) selected_ = (selected_ + rows_.size() - 1) % rows_.size();
        if (press == Press::Down) selected_ = (selected_ + 1) % rows_.size();
        if (press != Press::Select) return {};
        const Row& row = rows_[selected_];
        switch (row.kind) {
            case Kind::Channel: return open(row);
            case Kind::Everything: return {Act::Watch, row.url, ""};
            case Kind::Video: return {Act::Play, channel_, row.url};
            case Kind::Skip: return {Act::Skip, "", ""};
            case Kind::Off: return {Act::Off, "", ""};
        }
        return {};
    }

private:
    // Asked for again each time: there may be new videos. The old list shows until the answer comes.
    Choice open(const Row& row) {
        channel_ = row.url;
        title_ = row.label;
        channelRow_ = selected_;
        selected_ = first_ = 0;
        if (const auto found = listings_.find(channel_); found != listings_.end() && !found->second.problem.empty()) listings_.erase(found);
        return {Act::List, channel_, ""};
    }

    std::map<std::string, Listing> listings_;
    std::vector<Row> rows_;
    std::string channel_, title_;
    size_t selected_ = 0, channelRow_ = 0, first_ = 0;
};

// Presses from what is held down: at once, and again and again while it stays down.
class Repeater {
public:
    static constexpr uint64_t kFirstMs = 400, kNextMs = 90;

    bool press(bool isDown, uint64_t now, bool repeats) {
        if (!isDown) {
            at_ = 0;
            return false;
        }
        if (at_ && (!repeats || now < at_)) return false;
        at_ = now + (at_ ? kNextMs : kFirstMs);
        return true;
    }

private:
    uint64_t at_ = 0;
};

}  // namespace phone
