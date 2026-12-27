// The TVs that are on without the player: in bars, in other people's homes, and at home when the player's partner watches.
// The game picks a channel of the place at random; here some get one of ours. No Windows or game code (tests/wild_test.cpp).
#pragma once
#include <algorithm>
#include <cstdint>
#include <map>
#include <random>
#include <string>
#include <vector>
#include "ticks.h"

class WildTvs {
public:
    // PERCENT of them get a channel of ours, each of which is as likely as the others.
    WildTvs(int percent, uint32_t seed) : percent_(percent), random_(seed) {}

    // The TVs that are on now. One keeps its channel until it is off or out of reach.
    void see(const std::vector<uint64_t>& tvs, const std::vector<ticks::Channel>& channels) {
        std::erase_if(channelOf_, [&](const auto& known) { return std::ranges::find(tvs, known.first) == tvs.end(); });
        if (channels.empty()) return;
        for (const uint64_t tv : tvs)
            if (!channelOf_.contains(tv)) channelOf_[tv] = isOurs() ? channels[below(channels.size())].url : "";
    }

    // The address of our channel on it, or "" when it shows the game's.
    std::string channelOf(uint64_t tv) const {
        const auto found = channelOf_.find(tv);
        return found == channelOf_.end() ? "" : found->second;
    }

    void giveBack(uint64_t tv) { channelOf_[tv].clear(); }

private:
    size_t below(size_t count) { return std::uniform_int_distribution<size_t>(0, count - 1)(random_); }
    bool isOurs() { return int(below(100)) < percent_; }

    const int percent_;
    std::mt19937 random_;
    std::map<uint64_t, std::string> channelOf_;
};
