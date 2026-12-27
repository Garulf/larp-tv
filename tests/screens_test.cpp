// The phone's screens against the plugin: everything they show is given by it, and everything they send is understood by it.
#include <cstdio>
#include <cstdlib>
#include <set>
#include "../src/phone_pages.h"
#include "../src/rbf.h"
#include "phone_screens.h"

#define CHECK(what, ...) \
    do { if (!(what)) { std::printf("%s:%d: %s %s\n", __FILE__, __LINE__, #what, std::string(__VA_ARGS__).c_str()); std::exit(1); } } while (0)

using Names = std::set<std::string>;

static rbf::Tokens tokensOf(const unsigned char* bytes, size_t size) { return rbf::read({reinterpret_cast<const char*>(bytes), size}); }

// The words after BEFORE in all words of the screens.
static Names namesAfter(const std::string& before) {
    Names names;
    for (const auto& screen : screens::kScreens)
        for (const auto& token : tokensOf(screen.bytes, screen.size))
            if (token.kind == rbf::Kind::Data && token.value.starts_with(before)) names.insert(token.value.c_str() + before.size());
    return names;
}

static std::string firstOf(const std::string& label) { return label.ends_with(phone::kSecond) ? label.substr(0, label.size() - 2) : label; }

static phone::Pages fullPages() {
    phone::Pages pages({screens::kChannels, screens::kVideos});
    phone::Now now;
    for (int i = 0; i < screens::kChannels; ++i) now.channels.push_back({"c" + std::to_string(i), "C"});
    now.hasHelper = true;
    now.casting = phone::Casting{"v", "V", "C", 10, 5, false, false};
    pages.update(now);
    phone::Listing listing{"c0", "", {}};
    for (int i = 0; i < screens::kVideos; ++i) listing.videos.push_back({"v", "V", 10});
    pages.receive(listing);
    pages.choose("CHANNEL_0");
    return pages;
}

int main() {
    for (const auto& screen : screens::kScreens) CHECK(!tokensOf(screen.bytes, screen.size).empty(), screen.marker);
    CHECK(!tokensOf(screens::kFlow, sizeof screens::kFlow).empty());
    CHECK(!tokensOf(screens::kHomeOpener, sizeof screens::kHomeOpener).empty() && !tokensOf(screens::kHomeOpenerWhen, sizeof screens::kHomeOpenerWhen).empty());

    phone::Pages pages = fullPages();
    const phone::View view = pages.view();
    Names given, pictures;
    for (const auto& [name, words] : view.words) given.insert(name);
    for (const auto& picture : screens::kPictures) pictures.insert(picture.name);
    for (const std::string& name : namesAfter("LTV_")) CHECK(given.contains(firstOf(name)) || pictures.contains(name), name);
    CHECK(2 * given.size() < 800);  // of the 896 labels that all plugins have together

    Names values;
    for (const auto& [name, isShown] : view.shown) values.insert(name);
    for (const auto& [name, level] : view.levels) values.insert(name);
    for (const auto& [name, words] : view.words) values.insert(phone::turnOf(name));
    for (const std::string& name : namesAfter("ScriptDatastoreRoot.larptv.")) CHECK(values.contains(name), name);

    for (const std::string& name : namesAfter("CHANNEL_")) CHECK(pages.choose("CHANNEL_" + name).act == phone::Act::List, name);
    pages.choose("CHANNEL_0");
    for (const std::string& name : namesAfter("VIDEO_")) CHECK(pages.choose("VIDEO_" + name).act == phone::Act::Cast, name);
}
