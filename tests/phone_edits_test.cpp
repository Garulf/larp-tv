// What is changed in the game's own screens, on small ones that are built like them.
#include "../src/phone_edits.h"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include "phone_screens.h"

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

using namespace rbf;

static Tokens operator+(Tokens one, const Tokens& other) {
    one.insert(one.end(), other.begin(), other.end());
    return one;
}
static Tokens group(const char* name, const Tokens& inside = {}) { return Tokens{{Kind::Struct, name, std::string(6, '\0')}} + inside + Tokens{{Kind::Close, {}, {}}}; }
static Tokens leaf(const char* name, const char* word) { return group(name, {{Kind::Data, {}, std::string(word) + '\0'}}); }
static Tokens file(const Tokens& root) { return Tokens{{Kind::Version, {}, std::string("\1\0", 2)}} + root; }
static Tokens link(const char* member, const char* path) {
    return group("Item", group("MemberPath", leaf("Path", member)) + group("BindingSetup", leaf("Path", path)));
}
static Tokens focusEvent(const char* name) { return group("Item", leaf("Name", name) + leaf("EventChannel", "CELLPHONE")); }

static const Tokens kTile = file(group("rage__fwuiPrefab", leaf("Id", "phone/app_homescreen/controls/app_tile") +
    group("PrefabObject", group("BehaviorSet", group("Behaviors", group("Item", leaf("Name", "focusable")) + focusEvent("focusEvent"))) +
        group("BindingSet", group("LinkRequests", link("BehaviorSet.Behaviors.focusEvent.HashParameter", "_cellphoneAppId"))))));

static Tokens homeWith(const Tokens& card) {
    const Tokens name = group("Item", group("BindingSet", group("LinkRequests", link("Visible", "UiHomeScreenApp._showAppName"))) + leaf("Name", "GRD_AppName") +
        group("Children", group("Item", leaf("Name", "RECT_AppNameBG")) +
            group("Item", leaf("Name", "TXT_AppName") + group("BindingSet", group("LinkRequests", link("Text", "UiHomeScreenApp._appHomeScreenFocusedAppLabel"))))));
    return file(group("UIScreen", group("BehaviorSet", group("Behaviors", group("Item", leaf("Name", "select")))) + group("BindingSet", group("LinkRequests")) +
        leaf("Name", "SCRN_HomeScreen") + group("Children", card + name)));
}
static const Tokens kHome = homeWith(group("Item", group("BehaviorSet", group("Behaviors", focusEvent("focus"))) + leaf("Name", "PRE_Hint_Widget")));

// The element named NAME tells CHANNEL when it gets the focus.
static bool tells(const Tokens& screen, const char* name, const char* channel) {
    const size_t at = withChild(screen, "Name", name, "EventChannel");
    return at != kNone && wordOf(screen, childOf(screen, at, "EventChannel")) == channel;
}
static int countOf(const Tokens& screen, const std::string& word) {
    int count = 0;
    for (const Token& token : screen) count += token.kind == Kind::Data && token.value.c_str() == word;
    return count;
}

static void checkTile(const Tokens& before) {
    const Tokens tile = phone::withFocusTold(before);
    CHECK(!tile.empty() && read(write(tile)) == tile);
    CHECK(tells(tile, "focusEvent", "CELLPHONE") && tells(tile, "larptvFocus", "LARP_TV"));
    CHECK(countOf(tile, "BehaviorSet.Behaviors.focusEvent.HashParameter") == 1 && countOf(tile, "BehaviorSet.Behaviors.larptvFocus.HashParameter") == 1);
    CHECK(countOf(tile, "_cellphoneAppId") == 2);
}

static void checkHome(const Tokens& before) {
    const Tokens home = phone::withOpener(before);
    CHECK(!home.empty() && read(write(home)) == home);
    CHECK(tells(home, "focus", "CELLPHONE") && tells(home, "larptvFocus", "LARP_TV"));
    CHECK(countOf(home, "GRD_AppName") == 1 && countOf(home, "GRD_AppName_LarpTv") == 1);
    CHECK(countOf(home, "ScriptDatastoreRoot.larptv.focus") == 2);  // the name below the tile, and the opener
    const size_t opener = withChild(home, "Name", "larptvOpen");
    CHECK(opener != kNone && childOf(home, opener, "FlowOp") != kNone);
    const size_t told = childOf(home, opener, "ScriptEventOp");
    CHECK(wordOf(home, childOf(home, told, "EventChannel")) == "LARP_TV" && wordOf(home, childOf(home, told, "HashParameter")) == "OPENED");
}

static Tokens fromFile(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return read(std::string(std::istreambuf_iterator<char>(in), {}));
}

// Usage: phone_edits_test [app_tile.zmt homescreen_main.zmt], the game's own files, which are not in this repository.
int main(int count, char** words) {
    checkTile(kTile);
    checkHome(kHome);
    CHECK(phone::withFocusTold(kHome).empty() && phone::withOpener(kTile).empty());
    CHECK(phone::withOpener(homeWith({})).empty());  // without the card nobody would tell that the focus left our tile
    if (count == 3) {
        checkTile(fromFile(words[1]));
        checkHome(fromFile(words[2]));
        std::puts("phone edits: the game's own files too");
    }
    std::puts("phone edits: ok");
}
