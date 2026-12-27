// TVs that always show the same station stay as they are. The game's map gives some a station of their own, as in the club's
// office. The others show what their place has: a bar has one station, a home has several, of which the game picks one at random.
#pragma once
#include <vector>
#include "game.h"

class Stations {
public:
    // True also when the game's list can't be read, so that no TV is changed by mistake.
    bool isFixed(const Vector3& tv) { return hasItsOwn(tv) || hasOneOnly(tv); }

private:
    bool hasItsOwn(const Vector3& tv) {
        if (!isKnown_ && !read()) return true;
        for (const Vector3& place : places_)
            if (game::distance(place, tv) < kSamePlace) return true;
        return false;
    }

    static bool hasOneOnly(const Vector3& place) {
        const uint32_t stations = vh::invoke<uint32_t>(kStationsOf, place);
        const uint32_t any = vh::invoke<uint32_t>(kAnyStation, stations);
        return !any || vh::invoke<uint32_t>(kStationAfter, stations, any) == any;
    }

    static constexpr float kSamePlace = 0.5f;
    static constexpr uint64_t kSettingsOfTvs = 0x677D547AB69E8E97ull, kStationsOf = 0xD502D51366AA74F3ull,
                              kAnyStation = 0x729BF23DF0F35D0Dull, kStationAfter = 0x7924F9AB59D03AFBull;
    static constexpr uint32_t kMost = 2000;
    static constexpr uintptr_t kCount = 8, kSizeOfOne = 0x10, kFirst = 0x28;

#pragma pack(push, 1)
    struct Setting {
        uint8_t about[0x18];
        uint64_t stations;
        float place[3];
        uint8_t more[0x14];
    };
#pragma pack(pop)
    static_assert(sizeof(Setting) == 0x40);

    bool read() {
        if (cannot_) return false;
        const uintptr_t list = vh::invoke<uint64_t>(kSettingsOfTvs);
        if (!list) return false;
        uint32_t count = 0, size = 0;
        if (!game::read(list + kCount, count) || !game::read(list + kSizeOfOne, size) || size != sizeof(Setting) || count > kMost) return giveUp();
        std::vector<Vector3> places;
        for (uint32_t i = 0; i < count; ++i) {
            Setting setting;
            uint32_t stations = 0;
            if (!game::read(list + kFirst + i * sizeof(Setting), setting) || !game::read(setting.stations + kCount, stations)) return giveUp();
            if (!stations) continue;
            Vector3 place{};
            place.x = setting.place[0], place.y = setting.place[1], place.z = setting.place[2];
            places.push_back(place);
        }
        places_ = std::move(places);
        game::log("%zu of the game's %u TVs with settings have a station of their own and keep it", places_.size(), count);
        return isKnown_ = true;
    }

    bool giveUp() {
        game::log("the game's list of TVs is not as expected, so the TVs that are on by themselves keep their channel");
        cannot_ = true;
        return false;
    }

    std::vector<Vector3> places_;
    bool isKnown_ = false, cannot_ = false;
};
