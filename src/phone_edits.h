// What is changed in the game's own phone screens: the home screen gets our app's name and a way to open it, the phone's flow the
// way back, and whatever can have the focus on the home screen tells our channel too. So nobody has to listen to the phone's own
// channel, where ViceHook has room for four. No Windows or game code here (tests/phone_edits_test.cpp).
#pragma once
#include <string>
#include <string_view>
#include "rbf.h"
#include "phone_screens.h"

namespace phone {

template <size_t N>
std::string_view bytesOf(const unsigned char (&bytes)[N]) { return {reinterpret_cast<const char*>(bytes), N}; }

inline void rename(rbf::Tokens& tokens, size_t element, std::string_view word) { tokens[element + 1].value = std::string(word) + '\0'; }

// Puts a copy of the behaviour THEIRS, which tells the phone's script of the focus, after it: the same for our channel.
inline bool tellFocus(rbf::Tokens& screen, size_t theirs) {
    rbf::Tokens ours = rbf::part(screen, theirs);
    const size_t name = rbf::childOf(ours, 0, "Name"), channel = rbf::childOf(ours, 0, "EventChannel");
    if (rbf::wordOf(ours, name).empty() || rbf::wordOf(ours, channel) != "CELLPHONE") return false;
    rename(ours, name, "larptvFocus");
    rename(ours, channel, screens::kChannel);
    rbf::insert(screen, rbf::after(screen, theirs), ours);
    return true;
}

// The tile of any app on the home screen: says its app's id when it gets the focus.
inline rbf::Tokens withFocusTold(rbf::Tokens tile) {
    const size_t theirs = rbf::withChild(tile, "Name", "focusEvent", "EventChannel");
    if (theirs == rbf::kNone || !tellFocus(tile, theirs)) return {};
    for (size_t at = 0; at < tile.size(); ++at) {
        if (tile[at].name != "Item" || rbf::wordOf(tile, rbf::childOf(tile, rbf::childOf(tile, at, "MemberPath"), "Path")) != "BehaviorSet.Behaviors.focusEvent.HashParameter") continue;
        rbf::Tokens ours = rbf::part(tile, at);
        rename(ours, rbf::childOf(ours, rbf::childOf(ours, 0, "MemberPath"), "Path"), "BehaviorSet.Behaviors.larptvFocus.HashParameter");
        rbf::insert(tile, rbf::after(tile, at), ours);
        return tile;
    }
    return {};
}

inline rbf::Tokens withWayBack(rbf::Tokens flow) {
    const size_t app = rbf::withChild(flow, "ID", "app_texture_display_only", "State"), other = rbf::withChild(flow, "ID", "app_weather", "LinkMap");
    if (app == rbf::kNone || other == rbf::kNone || rbf::childOf(flow, app, "LinkMap") != rbf::kNone) return {};
    const rbf::Tokens links = rbf::part(flow, rbf::childOf(flow, other, "LinkMap"));
    rbf::insert(flow, rbf::after(flow, rbf::childOf(flow, app, "State")), links);
    return flow;
}

inline bool append(rbf::Tokens& screen, const char* outer, const char* inner, std::string_view fragment) {
    const size_t list = rbf::childOf(screen, rbf::childOf(screen, 1, outer), inner);
    rbf::Tokens more = rbf::read(fragment);
    if (list == rbf::kNone || more.empty()) return false;
    more.erase(more.begin());  // the version of the format
    rbf::insert(screen, rbf::after(screen, list) - 1, more);
    return true;
}

// The behaviour NAME of the element OWNER.
inline size_t behaviourOf(const rbf::Tokens& screen, std::string_view owner, std::string_view name) {
    const size_t list = rbf::childOf(screen, rbf::childOf(screen, rbf::withChild(screen, "Name", owner), "BehaviorSet"), "Behaviors");
    if (list == rbf::kNone) return rbf::kNone;
    for (size_t at = list + 1, end = rbf::after(screen, list) - 1; at < end; at = rbf::after(screen, at))
        if (rbf::wordOf(screen, rbf::childOf(screen, at, "Name")) == name) return at;
    return rbf::kNone;
}

inline rbf::Tokens withOpener(rbf::Tokens home) {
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
    const size_t card = behaviourOf(home, "PRE_Hint_Widget", "focus");
    const bool isWhole = card != rbf::kNone && tellFocus(home, card) && append(home, "BehaviorSet", "Behaviors", bytesOf(screens::kHomeOpener)) && append(home, "BindingSet", "LinkRequests", bytesOf(screens::kHomeOpenerWhen));
    return isWhole ? home : rbf::Tokens();
}

}  // namespace phone
