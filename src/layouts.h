// The screens of our app on the phone. The game reads its screens from files that it holds in memory for a moment, and here it
// gets other bytes for a few of them: ours for test screens that it never opens, and three of its own with a little more in them
// (phone_edits.h). No file is changed.
#pragma once
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include "game.h"
#include "phone_edits.h"
#include "phone_screens.h"

class Layouts {
public:
    // As early as can be: the game reads the flow and the home screen while it starts, and keeps them.
    static bool install(HMODULE module) {
        constexpr uint8_t kStarts[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x38, 0x4C, 0x8B, 0xBC, 0x24};
        return hookInstall(module, reinterpret_cast<void*>(game::at(kNameInMemory)), reinterpret_cast<void*>(onNamed), reinterpret_cast<void**>(&theirs_), kStarts, sizeof kStarts);
    }

private:
    // Writes the name under which SIZE bytes at BYTES are opened as a file.
    static constexpr uint32_t kNameInMemory = 0x14E7EB0;
    using NameInMemory = void (*)(char* name, uint32_t room, const void* bytes, size_t size, bool freesThem, const char* about);

    static void onNamed(char* name, uint32_t room, const void* bytes, size_t size, bool freesThem, const char* about) {
        if (bytes && !freesThem && rbf::isScreen(bytes, size)) {
            const std::string_view theirs(static_cast<const char*>(bytes), size), ours = insteadOf(theirs);
            if (!ours.empty()) return theirs_(name, room, ours.data(), ours.size(), false, about);
        }
        theirs_(name, room, bytes, size, freesThem, about);
    }

    static bool has(std::string_view file, std::string_view word) { return file.find(std::string(word) + '\0') != file.npos; }

    static std::string_view insteadOf(std::string_view file) {
        for (const auto& screen : screens::kScreens)
            if (has(file, screen.marker)) return told(screen.marker, {reinterpret_cast<const char*>(screen.bytes), screen.size});
        if (has(file, "phone_launcher")) return told("the phone's flow", kept(phone::withWayBack(rbf::read(file))));
        if (has(file, "app_homescreen/controls/app_tile") && has(file, "focusEvent")) return told("the home screen's tile", kept(phone::withFocusTold(rbf::read(file))));
        if (has(file, "SCRN_HomeScreen")) return told("the home screen", kept(phone::withOpener(rbf::read(file))));
        if (has(file, "app_texture_display_only") && has(file, "resource_loader")) return told("the app's flow", phone::bytesOf(screens::kFlow));
        return {};
    }

    static std::string_view told(const char* what, std::string_view ours) {
        game::log("phone screens: %s %s", what, ours.empty() ? "is not as expected and stays as it is" : "is ours");
        return ours;
    }

    // The game reads the bytes after the call that hands them over.
    static std::string_view kept(const rbf::Tokens& tokens) {
        if (tokens.empty()) return {};
        static std::mutex mutex;
        static std::deque<std::string> all;
        std::string bytes = rbf::write(tokens);
        std::lock_guard lock(mutex);
        for (const std::string& known : all)
            if (known == bytes) return known;
        return all.emplace_back(std::move(bytes));
    }

    static inline NameInMemory theirs_;
};
