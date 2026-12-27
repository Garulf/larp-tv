// Screens taken apart and put together: what is written reads back the same, and parts are found and put in.
#include "../src/rbf.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(what) \
    do { if (!(what)) { std::printf("%s:%d: %s\n", __FILE__, __LINE__, #what); std::exit(1); } } while (0)

using namespace rbf;

static Token open(const char* name) { return {Kind::Struct, name, std::string(6, '\0')}; }
static Token word(const char* text) { return {Kind::Data, {}, std::string(text) + '\0'}; }
static const Token kEnd{Kind::Close, {}, {}};

static Tokens item(const char* name, const Tokens& more = {}) {
    Tokens tokens{open("Item"), open("Name"), word(name), kEnd};
    tokens.insert(tokens.end(), more.begin(), more.end());
    tokens.push_back(kEnd);
    return tokens;
}

int main() {
    Tokens screen{{Kind::Version, {}, std::string("\1\0", 2)}, open("UIScreen")};
    for (const Tokens& part : {item("one"), item("two", {open("Children"), {Kind::Float, "width", std::string(8, '\1')}, {Kind::True, "shown", {}}, kEnd}), item("three")})
        insert(screen, screen.size(), part);
    screen.push_back(kEnd);

    const std::string bytes = write(screen);
    CHECK(isScreen(bytes.data(), bytes.size()));
    CHECK(read(bytes) == screen);
    CHECK(bytes.find("Name") == bytes.rfind("Name"));  // each name is written once

    CHECK(read(bytes.substr(0, bytes.size() - 1)).empty());
    CHECK(read(bytes.substr(0, bytes.size() / 2)).empty());
    CHECK(read("PSIN").empty());
    CHECK(read("").empty());

    const size_t two = withChild(screen, "Name", "two");
    CHECK(two != kNone && withChild(screen, "Name", "two", "Children") == two);
    CHECK(withChild(screen, "Name", "one", "Children") == kNone);
    CHECK(withChild(screen, "Name", "four") == kNone);
    CHECK(wordOf(screen, childOf(screen, two, "Name")) == "two");
    CHECK(part(screen, two).size() == after(screen, two) - two);
    CHECK(childOf(screen, childOf(screen, two, "Children"), "width") == kNone);  // a single value is not an element

    insert(screen, after(screen, two), item("two"));
    CHECK(withChild(screen, "Name", "two") == kNone);  // no telling which
    CHECK(read(write(screen)) == screen);
}
