// The screens of our app on the phone. The game reads its screens from files that it holds in memory for a moment, and here it
// gets other bytes for a few of them: ours for test screens that it never opens, and two of its own with a little more in them,
// the home screen (our app's name, and a way to open it) and the phone's flow (the way back). No file is changed.
#pragma once
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include "game.h"
#include "rbf.h"
#include "../build/phone_screens.h"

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
    template <size_t N>
    static std::string_view bytesOf(const unsigned char (&bytes)[N]) { return {reinterpret_cast<const char*>(bytes), N}; }

    static std::string_view insteadOf(std::string_view file) {
        for (const auto& screen : screens::kScreens)
            if (has(file, screen.marker)) return told(screen.marker, {reinterpret_cast<const char*>(screen.bytes), screen.size});
        if (has(file, "phone_launcher")) return told("the phone's flow", kept(withWayBack(rbf::read(file))));
        if (has(file, "SCRN_HomeScreen")) return told("the home screen", kept(withOpener(rbf::read(file))));
        if (has(file, "app_texture_display_only") && has(file, "resource_loader")) return told("the app's flow", bytesOf(screens::kFlow));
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

    static rbf::Tokens withWayBack(rbf::Tokens flow) {
        const size_t app = rbf::withChild(flow, "ID", "app_texture_display_only", "State"), other = rbf::withChild(flow, "ID", "app_weather", "LinkMap");
        if (app == rbf::kNone || other == rbf::kNone || rbf::childOf(flow, app, "LinkMap") != rbf::kNone) return {};
        const rbf::Tokens links = rbf::part(flow, rbf::childOf(flow, other, "LinkMap"));
        rbf::insert(flow, rbf::after(flow, rbf::childOf(flow, app, "State")), links);
        return flow;
    }

    static bool append(rbf::Tokens& screen, const char* outer, const char* inner, std::string_view fragment) {
        const size_t list = rbf::childOf(screen, rbf::childOf(screen, 1, outer), inner);
        rbf::Tokens more = rbf::read(fragment);
        if (list == rbf::kNone || more.empty()) return false;
        more.erase(more.begin());  // the version of the format
        rbf::insert(screen, rbf::after(screen, list) - 1, more);
        return true;
    }

    static rbf::Tokens withOpener(rbf::Tokens home) {
        const size_t name = rbf::withChild(home, "Name", "GRD_AppName");
        if (name == rbf::kNone) return {};
        rbf::Tokens ours = rbf::part(home, name);
        for (rbf::Token& token : ours) {
            const std::string_view word = token.value.c_str();
            if (token.kind != rbf::Kind::Data) continue;
            if (word == "UiHomeScreenApp._showAppName") token.value = std::string("ScriptDatastoreRoot.larptv.focus") + '\0';
            if (word == "GRD_AppName" || word == "RECT_AppNameBG" || word == "TXT_AppName") token.value = std::string(word) + "_LarpTv" + '\0';
        }
        const size_t text = rbf::withChild(ours, "Name", "TXT_AppName_LarpTv");
        if (text == rbf::kNone) return {};
        const size_t bound = rbf::childOf(ours, text, "BindingSet");
        if (bound == rbf::kNone) return {};
        rbf::insert(ours, rbf::after(ours, rbf::childOf(ours, text, "Name")),
                    {{rbf::Kind::Struct, "RawText", std::string(6, '\0')}, {rbf::Kind::Data, {}, std::string(screens::kName) + '\0'}, {rbf::Kind::Close, {}, {}}});
        ours.erase(ours.begin() + ptrdiff_t(bound), ours.begin() + ptrdiff_t(rbf::after(ours, bound)));
        rbf::insert(home, rbf::after(home, name), ours);
        const bool isWhole = append(home, "BehaviorSet", "Behaviors", bytesOf(screens::kHomeOpener)) && append(home, "BindingSet", "LinkRequests", bytesOf(screens::kHomeOpenerWhen));
        return isWhole ? home : rbf::Tokens();
    }

    static inline NameInMemory theirs_;
};
